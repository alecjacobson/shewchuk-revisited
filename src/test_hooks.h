/* Declarations of the test-only build of predicates.cpp.
 *
 * When predicates.cpp is compiled with SHEWCHUK_PREDICATES_TEST_HOOKS (only
 * the test suite does that, see tests/CMakeLists.txt) it
 *   - exports the four predicates as shewchuk_hooked_<name> instead of
 *     shewchuk_<name>, so that it can be linked next to the shipped library;
 *   - records in shewchuk_hooked_last_stage which stage decided each call
 *     and in shewchuk_hooked_last_path how the call got there;
 *   - records the estimate and the error bound of every floating-point
 *     filter it evaluates;
 *   - has a switch that makes stages of orient2d pass a call on instead of
 *     deciding it, and exports stage D of orient2d on its own;
 *   - exports the internal expansion routines for component-level tests,
 *     and the conversion of a predicate's value to the int of the
 *     sign-returning interface.
 * The shipped library contains none of this.
 *
 * Private header: not installed, not part of the public interface. */
#ifndef SHEWCHUK_SRC_TEST_HOOKS_H
#define SHEWCHUK_SRC_TEST_HOOKS_H

/* Stage numbers. tests/stages.h uses the same values (checked there). */
enum {
  /* orient2d only: the two products have opposite signs or one is zero. The
   * 1996 code returns on that before its first filter. The library has one
   * test for A0 and A; it reports A0 when that test decides a call of this
   * class and A when it decides any other call. */
  SHEWCHUK_STAGE_A0 = 0,
  SHEWCHUK_STAGE_A = 1,  /* first floating-point filter (errboundA) */
  SHEWCHUK_STAGE_B = 2,  /* second filter (errboundB) */
  SHEWCHUK_STAGE_BX = 3, /* all coordinate-difference tails are zero */
  SHEWCHUK_STAGE_C = 4,  /* third filter (errboundC) */
  SHEWCHUK_STAGE_D = 5,  /* fully exact (expansions); orient2d only */
  SHEWCHUK_STAGE_I = 6   /* exact integer stage (not in the 1996 code), any tier */
};

/* How a call got to the stage that decided it (the input-domain guard,
 * src/filter_guard.h). */
enum {
  /* The guard of the first test held. For orient3d, incircle and insphere
   * the first filter then decided the call; for orient2d the first test
   * decided it or handed it to stages B, C and what follows them. */
  SHEWCHUK_PATH_LEAF = 0,
  /* orient2d only: both products have a zero factor (stage A0). */
  SHEWCHUK_PATH_ZERO_PRODUCTS = 1,
  /* The first filter certified the sign but its guard did not hold; the
   * coordinates are inside the floating-point domain, so the filter's value
   * was returned after all (stage A or A0). */
  SHEWCHUK_PATH_RECHECKED = 2,
  /* Everything else behind the first filter: the integer stage, or the
   * adaptive floating-point stages inside the floating-point domain, or,
   * for orient3d, incircle and insphere, the wide tier of the integer stage
   * behind those stages (then the stage is SHEWCHUK_STAGE_I and the tier is
   * 33, as for a call the wide tier decides outside the domain). */
  SHEWCHUK_PATH_AFTER = 3,
  /* A coordinate is an infinity or a NaN; no stage is recorded. */
  SHEWCHUK_PATH_NOT_FINITE = 4
};

#ifdef __cplusplus
extern "C" {
#endif

/* Stage that decided the most recent predicate call, and how the call got
 * there. Not thread-safe. */
extern int shewchuk_hooked_last_stage;
extern int shewchuk_hooked_last_path;
/* The tier of the integer stage that decided the most recent call it decided:
 * 1 to 5 for the fast tiers, 33 for the wide tier. */
extern int shewchuk_hooked_last_integer_tier;

/* The floating-point filters: stage A of every predicate (for orient2d its
 * first test, which is A0 and A in one), and stages B and C of orient2d.
 * Each time one of them is evaluated, whether or not it then certifies, it
 * stores its estimate of the determinant and the error bound it compares the
 * estimate with at the index of its stage (SHEWCHUK_STAGE_A, _B, _C), and
 * sets the bit `1 << stage` of shewchuk_hooked_filters_evaluated. Nothing
 * clears the bits: a test zeroes them before a call. The filters of the
 * other stages of orient3d, incircle and insphere are not recorded.
 *
 * The values are what the filter computed, not what it may be trusted with:
 * outside the conditions under which the library uses a filter (its guard,
 * the floating-point domain) they can be the results of overflow and
 * underflow.
 *
 * The first test of orient2d is evaluated a second time, from the
 * coordinates again, in orient2d_outside_window(): for a call whose error
 * bound is outside the window of the first test and whose coordinates are
 * inside the floating-point domain. What that site compares is stored at the
 * index SHEWCHUK_FILTER_A_RECHECK, with its own bit, so that every
 * comparison of a filter has a record. That index is a slot of the record,
 * not a stage: it is above every stage number, so that it cannot be taken
 * for one. (The arrays have unused slots at the stages without a recorded
 * filter.) */
enum {
  SHEWCHUK_FILTER_A_RECHECK = SHEWCHUK_STAGE_I + 1,
  SHEWCHUK_NUM_FILTER_STAGES = SHEWCHUK_STAGE_I + 2
};
extern int shewchuk_hooked_filters_evaluated;
extern double shewchuk_hooked_filter_estimate[SHEWCHUK_NUM_FILTER_STAGES];
extern double shewchuk_hooked_filter_bound[SHEWCHUK_NUM_FILTER_STAGES];

/* The form of the first filters of this build (src/predicates.cpp, "The
 * first filters on pairs"): what the two-lane form applies to is the first
 * filter of insphere. */
enum {
  SHEWCHUK_FIRST_FILTER_SCALAR = 0,
  /* Two lanes of the compiler's vector type. */
  SHEWCHUK_FIRST_FILTER_PAIRS = 1,
  /* The source of the two-lane form on a struct of two doubles: what the
   * test-only build compiles where the compiler has no vector type. */
  SHEWCHUK_FIRST_FILTER_PAIRS_OF_SCALARS = 2
};
extern const int shewchuk_hooked_first_filter_form;

/* The force-stage switch, orient2d only. A stage of orient2d whose bit
 * `1 << stage` is set in shewchuk_hooked_orient2d_pass_on runs as usual but
 * does not decide: where it would return its value, the call goes on to
 * what follows the stage. So with SHEWCHUK_STAGE_A set, stage B sees every
 * call that orient2dadapt() may be given, not only those the first test
 * could not decide; with A, B and BX set, stage C does. Stages: A (the first
 * test, A0 and A alike, on each of its three ways out), B, BX, C. Zero, the
 * default, is the shipped behaviour.
 *
 * The switch changes which stage returns, never where a call may go: a call
 * outside the window of the first test and outside the floating-point domain
 * still goes to the integer stage. But a stage that a call is passed on to
 * can be one that the proofs do not entitle to decide it
 * (docs/proofs/input-domain.md covers stages B and C under the window only
 * for calls that the first test did not decide), so with the switch on, the
 * returned value is exact only for input inside the floating-point domain.
 *
 * Whether passed on or not, a stage that would have decided sets its bit in
 * shewchuk_hooked_stages_certified (again A for the first test). Nothing
 * clears the bits: a test zeroes them before a call. */
extern int shewchuk_hooked_orient2d_pass_on;
extern int shewchuk_hooked_stages_certified;

double shewchuk_hooked_orient2d(const double *pa, const double *pb, const double *pc);
double shewchuk_hooked_orient3d(const double *pa, const double *pb, const double *pc,
                                const double *pd);
double shewchuk_hooked_incircle(const double *pa, const double *pb, const double *pc,
                                const double *pd);
double shewchuk_hooked_insphere(const double *pa, const double *pb, const double *pc,
                                const double *pd, const double *pe);

/* The expansion routines the predicates are built from. */
int shewchuk_hooked_fast_expansion_sum_zeroelim(int elen, const double *e, int flen,
                                                const double *f, double *h);
int shewchuk_hooked_scale_expansion_zeroelim(int elen, const double *e, double b, double *h);
double shewchuk_hooked_estimate(int elen, const double *e);

/* Stage D of orient2d (the full determinant as an expansion) with no stage
 * in front of it: the sole decider. Exact only for input inside the
 * floating-point domain; the library runs it nowhere else. */
double shewchuk_hooked_orient2d_stage_d(const double *pa, const double *pb, const double *pc);

/* What a sign-returning function makes of the value its predicate returned
 * (sign_of_result() of predicates.cpp), for any double: +1, -1, 0, or
 * SHEWCHUK_SIGN_NOT_FINITE for a NaN. The predicates return only some
 * doubles (no infinity, no subnormal number, no signalling NaN), so a test
 * of the conversion on every class of double needs this way in. The function
 * is nothing but the conversion, so its object code shows how the compiler
 * translated it. */
int shewchuk_hooked_sign_of_result(double value);

#ifdef __cplusplus
}
#endif

#endif
