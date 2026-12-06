// A caller compiled with fast-math flags and link-time optimization still
// gets exact results from the library.
//
// The library promises that the code calling it may be compiled with any
// flags. Link-time optimization is where that could break: the optimizer
// sees the caller (lto_caller.cpp, compiled with -O3 -ffast-math) and the
// library together, may inline the predicates into the caller, and generates
// all machine code at link time, on a link line that carries the caller's
// flags. This test runs the whole quick corpus through such a caller, in
// both forms of the interface, and hands the sign-returning form cases with
// a NaN or an infinite coordinate: the caller's flags say that there is no
// such thing, and the int must be SHEWCHUK_SIGN_NOT_FINITE all the same.
// The caller also asks, in its own file, whether the int is
// SHEWCHUK_SIGN_NOT_FINITE, and that answer must be the one the int gives:
// yes for every such call, no for every case of the corpus. It asks twice:
// in a function that does nothing else, and in one that has its compiler
// inline whatever it calls (`flatten`) and computes with a double of its own.
// And through four more functions of that second shape it calls the
// value-returning form: each must return the recorded value for every case of
// the corpus, bit for bit, and a NaN for every call with a coordinate that is
// not finite. So must four functions of a second caller
// (lto_caller_default_flags.cpp), which is compiled with -O3 and nothing
// else: the compiler's own floating-point options.
//
// What the fourth check is for (issue #126). GCC compiles a copy of a
// predicate that it inlines into a function of a caller with the caller's
// floating-point options, and contraction, which GCC has on by default, is
// one of them. With the library compiled for link-time optimization, as it
// was until that issue, the first filters of orient3d, incircle and insphere
// were a part of the caller's functions, with 4, 7 and 12 or 13 fused
// multiply-adds, and the doubles those functions returned were not the
// library's:
//   - from the caller with the compiler's own options, with every GCC that
//     was tried: 13.3, 14.2 and 15.2 on x86-64 Linux, 13.3 on arm64 Linux,
//     16.2 on arm64 macOS (85,481 of the 920,000 cases of the corpus with
//     that last one);
//   - from the fast-math caller, with GCC for arm64 only (96,528 of the
//     920,000 with GCC 16.2 on macOS and with GCC 13.3 on Linux): GCC for
//     x86-64 calls the predicates from that caller.
// No sign was another, and a search at the bounds of such filters found no
// input with a wrong sign (docs/exactness.md); nothing proves that there is
// none, because the error bounds of the first filters are derived for
// operations that are each rounded once. With GCC the project's build
// therefore never compiles the library for link-time optimization (-fno-lto
// behind the options of the build: shewchuk_kept_out_of_callers in
// src/CMakeLists.txt), and all eight functions call the predicates. The
// library of this test is given that option by a line of
// tests/CMakeLists.txt, so this test says what the option does for a
// caller and not whether the shipped library has it: the test
// library.consumer_lto asks the shipped target (tests/lto_consumer/). The
// function of the first shape, which the first check uses, does not see any
// of this: with fast-math flags GCC calls the predicates from it either way.
// clang and MSVC pass this check with their library compiled for link-time
// optimization: a copy that they inline keeps the library's arithmetic
// (tools/lto_caller_scan.py measures that).
//
// With GCC the first three checks then pass whatever the source does: its
// library is no longer one that a link can inline from. They hold the
// attribute of the sign-returning functions with clang, as before.
//
// What the first three checks are for. The four sign-returning functions are
// kept out of their callers (SHEWCHUK_NOINLINE in src/predicates.cpp). Without
// the attribute:
//   - Apple clang 21 with -flto=thin inlines three of them into the caller,
//     and the copy is compiled under the caller's declaration of the
//     predicate, which says that its value is no NaN. With the conversion as
//     the chain of comparisons that it was until issue #107, the copy had
//     lost the comparison that tells a NaN, and 42,813 of the 57,500 such
//     calls of this test returned 0. With the conversion as it is now the
//     int that is handed on is right, and the caller's question is answered
//     at compile time: "no", for 42,813 of the 57,500 calls. Only the second
//     check sees that. Clang 21.1.8 on x86-64 Linux gives the same count;
//   - GCC 16 (arm64 macOS) hands on the right int and answers the question
//     right in the function that does nothing else, and answers "no" for
//     each of the 57,500 calls in the function of the other shape, into
//     which it inlines the sign-returning function and compiles the copy
//     with the caller's flags (lto_caller.cpp). Only the third check sees
//     that;
//   - LLVM 22 (arm64 macOS) and GCC 15.2 on x86-64 Linux answer every
//     question of this test right: with those compilers it passes with and
//     without the attribute.
//
//   test_lto_caller exact       The library as the project builds it (strict
//                               flags last), with the caller's flags in front
//                               and link-time optimization. Must return the
//                               recorded values bit for bit.
//   test_lto_caller contracted  NEGATIVE CONTROL: the same, but the library
//                               copy is built with -ffp-contract=fast, as if
//                               the strict flags had been lost. Must NOT
//                               return the recorded values.
//
// Exit status: 0 pass, 1 fail, 2 usage error, 77 skipped.
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

#include "corpus.h"
#include "generators.h"
#include "oracle.h"
#include "shewchuk/predicates.h"

using namespace shewchuk_test;

extern "C" {
double shewchuk_lto_caller_exact(int predicate, const double* c);
double shewchuk_lto_caller_contracted(int predicate, const double* c);
int shewchuk_lto_caller_exact_sign(int predicate, const double* c);
int shewchuk_lto_caller_contracted_sign(int predicate, const double* c);
// The caller's own answer to "is the int SHEWCHUK_SIGN_NOT_FINITE?", 1 or 0.
int shewchuk_lto_caller_exact_orient2d_is_not_finite(const double* c);
int shewchuk_lto_caller_exact_orient3d_is_not_finite(const double* c);
int shewchuk_lto_caller_exact_incircle_is_not_finite(const double* c);
int shewchuk_lto_caller_exact_insphere_is_not_finite(const double* c);
int shewchuk_lto_caller_contracted_orient2d_is_not_finite(const double* c);
int shewchuk_lto_caller_contracted_orient3d_is_not_finite(const double* c);
int shewchuk_lto_caller_contracted_incircle_is_not_finite(const double* c);
int shewchuk_lto_caller_contracted_insphere_is_not_finite(const double* c);
// The same answer from a function of the caller that has its compiler inline
// whatever it calls and that counts its calls in `*calls`.
int shewchuk_lto_caller_exact_orient2d_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_exact_orient3d_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_exact_incircle_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_exact_insphere_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_contracted_orient2d_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_contracted_orient3d_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_contracted_incircle_is_not_finite_flat(const double* c, double* calls);
int shewchuk_lto_caller_contracted_insphere_is_not_finite_flat(const double* c, double* calls);
// The value of the predicate from a function of the caller of that shape.
double shewchuk_lto_caller_exact_orient2d_flat(const double* c, double* calls);
double shewchuk_lto_caller_exact_orient3d_flat(const double* c, double* calls);
double shewchuk_lto_caller_exact_incircle_flat(const double* c, double* calls);
double shewchuk_lto_caller_exact_insphere_flat(const double* c, double* calls);
double shewchuk_lto_caller_contracted_orient2d_flat(const double* c, double* calls);
double shewchuk_lto_caller_contracted_orient3d_flat(const double* c, double* calls);
double shewchuk_lto_caller_contracted_incircle_flat(const double* c, double* calls);
double shewchuk_lto_caller_contracted_insphere_flat(const double* c, double* calls);
// The same from a caller compiled with -O3 and the compiler's own
// floating-point options (lto_caller_default_flags.cpp), linked with the
// library of the "exact" test.
double shewchuk_lto_caller_default_flags_orient2d_flat(const double* c, double* calls);
double shewchuk_lto_caller_default_flags_orient3d_flat(const double* c, double* calls);
double shewchuk_lto_caller_default_flags_incircle_flat(const double* c, double* calls);
double shewchuk_lto_caller_default_flags_insphere_flat(const double* c, double* calls);
}

namespace {

const int EXIT_SKIPPED = 77;

#if SHEWCHUK_HAVE_LTO_CALLER
// Null if code built with the test's target flags can run on this CPU.
const char* cpu_unavailable_reason() {
#if SHEWCHUK_LTO_CALLER_USES_FMA
  // The caller and the library copies are compiled with -mfma, so that the
  // compiler has an instruction to contract to.
  if (!__builtin_cpu_supports("fma")) return "this CPU has no FMA instructions";
#endif
  return nullptr;
}

// One function of the caller per predicate, in the order of `Pred`.
using IsNotFinite = int (*)(const double*);
using IsNotFiniteFlat = int (*)(const double*, double*);
using ValueFlat = double (*)(const double*, double*);

// The bits of a double. A NaN is told by them here, and not by a comparison:
// the functions of the caller that return these doubles are compiled with
// flags that say that no value is a NaN.
std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}
bool is_nan_by_its_bits(double x) {
  return (bits_of(x) & 0x7fffffffffffffffull) > 0x7ff0000000000000ull;
}

// What a function of the caller returns, read back from a volatile object:
// whatever the caller's flags let a link-time optimizer assume about the
// value ends there.
double through_memory(double value) {
  volatile double object = value;
  return object;
}

// The value-returning form through the four functions of one caller that
// inline whatever they call and count their calls: values that are not the
// ones the first function of the fast-math caller returned (per predicate),
// values with a wrong sign, the hash of the values, calls with a coordinate
// that is not finite that did not return a NaN, and the count of the calls.
struct FlatValues {
  const char* flags;           // the flags the caller is compiled with
  const ValueFlat* functions;  // one per predicate, or null: not a part of the run
  Hash64 hash{};
  long other_values[NUM_PREDS] = {};
  long other_values_total = 0, wrong_signs = 0, not_nan = 0;
  double calls = 0.0;
};

int run(double (*call)(int, const double*), int (*sign_call)(int, const double*),
        const IsNotFinite* is_not_finite, const IsNotFiniteFlat* is_not_finite_flat,
        const ValueFlat* value_flat, const ValueFlat* value_flat_default_flags,
        bool expect_exact) {
  const Tier& tier = *find_tier("quick");
  Hash64 corpus_hash, value_hash;
  long cases = 0, wrong = 0;
  // The sign-returning form: ints that are not the exact sign, and calls
  // with a coordinate that is not finite, some of which were not flagged.
  long sign_form_wrong = 0, not_finite_calls = 0, not_flagged = 0;
  // The caller's own comparison of the int with SHEWCHUK_SIGN_NOT_FINITE:
  // calls with a coordinate that is not finite for which it said "no", and
  // cases of the corpus for which it said "yes".
  long caller_missed = 0, caller_false_alarms = 0;
  // The same for the functions of the caller that inline whatever they call
  // and count their calls, and that count.
  long flat_missed = 0, flat_false_alarms = 0;
  double flat_calls = 0.0;
  // The value-returning form through functions of that second shape, of
  // two callers: the one compiled with fast-math flags, and one compiled with
  // -O3 and the compiler's own floating-point options.
  FlatValues flat_values[2] = {{"-O3 -ffast-math", value_flat},
                               {"-O3 and the compiler's own floating-point options",
                                value_flat_default_flags}};
  const double not_finite[3] = {std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::infinity(),
                                -std::numeric_limits<double>::infinity()};
  for_each_case(tier.cases_per_generator, [&](const Generator& generator, const double* c) {
    const Pred pred = generator.pred;
    cases++;
    for (int i = 0; i < NUM_COORDS[pred]; i++) corpus_hash.add_double(c[i]);
    const double value = call(pred, c);
    value_hash.add_double(value);
    // A NaN has no sign: never let it pass as "zero".
    const int exact_sign = oracle_sign(pred, c);
    if (!std::isfinite(value) || sign_of(value) != exact_sign) wrong++;
    if (sign_call(pred, c) != exact_sign) sign_form_wrong++;
    if (is_not_finite[pred](c) != 0) caller_false_alarms++;
    if (is_not_finite_flat[pred](c, &flat_calls) != 0) flat_false_alarms++;
    for (FlatValues& flat : flat_values) {
      if (flat.functions == nullptr) continue;
      const double flat_value = through_memory(flat.functions[pred](c, &flat.calls));
      flat.hash.add_double(flat_value);
      if (is_nan_by_its_bits(flat_value) || std::isinf(flat_value) ||
          sign_of(flat_value) != exact_sign) {
        flat.wrong_signs++;
      }
      if (bits_of(flat_value) != bits_of(value)) {
        flat.other_values[pred]++;
        flat.other_values_total++;
      }
    }
    // Every 16th case once more with one coordinate replaced: each
    // coordinate and each of the three values in turn.
    if (cases % 16 == 0) {
      double replaced[15];
      for (int i = 0; i < NUM_COORDS[pred]; i++) replaced[i] = c[i];
      const long turn = cases / 16;
      replaced[turn % NUM_COORDS[pred]] = not_finite[turn % 3];
      not_finite_calls++;
      if (sign_call(pred, replaced) != SHEWCHUK_SIGN_NOT_FINITE) not_flagged++;
      if (is_not_finite[pred](replaced) != 1) caller_missed++;
      if (is_not_finite_flat[pred](replaced, &flat_calls) != 1) flat_missed++;
      for (FlatValues& flat : flat_values) {
        if (flat.functions == nullptr) continue;
        if (!is_nan_by_its_bits(through_memory(flat.functions[pred](replaced, &flat.calls)))) {
          flat.not_nan++;
        }
      }
    }
  });

  std::printf("%ld cases, %ld wrong signs\n", cases, wrong);
  std::printf("the sign-returning form: %ld of %ld ints are not the exact sign; %ld of %ld calls "
              "with a NaN or infinite coordinate did not return SHEWCHUK_SIGN_NOT_FINITE\n",
              sign_form_wrong, cases, not_flagged, not_finite_calls);
  std::printf("the caller's own comparison of that int with SHEWCHUK_SIGN_NOT_FINITE: for %ld of "
              "%ld calls with a NaN or infinite coordinate it said that the int is another; for "
              "%ld of %ld cases with finite coordinates it said that the int is that one\n",
              caller_missed, not_finite_calls, caller_false_alarms, cases);
  std::printf("the same comparison in a function of the caller that inlines whatever it calls and "
              "counts its calls in a double: for %ld of %ld calls with a NaN or infinite "
              "coordinate it said that the int is another; for %ld of %ld cases with finite "
              "coordinates it said that the int is that one; it counted %.0f of its %ld calls\n",
              flat_missed, not_finite_calls, flat_false_alarms, cases, flat_calls,
              cases + not_finite_calls);
  for (const FlatValues& flat : flat_values) {
    if (flat.functions == nullptr) {
      std::printf("the value-returning form in functions that inline whatever they call, of a "
                  "caller compiled with %s: not a part of this run\n", flat.flags);
      continue;
    }
    std::printf("the value-returning form in functions that inline whatever they call and count "
                "their calls in a double, of a caller compiled with %s: %ld of %ld values are "
                "not the ones the fast-math caller's first function returned (orient2d %ld, "
                "orient3d %ld, incircle %ld, insphere %ld), %ld have a wrong sign; %ld of %ld "
                "calls with a NaN or infinite coordinate did not return a NaN; they counted "
                "%.0f of their %ld calls; value hash %016" PRIx64 "\n",
                flat.flags, flat.other_values_total, cases, flat.other_values[ORIENT2D],
                flat.other_values[ORIENT3D], flat.other_values[INCIRCLE],
                flat.other_values[INSPHERE], flat.wrong_signs, flat.not_nan, not_finite_calls,
                flat.calls, cases + not_finite_calls, flat.hash.value());
  }
  std::printf("corpus hash: %016" PRIx64 "\n", corpus_hash.value());
  std::printf("value hash:  %016" PRIx64 " (recorded library value hash: %016" PRIx64 ")\n",
              value_hash.value(), tier.library_value_hash);

  if (corpus_hash.value() != tier.corpus_hash) {
    std::printf("FAIL: corpus hash differs from the recorded %016" PRIx64 "\n", tier.corpus_hash);
    return 1;
  }
  // The library's own recorded values (corpus.h): the reference's, except
  // where its exact integer stage decides.
  const bool exact = wrong == 0 && value_hash.value() == tier.library_value_hash;
  if (expect_exact) {
    if (!exact) {
      std::printf("FAIL: the caller's flags or link-time optimization changed the library's "
                  "arithmetic\n");
      return 1;
    }
    if (sign_form_wrong != 0 || not_flagged != 0) {
      std::printf("FAIL: the caller's flags or link-time optimization changed what the "
                  "sign-returning form returns\n");
      return 1;
    }
    if (caller_missed != 0 || caller_false_alarms != 0 || flat_missed != 0 ||
        flat_false_alarms != 0) {
      std::printf("FAIL: the caller's comparison of the int with SHEWCHUK_SIGN_NOT_FINITE is not "
                  "what the int says: a sign-returning function was compiled as a part of the "
                  "caller, whose flags say that no value is a NaN\n");
      return 1;
    }
    if (flat_calls != static_cast<double>(cases + not_finite_calls)) {
      std::printf("FAIL: the functions of the caller that count their calls did not count the "
                  "calls that were made\n");
      return 1;
    }
    for (const FlatValues& flat : flat_values) {
      if (flat.functions == nullptr) continue;
      if (flat.calls != static_cast<double>(cases + not_finite_calls)) {
        std::printf("FAIL: the functions of the caller compiled with %s that count their calls "
                    "did not count the calls that were made\n", flat.flags);
        return 1;
      }
      if (flat.hash.value() != tier.library_value_hash || flat.other_values_total != 0 ||
          flat.wrong_signs != 0) {
        std::printf("FAIL: a function that inlines whatever it calls, of a caller compiled with "
                    "%s, does not get the library's values: a predicate was compiled as a part "
                    "of the caller, with the caller's floating-point options\n", flat.flags);
        return 1;
      }
      if (flat.not_nan != 0) {
        std::printf("FAIL: a function that inlines whatever it calls, of a caller compiled with "
                    "%s, did not get a NaN for a coordinate that is not finite\n", flat.flags);
        return 1;
      }
    }
    if (not_finite_calls < 1000) {
      std::printf("FAIL: only %ld calls with a coordinate that is not finite were made\n",
                  not_finite_calls);
      return 1;
    }
    std::printf("PASS: a fast-math caller with link-time optimization gets the recorded values, "
                "also in a function that inlines whatever it calls, and "
                "SHEWCHUK_SIGN_NOT_FINITE for a coordinate that is not finite, also where it "
                "asks for it itself\n");
    return 0;
  }
  if (exact) {
    std::printf("FAIL: negative control was NOT detected: a library copy built with contraction "
                "returned the recorded values\n");
    return 1;
  }
  std::printf("PASS: negative control detected, as expected\n");
  return 0;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  const bool exact = argc == 2 && std::strcmp(argv[1], "exact") == 0;
  const bool contracted = argc == 2 && std::strcmp(argv[1], "contracted") == 0;
  if (!exact && !contracted) {
    std::printf("usage: test_lto_caller exact|contracted\n");
    return 2;
  }
#if !SHEWCHUK_HAVE_LTO_CALLER
  std::printf("SKIPPED: not built: link-time optimization is not available with this "
              "toolchain\n");
  return EXIT_SKIPPED;
#else
  if (const char* reason = cpu_unavailable_reason()) {
    std::printf("SKIPPED: %s\n", reason);
    return EXIT_SKIPPED;
  }
  if (exact) {
    const IsNotFinite is_not_finite[4] = {shewchuk_lto_caller_exact_orient2d_is_not_finite,
                                          shewchuk_lto_caller_exact_orient3d_is_not_finite,
                                          shewchuk_lto_caller_exact_incircle_is_not_finite,
                                          shewchuk_lto_caller_exact_insphere_is_not_finite};
    const IsNotFiniteFlat is_not_finite_flat[4] = {
        shewchuk_lto_caller_exact_orient2d_is_not_finite_flat,
        shewchuk_lto_caller_exact_orient3d_is_not_finite_flat,
        shewchuk_lto_caller_exact_incircle_is_not_finite_flat,
        shewchuk_lto_caller_exact_insphere_is_not_finite_flat};
    const ValueFlat value_flat[4] = {
        shewchuk_lto_caller_exact_orient2d_flat, shewchuk_lto_caller_exact_orient3d_flat,
        shewchuk_lto_caller_exact_incircle_flat, shewchuk_lto_caller_exact_insphere_flat};
#if SHEWCHUK_HAVE_LTO_CALLER_DEFAULT_FLAGS
    const ValueFlat value_flat_default_flags_table[4] = {
        shewchuk_lto_caller_default_flags_orient2d_flat,
        shewchuk_lto_caller_default_flags_orient3d_flat,
        shewchuk_lto_caller_default_flags_incircle_flat,
        shewchuk_lto_caller_default_flags_insphere_flat};
    const ValueFlat* value_flat_default_flags = value_flat_default_flags_table;
#else
    const ValueFlat* value_flat_default_flags = nullptr;
#endif
    return run(shewchuk_lto_caller_exact, shewchuk_lto_caller_exact_sign, is_not_finite,
               is_not_finite_flat, value_flat, value_flat_default_flags, true);
  }
#if SHEWCHUK_HAVE_LTO_CALLER_CONTRACTED
  const IsNotFinite is_not_finite[4] = {shewchuk_lto_caller_contracted_orient2d_is_not_finite,
                                        shewchuk_lto_caller_contracted_orient3d_is_not_finite,
                                        shewchuk_lto_caller_contracted_incircle_is_not_finite,
                                        shewchuk_lto_caller_contracted_insphere_is_not_finite};
  const IsNotFiniteFlat is_not_finite_flat[4] = {
      shewchuk_lto_caller_contracted_orient2d_is_not_finite_flat,
      shewchuk_lto_caller_contracted_orient3d_is_not_finite_flat,
      shewchuk_lto_caller_contracted_incircle_is_not_finite_flat,
      shewchuk_lto_caller_contracted_insphere_is_not_finite_flat};
  const ValueFlat value_flat[4] = {
      shewchuk_lto_caller_contracted_orient2d_flat, shewchuk_lto_caller_contracted_orient3d_flat,
      shewchuk_lto_caller_contracted_incircle_flat, shewchuk_lto_caller_contracted_insphere_flat};
  return run(shewchuk_lto_caller_contracted, shewchuk_lto_caller_contracted_sign, is_not_finite,
             is_not_finite_flat, value_flat, nullptr, false);
#else
  std::printf("SKIPPED: not built: the contraction negative control is only defined for GCC and "
              "clang on x86-64 and arm64\n");
  return EXIT_SKIPPED;
#endif
#endif
}
