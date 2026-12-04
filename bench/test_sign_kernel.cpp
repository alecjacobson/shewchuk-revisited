// The contract of the loops of sign_kernel.h and of what the harness builds
// on the sign-returning interface, checked without timing anything:
//
//   - the summing loop calls the sign-returning predicate once on every
//     case, in call order, with the points of the case as arguments, and
//     returns the sum of the ints it got;
//   - the branching loops (around the sign form and around the value form) do
//     the same, append the number of every call with a positive result to one
//     list and of every call with a negative result to the other, a zero to
//     neither, and return the number of the first minus the number of the
//     second: the sum of the signs. The lists go on from one call of the
//     kernel to the next;
//   - `library_sign` is the library's four shewchuk_<name>_sign() functions,
//     and its entry of the implementation table returns their ints as doubles;
//   - a Delaunay triangulator that takes its predicates from `library_sign`
//     builds, simplex by simplex, the triangulation it builds from the
//     value-returning `library`, also on points with exact ties.
//
// Exit status: 0 passed, 1 failed.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

#include "delaunay.h"
#include "generators.h"
#include "implementations.h"
#include "point_sets.h"
#include "predicate_ids.h"
#include "shewchuk/predicates.h"
#include "sign_delaunay.h"
#include "sign_kernel.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;

namespace {

int g_failures = 0;
void check(bool condition, const char* what, const char* where, long count) {
  if (condition) return;
  g_failures++;
  std::fprintf(stderr, "FAILED: %s (%s, %ld)\n", what, where, count);
}

// Recording implementations of both forms: every call notes where its first
// point lies and whether the other points follow it. The result is the
// case's second coordinate, which write_cases() makes -1, 0 or +1.
std::vector<const double*> g_calls;
bool g_points_in_place = true;
double record(const double* a, std::initializer_list<const double*> others, int dimension) {
  g_calls.push_back(a);
  int index = 1;
  for (const double* point : others) g_points_in_place = g_points_in_place && point == a + dimension * index++;
  return a[1];
}
double value_orient2d(const double* a, const double* b, const double* c) {
  return record(a, {b, c}, 2);
}
double value_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return record(a, {b, c, d}, 3);
}
double value_incircle(const double* a, const double* b, const double* c, const double* d) {
  return record(a, {b, c, d}, 2);
}
double value_insphere(const double* a, const double* b, const double* c, const double* d,
                      const double* e) {
  return record(a, {b, c, d, e}, 3);
}
int sign_orient2d(const double* a, const double* b, const double* c) {
  return static_cast<int>(value_orient2d(a, b, c));
}
int sign_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return static_cast<int>(value_orient3d(a, b, c, d));
}
int sign_incircle(const double* a, const double* b, const double* c, const double* d) {
  return static_cast<int>(value_incircle(a, b, c, d));
}
int sign_insphere(const double* a, const double* b, const double* c, const double* d,
                  const double* e) {
  return static_cast<int>(value_insphere(a, b, c, d, e));
}
const char* always_available() { return nullptr; }
const Implementation VALUE_RECORDER = {"value_recorder", "records its calls (test only)",
                                       value_orient2d, value_orient3d, value_incircle,
                                       value_insphere, always_available};
const SignImplementation SIGN_RECORDER = {"sign_recorder", "records its calls (test only)",
                                          sign_orient2d, sign_orient3d, sign_incircle,
                                          sign_insphere};

// The sign of case i. Runs of equal signs of every length up to seven, and
// zeros: (i / 7 + i % 5) % 3 - 1.
int sign_of_case(long i) { return static_cast<int>((i / 7 + i % 5) % 3) - 1; }

// Case i: its number in the first coordinate, its sign in the second, the
// coordinate's own number in the others.
void write_cases(std::vector<double>& cases, long count, int num_coords) {
  cases.assign(static_cast<std::size_t>(count) * static_cast<std::size_t>(num_coords), 0.0);
  for (long i = 0; i < count; i++) {
    double* c = &cases[static_cast<std::size_t>(i) * static_cast<std::size_t>(num_coords)];
    c[0] = static_cast<double>(i);
    c[1] = static_cast<double>(sign_of_case(i));
    for (int k = 2; k < num_coords; k++) c[k] = static_cast<double>(i) * 16.0 + k;
  }
}

// The recorded calls are the cases 0, 1, 2, ... where they were written,
// with all their coordinates.
bool calls_in_order(const std::vector<double>& cases, long count, int num_coords) {
  if (g_calls.size() != static_cast<std::size_t>(count)) return false;
  for (long i = 0; i < count; i++) {
    const double* c = g_calls[static_cast<std::size_t>(i)];
    if (c != cases.data() + static_cast<std::size_t>(i) * static_cast<std::size_t>(num_coords)) {
      return false;
    }
    if (c[0] != static_cast<double>(i) || c[1] != static_cast<double>(sign_of_case(i))) return false;
    for (int k = 2; k < num_coords; k++) {
      if (c[k] != static_cast<double>(i) * 16.0 + k) return false;
    }
  }
  return true;
}

// What two consecutive runs of a branching loop over `count` cases each must
// leave in the lists, computed without the loop.
struct Expected {
  long long positive = 0, negative = 0;
  std::vector<std::uint32_t> above, below;  // every call of each side, in order
};
Expected expected_sides(long count, int runs) {
  Expected expected;
  for (int run = 0; run < runs; run++) {
    for (long i = 0; i < count; i++) {
      if (sign_of_case(i) > 0) expected.above.push_back(static_cast<std::uint32_t>(i));
      if (sign_of_case(i) < 0) expected.below.push_back(static_cast<std::uint32_t>(i));
    }
  }
  expected.positive = static_cast<long long>(expected.above.size());
  expected.negative = static_cast<long long>(expected.below.size());
  return expected;
}
// ring[k % RING] is the k-th element of `all`, for the last RING elements;
// what was never written is still zero.
bool ring_holds(const std::uint32_t* ring, const std::vector<std::uint32_t>& all) {
  const std::size_t size = all.size();
  for (std::size_t slot = 0; slot < BranchSides::RING; slot++) {
    if (slot >= size) {
      if (ring[slot] != 0) return false;
      continue;
    }
    // The last k below `size` with k % RING == slot.
    const std::size_t k = slot + (size - 1 - slot) / BranchSides::RING * BranchSides::RING;
    if (ring[slot] != all[k]) return false;
  }
  return true;
}

void test_loops(Pred pred, long count) {
  const int num_coords = NUM_COORDS[pred];
  const char* name = PRED_NAME[pred];
  long long sum = 0;
  for (long i = 0; i < count; i++) sum += sign_of_case(i);
  std::vector<double> cases;
  write_cases(cases, count, num_coords);
  const std::size_t n = static_cast<std::size_t>(count);

  g_calls.clear();
  g_points_in_place = true;
  long long checksum = run_sign_kernel(SIGN_RECORDER, pred, Use::Sum, cases.data(), n, nullptr);
  check(checksum == sum, "sign form, sum: the sum of the returned ints", name, count);
  check(calls_in_order(cases, count, num_coords) && g_points_in_place,
        "sign form, sum: every case once, in call order", name, count);

  // The branching loops, each run twice on the same lists.
  for (const bool sign_form : {true, false}) {
    const char* form = sign_form ? "sign form, branch" : "value form, branch";
    BranchSides sides;
    for (int run = 1; run <= 2; run++) {
      g_calls.clear();
      g_points_in_place = true;
      checksum = sign_form ? run_sign_kernel(SIGN_RECORDER, pred, Use::Branch, cases.data(), n, &sides)
                           : run_branch_kernel(VALUE_RECORDER, pred, cases.data(), n, &sides);
      check(checksum == sum, "the sum of the signs", form, count);
      check(calls_in_order(cases, count, num_coords) && g_points_in_place,
            "every case once, in call order", form, count);
      const Expected expected = expected_sides(count, run);
      check(sides.positive == expected.positive && sides.negative == expected.negative,
            "the number of calls on each side", form, count);
      check(ring_holds(sides.above, expected.above),
            "the list of the positive calls holds their numbers, in order", form, count);
      check(ring_holds(sides.below, expected.below),
            "the list of the negative calls holds their numbers, in order", form, count);
    }
  }
}

// `library_sign` is the library's sign-returning interface.
void test_library_sign() {
  const SignImplementation& sign = library_sign_implementation();
  const Implementation& entry = library_sign_entry();
  check(sign.orient2d == shewchuk_orient2d_sign && sign.orient3d == shewchuk_orient3d_sign &&
            sign.incircle == shewchuk_incircle_sign && sign.insphere == shewchuk_insphere_sign,
        "library_sign calls shewchuk_<name>_sign()", "table", 0);
  check(std::string(sign.name) == "library_sign" && std::string(entry.name) == sign.name &&
            entry.unavailable_reason() == nullptr,
        "library_sign and its entry have one name", "table", 0);

  // Three points, the third on either side of the first two, on their line,
  // and not a point; in space and in the lifted predicates accordingly.
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double a2[2] = {0, 0}, b2[2] = {1, 0}, d2[2] = {1, 1};
  const double a3[3] = {0, 0, 0}, b3[3] = {1, 0, 0}, c3[3] = {0, 1, 0}, d3[3] = {0, 0, 1};
  long cases = 0;
  for (const double height : {1.0, -1.0, 0.0, 0.25, -3.0, nan}) {
    const double c2[2] = {0, height}, e2[2] = {0.5, height}, e3[3] = {0.25, 0.25, height};
    const int expected[4] = {shewchuk_orient2d_sign(a2, b2, c2), shewchuk_orient3d_sign(a3, b3, c3, e3),
                             shewchuk_incircle_sign(a2, b2, d2, e2),
                             shewchuk_insphere_sign(a3, b3, c3, d3, e3)};
    const double returned[4] = {entry.orient2d(a2, b2, c2), entry.orient3d(a3, b3, c3, e3),
                                entry.incircle(a2, b2, d2, e2), entry.insphere(a3, b3, c3, d3, e3)};
    const int from_table[4] = {sign.orient2d(a2, b2, c2), sign.orient3d(a3, b3, c3, e3),
                               sign.incircle(a2, b2, d2, e2), sign.insphere(a3, b3, c3, d3, e3)};
    for (int p = 0; p < NUM_PREDS; p++) {
      check(returned[p] == static_cast<double>(expected[p]) && from_table[p] == expected[p],
            "the entry of library_sign returns the int of shewchuk_<name>_sign() as a double",
            PRED_NAME[p], cases);
      const bool finite = !std::isnan(height);
      check(finite ? (expected[p] >= -1 && expected[p] <= 1) : expected[p] == SHEWCHUK_SIGN_NOT_FINITE,
            "a sign for finite points, SHEWCHUK_SIGN_NOT_FINITE otherwise", PRED_NAME[p], cases);
    }
    cases++;
  }
  // The cases above do contain every sign.
  const double up[2] = {0, 1}, down[2] = {0, -1}, on[2] = {2, 0};
  check(sign.orient2d(a2, b2, up) == 1 && sign.orient2d(a2, b2, down) == -1 &&
            sign.orient2d(a2, b2, on) == 0,
        "orient2d of library_sign: +1, -1 and 0", "table", 0);
}

// The triangulator with the sign-returning predicates builds what it builds
// with the value-returning ones.
template <int D>
void test_triangulation(const char* family, long count) {
  const std::vector<double> points = make_point_set(family, D, count, 20261203);
  const long n = static_cast<long>(points.size()) / D;
  const std::vector<int> order = delaunay_insertion_order(points.data(), n, D, 7);
  Delaunay<D> by_value(*find_implementation("library"), points.data(), order);
  Delaunay<D, SignImplementation> by_sign(library_sign_implementation(), points.data(), order);
  static_assert(std::is_same_v<typename Delaunay<D>::Value, double> &&
                std::is_same_v<typename Delaunay<D, SignImplementation>::Value, int>);
  const bool both_ran = by_value.run() && by_sign.run();
  check(both_ran, "both triangulations succeed", family, D);
  if (!both_ran) return;

  const DelaunayCounts& a = by_value.counts();
  const DelaunayCounts& b = by_sign.counts();
  bool same_counts = a.vertices == b.vertices && a.duplicates == b.duplicates &&
                     a.walk_steps == b.walk_steps && a.removed == b.removed && a.created == b.created;
  for (int p = 0; p < NUM_PREDS; p++) same_counts = same_counts && a.calls[p] == b.calls[p];
  check(same_counts, "the same calls, steps and simplices", family, D);
  check(a.vertices > D + 1 && a.created > a.vertices, "a triangulation was built", family, D);

  const auto& left = by_value.simplices();
  const auto& right = by_sign.simplices();
  bool same_simplices = left.size() == right.size();
  for (std::size_t s = 0; same_simplices && s < left.size(); s++) {
    for (int k = 0; k <= D; k++) {
      same_simplices = same_simplices && left[s].v[k] == right[s].v[k] && left[s].n[k] == right[s].n[k];
    }
  }
  check(same_simplices, "the same simplices with the same neighbors", family, D);
}

}  // namespace

int main() {
  const long counts[] = {1, 2, 7, 64, 1000, 4096, 32768 + 5};
  for (int p = 0; p < NUM_PREDS; p++) {
    for (const long count : counts) test_loops(static_cast<Pred>(p), count);
  }
  test_library_sign();
  initialize_implementations();
  for (const char* family : {"uniform", "grid", "rotated_grid", "clusters"}) {
    test_triangulation<2>(family, 3000);
    test_triangulation<3>(family, 1500);
  }
  if (g_failures) {
    std::fprintf(stderr, "%d checks failed\n", g_failures);
    return 1;
  }
  std::printf("the loops of the sign-returning interface visit every case once, in call order, "
              "and sort it by its sign; library_sign is shewchuk_<name>_sign(); the triangulator "
              "builds the same triangulation from either form\n");
  return 0;
}
