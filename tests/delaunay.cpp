#include "delaunay.h"

#include <algorithm>
#include <utility>

#include "generators.h"

namespace shewchuk_test {

// ---------------------------------------------------------------------------
// Insertion order
// ---------------------------------------------------------------------------

std::vector<int> delaunay_insertion_order(const double* points, long count, int dimension,
                                          std::uint64_t seed) {
  std::vector<int> order(static_cast<std::size_t>(count));
  for (long i = 0; i < count; i++) order[static_cast<std::size_t>(i)] = static_cast<int>(i);
  Rng rng(seed ^ 0x4252494F4F524445ull);
  for (long i = count - 1; i > 0; i--) {
    const long j = static_cast<long>(rng.below(static_cast<std::uint64_t>(i) + 1));
    std::swap(order[static_cast<std::size_t>(i)], order[static_cast<std::size_t>(j)]);
  }

  // Z-order key of a point: per axis, the rank of its coordinate among the
  // distinct coordinates of all points, scaled to `bits` bits; the bits of
  // the axes interleaved. Ranks instead of the coordinates themselves, so
  // that the order follows the points where they are dense (clusters, far
  // smaller than any fixed grid over the bounding box) and depends on
  // comparisons only.
  const int bits = dimension == 2 ? 31 : 21;
  std::vector<std::uint32_t> cell(static_cast<std::size_t>(count * dimension));
  {
    std::vector<int> sorted(order.size());
    for (int d = 0; d < dimension; d++) {
      const auto coordinate = [&](int index) { return points[static_cast<long>(index) * dimension + d]; };
      for (long i = 0; i < count; i++) sorted[static_cast<std::size_t>(i)] = static_cast<int>(i);
      std::sort(sorted.begin(), sorted.end(), [&](int a, int b) {
        return coordinate(a) < coordinate(b) || (coordinate(a) == coordinate(b) && a < b);
      });
      std::uint64_t rank = 0;
      for (long i = 0; i < count; i++) {
        const int index = sorted[static_cast<std::size_t>(i)];
        if (i > 0 && coordinate(sorted[static_cast<std::size_t>(i - 1)]) != coordinate(index)) rank++;
        cell[static_cast<std::size_t>(static_cast<long>(index) * dimension + d)] =
            static_cast<std::uint32_t>(rank);
      }
      const std::uint64_t last = rank, top = (std::uint64_t{1} << bits) - 1;
      for (long i = 0; last > 0 && i < count; i++) {
        std::uint32_t& value = cell[static_cast<std::size_t>(i * dimension + d)];
        value = static_cast<std::uint32_t>(value * top / last);
      }
    }
  }
  const auto key = [&](int index) {
    std::uint64_t interleaved = 0;
    for (int bit = bits - 1; bit >= 0; bit--) {
      for (int d = 0; d < dimension; d++) {
        const std::uint32_t value = cell[static_cast<std::size_t>(static_cast<long>(index) * dimension + d)];
        interleaved = (interleaved << 1) | ((value >> bit) & 1);
      }
    }
    return interleaved;
  };

  // Rounds: the last one is the second half of the shuffled points, the one
  // before it the quarter in front of that, and so on.
  const long first_round = 32;
  std::vector<std::pair<std::uint64_t, int>> keyed;
  for (long end = count; end > 0;) {
    const long begin = end > first_round ? end / 2 : 0;
    keyed.clear();
    for (long i = begin; i < end; i++) {
      const int index = order[static_cast<std::size_t>(i)];
      keyed.emplace_back(key(index), index);
    }
    std::sort(keyed.begin(), keyed.end());
    for (long i = begin; i < end; i++) {
      order[static_cast<std::size_t>(i)] = keyed[static_cast<std::size_t>(i - begin)].second;
    }
    end = begin;
  }
  return order;
}

// ---------------------------------------------------------------------------
// The triangulator
// ---------------------------------------------------------------------------

namespace {

const int NONE = -1;         // a neighbor slot not linked yet
const int DUPLICATE = -1;    // locate(): the point is an existing vertex
const int LOCATE_FAILED = -2;

}  // namespace

template <int D>
Delaunay<D>::Delaunay(const Implementation& predicates, const double* points,
                      std::vector<int> order)
    : predicates_(predicates), points_(points), order_(std::move(order)) {
  const Pred needed[2] = {D == 2 ? ORIENT2D : ORIENT3D, D == 2 ? INCIRCLE : INSPHERE};
  for (const Pred pred : needed) {
    if (!predicates_.same_signs_as_reference(pred)) {
      error_ = std::string("implementation '") + predicates_.name + "' does not return the 1996 sign of " +
               PRED_NAME[pred] + " (symbolic perturbation or another orientation convention)";
    }
  }
  if (D == 3 && !predicates_.same_signs_as_reference(ORIENT2D)) {
    error_ = std::string("implementation '") + predicates_.name +
             "' does not return the 1996 sign of orient2d";
  }
}

template <int D>
void Delaunay<D>::fail(const char* message) {
  if (error_.empty()) error_ = message;
}

template <int D>
double Delaunay<D>::orient_facet(const Simplex& simplex, int i, const double* q) {
  if constexpr (D == 2) {
    counts_.calls[ORIENT2D]++;
    return predicates_.orient2d(point(simplex.v[facet_slot(i, 0)]),
                                point(simplex.v[facet_slot(i, 1)]), q);
  } else {
    counts_.calls[ORIENT3D]++;
    return predicates_.orient3d(point(simplex.v[facet_slot(i, 0)]),
                                point(simplex.v[facet_slot(i, 1)]),
                                point(simplex.v[facet_slot(i, 2)]), q);
  }
}

template <int D>
double Delaunay<D>::in_sphere(const Simplex& simplex, const double* q) {
  if constexpr (D == 2) {
    counts_.calls[INCIRCLE]++;
    return predicates_.incircle(point(simplex.v[0]), point(simplex.v[1]), point(simplex.v[2]), q);
  } else {
    counts_.calls[INSPHERE]++;
    return predicates_.insphere(point(simplex.v[0]), point(simplex.v[1]), point(simplex.v[2]),
                                point(simplex.v[3]), q);
  }
}

template <int D>
int Delaunay<D>::allocate() {
  if (!free_.empty()) {
    const int index = free_.back();
    free_.pop_back();
    return index;
  }
  simplices_.emplace_back();
  state_.push_back(0);
  return static_cast<int>(simplices_.size()) - 1;
}

// The first simplex: the first D + 1 affinely independent points of the
// order, which are moved to its front, and one ghost per facet.
template <int D>
bool Delaunay<D>::start() {
  const std::size_t count = order_.size();
  std::size_t chosen[K];
  std::size_t found = 0;
  const auto same_point = [&](int a, int b) {
    for (int d = 0; d < D; d++) {
      if (point(a)[d] != point(b)[d]) return false;
    }
    return true;
  };
  // Is the point at position `at` affinely independent of the chosen ones?
  const auto independent = [&](std::size_t at) {
    const int candidate = order_[at];
    if (found == 0) return true;
    if (found == 1) return !same_point(order_[chosen[0]], candidate);
    const double* a = point(order_[chosen[0]]);
    const double* b = point(order_[chosen[1]]);
    const double* c = found == 2 ? point(candidate) : point(order_[chosen[2]]);
    if (D == 2 || found == 2) {
      // Not collinear. In space: not collinear in at least one of the three
      // projections along an axis.
      for (int axis = 0; axis < (D == 2 ? 1 : 3); axis++) {
        const int x = D == 2 ? 0 : (axis + 1) % 3, y = D == 2 ? 1 : (axis + 2) % 3;
        const double pa[2] = {a[x], a[y]}, pb[2] = {b[x], b[y]}, pc[2] = {c[x], c[y]};
        counts_.calls[ORIENT2D]++;
        if (predicates_.orient2d(pa, pb, pc) != 0.0) return true;
      }
      return false;
    }
    counts_.calls[ORIENT3D]++;
    return predicates_.orient3d(a, b, c, point(candidate)) != 0.0;
  };
  for (std::size_t at = 0; at < count && found < static_cast<std::size_t>(K); at++) {
    if (independent(at)) chosen[found++] = at;
  }
  if (found < static_cast<std::size_t>(K)) {
    fail(D == 2 ? "no triangulation: fewer than three points, or all points on one line"
                : "no triangulation: fewer than four points, or all points in one plane");
    return false;
  }
  std::vector<int> reordered;
  reordered.reserve(count);
  for (int k = 0; k < K; k++) reordered.push_back(order_[chosen[k]]);
  for (std::size_t at = 0, k = 0; at < count; at++) {
    if (k < static_cast<std::size_t>(K) && at == chosen[k]) {
      k++;
    } else {
      reordered.push_back(order_[at]);
    }
  }
  order_.swap(reordered);
  next_ = static_cast<std::size_t>(K);

  // Room for the whole triangulation: about 2 triangles or 7 tetrahedra per
  // point, ghosts and the simplices of one insertion included.
  const std::size_t expected = (D == 2 ? 2 : 8) * count + 64;
  simplices_.reserve(expected);
  state_.reserve(expected);

  Simplex first;
  for (int k = 0; k < K; k++) {
    first.v[k] = order_[static_cast<std::size_t>(k)];
    first.n[k] = NONE;
  }
  simplices_.push_back(first);
  if (orient_facet(first, D, point(first.v[D])) < 0.0) {
    std::swap(simplices_[0].v[0], simplices_[0].v[1]);
  }
  first = simplices_[0];
  for (int i = 0; i < K; i++) {
    // The facet opposite slot i, with two vertices swapped: the inside of
    // the hull is then on its negative side.
    Simplex ghost;
    for (int k = 0; k < D; k++) ghost.v[k] = first.v[facet_slot(i, k)];
    std::swap(ghost.v[0], ghost.v[1]);
    ghost.v[D] = DELAUNAY_INFINITE;
    for (int k = 0; k < K; k++) ghost.n[k] = NONE;
    simplices_.push_back(ghost);
  }
  state_.assign(simplices_.size(), 0);
  // Adjacency of these D + 2 simplices: two facets are the same facet if
  // they leave out different vertices of the same D + 2 (infinity included),
  // so the facet of s opposite its vertex x is shared with the one simplex
  // that does not contain x.
  for (int s = 0; s < K + 1; s++) {
    for (int i = 0; i < K; i++) {
      const int x = simplices_[static_cast<std::size_t>(s)].v[i];
      for (int u = 0; u < K + 1; u++) {
        const Simplex& other = simplices_[static_cast<std::size_t>(u)];
        if (std::find(other.v, other.v + K, x) == other.v + K) {
          simplices_[static_cast<std::size_t>(s)].n[i] = u;
        }
      }
    }
  }
  hint_ = 0;
  counts_.vertices = K;
  counts_.created = K + 1;
  return true;
}

// Walks from the hint towards q. Returns a simplex in conflict with q: the
// finite simplex whose closure contains q, or a ghost whose hull facet has q
// strictly outside. DUPLICATE if q is a vertex already.
template <int D>
int Delaunay<D>::locate(const double* q) {
  int current = hint_;
  int from = NONE;  // the slot of the facet the walk came through
  const long limit = 8 * static_cast<long>(simplices_.size()) + 1000;
  for (long steps = 0; steps <= limit; steps++) {
    const Simplex& simplex = simplices_[static_cast<std::size_t>(current)];
    walk_random_ = walk_random_ * 6364136223846793005ull + 1442695040888963407ull;
    const int rotation = static_cast<int>(((walk_random_ >> 32) * static_cast<std::uint64_t>(K)) >> 32);
    int exit = NONE;
    for (int k = 0; k < K; k++) {
      const int i = rotation + k < K ? rotation + k : rotation + k - K;
      if (i == from) continue;
      if (orient_facet(simplex, i, q) < 0.0) {
        exit = i;
        break;
      }
    }
    if (exit == NONE) {
      for (int k = 0; k < K; k++) {
        const double* vertex = point(simplex.v[k]);
        bool same = true;
        for (int d = 0; d < D; d++) same = same && vertex[d] == q[d];
        if (same) return DUPLICATE;
      }
      return current;
    }
    const int next = simplex.n[exit];
    const Simplex& entered = simplices_[static_cast<std::size_t>(next)];
    if (is_ghost(entered)) return next;
    from = 0;
    while (entered.n[from] != current) from++;
    current = next;
    counts_.walk_steps++;
  }
  fail("point location did not end: the predicate signs are inconsistent");
  return LOCATE_FAILED;
}

template <int D>
bool Delaunay<D>::in_conflict(int index, const double* q) {
  const Simplex& simplex = simplices_[static_cast<std::size_t>(index)];
  if (!is_ghost(simplex)) return in_sphere(simplex, q) > 0.0;
  const double side = orient_facet(simplex, D, q);
  if (side != 0.0) return side > 0.0;
  // On the line or plane of the hull facet: inside the facet's own circle
  // exactly if inside the disk or ball of the simplex behind it.
  return in_sphere(simplices_[static_cast<std::size_t>(simplex.n[D])], q) > 0.0;
}

template <int D>
void Delaunay<D>::insert(int vertex) {
  const double* q = point(vertex);
  const int located = locate(q);
  if (located == DUPLICATE) {
    counts_.duplicates++;
    return;
  }
  if (located < 0) return;

  // The simplices in conflict, and the facets between them and the others.
  epoch_++;
  const int seen = 2 * epoch_;
  cavity_.clear();
  boundary_.clear();
  cavity_.push_back(located);
  state_[static_cast<std::size_t>(located)] = seen + 1;
  for (std::size_t c = 0; c < cavity_.size(); c++) {
    const int current = cavity_[c];
    for (int i = 0; i < K; i++) {
      const int neighbor = simplices_[static_cast<std::size_t>(current)].n[i];
      int state = state_[static_cast<std::size_t>(neighbor)];
      if (state < seen) {
        state = seen + (in_conflict(neighbor, q) ? 1 : 0);
        state_[static_cast<std::size_t>(neighbor)] = state;
        if (state & 1) cavity_.push_back(neighbor);
      }
      if (!(state & 1)) boundary_.push_back({current, i});
    }
  }
  if (boundary_.size() < static_cast<std::size_t>(K)) {
    fail("every simplex is in conflict with a point: the predicate signs are inconsistent");
    return;
  }

  // The table that pairs up the facets between new simplices: each of them
  // contains the new point and is identified by its other D - 1 vertices.
  const std::size_t keys = boundary_.size() * static_cast<std::size_t>(D);
  if (links_.size() < 2 * keys) {
    std::size_t size = 64;
    link_shift_ = 58;
    while (size < 2 * keys) size *= 2, link_shift_--;
    links_.assign(size, Link{0, 0, NONE, NONE});
  }
  const std::size_t mask = links_.size() - 1;

  // One new simplex per boundary facet: the removed simplex with the vertex
  // opposite the facet replaced by the new point.
  long open = 0;
  int finite = NONE;
  for (const BoundaryFacet& facet : boundary_) {
    const int index = allocate();
    Simplex fresh = simplices_[static_cast<std::size_t>(facet.simplex)];
    const int outside = fresh.n[facet.slot];
    fresh.v[facet.slot] = vertex;
    for (int j = 0; j < K; j++) {
      if (j != facet.slot) fresh.n[j] = NONE;
    }
    simplices_[static_cast<std::size_t>(index)] = fresh;
    Simplex& kept = simplices_[static_cast<std::size_t>(outside)];
    for (int j = 0; j < K; j++) {
      if (kept.n[j] == facet.simplex) kept.n[j] = index;
    }
    if (!is_ghost(fresh)) finite = index;

    for (int j = 0; j < K; j++) {
      if (j == facet.slot) continue;
      // The vertices of the facet opposite slot j other than the new point
      // (infinity counts as vertex 0, vertex i as i + 1).
      std::uint64_t low = 0, high = 0;
      for (int k = 0; k < K; k++) {
        if (k == j || k == facet.slot) continue;
        const std::uint64_t id = static_cast<std::uint64_t>(fresh.v[k] + 1);
        if (D == 2 || id > high) {
          low = high;
          high = id;
        } else {
          low = id;
        }
      }
      const std::uint64_t key = (high << 32) | low;
      std::size_t at = static_cast<std::size_t>((key * 0x9E3779B97F4A7C15ull) >> link_shift_) & mask;
      while (links_[at].epoch == epoch_ && links_[at].key != key) at = (at + 1) & mask;
      Link& link = links_[at];
      if (link.epoch != epoch_) {
        link = Link{key, epoch_, index, j};
        open++;
      } else if (link.slot == NONE) {
        fail("three new simplices share a facet: the predicate signs are inconsistent");
        return;
      } else {
        simplices_[static_cast<std::size_t>(index)].n[j] = link.simplex;
        simplices_[static_cast<std::size_t>(link.simplex)].n[link.slot] = index;
        link.slot = NONE;
        open--;
      }
    }
  }
  if (open != 0 || finite == NONE) {
    fail("the simplices in conflict with a point are not bounded by a closed surface: the "
         "predicate signs are inconsistent");
    return;
  }

  for (const int index : cavity_) {
    simplices_[static_cast<std::size_t>(index)].v[0] = DEAD;
    free_.push_back(index);
  }
  hint_ = finite;
  counts_.vertices++;
  counts_.removed += static_cast<long>(cavity_.size());
  counts_.created += static_cast<long>(boundary_.size());
}

template <int D>
bool Delaunay<D>::step() {
  if (!ok()) return false;
  if (simplices_.empty()) return start();
  if (next_ >= order_.size()) return false;
  insert(order_[next_++]);
  return ok();
}

template class Delaunay<2>;
template class Delaunay<3>;

AnyDelaunay::AnyDelaunay(int dimension, const Implementation& predicates, const double* points,
                         std::vector<int> order) {
  if (dimension == 2) {
    two_ = new Delaunay2D(predicates, points, std::move(order));
  } else {
    three_ = new Delaunay3D(predicates, points, std::move(order));
  }
}

AnyDelaunay::~AnyDelaunay() {
  delete two_;
  delete three_;
}

}  // namespace shewchuk_test
