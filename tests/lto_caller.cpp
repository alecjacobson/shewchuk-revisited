// A caller of the library compiled with hostile floating-point flags
// (-O3 -ffast-math) and with link-time optimization. See test_lto_caller.cpp.
//
// The build defines SHEWCHUK_LTO_CALLER (the name of the first function
// defined here; the second has `_sign` appended) and renames the predicates,
// in both forms, to those of one of the library's link-time-optimized test
// builds (tests/CMakeLists.txt). The link-time optimizer sees this file and
// that build of the library together and may inline one into the other.
#include "shewchuk/predicates.h"

#define SHEWCHUK_LTO_PASTE_AGAIN(a, b) a##b
#define SHEWCHUK_LTO_PASTE(a, b) SHEWCHUK_LTO_PASTE_AGAIN(a, b)

extern "C" double SHEWCHUK_LTO_CALLER(int predicate, const double* c) {
  switch (predicate) {
    case 0: return shewchuk::orient2d(c, c + 2, c + 4);
    case 1: return shewchuk::orient3d(c, c + 3, c + 6, c + 9);
    case 2: return shewchuk::incircle(c, c + 2, c + 4, c + 6);
    default: return shewchuk::insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}

// The sign-returning form through the same caller. This file may not tell a
// NaN from a number (-ffast-math): it only hands the int on. The comparisons
// that make the int are the library's (sign_of_result() in
// src/predicates.cpp), and they must not become this file's: clang declares
// every function that returns a double as never returning a NaN in a file
// compiled with these flags, the library's among them, and a copy of a
// sign-returning function that is inlined here is compiled under that
// declaration.
extern "C" int SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, _sign)(int predicate, const double* c) {
  switch (predicate) {
    case 0: return shewchuk::orient2d_sign(c, c + 2, c + 4);
    case 1: return shewchuk::orient3d_sign(c, c + 3, c + 6, c + 9);
    case 2: return shewchuk::incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk::insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}
