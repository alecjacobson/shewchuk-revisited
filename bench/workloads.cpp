#include "workloads.h"

#include <cmath>
#include <cstring>

#include "implementations.h"
#include "width.h"

namespace shewchuk_bench {

using namespace shewchuk_test;

// The workloads that are listed here; all_workloads() (widest_workloads.cpp)
// is this list and the rows for the widest widths behind it. This function
// is what all_workloads() was, instruction for instruction: its code stands
// in front of the timed loops of sign_kernel.cpp and of the library in the
// program, and a row more in its list would make it longer and move them
// (docs/benchmarking.md, "The harness's own placement"). So a new row goes
// into widest_workloads.cpp, whose code lies behind all of that.
const std::vector<WorkloadSpec>& listed_workloads() {
  const int none = -1;
  // The sliver: one past the widest fast tier of the library's integer stage.
  const int sliver_width = INTEGER_STAGE_MAX_WIDTH + 1;
  // The largest coordinates of the sliver families are below 2^202 and their
  // lowest set bits at 2^-457 or above; times 2^100 the largest exponent is
  // above 201, the limit of the floating-point domain, and nothing overflows
  // or becomes subnormal.
  const int sliver_shift = 100;
  // The wide_span families of the corpus, and the same at the edge of the
  // floating-point domain (tests/generators.cpp), in equal parts: exactly
  // degenerate cases, the same with every coordinate moved by up to two
  // ulps, and with one coordinate moved by up to 2^51 ulps.
  const std::vector<Component> wide_span = {{"wide_span_degenerate", 0.2},
                                            {"wide_span_degenerate_ulps", 0.2},
                                            {"wide_span_degenerate_one_coordinate", 0.2},
                                            {"wide_span_box", 0.2},
                                            {"wide_span_box_ulps", 0.2}};
  const std::vector<Component> widest_span = {{"widest_span_degenerate", 0.2},
                                              {"widest_span_degenerate_ulps", 0.2},
                                              {"widest_span_degenerate_one_coordinate", 0.2},
                                              {"widest_span_box", 0.2},
                                              {"widest_span_box_ulps", 0.2}};
  // Calls are listed as {orient2d, orient3d, incircle, insphere}.
  static const std::vector<WorkloadSpec> workloads = {
      // --- Whole generator families
      {"uniform",
       "coordinates uniform in [-1, 1): the first filter decides (orient2d: its sign test or "
       "its filter)",
       none, {{"uniform", 1.0}}, {1 << 21, 1 << 21, 1 << 21, 1 << 21}},
      {"wide_exponents", "every coordinate has its own binary exponent", none,
       {{"wide_exponents", 1.0}}, {1 << 21, 1 << 20, 1 << 18, 1 << 17}},
      {"near_degenerate",
       "an exactly degenerate real configuration (collinear, coplanar, cocircular, "
       "cospherical) rounded to doubles",
       none, {{"near_degenerate", 1.0}}, {1 << 19, 1 << 16, 1 << 15, 1 << 13}},
      {"degenerate_lattice",
       "exactly degenerate, coordinate differences exact (integer lattice, offset and scaled)",
       none, {{"degenerate_lattice", 1.0}}, {1 << 19, 1 << 16, 1 << 16, 1 << 15}},
      {"degenerate_53bit",
       "exactly degenerate, full 53-bit coordinates whose differences are not representable",
       none, {{"degenerate_53bit", 1.0}}, {1 << 19, 1 << 15, 1 << 14, 1 << 13}},

      // --- One stage each
      {"stage_A0", "uniform cases decided by the sign test before the filter (orient2d only)",
       STAGE_A0, {{"uniform", 1.0}}, {1 << 21, 0, 0, 0}},
      // For the other predicates every uniform case is a stage A case: use `uniform`.
      {"stage_A", "uniform cases decided by the first filter (orient2d only)", STAGE_A,
       {{"uniform", 1.0}}, {1 << 21, 0, 0, 0}},
      {"stage_B", "near-degenerate cases decided by the second filter", STAGE_B,
       {{"near_degenerate", 1.0}}, {1 << 19, 1 << 15, 1 << 15, 1 << 13}},
      {"stage_Bx", "near-degenerate cases that exit because every difference tail is zero",
       STAGE_BX, {{"near_degenerate", 1.0}}, {1 << 19, 1 << 16, 1 << 16, 1 << 15}},
      {"stage_C", "near-degenerate cases decided by the third filter", STAGE_C,
       {{"near_degenerate", 1.0}}, {1 << 19, 1 << 16, 1 << 15, 1 << 13}},
      {"stage_D",
       "mixed-magnitude cases a tiny displacement away from degenerate, decided by the exact "
       "stage",
       STAGE_D, {{"mixed_magnitudes", 1.0}}, {1 << 19, 1 << 15, 1 << 14, 1 << 13}},

      // --- Mixtures (probabilities per call, drawn independently)
      {"mix_easy", "98% uniform, 2% near_degenerate: mostly general position", none,
       {{"uniform", 0.98}, {"near_degenerate", 0.02}}, {1 << 20, 1 << 20, 1 << 19, 1 << 18}},
      {"mix_grid", "93% uniform, 7% degenerate_lattice: grid-like input with exact ties", none,
       {{"uniform", 0.93}, {"degenerate_lattice", 0.07}}, {1 << 20, 1 << 20, 1 << 19, 1 << 18}},
      {"mix_surface", "40% uniform, 60% near_degenerate: points sampled on a curve or surface",
       none, {{"uniform", 0.40}, {"near_degenerate", 0.60}}, {1 << 19, 1 << 17, 1 << 15, 1 << 14}},

      // --- Opt-in: the sliver (docs/benchmarking.md). Near-degenerate cases
      // wider than the fast tiers of the library's integer stage hold (318
      // bits or more) that the first filter leaves open, inside the
      // floating-point domain. The integer stage declines them for their
      // width, and the library decides them as the 1996 code does in its
      // stages B, Bx and C, and where those leave a call open, in the wide
      // tier of the integer stage, which stands where stage D of 1996 stood
      // (orient2d, whose sliver is all stage D: in its stage D of 1996). No
      // standard workload contains one. The rows for the widest widths by
      // stage (`sliver_widest_B` and so on, `sliver_edge...`) are in
      // widest_workloads.cpp.
      {"sliver",
       "near-degenerate cases 318 to 347 bits wide that the first filter (orient2d: stages A "
       "to C) leaves open",
       REACHES_INTEGER_STAGE, wide_span, {1 << 15, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0,
       true},
      {"sliver_B", "the sliver cases the reference decides in its second filter", STAGE_B,
       wide_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_Bx", "the sliver cases the reference decides because every difference tail is zero",
       STAGE_BX, wide_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_C", "the sliver cases the reference decides in its third filter", STAGE_C,
       wide_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_D", "the sliver cases the reference decides in its exact stage", STAGE_D,
       wide_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_shifted",
       "the cases of `sliver` times 2^100, which puts them outside the floating-point domain",
       REACHES_INTEGER_STAGE, wide_span, {1 << 15, 1 << 13, 1 << 13, 1 << 12}, sliver_width,
       sliver_shift, true, "sliver"},
      {"sliver_widest",
       "the same kind of case about as wide as the floating-point domain allows: 632 to 654 "
       "bits (orient2d), 479 to 501 (orient3d), 399 to 422 (incircle), 358 to 376 (insphere)",
       REACHES_INTEGER_STAGE, widest_span, {1 << 15, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0,
       true},
      {"sliver_widest_shifted",
       "the cases of `sliver_widest` times 2^100, which puts them outside the floating-point "
       "domain",
       REACHES_INTEGER_STAGE, widest_span, {1 << 15, 1 << 13, 1 << 13, 1 << 12}, sliver_width,
       sliver_shift, true, "sliver_widest"},
  };
  return workloads;
}

namespace {

// A corpus family, or one of the benchmark-only families.
const Generator* find_generator(Pred pred, const char* family) {
  const std::string name = std::string(PRED_NAME[pred]) + "/" + family;
  for (const Generator& generator : all_generators()) {
    if (generator.name == name) return &generator;
  }
  for (const Generator& generator : widest_span_generators()) {
    if (generator.name == name) return &generator;
  }
  return find_edge_generator(name);
}

std::uint64_t stream_seed(const WorkloadSpec& spec, Pred pred, std::uint64_t seed) {
  Hash64 hash;
  for (const char* ch = PRED_NAME[pred]; *ch; ch++) hash.add(static_cast<unsigned char>(*ch));
  hash.add('/');
  const char* name = spec.same_cases_as ? spec.same_cases_as : spec.name;
  for (const char* ch = name; *ch; ch++) hash.add(static_cast<unsigned char>(*ch));
  hash.add(seed);
  return hash.value();
}

// After this many consecutive rejected candidates the stage filter is taken
// to be unsatisfiable.
const long MAX_CONSECUTIVE_REJECTIONS = 20'000'000;

}  // namespace

WorkloadStream::WorkloadStream(const WorkloadSpec& spec, Pred pred, std::uint64_t seed)
    : pred_(pred),
      stage_filter_(spec.stage_filter),
      min_width_(spec.min_width),
      exponent_shift_(spec.exponent_shift),
      rng_(stream_seed(spec, pred, seed)) {
  double total = 0.0;
  for (const Component& component : spec.components) {
    const Generator* generator = find_generator(pred, component.family);
    if (!generator) {
      error_ = std::string("workload ") + spec.name + ": no generator family '" +
               component.family + "' for " + PRED_NAME[pred];
      return;
    }
    generators_.push_back(generator);
    total += component.probability;
    cumulative_.push_back(total);
  }
  if (generators_.empty() || total < 0.999999 || total > 1.000001) {
    error_ = std::string("workload ") + spec.name + ": component probabilities must sum to 1";
  }
}

void WorkloadStream::draw(Rng& rng, double* c) const {
  std::size_t which = 0;
  if (generators_.size() > 1) {
    const double u = rng.unit();
    while (which + 1 < generators_.size() && u >= cumulative_[which]) which++;
  }
  generators_[which]->fn(rng, c);
}

bool WorkloadStream::keeps(const double* c, int stage) const {
  if (stage_filter_ == REACHES_INTEGER_STAGE) {
    if (!integer_stage_precedes(pred_, stage)) return false;
  } else if (stage_filter_ >= 0 && stage != stage_filter_) {
    return false;
  }
  if (min_width_ == 0) return true;
  // A wide case is classified by the reference, and the signs the reference
  // returns are the workload's checksum. The reference is only known to be
  // exact inside the floating-point domain: docs/proofs/input-domain.md,
  // section 5, Theorem 3 for the stages that the library has kept, and "The
  // 1996 code as a witness" for its stage D of orient3d, incircle and
  // insphere, which the library has not and which decides a quarter to a
  // third of these cases. Every family a workload with a minimum width draws
  // from stays inside by construction.
  return width_of(c, NUM_COORDS[pred_]) >= min_width_ && in_floating_point_domain(pred_, c);
}

bool WorkloadStream::prepare(std::size_t count) {
  if (!ok()) return false;
  const int num_coords = NUM_COORDS[pred_];
  const bool filtered = stage_filter_ != -1 || min_width_ != 0;
  Rng rng = rng_;  // fill() replays the same stream
  long rejections = 0;
  for (std::size_t produced = 0; produced < count;) {
    double c[MAX_COORDS];
    draw(rng, c);
    candidates_++;
    int stage = -1;
    const double value = staged_reference_call(pred_, c, &stage);
    if (stage < 0 || stage >= NUM_STAGES) {
      error_ = "the instrumented reference returned without recording a stage";
      return false;
    }
    if (filtered) {
      const bool keep = keeps(c, stage);
      kept_.push_back(keep);
      if (!keep) {
        if (++rejections > MAX_CONSECUTIVE_REJECTIONS) {
          error_ = "no case passed the workload's filter in 20 million candidates";
          return false;
        }
        continue;
      }
      rejections = 0;
    }
    if (min_width_ != 0) {
      const int width = width_of(c, num_coords);
      if (narrowest_ == 0 || width < narrowest_) narrowest_ = width;
      if (width > widest_) widest_ = width;
    }
    if (exponent_shift_ != 0) {
      // The reference classified the case above, inside the range in which
      // it is exact. What is timed (and hashed) is the shifted case.
      for (int i = 0; i < num_coords; i++) {
        const double shifted = std::ldexp(c[i], exponent_shift_);
        if (std::ldexp(shifted, -exponent_shift_) != c[i] ||
            (shifted != 0.0 && !std::isnormal(shifted))) {
          error_ = "the workload's exponent shift is not exact on its cases";
          return false;
        }
        c[i] = shifted;
      }
    }
    stage_counts_[stage]++;
    reference_checksum_ += sign_of(value);
    for (int i = 0; i < num_coords; i++) {
      std::uint64_t bits;
      std::memcpy(&bits, &c[i], sizeof bits);
      input_hash_ = (input_hash_ ^ bits) * 0x9FB21C651E98DF25ull;
      input_hash_ ^= input_hash_ >> 32;
    }
    cases_++;
    produced++;
  }
  return true;
}

bool WorkloadStream::fill(double* out, std::size_t count) {
  if (!ok()) return false;
  if (filled_ + static_cast<long>(count) > cases_) {
    error_ = "fill() beyond the prepared number of cases";
    return false;
  }
  const int num_coords = NUM_COORDS[pred_];
  const bool filtered = stage_filter_ != -1 || min_width_ != 0;
  for (std::size_t produced = 0; produced < count;) {
    double* c = out + produced * num_coords;
    draw(rng_, c);
    if (filtered && !kept_[next_candidate_++]) continue;
    if (exponent_shift_ != 0) {
      for (int i = 0; i < num_coords; i++) c[i] = std::ldexp(c[i], exponent_shift_);
    }
    produced++;
  }
  filled_ += static_cast<long>(count);
  return true;
}

}  // namespace shewchuk_bench
