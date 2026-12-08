// Insertion orders for the Delaunay triangulators (delaunay.h).
//
// The triangulator locates a point by walking from the simplex it created
// last, so the order of the points decides how long the walk is, and with it
// how many orientation tests a triangulation makes and which of them follow
// each other:
//
//   Biased     delaunay_insertion_order(): shuffled, cut into rounds of
//              doubling size, each round sorted along a Z-order curve.
//              Consecutive points are neighbours and the walk is short (about
//              9 orient2d calls per point in the plane, whatever the size).
//              The order of the tests and benchmarks since they exist.
//   Random     The shuffle of that order without its rounds: every point lies
//              anywhere among the points before it. The walk crosses the
//              triangulation: its length grows like the square root of the
//              number of points in the plane and like the cube root in space.
//   SortedByX  Sorted by the first coordinate (then by the following ones,
//              then by the number of the point): a sweep. A new point lies
//              outside the hull of those before it, and the walk runs along
//              the advancing front.
//
// Every order is a permutation of 0 .. count-1, deterministic in its
// arguments, and uses comparisons of coordinates only: no predicate.
//
// A header of inline functions, not a part of delaunay.cpp. The benchmark
// harness compiles these into a file whose code lies behind all other code of
// its programs (bench/delaunay_orders.cpp), so that they move neither its
// timed loops nor the library; in the object of delaunay.cpp, which a program
// has in front of the 1996 code and of the library, they would move both.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "delaunay.h"
#include "generators.h"

namespace shewchuk_test {

enum class InsertionOrder { Biased, Random, SortedByX };

// (Not an inline variable: a constant of each translation unit, so that an
// object with this header defines nothing that another object may define as
// well in its data, which cmake/CodeBehind.cmake refuses.)
constexpr InsertionOrder ALL_INSERTION_ORDERS[] = {
    InsertionOrder::Biased, InsertionOrder::Random, InsertionOrder::SortedByX};

inline const char* insertion_order_name(InsertionOrder order) {
  switch (order) {
    case InsertionOrder::Biased: return "biased";
    case InsertionOrder::Random: return "random";
    case InsertionOrder::SortedByX: return "sorted_by_x";
  }
  return "unknown";
}

// The order of that name; false if there is none.
inline bool find_insertion_order(const char* name, InsertionOrder* order) {
  for (const InsertionOrder candidate : ALL_INSERTION_ORDERS) {
    if (std::strcmp(insertion_order_name(candidate), name) == 0) {
      *order = candidate;
      return true;
    }
  }
  return false;
}

// The points in the order delaunay_insertion_order() has before it cuts it
// into rounds: the same shuffle, from the same seed.
inline std::vector<int> random_insertion_order(long count, std::uint64_t seed) {
  std::vector<int> order(static_cast<std::size_t>(count));
  for (long i = 0; i < count; i++) order[static_cast<std::size_t>(i)] = static_cast<int>(i);
  Rng rng(seed ^ 0x4252494F4F524445ull);
  for (long i = count - 1; i > 0; i--) {
    const long j = static_cast<long>(rng.below(static_cast<std::uint64_t>(i) + 1));
    std::swap(order[static_cast<std::size_t>(i)], order[static_cast<std::size_t>(j)]);
  }
  return order;
}

// The points sorted by their coordinates, the first one first; points with
// the same coordinates by their number.
inline std::vector<int> sorted_insertion_order(const double* points, long count, int dimension) {
  std::vector<int> order(static_cast<std::size_t>(count));
  for (long i = 0; i < count; i++) order[static_cast<std::size_t>(i)] = static_cast<int>(i);
  std::sort(order.begin(), order.end(), [points, dimension](int a, int b) {
    const double* const pa = points + static_cast<std::ptrdiff_t>(a) * dimension;
    const double* const pb = points + static_cast<std::ptrdiff_t>(b) * dimension;
    for (int d = 0; d < dimension; d++) {
      if (pa[d] != pb[d]) return pa[d] < pb[d];
    }
    return a < b;
  });
  return order;
}

// The insertion order `order` of `count` points of `dimension` coordinates
// each. InsertionOrder::Biased is delaunay_insertion_order(), unchanged.
inline std::vector<int> insertion_order(InsertionOrder order, const double* points, long count,
                                        int dimension, std::uint64_t seed) {
  switch (order) {
    case InsertionOrder::Random: return random_insertion_order(count, seed);
    case InsertionOrder::SortedByX: return sorted_insertion_order(points, count, dimension);
    case InsertionOrder::Biased: break;
  }
  return delaunay_insertion_order(points, count, dimension, seed);
}

}  // namespace shewchuk_test
