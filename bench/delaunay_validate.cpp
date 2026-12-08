// The triangulations the benchmarks build, validated with the exact oracle.
// No timing.
//
//   delaunay_validate [--workload LIST] [--part K/N] [--scale F] [--seed N]
//
// For every workload of the suite "delaunay" (delaunay_suite() of
// delaunay_stream.h: the short walk and the long-walk workloads) it takes the
// points and the insertion order that `bench_predicates --suite delaunay`
// hands the triangulator at that scale and seed (the defaults are those of
// the benchmark: scale 1, seed 0: 500,000 points in the plane, 100,000 in
// space) and builds the triangulation three times:
//
//   values      with the library's four predicates (the implementation
//               `library`). The result is validated by validate() of
//               tests/delaunay_validation.h, which asks the exact oracle
//               (tests/oracle.h) and no predicate of any implementation:
//               every link between two simplices, the orientation of every
//               finite simplex, every simplex against the opposite vertex of
//               each of its neighbours and against the hull, every distinct
//               point a vertex, the Euler relation.
//   signs       with the library's sign-returning functions,
//               shewchuk_<name>_sign() (`library_sign`, the triangulator of
//               sign_delaunay.h): it must have the simplices of the first,
//               which makes it valid too, and must have made the same calls
//               and walk steps.
//   1996 code   with the reference: the same simplices. Every point set of
//               the suite lies inside the exponent range in which the 1996
//               code is exact.
//
// What the judge is. The predicates that build a triangulation are never
// asked whether it is right: validate() computes every sign it needs with
// the oracle's exact integer arithmetic. The second and the third
// triangulation are compared with the first simplex by simplex (a hash of
// the finite simplices in a canonical form, and the counts), not validated a
// second time.
//
// --part K/N selects every N-th workload, starting with the K-th: a whole
// suite at scale 1 takes minutes, and its parts can run as tests of their
// own. A workload that is added to the suite is in one of the parts.
//
// Exit status: 0 every triangulation is valid and the three agree; 1 not;
// 2 usage error.
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "delaunay.h"
#include "delaunay_stream.h"
#include "delaunay_validation.h"
#include "implementations.h"
#include "insertion_orders.h"
#include "point_sets.h"
#include "sign_delaunay.h"
#include "sign_kernel.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;

namespace {

bool same_counts(const DelaunayCounts& a, const DelaunayCounts& b) {
  bool same = a.vertices == b.vertices && a.duplicates == b.duplicates &&
              a.walk_steps == b.walk_steps && a.removed == b.removed && a.created == b.created;
  for (int p = 0; p < NUM_PREDS; p++) same = same && a.calls[p] == b.calls[p];
  return same;
}

// One workload in dimension D. Returns false, with a line that says why, if
// the library's triangulation is not valid or another form builds another.
template <int D>
bool validate_workload(const WorkloadSpec& workload, double scale, std::uint64_t seed) {
  const std::vector<double> points =
      make_point_set(workload.point_set, D, delaunay_points(workload, scale), seed);
  const long count = static_cast<long>(points.size()) / D;
  const std::vector<int> order = stream_insertion_order(points.data(), count, workload, seed);
  const char* const order_name = insertion_order_name(delaunay_order(workload));

  TriangulationVerdict verdict;
  DelaunayCounts counts;
  {
    Delaunay<D> by_value(*find_implementation("library"), points.data(), order);
    if (!by_value.run()) {
      std::printf("FAILED %s: the library's triangulation: %s\n", workload.name,
                  by_value.error().c_str());
      return false;
    }
    verdict = validate(by_value, points, false);
    counts = by_value.counts();
    if (!verdict.problem.empty()) {
      std::printf("FAILED %s: the library's triangulation: %s\n", workload.name,
                  verdict.problem.c_str());
      return false;
    }
  }
  std::printf("%-38s %7ld points, %-11s order: %8ld simplices, %6ld ghosts, %3ld duplicates, "
              "%9ld + %8ld calls: valid by the exact oracle\n",
              workload.name, count, order_name, verdict.finite, verdict.ghosts, counts.duplicates,
              counts.calls[DELAUNAY_ORIENT<D>], counts.calls[DELAUNAY_IN_SPHERE<D>]);
  bool ok = true;
  {
    Delaunay<D, SignImplementation> by_sign(library_sign_implementation(), points.data(), order);
    const bool same = by_sign.run() && simplex_hash(by_sign) == verdict.hash &&
                      same_counts(by_sign.counts(), counts);
    if (!same) {
      std::printf("FAILED %s: the sign-returning functions: %s\n", workload.name,
                  !by_sign.ok() ? by_sign.error().c_str()
                                : "other simplices or other calls than with the values");
    }
    ok = ok && same;
  }
  {
    Delaunay<D> by_reference(*find_implementation("reference"), points.data(), order);
    const bool same = by_reference.run() && simplex_hash(by_reference) == verdict.hash &&
                      same_counts(by_reference.counts(), counts);
    if (!same) {
      std::printf("FAILED %s: the 1996 code: %s\n", workload.name,
                  !by_reference.ok() ? by_reference.error().c_str()
                                     : "other simplices or other calls than the library");
    }
    ok = ok && same;
  }
  if (ok) {
    std::printf("%-38s the sign-returning functions and the 1996 code build the same simplices "
                "with the same calls\n", "");
  }
  std::fflush(stdout);
  return ok;
}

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

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> selected;
  double scale = 1.0;
  std::uint64_t seed = 0;
  long part = 1, parts = 1;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == "--workload" && has_value) {
      selected = split(argv[++i]);
    } else if (arg == "--scale" && has_value) {
      scale = std::atof(argv[++i]);
    } else if (arg == "--seed" && has_value) {
      seed = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--part" && has_value &&
               std::sscanf(argv[i + 1], "%ld/%ld", &part, &parts) == 2) {
      i++;
    } else {
      std::printf("usage: delaunay_validate [--workload LIST] [--part K/N] [--scale F] "
                  "[--seed N]\n"
                  "No timing: the triangulations of the Delaunay workloads of the benchmarks, "
                  "at their sizes,\nvalidated with the exact oracle, for the library's values, "
                  "its sign-returning functions\nand the 1996 code. See the comment at the top "
                  "of bench/delaunay_validate.cpp.\n");
      return 2;
    }
  }
  if (!(scale > 0.0) || parts < 1 || part < 1 || part > parts) {
    std::fprintf(stderr, "--scale must be positive and --part K/N have 1 <= K <= N\n");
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
  initialize_implementations();

  long index = 0, validated = 0;
  bool ok = true;
  for (const WorkloadSpec& workload : delaunay_suite()) {
    if (workload.dimension == 0) continue;
    const bool in_part = index++ % parts == part - 1;
    if (!in_part) continue;
    if (!selected.empty() &&
        std::find(selected.begin(), selected.end(), workload.name) == selected.end()) {
      continue;
    }
    ok = (workload.dimension == 2 ? validate_workload<2>(workload, scale, seed)
                                  : validate_workload<3>(workload, scale, seed)) && ok;
    validated++;
  }
  if (validated == 0) {
    std::fprintf(stderr, "no workload was selected\n");
    return 2;
  }
  std::printf("%s: %ld triangulation%s of the Delaunay suite at scale %g\n",
              ok ? "PASS" : "FAIL", validated, validated == 1 ? "" : "s", scale);
  return ok ? 0 : 1;
}
