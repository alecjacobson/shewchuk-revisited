// End-to-end validity on degenerate input: an algorithm built on the
// predicates terminates and produces valid output on point sets with exact
// ties everywhere, with every implementation the tests can link and in every
// insertion order.
//
//   test_delaunay_degenerate [quick|deep]
//
// The algorithm is the incremental Delaunay triangulator of delaunay.h. The
// point sets are those of point_sets.h (grids among them) and, here, sets in
// which every test of some kind is an exact zero:
//
//   plane   cocircular        integer points exactly on one circle: every
//                             in-circle test of four of them is zero, and
//                             every point is a vertex of the hull
//           cocircular_disk   those, the centre of the circle and integer
//                             points inside it
//           collinear_fan     integer points on one line and one point off it
//           two_lines         integer points on two lines that cross in a
//                             point both have (a repeated point)
//           near_collinear    points of a line rounded to doubles, and two
//                             points off it
//   space   cospherical       integer points exactly on one sphere
//           equator_and_poles the cocircular points in a plane of space and
//                             two points off it, all on one sphere: coplanar
//                             and cospherical
//           coplanar_fan      a grid of integer points in a slanted plane and
//                             two points off it
//           axes              integer points on three lines through one point
//
// For every set, at a small and at a larger size, and for each of the three
// insertion orders of insertion_orders.h (the biased randomized order of the
// benchmarks, a plain random order, the points sorted by their first
// coordinate):
//
//   * the triangulation built with the library's predicates (`library`) is a
//     valid Delaunay triangulation by validate() of delaunay_validation.h,
//     which asks the exact oracle and no predicate of any implementation
//     (small sets: every simplex against every point);
//   * the library's sign-returning functions, shewchuk_<name>_sign(), build
//     the same simplices with the same calls, and so do the 1996 code
//     (every set is inside the exponent range in which it is exact), the
//     library with its portable integer arithmetic and the library without
//     its integer stage;
//   * the set does contain what its name says: the exact zeros are counted.
//
// Where the points are in general position (the families `uniform` and
// `jittered_grid`) the triangulation is unique, and the three orders must
// build the same simplices.
//
// Negative controls: a table of predicates that breaks a tie (an in-circle
// zero returned as positive) does not build the library's triangulation of
// the cocircular points; the non-robust predicates of the 1996 file do not
// build it on the points of a line rounded to doubles; and a valid
// triangulation one of whose points is moved afterwards is refused by the
// validation.
#include <algorithm>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "delaunay.h"
#include "delaunay_impl.h"
#include "delaunay_validation.h"
#include "generators.h"
#include "implementations.h"
#include "insertion_orders.h"
#include "point_sets.h"
#include "predicate_tap.h"
#include "shewchuk/predicates.h"
#include "shewchuk_ref.h"

namespace shewchuk_test {

// The sign-returning form of the four predicates as a table for the
// triangulator (delaunay.h says what a table needs).
struct SignTable {
  const char* name;
  int (*orient2d)(const double* pa, const double* pb, const double* pc);
  int (*orient3d)(const double* pa, const double* pb, const double* pc, const double* pd);
  int (*incircle)(const double* pa, const double* pb, const double* pc, const double* pd);
  int (*insphere)(const double* pa, const double* pb, const double* pc, const double* pd,
                  const double* pe);
  bool same_signs_as_reference(Pred) const { return true; }
};

template class Delaunay<2, SignTable>;
template class Delaunay<3, SignTable>;

}  // namespace shewchuk_test

using namespace shewchuk_test;

namespace {

const SignTable LIBRARY_SIGN = {"library_sign", shewchuk_orient2d_sign, shewchuk_orient3d_sign,
                                shewchuk_incircle_sign, shewchuk_insphere_sign};

// --- The point sets ------------------------------------------------------------

// The Gaussian integers of norm R^2, R the product of the first `primes`
// primes that are 1 modulo 4: all the integer points of the circle of radius
// R around the origin, 4 * 3^primes of them. Each prime p = a^2 + b^2 gives
// the factors (a + bi)^2, p and (a - bi)^2 of modulus p; a point is a product
// of one factor per prime and of a unit.
std::vector<std::pair<std::int64_t, std::int64_t>> circle_points(int primes) {
  static const std::int64_t SPLIT[8][2] = {{2, 1}, {3, 2}, {4, 1}, {5, 2},
                                           {6, 1}, {5, 4}, {7, 2}, {6, 5}};
  std::vector<std::pair<std::int64_t, std::int64_t>> points = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
  for (int k = 0; k < primes && k < 8; k++) {
    const std::int64_t a = SPLIT[k][0], b = SPLIT[k][1];
    const std::int64_t factors[3][2] = {{a * a - b * b, 2 * a * b}, {a * a + b * b, 0},
                                        {a * a - b * b, -2 * a * b}};
    std::vector<std::pair<std::int64_t, std::int64_t>> next;
    for (const auto& [x, y] : points) {
      for (const auto& factor : factors) {
        next.emplace_back(x * factor[0] - y * factor[1], x * factor[1] + y * factor[0]);
      }
    }
    points.swap(next);
  }
  std::sort(points.begin(), points.end());
  return points;
}

// The radius of that circle.
std::int64_t circle_radius(int primes) {
  static const std::int64_t PRIMES[8] = {5, 13, 17, 29, 37, 41, 53, 61};
  std::int64_t radius = 1;
  for (int k = 0; k < primes && k < 8; k++) radius *= PRIMES[k];
  return radius;
}

// `size` is the number of primes of the circle.
std::vector<double> cocircular(Rng&, long size) {
  std::vector<double> out;
  for (const auto& [x, y] : circle_points(static_cast<int>(size))) {
    out.push_back(static_cast<double>(x + 1000003));
    out.push_back(static_cast<double>(y - 77));
  }
  return out;
}

std::vector<double> cocircular_disk(Rng& rng, long size) {
  const auto circle = circle_points(static_cast<int>(size));
  const std::int64_t radius = circle_radius(static_cast<int>(size));
  std::vector<double> out = {0.0, 0.0};
  for (const auto& [x, y] : circle) {
    out.push_back(static_cast<double>(x));
    out.push_back(static_cast<double>(y));
  }
  // Integer points inside: less than half the radius from the centre.
  const std::uint64_t span = static_cast<std::uint64_t>(radius);
  const std::int64_t half = radius / 2;
  for (std::size_t i = 0; i < circle.size() / 3; i++) {
    const std::int64_t x = static_cast<std::int64_t>(rng.below(span)) - half;
    const std::int64_t y = static_cast<std::int64_t>(rng.below(span)) - half;
    if (x * x + y * y < half * half) {
      out.push_back(static_cast<double>(x));
      out.push_back(static_cast<double>(y));
    }
  }
  return out;
}

// `size` points (3i, 7i) of one line, and the point (5, -4).
std::vector<double> collinear_fan(Rng&, long size) {
  std::vector<double> out;
  for (long i = 0; i < size; i++) {
    out.push_back(3.0 * static_cast<double>(i));
    out.push_back(7.0 * static_cast<double>(i));
  }
  out.push_back(5.0);
  out.push_back(-4.0);
  return out;
}

// The points (i, 2i) and (i, -3i) for i = -size .. size: the origin twice.
std::vector<double> two_lines(Rng&, long size) {
  std::vector<double> out;
  for (long i = -size; i <= size; i++) {
    out.push_back(static_cast<double>(i));
    out.push_back(2.0 * static_cast<double>(i));
    out.push_back(static_cast<double>(i));
    out.push_back(-3.0 * static_cast<double>(i));
  }
  return out;
}

// `size` points (x, x / 3), each coordinate rounded: collinear up to the
// rounding of one division. And two points off the line.
std::vector<double> near_collinear(Rng& rng, long size) {
  std::vector<double> out;
  for (long i = 0; i < size; i++) {
    const double x = rng.unit();
    out.push_back(x);
    out.push_back(x / 3.0);
  }
  out.insert(out.end(), {0.5, 1.0, 0.25, -1.0});
  return out;
}

// All integer points of the sphere x^2 + y^2 + z^2 = `size` around a point
// with integer coordinates.
std::vector<double> cospherical(Rng&, long size) {
  std::vector<double> out;
  long reach = 0;
  while ((reach + 1) * (reach + 1) <= size) reach++;
  for (long x = -reach; x <= reach; x++) {
    for (long y = -reach; y <= reach; y++) {
      const long rest = size - x * x - y * y;
      if (rest < 0) continue;
      long z = 0;
      while ((z + 1) * (z + 1) <= rest) z++;
      if (z * z != rest) continue;
      for (const long side : {z, -z}) {
        out.insert(out.end(), {static_cast<double>(x + 40), static_cast<double>(y - 9),
                               static_cast<double>(side + 2000)});
        if (z == 0) break;
      }
    }
  }
  return out;
}

// The integer points of a circle of the plane z = 0 and the two poles of the
// sphere that has it as its equator. `size` is the number of primes.
std::vector<double> equator_and_poles(Rng&, long size) {
  std::vector<double> out;
  const double radius = static_cast<double>(circle_radius(static_cast<int>(size)));
  for (const auto& [x, y] : circle_points(static_cast<int>(size))) {
    out.insert(out.end(), {static_cast<double>(x), static_cast<double>(y), 0.0});
  }
  out.insert(out.end(), {0.0, 0.0, radius, 0.0, 0.0, -radius});
  return out;
}

// A grid of `size` by `size` integer points of the plane z = 2x - 3y, and
// two points off it.
std::vector<double> coplanar_fan(Rng&, long size) {
  std::vector<double> out;
  for (long i = 0; i < size; i++) {
    for (long j = 0; j < size; j++) {
      out.insert(out.end(), {static_cast<double>(i), static_cast<double>(j),
                             static_cast<double>(2 * i - 3 * j)});
    }
  }
  out.insert(out.end(), {1.0, 1.0, 50.0, 2.0, 5.0, -70.0});
  return out;
}

// The integer points -size .. size of three lines through the origin (the
// origin three times), and one point off their planes.
std::vector<double> axes(Rng&, long size) {
  std::vector<double> out;
  for (long i = -size; i <= size; i++) {
    const double t = static_cast<double>(i);
    out.insert(out.end(), {t, 2.0 * t, 0.0, 0.0, t, -t, 3.0 * t, 0.0, t});
  }
  out.insert(out.end(), {1.0, 1.0, 1.0});
  return out;
}

struct Family {
  const char* name;
  int dimension;
  std::vector<double> (*generate)(Rng&, long);
  // The argument of the generator for the small set (every simplex is
  // checked against every point), for the larger one, and for the deep tier.
  // The sets stay at a few thousand points: where all points lie on a line
  // or a circle the walk crosses a number of simplices that grows with the
  // number of points, and a triangulation takes time quadratic in it.
  long small, large, deep;
  // The kind of test that is an exact zero in this set, and the share of the
  // calls of that predicate that must be zero in every insertion order (in
  // percent; 0: at least one call in one of the three orders; -1: nothing is
  // asked, the set is degenerate up to rounding only).
  Pred zero_pred;
  int zero_percent;
};

const Family FAMILIES[] = {
    {"cocircular", 2, cocircular, 3, 5, 6, INCIRCLE, 100},
    {"cocircular_disk", 2, cocircular_disk, 3, 5, 6, INCIRCLE, 0},
    {"collinear_fan", 2, collinear_fan, 60, 600, 3000, ORIENT2D, 0},
    {"two_lines", 2, two_lines, 30, 300, 1000, ORIENT2D, 0},
    {"near_collinear", 2, near_collinear, 60, 600, 3000, ORIENT2D, -1},
    {"cospherical", 3, cospherical, 26, 425, 160225, INSPHERE, 100},
    {"equator_and_poles", 3, equator_and_poles, 2, 4, 5, INSPHERE, 100},
    {"coplanar_fan", 3, coplanar_fan, 6, 16, 50, ORIENT3D, 0},
    {"axes", 3, axes, 8, 100, 800, ORIENT3D, 0},
};

// --- One point set, every implementation, one order ------------------------------

// Counts the calls of every predicate and those that return an exact zero.
class ZeroTally : public PredicateTap {
 public:
  explicit ZeroTally(const Implementation& implementation) : implementation_(implementation) {}
  double call(Pred pred, const double* coords) override {
    const double value = implementation_.call(pred, coords);
    calls[pred]++;
    if (value == 0.0) zeros[pred]++;
    return value;
  }
  long calls[NUM_PREDS] = {}, zeros[NUM_PREDS] = {};

 private:
  const Implementation& implementation_;
};

struct Built {
  std::uint64_t hash = 0;  // 0: the library's triangulation is not valid
  long calls[NUM_PREDS] = {}, zeros[NUM_PREDS] = {};
};

template <int D, class Predicates>
bool builds(const Predicates& predicates, const std::vector<double>& points,
            const std::vector<int>& order, std::uint64_t hash, const DelaunayCounts& counts) {
  Delaunay<D, Predicates> t(predicates, points.data(), order);
  if (!t.run() || simplex_hash(t) != hash) return false;
  bool same = t.counts().vertices == counts.vertices && t.counts().created == counts.created &&
              t.counts().walk_steps == counts.walk_steps;
  for (int p = 0; p < NUM_PREDS; p++) same = same && t.counts().calls[p] == counts.calls[p];
  return same;
}

template <int D>
Built test_point_set(const char* name, const std::vector<double>& points, InsertionOrder kind,
                     bool every_point) {
  Built built;
  const long n = static_cast<long>(points.size() / D);
  const std::vector<int> order = insertion_order(kind, points.data(), n, D, 1);

  ZeroTally tally(*find_implementation("library"));
  set_predicate_tap(&tally);
  Delaunay<D> exact(tap_implementation(), points.data(), order);
  const bool ran = exact.run();
  set_predicate_tap(nullptr);
  CHECK(ran);
  if (!ran) {
    std::printf("library: %s n=%ld %s order: %s\n", name, n, insertion_order_name(kind),
                exact.error().c_str());
    return built;
  }
  const TriangulationVerdict verdict = validate(exact, points, every_point);
  CHECK(verdict.problem.empty());
  if (!verdict.problem.empty()) {
    std::printf("library: %s n=%ld %s order: %s\n", name, n, insertion_order_name(kind),
                verdict.problem.c_str());
    return built;
  }
  built.hash = verdict.hash;
  std::copy_n(tally.calls, NUM_PREDS, built.calls);
  std::copy_n(tally.zeros, NUM_PREDS, built.zeros);
  const Pred orient = DELAUNAY_ORIENT<D>, in_sphere = DELAUNAY_IN_SPHERE<D>;
  std::printf("delaunay%dd %-18s n=%-6ld %-11s simplices=%-6ld ghosts=%-5ld duplicates=%-2ld "
              "orient: %ld calls, %ld zero; in_sphere: %ld calls, %ld zero %s\n",
              D, name, n, insertion_order_name(kind), verdict.finite, verdict.ghosts,
              exact.counts().duplicates, tally.calls[orient], tally.zeros[orient],
              tally.calls[in_sphere], tally.zeros[in_sphere],
              every_point ? "(every point checked)" : "(neighbors checked)");

  // The other forms and builds: the same simplices, the same calls.
  const bool by_sign = builds<D>(LIBRARY_SIGN, points, order, verdict.hash, exact.counts());
  CHECK(by_sign);
  if (!by_sign) std::printf("library_sign: %s n=%ld: another triangulation\n", name, n);
  for (const char* other : {"reference", "library_portable", "library_expansion_only"}) {
    const bool same = builds<D>(*find_implementation(other), points, order, verdict.hash,
                                exact.counts());
    CHECK(same);
    if (!same) std::printf("%s: %s n=%ld: another triangulation\n", other, name, n);
  }
  return built;
}

template <int D>
void test_family(const Family& family, bool deep) {
  const long sizes[2] = {family.small, deep ? family.deep : family.large};
  for (int which = 0; which < 2; which++) {
    Rng rng(0x44454745ull + static_cast<std::uint64_t>(which));
    const std::vector<double> points = family.generate(rng, sizes[which]);
    CHECK(points.size() / D >= static_cast<std::size_t>(D + 1));
    // The set is what its name says: its exact zeros, counted.
    long zeros_of_all_orders = 0;
    for (const InsertionOrder kind : ALL_INSERTION_ORDERS) {
      const Built built = test_point_set<D>(family.name, points, kind, which == 0);
      CHECK(built.hash != 0);
      const long calls = built.calls[family.zero_pred], zeros = built.zeros[family.zero_pred];
      if (family.zero_percent > 0) {
        CHECK(calls > 0 && 100 * zeros >= family.zero_percent * calls);
      }
      zeros_of_all_orders += zeros;
    }
    if (family.zero_percent == 0) CHECK(zeros_of_all_orders > 0);
  }
}

// The families of point_sets.h in the three orders, with the sign-returning
// functions too. In general position the three orders build one
// triangulation.
template <int D>
void test_point_set_families(bool deep) {
  const long count = deep ? (D == 2 ? 5000 : 2000) : (D == 2 ? 256 : 125);
  for (const PointSetFamily& family : all_point_set_families()) {
    if (!point_set_family_exists(family.name, D)) continue;
    const std::vector<double> points = make_point_set(family.name, D, count, 21);
    std::uint64_t hashes[3] = {};
    int index = 0;
    for (const InsertionOrder kind : ALL_INSERTION_ORDERS) {
      hashes[index] = test_point_set<D>(family.name, points, kind, false).hash;
      CHECK(hashes[index] != 0);
      index++;
    }
    if (!std::strcmp(family.name, "uniform") || !std::strcmp(family.name, "jittered_grid")) {
      CHECK(hashes[0] == hashes[1] && hashes[0] == hashes[2]);
    }
  }
}

// The orders are permutations, and what their names say.
void test_orders() {
  const std::vector<double> points = make_point_set("uniform", 2, 500, 3);
  const long n = static_cast<long>(points.size() / 2);
  for (const InsertionOrder kind : ALL_INSERTION_ORDERS) {
    std::vector<int> order = insertion_order(kind, points.data(), n, 2, 5);
    InsertionOrder found = InsertionOrder::Biased;
    CHECK(find_insertion_order(insertion_order_name(kind), &found) && found == kind);
    if (kind == InsertionOrder::SortedByX) {
      for (long i = 1; i < n; i++) {
        CHECK(points[2 * static_cast<std::size_t>(order[static_cast<std::size_t>(i - 1)])] <=
              points[2 * static_cast<std::size_t>(order[static_cast<std::size_t>(i)])]);
      }
    }
    if (kind == InsertionOrder::Biased) {
      CHECK(order == delaunay_insertion_order(points.data(), n, 2, 5));
    }
    std::sort(order.begin(), order.end());
    for (long i = 0; i < n; i++) CHECK(order[static_cast<std::size_t>(i)] == i);
  }
  InsertionOrder none = InsertionOrder::Biased;
  CHECK(!find_insertion_order("hilbert", &none));
  // The random order is the shuffle the biased order starts from: another
  // seed, another order; the same seed, the same.
  const std::vector<int> shuffled = random_insertion_order(n, 5);
  const std::vector<int> again = random_insertion_order(n, 5);
  const std::vector<int> other_seed = random_insertion_order(n, 6);
  const std::vector<int> biased = delaunay_insertion_order(points.data(), n, 2, 5);
  CHECK(shuffled == again);
  CHECK(shuffled != other_seed);
  CHECK(shuffled != biased);
}

// --- Negative controls -------------------------------------------------------------

int tie_breaking_incircle(const double* a, const double* b, const double* c, const double* d) {
  const int sign = shewchuk_incircle_sign(a, b, c, d);
  return sign == 0 ? 1 : sign;
}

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

void test_negative_controls() {
  Rng rng(7);
  // A table that breaks ties does not build the library's triangulation of
  // cocircular points (it fails, or builds other simplices).
  {
    const std::vector<double> points = cocircular(rng, 4);
    const long n = static_cast<long>(points.size() / 2);
    const std::vector<int> order = insertion_order(InsertionOrder::Biased, points.data(), n, 2, 1);
    Delaunay<2> exact(*find_implementation("library"), points.data(), order);
    CHECK(exact.run());
    const std::uint64_t hash = simplex_hash(exact);
    CHECK(builds<2>(LIBRARY_SIGN, points, order, hash, exact.counts()));
    SignTable perturbing = LIBRARY_SIGN;
    perturbing.incircle = tie_breaking_incircle;
    const bool caught = !builds<2>(perturbing, points, order, hash, exact.counts());
    CHECK(caught);
    std::printf("negative control: an in-circle test that breaks ties on %ld cocircular points: "
                "%s\n", n, caught ? "caught (another triangulation, or none)" : "NOT CAUGHT");
  }
  // The non-robust predicates of the 1996 file do not build it on points of
  // a line that are rounded to doubles.
  {
    static const Implementation non_robust = {
        "non_robust", "NEGATIVE CONTROL: orient2dfast etc. of the 1996 file", fast_orient2d,
        fast_orient3d, fast_incircle, fast_insphere, always_available};
    const std::vector<double> points = near_collinear(rng, 600);
    const long n = static_cast<long>(points.size() / 2);
    const std::vector<int> order = insertion_order(InsertionOrder::Random, points.data(), n, 2, 1);
    Delaunay<2> exact(*find_implementation("library"), points.data(), order);
    CHECK(exact.run());
    const bool caught =
        !builds<2>(non_robust, points, order, simplex_hash(exact), exact.counts());
    CHECK(caught);
    std::printf("negative control: the non-robust predicates on %ld nearly collinear points: "
                "%s\n", n, caught ? "caught (another triangulation, or none)" : "NOT CAUGHT");
  }
  // The validation refuses a valid triangulation whose points are not where
  // they were: it reads the coordinates, not what the triangulator concluded.
  for (const int moved : {0, 17, 100}) {
    std::vector<double> points = make_point_set("uniform", 2, 120, 9);
    const long n = static_cast<long>(points.size() / 2);
    Delaunay<2> t(*find_implementation("library"), points.data(),
                  insertion_order(InsertionOrder::SortedByX, points.data(), n, 2, 1));
    CHECK(t.run());
    CHECK(validate(t, points, true).problem.empty());
    // Mirrored at the centre of the unit square: somewhere else inside it.
    points[2 * static_cast<std::size_t>(moved)] = 1.0 - points[2 * static_cast<std::size_t>(moved)];
    points[2 * static_cast<std::size_t>(moved) + 1] =
        1.0 - points[2 * static_cast<std::size_t>(moved) + 1];
    const std::string all = validate(t, points, true).problem;
    const std::string neighbors = validate(t, points, false).problem;
    CHECK(!all.empty() && !neighbors.empty());
    std::printf("negative control: point %d of a valid triangulation moved: %s\n", moved,
                all.empty() ? "NOT CAUGHT" : all.c_str());
  }
}

}  // namespace

int main(int argc, char** argv) {
  const bool deep = argc > 1 && std::strcmp(argv[1], "deep") == 0;
  initialize_implementations();
  test_orders();
  for (const Family& family : FAMILIES) {
    if (family.dimension == 2) {
      test_family<2>(family, deep);
    } else {
      test_family<3>(family, deep);
    }
  }
  test_point_set_families<2>(deep);
  test_point_set_families<3>(deep);
  test_negative_controls();
  return finish(deep ? "Delaunay triangulations of degenerate point sets (deep)"
                     : "Delaunay triangulations of degenerate point sets");
}
