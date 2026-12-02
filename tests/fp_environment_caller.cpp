// The code that calls shewchuk_fp_environment() in the tests of that function
// (test_fp_environment_function.cpp): once before a change of the
// floating-point environment, once inside it and once after it is undone.
//
// The three calls are in one function on purpose. If the optimizer could
// take the function for one whose value depends on nothing, which a read of
// a control register looks like, it would compute the value once and use it
// three times. That can only happen where the optimizer sees the function's
// body next to its caller, so this file is compiled several ways
// (tests/CMakeLists.txt): with the flags of the tests against the shipped
// library; and with -O3 -ffast-math (MSVC: /fp:fast) and link-time
// optimization against a copy of src/fp_environment.cpp in the same
// link-time-optimized program, which is the hostile case: flags that tell
// the compiler to assume the default environment, and the function inlined
// here.
//
// The build defines SHEWCHUK_FP_ENVIRONMENT_CALLER, the name of the function
// defined here. It may rename shewchuk_fp_environment to a copy of the
// function under another name.
//
// With SHEWCHUK_FP_ENVIRONMENT_CALLER_ALWAYS_DEFAULT this is the NEGATIVE
// CONTROL of the test: not the library's function but one that answers "the
// default environment" in every environment, which is what a read that was
// computed at compile time amounts to.
#include "shewchuk/predicates.h"

namespace {

#if defined(SHEWCHUK_FP_ENVIRONMENT_CALLER_ALWAYS_DEFAULT)
inline int report() { return 0; }
#else
inline int report() { return shewchuk::fp_environment(); }
#endif

}  // namespace

extern "C" void SHEWCHUK_FP_ENVIRONMENT_CALLER(void (*change)(void*), void (*undo)(void*),
                                               void* context, int reports[3]) {
  reports[0] = report();
  change(context);
  reports[1] = report();
  undo(context);
  reports[2] = report();
}
