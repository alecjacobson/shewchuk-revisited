// Inputs that drive each floating-point filter to its error bound: a fixed
// family of test_filter_soundness.cpp.
//
// PLACEHOLDER while the search is being developed.
#pragma once

#include "predicate_ids.h"
#include "stages.h"

namespace shewchuk_test {

// What a row is an extreme of. `share` is, by kind:
//   EXTREME_NEEDS       the share of its bound that the evaluation needs
//                       (FilterError::needed): the claim the test checks
//   EXTREME_UNDECIDED   |estimate - determinant| / bound of an evaluation on
//                       which the filter does not certify
//   EXTREME_WRONG_SIGN  |estimate| / bound of an estimate that has the sign
//                       the determinant does not have (or is not zero where
//                       the determinant is); the filter does not certify
enum ExtremeKind { EXTREME_NEEDS = 0, EXTREME_UNDECIDED = 1, EXTREME_WRONG_SIGN = 2 };
inline constexpr int NUM_EXTREME_KINDS = 3;

struct FilterExtreme {
  Pred pred;
  int stage;  // STAGE_A, STAGE_B or STAGE_C: the filter the row is aimed at
  ExtremeKind kind;
  double share;  // the share the search measured, rounded down
  double coords[MAX_COORDS];
};

inline constexpr FilterExtreme FILTER_EXTREMES[] = {
    {ORIENT2D, STAGE_A, EXTREME_UNDECIDED, 0.9999992,
     {0x1.0000004000004p+0, -0x1.0000004p+0, -0x1.0000002000001p+0, 0x1.0000001fffffep+0,
      -0x1.ffffep-54, -0x1.ffffep-54}},
};

}  // namespace shewchuk_test
