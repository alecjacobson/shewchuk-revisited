#include "point_sets.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "generators.h"

namespace shewchuk_test {
namespace {

// A real number drawn uniformly from [0, 1) and rounded down to a double:
// unlike Rng::unit(), small values keep a full 53-bit significand, as
// coordinates read from a file or computed by a program do.
double uniform_real(Rng& rng) {
  int exponent = -1;
  std::uint64_t word = rng.u64();
  while (word == 0) {
    exponent -= 64;
    word = rng.u64();
  }
  exponent -= std::countl_zero(word);
  const double significand = 1.0 + static_cast<double>(rng.u64() >> 12) * 0x1p-52;
  return std::ldexp(significand, exponent);
}

// The side of the largest grid with at most `count` points (at least 2).
long grid_side(int dimension, long count) {
  long side = 2;
  for (;;) {
    long next = 1;
    for (int d = 0; d < dimension; d++) next *= side + 1;
    if (next > count) return side;
    side++;
  }
}

// Calls visit(i) for every lattice point i[0 .. dimension-1] of a grid.
template <class Visit>
void for_each_lattice_point(int dimension, long side, Visit&& visit) {
  long i[3] = {0, 0, 0};
  for (;;) {
    visit(static_cast<const long*>(i));
    int d = 0;
    while (d < dimension && ++i[d] == side) i[d++] = 0;
    if (d == dimension) return;
  }
}

void uniform(Rng& rng, int dimension, long count, std::vector<double>* out) {
  for (long i = 0; i < count * dimension; i++) out->push_back(uniform_real(rng));
}

void grid(Rng& rng, int dimension, long count, std::vector<double>* out) {
  long origin[3];
  for (int d = 0; d < 3; d++) origin[d] = rng.range(0, 999);
  for_each_lattice_point(dimension, grid_side(dimension, count), [&](const long* i) {
    for (int d = 0; d < dimension; d++) out->push_back(static_cast<double>(origin[d] + i[d]));
  });
}

void jittered_grid(Rng& rng, int dimension, long count, std::vector<double>* out) {
  long origin[3];
  for (int d = 0; d < 3; d++) origin[d] = rng.range(0, 999);
  for_each_lattice_point(dimension, grid_side(dimension, count), [&](const long* i) {
    for (int d = 0; d < dimension; d++) {
      out->push_back(static_cast<double>(origin[d] + i[d]) + 0.001 * rng.symmetric());
    }
  });
}

// The lattice of spacing 1/10 turned by a rotation with rational entries
// (3-4-5 in the plane; the matrix with rows (2,-1,2)/3, (2,2,-1)/3,
// (-1,2,2)/3 in space): each coordinate is one correctly rounded division.
void rotated_grid(Rng& rng, int dimension, long count, std::vector<double>* out) {
  long origin[3];
  for (int d = 0; d < 3; d++) origin[d] = rng.range(0, 99);
  for_each_lattice_point(dimension, grid_side(dimension, count), [&](const long* lattice) {
    const long i = origin[0] + lattice[0], j = origin[1] + lattice[1], k = origin[2] + lattice[2];
    if (dimension == 2) {
      out->push_back(static_cast<double>(3 * i - 4 * j) / 50.0);
      out->push_back(static_cast<double>(4 * i + 3 * j) / 50.0);
    } else {
      out->push_back(static_cast<double>(2 * i - j + 2 * k) / 30.0);
      out->push_back(static_cast<double>(2 * i + 2 * j - k) / 30.0);
      out->push_back(static_cast<double>(-i + 2 * j + 2 * k) / 30.0);
    }
  });
}

// On the circle or sphere of radius 1/2 around (1/2, ..., 1/2): a uniform
// direction (a point of the unit ball, normalized), rounded.
void sphere(Rng& rng, int dimension, long count, std::vector<double>* out) {
  for (long i = 0; i < count; i++) {
    double direction[3], squared;
    do {
      squared = 0.0;
      for (int d = 0; d < dimension; d++) {
        direction[d] = rng.symmetric();
        squared += direction[d] * direction[d];
      }
    } while (squared > 1.0 || squared < 0x1p-20);
    const double length = std::sqrt(squared);
    for (int d = 0; d < dimension; d++) out->push_back(0.5 + 0.5 * (direction[d] / length));
  }
}

// Eight clusters of equal size. Their diameters go from 1 down to 2^-42 in
// steps of 2^-6; seven are at random places in the unit square or cube, the
// smallest is at the origin.
void clusters(Rng& rng, int dimension, long count, std::vector<double>* out) {
  const int num_clusters = 8;
  double center[num_clusters][3];
  for (int c = 0; c < num_clusters; c++) {
    for (int d = 0; d < 3; d++) center[c][d] = c + 1 < num_clusters ? uniform_real(rng) : 0.0;
  }
  for (long i = 0; i < count; i++) {
    const int c = static_cast<int>(i % num_clusters);
    const double radius = std::ldexp(1.0, -6 * c - 1);
    for (int d = 0; d < dimension; d++) {
      // A bell-shaped offset in (-1, 1).
      const double a = rng.symmetric(), b = rng.symmetric(), e = rng.symmetric();
      out->push_back(center[c][d] + radius * ((a + b + e) / 3.0));
    }
  }
}

struct Entry {
  PointSetFamily family;
  int only_dimension;  // 0: both
  void (*generate)(Rng&, int, long, std::vector<double>*);
};

const std::vector<Entry>& entries() {
  static const std::vector<Entry> table = {
      {{"uniform", "uniform in the unit square or cube, full 53-bit significands"}, 0, uniform},
      {{"grid",
        "an integer grid: exactly cocircular and cospherical points everywhere, exact "
        "coordinate differences"},
       0, grid},
      {{"jittered_grid",
        "an integer grid whose points are moved by up to 0.001 of the spacing in every "
        "coordinate"},
       0, jittered_grid},
      {{"rotated_grid",
        "a grid of spacing 0.1 turned by a rational rotation and rounded to doubles: "
        "cocircular and cospherical up to the rounding error of each coordinate"},
       0, rotated_grid},
      {{"circle", "on a circle, rounded to doubles"}, 2, sphere},
      {{"sphere", "on a sphere, rounded to doubles"}, 3, sphere},
      {{"clusters",
        "eight clusters with diameters from 1 down to 2^-42, the smallest at the origin"},
       0, clusters},
  };
  return table;
}

const Entry* find_entry(const char* name, int dimension) {
  for (const Entry& entry : entries()) {
    if (std::strcmp(entry.family.name, name) == 0 &&
        (entry.only_dimension == 0 || entry.only_dimension == dimension)) {
      return &entry;
    }
  }
  return nullptr;
}

}  // namespace

const std::vector<PointSetFamily>& all_point_set_families() {
  static const std::vector<PointSetFamily> families = [] {
    std::vector<PointSetFamily> list;
    for (const Entry& entry : entries()) list.push_back(entry.family);
    return list;
  }();
  return families;
}

bool point_set_family_exists(const char* family, int dimension) {
  return find_entry(family, dimension) != nullptr;
}

std::vector<double> make_point_set(const char* family, int dimension, long count,
                                   std::uint64_t seed) {
  std::vector<double> points;
  const Entry* entry = find_entry(family, dimension);
  if (!entry || (dimension != 2 && dimension != 3)) return points;
  Hash64 hash;
  for (const char* ch = family; *ch; ch++) hash.add(static_cast<unsigned char>(*ch));
  hash.add(static_cast<std::uint64_t>(dimension));
  hash.add(seed);
  Rng rng(hash.value());
  if (count < 8) count = 8;
  points.reserve(static_cast<std::size_t>(count * dimension));
  entry->generate(rng, dimension, count, &points);
  return points;
}

}  // namespace shewchuk_test
