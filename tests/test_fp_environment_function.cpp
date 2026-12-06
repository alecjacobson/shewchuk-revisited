// shewchuk_fp_environment(): what the function says in every floating-point
// environment this test can put a thread in.
//
//   test_fp_environment_function WHAT [--subject SUBJECT] [--require-lto]
//                                     [--expect-failure | --expect-written-flags]
//
// The function (include/shewchuk/predicates.h, src/fp_environment.cpp)
// returns 0 only if the calling thread rounds to nearest, keeps subnormal
// numbers and has no floating-point trap enabled, and in every other case
// the bitwise OR of SHEWCHUK_FP_ROUNDING_NOT_NEAREST,
// SHEWCHUK_FP_SUBNORMALS_ARE_ZERO, SHEWCHUK_FP_TRAPS_ENABLED and
// SHEWCHUK_FP_UNKNOWN. Where the library reads the control register (x86
// with SSE2 arithmetic, arm64) it does return 0 in a thread that has changed
// nothing, and this test requires that: on a target of the library's
// fallback code, which never returns 0, the subject "library" fails by
// construction, as library.api and library.api_c do. Except on the targets
// that the CI builds with the fallback (fp_environment_target.h lists them:
// s390x, 32-bit Arm, WebAssembly): there the shipped library IS the code of
// the subject "portable", and what is required of that subject is required
// of it, in every environment this test can set: SHEWCHUK_FP_UNKNOWN, the
// rounding bit where the C library reports another rounding mode, and never
// 0. That the function then does not report a flush-to-zero or a trap is
// what the test pins there, not a failure. WHAT is one of:
//
//   default              nothing is changed: 0, on every call; the C++ name
//                        is the same function; and what the function makes
//                        of every single bit of MXCSR and of FPCR (decoded
//                        by integer code that is the same on every target)
//   round_up, round_down, round_toward_zero, flush_to_zero,
//   denormals_are_zero, flush_to_zero_and_denormals_are_zero
//                        the modes of test_fp_environment.cpp, set by the
//                        same code (fp_modes.h)
//   traps                each floating-point exception made to trap, one at
//                        a time, and all of them
//   alternate_handling   arm64 with FEAT_AFP: FPCR.FIZ, FPCR.AH, FPCR.NEP
//   combined             a rounding mode, flush-to-zero and a trap at once
//   register_rounding    rounding toward zero, selected by one write to the
//                        control register in the function that calls
//                        shewchuk_fp_environment(), with no call in between
//   threads              two threads in different environments at the same
//                        time: each gets its own answer
//   start_up             what the function said before this test changed
//                        anything, against what the processor did then. For
//                        the build that is linked with fast-math flags, whose
//                        start-up code enables flush-to-zero on some platforms
//   all                  all of the above but start_up
//
// For every environment the function is called three times by
// fp_environment_caller.cpp: before the change, inside, and after it is
// undone. Required:
//
//   * inside: EXACTLY the bits the environment implies, and no other;
//   * before and after: 0;
//   * the function writes nothing: what this test can read of the thread's
//     control and status (the control register, the rounding mode, the
//     status register and the raised exception flags) is the same before
//     and after each of the three calls. For that the three calls are made
//     twice: with every exception flag raised before each call, and with
//     none raised (fp_modes.h writes them, by a store to the status register
//     that does not trap). It takes both. A function that clears flags
//     changes nothing where none is raised, and one that raises a flag
//     changes nothing where that flag is raised already, which after the
//     first of three calls it is;
//   * after the change is undone the processor behaves as in the default
//     environment again (the probe of fp_modes.h, without entering a mode).
//
// An environment is never taken on trust. A mode must show in the probe, a
// trap and the arm64 bits must read back from the register. If this test has
// no way to set an environment here, or the processor does not take it (the
// two halves of flush-to-zero on arm64, traps on arm64 processors without
// trapped exceptions, FEAT_AFP), the run prints "SKIPPED:" and exits with
// status 77, which CTest reports as skipped, never as passed. Where the way
// is known to work (must_show(), traps_must_be_settable() in fp_modes.h), an
// environment that does not show is a failure.
//
// SUBJECT says which function the caller calls, and how the two were built:
//
//   library         the shipped library (the default)
//   portable        src/fp_environment.cpp compiled with
//                   SHEWCHUK_FP_ENVIRONMENT_PORTABLE: the code for targets
//                   whose control register the library cannot read. It must
//                   never return 0: SHEWCHUK_FP_UNKNOWN always, and the
//                   rounding bit where the rounding mode is not the default
//   always_default  NEGATIVE CONTROL: a function that returns 0 whatever the
//                   environment is. With --expect-failure the run passes only
//                   if the checks above fail
//   clears_flags    NEGATIVE CONTROL: the library's function, followed by a
//                   store that clears the raised exception flags. The bits it
//                   returns are right, and it does not only read: what a
//                   function that asked with feholdexcept() would do
//   raises_flags    NEGATIVE CONTROL: the library's function, followed by a
//                   store that raises the exception flags: what a function
//                   that asked by doing arithmetic would do
//                   With --expect-written-flags the run of either passes
//                   only if the check that the function writes nothing
//                   fails, with the flags in the state that shows the write
//                   (raised for clears_flags, not raised for raises_flags)
//                   and not in the other state, and no other check fails
//
// The second executable built from this file, test_fp_environment_function_
// fast_math, has the subjects library and portable in another build: the
// caller compiled with -O3 -ffast-math (MSVC: /fp:fast) and link-time
// optimization, against a copy of src/fp_environment.cpp built the way a
// consumer with those flags gets it, in a program linked with the fast-math
// flags. --require-lto makes a build without link-time optimization report
// itself as skipped.
//
// Exit status: 0 pass, 1 fail, 2 usage error, 77 skipped.

// First: with MSVC it tells the compiler not to assume the default
// environment in this file.
#include "fp_modes.h"

#include <cfenv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <thread>

#include "shewchuk/predicates.h"

#include "fp_environment_bits.h"

#include "check.h"
#include "fp_environment_target.h"

using namespace shewchuk_test;

// The constants are four different bits, and 0 is none of them.
static_assert(SHEWCHUK_FP_ROUNDING_NOT_NEAREST == 1 && SHEWCHUK_FP_SUBNORMALS_ARE_ZERO == 2 &&
              SHEWCHUK_FP_TRAPS_ENABLED == 4 && SHEWCHUK_FP_UNKNOWN == 8);
static_assert(shewchuk::fp_rounding_not_nearest == SHEWCHUK_FP_ROUNDING_NOT_NEAREST &&
              shewchuk::fp_subnormals_are_zero == SHEWCHUK_FP_SUBNORMALS_ARE_ZERO &&
              shewchuk::fp_traps_enabled == SHEWCHUK_FP_TRAPS_ENABLED &&
              shewchuk::fp_unknown == SHEWCHUK_FP_UNKNOWN);

extern "C" {
typedef void (*Caller)(void (*change)(void*), void (*undo)(void*), void* context, int reports[3]);
typedef int (*RegisterChangeCaller)(void (*observe)(void*), void* context, int reports[3]);
// fp_environment_caller.cpp, as tests/CMakeLists.txt compiles it.
void shewchuk_test_fp_environment_caller(void (*)(void*), void (*)(void*), void*, int[3]);
int shewchuk_test_fp_environment_caller_register_change(void (*)(void*), void*, int[3]);
void shewchuk_test_fp_environment_caller_portable(void (*)(void*), void (*)(void*), void*, int[3]);
int shewchuk_test_fp_environment_caller_portable_register_change(void (*)(void*), void*, int[3]);
#if !SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_BUILD
void shewchuk_test_fp_environment_caller_always_default(void (*)(void*), void (*)(void*), void*,
                                                        int[3]);
int shewchuk_test_fp_environment_caller_always_default_register_change(void (*)(void*), void*,
                                                                       int[3]);
void shewchuk_test_fp_environment_caller_clears_flags(void (*)(void*), void (*)(void*), void*,
                                                      int[3]);
int shewchuk_test_fp_environment_caller_clears_flags_register_change(void (*)(void*), void*,
                                                                     int[3]);
void shewchuk_test_fp_environment_caller_raises_flags(void (*)(void*), void (*)(void*), void*,
                                                      int[3]);
int shewchuk_test_fp_environment_caller_raises_flags_register_change(void (*)(void*), void*,
                                                                     int[3]);
// What the callers of the last two subjects call after the library's
// function (fp_environment_caller.cpp, SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN).
void shewchuk_test_clear_exception_flags(void) { clear_exception_flags(); }
void shewchuk_test_raise_exception_flags(void) { (void)raise_exception_flags(); }
#endif
}

namespace {

const int EXIT_SKIPPED = 77;

const int ROUNDING = SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
const int SUBNORMALS = SHEWCHUK_FP_SUBNORMALS_ARE_ZERO;
const int TRAPS = SHEWCHUK_FP_TRAPS_ENABLED;
const int UNKNOWN = SHEWCHUK_FP_UNKNOWN;

// "3 = ROUNDING_NOT_NEAREST | SUBNORMALS_ARE_ZERO"
const char* describe(int bits) {
  // A few buffers, so that several values can be printed by one printf.
  static char buffers[8][128];
  static int next = 0;
  char* text = buffers[next++ % 8];
  if (bits == 0) {
    std::snprintf(text, sizeof buffers[0], "0");
    return text;
  }
  const char* const names[4] = {"ROUNDING_NOT_NEAREST", "SUBNORMALS_ARE_ZERO", "TRAPS_ENABLED",
                                "UNKNOWN"};
  int length = std::snprintf(text, sizeof buffers[0], "%d =", bits);
  bool first = true;
  for (int i = 0; i < 4; i++) {
    if (!(bits & (1 << i))) continue;
    length += std::snprintf(text + length, sizeof buffers[0] - length, "%s %s", first ? "" : " |",
                            names[i]);
    first = false;
  }
  if (bits & ~15) std::snprintf(text + length, sizeof buffers[0] - length, " and bits with no name");
  return text;
}

// ---------------------------------------------------------------------------
// Subjects
// ---------------------------------------------------------------------------

// The state of the exception flags in which the function is called. A
// function that clears flags shows in the first, one that raises a flag in
// the second.
enum Flags { FLAGS_RAISED, FLAGS_CLEAR, NUM_FLAGS };
const char* const FLAGS_NAME[NUM_FLAGS] = {"every exception flag raised",
                                           "no exception flag raised"};

// The shipped library's function is the fallback code on this target
// (fp_environment_target.h): what it must return is what the subject
// "portable" must return.
const bool LIBRARY_IS_FALLBACK = SHEWCHUK_TEST_FP_ENVIRONMENT_IS_FALLBACK != 0;

struct Subject {
  const char* name;
  const char* description;
  Caller caller;                         // the change is a callback
  RegisterChangeCaller register_change;  // the change is made in the caller
  bool portable;  // the code for targets whose control register cannot be read
  // The two NEGATIVE CONTROLS that write the flags: the state of the flags in
  // which that shows. NUM_FLAGS for every other subject.
  Flags write_shows_with;
};
#if SHEWCHUK_FP_ENVIRONMENT_HAVE_LTO
#define LINK_TIME_OPTIMIZATION_TEXT " and with link-time optimization"
#else
#define LINK_TIME_OPTIMIZATION_TEXT " (this build has no link-time optimization)"
#endif
const Subject SUBJECTS[] = {
#if SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_BUILD
#define HOW_BUILT                                                                \
  ", compiled with " SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_FLAGS LINK_TIME_OPTIMIZATION_TEXT \
  ", in a program linked with those flags"
    {"library", "src/fp_environment.cpp and its caller" HOW_BUILT,
     shewchuk_test_fp_environment_caller, shewchuk_test_fp_environment_caller_register_change,
     LIBRARY_IS_FALLBACK, NUM_FLAGS},
    {"portable",
     "src/fp_environment.cpp with SHEWCHUK_FP_ENVIRONMENT_PORTABLE and its caller" HOW_BUILT,
     shewchuk_test_fp_environment_caller_portable,
     shewchuk_test_fp_environment_caller_portable_register_change, true, NUM_FLAGS},
#else
    {"library", "the shipped library", shewchuk_test_fp_environment_caller,
     shewchuk_test_fp_environment_caller_register_change, LIBRARY_IS_FALLBACK, NUM_FLAGS},
    {"portable", "src/fp_environment.cpp compiled with SHEWCHUK_FP_ENVIRONMENT_PORTABLE",
     shewchuk_test_fp_environment_caller_portable,
     shewchuk_test_fp_environment_caller_portable_register_change, true, NUM_FLAGS},
    {"always_default", "NEGATIVE CONTROL: a function that returns 0 in every environment",
     shewchuk_test_fp_environment_caller_always_default,
     shewchuk_test_fp_environment_caller_always_default_register_change, false, NUM_FLAGS},
    {"clears_flags",
     "NEGATIVE CONTROL: the shipped library's function, followed by a store that clears the "
     "raised exception flags",
     shewchuk_test_fp_environment_caller_clears_flags,
     shewchuk_test_fp_environment_caller_clears_flags_register_change, LIBRARY_IS_FALLBACK,
     FLAGS_RAISED},
    {"raises_flags",
     "NEGATIVE CONTROL: the shipped library's function, followed by a store that raises the "
     "exception flags",
     shewchuk_test_fp_environment_caller_raises_flags,
     shewchuk_test_fp_environment_caller_raises_flags_register_change, LIBRARY_IS_FALLBACK,
     FLAGS_CLEAR},
#endif
};

// What the subject must return in an environment that implies `bits`.
int expected(const Subject& subject, int bits) {
  // Without a register to read, the function sees the rounding mode and
  // nothing else, and says so.
  return subject.portable ? (UNKNOWN | (bits & ROUNDING)) : bits;
}

// ---------------------------------------------------------------------------
// Environments
// ---------------------------------------------------------------------------

#if !defined(_MSC_VER) && defined(__aarch64__)
// The alternate-handling bits of FEAT_AFP (Armv8.7).
const std::uint64_t FPCR_FIZ = std::uint64_t{1} << 0;
const std::uint64_t FPCR_AH = std::uint64_t{1} << 1;
const std::uint64_t FPCR_NEP = std::uint64_t{1} << 2;
#define SHEWCHUK_TEST_HAVE_FPCR 1
#endif

struct Setting {
  Mode rounding = MODE_DEFAULT;  // a directed rounding mode, or MODE_DEFAULT
  Mode flush = MODE_DEFAULT;     // one of the three flush modes, or MODE_DEFAULT
  unsigned traps = 0;            // bit t: the trap Trap(t) is enabled
  std::uint64_t fpcr = 0;        // arm64: bits of FPCR that are set (FIZ, AH, NEP)
};

// The bits the environment implies, for a function that can read all of it.
int implied(const Setting& setting) {
  int bits = 0;
  if (setting.rounding != MODE_DEFAULT) bits |= ROUNDING;
  if (setting.flush != MODE_DEFAULT) bits |= SUBNORMALS;
  if (setting.traps != 0) bits |= TRAPS;
#if SHEWCHUK_TEST_HAVE_FPCR
  if (setting.fpcr & FPCR_FIZ) bits |= SUBNORMALS;
  if (setting.fpcr & (FPCR_AH | FPCR_NEP)) bits |= UNKNOWN;
#endif
  return bits;
}

// Everything this test can read of the thread's control and status without
// a floating-point operation.
struct ControlState {
  long rounding;         // fegetround()
  long flags;            // fetestexcept(FE_ALL_EXCEPT)
  std::uint64_t word;    // MXCSR (control bits and flags), or FPCR, or the word of _controlfp_s()
  std::uint64_t status;  // FPSR; with MSVC: _statusfp(), and on arm64 FPSR above it
  bool operator==(const ControlState& other) const {
    return rounding == other.rounding && flags == other.flags && word == other.word &&
           status == other.status;
  }
};
NOINLINE ControlState control_state() {
  ControlState state = {0, 0, 0, 0};
  state.rounding = std::fegetround();
  state.flags = std::fetestexcept(FE_ALL_EXCEPT);
#if defined(_MSC_VER)
  unsigned int control = 0;
  _controlfp_s(&control, 0, 0);
  state.word = control;
  state.status = _statusfp();
#if defined(SHEWCHUK_TEST_HAVE_MXCSR)
  state.word |= static_cast<std::uint64_t>(read_mxcsr()) << 32;
#elif defined(SHEWCHUK_TEST_HAVE_FPSR)
  state.status |= read_fpsr() << 32;
#endif
#elif defined(SHEWCHUK_TEST_HAVE_MXCSR)
  state.word = read_mxcsr();
#elif defined(__aarch64__)
  state.word = read_fpcr();
  state.status = read_fpsr();
#endif
  return state;
}

// Puts the flags into the state, and requires that they read that way.
// Returns false where they cannot all be raised, which happens only on a
// target whose flags this test writes through the C library, with a trap
// enabled or in an environment in which feraiseexcept() does not raise them
// all (fp_modes.h). The flags are then left as they are.
bool set_flags(Flags flags) {
  if (flags == FLAGS_CLEAR) {
    clear_exception_flags();
    CHECK(exception_flags() == 0);
    return true;
  }
  if (!raise_exception_flags()) return false;
  CHECK(exception_flags() == ALL_EXCEPTION_FLAGS);
  return true;
}

// The calls of the function around which the thread's state was compared,
// and those of them after which it was not what it was before, by the state
// of the flags. calls_not_raised: the calls that were to be made with every
// flag raised and for which the flags could not be raised.
int calls_compared[NUM_FLAGS] = {0, 0};
int calls_that_wrote[NUM_FLAGS] = {0, 0};
int calls_not_raised = 0;

// The function wrote nothing: the thread's control and status, read before
// a call of the function and read after it, are the same.
void check_nothing_written(const ControlState& before, const ControlState& after, const char* call,
                           Flags flags, bool flags_were_set) {
  calls_compared[flags]++;
  if (!flags_were_set) calls_not_raised++;
  if (before == after) return;
  std::printf("    the call %s, made with %s%s, CHANGED the state of the thread:\n"
              "      before it: rounding mode %#lx, raised flags %#lx, control register %#llx, "
              "status register %#llx\n"
              "      after it:  rounding mode %#lx, raised flags %#lx, control register %#llx, "
              "status register %#llx\n",
              call, FLAGS_NAME[flags], flags_were_set ? "" : " (NOT SET HERE: left as they were)",
              before.rounding, before.flags, static_cast<unsigned long long>(before.word),
              static_cast<unsigned long long>(before.status), after.rounding, after.flags,
              static_cast<unsigned long long>(after.word),
              static_cast<unsigned long long>(after.status));
  calls_that_wrote[flags]++;
  CHECK(before == after);
}

// What the caller is given: the change, its undoing, the state of the flags
// for the three calls, and what was read around each call.
struct Context {
  Setting setting;
  Flags flags;
  bool flags_set_inside;       // false: they could not be raised in this environment
  ControlState after_first;    // read first in change(): behind the call before the change
  ControlState before_second;  // read last in change(): ahead of the call inside
  ControlState after_second;   // read first in undo(): behind the call inside
  ControlState before_third;   // read last in undo(): ahead of the call after
};
void change(void* pointer) {
  Context& context = *static_cast<Context*>(pointer);
  context.after_first = control_state();
  const Setting& setting = context.setting;
  if (setting.rounding != MODE_DEFAULT) enter(setting.rounding);
  if (setting.flush != MODE_DEFAULT) enter(setting.flush);
#if SHEWCHUK_TEST_HAVE_FPCR
  if (setting.fpcr != 0) write_fpcr(read_fpcr() | setting.fpcr);
#endif
  // Last, and nothing after them that computes with floating-point numbers:
  // the traps, and then the flags (enabling a trap clears the flags on x86).
  for (int t = 0; t < NUM_TRAPS; t++) {
    if (setting.traps & (1u << t)) enable_trap(static_cast<Trap>(t));
  }
  context.flags_set_inside = set_flags(context.flags);
  context.before_second = control_state();
}
void undo(void* pointer) {
  Context& context = *static_cast<Context*>(pointer);
  context.after_second = control_state();
  if (context.setting.traps != 0) disable_traps();
#if SHEWCHUK_TEST_HAVE_FPCR
  if (context.setting.fpcr != 0) write_fpcr(read_fpcr() & ~context.setting.fpcr);
#endif
  leave();
  // The default environment again, where the flags can be written on every
  // target.
  CHECK(set_flags(context.flags));
  context.before_third = control_state();
}
void change_nothing(void*) {}

// One call, in the environment the thread is in.
int report_once(const Subject& subject) {
  int reports[3] = {-1, -1, -1};
  subject.caller(change_nothing, change_nothing, nullptr, reports);
  CHECK(reports[0] == reports[1] && reports[1] == reports[2]);
  return reports[1];
}

// The number of environments other than the default one in which the subject
// was called.
int environments_checked = 0;

// The three calls around the setting, and everything that is required of
// them, once per state of the exception flags. Only called for a setting
// that is known to take on this target.
void check_setting(const Subject& subject, const Setting& setting, const char* name) {
  const int inside = expected(subject, implied(setting));
  const int outside = expected(subject, 0);
  int first_reports[3] = {-1, -1, -1};
  for (int f = 0; f < NUM_FLAGS; f++) {
    Context context;
    context.setting = setting;
    context.flags = static_cast<Flags>(f);
    context.flags_set_inside = false;
    int reports[3] = {-1, -1, -1};
    // The thread is in the default environment here, where the flags can be
    // written on every target.
    CHECK(set_flags(context.flags));
    const ControlState before_first = control_state();
    subject.caller(change, undo, &context, reports);
    const ControlState after_third = control_state();
    // The thread as the caller left it: no mode is entered for this probe.
    const Behaviour afterwards = classify(probe());
    // One line per setting. A second one only if the answers depend on the
    // state of the flags, which they must not.
    const bool same_as_first =
        reports[0] == first_reports[0] && reports[1] == first_reports[1] &&
        reports[2] == first_reports[2];
    if (f == 0 || !same_as_first) {
      std::printf("  %-50s returned %s; before: %s, after: %s%s\n", name, describe(reports[1]),
                  describe(reports[0]), describe(reports[2]),
                  reports[1] == inside && reports[0] == outside && reports[2] == outside
                      ? ""
                      : "   <-- WRONG");
      if (f != 0) {
        std::printf("    (that was with %s; the line before it with %s)\n", FLAGS_NAME[f],
                    FLAGS_NAME[0]);
      }
      if (reports[1] != inside) std::printf("    expected inside: %s\n", describe(inside));
    }
    if (f == 0) {
      for (int i = 0; i < 3; i++) first_reports[i] = reports[i];
    }
    // Exactly the bits the environment implies, and no other.
    CHECK(reports[1] == inside);
    CHECK(reports[0] == outside);
    CHECK(reports[2] == outside);
    // The function wrote nothing: no control bit, no exception flag.
    check_nothing_written(before_first, context.after_first, "before the change", context.flags,
                          true);
    check_nothing_written(context.before_second, context.after_second, "inside", context.flags,
                          context.flags_set_inside);
    check_nothing_written(context.before_third, after_third, "after the change was undone",
                          context.flags, true);
    // The environment was undone.
    CHECK(shows(MODE_DEFAULT, afterwards));
    CHECK(report_once(subject) == outside);
  }
  if (implied(setting) != 0) environments_checked++;
}

enum Status { PASSED, SKIPPED };

Status skipped(const char* what, const char* why) {
  std::printf("SKIPPED: %s: %s\n", what, why);
  return SKIPPED;
}

// ---------------------------------------------------------------------------
// default
// ---------------------------------------------------------------------------

// What the function must make of one bit of a control register, restated
// here from the processor manuals, independently of fp_environment_bits.h.
// MXCSR: the register with one bit flipped from its default value 0x1F80.
int of_mxcsr_bit(int bit) {
  if (bit <= 5) return 0;            // IE, DE, ZE, OE, UE, PE: exception flags
  if (bit == 6) return SUBNORMALS;   // DAZ
  if (bit <= 12) return TRAPS;       // IM, DM, ZM, OM, UM, PM: a mask cleared
  if (bit <= 14) return ROUNDING;    // RC
  if (bit == 15) return SUBNORMALS;  // FTZ
  return UNKNOWN;                    // reserved
}
// FPCR: the register with that one bit set.
int of_fpcr_bit(int bit) {
  switch (bit) {
    case 0: return SUBNORMALS;  // FIZ
    case 1: return UNKNOWN;     // AH
    case 2: return UNKNOWN;     // NEP
    case 8: case 9: case 10: case 11: case 12: return TRAPS;  // IOE, DZE, OFE, UFE, IXE
    case 13: return 0;          // EBF: BFloat16
    case 15: return TRAPS;      // IDE
    case 16: case 17: case 18: return 0;  // Len: no function in AArch64 state
    case 19: return 0;          // FZ16: half precision
    case 20: case 21: return 0;  // Stride: no function in AArch64 state
    case 22: case 23: return ROUNDING;  // RMode
    case 24: return SUBNORMALS;  // FZ
    case 25: return 0;           // DN: which NaN is returned
    case 26: return 0;           // AHP: half precision
    default: return UNKNOWN;     // reserved
  }
}

void check_register_tables() {
  using namespace shewchuk::detail;
  int wrong = 0;
  CHECK(fp_environment_of_mxcsr(0x1F80) == 0);
  for (int bit = 0; bit < 32; bit++) {
    const std::uint32_t mxcsr = std::uint32_t{0x1F80} ^ (std::uint32_t{1} << bit);
    if (fp_environment_of_mxcsr(mxcsr) != of_mxcsr_bit(bit)) {
      std::printf("  MXCSR %#x (bit %d flipped): %s, expected %s\n", static_cast<unsigned>(mxcsr),
                  bit, describe(fp_environment_of_mxcsr(mxcsr)), describe(of_mxcsr_bit(bit)));
      wrong++;
    }
  }
  CHECK(fp_environment_of_fpcr(0) == 0);
  for (int bit = 0; bit < 64; bit++) {
    const std::uint64_t fpcr = std::uint64_t{1} << bit;
    if (fp_environment_of_fpcr(fpcr) != of_fpcr_bit(bit)) {
      std::printf("  FPCR bit %d set: %s, expected %s\n", bit,
                  describe(fp_environment_of_fpcr(fpcr)), describe(of_fpcr_bit(bit)));
      wrong++;
    }
  }
  CHECK(wrong == 0);
  // Several at once: every class is reported, none hides another.
  // MXCSR: round toward zero, FTZ, DAZ, the invalid mask cleared, all flags.
  CHECK(fp_environment_of_mxcsr(0x6000 | 0x8000 | 0x0040 | 0x1F00 | 0x003F) ==
        (ROUNDING | SUBNORMALS | TRAPS));
  CHECK(fp_environment_of_mxcsr(0xFFFFFFFFu) == (ROUNDING | SUBNORMALS | UNKNOWN));
  CHECK(fp_environment_of_mxcsr(0) == TRAPS);
  // FPCR: round toward zero, FZ, the inexact trap, AH.
  CHECK(fp_environment_of_fpcr((std::uint64_t{3} << 22) | (std::uint64_t{1} << 24) |
                               (std::uint64_t{1} << 12) | 2) ==
        (ROUNDING | SUBNORMALS | TRAPS | UNKNOWN));
  CHECK(fp_environment_of_fpcr(~std::uint64_t{0}) == (ROUNDING | SUBNORMALS | TRAPS | UNKNOWN));
  // Bits that are not about the arithmetic of the predicates, all set.
  CHECK(fp_environment_of_fpcr((std::uint64_t{1} << 13) | (std::uint64_t{0xF} << 16) |
                               (std::uint64_t{3} << 20) | (std::uint64_t{3} << 25)) == 0);
  std::printf("  the decoding of MXCSR (32 bits) and of FPCR (64 bits): %s\n",
              wrong == 0 ? "as the manuals say" : "WRONG");
}

Status test_default(const Subject& subject) {
  const int outside = expected(subject, 0);
  Setting nothing;
  check_setting(subject, nothing, "nothing changed");
  // No state: the answer does not wear off.
  long other = 0;
  for (int i = 0; i < 100000; i++) other += report_once(subject) != outside;
  std::printf("  100000 more calls: %ld returned something else\n", other);
  CHECK(other == 0);
  // The C++ name is the C function.
  CHECK(shewchuk::fp_environment() == shewchuk_fp_environment());
  check_register_tables();
  return PASSED;
}

// ---------------------------------------------------------------------------
// The modes of fp_modes.h
// ---------------------------------------------------------------------------

// Can the mode be set here, and does the processor then behave that way?
// Prints why not; a mode that must show and does not is a failure.
bool mode_takes(Mode mode) {
  if (mechanism(mode) == nullptr) {
    std::printf("SKIPPED: %s: this test has no way to set the mode on this target\n",
                MODE_NAME[mode]);
    return false;
  }
  const Behaviour behaviour = classify(probe_in_mode(mode));
  if (shows(mode, behaviour)) return true;
  if (must_show(mode)) {
    // Not a skip: here the mechanism is known to work, so the mode-setting
    // code is broken or the platform ignores the request.
    std::printf("%s was requested with %s, which works on this kind of target, but the processor "
                "does not behave that way\n", MODE_NAME[mode], mechanism(mode));
    CHECK(shows(mode, behaviour));
    return false;
  }
  std::printf("SKIPPED: %s: the mode was requested with %s but the processor does not behave "
              "that way\n", MODE_NAME[mode], mechanism(mode));
  return false;
}

Status test_mode(const Subject& subject, Mode mode) {
  if (!mode_takes(mode)) return SKIPPED;
  Setting setting;
  if (is_directed_rounding(mode)) {
    setting.rounding = mode;
  } else {
    setting.flush = mode;
  }
  char name[128];
  std::snprintf(name, sizeof name, "%s (%s)", MODE_NAME[mode], mechanism(mode));
  check_setting(subject, setting, name);
  return PASSED;
}

// ---------------------------------------------------------------------------
// traps
// ---------------------------------------------------------------------------

// Can the trap be enabled here? Prints why not; a trap that must be
// settable and is not is a failure.
bool trap_takes(Trap trap) {
  if (trap_mechanism(trap) == nullptr) {
    std::printf("  %s: this test has no way to enable the trap on this target\n",
                TRAP_NAME[trap]);
    return false;
  }
  enable_trap(trap);
  const bool enabled = trap_is_enabled(trap);
  disable_traps();
  if (enabled) return true;
  if (traps_must_be_settable()) {
    std::printf("  %s: requested with %s, which works on this kind of target, but the register "
                "does not show it\n", TRAP_NAME[trap], trap_mechanism(trap));
    CHECK(enabled);
    return false;
  }
  std::printf("  %s: requested with %s, but the register does not take it (no trapped exceptions "
              "on this processor, or under this translator)\n", TRAP_NAME[trap],
              trap_mechanism(trap));
  return false;
}

Status test_traps(const Subject& subject) {
  unsigned all = 0;
  int count = 0;
  for (int t = 0; t < NUM_TRAPS; t++) {
    const Trap trap = static_cast<Trap>(t);
    if (!trap_takes(trap)) continue;
    Setting setting;
    setting.traps = 1u << t;
    char name[128];
    std::snprintf(name, sizeof name, "trap on %s (%s)", TRAP_NAME[t], trap_mechanism(trap));
    check_setting(subject, setting, name);
    all |= 1u << t;
    count++;
  }
  if (count == 0) return skipped("traps", "no floating-point trap can be enabled here");
  if (count > 1) {
    Setting setting;
    setting.traps = all;
    check_setting(subject, setting, "all of these traps");
  }
  return PASSED;
}

// ---------------------------------------------------------------------------
// alternate_handling (arm64, FEAT_AFP)
// ---------------------------------------------------------------------------

Status test_alternate_handling(const Subject& subject) {
#if SHEWCHUK_TEST_HAVE_FPCR
  // On a processor without FEAT_AFP the three bits are reserved: writes are
  // ignored and they read as zero.
  const std::uint64_t before = read_fpcr();
  write_fpcr(before | FPCR_FIZ | FPCR_AH | FPCR_NEP);
  const std::uint64_t taken = read_fpcr() & (FPCR_FIZ | FPCR_AH | FPCR_NEP);
  write_fpcr(before);
  if (taken != (FPCR_FIZ | FPCR_AH | FPCR_NEP)) {
    if (taken != 0) {
      std::printf("FPCR took only some of FIZ, AH and NEP: %#llx\n",
                  static_cast<unsigned long long>(taken));
      CHECK(taken == 0);
    }
    return skipped("alternate_handling",
                   "FPCR does not take the bits FIZ, AH and NEP (a processor without FEAT_AFP)");
  }
  // FIZ is what MXCSR.DAZ is on x86, and shows that way: a subnormal operand
  // is read as zero, a subnormal result is kept.
  write_fpcr(before | FPCR_FIZ);
  const Probe with_fiz = probe();
  write_fpcr(before);
  CHECK(shows(MODE_DENORMALS_ARE_ZERO, classify(with_fiz)));
  // With AH, FZ flushes results only.
  write_fpcr(before | FPCR_AH | FPCR_FZ);
  const Probe with_ah_and_fz = probe();
  write_fpcr(before);
  const Behaviour ah_and_fz = classify(with_ah_and_fz);
  std::printf("  observed with FPCR.AH and FPCR.FZ: a result that underflows is %s, a subnormal "
              "operand is %s\n", ah_and_fz.inexact_tiny_result_is_zero ? "ZERO" : "kept",
              ah_and_fz.subnormal_operand_is_zero ? "read as ZERO" : "read");

  Setting setting;
  setting.fpcr = FPCR_FIZ;
  check_setting(subject, setting, "FPCR.FIZ");
  setting.fpcr = FPCR_AH;
  check_setting(subject, setting, "FPCR.AH");
  setting.fpcr = FPCR_NEP;
  check_setting(subject, setting, "FPCR.NEP");
  setting.fpcr = FPCR_FIZ | FPCR_AH | FPCR_NEP;
  check_setting(subject, setting, "FPCR.FIZ, FPCR.AH and FPCR.NEP");
  if (mode_takes(MODE_FLUSH_AND_DENORMALS_ARE_ZERO)) {
    setting.fpcr = FPCR_AH;
    setting.flush = MODE_FLUSH_AND_DENORMALS_ARE_ZERO;
    check_setting(subject, setting, "FPCR.AH and FPCR.FZ");
  }
  return PASSED;
#else
  (void)subject;
  return skipped("alternate_handling", "FPCR.FIZ, FPCR.AH and FPCR.NEP are bits of arm64, and "
                                       "this test sets them with GCC and clang only");
#endif
}

// ---------------------------------------------------------------------------
// combined
// ---------------------------------------------------------------------------

Status test_combined(const Subject& subject) {
  Setting all;
  int kinds = 0;
  if (mode_takes(MODE_ROUND_DOWN)) {
    all.rounding = MODE_ROUND_DOWN;
    kinds++;
  }
  if (mode_takes(MODE_FLUSH_AND_DENORMALS_ARE_ZERO)) {
    all.flush = MODE_FLUSH_AND_DENORMALS_ARE_ZERO;
    kinds++;
  }
  if (trap_takes(TRAP_INEXACT)) {
    all.traps = 1u << TRAP_INEXACT;
    kinds++;
  }
  if (kinds < 2) {
    return skipped("combined", "fewer than two of a rounding mode, flush-to-zero and a trap can "
                               "be set here");
  }
  check_setting(subject, all, kinds == 3 ? "round_down, flush-to-zero and a trap"
                                         : "the two of rounding, flush, trap that can be set");
  if (kinds == 3) {
    // Each pair: no bit depends on another.
    Setting pair = all;
    pair.traps = 0;
    check_setting(subject, pair, "round_down and flush-to-zero");
    pair = all;
    pair.flush = MODE_DEFAULT;
    check_setting(subject, pair, "round_down and a trap");
    pair = all;
    pair.rounding = MODE_DEFAULT;
    check_setting(subject, pair, "flush-to-zero and a trap");
  }
  return PASSED;
}

// ---------------------------------------------------------------------------
// register_rounding
// ---------------------------------------------------------------------------

// What the test sees inside the change that the caller makes itself.
struct Observation {
  bool called;
  bool c_library_rounds_to_nearest;  // what fegetround() says there
  Probe probe;
};
void observe(void* pointer) {
  Observation& seen = *static_cast<Observation*>(pointer);
  seen.called = true;
  seen.c_library_rounds_to_nearest = std::fegetround() == FE_TONEAREST;
  seen.probe = probe();
}

// Rounding toward zero, selected by the caller with one write to the control
// register, between two of its calls of the function and with no other call
// between them (fp_environment_caller.cpp). Two things are different from
// round_toward_zero. On x86 only MXCSR changes, and the x87 control word,
// which is all that glibc's fegetround() looks at, still says "to nearest".
// And the optimizer sees the change as an instruction that stores nothing,
// so a read that it takes for a function of memory is merged with the read
// before it.
Status test_register_rounding(const Subject& subject) {
  Observation seen = {};
  int reports[3] = {-1, -1, -1};
  if (!subject.register_change(observe, &seen, reports)) {
    return skipped("register_rounding",
                   "this test has no way to write the control register on this target");
  }
  const Behaviour inside_behaviour = classify(seen.probe);
  const Behaviour afterwards = classify(probe());
  CHECK(seen.called);
  if (!shows(MODE_ROUND_TOWARD_ZERO, inside_behaviour)) {
    if (must_show(MODE_ROUND_TOWARD_ZERO)) {
      std::printf("rounding toward zero was written to the control register, which works on this "
                  "kind of target, but the processor does not behave that way\n");
      CHECK(shows(MODE_ROUND_TOWARD_ZERO, inside_behaviour));
      return SKIPPED;
    }
    return skipped("register_rounding", "rounding toward zero was written to the control "
                                        "register but the processor does not behave that way");
  }
  // The code without a register to read sees what the C library sees.
  const int inside = subject.portable
                         ? (UNKNOWN | (seen.c_library_rounds_to_nearest ? 0 : ROUNDING))
                         : ROUNDING;
  const int outside = expected(subject, 0);
  std::printf("  %-50s returned %s; before: %s, after: %s%s\n",
              "rounding toward zero, written to the register", describe(reports[1]),
              describe(reports[0]), describe(reports[2]),
              reports[1] == inside && reports[0] == outside && reports[2] == outside
                  ? ""
                  : "   <-- WRONG");
  std::printf("    (there, the C library's fegetround() says: %s)\n",
              seen.c_library_rounds_to_nearest ? "to nearest" : "not to nearest");
  if (reports[1] != inside) std::printf("    expected inside: %s\n", describe(inside));
  CHECK(reports[1] == inside);
  CHECK(reports[0] == outside);
  CHECK(reports[2] == outside);
  CHECK(shows(MODE_DEFAULT, afterwards));
  CHECK(report_once(subject) == outside);
  environments_checked++;
  return PASSED;
}

// ---------------------------------------------------------------------------
// threads
// ---------------------------------------------------------------------------

Status test_threads(const Subject& subject) {
  if (!mode_takes(MODE_ROUND_UP)) return SKIPPED;
  const int inside = expected(subject, ROUNDING);
  const int outside = expected(subject, 0);

  // Another thread rounds up while this one is in the default environment.
  // Both ask at the same time.
  std::promise<void> other_is_in_the_mode, this_thread_has_asked;
  int other_inside = -1, other_after = -1;
  std::thread other([&] {
    enter(MODE_ROUND_UP);
    other_is_in_the_mode.set_value();
    this_thread_has_asked.get_future().wait();
    other_inside = report_once(subject);
    leave();
    other_after = report_once(subject);
  });
  other_is_in_the_mode.get_future().wait();
  const int meanwhile = report_once(subject);
  this_thread_has_asked.set_value();
  other.join();
  std::printf("  another thread rounds up: there the function returned %s, here meanwhile %s\n",
              describe(other_inside), describe(meanwhile));
  CHECK(other_inside == inside);
  CHECK(meanwhile == outside);
  CHECK(other_after == outside);

  // The other way round: this thread rounds up, and a thread that it starts
  // selects the default environment for itself. What a new thread starts
  // with is the platform's choice (its creator's environment, or the default
  // one); whichever it is, the function must say what the processor does.
  int started_with = -1, other_default = -1;
  Probe started_with_probe = {};
  enter(MODE_ROUND_UP);
  std::thread second([&] {
    started_with = report_once(subject);
    started_with_probe = probe();
    leave();
    other_default = report_once(subject);
  });
  second.join();
  const int here = report_once(subject);
  leave();
  const Behaviour started = classify(started_with_probe);
  const bool inherits = shows(MODE_ROUND_UP, started);
  std::printf("  this thread rounds up: here the function returned %s, in another thread that "
              "selected the default %s\n", describe(here), describe(other_default));
  std::printf("  a thread started by a thread that rounds up starts %s, and the function returned "
              "%s there\n", inherits ? "rounding up too" : "in the default environment",
              describe(started_with));
  CHECK(here == inside);
  CHECK(other_default == outside);
  CHECK(inherits || shows(MODE_DEFAULT, started));
  CHECK(started_with == (inherits ? inside : outside));
  CHECK(report_once(subject) == outside);
  environments_checked++;
  return PASSED;
}

// ---------------------------------------------------------------------------
// start_up
// ---------------------------------------------------------------------------

// What the processor did at start-up, as bits of the function's answer.
// (Traps cannot be seen by a probe that must not trap.)
int implied(const Behaviour& b) {
  int bits = 0;
  if (b.rounds_up || b.rounds_down || !b.rounds_to_nearest_or_up) bits |= ROUNDING;
  if (b.inexact_tiny_result_is_zero || b.exact_tiny_result_is_zero || b.subnormal_operand_is_zero) {
    bits |= SUBNORMALS;
  }
  return bits;
}

void print_start_up(int at_start_up, const Behaviour& b) {
  std::printf("at start-up, before this test changed anything: the processor rounded %s; a result "
              "that underflows was %s; a subnormal operand was %s; shewchuk_fp_environment() "
              "returned %s\n",
              b.rounds_up ? "up" : b.rounds_down ? "down"
              : b.rounds_to_nearest_or_up ? "to nearest" : "toward zero",
              b.inexact_tiny_result_is_zero ? "ZERO" : "kept",
              b.subnormal_operand_is_zero ? "read as ZERO" : "read", describe(at_start_up));
}

}  // namespace

int main(int argc, char** argv) {
  // --- Before this test changes anything --------------------------------------
  // What the function says about the environment the program was started in,
  // and what the processor does in it. Then the default environment, in case
  // the start-up code of this build has left another.
  const int at_start_up = shewchuk_fp_environment();
  const Probe start_up_probe = probe();
  leave();
  const Behaviour start_up = classify(start_up_probe);

  const char* const WHATS[] = {"default", "round_up", "round_down", "round_toward_zero",
                               "flush_to_zero", "denormals_are_zero",
                               "flush_to_zero_and_denormals_are_zero", "traps",
                               "alternate_handling", "combined", "register_rounding", "threads",
                               "start_up", "all"};
  const char* what = nullptr;
  const Subject* subject = &SUBJECTS[0];
  bool expect_failure = false, expect_written_flags = false, require_lto = false;
  bool usage = argc < 2;
  for (int i = 1; i < argc && !usage; i++) {
    if (std::strcmp(argv[i], "--expect-failure") == 0) {
      expect_failure = true;
    } else if (std::strcmp(argv[i], "--expect-written-flags") == 0) {
      expect_written_flags = true;
    } else if (std::strcmp(argv[i], "--require-lto") == 0) {
      require_lto = true;
    } else if (std::strcmp(argv[i], "--subject") == 0 && i + 1 < argc) {
      subject = nullptr;
      for (const Subject& s : SUBJECTS) {
        if (std::strcmp(argv[i + 1], s.name) == 0) subject = &s;
      }
      i++;
    } else if (what == nullptr) {
      for (const char* name : WHATS) {
        if (std::strcmp(argv[i], name) == 0) what = name;
      }
      if (what == nullptr) usage = true;
    } else {
      usage = true;
    }
  }
  // --expect-written-flags is for the two subjects that write the flags.
  if (subject != nullptr && expect_written_flags &&
      (expect_failure || subject->write_shows_with == NUM_FLAGS)) {
    usage = true;
  }
  if (usage || what == nullptr || subject == nullptr) {
    std::printf("usage: test_fp_environment_function WHAT [--subject SUBJECT] [--require-lto] "
                "[--expect-failure | --expect-written-flags]\n  WHAT:");
    for (const char* name : WHATS) std::printf(" %s", name);
    std::printf("\n  SUBJECT:");
    for (const Subject& s : SUBJECTS) std::printf(" %s", s.name);
    std::printf("\n");
    return 2;
  }
  std::printf("subject: %s (%s)\n", subject->name, subject->description);
#if SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_BUILD && !SHEWCHUK_FP_ENVIRONMENT_HAVE_LTO
  if (require_lto) {
    std::printf("SKIPPED: this build has no link-time optimization\n");
    return EXIT_SKIPPED;
  }
#else
  (void)require_lto;
#endif
  print_start_up(at_start_up, start_up);

  // --- start_up ----------------------------------------------------------------
  // Whatever the start-up code did, the function said what the processor did.
  // (The function called here, before any subject, is that of the first
  // subject: the shipped library, or its copy in the fast-math build. On a
  // target of the fallback code it says what that code can say.)
  const Subject& shipped = SUBJECTS[0];
  const bool default_at_start_up = shows(MODE_DEFAULT, start_up);
  if (std::strcmp(what, "start_up") == 0) {
    CHECK(at_start_up == expected(shipped, implied(start_up)));
    if (failure_count() == 0 && default_at_start_up) {
      std::printf("SKIPPED: this program started in the default environment: its start-up code "
                  "changes nothing that the function could report\n");
      return EXIT_SKIPPED;
    }
    if (failure_count() == 0 && at_start_up != implied(start_up)) {
      // The fallback code, in an environment that it cannot see: it said
      // that it cannot tell, which is all it can say, and it did not report
      // what the start-up code had done. Not a pass of this test.
      std::printf("SKIPPED: on this target the function is the library's fallback code, which "
                  "cannot see what the start-up code of this program did (%s): it returned %s, "
                  "as it must, and not 0\n", describe(implied(start_up)), describe(at_start_up));
      return EXIT_SKIPPED;
    }
    return finish("shewchuk_fp_environment() reported the environment that the start-up code of "
                  "this program had left");
  }
#if SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_BUILD
  // A program linked with fast-math flags may start anywhere; what is
  // required is that the function agreed with the processor.
  CHECK(at_start_up == expected(shipped, implied(start_up)));
#else
  // This program is linked without such flags and starts in the default
  // environment, where the function returns 0 before anything else has run
  // (the fallback code: SHEWCHUK_FP_UNKNOWN).
  CHECK(default_at_start_up);
  CHECK(at_start_up == expected(shipped, 0));
#endif
  // From here on the thread is in the default environment between the checks.
  if (!default_at_start_up && failure_count() == 0 && !shows(MODE_DEFAULT, classify(probe())) &&
      mechanism(MODE_FLUSH_AND_DENORMALS_ARE_ZERO) == nullptr) {
    // leave() could not undo what the start-up code had done.
    std::printf("SKIPPED: this program did not start in the default environment, and this test "
                "has no way to select it on this target\n");
    return EXIT_SKIPPED;
  }
  CHECK(shows(MODE_DEFAULT, classify(probe())));
  CHECK(shewchuk_fp_environment() == expected(shipped, 0));
  if (failure_count() != 0) return finish("the default floating-point environment");

  // --- The environments ----------------------------------------------------------
  const bool all = std::strcmp(what, "all") == 0;
  int passed = 0, were_skipped = 0;
  auto count = [&](Status status) { (status == PASSED ? passed : were_skipped)++; };
  if (all || std::strcmp(what, "default") == 0) count(test_default(*subject));
  for (int m = MODE_DEFAULT + 1; m < NUM_MODES; m++) {
    if (all || std::strcmp(what, MODE_NAME[m]) == 0) count(test_mode(*subject, static_cast<Mode>(m)));
  }
  if (all || std::strcmp(what, "traps") == 0) count(test_traps(*subject));
  if (all || std::strcmp(what, "alternate_handling") == 0) count(test_alternate_handling(*subject));
  if (all || std::strcmp(what, "combined") == 0) count(test_combined(*subject));
  if (all || std::strcmp(what, "register_rounding") == 0) count(test_register_rounding(*subject));
  if (all || std::strcmp(what, "threads") == 0) count(test_threads(*subject));

  // The thread is left as it was found.
  CHECK(control_state().rounding == FE_TONEAREST);
  CHECK(shows(MODE_DEFAULT, classify(probe())));

  // What the comparison of the thread's state around the calls amounts to.
  // (register_rounding and threads make their calls without it, and a part
  // that was skipped made none.)
  if (calls_compared[FLAGS_RAISED] + calls_compared[FLAGS_CLEAR] != 0) {
    std::printf("the state of the thread was compared around %d calls made with %s and around "
                "%d calls made with %s (the flags are written by %s): %d and %d of these calls "
                "changed it\n",
                calls_compared[FLAGS_RAISED], FLAGS_NAME[FLAGS_RAISED],
                calls_compared[FLAGS_CLEAR], FLAGS_NAME[FLAGS_CLEAR], exception_flags_mechanism(),
                calls_that_wrote[FLAGS_RAISED], calls_that_wrote[FLAGS_CLEAR]);
  }
  if (calls_not_raised != 0) {
    std::printf("(for %d of the calls of the first kind, made inside an environment, the flags "
                "could not all be raised on this target and were left as they were: "
                "feraiseexcept() is not called while a trap is enabled, and does not raise every "
                "flag in every environment)\n", calls_not_raised);
  }

  if (expect_written_flags) {
    // NEGATIVE CONTROL of the check that the function writes nothing: a
    // function that returns the right bits and writes the exception flags
    // must have failed that check, in the state of the flags that shows its
    // write and in no other, and no other check.
    const Flags shows_it = subject->write_shows_with;
    const Flags hides_it = shows_it == FLAGS_RAISED ? FLAGS_CLEAR : FLAGS_RAISED;
    if (ALL_EXCEPTION_FLAGS == 0) {
      // WebAssembly: <cfenv> names no exception, and the stores of this
      // control write nothing.
      std::printf("SKIPPED: this target has no floating-point exception flags: there is none "
                  "that a function could write\n");
      return EXIT_SKIPPED;
    }
    if (calls_compared[shows_it] == 0) {
      std::printf("SKIPPED: no call was made with %s\n", FLAGS_NAME[shows_it]);
      return EXIT_SKIPPED;
    }
    if (calls_that_wrote[shows_it] == 0) {
      std::printf("FAIL: negative control was NOT detected: a function that writes the exception "
                  "flags passed the check that it writes nothing, around %d calls made with %s\n",
                  calls_compared[shows_it], FLAGS_NAME[shows_it]);
      return 1;
    }
    if (calls_that_wrote[hides_it] != 0 || failure_count() != calls_that_wrote[shows_it]) {
      std::printf("FAIL: the negative control failed more than the check it is the control of: %d "
                  "failed checks, of which %d are that a call made with %s changed nothing\n",
                  failure_count(), calls_that_wrote[shows_it], FLAGS_NAME[shows_it]);
      return 1;
    }
    std::printf("PASS: negative control detected, as expected (%d of the %d calls made with %s "
                "changed the state of the thread, none of the %d made with %s, and no other "
                "check failed)\n", calls_that_wrote[shows_it], calls_compared[shows_it],
                FLAGS_NAME[shows_it], calls_compared[hides_it], FLAGS_NAME[hides_it]);
    return 0;
  }
  if (expect_failure) {
    // NEGATIVE CONTROL: a function that says "default" in every environment
    // must have failed the checks, in an environment other than the default.
    if (environments_checked == 0) {
      std::printf("SKIPPED: no environment other than the default one could be set here\n");
      return EXIT_SKIPPED;
    }
    if (failure_count() == 0) {
      std::printf("FAIL: negative control was NOT detected: a function that returns 0 in every "
                  "environment passed in %d environments other than the default one\n",
                  environments_checked);
      return 1;
    }
    std::printf("PASS: negative control detected, as expected (%d failed checks in %d "
                "environments other than the default one)\n", failure_count(),
                environments_checked);
    return 0;
  }
  if (failure_count() == 0 && passed == 0) return EXIT_SKIPPED;
  if (all) {
    std::printf("%d parts ran, %d could not be set here and are reported as skipped by the test "
                "of their own\n", passed, were_skipped);
#if defined(__wasm__)
    // WebAssembly has one floating-point environment: no rounding mode but
    // to nearest, no flush-to-zero, no trap. Nothing but the default could
    // be set, and the parts above say so one by one.
    std::printf("this target has no environment but the default one: the function was called "
                "in no other\n");
    CHECK(environments_checked == 0);
#else
    // The rounding modes can be set wherever else this test has run.
    CHECK(environments_checked >= 3);
#endif
  }
  // What a pass says depends on the form of the function. The fallback code
  // (the subject "portable" everywhere; the shipped library's function on
  // the targets of fp_environment_target.h) cannot see the environment: under
  // flush-to-zero, where the test can set it, it returned
  // SHEWCHUK_FP_UNKNOWN alone, and that is what was required of it.
  if (subject->portable) {
    return finish("shewchuk_fp_environment(), which is its fallback code here, says that it "
                  "cannot tell (SHEWCHUK_FP_UNKNOWN) in every environment it is called in, with "
                  "the rounding bit where the C library reports another rounding mode, and "
                  "never 0");
  }
  return finish("shewchuk_fp_environment() returns exactly the bits of the environment it is "
                "called in");
}
