// EXPERIMENT (issue 91): what the batch kernels of float_filter_kernels.h
// cost, next to the library's scalar call on the same kind of input.
//
//   float_filter_bench [--pred LIST] [--workload LIST] [--scale F] [--seed N]
//                      [--wall-clock] [--smoke] [--out FILE]
//
// The protocol is that of docs/benchmarking.md: CPU cycles; one pass of one
// process over inputs it has never seen (repetitions are new processes,
// tools/float_filter_bench.py); chunks measured separately and kept only if
// they ran on one performance core, warm; whole-pass totals; a checksum.
//
// What is timed. A stream of calls of one predicate (a workload of the
// standard suite, or a Delaunay call stream) is cut into chunks of
// CHUNK_CALLS calls, each chunk is laid out as structure-of-arrays columns
// (untimed), and chunk i is given to kernel i mod NUM_KERNELS, so that the
// kernels see inputs of the same kind and no kernel sees an input twice:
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
// Right before a chunk is timed, the same kernel runs on the chunk before it
// (which another kernel was timed on): the warm-up. Afterwards, untimed, the
// library's test-only build gives the exact sign of every call of the chunk:
// a certified verdict that is not that sign, or a wrong sum of signs, is an
// error (exit status 1).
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
#include "point_sets.h"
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

// Calls per chunk, and calls of a stream at scale 1 (16 chunks per kernel).
const long CHUNK_CALLS = 8192;
const long STREAM_CALLS = 1L << 20;
// A result is valid if at least this share of its chunks was kept.
const double MIN_KEPT_CHUNKS = 0.25;
const double MIN_PCORE_SHARE = 0.999;
// The points of the Delaunay streams at scale 1, as a share of the suite's:
// enough for STREAM_CALLS calls of either predicate. Below
// DELAUNAY_MIN_SCALE the point sets do not shrink any further, so that a
// triangulation still makes the calls of the smallest pass.
const double DELAUNAY_2D_SHARE = 0.25, DELAUNAY_3D_SHARE = 0.65, DELAUNAY_MIN_SCALE = 0.16;

struct Machine {
  std::string cpu = "unknown", model = "unknown", os = "unknown", arch = "unknown";
  int num_cpus = 0, performance_cores = 0, efficiency_cores = 0;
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
    int value = 0;
    std::size_t size = sizeof value;
    return sysctlbyname(name, &value, &size, nullptr, 0) == 0 ? value : 0;
  };
  machine.cpu = text("machdep.cpu.brand_string");
  machine.model = text("hw.model");
  machine.os = "macOS " + text("kern.osproductversion");
  machine.performance_cores = number("hw.perflevel0.physicalcpu");
  machine.efficiency_cores = number("hw.perflevel1.physicalcpu");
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
  return items.empty() || std::find(items.begin(), items.end(), name) != items.end();
}

// One chunk, laid out for every kernel.
struct Chunk {
  std::vector<double> aos;       // call after call (the library's loop)
  std::vector<double> columns;   // structure of arrays, stride CHUNK_CALLS
  std::vector<float> narrowed;   // the same in binary32, around the origin
  std::vector<float> scratch;    // where the kernel `narrow` writes
  std::vector<float> alpha;      // per call
  std::vector<signed char> verdicts;
  float radius = 0.0f;           // what the kernel `narrow` returns

  explicit Chunk(int coords)
      : aos(static_cast<std::size_t>(CHUNK_CALLS * coords)),
        columns(aos.size()),
        narrowed(aos.size()),
        scratch(aos.size()),
        alpha(static_cast<std::size_t>(CHUNK_CALLS)),
        verdicts(static_cast<std::size_t>(CHUNK_CALLS)) {}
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
  const std::size_t stride = static_cast<std::size_t>(CHUNK_CALLS);
  for (std::size_t i = 0; i < stride; i++) {
    const double* c = chunk->aos.data() + i * static_cast<std::size_t>(coords);
    double origin[3] = {set.origin[0], set.origin[1], set.origin[2]};
    if (set.per_call) {
      double low[3], high[3];
      ff::bounding_box(c, NUM_POINTS[pred], dimension, low, high);
      for (int axis = 0; axis < dimension; axis++) origin[axis] = ff::centre_of(low[axis], high[axis]);
    }
    float narrowed[MAX_COORDS];
    const float largest = ff::narrow_call(pred, c, origin, narrowed);
    chunk->alpha[i] = set.per_call ? ff::alpha_of_radius(largest) : set.alpha;
    for (int k = 0; k < coords; k++) {
      chunk->columns[static_cast<std::size_t>(k) * stride + i] = c[k];
      chunk->narrowed[static_cast<std::size_t>(k) * stride + i] = narrowed[k];
    }
  }
}

// Runs one kernel on a chunk. Returns the sum of the signs it found (0 for
// `narrow`); the verdicts of a batch kernel are left in chunk->verdicts.
long long run(Kernel kernel, Pred pred, const Implementation& library, const PointSet& set,
              Chunk* chunk) {
  const std::size_t count = static_cast<std::size_t>(CHUNK_CALLS), stride = count;
  signed char* verdicts = chunk->verdicts.data();
  switch (kernel) {
    case K_LIBRARY:
      return run_kernel(library, pred, Mode::Throughput, chunk->aos.data(), nullptr, count);
    case K_DOUBLE:
    case K_DOUBLE_THEN_LIBRARY:
      ff::batch_double(pred, chunk->columns.data(), stride, count, verdicts);
      break;
    case K_D:
    case K_D_THEN_LIBRARY:
      ff::batch_d(pred, chunk->columns.data(), stride, count, verdicts);
      break;
    case K_C:
    case K_C_THEN_LIBRARY:
      ff::batch_c(pred, chunk->narrowed.data(), stride, chunk->alpha.data(), count, verdicts);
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

struct Result {
  Pred pred;
  std::string workload;
  Kernel kernel;
  long chunks = 0, kept = 0;
  std::uint64_t ns = 0, cycles = 0, instructions = 0;  // over the kept chunks
  long units = 0;      // calls (coordinates for `narrow`) of the kept chunks
  long calls = 0;      // calls of all chunks of this kernel
  long certified = 0;  // of them: certified by the batch kernel
  long wrong = 0;      // verdicts or sums of signs that are not the exact ones
  bool valid = true;
};

struct Settings {
  double scale = 1.0;
  std::uint64_t seed = 0;
  bool smoke = false;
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
// workload: appends one result per kernel.
template <class Fill>
bool measure(const CounterInfo& counters, const CounterSample& read_overhead, Pred pred,
             const char* workload, const PointSet& set, long num_chunks, Fill&& fill,
             std::vector<Result>* results, std::string* error) {
  const Implementation& library = *find_implementation("library");
  const Implementation& exact = *find_implementation("library_hooked");
  const int coords = NUM_COORDS[pred];
  std::vector<Result> mine(NUM_KERNELS);
  for (int k = 0; k < NUM_KERNELS; k++) {
    mine[static_cast<std::size_t>(k)].pred = pred;
    mine[static_cast<std::size_t>(k)].workload = workload;
    mine[static_cast<std::size_t>(k)].kernel = static_cast<Kernel>(k);
  }
  // Two chunks: the one being timed and the one before it, which warms the
  // kernel up. The first chunk of the stream is only ever a warm-up.
  Chunk first(coords), second(coords);
  Chunk* current = &first;
  Chunk* previous = &second;
  if (!fill(previous->aos.data())) return false;
  lay_out(pred, set, previous);
  std::vector<int> signs(static_cast<std::size_t>(CHUNK_CALLS));
  for (long index = 0; index < num_chunks; index++) {
    if (!fill(current->aos.data())) return false;
    lay_out(pred, set, current);
    const Kernel kernel = static_cast<Kernel>(index % NUM_KERNELS);
    Result& result = mine[static_cast<std::size_t>(kernel)];

    const int cpu_before = current_cpu();
    const CounterSample start = counters_read();
    run(kernel, pred, library, set, previous);
    const CounterSample before = counters_read();
    const long long checksum = run(kernel, pred, library, set, current);
    const CounterSample after = counters_read();
    const int cpu_after = current_cpu();

    bool kept = cpu_before == cpu_after;
    if (counters.has_core_type) {
      // Warm-up and timed chunk together ran on performance cores.
      kept = kept && static_cast<double>(after.pcore_cycles - start.pcore_cycles) >=
                         MIN_PCORE_SHARE * static_cast<double>(after.cycles - start.cycles);
    }
    result.chunks++;
    result.calls += CHUNK_CALLS;
    if (kept) {
      result.kept++;
      result.units += kernel == K_NARROW ? CHUNK_CALLS * coords : CHUNK_CALLS;
      result.ns += minus_clamped(after.ns - before.ns, read_overhead.ns);
      if (counters.has_cycles) {
        result.cycles += minus_clamped(after.cycles - before.cycles, read_overhead.cycles);
        result.instructions +=
            minus_clamped(after.instructions - before.instructions, read_overhead.instructions);
      }
    }

    // Untimed: the exact signs of the chunk, from other code than the timed
    // kernels call.
    long long expected = 0;
    for (std::size_t i = 0; i < signs.size(); i++) {
      signs[i] = sign_of(exact.call(pred, current->aos.data() + i * static_cast<std::size_t>(coords)));
      expected += signs[i];
    }
    if (kernel == K_LIBRARY || kernel == K_DOUBLE_THEN_LIBRARY || kernel == K_D_THEN_LIBRARY ||
        kernel == K_C_THEN_LIBRARY) {
      if (checksum != expected) result.wrong++;
    }
    if (kernel != K_LIBRARY && kernel != K_NARROW) {
      for (std::size_t i = 0; i < signs.size(); i++) {
        const int verdict = current->verdicts[i];
        if (verdict != ff::CANNOT_TELL) {
          result.certified++;
          if (verdict != signs[i]) result.wrong++;
        }
      }
    }
    if (kernel == K_NARROW &&
        std::memcmp(current->scratch.data(), current->narrowed.data(),
                    current->narrowed.size() * sizeof(float)) != 0 &&
        !set.per_call) {
      result.wrong++;
    }
    std::swap(current, previous);
  }
  for (Result& result : mine) {
    result.valid = static_cast<double>(result.kept) >= MIN_KEPT_CHUNKS * static_cast<double>(result.chunks);
    if (result.wrong != 0) {
      *error = std::string(PRED_NAME[pred]) + "/" + workload + "/" + KERNEL_NAME[result.kernel] +
               ": a certified sign or a sum of signs is not the exact one";
      return false;
    }
    results->push_back(result);
  }
  return true;
}

void write_json(std::FILE* out, const Settings& settings, const CounterInfo& counters,
                const CounterSample& read_overhead, const Machine& machine, const std::string& qos,
                const std::vector<Result>& results) {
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
  std::fprintf(out, "    \"os\": \"%s\",\n    \"arch\": \"%s\",\n", json_escape(machine.os).c_str(),
               json_escape(machine.arch).c_str());
  std::fprintf(out, "    \"library_build_type\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_BUILD_TYPE).c_str());
  std::fprintf(out, "    \"cxx_compiler\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_CXX_COMPILER).c_str());
  std::fprintf(out, "    \"cxx_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_CXX_FLAGS).c_str());
  std::fprintf(out, "    \"strict_fp_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_STRICT_FP_FLAGS).c_str());
  std::fprintf(out, "    \"git_revision\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_GIT_REVISION).c_str());
  std::fprintf(out, "    \"git_dirty\": %s,\n", SHEWCHUK_BENCH_GIT_DIRTY ? "true" : "false");
  std::fprintf(out, "    \"kernels\": \"%s\",\n", ff::batch_backend());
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
  std::fprintf(out, "    \"chunk_calls\": %ld,\n", CHUNK_CALLS);
  std::fprintf(out, "    \"protocol\": \"single pass over never-repeated inputs, one process; "
                    "chunk i is timed with kernel i mod %d, after the same kernel ran on chunk "
                    "i - 1\",\n",
               static_cast<int>(NUM_KERNELS));
  std::fprintf(out, "    \"seed\": %" PRIu64 ",\n    \"scale\": %g,\n    \"date\": \"%s\"\n  },\n",
               settings.seed, settings.scale, date);
  std::fprintf(out, "  \"benchmarks\": [\n");
  for (std::size_t i = 0; i < results.size(); i++) {
    const Result& r = results[i];
    const double units = r.units > 0 ? static_cast<double>(r.units) : 1.0;
    std::fprintf(out,
                 "    {\"name\": \"%s/%s/%s\", \"predicate\": \"%s\", \"workload\": \"%s\", "
                 "\"kernel\": \"%s\", \"unit\": \"%s\",\n     \"chunks\": %ld, \"kept_chunks\": %ld, "
                 "\"calls\": %ld, \"certified\": %ld, \"valid\": %s, \"ns\": %.6f",
                 PRED_NAME[r.pred], r.workload.c_str(), KERNEL_NAME[r.kernel], PRED_NAME[r.pred],
                 r.workload.c_str(), KERNEL_NAME[r.kernel],
                 r.kernel == K_NARROW ? "coordinate" : "call", r.chunks, r.kept, r.calls,
                 r.certified, r.valid ? "true" : "false", static_cast<double>(r.ns) / units);
    if (counters.has_cycles) {
      std::fprintf(out, ", \"cycles\": %.6f, \"instructions\": %.6f",
                   static_cast<double>(r.cycles) / units, static_cast<double>(r.instructions) / units);
    }
    std::fprintf(out, "}%s\n", i + 1 < results.size() ? "," : "");
  }
  std::fprintf(out, "  ]\n}\n");
}

void print_table(const CounterInfo& counters, const std::vector<Result>& results) {
  std::printf("%-9s %-20s %-20s %7s %12s %10s\n", "predicate", "workload", "kernel", "chunks",
              counters.has_cycles ? "cycles/unit" : "ns/unit", "certified");
  for (const Result& r : results) {
    const double units = r.units > 0 ? static_cast<double>(r.units) : 1.0;
    const double cost = static_cast<double>(counters.has_cycles ? r.cycles : r.ns) / units;
    char certified[32] = "";
    if (r.kernel != K_LIBRARY && r.kernel != K_NARROW) {
      std::snprintf(certified, sizeof certified, "%.4f%%",
                    100.0 * static_cast<double>(r.certified) / static_cast<double>(r.calls));
    }
    std::printf("%-9s %-20s %-20s %3ld/%-3ld %12.2f %10s%s\n", PRED_NAME[r.pred],
                r.workload.c_str(), KERNEL_NAME[r.kernel], r.kept, r.chunks, cost, certified,
                r.valid ? "" : "  INVALID");
  }
}

}  // namespace

int main(int argc, char** argv) {
  Settings settings;
  std::vector<std::string> preds, workloads;
  bool wall_clock = false;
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
    } else if (arg == "--wall-clock") {
      wall_clock = true;
    } else if (arg == "--smoke") {
      settings.smoke = true;
      settings.scale = 0.07;
    } else if (arg == "--out" && has_value) {
      out_path = argv[++i];
    } else {
      std::printf(
          "usage: float_filter_bench [--pred LIST] [--workload LIST] [--scale F] [--seed N]\n"
          "                          [--wall-clock] [--smoke] [--out FILE]\n"
          "Times the batch kernels of the experiment of issue 91 and the library's scalar\n"
          "call on the workloads uniform, mix_easy, delaunay2d_uniform and\n"
          "delaunay3d_uniform (default: all). See the comment at the top of\n"
          "bench/float_filter_bench.cpp.\n");
      return EXIT_USAGE;
    }
  }
  static const char* const STANDARD[] = {"uniform", "mix_easy"};
  static const char* const DELAUNAY[] = {"delaunay2d_uniform", "delaunay3d_uniform"};
  for (const std::string& name : workloads) {
    if (name != STANDARD[0] && name != STANDARD[1] && name != DELAUNAY[0] && name != DELAUNAY[1]) {
      std::fprintf(stderr, "unknown workload '%s'\n", name.c_str());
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

  initialize_implementations();
  const std::string qos = request_performance_cores();
  const CounterInfo& counters = counters_init(wall_clock);
  wait_for_performance_core(MIN_PCORE_SHARE);
  const CounterSample read_overhead = measure_read_overhead();
  const Machine machine = describe_machine();
  // At least two chunks per kernel, and one more to warm the first one up.
  const long num_chunks = std::max<long>(
      2 * NUM_KERNELS, std::lround(static_cast<double>(STREAM_CALLS) * settings.scale) / CHUNK_CALLS);
  const std::size_t chunk_cases = static_cast<std::size_t>(CHUNK_CALLS);

  std::vector<Result> results;
  std::string error;
  bool failed = false;
  for (int p = 0; p < NUM_PREDS && !failed; p++) {
    if (!contains(preds, PRED_NAME[p])) continue;
    const Pred pred = static_cast<Pred>(p);
    // --- Standard workloads: independent calls, each its own point set
    for (const char* name : STANDARD) {
      if (!contains(workloads, name)) continue;
      const WorkloadSpec* spec = nullptr;
      for (const WorkloadSpec& workload : all_workloads()) {
        if (std::strcmp(workload.name, name) == 0) spec = &workload;
      }
      WorkloadStream stream(*spec, pred, settings.seed);
      if (!stream.ok() ||
          !stream.prepare(static_cast<std::size_t>((num_chunks + 1) * CHUNK_CALLS))) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], name, stream.error().c_str());
        failed = true;
        break;
      }
      const PointSet per_call;
      if (!measure(counters, read_overhead, pred, name, per_call, num_chunks,
                   [&](double* out) { return stream.fill(out, chunk_cases); }, &results, &error)) {
        std::fprintf(stderr, "ERROR: %s/%s: %s%s\n", PRED_NAME[p], name, error.c_str(),
                     stream.error().c_str());
        failed = true;
        break;
      }
    }
    // --- Delaunay streams: one point set for the whole stream
    for (const char* name : DELAUNAY) {
      if (failed || !contains(workloads, name)) continue;
      const WorkloadSpec* spec = nullptr;
      for (const WorkloadSpec& workload : delaunay_workloads()) {
        if (std::strcmp(workload.name, name) == 0) spec = &workload;
      }
      if (spec->calls[p] == 0) continue;
      const double scale = std::max(settings.scale, DELAUNAY_MIN_SCALE) *
                           (spec->dimension == 2 ? DELAUNAY_2D_SHARE : DELAUNAY_3D_SHARE);
      DelaunayStream stream(*spec, pred, settings.seed, scale, false);
      if (!stream.trace()) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], name, stream.error().c_str());
        failed = true;
        break;
      }
      // As many chunks as planned, or as the triangulation has; spread over
      // the whole stream.
      const long chunks = std::min(num_chunks, stream.available() / CHUNK_CALLS - 1);
      if (chunks < 2 * NUM_KERNELS) {
        std::fprintf(stderr, "ERROR: %s/%s: the triangulation makes too few calls at this scale\n",
                     PRED_NAME[p], name);
        failed = true;
        break;
      }
      const long stride = (stream.available() - (chunks + 1) * CHUNK_CALLS) / (chunks + 1);
      if (!stream.prepare(static_cast<std::size_t>((chunks + 1) * (CHUNK_CALLS + stride)))) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], name, stream.error().c_str());
        failed = true;
        break;
      }
      // The point set of the stream, generated again: its box and radius.
      PointSet set;
      set.per_call = false;
      {
        const std::vector<double> points = make_point_set(
            spec->point_set, spec->dimension, delaunay_points(*spec, scale), settings.seed);
        double low[3], high[3];
        ff::bounding_box(points.data(), static_cast<long>(points.size()) / spec->dimension,
                         spec->dimension, low, high);
        float radius = 0.0f;
        for (int axis = 0; axis < spec->dimension; axis++) {
          set.origin[axis] = ff::centre_of(low[axis], high[axis]);
        }
        for (std::size_t i = 0; i < points.size(); i++) {
          radius = std::max(radius, std::fabs(ff::narrow_coordinate(
                                        points[i], set.origin[i % static_cast<std::size_t>(spec->dimension)])));
        }
        set.alpha = ff::alpha_of_radius(radius);
      }
      if (!measure(counters, read_overhead, pred, name, set, chunks,
                   [&](double* out) {
                     return stream.fill(out, chunk_cases) &&
                            stream.skip(static_cast<std::size_t>(stride));
                   },
                   &results, &error)) {
        std::fprintf(stderr, "ERROR: %s/%s: %s%s\n", PRED_NAME[p], name, error.c_str(),
                     stream.error().c_str());
        failed = true;
        break;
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
    write_json(out, settings, counters, read_overhead, machine, qos, results);
    std::fclose(out);
    print_table(counters, results);
  } else {
    write_json(stdout, settings, counters, read_overhead, machine, qos, results);
  }
  bool all_valid = true;
  for (const Result& result : results) all_valid = all_valid && result.valid;
  return all_valid || settings.smoke ? 0 : EXIT_INVALID;
}
