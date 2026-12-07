// Benchmark driver. See docs/benchmarking.md.
//
// One process measures one implementation: for every selected (predicate,
// workload) it makes a single pass over a stream of inputs it has never seen,
// split into separately measured chunks, and reports CPU cycles, instructions
// and nanoseconds per call. Run it again (a fresh process) for a repetition;
// tools/bench_suite.py and tools/compare_revs.py do that.
//
// Exit status: 0 measured; 1 checksum mismatch, workload error, or (--latency)
// the processor let the calls of the latency loop overlap; 2 usage error;
// 3 measured, but at least one result is flagged invalid (too many chunks
// were disturbed by the scheduler); 77 implementation unavailable.
//
// A comparator (third-party code, docs/comparators.md) is measured even where
// its signs are not the reference's: the result then carries
// "checksum_ok": false, the table says CHECKSUM MISMATCH, and the exit status
// is not 1. Where a comparator answers a different question by design
// (symbolic perturbation, another orientation convention) the checksum is not
// compared at all ("checksum_checked": false).
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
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
#include "counters.h"
#include "delaunay_stream.h"
#include "git_revision.h"
#include "implementations.h"
#include "kernel.h"
#include "overhead.h"
#include "placement.h"
#include "sign_delaunay.h"
#include "sign_kernel.h"
#include "workloads.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;

namespace {

const int EXIT_CHECKSUM = 1, EXIT_USAGE = 2, EXIT_INVALID = 3, EXIT_UNAVAILABLE = 77;

// A pass is split into this many chunks (fewer when the pass is tiny).
const long MAX_CHUNKS = 64;
const long MIN_CHUNK_CALLS = 16;
// A result is valid if at least this share of its chunks was kept. Kept
// chunks are clean by construction, so this only guards against a result
// that rests on very few calls.
const double MIN_KEPT_CHUNKS = 0.25;
// A chunk is kept only if the same workload ran undisturbed on the same CPU
// right before it, for at least this many calls (capped at a sixteenth of the
// pass) or this many cycles, whichever comes first. The branch predictor is
// per CPU and needs to see the code for a while to settle: without this rule
// the first chunks of a pass, and the chunks after every migration to
// another core, read 3% to 10% high.
const long WARM_CALLS = 2048;
const std::uint64_t WARM_CYCLES = 2'000'000;
// Warm-up calls right before every chunk (at most a quarter of the chunk).
const long MAX_SLICE_CALLS = 512;
// A Delaunay stream has as many calls as its triangulation makes, and where
// many of them are degenerate the 1996 code needs thousands of cycles for
// each. The longer a chunk takes, the more likely the scheduler disturbs it,
// so such a stream is split into more chunks than a synthetic workload: as
// many as bring a chunk down to about DELAUNAY_CHUNK_CYCLES, by the estimate
// that the 1996 code needs FILTER_CYCLES for a call its first filter decides
// and BEHIND_FILTER_CYCLES for any other. The estimate comes from the trace,
// not from a clock: every run of every implementation has the same chunks.
const long DELAUNAY_MAX_CHUNKS = 4096;
const double DELAUNAY_CHUNK_CYCLES = 1e6, FILTER_CYCLES = 40, BEHIND_FILTER_CYCLES = 4000;
// A Delaunay stream is produced by running the triangulation, which takes
// several times as long as timing the chunk. So that the scheduler has fewer
// occasions to move the process between producing and timing, its chunks are
// produced this many at a time and then timed one after the other, each
// behind its own warm-up slice. A batch holds at most BATCH_DOUBLES
// coordinates (64 MB).
const long DELAUNAY_BATCH_CHUNKS = 32;
const std::size_t BATCH_DOUBLES = std::size_t{1} << 23;
// --end-to-end: a triangulation is split into this many chunks at most, of
// at least MIN_CHUNK_CALLS inserted points.
const long MAX_END_TO_END_CHUNKS = 4096;
const std::uint64_t WARM_UP_SEED_TAG = 0x5741524D5550ull;
// --latency: the probe (probe_latency() below). Every process first times the
// latency loop of each predicate it measures around the `overhead`
// implementation, on PROBE_CALLS fresh `uniform` cases: once as every stream
// is timed, the cases in shuffled places (kernel.h), and once revisiting the
// first PROBE_SLOTS cases of a chunk in a random order, which no predictor of
// addresses can follow and which stay in the first-level cache. If the first
// takes less than PROBE_MIN_RATIO of the second, the processor did not wait
// for the results and nothing is measured. What is compared is the cost of a
// fast chunk of each pass (PROBE_LOW_CHUNK): calls that overlap make some
// chunks of the first pass fast, not all, and nothing but overlapping calls
// makes a chunk faster than the chain, while a disturbance makes it slower.
// A probe that the scheduler disturbed is repeated up to PROBE_ATTEMPTS
// times.
const long PROBE_CALLS = 1L << 17;
const long PROBE_SLOTS = 128;
const double PROBE_MIN_RATIO = 0.95;
const double PROBE_LOW_CHUNK = 0.1;  // the chunk a tenth of the way up from the fastest
const int PROBE_ATTEMPTS = 4;
const std::uint64_t PLACES_SEED_TAG = 0x504C41434553ull, PROBE_SEED_TAG = 0x50524F4245ull;

void usage() {
  std::printf(
      "usage: bench_predicates [options]\n"
      "  --impl NAME        implementation to measure (default: reference)\n"
      "  --suite NAME       standard (default): the synthetic workloads; delaunay: the calls\n"
      "                     of Delaunay triangulations, replayed, next to `uniform`\n"
      "  --end-to-end       with --suite delaunay: time whole triangulations instead of\n"
      "                     replayed calls; the unit is one inserted point. --impl recorded\n"
      "                     evaluates no predicate: the triangulator's own cost\n"
      "  --pred LIST        comma-separated predicates (default: all)\n"
      "  --workload LIST    comma-separated workloads of the suite (default: every standard\n"
      "                     one; the opt-in ones only when named, see --list)\n"
      "  --scale F          multiply the number of calls of every workload by F (delaunay:\n"
      "                     the number of points)\n"
      "  --seed N           seed of the input streams (default 0; same seed, same inputs)\n"
      "  --latency          make each call wait for the previous result (checked: the\n"
      "                     process stops if this processor lets the calls overlap)\n"
      "  --use NAME         what the timed loop does with a result. sum (default): it adds\n"
      "                     up the signs. branch: it branches on the sign and appends the\n"
      "                     call to one of two lists. With --impl library_sign the loop\n"
      "                     calls shewchuk_<name>_sign() and uses the returned int\n"
      "  --stack-offset N   where the stack pointer of every timed call stands: N bytes above\n"
      "                     a multiple of 16384 (a multiple of 16; default 0). The path, the\n"
      "                     arguments and the environment of the process do not move it\n"
      "  --input-offset N   where the inputs of a timed loop start: the first case of a\n"
      "                     chunk lies N bytes behind a multiple of 16384 (a multiple of 8;\n"
      "                     default 0). The Delaunay streams produce their chunks several\n"
      "                     at a time: there it is the first chunk of each batch\n"
      "  --wall-clock       do not use hardware counters (tests the fallback)\n"
      "  --min-pcore-share F  a chunk counts as a performance-core chunk if at least this\n"
      "                     share of its cycles ran there (default 0.999; 0 keeps all)\n"
      "  --out FILE         write the JSON there and a table to stdout\n"
      "                     (default: JSON to stdout)\n"
      "  --smoke            tiny run for CI: --scale 0.002, never exits with status 3\n"
      "  --manifest         no timing: print each workload's measured stage distribution\n"
      "  --list             list implementations, predicates and workloads\n");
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

// ---------------------------------------------------------------------------
// Machine description
// ---------------------------------------------------------------------------

struct Machine {
  std::string cpu = "unknown", model = "unknown", os = "unknown", arch = "unknown";
  int num_cpus = 0, performance_cores = 0, efficiency_cores = 0;
  double load_avg[3] = {-1, -1, -1};
};

#if defined(__APPLE__)
std::string sysctl_string(const char* name) {
  char buffer[256];
  std::size_t size = sizeof buffer;
  if (sysctlbyname(name, buffer, &size, nullptr, 0) != 0) return "unknown";
  return std::string(buffer);
}
int sysctl_int(const char* name) {
  int value = 0;
  std::size_t size = sizeof value;
  if (sysctlbyname(name, &value, &size, nullptr, 0) != 0) return 0;
  return value;
}
#endif

Machine describe_machine() {
  Machine machine;
  machine.num_cpus = static_cast<int>(std::thread::hardware_concurrency());
#if defined(__APPLE__)
  machine.cpu = sysctl_string("machdep.cpu.brand_string");
  machine.model = sysctl_string("hw.model");
  machine.os = "macOS " + sysctl_string("kern.osproductversion");
  machine.performance_cores = sysctl_int("hw.perflevel0.physicalcpu");
  machine.efficiency_cores = sysctl_int("hw.perflevel1.physicalcpu");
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
  getloadavg(machine.load_avg, 3);
#endif
  return machine;
}

// ---------------------------------------------------------------------------
// Measurement
// ---------------------------------------------------------------------------

struct Chunk {
  std::uint64_t ns = 0, cycles = 0, instructions = 0;
  // Kept: ran entirely on one performance core, after enough warm calls there.
  bool kept = true;
};

struct Result {
  Pred pred;
  const WorkloadSpec* workload;
  long calls = 0, chunk_calls = 0, candidates = 0;
  // Delaunay replay workloads: the points triangulated, and the vertices.
  long points = 0, vertices = 0;
  // --end-to-end: the result is a whole triangulation (calls and chunk_calls
  // count inserted points, the checksums are numbers of created simplices),
  // and these are the predicate calls it made.
  bool end_to_end = false;
  long predicate_calls[NUM_PREDS] = {};
  std::vector<Chunk> chunks;
  long kept_chunks = 0;
  // Per call, over the kept chunks.
  double ns = 0, cycles = 0, instructions = 0;
  double chunk_cv_percent = 0;  // of cycles per call (ns without counters)
  double chunk_low = 0;         // of a fast kept chunk (PROBE_LOW_CHUNK), per call
  double pcore_share = -1;      // of all cycles of the pass; -1 if unknown
  long stage_counts[NUM_STAGES] = {};
  long long checksum = 0, reference_checksum = 0;
  std::uint64_t input_hash = 0;
  // For a workload with a minimum width: the narrowest and the widest case.
  int narrowest = 0, widest = 0;
  bool checksum_checked = true, checksum_ok = true, valid = true;
};

struct Settings {
  std::string suite = "standard";
  const std::vector<WorkloadSpec>* workloads = nullptr;
  const Implementation* implementation = nullptr;
  // --impl library_sign: the sign-returning functions the timed loops and the
  // triangulator call (sign_kernel.h). `implementation` is then the entry
  // that describes them. Null for every other implementation.
  const SignImplementation* sign = nullptr;
  // --use: what the timed loop does with a result.
  Use use = Use::Sum;
  bool check_checksum = true;
  Mode mode = Mode::Throughput;
  double scale = 1.0;
  std::uint64_t seed = 0;
  double min_pcore_share = 0.999;
  bool manifest_only = false;
  bool end_to_end = false;
  // The latency probe only: the loop revisits the first PROBE_SLOTS cases of
  // a chunk in a random order instead of visiting every case once.
  bool revisit = false;
};

// The memory the timed loops read and write. Each block lies at a fixed
// offset from a multiple of PLACEMENT_PERIOD (placement.h), whatever the
// process allocated before: what else a run measures, and in which order,
// does not move the inputs of a workload. And each block was written whole
// when it was taken, and is wired on macOS (PlacedBuffer, placement.h): a
// stream that is the first to need a larger block is timed like every other.
struct Buffers {
  // One chunk of inputs (a batch of chunks for a Delaunay stream), reused for
  // every chunk: g_placement.input_offset bytes behind a multiple.
  PlacedBuffer<double> cases;
  // --latency: the places of the cases of the buffer (kernel.h). On a multiple.
  PlacedBuffer<std::uint32_t> places;
  // --use branch: the two lists the timed loop sorts its calls into. On a
  // multiple.
  PlacedBuffer<BranchSides> sides;
};

// --latency: what the latency loop of one predicate costs per call around the
// `overhead` implementation (see PROBE_CALLS).
struct LatencyProbe {
  Pred pred;
  // Cycles per call (ns without counters): of the whole pass, and of a fast
  // chunk of it, which is what the check compares.
  double shuffled = 0, random_order = 0, shuffled_low = 0, random_order_low = 0;
  bool valid = false;  // both passes kept enough chunks
};

// The counters' own cost: what one counters_read() adds between two reads.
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

void plan_chunks(long calls, long max_chunks, long* chunks, long* chunk_calls) {
  calls = std::max(1L, calls);
  *chunks = std::clamp(calls / MIN_CHUNK_CALLS, 1L, max_chunks);
  *chunk_calls = std::max(1L, calls / *chunks);
}

// How the warm-up stream is prepared and how it moves between two slices.
// The calls of a synthetic workload are identically distributed: its warm-up
// stream is simply read on. Those of a Delaunay stream are not (the
// triangulation grows, and the insertion order has rounds): its warm-up
// stream, another point set of the same family, is advanced by `stride`
// calls after every slice, so that a slice comes from the same phase of the
// triangulation as the chunk it precedes.
bool prepare_warm_up(WorkloadStream& warm_up, long calls, long, long* stride) {
  *stride = 0;
  return warm_up.ok() && warm_up.prepare(static_cast<std::size_t>(calls));
}
bool prepare_warm_up(DelaunayStream& warm_up, long calls, long num_chunks, long* stride) {
  if (!warm_up.trace()) return false;
  *stride = std::max(0L, warm_up.available() - calls) / num_chunks;
  return warm_up.prepare(static_cast<std::size_t>(calls + num_chunks * *stride));
}
bool advance_warm_up(WorkloadStream&, long) { return true; }
bool advance_warm_up(DelaunayStream& warm_up, long stride) {
  return warm_up.skip(static_cast<std::size_t>(stride));
}
// How many chunks are produced before they are timed.
long batch_chunks(const WorkloadStream&) { return 1; }
long batch_chunks(const DelaunayStream&) { return DELAUNAY_BATCH_CHUNKS; }

// Totals over the kept chunks of a pass, per call. The chunks of a synthetic
// workload are identically distributed, so dropping some does not bias the
// result (those of a Delaunay stream or triangulation are not:
// tools/bench_suite.py combines several runs chunk by chunk). Whole-pass
// totals, not a trimmed statistic of the chunks: trimming would remove real
// differences between inputs.
void summarize(const CounterInfo& counters, std::uint64_t total_cycles,
               std::uint64_t total_pcore_cycles, Result* result) {
  std::uint64_t ns = 0, cycles = 0, instructions = 0;
  std::vector<double> per_call;
  for (const Chunk& chunk : result->chunks) {
    if (!chunk.kept) continue;
    result->kept_chunks++;
    ns += chunk.ns;
    cycles += chunk.cycles;
    instructions += chunk.instructions;
    per_call.push_back(static_cast<double>(counters.has_cycles ? chunk.cycles : chunk.ns) /
                       static_cast<double>(result->chunk_calls));
  }
  const double kept_calls = static_cast<double>(result->kept_chunks * result->chunk_calls);
  if (result->kept_chunks > 0) {
    result->ns = static_cast<double>(ns) / kept_calls;
    result->cycles = static_cast<double>(cycles) / kept_calls;
    result->instructions = static_cast<double>(instructions) / kept_calls;
  }
  if (!per_call.empty()) {
    std::vector<double> sorted = per_call;
    std::sort(sorted.begin(), sorted.end());
    result->chunk_low =
        sorted[static_cast<std::size_t>(PROBE_LOW_CHUNK * static_cast<double>(sorted.size() - 1))];
  }
  if (per_call.size() > 1) {
    double mean = 0, squares = 0;
    for (const double x : per_call) mean += x;
    mean /= static_cast<double>(per_call.size());
    for (const double x : per_call) squares += (x - mean) * (x - mean);
    if (mean > 0) {
      result->chunk_cv_percent =
          100.0 * std::sqrt(squares / static_cast<double>(per_call.size() - 1)) / mean;
    }
  }
  if (counters.has_core_type && total_cycles > 0) {
    result->pcore_share = static_cast<double>(total_pcore_cycles) / static_cast<double>(total_cycles);
  }
  result->valid = static_cast<double>(result->kept_chunks) >=
                  MIN_KEPT_CHUNKS * static_cast<double>(result->chunks.size());
}

// Times the prepared `stream` (num_chunks * chunk_calls cases) of one
// (predicate, workload). Returns false with a message on a workload error.
template <class Stream>
bool measure_stream(const Settings& settings, const CounterInfo& counters,
                    const CounterSample& read_overhead, Pred pred, const WorkloadSpec& workload,
                    long num_chunks, long chunk_calls, Stream& stream, Stream& warm_up,
                    Buffers& buffers, Result* result, std::string* error) {
  const std::size_t needed = static_cast<std::size_t>(chunk_calls) * NUM_COORDS[pred];

  result->pred = pred;
  result->workload = &workload;
  result->chunk_calls = chunk_calls;
  result->calls = stream.cases();
  result->candidates = stream.candidates();
  std::copy(stream.stage_counts(), stream.stage_counts() + NUM_STAGES, result->stage_counts);
  result->reference_checksum = stream.reference_checksum();
  result->input_hash = stream.input_hash();
  result->narrowest = stream.narrowest();
  result->widest = stream.widest();
  if (settings.manifest_only) return true;

  // Warm-up inputs come from a different stream (no timed input is ever seen
  // twice): one long warm-up before the pass, and a short slice right before
  // every chunk. Producing a chunk takes longer than timing it, and on a busy
  // machine other work runs on this core meanwhile; the slice brings the
  // caches and the branch predictor back to the steady state being measured.
  const long warm_calls = std::min(WARM_CALLS, std::max(1L, num_chunks * chunk_calls / 16));
  const long slice_calls = std::clamp(chunk_calls / 4, 1L, MAX_SLICE_CALLS);
  // Where chunks are produced several at a time, producing them takes long
  // enough for the scheduler to move the process to another core, which a
  // slice does not make warm: the first chunk of every batch gets the whole
  // warm-up in place of its slice.
  const long batch =
      std::min({batch_chunks(stream), num_chunks,
                std::max(1L, static_cast<long>(BATCH_DOUBLES / std::max<std::size_t>(needed, 1)))});
  const long batch_warm_calls = batch > 1 ? std::max(warm_calls, slice_calls) : slice_calls;
  const long num_batches = (num_chunks + batch - 1) / batch;
  // The buffer holds the chunks of one batch, each followed by its warm-up.
  const std::size_t spacing =
      needed + static_cast<std::size_t>(batch_warm_calls) * NUM_COORDS[pred];
  buffers.cases.reserve(static_cast<std::size_t>(batch) * spacing, g_placement.input_offset);
  double* const buffer = buffers.cases.data();
  // Latency mode: the cases of the buffer lie in shuffled places (kernel.h).
  // The table has one entry per case and is laid out like the buffer.
  const bool latency = settings.mode == Mode::Latency;
  const std::size_t place_spacing = static_cast<std::size_t>(chunk_calls + batch_warm_calls);
  if (latency) buffers.places.reserve(static_cast<std::size_t>(batch) * place_spacing, 0);
  shewchuk_test::Rng place_rng(settings.seed ^ PLACES_SEED_TAG ^ static_cast<std::uint64_t>(pred));
  auto table = [&](long g, long first) -> std::uint32_t* {
    return latency ? buffers.places.data() + static_cast<std::size_t>(g) * place_spacing + first
                   : nullptr;
  };
  // Moves the `count` cases just written to `cases` to their places.
  auto place = [&](double* cases, std::uint32_t* where, long count) {
    if (!latency) return;
    if (settings.revisit) {
      const std::uint64_t slots = static_cast<std::uint64_t>(std::min(count, PROBE_SLOTS));
      for (long i = 0; i < count; i++) where[i] = static_cast<std::uint32_t>(place_rng.below(slots));
      return;
    }
    draw_places(place_rng, where, static_cast<std::size_t>(count));
    scatter_cases(cases, where, static_cast<std::size_t>(count), NUM_COORDS[pred]);
  };
  long stride = 0;
  if (!prepare_warm_up(warm_up,
                       warm_calls + num_chunks * slice_calls +
                           num_batches * (batch_warm_calls - slice_calls),
                       num_chunks, &stride)) {
    *error = "warm-up stream: " + warm_up.error();
    return false;
  }

  // How much of this workload has run on the current CPU without disturbance.
  struct {
    int cpu = -1;
    long calls = 0;
    std::uint64_t cycles = 0;
  } warmth;
  std::uint64_t total_cycles = 0, total_pcore_cycles = 0;
  // Runs `count` calls and measures them. Returns true if they were warm
  // enough when they started and ran undisturbed on one performance core.
  auto run = [&](const double* cases, const std::uint32_t* where, long count, Chunk* chunk,
                 long long* checksum) {
    const int cpu_before = current_cpu();
    const CounterSample before = counters_read();
    if (settings.sign) {
      *checksum += run_sign_kernel(*settings.sign, pred, settings.use, cases,
                                   static_cast<std::size_t>(count), buffers.sides.data());
    } else if (settings.use == Use::Branch) {
      *checksum += run_branch_kernel(*settings.implementation, pred, cases,
                                     static_cast<std::size_t>(count), buffers.sides.data());
    } else {
      *checksum += run_kernel(*settings.implementation, pred, settings.mode, cases, where,
                              static_cast<std::size_t>(count));
    }
    const CounterSample after = counters_read();
    const int cpu_after = current_cpu();

    bool undisturbed = cpu_after == cpu_before;
    const std::uint64_t cycles = after.cycles - before.cycles;
    chunk->ns = minus_clamped(after.ns - before.ns, read_overhead.ns);
    if (counters.has_cycles) {
      chunk->cycles = minus_clamped(cycles, read_overhead.cycles);
      chunk->instructions =
          minus_clamped(after.instructions - before.instructions, read_overhead.instructions);
      if (counters.has_core_type) {
        const std::uint64_t pcore_cycles = after.pcore_cycles - before.pcore_cycles;
        total_cycles += cycles;
        total_pcore_cycles += pcore_cycles;
        undisturbed = undisturbed && static_cast<double>(pcore_cycles) >=
                                         settings.min_pcore_share * static_cast<double>(cycles);
      }
    }
    if (cpu_before != warmth.cpu) warmth.calls = 0, warmth.cycles = 0;
    const bool was_warm = warmth.calls >= warm_calls ||
                          (counters.has_cycles && warmth.cycles >= WARM_CYCLES);
    // These calls warm the CPU for the next ones.
    warmth.calls = undisturbed ? warmth.calls + count : 0;
    warmth.cycles = undisturbed ? warmth.cycles + cycles : 0;
    warmth.cpu = cpu_after;
    return undisturbed && was_warm;
  };

  Chunk untimed;
  long long untimed_checksum = 0;
  for (long done = 0; done < warm_calls;) {
    const long count = std::min(chunk_calls, warm_calls - done);
    if (!warm_up.fill(buffer, static_cast<std::size_t>(count))) {
      *error = warm_up.error();
      return false;
    }
    place(buffer, table(0, 0), count);
    run(buffer, table(0, 0), count, &untimed, &untimed_checksum);
    done += count;
  }
  for (long first = 0; first < num_chunks; first += batch) {
    const long group = std::min(batch, num_chunks - first);
    for (long g = 0; g < group; g++) {
      double* const cases = buffer + static_cast<std::size_t>(g) * spacing;
      const long slice = g == 0 ? batch_warm_calls : slice_calls;
      if (!stream.fill(cases, static_cast<std::size_t>(chunk_calls)) ||
          !warm_up.fill(cases + needed, static_cast<std::size_t>(slice)) ||
          !advance_warm_up(warm_up, stride)) {
        *error = stream.ok() ? warm_up.error() : stream.error();
        return false;
      }
      place(cases, table(g, 0), chunk_calls);
      place(cases + needed, table(g, chunk_calls), slice);
    }
    for (long g = 0; g < group; g++) {
      const double* const cases = buffer + static_cast<std::size_t>(g) * spacing;
      // Where the inputs of this batch start, as the timed loop gets them
      // (placement.h), and with them the table of a latency loop and the
      // lists of a branching loop. In front of the warm-up slice: nothing
      // stands between the slice and the timed chunk.
      if (g == 0) {
        note_inputs(cases);
        if (latency) note_table(table(0, 0));
        if (settings.use == Use::Branch) note_lists(buffers.sides.data());
      }
      run(cases + needed, table(g, chunk_calls), g == 0 ? batch_warm_calls : slice_calls, &untimed,
          &untimed_checksum);
      Chunk chunk;
      chunk.kept = run(cases, table(g, 0), chunk_calls, &chunk, &result->checksum);
      result->chunks.push_back(chunk);
    }
  }

  summarize(counters, total_cycles, total_pcore_cycles, result);
  result->checksum_checked =
      settings.check_checksum && settings.implementation->same_signs_as_reference(pred);
  result->checksum_ok =
      !result->checksum_checked || result->checksum == result->reference_checksum;
  result->input_hash = stream.input_hash();
  return true;
}

// Times `triangulation`, which has inserted nothing yet, chunk by chunk, and
// compares what it built with the recorded triangulation of `trace`. With
// `recorded` its predicates are the implementation `recorded`, whose tape
// must then have been read to its end. Returns false with a message if the
// triangulator refused its input.
template <class Triangulation>
bool time_triangulation(const Settings& settings, const CounterInfo& counters,
                        const CounterSample& read_overhead, const WorkloadSpec& workload,
                        const DelaunayTrace& trace, long num_chunks, long chunk_points,
                        bool recorded, Triangulation& triangulation, Result* result,
                        std::string* error) {
  if (!triangulation.ok()) {
    *error = triangulation.error();
    return false;
  }
  std::uint64_t total_cycles = 0, total_pcore_cycles = 0;
  // A chunk is kept if it ran on one performance core from start to end and,
  // once the process has been disturbed, the triangulation has run
  // undisturbed on that core for WARM_CYCLES since: the triangulation is
  // continuous, so the chunks before a chunk are its warm-up. The start of
  // the triangulation counts as warm: the untimed run has just ended.
  int warm_cpu = current_cpu();
  std::uint64_t warm_cycles = WARM_CYCLES;
  // The triangulator's frames start at a fixed offset in their page, like
  // the calls of the timed loops (placement.h).
  SHEWCHUK_BENCH_PLACE_STACK();
  for (long i = 0; i < num_chunks; i++) {
    const long target = (i + 1) * chunk_points;
    Chunk chunk;
    const int cpu_before = current_cpu();
    const CounterSample before = counters_read();
    while (triangulation.consumed() < target && triangulation.step()) {
    }
    const CounterSample after = counters_read();
    const int cpu_after = current_cpu();

    bool undisturbed = cpu_after == cpu_before;
    const std::uint64_t cycles = after.cycles - before.cycles;
    chunk.ns = minus_clamped(after.ns - before.ns, read_overhead.ns);
    if (counters.has_cycles) {
      chunk.cycles = minus_clamped(cycles, read_overhead.cycles);
      chunk.instructions =
          minus_clamped(after.instructions - before.instructions, read_overhead.instructions);
      if (counters.has_core_type) {
        const std::uint64_t pcore_cycles = after.pcore_cycles - before.pcore_cycles;
        total_cycles += cycles;
        total_pcore_cycles += pcore_cycles;
        undisturbed = undisturbed && static_cast<double>(pcore_cycles) >=
                                         settings.min_pcore_share * static_cast<double>(cycles);
      }
    }
    if (cpu_before != warm_cpu) warm_cycles = 0;
    chunk.kept = undisturbed && (!counters.has_cycles || warm_cycles >= WARM_CYCLES);
    warm_cycles = undisturbed ? warm_cycles + cycles : 0;
    warm_cpu = cpu_after;
    result->chunks.push_back(chunk);
  }
  triangulation.run();  // the points that did not fill a chunk
  summarize(counters, total_cycles, total_pcore_cycles, result);

  // The triangulation of an exact implementation is the recorded one.
  const DelaunayCounts& counts = triangulation.counts();
  const DelaunayCounts& expected = trace.counts;
  bool same = triangulation.ok() && counts.vertices == expected.vertices &&
              counts.duplicates == expected.duplicates && counts.created == expected.created &&
              counts.removed == expected.removed && counts.walk_steps == expected.walk_steps;
  for (int p = 0; p < NUM_PREDS; p++) same = same && counts.calls[p] == expected.calls[p];
  if (recorded) same = same && recorded_position() == static_cast<long>(trace.tape.size());
  result->checksum = counts.created;
  result->checksum_checked = true;
  result->checksum_ok = same;
  if (!triangulation.ok()) {
    std::fprintf(stderr, "%s: the triangulation failed: %s\n", workload.name,
                 triangulation.error().c_str());
  }
  return true;
}

// Times the whole triangulation of a Delaunay replay workload, with the
// implementation as its predicates. The unit is one inserted point, and a
// chunk is a run of consecutive insertions. Before the timed run the same
// triangulation runs once, untimed, with the library's test-only build: that
// records the sign of every call (what the implementation `recorded` returns in
// place of a predicate) and the counts that every exact implementation must
// reproduce. With --impl library_sign the triangulator calls the
// sign-returning functions and compares the ints they return with zero.
// Returns false with a message on an error.
bool measure_end_to_end(const Settings& settings, const CounterInfo& counters,
                        const CounterSample& read_overhead, const WorkloadSpec& workload,
                        Result* result, std::string* error) {
  const std::shared_ptr<const DelaunayTrace> trace =
      trace_delaunay(workload, settings.seed, settings.scale, false, error);
  if (!trace) return false;
  const long points = static_cast<long>(trace->order.size());
  long num_chunks, chunk_points;
  plan_chunks(points, MAX_END_TO_END_CHUNKS, &num_chunks, &chunk_points);

  result->end_to_end = true;
  result->pred = workload.dimension == 2 ? ORIENT2D : ORIENT3D;
  result->workload = &workload;
  result->chunk_calls = chunk_points;
  result->calls = result->candidates = num_chunks * chunk_points;
  result->points = points;
  result->vertices = trace->counts.vertices;
  std::copy(trace->calls, trace->calls + NUM_PREDS, result->predicate_calls);
  result->reference_checksum = trace->counts.created;

  if (settings.sign && workload.dimension == 2) {
    SignDelaunay2D triangulation(*settings.sign, trace->points.data(), trace->order);
    return time_triangulation(settings, counters, read_overhead, workload, *trace, num_chunks,
                              chunk_points, false, triangulation, result, error);
  }
  if (settings.sign) {
    SignDelaunay3D triangulation(*settings.sign, trace->points.data(), trace->order);
    return time_triangulation(settings, counters, read_overhead, workload, *trace, num_chunks,
                              chunk_points, false, triangulation, result, error);
  }
  const bool recorded = settings.implementation == &recorded_implementation();
  if (recorded) set_recorded_tape(&trace->tape);
  AnyDelaunay triangulation(workload.dimension, *settings.implementation, trace->points.data(),
                            trace->order);
  return time_triangulation(settings, counters, read_overhead, workload, *trace, num_chunks,
                            chunk_points, recorded, triangulation, result, error);
}

// Runs one (predicate, workload). Returns false with a message on a workload error.
bool measure(const Settings& settings, const CounterInfo& counters,
             const CounterSample& read_overhead, Pred pred, const WorkloadSpec& workload,
             Buffers& buffers, Result* result, std::string* error) {
  long num_chunks, chunk_calls;
  if (workload.dimension == 0) {
    plan_chunks(std::lround(static_cast<double>(workload.calls[pred]) * settings.scale),
                MAX_CHUNKS, &num_chunks, &chunk_calls);
    WorkloadStream stream(workload, pred, settings.seed);
    WorkloadStream warm_up(workload, pred, settings.seed ^ WARM_UP_SEED_TAG);
    if (!stream.ok() || !stream.prepare(static_cast<std::size_t>(num_chunks * chunk_calls))) {
      *error = stream.error();
      return false;
    }
    return measure_stream(settings, counters, read_overhead, pred, workload, num_chunks,
                          chunk_calls, stream, warm_up, buffers, result, error);
  }
  // A Delaunay replay workload: the number of calls comes from the
  // triangulation, the number of chunks from the estimated cost of the calls.
  // The calls that do not fill a chunk (fewer than DELAUNAY_MAX_CHUNKS, at
  // the end) are left out.
  DelaunayStream stream(workload, pred, settings.seed, settings.scale, true);
  DelaunayStream warm_up(workload, pred, settings.seed ^ WARM_UP_SEED_TAG, settings.scale, false);
  if (!stream.trace()) {
    *error = stream.error();
    return false;
  }
  const double estimated_cycles =
      FILTER_CYCLES * static_cast<double>(stream.available() - stream.behind_first_filter()) +
      BEHIND_FILTER_CYCLES * static_cast<double>(stream.behind_first_filter());
  plan_chunks(stream.available(),
              std::clamp(std::lround(estimated_cycles / DELAUNAY_CHUNK_CYCLES), MAX_CHUNKS,
                         DELAUNAY_MAX_CHUNKS),
              &num_chunks, &chunk_calls);
  if (!stream.prepare(static_cast<std::size_t>(num_chunks * chunk_calls))) {
    *error = stream.error();
    return false;
  }
  result->points = stream.points();
  result->vertices = stream.vertices();
  return measure_stream(settings, counters, read_overhead, pred, workload, num_chunks,
                        chunk_calls, stream, warm_up, buffers, result, error);
}

// --latency: times the latency loop of `pred` around the `overhead`
// implementation both ways (see PROBE_CALLS). Returns false with a message on
// a workload error.
bool probe_latency(const Settings& settings, const CounterInfo& counters,
                   const CounterSample& read_overhead, Pred pred, Buffers& buffers,
                   LatencyProbe* probe, std::string* error) {
  const WorkloadSpec* uniform = nullptr;
  for (const WorkloadSpec& workload : all_workloads()) {
    if (std::strcmp(workload.name, "uniform") == 0) uniform = &workload;
  }
  if (!uniform) {
    *error = "no workload `uniform` for the latency probe";
    return false;
  }
  Settings probe_settings = settings;
  probe_settings.implementation = &overhead_implementation();
  probe_settings.sign = nullptr;
  probe_settings.use = Use::Sum;
  probe_settings.check_checksum = false;
  probe_settings.scale = static_cast<double>(PROBE_CALLS) / static_cast<double>(uniform->calls[pred]);
  probe->pred = pred;
  for (int attempt = 0; attempt < PROBE_ATTEMPTS && !probe->valid; attempt++) {
    // Other inputs than any timed stream: no timed input is ever seen twice.
    probe_settings.seed = (settings.seed ^ PROBE_SEED_TAG) + static_cast<std::uint64_t>(attempt);
    Result shuffled, random_order;
    probe_settings.revisit = false;
    if (!measure(probe_settings, counters, read_overhead, pred, *uniform, buffers, &shuffled,
                 error)) {
      return false;
    }
    probe_settings.revisit = true;
    if (!measure(probe_settings, counters, read_overhead, pred, *uniform, buffers, &random_order,
                 error)) {
      return false;
    }
    probe->shuffled = counters.has_cycles ? shuffled.cycles : shuffled.ns;
    probe->random_order = counters.has_cycles ? random_order.cycles : random_order.ns;
    probe->shuffled_low = shuffled.chunk_low;
    probe->random_order_low = random_order.chunk_low;
    probe->valid = shuffled.valid && random_order.valid;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Output
// ---------------------------------------------------------------------------

// What a result measures: one of the four predicates, or (--end-to-end) the
// whole triangulation.
const char* predicate_name(const Result& result) {
  return result.end_to_end ? "triangulation" : PRED_NAME[result.pred];
}

std::string benchmark_name(const Settings& settings, const Result& result) {
  return std::string(settings.implementation->name) + "/" + predicate_name(result) + "/" +
         result.workload->name;
}

void print_stage_shares(std::FILE* out, const Result& result, const char* separator) {
  for (int s = 0; s < NUM_STAGES; s++) {
    std::fprintf(out, "%s%5.1f", s ? separator : "",
                 100.0 * static_cast<double>(result.stage_counts[s]) /
                     static_cast<double>(std::max(1L, result.calls)));
  }
}

void print_table(const Settings& settings, const CounterInfo& counters,
                 const std::vector<LatencyProbe>& probes, const std::vector<Result>& results) {
  std::printf("%-40s %9s %10s %10s %10s %5s %7s %7s   stage shares %%: A0 A B Bx C D\n",
              "benchmark", "calls", "cycles", "instr", "ns", "IPC", "chunkCV", "kept");
  for (const Result& result : results) {
    std::printf("%-40s %9ld", benchmark_name(settings, result).c_str(), result.calls);
    if (counters.has_cycles) {
      std::printf(" %10.2f %10.2f %10.3f %5.2f", result.cycles, result.instructions, result.ns,
                  result.cycles > 0 ? result.instructions / result.cycles : 0.0);
    } else {
      std::printf(" %10s %10s %10.3f %5s", "-", "-", result.ns, "-");
    }
    std::printf(" %6.2f%% %3ld/%-3zu   ", result.chunk_cv_percent, result.kept_chunks,
                result.chunks.size());
    print_stage_shares(stdout, result, " ");
    std::printf("%s%s\n", result.valid ? "" : "  INVALID",
                result.checksum_ok ? "" : "  CHECKSUM MISMATCH");
  }
  if (!counters.has_cycles) {
    std::printf("No cycle counter (%s): WALL-CLOCK nanoseconds only.\n",
                counters.fallback_reason.c_str());
  }
  for (const LatencyProbe& probe : probes) {
    std::printf("Latency loop of %s around the `overhead` implementation: %.2f %s per call, "
                "%.2f in a fast chunk (over %ld cases in a random order: %.2f and %.2f)%s\n",
                PRED_NAME[probe.pred], probe.shuffled, counters.has_cycles ? "cycles" : "ns",
                probe.shuffled_low, PROBE_SLOTS, probe.random_order, probe.random_order_low,
                !counters.has_cycles ? ": not judged without a cycle counter"
                : probe.valid        ? ""
                                     : ": NOT VERIFIED, too many chunks were disturbed");
  }
  for (const Result& result : results) {
    if (result.workload->dimension != 0 &&
        result.kept_chunks < static_cast<long>(result.chunks.size())) {
      std::printf("The chunks of a Delaunay stream differ from each other, and some were "
                  "discarded here: such a number is the cost of the kept part of the stream. "
                  "tools/bench_suite.py --suite delaunay combines several runs chunk by chunk.\n");
      break;
    }
  }
}

void print_manifest(const std::vector<Result>& results) {
  std::printf("| predicate | workload | calls | candidates per call | A0 | A | B | Bx | C | D |\n");
  std::printf("|---|---|--:|--:|--:|--:|--:|--:|--:|--:|\n");
  for (const Result& result : results) {
    std::printf("| %s | `%s` | %ld | %.2f | ", predicate_name(result), result.workload->name,
                result.calls,
                static_cast<double>(result.candidates) / static_cast<double>(std::max(1L, result.calls)));
    print_stage_shares(stdout, result, " | ");
    std::printf(" |\n");
  }
  // The workloads with a minimum width: how wide their cases are.
  bool any_width = false;
  for (const Result& result : results) any_width = any_width || result.widest != 0;
  if (!any_width) return;
  std::printf("\n| predicate | workload | narrowest case, bits | widest case, bits |\n");
  std::printf("|---|---|--:|--:|\n");
  for (const Result& result : results) {
    if (result.widest == 0) continue;
    std::printf("| %s | `%s` | %d | %d |\n", PRED_NAME[result.pred], result.workload->name,
                result.narrowest, result.widest);
  }
}

void write_json(std::FILE* out, const Settings& settings, const CounterInfo& counters,
                const CounterSample& read_overhead, const Machine& machine,
                const std::string& qos, const std::string& command_line,
                const std::vector<LatencyProbe>& probes, const std::vector<Result>& results) {
  char date[32] = "unknown";
  const std::time_t now = std::time(nullptr);
  std::tm utc;
#if defined(_WIN32)
  const bool have_utc = gmtime_s(&utc, &now) == 0;
#else
  const bool have_utc = gmtime_r(&now, &utc) != nullptr;
#endif
  if (have_utc) std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%SZ", &utc);

  std::fprintf(out, "{\n  \"context\": {\n");
  std::fprintf(out, "    \"date\": \"%s\",\n", date);
  std::fprintf(out, "    \"command\": \"%s\",\n", json_escape(command_line).c_str());
  std::fprintf(out, "    \"num_cpus\": %d,\n", machine.num_cpus);
  std::fprintf(out, "    \"cpu\": \"%s\",\n", json_escape(machine.cpu).c_str());
  std::fprintf(out, "    \"hardware_model\": \"%s\",\n", json_escape(machine.model).c_str());
  std::fprintf(out, "    \"performance_cores\": %d,\n", machine.performance_cores);
  std::fprintf(out, "    \"efficiency_cores\": %d,\n", machine.efficiency_cores);
  std::fprintf(out, "    \"os\": \"%s\",\n", json_escape(machine.os).c_str());
  std::fprintf(out, "    \"arch\": \"%s\",\n", json_escape(machine.arch).c_str());
  std::fprintf(out, "    \"load_avg\": [%.2f, %.2f, %.2f],\n", machine.load_avg[0],
               machine.load_avg[1], machine.load_avg[2]);
  std::fprintf(out, "    \"library_build_type\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_BUILD_TYPE).c_str());
  std::fprintf(out, "    \"c_compiler\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_C_COMPILER).c_str());
  std::fprintf(out, "    \"c_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_C_FLAGS).c_str());
  std::fprintf(out, "    \"cxx_compiler\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_CXX_COMPILER).c_str());
  std::fprintf(out, "    \"cxx_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_CXX_FLAGS).c_str());
  std::fprintf(out, "    \"strict_fp_flags\": \"%s\",\n", json_escape(SHEWCHUK_BENCH_STRICT_FP_FLAGS).c_str());
  std::fprintf(out, "    \"git_revision\": \"%s\",\n", json_escape(GIT_REVISION).c_str());
  std::fprintf(out, "    \"git_dirty\": %s,\n", GIT_DIRTY ? "true" : "false");
  // Where the harness put its own loops, the stack of the timed calls and the
  // inputs (placement.h). "stack_placed" is false if a timed loop found its
  // stack somewhere else than at the offset (a compiler whose alloca() the
  // loop could not allow for), and null if nothing that places a stack ran.
  // "input_placed" is what the loops were handed, not what was asked for:
  // false if the inputs of a timed loop started somewhere else than at the
  // offset, null if no timed loop got inputs (whole triangulations have
  // none); "input_at" is where they started the last time. "table_placed"
  // and "table_at" say the same of the table of places that the latency
  // loops were handed, "lists_placed" and "lists_at" of the two lists of the
  // branching loops: null where no such loop ran. "buffers" says what the
  // harness did with every block of memory that a timed loop reads or
  // writes when it took it (SHEWCHUK_BENCH_BUFFERS, placement.h): written
  // whole, and on macOS wired, so that the system does not age its pages. A
  // harness that says nothing took its blocks as the allocator gave them. It
  // is part of the format and not an argument: an argument more would make
  // the code of the driver longer, and that code stands in front of the timed
  // loops, which it must not move (placement.h).
  const auto placed = [](long placements, long misses) {
    return placements == 0 ? "null" : misses == 0 ? "true" : "false";
  };
  const auto at = [](long placements, std::size_t where) {
    return placements == 0 ? std::string("null") : std::to_string(where);
  };
  std::fprintf(out,
               "    \"placement\": {\"period\": %zu, \"timed_loops\": \"%s\", \"stack_offset\": %zu, "
               "\"stack_placed\": %s, \"input_offset\": %zu, \"input_placed\": %s, \"input_at\": %s, "
               "\"table_placed\": %s, \"table_at\": %s, \"lists_placed\": %s, \"lists_at\": %s, "
               "\"buffers\": \"" SHEWCHUK_BENCH_BUFFERS "\"},\n",
               PLACEMENT_PERIOD,
               SHEWCHUK_BENCH_LOOPS_PLACED ? "each at a fixed place in a block of 256 bytes"
                                           : "where the compiler put them",
               g_placement.stack_offset,
               placed(g_placement.stack_placements, g_placement.stack_misses),
               g_placement.input_offset,
               placed(g_placement.input_placements, g_placement.input_misses),
               at(g_placement.input_placements, g_placement.input_at).c_str(),
               placed(g_placement.table_placements, g_placement.table_misses),
               at(g_placement.table_placements, g_placement.table_at).c_str(),
               placed(g_placement.lists_placements, g_placement.lists_misses),
               at(g_placement.lists_placements, g_placement.lists_at).c_str());
  std::fprintf(out, "    \"counters\": \"%s\",\n", counters.backend.c_str());
  std::fprintf(out, "    \"counters_fallback_reason\": \"%s\",\n",
               json_escape(counters.fallback_reason).c_str());
  std::fprintf(out, "    \"primary_metric\": \"%s\",\n", counters.has_cycles ? "cycles" : "wall-clock ns");
  std::fprintf(out, "    \"core_type_filter\": %s,\n", counters.has_core_type ? "true" : "false");
  std::fprintf(out, "    \"min_pcore_share\": %.4f,\n", settings.min_pcore_share);
  std::fprintf(out, "    \"scheduling_request\": \"%s\",\n", qos.c_str());
  std::fprintf(out,
               "    \"read_overhead\": {\"cycles\": %" PRIu64 ", \"instructions\": %" PRIu64
               ", \"ns\": %" PRIu64 "},\n",
               counters.has_cycles ? read_overhead.cycles : 0,
               counters.has_cycles ? read_overhead.instructions : 0, read_overhead.ns);
  std::fprintf(out, "    \"implementation\": \"%s\",\n", settings.implementation->name);
  std::fprintf(out, "    \"implementation_description\": \"%s\",\n",
               json_escape(settings.implementation->description).c_str());
  std::fprintf(out, "    \"scenario\": \"%s\",\n",
               settings.end_to_end
                   ? "end to end: a whole Delaunay triangulation, per inserted point; the "
                     "predicates are library calls (function pointers into another translation "
                     "unit)"
                   : "library call (function pointer into another translation unit)");
  std::fprintf(out, "    \"mode\": \"%s\",\n", settings.mode == Mode::Latency ? "latency" : "throughput");
  // What the timed loop does with a result (--use), and which form of the
  // predicates it calls. A whole triangulation has no such loop.
  if (!settings.end_to_end) {
    std::fprintf(out, "    \"use\": \"%s\",\n", settings.use == Use::Branch ? "branch" : "sum");
  }
  std::fprintf(out, "    \"interface\": \"%s\",\n", settings.sign ? "sign" : "value");
  if (settings.mode == Mode::Latency) {
    // The check that the calls of the latency loop did not overlap (see
    // PROBE_CALLS). "verified" is null where there is no cycle counter to
    // judge by, and false where the machine was too busy to measure the probe
    // (every result of the process is then flagged invalid).
    bool all_valid = true;
    for (const LatencyProbe& probe : probes) all_valid = all_valid && probe.valid;
    std::fprintf(out, "    \"latency_probe\": {\n");
    std::fprintf(out, "      \"description\": \"%s per call of the latency loop around the `overhead` "
                      "implementation on `uniform` cases: `shuffled` as every stream is timed (the "
                      "cases of %zu consecutive calls in shuffled places), `random_order` over %ld "
                      "cases revisited in a random order; `*_low` is the chunk %.0f%% of the way up "
                      "from the fastest, and the process stops if shuffled_low is less than "
                      "minimum_ratio times random_order_low\",\n",
                 counters.has_cycles ? "cycles" : "ns", LATENCY_BLOCK, PROBE_SLOTS,
                 100.0 * PROBE_LOW_CHUNK);
    std::fprintf(out, "      \"minimum_ratio\": %.2f,\n", PROBE_MIN_RATIO);
    std::fprintf(out, "      \"verified\": %s,\n",
                 !counters.has_cycles ? "null" : all_valid ? "true" : "false");
    std::fprintf(out, "      \"loops\": {");
    for (std::size_t i = 0; i < probes.size(); i++) {
      std::fprintf(out, "%s\"%s\": {\"shuffled\": %.4f, \"random_order\": %.4f, "
                        "\"shuffled_low\": %.4f, \"random_order_low\": %.4f}",
                   i ? ", " : "", PRED_NAME[probes[i].pred], probes[i].shuffled,
                   probes[i].random_order, probes[i].shuffled_low, probes[i].random_order_low);
    }
    std::fprintf(out, "}\n    },\n");
  }
  std::fprintf(out, "    \"protocol\": \"single pass over never-repeated inputs, one process\",\n");
  std::fprintf(out, "    \"suite\": \"%s\",\n", json_escape(settings.suite).c_str());
  std::fprintf(out, "    \"seed\": %" PRIu64 ",\n", settings.seed);
  std::fprintf(out, "    \"scale\": %g\n  },\n", settings.scale);

  // The workload manifest: definition and measured stage distribution.
  std::fprintf(out, "  \"workloads\": [\n");
  for (std::size_t i = 0; i < results.size(); i++) {
    const Result& result = results[i];
    const WorkloadSpec& workload = *result.workload;
    std::fprintf(out, "    {\"predicate\": \"%s\", \"workload\": \"%s\", \"description\": \"%s\", ",
                 predicate_name(result), workload.name, json_escape(workload.description).c_str());
    if (workload.stage_filter == REACHES_INTEGER_STAGE) {
      std::fprintf(out, "\"stage_filter\": \"reaches the integer stage\", ");
    } else if (workload.stage_filter < 0) {
      std::fprintf(out, "\"stage_filter\": null, ");
    } else {
      std::fprintf(out, "\"stage_filter\": \"%s\", ", STAGE_NAME[workload.stage_filter]);
    }
    if (workload.opt_in) {
      std::fprintf(out, "\"opt_in\": true, \"min_width\": %d, \"exponent_shift\": %d, "
                        "\"narrowest\": %d, \"widest\": %d, ",
                   workload.min_width, workload.exponent_shift, result.narrowest, result.widest);
    }
    std::fprintf(out, "\"components\": [");
    for (std::size_t c = 0; c < workload.components.size(); c++) {
      std::fprintf(out, "%s{\"generator\": \"%s/%s\", \"probability\": %g}", c ? ", " : "",
                   PRED_NAME[result.pred], workload.components[c].family,
                   workload.components[c].probability);
    }
    std::fprintf(out, "], ");
    if (workload.dimension != 0) {
      std::fprintf(out, "\"dimension\": %d, \"point_set\": \"%s\", \"points\": %ld, "
                        "\"vertices\": %ld, ",
                   workload.dimension, workload.point_set, result.points, result.vertices);
    }
    if (result.end_to_end) {
      std::fprintf(out, "\"predicate_calls\": {");
      for (int q = 0; q < NUM_PREDS; q++) {
        std::fprintf(out, "%s\"%s\": %ld", q ? ", " : "", PRED_NAME[q], result.predicate_calls[q]);
      }
      std::fprintf(out, "}, ");
    }
    std::fprintf(out, "\"calls\": %ld, \"candidates\": %ld, \"input_hash\": \"%016" PRIx64 "\", ",
                 result.calls, result.candidates, result.input_hash);
    std::fprintf(out, "\"stage_counts\": {");
    for (int s = 0; s < NUM_STAGES; s++) {
      std::fprintf(out, "%s\"%s\": %ld", s ? ", " : "", STAGE_NAME[s], result.stage_counts[s]);
    }
    std::fprintf(out, "}}%s\n", i + 1 < results.size() ? "," : "");
  }
  std::fprintf(out, "  ],\n");

  std::fprintf(out, "  \"benchmarks\": [\n");
  for (std::size_t i = 0; i < results.size(); i++) {
    const Result& result = results[i];
    const std::string name = benchmark_name(settings, result);
    std::fprintf(out, "    {\n      \"name\": \"%s\",\n      \"run_name\": \"%s\",\n", name.c_str(),
                 name.c_str());
    std::fprintf(out, "      \"run_type\": \"iteration\",\n      \"repetitions\": 1,\n"
                      "      \"repetition_index\": 0,\n      \"threads\": 1,\n");
    std::fprintf(out, "      \"iterations\": %ld,\n", result.kept_chunks * result.chunk_calls);
    std::fprintf(out, "      \"real_time\": %.6f,\n      \"cpu_time\": %.6f,\n      \"time_unit\": \"ns\",\n",
                 result.ns, result.ns);
    if (counters.has_cycles) {
      std::fprintf(out, "      \"cycles\": %.6f,\n      \"instructions\": %.6f,\n", result.cycles,
                   result.instructions);
    }
    std::fprintf(out, "      \"implementation\": \"%s\",\n      \"predicate\": \"%s\",\n"
                      "      \"workload\": \"%s\",\n",
                 settings.implementation->name, predicate_name(result), result.workload->name);
    std::fprintf(out, "      \"calls\": %ld,\n      \"chunk_calls\": %ld,\n      \"chunks\": %zu,\n"
                      "      \"chunks_kept\": %ld,\n",
                 result.calls, result.chunk_calls, result.chunks.size(), result.kept_chunks);
    std::fprintf(out, "      \"chunk_cv_percent\": %.4f,\n", result.chunk_cv_percent);
    if (result.workload->dimension != 0) {
      // A Delaunay stream or triangulation: a run that lost chunks measured
      // another part of it than a run that did not.
      std::fprintf(out, "      \"chunks_identically_distributed\": false,\n");
    }
    if (result.pcore_share >= 0) std::fprintf(out, "      \"pcore_share\": %.6f,\n", result.pcore_share);
    std::fprintf(out, "      \"checksum\": %lld,\n      \"reference_checksum\": %lld,\n"
                      "      \"checksum_checked\": %s,\n      \"checksum_ok\": %s,\n"
                      "      \"valid\": %s,\n",
                 result.checksum, result.reference_checksum,
                 result.checksum_checked ? "true" : "false", result.checksum_ok ? "true" : "false",
                 result.valid ? "true" : "false");
    std::fprintf(out, "      \"input_hash\": \"%016" PRIx64 "\",\n", result.input_hash);
    // Raw per-chunk totals, for paired comparisons between two runs.
    std::fprintf(out, "      \"chunk_ns\": [");
    for (std::size_t c = 0; c < result.chunks.size(); c++) {
      std::fprintf(out, "%s%" PRIu64, c ? ", " : "", result.chunks[c].ns);
    }
    std::fprintf(out, "],\n");
    if (counters.has_cycles) {
      std::fprintf(out, "      \"chunk_cycles\": [");
      for (std::size_t c = 0; c < result.chunks.size(); c++) {
        std::fprintf(out, "%s%" PRIu64, c ? ", " : "", result.chunks[c].cycles);
      }
      std::fprintf(out, "],\n      \"chunk_instructions\": [");
      for (std::size_t c = 0; c < result.chunks.size(); c++) {
        std::fprintf(out, "%s%" PRIu64, c ? ", " : "", result.chunks[c].instructions);
      }
      std::fprintf(out, "],\n");
    }
    std::fprintf(out, "      \"chunk_kept\": [");
    for (std::size_t c = 0; c < result.chunks.size(); c++) {
      std::fprintf(out, "%s%s", c ? ", " : "", result.chunks[c].kept ? "true" : "false");
    }
    std::fprintf(out, "]\n    }%s\n", i + 1 < results.size() ? "," : "");
  }
  std::fprintf(out, "  ]\n}\n");
}

const Implementation* find_bench_implementation(const char* name) {
  if (std::strcmp(name, overhead_implementation().name) == 0) return &overhead_implementation();
  if (std::strcmp(name, recorded_implementation().name) == 0) return &recorded_implementation();
  if (std::strcmp(name, library_sign_entry().name) == 0) return &library_sign_entry();
  return find_implementation(name);
}

void list_everything() {
  std::printf("implementations:\n");
  for (const Implementation& implementation : all_implementations()) {
    const char* reason = implementation.unavailable_reason();
    std::printf("  %-22s %s%s%s\n", implementation.name, implementation.description,
                reason ? " [unavailable: " : "", reason ? reason : "");
    if (reason) std::printf("  %-22s ]\n", "");
  }
  std::printf("  %-22s %s\n", overhead_implementation().name, overhead_implementation().description);
  std::printf("  %-22s %s\n", recorded_implementation().name,
              recorded_implementation().description);
  std::printf("  %-22s %s\n", library_sign_entry().name, library_sign_entry().description);
  std::printf("predicates:\n ");
  for (int p = 0; p < NUM_PREDS; p++) std::printf(" %s", PRED_NAME[p]);
  std::printf("\nworkloads (calls at scale 1 for orient2d, orient3d, incircle, insphere):\n");
  for (const bool opt_in : {false, true}) {
    if (opt_in) std::printf("opt-in workloads (measured only when named with --workload):\n");
    for (const WorkloadSpec& workload : all_workloads()) {
      if (workload.opt_in != opt_in) continue;
      std::printf("  %-22s %8ld %8ld %8ld %8ld  %s\n", workload.name, workload.calls[0],
                  workload.calls[1], workload.calls[2], workload.calls[3], workload.description);
    }
  }
  std::printf("workloads of --suite delaunay (points at scale 1), next to `uniform`:\n");
  for (const WorkloadSpec& workload : delaunay_workloads()) {
    if (workload.dimension == 0) continue;
    std::printf("  %-26s %8ld  %s\n", workload.name, workload.points, workload.description);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const char* impl_name = "reference";
  const char* out_path = nullptr;
  std::vector<std::string> preds, workloads;
  Settings settings;
  bool force_wall_clock = false, smoke = false;

  std::string command_line = "bench_predicates";
  for (int i = 1; i < argc; i++) command_line += std::string(" ") + argv[i];

  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == "--impl" && has_value) {
      impl_name = argv[++i];
    } else if (arg == "--suite" && has_value) {
      settings.suite = argv[++i];
    } else if (arg == "--end-to-end") {
      settings.end_to_end = true;
    } else if (arg == "--pred" && has_value) {
      preds = split(argv[++i]);
    } else if (arg == "--workload" && has_value) {
      workloads = split(argv[++i]);
    } else if (arg == "--scale" && has_value) {
      settings.scale = std::atof(argv[++i]);
    } else if (arg == "--seed" && has_value) {
      settings.seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--min-pcore-share" && has_value) {
      settings.min_pcore_share = std::atof(argv[++i]);
    } else if (arg == "--out" && has_value) {
      out_path = argv[++i];
    } else if (arg == "--latency") {
      settings.mode = Mode::Latency;
    } else if (arg == "--use" && has_value) {
      const std::string use = argv[++i];
      if (use != "sum" && use != "branch") {
        std::fprintf(stderr, "unknown use '%s': sum or branch\n", use.c_str());
        return EXIT_USAGE;
      }
      settings.use = use == "branch" ? Use::Branch : Use::Sum;
    } else if ((arg == "--stack-offset" || arg == "--input-offset") && has_value) {
      // Where the stack of the timed calls and the inputs lie (placement.h).
      const bool stack = arg == "--stack-offset";
      const std::size_t step = stack ? 16 : sizeof(double);
      const char* const text = argv[++i];
      char* end = nullptr;
      const unsigned long long offset = std::strtoull(text, &end, 10);
      if (*text < '0' || *text > '9' || *end != '\0' || offset >= PLACEMENT_PERIOD ||
          offset % step != 0) {
        std::fprintf(stderr, "%s takes a multiple of %zu below %zu, not '%s'\n", arg.c_str(), step,
                     PLACEMENT_PERIOD, text);
        return EXIT_USAGE;
      }
      (stack ? g_placement.stack_offset : g_placement.input_offset) =
          static_cast<std::size_t>(offset);
    } else if (arg == "--wall-clock") {
      force_wall_clock = true;
    } else if (arg == "--smoke") {
      smoke = true;
      settings.scale = 0.002;
    } else if (arg == "--manifest") {
      settings.manifest_only = true;
    } else if (arg == "--list") {
      list_everything();
      return 0;
    } else {
      usage();
      return EXIT_USAGE;
    }
  }
  if (!(settings.scale > 0.0)) {
    std::fprintf(stderr, "--scale must be positive\n");
    return EXIT_USAGE;
  }

  // Unknown names are errors, not empty selections.
  for (const std::string& name : preds) {
    bool known = false;
    for (int p = 0; p < NUM_PREDS; p++) known = known || name == PRED_NAME[p];
    if (!known) {
      std::fprintf(stderr, "unknown predicate '%s'\n", name.c_str());
      return EXIT_USAGE;
    }
  }
  if (settings.suite == "standard") {
    settings.workloads = &all_workloads();
  } else if (settings.suite == "delaunay") {
    settings.workloads = &delaunay_workloads();
  } else {
    std::fprintf(stderr, "unknown suite '%s': standard or delaunay\n", settings.suite.c_str());
    return EXIT_USAGE;
  }
  for (const std::string& name : workloads) {
    bool known = false;
    for (const WorkloadSpec& workload : *settings.workloads) known = known || name == workload.name;
    if (!known) {
      std::fprintf(stderr, "unknown workload '%s' in the suite '%s' (see --list)\n", name.c_str(),
                   settings.suite.c_str());
      return EXIT_USAGE;
    }
  }
  settings.implementation = find_bench_implementation(impl_name);
  if (!settings.implementation) {
    std::fprintf(stderr, "unknown implementation '%s' (see --list)\n", impl_name);
    return EXIT_USAGE;
  }
  if (const char* reason = settings.implementation->unavailable_reason()) {
    std::fprintf(stderr, "SKIPPED: implementation '%s' is unavailable: %s\n", impl_name, reason);
    return EXIT_UNAVAILABLE;
  }
  settings.check_checksum = settings.implementation != &overhead_implementation();
  if (settings.implementation == &library_sign_entry()) {
    settings.sign = &library_sign_implementation();
  }
  // The loops of sign_kernel.h measure throughput, and a whole triangulation
  // has its own use of the signs.
  if (settings.mode == Mode::Latency && (settings.sign || settings.use == Use::Branch)) {
    std::fprintf(stderr, "--latency has no loop for --impl %s or for --use branch\n",
                 library_sign_entry().name);
    return EXIT_USAGE;
  }
  if (settings.use == Use::Branch && settings.end_to_end) {
    std::fprintf(stderr, "--use branch is a use of the timed loops: not with --end-to-end\n");
    return EXIT_USAGE;
  }
  // A whole triangulation needs real signs; recorded signs need a triangulation.
  const bool is_overhead = settings.implementation == &overhead_implementation();
  const bool is_recorded = settings.implementation == &recorded_implementation();
  if (settings.end_to_end
          ? (settings.suite != "delaunay" || is_overhead || settings.manifest_only ||
             settings.mode == Mode::Latency || !preds.empty())
          : is_recorded) {
    std::fprintf(stderr, "--end-to-end needs --suite delaunay and takes no --pred, --latency, "
                         "--manifest or --impl overhead; --impl recorded needs --end-to-end\n");
    return EXIT_USAGE;
  }

  initialize_implementations();
  const std::string qos = request_performance_cores();
  const CounterInfo& counters = counters_init(force_wall_clock);
  const bool settled = wait_for_performance_core(settings.min_pcore_share);
  if (!settled) {
    std::fprintf(stderr, "WARNING: this process did not reach a performance core in its "
                         "warm-up; expect chunks to be discarded\n");
  }
  const CounterSample read_overhead = measure_read_overhead();
  const Machine machine = describe_machine();

  std::vector<Result> results;
  Buffers buffers;
  buffers.sides.reserve(1, 0);
  new (buffers.sides.data()) BranchSides();

  // --latency: first make sure that this processor waits (see PROBE_CALLS).
  std::vector<LatencyProbe> probes;
  bool latency_verified = true;
  for (int p = 0; p < NUM_PREDS; p++) {
    if (settings.mode != Mode::Latency || settings.manifest_only || !contains(preds, PRED_NAME[p])) {
      continue;
    }
    bool selected = false;
    for (const WorkloadSpec& workload : *settings.workloads) {
      selected = selected || (workload.calls[p] != 0 && contains(workloads, workload.name));
    }
    if (!selected) continue;
    LatencyProbe probe;
    std::string error;
    if (!probe_latency(settings, counters, read_overhead, static_cast<Pred>(p), buffers, &probe,
                       &error)) {
      std::fprintf(stderr, "ERROR: latency probe of %s: %s\n", PRED_NAME[p], error.c_str());
      return EXIT_CHECKSUM;
    }
    probes.push_back(probe);
    if (!counters.has_cycles) continue;
    if (!probe.valid) {
      latency_verified = false;
    } else if (probe.shuffled_low < PROBE_MIN_RATIO * probe.random_order_low) {
      std::fprintf(stderr,
                   "ERROR: --latency: this processor lets the calls of the latency loop overlap. "
                   "Around the `overhead` implementation a fast chunk of the loop of %s takes %.2f "
                   "cycles per call on shuffled cases and %.2f on %ld cases in a random order, "
                   "which no predictor of addresses can follow. Nothing was measured.\n",
                   PRED_NAME[p], probe.shuffled_low, probe.random_order_low, PROBE_SLOTS);
      return EXIT_CHECKSUM;
    }
  }

  for (const WorkloadSpec& workload : *settings.workloads) {
    if (!settings.end_to_end) break;
    if (workload.dimension == 0 || !contains(workloads, workload.name)) continue;
    Result result;
    std::string error;
    if (!measure_end_to_end(settings, counters, read_overhead, workload, &result, &error)) {
      std::fprintf(stderr, "ERROR: %s: %s\n", workload.name, error.c_str());
      return EXIT_CHECKSUM;
    }
    results.push_back(std::move(result));
  }
  for (int p = 0; p < NUM_PREDS; p++) {
    if (settings.end_to_end || !contains(preds, PRED_NAME[p])) continue;
    for (const WorkloadSpec& workload : *settings.workloads) {
      if (workload.calls[p] == 0 || !contains(workloads, workload.name)) continue;
      // An opt-in workload runs only when it is named.
      if (workload.opt_in && workloads.empty()) continue;
      Result result;
      std::string error;
      if (!measure(settings, counters, read_overhead, static_cast<Pred>(p), workload, buffers,
                   &result, &error)) {
        std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], workload.name, error.c_str());
        return EXIT_CHECKSUM;
      }
      results.push_back(std::move(result));
    }
  }
  if (results.empty()) {
    std::fprintf(stderr, "nothing selected: no chosen workload is defined for a chosen predicate\n");
    return EXIT_USAGE;
  }

  if (settings.manifest_only) {
    print_manifest(results);
    return 0;
  }
  if (!latency_verified) {
    // Not known whether the calls overlapped: no result of this process counts.
    for (Result& result : results) result.valid = false;
    std::fprintf(stderr, "INVALID: --latency: too many chunks of the latency probe were disturbed "
                         "to tell whether this processor waits for the results\n");
  }

  if (out_path) {
    std::FILE* out = std::fopen(out_path, "w");
    if (!out) {
      std::fprintf(stderr, "cannot write %s\n", out_path);
      return EXIT_USAGE;
    }
    write_json(out, settings, counters, read_overhead, machine, qos, command_line, probes, results);
    std::fclose(out);
    print_table(settings, counters, probes, results);
  } else {
    write_json(stdout, settings, counters, read_overhead, machine, qos, command_line, probes,
               results);
  }

  bool all_valid = true, all_checksums = true;
  for (const Result& result : results) {
    all_valid = all_valid && result.valid;
    if (!result.checksum_ok) {
      all_checksums = false;
      std::fprintf(stderr,
                   result.end_to_end
                       ? "CHECKSUM MISMATCH: %s is not the triangulation of the exact signs "
                         "(%lld simplices created, %lld expected)\n"
                       : "CHECKSUM MISMATCH: %s returned sign sum %lld, the reference %lld\n",
                   benchmark_name(settings, result).c_str(), result.checksum,
                   result.reference_checksum);
    }
  }
  if (!all_checksums) {
    if (!settings.implementation->comparator) return EXIT_CHECKSUM;
    std::fprintf(stderr, "'%s' is a comparator: measured anyway, and the mismatch is recorded "
                         "in the result\n",
                 settings.implementation->name);
  }
  if (!all_valid) {
    std::fprintf(stderr,
                 "INVALID: at least one result kept fewer than %.0f%% of its chunks (the process was "
                 "moved between cores: machine too busy?)%s\n",
                 100.0 * MIN_KEPT_CHUNKS, smoke ? "; ignored by --smoke" : "");
    if (!smoke) return EXIT_INVALID;
  }
  return 0;
}
