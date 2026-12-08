// What the library's test-only build records about its floating-point
// filters (src/test_hooks.h), the exact check of a filter's error bound, and
// inputs from outside the exponent range of the corpus. Shared by
// test_filter_soundness.cpp, test_orient2d_forced_stages.cpp and
// test_forced_stages.cpp.
//
// A filter computes an estimate `det` of the determinant and an error bound
// `errbound`, and decides the call if |det| exceeds the bound. What makes
// that right is a claim about the distance between `det` and the
// determinant, which no sign test can check: a bound that is too small
// passes every sign test until an input comes along on which the estimate
// has the wrong sign and still exceeds it. Here the claim is checked as it
// stands, on every evaluation, with the determinant computed exactly
// (exact_determinant.h).
//
// THE CLAIM is
//
//     |det - determinant| <= errbound + r * max(0, |det| - errbound),
//
// and not the simpler |det - determinant| <= errbound, which is FALSE: the
// deep corpus has calls of orient2d whose first-test estimate is off by
// 1.12 times its error bound (no cancellation between the two products, so
// that |det| is large). The reason is how the 1996 bounds are derived. The
// paper works the first test of orient2d as its example (section 4.3): with
// A the estimate and x5, x6 the two rounded products,
//     determinant = A +- eps |A| +- (3 eps + 3 eps^2 + eps^3)(|x5| + |x6|).
// The term eps |A|, the rounding of the last subtraction, is not put into
// the bound: "one can conclude with certainty that A has the correct sign if
// (1 - eps) |A| > (3 eps + 3 eps^2 + eps^3)(|x5| + |x6|)", and the constant
// 3 eps + 16 eps^2 is that solved for |A|, with the rounding of the bound's
// own computation. So where a filter does not certify, the error is within
// errbound; where it does, the error may exceed errbound by the fraction r
// of what |det| exceeds it by, and is still below |det|, which is all the
// sign needs. r, the "allowance", is
//   stage A, every predicate   eps = 2^-53: the last rounding. (The paper
//                              does not print the derivations for orient3d,
//                              incircle and insphere; if one of them has the
//                              last rounding inside its bound, the claim
//                              with r = eps follows all the more.)
//   stage B of orient2d        2 eps: the rounding of the estimate, which
//                              adds the components of an expansion from
//                              the smallest to the largest. The paper's
//                              value. For the calls on which the library
//                              trusts stage B it is derived in
//                              docs/proofs/stage-b-estimate.md (which gets
//                              5/3 eps), from correct rounding and from the
//                              paper's Theorems 7, 12 and 18, by which the
//                              expansion that is summed is nonadjacent; not
//                              from the paper's own sentence about it,
//                              which has no proof there. The paper says
//                              (section 4.3) that the bound for stage B "takes
//                              advantage of Theorem 23, which shows that"
//                              the estimate has a relative error below
//                              2 eps. Its Theorem 23 is about COMPRESS;
//                              what applies to the estimate is the remark
//                              behind it in section 2.7, printed without a
//                              proof: such a sum "errs by less than one
//                              ulp", which is 2 eps of a power of two. That
//                              holds for a NONADJACENT expansion, which is
//                              what round-to-nearest-even produces, and not
//                              for every nonoverlapping one: the sum of
//                              7 * 2^-56, 1 - 2^-53 and -1 from the smallest
//                              to the largest is 0, and their value is
//                              -2^-56. (The check was first written with
//                              the 1996 code's constant for the rounding of
//                              an estimate, resulterrbound = 3 eps +
//                              8 eps^2, which is above 2 eps; it holds with
//                              2 eps on everything the suite has.)
//   stage B of orient3d,       2 eps as well: the paper's value, CHECKED AND
//   incircle and insphere      NOT DERIVED. The expansion that these stages
//                              sum is not nonadjacent (the paper says that
//                              it is strongly nonoverlapping, and it is not
//                              always that either), and for such an expansion the
//                              sum from the smallest component can be off by
//                              2.5 eps of itself: 2^-108 - 2^-55,
//                              2^-1 - 2^-53, 1 and -2 add up to -2^-1 that
//                              way, and their value is 2^-53 + 2^-55 -
//                              2^-108 below it. What can be derived is 20/7
//                              eps, which is more than the constants of
//                              these stages have room for
//                              (docs/proofs/stage-b-expansions.md, which
//                              also says what was observed: no evaluation of
//                              the suite is off by more than 1.5 eps of
//                              itself). test_forced_stages.cpp checks the
//                              parts of the derivation one by one.
//   stage C, every predicate   0: its bound has the term resulterrbound * |det|
// The allowance matters only where |det| is far above the bound. On the
// near-degenerate calls, where a filter's constant decides whether the sign
// is right, the claim is the plain one.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "constants.h"
#include "exact_determinant.h"
#include "filter_guard.h"
#include "generators.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

namespace shewchuk_test {

constexpr bool same_number(int hook_value, int suite_value) { return hook_value == suite_value; }
// The index of the second evaluation of the first test of orient2d
// (orient2d_outside_window() in src/predicates.cpp): not a stage, a second
// record of stage A. Its number is that of no stage, so that code which
// takes a slot for a stage (STAGE_NAME[slot], `call.stage == slot`) cannot
// be right by accident for it.
inline constexpr int FILTER_A_RECHECK = SHEWCHUK_FILTER_A_RECHECK;
static_assert(FILTER_A_RECHECK >= NUM_LIBRARY_STAGES &&
                  same_number(SHEWCHUK_NUM_FILTER_STAGES, FILTER_A_RECHECK + 1),
              "the hooks record the filters of stages A, B and C at the numbers of those stages, "
              "and the second evaluation of the first test of orient2d at a number that is not a "
              "stage's");
// The records ("slots") of a call: the filters of stages A, B and C of every
// predicate, and that second evaluation of orient2d's first test, which the
// tables call "A2".
inline constexpr int FILTER_STAGES[] = {STAGE_A, STAGE_B, STAGE_C, FILTER_A_RECHECK};
inline constexpr int NUM_FILTER_SLOTS = 4;
inline const char* filter_slot_name(int slot) {
  return slot == FILTER_A_RECHECK ? "A2" : STAGE_NAME[slot];
}
static_assert(same_number(SHEWCHUK_STAGE_A, STAGE_A) && same_number(SHEWCHUK_STAGE_B, STAGE_B) &&
                  same_number(SHEWCHUK_STAGE_BX, STAGE_BX) &&
                  same_number(SHEWCHUK_STAGE_C, STAGE_C),
              "the stage numbers of src/test_hooks.h are those of stages.h");
inline bool has_recorded_filter(Pred pred, int slot) {
  return slot != FILTER_A_RECHECK || pred == ORIENT2D;
}

// The filters of orient2d decide on |det| >= errbound, and so do stages B
// and C of the other three predicates; the first filters of those three
// decide on |det| > errbound (all as in 1996). With `>=`, a filter certifies
// an estimate that EQUALS its bound, and then an error that equals the bound
// too is one too many (det = errbound, determinant = 0), unless it is zero.
// For those filters that case is a violation. `slot`: STAGE_A, STAGE_B,
// STAGE_C or FILTER_A_RECHECK.
inline bool decides_on_equality(Pred pred, int slot) {
  return pred == ORIENT2D || slot == STAGE_B || slot == STAGE_C;
}

// The comparison by which a filter decides, applied to a recorded estimate
// and bound. A NaN certifies nothing.
inline bool recorded_values_certify(Pred pred, int slot, double estimate, double bound) {
  return decides_on_equality(pred, slot) ? std::fabs(estimate) >= bound
                                         : std::fabs(estimate) > bound;
}

// The allowance r of a filter's claim (see the top).
inline double allowance_of(int filter_stage) {
  if (filter_stage == STAGE_A || filter_stage == FILTER_A_RECHECK) {
    return shewchuk::detail::epsilon;
  }
  return filter_stage == STAGE_B ? 2.0 * shewchuk::detail::epsilon : 0.0;
}

// One call of the test-only build and everything it recorded.
struct HookedCall {
  double value;
  int stage;      // the stage that decided the call (stages.h), or -1
  int path;       // how the call got there (SHEWCHUK_PATH_...), or -1
  int evaluated;  // bit `1 << stage`: the filter of that stage was evaluated
  int certified;  // bit `1 << stage`: that stage would have decided
  double estimate[SHEWCHUK_NUM_FILTER_STAGES];
  double bound[SHEWCHUK_NUM_FILTER_STAGES];
  // The expansions of the stages of 1996 that the call filled: per capacity
  // of an array, the largest number of components written into one.
  int expansion_slots;
  int expansion_capacity[SHEWCHUK_MAX_EXPANSION_SLOTS];
  int expansion_length[SHEWCHUK_MAX_EXPANSION_SLOTS];
  // The number of components of the expansion that stage B of orient3d,
  // incircle or insphere estimated, 0 if the call did not get there. The
  // components are in shewchuk_hooked_stage_b_expansion until the next call.
  int stage_b_length;

  bool saw(int filter_stage) const { return ((evaluated >> filter_stage) & 1) != 0; }
  bool certifies(int filter_stage) const { return ((certified >> filter_stage) & 1) != 0; }
  // The largest number of components written into an array of `capacity`
  // components, or -1 if the call filled no such array.
  int longest(int capacity) const {
    for (int slot = 0; slot < expansion_slots; slot++) {
      if (expansion_capacity[slot] == capacity) return expansion_length[slot];
    }
    return -1;
  }
};

// Calls the predicate `pred` of the test-only build on a flat coordinate
// array. `pass_on` is the force-stage switch of the predicate
// (shewchuk_hooked_orient2d_pass_on for orient2d, shewchuk_hooked_pass_on
// for the other three): the stages (bits `1 << stage`) that pass the call on
// instead of deciding it.
inline HookedCall hooked_call(Pred pred, const double* c, int pass_on = 0) {
  shewchuk_hooked_last_stage = -1;
  shewchuk_hooked_last_path = -1;
  shewchuk_hooked_filters_evaluated = 0;
  shewchuk_hooked_stages_certified = 0;
  shewchuk_hooked_expansion_slots = 0;
  shewchuk_hooked_stage_b_length = 0;
  (pred == ORIENT2D ? shewchuk_hooked_orient2d_pass_on : shewchuk_hooked_pass_on) = pass_on;
  HookedCall call;
  switch (pred) {
    case ORIENT2D: call.value = shewchuk_hooked_orient2d(c, c + 2, c + 4); break;
    case ORIENT3D: call.value = shewchuk_hooked_orient3d(c, c + 3, c + 6, c + 9); break;
    case INCIRCLE: call.value = shewchuk_hooked_incircle(c, c + 2, c + 4, c + 6); break;
    default: call.value = shewchuk_hooked_insphere(c, c + 3, c + 6, c + 9, c + 12); break;
  }
  shewchuk_hooked_orient2d_pass_on = 0;
  shewchuk_hooked_pass_on = 0;
  call.stage = shewchuk_hooked_last_stage;
  call.path = shewchuk_hooked_last_path;
  call.evaluated = shewchuk_hooked_filters_evaluated;
  call.certified = shewchuk_hooked_stages_certified;
  for (int s = 0; s < SHEWCHUK_NUM_FILTER_STAGES; s++) {
    call.estimate[s] = shewchuk_hooked_filter_estimate[s];
    call.bound[s] = shewchuk_hooked_filter_bound[s];
  }
  call.expansion_slots = shewchuk_hooked_expansion_slots;
  for (int slot = 0; slot < SHEWCHUK_MAX_EXPANSION_SLOTS; slot++) {
    call.expansion_capacity[slot] = shewchuk_hooked_expansion_capacity[slot];
    call.expansion_length[slot] = shewchuk_hooked_expansion_length[slot];
  }
  call.stage_b_length = shewchuk_hooked_stage_b_length;
  return call;
}

// The window of the first test of orient2d (docs/proofs/input-domain.md,
// section 4), restated: 2^-600 <= errbound < 2^950.
inline constexpr double ORIENT2D_WINDOW_FLOOR = 0x1p-600, ORIENT2D_WINDOW_CEILING = 0x1p950;
static_assert(shewchuk::detail::guard::orient2d_floor_exponent == -600 &&
                  shewchuk::detail::guard::orient2d_ceiling_exponent == 950,
              "restate the window of src/filter_guard.h above");
inline bool in_orient2d_window(double first_errbound) {
  return first_errbound >= ORIENT2D_WINDOW_FLOOR && first_errbound < ORIENT2D_WINDOW_CEILING;
}

// orient2d: each of the two products of the first test has a factor that is
// zero. A rounded difference of two doubles is zero only if they are equal.
inline bool orient2d_products_have_zero_factors(const double* c) {
  return (c[0] == c[4] || c[3] == c[5]) && (c[1] == c[5] || c[2] == c[4]);
}

// WHERE THE CHECK APPLIES.
//
// The claim of a filter is a statement about arithmetic in which nothing
// overflows or underflows (the 1996 analysis; "F-infinity" in
// docs/proofs/input-domain.md). The hooks record what a filter computed on
// EVERY evaluation, also where an intermediate result overflowed or was
// rounded in the subnormal range. There the recorded numbers are not the
// ones the analysis is about, the bound claims nothing about them, and the
// library does not use them: its guard or its domain test sends the call to
// the integer stage. So the check applies exactly where the proof says that
// the values the filter compares are clean (bit for bit what an unbounded
// exponent range gives), which is where the library lets the filter decide:
//
//   * input inside the floating-point domain (Theorem 3): every filter, on
//     every evaluation, whether it certifies or not. The corpus is inside.
//   * outside it, stage A of orient3d, incircle, insphere: only if the
//     filter certified AND its guard held, that is, if the library returned
//     the estimate from stage A by the direct path. Theorem 1 gives clean
//     values only then: an estimate that does not exceed the error bound
//     may be small enough to be unclean, and a guard that fails says that
//     the bound itself may be.
//   * outside it, the first test of orient2d: if its error bound is inside
//     the window (Theorem 2, part 1: det, detsum and errbound are clean,
//     whether the test certifies or not), or if both products have a zero
//     factor and the bound is zero (det and the determinant are zeros).
//   * outside it, stage B of orient2d: under the window, if its estimate is
//     finite (Theorem 2, part 2; an overflow in Split makes the estimate a
//     NaN, which the library tests for).
//   * outside it, stage C of orient2d: under the window, only if it
//     certified. An estimate of stage C that does not certify can be an
//     unclean value below 2^-854 (proof of Theorem 2, (d)).
//
//   * the second evaluation of the first test of orient2d (A2): it is made
//     only inside the floating-point domain, so the first rule covers it;
//     anywhere else it is not trusted (and a test counts it as a wrong
//     route).
//   * stages B and C of orient3d, incircle and insphere: they run only
//     inside the floating-point domain, so the first rule covers them;
//     anywhere else they are not trusted (and a test counts them as a wrong
//     route).
//
// This is for calls of the shipped flow. With the force-stage switch a call
// is passed on to stages that Theorem 2 does not cover (it is about calls
// the first test did not decide), so there only the first rule is used.
inline bool filter_is_trusted(Pred pred, int filter_stage, const double* c,
                              const HookedCall& call, bool in_domain) {
  if (in_domain) return true;
  if (filter_stage == FILTER_A_RECHECK) return false;
  if (pred != ORIENT2D) {
    return filter_stage == STAGE_A && call.stage == STAGE_A && call.path == SHEWCHUK_PATH_LEAF;
  }
  const bool in_window = in_orient2d_window(call.bound[STAGE_A]);
  if (filter_stage == STAGE_A) {
    return in_window ||
           (call.bound[STAGE_A] == 0.0 && orient2d_products_have_zero_factors(c));
  }
  if (filter_stage == STAGE_B) return in_window && std::isfinite(call.estimate[STAGE_B]);
  return in_window && call.stage == STAGE_C;
}

// THE STAGE DECIDES ON WHAT ITS HOOK RECORDS.
//
// The check of a filter's claim uses the estimate and the bound that the
// hook recorded. It says something about the library only if those are the
// numbers the stage decides on: a bound that is halved behind the hook line,
// or a comparison with half the recorded bound, leaves the record sound and
// the stage unsound. So "this stage decided the call" is compared with the
// comparison of the recorded values (recorded_values_certify()):
//   everywhere                         decided  =>  the recorded values certify
//   inside the floating-point domain   decided <=>  the recorded values certify
// Outside the domain a stage whose values certify may still not decide: its
// guard or its window sends the call to the integer stage. Inside it nothing
// stands between the comparison and the return (for the first filters: the
// guard holds, or the recheck returns the same estimate).
// `slot`: STAGE_A, STAGE_B, STAGE_C or FILTER_A_RECHECK. For calls of the
// shipped flow (no force-stage switch).
inline bool stage_decided(Pred pred, const HookedCall& call, int slot) {
  const bool first = call.stage == STAGE_A || (pred == ORIENT2D && call.stage == STAGE_A0);
  if (slot == STAGE_A) return first;
  if (slot == FILTER_A_RECHECK) return first && call.path == SHEWCHUK_PATH_RECHECKED;
  return call.stage == slot;
}
inline bool decides_as_recorded(Pred pred, const HookedCall& call, int slot, bool in_domain) {
  const bool certify = recorded_values_certify(pred, slot, call.estimate[slot], call.bound[slot]);
  const bool decided = stage_decided(pred, call, slot);
  return in_domain ? decided == certify : (!decided || certify);
}

// What is counted per filter.
struct FilterRow {
  long evaluations = 0;  // times the filter was evaluated
  long checked = 0;      // of those: the check applies
  long violations = 0;   // of the checked: the claim does not hold
  // Evaluations the check does not apply to (the library does not trust
  // them), and how many of those would have failed it: the recorded values
  // there are the results of overflow or underflow.
  long not_trusted = 0, not_trusted_violations = 0;
  // Among the checked evaluations: the largest fraction of its error bound
  // that one needs (FilterError::needed; the headroom is what is left to
  // 1), and where it occurred.
  double largest_needed = 0.0;
  std::string largest_where;
  double largest_coords[MAX_COORDS] = {};
  int largest_count = 0;
  // Among the checked evaluations: how many have an error beyond the plain
  // bound (within the allowance, unless they are violations), and the
  // largest |estimate - determinant| / errbound.
  long beyond_plain_bound = 0;
  double largest_plain_ratio = 0.0;
  // Among the checked evaluations on which the filter did NOT certify, the
  // ones whose sign the constant decides: how many, and the largest
  // |estimate - determinant| / errbound.
  long undecided = 0;
  double largest_undecided_ratio = 0.0;
};

inline void print_case(Pred pred, const double* c) {
  for (int i = 0; i < NUM_COORDS[pred]; i++) std::printf(" %a", c[i]);
  std::printf("\n");
}

// Whether the values of a filter violate its claim: an estimate or a bound
// that is not finite, a negative bound, or an error beyond what the bound
// allows. `error` is filled in if the values can be compared at all.
inline bool violates_claim(Pred pred, int filter_stage, double estimate, double bound,
                           const ExactNumber& determinant, FilterError* error) {
  *error = FilterError{};
  if (!std::isfinite(estimate) || !std::isfinite(bound) || bound < 0.0) return true;
  *error = filter_error(estimate, bound, allowance_of(filter_stage), determinant);
  if (error->against_allowed > 0) return true;
  return error->on_the_edge && decides_on_equality(pred, filter_stage) && !error->zero;
}

// Checks one evaluation that the claim covers and counts it in `row`.
inline void check_filter(FilterRow& row, Pred pred, int filter_stage, double estimate,
                         double bound, const ExactNumber& determinant, const char* where,
                         const double* c) {
  row.evaluations++;
  row.checked++;
  FilterError error;
  if (violates_claim(pred, filter_stage, estimate, bound, determinant, &error)) {
    if (row.violations++ < 3) {
      std::printf("VIOLATION %s stage %s (%s): estimate %a, error bound %a, "
                  "|estimate - determinant| / bound = %.6g, needs %.6g of the bound, input:",
                  PRED_NAME[pred], filter_slot_name(filter_stage), where, estimate, bound,
                  error.ratio, error.needed);
      print_case(pred, c);
    }
  }
  if (error.against_bound > 0) row.beyond_plain_bound++;
  if (error.ratio > row.largest_plain_ratio) row.largest_plain_ratio = error.ratio;
  if (!recorded_values_certify(pred, filter_stage, estimate, bound)) {
    row.undecided++;
    if (error.ratio > row.largest_undecided_ratio) row.largest_undecided_ratio = error.ratio;
  }
  if (error.needed > row.largest_needed || row.largest_count == 0) {
    row.largest_needed = error.needed;
    row.largest_where = where;
    row.largest_count = NUM_COORDS[pred];
    std::memcpy(row.largest_coords, c, sizeof(double) * NUM_COORDS[pred]);
  }
}

// Counts one evaluation that the check does not apply to.
inline void count_not_trusted(FilterRow& row, Pred pred, int filter_stage, double estimate,
                              double bound, const ExactNumber& determinant) {
  row.evaluations++;
  row.not_trusted++;
  FilterError error;
  if (violates_claim(pred, filter_stage, estimate, bound, determinant, &error)) {
    row.not_trusted_violations++;
  }
}

// "needs": the largest fraction of its error bound that an evaluation needs.
// "error > bound": evaluations whose error is beyond the plain bound, and
// the largest error / bound. "not certified": evaluations on which the
// filter did not certify, and the largest error / bound among them.
inline void print_filter_header() {
  std::printf("%-9s %-5s %11s %11s %10s %11s %9s %13s %9s %13s %9s  %s\n", "predicate", "stage",
              "evaluations", "checked", "violations", "not trusted", "needs", "error > bound",
              "largest", "not certified", "largest", "where (needs)");
}
inline void print_filter_row(Pred pred, const char* stage, const FilterRow& row) {
  std::printf("%-9s %-5s %11ld %11ld %10ld %11ld %9.6f %13ld %9.6f %13ld %9.6f  %s\n",
              PRED_NAME[pred], stage, row.evaluations, row.checked, row.violations,
              row.not_trusted, row.largest_needed, row.beyond_plain_bound,
              row.largest_plain_ratio, row.undecided, row.largest_undecided_ratio,
              row.largest_where.c_str());
}

// ---------------------------------------------------------------------------
// Inputs outside the exponent range of the corpus
//
// The corpus stays inside the range of the 1996 paper (every coordinate zero
// or with a binary exponent in [-142, 201]), where the guards never fail. To
// reach the inputs on which a filter's values must not be trusted, a slice
// of the corpus is rescaled by powers of two, as in test_input_domain.cpp:
//   upper sweep   the largest coordinate gets the binary exponent T, for
//                 every T from 202 to 1023;
//   lower sweep   the lowest set bit of any coordinate gets the exponent T,
//                 for every T from -143 down to -1074.
// The scaling is exact: no coordinate overflows or loses a bit.
// ---------------------------------------------------------------------------
struct SliceCase {
  Pred pred;
  const char* generator;
  double coords[MAX_COORDS];
  int highest;  // one more than the binary exponent of the largest magnitude
  int lowest;   // the binary exponent of the lowest set bit of any coordinate
};

// `cases_per_generator` cases of every generator of `pred` (of every
// predicate if `pred` is negative), without those that are all zeros.
inline std::vector<SliceCase> corpus_slice(long cases_per_generator, int pred = -1) {
  std::vector<SliceCase> slice;
  for_each_case(cases_per_generator, [&](const Generator& generator, const double* c) {
    if (pred >= 0 && generator.pred != pred) return;
    const Extent extent = extent_of(c, NUM_COORDS[generator.pred]);
    if (extent.all_zero) return;
    SliceCase one;
    one.pred = generator.pred;
    one.generator = generator.name.c_str();
    std::memcpy(one.coords, c, sizeof(double) * NUM_COORDS[one.pred]);
    one.highest = extent.highest;
    one.lowest = extent.lowest;
    slice.push_back(one);
  });
  return slice;
}

// Calls visit(slice case, rescaled coordinates, upper) for both sweeps. At
// each exponent T one case of the slice in `rotation` is used, a different
// one from T to T.
template <class Visit>
void for_each_rescaled_case(const std::vector<SliceCase>& slice, int rotation, Visit&& visit) {
  auto sweep = [&](int first, int last, bool upper) {
    const int step = first <= last ? 1 : -1;
    for (int target = first; target != last + step; target += step) {
      const std::size_t offset = static_cast<std::size_t>(target < 0 ? -target : target) %
                                 static_cast<std::size_t>(rotation);
      for (std::size_t i = offset; i < slice.size(); i += static_cast<std::size_t>(rotation)) {
        const SliceCase& one = slice[i];
        const int shift = upper ? target - (one.highest - 1) : target - one.lowest;
        double scaled[MAX_COORDS];
        for (int k = 0; k < NUM_COORDS[one.pred]; k++) scaled[k] = std::ldexp(one.coords[k], shift);
        visit(one, static_cast<const double*>(scaled), upper);
      }
    }
  };
  sweep(202, 1023, true);
  sweep(-143, -1074, false);
}

}  // namespace shewchuk_test
