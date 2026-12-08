// Validation of a triangulation of delaunay.h with the exact oracle (oracle.h)
// alone: no predicate of any implementation is asked, so the predicates that
// built a triangulation are never the judge of it.
//
// validate() checks, for a triangulation built with any table of predicates
// (Delaunay<D, Predicates>):
//   * every neighbor link is mutual and joins two simplices that share the
//     facet; a ghost has the vertex at infinity in its last slot, a finite
//     simplex nowhere;
//   * every finite simplex is positively oriented;
//   * empty circumdisks and circumballs: no point is strictly inside the
//     disk or ball of a finite simplex, none strictly outside a hull facet,
//     and none on the line or plane of a hull facet inside that facet's own
//     circle. With `every_point`: every simplex against every point. Without:
//     every simplex against the opposite vertex of each neighbor, which is
//     equivalent for a triangulation of the convex hull;
//   * every distinct point is a vertex, and the number of skipped duplicates
//     is the number of repeated points;
//   * the Euler relation of the triangulated sphere that the simplices and
//     ghosts form: V - E + F = 2 in the plane, V - E + F - T = 0 in space
//     (V counts the vertex at infinity; the edges and, in space, the
//     triangles are counted as sets), and every edge of the plane or
//     triangle of space belongs to exactly two simplices.
//
// simplex_hash() is a hash of the finite simplices in a canonical form: two
// triangulations of one point set have the same hash if they have the same
// simplices, whatever the order in which they were built. A triangulation
// with the hash of a validated one is valid.
//
// Used by test_delaunay.cpp, test_delaunay_degenerate.cpp and
// bench/delaunay_validate.cpp (the triangulations the benchmarks build, at
// their sizes).
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "delaunay.h"
#include "generators.h"
#include "oracle.h"
#include "predicate_ids.h"

namespace shewchuk_test {

template <int D>
constexpr Pred DELAUNAY_ORIENT = D == 2 ? ORIENT2D : ORIENT3D;
template <int D>
constexpr Pred DELAUNAY_IN_SPHERE = D == 2 ? INCIRCLE : INSPHERE;

// Exact orient2d or orient3d of the D vertices `facet` and the point q.
template <int D, class Predicates>
int exact_orient(const Delaunay<D, Predicates>& t, const int* facet, int q) {
  double coords[MAX_COORDS];
  for (int k = 0; k < D; k++) std::copy_n(t.point(facet[k]), D, coords + D * k);
  std::copy_n(t.point(q), D, coords + D * D);
  return oracle_sign(DELAUNAY_ORIENT<D>, coords);
}

// Exact incircle or insphere of the D + 1 vertices `simplex` and the point q.
template <int D, class Predicates>
int exact_in_sphere(const Delaunay<D, Predicates>& t, const int* simplex, int q) {
  double coords[MAX_COORDS];
  for (int k = 0; k <= D; k++) std::copy_n(t.point(simplex[k]), D, coords + D * k);
  std::copy_n(t.point(q), D, coords + D * (D + 1));
  return oracle_sign(DELAUNAY_IN_SPHERE<D>, coords);
}

// Is the point q in conflict with the simplex (strictly inside its disk or
// ball; for a ghost: strictly outside the hull facet, or on its line or
// plane and inside the disk or ball of the simplex behind it)?
template <int D, class Predicates>
bool exact_conflict(const Delaunay<D, Predicates>& t,
                    const typename Delaunay<D, Predicates>::Simplex& simplex, int q) {
  if (!Delaunay<D, Predicates>::is_ghost(simplex)) return exact_in_sphere(t, simplex.v, q) > 0;
  const int side = exact_orient(t, simplex.v, q);
  if (side != 0) return side > 0;
  return exact_in_sphere(t, t.simplices()[static_cast<std::size_t>(simplex.n[D])].v, q) > 0;
}

struct TriangulationVerdict {
  std::string problem;     // empty: a valid Delaunay triangulation
  std::uint64_t hash = 0;  // of the finite simplices
  long finite = 0, ghosts = 0;
};

// The finite simplices in a canonical form, hashed: triangles rotated so
// that the smallest vertex comes first, tetrahedra with sorted vertices
// (their orientation is that of the points), the list sorted.
template <int D, class Predicates>
std::uint64_t simplex_hash(const Delaunay<D, Predicates>& t) {
  std::vector<std::array<int, 4>> canonical;
  for (const auto& simplex : t.simplices()) {
    if (Delaunay<D, Predicates>::is_dead(simplex) || Delaunay<D, Predicates>::is_ghost(simplex)) {
      continue;
    }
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

template <int D, class Predicates>
TriangulationVerdict validate(const Delaunay<D, Predicates>& t, const std::vector<double>& points,
                              bool every_point) {
  using Triangulation = Delaunay<D, Predicates>;
  using Simplex = typename Triangulation::Simplex;
  const int K = D + 1;
  const int num_points = static_cast<int>(points.size() / D);
  const std::vector<Simplex>& simplices = t.simplices();
  const int count = static_cast<int>(simplices.size());
  TriangulationVerdict verdict;
  std::vector<char> is_vertex(static_cast<std::size_t>(num_points), 0);
  std::set<std::pair<int, int>> edges;
  std::set<std::array<int, 3>> triangles;  // in space: the facets of the simplices

  // Structure.
  for (int s = 0; s < count; s++) {
    const Simplex& simplex = simplices[static_cast<std::size_t>(s)];
    if (Triangulation::is_dead(simplex)) continue;
    (Triangulation::is_ghost(simplex) ? verdict.ghosts : verdict.finite)++;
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
      if (u < 0 || u >= count || u == s ||
          Triangulation::is_dead(simplices[static_cast<std::size_t>(u)])) {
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
    if (Triangulation::is_dead(simplex)) continue;
    if (!Triangulation::is_ghost(simplex) && exact_orient(t, simplex.v, simplex.v[D]) <= 0) {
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

}  // namespace shewchuk_test
