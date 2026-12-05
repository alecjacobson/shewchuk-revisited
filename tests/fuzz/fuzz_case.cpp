#include "fuzz_case.h"

#include <bit>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstring>
#include <vector>

namespace shewchuk_fuzz {

using shewchuk_test::DIMENSION;
using shewchuk_test::Generator;
using shewchuk_test::MAX_COORDS;
using shewchuk_test::NUM_COORDS;
using shewchuk_test::NUM_POINTS;
using shewchuk_test::NUM_PREDS;
using shewchuk_test::Rng;

namespace {

const std::uint64_t SIGN_BIT = 0x8000000000000000ull;
const std::uint64_t SIGNIFICAND_MASK = 0x000fffffffffffffull;

std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}

double from_bits(std::uint64_t bits) {
  double x;
  std::memcpy(&x, &bits, sizeof x);
  return x;
}

std::uint64_t read_u64(const std::uint8_t* data, std::size_t size, std::size_t at) {
  // PLANTED DEFECT (negative control of the big-endian legs): where all
  // eight bytes are there, they are taken as the machine has them.
  if (at + 8 <= size) {
    std::uint64_t whole;
    std::memcpy(&whole, data + at, sizeof whole);
    return whole;
  }
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < 8; i++) {
    if (at + i < size) value |= static_cast<std::uint64_t>(data[at + i]) << (8 * i);
  }
  return value;
}

void write_u64(std::uint64_t value, std::uint8_t* out) {
  for (int i = 0; i < 8; i++) out[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

// A nonnegative remainder.
int modulo(int value, int divisor) {
  const int remainder = value % divisor;
  return remainder < 0 ? remainder + divisor : remainder;
}

// x times 2^k for a finite x: some finite double (see Operation).
double scaled(double x, int k) {
  if (!std::isfinite(x) || x == 0.0) return x;
  if (k > 2200) k = 2200;
  if (k < -2200) k = -2200;
  const double y = std::ldexp(x, k);
  return std::isfinite(y) ? y : std::copysign(DBL_MAX, x);
}

// The double `steps` representable values away from a finite x, stopping at
// the largest finite double of either sign. The doubles are numbered along
// the real line: 0 for both zeros, m for the positive double whose bit
// pattern is m, -m for its negative.
double nudged(double x, std::int64_t steps) {
  if (!std::isfinite(x)) return x;
  const std::uint64_t bits = bits_of(x);
  const std::int64_t magnitude = static_cast<std::int64_t>(bits & ~SIGN_BIT);
  const std::int64_t largest = static_cast<std::int64_t>(bits_of(DBL_MAX));
  std::int64_t position = (bits & SIGN_BIT) != 0 ? -magnitude : magnitude;
  position += steps;  // |position| < 2^63 - 2^52 and |steps| <= 2^51
  if (position > largest) position = largest;
  if (position < -largest) position = -largest;
  return position < 0 ? from_bits(static_cast<std::uint64_t>(-position) | SIGN_BIT)
                      : from_bits(static_cast<std::uint64_t>(position));
}

// The binary exponents of the lowest and of the highest set bit of the
// finite, nonzero coordinates; false if there is none.
bool extent_of(const Case& one, int* lowest, int* highest) {
  bool any = false;
  for (int i = 0; i < NUM_COORDS[one.pred]; i++) {
    const double x = one.coords[i];
    if (!std::isfinite(x) || x == 0.0) continue;
    const std::uint64_t bits = bits_of(x);
    const int field = static_cast<int>((bits >> 52) & 0x7ff);
    const std::uint64_t significand =
        field == 0 ? bits & SIGNIFICAND_MASK : (bits & SIGNIFICAND_MASK) | (SIGNIFICAND_MASK + 1);
    const int unit = field == 0 ? -1074 : field - 1075;
    const int low = unit + std::countr_zero(significand);
    const int high = unit + static_cast<int>(std::bit_width(significand)) - 1;
    if (!any || low < *lowest) *lowest = low;
    if (!any || high > *highest) *highest = high;
    any = true;
  }
  return any;
}

void scale_all(Case& one, int k) {
  for (int i = 0; i < NUM_COORDS[one.pred]; i++) one.coords[i] = scaled(one.coords[i], k);
}

// The generators of each predicate, in the order of all_generators().
const std::vector<const Generator*>& families_of(Pred pred) {
  static const std::vector<std::vector<const Generator*>> families = [] {
    std::vector<std::vector<const Generator*>> by_predicate(NUM_PREDS);
    for (const Generator& generator : shewchuk_test::all_generators()) {
      by_predicate[generator.pred].push_back(&generator);
    }
    return by_predicate;
  }();
  return families[pred];
}

}  // namespace

double special_value(int index) {
  static const std::uint64_t VALUES[NUM_SPECIAL_VALUES] = {
      0x0000000000000000ull,  // +0
      0x8000000000000000ull,  // -0
      0x0000000000000001ull,  // 2^-1074, the smallest subnormal number
      0x8000000000000001ull,
      0x000fffffffffffffull,  // the largest subnormal number
      0x800fffffffffffffull,
      0x0010000000000000ull,  // 2^-1022, the smallest normal number
      0x8010000000000000ull,
      0x7fefffffffffffffull,  // the largest double
      0xffefffffffffffffull,
      0x3ff0000000000000ull,  // 1
      0xbff0000000000000ull,
      0x4c80000000000000ull,  // 2^201, the top of the floating-point domain
      0x4c90000000000000ull,  // 2^202, just above it
      0x3710000000000000ull,  // 2^-142, the bottom of the range of the 1996 paper
      0x2360000000000000ull,  // 2^-457, the lowest set bit orient2d's domain allows
      0x3490000000000000ull,  // 2^-182, the same for insphere
      0x5fe0000000000000ull,  // 2^511: its square is the last that does not overflow
      0x1e60000000000000ull,  // 2^-537: its square is the smallest subnormal number
      0x7ff0000000000000ull,  // +infinity
      0xfff0000000000000ull,  // -infinity
      0x7ff8000000000000ull,  // a quiet NaN
      0xfff8000000000001ull,  // a negative quiet NaN with a payload
      0x7ff0000000000001ull,  // a signalling NaN
  };
  return from_bits(VALUES[modulo(index, NUM_SPECIAL_VALUES)]);
}

void apply(Case& one, const Edit& edit) {
  const int count = NUM_COORDS[one.pred], points = NUM_POINTS[one.pred];
  const int dimension = DIMENSION[one.pred];
  const int coordinate = modulo(edit.target, count);
  const int point = modulo(edit.target, points);
  const int axis = modulo(edit.target, dimension);
  const int amount = edit.amount;
  double* c = one.coords;
  switch (modulo(edit.operation, NUM_OPERATIONS)) {
    case NUDGE: c[coordinate] = nudged(c[coordinate], amount); break;
    case NUDGE_POWER: {
      const std::int64_t steps = std::int64_t{1} << modulo(amount < 0 ? -amount : amount, 52);
      c[coordinate] = nudged(c[coordinate], amount < 0 ? -steps : steps);
      break;
    }
    case NUDGE_ALL: {
      shewchuk_test::Hash64 hash;
      hash.add(static_cast<std::uint64_t>(edit.target));
      hash.add(static_cast<std::uint64_t>(static_cast<std::int64_t>(amount)));
      Rng steps(hash.value());
      for (int i = 0; i < count; i++) c[i] = nudged(c[i], steps.range(-1, 1));
      break;
    }
    case SCALE_ALL: scale_all(one, amount); break;
    case SCALE_POINT:
      for (int d = 0; d < dimension; d++) {
        c[point * dimension + d] = scaled(c[point * dimension + d], amount);
      }
      break;
    case SCALE_AXIS:
      for (int p = 0; p < points; p++) {
        c[p * dimension + axis] = scaled(c[p * dimension + axis], amount);
      }
      break;
    case SCALE_COORDINATE: c[coordinate] = scaled(c[coordinate], amount); break;
    case TOP_EXPONENT: {
      int lowest, highest;
      if (!extent_of(one, &lowest, &highest)) break;
      const int wanted = amount > 1023 ? 1023 : amount < -1022 ? -1022 : amount;
      scale_all(one, wanted - highest);
      break;
    }
    case BOTTOM_EXPONENT: {
      int lowest, highest;
      if (!extent_of(one, &lowest, &highest)) break;
      const int wanted = amount > 1023 ? 1023 : amount < -1074 ? -1074 : amount;
      scale_all(one, wanted - lowest);
      break;
    }
    case FLIP_BIT:
      if (std::isfinite(c[coordinate])) {
        c[coordinate] =
            from_bits(bits_of(c[coordinate]) ^ (std::uint64_t{1} << modulo(amount, 52)));
      }
      break;
    case CLEAR_LOW_BITS: {
      const std::uint64_t kept = ~((std::uint64_t{1} << modulo(amount, 53)) - 1);
      for (int i = 0; i < count; i++) {
        if ((edit.target >= 128 || i == coordinate) && std::isfinite(c[i])) {
          c[i] = from_bits(bits_of(c[i]) & kept);
        }
      }
      break;
    }
    case COPY_POINT: {
      const int from = modulo(amount, points);
      for (int d = 0; d < dimension; d++) c[point * dimension + d] = c[from * dimension + d];
      break;
    }
    case COPY_COORDINATE: c[coordinate] = c[modulo(amount, count)]; break;
    case SWAP_POINTS: {
      const int other = modulo(amount, points);
      for (int d = 0; d < dimension; d++) {
        const double held = c[point * dimension + d];
        c[point * dimension + d] = c[other * dimension + d];
        c[other * dimension + d] = held;
      }
      break;
    }
    case NEGATE_AXIS:
      for (int p = 0; p < points; p++) c[p * dimension + axis] = -c[p * dimension + axis];
      break;
    default: c[coordinate] = special_value(amount); break;  // SPECIAL
  }
}

int num_families(Pred pred) { return static_cast<int>(families_of(pred).size()); }

const Generator& family(Pred pred, int index) {
  return *families_of(pred)[static_cast<std::size_t>(modulo(index, num_families(pred)))];
}

Case generated_case(Pred pred, int family_index, std::uint64_t seed) {
  Case one;
  one.pred = pred;
  Rng stream(seed);
  family(pred, family_index).fn(stream, one.coords);
  return one;
}

Case decode(const std::uint8_t* data, std::size_t size) {
  Case one;
  if (size == 0) return one;
  one.pred = static_cast<Pred>(data[0] & 3);
  std::size_t at = 1;
  if (((data[0] >> 2) & 1) == BASE_RAW) {
    for (int i = 0; i < NUM_COORDS[one.pred]; i++, at += 8) {
      one.coords[i] = from_bits(read_u64(data, size, at));
    }
  } else {
    const int family_index = size > 1 ? data[1] : 0;
    one = generated_case(one.pred, family_index, read_u64(data, size, 2));
    at = GENERATOR_BASE_SIZE;
  }
  for (; at + EDIT_SIZE <= size; at += EDIT_SIZE) {
    const std::uint16_t amount =
        static_cast<std::uint16_t>(data[at + 2] | (static_cast<unsigned>(data[at + 3]) << 8));
    apply(one, {data[at], data[at + 1],
                amount >= 0x8000 ? static_cast<int>(amount) - 0x10000 : static_cast<int>(amount)});
  }
  return one;
}

std::size_t encode(const Case& one, std::uint8_t* out) {
  out[0] = static_cast<std::uint8_t>(one.pred);  // the RAW base
  for (int i = 0; i < NUM_COORDS[one.pred]; i++) write_u64(bits_of(one.coords[i]), out + 1 + 8 * i);
  return normal_form_size(one.pred);
}

bool is_normal_form(const std::uint8_t* data, std::size_t size) {
  if (size == 0 || data[0] > 3) return false;
  return size == normal_form_size(static_cast<Pred>(data[0]));
}

void encode_generator_base(Pred pred, int family_index, std::uint64_t seed, std::uint8_t* out) {
  out[0] = static_cast<std::uint8_t>(pred | (BASE_GENERATOR << 2));
  out[1] = static_cast<std::uint8_t>(modulo(family_index, num_families(pred)));
  write_u64(seed, out + 2);
}

void encode_edit(const Edit& edit, std::uint8_t* out) {
  out[0] = static_cast<std::uint8_t>(modulo(edit.operation, NUM_OPERATIONS));
  out[1] = static_cast<std::uint8_t>(edit.target);
  const unsigned amount = static_cast<unsigned>(edit.amount) & 0xffffu;
  out[2] = static_cast<std::uint8_t>(amount);
  out[3] = static_cast<std::uint8_t>(amount >> 8);
}

// ---------------------------------------------------------------------------
// The mutator's distribution
// ---------------------------------------------------------------------------
namespace {

int pick(Rng& r, const int* values, int count) {
  return values[r.below(static_cast<std::uint64_t>(count))];
}

// An exponent for the largest coordinate: half of the time next to a place
// where something changes (the top of the floating-point domain, the top of
// the format, where a product of 2, 3, 4 or 5 coordinates overflows, the
// ceiling of orient2d's window, and where the error bound of a first filter
// falls below the floor of its guard while the coordinates can still be
// inside the floating-point domain: about 2^-300, 2^-270, 2^-205 and 2^-130
// for the four predicates), otherwise anywhere.
int top_exponent(Rng& r) {
  static const int PLACES[] = {201, 202, 1023, 1022, 511, 512, 475, 474, 341, 342,
                               255, 256, 204, 205, 100, 0,
                               -300, -305, -270, -276, -205, -211, -130, -136};
  if (r.coin()) {
    // The place is drawn before the offset: two statements (the order in
    // which the operands of a sum are evaluated is the compiler's choice).
    const int place = pick(r, PLACES, sizeof PLACES / sizeof *PLACES);
    return place + r.range(-2, 2);
  }
  return r.range(-1022, 1023);
}

// An exponent for the lowest set bit: half of the time next to the bottom of
// the floating-point domain of a degree (-457, -304, -228, -182), to where a
// first filter's error bound meets the floor of its guard, to where a
// product of coordinates underflows, to the bottom of the format; otherwise
// anywhere.
int bottom_exponent(Rng& r) {
  static const int PLACES[] = {-457, -304, -305, -228, -229, -182, -183, -1074, -1073, -1022,
                               -537, -358, -269, -215, -300, -284, -213, -137, -194, -142};
  if (r.coin()) {
    const int place = pick(r, PLACES, sizeof PLACES / sizeof *PLACES);
    return place + r.range(-3, 3);
  }
  return r.range(-1074, 970);
}

// A power of two for part of a case: mostly a few binades, sometimes across
// one or several 64-bit limbs of the integer stage, sometimes across the
// format.
int relative_exponent(Rng& r) {
  const unsigned kind = static_cast<unsigned>(r.below(10));
  const int magnitude = kind < 5 ? r.range(1, 8) : kind < 8 ? r.range(9, 130) : r.range(131, 2100);
  return r.coin() ? magnitude : -magnitude;
}

}  // namespace

Edit random_edit(Pred pred, Rng& r) {
  struct Choice {
    int weight;
    int operation;
  };
  static const Choice CHOICES[] = {
      {18, NUDGE},          {6, NUDGE_POWER},     {6, NUDGE_ALL},  {4, SCALE_ALL},
      {5, SCALE_POINT},     {8, SCALE_AXIS},      {5, SCALE_COORDINATE},
      {8, TOP_EXPONENT},    {8, BOTTOM_EXPONENT}, {6, FLIP_BIT},   {5, CLEAR_LOW_BITS},
      {3, COPY_POINT},      {4, COPY_COORDINATE}, {4, SWAP_POINTS}, {2, NEGATE_AXIS},
      {5, SPECIAL},
  };
  int total = 0;
  for (const Choice& choice : CHOICES) total += choice.weight;
  int draw = static_cast<int>(r.below(static_cast<std::uint64_t>(total)));
  int operation = NUDGE;
  for (const Choice& choice : CHOICES) {
    if (draw < choice.weight) {
      operation = choice.operation;
      break;
    }
    draw -= choice.weight;
  }
  Edit edit = {operation, static_cast<int>(r.below(256)), 0};
  switch (operation) {
    case NUDGE: edit.amount = r.coin() ? r.range(1, 4) : -r.range(1, 4); break;
    case NUDGE_POWER: edit.amount = r.coin() ? r.range(0, 51) : -r.range(1, 51); break;
    case NUDGE_ALL: edit.amount = r.range(-32768, 32767); break;
    case SCALE_ALL: edit.amount = relative_exponent(r); break;
    case SCALE_POINT:
    case SCALE_AXIS:
    case SCALE_COORDINATE: edit.amount = relative_exponent(r); break;
    case TOP_EXPONENT: edit.amount = top_exponent(r); break;
    case BOTTOM_EXPONENT: edit.amount = bottom_exponent(r); break;
    case FLIP_BIT: edit.amount = r.coin() ? r.range(0, 7) : r.range(0, 51); break;
    case CLEAR_LOW_BITS:
      edit.amount = r.range(1, 52);
      edit.target = (edit.target & 127) | (r.below(3) == 0 ? 128 : 0);
      break;
    case COPY_POINT:
    case SWAP_POINTS: edit.amount = r.range(0, NUM_POINTS[pred] - 1); break;
    case COPY_COORDINATE: edit.amount = r.range(0, NUM_COORDS[pred] - 1); break;
    case NEGATE_AXIS: break;
    default:
      // One special value in five is not finite.
      edit.amount = r.below(5) == 0 ? r.range(NUM_FINITE_SPECIAL_VALUES, NUM_SPECIAL_VALUES - 1)
                                    : r.range(0, NUM_FINITE_SPECIAL_VALUES - 1);
      break;
  }
  return edit;
}

void mutate(Case& one, Rng& r) {
  // A fresh base, one time in twelve; half of those times with edits.
  if (r.below(12) == 0) {
    const Pred pred = static_cast<Pred>(r.below(NUM_PREDS));
    const int family_index = static_cast<int>(r.below(static_cast<std::uint64_t>(num_families(pred))));
    one = generated_case(pred, family_index, r.u64());
    if (r.coin()) return;
  }
  // A call with a coordinate that is not finite exercises nothing but the
  // test for one. Half of the time such coordinates are made finite first,
  // so that these calls have finite descendants.
  if (r.coin()) {
    for (int i = 0; i < NUM_COORDS[one.pred]; i++) {
      if (!std::isfinite(one.coords[i])) {
        one.coords[i] = special_value(r.range(0, NUM_FINITE_SPECIAL_VALUES - 1));
      }
    }
  }
  // One edit; a second one time in four and a third one time in sixteen,
  // drawn in this order, each in a statement of its own.
  int edits = 1;
  if (r.below(4) == 0) edits++;
  if (r.below(16) == 0) edits++;
  for (int i = 0; i < edits; i++) apply(one, random_edit(one.pred, r));
}

}  // namespace shewchuk_fuzz
