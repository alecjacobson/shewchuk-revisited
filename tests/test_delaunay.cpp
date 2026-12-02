// The Delaunay triangulators (delaunay.h), validated with the exact oracle.
//
//   test_delaunay [quick|deep]
//
// The triangulators exist to produce realistic predicate call streams for
// the benchmarks, so what is tested is that they are correct algorithms
// driven by exact signs:
//
//   families     For every point-set family (point_sets.h), in two and three
//                dimensions, at a small and at a larger size, the
//                triangulation built with the library's predicates is a valid
//                Delaunay triangulation (validate() below), and the 1996
//                reference and every other exact implementation build the
//                same simplices. Where the points are in general position
//                the triangulation is unique: two insertion orders must give
//                the same simplices.
//   degenerate   Repeated points, input without enough affinely independent
//                points, input that starts with collinear and coplanar
//                points, and an implementation that does not return the 1996
//                signs.
//   ties         The grid families do ask for exactly degenerate tests and
//                the rounded families for tests the first filter cannot
//                decide (counted with the stage-instrumented reference).
//   negative     With the non-robust predicates of the 1996 file
//   control      (orient2dfast and so on) the result on points of a circle
//                or sphere and on the clusters IS caught, by the
//                triangulator or by validate(); on uniform points and on the
//                integer grid, where they are right, they build the
//                library's triangulation.
//
// validate() uses only the exact oracle:
//   * every neighbor link is mutual and joins two simplices that share the
//     facet; a ghost has the vertex at infinity in its last slot, a finite
//     simplex nowhere;
//   * every finite simplex is positively oriented;
//   * empty circumdisks and circumballs: no point is strictly inside the
//     disk or ball of a finite simplex, none strictly outside a hull facet,
//     and none on the line or plane of a hull facet inside that facet's own
//     circle. Small sets: every simplex against every point. Larger sets:
//     every simplex against the opposite vertex of each neighbor, which is
//     equivalent for a triangulation of the convex hull;
//   * every distinct point is a vertex, and the number of skipped duplicates
//     is the number of repeated points;
//   * the Euler relation of the triangulated sphere that the simplices and
//     ghosts form: V - E + F = 2 in the plane, V - E + F - T = 0 in space
//     (V counts the vertex at infinity; the edges and, in space, the
//     triangles are counted as sets), and every edge of the plane or
//     triangle of space belongs to exactly two simplices.
#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "delaunay.h"
#include "generators.h"
#include "implementations.h"
#include "oracle.h"
#include "point_sets.h"
#include "predicate_tap.h"
#include "shewchuk_ref.h"
#include "stages.h"

using namespace shewchuk_test;

namespace {

template <int D>
constexpr Pred ORIENT = D == 2 ? ORIENT2D : ORIENT3D;
template <int D>
constexpr Pred IN_SPHERE = D == 2 ? INCIRCLE : INSPHERE;

// Exact orient2d or orient3d of the D vertices `facet` and the point q.
template <int D>
int exact_orient(const Delaunay<D>& t, const int* facet, int q) {
  double coords[MAX_COORDS];
  for (int k = 0; k < D; k++) std::copy_n(t.point(facet[k]), D, coords + D * k);
  std::copy_n(t.point(q), D, coords + D * D);
  return oracle_sign(ORIENT<D>, coords);
}

// Exact incircle or insphere of the D + 1 vertices `simplex` and the point q.
template <int D>
int exact_in_sphere(const Delaunay<D>& t, const int* simplex, int q) {
  double coords[MAX_COORDS];
  for (int k = 0; k <= D; k++) std::copy_n(t.point(simplex[k]), D, coords + D * k);
  std::copy_n(t.point(q), D, coords + D * (D + 1));
  return oracle_sign(IN_SPHERE<D>, coords);
}

// Is the point q in conflict with the simplex (strictly inside its disk or
// ball; for a ghost: strictly outside the hull facet, or on its line or
// plane and inside the disk or ball of the simplex behind it)?
template <int D>
bool exact_conflict(const Delaunay<D>& t, const typename Delaunay<D>::Simplex& simplex, int q) {
  if (!Delaunay<D>::is_ghost(simplex)) return exact_in_sphere(t, simplex.v, q) > 0;
  const int side = exact_orient(t, simplex.v, q);
  if (side != 0) return side > 0;
  return exact_in_sphere(t, t.simplices()[static_cast<std::size_t>(simplex.n[D])].v, q) > 0;
}

struct Verdict {
  std::string problem;     // empty: a valid Delaunay triangulation
  std::uint64_t hash = 0;  // of the finite simplices
  long finite = 0, ghosts = 0;
};

// The finite simplices in a canonical form, hashed: triangles rotated so
// that the smallest vertex comes first, tetrahedra with sorted vertices
// (their orientation is that of the points), the list sorted.
template <int D>
std::uint64_t simplex_hash(const Delaunay<D>& t) {
  std::vector<std::array<int, 4>> canonical;
  for (const auto& simplex : t.simplices()) {
    if (Delaunay<D>::is_dead(simplex) || Delaunay<D>::is_ghost(simplex)) continue;
    std::array<int, 4> entry = {0, 0, 0, 0};
    std::copy_n(simplex.v, D + 1, entry.begin());
    if (D == 2) {
      std::rotate(entry.begin(), std::min_element(entry.begin(), entry.begin() + 3),
                  entry.begin() + 3);
    } else {
      std::sort(entry.begin(), entry.end());
    }
    canonical.push_back(entry);
  }
  std::sort(canonical.begin(), canonical.end());
  Hash64 hash;
  for (const auto& entry : canonical) {
    for (const int vertex : entry) hash.add(static_cast<std::uint64_t>(vertex));
  }
  return hash.value();
}

template <int D>
Verdict validate(const Delaunay<D>& t, const std::vector<double>& points, bool every_point) {
  using Simplex = typename Delaunay<D>::Simplex;
  const int K = D + 1;
  const int num_points = static_cast<int>(points.size() / D);
  const std::vector<Simplex>& simplices = t.simplices();
  const int count = static_cast<int>(simplices.size());
  Verdict verdict;
  std::vector<char> is_vertex(static_cast<std::size_t>(num_points), 0);
  std::set<std::pair<int, int>> edges;
  std::set<std::array<int, 3>> triangles;  // in space: the facets of the simplices

  // Structure.
  for (int s = 0; s < count; s++) {
    const Simplex& simplex = simplices[static_cast<std::size_t>(s)];
    if (Delaunay<D>::is_dead(simplex)) continue;
    (Delaunay<D>::is_ghost(simplex) ? verdict.ghosts : verdict.finite)++;
    for (int k = 0; k < K; k++) {
      const int vertex = simplex.v[k];
      const bool infinite = vertex == DELAUNAY_INFINITE;
      if (infinite ? k != D : (vertex < 0 || vertex >= num_points)) {
        verdict.problem = "a simplex has a vertex that is no point, or infinity in a wrong slot";
        return verdict;
      }
      if (!infinite) is_vertex[static_cast<std::size_t>(vertex)] = 1;
      for (int m = 0; m < k; m++) {
        if (simplex.v[m] == vertex) {
          verdict.problem = "a simplex has a repeated vertex";
          return verdict;
        }
        edges.insert(std::minmax(simplex.v[m], vertex));
      }
    }
    for (int i = 0; D == 3 && i < K; i++) {
      std::array<int, 3> triangle;
      for (int k = 0, m = 0; k < K; k++) {
        if (k != i) triangle[static_cast<std::size_t>(m++)] = simplex.v[k];
      }
      std::sort(triangle.begin(), triangle.end());
      triangles.insert(triangle);
    }
    for (int i = 0; i < K; i++) {
      const int u = simplex.n[i];
      if (u < 0 || u >= count || u == s || Delaunay<D>::is_dead(simplices[static_cast<std::size_t>(u)])) {
        verdict.problem = "a neighbor link points to no simplex";
        return verdict;
      }
      const Simplex& other = simplices[static_cast<std::size_t>(u)];
      int j = 0;
      while (j < K && other.n[j] != s) j++;
      bool shared = j < K;
      for (int k = 0; shared && k < K; k++) {
        if (k == i) continue;
        bool found = false;
        for (int m = 0; m < K; m++) found = found || (m != j && other.v[m] == simplex.v[k]);
        shared = found;
      }
      if (!shared) {
        verdict.problem = "a neighbor link is not mutual, or the two simplices do not share the facet";
        return verdict;
      }
    }
  }

  // Geometry.
  for (int s = 0; s < count; s++) {
    const Simplex& simplex = simplices[static_cast<std::size_t>(s)];
    if (Delaunay<D>::is_dead(simplex)) continue;
    if (!Delaunay<D>::is_ghost(simplex) && exact_orient(t, simplex.v, simplex.v[D]) <= 0) {
      verdict.problem = "a finite simplex is not positively oriented";
      return verdict;
    }
    if (every_point) {
      for (int q = 0; q < num_points; q++) {
        if (exact_conflict(t, simplex, q)) {
          verdict.problem = "not Delaunay: a point is in conflict with a simplex";
          return verdict;
        }
      }
    } else {
      for (int i = 0; i < K; i++) {
        const Simplex& other = simplices[static_cast<std::size_t>(simplex.n[i])];
        int j = 0;
        while (other.n[j] != s) j++;
        if (other.v[j] != DELAUNAY_INFINITE && exact_conflict(t, simplex, other.v[j])) {
          verdict.problem = "not Delaunay: the opposite vertex of a neighbor is in conflict with a simplex";
          return verdict;
        }
      }
    }
  }

  // Every distinct point is a vertex.
  std::vector<int> sorted(static_cast<std::size_t>(num_points));
  for (int i = 0; i < num_points; i++) sorted[static_cast<std::size_t>(i)] = i;
  const auto less = [&](int a, int b) {
    return std::lexicographical_compare(t.point(a), t.point(a) + D, t.point(b), t.point(b) + D);
  };
  std::sort(sorted.begin(), sorted.end(), less);
  long distinct = 0;
  for (int i = 0; i < num_points; i++) {
    if (i == 0 || less(sorted[static_cast<std::size_t>(i - 1)], sorted[static_cast<std::size_t>(i)])) distinct++;
  }
  const long vertices = std::count(is_vertex.begin(), is_vertex.end(), 1);
  if (vertices != distinct || t.counts().vertices != distinct ||
      t.counts().duplicates != num_points - distinct) {
    verdict.problem = "the vertices are not the distinct points, or the duplicates are miscounted";
    return verdict;
  }

  // Euler relation of the sphere made of the simplices and the ghosts, every
  // kind of cell counted as a set, and every facet in exactly two simplices.
  const long v = vertices + 1, e = static_cast<long>(edges.size()),
             f = static_cast<long>(triangles.size()), top = verdict.finite + verdict.ghosts;
  const bool euler = D == 2 ? (2 * e == 3 * top && v - e + top == 2)
                            : (2 * f == 4 * top && v - e + f - top == 0);
  if (!euler) {
    verdict.problem = "the Euler relation does not hold";
    return verdict;
  }
  verdict.hash = simplex_hash(t);
  return verdict;
}

// The implementations of this project that must build the same triangulation.
bool is_exact_project_implementation(const Implementation& implementation) {
  for (const char* name : {"reference", "library", "library_portable", "library_expansion_only"}) {
    if (std::strcmp(implementation.name, name) == 0) return true;
  }
  return false;
}

bool returns_reference_signs(const Implementation& implementation) {
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!implementation.same_signs_as_reference(static_cast<Pred>(p))) return false;
  }
  return true;
}

// Builds one point set with every implementation. The library's
// triangulation is validated; the reference and every other exact
// implementation of the project must build the same simplices, which makes
// theirs valid too. Returns the hash of those simplices (0 if the library's
// triangulation is not valid).
template <int D>
std::uint64_t test_point_set(const char* family, long count, std::uint64_t point_seed,
                             std::uint64_t order_seed, bool every_point) {
  const std::vector<double> points = make_point_set(family, D, count, point_seed);
  const long n = static_cast<long>(points.size() / D);
  CHECK(n >= D + 1);
  const std::vector<int> order = delaunay_insertion_order(points.data(), n, D, order_seed);

  Delaunay<D> exact(*find_implementation("library"), points.data(), order);
  CHECK(exact.run());
  if (!exact.ok()) {
    std::printf("library: delaunay%dd %s n=%ld: %s\n", D, family, n, exact.error().c_str());
    return 0;
  }
  const Verdict verdict = validate(exact, points, every_point);
  CHECK(verdict.problem.empty());
  if (!verdict.problem.empty()) {
    std::printf("library: delaunay%dd %s n=%ld: %s\n", D, family, n, verdict.problem.c_str());
    return 0;
  }
  const DelaunayCounts& counts = exact.counts();
  std::printf("delaunay%dd %-14s n=%-6ld order=%-2" PRIu64 " simplices=%-6ld ghosts=%-5ld "
              "duplicates=%-3ld calls: orient=%-7ld in_sphere=%-7ld %s\n",
              D, family, n, order_seed, verdict.finite, verdict.ghosts, counts.duplicates,
              counts.calls[ORIENT<D>], counts.calls[IN_SPHERE<D>],
              every_point ? "(every point checked)" : "(neighbors checked)");

  for (const Implementation& implementation : all_implementations()) {
    if (!std::strcmp(implementation.name, "library")) continue;
    const bool ours = is_exact_project_implementation(implementation);
    if (!ours) {
      // A comparator: reported, not a failure of this project. The slow GMP
      // one only on the small sets.
      if (!implementation.comparator || implementation.unavailable_reason() != nullptr ||
          !returns_reference_signs(implementation)) {
        continue;
      }
      if (!every_point && std::strcmp(implementation.name, "gmp_rational") == 0) continue;
    }
    Delaunay<D> t(implementation, points.data(), order);
    const bool same = t.run() && simplex_hash(t) == verdict.hash;
    if (ours) {
      CHECK(same);
    }
    if (!same) {
      std::printf("%s%s: delaunay%dd %s n=%ld: %s\n", ours ? "" : "COMPARATOR ",
                  implementation.name, D, family, n,
                  !t.ok() ? t.error().c_str()
                          : validate(t, points, every_point).problem.empty()
                                ? "another valid Delaunay triangulation"
                                : "NOT a Delaunay triangulation");
    }
  }
  return verdict.hash;
}

template <int D>
void test_families(bool deep) {
  const long small = D == 2 ? 48 : 32;
  const long large = deep ? (D == 2 ? 20000 : 6000) : (D == 2 ? 400 : 216);
  for (const PointSetFamily& family : all_point_set_families()) {
    if (!point_set_family_exists(family.name, D)) continue;
    const std::uint64_t first = test_point_set<D>(family.name, small, 1, 1, true);
    const std::uint64_t second = test_point_set<D>(family.name, small, 1, 2, true);
    CHECK(test_point_set<D>(family.name, small, 2, 3, true) != 0);
    const std::uint64_t third = test_point_set<D>(family.name, large, 3, 4, false);
    const std::uint64_t fourth = test_point_set<D>(family.name, large, 3, 5, false);
    CHECK(first != 0 && second != 0 && third != 0 && fourth != 0);
    // In general position the Delaunay triangulation is unique.
    if (!std::strcmp(family.name, "uniform") || !std::strcmp(family.name, "jittered_grid")) {
      CHECK(first == second);
      CHECK(third == fourth);
    }
  }
}

// --- Degenerate input --------------------------------------------------------

template <int D>
std::vector<int> identity_order(const std::vector<double>& points) {
  std::vector<int> order(points.size() / D);
  for (std::size_t i = 0; i < order.size(); i++) order[i] = static_cast<int>(i);
  return order;
}

void test_degenerate_input() {
  const Implementation& library = *find_implementation("library");

  // Repeated points, in the order given and in the insertion order: skipped
  // and counted (validate() compares the count with the number of repeats).
  // Zero and negative zero are the same coordinate.
  {
    std::vector<double> points = make_point_set("uniform", 2, 40, 7);
    for (int i = 0; i < 24; i++) points.push_back(points[static_cast<std::size_t>(i)]);
    points.insert(points.end(), {0.0, 0.25, -0.0, 0.25});
    Delaunay2D in_order(library, points.data(), identity_order<2>(points));
    CHECK(in_order.run() && in_order.counts().duplicates == 13);
    CHECK(validate(in_order, points, true).problem.empty());
    Delaunay2D shuffled(library, points.data(),
                        delaunay_insertion_order(points.data(), static_cast<long>(points.size() / 2), 2, 9));
    CHECK(shuffled.run() && shuffled.counts().duplicates == 13);
    CHECK(validate(shuffled, points, true).problem.empty());
  }
  {
    std::vector<double> points = make_point_set("grid", 3, 27, 7);
    const std::vector<double> copy = points;
    points.insert(points.end(), copy.begin(), copy.end());
    Delaunay3D t(library, points.data(),
                 delaunay_insertion_order(points.data(), static_cast<long>(points.size() / 3), 3, 9));
    CHECK(t.run() && t.counts().duplicates == 27);
    CHECK(validate(t, points, true).problem.empty());
  }

  // No D + 1 affinely independent points: an error, not a triangulation.
  {
    std::vector<double> line, plane, two = {0.0, 0.0, 1.0, 1.0};
    for (int i = 0; i < 20; i++) {
      line.insert(line.end(), {0.5 * i, 1.0 - 0.25 * i});
      plane.insert(plane.end(), {1.0 * (i % 5), 1.0 * (i / 5), 2.0 * (i % 5) - 3.0 * (i / 5)});
    }
    Delaunay2D collinear(library, line.data(), identity_order<2>(line));
    CHECK(!collinear.run() && !collinear.error().empty());
    Delaunay3D coplanar(library, plane.data(), identity_order<3>(plane));
    CHECK(!coplanar.run() && !coplanar.error().empty());
    Delaunay2D too_few(library, two.data(), identity_order<2>(two));
    CHECK(!too_few.run() && !too_few.error().empty());
    Delaunay2D none(library, two.data(), std::vector<int>());
    CHECK(!none.run() && !none.error().empty());
  }

  // Input that starts with repeated, collinear and coplanar points: the
  // first simplex is found further on, and the points before it are inserted
  // afterwards, on its edges and faces and on the hull.
  {
    std::vector<double> points;
    for (int i = 0; i < 6; i++) points.insert(points.end(), {1.0 * (i / 2), 2.0 * (i / 2)});
    const std::vector<double> more = make_point_set("grid", 2, 16, 3);
    points.insert(points.end(), more.begin(), more.end());
    points.insert(points.end(), {0.5, 1.0, 1.5, 3.0});
    Delaunay2D t(library, points.data(), identity_order<2>(points));
    CHECK(t.run() && t.counts().duplicates == 3);
    CHECK(validate(t, points, true).problem.empty());
  }
  {
    std::vector<double> points;
    for (int i = 0; i < 5; i++) points.insert(points.end(), {1.0 * i, 1.0 * i, 1.0 * i});
    for (int i = 0; i < 5; i++) points.insert(points.end(), {1.0 * i, 2.0 * i, 1.0 * i});
    const std::vector<double> more = make_point_set("grid", 3, 27, 3);
    points.insert(points.end(), more.begin(), more.end());
    points.insert(points.end(), {0.5, 0.5, 0.5, 2.5, 5.0, 2.5});
    Delaunay3D t(library, points.data(), identity_order<3>(points));
    CHECK(t.run() && t.counts().duplicates == 1);
    CHECK(validate(t, points, true).problem.empty());
  }

  // An implementation that breaks ties symbolically, or uses another
  // orientation convention, is refused: its signs are not the ones the
  // triangulator's rules are stated for.
  {
    const std::vector<double> points = make_point_set("uniform", 2, 20, 7);
    Implementation perturbing = library;
    perturbing.perturbs_zero[INCIRCLE] = true;
    Delaunay2D t(perturbing, points.data(), identity_order<2>(points));
    CHECK(!t.ok() && !t.run() && t.simplices().empty());
    Implementation unoriented = library;
    unoriented.unoriented[INSPHERE] = true;
    const std::vector<double> space = make_point_set("uniform", 3, 20, 7);
    Delaunay3D u(unoriented, space.data(), identity_order<3>(space));
    CHECK(!u.ok() && !u.run());
  }
}

// --- Ties ----------------------------------------------------------------------

// Counts, per predicate, the calls, the exact zeros and the calls the first
// filter of the 1996 code does not decide.
class Tally : public PredicateTap {
 public:
  double call(Pred pred, const double* coords) override {
    int stage = -1;
    const double value = staged_reference_call(pred, coords, &stage);
    calls[pred]++;
    if (value == 0.0) zeros[pred]++;
    if (stage != STAGE_A0 && stage != STAGE_A) undecided[pred]++;
    return value;
  }
  long calls[NUM_PREDS] = {}, zeros[NUM_PREDS] = {}, undecided[NUM_PREDS] = {};
};

template <int D>
Tally tally(const char* family, long count) {
  const std::vector<double> points = make_point_set(family, D, count, 11);
  const long n = static_cast<long>(points.size() / D);
  Tally result;
  set_predicate_tap(&result);
  Delaunay<D> t(tap_implementation(), points.data(),
                delaunay_insertion_order(points.data(), n, D, 11));
  CHECK(t.run());
  set_predicate_tap(nullptr);
  std::printf("delaunay%dd %-14s n=%-5ld %s: %ld calls, %ld zero, %ld behind the first filter; "
              "%s: %ld calls, %ld zero, %ld behind the first filter\n",
              D, family, n, PRED_NAME[ORIENT<D>], result.calls[ORIENT<D>], result.zeros[ORIENT<D>],
              result.undecided[ORIENT<D>], PRED_NAME[IN_SPHERE<D>], result.calls[IN_SPHERE<D>],
              result.zeros[IN_SPHERE<D>], result.undecided[IN_SPHERE<D>]);
  return result;
}

template <int D>
void test_ties() {
  const long count = D == 2 ? 900 : 512;
  const Pred orient = ORIENT<D>, in_sphere = IN_SPHERE<D>;
  // General position: no zero at all.
  const Tally uniform = tally<D>("uniform", count);
  CHECK(uniform.zeros[orient] == 0 && uniform.zeros[in_sphere] == 0);
  // Exactly degenerate: at least a tenth of the in-circle or in-sphere tests
  // is an exact zero, and so are some orientation tests.
  const Tally grid = tally<D>("grid", count);
  CHECK(10 * grid.zeros[in_sphere] >= grid.calls[in_sphere]);
  CHECK(grid.zeros[orient] > 0);
  // Near-degenerate: the first filter leaves tests open, and most of those
  // are not zero.
  const Tally rotated = tally<D>("rotated_grid", count);
  CHECK(20 * rotated.undecided[in_sphere] >= rotated.calls[in_sphere]);
  CHECK(2 * rotated.zeros[in_sphere] < rotated.undecided[in_sphere]);
  const Tally round = tally<D>(D == 2 ? "circle" : "sphere", D == 2 ? 300 : 100);
  CHECK(2 * round.undecided[in_sphere] >= round.calls[in_sphere]);
}

// --- Negative control ----------------------------------------------------------

double* unconst(const double* p) { return const_cast<double*>(p); }
double fast_orient2d(const double* a, const double* b, const double* c) {
  return shewchuk_ref_orient2dfast(unconst(a), unconst(b), unconst(c));
}
double fast_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return shewchuk_ref_orient3dfast(unconst(a), unconst(b), unconst(c), unconst(d));
}
double fast_incircle(const double* a, const double* b, const double* c, const double* d) {
  return shewchuk_ref_incirclefast(unconst(a), unconst(b), unconst(c), unconst(d));
}
double fast_insphere(const double* a, const double* b, const double* c, const double* d,
                     const double* e) {
  return shewchuk_ref_inspherefast(unconst(a), unconst(b), unconst(c), unconst(d), unconst(e));
}
const char* always_available() { return nullptr; }

// True if the triangulation of the point set with the non-robust predicates
// fails or is not a valid Delaunay triangulation.
template <int D>
bool non_robust_is_caught(const char* family, long count, std::uint64_t* hash) {
  static const Implementation non_robust = {
      "non_robust", "NEGATIVE CONTROL: orient2dfast etc. of the 1996 file", fast_orient2d,
      fast_orient3d, fast_incircle, fast_insphere, always_available};
  const std::vector<double> points = make_point_set(family, D, count, 5);
  const long n = static_cast<long>(points.size() / D);
  Delaunay<D> t(non_robust, points.data(), delaunay_insertion_order(points.data(), n, D, 5));
  if (!t.run()) {
    std::printf("negative control, delaunay%dd %s n=%ld: caught by the triangulator: %s\n", D,
                family, n, t.error().c_str());
    return true;
  }
  const Verdict verdict = validate(t, points, false);
  *hash = verdict.hash;
  if (verdict.problem.empty()) return false;
  std::printf("negative control, delaunay%dd %s n=%ld: caught by the validation: %s\n", D, family,
              n, verdict.problem.c_str());
  return true;
}

template <int D>
void test_negative_control() {
  const long count = D == 2 ? 600 : 343;
  std::uint64_t hash = 0;
  CHECK(non_robust_is_caught<D>(D == 2 ? "circle" : "sphere", count, &hash));
  CHECK(non_robust_is_caught<D>("clusters", count, &hash));
  // Where the control is right it builds the triangulation every exact
  // implementation builds: on points in general position, and on the integer
  // grid, whose determinants it computes without a rounding error.
  for (const char* family : {"uniform", "grid"}) {
    CHECK(!non_robust_is_caught<D>(family, count, &hash));
    const std::vector<double> points = make_point_set(family, D, count, 5);
    const long n = static_cast<long>(points.size() / D);
    Delaunay<D> exact(*find_implementation("library"), points.data(),
                      delaunay_insertion_order(points.data(), n, D, 5));
    CHECK(exact.run() && simplex_hash(exact) == hash);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const bool deep = argc > 1 && std::strcmp(argv[1], "deep") == 0;
  initialize_implementations();
  test_families<2>(deep);
  test_families<3>(deep);
  test_degenerate_input();
  test_ties<2>();
  test_ties<3>();
  test_negative_control<2>();
  test_negative_control<3>();
  return finish(deep ? "Delaunay triangulators (deep)" : "Delaunay triangulators");
}
