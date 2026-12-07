// EXPERIMENT (issue 91): which calls could a binary32 first filter certify?
// Counts only, no timing.
//
//   float_filter_census [--suite standard|delaunay|all] [--workload LIST]
//                       [--input LIST] [--scale F] [--seed N]
//                       [--oracle-every K] [--out FILE]
//
// For every call of every workload of the standard suite (workloads.h) and
// of every Delaunay call stream (delaunay_stream.h) it asks
//   * the library's test-only build whether its first test decides the call
//     (stage A0 or A), and for the exact sign;
//   * the library's first filter as a batch kernel would run it (the binary64
//     rule of float_filter.h);
//   * the binary32 filters of float_filter.h: variant D (differences taken in
//     binary64, then narrowed) and variant C (coordinates narrowed once
//     around an origin), the latter with the origin at the centre of the
//     bounding box and with the origin at zero.
// and writes the counts as JSON (docs/float-filter.md says what they mean;
// tools/float_filter_table.py turns them into its tables).
//
// The point set of variant C. A Delaunay stream has one: the origin and the
// radius (the largest narrowed magnitude, which fixes alpha) are those of the
// whole point set, as a program that narrows its points once would have
// them. The calls of a standard workload are independent of each other, so
// there each call is its own point set: the origin is the centre of the
// bounding box of its three to five points, the best any origin can do.
//
// Inputs of the Delaunay streams (--input):
//   as_generated   the point sets of the suite
//   as_floats      every coordinate rounded to binary32 and stored in
//                  binary64: data that was binary32 to begin with
//   translated_N   every coordinate plus 2^N times the extent of the set
//                  (rounded to binary64): far from the origin. "C" re-centres
//                  it, "C, origin zero" does not.
// Each is triangulated again: the calls are those of its own triangulation.
//
// It is also a check. A filter that certifies a sign other than the
// library's is an error, and with --oracle-every K the library's sign is
// compared with the exact oracle on every K-th call of each predicate. Exit
// status: 0; 1 if a sign differs or a triangulation fails; 2 usage error.
#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "delaunay.h"
#include "delaunay_stream.h"
#include "float_filter.h"
#include "implementations.h"
#include "oracle.h"
#include "point_sets.h"
#include "predicate_tap.h"
#include "stages.h"
#include "workloads.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;
namespace ff = shewchuk_bench::float_filter;

namespace {

// The conversion term of variant C divided by these: not sound filters, only
// how much a tighter bound for that term could gain.
const int TIGHTER[] = {4, 16, 64};
const int NUM_TIGHTER = 3;

struct Counts {
  long calls = 0;
  long zero = 0;  // the exact sign is zero: no filter with an error bound certifies it
  long library_first_test = 0;  // decided by the library's first test (stage A0 or A)
  long double_batch = 0;        // certified by the binary64 batch rule
  long d = 0, c = 0, c_origin_zero = 0;
  // The band: certified by the binary64 batch rule and not by D; and the
  // other way round.
  long double_not_d = 0, d_not_double = 0;
  // Variant C (origin at the centre): what it would certify with its
  // conversion term divided by TIGHTER[i], and with no conversion term.
  long c_tighter[NUM_TIGHTER] = {};
  long c_without_conversion_term = 0;
  // The binary32 estimate of the determinant has the exact sign, and that
  // sign is not zero: what any filter on this estimate could certify at most.
  long d_estimate_has_sign = 0, c_estimate_has_sign = 0;
  // A filter certified a sign that is not the library's.
  long wrong = 0;
  long oracle_checked = 0, oracle_mismatches = 0;
};

// Where the coordinates of variant C come from: an origin per axis and the
// alpha of the radius of the point set, or (per_call) those of each call.
struct Narrowing {
  bool per_call = true;
  double origin[3] = {0.0, 0.0, 0.0};
  float alpha = 0.0f;
};

// The binary32 estimate and bound of variant C on one call.
ff::Evaluation variant_c(Pred pred, const double* c, const Narrowing& narrowing, bool centred,
                         float* differences) {
  double origin[3] = {0.0, 0.0, 0.0};
  if (centred && narrowing.per_call) {
    double low[3], high[3];
    ff::bounding_box(c, NUM_POINTS[pred], DIMENSION[pred], low, high);
    for (int axis = 0; axis < DIMENSION[pred]; axis++) origin[axis] = ff::centre_of(low[axis], high[axis]);
  } else if (centred) {
    for (int axis = 0; axis < DIMENSION[pred]; axis++) origin[axis] = narrowing.origin[axis];
  }
  float narrowed[MAX_COORDS];
  const float largest = ff::narrow_call(pred, c, origin, narrowed);
  ff::differences_of(pred, narrowed, differences);
  const float alpha = narrowing.per_call ? ff::alpha_of_radius(largest) : narrowing.alpha;
  return ff::filter_differences(pred, differences, alpha, ff::constants_of(pred));
}

// Counts one call and returns its exact sign (the library's). `centred` and
// `zero` describe the point set for the two origins of variant C.
int count_call(Counts& counts, Pred pred, const double* c, const Narrowing& centred,
               const Narrowing& zero, long oracle_every) {
  int stage = -1;
  const int sign = sign_of(staged_library_call(pred, c, &stage));
  counts.calls++;
  if (sign == 0) counts.zero++;
  if (stage == STAGE_A0 || stage == STAGE_A) counts.library_first_test++;
  if (oracle_every > 0 && counts.calls % oracle_every == 0) {
    counts.oracle_checked++;
    if (oracle_sign(pred, c) != sign) counts.oracle_mismatches++;
  }

  const int from_double = ff::filter_double(pred, c).verdict;
  const ff::Evaluation d = ff::filter_d(pred, c);
  float differences[12];
  const ff::Evaluation centre = variant_c(pred, c, centred, true, differences);
  // The same estimate with the bound of variant D: the bound of C without
  // its conversion term.
  const float without = ff::filter_differences(pred, differences, ff::ALPHA_DIFFERENCES,
                                               ff::constants_of(pred))
                            .errbound;
  float unused[12];
  const ff::Evaluation origin_zero = variant_c(pred, c, zero, false, unused);

  for (const int verdict : {from_double, d.verdict, centre.verdict, origin_zero.verdict}) {
    if (verdict != ff::CANNOT_TELL && verdict != sign) counts.wrong++;
  }
  counts.double_batch += from_double != 0;
  counts.d += d.verdict != 0;
  counts.c += centre.verdict != 0;
  counts.c_origin_zero += origin_zero.verdict != 0;
  counts.double_not_d += from_double != 0 && d.verdict == 0;
  counts.d_not_double += from_double == 0 && d.verdict != 0;
  if (sign != 0) {
    counts.d_estimate_has_sign += sign_of(d.det) == sign;
    counts.c_estimate_has_sign += sign_of(centre.det) == sign;
  }
  // In binary64: the bounds are binary32 numbers, and these are not filters.
  const double magnitude = std::fabs(static_cast<double>(centre.det));
  if (std::isfinite(magnitude) && std::isfinite(centre.errbound)) {
    const double rest = static_cast<double>(without);
    const double conversion = static_cast<double>(centre.errbound) - rest;
    for (int i = 0; i < NUM_TIGHTER; i++) {
      counts.c_tighter[i] += magnitude > rest + conversion / TIGHTER[i];
    }
    counts.c_without_conversion_term += magnitude > rest;
  }
  return sign;
}

void print_counts(std::FILE* out, const Counts& c) {
  std::fprintf(out,
               "{\"calls\": %ld, \"zero\": %ld, \"library_first_test\": %ld, "
               "\"double_batch\": %ld,\n        \"d\": %ld, \"c\": %ld, \"c_origin_zero\": %ld, "
               "\"double_not_d\": %ld, \"d_not_double\": %ld,\n        \"c_tighter\": {",
               c.calls, c.zero, c.library_first_test, c.double_batch, c.d, c.c, c.c_origin_zero,
               c.double_not_d, c.d_not_double);
  for (int i = 0; i < NUM_TIGHTER; i++) {
    std::fprintf(out, "%s\"%d\": %ld", i ? ", " : "", TIGHTER[i], c.c_tighter[i]);
  }
  std::fprintf(out,
               "}, \"c_without_conversion_term\": %ld,\n        \"d_estimate_has_sign\": %ld, "
               "\"c_estimate_has_sign\": %ld,\n        \"wrong\": %ld, \"oracle_checked\": %ld, "
               "\"oracle_mismatches\": %ld}",
               c.c_without_conversion_term, c.d_estimate_has_sign, c.c_estimate_has_sign, c.wrong,
               c.oracle_checked, c.oracle_mismatches);
}

bool failed_counts(const Counts& c, const char* workload, const char* input, Pred pred) {
  if (c.wrong == 0 && c.oracle_mismatches == 0) return false;
  std::fprintf(stderr,
               "ERROR: %s (%s) %s: %ld certified signs that are not the library's, %ld calls on "
               "which the library's sign is not the oracle's\n",
               workload, input, PRED_NAME[pred], c.wrong, c.oracle_mismatches);
  return true;
}

// Hands every call of a triangulation to count_call().
class Census : public PredicateTap {
 public:
  Census(int dimension, const Narrowing& centred, const Narrowing& zero, long oracle_every)
      : dimension_(dimension), centred_(centred), zero_(zero), oracle_every_(oracle_every) {}
  double call(Pred pred, const double* coords) override {
    // A triangulation in space makes a few orient2d calls on projections of
    // its points while it looks for its first three. They are not calls on
    // this point set (its origin and radius are not theirs) and are not
    // counted.
    if (DIMENSION[pred] != dimension_) return library_.call(pred, coords);
    // The triangulator uses only the sign.
    return count_call(counts[pred], pred, coords, centred_, zero_, oracle_every_);
  }
  Counts counts[NUM_PREDS];

 private:
  int dimension_;
  const Narrowing& centred_;
  const Narrowing& zero_;
  long oracle_every_;
  const Implementation& library_ = *find_implementation("library");
};

std::vector<std::string> split(const std::string& list) {
  std::vector<std::string> items;
  std::size_t start = 0;
  while (start <= list.size()) {
    const std::size_t comma = list.find(',', start);
    const std::size_t end = comma == std::string::npos ? list.size() : comma;
    if (end > start) items.push_back(list.substr(start, end - start));
    start = end + 1;
  }
  return items;
}
bool contains(const std::vector<std::string>& items, const std::string& name) {
  return items.empty() || std::find(items.begin(), items.end(), name) != items.end();
}

// The narrowing of a whole point set around `origin`: alpha of its radius.
Narrowing narrowing_of(const std::vector<double>& points, int dimension, const double* origin,
                       float* radius) {
  Narrowing narrowing;
  narrowing.per_call = false;
  *radius = 0.0f;
  for (int axis = 0; axis < dimension; axis++) narrowing.origin[axis] = origin[axis];
  for (std::size_t i = 0; i < points.size(); i++) {
    *radius = ff::lane_max(*radius, ff::lane_abs(ff::narrow_coordinate(
                                        points[i], origin[i % static_cast<std::size_t>(dimension)])));
  }
  narrowing.alpha = ff::alpha_of_radius(*radius);
  return narrowing;
}

}  // namespace

int main(int argc, char** argv) {
  std::string suite = "all";
  std::vector<std::string> selected, inputs;
  double scale = 1.0;
  std::uint64_t seed = 0;
  long oracle_every = 0;
  const char* out_path = nullptr;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == "--suite" && has_value) {
      suite = argv[++i];
    } else if (arg == "--workload" && has_value) {
      selected = split(argv[++i]);
    } else if (arg == "--input" && has_value) {
      inputs = split(argv[++i]);
    } else if (arg == "--scale" && has_value) {
      scale = std::atof(argv[++i]);
    } else if (arg == "--seed" && has_value) {
      seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--oracle-every" && has_value) {
      oracle_every = std::atol(argv[++i]);
    } else if (arg == "--out" && has_value) {
      out_path = argv[++i];
    } else {
      std::printf(
          "usage: float_filter_census [--suite standard|delaunay|all] [--workload LIST]\n"
          "                           [--input LIST] [--scale F] [--seed N]\n"
          "                           [--oracle-every K] [--out FILE]\n"
          "No timing: which calls the library's first filter and the binary32 filters of\n"
          "the experiment of issue 91 certify, as JSON. --input selects the inputs of the\n"
          "Delaunay streams: as_generated, as_floats, translated_5, translated_10,\n"
          "translated_20 (default: all). See the comment at the top of\n"
          "bench/float_filter_census.cpp.\n");
      return 2;
    }
  }
  struct Input {
    const char* name;
    bool as_floats;
    int translation;  // the exponent N of translated_N, or -1
    const char* description;
  };
  static const Input INPUTS[] = {
      {"as_generated", false, -1, "the point set of the suite"},
      {"as_floats", true, -1, "every coordinate rounded to binary32"},
      {"translated_5", false, 5, "every coordinate plus 2^5 times the extent of the set"},
      {"translated_10", false, 10, "every coordinate plus 2^10 times the extent of the set"},
      {"translated_20", false, 20, "every coordinate plus 2^20 times the extent of the set"},
  };
  bool usage_ok = (suite == "standard" || suite == "delaunay" || suite == "all") && scale > 0.0 &&
                  oracle_every >= 0;
  for (const std::string& name : inputs) {
    bool known = false;
    for (const Input& input : INPUTS) known = known || name == input.name;
    usage_ok = usage_ok && known;
  }
  for (const std::string& name : selected) {
    bool known = false;
    for (const WorkloadSpec& workload : all_workloads()) known = known || name == workload.name;
    for (const WorkloadSpec& workload : delaunay_workloads()) known = known || name == workload.name;
    usage_ok = usage_ok && known;
  }
  if (!usage_ok) {
    std::fprintf(stderr, "unknown suite, workload or input, or a scale that is not positive\n");
    return 2;
  }
  std::FILE* out = out_path ? std::fopen(out_path, "w") : stdout;
  if (!out) {
    std::fprintf(stderr, "cannot write %s\n", out_path);
    return 2;
  }
  initialize_implementations();

  std::fprintf(
      out,
      "{\n  \"context\": {\"experiment\": \"float32 first filters (issue 91)\", \"seed\": %" PRIu64
      ", \"scale\": %g, \"oracle_every\": %ld,\n"
      "    \"zero\": \"calls whose exact sign is zero\",\n"
      "    \"library_first_test\": \"calls the library decides in its first test (stage A0 or "
      "A)\",\n"
      "    \"double_batch\": \"calls certified by the library's first filter as a batch kernel "
      "runs it (bench/float_filter.h)\",\n"
      "    \"d\": \"calls certified by the binary32 filter on differences taken in binary64\",\n"
      "    \"c\": \"calls certified by the binary32 filter on coordinates narrowed around the "
      "centre of the bounding box (of the point set of a Delaunay stream; of the call's own "
      "points in the standard suite)\",\n"
      "    \"c_origin_zero\": \"the same without re-centring: the origin is zero\",\n"
      "    \"c_tighter\": \"not a sound filter: what c would be with its conversion term divided "
      "by the key\",\n"
      "    \"c_without_conversion_term\": \"not a sound filter: what c would be with no "
      "conversion term\",\n"
      "    \"estimate_has_sign\": \"calls whose binary32 estimate of the determinant has the "
      "exact sign, which is not zero\",\n"
      "    \"wrong\": \"certified signs that are not the library's (an error)\"},\n"
      "  \"streams\": [\n",
      seed, scale, oracle_every);
  bool failed = false, first_stream = true;

  // --- The standard suite: independent calls
  if (suite != "delaunay") {
    const std::size_t chunk = 4096;
    std::vector<double> buffer(chunk * MAX_COORDS);
    const Narrowing per_call;  // each call is its own point set
    for (const WorkloadSpec& workload : all_workloads()) {
      if (!contains(selected, workload.name)) continue;
      // An opt-in workload (the `sliver` ones) is counted only when it is
      // named, as bench_predicates measures it only then: the census of the
      // standard suite is that of the standard workloads.
      if (workload.opt_in && selected.empty()) continue;
      std::fprintf(out, "%s    {\"suite\": \"standard\", \"workload\": \"%s\", \"input\": "
                        "\"as_generated\",\n     \"predicates\": {\n",
                   first_stream ? "" : ",\n", workload.name);
      first_stream = false;
      bool first_pred = true;
      for (int p = 0; p < NUM_PREDS; p++) {
        if (workload.calls[p] == 0) continue;
        const Pred pred = static_cast<Pred>(p);
        const long calls = std::max(64L, std::lround(static_cast<double>(workload.calls[p]) * scale));
        WorkloadStream stream(workload, pred, seed);
        if (!stream.ok() || !stream.prepare(static_cast<std::size_t>(calls))) {
          std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], workload.name,
                       stream.error().c_str());
          failed = true;
          continue;
        }
        Counts counts;
        for (long done = 0; done < calls;) {
          const std::size_t count = std::min(chunk, static_cast<std::size_t>(calls - done));
          if (!stream.fill(buffer.data(), count)) {
            std::fprintf(stderr, "ERROR: %s/%s: %s\n", PRED_NAME[p], workload.name,
                         stream.error().c_str());
            failed = true;
            break;
          }
          for (std::size_t i = 0; i < count; i++) {
            count_call(counts, pred, buffer.data() + i * static_cast<std::size_t>(NUM_COORDS[p]),
                       per_call, per_call, oracle_every);
          }
          done += static_cast<long>(count);
        }
        std::fprintf(out, "%s      \"%s\": ", first_pred ? "" : ",\n", PRED_NAME[p]);
        first_pred = false;
        print_counts(out, counts);
        failed = failed_counts(counts, workload.name, "as_generated", pred) || failed;
      }
      std::fprintf(out, "\n     }}");
      std::fprintf(stderr, "standard %s\n", workload.name);
    }
  }

  // --- The Delaunay call streams: one point set per stream
  if (suite != "standard") {
    for (const Input& input : INPUTS) {
      if (!contains(inputs, input.name)) continue;
      for (const WorkloadSpec& workload : delaunay_workloads()) {
        if (workload.dimension == 0 || !contains(selected, workload.name)) continue;
        const int dimension = workload.dimension;
        std::vector<double> points =
            make_point_set(workload.point_set, dimension, delaunay_points(workload, scale), seed);
        const long count = static_cast<long>(points.size()) / dimension;
        double low[3], high[3];
        ff::bounding_box(points.data(), count, dimension, low, high);
        double extent = 0.0;
        for (int axis = 0; axis < dimension; axis++) extent = std::max(extent, high[axis] - low[axis]);
        if (input.as_floats) {
          for (double& x : points) x = static_cast<double>(static_cast<float>(x));
        } else if (input.translation >= 0) {
          const double shift = std::ldexp(extent, input.translation);
          for (double& x : points) x += shift;
        }
        ff::bounding_box(points.data(), count, dimension, low, high);
        double centre[3], origin_zero[3] = {0.0, 0.0, 0.0};
        for (int axis = 0; axis < dimension; axis++) centre[axis] = ff::centre_of(low[axis], high[axis]);
        float radius_centred = 0.0f, radius_zero = 0.0f;
        const Narrowing centred = narrowing_of(points, dimension, centre, &radius_centred);
        const Narrowing zero = narrowing_of(points, dimension, origin_zero, &radius_zero);

        Census census(dimension, centred, zero, oracle_every);
        set_predicate_tap(&census);
        AnyDelaunay triangulation(dimension, tap_implementation(), points.data(),
                                  delaunay_insertion_order(points.data(), count, dimension, seed));
        const bool built = triangulation.run();
        set_predicate_tap(nullptr);
        if (!built) {
          std::fprintf(stderr, "ERROR: %s (%s): %s\n", workload.name, input.name,
                       triangulation.error().c_str());
          failed = true;
          continue;
        }
        const DelaunayCounts& totals = triangulation.counts();
        std::fprintf(out,
                     "%s    {\"suite\": \"delaunay\", \"workload\": \"%s\", \"input\": \"%s\", "
                     "\"dimension\": %d, \"point_set\": \"%s\",\n     \"points\": %ld, "
                     "\"vertices\": %ld, \"duplicates\": %ld, \"extent\": %.17g,\n"
                     "     \"radius_centred\": %.9g, \"radius_origin_zero\": %.9g,\n"
                     "     \"predicates\": {\n",
                     first_stream ? "" : ",\n", workload.name, input.name, dimension,
                     workload.point_set, count, totals.vertices, totals.duplicates, extent,
                     static_cast<double>(radius_centred), static_cast<double>(radius_zero));
        first_stream = false;
        bool first_pred = true;
        for (int p = 0; p < NUM_PREDS; p++) {
          // Three orient2d calls per candidate while a triangulation in space
          // looks for its first three points: not a stream.
          if (workload.calls[p] == 0) continue;
          std::fprintf(out, "%s      \"%s\": ", first_pred ? "" : ",\n", PRED_NAME[p]);
          first_pred = false;
          print_counts(out, census.counts[p]);
          failed = failed_counts(census.counts[p], workload.name, input.name,
                                 static_cast<Pred>(p)) ||
                   failed;
        }
        std::fprintf(out, "\n     }}");
        std::fprintf(stderr, "%s (%s): %ld points\n", workload.name, input.name, count);
      }
    }
  }
  std::fprintf(out, "\n  ]\n}\n");
  if (out_path) std::fclose(out);
  return failed ? 1 : 0;
}
