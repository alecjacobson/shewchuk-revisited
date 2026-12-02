// EXPERIMENT (issue 91): first filters in binary32 ("float") arithmetic.
//
// Not part of the library and not used by it. The question the experiment
// asks is whether a filter that narrows binary64 input to binary32, decides
// what it can there, and passes the rest on, could pay. This header holds the
// filters; docs/float-filter.md has the derivation of their error bounds,
// line by line, and what was measured.
//
// ONE FILTER, TWO VARIANTS. Every predicate is the sign of a determinant
// det(d) of coordinate differences d_i = a_i - c_i (exact, real numbers).
// The filter works on binary32 values t_i that approximate them,
//
//     |t_i - d_i| <= rho |t_i| + alpha,          rho = u + v + u v,
//
// with u = 2^-24 and v = 2^-53 the unit roundoffs of binary32 and binary64.
// It evaluates the determinant and its permanent (the same expression with
// every term made positive) in binary32, as the library's first filter does
// in binary64, and certifies the sign of its estimate if
//
//     |det| > errbound   and   |det| is finite,
//     errbound = (c * permanent + (K * alpha) * W) + tau,
//     W = (max_i |t_i| + alpha)^(degree - 1).
//
// The two variants differ only in where the t_i come from, and so in alpha:
//
//   D  "differences narrowed": t_i = (float)(a_i - c_i), the subtraction in
//      binary64. alpha = ALPHA_DIFFERENCES = 2^-148, a constant: it accounts
//      for a difference that is converted into the subnormal range of
//      binary32, and for products that underflow.
//   C  "coordinates narrowed": every coordinate x of a point set is replaced
//      once by x' = (float)(x - origin), the subtraction in binary64, with
//      one origin per axis for the whole set; then t_i = a'_i - c'_i in
//      binary32. alpha = alpha_of_radius(R), about 2^-23 R, with R a bound on
//      the magnitudes |x'| of the set: the conversion error of a coordinate
//      is relative to its distance from the origin, not to the difference.
//
// WHEN THE FILTER REFUSES ("cannot tell"). Besides |det| <= errbound: when
// det or errbound is not finite. An overflow anywhere (in a difference, in a
// conversion, in a product or a sum of the determinant, of the permanent or
// of W) makes the value an infinity, and an infinity never turns back into a
// finite number in the operations that follow, so a finite det and a finite
// errbound show that nothing overflowed. Underflow is not refused, it is
// paid for: tau, and the 2^-149 inside alpha, bound what products rounded in
// the subnormal range can have lost. Nothing else is needed: the bound holds
// for every finite binary64 input (docs/float-filter.md, Theorem).
//
// STATUS. The derivation is written down and the tests check it against the
// exact determinant (tests/test_float_filter.cpp). It has NOT had the
// independent proof review that a filter of the shipped library gets
// (CONTRIBUTING.md, "The proof gate").
//
// The arithmetic must be compiled as written: one correctly rounded binary32
// operation per operator, no fused multiply-add, no reassociation, no
// extended precision. Every target that includes this header links
// shewchuk_strict_fp (through shewchuk_test_support).
#pragma once

#if defined(__FAST_MATH__) || defined(__ASSOCIATIVE_MATH__) || defined(__RECIPROCAL_MATH__) || \
    defined(__ARM_FP_FAST) || defined(_M_FP_FAST)
#error "the float filters are not sound under fast-math style floating-point flags"
#endif
#if defined(_M_FP_CONTRACT)
#error "the float filters are not sound when the compiler may contract a*b+c (MSVC /fp:contract)"
#endif

#include <cfloat>
#if FLT_RADIX != 2 || FLT_MANT_DIG != 24 || DBL_MANT_DIG != 53
#error "the float filters assume IEEE 754 binary32 and binary64"
#endif
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
#error "the float filters need binary32 arithmetic without extended precision"
#endif

#include <cmath>
#include <limits>

#include "constants.h"
#include "predicate_ids.h"

namespace shewchuk_bench {
namespace float_filter {

static_assert(std::numeric_limits<float>::is_iec559 && std::numeric_limits<float>::digits == 24 &&
                  std::numeric_limits<float>::min_exponent == -125 &&
                  std::numeric_limits<float>::has_denorm == std::denorm_present,
              "the float filters assume IEEE 754 binary32 with gradual underflow");

// The unit roundoff of binary32: one correctly rounded operation whose result
// is a normal number has a relative error of at most u.
inline constexpr float u = 0x1p-24f;
// The largest absolute error of a product, or of a conversion from binary64,
// that is rounded in the subnormal range: half the spacing 2^-149 there.
// (Not a binary32 number; it appears only in the derivation.)
inline constexpr double eta0 = 0x1p-150;

// ---------------------------------------------------------------------------
// The derivation, as code (docs/float-filter.md, sections 2 to 4). What the
// analysis knows about one value of a filter:
//
//   |computed - exact| <= ((1 + u)^depth - 1) * Abs + underflow,
//
// where Abs is the value of the "absolute expression" (every input replaced
// by its magnitude, every subtraction by an addition), a polynomial with
// `monomials` terms of degree `degree`, and
//
//   underflow <= (1 + u)^(2 depth) * eta0 * (tiny[0] + tiny[1] B + tiny[2] B^2 + tiny[3] B^3)
//
// with B the largest magnitude of an input. The rules are the lemmas of the
// page; the predicates below mirror the expressions of the filters term by
// term, in the order the code adds them.
// ---------------------------------------------------------------------------
namespace derivation {

struct Value {
  int depth;
  int degree;
  int monomials;
  int tiny[4];
};

constexpr int larger(int a, int b) { return a > b ? a : b; }

// An input: exact.
constexpr Value input() { return {0, 1, 1, {0, 0, 0, 0}}; }
// |x|: the same bounds.
constexpr Value absolute(Value x) { return x; }
// x + y or x - y (Lemma 2). A sum is exact where it is rounded in the
// subnormal range, so it adds no underflow term of its own.
constexpr Value sum(Value x, Value y) {
  Value r{larger(x.depth, y.depth) + 1, x.degree, x.monomials + y.monomials, {0, 0, 0, 0}};
  for (int j = 0; j < 4; j++) r.tiny[j] = x.tiny[j] + y.tiny[j];
  return r;
}
// x * y (Lemma 3). The underflow of x is multiplied by |y| <= y.monomials *
// B^y.degree, that of y by |x|, and the product adds eta0 of its own. (The
// product of the two underflow terms is covered by the slack of
// underflow_constant() below.)
constexpr Value product(Value x, Value y) {
  Value r{x.depth + y.depth + 1, x.degree + y.degree, x.monomials * y.monomials, {1, 0, 0, 0}};
  for (int j = 0; j < 4; j++) {
    if (x.tiny[j] != 0) r.tiny[j + y.degree] += x.tiny[j] * y.monomials;
    if (y.tiny[j] != 0) r.tiny[j + x.degree] += y.tiny[j] * x.monomials;
  }
  return r;
}

struct Shape {
  Value det, permanent;
};

constexpr Shape orient2d_shape() {
  const Value d = input();
  const Value detleft = product(d, d), detright = product(d, d);
  return {sum(detleft, detright), sum(absolute(detleft), absolute(detright))};
}
constexpr Shape orient3d_shape() {
  const Value d = input();
  const Value p = product(d, d);
  const Value minor = sum(p, p), plus = sum(absolute(p), absolute(p));
  const Value term = product(d, minor), plus_term = product(plus, absolute(d));
  return {sum(sum(term, term), term), sum(sum(plus_term, plus_term), plus_term)};
}
constexpr Shape incircle_shape() {
  const Value d = input();
  const Value p = product(d, d);
  const Value minor = sum(p, p), plus = sum(absolute(p), absolute(p));
  const Value lift = sum(product(d, d), product(d, d));
  const Value term = product(lift, minor), plus_term = product(plus, lift);
  return {sum(sum(term, term), term), sum(sum(plus_term, plus_term), plus_term)};
}
constexpr Shape insphere_shape() {
  const Value d = input();
  const Value p = product(d, d);
  const Value minor2 = sum(p, p);
  const Value zm = product(d, minor2);
  const Value minor3 = sum(sum(zm, zm), zm);
  const Value lift = sum(sum(product(d, d), product(d, d)), product(d, d));
  const Value term = product(lift, minor3);
  const Value det = sum(sum(term, term), sum(term, term));
  const Value plus2 = sum(absolute(p), absolute(p));
  const Value plus3_term = product(plus2, absolute(d));
  const Value plus3 = sum(sum(plus3_term, plus3_term), plus3_term);
  const Value plus_term = product(plus3, lift);
  return {det, sum(sum(sum(plus_term, plus_term), plus_term), plus_term)};
}

// The underflow terms of det and of the permanent together are at most
// underflow_constant() * eta0 * max(1, B)^(degree - 2) (section 4): the
// polynomial at B = 1, plus one for the factors (1 + u)^(2 depth), for the
// products of two underflow terms and for the share of the permanent's.
constexpr int underflow_constant(Value v) {
  return v.tiny[0] + v.tiny[1] + v.tiny[2] + v.tiny[3] + 1;
}
// The polynomial has degree at most degree - 2: an underflow error is
// multiplied by at most degree - 2 further inputs.
constexpr bool underflow_degree_ok(Value v) {
  for (int j = 0; j < 4; j++) {
    if (v.tiny[j] != 0 && j > v.degree - 2) return false;
  }
  return true;
}

// (1 + x)^k for the checks below, in binary64. Every check compares numbers
// that differ by more than 2^-30 of their size, and a handful of binary64
// operations are off by less than 2^-48.
constexpr double power(double base, int k) {
  double r = 1.0;
  for (int i = 0; i < k; i++) r *= base;
  return r;
}
inline constexpr double ud = 0x1p-24, vd = 0x1p-53, rho = ud + vd + ud * vd;
inline constexpr double margin = 1.0 + 0x1p-40;

// The smallest relative constant the derivation allows (section 5):
//   ((1+u)^k_det - 1 + (1+rho)^degree - 1) / (1-u)^(k_permanent + 3).
constexpr double relative_constant(Shape s) {
  return (power(1.0 + ud, s.det.depth) - 1.0 + power(1.0 + rho, s.det.degree) - 1.0) /
         power(1.0 - ud, s.permanent.depth + 3);
}

}  // namespace derivation

// The constants of one predicate's filter.
struct Constants {
  float c;    // times the permanent: rounding, and the relative part of the input error
  float K;    // times alpha * W: the absolute part of the input error
  float tau;  // underflow
};

// c = (a + b u) u, written like the constants of the 1996 code.
inline constexpr Constants ORIENT2D = {(4.0f + 24.0f * u) * u, 5.0f, 0x1p-140f};
inline constexpr Constants ORIENT3D = {(8.0f + 80.0f * u) * u, 19.0f, 0x1p-140f};
inline constexpr Constants INCIRCLE = {(11.0f + 144.0f * u) * u, 49.0f, 0x1p-140f};
inline constexpr Constants INSPHERE = {(16.0f + 320.0f * u) * u, 361.0f, 0x1p-140f};

inline constexpr const Constants& constants_of(shewchuk_test::Pred pred) {
  return pred == shewchuk_test::ORIENT2D   ? ORIENT2D
         : pred == shewchuk_test::ORIENT3D ? ORIENT3D
         : pred == shewchuk_test::INCIRCLE ? INCIRCLE
                                           : INSPHERE;
}

// Variant D: |t - d| <= rho |t| + (1 + v) eta0 for a difference converted
// from binary64 (section 3), and the filter needs alpha >= that + 2 eta0.
inline constexpr float ALPHA_DIFFERENCES = 0x1p-148f;
static_assert(static_cast<double>(ALPHA_DIFFERENCES) >= (1.0 + derivation::vd) * eta0 + 2.0 * eta0);

// Variant C: alpha for a point set whose narrowed coordinates x' all have
// |x'| <= radius. Section 3 needs
//     alpha >= 2 rho radius + (2 (1 + v) + 2) eta0,
// and this is at least that: fl(radius * C) >= (1 - u) C radius - eta0 with
// (1 - u)^2 C >= 2 rho, and the sum is rounded by at most the factor 1 - u.
// Binary32 arithmetic only, so that hardware without binary64 can compute it.
inline constexpr float ALPHA_PER_RADIUS = 0x1p-23f * (1.0f + 0x1p-20f);
inline constexpr float ALPHA_FLOOR = 0x1p-146f;
static_assert(static_cast<double>(ALPHA_PER_RADIUS) == 0x1p-23 * (1.0 + 0x1p-20));
static_assert(static_cast<double>(ALPHA_PER_RADIUS) * (1.0 - derivation::ud) * (1.0 - derivation::ud) >=
              2.0 * derivation::rho * derivation::margin);
static_assert((1.0 - derivation::ud) * (static_cast<double>(ALPHA_FLOOR) - eta0) >=
              (2.0 * (1.0 + derivation::vd) + 2.0) * eta0);
inline float alpha_of_radius(float radius) { return radius * ALPHA_PER_RADIUS + ALPHA_FLOOR; }

// The code tied to the derivation: a constant that is too small for its
// formula does not compile.
namespace derivation {
constexpr bool consistent(const Constants& k, Shape s, int degree, int monomials, double a,
                          double b) {
  const int n_deg = monomials * degree;
  const int underflow = underflow_constant(s.det);
  return s.det.degree == degree && s.permanent.degree == degree &&
         s.det.monomials == monomials && s.permanent.monomials == monomials &&
         underflow_degree_ok(s.det) && underflow_degree_ok(s.permanent) &&
         underflow_constant(s.permanent) == underflow &&
         // c is the value of its formula, and the formula is large enough.
         static_cast<double>(k.c) == (a + b * ud) * ud &&
         static_cast<double>(k.c) >= relative_constant(s) * margin &&
         // K (1 - u)^(2 degree + 1) >= monomials * degree * (1 + rho)^(degree - 1).
         static_cast<double>(k.K) == n_deg + 1 &&
         static_cast<double>(k.K) * power(1.0 - ud, 2 * degree + 1) >=
             n_deg * power(1.0 + rho, degree - 1) * margin &&
         // The 2 eta0 inside alpha pay for the underflow terms where B >= 1 ...
         2 * n_deg >= underflow &&
         // ... and tau pays for them where B < 1, and for what the three
         // products of the bound itself can lose.
         (1.0 - ud) * static_cast<double>(k.tau) >= (underflow + 3) * eta0 * margin;
}
static_assert(consistent(ORIENT2D, orient2d_shape(), 2, 2, 4.0, 24.0));
static_assert(consistent(ORIENT3D, orient3d_shape(), 3, 6, 8.0, 80.0));
static_assert(consistent(INCIRCLE, incircle_shape(), 4, 12, 11.0, 144.0));
static_assert(consistent(INSPHERE, insphere_shape(), 5, 72, 16.0, 320.0));
// The depths the page states.
static_assert(orient2d_shape().det.depth == 2 && orient2d_shape().permanent.depth == 2);
static_assert(orient3d_shape().det.depth == 5 && orient3d_shape().permanent.depth == 5);
static_assert(incircle_shape().det.depth == 7 && incircle_shape().permanent.depth == 7);
static_assert(insphere_shape().det.depth == 11 && insphere_shape().permanent.depth == 12);
// The underflow constants the page states.
static_assert(underflow_constant(orient2d_shape().det) == 3 &&
              underflow_constant(orient3d_shape().det) == 10 &&
              underflow_constant(incircle_shape().det) == 28 &&
              underflow_constant(insphere_shape().det) == 185);
// The checks have teeth: the next smaller constants fail them.
static_assert(!consistent({(4.0f + 16.0f * u) * u, 5.0f, 0x1p-140f}, orient2d_shape(), 2, 2, 4.0,
                          16.0));
static_assert(!consistent({(16.0f + 320.0f * u) * u, 361.0f, 0x1p-143f}, insphere_shape(), 5, 72,
                          16.0, 320.0));
}  // namespace derivation

// ---------------------------------------------------------------------------
// The arithmetic, written once for every kind of lane: a float, a double, or
// a vector of them (float_filter_kernels.cpp). Each line is one correctly
// rounded operation per lane, in the order of the library's first filters
// (src/predicates.cpp), so a lane of a batch kernel computes what the scalar
// filter computes.
// ---------------------------------------------------------------------------
inline float lane_abs(float x) { return std::fabs(x); }
inline double lane_abs(double x) { return std::fabs(x); }
inline float lane_max(float a, float b) { return a < b ? b : a; }
inline double lane_max(double a, double b) { return a < b ? b : a; }

template <class V>
struct Terms {
  V det, permanent;
};

// acx, acy, bcx, bcy.
template <class V>
inline Terms<V> orient2d_terms(V acx, V acy, V bcx, V bcy) {
  const V detleft = acx * bcy, detright = acy * bcx;
  return {detleft - detright, lane_abs(detleft) + lane_abs(detright)};
}

// t[0..8]: adx, ady, adz, bdx, bdy, bdz, cdx, cdy, cdz.
template <class V>
inline Terms<V> orient3d_terms(const V* t) {
  const V adx = t[0], ady = t[1], adz = t[2], bdx = t[3], bdy = t[4], bdz = t[5];
  const V cdx = t[6], cdy = t[7], cdz = t[8];
  const V bdxcdy = bdx * cdy, cdxbdy = cdx * bdy;
  const V cdxady = cdx * ady, adxcdy = adx * cdy;
  const V adxbdy = adx * bdy, bdxady = bdx * ady;
  const V det = adz * (bdxcdy - cdxbdy) + bdz * (cdxady - adxcdy) + cdz * (adxbdy - bdxady);
  const V permanent = (lane_abs(bdxcdy) + lane_abs(cdxbdy)) * lane_abs(adz) +
                      (lane_abs(cdxady) + lane_abs(adxcdy)) * lane_abs(bdz) +
                      (lane_abs(adxbdy) + lane_abs(bdxady)) * lane_abs(cdz);
  return {det, permanent};
}

// t[0..5]: adx, ady, bdx, bdy, cdx, cdy.
template <class V>
inline Terms<V> incircle_terms(const V* t) {
  const V adx = t[0], ady = t[1], bdx = t[2], bdy = t[3], cdx = t[4], cdy = t[5];
  const V bdxcdy = bdx * cdy, cdxbdy = cdx * bdy;
  const V alift = adx * adx + ady * ady;
  const V cdxady = cdx * ady, adxcdy = adx * cdy;
  const V blift = bdx * bdx + bdy * bdy;
  const V adxbdy = adx * bdy, bdxady = bdx * ady;
  const V clift = cdx * cdx + cdy * cdy;
  const V det = alift * (bdxcdy - cdxbdy) + blift * (cdxady - adxcdy) + clift * (adxbdy - bdxady);
  const V permanent = (lane_abs(bdxcdy) + lane_abs(cdxbdy)) * alift +
                      (lane_abs(cdxady) + lane_abs(adxcdy)) * blift +
                      (lane_abs(adxbdy) + lane_abs(bdxady)) * clift;
  return {det, permanent};
}

// t[0..11]: aex, aey, aez, bex, bey, bez, cex, cey, cez, dex, dey, dez.
// `lifts`, if not null, receives alift ... dlift.
template <class V>
inline Terms<V> insphere_terms(const V* t, V* lifts = nullptr) {
  const V aex = t[0], aey = t[1], aez = t[2], bex = t[3], bey = t[4], bez = t[5];
  const V cex = t[6], cey = t[7], cez = t[8], dex = t[9], dey = t[10], dez = t[11];
  const V aexbey = aex * bey, bexaey = bex * aey;
  const V ab = aexbey - bexaey;
  const V bexcey = bex * cey, cexbey = cex * bey;
  const V bc = bexcey - cexbey;
  const V cexdey = cex * dey, dexcey = dex * cey;
  const V cd = cexdey - dexcey;
  const V dexaey = dex * aey, aexdey = aex * dey;
  const V da = dexaey - aexdey;
  const V aexcey = aex * cey, cexaey = cex * aey;
  const V ac = aexcey - cexaey;
  const V bexdey = bex * dey, dexbey = dex * bey;
  const V bd = bexdey - dexbey;

  const V abc = aez * bc - bez * ac + cez * ab;
  const V bcd = bez * cd - cez * bd + dez * bc;
  const V cda = cez * da + dez * ac + aez * cd;
  const V dab = dez * ab + aez * bd + bez * da;

  const V alift = aex * aex + aey * aey + aez * aez;
  const V blift = bex * bex + bey * bey + bez * bez;
  const V clift = cex * cex + cey * cey + cez * cez;
  const V dlift = dex * dex + dey * dey + dez * dez;
  if (lifts) lifts[0] = alift, lifts[1] = blift, lifts[2] = clift, lifts[3] = dlift;

  const V det = (dlift * abc - clift * dab) + (blift * cda - alift * bcd);

  const V aezplus = lane_abs(aez), bezplus = lane_abs(bez);
  const V cezplus = lane_abs(cez), dezplus = lane_abs(dez);
  const V aexbeyplus = lane_abs(aexbey), bexaeyplus = lane_abs(bexaey);
  const V bexceyplus = lane_abs(bexcey), cexbeyplus = lane_abs(cexbey);
  const V cexdeyplus = lane_abs(cexdey), dexceyplus = lane_abs(dexcey);
  const V dexaeyplus = lane_abs(dexaey), aexdeyplus = lane_abs(aexdey);
  const V aexceyplus = lane_abs(aexcey), cexaeyplus = lane_abs(cexaey);
  const V bexdeyplus = lane_abs(bexdey), dexbeyplus = lane_abs(dexbey);
  const V permanent =
      ((cexdeyplus + dexceyplus) * bezplus + (dexbeyplus + bexdeyplus) * cezplus +
       (bexceyplus + cexbeyplus) * dezplus) *
          alift +
      ((dexaeyplus + aexdeyplus) * cezplus + (aexceyplus + cexaeyplus) * dezplus +
       (cexdeyplus + dexceyplus) * aezplus) *
          blift +
      ((aexbeyplus + bexaeyplus) * dezplus + (bexdeyplus + dexbeyplus) * aezplus +
       (dexaeyplus + aexdeyplus) * bezplus) *
          clift +
      ((bexceyplus + cexbeyplus) * aezplus + (cexaeyplus + aexceyplus) * bezplus +
       (aexbeyplus + bexaeyplus) * cezplus) *
          dlift;
  return {det, permanent};
}

// The number of coordinate differences of a predicate, and its degree.
inline constexpr int NUM_DIFFERENCES[shewchuk_test::NUM_PREDS] = {4, 9, 6, 12};
inline constexpr int FILTER_DEGREE[shewchuk_test::NUM_PREDS] = {2, 3, 4, 5};

// max_i |t_i|, exactly (no operation here rounds).
template <class V>
inline V largest_magnitude(const V* t, int count) {
  V largest = lane_abs(t[0]);
  for (int i = 1; i < count; i++) largest = lane_max(largest, lane_abs(t[i]));
  return largest;
}

// The error bound of the binary32 filter of a predicate of degree `degree`.
template <class V>
inline V float_errbound(const Constants& k, int degree, V permanent, V largest, V alpha) {
  const V s = largest + alpha;
  V w = s;
  if (degree == 3) {
    w = s * s;
  } else if (degree == 4) {
    w = (s * s) * s;
  } else if (degree == 5) {
    const V s2 = s * s;
    w = s2 * s2;
  }
  return (V(k.c) * permanent + (V(k.K) * alpha) * w) + V(k.tau);
}

template <class V>
struct Filtered {
  V det, errbound;
};

// The binary32 filter of `pred` on its differences t[0 .. NUM_DIFFERENCES-1]
// (orient2d: acx, acy, bcx, bcy; the others as the *_terms() above).
template <class V>
inline Filtered<V> float_filter_of(shewchuk_test::Pred pred, const Constants& k, const V* t,
                                   V alpha) {
  Terms<V> terms;
  switch (pred) {
    case shewchuk_test::ORIENT2D: terms = orient2d_terms(t[0], t[1], t[2], t[3]); break;
    case shewchuk_test::ORIENT3D: terms = orient3d_terms(t); break;
    case shewchuk_test::INCIRCLE: terms = incircle_terms(t); break;
    default: terms = insphere_terms(t); break;
  }
  return {terms.det, float_errbound(k, FILTER_DEGREE[pred], terms.permanent,
                                    largest_magnitude(t, NUM_DIFFERENCES[pred]), alpha)};
}

// ---------------------------------------------------------------------------
// The scalar filters.
// ---------------------------------------------------------------------------

// What a filter says about a call: +1 or -1, the certified sign of the
// determinant, or CANNOT_TELL. A zero determinant is never certified.
inline constexpr int CANNOT_TELL = 0;

struct Evaluation {
  float det, errbound;
  int verdict;
};

inline int verdict_of(float det, float errbound) {
  const float magnitude = std::fabs(det);
  if (!(magnitude > errbound) || !(magnitude <= std::numeric_limits<float>::max())) {
    return CANNOT_TELL;
  }
  return det > 0.0f ? 1 : -1;
}

// The differences of a call from its flat coordinate array (predicate_ids.h):
// every point minus the last one, coordinate by coordinate.
template <class T>
inline void differences_of(shewchuk_test::Pred pred, const T* coords, T* differences) {
  const int dimension = shewchuk_test::DIMENSION[pred];
  const int others = shewchuk_test::NUM_POINTS[pred] - 1;
  const T* last = coords + others * dimension;
  for (int i = 0; i < others * dimension; i++) differences[i] = coords[i] - last[i % dimension];
}

// The filter on binary32 differences that satisfy |t_i - d_i| <= rho |t_i| +
// alpha' with alpha >= alpha' + 2 eta0 (the Theorem).
inline Evaluation filter_differences(shewchuk_test::Pred pred, const float* t, float alpha,
                                     const Constants& k) {
  const Filtered<float> f = float_filter_of<float>(pred, k, t, alpha);
  return {f.det, f.errbound, verdict_of(f.det, f.errbound)};
}

// Variant D on binary64 coordinates (flat array).
inline Evaluation filter_d(shewchuk_test::Pred pred, const double* coords, const Constants& k,
                           float alpha = ALPHA_DIFFERENCES) {
  double d[12];
  float t[12];
  differences_of(pred, coords, d);
  for (int i = 0; i < NUM_DIFFERENCES[pred]; i++) t[i] = static_cast<float>(d[i]);
  return filter_differences(pred, t, alpha, k);
}
inline Evaluation filter_d(shewchuk_test::Pred pred, const double* coords) {
  return filter_d(pred, coords, constants_of(pred));
}

// Variant C on binary32 coordinates that were narrowed with
// narrow_coordinate(); `alpha` is alpha_of_radius() of a radius that bounds
// the magnitude of every one of them.
inline Evaluation filter_c(shewchuk_test::Pred pred, const float* coords, float alpha,
                           const Constants& k) {
  float t[12];
  differences_of(pred, coords, t);
  return filter_differences(pred, t, alpha, k);
}
inline Evaluation filter_c(shewchuk_test::Pred pred, const float* coords, float alpha) {
  return filter_c(pred, coords, alpha, constants_of(pred));
}

// Variant C, the one binary64 operation per coordinate: x minus the origin of
// its axis, then the conversion.
inline float narrow_coordinate(double x, double origin) { return static_cast<float>(x - origin); }

// The bounding box of `count` points of `dimension` coordinates each, stored
// back to back, and the origin this experiment uses for a point set: the
// centre of its box. (Any binary64 origin is sound; the centre makes the
// radius, and with it alpha, as small as one origin for the whole set can.)
inline void bounding_box(const double* points, long count, int dimension, double* low,
                         double* high) {
  for (int axis = 0; axis < dimension; axis++) low[axis] = high[axis] = points[axis];
  for (long i = 1; i < count; i++) {
    for (int axis = 0; axis < dimension; axis++) {
      const double x = points[i * dimension + axis];
      if (x < low[axis]) low[axis] = x;
      if (x > high[axis]) high[axis] = x;
    }
  }
}
inline double centre_of(double low, double high) { return 0.5 * low + 0.5 * high; }

// Narrows the coordinates of one call (flat array) around origin[axis] and
// returns the largest magnitude among them.
inline float narrow_call(shewchuk_test::Pred pred, const double* coords, const double* origin,
                         float* narrowed) {
  const int dimension = shewchuk_test::DIMENSION[pred];
  float largest = 0.0f;
  for (int i = 0; i < shewchuk_test::NUM_COORDS[pred]; i++) {
    narrowed[i] = narrow_coordinate(coords[i], origin[i % dimension]);
    largest = lane_max(largest, lane_abs(narrowed[i]));
  }
  return largest;
}

// ---------------------------------------------------------------------------
// The library's first filter as a batch kernel would run it: the binary64
// arithmetic of stage A of src/predicates.cpp, operation for operation, with
// the 1996 constants, and the input-domain guard of the library written with
// floating-point comparisons instead of bit patterns, so that it can be
// evaluated lane by lane.
//
// Soundness is that of the library (docs/proofs/input-domain.md, which takes
// the 1996 error bounds as given):
//   orient2d   Theorem 2, part 1: 2^-600 <= errbound < 2^950 and
//              |det| >= errbound.
//   the others Theorem 1: |det| > errbound, det finite, and
//              errbound >= 2^floor D^p for a power of two D >= 1 that bounds
//              the differences the theorem names (orient3d: the z
//              differences, p = 1; incircle: all, p = 2; insphere: all,
//              p = 3). With m = max(1, largest of those differences) the
//              smallest such D is at most 2 m, so errbound >= 2^floor (2 m)^p
//              is enough; the kernel tests errbound >= 2^(floor + p + 1)
//              fl(m^p), where the extra factor 2 covers the p - 1 roundings
//              of the power, and an overflowing power makes the test fail.
// It does not certify a zero: the library's branch for two zero products of
// orient2d is not part of it.
// ---------------------------------------------------------------------------
inline constexpr double DOUBLE_ORIENT2D_FLOOR = 0x1p-600, DOUBLE_ORIENT2D_CEILING = 0x1p950;
inline constexpr double DOUBLE_ORIENT3D_FLOOR = 0x1p-851;  // 2^(-853 + 1 + 1)
inline constexpr double DOUBLE_INCIRCLE_FLOOR = 0x1p-849;  // 2^(-852 + 2 + 1)
inline constexpr double DOUBLE_INSPHERE_FLOOR = 0x1p-679;  // 2^(-683 + 3 + 1)

template <class V>
struct DoubleFiltered {
  V det, errbound;
  V floor;  // the guard: errbound >= floor
};

template <class V>
inline DoubleFiltered<V> double_filter_of(shewchuk_test::Pred pred, const V* t) {
  using namespace shewchuk::detail;
  switch (pred) {
    case shewchuk_test::ORIENT2D: {
      const Terms<V> terms = orient2d_terms(t[0], t[1], t[2], t[3]);
      return {terms.det, V(ccwerrboundA) * terms.permanent, V(DOUBLE_ORIENT2D_FLOOR)};
    }
    case shewchuk_test::ORIENT3D: {
      const Terms<V> terms = orient3d_terms(t);
      const V m = lane_max(V(1.0), lane_max(lane_max(lane_abs(t[2]), lane_abs(t[5])), lane_abs(t[8])));
      return {terms.det, V(o3derrboundA) * terms.permanent, V(DOUBLE_ORIENT3D_FLOOR) * m};
    }
    case shewchuk_test::INCIRCLE: {
      const Terms<V> terms = incircle_terms(t);
      const V m = lane_max(V(1.0), largest_magnitude(t, 6));
      return {terms.det, V(iccerrboundA) * terms.permanent, V(DOUBLE_INCIRCLE_FLOOR) * (m * m)};
    }
    default: {
      const Terms<V> terms = insphere_terms(t);
      const V m = lane_max(V(1.0), largest_magnitude(t, 12));
      return {terms.det, V(isperrboundA) * terms.permanent,
              V(DOUBLE_INSPHERE_FLOOR) * ((m * m) * m)};
    }
  }
}

struct DoubleEvaluation {
  double det, errbound;
  int verdict;
};

inline int double_verdict_of(shewchuk_test::Pred pred, double det, double errbound, double floor) {
  const double magnitude = std::fabs(det);
  const bool certified = pred == shewchuk_test::ORIENT2D
                             ? magnitude >= errbound && errbound < DOUBLE_ORIENT2D_CEILING
                             : magnitude > errbound;
  if (!certified || !(magnitude <= std::numeric_limits<double>::max()) || !(errbound >= floor)) {
    return CANNOT_TELL;
  }
  return det > 0.0 ? 1 : -1;
}

// The binary64 batch filter on one call (flat coordinate array).
inline DoubleEvaluation filter_double(shewchuk_test::Pred pred, const double* coords) {
  double t[12];
  differences_of(pred, coords, t);
  const DoubleFiltered<double> f = double_filter_of<double>(pred, t);
  return {f.det, f.errbound, double_verdict_of(pred, f.det, f.errbound, f.floor)};
}

}  // namespace float_filter
}  // namespace shewchuk_bench
