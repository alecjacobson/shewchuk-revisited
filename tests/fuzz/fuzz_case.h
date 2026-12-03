// The input of the fuzz target: how a string of bytes becomes one call of
// one predicate, and how a call is changed into a neighbouring one.
//
// Raw bytes read as doubles are almost always in general position or not
// finite, so that the first filter (or the test for non-finite coordinates)
// decides everything. This mapping is built so that every byte string is a
// call, and so that the calls behind the first filter are a few bytes away
// from each other.
//
// THE FORMAT (every byte string decodes; integers are little-endian):
//
//   byte 0     bits 0-1: the predicate (predicate_ids.h);
//              bit 2:    the base, 0 = RAW, 1 = GENERATOR
//   RAW        the next 8 * NUM_COORDS[predicate] bytes are the bit patterns
//              of the coordinates, in the order of predicate_ids.h
//   GENERATOR  the next byte selects a family of tests/generators.h (of that
//              predicate, modulo their number) and the 8 bytes after it seed
//              the family's random stream: the base is the first case of
//              that stream. Degenerate by construction for most families:
//              collinear, coplanar, cocircular, cospherical, on a lattice,
//              on a grid of adjacent doubles, with coordinates in two
//              distant exponent bands, at a filter threshold
//   edits      whatever follows, four bytes each: operation (modulo
//              NUM_OPERATIONS), target, and a signed 16-bit amount. They are
//              applied to the base in order (the table of Operation below)
//
// Bytes that are missing are zero; an incomplete edit at the end is ignored.
// The empty string is orient2d of three points at the origin.
//
// THE NORMAL FORM of a call is byte 0 with the RAW base and exactly the
// coordinates, nothing else: 49, 97, 65 and 121 bytes. It does not depend on
// the generators, on the edits or on the C library (ldexp), only on the bit
// patterns, so it means the same call on every platform and after any change
// to tests/generators.cpp. The checked-in seeds are in normal form, and the
// custom mutator writes it.
#pragma once

#include <cstddef>
#include <cstdint>

#include "generators.h"
#include "predicate_ids.h"

namespace shewchuk_fuzz {

using shewchuk_test::Pred;

// One call: a predicate and its coordinates (layout of predicate_ids.h).
// Coordinates beyond NUM_COORDS[pred] are zero.
struct Case {
  Pred pred = shewchuk_test::ORIENT2D;
  double coords[shewchuk_test::MAX_COORDS] = {};
};

// What an edit does to a case. `target` selects a coordinate, a point or an
// axis (modulo their number); `amount` is the signed 16-bit operand.
// Scaling by a power of two is exact unless the result is rounded in the
// subnormal range or would overflow (then it is the largest finite double of
// that sign): the result is always some finite double, which is all that is
// needed, because the oracle judges the call that comes out, whatever it is.
// A coordinate that is not finite comes into a case through SPECIAL only (or
// with the bit patterns of a RAW base). COPY_POINT, COPY_COORDINATE and
// SWAP_POINTS can copy or move such a coordinate to another place, and
// NEGATE_AXIS flips its sign; no other edit changes it.
enum Operation {
  // The coordinate moved by `amount` representable doubles (units in the
  // last place, across zero and across binades).
  NUDGE = 0,
  // The coordinate moved by 2^(|amount| mod 52) representable doubles, up if
  // amount >= 0 and down otherwise.
  NUDGE_POWER,
  // Every coordinate moved by -1, 0 or +1 representable doubles; which, is a
  // function of `target`, `amount` and the coordinate's index.
  NUDGE_ALL,
  // Every coordinate times 2^amount.
  SCALE_ALL,
  // The coordinates of one point times 2^amount.
  SCALE_POINT,
  // One axis (x, y or z) of every point times 2^amount. For orient2d and
  // orient3d this multiplies the determinant by 2^amount.
  SCALE_AXIS,
  // One coordinate times 2^amount.
  SCALE_COORDINATE,
  // Every coordinate times the one power of two that gives the largest
  // magnitude the binary exponent `amount` (clamped to [-1022, 1023]).
  // Exact, and so the sign of the determinant is kept, unless a low bit
  // falls below 2^-1074.
  TOP_EXPONENT,
  // Every coordinate times the one power of two that puts the lowest set bit
  // of any coordinate at 2^amount (clamped to [-1074, 1023]). Exact unless a
  // coordinate would overflow.
  BOTTOM_EXPONENT,
  // One bit of the coordinate's significand flipped: bit (amount mod 52).
  FLIP_BIT,
  // The low (amount mod 53) bits of the coordinate's significand cleared:
  // short significands make differences and products exact and the case
  // narrow. With target >= 128: of every coordinate.
  CLEAR_LOW_BITS,
  // Point `target` becomes a copy of point `amount` (repeated points).
  COPY_POINT,
  // Coordinate `target` becomes a copy of coordinate `amount`.
  COPY_COORDINATE,
  // Points `target` and `amount` exchanged (which point is subtracted from
  // the others, and the parity of the order).
  SWAP_POINTS,
  // The sign of one axis of every point flipped.
  NEGATE_AXIS,
  // The coordinate replaced by entry (amount mod NUM_SPECIAL_VALUES) of
  // special_value(): zeros, the ends of the subnormal and of the normal
  // range, the edges of the floating-point domain, infinities and NaNs.
  SPECIAL,
  NUM_OPERATIONS
};

struct Edit {
  int operation;  // Operation; taken modulo NUM_OPERATIONS
  int target;     // 0 to 255
  int amount;     // -32768 to 32767
};

void apply(Case& one, const Edit& edit);

inline constexpr int NUM_SPECIAL_VALUES = 24;
// The first NUM_FINITE_SPECIAL_VALUES of them are finite.
inline constexpr int NUM_FINITE_SPECIAL_VALUES = 19;
double special_value(int index);

// The bases.
inline constexpr int BASE_RAW = 0, BASE_GENERATOR = 1;
// Sizes: byte 0, then the base; an edit.
inline constexpr std::size_t GENERATOR_BASE_SIZE = 1 + 1 + 8, EDIT_SIZE = 4;
inline std::size_t normal_form_size(Pred pred) {
  return 1 + 8 * static_cast<std::size_t>(shewchuk_test::NUM_COORDS[pred]);
}
inline constexpr std::size_t MAX_NORMAL_FORM_SIZE = 1 + 8 * shewchuk_test::MAX_COORDS;

// The call a byte string stands for.
Case decode(const std::uint8_t* data, std::size_t size);

// Writes the normal form of a case to `out`, which holds at least
// normal_form_size(one.pred) bytes, and returns its size.
std::size_t encode(const Case& one, std::uint8_t* out);

// Whether the bytes are the normal form of the call they decode to.
bool is_normal_form(const std::uint8_t* data, std::size_t size);

// Writes a GENERATOR base (GENERATOR_BASE_SIZE bytes) and an edit
// (EDIT_SIZE bytes): what the mutator uses when the engine allows fewer
// bytes than the normal form has.
void encode_generator_base(Pred pred, int family, std::uint64_t seed, std::uint8_t* out);
void encode_edit(const Edit& edit, std::uint8_t* out);

// The generator families of a predicate, in the order of all_generators().
int num_families(Pred pred);
const shewchuk_test::Generator& family(Pred pred, int index);

// The first case of the stream of `family` seeded with `seed`.
Case generated_case(Pred pred, int family, std::uint64_t seed);

// One structure-aware step of the custom mutator: the case becomes a fresh
// base (one time in twelve) and gets up to three edits, drawn from `random`.
// The distribution is the mutator's own (fuzz_case.cpp); the step uses
// nothing but generated_case() and apply().
void mutate(Case& one, shewchuk_test::Rng& random);

// An edit drawn from the mutator's distribution: nudges by a few units in
// the last place, exponents next to the places where the library changes
// its route (the edges of the floating-point domain, of the guards and of
// the format) or anywhere, and the other operations.
Edit random_edit(Pred pred, shewchuk_test::Rng& random);

}  // namespace shewchuk_fuzz
