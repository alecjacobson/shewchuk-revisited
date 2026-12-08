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
 *   - has such a switch for the first filter, the integer stage and stages
 *     B, Bx and C of orient3d, incircle and insphere;
 *   - records how many components the expansions of the stages of 1996 had,
 *     against the capacities of their arrays, and keeps the expansion that
 *     stage B of orient3d, incircle or insphere estimated, and the operands
 *     and the results of the three sums of stage D of orient2d;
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

/* The floating-point filters: stages A, B and C of every predicate (for
 * orient2d stage A is its first test, which is A0 and A in one).
 * Each time one of them is evaluated, whether or not it then certifies, it
 * stores its estimate of the determinant and the error bound it compares the
 * estimate with at the index of its stage (SHEWCHUK_STAGE_A, _B, _C), and
 * sets the bit `1 << stage` of shewchuk_hooked_filters_evaluated. Nothing
 * clears the bits: a test zeroes them before a call.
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
 * for one. (The arrays have unused slots at the stages without a filter.) */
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

/* The force-stage switch of orient3d, incircle and insphere, as the one of
 * orient2d above: a stage whose bit `1 << stage` is set in
 * shewchuk_hooked_pass_on runs as usual but does not decide, and sets its
 * bit in shewchuk_hooked_stages_certified where it would have decided.
 * Stages:
 *   SHEWCHUK_STAGE_A   the first filter. Its bit in
 *                      shewchuk_hooked_stages_certified says that the
 *                      comparison of the filter certified; the guard of the
 *                      filter is not part of it. Passed on, the call goes to
 *                      the integer stage, as a call that the filter does not
 *                      certify.
 *   SHEWCHUK_STAGE_I   the integer stage where it is asked first, behind the
 *                      first filter. It is asked, and if it returns a sign
 *                      the call goes on to stage B all the same.
 *   SHEWCHUK_STAGE_B, _BX, _C
 *                      the adaptive stages of 1996. What all three pass on is
 *                      decided by the integer stage, asked with the request
 *                      it cannot refuse, as in the shipped flow.
 * Zero, the default, is the shipped behaviour. With A and I set, stage B
 * sees every finite call; with B set as well, stage Bx does; and so on.
 *
 * UNLIKE THE SWITCH OF ORIENT2D, THIS ONE CHANGES WHERE A CALL MAY GO: with
 * SHEWCHUK_STAGE_I set, stages B, Bx and C run on input outside the
 * floating-point domain, which the library never lets them see. The proofs
 * do not entitle them to decide such a call, and they return wrong signs
 * there (the negative control of tests/test_forced_stages.cpp). Inside the
 * floating-point domain they are entitled at every width, also on the calls
 * that the shipped flow decides in front of them, and the returned value has
 * the exact sign.
 *
 * A coordinate that is not finite gives a NaN whatever the switch says. */
extern int shewchuk_hooked_pass_on;

/* The expansions of the stages of 1996 (stages B of orient3d, incircle and
 * insphere, stage D of orient2d). fast_expansion_sum_zeroelim() and
 * scale_expansion_zeroelim() write each of them into a local array of a
 * fixed capacity, and an array that is too small is written past its end
 * (docs/proofs/input-domain.md, section 5, "The capacities of the arrays").
 * Each time a predicate has had one of the two fill an array, the test-only
 * build looks for the capacity of that array in
 * shewchuk_hooked_expansion_capacity[0 .. shewchuk_hooked_expansion_slots),
 * appends it if it is not there, and keeps at the same index of
 * shewchuk_hooked_expansion_length the largest number of components that an
 * array of that capacity was filled with. Nothing sets the number of slots
 * back: a test zeroes it before a call. Within one predicate no two arrays
 * that are filled from different operands have the same capacity:
 *   orient3d   8 (adet, bdet, cdet), 16 (abdet), 24 (fin1)
 *   incircle   8 (axbc ...), 16 (axxbc ...), 32 (adet, bdet, cdet),
 *              64 (abdet), 96 (fin1)
 *   insphere   8 (temp8a, temp8b, temp8c), 16 (temp16), 24 (temp24),
 *              48 (temp48), 96 (xdet, ydet, zdet), 192 (xydet),
 *              288 (adet ... ddet), 576 (abdet, cddet), 1152 (fin1)
 *   orient2d   8 (C1), 12 (C2), 16 (D), stage D
 * The record is made after the array was written: a length above the
 * capacity says that the stack was written past the array. (The exported
 * routines below are called with pointers and record nothing.)
 *
 * Who reads it: tests/test_forced_stages.cpp, for orient3d, incircle and
 * insphere, and tests/test_orient2d_stage_d.cpp for the three arrays of
 * stage D of orient2d, on every case of the corpus. */
enum { SHEWCHUK_MAX_EXPANSION_SLOTS = 12 };
extern int shewchuk_hooked_expansion_slots;
extern int shewchuk_hooked_expansion_capacity[SHEWCHUK_MAX_EXPANSION_SLOTS];
extern int shewchuk_hooked_expansion_length[SHEWCHUK_MAX_EXPANSION_SLOTS];

/* The expansion that stage B of orient3d, incircle or insphere summed last:
 * the components of fin1, in the order of the array, and their number. Its
 * estimate is what the filter of stage B recorded. The claim of the 1996
 * paper is that the components add up to the determinant of the rounded
 * coordinate differences, exactly, and that they are in order of increasing
 * magnitude and strongly nonoverlapping (docs/proofs/stage-b-expansions.md).
 * Zero components: no call has reached such a stage B since the test set the
 * number to zero. */
enum { SHEWCHUK_MAX_STAGE_B_COMPONENTS = 1152 };
extern int shewchuk_hooked_stage_b_length;
extern double shewchuk_hooked_stage_b_expansion[SHEWCHUK_MAX_STAGE_B_COMPONENTS];

/* The seven expansions of stage D of orient2d: the operands and the results
 * of its three sums,
 *     C1 = B + u,   C2 = C1 + u',   D = C2 + u'',
 * each as the stage had it last: the components in the order of the array,
 * and their number. B and the three u are the four components of a
 * Two_Two_Diff, zeros among them; C1, C2 and D are what
 * fast_expansion_sum_zeroelim() wrote. The stage returns the last component
 * of D. What docs/proofs/fast-expansion-sum.md proves of them: the nonzero
 * components of B and of each u are in order of increasing magnitude and
 * nonadjacent; C1, C2 and D have the shape (S) of that page (in order,
 * nonoverlapping, and of two adjacent components the smaller is a power of
 * two that is not adjacent to the component below it); each sum is exact,
 * and D adds up to the determinant.
 *
 * Each time the stage has one of the seven, the test-only build sets the
 * bit `1 << which` of shewchuk_hooked_stage_d_kept. Nothing clears the bits:
 * a test zeroes them before a call. Who reads it:
 * tests/test_orient2d_stage_d.cpp. */
enum {
  SHEWCHUK_STAGE_D_B = 0,  /* the determinant of the rounded differences */
  SHEWCHUK_STAGE_D_U1 = 1, /* u: the tails of a's differences times b's differences */
  SHEWCHUK_STAGE_D_C1 = 2,
  SHEWCHUK_STAGE_D_U2 = 3, /* u': a's differences times the tails of b's */
  SHEWCHUK_STAGE_D_C2 = 4,
  SHEWCHUK_STAGE_D_U3 = 5, /* u'': tails times tails */
  SHEWCHUK_STAGE_D_D = 6,
  SHEWCHUK_STAGE_D_EXPANSIONS = 7,
  SHEWCHUK_MAX_STAGE_D_COMPONENTS = 16
};
extern int shewchuk_hooked_stage_d_kept;
extern int shewchuk_hooked_stage_d_length[SHEWCHUK_STAGE_D_EXPANSIONS];
extern double shewchuk_hooked_stage_d_expansion[SHEWCHUK_STAGE_D_EXPANSIONS]
                                               [SHEWCHUK_MAX_STAGE_D_COMPONENTS];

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
