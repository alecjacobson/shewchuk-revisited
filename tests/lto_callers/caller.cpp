// The callers of the scan of link-time-optimized callers
// (tools/lto_caller_scan.py; docs/exactness.md, "Callers' flags and
// link-time optimization").
//
// One function per predicate that calls the value-returning function and
// returns what it gets. The scan compiles this file with a caller's flags
// and for link-time optimization, links it with a link-time-optimized build
// of the library, and asks two things of each function: does it still call
// the predicate, or did the optimizer put a copy of the predicate into it;
// and does it return what the shipped library returns.
//
// The shape of the functions is chosen on the command line:
//   SHAPE_FLATTEN  the function asks its compiler to inline whatever it
//                  calls: `flatten` (GCC, clang), [[msvc::flatten]] (MSVC);
//   SHAPE_FORCED   the call itself is marked to be inlined:
//                  [[clang::always_inline]] on the statement (clang),
//                  [[msvc::forceinline_calls]] (MSVC). GCC has no attribute
//                  for a statement. Its form is a function of the caller
//                  that is marked always_inline and makes the call, and
//                  that forces the wrapper into its caller, not the
//                  predicate into the wrapper: with GCC 16.2 (arm64 macOS;
//                  callers at -O3, -O2, -Os and -O3 -ffast-math, the
//                  library compiled for link-time optimization) such a
//                  caller got what the plainest one gets, copies with
//                  fused operations at -O3 and calls otherwise. So the
//                  scan has no such row for GCC: it would be the plain row
//                  again;
//   SHAPE_FP       the function computes with a double of its own besides
//                  the value it hands on: a count of its calls. No
//                  coordinate takes part in it. GCC decides by it whether
//                  the floating-point options of the caller and of the
//                  function it would inline have to agree.
// Without any of them the function is the plainest caller there is.
#include "shewchuk/predicates.h"

#if defined(SHAPE_FLATTEN) && (defined(__GNUC__) || defined(__clang__))
#define SCAN_FUNCTION __attribute__((flatten))
#define SCAN_STATEMENT
#elif defined(SHAPE_FLATTEN) && defined(_MSC_VER)
#define SCAN_FUNCTION
#define SCAN_STATEMENT [[msvc::flatten]]
#elif defined(SHAPE_FORCED) && defined(__clang__)
#define SCAN_FUNCTION
#define SCAN_STATEMENT [[clang::always_inline]]
#elif defined(SHAPE_FORCED) && defined(_MSC_VER)
#define SCAN_FUNCTION
#define SCAN_STATEMENT [[msvc::forceinline_calls]]
#else
#define SCAN_FUNCTION
#define SCAN_STATEMENT
#endif

// The judge is not compiled for link-time optimization. With GCC's
// -fwhole-program, which takes the link-time-optimized files for the whole
// program, the four functions below would otherwise become local to them.
#if defined(__GNUC__) && !defined(__clang__)
#define SCAN_VISIBLE __attribute__((externally_visible))
#else
#define SCAN_VISIBLE
#endif

#ifdef SHAPE_FP
#define SCAN_COUNT(calls) (*(calls) += 1.0)
#else
#define SCAN_COUNT(calls) ((void)(calls))
#endif

extern "C" SCAN_VISIBLE SCAN_FUNCTION double scan_orient2d(const double* c, double* calls) {
  SCAN_COUNT(calls);
  SCAN_STATEMENT return shewchuk_orient2d(c, c + 2, c + 4);
}

extern "C" SCAN_VISIBLE SCAN_FUNCTION double scan_orient3d(const double* c, double* calls) {
  SCAN_COUNT(calls);
  SCAN_STATEMENT return shewchuk_orient3d(c, c + 3, c + 6, c + 9);
}

extern "C" SCAN_VISIBLE SCAN_FUNCTION double scan_incircle(const double* c, double* calls) {
  SCAN_COUNT(calls);
  SCAN_STATEMENT return shewchuk_incircle(c, c + 2, c + 4, c + 6);
}

extern "C" SCAN_VISIBLE SCAN_FUNCTION double scan_insphere(const double* c, double* calls) {
  SCAN_COUNT(calls);
  SCAN_STATEMENT return shewchuk_insphere(c, c + 3, c + 6, c + 9, c + 12);
}
