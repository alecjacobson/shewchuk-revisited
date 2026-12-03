// Incremental Delaunay triangulation in two and three dimensions, written for
// this project's tests and benchmarks (no third-party code): it turns a point
// set into the sequence of predicate calls a mesh generator makes. It is not
// part of the library.
//
// The algorithm is Bowyer-Watson insertion with ghost simplices:
//
//   order     Points are inserted in a biased randomized insertion order
//             (delaunay_insertion_order): shuffled, cut into rounds of
//             doubling size, each round sorted along a Z-order curve over
//             the ranks of the coordinates, so that consecutive points are
//             close to each other whatever the distribution of the points.
//   locate    A walk from the simplex created last towards the new point:
//             it crosses a facet when the point is strictly beyond it
//             (orient2d, orient3d), trying the facets in a pseudo-random
//             rotation and never the facet it came through.
//   conflict  The simplices whose open circumdisk or circumball contains the
//             point (incircle, insphere > 0) are found by a breadth-first
//             search from the located one and removed; every facet between a
//             removed and a kept simplex is joined to the new point.
//   hull      The convex hull is closed by ghost simplices: a hull facet and
//             a vertex at infinity. A ghost is in conflict with a point
//             strictly outside its hull facet; with a point exactly on the
//             line or plane of that facet if and only if the finite simplex
//             behind the facet is in conflict.
//
// Degenerate input, and how ties are resolved. Only the signs of the four
// predicates are used, and a zero is never perturbed:
//
//   * incircle or insphere == 0 (cocircular, cospherical): not in conflict.
//     The result is a Delaunay triangulation in the weak sense: no vertex is
//     strictly inside a circumdisk or circumball. Which of the valid
//     triangulations it is depends on the insertion order, and on nothing
//     else: implementations that return the same signs build the same one.
//   * orient == 0 during the walk: the facet is not crossed. The walk ends in
//     a simplex whose closure contains the point.
//   * a point with the coordinates of an earlier vertex is skipped and
//     counted (counts().duplicates).
//   * a point on a hull facet (collinear or coplanar with it) becomes a hull
//     vertex; the hull then has flat angles.
//   * input without D + 1 affinely independent points is an error.
//
// Why no flat simplex is ever created, given exact signs. Let p be the new
// point and f a facet between a simplex t in conflict and a simplex u that is
// not. If p were on the line or plane of f, the disks or balls of t and u
// would cut that line or plane in the same segment or disk (the one through
// the vertices of f), so p would be strictly inside both or neither: a
// contradiction. The rule for ghosts above is the same statement with u at
// infinity. So p is strictly on the inner side of every such facet, and the
// simplex that joins f to p has the orientation of the one it replaces. The
// simplices in conflict are connected and their union is star-shaped around
// p (the lifted triangulation is a convex surface, weakly convex where points
// are cocircular or cospherical, and the simplices in conflict are its facets
// visible from the lifted p), so the search finds all of them.
//
// With signs that are not exact none of this holds. The triangulator then
// reports an error (the walk does not end, or the removed region is not
// bounded by a closed surface) or returns a complex that is not Delaunay; it
// does not crash. tests/test_delaunay.cpp checks both directions.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "implementations.h"
#include "predicate_ids.h"

namespace shewchuk_test {

// The vertex at infinity of a ghost simplex.
inline constexpr int DELAUNAY_INFINITE = -1;

struct DelaunayCounts {
  long vertices = 0;    // points that became vertices
  long duplicates = 0;  // points skipped: an earlier vertex has the same coordinates
  long calls[NUM_PREDS] = {0, 0, 0, 0};  // predicate calls made
  long walk_steps = 0;  // facets crossed by point location
  long removed = 0;     // simplices in conflict, removed
  long created = 0;     // simplices created
};

// A biased randomized insertion order for `count` points of `dimension`
// coordinates each: a permutation of 0 .. count-1. Deterministic in `seed`
// and in the coordinates; uses no predicate.
std::vector<int> delaunay_insertion_order(const double* points, long count, int dimension,
                                          std::uint64_t seed);

// D = 2: triangles, orient2d and incircle. D = 3: tetrahedra, orient3d and
// insphere (and three orient2d calls per candidate while it looks for the
// first three points that are not collinear).
//
// Predicates: the table the four predicates are taken from. An Implementation
// (the default) returns doubles, of which only the sign is used. Another
// table may return the sign itself as an int, as shewchuk_<name>_sign() does
// (the benchmark harness has one, bench/sign_kernel.h): the triangulator
// compares what it gets with zero and does nothing else with it, so both
// build the same triangulation of finite points. (They differ for a
// coordinate that is not finite, which no point set has: a NaN is neither
// positive nor negative, SHEWCHUK_SIGN_NOT_FINITE is positive.) A table needs
// the members the constructor and the four calls use: orient2d, orient3d,
// incircle, insphere, name and same_signs_as_reference().
//
// The member functions are defined in delaunay_impl.h. delaunay.cpp
// instantiates them for Implementation; a translation unit that wants another
// table includes that header and instantiates them itself.
//
// (The default of the second parameter stands on a declaration of its own:
// tools/check_draw_order.py reads these sources, and a `=` in the parameter
// list of the definition is what it takes for the start of an initializer.)
template <int D, class Predicates = Implementation>
class Delaunay;

template <int D, class Predicates>
class Delaunay {
 public:
  // What a predicate returns: double, or int.
  using Value = decltype(std::declval<const Predicates&>().orient2d(nullptr, nullptr, nullptr));
  static constexpr int K = D + 1;  // vertices of a simplex
  static constexpr int DEAD = -2;

  struct Simplex {
    // Vertex numbers. A finite simplex is positively oriented: orient2d or
    // orient3d of its vertices in this order is positive. A ghost has
    // DELAUNAY_INFINITE in the last slot and its hull facet in the others,
    // ordered so that orient2d or orient3d of the facet and a point is
    // positive exactly for the points strictly outside the hull. A free
    // entry of the array has DEAD in v[0].
    int v[K];
    // n[i]: the simplex on the other side of the facet opposite v[i].
    int n[K];
  };

  // `points` holds D coordinates per point and must outlive the object;
  // `order` lists the points to insert. `predicates` must return the signs
  // of the 1996 predicates (Implementation::same_signs_as_reference).
  Delaunay(const Predicates& predicates, const double* points, std::vector<int> order);

  // Inserts the next point of the order (the first call inserts the first
  // D + 1 affinely independent ones). Returns false if there was none left or
  // the triangulation has failed; see ok().
  bool step();
  // Inserts every remaining point. Returns ok().
  bool run() {
    while (step()) {
    }
    return ok();
  }

  bool ok() const { return error_.empty(); }
  const std::string& error() const { return error_; }
  // Points of the order consumed so far (inserted or skipped as duplicates).
  long consumed() const { return static_cast<long>(next_); }
  long remaining() const { return static_cast<long>(order_.size() - next_); }
  const DelaunayCounts& counts() const { return counts_; }

  // The simplices, ghosts included; skip the entries for which is_dead().
  const std::vector<Simplex>& simplices() const { return simplices_; }
  static bool is_dead(const Simplex& simplex) { return simplex.v[0] == DEAD; }
  static bool is_ghost(const Simplex& simplex) { return simplex.v[D] == DELAUNAY_INFINITE; }
  const double* point(int vertex) const { return points_ + D * vertex; }
  // The slot of vertex k (0 .. D-1) of the facet opposite slot i. The facet's
  // vertices are listed in the order for which orient2d or orient3d of the
  // facet and the vertex in slot i is positive.
  static constexpr int facet_slot(int i, int k) {
    if constexpr (D == 2) {
      constexpr int slots[3][2] = {{1, 2}, {2, 0}, {0, 1}};
      return slots[i][k];
    } else {
      constexpr int slots[4][3] = {{1, 3, 2}, {0, 2, 3}, {0, 3, 1}, {0, 1, 2}};
      return slots[i][k];
    }
  }

 private:
  static constexpr int NONE = -1;         // a neighbor slot not linked yet
  static constexpr int DUPLICATE = -1;    // locate(): the point is an existing vertex
  static constexpr int LOCATE_FAILED = -2;
  struct BoundaryFacet {
    int simplex, slot;
  };
  struct Link {
    std::uint64_t key;
    int epoch, simplex, slot;
  };
  bool start();
  void insert(int vertex);
  int locate(const double* q);
  bool in_conflict(int simplex, const double* q);
  Value orient_facet(const Simplex& simplex, int i, const double* q);
  Value in_sphere(const Simplex& simplex, const double* q);
  int allocate();
  void fail(const char* message);

  const Predicates predicates_;
  const double* points_;
  std::vector<int> order_;
  std::size_t next_ = 0;
  std::vector<Simplex> simplices_;
  // Per simplex: 2 * (the insertion that looked at it last) + (in conflict).
  std::vector<int> state_;
  std::vector<int> free_;
  std::vector<int> cavity_;
  std::vector<BoundaryFacet> boundary_;
  // Open-addressing table that pairs up the facets between new simplices.
  std::vector<Link> links_;
  int link_shift_ = 64;
  int epoch_ = 0;
  int hint_ = -1;  // where the next walk starts: a finite simplex
  std::uint64_t walk_random_ = 0x9E3779B97F4A7C15ull;
  DelaunayCounts counts_;
  std::string error_;
};

using Delaunay2D = Delaunay<2>;
using Delaunay3D = Delaunay<3>;

// Either triangulator, for callers that learn the dimension (2 or 3) at run
// time.
class AnyDelaunay {
 public:
  AnyDelaunay(int dimension, const Implementation& predicates, const double* points,
              std::vector<int> order);
  ~AnyDelaunay();
  AnyDelaunay(const AnyDelaunay&) = delete;
  AnyDelaunay& operator=(const AnyDelaunay&) = delete;

  bool step() { return two_ ? two_->step() : three_->step(); }
  bool run() { return two_ ? two_->run() : three_->run(); }
  bool ok() const { return two_ ? two_->ok() : three_->ok(); }
  const std::string& error() const { return two_ ? two_->error() : three_->error(); }
  long consumed() const { return two_ ? two_->consumed() : three_->consumed(); }
  long remaining() const { return two_ ? two_->remaining() : three_->remaining(); }
  const DelaunayCounts& counts() const { return two_ ? two_->counts() : three_->counts(); }

 private:
  Delaunay2D* two_ = nullptr;
  Delaunay3D* three_ = nullptr;
};

}  // namespace shewchuk_test
