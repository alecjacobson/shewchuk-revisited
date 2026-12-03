// The fuzz target (libFuzzer interface): one call of one predicate per input,
// with the exact oracle as the property.
//
//   cmake -S . -B build-fuzz -DSHEWCHUK_BUILD_FUZZER=ON \
//     -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
//   cmake --build build-fuzz --target fuzz_predicates -j 4
//   mkdir corpus
//   build-fuzz/tests/fuzz/fuzz_predicates corpus tests/fuzz/corpus \
//     -max_total_time=300 -rss_limit_mb=1024
//
// The first directory receives what the engine finds; the second, the
// checked-in seeds, is only read. Without any directory the run starts from
// nothing. (No option about the length of the inputs is needed: for a target
// with a custom mutator the engine does not start with short inputs, and its
// limit of 4096 bytes holds every normal form from the first input on.)
//
// The input is a byte string that fuzz_case.h maps to a call; the property
// is fuzz_property.h. A call that violates it is printed and the process
// aborts, which makes the engine write the input to a file crash-<hash>;
// `fuzz_predicates crash-<hash>` or, with any compiler and no fuzzing
// engine, `fuzz_replay crash-<hash>` runs it again.
//
// When the process ends it prints the route table: per predicate, how many
// calls were decided by each route of the library, and when each route was
// first taken.
//
// What the engine is told beyond code coverage. The library has few
// branches, and the engine has covered them within seconds; after that code
// coverage says nothing. So each call also marks three things as if they
// were code that ran: the route with the exact sign, the route with "the
// guard stopped the first test" (and whether that test had passed a wrong
// sign), and, per filter, the share of its error bound that the evaluation
// needed, in steps of 1/32. They are counters of
// the kind the compiler's coverage instrumentation makes, handed to the
// engine the way an instrumented module hands over its own. An input that
// is the first to mark one of them is kept, so the corpus grows a member
// per route and sign, and climbs towards the error bounds; and the engine's
// corpus minimization (-merge=1) keeps a file for each of them.
//
// Environment:
//   SHEWCHUK_FUZZ_MUTATOR=default   leave mutation to the engine's own
//                                   byte-level mutators (to compare with)
//   SHEWCHUK_FUZZ_FEATURES=none     mark nothing in the extra counters
//   SHEWCHUK_FUZZ_ROUTES=FILE       also write the route table to FILE
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fuzz_case.h"
#include "fuzz_property.h"
#include "generators.h"

using namespace shewchuk_fuzz;
using shewchuk_test::NUM_PREDS;

extern "C" {
// The engine's own mutators.
std::size_t LLVMFuzzerMutate(std::uint8_t* data, std::size_t size, std::size_t max_size);
// How a module with coverage instrumentation hands its counters and the
// table of their code addresses to the engine.
void __sanitizer_cov_8bit_counters_init(std::uint8_t* start, std::uint8_t* stop);
void __sanitizer_cov_pcs_init(const std::uintptr_t* start, const std::uintptr_t* stop);
}

namespace {

// The features (see the top): one counter each, cleared by the engine before
// every input and read after it. The engine wants a table of code addresses
// of the same length; it uses them only to print, and gets the addresses of
// the counters.
const int NUM_SIGNS = 3, NEEDS_STEPS = 48;
const int ROUTE_FEATURES = NUM_PREDS * NUM_ROUTES * NUM_SIGNS;
const int GUARD_FEATURES = NUM_PREDS * NUM_ROUTES;
const int NEEDS_FEATURES = NUM_PREDS * NUM_RECORDED_FILTERS * NEEDS_STEPS;
const int SAVED_FEATURES = NUM_PREDS;
const int NUM_FEATURES = ROUTE_FEATURES + GUARD_FEATURES + NEEDS_FEATURES + SAVED_FEATURES;
std::uint8_t features[NUM_FEATURES];
struct {
  std::uintptr_t address, flags;
} feature_addresses[NUM_FEATURES];

bool custom_mutator = true, extra_features = true;
Tally tally;
std::chrono::steady_clock::time_point first_call;

double seconds_since_first_call() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - first_call).count();
}

void print_table() {
  // (A process that only directs others, as the engine's minimization does,
  // has made no call.)
  if (tally.calls == 0) return;
  print_routes(tally, stderr, true);
  if (const char* path = std::getenv("SHEWCHUK_FUZZ_ROUTES")) {
    if (std::FILE* file = std::fopen(path, "w")) {
      print_routes(tally, file, true);
      std::fclose(file);
    }
  }
}

void mark(const Case& one, const Outcome& outcome) {
  if (!extra_features || outcome.route < 0) return;
  const int p = one.pred;
  features[(p * NUM_ROUTES + outcome.route) * NUM_SIGNS + (outcome.exact + 1)] = 1;
  if (outcome.guard_stopped) features[ROUTE_FEATURES + p * NUM_ROUTES + outcome.route] = 1;
  if (outcome.guard_saved) features[ROUTE_FEATURES + GUARD_FEATURES + NEEDS_FEATURES + p] = 1;
  for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
    if (!outcome.filter_checked[index]) continue;
    const double steps = std::floor(outcome.filter_needs[index] * 32.0);
    const int step = steps >= NEEDS_STEPS - 1 ? NEEDS_STEPS - 1 : steps > 0 ? static_cast<int>(steps) : 0;
    features[ROUTE_FEATURES + GUARD_FEATURES +
                   (p * NUM_RECORDED_FILTERS + index) * NEEDS_STEPS + step] = 1;
  }
}

}  // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  const char* mutator = std::getenv("SHEWCHUK_FUZZ_MUTATOR");
  custom_mutator = mutator == nullptr || std::strcmp(mutator, "default") != 0;
  const char* wanted = std::getenv("SHEWCHUK_FUZZ_FEATURES");
  extra_features = wanted == nullptr || std::strcmp(wanted, "none") != 0;
  std::fprintf(stderr, "fuzz_predicates: %s; %s\n",
               custom_mutator ? "the structure-aware mutator of tests/fuzz/fuzz_case.cpp"
                              : "the engine's own byte-level mutators",
               extra_features ? "routes, signs and filter headroom marked as features"
                              : "code coverage only");
  if (extra_features) {
    for (int i = 0; i < NUM_FEATURES; i++) {
      feature_addresses[i] = {reinterpret_cast<std::uintptr_t>(&features[i]), 0};
    }
    __sanitizer_cov_8bit_counters_init(features, features + NUM_FEATURES);
    __sanitizer_cov_pcs_init(&feature_addresses[0].address,
                             &feature_addresses[0].address + 2 * NUM_FEATURES);
  }
  // The generators, and with them the 1996 reference that some of them
  // consult, are set up before the first input.
  shewchuk_test::all_generators();
  std::atexit(print_table);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (tally.calls == 0) first_call = std::chrono::steady_clock::now();
  const Case one = decode(data, size);
  const Outcome outcome = check(one);
  const bool first = outcome.route >= 0 && tally.count[one.pred][outcome.route] == 0;
  tally.add(one, outcome, first ? seconds_since_first_call() : 0.0);
  mark(one, outcome);
  if (outcome.violated != nullptr) {
    print_violation(one, outcome, stderr);
    std::fprintf(stderr, "  after %ld calls of this process\n", tally.calls);
    std::fflush(stderr);
    std::abort();
  }
  return 0;
}

extern "C" std::size_t LLVMFuzzerCustomMutator(std::uint8_t* data, std::size_t size,
                                               std::size_t max_size, unsigned int seed) {
  if (!custom_mutator) return LLVMFuzzerMutate(data, size, max_size);
  shewchuk_test::Rng random(seed);
  // One time in sixteen the engine's own mutators work on the bytes: bit
  // patterns no edit produces, and edits appended to a base.
  if (random.below(16) == 0) return LLVMFuzzerMutate(data, size, max_size);
  Case one = decode(data, size);
  mutate(one, random);
  if (normal_form_size(one.pred) <= max_size) return encode(one, data);
  // The engine allows fewer bytes than the normal form has: a generated
  // base, and as many edits as fit. This happens only in a run that is given
  // a -max_len below the largest normal form (121 bytes). By default the
  // limit is 4096 bytes from the first input on: the engine's own growth of
  // the length (-len_control) is off for a target with a custom mutator.
  if (max_size < GENERATOR_BASE_SIZE) return LLVMFuzzerMutate(data, size, max_size);
  const Pred pred = static_cast<Pred>(random.below(NUM_PREDS));
  const int family_index =
      static_cast<int>(random.below(static_cast<std::uint64_t>(num_families(pred))));
  const std::uint64_t stream = random.u64();
  encode_generator_base(pred, family_index, stream, data);
  std::size_t written = GENERATOR_BASE_SIZE;
  while (written + EDIT_SIZE <= max_size && random.below(3) == 0) {
    encode_edit(random_edit(pred, random), data + written);
    written += EDIT_SIZE;
  }
  return written;
}
