// A caller of the library compiled with hostile floating-point flags
// (-O3 -ffast-math) and with link-time optimization. See test_lto_caller.cpp.
//
// The build defines SHEWCHUK_LTO_CALLER (the name of the first function
// defined here; the others have a suffix appended) and renames the
// predicates, in both forms, to those of one of the library's
// link-time-optimized test builds (tests/CMakeLists.txt). The link-time
// optimizer sees this file and that build of the library together and may
// inline one into the other.
#include "shewchuk/predicates.h"

#define SHEWCHUK_LTO_PASTE_AGAIN(a, b) a##b
#define SHEWCHUK_LTO_PASTE(a, b) SHEWCHUK_LTO_PASTE_AGAIN(a, b)

// The value-returning form. That this file calls the four functions is also
// what the functions at its end rest on: clang declares a function that
// returns a double as never returning a NaN or an infinity in a file
// compiled with these flags (`declare nofpclass(nan inf) double
// @shewchuk_orient3d(...)`), and it writes that declaration only for a
// function the file uses.
extern "C" double SHEWCHUK_LTO_CALLER(int predicate, const double* c) {
  switch (predicate) {
    case 0: return shewchuk::orient2d(c, c + 2, c + 4);
    case 1: return shewchuk::orient3d(c, c + 3, c + 6, c + 9);
    case 2: return shewchuk::incircle(c, c + 2, c + 4, c + 6);
    default: return shewchuk::insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}

// The sign-returning form through the same caller. This file may not tell a
// NaN from a number (-ffast-math): here it only hands the int on. The
// comparisons that make the int are the library's (sign_of_result() in
// src/predicates.cpp), and they must not become this file's: a copy of a
// sign-returning function that is inlined here calls its predicate through
// the declaration above, which says that the value is no NaN.
extern "C" int SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, _sign)(int predicate, const double* c) {
  switch (predicate) {
    case 0: return shewchuk::orient2d_sign(c, c + 2, c + 4);
    case 1: return shewchuk::orient3d_sign(c, c + 3, c + 6, c + 9);
    case 2: return shewchuk::incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk::insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}

// A caller that asks, as the contract tells it to: is the int
// SHEWCHUK_SIGN_NOT_FINITE? 1 if it is, 0 if not. The comparison of two ints
// is this file's, and its flags allow it. What they must not do is decide it
// at compile time. Handing the int on is not enough of a test: with the four
// functions inlinable (the attribute SHEWCHUK_NOINLINE taken from them) and
// `-flto=thin`, Apple clang 21 inlines three of them into the function above
// and into the three below, the int that the function above hands on is
// still right, and the comparison below is gone: the three functions return
// the constant 0, because the inlined conversion reads a double that the
// declaration calls no NaN (test_lto_caller.cpp has the numbers; clang
// 21.1.8 on Linux gives the same count of wrong answers, and its object code
// was not read).
//
// One function per predicate: that is the shape in which clang folded the
// comparison, through the C interface, as here, and through the C++ wrappers
// alike. In one function with a switch over the four predicates, like the
// function above, the same compiler kept it.
extern "C" int SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, _orient2d_is_not_finite)(const double* c) {
  return shewchuk_orient2d_sign(c, c + 2, c + 4) == SHEWCHUK_SIGN_NOT_FINITE;
}
extern "C" int SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, _orient3d_is_not_finite)(const double* c) {
  return shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9) == SHEWCHUK_SIGN_NOT_FINITE;
}
extern "C" int SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, _incircle_is_not_finite)(const double* c) {
  return shewchuk_incircle_sign(c, c + 2, c + 4, c + 6) == SHEWCHUK_SIGN_NOT_FINITE;
}
extern "C" int SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, _insphere_is_not_finite)(const double* c) {
  return shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12) == SHEWCHUK_SIGN_NOT_FINITE;
}

// The same question once more, in the shape in which GCC gets it wrong when
// the four functions are inlinable: a function that has its compiler inline
// whatever it calls (the attribute `flatten`) and that computes with a
// double of its own. GCC compiles a function with one set of floating-point
// options. Measured with GCC 16.2 on arm64 macOS, the attribute
// SHEWCHUK_NOINLINE taken from the four functions and a caller compiled with
// -O3 -ffast-math (the same with -Ofast and with -O3 -ffinite-math-only):
//   - into a function like the four above, which computes with no double,
//     GCC inlines the sign-returning function, and the copy tells a NaN: the
//     answers are right. (A copy can have the first filter of the predicate
//     in it, and the multiplications and additions of that filter are then
//     fused, which the library's never are: whether a copy is contracted is
//     the caller's option.)
//   - a function that computes with a double of its own calls the
//     sign-returning function, and the answers are right;
//   - into such a function that is also marked `flatten`, GCC inlines the
//     sign-returning function and compiles the copy with the caller's
//     options, under which no value is a NaN: every call with a NaN or
//     infinite coordinate was answered 0, for each of the four predicates,
//     and a function of that shape that hands the int on handed on another
//     int than SHEWCHUK_SIGN_NOT_FINITE.
// With the attribute the four functions stay calls in each of these shapes
// (GCC does not inline a function marked noinline into one marked
// `flatten`), and every answer is right.
//
// The double of its own is a count of the calls, which the test reads; no
// coordinate takes part in it. clang knows `flatten` too, and with
// `-flto=thin`, which this test is built with, it leaves a call where the
// function is marked noinline. Where a compiler has no such attribute, the
// functions below are the four above with a count.
#if defined(__GNUC__)
#define SHEWCHUK_LTO_FLATTEN __attribute__((flatten))
#else
#define SHEWCHUK_LTO_FLATTEN
#endif
#define SHEWCHUK_LTO_NAME(suffix) SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, suffix)
extern "C" SHEWCHUK_LTO_FLATTEN int
SHEWCHUK_LTO_NAME(_orient2d_is_not_finite_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_orient2d_sign(c, c + 2, c + 4) == SHEWCHUK_SIGN_NOT_FINITE;
}
extern "C" SHEWCHUK_LTO_FLATTEN int
SHEWCHUK_LTO_NAME(_orient3d_is_not_finite_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9) == SHEWCHUK_SIGN_NOT_FINITE;
}
extern "C" SHEWCHUK_LTO_FLATTEN int
SHEWCHUK_LTO_NAME(_incircle_is_not_finite_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_incircle_sign(c, c + 2, c + 4, c + 6) == SHEWCHUK_SIGN_NOT_FINITE;
}
extern "C" SHEWCHUK_LTO_FLATTEN int
SHEWCHUK_LTO_NAME(_insphere_is_not_finite_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12) == SHEWCHUK_SIGN_NOT_FINITE;
}

// The value-returning form in a function of that shape (issue #126). Here it
// is not a comparison that is lost but the arithmetic: GCC compiles a copy
// of a predicate that it inlines into a function of this file with this
// file's options, and contraction into fused multiply-add is one of them,
// on by default. Measured with GCC 16.2 on arm64 macOS and the library as it
// was until that issue, the predicates inlinable:
//   - with these flags (-O3 -ffast-math) GCC calls the predicates from the
//     function at the top of this file, because the floating-point options
//     of the two sides differ, and inlines them into a function marked
//     `flatten`, where it does not ask: the first filters of orient3d,
//     incircle and insphere then have 4, 7 and 13 fused multiply-adds, which
//     the library's code never has, and the functions below returned another
//     double than the library for 96,528 of the 920,000 cases of the corpus
//     (no other sign). The error bound of a first filter is derived for
//     operations that are each rounded once; no proof of the project covers
//     a filter with fused operations;
//   - a caller compiled with plain -O3 needs no `flatten` for it: GCC's
//     options for contraction are not among those that have to agree, so
//     the plainest function that calls a predicate from one place gets the
//     copy (tools/lto_caller_scan.py has that shape, and every other one
//     that was measured).
// With the predicates kept out of their callers (SHEWCHUK_KEPT_OUT_OF_CALLERS
// in src/predicates.cpp) the functions below call them, and every double is
// the library's.
//
// For a coordinate that is not finite the double is a NaN, and this file's
// flags say that there is none. The functions only hand it on; the test
// tells the NaN by its bits, behind a volatile object.
extern "C" SHEWCHUK_LTO_FLATTEN double
SHEWCHUK_LTO_NAME(_orient2d_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_orient2d(c, c + 2, c + 4);
}
extern "C" SHEWCHUK_LTO_FLATTEN double
SHEWCHUK_LTO_NAME(_orient3d_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_orient3d(c, c + 3, c + 6, c + 9);
}
extern "C" SHEWCHUK_LTO_FLATTEN double
SHEWCHUK_LTO_NAME(_incircle_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_incircle(c, c + 2, c + 4, c + 6);
}
extern "C" SHEWCHUK_LTO_FLATTEN double
SHEWCHUK_LTO_NAME(_insphere_flat)(const double* c, double* calls) {
  *calls += 1.0;
  return shewchuk_insphere(c, c + 3, c + 6, c + 9, c + 12);
}
