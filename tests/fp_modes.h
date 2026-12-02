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
// FPCR on arm64; _controlfp_s() with MSVC). Traps: one floating-point
// exception at a time made to trap, through the same registers.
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

}  // namespace shewchuk_test
