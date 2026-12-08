// Stage D of orient2d: the operands and the results of its three sums, on
// every evaluation, against the proof of its sign.
//
//   test_orient2d_stage_d [quick|deep]
//   test_orient2d_stage_d --search CASES SEED
//                              no checks: the search that printed the inputs
//                              of NOT_STRONGLY, below
//
// Stage D returns the last component of
//     D = ((B + u) + u') + u'',
// three sums by fast_expansion_sum_zeroelim() whose operands B, u, u' and u''
// are each the four components of a Two_Two_Diff. It is the one place where
// the library reads a sign off an expansion, and the sign is the
// determinant's if D is nonoverlapping and in order of increasing magnitude.
// The paper has that from its Theorem 13, which does not hold as printed
// (the sum of two strongly nonoverlapping expansions is not always strongly
// nonoverlapping). docs/proofs/fast-expansion-sum.md proves it another way,
// and the test-only build keeps the seven expansions of the stage
// (src/test_hooks.h), so that the statements of that page about the stage
// (its Theorems A and B, its Lemmas D and H, and its section 7) are checked
// here on every evaluation, without rounding. (Not checked here: Lemma R
// and the bound that the three cases of the proof of Lemma H have in common,
// which tests/test_expansion_sum_toy.cpp checks in its formats; and Lemma
// E(b) and the separate bounds of those three cases, which no test of the
// tree checks.)
//
//   (R1)  the record: all seven expansions are kept, B and the three u have
//         four components, C1, C2 and D have at least one and at most 8, 12
//         and 16, which are the capacities of their arrays, and the record
//         of the lengths against the capacities (which the two expansion
//         routines make for every array they fill) says the same; every
//         component is finite, and C1, C2 and D have no zero among theirs
//         unless they are the one component zero;
//   (R2)  the operands: the nonzero components of B, u, u' and u'' are in
//         order of increasing magnitude and NONADJACENT (section 6 of the
//         page);
//   (R3)  the results: C1, C2 and D are in order of increasing magnitude,
//         nonoverlapping, and of the shape (S) of the page: of two adjacent
//         components the smaller is a power of two that is not adjacent to
//         the component below it (the theorem);
//   (R4)  the values: C1 = B + u, C2 = C1 + u' and D = C2 + u'' exactly, B is
//         the determinant of the rounded differences, and D is the
//         determinant;
//   (R5)  the algorithm: each of the three results is, component for
//         component, what the algorithm of the page gives for its operands
//         (the nonzero components of both in order of nondecreasing
//         magnitude, a running sum, the roundoff of each addition), with the
//         roundoff of every addition verified in exact arithmetic; and at
//         every addition the lemma of the page holds: the roundoff is at
//         most half the lowest set bit of every component that is still to
//         be added;
//   (R6)  the sign: the stage returns the last component of D, bit for bit,
//         and its sign is the oracle's.
//
// A failure of (R1) or (R4) says that the routines do not compute what the
// page says they compute; of (R2), (R3) or (R5), that the proof is wrong for
// an input, which would be a finding about the page and, if it is (R3) for
// D, possibly a wrong sign.
//
// An evaluation whose record fails (R1) is examined no further for (R2) to
// (R5), which read the record. The sign of what the stage returned needs no
// record: that half of (R6) is asked of every evaluation, so that "(R6) 0"
// is a statement about all of them.
//
// Counted and not required to be any number: how many C1, C2 and D are not
// nonadjacent, and how many of those are not strongly nonoverlapping. The
// test REQUIRES THAT THERE ARE SOME: an operand of the second or of the
// third sum that is not strongly nonoverlapping is outside the hypothesis of
// Theorem 13, and with it the statement that the paper's proof does not
// reach this stage is pinned. The corpus and the family have them (a C1 of
// that kind is rare: one in each in the quick tier), and the test has
// inputs that a search found for each of the three (NOT_STRONGLY).
//
// THE INPUTS. Every case of orient2d of the corpus; a family of its own,
// near-degenerate cases whose three points are spread over up to 60 binades
// (on the corpus most cases have difference tails that are zero or few
// bits, and the sums then have little to do); the inputs of NOT_STRONGLY;
// and a second family for the sign, two equal points and a third that is
// many binades away from them (EQUAL_POINTS and two_equal_points(), below):
// the determinant is zero, and the stage returns a zero only if its sums
// cancel expansions of several components exactly. That is where a sum that
// takes its components in another order than that of their magnitudes shows
// in the SIGN: on the other inputs such a routine returns the right sign
// from expansions that are out of order, and (R3) and (R5) alone see it.
// All are inside the floating-point domain, where the library runs the
// stage; here it is called on its own, as the sole decider, on every one.
//
// THE THEOREM ITSELF, BEYOND WHAT THE STAGE GIVES IT. In stage D the right
// operand of every sum is nonadjacent, and the proof has the least room
// where BOTH operands have adjacent components. So the library's
// fast_expansion_sum_zeroelim() is also called on pairs of expansions of
// the shape (S) that are made for that: up to eight components each, many
// of them 53 ones or a power of two directly below the next, the two
// operands at nearly the same bit positions, often of one sign. (R3), (R4)
// and (R5) are required of every such sum.
//
// THE CONTROLS, in every run: the checks of the shapes on expansions written
// by hand that fail each of them; and the library's own
// fast_expansion_sum_zeroelim() on operands outside the hypothesis of the
// theorem, a run of 54 adjacent powers of two below a component of 53 ones,
// added to itself: its result overlaps, (R3) and (R5) both say so, and (R4)
// does not (the value is exact whatever the shape). And two instances that
// are fixed here: the smallest one against Theorem 13, and one against the
// paper's Corollary 22, its statement about the other routine
// (scale_expansion_zeroelim(), which stage D does not call): the scaling of
// a strongly nonoverlapping expansion that is not strongly nonoverlapping.
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "check.h"
#include "corpus.h"
#include "exact_determinant.h"
#include "generators.h"
#include "hooked_filters.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

using namespace shewchuk_test;

namespace {

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// ---------------------------------------------------------------------------
// Exact numbers (exact_determinant.h): a few operations more
// ---------------------------------------------------------------------------
// The sign of a - b.
int compare(const ExactNumber& a, const ExactNumber& b) {
  if (a.mantissa.sign() == 0) return -b.mantissa.sign();
  if (b.mantissa.sign() == 0) return a.mantissa.sign();
  const int unit = a.exponent < b.exponent ? a.exponent : b.exponent;
  return (in_units_of(a, unit) - in_units_of(b, unit)).sign();
}
ExactNumber plus(const ExactNumber& a, const ExactNumber& b) {
  if (a.mantissa.sign() == 0) return b;
  if (b.mantissa.sign() == 0) return a;
  const int unit = a.exponent < b.exponent ? a.exponent : b.exponent;
  return {in_units_of(a, unit) + in_units_of(b, unit), unit};
}
// The sum of the components, exactly.
ExactNumber exact_sum(const double* e, int length) {
  ExactNumber sum;
  for (int i = 0; i < length; i++) sum = plus(sum, exact_of(e[i]));
  return sum;
}

// ---------------------------------------------------------------------------
// The shape of an expansion
// ---------------------------------------------------------------------------
// The exponent of the highest and of the lowest set bit of a nonzero double.
int top_of(double x) { return std::ilogb(x); }
int low_of(double x) {
  std::int64_t mantissa;
  int exponent;
  decompose(x, &mantissa, &exponent);
  if (mantissa < 0) mantissa = -mantissa;
  while ((mantissa & 1) == 0) {
    mantissa >>= 1;
    exponent++;
  }
  return exponent;
}
bool power_of_two(double x) { return top_of(x) == low_of(x); }

// Of the components e[0 .. length), in the order of the array. Each property
// implies the one above it. A component that is zero or not finite has no
// place in an expansion: then none of them holds.
struct Shape {
  bool ordered = true;       // each component lies below the lowest set bit of the next
  bool shape_s = true;       // (S)
  bool strongly = true;      // strongly nonoverlapping, as the paper defines it
  bool nonadjacent = true;
};
Shape shape_of(const double* e, int length) {
  Shape shape;
  for (int i = 0; i < length; i++) {
    if (e[i] == 0.0 || !std::isfinite(e[i])) return Shape{false, false, false, false};
  }
  bool previous_pair_adjacent = false;
  for (int i = 1; i < length; i++) {
    const int top = top_of(e[i - 1]), low = low_of(e[i]);
    if (low <= top) return Shape{false, false, false, false};
    const bool adjacent = low == top + 1;
    if (adjacent) {
      shape.nonadjacent = false;
      if (!power_of_two(e[i - 1]) || previous_pair_adjacent) shape.shape_s = shape.strongly = false;
      if (!power_of_two(e[i])) shape.strongly = false;
    }
    previous_pair_adjacent = adjacent;
  }
  return shape;
}

// ---------------------------------------------------------------------------
// The algorithm of the proof (section 4 of the page), on doubles
// ---------------------------------------------------------------------------
const int MAX_COMPONENTS = 128;

struct Recomputed {
  int length = 0;
  double h[MAX_COMPONENTS];
  bool roundoffs_exact = true;  // every x_i = Q_i + r_i, in exact arithmetic
  bool lemma = true;            // every |r_i| is at most half the lowest set bit still to come
};

// The nonzero components of e and of f in order of nondecreasing magnitude
// (of two with the same magnitude the routine takes the one of e exactly if
// the one of f is negative), Q_1 = g_1, Q_i = fl(Q_(i-1) + g_i), and the
// roundoff r_i of that addition; the result is the nonzero ones among the
// r_i, and Q_N behind them. The roundoff is computed with the six operations
// of Knuth's theorem and then verified: Q_(i-1) + g_i = Q_i + r_i, exactly.
Recomputed sum_as_the_proof_has_it(const double* e, int elen, const double* f, int flen) {
  Recomputed result;
  double g[MAX_COMPONENTS];
  int count = 0, a = 0, b = 0;
  // Operands that are not finite have no sum to compare with.
  bool finite = true;
  for (int i = 0; i < elen; i++) finite = finite && std::isfinite(e[i]);
  for (int i = 0; i < flen; i++) finite = finite && std::isfinite(f[i]);
  if (!finite) {
    result.roundoffs_exact = result.lemma = false;
    return result;
  }
  for (;;) {
    while (a < elen && e[a] == 0.0) a++;
    while (b < flen && f[b] == 0.0) b++;
    if (a == elen && b == flen) break;
    bool take_e;
    if (a == elen) {
      take_e = false;
    } else if (b == flen) {
      take_e = true;
    } else {
      const double x = std::fabs(e[a]), y = std::fabs(f[b]);
      take_e = x == y ? f[b] < 0.0 : x < y;
    }
    g[count++] = take_e ? e[a++] : f[b++];
  }
  if (count == 0) {
    result.h[result.length++] = 0.0;
    return result;
  }
  int lowest[MAX_COMPONENTS];
  lowest[count - 1] = INT_MAX;
  for (int i = count - 2; i >= 0; i--) {
    const int low = low_of(g[i + 1]);
    lowest[i] = low < lowest[i + 1] ? low : lowest[i + 1];
  }
  double q = g[0];
  for (int i = 1; i < count; i++) {
    const double x = q + g[i];
    const double bvirt = x - q;
    const double avirt = x - bvirt;
    const double bround = g[i] - bvirt;
    const double around = q - avirt;
    const double r = around + bround;
    if (compare(plus(exact_of(q), exact_of(g[i])), plus(exact_of(x), exact_of(r))) != 0) {
      result.roundoffs_exact = false;
    }
    q = x;
    if (r == 0.0) continue;
    result.h[result.length++] = r;
    // |r| <= 2^(lowest - 1): r lies below that bit, or is that power of two.
    if (lowest[i] != INT_MAX &&
        !(top_of(r) < lowest[i] - 1 || (top_of(r) == lowest[i] - 1 && power_of_two(r)))) {
      result.lemma = false;
    }
  }
  if (q != 0.0 || result.length == 0) result.h[result.length++] = q;
  return result;
}

// ---------------------------------------------------------------------------
// One evaluation of stage D
// ---------------------------------------------------------------------------
const char* const EXPANSION_NAME[SHEWCHUK_STAGE_D_EXPANSIONS] = {"B", "u", "C1", "u'",
                                                                 "C2", "u''", "D"};
// The three sums: the left operand, the right operand, the result, and the
// capacity of the array of the result.
struct SumOfStageD {
  int left, right, result, capacity;
};
const SumOfStageD SUMS[3] = {
    {SHEWCHUK_STAGE_D_B, SHEWCHUK_STAGE_D_U1, SHEWCHUK_STAGE_D_C1, 8},
    {SHEWCHUK_STAGE_D_C1, SHEWCHUK_STAGE_D_U2, SHEWCHUK_STAGE_D_C2, 12},
    {SHEWCHUK_STAGE_D_C2, SHEWCHUK_STAGE_D_U3, SHEWCHUK_STAGE_D_D, 16}};

struct Totals {
  long evaluations = 0;
  long record = 0;            // (R1)
  long operands = 0;          // (R2)
  long results = 0;           // (R3)
  long values = 0;            // (R4)
  long algorithm = 0, lemma = 0, roundoffs = 0;  // (R5)
  long sign = 0;              // (R6)
  // Counted, per result (C1, C2, D).
  long not_nonadjacent[3] = {}, not_strongly[3] = {};
  int longest[3] = {};
  long nonzero_tails = 0, zero_determinants = 0;
  // A determinant of zero from operands that are not all zero: the sums
  // cancel them. And of those, the evaluations in which the first sum has
  // more than one component to be cancelled.
  long cancelled = 0, cancelled_several = 0;

  long failures() const {
    return record + operands + results + values + algorithm + lemma + roundoffs + sign;
  }
};

struct Evaluation {
  double value;
  bool not_strongly[3];
};

Evaluation examine(Totals& totals, const double* c, const char* where) {
  Evaluation evaluation{};
  totals.evaluations++;
  shewchuk_hooked_stage_d_kept = 0;
  shewchuk_hooked_expansion_slots = 0;
  shewchuk_hooked_last_stage = -1;
  const double value = shewchuk_hooked_orient2d_stage_d(c, c + 2, c + 4);
  evaluation.value = value;
  // The first half of (R6), which needs no record.
  const int exact = oracle_sign(ORIENT2D, c);
  const bool wrong_sign = sign_of(value) != exact;
  const char* const sign_message =
      "(R6) THE SIGN: what the stage returns is not the last component of D, or has not the sign "
      "of the determinant";

  bool reported = false;
  auto report = [&](const char* what) {
    if (reported || totals.failures() > 12) return;
    reported = true;
    std::printf("STAGE D (%s): %s; input:", where, what);
    print_case(ORIENT2D, c);
    for (int which = 0; which < SHEWCHUK_STAGE_D_EXPANSIONS; which++) {
      std::printf("  %-3s", EXPANSION_NAME[which]);
      const int length = shewchuk_hooked_stage_d_length[which];
      for (int i = 0; i < length && i < SHEWCHUK_MAX_STAGE_D_COMPONENTS; i++) {
        std::printf(" %a", shewchuk_hooked_stage_d_expansion[which][i]);
      }
      std::printf("\n");
    }
  };

  // (R1)
  const int* const length = shewchuk_hooked_stage_d_length;
  bool record = shewchuk_hooked_stage_d_kept == (1 << SHEWCHUK_STAGE_D_EXPANSIONS) - 1 &&
                shewchuk_hooked_last_stage == STAGE_D && shewchuk_hooked_expansion_slots == 3;
  for (const int which : {SHEWCHUK_STAGE_D_B, SHEWCHUK_STAGE_D_U1, SHEWCHUK_STAGE_D_U2,
                          SHEWCHUK_STAGE_D_U3}) {
    record = record && length[which] == 4;
  }
  for (int sum = 0; sum < 3 && record; sum++) {
    const int result = SUMS[sum].result;
    record = record && length[result] >= 1 && length[result] <= SUMS[sum].capacity &&
             shewchuk_hooked_expansion_capacity[sum] == SUMS[sum].capacity &&
             shewchuk_hooked_expansion_length[sum] == length[result];
  }
  if (!record) {
    totals.record++;
    report("(R1) the record is not the seven expansions of the stage, or an array was written "
           "past its end");
    if (wrong_sign) {
      totals.sign++;
      report(sign_message);
    }
    return evaluation;
  }
  double (*const expansion)[SHEWCHUK_MAX_STAGE_D_COMPONENTS] = shewchuk_hooked_stage_d_expansion;
  for (int which = 0; which < SHEWCHUK_STAGE_D_EXPANSIONS; which++) {
    for (int i = 0; i < length[which]; i++) record = record && std::isfinite(expansion[which][i]);
  }
  for (int sum = 0; sum < 3; sum++) {
    const int result = SUMS[sum].result;
    for (int i = 0; i < length[result]; i++) {
      record = record && (expansion[result][i] != 0.0 || length[result] == 1);
    }
  }
  if (!record) {
    totals.record++;
    report("(R1) a component that is not finite, or a zero among the components of a result");
    if (wrong_sign) {
      totals.sign++;
      report(sign_message);
    }
    return evaluation;
  }

  // (R2): the nonzero components of the four operands.
  for (const int which : {SHEWCHUK_STAGE_D_B, SHEWCHUK_STAGE_D_U1, SHEWCHUK_STAGE_D_U2,
                          SHEWCHUK_STAGE_D_U3}) {
    double nonzero[4];
    int count = 0;
    for (int i = 0; i < 4; i++) {
      if (expansion[which][i] != 0.0) nonzero[count++] = expansion[which][i];
    }
    if (!shape_of(nonzero, count).nonadjacent) {
      totals.operands++;
      report("(R2) DOES NOT HOLD: the components of a Two_Two_Diff are not nonadjacent and in "
             "order");
    }
  }

  // (R3), and what is counted.
  for (int sum = 0; sum < 3; sum++) {
    const int result = SUMS[sum].result;
    if (length[result] > totals.longest[sum]) totals.longest[sum] = length[result];
    if (length[result] == 1 && expansion[result][0] == 0.0) continue;
    const Shape shape = shape_of(expansion[result], length[result]);
    if (!shape.shape_s) {
      totals.results++;
      report(shape.ordered ? "(R3) DOES NOT HOLD: a result is not of the shape (S)"
                           : "(R3) DOES NOT HOLD: A RESULT OVERLAPS OR IS OUT OF ORDER");
    }
    if (!shape.nonadjacent) totals.not_nonadjacent[sum]++;
    if (!shape.strongly) {
      totals.not_strongly[sum]++;
      evaluation.not_strongly[sum] = true;
    }
  }

  // (R4)
  ExactNumber sum_of[SHEWCHUK_STAGE_D_EXPANSIONS];
  for (int which = 0; which < SHEWCHUK_STAGE_D_EXPANSIONS; which++) {
    sum_of[which] = exact_sum(expansion[which], length[which]);
  }
  for (int sum = 0; sum < 3; sum++) {
    if (compare(sum_of[SUMS[sum].result], plus(sum_of[SUMS[sum].left], sum_of[SUMS[sum].right])) != 0) {
      totals.values++;
      report("(R4) a result is not the sum of its operands");
    }
  }
  const double rounded[6] = {c[0] - c[4], c[1] - c[5], c[2] - c[4], c[3] - c[5], 0.0, 0.0};
  if (compare(sum_of[SHEWCHUK_STAGE_D_B], exact_determinant(ORIENT2D, rounded)) != 0) {
    totals.values++;
    report("(R4) B is not the determinant of the rounded differences");
  }
  const ExactNumber determinant = exact_determinant(ORIENT2D, c);
  if (compare(sum_of[SHEWCHUK_STAGE_D_D], determinant) != 0) {
    totals.values++;
    report("(R4) D DOES NOT ADD UP TO THE DETERMINANT");
  }
  if (determinant.mantissa.sign() == 0) {
    totals.zero_determinants++;
    bool operands_zero = true;
    for (const int which : {SHEWCHUK_STAGE_D_B, SHEWCHUK_STAGE_D_U1, SHEWCHUK_STAGE_D_U2,
                            SHEWCHUK_STAGE_D_U3}) {
      for (int i = 0; i < 4; i++) operands_zero = operands_zero && expansion[which][i] == 0.0;
    }
    if (!operands_zero) totals.cancelled++;
    if (length[SHEWCHUK_STAGE_D_C1] > 1) totals.cancelled_several++;
  }
  if (compare(sum_of[SHEWCHUK_STAGE_D_B], determinant) != 0) totals.nonzero_tails++;

  // (R5)
  for (int sum = 0; sum < 3; sum++) {
    const int left = SUMS[sum].left, right = SUMS[sum].right, result = SUMS[sum].result;
    const Recomputed recomputed =
        sum_as_the_proof_has_it(expansion[left], length[left], expansion[right], length[right]);
    bool same = recomputed.length == length[result];
    for (int i = 0; i < length[result] && same; i++) {
      same = same_bits(recomputed.h[i], expansion[result][i]);
    }
    if (!same) {
      totals.algorithm++;
      report("(R5) a result is not what the algorithm of the proof gives for its operands");
    }
    if (!recomputed.roundoffs_exact) {
      totals.roundoffs++;
      report("(R5) a roundoff that Two_Sum computes is not the roundoff");
    }
    if (!recomputed.lemma) {
      totals.lemma++;
      report("(R5) THE LEMMA DOES NOT HOLD: a roundoff is more than half the lowest set bit of a "
             "component that is added after it");
    }
  }

  // (R6)
  if (wrong_sign || determinant.mantissa.sign() != exact ||
      !same_bits(value, expansion[SHEWCHUK_STAGE_D_D][length[SHEWCHUK_STAGE_D_D] - 1])) {
    totals.sign++;
    report(sign_message);
  }
  return evaluation;
}

void print_totals(const Totals& totals) {
  std::printf("  %ld evaluations (%ld with a tail that changes the value, %ld with a determinant "
              "of zero:\n  in %ld of those the sums cancel operands that are not zero, in %ld a "
              "C1 of several components)\n",
              totals.evaluations, totals.nonzero_tails, totals.zero_determinants, totals.cancelled,
              totals.cancelled_several);
  std::printf("  failures: (R1) the record %ld, (R2) the operands %ld, (R3) the results %ld, (R4) "
              "the values %ld,\n            (R5) the algorithm %ld, its roundoffs %ld, the lemma "
              "%ld, (R6) the sign %ld\n",
              totals.record, totals.operands, totals.results, totals.values, totals.algorithm,
              totals.roundoffs, totals.lemma, totals.sign);
  std::printf("  %-4s %12s %16s %28s\n", "", "longest", "not nonadjacent",
              "not strongly nonoverlapping");
  const char* const name[3] = {"C1", "C2", "D"};
  for (int sum = 0; sum < 3; sum++) {
    std::printf("  %-4s %5d of %2d %16ld %28ld\n", name[sum], totals.longest[sum], SUMS[sum].capacity,
                totals.not_nonadjacent[sum], totals.not_strongly[sum]);
  }
}

void check_totals(const Totals& totals) {
  CHECK(totals.record == 0);
  CHECK(totals.operands == 0);
  CHECK(totals.results == 0);
  CHECK(totals.values == 0);
  CHECK(totals.algorithm == 0 && totals.roundoffs == 0 && totals.lemma == 0);
  CHECK(totals.sign == 0);
}

// ---------------------------------------------------------------------------
// A family of its own: three points near a line, spread over many binades
// ---------------------------------------------------------------------------
// a and b with exponents up to `spread` apart, c on the line through them at
// a parameter with few or many bits, and then some coordinates of c moved to
// a neighbouring double. Built from +, -, * and ldexp only.
void near_a_line(Rng& rng, double* c) {
  static const int SPREADS[5] = {0, 3, 12, 30, 60};
  const int spread = SPREADS[rng.below(5)];
  auto spread_coordinate = [&] { return rng.with_exponent(rng.range(-spread, spread)); };
  const double ax = spread_coordinate(), ay = spread_coordinate();
  const double bx = spread_coordinate(), by = spread_coordinate();
  double t;
  switch (rng.below(6)) {
    case 0: t = 0.5; break;
    case 1: t = 2.0; break;
    case 2: t = -1.0; break;
    case 3: t = 7.0 * rng.unit() - 3.0; break;
    case 4: t = rng.unit(); break;
    default: t = std::ldexp(1.0, rng.range(-40, 40)); break;
  }
  double cx = ax + t * (bx - ax), cy = ay + t * (by - ay);
  const int moves = static_cast<int>(rng.below(4)) - 1;  // -1, 0: none
  for (int i = 0; i < moves; i++) {
    double& moved = rng.coin() ? cx : cy;
    const bool up = rng.coin();
    // (Not a zero: its neighbours are subnormal, outside the domain.)
    if (moved != 0.0) moved = std::nextafter(moved, up ? INFINITY : -INFINITY);
  }
  c[0] = ax, c[1] = ay, c[2] = bx, c[3] = by, c[4] = cx, c[5] = cy;
}
const std::uint64_t FAMILY_SEED = 0x153d153d153d153dull;

// ---------------------------------------------------------------------------
// A family for the sign: two equal points, the third many binades away
// ---------------------------------------------------------------------------
// a = b, so the determinant is zero, and the coordinates of c at other
// exponents than those of a, so that the differences are rounded and their
// tails have many bits. Then B and u'' are zero and u' has the value of -u:
// the stage returns a zero only if C2 = C1 + u' cancels the components of
// C1 = u, up to four, exactly. A routine that adds the components in another
// order than that of their magnitudes still returns components that add up
// to zero (Two_Sum is exact whatever the order), and then several of them,
// none zero: the stage returns the largest, a nonzero value for a
// determinant of zero. On the corpus and near a line such a routine returns
// the right sign on every case.
//
// Each of the four coordinates has an exponent of its own, up to `spread`
// from zero, and a significand that is random or one of those at which a
// sum is a tie: 53 ones, 52 ones, or two bits. One draw per statement.
void two_equal_points(Rng& rng, double* c) {
  static const int SPREADS[4] = {20, 60, 110, 150};
  const int spread = SPREADS[rng.below(4)];
  auto drawn_coordinate = [&] {
    const int exponent = rng.range(-spread, spread);
    const std::uint64_t kind = rng.below(6);
    const int bit = rng.range(1, 52);
    const bool negative = rng.coin();
    const double random = rng.with_exponent(exponent);
    double significand;
    switch (kind) {
      case 0: significand = 0x1.fffffffffffffp+0; break;
      case 1: significand = 0x1.ffffffffffffep+0; break;
      case 2: significand = 1.0 + std::ldexp(1.0, -bit); break;
      default: return random;
    }
    const double magnitude = std::ldexp(significand, exponent);
    return negative ? -magnitude : magnitude;
  };
  const double ax = drawn_coordinate();
  const double ay = drawn_coordinate();
  const double cx = drawn_coordinate();
  const double cy = drawn_coordinate();
  c[0] = c[2] = ax, c[1] = c[3] = ay, c[4] = cx, c[5] = cy;
}
const std::uint64_t EQUAL_POINTS_SEED = 0x0e153d0e153d0e15ull;

// Two inputs of that kind, from the review of the change of issue #153: with
// the main loop of fast_expansion_sum_zeroelim() taking the larger of the
// two heads, the stage returns a nonzero value for each.
const double EQUAL_POINTS[][6] = {
    {-0x1.fffffffffffffp-188, -0x1.ffffffffffffep-105, -0x1.fffffffffffffp-188,
     -0x1.ffffffffffffep-105, -0x1.0000000000200p-118, 0x1.ffffffffffffep-167},
    {0x1.ffffffffffffep-7, 0x1.ffffffffffffep-7, 0x1.ffffffffffffep-7, 0x1.ffffffffffffep-7,
     0x1.fffffffffffffp-119, -0x1.0002000000000p-94},
};

// ---------------------------------------------------------------------------
// Inputs whose C1, C2 or D is not strongly nonoverlapping, each with that
// expansion (test_orient2d_stage_d --search 2000000 0x153d153d153d153d
// printed them). In each, a component that is a power of two lies directly
// below the lowest set bit of a component that is not one.
// ---------------------------------------------------------------------------
struct NotStrongly {
  int sum;  // 0: C1, 1: C2, 2: D
  double c[6];
};
const NotStrongly NOT_STRONGLY[] = {
    // C1, of the corpus (orient2d/wide_exponents):
    // -0x1.6a5e0b2p-182 0x1.36f6df0a6e554p-128 -0x1p-125 -0x1.dfe9b4f5b0dccp-74 0x1.c9dbdfa906209p-18
    {0, {-0x1.a4133211c1006p-106, 0x1.29ffd99390a54p-115, 0x1.fd9dcae08536ap+7,
         -0x1.11aee11fc58dfp+51, 0x1.571d56f9aebe5p-69, 0x1.6de0d7c83bce4p-28}},
    // C1, near a line: 0x1p-99 0x1p-96 0x1.6c972b0d89a14p-45
    {0, {0x1.d22024a3d3b1bp+1, -0x1.e11df744c7a72p+3, 0x1.c614a6c818fbep+3,
         0x1.b5bb6528e79cfp-2, 0x1.185329db43364p+5, 0x1.efdc461a6cb94p+4}},
    // C1, near a line: 0x1.4ca8p-85 0x1p-81 0x1.3e8fc428bcfc4p-30
    {0, {-0x1.830775ffc4e5cp+1, 0x1.30cd5ec45d0adp+2, 0x1.727ef88827cc9p+19,
         -0x1.6003357e1cab9p-29, -0x1.b4180af3fb9a5p+20, 0x1.ff2af9d4d218p+3}},
    // C2, of the corpus (orient2d/shared_coordinates):
    // -0x1p-109 -0x1.2d969e2fce9bap-57 -0x1.1a94b78a8fcbcp-1
    {1, {0x1p+0, -0x1.19b3dbdaf07ap-1, 0x1.f8383ac873d98p-9, 0x1.f8383ac873d98p-9, 0x1p+0,
         0x1.f8383ac873d98p-9}},
    // C2, of the corpus (orient2d/mixed_magnitudes):
    // -0x1p-164 -0x1.04p-157 0x1.ccd0a898894p-113 -0x1.6p-104 0x1.fe0ae0edb7fcdp-50
    {1, {0x1.fd117cc7bd3efp-1, 0x1.fd117cc7bd3efp-1, 0x1.77f1189ef78a7p-1, 0x1.77f1189ef78a7p-1,
         -0x1.725804c52a216p-63, -0x1.ea69a889caf3ap-48}},
    // D, of the corpus (orient2d/mixed_magnitudes):
    // 0x1p-163 0x1.ca2be8p-141 0x1.157d4076f199ep-87 -0x1.814a309855d41p-28
    {2, {0x1.6f8e93cdaf5d7p-1, 0x1.6f8e93cdaf5d7p-1, -0x1.cd7026ec99e1ap+1, -0x1.cd7026ec99e1ap+1,
         0x1.a3c30aba32c45p-58, 0x1.6483534942ef4p-30}},
    // D, near a line: 0x1.2a2784p-152 0x1p-148 0x1.39a202f61dc34p-97 -0x1.e74b12e24f0a8p-42
    {2, {-0x1.aac3e12a271e1p-34, 0x1.842663a5f66a4p+46, -0x1.9668e92649cb2p-46,
         0x1.510f2d97947ecp-38, 0x1.aa91140d0254cp-34, -0x1.842663a5f66a3p+46}},
    // D, near a line: 0x1.bp-102 -0x1p-99 0x1.3bb3a281a8818p-49 0x1.bc6390652108p+8
    {2, {-0x1.b765cbae6ea66p+23, -0x1.a9a3d486d56abp-13, 0x1.acd5afcd787a2p+10,
         0x1.3c6d077ef1c7dp+41, -0x1.de11b8e5c16p+22, 0x1.208af06eabfefp+40}},
};

// Prints, for each of C1, C2 and D, the first inputs of the quick corpus and
// then of `cases` cases of the family with that seed for which it is not
// strongly nonoverlapping, as rows of NOT_STRONGLY.
void search(long cases, std::uint64_t seed) {
  Totals totals;
  long found[3] = {};
  const char* const name[3] = {"C1", "C2", "D"};
  auto look = [&](const double* c, const char* where, int most) {
    if (!in_floating_point_domain(ORIENT2D, c)) return;
    const Evaluation evaluation = examine(totals, c, where);
    for (int sum = 0; sum < 3; sum++) {
      if (!evaluation.not_strongly[sum] || found[sum]++ >= most) continue;
      std::printf("    {%d, {%a, %a, %a, %a, %a, %a}},  // %s, %s:", sum, c[0], c[1], c[2], c[3],
                  c[4], c[5], name[sum], where);
      const int which = SUMS[sum].result;
      for (int k = 0; k < shewchuk_hooked_stage_d_length[which]; k++) {
        std::printf(" %a", shewchuk_hooked_stage_d_expansion[which][k]);
      }
      std::printf("\n");
    }
  };
  for_each_case(find_tier("quick")->cases_per_generator,
                [&](const Generator& generator, const double* c) {
    if (generator.pred == ORIENT2D) look(c, generator.name.c_str(), 2);
  });
  Rng rng(seed);
  for (long i = 0; i < cases; i++) {
    double c[6];
    near_a_line(rng, c);
    look(c, "near a line", 4);
  }
  print_totals(totals);
}

// ---------------------------------------------------------------------------
// Pairs of expansions of the shape (S)
// ---------------------------------------------------------------------------
// An expansion of the shape (S) with up to `most` components, the lowest
// near 2^0: components of 53 ones, powers of two, a one at both ends or
// random bits; the next one directly above (adjacent: only above a power of
// two that is not itself adjacent to the one below it), one bit higher, or
// a few bits higher. One draw per statement.
int random_shape_s(Rng& rng, double* e, int most) {
  int position = static_cast<int>(rng.below(4));
  const bool one_sign = rng.coin();
  const bool negative = rng.coin();
  bool previous_adjacent = false;
  int length = 0;
  while (length < most) {
    const std::uint64_t width_kind = rng.below(6);
    int width = 53;
    if (width_kind == 2 || width_kind == 3) width = 1;
    if (width_kind > 3) width = 1 + static_cast<int>(rng.below(53));
    const std::uint64_t pattern = rng.below(4);
    const std::uint64_t random_bits = rng.u64();
    std::uint64_t significand = (std::uint64_t{1} << width) - 1;  // ones
    if (width > 1 && pattern == 2) significand = (std::uint64_t{1} << (width - 1)) | 1;
    if (width > 1 && pattern == 3) significand = (std::uint64_t{1} << (width - 1)) | 1 | (random_bits & (significand >> 1));
    const bool flip = rng.coin();
    const double magnitude = std::ldexp(static_cast<double>(significand), position);
    e[length++] = (one_sign ? negative : flip) ? -magnitude : magnitude;
    const std::uint64_t gap_kind = rng.below(8);
    const std::uint64_t wide_gap = rng.below(4);
    const bool stop = rng.below(12) == 0;
    int gap = gap_kind <= 5 ? 1 : 2 + static_cast<int>(wide_gap);
    const bool adjacent = width == 1 && !previous_adjacent && gap_kind <= 3;
    if (adjacent) gap = 0;
    previous_adjacent = adjacent;
    position += width + gap;
    if (stop) break;
  }
  return length;
}
const std::uint64_t PAIRS_SEED = 0x5153d5153d5153d5ull;

struct PairTotals {
  long sums = 0;
  long operands = 0;  // an operand that the generator made is not of the shape (S)
  long results = 0, values = 0, algorithm = 0, lemma = 0, roundoffs = 0;
  long both_not_nonadjacent = 0;  // both operands have an adjacent pair
  long not_nonadjacent = 0, not_strongly = 0;
  int longest = 0;
  long failures() const { return operands + results + values + algorithm + lemma + roundoffs; }
};

// One sum of two expansions of the shape (S) by the library's routine.
void examine_pair(PairTotals& totals, const double* e, int elen, const double* f, int flen) {
  totals.sums++;
  const Shape left = shape_of(e, elen), right = shape_of(f, flen);
  if (!left.shape_s || !right.shape_s) totals.operands++;
  if (!left.nonadjacent && !right.nonadjacent) totals.both_not_nonadjacent++;
  double h[2 * 8];
  const int length = shewchuk_hooked_fast_expansion_sum_zeroelim(elen, e, flen, f, h);
  if (length > totals.longest) totals.longest = length;
  bool reported = false;
  auto report = [&](const char* what) {
    if (reported || totals.failures() > 6) return;
    reported = true;
    std::printf("SUM of two expansions of the shape (S): %s\n  e:", what);
    for (int i = 0; i < elen; i++) std::printf(" %a", e[i]);
    std::printf("\n  f:");
    for (int i = 0; i < flen; i++) std::printf(" %a", f[i]);
    std::printf("\n  h:");
    for (int i = 0; i < length; i++) std::printf(" %a", h[i]);
    std::printf("\n");
  };
  const bool zero = length == 1 && h[0] == 0.0;
  const Shape result = zero ? Shape{} : shape_of(h, length);
  bool finite = true;
  for (int i = 0; i < length; i++) finite = finite && std::isfinite(h[i]) && (h[i] != 0.0 || zero);
  if (!finite || !result.shape_s) {
    totals.results++;
    report(finite && result.ordered ? "(R3) DOES NOT HOLD: the result is not of the shape (S)"
                                    : "(R3) DOES NOT HOLD: THE RESULT OVERLAPS OR IS OUT OF ORDER");
  }
  if (!result.nonadjacent) totals.not_nonadjacent++;
  if (!result.strongly) totals.not_strongly++;
  if (compare(exact_sum(h, length), plus(exact_sum(e, elen), exact_sum(f, flen))) != 0) {
    totals.values++;
    report("(R4) the result is not the sum of its operands");
  }
  const Recomputed recomputed = sum_as_the_proof_has_it(e, elen, f, flen);
  bool same = recomputed.length == length;
  for (int i = 0; i < length && same; i++) same = same_bits(recomputed.h[i], h[i]);
  if (!same) {
    totals.algorithm++;
    report("(R5) the result is not what the algorithm of the proof gives for its operands");
  }
  if (!recomputed.roundoffs_exact) {
    totals.roundoffs++;
    report("(R5) a roundoff that Two_Sum computes is not the roundoff");
  }
  if (!recomputed.lemma) {
    totals.lemma++;
    report("(R5) THE LEMMA DOES NOT HOLD");
  }
}

// ---------------------------------------------------------------------------
// The controls
// ---------------------------------------------------------------------------
long controls() {
  long failures = 0;
  // The checks of the shapes, on expansions written by hand.
  {
    const double nonadjacent[3] = {1.0, 12.0, 96.0};      // 1, 1100, 1100000
    const double strongly[3] = {1.0, 2.0, 16.0};          // the first two adjacent, both powers of two
    const double shape_s[2] = {-1.0, 6.0};                // adjacent, the larger has two bits
    const double larger_bits[3] = {1.0, 6.0, 64.0};       // (S): 1 and 110 adjacent, 110 and 1000000 not
    const double smaller_bits[2] = {3.0, 4.0};            // adjacent, the smaller has two bits
    const double run[3] = {1.0, 2.0, 4.0};                // three in a row adjacent
    const double overlapping[2] = {3.0, 6.0};
    const double out_of_order[2] = {4.0, 1.0};
    const Shape a = shape_of(nonadjacent, 3), b = shape_of(strongly, 3), c = shape_of(shape_s, 2);
    const Shape d = shape_of(larger_bits, 3), e = shape_of(smaller_bits, 2), f = shape_of(run, 3);
    const Shape g = shape_of(overlapping, 2), h = shape_of(out_of_order, 2);
    const bool as_expected =
        a.nonadjacent && a.strongly && a.shape_s && a.ordered &&
        !b.nonadjacent && b.strongly && b.shape_s && b.ordered &&
        !c.nonadjacent && !c.strongly && c.shape_s && c.ordered &&
        !d.nonadjacent && !d.strongly && d.shape_s && d.ordered &&
        !e.nonadjacent && !e.strongly && !e.shape_s && e.ordered &&
        !f.nonadjacent && !f.strongly && !f.shape_s && f.ordered &&
        !g.ordered && !g.shape_s && !h.ordered && !h.shape_s;
    std::printf("Control: the shapes of eight expansions written by hand: %s\n",
                as_expected ? "as expected" : "NOT AS EXPECTED");
    if (!as_expected) failures++;
  }
  // The library's routine on operands outside the hypothesis of the theorem:
  // 1, 2, 4, ..., 2^53 (each adjacent to the next, so that the expansion is
  // not of the shape (S); "of two adjacent components the smaller is a power
  // of two" alone holds for it) and (2^53 - 1) 2^54 above them, added to
  // itself.
  {
    double e[55], h[110];
    for (int i = 0; i < 54; i++) e[i] = std::ldexp(1.0, i);
    e[54] = std::ldexp(0x1.fffffffffffffp52, 54);
    const Shape operand = shape_of(e, 55);
    const int length = shewchuk_hooked_fast_expansion_sum_zeroelim(55, e, 55, e, h);
    const Shape result = shape_of(h, length);
    const Recomputed recomputed = sum_as_the_proof_has_it(e, 55, e, 55);
    bool same = recomputed.length == length;
    for (int i = 0; i < length && same; i++) same = same_bits(recomputed.h[i], h[i]);
    const ExactNumber twice = plus(exact_sum(e, 55), exact_sum(e, 55));
    const bool exact = compare(exact_sum(h, length), twice) == 0;
    std::printf("Control: fast_expansion_sum_zeroelim() on an expansion with a run of 54 adjacent "
                "powers of two, added to itself: %d components:",
                length);
    for (int i = 0; i < length; i++) std::printf(" %a", h[i]);
    std::printf("\n  the operand is ordered and nonoverlapping: %s, of the shape (S): %s; the "
                "result is ordered and nonoverlapping: %s; the lemma holds: %s; the value is "
                "exact: %s; the algorithm of the proof gives the same components: %s\n",
                operand.ordered ? "yes" : "no", operand.shape_s ? "yes" : "no",
                result.ordered ? "yes" : "NO", recomputed.lemma ? "yes" : "NO", exact ? "yes" : "no",
                same ? "yes" : "no");
    if (!operand.ordered || operand.shape_s || result.ordered || recomputed.lemma || !exact || !same ||
        !recomputed.roundoffs_exact) {
      failures++;
    }
  }
  // The smallest instance against Theorem 13: 2^53 + 6 and -1, -2^53. Its
  // result has the shape (S) and is not strongly nonoverlapping.
  {
    const double e[1] = {0x1.0000000000003p53}, f[2] = {-1.0, -0x1p53};
    double h[3];
    const int length = shewchuk_hooked_fast_expansion_sum_zeroelim(1, e, 2, f, h);
    const Shape operand = shape_of(f, 2), result = shape_of(h, length);
    const Recomputed recomputed = sum_as_the_proof_has_it(e, 1, f, 2);
    const bool as_expected = length == 2 && h[0] == -1.0 && h[1] == 6.0 && operand.nonadjacent &&
                             result.shape_s && !result.strongly && recomputed.lemma &&
                             recomputed.length == 2 && recomputed.h[0] == -1.0 && recomputed.h[1] == 6.0;
    std::printf("Control: 2^53 + 6 and -1, -2^53 give -1 and 6, of the shape (S) and not strongly "
                "nonoverlapping: %s\n",
                as_expected ? "yes" : "NO");
    if (!as_expected) failures++;
  }
  // The same mechanism in the other routine, which stage D does not call:
  // the paper's Corollary 22 says that the scaling of a strongly
  // nonoverlapping expansion is strongly nonoverlapping, and it is not. The
  // expansion 1 + 2^-51, 2^51, -2^52 (the last two adjacent powers of two)
  // times 2^53 - 3: the product with the first component rounds to 2^53,
  // adding 2^51 (2^53 - 3) to it is a tie with the roundoff 2^51, and adding
  // -2^52 (2^53 - 3) is exact, so that the bit 2^52 stays in a last
  // component of 52 bits.
  {
    const double e[3] = {0x1.0000000000002p+0, 0x1p+51, -0x1p+52}, b = 0x1.ffffffffffffdp+52;
    double h[6];
    const int length = shewchuk_hooked_scale_expansion_zeroelim(3, e, b, h);
    const Shape operand = shape_of(e, 3), result = shape_of(h, length);
    const bool as_expected = length == 3 && h[0] == 0x1.ffffffffffff4p-1 && h[1] == 0x1p+51 &&
                             h[2] == -0x1.ffffffffffffap+103 && operand.strongly &&
                             !operand.nonadjacent && result.shape_s && !result.strongly;
    std::printf("Control: scale_expansion_zeroelim() of 1 + 2^-51, 2^51, -2^52 (strongly "
                "nonoverlapping) by 2^53 - 3 gives");
    for (int i = 0; i < length; i++) std::printf(" %a", h[i]);
    std::printf(": of the shape (S) and not strongly nonoverlapping: %s\n",
                as_expected ? "yes" : "NO");
    if (!as_expected) failures++;
  }
  return failures;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 4 && std::strcmp(argv[1], "--search") == 0) {
    search(std::atol(argv[2]), std::strtoull(argv[3], nullptr, 0));
    return 0;
  }
  const Tier* tier = find_tier(argc > 1 ? argv[1] : "quick");
  if (!tier) {
    std::printf("unknown tier '%s'\n", argv[1]);
    return 2;
  }
  const bool deep = std::strcmp(tier->name, "deep") == 0;

  // --- The corpus
  Totals corpus;
  long corpus_outside_domain = 0;
  for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* c) {
    if (generator.pred != ORIENT2D) return;
    if (!in_floating_point_domain(ORIENT2D, c)) {
      corpus_outside_domain++;
      return;
    }
    examine(corpus, c, generator.name.c_str());
  });
  std::printf("Stage D of orient2d as the sole decider, on every case of the corpus (tier %s):\n",
              tier->name);
  print_totals(corpus);

  // --- Near a line
  Totals family;
  long family_outside_domain = 0;
  Rng rng(FAMILY_SEED);
  const long family_cases = deep ? 2000000 : 100000;
  for (long i = 0; i < family_cases; i++) {
    double c[6];
    near_a_line(rng, c);
    if (!in_floating_point_domain(ORIENT2D, c)) {
      family_outside_domain++;
      continue;
    }
    examine(family, c, "near a line");
  }
  std::printf("\nOn three points near a line, spread over up to 60 binades:\n");
  print_totals(family);

  // --- Two equal points
  Totals equal;
  long equal_outside_domain = 0;
  for (const auto& one : EQUAL_POINTS) {
    if (!in_floating_point_domain(ORIENT2D, one)) {
      equal_outside_domain++;
      continue;
    }
    examine(equal, one, "two equal points");
  }
  const long equal_fixed = equal.evaluations;
  Rng equal_rng(EQUAL_POINTS_SEED);
  const long equal_cases = deep ? 1000000 : 50000;
  for (long i = 0; i < equal_cases; i++) {
    double c[6];
    two_equal_points(equal_rng, c);
    if (!in_floating_point_domain(ORIENT2D, c)) {
      equal_outside_domain++;
      continue;
    }
    examine(equal, c, "two equal points");
  }
  std::printf("\nOn two equal points and a third that is many binades away (%ld fixed inputs, and "
              "a family):\n",
              equal_fixed);
  print_totals(equal);

  // --- The inputs that the search found
  Totals fixed;
  long fixed_as_found = 0;
  for (const NotStrongly& one : NOT_STRONGLY) {
    const Evaluation evaluation = examine(fixed, one.c, "not strongly nonoverlapping");
    if (evaluation.not_strongly[one.sum]) fixed_as_found++;
  }
  const long fixed_count = static_cast<long>(sizeof NOT_STRONGLY / sizeof NOT_STRONGLY[0]);
  std::printf("\nOn %ld inputs that a search found, each with a C1, C2 or D that is not strongly "
              "nonoverlapping (%ld are):\n",
              fixed_count, fixed_as_found);
  print_totals(fixed);

  // --- Pairs of expansions of the shape (S)
  PairTotals pairs;
  Rng pair_rng(PAIRS_SEED);
  const long pair_count = deep ? 4000000 : 100000;
  for (long i = 0; i < pair_count; i++) {
    double e[8], f[8];
    const int elen = random_shape_s(pair_rng, e, 8);
    const int flen = random_shape_s(pair_rng, f, 8);
    examine_pair(pairs, e, elen, f, flen);
  }
  std::printf("\nfast_expansion_sum_zeroelim() on %ld pairs of expansions of the shape (S) with up "
              "to 8 components\n(%ld pairs in which both operands have adjacent components):\n"
              "  failures: an operand that is not of the shape (S) %ld, (R3) the result %ld, (R4) "
              "the value %ld,\n            (R5) the algorithm %ld, its roundoffs %ld, the lemma "
              "%ld\n  the longest result has %d components; %ld results are not nonadjacent, %ld "
              "of them not strongly nonoverlapping\n",
              pairs.sums, pairs.both_not_nonadjacent, pairs.operands, pairs.results, pairs.values,
              pairs.algorithm, pairs.roundoffs, pairs.lemma, pairs.longest, pairs.not_nonadjacent,
              pairs.not_strongly);

  std::printf("\n");
  const long control_failures = controls();

  CHECK(corpus_outside_domain == 0);
  CHECK(family_outside_domain == 0);
  CHECK(equal_outside_domain == 0);
  for (const Totals* totals : {&corpus, &family, &equal, &fixed}) check_totals(*totals);
  // The stage has something to add: on most cases of the family the tails
  // change the value, and on many cases of the corpus.
  CHECK(corpus.evaluations >= 200000);
  CHECK(corpus.nonzero_tails * 20 >= corpus.evaluations);
  CHECK(family.nonzero_tails * 2 >= family.evaluations);
  CHECK(corpus.zero_determinants > 1000 && family.zero_determinants > 1000);
  // Two equal points: every determinant is zero, and on most cases the
  // second sum has an expansion of several components to cancel, which is
  // what lets the sign see a sum that takes its components out of order.
  CHECK(equal.evaluations >= 50000);
  CHECK(equal.zero_determinants == equal.evaluations);
  CHECK(equal.cancelled_several * 4 >= equal.evaluations * 3);
  // The hypothesis of Theorem 13 fails in this stage: C1 and C2, the left
  // operands of the second and of the third sum, are not always strongly
  // nonoverlapping, and D is not either.
  CHECK(fixed_as_found == fixed_count);
  CHECK(fixed.not_strongly[0] > 0 && fixed.not_strongly[1] > 0 && fixed.not_strongly[2] > 0);
  CHECK(family.not_strongly[1] > 0);
  CHECK(corpus.not_strongly[1] + family.not_strongly[1] > corpus.not_strongly[0] + family.not_strongly[0]);
  CHECK(pairs.failures() == 0);
  CHECK(pairs.both_not_nonadjacent * 4 >= pairs.sums);
  CHECK(pairs.not_strongly > 0 && pairs.longest > 8);
  CHECK(control_failures == 0);
  return finish("orient2d, stage D: the operands of its sums are nonadjacent, its results have "
                "the shape (S), D adds up to the determinant and its last component has the sign");
}
