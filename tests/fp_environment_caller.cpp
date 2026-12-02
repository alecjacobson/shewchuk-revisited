// The code that calls shewchuk_fp_environment() in the tests of that function
// (test_fp_environment_function.cpp): once before a change of the
// floating-point environment, once inside it and once after it is undone.
//
// The three calls are in one function on purpose. If the optimizer could
// take the function for one whose value depends on nothing, or on nothing
// that has changed, which a read of a control register looks like, it would
// compute the value once and use it again. That can only happen where the
// optimizer sees the function's body next to its caller, so this file is
// compiled several ways (tests/CMakeLists.txt): with the flags of the tests
// against the shipped library; and with -O3 -ffast-math (MSVC: /fp:fast) and
// link-time optimization against a copy of src/fp_environment.cpp in the
// same link-time-optimized program, which is the hostile case: flags that
// tell the compiler to assume the default environment, and the function
// inlined here.
//
// Two functions, for the two ways a caller changes its environment:
//
//   <name>()                  the change and its undoing are callbacks: calls
//                             the optimizer cannot see through, as a call of
//                             fesetround() is;
//   <name>_register_change()  the change is made here, by one instruction
//                             that writes the control register (what
//                             _mm_setcsr() and the like are). No call stands
//                             between the read before and the read inside,
//                             and nothing that the optimizer takes for a
//                             store to memory. A read that it believes to
//                             depend on memory only survives the first
//                             function and not this one.
//
// The build defines SHEWCHUK_FP_ENVIRONMENT_CALLER, the name of the first
// function, and may define SHEWCHUK_FP_ENVIRONMENT_FUNCTION, the name of the
// function that is called: a copy of shewchuk_fp_environment() under another
// name.
//
// The function is declared here and called under its C name. The public
// header is not included, on purpose: its inline wrapper
// shewchuk::fp_environment() would be one inline function with two bodies in
// a program that links two of these files, and a linker keeps one. (MSVC's
// link-time code generation did: the caller of the portable copy then called
// the other function.) The wrapper is tested by test_api.cpp and by
// test_fp_environment_function.cpp itself.
//
// With SHEWCHUK_FP_ENVIRONMENT_CALLER_ALWAYS_DEFAULT this is the NEGATIVE
// CONTROL of the test: not the library's function but one that answers "the
// default environment" in every environment, which is what a read that was
// computed at compile time amounts to.
//
// With SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN, the name of a function of the
// test, this is the NEGATIVE CONTROL of the check that the function writes
// nothing: the library's function, and after it a call of that function,
// which writes the exception flags of the thread. Together they are a
// function that returns the right bits and does not only read.
#if !defined(SHEWCHUK_FP_ENVIRONMENT_FUNCTION)
#define SHEWCHUK_FP_ENVIRONMENT_FUNCTION shewchuk_fp_environment
#endif
extern "C" int SHEWCHUK_FP_ENVIRONMENT_FUNCTION(void);
#if defined(SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN)
extern "C" void SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN(void);
#endif

#if defined(_M_ARM64EC)
// Not examined.
#elif defined(__x86_64__) || defined(_M_X64) || (defined(__i386__) && defined(__SSE2__))
#include <xmmintrin.h>
#define SHEWCHUK_CALLER_WRITES_MXCSR 1
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
#define SHEWCHUK_CALLER_WRITES_FPCR 1
#elif defined(_M_ARM64) && defined(_MSC_VER)
#include <intrin.h>
#define SHEWCHUK_CALLER_WRITES_FPCR 1
// ARM64_SYSREG(3, 3, 4, 4, 0), which <winnt.h> calls ARM64_FPCR.
#define SHEWCHUK_CALLER_ARM64_FPCR 0x5A20
#endif

namespace {

#if defined(SHEWCHUK_FP_ENVIRONMENT_CALLER_ALWAYS_DEFAULT)
inline int report() { return 0; }
#elif defined(SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN)
inline int report() {
  const int result = SHEWCHUK_FP_ENVIRONMENT_FUNCTION();
  SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN();
  return result;
}
#else
inline int report() { return SHEWCHUK_FP_ENVIRONMENT_FUNCTION(); }
#endif

}  // namespace

#define SHEWCHUK_CALLER_PASTE(a, b) a##b
#define SHEWCHUK_CALLER_NAME(a, b) SHEWCHUK_CALLER_PASTE(a, b)

// The three answers are kept in locals and stored at the end: a store to
// memory between two reads is something else that keeps the optimizer from
// merging them.
extern "C" void SHEWCHUK_FP_ENVIRONMENT_CALLER(void (*change)(void*), void (*undo)(void*),
                                               void* context, int reports[3]) {
  const int before = report();
  change(context);
  const int inside = report();
  undo(context);
  const int after = report();
  reports[0] = before;
  reports[1] = inside;
  reports[2] = after;
}

// Rounding toward zero, selected by a write to the control register in this
// function. Between the read before and the read inside there is that write
// and nothing else: no call, no store. observe() is called inside the
// change, after the read that matters. Returns 0, and reports nothing, where
// this file has no way to write the register.
extern "C" int SHEWCHUK_CALLER_NAME(SHEWCHUK_FP_ENVIRONMENT_CALLER, _register_change)(
    void (*observe)(void*), void* context, int reports[3]) {
#if defined(SHEWCHUK_CALLER_WRITES_MXCSR)
  // RC, bits 13 and 14 of MXCSR: 11 is round toward zero. The x87 control
  // word is left alone.
  const unsigned int saved = _mm_getcsr();
  const int before = report();
  _mm_setcsr(saved | 0x6000u);
  const int inside = report();
  observe(context);
  _mm_setcsr(saved);
  const int after = report();
#elif defined(SHEWCHUK_CALLER_WRITES_FPCR) && defined(_MSC_VER) && !defined(__clang__)
  // RMode, bits 22 and 23 of FPCR: 11 is round toward zero.
  const __int64 saved = _ReadStatusReg(SHEWCHUK_CALLER_ARM64_FPCR);
  const int before = report();
  _WriteStatusReg(SHEWCHUK_CALLER_ARM64_FPCR, saved | (__int64{3} << 22));
  const int inside = report();
  observe(context);
  _WriteStatusReg(SHEWCHUK_CALLER_ARM64_FPCR, saved);
  const int after = report();
#elif defined(SHEWCHUK_CALLER_WRITES_FPCR)
  unsigned long long saved;
  __asm__ __volatile__("mrs %0, fpcr" : "=r"(saved));
  const int before = report();
  __asm__ __volatile__("msr fpcr, %0" : : "r"(saved | (3ull << 22)));
  const int inside = report();
  observe(context);
  __asm__ __volatile__("msr fpcr, %0" : : "r"(saved));
  const int after = report();
#else
  (void)observe;
  (void)context;
  (void)reports;
  return 0;
#endif
#if defined(SHEWCHUK_CALLER_WRITES_MXCSR) || defined(SHEWCHUK_CALLER_WRITES_FPCR)
  reports[0] = before;
  reports[1] = inside;
  reports[2] = after;
  return 1;
#endif
}
