// shewchuk_fp_environment(): is the calling thread in the floating-point
// environment in which the predicates return the exact sign?
//
// The predicates (predicates.cpp) are exact if the thread that calls them
// rounds to nearest and has gradual underflow (docs/exactness.md, assumptions
// 1 and 4), and they must not be called with a floating-point trap enabled.
// They neither check nor change that state. This function is the check, for
// a caller to make where it wants one. It is a translation unit of its own:
// nothing is added to predicates.cpp, and nothing here is on the path of a
// predicate call.
//
// It only reads. No control bit and no exception flag is written, there is
// no state of its own, and no floating-point operation is performed (so it
// can be called with traps enabled, which is one of the things it reports).
//
// WHAT IS READ
//
//   x86-64; 32-bit x86 with SSE2 arithmetic (GCC, clang)   MXCSR
//   arm64 (GCC, clang; MSVC, which is not in the CI)       FPCR
//   anything else                                          the rounding mode
//                                                          through the C
//                                                          library, and
//                                                          SHEWCHUK_FP_UNKNOWN
//
// x86. The library's arithmetic on doubles is SSE2 arithmetic (a build for
// x87 arithmetic is refused by predicates.cpp), and MXCSR is the one register
// that governs it: the rounding mode, flush-to-zero, denormals-are-zero and
// the exception masks. So MXCSR is read directly, not through fegetround():
// glibc's fegetround() returns the rounding mode of the x87 control word
// only, and a caller can change one without the other (_mm_setcsr(),
// _MM_SET_ROUNDING_MODE()).
//   The x87 control word is not read. On x86-64 the library contains no x87
// instruction. On 32-bit x86 it uses the x87 register stack for one thing:
// a function that returns a double returns it there, which is a load and a
// store of a value that is a double already. Neither is rounded, whatever
// the x87 rounding and precision controls say, so those controls change
// nothing the library computes. An x87 exception that is unmasked could trap
// on such a load only for a signalling NaN or a subnormal number, and the
// predicates return neither (docs/exactness.md, "The check", says what was
// looked at in the object code and what is an argument). 32-bit x86 with
// MSVC, and Arm64EC, take the last row of the table: nothing has been
// examined there.
//
// arm64. FPCR holds the rounding mode, FZ, the trap enables and, on
// processors with FEAT_AFP (Armv8.7), the three alternate-handling bits FIZ,
// AH and NEP. fp_environment_bits.h says what each bit is taken to mean.
//
// HOW IT IS READ
//
// By an instruction that the compiler does not model: the STMXCSR intrinsic,
// an MRS in a volatile assembler statement, MSVC's _ReadStatusReg(). That
// matters. A compiler that is not told otherwise assumes the default
// environment and computes what it can at compile time, so a "read" by way of
// arithmetic (is 1 + 2^-60 still 1?) is folded to "default" before the
// program runs; and a read that the optimizer may take for a pure function
// of nothing can be merged with an earlier one across the caller's change of
// mode once link-time optimization has inlined this function. The second is
// not a thought experiment: with a plain assembler statement in place of the
// volatile one below, GCC 16, LLVM clang 22 and Apple clang 21 all leave one
// read of FPCR in a caller that asks three times, around a change of the
// rounding mode. The fallback, fegetround(), is a call into the C library,
// which is not folded either.
// library.fp_environment_function.* tests this function in every mode the
// test suite can set, also inlined into a caller built with -ffast-math and
// link-time optimization (.lto_fast_math_caller, the test that catches the
// merged read).
//
// SHEWCHUK_FP_ENVIRONMENT_PORTABLE (test only) selects the last row of the
// table on every target, so that the fallback is compiled and tested
// everywhere.
#include "shewchuk/predicates.h"

#include <cstdint>

#include "fp_environment_bits.h"

#if defined(SHEWCHUK_FP_ENVIRONMENT_PORTABLE) || defined(_M_ARM64EC)
#define SHEWCHUK_FP_ENVIRONMENT_READS_NOTHING 1
#elif defined(__x86_64__) || defined(_M_X64) || (defined(__i386__) && defined(__SSE2_MATH__))
#define SHEWCHUK_FP_ENVIRONMENT_READS_MXCSR 1
#include <xmmintrin.h>
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
#define SHEWCHUK_FP_ENVIRONMENT_READS_FPCR 1
#elif defined(_M_ARM64) && defined(_MSC_VER)
#define SHEWCHUK_FP_ENVIRONMENT_READS_FPCR 1
#include <intrin.h>
// ARM64_SYSREG(3, 3, 4, 4, 0), which <winnt.h> calls ARM64_FPCR.
#define SHEWCHUK_ARM64_FPCR 0x5A20
#else
#define SHEWCHUK_FP_ENVIRONMENT_READS_NOTHING 1
#endif

#if defined(SHEWCHUK_FP_ENVIRONMENT_READS_NOTHING)
#include <cfenv>

namespace {

#if defined(FE_TONEAREST)
bool rounds_to_nearest() { return std::fegetround() == FE_TONEAREST; }
#else
bool rounds_to_nearest() { return true; }
#endif

}  // namespace
#endif

int shewchuk_fp_environment(void) {
#if defined(SHEWCHUK_FP_ENVIRONMENT_READS_MXCSR)
  return shewchuk::detail::fp_environment_of_mxcsr(static_cast<std::uint32_t>(_mm_getcsr()));
#elif defined(SHEWCHUK_FP_ENVIRONMENT_READS_FPCR)
#if defined(_MSC_VER) && !defined(__clang__)
  const std::uint64_t fpcr = static_cast<std::uint64_t>(_ReadStatusReg(SHEWCHUK_ARM64_FPCR));
#else
  std::uint64_t fpcr;
  // volatile: the statement has an effect the compiler does not see, so two
  // of them are never merged and none is moved across a change of the mode.
  __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
#endif
  return shewchuk::detail::fp_environment_of_fpcr(fpcr);
#else
  // Flush-to-zero and the traps cannot be seen from here: never 0.
  //
  // The C library is asked through a volatile pointer, so that the compiler
  // does not know what is called. It would otherwise: GCC takes fegetround()
  // for a function whose value depends on memory only, and uses the value of
  // an earlier call again if nothing was stored in between. A change of the
  // rounding mode by an instruction (an assembler statement, an intrinsic)
  // is no store, so a caller that asks before and after such a change, and
  // into which link-time optimization has put this function, got the answer
  // from before the change (GCC 16 on arm64, where fegetround() reads the
  // register that the instruction writes).
  bool (*volatile ask)() = rounds_to_nearest;
  int result = SHEWCHUK_FP_UNKNOWN;
  if (!ask()) result |= SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
  return result;
#endif
}
