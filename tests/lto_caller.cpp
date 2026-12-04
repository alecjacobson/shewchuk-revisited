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
// `-flto=thin`, clang 21 (Apple's on macOS, and 21.1.8 on Linux) inlines
// three of them into the function above and into the three below, the int
// that the function above hands on is still right, and the comparison below
// is gone: the three functions return the constant 0, because the inlined
// conversion reads a double that the declaration calls no NaN
// (test_lto_caller.cpp has the numbers).
//
// One function per predicate: that is the shape in which the comparison was
// folded, through the C interface, as here, and through the C++ wrappers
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
