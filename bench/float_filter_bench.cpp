// EXPERIMENT (issue 91): what the batch kernels of float_filter_kernels.h
// cost, next to the library's scalar call on the same kind of input.
//
//   float_filter_bench [--pred LIST] [--workload LIST] [--scale F] [--seed N]
//                      [--rotation R] [--column-stride N] [--wall-clock]
//                      [--smoke] [--list] [--out FILE]
//
// The protocol is that of docs/benchmarking.md: CPU cycles; one pass of one
// process over inputs it has never seen (repetitions are new processes,
// tools/float_filter_bench.py); chunks measured separately and kept only if
// they ran on one performance core, warm; a checksum; everything recorded,
// the raw counts of every chunk included.
//
// What is timed. A stream of calls of one predicate (any workload of the
// standard suite, or any Delaunay call stream of the suite `delaunay`) is cut
// into chunks of CHUNK_CALLS calls, each chunk is laid out as
// structure-of-arrays columns (untimed), and chunk i is given to kernel
// (i + R) mod NUM_KERNELS, R being --rotation: no kernel sees an input twice
// in one process, and over NUM_KERNELS processes with the rotations 0 to
// NUM_KERNELS - 1 every kernel is timed on every chunk, so that the kernels
// can be compared on the same calls (tools/float_filter_bench.py does that).
//
//   library               the library's scalar call, one call after the other
//                         through a function pointer (the loop of kernel.h)
//   double                the library's first filter in binary64, two lanes
//   d                     variant D, four lanes, the narrowing included
//   c                     variant C, four lanes, on columns that are binary32
//                         already
//   double_then_library   the kernel, then the library's scalar call for
//   d_then_library        every call the kernel could not certify (its
//   c_then_library        binary64 coordinates gathered from the columns)
//   narrow                variant C's one-time step: the columns of the chunk
//                         converted to binary32 around an origin; the unit is
//                         one coordinate, not one call
//
// The column layout. Coordinate k of call i of a chunk is at
// columns[k * stride + i], with stride = --column-stride (default
// CHUNK_CALLS: the columns back to back). The stride matters: CHUNK_CALLS
// binary64 values are 64 KiB and CHUNK_CALLS binary32 values 32 KiB, both
// multiples of 16 KiB, so with the default every column of a chunk has the
// same address modulo 16 KiB, and so have arrays that are allocated one by
// one and aligned to pages of that size. docs/float-filter.md, section 10,
// has what that costs.
//
// Right before a chunk is timed, the same kernel runs on the chunk before it
// (which another kernel was timed on): the warm-up. Afterwards, untimed, the
// library's test-only build gives the exact sign of every call of the chunk
// and the stage that decides it, and all three filters run on the chunk: a
// certified verdict that is not the exact sign, or a wrong sum of signs, is
// an error (exit status 1), and the JSON records for every chunk how many of
// its calls are exact zeros, are decided behind the library's first test, are
// not certified by each filter, and are not certified by it although the
// library's first test decides them.
//
// The point set of variant C: the whole point set of a Delaunay stream (its
// box centre as the origin, its radius for alpha); each call for itself in a
// standard workload (bench/float_filter_census.cpp does the same).
//
// Exit status: 0 measured; 1 a verdict or checksum was wrong, or a workload
// failed; 2 usage error; 3 measured, but a result rests on too few chunks.
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if defined(__APPLE__) || defined(__linux__)
#include <sys/utsname.h>
#endif

#include "bench_build_info.h"
#include "bench_git_revision.h"
#include "counters.h"
#include "delaunay_stream.h"
#include "float_filter.h"
#include "float_filter_kernels.h"
#include "implementations.h"
#include "kernel.h"
#include "placement.h"
#include "point_sets.h"
#include "stages.h"
#include "workloads.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;
namespace ff = shewchuk_bench::float_filter;

namespace {

const int EXIT_WRONG = 1, EXIT_USAGE = 2, EXIT_INVALID = 3;

enum Kernel {
  K_LIBRARY,
  K_DOUBLE,
  K_D,
  K_C,
  K_DOUBLE_THEN_LIBRARY,
  K_D_THEN_LIBRARY,
  K_C_THEN_LIBRARY,
  K_NARROW,
  NUM_KERNELS
};
const char* const KERNEL_NAME[NUM_KERNELS] = {"library",        "double",
                                              "d",              "c",
                                              "double_then_library", "d_then_library",
                                              "c_then_library", "narrow"};

// The three filters, in the order of the per-chunk counts.
enum Filter { F_DOUBLE, F_D, F_C, NUM_FILTERS };
const char* const FILTER_NAME[NUM_FILTERS] = {"double", "d", "c"};

// Calls per chunk, and calls of a stream at scale 1: 64 chunks, 8 per kernel
// in one process, and every kernel on all 64 over NUM_KERNELS rotations.
const long CHUNK_CALLS = 8192;
const long STREAM_CALLS = 1L << 19;
// A result is valid if at least this share of its chunks was kept.
const double MIN_KEPT_CHUNKS = 0.25;
const double MIN_PCORE_SHARE = 0.999;
// A standard workload is timed on four times the calls the standard harness
// gives it (workloads.h: fewer for workloads whose calls cost thousands of
// cycles), at most STREAM_CALLS and at least two chunks per kernel.
const long STANDARD_CALLS_FACTOR = 4;
// The point sets of the Delaunay streams are those of the suite `delaunay`,
// cut down to this many points at scale 1: twice what STREAM_CALLS calls of
// either predicate need of the sets in general position, so that the timed
// chunks are spread over the whole triangulation. The sets the suite keeps
// smaller than that (circle, sphere) are triangulated whole at every scale
// up to 1 and give fewer chunks: at least one per kernel is required. Below
// DELAUNAY_MIN_SCALE the other point sets do not shrink any further, so that
// a triangulation still makes the calls of the smallest pass.
const long DELAUNAY_2D_POINTS = 125000, DELAUNAY_3D_POINTS = 65000;
const double DELAUNAY_MIN_SCALE = 0.16;
// The workloads timed when --workload is not given.
const char* const DEFAULT_WORKLOADS[] = {"uniform", "mix_easy", "delaunay2d_uniform",
                                         "delaunay3d_uniform"};

struct Machine {
  std::string cpu = "unknown", model = "unknown", os = "unknown", arch = "unknown";
  int num_cpus = 0, performance_cores = 0, efficiency_cores = 0;
  // Of a performance core where the system tells (0: unknown).
  long l1d_cache_bytes = 0, page_bytes = 0;
};

Machine describe_machine() {
  Machine machine;
  machine.num_cpus = static_cast<int>(std::thread::hardware_concurrency());
#if defined(__APPLE__)
  auto text = [](const char* name) {
    char buffer[256];
    std::size_t size = sizeof buffer;
    return sysctlbyname(name, buffer, &size, nullptr, 0) == 0 ? std::string(buffer)
                                                               : std::string("unknown");
  };
  auto number = [](const char* name) {
    std::int64_t value = 0;
    std::size_t size = sizeof value;
    return sysctlbyname(name, &value, &size, nullptr, 0) == 0 ? static_cast<long>(value) : 0L;
  };
  machine.cpu = text("machdep.cpu.brand_string");
  machine.model = text("hw.model");
  machine.os = "macOS " + text("kern.osproductversion");
  machine.performance_cores = static_cast<int>(number("hw.perflevel0.physicalcpu"));
  machine.efficiency_cores = static_cast<int>(number("hw.perflevel1.physicalcpu"));
  machine.l1d_cache_bytes = number("hw.perflevel0.l1dcachesize");
  machine.page_bytes = number("hw.pagesize");
#elif defined(__linux__)
  if (std::FILE* file = std::fopen("/proc/cpuinfo", "r")) {
    char line[512];
    while (std::fgets(line, sizeof line, file)) {
      if (std::strncmp(line, "model name", 10) == 0) {
        if (const char* colon = std::strchr(line, ':')) {
          machine.cpu = colon + 2;
          while (!machine.cpu.empty() && machine.cpu.back() == '\n') machine.cpu.pop_back();
        }
        break;
      }
    }
    std::fclose(file);
  }
#elif defined(_WIN32)
  machine.os = "Windows";
#endif
#if defined(__APPLE__) || defined(__linux__)
  utsname names;
  if (uname(&names) == 0) {
    machine.arch = names.machine;
#if defined(__linux__)
    machine.os = std::string("Linux ") + names.release;
#endif
  }
#endif
  return machine;
}

std::string json_escape(const std::string& text) {
  std::string out;
  for (const char ch : text) {
    if (ch == '"' || ch == '\\') {
      out += '\\';
      out += ch;
    } else if (static_cast<unsigned char>(ch) < 0x20) {
      out += ' ';
    } else {
      out += ch;
    }
  }
  return out;
}

std::vector<std::string> split(const std::string& list) {
  std::vector<std::string> items;
  std::size_t start = 0;
  while (start <= list.size()) {
    const std::size_t comma = list.find(',', start);
    const std::size_t end = comma == std::string::npos ? list.size() : comma;
    if (end > start) items.push_back(list.substr(start, end - start));
    start = end + 1;
  }
  return items;
}
bool contains(const std::vector<std::string>& items, const char* name) {
  return std::find(items.begin(), items.end(), name) != items.end();
}

// The workloads this tool can time: every workload of the standard suite,
// and every Delaunay call stream.
const WorkloadSpec* find_standard(const std::string& name) {
  for (const WorkloadSpec& workload : all_workloads()) {
    if (name == workload.name) return &workload;
  }
  return nullptr;
}
const WorkloadSpec* find_delaunay(const std::string& name) {
  for (const WorkloadSpec& workload : delaunay_workloads()) {
    if (workload.dimension != 0 && name == workload.name) return &workload;
  }
  return nullptr;
}

struct Settings {
  double scale = 1.0;
  std::uint64_t seed = 0;
  int rotation = 0;
  long column_stride = CHUNK_CALLS;
  bool smoke = false;
};

// One chunk, laid out for every kernel.
//
// Every array is memory of the harness's own, taken as bench_predicates takes
// the inputs of its timed loops (PlacedBuffer, placement.h): written whole
// when it is taken and, on macOS, wired, so that the system does not take the
// "referenced" state from its pages while a kernel is timed on them (issue
// 141; docs/benchmarking.md, "The pages of the inputs").
//
// What happened without that. The arrays were std::vectors: written once,
// with zeros, and not wired. The kernel `narrow` writes an array that nothing
// else touches (`scratch`), so its pages were touched once in eight chunks,
// always inside the timed region; in between, macOS took the state from some
// of them, and the next write to such a page cost about 3,300 instructions of
// the kernel, counted with the process. In 40 processes, 6 to 13 of the 640
// timed chunks of `narrow` retired 3,200 to 80,000 instructions more than the
// others and took 1.1 to 3.8 times their cycles. The arrays that lay_out()
// writes right before a chunk is timed had it by less: two of 2,560 chunks
// of the batch filters and of the scalar call, with what 13 and 24 pages
// cost.
//
// Where the arrays lie, modulo a page of 16 KiB (the columns of a chunk
// compete for the first-level cache by that: the comment at the top), is
// where the allocator put the std::vectors: every array on a multiple of
// 16 KiB, but the verdicts of the second chunk of a stream, which lay half a
// page behind those of the first (two blocks of 8 KiB in one page). So the
// offset of the verdicts is an argument. (What is no longer as it was: the
// verdicts of the first chunk of the first stream of a process, which lay
// 4,416 to 6,624 bytes into a page, differently from process to process.)
struct Chunk {
  std::size_t stride;                 // of the columns, in values
  PlacedBuffer<double> aos;           // call after call (the library's loop)
  PlacedBuffer<double> columns;       // structure of arrays
  PlacedBuffer<float> narrowed;       // the same in binary32, around the origin
  PlacedBuffer<float> scratch;        // where the kernel `narrow` writes
  PlacedBuffer<float> alpha;          // per call
  PlacedBuffer<signed char> verdicts;
  float radius = 0.0f;                // what the kernel `narrow` returns

  // `verdicts_offset`: bytes from a multiple of PLACEMENT_PERIOD up to the
  // verdicts (below PLACEMENT_PERIOD).
  Chunk(int coords, long column_stride, std::size_t verdicts_offset)
      : stride(static_cast<std::size_t>(column_stride)) {
    const std::size_t calls = static_cast<std::size_t>(CHUNK_CALLS);
    const std::size_t values = stride * static_cast<std::size_t>(coords);
    aos.reserve(calls * static_cast<std::size_t>(coords), 0);
    columns.reserve(values, 0);
    narrowed.reserve(values, 0);
    scratch.reserve(values, 0);
    alpha.reserve(calls, 0);
    verdicts.reserve(calls, verdicts_offset);
  }
};

// The point set of variant C for a stream: one origin and one alpha for all
// calls (a Delaunay stream), or those of each call (a standard workload).
struct PointSet {
  bool per_call = true;
  double origin[3] = {0.0, 0.0, 0.0};
  float alpha = 0.0f;
};

// Lays out the chunk whose calls are in chunk.aos.
void lay_out(Pred pred, const PointSet& set, Chunk* chunk) {
  const int coords = NUM_COORDS[pred], dimension = DIMENSION[pred];
  const std::size_t stride = chunk->stride;
  for (std::size_t i = 0; i < static_cast<std::size_t>(CHUNK_CALLS); i++) {
    const double* c = chunk->aos.data() + i * static_cast<std::size_t>(coords);
    double origin[3] = {set.origin[0], set.origin[1], set.origin[2]};
    if (set.per_call) {
      double low[3], high[3];
      ff::bounding_box(c, NUM_POINTS[pred], dimension, low, high);
      for (int axis = 0; axis < dimension; axis++) origin[axis] = ff::centre_of(low[axis], high[axis]);
    }
    float narrowed[MAX_COORDS];
    const float largest = ff::narrow_call(pred, c, origin, narrowed);
    chunk->alpha.data()[i] = set.per_call ? ff::alpha_of_radius(largest) : set.alpha;
    for (int k = 0; k < coords; k++) {
      chunk->columns.data()[static_cast<std::size_t>(k) * stride + i] = c[k];
      chunk->narrowed.data()[static_cast<std::size_t>(k) * stride + i] = narrowed[k];
    }
  }
}

// One filter on a chunk: its verdicts.
void filter_chunk(Filter filter, Pred pred, const Chunk& chunk, signed char* verdicts) {
  const std::size_t count = static_cast<std::size_t>(CHUNK_CALLS);
  switch (filter) {
    case F_DOUBLE: ff::batch_double(pred, chunk.columns.data(), chunk.stride, count, verdicts); break;
    case F_D: ff::batch_d(pred, chunk.columns.data(), chunk.stride, count, verdicts); break;
    default:
      ff::batch_c(pred, chunk.narrowed.data(), chunk.stride, chunk.alpha.data(), count, verdicts);
      break;
  }
}

// Runs one kernel on a chunk. Returns the sum of the signs it found (0 for
// `narrow`); the verdicts of a batch kernel are left in chunk->verdicts.
long long run(Kernel kernel, Pred pred, const Implementation& library, const PointSet& set,
              Chunk* chunk) {
  const std::size_t count = static_cast<std::size_t>(CHUNK_CALLS), stride = chunk->stride;
  signed char* verdicts = chunk->verdicts.data();
  switch (kernel) {
    case K_LIBRARY:
      return run_kernel(library, pred, Mode::Throughput, chunk->aos.data(), nullptr, count);
    case K_DOUBLE:
    case K_DOUBLE_THEN_LIBRARY:
      filter_chunk(F_DOUBLE, pred, *chunk, verdicts);
      break;
    case K_D:
    case K_D_THEN_LIBRARY:
      filter_chunk(F_D, pred, *chunk, verdicts);
      break;
    case K_C:
    case K_C_THEN_LIBRARY:
      filter_chunk(F_C, pred, *chunk, verdicts);
      break;
    default: {
      float largest = 0.0f;
      for (int k = 0; k < NUM_COORDS[pred]; k++) {
        largest = std::max(
            largest, ff::narrow_column(chunk->columns.data() + static_cast<std::size_t>(k) * stride,
                                       count, set.origin[k % DIMENSION[pred]],
                                       chunk->scratch.data() + static_cast<std::size_t>(k) * stride));
      }
      chunk->radius = largest;
      return 0;
    }
  }
  if (kernel == K_DOUBLE_THEN_LIBRARY || kernel == K_D_THEN_LIBRARY || kernel == K_C_THEN_LIBRARY) {
    return ff::finish_with(library, pred, chunk->columns.data(), stride, count, verdicts);
  }
  return 0;
}

// One timed chunk of a kernel: raw counts, the cost of reading the counters
// taken off.
struct TimedChunk {
  long index = 0;  // of the chunk in its stream
  bool kept = false;
  std::uint64_t ns = 0, cycles = 0, instructions = 0;
};

struct Result {
  Pred pred;
  std::string workload;
  Kernel kernel;
  std::vector<TimedChunk> chunks;
  long kept = 0;
  std::uint64_t ns = 0, cycles = 0, instructions = 0;  // over the kept chunks
  long units = 0;      // calls (coordinates for `narrow`) of the kept chunks
  long calls = 0;      // calls of all chunks of this kernel
  long certified = 0;  // of them: certified by the batch kernel
  bool valid = true;
};

// What the calls of one chunk are (counted after the chunk was timed).
struct Composition {
  long zero = 0;               // the determinant is exactly zero
  long behind_first_test = 0;  // the library decides the call behind stages A0 and A
  long not_certified[NUM_FILTERS] = {0, 0, 0};
  // Of the calls a filter does not certify: those the library's first test
  // (stages A0 and A) decides.
  long handed_on_easy[NUM_FILTERS] = {0, 0, 0};
};

// One timed stream: its chunks, in order.
struct StreamRecord {
  Pred pred;
  std::string workload;
  long points = 0;  // of the triangulated point set (0: not a Delaunay stream)
  std::vector<Composition> chunks;
};

CounterSample measure_read_overhead() {
  CounterSample smallest;
  smallest.ns = smallest.cycles = smallest.instructions = UINT64_MAX;
  for (int i = 0; i < 64; i++) {
    const CounterSample before = counters_read();
    const CounterSample after = counters_read();
    smallest.ns = std::min(smallest.ns, after.ns - before.ns);
    smallest.cycles = std::min(smallest.cycles, after.cycles - before.cycles);
    smallest.instructions = std::min(smallest.instructions, after.instructions - before.instructions);
  }
  return smallest;
}
std::uint64_t minus_clamped(std::uint64_t a, std::uint64_t b) { return a > b ? a - b : 0; }

// Times the stream `fill` produces (num_chunks chunks) for one predicate and
// workload: appends one result per kernel, and fills in the chunks of
// `record`.
template <class Fill>
bool measure(const Settings& settings, const CounterInfo& counters,
             const CounterSample& read_overhead, Pred pred, const char* workload,
             const PointSet& set, long num_chunks, Fill&& fill, std::vector<Result>* results,
             StreamRecord* record, std::string* error) {
  const Implementation& library = *find_implementation("library");
  const int coords = NUM_COORDS[pred];
  std::vector<Result> mine(NUM_KERNELS);
  for (int k = 0; k < NUM_KERNELS; k++) {
    mine[static_cast<std::size_t>(k)].pred = pred;
    mine[static_cast<std::size_t>(k)].workload = workload;
    mine[static_cast<std::size_t>(k)].kernel = static_cast<Kernel>(k);
  }
  // Two chunks: the one being timed and the one before it, which warms the
  // kernel up. The first chunk of the stream is only ever a warm-up.
  Chunk first(coords, settings.column_stride, 0);
  Chunk second(coords, settings.column_stride, PLACEMENT_PERIOD / 2);
  Chunk* current = &first;
  Chunk* previous = &second;
  if (!fill(previous->aos.data())) return false;
  lay_out(pred, set, previous);
  std::vector<int> signs(static_cast<std::size_t>(CHUNK_CALLS));
  std::vector<signed char> verdicts(static_cast<std::size_t>(CHUNK_CALLS));
  std::vector<bool> first_test(static_cast<std::size_t>(CHUNK_CALLS));
  long wrong = 0;
  for (long index = 0; index < num_chunks; index++) {
    if (!fill(current->aos.data())) return false;
    lay_out(pred, set, current);
    const Kernel kernel = static_cast<Kernel>((index + settings.rotation) % NUM_KERNELS);
    Result& result = mine[static_cast<std::size_t>(kernel)];

    const int cpu_before = current_cpu();
    const CounterSample start = counters_read();
    run(kernel, pred, library, set, previous);
    const CounterSample before = counters_read();
    const long long checksum = run(kernel, pred, library, set, current);
    const CounterSample after = counters_read();
    const int cpu_after = current_cpu();

    TimedChunk timed;
    timed.index = index;
    timed.kept = cpu_before == cpu_after;
    if (counters.has_core_type) {
      // Warm-up and timed chunk together ran on performance cores.
      timed.kept = timed.kept &&
                   static_cast<double>(after.pcore_cycles - start.pcore_cycles) >=
                       MIN_PCORE_SHARE * static_cast<double>(after.cycles - start.cycles);
    }
    timed.ns = minus_clamped(after.ns - before.ns, read_overhead.ns);
    if (counters.has_cycles) {
      timed.cycles = minus_clamped(after.cycles - before.cycles, read_overhead.cycles);
      timed.instructions =
          minus_clamped(after.instructions - before.instructions, read_overhead.instructions);
    }
    result.chunks.push_back(timed);
    result.calls += CHUNK_CALLS;
    if (timed.kept) {
      result.kept++;
      result.units += kernel == K_NARROW ? CHUNK_CALLS * coords : CHUNK_CALLS;
      result.ns += timed.ns;
      result.cycles += timed.cycles;
      result.instructions += timed.instructions;
    }

    // Untimed: the exact sign of every call of the chunk and the stage that
    // decides it, from other code than the timed kernels call.
    Composition composition;
    long long expected = 0;
    for (std::size_t i = 0; i < signs.size(); i++) {
      int stage = -1;
      signs[i] = sign_of(staged_library_call(
          pred, current->aos.data() + i * static_cast<std::size_t>(coords), &stage));
      expected += signs[i];
      first_test[i] = stage == STAGE_A0 || stage == STAGE_A;
      composition.zero += signs[i] == 0;
      composition.behind_first_test += !first_test[i];
    }
    if (kernel == K_LIBRARY || kernel == K_DOUBLE_THEN_LIBRARY || kernel == K_D_THEN_LIBRARY ||
        kernel == K_C_THEN_LIBRARY) {
      if (checksum != expected) wrong++;
    }
    if (kernel != K_LIBRARY && kernel != K_NARROW) {
      for (std::size_t i = 0; i < signs.size(); i++) {
        const int verdict = current->verdicts.data()[i];
        if (verdict != ff::CANNOT_TELL) {
          result.certified++;
          if (verdict != signs[i]) wrong++;
        }
      }
    }
    if (kernel == K_NARROW &&
        std::memcmp(current->scratch.data(), current->narrowed.data(),
                    current->narrowed.size() * sizeof(float)) != 0 &&
        !set.per_call) {
      wrong++;
    }
    // Untimed: what each of the three filters says about the chunk, whichever
    // kernel was timed on it.
    for (int filter = 0; filter < NUM_FILTERS; filter++) {
      filter_chunk(static_cast<Filter>(filter), pred, *current, verdicts.data());
      for (std::size_t i = 0; i < signs.size(); i++) {
        if (verdicts[i] == ff::CANNOT_TELL) {
          composition.not_certified[filter]++;
          composition.handed_on_easy[filter] += first_test[i];
        } else if (verdicts[i] != signs[i]) {
          wrong++;
        }
      }
    }
    record->chunks.push_back(composition);
    std::swap(current, previous);
  }
  if (wrong != 0) {
    *error = std::string(PRED_NAME[pred]) + "/" + workload +
             ": a certified sign or a sum of signs is not the exact one";
    return false;
  }
  for (Result& result : mine) {
    result.valid = !result.chunks.empty() &&
                   static_cast<double>(result.kept) >=
                       MIN_KEPT_CHUNKS * static_cast<double>(result.chunks.size());
    results->push_back(result);
  }
  return true;
}

void write_json(std::FILE* out, const Settings& settings, const CounterInfo& counters,
                const CounterSample& read_overhead, const Machine& machine, const std::string& qos,
                const std::vector<Result>& results, const std::vector<StreamRecord>& streams) {
  char date[32] = "unknown";
  const std::time_t now = std::time(nullptr);
  if (const std::tm* utc = std::gmtime(&now)) std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%SZ", utc);
  std::fprintf(out, "{\n  \"context\": {\n");
  std::fprintf(out, "    \"experiment\": \"float32 first filters (issue 91): batch kernels\",\n");
  std::fprintf(out, "    \"num_cpus\": %d,\n    \"cpu\": \"%s\",\n    \"hardware_model\": \"%s\",\n",
               machine.num_cpus, json_escape(machine.cpu).c_str(),
               json_escape(machine.model).c_str());
  std::fprintf(out, "    \"performance_cores\": %d,\n    \"efficiency_cores\": %d,\n",
               machine.performance_cores, machine.efficiency_cores);
  std::fprintf(out, "    \"l1d_cache_bytes\": %ld,\n    \"page_bytes\": %ld,\n",
               machine.l1d_cache_bytes, machine.page_bytes);
  std::fprintf(out, "    \"os\": \"%s\",\n    \"arch\": \"%s\",\n", json_escape(machine.os).c_str(),
               json_escape(machine.arch).c_str());
  std::fprintf(out, "    \"library_build_type\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_BUILD_TYPE).c_str());
  std::fprintf(out, "    \"cxx_compiler\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_CXX_COMPILER).c_str());
  std::fprintf(out, "    \"cxx_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_CXX_FLAGS).c_str());
  std::fprintf(out, "    \"strict_fp_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_STRICT_FP_FLAGS).c_str());
  std::fprintf(out, "    \"git_revision\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_GIT_REVISION).c_str());
  std::fprintf(out, "    \"git_dirty\": %s,\n", SHEWCHUK_BENCH_GIT_DIRTY ? "true" : "false");
  // "buffers": what the program did with every array of a chunk when it took
  // it (SHEWCHUK_BENCH_BUFFERS, placement.h), in the words bench_predicates
  // has for its buffers under "placement".
  std::fprintf(out,
               "    \"kernels\": \"%s\",\n    \"buffers\": \"" SHEWCHUK_BENCH_BUFFERS "\",\n",
               ff::batch_backend());
  std::fprintf(out, "    \"counters\": \"%s\",\n", counters.backend.c_str());
  std::fprintf(out, "    \"counters_fallback_reason\": \"%s\",\n",
               json_escape(counters.fallback_reason).c_str());
  std::fprintf(out, "    \"primary_metric\": \"%s\",\n", counters.has_cycles ? "cycles" : "ns");
  std::fprintf(out, "    \"core_type_filter\": %s,\n", counters.has_core_type ? "true" : "false");
  std::fprintf(out, "    \"scheduling_request\": \"%s\",\n", qos.c_str());
  std::fprintf(out,
               "    \"read_overhead\": {\"cycles\": %" PRIu64 ", \"instructions\": %" PRIu64
               ", \"ns\": %" PRIu64 "},\n",
               counters.has_cycles ? read_overhead.cycles : 0,
               counters.has_cycles ? read_overhead.instructions : 0, read_overhead.ns);
  std::fprintf(out, "    \"chunk_calls\": %ld,\n    \"column_stride\": %ld,\n", CHUNK_CALLS,
               settings.column_stride);
  std::fprintf(out, "    \"num_kernels\": %d,\n    \"rotation\": %d,\n",
               static_cast<int>(NUM_KERNELS), settings.rotation);
  std::fprintf(out, "    \"protocol\": \"single pass over never-repeated inputs, one process; "
                    "chunk i is timed with kernel (i + rotation) mod %d, after the same kernel "
                    "ran on chunk i - 1\",\n",
               static_cast<int>(NUM_KERNELS));
  std::fprintf(out, "    \"seed\": %" PRIu64 ",\n    \"scale\": %g,\n    \"date\": \"%s\"\n  },\n",
               settings.seed, settings.scale, date);

  // The streams: what the calls of every chunk are.
  std::fprintf(out, "  \"streams\": [\n");
  for (std::size_t s = 0; s < streams.size(); s++) {
    const StreamRecord& stream = streams[s];
    std::fprintf(out,
                 "    {\"predicate\": \"%s\", \"workload\": \"%s\", \"points\": %ld, "
                 "\"chunks\": %zu,\n",
                 PRED_NAME[stream.pred], stream.workload.c_str(), stream.points,
                 stream.chunks.size());
    const auto list = [&](const char* name, long Composition::* member, const char* end) {
      std::fprintf(out, "     \"%s\": [", name);
      for (std::size_t i = 0; i < stream.chunks.size(); i++) {
        std::fprintf(out, "%s%ld", i ? ", " : "", stream.chunks[i].*member);
      }
      std::fprintf(out, "]%s\n", end);
    };
    list("chunk_zero", &Composition::zero, ",");
    list("chunk_behind_first_test", &Composition::behind_first_test, ",");
    const auto per_filter = [&](const char* name, long (Composition::*member)[NUM_FILTERS],
                                const char* end) {
      std::fprintf(out, "     \"%s\": {\n", name);
      for (int filter = 0; filter < NUM_FILTERS; filter++) {
        std::fprintf(out, "       \"%s\": [", FILTER_NAME[filter]);
        for (std::size_t i = 0; i < stream.chunks.size(); i++) {
          std::fprintf(out, "%s%ld", i ? ", " : "", (stream.chunks[i].*member)[filter]);
        }
        std::fprintf(out, "]%s\n", filter + 1 < NUM_FILTERS ? "," : "");
      }
      std::fprintf(out, "     }%s\n", end);
    };
    per_filter("chunk_not_certified", &Composition::not_certified, ",");
    per_filter("chunk_handed_on_easy", &Composition::handed_on_easy,
               s + 1 < streams.size() ? "}," : "}");
  }
  std::fprintf(out, "  ],\n");

  std::fprintf(out, "  \"benchmarks\": [\n");
  for (std::size_t i = 0; i < results.size(); i++) {
    const Result& r = results[i];
    const double units = r.units > 0 ? static_cast<double>(r.units) : 1.0;
    const long chunk_units =
        r.kernel == K_NARROW ? CHUNK_CALLS * NUM_COORDS[r.pred] : CHUNK_CALLS;
    std::fprintf(out,
                 "    {\"name\": \"%s/%s/%s\", \"predicate\": \"%s\", \"workload\": \"%s\", "
                 "\"kernel\": \"%s\", \"unit\": \"%s\",\n     \"chunks\": %zu, \"kept_chunks\": %ld, "
                 "\"chunk_units\": %ld, \"calls\": %ld, \"certified\": %ld, \"valid\": %s, "
                 "\"ns\": %.6f",
                 PRED_NAME[r.pred], r.workload.c_str(), KERNEL_NAME[r.kernel], PRED_NAME[r.pred],
                 r.workload.c_str(), KERNEL_NAME[r.kernel],
                 r.kernel == K_NARROW ? "coordinate" : "call", r.chunks.size(), r.kept,
                 chunk_units, r.calls, r.certified, r.valid ? "true" : "false",
                 static_cast<double>(r.ns) / units);
    if (counters.has_cycles) {
      std::fprintf(out, ", \"cycles\": %.6f, \"instructions\": %.6f",
                   static_cast<double>(r.cycles) / units, static_cast<double>(r.instructions) / units);
    }
    // The raw counts of every chunk of this kernel.
    const auto list = [&](const char* name, auto&& value) {
      std::fprintf(out, ",\n     \"%s\": [", name);
      for (std::size_t c = 0; c < r.chunks.size(); c++) {
        std::fprintf(out, "%s%" PRIu64, c ? ", " : "", static_cast<std::uint64_t>(value(r.chunks[c])));
      }
      std::fprintf(out, "]");
    };
    list("chunk_index", [](const TimedChunk& c) { return c.index; });
    list("chunk_kept", [](const TimedChunk& c) { return c.kept ? 1 : 0; });
    list("chunk_ns", [](const TimedChunk& c) { return c.ns; });
    if (counters.has_cycles) {
      list("chunk_cycles", [](const TimedChunk& c) { return c.cycles; });
      list("chunk_instructions", [](const TimedChunk& c) { return c.instructions; });
    }
    std::fprintf(out, "}%s\n", i + 1 < results.size() ? "," : "");
  }
  std::fprintf(out, "  ]\n}\n");
}

void print_table(const CounterInfo& counters, const std::vector<Result>& results) {
  std::printf("%-9s %-24s %-20s %7s %12s %10s\n", "predicate", "workload", "kernel", "chunks",
              counters.has_cycles ? "cycles/unit" : "ns/unit", "certified");
  for (const Result& r : results) {
    const double units = r.units > 0 ? static_cast<double>(r.units) : 1.0;
    const double cost = static_cast<double>(counters.has_cycles ? r.cycles : r.ns) / units;
    char certified[32] = "";
    if (r.kernel != K_LIBRARY && r.kernel != K_NARROW && r.calls > 0) {
      std::snprintf(certified, sizeof certified, "%.4f%%",
                    100.0 * static_cast<double>(r.certified) / static_cast<double>(r.calls));
    }
    std::printf("%-9s %-24s %-20s %3ld/%-3zu %12.2f %10s%s\n", PRED_NAME[r.pred],
                r.workload.c_str(), KERNEL_NAME[r.kernel], r.kept, r.chunks.size(), cost, certified,
                r.valid ? "" : "  INVALID");
  }
}

int usage() {
  std::printf(
      "usage: float_filter_bench [--pred LIST] [--workload LIST] [--scale F] [--seed N]\n"
      "                          [--rotation R] [--column-stride N] [--wall-clock] [--smoke]\n"
      "                          [--list] [--out FILE]\n"
      "Times the batch kernels of the experiment of issue 91 and the library's scalar\n"
      "call. --workload takes any workload of the standard suite and any Delaunay\n"
      "stream (--list prints them; default: uniform, mix_easy, delaunay2d_uniform,\n"
      "delaunay3d_uniform). --rotation R (0 to %d): chunk i is timed with kernel\n"
      "(i + R) mod %d. --column-stride N (at least %ld): the columns of a chunk are N\n"
      "values apart. See the comment at the top of bench/float_filter_bench.cpp.\n",
      static_cast<int>(NUM_KERNELS) - 1, static_cast<int>(NUM_KERNELS), CHUNK_CALLS);
  return EXIT_USAGE;
}

}  // namespace

int main(int argc, char** argv) {
  Settings settings;
  std::vector<std::string> preds, workloads;
  bool wall_clock = false, list = false;
  const char* out_path = nullptr;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == "--pred" && has_value) {
      preds = split(argv[++i]);
    } else if (arg == "--workload" && has_value) {
      workloads = split(argv[++i]);
    } else if (arg == "--scale" && has_value) {
      settings.scale = std::atof(argv[++i]);
    } else if (arg == "--seed" && has_value) {
      settings.seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--rotation" && has_value) {
      settings.rotation = std::atoi(argv[++i]);
    } else if (arg == "--column-stride" && has_value) {
      settings.column_stride = std::atol(argv[++i]);
    } else if (arg == "--wall-clock") {
      wall_clock = true;
    } else if (arg == "--smoke") {
      settings.smoke = true;
      settings.scale = 0.07;
    } else if (arg == "--list") {
      list = true;
    } else if (arg == "--out" && has_value) {
      out_path = argv[++i];
    } else {
      return usage();
    }
  }
  if (list) {
    std::printf("kernels:");
    for (const char* name : KERNEL_NAME) std::printf(" %s", name);
    std::printf("\nworkloads of the standard suite:");
    for (const WorkloadSpec& workload : all_workloads()) std::printf(" %s", workload.name);
    std::printf("\nDelaunay streams:");
    for (const WorkloadSpec& workload : delaunay_workloads()) {
      if (workload.dimension != 0) std::printf(" %s", workload.name);
    }
    std::printf("\n");
    return 0;
  }
  if (workloads.empty()) {
    for (const char* name : DEFAULT_WORKLOADS) workloads.push_back(name);
  }
  for (const std::string& name : workloads) {
    if (!find_standard(name) && !find_delaunay(name)) {
      std::fprintf(stderr, "unknown workload '%s' (--list prints them)\n", name.c_str());
      return EXIT_USAGE;
    }
  }
  for (const std::string& name : preds) {
    bool known = false;
    for (int p = 0; p < NUM_PREDS; p++) known = known || name == PRED_NAME[p];
    if (!known) {
      std::fprintf(stderr, "unknown predicate '%s'\n", name.c_str());
      return EXIT_USAGE;
    }
  }
  if (!(settings.scale > 0.0)) {
    std::fprintf(stderr, "--scale must be positive\n");
    return EXIT_USAGE;
  }
  if (settings.rotation < 0 || settings.rotation >= NUM_KERNELS) {
    std::fprintf(stderr, "--rotation must be 0 to %d\n", static_cast<int>(NUM_KERNELS) - 1);
    return EXIT_USAGE;
  }
  if (settings.column_stride < CHUNK_CALLS || settings.column_stride > 16 * CHUNK_CALLS) {
    std::fprintf(stderr, "--column-stride must be %ld to %ld\n", CHUNK_CALLS, 16 * CHUNK_CALLS);
    return EXIT_USAGE;
  }

  initialize_implementations();
  const std::string qos = request_performance_cores();
  const CounterInfo& counters = counters_init(wall_clock);
  wait_for_performance_core(MIN_PCORE_SHARE);
  const CounterSample read_overhead = measure_read_overhead();
  const Machine machine = describe_machine();
  // At least two chunks per kernel, and one more to warm the first one up.
  const long planned = std::max<long>(
      2 * NUM_KERNELS, std::lround(static_cast<double>(STREAM_CALLS) * settings.scale) / CHUNK_CALLS);
  const std::size_t chunk_cases = static_cast<std::size_t>(CHUNK_CALLS);

  std::vector<Result> results;
  std::vector<StreamRecord> streams;
  std::string error;
  bool failed = false;
  const auto selected = [&](int p) { return preds.empty() || contains(preds, PRED_NAME[p]); };
  // --- Standard workloads: independent calls, each its own point set
  for (const WorkloadSpec& spec : all_workloads()) {
    if (!contains(workloads, spec.name)) continue;
    for (int p = 0; p < NUM_PREDS && !failed; p++) {
      if (!selected(p) || spec.calls[p] == 0) continue;
      const Pred pred = static_cast<Pred>(p);
      const long chunks = std::min(
          planned, std::max<long>(2 * NUM_KERNELS, STANDARD_CALLS_FACTOR * spec.calls[p] / CHUNK_CALLS));
      WorkloadStream stream(spec, pred, settings.seed);
      if (!stream.ok() || !stream.prepare(static_cast<std::size_t>((chunks + 1) * CHUNK_CALLS))) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], spec.name, stream.error().c_str());
        failed = true;
        break;
      }
      const PointSet per_call;
      streams.push_back({pred, spec.name, 0, {}});
      if (!measure(settings, counters, read_overhead, pred, spec.name, per_call, chunks,
                   [&](double* out) { return stream.fill(out, chunk_cases); }, &results,
                   &streams.back(), &error)) {
        std::fprintf(stderr, "ERROR: %s/%s: %s%s\n", PRED_NAME[p], spec.name, error.c_str(),
                     stream.error().c_str());
        failed = true;
      }
    }
  }
  // --- Delaunay streams: one point set for the whole stream. Workload by
  // workload, so that the two predicates of a triangulation share its trace.
  for (const WorkloadSpec& spec : delaunay_workloads()) {
    if (spec.dimension == 0 || !contains(workloads, spec.name)) continue;
    const long cap = spec.dimension == 2 ? DELAUNAY_2D_POINTS : DELAUNAY_3D_POINTS;
    // A set the suite keeps smaller than the cap is triangulated whole at
    // every scale up to 1: a part of it makes too few calls.
    const double scale =
        spec.points <= cap ? std::max(settings.scale, 1.0)
                           : std::max(settings.scale, DELAUNAY_MIN_SCALE) *
                                 static_cast<double>(cap) / static_cast<double>(spec.points);
    // The point set of the stream: its box and radius, for variant C.
    PointSet set;
    set.per_call = false;
    long num_points = 0;
    {
      const std::vector<double> points =
          make_point_set(spec.point_set, spec.dimension, delaunay_points(spec, scale), settings.seed);
      num_points = static_cast<long>(points.size()) / spec.dimension;
      double low[3], high[3];
      ff::bounding_box(points.data(), num_points, spec.dimension, low, high);
      float radius = 0.0f;
      for (int axis = 0; axis < spec.dimension; axis++) {
        set.origin[axis] = ff::centre_of(low[axis], high[axis]);
      }
      for (std::size_t i = 0; i < points.size(); i++) {
        radius = std::max(radius, std::fabs(ff::narrow_coordinate(
                                      points[i], set.origin[i % static_cast<std::size_t>(spec.dimension)])));
      }
      set.alpha = ff::alpha_of_radius(radius);
    }
    for (int p = 0; p < NUM_PREDS && !failed; p++) {
      if (!selected(p) || spec.calls[p] == 0) continue;
      const Pred pred = static_cast<Pred>(p);
      DelaunayStream stream(spec, pred, settings.seed, scale, false);
      if (!stream.trace()) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], spec.name, stream.error().c_str());
        failed = true;
        break;
      }
      // As many chunks as planned, or as the triangulation has; spread over
      // the whole stream.
      const long chunks = std::min(planned, stream.available() / CHUNK_CALLS - 1);
      if (chunks < NUM_KERNELS) {
        std::fprintf(stderr, "ERROR: %s/%s: the triangulation makes too few calls at this scale\n",
                     PRED_NAME[p], spec.name);
        failed = true;
        break;
      }
      const long stride = (stream.available() - (chunks + 1) * CHUNK_CALLS) / (chunks + 1);
      if (!stream.prepare(static_cast<std::size_t>((chunks + 1) * (CHUNK_CALLS + stride)))) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], spec.name, stream.error().c_str());
        failed = true;
        break;
      }
      streams.push_back({pred, spec.name, num_points, {}});
      if (!measure(settings, counters, read_overhead, pred, spec.name, set, chunks,
                   [&](double* out) {
                     return stream.fill(out, chunk_cases) &&
                            stream.skip(static_cast<std::size_t>(stride));
                   },
                   &results, &streams.back(), &error)) {
        std::fprintf(stderr, "ERROR: %s/%s: %s%s\n", PRED_NAME[p], spec.name, error.c_str(),
                     stream.error().c_str());
        failed = true;
      }
    }
  }
  if (failed) return EXIT_WRONG;

  if (out_path) {
    std::FILE* out = std::fopen(out_path, "w");
    if (!out) {
      std::fprintf(stderr, "cannot write %s\n", out_path);
      return EXIT_USAGE;
    }
    write_json(out, settings, counters, read_overhead, machine, qos, results, streams);
    std::fclose(out);
    print_table(counters, results);
  } else {
    write_json(stdout, settings, counters, read_overhead, machine, qos, results, streams);
  }
  bool all_valid = true;
  for (const Result& result : results) all_valid = all_valid && result.valid;
  return all_valid || settings.smoke ? 0 : EXIT_INVALID;
}
