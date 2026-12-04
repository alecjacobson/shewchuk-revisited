// A caller of the library compiled with nothing hostile at all: -O3 and the
// compiler's own floating-point options, with link-time optimization. See
// test_lto_caller.cpp, which calls the four functions below next to those of
// lto_caller.cpp (a caller compiled with -O3 -ffast-math).
//
// This is the caller that needs no unusual flag to get the library's
// arithmetic changed (issue #126). GCC's own option for contraction is
// -ffp-contract=fast, and GCC compiles a copy of a predicate that it inlines
// into a function of this file with this file's options. Whether the options
// of the two sides allow the inlining GCC asks only for some options, and
// contraction is not one of them. Measured with the predicates inlinable, as
// they were until that issue (tools/lto_caller_scan.py, GCC 13.3, 14.2 and
// 15.2 on x86-64 Linux, GCC 16.2 on arm64 macOS): a program that calls a
// predicate from one place gets the first filter of orient3d, incircle and
// insphere as a part of the calling function, with 4, 7 and 12 fused
// multiply-adds, whatever the shape of that function; and the doubles it
// gets are not the library's for a quarter of its calls. With the flags of
// lto_caller.cpp the same compilers call the predicates on x86-64 (the two
// sides then differ in options that GCC does ask for), so the functions of
// that file fail without the remedy only where GCC does not ask, which is
// GCC for arm64. The functions below fail without it with every GCC.
//
// They are marked `flatten` because this test's program calls each predicate
// from several places, where GCC inlines by its own estimate of the gain;
// `flatten` takes that estimate out of the test. The count of the calls in a
// double is the shape of the functions of lto_caller.cpp, and is read by the
// test.
//
// The build defines SHEWCHUK_LTO_CALLER (the prefix of the functions defined
// here) and renames the predicates to those of the link-time-optimized
// library that lto_caller.cpp is linked with (tests/CMakeLists.txt).
#include "shewchuk/predicates.h"

#define SHEWCHUK_LTO_PASTE_AGAIN(a, b) a##b
#define SHEWCHUK_LTO_PASTE(a, b) SHEWCHUK_LTO_PASTE_AGAIN(a, b)
#define SHEWCHUK_LTO_NAME(suffix) SHEWCHUK_LTO_PASTE(SHEWCHUK_LTO_CALLER, suffix)
#if defined(__GNUC__)
#define SHEWCHUK_LTO_FLATTEN __attribute__((flatten))
#else
#define SHEWCHUK_LTO_FLATTEN
#endif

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
