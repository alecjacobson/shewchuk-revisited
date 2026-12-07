// Benchmark workloads: streams of predicate inputs, tagged by the stage that
// decides each input in the pristine reference.
//
// A workload draws cases from one or more generator families of the test
// corpus (tests/generators.h, looked up by name, so the benchmark and the
// exactness tests share one set of generators), runs each case through the
// stage-instrumented reference, and optionally keeps only the cases decided
// by one stage ("generate and classify"). Three kinds:
//
//   family    every case of one generator family, e.g. `uniform`;
//   stage     the cases of a family that one stage decides, e.g. `stage_B`;
//   mixture   cases drawn at random from several families with stated
//             probabilities, e.g. `mix_easy`.
//
// Those are the standard workloads, which every run measures. The opt-in
// workloads (`sliver...`, measured only when named) are a micro-benchmark of
// one class of input that no standard workload reaches: near-degenerate
// cases whose coordinates span more bits than the fast tiers of the
// library's integer stage hold (docs/benchmarking.md, "The sliver").
//
// Streams are deterministic (seeded from the workload name) and are produced
// chunk by chunk into a caller-owned buffer: no array of all inputs is ever
// stored, and no input is ever produced twice.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "generators.h"
#include "predicate_ids.h"
#include "stages.h"

namespace shewchuk_bench {

struct Component {
  const char* family;  // generator family in tests/generators.cpp
  double probability;  // of drawing the next candidate from this family
};

// A value of WorkloadSpec::stage_filter that is not a stage: keep the cases
// the library hands to its exact integer stage, that is, the cases the
// reference decides in a stage the integer stage comes before
// (integer_stage_precedes() in tests/width.h: B, Bx, C and D; for orient2d,
// D).
inline constexpr int REACHES_INTEGER_STAGE = -2;

struct WorkloadSpec {
  const char* name;
  const char* description;
  // Keep only the cases decided by this stage; -1 keeps every case;
  // REACHES_INTEGER_STAGE as above.
  int stage_filter;
  std::vector<Component> components;
  // Timed calls per predicate at scale 1 (0: not defined for the predicate).
  // Cheap stages get many calls; stages that cost thousands of cycles get
  // fewer, so that every workload takes a comparable time.
  long calls[shewchuk_test::NUM_PREDS];
  // Keep only the cases whose width (tests/width.h) is at least this.
  int min_width = 0;
  // After a case has been classified, every coordinate is multiplied by
  // 2^exponent_shift (exactly: a workload with a shift must draw from families
  // whose coordinates stay finite and normal under it). The sign of the
  // determinant is unchanged, so the checksum is still the reference's on the
  // unshifted case; the shifted case itself may be outside the range in which
  // the reference is exact.
  int exponent_shift = 0;
  // Not one of the standard workloads: measured only when named with
  // --workload.
  bool opt_in = false;
  // The workload whose stream of candidates this one draws (its own if
  // null): with the same components and filters, the same cases.
  const char* same_cases_as = nullptr;
  // Only for a Delaunay replay workload (delaunay_stream.h), which has no
  // components and takes its number of calls from the triangulation: the
  // dimension (2 or 3; 0 for every other workload), the point-set family and
  // the number of points at scale 1.
  int dimension = 0;
  const char* point_set = nullptr;
  long points = 0;
};

// All workloads, in a fixed order: the standard ones, then the opt-in ones.
const std::vector<WorkloadSpec>& all_workloads();

// Between workloads.cpp and widest_workloads.cpp, which together are the
// definition of all_workloads(): the workloads that workloads.cpp lists (the
// standard ones and the first opt-in ones), and the generator of the edge
// family of that name ("insphere/edge_span_..."; null if there is none),
// which the opt-in rows of widest_workloads.cpp draw from.
const std::vector<WorkloadSpec>& listed_workloads();
const shewchuk_test::Generator* find_edge_generator(const std::string& name);

// Deterministic stream of the cases of one workload for one predicate.
//
// Classification and timing are kept apart. prepare() makes a first pass over
// the stream with the stage-instrumented reference: it gathers the statistics
// and remembers which candidates the stage filter keeps. fill() then
// regenerates the same cases without calling any predicate. Classifying each
// chunk right before timing it would be simpler, but it measurably slows the
// timed calls down (about 0.5% to 1.5%): the instrumented copy executes the
// same branch patterns at other addresses and competes for the branch
// predictor.
class WorkloadStream {
 public:
  // Check ok() after construction: false if a generator family does not exist.
  WorkloadStream(const WorkloadSpec& spec, shewchuk_test::Pred pred, std::uint64_t seed);

  bool ok() const { return error_.empty(); }
  const std::string& error() const { return error_; }

  // Classifies the first `count` cases. Call once, before fill(). Returns
  // false, with error() set, if the stage filter rejects so many candidates
  // that the workload cannot be produced.
  bool prepare(std::size_t count);

  // Writes the next `count` cases (NUM_COORDS[pred] doubles each) to `out`.
  // Returns false, with error() set, beyond the prepared number of cases.
  bool fill(double* out, std::size_t count);

  // Statistics over the prepared cases.
  long cases() const { return cases_; }
  long candidates() const { return candidates_; }  // drawn, including rejected
  const long* stage_counts() const { return stage_counts_; }
  // Sum of the signs the reference returns: the checksum every exact
  // implementation must reproduce.
  long long reference_checksum() const { return reference_checksum_; }
  // Hash of every coordinate, in order.
  std::uint64_t input_hash() const { return input_hash_; }
  // For a workload with a minimum width: the narrowest and the widest case
  // (tests/width.h); 0 otherwise.
  int narrowest() const { return narrowest_; }
  int widest() const { return widest_; }

 private:
  // Draws the next candidate into c.
  void draw(shewchuk_test::Rng& rng, double* c) const;

  // Whether the workload keeps a candidate the reference decides in `stage`.
  bool keeps(const double* c, int stage) const;

  shewchuk_test::Pred pred_;
  int stage_filter_;
  int min_width_;
  int exponent_shift_;
  std::vector<const shewchuk_test::Generator*> generators_;
  std::vector<double> cumulative_;
  shewchuk_test::Rng rng_;  // state of the fill() pass
  std::string error_;
  // With a filter: whether each candidate, in order, is kept.
  std::vector<bool> kept_;
  std::size_t next_candidate_ = 0;
  long filled_ = 0;
  long cases_ = 0;
  long candidates_ = 0;
  long stage_counts_[shewchuk_test::NUM_STAGES] = {};
  long long reference_checksum_ = 0;
  std::uint64_t input_hash_ = 0x9E3779B97F4A7C15ull;
  int narrowest_ = 0, widest_ = 0;
};

}  // namespace shewchuk_bench
