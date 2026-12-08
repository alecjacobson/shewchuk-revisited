// orient3d, incircle, insphere: every stage on every case (force-stage mode),
// the expansion of stage B against the derivation of its claim, and the
// capacities of the arrays.
//
//   test_forced_stages [quick|deep] [--predicate NAME]
//   test_forced_stages --search-fillers PREDICATE EVALUATIONS SEED [RESTARTS]
//                              no checks: the search that printed the inputs
//                              with long expansions (FILLERS, below)
//
// In the shipped flow stages B, Bx and C of these three predicates see only
// the calls that the first filter leaves open AND that are more than 317
// bits wide: everything narrower is decided by the integer stage, which
// stands in front of them. So they are never run on easy input and never on
// narrow input, and until this test nothing compared an estimate of theirs
// with the determinant. Here every stage is run on every case, with the
// force-stage switch of the test-only build (shewchuk_hooked_pass_on,
// src/test_hooks.h): the first filter, the integer stage where it is asked
// first, and stages B, Bx and C all pass the call on, so each sees every
// case and reports whether it would have decided it. The call that all of
// them pass on ends in the integer stage, asked with the request it cannot
// refuse, which is the sole decider of that call.
//
// REQUIRED, for every case inside the floating-point domain (the whole
// corpus, and the part of a rescaled slice of it that is still inside):
//
//   the sign       "would decide" implies that the sign of the stage's
//                  estimate is the oracle's (Bx returns the estimate of
//                  stage B), and the call that all pass on returns exactly
//                  the oracle's sign;
//   the claim      the estimates of stages B and C are within what their
//                  error bounds allow of the determinant, which is computed
//                  exactly (hooked_filters.h):
//                      |det - determinant| <= errbound + r max(0, |det| - errbound)
//                  with r = 2 eps for stage B and 0 for stage C;
//   the record     the first filter and stages B and C report "would decide"
//                  exactly if the estimate and the bound they recorded pass
//                  the comparison of the source (> for the first filter, >=
//                  for B and C);
//   the switch     changes which stage returns and nothing else: every value
//                  a filter records in the shipped flow is the one it
//                  records in the forced call, bit for bit, and the stage
//                  that decides in the shipped flow is the first that
//                  reports "would decide" in the forced one.
//
// THE EXPANSION OF STAGE B. The claim of stage B with r = 2 eps is the
// paper's, and docs/proofs/stage-b-expansions.md does not derive it: what it
// derives is weaker, and leaves the decisions on an estimate that EQUALS its
// bound (insphere: that is one of the four doubles from the bound up)
// without a proof. The derivation has four links, and the test-only build
// keeps the expansion that stage B summed, so each link is checked here on
// every evaluation, without rounding:
//   (E1)  the components are in order of increasing magnitude and of the
//         shape (S) that Lemma S needs: nonoverlapping, and of two adjacent
//         components the smaller is a power of two that is not adjacent to
//         the one below it. (The paper says "strongly nonoverlapping", by
//         its Theorems 13 and 19 and its Corollary 22, of which the first
//         and the last do not hold as printed. For orient3d and incircle the
//         shape (S) is proved: docs/proofs/fast-expansion-sum.md, with the
//         paper's Theorem 19. For insphere it is observed here.)
//   (E2)  they add up to B, the determinant of the ROUNDED coordinate
//         differences (inherited likewise);
//   (E3)  the estimate, their sum from the smallest to the largest in double
//         arithmetic, is within (20/7) eps |estimate| of B (Lemma S, proved);
//   (E4)  |B - determinant| <= ((1 + eps)^d - 1) P, and
//         errboundB-constant * P <= (1 + eps)^(m + 1) errbound, with P the
//         permanent of the rounded differences in exact arithmetic, d the
//         degree and m the number of rounded operations between P and the
//         permanent that the code computes (proved).
// A failure of (E3) or (E4) says that the derivation is wrong; a failure of
// (E1) or (E2), that the expansion routines do not do what the paper says.
// The test also reports what was OBSERVED and is not required: the largest
// |estimate - B| / (eps |estimate|) (the paper's remark that the sum "errs
// by less than one ulp" is 2 here; a strongly nonoverlapping expansion can
// reach 2.5, which the test shows on one written by hand), how many
// expansions are not nonadjacent (for those the lemma of orient2d's stage B
// does not apply), and how many decisions of stage B the derivation does not
// cover (an estimate that equals its bound: the ties, and a few cases of the
// deep corpus).
//
// THE CAPACITIES. The test-only build records how many components each
// array of stage B was filled with. No array may be written past its end, on
// any case. How full the arrays get depends on which side of the domain a
// call is:
//   * INSIDE the floating-point domain, constructed inputs make the
//     expansions as long as two searches found inputs to (FILLERS, below),
//     and the test requires the lengths recorded there. None fills the last
//     array of its predicate, and no input inside the domain is known that
//     does;
//   * OUTSIDE it, where this test forces stage B onto calls that the library
//     never gives it, products overflow, their roundoffs are NaN, and the
//     routines eliminate no component that is not zero: every array of
//     every predicate is written to its last component, on a fifth to a
//     quarter of those calls. The test requires that of each array (FILLED
//     OUTSIDE THE DOMAIN, below). So the arrays
//     are exercised at their capacities in every build, also in those with
//     the sanitizers of the CI, and an array that is one component too
//     small is written past its end by this test.
//
// A NARROW INPUT NEAR THE BOUND OF STAGE B. On the corpus the estimates of
// stage B need at most 0.63 (orient3d), 0.47 (incircle) and 0.39 (insphere)
// of their bounds, so the check of the claim would not see a bound that is a
// third too small. For orient3d the test has a constructed input that needs
// 0.978 of the bound (NEAR_THE_BOUND, below): with it the check of the claim
// itself sees a constant of stage B that is 3% too small. For incircle and
// insphere it has none, and for stage C of the three none is known: see the
// comment there, which also says what this test does not show of the
// constants of stage C.
//
// ENTITLEMENT. Inside the floating-point domain the stages of 1996 that the
// library has are valid at every width (docs/proofs/input-domain.md, Theorem
// 3), also on the calls that the shipped flow decides in front of them.
// Outside it no stage is entitled: the library never runs them there. Forced
// onto the part of the rescaled slice that is outside (the switch does that,
// and only a test can set it), stages B and C decide with a sign that is not
// the oracle's, and the test requires that they often do: that is what the
// domain test in front of them is for, and it shows that the comparisons of
// this test can fail. Almost all of those decisions are of one kind: an
// estimate and an error bound that are both zero after underflow, which
// `>=` certifies, with the "sign" zero for a determinant that is not zero.
// The test counts them apart and requires wrong decisions of the other kind
// as well (an estimate that is not zero, or not finite).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "check.h"
#include "constants.h"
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

const long SLICE_CASES_PER_GENERATOR = 25;
const int QUICK_ROTATION = 4, DEEP_ROTATION = 1;

// The first filter, the integer stage where it is asked first, and the three
// stages behind it all pass the call on.
const int PASS_ALL_ON = (1 << STAGE_A) | (1 << STAGE_I) | (1 << STAGE_B) | (1 << STAGE_BX) |
                        (1 << STAGE_C);

// The stages that are forced, in the order in which the library tries them.
// STAGE_I is the integer stage where it is asked first; what all five pass
// on is decided by the integer stage asked again ("the last").
const int FORCED[] = {STAGE_A, STAGE_I, STAGE_B, STAGE_BX, STAGE_C};
const int NUM_FORCED = 5;
const char* const FORCED_NAME[NUM_FORCED] = {"A", "I", "B", "Bx", "C"};

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// ---------------------------------------------------------------------------
// Exact numbers (exact_determinant.h): a few operations more
// ---------------------------------------------------------------------------
BigInt magnitude_of(const BigInt& x) { return x.sign() < 0 ? -x : x; }

// The sign of a - b.
int compare(const ExactNumber& a, const ExactNumber& b) {
  if (a.mantissa.sign() == 0) return -b.mantissa.sign();
  if (b.mantissa.sign() == 0) return a.mantissa.sign();
  const int unit = a.exponent < b.exponent ? a.exponent : b.exponent;
  return (in_units_of(a, unit) - in_units_of(b, unit)).sign();
}
// |a - b|.
ExactNumber distance(const ExactNumber& a, const ExactNumber& b) {
  if (a.mantissa.sign() == 0) return {magnitude_of(b.mantissa), b.exponent};
  if (b.mantissa.sign() == 0) return {magnitude_of(a.mantissa), a.exponent};
  const int unit = a.exponent < b.exponent ? a.exponent : b.exponent;
  return {magnitude_of(in_units_of(a, unit) - in_units_of(b, unit)), unit};
}
ExactNumber times(const ExactNumber& a, const ExactNumber& b) {
  return {a.mantissa * b.mantissa, a.exponent + b.exponent};
}
ExactNumber times(const ExactNumber& a, std::int64_t factor) {
  return {a.mantissa * BigInt(factor), a.exponent};
}
ExactNumber magnitude_of(const ExactNumber& a) { return {magnitude_of(a.mantissa), a.exponent}; }
// (1 + eps)^k = (2^53 + 1)^k / 2^(53 k), for k up to 13.
const ExactNumber& one_plus_epsilon_to(int k) {
  static const std::vector<ExactNumber> powers = [] {
    std::vector<ExactNumber> table;
    BigInt power(1);
    const BigInt base = BigInt(1).shifted_left(53) + BigInt(1);
    for (int i = 0; i <= 13; i++) {
      table.push_back({power, -53 * i});
      power = power * base;
    }
    return table;
  }();
  return powers[static_cast<std::size_t>(k)];
}
// a / b for numbers that are not negative, rounded: for printing.
double quotient(const ExactNumber& a, const ExactNumber& b) {
  if (a.mantissa.sign() == 0) return 0.0;
  if (b.mantissa.sign() == 0) return INFINITY;
  const int unit = a.exponent < b.exponent ? a.exponent : b.exponent;
  return ratio_of(in_units_of(a, unit), in_units_of(b, unit));
}

// ---------------------------------------------------------------------------
// The rounded differences, their determinant B and their permanent P
// ---------------------------------------------------------------------------

// The coordinate differences that every stage starts from, rounded, as the
// coordinates of a case whose last point is the origin: a case of which the
// differences are exact, so that exact_determinant() of it is B.
void rounded_differences(Pred pred, const double* c, double* rounded) {
  const int dimension = DIMENSION[pred], last = NUM_POINTS[pred] - 1;
  for (int point = 0; point < last; point++) {
    for (int axis = 0; axis < dimension; axis++) {
      rounded[point * dimension + axis] = c[point * dimension + axis] - c[last * dimension + axis];
    }
  }
  for (int axis = 0; axis < dimension; axis++) rounded[last * dimension + axis] = 0.0;
}

// The permanent of the rounded differences: the sum of the magnitudes of the
// terms of the determinant, as the first filter of the predicate forms it
// (src/predicates.cpp, `permanent`), in exact arithmetic.
template <class Z>
Z permanent_of(Pred pred, const Z* p) {
  auto abs = [](const Z& x) { return x.sign() < 0 ? -x : x; };
  // |u v| + |w t|
  auto pair = [&](const Z& u, const Z& v, const Z& w, const Z& t) { return abs(u * v) + abs(w * t); };
  if (pred == ORIENT3D) {
    const Z &ax = p[0], &ay = p[1], &az = p[2], &bx = p[3], &by = p[4], &bz = p[5];
    const Z &cx = p[6], &cy = p[7], &cz = p[8];
    return pair(bx, cy, cx, by) * abs(az) + pair(cx, ay, ax, cy) * abs(bz) +
           pair(ax, by, bx, ay) * abs(cz);
  }
  if (pred == INCIRCLE) {
    const Z &ax = p[0], &ay = p[1], &bx = p[2], &by = p[3], &cx = p[4], &cy = p[5];
    return pair(bx, cy, cx, by) * (ax * ax + ay * ay) + pair(cx, ay, ax, cy) * (bx * bx + by * by) +
           pair(ax, by, bx, ay) * (cx * cx + cy * cy);
  }
  const Z &ax = p[0], &ay = p[1], &az = p[2], &bx = p[3], &by = p[4], &bz = p[5];
  const Z &cx = p[6], &cy = p[7], &cz = p[8], &dx = p[9], &dy = p[10], &dz = p[11];
  const Z ab = pair(ax, by, bx, ay), bc = pair(bx, cy, cx, by), cd = pair(cx, dy, dx, cy);
  const Z da = pair(dx, ay, ax, dy), ac = pair(ax, cy, cx, ay), bd = pair(bx, dy, dx, by);
  const Z alift = ax * ax + ay * ay + az * az, blift = bx * bx + by * by + bz * bz;
  const Z clift = cx * cx + cy * cy + cz * cz, dlift = dx * dx + dy * dy + dz * dz;
  return (cd * abs(bz) + bd * abs(cz) + bc * abs(dz)) * alift +
         (da * abs(cz) + ac * abs(dz) + cd * abs(az)) * blift +
         (ab * abs(dz) + bd * abs(az) + da * abs(bz)) * clift +
         (bc * abs(az) + ac * abs(bz) + ab * abs(cz)) * dlift;
}

// The same scaling as exact_determinant(): the coordinates times 2^-low are
// integers, and the permanent is homogeneous of the degree of the predicate.
ExactNumber exact_permanent(Pred pred, const double* coords) {
  std::int64_t mantissa[MAX_COORDS];
  int exponent[MAX_COORDS];
  int low = INT_MAX;
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    decompose(coords[i], &mantissa[i], &exponent[i]);
    if (mantissa[i] != 0 && exponent[i] < low) low = exponent[i];
  }
  if (low == INT_MAX) return {};
  BigInt p[MAX_COORDS];
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    if (mantissa[i] != 0) {
      p[i] = BigInt(mantissa[i]).shifted_left(static_cast<unsigned>(exponent[i] - low));
    }
  }
  return {permanent_of(pred, p), DEGREE[pred] * low};
}

// ---------------------------------------------------------------------------
// The derivation (docs/proofs/stage-b-expansions.md), restated
// ---------------------------------------------------------------------------

// The constant of stage B, and the number of rounded operations between the
// permanent of the rounded differences and the error bound that the stage
// compares with: the products of two differences, their sum, the factor z,
// the sum of the three terms (orient3d: 5); the products, their sum, the two
// roundings of the lift, the factor of the lift, the sum of the three terms
// (incircle: 7); the products, their sum, the factor z, the sum of three,
// the three roundings of the lift, its factor, the sum of the four terms
// (insphere: 12); and the product with the constant, one more.
const double STAGE_B_CONSTANT[NUM_PREDS] = {shewchuk::detail::ccwerrboundB,
                                            shewchuk::detail::o3derrboundB,
                                            shewchuk::detail::iccerrboundB,
                                            shewchuk::detail::isperrboundB};
const int ROUNDINGS_TO_THE_BOUND[NUM_PREDS] = {3, 6, 8, 13};
// What the derivation does not cover: a decision of stage B on an estimate
// below (1 + k eps) times its bound. For orient3d and incircle, k = 1, no
// double but the bound itself is there; for insphere, k = 4.
const int UNCOVERED_ULPS[NUM_PREDS] = {0, 1, 1, 4};

// The exponent of the highest and of the lowest set bit of a nonzero double.
int top_of(double x) { return std::ilogb(x); }
int low_of(double x) {
  std::int64_t mantissa;
  int exponent;
  decompose(x, &mantissa, &exponent);
  if (mantissa < 0) mantissa = -mantissa;
  while ((mantissa & 1) == 0) {
    mantissa >>= 1;
    exponent++;
  }
  return exponent;
}

// What an expansion is. Three properties are the paper's: nonoverlapping
// (no two components have a bit position in common), nonadjacent (nor two
// neighbouring ones) and, between the two, strongly nonoverlapping (two
// components that are adjacent are both powers of two, and no component is
// adjacent to two others). The fourth is what Lemma S of
// docs/proofs/stage-b-expansions.md needs, and it is weaker than the third:
// of two components that are adjacent the SMALLER is a power of two, and no
// component is adjacent to two others.
struct Shape {
  bool increasing = true;        // nonzero components of strictly increasing magnitude
  bool nonoverlapping = true;
  bool lemma = true;             // what Lemma S needs
  bool strongly = true;          // strongly nonoverlapping
  bool nonadjacent = true;
};
Shape shape_of(const double* e, int length) {
  Shape shape;
  if (length == 1 && e[0] == 0.0) return shape;  // the expansion of zero
  bool previous_pair_adjacent = false;
  for (int i = 0; i < length; i++) {
    if (e[i] == 0.0 || !std::isfinite(e[i])) {
      shape.increasing = shape.nonoverlapping = shape.lemma = shape.strongly = shape.nonadjacent =
          false;
      return shape;
    }
    if (i == 0) continue;
    if (!(std::fabs(e[i - 1]) < std::fabs(e[i]))) shape.increasing = false;
    const int top = top_of(e[i - 1]), low = low_of(e[i]);
    if (top >= low) {
      shape.nonoverlapping = shape.lemma = shape.strongly = shape.nonadjacent = false;
    }
    const bool adjacent = top + 1 >= low;
    if (adjacent) {
      shape.nonadjacent = false;
      const bool smaller_is_a_power_of_two = top_of(e[i - 1]) == low_of(e[i - 1]);
      const bool larger_is_a_power_of_two = top_of(e[i]) == low_of(e[i]);
      if (!smaller_is_a_power_of_two || previous_pair_adjacent) shape.lemma = false;
      if (!smaller_is_a_power_of_two || !larger_is_a_power_of_two || previous_pair_adjacent) {
        shape.strongly = false;
      }
    }
    previous_pair_adjacent = adjacent;
  }
  return shape;
}

// The sum of the components, exactly.
ExactNumber exact_sum(const double* e, int length) {
  int unit = INT_MAX;
  for (int i = 0; i < length; i++) {
    const ExactNumber x = exact_of(e[i]);
    if (x.mantissa.sign() != 0 && x.exponent < unit) unit = x.exponent;
  }
  if (unit == INT_MAX) return {};
  BigInt sum;
  for (int i = 0; i < length; i++) sum = sum + in_units_of(exact_of(e[i]), unit);
  return {sum, unit};
}

// What is counted about the expansions of stage B.
struct ExpansionTotals {
  // (E1), the lengths and the estimate as the sum of the components are
  // checked on every evaluation. (E2) to (E4) and the observations take
  // three exact determinants more: on one evaluation in `exact_period`
  // (insphere, quick tier: one in three; everything else: every one).
  long exact_period = 1;
  long examined = 0, examined_exactly = 0;
  long not_kept = 0;            // the build did not keep an expansion, or not this one
  long not_increasing = 0, not_as_the_lemma_needs = 0;  // (E1)
  long not_the_sum = 0, not_the_estimate = 0;           // (E2)
  long beyond_the_lemma = 0;                            // (E3)
  long beyond_the_differences = 0, beyond_the_permanent = 0;  // (E4)
  // Observed, not required.
  long not_strongly = 0, not_nonadjacent = 0, beyond_one_ulp = 0;
  double largest_ulps = 0.0;    // the largest |estimate - B| / (eps |estimate|)
  double largest_ulps_coords[MAX_COORDS] = {};
  double largest_difference_share = 0.0, largest_permanent_share = 0.0;
  long decisions = 0, uncovered_decisions = 0;
  int longest = 0;
};

// One evaluation of stage B: the expansion that the test-only build kept
// (shewchuk_hooked_stage_b_expansion) against the derivation.
void examine_expansion(ExpansionTotals& totals, Pred pred, const double* c,
                       const HookedCall& forced, const ExactNumber& determinant,
                       const char* where) {
  totals.examined++;
  const int length = forced.stage_b_length;
  if (length < 1 || length > SHEWCHUK_MAX_STAGE_B_COMPONENTS || !forced.saw(STAGE_B)) {
    totals.not_kept++;
    return;
  }
  const double* e = shewchuk_hooked_stage_b_expansion;
  const double estimate = forced.estimate[STAGE_B], bound = forced.bound[STAGE_B];
  if (length > totals.longest) totals.longest = length;

  // (E1)
  const Shape shape = shape_of(e, length);
  bool reported = false;
  auto report = [&](const char* what) {
    if (reported) return;
    reported = true;
    std::printf("EXPANSION of stage B of %s (%s): %s; %d components; input:", PRED_NAME[pred],
                where, what, length);
    print_case(pred, c);
    std::printf("  the components:");
    for (int i = 0; i < length && i < 32; i++) std::printf(" %a", e[i]);
    std::printf("%s\n", length > 32 ? " ..." : "");
  };
  if (!shape.increasing && totals.not_increasing++ < 3) {
    report("the components are not in order of increasing magnitude");
  }
  if (!shape.lemma && totals.not_as_the_lemma_needs++ < 3) {
    report("two components overlap, or are adjacent and the smaller is not a power of two, or "
           "one is adjacent to two others");
  }
  if (!shape.strongly) totals.not_strongly++;
  if (!shape.nonadjacent) totals.not_nonadjacent++;
  // The estimate is the sum of the components in double arithmetic, from
  // the first.
  double q = e[0];
  for (int i = 1; i < length; i++) q += e[i];
  if (!same_bits(q, estimate) && totals.not_the_estimate++ < 3) {
    report("the recorded estimate is not the sum of the components");
  }
  if (totals.examined % totals.exact_period != 0) return;
  totals.examined_exactly++;

  // (E2): the components add up to the determinant of the rounded differences.
  double rounded[MAX_COORDS];
  rounded_differences(pred, c, rounded);
  const ExactNumber b = exact_determinant(pred, rounded);
  if (compare(exact_sum(e, length), b) != 0 && totals.not_the_sum++ < 3) {
    report("the components do not add up to the determinant of the rounded differences");
  }

  // (E3): 7 |estimate - B| <= 20 eps |estimate|.
  const ExactNumber exact_estimate = exact_of(estimate);
  const ExactNumber off = distance(exact_estimate, b);
  const ExactNumber size = magnitude_of(exact_estimate);
  if (compare(times(off, 7), times(size, ExactNumber{BigInt(20), -53})) > 0 &&
      totals.beyond_the_lemma++ < 3) {
    report("(E3) DOES NOT HOLD: the estimate is further from the sum than Lemma S allows");
  }
  // Observed: in units of eps |estimate|.
  const double ulps = quotient(off, times(size, ExactNumber{BigInt(1), -53}));
  if (off.mantissa.sign() != 0 && compare(off, times(size, ExactNumber{BigInt(2), -53})) >= 0) {
    totals.beyond_one_ulp++;
  }
  if (ulps > totals.largest_ulps) {
    totals.largest_ulps = ulps;
    std::memcpy(totals.largest_ulps_coords, c, sizeof(double) * NUM_COORDS[pred]);
  }

  // (E4): |B - determinant| <= ((1 + eps)^d - 1) P, and
  //       constant * P <= (1 + eps)^(m + 1) errbound.
  const int degree = DEGREE[pred];
  const ExactNumber p = exact_permanent(pred, rounded);
  ExactNumber factor = one_plus_epsilon_to(degree);  // (1 + eps)^d, in units of 2^(-53 d)
  factor.mantissa = factor.mantissa - BigInt(1).shifted_left(static_cast<unsigned>(53 * degree));
  const ExactNumber from_differences = distance(b, determinant);
  const ExactNumber allowed = times(factor, p);
  if (compare(from_differences, allowed) > 0 && totals.beyond_the_differences++ < 3) {
    report("(E4) DOES NOT HOLD: B is further from the determinant than the rounding of "
           "the differences allows");
  }
  const double difference_share = quotient(from_differences, allowed);
  if (difference_share > totals.largest_difference_share) {
    totals.largest_difference_share = difference_share;
  }
  if (std::isfinite(bound) && bound >= 0.0) {
    const ExactNumber scaled_permanent = times(exact_of(STAGE_B_CONSTANT[pred]), p);
    const ExactNumber scaled_bound =
        times(one_plus_epsilon_to(ROUNDINGS_TO_THE_BOUND[pred]), exact_of(bound));
    if (compare(scaled_permanent, scaled_bound) > 0 && totals.beyond_the_permanent++ < 3) {
      report("(E4) DOES NOT HOLD: the error bound is smaller than the rounding of the "
             "permanent allows");
    }
    // How much of the factor (1 + eps)^(m + 1) the evaluation uses:
    // (constant * P / errbound - 1) / ((1 + eps)^(m + 1) - 1).
    const ExactNumber exact_bound = exact_of(bound);
    if (compare(scaled_permanent, exact_bound) > 0) {
      ExactNumber room = one_plus_epsilon_to(ROUNDINGS_TO_THE_BOUND[pred]);
      room.mantissa = room.mantissa - BigInt(1).shifted_left(static_cast<unsigned>(
                                          53 * ROUNDINGS_TO_THE_BOUND[pred]));
      const double share =
          quotient(distance(scaled_permanent, exact_bound), times(room, exact_bound));
      if (share > totals.largest_permanent_share) totals.largest_permanent_share = share;
    }
    // A decision that the derivation does not cover:
    // errbound <= |estimate| < (1 + k eps) errbound.
    if (forced.certifies(STAGE_B)) {
      totals.decisions++;
      const ExactNumber limit = times(
          exact_bound,
          ExactNumber{BigInt(1).shifted_left(53) + BigInt(UNCOVERED_ULPS[pred]), -53});
      if (compare(size, limit) < 0) totals.uncovered_decisions++;
    }
  }
}

// ---------------------------------------------------------------------------
// One case, with every stage forced
// ---------------------------------------------------------------------------

// The order in which the stages are tried, for a call of the shipped flow:
// the first filter, the integer stage asked first, B, Bx, C, and the integer
// stage asked again.
int position(const HookedCall& call) {
  switch (call.stage) {
    case STAGE_A: return 0;
    case STAGE_B: return 2;
    case STAGE_BX: return 3;
    case STAGE_C: return 4;
    // The stage says of itself, in the shipped flow, where it was asked: it
    // records that it would have decided only where it is asked first.
    case STAGE_I: return call.certifies(STAGE_I) ? 1 : 5;
    default: return -1;
  }
}

struct StageCount {
  long sees = 0;         // cases the stage was run on
  long decides = 0;      // of those: it would have decided
  long decides_new = 0;  // ... a case that does not reach it in the shipped flow
  long wrong = 0;        // it would have decided, with a sign that is not the oracle's
};

// The capacities of the arrays of stage B, per predicate (src/test_hooks.h),
// and the longest expansion that an array of each capacity was filled with.
const int MAX_ARRAYS = 9;
struct Arrays {
  int count;
  int capacity[MAX_ARRAYS];
};
const Arrays ARRAYS[NUM_PREDS] = {
    {0, {}},
    {3, {8, 16, 24}},
    {5, {8, 16, 32, 64, 96}},
    {9, {8, 16, 24, 48, 96, 192, 288, 576, 1152}},
};
const char* const ARRAY_NAMES[NUM_PREDS][MAX_ARRAYS] = {
    {},
    {"adet, bdet, cdet", "abdet", "fin1"},
    {"axbc ...", "axxbc ...", "adet, bdet, cdet", "abdet", "fin1"},
    {"temp8a, temp8b, temp8c", "temp16", "temp24", "temp48", "xdet, ydet, zdet", "xydet",
     "adet ... ddet", "abdet, cddet", "fin1"},
};

struct Lengths {
  int longest[MAX_ARRAYS] = {};
  long past_the_end = 0, unknown_arrays = 0, missing_arrays = 0;

  void add(Pred pred, const HookedCall& call) {
    for (int slot = 0; slot < call.expansion_slots; slot++) {
      if (call.expansion_length[slot] > call.expansion_capacity[slot]) past_the_end++;
      int index = 0;
      while (index < ARRAYS[pred].count &&
             ARRAYS[pred].capacity[index] != call.expansion_capacity[slot]) {
        index++;
      }
      if (index == ARRAYS[pred].count) {
        unknown_arrays++;
      } else if (call.expansion_length[slot] > longest[index]) {
        longest[index] = call.expansion_length[slot];
      }
    }
    if (call.expansion_slots != ARRAYS[pred].count) missing_arrays++;
  }
};

struct Totals {
  long cases = 0;
  StageCount stages[NUM_FORCED];
  // The claims of stages B and C, on every evaluation; and how many of the
  // evaluations, and of the violations, are of calls that do not reach the
  // stage in the shipped flow.
  FilterRow claims[2];
  long new_calls[2] = {}, new_violations[2] = {};
  long not_seen = 0, switch_differences = 0, last_stage_failures = 0, wrong_signs = 0;
  long oracle_differences = 0, oracle_checks = 0;
  long decision_differences = 0, recorded_certify = 0, recorded_do_not = 0;
  ExpansionTotals expansions;
  Lengths lengths;
};

// The exact determinant is computed with the oracle's formulas and its own
// decomposition of the doubles (exact_determinant.h); its sign is compared
// with the oracle's on one case in this many, as test_filter_soundness.cpp
// does.
const long ORACLE_CHECK_PERIOD = 8;

// One case inside the floating-point domain.
void examine(Totals& totals, Pred pred, const double* c, const char* where) {
  totals.cases++;
  const ExactNumber determinant = exact_determinant(pred, c);
  const int exact = determinant.mantissa.sign();
  if (totals.cases % ORACLE_CHECK_PERIOD == 0) {
    totals.oracle_checks++;
    if (oracle_sign(pred, c) != exact) totals.oracle_differences++;
  }

  const HookedCall shipped = hooked_call(pred, c);
  const HookedCall forced = hooked_call(pred, c, PASS_ALL_ON);
  // (The expansion of stage B of the forced call stays in the test-only
  // build until the next call.)

  // The switch changes which stage returns and nothing else.
  bool same = position(shipped) >= 0 && forced.saw(STAGE_A) && shipped.saw(STAGE_A);
  for (const int stage : {STAGE_A, STAGE_B, STAGE_C}) {
    if (!shipped.saw(stage)) continue;
    same = same && forced.saw(stage) && same_bits(shipped.estimate[stage], forced.estimate[stage]) &&
           same_bits(shipped.bound[stage], forced.bound[stage]);
  }
  // The stage that decides in the shipped flow is the first that would have.
  int first_position = NUM_FORCED;  // none of them: the integer stage, asked again
  for (int i = NUM_FORCED - 1; i >= 0; i--) {
    if (forced.certifies(FORCED[i])) first_position = i;
  }
  same = same && position(shipped) == first_position;
  // ... and it reports itself the same way in the shipped flow.
  same = same &&
         shipped.certified == (first_position < NUM_FORCED ? 1 << FORCED[first_position] : 0);
  // The stages of 1996 run in the shipped flow only on what the integer
  // stage refuses: more than 317 bits.
  const int width = width_of(c, NUM_COORDS[pred]);
  if (shipped.saw(STAGE_B) && width <= INTEGER_STAGE_MAX_WIDTH) same = false;
  if (forced.certifies(STAGE_I) != (width <= INTEGER_STAGE_MAX_WIDTH)) same = false;
  if (!same) {
    if (totals.switch_differences++ < 3) {
      std::printf("SWITCH %s (%s): the shipped flow decides in stage %s, the first stage that "
                  "would decide in the forced call is %s; input:",
                  PRED_NAME[pred], where, shipped.stage >= 0 ? STAGE_NAME[shipped.stage] : "none",
                  first_position < NUM_FORCED ? FORCED_NAME[first_position] : "the last");
      print_case(pred, c);
    }
  }

  // A stage would decide exactly if the values it recorded certify.
  for (const int stage : {STAGE_A, STAGE_B, STAGE_C}) {
    if (!forced.saw(stage)) continue;
    const bool certify =
        recorded_values_certify(pred, stage, forced.estimate[stage], forced.bound[stage]);
    (certify ? totals.recorded_certify : totals.recorded_do_not)++;
    if (forced.certifies(stage) != certify) {
      if (totals.decision_differences++ < 3) {
        std::printf("DECISION %s stage %s forced onto (%s): it %s, the estimate %a and the error "
                    "bound %a it recorded %s; input:",
                    PRED_NAME[pred], STAGE_NAME[stage], where,
                    forced.certifies(stage) ? "would decide" : "would not decide",
                    forced.estimate[stage], forced.bound[stage],
                    certify ? "certify" : "do not certify");
        print_case(pred, c);
      }
    }
  }

  // Every stage saw the case, and the call that all pass on ended in the
  // integer stage with exactly the sign.
  if (!(forced.saw(STAGE_A) && forced.saw(STAGE_B) && forced.saw(STAGE_C))) totals.not_seen++;
  if (forced.stage != STAGE_I || forced.path != SHEWCHUK_PATH_AFTER) totals.last_stage_failures++;
  if (!same_bits(forced.value, static_cast<double>(exact))) totals.wrong_signs++;
  if (!std::isfinite(shipped.value) || sign_of(shipped.value) != exact) totals.wrong_signs++;

  for (int index = 0; index < NUM_FORCED; index++) {
    const int stage = FORCED[index];
    StageCount& count = totals.stages[index];
    // Bx tests the tails of the differences; it sees a case if stage B does,
    // and returns stage B's estimate. The integer stage returns the sign.
    const int filter = stage == STAGE_BX ? STAGE_B : stage;
    if (stage != STAGE_I && !forced.saw(filter)) continue;
    count.sees++;
    if (!forced.certifies(stage)) continue;
    count.decides++;
    if (position(shipped) < index) count.decides_new++;
    // What the integer stage returned where it was asked first is not kept:
    // it is the sign that it returns where it is asked again (the two calls
    // differ in the request, which no tier reads).
    const double value = stage == STAGE_I ? forced.value : forced.estimate[filter];
    if (!std::isfinite(value) || sign_of(value) != exact) {
      if (count.wrong++ < 3) {
        std::printf("WRONG SIGN from stage %s of %s forced onto (%s):", FORCED_NAME[index],
                    PRED_NAME[pred], where);
        print_case(pred, c);
      }
    }
  }

  // The claims of stages B and C.
  const int bounded[2] = {STAGE_B, STAGE_C};
  for (int index = 0; index < 2; index++) {
    const int stage = bounded[index];
    if (!forced.saw(stage)) continue;
    const long violations_before = totals.claims[index].violations;
    check_filter(totals.claims[index], pred, stage, forced.estimate[stage], forced.bound[stage],
                 determinant, where, c);
    if (position(shipped) < (stage == STAGE_B ? 2 : 4)) {
      totals.new_calls[index]++;
      totals.new_violations[index] += totals.claims[index].violations - violations_before;
    }
  }

  examine_expansion(totals.expansions, pred, c, forced, determinant, where);
  totals.lengths.add(pred, forced);
}

void print_totals(Pred pred, const Totals& totals) {
  std::printf("%-5s %10s %13s %28s %11s\n", "stage", "sees", "would decide",
              "(new to it: not reached in", "wrong sign");
  std::printf("%-5s %10s %13s %28s\n", "", "", "", "the shipped flow)");
  for (int index = 0; index < NUM_FORCED; index++) {
    const StageCount& count = totals.stages[index];
    std::printf("%-5s %10ld %13ld %28ld %11ld\n", FORCED_NAME[index], count.sees, count.decides,
                count.decides_new, count.wrong);
  }
  std::printf("Stages whose \"would decide\" is not the comparison of the estimate and the "
              "bound they recorded: %ld\n(the recorded values certify on %ld evaluations of the "
              "first filter and of stages B and C, and do\nnot on %ld)\n",
              totals.decision_differences, totals.recorded_certify, totals.recorded_do_not);
  std::printf("The error of the estimate against what the error bound allows, on every "
              "evaluation:\n");
  print_filter_header();
  print_filter_row(pred, "B", totals.claims[0]);
  print_filter_row(pred, "C", totals.claims[1]);
  std::printf("(%ld of the evaluations of stage B and %ld of those of stage C are of calls that "
              "do not reach the stage in the\nshipped flow; %ld and %ld of the violations)\n",
              totals.new_calls[0], totals.new_calls[1], totals.new_violations[0],
              totals.new_violations[1]);

  const ExpansionTotals& e = totals.expansions;
  std::printf("The expansion of stage B, %ld evaluations (the longest: %d components); (E2) to "
              "(E4) and what is observed: on %ld of them\n"
              "  (E1) not in order of increasing magnitude: %ld; not of the shape that Lemma S "
              "needs: %ld\n"
              "  (E2) not the determinant of the rounded differences: %ld; the estimate is not "
              "their sum in double arithmetic: %ld\n"
              "  (E3) estimate further from B than (20/7) eps |estimate|: %ld\n"
              "  (E4) B further from the determinant than the rounding of the differences "
              "allows: %ld (the largest share of that: %.6f);\n"
              "       error bound smaller than the rounding of the permanent allows: %ld (the "
              "largest share of that: %.6f)\n"
              "  observed: |estimate - B| is at most %.6f eps |estimate| (the paper: less than "
              "2); it is 2 or more on %ld;\n"
              "            %ld expansions are not nonadjacent, and %ld of those are not strongly "
              "nonoverlapping either\n"
              "            (the paper's Theorem 13 says that all are); of %ld decisions of stage "
              "B the derivation does not cover %ld\n",
              e.examined, e.longest, e.examined_exactly, e.not_increasing,
              e.not_as_the_lemma_needs, e.not_the_sum,
              e.not_the_estimate, e.beyond_the_lemma, e.beyond_the_differences,
              e.largest_difference_share, e.beyond_the_permanent, e.largest_permanent_share,
              e.largest_ulps, e.beyond_one_ulp, e.not_nonadjacent, e.not_strongly, e.decisions,
              e.uncovered_decisions);
  std::printf("  the input with the largest |estimate - B| / (eps |estimate|):");
  print_case(pred, e.largest_ulps_coords);
  std::printf("The arrays of stage B: the longest expansion written into each\n");
  for (int index = 0; index < ARRAYS[pred].count; index++) {
    std::printf("  %-24s %5d of %4d\n", ARRAY_NAMES[pred][index], totals.lengths.longest[index],
                ARRAYS[pred].capacity[index]);
  }
}

void check_totals(const Totals& totals) {
  CHECK(totals.oracle_differences == 0);
  CHECK(totals.oracle_checks * ORACLE_CHECK_PERIOD + ORACLE_CHECK_PERIOD > totals.cases);
  CHECK(totals.switch_differences == 0);
  CHECK(totals.decision_differences == 0);
  CHECK(totals.not_seen == 0);
  CHECK(totals.last_stage_failures == 0);
  CHECK(totals.wrong_signs == 0);
  for (int index = 0; index < NUM_FORCED; index++) {
    CHECK(totals.stages[index].wrong == 0);
    CHECK(totals.stages[index].sees == totals.cases);
  }
  for (int index = 0; index < 2; index++) {
    CHECK(totals.claims[index].violations == 0);
    CHECK(totals.new_violations[index] == 0);
    CHECK(totals.claims[index].checked == totals.cases);
  }
  const ExpansionTotals& e = totals.expansions;
  CHECK(e.examined == totals.cases);
  CHECK(e.examined_exactly * e.exact_period + e.exact_period > e.examined);
  CHECK(e.not_kept == 0);
  CHECK(e.not_increasing == 0);
  CHECK(e.not_as_the_lemma_needs == 0);
  CHECK(e.not_the_sum == 0);
  CHECK(e.not_the_estimate == 0);
  CHECK(e.beyond_the_lemma == 0);
  CHECK(e.beyond_the_differences == 0);
  CHECK(e.beyond_the_permanent == 0);
  CHECK(totals.lengths.past_the_end == 0);
  CHECK(totals.lengths.unknown_arrays == 0);
  CHECK(totals.lengths.missing_arrays == 0);
}

// ---------------------------------------------------------------------------
// The capacities: inputs with long expansions
// ---------------------------------------------------------------------------
// An array of stage B is full only if none of the additions that filled it
// and its operands left a zero roundoff: fast_expansion_sum_zeroelim() of m
// and n components writes m + n only if every one of its m + n - 1 additions
// is inexact, and scale_expansion_zeroelim() of m components writes 2 m only
// if every product has a low part and every one of its 2 m - 2 additions is
// inexact. That is a necessary condition and no more: why the sums of sums
// stay below the count is not explained. (A mechanism that this comment
// gave first is not true: that the additions of a scaling which add the
// high part carried so far to the low part of the next product are inexact
// by a single bit at most. With exponents over 400 binades, as the rows
// below have, 24% of those additions leave a roundoff of more than one bit,
// up to all 53; with coordinates uniform in (-1, 1), 3.6%.) The rows below
// are the longest expansions that two searches ended with, inside the
// floating-point domain: a random walk that keeps a case if its expansions
// are not shorter (search_fillers(), below; the command line is above each
// of its rows, and prints it again), and for insphere a longer annealing
// search that the review of this test ran with a program of its own, whose
// row is here as it was reported and is not printed by any command of this
// file. The last point is the origin, so that the differences are the
// coordinates, and the first filter decides every one of them: only the
// forced call gets them to stage B.
//
// What the rows reach: every array of the scalings of the 2 x 2 minors (8 of
// 8), and 23 of the 24 components of orient3d's last array, 66 of the 96 of
// incircle's, 274 of the 1152 of insphere's (265 by the search of this
// file). NO INPUT INSIDE THE FLOATING-POINT DOMAIN IS KNOWN THAT FILLS THE
// LAST ARRAY of a predicate, and for insphere none that comes near; that
// one cannot exist is not proved (docs/proofs/input-domain.md, "The
// capacities of the arrays", has what can be said), and the rows are where
// two searches stopped, not the longest expansions there are. The test
// requires the recorded lengths, so that the arrays are written as far as
// these inputs write them in every build, also in those with the sanitizers
// of the CI. (Outside the domain the forced calls of this test write every
// array to its last component: FILLED OUTSIDE THE DOMAIN, in main().)
struct Filler {
  Pred pred;
  int lengths[MAX_ARRAYS];  // per array of ARRAYS[pred], the number of components
  double coords[MAX_COORDS];
};
const Filler FILLERS[] = {
    // test_forced_stages --search-fillers orient3d 24000000 2 6
    {ORIENT3D,
     {8, 15, 23},
     {0x1.b3b23651d03p-197, -0x1.2669519cb58a9p-42, 0x1.614cb9ff5c5e3p-217, -0x1.d2eee149674ddp-82,
      0x1.ebaaf29432b33p-224, 0x1.b6c3ac15d7d48p-97, 0x1.693cd62229381p-58, -0x1.b1327cc72d61dp-48,
      0x1.b6c1591dc7aabp+2, 0x0p+0, 0x0p+0, 0x0p+0}},
    // test_forced_stages --search-fillers incircle 12000000 1 4
    {INCIRCLE,
     {8, 13, 24, 45, 66},
     {-0x1.555fb1130f7b8p-54, -0x1.d7ee1c0568a75p+159, 0x1.b416285baf068p+54, 0x1.2eb2dd110dd92p+86,
      0x1.edcc5e468cdc4p+184, 0x1.2959b7360cdf2p+0, 0x0p+0, 0x0p+0}},
    // test_forced_stages --search-fillers insphere 3000000 1 3
    {INSPHERE,
     {8, 12, 18, 27, 32, 61, 84, 153, 265},
     {0x1.177ba85ec7fd8p+150, 0x1.1f06946f55f46p-46, 0x1.2dd26b9e99ff2p+200, -0x1.d384593668335p-77,
      -0x1.71977701afc7fp+123, -0x1.01d61a51adc65p+188, 0x1.865095b7714ccp-124, -0x1.343e7c2a6b97dp+193,
      0x1.e84b8b9dd3901p-91, 0x1.12eb1fa732be1p+198, 0x1.8950e297aed84p-52, 0x1.24827eecbae33p-74,
      0x0p+0, 0x0p+0, 0x0p+0}},
    // From the review of this test: the end of an annealing search (10
    // restarts of 400,000 evaluations) with a program of the reviewer's.
    {INSPHERE,
     {8, 14, 19, 27, 32, 62, 89, 158, 274},
     {0x1.49fb25238a1c5p+183, 0x1.79e8944b0a214p-95, 0x1.9cb56b4ebd85ap-130, 0x1.dadee4fcdce07p-44,
      -0x1.edbbbbcc52766p+200, 0x1.83bec196e68a1p+186, 0x1.89b00c5ee41e5p-130, -0x1.3e474b6512a4cp-34,
      -0x1.995c1dee9a9e8p+193, 0x1.d19791a5617e8p+200, 0x1.65e7af8bf089ap+155, -0x1.1085d5f1589f3p-130,
      0x0p+0, 0x0p+0, 0x0p+0}},
};

// The rows of `pred`: each is examined as a case of the corpus is, and must
// have filled every array with the number of components recorded with it.
// Returns the rows that did not.
long examine_fillers(Totals& totals, Pred pred) {
  long failures = 0;
  for (const Filler& filler : FILLERS) {
    if (filler.pred != pred) continue;
    if (!in_floating_point_domain(pred, filler.coords)) failures++;
    examine(totals, pred, filler.coords, "filler");
    const HookedCall forced = hooked_call(pred, filler.coords, PASS_ALL_ON);
    // The first filter decides the row: only a forced call fills the arrays.
    const HookedCall shipped = hooked_call(pred, filler.coords);
    if (shipped.stage != STAGE_A || shipped.expansion_slots != 0) failures++;
    std::printf("  a constructed input:");
    for (int index = 0; index < ARRAYS[pred].count; index++) {
      const int capacity = ARRAYS[pred].capacity[index];
      const int length = forced.longest(capacity);
      std::printf(" %d of %d%s", length, capacity, index + 1 < ARRAYS[pred].count ? "," : "\n");
      if (length != filler.lengths[index]) {
        std::printf("  THE ARRAY OF %d COMPONENTS (%s) WAS FILLED WITH %d, the row records %d\n",
                    capacity, ARRAY_NAMES[pred][index], length, filler.lengths[index]);
        failures++;
      }
    }
  }
  return failures;
}

// ---------------------------------------------------------------------------
// A narrow input near the bound of stage B
// ---------------------------------------------------------------------------
// On the corpus, with stage B forced onto every case, its estimate needs at
// most 0.631 (orient3d), 0.467 (incircle) and 0.389 (insphere) of its bound:
// where the determinant does not cancel the estimate is far above the bound,
// and where it does few roundings are left. So on the corpus alone the check
// of the claim passes a constant of stage B that is a third too small (half,
// for incircle and insphere), and what fails in this test for such a
// constant is (E4), which compares the bound with the constant restated from
// src/constants.h, and the tie: neither is an input that needs the bound.
//
// The row below is one that does, for orient3d: the estimate of stage B
// needs 0.978467 of its bound, by the exact arithmetic of this test. It is
// the end of a hill-climb of 6 million evaluations that the review of this
// test ran with a program of its own (the row is here as it was reported;
// no command of this file prints it). The input is narrow, 130 bits, and
// the first filter decides it, so in the shipped flow it never comes to
// stage B: only the forced call brings it there. With it, the check of the
// claim itself fails for a constant of stage B of orient3d that is 3% too
// small. The same search ended at 0.750 for incircle and 0.796 for
// insphere; those inputs were not reported and this file has no rows for
// the two.
//
// FOR STAGE C NO SUCH ROW IS KNOWN, AND THE TEST SAYS NOTHING ABOUT ITS
// CONSTANTS. Where stage C needs most of its bound (0.642, 0.639 and 0.661
// on the corpus; 0.667, 0.667 and 0.665 at the end of the same hill-climb)
// is an easy call, on which the bound is all but its result term,
// (3 eps + 8 eps^2) |det|, and the error is that of the estimate of stage B,
// two thirds of that term at most in everything seen. The terms with the
// constants 26, 44 and 71 are a
// vanishing part of the bound there, and where they are not (a call that the
// first filter leaves open) the estimate needs 0.21 of the bound or less.
// So no evaluation of this test requires those three constants: with each
// of them halved the only check that fails is the tie, and with the result
// term at 0.7 of its value the test passes.
struct NearTheBound {
  Pred pred;
  double needs;  // the share of the bound of stage B that the estimate needs: at least this
  double coords[MAX_COORDS];
};
const NearTheBound NEAR_THE_BOUND[] = {
    {ORIENT3D,
     0.9784,
     {0x1.b0a505840dc38p-51, -0x1.23d7dd0000027p-1, -0x1.fff7be6fffbfcp+6, 0x1.0340f55056b43p-31,
      -0x1.f8b464ae00000p+6, -0x1.66003fdffddf9p-34, 0x1.034bcaaaad753p-9, 0x1.be7fdffe65775p-23,
      0x1.0006a9326ee0bp+29, 0x1.aa5ffd6c83420p-51, -0x1.0402213f65105p+28, 0x1.0130518040860p+1}},
};

// The rows of `pred`: each is examined as a case of the corpus is, must not
// come to stage B in the shipped flow, and must need the share of the bound
// of stage B that is recorded with it. Returns the rows of which that does
// not hold; *rows is the number of rows.
long examine_near_the_bound(Totals& totals, Pred pred, long* rows) {
  long failures = 0;
  *rows = 0;
  for (const NearTheBound& row : NEAR_THE_BOUND) {
    if (row.pred != pred) continue;
    (*rows)++;
    if (!in_floating_point_domain(pred, row.coords)) failures++;
    examine(totals, pred, row.coords, "near the bound");
    const HookedCall shipped = hooked_call(pred, row.coords);
    const HookedCall forced = hooked_call(pred, row.coords, PASS_ALL_ON);
    FilterRow claim;
    if (forced.saw(STAGE_B)) {
      check_filter(claim, pred, STAGE_B, forced.estimate[STAGE_B], forced.bound[STAGE_B],
                   exact_determinant(pred, row.coords), "near the bound", row.coords);
    }
    const bool as_recorded = claim.checked == 1 && claim.violations == 0 &&
                             claim.largest_needed >= row.needs && !shipped.saw(STAGE_B);
    std::printf("  %s stage B, %d bits wide: the estimate needs %.6f of the error bound (the row "
                "records %.4f); the shipped flow decides the call in stage %s and %s: %s\n",
                PRED_NAME[pred], width_of(row.coords, NUM_COORDS[pred]), claim.largest_needed,
                row.needs, shipped.stage >= 0 ? STAGE_NAME[shipped.stage] : "none",
                shipped.saw(STAGE_B) ? "BRINGS IT TO STAGE B" : "does not bring it to stage B",
                as_recorded ? "as recorded" : "NOT AS RECORDED");
    if (!as_recorded) failures++;
  }
  if (*rows == 0) std::printf("  none for %s\n", PRED_NAME[pred]);
  return failures;
}

// ---------------------------------------------------------------------------
// The ties, and two expansions written by hand
// ---------------------------------------------------------------------------

// The ties of filter_extremes.h for stages B and C of `pred`: the estimate
// equals the bound, bit for bit, and the stage, which compares with >=,
// decides: in the shipped flow, where it is the stage that returns, and in
// the forced call, where it says that it would have. Returns the ties that
// are not ties or are not decided.
long examine_ties(Totals& totals, Pred pred) {
  long failures = 0;
  int seen = 0;
  for (const FilterTie& tie : FILTER_TIES) {
    if (tie.pred != pred || tie.stage == STAGE_A) continue;
    seen |= 1 << tie.stage;
    examine(totals, pred, tie.coords, "tie");
    const HookedCall shipped = hooked_call(pred, tie.coords);
    const HookedCall forced = hooked_call(pred, tie.coords, PASS_ALL_ON);
    const bool is_tie = shipped.saw(tie.stage) && shipped.bound[tie.stage] > 0.0 &&
                        std::fabs(shipped.estimate[tie.stage]) == shipped.bound[tie.stage];
    std::printf("  %s stage %s, estimate %a, error bound %a: %s; the stage %s in the shipped "
                "flow and %s in the forced call\n",
                PRED_NAME[pred], STAGE_NAME[tie.stage], shipped.estimate[tie.stage],
                shipped.bound[tie.stage], is_tie ? "equal" : "NOT EQUAL",
                shipped.stage == tie.stage ? "decides" : "DOES NOT DECIDE",
                forced.certifies(tie.stage) ? "would decide" : "WOULD NOT DECIDE");
    if (!is_tie || shipped.stage != tie.stage || !forced.certifies(tie.stage)) failures++;
  }
  if (seen != ((1 << STAGE_B) | (1 << STAGE_C))) failures++;
  return failures;
}

// Two statements of docs/proofs/stage-b-expansions.md, on the library's own
// routines (the exports of the test-only build). Returns what does not hold.
long examine_written_by_hand() {
  long failures = 0;
  // FAST-EXPANSION-SUM of two nonadjacent expansions that is not strongly
  // nonoverlapping, as the paper defines it: 2^53 + 6 and (-1, -2^53) give
  // (-1, 6). -1 and 6 are adjacent, and 6 is not a power of two. (The sum of
  // -2^53 and -1 is a tie and rounds to -2^53, the roundoff is -1, and the
  // next addition is exact.) The expansion has the shape that Lemma S needs.
  {
    const double e[1] = {0x1.0000000000003p+53}, f[2] = {-1.0, -0x1p+53};
    double h[3] = {};
    const int length = shewchuk_hooked_fast_expansion_sum_zeroelim(1, e, 2, f, h);
    const Shape operand = shape_of(f, 2), result = shape_of(h, length);
    const bool as_expected = length == 2 && h[0] == -1.0 && h[1] == 6.0 && operand.nonadjacent &&
                             result.increasing && result.nonoverlapping && result.lemma &&
                             !result.strongly;
    std::printf("fast_expansion_sum_zeroelim of 2^53 + 6 and (-1, -2^53): %d components, %a "
                "and %a: %s\n",
                length, h[0], h[1],
                as_expected ? "adjacent, and the larger is not a power of two (the paper's "
                              "Theorem 13 says that cannot be)"
                            : "NOT WHAT THE PROOF PAGE SAYS");
    if (!as_expected) failures++;
  }
  // A strongly nonoverlapping expansion whose sum from the smallest
  // component is off by 2.5 eps of itself: the paper's remark ("errs by less
  // than one ulp") is not true of it, and Lemma S, with 20/7, is.
  {
    const double e[4] = {0x1p-108 - 0x1p-55, 0x1p-1 - 0x1p-53, 1.0, -2.0};
    const double sum = shewchuk_hooked_estimate(4, e);
    const Shape shape = shape_of(e, 4);
    const ExactNumber off = distance(exact_of(sum), exact_sum(e, 4));
    const ExactNumber size = magnitude_of(exact_of(sum));
    const double ulps = quotient(off, times(size, ExactNumber{BigInt(1), -53}));
    const bool as_expected =
        sum == -0.5 && shape.strongly && !shape.nonadjacent &&
        compare(off, times(size, ExactNumber{BigInt(2), -53})) > 0 &&
        compare(times(off, 7), times(size, ExactNumber{BigInt(20), -53})) <= 0;
    std::printf("estimate of (2^-108 - 2^-55, 2^-1 - 2^-53, 1, -2): %a, off by %.6f eps of "
                "itself: %s\n",
                sum, ulps,
                as_expected ? "more than the 2 of the paper's remark, within the 20/7 of Lemma S"
                            : "NOT WHAT THE PROOF PAGE SAYS");
    if (!as_expected) failures++;
  }
  return failures;
}

// ---------------------------------------------------------------------------
// The search for long expansions (--search-fillers)
// ---------------------------------------------------------------------------

// What a search maximizes: the length of the expansion of stage B first, and
// the lengths of the arrays in front of it after that.
long fill_score(Pred pred, const HookedCall& call) {
  long score = 0;
  for (int index = 0; index < ARRAYS[pred].count; index++) {
    const int length = call.longest(ARRAYS[pred].capacity[index]);
    if (length < 0) return -1;
    score += index + 1 == ARRAYS[pred].count ? 100000L * length : length;
  }
  return score;
}

// The lowest exponent that a coordinate with a full significand may have
// inside the floating-point domain of the predicate, and the highest.
int lowest_full_exponent(Pred pred) { return -((-FLOATING_POINT_MIN_GRID) / DEGREE[pred]) + 52; }
const int HIGHEST_EXPONENT = FLOATING_POINT_MAX_EXPONENT - 1;

// A random walk that never goes down: one coordinate at a time gets a new
// significand, or a new exponent as well, and the case is kept if the score
// is not smaller. The last point stays the origin, so the differences are
// the coordinates. Deterministic: the same arguments print the same rows.
void search_fillers(Pred pred, long evaluations, std::uint64_t seed, int restarts) {
  Rng r(seed * 1000003ull + static_cast<std::uint64_t>(pred));
  const int moving = NUM_COORDS[pred] - DIMENSION[pred];
  const int low = lowest_full_exponent(pred);
  double best[MAX_COORDS] = {};
  long best_score = -1;
  for (int restart = 0; restart < restarts; restart++) {
    double c[MAX_COORDS] = {};
    int exponent[MAX_COORDS] = {};
    for (int i = 0; i < moving; i++) {
      exponent[i] = r.range(low, HIGHEST_EXPONENT);
      c[i] = r.with_exponent(exponent[i]);
    }
    long score = fill_score(pred, hooked_call(pred, c, PASS_ALL_ON));
    for (long n = 0; n < evaluations / restarts; n++) {
      const int i = static_cast<int>(r.below(static_cast<std::uint64_t>(moving)));
      const double old_value = c[i];
      const int old_exponent = exponent[i];
      const std::uint64_t kind = r.below(10);
      if (kind == 0) {
        exponent[i] = r.range(low, HIGHEST_EXPONENT);
      } else if (kind <= 2) {
        const int step = r.range(-6, 6);
        exponent[i] += step;
        if (exponent[i] < low) exponent[i] = low;
        if (exponent[i] > HIGHEST_EXPONENT) exponent[i] = HIGHEST_EXPONENT;
      }
      c[i] = r.with_exponent(exponent[i]);
      const long moved = fill_score(pred, hooked_call(pred, c, PASS_ALL_ON));
      if (moved >= score) {
        score = moved;
      } else {
        c[i] = old_value;
        exponent[i] = old_exponent;
      }
    }
    if (score > best_score) {
      best_score = score;
      std::memcpy(best, c, sizeof best);
    }
    std::printf("restart %d: the expansion of stage B has %ld components\n", restart,
                score / 100000L);
    std::fflush(stdout);
  }
  const HookedCall call = hooked_call(pred, best, PASS_ALL_ON);
  std::printf("    {%s,\n     {", pred == ORIENT3D ? "ORIENT3D" : pred == INCIRCLE ? "INCIRCLE"
                                                                                    : "INSPHERE");
  for (int index = 0; index < ARRAYS[pred].count; index++) {
    std::printf("%s%d", index ? ", " : "", call.longest(ARRAYS[pred].capacity[index]));
  }
  std::printf("},\n     {");
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    std::printf("%s%a", i == 0 ? "" : i % 4 == 0 ? ",\n      " : ", ", best[i]);
  }
  std::printf("}},\n");
}

}  // namespace

int main(int argc, char** argv) {
  const char* tier_name = "quick";
  int only = -1;
  if (argc >= 5 && std::strcmp(argv[1], "--search-fillers") == 0) {
    // test_forced_stages --search-fillers PREDICATE EVALUATIONS SEED [RESTARTS]
    for (int p = ORIENT3D; p < NUM_PREDS; p++) {
      if (std::strcmp(argv[2], PRED_NAME[p]) == 0) {
        search_fillers(static_cast<Pred>(p), std::atol(argv[3]),
                       static_cast<std::uint64_t>(std::atol(argv[4])),
                       argc > 5 ? std::atoi(argv[5]) : 1);
        return 0;
      }
    }
    return 2;
  }
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--predicate") == 0 && i + 1 < argc) {
      i++;
      for (int p = ORIENT3D; p < NUM_PREDS; p++) {
        if (std::strcmp(argv[i], PRED_NAME[p]) == 0) only = p;
      }
      if (only < 0) {
        std::printf("unknown predicate '%s' (orient3d, incircle or insphere; orient2d has "
                    "test_orient2d_forced_stages)\n",
                    argv[i]);
        return 2;
      }
    } else {
      tier_name = argv[i];
    }
  }
  const Tier* tier = find_tier(tier_name);
  if (!tier) {
    std::printf("usage: test_forced_stages [quick|deep] [--predicate NAME]\n");
    return 2;
  }
  const bool deep = std::strcmp(tier->name, "deep") == 0;

  for (int p = ORIENT3D; p < NUM_PREDS; p++) {
    if (only >= 0 && p != only) continue;
    const Pred pred = static_cast<Pred>(p);

    // --- The corpus (inside the floating-point domain)
    Totals corpus;
    corpus.expansions.exact_period = !deep && pred == INSPHERE ? 3 : 1;
    long corpus_outside_domain = 0;
    for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* c) {
      if (generator.pred != pred) return;
      if (!in_floating_point_domain(pred, c)) {
        corpus_outside_domain++;
        return;
      }
      examine(corpus, pred, c, generator.name.c_str());
    });
    std::printf("%s, every stage on every case of the corpus (tier %s): %ld cases\n",
                PRED_NAME[p], tier->name, corpus.cases);
    print_totals(pred, corpus);

    // --- The rescaled slice: inside the domain as above; outside it the
    // stages are not entitled to decide.
    Totals inside;
    inside.expansions.exact_period = corpus.expansions.exact_period;
    long outside = 0, outside_wrong[NUM_FORCED] = {}, outside_library_wrong = 0;
    // Of the wrong decisions of stages B and C: on an estimate and an error
    // bound that are both zero.
    long outside_wrong_zeros[NUM_FORCED] = {};
    Lengths outside_lengths;
    const std::vector<SliceCase> slice = corpus_slice(SLICE_CASES_PER_GENERATOR, pred);
    for_each_rescaled_case(slice, deep ? DEEP_ROTATION : QUICK_ROTATION,
                           [&](const SliceCase& one, const double* c, bool) {
      if (in_floating_point_domain(pred, c)) {
        examine(inside, pred, c, one.generator);
        return;
      }
      outside++;
      const int exact = oracle_sign(pred, c);
      const HookedCall forced = hooked_call(pred, c, PASS_ALL_ON);
      for (int index = 2; index < NUM_FORCED; index++) {
        const int stage = FORCED[index];
        const int filter = stage == STAGE_BX ? STAGE_B : stage;
        const double value = forced.estimate[filter];
        if (forced.saw(filter) && forced.certifies(stage) &&
            (!std::isfinite(value) || sign_of(value) != exact)) {
          outside_wrong[index]++;
          if (value == 0.0 && forced.bound[filter] == 0.0) outside_wrong_zeros[index]++;
        }
      }
      // An array is large enough for whatever the arithmetic computes: the
      // lengths of this call, as those of a case inside the domain.
      outside_lengths.add(pred, forced);
      // Where no stage is entitled, the library still is exact: in the
      // shipped flow, and in the call that all stages pass on.
      const HookedCall shipped = hooked_call(pred, c);
      if (!std::isfinite(shipped.value) || sign_of(shipped.value) != exact ||
          shipped.saw(STAGE_B) || shipped.saw(STAGE_C) ||
          !same_bits(forced.value, static_cast<double>(exact))) {
        outside_library_wrong++;
      }
    });
    std::printf("\nThe rescaled slice, inside the floating-point domain: %ld cases\n",
                inside.cases);
    print_totals(pred, inside);
    std::printf("\nThe rescaled slice, outside the floating-point domain: %ld cases. No stage "
                "is entitled to decide\nthem, and the library runs none of B, Bx and C there; "
                "forced onto them, a stage would have decided with a\nsign that is not the "
                "oracle's:\n",
                outside);
    for (int index = 2; index < NUM_FORCED; index++) {
      std::printf("  %-3s %ld", FORCED_NAME[index], outside_wrong[index]);
      if (FORCED[index] != STAGE_BX) {
        std::printf(": %ld on an estimate and an error bound that are both zero (0 >= 0), %ld on "
                    "an estimate that is not zero or not finite",
                    outside_wrong_zeros[index], outside_wrong[index] - outside_wrong_zeros[index]);
      }
      std::printf("\n");
    }
    // FILLED OUTSIDE THE DOMAIN. A product that overflows has a roundoff
    // that is a NaN, a NaN is not zero, and so no component of what follows
    // is eliminated: the arrays are written to their last component.
    std::printf("The arrays of stage B on those calls: the longest expansion written into each\n");
    long outside_not_filled = 0;
    for (int index = 0; index < ARRAYS[pred].count; index++) {
      const bool filled = outside_lengths.longest[index] == ARRAYS[pred].capacity[index];
      std::printf("  %-24s %5d of %4d%s\n", ARRAY_NAMES[pred][index], outside_lengths.longest[index],
                  ARRAYS[pred].capacity[index], filled ? "" : "  NOT FILLED");
      if (!filled) outside_not_filled++;
    }
    std::printf("\n");

    // --- The constructed inputs: long expansions, an estimate near its
    // bound, and the ties.
    std::printf("The arrays of stage B on inputs constructed to fill them:\n");
    Totals constructed;
    const long filler_failures = examine_fillers(constructed, pred);
    std::printf("An input constructed to need most of the error bound of stage B:\n");
    long near_rows = 0;
    const long near_failures = examine_near_the_bound(constructed, pred, &near_rows);
    std::printf("Inputs on which an estimate equals its error bound (tests/filter_extremes.h):\n");
    const long tie_failures = examine_ties(constructed, pred);
    std::printf("\n");

    CHECK(corpus_outside_domain == 0);
    check_totals(corpus);
    check_totals(inside);
    check_totals(constructed);
    CHECK(filler_failures == 0);
    CHECK(near_failures == 0);
    CHECK(near_rows > 0 || pred != ORIENT3D);
    CHECK(tie_failures == 0);
    // The point of the test: each stage decided many cases that never reach
    // it in the shipped flow, and stages B and C were seen on both sides of
    // their comparison.
    for (int index = 1; index < NUM_FORCED; index++) {
      CHECK(corpus.stages[index].decides_new * 10 >= corpus.cases);
    }
    CHECK(corpus.recorded_certify * 10 >= corpus.cases);
    CHECK(corpus.recorded_do_not * 10 >= corpus.cases);
    // The statement of docs/proofs/stage-b-expansions.md about the paper's
    // Theorem 13 is about these expansions: some are not strongly
    // nonoverlapping (and every one has the shape that Lemma S needs, which
    // check_totals() requires).
    CHECK(corpus.expansions.not_strongly > 0);
    CHECK(corpus.expansions.not_nonadjacent > corpus.expansions.not_strongly);
    // A decision of stage B that the derivation does not cover is counted:
    // the tie of this predicate is one. (Nothing is required of how many the
    // corpus has: none in the quick tier, and in the deep tier a few of the
    // cases that the corpus places at the thresholds of the stages. The
    // claim is checked on them as on every other evaluation.)
    CHECK(constructed.expansions.uncovered_decisions >= 1);
    CHECK(inside.cases >= 5000);
    // Negative control: outside the domain stages B and C are wrong, often.
    CHECK(outside >= 5000);
    CHECK(outside_wrong[2] * 10 >= outside);
    CHECK(outside_wrong[4] * 10 >= outside);
    // ... and not only with a zero that `>=` certifies against a zero: also
    // with an estimate that has a sign, or is not finite.
    CHECK(outside_wrong[2] - outside_wrong_zeros[2] >= 100);
    CHECK(outside_wrong[4] - outside_wrong_zeros[4] >= 100);
    CHECK(outside_library_wrong == 0);
    // The arrays there: none is written past its end, each is one that the
    // table of this test has, and each is written to its last component.
    CHECK(outside_lengths.past_the_end == 0);
    CHECK(outside_lengths.unknown_arrays == 0);
    CHECK(outside_lengths.missing_arrays == 0);
    CHECK(outside_not_filled == 0);
  }
  CHECK(examine_written_by_hand() == 0);
  return finish("orient3d, incircle, insphere: every stage, run on every case, decides only "
                "with the exact sign, and the expansion of stage B is what the derivation of its "
                "claim says");
}
