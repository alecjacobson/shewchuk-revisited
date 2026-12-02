// An implementation whose four predicates hand every call to an object: the
// way the tests and the benchmark harness observe, record or replay the
// predicate calls of an algorithm (delaunay.h) that takes its predicates from
// the implementation table.
#pragma once

#include "implementations.h"
#include "predicate_ids.h"

namespace shewchuk_test {

class PredicateTap {
 public:
  virtual ~PredicateTap() = default;
  // One predicate call: `coords` is the flat coordinate array of
  // predicate_ids.h. Returns the value the caller is to see.
  virtual double call(Pred pred, const double* coords) = 0;
};

// The implementation "tap": forwards every call to the tap set last. Not
// thread-safe; there is one active tap per process.
const Implementation& tap_implementation();
void set_predicate_tap(PredicateTap* tap);

}  // namespace shewchuk_test
