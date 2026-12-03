#include "metamorphic_cases.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "width.h"

namespace shewchuk_test {

double adjacent_double(double x, bool up) {
  std::int64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  // Sign-magnitude bit pattern -> position on a monotone integer line (both
  // zeros are position 0).
  std::int64_t position = bits < 0 ? INT64_MIN - bits : bits;
  const std::int64_t largest = 0x7fefffffffffffffll;
  if (position >= largest) up = false;
  if (position <= -largest) up = true;
  position += up ? 1 : -1;
  bits = position < 0 ? INT64_MIN - position : position;
  double y;
  std::memcpy(&y, &bits, sizeof y);
  return y;
}

// ---------------------------------------------------------------------------
// Values from the whole format
// ---------------------------------------------------------------------------

namespace {

const int MIN_EXPONENT = -1074;  // of the smallest subnormal number
const int MAX_EXPONENT = 1023;   // of the largest binade

}  // namespace

double double_at(Rng& r, int e, int bits) {
  if (e < MIN_EXPONENT) e = MIN_EXPONENT;
  if (e > MAX_EXPONENT) e = MAX_EXPONENT;
  const int available = e - MIN_EXPONENT + 1;
  if (bits > available) bits = available;
  std::uint64_t integer = std::uint64_t{1} << (bits - 1);
  if (bits > 1) integer |= r.u64() & (integer - 1);
  const double magnitude = std::ldexp(static_cast<double>(integer), e - (bits - 1));
  return r.coin() ? -magnitude : magnitude;
}

namespace {

// How the coordinates of one case are drawn: the exponent of the highest set
// bit uniform in [low, high], at most `bits` significant bits, and a zero
// once in `zero_one_in` draws (0: never).
struct Style {
  int low, high;
  int bits;
  int zero_one_in;
};

Style draw_style(Rng& r) {
  Style style;
  style.bits = r.below(4) == 0 ? r.range(1, 12) : 53;
  style.zero_one_in = r.below(3) == 0 ? 8 : 0;
  // Six in ten of them ordinary, one in ten each of the other four: a case
  // from the whole format goes to the wide tier of the integer stage with
  // its largest sizes, and so does every transformation of it, which is the
  // slowest call there is (tens of microseconds).
  const int kind = static_cast<int>(r.below(10));
  if (kind < 6) {
    // An ordinary range: inside the domain of the 1996 paper.
    const int center = r.range(-120, 120);
    const int half = r.range(0, 30);
    style.low = center - half;
    style.high = center + half;
  } else if (kind < 7) {
    // The whole format.
    style.low = MIN_EXPONENT;
    style.high = MAX_EXPONENT;
  } else if (kind < 8) {
    // The top: products of two coordinates overflow.
    style.high = MAX_EXPONENT;
    style.low = MAX_EXPONENT - r.range(0, 60);
  } else if (kind < 9) {
    // The bottom: subnormal numbers and the binades just above them.
    style.low = MIN_EXPONENT;
    style.high = MIN_EXPONENT + r.range(0, 80);
  } else {
    // A wide band somewhere in the middle.
    const int center = r.range(-300, 300);
    const int half = r.range(100, 300);
    style.low = center - half;
    style.high = center + half;
  }
  return style;
}

double draw(Rng& r, const Style& style) {
  const int e = r.range(style.low, style.high);
  const bool zero = style.zero_one_in != 0 && r.below(style.zero_one_in) == 0;
  const double value = double_at(r, e, style.bits);
  return zero ? 0.0 : value;
}

// Whether x * 2^k is a double: no bit lost, no overflow.
bool scales_exactly(double x, int k) {
  const double y = std::ldexp(x, k);
  return std::isfinite(y) && std::ldexp(y, -k) == x;
}

// ---------------------------------------------------------------------------
// Zero by construction, any predicate
// ---------------------------------------------------------------------------

using CaseFn = std::function<void(Rng&, MetamorphicCase&)>;

void draw_all(Rng& r, Pred pred, const Style& style, double* c) {
  for (int i = 0; i < NUM_COORDS[pred]; i++) c[i] = draw(r, style);
}

// Two of the points are the same point.
CaseFn equal_points(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    draw_all(r, pred, draw_style(r), one.coords);
    const int i = static_cast<int>(r.below(n));
    const int j = (i + 1 + static_cast<int>(r.below(n - 1))) % n;
    for (int d = 0; d < dim; d++) one.coords[j * dim + d] = one.coords[i * dim + d];
  };
}

// All points have the same coordinate on one axis: an axis-parallel line in
// two dimensions, an axis-parallel plane in three. (For incircle, four
// collinear points; for insphere, five coplanar ones.) In three dimensions
// sometimes on two axes: an axis-parallel line.
CaseFn axis_parallel(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    const Style style = draw_style(r);
    draw_all(r, pred, style, one.coords);
    const int axis = static_cast<int>(r.below(dim));
    const double shared = draw(r, style);
    for (int i = 0; i < n; i++) one.coords[i * dim + axis] = shared;
    if (dim == 3 && r.below(4) == 0) {
      const int second = (axis + 1 + static_cast<int>(r.below(2))) % 3;
      const double shared_too = draw(r, style);
      for (int i = 0; i < n; i++) one.coords[i * dim + second] = shared_too;
    }
  };
}

// Every point is the origin or an exact power-of-two multiple, of either
// sign, of one vector (orient2d, incircle: collinear points) or of one of two
// vectors (orient3d, insphere: points of a plane through the origin). The
// vectors are arbitrary doubles; a multiple that would lose a bit or
// overflow is not taken.
CaseFn scaled_vectors(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    const Style style = draw_style(r);
    double vectors[2][3];
    for (auto& vector : vectors) {
      for (int d = 0; d < dim; d++) vector[d] = draw(r, style);
    }
    const int num_vectors = dim == 2 ? 1 : 2;
    const int reach = r.coin() ? 3 : 200;
    for (int i = 0; i < n; i++) {
      const double* vector = vectors[r.below(num_vectors)];
      int k = r.range(-reach, reach);
      const bool origin = r.below(8) == 0;
      const bool negative = r.coin();
      // A point must be the same multiple of the vector on every axis: if
      // one coordinate cannot be scaled exactly, none is.
      for (int d = 0; d < dim; d++) {
        if (!scales_exactly(vector[d], k)) k = 0;
      }
      for (int d = 0; d < dim; d++) {
        const double x = std::ldexp(vector[d], k);
        one.coords[i * dim + d] = origin ? 0.0 : negative ? -x : x;
      }
    }
  };
}

// ---------------------------------------------------------------------------
// Zero by construction: points of a circle or sphere (incircle, insphere)
// ---------------------------------------------------------------------------

// All integer points with the given squared distance from the origin, in two
// dimensions (z = 0) and in three: every way of writing the number as a sum
// of two or three squares (Pythagorean tuples), with every sign and order.
struct IntegerSphere {
  std::int64_t norm;
  int reach;  // the largest coordinate
  std::vector<std::array<int, 3>> points;
};

std::vector<IntegerSphere> integer_spheres(int dim, std::initializer_list<int> norms) {
  std::vector<IntegerSphere> spheres;
  for (const int norm : norms) {
    IntegerSphere sphere;
    sphere.norm = norm;
    int reach = 0;
    while ((reach + 1) * (reach + 1) <= norm) reach++;
    sphere.reach = reach;
    const int z_reach = dim == 3 ? reach : 0;
    for (int x = -reach; x <= reach; x++) {
      for (int y = -reach; y <= reach; y++) {
        for (int z = -z_reach; z <= z_reach; z++) {
          if (x * x + y * y + z * z == norm) sphere.points.push_back({x, y, z});
        }
      }
    }
    spheres.push_back(std::move(sphere));
  }
  return spheres;
}

// 25 = 3^2 + 4^2 = 5^2; 65, 325, 1105 and 5525 are products of primes that
// are 1 modulo 4 and have 16, 24, 32 and 48 integer points.
const std::vector<IntegerSphere>& circles() {
  static const std::vector<IntegerSphere> table = integer_spheres(2, {25, 65, 325, 1105, 5525});
  return table;
}
// 9 = 1 + 4 + 4 = 3^2 (30 points); 49 = 4 + 9 + 36 = 7^2; 81; 169; 1105.
const std::vector<IntegerSphere>& spheres() {
  static const std::vector<IntegerSphere> table = integer_spheres(3, {9, 49, 81, 169, 1105});
  return table;
}

// Where an integer circle or sphere is put: the integer point p becomes
// (center + multiple * p) * 2^exponent. The integers stay below 2^53 in
// magnitude, so each is a double, and the power of two is in the range in
// which the scaling loses no bit.
struct Placement {
  std::int64_t center[3];
  std::int64_t multiple;
  int exponent;
};

Placement draw_placement(Rng& r) {
  Placement placement;
  placement.multiple = r.range(1, 1000);
  // Small centres (the lifted coordinates x^2 + y^2 are then doubles too) and
  // centres so large that the coordinates use all 53 bits.
  static const int CENTER_BITS[] = {0, 8, 16, 24, 25, 32, 40, 51};
  const int bits = CENTER_BITS[r.below(8)];
  for (std::int64_t& center : placement.center) {
    center = bits == 0 ? 0 : static_cast<std::int64_t>(r.u64() >> (64 - bits));
    if (r.coin()) center = -center;
  }
  // Integers below 2^53 times 2^exponent are doubles for every exponent from
  // -1074 to 1023 - 53.
  placement.exponent = r.coin() ? r.range(-60, 60) : r.range(MIN_EXPONENT, MAX_EXPONENT - 53);
  return placement;
}

// The coordinate (center + offset) * 2^exponent on one axis.
double placed(const Placement& placement, int axis, std::int64_t offset) {
  const std::int64_t integer = placement.center[axis] + offset;
  const std::int64_t limit = std::int64_t{1} << 53;
  const double x = std::ldexp(static_cast<double>(integer), placement.exponent);
  if (integer <= -limit || integer >= limit ||
      std::ldexp(x, -placement.exponent) != static_cast<double>(integer)) {
    std::printf("metamorphic_cases.cpp: a constructed coordinate is not exact\n");
    std::abort();
  }
  return x;
}

// Integer points of one circle (incircle) or sphere (insphere), placed.
CaseFn integer_circle(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    const std::vector<IntegerSphere>& table = dim == 2 ? circles() : spheres();
    const IntegerSphere& sphere = table[r.below(table.size())];
    const Placement placement = draw_placement(r);
    for (int i = 0; i < n; i++) {
      const std::array<int, 3>& point = sphere.points[r.below(sphere.points.size())];
      for (int d = 0; d < dim; d++) {
        one.coords[i * dim + d] = placed(placement, d, placement.multiple * point[d]);
      }
    }
  };
}

// The same with the last point anywhere, and the side of the circle or
// sphere it is on computed in integers: the squared radius is
// multiple^2 * norm, the squared distance of the last point from the centre
// is the sum of the squares of its offsets (all far below 2^63).
CaseFn integer_circle_side(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    const std::vector<IntegerSphere>& table = dim == 2 ? circles() : spheres();
    const IntegerSphere& sphere = table[r.below(table.size())];
    const Placement placement = draw_placement(r);
    for (int i = 0; i + 1 < n; i++) {
      const std::array<int, 3>& point = sphere.points[r.below(sphere.points.size())];
      for (int d = 0; d < dim; d++) {
        one.coords[i * dim + d] = placed(placement, d, placement.multiple * point[d]);
      }
    }
    std::int64_t offset[3] = {0, 0, 0};
    const std::array<int, 3>& point = sphere.points[r.below(sphere.points.size())];
    switch (r.below(6)) {
      case 0:  // the centre: far inside
        break;
      case 1:  // twice as far from the centre as the circle: far outside
        for (int d = 0; d < dim; d++) offset[d] = 2 * placement.multiple * point[d];
        break;
      case 2:  // on the circle
        for (int d = 0; d < dim; d++) offset[d] = placement.multiple * point[d];
        break;
      case 3:
      case 4: {  // one unit off the circle, on either side
        for (int d = 0; d < dim; d++) offset[d] = placement.multiple * point[d];
        const int step = r.coin() ? 1 : -1;
        offset[r.below(dim)] += step;
        break;
      }
      default:  // anywhere within twice the radius
        for (int d = 0; d < dim; d++) {
          // Two statements: as the two operands of one sum the two draws
          // would be made in an order that the compiler chooses
          // (tools/check_draw_order.py reads these files for that).
          const std::int64_t steps = r.range(-2 * sphere.reach, 2 * sphere.reach);
          const std::int64_t unit = r.range(-1, 1);
          offset[d] = steps * placement.multiple + unit;
        }
        break;
    }
    std::int64_t distance = 0;
    for (int d = 0; d < dim; d++) {
      one.coords[(n - 1) * dim + d] = placed(placement, d, offset[d]);
      distance += offset[d] * offset[d];
    }
    const std::int64_t radius = placement.multiple * placement.multiple * sphere.norm;
    one.side = (radius > distance) - (radius < distance);
  };
}

// Reflections of one point (x, y) or (x, y, z), arbitrary doubles, in the
// coordinate axes or planes and the diagonals: every signed permutation of
// its coordinates is at the same distance from the origin.
CaseFn reflections(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    const Style style = draw_style(r);
    double point[3];
    for (int d = 0; d < dim; d++) point[d] = draw(r, style);
    for (int i = 0; i < n; i++) {
      int order[3] = {0, 1, 2};
      for (int a = dim - 1; a > 0; a--) std::swap(order[a], order[r.below(a + 1)]);
      for (int d = 0; d < dim; d++) {
        const bool negative = r.coin();
        one.coords[i * dim + d] = negative ? -point[order[d]] : point[order[d]];
      }
    }
  };
}

// Corners of an axis-parallel rectangle or box whose sides are at arbitrary
// doubles: all of them are at the same distance from its centre, which need
// not be a double.
CaseFn box_corners(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
    const Style style = draw_style(r);
    double side[3][2];
    for (int d = 0; d < dim; d++) {
      side[d][0] = draw(r, style);
      side[d][1] = draw(r, style);
    }
    for (int i = 0; i < n; i++) {
      for (int d = 0; d < dim; d++) one.coords[i * dim + d] = side[d][r.below(2)];
    }
  };
}

// ---------------------------------------------------------------------------
// Nothing known
// ---------------------------------------------------------------------------

// A zero case with one coordinate moved to an adjacent double.
CaseFn one_ulp_off(Pred pred, CaseFn base) {
  return [=](Rng& r, MetamorphicCase& one) {
    base(r, one);
    const int i = static_cast<int>(r.below(NUM_COORDS[pred]));
    one.coords[i] = adjacent_double(one.coords[i], r.coin());
  };
}

// Every coordinate from anywhere in the format; one in four repeats another
// coordinate of the case.
CaseFn whole_format(Pred pred) {
  return [=](Rng& r, MetamorphicCase& one) {
    for (int i = 0; i < NUM_COORDS[pred]; i++) {
      const int e = r.range(MIN_EXPONENT, MAX_EXPONENT);
      const double value = double_at(r, e, 53);
      const bool repeat = i > 0 && r.below(4) == 0;
      const int source = repeat ? static_cast<int>(r.below(i)) : 0;
      one.coords[i] = repeat ? one.coords[source] : value;
    }
  };
}

// ---------------------------------------------------------------------------
// Nonzero and nearly zero, with room to move
// ---------------------------------------------------------------------------
// A case that the first filter cannot decide has a determinant about 2^-50
// times the size of its terms, and a case built by moving one coordinate of a
// degenerate one by a unit in its last place uses all 53 bits of that
// coordinate's axis for it. The "thin" cases put those 53 bits (or, for
// incircle and insphere, the ratio of a long side to a short one) on one
// axis and coordinates of one to ten bits on another axis, far away in
// exponent. A translation along that axis is exact over 52 binades, and
// carries the case from one tier of the integer stage into the next: the
// distance between the two axes sets the width of the case.

// Finishes a case given in units of its smallest step: a random order of the
// points, a random permutation and random signs of the axes, and a power of
// two that puts it inside the floating-point domain of the predicate
// (width.h; 7 times in 10, if it fits) or anywhere in the format. Every
// step is exact: `c` holds integers below 2^53 times powers of two.
void place_anywhere(Rng& r, Pred pred, double* c) {
  const int n = NUM_POINTS[pred], dim = DIMENSION[pred];
  double placed_case[MAX_COORDS];
  int order[5] = {0, 1, 2, 3, 4}, axes[3] = {0, 1, 2};
  for (int a = n - 1; a > 0; a--) std::swap(order[a], order[r.below(a + 1)]);
  for (int a = dim - 1; a > 0; a--) std::swap(axes[a], axes[r.below(a + 1)]);
  const bool negative[3] = {r.coin(), r.coin(), r.coin()};
  const Extent extent = extent_of(c, NUM_COORDS[pred]);
  int low = MIN_EXPONENT - extent.lowest, high = MAX_EXPONENT - (extent.highest - 1);
  const int domain_low = FLOATING_POINT_MIN_GRID / DEGREE[pred] - extent.lowest;
  const int domain_high = FLOATING_POINT_MAX_EXPONENT - (extent.highest - 1);
  if (domain_low <= domain_high && r.below(10) < 7) {
    low = domain_low;
    high = domain_high;
  }
  const int k = extent.all_zero ? 0 : r.range(low, high);
  for (int i = 0; i < n; i++) {
    for (int d = 0; d < dim; d++) {
      const double x = std::ldexp(c[order[i] * dim + axes[d]], k);
      placed_case[i * dim + d] = negative[d] ? -x : x;
    }
  }
  std::copy(placed_case, placed_case + NUM_COORDS[pred], c);
}

// An integer of exactly 50 bits.
std::int64_t fifty_bits(Rng& r) {
  return static_cast<std::int64_t>((std::uint64_t{1} << 49) | (r.u64() >> 15));
}
// 1, 3 or 5 times 2^e.
double short_value(Rng& r, int e) {
  return std::ldexp(static_cast<double>(1 + 2 * r.below(3)), e);
}

// orient2d: (i X, i m), (j X, j m + 1 or - 1), (0, 0) with a 50-bit integer
// m: the determinant is +-i X, one unit of the second axis times the first.
void thin_orient2d(Rng& r, MetamorphicCase& one) {
  const std::int64_t m = fifty_bits(r);
  const int i = r.range(1, 3), j = i + r.range(1, 3);
  const double x = short_value(r, r.range(-350, 400));
  const std::int64_t delta = r.coin() ? 1 : -1;
  const double c[6] = {i * x, static_cast<double>(i * m), j * x, static_cast<double>(j * m + delta),
                       0.0,   0.0};
  std::copy(c, c + 6, one.coords);
  place_anywhere(r, ORIENT2D, one.coords);
}

// orient3d: (X, 0, m), (0, Y, m), (X, Y, 2 m + 1 or - 1), (0, 0, 0): the
// determinant is +-X Y, and its three large terms X Y m cancel.
void thin_orient3d(Rng& r, MetamorphicCase& one) {
  const std::int64_t m = fifty_bits(r);
  const double x = short_value(r, r.range(-350, 400)), y = short_value(r, r.range(-350, 400));
  const std::int64_t delta = r.coin() ? 1 : -1;
  const double z = static_cast<double>(m);
  const double c[12] = {x, 0.0, z, 0.0, y, z, x, y, static_cast<double>(2 * m + delta),
                        0.0, 0.0, 0.0};
  std::copy(c, c + 12, one.coords);
  place_anywhere(r, ORIENT3D, one.coords);
}

// incircle: the corners (k, 0), (+-1, Y), (k +- 1, Y), (0, 0) of a rectangle
// with one side moved by a unit, Y = 2^40 to 2^420 units long. With a and b
// the first two, the determinant is 2 (a.b) (a x b) = +-2 k^2 Y, and it is
// about k / Y^2 times its terms.
void thin_incircle(Rng& r, MetamorphicCase& one) {
  const double k = r.range(2, 1000);
  const double y = short_value(r, r.range(40, 420));
  const double delta = r.coin() ? 1.0 : -1.0;
  const double c[8] = {k, 0.0, delta, y, k + delta, y, 0.0, 0.0};
  std::copy(c, c + 8, one.coords);
  place_anywhere(r, INCIRCLE, one.coords);
}

// insphere: the corners (k, 0, 0), (0, Y, 0), (0, 0, Z), (k +- 1, Y, Z),
// (0, 0, 0) of a box with one corner moved by a unit. Subtracting from the
// row of the moved corner the rows of the three others (the first one times
// (k +- 1) / k) leaves +-(k +- 1) in its lifted column: the determinant is
// +-k Y Z (k +- 1).
void thin_insphere(Rng& r, MetamorphicCase& one) {
  const double k = r.range(2, 1000);
  const int h = r.range(40, 420);
  const double y = short_value(r, r.range(0, h)), z = short_value(r, h);
  const double delta = r.coin() ? 1.0 : -1.0;
  const double c[15] = {k, 0.0, 0.0, 0.0, y, 0.0, 0.0, 0.0, z, k + delta, y, z, 0.0, 0.0, 0.0};
  std::copy(c, c + 15, one.coords);
  place_anywhere(r, INSPHERE, one.coords);
}

// incircle: a parallelogram that is one unit of area away from a rectangle,
// with integer corners below 2^26, so that the lifted coordinates x^2 + y^2
// are doubles (the paraboloid relation of the test). (p, q) and (r, s) are
// integer vectors with p s - q r = 1, made by running Euclid's algorithm
// backwards; a = (p, q) and b = (-s, r) then have a.b = -1, and incircle of
// a, b, a + b, 0 is 2 (a.b) (a x b) = -2 (p r + q s): about 2^-50 of its
// terms when the entries have 25 bits.
void near_rectangle(Rng& r, MetamorphicCase& one) {
  std::int64_t v[2] = {1, 0}, w[2] = {0, 1};
  const std::int64_t limit = std::int64_t{1} << 25;
  for (bool first = true;; first = !first) {
    std::int64_t* grow = first ? v : w;
    const std::int64_t* other = first ? w : v;
    const std::int64_t k = r.range(1, 3);
    const std::int64_t x = grow[0] + k * other[0], y = grow[1] + k * other[1];
    if (x >= limit || y >= limit) break;
    grow[0] = x;
    grow[1] = y;
  }
  const double a[2] = {static_cast<double>(v[0]), static_cast<double>(v[1])};
  const double b[2] = {static_cast<double>(-w[1]), static_cast<double>(w[0])};
  const double c[8] = {a[0], a[1], b[0], b[1], a[0] + b[0], a[1] + b[1], 0.0, 0.0};
  const int n = 4, dim = 2;
  int order[4] = {0, 1, 2, 3};
  for (int i = n - 1; i > 0; i--) std::swap(order[i], order[r.below(i + 1)]);
  const bool exchange = r.coin(), negative[2] = {r.coin(), r.coin()};
  // Squares of numbers between 2^-400 and 2^400 only.
  const int k = r.coin() ? r.range(-30, 30) : r.range(-300, 300);
  for (int i = 0; i < n; i++) {
    for (int d = 0; d < dim; d++) {
      const double x = std::ldexp(c[order[i] * dim + (exchange ? 1 - d : d)], k);
      one.coords[i * dim + d] = negative[d] ? -x : x;
    }
  }
}

std::vector<MetamorphicFamily> build_families() {
  std::vector<MetamorphicFamily> families;
  for (int index = 0; index < NUM_PREDS; index++) {
    const Pred p = static_cast<Pred>(index);
    const std::string prefix = std::string(PRED_NAME[p]) + "/";
    const bool round = p == INCIRCLE || p == INSPHERE;
    auto add = [&](const std::string& name, Promise promise, ZeroKind kind, CaseFn fn,
                   int translations = 0, int share = 1) {
      families.push_back({prefix + name, p, promise, kind, translations, share, std::move(fn)});
    };
    auto zero = [&](const char* name, ZeroKind kind, const CaseFn& fn) {
      add(name, Promise::ZERO, kind, fn);
      add(std::string(name) + "_one_ulp_off", Promise::NONE, kind, one_ulp_off(p, fn));
    };
    zero("equal_points", ZERO_EQUAL_POINTS, equal_points(p));
    zero("axis_parallel", ZERO_AXIS_PARALLEL, axis_parallel(p));
    zero("scaled_vectors", ZERO_SCALED_VECTORS, scaled_vectors(p));
    if (round) {
      zero(p == INCIRCLE ? "integer_circle" : "integer_sphere", ZERO_INTEGER_CIRCLE,
           integer_circle(p));
      zero("reflections", ZERO_REFLECTIONS, reflections(p));
      zero(p == INCIRCLE ? "rectangle" : "box", ZERO_BOX, box_corners(p));
      add(p == INCIRCLE ? "integer_circle_side" : "integer_sphere_side", Promise::LAST_POINT_SIDE,
          ZERO_INTEGER_CIRCLE, integer_circle_side(p), 0, 5);
    }
    add("whole_format", Promise::NONE, ZERO_EQUAL_POINTS, whole_format(p));
    static void (*const thin[NUM_PREDS])(Rng&, MetamorphicCase&) = {thin_orient2d, thin_orient3d,
                                                                  thin_incircle, thin_insphere};
    add("thin", Promise::NONE, ZERO_EQUAL_POINTS, thin[p], 6, 2);
    if (p == INCIRCLE) {
      add("near_rectangle", Promise::NONE, ZERO_EQUAL_POINTS, near_rectangle, 1, 4);
    }
  }
  return families;
}

}  // namespace

const std::vector<MetamorphicFamily>& metamorphic_families() {
  static const std::vector<MetamorphicFamily> families = build_families();
  return families;
}

}  // namespace shewchuk_test
