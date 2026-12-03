// The guard of the first filter at run time, on its own.
//
// src/filter_guard.h ties the constants of the guard to their derivation with
// static_asserts: a floor or a power of D below the derived one does not
// compile. No static_assert evaluates the code that applies the guard at run
// time, holds() and holds_for_squares(), which turn the error bound into a
// limit for the coordinates. A wrong step there compiles, and a test that
// calls the predicates sees it only on an input on which an underflowed
// product is amplified past an error bound: for a limit that is one binade
// too high the suite has no such input (docs/mutation.md).
//
// This test calls the two functions directly and compares what they return
// with what step 2 of Theorem 1 says the guard is (docs/proofs/input-domain.md,
// section 3), stated here on the exponents of the doubles, without the bit
// arithmetic of the header:
//
//   The guard of a predicate is errbound >= 2^floor * D^p, with floor and p
//   from the table of section 3 (restated below). Let errbound be finite and
//   not negative. If errbound >= 2^floor, let q be the integer with
//   2^(floor + q) <= errbound < 2^(floor + q + 1), and j = floor(q / p).
//
//   (1) If errbound < 2^floor, the guard does not hold.
//   (2) If the guard holds, every value it was given is below the limit of
//       the theorem: a coordinate is below 2^(j - 1) in magnitude (holds()),
//       a lifted coordinate is below 2^(2j - 1) (holds_for_squares(); an
//       infinite one passes only if j >= 513). The theorem needs (1) and (2)
//       and nothing else of the two functions.
//   (3) The guard holds if errbound >= 2^floor and every value is below the
//       limit that the header documents: a coordinate below 2^(j - 2) in
//       magnitude for p = 1 and p = 2 (their limit lies between 2^(j - 2)
//       and 2^(j - 1), depending on the fraction of errbound: "the same test
//       or a slightly stricter one"), below 2^(j - 1) for p = 3, a lifted
//       coordinate below 2^(2j - 1). Exactness does not need (3): a guard
//       that refuses more only sends calls that the first filter decides to
//       the exact stages. (3) says that the guard is not stricter than the
//       one that was derived, documented and measured.
//   (4) The verdict on one value does not depend on its position among the
//       values of a call (the others zero).
//
// The error bounds: every exponent from three below the floor to the largest
// of the format, each with four fractions (the limit of holds() for p = 1 and
// p = 2 depends on the fraction), and zero, the smallest subnormal and the
// smallest normal number. The values: the smallest and the largest double of
// the eight binades around the limit, zero, the smallest subnormal number
// and the largest double; for holds() with both signs, for
// holds_for_squares() also +infinity.
//
//   test_filter_guard                      (1) to (4) for the guards of the
//                                          header, and third(q) = floor(q / 3)
//                                          for every q an exponent field can
//                                          give (the header's static_assert,
//                                          at run time)
//   test_filter_guard --expect-violations  NEGATIVE CONTROL: the same checks
//                                          on guards written in this file:
//                                          the guard as step 2 states it,
//                                          which must pass them all, and
//                                          five wrong ones, each of which
//                                          must fail exactly the checks it
//                                          is wrong about. The control does
//                                          not call the header: it is about
//                                          the checks, and passes whatever
//                                          the header is.
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>

#include "check.h"
#include "filter_guard.h"

using namespace shewchuk_test;
namespace guard = shewchuk::detail::guard;

namespace {

// The table of section 3 of the proof: the guard is errbound >= 2^floor * D^power.
struct Stated {
  int floor, power;
};
const Stated STATED_ORIENT3D = {-853, 1}, STATED_INCIRCLE = {-852, 2}, STATED_INSPHERE = {-683, 3};

// One function of the header with one of its guards.
struct Row {
  const char* what;
  Stated stated;
  guard::Guard header;  // the guard as src/filter_guard.h has it
  bool squares;         // holds_for_squares(), not holds()
  int arguments;        // the number of values the library hands over
};
const Row ROWS[] = {
    // orient3d: the z coordinates of the four points.
    {"holds(orient3d_guard)", STATED_ORIENT3D, guard::orient3d_guard, false, 4},
    // incircle: the eight coordinates.
    {"holds(incircle_guard)", STATED_INCIRCLE, guard::incircle_guard, false, 8},
    // insphere: the four lifted coordinates, or their sum.
    {"holds_for_squares(insphere_guard)", STATED_INSPHERE, guard::insphere_guard, true, 4},
    // The branch of holds() for p = 3, which step 2 of the theorem describes
    // and the library does not use.
    {"holds(insphere_guard), not called by the library", STATED_INSPHERE, guard::insphere_guard,
     false, 4},
};

// What is tested: the guard of the header, or (the negative control) a guard
// written here, stated_guard(): the guard as step 2 states it, with one
// thing made wrong.
struct Subject {
  const char* what;
  bool header;       // holds() and holds_for_squares() of src/filter_guard.h
  int floor_shift;   // stated_guard(): added to the floor
  int power_shift;   // ... added to the power of D, where that leaves at least 1
  double scale;      // ... every value is multiplied by it before it is compared
  bool expected[3];  // the checks (1), (2), (3) that the subject must fail
};
const Subject HEADER = {"src/filter_guard.h", true, 0, 0, 1.0, {false, false, false}};
const Subject CONTROLS[] = {
    {"the guard as step 2 states it", false, 0, 0, 1.0, {false, false, false}},
    {"its floor one binary order of magnitude lower", false, -1, 0, 1.0, {true, true, false}},
    {"its floor one binary order of magnitude higher", false, +1, 0, 1.0, {false, false, true}},
    {"its power of D one lower (incircle: D, insphere: D^2)", false, 0, -1, 1.0,
     {false, true, false}},
    {"every value halved before it is compared (a limit one binade too high)", false, 0, 0, 0.5,
     {false, true, false}},
    {"every value doubled before it is compared (a limit one binade too low)", false, 0, 0, 2.0,
     {false, false, true}},
};

// floor(log2 |x|) of a finite x that is not zero, subnormal or not. Zero is
// below every power of two; an infinity counts as 2^1024.
int exponent_of(double x) {
  if (x == 0.0) return INT_MIN;
  if (std::isinf(x)) return 1024;
  return std::ilogb(x);
}

// The subject of the negative control: the guard as step 2 of the theorem
// states it, for one value, with what the control makes wrong. (The values
// beside it in a call are zero, and zero is below every limit.)
bool stated_guard(const Subject& subject, const Row& row, double errbound, double value) {
  const int floor = row.stated.floor + subject.floor_shift;
  const int shifted = row.stated.power + subject.power_shift;
  const int power = shifted >= 1 ? shifted : row.stated.power;
  const int e = exponent_of(errbound);
  if (e < floor) return false;
  const int j = (e - floor) / power;
  return exponent_of(value * subject.scale) < (row.squares ? 2 * j - 1 : j - 1);
}

// The guard of `subject` for one row: `value` at `position` among the values
// of a call with `count` values, the others zero.
bool verdict(const Subject& subject, const Row& row, double errbound, double value, int count,
             int position) {
  if (!subject.header) return stated_guard(subject, row, errbound, value);
  const guard::Guard g = row.header;
  double v[8] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
  v[position] = value;
  if (row.squares) {
    return count == 1 ? guard::holds_for_squares(g, errbound, v[0])
                      : guard::holds_for_squares(g, errbound, v[0], v[1], v[2], v[3]);
  }
  using guard::bits_of;
  if (count == 1) return guard::holds(g, errbound, bits_of(v[0]));
  if (count == 4) {
    return guard::holds(g, errbound, bits_of(v[0]), bits_of(v[1]), bits_of(v[2]), bits_of(v[3]));
  }
  return guard::holds(g, errbound, bits_of(v[0]), bits_of(v[1]), bits_of(v[2]), bits_of(v[3]),
                      bits_of(v[4]), bits_of(v[5]), bits_of(v[6]), bits_of(v[7]));
}

struct Counts {
  long evaluations = 0;
  long failed[4] = {0, 0, 0, 0};  // the checks (1) to (4)
  double first[4][2] = {};        // the first error bound and value of each
  void fail(int check, double errbound, double value) {
    if (failed[check]++ == 0) first[check][0] = errbound, first[check][1] = value;
  }
};

// The checks (1) to (4) for one row, one error bound and one value.
void check_one(const Subject& subject, const Row& row, double errbound, double value,
               Counts& counts) {
  const bool holds = verdict(subject, row, errbound, value, 1, 0);
  counts.evaluations++;
  const int e = exponent_of(errbound);
  if (e < row.stated.floor) {
    if (holds) counts.fail(0, errbound, value);
  } else {
    const int j = (e - row.stated.floor) / row.stated.power;
    const int x = exponent_of(value);
    // |value| < 2^k is: x < k.
    const int theorem = row.squares ? 2 * j - 1 : j - 1;
    const int documented = row.squares || row.stated.power == 3 ? theorem : j - 2;
    if (holds && x >= theorem) counts.fail(1, errbound, value);
    if (!holds && x < documented && !std::isinf(value)) counts.fail(2, errbound, value);
  }
  for (int position = 0; position < row.arguments; position++) {
    counts.evaluations++;
    if (verdict(subject, row, errbound, value, row.arguments, position) != holds) {
      counts.fail(3, errbound, value);
    }
  }
}

Counts check_row(const Subject& subject, const Row& row) {
  Counts counts;
  const double infinity = std::numeric_limits<double>::infinity();
  const double smallest = std::numeric_limits<double>::denorm_min();
  const double fractions[4] = {1.0, 1.0 + DBL_EPSILON, 1.5, 2.0 - DBL_EPSILON};
  auto check_errbound = [&](double errbound, int limit) {
    // The eight binades around 2^limit.
    for (int binade = limit - 4; binade <= limit + 3; binade++) {
      if (binade < -1074 || binade > 1023) continue;
      const double lowest = std::ldexp(1.0, binade);
      const double highest = std::nextafter(std::ldexp(1.0, binade + 1), 0.0);
      for (const double value : {lowest, highest}) {
        check_one(subject, row, errbound, value, counts);
        if (!row.squares) check_one(subject, row, errbound, -value, counts);
      }
    }
    for (const double value : {0.0, smallest, DBL_MAX}) {
      check_one(subject, row, errbound, value, counts);
      if (!row.squares) check_one(subject, row, errbound, -value, counts);
    }
    if (row.squares) check_one(subject, row, errbound, infinity, counts);
  };
  for (int q = -3; row.stated.floor + q <= 1023; q++) {
    const int j = q < 0 ? 0 : q / row.stated.power;
    for (const double fraction : fractions) {
      check_errbound(std::ldexp(fraction, row.stated.floor + q), row.squares ? 2 * j - 1 : j - 1);
    }
  }
  for (const double errbound : {0.0, smallest, DBL_MIN}) check_errbound(errbound, -1);
  return counts;
}

const char* const CHECK_NAMES[4] = {
    "hold below the floor",
    "hold with a value at or beyond the limit of the theorem",
    "refuse values below the documented limit",
    "depend on the position of the value",
};

void print_counts(const Counts& counts) {
  for (int check = 0; check < 4; check++) {
    std::printf("    %ld %s", counts.failed[check], CHECK_NAMES[check]);
    if (counts.failed[check]) {
      std::printf(" (the first: errbound %a, value %a)", counts.first[check][0],
                  counts.first[check][1]);
    }
    std::printf("\n");
  }
}

int check_header() {
  std::printf("The guard of the first filter at run time, against step 2 of Theorem 1:\n");
  long evaluations = 0;
  for (const Row& row : ROWS) {
    const Counts counts = check_row(HEADER, row);
    evaluations += counts.evaluations;
    std::printf("  %s: %ld evaluations\n", row.what, counts.evaluations);
    print_counts(counts);
    CHECK(counts.evaluations > 100000);
    CHECK(counts.failed[0] == 0);
    CHECK(counts.failed[1] == 0);
    CHECK(counts.failed[2] == 0);
    CHECK(counts.failed[3] == 0);
  }
  // floor(q / 3) without a division: the static_assert of the header, here
  // at run time.
  long third_wrong = 0;
  for (guard::bits64 q = 0; q < 4096; q++) third_wrong += guard::third(q) != q / 3;
  std::printf("  third(q): %ld of 4096 values are not floor(q / 3)\n", third_wrong);
  CHECK(third_wrong == 0);
  std::printf("%ld evaluations of the guard\n", evaluations);
  return finish("the guard holds only where Theorem 1 needs it to, and wherever the header says");
}

int check_stated_guards() {
  std::printf("NEGATIVE CONTROL: the checks on guards written in the test, the guard as step 2 "
              "of Theorem 1 states it\nand five wrong ones. The header is not called.\n");
  for (const Subject& subject : CONTROLS) {
    Counts sum;
    for (const Row& row : ROWS) {
      const Counts counts = check_row(subject, row);
      sum.evaluations += counts.evaluations;
      for (int check = 0; check < 4; check++) {
        if (counts.failed[check] && !sum.failed[check]) {
          sum.first[check][0] = counts.first[check][0];
          sum.first[check][1] = counts.first[check][1];
        }
        sum.failed[check] += counts.failed[check];
      }
    }
    bool as_expected = sum.failed[3] == 0;
    for (int check = 0; check < 3; check++) {
      as_expected = as_expected && (sum.failed[check] != 0) == subject.expected[check];
    }
    const bool wrong = subject.expected[0] || subject.expected[1] || subject.expected[2];
    std::printf("  %s: %ld evaluations; %s\n", subject.what, sum.evaluations,
                !as_expected ? "NOT AS EXPECTED"
                : wrong      ? "caught, by the checks it must fail and by no other"
                             : "passes every check");
    print_counts(sum);
    CHECK(as_expected);
  }
  if (failure_count() == 0) {
    std::printf("PASS (negative control): the stated guard passes, and every wrong guard fails "
                "the checks it is wrong about and no other\n");
    return 0;
  }
  std::printf("FAIL (negative control): %d of the guards are not judged as expected\n",
              failure_count());
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 1) return check_header();
  if (argc == 2 && std::strcmp(argv[1], "--expect-violations") == 0) return check_stated_guards();
  std::fprintf(stderr, "usage: %s [--expect-violations]\n", argv[0]);
  return 2;
}
