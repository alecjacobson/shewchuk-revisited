// Delaunay replay workloads: the calls one predicate receives, in call order,
// while a point set is triangulated (tests/delaunay.h, tests/point_sets.h).
//
// A stream is produced the way the synthetic workloads are (workloads.h), in
// two passes that keep classification and timing apart:
//
//   trace   One run of the triangulation with the stage-instrumented
//           reference as its predicates. It records one byte per call: the
//           predicate, the sign it returned and the stage that decided it.
//   fill    A second run of the same triangulation in which no predicate is
//           evaluated: every call gets its sign from the trace, and the
//           arguments of the calls of the stream's predicate are written to
//           the caller's buffer, chunk by chunk.
//
// So the timed implementation never sees an input twice, no other predicate
// code runs between two timed chunks, and nothing larger than the trace (a
// byte per call) is stored.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "delaunay.h"
#include "implementations.h"
#include "predicate_ids.h"
#include "predicate_tap.h"
#include "stages.h"
#include "workloads.h"

namespace shewchuk_test {
// tests/insertion_orders.h, which only the file that orders points includes.
enum class InsertionOrder;
}  // namespace shewchuk_test

namespace shewchuk_bench {

// The suite "delaunay", in a fixed order: the synthetic workload `uniform`
// (measured in the same process, for comparison) and the replay workloads
// delaunay2d_<family> and delaunay3d_<family>.
const std::vector<WorkloadSpec>& delaunay_workloads();

// The number of points asked of the workload's point-set family at a scale
// (at least 64).
long delaunay_points(const WorkloadSpec& spec, double scale);

// The suite "delaunay" as bench_predicates measures it and delaunay_streams
// counts it: delaunay_workloads(), whose triangulations insert their points
// in the biased randomized order of tests/delaunay.h (a short walk), and
// behind them the long-walk workloads: the same triangulator on points in
// another insertion order (tests/insertion_orders.h), named
// delaunay<D>d_<family>_<order>. Defined in delaunay_orders.cpp, whose code
// lies behind all other code of a program: delaunay_workloads() stands in
// front of the timed loops, and a row more in its list would move them
// (docs/benchmarking.md, "The harness's own placement").
const std::vector<WorkloadSpec>& delaunay_suite();

// The insertion order of a Delaunay replay workload: InsertionOrder::Biased
// for every workload of delaunay_workloads().
shewchuk_test::InsertionOrder delaunay_order(const WorkloadSpec& spec);

// The order in which the triangulation of the workload inserts its `count`
// points: insertion_order() of tests/insertion_orders.h for delaunay_order().
// (The arguments stand where those of delaunay_insertion_order() stand, the
// workload in the place of its dimension: trace_delaunay() called that
// function here, and calls this one with as many instructions.)
std::vector<int> stream_insertion_order(const double* points, long count,
                                        const WorkloadSpec& spec, std::uint64_t seed);

// One recorded run of a triangulation.
struct DelaunayTrace {
  int dimension = 0;
  std::vector<double> points;
  std::vector<int> order;
  // One byte per predicate call, in call order: tape_pred(), tape_sign(),
  // tape_stage().
  std::vector<std::uint8_t> tape;
  long calls[shewchuk_test::NUM_PREDS] = {0, 0, 0, 0};
  shewchuk_test::DelaunayCounts counts;
};
inline std::uint8_t tape_entry(int pred, int sign, int stage) {
  return static_cast<std::uint8_t>((sign + 1) | (stage << 2) | (pred << 5));
}
inline int tape_sign(std::uint8_t entry) { return (entry & 3) - 1; }
inline int tape_stage(std::uint8_t entry) { return (entry >> 2) & 7; }
inline int tape_pred(std::uint8_t entry) { return entry >> 5; }

// Traces the triangulation of the workload's point set. With `classify` the
// predicates are the stage-instrumented reference and every call's stage is
// recorded; without it they are the library's test-only build (much faster on
// degenerate input) and the recorded stage is meaningless. The last traces
// are cached, so the two predicates of a workload share one. Returns null,
// with *error set, if the triangulation fails.
std::shared_ptr<const DelaunayTrace> trace_delaunay(const WorkloadSpec& spec, std::uint64_t seed,
                                                    double scale, bool classify,
                                                    std::string* error);

// The pseudo-implementation "recorded": every predicate returns the next sign
// of a trace and computes nothing. A triangulation driven by it does the
// triangulator's own work only.
const shewchuk_test::Implementation& recorded_implementation();
void set_recorded_tape(const std::vector<std::uint8_t>* tape);
// The number of calls answered since set_recorded_tape(), or -1 if a call did
// not match the tape (another predicate, or beyond its end).
long recorded_position();

// The calls of one predicate of a replay workload, as a stream with the
// interface of WorkloadStream.
class DelaunayStream : private shewchuk_test::PredicateTap {
 public:
  // `classify`: see trace_delaunay(). The timed stream classifies; the
  // warm-up stream does not need to.
  DelaunayStream(const WorkloadSpec& spec, shewchuk_test::Pred pred, std::uint64_t seed,
                 double scale, bool classify);
  ~DelaunayStream() override;

  bool ok() const { return error_.empty(); }
  const std::string& error() const { return error_; }

  // Traces the triangulation. Call once, first.
  bool trace();
  // The number of calls of the predicate in the whole triangulation, and how
  // many of them the first filter of the 1996 code does not decide (0 for a
  // stream that does not classify).
  long available() const { return trace_ ? trace_->calls[pred_] : 0; }
  long behind_first_filter() const { return behind_first_filter_; }
  // The points triangulated, and how many of them became vertices.
  long points() const { return trace_ ? static_cast<long>(trace_->order.size()) : 0; }
  long vertices() const { return trace_ ? trace_->counts.vertices : 0; }

  // Gathers the statistics of the first `count` calls. Call after trace(),
  // before fill().
  bool prepare(std::size_t count);
  // Writes the next `count` calls (NUM_COORDS[pred] doubles each) to `out`.
  bool fill(double* out, std::size_t count);
  // Passes over the next `count` calls.
  bool skip(std::size_t count);

  // Statistics over the prepared calls (candidates() equals cases(): there
  // is no stage filter).
  long cases() const { return cases_; }
  long candidates() const { return cases_; }
  const long* stage_counts() const { return stage_counts_; }
  long long reference_checksum() const { return reference_checksum_; }
  // Hash of every coordinate written by fill() so far, in order.
  std::uint64_t input_hash() const { return input_hash_; }
  // No Delaunay workload has a minimum width (WorkloadSpec::min_width): 0,
  // as WorkloadStream answers for a workload without one.
  int narrowest() const { return 0; }
  int widest() const { return 0; }

 private:
  double call(shewchuk_test::Pred pred, const double* coords) override;
  // Runs the replay triangulation until `count` calls are buffered.
  bool buffer(std::size_t count);

  const WorkloadSpec& spec_;
  shewchuk_test::Pred pred_;
  std::uint64_t seed_;
  double scale_;
  bool classify_;
  std::shared_ptr<const DelaunayTrace> trace_;
  std::unique_ptr<shewchuk_test::AnyDelaunay> replay_;
  std::size_t tape_position_ = 0;
  // Calls recorded by the replay and not handed out yet: coordinates from
  // buffer_begin_ on.
  std::vector<double> buffer_;
  std::size_t buffer_begin_ = 0;
  std::size_t to_skip_ = 0;
  std::string error_;
  long behind_first_filter_ = 0;
  long cases_ = 0;
  long handed_out_ = 0;
  long stage_counts_[shewchuk_test::NUM_STAGES] = {};
  long long reference_checksum_ = 0;
  std::uint64_t input_hash_ = 0x9E3779B97F4A7C15ull;
};

}  // namespace shewchuk_bench
