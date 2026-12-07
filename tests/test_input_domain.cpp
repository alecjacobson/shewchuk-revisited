// The input domain of the library: every finite double.
//
//   test_input_domain          the quick tier
//   test_input_domain deep     several times as many cases
//   test_input_domain --sweep [NAME [STEP]]
//                              no checks: print, for the implementation NAME
//                              of the table (default: the library; a
//                              comparator, for example), the number of wrong
//                              results of the two sweeps below per exponent T,
//                              for every STEP-th T (some comparators take
//                              milliseconds per call out there)
//
// The library must return the exact sign for every finite input, with no
// exception for overflow or underflow (docs/exactness.md, "Input domain";
// docs/proofs/input-domain.md). The corpus of the other tests stays inside
// the exponent range the 1996 paper states, so this test goes everywhere
// else, and compares every sign with the exact oracle:
//
//   upper sweep   a slice of the corpus rescaled by a power of two so that
//                 its largest coordinate has binary exponent T, for every T
//                 up to 1023, the largest there is: intermediate products
//                 overflow;
//   lower sweep   the same with the lowest set bit of any coordinate at 2^T,
//                 for every T down to -1074, the smallest subnormal number:
//                 products underflow to subnormal numbers and to zero. The
//                 whole slice is run at the exponents just inside the lower
//                 edge of the floating-point domain, where the guard of the
//                 first filter stops holding while the floating-point stages
//                 are still valid;
//   axes          orient2d and orient3d: each axis rescaled by its own power
//                 of two (their determinants are homogeneous in each axis, so
//                 the sign is unchanged): products that underflow next to
//                 products that do not, and factors that amplify them;
//   spikes        small integers times powers of two from a short list of
//                 extreme exponents: exact cancellation between terms whose
//                 products overflow, underflow, or vanish;
//   subnormal     every coordinate a subnormal number or zero;
//   full range    every coordinate with its own exponent from the whole
//                 range of the format, with repeated coordinates;
//   far point     insphere: four of the five points close together and one
//                 of a, b, c, d far away along z, each of the four in turn,
//                 with x and y so small that the product of an x and a y
//                 difference is rounded in the subnormal range. The first
//                 filter then certifies wrong signs, and the lifted
//                 coordinate of the far point is what tells its guard;
//   the reproducer of the wrong nonzero sign that was reported for insphere.
//
// And one family from INSIDE the floating-point domain, where the 1996 code
// is exact (it is no negative control here; it is the witness):
//
//   the sliver    near-degenerate cases whose coordinates are more than 317
//                 bits wide, too wide for the fast tiers of the integer
//                 stage, with the two exponent bands of the corpus's
//                 "wide_span" families moved apart in steps of ten binades up
//                 to a few bits short of the widest that the floating-point
//                 domain of each predicate admits (501 of 506 bits for
//                 orient3d, 422 of 430 for incircle, 376 of 384 for
//                 insphere, 654 of 659 for orient2d), and once more with the
//                 bands at the edge of the domain itself, where a case is up
//                 to 506, 430, 384 and 659 bits wide: the largest exponents
//                 that the domain admits and the lowest set bits that it
//                 admits. (For insphere the last three widths alone take a
//                 seventh limb in the wide tier.) The library decides
//                 them in its stages B, Bx and C of 1996, and what those
//                 leave open in the wide tier of its integer stage (orient2d:
//                 in its stage D). Required on every case: the oracle's sign,
//                 of the library and of the 1996 code; the stage that the
//                 stage of the 1996 code implies (width.h); the 1996 code's
//                 value, bit for bit, where a stage of 1996 decides, and
//                 exactly -1, 0 or +1 where the wide tier does. Required over
//                 the run: each of B, Bx, C and the wide tier decides cases
//                 at every number of limbs that the domain admits (6, 7 and 8
//                 for orient3d, 6 and 7 for incircle, 6 and 7 for insphere),
//                 and at each of the three widest widths of every domain the
//                 stage that the widest cases end in decides cases: the wide
//                 tier (382, 383 and 384 bits for insphere; 504 to 506 for
//                 orient3d; 428 to 430 for incircle), and stage D of orient2d
//                 (657 to 659). The corpus reaches the wide tier with six
//                 limbs only.
//
// Scaling by a power of two is exact as long as no coordinate overflows or
// loses a bit, and cannot change the sign; all other inputs are simply
// handed to the oracle, which accepts any finite double.
//
// Negative control: the pristine 1996 code, and the library built without
// its guard and integer stage, are run on the same inputs and must be CAUGHT
// returning wrong results in every family. Without that, a pass of the
// library would say nothing.
//
// Routing: the library's test-only build reports which stage decided each
// call and how the call got there. On every case the test checks that the
// route is one the proof allows (a floating-point stage behind the first
// filter only inside the floating-point domain, and only one the library
// has; the integer tier that the width selects; the wide tier inside the
// floating-point domain only where the 1996 code needs a stage D that the
// library has not), that the test-only build returns the shipped library's
// value, and, over the whole run, that every new route was taken often: the
// guard rejecting a certified filter, the recheck accepting one, the fast
// integer tiers outside the floating-point domain, the wide tier.
//
// No underflow or overflow inside the floating-point domain: at the edges of
// that domain, a call that a floating-point stage decides must not raise the
// underflow or overflow exception flag. That is evidence for section 5 of
// the proof, from the processor.
//
// Non-finite input: every predicate returns NaN if a coordinate is an
// infinity or a NaN.
#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

#include "shewchuk/predicates.h"

#include "check.h"
#include "generators.h"
#include "implementations.h"
#include "judge.h"
#include "oracle.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

// Cases drawn from each generator for the slice: every stage of every
// predicate is reached.
const long CASES_PER_GENERATOR = 25;

// The domain the 1996 paper states: every coordinate is zero or has a binary
// exponent of at most this (and at least -142).
const int PAPER_MAX_EXPONENT = 201;

// How far the 1996 code is exact on the slice (docs/exactness.md, "Input
// domain"): the binary exponent of the largest coordinate, and the exponent
// of the lowest set bit of any coordinate. For a predicate of degree d these
// are about 1024 / d and exactly -floor(1074 / d). Observations on this
// slice; beyond them the 1996 code fails.
struct Limits {
  int max_exponent;
  int low_exponent;
};
const Limits REFERENCE_LIMITS[NUM_PREDS] = {
    {510, -537},  // orient2d, degree 2
    {339, -358},  // orient3d, degree 3
    {254, -268},  // incircle, degree 4
    {203, -214},  // insphere, degree 5
};

struct Case {
  Pred pred;
  double coords[MAX_COORDS];
  int max_exponent;  // binary exponent of the largest magnitude
  int low_exponent;  // exponent of the lowest set bit of any coordinate
};

std::vector<Case> collect_cases() {
  std::vector<Case> cases;
  for_each_case(CASES_PER_GENERATOR, [&](const Generator& generator, const double* c) {
    Case one;
    one.pred = generator.pred;
    std::memcpy(one.coords, c, sizeof(double) * NUM_COORDS[one.pred]);
    const Extent extent = extent_of(c, NUM_COORDS[one.pred]);
    if (extent.all_zero) return;
    one.max_exponent = extent.highest - 1;
    one.low_exponent = extent.lowest;
    cases.push_back(one);
  });
  return cases;
}

// ---------------------------------------------------------------------------
// The subjects and what is counted
// ---------------------------------------------------------------------------

struct Tally {
  long cases = 0;
  long wrong_sign = 0;  // finite result with the wrong sign
  long not_finite = 0;  // NaN or infinity for a finite input
  long wrong() const { return wrong_sign + not_finite; }
};

enum Family { UPPER, LOWER, AXES, SPIKES, SUBNORMAL, FULL_RANGE, FAR_POINT, NUM_FAMILIES };
const char* const FAMILY_NAME[NUM_FAMILIES] = {"upper sweep", "lower sweep", "axes",      "spikes",
                                               "subnormal",   "full range",  "far point"};
// The points of insphere that the far point of the family of that name is
// in turn: a, b, c, d (e is the point the differences are taken from).
const int FAR_POINT_ROLES = 4;

// Columns of the route table: how a call of the library was decided.
enum Route {
  ROUTE_LEAF,          // the first test, its guard held
  ROUTE_ZERO,          // orient2d: two zero products with a zero factor each
  ROUTE_RECHECKED,     // filter certified, guard failed, inside the domain
  ROUTE_FLOATING,      // an adaptive floating-point stage (B, Bx, C; orient2d: D)
  ROUTE_TIER_IN,       // a fast integer tier, input inside the domain
  ROUTE_TIER_OUT,      // a fast integer tier, input outside the domain
  ROUTE_WIDE,          // the wide integer tier, input outside the domain
  ROUTE_WIDE_IN,       // the wide integer tier behind stage C, input inside the domain
  NUM_ROUTES
};
const char* const ROUTE_NAME[NUM_ROUTES] = {"leaf", "zero", "recheck", "B-D", "tier/in",
                                            "tier/out", "wide", "wide/in"};

struct Totals {
  Tally library[NUM_PREDS][NUM_FAMILIES];
  Tally reference[NUM_PREDS][NUM_FAMILIES];
  Tally unguarded[NUM_PREDS][NUM_FAMILIES];
  long routes[NUM_PREDS][NUM_ROUTES] = {};
  // Calls the library's first test did not return although the 1996 code's
  // did; and how many of them the recheck then returned after all.
  long guard_rejections[NUM_PREDS] = {};
  long guard_rejections_rechecked[NUM_PREDS] = {};
  // The far-point family, per role of the far point: the cases, and those
  // on which the 1996 code returned a wrong result from its first filter.
  long far_point_cases[FAR_POINT_ROLES] = {};
  long far_point_filter_wrong[FAR_POINT_ROLES] = {};
  long route_violations = 0, hook_value_differences = 0;
  long sign_form_differences = 0;
  // The 1996 code inside and beyond REFERENCE_LIMITS, in the two sweeps.
  Tally reference_inside[NUM_PREDS], reference_beyond[NUM_PREDS];
  // Exception flags at the edge of the floating-point domain.
  long flag_checks[NUM_PREDS][NUM_LIBRARY_STAGES] = {};
  long flags_raised = 0;
};

struct Subjects {
  const Implementation* library;
  const Implementation* reference;
  const Implementation* unguarded;
};

// The sign-returning form of the shipped library's predicates.
int library_sign(Pred pred, const double* c) {
  switch (pred) {
    case ORIENT2D: return shewchuk_orient2d_sign(c, c + 2, c + 4);
    case ORIENT3D: return shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9);
    case INCIRCLE: return shewchuk_incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}

void print_case(Pred pred, const double* c) {
  std::printf("    %s", PRED_NAME[pred]);
  for (int i = 0; i < NUM_COORDS[pred]; i++) std::printf(" %a", c[i]);
  std::printf("\n");
}

void count(Tally& tally, double value, int exact) {
  tally.cases++;
  if (!std::isfinite(value)) {
    tally.not_finite++;
  } else if (sign_of(value) != exact) {
    tally.wrong_sign++;
  }
}

// Runs one finite case through every subject and checks the route the
// library took. `reference_tally`, if given, also counts the 1996 code's
// result there; `reference_filter_wrong`, if given, is incremented if the
// 1996 code returned a wrong result from its first test.
void run_case(const Subjects& subjects, Totals& totals, Family family, Pred pred, const double* c,
              Tally* reference_tally = nullptr, long* reference_filter_wrong = nullptr) {
  const int exact = oracle_sign(pred, c);
  const double value = subjects.library->call(pred, c);
  Tally& tally = totals.library[pred][family];
  const long wrong_before = tally.wrong();
  count(tally, value, exact);
  if (tally.wrong() != wrong_before && tally.wrong() <= 3) {
    std::printf("WRONG in %s: the library returns %a, exact sign %d\n", FAMILY_NAME[family], value,
                exact);
    print_case(pred, c);
  }
  // The sign-returning form: the exact sign, as an int.
  if (library_sign(pred, c) != exact) totals.sign_form_differences++;
  const double reference_value = subjects.reference->call(pred, c);
  count(totals.reference[pred][family], reference_value, exact);
  if (reference_tally) count(*reference_tally, reference_value, exact);
  count(totals.unguarded[pred][family], subjects.unguarded->call(pred, c), exact);

  // The route, from the test-only build.
  shewchuk_hooked_last_integer_tier = -1;
  shewchuk_hooked_last_path = -1;
  int stage = -1;
  const double hooked = staged_library_call(pred, c, &stage);
  const int path = shewchuk_hooked_last_path;
  const int tier = shewchuk_hooked_last_integer_tier;
  if (std::memcmp(&hooked, &value, sizeof value) != 0) totals.hook_value_differences++;

  const bool in_domain = in_floating_point_domain(pred, c);
  const bool floating_stage =
      stage == STAGE_B || stage == STAGE_BX || stage == STAGE_C || stage == STAGE_D;
  bool allowed = true;
  Route route = ROUTE_LEAF;
  int reference_stage = -1;
  staged_reference_call(pred, c, &reference_stage);
  if (stage == STAGE_I) {
    // The tier is the one the width and the domain select (tests/width.h):
    // a fast tier by width; the wide tier outside the domain, and inside it
    // for orient3d, incircle and insphere, behind their stage C. The integer
    // stage is asked behind the first filter; for orient2d, also behind the
    // window of the first test.
    allowed = tier != 0 && tier == expected_library_tier(pred, c) &&
              (path == SHEWCHUK_PATH_AFTER || (pred == ORIENT2D && path == SHEWCHUK_PATH_LEAF));
    route = tier != INTEGER_STAGE_WIDE_TIER ? (in_domain ? ROUTE_TIER_IN : ROUTE_TIER_OUT)
                                            : in_domain ? ROUTE_WIDE_IN : ROUTE_WIDE;
    // Inside the domain the stages of 1996 are valid, and the library's B,
    // Bx and C are the 1996 code's: the wide tier gets what they leave open,
    // which is what the 1996 code decides in its stage D, and nothing else.
    if (route == ROUTE_WIDE_IN && reference_stage != STAGE_D) allowed = false;
  } else if (path == SHEWCHUK_PATH_RECHECKED) {
    allowed = in_domain && (stage == STAGE_A || stage == STAGE_A0);
    route = ROUTE_RECHECKED;
  } else if (path == SHEWCHUK_PATH_ZERO_PRODUCTS) {
    allowed = pred == ORIENT2D && stage == STAGE_A0 && exact == 0;
    route = ROUTE_ZERO;
  } else if (floating_stage) {
    // Behind the first filter, floating-point arithmetic only inside the
    // domain. orient2d's stages B, Bx and C may also run under the window of
    // its first test (path LEAF); its stage D may not. The other three
    // predicates have no stage D.
    allowed = library_has_stage(pred, stage) &&
              (in_domain || (pred == ORIENT2D && stage != STAGE_D && path == SHEWCHUK_PATH_LEAF));
    route = ROUTE_FLOATING;
  } else {
    allowed = path == SHEWCHUK_PATH_LEAF && (stage == STAGE_A || stage == STAGE_A0);
    route = ROUTE_LEAF;
  }
  if (!allowed) {
    if (totals.route_violations++ < 5) {
      std::printf("ROUTE NOT ALLOWED in %s: stage %d, path %d, tier %d, in the floating-point "
                  "domain: %d\n",
                  FAMILY_NAME[family], stage, path, tier, in_domain);
      print_case(pred, c);
    }
  }
  totals.routes[pred][route]++;

  // The guard at work: the 1996 code returned from its first test (stage A0
  // or A), the library did not return from its own.
  if ((reference_stage == STAGE_A0 || reference_stage == STAGE_A) && route != ROUTE_LEAF &&
      route != ROUTE_ZERO) {
    totals.guard_rejections[pred]++;
    if (route == ROUTE_RECHECKED) totals.guard_rejections_rechecked[pred]++;
  }
  if (reference_filter_wrong && (reference_stage == STAGE_A0 || reference_stage == STAGE_A) &&
      (!std::isfinite(reference_value) || sign_of(reference_value) != exact)) {
    ++*reference_filter_wrong;
  }
}

// ---------------------------------------------------------------------------
// The families
// ---------------------------------------------------------------------------

// Rescales a case by 2^k if that is exact; false if it is not.
bool rescale(const Case& one, int k, double* scaled) {
  if (one.max_exponent + k > 1023 || one.low_exponent + k < -1074) return false;
  for (int i = 0; i < NUM_COORDS[one.pred]; i++) scaled[i] = std::ldexp(one.coords[i], k);
  return true;
}

// Upper and lower sweep: every target exponent T, on one case in `stride`
// (rotating, so that over the sweep every case is used at many exponents).
void sweeps(const Subjects& subjects, Totals& totals, const std::vector<Case>& cases, int stride) {
  double scaled[MAX_COORDS];
  for (int t = PAPER_MAX_EXPONENT; t <= 1023; t++) {
    for (std::size_t i = static_cast<std::size_t>(t) % stride; i < cases.size(); i += stride) {
      if (rescale(cases[i], t - cases[i].max_exponent, scaled)) {
        const Pred pred = cases[i].pred;
        run_case(subjects, totals, UPPER, pred, scaled,
                 t <= REFERENCE_LIMITS[pred].max_exponent ? &totals.reference_inside[pred]
                                                          : &totals.reference_beyond[pred]);
      }
    }
  }
  for (int t = -150; t >= -1074; t--) {
    for (std::size_t i = static_cast<std::size_t>(-t) % stride; i < cases.size(); i += stride) {
      if (rescale(cases[i], t - cases[i].low_exponent, scaled)) {
        const Pred pred = cases[i].pred;
        run_case(subjects, totals, LOWER, pred, scaled,
                 t >= REFERENCE_LIMITS[pred].low_exponent ? &totals.reference_inside[pred]
                                                          : &totals.reference_beyond[pred]);
      }
    }
  }
  // Just inside the lower edge of the floating-point domain: every case,
  // with its lowest set bit at the lowest admitted exponent and a few above.
  for (const Case& one : cases) {
    const int lowest_grid = -((-FLOATING_POINT_MIN_GRID) / DEGREE[one.pred]);
    for (int t = lowest_grid; t < lowest_grid + 4; t++) {
      if (rescale(one, t - one.low_exponent, scaled)) {
        run_case(subjects, totals, LOWER, one.pred, scaled);
      }
    }
  }
}

// orient2d and orient3d are homogeneous in each axis separately: multiplying
// all x coordinates by 2^kx and all y coordinates by 2^ky multiplies the
// determinant by 2^(kx + ky). The exponents are drawn so that the products
// of two differences underflow, or overflow, while the determinant itself
// could be an ordinary number.
void axes(const Subjects& subjects, Totals& totals, const std::vector<Case>& cases, Rng& r,
          long per_case) {
  for (const Case& one : cases) {
    if (one.pred != ORIENT2D && one.pred != ORIENT3D) continue;
    const int dimension = DIMENSION[one.pred], points = NUM_POINTS[one.pred];
    // The exponents each axis can be shifted by, exactly.
    int lowest_shift[3], highest_shift[3];
    bool usable = true;
    for (int axis = 0; axis < dimension; axis++) {
      double column[5];
      for (int point = 0; point < points; point++) column[point] = one.coords[point * dimension + axis];
      const Extent extent = extent_of(column, points);
      if (extent.all_zero) {
        lowest_shift[axis] = highest_shift[axis] = 0;
        continue;
      }
      lowest_shift[axis] = -1074 - extent.lowest;
      highest_shift[axis] = 1024 - extent.highest;
      usable = usable && lowest_shift[axis] <= highest_shift[axis];
    }
    if (!usable) continue;
    for (long n = 0; n < per_case; n++) {
      double scaled[MAX_COORDS];
      for (int axis = 0; axis < dimension; axis++) {
        // Mostly at or near one end of what the axis allows.
        int k;
        switch (r.below(5)) {
          case 0: k = lowest_shift[axis]; break;
          case 1: k = highest_shift[axis]; break;
          case 2: k = lowest_shift[axis] + r.range(0, 600); break;
          case 3: k = highest_shift[axis] - r.range(0, 600); break;
          default: k = r.range(lowest_shift[axis], highest_shift[axis]); break;
        }
        k = std::max(lowest_shift[axis], std::min(highest_shift[axis], k));
        for (int point = 0; point < points; point++) {
          const int i = point * dimension + axis;
          scaled[i] = std::ldexp(one.coords[i], k);
        }
      }
      run_case(subjects, totals, AXES, one.pred, scaled);
    }
  }
}

// Small integers times powers of two from a short list of exponents. With so
// few distinct magnitudes the terms of the determinant cancel exactly all
// the time, and the list is chosen around the exponents at which a product
// of two, three, four or five coordinates crosses the subnormal threshold or
// the overflow threshold.
void spikes(const Subjects& subjects, Totals& totals, Rng& r, long per_predicate) {
  const int exponents[] = {-1074, -1073, -1022, -900, -720, -540, -537, -360, -358, -270,
                           -268,  -215,  -214,  -100, 0,    1,    100,  203,  204,  254,
                           255,   340,   341,   511,  512,  700,  1000, 1021};
  const int num_exponents = sizeof exponents / sizeof exponents[0];
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    for (long n = 0; n < per_predicate; n++) {
      // A few exponents per case, so that coordinates share magnitudes.
      int chosen[3];
      for (int& e : chosen) e = exponents[r.below(num_exponents)];
      const int used = r.range(1, 3);
      double c[MAX_COORDS];
      for (int i = 0; i < NUM_COORDS[p]; i++) {
        const int m = r.range(-3, 3);
        c[i] = std::ldexp(static_cast<double>(m), chosen[r.below(used)]);
        // Zeros of both signs.
        if (m == 0 && r.coin()) c[i] = -0.0;
      }
      run_case(subjects, totals, SPIKES, pred, c);
    }
  }
}

// insphere, with one of a, b, c, d far from the other four points: the case
// in which one lifted coordinate alone tells the guard of the first filter
// how large the differences are (filter_guard.h, holds_for_squares()).
//
// The x and y coordinates are integers of at most three bits times 2^X and
// 2^Y with X + Y from -1080 to -1077, so that the product of an x and a y
// difference, of which the 2x2 minors are made, is rounded to a multiple of
// 2^-1074: by up to a half of what it is. The z coordinates are such
// integers times 2^Z, 0 <= Z <= 30, except that of the far point, which is
// 2^230 to 2^420 times as large. The lifted coordinate of the far point,
// about the square of that z, multiplies a 3x3 minor of the other three
// points: the rounding of the 2x2 minors decides the sign of the largest
// term of the determinant, and the error bound, which knows nothing of that
// rounding, is far below the term. So the first filter certifies wrong
// signs. On many of them its error bound is above the floor of the guard
// and above what the guard asks for differences as small as those of the
// three near points: only the lifted coordinate of the far point is too
// large for it. A guard that does not get that one coordinate lets those
// wrong signs through: with each of the four withheld in turn, the library
// returns wrong signs on 105 to 111 of the 2000 cases of that role in the
// quick tier and on none of another role (docs/testing.md). Every case is
// outside the floating-point domain, so nothing behind the guard returns
// the estimate after all.
void far_point(const Subjects& subjects, Totals& totals, long per_role) {
  // A stream of its own: the other families draw what they drew without
  // this one.
  Rng r(0xfa4);
  for (long n = 0; n < per_role; n++) {
    for (int role = 0; role < FAR_POINT_ROLES; role++) {
      const int x_exponent = -r.range(520, 550);
      const int y_exponent = -r.range(1077, 1080) - x_exponent;
      const int z_exponent = r.range(0, 30);
      const int far_exponent = z_exponent + r.range(230, 420);
      double c[MAX_COORDS];
      for (int point = 0; point < NUM_POINTS[INSPHERE]; point++) {
        c[3 * point + 0] = std::ldexp(static_cast<double>(r.range(-7, 7)), x_exponent);
        c[3 * point + 1] = std::ldexp(static_cast<double>(r.range(-7, 7)), y_exponent);
        c[3 * point + 2] = std::ldexp(static_cast<double>(r.range(-7, 7)), z_exponent);
      }
      const int magnitude = r.range(1, 7);
      c[3 * role + 2] =
          std::ldexp(static_cast<double>(r.coin() ? magnitude : -magnitude), far_exponent);
      totals.far_point_cases[role]++;
      run_case(subjects, totals, FAR_POINT, INSPHERE, c, nullptr,
               &totals.far_point_filter_wrong[role]);
    }
  }
}

// Every coordinate is a subnormal number or zero: all products of two
// differences are zero in floating point.
void subnormals(const Subjects& subjects, Totals& totals, Rng& r, long per_predicate) {
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    for (long n = 0; n < per_predicate; n++) {
      const int bits = r.range(1, 52);
      double c[MAX_COORDS];
      for (int i = 0; i < NUM_COORDS[p]; i++) {
        const std::uint64_t magnitude = r.u64() >> (64 - bits);
        const double x = std::ldexp(static_cast<double>(magnitude), -1074);
        c[i] = r.below(8) == 0 ? 0.0 : r.coin() ? x : -x;
      }
      // Half the time make the configuration degenerate: one point repeats
      // another one, or lies between two others.
      if (r.coin()) {
        const int dimension = DIMENSION[p];
        const int from = r.below(NUM_POINTS[p] - 1), to = NUM_POINTS[p] - 1;
        for (int axis = 0; axis < dimension; axis++) c[to * dimension + axis] = c[from * dimension + axis];
        if (r.coin()) c[to * dimension] = c[((from + 1) % to) * dimension];
      }
      run_case(subjects, totals, SUBNORMAL, pred, c);
    }
  }
}

// Every coordinate has its own exponent from the whole format (huge next to
// tiny), short or full significands, and coordinates repeated between points
// so that differences vanish and terms cancel.
void full_range(const Subjects& subjects, Totals& totals, Rng& r, long per_predicate) {
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    for (long n = 0; n < per_predicate; n++) {
      double c[MAX_COORDS];
      const int style = static_cast<int>(r.below(4));
      for (int i = 0; i < NUM_COORDS[p]; i++) {
        int e;
        switch (style) {
          case 0: e = r.range(-1022, 1023); break;                     // anywhere
          case 1: e = r.coin() ? r.range(900, 1023) : r.range(-1022, -900); break;  // both ends
          case 2: e = r.range(-1022, -400); break;                     // tiny, far apart
          default: e = r.range(300, 1023); break;                      // huge, far apart
        }
        c[i] = r.coin() ? r.with_exponent(e) : r.with_exponent_short(e, r.range(1, 8));
        if (r.below(10) == 0) c[i] = 0.0;
      }
      const int repeats = r.range(0, NUM_COORDS[p] / 2);
      for (int k = 0; k < repeats; k++) {
        // The coordinate that is copied is drawn before the one it is copied
        // to (the order an assignment with a draw on each side has since
        // C++17), in two statements.
        const std::uint64_t from = r.below(NUM_COORDS[p]);
        const std::uint64_t to = r.below(NUM_COORDS[p]);
        c[to] = c[from];
      }
      run_case(subjects, totals, FULL_RANGE, pred, c);
    }
  }
}

// ---------------------------------------------------------------------------
// The sliver: wider than the fast tiers, inside the floating-point domain
// ---------------------------------------------------------------------------

// The limbs per coordinate difference of the wide tier at a width
// (src/integer_stage.h, limbs_for_width(), stated again here).
int limbs_at(int width) { return (width + 3 + 63) / 64; }
const int MAX_SLIVER_LIMBS = 11;  // orient2d: up to 659 bits

// The widest width of the floating-point domain of each predicate: the
// largest exponent 201 and the lowest set bit at 2^-457, 2^-304, 2^-228 and
// 2^-182 (tests/width.h), so 202 + 457 and so on.
const int WIDEST_WIDTH[NUM_PREDS] = {659, 506, 430, 384};
// The widths of the edge family that are counted one by one: the widest and
// the two below it.
const int EDGE_WIDTHS = 3;

struct SliverTotals {
  long cases[NUM_PREDS] = {};
  long outside_domain = 0, narrow = 0;
  long wrong = 0, stage_differences = 0, value_differences = 0, tier_differences = 0;
  long hook_value_differences = 0, sign_form_differences = 0;
  // Cases on which the value of the 1996 code has not the oracle's sign, or
  // is not finite: the witness is wrong.
  long witness_wrong = 0;
  // Cases by the stage that decided them in the library and by the limbs of
  // their width.
  long decided[NUM_PREDS][NUM_LIBRARY_STAGES][MAX_SLIVER_LIMBS + 1] = {};
  // The edge family: the cases it generated outside the floating-point
  // domain, and its cases at the widest width of the domain and at the two
  // widths below it (index 0: the widest), all and those that the last stage
  // decided: the wide tier, and for orient2d its stage D.
  long edge_outside_domain = 0;
  long wider_than_the_domain = 0;  // cases inside the domain above WIDEST_WIDTH: there are none
  long edge_cases[NUM_PREDS][EDGE_WIDTHS] = {};
  long edge_last_stage[NUM_PREDS][EDGE_WIDTHS] = {};
};

// The low exponent band of the corpus's "wide_span" families starts 122
// binades below 1 and the high one is [147, 165]; the "widest_span" families
// have the high band at [190, 197] and the low band as far down as the
// floating-point domain of the predicate admits (tests/generators.cpp). Here
// the high band is that of the widest families and the low band starts
// `low_min` binades below 1, for low_min from that of the widest families
// down in steps of ten for as long as a case with values of both bands is
// more than 317 bits wide (190 + low_min + 53 > 317).
const int WIDEST_LOW_MIN[NUM_PREDS] = {396, 243, 167, 121};

// The edge family. The families above stop short of the edge of the domain:
// their widest cases are 654, 501, 422 and 376 bits wide where the domains
// admit 659, 506, 430 and 384, because the bands leave room for what the
// configurations and the perturbations do to an exponent. For insphere that
// changes what runs: its widths up to 381 bits take six limbs per
// coordinate difference in the wide tier, and the last three widths of its
// domain, 382, 383 and 384, take seven; no case above has them. For
// orient2d, orient3d and incircle it does not (501 bits take the eight
// limbs that 506 take, and 422 the seven of 430), but the widest cases that
// the domain admits are the ones nearest to underflow and to overflow, and
// the proof of the domain is about them. So every predicate has the same
// five families once more with the bands at the edge itself: exponents 199
// to 201, the largest that the domain admits, and the three exponents at
// which a full significand has its lowest bit at the lowest admitted
// position or one of the two above it: -405 to -403 for orient2d (2^-457 to
// 2^-455), -252 to -250 for orient3d (2^-304 to 2^-302), -176 to -174 for
// incircle (2^-228 to 2^-226), -130 to -128 for insphere (2^-182 to
// 2^-180). A case with a value of each band is up to the widest width of
// the domain, less the trailing zeros of its lowest value. There is no room
// here: a perturbation that carries a value into the next binade leaves the
// domain, and such a case is counted and not used.
constexpr int EDGE_LOW_MAX[NUM_PREDS] = {405, 252, 176, 130};
static_assert(EDGE_LOW_MAX[ORIENT2D] == 457 - 52 && EDGE_LOW_MAX[ORIENT3D] == 304 - 52 &&
                  EDGE_LOW_MAX[INCIRCLE] == 228 - 52 && EDGE_LOW_MAX[INSPHERE] == 182 - 52,
              "the lowest exponent of a full significand inside each floating-point domain");
const int EDGE_HIGH_MAX = 201;
// The edge family has this many times the cases per generator of each of
// the other steps: about three in five of its cases have one of the three
// widths, and stage B decides about one in forty of those.
const long EDGE_CASES_FACTOR = 16;

struct SliverBands {
  std::string name;
  int low_min, low_max, high_min, high_max;
  bool edge;
};

void sliver(const Subjects& subjects, SliverTotals& totals, long per_generator) {
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    std::vector<SliverBands> steps;
    for (int low_min = WIDEST_LOW_MIN[p]; low_min >= 75; low_min -= 10) {
      steps.push_back({"sliver_" + std::to_string(low_min), low_min, low_min + 5, 190, 197, false});
    }
    steps.push_back({"sliver_edge", EDGE_LOW_MAX[p] - 2, EDGE_LOW_MAX[p], EDGE_HIGH_MAX - 2,
                     EDGE_HIGH_MAX, true});
    for (const SliverBands& step : steps) {
      const std::vector<Generator> generators = span_generators(
          pred, step.name, step.low_min, step.low_max, step.high_min, step.high_max);
      const long count = step.edge ? EDGE_CASES_FACTOR * per_generator : per_generator;
      for (const Generator& generator : generators) {
        Hash64 seed;
        for (char ch : generator.name) seed.add(static_cast<unsigned char>(ch));
        Rng rng(seed.value());
        for (long n = 0; n < count; n++) {
          double c[MAX_COORDS];
          generator.fn(rng, c);
          if (!in_floating_point_domain(pred, c)) {
            (step.edge ? totals.edge_outside_domain : totals.outside_domain)++;
            continue;
          }
          const int width = width_of(c, NUM_COORDS[p]);
          if (width <= INTEGER_STAGE_MAX_WIDTH) {
            // Values of one band only (a degenerate configuration may have
            // them): a case for a fast tier, which the corpus has.
            totals.narrow++;
            continue;
          }
          totals.cases[p]++;
          if (width > WIDEST_WIDTH[p]) totals.wider_than_the_domain++;
          const int exact = oracle_sign(pred, c);
          const double value = subjects.library->call(pred, c);
          if (!std::isfinite(value) || sign_of(value) != exact) {
            if (totals.wrong++ < 3) {
              std::printf("WRONG in the sliver: the library returns %a, exact sign %d\n", value,
                          exact);
              print_case(pred, c);
            }
          }
          if (library_sign(pred, c) != exact) totals.sign_form_differences++;
          int reference_stage = -1;
          const double reference_value = staged_reference_call(pred, c, &reference_stage);
          // The witness itself: inside the floating-point domain the 1996
          // code is exact in every one of its stages, its stage D included,
          // which the library has not for three of the predicates and which
          // the checksums of the benchmark's sliver rows rely on
          // (docs/proofs/input-domain.md, section 5).
          if (!std::isfinite(reference_value) || sign_of(reference_value) != exact) {
            if (totals.witness_wrong++ < 3) {
              std::printf("THE WITNESS IS WRONG in the sliver: the 1996 code returns %a from its "
                          "stage %d, exact sign %d (width %d)\n",
                          reference_value, reference_stage, exact, width);
              print_case(pred, c);
            }
          }
          shewchuk_hooked_last_integer_tier = -1;
          shewchuk_hooked_last_path = -1;
          int stage = -1;
          const double hooked = staged_library_call(pred, c, &stage);
          const int tier = shewchuk_hooked_last_integer_tier;
          if (std::memcmp(&hooked, &value, sizeof value) != 0) totals.hook_value_differences++;
          // The stage: the 1996 code's, or the integer stage where the
          // library has not that one.
          const int expected_stage = expected_library_stage(pred, reference_stage, width);
          if (stage != expected_stage) {
            if (totals.stage_differences++ < 3) {
              std::printf("WRONG STAGE in the sliver: decided by stage %d, expected %d (the "
                          "reference: %d; width %d)\n",
                          stage, expected_stage, reference_stage, width);
              print_case(pred, c);
            }
            continue;
          }
          // The value: the 1996 code's where a stage of 1996 decides, the
          // sign where the integer stage does, and then in its wide tier.
          const double contract =
              stage == STAGE_I ? static_cast<double>(exact) : reference_value;
          if (std::memcmp(&value, &contract, sizeof value) != 0) {
            if (totals.value_differences++ < 3) {
              std::printf("WRONG VALUE in the sliver: the library returns %a from stage %d, the "
                          "contract says %a\n",
                          value, stage, contract);
              print_case(pred, c);
            }
          }
          if (stage == STAGE_I && (tier != INTEGER_STAGE_WIDE_TIER ||
                                   tier != expected_library_tier(pred, c) ||
                                   shewchuk_hooked_last_path != SHEWCHUK_PATH_AFTER)) {
            totals.tier_differences++;
          }
          const int limbs = limbs_at(width);
          if (stage >= 0 && stage < NUM_LIBRARY_STAGES && limbs <= MAX_SLIVER_LIMBS) {
            totals.decided[p][stage][limbs]++;
          }
          const int below_widest = WIDEST_WIDTH[p] - width;
          if (step.edge && below_widest >= 0 && below_widest < EDGE_WIDTHS) {
            totals.edge_cases[p][below_widest]++;
            if (stage == (p == ORIENT2D ? STAGE_D : STAGE_I)) {
              totals.edge_last_stage[p][below_widest]++;
            }
          }
        }
      }
    }
  }
}

// What the sliver family must have reached, and what it must not have seen.
void check_sliver(const SliverTotals& totals) {
  std::printf("\nthe sliver (inside the floating-point domain, more than %d bits wide): cases by "
              "the stage that decided them and by the limbs of their width\n",
              INTEGER_STAGE_MAX_WIDTH);
  // The limbs that the domain of each predicate admits: those of its widest
  // width, 659, 506, 430 and 384 bits. (384 bits are seven limbs: six hold
  // 381.)
  const int widest_limbs[NUM_PREDS] = {11, 8, 7, 7};
  for (int p = 0; p < NUM_PREDS; p++) {
    CHECK(widest_limbs[p] == limbs_at(WIDEST_WIDTH[p]));
    std::printf("%-9s %7ld cases\n", PRED_NAME[p], totals.cases[p]);
    CHECK(totals.cases[p] >= 2000);
    for (int stage = STAGE_B; stage < NUM_LIBRARY_STAGES; stage++) {
      // Whether the library has this way of deciding a call of the sliver:
      // stages B, Bx and C; stage D for orient2d and the wide tier for the
      // other three.
      const bool has = stage == STAGE_I ? p != ORIENT2D
                                        : library_has_stage(static_cast<Pred>(p), stage);
      if (has) {
        std::printf("  %-4s", stage == STAGE_I ? "wide" : STAGE_NAME[stage]);
        for (int limbs = 6; limbs <= widest_limbs[p]; limbs++) {
          std::printf("  %d limbs: %6ld", limbs, totals.decided[p][stage][limbs]);
        }
        std::printf("\n");
      }
      for (int limbs = 6; limbs <= MAX_SLIVER_LIMBS; limbs++) {
        const long count = totals.decided[p][stage][limbs];
        const bool exists = has && limbs <= widest_limbs[p];
        if (!exists) {
          CHECK(count == 0);
        } else if (p != ORIENT2D || stage == STAGE_D) {
          // Every stage behind the first filter, and the wide tier, at every
          // number of limbs. (orient2d is the control: its stages B, Bx and C
          // stand in front of the integer stage and are the corpus's
          // business; its stage D is what its sliver ends in.)
          CHECK(count >= 50);
        }
      }
    }
    // The edge family: cases at the widest width of the domain and at the
    // two below it, and the last stage (the wide tier; stage D of orient2d)
    // deciding at each of the three.
    {
      std::printf("  at the edge:");
      for (int below = EDGE_WIDTHS - 1; below >= 0; below--) {
        std::printf("  %d bits: %ld cases, %ld in %s%s", WIDEST_WIDTH[p] - below,
                    totals.edge_cases[p][below], totals.edge_last_stage[p][below],
                    p == ORIENT2D ? "stage D" : "the wide tier", below == 0 ? "\n" : ";");
        CHECK(totals.edge_cases[p][below] >= 200);
        CHECK(totals.edge_last_stage[p][below] >= 50);
      }
    }
  }
  std::printf("  %ld generated cases were outside the floating-point domain and %ld were not "
              "wider than %d bits: not used; of the edge family, where a perturbation can leave "
              "the domain, %ld more were outside it\n",
              totals.outside_domain, totals.narrow, INTEGER_STAGE_MAX_WIDTH,
              totals.edge_outside_domain);
  if (totals.wrong + totals.stage_differences + totals.value_differences +
          totals.tier_differences + totals.hook_value_differences + totals.sign_form_differences +
          totals.witness_wrong !=
      0) {
    std::printf("  the sliver: %ld wrong results, %ld wrong stages, %ld wrong values, %ld wrong "
                "tiers or paths, %ld values that differ between the library and its test-only "
                "build, %ld wrong results of the sign-returning form, %ld wrong results of the "
                "1996 code\n",
                totals.wrong, totals.stage_differences, totals.value_differences,
                totals.tier_differences, totals.hook_value_differences,
                totals.sign_form_differences, totals.witness_wrong);
  }
  CHECK(totals.witness_wrong == 0);
  CHECK(totals.wrong == 0);
  CHECK(totals.stage_differences == 0);
  CHECK(totals.value_differences == 0);
  CHECK(totals.tier_differences == 0);
  CHECK(totals.hook_value_differences == 0);
  CHECK(totals.sign_form_differences == 0);
  CHECK(totals.outside_domain == 0);
  CHECK(totals.wider_than_the_domain == 0);
}

// ---------------------------------------------------------------------------
// No underflow or overflow inside the floating-point domain
// ---------------------------------------------------------------------------

// The underflow and the overflow flag of the target, or 0 where it has no
// such flags: WebAssembly has no floating-point exception flags, and its
// <cfenv> has no name for them. There no call can raise one, the check
// below cannot fail, and the test says that it was not made.
#if defined(FE_UNDERFLOW) && defined(FE_OVERFLOW)
const int RANGE_FLAGS = FE_UNDERFLOW | FE_OVERFLOW;
#else
const int RANGE_FLAGS = 0;
#endif

// Calls the test-only build and reports whether the underflow or the
// overflow exception flag was raised during the call.
bool raises_flags(Pred pred, const double* c, int* stage) {
  std::feclearexcept(RANGE_FLAGS);
  staged_library_call(pred, c, stage);
  return std::fetestexcept(RANGE_FLAGS) != 0;
}

// The slice rescaled to the four corners of the floating-point domain: the
// largest coordinate at the largest exponent the domain admits, or the
// lowest set bit at the lowest grid it admits. Every call that a
// floating-point stage decides must leave both flags clear, and so must
// every call that passes stages B and C and is decided by the wide tier
// behind them. (The integer stage performs no floating-point operation; a
// call that a fast tier decides says nothing here.)
void flags_at_the_edge(Totals& totals, const std::vector<Case>& cases) {
  for (const Case& one : cases) {
    // ceil(FLOATING_POINT_MIN_GRID / degree): the lowest admitted exponent of
    // the lowest set bit.
    const int lowest_grid = -((-FLOATING_POINT_MIN_GRID) / DEGREE[one.pred]);
    for (const int k : {FLOATING_POINT_MAX_EXPONENT - one.max_exponent,
                        lowest_grid - one.low_exponent}) {
      double scaled[MAX_COORDS];
      if (!rescale(one, k, scaled) || !in_floating_point_domain(one.pred, scaled)) continue;
      int stage = -1;
      shewchuk_hooked_last_integer_tier = -1;
      const bool raised = raises_flags(one.pred, scaled, &stage);
      // A call that the wide tier decides inside the domain has gone through
      // the floating-point stages B and C first: it counts, at the index of
      // the integer stage. A call that a fast tier decides has run the first
      // filter only.
      if (stage < 0 || stage >= NUM_LIBRARY_STAGES ||
          (stage == STAGE_I && shewchuk_hooked_last_integer_tier != INTEGER_STAGE_WIDE_TIER)) {
        continue;
      }
      totals.flag_checks[one.pred][stage]++;
      if (raised) {
        if (totals.flags_raised++ < 5) {
          std::printf("EXCEPTION FLAG raised inside the floating-point domain, stage %s\n",
                      STAGE_NAME[stage]);
          print_case(one.pred, scaled);
        }
      }
    }
  }
}

// The same check must be able to fail: far outside the domain the unguarded
// floating-point stages do underflow and overflow, and the flags say so.
long flags_outside(const Subjects& subjects, const std::vector<Case>& cases) {
  long raised = 0;
  for (const Case& one : cases) {
    for (const int k : {1000 - one.max_exponent, -1000 - one.low_exponent}) {
      double scaled[MAX_COORDS];
      if (!rescale(one, k, scaled)) continue;
      std::feclearexcept(RANGE_FLAGS);
      subjects.unguarded->call(one.pred, scaled);
      if (std::fetestexcept(RANGE_FLAGS) != 0) raised++;
    }
  }
  return raised;
}

// ---------------------------------------------------------------------------
// The reported wrong sign, and non-finite input
// ---------------------------------------------------------------------------

double from_bits(std::uint64_t bits) {
  double x;
  std::memcpy(&x, &bits, sizeof x);
  return x;
}

// An insphere call for which the 1996 code returns a positive value while
// the determinant is negative: its first filter certifies a determinant
// computed from products that underflowed.
void reproducer(const Subjects& subjects) {
  const std::uint64_t bits[15] = {
      0xb0cb68a751ddc700, 0x32efffffffffffff, 0xa730000000000000, 0xb0cb68a751ddc701,
      0xa730000000000000, 0x32efffffffffffff, 0xa730000000000000, 0xb2efffffffffffff,
      0x30cb68a751ddc700, 0xb0cb68a751ddc700, 0x2730000000000000, 0xb2efffffffffffff,
      0x2730000000000000, 0x32efffffffffffff, 0xb0cb68a751ddc700};
  double c[15];
  for (int i = 0; i < 15; i++) c[i] = from_bits(bits[i]);
  const int exact = oracle_sign(INSPHERE, c);
  const double reference = subjects.reference->call(INSPHERE, c);
  const double unguarded = subjects.unguarded->call(INSPHERE, c);
  const double library = subjects.library->call(INSPHERE, c);
  std::printf("reported insphere case: exact sign %d, 1996 code %a, library without guard %a, "
              "library %a\n",
              exact, reference, unguarded, library);
  CHECK(exact == -1);
  CHECK(reference > 0.0);  // the opposite sign, silently
  CHECK(unguarded > 0.0);
  CHECK(library < 0.0);
}

void non_finite(const Subjects& subjects, const std::vector<Case>& cases) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double infinity = std::numeric_limits<double>::infinity();
  long calls[NUM_PREDS] = {}, not_nan = 0, wrong_path = 0, not_flagged = 0;
  auto check = [&](Pred pred, const double* c) {
    calls[pred]++;
    if (!std::isnan(subjects.library->call(pred, c))) {
      if (not_nan++ < 5) {
        std::printf("NOT NaN for a non-finite coordinate: %a\n", subjects.library->call(pred, c));
        print_case(pred, c);
      }
    }
    int stage = -1;
    shewchuk_hooked_last_path = -1;
    if (!std::isnan(staged_library_call(pred, c, &stage))) not_nan++;
    if (shewchuk_hooked_last_path != SHEWCHUK_PATH_NOT_FINITE) wrong_path++;
    // The sign-returning form: never a sign, in particular never 0.
    if (library_sign(pred, c) != SHEWCHUK_SIGN_NOT_FINITE) not_flagged++;
  };
  Rng r(0x1f);
  for (const Case& one : cases) {
    // One coordinate replaced, at every position; the case at its own scale
    // and at the two ends of the format.
    for (int i = 0; i < NUM_COORDS[one.pred]; i++) {
      for (const int k : {0, 1000 - one.max_exponent, -1000 - one.low_exponent}) {
        double c[MAX_COORDS];
        if (!rescale(one, k, c)) continue;
        for (const double special : {nan, -nan, infinity, -infinity}) {
          const double saved = c[i];
          c[i] = special;
          check(one.pred, c);
          c[i] = saved;
        }
        if (k != 0) continue;
        // Several coordinates replaced, including all of them.
        for (int j = 0; j < NUM_COORDS[one.pred]; j++) {
          if (r.below(3) == 0) c[j] = r.coin() ? nan : r.coin() ? infinity : -infinity;
        }
        c[i] = r.coin() ? nan : infinity;
        check(one.pred, c);
      }
    }
  }
  for (int p = 0; p < NUM_PREDS; p++) {
    double c[MAX_COORDS];
    for (const double special : {nan, infinity, -infinity}) {
      for (int i = 0; i < NUM_COORDS[p]; i++) c[i] = special;
      check(static_cast<Pred>(p), c);
    }
    std::printf("%-8s %ld calls with a coordinate that is not finite\n", PRED_NAME[p], calls[p]);
    CHECK(calls[p] > 5000);
  }
  if (not_nan) std::printf("%ld calls with a non-finite coordinate did not return NaN\n", not_nan);
  CHECK(not_nan == 0);
  CHECK(wrong_path == 0);
  if (not_flagged) {
    std::printf("%ld calls with a non-finite coordinate: the sign-returning form did not return "
                "SHEWCHUK_SIGN_NOT_FINITE\n",
                not_flagged);
  }
  CHECK(not_flagged == 0);
}

// ---------------------------------------------------------------------------
// --sweep: the two sweeps for any implementation of the table, printed
// ---------------------------------------------------------------------------

struct Outcome {
  long cases = 0;
  long wrong_sign = 0;  // finite result with the wrong sign
  long not_finite = 0;  // NaN or infinity
  long wrong() const { return wrong_sign + not_finite; }
  // The first case with a wrong result, as called, and what was returned.
  double first_wrong[MAX_COORDS] = {};
  double first_wrong_value = 0;
};

// Rescales every case of `pred` so that its largest exponent (upper) or the
// exponent of its lowest set bit (lower) is t, and judges the results (what
// an implementation declares about its own conventions is honoured, judge.h).
Outcome run_sweep_step(const Implementation& implementation, const std::vector<Case>& cases,
                       Pred pred, bool upper, int t) {
  Outcome outcome;
  for (const Case& one : cases) {
    if (one.pred != pred) continue;
    double scaled[MAX_COORDS];
    if (!rescale(one, t - (upper ? one.max_exponent : one.low_exponent), scaled)) continue;
    const double value = implementation.call(pred, scaled);
    const Verdict verdict =
        judge(implementation, pred, scaled, value, oracle_sign(pred, scaled)).verdict;
    if (verdict == Verdict::UNDEFINED || verdict == Verdict::OUTSIDE_PRECONDITION) continue;
    outcome.cases++;
    if (verdict == Verdict::WRONG && outcome.wrong() == 0) {
      std::copy(scaled, scaled + NUM_COORDS[pred], outcome.first_wrong);
      outcome.first_wrong_value = value;
    }
    if (!std::isfinite(value)) {
      outcome.not_finite++;
    } else if (verdict == Verdict::WRONG) {
      outcome.wrong_sign++;
    }
  }
  return outcome;
}

// Prints, once per direction, the first wrong result of a sweep as a
// reproducer: the coordinates as hexadecimal floats.
void print_first_wrong(Pred pred, const Outcome& o, bool* printed) {
  if (*printed || o.wrong() == 0) return;
  *printed = true;
  std::printf("    first wrong result: returned %a, exact sign %d, for %s", o.first_wrong_value,
              oracle_sign(pred, o.first_wrong), PRED_NAME[pred]);
  for (int i = 0; i < NUM_COORDS[pred]; i++) std::printf(" %a", o.first_wrong[i]);
  std::printf("\n");
}

void print_sweep(const Implementation& implementation, const std::vector<Case>& cases, int step) {
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    bool printed_upper = false, printed_lower = false;
    std::printf("%s, largest coordinate exponent T: cases, wrong sign, not finite\n",
                PRED_NAME[p]);
    for (int t = 150; t <= 1023; t += step) {
      const Outcome o = run_sweep_step(implementation, cases, pred, true, t);
      if (o.wrong() || t % 50 == 0) {
        std::printf("  T=%5d %6ld %6ld %6ld\n", t, o.cases, o.wrong_sign, o.not_finite);
      }
      print_first_wrong(pred, o, &printed_upper);
    }
    std::printf("%s, lowest set bit exponent T: cases, wrong sign, not finite\n", PRED_NAME[p]);
    for (int t = -150; t >= -1074; t -= step) {
      const Outcome o = run_sweep_step(implementation, cases, pred, false, t);
      if (o.wrong() || t % 50 == 0) {
        std::printf("  T=%5d %6ld %6ld %6ld\n", t, o.cases, o.wrong_sign, o.not_finite);
      }
      print_first_wrong(pred, o, &printed_lower);
    }
  }
}

void print_tallies(const char* subject, const Tally (*tallies)[NUM_FAMILIES]) {
  std::printf("\n%s: wrong results / cases (wrong = wrong sign, or not finite)\n%-9s", subject,
              "predicate");
  for (int f = 0; f < NUM_FAMILIES; f++) std::printf(" %19s", FAMILY_NAME[f]);
  std::printf("\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    std::printf("%-9s", PRED_NAME[p]);
    for (int f = 0; f < NUM_FAMILIES; f++) {
      if (tallies[p][f].cases == 0) {
        std::printf(" %19s", "-");
      } else {
        std::printf(" %9ld / %7ld", tallies[p][f].wrong(), tallies[p][f].cases);
      }
    }
    std::printf("\n");
  }
}

}  // namespace

int main(int argc, char** argv) {
  const bool deep = argc > 1 && std::strcmp(argv[1], "deep") == 0;
  const bool sweep = argc > 1 && std::strcmp(argv[1], "--sweep") == 0;
  if (argc > 1 && !deep && !sweep) {
    std::printf("usage: test_input_domain [deep | --sweep [NAME [STEP]]]\n");
    return 2;
  }
  initialize_implementations();
  if (sweep) {
    const Implementation* swept = find_implementation(argc >= 3 ? argv[2] : "library");
    if (!swept || swept->unavailable_reason()) {
      std::printf("implementation '%s' is unknown or unavailable\n", argv[2]);
      return 2;
    }
    const int step = argc >= 4 ? std::max(1, std::atoi(argv[3])) : 1;
    print_sweep(*swept, collect_cases(), step);
    return 0;
  }
  Subjects subjects;
  subjects.library = find_implementation("library");
  subjects.reference = &reference_implementation();
  // The library without its guard and its integer stage: the floating-point
  // stages of 1996 alone.
  subjects.unguarded = find_implementation("library_expansion_only");
  const std::vector<Case> cases = collect_cases();
  std::printf("%zu corpus cases in the slice\n", cases.size());
  CHECK(cases.size() > 1000);

  static Totals totals;
  Rng r(0xd0a1);
  sweeps(subjects, totals, cases, deep ? 8 : 48);
  axes(subjects, totals, cases, r, deep ? 30 : 5);
  spikes(subjects, totals, r, deep ? 60000 : 8000);
  subnormals(subjects, totals, r, deep ? 20000 : 3000);
  full_range(subjects, totals, r, deep ? 15000 : 2000);
  far_point(subjects, totals, deep ? 10000 : 2000);
  static SliverTotals sliver_totals;
  sliver(subjects, sliver_totals, deep ? 600 : 100);

  print_tallies("the library", totals.library);
  print_tallies("the 1996 code (negative control)", totals.reference);
  print_tallies("the library without guard and integer stage (negative control)",
                totals.unguarded);

  for (int p = 0; p < NUM_PREDS; p++) {
    for (int f = 0; f < NUM_FAMILIES; f++) {
      const Tally& library = totals.library[p][f];
      if ((f == AXES && p != ORIENT2D && p != ORIENT3D) || (f == FAR_POINT && p != INSPHERE)) {
        CHECK(library.cases == 0);
        continue;
      }
      // The contract: the exact sign for every finite input.
      CHECK(library.cases >= 2000);
      CHECK(library.wrong_sign == 0);
      CHECK(library.not_finite == 0);
      // The negative control: the same inputs do make the 1996 code fail,
      // and the library's floating-point stages alone too.
      CHECK(totals.reference[p][f].wrong() > 20);
      CHECK(totals.unguarded[p][f].wrong() > 20);
    }
    // Underflow gives the 1996 code finite wrong signs, with nothing to
    // signal them; overflow gives it NaN or an infinity.
    CHECK(totals.reference[p][LOWER].wrong_sign > 0);
    CHECK(totals.reference[p][UPPER].not_finite > 0);
    // Where the 1996 code stops being exact on this slice.
    std::printf("%-9s the 1996 code in the sweeps: %ld wrong of %ld with the largest exponent up "
                "to %d and the lowest set bit from 2^%d; %ld wrong of %ld beyond\n",
                PRED_NAME[p], totals.reference_inside[p].wrong(), totals.reference_inside[p].cases,
                REFERENCE_LIMITS[p].max_exponent, REFERENCE_LIMITS[p].low_exponent,
                totals.reference_beyond[p].wrong(), totals.reference_beyond[p].cases);
    CHECK(totals.reference_inside[p].cases > 500);
    CHECK(totals.reference_inside[p].wrong() == 0);
    CHECK(totals.reference_beyond[p].wrong() > 1000);
  }

  std::printf("\nhow the library decided these calls\n%-9s", "predicate");
  for (int route = 0; route < NUM_ROUTES; route++) std::printf(" %9s", ROUTE_NAME[route]);
  std::printf("\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    std::printf("%-9s", PRED_NAME[p]);
    for (int route = 0; route < NUM_ROUTES; route++) std::printf(" %9ld", totals.routes[p][route]);
    std::printf("\n");
    // Every new route is taken, often.
    for (int route = 0; route < NUM_ROUTES; route++) {
      if ((route == ROUTE_ZERO && p != ORIENT2D) || (route == ROUTE_WIDE_IN && p == ORIENT2D)) {
        CHECK(totals.routes[p][route] == 0);
      } else {
        CHECK(totals.routes[p][route] >= 100);
      }
    }
  }
  CHECK(totals.route_violations == 0);
  check_sliver(sliver_totals);
  // The far-point family has something for the guard to stop in every role:
  // wrong results certified by the first filter of 1996, which computes the
  // estimate and the bound that the library's computes. (That the library
  // returns none of them is the check of its signs above.)
  std::printf("\ninsphere, far point: wrong results out of the first filter of the 1996 code, by "
              "the point that is far\n");
  for (int role = 0; role < FAR_POINT_ROLES; role++) {
    std::printf("  %c: %ld of %ld cases\n", "abcd"[role], totals.far_point_filter_wrong[role],
                totals.far_point_cases[role]);
    CHECK(totals.far_point_cases[role] >= 2000);
    CHECK(totals.far_point_filter_wrong[role] >= 100);
  }
  for (int p = 0; p < NUM_PREDS; p++) {
    std::printf("%-9s the 1996 code returns from its first test, the library's guard does not let "
                "it: %ld calls (%ld returned by the recheck)\n",
                PRED_NAME[p], totals.guard_rejections[p], totals.guard_rejections_rechecked[p]);
    CHECK(totals.guard_rejections[p] > 300);
  }
  if (totals.hook_value_differences) {
    std::printf("%ld values differ between the library and its test-only build\n",
                totals.hook_value_differences);
  }
  CHECK(totals.hook_value_differences == 0);
  if (totals.sign_form_differences) {
    std::printf("%ld results of the sign-returning form are not the exact sign\n",
                totals.sign_form_differences);
  }
  CHECK(totals.sign_form_differences == 0);

  flags_at_the_edge(totals, cases);
  std::printf("\ncalls at the edge of the floating-point domain decided by a floating-point "
              "stage, all without\nunderflow or overflow exception:\n%-9s", "predicate");
  for (int s = 0; s < NUM_STAGES; s++) std::printf(" %7s", STAGE_NAME[s]);
  std::printf(" %7s\n", "C, wide");
  for (int p = 0; p < NUM_PREDS; p++) {
    std::printf("%-9s", PRED_NAME[p]);
    long behind_filter = 0;
    for (int s = 0; s < NUM_LIBRARY_STAGES; s++) {
      std::printf(" %7ld", totals.flag_checks[p][s]);
      if (s >= STAGE_B) behind_filter += totals.flag_checks[p][s];
    }
    std::printf("\n");
    CHECK(totals.flag_checks[p][STAGE_A] > 100);
    CHECK(behind_filter > 20);
  }
  CHECK(totals.flags_raised == 0);
  const long outside = flags_outside(subjects, cases);
  std::printf("far outside it, the unguarded stages raised a flag in %ld calls\n", outside);
  if (RANGE_FLAGS != 0) {
    CHECK(outside > 1000);
  } else {
    // Nothing above was a check: the counts are those of calls made.
    std::printf("NOT CHECKED on this target: it has no underflow and no overflow flag, so no "
                "call can raise one, inside the domain or outside it\n");
    CHECK(outside == 0);
  }

  reproducer(subjects);
  non_finite(subjects, cases);
  return finish("input domain");
}
