// orient2d: every stage on every case (force-stage mode).
//
//   test_orient2d_forced_stages [quick|deep]
//
// In the shipped flow a stage sees only the calls that the stages in front
// of it could not decide: stage B the near-degenerate calls the first test
// passes on, stage C what is left of those, stage D only calls that are, in
// addition, too wide for the integer stage. So a stage is never run on easy
// input, and the later a stage, the fewer and the more peculiar the inputs
// that test it. Here every stage of orient2d is run on every case:
//
//   D          the exact stage as the SOLE DECIDER:
//              shewchuk_hooked_orient2d_stage_d() calls it with nothing in
//              front of it. Its sign must be the oracle's.
//   B, Bx, C   with the force-stage switch of the test-only build
//              (shewchuk_hooked_orient2d_pass_on, src/test_hooks.h): the
//              first test and stages B, Bx and C all pass the call on, so
//              each sees every case and reports whether it would have
//              decided it. "Would decide" must imply that the sign of the
//              stage's estimate is the oracle's (Bx, the exit for difference
//              tails that are all zero, returns the estimate of stage B).
//   The call that all four pass on ends in the integer stage or in stage D,
//   and its sign must be exact as well.
// "Every case" is every case with a nonzero coordinate: a call with six
// zeros that the first test passes on is decided by the integer stage (it
// declines input inside the floating-point domain, but not that one).
//
// THE ERROR BOUNDS ON THE NEW CALLS. test_filter_soundness.cpp checks the
// claim of stages B and C,
//     |det - determinant| <= errbound + r * max(0, |det| - errbound)
// (hooked_filters.h), on the calls that reach them in the shipped flow. Here
// it is checked on the calls that do not. It is what makes "would decide"
// imply the right sign, so a stage that satisfies it on every case could
// stand on its own. On the calls the first test decides, the estimate of
// stage B is often far above its bound, and its error then exceeds the
// plain bound ccwerrboundB * detsum, by up to a third (the column
// "error > bound"): the rounding of estimate() is proportional to |det| and
// is not in the 1996 bound. It stays within the claim above, with room.
//
// The switch must change which stage returns and nothing else: every value
// a filter records in the forced call is bit for bit the one it records in
// the shipped flow, and the stage that decides in the shipped flow is the
// first one that reports "would decide" in the forced call.
//
// And a stage must decide on what its hook records: the first test and
// stages B and C report "would decide" exactly if the estimate and the
// bound they recorded pass the comparison of the source, |estimate| >=
// bound (hooked_filters.h, "the stage decides on what its hook records").
// Here that is checked on every case for every stage, not only on the calls
// that reach the stage.
//
// ENTITLEMENT. The proofs let stage D run only on input inside the
// floating-point domain, and stages B and C there or, under the window of
// the first test, on calls the first test did not decide
// (docs/proofs/input-domain.md, sections 4 and 5). Forced onto any other
// call a stage is outside its proof and is not entitled to decide it. So
// everything above is REQUIRED for input inside the floating-point domain:
// the whole corpus, and the part of a rescaled slice of it
// (hooked_filters.h) that is still inside. For the rest of the slice the
// stages are run all the same and nothing is required of them. The test
// counts how often they are wrong there and requires that stage D often is:
// that is what the domain test in front of it is for, and it shows that the
// comparisons of this test can fail.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "corpus.h"
#include "exact_determinant.h"
#include "generators.h"
#include "hooked_filters.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

const long SLICE_CASES_PER_GENERATOR = 25;
const int QUICK_ROTATION = 4, DEEP_ROTATION = 1;

// The first test and the three stages behind it all pass the call on.
const int PASS_ALL_ON = (1 << STAGE_A) | (1 << STAGE_B) | (1 << STAGE_BX) | (1 << STAGE_C);

// The order in which the stages of the library's orient2d are tried.
int position(int stage) {
  switch (stage) {
    case STAGE_A0:
    case STAGE_A: return 0;
    case STAGE_B: return 1;
    case STAGE_BX: return 2;
    case STAGE_C: return 3;
    case STAGE_I: return 4;
    case STAGE_D: return 5;
    default: return -1;
  }
}

// The stages that are forced: B, Bx, C, D.
const int FORCED[] = {STAGE_B, STAGE_BX, STAGE_C, STAGE_D};
const int NUM_FORCED = 4;

struct StageCount {
  long sees = 0;          // cases the stage was run on
  long decides = 0;       // of those: it would have decided
  long decides_new = 0;   // ... a case that does not reach it in the shipped flow
  long wrong = 0;         // it would have decided, with a sign that is not the oracle's
};

struct Totals {
  long cases = 0, all_zero = 0;
  StageCount stages[NUM_FORCED];
  // The claims of stages B and C on the calls that do not reach the stage
  // in the shipped flow.
  FilterRow new_calls[2];
  long not_seen = 0, switch_differences = 0, last_stage_failures = 0, wrong_signs = 0;
  long oracle_differences = 0;
  // Stages whose "would decide" is not the comparison of the values they
  // recorded, and how often each side of that comparison was seen.
  long decision_differences = 0, recorded_certify = 0, recorded_do_not = 0;
};

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// One orient2d case inside the floating-point domain, with every stage
// forced.
void examine(Totals& totals, const double* c, const char* where) {
  totals.cases++;
  bool all_zero = true;
  for (int i = 0; i < 6; i++) all_zero = all_zero && c[i] == 0.0;
  if (all_zero) totals.all_zero++;
  const int exact = oracle_sign(ORIENT2D, c);
  const ExactNumber determinant = exact_determinant(ORIENT2D, c);
  if (determinant.mantissa.sign() != exact) totals.oracle_differences++;

  const HookedCall shipped = hooked_call(ORIENT2D, c);
  const HookedCall forced = hooked_call(ORIENT2D, c, PASS_ALL_ON);
  const double stage_d = shewchuk_hooked_orient2d_stage_d(c, c + 2, c + 4);
  const int stage_d_recorded = shewchuk_hooked_last_stage;

  // The switch changes which stage returns and nothing else.
  bool same = position(shipped.stage) >= 0 && forced.saw(STAGE_A) && shipped.saw(STAGE_A);
  for (const int stage : FILTER_STAGES) {
    if (!shipped.saw(stage)) continue;
    same = same && forced.saw(stage) && same_bits(shipped.estimate[stage], forced.estimate[stage]) &&
           same_bits(shipped.bound[stage], forced.bound[stage]);
  }
  // The stage that decides in the shipped flow is the first that would have.
  const int first_stages[] = {STAGE_A, STAGE_B, STAGE_BX, STAGE_C};
  int first_position = 4;  // none of them: the integer stage or stage D
  for (int i = 3; i >= 0; i--) {
    if (forced.certifies(first_stages[i])) first_position = i;
  }
  same = same && (first_position < 4 ? position(shipped.stage) == first_position
                                     : position(shipped.stage) >= 4);
  // ... and it reports itself the same way in the shipped flow.
  same = same && shipped.certified == (first_position < 4 ? 1 << first_stages[first_position] : 0);
  if (!same) totals.switch_differences++;

  // A stage would decide exactly if the values it recorded certify.
  for (const int stage : {STAGE_A, STAGE_B, STAGE_C}) {
    if (!forced.saw(stage)) continue;
    const bool certify =
        recorded_values_certify(ORIENT2D, stage, forced.estimate[stage], forced.bound[stage]);
    (certify ? totals.recorded_certify : totals.recorded_do_not)++;
    if (forced.certifies(stage) != certify) {
      if (totals.decision_differences++ < 3) {
        std::printf("DECISION stage %s forced onto (%s): it %s, the estimate %a and the error "
                    "bound %a it recorded %s; input:",
                    STAGE_NAME[stage], where,
                    forced.certifies(stage) ? "would decide" : "would not decide",
                    forced.estimate[stage], forced.bound[stage],
                    certify ? "certify" : "do not certify");
        print_case(ORIENT2D, c);
      }
    }
  }

  // Every stage saw the case (unless it is six zeros), and the call that all
  // pass on ended behind stage C with the exact sign.
  if ((forced.saw(STAGE_B) && forced.saw(STAGE_C)) == all_zero) totals.not_seen++;
  if (forced.stage != STAGE_I && forced.stage != STAGE_D) totals.last_stage_failures++;
  if (stage_d_recorded != STAGE_D) totals.last_stage_failures++;
  if (!std::isfinite(forced.value) || sign_of(forced.value) != exact) totals.wrong_signs++;
  if (!std::isfinite(shipped.value) || sign_of(shipped.value) != exact) totals.wrong_signs++;

  for (int index = 0; index < NUM_FORCED; index++) {
    const int stage = FORCED[index];
    StageCount& count = totals.stages[index];
    bool decides;
    double value;
    if (stage == STAGE_D) {
      count.sees++;
      decides = true;
      value = stage_d;
    } else {
      // Bx tests the tails that stage B's products were formed from; it
      // sees a case if stage B does, and returns stage B's estimate.
      const int filter = stage == STAGE_C ? STAGE_C : STAGE_B;
      if (!forced.saw(filter)) continue;
      count.sees++;
      decides = forced.certifies(stage);
      value = forced.estimate[filter];
    }
    if (!decides) continue;
    count.decides++;
    if (position(shipped.stage) < position(stage)) count.decides_new++;
    if (!std::isfinite(value) || sign_of(value) != exact) {
      if (count.wrong++ < 3) {
        std::printf("WRONG SIGN from stage %s forced onto (%s):", STAGE_NAME[stage], where);
        print_case(ORIENT2D, c);
      }
    }
  }

  // The claims of stages B and C on the calls that are new to them.
  const int bounded[2] = {STAGE_B, STAGE_C};
  for (int index = 0; index < 2; index++) {
    const int stage = bounded[index];
    if (!forced.saw(stage) || position(shipped.stage) >= position(stage)) continue;
    check_filter(totals.new_calls[index], ORIENT2D, stage, forced.estimate[stage],
                 forced.bound[stage], determinant, where, c);
  }
}

void print_totals(const Totals& totals) {
  std::printf("%-5s %10s %13s %28s %11s\n", "stage", "sees", "would decide",
              "(new to it: not reached in", "wrong sign");
  std::printf("%-5s %10s %13s %28s\n", "", "", "", "the shipped flow)");
  for (int index = 0; index < NUM_FORCED; index++) {
    const StageCount& count = totals.stages[index];
    std::printf("%-5s %10ld %13ld %28ld %11ld\n", STAGE_NAME[FORCED[index]], count.sees,
                count.decides, count.decides_new, count.wrong);
  }
  std::printf("Stages whose \"would decide\" is not the comparison of the estimate and the "
              "bound they recorded: %ld\n(the recorded values certify on %ld evaluations of the "
              "first test and of stages B and C, and do\nnot on %ld)\n",
              totals.decision_differences, totals.recorded_certify, totals.recorded_do_not);
  std::printf("The error of the estimate against what the error bound allows, on the calls "
              "that do not reach the\nstage in the shipped flow:\n");
  print_filter_header();
  print_filter_row(ORIENT2D, "B", totals.new_calls[0]);
  print_filter_row(ORIENT2D, "C", totals.new_calls[1]);
}

}  // namespace

int main(int argc, char** argv) {
  const Tier* tier = find_tier(argc > 1 ? argv[1] : "quick");
  if (!tier) {
    std::printf("unknown tier '%s'\n", argv[1]);
    return 2;
  }
  const bool deep = std::strcmp(tier->name, "deep") == 0;

  // --- The corpus (inside the floating-point domain)
  Totals corpus;
  long corpus_outside_domain = 0;
  for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* c) {
    if (generator.pred != ORIENT2D) return;
    if (!in_floating_point_domain(ORIENT2D, c)) {
      corpus_outside_domain++;
      return;
    }
    examine(corpus, c, generator.name.c_str());
  });
  std::printf("orient2d, every stage on every case of the corpus (tier %s): %ld cases\n",
              tier->name, corpus.cases);
  print_totals(corpus);

  // --- The rescaled slice: inside the domain as above; outside it the
  // stages are not entitled to decide.
  Totals inside;
  long outside = 0, outside_wrong[NUM_FORCED] = {}, outside_library_wrong = 0;
  const std::vector<SliceCase> slice = corpus_slice(SLICE_CASES_PER_GENERATOR, ORIENT2D);
  for_each_rescaled_case(slice, deep ? DEEP_ROTATION : QUICK_ROTATION,
                         [&](const SliceCase& one, const double* c, bool) {
    if (in_floating_point_domain(ORIENT2D, c)) {
      examine(inside, c, one.generator);
      return;
    }
    outside++;
    const int exact = oracle_sign(ORIENT2D, c);
    const HookedCall forced = hooked_call(ORIENT2D, c, PASS_ALL_ON);
    const double stage_d = shewchuk_hooked_orient2d_stage_d(c, c + 2, c + 4);
    for (int index = 0; index < NUM_FORCED; index++) {
      const int stage = FORCED[index];
      const int filter = stage == STAGE_C ? STAGE_C : STAGE_B;
      const bool decides = stage == STAGE_D || (forced.saw(filter) && forced.certifies(stage));
      const double value = stage == STAGE_D ? stage_d : forced.estimate[filter];
      if (decides && (!std::isfinite(value) || sign_of(value) != exact)) outside_wrong[index]++;
    }
    // Where no stage is entitled, the library still is exact: the call that
    // all stages pass on is decided by the integer stage.
    if (forced.stage != STAGE_I || !std::isfinite(forced.value) ||
        sign_of(forced.value) != exact) {
      outside_library_wrong++;
    }
  });
  std::printf("\nThe rescaled slice, inside the floating-point domain: %ld cases\n", inside.cases);
  print_totals(inside);
  std::printf("\nThe rescaled slice, outside the floating-point domain: %ld cases. No stage is "
              "entitled to decide\nthem; forced onto them, a stage would have decided with a "
              "sign that is not the oracle's:\n",
              outside);
  for (int index = 0; index < NUM_FORCED; index++) {
    std::printf("  %-3s %ld\n", STAGE_NAME[FORCED[index]], outside_wrong[index]);
  }

  CHECK(corpus_outside_domain == 0);
  for (const Totals* totals : {&corpus, &inside}) {
    CHECK(totals->oracle_differences == 0);
    CHECK(totals->switch_differences == 0);
    CHECK(totals->decision_differences == 0);
    // Both sides of the comparison were seen, often.
    CHECK(totals->recorded_certify * 10 >= totals->cases);
    CHECK(totals->recorded_do_not * 10 >= totals->cases);
    CHECK(totals->not_seen == 0);
    CHECK(totals->last_stage_failures == 0);
    CHECK(totals->wrong_signs == 0);
    for (int index = 0; index < NUM_FORCED; index++) {
      const StageCount& count = totals->stages[index];
      CHECK(count.wrong == 0);
      // Every stage saw every case with a nonzero coordinate (stage D: all).
      CHECK(count.sees == totals->cases - (FORCED[index] == STAGE_D ? 0 : totals->all_zero));
    }
    CHECK(totals->new_calls[0].violations == 0 && totals->new_calls[1].violations == 0);
  }
  // On calls it never sees in the shipped flow, the error of stage B's
  // estimate does exceed the plain bound: the claim with its allowance is
  // the one to check.
  CHECK(corpus.new_calls[0].beyond_plain_bound > 0);
  // The point of the test: each stage decided many cases that never reach
  // it in the shipped flow.
  for (int index = 0; index < NUM_FORCED; index++) {
    CHECK(corpus.stages[index].decides_new * 10 >= corpus.cases);
  }
  CHECK(inside.cases >= 10000);
  // Negative control: outside its domain stage D is wrong, and often.
  CHECK(outside >= 10000);
  CHECK(outside_wrong[3] >= 1000);
  CHECK(outside_library_wrong == 0);
  return finish("orient2d: every stage, run on every case, decides only with the exact sign");
}
