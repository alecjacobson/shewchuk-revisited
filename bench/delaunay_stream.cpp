#include "delaunay_stream.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "point_sets.h"

namespace shewchuk_bench {

using namespace shewchuk_test;

const std::vector<WorkloadSpec>& delaunay_workloads() {
  const int none = -1;
  static const std::vector<WorkloadSpec> workloads = [] {
    std::vector<WorkloadSpec> list;
    // The synthetic reference point, measured in the same process.
    for (const WorkloadSpec& workload : all_workloads()) {
      if (std::strcmp(workload.name, "uniform") == 0) list.push_back(workload);
    }
    // name, description, points at scale 1. The sizes keep every workload at
    // a few seconds for the 1996 code; the sets whose every test is nearly
    // degenerate (circle, sphere) are small, and are slow per point.
    const auto add = [&](int dimension, const char* name, const char* family, long points,
                         const char* description) {
      WorkloadSpec workload = {name, description, none, {}, {0, 0, 0, 0}};
      workload.calls[dimension == 2 ? ORIENT2D : ORIENT3D] = 1;
      workload.calls[dimension == 2 ? INCIRCLE : INSPHERE] = 1;
      workload.dimension = dimension;
      workload.point_set = family;
      workload.points = points;
      list.push_back(workload);
    };
    add(2, "delaunay2d_uniform", "uniform", 500000,
        "Delaunay triangulation of points uniform in the unit square");
    add(2, "delaunay2d_grid", "grid", 500000,
        "Delaunay triangulation of an integer grid (exactly cocircular points)");
    add(2, "delaunay2d_jittered_grid", "jittered_grid", 500000,
        "Delaunay triangulation of an integer grid moved by up to 0.001 of its spacing");
    add(2, "delaunay2d_rotated_grid", "rotated_grid", 500000,
        "Delaunay triangulation of a rotated grid rounded to doubles (cocircular up to rounding)");
    add(2, "delaunay2d_circle", "circle", 50000,
        "Delaunay triangulation of points on a circle, rounded to doubles");
    add(2, "delaunay2d_clusters", "clusters", 500000,
        "Delaunay triangulation of eight clusters with diameters from 1 down to 2^-42");
    add(3, "delaunay3d_uniform", "uniform", 100000,
        "Delaunay triangulation of points uniform in the unit cube");
    add(3, "delaunay3d_grid", "grid", 100000,
        "Delaunay triangulation of an integer grid (exactly cospherical points)");
    add(3, "delaunay3d_jittered_grid", "jittered_grid", 100000,
        "Delaunay triangulation of an integer grid moved by up to 0.001 of its spacing");
    add(3, "delaunay3d_rotated_grid", "rotated_grid", 100000,
        "Delaunay triangulation of a rotated grid rounded to doubles (cospherical up to rounding)");
    add(3, "delaunay3d_sphere", "sphere", 5000,
        "Delaunay triangulation of points on a sphere, rounded to doubles");
    add(3, "delaunay3d_clusters", "clusters", 100000,
        "Delaunay triangulation of eight clusters with diameters from 1 down to 2^-42");
    return list;
  }();
  return workloads;
}

long delaunay_points(const WorkloadSpec& spec, double scale) {
  return std::max(64L, std::lround(static_cast<double>(spec.points) * scale));
}

// ---------------------------------------------------------------------------
// Tracing
// ---------------------------------------------------------------------------

namespace {

class Tracer : public PredicateTap {
 public:
  Tracer(DelaunayTrace* trace, bool classify)
      : trace_(trace), classify_(classify), hooked_(*find_implementation("library_hooked")) {}
  double call(Pred pred, const double* coords) override {
    int stage = 0;
    const double value =
        classify_ ? staged_reference_call(pred, coords, &stage) : hooked_.call(pred, coords);
    trace_->tape.push_back(tape_entry(pred, sign_of(value), stage));
    trace_->calls[pred]++;
    return value;
  }

 private:
  DelaunayTrace* trace_;
  bool classify_;
  const Implementation& hooked_;
};

struct CachedTrace {
  std::string name;
  std::uint64_t seed;
  double scale;
  bool classify;
  std::shared_ptr<const DelaunayTrace> trace;
};

}  // namespace

std::shared_ptr<const DelaunayTrace> trace_delaunay(const WorkloadSpec& spec, std::uint64_t seed,
                                                    double scale, bool classify,
                                                    std::string* error) {
  // The timed stream and the warm-up stream of the workload being measured.
  static std::vector<CachedTrace> cache;
  for (const CachedTrace& cached : cache) {
    if (cached.name == spec.name && cached.seed == seed && cached.scale == scale &&
        cached.classify == classify) {
      return cached.trace;
    }
  }
  if (spec.dimension == 0 || !point_set_family_exists(spec.point_set, spec.dimension)) {
    *error = std::string("workload ") + spec.name + " is not a Delaunay replay workload";
    return nullptr;
  }
  initialize_implementations();
  auto trace = std::make_shared<DelaunayTrace>();
  trace->dimension = spec.dimension;
  trace->points = make_point_set(spec.point_set, spec.dimension, delaunay_points(spec, scale), seed);
  const long count = static_cast<long>(trace->points.size()) / spec.dimension;
  trace->order = delaunay_insertion_order(trace->points.data(), count, spec.dimension, seed);

  Tracer tracer(trace.get(), classify);
  set_predicate_tap(&tracer);
  AnyDelaunay triangulation(spec.dimension, tap_implementation(), trace->points.data(),
                            trace->order);
  const bool built = triangulation.run();
  set_predicate_tap(nullptr);
  if (!built) {
    *error = std::string("workload ") + spec.name + ": " + triangulation.error();
    return nullptr;
  }
  trace->counts = triangulation.counts();
  trace->tape.shrink_to_fit();
  if (cache.size() >= 2) cache.erase(cache.begin());
  cache.push_back({spec.name, seed, scale, classify, trace});
  return trace;
}

// ---------------------------------------------------------------------------
// The "recorded" pseudo-implementation
// ---------------------------------------------------------------------------

namespace {

const std::uint8_t* g_tape = nullptr;
std::size_t g_tape_size = 0, g_tape_position = 0;
bool g_tape_diverged = false;

inline double next_sign(int pred) {
  if (g_tape_position < g_tape_size && tape_pred(g_tape[g_tape_position]) == pred) {
    return static_cast<double>(tape_sign(g_tape[g_tape_position++]));
  }
  g_tape_diverged = true;
  return 0.0;
}
double recorded_orient2d(const double*, const double*, const double*) { return next_sign(ORIENT2D); }
double recorded_orient3d(const double*, const double*, const double*, const double*) {
  return next_sign(ORIENT3D);
}
double recorded_incircle(const double*, const double*, const double*, const double*) {
  return next_sign(INCIRCLE);
}
double recorded_insphere(const double*, const double*, const double*, const double*,
                       const double*) {
  return next_sign(INSPHERE);
}
const char* always_available() { return nullptr; }

}  // namespace

const Implementation& recorded_implementation() {
  static const Implementation implementation = {
      "recorded",
      "no predicate is evaluated: every call returns the sign recorded in an earlier run of "
      "the same triangulation (benchmark only)",
      recorded_orient2d, recorded_orient3d, recorded_incircle, recorded_insphere,
      always_available};
  return implementation;
}

void set_recorded_tape(const std::vector<std::uint8_t>* tape) {
  g_tape = tape ? tape->data() : nullptr;
  g_tape_size = tape ? tape->size() : 0;
  g_tape_position = 0;
  g_tape_diverged = false;
}

long recorded_position() { return g_tape_diverged ? -1 : static_cast<long>(g_tape_position); }

// ---------------------------------------------------------------------------
// DelaunayStream
// ---------------------------------------------------------------------------

DelaunayStream::DelaunayStream(const WorkloadSpec& spec, Pred pred, std::uint64_t seed,
                               double scale, bool classify)
    : spec_(spec), pred_(pred), seed_(seed), scale_(scale), classify_(classify) {}

DelaunayStream::~DelaunayStream() = default;

bool DelaunayStream::trace() {
  if (!ok()) return false;
  trace_ = trace_delaunay(spec_, seed_, scale_, classify_, &error_);
  if (trace_ && trace_->calls[pred_] == 0) {
    error_ = std::string("workload ") + spec_.name + " makes no " + PRED_NAME[pred_] + " call";
  }
  behind_first_filter_ = 0;
  for (std::size_t i = 0; classify_ && trace_ && i < trace_->tape.size(); i++) {
    const std::uint8_t entry = trace_->tape[i];
    const int stage = tape_stage(entry);
    if (tape_pred(entry) == pred_ && stage != STAGE_A0 && stage != STAGE_A) behind_first_filter_++;
  }
  return ok();
}

bool DelaunayStream::prepare(std::size_t count) {
  if (!ok() || !trace_) return false;
  if (static_cast<long>(count) > available()) {
    error_ = "prepare() beyond the calls of the triangulation";
    return false;
  }
  for (const std::uint8_t entry : trace_->tape) {
    if (cases_ == static_cast<long>(count)) break;
    if (tape_pred(entry) != pred_) continue;
    const int stage = tape_stage(entry);
    if (stage < NUM_STAGES) stage_counts_[stage]++;
    reference_checksum_ += tape_sign(entry);
    cases_++;
  }
  return true;
}

double DelaunayStream::call(Pred pred, const double* coords) {
  const std::vector<std::uint8_t>& tape = trace_->tape;
  if (tape_position_ >= tape.size() || tape_pred(tape[tape_position_]) != pred) {
    if (error_.empty()) error_ = "the replayed triangulation left the recorded trace";
    return 0.0;
  }
  if (pred == pred_) {
    if (to_skip_ > 0) {
      to_skip_--;
    } else {
      buffer_.insert(buffer_.end(), coords, coords + NUM_COORDS[pred]);
    }
  }
  return static_cast<double>(tape_sign(tape[tape_position_++]));
}

bool DelaunayStream::buffer(std::size_t count) {
  const std::size_t num_coords = static_cast<std::size_t>(NUM_COORDS[pred_]);
  if (!replay_) {
    replay_ = std::make_unique<AnyDelaunay>(trace_->dimension, tap_implementation(),
                                            trace_->points.data(), trace_->order);
  }
  // Drop what was handed out; what is left is less than one insertion's calls.
  buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(buffer_begin_));
  buffer_begin_ = 0;
  set_predicate_tap(this);
  while ((buffer_.size() - buffer_begin_) / num_coords < count || to_skip_ > 0) {
    if (!replay_->step()) break;
  }
  set_predicate_tap(nullptr);
  if (!replay_->ok() && error_.empty()) error_ = replay_->error();
  if (ok() && ((buffer_.size() - buffer_begin_) / num_coords < count || to_skip_ > 0)) {
    error_ = "fill() beyond the calls of the triangulation";
  }
  return ok();
}

bool DelaunayStream::fill(double* out, std::size_t count) {
  if (!ok() || !trace_) return false;
  if (handed_out_ + static_cast<long>(count) > cases_) {
    error_ = "fill() beyond the prepared number of cases";
    return false;
  }
  if (!buffer(count)) return false;
  const std::size_t doubles = count * static_cast<std::size_t>(NUM_COORDS[pred_]);
  std::copy_n(buffer_.begin() + static_cast<std::ptrdiff_t>(buffer_begin_), doubles, out);
  buffer_begin_ += doubles;
  for (std::size_t i = 0; i < doubles; i++) {
    std::uint64_t bits;
    std::memcpy(&bits, &out[i], sizeof bits);
    input_hash_ = (input_hash_ ^ bits) * 0x9FB21C651E98DF25ull;
    input_hash_ ^= input_hash_ >> 32;
  }
  handed_out_ += static_cast<long>(count);
  return true;
}

bool DelaunayStream::skip(std::size_t count) {
  if (!ok() || !trace_) return false;
  if (handed_out_ + static_cast<long>(count) > cases_) {
    error_ = "skip() beyond the prepared number of cases";
    return false;
  }
  // Calls that are buffered already are dropped now, the others as the
  // replay reaches them.
  const std::size_t num_coords = static_cast<std::size_t>(NUM_COORDS[pred_]);
  const std::size_t buffered = (buffer_.size() - buffer_begin_) / num_coords;
  const std::size_t dropped = std::min(buffered, count);
  buffer_begin_ += dropped * num_coords;
  to_skip_ += count - dropped;
  handed_out_ += static_cast<long>(count);
  return true;
}

}  // namespace shewchuk_bench
