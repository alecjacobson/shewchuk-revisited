// The four adaptive predicates of Shewchuk's 1996 predicates.c (orient2d,
// orient3d, incircle, insphere) and the expansion arithmetic they call.
//
// This file is a port, not a rewrite. Except where the list below says
// otherwise, every function performs the same floating-point operations in
// the same order as the function of the same name in reference/predicates.c,
// with the same stages and the same buffer capacities. Every function returns
// bit-identical values (the test suite checks that on the whole corpus). Each
// function is marked with the line range it was ported from so that the two
// can be compared side by side. What changed:
//
//   * ANSI prototypes, const input pointers, `double` instead of the
//     REAL / INEXACT macros;
//   * the error bounds and the splitter are compile-time constants
//     (constants.h) instead of globals written by exactinit();
//   * only the code the four adaptive predicates reach is here;
//   * fast_expansion_sum_zeroelim() no longer reads one element past the end
//     of its inputs (see the comment there);
//   * every filter (stages A, B and C) takes absolute values with fabs and
//     compares fabs(det) with the error bound once, instead of the Absolute()
//     macro and two comparisons; docs/exactness.md ("The filters") shows
//     that no returned value can change;
//   * orient2d decides the sign test on its two products and the first
//     filter with one comparison (see shewchuk_orient2d);
//   * SHEWCHUK_STAGE_HIT() marks which stage decides a call. It expands to
//     nothing except in the test-only build (test_hooks.h); so do
//     SHEWCHUK_FILTER_HIT(), which marks where a filter compares its estimate
//     with its error bound, SHEWCHUK_UNLESS_PASSED_ON(), which marks
//     where a stage of orient2d returns, SHEWCHUK_UNLESS_HANDED_ON() and
//     SHEWCHUK_AND_NOT_HANDED_ON(), which mark where a stage of orient3d,
//     incircle or insphere returns, SHEWCHUK_STAGE_B_EXPANSION_HIT(), which
//     marks the expansion that stage B of those three estimates, and
//     SHEWCHUK_STAGE_D_EXPANSION_HIT(), which marks the operands and the
//     results of the three sums of stage D of orient2d;
//   * orient2dadapt(), orient3dadapt(), incircleadapt() and insphereadapt()
//     are never inlined into the functions that call them
//     (SHEWCHUK_NOINLINE, see its comment);
//   * orient2dadapt() is stages B, Bx and C only, written on pairs of doubles
//     where the compiler has them; stage D is orient2d_stage_d(), which
//     computes the expansion B and the difference tails again
//     (docs/exactness.md, "Differences from the 1996 code");
//   * stage D of orient3d, incircle and insphere is not here: the second
//     half of orient3dadapt() and of incircleadapt(), and insphereexact().
//     The three functions end behind stage C, in the wide tier of the integer
//     stage (the *_wide_tier() functions), and the array that stage B of
//     orient3d and of incircle sums into has the capacity that stage B needs,
//     not the one stage D needed.
//
// Two things are new and not from 1996.
//
// The exact integer stage (integer_stage.h). For orient3d, incircle and
// insphere it is tried when the first filter (stage A) cannot certify the
// sign, before the adaptive stages B, Bx and C (the *_after_filter()
// functions), and it is asked once more behind them, with a request it
// cannot refuse, where the 1996 code has its stage D; for orient2d, whose
// stages B and C are cheaper than it, it is tried before stage D (in
// orient2d_after_stage_c()). It returns only a sign, so a call it decides
// returns -1.0, 0.0 or +1.0.
//
// The input-domain guard (filter_guard.h, docs/proofs/input-domain.md). The
// 1996 analysis assumes that no operation overflows or underflows, and the
// 1996 code returns wrong signs, silently, where one does. Here a
// floating-point stage is used only where that cannot have happened:
//   * the first filter's result is returned only if its guard holds, a
//     comparison of bit patterns that proves that the determinant estimate
//     and the error bound are what they would be with an unbounded exponent
//     range;
//   * the stages behind it run only on inputs inside a proven exponent
//     domain (integer_stage.h, in_floating_point_domain()); for orient2d,
//     stages B and C run under a guard of their own;
//   * every other finite input is decided by the integer stage, whose wide
//     tier holds any finite double.
// So the sign is exact for every finite input. A coordinate that is not
// finite gives NaN. For inputs inside the range the 1996 paper states, the
// stages that are here take the decisions they took before, with the same
// values.
//
// Compiled with SHEWCHUK_PREDICATES_NO_INTEGER_STAGE (test only) the guard
// and the integer stage in front of the stages of 1996 are left out, and
// every value that a stage of 1996 returns is the 1996 code's, bit for bit,
// on every input; where the 1996 code needs stage D of orient3d, incircle or
// insphere, that build returns the sign from the integer stage, as the
// library does. That build is the negative control of the input-domain
// tests.
//
// EXACTNESS DEPENDS ON HOW THIS FILE IS COMPILED. The algorithms need every
// operation to be one correctly rounded IEEE 754 binary64 operation, exactly
// as written: no fused multiply-add, no reassociation, no extended precision.
// The contract for coordinates that are not finite needs one thing more: a
// compiler that has not been told that no value is a NaN or an infinity. It
// rests on comparisons that are false for a NaN (sign_of_result(), at the
// end of this file), and a compiler that may assume there is none drops them.
//
// The build system compiles this translation unit with the flags that give
// both, behind every other flag (cmake/StrictFloatingPoint.cmake); that is
// the safety argument. The guards below are an extra layer, for a build that
// is not the project's: the source in another build system, or an option
// that stands behind the project's own, where their -fno-fast-math does not
// undo it. They stop the compiler where it shows such an option, and it does
// not show every one. Measured for every option of the family behind the
// project's own, with GCC 13 to 16, clang 18 to 22 and MSVC 19.52, on the
// quick corpus (920,000 cases), on finite inputs at both ends of the format
// and on 5.3 million calls with a coordinate that is not finite
// (docs/building.md, "Options behind the project's own", has the table and
// how to make it again):
//
//   Seen, by a macro:
//     __FAST_MATH__            -ffast-math; clang's -Ofast (GCC's stays
//                              undone behind -fno-fast-math)
//     __ASSOCIATIVE_MATH__,    GCC's -fassociative-math with -fno-signed-zeros
//     __RECIPROCAL_MATH__      -fno-trapping-math, -freciprocal-math,
//                              -funsafe-math-optimizations
//     __ARM_FP_FAST            -funsafe-math-optimizations and clang's
//                              -ffp-model=fast, for an Arm target only
//     __FINITE_MATH_ONLY__     -ffinite-math-only; clang's -fno-honor-nans
//                              with -fno-honor-infinities. With it, every
//                              one of those 5.3 million calls returned a
//                              sign from the sign-returning form: -1 (clang),
//                              -1, +1 or 0 (GCC). Finite input: no difference.
//     _M_FP_FAST,              MSVC's /fp:fast and /fp:contract. Clang has
//     _M_FP_CONTRACT           the two macros as well, for a Windows target
//                              with the MSVC environment (clang-cl, and
//                              clang++ there): _M_FP_FAST under each
//                              option of the two kinds of refusal below,
//                              given alone, and _M_FP_CONTRACT under every
//                              contraction mode but off. So for that target
//                              those options are stopped by _M_FP_FAST, in
//                              front of the lines that are there for them,
//                              and nothing silences that.
//                              __FINITE_MATH_ONLY__ is tested first, so
//                              that -ffinite-math-only is refused under its
//                              own name there too.
//   Seen, by an error of clang's and not by a macro:
//     reassociation with clang, in every spelling that was tried and that
//     is not __FAST_MATH__: -fassociative-math -fno-signed-zeros
//     -fno-trapping-math; for x86-64, where clang defines nothing for them,
//     also -funsafe-math-optimizations, -ffp-model=fast and -ffast-math with
//     a part of it taken back (-ffast-math -fno-finite-math-only); the
//     pragma "clang fp reassociate(on)" in a file in front of this one; and
//     -Xclang -mreassociate, an option of the compiler proper, which the
//     -fno-fast-math of the project's options does not take back wherever
//     it stands, so that it is refused in front of them too.
//     Wrong signs (66,345 of the 920,000 with the three options). Clang
//     makes "#pragma float_control(except, on)" an error where
//     reassociation, -fno-signed-zeros, -freciprocal-math or -fapprox-func
//     is in force ("is illegal when precise is disabled") and under no
//     other option of the scan, so the lines below have that pragma between
//     a push and a pop, where it changes nothing if it is accepted. An
//     error and not a warning: -w does not silence it, and it is not lost
//     where this file is read as a system header. It cannot tell the other
//     three options from reassociation, so with clang they are refused too,
//     although none of them changes a sign (-fno-signed-zeros: 31 of the
//     920,000 values are a zero of the other sign; GCC shows it by
//     __NO_SIGNED_ZEROS__, which is not refused). Clang 18 and newer were
//     tried. Not for a target where clang ignores the pragma: it says so in
//     a warning, which is switched off below together with the warning for
//     a pragma that a compiler does not know. Apple clang 21 and LLVM
//     clang 22, given the lines of the guard alone, have the error for x86,
//     arm64, RISC-V, PowerPC and SystemZ, and ignore the pragma for 32-bit
//     Arm, WebAssembly, MIPS, LoongArch and SPARC.
//   Seen, by a diagnostic of clang's and not by a macro:
//     clang's -fno-honor-nans alone (the same loss as under
//     __FINITE_MATH_ONLY__) and -fno-honor-infinities alone (no result
//     changed). Clang defines nothing for them, and warns where a NaN or an
//     infinity is tested for under them: the two typedef lines below do
//     that, with the warning made an error. They declare two names for an
//     array type and nothing else; not static_asserts, which the mutation
//     harness defines away in one of its builds. Clang 18 and newer. A
//     warning made an error is still a warning to clang, and it is lost in
//     two ways, the option then unseen: -w on the command line silences it,
//     and clang drops it where this file is read as a system header
//     (included by another file through a directory given with -isystem; an
//     amalgamation or a unity file can do that), unless -Wsystem-headers
//     is given.
//   The messages of these three refusals are clang's own, and name no
//   option. Each line is written through a macro whose name clang prints in
//   a note behind the error (SHEWCHUK_REFUSES_...), and ends in a comment
//   that names the options and says what to do, which clang prints where it
//   shows the source line. Where this file is preprocessed first and
//   compiled afterwards (a compiler cache, a distributed build) clang shows
//   neither the macro nor the comment: only its own message, with the number
//   of the line of this file that has them.
//   NOT seen: no macro, no error and no diagnostic. Only the test suite, run
//   on that build, notices (the value hashes, library.no_fma).
//     Contraction asked behind the project's options: with GCC,
//     -ffp-contract=fast and =on (a clang reads the project's own -Xclang
//     -ffp-contract=off behind them); with clang, -Xclang
//     -ffp-contract=fast (=on and =fast-honor-pragmas there are taken back
//     by pragma_state.h). With a fused multiply-add: other values for
//     41,387 to 140,490 of the 920,000 cases, and wrong signs with GCC
//     (34,293) and with clang for x86-64 (502).
//     Reassociation with clang for a target where it ignores the
//     float_control pragma.
//   NOT an option, and so not taken back by one: the state that a pragma of
//   a file read in front of this code leaves (a file that a flag includes
//   first, -include or /FI; a header of a consumer's own directory, read
//   in the place of one of the standard library's or of the public header;
//   a file earlier in a unity build): contraction, "clang optimize off",
//   "GCC optimize", MSVC's "fp_contract(on)" and "float_control(precise,
//   off)", a rounding direction. Wrong signs. pragma_state.h puts it back
//   or refuses it, behind the guard and again behind every such header.
//   Seen and NOT refused: GCC's -fno-signed-zeros (__NO_SIGNED_ZEROS__),
//   which changes no sign.
//   The options that ask for stricter semantics or for nothing this file
//   uses (-frounding-math, -fno-trapping-math, -fno-math-errno, ...) change
//   no result.
// Do not move arithmetic from this file into a header.
#if defined(__FAST_MATH__)
#error "the predicates are not exact under fast-math style floating-point flags: -ffast-math or -Ofast (__FAST_MATH__ is defined). Take the option away from this file, or put -fno-fast-math -ffp-contract=off behind it"
#elif defined(__ASSOCIATIVE_MATH__) || defined(__RECIPROCAL_MATH__)
#error "the predicates are not exact under fast-math style floating-point flags: -fassociative-math, -freciprocal-math or -funsafe-math-optimizations (__ASSOCIATIVE_MATH__ or __RECIPROCAL_MATH__ is defined). Take the option away from this file, or put -fno-fast-math -ffp-contract=off behind it"
#elif defined(__ARM_FP_FAST)
#error "the predicates are not exact under fast-math style floating-point flags: -funsafe-math-optimizations or -ffp-model=fast (__ARM_FP_FAST is defined). Take the option away from this file, or put -fno-fast-math -ffp-contract=off behind it"
#elif defined(__FINITE_MATH_ONLY__) && (__FINITE_MATH_ONLY__ + 0) != 0
#error "the predicates lose their contract for a NaN or infinite coordinate under -ffinite-math-only (__FINITE_MATH_ONLY__ is not 0). Take the option away from this file, or put -fno-fast-math -ffp-contract=off behind it"
#elif defined(_M_FP_FAST)
#error "the predicates are not exact under fast-math style floating-point flags: /fp:fast, or with clang for a Windows target one of the options that -ffast-math is made of, such as -fno-honor-nans, -fno-signed-zeros or -funsafe-math-optimizations (_M_FP_FAST is defined). Compile this file with /fp:precise or /fp:strict; with clang, take the option away from this file, or put -fno-fast-math -ffp-contract=off behind it"
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunknown-pragmas"
#pragma clang diagnostic ignored "-Wignored-pragmas"
#define SHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS _Pragma("float_control(except, on)")
#pragma float_control(push)
SHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS  // refused: reassociation or another of the unsafe math optimizations is on (-funsafe-math-optimizations, -ffp-model=fast, -fassociative-math with -fno-signed-zeros -fno-trapping-math, -fno-signed-zeros, -freciprocal-math, -fapprox-func, -ffast-math with a part of it taken back). Take the option away from this file, or put -fno-fast-math -ffp-contract=off behind it. That takes back an option of the driver; one given with -Xclang, or a pragma in a file included in front of this one, has to be taken away
#pragma float_control(pop)
#undef SHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS
#if defined(__has_warning)
#if __has_warning("-Wnan-infinity-disabled")
#pragma clang diagnostic error "-Wnan-infinity-disabled"
#define SHEWCHUK_REFUSES_FNO_HONOR_NANS __builtin_isnan(__builtin_nan(""))
#define SHEWCHUK_REFUSES_FNO_HONOR_INFINITIES __builtin_isinf(__builtin_inf())
typedef char shewchuk_refuses_fno_honor_nans[SHEWCHUK_REFUSES_FNO_HONOR_NANS ? 1 : -1];  // refused: the compiler may assume that no value is a NaN (-fno-honor-nans, or -ffinite-math-only with -fhonor-infinities behind it). Take the option away from this file, or put -fno-fast-math behind it. That takes back an option of the driver; -Xclang -menable-no-nans, or a pragma in a file included in front of this one, has to be taken away
typedef char shewchuk_refuses_fno_honor_infinities[SHEWCHUK_REFUSES_FNO_HONOR_INFINITIES ? 1 : -1];  // refused: the compiler may assume that no value is an infinity (-fno-honor-infinities, or -ffinite-math-only with -fhonor-nans behind it). Take the option away from this file, or put -fno-fast-math behind it. That takes back an option of the driver; -Xclang -menable-no-infs, or a pragma in a file included in front of this one, has to be taken away
#undef SHEWCHUK_REFUSES_FNO_HONOR_NANS
#undef SHEWCHUK_REFUSES_FNO_HONOR_INFINITIES
#endif
#endif
#pragma clang diagnostic pop
#endif
#if defined(_M_FP_CONTRACT)
#error "the predicates are not exact when the compiler may contract a*b+c: /fp:contract, or with clang for a Windows target every contraction mode but -ffp-contract=off, its default among them (_M_FP_CONTRACT is defined). Compile this file without /fp:contract; with clang, with -ffp-contract=off"
#endif
#include "pragma_state.h"
#include <cfloat>
#if FLT_RADIX != 2 || DBL_MANT_DIG != 53
#error "the predicates are only validated for IEEE 754 binary64 doubles"
#endif
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
#error "the predicates need double arithmetic without extended precision"
#endif

#include <cmath>

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only build: the integer stage records the tier that decides a call.
#define SHEWCHUK_INTEGER_STAGE_TEST_HOOKS
#endif

#include "constants.h"
#include "filter_guard.h"
#include "integer_stage.h"

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only build: different symbol names, stage recording, exported
// expansion routines. See test_hooks.h.
#include "test_hooks.h"
#define shewchuk_orient2d shewchuk_hooked_orient2d
#define shewchuk_orient3d shewchuk_hooked_orient3d
#define shewchuk_incircle shewchuk_hooked_incircle
#define shewchuk_insphere shewchuk_hooked_insphere
#define shewchuk_orient2d_sign shewchuk_hooked_orient2d_sign
#define shewchuk_orient3d_sign shewchuk_hooked_orient3d_sign
#define shewchuk_incircle_sign shewchuk_hooked_incircle_sign
#define shewchuk_insphere_sign shewchuk_hooked_insphere_sign
// The test-only build does not include the public header.
#define SHEWCHUK_SIGN_NOT_FINITE 2
extern "C" {
int shewchuk_hooked_orient2d_sign(const double *pa, const double *pb, const double *pc);
int shewchuk_hooked_orient3d_sign(const double *pa, const double *pb, const double *pc,
                                  const double *pd);
int shewchuk_hooked_incircle_sign(const double *pa, const double *pb, const double *pc,
                                  const double *pd);
int shewchuk_hooked_insphere_sign(const double *pa, const double *pb, const double *pc,
                                  const double *pd, const double *pe);
}
int shewchuk_hooked_last_stage = -1;
int shewchuk_hooked_last_path = -1;
int shewchuk_hooked_last_integer_tier = -1;
#define SHEWCHUK_STAGE_HIT(stage) (shewchuk_hooked_last_stage = (stage))
#define SHEWCHUK_PATH_HIT(path) (shewchuk_hooked_last_path = (path))
// The integer stage decided: record the stage and the tier.
#define SHEWCHUK_INTEGER_STAGE_HIT()                 \
  (shewchuk_hooked_last_stage = SHEWCHUK_STAGE_I,    \
   shewchuk_hooked_last_integer_tier = shewchuk::detail::integer_stage::last_tier)
// A floating-point filter was evaluated: record the estimate of the
// determinant and the error bound it is about to be compared with, whether
// or not the filter then certifies.
int shewchuk_hooked_filters_evaluated = 0;
double shewchuk_hooked_filter_estimate[SHEWCHUK_NUM_FILTER_STAGES];
double shewchuk_hooked_filter_bound[SHEWCHUK_NUM_FILTER_STAGES];
#define SHEWCHUK_FILTER_HIT(stage, estimate, bound)         \
  (shewchuk_hooked_filter_estimate[stage] = (estimate),     \
   shewchuk_hooked_filter_bound[stage] = (bound),           \
   shewchuk_hooked_filters_evaluated |= 1 << (stage))
// The force-stage switch of orient2d. Stands in front of a `return` by which
// a stage decides a call: the stage is recorded as certifying, and the
// `return` is skipped, so that the call goes on to what follows the stage,
// if the test has set the stage's bit in shewchuk_hooked_orient2d_pass_on.
int shewchuk_hooked_stages_certified = 0;
int shewchuk_hooked_orient2d_pass_on = 0;
#define SHEWCHUK_UNLESS_PASSED_ON(stage)                    \
  if ((shewchuk_hooked_stages_certified |= 1 << (stage)),   \
      !(shewchuk_hooked_orient2d_pass_on & (1 << (stage))))
// The force-stage switch of orient3d, incircle and insphere
// (shewchuk_hooked_pass_on): the same in front of a `return` of theirs. The
// first filter of the three decides in an `if` with two ways out (its guard
// holds, or does not), and a call that it passes on must take neither, so
// there the switch is a part of the condition of that `if`:
// SHEWCHUK_AND_NOT_HANDED_ON() stands behind the comparison of the filter.
int shewchuk_hooked_pass_on = 0;
#define SHEWCHUK_UNLESS_HANDED_ON(stage)                    \
  if ((shewchuk_hooked_stages_certified |= 1 << (stage)),   \
      !(shewchuk_hooked_pass_on & (1 << (stage))))
#define SHEWCHUK_AND_NOT_HANDED_ON(stage)                   \
  && ((shewchuk_hooked_stages_certified |= 1 << (stage)),   \
      !(shewchuk_hooked_pass_on & (1 << (stage))))
// The lengths of the expansions against the capacities of their arrays:
// recorded_length(), behind the expansion routines, fills these.
int shewchuk_hooked_expansion_slots = 0;
int shewchuk_hooked_expansion_capacity[SHEWCHUK_MAX_EXPANSION_SLOTS];
int shewchuk_hooked_expansion_length[SHEWCHUK_MAX_EXPANSION_SLOTS];
// Stage B of orient3d, incircle or insphere has its expansion: keep the
// components that its estimate adds up.
int shewchuk_hooked_stage_b_length = 0;
double shewchuk_hooked_stage_b_expansion[SHEWCHUK_MAX_STAGE_B_COMPONENTS];
#define SHEWCHUK_STAGE_B_EXPANSION_HIT(length, expansion)                     \
  (shewchuk_hooked_stage_b_length = (length),                                 \
   (void)std::memcpy(shewchuk_hooked_stage_b_expansion, (expansion),          \
                     sizeof(double) * static_cast<std::size_t>(               \
                                          (length) < SHEWCHUK_MAX_STAGE_B_COMPONENTS \
                                              ? (length)                      \
                                              : SHEWCHUK_MAX_STAGE_B_COMPONENTS)))
// Stage D of orient2d has one of its seven expansions (the operands and the
// results of its three sums): keep the components.
int shewchuk_hooked_stage_d_kept = 0;
int shewchuk_hooked_stage_d_length[SHEWCHUK_STAGE_D_EXPANSIONS];
double shewchuk_hooked_stage_d_expansion[SHEWCHUK_STAGE_D_EXPANSIONS]
                                        [SHEWCHUK_MAX_STAGE_D_COMPONENTS];
#define SHEWCHUK_STAGE_D_EXPANSION_HIT(which, length, expansion)              \
  (shewchuk_hooked_stage_d_kept |= 1 << (which),                              \
   shewchuk_hooked_stage_d_length[which] = (length),                          \
   (void)std::memcpy(shewchuk_hooked_stage_d_expansion[which], (expansion),   \
                     sizeof(double) * static_cast<std::size_t>(               \
                                          (length) < SHEWCHUK_MAX_STAGE_D_COMPONENTS \
                                              ? (length)                      \
                                              : SHEWCHUK_MAX_STAGE_D_COMPONENTS)))
#else
#include "shewchuk/predicates.h"
#define SHEWCHUK_STAGE_HIT(stage) ((void)0)
#define SHEWCHUK_PATH_HIT(path) ((void)0)
#define SHEWCHUK_INTEGER_STAGE_HIT() ((void)0)
#define SHEWCHUK_FILTER_HIT(stage, estimate, bound) ((void)0)
#define SHEWCHUK_STAGE_B_EXPANSION_HIT(length, expansion) ((void)0)
#define SHEWCHUK_STAGE_D_EXPANSION_HIT(which, length, expansion) ((void)0)
// Nothing: the `return` that follows is unconditional.
#define SHEWCHUK_UNLESS_PASSED_ON(stage)
#define SHEWCHUK_UNLESS_HANDED_ON(stage)
// Nothing: the condition it stands in is the comparison of the filter.
#define SHEWCHUK_AND_NOT_HANDED_ON(stage)
#endif
#include "pragma_state.h"  // again: behind the public header, which is found on the include path, where a directory of a consuming project stands in front of the project's own
// The first filter of a predicate decides almost every call, so it should be
// a small function: no saved registers, no large stack frame, a tail call to
// what follows when the filter fails. The functions behind the filter have
// internal linkage and one caller each, so clang inlines them unless told not
// to, and the predicate then sets up the adaptive stages' stack frame (saved
// registers, a stack probe, a stack-protector check) on every call, including
// the calls the filter decides. Code generation only: the arithmetic is the
// same either way.
//
// The functions the first filters call are all marked: orient2dadapt(),
// *_after_filter() and *_guard_failed(). (insphere_after_filter() used not
// to be: with clang the first filter of insphere was faster with the
// adaptive stages inlined behind it, because the compiler then happened to
// pair some of its operations into two-lane instructions. That filter is now
// written on pairs, see "The first filters on pairs" below, and what it
// costs no longer depends on what stands behind it.)
//
// One level down it is the same story: *_after_filter() asks the integer
// stage, which decides nearly every call that gets there, and only then
// calls the adaptive stages of 1996, whose arrays are 3 KB to 32 KB. So
// orient3dadapt(), incircleadapt() and insphereadapt() are marked as well,
// and the *_wide_tier() functions they end in, so that each of them ends in
// a jump.
#if defined(__GNUC__) || defined(__clang__)
#define SHEWCHUK_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define SHEWCHUK_NOINLINE __declspec(noinline)
#else
#define SHEWCHUK_NOINLINE
#endif

// Code generation only, for arm64: the operations of the estimate stand in
// front of the operations of the error bound. A first filter returns its
// estimate `det` and only compares the bound, so a caller that waits for
// the result waits for the estimate alone; the processor starts the oldest
// operation that is ready, and an operation of the bound that stands in
// front of one of the estimate takes its place in a floating-point unit.
// GCC arranges the instructions of a block by its own model of the processor
// and puts operations of the bound between those of the estimate; it moves
// nothing across a volatile assembler statement, also an empty one.
// Measured with GCC 16 on an Apple M4 (docs/benchmarking.md, "From arguments
// to result"): a call takes fewer cycles from its arguments to its result
// with it, and as many when calls overlap. clang keeps the order of the
// source by itself: for orient3d and incircle its arm64 code is the same
// with and without the statement, and for the two-lane insphere, where it
// is not, the two were timed and do not differ. No instruction is emitted,
// and no value changes.
//
// Only for arm64, because only that was measured: no machine of this
// project measures the time from arguments to result on x86-64.
#if (defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__)
#define SHEWCHUK_ESTIMATE_COMES_FIRST() __asm__ volatile("")
#else
#define SHEWCHUK_ESTIMATE_COMES_FIRST() ((void)0)
#endif

// shewchuk_orient2d() starts on a 64-byte boundary, wherever the linker puts
// this object. Without that, what a call costs depends on the link: the Apple
// M4 takes in the instructions of a call in runs, one run per cycle. A run
// is at most 16 consecutive instructions (64 bytes), or 15 if it starts 4
// bytes past a multiple of 8, and it ends at a taken branch and at every
// address that is a multiple of 4096. The first test of orient2d is 27 or
// 28 instructions: two runs wherever it starts, and with the two of a
// caller's loop that is the four cycles a call takes. A 4 KiB boundary
// inside the test makes it three runs, and the call takes five cycles
// instead of four, unless the boundary happens to cut it into two parts of
// at most 16 instructions. Behind an entry on a 64-byte boundary a 4 KiB
// boundary can only stand where a run ends anyway. Measured with
// tools/placement_scan.py (docs/benchmarking.md, "Link placement");
// tests/test_entry_alignment.cpp checks the address. Code placement only:
// no instruction of any function changes.
//
// Only this function: the first filters of the other three predicates take
// the same number of cycles wherever a 4 KiB boundary cuts them (measured),
// and every function aligned in the middle of this object moves the code
// behind it relative to the code in front of it, which changes what the slow
// stages cost by a percent or two in either direction (measured as well).
// The attribute places this function and nothing else: not the copy of the
// test in shewchuk_orient2d_sign() (which clang aligns for a reason of its
// own, SHEWCHUK_ALIGNED_SIGN), and not a copy that a link-time
// optimizer inlines into a caller. MSVC has no such attribute; there the
// entry stays where it is put.
#if defined(__GNUC__) || defined(__clang__)
#define SHEWCHUK_ALIGNED_ENTRY __attribute__((aligned(64)))
#else
#define SHEWCHUK_ALIGNED_ENTRY
#endif

namespace {

using shewchuk::detail::ccwerrboundA;
using shewchuk::detail::ccwerrboundB;
using shewchuk::detail::ccwerrboundC;
using shewchuk::detail::iccerrboundA;
using shewchuk::detail::iccerrboundB;
using shewchuk::detail::iccerrboundC;
using shewchuk::detail::isperrboundA;
using shewchuk::detail::isperrboundB;
using shewchuk::detail::isperrboundC;
using shewchuk::detail::o3derrboundA;
using shewchuk::detail::o3derrboundB;
using shewchuk::detail::o3derrboundC;
using shewchuk::detail::resulterrbound;
using shewchuk::detail::splitter;

namespace guard = shewchuk::detail::guard;
namespace integer_stage = shewchuk::detail::integer_stage;

// What every predicate returns if a coordinate is an infinity or a NaN: a
// quiet NaN. (Made from its bits: std::numeric_limits would add symbols to an
// unoptimized library.)
inline double not_a_number() noexcept
{
  const guard::bits64 bits = 0x7ff8000000000000ull;
  double value;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// The domain of the floating-point stages admits coordinates whose lowest set
// bit is as low as 2^(floating_point_min_grid / degree). Its proof
// (docs/proofs/input-domain.md, section 5) needs every product of an
// error-bound constant and a value on the grid 2^floating_point_min_grid to be
// a multiple of the smallest subnormal number, i.e. every constant to be a
// multiple of 2^-error_constant_grid.
constexpr bool is_integer_below_2_to_112(double x) noexcept
{
  // x = high * 2^60 + low with high an integer below 2^52; x is an integer
  // exactly if low is one. Both conversions are in range and exact.
  const double high = static_cast<double>(static_cast<long long>(x * 0x1p-60));
  const double low = x - high * 0x1p60;
  return x >= 0.0 && x < 0x1p112 && low == static_cast<double>(static_cast<long long>(low));
}
constexpr bool on_error_constant_grid(double constant) noexcept
{
  // 2^160, written as a product because the grid is a named constant.
  static_assert(shewchuk::detail::integer_stage::error_constant_grid == 160);
  return is_integer_below_2_to_112(constant * 0x1p160);
}
static_assert(on_error_constant_grid(resulterrbound));
static_assert(on_error_constant_grid(ccwerrboundA) && on_error_constant_grid(ccwerrboundB) &&
              on_error_constant_grid(ccwerrboundC));
static_assert(on_error_constant_grid(o3derrboundA) && on_error_constant_grid(o3derrboundB) &&
              on_error_constant_grid(o3derrboundC));
static_assert(on_error_constant_grid(iccerrboundA) && on_error_constant_grid(iccerrboundB) &&
              on_error_constant_grid(iccerrboundC));
static_assert(on_error_constant_grid(isperrboundA) && on_error_constant_grid(isperrboundB) &&
              on_error_constant_grid(isperrboundC));
// The check has teeth: a constant with a bit below the grid fails it.
static_assert(!on_error_constant_grid(isperrboundC * 0x1p-12));
// The guards rely on every first-filter constant being below 2^-48, so that
// errbound <= permanent / 2^48 (and, for orient2d, detsum >= 2^51 errbound).
static_assert(ccwerrboundA < 0x1p-51 && o3derrboundA < 0x1p-48 && iccerrboundA < 0x1p-48 &&
              isperrboundA < 0x1p-48);
static_assert(ccwerrboundC > 0x1p-104);
#endif

#ifdef SHEWCHUK_PREDICATES_LOOSENED_BOUNDS
// NEGATIVE CONTROL of the filter-soundness test (tests/CMakeLists.txt,
// negative_control.filter_soundness). A second test-only build in which the
// error-bound constant of every filter that test checks is too small: its
// leading factor (the 3, 2 and 9 of orient2d, the 7, 3 and 26 of orient3d,
// the 10, 4 and 44 of incircle and the 16, 5 and 71 of insphere in
// constants.h) is replaced by the value of
// SHEWCHUK_PREDICATES_LOOSENED_<constant>. The test must notice each of the
// twelve.
#ifndef SHEWCHUK_PREDICATES_TEST_HOOKS
#error "a loosened error bound is for a test-only build"
#endif
namespace loosened {
using shewchuk::detail::epsilon;
constexpr double ccwerrboundA = (SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDA + 16.0 * epsilon) * epsilon;
constexpr double ccwerrboundB = (SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDB + 12.0 * epsilon) * epsilon;
constexpr double ccwerrboundC =
    (SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDC + 64.0 * epsilon) * epsilon * epsilon;
constexpr double o3derrboundA = (SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDA + 56.0 * epsilon) * epsilon;
constexpr double iccerrboundA = (SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDA + 96.0 * epsilon) * epsilon;
constexpr double isperrboundA = (SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDA + 224.0 * epsilon) * epsilon;
constexpr double o3derrboundB = (SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDB + 28.0 * epsilon) * epsilon;
constexpr double o3derrboundC =
    (SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDC + 288.0 * epsilon) * epsilon * epsilon;
constexpr double iccerrboundB = (SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDB + 48.0 * epsilon) * epsilon;
constexpr double iccerrboundC =
    (SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDC + 576.0 * epsilon) * epsilon * epsilon;
constexpr double isperrboundB = (SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDB + 72.0 * epsilon) * epsilon;
constexpr double isperrboundC =
    (SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDC + 1408.0 * epsilon) * epsilon * epsilon;
// Too small, each of them, and still of the size of the constant it replaces
// (stage C of orient3d, incircle and insphere: more than an eighth of it. The
// inputs that the test has for those three need less than a third of their
// bounds).
static_assert(ccwerrboundA < shewchuk::detail::ccwerrboundA &&
              ccwerrboundA > 0.5 * shewchuk::detail::ccwerrboundA);
static_assert(ccwerrboundB < shewchuk::detail::ccwerrboundB &&
              ccwerrboundB > 0.5 * shewchuk::detail::ccwerrboundB);
static_assert(ccwerrboundC < shewchuk::detail::ccwerrboundC &&
              ccwerrboundC > 0.5 * shewchuk::detail::ccwerrboundC);
static_assert(o3derrboundA < shewchuk::detail::o3derrboundA &&
              o3derrboundA > 0.5 * shewchuk::detail::o3derrboundA);
static_assert(iccerrboundA < shewchuk::detail::iccerrboundA &&
              iccerrboundA > 0.5 * shewchuk::detail::iccerrboundA);
static_assert(isperrboundA < shewchuk::detail::isperrboundA &&
              isperrboundA > 0.5 * shewchuk::detail::isperrboundA);
static_assert(o3derrboundB < shewchuk::detail::o3derrboundB &&
              o3derrboundB > 0.5 * shewchuk::detail::o3derrboundB);
static_assert(o3derrboundC < shewchuk::detail::o3derrboundC &&
              o3derrboundC > 0.125 * shewchuk::detail::o3derrboundC);
static_assert(iccerrboundB < shewchuk::detail::iccerrboundB &&
              iccerrboundB > 0.5 * shewchuk::detail::iccerrboundB);
static_assert(iccerrboundC < shewchuk::detail::iccerrboundC &&
              iccerrboundC > 0.125 * shewchuk::detail::iccerrboundC);
static_assert(isperrboundB < shewchuk::detail::isperrboundB &&
              isperrboundB > 0.5 * shewchuk::detail::isperrboundB);
static_assert(isperrboundC < shewchuk::detail::isperrboundC &&
              isperrboundC > 0.125 * shewchuk::detail::isperrboundC);
}  // namespace loosened
#define ccwerrboundA loosened::ccwerrboundA
#define ccwerrboundB loosened::ccwerrboundB
#define ccwerrboundC loosened::ccwerrboundC
#define o3derrboundA loosened::o3derrboundA
#define iccerrboundA loosened::iccerrboundA
#define isperrboundA loosened::isperrboundA
#define o3derrboundB loosened::o3derrboundB
#define o3derrboundC loosened::o3derrboundC
#define iccerrboundB loosened::iccerrboundB
#define iccerrboundC loosened::iccerrboundC
#define isperrboundB loosened::isperrboundB
#define isperrboundC loosened::isperrboundC
#endif

// ---------------------------------------------------------------------------
// The arithmetic macros of predicates.c (lines 145-306) that the stages here
// use, unchanged except for REAL -> double. They stay macros in this port so
// that the operation sequence is textually the original's. Each needs certain
// locals (bvirt, c, abig, _i, ...) declared by the calling function, as in
// 1996. (Square, Two_One_Sum, Two_Two_Sum and Two_One_Product went with
// stage D of orient3d, incircle and insphere, their only users.)
// ---------------------------------------------------------------------------

#define Absolute(a)  ((a) >= 0.0 ? (a) : -(a))

#define Fast_Two_Sum_Tail(a, b, x, y) \
  bvirt = x - a; \
  y = b - bvirt

#define Fast_Two_Sum(a, b, x, y) \
  x = (double) (a + b); \
  Fast_Two_Sum_Tail(a, b, x, y)

#define Two_Sum_Tail(a, b, x, y) \
  bvirt = (double) (x - a); \
  avirt = x - bvirt; \
  bround = b - bvirt; \
  around = a - avirt; \
  y = around + bround

#define Two_Sum(a, b, x, y) \
  x = (double) (a + b); \
  Two_Sum_Tail(a, b, x, y)

#define Two_Diff_Tail(a, b, x, y) \
  bvirt = (double) (a - x); \
  avirt = x + bvirt; \
  bround = bvirt - b; \
  around = a - avirt; \
  y = around + bround

#define Two_Diff(a, b, x, y) \
  x = (double) (a - b); \
  Two_Diff_Tail(a, b, x, y)

#define Split(a, ahi, alo) \
  c = (double) (splitter * a); \
  abig = (double) (c - a); \
  ahi = c - abig; \
  alo = a - ahi

#define Two_Product_Tail(a, b, x, y) \
  Split(a, ahi, alo); \
  Split(b, bhi, blo); \
  err1 = x - (ahi * bhi); \
  err2 = err1 - (alo * bhi); \
  err3 = err2 - (ahi * blo); \
  y = (alo * blo) - err3

#define Two_Product(a, b, x, y) \
  x = (double) (a * b); \
  Two_Product_Tail(a, b, x, y)

#define Two_Product_Presplit(a, b, bhi, blo, x, y) \
  x = (double) (a * b); \
  Split(a, ahi, alo); \
  err1 = x - (ahi * bhi); \
  err2 = err1 - (alo * bhi); \
  err3 = err2 - (ahi * blo); \
  y = (alo * blo) - err3

#define Two_One_Diff(a1, a0, b, x2, x1, x0) \
  Two_Diff(a0, b , _i, x0); \
  Two_Sum( a1, _i, x2, x1)

#define Two_Two_Diff(a1, a0, b1, b0, x3, x2, x1, x0) \
  Two_One_Diff(a1, a0, b0, _j, _0, x0); \
  Two_One_Diff(_j, _0, b1, x3, x2, x1)

// ---------------------------------------------------------------------------
// Expansion arithmetic
// ---------------------------------------------------------------------------

/* predicates.c lines 1020-1092: fast_expansion_sum_zeroelim() */
/* h cannot be e or f. */
//
// The one deliberate difference from the original in this file. The original
// advances with `enow = e[++eindex];` (and the same for f) at eight places.
// When that consumes the last component of e it loads e[elen], one element
// past the end of the array: undefined behavior, and reported by
// AddressSanitizer (predicates.c line 1061 and its seven siblings). The
// loaded value is never used: every later use of enow is guarded by
// `eindex < elen`.
//
// Here the index still advances at the same place, but the load only happens
// if the new index is in range:  if (++eindex < elen) enow = e[eindex];
// Invariant (the same as the original's, minus the stray load): whenever
// eindex < elen, enow == e[eindex], and likewise for f. Past the end enow
// keeps its previous value, which is never read: the merge comparison
// `(fnow > enow) == (fnow > -enow)` is evaluated only for the initial e[0],
// f[0] and under `(eindex < elen) && (findex < flen)`, and the two tail loops
// read enow / fnow only under their own index test. No floating-point
// operation is added, removed or reordered, and the loads keep their position
// relative to the stores to h.
int fast_expansion_sum_zeroelim(int elen, const double *e, int flen,
                                const double *f, double *h)
{
  double Q;
  double Qnew;
  double hh;
  double bvirt;
  double avirt, bround, around;
  int eindex, findex, hindex;
  double enow, fnow;

  enow = e[0];
  fnow = f[0];
  eindex = findex = 0;
  if ((fnow > enow) == (fnow > -enow)) {
    Q = enow;
    if (++eindex < elen) enow = e[eindex];
  } else {
    Q = fnow;
    if (++findex < flen) fnow = f[findex];
  }
  hindex = 0;
  if ((eindex < elen) && (findex < flen)) {
    if ((fnow > enow) == (fnow > -enow)) {
      Fast_Two_Sum(enow, Q, Qnew, hh);
      if (++eindex < elen) enow = e[eindex];
    } else {
      Fast_Two_Sum(fnow, Q, Qnew, hh);
      if (++findex < flen) fnow = f[findex];
    }
    Q = Qnew;
    if (hh != 0.0) {
      h[hindex++] = hh;
    }
    while ((eindex < elen) && (findex < flen)) {
      if ((fnow > enow) == (fnow > -enow)) {
        Two_Sum(Q, enow, Qnew, hh);
        if (++eindex < elen) enow = e[eindex];
      } else {
        Two_Sum(Q, fnow, Qnew, hh);
        if (++findex < flen) fnow = f[findex];
      }
      Q = Qnew;
      if (hh != 0.0) {
        h[hindex++] = hh;
      }
    }
  }
  while (eindex < elen) {
    Two_Sum(Q, enow, Qnew, hh);
    if (++eindex < elen) enow = e[eindex];
    Q = Qnew;
    if (hh != 0.0) {
      h[hindex++] = hh;
    }
  }
  while (findex < flen) {
    Two_Sum(Q, fnow, Qnew, hh);
    if (++findex < flen) fnow = f[findex];
    Q = Qnew;
    if (hh != 0.0) {
      h[hindex++] = hh;
    }
  }
  if ((Q != 0.0) || (hindex == 0)) {
    h[hindex++] = Q;
  }
  return hindex;
}

/* predicates.c lines 1292-1333: scale_expansion_zeroelim() */
/* e and h cannot be the same. */
int scale_expansion_zeroelim(int elen, const double *e, double b, double *h)
{
  double Q, sum;
  double hh;
  double product1;
  double product0;
  int eindex, hindex;
  double enow;
  double bvirt;
  double avirt, bround, around;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;

  Split(b, bhi, blo);
  Two_Product_Presplit(e[0], b, bhi, blo, Q, hh);
  hindex = 0;
  if (hh != 0) {
    h[hindex++] = hh;
  }
  for (eindex = 1; eindex < elen; eindex++) {
    enow = e[eindex];
    Two_Product_Presplit(enow, b, bhi, blo, product1, product0);
    Two_Sum(Q, product0, sum, hh);
    if (hh != 0) {
      h[hindex++] = hh;
    }
    Fast_Two_Sum(product1, sum, Q, hh);
    if (hh != 0) {
      h[hindex++] = hh;
    }
  }
  if ((Q != 0.0) || (hindex == 0)) {
    h[hindex++] = Q;
  }
  return hindex;
}

/* predicates.c lines 1392-1404: estimate() */
double estimate(int elen, const double *e)
{
  double Q;
  int eindex;

  Q = e[0];
  for (eindex = 1; eindex < elen; eindex++) {
    Q += e[eindex];
  }
  return Q;
}

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only: the lengths of the expansions against the capacities of their
// arrays (test_hooks.h). From here to the exports at the end of this file,
// a call of one of the two routines that fill an array is that call
// followed by a record of the capacity of the array and of the number of
// components that were written. (A function-like macro with the name of the
// function: inside its own replacement the name is the function's.) So the
// text of the predicates stays the text of 1996, and every array of every
// stage is recorded, without a line per array. capacity_of() takes an array
// and nothing else: a pointer in the place of `h` does not compile.
template <int N>
constexpr int capacity_of(const double (&)[N]) noexcept
{
  return N;
}
int recorded_length(int capacity, int length) noexcept
{
  int slot = 0;
  while (slot < shewchuk_hooked_expansion_slots &&
         shewchuk_hooked_expansion_capacity[slot] != capacity) {
    slot++;
  }
  if (slot == shewchuk_hooked_expansion_slots) {
    if (slot == SHEWCHUK_MAX_EXPANSION_SLOTS) return length;
    shewchuk_hooked_expansion_slots++;
    shewchuk_hooked_expansion_capacity[slot] = capacity;
    shewchuk_hooked_expansion_length[slot] = 0;
  }
  if (length > shewchuk_hooked_expansion_length[slot]) {
    shewchuk_hooked_expansion_length[slot] = length;
  }
  return length;
}
#define fast_expansion_sum_zeroelim(elen, e, flen, f, h) \
  recorded_length(capacity_of(h), fast_expansion_sum_zeroelim(elen, e, flen, f, h))
#define scale_expansion_zeroelim(elen, e, b, h) \
  recorded_length(capacity_of(h), scale_expansion_zeroelim(elen, e, b, h))
#endif

// ---------------------------------------------------------------------------
// Pairs of doubles. Code generation only.
//
// Stages B and C of orient2d do the same operations on the operands of the
// left and of the right product. Written with scalars, how those are paired
// into two-lane instructions is the compiler's choice, and that choice
// decides what the stages cost (measured: up to 9% between two versions of
// one compiler, and no pairing at all with another). With the compiler's
// generic two-lane vector type the pairing is in the source. Each lane of
// +, - and * is the correctly rounded binary64 operation, as for a double,
// and the flags that forbid contraction apply to it, so every value is the
// one the scalar code computes.
//
// The scalar code remains, for compilers without that type, and it is what
// the build without compiler extensions (SHEWCHUK_INTEGER_STAGE_PORTABLE)
// compiles, so that the tests compare the two on every platform.
// ---------------------------------------------------------------------------
#if defined(__GNUC__) && !defined(SHEWCHUK_INTEGER_STAGE_PORTABLE)
#define SHEWCHUK_PREDICATES_PAIRS 1
typedef double Pair __attribute__((vector_size(16)));
static_assert(sizeof(Pair) == 2 * sizeof(double));

// (p[0], p[1])
inline Pair load_pair(const double *p) noexcept
{
  Pair pair;
  std::memcpy(&pair, p, sizeof pair);
  return pair;
}
// (x, y) -> (y, x)
inline Pair swap_pair(Pair pair) noexcept
{
  const Pair swapped = {pair[1], pair[0]};
  return swapped;
}
#endif

// ---------------------------------------------------------------------------
// The first filters on pairs. Code generation only.
//
// The first filter of insphere is 127 floating-point operations in scalar
// code, and the four floating-point units of a processor like the Apple M4
// decide what it costs: a quarter of a cycle per operation. Its operations
// come in fours, one for each of the points a, b, c, d (each taken relative
// to e), so two of every four fit the two lanes of one instruction. Left to
// the compiler, that pairing depends on what else is in the function (clang
// paired some of it, and only with the adaptive stages inlined behind the
// filter; GCC none). Here it is in the source.
//
// Every lane of every +, - and * below is the operation the scalar code
// performs, on the same operands (the operands of + and * possibly
// exchanged), in the same order, so the estimate `det` and the `permanent`
// are bit for bit the scalar code's; the comments name the scalar variables
// lane by lane. No lane computes a value the scalar code does not compute.
// The flags that forbid contraction apply to the lanes as to scalars
// (library.no_fma reads the object code). Rearranging lanes and taking an
// absolute value are exact.
//
// Which form is compiled:
//   two lanes  where the compiler has the vector type AND the target has
//              two-lane instructions for it: GCC and clang for arm64 and for
//              x86 with SSE2;
//   scalar     everywhere else (MSVC; other targets; the build without
//              compiler extensions).
// SHEWCHUK_PREDICATES_OTHER_FIRST_FILTER_FORM (for tests and measurements
// only) selects the form that this target does not get, so that the tests
// compare the two on every platform, estimate for estimate and bound for
// bound (library.first_filter_forms), and a benchmark can time one against
// the other. Where the compiler has no vector type, the two-lane form is
// then compiled with a struct of two doubles in its place: the same source,
// lane by lane in scalar operations.
// ---------------------------------------------------------------------------
#if defined(SHEWCHUK_PREDICATES_PAIRS) && (defined(__aarch64__) || defined(__SSE2__))
#define SHEWCHUK_FIRST_FILTER_DEFAULT_ON_PAIRS 1
#else
#define SHEWCHUK_FIRST_FILTER_DEFAULT_ON_PAIRS 0
#endif
#ifdef SHEWCHUK_PREDICATES_OTHER_FIRST_FILTER_FORM
#define SHEWCHUK_FIRST_FILTER_ON_PAIRS (!SHEWCHUK_FIRST_FILTER_DEFAULT_ON_PAIRS)
#else
#define SHEWCHUK_FIRST_FILTER_ON_PAIRS SHEWCHUK_FIRST_FILTER_DEFAULT_ON_PAIRS
#endif

#if SHEWCHUK_FIRST_FILTER_ON_PAIRS
#ifdef SHEWCHUK_PREDICATES_PAIRS
#define SHEWCHUK_FIRST_FILTER_FORM 1  // two lanes of the compiler's vector type
typedef Pair Lanes;
typedef long long LaneBits __attribute__((vector_size(16)));
// (|x|, |y|): the sign bits cleared, which is what fabs() does.
inline Lanes absolute(Lanes lanes) noexcept
{
  const LaneBits magnitude = {0x7fffffffffffffffLL, 0x7fffffffffffffffLL};
  return (Lanes)((LaneBits)lanes & magnitude);
}
#else
#define SHEWCHUK_FIRST_FILTER_FORM 2  // the same source on a struct of two doubles
struct Lanes {
  double lane[2];
  double operator[](int index) const noexcept { return lane[index]; }
};
inline Lanes operator+(Lanes p, Lanes q) noexcept { return {{p[0] + q[0], p[1] + q[1]}}; }
inline Lanes operator-(Lanes p, Lanes q) noexcept { return {{p[0] - q[0], p[1] - q[1]}}; }
inline Lanes operator*(Lanes p, Lanes q) noexcept { return {{p[0] * q[0], p[1] * q[1]}}; }
inline Lanes absolute(Lanes lanes) noexcept
{
  return {{std::fabs(lanes[0]), std::fabs(lanes[1])}};
}
#endif

// (x, y)
inline Lanes lanes_of(double x, double y) noexcept
{
  const Lanes lanes = {x, y};
  return lanes;
}
// (p[0], p[1]): the x and the y coordinate of a point.
inline Lanes load_xy(const double *p) noexcept
{
  Lanes lanes;
  std::memcpy(&lanes, p, sizeof lanes);
  return lanes;
}
// Lanes of two pairs: (p[0], q[0]), (p[1], q[1]) and (p[1], q[0]).
inline Lanes low_low(Lanes p, Lanes q) noexcept { return lanes_of(p[0], q[0]); }
inline Lanes high_high(Lanes p, Lanes q) noexcept { return lanes_of(p[1], q[1]); }
inline Lanes high_low(Lanes p, Lanes q) noexcept { return lanes_of(p[1], q[0]); }
static_assert(sizeof(Lanes) == 2 * sizeof(double));

// Code generation only, for clang: keeps a double in a scalar floating-point
// register at this place. Without it clang pairs the scalar operations that
// follow into two-lane operations again, with lanes moved in and out and
// lanes that hold sums the source does not contain (measured: one and a half
// cycles more on the way to the estimate). GCC pairs nothing here, and with
// the statement it copies a register for it.
#if defined(__clang__) && defined(SHEWCHUK_PREDICATES_PAIRS) && defined(__aarch64__)
#define SHEWCHUK_KEEP_SCALAR(value) __asm__("" : "+w"(value))
#elif defined(__clang__) && defined(SHEWCHUK_PREDICATES_PAIRS) && defined(__SSE2__)
#define SHEWCHUK_KEEP_SCALAR(value) __asm__("" : "+x"(value))
#else
#define SHEWCHUK_KEEP_SCALAR(value) ((void)0)
#endif
#else
#define SHEWCHUK_FIRST_FILTER_FORM 0  // scalar
#endif

// ---------------------------------------------------------------------------
// orient2d
// ---------------------------------------------------------------------------

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// The exact sign of orient2d from the integer stage alone, for the calls on
// which no floating-point stage may be used. Never refuses a finite input.
// Takes the coordinates by value, for the reason given at orient2dadapt().
SHEWCHUK_NOINLINE double orient2d_exact(double ax, double ay, double bx, double by, double cx,
                                        double cy)
{
  const double a[2] = {ax, ay}, b[2] = {bx, by}, c[2] = {cx, cy};
  const int sign = integer_stage::orient2d(a, b, c, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}
#endif

/* predicates.c lines 1535-1617, the part of orient2dadapt() behind stage C:
 * stage D.
 *
 * Stage D starts from the expansion B and the tails of the differences that
 * orient2dadapt() computed. They are computed again here, by the same
 * operations on the same coordinates, hence with the same values: that costs
 * the rare calls that reach stage D a few operations, and lets
 * orient2dadapt() be a function without a stack frame (see there).
 *
 * The sign. What is returned is the last component of
 *     D = ((B + u) + u') + u'',
 * three sums by fast_expansion_sum_zeroelim() whose operands B, u, u' and
 * u'' are each the four components of a Two_Two_Diff. That it has the sign
 * of the determinant is proved in docs/proofs/fast-expansion-sum.md: the
 * components of a Two_Two_Diff are nonadjacent, the sum of two expansions of
 * the shape (S) of that page has that shape again, and an expansion of that
 * shape is nonoverlapping and in order of increasing magnitude. (The 1996
 * paper has its Theorem 13 in that place, which does not hold as printed:
 * C1, C2 and D are not always strongly nonoverlapping.) */
SHEWCHUK_NOINLINE double orient2d_stage_d(double ax, double ay, double bx, double by, double cx,
                                          double cy)
{
  double acx, acy, bcx, bcy;
  double acxtail, acytail, bcxtail, bcytail;
  double detleft, detright;
  double detlefttail, detrighttail;
  double B[4], C1[8], C2[12], D[16];
  double B3;
  int C1length, C2length, Dlength;
  double u[4];
  double u3;
  double s1, t1;
  double s0, t0;
  static_assert(sizeof C1 == sizeof B + sizeof u && sizeof C2 == sizeof C1 + sizeof u &&
                    sizeof D == sizeof C2 + sizeof u,
                "a sum has at most the components of its two operands together");

  double bvirt;
  double avirt, bround, around;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;
  double _i, _j;
  double _0;

  acx = (double) (ax - cx);
  bcx = (double) (bx - cx);
  acy = (double) (ay - cy);
  bcy = (double) (by - cy);

  Two_Product(acx, bcy, detleft, detlefttail);
  Two_Product(acy, bcx, detright, detrighttail);

  Two_Two_Diff(detleft, detlefttail, detright, detrighttail,
               B3, B[2], B[1], B[0]);
  B[3] = B3;
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_B, 4, B);

  Two_Diff_Tail(ax, cx, acx, acxtail);
  Two_Diff_Tail(bx, cx, bcx, bcxtail);
  Two_Diff_Tail(ay, cy, acy, acytail);
  Two_Diff_Tail(by, cy, bcy, bcytail);

  Two_Product(acxtail, bcy, s1, s0);
  Two_Product(acytail, bcx, t1, t0);
  Two_Two_Diff(s1, s0, t1, t0, u3, u[2], u[1], u[0]);
  u[3] = u3;
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_U1, 4, u);
  C1length = fast_expansion_sum_zeroelim(4, B, 4, u, C1);
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_C1, C1length, C1);

  Two_Product(acx, bcytail, s1, s0);
  Two_Product(acy, bcxtail, t1, t0);
  Two_Two_Diff(s1, s0, t1, t0, u3, u[2], u[1], u[0]);
  u[3] = u3;
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_U2, 4, u);
  C2length = fast_expansion_sum_zeroelim(C1length, C1, 4, u, C2);
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_C2, C2length, C2);

  Two_Product(acxtail, bcytail, s1, s0);
  Two_Product(acytail, bcxtail, t1, t0);
  Two_Two_Diff(s1, s0, t1, t0, u3, u[2], u[1], u[0]);
  u[3] = u3;
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_U3, 4, u);
  Dlength = fast_expansion_sum_zeroelim(C2length, C2, 4, u, D);
  SHEWCHUK_STAGE_D_EXPANSION_HIT(SHEWCHUK_STAGE_D_D, Dlength, D);

  SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_D);
  return(D[Dlength - 1]);
}

/* What follows stage C of orient2d.
 *
 * Not from 1996: the exact integer stage (integer_stage.h), tried before
 * stage D. For orient2d it is here and not directly behind stage A as for
 * the other predicates: stages B and C of orient2d cost less than the
 * integer stage, stage D costs more. It refuses only coordinates that are
 * too wide for its fast tiers and inside the floating-point domain: then
 * stage D runs as in 1996. Stage D is a function of its own so that the
 * calls the integer stage decides do not pay for its arrays. */
SHEWCHUK_NOINLINE double orient2d_after_stage_c(double ax, double ay, double bx, double by,
                                                double cx, double cy)
{
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  {
    const double a[2] = {ax, ay}, b[2] = {bx, by}, c[2] = {cx, cy};
    const int sign = integer_stage::orient2d(a, b, c);
    if (sign == integer_stage::not_finite) {
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
      return not_a_number();
    }
    if (sign != integer_stage::refused) {
      SHEWCHUK_INTEGER_STAGE_HIT();
      return sign;
    }
  }
#endif
  return orient2d_stage_d(ax, ay, bx, by, cx, cy);
}

/* predicates.c lines 1535-1617: orient2dadapt(), stages B, Bx and C. What
 * follows them is orient2d_after_stage_c().
 *
 * Not from 1996 (docs/proofs/input-domain.md, section 4): this function is
 * entered only with finite coordinates and either inside the floating-point
 * domain or with the error bound of the first filter inside the window of
 * shewchuk_orient2d(). In the second case the two products are far from the
 * subnormal range, so stage B is exact unless Split overflows on a huge
 * difference, which makes its estimate a NaN: that is tested for, and the
 * integer stage then decides. Stage C is covered by the same window. Stage D
 * runs only inside the floating-point domain (the integer stage in front of
 * it refuses nothing else).
 *
 * Code generation: this function has no array and passes no pointer on, so
 * that the compiler hands it the six coordinates in registers and gives it
 * no stack frame: no register is saved or restored and nothing is stored.
 * The expansion B is four scalars here, and what stage B returns is
 * estimate(4, B) written out: B[0] + B[1] + B[2] + B[3], added in that
 * order. The functions it ends in take the coordinates by value for the same
 * reason. */
SHEWCHUK_NOINLINE double orient2dadapt(const double *pa, const double *pb, const double *pc,
                     double detsum)
{
  double acxtail, acytail, bcxtail, bcytail;
  double detleft, detright;
  double detlefttail, detrighttail;
  double det, errbound;
  double B0, B1, B2, B3;
  double correction_left, correction_right;

  double bvirt;
  double avirt, bround, around;
  double _i, _j;
  double _0;

#ifdef SHEWCHUK_PREDICATES_PAIRS
  // Two lanes: the left product's operand and the right product's.
  //   ac = (acx, acy), bc = (bcy, bcx), ac * bc = (detleft, detright).
  // Each line is the line of the same name in the macros Two_Product and
  // Two_Diff_Tail, done for both lanes.
  const Pair a = load_pair(pa), c_xy = load_pair(pc);
  const Pair b_yx = swap_pair(load_pair(pb)), c_yx = swap_pair(c_xy);
  const Pair ac = a - c_xy;
  const Pair bc = b_yx - c_yx;
  Pair ac_tail, bc_tail;
  {
    const Pair x = ac * bc;
    // Split(ac), Split(bc)
    Pair c = splitter * ac;
    Pair abig = c - ac;
    const Pair ahi = c - abig;
    const Pair alo = ac - ahi;
    c = splitter * bc;
    abig = c - bc;
    const Pair bhi = c - abig;
    const Pair blo = bc - bhi;
    const Pair err1 = x - (ahi * bhi);
    const Pair err2 = err1 - (alo * bhi);
    const Pair err3 = err2 - (ahi * blo);
    const Pair y = (alo * blo) - err3;
    detleft = x[0], detlefttail = y[0];
    detright = x[1], detrighttail = y[1];
  }
#else
  double acx, acy, bcx, bcy;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;

  acx = (double) (pa[0] - pc[0]);
  bcx = (double) (pb[0] - pc[0]);
  acy = (double) (pa[1] - pc[1]);
  bcy = (double) (pb[1] - pc[1]);

  Two_Product(acx, bcy, detleft, detlefttail);
  Two_Product(acy, bcx, detright, detrighttail);
#endif

  Two_Two_Diff(detleft, detlefttail, detright, detrighttail,
               B3, B2, B1, B0);

  det = ((B0 + B1) + B2) + B3;
  errbound = ccwerrboundB * detsum;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_B, det, errbound);
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_B)
    return det;
  }
#else
  {
    // fabs(det) >= errbound as a comparison of bit patterns (errbound is
    // finite and not negative here), which also sees a det that is not
    // finite.
    const guard::bits64 magnitude = guard::bits_of(det) & guard::magnitude_mask;
    if (magnitude >= guard::infinity_bits) {
      return orient2d_exact(pa[0], pa[1], pb[0], pb[1], pc[0], pc[1]);
    }
    if (magnitude >= guard::bits_of(errbound)) {
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
      SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_B)
      return det;
    }
  }
#endif

#ifdef SHEWCHUK_PREDICATES_PAIRS
  {
    // Two_Diff_Tail(a, c, ac, ac_tail)
    Pair bvirt2 = a - ac;
    Pair avirt2 = ac + bvirt2;
    Pair bround2 = bvirt2 - c_xy;
    Pair around2 = a - avirt2;
    ac_tail = around2 + bround2;
    // Two_Diff_Tail(b, c, bc, bc_tail)
    bvirt2 = b_yx - bc;
    avirt2 = bc + bvirt2;
    bround2 = bvirt2 - c_yx;
    around2 = b_yx - avirt2;
    bc_tail = around2 + bround2;
  }
  acxtail = ac_tail[0], acytail = ac_tail[1];
  bcytail = bc_tail[0], bcxtail = bc_tail[1];
#else
  Two_Diff_Tail(pa[0], pc[0], acx, acxtail);
  Two_Diff_Tail(pb[0], pc[0], bcx, bcxtail);
  Two_Diff_Tail(pa[1], pc[1], acy, acytail);
  Two_Diff_Tail(pb[1], pc[1], bcy, bcytail);
#endif

  if ((acxtail == 0.0) && (acytail == 0.0)
      && (bcxtail == 0.0) && (bcytail == 0.0)) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_BX);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_BX)
    return det;
  }

  errbound = ccwerrboundC * detsum + resulterrbound * std::fabs(det);
#ifdef SHEWCHUK_PREDICATES_PAIRS
  {
    // (acx * bcytail + bcy * acxtail, acy * bcxtail + bcx * acytail)
    const Pair correction = ac * bc_tail + bc * ac_tail;
    correction_left = correction[0], correction_right = correction[1];
  }
#else
  correction_left = acx * bcytail + bcy * acxtail;
  correction_right = acy * bcxtail + bcx * acytail;
#endif
  det += correction_left - correction_right;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_C, det, errbound);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_C);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_C)
    return det;
  }

  return orient2d_after_stage_c(pa[0], pa[1], pb[0], pb[1], pc[0], pc[1]);
}

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// orient2d when the error bound of its first test is outside the window of
// shewchuk_orient2d() and the two products are not zeros with a zero factor
// each: the error bound is tiny, huge, infinite or NaN, or a product
// underflowed to zero. Rare, and not reached from inside the range the 1996
// paper states. Recomputes what the first test computed.
SHEWCHUK_NOINLINE double orient2d_outside_window(const double *pa, const double *pb,
                                                 const double *pc)
{
  const double acx = pa[0] - pc[0], bcy = pb[1] - pc[1];
  const double acy = pa[1] - pc[1], bcx = pb[0] - pc[0];
  const double detleft = acx * bcy, detright = acy * bcx;
  const double det = detleft - detright;
  const double detsum = std::fabs(detleft) + std::fabs(detright);

  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::orient2d(pa, pb, pc, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  if (sign != integer_stage::refused) {
    SHEWCHUK_INTEGER_STAGE_HIT();
    return sign;
  }

  // Inside the floating-point domain no operation of the 1996 code overflows
  // or underflows: its first test and what follows it, as they are.
  SHEWCHUK_FILTER_HIT(SHEWCHUK_FILTER_A_RECHECK, det, ccwerrboundA * detsum);
  if (std::fabs(det) >= ccwerrboundA * detsum) {
    SHEWCHUK_STAGE_HIT(((detleft > 0.0) && (detright > 0.0)) ||
                       ((detleft < 0.0) && (detright < 0.0))
                           ? SHEWCHUK_STAGE_A
                           : SHEWCHUK_STAGE_A0);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_A)
    return det;
  }
  return orient2dadapt(pa, pb, pc, detsum);
}
#endif

}  // namespace

/* predicates.c lines 1619-1653: orient2d().
 *
 * The 1996 code first looks at the signs of the two products: if they differ,
 * or one product is zero, it returns det at once (stage A0); otherwise it
 * forms detsum = |detleft| + |detright| and applies the filter (stage A).
 * Here both are one test without a data-dependent branch on the signs. The
 * returned values are the same bit for bit (docs/exactness.md, "orient2d:
 * the merged first test"):
 *   - products of the same sign: detsum, errbound and the test are the
 *     original's;
 *   - opposite signs, or a zero product: |detleft - detright| is exactly
 *     |detleft| + |detright|, so fabs(det) == detsum bit for bit, and
 *     detsum >= ccwerrboundA * detsum always holds; det is returned, as in
 *     1996.
 * Keep `>=` and keep the two products separately rounded.
 *
 * Not from 1996: the window on the error bound (filter_guard.h,
 * docs/proofs/input-domain.md, section 4). The test above is trusted, and
 * orient2dadapt() is entered, only if
 *   2^orient2d_floor_exponent <= errbound < 2^orient2d_ceiling_exponent;
 * then no product was rounded in the subnormal range in a way that matters
 * and nothing overflowed. Everything else goes to orient2d_outside_window().
 * The window and the test itself compare bit patterns as integers; for a
 * finite, nonnegative errbound and a finite det that is the floating-point
 * comparison fabs(det) >= errbound, and the window makes both finite. Inside
 * the range of the 1996 paper the error bound is in the window unless both
 * products are zero.
 *
 * Code generation: the window and the test are one condition, marked as the
 * likely one, so that the common path falls through to the return and the
 * rare paths branch away. A branch taken on the common path costs this
 * function about a cycle in five (docs/benchmarking.md). */
SHEWCHUK_ALIGNED_ENTRY
double shewchuk_orient2d(const double *pa, const double *pb, const double *pc)
{
  double acx, acy, bcx, bcy;
  double detleft, detright, det;
  double detsum, errbound;

  acx = pa[0] - pc[0];
  bcy = pb[1] - pc[1];
  acy = pa[1] - pc[1];
  bcx = pb[0] - pc[0];
  detleft = acx * bcy;
  detright = acy * bcx;
  det = detleft - detright;

  detsum = std::fabs(detleft) + std::fabs(detright);
  errbound = ccwerrboundA * detsum;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_A, det, errbound);
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) >= errbound) {
    // Test-only build: report the stage the 1996 code decides this call in.
    SHEWCHUK_STAGE_HIT(((detleft > 0.0) && (detright > 0.0)) ||
                       ((detleft < 0.0) && (detright < 0.0))
                           ? SHEWCHUK_STAGE_A
                           : SHEWCHUK_STAGE_A0);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_A)
    return det;
  }

  return orient2dadapt(pa, pb, pc, detsum);
#else
  const guard::bits64 bound = guard::bits_of(errbound);
  const guard::bits64 floor_bits = guard::power_of_two_bits(guard::orient2d_floor_exponent);
  const guard::bits64 ceiling_bits = guard::power_of_two_bits(guard::orient2d_ceiling_exponent);
  // floor <= errbound < ceiling, as one unsigned comparison. A NaN and a
  // negative zero have bit patterns above the ceiling's.
  const bool in_window = bound - floor_bits < ceiling_bits - floor_bits;
  if (in_window & ((guard::bits_of(det) & guard::magnitude_mask) >= bound)) [[likely]] {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
    // Test-only build: report the stage the 1996 code decides this call in.
    SHEWCHUK_STAGE_HIT(((detleft > 0.0) && (detright > 0.0)) ||
                       ((detleft < 0.0) && (detright < 0.0))
                           ? SHEWCHUK_STAGE_A
                           : SHEWCHUK_STAGE_A0);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_A)
    return det;
  }
  if (in_window) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
    return orient2dadapt(pa, pb, pc, detsum);
  }
  // Outside the window. The one case that ordinary input reaches (points on
  // an axis-parallel line, repeated points): errbound is +0, so both products
  // are zeros (not NaNs), and each has a factor that is zero. A rounded
  // difference of two doubles is zero only if they are equal, so the
  // determinant is zero, and det, a zero, is returned as in 1996. Products of
  // nonzero differences that underflowed to zero do not pass. (One test
  // without short-circuit evaluation: which factor is the zero one changes
  // from call to call, and four branches would be mispredicted.)
  if ((bound == 0) & ((acx == 0.0) | (bcy == 0.0)) & ((acy == 0.0) | (bcx == 0.0))) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A0);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_ZERO_PRODUCTS);
    SHEWCHUK_UNLESS_PASSED_ON(SHEWCHUK_STAGE_A)
    return det;
  }
  return orient2d_outside_window(pa, pb, pc);
#endif
}

namespace {

// ---------------------------------------------------------------------------
// orient3d
// ---------------------------------------------------------------------------

// What follows stage C of orient3d: the wide tier of the integer stage.
// Not from 1996, where stage D follows (the rest of orient3dadapt(), which
// goes on adding to the expansion of stage B until it is the determinant).
// A call gets here only with coordinates that are finite, more than 317 bits
// wide and inside the floating-point domain (orient3d_after_filter()), and
// only when neither stage B, Bx nor C could decide it. The request
// `always_exact` never refuses a finite input and returns the exact sign
// (docs/proofs/integer-stage.md, section 7), so such a call returns -1.0, 0.0
// or +1.0 where the 1996 code returns the largest component of an expansion.
// Why the wide tier here and stage D gone: a call that gets here takes
// about two thirds of the cycles it took with stage D where the wide tier
// computes with six limbs per coordinate difference, and as many as it took,
// or up to 2% more, with eight, the most that the floating-point domain of
// orient3d admits.
// Asked in front of stages B and C, the wide tier takes several times their
// cycles on the calls they decide, which is why those stay
// (docs/benchmarking.md, "The sliver"). The stage scales the coordinates
// again; that is a few percent of what the wide tier costs (a whole call of
// narrow coordinates, scaling included, takes about 90 cycles, the wide tier
// 2,000 and more), and it leaves the first call, the one the calls of narrow
// coordinates make, as it was. Never inlined: orient3dadapt() ends in a jump.
SHEWCHUK_NOINLINE double orient3d_wide_tier(const double *pa, const double *pb, const double *pc,
                                            const double *pd)
{
  const int sign = integer_stage::orient3d(pa, pb, pc, pd, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

/* predicates.c lines 1886-2289: orient3dadapt(), stages B, Bx and C. What
 * follows them is orient3d_wide_tier().
 *
 * Not from 1996: the capacity of fin1, 24 components where the 1996 code has
 * 192. There the array also takes the sums of stage D; here it takes the one
 * sum of stage B, of abdet and cdet, and a sum has at most as many components
 * as its two operands together (docs/proofs/input-domain.md, section 5). */
SHEWCHUK_NOINLINE double orient3dadapt(const double *pa, const double *pb, const double *pc,
                     const double *pd, double permanent)
{
  double adx, bdx, cdx, ady, bdy, cdy, adz, bdz, cdz;
  double det, errbound;

  double bdxcdy1, cdxbdy1, cdxady1, adxcdy1, adxbdy1, bdxady1;
  double bdxcdy0, cdxbdy0, cdxady0, adxcdy0, adxbdy0, bdxady0;
  double bc[4], ca[4], ab[4];
  double bc3, ca3, ab3;
  double adet[8], bdet[8], cdet[8];
  int alen, blen, clen;
  double abdet[16];
  int ablen;
  double fin1[24];
  int finlength;
  static_assert(sizeof adet == 2 * sizeof bc && sizeof bdet == 2 * sizeof ca &&
                    sizeof cdet == 2 * sizeof ab,
                "a scaled expansion has at most twice the components");
  static_assert(sizeof abdet == sizeof adet + sizeof bdet && sizeof fin1 == sizeof abdet + sizeof cdet,
                "a sum has at most the components of its two operands together");

  double adxtail, bdxtail, cdxtail;
  double adytail, bdytail, cdytail;
  double adztail, bdztail, cdztail;

  double bvirt;
  double avirt, bround, around;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;
  double _i, _j;
  double _0;

  adx = (double) (pa[0] - pd[0]);
  bdx = (double) (pb[0] - pd[0]);
  cdx = (double) (pc[0] - pd[0]);
  ady = (double) (pa[1] - pd[1]);
  bdy = (double) (pb[1] - pd[1]);
  cdy = (double) (pc[1] - pd[1]);
  adz = (double) (pa[2] - pd[2]);
  bdz = (double) (pb[2] - pd[2]);
  cdz = (double) (pc[2] - pd[2]);

  Two_Product(bdx, cdy, bdxcdy1, bdxcdy0);
  Two_Product(cdx, bdy, cdxbdy1, cdxbdy0);
  Two_Two_Diff(bdxcdy1, bdxcdy0, cdxbdy1, cdxbdy0, bc3, bc[2], bc[1], bc[0]);
  bc[3] = bc3;
  alen = scale_expansion_zeroelim(4, bc, adz, adet);

  Two_Product(cdx, ady, cdxady1, cdxady0);
  Two_Product(adx, cdy, adxcdy1, adxcdy0);
  Two_Two_Diff(cdxady1, cdxady0, adxcdy1, adxcdy0, ca3, ca[2], ca[1], ca[0]);
  ca[3] = ca3;
  blen = scale_expansion_zeroelim(4, ca, bdz, bdet);

  Two_Product(adx, bdy, adxbdy1, adxbdy0);
  Two_Product(bdx, ady, bdxady1, bdxady0);
  Two_Two_Diff(adxbdy1, adxbdy0, bdxady1, bdxady0, ab3, ab[2], ab[1], ab[0]);
  ab[3] = ab3;
  clen = scale_expansion_zeroelim(4, ab, cdz, cdet);

  ablen = fast_expansion_sum_zeroelim(alen, adet, blen, bdet, abdet);
  finlength = fast_expansion_sum_zeroelim(ablen, abdet, clen, cdet, fin1);

  det = estimate(finlength, fin1);
  errbound = o3derrboundB * permanent;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_B, det, errbound);
  SHEWCHUK_STAGE_B_EXPANSION_HIT(finlength, fin1);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_B)
    return det;
  }

  Two_Diff_Tail(pa[0], pd[0], adx, adxtail);
  Two_Diff_Tail(pb[0], pd[0], bdx, bdxtail);
  Two_Diff_Tail(pc[0], pd[0], cdx, cdxtail);
  Two_Diff_Tail(pa[1], pd[1], ady, adytail);
  Two_Diff_Tail(pb[1], pd[1], bdy, bdytail);
  Two_Diff_Tail(pc[1], pd[1], cdy, cdytail);
  Two_Diff_Tail(pa[2], pd[2], adz, adztail);
  Two_Diff_Tail(pb[2], pd[2], bdz, bdztail);
  Two_Diff_Tail(pc[2], pd[2], cdz, cdztail);

  if ((adxtail == 0.0) && (bdxtail == 0.0) && (cdxtail == 0.0)
      && (adytail == 0.0) && (bdytail == 0.0) && (cdytail == 0.0)
      && (adztail == 0.0) && (bdztail == 0.0) && (cdztail == 0.0)) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_BX);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_BX)
    return det;
  }

  errbound = o3derrboundC * permanent + resulterrbound * std::fabs(det);
  det += (adz * ((bdx * cdytail + cdy * bdxtail)
                 - (bdy * cdxtail + cdx * bdytail))
          + adztail * (bdx * cdy - bdy * cdx))
       + (bdz * ((cdx * adytail + ady * cdxtail)
                 - (cdy * adxtail + adx * cdytail))
          + bdztail * (cdx * ady - cdy * adx))
       + (cdz * ((adx * bdytail + bdy * adxtail)
                 - (ady * bdxtail + bdx * adytail))
          + cdztail * (adx * bdy - ady * bdx));
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_C, det, errbound);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_C);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_C)
    return det;
  }

  return orient3d_wide_tier(pa, pb, pc, pd);
}

// What runs when stage A cannot certify the sign: the exact integer stage
// (integer_stage.h), and behind it the adaptive stages B, Bx and C of 1996,
// unchanged. Not from 1996: the integer stage decides every input that fits
// its fast tiers AND every input outside the floating-point domain; it
// refuses, and the adaptive stages run, only inside that domain, where no
// operation of theirs overflows or underflows (docs/proofs/input-domain.md,
// section 5). What they do not decide either, the wide tier of the integer
// stage decides (orient3d_wide_tier()).
// Out of line, so that stage A stays a small leaf function.
SHEWCHUK_NOINLINE
double orient3d_after_filter(const double *pa, const double *pb, const double *pc,
                             const double *pd, double permanent)
{
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign = integer_stage::orient3d(pa, pb, pc, pd);
  if (sign != integer_stage::refused) {
    if (sign == integer_stage::not_finite) {
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
      return not_a_number();
    }
    SHEWCHUK_INTEGER_STAGE_HIT();
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_I)
    return sign;
  }
#endif
  return orient3dadapt(pa, pb, pc, pd, permanent);
}

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// What runs when stage A certifies det but its guard does not hold (rare;
// never inlined, so that stage A does not pay for it). Inside the
// floating-point domain no operation of stage A overflowed or underflowed,
// so det is returned after all, as in 1996. Outside, the integer stage
// decides.
SHEWCHUK_NOINLINE double orient3d_guard_failed(const double *pa, const double *pb, const double *pc,
                                               const double *pd, double det)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::orient3d(pa, pb, pc, pd, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::refused) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}
#endif

}  // namespace

/* predicates.c lines 2291-2334: orient3d() */
double shewchuk_orient3d(const double *pa, const double *pb, const double *pc,
                         const double *pd)
{
  double adx, bdx, cdx, ady, bdy, cdy, adz, bdz, cdz;
  double bdxcdy, cdxbdy, cdxady, adxcdy, adxbdy, bdxady;
  double det;
  double permanent, errbound;

  adx = pa[0] - pd[0];
  bdx = pb[0] - pd[0];
  cdx = pc[0] - pd[0];
  ady = pa[1] - pd[1];
  bdy = pb[1] - pd[1];
  cdy = pc[1] - pd[1];
  adz = pa[2] - pd[2];
  bdz = pb[2] - pd[2];
  cdz = pc[2] - pd[2];

  bdxcdy = bdx * cdy;
  cdxbdy = cdx * bdy;

  cdxady = cdx * ady;
  adxcdy = adx * cdy;

  adxbdy = adx * bdy;
  bdxady = bdx * ady;

  det = adz * (bdxcdy - cdxbdy)
      + bdz * (cdxady - adxcdy)
      + cdz * (adxbdy - bdxady);
  SHEWCHUK_ESTIMATE_COMES_FIRST();

  permanent = (std::fabs(bdxcdy) + std::fabs(cdxbdy)) * std::fabs(adz)
            + (std::fabs(cdxady) + std::fabs(adxcdy)) * std::fabs(bdz)
            + (std::fabs(adxbdy) + std::fabs(bdxady)) * std::fabs(cdz);
  errbound = o3derrboundA * permanent;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_A, det, errbound);
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) > errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_A)
    return det;
  }
#else
  // Not from 1996: fabs(det) > errbound is tested on the bit patterns, and
  // det is returned only if, in addition, the guard of the filter holds
  // (filter_guard.h): then det, permanent and errbound are what an unbounded
  // exponent range would give, and the 1996 analysis applies. The guard reads
  // bit patterns and compares integers; coordinates are read from memory.
  if (guard::filter_certifies(det, errbound) SHEWCHUK_AND_NOT_HANDED_ON(SHEWCHUK_STAGE_A)) {
    const double *qa = pa, *qb = pb, *qc = pc, *qd = pd;
    SHEWCHUK_GUARD_FORGET_ORIGIN(qa);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qb);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qc);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qd);
    // The z coordinates: only the z differences multiply a value that may
    // have been rounded in the subnormal range.
    if (guard::holds(guard::orient3d_guard, errbound, guard::bits_at(qa, 2),
                     guard::bits_at(qb, 2), guard::bits_at(qc, 2), guard::bits_at(qd, 2)))
        [[likely]] {
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
      return det;
    }
    return orient3d_guard_failed(pa, pb, pc, pd, det);
  }
#endif

  return orient3d_after_filter(pa, pb, pc, pd, permanent);
}

namespace {

// ---------------------------------------------------------------------------
// incircle
// ---------------------------------------------------------------------------

// What follows stage C of incircle: the wide tier of the integer stage, in
// the place of stage D of 1996, for the reasons and under the conditions
// given at orient3d_wide_tier(). A call that gets here takes less than half
// of the cycles it took with stage D where the wide tier computes with six
// limbs per coordinate difference, and a little more than half with seven,
// the most that the floating-point domain of incircle admits.
//
// Code generation: the coordinates by value, as orient2d_exact() takes them.
// incircleadapt() then hands no pointer on, and clang passes it the eight
// coordinates in registers, as it did when stage D was a part of it. That
// keeps incircle_after_filter(), which every call that leaves the first
// filter goes through, the code and the frame it had (with pointers handed
// on here its frame was 16 bytes smaller, and the frames of the integer
// stage below it lay somewhere else in their 64-byte line).
SHEWCHUK_NOINLINE double incircle_wide_tier(double ax, double ay, double bx, double by, double cx,
                                            double cy, double dx, double dy)
{
  const double a[2] = {ax, ay}, b[2] = {bx, by}, c[2] = {cx, cy}, d[2] = {dx, dy};
  const int sign = integer_stage::incircle(a, b, c, d, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

/* predicates.c lines 2651-3223: incircleadapt(), stages B, Bx and C. What
 * follows them is incircle_wide_tier().
 *
 * Not from 1996: the capacity of fin1, 96 components where the 1996 code has
 * 1152, for the reason given at orient3dadapt(). */
SHEWCHUK_NOINLINE double incircleadapt(const double *pa, const double *pb, const double *pc,
                     const double *pd, double permanent)
{
  double adx, bdx, cdx, ady, bdy, cdy;
  double det, errbound;

  double bdxcdy1, cdxbdy1, cdxady1, adxcdy1, adxbdy1, bdxady1;
  double bdxcdy0, cdxbdy0, cdxady0, adxcdy0, adxbdy0, bdxady0;
  double bc[4], ca[4], ab[4];
  double bc3, ca3, ab3;
  double axbc[8], axxbc[16], aybc[8], ayybc[16], adet[32];
  int axbclen, axxbclen, aybclen, ayybclen, alen;
  double bxca[8], bxxca[16], byca[8], byyca[16], bdet[32];
  int bxcalen, bxxcalen, bycalen, byycalen, blen;
  double cxab[8], cxxab[16], cyab[8], cyyab[16], cdet[32];
  int cxablen, cxxablen, cyablen, cyyablen, clen;
  double abdet[64];
  int ablen;
  double fin1[96];
  int finlength;
  static_assert(sizeof axbc == 2 * sizeof bc && sizeof axxbc == 2 * sizeof axbc &&
                    sizeof aybc == 2 * sizeof bc && sizeof ayybc == 2 * sizeof aybc &&
                    sizeof bxca == 2 * sizeof ca && sizeof bxxca == 2 * sizeof bxca &&
                    sizeof byca == 2 * sizeof ca && sizeof byyca == 2 * sizeof byca &&
                    sizeof cxab == 2 * sizeof ab && sizeof cxxab == 2 * sizeof cxab &&
                    sizeof cyab == 2 * sizeof ab && sizeof cyyab == 2 * sizeof cyab,
                "a scaled expansion has at most twice the components");
  static_assert(sizeof adet == sizeof axxbc + sizeof ayybc && sizeof bdet == sizeof bxxca + sizeof byyca &&
                    sizeof cdet == sizeof cxxab + sizeof cyyab &&
                    sizeof abdet == sizeof adet + sizeof bdet && sizeof fin1 == sizeof abdet + sizeof cdet,
                "a sum has at most the components of its two operands together");

  double adxtail, bdxtail, cdxtail, adytail, bdytail, cdytail;

  double bvirt;
  double avirt, bround, around;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;
  double _i, _j;
  double _0;

  adx = (double) (pa[0] - pd[0]);
  bdx = (double) (pb[0] - pd[0]);
  cdx = (double) (pc[0] - pd[0]);
  ady = (double) (pa[1] - pd[1]);
  bdy = (double) (pb[1] - pd[1]);
  cdy = (double) (pc[1] - pd[1]);

  Two_Product(bdx, cdy, bdxcdy1, bdxcdy0);
  Two_Product(cdx, bdy, cdxbdy1, cdxbdy0);
  Two_Two_Diff(bdxcdy1, bdxcdy0, cdxbdy1, cdxbdy0, bc3, bc[2], bc[1], bc[0]);
  bc[3] = bc3;
  axbclen = scale_expansion_zeroelim(4, bc, adx, axbc);
  axxbclen = scale_expansion_zeroelim(axbclen, axbc, adx, axxbc);
  aybclen = scale_expansion_zeroelim(4, bc, ady, aybc);
  ayybclen = scale_expansion_zeroelim(aybclen, aybc, ady, ayybc);
  alen = fast_expansion_sum_zeroelim(axxbclen, axxbc, ayybclen, ayybc, adet);

  Two_Product(cdx, ady, cdxady1, cdxady0);
  Two_Product(adx, cdy, adxcdy1, adxcdy0);
  Two_Two_Diff(cdxady1, cdxady0, adxcdy1, adxcdy0, ca3, ca[2], ca[1], ca[0]);
  ca[3] = ca3;
  bxcalen = scale_expansion_zeroelim(4, ca, bdx, bxca);
  bxxcalen = scale_expansion_zeroelim(bxcalen, bxca, bdx, bxxca);
  bycalen = scale_expansion_zeroelim(4, ca, bdy, byca);
  byycalen = scale_expansion_zeroelim(bycalen, byca, bdy, byyca);
  blen = fast_expansion_sum_zeroelim(bxxcalen, bxxca, byycalen, byyca, bdet);

  Two_Product(adx, bdy, adxbdy1, adxbdy0);
  Two_Product(bdx, ady, bdxady1, bdxady0);
  Two_Two_Diff(adxbdy1, adxbdy0, bdxady1, bdxady0, ab3, ab[2], ab[1], ab[0]);
  ab[3] = ab3;
  cxablen = scale_expansion_zeroelim(4, ab, cdx, cxab);
  cxxablen = scale_expansion_zeroelim(cxablen, cxab, cdx, cxxab);
  cyablen = scale_expansion_zeroelim(4, ab, cdy, cyab);
  cyyablen = scale_expansion_zeroelim(cyablen, cyab, cdy, cyyab);
  clen = fast_expansion_sum_zeroelim(cxxablen, cxxab, cyyablen, cyyab, cdet);

  ablen = fast_expansion_sum_zeroelim(alen, adet, blen, bdet, abdet);
  finlength = fast_expansion_sum_zeroelim(ablen, abdet, clen, cdet, fin1);

  det = estimate(finlength, fin1);
  errbound = iccerrboundB * permanent;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_B, det, errbound);
  SHEWCHUK_STAGE_B_EXPANSION_HIT(finlength, fin1);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_B)
    return det;
  }

  Two_Diff_Tail(pa[0], pd[0], adx, adxtail);
  Two_Diff_Tail(pa[1], pd[1], ady, adytail);
  Two_Diff_Tail(pb[0], pd[0], bdx, bdxtail);
  Two_Diff_Tail(pb[1], pd[1], bdy, bdytail);
  Two_Diff_Tail(pc[0], pd[0], cdx, cdxtail);
  Two_Diff_Tail(pc[1], pd[1], cdy, cdytail);
  if ((adxtail == 0.0) && (bdxtail == 0.0) && (cdxtail == 0.0)
      && (adytail == 0.0) && (bdytail == 0.0) && (cdytail == 0.0)) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_BX);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_BX)
    return det;
  }

  errbound = iccerrboundC * permanent + resulterrbound * std::fabs(det);
  det += ((adx * adx + ady * ady) * ((bdx * cdytail + cdy * bdxtail)
                                     - (bdy * cdxtail + cdx * bdytail))
          + 2.0 * (adx * adxtail + ady * adytail) * (bdx * cdy - bdy * cdx))
       + ((bdx * bdx + bdy * bdy) * ((cdx * adytail + ady * cdxtail)
                                     - (cdy * adxtail + adx * cdytail))
          + 2.0 * (bdx * bdxtail + bdy * bdytail) * (cdx * ady - cdy * adx))
       + ((cdx * cdx + cdy * cdy) * ((adx * bdytail + bdy * adxtail)
                                     - (ady * bdxtail + bdx * adytail))
          + 2.0 * (cdx * cdxtail + cdy * cdytail) * (adx * bdy - ady * bdx));
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_C, det, errbound);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_C);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_C)
    return det;
  }

  return incircle_wide_tier(pa[0], pa[1], pb[0], pb[1], pc[0], pc[1], pd[0], pd[1]);
}

// What runs when stage A cannot certify the sign: the exact integer stage
// (integer_stage.h), and behind it the adaptive stages B, Bx and C of 1996,
// unchanged. Not from 1996: the integer stage decides every input that fits
// its fast tiers AND every input outside the floating-point domain; it
// refuses, and the adaptive stages run, only inside that domain, where no
// operation of theirs overflows or underflows (docs/proofs/input-domain.md,
// section 5). What they do not decide either, the wide tier of the integer
// stage decides (incircle_wide_tier()).
// Out of line, so that stage A stays a small leaf function.
SHEWCHUK_NOINLINE
double incircle_after_filter(const double *pa, const double *pb, const double *pc,
                             const double *pd, double permanent)
{
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign = integer_stage::incircle(pa, pb, pc, pd);
  if (sign != integer_stage::refused) {
    if (sign == integer_stage::not_finite) {
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
      return not_a_number();
    }
    SHEWCHUK_INTEGER_STAGE_HIT();
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_I)
    return sign;
  }
#endif
  return incircleadapt(pa, pb, pc, pd, permanent);
}

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// What runs when stage A certifies det but its guard does not hold (rare;
// never inlined, so that stage A does not pay for it). Inside the
// floating-point domain no operation of stage A overflowed or underflowed,
// so det is returned after all, as in 1996. Outside, the integer stage
// decides.
SHEWCHUK_NOINLINE double incircle_guard_failed(const double *pa, const double *pb, const double *pc,
                                               const double *pd, double det)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::incircle(pa, pb, pc, pd, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::refused) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}
#endif

}  // namespace

/* predicates.c lines 3225-3269: incircle() */
double shewchuk_incircle(const double *pa, const double *pb, const double *pc,
                         const double *pd)
{
  double adx, bdx, cdx, ady, bdy, cdy;
  double bdxcdy, cdxbdy, cdxady, adxcdy, adxbdy, bdxady;
  double alift, blift, clift;
  double det;
  double permanent, errbound;

  adx = pa[0] - pd[0];
  bdx = pb[0] - pd[0];
  cdx = pc[0] - pd[0];
  ady = pa[1] - pd[1];
  bdy = pb[1] - pd[1];
  cdy = pc[1] - pd[1];

  bdxcdy = bdx * cdy;
  cdxbdy = cdx * bdy;
  alift = adx * adx + ady * ady;

  cdxady = cdx * ady;
  adxcdy = adx * cdy;
  blift = bdx * bdx + bdy * bdy;

  adxbdy = adx * bdy;
  bdxady = bdx * ady;
  clift = cdx * cdx + cdy * cdy;

  det = alift * (bdxcdy - cdxbdy)
      + blift * (cdxady - adxcdy)
      + clift * (adxbdy - bdxady);
  SHEWCHUK_ESTIMATE_COMES_FIRST();

  permanent = (std::fabs(bdxcdy) + std::fabs(cdxbdy)) * alift
            + (std::fabs(cdxady) + std::fabs(adxcdy)) * blift
            + (std::fabs(adxbdy) + std::fabs(bdxady)) * clift;
  errbound = iccerrboundA * permanent;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_A, det, errbound);
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) > errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_A)
    return det;
  }
#else
  // Not from 1996: fabs(det) > errbound is tested on the bit patterns, and
  // det is returned only if, in addition, the guard of the filter holds
  // (filter_guard.h): then det, permanent and errbound are what an unbounded
  // exponent range would give, and the 1996 analysis applies. The guard reads
  // bit patterns and compares integers; coordinates are read from memory.
  if (guard::filter_certifies(det, errbound) SHEWCHUK_AND_NOT_HANDED_ON(SHEWCHUK_STAGE_A)) {
    const double *qa = pa, *qb = pb, *qc = pc, *qd = pd;
    SHEWCHUK_GUARD_FORGET_ORIGIN(qa);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qb);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qc);
    SHEWCHUK_GUARD_FORGET_ORIGIN(qd);
    if (guard::holds(guard::incircle_guard, errbound, guard::bits_at(qa, 0),
                     guard::bits_at(qa, 1), guard::bits_at(qb, 0), guard::bits_at(qb, 1),
                     guard::bits_at(qc, 0), guard::bits_at(qc, 1), guard::bits_at(qd, 0),
                     guard::bits_at(qd, 1))) [[likely]] {
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
      return det;
    }
    return incircle_guard_failed(pa, pb, pc, pd, det);
  }
#endif

  return incircle_after_filter(pa, pb, pc, pd, permanent);
}

namespace {

// ---------------------------------------------------------------------------
// insphere
// ---------------------------------------------------------------------------

// What follows stage C of insphere: the wide tier of the integer stage, in
// the place of stage D of 1996 (insphereexact(), which computed the whole
// determinant again from the coordinates, in arrays of 214 KB), for the
// reasons and under the conditions given at orient3d_wide_tier(). A call
// that gets here takes about two fifths of the cycles it took with stage D
// where the wide tier computes with six limbs per coordinate difference,
// and half with seven.
// Six limbs are NOT all that can arrive here: they hold widths up to 381
// bits, and the floating-point domain of insphere admits 384 (the largest
// exponent 201, the lowest set bit 2^-182), so its last three widths take
// seven limbs. What is asked here must be the wide tier, which takes the
// number of limbs from the width at hand: a tier compiled for six is not
// exact above 381 bits (wrong signs were seen at 383 and 384).
SHEWCHUK_NOINLINE double insphere_wide_tier(const double *pa, const double *pb, const double *pc,
                                            const double *pd, const double *pe)
{
  const int sign =
      integer_stage::insphere(pa, pb, pc, pd, pe, integer_stage::Request::always_exact);
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}

/* predicates.c lines 3937-4155: insphereadapt(), stages B, Bx and C. What
 * follows them is insphere_wide_tier().
 *
 * Never inlined, like orient3dadapt() and incircleadapt(): its arrays are
 * 32 KB, and inlined into insphere_after_filter(), which is what clang does
 * with a function that has one caller, they are part of the frame of every
 * call the integer stage decides (with a stack probe and a stack-protector
 * check).
 *
 * The capacities of its arrays are the 1996 code's. The static_asserts
 * state each of them as the double, or the sum, of what the array is filled
 * from, as those of orient3dadapt() and incircleadapt() do
 * (docs/proofs/input-domain.md, section 5). */
SHEWCHUK_NOINLINE double insphereadapt(const double *pa, const double *pb, const double *pc,
                     const double *pd, const double *pe, double permanent)
{
  double aex, bex, cex, dex, aey, bey, cey, dey, aez, bez, cez, dez;
  double det, errbound;

  double aexbey1, bexaey1, bexcey1, cexbey1;
  double cexdey1, dexcey1, dexaey1, aexdey1;
  double aexcey1, cexaey1, bexdey1, dexbey1;
  double aexbey0, bexaey0, bexcey0, cexbey0;
  double cexdey0, dexcey0, dexaey0, aexdey0;
  double aexcey0, cexaey0, bexdey0, dexbey0;
  double ab[4], bc[4], cd[4], da[4], ac[4], bd[4];
  double ab3, bc3, cd3, da3, ac3, bd3;
  double abeps, bceps, cdeps, daeps, aceps, bdeps;
  double temp8a[8], temp8b[8], temp8c[8], temp16[16], temp24[24], temp48[48];
  int temp8alen, temp8blen, temp8clen, temp16len, temp24len, temp48len;
  double xdet[96], ydet[96], zdet[96], xydet[192];
  int xlen, ylen, zlen, xylen;
  double adet[288], bdet[288], cdet[288], ddet[288];
  int alen, blen, clen, dlen;
  double abdet[576], cddet[576];
  int ablen, cdlen;
  double fin1[1152];
  int finlength;
  static_assert(sizeof temp8a == 2 * sizeof ab && sizeof temp8b == sizeof temp8a &&
                    sizeof temp8c == sizeof temp8a && sizeof bc == sizeof ab &&
                    sizeof cd == sizeof ab && sizeof da == sizeof ab && sizeof ac == sizeof ab &&
                    sizeof bd == sizeof ab && sizeof temp48 == 2 * sizeof temp24 &&
                    sizeof xdet == 2 * sizeof temp48 && sizeof ydet == sizeof xdet &&
                    sizeof zdet == sizeof xdet,
                "a scaled expansion has at most twice the components");
  static_assert(sizeof temp16 == sizeof temp8a + sizeof temp8b &&
                    sizeof temp24 == sizeof temp8c + sizeof temp16 &&
                    sizeof xydet == sizeof xdet + sizeof ydet &&
                    sizeof adet == sizeof xydet + sizeof zdet && sizeof bdet == sizeof adet &&
                    sizeof cdet == sizeof adet && sizeof ddet == sizeof adet &&
                    sizeof abdet == sizeof adet + sizeof bdet &&
                    sizeof cddet == sizeof cdet + sizeof ddet &&
                    sizeof fin1 == sizeof abdet + sizeof cddet,
                "a sum has at most the components of its two operands together");

  double aextail, bextail, cextail, dextail;
  double aeytail, beytail, ceytail, deytail;
  double aeztail, beztail, ceztail, deztail;

  double bvirt;
  double avirt, bround, around;
  double c;
  double abig;
  double ahi, alo, bhi, blo;
  double err1, err2, err3;
  double _i, _j;
  double _0;

  aex = (double) (pa[0] - pe[0]);
  bex = (double) (pb[0] - pe[0]);
  cex = (double) (pc[0] - pe[0]);
  dex = (double) (pd[0] - pe[0]);
  aey = (double) (pa[1] - pe[1]);
  bey = (double) (pb[1] - pe[1]);
  cey = (double) (pc[1] - pe[1]);
  dey = (double) (pd[1] - pe[1]);
  aez = (double) (pa[2] - pe[2]);
  bez = (double) (pb[2] - pe[2]);
  cez = (double) (pc[2] - pe[2]);
  dez = (double) (pd[2] - pe[2]);

  Two_Product(aex, bey, aexbey1, aexbey0);
  Two_Product(bex, aey, bexaey1, bexaey0);
  Two_Two_Diff(aexbey1, aexbey0, bexaey1, bexaey0, ab3, ab[2], ab[1], ab[0]);
  ab[3] = ab3;

  Two_Product(bex, cey, bexcey1, bexcey0);
  Two_Product(cex, bey, cexbey1, cexbey0);
  Two_Two_Diff(bexcey1, bexcey0, cexbey1, cexbey0, bc3, bc[2], bc[1], bc[0]);
  bc[3] = bc3;

  Two_Product(cex, dey, cexdey1, cexdey0);
  Two_Product(dex, cey, dexcey1, dexcey0);
  Two_Two_Diff(cexdey1, cexdey0, dexcey1, dexcey0, cd3, cd[2], cd[1], cd[0]);
  cd[3] = cd3;

  Two_Product(dex, aey, dexaey1, dexaey0);
  Two_Product(aex, dey, aexdey1, aexdey0);
  Two_Two_Diff(dexaey1, dexaey0, aexdey1, aexdey0, da3, da[2], da[1], da[0]);
  da[3] = da3;

  Two_Product(aex, cey, aexcey1, aexcey0);
  Two_Product(cex, aey, cexaey1, cexaey0);
  Two_Two_Diff(aexcey1, aexcey0, cexaey1, cexaey0, ac3, ac[2], ac[1], ac[0]);
  ac[3] = ac3;

  Two_Product(bex, dey, bexdey1, bexdey0);
  Two_Product(dex, bey, dexbey1, dexbey0);
  Two_Two_Diff(bexdey1, bexdey0, dexbey1, dexbey0, bd3, bd[2], bd[1], bd[0]);
  bd[3] = bd3;

  temp8alen = scale_expansion_zeroelim(4, cd, bez, temp8a);
  temp8blen = scale_expansion_zeroelim(4, bd, -cez, temp8b);
  temp8clen = scale_expansion_zeroelim(4, bc, dez, temp8c);
  temp16len = fast_expansion_sum_zeroelim(temp8alen, temp8a,
                                          temp8blen, temp8b, temp16);
  temp24len = fast_expansion_sum_zeroelim(temp8clen, temp8c,
                                          temp16len, temp16, temp24);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, aex, temp48);
  xlen = scale_expansion_zeroelim(temp48len, temp48, -aex, xdet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, aey, temp48);
  ylen = scale_expansion_zeroelim(temp48len, temp48, -aey, ydet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, aez, temp48);
  zlen = scale_expansion_zeroelim(temp48len, temp48, -aez, zdet);
  xylen = fast_expansion_sum_zeroelim(xlen, xdet, ylen, ydet, xydet);
  alen = fast_expansion_sum_zeroelim(xylen, xydet, zlen, zdet, adet);

  temp8alen = scale_expansion_zeroelim(4, da, cez, temp8a);
  temp8blen = scale_expansion_zeroelim(4, ac, dez, temp8b);
  temp8clen = scale_expansion_zeroelim(4, cd, aez, temp8c);
  temp16len = fast_expansion_sum_zeroelim(temp8alen, temp8a,
                                          temp8blen, temp8b, temp16);
  temp24len = fast_expansion_sum_zeroelim(temp8clen, temp8c,
                                          temp16len, temp16, temp24);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, bex, temp48);
  xlen = scale_expansion_zeroelim(temp48len, temp48, bex, xdet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, bey, temp48);
  ylen = scale_expansion_zeroelim(temp48len, temp48, bey, ydet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, bez, temp48);
  zlen = scale_expansion_zeroelim(temp48len, temp48, bez, zdet);
  xylen = fast_expansion_sum_zeroelim(xlen, xdet, ylen, ydet, xydet);
  blen = fast_expansion_sum_zeroelim(xylen, xydet, zlen, zdet, bdet);

  temp8alen = scale_expansion_zeroelim(4, ab, dez, temp8a);
  temp8blen = scale_expansion_zeroelim(4, bd, aez, temp8b);
  temp8clen = scale_expansion_zeroelim(4, da, bez, temp8c);
  temp16len = fast_expansion_sum_zeroelim(temp8alen, temp8a,
                                          temp8blen, temp8b, temp16);
  temp24len = fast_expansion_sum_zeroelim(temp8clen, temp8c,
                                          temp16len, temp16, temp24);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, cex, temp48);
  xlen = scale_expansion_zeroelim(temp48len, temp48, -cex, xdet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, cey, temp48);
  ylen = scale_expansion_zeroelim(temp48len, temp48, -cey, ydet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, cez, temp48);
  zlen = scale_expansion_zeroelim(temp48len, temp48, -cez, zdet);
  xylen = fast_expansion_sum_zeroelim(xlen, xdet, ylen, ydet, xydet);
  clen = fast_expansion_sum_zeroelim(xylen, xydet, zlen, zdet, cdet);

  temp8alen = scale_expansion_zeroelim(4, bc, aez, temp8a);
  temp8blen = scale_expansion_zeroelim(4, ac, -bez, temp8b);
  temp8clen = scale_expansion_zeroelim(4, ab, cez, temp8c);
  temp16len = fast_expansion_sum_zeroelim(temp8alen, temp8a,
                                          temp8blen, temp8b, temp16);
  temp24len = fast_expansion_sum_zeroelim(temp8clen, temp8c,
                                          temp16len, temp16, temp24);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, dex, temp48);
  xlen = scale_expansion_zeroelim(temp48len, temp48, dex, xdet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, dey, temp48);
  ylen = scale_expansion_zeroelim(temp48len, temp48, dey, ydet);
  temp48len = scale_expansion_zeroelim(temp24len, temp24, dez, temp48);
  zlen = scale_expansion_zeroelim(temp48len, temp48, dez, zdet);
  xylen = fast_expansion_sum_zeroelim(xlen, xdet, ylen, ydet, xydet);
  dlen = fast_expansion_sum_zeroelim(xylen, xydet, zlen, zdet, ddet);

  ablen = fast_expansion_sum_zeroelim(alen, adet, blen, bdet, abdet);
  cdlen = fast_expansion_sum_zeroelim(clen, cdet, dlen, ddet, cddet);
  finlength = fast_expansion_sum_zeroelim(ablen, abdet, cdlen, cddet, fin1);

  det = estimate(finlength, fin1);
  errbound = isperrboundB * permanent;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_B, det, errbound);
  SHEWCHUK_STAGE_B_EXPANSION_HIT(finlength, fin1);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_B);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_B)
    return det;
  }

  Two_Diff_Tail(pa[0], pe[0], aex, aextail);
  Two_Diff_Tail(pa[1], pe[1], aey, aeytail);
  Two_Diff_Tail(pa[2], pe[2], aez, aeztail);
  Two_Diff_Tail(pb[0], pe[0], bex, bextail);
  Two_Diff_Tail(pb[1], pe[1], bey, beytail);
  Two_Diff_Tail(pb[2], pe[2], bez, beztail);
  Two_Diff_Tail(pc[0], pe[0], cex, cextail);
  Two_Diff_Tail(pc[1], pe[1], cey, ceytail);
  Two_Diff_Tail(pc[2], pe[2], cez, ceztail);
  Two_Diff_Tail(pd[0], pe[0], dex, dextail);
  Two_Diff_Tail(pd[1], pe[1], dey, deytail);
  Two_Diff_Tail(pd[2], pe[2], dez, deztail);
  if ((aextail == 0.0) && (aeytail == 0.0) && (aeztail == 0.0)
      && (bextail == 0.0) && (beytail == 0.0) && (beztail == 0.0)
      && (cextail == 0.0) && (ceytail == 0.0) && (ceztail == 0.0)
      && (dextail == 0.0) && (deytail == 0.0) && (deztail == 0.0)) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_BX);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_BX)
    return det;
  }

  errbound = isperrboundC * permanent + resulterrbound * std::fabs(det);
  abeps = (aex * beytail + bey * aextail)
        - (aey * bextail + bex * aeytail);
  bceps = (bex * ceytail + cey * bextail)
        - (bey * cextail + cex * beytail);
  cdeps = (cex * deytail + dey * cextail)
        - (cey * dextail + dex * ceytail);
  daeps = (dex * aeytail + aey * dextail)
        - (dey * aextail + aex * deytail);
  aceps = (aex * ceytail + cey * aextail)
        - (aey * cextail + cex * aeytail);
  bdeps = (bex * deytail + dey * bextail)
        - (bey * dextail + dex * beytail);
  det += (((bex * bex + bey * bey + bez * bez)
           * ((cez * daeps + dez * aceps + aez * cdeps)
              + (ceztail * da3 + deztail * ac3 + aeztail * cd3))
           + (dex * dex + dey * dey + dez * dez)
           * ((aez * bceps - bez * aceps + cez * abeps)
              + (aeztail * bc3 - beztail * ac3 + ceztail * ab3)))
          - ((aex * aex + aey * aey + aez * aez)
           * ((bez * cdeps - cez * bdeps + dez * bceps)
              + (beztail * cd3 - ceztail * bd3 + deztail * bc3))
           + (cex * cex + cey * cey + cez * cez)
           * ((dez * abeps + aez * bdeps + bez * daeps)
              + (deztail * ab3 + aeztail * bd3 + beztail * da3))))
       + 2.0 * (((bex * bextail + bey * beytail + bez * beztail)
                 * (cez * da3 + dez * ac3 + aez * cd3)
                 + (dex * dextail + dey * deytail + dez * deztail)
                 * (aez * bc3 - bez * ac3 + cez * ab3))
                - ((aex * aextail + aey * aeytail + aez * aeztail)
                 * (bez * cd3 - cez * bd3 + dez * bc3)
                 + (cex * cextail + cey * ceytail + cez * ceztail)
                 * (dez * ab3 + aez * bd3 + bez * da3)));
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_C, det, errbound);
  if (std::fabs(det) >= errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_C);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_C)
    return det;
  }

  return insphere_wide_tier(pa, pb, pc, pd, pe);
}

// What runs when stage A cannot certify the sign: the exact integer stage
// (integer_stage.h), and behind it the adaptive stages B, Bx and C of 1996,
// unchanged. Not from 1996: the integer stage decides every input that fits
// its fast tiers AND every input outside the floating-point domain; it
// refuses, and the adaptive stages run, only inside that domain, where no
// operation of theirs overflows or underflows (docs/proofs/input-domain.md,
// section 5). What they do not decide either, the wide tier of the integer
// stage decides (insphere_wide_tier()).
// Out of line, so that stage A stays a small function without the frame of
// the adaptive stages.
SHEWCHUK_NOINLINE
double insphere_after_filter(const double *pa, const double *pb, const double *pc,
                             const double *pd, const double *pe, double permanent)
{
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign = integer_stage::insphere(pa, pb, pc, pd, pe);
  if (sign != integer_stage::refused) {
    if (sign == integer_stage::not_finite) {
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
      return not_a_number();
    }
    SHEWCHUK_INTEGER_STAGE_HIT();
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_I)
    return sign;
  }
#endif
  return insphereadapt(pa, pb, pc, pd, pe, permanent);
}

#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
// What runs when stage A certifies det but its guard does not hold (rare;
// never inlined, so that stage A does not pay for it). Inside the
// floating-point domain no operation of stage A overflowed or underflowed,
// so det is returned after all, as in 1996. Outside, the integer stage
// decides.
SHEWCHUK_NOINLINE double insphere_guard_failed(const double *pa, const double *pb, const double *pc,
                                               const double *pd, const double *pe, double det)
{
  SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_AFTER);
  const int sign =
      integer_stage::insphere(pa, pb, pc, pd, pe, integer_stage::Request::prefer_floating_point);
  if (sign == integer_stage::refused) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_RECHECKED);
    return det;
  }
  if (sign == integer_stage::not_finite) {
    SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_NOT_FINITE);
    return not_a_number();
  }
  SHEWCHUK_INTEGER_STAGE_HIT();
  return sign;
}
#endif

}  // namespace

/* predicates.c lines 4157-4262: insphere() */
double shewchuk_insphere(const double *pa, const double *pb, const double *pc,
                         const double *pd, const double *pe)
{
  double alift, blift, clift, dlift;
  double det;
  double permanent, errbound;

#if SHEWCHUK_FIRST_FILTER_ON_PAIRS
  // Not from 1996 in its form: the operations of the scalar code below, two
  // to a pair (see "The first filters on pairs"). A pair is written lane 0,
  // lane 1: x_ab is (aex, bex), bc_cd is (bc, cd), bexcey_cexdey is
  // (bexcey, cexdey). The points are taken in a circle, a b c d a: a pair
  // of two neighbours is then all that is needed, and the pairs of the
  // products and of the lifted coordinates are computed in the lanes in
  // which they are used.
  const Lanes e = load_xy(pe);
  const Lanes a = load_xy(pa) - e;  // (aex, aey)
  const Lanes b = load_xy(pb) - e;  // (bex, bey)
  const Lanes c = load_xy(pc) - e;  // (cex, cey)
  const Lanes d = load_xy(pd) - e;  // (dex, dey)
  const Lanes x_ab = low_low(a, b), y_ab = high_high(a, b);
  const Lanes x_bc = low_low(b, c), y_bc = high_high(b, c);
  const Lanes x_cd = low_low(c, d), y_cd = high_high(c, d);
  const Lanes x_da = low_low(d, a), y_da = high_high(d, a);
  const Lanes ez = lanes_of(pe[2], pe[2]);
  const Lanes z_ab = lanes_of(pa[2], pb[2]) - ez;  // (aez, bez)
  const Lanes z_cd = lanes_of(pc[2], pd[2]) - ez;  // (cez, dez)
  const Lanes z_bc = high_low(z_ab, z_cd);         // (bez, cez)
  const Lanes z_da = high_low(z_cd, z_ab);         // (dez, aez)

  const Lanes bexcey_cexdey = x_bc * y_cd, cexbey_dexcey = x_cd * y_bc;
  const Lanes bc_cd = bexcey_cexdey - cexbey_dexcey;
  const Lanes dexaey_aexbey = x_da * y_ab, aexdey_bexaey = x_ab * y_da;
  const Lanes da_ab = dexaey_aexbey - aexdey_bexaey;
  const Lanes aexcey_bexdey = x_ab * y_cd, cexaey_dexbey = x_cd * y_ab;
  const Lanes ac_bd = aexcey_bexdey - cexaey_dexbey;
  const Lanes ab_bc = high_low(da_ab, bc_cd);
  const Lanes cd_da = high_low(bc_cd, da_ab);

  const Lanes abc_bcd = z_ab * bc_cd - z_bc * ac_bd + z_cd * ab_bc;
  const Lanes cda_dab = z_cd * da_ab + z_da * ac_bd + z_ab * cd_da;

  const Lanes dlift_alift = x_da * x_da + y_da * y_da + z_da * z_da;
  const Lanes blift_clift = x_bc * x_bc + y_bc * y_bc + z_bc * z_bc;

  // det = (dlift * abc - clift * dab) + (blift * cda - alift * bcd): the four
  // products on pairs, the two differences and their sum on scalars (each
  // difference takes one lane 0 and one lane 1).
  const Lanes dliftabc_aliftbcd = dlift_alift * abc_bcd;
  const Lanes bliftcda_cliftdab = blift_clift * cda_dab;
  double dliftabc = dliftabc_aliftbcd[0], aliftbcd = dliftabc_aliftbcd[1];
  double bliftcda = bliftcda_cliftdab[0], cliftdab = bliftcda_cliftdab[1];
  SHEWCHUK_KEEP_SCALAR(dliftabc);
  SHEWCHUK_KEEP_SCALAR(aliftbcd);
  SHEWCHUK_KEEP_SCALAR(bliftcda);
  SHEWCHUK_KEEP_SCALAR(cliftdab);
  det = (dliftabc - cliftdab) + (bliftcda - aliftbcd);
  SHEWCHUK_ESTIMATE_COMES_FIRST();

  // bc_cd_plus is (bexceyplus + cexbeyplus, cexdeyplus + dexceyplus).
  const Lanes bc_cd_plus = absolute(bexcey_cexdey) + absolute(cexbey_dexcey);
  const Lanes da_ab_plus = absolute(dexaey_aexbey) + absolute(aexdey_bexaey);
  const Lanes ac_bd_plus = absolute(aexcey_bexdey) + absolute(cexaey_dexbey);
  const Lanes ab_bc_plus = high_low(da_ab_plus, bc_cd_plus);
  const Lanes cd_da_plus = high_low(bc_cd_plus, da_ab_plus);
  const Lanes z_ab_plus = absolute(z_ab), z_bc_plus = absolute(z_bc);
  const Lanes z_cd_plus = absolute(z_cd), z_da_plus = absolute(z_da);
  // The four terms of the permanent: (the one with dlift, the one with
  // alift) and (the one with blift, the one with clift).
  const Lanes dterm_aterm = (bc_cd_plus * z_ab_plus + ac_bd_plus * z_bc_plus
                             + ab_bc_plus * z_cd_plus) * dlift_alift;
  const Lanes bterm_cterm = (da_ab_plus * z_cd_plus + ac_bd_plus * z_da_plus
                             + cd_da_plus * z_ab_plus) * blift_clift;
  double dterm = dterm_aterm[0], aterm = dterm_aterm[1];
  double bterm = bterm_cterm[0], cterm = bterm_cterm[1];
  SHEWCHUK_KEEP_SCALAR(dterm);
  SHEWCHUK_KEEP_SCALAR(aterm);
  SHEWCHUK_KEEP_SCALAR(bterm);
  SHEWCHUK_KEEP_SCALAR(cterm);
  permanent = aterm + bterm + cterm + dterm;

  dlift = dlift_alift[0];
  alift = dlift_alift[1];
  blift = blift_clift[0];
  clift = blift_clift[1];
#else
  double aex, bex, cex, dex;
  double aey, bey, cey, dey;
  double aez, bez, cez, dez;
  double aexbey, bexaey, bexcey, cexbey, cexdey, dexcey, dexaey, aexdey;
  double aexcey, cexaey, bexdey, dexbey;
  double ab, bc, cd, da, ac, bd;
  double abc, bcd, cda, dab;
  double aezplus, bezplus, cezplus, dezplus;
  double aexbeyplus, bexaeyplus, bexceyplus, cexbeyplus;
  double cexdeyplus, dexceyplus, dexaeyplus, aexdeyplus;
  double aexceyplus, cexaeyplus, bexdeyplus, dexbeyplus;

  aex = pa[0] - pe[0];
  bex = pb[0] - pe[0];
  cex = pc[0] - pe[0];
  dex = pd[0] - pe[0];
  aey = pa[1] - pe[1];
  bey = pb[1] - pe[1];
  cey = pc[1] - pe[1];
  dey = pd[1] - pe[1];
  aez = pa[2] - pe[2];
  bez = pb[2] - pe[2];
  cez = pc[2] - pe[2];
  dez = pd[2] - pe[2];

  aexbey = aex * bey;
  bexaey = bex * aey;
  ab = aexbey - bexaey;
  bexcey = bex * cey;
  cexbey = cex * bey;
  bc = bexcey - cexbey;
  cexdey = cex * dey;
  dexcey = dex * cey;
  cd = cexdey - dexcey;
  dexaey = dex * aey;
  aexdey = aex * dey;
  da = dexaey - aexdey;

  aexcey = aex * cey;
  cexaey = cex * aey;
  ac = aexcey - cexaey;
  bexdey = bex * dey;
  dexbey = dex * bey;
  bd = bexdey - dexbey;

  abc = aez * bc - bez * ac + cez * ab;
  bcd = bez * cd - cez * bd + dez * bc;
  cda = cez * da + dez * ac + aez * cd;
  dab = dez * ab + aez * bd + bez * da;

  alift = aex * aex + aey * aey + aez * aez;
  blift = bex * bex + bey * bey + bez * bez;
  clift = cex * cex + cey * cey + cez * cez;
  dlift = dex * dex + dey * dey + dez * dez;

  det = (dlift * abc - clift * dab) + (blift * cda - alift * bcd);
  SHEWCHUK_ESTIMATE_COMES_FIRST();

  aezplus = std::fabs(aez);
  bezplus = std::fabs(bez);
  cezplus = std::fabs(cez);
  dezplus = std::fabs(dez);
  aexbeyplus = std::fabs(aexbey);
  bexaeyplus = std::fabs(bexaey);
  bexceyplus = std::fabs(bexcey);
  cexbeyplus = std::fabs(cexbey);
  cexdeyplus = std::fabs(cexdey);
  dexceyplus = std::fabs(dexcey);
  dexaeyplus = std::fabs(dexaey);
  aexdeyplus = std::fabs(aexdey);
  aexceyplus = std::fabs(aexcey);
  cexaeyplus = std::fabs(cexaey);
  bexdeyplus = std::fabs(bexdey);
  dexbeyplus = std::fabs(dexbey);
  permanent = ((cexdeyplus + dexceyplus) * bezplus
               + (dexbeyplus + bexdeyplus) * cezplus
               + (bexceyplus + cexbeyplus) * dezplus)
            * alift
            + ((dexaeyplus + aexdeyplus) * cezplus
               + (aexceyplus + cexaeyplus) * dezplus
               + (cexdeyplus + dexceyplus) * aezplus)
            * blift
            + ((aexbeyplus + bexaeyplus) * dezplus
               + (bexdeyplus + dexbeyplus) * aezplus
               + (dexaeyplus + aexdeyplus) * bezplus)
            * clift
            + ((bexceyplus + cexbeyplus) * aezplus
               + (cexaeyplus + aexceyplus) * bezplus
               + (aexbeyplus + bexaeyplus) * cezplus)
            * dlift;
#endif
  errbound = isperrboundA * permanent;
  SHEWCHUK_FILTER_HIT(SHEWCHUK_STAGE_A, det, errbound);
#ifdef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
  if (std::fabs(det) > errbound) {
    SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
    SHEWCHUK_UNLESS_HANDED_ON(SHEWCHUK_STAGE_A)
    return det;
  }
#else
  // Not from 1996: fabs(det) > errbound is tested on the bit patterns, and
  // det is returned only if, in addition, the guard of the filter holds
  // (filter_guard.h): then det, permanent and errbound are what an unbounded
  // exponent range would give, and the 1996 analysis applies. The guard reads
  // bit patterns and compares integers; coordinates are read from memory.
  if (guard::filter_certifies(det, errbound) SHEWCHUK_AND_NOT_HANDED_ON(SHEWCHUK_STAGE_A)) {
    // The four lifted coordinates bound all twelve differences, with far
    // fewer operations than testing the fifteen coordinates. Which form costs
    // less depends on what the compiler makes of the filter (measured, see
    // docs/benchmarking.md): clang adds the lifts up where they are, in
    // vector registers, which is cheaper there than taking them out one by
    // one; either form is a set of sums of squares in the sense of
    // holds_for_squares().
#if defined(__clang__)
    if (guard::holds_for_squares(guard::insphere_guard, errbound,
                                 (alift + blift) + (clift + dlift))) [[likely]] {
#else
    if (guard::holds_for_squares(guard::insphere_guard, errbound, alift, blift, clift,
                                 dlift)) [[likely]] {
#endif
      SHEWCHUK_STAGE_HIT(SHEWCHUK_STAGE_A);
      SHEWCHUK_PATH_HIT(SHEWCHUK_PATH_LEAF);
      return det;
    }
    return insphere_guard_failed(pa, pb, pc, pd, pe, det);
  }
#endif

  return insphere_after_filter(pa, pb, pc, pd, pe, permanent);
}

// ---------------------------------------------------------------------------
// The sign-returning interface. Not from 1996.
//
// The sign of the value the predicate returns, which is the exact sign for
// every finite input (docs/proofs/input-domain.md). A predicate returns a NaN
// exactly if a coordinate is not finite; a NaN compares false with
// everything, also with itself, and becomes SHEWCHUK_SIGN_NOT_FINITE here,
// never 0. These comparisons are in this translation unit on purpose: a
// caller compiled with -ffinite-math-only could not make them.
//
// A link-time optimizer can take them out of it again: it may inline a
// sign-returning function into its caller, and then compiles the comparisons
// as part of a function whose own flags say that no value is a NaN. Measured
// with a caller compiled with -O3 -ffast-math and the four functions
// inlinable (docs/exactness.md, "Callers' flags and link-time
// optimization"):
//   - Apple clang 21 (-flto=thin) inlined shewchuk_orient3d_sign(),
//     shewchuk_incircle_sign() and shewchuk_insphere_sign(). With the
//     conversion as a chain of comparisons, which is what it was until issue
//     #107, the comparison with zero that tells a NaN was gone from the
//     copy, and the three returned 0 for a NaN or infinite coordinate
//     (42,813 of 57,500 such calls did not return
//     SHEWCHUK_SIGN_NOT_FINITE). With the conversion as it is below, the
//     copy returns the right int, and the caller's own comparison of that
//     int with SHEWCHUK_SIGN_NOT_FINITE is decided at compile time: false,
//     for the same 42,813 calls (clang 21.1.8 on Linux gives the same
//     count);
//   - GCC 16 inlined all four. In a function of the caller that computes
//     with no double of its own the copy is right. In one that computes
//     with a double of its own and is marked `flatten` the copy is compiled
//     with the caller's flags: for every call with a NaN or infinite
//     coordinate the int was not SHEWCHUK_SIGN_NOT_FINITE, with the
//     conversion as it is and with the chain. Either copy can have the
//     first filter of its predicate in it, and GCC then fuses the
//     multiplications and additions of that filter unless the caller is
//     compiled with -ffp-contract=off;
//   - LLVM 22 inlined three, and every answer was right.
// The four functions are therefore SHEWCHUK_NOINLINE: no compiler measured
// inlines them by its own choice, and GCC not into a function marked
// `flatten` either, so their code stays what this translation unit made of
// it and a caller compares an int that a call returned. (clang with full
// -flto does inline them into a caller's function marked `flatten`, in
// spite of the attribute, and kept every comparison in the programs tried.)
// The attribute is needed with the conversion as it is, as it was with the
// chain: tests/test_lto_caller.cpp asks the four functions through such
// callers and fails without it with clang 21, and failed with GCC 16 for as
// long as its library was compiled for link-time optimization.
//
// With GCC that is no longer how the project builds this file. A link-time
// optimizer that inlines a function of this file into a caller compiles the
// copy as a part of the caller, and GCC with the caller's floating-point
// options: for the value-returning predicates that meant fused
// multiply-adds in a first filter, in a caller compiled with nothing but
// -O3 (issue #126; docs/exactness.md). So with GCC the build gives this
// file -fno-lto behind the options of the build (src/CMakeLists.txt, which
// says which options a consumer can still put behind it), and a link
// has nothing of it to inline. The attribute stays for the other compilers,
// and for a build with GCC that is not the project's.
// ---------------------------------------------------------------------------
#ifndef SHEWCHUK_PREDICATES_NO_INTEGER_STAGE
namespace {

// 1 if value > 0, -1 if value < 0, 0 if value == 0 (a zero of either sign),
// and SHEWCHUK_SIGN_NOT_FINITE otherwise, that is, for a NaN.
//
// One function, written three ways. Which way a compiler gets is a matter of
// the code it makes of it and of nothing else: each way returns the same int
// for every double (tests/test_sign_of_result.cpp requires it for every class
// of double, on every platform of the CI).
//
// The last way, a chain of `if`s, is what the function was for every
// compiler. GCC and clang turn it into conditional branches on the sign of
// the result: GCC in all four functions below, clang in
// shewchuk_orient2d_sign(), into which it inlines the predicate, and on
// x86-64 in all four. The sign of a determinant is what a branch predictor
// cannot know, so on random input every second call paid for a misprediction
// (docs/benchmarking.md, "The sign-returning functions").
//
// A form without a branch is not enough. A caller that branches on the sign
// waits for the int, so every operation between the comparison and the int
// delays that branch of the caller: arithmetic on three comparisons
// (`positive - negative + ...`) has no branch with any compiler and made a
// caller that branches slower than the chain did. What costs nothing either
// way is one comparison and an int that is two conditional selects away from
// it, and each compiler makes that of another form:
//
//   clang   one selection between two values that are ready together. Of
//           the chain it makes three selects in a row where it does not
//           branch.
//   GCC     three selections, of which the last that applies wins. GCC 16
//           makes two conditional selects of them on arm64. Earlier
//           versions make branches on the sign, as of the chain; on x86-64
//           GCC keeps one branch, on the parity flag, which only a NaN
//           takes. Of clang's form GCC makes a branch on the sign.
//   others  the chain, as before: nothing was measured there. (MSVC is one
//           reason more to leave it alone: with /fp:precise it compiles
//           `!(value <= 0.0)` as `value > 0.0`, which is wrong for a NaN.
//           No comparison of this function may be written negated.)
//
// cmake/CheckNoConditionalBranch.cmake reads the object code of the four
// functions below, where a form is known to have no branch: what a compiler
// makes of the conversion alone says nothing about what it makes of it
// behind an inlined predicate (of the chain, clang makes selects in the one
// place and branches in the other).
inline int sign_of_result(double value) noexcept
{
#if defined(__clang__)
  // Not above zero: -1 or 0. Above zero, or a NaN: 1 or
  // SHEWCHUK_SIGN_NOT_FINITE.
  static_assert(SHEWCHUK_SIGN_NOT_FINITE - 1 == 1,
                "a positive value must give +1: the form below is written for the constant 2");
  return value <= 0.0 ? -(value < 0.0) : SHEWCHUK_SIGN_NOT_FINITE - (value > 0.0);
#elif defined(__GNUC__)
  int sign = value == 0.0 ? 0 : SHEWCHUK_SIGN_NOT_FINITE;
  sign = value < 0.0 ? -1 : sign;
  sign = value > 0.0 ? 1 : sign;
  return sign;
#else
  if (value > 0.0) return 1;
  if (value < 0.0) return -1;
  if (value == 0.0) return 0;
  return SHEWCHUK_SIGN_NOT_FINITE;
#endif
}

}  // namespace

// Where the four functions below lie, with clang. Code placement only: no
// instruction of any function depends on it.
//
// clang emits the slow stages of the four predicates behind these four
// functions, so what the four take up decides where the slow stages lie in
// a 64-byte line, and what the slow stages cost depends on that by up to a
// percent. The conversion above is shorter than the chain it replaced. With
// shewchuk_orient2d_sign() defined behind the other three,
// shewchuk_insphere_sign() on a multiple of 32 bytes
// (SHEWCHUK_ALIGNED_INSPHERE_SIGN) and the other three on a multiple of 16
// (SHEWCHUK_ALIGNED_SIGN), the four take up exactly the bytes they took up
// with the chain, 384 with Apple clang 21 and 372 with LLVM 22: every other
// function of the object lies where it lay, and the change of the
// conversion is the only thing a measurement before and after it can see.
// That is what the order and the two numbers are for.
//
// It is a property of the code as it is today, on arm64, with these two
// compilers, and the attributes do not promise it: a change in front of the
// four functions moves them and what is behind them, as it always did, and
// the two numbers then fit no longer. That has happened once. Before the
// first filter of insphere was rewritten (issue #89) the numbers were 16
// for the three functions that call their predicate and 32 for
// shewchuk_orient2d_sign(); with the new filter in front the four functions
// start somewhere else, and the same attributes left every function behind
// them 16 bytes in front of its place. Whoever changes the code in front
// and wants the property again chooses them again: the block of the four
// must start where the object of the revision before has it and end where
// that object has it end (docs/benchmarking.md, "The sign-returning
// functions", says how the choice was made and what was measured).
//
// Of the layouts that have the property, 102 of the 15,000 orders and
// alignments of 4 to 64 bytes, this one was chosen for where a 4 KiB
// boundary can stand. The three functions that call their predicate are ten
// instructions each. Where such a function lies across two 64-byte lines, a
// link can put a 4 KiB boundary inside it, one link placement in 64, and
// shewchuk_orient3d_sign() and shewchuk_incircle_sign() then take a cycle
// more per call (measured with LLVM 22; with Apple clang, in another layout
// with the property, one such placement of shewchuk_orient3d_sign() read 3.7
// cycles more), while shewchuk_insphere_sign() takes what it takes anywhere.
// In this layout none of the three lies across two lines with Apple clang;
// with LLVM 22 all three do, and two of them pay for it. Two is the fewest
// that the property allows over both compilers. The library of main has
// such placements too.
//
// With clang on arm64 that is no longer one link placement in 64. The two
// products of the integer stage that start on a 512-byte boundary there
// (integer_stage.h) make the text of this object aligned to 512 bytes, so a
// link can put a 4 KiB boundary only a multiple of 512 bytes behind the
// start of the object, and none of the four functions lies across such a
// multiple: they start 80, 128, 192 and 240 bytes behind one with Apple
// clang 21 and 48, 96, 160 and 208 with LLVM 22, the last of them 212 bytes
// long. No link has a 4 KiB boundary inside one of the four, also not
// inside the three of LLVM 22 that lie across two 64-byte lines. That is
// again a property of today's code and no promise, and no test holds it: a
// change in front of the four functions that moves one of them across a
// multiple of 512 bytes gives it such a boundary in one link of eight
// (docs/benchmarking.md, "The sign-returning functions").
//
// What was tried first and is not done: each of the four on a 64-byte
// boundary. The code behind them moved by 52 bytes with Apple clang 21 and
// by 84 with LLVM 22, and rows of the slow stages in the standard suite read
// up to 1% higher, at nearly every link placement of the library
// (measured before issue #89). The reason for that alignment was one layout
// in which LLVM 22's shewchuk_orient3d_sign() takes 13.9 cycles per call on
// uniform input where it takes 11.1: the four functions in the order of the
// header, none aligned, which puts that function right behind
// shewchuk_orient2d_sign(), with its call as the last instruction of a
// 64-byte line. What makes that layout slow is not known (issue #120). It is
// not the place in the line: at each of the sixteen places, with its call
// the last instruction of a line among them, the function takes 11.1 cycles
// when it does not stand behind shewchuk_orient2d_sign(). The layout here is
// not that one, and each of the four functions was measured in it at
// sixteen link placements of the library.
//
// shewchuk_orient2d_sign() contains a copy of the first test of orient2d
// (see SHEWCHUK_ALIGNED_ENTRY for the runs in which the processor takes in
// instructions): 36 instructions up to the return, three runs. Behind an
// entry on a multiple of 16 bytes a 4 KiB boundary stands a multiple of 4
// instructions behind the entry, and by that count three runs stay three (a
// fourth takes a boundary 1 to 3, 17 to 19 or 33 to 35 instructions behind
// the entry). Measured at 64 link placements, one 4 KiB period: no
// placement is a cycle slower. tests/test_entry_alignment.cpp checks the two
// alignments.
//
// Not with GCC or any other compiler: there the four functions stand in the
// order of the header and none is aligned. GCC emits them behind everything
// else, so nothing depends on what they take up, and inlines the first
// filters into them (GCC 16 on arm64: of all four predicates, since the
// first filter of insphere is the one of issue #89); it was measured with
// the functions where that order puts them. (Before issue #89, in clang's
// order GCC's shewchuk_incircle_sign() lay somewhere else, and a caller that
// branches on its result read 1.05% slower than with the chain on one
// workload, where it read 0.8% slower in the header's order: the one
// difference was the function's address.) So shewchuk_orient2d_sign() is
// defined in one of two places, and its definition is written once, here:
#if defined(__clang__)
#define SHEWCHUK_ALIGNED_SIGN __attribute__((aligned(16)))
#define SHEWCHUK_ALIGNED_INSPHERE_SIGN __attribute__((aligned(32)))
#else
#define SHEWCHUK_ALIGNED_SIGN
#define SHEWCHUK_ALIGNED_INSPHERE_SIGN
#endif
#define SHEWCHUK_DEFINE_ORIENT2D_SIGN                                              \
  SHEWCHUK_NOINLINE SHEWCHUK_ALIGNED_SIGN                                          \
  int shewchuk_orient2d_sign(const double *pa, const double *pb, const double *pc) \
  {                                                                                \
    return sign_of_result(shewchuk_orient2d(pa, pb, pc));                          \
  }

#if !defined(__clang__)
SHEWCHUK_DEFINE_ORIENT2D_SIGN
#endif

SHEWCHUK_NOINLINE SHEWCHUK_ALIGNED_SIGN
int shewchuk_orient3d_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd)
{
  return sign_of_result(shewchuk_orient3d(pa, pb, pc, pd));
}

SHEWCHUK_NOINLINE SHEWCHUK_ALIGNED_SIGN
int shewchuk_incircle_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd)
{
  return sign_of_result(shewchuk_incircle(pa, pb, pc, pd));
}

SHEWCHUK_NOINLINE SHEWCHUK_ALIGNED_INSPHERE_SIGN
int shewchuk_insphere_sign(const double *pa, const double *pb, const double *pc,
                           const double *pd, const double *pe)
{
  return sign_of_result(shewchuk_insphere(pa, pb, pc, pd, pe));
}

#if defined(__clang__)
SHEWCHUK_DEFINE_ORIENT2D_SIGN
#endif
#endif

#ifdef SHEWCHUK_PREDICATES_TEST_HOOKS
// Test-only: the form of the first filters in this build (test_hooks.h).
const int shewchuk_hooked_first_filter_form = SHEWCHUK_FIRST_FILTER_FORM;

// Test-only exports of the internal expansion routines (test_hooks.h). They
// are handed pointers: the routines themselves, without the record of the
// lengths.
#undef fast_expansion_sum_zeroelim
#undef scale_expansion_zeroelim
int shewchuk_hooked_fast_expansion_sum_zeroelim(int elen, const double *e, int flen,
                                                const double *f, double *h)
{
  return fast_expansion_sum_zeroelim(elen, e, flen, f, h);
}

int shewchuk_hooked_scale_expansion_zeroelim(int elen, const double *e, double b, double *h)
{
  return scale_expansion_zeroelim(elen, e, b, h);
}

double shewchuk_hooked_estimate(int elen, const double *e)
{
  return estimate(elen, e);
}

// Test-only: stage D of orient2d on its own, with no stage in front of it.
double shewchuk_hooked_orient2d_stage_d(const double *pa, const double *pb, const double *pc)
{
  return orient2d_stage_d(pa[0], pa[1], pb[0], pb[1], pc[0], pc[1]);
}

// Test-only: the conversion of the sign-returning interface on its own, for
// any double. (Through the predicates it sees only the values they return.)
int shewchuk_hooked_sign_of_result(double value)
{
  return sign_of_result(value);
}
#endif
