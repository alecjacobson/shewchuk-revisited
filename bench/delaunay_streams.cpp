// What the calls of the Delaunay replay workloads look like: no timing.
//
//   delaunay_streams [--workload LIST] [--scale F] [--seed N]
//                    [--oracle-every K] [--comparators LIST|all] [--out FILE]
//
// Runs every triangulation of the suite "delaunay" (delaunay_suite() of
// delaunay_stream.h: the short walk of the biased randomized insertion order
// and, behind it, the long-walk workloads) once and, for every predicate
// call, asks
//   * the stage-instrumented reference which stage of the 1996 code decides
//     it;
//   * the library's test-only build which of its stages does, by which route
//     past the input-domain guard, and in which tier of the integer stage;
//   * tests/width.h for the width W of its coordinates in bits, as the
//     integer stage defines it (the coordinate-span histogram).
// It writes the counts as JSON: per stream and predicate the calls, the
// signs, the stage, route and tier histograms, and the histogram of W over
// all calls and over the calls the first filter of the 1996 code leaves
// open. A stream whose points are not inserted in the biased randomized order
// says in which order they are ("insertion_order"; tests/insertion_orders.h);
// a stream that says nothing has that order, as every stream had before the
// option existed. The output depends only on the generators, the
// triangulator and the exact signs: it has no date and no machine in it and
// is the same for every compiler.
//
// It is also a check: the reference and the library must return the same
// sign on every call, and with --oracle-every K every K-th call of each
// predicate, and every call behind the first filter, is compared with the
// exact oracle.
//
// --comparators: the same calls are also given to the named comparators
// (docs/comparators.md; `all`: every one this build has), and the sign each
// returns is compared with the library's on every call, by the rule of
// tests/judge.h: a comparator that declares that it breaks ties symbolically,
// ignores the orientation of the other points or has a precondition on it is
// judged by what it declares, the orientation of the other points by the
// exact oracle. The counts go into the JSON ("comparators" of a predicate);
// without the option the output has no such entry and is what it was. A
// comparator's wrong sign is this check's failure too: the benchmark of the
// streams (bench_predicates --suite delaunay --impl NAME) compares a sum of
// signs, which wrong signs of both kinds could leave unchanged.
//
// Exit status: 0; 1 if a sign differs or a triangulation fails; 2 usage
// error.
#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "delaunay.h"
#include "delaunay_stream.h"
#include "implementations.h"
#include "insertion_orders.h"
#include "judge.h"
#include "oracle.h"
#include "point_sets.h"
#include "predicate_tap.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;

namespace {

// The verdicts of tests/judge.h, in the order of the enumeration.
constexpr int NUM_VERDICTS = 5;
const char* const VERDICT_NAMES[NUM_VERDICTS] = {"right", "perturbed_zero", "undefined",
                                                 "outside_precondition", "wrong"};
static_assert(static_cast<int>(Verdict::WRONG) + 1 == NUM_VERDICTS);

struct PredicateCounts {
  long calls = 0;
  long signs[3] = {};  // negative, zero, positive
  long reference_stages[NUM_STAGES] = {};
  long library_stages[NUM_LIBRARY_STAGES] = {};
  std::map<int, long> library_tiers;  // of the calls the integer stage decides
  long library_paths[5] = {};
  std::map<int, long> width_all, width_behind;  // W -> calls
  long sign_mismatches = 0, oracle_checked = 0, oracle_mismatches = 0;
  // --comparators: per comparator, the calls by their verdict (tests/judge.h).
  std::vector<std::array<long, NUM_VERDICTS>> comparators;
};

class Census : public PredicateTap {
 public:
  Census(long oracle_every, const std::vector<const Implementation*>& comparators)
      : oracle_every_(oracle_every), comparators_(comparators) {
    for (PredicateCounts& c : counts) c.comparators.resize(comparators.size());
  }

  double call(Pred pred, const double* coords) override {
    PredicateCounts& c = counts[pred];
    int stage = -1, library_stage = -1;
    const double value = staged_reference_call(pred, coords, &stage);
    const double library_value = staged_library_call(pred, coords, &library_stage);
    const int sign = sign_of(value);
    const bool behind = stage != STAGE_A0 && stage != STAGE_A;
    c.calls++;
    c.signs[sign + 1]++;
    if (stage >= 0 && stage < NUM_STAGES) c.reference_stages[stage]++;
    if (library_stage >= 0 && library_stage < NUM_LIBRARY_STAGES) c.library_stages[library_stage]++;
    if (library_stage == STAGE_I) c.library_tiers[shewchuk_hooked_last_integer_tier]++;
    if (shewchuk_hooked_last_path >= 0 && shewchuk_hooked_last_path < 5) {
      c.library_paths[shewchuk_hooked_last_path]++;
    }
    const int width = width_of(coords, NUM_COORDS[pred]);
    c.width_all[width]++;
    if (behind) c.width_behind[width]++;
    if (sign_of(library_value) != sign) c.sign_mismatches++;
    if (oracle_every_ > 0 && (behind || c.calls % oracle_every_ == 0)) {
      c.oracle_checked++;
      if (oracle_sign(pred, coords) != sign) c.oracle_mismatches++;
    }
    for (std::size_t i = 0; i < comparators_.size(); i++) {
      const Implementation& comparator = *comparators_[i];
      const double theirs = comparator.call(pred, coords);
      const Verdict verdict =
          judge(comparator, pred, coords, theirs, sign_of(library_value)).verdict;
      long& count = c.comparators[i][static_cast<std::size_t>(verdict)];
      if (verdict == Verdict::WRONG && count < 3) {
        std::fprintf(stderr, "WRONG SIGN of %s: returned %a, the library's sign is %d:\n  %s",
                     comparator.name, theirs, sign_of(library_value), PRED_NAME[pred]);
        for (int k = 0; k < NUM_COORDS[pred]; k++) std::fprintf(stderr, " %a", coords[k]);
        std::fprintf(stderr, "\n");
      }
      count++;
    }
    return value;
  }

  PredicateCounts counts[NUM_PREDS];

 private:
  long oracle_every_;
  std::vector<const Implementation*> comparators_;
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

void print_counts(std::FILE* out, const char* key, const long* counts, int count,
                  const char* const* names) {
  std::fprintf(out, "\"%s\": {", key);
  for (int i = 0; i < count; i++) {
    std::fprintf(out, "%s\"%s\": %ld", i ? ", " : "", names[i], counts[i]);
  }
  std::fprintf(out, "}");
}

void print_map(std::FILE* out, const char* key, const std::map<int, long>& counts) {
  std::fprintf(out, "\"%s\": {", key);
  bool first = true;
  for (const auto& [value, calls] : counts) {
    std::fprintf(out, "%s\"%d\": %ld", first ? "" : ", ", value, calls);
    first = false;
  }
  std::fprintf(out, "}");
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> selected;
  double scale = 1.0;
  std::uint64_t seed = 0;
  long oracle_every = 0;
  const char* out_path = nullptr;
  std::vector<std::string> comparator_names;
  bool with_comparators = false;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == "--workload" && has_value) {
      selected = split(argv[++i]);
    } else if (arg == "--scale" && has_value) {
      scale = std::atof(argv[++i]);
    } else if (arg == "--seed" && has_value) {
      seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--oracle-every" && has_value) {
      oracle_every = std::atol(argv[++i]);
    } else if (arg == "--out" && has_value) {
      out_path = argv[++i];
    } else if (arg == "--comparators" && has_value) {
      comparator_names = split(argv[++i]);
      with_comparators = true;
    } else {
      std::printf("usage: delaunay_streams [--workload LIST] [--scale F] [--seed N]\n"
                  "                        [--oracle-every K] [--comparators LIST|all]\n"
                  "                        [--out FILE]\n"
                  "No timing: how the predicate calls of the Delaunay replay workloads are\n"
                  "decided (stage, route and tier histograms) and how wide their coordinates\n"
                  "are, as JSON; with --comparators also whether the comparators return the\n"
                  "library's sign on every call. See the comment at the top of\n"
                  "bench/delaunay_streams.cpp.\n");
      return 2;
    }
  }
  if (!(scale > 0.0) || oracle_every < 0) {
    std::fprintf(stderr, "--scale must be positive and --oracle-every not negative\n");
    return 2;
  }
  for (const std::string& name : selected) {
    bool known = false;
    for (const WorkloadSpec& workload : delaunay_suite()) {
      known = known || (workload.dimension != 0 && name == workload.name);
    }
    if (!known) {
      std::fprintf(stderr, "unknown Delaunay workload '%s'\n", name.c_str());
      return 2;
    }
  }
  // --comparators: the comparators of this build that are named, or all.
  std::vector<const Implementation*> comparators;
  if (with_comparators) {
    const bool all = comparator_names.size() == 1 && comparator_names[0] == "all";
    for (const Implementation& implementation : all_implementations()) {
      if (!implementation.comparator) continue;
      const bool named = std::find(comparator_names.begin(), comparator_names.end(),
                                   implementation.name) != comparator_names.end();
      if (!all && !named) continue;
      if (implementation.unavailable_reason() != nullptr) {
        if (named) {
          std::fprintf(stderr, "the comparator '%s' cannot run here: %s\n", implementation.name,
                       implementation.unavailable_reason());
          return 2;
        }
        continue;
      }
      comparators.push_back(&implementation);
    }
    for (const std::string& name : comparator_names) {
      const Implementation* const found = find_implementation(name.c_str());
      if (name != "all" && (found == nullptr || !found->comparator)) {
        std::fprintf(stderr, "'%s' is no comparator of this build\n", name.c_str());
        return 2;
      }
    }
    if (comparators.empty()) {
      std::fprintf(stderr, "--comparators: this build has no comparator that can run here "
                           "(configure with -DSHEWCHUK_BUILD_COMPARATORS=ON: "
                           "docs/comparators.md)\n");
      return 2;
    }
  }
  std::FILE* out = out_path ? std::fopen(out_path, "w") : stdout;
  if (!out) {
    std::fprintf(stderr, "cannot write %s\n", out_path);
    return 2;
  }
  initialize_implementations();

  static const char* const SIGN_NAMES[3] = {"negative", "zero", "positive"};
  static const char* const PATH_NAMES[5] = {"first_test", "zero_products", "rechecked",
                                            "behind_first_test", "not_finite"};
  bool failed = false, first_stream = true;
  std::fprintf(out, "{\n  \"context\": {\"suite\": \"delaunay\", \"seed\": %" PRIu64
                    ", \"scale\": %g, \"oracle_every\": %ld,\n"
                    "    \"reference_stages\": \"the stage of the 1996 code that decides the call\",\n"
                    "    \"library_stages\": \"the stage of the library that decides it; I is the "
                    "exact integer stage, whose tier is in library_integer_tiers (33: the wide "
                    "tier)\",\n"
                    "    \"width\": \"calls by the width W of their coordinates in bits "
                    "(tests/width.h): of all calls, and of those the first filter of the 1996 "
                    "code leaves open (reference stage B, Bx, C or D)\"},\n  \"streams\": [\n",
               seed, scale, oracle_every);
  for (const WorkloadSpec& workload : delaunay_suite()) {
    if (workload.dimension == 0) continue;
    if (!selected.empty() &&
        std::find(selected.begin(), selected.end(), workload.name) == selected.end()) {
      continue;
    }
    const int dimension = workload.dimension;
    const InsertionOrder order = delaunay_order(workload);
    const std::vector<double> points =
        make_point_set(workload.point_set, dimension, delaunay_points(workload, scale), seed);
    const long count = static_cast<long>(points.size()) / dimension;
    Census census(oracle_every, comparators);
    set_predicate_tap(&census);
    AnyDelaunay triangulation(dimension, tap_implementation(), points.data(),
                              stream_insertion_order(points.data(), count, workload, seed));
    const bool built = triangulation.run();
    set_predicate_tap(nullptr);
    if (!built) {
      std::fprintf(stderr, "ERROR: %s: %s\n", workload.name, triangulation.error().c_str());
      failed = true;
      continue;
    }
    const DelaunayCounts& totals = triangulation.counts();
    // The order of a stream, where it is not the biased randomized one: the
    // entry of a stream of that order is what it was before there were others.
    const std::string order_entry =
        order == InsertionOrder::Biased
            ? std::string()
            : std::string("\"insertion_order\": \"") + insertion_order_name(order) + "\", ";
    std::fprintf(out, "%s    {\"workload\": \"%s\", \"dimension\": %d, \"point_set\": \"%s\", %s"
                      "\"points\": %ld, \"vertices\": %ld, \"duplicates\": %ld,\n"
                      "     \"walk_steps\": %ld, \"simplices_removed\": %ld, "
                      "\"simplices_created\": %ld,\n     \"predicates\": {\n",
                 first_stream ? "" : ",\n", workload.name, dimension, workload.point_set,
                 order_entry.c_str(), count, totals.vertices, totals.duplicates, totals.walk_steps,
                 totals.removed, totals.created);
    first_stream = false;
    bool first_pred = true;
    for (int p = 0; p < NUM_PREDS; p++) {
      const PredicateCounts& c = census.counts[p];
      // Three orient2d calls per candidate while a triangulation in space
      // looks for its first three points: not a stream.
      if (workload.calls[p] == 0) continue;
      std::fprintf(out, "%s      \"%s\": {\"calls\": %ld, ", first_pred ? "" : ",\n", PRED_NAME[p],
                   c.calls);
      first_pred = false;
      print_counts(out, "signs", c.signs, 3, SIGN_NAMES);
      std::fprintf(out, ",\n        ");
      print_counts(out, "reference_stages", c.reference_stages, NUM_STAGES, STAGE_NAME);
      std::fprintf(out, ",\n        ");
      print_counts(out, "library_stages", c.library_stages, NUM_LIBRARY_STAGES, STAGE_NAME);
      std::fprintf(out, ",\n        ");
      print_map(out, "library_integer_tiers", c.library_tiers);
      std::fprintf(out, ", ");
      print_counts(out, "library_paths", c.library_paths, 5, PATH_NAMES);
      std::fprintf(out, ",\n        \"width\": {");
      print_map(out, "all", c.width_all);
      std::fprintf(out, ",\n          ");
      print_map(out, "behind_first_filter", c.width_behind);
      std::fprintf(out, "},\n        \"sign_mismatches\": %ld, \"oracle_checked\": %ld, "
                        "\"oracle_mismatches\": %ld",
                   c.sign_mismatches, c.oracle_checked, c.oracle_mismatches);
      for (std::size_t i = 0; i < comparators.size(); i++) {
        std::fprintf(out, "%s", i == 0 ? ",\n        \"comparators\": {" : ", ");
        print_counts(out, comparators[i]->name, c.comparators[i].data(), NUM_VERDICTS,
                     VERDICT_NAMES);
        const long wrong = c.comparators[i][static_cast<std::size_t>(Verdict::WRONG)];
        if (wrong != 0) {
          std::fprintf(stderr, "ERROR: %s/%s: %s returns another sign than the library on %ld "
                               "of %ld calls\n",
                       workload.name, PRED_NAME[p], comparators[i]->name, wrong, c.calls);
          failed = true;
        }
      }
      std::fprintf(out, "%s}", comparators.empty() ? "" : "}");
      if (c.sign_mismatches != 0 || c.oracle_mismatches != 0) {
        std::fprintf(stderr, "ERROR: %s/%s: %ld calls on which the library's sign is not the "
                             "reference's, %ld on which the reference's is not the oracle's\n",
                     workload.name, PRED_NAME[p], c.sign_mismatches, c.oracle_mismatches);
        failed = true;
      }
    }
    std::fprintf(out, "\n     }}");
    std::fprintf(stderr, "%s: %ld points, %ld + %ld calls\n", workload.name, count,
                 census.counts[dimension == 2 ? ORIENT2D : ORIENT3D].calls,
                 census.counts[dimension == 2 ? INCIRCLE : INSPHERE].calls);
  }
  std::fprintf(out, "\n  ]\n}\n");
  if (out_path) std::fclose(out);
  return failed ? 1 : 0;
}
