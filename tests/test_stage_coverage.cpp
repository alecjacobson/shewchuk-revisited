// Stage-coverage gate.
//
//   test_stage_coverage [tier] [reference|library]
//
// Runs the corpus through a stage-recording build, prints which stage decided
// how many cases, and fails unless every stage of every predicate is reached
// often enough. A corpus that never leaves the first filter would make every
// other exactness test meaningless.
//
// "reference" (the default) uses the instrumented copy of the pristine file.
//
// "library" uses the library's test-only build. The library has one stage the
// 1996 code lacks, the exact integer stage (I), and lacks stages the 1996
// code has: for orient3d, incircle and insphere the integer stage sits
// directly behind the first filter and is the last stage, there is no B, Bx,
// C or D. For orient2d it sits behind stage C (integer_stage_precedes() in
// width.h) and leaves the cases too wide for its fast tiers to stage D. So
// for the library the gate additionally requires, for every single case:
//   * decided in the reference by a stage before the integer stage: the same
//     stage in the library;
//   * otherwise stage I, in the tier the width selects (width.h): a fast tier
//     up to INTEGER_STAGE_MAX_WIDTH bits, the wide tier beyond, with the
//     width the test computes independently;
//   * except orient2d beyond that width: stage D, as in the reference.
// Stages B, Bx, C and D of orient3d, incircle and insphere must decide
// nothing. The wide tier (those three predicates) and stage D of orient2d see
// only cases wider than the fast tiers hold, which only the wide_span
// generator families produce, and the gate requires enough of them for each.
//
// The corpus is inside the exponent range of the 1996 paper, so the library's
// input-domain guard (src/filter_guard.h) must never be in its way: the gate
// also requires, for every single case, that
//   * a case the reference decides in its first test (A0, A) is decided by
//     the library's first test with its guard holding, without a detour
//     through the domain check. Two exceptions, both with the reference's
//     value: orient2d with two zero products, which leaves by a branch of
//     its own; and insphere where the first filter's value is returned after
//     the domain check ("rechecked"), which may happen in two kinds of case:
//     every coordinate is below 2^-100 in magnitude, so that the error bound
//     can be below the guard's floor (2^-683); or the coordinates span more than
//     253 bits (the wide_span and span_tier_5 families), so that the guard's
//     bound on the differences, cubed, can exceed the error bound. Within
//     each of the two kinds the recheck must stay the exception
//     (MAX_RECHECKED_... below);
//   * every case is inside the floating-point domain.
//
// Also checks that the stage-recording build returns exactly the values of
// the build it instruments (the pristine reference, or the shipped library),
// i.e. that the instrumentation is behavior-neutral.
#include <cstdio>
#include <cstring>
#include <string>

#include "check.h"
#include "corpus.h"
#include "generators.h"
#include "implementations.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

// Every stage must decide at least this share of its predicate's cases...
const double MIN_SHARE = 0.02;
// ...and at least this many cases in absolute terms.
const long MIN_COUNT = 200;
// Stage D of the library's orient2d and the wide tier of its integer stage
// only see cases too wide for the fast tiers, which only the wide_span
// generator families (and a few others) produce. Each must still decide at
// least this share of its predicate's cases, and MIN_COUNT cases.
const double MIN_FALL_THROUGH_SHARE = 0.005;
// insphere cases whose first filter certifies while its guard does not hold
// are "rechecked": the filter's value is returned after the domain check,
// which costs time and nothing else. On the corpus that is confined to two
// classes of case (see the top), and within each it must stay the exception:
// at most one in 4 of the tiny cases the reference decides in its first
// filter, and at most one in 100 of the very wide ones. Measured: 10.7% and
// 0.22% in the quick tier, 10.9% and 0.29% in the deep tier.
const long MAX_RECHECKED_TINY_DIVISOR = 4;
const long MAX_RECHECKED_VERY_WIDE_DIVISOR = 100;

bool stage_exists(int pred, int stage) { return stage != STAGE_A0 || pred == ORIENT2D; }

void print_row(const char* label, long cases, const long* counts, int num_stages) {
  std::printf("%-42s %8ld |", label, cases);
  for (int s = 0; s < num_stages; s++) std::printf(" %6.2f", 100.0 * counts[s] / cases);
  std::printf("\n");
}

}  // namespace

int main(int argc, char** argv) {
  const Tier* tier = find_tier(argc > 1 ? argv[1] : "quick");
  if (!tier) {
    std::printf("unknown tier '%s'\n", argv[1]);
    return 2;
  }
  const char* subject = argc > 2 ? argv[2] : "reference";
  const bool library = std::strcmp(subject, "library") == 0;
  if (!library && std::strcmp(subject, "reference") != 0) {
    std::printf("unknown subject '%s' (reference or library)\n", subject);
    return 2;
  }
  initialize_implementations();
  // The build whose values the stage-recording build must reproduce.
  const Implementation& uninstrumented =
      library ? *find_implementation("library") : reference_implementation();
  const int num_stages = library ? NUM_LIBRARY_STAGES : NUM_STAGES;

  long totals[NUM_PREDS][NUM_LIBRARY_STAGES] = {};
  long cases[NUM_PREDS] = {};
  long unrecorded = 0, value_differences = 0, stage_differences = 0;
  long path_differences = 0, zero_product_cases = 0;
  // insphere cases the reference decides in its first filter, by the class
  // that may be rechecked, and how many of each were.
  long tiny_cases = 0, very_wide_cases = 0, rechecked_tiny = 0, rechecked_very_wide = 0;
  // Cases the wide tier of the integer stage decided, and by the number of
  // limbs per coordinate difference it worked with.
  long wide_tier_cases[NUM_PREDS] = {};
  static long wide_tier_limbs_seen[NUM_PREDS][INTEGER_STAGE_WIDE_TIER + 1] = {};

  std::printf("Share of cases decided by each stage of the %s, in percent (tier %s)\n", subject,
              tier->name);
  std::printf("%-42s %8s |", "generator", "cases");
  for (int s = 0; s < num_stages; s++) std::printf(" %6s", STAGE_NAME[s]);
  std::printf("\n");
  const Generator* current = nullptr;
  long current_counts[NUM_LIBRARY_STAGES] = {}, current_cases = 0;
  auto flush = [&] {
    if (current) print_row(current->name.c_str(), current_cases, current_counts, num_stages);
    std::memset(current_counts, 0, sizeof current_counts);
    current_cases = 0;
  };

  for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* c) {
    if (&generator != current) {
      flush();
      current = &generator;
    }
    int stage = -1;
    double staged_value;
    if (library) {
      shewchuk_hooked_last_path = -1;
      shewchuk_hooked_last_integer_tier = -1;
      shewchuk_hooked_last_integer_width = -1;
      staged_value = staged_library_call(generator.pred, c, &stage);
      const int path = shewchuk_hooked_last_path;
      int reference_stage = -1;
      staged_reference_call(generator.pred, c, &reference_stage);
      // The path the library must take (see the top).
      bool expected_path;
      if (reference_stage == STAGE_A0 || reference_stage == STAGE_A) {
        expected_path = path == SHEWCHUK_PATH_LEAF;
        if (generator.pred == ORIENT2D && reference_stage == STAGE_A0 &&
            path == SHEWCHUK_PATH_ZERO_PRODUCTS) {
          expected_path = staged_value == 0.0;
          zero_product_cases++;
        }
        if (generator.pred == INSPHERE) {
          // The two classes of insphere case that may be rechecked.
          const bool tiny = extent_of(c, NUM_COORDS[INSPHERE]).highest <= -100;
          const bool very_wide = width_of(c, NUM_COORDS[INSPHERE]) > 253;
          const bool rechecked = path == SHEWCHUK_PATH_RECHECKED;
          if (tiny) {
            tiny_cases++;
            rechecked_tiny += rechecked;
          } else if (very_wide) {
            very_wide_cases++;
            rechecked_very_wide += rechecked;
          }
          if (rechecked) expected_path = tiny || very_wide;
        }
      } else if (generator.pred == ORIENT2D) {
        expected_path = path == SHEWCHUK_PATH_LEAF;
      } else {
        expected_path = path == SHEWCHUK_PATH_AFTER;
      }
      if (!in_floating_point_domain(generator.pred, c)) expected_path = false;
      if (!expected_path) {
        if (path_differences < 5) {
          std::printf("WRONG PATH in %s: path %d, stage %d, reference stage %d\n",
                      generator.name.c_str(), path, stage, reference_stage);
        }
        path_differences++;
      }
      // The stage the library must decide this case in (see the top), and
      // for the integer stage the tier and the width it worked with.
      const int width = width_of(c, NUM_COORDS[generator.pred]);
      const int expected_tier = expected_integer_tier(generator.pred, c);
      const bool by_integer_stage =
          integer_stage_precedes(generator.pred, reference_stage) && expected_tier != 0;
      const int expected_stage = by_integer_stage ? static_cast<int>(STAGE_I) : reference_stage;
      const bool right_tier = stage != STAGE_I ||
                              (shewchuk_hooked_last_integer_tier == expected_tier &&
                               shewchuk_hooked_last_integer_width == width);
      if (stage != expected_stage || !right_tier) {
        if (stage_differences < 5) {
          std::printf("WRONG STAGE in %s: decided by stage %d (integer tier %d at width %d), "
                      "expected stage %d (tier %d, width %d)\n",
                      generator.name.c_str(), stage, shewchuk_hooked_last_integer_tier,
                      shewchuk_hooked_last_integer_width, expected_stage, expected_tier, width);
        }
        stage_differences++;
      }
      if (stage == STAGE_I && expected_tier == INTEGER_STAGE_WIDE_TIER) {
        wide_tier_cases[generator.pred]++;
        wide_tier_limbs_seen[generator.pred][wide_tier_limbs(width)]++;
      }
    } else {
      staged_value = staged_reference_call(generator.pred, c, &stage);
    }
    const double value = uninstrumented.call(generator.pred, c);
    if (std::memcmp(&staged_value, &value, sizeof value) != 0) value_differences++;
    if (stage < 0 || stage >= num_stages) {
      unrecorded++;
      return;
    }
    totals[generator.pred][stage]++;
    cases[generator.pred]++;
    current_counts[stage]++;
    current_cases++;
  });
  flush();

  std::printf("\nStage distribution per predicate: cases (percent)\n");
  std::printf("%-9s %8s", "predicate", "cases");
  for (int s = 0; s < num_stages; s++) std::printf(" %15s", STAGE_NAME[s]);
  std::printf("\n");
  for (int p = 0; p < NUM_PREDS; p++) {
    std::printf("%-9s %8ld", PRED_NAME[p], cases[p]);
    for (int s = 0; s < num_stages; s++) {
      if (stage_exists(p, s)) {
        std::printf(" %7ld (%4.1f%%)", totals[p][s], 100.0 * totals[p][s] / cases[p]);
      } else {
        std::printf(" %15s", "-");
      }
    }
    std::printf("\n");
  }

  // The gate.
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int s = 0; s < num_stages; s++) {
      if (!stage_exists(p, s)) {
        CHECK(totals[p][s] == 0);
        continue;
      }
      // In the library, the stages behind stage I exist for orient2d only
      // (its stage D, the fall-through path).
      const bool behind_integer_stage = library && integer_stage_precedes(static_cast<Pred>(p), s);
      if (behind_integer_stage && p != ORIENT2D) {
        if (totals[p][s] != 0) {
          std::printf("STAGE THAT DOES NOT EXIST: %s stage %s decided %ld cases\n", PRED_NAME[p],
                      STAGE_NAME[s], totals[p][s]);
        }
        CHECK(totals[p][s] == 0);
        continue;
      }
      const double min_share = behind_integer_stage ? MIN_FALL_THROUGH_SHARE : MIN_SHARE;
      const bool enough = totals[p][s] >= MIN_COUNT && totals[p][s] >= min_share * cases[p];
      if (!enough) {
        std::printf("STAGE UNDER-COVERED: %s stage %s decided only %ld of %ld cases\n",
                    PRED_NAME[p], STAGE_NAME[s], totals[p][s], cases[p]);
      }
      CHECK(enough);
    }
  }
  if (unrecorded) std::printf("%ld calls returned without recording a stage\n", unrecorded);
  CHECK(unrecorded == 0);
  if (value_differences) {
    std::printf("%ld values differ between the stage-recording build and the build it "
                "instruments\n",
                value_differences);
  }
  CHECK(value_differences == 0);
  if (stage_differences) {
    std::printf("%ld cases are not decided by the stage the library must decide them in\n",
                stage_differences);
  }
  CHECK(stage_differences == 0);
  if (library) {
    std::printf("%ld cases took a path the input-domain guard must not send a corpus case on "
                "(%ld orient2d cases with two zero products left by their own branch; of the "
                "insphere cases the reference decides in its first filter, %ld of the %ld tiny "
                "ones and %ld of the %ld very wide ones were rechecked)\n",
                path_differences, zero_product_cases, rechecked_tiny, tiny_cases,
                rechecked_very_wide, very_wide_cases);
    // The recheck must stay the exception it is on in-range input, also
    // within the two classes it is confined to. Each class is its own
    // denominator, so the limits do not move when generator families that
    // have nothing to do with it are added or resized.
    CHECK(tiny_cases >= MIN_COUNT && very_wide_cases >= MIN_COUNT);
    CHECK(rechecked_tiny * MAX_RECHECKED_TINY_DIVISOR <= tiny_cases);
    CHECK(rechecked_very_wide * MAX_RECHECKED_VERY_WIDE_DIVISOR <= very_wide_cases);

    // The wide tier of the integer stage: the cases of orient3d, incircle
    // and insphere behind the first filter that are wider than the fast tiers
    // hold. For orient2d those go to stage D (the corpus is inside the
    // floating-point domain), so its wide tier decides nothing here.
    std::printf("\nCases the wide tier of the integer stage decided, by the number of limbs per "
                "coordinate difference it worked with\n");
    for (int p = 0; p < NUM_PREDS; p++) {
      std::printf("%-9s %8ld (%4.1f%%):", PRED_NAME[p], wide_tier_cases[p],
                  100.0 * wide_tier_cases[p] / cases[p]);
      for (int limbs = 1; limbs <= INTEGER_STAGE_WIDE_TIER; limbs++) {
        if (wide_tier_limbs_seen[p][limbs] != 0) {
          std::printf(" %ld with %d limbs", wide_tier_limbs_seen[p][limbs], limbs);
        }
      }
      std::printf("\n");
      if (p == ORIENT2D) {
        CHECK(wide_tier_cases[p] == 0);
      } else {
        CHECK(wide_tier_cases[p] >= MIN_COUNT);
        CHECK(wide_tier_cases[p] >= MIN_FALL_THROUGH_SHARE * cases[p]);
      }
    }
  }
  CHECK(path_differences == 0);
  return finish("stage coverage");
}
