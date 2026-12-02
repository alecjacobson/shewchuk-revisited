/* Negative control for the symbol half of cmake/CheckNoFma.cmake: an object
 * that calls the C library's fma(). It is compiled so that the call stays a
 * call (tests/CMakeLists.txt), never linked and never run. */
#include <math.h>

#if defined(_MSC_VER) && !defined(__clang__)
/* Keep MSVC from expanding fma() inline where the target has the instruction. */
#pragma function(fma)
#endif

double shewchuk_test_calls_fma(double a, double b, double c) { return fma(a, b, c); }
