// Soundness of the floating-point filters, with headroom.
//
//   test_filter_soundness [quick|deep] [--predicate NAME] [--expect-violation]
//
// --predicate runs the cases of one predicate only (the deep tier is run as
// four processes); --expect-violation is the negative control described at
// the end.
//
// A filter of the library computes an estimate `det` of the determinant and
// an error bound `errbound = constant * permanent`, and decides the call if
// |det| exceeds the bound. Every sign test of the suite is blind to the
// constant: a filter whose bound is too small returns a wrong sign only on
// an input whose estimate has the wrong sign and still exceeds the bound,
// and mutants with smaller constants have passed millions of sign checks.
//
// This test checks the claim itself. The library's test-only build records
// `det` and `errbound` at every evaluation of a filter (src/test_hooks.h):
// stage A of the four predicates, and stages B and C of orient2d. For each
// evaluation the determinant is computed exactly (exact_determinant.h, the
// oracle's big integers) and the filter's claim,
//
//     |det - determinant| <= errbound + r * max(0, |det| - errbound),
//
// is decided without rounding. hooked_filters.h says what r is and why the
// claim is not simply |det - determinant| <= errbound (which this test found
// to be false for estimates far above the bound).
//
// The test prints, per predicate and stage, the largest fraction of its
// error bound that an evaluation NEEDS: the factor by which the bound, and
// with it the constant, could shrink before the claim fails for that
// evaluation. What is left of 1 is the headroom. So the numbers say how far
// this corpus can validate each constant, and no further: a constant smaller
// by less than the headroom passes this test as it passes every sign test,
// and that a constant is large enough for EVERY input is a matter for a
// derivation (docs/exactness.md). The plain quantity is printed next to it:
// the number of evaluations whose error is beyond errbound itself, and the
// largest |det - determinant| / errbound.
//
// Inputs:
//   * the whole corpus of the tier. It lies inside the floating-point domain,
//     where the check applies to every evaluation;
//   * a slice of the corpus rescaled over the whole exponent range of the
//     format (hooked_filters.h), where intermediate results overflow and
//     underflow. There the check applies only to the evaluations whose
//     values the library trusts; filter_is_trusted() in hooked_filters.h
//     states the rule and where it comes from. The evaluations it does not
//     apply to are counted, and many of them must fail the check: the hooks
//     do record the results of overflow and underflow, the rule is what
//     keeps them out, and the check can fail.
//
// With --expect-violation (and --predicate) the test is a NEGATIVE CONTROL.
// It is then built against a second test-only build of the library in which
// the error-bound constant of that predicate's first filter is too small
// (tests/CMakeLists.txt), and passes only if the check fails for that filter
// and for no other.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "corpus.h"
#include "exact_determinant.h"
#include "generators.h"
#include "hooked_filters.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

const int NUM_FILTERS = 3;  // A, B, C (FILTER_STAGES)

// Cases of each generator in the slice that is rescaled, and how many of
// them are used per exponent (one in ROTATION).
const long SLICE_CASES_PER_GENERATOR = 25;
const int QUICK_ROTATION = 16, DEEP_ROTATION = 2;

struct Totals {
  FilterRow rows[NUM_PREDS][NUM_FILTERS];
  long cases[NUM_PREDS] = {};
  // Checked evaluations on input outside the floating-point domain: the
  // filter's guard (for orient2d, its window) is what the check rests on.
  long checked_outside_domain[NUM_PREDS][NUM_FILTERS] = {};
  long outside_domain = 0;
  long wrong_signs = 0, oracle_differences = 0, decomposition_failures = 0, route_failures = 0;
  long oracle_checks = 0;
};

// The exact determinant is computed with the oracle's formulas and its own
// decomposition of the doubles, which is checked on every coordinate. Its
// sign is also compared with the oracle's on one case in this many.
const long ORACLE_CHECK_PERIOD = 8;

// Runs one case through the test-only build and checks every filter it
// evaluated.
void examine(Totals& totals, Pred pred, const double* c, const char* where) {
  totals.cases[pred]++;
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    if (!exactly_decomposed(c[i])) totals.decomposition_failures++;
  }
  const ExactNumber determinant = exact_determinant(pred, c);
  const int exact_sign = determinant.mantissa.sign();
  if (totals.cases[pred] % ORACLE_CHECK_PERIOD == 0) {
    totals.oracle_checks++;
    if (exact_sign != oracle_sign(pred, c)) totals.oracle_differences++;
  }
  const bool in_domain = in_floating_point_domain(pred, c);
  if (!in_domain) totals.outside_domain++;

  const HookedCall call = hooked_call(pred, c);
  if (!std::isfinite(call.value) || sign_of(call.value) != exact_sign) totals.wrong_signs++;

  // The first filter is evaluated on every call; stages B and C of orient2d
  // only where the proof admits orient2dadapt(): under the window of the
  // first test, or inside the floating-point domain.
  if (!call.saw(STAGE_A)) totals.route_failures++;
  if ((call.saw(STAGE_B) || call.saw(STAGE_C)) &&
      (pred != ORIENT2D || !(in_domain || in_orient2d_window(call.bound[STAGE_A])))) {
    totals.route_failures++;
  }

  for (int index = 0; index < NUM_FILTERS; index++) {
    const int stage = FILTER_STAGES[index];
    if (!has_recorded_filter(pred, stage) || !call.saw(stage)) continue;
    FilterRow& row = totals.rows[pred][index];
    for (const double x : {call.estimate[stage], call.bound[stage]}) {
      if (std::isfinite(x) && !exactly_decomposed(x)) totals.decomposition_failures++;
    }
    if (filter_is_trusted(pred, stage, c, call, in_domain)) {
      check_filter(row, pred, stage, call.estimate[stage], call.bound[stage], determinant, where,
                   c);
      if (!in_domain) totals.checked_outside_domain[pred][index]++;
    } else {
      count_not_trusted(row, pred, stage, call.estimate[stage], call.bound[stage], determinant);
    }
  }
}

void print_table(const Totals& totals) {
  print_filter_header();
  for (int p = 0; p < NUM_PREDS; p++) {
    if (totals.cases[p] == 0) continue;
    for (int index = 0; index < NUM_FILTERS; index++) {
      const int stage = FILTER_STAGES[index];
      if (!has_recorded_filter(static_cast<Pred>(p), stage)) continue;
      print_filter_row(static_cast<Pred>(p), STAGE_NAME[stage], totals.rows[p][index]);
    }
  }
}

void print_largest(const Totals& totals) {
  std::printf("The inputs that need the largest fraction of the bound:\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int index = 0; index < NUM_FILTERS; index++) {
      const FilterRow& row = totals.rows[p][index];
      if (row.largest_count == 0) continue;
      std::printf("  %s %s (%.6f):", PRED_NAME[p], STAGE_NAME[FILTER_STAGES[index]],
                  row.largest_needed);
      print_case(static_cast<Pred>(p), row.largest_coords);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  const char* tier_name = "quick";
  int only = -1;  // the one predicate to run, or all
  bool expect_violation = false;
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--predicate") == 0 && i + 1 < argc) {
      i++;
      for (int p = 0; p < NUM_PREDS; p++) {
        if (std::strcmp(argv[i], PRED_NAME[p]) == 0) only = p;
      }
      if (only < 0) {
        std::printf("unknown predicate '%s'\n", argv[i]);
        return 2;
      }
    } else if (std::strcmp(argv[i], "--expect-violation") == 0) {
      expect_violation = true;
    } else {
      tier_name = argv[i];
    }
  }
  const Tier* tier = find_tier(tier_name);
  if (!tier || (expect_violation && only < 0)) {
    std::printf("usage: test_filter_soundness [quick|deep] [--predicate NAME] "
                "[--expect-violation]\n(--expect-violation needs --predicate)\n");
    return 2;
  }
  const bool deep = std::strcmp(tier->name, "deep") == 0;
  auto selected = [only](Pred pred) { return only < 0 || pred == only; };

  // --- The corpus
  std::printf("Filter soundness on the corpus (tier %s): |estimate - determinant| against what "
              "the error bound\nallows, compared exactly, at every evaluation of a filter. "
              "\"needs\": the largest fraction of its\nbound that an evaluation needs; the "
              "headroom is what is left to 1. \"error > bound\", \"largest\": the\nevaluations "
              "whose error is beyond the bound itself (the claim allows that for estimates above "
              "the\nbound), and the largest error / bound.\n",
              tier->name);
  Totals corpus;
  for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* c) {
    if (selected(generator.pred)) examine(corpus, generator.pred, c, generator.name.c_str());
  });
  print_table(corpus);
  print_largest(corpus);

  // --- The rescaled slice
  std::printf("\nThe same on a slice of the corpus rescaled over the whole exponent range. "
              "\"not trusted\": evaluations\nwhose values the library does not use, so that the "
              "check does not apply.\n");
  Totals sweeps;
  const std::vector<SliceCase> slice = corpus_slice(SLICE_CASES_PER_GENERATOR, only);
  for_each_rescaled_case(slice, deep ? DEEP_ROTATION : QUICK_ROTATION,
                         [&](const SliceCase& one, const double* c, bool) {
                           examine(sweeps, one.pred, c, one.generator);
                         });
  std::printf("%ld cases, %ld of them outside the floating-point domain\n",
              sweeps.cases[0] + sweeps.cases[1] + sweeps.cases[2] + sweeps.cases[3],
              sweeps.outside_domain);
  print_table(sweeps);
  std::printf("%-9s %-5s %28s %32s\n", "predicate", "stage", "checked outside the domain",
              "not trusted and failing the check");
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int index = 0; index < NUM_FILTERS; index++) {
      if (!selected(static_cast<Pred>(p))) continue;
      if (!has_recorded_filter(static_cast<Pred>(p), FILTER_STAGES[index])) continue;
      std::printf("%-9s %-5s %28ld %32ld\n", PRED_NAME[p], STAGE_NAME[FILTER_STAGES[index]],
                  sweeps.checked_outside_domain[p][index],
                  sweeps.rows[p][index].not_trusted_violations);
    }
  }

  // --- Verdict
  std::printf("\nwrong signs of the test-only build: %ld; exact value and oracle disagree on %ld "
              "of %ld cases compared\n",
              corpus.wrong_signs + sweeps.wrong_signs,
              corpus.oracle_differences + sweeps.oracle_differences,
              corpus.oracle_checks + sweeps.oracle_checks);
  CHECK(corpus.oracle_differences == 0 && sweeps.oracle_differences == 0);
  CHECK(corpus.oracle_checks > 1000 && sweeps.oracle_checks > 1000);
  CHECK(corpus.decomposition_failures == 0 && sweeps.decomposition_failures == 0);
  CHECK(corpus.route_failures == 0 && sweeps.route_failures == 0);
  // The corpus is inside the floating-point domain: the check applies to
  // every evaluation.
  CHECK(corpus.outside_domain == 0);

  if (expect_violation) {
    // NEGATIVE CONTROL: the check must fail for the filter whose constant is
    // too small, on the corpus, and only for it.
    long others = 0;
    for (int index = 1; index < NUM_FILTERS; index++) {
      others += corpus.rows[only][index].violations + sweeps.rows[only][index].violations;
    }
    std::printf("NEGATIVE CONTROL: %ld evaluations of the first filter of %s on the corpus fail "
                "the check (the worst needs\n%.6f of its bound), and %ld on the rescaled "
                "slice; %ld evaluations of its other filters do\n",
                corpus.rows[only][0].violations, PRED_NAME[only],
                corpus.rows[only][0].largest_needed, sweeps.rows[only][0].violations, others);
    CHECK(corpus.rows[only][0].violations > 0);
    CHECK(others == 0);
    return finish("the filter-soundness check IS failed by an error bound that is too small");
  }

  CHECK(corpus.wrong_signs == 0 && sweeps.wrong_signs == 0);
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(static_cast<Pred>(p))) continue;
    for (int index = 0; index < NUM_FILTERS; index++) {
      if (!has_recorded_filter(static_cast<Pred>(p), FILTER_STAGES[index])) continue;
      const FilterRow& row = corpus.rows[p][index];
      CHECK(row.violations == 0);
      CHECK(row.not_trusted == 0);
      CHECK(sweeps.rows[p][index].violations == 0);
      // Every filter is evaluated often: the first one on every case, stages
      // B and C of orient2d on at least 2% of its cases each.
      if (index == 0) {
        CHECK(row.checked == corpus.cases[p]);
      } else {
        CHECK(row.checked * 50 >= corpus.cases[p]);
      }
    }
    // Outside the floating-point domain the guard of the first filter is
    // what the check rests on: it must have been exercised, and the
    // evaluations it rejects must include many that fail the check.
    CHECK(sweeps.checked_outside_domain[p][0] >= 400);
    CHECK(sweeps.rows[p][0].not_trusted_violations >= 1000);
  }
  // orient2d's stages B and C under the window, outside the domain.
  if (selected(ORIENT2D)) {
    CHECK(sweeps.checked_outside_domain[ORIENT2D][1] >= 1000);
    CHECK(sweeps.checked_outside_domain[ORIENT2D][2] >= 400);
  }
  return finish("every trusted filter evaluation is within what its error bound allows");
}
