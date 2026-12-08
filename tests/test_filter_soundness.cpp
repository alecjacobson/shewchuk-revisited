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
// stages A, B and C of the four predicates, and the second evaluation of
// orient2d's first test (for calls outside its window; "A2" in the tables).
// Stages B and C of orient3d, incircle and insphere stand behind the integer
// stage, so this test, which runs the shipped flow, sees them only on calls
// that are more than 317 bits wide (test_forced_stages.cpp runs them on
// every case). For each evaluation the determinant is computed exactly
// (exact_determinant.h, the oracle's big integers) and the filter's claim,
//
//     |det - determinant| <= errbound + r * max(0, |det| - errbound),
//
// is decided without rounding. hooked_filters.h says what r is and why the
// claim is not simply |det - determinant| <= errbound (which this test found
// to be false for estimates far above the bound).
//
// The record is of use only if it is what the stage decides on. So the test
// also requires, of every evaluation, that "this stage decided the call"
// agrees with the comparison of the recorded estimate with the recorded
// bound (decides_as_recorded() in hooked_filters.h): a bound that is halved
// behind the hook, or a comparison with a fraction of the recorded bound,
// fails here.
//
// The test prints, per predicate and stage, the largest fraction of its
// error bound that an evaluation NEEDS: the factor by which the bound, and
// with it the constant, could shrink before the claim fails for that
// evaluation. What is left of 1 is the headroom. So the numbers say how far
// these inputs can validate each constant, and no further: a constant
// smaller by less than the headroom passes this test as it passes every
// sign test, and that a constant is large enough for EVERY input is a matter
// for a derivation (docs/exactness.md). Two plain quantities are printed
// next to it: the number of evaluations whose error is beyond errbound
// itself, with the largest |det - determinant| / errbound; and that largest
// quotient among the evaluations on which the filter did not certify, which
// are the ones whose sign the constant decides.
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
//     keeps them out, and the check can fail;
//   * the constructed inputs of filter_extremes.h: per filter, inputs on
//     which the rounding errors of the estimate are about as large as they
//     can be and add up (search_filter_extremes.cpp found them). The corpus
//     needs at most 0.32 to 0.97 of a bound of the first filters and of
//     orient2d; these need 0.81 to 0.9999999 of each. (The rows for stages B
//     and C of orient3d, incircle and insphere are what a search reached
//     from the corpus's own cases: 0.57 to 0.75 of the bounds of stage B and
//     0.15 to 0.20 of those of stage C.) Every row must still need at least
//     the share recorded with it,
//     and at most all of the bound. The rows for the first test of orient2d
//     are run a second time scaled by 2^-300, where the call is outside the
//     window of the first test and the second evaluation decides;
//   * the ties of filter_extremes.h: inputs on which the estimate of a
//     filter EQUALS its error bound, bit for bit. The filters of orient2d
//     and stages B and C of the other predicates compare with >= and must
//     decide them; the first filters of the other predicates compare with >
//     and must not. Every comparison that has a record must have its own
//     tie.
//
// With --expect-violation the test is a NEGATIVE CONTROL. It is then built
// against a second test-only build of the library in which the error-bound
// constant of every filter has a leading factor that is a little too small
// (tests/CMakeLists.txt gives the twelve factors), runs the constructed
// inputs only, and passes only if the check fails for every one of the
// filters:
// if the counter of violations that the verdict of the test proper rests on
// (FilterRow::violations, filled by check_filter()) is not zero for any of
// them.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "corpus.h"
#include "exact_determinant.h"
#include "filter_extremes.h"
#include "generators.h"
#include "hooked_filters.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

const int NUM_FILTERS = NUM_FILTER_SLOTS;  // A, B, C, A2 (FILTER_STAGES)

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
  // Evaluations on which "the stage decided" is not the comparison of what
  // its hook recorded, and second evaluations of orient2d's first test that
  // recorded other values than the first.
  long decision_failures = 0, recheck_differences = 0;
  // Evaluations inside the floating-point domain whose recorded values do
  // not certify: there the stage must not have decided.
  long undecided_in_domain[NUM_PREDS][NUM_FILTERS] = {};
};

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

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
  // first test, or inside the floating-point domain; stages B and C of the
  // other three only inside the floating-point domain, on calls that the
  // integer stage has refused: more than 317 bits wide.
  if (!call.saw(STAGE_A)) totals.route_failures++;
  if (call.saw(STAGE_B) || call.saw(STAGE_C)) {
    const bool admitted =
        pred == ORIENT2D
            ? in_domain || in_orient2d_window(call.bound[STAGE_A])
            : in_domain && width_of(c, NUM_COORDS[pred]) > INTEGER_STAGE_MAX_WIDTH;
    if (!admitted) totals.route_failures++;
  }
  // The first test of orient2d is evaluated a second time exactly for the
  // calls inside the floating-point domain whose error bound is outside the
  // window, unless both products have a zero factor (those leave by a branch
  // of their own). It recomputes what the first evaluation computed: the
  // same estimate and the same bound, bit for bit.
  const bool recheck_expected =
      pred == ORIENT2D && in_domain && call.saw(STAGE_A) &&
      !in_orient2d_window(call.bound[STAGE_A]) &&
      !(call.bound[STAGE_A] == 0.0 && orient2d_products_have_zero_factors(c));
  if (call.saw(FILTER_A_RECHECK) != recheck_expected) totals.route_failures++;
  if (call.saw(FILTER_A_RECHECK) &&
      !(same_bits(call.estimate[FILTER_A_RECHECK], call.estimate[STAGE_A]) &&
        same_bits(call.bound[FILTER_A_RECHECK], call.bound[STAGE_A]))) {
    totals.recheck_differences++;
  }

  for (int index = 0; index < NUM_FILTERS; index++) {
    const int stage = FILTER_STAGES[index];
    if (!has_recorded_filter(pred, stage) || !call.saw(stage)) continue;
    FilterRow& row = totals.rows[pred][index];
    for (const double x : {call.estimate[stage], call.bound[stage]}) {
      if (std::isfinite(x) && !exactly_decomposed(x)) totals.decomposition_failures++;
    }
    // The stage decides on what its hook records.
    if (!decides_as_recorded(pred, call, stage, in_domain)) {
      if (totals.decision_failures++ < 3) {
        std::printf("DECISION %s stage %s (%s): the call was decided by stage %s, the recorded "
                    "estimate %a and error bound %a %s; input:",
                    PRED_NAME[pred], filter_slot_name(stage), where,
                    call.stage >= 0 ? STAGE_NAME[call.stage] : "none", call.estimate[stage],
                    call.bound[stage],
                    recorded_values_certify(pred, stage, call.estimate[stage], call.bound[stage])
                        ? "certify"
                        : "do not certify");
        print_case(pred, c);
      }
    }
    if (in_domain &&
        !recorded_values_certify(pred, stage, call.estimate[stage], call.bound[stage])) {
      totals.undecided_in_domain[pred][index]++;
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
      if (stage == FILTER_A_RECHECK && totals.rows[p][index].evaluations == 0) continue;
      print_filter_row(static_cast<Pred>(p), filter_slot_name(stage), totals.rows[p][index]);
    }
  }
}

void print_largest(const Totals& totals) {
  std::printf("The inputs that need the largest fraction of the bound:\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int index = 0; index < NUM_FILTERS; index++) {
      const FilterRow& row = totals.rows[p][index];
      if (row.largest_count == 0) continue;
      std::printf("  %s %s (%.6f):", PRED_NAME[p], filter_slot_name(FILTER_STAGES[index]),
                  row.largest_needed);
      print_case(static_cast<Pred>(p), row.largest_coords);
    }
  }
}

// ---------------------------------------------------------------------------
// The constructed inputs (filter_extremes.h)
// ---------------------------------------------------------------------------
const char* const KIND_NAME[NUM_EXTREME_KINDS] = {"needs", "undecided", "wrong sign"};

// The rows for the first test of orient2d are also run scaled by this power
// of two (exactly: no coordinate loses a bit). The coordinates stay inside
// the floating-point domain and the error bound, about 2^-651, is below the
// window of the first test, so the call takes orient2d_outside_window() and
// its second evaluation of the test decides. Estimate, bound and determinant
// are the unscaled ones times 2^-600, so every share is the same.
const int RECHECK_SHIFT = -300;

int index_of_slot(int slot) {
  for (int index = 0; index < NUM_FILTERS; index++) {
    if (FILTER_STAGES[index] == slot) return index;
  }
  return -1;
}

struct Extremes {
  Totals totals;
  long rows = 0;
  // Rows that do not do what the table says of them.
  long failures = 0;
  // Rows whose verdict here ("the claim fails", or not) is not what
  // check_filter() counted for the same evaluation in `totals`. That
  // counter, FilterRow::violations, is what the verdict on the corpus and
  // on the rescaled slice rests on, so the negative control has to be about
  // it and not about a second computation next to it.
  long count_differences = 0;
  // Per filter: the rows aimed at it, those of them on which its claim
  // fails, and the largest share of each kind.
  long aimed[NUM_PREDS][NUM_FILTERS] = {};
  long violating[NUM_PREDS][NUM_FILTERS] = {};
  double largest[NUM_PREDS][NUM_FILTERS][NUM_EXTREME_KINDS] = {};
  double largest_needed[NUM_PREDS][NUM_FILTERS] = {};
  // Rows on which the build under test returns a wrong sign.
  long wrong_signs_returned = 0;
};

// One row, or (shift != 0) its scaled copy, which is aimed at the second
// evaluation of the first test of orient2d. `enforce`: the row must do what
// the table says (not in the negative control, where the filters of the
// build under test are not the ones the rows were made for).
void examine_extreme(Extremes& extremes, const FilterExtreme& extreme, int shift, bool enforce) {
  const Pred pred = extreme.pred;
  const int slot = shift == 0 ? extreme.stage : FILTER_A_RECHECK;
  const int index = index_of_slot(slot);
  double c[MAX_COORDS] = {};
  for (int i = 0; i < NUM_COORDS[pred]; i++) c[i] = std::ldexp(extreme.coords[i], shift);
  const long counted_before = extremes.totals.rows[pred][index].violations;
  examine(extremes.totals, pred, c, "constructed");
  const bool counted = extremes.totals.rows[pred][index].violations != counted_before;
  extremes.rows++;
  extremes.aimed[pred][index]++;

  const HookedCall call = hooked_call(pred, c);
  const ExactNumber determinant = exact_determinant(pred, c);
  const int exact_sign = determinant.mantissa.sign();
  if (!std::isfinite(call.value) || sign_of(call.value) != exact_sign) {
    extremes.wrong_signs_returned++;
  }
  // Inside the range of the 1996 paper (the scaled copies: inside the
  // floating-point domain), and the filter is evaluated.
  bool in_range = true;
  for (int i = 0; i < NUM_COORDS[pred] && shift == 0; i++) {
    in_range = in_range && (c[i] == 0.0 || (std::ilogb(c[i]) >= -142 && std::ilogb(c[i]) <= 201));
  }
  if (!in_floating_point_domain(pred, c) || !in_range || !call.saw(slot)) {
    std::printf("ROW %s %s (%s%s): the filter is not evaluated, or the input is out of range\n",
                PRED_NAME[pred], filter_slot_name(slot), KIND_NAME[extreme.kind],
                shift != 0 ? ", scaled" : "");
    if (enforce) extremes.failures++;
    return;
  }
  const double estimate = call.estimate[slot], bound = call.bound[slot];
  FilterError error;
  const bool violates = violates_claim(pred, slot, estimate, bound, determinant, &error);
  const bool certifies = recorded_values_certify(pred, slot, estimate, bound);
  const bool wrong_sign = estimate != 0.0 && sign_of(estimate) != exact_sign;
  // |estimate| / bound, rounded like the quotients of exact_determinant.h.
  const double estimate_share = filter_error(0.0, bound, 0.0, exact_of(estimate)).ratio;
  double share = error.needed;
  bool qualifies = true;
  if (extreme.kind == EXTREME_UNDECIDED) {
    share = error.ratio;
    qualifies = !certifies;
  } else if (extreme.kind == EXTREME_WRONG_SIGN) {
    share = estimate_share;
    qualifies = !certifies && wrong_sign;
  }
  if (violates) extremes.violating[pred][index]++;
  if (violates != counted) {
    extremes.count_differences++;
    std::printf("ROW %s %s (%s%s): the claim %s, and check_filter() %s a violation\n",
                PRED_NAME[pred], filter_slot_name(slot), KIND_NAME[extreme.kind],
                shift != 0 ? ", scaled" : "", violates ? "fails" : "holds",
                counted ? "counted" : "did not count");
  }
  if (error.needed > extremes.largest_needed[pred][index]) {
    extremes.largest_needed[pred][index] = error.needed;
  }
  if (qualifies && share > extremes.largest[pred][index][extreme.kind]) {
    extremes.largest[pred][index][extreme.kind] = share;
  }
  const bool as_recorded = qualifies && share >= extreme.share && !violates;
  std::printf("%-9s %-5s %-10s %9.7f %11.9f %11.9f %11.9f %11.6g  %-9s %-5s %s\n",
              PRED_NAME[pred], filter_slot_name(slot), KIND_NAME[extreme.kind], extreme.share,
              share, error.needed, error.ratio, estimate_share, certifies ? "yes" : "no",
              wrong_sign ? "WRONG" : "right",
              violates ? "THE CLAIM FAILS" : as_recorded ? "" : "NOT AS RECORDED");
  if (enforce && !as_recorded) extremes.failures++;
}

// The ties: the estimate equals the bound, and the stage decides exactly if
// its comparison is >=. `shift` as for the rows. Returns whether the tie is
// one and is decided as the source says.
bool examine_tie(Totals& totals, const FilterTie& tie, int shift) {
  const Pred pred = tie.pred;
  const int slot = shift == 0 ? tie.stage : FILTER_A_RECHECK;
  double c[MAX_COORDS] = {};
  for (int i = 0; i < NUM_COORDS[pred]; i++) c[i] = std::ldexp(tie.coords[i], shift);
  examine(totals, pred, c, "tie");
  const HookedCall call = hooked_call(pred, c);
  const bool is_tie = in_floating_point_domain(pred, c) && call.saw(slot) &&
                      call.bound[slot] > 0.0 && std::fabs(call.estimate[slot]) == call.bound[slot];
  const bool decided = stage_decided(pred, call, slot);
  std::printf("%-9s %-5s estimate %a, error bound %a: %s, and the stage %s the call (it "
              "compares with %s)\n",
              PRED_NAME[pred], filter_slot_name(slot), call.estimate[slot], call.bound[slot],
              is_tie ? "equal" : "NOT EQUAL", decided ? "decides" : "does not decide",
              decides_on_equality(pred, slot) ? ">=" : ">");
  return is_tie && decided == decides_on_equality(pred, slot);
}

Extremes examine_extremes(int only, bool enforce) {
  Extremes extremes;
  std::printf("%-9s %-5s %-10s %9s %11s %11s %11s %11s  %-9s %s\n", "predicate", "stage",
              "kind", "recorded", "share", "needs", "error/bound", "|est|/bound", "certifies",
              "sign of the estimate");
  for (const FilterExtreme& extreme : FILTER_EXTREMES) {
    if (only >= 0 && extreme.pred != only) continue;
    examine_extreme(extremes, extreme, 0, enforce);
    if (extreme.pred == ORIENT2D && extreme.stage == STAGE_A) {
      examine_extreme(extremes, extreme, RECHECK_SHIFT, enforce);
    }
  }
  return extremes;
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
#ifdef SHEWCHUK_PREDICATES_LOOSENED_BOUNDS
  const bool loosened_build = true;
#else
  const bool loosened_build = false;
#endif
  if (!tier || expect_violation != loosened_build) {
    std::printf("usage: test_filter_soundness [quick|deep] [--predicate NAME] "
                "[--expect-violation]\n(--expect-violation is for the build of this test "
                "against the library with loosened error bounds,\nand that build is for "
                "nothing else)\n");
    return 2;
  }
  const bool deep = std::strcmp(tier->name, "deep") == 0;
  auto selected = [only](Pred pred) { return only < 0 || pred == only; };

  if (expect_violation) {
    // NEGATIVE CONTROL: the constructed inputs against error bounds that are
    // a little too small. The check must fail for every filter.
#ifdef SHEWCHUK_PREDICATES_LOOSENED_BOUNDS
    std::printf("NEGATIVE CONTROL. The test-only build under test has these leading factors in "
                "its error-bound constants:\n  orient2d A %.13g (for 3), B %.13g (for 2), C %.13g "
                "(for 9); orient3d A %.13g (for 7); incircle A %.13g (for 10);\n  insphere A "
                "%.13g (for 16);\n  orient3d B %.13g (for 3), C %.13g (for 26); incircle B %.13g "
                "(for 4), C %.13g (for 44); insphere B %.13g (for 5), C %.13g (for 71)\n",
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDA),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDB),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDC),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDA),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDA),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDA),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDB),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDC),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDB),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDC),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDB),
                static_cast<double>(SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDC));
#endif
    const Extremes extremes = examine_extremes(only, false);
    // "counted": FilterRow::violations, what check_filter() counted among
    // all the evaluations of the filter on these inputs (the rows aimed at
    // another filter of the predicate included). The verdict of the test
    // proper is that this counter is zero on the corpus, on the rescaled
    // slice and on these rows, so the control is that it is NOT zero here.
    std::printf("%-9s %-5s %6s %25s %14s %12s %8s\n", "predicate", "stage", "rows",
                "rows that fail the check", "largest needs", "evaluations", "counted");
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!selected(static_cast<Pred>(p))) continue;
      for (int index = 0; index < NUM_FILTERS; index++) {
        if (!has_recorded_filter(static_cast<Pred>(p), FILTER_STAGES[index])) continue;
        const FilterRow& row = extremes.totals.rows[p][index];
        std::printf("%-9s %-5s %6ld %25ld %14.9f %12ld %8ld\n", PRED_NAME[p],
                    filter_slot_name(FILTER_STAGES[index]), extremes.aimed[p][index],
                    extremes.violating[p][index], extremes.largest_needed[p][index],
                    row.checked, row.violations);
        CHECK(extremes.violating[p][index] > 0);
        CHECK(row.violations > 0);
        // Nothing here is outside the floating-point domain: the check
        // applied to every evaluation.
        CHECK(row.not_trusted == 0);
      }
    }
    // Row by row, the counter says what the table above says.
    CHECK(extremes.count_differences == 0);
    std::printf("The build under test returns a wrong sign on %ld of the %ld rows.\n",
                extremes.wrong_signs_returned, extremes.rows);
    // The stages still decide on what they record: that check is about the
    // comparison, not about the constant. Nor do the constants change what
    // the test rests on besides: the exact determinant, the decomposition of
    // the doubles, the route of a call.
    CHECK(extremes.totals.decision_failures == 0);
    CHECK(extremes.totals.recheck_differences == 0);
    CHECK(extremes.totals.oracle_differences == 0);
    CHECK(extremes.totals.decomposition_failures == 0);
    CHECK(extremes.totals.route_failures == 0);
    CHECK(extremes.totals.outside_domain == 0);
    return finish("the filter-soundness check IS failed by every error bound that is a little "
                  "too small");
  }

  // --- The corpus
  std::printf("Filter soundness on the corpus (tier %s): |estimate - determinant| against what "
              "the error bound\nallows, compared exactly, at every evaluation of a filter. "
              "\"needs\": the largest fraction of its\nbound that an evaluation needs; the "
              "headroom is what is left to 1. \"error > bound\", \"largest\": the\nevaluations "
              "whose error is beyond the bound itself (the claim allows that for estimates above "
              "the\nbound), and the largest error / bound. \"not certified\", \"largest\": the "
              "evaluations on which the\nfilter did not certify, whose sign the constant "
              "decides, and the largest error / bound among them.\n",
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
              "check does not apply. \"A2\": the first test of\norient2d, evaluated a second "
              "time for a call outside its window.\n");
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
      if (FILTER_STAGES[index] == FILTER_A_RECHECK) continue;
      std::printf("%-9s %-5s %28ld %32ld\n", PRED_NAME[p], filter_slot_name(FILTER_STAGES[index]),
                  sweeps.checked_outside_domain[p][index],
                  sweeps.rows[p][index].not_trusted_violations);
    }
  }

  // --- The constructed inputs
  std::printf("\nThe constructed inputs (tests/filter_extremes.h). \"share\": what the row "
              "records, by kind. \"needs\": as\nabove; \"undecided\": error / bound, and the "
              "filter does not certify; \"wrong sign\": |estimate| / bound of\nan estimate "
              "that has the sign the determinant does not have (or is not zero where the "
              "determinant is),\nand the filter does not certify. \"|est|/bound\": |estimate| "
              "/ bound. A row for the first test of orient2d is\nfollowed by its copy scaled by "
              "2^%d (stage A2).\n",
              RECHECK_SHIFT);
  const Extremes extremes = examine_extremes(only, true);
  std::printf("The largest share per filter (0: no row of the kind):\n%-9s %-5s %6s %11s %11s "
              "%11s\n",
              "predicate", "stage", "rows", KIND_NAME[0], KIND_NAME[1], KIND_NAME[2]);
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(static_cast<Pred>(p))) continue;
    for (int index = 0; index < NUM_FILTERS; index++) {
      if (!has_recorded_filter(static_cast<Pred>(p), FILTER_STAGES[index])) continue;
      std::printf("%-9s %-5s %6ld %11.9f %11.9f %11.9f\n", PRED_NAME[p],
                  filter_slot_name(FILTER_STAGES[index]), extremes.aimed[p][index],
                  extremes.largest[p][index][0], extremes.largest[p][index][1],
                  extremes.largest[p][index][2]);
    }
  }

  // --- The ties
  std::printf("\nInputs on which the estimate equals the error bound (tests/filter_extremes.h):\n");
  Totals ties;
  long tie_failures = 0;
  long tied[NUM_PREDS][NUM_FILTERS] = {};  // ties that are ties, per comparison
  auto run_tie = [&](const FilterTie& tie, int shift) {
    const int index = index_of_slot(shift == 0 ? tie.stage : FILTER_A_RECHECK);
    if (index >= 0 && examine_tie(ties, tie, shift)) {
      tied[tie.pred][index]++;
    } else {
      tie_failures++;
    }
  };
  for (const FilterTie& tie : FILTER_TIES) {
    if (only >= 0 && tie.pred != only) continue;
    run_tie(tie, 0);
    if (tie.pred == ORIENT2D && tie.stage == STAGE_A) run_tie(tie, RECHECK_SHIFT);
  }
  CHECK(tie_failures == 0);
  // Every comparison that has a record has a tie of its own: the three
  // filters of orient2d and the second evaluation of its first test, and
  // the first filter and stages B and C of orient3d, of incircle and of
  // insphere. (The three first filters call one function,
  // guard::filter_certifies, each from its own line.)
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(static_cast<Pred>(p))) continue;
    for (int index = 0; index < NUM_FILTERS; index++) {
      if (!has_recorded_filter(static_cast<Pred>(p), FILTER_STAGES[index])) continue;
      CHECK(tied[p][index] > 0);
    }
  }

  // --- Verdict
  const Totals* const all[] = {&corpus, &sweeps, &extremes.totals, &ties};
  long wrong_signs = 0, oracle_differences = 0, oracle_checks = 0, decision_failures = 0;
  for (const Totals* totals : all) {
    wrong_signs += totals->wrong_signs;
    oracle_differences += totals->oracle_differences;
    oracle_checks += totals->oracle_checks;
    decision_failures += totals->decision_failures;
    CHECK(totals->oracle_differences == 0);
    CHECK(totals->decomposition_failures == 0);
    CHECK(totals->route_failures == 0);
    // Every stage decides on the values its hook records.
    CHECK(totals->decision_failures == 0);
    CHECK(totals->recheck_differences == 0);
    CHECK(totals->wrong_signs == 0);
  }
  std::printf("\nwrong signs of the test-only build: %ld; exact value and oracle disagree on %ld "
              "of %ld cases compared;\nevaluations on which a stage did not decide as the "
              "values it recorded say: %ld\n",
              wrong_signs, oracle_differences, oracle_checks, decision_failures);
  CHECK(corpus.oracle_checks > 1000 && sweeps.oracle_checks > 1000);
  // The corpus is inside the floating-point domain: the check applies to
  // every evaluation. So are the constructed inputs.
  CHECK(corpus.outside_domain == 0 && extremes.totals.outside_domain == 0);

  // The constructed inputs: every row does what the table says of it, and
  // every filter has rows.
  CHECK(extremes.failures == 0);
  CHECK(extremes.count_differences == 0);
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(static_cast<Pred>(p))) continue;
    for (int index = 0; index < NUM_FILTERS; index++) {
      if (!has_recorded_filter(static_cast<Pred>(p), FILTER_STAGES[index])) continue;
      CHECK(extremes.aimed[p][index] > 0);
      CHECK(extremes.violating[p][index] == 0);
      CHECK(extremes.totals.rows[p][index].violations == 0);
    }
  }

  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(static_cast<Pred>(p))) continue;
    for (int index = 0; index < NUM_FILTERS; index++) {
      const int stage = FILTER_STAGES[index];
      if (!has_recorded_filter(static_cast<Pred>(p), stage)) continue;
      const FilterRow& row = corpus.rows[p][index];
      CHECK(row.violations == 0);
      CHECK(row.not_trusted == 0);
      CHECK(sweeps.rows[p][index].violations == 0);
      if (stage == FILTER_A_RECHECK) {
        // The corpus is inside the range of the 1996 paper, where the first
        // test of orient2d is never evaluated twice. The rescaled slice
        // reaches the second evaluation, and with estimates on both sides of
        // the bound.
        CHECK(row.evaluations == 0);
        CHECK(sweeps.rows[p][index].checked >= 1000);
        CHECK(sweeps.rows[p][index].not_trusted == 0);
        CHECK(sweeps.undecided_in_domain[p][index] >= 100);
        continue;
      }
      // Every filter is evaluated often: the first one on every case, stages
      // B and C of orient2d on at least 2% of its cases each. And on many of
      // those it does not certify, so that "decided" is compared with the
      // record in both directions. Stages B and C of the other three
      // predicates see only what the integer stage refuses: at least 0.5% of
      // the cases, and one in a thousand without certifying.
      const bool behind_the_integer_stage = p != ORIENT2D && index != 0;
      if (index == 0) {
        CHECK(row.checked == corpus.cases[p]);
      } else {
        CHECK(row.checked * (behind_the_integer_stage ? 200 : 50) >= corpus.cases[p]);
      }
      CHECK(corpus.undecided_in_domain[p][index] * (behind_the_integer_stage ? 1000 : 50) >=
            corpus.cases[p]);
      // Outside the floating-point domain those two stages never run.
      if (behind_the_integer_stage) {
        CHECK(sweeps.rows[p][index].not_trusted == 0);
        CHECK(sweeps.checked_outside_domain[p][index] == 0);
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
  return finish("every trusted filter evaluation is within what its error bound allows, and "
                "every stage decides on the values it records");
}
