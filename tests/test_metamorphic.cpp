// Metamorphic and property tests: relations between results of the
// predicates that hold exactly and need no oracle.
//
//   test_metamorphic [quick|deep] [options]
//     --cases-per-generator N   a corpus of another size instead of a tier
//     --predicate NAME          only the cases of one predicate
//     --relation NAME           only one relation (see --list)
//     --subject NAME            library (default); naive, reference and
//                               negated are the negative controls
//     --expect-violations       negative control: pass only if the subject
//                               violates what it must (see the end of this
//                               comment)
//     --count-wrong-signs       analysis, used by no registered test: ask the
//                               exact oracle for the sign of every case and
//                               print how many cases with a wrong sign had a
//                               violated relation
//     --list                    the relations
//
// The library promises the exact sign of the determinant for every finite
// input (include/shewchuk/predicates.h). So whatever is true of the signs of
// the determinants must be true of what it returns, exactly, and a single
// violation is a defect. This test checks such statements. It never computes
// a determinant: what it compares a call with is another call, or what is
// known about the input by construction.
//
// THE DETERMINANTS. Each predicate is the determinant of a matrix with one
// row per point:
//
//   orient2d(a, b, c)        rows (px, py, 1)
//   orient3d(a, b, c, d)     rows (px, py, pz, 1)
//   incircle(a, b, c, d)     rows (px, py, px^2 + py^2, 1)
//   insphere(a, b, c, d, e)  rows (px, py, pz, px^2 + py^2 + pz^2, 1)
//
// Why, from the code (src/predicates.cpp). The library evaluates, with q the
// last point, the determinant of the rows (p - q) for orient2d and orient3d
// and of the rows (p - q, |p - q|^2) for incircle and insphere, p running
// over the other points in order. Take the matrix above and subtract the last
// row from every other row: the last column becomes (0, ..., 0, 1). Where
// there is a lifted column, |p|^2 - |q|^2 = |p - q|^2 + 2 q.(p - q), so
// subtracting 2 qx times the x column, 2 qy times the y column (and 2 qz
// times the z column) from it leaves |p - q|^2 in the rows of the other
// points. Neither step changes the determinant. Expanding along the last
// column, whose only entry is the 1 in the last row and last column
// (cofactor sign +), gives exactly the determinant the library evaluates.
// (That the terms the library adds up are that determinant: orient2d is
// acx bcy - acy bcx; orient3d is the expansion along the z column; incircle
// along the lifted column; insphere is dlift abc - clift dab + blift cda -
// alift bcd, the expansion along the lifted column with cda = det(a, c, d)
// and dab = det(a, b, d).) The four fixed calls of ANCHORS below, whose signs
// the public header states in words, tie this to the documented convention.
//
// THE RELATIONS. s(...) is the sign of a predicate.
//
//   permutation     A permutation of the points permutes the rows: the sign
//                   is multiplied by the sign of the permutation, +1 for an
//                   even one and -1 for an odd one. The matrix has a row for
//                   EVERY point, so this holds for all 3!, 4!, 4! and 5!
//                   permutations, also for those that move the last point:
//                   incircle(a, b, c, d) = -incircle(d, b, c, a). The sign of
//                   a permutation is computed by counting inversions.
//   axis-exchange   A permutation of the coordinate axes permutes the
//                   coordinate columns and leaves the lifted column, which is
//                   symmetric in the coordinates, and the column of ones
//                   alone: the sign is multiplied by the sign of the
//                   permutation of the axes. Exchanging two axes flips the
//                   sign of every one of the four predicates; a cyclic shift
//                   of three axes does not.
//   negation        Negating the coordinates of some axes negates their
//                   columns and leaves the lifted column alone: the sign is
//                   multiplied by -1 for every negated axis. One axis: every
//                   predicate flips. All axes: orient2d and incircle (two
//                   axes) keep their sign, orient3d and insphere (three)
//                   flip.
//   mirror-and-swap The two together: a mirror image (one axis negated, or
//                   two axes exchanged) with two points exchanged has the
//                   sign of the original.
//   scale           Multiplying every coordinate by 2^k multiplies each
//                   coordinate column by 2^k and the lifted column by 2^2k: a
//                   positive factor, the sign is unchanged. Used only where
//                   it is exact: no coordinate overflows, none loses a bit.
//                   Every case is scaled until its largest coordinate is in
//                   the top binade (exponent 1023), until its lowest set bit
//                   is the smallest subnormal number (2^-1074), and by a
//                   random power in between.
//   axis-scale      orient2d and orient3d only (their matrices have no lifted
//                   column): each axis multiplied by its own power of two.
//   translation     Adding a vector t to every point adds t times the last
//                   column to the coordinate columns, and changes the lifted
//                   column by 2 t.p + |t|^2, a combination of the coordinate
//                   columns and the last one: the determinant is unchanged.
//                   Used only where p + t is a double for every point p, which
//                   is checked without rounding (exact_sum()). The
//                   differences of the coordinates are then the same real
//                   numbers before and after, so the floating-point stages,
//                   which start from the rounded differences and their
//                   roundoff, compute what they computed. What changes is
//                   what reads the coordinates themselves: the guard of the
//                   first filter, the test for the floating-point domain, and
//                   the integer stage, which sees other integers of another
//                   width, hence in another tier. So a violation of this
//                   relation can only come from one of those. With planted
//                   defects (docs/testing.md) it was violated by a tier of
//                   the integer stage that returns another sign than its
//                   neighbours, and by two points exchanged on the way to
//                   the integer stage or to the 1996 stages. It was NOT
//                   violated by two points exchanged behind a failed guard,
//                   in orient3d or in insphere: the scale relation found
//                   those.
//   composite       A random product of the transformations above except the
//                   translation, with the product of their factors.
//   plane-lift      orient2d against orient3d. For points a, b, c at one
//                   height h and an apex d,
//                     orient3d((a, h), (b, h), (c, h), d)
//                       = (h - dz) orient2d(a - d', b - d', c - d')
//                       = (h - dz) orient2d(a, b, c),
//                   d' the projection of d: the z column of the 3 x 3
//                   determinant is (h - dz) times a column of ones, and
//                   orient2d does not change under the translation by -d'.
//                   So s(orient3d) = s(h - dz) s(orient2d) for any finite h
//                   and d, and s(h - dz) is a comparison of two doubles. With
//                   d the origin and h = 1 this is the determinant of the
//                   homogeneous coordinates, in which no difference is taken.
//   plane-lift      incircle against insphere. For a, b, c, d at one height h
//                   and an apex e, w = h - ez: the z column is w times ones,
//                   the lifted column is |p' - e'|^2 + w^2, and subtracting w
//                   times the z column from it leaves |p' - e'|^2. That is w
//                   times the determinant of the rows (x, y, 1, x^2 + y^2),
//                   which is minus the incircle determinant (two columns
//                   exchanged):
//                     s(insphere) = s(ez - h) s(incircle(a, b, c, d)).
//                   (With all five points in one plane insphere is zero:
//                   the "axis-parallel" zero family.)
//   paraboloid      incircle against orient3d: the incircle matrix IS the
//                   orient3d matrix of the points (x, y, x^2 + y^2). Used
//                   only where every x^2 + y^2 is a double, checked without
//                   rounding (exact_square(), exact_sum()).
//   circle-side     incircle against orient2d, insphere against orient3d:
//                   with the other points on a circle (sphere) with centre m
//                   and radius r and q the last point,
//                     incircle(a, b, c, q) = (r^2 - |q - m|^2) orient2d(a, b, c)
//                   (move m to the origin, subtract r^2 times the last column
//                   from the lifted one, expand along what is left of it),
//                   and the same for insphere and orient3d. The cases are
//                   integer points of integer circles, with the sign of
//                   r^2 - |q - m|^2 computed in integers when the case is
//                   made (metamorphic_cases.h).
//   zero            Inputs whose determinant is zero by construction
//                   (metamorphic_cases.h): the predicate must return exactly
//                   zero for the input and for every transformation of it.
//   forms           The sign-returning function returns the sign of what the
//                   value-returning one returns, on the same input; from C
//                   (a C translation unit), from C++ (shewchuk::) and under
//                   the 1996 names a caller gets the same double, bit for
//                   bit, and the same sign.
//   not-finite      With a NaN or an infinity among the coordinates the
//                   value is a NaN and the sign SHEWCHUK_SIGN_NOT_FINITE, for
//                   the input and for its permutations, negations and axis
//                   exchanges.
//
// Every relation is run on the cases of the stage-targeted corpus
// (generators.h) and on the constructed cases of metamorphic_cases.h, which
// reach into the subnormal range and up to the largest exponent. A case gets
// transformations of every kind if it is narrow and a few, of kinds taken in
// turn, if it is wide and its calls are slow (CORPUS_PLAN below). Which
// permutation, which power of two and which axes is taken in turn too: over
// the run every permutation of the points is applied equally often. Half of
// the calls of every relation go through the value-returning function and
// half through the sign-returning one.
//
// WHAT IS COUNTED. Per relation and predicate: the comparisons made; how many
// of them required a nonzero sign (a relation between two zeros cannot see a
// flipped sign); how many compared two calls that were decided by different
// stages of the library; and the transformations that were not exact for the
// case and were therefore not applied. (A translation is drawn axis by axis,
// each axis left out one time in four. An attempt in which the draw left out
// every axis is not among those: it is counted apart, with the attempts that
// were applied.) Which stage decided a call is asked of
// the test-only build, which reports the stage, the path and the integer tier
// of the same call and must return the shipped library's value. It is asked
// for every case itself and for every fourth comparison (every second of
// those made through the value-returning function), not for all: its call
// takes as long as the call under test. Each count has a minimum (MINIMUMS):
// a relation that silently tests nothing is a failure of this test.
//
// WHAT THIS CANNOT SEE. A defect that respects the relations. An error bound
// that is too small breaks a relation only on an input where one side is
// decided wrongly and the other side is decided differently or correctly; a
// library that returned the opposite sign everywhere would satisfy every
// relation but the anchors. docs/testing.md has the numbers.
//
// NEGATIVE CONTROLS (--expect-violations).
//   naive      the same determinants by the Leibniz formula in double
//              arithmetic. Must violate every relation, for every predicate.
//   reference  the 1996 code. Run on the scale relation, which it must
//              violate: outside its exponent range it returns wrong signs.
//   negated    the library with every sign negated. Must violate the anchors
//              and nothing else: what relations between calls cannot see.
//
// Exit status: 0 pass, 1 fail, 2 usage error.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "shewchuk/predicates.h"

#include "corpus.h"
#include "generators.h"
#include "implementations.h"
#include "metamorphic_cases.h"
#include "oracle.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

extern "C" {
// tests/metamorphic_c_interface.c: the public interface called from C.
double shewchuk_test_c_value(int pred, const double* c);
int shewchuk_test_c_sign(int pred, const double* c);
double shewchuk_test_c_value_1996(int pred, const double* c);
int shewchuk_test_c_sign_not_finite(void);
}

using namespace shewchuk_test;

namespace {

static_assert(ORIENT2D == 0 && ORIENT3D == 1 && INCIRCLE == 2 && INSPHERE == 3,
              "metamorphic_c_interface.c numbers the predicates this way");

const int NOT_FINITE = SHEWCHUK_SIGN_NOT_FINITE;
const int MIN_EXPONENT = -1074;  // of the smallest subnormal number
const int MAX_EXPONENT = 1023;   // of the largest binade

bool is_sign(int s) { return s == -1 || s == 0 || s == 1; }

std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}

// The same double: the same bits, or both a NaN.
bool same_double(double x, double y) {
  return bits_of(x) == bits_of(y) || (std::isnan(x) && std::isnan(y));
}

// ---------------------------------------------------------------------------
// Exactness, checked without rounding
// ---------------------------------------------------------------------------

// *sum = x + y, and whether that is the exact sum. The rounding error of a
// floating-point addition in round-to-nearest is itself a double, and these
// six operations compute it (Knuth's TwoSum; no assumption about the
// magnitudes, valid for subnormal numbers, in which additions are exact). An
// overflowed sum is not exact.
bool exact_sum(double x, double y, double* sum) {
  const double s = x + y;
  const double y_virtual = s - x;
  const double x_virtual = s - y_virtual;
  const double y_roundoff = y - y_virtual;
  const double x_roundoff = x - x_virtual;
  *sum = s;
  return std::isfinite(s) && x_roundoff + y_roundoff == 0.0;
}

// *scaled = x * 2^k, and whether that is exact: finite, and scaling back
// gives x again (a number that lost a bit in the subnormal range, or became
// zero, does not come back).
bool exact_scale(double x, int k, double* scaled) {
  const double y = std::ldexp(x, k);
  *scaled = y;
  return std::isfinite(y) && std::ldexp(y, -k) == x;
}

// *square = x * x, and whether that is exact. The rounding error of a
// product is a double as long as nothing overflows or underflows, and Dekker's
// algorithm computes it from the two halves of x (Veltkamp's split with
// 2^27 + 1). Magnitudes outside [2^-400, 2^400] are refused, which keeps
// every operation here far from overflow and underflow.
bool exact_square(double x, double* square) {
  const double p = x * x;
  *square = p;
  if (x == 0.0) return true;
  if (!(std::fabs(x) >= 0x1p-400 && std::fabs(x) <= 0x1p400)) return false;
  const double c = 134217729.0 * x;
  const double big = c - x;
  const double high = c - big;
  const double low = x - high;
  const double error = ((high * high - p) + 2.0 * (high * low)) + low * low;
  return error == 0.0;
}

// ---------------------------------------------------------------------------
// Permutations and their signs
// ---------------------------------------------------------------------------

// +1 for an even permutation of 0 ... n-1, -1 for an odd one: a permutation
// is a product of as many exchanges of neighbours as it has inversions
// (pairs in the wrong order), and every exchange flips a determinant.
int permutation_sign(const int* p, int n) {
  int inversions = 0;
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) inversions += p[i] > p[j];
  }
  return inversions % 2 == 0 ? 1 : -1;
}

// All permutations of 0 ... n-1 in lexicographic order: the identity first.
const std::vector<std::array<int, 5>>& permutations_of(int n) {
  static std::vector<std::array<int, 5>> tables[6];
  std::vector<std::array<int, 5>>& table = tables[n];
  if (table.empty()) {
    std::array<int, 5> p = {0, 1, 2, 3, 4};
    do {
      table.push_back(p);
    } while (std::next_permutation(p.begin(), p.begin() + n));
  }
  return table;
}

// ---------------------------------------------------------------------------
// The transformations of a case
// ---------------------------------------------------------------------------

// Output point i, coordinate j is
//   +- input point points[i], coordinate axes[j], times 2^scale[j], plus shift[j].
struct Transform {
  int points[5] = {0, 1, 2, 3, 4};
  int axes[3] = {0, 1, 2};
  bool negate[3] = {false, false, false};
  int scale[3] = {0, 0, 0};
  double shift[3] = {0.0, 0.0, 0.0};
};

// What the transformation multiplies the sign of the predicate by (see the
// top of the file). Scaling by positive factors and translation leave it
// alone; scale[] must be uniform for incircle and insphere, whose lifted
// column is not multiplied by a single factor otherwise.
int factor_of(Pred pred, const Transform& t) {
  const int dim = DIMENSION[pred];
  int factor = permutation_sign(t.points, NUM_POINTS[pred]) * permutation_sign(t.axes, dim);
  for (int j = 0; j < dim; j++) {
    if (t.negate[j]) factor = -factor;
  }
  return factor;
}

// Applies it. False, and `out` is not to be used, if a scaling or a
// translation is not exact for this case.
bool apply(Pred pred, const double* in, const Transform& t, double* out) {
  const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < dim; j++) {
      double v = in[t.points[i] * dim + t.axes[j]];
      if (t.negate[j]) v = -v;
      if (t.scale[j] != 0 && !exact_scale(v, t.scale[j], &v)) return false;
      if (t.shift[j] != 0.0 && !exact_sum(v, t.shift[j], &v)) return false;
      out[i * dim + j] = v;
    }
  }
  return true;
}

// The extent (width.h) of the coordinates of one axis.
Extent axis_extent(Pred pred, const double* c, int axis) {
  double values[5];
  for (int i = 0; i < NUM_POINTS[pred]; i++) values[i] = c[i * DIMENSION[pred] + axis];
  return extent_of(values, NUM_POINTS[pred]);
}

// A translation of one axis that is exact for the case, or 0. Candidates:
// minus a coordinate of the case (a point moves to the origin of that axis),
// a coordinate of the case (it doubles), a power of two or a random multiple
// of the lowest set bit of the axis within the 53 bits above that bit. A
// candidate is taken only if every sum is exact.
double exact_shift(Pred pred, const double* c, int axis, Rng& r) {
  const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
  const Extent extent = axis_extent(pred, c, axis);
  for (int attempt = 0; attempt < 3; attempt++) {
    double t;
    const int kind = static_cast<int>(r.below(4));
    const int point = static_cast<int>(r.below(n));
    const int lowest = extent.all_zero ? r.range(MIN_EXPONENT, MAX_EXPONENT) : extent.lowest;
    if (kind == 0) {
      t = -c[point * dim + axis];
    } else if (kind == 1) {
      t = c[point * dim + axis];
    } else if (kind == 2) {
      t = double_at(r, lowest + r.range(0, 52), 1);
    } else {
      t = double_at(r, lowest + r.range(0, 52), 53);
      // A multiple of the lowest set bit: drop what is below it.
      double head;
      if (!exact_scale(t, -lowest, &head)) continue;
      head = std::trunc(head);
      if (!exact_scale(head, lowest, &t)) continue;
    }
    if (t == 0.0 || !std::isfinite(t)) continue;
    bool exact = true;
    for (int i = 0; i < n; i++) {
      double sum;
      if (!exact_sum(c[i * dim + axis], t, &sum)) exact = false;
    }
    if (exact) return t;
  }
  return 0.0;
}

// ---------------------------------------------------------------------------
// Which stage of the library decided a call
// ---------------------------------------------------------------------------

enum Decider {
  DECIDER_A0,   // orient2d: the first test, products of opposite signs or a zero product
  DECIDER_A0Z,  // orient2d: two zero products with a zero factor each
  DECIDER_A,    // the first filter, its guard holding
  DECIDER_AR,   // the first filter, returned after the domain check ("rechecked")
  DECIDER_B,
  DECIDER_BX,
  DECIDER_C,
  DECIDER_D,
  DECIDER_I1,  // the integer stage, tiers 1 to 5
  DECIDER_I2,
  DECIDER_I3,
  DECIDER_I4,
  DECIDER_I5,
  DECIDER_IW,       // the integer stage, wide tier
  DECIDER_NF,       // no stage: a coordinate is not finite
  DECIDER_UNKNOWN,  // the test-only build recorded nothing this test knows
  DECIDER_NONE,     // no call: known by construction; or a subject without stages
  NUM_DECIDERS
};
const char* const DECIDER_NAME[NUM_DECIDERS] = {"A0", "A0z", "A",  "Ar", "B",  "Bx", "C", "D", "I1",
                                                "I2", "I3",  "I4", "I5", "Iw", "nf", "?", "-"};

// The first filter: for orient2d its first test, in its three ways out.
const Decider FIRST_FILTER[] = {DECIDER_A0, DECIDER_A0Z, DECIDER_A, DECIDER_AR};

// Calls the test-only build of the library and reports what decided.
Decider hooked_decider(Pred pred, const double* c, double* value) {
  static const Implementation& hooked = *find_implementation("library_hooked");
  shewchuk_hooked_last_stage = -1;
  shewchuk_hooked_last_path = -1;
  shewchuk_hooked_last_integer_tier = -1;
  *value = hooked.call(pred, c);
  const int stage = shewchuk_hooked_last_stage;
  const int path = shewchuk_hooked_last_path;
  const int tier = shewchuk_hooked_last_integer_tier;
  if (path == SHEWCHUK_PATH_NOT_FINITE) return DECIDER_NF;
  if (stage == SHEWCHUK_STAGE_I) {
    if (tier >= 1 && tier <= 5) return static_cast<Decider>(DECIDER_I1 + tier - 1);
    return tier == INTEGER_STAGE_WIDE_TIER ? DECIDER_IW : DECIDER_UNKNOWN;
  }
  if (path == SHEWCHUK_PATH_RECHECKED) return DECIDER_AR;
  if (path == SHEWCHUK_PATH_ZERO_PRODUCTS) return DECIDER_A0Z;
  switch (stage) {
    case SHEWCHUK_STAGE_A0: return DECIDER_A0;
    case SHEWCHUK_STAGE_A: return DECIDER_A;
    case SHEWCHUK_STAGE_B: return DECIDER_B;
    case SHEWCHUK_STAGE_BX: return DECIDER_BX;
    case SHEWCHUK_STAGE_C: return DECIDER_C;
    case SHEWCHUK_STAGE_D: return DECIDER_D;
    default: return DECIDER_UNKNOWN;
  }
}

// ---------------------------------------------------------------------------
// The subjects
// ---------------------------------------------------------------------------

struct Subject {
  const char* name;
  const char* description;
  double (*value)(Pred pred, const double* c);
  int (*sign)(Pred pred, const double* c);
  // The same calls from C, and under the 1996 names; null if there are none.
  double (*c_value)(Pred pred, const double* c);
  int (*c_sign)(Pred pred, const double* c);
  double (*value_1996)(Pred pred, const double* c);
  // The library: its test-only build says which stage decided a call.
  bool has_deciders;
};

// The shipped library through its C++ interface.
double library_value(Pred pred, const double* c) {
  switch (pred) {
    case ORIENT2D: return shewchuk::orient2d(c, c + 2, c + 4);
    case ORIENT3D: return shewchuk::orient3d(c, c + 3, c + 6, c + 9);
    case INCIRCLE: return shewchuk::incircle(c, c + 2, c + 4, c + 6);
    default: return shewchuk::insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}
int library_sign(Pred pred, const double* c) {
  switch (pred) {
    case ORIENT2D: return shewchuk::orient2d_sign(c, c + 2, c + 4);
    case ORIENT3D: return shewchuk::orient3d_sign(c, c + 3, c + 6, c + 9);
    case INCIRCLE: return shewchuk::incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk::insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}
double library_c_value(Pred pred, const double* c) { return shewchuk_test_c_value(pred, c); }
int library_c_sign(Pred pred, const double* c) { return shewchuk_test_c_sign(pred, c); }
double library_value_1996(Pred pred, const double* c) {
  return shewchuk_test_c_value_1996(pred, c);
}

// NEGATIVE CONTROL. The determinant of the matrix at the top of the file by
// the Leibniz formula, the sum over all permutations of the signed products
// of one entry per row and column, in double arithmetic. No difference of
// coordinates is taken, and the terms are added in a fixed order that none of
// the transformations preserves, so its rounding errors respect none of the
// relations: wherever the terms cancel it returns noise.
double leibniz(Pred pred, const double* c, bool backwards) {
  const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
  double m[5][5];
  for (int i = 0; i < n; i++) {
    double lift = 0.0;
    for (int j = 0; j < dim; j++) {
      m[i][j] = c[i * dim + j];
      lift += m[i][j] * m[i][j];
    }
    if (n == dim + 2) m[i][dim] = lift;
    m[i][n - 1] = 1.0;
  }
  const std::vector<std::array<int, 5>>& permutations = permutations_of(n);
  const int count = static_cast<int>(permutations.size());
  double determinant = 0.0;
  for (int k = 0; k < count; k++) {
    const std::array<int, 5>& p = permutations[backwards ? count - 1 - k : k];
    double term = permutation_sign(p.data(), n);
    for (int i = 0; i < n; i++) term *= m[i][p[i]];
    determinant += term;
  }
  return determinant;
}
double naive_value(Pred pred, const double* c) { return leibniz(pred, c, false); }
// What the public header warns against: a NaN becomes "zero".
int naive_sign(Pred pred, const double* c) {
  const double value = naive_value(pred, c);
  return (value > 0.0) - (value < 0.0);
}
// For the comparison of the interfaces: the same sum, added up backwards.
double naive_c_value(Pred pred, const double* c) { return leibniz(pred, c, true); }
int naive_c_sign(Pred pred, const double* c) {
  const double value = naive_c_value(pred, c);
  return (value > 0.0) - (value < 0.0);
}

// NEGATIVE CONTROL for the scale relation: the pristine 1996 code.
double reference_value(Pred pred, const double* c) {
  return reference_implementation().call(pred, c);
}
int reference_sign(Pred pred, const double* c) {
  const double value = reference_value(pred, c);
  return std::isfinite(value) ? sign_of(value) : NOT_FINITE;
}

// NEGATIVE CONTROL for what the relations cannot see: the library with every
// sign negated, in both forms. A NaN stays a NaN and "not finite" stays "not
// finite".
double negated_value(Pred pred, const double* c) { return -library_value(pred, c); }
int negated_sign(Pred pred, const double* c) {
  const int sign = library_sign(pred, c);
  return is_sign(sign) ? -sign : sign;
}

const Subject SUBJECTS[] = {
    {"library", "the shipped library through its public interface", library_value, library_sign,
     library_c_value, library_c_sign, library_value_1996, true},
    {"naive",
     "NEGATIVE CONTROL: the Leibniz formula in double arithmetic, with a sign function that "
     "turns a NaN into zero",
     naive_value, naive_sign, naive_c_value, naive_c_sign, nullptr, false},
    {"reference", "NEGATIVE CONTROL for the scale relation: the pristine 1996 predicates.c",
     reference_value, reference_sign, nullptr, nullptr, nullptr, false},
    {"negated",
     "NEGATIVE CONTROL for what the relations cannot see: the library with every sign negated",
     negated_value, negated_sign, nullptr, nullptr, nullptr, false},
};

// ---------------------------------------------------------------------------
// The relations and what is counted
// ---------------------------------------------------------------------------

enum Relation {
  R_PERMUTATION,
  R_SCALE,
  R_AXIS_EXCHANGE,
  R_NEGATION,
  R_AXIS_SCALE,
  R_MIRROR_AND_SWAP,
  R_TRANSLATION,
  R_COMPOSITE,
  R_PLANE_LIFT,
  R_PARABOLOID,
  R_CIRCLE_SIDE,
  // Zero by construction: one relation per ZeroKind (metamorphic_cases.h).
  R_ZERO,
  R_FORMS = R_ZERO + static_cast<int>(NUM_ZERO_KINDS),
  R_INTERFACES,
  R_NOT_FINITE,
  R_ANCHOR,
  NUM_RELATIONS
};
// The transformations of a case: the relations before this one.
const int NUM_TRANSFORMATIONS = R_PLANE_LIFT;

const char* const RELATION_NAME[NUM_RELATIONS] = {
    "permutation",     "scale",         "axis-exchange",    "negation",
    "axis-scale",      "mirror-and-swap", "translation",    "composite",
    "plane-lift",      "paraboloid",    "circle-side",      "zero/equal-points",
    "zero/axis-parallel", "zero/integer-circle", "zero/reflections", "zero/box",
    "zero/scaled-vectors", "forms",     "interfaces",       "not-finite",
    "anchor"};
const char* const RELATION_WHAT[NUM_RELATIONS] = {
    "a permutation of the points multiplies the sign by the sign of the permutation",
    "every coordinate times 2^k, exactly: the same sign (up to exponent 1023, down to 2^-1074)",
    "a permutation of the axes multiplies the sign by the sign of that permutation",
    "negated axes: the sign is multiplied by -1 for each",
    "orient2d, orient3d: each axis times its own power of two, exactly: the same sign",
    "a mirror image with two points exchanged: the same sign",
    "an exact translation of every point: the same sign",
    "a random product of permutation, axis permutation, negations and scaling",
    "orient3d (insphere) of an orient2d (incircle) case at one height and an apex",
    "incircle against orient3d of the points lifted to the paraboloid, where the lift is exact",
    "incircle (insphere) against orient2d (orient3d) for points of a known circle (sphere)",
    "zero by construction: two equal points, and every transformation of the case",
    "zero by construction: an axis-parallel line or plane, and every transformation",
    "zero by construction: integer points of one circle or sphere, and every transformation",
    "zero by construction: reflections of one point, and every transformation",
    "zero by construction: corners of a rectangle or box, and every transformation",
    "zero by construction: power-of-two multiples of one or two vectors, every transformation",
    "the sign-returning function against the sign of the value-returning one",
    "C against C++ against the 1996 names: the same double and the same sign",
    "a NaN or infinite coordinate: NaN and SHEWCHUK_SIGN_NOT_FINITE, also when transformed",
    "four fixed calls whose sign the public header states in words"};

struct Tally {
  long long tested = 0;         // comparisons of a returned sign with what the relation requires
  long long nonzero = 0;        // of those, a nonzero sign was required
  long long stage_known = 0;    // of those, the deciding stage of the compared call was asked
  long long other_decider = 0;  // of those, the two calls were decided by different stages
  long long not_exact = 0;      // transformations not applied: not exact for the case
  long long violations = 0;
  long long first_violation_case = 0;  // the number of the predicate's case it happened in
  std::string first_violation_source;
  // deciders[d1][d2]: the original call was decided by d1, the compared one by d2.
  long long deciders[NUM_DECIDERS][NUM_DECIDERS] = {};
  // Zero relations: how the compared input was made from the case
  // (a transformation, or NUM_TRANSFORMATIONS for the case itself).
  long long made_by[NUM_TRANSFORMATIONS + 1] = {};
};

// What a relation must have tested, at least, per predicate, in the quick
// tier (10000 cases per generator); other sizes are scaled, except for the
// anchors, of which there is one per predicate in every tier. Set to half of
// what the quick tier counts today (two significant digits), and for the
// comparisons between different stages, which are counted over every fourth
// comparison, to a third, or to nothing where there are fewer than 100 of
// them: so that a change of the generators that removes a relation's cases
// fails this test instead of silencing it. The margins are a choice, not
// derived from anything. -1: the relation does not apply to the predicate.
struct Minimum {
  long long tested[NUM_PREDS];
  long long nonzero[NUM_PREDS];
  long long other_decider[NUM_PREDS];
};
const Minimum MINIMUMS[NUM_RELATIONS] = {
    /* permutation */
    {{610000, 410000, 590000, 440000}, {450000, 300000, 430000, 300000}, {21000, 2500, 6700, 3500}},
    /* scale */
    {{360000, 270000, 320000, 230000}, {270000, 200000, 230000, 150000}, {44000, 15000, 19000, 15000}},
    /* axis-exchange */
    {{120000, 100000, 110000, 91000}, {91000, 74000, 79000, 61000}, {0, 0, 0, 0}},
    /* negation */
    {{250000, 100000, 120000, 95000}, {180000, 76000, 91000, 64000}, {0, 0, 0, 0}},
    /* axis-scale */
    {{120000, 96000, -1, -1}, {90000, 70000, -1, -1}, {2300, 7000, -1, -1}},
    /* mirror-and-swap */
    {{120000, 97000, 120000, 85000}, {96000, 72000, 85000, 57000}, {3700, 360, 970, 370}},
    /* translation */
    {{85000, 72000, 93000, 68000}, {63000, 52000, 67000, 45000}, {0, 180, 370, 180}},
    /* composite */
    {{250000, 180000, 220000, 160000}, {180000, 130000, 160000, 100000}, {25000, 8400, 10000, 8100}},
    /* plane-lift */
    {{140000, -1, 130000, -1}, {93000, -1, 84000, -1}, {15000, -1, 4600, -1}},
    /* paraboloid */
    {{-1, -1, 14000, -1}, {-1, -1, 4900, -1}, {-1, -1, 250, -1}},
    /* circle-side */
    {{-1, -1, 2500, 1000}, {-1, -1, 1800, 730}, {-1, -1, 240, 0}},
    /* zero/equal-points */
    {{21000, 20000, 16000, 7500}, {0, 0, 0, 0}, {860, 73, 0, 0}},
    /* zero/axis-parallel */
    {{21000, 20000, 16000, 7700}, {0, 0, 0, 0}, {0, 72, 0, 0}},
    /* zero/integer-circle */
    {{-1, -1, 18000, 9300}, {-1, -1, 0, 0}, {-1, -1, 0, 0}},
    /* zero/reflections */
    {{-1, -1, 17000, 7600}, {-1, -1, 0, 0}, {-1, -1, 0, 0}},
    /* zero/box */
    {{-1, -1, 16000, 7700}, {-1, -1, 0, 0}, {-1, -1, 0, 0}},
    /* zero/scaled-vectors */
    {{20000, 17000, 14000, 4800}, {0, 0, 0, 0}, {470, 64, 0, 0}},
    /* forms */
    {{120000, 110000, 120000, 110000}, {91000, 81000, 86000, 80000}, {0, 0, 0, 0}},
    /* interfaces */
    {{31000, 29000, 32000, 29000}, {22000, 20000, 21000, 20000}, {0, 0, 0, 0}},
    /* not-finite */
    {{31000, 29000, 32000, 29000}, {0, 0, 0, 0}, {0, 0, 0, 0}},
    /* anchor */
    {{1, 1, 1, 1}, {1, 1, 1, 1}, {0, 0, 0, 0}},
};

// ---------------------------------------------------------------------------
// How many transformations a case gets
// ---------------------------------------------------------------------------
// A call costs between a few nanoseconds (the first filter) and, for
// insphere, tens of microseconds in stage D of 1996 and in the widest fast
// tiers of the integer stage, and hundreds in its wide tier at the largest
// widths. The calls behind the first filter are the ones worth making, so
// the number of transformations goes by the width of the case (width.h): a
// narrow case is cheap on every route and gets transformations of every
// kind; a wide one, whose calls go to the slow routes, gets a few, of kinds
// taken in turn from WIDE_SCHEDULE, so that over the run every kind is
// applied to wide cases too.

// The kinds of transformation of one case: the relations R_PERMUTATION ...
// R_COMPOSITE, and R_PLANE_LIFT.
const int NUM_KINDS = R_PLANE_LIFT + 1;

struct Plan {
  int counts[NUM_KINDS];  // a narrow case: this many of each kind
  int wide_width;         // a case wider than this many bits is a wide one
  int wide;               // and gets this many transformations in all
};
const int NEVER_WIDE = 1 << 20;
// The corpus. Which permutation, which power of two, which axes: in turn, so
// that every one of them is used equally often. For orient3d and incircle a
// case is wide if the fast tiers of the integer stage do not hold it (317
// bits); for insphere, if its first three tiers do not (189 bits).
const Plan CORPUS_PLAN[NUM_PREDS] = {
    //               perm scale axes neg axis-scale mirror shift composite lift
    /* orient2d */ {{5, 3, 1, 2, 1, 1, 1, 2, 1}, NEVER_WIDE, 0},
    /* orient3d */ {{4, 3, 1, 1, 1, 1, 1, 2, 0}, 317, 3},
    /* incircle */ {{4, 3, 1, 1, 0, 1, 1, 2, 1}, 317, 3},
    /* insphere */ {{5, 3, 1, 1, 0, 1, 1, 2, 0}, 189, 2},
};
// The constructed cases: every permutation of the points, every permutation
// of the axes and every set of negated axes of a narrow case of orient2d,
// orient3d and incircle. For insphere a fifth of its 119 permutations, in
// turn: no single case of insphere is tried in all of them. A wide case gets
// five (insphere: three) transformations in all, so it is not tried in every
// permutation either.
const Plan CONSTRUCTED_PLAN[NUM_PREDS] = {
    /* orient2d */ {{5, 3, 1, 3, 2, 2, 2, 3, 3}, NEVER_WIDE, 0},
    /* orient3d */ {{23, 3, 5, 7, 2, 2, 2, 3, 0}, 317, 5},
    /* incircle */ {{23, 3, 1, 3, 0, 2, 2, 3, 3}, 317, 5},
    /* insphere */ {{24, 3, 5, 7, 0, 2, 2, 3, 0}, 189, 3},
};
const int WIDE_SCHEDULE[] = {R_PERMUTATION, R_SCALE,       R_PERMUTATION, R_COMPOSITE,
                             R_AXIS_EXCHANGE, R_PERMUTATION, R_TRANSLATION, R_NEGATION,
                             R_PERMUTATION, R_MIRROR_AND_SWAP, R_PLANE_LIFT, R_AXIS_SCALE};
const int WIDE_SCHEDULE_LENGTH = static_cast<int>(sizeof WIDE_SCHEDULE / sizeof WIDE_SCHEDULE[0]);

// Constructed cases per family in the quick tier, per predicate; other sizes
// are scaled.
const long CONSTRUCTED_CASES[NUM_PREDS] = {2000, 1000, 1000, 400};

// The inputs of the quick tier, recorded: a hash of every coordinate of every
// case, and of every input whose sign was compared, per predicate. They
// depend only on the generators and on the choices of this test (which
// permutation, which power of two, which translation), all of which come
// from one deterministic stream, so they must be the same for every
// compiler, optimization level and platform. A run of the library on the
// quick tier with other hashes fails: either something in the choices depends
// on the build, which is a defect of this test and makes a violation found
// on one build irreproducible on another (two draws once stood in two
// arguments of one call, whose order the compiler chooses, and the counts of
// the deep tier of two compilers differed); or the
// test was changed on purpose, and then the values printed by the run are
// recorded here.
//
// They also depend on the corpus (tests/corpus.h). They were recorded for the
// corpus whose hash is RECORDED_FOR_CORPUS, and with another corpus the test
// FAILS and prints what to record, as the hashes of corpus.h themselves do:
// after a change of the generators, record both again together. (The first
// version left the comparison out for another corpus, printed "NOT COMPARED"
// where ctest shows nothing of a passing test, and passed: a check that
// switched itself off. recorded_inputs_failure() is the rule, and
// self_test() holds it in place.)
struct InputHashes {
  std::uint64_t cases, compared;
};
const std::uint64_t RECORDED_FOR_CORPUS = 0x72db943ef4f693b1ull;
const InputHashes RECORDED_INPUTS[NUM_PREDS] = {
    /* orient2d */ {0xdce64b443b3b04d7ull, 0x416caf113a2811e3ull},
    /* orient3d */ {0xf3a4649e96b897cfull, 0x81af5d3b64cc1f8full},
    /* incircle */ {0x4f8445d1bd77c9bdull, 0xa632ac114cce1ac3ull},
    /* insphere */ {0x67f4256504ee0d76ull, 0xdf10c19fbd185d11ull},
};

// What is wrong with the inputs of one predicate in a run that must have the
// recorded ones (the library, every relation, the quick tier), in words that
// say what to do; empty if nothing is. `corpus` is the hash that
// tests/corpus.h records for the corpus of the run, `found` the hashes of the
// run. Hashes recorded for another corpus are a failure whatever the run
// found: nothing was compared, and a test that passes then has not checked
// what its name says.
std::string recorded_inputs_failure(const char* predicate, std::uint64_t corpus,
                                    std::uint64_t recorded_for_corpus, const InputHashes& found,
                                    const InputHashes& recorded) {
  const bool same = found.cases == recorded.cases && found.compared == recorded.compared;
  if (corpus == recorded_for_corpus && same) return "";
  char text[900];
  if (corpus != recorded_for_corpus) {
    std::snprintf(text, sizeof text,
                  "%s: the recorded hashes of the inputs are those of another corpus "
                  "(tests/corpus.h records %016llx for this tier, RECORDED_FOR_CORPUS is "
                  "%016llx), so the inputs of this run were compared with nothing. If the "
                  "generators were changed on purpose, record again, together with the hashes "
                  "of tests/corpus.h: RECORDED_FOR_CORPUS = 0x%016llxull and RECORDED_INPUTS "
                  "of %s = {0x%016llxull, 0x%016llxull}%s",
                  predicate, static_cast<unsigned long long>(corpus),
                  static_cast<unsigned long long>(recorded_for_corpus),
                  static_cast<unsigned long long>(corpus), predicate,
                  static_cast<unsigned long long>(found.cases),
                  static_cast<unsigned long long>(found.compared),
                  same ? " (the inputs of this predicate are the recorded ones)" : "");
  } else {
    std::snprintf(text, sizeof text,
                  "%s: the inputs are not the recorded ones (cases %016llx, compared inputs "
                  "%016llx; recorded %016llx and %016llx). Either the choices of the test "
                  "depend on this build, which is a defect of the test, or the test or its "
                  "cases were changed on purpose: then record the hashes of this run "
                  "(RECORDED_INPUTS)",
                  predicate, static_cast<unsigned long long>(found.cases),
                  static_cast<unsigned long long>(found.compared),
                  static_cast<unsigned long long>(recorded.cases),
                  static_cast<unsigned long long>(recorded.compared));
  }
  return text;
}

// The four fixed calls whose sign include/shewchuk/predicates.h states in
// words; each is +1.
//   orient2d: a, b, c in counterclockwise order.
//   orient3d: d below the plane through a, b, c, which appear clockwise seen
//             from d (counterclockwise seen from above, d below).
//   incircle: d inside the circle through a, b, c, counterclockwise.
//   insphere: e inside the sphere through a, b, c, d, with orient3d > 0.
const double ANCHORS[NUM_PREDS][MAX_COORDS] = {
    {0, 0, 1, 0, 0, 1},
    {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, -1},
    {0, 0, 1, 0, 0, 1, 0.25, 0.25},
    {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, -1, 0.25, 0.25, -0.25},
};

// The cases of one predicate, as for_each_case() (generators.h) streams them:
// the same seeds, the same counts, the generators of the other predicates
// left out. corpus_is_the_corpus() checks that this is so.
template <class Visit>
void for_each_case_of(Pred pred, long cases_per_generator, Visit&& visit) {
  for (const Generator& generator : all_generators()) {
    if (generator.pred != pred) continue;
    Hash64 seed;
    for (char ch : generator.name) seed.add(static_cast<unsigned char>(ch));
    Rng rng(seed.value());
    long count = cases_per_generator / generator.cost;
    if (count < 1) count = 1;
    for (long i = 0; i < count; i++) {
      double coords[MAX_COORDS];
      generator.fn(rng, coords);
      visit(generator, static_cast<const double*>(coords));
    }
  }
}

// ---------------------------------------------------------------------------
// The driver
// ---------------------------------------------------------------------------

struct Options {
  const Subject* subject = &SUBJECTS[0];
  const char* tier_name = "quick";
  long cases_per_generator = 0;
  int predicate = -1;  // all
  int relation = -1;   // all
  bool expect_violations = false;
  bool count_wrong_signs = false;
};

// What a call returned and what decided it.
struct Outcome {
  int sign;  // -1, 0, +1, or NOT_FINITE
  Decider decider;
};

// The call a transformed call is compared with.
struct Origin {
  Pred pred;
  const double* coords;
  Outcome outcome;
};

class Driver {
 public:
  explicit Driver(const Options& options) : options_(options), subject_(*options.subject) {
    for (int p = 0; p < NUM_PREDS; p++) {
      Hash64 seed;
      for (const char* ch = PRED_NAME[p]; *ch; ch++) seed.add(static_cast<unsigned char>(*ch));
      rng_.emplace_back(seed.value() ^ 0x6d6574616d6f7270ull);
    }
  }

  void anchors();
  void corpus();
  void constructed();
  bool report(double corpus_seconds, double seconds);

 private:
  bool wanted(Pred pred) const { return options_.predicate < 0 || options_.predicate == pred; }
  bool runs(int relation) const { return options_.relation < 0 || options_.relation == relation; }
  double size() const { return static_cast<double>(options_.cases_per_generator) / 10000.0; }
  Tally& tally(int relation, Pred owner) { return tallies_[relation * NUM_PREDS + owner]; }

  Outcome call(Pred pred, const double* c, bool by_value, bool ask_stage,
               double* value_out = nullptr);
  Outcome original(Pred pred, const double* c, long long index);
  bool check(int relation, Pred owner, Pred pred, const double* c, int expected,
             const Origin* origin);
  void violation(int relation, Pred owner, Pred pred, const double* c, int expected,
                 const Outcome& outcome, const Origin* origin, const char* what);
  void check_not_finite(Pred pred, const double* c);

  Outcome exercise(Pred pred, const double* c, const Plan& plan, int zero_relation,
                   int more_translations = 0);
  void plane_lift(const Origin& origin, long long variant, Rng& r);
  void paraboloid(const Origin& origin);
  void not_finite(Pred pred, const double* c, Rng& r);

  const Options& options_;
  const Subject& subject_;
  std::vector<Rng> rng_;
  std::vector<Tally> tallies_ = std::vector<Tally>(NUM_RELATIONS * NUM_PREDS);

  std::string source_;  // the generator or family of the case at hand
  long long cases_[NUM_PREDS] = {};
  long long wide_cases_[NUM_PREDS] = {};
  // Whose turn it is: the next permutation, power of two, set of axes ...
  // of each kind, and the next kind for a wide case.
  long long turns_[NUM_PREDS][NUM_KINDS] = {};
  long long wide_turns_[NUM_PREDS] = {};
  // Every coordinate of every case, and of every input whose sign was
  // compared, per predicate: two runs that print the same hashes were given
  // the same cases and made the same transformations in the same order.
  Hash64 case_hash_[NUM_PREDS], compared_hash_[NUM_PREDS];
  // How often each permutation of the points was applied.
  long long permutation_uses_[NUM_PREDS][120] = {};
  // The translations of the cases of a predicate, the zero families included.
  struct Translations {
    long long attempted = 0;  // times a translation was asked for
    long long no_axis = 0;    // of those: the draw left out every axis, nothing to apply
    long long not_found = 0;  // of those: no exact translation on the axes that were tried
  };
  Translations translations_[NUM_PREDS];
  // What decided the constructed cases themselves, per family.
  struct FamilyDeciders {
    std::string name;
    long long cases[NUM_DECIDERS];
  };
  std::vector<FamilyDeciders> family_deciders_;
  long long calls_ = 0;
  // The first violations, in words; printed behind the table.
  std::vector<std::string> reports_;
  long long violations_ = 0;
  // The test-only build against the shipped library, two things apart:
  // another value of the value-returning function; no NaN from the
  // test-only build for a coordinate that is not finite.
  long long hook_value_differences_ = 0;
  long long hook_not_nan_ = 0;
  long long unknown_deciders_ = 0;
  // --count-wrong-signs
  long long wrong_cases_[NUM_PREDS] = {}, wrong_cases_flagged_[NUM_PREDS] = {};
  long long right_cases_flagged_[NUM_PREDS] = {};
};

// "    <label> <predicate> <coordinates as hexadecimal floating-point>\n"
std::string case_text(const char* label, Pred pred, const double* c) {
  std::string text = std::string("    ") + label + " " + PRED_NAME[pred];
  char number[40];
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    std::snprintf(number, sizeof number, " %a", c[i]);
    text += number;
  }
  return text + "\n";
}

// One call of the subject, through its value-returning or its sign-returning
// function, and (for the library, if `ask_stage`, which needs `by_value`) the
// same call of the test-only build, which says what decided it and must
// return the same.
Outcome Driver::call(Pred pred, const double* c, bool by_value, bool ask_stage,
                     double* value_out) {
  Outcome outcome;
  double value = 0.0;
  calls_++;
  if (by_value) {
    value = subject_.value(pred, c);
    outcome.sign = std::isfinite(value) ? sign_of(value) : NOT_FINITE;
    if (value_out) *value_out = value;
  } else {
    outcome.sign = subject_.sign(pred, c);
  }
  // Which stage decided: asked of the test-only build for every case itself
  // and for every fourth comparison of each relation. (Its call costs what
  // the call of the shipped library costs: asked every time it was a third
  // of the test, and asked every second time a quarter.) DECIDER_NONE: not
  // asked.
  outcome.decider = DECIDER_NONE;
  if (subject_.has_deciders && ask_stage && by_value) {
    double hooked;
    outcome.decider = hooked_decider(pred, c, &hooked);
    if (outcome.decider == DECIDER_UNKNOWN) unknown_deciders_++;
    // The same function of the two builds on the same input: any difference
    // is a difference between the builds.
    if (!same_double(value, hooked) && hook_value_differences_++ < 3) {
      std::printf("THE TEST-ONLY BUILD RETURNS %a, the shipped library %a:\n", hooked, value);
      std::printf("%s", case_text("for", pred, c).c_str());
    }
  }
  return outcome;
}

void Driver::violation(int relation, Pred owner, Pred pred, const double* c, int expected,
                       const Outcome& outcome, const Origin* origin, const char* what) {
  Tally& t = tally(relation, owner);
  violations_++;
  if (t.violations++ == 0) {
    t.first_violation_case = cases_[owner];
    t.first_violation_source = source_;
  }
  // The first two of a relation and predicate, twelve in all, are described.
  if (t.violations > 2 || reports_.size() >= 12) return;
  char line[600];
  std::snprintf(line, sizeof line,
                "VIOLATION of %s, in %s, case %lld of %s, after %lld calls: %s returned sign %d "
                "(decided by %s), the relation requires %d\n",
                RELATION_NAME[relation], source_.c_str(), cases_[owner], PRED_NAME[owner], calls_,
                what, outcome.sign, DECIDER_NAME[outcome.decider], expected);
  std::string text = line + case_text("for", pred, c);
  if (origin) {
    std::snprintf(line, sizeof line, "    compared with sign %d (decided by %s)\n",
                  origin->outcome.sign, DECIDER_NAME[origin->outcome.decider]);
    text += line + case_text("of", origin->pred, origin->coords);
  }
  reports_.push_back(text);
}

// The relation `relation` requires the sign `expected` of the predicate
// `pred` on `c`; `origin` is the call that follows from, or null if it is
// known by construction. `owner` is the predicate whose case this is.
bool Driver::check(int relation, Pred owner, Pred pred, const double* c, int expected,
                   const Origin* origin) {
  Tally& t = tally(relation, owner);
  // Alternately through the value-returning and the sign-returning function;
  // every fourth time the test-only build is asked what decided.
  const bool by_value = (t.tested & 1) == 0;
  const bool ask_stage = (t.tested & 3) == 0;
  t.tested++;
  if (expected != 0) t.nonzero++;
  for (int i = 0; i < NUM_COORDS[pred]; i++) compared_hash_[owner].add_double(c[i]);
  const Outcome outcome = call(pred, c, by_value, ask_stage);
  // The stages of the two calls, where the stage of this one was asked.
  if (outcome.decider != DECIDER_NONE) {
    const Decider from = origin ? origin->outcome.decider : DECIDER_NONE;
    t.stage_known++;
    t.deciders[from][outcome.decider]++;
    if (origin && from != outcome.decider) t.other_decider++;
  }
  if (outcome.sign == expected) return true;
  violation(relation, owner, pred, c, expected, outcome, origin,
            by_value ? "the value-returning function" : "the sign-returning function");
  return false;
}

// The case itself: both forms of the subject on the same input and, for one
// case in four, its other interfaces.
Outcome Driver::original(Pred pred, const double* c, long long index) {
  double value;
  Outcome outcome = call(pred, c, true, true, &value);
  const int sign = subject_.sign(pred, c);
  const int sign_of_value = outcome.sign;
  if (runs(R_FORMS)) {
    Tally& t = tally(R_FORMS, pred);
    t.tested++;
    if (sign != 0) t.nonzero++;
    t.deciders[DECIDER_NONE][outcome.decider]++;
    // A finite input has a sign, and the two functions agree on it.
    if (sign != sign_of_value || !is_sign(sign)) {
      violation(R_FORMS, pred, pred, c, sign_of_value, {sign, outcome.decider}, nullptr,
                "the sign-returning function against the value-returning one");
    }
  }
  if (runs(R_INTERFACES) && subject_.c_value && index % 4 == 0) {
    Tally& t = tally(R_INTERFACES, pred);
    t.tested++;
    if (sign != 0) t.nonzero++;
    t.deciders[DECIDER_NONE][outcome.decider]++;
    const double c_value = subject_.c_value(pred, c);
    const int c_sign = subject_.c_sign(pred, c);
    const bool same_1996 = !subject_.value_1996 || same_double(subject_.value_1996(pred, c), value);
    if (!same_double(c_value, value) || c_sign != sign || !same_1996) {
      violation(R_INTERFACES, pred, pred, c, sign, {c_sign, outcome.decider}, nullptr,
                "another value or sign from C, or under the 1996 names, than from C++");
    }
  }
  outcome.sign = sign;
  return outcome;
}

// A coordinate is not finite: the value is a NaN and the sign is
// SHEWCHUK_SIGN_NOT_FINITE.
void Driver::check_not_finite(Pred pred, const double* c) {
  Tally& t = tally(R_NOT_FINITE, pred);
  t.tested++;
  calls_++;
  const double value = subject_.value(pred, c);
  const int sign = subject_.sign(pred, c);
  Decider decider = DECIDER_NONE;
  if (subject_.has_deciders) {
    double hooked;
    decider = hooked_decider(pred, c, &hooked);
    if (!std::isnan(hooked)) hook_not_nan_++;
  }
  t.deciders[DECIDER_NONE][decider]++;
  if (std::isnan(value) && sign == NOT_FINITE) return;
  violation(R_NOT_FINITE, pred, pred, c, NOT_FINITE, {sign, decider}, nullptr,
            std::isnan(value) ? "the sign-returning function" : "the value is not a NaN");
}

void Driver::not_finite(Pred pred, const double* c, Rng& r) {
  const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
  static const double BAD[3] = {std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::infinity(),
                                -std::numeric_limits<double>::infinity()};
  double bad[MAX_COORDS];
  std::memcpy(bad, c, sizeof(double) * NUM_COORDS[pred]);
  const int count = 1 + static_cast<int>(r.below(2));
  for (int k = 0; k < count; k++) {
    const double value = BAD[r.below(3)];
    bad[r.below(NUM_COORDS[pred])] = value;
  }
  check_not_finite(pred, bad);
  // A permutation of the points, a negation, an exchange of axes: exact for
  // any input, and the result must stay "not finite".
  const std::vector<std::array<int, 5>>& permutations = permutations_of(n);
  const std::vector<std::array<int, 5>>& axes = permutations_of(dim);
  for (int k = 0; k < 3; k++) {
    Transform t;
    if (k == 0) {
      const std::array<int, 5>& p = permutations[1 + r.below(permutations.size() - 1)];
      for (int i = 0; i < n; i++) t.points[i] = p[i];
    } else if (k == 1) {
      t.negate[r.below(dim)] = true;
    } else {
      const std::array<int, 5>& p = axes[1 + r.below(axes.size() - 1)];
      for (int j = 0; j < dim; j++) t.axes[j] = p[j];
    }
    double out[MAX_COORDS];
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < dim; j++) {
        const double v = bad[t.points[i] * dim + t.axes[j]];
        out[i * dim + j] = t.negate[j] ? -v : v;
      }
    }
    check_not_finite(pred, out);
  }
}

// A power of two, of either sign, from the exponent range of the case: from
// its lowest set bit to its largest coordinate. As a height it leaves the
// lifted case as wide as the case is. (2^0 if every coordinate is zero.)
double power_in_range(const Extent& extent, Rng& r) {
  const int exponent = extent.all_zero ? 0 : r.range(extent.lowest, extent.highest - 1);
  return double_at(r, exponent, 1);
}

// A height for the lifted cases: a coordinate of the case, a power of two
// from its exponent range, zero, or (one time in `far_one_in`) any double of
// the format, which makes the lifted case as wide as the format.
double some_height(const double* c, int count, const Extent& extent, int far_one_in, Rng& r) {
  if (r.below(far_one_in) == 0) {
    // Two statements: as two arguments of one call the two draws would be
    // made in an order that the compiler chooses.
    const int exponent = r.range(MIN_EXPONENT, MAX_EXPONENT);
    const int bits = r.coin() ? 1 : 53;
    return double_at(r, exponent, bits);
  }
  switch (r.below(4)) {
    case 0:
    case 1: return c[r.below(count)];
    case 2: return power_in_range(extent, r);
    default: return 0.0;
  }
}

// orient2d against orient3d, incircle against insphere: the points of the
// case at one height h, and an apex. The sign is s(h - apex height) times the
// case's for orient3d and s(apex height - h) times it for insphere (top of
// the file); if the apex is at the height h too, zero.
void Driver::plane_lift(const Origin& origin, long long variant, Rng& r) {
  const Pred pred = origin.pred;
  const Pred lifted = pred == ORIENT2D ? ORIENT3D : INSPHERE;
  const int n = NUM_POINTS[pred];
  const double* c = origin.coords;
  // Heights from anywhere in the format make the lifted case as wide as the
  // format, and its call one of the wide integer tier at its slowest (tens
  // of microseconds for orient3d, hundreds for insphere): one time in 24
  // for orient3d, in 200 for insphere. Every other height is of the size of
  // the case's own coordinates.
  const int far_one_in = pred == ORIENT2D ? 24 : 200;
  const Extent extent = extent_of(c, 2 * n);
  double h, apex[3];
  switch (variant % 3) {
    case 0:
      // The apex at the origin, the plane at +-2^k: the determinant of the
      // homogeneous coordinates, in which no difference is taken.
      h = power_in_range(extent, r);
      apex[0] = apex[1] = apex[2] = 0.0;
      break;
    case 1:
      // The apex above or below the last point of the case.
      h = some_height(c, 2 * n, extent, far_one_in, r);
      apex[0] = c[2 * (n - 1)];
      apex[1] = c[2 * (n - 1) + 1];
      apex[2] = some_height(c, 2 * n, extent, far_one_in, r);
      break;
    default:
      // The apex anywhere.
      h = some_height(c, 2 * n, extent, far_one_in, r);
      for (double& coordinate : apex) coordinate = some_height(c, 2 * n, extent, far_one_in, r);
      break;
  }
  double out[MAX_COORDS];
  for (int i = 0; i < n; i++) {
    out[3 * i] = c[2 * i];
    out[3 * i + 1] = c[2 * i + 1];
    out[3 * i + 2] = h;
  }
  for (int j = 0; j < 3; j++) out[3 * n + j] = apex[j];
  const int side = (h > apex[2]) - (h < apex[2]);
  const int factor = pred == ORIENT2D ? side : -side;
  check(R_PLANE_LIFT, pred, lifted, out, factor * origin.outcome.sign, &origin);
}

// incircle against orient3d of the points (x, y, x^2 + y^2), where each
// x^2 + y^2 is a double.
void Driver::paraboloid(const Origin& origin) {
  const double* c = origin.coords;
  double out[MAX_COORDS];
  for (int i = 0; i < 4; i++) {
    double xx, yy, lift;
    if (!exact_square(c[2 * i], &xx) || !exact_square(c[2 * i + 1], &yy) ||
        !exact_sum(xx, yy, &lift)) {
      tally(R_PARABOLOID, INCIRCLE).not_exact++;
      return;
    }
    out[3 * i] = c[2 * i];
    out[3 * i + 1] = c[2 * i + 1];
    out[3 * i + 2] = lift;
  }
  check(R_PARABOLOID, INCIRCLE, ORIENT3D, out, origin.outcome.sign, &origin);
}

// One case: the call itself, and the relations between it and its
// transformations. `zero_relation` is the relation of a case whose
// determinant is zero by construction, or -1. `more_translations`: that many
// exact translations whatever the plan says.
Outcome Driver::exercise(Pred pred, const double* c, const Plan& plan, int zero_relation,
                         int more_translations) {
  const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
  const long long index = cases_[pred]++;
  Rng& r = rng_[pred];
  const long long violations_before = violations_;
  for (int i = 0; i < NUM_COORDS[pred]; i++) case_hash_[pred].add_double(c[i]);

  const Origin origin = {pred, c, original(pred, c, index)};
  if (zero_relation >= 0 && runs(zero_relation)) {
    tally(zero_relation, pred).made_by[NUM_TRANSFORMATIONS]++;
    check(zero_relation, pred, pred, c, 0, nullptr);
  }

  const std::vector<std::array<int, 5>>& permutations = permutations_of(n);
  const std::vector<std::array<int, 5>>& axis_permutations = permutations_of(dim);
  const int num_permutations = static_cast<int>(permutations.size());
  const int num_axis_permutations = static_cast<int>(axis_permutations.size());
  const int num_axis_sets = 1 << dim;

  // Powers of two that are exact for the case: from the lowest set bit at
  // 2^-1074 to the largest coordinate in the top binade.
  const Extent extent = extent_of(c, NUM_COORDS[pred]);
  const bool scalable = extent.finite && !extent.all_zero;
  const int k_top = scalable ? MAX_EXPONENT - (extent.highest - 1) : 0;
  const int k_bottom = scalable ? MIN_EXPONENT - extent.lowest : 0;
  auto some_scale = [&](int which) {
    return which == 0 ? k_top : which == 1 ? k_bottom : r.range(k_bottom, k_top);
  };

  // The transformed case: the sign must be the case's times the factor of
  // the transformation, or zero if the case is zero by construction.
  auto transformed = [&](int relation, const Transform& t) {
    const int counted = zero_relation >= 0 ? zero_relation : relation;
    if (!runs(counted)) return;
    double out[MAX_COORDS];
    if (!apply(pred, c, t, out)) {
      tally(counted, pred).not_exact++;
      return;
    }
    if (zero_relation >= 0) {
      tally(zero_relation, pred).made_by[relation]++;
      check(zero_relation, pred, pred, out, 0, &origin);
    } else {
      check(relation, pred, pred, out, factor_of(pred, t) * origin.outcome.sign, &origin);
    }
  };

  // One transformation of the given kind. False if the kind does not apply
  // to this predicate or this case.
  auto one = [&](int kind) {
    long long& turn = turns_[pred][kind];
    Transform t;
    switch (kind) {
      case R_PERMUTATION: {
        // Every permutation but the identity, in turn.
        const int which = 1 + static_cast<int>(turn++ % (num_permutations - 1));
        permutation_uses_[pred][which]++;
        for (int i = 0; i < n; i++) t.points[i] = permutations[which][i];
        break;
      }
      case R_SCALE: {
        // To the top, to the bottom, a random power of two, in turn.
        if (!scalable) return false;
        const int k = some_scale(static_cast<int>(turn++ % 3));
        if (k == 0) return false;
        t.scale[0] = t.scale[1] = t.scale[2] = k;
        break;
      }
      case R_AXIS_EXCHANGE: {
        const int which = 1 + static_cast<int>(turn++ % (num_axis_permutations - 1));
        for (int a = 0; a < dim; a++) t.axes[a] = axis_permutations[which][a];
        break;
      }
      case R_NEGATION: {
        // Every set of axes but the empty one, in turn.
        const int set = 1 + static_cast<int>(turn++ % (num_axis_sets - 1));
        for (int a = 0; a < dim; a++) t.negate[a] = (set >> a) & 1;
        break;
      }
      case R_AXIS_SCALE: {
        // orient2d and orient3d: each axis by its own power of two. One time
        // in sixteen as far as the format reaches: an axis to its top, to its
        // bottom, anywhere in between, or not at all, which makes the case as
        // wide as the format (and its call, in the wide tier of the integer
        // stage, the slowest there is). Otherwise by up to 2^60 either way.
        if (pred != ORIENT2D && pred != ORIENT3D) return false;
        const bool far = r.below(16) == 0;
        bool any = false;
        for (int a = 0; a < dim; a++) {
          const Extent axis = axis_extent(pred, c, a);
          if (axis.all_zero) continue;
          const int top = MAX_EXPONENT - (axis.highest - 1), bottom = MIN_EXPONENT - axis.lowest;
          const int which = static_cast<int>(r.below(4));
          if (far) {
            t.scale[a] =
                which == 0 ? top : which == 1 ? bottom : which == 2 ? r.range(bottom, top) : 0;
          } else {
            t.scale[a] = which == 0 ? 0 : r.range(std::max(bottom, -60), std::min(top, 60));
          }
          any = any || t.scale[a] != 0;
        }
        if (!any) return false;
        break;
      }
      case R_MIRROR_AND_SWAP: {
        // Two points exchanged, and one axis negated or two axes exchanged.
        const int first = static_cast<int>(r.below(n));
        const int second = (first + 1 + static_cast<int>(r.below(n - 1))) % n;
        std::swap(t.points[first], t.points[second]);
        const int axis = static_cast<int>(r.below(dim));
        if (r.coin()) {
          t.negate[axis] = true;
        } else {
          std::swap(t.axes[axis], t.axes[(axis + 1 + static_cast<int>(r.below(dim - 1))) % dim]);
        }
        break;
      }
      case R_TRANSLATION: {
        // Each axis is left out one time in four, so that a case is also
        // moved along one axis alone. When the draw leaves out every axis
        // (one attempt in 16 in two dimensions, in 64 in three) there is
        // nothing to apply, which says nothing about the case: counted
        // apart from the attempts for which no exact translation was found
        // on the axes that were tried.
        bool tried = false, any = false;
        for (int a = 0; a < dim; a++) {
          if (r.below(4) != 0) {
            tried = true;
            t.shift[a] = exact_shift(pred, c, a, r);
          }
          any = any || t.shift[a] != 0.0;
        }
        const int counted = zero_relation >= 0 ? zero_relation : R_TRANSLATION;
        if (runs(counted)) {
          Translations& count = translations_[pred];
          count.attempted++;
          if (!tried) {
            count.no_axis++;
          } else if (!any) {
            count.not_found++;
            tally(counted, pred).not_exact++;
          }
        }
        if (!any) return true;
        break;
      }
      case R_COMPOSITE: {
        // Any permutation of the points, any permutation of the axes, any
        // set of negated axes, and a power of two three times out of four.
        const std::array<int, 5>& p = permutations[r.below(permutations.size())];
        const std::array<int, 5>& q = axis_permutations[r.below(axis_permutations.size())];
        const int set = static_cast<int>(r.below(num_axis_sets));
        for (int i = 0; i < n; i++) t.points[i] = p[i];
        for (int a = 0; a < dim; a++) {
          t.axes[a] = q[a];
          t.negate[a] = (set >> a) & 1;
        }
        const int which = static_cast<int>(r.below(4));
        const int k = which < 3 && scalable ? some_scale(which) : 0;
        t.scale[0] = t.scale[1] = t.scale[2] = k;
        break;
      }
      default: {  // R_PLANE_LIFT
        if (pred != ORIENT2D && pred != INCIRCLE) return false;
        if (runs(R_PLANE_LIFT)) plane_lift(origin, turn++, r);
        return true;
      }
    }
    transformed(kind, t);
    return true;
  };

  if (is_sign(origin.outcome.sign)) {
    const bool wide = scalable && extent.highest - extent.lowest > plan.wide_width;
    if (wide) {
      wide_cases_[pred]++;
      int applied = 0;
      for (int tries = 0; applied < plan.wide && tries < 2 * WIDE_SCHEDULE_LENGTH; tries++) {
        applied += one(WIDE_SCHEDULE[wide_turns_[pred]++ % WIDE_SCHEDULE_LENGTH]);
      }
    } else {
      for (int kind = 0; kind < NUM_KINDS; kind++) {
        for (int j = 0; j < plan.counts[kind]; j++) one(kind);
      }
    }
    for (int j = 0; j < more_translations; j++) one(R_TRANSLATION);
    if (pred == INCIRCLE && runs(R_PARABOLOID)) paraboloid(origin);
  }

  if (runs(R_NOT_FINITE) && index % 16 == 0) not_finite(pred, c, r);

  if (options_.count_wrong_signs) {
    const bool flagged = violations_ != violations_before;
    if (origin.outcome.sign != oracle_sign(pred, c)) {
      wrong_cases_[pred]++;
      if (flagged) wrong_cases_flagged_[pred]++;
    } else if (flagged) {
      right_cases_flagged_[pred]++;
    }
  }
  return origin.outcome;
}

void Driver::anchors() {
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    if (!wanted(pred)) continue;
    source_ = "the anchors";
    if (runs(R_ANCHOR)) check(R_ANCHOR, pred, pred, ANCHORS[p], 1, nullptr);
    exercise(pred, ANCHORS[p], CONSTRUCTED_PLAN[p], -1);
  }
}

void Driver::corpus() {
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    if (!wanted(pred)) continue;
    for_each_case_of(pred, options_.cases_per_generator,
                     [&](const Generator& generator, const double* c) {
                       source_ = generator.name;
                       exercise(pred, c, CORPUS_PLAN[pred], -1);
                     });
  }
}

void Driver::constructed() {
  long counts[NUM_PREDS];
  for (int p = 0; p < NUM_PREDS; p++) {
    counts[p] = wanted(static_cast<Pred>(p))
                    ? std::max(1L, static_cast<long>(CONSTRUCTED_CASES[p] * size()))
                    : 0;
  }
  for_each_metamorphic_case(counts, [&](const MetamorphicFamily& family,
                                        const MetamorphicCase& one) {
    const Pred pred = family.pred;
    source_ = family.name;
    const int zero_relation =
        family.promise == Promise::ZERO ? R_ZERO + static_cast<int>(family.zero_kind) : -1;
    const Outcome outcome =
        exercise(pred, one.coords, CONSTRUCTED_PLAN[pred], zero_relation, family.translations);
    if (family.promise == Promise::LAST_POINT_SIDE && runs(R_CIRCLE_SIDE)) {
      // The other points are on a circle (sphere) and the side of the last
      // point is known: incircle (insphere) has that side's sign times the
      // sign of orient2d (orient3d) of the other points.
      const Pred base = pred == INCIRCLE ? ORIENT2D : ORIENT3D;
      const Origin origin = {base, one.coords, call(base, one.coords, true, true)};
      if (is_sign(origin.outcome.sign)) {
        check(R_CIRCLE_SIDE, pred, pred, one.coords, one.side * origin.outcome.sign, &origin);
      }
    }
    if (family_deciders_.empty() || family_deciders_.back().name != family.name) {
      family_deciders_.push_back({family.name, {}});
    }
    family_deciders_.back().cases[outcome.decider]++;
  });
}

bool Driver::report(double corpus_seconds, double seconds) {
  const bool is_library = subject_.has_deciders;
  std::vector<std::string> failures;
  auto fail = [&](const std::string& what) { failures.push_back(what); };

  std::printf("subject: %s (%s)\n", subject_.name, subject_.description);
  std::printf("corpus: %s, %ld cases per generator; %lld cases (%lld of them wide ones, with "
              "fewer transformations), %lld calls compared, %.1f seconds (the corpus %.1f, the "
              "constructed cases %.1f)\n\n",
              options_.tier_name, options_.cases_per_generator,
              cases_[0] + cases_[1] + cases_[2] + cases_[3],
              wide_cases_[0] + wide_cases_[1] + wide_cases_[2] + wide_cases_[3], calls_, seconds,
              corpus_seconds, seconds - corpus_seconds);
  std::printf(
      "tested       comparisons of a returned sign with the sign the relation requires\n"
      "nonzero      of those, the required sign was +1 or -1\n"
      "other stage  of every fourth comparison, for which the test-only build is asked what "
      "decided: the two calls compared were decided by different stages of the library\n"
      "not exact    transformations that were not applied: not exact for the case\n\n");
  std::printf("%-21s %-9s %10s %10s %11s %10s %10s\n", "relation", "predicate", "tested",
              "nonzero", "other stage", "not exact", "violations");
  for (int relation = 0; relation < NUM_RELATIONS; relation++) {
    for (int p = 0; p < NUM_PREDS; p++) {
      const Pred pred = static_cast<Pred>(p);
      const Tally& t = tally(relation, pred);
      if (t.tested == 0 && t.not_exact == 0) continue;
      std::printf("%-21s %-9s %10lld %10lld %11lld %10lld %10lld", RELATION_NAME[relation],
                  PRED_NAME[p], t.tested, t.nonzero, t.other_decider, t.not_exact, t.violations);
      if (t.violations) {
        std::printf("  the first in case %lld (%s)", t.first_violation_case,
                    t.first_violation_source.c_str());
      }
      std::printf("\n");
      // What a negative control has to show, per relation and predicate.
      if (!options_.expect_violations || t.tested == 0) continue;
      const std::string cell = std::string(RELATION_NAME[relation]) + " for " + PRED_NAME[p];
      if (subject_.name == std::string("negated")) {
        // The opposite sign everywhere: the anchors are violated, and nothing
        // else is. That is the limit of what relations between calls can see.
        if (relation == R_ANCHOR && t.violations == 0) {
          fail("negative control: the negated library was not caught by the anchor of " +
               std::string(PRED_NAME[p]));
        }
        if (relation != R_ANCHOR && t.violations != 0) {
          fail("negative control: the negated library violates " + cell +
               ", which a relation between two calls of it cannot do");
        }
      } else if (relation != R_ANCHOR && t.violations == 0) {
        fail("negative control: no violation of " + cell);
      }
    }
    // A relation that tested too little is a failure of the test.
    if (!is_library || !runs(relation)) continue;
    for (int p = 0; p < NUM_PREDS; p++) {
      const Pred pred = static_cast<Pred>(p);
      if (!wanted(pred) || MINIMUMS[relation].tested[p] < 0) continue;
      const Tally& t = tally(relation, pred);
      // The counts grow with the corpus, and so do their minimums. Not those
      // of the anchors: there is one anchor per predicate in every tier.
      const double scale = relation == R_ANCHOR ? 1.0 : size();
      const long long need[3] = {static_cast<long long>(MINIMUMS[relation].tested[p] * scale),
                                 static_cast<long long>(MINIMUMS[relation].nonzero[p] * scale),
                                 static_cast<long long>(MINIMUMS[relation].other_decider[p] * scale)};
      const long long have[3] = {t.tested, t.nonzero, t.other_decider};
      const char* const what[3] = {"comparisons", "comparisons that require a nonzero sign",
                                   "comparisons of calls decided by different stages"};
      for (int k = 0; k < 3; k++) {
        if (have[k] >= need[k]) continue;
        fail(std::string(RELATION_NAME[relation]) + ", " + PRED_NAME[p] + ": " +
             std::to_string(have[k]) + " " + what[k] + ", at least " + std::to_string(need[k]) +
             " are required");
      }
    }
  }

  if (!reports_.empty() && !options_.expect_violations) {
    std::printf("\nThe first violations:\n");
    for (const std::string& text : reports_) std::printf("%s", text.c_str());
  }

  // The inputs must be the recorded ones: for the library, on the whole quick
  // tier (every relation). Hashes that were recorded for another corpus are
  // a failure, not a comparison that is left out (recorded_inputs_failure()).
  const Tier* quick = find_tier("quick");
  const bool recorded_run = is_library && options_.relation < 0 && quick &&
                            options_.cases_per_generator == quick->cases_per_generator;
  std::printf("\nHashes of the inputs%s:\n",
              recorded_run ? " (must be the recorded ones)"
                           : " (not compared: recorded for the library on the whole quick tier)");
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!wanted(static_cast<Pred>(p))) continue;
    const InputHashes found = {case_hash_[p].value(), compared_hash_[p].value()};
    std::printf("    %-9s cases %016llx, compared inputs %016llx\n", PRED_NAME[p],
                static_cast<unsigned long long>(found.cases),
                static_cast<unsigned long long>(found.compared));
    if (!recorded_run) continue;
    const std::string failure = recorded_inputs_failure(
        PRED_NAME[p], quick->corpus_hash, RECORDED_FOR_CORPUS, found, RECORDED_INPUTS[p]);
    if (!failure.empty()) fail(failure);
  }

  // The translations: what became of every attempt. Each one for which
  // exact_shift() found an exact translation was applied and compared (one
  // comparison of the translation relation, or of the zero family of the
  // case): apply() checks every sum again, and the two must agree.
  std::printf("\nTranslations, the zero families included: attempts; of them, every axis left "
              "out by the draw (each axis one time in four: nothing to apply); no exact "
              "translation found on the axes that were tried (the \"not exact\" of the table); "
              "applied and compared\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    const Translations& count = translations_[p];
    if (count.attempted == 0) continue;
    const long long found = count.attempted - count.no_axis - count.not_found;
    long long compared = tally(R_TRANSLATION, pred).tested;
    for (int kind = 0; kind < NUM_ZERO_KINDS; kind++) {
      compared += tally(R_ZERO + kind, pred).made_by[R_TRANSLATION];
    }
    std::printf("    %-9s %lld attempts: %lld every axis left out, %lld none found, %lld "
                "applied\n",
                PRED_NAME[p], count.attempted, count.no_axis, count.not_found, compared);
    if (found != compared) {
      fail(std::string(PRED_NAME[p]) + ": exact_shift() found " + std::to_string(found) +
           " exact translations and " + std::to_string(compared) +
           " were applied and compared: the two checks of exactness disagree");
    }
  }

  // Every permutation of the points was applied.
  std::printf("\nPermutations of the points: every one of them was applied, the least used one "
              "to this many cases\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    if (!wanted(pred) || !runs(R_PERMUTATION)) continue;
    const int count = static_cast<int>(permutations_of(NUM_POINTS[p]).size());
    long long least = permutation_uses_[p][1];
    for (int which = 1; which < count; which++) least = std::min(least, permutation_uses_[p][which]);
    std::printf("    %-9s %3d permutations, %lld\n", PRED_NAME[p], count - 1, least);
    if (least < static_cast<long long>(100 * size())) {
      fail(std::string(PRED_NAME[p]) + ": a permutation of the points was applied to " +
           std::to_string(least) + " cases only");
    }
  }

  // Zero by construction: what the compared inputs were.
  std::printf("\nZero by construction: the inputs that had to return zero were\n");
  for (int kind = 0; kind < NUM_ZERO_KINDS; kind++) {
    for (int p = 0; p < NUM_PREDS; p++) {
      const Tally& t = tally(R_ZERO + kind, static_cast<Pred>(p));
      if (t.tested == 0) continue;
      std::printf("    %-21s %-9s the case itself %lld", RELATION_NAME[R_ZERO + kind],
                  PRED_NAME[p], t.made_by[NUM_TRANSFORMATIONS]);
      for (int made = 0; made < NUM_TRANSFORMATIONS; made++) {
        if (t.made_by[made]) std::printf(", %s %lld", RELATION_NAME[made], t.made_by[made]);
      }
      std::printf("\n");
    }
  }

  if (is_library) {
    std::printf("\nWhich stage decided the two calls of a comparison. \"X > Y n\": n comparisons "
                "of a call decided by X (\"-\": no call, known by construction, or the same "
                "input) with a call decided by Y.\n"
                "A0 A B Bx C D: the stages of 1996. A0z: orient2d, two zero products. Ar: the "
                "first filter after the domain check. I1 to I5, Iw: the tiers of the integer "
                "stage. nf: not finite.\n");
    for (int relation = 0; relation < NUM_RELATIONS; relation++) {
      for (int p = 0; p < NUM_PREDS; p++) {
        const Tally& t = tally(relation, static_cast<Pred>(p));
        if (t.tested == 0) continue;
        std::printf("%s, %s:\n", RELATION_NAME[relation], PRED_NAME[p]);
        std::printf("    (the stage of the second call was asked for %lld of %lld comparisons",
                    t.stage_known, t.tested);
        // Of those, the comparisons of two calls, and how many of them say
        // nothing about what is behind the first filter (for orient2d: its
        // first test), because it decided both calls.
        long long two_calls = 0, both_first = 0;
        for (int from = 0; from < NUM_DECIDERS; from++) {
          if (from == DECIDER_NONE) continue;
          for (int to = 0; to < NUM_DECIDERS; to++) two_calls += t.deciders[from][to];
        }
        for (const Decider from : FIRST_FILTER) {
          for (const Decider to : FIRST_FILTER) both_first += t.deciders[from][to];
        }
        if (two_calls != 0) {
          std::printf("; %lld of those are between two calls: the first filter decided both in "
                      "%lld, different stages decided them in %lld",
                      two_calls, both_first, t.other_decider);
        }
        std::printf(")\n");
        for (int from = 0; from < NUM_DECIDERS; from++) {
          bool any = false;
          for (int to = 0; to < NUM_DECIDERS; to++) {
            if (t.deciders[from][to] == 0) continue;
            if (!any) std::printf("    %-3s >", DECIDER_NAME[from]);
            std::printf("%s %s %lld", any ? "," : "", DECIDER_NAME[to], t.deciders[from][to]);
            any = true;
          }
          if (any) std::printf("\n");
        }
      }
    }
    std::printf("\nThe constructed cases: which stage decided the case itself\n");
    for (const FamilyDeciders& family : family_deciders_) {
      std::printf("    %-36s", family.name.c_str());
      for (int d = 0; d < NUM_DECIDERS; d++) {
        if (family.cases[d]) std::printf(" %s %lld", DECIDER_NAME[d], family.cases[d]);
      }
      std::printf("\n");
    }
    if (hook_value_differences_) {
      fail("the test-only build returned another value than the shipped library on " +
           std::to_string(hook_value_differences_) + " calls: the stages reported are not those "
           "of the shipped calls");
    }
    if (hook_not_nan_) {
      fail("the test-only build returned no NaN for a coordinate that is not finite on " +
           std::to_string(hook_not_nan_) + " calls");
    }
    if (unknown_deciders_) {
      fail("the test-only build did not say what decided " + std::to_string(unknown_deciders_) +
           " calls");
    }
  }

  if (options_.count_wrong_signs) {
    std::printf("\nAgainst the exact oracle (analysis only): cases whose own sign is wrong, how "
                "many of them had a violated relation, and cases with the right sign and a "
                "violated relation (a transformed call was wrong)\n");
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!wanted(static_cast<Pred>(p))) continue;
      std::printf("    %-9s %lld cases, %lld wrong, %lld of them flagged; %lld right and flagged\n",
                  PRED_NAME[p], cases_[p], wrong_cases_[p], wrong_cases_flagged_[p],
                  right_cases_flagged_[p]);
    }
  }

  std::printf("\n%lld violations\n", violations_);
  if (options_.expect_violations) {
    if (failures.empty()) std::printf("negative control: violated as expected\n");
  } else if (violations_ != 0) {
    fail(std::to_string(violations_) + " violations");
  }
  for (const std::string& failure : failures) std::printf("FAIL: %s\n", failure.c_str());
  return failures.empty();
}

// The helpers of this test, on inputs whose answer is known.
bool self_test() {
  bool ok = true;
  auto require = [&](bool condition, const char* what) {
    if (!condition) {
      std::printf("SELF-TEST FAILED: %s\n", what);
      ok = false;
    }
  };
  double x;
  require(exact_sum(1.0, 0x1p-52, &x) && x == 1.0 + 0x1p-52, "1 + 2^-52 is exact");
  require(!exact_sum(1.0, 0x1p-53, &x), "1 + 2^-53 is not exact");
  require(!exact_sum(0x1p53, 1.0, &x), "2^53 + 1 is not exact");
  require(exact_sum(0x1p-1074, 0x1p-1074, &x) && x == 0x1p-1073, "subnormal sums are exact");
  require(exact_sum(-0x1p-1022, 0x1p-1074, &x), "a sum in the subnormal range is exact");
  require(!exact_sum(0x1.fffffffffffffp1023, 0x1.fffffffffffffp1023, &x), "an overflow is not exact");
  require(exact_scale(3.0, -1075, &x) == false, "3 * 2^-1075 loses a bit");
  require(exact_scale(0x1p-1022, -52, &x) && x == 0x1p-1074, "2^-1022 * 2^-52 is exact");
  require(!exact_scale(0x1.8p-1022, -52, &x), "1.5 * 2^-1074 is not a double");
  require(!exact_scale(1.0, 1024, &x), "2^1024 is not a double");
  require(exact_scale(0x1.fffffffffffffp0, 1023, &x), "the largest double is reached exactly");
  require(exact_square(3.0, &x) && x == 9.0, "3^2 is exact");
  require(exact_square(0x1.fffffep25, &x), "a 26-bit number has an exact square");
  require(!exact_square(0x1.0000001p0, &x), "(1 + 2^-28)^2 is not a double");
  require(!exact_square(0x1p600, &x), "squares that overflow are refused");
  const int identity[5] = {0, 1, 2, 3, 4}, exchange[5] = {1, 0, 2, 3, 4}, cycle[5] = {1, 2, 0, 3, 4};
  require(permutation_sign(identity, 5) == 1 && permutation_sign(exchange, 5) == -1 &&
              permutation_sign(cycle, 5) == 1,
          "the identity and a 3-cycle are even, an exchange is odd");
  // The sign is multiplicative, over all pairs of permutations of 4.
  const std::vector<std::array<int, 5>>& permutations = permutations_of(4);
  int even = 0;
  for (const std::array<int, 5>& p : permutations) {
    even += permutation_sign(p.data(), 4) == 1;
    for (const std::array<int, 5>& q : permutations) {
      const int product[4] = {p[q[0]], p[q[1]], p[q[2]], p[q[3]]};
      require(permutation_sign(product, 4) ==
                  permutation_sign(p.data(), 4) * permutation_sign(q.data(), 4),
              "the sign of a product of permutations is the product of the signs");
    }
  }
  require(permutations.size() == 24 && even == 12, "half of the 24 permutations of 4 are even");
  require(permutations_of(3).size() == 6 && permutations_of(5).size() == 120 &&
              permutations_of(2).size() == 2,
          "3!, 5! and 2! permutations");
  require(adjacent_double(1.0, true) == 1.0 + 0x1p-52 && adjacent_double(1.0, false) == 1.0 - 0x1p-53 &&
              adjacent_double(0.0, true) == 0x1p-1074 && adjacent_double(-0.0, false) == -0x1p-1074,
          "adjacent doubles");
  require(shewchuk_test_c_sign_not_finite() == NOT_FINITE && shewchuk::sign_not_finite == NOT_FINITE,
          "one value for 'not finite' in C and in C++");

  // The recorded inputs: only the recorded hashes of the recorded corpus
  // pass. For another corpus the comparison is not left out: it fails, and
  // says which values to record.
  const InputHashes recorded = {0x11, 0x22}, other_cases = {0x33, 0x22}, other_compared = {0x11, 0x33};
  require(recorded_inputs_failure("p", 7, 7, recorded, recorded).empty(),
          "the recorded inputs of the recorded corpus pass");
  require(!recorded_inputs_failure("p", 7, 7, other_cases, recorded).empty() &&
              !recorded_inputs_failure("p", 7, 7, other_compared, recorded).empty(),
          "other cases, or other compared inputs, than the recorded ones are a failure");
  require(!recorded_inputs_failure("p", 8, 7, recorded, recorded).empty() &&
              !recorded_inputs_failure("p", 8, 7, other_cases, recorded).empty(),
          "hashes recorded for another corpus are a failure, whatever the inputs of the run");
  const std::string to_record = recorded_inputs_failure("p", 8, 7, other_cases, recorded);
  require(to_record.find("RECORDED_FOR_CORPUS = 0x0000000000000008ull") != std::string::npos &&
              to_record.find("{0x0000000000000033ull, 0x0000000000000022ull}") != std::string::npos,
          "the failure for another corpus says which values to record");

  // for_each_case_of() streams what for_each_case() streams.
  std::vector<double> whole[NUM_PREDS], parts[NUM_PREDS];
  for_each_case(16, [&](const Generator& generator, const double* c) {
    whole[generator.pred].insert(whole[generator.pred].end(), c, c + NUM_COORDS[generator.pred]);
  });
  for (int p = 0; p < NUM_PREDS; p++) {
    for_each_case_of(static_cast<Pred>(p), 16, [&](const Generator& generator, const double* c) {
      parts[p].insert(parts[p].end(), c, c + NUM_COORDS[generator.pred]);
    });
    bool same = !whole[p].empty() && whole[p].size() == parts[p].size();
    for (std::size_t i = 0; same && i < whole[p].size(); i++) {
      same = bits_of(whole[p][i]) == bits_of(parts[p][i]);
    }
    require(same, "for_each_case_of() streams the cases that for_each_case() streams");
  }
  return ok;
}

void usage() {
  std::printf("usage: test_metamorphic [quick|deep] [--cases-per-generator N] [--predicate NAME]\n"
              "                        [--relation NAME] [--subject NAME] [--expect-violations]\n"
              "                        [--count-wrong-signs] [--list]\n");
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  const Tier* tier = find_tier("quick");
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (find_tier(arg.c_str())) {
      tier = find_tier(arg.c_str());
    } else if (arg == "--cases-per-generator" && has_value) {
      options.cases_per_generator = std::atol(argv[++i]);
      options.tier_name = "custom";
      if (options.cases_per_generator < 1) return usage(), 2;
    } else if (arg == "--predicate" && has_value) {
      i++;
      for (int p = 0; p < NUM_PREDS; p++) {
        if (std::strcmp(argv[i], PRED_NAME[p]) == 0) options.predicate = p;
      }
      if (options.predicate < 0) return usage(), 2;
    } else if (arg == "--relation" && has_value) {
      i++;
      for (int r = 0; r < NUM_RELATIONS; r++) {
        if (std::strcmp(argv[i], RELATION_NAME[r]) == 0) options.relation = r;
      }
      if (options.relation < 0) return usage(), 2;
    } else if (arg == "--subject" && has_value) {
      i++;
      options.subject = nullptr;
      for (const Subject& subject : SUBJECTS) {
        if (std::strcmp(argv[i], subject.name) == 0) options.subject = &subject;
      }
      if (!options.subject) return usage(), 2;
    } else if (arg == "--expect-violations") {
      options.expect_violations = true;
    } else if (arg == "--count-wrong-signs") {
      options.count_wrong_signs = true;
    } else if (arg == "--list") {
      for (int r = 0; r < NUM_RELATIONS; r++) {
        std::printf("%-21s %s\n", RELATION_NAME[r], RELATION_WHAT[r]);
      }
      return 0;
    } else {
      return usage(), 2;
    }
  }
  if (options.cases_per_generator == 0) {
    options.cases_per_generator = tier->cases_per_generator;
    options.tier_name = tier->name;
  }

  initialize_implementations();
  if (!self_test()) {
    std::printf("FAIL\n");
    return 1;
  }
  const auto start = std::chrono::steady_clock::now();
  Driver driver(options);
  driver.anchors();
  driver.corpus();
  const double corpus_seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  driver.constructed();
  const double seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  const bool ok = driver.report(corpus_seconds, seconds);
  std::printf("%s\n", ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}
