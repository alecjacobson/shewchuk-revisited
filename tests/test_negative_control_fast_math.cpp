// Negative control: reassociation.
//
//   test_negative_control_fast_math [CASES_PER_GENERATOR]
//                              (default: a quarter of the quick tier)
//
// The pristine 1996 file, compiled once more with flags that let the compiler
// reassociate floating-point expressions and with contraction into fused
// multiply-add switched off (tests/CMakeLists.txt, shewchuk_ref_reassociated),
// must be CAUGHT returning wrong signs on the corpus. Reassociation is the
// part of the fast-math family that breaks the predicates without any fused
// multiply-add: the error term of a sum, (a - (x - b)) + (b - (x - a)) with
// x = a + b, is zero in real arithmetic, and a compiler that may reassociate
// is allowed to say so. The other two negative controls of this kind
// (negative_control.fp_contract, negative_control.default_flags) are about
// contraction; this one isolates what is left of fast-math without it, and
// negative_control.fast_math_without_fma checks that the object code of this
// build has no fused multiply-add. With GCC and clang what is left is
// reassociation in the predicates alone. With MSVC it is /fp:fast as a whole
// minus contraction: its exactinit() also computes another epsilon (printed
// below), so that control's error bounds are too small as well.
//
// The strict build of the same file is run on the same cases and must have no
// wrong sign: the two builds differ in their floating-point flags only.
//
// Exit status: 0 the control was caught, 1 it was not (or the strict build is
// wrong), 77 skipped (this build has no such control).
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "check.h"
#include "corpus.h"
#include "generators.h"
#include "implementations.h"
#include "oracle.h"
#include "shewchuk_ref.h"

#ifndef SHEWCHUK_HAVE_REASSOCIATED_REFERENCE
#define SHEWCHUK_HAVE_REASSOCIATED_REFERENCE 0
#endif
#ifndef SHEWCHUK_REASSOCIATED_REFERENCE_UNOPTIMIZED
#define SHEWCHUK_REASSOCIATED_REFERENCE_UNOPTIMIZED 0
#endif

#if SHEWCHUK_HAVE_REASSOCIATED_REFERENCE
extern "C" {
SHEWCHUK_REF_DECLARE(shewchuk_reassociated_)
// The constants exactinit() computes at run time, in each of the two builds.
extern double shewchuk_ref_epsilon, shewchuk_ref_splitter;
extern double shewchuk_reassociated_epsilon, shewchuk_reassociated_splitter;
}
#endif

using namespace shewchuk_test;

namespace {

#if !SHEWCHUK_HAVE_REASSOCIATED_REFERENCE
const int EXIT_SKIPPED = 77;
#else
double* unconst(const double* p) { return const_cast<double*>(p); }

double reassociated(Pred pred, const double* c) {
  switch (pred) {
    case ORIENT2D:
      return shewchuk_reassociated_orient2d(unconst(c), unconst(c + 2), unconst(c + 4));
    case ORIENT3D:
      return shewchuk_reassociated_orient3d(unconst(c), unconst(c + 3), unconst(c + 6),
                                            unconst(c + 9));
    case INCIRCLE:
      return shewchuk_reassociated_incircle(unconst(c), unconst(c + 2), unconst(c + 4),
                                            unconst(c + 6));
    default:
      return shewchuk_reassociated_insphere(unconst(c), unconst(c + 3), unconst(c + 6),
                                            unconst(c + 9), unconst(c + 12));
  }
}

std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}

struct Totals {
  long cases = 0;
  long control_wrong = 0;     // the control: wrong sign or non-finite value
  long reference_wrong = 0;   // the strict build: must stay zero
  long value_differences = 0; // the control's value is not the strict build's
};
#endif

}  // namespace

int main(int argc, char** argv) {
#if !SHEWCHUK_HAVE_REASSOCIATED_REFERENCE
  (void)argc;
  (void)argv;
  std::printf("SKIPPED: the reassociation negative control is not built for this compiler\n");
  return EXIT_SKIPPED;
#else
  // A quarter of the quick tier: the control is wrong on more than one case
  // in ten, so this is far more than it takes to see it.
  long cases_per_generator = find_tier("quick")->cases_per_generator / 4;
  if (argc > 1) {
    cases_per_generator = std::atol(argv[1]);
    if (cases_per_generator < 1) {
      std::printf("usage: test_negative_control_fast_math [CASES_PER_GENERATOR]\n");
      return 2;
    }
  }

  initialize_implementations();
  shewchuk_reassociated_exactinit();
  const Implementation& reference = reference_implementation();

  std::printf("NEGATIVE CONTROL: reference/predicates.c built with %s\n",
              SHEWCHUK_REASSOCIATED_FLAGS);
  // exactinit() is part of the file, so it is compiled with the same flags.
  // Whether it still finds the constants says where wrong signs can come from.
  const bool same_constants =
      bits_of(shewchuk_reassociated_epsilon) == bits_of(shewchuk_ref_epsilon) &&
      bits_of(shewchuk_reassociated_splitter) == bits_of(shewchuk_ref_splitter);
  std::printf("its exactinit(): epsilon %a, splitter %a (%s)\n", shewchuk_reassociated_epsilon,
              shewchuk_reassociated_splitter,
              same_constants ? "the same as the strict build's"
                             : "NOT the strict build's: its error bounds are wrong too");

  Totals totals[NUM_PREDS];
  int reports = 0;
  for_each_case(cases_per_generator, [&](const Generator& generator, const double* c) {
    const Pred pred = generator.pred;
    Totals& t = totals[pred];
    t.cases++;
    const int expected = oracle_sign(pred, c);
    const double strict_value = reference.call(pred, c);
    const double value = reassociated(pred, c);
    if (!std::isfinite(strict_value) || sign_of(strict_value) != expected) t.reference_wrong++;
    if (bits_of(value) != bits_of(strict_value)) t.value_differences++;
    if (!std::isfinite(value) || sign_of(value) != expected) {
      t.control_wrong++;
      if (reports < 3) {
        reports++;
        std::printf("  wrong sign in %s: returned %a, exact sign is %d\n   ", generator.name.c_str(),
                    value, expected);
        for (int i = 0; i < NUM_COORDS[pred]; i++) std::printf(" %a", c[i]);
        std::printf("\n");
      }
    }
  });

  std::printf("%-9s %10s %14s %20s %18s\n", "predicate", "cases", "control wrong",
              "value != strict", "strict build wrong");
  Totals sum;
  for (int p = 0; p < NUM_PREDS; p++) {
    const Totals& t = totals[p];
    std::printf("%-9s %10ld %14ld %20ld %18ld\n", PRED_NAME[p], t.cases, t.control_wrong,
                t.value_differences, t.reference_wrong);
    sum.cases += t.cases;
    sum.control_wrong += t.control_wrong;
    sum.value_differences += t.value_differences;
    sum.reference_wrong += t.reference_wrong;
  }
  std::printf("%-9s %10ld %14ld %20ld %18ld\n", "total", sum.cases, sum.control_wrong,
              sum.value_differences, sum.reference_wrong);

  // The same file with the strict flags is exact on these cases.
  CHECK(sum.reference_wrong == 0);
#if SHEWCHUK_REASSOCIATED_REFERENCE_UNOPTIMIZED
  // MSVC, Debug configuration: /fp:fast changes nothing without optimization,
  // and /O2 cannot be combined with the Debug flags (/RTC1).
  if (failure_count() == 0 && sum.control_wrong == 0) {
    std::printf("SKIPPED: this is an unoptimized build, in which the compiler does not "
                "reassociate: the control is the strict build\n");
    return 77;
  }
#endif
  // The control must be caught. If it is not, the compiler did not use the
  // freedom these flags give it on this file, and the suite has no evidence
  // here that it can see this bug class.
  CHECK(sum.control_wrong > 0);
  if (sum.control_wrong == 0) {
    std::printf("NEGATIVE CONTROL NOT DETECTED: no wrong sign on %ld cases\n", sum.cases);
  }
  return finish("the reassociated build of the 1996 code is caught returning wrong signs");
#endif
}
