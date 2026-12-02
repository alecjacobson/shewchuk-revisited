/* Adaptive exact geometric predicates (after Shewchuk, 1996). C and C++.
 *
 * Each predicate comes in two forms.
 *
 * shewchuk_<name>_sign() returns the sign of the determinant below, evaluated
 * without any roundoff, as an int: +1, 0 or -1. If a coordinate is an
 * infinity or a NaN it returns SHEWCHUK_SIGN_NOT_FINITE, which is none of the
 * three: an input without a determinant is never reported as degenerate.
 *
 * shewchuk_<name>() returns a double whose SIGN is that sign, as the 1996
 * functions do. Only the sign means anything. The magnitude must not be
 * relied on: depending on which internal stage decides a call, the value is
 * an approximation of the determinant or just -1.0, 0.0 or +1.0. If a
 * coordinate is an infinity or a NaN the value is a NaN, which is neither
 * > 0 nor < 0: code that tests only those two treats it as zero.
 *
 *   orient2d(a, b, c)        > 0 if a, b, c are in counterclockwise order,
 *                            < 0 if clockwise, 0 if collinear
 *   orient3d(a, b, c, d)     > 0 if d is below the plane through a, b, c
 *                              (a, b, c appear clockwise seen from d),
 *                            0 if coplanar
 *   incircle(a, b, c, d)     > 0 if d is inside the circle through a, b, c,
 *                              for a, b, c counterclockwise; 0 if cocircular
 *   insphere(a, b, c, d, e)  > 0 if e is inside the sphere through a..d,
 *                              for orient3d(a, b, c, d) > 0; 0 if cospherical
 *
 * Points are arrays of 2 (orient2d, incircle) or 3 (orient3d, insphere)
 * doubles. The functions never write through their arguments, keep no state,
 * need no initialization call and may be called from any number of threads.
 *
 * Domain: every finite double. If all coordinates are finite, the sign is
 * exact, whatever their magnitudes: subnormal numbers, numbers near the
 * largest double and any mixture included. (The 1996 code is exact only as
 * long as no intermediate operation overflows or underflows.)
 *
 * This holds in the default floating-point environment: rounding to nearest,
 * and subnormal numbers enabled. A thread that has selected another rounding
 * mode, or flush-to-zero / denormals-are-zero (as -ffast-math start-up code
 * does on some platforms), can get wrong signs: zero for a nonzero
 * determinant, and the opposite of the exact sign. The functions neither
 * check nor change the rounding mode or the handling of subnormal numbers.
 *
 * Floating-point exception flags: the functions may raise inexact (on most
 * calls), overflow, underflow and invalid, also on calls whose exact sign
 * they return, and in some builds on inputs for which no operation of the
 * source overflows or underflows. The flags a call leaves behind mean
 * nothing. Do not call the functions with floating-point traps enabled: a
 * raised flag would then stop the program.
 *
 * The functions are defined in the compiled library, which the project's
 * build compiles with the floating-point flags exactness depends on. The code
 * that includes this header may be compiled with any flags. */
#ifndef SHEWCHUK_PREDICATES_H
#define SHEWCHUK_PREDICATES_H

#ifdef __cplusplus
extern "C" {
#endif

double shewchuk_orient2d(const double *pa, const double *pb, const double *pc);
double shewchuk_orient3d(const double *pa, const double *pb, const double *pc,
                         const double *pd);
double shewchuk_incircle(const double *pa, const double *pb, const double *pc,
                         const double *pd);
double shewchuk_insphere(const double *pa, const double *pb, const double *pc,
                         const double *pd, const double *pe);

/* What the _sign functions return if a coordinate is an infinity or a NaN.
 * Not a sign: neither 0 nor +1 nor -1, and neither is its negation. */
#define SHEWCHUK_SIGN_NOT_FINITE 2

int shewchuk_orient2d_sign(const double *pa, const double *pb, const double *pc);
int shewchuk_orient3d_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd);
int shewchuk_incircle_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd);
int shewchuk_insphere_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd, const double *pe);

#ifdef __cplusplus
} /* extern "C" */

/* The same functions as shewchuk::orient2d(...), shewchuk::orient2d_sign(...)
 * etc., and the constant as shewchuk::sign_not_finite. */
namespace shewchuk {

inline constexpr int sign_not_finite = SHEWCHUK_SIGN_NOT_FINITE;

inline int orient2d_sign(const double *pa, const double *pb, const double *pc) {
  return shewchuk_orient2d_sign(pa, pb, pc);
}
inline int orient3d_sign(const double *pa, const double *pb, const double *pc, const double *pd) {
  return shewchuk_orient3d_sign(pa, pb, pc, pd);
}
inline int incircle_sign(const double *pa, const double *pb, const double *pc, const double *pd) {
  return shewchuk_incircle_sign(pa, pb, pc, pd);
}
inline int insphere_sign(const double *pa, const double *pb, const double *pc, const double *pd,
                         const double *pe) {
  return shewchuk_insphere_sign(pa, pb, pc, pd, pe);
}

inline double orient2d(const double *pa, const double *pb, const double *pc) {
  return shewchuk_orient2d(pa, pb, pc);
}
inline double orient3d(const double *pa, const double *pb, const double *pc, const double *pd) {
  return shewchuk_orient3d(pa, pb, pc, pd);
}
inline double incircle(const double *pa, const double *pb, const double *pc, const double *pd) {
  return shewchuk_incircle(pa, pb, pc, pd);
}
inline double insphere(const double *pa, const double *pb, const double *pc, const double *pd,
                       const double *pe) {
  return shewchuk_insphere(pa, pb, pc, pd, pe);
}

} /* namespace shewchuk */
#endif

#endif
