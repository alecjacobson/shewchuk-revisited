// The summation order of the stage-B estimate of orient2d.
//
// Stage B of orient2d computes the expansion B = B0 + B1 + B2 + B3, the
// exact value of detleft - detright with the tails of the two products, and
// returns its estimate: the components added from the least to the most
// significant, ((B0 + B1) + B2) + B3, as estimate() of the 1996 code does.
// Mutation testing found that the other order, ((B3 + B2) + B1) + B0, passes
// every test of the suite, the recorded value hashes included.
//
// WHY THE SHIPPED LIBRARY CANNOT SHOW THE DIFFERENCE. This test started as a
// search for inputs on which the two orders round differently, and found
// that orient2d has none. Stage B runs only on calls its first test did not
// decide, that is, when the two rounded products cancel almost completely:
// |detleft - detright| < (3 eps + 16 eps^2) (|detleft| + |detright|), less
// than six units in the last place of a product. For such products B has at
// most TWO nonzero components, and the sum of two doubles does not depend on
// the order:
//   * B2, the rounding error of the last addition of Two_Two_Diff, is zero:
//     that addition subtracts two doubles within a factor of two of each
//     other, which is exact;
//   * B0 is the rounding error of detlefttail - detrighttail. That
//     difference fits in 53 bits, and B0 is zero, except when the products
//     straddle a power of two in one particular way (an instance is
//     constructed below); and there B1 is zero.
// This is an argument, not a proof in docs/proofs/. What supports it:
//   * the claim "the first test does not certify => at most two nonzero
//     components" checked EXHAUSTIVELY in toy floating-point formats with 5
//     and 6 significand bits, over every pair of products (here; with 7 and
//     8 bits once by hand, 1.4e9 cases, no exception). With 4 bits it is
//     false: the constant 3 eps + 16 eps^2 is then a quarter, not "almost
//     complete cancellation";
//   * the same claim on the near-degenerate 53-bit cases generated below,
//     and on the constructed instance with a nonzero B0.
// So for the shipped library the mutant is an equivalent one: no input can
// tell the two orders apart through the public functions, which is why no
// corpus could. It is still a different sequence of operations from the 1996
// code's, and what the ledger claims is the same operations in the same
// order.
//
// WHERE THE ORDER IS VISIBLE: stage B on a call its first test would have
// decided. Products that do not cancel leave three or four nonzero
// components, and on a good share of such inputs the two orders give
// different doubles (in the toy formats, about one in twelve). The
// force-stage switch of the test-only build lets stage B see them
// (shewchuk_hooked_orient2d_pass_on, src/test_hooks.h), and the 1996
// function orient2dadapt(), called directly on the same input, is the
// reference: the two must return the same double, bit for bit. The test
// requires many inputs on which the other order would have returned a
// different double (computed here, from an expansion that is first checked
// against the exact determinant), so it fails if the order is changed.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "check.h"
#include "exact_determinant.h"
#include "generators.h"
#include "hooked_filters.h"
#include "implementations.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"

using namespace shewchuk_test;

extern "C" {
// The 1996 orient2dadapt(): pristine, and in the stage-recording copy.
double shewchuk_ref_orient2dadapt(double* pa, double* pb, double* pc, double detsum);
double shewchuk_staged_orient2dadapt(double* pa, double* pb, double* pc, double detsum);
extern int shewchuk_staged_last_stage;
}

namespace {

// ccwerrboundA (tests/test_constants.cpp checks the library's constants).
const double CCW_ERRBOUND_A = 0x1.8000000000004p-52;

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// ---------------------------------------------------------------------------
// The expansion B, computed here: the error-free transformations as they are
// in the literature (Knuth's two-sum, the product tail from a fused
// multiply-add), not the library's code.
// ---------------------------------------------------------------------------
void two_sum(double a, double b, double& x, double& y) {
  x = a + b;
  const double b_virtual = x - a, a_virtual = x - b_virtual;
  y = (a - a_virtual) + (b - b_virtual);
}
void two_diff(double a, double b, double& x, double& y) {
  x = a - b;
  const double b_virtual = a - x, a_virtual = x + b_virtual;
  y = (a - a_virtual) + (b_virtual - b);
}
// (a1 + a0) - (b1 + b0) as the four components that Two_Two_Diff produces.
void two_two_diff(double a1, double a0, double b1, double b0, double B[4]) {
  double i, j, zero;
  two_diff(a0, b0, i, B[0]);
  two_sum(a1, i, j, zero);
  two_diff(zero, b1, i, B[1]);
  two_sum(j, i, B[3], B[2]);
}

struct StageB {
  double acx, acy, bcx, bcy;  // the rounded differences
  double detleft, detright, detsum;
  bool first_test_certifies;
  double B[4];
  int nonzero;             // number of nonzero components of B
  double forward, reverse;  // the estimate in the 1996 order, and in the other
  bool expansion_is_exact;  // B sums to the determinant of the rounded differences
};

StageB stage_b_of(const double* c) {
  StageB s;
  s.acx = c[0] - c[4];
  s.bcx = c[2] - c[4];
  s.acy = c[1] - c[5];
  s.bcy = c[3] - c[5];
  s.detleft = s.acx * s.bcy;
  s.detright = s.acy * s.bcx;
  s.detsum = std::fabs(s.detleft) + std::fabs(s.detright);
  s.first_test_certifies = std::fabs(s.detleft - s.detright) >= CCW_ERRBOUND_A * s.detsum;
  const double left_tail = std::fma(s.acx, s.bcy, -s.detleft);
  const double right_tail = std::fma(s.acy, s.bcx, -s.detright);
  two_two_diff(s.detleft, left_tail, s.detright, right_tail, s.B);
  s.nonzero = 0;
  for (const double component : s.B) s.nonzero += component != 0.0;
  s.forward = ((s.B[0] + s.B[1]) + s.B[2]) + s.B[3];
  s.reverse = ((s.B[3] + s.B[2]) + s.B[1]) + s.B[0];

  // B0 + B1 + B2 + B3, exactly, against the exact determinant of the rounded
  // differences (the oracle's big integers).
  const double differences[6] = {s.acx, s.acy, s.bcx, s.bcy, 0.0, 0.0};
  const ExactNumber determinant = exact_determinant(ORIENT2D, differences);
  int unit = determinant.mantissa.sign() != 0 ? determinant.exponent : 0;
  ExactNumber parts[4];
  for (int i = 0; i < 4; i++) {
    parts[i] = exact_of(s.B[i]);
    if (parts[i].mantissa.sign() != 0 && parts[i].exponent < unit) unit = parts[i].exponent;
  }
  BigInt sum;
  for (int i = 0; i < 4; i++) sum = sum + in_units_of(parts[i], unit);
  s.expansion_is_exact = sum == in_units_of(determinant, unit);
  return s;
}

// ---------------------------------------------------------------------------
// Toy floating-point formats: p significand bits, round to nearest, ties to
// even, any exponent. A toy number is held in a double, and a toy operation
// is the double operation, which is exact for the operands used here (no
// exact result needs more than 53 bits), followed by rounding to p bits.
// ---------------------------------------------------------------------------
struct Toy {
  int p;
  double round(double x) const {
    if (x == 0.0) return 0.0;
    int e;
    const double m = std::frexp(x, &e);
    return std::ldexp(std::nearbyint(std::ldexp(m, p)), e - p);
  }
  double add(double a, double b) const { return round(a + b); }
  double sub(double a, double b) const { return round(a - b); }
  double mul(double a, double b) const { return round(a * b); }
  void two_sum(double a, double b, double& x, double& y) const {
    x = add(a, b);
    const double b_virtual = sub(x, a), a_virtual = sub(x, b_virtual);
    y = add(sub(a, a_virtual), sub(b, b_virtual));
  }
  void two_diff(double a, double b, double& x, double& y) const {
    x = sub(a, b);
    const double b_virtual = sub(a, x), a_virtual = add(x, b_virtual);
    y = add(sub(a, a_virtual), sub(b_virtual, b));
  }
};

struct ToyCounts {
  long cases = 0, reach_stage_b = 0, more_than_two = 0, orders_differ = 0;
  long certified = 0, certified_orders_differ = 0, inexact = 0;
};

// Every pair of products A * B and C * D * 2^k of p-bit significands whose
// magnitudes can be within a factor of four of each other.
ToyCounts toy_exhaustive(int p) {
  const Toy toy = {p};
  const double epsilon = std::ldexp(1.0, -p);
  const double errbound_constant = toy.mul(toy.add(3.0, toy.mul(16.0, epsilon)), epsilon);
  const long low = 1L << (p - 1), high = 1L << p;
  ToyCounts counts;
  for (int k = -2; k <= 2; k++) {
    for (long A = low; A < high; A++) {
      for (long B = low; B < high; B++) {
        const double a = static_cast<double>(A), b = static_cast<double>(B);
        const double detleft = toy.mul(a, b), left_tail = a * b - detleft;
        for (long C = low; C < high; C++) {
          const double c = std::ldexp(static_cast<double>(C), k);
          for (long D = low; D < high; D++) {
            const double d = static_cast<double>(D);
            const double detright = toy.mul(c, d), right_tail = c * d - detright;
            double i, j, zero, x[4];
            toy.two_diff(left_tail, right_tail, i, x[0]);
            toy.two_sum(detleft, i, j, zero);
            toy.two_diff(zero, detright, i, x[1]);
            toy.two_sum(j, i, x[3], x[2]);
            counts.cases++;
            if (((x[0] + x[1]) + x[2]) + x[3] != a * b - c * d) counts.inexact++;
            const double forward = toy.add(toy.add(toy.add(x[0], x[1]), x[2]), x[3]);
            const double reverse = toy.add(toy.add(toy.add(x[3], x[2]), x[1]), x[0]);
            const double det = toy.sub(detleft, detright);
            const double detsum = toy.add(detleft, detright);
            if (std::fabs(det) >= toy.mul(errbound_constant, detsum)) {
              counts.certified++;
              if (forward != reverse) counts.certified_orders_differ++;
              continue;
            }
            counts.reach_stage_b++;
            int nonzero = 0;
            for (const double component : x) nonzero += component != 0.0;
            if (nonzero > 2) counts.more_than_two++;
            if (forward != reverse) counts.orders_differ++;
          }
        }
      }
    }
  }
  return counts;
}

// x moved by n units in its last place (x is normal and stays so).
double step(double x, int n) {
  std::int64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  bits += n;
  std::memcpy(&x, &bits, sizeof x);
  return x;
}

double* unconst(const double* p) { return const_cast<double*>(p); }

}  // namespace

int main() {
  initialize_implementations();
  const Implementation& reference = reference_implementation();
  const char* const library_names[] = {"library", "library_hooked", "library_portable",
                                       "library_expansion_only"};

  // --- 1. Stage B on every kind of call: the order is visible
  //
  // Random points: the two products do not cancel, so the first test would
  // decide. It is made to pass the call on, and stages B, Bx and C decide as
  // they do in the shipped flow.
  long forced = 0, forced_differences = 0, inexact_expansions = 0;
  long order_matters = 0, order_matters_by_stage[NUM_LIBRARY_STAGES] = {};
  long order_matters_not_forward = 0, behind_stage_c = 0;
  Rng rng(0x5e17ab1e0b5e55edull);
  for (int n = 0; n < 60000; n++) {
    double c[6];
    // A third of the cases around the origin (exact differences, so that Bx
    // sees them too), the others with pc anywhere (rounded differences).
    const bool at_origin = n % 3 == 0;
    for (int i = 0; i < 6; i++) {
      const int exponent = rng.range(-8, 8);
      c[i] = i >= 4 && at_origin ? 0.0 : rng.with_exponent(exponent);
    }
    const StageB s = stage_b_of(c);
    if (!s.expansion_is_exact) inexact_expansions++;
    forced++;

    const double expected = shewchuk_ref_orient2dadapt(unconst(c), unconst(c + 2), unconst(c + 4),
                                                       s.detsum);
    shewchuk_staged_last_stage = -1;
    const double staged = shewchuk_staged_orient2dadapt(unconst(c), unconst(c + 2),
                                                        unconst(c + 4), s.detsum);
    const int expected_stage = shewchuk_staged_last_stage;
    const HookedCall call = hooked_call(ORIENT2D, c, 1 << STAGE_A);

    bool same = same_bits(expected, staged);
    if (call.stage == STAGE_B || call.stage == STAGE_BX || call.stage == STAGE_C) {
      // A stage of 1996: the same stage, the same double.
      same = same && call.stage == expected_stage && same_bits(call.value, expected);
    } else {
      // Behind stage C the library asks its integer stage, which knows only
      // the sign.
      behind_stage_c++;
      same = same && expected_stage == STAGE_D && (call.stage == STAGE_I || call.stage == STAGE_D) &&
             sign_of(call.value) == sign_of(expected);
    }
    // The estimate that stage B recorded is the 1996 order's.
    same = same && call.saw(STAGE_B) && same_bits(call.estimate[STAGE_B], s.forward);
    if (!same) {
      if (forced_differences++ < 5) {
        std::printf("DIFFERENCE: 1996 orient2dadapt() returns %a (stage %d), the library %a "
                    "(stage %d), stage B's estimate %a, B0 + B1 + B2 + B3 in order %a, input:",
                    expected, expected_stage, call.value, call.stage, call.estimate[STAGE_B],
                    s.forward);
        print_case(ORIENT2D, c);
      }
    }
    if (!same_bits(s.forward, s.reverse)) {
      order_matters++;
      if (call.stage >= 0 && call.stage < NUM_LIBRARY_STAGES) order_matters_by_stage[call.stage]++;
      // What the 1996 code returns here is the forward sum, and the other
      // order would not have returned it.
      if (expected_stage != STAGE_B || !same_bits(expected, s.forward)) order_matters_not_forward++;
    }
  }
  std::printf("Stage B forced onto %ld random calls (%ld of them end behind stage C): on %ld the "
              "other summation order\ngives a different estimate (decided by stage B: %ld, Bx: "
              "%ld, C: %ld); differences from the 1996\norient2dadapt(): %ld\n",
              forced, behind_stage_c, order_matters, order_matters_by_stage[STAGE_B],
              order_matters_by_stage[STAGE_BX], order_matters_by_stage[STAGE_C],
              forced_differences);
  CHECK(forced_differences == 0);
  CHECK(inexact_expansions == 0);
  CHECK(order_matters >= 1000);
  CHECK(order_matters_by_stage[STAGE_B] == order_matters);
  CHECK(order_matters_not_forward == 0);

  // --- 2. The calls that reach stage B in the shipped flow: at most two
  // nonzero components
  //
  // Points around the origin with ax * by and ay * bx within a few units in
  // the last place of each other, at a random magnitude or right at a power
  // of two; and the instance with a nonzero B0, in its two arrangements and
  // at several scales.
  long natural = 0, natural_certified = 0, more_than_two = 0, natural_order_matters = 0;
  long b0_nonzero = 0, library_differences = 0, constructed_without_b0 = 0;
  auto natural_case = [&](const double* c, bool constructed) {
    const StageB s = stage_b_of(c);
    if (!s.expansion_is_exact) inexact_expansions++;
    if (s.first_test_certifies) {
      natural_certified++;
      return;
    }
    natural++;
    if (s.nonzero > 2) more_than_two++;
    if (!same_bits(s.forward, s.reverse)) natural_order_matters++;
    if (s.B[0] != 0.0) {
      b0_nonzero++;
    } else if (constructed) {
      constructed_without_b0++;
    }
    // Through the public functions: every build of the library returns what
    // the 1996 code returns (the differences are exact, so stage B or Bx
    // decides, with the estimate).
    const double expected = reference.call(ORIENT2D, c);
    if (!same_bits(expected, s.forward)) library_differences++;
    for (const char* name : library_names) {
      if (!same_bits(find_implementation(name)->call(ORIENT2D, c), expected)) {
        library_differences++;
      }
    }
  };
  for (int n = 0; n < 200000; n++) {
    const int e1 = rng.range(-8, 8), e2 = rng.range(-8, 8);
    const double ax = rng.with_exponent(e1), ay = rng.with_exponent(e2);
    const int e3 = rng.range(-8, 8);
    const double target = n % 2 == 0 ? std::ldexp(1.0, e3) : rng.with_exponent(e3);
    const int n1 = rng.range(-3, 3), n2 = rng.range(-3, 3);
    const double by = step(target / ax, n1), bx = step(target / ay, n2);
    const double c[6] = {ax, ay, bx, by, 0.0, 0.0};
    natural_case(c, false);
  }
  // 2^52 (2^53 + 3) = (4 * 1801439850948199) * (5 * 2^50): a product one
  // and a half units in the last place above a power of two, whose tail is
  // exactly half a unit; (2^53 - 1)^2 is just below the same power of two.
  // Their tails differ by a number of 54 bits.
  const double above[2] = {0x1.999999999999cp+0, 2.5};
  const double below = 0x1.fffffffffffffp+0;
  long constructed = 0;
  for (int scale = -40; scale <= 40; scale += 8) {
    for (int arrangement = 0; arrangement < 4; arrangement++) {
      const double u = std::ldexp(above[0], scale), v = std::ldexp(above[1], -scale / 2);
      const double w = std::ldexp(below, scale / 4), z = std::ldexp(below, scale - scale / 2 - scale / 4);
      const double sign = arrangement & 2 ? -1.0 : 1.0;
      // detleft = ax * by, detright = ay * bx.
      const double left_first[6] = {sign * u, w, z, sign * v, 0.0, 0.0};
      const double right_first[6] = {w, sign * u, sign * v, z, 0.0, 0.0};
      natural_case(arrangement & 1 ? right_first : left_first, true);
      constructed++;
    }
  }
  std::printf("Calls that reach stage B in the shipped flow: %ld (and %ld that the first test "
              "decides); more than two\nnonzero components: %ld; the two orders differ: %ld; "
              "B0 nonzero: %ld (constructed: %ld); differences from\nthe 1996 orient2d() in a "
              "build of the library: %ld\n",
              natural, natural_certified, more_than_two, natural_order_matters, b0_nonzero,
              constructed, library_differences);
  CHECK(inexact_expansions == 0);
  CHECK(natural >= 100000);
  CHECK(more_than_two == 0);
  CHECK(natural_order_matters == 0);
  CHECK(library_differences == 0);
  // The constructed instance does what it was constructed for.
  CHECK(natural_certified < natural);
  CHECK(constructed_without_b0 == 0 && b0_nonzero >= constructed);

  // --- 3. The same claim, exhaustively, in toy formats
  for (int p = 5; p <= 6; p++) {
    const ToyCounts toy = toy_exhaustive(p);
    std::printf("Toy format with %d significand bits, all %ld pairs of products: the first test "
                "does not certify %ld\n(more than two nonzero components: %ld, the two orders "
                "differ: %ld); it certifies %ld (the two orders\ndiffer: %ld)\n",
                p, toy.cases, toy.reach_stage_b, toy.more_than_two, toy.orders_differ,
                toy.certified, toy.certified_orders_differ);
    CHECK(toy.inexact == 0);
    CHECK(toy.reach_stage_b > 10000);
    CHECK(toy.more_than_two == 0);
    CHECK(toy.orders_differ == 0);
    // The toy arithmetic does see the order where it matters.
    CHECK(toy.certified_orders_differ > 10000);
  }
  return finish("orient2d: the estimate of stage B is the 1996 code's, bit for bit, where the "
                "summation order matters");
}
