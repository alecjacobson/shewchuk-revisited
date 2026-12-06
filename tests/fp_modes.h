// Changing the floating-point environment of the calling thread, and seeing
// what the processor does in it. Shared by the two tests that run code
// outside the default environment:
//
//   test_fp_environment.cpp           what the predicates do there
//   test_fp_environment_function.cpp  what shewchuk_fp_environment() says there
//
// Modes: the seven of the enumeration below (the default, the three directed
// rounding modes, the two halves of flush-to-zero and both together), set
// with fesetround() and the control register of the target (MXCSR on x86,
// FPCR on arm64; _controlfp_s() with MSVC; on 32-bit Arm with a
// floating-point unit only flush-to-zero, FPSCR.FZ). Traps: one floating-point
// exception at a time made to trap, through the same registers. Exception
// flags: all raised or all cleared, by a store to the status register.
//
// A mode is never taken on trust. probe() does a few operations on volatile
// operands, and shows() says whether their results are what the mode means;
// a trap is read back from the register. What a test does with a mode that
// cannot be set, or that does not show, is the test's business; must_show()
// and traps_must_be_settable() say where "does not show" has to be a failure
// and not a skip.
//
// Nothing here depends on the library.
#pragma once

#include <cfenv>
#include <cstddef>
#include <cstdint>

#if defined(__APPLE__) && defined(__x86_64__)
#include <sys/sysctl.h>
#endif
#if defined(_MSC_VER)
#include <float.h>
#if !defined(__clang__)
// The compiler must not assume the default environment in a file that
// includes this one.
#pragma fenv_access(on)
#endif
#if defined(_M_X64) && !defined(_M_ARM64EC)
#include <xmmintrin.h>
#elif defined(_M_ARM64)
#include <intrin.h>
#endif
#elif (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
#include <xmmintrin.h>
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif

namespace shewchuk_test {

// ---------------------------------------------------------------------------
// Modes
// ---------------------------------------------------------------------------

enum Mode {
  MODE_DEFAULT,
  MODE_ROUND_UP,
  MODE_ROUND_DOWN,
  MODE_ROUND_TOWARD_ZERO,
  MODE_FLUSH_TO_ZERO,
  MODE_DENORMALS_ARE_ZERO,
  MODE_FLUSH_AND_DENORMALS_ARE_ZERO,
  NUM_MODES
};
inline const char* const MODE_NAME[NUM_MODES] = {
    "default",       "round_up",           "round_down", "round_toward_zero",
    "flush_to_zero", "denormals_are_zero", "flush_to_zero_and_denormals_are_zero"};
inline const char* const MODE_DESCRIPTION[NUM_MODES] = {
    "round to nearest, gradual underflow: the library's contract",
    "round toward +infinity",
    "round toward -infinity",
    "round toward zero",
    "results that underflow become zero",
    "subnormal operands are read as zero",
    "results that underflow become zero and subnormal operands are read as zero"};

inline bool is_directed_rounding(Mode mode) {
  return mode == MODE_ROUND_UP || mode == MODE_ROUND_DOWN || mode == MODE_ROUND_TOWARD_ZERO;
}

#if !defined(_MSC_VER) && defined(__aarch64__)
inline std::uint64_t read_fpcr() {
  std::uint64_t value;
  __asm__ volatile("mrs %0, fpcr" : "=r"(value));
  return value;
}
inline void write_fpcr(std::uint64_t value) { __asm__ volatile("msr fpcr, %0" : : "r"(value)); }
inline const std::uint64_t FPCR_FZ = std::uint64_t{1} << 24;
#endif
#if !defined(_MSC_VER) && (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
inline const unsigned MXCSR_DAZ = 0x0040, MXCSR_FTZ = 0x8000;
#endif
#if !defined(_MSC_VER) && defined(__arm__) && defined(__VFP_FP__) && !defined(__SOFTFP__)
// 32-bit Arm with a floating-point unit. FPSCR holds the control bits and
// the exception flags in one register. This file writes one bit of it, FZ:
// flush-to-zero, which the start-up code of a program linked with
// -ffast-math enables on Linux, so that a test of such a program has to be
// able to switch it off. The rounding mode goes through fesetround(), as on
// every target; the traps and the flags of this register are not written
// here (the library does not read it: fp_environment_target.h).
#define SHEWCHUK_TEST_HAVE_FPSCR 1
inline std::uint32_t read_fpscr() {
  std::uint32_t value;
  __asm__ volatile("vmrs %0, fpscr" : "=r"(value));
  return value;
}
inline void write_fpscr(std::uint32_t value) { __asm__ volatile("vmsr fpscr, %0" : : "r"(value)); }
inline const std::uint32_t FPSCR_FZ = std::uint32_t{1} << 24;
#endif

// How the mode is set on this target, or null if there is no way to set it
// here. enter() and leave() below must agree with it.
inline const char* mechanism(Mode mode) {
  switch (mode) {
    case MODE_DEFAULT:
      return "nothing is changed";
#if defined(_MSC_VER)
    case MODE_ROUND_UP:
    case MODE_ROUND_DOWN:
    case MODE_ROUND_TOWARD_ZERO:
      return "_controlfp_s(_MCW_RC)";
    case MODE_FLUSH_TO_ZERO:
      return "_controlfp_s(_DN_SAVE_OPERANDS_FLUSH_RESULTS, _MCW_DN)";
    case MODE_DENORMALS_ARE_ZERO:
      return "_controlfp_s(_DN_FLUSH_OPERANDS_SAVE_RESULTS, _MCW_DN)";
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO:
      return "_controlfp_s(_DN_FLUSH, _MCW_DN)";
#else
#if defined(FE_UPWARD) && defined(FE_DOWNWARD) && defined(FE_TOWARDZERO)
    case MODE_ROUND_UP:
    case MODE_ROUND_DOWN:
    case MODE_ROUND_TOWARD_ZERO:
      return "fesetround()";
#endif
#if (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
    case MODE_FLUSH_TO_ZERO:
      return "MXCSR.FTZ";
    case MODE_DENORMALS_ARE_ZERO:
      return "MXCSR.DAZ";
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO:
      return "MXCSR.FTZ and MXCSR.DAZ";
#elif defined(__aarch64__)
    // FPCR.FZ flushes results and operands alike; the two halves can be had
    // separately only with FEAT_AFP, which these modes do not use.
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO:
      return "FPCR.FZ";
#elif defined(SHEWCHUK_TEST_HAVE_FPSCR)
    // As on arm64: one bit for results and operands.
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO:
      return "FPSCR.FZ";
#endif
#endif
    default:
      return nullptr;
  }
}

// Is this a target on which the mechanism() of the mode is known to work?
// Then a mode that was requested and does not show is a failure: of enter(),
// of the probe, or of a platform that has stopped honouring the request.
// These are the targets on which every mode that has a mechanism has been
// seen to show (the hosted runners of the CI and the development machine):
// x86 with SSE2 arithmetic and arm64 with a GCC-style compiler, and MSVC for
// x86-64. Anywhere else a mode that does not show is reported as skipped:
// clang-cl and other architectures, which nothing has run these tests on,
// and MSVC for arm64, which is not in the CI (run once by hand on a hosted
// runner, the three rounding modes and both halves of flush-to-zero together
// showed there; each half alone did not, as on arm64 with GCC).
inline bool must_show(Mode mode) {
  if (mechanism(mode) == nullptr) return false;
#if defined(_MSC_VER)
#if defined(_M_X64) && !defined(__clang__)
  return true;
#else
  return false;
#endif
#elif ((defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)) || defined(__aarch64__)
  return true;
#else
  return false;
#endif
}

// Selects the mode. Only called for a mode that has a mechanism().
NOINLINE inline void enter(Mode mode) {
#if defined(_MSC_VER)
  unsigned int current;
  switch (mode) {
    case MODE_ROUND_UP: _controlfp_s(&current, _RC_UP, _MCW_RC); break;
    case MODE_ROUND_DOWN: _controlfp_s(&current, _RC_DOWN, _MCW_RC); break;
    case MODE_ROUND_TOWARD_ZERO: _controlfp_s(&current, _RC_CHOP, _MCW_RC); break;
    case MODE_FLUSH_TO_ZERO:
      _controlfp_s(&current, _DN_SAVE_OPERANDS_FLUSH_RESULTS, _MCW_DN);
      break;
    case MODE_DENORMALS_ARE_ZERO:
      _controlfp_s(&current, _DN_FLUSH_OPERANDS_SAVE_RESULTS, _MCW_DN);
      break;
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO: _controlfp_s(&current, _DN_FLUSH, _MCW_DN); break;
    default: break;
  }
#else
  switch (mode) {
#if defined(FE_UPWARD) && defined(FE_DOWNWARD) && defined(FE_TOWARDZERO)
    case MODE_ROUND_UP: std::fesetround(FE_UPWARD); break;
    case MODE_ROUND_DOWN: std::fesetround(FE_DOWNWARD); break;
    case MODE_ROUND_TOWARD_ZERO: std::fesetround(FE_TOWARDZERO); break;
#endif
#if (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
    case MODE_FLUSH_TO_ZERO: _mm_setcsr(_mm_getcsr() | MXCSR_FTZ); break;
    case MODE_DENORMALS_ARE_ZERO: _mm_setcsr(_mm_getcsr() | MXCSR_DAZ); break;
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO:
      _mm_setcsr(_mm_getcsr() | MXCSR_FTZ | MXCSR_DAZ);
      break;
#elif defined(__aarch64__)
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO: write_fpcr(read_fpcr() | FPCR_FZ); break;
#elif defined(SHEWCHUK_TEST_HAVE_FPSCR)
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO: write_fpscr(read_fpscr() | FPSCR_FZ); break;
#endif
    default: break;
  }
#endif
}

// Back to the default rounding mode and gradual underflow. (Traps are not
// touched: disable_traps() below.)
NOINLINE inline void leave() {
#if defined(_MSC_VER)
  unsigned int current;
  _controlfp_s(&current, _RC_NEAR, _MCW_RC);
  _controlfp_s(&current, _DN_SAVE, _MCW_DN);
#else
  std::fesetround(FE_TONEAREST);
#if (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
  _mm_setcsr(_mm_getcsr() & ~(MXCSR_FTZ | MXCSR_DAZ));
#elif defined(__aarch64__)
  write_fpcr(read_fpcr() & ~FPCR_FZ);
#elif defined(SHEWCHUK_TEST_HAVE_FPSCR)
  write_fpscr(read_fpscr() & ~FPSCR_FZ);
#endif
#endif
}

// What the processor does with a few operations. The operations are done in
// the mode, on volatile operands so that nothing is computed at compile time
// (probe(), probe_in_mode()); what they returned is looked at afterwards, in
// the default environment (classify()). Looking at a result inside the mode
// would not do: a comparison reads a subnormal number as zero where operands
// are flushed, and compilers turn a test of the bits of a double into such a
// comparison. classify() works on what the probe returned, so it cannot run
// before the caller has left the mode.
struct Probe {
  double up;              // 1 + 2^-60
  double down;            // -1 - 2^-60
  double nearest;         // 1 + 0.75 * 2^-52
  double inexact_tiny;    // (2^-1022 + 2^-1074) / 2
  double exact_tiny;      // 1.5 * 2^-1022 - 2^-1022
  double from_subnormal;  // 2^-1074 * 2^100
};
// The operations, in the environment the thread is in. Changes nothing but
// exception flags.
NOINLINE inline Probe probe() {
  volatile double one = 1.0, minus_one = -1.0, small = 0x1p-60, three_quarters = 0x1.8p-53;
  volatile double just_above_min = 0x1.0000000000001p-1022, half = 0.5;
  volatile double big_min = 0x1.8p-1022, min = 0x1p-1022;
  volatile double smallest = 0x1p-1074, large = 0x1p+100;
  volatile double a = one + small, b = minus_one - small, c = one + three_quarters;
  volatile double d = just_above_min * half, e = big_min - min, f = smallest * large;
  Probe result;
  result.up = a;
  result.down = b;
  result.nearest = c;
  result.inexact_tiny = d;
  result.exact_tiny = e;
  result.from_subnormal = f;
  return result;
}
// The operations in the mode; the thread is in the default environment
// afterwards.
NOINLINE inline Probe probe_in_mode(Mode mode) {
  enter(mode);
  const Probe result = probe();
  leave();
  return result;
}
struct Behaviour {
  bool rounds_up;                    // 1 + 2^-60 > 1
  bool rounds_down;                  // -1 - 2^-60 < -1
  bool rounds_to_nearest_or_up;      // 1 + 0.75 * 2^-52 > 1
  bool inexact_tiny_result_is_zero;  // (2^-1022 + 2^-1074) / 2 == 0
  bool exact_tiny_result_is_zero;    // 1.5 * 2^-1022 - 2^-1022 == 0
  bool subnormal_operand_is_zero;    // 2^-1074 * 2^100 == 0
};
inline Behaviour classify(const Probe& p) {
  Behaviour behaviour;
  behaviour.rounds_up = p.up != 1.0;
  behaviour.rounds_down = p.down != -1.0;
  behaviour.rounds_to_nearest_or_up = p.nearest != 1.0;
  behaviour.inexact_tiny_result_is_zero = p.inexact_tiny == 0.0;
  behaviour.exact_tiny_result_is_zero = p.exact_tiny == 0.0;
  behaviour.subnormal_operand_is_zero = p.from_subnormal == 0.0;
  return behaviour;
}

// Does the processor behave as the mode says?
inline bool shows(Mode mode, const Behaviour& b) {
  const bool nearest = !b.rounds_up && !b.rounds_down && b.rounds_to_nearest_or_up;
  const bool gradual = !b.inexact_tiny_result_is_zero && !b.subnormal_operand_is_zero;
  switch (mode) {
    case MODE_DEFAULT: return nearest && gradual && !b.exact_tiny_result_is_zero;
    case MODE_ROUND_UP: return b.rounds_up && !b.rounds_down && gradual;
    case MODE_ROUND_DOWN: return b.rounds_down && !b.rounds_up && gradual;
    case MODE_ROUND_TOWARD_ZERO:
      return !b.rounds_up && !b.rounds_down && !b.rounds_to_nearest_or_up && gradual;
    case MODE_FLUSH_TO_ZERO:
      return nearest && b.inexact_tiny_result_is_zero && !b.subnormal_operand_is_zero;
    case MODE_DENORMALS_ARE_ZERO:
      return nearest && !b.inexact_tiny_result_is_zero && b.subnormal_operand_is_zero;
    case MODE_FLUSH_AND_DENORMALS_ARE_ZERO:
      return nearest && b.inexact_tiny_result_is_zero && b.subnormal_operand_is_zero;
    default: return false;
  }
}

// ---------------------------------------------------------------------------
// Traps
// ---------------------------------------------------------------------------
// One floating-point exception made to trap (unmasked). No operation is done
// to see a trap taken: whether the request took is read back from the
// register, which on arm64 is how a processor without trapped exceptions
// shows (its enable bits stay zero).
//
// With a trap enabled, the thread must not do any floating-point arithmetic
// that the test does not mean to trap: enable, do what is under test,
// disable_traps().

enum Trap {
  TRAP_INVALID,
  TRAP_DIVIDE_BY_ZERO,
  TRAP_OVERFLOW,
  TRAP_UNDERFLOW,
  TRAP_INEXACT,
  TRAP_DENORMAL_OPERAND,
  NUM_TRAPS
};
inline const char* const TRAP_NAME[NUM_TRAPS] = {"invalid",   "divide-by-zero", "overflow",
                                                 "underflow", "inexact",        "denormal operand"};

#if (defined(_MSC_VER) && defined(_M_X64) && !defined(_M_ARM64EC)) || \
    (!defined(_MSC_VER) && (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__))
// The exception masks of MXCSR, bits 7 to 12; a trap is enabled by clearing
// its mask.
#define SHEWCHUK_TEST_TRAPS_BY_MXCSR 1
inline const unsigned MXCSR_MASK_OF[NUM_TRAPS] = {0x0080, 0x0200, 0x0400, 0x0800, 0x1000, 0x0100};
inline const unsigned MXCSR_ALL_MASKS = 0x1F80;
#elif !defined(_MSC_VER) && defined(__aarch64__)
// The trap enables of FPCR.
#define SHEWCHUK_TEST_TRAPS_BY_FPCR 1
inline const std::uint64_t FPCR_ENABLE_OF[NUM_TRAPS] = {
    std::uint64_t{1} << 8,  std::uint64_t{1} << 9,  std::uint64_t{1} << 10,
    std::uint64_t{1} << 11, std::uint64_t{1} << 12, std::uint64_t{1} << 15};
inline const std::uint64_t FPCR_ALL_ENABLES = (std::uint64_t{0x1F} << 8) | (std::uint64_t{1} << 15);
#elif defined(_MSC_VER)
// _controlfp_s() leaves the mask of the denormal-operand exception alone.
#define SHEWCHUK_TEST_TRAPS_BY_CONTROLFP 1
inline const unsigned int CONTROLFP_MASK_OF[NUM_TRAPS] = {_EM_INVALID,   _EM_ZERODIVIDE, _EM_OVERFLOW,
                                                          _EM_UNDERFLOW, _EM_INEXACT,    0};
inline const unsigned int CONTROLFP_ALL_MASKS = _EM_INVALID | _EM_ZERODIVIDE | _EM_OVERFLOW |
                                                _EM_UNDERFLOW | _EM_INEXACT;
#endif

// How the trap is enabled on this target, or null if there is no way here.
inline const char* trap_mechanism(Trap trap) {
#if defined(SHEWCHUK_TEST_TRAPS_BY_MXCSR)
  (void)trap;
  return "the exception mask in MXCSR";
#elif defined(SHEWCHUK_TEST_TRAPS_BY_FPCR)
  (void)trap;
  return "the trap enable in FPCR";
#elif defined(SHEWCHUK_TEST_TRAPS_BY_CONTROLFP)
  return CONTROLFP_MASK_OF[trap] != 0 ? "_controlfp_s(_MCW_EM)" : nullptr;
#else
  (void)trap;
  return nullptr;
#endif
}

// Is this a target on which every trap that has a mechanism can be enabled?
// x86 with SSE2 arithmetic: the masks of MXCSR can always be cleared. Not
// arm64: trapped exceptions are optional there, and the processors of the
// hosted Linux runners do not have them.
inline bool traps_must_be_settable() {
#if defined(SHEWCHUK_TEST_TRAPS_BY_MXCSR)
#if defined(__APPLE__)
  // Except for an x86-64 program that Rosetta 2 translates on an arm64 Mac:
  // there the masks of MXCSR stay set whatever is written to them (seen with
  // macOS 26 on an Apple M4).
  int translated = 0;
  std::size_t size = sizeof translated;
  if (sysctlbyname("sysctl.proc_translated", &translated, &size, nullptr, 0) == 0 &&
      translated == 1) {
    return false;
  }
#endif
  return true;
#else
  return false;
#endif
}

// Requests the trap. Only called for a trap that has a trap_mechanism().
NOINLINE inline void enable_trap(Trap trap) {
#if defined(SHEWCHUK_TEST_TRAPS_BY_MXCSR)
  // The flags are cleared with the mask, so that the register holds no
  // raised flag of an unmasked exception.
  _mm_setcsr(_mm_getcsr() & ~(MXCSR_MASK_OF[trap] | 0x003Fu));
#elif defined(SHEWCHUK_TEST_TRAPS_BY_FPCR)
  write_fpcr(read_fpcr() | FPCR_ENABLE_OF[trap]);
#elif defined(SHEWCHUK_TEST_TRAPS_BY_CONTROLFP)
  unsigned int current;
  _clearfp();
  _controlfp_s(&current, 0, CONTROLFP_MASK_OF[trap]);
#else
  (void)trap;
#endif
}

// Is the trap enabled now, as far as the register says?
NOINLINE inline bool trap_is_enabled(Trap trap) {
#if defined(SHEWCHUK_TEST_TRAPS_BY_MXCSR)
  return (_mm_getcsr() & MXCSR_MASK_OF[trap]) == 0;
#elif defined(SHEWCHUK_TEST_TRAPS_BY_FPCR)
  return (read_fpcr() & FPCR_ENABLE_OF[trap]) != 0;
#elif defined(SHEWCHUK_TEST_TRAPS_BY_CONTROLFP)
  unsigned int current = 0;
  _controlfp_s(&current, 0, 0);
  return CONTROLFP_MASK_OF[trap] != 0 && (current & CONTROLFP_MASK_OF[trap]) == 0;
#else
  (void)trap;
  return false;
#endif
}

// No exception traps: the state a thread starts in.
NOINLINE inline void disable_traps() {
#if defined(SHEWCHUK_TEST_TRAPS_BY_MXCSR)
  _mm_setcsr(_mm_getcsr() | MXCSR_ALL_MASKS);
#elif defined(SHEWCHUK_TEST_TRAPS_BY_FPCR)
  write_fpcr(read_fpcr() & ~FPCR_ALL_ENABLES);
#elif defined(SHEWCHUK_TEST_TRAPS_BY_CONTROLFP)
  unsigned int current;
  _controlfp_s(&current, CONTROLFP_ALL_MASKS, CONTROLFP_ALL_MASKS);
#endif
}

// ---------------------------------------------------------------------------
// Exception flags
// ---------------------------------------------------------------------------
// The raised floating-point exception flags of the thread: status, not
// control. All of them are raised, or all cleared, without a floating-point
// operation, so that a test can see whether code it calls leaves them alone.
// It takes both: a flag that the code clears shows only if it was raised
// before the call, and a flag that the code raises only if it was not.
//
// Where this file knows the status register, the flags are written by one
// store to it: bits 0 to 5 of MXCSR on x86, six bits of FPSR on arm64. Such
// a store does not trap, also not while the exception of a flag is unmasked.
// On x86 an SSE exception is delivered by the instruction that detects its
// condition, and a flag that is set in MXCSR is not a pending exception (a
// flag in the x87 status word is; that word is not written here). On arm64
// the flags of FPSR are cumulative bits and nothing else. On any other
// target the C library is asked, and feraiseexcept() may raise a flag by
// performing an operation: there the flags are not raised while a trap is
// enabled, and raise_exception_flags() says when they are not all raised.
//
// SHEWCHUK_TEST_FLAGS_BY_C_LIBRARY, defined by the build, selects the code
// of "any other target" on every target (to see it compile and run).

#if defined(SHEWCHUK_TEST_TRAPS_BY_MXCSR)
// MXCSR, which holds the flags next to the control bits. It is read and
// written the way the library reads it: by a volatile assembler statement
// where the compiler has one. (With clang, a read by the intrinsic was
// answered from an earlier read in sanitizer builds: src/fp_environment.cpp.
// The mode-setting code above uses the intrinsics and is checked by the
// probe; here the contents of the register are themselves what a test
// compares.)
#define SHEWCHUK_TEST_HAVE_MXCSR 1
inline std::uint32_t read_mxcsr() {
#if defined(_MSC_VER) && !defined(__clang__)
  return _mm_getcsr();
#else
  std::uint32_t value;
  __asm__ volatile("stmxcsr %0" : "=m"(value));
  return value;
#endif
}
inline void write_mxcsr(std::uint32_t value) {
#if defined(_MSC_VER) && !defined(__clang__)
  _mm_setcsr(value);
#else
  __asm__ volatile("ldmxcsr %0" : : "m"(value));
#endif
}
#elif defined(SHEWCHUK_TEST_TRAPS_BY_FPCR) || (defined(_MSC_VER) && defined(_M_ARM64))
// FPSR, the status register of arm64. (With MSVC for arm64, which is not in
// the CI, this is the one register this file touches directly: the modes and
// the traps go through _controlfp_s() there.)
#define SHEWCHUK_TEST_HAVE_FPSR 1
inline std::uint64_t read_fpsr() {
#if defined(_MSC_VER)
  // ARM64_SYSREG(3, 3, 4, 4, 1), which <winnt.h> calls ARM64_FPSR.
  return static_cast<std::uint64_t>(_ReadStatusReg(0x5A21));
#else
  std::uint64_t value;
  __asm__ volatile("mrs %0, fpsr" : "=r"(value));
  return value;
#endif
}
inline void write_fpsr(std::uint64_t value) {
#if defined(_MSC_VER)
  _WriteStatusReg(0x5A21, static_cast<__int64>(value));
#else
  __asm__ volatile("msr fpsr, %0" : : "r"(value));
#endif
}
#endif

#if defined(SHEWCHUK_TEST_FLAGS_BY_C_LIBRARY)
inline const std::uint64_t ALL_EXCEPTION_FLAGS = FE_ALL_EXCEPT;
#elif defined(SHEWCHUK_TEST_HAVE_MXCSR)
#define SHEWCHUK_TEST_FLAGS_BY_MXCSR 1
// IE, DE, ZE, OE, UE, PE.
inline const std::uint64_t ALL_EXCEPTION_FLAGS = 0x003F;
#elif defined(SHEWCHUK_TEST_HAVE_FPSR)
#define SHEWCHUK_TEST_FLAGS_BY_FPSR 1
// IOC, DZC, OFC, UFC, IXC (bits 0 to 4) and IDC (bit 7).
inline const std::uint64_t ALL_EXCEPTION_FLAGS = 0x009F;
#else
#define SHEWCHUK_TEST_FLAGS_BY_C_LIBRARY 1
inline const std::uint64_t ALL_EXCEPTION_FLAGS = FE_ALL_EXCEPT;
#endif

// How the flags are written on this target.
inline const char* exception_flags_mechanism() {
#if defined(SHEWCHUK_TEST_FLAGS_BY_MXCSR)
  return "a store to MXCSR";
#elif defined(SHEWCHUK_TEST_FLAGS_BY_FPSR)
  return "a store to FPSR";
#else
  return "feraiseexcept() and feclearexcept()";
#endif
}

// The flags that are raised now: bits of ALL_EXCEPTION_FLAGS.
NOINLINE inline std::uint64_t exception_flags() {
#if defined(SHEWCHUK_TEST_FLAGS_BY_MXCSR)
  return read_mxcsr() & ALL_EXCEPTION_FLAGS;
#elif defined(SHEWCHUK_TEST_FLAGS_BY_FPSR)
  return read_fpsr() & ALL_EXCEPTION_FLAGS;
#else
  return static_cast<std::uint64_t>(std::fetestexcept(FE_ALL_EXCEPT));
#endif
}

// No flag is raised afterwards.
NOINLINE inline void clear_exception_flags() {
#if defined(SHEWCHUK_TEST_FLAGS_BY_MXCSR)
  write_mxcsr(read_mxcsr() & ~static_cast<std::uint32_t>(ALL_EXCEPTION_FLAGS));
#elif defined(SHEWCHUK_TEST_FLAGS_BY_FPSR)
  write_fpsr(read_fpsr() & ~ALL_EXCEPTION_FLAGS);
#else
  std::feclearexcept(FE_ALL_EXCEPT);
#endif
}

// Every flag is raised afterwards. Returns false where that is not so, which
// can only be through the C library: while a trap is enabled nothing is
// attempted, because feraiseexcept() could trap, and in an environment in
// which feraiseexcept() does not raise every flag the flags are left as it
// left them. (Seen with the code of "any other target" on an Apple M4: with
// FPCR.FIZ, FPCR.AH and FPCR.NEP set together, feraiseexcept(FE_ALL_EXCEPT)
// returns 0 and the flag of the denormal-operand exception stays down.)
NOINLINE inline bool raise_exception_flags() {
#if defined(SHEWCHUK_TEST_FLAGS_BY_MXCSR)
  write_mxcsr(read_mxcsr() | static_cast<std::uint32_t>(ALL_EXCEPTION_FLAGS));
  return true;
#elif defined(SHEWCHUK_TEST_FLAGS_BY_FPSR)
  write_fpsr(read_fpsr() | ALL_EXCEPTION_FLAGS);
  return true;
#else
  for (int t = 0; t < NUM_TRAPS; t++) {
    const Trap trap = static_cast<Trap>(t);
    if (trap_mechanism(trap) != nullptr && trap_is_enabled(trap)) return false;
  }
  std::feraiseexcept(FE_ALL_EXCEPT);
  return std::fetestexcept(FE_ALL_EXCEPT) == FE_ALL_EXCEPT;
#endif
}

}  // namespace shewchuk_test
