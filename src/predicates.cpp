// The four predicates of Shewchuk's 1996 predicates.c (orient2d, orient3d,
// incircle, insphere): the floating-point filters of 1996 in front of an
// exact integer stage.
//
// What is from 1996, and how it was ported. The first filter (stage A) of
// every predicate, and for orient2d all of its adaptive predicate: stages B,
// Bx, C and D and the expansion arithmetic stage D calls. That code is a
// port, not a rewrite. Except where the list below says otherwise, it
// performs the same floating-point operations in the same order as the
// function of the same name in reference/predicates.c, and returns
// bit-identical values (the test suite checks that on the whole corpus). Each
// function is marked with the line range it was ported from so that the two
// can be compared side by side. What changed:
//
//   * ANSI prototypes, const input pointers, `double` instead of the
//     REAL / INEXACT macros;
//   * the error bounds and the splitter are compile-time constants
//     (constants.h) instead of globals written by exactinit();
//   * only the code these stages reach is here;
//   * fast_expansion_sum_zeroelim() no longer reads one element past the end
//     of its inputs (see the comment there);
//   * every filter takes absolute values with fabs and compares fabs(det)
//     with the error bound once, instead of the Absolute() macro and two
//     comparisons; docs/exactness.md ("The filters") shows that no returned
//     value can change;
//   * orient2d decides the sign test on its two products and the first
//     filter with one comparison (see shewchuk_orient2d);
//   * SHEWCHUK_STAGE_HIT() marks which stage decides a call. It expands to
//     nothing except in the test-only build (test_hooks.h);
//   * orient2dadapt() is never inlined into the predicate that calls it
//     (SHEWCHUK_NOINLINE, see its comment);
//   * orient2dadapt() is stages B, Bx and C only, written on pairs of doubles
//     where the compiler has them; stage D is orient2d_stage_d(), which
//     computes the expansion B and the difference tails again
//     (docs/exactness.md, "Differences from the 1996 code").
//
// What is not from 1996.
//
// The exact integer stage (integer_stage.h). It returns only a sign, so a
// call it decides returns -1.0, 0.0 or +1.0. For orient3d, incircle and
// insphere it decides every call the first filter does not (the
// *_after_filter() functions): the adaptive stages B, C and D of 1996 and
// insphereexact() are not in this library. For orient2d, whose stages B and C
// are cheaper than it, it is asked behind stage C (orient2d_after_stage_c()),
// and stage D of 1996 still decides the calls it leaves: coordinates wider
// than its fast tiers hold, inside the floating-point domain.
//
// The input-domain guard (filter_guard.h, docs/proofs/input-domain.md). The
// 1996 analysis assumes that no operation overflows or underflows, and the
// 1996 code returns wrong signs, silently, where one does. Here a
// floating-point stage is used only where that cannot have happened:
//   * the first filter's result is returned only if its guard holds, a
//     comparison of bit patterns that proves that the determinant estimate
//     and the error bound are what they would be with an unbounded exponent
//     range, or if the input is inside a proven exponent domain
//     (integer_stage.h, in_floating_point_domain());
//   * stages B and C of orient2d run under a guard of their own, and its
//     stage D only inside that domain;
//   * every other finite input is decided by the integer stage, whose wide
//     tier holds any finite double.
// So the sign is exact for every finite input. A coordinate that is not
// finite gives NaN. For inputs inside the range the 1996 paper states, the
// floating-point stages that are left take the decisions they took in 1996,
// with the same values.
//
// Compiled with SHEWCHUK_PREDICATES_NO_INTEGER_STAGE (test only), the file
// contains orient2d alone, without the integer stage and without the guard:
// every value it returns is the 1996 code's, bit for bit, on every input.
// That build is the refactoring check of orient2d's expansion stages and the
// negative control of the input-domain tests. The other three predicates
// have nothing behind their first filter without the integer stage and are
// not part of that build.
//
// EXACTNESS DEPENDS ON HOW THIS FILE IS COMPILED. The algorithms need every
// operation to be one correctly rounded IEEE 754 binary64 operation, exactly
// as written: no fused multiply-add, no reassociation, no extended precision.
// The build system compiles this translation unit with those flags
// (cmake/StrictFloatingPoint.cmake); that is the safety argument. The guards
// below are an extra layer: contraction (-ffp-contract=fast) defines no macro
// in GCC or clang, so it cannot be detected here. Do not move arithmetic from
// this file into a header.
#if defined(__FAST_MATH__) || defined(__ASSOCIATIVE_MATH__) || defined(__RECIPROCAL_MATH__) || \
    defined(__ARM_FP_FAST) || defined(_M_FP_FAST)
#error "the predicates are not exact under fast-math style floating-point flags"
#endif
#if defined(_M_FP_CONTRACT)
#error "the predicates are not exact when the compiler may contract a*b+c (MSVC /fp:contract)"
#endif

#include <cfloat>
#if FLT_RADIX != 2 || DBL_MANT_DIG != 53
#error "the predicates are only validated for IEEE 754 binary64 doubles"
#endif
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
#error "the predicates need double arithmetic without extended precision"
#endif

#include <cmath>

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only build: the integer stage records the tier that decides a call.
#define SHEWCHUK_INTEGER_STAGE_TEST_HOOKS
#endif

#include "constants.h"
#include "filter_guard.h"
#include "integer_stage.h"

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only build: different symbol names, stage recording, exported
// expansion routines. See test_hooks.h.
#include "test_hooks.h"
#define shewchuk_orient2d shewchuk_hooked_orient2d
#define shewchuk_orient3d shewchuk_hooked_orient3d
#define shewchuk_incircle shewchuk_hooked_incircle
#define shewchuk_insphere shewchuk_hooked_insphere
#define shewchuk_orient2d_sign shewchuk_hooked_orient2d_sign
#define shewchuk_orient3d_sign shewchuk_hooked_orient3d_sign
#define shewchuk_incircle_sign shewchuk_hooked_incircle_sign
#define shewchuk_insphere_sign shewchuk_hooked_insphere_sign
// The test-only build does not include the public header.
#define SHEWCHUK_SIGN_NOT_FINITE 2
extern "C" {
int shewchuk_hooked_orient2d_sign(const double *pa, const double *pb, const double *pc);
int shewchuk_hooked_orient3d_sign(const double *pa, const double *pb, const double *pc,
                                  const double *pd);
int shewchuk_hooked_incircle_sign(const double *pa, const double *pb, const double *pc,
                                  const double *pd);
int shewchuk_hooked_insphere_sign(const double *pa, const double *pb, const double *pc,
                                  const double *pd, const double *pe);
}
int shewchuk_hooked_last_stage = -1;
int shewchuk_hooked_last_path = -1;
int shewchuk_hooked_last_integer_tier = -1;
int shewchuk_hooked_last_integer_width = -1;
#define SHEWCHUK_STAGE_HIT(stage) (shewchuk_hooked_last_stage = (stage))
#define SHEWCHUK_PATH_HIT(path) (shewchuk_hooked_last_path = (path))
// The integer stage decided: record the stage, the tier and the width.
#define SHEWCHUK_INTEGER_STAGE_HIT()                                               \
  (shewchuk_hooked_last_stage = SHEWCHUK_STAGE_I,                                  \
   shewchuk_hooked_last_integer_tier = shewchuk::detail::integer_stage::last_tier, \
   shewchuk_hooked_last_integer_width = shewchuk::detail::integer_stage::last_width)
#else
#include "shewchuk/predicates.h"
#define SHEWCHUK_STAGE_HIT(stage) ((void)0)
#define SHEWCHUK_PATH_HIT(path) ((void)0)
#define SHEWCHUK_INTEGER_STAGE_HIT() ((void)0)
#endif

// The first filter of a predicate decides almost every call, so it should be
// a small leaf function: no stack frame, no saved registers, a tail call to
// the function that takes over when the filter fails. Those functions have
// internal linkage and one caller each, so clang inlines them unless told not
// to, and the predicate then sets up their stack frame (saved registers, a
// stack-protector check) on every call, including the calls the filter
// decides. Code generation only: the arithmetic is the same either way.
#if defined(__GNUC__) || defined(__clang__)
#define SHEWCHUK_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define SHEWCHUK_NOINLINE __declspec(noinline)
#else
#define SHEWCHUK_NOINLINE
#endif

namespace {

using shewchuk::detail::ccwerrboundA;
using shewchuk::detail::ccwerrboundB;
using shewchuk::detail::ccwerrboundC;
using shewchuk::detail::resulterrbound;
using shewchuk::detail::splitter;
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
using shewchuk::detail::iccerrboundA;
using shewchuk::detail::isperrboundA;
using shewchuk::detail::o3derrboundA;
#endif

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
namespace guard = shewchuk::detail::guard;
namespace integer_stage = shewchuk::detail::integer_stage;

// What every predicate returns if a coordinate is an infinity or a NaN: a
// quiet NaN. (Made from its bits: std::numeric_limits would add symbols to an
// unoptimized library.)
inline double not_a_number() noexcept
{
  const guard::bits64 bits = 0x7ff8000000000000ull;
  double value;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

// The domain of the floating-point stages admits coordinates whose lowest set
// bit is as low as 2^(floating_point_min_grid / degree). Its proof
// (docs/proofs/input-domain.md, section 5) needs every product of an
// error-bound constant and a value on the grid 2^floating_point_min_grid to be
// a multiple of the smallest subnormal number, i.e. every constant to be a
// multiple of 2^-error_constant_grid. The constants are those of the stages
// this file has: all of orient2d's, and the first filter's of the others.
constexpr bool is_integer_below_2_to_112(double x) noexcept
{
  // x = high * 2^60 + low with high an integer below 2^52; x is an integer
  // exactly if low is one. Both conversions are in range and exact.
  const double high = static_cast<double>(static_cast<long long>(x * 0x1p-60));
  const double low = x - high * 0x1p60;
  return x >= 0.0 && x < 0x1p112 && low == static_cast<double>(static_cast<long long>(low));
}
constexpr bool on_error_constant_grid(double constant) noexcept
{
  // 2^160, written as a product because the grid is a named constant.
  static_assert(shewchuk::detail::integer_stage::error_constant_grid == 160);
  return is_integer_below_2_to_112(constant * 0x1p160);
}
static_assert(on_error_constant_grid(resulterrbound));
static_assert(on_error_constant_grid(ccwerrboundA) && on_error_constant_grid(ccwerrboundB) &&
              on_error_constant_grid(ccwerrboundC));
static_assert(on_error_constant_grid(o3derrboundA) && on_error_constant_grid(iccerrboundA) &&
              on_error_constant_grid(isperrboundA));
// The check has teeth: a constant with a bit below the grid fails it. (The
// lowest set bit of ccwerrboundC, the lowest of all, is 2^-153.)
static_assert(on_error_constant_grid(ccwerrboundC * 0x1p-7));
static_assert(!on_error_constant_grid(ccwerrboundC * 0x1p-8));
// The guards rely on every first-filter constant being below 2^-48, so that
// errbound <= permanent / 2^48 (and, for orient2d, detsum >= 2^51 errbound).
static_assert(ccwerrboundA < 0x1p-51 && o3derrboundA < 0x1p-48 && iccerrboundA < 0x1p-48 &&
              isperrboundA < 0x1p-48);
static_assert(ccwerrboundC > 0x1p-104);
#endif

// ---------------------------------------------------------------------------
// The arithmetic macros of predicates.c (lines 145-306) that the stages of
// orient2d use, unchanged except for REAL -> double. They stay macros in this
// port so that the operation sequence is textually the original's. Each needs
// certain locals (bvirt, c, abig, _i, ...) declared by the calling function,
// as in 1996.
// ---------------------------------------------------------------------------

#define Fast_Two_Sum_Tail(a, b, x, y) \
  bvirt = x - a; \
  y = b - bvirt

#define Fast_Two_Sum(a, b, x, y) \
  x = (double) (a + b); \
  Fast_Two_Sum_Tail(a, b, x, y)

#define Two_Sum_Tail(a, b, x, y) \
  bvirt = (double) (x - a); \
  avirt = x - bvirt; \
  bround = b - bvirt; \
  around = a - avirt; \
  y = around + bround

#define Two_Sum(a, b, x, y) \
  x = (double) (a + b); \
  Two_Sum_Tail(a, b, x, y)

#define Two_Diff_Tail(a, b, x, y) \
  bvirt = (double) (a - x); \
  avirt = x + bvirt; \
  bround = bvirt - b; \
  around = a - avirt; \
  y = around + bround

#define Two_Diff(a, b, x, y) \
  x = (double) (a - b); \
  Two_Diff_Tail(a, b, x, y)

#define Split(a, ahi, alo) \
  c = (double) (splitter * a); \
  abig = (double) (c - a); \
  ahi = c - abig; \
  alo = a - ahi

#define Two_Product_Tail(a, b, x, y) \
  Split(a, ahi, alo); \
  Split(b, bhi, blo); \
  err1 = x - (ahi * bhi); \
  err2 = err1 - (alo * bhi); \
  err3 = err2 - (ahi * blo); \
  y = (alo * blo) - err3

#define Two_Product(a, b, x, y) \
  x = (double) (a * b); \
  Two_Product_Tail(a, b, x, y)

#define Two_One_Diff(a1, a0, b, x2, x1, x0) \
  Two_Diff(a0, b , _i, x0); \
  Two_Sum( a1, _i, x2, x1)

#define Two_Two_Diff(a1, a0, b1, b0, x3, x2, x1, x0) \
  Two_One_Diff(a1, a0, b0, _j, _0, x0); \
  Two_One_Diff(_j, _0, b1, x3, x2, x1)

// ---------------------------------------------------------------------------
// Expansion arithmetic (stage D of orient2d)
// ---------------------------------------------------------------------------

/* predicates.c lines 1020-1092: fast_expansion_sum_zeroelim() */
/* h cannot be e or f. */
//
// The one deliberate difference from the original in this file. The original
// advances with `enow = e[++eindex];` (and the same for f) at eight places.
// When that consumes the last component of e it loads e[elen], one element
// past the end of the array: undefined behavior, and reported by
// AddressSanitizer (predicates.c line 1061 and its seven siblings). The
// loaded value is never used: every later use of enow is guarded by
// `eindex < elen`.
//
// Here the index still advances at the same place, but the load only happens
// if the new index is in range:  if (++eindex < elen) enow = e[eindex];
// Invariant (the same as the original's, minus the stray load): whenever
// eindex < elen, enow == e[eindex], and likewise for f. Past the end enow
// keeps its previous value, which is never read: the merge comparison
// `(fnow > enow) == (fnow > -enow)` is evaluated only for the initial e[0],
// f[0] and under `(eindex < elen) && (findex < flen)`, and the two tail loops
// read enow / fnow only under their own index test. No floating-point
// operation is added, removed or reordered, and the loads keep their position
// relative to the stores to h.
int fast_expansion_sum_zeroelim(int elen, const double *e, int flen,
                                const double *f, double *h)
{
  double Q;
  double Qnew;
  double hh;
  double bvirt;
  double avirt, bround, around;
  int eindex, findex, hindex;
  double enow, fnow;

  enow = e[0];
  fnow = f[0];
  eindex = findex = 0;
  if ((fnow > enow) == (fnow > -enow)) {
    Q = enow;
    if (++eindex < elen) enow = e[eindex];
  } else {
    Q = fnow;
    if (++findex < flen) fnow = f[findex];
  }
  hindex = 0;
  if ((eindex < elen) && (findex < flen)) {
    if ((fnow > enow) == (fnow > -enow)) {
      Fast_Two_Sum(enow, Q, Qnew, hh);
      if (++eindex < elen) enow = e[eindex];
    } else {
      Fast_Two_Sum(fnow, Q, Qnew, hh);
      if (++findex < flen) fnow = f[findex];
    }
    Q = Qnew;
    if (hh != 0.0) {
      h[hindex++] = hh;
    }
    while ((eindex < elen) && (findex < flen)) {
      if ((fnow > enow) == (fnow > -enow)) {
        Two_Sum(Q, enow, Qnew, hh);
        if (++eindex < elen) enow = e[eindex];
      } else {
        Two_Sum(Q, fnow, Qnew, hh);
        if (++findex < flen) fnow = f[findex];
      }
      Q = Qnew;
      if (hh != 0.0) {
        h[hindex++] = hh;
      }
    }
  }
  while (eindex < elen) {
    Two_Sum(Q, enow, Qnew, hh);
    if (++eindex < elen) enow = e[eindex];
    Q = Qnew;
    if (hh != 0.0) {
      h[hindex++] = hh;
    }
  }
  while (findex < flen) {
    Two_Sum(Q, fnow, Qnew, hh);
    if (++findex < flen) fnow = f[findex];
    Q = Qnew;
    if (hh != 0.0) {
      h[hindex++] = hh;
    }
  }
  if ((Q != 0.0) || (hindex == 0)) {
    h[hindex++] = Q;
  }
  return hindex;
}

// ---------------------------------------------------------------------------
// Pairs of doubles. Code generation only.
//
// Stages B and C of orient2d do the same operations on the operands of the
// left and of the right product. Written with scalars, how those are paired
// into two-lane instructions is the compiler's choice, and that choice
// decides what the stages cost (measured: up to 9% between two versions of
// one compiler, and no pairing at all with another). With the compiler's
// generic two-lane vector type the pairing is in the source. Each lane of
// +, - and * is the correctly rounded binary64 operation, as for a double,
// and the flags that forbid contraction apply to it, so every value is the
// one the scalar code computes.
//
// The scalar code remains, for compilers without that type, and it is what
// the build without compiler extensions (SHEWCHUK_INTEGER_STAGE_PORTABLE)
// compiles, so that the tests compare the two on every platform.
// ---------------------------------------------------------------------------
#if defined(__GNUC__) && !defined(SHEWCHUK_INTEGER_STAGE_PORTABLE)
#define SHEWCHUK_PREDICATES_PAIRS 1
typedef double Pair __attribute__((vector_size(16)));
static_assert(sizeof(Pair) == 2 * sizeof(double));

// (p[0], p[1])
inline Pair load_pair(const double *p) noexcept
{
  Pair pair;
  std::memcpy(&pair, p, sizeof pair);
  return pair;
}
// (x, y) -> (y, x)
inline Pair swap_pair(Pair pair) noexcept
{
  const Pair swapped = {pair[1], pair[0]};
  return swapped;
}
#endif

// ---------------------------------------------------------------------------
// orient2d
// ---------------------------------------------------------------------------

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// The exact sign of orient2d from the integer stage alone, for the calls on
// which no floating-point stage may be used. Never refuses a finite input.
// Takes the coordinates by value, for the reason given at orient2dadapt().
SHEWCHUK_NOINLINE double orient2d_exact(double ax, double ay, double bx, double by, double cx,
                                        double cy)
{
  const double a[2] = {ax, ay}, b[2] = {bx, by}, c[2] = {cx, cy};
  const int sign = integer_stage::orient2d(a, b, c, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}
#endif

/* predicates.c lines 1535-1617, the part of orient2dadapt() behind stage C:
 * stage D.
 *
 * Stage D starts from the expansion B and the tails of the differences that
 * orient2dadapt() computed. They are computed again here, by the same
 * operations on the same coordinates, hence with the same values: that costs
 * the rare calls that reach stage D a few operations, and lets
 * orient2dadapt() be a function without a stack frame (see there). */
SHEWCHUK_NOINLINE double orient2d_stage_d(double ax, double ay, double bx, double by, double cx,
                                          double cy)
{
  double acx, acy, bcx, bcy;
  double acxtail, acytail, bcxtail, bcytail;
  double detleft, detright;
  double detlefttail, detrighttail;
  double B[4], C1[8], C2[12], D[16];
  double B3;
  int C1length, C2length, Dlength;
  double u[4];
  double u3;
  double s1, t1;
  double s0, t0;

  double bvirt;
  double avirt, bround, around;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;
  double _i, _j;
  double _0;

  acx = (double) (ax - cx);
  bcx = (double) (bx - cx);
  acy = (double) (ay - cy);
  bcy = (double) (by - cy);

  Two_Product(acx, bcy, detleft, detlefttail);
  Two_Product(acy, bcx, detright, detrighttail);

  Two_Two_Diff(detleft, detlefttail, detright, detrighttail,
               B3, B[2], B[1], B[0]);
  B[3] = B3;

  Two_Diff_Tail(ax, cx, acx, acxtail);
  Two_Diff_Tail(bx, cx, bcx, bcxtail);
  Two_Diff_Tail(ay, cy, acy, acytail);
  Two_Diff_Tail(by, cy, bcy, bcytail);

  Two_Product(acxtail, bcy, s1, s0);
  Two_Product(acytail, bcx, t1, t0);
  Two_Two_Diff(s1, s0, t1, t0, u3, u[2], u[1], u[0]);
  u[3] = u3;
  C1length = fast_expansion_sum_zeroelim(4, B, 4, u, C1);

  Two_Product(acx, bcytail, s1, s0);
  Two_Product(acy, bcxtail, t1, t0);
  Two_Two_Diff(s1, s0, t1, t0, u3, u[2], u[1], u[0]);
  u[3] = u3;
  C2length = fast_expansion_sum_zeroelim(C1length, C1, 4, u, C2);

  Two_Product(acxtail, bcytail, s1, s0);
  Two_Product(acytail, bcxtail, t1, t0);
  Two_Two_Diff(s1, s0, t1, t0, u3, u[2], u[1], u[0]);
  u[3] = u3;
  Dlength = fast_expansion_sum_zeroelim(C2length, C2, 4, u, D);

  SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_D);
  return(D[Dlength - 1]);
}

/* What follows stage C of orient2d.
 *
 * Not from 1996: the exact integer stage (integer_stage.h), tried before
 * stage D. For orient2d it is here and not directly behind stage A as for
 * the other predicates: stages B and C of orient2d cost less than the
 * integer stage, stage D costs more. It refuses only coordinates that are
 * too wide for its fast tiers and inside the floating-point domain: then
 * stage D runs as in 1996. Stage D is a function of its own so that the
 * calls the integer stage decides do not pay for its arrays. */
SHEWCHUK_NOINLINE double orient2d_after_stage_c(double ax, double ay, double bx, double by,
                                                double cx, double cy)
{
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  {
    const double a[2] = {ax, ay}, b[2] = {bx, by}, c[2] = {cx, cy};
    const int sign = integer_stage::orient2d(a, b, c);
    if (sign == integer_stage::not_finite) {
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
      return not_a_number();
    }
    if (sign != integer_stage::refused) {
      SHEWCHUK_INTEGER_STAGE_HIT();
      return sign;
    }
  }
#endif
  return orient2d_stage_d(ax, ay, bx, by, cx, cy);
}

/* predicates.c lines 1535-1617: orient2dadapt(), stages B, Bx and C. What
 * follows them is orient2d_after_stage_c().
 *
 * Not from 1996 (docs/proofs/input-domain.md, section 4): this function is
 * entered only with finite coordinates and either inside the floating-point
 * domain or with the error bound of the first filter inside the window of
 * shewchuk_orient2d(). In the second case the two products are far from the
 * subnormal range, so stage B is exact unless Split overflows on a huge
 * difference, which makes its estimate a NaN: that is tested for, and the
 * integer stage then decides. Stage C is covered by the same window. Stage D
 * runs only inside the floating-point domain (the integer stage in front of
 * it refuses nothing else).
 *
 * Code generation: this function has no array and passes no pointer on, so
 * that the compiler hands it the six coordinates in registers and gives it
 * no stack frame: no register is saved or restored and nothing is stored.
 * The expansion B is four scalars here, and what stage B returns is
 * estimate(4, B) written out: B[0] + B[1] + B[2] + B[3], added in that
 * order. The functions it ends in take the coordinates by value for the same
 * reason. */
SHEWCHUK_NOINLINE double orient2dadapt(const double *pa, const double *pb, const double *pc,
                     double detsum)
{
  double acxtail, acytail, bcxtail, bcytail;
  double detleft, detright;
  double detlefttail, detrighttail;
  double det, errbound;
  double B0, B1, B2, B3;
  double correction_left, correction_right;

  double bvirt;
  double avirt, bround, around;
  double _i, _j;
  double _0;

#ifdef SHEWCHUK_PREDICATES_PAIRS
  // Two lanes: the left product's operand and the right product's.
  //   ac = (acx, acy), bc = (bcy, bcx), ac * bc = (detleft, detright).
  // Each line is the line of the same name in the macros Two_Product and
  // Two_Diff_Tail, done for both lanes.
  const Pair a = load_pair(pa), c_xy = load_pair(pc);
  const Pair b_yx = swap_pair(load_pair(pb)), c_yx = swap_pair(c_xy);
  const Pair ac = a - c_xy;
  const Pair bc = b_yx - c_yx;
  Pair ac_tail, bc_tail;
  {
    const Pair x = ac * bc;
    // Split(ac), Split(bc)
    Pair c = splitter * ac;
    Pair abig = c - ac;
    const Pair ahi = c - abig;
    const Pair alo = ac - ahi;
    c = splitter * bc;
    abig = c - bc;
    const Pair bhi = c - abig;
    const Pair blo = bc - bhi;
    const Pair err1 = x - (ahi * bhi);
    const Pair err2 = err1 - (alo * bhi);
    const Pair err3 = err2 - (ahi * blo);
    const Pair y = (alo * blo) - err3;
    detleft = x[0], detlefttail = y[0];
    detright = x[1], detrighttail = y[1];
  }
#else
  double acx, acy, bcx, bcy;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;

  acx = (double) (pa[0] - pc[0]);
  bcx = (double) (pb[0] - pc[0]);
  acy = (double) (pa[1] - pc[1]);
  bcy = (double) (pb[1] - pc[1]);

  Two_Product(acx, bcy, detleft, detlefttail);
  Two_Product(acy, bcx, detright, detrighttail);
#endif

  Two_Two_Diff(detleft, detlefttail, detright, detrighttail,
               B3, B2, B1, B0);

  det = ((B0 + B1) + B2) + B3;
  errbound = ccwerrboundB * detsum;
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
    return det;
  }
#else
  {
    // fabs(det) >= errbound as a comparison of bit patterns (errbound is
    // finite and not negative here), which also sees a det that is not
    // finite.
    const guard::bits64 magnitude = guard::bits_of(det) & guard::magnitude_mask;
    if (magnitude >= guard::infinity_bits) {
      return orient2d_exact(pa[0], pa[1], pb[0], pb[1], pc[0], pc[1]);
    }
    if (magnitude >= guard::bits_of(errbound)) {
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
      return det;
    }
  }
#endif

#ifdef SHEWCHUK_PREDICATES_PAIRS
  {
    // Two_Diff_Tail(a, c, ac, ac_tail)
    Pair bvirt2 = a - ac;
    Pair avirt2 = ac + bvirt2;
    Pair bround2 = bvirt2 - c_xy;
    Pair around2 = a - avirt2;
    ac_tail = around2 + bround2;
    // Two_Diff_Tail(b, c, bc, bc_tail)
    bvirt2 = b_yx - bc;
    avirt2 = bc + bvirt2;
    bround2 = bvirt2 - c_yx;
    around2 = b_yx - avirt2;
    bc_tail = around2 + bround2;
  }
  acxtail = ac_tail[0], acytail = ac_tail[1];
  bcytail = bc_tail[0], bcxtail = bc_tail[1];
#else
  Two_Diff_Tail(pa[0], pc[0], acx, acxtail);
  Two_Diff_Tail(pb[0], pc[0], bcx, bcxtail);
  Two_Diff_Tail(pa[1], pc[1], acy, acytail);
  Two_Diff_Tail(pb[1], pc[1], bcy, bcytail);
#endif

  if ((acxtail == 0.0) && (acytail == 0.0)
      && (bcxtail == 0.0) && (bcytail == 0.0)) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_BX);
    return det;
  }

  errbound = ccwerrboundC * detsum + resulterrbound * std::fabs(det);
#ifdef SHEWCHUK_PREDICATES_PAIRS
  {
    // (acx * bcytail + bcy * acxtail, acy * bcxtail + bcx * acytail)
    const Pair correction = ac * bc_tail + bc * ac_tail;
    correction_left = correction[0], correction_right = correction[1];
  }
#else
  correction_left = acx * bcytail + bcy * acxtail;
  correction_right = acy * bcxtail + bcx * acytail;
#endif
  det += correction_left - correction_right;
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_C);
    return det;
  }

  return orient2d_after_stage_c(pa[0], pa[1], pb[0], pb[1], pc[0], pc[1]);
}

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// orient2d when the error bound of its first test is outside the window of
// shewchuk_orient2d() and the two products are not zeros with a zero factor
// each: the error bound is tiny, huge, infinite or NaN, or a product
// underflowed to zero. Rare, and not reached from inside the range the 1996
// paper states. Recomputes what the first test computed.
SHEWCHUK_NOINLINE double orient2d_outside_window(const double *pa, const double *pb,
                                                 const double *pc)
{
  const double acx = pa[0] - pc[0], bcy = pb[1] - pc[1];
  const double acy = pa[1] - pc[1], bcx = pb[0] - pc[0];
  const double detleft = acx * bcy, detright = acy * bcx;
  const double det = detleft - detright;
  const double detsum = std::fabs(detleft) + std::fabs(detright);

  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::orient2d(pa, pb, pc, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  if (sign != integer_stage::refused) {
    SHEWCHUK_INTEGER_STAGE_HIT();
    return sign;
  }

  // Inside the floating-point domain no operation of the 1996 code overflows
  // or underflows: its first test and what follows it, as they are.
  if (std::fabs(det) >= ccwerrboundA * detsum) {
    SHEWCHUK_STAGE_HIT(((detleft > 0.0) && (detright > 0.0)) ||
                       ((detleft < 0.0) && (detright < 0.0))
                           ? SHEWCHUK_STAGE_A
                           : SHEWCHUK_STAGE_A0);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  return orient2dadapt(pa, pb, pc, detsum);
}
#endif

}  // namespace

/* predicates.c lines 1619-1653: orient2d().
 *
 * The 1996 code first looks at the signs of the two products: if they differ,
 * or one product is zero, it returns det at once (stage A0); otherwise it
 * forms detsum = |detleft| + |detright| and applies the filter (stage A).
 * Here both are one test without a data-dependent branch on the signs. The
 * returned values are the same bit for bit (docs/exactness.md, "orient2d:
 * the merged first test"):
 *   - products of the same sign: detsum, errbound and the test are the
 *     original's;
 *   - opposite signs, or a zero product: |detleft - detright| is exactly
 *     |detleft| + |detright|, so fabs(det) == detsum bit for bit, and
 *     detsum >= ccwerrboundA * detsum always holds; det is returned, as in
 *     1996.
 * Keep `>=` and keep the two products separately rounded.
 *
 * Not from 1996: the window on the error bound (filter_guard.h,
 * docs/proofs/input-domain.md, section 4). The test above is trusted, and
 * orient2dadapt() is entered, only if
 *   2^orient2d_floor_exponent <= errbound < 2^orient2d_ceiling_exponent;
 * then no product was rounded in the subnormal range in a way that matters
 * and nothing overflowed. Everything else goes to orient2d_outside_window().
 * The window and the test itself compare bit patterns as integers; for a
 * finite, nonnegative errbound and a finite det that is the floating-point
 * comparison fabs(det) >= errbound, and the window makes both finite. Inside
 * the range of the 1996 paper the error bound is in the window unless both
 * products are zero.
 *
 * Code generation: the window and the test are one condition, marked as the
 * likely one, so that the common path falls through to the return and the
 * rare paths branch away. A branch taken on the common path costs this
 * function about a cycle in five (docs/benchmarking.md). */
double shewchuk_orient2d(const double *pa, const double *pb, const double *pc)
{
  double acx, acy, bcx, bcy;
  double detleft, detright, det;
  double detsum, errbound;

  acx = pa[0] - pc[0];
  bcy = pb[1] - pc[1];
  acy = pa[1] - pc[1];
  bcx = pb[0] - pc[0];
  detleft = acx * bcy;
  detright = acy * bcx;
  det = detleft - detright;

  detsum = std::fabs(detleft) + std::fabs(detright);
  errbound = ccwerrboundA * detsum;
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) >= errbound) {
    // Test-only build: report the stage the 1996 code decides this call in.
    SHEWCHUK_STAGE_HIT(((detleft > 0.0) && (detright > 0.0)) ||
                       ((detleft < 0.0) && (detright < 0.0))
                           ? SHEWCHUK_STAGE_A
                           : SHEWCHUK_STAGE_A0);
    return det;
  }

  return orient2dadapt(pa, pb, pc, detsum);
#else
  const guard::bits64 bound = guard::bits_of(errbound);
  const guard::bits64 floor_bits = guard::power_of_two_bits(guard::orient2d_floor_exponent);
  const guard::bits64 ceiling_bits = guard::power_of_two_bits(guard::orient2d_ceiling_exponent);
  // floor <= errbound < ceiling, as one unsigned comparison. A NaN and a
  // negative zero have bit patterns above the ceiling's.
  const bool in_window = bound - floor_bits < ceiling_bits - floor_bits;
  if (in_window & ((guard::bits_of(det) & guard::magnitude_mask) >= bound)) [[likely]] {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
    // Test-only build: report the stage the 1996 code decides this call in.
    SHEWCHUK_STAGE_HIT(((detleft > 0.0) && (detright > 0.0)) ||
                       ((detleft < 0.0) && (detright < 0.0))
                           ? SHEWCHUK_STAGE_A
                           : SHEWCHUK_STAGE_A0);
    return det;
  }
  if (in_window) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
    return orient2dadapt(pa, pb, pc, detsum);
  }
  // Outside the window. The one case that ordinary input reaches (points on
  // an axis-parallel line, repeated points): errbound is +0, so both products
  // are zeros (not NaNs), and each has a factor that is zero. A rounded
  // difference of two doubles is zero only if they are equal, so the
  // determinant is zero, and det, a zero, is returned as in 1996. Products of
  // nonzero differences that underflowed to zero do not pass. (One test
  // without short-circuit evaluation: which factor is the zero one changes
  // from call to call, and four branches would be mispredicted.)
  if ((bound == 0) & ((acx == 0.0) | (bcy == 0.0)) & ((acy == 0.0) | (bcx == 0.0))) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A0);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_ZERO_PRODUCTS);
    return det;
  }
  return orient2d_outside_window(pa, pb, pc);
#endif
}

// ---------------------------------------------------------------------------
// orient3d, incircle, insphere: the first filter of 1996 (stage A) under its
// guard, and the exact integer stage for every call it does not decide. The
// adaptive stages B, C and D of 1996 are not here: the integer stage costs
// less than they do on the inputs met in practice and decides every finite
// input, so nothing is left for them (docs/benchmarking.md, "The sliver",
// has the measurements for the one class of input on which they were
// faster). These predicates do not exist without the integer stage.
// ---------------------------------------------------------------------------
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE

namespace {

// ---------------------------------------------------------------------------
// orient3d
// ---------------------------------------------------------------------------

// The wide tier of the integer stage, for the coordinates its fast tiers do
// not hold: more than 317 bits wide. Never refuses a finite input. A function
// of its own, which orient3d_after_filter() ends in the way it ended in the
// adaptive stages of 1996 before: that keeps the code of the calls the fast
// tiers decide what it was (measured).
SHEWCHUK_NOINLINE
double orient3d_wide_tier(const double *pa, const double *pb, const double *pc,
                         const double *pd)
{
  const int sign =
      integer_stage::orient3d(pa, pb, pc, pd, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

// What runs when stage A cannot certify the sign: the exact integer stage
// (integer_stage.h). Not from 1996. It decides every finite input, in a fast
// tier or, for coordinates more than 317 bits wide, in its wide tier.
// Out of line, so that stage A stays a small leaf function.
SHEWCHUK_NOINLINE
double orient3d_after_filter(const double *pa, const double *pb, const double *pc,
                             const double *pd)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign = integer_stage::orient3d(pa, pb, pc, pd);
  if (sign == integer_stage::refused) {
    // Wider than the fast tiers hold, and inside the floating-point domain,
    // where the first call leaves the choice to its caller: the wide tier.
    // (That scales the coordinates a second time, which is a few percent
    // of what the wide tier costs.)
    return orient3d_wide_tier(pa, pb, pc, pd);
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

// What runs when stage A certifies det but its guard does not hold (rare;
// never inlined, so that stage A does not pay for it). Inside the
// floating-point domain no operation of stage A overflowed or underflowed,
// so det is returned after all, as in 1996. Outside, the integer stage
// decides.
SHEWCHUK_NOINLINE double orient3d_guard_failed(const double *pa, const double *pb, const double *pc,
                                               const double *pd, double det)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::orient3d(pa, pb, pc, pd, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::refused) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

}  // namespace

/* predicates.c lines 2291-2334: orient3d(), up to its first filter. What
 * follows the filter is not from 1996. */
double shewchuk_orient3d(const double *pa, const double *pb, const double *pc,
                         const double *pd)
{
  double adx, bdx, cdx, ady, bdy, cdy, adz, bdz, cdz;
  double bdxcdy, cdxbdy, cdxady, adxcdy, adxbdy, bdxady;
  double det;
  double permanent, errbound;

  adx = pa[0] - pd[0];
  bdx = pb[0] - pd[0];
  cdx = pc[0] - pd[0];
  ady = pa[1] - pd[1];
  bdy = pb[1] - pd[1];
  cdy = pc[1] - pd[1];
  adz = pa[2] - pd[2];
  bdz = pb[2] - pd[2];
  cdz = pc[2] - pd[2];

  bdxcdy = bdx * cdy;
  cdxbdy = cdx * bdy;

  cdxady = cdx * ady;
  adxcdy = adx * cdy;

  adxbdy = adx * bdy;
  bdxady = bdx * ady;

  det = adz * (bdxcdy - cdxbdy)
      + bdz * (cdxady - adxcdy)
      + cdz * (adxbdy - bdxady);

  permanent = (std::fabs(bdxcdy) + std::fabs(cdxbdy)) * std::fabs(adz)
            + (std::fabs(cdxady) + std::fabs(adxcdy)) * std::fabs(bdz)
            + (std::fabs(adxbdy) + std::fabs(bdxady)) * std::fabs(cdz);
  errbound = o3derrboundA * permanent;
  // Not from 1996: fabs(det) > errbound is tested on the bit patterns, and
  // det is returned only if, in addition, the guard of the filter holds
  // (filter_guard.h): then det, permanent and errbound are what an unbounded
  // exponent range would give, and the 1996 analysis applies. The guard reads
  // bit patterns and compares integers; coordinates are read from memory.
  if (guard::filter_certifies(det, errbound)) {
    const double *qa = pa, *qb = pb, *qc = pc, *qd = pd;
    SHEWCHUK_GUARD_FORGET_ORIGIN(qa);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qb);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qc);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qd);
    // The z coordinates: only the z differences multiply a value that may
    // have been rounded in the subnormal range.
    if (guard::holds(guard::orient3d_guard, errbound, guard::bits_at(qa, 2),
                     guard::bits_at(qb, 2), guard::bits_at(qc, 2), guard::bits_at(qd, 2)))
        [[likely]] {
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
      return det;
    }
    return orient3d_guard_failed(pa, pb, pc, pd, det);
  }

  return orient3d_after_filter(pa, pb, pc, pd);
}

namespace {

// ---------------------------------------------------------------------------
// incircle
// ---------------------------------------------------------------------------

// The wide tier of the integer stage, for the coordinates its fast tiers do
// not hold: more than 317 bits wide. Never refuses a finite input. A function
// of its own, which incircle_after_filter() ends in the way it ended in the
// adaptive stages of 1996 before: that keeps the code of the calls the fast
// tiers decide what it was (measured).
SHEWCHUK_NOINLINE
double incircle_wide_tier(const double *pa, const double *pb, const double *pc,
                         const double *pd)
{
  const int sign =
      integer_stage::incircle(pa, pb, pc, pd, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

// What runs when stage A cannot certify the sign: the exact integer stage
// (integer_stage.h). Not from 1996. It decides every finite input, in a fast
// tier or, for coordinates more than 317 bits wide, in its wide tier.
// Out of line, so that stage A stays a small leaf function.
SHEWCHUK_NOINLINE
double incircle_after_filter(const double *pa, const double *pb, const double *pc,
                             const double *pd)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign = integer_stage::incircle(pa, pb, pc, pd);
  if (sign == integer_stage::refused) {
    // Wider than the fast tiers hold, and inside the floating-point domain,
    // where the first call leaves the choice to its caller: the wide tier.
    // (That scales the coordinates a second time, which is a few percent
    // of what the wide tier costs.)
    return incircle_wide_tier(pa, pb, pc, pd);
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

// What runs when stage A certifies det but its guard does not hold (rare;
// never inlined, so that stage A does not pay for it). Inside the
// floating-point domain no operation of stage A overflowed or underflowed,
// so det is returned after all, as in 1996. Outside, the integer stage
// decides.
SHEWCHUK_NOINLINE double incircle_guard_failed(const double *pa, const double *pb, const double *pc,
                                               const double *pd, double det)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::incircle(pa, pb, pc, pd, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::refused) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

}  // namespace

/* predicates.c lines 3225-3269: incircle(), up to its first filter. What
 * follows the filter is not from 1996. */
double shewchuk_incircle(const double *pa, const double *pb, const double *pc,
                         const double *pd)
{
  double adx, bdx, cdx, ady, bdy, cdy;
  double bdxcdy, cdxbdy, cdxady, adxcdy, adxbdy, bdxady;
  double alift, blift, clift;
  double det;
  double permanent, errbound;

  adx = pa[0] - pd[0];
  bdx = pb[0] - pd[0];
  cdx = pc[0] - pd[0];
  ady = pa[1] - pd[1];
  bdy = pb[1] - pd[1];
  cdy = pc[1] - pd[1];

  bdxcdy = bdx * cdy;
  cdxbdy = cdx * bdy;
  alift = adx * adx + ady * ady;

  cdxady = cdx * ady;
  adxcdy = adx * cdy;
  blift = bdx * bdx + bdy * bdy;

  adxbdy = adx * bdy;
  bdxady = bdx * ady;
  clift = cdx * cdx + cdy * cdy;

  det = alift * (bdxcdy - cdxbdy)
      + blift * (cdxady - adxcdy)
      + clift * (adxbdy - bdxady);

  permanent = (std::fabs(bdxcdy) + std::fabs(cdxbdy)) * alift
            + (std::fabs(cdxady) + std::fabs(adxcdy)) * blift
            + (std::fabs(adxbdy) + std::fabs(bdxady)) * clift;
  errbound = iccerrboundA * permanent;
  // Not from 1996: fabs(det) > errbound is tested on the bit patterns, and
  // det is returned only if, in addition, the guard of the filter holds
  // (filter_guard.h): then det, permanent and errbound are what an unbounded
  // exponent range would give, and the 1996 analysis applies. The guard reads
  // bit patterns and compares integers; coordinates are read from memory.
  if (guard::filter_certifies(det, errbound)) {
    const double *qa = pa, *qb = pb, *qc = pc, *qd = pd;
    SHEWCHUK_GUARD_FORGET_ORIGIN(qa);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qb);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qc);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qd);
    if (guard::holds(guard::incircle_guard, errbound, guard::bits_at(qa, 0),
                     guard::bits_at(qa, 1), guard::bits_at(qb, 0), guard::bits_at(qb, 1),
                     guard::bits_at(qc, 0), guard::bits_at(qc, 1), guard::bits_at(qd, 0),
                     guard::bits_at(qd, 1))) [[likely]] {
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
      return det;
    }
    return incircle_guard_failed(pa, pb, pc, pd, det);
  }

  return incircle_after_filter(pa, pb, pc, pd);
}

namespace {

// ---------------------------------------------------------------------------
// insphere
// ---------------------------------------------------------------------------

// The wide tier of the integer stage, for the coordinates its fast tiers do
// not hold: more than 317 bits wide. Never refuses a finite input. A function
// of its own, which insphere_after_filter() ends in the way it ended in the
// adaptive stages of 1996 before: that keeps the code of the calls the fast
// tiers decide what it was (measured).
SHEWCHUK_NOINLINE
double insphere_wide_tier(const double *pa, const double *pb, const double *pc,
                         const double *pd, const double *pe)
{
  const int sign =
      integer_stage::insphere(pa, pb, pc, pd, pe, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

// What runs when stage A cannot certify the sign: the exact integer stage
// (integer_stage.h). Not from 1996. It decides every finite input, in a fast
// tier or, for coordinates more than 317 bits wide, in its wide tier.
// Out of line, so that stage A stays a small leaf function.
SHEWCHUK_NOINLINE
double insphere_after_filter(const double *pa, const double *pb, const double *pc,
                             const double *pd, const double *pe)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign = integer_stage::insphere(pa, pb, pc, pd, pe);
  if (sign == integer_stage::refused) {
    // Wider than the fast tiers hold, and inside the floating-point domain,
    // where the first call leaves the choice to its caller: the wide tier.
    // (That scales the coordinates a second time, which is a few percent
    // of what the wide tier costs.)
    return insphere_wide_tier(pa, pb, pc, pd, pe);
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

// What runs when stage A certifies det but its guard does not hold (rare;
// never inlined, so that stage A does not pay for it). Inside the
// floating-point domain no operation of stage A overflowed or underflowed,
// so det is returned after all, as in 1996. Outside, the integer stage
// decides.
SHEWCHUK_NOINLINE double insphere_guard_failed(const double *pa, const double *pb, const double *pc,
                                               const double *pd, const double *pe, double det)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::insphere(pa, pb, pc, pd, pe, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::refused) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

}  // namespace

/* predicates.c lines 4157-4262: insphere(), up to its first filter. What
 * follows the filter is not from 1996. */
double shewchuk_insphere(const double *pa, const double *pb, const double *pc,
                         const double *pd, const double *pe)
{
  double aex, bex, cex, dex;
  double aey, bey, cey, dey;
  double aez, bez, cez, dez;
  double aexbey, bexaey, bexcey, cexbey, cexdey, dexcey, dexaey, aexdey;
  double aexcey, cexaey, bexdey, dexbey;
  double alift, blift, clift, dlift;
  double ab, bc, cd, da, ac, bd;
  double abc, bcd, cda, dab;
  double aezplus, bezplus, cezplus, dezplus;
  double aexbeyplus, bexaeyplus, bexceyplus, cexbeyplus;
  double cexdeyplus, dexceyplus, dexaeyplus, aexdeyplus;
  double aexceyplus, cexaeyplus, bexdeyplus, dexbeyplus;
  double det;
  double permanent, errbound;

  aex = pa[0] - pe[0];
  bex = pb[0] - pe[0];
  cex = pc[0] - pe[0];
  dex = pd[0] - pe[0];
  aey = pa[1] - pe[1];
  bey = pb[1] - pe[1];
  cey = pc[1] - pe[1];
  dey = pd[1] - pe[1];
  aez = pa[2] - pe[2];
  bez = pb[2] - pe[2];
  cez = pc[2] - pe[2];
  dez = pd[2] - pe[2];

  aexbey = aex * bey;
  bexaey = bex * aey;
  ab = aexbey - bexaey;
  bexcey = bex * cey;
  cexbey = cex * bey;
  bc = bexcey - cexbey;
  cexdey = cex * dey;
  dexcey = dex * cey;
  cd = cexdey - dexcey;
  dexaey = dex * aey;
  aexdey = aex * dey;
  da = dexaey - aexdey;

  aexcey = aex * cey;
  cexaey = cex * aey;
  ac = aexcey - cexaey;
  bexdey = bex * dey;
  dexbey = dex * bey;
  bd = bexdey - dexbey;

  abc = aez * bc - bez * ac + cez * ab;
  bcd = bez * cd - cez * bd + dez * bc;
  cda = cez * da + dez * ac + aez * cd;
  dab = dez * ab + aez * bd + bez * da;

  alift = aex * aex + aey * aey + aez * aez;
  blift = bex * bex + bey * bey + bez * bez;
  clift = cex * cex + cey * cey + cez * cez;
  dlift = dex * dex + dey * dey + dez * dez;

  det = (dlift * abc - clift * dab) + (blift * cda - alift * bcd);

  aezplus = std::fabs(aez);
  bezplus = std::fabs(bez);
  cezplus = std::fabs(cez);
  dezplus = std::fabs(dez);
  aexbeyplus = std::fabs(aexbey);
  bexaeyplus = std::fabs(bexaey);
  bexceyplus = std::fabs(bexcey);
  cexbeyplus = std::fabs(cexbey);
  cexdeyplus = std::fabs(cexdey);
  dexceyplus = std::fabs(dexcey);
  dexaeyplus = std::fabs(dexaey);
  aexdeyplus = std::fabs(aexdey);
  aexceyplus = std::fabs(aexcey);
  cexaeyplus = std::fabs(cexaey);
  bexdeyplus = std::fabs(bexdey);
  dexbeyplus = std::fabs(dexbey);
  permanent = ((cexdeyplus + dexceyplus) * bezplus
               + (dexbeyplus + bexdeyplus) * cezplus
               + (bexceyplus + cexbeyplus) * dezplus)
            * alift
            + ((dexaeyplus + aexdeyplus) * cezplus
               + (aexceyplus + cexaeyplus) * dezplus
               + (cexdeyplus + dexceyplus) * aezplus)
            * blift
            + ((aexbeyplus + bexaeyplus) * dezplus
               + (bexdeyplus + dexbeyplus) * aezplus
               + (dexaeyplus + aexdeyplus) * bezplus)
            * clift
            + ((bexceyplus + cexbeyplus) * aezplus
               + (cexaeyplus + aexceyplus) * bezplus
               + (aexbeyplus + bexaeyplus) * cezplus)
            * dlift;
  errbound = isperrboundA * permanent;
  // Not from 1996: fabs(det) > errbound is tested on the bit patterns, and
  // det is returned only if, in addition, the guard of the filter holds
  // (filter_guard.h): then det, permanent and errbound are what an unbounded
  // exponent range would give, and the 1996 analysis applies. The guard reads
  // bit patterns and compares integers; coordinates are read from memory.
  if (guard::filter_certifies(det, errbound)) {
    // The four lifted coordinates bound all twelve differences, with far
    // fewer operations than testing the fifteen coordinates. Which form costs
    // less depends on what the compiler made of the filter (measured, see
    // docs/benchmarking.md): clang keeps the lifts in vector registers, where
    // adding them up is cheaper than taking them out one by one; either form
    // is a set of sums of squares in the sense of holds_for_squares().
#if defined(__clang__)
    if (guard::holds_for_squares(guard::insphere_guard, errbound,
                                 (alift + blift) + (clift + dlift))) [[likely]] {
#else
    if (guard::holds_for_squares(guard::insphere_guard, errbound, alift, blift, clift,
                                 dlift)) [[likely]] {
#endif
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
      return det;
    }
    return insphere_guard_failed(pa, pb, pc, pd, pe, det);
  }

  return insphere_after_filter(pa, pb, pc, pd, pe);
}

// ---------------------------------------------------------------------------
// The sign-returning interface. Not from 1996.
//
// The sign of the value the predicate returns, which is the exact sign for
// every finite input (docs/proofs/input-domain.md). A predicate returns a NaN
// exactly if a coordinate is not finite; a NaN compares false with
// everything, also with itself, and becomes SHEWCHUK_SIGN_NOT_FINITE here,
// never 0. These comparisons are in this translation unit on purpose: a
// caller compiled with -ffinite-math-only could not make them.
// ---------------------------------------------------------------------------
namespace {

inline int sign_of_result(double value) noexcept
{
  if (value > 0.0) return 1;
  if (value < 0.0) return -1;
  if (value == 0.0) return 0;
  return SHEWCHUK_SIGN_NOT_FINITE;
}

}  // namespace

int shewchuk_orient2d_sign(const double *pa, const double *pb, const double *pc)
{
  return sign_of_result(shewchuk_orient2d(pa, pb, pc));
}

int shewchuk_orient3d_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd)
{
  return sign_of_result(shewchuk_orient3d(pa, pb, pc, pd));
}

int shewchuk_incircle_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd)
{
  return sign_of_result(shewchuk_incircle(pa, pb, pc, pd));
}

int shewchuk_insphere_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd, const double *pe)
{
  return sign_of_result(shewchuk_insphere(pa, pb, pc, pd, pe));
}

#endif  // SHEWCHUK_PREDICATES_NO_INTEGER_STAGE

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only export of the internal expansion routine (test_hooks.h).
int shewchuk_hooked_fast_expansion_sum_zeroelim(int elen, const double *e, int flen,
                                                const double *f, double *h)
{
  return fast_expansion_sum_zeroelim(elen, e, flen, f, h);
}
#endif
