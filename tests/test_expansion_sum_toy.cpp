// FAST-EXPANSION-SUM in toy floating-point formats, exhaustively.
//
//   test_expansion_sum_toy [quick|deep]   the checks below, required
//   test_expansion_sum_toy controls       the same checks where they must
//                                         fail: another tie rule, operands
//                                         outside the hypothesis
//   test_expansion_sum_toy plan BITS T D P COMPONENTS P2 COMPONENTS2 Z C
//                                         the checks for one format with
//                                         windows of one's own: the windows
//                                         of (T), (D), (P) with its number
//                                         of components, (P) a second time
//                                         (0 0: not), (Z) and (C)
//
// docs/proofs/fast-expansion-sum.md proves, for a format with at least four
// significand bits, round to nearest with ties to even, and no overflow or
// underflow:
//
//   THE THEOREM   the sum of two expansions of the shape (S) by
//                 FAST-EXPANSION-SUM has the shape (S), and is exact.
//   (S)           the components are in order of increasing magnitude, no
//                 two overlap, and of two that are adjacent the smaller is a
//                 power of two that is not adjacent to the one below it.
//   THE LEMMA     the roundoff of an addition of the algorithm is at most
//                 half the lowest set bit of every component that is still
//                 to be added (Lemma H of the page). It is proved with a
//                 bound for the roundoffs so far (Lemma R): if the
//                 magnitudes of the components added so far sum to at most
//                 (1 - 2^-p) 2^c, the magnitudes of the roundoffs so far
//                 sum to less than 2^(c-p).
//
// The sign that stage D of orient2d returns rests on it: the stage adds four
// nonadjacent expansions of four components with three such sums and returns
// the largest component of the result. The paper has its Theorem 13 in that
// place (the sum of two STRONGLY NONOVERLAPPING expansions is strongly
// nonoverlapping), which does not hold as printed.
//
// A proof can be wrong. This program checks the statements of that page that
// are listed below in the formats where everything can be enumerated:
// significands of 4 and of 5 bits, numbers whose bits lie in a window of a
// few positions. Standard library only, and nothing of the library under
// test: its numbers are integers, its rounding is written here, and the
// routines of src/predicates.cpp are ported statement by statement onto
// them. (Not checked, here or by another test of the tree: Lemma E(b) of the
// page, and the separate bounds of the three cases of the proof of Lemma H.
// What the three have in common is checked in (P), and (H) is the instance
// in which it is attained.)
//
//   (T)  the error-free transformations: Fast_Two_Sum, Two_Sum and Two_Diff
//        return the rounded result and the exact roundoff, for every pair of
//        numbers of the window (the paper's Theorems 6 and 7, which the page
//        inherits);
//   (D)  Two_Two_Diff, for every two nonadjacent pairs of the window: its
//        four components add up exactly, and those that are not zero are in
//        order and nonadjacent (section 6 of the page);
//   (P)  every pair of expansions of the shape (S) with up to a number of
//        components in the window: the sum has the shape (S), adds up
//        exactly, Lemma H and Lemma R hold at every addition, the exact sum
//        of every addition but the last is at most (2^p + 1/2) lambda in
//        magnitude, with lambda the lowest set bit still to come (what the
//        three cases of the proof of Lemma H show, each with a bound of its
//        own), and its last component has the sign of the value; for both
//        orders of two components of the same magnitude. And the port of
//        fast_expansion_sum_zeroelim() returns, component for component,
//        what the algorithm of the page gives with the order that the
//        routine's comparison takes (section 7);
//   (Z)  zeros among the components of an operand, at every place they can
//        stand in an array of four, change nothing of what the routine
//        returns (section 7);
//   (C)  the chains of stage D: every D = ((B + u) + u') + u'' with B, u, u'
//        and u'' any nonadjacent expansions of up to four components in the
//        window, computed by the port: C1, C2 and D have the shape (S), and
//        the largest component of D has the sign of the value;
//   (H)  the place where the proof of Lemma H has no room, as one fixed
//        instance per format. Case 2a of that proof bounds the exact sum of
//        an addition by (2^p + 1/2) lambda, where the other two cases stay
//        below it; a sum beyond that bound could have a roundoff above
//        lambda / 2. The expansion
//            2^(p-1) - 1,   2^p,   (2^p - 1) 2^(p+1)
//        (four bits: 111, 10000, 111100000) added to itself reaches the
//        bound: at its fifth addition the running sum is (3/2) lambda, the
//        component (2^p - 1) lambda, the exact sum (2^p + 1/2) lambda and the
//        roundoff lambda / 2, each the largest that the proof allows. The
//        instance needs a window of 2p + 1 positions, which (P) has only in
//        the deep tier and only for four bits; (P) counts the sums with an
//        addition at the bound that it meets, and requires no number;
//   (13) Theorem 13 of the paper is refuted by the search, not by an example
//        written into it: among the sums of two NONADJACENT expansions it
//        finds results that are not strongly nonoverlapping, and prints the
//        first; among the chains it counts the C1 and C2 that are not, which
//        are the operands that the paper's theorem does not admit.
//
// What it does not cover: any format with more than 5 bits (binary64 has 53:
// tests/test_orient2d_stage_d.cpp checks the same statements on the
// expansions that the library computes), windows wider than those below,
// and operands with more components. The proof has no such limit; this
// program is a check of the proof, not a part of it.
//
// THE CONTROLS show that the checks can fail, and where the hypotheses are
// needed: with ties rounded away from zero the sum of two nonadjacent
// expansions does not always have the shape (S); operands that are merely
// nonoverlapping give overlapping sums, and the lemma fails; operands with
// runs of adjacent powers of two (which (S) excludes and "of two adjacent
// components the smaller is a power of two" alone would admit) give
// overlapping sums; Fast_Two_Sum with the smaller operand first is not
// exact; Two_Two_Diff of adjacent pairs is not nonadjacent; the bound of
// Lemma R cannot be halved; and the instance of (H) with one bit more in its
// smallest component, which takes it out of the shape (S), has a roundoff
// of lambda where the lemma allows half of that, and a sum that overlaps.
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "check.h"

using namespace shewchuk_test;

namespace {

// ---------------------------------------------------------------------------
// The format: a number is an integer; it is representable if its set bits
// span at most `bits` positions. There is no largest exponent, and the
// smallest is that of an integer: the sum of two integers is one, so nothing
// underflows.
// ---------------------------------------------------------------------------
using Number = std::int64_t;

std::uint64_t magnitude(Number x) {
  return x < 0 ? static_cast<std::uint64_t>(-x) : static_cast<std::uint64_t>(x);
}
// The positions of the highest and of the lowest set bit of a nonzero number.
int top_bit(Number x) { return static_cast<int>(std::bit_width(magnitude(x))) - 1; }
int low_bit(Number x) { return std::countr_zero(magnitude(x)); }
bool power_of_two(Number x) { return std::has_single_bit(magnitude(x)); }
int sign_of(Number x) { return (x > 0) - (x < 0); }

enum class Ties { to_even, away_from_zero };

struct Format {
  int bits;
  Ties ties = Ties::to_even;

  bool holds(Number x) const { return x == 0 || top_bit(x) - low_bit(x) < bits; }
  // The representable number nearest to x.
  Number rounded(Number x) const {
    if (holds(x)) return x;
    const std::uint64_t a = magnitude(x);
    const int shift = top_bit(x) + 1 - bits;
    std::uint64_t kept = a >> shift;
    const std::uint64_t rest = a & ((std::uint64_t{1} << shift) - 1);
    const std::uint64_t half = std::uint64_t{1} << (shift - 1);
    if (rest > half || (rest == half && (ties == Ties::away_from_zero || (kept & 1) != 0))) kept++;
    const Number result = static_cast<Number>(kept << shift);
    return x < 0 ? -result : result;
  }

  // The operations of the format, and the macros of predicates.c on them,
  // statement by statement (src/predicates.cpp, "The arithmetic macros").
  Number add(Number a, Number b) const { return rounded(a + b); }
  Number sub(Number a, Number b) const { return rounded(a - b); }
  void fast_two_sum(Number a, Number b, Number& x, Number& y) const {
    x = add(a, b);
    const Number bvirt = sub(x, a);
    y = sub(b, bvirt);
  }
  void two_sum(Number a, Number b, Number& x, Number& y) const {
    x = add(a, b);
    const Number bvirt = sub(x, a);
    const Number avirt = sub(x, bvirt);
    const Number bround = sub(b, bvirt);
    const Number around = sub(a, avirt);
    y = add(around, bround);
  }
  void two_diff(Number a, Number b, Number& x, Number& y) const {
    x = sub(a, b);
    const Number bvirt = sub(a, x);
    const Number avirt = add(x, bvirt);
    const Number bround = sub(bvirt, b);
    const Number around = sub(a, avirt);
    y = add(around, bround);
  }
  void two_one_diff(Number a1, Number a0, Number b, Number& x2, Number& x1, Number& x0) const {
    Number i;
    two_diff(a0, b, i, x0);
    two_sum(a1, i, x2, x1);
  }
  void two_two_diff(Number a1, Number a0, Number b1, Number b0, Number& x3, Number& x2, Number& x1,
                    Number& x0) const {
    Number j, zero;
    two_one_diff(a1, a0, b0, j, zero, x0);
    two_one_diff(j, zero, b1, x3, x2, x1);
  }
  // fast_expansion_sum_zeroelim() of src/predicates.cpp, statement by
  // statement.
  int fast_expansion_sum_zeroelim(int elen, const Number* e, int flen, const Number* f,
                                  Number* h) const {
    Number Q, Qnew, hh;
    int eindex, findex, hindex;
    Number enow, fnow;

    enow = e[0];
    fnow = f[0];
    eindex = findex = 0;
    if ((fnow > enow) == (fnow > -enow)) {
      Q = enow;
      if (++eindex < elen) enow = e[eindex];
    } else {
      Q = fnow;
      if (++findex < flen) fnow = f[findex];
    }
    hindex = 0;
    if ((eindex < elen) && (findex < flen)) {
      if ((fnow > enow) == (fnow > -enow)) {
        fast_two_sum(enow, Q, Qnew, hh);
        if (++eindex < elen) enow = e[eindex];
      } else {
        fast_two_sum(fnow, Q, Qnew, hh);
        if (++findex < flen) fnow = f[findex];
      }
      Q = Qnew;
      if (hh != 0) {
        h[hindex++] = hh;
      }
      while ((eindex < elen) && (findex < flen)) {
        if ((fnow > enow) == (fnow > -enow)) {
          two_sum(Q, enow, Qnew, hh);
          if (++eindex < elen) enow = e[eindex];
        } else {
          two_sum(Q, fnow, Qnew, hh);
          if (++findex < flen) fnow = f[findex];
        }
        Q = Qnew;
        if (hh != 0) {
          h[hindex++] = hh;
        }
      }
    }
    while (eindex < elen) {
      two_sum(Q, enow, Qnew, hh);
      if (++eindex < elen) enow = e[eindex];
      Q = Qnew;
      if (hh != 0) {
        h[hindex++] = hh;
      }
    }
    while (findex < flen) {
      two_sum(Q, fnow, Qnew, hh);
      if (++findex < flen) fnow = f[findex];
      Q = Qnew;
      if (hh != 0) {
        h[hindex++] = hh;
      }
    }
    if ((Q != 0) || (hindex == 0)) {
      h[hindex++] = Q;
    }
    return hindex;
  }
};

// ---------------------------------------------------------------------------
// Expansions and their shapes
// ---------------------------------------------------------------------------
const int MAX_COMPONENTS = 16;

// The nonzero components, the smallest first.
struct Expansion {
  int length = 0;
  Number c[MAX_COMPONENTS];
};

// The shapes, each a subset of the next. The first two and the fifth are the
// paper's; (S) is the one of the theorem; "powers" is (S) without its last
// clause: of two adjacent components the smaller is a power of two, and
// nothing is asked of the component below it.
enum Shape { NONADJACENT = 0, STRONGLY, SHAPE_S, POWERS, ORDERED, OVERLAPPING, NUM_SHAPES };
const char* const SHAPE_NAME[NUM_SHAPES] = {
    "nonadjacent", "strongly nonoverlapping", "(S)", "smaller of two adjacent ones a power of two",
    "nonoverlapping and in order", "OVERLAPPING OR OUT OF ORDER"};

Shape shape_of(const Number* h, int length) {
  bool nonadjacent = true, strongly = true, shape_s = true, powers = true;
  bool previous_pair_adjacent = false;
  for (int i = 1; i < length; i++) {
    const int top = top_bit(h[i - 1]), low = low_bit(h[i]);
    if (low <= top) return OVERLAPPING;
    const bool adjacent = low == top + 1;
    if (adjacent) {
      nonadjacent = false;
      if (!power_of_two(h[i - 1])) powers = shape_s = strongly = false;
      if (!power_of_two(h[i])) strongly = false;
      if (previous_pair_adjacent) shape_s = strongly = false;
    }
    previous_pair_adjacent = adjacent;
  }
  return nonadjacent ? NONADJACENT : strongly ? STRONGLY : shape_s ? SHAPE_S : powers ? POWERS : ORDERED;
}
Shape shape_of(const Expansion& e) { return shape_of(e.c, e.length); }

Number value_of(const Expansion& e) {
  Number sum = 0;
  for (int i = 0; i < e.length; i++) sum += e.c[i];
  return sum;
}

// Every nonzero number of the format whose bits lie in [0, window), the
// smallest magnitude first, each with both signs.
std::vector<Number> numbers_of(const Format& format, int window) {
  std::vector<Number> numbers;
  for (Number m = 1; m < (Number{1} << window); m++) {
    if (!format.holds(m)) continue;
    numbers.push_back(m);
    numbers.push_back(-m);
  }
  return numbers;
}

// Every expansion of a shape no weaker than `weakest` with 1 to `components`
// components that are numbers of the window: visit(expansion) for each, one
// after the other, nothing stored.
template <class Visit>
void grow(Expansion& now, const std::vector<Number>& numbers, int components, Shape weakest,
          Visit& visit) {
  for (const Number x : numbers) {
    if (now.length > 0 && low_bit(x) <= top_bit(now.c[now.length - 1])) continue;
    now.c[now.length++] = x;
    if (shape_of(now) <= weakest) {
      visit(now);
      if (now.length < components) grow(now, numbers, components, weakest, visit);
    }
    now.length--;
  }
}
template <class Visit>
void for_each_expansion(const Format& format, int window, int components, Shape weakest,
                        Visit&& visit) {
  Expansion now;
  grow(now, numbers_of(format, window), components, weakest, visit);
}
// The same as a list, for the checks that pair every one with every other.
std::vector<Expansion> expansions_of(const Format& format, int window, int components,
                                     Shape weakest) {
  std::vector<Expansion> all;
  for_each_expansion(format, window, components, weakest,
                     [&](const Expansion& e) { all.push_back(e); });
  return all;
}

void print(const Expansion& e) {
  if (e.length == 0) std::printf("0");
  for (int i = 0; i < e.length; i++) {
    std::printf("%s%s", i ? ", " : "", e.c[i] < 0 ? "-" : "");
    for (int bit = top_bit(e.c[i]); bit >= 0; bit--) {
      std::printf("%c", ((magnitude(e.c[i]) >> bit) & 1) != 0 ? '1' : '0');
    }
  }
}

// ---------------------------------------------------------------------------
// The algorithm as the proof has it (section 4 of the page): the nonzero
// components of both operands in order of nondecreasing magnitude,
//     Q_1 = g_1,   x_i = Q_(i-1) + g_i,   Q_i = fl(x_i),   r_i = x_i - Q_i,
// and the result is the nonzero ones among r_2, ..., r_N, Q_N. The roundoff
// is taken from the integers, not from Two_Sum.
// ---------------------------------------------------------------------------
// Which of two components of the same magnitude comes first. The proof
// allows either; the routine takes the one of `e` exactly if the one of `f`
// is negative (its comparison is `(fnow > enow) == (fnow > -enow)`).
enum class TieOrder { e_first, f_first, as_the_routine };

struct Sum {
  Expansion h;
  bool had_tie = false;
  // Lemma H: every roundoff is at most half the lowest set bit of every
  // component that is added after it.
  bool lemma = true;
  // Lemma R, at every addition, with the smallest c that it admits; and the
  // same with half of its bound, which is not a lemma (the control).
  bool roundoffs_bounded = true, roundoffs_within_half = true;
  // What the three cases of the proof of Lemma H show of every addition but
  // the last: the exact sum x_i is at most (2^p + 1/2) lambda_i in
  // magnitude. (The lemma follows from it, and not it from the lemma.)
  bool within_the_cases = true;
  // The additions whose exact sum is (2^p + 1/2) lambda_i in magnitude, the
  // bound of Case 2a of the proof of Lemma H: how many, and of the first of
  // them the index i of the page, the running sum Q_(i-1), the component g_i
  // and the roundoff r_i.
  int at_the_bound = 0, bound_index = 0;
  Number bound_running_sum = 0, bound_component = 0, bound_roundoff = 0;
};

Sum sum_of(const Format& format, const Expansion& e, const Expansion& f, TieOrder order) {
  Sum sum;
  Number g[2 * MAX_COMPONENTS];
  int count = 0, a = 0, b = 0;
  while (a < e.length || b < f.length) {
    bool take_e;
    if (a == e.length) {
      take_e = false;
    } else if (b == f.length) {
      take_e = true;
    } else {
      const std::uint64_t x = magnitude(e.c[a]), y = magnitude(f.c[b]);
      if (x == y) {
        sum.had_tie = true;
        take_e = order == TieOrder::e_first || (order == TieOrder::as_the_routine && f.c[b] < 0);
      } else {
        take_e = x < y;
      }
    }
    g[count++] = take_e ? e.c[a++] : f.c[b++];
  }
  if (count == 0) return sum;
  // lowest[i]: the lowest set bit among g[i + 1], g[i + 2], ...
  int lowest[2 * MAX_COMPONENTS];
  lowest[count - 1] = 63;
  for (int i = count - 2; i >= 0; i--) {
    const int low = low_bit(g[i + 1]);
    lowest[i] = low < lowest[i + 1] ? low : lowest[i + 1];
  }
  Number q = g[0];
  std::uint64_t added = magnitude(g[0]), roundoffs = 0;  // M_i and rho_i of the page
  for (int i = 1; i < count; i++) {
    const Number x = q + g[i];
    const Number before = q;
    q = format.rounded(x);
    const Number r = x - q;
    added += magnitude(g[i]);
    if (lowest[i] < 63) {
      // Twice (2^p + 1/2) lambda_i.
      const std::uint64_t bound = ((std::uint64_t{2} << format.bits) + 1) << lowest[i];
      if (2 * magnitude(x) > bound) sum.within_the_cases = false;
      if (2 * magnitude(x) == bound && sum.at_the_bound++ == 0) {
        sum.bound_index = i + 1;
        sum.bound_running_sum = before, sum.bound_component = g[i], sum.bound_roundoff = r;
      }
    }
    if (r == 0) continue;
    sum.h.c[sum.h.length++] = r;
    if (lowest[i] < 63 && 2 * magnitude(r) > (std::uint64_t{1} << lowest[i])) sum.lemma = false;
    // The smallest c with M_i <= (1 - 2^-p) 2^c: the number of bits of M_i,
    // or one more.
    roundoffs += magnitude(r);
    int c = static_cast<int>(std::bit_width(added));
    const std::uint64_t ones = (std::uint64_t{1} << format.bits) - 1;
    if ((added << format.bits) > (ones << c)) c++;
    if ((roundoffs << format.bits) >= (std::uint64_t{1} << c)) sum.roundoffs_bounded = false;
    if ((roundoffs << (format.bits + 1)) >= (std::uint64_t{1} << c)) sum.roundoffs_within_half = false;
  }
  if (q != 0) sum.h.c[sum.h.length++] = q;
  return sum;
}

// What the routine returns for two operands without zeros among their
// components (an operand of no components is the array {0}).
Expansion routine_sum(const Format& format, const Expansion& e, const Expansion& f) {
  const Number zero = 0;
  Number h[2 * MAX_COMPONENTS];
  const int length = format.fast_expansion_sum_zeroelim(e.length ? e.length : 1, e.length ? e.c : &zero,
                                                        f.length ? f.length : 1, f.length ? f.c : &zero, h);
  Expansion result;
  if (length == 1 && h[0] == 0) return result;
  if (length > MAX_COMPONENTS) {
    std::printf("the routine returned %d components\n", length);
    std::exit(2);
  }
  result.length = length;
  for (int i = 0; i < length; i++) result.c[i] = h[i];
  return result;
}

bool same(const Expansion& a, const Expansion& b) {
  if (a.length != b.length) return false;
  for (int i = 0; i < a.length; i++) {
    if (a.c[i] != b.c[i]) return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// What is counted
// ---------------------------------------------------------------------------
struct Example {
  bool have = false;
  Expansion e, f, h;
  void keep(const Expansion& e_, const Expansion& f_, const Expansion& h_) {
    if (have) return;
    have = true, e = e_, f = f_, h = h_;
  }
  void show(const char* what) const {
    if (!have) return;
    std::printf("      %s: ", what);
    print(e);
    std::printf("  +  ");
    print(f);
    std::printf("  ->  ");
    print(h);
    std::printf("\n");
  }
};

struct Totals {
  long sums = 0;
  long shape[NUM_SHAPES] = {};        // of the results
  long not_the_shape = 0;             // a result without the shape (S)
  long lemma_fails = 0;               // Lemma H
  long roundoffs_unbounded = 0;       // Lemma R
  long roundoffs_beyond_half = 0;     // Lemma R with half of its bound
  long not_the_value = 0;             // the components do not add up to e + f
  long wrong_sign = 0;                // the last component has another sign than the value
  long not_the_routine = 0;           // the port returns something else
  long beyond_the_cases = 0;          // an exact sum above the bound of the cases of Lemma H
  long at_the_bound = 0;              // sums with an addition at that bound: counted
  // Theorem 13: both operands nonadjacent (hence strongly nonoverlapping),
  // and the result is not strongly nonoverlapping.
  long nonadjacent_operands = 0, theorem_13_fails = 0;
  Example first_bad, first_lemma, first_13, first_routine;

  bool clean() const {
    return not_the_shape == 0 && lemma_fails == 0 && roundoffs_unbounded == 0 &&
           not_the_value == 0 && wrong_sign == 0 && not_the_routine == 0 && beyond_the_cases == 0;
  }
};

// One sum of the algorithm, checked.
void check_sum(Totals& totals, const Expansion& e, const Expansion& f, const Sum& sum,
               bool operands_nonadjacent) {
  totals.sums++;
  const Shape shape = shape_of(sum.h);
  totals.shape[shape]++;
  if (shape > SHAPE_S) {
    totals.not_the_shape++;
    totals.first_bad.keep(e, f, sum.h);
  }
  if (!sum.lemma) {
    totals.lemma_fails++;
    totals.first_lemma.keep(e, f, sum.h);
  }
  if (!sum.roundoffs_bounded) totals.roundoffs_unbounded++;
  if (!sum.roundoffs_within_half) totals.roundoffs_beyond_half++;
  if (!sum.within_the_cases) totals.beyond_the_cases++;
  if (sum.at_the_bound) totals.at_the_bound++;
  const Number value = value_of(e) + value_of(f);
  if (value_of(sum.h) != value) totals.not_the_value++;
  if (sign_of(sum.h.length ? sum.h.c[sum.h.length - 1] : 0) != sign_of(value)) totals.wrong_sign++;
  if (operands_nonadjacent) {
    totals.nonadjacent_operands++;
    if (shape > STRONGLY) {
      totals.theorem_13_fails++;
      totals.first_13.keep(e, f, sum.h);
    }
  }
}

// One pair of operands: the algorithm with both orders of a tie, and the
// routine against the algorithm with the routine's order.
Expansion examine_pair(Totals& totals, const Format& format, const Expansion& e, const Expansion& f,
                       bool operands_nonadjacent) {
  const Sum first = sum_of(format, e, f, TieOrder::e_first);
  check_sum(totals, e, f, first, operands_nonadjacent);
  const Expansion routine = routine_sum(format, e, f);
  if (!first.had_tie) {
    if (!same(routine, first.h)) {
      totals.not_the_routine++;
      totals.first_routine.keep(e, f, routine);
    }
    return routine;
  }
  check_sum(totals, e, f, sum_of(format, e, f, TieOrder::f_first), operands_nonadjacent);
  const Sum as_the_routine = sum_of(format, e, f, TieOrder::as_the_routine);
  if (!same(routine, as_the_routine.h)) {
    totals.not_the_routine++;
    totals.first_routine.keep(e, f, routine);
  }
  return routine;
}

void print_totals(const Totals& totals) {
  std::printf("    %ld sums:", totals.sums);
  for (int shape = 0; shape < NUM_SHAPES; shape++) {
    if (totals.shape[shape]) std::printf(" %ld %s;", totals.shape[shape], SHAPE_NAME[shape]);
  }
  std::printf("\n    without the shape (S): %ld; Lemma H fails: %ld; Lemma R fails: %ld; not the "
              "value: %ld; the last component has not the sign of the value: %ld; the routine "
              "returns something else: %ld\n",
              totals.not_the_shape, totals.lemma_fails, totals.roundoffs_unbounded,
              totals.not_the_value, totals.wrong_sign, totals.not_the_routine);
  std::printf("    an exact sum beyond (2^p + 1/2) lambda, the bound of the cases of Lemma H: "
              "%ld; sums with an addition at that bound: %ld\n",
              totals.beyond_the_cases, totals.at_the_bound);
  totals.first_bad.show("first without the shape (S)");
  totals.first_lemma.show("first where Lemma H fails");
  totals.first_routine.show("first that the routine sums differently (its result)");
  if (totals.nonadjacent_operands) {
    std::printf("    Theorem 13: of %ld sums of two nonadjacent expansions, %ld are not strongly "
                "nonoverlapping\n",
                totals.nonadjacent_operands, totals.theorem_13_fails);
    totals.first_13.show("the first");
  }
}

// ---------------------------------------------------------------------------
// (T) and (D)
// ---------------------------------------------------------------------------
struct TransformationCount {
  long pairs = 0, two_sum = 0, two_diff = 0, fast_two_sum = 0, fast_two_sum_smaller_first = 0;
};

// Every pair of numbers of the window, zero among them.
TransformationCount transformations(const Format& format, int window) {
  TransformationCount count;
  std::vector<Number> numbers = numbers_of(format, window);
  numbers.push_back(0);
  for (const Number a : numbers) {
    for (const Number b : numbers) {
      count.pairs++;
      Number x, y;
      format.two_sum(a, b, x, y);
      if (x != format.rounded(a + b) || x + y != a + b) count.two_sum++;
      format.two_diff(a, b, x, y);
      if (x != format.rounded(a - b) || x + y != a - b) count.two_diff++;
      format.fast_two_sum(a, b, x, y);
      const bool exact = x == format.rounded(a + b) && x + y == a + b;
      // The routine also calls it with a zero in either place.
      if (magnitude(a) >= magnitude(b) || a == 0) {
        if (!exact) count.fast_two_sum++;
      } else if (!exact) {
        count.fast_two_sum_smaller_first++;
      }
    }
  }
  return count;
}

struct DiffCount {
  long calls = 0, not_the_value = 0, not_nonadjacent = 0, not_representable = 0;
};

// Two_Two_Diff of every two pairs (a1, a0) and (b1, b0) of the window. A
// pair is a product with its roundoff as Two_Product returns them: both
// zero, or a0 zero, or a0 below a1 and nonadjacent to it. With
// `adjacent_pairs` the pairs are those that are in order and ADJACENT: the
// control.
DiffCount two_two_diffs(const Format& format, int window, bool adjacent_pairs) {
  struct Pair {
    Number high, low;
  };
  std::vector<Pair> pairs;
  const std::vector<Number> numbers = numbers_of(format, window);
  if (!adjacent_pairs) pairs.push_back({0, 0});
  for (const Number high : numbers) {
    if (!adjacent_pairs) pairs.push_back({high, 0});
    for (const Number low : numbers) {
      if (low_bit(high) <= top_bit(low)) continue;
      const bool adjacent = low_bit(high) == top_bit(low) + 1;
      if (adjacent == adjacent_pairs) pairs.push_back({high, low});
    }
  }
  DiffCount count;
  for (const Pair& a : pairs) {
    for (const Pair& b : pairs) {
      count.calls++;
      Number x[4];
      format.two_two_diff(a.high, a.low, b.high, b.low, x[3], x[2], x[1], x[0]);
      if (x[0] + x[1] + x[2] + x[3] != a.high + a.low - b.high - b.low) count.not_the_value++;
      Expansion result;
      for (const Number component : x) {
        if (!format.holds(component)) count.not_representable++;
        if (component != 0) result.c[result.length++] = component;
      }
      if (shape_of(result) != NONADJACENT) count.not_nonadjacent++;
    }
  }
  return count;
}

// ---------------------------------------------------------------------------
// (P): every pair of expansions of a shape
// ---------------------------------------------------------------------------
Totals pairs(const Format& format, int window, int components, Shape weakest) {
  const std::vector<Expansion> all = expansions_of(format, window, components, weakest);
  std::vector<bool> nonadjacent;
  for (const Expansion& e : all) nonadjacent.push_back(shape_of(e) == NONADJACENT);
  Totals totals;
  for (std::size_t i = 0; i < all.size(); i++) {
    for (std::size_t j = 0; j < all.size(); j++) {
      examine_pair(totals, format, all[i], all[j], nonadjacent[i] && nonadjacent[j]);
    }
  }
  std::printf("  %d bits, window of %d positions, up to %d components: %zu expansions\n", format.bits,
              window, components, all.size());
  print_totals(totals);
  return totals;
}

// ---------------------------------------------------------------------------
// (Z): zeros among the components
// ---------------------------------------------------------------------------
struct ZeroCount {
  long calls = 0, differences = 0;
};

// Every pair of nonadjacent expansions of up to four components in the
// window, each written into an array of four with its zeros at every
// possible place (a Two_Two_Diff has four components, any of them zero):
// the routine must return what it returns for the components alone.
ZeroCount zero_placements(const Format& format, int window) {
  std::vector<Expansion> all = expansions_of(format, window, 4, NONADJACENT);
  all.push_back(Expansion{});
  // For every expansion: its arrays of four.
  struct Padded {
    Number c[4];
  };
  std::vector<std::vector<Padded>> padded(all.size());
  for (std::size_t i = 0; i < all.size(); i++) {
    for (int mask = 0; mask < 16; mask++) {
      if (std::popcount(static_cast<unsigned>(mask)) != all[i].length) continue;
      Padded p;
      int next = 0;
      for (int slot = 0; slot < 4; slot++) p.c[slot] = ((mask >> slot) & 1) != 0 ? all[i].c[next++] : 0;
      padded[i].push_back(p);
    }
  }
  ZeroCount count;
  for (std::size_t i = 0; i < all.size(); i++) {
    for (std::size_t j = 0; j < all.size(); j++) {
      const Expansion expected = routine_sum(format, all[i], all[j]);
      for (const Padded& e : padded[i]) {
        for (const Padded& f : padded[j]) {
          count.calls++;
          Number h[8];
          const int length = format.fast_expansion_sum_zeroelim(4, e.c, 4, f.c, h);
          Expansion result;
          if (!(length == 1 && h[0] == 0)) {
            result.length = length;
            for (int k = 0; k < length; k++) result.c[k] = h[k];
          }
          if (!same(result, expected)) count.differences++;
        }
      }
    }
  }
  return count;
}

// ---------------------------------------------------------------------------
// (C): the chains of stage D
// ---------------------------------------------------------------------------
// A set of expansions of up to 12 components that fit 16 bits each.
class ExpansionSet {
 public:
  struct Key {
    std::int16_t length = -1;
    std::int16_t c[12] = {};
  };
  explicit ExpansionSet(std::size_t slots = 1024) : table_(slots) {}
  // True if the expansion was not in the set.
  bool insert(const Expansion& e) {
    if (2 * (size_ + 1) > table_.size()) grow();
    Key key;
    if (e.length > 12) {
      std::printf("an expansion of %d components in a set\n", e.length);
      std::exit(2);
    }
    key.length = static_cast<std::int16_t>(e.length);
    for (int i = 0; i < e.length; i++) {
      if (e.c[i] != static_cast<std::int16_t>(e.c[i])) {
        std::printf("a component that does not fit 16 bits in a set\n");
        std::exit(2);
      }
      key.c[i] = static_cast<std::int16_t>(e.c[i]);
    }
    return place(key);
  }
  std::size_t size() const { return size_; }
  template <class F>
  void for_each(F&& f) const {
    for (const Key& key : table_) {
      if (key.length < 0) continue;
      Expansion e;
      e.length = key.length;
      for (int i = 0; i < key.length; i++) e.c[i] = key.c[i];
      f(e);
    }
  }

 private:
  static std::size_t hash(const Key& key) {
    std::uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < key.length; i++) {
      h = (h ^ static_cast<std::uint16_t>(key.c[i])) * 1099511628211ull;
    }
    return static_cast<std::size_t>(h ^ (h >> 29));
  }
  bool place(const Key& key) {
    std::size_t at = hash(key) & (table_.size() - 1);
    while (table_[at].length >= 0) {
      if (std::memcmp(&table_[at], &key, sizeof key) == 0) return false;
      at = (at + 1) & (table_.size() - 1);
    }
    table_[at] = key;
    size_++;
    return true;
  }
  void grow() {
    std::vector<Key> old;
    old.swap(table_);
    table_.assign(old.size() * 2, Key{});
    size_ = 0;
    for (const Key& key : old) {
      if (key.length >= 0) place(key);
    }
  }
  std::vector<Key> table_;
  std::size_t size_ = 0;
};

struct ChainCount {
  std::size_t operands = 0;
  // Per sum (C1 = B + u, C2 = C1 + u', D = C2 + u''): the distinct left
  // operands, how many of them are not strongly nonoverlapping, and the
  // sums.
  std::size_t left[3] = {}, left_not_strongly[3] = {};
  Totals sums[3];
  long not_strongly_d = 0;
};

// Every chain D = ((B + u) + u') + u'' whose four operands are nonadjacent
// expansions of up to four components in the window, or zero. The sums are
// the routine's; the results of a sum are kept as a set, so that every
// distinct C1 meets every u', and every distinct C2 every u''.
ChainCount chains(const Format& format, int window) {
  std::vector<Expansion> operands = expansions_of(format, window, 4, NONADJACENT);
  operands.push_back(Expansion{});
  ChainCount count;
  count.operands = operands.size();
  ExpansionSet level;
  for (const Expansion& b : operands) level.insert(b);
  for (int step = 0; step < 3; step++) {
    ExpansionSet next;
    count.left[step] = level.size();
    level.for_each([&](const Expansion& left) {
      if (shape_of(left) > STRONGLY) count.left_not_strongly[step]++;
      for (const Expansion& u : operands) {
        const Expansion result = examine_pair(count.sums[step], format, left, u, false);
        if (step < 2) {
          next.insert(result);
        } else if (shape_of(result) > STRONGLY) {
          count.not_strongly_d++;
        }
      }
    });
    level = next;
  }
  return count;
}

void print_chains(const Format& format, int window, const ChainCount& count) {
  std::printf("  %d bits, window of %d positions: %zu operands (nonadjacent, up to 4 components, "
              "and zero)\n",
              format.bits, window, count.operands);
  const char* const name[3] = {"C1 = B + u", "C2 = C1 + u'", "D = C2 + u''"};
  const char* const left[3] = {"B", "C1", "C2"};
  for (int step = 0; step < 3; step++) {
    std::printf("   %s: %zu distinct %s, of which %zu are not strongly nonoverlapping\n", name[step],
                count.left[step], left[step], count.left_not_strongly[step]);
    print_totals(count.sums[step]);
  }
  std::printf("   of the D, %ld are not strongly nonoverlapping\n", count.not_strongly_d);
}

// ---------------------------------------------------------------------------
// (H): the bound of Case 2a of Lemma H, attained
// ---------------------------------------------------------------------------
// 2^(p-1) - 1, 2^p, (2^p - 1) 2^(p+1): the largest number that is not
// adjacent to 2^p, then 2^p, then p ones directly above it. It has the shape
// (S) and is not strongly nonoverlapping. With `one_bit_more`, 2^p - 1 in
// the place of the first component: p ones directly below 2^p, so that both
// pairs are adjacent and the expansion is nonoverlapping, in order, and not
// of the shape (S). That is the control.
Expansion bound_instance(const Format& format, bool one_bit_more) {
  const int p = format.bits;
  Expansion e;
  e.length = 3;
  e.c[0] = (Number{1} << (one_bit_more ? p : p - 1)) - 1;
  e.c[1] = Number{1} << p;
  e.c[2] = ((Number{1} << p) - 1) << (p + 1);
  return e;
}

struct BoundCheck {
  Totals totals;
  Sum sum;
  bool operand_as_expected = false;  // (S), and not strongly nonoverlapping
  bool at_the_bound = false;         // the fifth addition, with the four values of the proof
  bool result_as_expected = false;   // -2, 2^p, -2^(p+1), 2^(2p+2)
};

BoundCheck bound_check(const Format& format) {
  const int p = format.bits;
  const Number lambda = Number{1} << (p + 1);
  const Expansion e = bound_instance(format, false);
  BoundCheck check;
  check.operand_as_expected = shape_of(e) == SHAPE_S;
  for (int i = 0; i < e.length; i++) {
    check.operand_as_expected = check.operand_as_expected && format.holds(e.c[i]);
  }
  // Both orders of the three pairs of equal components, and the routine.
  examine_pair(check.totals, format, e, e, false);
  check.sum = sum_of(format, e, e, TieOrder::as_the_routine);
  // Q_4 = (3/2) lambda, g_5 = (2^p - 1) lambda, x_5 = (2^p + 1/2) lambda,
  // r_5 = lambda / 2.
  check.at_the_bound = check.sum.at_the_bound == 1 && check.sum.bound_index == 5 &&
                       2 * check.sum.bound_running_sum == 3 * lambda &&
                       check.sum.bound_component == ((Number{1} << p) - 1) * lambda &&
                       2 * check.sum.bound_roundoff == lambda;
  const Expansion& h = check.sum.h;
  check.result_as_expected = h.length == 4 && h.c[0] == -2 && h.c[1] == (Number{1} << p) &&
                             h.c[2] == -lambda && h.c[3] == (Number{1} << (2 * p + 2));
  std::printf("(H) the bound of Case 2a of Lemma H: ");
  print(e);
  std::printf(" added to itself gives ");
  print(h);
  std::printf("\n    the operand has the shape (S) and is not strongly nonoverlapping: %s; the "
              "result has the shape (S): %s\n    the fifth addition has the running sum (3/2) "
              "lambda, the component (2^p - 1) lambda, the exact sum\n    (2^p + 1/2) lambda and "
              "the roundoff lambda / 2 (lambda = 2^%d): %s; Lemma H holds: %s\n",
              check.operand_as_expected ? "yes" : "NO", shape_of(h) <= SHAPE_S ? "yes" : "NO", p + 1,
              check.at_the_bound ? "yes" : "NO", check.sum.lemma ? "yes" : "NO");
  return check;
}

// ---------------------------------------------------------------------------
// The tiers
// ---------------------------------------------------------------------------
struct Plan {
  int bits;
  int transformations_window;
  int diff_window;
  int pairs_window, pairs_components;
  int second_pairs_window, second_pairs_components;  // 0: none
  int zeros_window;
  int chains_window;
};

int run(const Plan* plans, int count) {
  for (int index = 0; index < count; index++) {
    const Plan& plan = plans[index];
    const Format format{plan.bits};
    std::printf("=== significands of %d bits, ties to even\n", plan.bits);

    const TransformationCount t = transformations(format, plan.transformations_window);
    std::printf("(T) %ld pairs of numbers of a window of %d positions: Two_Sum not exact %ld, "
                "Two_Diff %ld, Fast_Two_Sum with the larger operand first %ld (with the smaller "
                "first: %ld)\n",
                t.pairs, plan.transformations_window, t.two_sum, t.two_diff, t.fast_two_sum,
                t.fast_two_sum_smaller_first);
    CHECK(t.two_sum == 0 && t.two_diff == 0 && t.fast_two_sum == 0);
    CHECK(t.pairs > 1000);

    const DiffCount d = two_two_diffs(format, plan.diff_window, false);
    std::printf("(D) %ld Two_Two_Diff of two nonadjacent pairs of a window of %d positions: not "
                "the value %ld, not nonadjacent and in order %ld, a component that the format "
                "does not hold %ld\n",
                d.calls, plan.diff_window, d.not_the_value, d.not_nonadjacent, d.not_representable);
    CHECK(d.not_the_value == 0 && d.not_nonadjacent == 0 && d.not_representable == 0);
    CHECK(d.calls > 100000);

    std::printf("(P) every pair of expansions of the shape (S):\n");
    const Totals p = pairs(format, plan.pairs_window, plan.pairs_components, SHAPE_S);
    CHECK(p.clean());
    CHECK(p.sums > 1000000);
    // (13): found by the search.
    CHECK(p.theorem_13_fails > 0);
    // The shapes between "nonadjacent" and (S) all occur among the results.
    CHECK(p.shape[NONADJACENT] > 0 && p.shape[STRONGLY] > 0 && p.shape[SHAPE_S] > 0);
    if (plan.second_pairs_window) {
      const Totals q =
          pairs(format, plan.second_pairs_window, plan.second_pairs_components, SHAPE_S);
      CHECK(q.clean());
      CHECK(q.theorem_13_fails > 0);
    }

    const ZeroCount z = zero_placements(format, plan.zeros_window);
    const BoundCheck h = bound_check(format);
    CHECK(h.operand_as_expected);
    CHECK(h.at_the_bound);
    CHECK(h.sum.lemma && h.result_as_expected && shape_of(h.sum.h) <= SHAPE_S);
    CHECK(h.totals.clean() && h.totals.sums == 2);

    std::printf("(Z) %ld calls of the routine with zeros among the components of its operands "
                "(nonadjacent, window of %d positions): %ld return something else than without "
                "the zeros\n",
                z.calls, plan.zeros_window, z.differences);
    CHECK(z.differences == 0);
    CHECK(z.calls > 100000);

    std::printf("(C) the chains of stage D:\n");
    const ChainCount c = chains(format, plan.chains_window);
    print_chains(format, plan.chains_window, c);
    for (int step = 0; step < 3; step++) CHECK(c.sums[step].clean());
    // The operands that Theorem 13 does not admit are there: some C1 and
    // some C2 are not strongly nonoverlapping, and some D.
    CHECK(c.left_not_strongly[0] == 0);
    CHECK(c.left_not_strongly[1] > 0 && c.left_not_strongly[2] > 0);
    CHECK(c.not_strongly_d > 0);
    CHECK(c.sums[2].sums > 1000000);
    std::printf("\n");
  }
  return finish("FAST-EXPANSION-SUM in toy formats: every sum of two expansions of the shape (S) "
                "has that shape");
}

// ---------------------------------------------------------------------------
// The controls: each must find what the checks above require to be absent.
// ---------------------------------------------------------------------------
int controls() {
  for (const int bits : {4, 5}) {
    std::printf("=== significands of %d bits\n", bits);
    const Format even{bits};

    // 1. Another tie rule. The theorem needs ties to even: with ties away
    // from zero the sum of two nonadjacent expansions is not always of the
    // shape (S).
    std::printf("1. ties away from zero, every pair of nonadjacent expansions:\n");
    const Totals away = pairs(Format{bits, Ties::away_from_zero}, 7, 3, NONADJACENT);
    CHECK(away.not_the_shape > 0);
    // Nothing else is wrong with it: the roundoffs are exact either way.
    CHECK(away.not_the_value == 0 && away.not_the_routine == 0);

    // 2. Operands that are nonoverlapping and in order, and no more: such an
    // expansion added to itself (the paper has an example of that kind
    // behind its proof of Theorem 13, with three components of four ones
    // each).
    std::printf("2. ties to even, an expansion that is nonoverlapping and in order, and no more, "
                "added to itself:\n");
    Totals ordered;
    for_each_expansion(even, 3 * bits, 3, ORDERED, [&](const Expansion& e) {
      if (shape_of(e) == ORDERED) examine_pair(ordered, even, e, e, false);
    });
    print_totals(ordered);
    CHECK(ordered.shape[OVERLAPPING] > 0);
    CHECK(ordered.lemma_fails > 0 && ordered.beyond_the_cases >= ordered.lemma_fails);
    CHECK(ordered.not_the_value == 0 && ordered.not_the_routine == 0);

    // 3. Runs of adjacent powers of two, which (S) excludes: an expansion of
    // such a shape added to itself.
    std::printf("3. ties to even, an expansion with runs of adjacent powers of two added to "
                "itself:\n");
    Totals self;
    for_each_expansion(even, 2 * bits + 1, bits + 2, POWERS, [&](const Expansion& e) {
      if (shape_of(e) == POWERS) examine_pair(self, even, e, e, false);
    });
    print_totals(self);
    CHECK(self.shape[OVERLAPPING] > 0);
    CHECK(self.lemma_fails > 0 && self.beyond_the_cases >= self.lemma_fails);
    CHECK(self.not_the_value == 0 && self.not_the_routine == 0);

    // 4. Fast_Two_Sum with the smaller operand first.
    const TransformationCount t = transformations(even, 8);
    std::printf("4. Fast_Two_Sum with the smaller operand first: not exact on %ld of %ld pairs\n",
                t.fast_two_sum_smaller_first, t.pairs);
    CHECK(t.fast_two_sum_smaller_first > 0);

    // 5. Two_Two_Diff of pairs that are adjacent.
    const DiffCount d = two_two_diffs(even, bits + 3, true);
    std::printf("5. Two_Two_Diff of two adjacent pairs: %ld of %ld results are not nonadjacent\n",
                d.not_nonadjacent, d.calls);
    CHECK(d.not_nonadjacent > 0);
    CHECK(d.not_the_value == 0);

    // 6. Lemma R with half of its bound, on the sums of the theorem.
    std::printf("6. ties to even, every pair of expansions of the shape (S): Lemma R with half of "
                "its bound\n");
    const Totals half = pairs(even, 7, 2, SHAPE_S);
    std::printf("    the roundoffs so far are beyond half the bound of Lemma R in %ld sums\n",
                half.roundoffs_beyond_half);
    CHECK(half.clean());
    CHECK(half.roundoffs_beyond_half > 0);

    // 7. The instance of (H) with one bit more in its smallest component:
    // 2^p - 1 is adjacent to 2^p, which is adjacent to the component above
    // it, so the expansion is not of the shape (S). The running sum of the
    // fifth addition is then 2 lambda where the proof has (3/2) lambda, the
    // exact sum (2^p + 1) lambda is beyond the bound of Case 2a, and the
    // roundoff is lambda.
    const Expansion one_bit_more = bound_instance(even, true);
    Totals beyond;
    examine_pair(beyond, even, one_bit_more, one_bit_more, false);
    const Sum beyond_sum = sum_of(even, one_bit_more, one_bit_more, TieOrder::as_the_routine);
    std::printf("7. the instance of (H) with one bit more in its smallest component, which is "
                "then nonoverlapping and in order, and no more:\n      ");
    print(one_bit_more);
    std::printf(" added to itself gives ");
    print(beyond_sum.h);
    std::printf("\n");
    print_totals(beyond);
    std::printf("\n");
    CHECK(shape_of(one_bit_more) == ORDERED);
    CHECK(beyond.lemma_fails == beyond.sums && beyond.sums == 2);
    CHECK(beyond.beyond_the_cases == beyond.sums);
    CHECK(beyond.shape[OVERLAPPING] == beyond.sums);
    CHECK(beyond_sum.at_the_bound == 0);
    CHECK(beyond.not_the_value == 0 && beyond.not_the_routine == 0);
  }
  return finish("the checks of the toy formats fail where a hypothesis of the theorem is taken away");
}

}  // namespace

int main(int argc, char** argv) {
  const char* mode = argc > 1 ? argv[1] : "quick";
  if (std::strcmp(mode, "controls") == 0) return controls();
  // bits; (T) window; (D) window; (P) window, components; (P) again; (Z) window; (C) window
  static const Plan QUICK[] = {{4, 9, 7, 7, 3, 0, 0, 5, 7}, {5, 9, 7, 7, 3, 0, 0, 5, 7}};
  static const Plan DEEP[] = {{4, 12, 9, 10, 3, 8, 4, 6, 9}, {5, 12, 9, 10, 3, 8, 4, 6, 9}};
  if (std::strcmp(mode, "quick") == 0) return run(QUICK, 2);
  if (std::strcmp(mode, "deep") == 0) return run(DEEP, 2);
  if (std::strcmp(mode, "plan") == 0 && argc == 11) {
    Plan plan;
    int* const fields[9] = {&plan.bits,
                            &plan.transformations_window,
                            &plan.diff_window,
                            &plan.pairs_window,
                            &plan.pairs_components,
                            &plan.second_pairs_window,
                            &plan.second_pairs_components,
                            &plan.zeros_window,
                            &plan.chains_window};
    for (int i = 0; i < 9; i++) *fields[i] = std::atoi(argv[2 + i]);
    return run(&plan, 1);
  }
  std::printf("usage: test_expansion_sum_toy [quick|deep|controls]\n"
              "       test_expansion_sum_toy plan BITS T D P COMPONENTS P2 COMPONENTS2 Z C\n");
  return 2;
}
