// Constructed inputs for the metamorphic tests (test_metamorphic.cpp).
//
// The corpus of generators.h stays inside the exponent range of the 1996
// paper. These families do not: their coordinates come from the whole binary64
// format, subnormal numbers and the largest binade included, and what is
// known about each case is known by construction, without evaluating a
// determinant:
//
//   ZERO             the determinant is exactly zero: two equal points; all
//                    points on an axis-parallel line or plane; points on a
//                    circle or sphere that is exactly representable (integer
//                    points on a common circle or sphere, reflections of one
//                    point, corners of an axis-parallel rectangle or box);
//                    points that are exact power-of-two multiples of one or
//                    two vectors;
//   LAST_POINT_SIDE  incircle, insphere: the other points are integer points
//                    on a circle or sphere whose centre and radius are known,
//                    and so is the side of it the last point is on;
//   NONE             nothing is known. These are the ZERO cases with one
//                    coordinate moved to an adjacent double, which makes most
//                    of them nonzero and none of them easy; coordinates drawn
//                    from the whole format; and nearly degenerate cases with
//                    short coordinates on one axis, which can be translated
//                    exactly over many binades ("thin", "near_rectangle").
//                    The relations between calls (test_metamorphic.cpp) are
//                    all there is to check.
//
// Like generators.h: deterministic, the same on every platform. Randomness
// comes from the splitmix64 stream only, and doubles are built from integer
// conversions, ldexp and negation, each of which is exact here. No
// expression makes two draws from a stream in an order that the compiler
// chooses (two operands of an operator, two arguments of a call): the test
// metamorphic.draw_order reads these sources for it
// (tools/check_draw_order.py), because the recorded hashes of the inputs see
// such a pair only where two compilers choose differently.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "generators.h"
#include "predicate_ids.h"

namespace shewchuk_test {

enum class Promise { NONE, ZERO, LAST_POINT_SIDE };

// The kinds of ZERO families, one count each in the test's tables.
enum ZeroKind {
  ZERO_EQUAL_POINTS,
  ZERO_AXIS_PARALLEL,
  ZERO_INTEGER_CIRCLE,   // integer points of a circle or sphere (Pythagorean tuples)
  ZERO_REFLECTIONS,      // reflections of one point in the coordinate planes and diagonals
  ZERO_BOX,              // corners of an axis-parallel rectangle or box
  ZERO_SCALED_VECTORS,   // power-of-two multiples of one vector (two in three dimensions)
  NUM_ZERO_KINDS
};

struct MetamorphicCase {
  double coords[MAX_COORDS];
  // LAST_POINT_SIDE: the exact sign of (radius^2 - distance^2 of the last
  // point from the centre): +1 inside, 0 on, -1 outside the circle or sphere
  // through the other points.
  int side = 0;
};

struct MetamorphicFamily {
  std::string name;  // "<predicate>/<family>"
  Pred pred;
  Promise promise;
  ZeroKind zero_kind;  // meaningful for Promise::ZERO
  // Exact translations to try on every case, in addition to what every case
  // gets: the family is made for them.
  int translations;
  // This many times the cases of an ordinary family.
  int share;
  std::function<void(Rng&, MetamorphicCase&)> fn;
};

// All families, in a fixed order.
const std::vector<MetamorphicFamily>& metamorphic_families();

// Streams the constructed cases: calls visit(family, case) for
// counts[predicate] cases of every family (times the family's share), in
// order. Each family has its own stream, seeded from its name. Nothing is
// stored.
template <class Visit>
void for_each_metamorphic_case(const long* counts, Visit&& visit) {
  for (const MetamorphicFamily& family : metamorphic_families()) {
    Hash64 seed;
    for (char ch : family.name) seed.add(static_cast<unsigned char>(ch));
    Rng rng(seed.value());
    for (long i = 0; i < counts[family.pred] * family.share; i++) {
      MetamorphicCase one;
      family.fn(rng, one);
      visit(family, static_cast<const MetamorphicCase&>(one));
    }
  }
}

// A double with a random sign whose highest set bit is at 2^exponent (clamped
// to the format: -1074 to 1023) and that has at most `bits` significant bits
// (fewer where the format has fewer: a number below 2^-1022 is subnormal).
// Exact: an integer below 2^53 times a power of two that loses no bit.
double double_at(Rng& r, int exponent, int bits);

// The double next to x: one representable value up (toward +infinity) or
// down. Used to move a coordinate off a degenerate position. x is finite; the
// largest double is moved down whatever `up` says.
double adjacent_double(double x, bool up);

}  // namespace shewchuk_test
