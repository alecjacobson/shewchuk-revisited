/* Adaptive exact geometric predicates (after Shewchuk, 1996). C99 or later, C++11 or later.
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
 * shewchuk_fp_environment(), declared below, tells a caller whether the
 * calling thread is in that environment.
 *
 * Floating-point exception flags: the functions may raise inexact (on most
 * calls), overflow, underflow and invalid, also on calls whose exact sign
 * they return, and in some builds on inputs for which no operation of the
 * source overflows or underflows. The flags a call leaves behind mean
 * nothing. Do not call the functions with floating-point traps enabled: a
 * raised flag would then stop the program. (shewchuk_fp_environment()
 * reports enabled traps as well.)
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

/* shewchuk_fp_environment() says whether the calling thread is, at the time
 * of the call, in the floating-point environment in which the predicates
 * above return the exact sign. It returns 0 only if the thread rounds to
 * nearest, subnormal numbers are neither replaced by zero as results nor read
 * as zero as operands, and no floating-point exception traps. In every other
 * case, also when it cannot tell, it returns the bitwise OR of those of the
 * four constants below that apply. Any value other than 0 means: do not rely
 * on a predicate called now.
 *
 * It reads the control register of the thread (MXCSR on x86-64 and on 32-bit
 * x86 with SSE2 arithmetic, FPCR on arm64) at every call, and it only reads:
 * it changes no control bit, raises and clears no exception flag, keeps no
 * state, and may be called from any thread, also while traps are enabled.
 * Where the library has no way to read the register (any other processor;
 * 32-bit x86 with MSVC; Arm64EC), it asks the C library for the rounding
 * mode and always sets SHEWCHUK_FP_UNKNOWN: it does not return 0 for an
 * environment it cannot see.
 *
 * What it cannot know:
 *   - anything but the present state of the calling thread. Code that runs
 *     after the check can change the environment (a library call, a signal
 *     handler, the start-up code of a module loaded later), every other
 *     thread has an environment of its own, and what a new thread starts
 *     with is the platform's choice. Check in the thread that calls the
 *     predicates, as close to the calls as the cost allows;
 *   - how the library was built. A 0 says nothing about the flags
 *     src/predicates.cpp was compiled with, which exactness depends on as
 *     much (see the end of the comment at the top of this file).
 * The predicates themselves do not call it. */
int shewchuk_fp_environment(void);

/* The rounding mode is not round-to-nearest. Wrong signs are possible. */
#define SHEWCHUK_FP_ROUNDING_NOT_NEAREST 1
/* Results in the subnormal range are replaced by zero, or subnormal operands
 * are read as zero (flush-to-zero, denormals-are-zero: MXCSR.FTZ, MXCSR.DAZ;
 * FPCR.FZ, FPCR.FIZ). Wrong signs are possible. */
#define SHEWCHUK_FP_SUBNORMALS_ARE_ZERO 2
/* At least one floating-point exception is set to trap. The signs are not
 * affected, but the predicates raise exception flags on ordinary calls, and
 * with a trap enabled such a call stops the program. */
#define SHEWCHUK_FP_TRAPS_ENABLED 4
/* The function cannot tell. Either the library has no way to read the
 * environment, or all of it, on this target, or the processor is in a mode
 * in which the predicates have not been examined: on arm64 the alternate
 * handling of FEAT_AFP (FPCR.AH, FPCR.NEP), and on x86 and arm64 any control
 * bit that this version of the library does not know. */
#define SHEWCHUK_FP_UNKNOWN 8

#ifdef __cplusplus
} /* extern "C" */

/* The same functions as shewchuk::orient2d(...), shewchuk::orient2d_sign(...),
 * shewchuk::fp_environment() etc., and the constants as
 * shewchuk::sign_not_finite, shewchuk::fp_rounding_not_nearest etc.
 *
 * For a caller in C++11 or any later standard. Each constant is a
 * `constexpr int` with the value of its macro: a constant expression, so it
 * can be a case label, an array bound or a template argument. From C++17 on
 * it is an inline variable, one object in the whole program. C++11 and C++14
 * have no inline variables; there every translation unit that includes this
 * header has a constant of its own (internal linkage), with the same type
 * and value. The difference shows only to code that takes the address of a
 * constant or binds a reference to it. */
namespace shewchuk {

#ifdef __cpp_inline_variables
inline constexpr int sign_not_finite = SHEWCHUK_SIGN_NOT_FINITE;
#else
constexpr int sign_not_finite = SHEWCHUK_SIGN_NOT_FINITE;
#endif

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

#ifdef __cpp_inline_variables
inline constexpr int fp_rounding_not_nearest = SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
inline constexpr int fp_subnormals_are_zero = SHEWCHUK_FP_SUBNORMALS_ARE_ZERO;
inline constexpr int fp_traps_enabled = SHEWCHUK_FP_TRAPS_ENABLED;
inline constexpr int fp_unknown = SHEWCHUK_FP_UNKNOWN;
#else
constexpr int fp_rounding_not_nearest = SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
constexpr int fp_subnormals_are_zero = SHEWCHUK_FP_SUBNORMALS_ARE_ZERO;
constexpr int fp_traps_enabled = SHEWCHUK_FP_TRAPS_ENABLED;
constexpr int fp_unknown = SHEWCHUK_FP_UNKNOWN;
#endif

inline int fp_environment() { return shewchuk_fp_environment(); }

} /* namespace shewchuk */
#endif

#endif
