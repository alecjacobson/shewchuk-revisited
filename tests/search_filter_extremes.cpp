// Search for inputs that drive a floating-point filter to its error bound.
//
//   search_filter_extremes [--filter NAME] [--objective needs|undecided|wrong_sign]
//                          [--seed N] [--restarts N] [--evaluations N]
//                          [--temperature T] [--refine] [--quiet] [--starts]
//                          [--expect-violation]
//
// A tool, not a test (tests/CMakeLists.txt registers two short runs of it as
// smoke tests, and the second of them against a library whose error bounds
// are too small, which must report violated claims: --expect-violation).
// Its output is the table tests/filter_extremes.h, which
// test_filter_soundness.cpp checks as a fixed family of inputs.
//
// The exit status is 1 if the filter's claim does not hold on an input: on
// ANY input that the search evaluated with the exact determinant, not only
// on the ones it ends with. (Under "undecided" and "wrong_sign" an input on
// which the filter certifies is not evaluated exactly, so it is not checked
// either.)
//
// WHY. On the corpus no evaluation of a filter needs more than 0.32 to 0.97
// of its error bound (docs/testing.md), so the soundness test could not tell
// an error-bound constant from one that is a good deal smaller. The inputs
// that need (almost) all of a bound are not found by sampling: every
// rounding of the filter has to be about half a unit in the last place, and
// all of them have to push the estimate the same way.
//
// WHERE THE ERROR OF AN ESTIMATE COMES FROM. A first filter evaluates the
// determinant in plain double arithmetic: differences of coordinates,
// products, sums. Each operation is rounded, with a relative error of at most
// eps = 2^-53, and reaches that only for a result just above a power of two
// (a significand just above 1) that lies half-way between two doubles. To
// first order the error of the estimate is the sum, over the operations, of
// (rounding error of the operation) * (derivative of the determinant with
// respect to the operation's result). The constant of a filter is that sum
// with every rounding at eps and every term of the same sign, taken
// relative to the permanent:
//
//   orient2d A   3 = 2 (two differences per product) + 1 (the product)
//   orient2d B   2 = the two differences; everything behind them is exact
//   orient2d C   9 = 1 (the product of two difference tails, which stage C
//                    leaves out) + 2 (the four products of its correction)
//                    + 2 (their two sums) + 2 (the difference of the sums)
//                    + 2 (the last addition)
//   orient3d A   7 = 3 (differences) + 1 (product) + 1 (2 x 2 minor)
//                    + 1 (times z) + 1 (the first of the two additions)
//   incircle A  10 = 4 + 1 + 1 + 2 (the lifted coordinate: squares, sum)
//                    + 1 (times the lift) + 1 (the first addition)
//   insphere A  15 = 5 + 1 + 1 + 1 (times z) + 2 (the two additions of a
//                    3 x 3 minor) + 3 (the lift: squares, two additions)
//                    + 1 (times the lift) + 1 (the inner subtraction)
// The rounding of the LAST operation is not in these counts: the claim that
// is checked leaves it to the comparison (the "allowance", hooked_filters.h).
// The count for insphere is 15 where the constant has 16: by this count the
// 16 cannot be reached, and the search agrees (it stays below 15/16).
//
// SKELETONS. Whether all those terms can have one sign depends on the signs
// and sizes of the coordinate differences. A skeleton gives each rounded
// difference a power of two, with a sign, or marks it as negligible (written
// 0): a difference whose only job is to make an addition of its neighbours
// inexact. The skeletons below were chosen by enumerating all assignments of
// {-1, 0, +1} (and a few more values) and evaluating the first-order sum
// above; the comment on each says what share of the bound it allows to first
// order. Three kinds of input are searched for:
//   "needs"       any determinant. The filter may certify with room to spare
//                 (|det| far above the bound); what is driven to the bound
//                 is the claim the test checks, FilterError::needed.
//   "undecided"   the filter does not certify (|det| below the bound, which
//                 needs a determinant that all but cancels): the largest
//                 error / bound. These are the evaluations whose sign the
//                 constant decides. The terms that cancel cannot all be
//                 aligned, so the reachable share is smaller: 13/14 for
//                 orient3d and about 0.85 for incircle to first order.
//   "wrong_sign"  the estimate has the sign the determinant does not have
//                 (or the determinant is zero and the estimate is not), and
//                 is as large a share of the bound as possible. With a
//                 constant smaller by more than that share the library
//                 returns a wrong sign on the input.
//
// THE SEARCH. From a skeleton the tool builds an input (from_skeleton()):
// the last point (the one that is subtracted) gets, per axis, half a unit in
// the last place of the differences of that axis, so that every difference
// is a tie, and each tie is rounded in the direction in which its error adds
// to the others; every other coordinate is its skeleton value times (1 + a
// small multiple of 2^-27), so that products of two of them can be ties as
// well; a negligible difference gets a random size (about 2^-53 or 2^-27 of
// the largest value: half a unit in the last place of a sum it is added to,
// directly or squared). For "undecided" and "wrong_sign" the coordinates are
// then moved, by even numbers of units so that the ties stay, until the
// estimate is within its bound (balance()). Then a local search with a
// falling temperature (anneal()): change one, two or three coordinates by a
// few units in the last place times a power of two; or move all of them
// together; or rescale, negate or re-draw one; and where such a change makes
// a filter certify that must not, move one other coordinate to make up for
// it (repair()). The objective is computed exactly: the determinant with the
// oracle's big integers (exact_determinant.h), the share with
// filter_error(). An input on which the filter is not evaluated, or (for
// "undecided" and "wrong_sign") certifies, is scored by how far the
// estimate in the way is above its bound, so that the search walks to the
// inputs that qualify. Several restarts, then an exhaustive pass over all
// single and paired changes of the best input until none improves it
// (polish()).
//
// Deterministic: the random numbers come from --seed (splitmix64), the
// budget is counted in evaluations, never in seconds, and the predicates
// and the exact arithmetic give the same values on every platform. With
// --refine the search starts from the rows of tests/filter_extremes.h
// instead of from the skeletons.
//
// The header of tests/filter_extremes.h records the command lines that
// produced the table.
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "determinants.h"
#include "exact_determinant.h"
#include "filter_extremes.h"
#include "hooked_filters.h"
#include "predicate_ids.h"
#include "stages.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

// ---------------------------------------------------------------------------
// Random numbers
// ---------------------------------------------------------------------------
struct Random {
  std::uint64_t state;
  std::uint64_t next() {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  // Uniform in [0, n), n > 0. (The bias of the remainder is of no concern.)
  std::uint64_t below(std::uint64_t n) { return next() % n; }
  bool coin() { return (next() >> 63) != 0; }
  // Uniform in [0, 1).
  double unit() { return static_cast<double>(next() >> 11) * 0x1p-53; }
};

// ---------------------------------------------------------------------------
// Filters, objectives, skeletons
// ---------------------------------------------------------------------------
struct Filter {
  const char* name;
  Pred pred;
  int stage;
};
const Filter FILTERS[] = {
    {"orient2d.A", ORIENT2D, STAGE_A}, {"orient2d.B", ORIENT2D, STAGE_B},
    {"orient2d.C", ORIENT2D, STAGE_C}, {"orient3d.A", ORIENT3D, STAGE_A},
    {"incircle.A", INCIRCLE, STAGE_A}, {"insphere.A", INSPHERE, STAGE_A},
    // Stages B and C of the three predicates behind the integer stage: only
    // with --refine, from the rows of the table. A call reaches them only if
    // its coordinates are more than 317 bits wide and the first filter does
    // not certify, which no skeleton is.
    {"orient3d.B", ORIENT3D, STAGE_B}, {"orient3d.C", ORIENT3D, STAGE_C},
    {"incircle.B", INCIRCLE, STAGE_B}, {"incircle.C", INCIRCLE, STAGE_C},
    {"insphere.B", INSPHERE, STAGE_B}, {"insphere.C", INSPHERE, STAGE_C},
};
const int NUM_FILTERS = 12;

enum Objective { NEEDS = 0, UNDECIDED = 1, WRONG_SIGN = 2 };
const int NUM_OBJECTIVES = 3;
const char* const OBJECTIVE_NAME[NUM_OBJECTIVES] = {"needs", "undecided", "wrong_sign"};
const char* const KIND_NAME[NUM_OBJECTIVES] = {"EXTREME_NEEDS", "EXTREME_UNDECIDED",
                                               "EXTREME_WRONG_SIGN"};
const char* const PRED_ENUM[NUM_PREDS] = {"ORIENT2D", "ORIENT3D", "INCIRCLE", "INSPHERE"};

// The rounded differences of every point but the last from the last, in the
// order of the coordinates. 0: negligible. `cancels`: the determinant of the
// skeleton is zero, so that it also serves "undecided" and "wrong_sign".
struct Skeleton {
  Pred pred;
  bool cancels;
  double differences[12];
};
const double S20 = 0x1p-20, B20 = 0x1p20, S40 = 0x1p-40;
// 2^-26.5 and 2^13.25, see the cocircular skeletons of incircle.
const double ROOT = 0x1.6a09e667f3bcdp-27, FAR = 0x1.306fe0a31b715p+13;
const double B30 = 0x1p30, B15 = 0x1p15, S30 = 0x1p-30;
const Skeleton SKELETONS[] = {
    // orient2d: acx, acy, bcx, bcy; the determinant is acx bcy - acy bcx.
    // Two products that cancel: every term of the three filters is there
    // and the first test does not certify (all of the bound, to first order).
    {ORIENT2D, true, {1, -1, -1, 1}},
    {ORIENT2D, true, {1, 1, 1, 1}},
    {ORIENT2D, true, {-1, 1, 1, -1}},
    // Two products that add (the first test certifies), and one product.
    {ORIENT2D, false, {1, 1, -1, 1}},
    {ORIENT2D, false, {1, -1, 1, 1}},
    {ORIENT2D, false, {1, 0, 0, 1}},
    // orient3d: a - d, b - d, c - d. Two monomials with no difference in
    // common, in the second and the third term, which cancel in the last
    // addition; the first term is negligible: 13/14.
    {ORIENT3D, true, {-1, 1, 0, -1, 0, 1, 0, -1, 1}},
    {ORIENT3D, true, {1, 1, 0, 0, -1, -1, 1, 0, -1}},
    {ORIENT3D, true, {0, -1, -1, 1, 1, 0, 1, 0, -1}},
    {ORIENT3D, true, {-1, 0, -1, 1, -1, 0, 0, 1, 1}},
    // The same two monomials adding, and one monomial: all of the bound.
    {ORIENT3D, false, {1, 0, -1, 0, -1, 1, -1, -1, 0}},
    {ORIENT3D, false, {0, 0, 1, 1, -1, 0, 1, 1, 0}},
    {ORIENT3D, false, {0, 0, 1, 1, 0, 0, 0, 1, 0}},
    {ORIENT3D, false, {0, 1, 0, 0, 0, 1, 1, 0, 0}},
    // incircle: a - d, b - d, c - d. One monomial (the lift of a times
    // bdx cdy; b is much nearer to d than a, or its lift times adx cdy would
    // be a second one), and two monomials that add: all of the bound.
    {INCIRCLE, false, {1, 0, S20, 0, 0, 1}},
    {INCIRCLE, false, {0, 1, S20, 0, 0, -1}},
    {INCIRCLE, false, {1, 0, -1, 0, 1, 1}},
    {INCIRCLE, false, {0, 1, 0, -1, 1, 0}},
    // Cocircular: a and b next to the y axis on either side of d, c far
    // away, so that the first two terms add and the third, the huge lift of
    // c times a tiny minor, cancels them in the last addition. About 0.85 to
    // first order, and no assignment was found that allows more: two
    // monomials of incircle that have no difference in common cannot be the
    // only large ones (their conditions contradict each other), so some
    // rounding errors of the differences always cancel. With adx = bdx =
    // 2^-26.5 the squares of adx and bdx are half a unit in the last place
    // of the lifts of a and b (0.85); with 2^-40 they are lost (0.80), but
    // every value is a power of two. Then corners of rectangles (0.65,
    // 0.675).
    {INCIRCLE, true, {-ROOT, 1, -ROOT, -1, -1, FAR}},
    {INCIRCLE, true, {ROOT, 1, ROOT, -1, 1, FAR}},
    {INCIRCLE, true, {-S40, 1, -S40, -1, -1, B20}},
    {INCIRCLE, true, {S40, 1, S40, -1, 1, B20}},
    {INCIRCLE, true, {0, 1, -1, -1, -2, 2}},
    {INCIRCLE, true, {1, 0, 1, 1, 0, 1}},
    // insphere: a - e, b - e, c - e, d - e. One monomial (the lift of d
    // times aez bex cey; b is much nearer to e than d), and two that add:
    // 15/16.
    {INSPHERE, false, {0, 0, 1, S20, 0, 0, 0, 1, 0, 1, 0, 0}},
    {INSPHERE, false, {0, 0, -1, S20, 0, 0, 0, 1, 0, 0, 1, 0}},
    {INSPHERE, false, {-B30, 0, B15, -1, 0, S30, 1, -S30, 0, B30, -B15, 0}},
    {INSPHERE, false, {-1, -1, 0, -1, 0, 0, 1, 0, 0, 1, -1, -1}},
    {INSPHERE, false, {-1, -1, 0, 0, 1, 0, 0, -1, 0, 1, 1, 1}},
    // Cospherical. Two monomials with no difference in common, the lift of
    // d times aez bex cey and the lift of a times bez cex dey, which cancel
    // in the last addition; the sizes are such that every other monomial is
    // 2^-15 of them or less: 15/16 to first order, as without cancellation.
    {INSPHERE, true, {B30, 0, B15, 1, 0, S30, 1, S30, 0, B30, B15, 0}},
    {INSPHERE, true, {B30, 0, -B15, -1, 0, -S30, -1, S30, 0, -B30, B15, 0}},
    // Assignments of -1, 0, +1 (0.6875 to first order).
    {INSPHERE, true, {-1, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, -1}},
    {INSPHERE, true, {-1, -1, -1, 0, 1, 0, 0, 1, 0, 0, 0, 1}},
    {INSPHERE, true, {-1, -1, 0, 1, 0, 0, 1, 0, 0, -1, 0, 1}},
    {INSPHERE, true, {-1, -1, 0, 1, 0, 0, 1, 0, 0, -1, 1, 1}},
};

// ---------------------------------------------------------------------------
// The objective
// ---------------------------------------------------------------------------
// The search stays inside the exponent range of the corpus, with room.
const int MAX_EXPONENT = 100, MIN_EXPONENT = -125;
// For stages B and C of orient3d, incircle and insphere: the range of the
// 1996 paper, which is what test_filter_soundness.cpp requires of a row. A
// call reaches those stages only with coordinates more than 317 bits wide,
// and the range above holds 279.
const int WIDE_MAX_EXPONENT = 201, WIDE_MIN_EXPONENT = -142;
bool wide_range = false;  // set per filter, in main()

bool allowed(Pred pred, const double* c) {
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    if (!std::isfinite(c[i])) return false;
    if (c[i] == 0.0) continue;
    const int e = std::ilogb(c[i]);
    if (e > (wide_range ? WIDE_MAX_EXPONENT : MAX_EXPONENT) ||
        e < (wide_range ? WIDE_MIN_EXPONENT : MIN_EXPONENT)) {
      return false;
    }
  }
  return in_floating_point_domain(pred, c);
}

// Higher is better: first the tier, then the value.
//   tier -1    the input is of no use: values that are not finite, a zero
//              bound, stage Bx of orient2d in the way
//   tier 0, 1  the filter was not evaluated because an earlier filter of
//              orient2d decided the call (the first test: 0, stage B: 1);
//              the value is minus that filter's |estimate| / bound, so that
//              climbing leads to inputs that reach the filter
//   tier 2     "undecided", "wrong_sign": the filter certifies; the value is
//              minus |estimate| / bound, for the same reason
//   tier 3     "wrong_sign" only: the estimate has the sign of the
//              determinant (or is zero); the value is minus
//              |determinant| / bound, so that climbing leads to a
//              determinant on the other side of zero
//   tier 4     the value is the share of the bound that the input needs:
//              "needs"       FilterError::needed
//              "undecided"   error / bound
//              "wrong_sign"  |estimate| / bound
const int SCORED = 4;
struct Score {
  int tier = -1;
  double value = 0.0;
  double needs = 0.0, ratio = 0.0, estimate_share = 0.0;
  bool certifies = false, violation = false, wrong_sign = false;
  double estimate = 0.0, bound = 0.0;
};
bool better(const Score& a, const Score& b) {
  return a.tier != b.tier ? a.tier > b.tier : a.value > b.value;
}

std::int64_t evaluations = 0;        // calls of the predicate
std::int64_t exact_evaluations = 0;  // of those: with the exact determinant
// What the budget counts: an evaluation with the exact determinant costs
// about thirty-two without.
std::int64_t cost() { return exact_evaluations + evaluations / 32; }

// Inputs on which the filter's claim does not hold: a finding about the
// library, whatever the search was looking for. Counted at EVERY evaluation
// with the exact determinant, not only for the input a search ends with:
// under "wrong_sign" and "undecided" the best input is not the one that
// needs the most of its bound. (An evaluation without the exact determinant
// cannot be checked: under those two objectives, an input on which the
// filter certifies.) The first few are printed as they are found.
std::int64_t violations = 0;
// The inputs of the violations of the search that is running (one filter,
// one objective), up to a few hundred: at its end they are compared with
// the input the search ends with.
struct ViolatingInput {
  double c[MAX_COORDS];
};
std::vector<ViolatingInput> violating_inputs;
const std::size_t MAX_VIOLATING_INPUTS = 256;
void report_violation(Pred pred, const char* filter_name, const double* c, double estimate,
                      double bound, double needs) {
  if (violating_inputs.size() < MAX_VIOLATING_INPUTS) {
    ViolatingInput input{};
    std::memcpy(input.c, c, sizeof(double) * static_cast<std::size_t>(NUM_COORDS[pred]));
    violating_inputs.push_back(input);
  }
  if (violations++ >= 3) return;
  std::printf("VIOLATION %s: estimate %a, error bound %a, needs %.9f of the bound; input:",
              filter_name, estimate, bound, needs);
  for (int i = 0; i < NUM_COORDS[pred]; i++) std::printf(" %a", c[i]);
  std::printf("\n");
  std::fflush(stdout);
}

Score evaluate(const Filter& filter, Objective objective, const double* c) {
  Score score;
  evaluations++;
  const HookedCall call = hooked_call(filter.pred, c);
  auto usable = [&](int stage) {
    return call.saw(stage) && std::isfinite(call.estimate[stage]) &&
           std::isfinite(call.bound[stage]) && call.bound[stage] > 0.0;
  };
  if (!call.saw(filter.stage)) {
    // An earlier filter of orient2d decided the call.
    const int earlier = call.saw(STAGE_B) ? STAGE_B : STAGE_A;
    const bool decided_there = call.stage == earlier ||
                               (earlier == STAGE_A && call.stage == STAGE_A0);
    if (earlier >= filter.stage || !usable(earlier) || !decided_there) return score;
    score.tier = earlier == STAGE_A ? 0 : 1;
    score.value = -std::fabs(call.estimate[earlier]) / call.bound[earlier];
    return score;
  }
  if (!usable(filter.stage)) return score;
  if (wide_range && filter.stage == STAGE_C) {
    // Stage C of orient3d, incircle or insphere: the estimate of the stage
    // B in front of it has to be below 1/32 of its bound. For two reasons,
    // both from the negative control of test_filter_soundness.cpp, whose
    // constants are too small. Its bound of stage B is too small as well,
    // and a row that its stage B decides says nothing about stage C there.
    // And the bound of stage C is its constant times the permanent PLUS
    // resulterrbound times the estimate of stage B, a term that the control
    // leaves as it is: on a row with a large estimate of stage B that term
    // is most of the bound, and a constant that is too small does not show.
    const double share_b = usable(STAGE_B)
                               ? std::fabs(call.estimate[STAGE_B]) / call.bound[STAGE_B]
                               : 1.0;
    if (share_b >= 0.03125) {
      score.tier = 1;
      score.value = -share_b;
      return score;
    }
  }
  score.estimate = call.estimate[filter.stage];
  score.bound = call.bound[filter.stage];
  score.certifies = recorded_values_certify(filter.pred, filter.stage, score.estimate, score.bound);
  score.estimate_share = std::fabs(score.estimate) / score.bound;
  if (objective != NEEDS && score.certifies) {
    score.tier = 2;
    score.value = -score.estimate_share;
    return score;
  }
  exact_evaluations++;
  const ExactNumber determinant = exact_determinant(filter.pred, c);
  FilterError error;
  score.violation = violates_claim(filter.pred, filter.stage, score.estimate, score.bound,
                                   determinant, &error);
  if (score.violation) {
    report_violation(filter.pred, filter.name, c, score.estimate, score.bound, error.needed);
  }
  score.needs = error.needed;
  score.ratio = error.ratio;
  const int exact_sign = determinant.mantissa.sign();
  score.wrong_sign = score.estimate != 0.0 && sign_of(score.estimate) != exact_sign;
  score.tier = SCORED;
  if (objective == NEEDS) {
    score.value = error.needed;
  } else if (objective == UNDECIDED) {
    score.value = error.ratio;
  } else if (score.wrong_sign) {
    score.value = score.estimate_share;
  } else {
    // |determinant| / bound: the error of an estimate that is zero. (An
    // estimate that is zero is of no use: it ranks below every other.)
    score.tier = SCORED - 1;
    score.value = -filter_error(0.0, score.bound, 0.0, determinant).ratio -
                  (score.estimate == 0.0 ? 1.0 : 0.0);
  }
  return score;
}

// ---------------------------------------------------------------------------
// Inputs
// ---------------------------------------------------------------------------
struct Input {
  double c[MAX_COORDS];
};

// x moved by `steps` doubles away from zero (towards zero if negative).
double stepped(double x, std::int64_t steps) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  const std::uint64_t sign = bits & 0x8000000000000000ull;
  std::int64_t magnitude = static_cast<std::int64_t>(bits & 0x7fffffffffffffffull) + steps;
  if (magnitude < 0) magnitude = 0;
  bits = sign | static_cast<std::uint64_t>(magnitude);
  std::memcpy(&x, &bits, sizeof x);
  return x;
}

// A number in [1, 2) with 52 random bits.
double random_significand(Random& random) {
  return 1.0 + static_cast<double>(random.next() >> 12) * 0x1p-52;
}

// The rounding error of the difference fl(p - q), as a sign: +1 if the exact
// difference is above the rounded one, -1 if below, 0 if they are equal.
int tail_sign(double p, double q) {
  const double difference = p - q;
  // Two_Diff_Tail of the 1996 code: the rounding error of p - q, exactly.
  const double bvirt = p - difference;
  const double avirt = difference + bvirt;
  const double tail = (p - avirt) + (bvirt - q);
  return sign_of(tail);
}

// An input from a skeleton.
//
// The rounding errors of the differences are aligned from the start. To
// first order the difference x_i, rounded with the relative error d_i,
// changes the determinant by d_i x_i dD/dx_i; so d_i should have the sign of
// x_i dD/dx_i for every i (dD/dx_i is taken from the skeleton, numerically).
// They are made as large as they can be by ties:
//   * the last point q (the one that is subtracted) gets, per axis, the sum
//     of +-half a unit in the last place of every binade that a difference
//     of the axis lies in;
//   * a difference in the lowest of those binades is then an exact tie. Its
//     coordinate is the skeleton value times (1 + a 2^-27), a small random
//     a (so that products of two such values can be ties as well), or the
//     double next to that: whichever is rounded in the wanted direction;
//   * a difference in a higher binade is half a unit in the last place plus
//     or minus the lower terms of q away from a double, so it is rounded in
//     the direction of the next lower term. The sign of that term is chosen
//     for the differences of the binade (for the majority, if they disagree).
// A negligible difference is about half a unit in the last place of the
// largest value of the skeleton, or about the square root of that, or
// anything in between, with a random sign.
//
// A skeleton with values of several sizes has monomials that are small
// without being negligible (2^-13 to 2^-20 of the large ones). Subtracted
// from a result that is a power of two, such a term leaves it just below
// the power, where a rounding error is at most half as large relative to
// the result. So every value of such a skeleton is raised by the factor
// 1 + 2^-12: all results then stay just above their powers of two, and
// monomials of the same degree stay equal.
Input from_skeleton(const Skeleton& skeleton, Random& random) {
  const Pred pred = skeleton.pred;
  const int dimension = DIMENSION[pred], points = NUM_POINTS[pred] - 1;
  const int differences = points * dimension;
  Input input{};
  double largest = 0.0, smallest = 0.0;
  for (int i = 0; i < differences; i++) {
    const double value = std::fabs(skeleton.differences[i]);
    largest = std::fmax(largest, value);
    if (value != 0.0 && (smallest == 0.0 || value < smallest)) smallest = value;
  }
  const double raise = smallest < largest ? 0x1p-12 : 0.0;

  // The sign of x_i dD/dx_i, from the determinant of the skeleton (the last
  // point at the origin) with x_i a little larger and a little smaller.
  int wanted[12] = {};
  {
    double at[MAX_COORDS] = {};
    for (int i = 0; i < differences; i++) at[i] = skeleton.differences[i];
    for (int i = 0; i < differences; i++) {
      if (at[i] == 0.0) continue;
      const double value = at[i];
      at[i] = value * (1.0 + 0x1p-10);
      const double above = determinant_translated(pred, at);
      at[i] = value * (1.0 - 0x1p-10);
      const double below = determinant_translated(pred, at);
      at[i] = value;
      wanted[i] = above >= below ? 1 : -1;
    }
  }

  for (int axis = 0; axis < dimension; axis++) {
    // The binades of the axis, highest first.
    int binades[4], count = 0;
    for (int point = 0; point < points; point++) {
      const double value = skeleton.differences[point * dimension + axis];
      if (value == 0.0) continue;
      const int binade = std::ilogb(value);
      int at = 0;
      while (at < count && binades[at] != binade) at++;
      if (at == count) binades[count++] = binade;
    }
    for (int i = 0; i < count; i++) {
      for (int j = i + 1; j < count; j++) {
        if (binades[j] > binades[i]) {
          const int swap = binades[i];
          binades[i] = binades[j];
          binades[j] = swap;
        }
      }
    }
    // q = h_0 + s_1 h_1 + ..., with s_k the direction wanted for the
    // differences of binade k - 1: their rounding error (exact - rounded)
    // should have the sign wanted[i] * sign(x_i).
    double origin = 0.0;
    for (int k = 0; k < count; k++) {
      int votes = 0;
      if (k > 0) {
        for (int point = 0; point < points; point++) {
          const int i = point * dimension + axis;
          const double value = skeleton.differences[i];
          if (value != 0.0 && std::ilogb(value) == binades[k - 1]) {
            votes += wanted[i] * sign_of(value);
          }
        }
      }
      const double half_ulp = std::ldexp(1.0, binades[k] - 53);
      origin += votes < 0 ? -half_ulp : half_ulp;
    }
    input.c[differences + axis] = origin;

    for (int point = 0; point < points; point++) {
      const int i = point * dimension + axis;
      const double value = skeleton.differences[i];
      double coordinate;
      if (value != 0.0) {
        const double pattern = static_cast<double>(1 + random.below(63)) * 0x1p-27;
        coordinate = value * (1.0 + raise + pattern);
        // Of the double and its two neighbours, the first that is rounded
        // the wanted way.
        const int direction = wanted[i] * sign_of(value);
        for (const std::int64_t step : {0, 1, -1}) {
          const double candidate = stepped(coordinate, step);
          if (tail_sign(candidate, origin) == direction) {
            coordinate = candidate;
            break;
          }
        }
      } else {
        const std::uint64_t kind = random.below(4);
        int exponent;
        if (kind < 2) {
          exponent = -54 + static_cast<int>(random.below(3));
        } else if (kind < 3) {
          exponent = -28 + static_cast<int>(random.below(3));
        } else {
          // Two draws, in this order: two statements (the order in which the
          // operands of a sum are evaluated is the compiler's choice).
          const int down = static_cast<int>(random.below(20));
          const int up = static_cast<int>(random.below(47));
          exponent = -54 - down + up;
        }
        const double size = std::ldexp(largest, exponent) * random_significand(random);
        coordinate = (random.coin() ? size : -size) + origin;
      }
      input.c[i] = coordinate;
    }
  }
  return input;
}

// The start for stage C of orient2d, which the skeletons do not give: its
// bound has the term resulterrbound * |det| with det the estimate of stage
// B, so stage B's estimate has to be next to nothing, and it is the exact
// determinant of the rounded differences. With n = 2^-52 and an integer k,
//   acx = bcy = 1 + k n,   acy = -(1 + (k + 1) n),   bcx = -(1 + (k - 1) n)
// have acx bcy - acy bcx = n^2 = 2^-104 exactly: half a unit in the last
// place of the correction that stage C adds (about 4 eps), so that the last
// addition is a tie. The point c is (-t, -t') with t, t' just below eps and
// with many bits, so that all four differences round to the coordinates,
// with the tails t and t', and the four products of the correction are
// inexact.
Input stage_c_start(Random& random) {
  const double k = static_cast<double>(2 + random.below(1 << 14));
  const double n = 0x1p-52;
  Input input{};
  input.c[0] = 1.0 + k * n;
  input.c[1] = -(1.0 + (k + 1.0) * n);
  input.c[2] = -(1.0 + (k - 1.0) * n);
  input.c[3] = 1.0 + k * n;
  input.c[4] = -0x1p-53 * (1.0 - static_cast<double>(1 + 2 * random.below(1 << 13)) * 0x1p-53);
  input.c[5] = -0x1p-53 * (1.0 - static_cast<double>(1 + 2 * random.below(1 << 13)) * 0x1p-53);
  return input;
}

// A random change. Returns false if it does not lead to an allowed input.
bool mutate(Pred pred, Input& input, Random& random) {
  const int count = NUM_COORDS[pred];
  const int dimension = DIMENSION[pred];
  const std::uint64_t kind = random.below(100);
  const int i = static_cast<int>(random.below(static_cast<std::uint64_t>(count)));
  if (kind < 3) {
    // Rescale one coordinate by a power of two.
    const int power = 1 + static_cast<int>(random.below(random.coin() ? 2 : 30));
    input.c[i] = std::ldexp(input.c[i], random.coin() ? power : -power);
  } else if (kind < 5) {
    // New bits for one coordinate: the same sign and exponent.
    if (input.c[i] == 0.0) return false;
    const double redrawn = std::ldexp(random_significand(random), std::ilogb(input.c[i]));
    input.c[i] = std::signbit(input.c[i]) ? -redrawn : redrawn;
  } else if (kind < 6) {
    // Negate one coordinate, or make it equal to the last point's (a zero
    // difference).
    const int last = count - dimension + i % dimension;
    if (random.coin()) {
      input.c[i] = -input.c[i];
    } else if (i != last) {
      input.c[i] = input.c[last];
    } else {
      return false;
    }
  } else if (kind < 12) {
    // Every coordinate but the last point's by the same number of doubles.
    // Two draws, in this order: two statements.
    const std::int64_t unit = static_cast<std::int64_t>(1 + random.below(3));
    const std::int64_t steps = unit << random.below(30);
    const std::int64_t signed_steps = random.coin() ? steps : -steps;
    for (int j = 0; j < count - dimension; j++) input.c[j] = stepped(input.c[j], signed_steps);
  } else {
    const int changes = kind < 62 ? 1 : kind < 92 ? 2 : 3;
    const int shift = static_cast<int>(random.below(38));
    int j = i;
    for (int n = 0; n < changes; n++) {
      const std::int64_t units = static_cast<std::int64_t>(1 + random.below(3));
      const std::int64_t steps = units << shift;
      input.c[j] = stepped(input.c[j], random.coin() ? steps : -steps);
      j = static_cast<int>(random.below(static_cast<std::uint64_t>(count)));
    }
  }
  return allowed(pred, input.c);
}

// "undecided" and "wrong_sign": the filter certifies (tier 2). The coordinate
// `i` is moved by decreasing powers of two of its unit in the last place,
// for as long as that brings the estimate towards the bound. Only even
// numbers of units: an odd one would turn the tie of a difference the other
// way. These evaluations need no exact arithmetic.
void descend(const Filter& filter, Objective objective, Input& input, Score& score, int i) {
  for (int shift = 44; shift >= 1 && score.tier == 2; shift--) {
    for (int attempt = 0; attempt < 4 && score.tier == 2; attempt++) {
      Input candidate = input;
      const std::int64_t step = std::int64_t{1} << shift;
      candidate.c[i] = stepped(candidate.c[i], (attempt & 1) ? step : -step);
      if (!allowed(filter.pred, candidate.c)) continue;
      const Score next = evaluate(filter, objective, candidate.c);
      if (better(next, score)) {
        input = candidate;
        score = next;
      }
    }
  }
}

// A change has made the filter certify: one other coordinate, chosen at
// random among those of the points before the last, is moved to make up for
// it, so that changes which keep the determinant near zero only together
// with a second one are not all lost.
void repair(const Filter& filter, Objective objective, Input& input, Score& score,
            Random& random) {
  const int count = NUM_COORDS[filter.pred] - DIMENSION[filter.pred];
  descend(filter, objective, input, score, static_cast<int>(random.below(
                                               static_cast<std::uint64_t>(count))));
}

// The start of a search for an input on which the filter does not certify:
// a skeleton whose determinant is zero gives an input whose determinant is
// not (the values were raised, and their bits are random), so the
// coordinates are moved, one after the other, until the estimate is within
// the bound. The ties of the differences stay as the skeleton set them.
void balance(const Filter& filter, Objective objective, Input& input, Score& score) {
  const int count = NUM_COORDS[filter.pred] - DIMENSION[filter.pred];
  for (int round = 0; round < 3 && score.tier == 2; round++) {
    for (int i = 0; i < count && score.tier == 2; i++) {
      if (input.c[i] != 0.0) descend(filter, objective, input, score, i);
    }
  }
}

// Annealing from `input`, with the budget `budget` (cost()). A change that
// does not make the score worse is kept; one that does is kept if the tier
// stays the same and the loss of value is below the temperature times a
// random number in [0, 1). The temperature starts at `temperature` and falls
// in 80 steps, each 2^-1/2 of the one before, so that the search spends as
// long on the seventh decimal place as on the third. (No exponential
// function: the C library's is not the same on every platform, and the
// search must be.) Returns the best input it has seen, in `input`.
Score anneal(const Filter& filter, Objective objective, Input& input, Random& random,
             std::int64_t budget, double temperature) {
  Score score = evaluate(filter, objective, input.c);
  if (score.tier == 2) balance(filter, objective, input, score);
  Input best_input = input;
  Score best = score;
  const std::int64_t start = cost();
  while (cost() - start < budget && score.tier >= 0) {
    Input candidate = input;
    if (!mutate(filter.pred, candidate, random)) {
      evaluations++;  // so that a start from which nothing is allowed ends
      continue;
    }
    Score next = evaluate(filter, objective, candidate.c);
    if (next.tier == 2 && score.tier > 2) repair(filter, objective, candidate, next, random);
    bool keep = !better(score, next);
    if (!keep && next.tier == score.tier && score.tier == SCORED && temperature > 0.0) {
      const int step = static_cast<int>((cost() - start) * 80 / budget);
      const double now =
          std::ldexp(temperature, -(step / 2)) * ((step & 1) != 0 ? 0x1.6a09e667f3bcdp-1 : 1.0);
      keep = score.value - next.value < now * random.unit();
    }
    if (!keep) continue;
    input = candidate;
    score = next;
    if (better(score, best)) {
      best = score;
      best_input = input;
    }
  }
  input = best_input;
  return best;
}

// Every change of one coordinate by 1, 2 or 3 units times a power of two,
// and every pair of such changes with the same power, until none improves
// the score. Deterministic; with about the budget `budget` (cost()).
Score polish(const Filter& filter, Objective objective, Input& input, std::int64_t budget) {
  const int count = NUM_COORDS[filter.pred];
  Score score = evaluate(filter, objective, input.c);
  const std::int64_t start = cost();
  bool improved = true;
  auto attempt = [&](const Input& candidate) {
    if (!allowed(filter.pred, candidate.c)) return;
    const Score next = evaluate(filter, objective, candidate.c);
    if (better(next, score)) {
      input = candidate;
      score = next;
      improved = true;
    }
  };
  while (improved && cost() - start < budget) {
    improved = false;
    for (int shift = 0; shift < 40; shift++) {
      for (int i = 0; i < count; i++) {
        for (std::int64_t units = -3; units <= 3; units++) {
          if (units == 0) continue;
          Input candidate = input;
          candidate.c[i] = stepped(candidate.c[i], units * (std::int64_t{1} << shift));
          attempt(candidate);
        }
      }
    }
    if (improved) continue;
    for (int shift = 0; shift < 40 && cost() - start < budget; shift++) {
      for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
          for (int signs = 0; signs < 4; signs++) {
            Input candidate = input;
            const std::int64_t step = std::int64_t{1} << shift;
            candidate.c[i] = stepped(candidate.c[i], (signs & 1) ? step : -step);
            candidate.c[j] = stepped(candidate.c[j], (signs & 2) ? step : -step);
            attempt(candidate);
          }
        }
      }
    }
  }
  return score;
}

// The share that a row of the table records for its kind.
double share_of(Objective objective, const Score& score) {
  return objective == NEEDS ? score.needs : objective == UNDECIDED ? score.ratio
                                                                   : score.estimate_share;
}

void print_row(const Filter& filter, Objective objective, const Input& input, const Score& score) {
  std::printf("%s %s: needs %.9f of its bound, error / bound %.9f, |estimate| / bound %.9f, "
              "estimate %a, bound %a, the filter %s, the estimate has the %s sign%s\n",
              filter.name, OBJECTIVE_NAME[objective], score.needs, score.ratio,
              score.estimate_share, score.estimate, score.bound,
              score.certifies ? "certifies" : "does not certify",
              score.wrong_sign ? "WRONG" : "right",
              score.violation ? "; THE CLAIM IS VIOLATED" : "");
  // The recorded share is the measured one, rounded down a little.
  std::printf("    {%s, STAGE_%s, %s, %.7f,\n     {", PRED_ENUM[filter.pred],
              STAGE_NAME[filter.stage], KIND_NAME[objective],
              std::floor(share_of(objective, score) * 1e7 - 1.0) / 1e7);
  for (int i = 0; i < NUM_COORDS[filter.pred]; i++) {
    std::printf("%s%a", i == 0 ? "" : (i % 4 == 0 ? ",\n      " : ", "), input.c[i]);
  }
  std::printf("}},\n");
}

}  // namespace

int main(int argc, char** argv) {
  const char* only_filter = nullptr;
  int only_objective = -1;
  std::uint64_t seed = 1;
  std::int64_t restarts = 12, budget = 4000000;
  double temperature = 0.002;
  bool refine = false, quiet = false, usage = false, starts_only = false;
  bool expect_violation = false;
  for (int i = 1; i < argc; i++) {
    const bool has_value = i + 1 < argc;
    if (std::strcmp(argv[i], "--filter") == 0 && has_value) {
      only_filter = argv[++i];
    } else if (std::strcmp(argv[i], "--objective") == 0 && has_value) {
      i++;
      usage = true;
      for (int o = 0; o < NUM_OBJECTIVES; o++) {
        if (std::strcmp(argv[i], OBJECTIVE_NAME[o]) == 0) {
          only_objective = o;
          usage = false;
        }
      }
    } else if (std::strcmp(argv[i], "--seed") == 0 && has_value) {
      seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (std::strcmp(argv[i], "--restarts") == 0 && has_value) {
      restarts = std::strtoll(argv[++i], nullptr, 10);
    } else if (std::strcmp(argv[i], "--evaluations") == 0 && has_value) {
      budget = std::strtoll(argv[++i], nullptr, 10);
    } else if (std::strcmp(argv[i], "--temperature") == 0 && has_value) {
      temperature = std::strtod(argv[++i], nullptr);
    } else if (std::strcmp(argv[i], "--refine") == 0) {
      refine = true;
    } else if (std::strcmp(argv[i], "--quiet") == 0) {
      quiet = true;
    } else if (std::strcmp(argv[i], "--starts") == 0) {
      starts_only = true;
    } else if (std::strcmp(argv[i], "--expect-violation") == 0) {
      expect_violation = true;
    } else {
      usage = true;
    }
  }
  bool known_filter = only_filter == nullptr;
  for (const Filter& filter : FILTERS) {
    known_filter = known_filter || std::strcmp(filter.name, only_filter) == 0;
  }
#ifdef SHEWCHUK_PREDICATES_LOOSENED_BOUNDS
  const bool loosened_build = true;
#else
  const bool loosened_build = false;
#endif
  if (usage || !known_filter || restarts < 1 || budget < 1 || !(temperature >= 0.0) ||
      expect_violation != loosened_build || (expect_violation && starts_only)) {
    std::printf("usage: search_filter_extremes [--filter NAME] "
                "[--objective needs|undecided|wrong_sign]\n       [--seed N] [--restarts N] "
                "[--evaluations N] [--temperature T] [--refine] [--quiet] [--starts]\n       "
                "[--expect-violation]\nfilters:");
    for (const Filter& filter : FILTERS) std::printf(" %s", filter.name);
    std::printf("\n--evaluations is the budget per filter and objective, in evaluations "
                "with the exact determinant\n(default 4000000; one without counts as a "
                "thirty-second), --restarts the number of starts it is\ndivided among (default 12), "
                "--temperature where the annealing starts (default 0.002;\n0: hill climbing). "
                "--refine starts from the rows of tests/filter_extremes.h. --starts prints the "
                "inputs the search\nwould start from, and stops. --expect-violation is for the "
                "build of this tool against the library with\nloosened error bounds, and that "
                "build is for nothing else.\n");
    return 2;
  }

  // Of `violations` (of the first MAX_VIOLATING_INPUTS of each search): those
  // of an input that is not the one the search ended with (its row).
  std::int64_t violations_elsewhere = 0;
  for (int f = 0; f < NUM_FILTERS; f++) {
    const Filter& filter = FILTERS[f];
    if (only_filter && std::strcmp(filter.name, only_filter) != 0) continue;
    wide_range = filter.pred != ORIENT2D && filter.stage != STAGE_A;
    for (int o = 0; o < NUM_OBJECTIVES; o++) {
      if (only_objective >= 0 && o != only_objective) continue;
      const Objective objective = static_cast<Objective>(o);

      // The starting points: skeletons (for stage C of orient2d its own
      // construction), or the rows of the table.
      std::vector<const Skeleton*> skeletons;
      for (const Skeleton& skeleton : SKELETONS) {
        if (skeleton.pred == filter.pred && (objective == NEEDS || skeleton.cancels)) {
          skeletons.push_back(&skeleton);
        }
      }
      std::vector<Input> rows;
      if (refine) {
        for (const FilterExtreme& extreme : FILTER_EXTREMES) {
          if (extreme.pred != filter.pred || extreme.stage != filter.stage) continue;
          if (static_cast<int>(extreme.kind) != o) continue;
          Input input;
          std::memcpy(input.c, extreme.coords, sizeof input.c);
          rows.push_back(input);
        }
      }
      const std::size_t starts = refine ? rows.size() : skeletons.size();
      if (starts == 0) continue;
      const bool own_start = !refine && filter.stage == STAGE_C;

      const std::int64_t before = evaluations, before_exact = exact_evaluations;
      const std::int64_t per_restart = budget * 3 / 4 / restarts;
      Input best_input{};
      Score best;
      for (std::int64_t restart = 0; restart < restarts; restart++) {
        Random random{seed * 0x100000001b3ull + static_cast<std::uint64_t>(f) * 1000003u +
                      static_cast<std::uint64_t>(o) * 10007u +
                      static_cast<std::uint64_t>(restart)};
        const std::size_t which = static_cast<std::size_t>(restart) % starts;
        Input input = refine      ? rows[which]
                      : own_start ? stage_c_start(random)
                                  : from_skeleton(*skeletons[which], random);
        if (!allowed(filter.pred, input.c)) continue;
        if (starts_only) {
          std::printf("%s %s, start %d:", filter.name, OBJECTIVE_NAME[objective],
                      static_cast<int>(restart));
          for (int i = 0; i < NUM_COORDS[filter.pred]; i++) std::printf(" %a", input.c[i]);
          std::printf("\n");
          continue;
        }
        const Score score = anneal(filter, objective, input, random, per_restart, temperature);
        if (!quiet) {
          std::printf("  %s %s, start %d (%s %d): tier %d, %.9f\n", filter.name,
                      OBJECTIVE_NAME[objective], static_cast<int>(restart),
                      refine ? "row" : "skeleton", static_cast<int>(which),
                      score.tier, score.value);
          std::fflush(stdout);
        }
        if (restart == 0 || better(score, best)) {
          best = score;
          best_input = input;
        }
      }
      if (starts_only) continue;
      best = polish(filter, objective, best_input, budget / 4);
      // The row, with all its numbers, from an evaluation of its own.
      const Score row = evaluate(filter, NEEDS, best_input.c);
      for (const ViolatingInput& input : violating_inputs) {
        if (std::memcmp(input.c, best_input.c,
                        sizeof(double) * static_cast<std::size_t>(NUM_COORDS[filter.pred])) != 0) {
          violations_elsewhere++;
        }
      }
      violating_inputs.clear();
      const bool qualifies = best.tier == SCORED && (objective != WRONG_SIGN || row.wrong_sign);
      if (!qualifies) {
        std::printf("%s %s: no input found (the best start ended in tier %d with %.9f)\n",
                    filter.name, OBJECTIVE_NAME[objective], best.tier, best.value);
      } else {
        print_row(filter, objective, best_input, row);
      }
      std::printf("    (%.0f evaluations, %.0f of them exact)\n",
                  static_cast<double>(evaluations - before),
                  static_cast<double>(exact_evaluations - before_exact));
      std::fflush(stdout);
    }
  }
  if (violations > 0) {
    std::printf("%.0f OF THE %.0f EVALUATIONS WITH THE EXACT DETERMINANT VIOLATE THE CLAIM OF "
                "THEIR FILTER: that is a finding\nabout the library, not a result of the search. "
                "(%.0f of them, counting at most %d per search, are of an input\nother than the "
                "one that the search ended with.)\n",
                static_cast<double>(violations), static_cast<double>(exact_evaluations),
                static_cast<double>(violations_elsewhere),
                static_cast<int>(MAX_VIOLATING_INPUTS));
  }
  if (expect_violation) {
    // NEGATIVE CONTROL (tests/CMakeLists.txt): this build is linked against
    // the library whose error bounds are a little too small. The search must
    // report that, and not only for the inputs it ends with: a violated
    // claim must have been counted on an input on the way.
    const bool on_the_way = violations_elsewhere > 0;
    std::printf("%s: against error bounds that are a little too small, the search %s a violated "
                "claim on an input\nthat is not one it ends with\n",
                on_the_way ? "PASS" : "FAIL", on_the_way ? "DOES report" : "does not report");
    return on_the_way ? 0 : 1;
  }
  return violations > 0 ? 1 : 0;
}
