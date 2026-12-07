// What shewchuk_fp_environment() (fp_environment.cpp) makes of the contents
// of a floating-point control register: MXCSR on x86, FPCR on arm64.
//
// Integer arithmetic only, and the same on every target, so that the test
// suite checks both tables wherever it runs (library.fp_environment_function.
// default), not only on the processors that have the register.
//
// The rule for both registers: every bit is either one this file names, with
// what it means for the predicates, or it makes the answer
// SHEWCHUK_FP_UNKNOWN. A control bit of a later processor that this file has
// never heard of is therefore never read as "the default environment".
#ifndef SHEWCHUK_FP_ENVIRONMENT_BITS_H
#define SHEWCHUK_FP_ENVIRONMENT_BITS_H

#include <cstdint>
#include "pragma_state_again.h"  // in a source of the library: the pragma state that the file above may have left is put back, or refused
#include "shewchuk/predicates.h"
#include "pragma_state_again.h"  // again: the public header is found on the include path, where a directory of a consuming project stands in front of the project's own
// Everything here is in an unnamed namespace, as in integer_stage.h: nothing
// of it may become a symbol of the library. Without it, a build that does
// not inline (Debug) puts the two functions into the library's object code
// as external symbols without the shewchuk_ prefix, which library.symbols
// rejects.
namespace shewchuk::detail {
namespace {

// --- x86: MXCSR, the control and status register of the SSE unit ------------
// Bits 0 to 5 are the six exception flags; they are status, not control.
// Bit 6, DAZ: a subnormal operand is read as zero.
inline constexpr std::uint32_t mxcsr_daz = std::uint32_t{1} << 6;
// Bits 7 to 12: the masks of the invalid, denormal-operand, divide-by-zero,
// overflow, underflow and precision (inexact) exceptions. A mask that is 0
// means that the exception traps.
inline constexpr std::uint32_t mxcsr_exception_masks = std::uint32_t{0x3F} << 7;
// Bits 13 and 14, RC: 00 is round to nearest (ties to even).
inline constexpr std::uint32_t mxcsr_rounding_control = std::uint32_t{3} << 13;
// Bit 15, FTZ: a result in the subnormal range is replaced by zero.
inline constexpr std::uint32_t mxcsr_ftz = std::uint32_t{1} << 15;
inline constexpr std::uint32_t mxcsr_exception_flags = std::uint32_t{0x3F};
// The value after a processor reset, and what a thread starts with.
inline constexpr std::uint32_t mxcsr_default = 0x1F80;

constexpr int fp_environment_of_mxcsr(std::uint32_t mxcsr) {
  int result = 0;
  if ((mxcsr & mxcsr_rounding_control) != 0) result |= SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
  if ((mxcsr & (mxcsr_ftz | mxcsr_daz)) != 0) result |= SHEWCHUK_FP_SUBNORMALS_ARE_ZERO;
  if ((mxcsr & mxcsr_exception_masks) != mxcsr_exception_masks) result |= SHEWCHUK_FP_TRAPS_ENABLED;
  // Bits 16 to 31 are reserved (bit 17 is the misaligned-exception mask of
  // some AMD processors, which is not about arithmetic).
  const std::uint32_t known = mxcsr_exception_flags | mxcsr_daz | mxcsr_exception_masks |
                              mxcsr_rounding_control | mxcsr_ftz;
  if ((mxcsr & ~known) != 0) result |= SHEWCHUK_FP_UNKNOWN;
  return result;
}

// --- arm64: FPCR, the floating-point control register -----------------------
// Bits 22 and 23, RMode: 00 is round to nearest (ties to even).
inline constexpr std::uint64_t fpcr_rounding_mode = std::uint64_t{3} << 22;
// Bit 24, FZ: flush-to-zero. A result in the subnormal range is replaced by
// zero and (unless AH is set) a subnormal operand is read as zero.
inline constexpr std::uint64_t fpcr_fz = std::uint64_t{1} << 24;
// Bit 0, FIZ (FEAT_AFP, Armv8.7): a subnormal operand is read as zero,
// whatever FZ says. What MXCSR.DAZ is on x86.
inline constexpr std::uint64_t fpcr_fiz = std::uint64_t{1} << 0;
// Bits 8 to 12 and 15: the trap enables of the invalid, divide-by-zero,
// overflow, underflow, inexact and input-denormal exceptions. (On processors
// without trapped exceptions these bits cannot be set.)
inline constexpr std::uint64_t fpcr_trap_enables = (std::uint64_t{0x1F} << 8) |
                                                   (std::uint64_t{1} << 15);
// Bit 1, AH, and bit 2, NEP (FEAT_AFP): the alternate handling that makes
// arm64 arithmetic resemble x86's. AH changes which NaN an invalid operation
// returns, when underflow is detected, what FZ does and what FMAX, FMIN and
// some other instructions return; NEP makes a scalar instruction keep the
// upper lanes of one of its operands in its destination, where compiled code
// expects zeros. Neither changes the result of +, - or * on doubles that are
// not NaN, but the library was neither compiled nor examined for a thread
// that has them set: unknown.
inline constexpr std::uint64_t fpcr_ah = std::uint64_t{1} << 1;
inline constexpr std::uint64_t fpcr_nep = std::uint64_t{1} << 2;
// Bits that are not about binary64 arithmetic on finite numbers, and are
// ignored: EBF (13, BFloat16), Len (16 to 18) and Stride (20, 21), which have
// no function in AArch64 state, FZ16 (19) and AHP (26), which are about half
// precision, and DN (25), which only selects which NaN is returned.
inline constexpr std::uint64_t fpcr_ignored =
    (std::uint64_t{1} << 13) | (std::uint64_t{7} << 16) | (std::uint64_t{1} << 19) |
    (std::uint64_t{3} << 20) | (std::uint64_t{1} << 25) | (std::uint64_t{1} << 26);

constexpr int fp_environment_of_fpcr(std::uint64_t fpcr) {
  int result = 0;
  if ((fpcr & fpcr_rounding_mode) != 0) result |= SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
  if ((fpcr & (fpcr_fz | fpcr_fiz)) != 0) result |= SHEWCHUK_FP_SUBNORMALS_ARE_ZERO;
  if ((fpcr & fpcr_trap_enables) != 0) result |= SHEWCHUK_FP_TRAPS_ENABLED;
  // AH, NEP, and every bit that is reserved today.
  const std::uint64_t known = fpcr_rounding_mode | fpcr_fz | fpcr_fiz | fpcr_trap_enables |
                              fpcr_ignored;
  if ((fpcr & ~known) != 0) result |= SHEWCHUK_FP_UNKNOWN;
  return result;
}

// The two tables agree on what the default environment is.
static_assert(fp_environment_of_mxcsr(mxcsr_default) == 0);
static_assert(fp_environment_of_fpcr(0) == 0);

}  // namespace
}  // namespace shewchuk::detail

#endif
