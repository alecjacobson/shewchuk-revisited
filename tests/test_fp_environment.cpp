// The floating-point environment: what the predicates do when the caller has
// changed it.
//
//   test_fp_environment MODE [CASES_PER_GENERATOR]
//   test_fp_environment --list
//
// The library guarantees the exact sign in the DEFAULT floating-point
// environment only: rounding to nearest, subnormal numbers enabled
// (docs/exactness.md, assumptions 1 and 4; include/shewchuk/predicates.h).
// It does not check the environment. This test pins what happens outside
// that contract, one mode per run:
//
//   default                               the contract; everything is exact
//   round_up, round_down, round_toward_zero
//                                         the three directed rounding modes
//   flush_to_zero                         a result that underflows becomes
//                                         zero (x86: MXCSR.FTZ)
//   denormals_are_zero                    a subnormal operand is read as
//                                         zero (x86: MXCSR.DAZ)
//   flush_to_zero_and_denormals_are_zero  both (x86: FTZ and DAZ; arm64:
//                                         FPCR.FZ); what the start-up code
//                                         of a program linked with
//                                         -ffast-math selects on some
//                                         platforms
//
// A mode is set with fesetround() and the control register of the target
// (MXCSR on x86, FPCR on arm64; _controlfp_s() with MSVC). Before anything is
// counted, a few operations on volatile operands show what the processor
// really does in the mode. If this test has no way to set the mode here, the
// run prints "SKIPPED:" and exits with status 77, which CTest reports as
// skipped, never as passed. If it has a way and the mode does not show, the
// run FAILS on the targets where that way is known to work (x86 with SSE2
// arithmetic, arm64, MSVC for x86-64: must_show() below), so that
// mode-setting code that has stopped working cannot switch the test off; on
// any other target it is reported as skipped.
//
// Inputs: a slice of the corpus (every generator, so every stage of every
// predicate), and four families in which subnormal numbers decide the sign
// or appear on the way to it (see the generators below). Every exact sign
// comes from the oracle, which runs in the default environment: only the
// calls under test run in the mode.
//
// What is required:
//
//   (a) THE INTEGER STAGE, CALLED ALONE, IS EXACT IN EVERY MODE. It uses no
//       floating-point arithmetic, so it cannot depend on the environment
//       (src/integer_stage.h); here that sentence is a test. Also, whenever
//       the integer stage is what decides a call of the library's test-only
//       build, the sign is exact, in every mode.
//   (b) Negative controls. In every mode but the default one, the pristine
//       1996 code returns, on some of the inputs, another value than it
//       returns in the default environment: the mode reached the arithmetic
//       of the code under test. And under each directed rounding mode it
//       returns wrong signs on the corpus slice, where it is exact by
//       default.
//   (c) Fixed known-wrong cases (KNOWN_CASES below), each with the exact sign
//       +1. With subnormal operands read as zero, orient2d of (2^-1074, 0),
//       (0, 2^-1074), (0, 0) returns 0. And each predicate has a call for
//       which it returns the OPPOSITE nonzero sign there, from its first
//       filter with the filter's guard holding: one subnormal difference is
//       multiplied by large ones in the term that decides the sign, and
//       vanishes. The four families of inputs do not contain that kind. The
//       test requires the wrong answer in the modes that have it and the
//       right one in the others, so that a change of that behaviour, a fix
//       above all, has to come here and say so.
//   (d) In the default environment the library has no wrong sign.
//
// What is only printed, without a threshold:
//
//   * per mode, per predicate and per stage that decided the call, how many
//     signs the shipped library gets wrong. The stage is the one the
//     library's test-only build reports for the same call in the same mode;
//     the number of calls on which the two builds return different values
//     is printed with it (zero means the attribution is exact);
//   * in the default mode, whether the shipped library raises the overflow
//     or underflow exception flag on calls its first filter decides, far
//     inside the range in which no operation of that filter overflows or
//     underflows. Some builds do (docs/exactness.md, "The floating-point
//     environment"); callers must not rely on the flags, nor enable traps.
//
// Exit status: 0 pass, 1 fail, 2 usage error, 77 skipped.
#include <cfenv>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#if defined(_MSC_VER)
#include <float.h>
#if !defined(__clang__)
// The compiler must not assume the default environment in this file.
#pragma fenv_access(on)
#endif
#elif (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
#include <xmmintrin.h>
#endif

#include "integer_stage.h"

#include "check.h"
#include "generators.h"
#include "implementations.h"
#include "oracle.h"
#include "stages.h"
#include "test_hooks.h"

using namespace shewchuk_test;

#if defined(_MSC_VER) && !defined(__clang__)
#define NOINLINE __declspec(noinline)
#else
#define NOINLINE __attribute__((noinline))
#endif

namespace {

const int EXIT_SKIPPED = 77;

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
const char* const MODE_NAME[NUM_MODES] = {
    "default",       "round_up",           "round_down", "round_toward_zero",
    "flush_to_zero", "denormals_are_zero", "flush_to_zero_and_denormals_are_zero"};
const char* const MODE_DESCRIPTION[NUM_MODES] = {
    "round to nearest, gradual underflow: the library's contract",
    "round toward +infinity",
    "round toward -infinity",
    "round toward zero",
    "results that underflow become zero",
    "subnormal operands are read as zero",
    "results that underflow become zero and subnormal operands are read as zero"};

bool is_directed_rounding(Mode mode) {
  return mode == MODE_ROUND_UP || mode == MODE_ROUND_DOWN || mode == MODE_ROUND_TOWARD_ZERO;
}

#if !defined(_MSC_VER) && defined(__aarch64__)
std::uint64_t read_fpcr() {
  std::uint64_t value;
  __asm__ volatile("mrs %0, fpcr" : "=r"(value));
  return value;
}
void write_fpcr(std::uint64_t value) { __asm__ volatile("msr fpcr, %0" : : "r"(value)); }
const std::uint64_t FPCR_FZ = std::uint64_t{1} << 24;
#endif
#if !defined(_MSC_VER) && (defined(__x86_64__) || defined(__i386__)) && defined(__SSE2__)
const unsigned MXCSR_DAZ = 0x0040, MXCSR_FTZ = 0x8000;
#endif

// How the mode is set on this target, or null if this test has no way to.
// enter() and leave() below must agree with it.
const char* mechanism(Mode mode) {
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
    // separately only with FEAT_AFP, which this test does not use.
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
// x86-64. Anywhere else (MSVC for arm64, clang-cl, other architectures)
// nothing has run this test, and a mode that does not show is reported as
// skipped.
bool must_show(Mode mode) {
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
NOINLINE void enter(Mode mode) {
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

// Back to the default environment.
NOINLINE void leave() {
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
// (probe_in_mode()); what they returned is looked at afterwards, in the
// default environment (classify()). Looking at a result inside the mode would
// not do: a comparison reads a subnormal number as zero where operands are
// flushed, and compilers turn a test of the bits of a double into such a
// comparison. classify() works on what probe_in_mode() returned, so it cannot
// run before that function has left the mode.
struct Probe {
  double up;              // 1 + 2^-60
  double down;            // -1 - 2^-60
  double nearest;         // 1 + 0.75 * 2^-52
  double inexact_tiny;    // (2^-1022 + 2^-1074) / 2
  double exact_tiny;      // 1.5 * 2^-1022 - 2^-1022
  double from_subnormal;  // 2^-1074 * 2^100
};
NOINLINE Probe probe_in_mode(Mode mode) {
  enter(mode);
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
Behaviour classify(const Probe& p) {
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
bool shows(Mode mode, const Behaviour& b) {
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
// The calls under test
// ---------------------------------------------------------------------------

// The integer stage on its own, asked never to leave a finite input to the
// floating-point stages: -1, 0, +1, or one of its two refusals.
int integer_stage_alone(Pred pred, const double* c) {
  namespace stage = shewchuk::detail::integer_stage;
  const stage::Request request = stage::Request::always_exact;
  switch (pred) {
    case ORIENT2D: return stage::orient2d(c, c + 2, c + 4, request);
    case ORIENT3D: return stage::orient3d(c, c + 3, c + 6, c + 9, request);
    case INCIRCLE: return stage::incircle(c, c + 2, c + 4, c + 6, request);
    default: return stage::insphere(c, c + 3, c + 6, c + 9, c + 12, request);
  }
}

struct Subjects {
  const Implementation* library;    // the shipped library
  const Implementation* reference;  // the pristine 1996 code
};

struct Outcome {
  double library;
  double hooked;     // the library's test-only build
  int hooked_stage;  // the stage that decided its call
  int hooked_path;   // and how the call got there (src/test_hooks.h)
  double reference;
  int integer_stage;
};

// Everything between enter() and leave() runs in the mode; nothing else does.
NOINLINE Outcome call_in_mode(Mode mode, const Subjects& subjects, Pred pred, const double* c) {
  Outcome outcome;
  enter(mode);
  outcome.library = subjects.library->call(pred, c);
  shewchuk_hooked_last_path = -1;
  outcome.hooked = staged_library_call(pred, c, &outcome.hooked_stage);
  outcome.hooked_path = shewchuk_hooked_last_path;
  outcome.reference = subjects.reference->call(pred, c);
  outcome.integer_stage = integer_stage_alone(pred, c);
  leave();
  return outcome;
}

// ---------------------------------------------------------------------------
// Inputs in which subnormal numbers decide the sign, or appear on the way
// ---------------------------------------------------------------------------

// (Prefixed: UNDERFLOW and DOMAIN are macros of some <math.h>.)
enum Family {
  FAMILY_CORPUS,
  FAMILY_SUBNORMAL,
  FAMILY_BOTTOM,
  FAMILY_MIXED,
  FAMILY_UNDERFLOW,
  NUM_FAMILIES
};
const char* const FAMILY_NAME[NUM_FAMILIES] = {"corpus", "subnormal", "bottom", "mixed",
                                               "underflow"};
// The degree of each predicate's determinant in the coordinates.
const int DEGREE_OF[NUM_PREDS] = {2, 3, 4, 5};

// A random integer of at most `bits` bits, with a random sign.
double random_integer(Rng& r, int bits) {
  const double magnitude = static_cast<double>(r.u64() >> (64 - bits));
  return r.coin() ? magnitude : -magnitude;
}

// Makes the configuration degenerate half of the time: the last point repeats
// another one, or shares a coordinate with a third.
void maybe_degenerate(Rng& r, Pred pred, double* c) {
  if (r.coin()) return;
  const int dimension = DIMENSION[pred];
  const int to = NUM_POINTS[pred] - 1;
  const int from = static_cast<int>(r.below(to));
  for (int axis = 0; axis < dimension; axis++) c[to * dimension + axis] = c[from * dimension + axis];
  if (r.coin()) c[to * dimension] = c[((from + 1) % to) * dimension];
}

// subnormal: every coordinate is a subnormal number or zero, so every
// product of two coordinate differences underflows to zero.
void subnormal_case(Rng& r, Pred pred, double* c) {
  const int bits = r.range(1, 52);
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    c[i] = r.below(8) == 0 ? 0.0 : std::ldexp(random_integer(r, bits), -1074);
  }
  maybe_degenerate(r, pred, c);
}

// bottom: normal numbers just above the subnormal range, a subnormal distance
// apart: the coordinates are normal, their differences are exact and
// subnormal.
void bottom_case(Rng& r, Pred pred, double* c) {
  const int dimension = DIMENSION[pred];
  double base[3];
  for (int axis = 0; axis < dimension; axis++) base[axis] = r.with_exponent(r.range(-1021, -1012));
  const int bits = r.range(1, 40);
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    c[i] = base[i % dimension] + std::ldexp(random_integer(r, bits), -1074);
  }
  maybe_degenerate(r, pred, c);
}

// mixed: small integers times powers of two from a short list that has
// subnormal and ordinary magnitudes. With so few magnitudes the ordinary
// terms of the determinant cancel exactly all the time, and what is left is
// decided by the subnormal ones.
void mixed_case(Rng& r, Pred pred, double* c) {
  const int exponents[] = {-1074, -1073, -1060, -1030, -1022, -3, 0, 1};
  const int num_exponents = sizeof exponents / sizeof exponents[0];
  int chosen[3];
  for (int& e : chosen) e = exponents[r.below(num_exponents)];
  const int used = r.range(2, 3);
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    // Two statements: the order of two generator calls in one expression is
    // unspecified, and the inputs must be the same with every compiler.
    const int small_integer = r.range(-3, 3);
    c[i] = std::ldexp(static_cast<double>(small_integer), chosen[r.below(used)]);
  }
}

// underflow: normal coordinates with full significands, so small that the
// terms of the determinant (products of 2, 3, 4 or 5 coordinates) are in the
// subnormal range: they underflow gradually by default, and to zero where
// results are flushed.
void underflow_case(Rng& r, Pred pred, double* c) {
  const int degree = DEGREE_OF[pred];
  // degree * e is between about -1065 and -1030.
  const int e = -(r.range(1030, 1065) / degree);
  for (int i = 0; i < NUM_COORDS[pred]; i++) c[i] = r.with_exponent(e - r.range(0, 2));
  maybe_degenerate(r, pred, c);
}

// ---------------------------------------------------------------------------
// Counting
// ---------------------------------------------------------------------------

struct Tally {
  long cases = 0;
  long library_wrong = 0;
  long library_by_stage[NUM_LIBRARY_STAGES] = {};        // calls decided by the stage
  long library_wrong_by_stage[NUM_LIBRARY_STAGES] = {};  // ... with a wrong sign
  long hooked_wrong_by_stage[NUM_LIBRARY_STAGES] = {};
  long no_stage = 0;           // the test-only build recorded no stage
  long builds_differ = 0;      // shipped library and test-only build: other values
  long reference_wrong = 0;
  long reference_changed = 0;  // the 1996 code: not its value in the default environment
  long integer_stage_wrong = 0;

  void add(const Tally& t) {
    cases += t.cases;
    library_wrong += t.library_wrong;
    no_stage += t.no_stage;
    builds_differ += t.builds_differ;
    reference_wrong += t.reference_wrong;
    reference_changed += t.reference_changed;
    integer_stage_wrong += t.integer_stage_wrong;
    for (int s = 0; s < NUM_LIBRARY_STAGES; s++) {
      library_by_stage[s] += t.library_by_stage[s];
      library_wrong_by_stage[s] += t.library_wrong_by_stage[s];
      hooked_wrong_by_stage[s] += t.hooked_wrong_by_stage[s];
    }
  }
};

bool wrong(double value, int exact_sign) {
  return !std::isfinite(value) || sign_of(value) != exact_sign;
}

std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}

void print_case(Pred pred, const double* c) {
  std::printf("    %s", PRED_NAME[pred]);
  for (int i = 0; i < NUM_COORDS[pred]; i++) std::printf(" %a", c[i]);
  std::printf("\n");
}

const char* stage_name(int stage) {
  return stage >= 0 && stage < NUM_LIBRARY_STAGES ? STAGE_NAME[stage] : "none";
}

struct Run {
  Mode mode;
  Subjects subjects;
  Tally tally[NUM_PREDS][NUM_FAMILIES];
  int reports = 0;

  void one(Family family, Pred pred, const double* c) {
    // In the default environment: the exact sign, and what the 1996 code
    // returns there.
    const int exact = oracle_sign(pred, c);
    const double reference_by_default = subjects.reference->call(pred, c);
    const Outcome outcome = call_in_mode(mode, subjects, pred, c);
    Tally& t = tally[pred][family];
    t.cases++;
    const bool library_wrong = wrong(outcome.library, exact);
    if (library_wrong) t.library_wrong++;
    if (outcome.hooked_stage >= 0 && outcome.hooked_stage < NUM_LIBRARY_STAGES) {
      t.library_by_stage[outcome.hooked_stage]++;
      if (library_wrong) t.library_wrong_by_stage[outcome.hooked_stage]++;
      if (wrong(outcome.hooked, exact)) t.hooked_wrong_by_stage[outcome.hooked_stage]++;
    } else {
      t.no_stage++;
    }
    if (bits_of(outcome.library) != bits_of(outcome.hooked)) t.builds_differ++;
    if (wrong(outcome.reference, exact)) t.reference_wrong++;
    if (bits_of(outcome.reference) != bits_of(reference_by_default)) t.reference_changed++;
    if (outcome.integer_stage != exact) {
      t.integer_stage_wrong++;
      if (reports++ < 5) {
        std::printf("  INTEGER STAGE WRONG in mode %s: returned %d, exact sign is %d\n",
                    MODE_NAME[mode], outcome.integer_stage, exact);
        print_case(pred, c);
      }
    }
  }
};

void print_cell(long wrong_count, long count) {
  char cell[64];
  if (count == 0) {
    std::snprintf(cell, sizeof cell, "-");
  } else {
    std::snprintf(cell, sizeof cell, "%ld/%ld", wrong_count, count);
  }
  std::printf(" %11s", cell);
}

// Reported, not required: the exception flags of the shipped library on
// calls its first filter decides. Coordinates have 12-bit significands and
// magnitudes below 2^190 or below 2^-150: in the first filter of every
// predicate no product of theirs is above 2^950 or below 2^-750, so an
// operation of the source neither overflows nor underflows.
void report_exception_flags(const Subjects& subjects) {
  std::printf("\nexception flags of the shipped library on calls its first filter decides "
              "(reported only)\n");
  std::printf("%-9s %-22s %8s %10s %10s\n", "predicate", "coordinates", "calls", "overflow",
              "underflow");
  Rng r(0x666c616773ull);
  const int scales[2] = {190, -150};
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    for (int scale : scales) {
      long calls = 0, overflow = 0, underflow = 0;
      for (int n = 0; n < 500; n++) {
        double c[MAX_COORDS];
        for (int i = 0; i < NUM_COORDS[p]; i++) {
          c[i] = std::ldexp(static_cast<double>(r.range(-4095, 4095)), scale - 12);
        }
        int stage = -1;
        staged_library_call(pred, c, &stage);
        if (stage != STAGE_A && stage != STAGE_A0) continue;
        std::feclearexcept(FE_ALL_EXCEPT);
        volatile double value = subjects.library->call(pred, c);
        (void)value;
        const int raised = std::fetestexcept(FE_OVERFLOW | FE_UNDERFLOW);
        calls++;
        if (raised & FE_OVERFLOW) overflow++;
        if (raised & FE_UNDERFLOW) underflow++;
      }
      std::printf("%-9s %-22s %8ld %10ld %10ld\n", PRED_NAME[p],
                  scale > 0 ? "below 2^190" : "below 2^-150", calls, overflow, underflow);
      // The inputs are what the heading says: the first filter decides them.
      CHECK(calls > 400);
    }
  }
  std::feclearexcept(FE_ALL_EXCEPT);
}

// ---------------------------------------------------------------------------
// (c) The fixed known-wrong cases
// ---------------------------------------------------------------------------

// Calls with the exact sign +1 for which the shipped library is recorded as
// returning something else where differences of subnormal size vanish: where
// a subnormal operand is read as zero, or an exact subnormal result becomes
// zero. `flushed_sign` is the sign it returns there.
struct KnownCase {
  Pred pred;
  const char* points;
  double c[MAX_COORDS];
  int flushed_sign;
};
const KnownCase KNOWN_CASES[] = {
    // Zero for a nonzero determinant. Three points a subnormal distance
    // apart; the determinant is 2^-2148. Every difference of coordinates
    // vanishes: the first test sees two zero products with a zero factor
    // each and returns 0.
    {ORIENT2D, "(2^-1074, 0), (0, 2^-1074), (0, 0)", {0x1p-1074, 0.0, 0.0, 0x1p-1074, 0.0, 0.0}, 0},

    // The opposite nonzero sign, one call per predicate (two for orient3d).
    // One difference is subnormal, 2^-1040. It is multiplied by large
    // differences, and that term decides the sign; next to it stands a
    // smaller term of the other sign whose factors are all ordinary numbers.
    // Where the subnormal difference vanishes, the deciding term does, and
    // the first filter certifies the other one. The filter's guard holds:
    // what it proves (docs/proofs/input-domain.md) starts from coordinate
    // differences that are correctly rounded, which is what these modes
    // take away.
    //
    // determinant 2^-1040 2^1000 - 2^-50 2^-50 = 2^-40 - 2^-100; flushed: -2^-100
    {ORIENT2D,
     "(2^-1040, 2^-50), (2^-50, 2^1000), (0, 0)",
     {0x1p-1040, 0x1p-50, 0x1p-50, 0x1p+1000, 0.0, 0.0},
     -1},
    // determinant 2^500 (2^-1040 2^500 - 2^-200 2^-400); flushed: -2^-100
    {ORIENT3D,
     "(2^-1040, 2^-400, 0), (2^-200, 2^500, 0), (0, 0, 2^500), (0, 0, 0)",
     {0x1p-1040, 0x1p-400, 0.0, 0x1p-200, 0x1p+500, 0.0, 0.0, 0.0, 0x1p+500, 0.0, 0.0, 0.0},
     -1},
    // The same with three of the points moved by 2^-1000 along the first
    // axis (the abscissa 2^-200 of the fourth does not change when 2^-1000
    // is added to it): no coordinate is subnormal, and the subnormal number
    // is the exact difference of two normal ones.
    {ORIENT3D,
     "(2^-1000 + 2^-1040, 2^-400, 0), (2^-200, 2^500, 0), (2^-1000, 0, 2^500), (2^-1000, 0, 0)",
     {0x1.0000000001p-1000, 0x1p-400, 0.0, 0x1p-200, 0x1p+500, 0.0, 0x1p-1000, 0.0, 0x1p+500,
      0x1p-1000, 0.0, 0.0},
     -1},
    // determinant about 2^158; flushed: about -2^100
    {INCIRCLE,
     "(2^-1040, 2^-400), (2^-300, 2^399), (0, 2^400), (0, 0)",
     {0x1p-1040, 0x1p-400, 0x1p-300, 0x1p+399, 0.0, 0x1p+400, 0.0, 0.0},
     -1},
    // determinant 2^449 2^450 (2^450 - 2^449) (2^-1040 2^450 - 2^-200 2^-400),
    // about 2^758; flushed: -2^748
    {INSPHERE,
     "(2^-1040, 2^-400, 0), (2^-200, 2^450, 0), (0, 0, 2^449), (0, 0, 2^450), (0, 0, 0)",
     {0x1p-1040, 0x1p-400, 0.0, 0x1p-200, 0x1p+450, 0.0, 0.0, 0.0, 0x1p+449, 0.0, 0.0, 0x1p+450,
      0.0, 0.0, 0.0},
     -1},
};

// `differences_vanish`: what the probe saw in the mode (see above).
void check_known_cases(Mode mode, const Subjects& subjects, bool differences_vanish) {
  for (const KnownCase& known : KNOWN_CASES) {
    CHECK(oracle_sign(known.pred, known.c) == 1);
    const Outcome outcome = call_in_mode(mode, subjects, known.pred, known.c);
    const int pinned = differences_vanish ? known.flushed_sign : 1;
    // 2: not a sign (a NaN or an infinity).
    const int returned = std::isfinite(outcome.library) ? sign_of(outcome.library) : 2;
    std::printf("known case, %s of %s, exact sign +1: the library returns %a (stage %s%s), which "
                "is %s\n",
                PRED_NAME[known.pred], known.points, outcome.library,
                stage_name(outcome.hooked_stage),
                outcome.hooked_path == SHEWCHUK_PATH_LEAF ? ", the guard of the first test held"
                                                          : "",
                returned == 1 ? "right"
                : returned == 0 ? "WRONG: zero"
                : returned == -1 ? "WRONG: the opposite sign" : "WRONG: not finite");
    // KNOWN WRONG where `pinned` is not 1. If the library is changed so that
    // it returns the exact sign there too, this is the line to update,
    // together with docs/exactness.md and the public header.
    CHECK(returned == pinned);
    CHECK(outcome.integer_stage == 1);
    if (pinned == -1) {
      // What is recorded is more than a wrong sign: it comes out of the first
      // filter, with the filter's guard holding. (The stage and the path are
      // those of the test-only build, which must have returned this value.)
      CHECK(bits_of(outcome.hooked) == bits_of(outcome.library));
      CHECK(outcome.hooked_stage == STAGE_A || outcome.hooked_stage == STAGE_A0);
      CHECK(outcome.hooked_path == SHEWCHUK_PATH_LEAF);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 2 && std::strcmp(argv[1], "--list") == 0) {
    for (int m = 0; m < NUM_MODES; m++) {
      const char* how = mechanism(static_cast<Mode>(m));
      std::printf("%-38s %s; here: %s\n", MODE_NAME[m], MODE_DESCRIPTION[m],
                  how ? how : "cannot be set by this test");
    }
    return 0;
  }
  int selected = -1;
  for (int m = 0; argc >= 2 && m < NUM_MODES; m++) {
    if (std::strcmp(argv[1], MODE_NAME[m]) == 0) selected = m;
  }
  long cases_per_generator = 200;
  if (argc >= 3) cases_per_generator = std::atol(argv[2]);
  if (selected < 0 || argc > 3 || cases_per_generator < 1) {
    std::printf("usage: test_fp_environment MODE [CASES_PER_GENERATOR]\n"
                "       test_fp_environment --list\n");
    return 2;
  }
  const Mode mode = static_cast<Mode>(selected);
  std::printf("mode: %s (%s)\n", MODE_NAME[mode], MODE_DESCRIPTION[mode]);

  // --- Can the mode be set, and does it show? -------------------------------
  if (mechanism(mode) == nullptr) {
    std::printf("SKIPPED: this test has no way to set the mode on this target\n");
    return EXIT_SKIPPED;
  }
  const Behaviour before = classify(probe_in_mode(MODE_DEFAULT));
  const Behaviour behaviour = classify(probe_in_mode(mode));
  const Behaviour after = classify(probe_in_mode(MODE_DEFAULT));
  std::printf("set with: %s\n", mechanism(mode));
  std::printf("observed in the mode: rounds %s; a result that underflows inexactly is %s; an "
              "exact subnormal result is %s; a subnormal operand is %s\n",
              behaviour.rounds_up ? "up"
              : behaviour.rounds_down ? "down"
              : behaviour.rounds_to_nearest_or_up ? "to nearest" : "toward zero",
              behaviour.inexact_tiny_result_is_zero ? "ZERO" : "kept",
              behaviour.exact_tiny_result_is_zero ? "ZERO" : "kept",
              behaviour.subnormal_operand_is_zero ? "read as ZERO" : "read");
  // The test starts and continues in the default environment.
  CHECK(shows(MODE_DEFAULT, before));
  CHECK(shows(MODE_DEFAULT, after));
  if (failure_count() != 0) return finish("the default floating-point environment");
  if (!shows(mode, behaviour)) {
    if (must_show(mode)) {
      // Not a skip: here the mechanism is known to work, so the mode-setting
      // code of this test is broken or the platform ignores the request, and
      // a skip would switch the test off without anybody noticing.
      std::printf("the mode was requested with %s, which works on this kind of target, but the "
                  "processor does not behave that way\n", mechanism(mode));
      CHECK(shows(mode, behaviour));
      return finish("the mode can be set on this target");
    }
    std::printf("SKIPPED: the mode was requested but the processor does not behave that way\n");
    return EXIT_SKIPPED;
  }

  initialize_implementations();
  Run run;
  run.mode = mode;
  run.subjects.library = find_implementation("library");
  run.subjects.reference = &reference_implementation();

  // --- (c) The fixed known-wrong cases --------------------------------------
  // Wrong where a subnormal operand is read as zero, or an exact subnormal
  // difference becomes zero; right in every other mode.
  check_known_cases(mode, run.subjects,
                    behaviour.subnormal_operand_is_zero || behaviour.exact_tiny_result_is_zero);

  // --- The inputs -------------------------------------------------------------
  for_each_case(cases_per_generator, [&](const Generator& generator, const double* c) {
    run.one(FAMILY_CORPUS, generator.pred, c);
  });
  const long per_family = 10 * cases_per_generator;
  Rng r(0x66705f656e76ull);
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    double c[MAX_COORDS];
    for (long n = 0; n < per_family; n++) {
      subnormal_case(r, pred, c);
      run.one(FAMILY_SUBNORMAL, pred, c);
      bottom_case(r, pred, c);
      run.one(FAMILY_BOTTOM, pred, c);
      mixed_case(r, pred, c);
      run.one(FAMILY_MIXED, pred, c);
      underflow_case(r, pred, c);
      run.one(FAMILY_UNDERFLOW, pred, c);
    }
  }

  // --- The table --------------------------------------------------------------
  std::printf("\nshipped library: wrong signs / calls, by the stage that decided the call\n");
  std::printf("%-9s %-9s %11s", "predicate", "inputs", "all");
  for (int s = 0; s < NUM_LIBRARY_STAGES; s++) std::printf(" %11s", STAGE_NAME[s]);
  std::printf("\n");
  Tally sum[NUM_FAMILIES], total;
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int f = 0; f < NUM_FAMILIES; f++) {
      const Tally& t = run.tally[p][f];
      std::printf("%-9s %-9s", PRED_NAME[p], FAMILY_NAME[f]);
      print_cell(t.library_wrong, t.cases);
      for (int s = 0; s < NUM_LIBRARY_STAGES; s++) {
        print_cell(t.library_wrong_by_stage[s], t.library_by_stage[s]);
      }
      std::printf("\n");
      sum[f].add(t);
      total.add(t);
    }
  }
  std::printf("%-9s %-9s", "total", "");
  print_cell(total.library_wrong, total.cases);
  for (int s = 0; s < NUM_LIBRARY_STAGES; s++) {
    print_cell(total.library_wrong_by_stage[s], total.library_by_stage[s]);
  }
  std::printf("\n");
  std::printf("the test-only build, whose stage is used above, returned another value than the "
              "shipped library on %ld of %ld calls\n",
              total.builds_differ, total.cases);

  std::printf("\nwrong signs / calls, per family of inputs\n");
  std::printf("%-9s %16s %16s %20s %26s\n", "inputs", "shipped library", "1996 code",
              "integer stage alone", "1996 code: value changed");
  for (int f = 0; f < NUM_FAMILIES; f++) {
    char a[64], b[64], c[64], d[64];
    std::snprintf(a, sizeof a, "%ld/%ld", sum[f].library_wrong, sum[f].cases);
    std::snprintf(b, sizeof b, "%ld/%ld", sum[f].reference_wrong, sum[f].cases);
    std::snprintf(c, sizeof c, "%ld/%ld", sum[f].integer_stage_wrong, sum[f].cases);
    std::snprintf(d, sizeof d, "%ld/%ld", sum[f].reference_changed, sum[f].cases);
    std::printf("%-9s %16s %16s %20s %26s\n", FAMILY_NAME[f], a, b, c, d);
  }
  std::printf("(the last column: calls on which the 1996 code returns another value in this mode "
              "than in the default environment. Below the corpus, the 1996 code is outside its "
              "exponent range and wrong in every mode.)\n");

  // --- What is required -------------------------------------------------------
  // (a) The integer stage alone is exact in every mode, and so is every call
  // of the test-only build that its integer stage decides.
  CHECK(total.integer_stage_wrong == 0);
  CHECK(total.hooked_wrong_by_stage[STAGE_I] == 0);
  // The inputs reach the integer stage and the first filter in every mode, and
  // every call was decided by a stage.
  CHECK(total.library_by_stage[STAGE_I] > total.cases / 20);
  CHECK(total.library_by_stage[STAGE_A] > total.cases / 20);
  CHECK(total.no_stage == 0);
  if (mode == MODE_DEFAULT) {
    // (d) The contract.
    CHECK(total.library_wrong == 0);
    CHECK(total.builds_differ == 0);
    CHECK(sum[FAMILY_CORPUS].reference_wrong == 0);
    CHECK(total.reference_changed == 0);
    report_exception_flags(run.subjects);
  } else {
    // (b) Negative control: the mode reached the arithmetic under test.
    CHECK(total.reference_changed > 0);
    if (total.reference_changed == 0) {
      std::printf("NEGATIVE CONTROL NOT DETECTED: the 1996 code returns its default-environment "
                  "values under %s\n", MODE_NAME[mode]);
    }
  }
  if (is_directed_rounding(mode)) {
    // (b) Negative control: directed rounding breaks the 1996 code where it
    // is exact by default.
    CHECK(sum[FAMILY_CORPUS].reference_wrong > 0);
    if (sum[FAMILY_CORPUS].reference_wrong == 0) {
      std::printf("NEGATIVE CONTROL NOT DETECTED: the 1996 code has no wrong sign on the corpus "
                  "slice under %s\n", MODE_NAME[mode]);
    }
  }
  return finish("the floating-point environment: the integer stage is exact in this mode, and "
                "what the floating-point stages do in it is as recorded");
}
