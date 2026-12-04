#include "delaunay.h"

#include <algorithm>
#include <utility>

#include "delaunay_impl.h"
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
// The triangulator (delaunay_impl.h), with the value-returning predicates
// ---------------------------------------------------------------------------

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
