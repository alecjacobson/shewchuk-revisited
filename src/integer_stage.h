// The exact integer stage: the sign of each predicate's determinant in
// fixed-width integer arithmetic.
//
// Every finite double is an integer times a power of two. The stage scales
// all coordinates of a call by one common power of two so that they become
// integers, measures how many bits the largest of them needs (the width W),
// and, if W is small enough for one of its tiers, evaluates the determinant
// exactly in two's-complement integers made of 64-bit limbs and returns its
// sign. A positive common scale factor does not change the sign of a
// homogeneous polynomial, so that sign is the predicate's.
//
// There is no rounding anywhere, hence no error bound, no dependence on the
// floating-point flags, the rounding mode or flush-to-zero, and no exponent
// domain: the answer is exact for all finite inputs the stage accepts,
// subnormals included. The only ways to be wrong are an intermediate that
// does not fit its limbs, a wrong W, or a shift out of range. The proof that
// none of them happens is docs/proofs/integer-stage.md; the static_asserts
// below tie the limb counts to that derivation, and the checked build
// (SHEWCHUK_INTEGER_STAGE_CHECKED, test only) verifies every bound of the
// proof at run time on every operation.
//
// The stage answers for EVERY finite input for which the caller may not rely
// on floating-point arithmetic. Widths up to 317 go to one of five fast
// tiers. A wider input is either inside the domain in which the
// floating-point expansion stages of 1996 are valid
// (in_floating_point_domain() below, docs/proofs/input-domain.md): then the
// stage returns `refused` and the caller runs those stages, as before this
// stage existed; or it is not, and the wide tier decides it, with as many
// limbs as the width needs (at most 33 per coordinate difference, which hold
// any finite double). A coordinate that is not finite gives `not_finite`.
// A caller that has nothing else to run asks with the request `always_exact`,
// under which the wide tier decides what the stage would refuse: orient2d
// where a stage B of its own overflowed, and orient3d, incircle and insphere
// behind their stage C, where the 1996 code has a stage D and the library
// has none.
//
// All limb arithmetic is unsigned (no signed overflow is possible), and the
// only floating-point operation in this file is copying the bits of a double.
// Nothing here depends on how the translation unit is compiled, which is why
// this code may be a header while the floating-point arithmetic of
// predicates.cpp must stay in that file.
//
// Everything here has internal linkage: the header may be compiled into
// several translation units with different configuration macros (the test
// suite does that) without their definitions colliding. Nothing here throws,
// and every function that is not forced inline is noexcept, so that no
// exception-handling tables (and, with them, no extra symbols) end up in an
// unoptimized library.
//
// Configuration macros (the shipped library defines none of them):
//   SHEWCHUK_INTEGER_STAGE_PORTABLE    use no compiler extension (unsigned
//                                      __int128, builtins, intrinsics): force
//                                      the portable 64x64->128 multiplication
//                                      and bit counting, which compilers
//                                      without those extensions get.
//                                      predicates.cpp reads it too: no
//                                      two-lane vector type either
//   SHEWCHUK_INTEGER_STAGE_CHECKED     verify the proof's bounds at run time
//                                      and count violations (test only)
//   SHEWCHUK_INTEGER_STAGE_TEST_HOOKS  record the width and tier of each call
//   SHEWCHUK_INTEGER_STAGE_UNALIGNED_PRODUCTS  leave the two products by ten
//                                      limbs where the compiler puts them
//                                      (test only: the negative control of
//                                      tools/check_row_alignment.py)
//
// Private header: not installed, not part of the public interface.
#pragma once

#include <climits>
#include <cstdint>
#include <cstring>

#if !defined(SHEWCHUK_INTEGER_STAGE_PORTABLE) && defined(_MSC_VER) && !defined(__clang__) && \
    (defined(_M_X64) || defined(_M_ARM64))
#include <intrin.h>
#define SHEWCHUK_INTEGER_STAGE_MSVC_INTRINSICS 1
#endif
#include "pragma_state_again.h"  // in a source of the library: the pragma state that the files above may have left is put back, or refused
#if defined(_MSC_VER) && !defined(__clang__)
#define SHEWCHUK_INTEGER_STAGE_INLINE __forceinline
#define SHEWCHUK_INTEGER_STAGE_NOINLINE __declspec(noinline)
#elif defined(__GNUC__)
#define SHEWCHUK_INTEGER_STAGE_INLINE inline __attribute__((always_inline))
#define SHEWCHUK_INTEGER_STAGE_NOINLINE __attribute__((noinline))
#else
#define SHEWCHUK_INTEGER_STAGE_INLINE inline
#define SHEWCHUK_INTEGER_STAGE_NOINLINE
#endif

namespace shewchuk::detail {
namespace {
namespace integer_stage {

static_assert(CHAR_BIT == 8 && sizeof(double) == 8, "binary64 doubles in 8 bytes are assumed");

using limb = std::uint64_t;

// What a predicate of this stage returns when it does not decide; otherwise
// it returns the sign, -1, 0 or +1.
//   refused     the coordinates are finite and inside the domain of the
//               floating-point stages: the caller runs those (never under
//               the request `always_exact`)
//   not_finite  a coordinate is an infinity or a NaN
inline constexpr int refused = 2;
inline constexpr int not_finite = 3;

// What the caller asks for (see SHEWCHUK_INTEGER_STAGE_DECIDE).
enum class Request {
  // Decide every input the fast tiers hold. Refuse a wider one if it is in
  // the floating-point domain; decide it in the wide tier if it is not.
  exact_or_floating_point,
  // Refuse every input in the floating-point domain, whatever its width;
  // decide every other one.
  prefer_floating_point,
  // Never refuse a finite input.
  always_exact,
};

// The tiers. Tier D stores a coordinate difference in D limbs and accepts
// widths up to max_width(D) = 64 D - 3. The fast tiers are D = 1 ... 5, each
// its own code with the number of limbs fixed at compile time. The wide tier
// is one piece of code for every other width: it has room for D = wide_tier
// limbs per difference, which hold every finite input, and works with the
// limbs_for_width(W) <= wide_tier of them that the width at hand needs.
inline constexpr int num_tiers = 5;
constexpr int max_width(int tier) noexcept { return 64 * tier - 3; }
inline constexpr int wide_tier = 33;
// The largest width there is: the highest set bit of a finite double has
// exponent at most 1023 and the lowest at least -1074 (see scale()).
inline constexpr int max_finite_width = 1023 + 1074 + 1;
static_assert(max_width(wide_tier) >= max_finite_width,
              "the wide tier must hold every finite input");
static_assert(max_width(wide_tier - 1) < max_finite_width,
              "the wide tier is the narrowest tier that holds every finite input");

// ---------------------------------------------------------------------------
// The domain of the floating-point stages (docs/proofs/input-domain.md).
// With L the binary exponent of the lowest set bit of any coordinate and H
// the binary exponent of the largest magnitude, no operation of the stages A
// to D of a predicate of degree d overflows or underflows if
//   H <= floating_point_max_exponent   and   d * L >= floating_point_min_grid.
// The floating-point stages behind the first filter that the library has (B
// and C; for orient2d also D) are used only on such inputs (for orient2d:
// stage D; its stages B and C have their own guard). Every other input is
// decided by the integer stage, and so is, for orient3d, incircle and
// insphere, every input that those stages do not decide.
// ---------------------------------------------------------------------------
inline constexpr int floating_point_max_exponent = 201;
// -1074 is the exponent of the smallest subnormal number; 160 covers the
// lowest set bit of every error-bound constant (checked in predicates.cpp).
inline constexpr int error_constant_grid = 160;
inline constexpr int floating_point_min_grid = -1074 + error_constant_grid;
// `low` and `high` as scale() computes them, biased by 1075: the lowest set
// bit of any coordinate is 2^(low - 1075), every magnitude is below
// 2^(high - 1075). Not meaningful if all coordinates are zero.
constexpr bool in_floating_point_domain(int degree, int low, int high) noexcept {
  return high - 1076 <= floating_point_max_exponent &&
         degree * (low - 1075) >= floating_point_min_grid;
}

// ---------------------------------------------------------------------------
// The derivation, as code (docs/proofs/integer-stage.md, section 3).
//
// For scaled coordinates of width W, i.e. |x| <= 2^W - 1, every value the
// stage computes has magnitude below 2^k with k given here per kind of
// intermediate. A two's-complement integer of k + 1 bits holds it.
// ---------------------------------------------------------------------------
enum Kind {
  COORDINATE,     // a scaled coordinate
  DIFFERENCE,     // coordinate - coordinate
  PRODUCT2,       // difference * difference
  MINOR2,         // PRODUCT2 - PRODUCT2 (the orient2d determinant is one)
  LIFT2,          // PRODUCT2 + PRODUCT2 (incircle)
  LIFT3,          // PRODUCT2 + PRODUCT2 + PRODUCT2 (insphere) and its partial sum
  PRODUCT3,       // difference * MINOR2
  MINOR3,         // sum of three PRODUCT3 (the orient3d determinant is one)
  INCIRCLE_TERM,  // LIFT2 * MINOR2
  INCIRCLE_DET,   // sum of three INCIRCLE_TERM and its partial sum
  INSPHERE_TERM,  // LIFT3 * MINOR3
  INSPHERE_DET,   // sum of four INSPHERE_TERM and its partial sums
  NUM_KINDS
};

// k such that |value| < 2^k for every value of that kind at width W.
constexpr int magnitude_bits(Kind kind, int W) noexcept {
  switch (kind) {
    case COORDINATE: return W;
    case DIFFERENCE: return W + 1;
    case PRODUCT2: return 2 * W + 2;
    case MINOR2: return 2 * W + 3;
    case LIFT2: return 2 * W + 3;
    case LIFT3: return 2 * W + 4;
    case PRODUCT3: return 3 * W + 4;
    case MINOR3: return 3 * W + 6;
    case INCIRCLE_TERM: return 4 * W + 6;
    case INCIRCLE_DET: return 4 * W + 8;
    case INSPHERE_TERM: return 5 * W + 10;
    case INSPHERE_DET: return 5 * W + 12;
    default: return INT_MAX / 2;
  }
}

// Limbs tier D gives to a value of that kind: D per factor of the polynomial.
constexpr int limbs_of(Kind kind, int D) noexcept {
  switch (kind) {
    case COORDINATE:
    case DIFFERENCE: return D;
    case PRODUCT2:
    case MINOR2:
    case LIFT2:
    case LIFT3: return 2 * D;
    case PRODUCT3:
    case MINOR3: return 3 * D;
    case INCIRCLE_TERM:
    case INCIRCLE_DET: return 4 * D;
    case INSPHERE_TERM:
    case INSPHERE_DET: return 5 * D;
    default: return 0;
  }
}

// Every kind of intermediate fits its limbs, sign bit included, at the
// widest width its tier accepts ...
constexpr bool tier_holds_every_intermediate(int D, int W) noexcept {
  for (int kind = 0; kind < NUM_KINDS; kind++) {
    const Kind k = static_cast<Kind>(kind);
    if (magnitude_bits(k, W) + 1 > 64 * limbs_of(k, D)) return false;
  }
  return true;
}
static_assert(tier_holds_every_intermediate(1, max_width(1)));
static_assert(tier_holds_every_intermediate(2, max_width(2)));
static_assert(tier_holds_every_intermediate(3, max_width(3)));
static_assert(tier_holds_every_intermediate(4, max_width(4)));
static_assert(tier_holds_every_intermediate(5, max_width(5)));
// ... and the tier limits cannot be raised with these bounds: one bit more
// and the bound of the sum of three squares, among others, needs more than
// its 2 D limbs. (The bounds are upper bounds, so this says where the proof
// stops, not that width 64 D - 2 would overflow.)
static_assert(!tier_holds_every_intermediate(1, max_width(1) + 1));
static_assert(!tier_holds_every_intermediate(2, max_width(2) + 1));
static_assert(!tier_holds_every_intermediate(3, max_width(3) + 1));
static_assert(!tier_holds_every_intermediate(4, max_width(4) + 1));
static_assert(!tier_holds_every_intermediate(5, max_width(5) + 1));
static_assert(max_width(1) == 61 && max_width(2) == 125 && max_width(3) == 189 &&
              max_width(4) == 253 && max_width(5) == 317);
// The derivation is the same for every D (docs/proofs/integer-stage.md,
// section 3); the wide tier at its full size is one more instance of it.
static_assert(tier_holds_every_intermediate(wide_tier, max_width(wide_tier)));
static_assert(!tier_holds_every_intermediate(wide_tier, max_width(wide_tier) + 1));

// The wide tier does not use all its limbs: for a width W it works with the
// smallest number of limbs per difference whose tier holds W,
//   limbs_for_width(W) = ceil((W + 3) / 64),
// which is at most wide_tier for every finite input. Checked here for every
// width there is, together with the derivation's claim for that number of
// limbs: every intermediate fits.
constexpr int limbs_for_width(int W) noexcept { return (W + 3 + 63) / 64; }
constexpr bool limbs_for_width_is_right() noexcept {
  for (int W = 0; W <= max_finite_width; W++) {
    const int D = limbs_for_width(W);
    if (D < 1 || D > wide_tier) return false;
    if (W > max_width(D)) return false;
    if (D > 1 && W <= max_width(D - 1)) return false;
    if (!tier_holds_every_intermediate(D, W)) return false;
  }
  return true;
}
static_assert(limbs_for_width_is_right());
static_assert(limbs_for_width(0) == 1 && limbs_for_width(61) == 1 && limbs_for_width(62) == 2 &&
              limbs_for_width(max_finite_width) == wide_tier);
// The derivation is the same for every number of limbs: each tier from 1 to
// wide_tier holds every intermediate up to its limit, and its bounds do not
// fit one bit more.
constexpr bool every_tier_holds_its_limit() noexcept {
  for (int D = 1; D <= wide_tier; D++) {
    if (!tier_holds_every_intermediate(D, max_width(D))) return false;
    if (tier_holds_every_intermediate(D, max_width(D) + 1)) return false;
  }
  return true;
}
static_assert(every_tier_holds_its_limit());

// Whether tier D may be given coordinates of width W. The dispatch at the end
// of this file enters a fast tier only behind this test, with the same D for
// the test and for the tier (SHEWCHUK_INTEGER_STAGE_TIER), so the thresholds
// of the dispatch are the ones checked here, for every fast tier and every
// width there is: a tier that accepts a width holds every intermediate at
// that width, and it accepts exactly the widths up to max_width(D). A
// threshold that is off by one bit in either direction does not compile.
SHEWCHUK_INTEGER_STAGE_INLINE constexpr bool tier_accepts(int D, int W) noexcept {
  return W <= max_width(D);
}
constexpr bool dispatch_thresholds_are_right() noexcept {
  for (int D = 1; D <= num_tiers; D++) {
    for (int W = 0; W <= max_finite_width; W++) {
      if (tier_accepts(D, W) != (W <= max_width(D))) return false;
      if (tier_accepts(D, W) && !tier_holds_every_intermediate(D, W)) return false;
      // The narrowest tier that accepts a width is the one the derivation
      // names for it.
      if (tier_accepts(D, W) && (D == 1 || !tier_accepts(D - 1, W)) && limbs_for_width(W) != D) {
        return false;
      }
    }
    if (!tier_accepts(D, max_width(D)) || tier_accepts(D, max_width(D) + 1)) return false;
  }
  return true;
}
static_assert(dispatch_thresholds_are_right());

// ---------------------------------------------------------------------------
// Test-only instrumentation
// ---------------------------------------------------------------------------
#ifdef SHEWCHUK_INTEGER_STAGE_TEST_HOOKS
// Width of the most recent call (-1 if a coordinate was not finite) and the
// tier that decided it (0 if the stage did not decide, wide_tier for the wide
// tier). Not thread-safe.
inline int last_width = -1;
inline int last_tier = 0;
#define SHEWCHUK_INTEGER_STAGE_RECORD(width, tier) (last_width = (width), last_tier = (tier))
#else
#define SHEWCHUK_INTEGER_STAGE_RECORD(width, tier) ((void)0)
#endif

#ifdef SHEWCHUK_INTEGER_STAGE_CHECKED
// Number of violated checks since the start of the process. Not thread-safe.
inline long check_violations = 0;
// Largest bit length of |value| seen so far, per kind and tier. Fast tier D
// records at index D. The wide tier records at index wide_tier_statistics
// with whatever number of limbs it works: a run of the wide tier with five
// or fewer limbs is not a run of a fast tier and does not count as one.
inline constexpr int wide_tier_statistics = num_tiers + 1;
inline int observed_bits[NUM_KINDS][num_tiers + 2] = {};
#define SHEWCHUK_INTEGER_STAGE_CHECK(condition) ((condition) ? (void)0 : (void)++check_violations)
#else
#define SHEWCHUK_INTEGER_STAGE_CHECK(condition) ((void)0)
#endif

// ---------------------------------------------------------------------------
// Bit counting. (Not <bit>: in unoptimized builds its function templates
// would become external symbols of the library.)
// ---------------------------------------------------------------------------

// The number of bits of x: the smallest k with x < 2^k (0 for x = 0).
SHEWCHUK_INTEGER_STAGE_INLINE int bit_length(limb x) noexcept {
#if !defined(SHEWCHUK_INTEGER_STAGE_PORTABLE) && defined(__GNUC__)
  return x != 0 ? 64 - __builtin_clzll(x) : 0;
#elif defined(SHEWCHUK_INTEGER_STAGE_MSVC_INTRINSICS)
  unsigned long index;
  return _BitScanReverse64(&index, x) ? static_cast<int>(index) + 1 : 0;
#else
  // Binary search for the highest set bit.
  int length = 0;
  for (int step = 32; step > 0; step >>= 1) {
    if ((x >> step) != 0) {
      x >>= step;
      length += step;
    }
  }
  return length + static_cast<int>(x);  // x is now 0 or 1
#endif
}

// The number of trailing zero bits of x; 64 for x = 0.
SHEWCHUK_INTEGER_STAGE_INLINE int trailing_zeros(limb x) noexcept {
#if !defined(SHEWCHUK_INTEGER_STAGE_PORTABLE) && defined(__GNUC__)
  return x != 0 ? __builtin_ctzll(x) : 64;
#elif defined(SHEWCHUK_INTEGER_STAGE_MSVC_INTRINSICS)
  unsigned long index;
  return _BitScanForward64(&index, x) ? static_cast<int>(index) : 64;
#else
  // x & -x keeps only the lowest set bit of x.
  return x != 0 ? bit_length(x & (limb{0} - x)) - 1 : 64;
#endif
}

// ---------------------------------------------------------------------------
// Limb primitives. Three interchangeable implementations of the same exact
// operations; all arithmetic is unsigned.
// ---------------------------------------------------------------------------
#if !defined(SHEWCHUK_INTEGER_STAGE_PORTABLE) && defined(__SIZEOF_INT128__)

inline constexpr const char* limb_arithmetic = "unsigned __int128";
using wide = unsigned __int128;

// a + b + carry; carry in and out are 0 or 1.
SHEWCHUK_INTEGER_STAGE_INLINE limb add_carry(limb a, limb b, limb& carry) noexcept {
  const wide sum = static_cast<wide>(a) + b + carry;
  carry = static_cast<limb>(sum >> 64);
  return static_cast<limb>(sum);
}
// a - b - borrow; borrow in and out are 0 or 1.
SHEWCHUK_INTEGER_STAGE_INLINE limb sub_borrow(limb a, limb b, limb& borrow) noexcept {
  const wide difference = static_cast<wide>(a) - b - borrow;
  borrow = static_cast<limb>(difference >> 64) & 1;
  return static_cast<limb>(difference);
}
// Low limb of a * b + c + d; the high limb goes to `high`. The value is at
// most (2^64 - 1)^2 + 2 (2^64 - 1) = 2^128 - 1: it always fits.
SHEWCHUK_INTEGER_STAGE_INLINE limb multiply_add(limb a, limb b, limb c, limb d,
                                                limb& high) noexcept {
  const wide value = static_cast<wide>(a) * b + c + d;
  high = static_cast<limb>(value >> 64);
  return static_cast<limb>(value);
}

#else

SHEWCHUK_INTEGER_STAGE_INLINE limb add_carry(limb a, limb b, limb& carry) noexcept {
  const limb partial = a + b;
  const limb carry1 = partial < a;
  const limb sum = partial + carry;
  const limb carry2 = sum < partial;
  carry = carry1 | carry2;  // at most one of the two additions wraps
  return sum;
}
SHEWCHUK_INTEGER_STAGE_INLINE limb sub_borrow(limb a, limb b, limb& borrow) noexcept {
  const limb partial = a - b;
  const limb borrow1 = a < b;
  const limb difference = partial - borrow;
  const limb borrow2 = partial < borrow;
  borrow = borrow1 | borrow2;  // at most one of the two subtractions wraps
  return difference;
}

#if defined(SHEWCHUK_INTEGER_STAGE_MSVC_INTRINSICS) && defined(_M_X64)
inline constexpr const char* limb_arithmetic = "_umul128";
SHEWCHUK_INTEGER_STAGE_INLINE limb multiply(limb a, limb b, limb& high) noexcept {
  return _umul128(a, b, &high);
}
#else
inline constexpr const char* limb_arithmetic = "portable 32-bit halves";
// 64 x 64 -> 128 from four 32 x 32 -> 64 products.
SHEWCHUK_INTEGER_STAGE_INLINE limb multiply(limb a, limb b, limb& high) noexcept {
  const limb mask = 0xffffffffu;
  const limb a0 = a & mask, a1 = a >> 32, b0 = b & mask, b1 = b >> 32;
  const limb p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
  // Three terms below 2^32 each: no overflow.
  const limb middle = (p00 >> 32) + (p01 & mask) + (p10 & mask);
  // The true high limb is below 2^64, so this sum does not wrap.
  high = p11 + (p01 >> 32) + (p10 >> 32) + (middle >> 32);
  return (middle << 32) | (p00 & mask);
}
#endif

SHEWCHUK_INTEGER_STAGE_INLINE limb multiply_add(limb a, limb b, limb c, limb d,
                                                limb& high) noexcept {
  limb top;
  limb low = multiply(a, b, top);
  low += c;
  top += low < c;  // cannot wrap: the whole value is below 2^128
  low += d;
  top += low < d;
  high = top;
  return low;
}

#endif

// ---------------------------------------------------------------------------
// Fixed-width signed integers: N limbs, least significant first, two's
// complement. Nothing here checks for overflow in the shipped build; that no
// operation overflows is what the proof shows and the checked build verifies.
// ---------------------------------------------------------------------------
template <int N>
struct Int {
  limb w[N];
};

template <int N>
SHEWCHUK_INTEGER_STAGE_INLINE bool is_negative(const Int<N>& a) noexcept {
  return (a.w[N - 1] >> 63) != 0;
}

// a + b modulo 2^(64 N).
template <int N>
SHEWCHUK_INTEGER_STAGE_INLINE Int<N> add(const Int<N>& a, const Int<N>& b) noexcept {
  Int<N> r;
  limb carry = 0;
  for (int i = 0; i < N; i++) r.w[i] = add_carry(a.w[i], b.w[i], carry);
  // Signed overflow: the operands have the same sign and the result another.
  SHEWCHUK_INTEGER_STAGE_CHECK(is_negative(a) != is_negative(b) ||
                               is_negative(r) == is_negative(a));
  return r;
}

// a - b modulo 2^(64 N).
template <int N>
SHEWCHUK_INTEGER_STAGE_INLINE Int<N> sub(const Int<N>& a, const Int<N>& b) noexcept {
  Int<N> r;
  limb borrow = 0;
  for (int i = 0; i < N; i++) r.w[i] = sub_borrow(a.w[i], b.w[i], borrow);
  // Signed overflow: the operands have different signs and the result has
  // the subtrahend's.
  SHEWCHUK_INTEGER_STAGE_CHECK(is_negative(a) == is_negative(b) ||
                               is_negative(r) == is_negative(a));
  return r;
}

// The exact product: an N-limb by an M-limb signed integer always fits N + M
// limbs (|a| <= 2^(64N-1) and |b| <= 2^(64M-1) give |ab| <= 2^(64(N+M)-2)).
//
// Computed as the unsigned product of the bit patterns, corrected: with
// A = a + 2^(64N) [a < 0] and B = b + 2^(64M) [b < 0] the bit patterns,
//   a b = A B - 2^(64N) [a < 0] B - 2^(64M) [b < 0] A   (mod 2^(64(N+M))).
template <int N, int M>
SHEWCHUK_INTEGER_STAGE_INLINE Int<N + M> mul(const Int<N>& a, const Int<M>& b) noexcept {
  Int<N + M> r;
  for (int j = 0; j < M; j++) r.w[j] = 0;
  for (int i = 0; i < N; i++) {
    limb carry = 0;
    for (int j = 0; j < M; j++) {
      r.w[i + j] = multiply_add(a.w[i], b.w[j], r.w[i + j], carry, carry);
    }
    r.w[i + M] = carry;
  }
  const limb a_negative = limb{0} - (a.w[N - 1] >> 63);  // all ones or zero
  const limb b_negative = limb{0} - (b.w[M - 1] >> 63);
  limb borrow = 0;
  for (int j = 0; j < M; j++) r.w[N + j] = sub_borrow(r.w[N + j], b.w[j] & a_negative, borrow);
  borrow = 0;
  for (int i = 0; i < N; i++) r.w[M + i] = sub_borrow(r.w[M + i], a.w[i] & b_negative, borrow);
  return r;
}

// The same product as a function call: one copy of the code per pair of
// sizes instead of one per use. With clang on arm64 two pairs of sizes,
// <5, 10> and <10, 10>, have a definition of their own below (explicit
// specializations, for an alignment), whose body is this one line again: a
// change to this body has to be made there as well.
template <int N, int M>
SHEWCHUK_INTEGER_STAGE_NOINLINE Int<N + M> mul_out_of_line(const Int<N>& a,
                                                           const Int<M>& b) noexcept {
  return mul(a, b);
}

// The two products by a factor of ten limbs (tier 5: a difference by a 2 x 2
// minor for orient3d, a lift by a minor for incircle) start on a 512-byte
// boundary with clang on arm64, wherever the linker puts this code. Code
// placement only: no instruction of any function changes, and no other
// function gets an attribute.
//
// clang keeps the loop over the limbs of `a` for these two and writes the row
// of ten limbs out: 75 instructions, of which the first loads a[i] and the
// 65th, 256 bytes behind it, loads the top limb that the row before stored
// last. On the Apple M4 the product of five rows took 42 cycles longer, and
// the one of ten rows 116, wherever the two addresses differed in bit 8 and
// in bit 9 and in no other bit, that is, with the first load in the second
// quarter of a 1 KiB block: orient3d on coordinates with wide exponent ranges
// took 56.5 cycles per call instead of 52.0, in one link out of four. The
// rows, which otherwise overlap, then ran one after the other, about one
// cycle later per limb.
//
// What is established is a rule about the two addresses, and it is a
// necessary condition only. In every program that was measured (the two
// loads at other distances, other loads of the row as the second one, the
// same pair made in the loop of another product) no placement was slow at
// which the two addresses did not differ in exactly those two bits. With
// addresses that do, what the row loses still depends on the code: the whole
// of it as the compiler writes the row, nothing with two taken branches in
// front of the load of a[i], a tenth with that load behind the other one
// instead of in front of it. So "two such loads share what the processor has
// learnt about waiting for a store" describes the row as it is and not the
// processor; what the processor does is not known (docs/benchmarking.md,
// "Two loads 256 bytes apart"). Behind a 512-byte boundary the first of the
// two loads lies in the first half of a 512-byte block and the second in the
// other half: they differ in bit 8 and never in bit 9, which is all the
// alignment relies on, and at every placement of the aligned functions that
// was measured the row took the fast value. Measured with
// tools/placement_functions.py; tools/check_row_alignment.py checks the
// addresses and the two loads in a linked program.
//
// Only clang, only arm64, only these two functions. GCC's code for them has
// no such pair of loads (GCC 16 on arm64 unrolls the one and keeps the row of
// the other in registers), no other product has two loads of one loop 256
// bytes apart with Apple clang 21 or LLVM 22 (with clang 18 for arm64 Linux
// the 10 x 15 product has; not measured), and no other processor was
// measured. The attribute places these two functions and nothing else: not a
// copy that a compiler inlines somewhere, and not the wide tier's
// mul_limbs(). The test-only builds of this source get it as well (harmless:
// the portable build's products have other code and gain nothing by it), and
// so would clang-cl for arm64 Windows, which no leg of the CI builds.
#if defined(__clang__) && defined(__aarch64__) && \
    !defined(SHEWCHUK_INTEGER_STAGE_UNALIGNED_PRODUCTS)
#define SHEWCHUK_INTEGER_STAGE_ROW_OF_TEN_ALIGNED __attribute__((aligned(512)))
template <>
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE SHEWCHUK_INTEGER_STAGE_ROW_OF_TEN_ALIGNED
Int<5 + 10> mul_out_of_line<5, 10>(const Int<5>& a, const Int<10>& b) noexcept {
  return mul(a, b);
}
template <>
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE SHEWCHUK_INTEGER_STAGE_ROW_OF_TEN_ALIGNED
Int<10 + 10> mul_out_of_line<10, 10>(const Int<10>& a, const Int<10>& b) noexcept {
  return mul(a, b);
}
#undef SHEWCHUK_INTEGER_STAGE_ROW_OF_TEN_ALIGNED
#endif

// -1, 0 or +1.
template <int N>
SHEWCHUK_INTEGER_STAGE_INLINE int sign(const Int<N>& a) noexcept {
  limb any = 0;
  for (int i = 0; i < N; i++) any |= a.w[i];
  return is_negative(a) ? -1 : (any != 0 ? 1 : 0);
}

#ifdef SHEWCHUK_INTEGER_STAGE_CHECKED
// Number of bits of |a|: the smallest k with |a| < 2^k.
template <int N>
int bit_length_of_magnitude(const Int<N>& a) noexcept {
  Int<N> magnitude = a;
  if (is_negative(a)) {
    limb carry = 1;
    for (int i = 0; i < N; i++) {
      const limb inverted = ~a.w[i];
      magnitude.w[i] = inverted + carry;
      carry = magnitude.w[i] < inverted;
    }
    // -2^(64N-1) is its own negation: its magnitude needs 64N bits.
    if (is_negative(magnitude)) return 64 * N;
  }
  for (int i = N - 1; i >= 0; i--) {
    if (magnitude.w[i] != 0) return 64 * i + bit_length(magnitude.w[i]);
  }
  return 0;
}
#endif

// Declares that `value` is an intermediate of the given kind: in the checked
// build, verifies the bound the proof states for that kind (and with it that
// the value fits its limbs with the sign bit to spare) and records how close
// the value came. In the shipped build this is the identity.
template <int N>
SHEWCHUK_INTEGER_STAGE_INLINE Int<N> bounded([[maybe_unused]] Kind kind, [[maybe_unused]] int D,
                                             [[maybe_unused]] int W, const Int<N>& value) noexcept {
#ifdef SHEWCHUK_INTEGER_STAGE_CHECKED
  const int bits = bit_length_of_magnitude(value);
  SHEWCHUK_INTEGER_STAGE_CHECK(N == limbs_of(kind, D));
  SHEWCHUK_INTEGER_STAGE_CHECK(bits <= magnitude_bits(kind, W));
  SHEWCHUK_INTEGER_STAGE_CHECK(bits <= 64 * N - 1);
  // Integers of a fixed number of limbs are the fast tiers'.
  SHEWCHUK_INTEGER_STAGE_CHECK(D >= 1 && D <= num_tiers);
  if (D >= 1 && D <= num_tiers && bits > observed_bits[kind][D]) observed_bits[kind][D] = bits;
#endif
  return value;
}

// ---------------------------------------------------------------------------
// The same integers with a number of limbs chosen at run time, for the wide
// tier: `n` limbs, least significant first, two's complement, in storage for
// K * wide_tier limbs. K is the number of factors of the determinant the
// value has (a difference 1, a product of two differences 2, ...), so a
// value of K factors in a tier of D limbs per difference has n = K * D
// limbs, as in the fixed tiers. The operations are those above with the
// loops running to n.
//
// Only the limbs w[0 .. n-1] of a Var are ever written, so only they may be
// read. A Var is therefore never copied as a whole: the copy a compiler
// writes for a plain struct reads every limb, and reading one that was never
// written is undefined behaviour. It is created with its number of limbs,
// and copying it copies that number and those limbs.
// ---------------------------------------------------------------------------
template <int K>
struct Var {
  int n;
  limb w[K * wide_tier];

  // A value of `limbs` limbs, which the operation that creates it writes.
  SHEWCHUK_INTEGER_STAGE_INLINE explicit Var(int limbs) noexcept : n(limbs) {}
  SHEWCHUK_INTEGER_STAGE_INLINE Var(const Var& other) noexcept : n(other.n) {
    for (int i = 0; i < n; i++) w[i] = other.w[i];
  }
  Var& operator=(const Var&) = delete;
};

template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE bool is_negative(const Var<K>& a) noexcept {
  return (a.w[a.n - 1] >> 63) != 0;
}

// A sum or a difference of two wide-tier integers that has not been computed
// yet, and likewise a product: what add(), sub() and mul() return here. A
// fixed-size integer is computed by its operation and handed on by value;
// one of these is computed by evaluate(), or by bounded(), which is what the
// determinants call, directly into the variable that receives it. That is
// what keeps a Var from being copied, and it lets the determinants be written
// once, for both kinds of integer. The references are to the operands: one
// of these lives only inside the expression that created it.
template <int K>
struct SumOrDifference {
  const Var<K>& a;
  const Var<K>& b;
  bool subtract;
};
template <int K, int L>
struct Product {
  const Var<K>& a;
  const Var<L>& b;
};

// a + b; a and b have the same number of limbs.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE SumOrDifference<K> add(const Var<K>& a, const Var<K>& b) noexcept {
  return {a, b, false};
}
// a - b; a and b have the same number of limbs.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE SumOrDifference<K> sub(const Var<K>& a, const Var<K>& b) noexcept {
  return {a, b, true};
}
// The exact product a * b.
template <int K, int L>
SHEWCHUK_INTEGER_STAGE_INLINE Product<K, L> mul(const Var<K>& a, const Var<L>& b) noexcept {
  return {a, b};
}

// a + b or a - b modulo 2^(64 n).
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE Var<K> evaluate(const SumOrDifference<K>& operation) noexcept {
  const Var<K>& a = operation.a;
  const Var<K>& b = operation.b;
  Var<K> r(a.n);
  limb carry = 0;
  if (operation.subtract) {
    for (int i = 0; i < a.n; i++) r.w[i] = sub_borrow(a.w[i], b.w[i], carry);
  } else {
    for (int i = 0; i < a.n; i++) r.w[i] = add_carry(a.w[i], b.w[i], carry);
  }
  SHEWCHUK_INTEGER_STAGE_CHECK(a.n == b.n);
  // No overflow: a sum of two values of different sign and a difference of two
  // of the same sign cannot overflow; otherwise the result has the sign of a.
  SHEWCHUK_INTEGER_STAGE_CHECK((is_negative(a) == is_negative(b)) == operation.subtract ||
                               is_negative(r) == is_negative(a));
  return r;
}

// The exact product of an n-limb and an m-limb signed integer in n + m limbs:
// the algorithm of mul() above. One copy of the code for all sizes.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE void mul_limbs(limb* r, const limb* a, int n,
                                                               const limb* b, int m) noexcept {
  for (int j = 0; j < m; j++) r[j] = 0;
  for (int i = 0; i < n; i++) {
    limb carry = 0;
    for (int j = 0; j < m; j++) {
      r[i + j] = multiply_add(a[i], b[j], r[i + j], carry, carry);
    }
    r[i + m] = carry;
  }
  const limb a_negative = limb{0} - (a[n - 1] >> 63);  // all ones or zero
  const limb b_negative = limb{0} - (b[m - 1] >> 63);
  limb borrow = 0;
  for (int j = 0; j < m; j++) r[n + j] = sub_borrow(r[n + j], b[j] & a_negative, borrow);
  borrow = 0;
  for (int i = 0; i < n; i++) r[m + i] = sub_borrow(r[m + i], a[i] & b_negative, borrow);
}
template <int K, int L>
SHEWCHUK_INTEGER_STAGE_INLINE Var<K + L> evaluate(const Product<K, L>& operation) noexcept {
  const Var<K>& a = operation.a;
  const Var<L>& b = operation.b;
  Var<K + L> r(a.n + b.n);
  mul_limbs(r.w, a.w, a.n, b.w, b.n);
  return r;
}

// -1, 0 or +1.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE int sign(const Var<K>& a) noexcept {
  limb any = 0;
  for (int i = 0; i < a.n; i++) any |= a.w[i];
  return is_negative(a) ? -1 : (any != 0 ? 1 : 0);
}

#ifdef SHEWCHUK_INTEGER_STAGE_CHECKED
// Number of bits of |a|, for n limbs at a: the smallest k with |a| < 2^k.
[[maybe_unused]] inline int bit_length_of_magnitude(const limb* a, int n) noexcept {
  if ((a[n - 1] >> 63) == 0) {
    for (int i = n - 1; i >= 0; i--) {
      if (a[i] != 0) return 64 * i + bit_length(a[i]);
    }
    return 0;
  }
  // The negation, limb by limb; its highest nonzero limb. -2^(64n-1) is its
  // own negation, and the result is then 64 n.
  int top = 0;
  limb top_limb = 0;
  limb carry = 1;
  for (int i = 0; i < n; i++) {
    const limb inverted = ~a[i];
    const limb negated = inverted + carry;
    carry = negated < inverted;
    if (negated != 0) top = i, top_limb = negated;
  }
  return 64 * top + bit_length(top_limb);
}
#endif

// The same declaration for the wide tier; in addition, the value has the
// number of limbs of its kind. It looks at the value where it is and returns
// nothing: handing a Var on, as bounded() hands an Int on, would be a copy.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE void check_bounds([[maybe_unused]] Kind kind, [[maybe_unused]] int D,
                                                [[maybe_unused]] int W,
                                                [[maybe_unused]] const Var<K>& value) noexcept {
#ifdef SHEWCHUK_INTEGER_STAGE_CHECKED
  const int bits = bit_length_of_magnitude(value.w, value.n);
  SHEWCHUK_INTEGER_STAGE_CHECK(value.n == limbs_of(kind, D));
  SHEWCHUK_INTEGER_STAGE_CHECK(value.n <= K * wide_tier);
  SHEWCHUK_INTEGER_STAGE_CHECK(bits <= magnitude_bits(kind, W));
  SHEWCHUK_INTEGER_STAGE_CHECK(bits <= 64 * value.n - 1);
  if (bits > observed_bits[kind][wide_tier_statistics]) {
    observed_bits[kind][wide_tier_statistics] = bits;
  }
#endif
}

// bounded() for the wide tier: computes the operation into the value it
// returns, which is the caller's variable (the compilers construct a returned
// local in place), and declares it there.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE Var<K> bounded(Kind kind, int D, int W,
                                             const SumOrDifference<K>& operation) noexcept {
  Var<K> value = evaluate(operation);
  check_bounds(kind, D, W, value);
  return value;
}
template <int K, int L>
SHEWCHUK_INTEGER_STAGE_INLINE Var<K + L> bounded(Kind kind, int D, int W,
                                                 const Product<K, L>& operation) noexcept {
  Var<K + L> value = evaluate(operation);
  check_bounds(kind, D, W, value);
  return value;
}

// ---------------------------------------------------------------------------
// Scaling: doubles -> integers with a common power-of-two factor
// ---------------------------------------------------------------------------

// The coordinates of one call after scaling. With `low` the same for all
// coordinates (it is not stored: the sign of the determinant does not depend
// on it), a nonzero coordinate i equals
//   (negative[i] ? -1 : +1) * magnitude[i] * 2^shift[i] * 2^low
// with magnitude[i] odd and 0 <= shift[i] < width. A zero coordinate has
// magnitude[i] == 0; its shift[i] is then a nonnegative number without
// meaning (0 if all coordinates are zero, more than 2^20 otherwise), and
// every use of a shift is a use on the magnitude, which is zero.
// `width` is W: the bit length of the largest scaled magnitude
// magnitude[i] * 2^shift[i], i.e. the smallest W with all of them < 2^W.
// It is 0 exactly when every coordinate is zero.
template <int K>
struct Scaled {
  limb magnitude[K];
  limb negative[K];  // all ones if the sign bit of the coordinate is set, else zero
  int shift[K];
  int width;
};

// Where the set bits of the coordinates of one call are. Biased by 1075: the
// lowest set bit of any coordinate is 2^(low - 1075) and every magnitude is
// below 2^(high - 1075). If all coordinates are zero, low is beyond 2^20 and
// high is 1. (Not a part of Scaled: the tiers do not need it, and Scaled
// keeps the layout the tiers were measured with.)
struct Extent {
  int low, high;
};

// Decomposes the K doubles whose bit patterns are in `bits`. Returns false,
// leaving `out` unspecified, if one of them is an infinity or a NaN.
//
// A double with biased exponent field b and fraction field f is
//   b = 0        (-1)^s * f * 2^-1074             (zero or subnormal)
//   0 < b < 2047 (-1)^s * (2^52 + f) * 2^(b-1075) (normal)
//   b = 2047     infinity or NaN
// so both finite cases are (-1)^s * m * 2^(E - 1075) with the integer
// m = f + 2^52 [b != 0] < 2^53 and E = max(b, 1) in [1, 2046].
//
// Exponents stay biased by 1075 in this function (only differences of them
// are used). Per coordinate, `lowest` is the exponent of its lowest set bit
// and `highest` one more than that of its highest set bit:
//   nonzero finite   1 <= lowest < highest <= 2046 + 53 = 2099
//   zero             lowest > 2^20, highest = 1
//   infinity, NaN    highest = 2047 + 53 = 2100
// A zero thus never is the minimum of `lowest` nor the maximum of `highest`
// when a nonzero coordinate exists, and a non-finite coordinate is the
// maximum of `highest`: no per-coordinate test is needed for either.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE bool scale(const limb* bits, Scaled<K>& out,
                                         Extent& extent) noexcept {
  int lowest[K];
  int low = INT_MAX, high = 0;
  for (int i = 0; i < K; i++) {
    const limb fraction = bits[i] & ((limb{1} << 52) - 1);
    const int biased = static_cast<int>((bits[i] >> 52) & 0x7ff);
    const limb m = fraction | (static_cast<limb>(biased != 0) << 52);
    const int exponent = biased + (biased == 0);
    // Strip the trailing zero bits: m = odd * 2^zeros. trailing_zeros(0) is
    // 64; the mask keeps the shift count in range and leaves m = 0 as it is.
    const int zeros = trailing_zeros(m);
    out.magnitude[i] = m >> (zeros & 63);
    out.negative[i] = limb{0} - (bits[i] >> 63);
    // zeros >> 6 is 1 for m = 0 and 0 otherwise (zeros <= 52 then).
    lowest[i] = exponent + zeros + ((zeros >> 6) << 20);
    const int highest = exponent + bit_length(m);
    low = lowest[i] < low ? lowest[i] : low;
    high = highest > high ? highest : high;
  }
  if (high >= 2047 + 53) return false;
  // All coordinates zero: high is 1 and low is beyond 2^20.
  out.width = high > low ? high - low : 0;
  extent.low = low;
  extent.high = high;
  for (int i = 0; i < K; i++) out.shift[i] = lowest[i] - low;
  return true;
}
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE bool scale(const limb* bits, Scaled<K>& out) noexcept {
  Extent extent;
  return scale(bits, out, extent);
}

// The scaled coordinate i as a D-limb integer. Requires out.width <= 64 D - 1
// (every tier's limit is below that), which makes the shifted magnitude fit
// with the sign bit to spare.
template <int D, int K>
SHEWCHUK_INTEGER_STAGE_INLINE Int<D> coordinate(const Scaled<K>& s, int i) noexcept {
  const limb m = s.magnitude[i];
  const int shift = s.shift[i];
  // For a nonzero coordinate, 0 <= shift < width <= 64 D - 1. For a zero one
  // the shift is meaningless, and m = 0 makes every part below zero.
  SHEWCHUK_INTEGER_STAGE_CHECK(shift >= 0);
  SHEWCHUK_INTEGER_STAGE_CHECK(m == 0 || shift + bit_length(m) <= s.width);
  const int bit = shift & 63;
  const limb low_part = m << bit;
  Int<D> magnitude;
  if constexpr (D == 1) {
    // shift <= 63 for a nonzero coordinate: bit is the whole shift, and the
    // shifted magnitude is below 2^width: no bit leaves the limb.
    SHEWCHUK_INTEGER_STAGE_CHECK(m == 0 || (shift == bit && (low_part >> bit) == m));
    magnitude.w[0] = low_part;
  } else {
    const int word = shift >> 6;
    // m >> (64 - bit) without a shift by 64 when bit is 0.
    const limb high_part = (m >> 1) >> (63 - bit);
    // If the high part has no limb to go to, it is zero (nothing is dropped).
    SHEWCHUK_INTEGER_STAGE_CHECK(m == 0 || word < D);
    SHEWCHUK_INTEGER_STAGE_CHECK(word + 1 < D || high_part == 0);
    for (int k = 0; k < D; k++) {
      magnitude.w[k] = (k == word ? low_part : 0) | (k == word + 1 ? high_part : 0);
    }
  }
  // Negate if the coordinate is negative: (x XOR mask) - mask, mask = -1 or 0.
  const limb mask = s.negative[i];
  Int<D> r;
  limb borrow = 0;
  for (int k = 0; k < D; k++) r.w[k] = sub_borrow(magnitude.w[k] ^ mask, mask, borrow);
  return bounded(COORDINATE, D, s.width, r);
}

// The same for the wide tier, in D = limbs_for_width(s.width) limbs.
template <int K>
SHEWCHUK_INTEGER_STAGE_INLINE Var<1> wide_coordinate(const Scaled<K>& s, int i) noexcept {
  const int D = limbs_for_width(s.width);
  const limb m = s.magnitude[i];
  const int shift = s.shift[i];
  SHEWCHUK_INTEGER_STAGE_CHECK(shift >= 0);
  SHEWCHUK_INTEGER_STAGE_CHECK(m == 0 || shift + bit_length(m) <= s.width);
  const int bit = shift & 63;
  const int word = shift >> 6;
  const limb low_part = m << bit;
  // m >> (64 - bit) without a shift by 64 when bit is 0.
  const limb high_part = (m >> 1) >> (63 - bit);
  // If a part has no limb to go to, it is zero (nothing is dropped).
  SHEWCHUK_INTEGER_STAGE_CHECK(m == 0 || word < D);
  SHEWCHUK_INTEGER_STAGE_CHECK(word + 1 < D || high_part == 0);
  // Negate if the coordinate is negative: (x XOR mask) - mask, mask = -1 or 0.
  const limb mask = s.negative[i];
  Var<1> r(D);
  limb borrow = 0;
  for (int k = 0; k < D; k++) {
    const limb magnitude = (k == word ? low_part : 0) | (k == word + 1 ? high_part : 0);
    r.w[k] = sub_borrow(magnitude ^ mask, mask, borrow);
  }
  check_bounds(COORDINATE, D, s.width, r);
  return r;
}

// A or B, by a condition known at compile time.
template <bool, class A, class B>
struct Choose {
  using type = A;
};
template <class A, class B>
struct Choose<false, A, B> {
  using type = B;
};

// ---------------------------------------------------------------------------
// The four determinants in tier D. Same expressions and sign conventions as
// the floating-point stage A of each predicate (and as predicates.c).
// ---------------------------------------------------------------------------
template <int D>
struct Tier {
  // A value with K factors: K * D limbs. The wide tier works with as many
  // limbs per difference as the width needs, limbs_for_width(W) <= D.
  template <int K>
  using Number = typename Choose<D == wide_tier, Var<K>, Int<K * D>>::type;
  static SHEWCHUK_INTEGER_STAGE_INLINE int limbs(int W) noexcept {
    return D == wide_tier ? limbs_for_width(W) : D;
  }

  // Declares the kind of intermediate `value` is: the label the checked
  // build verifies. In a fast tier `value` is the integer, handed on. In the
  // wide tier it is the operation, and what comes back is its result (see
  // SumOrDifference): no wide-tier integer is copied.
  template <class Value>
  static SHEWCHUK_INTEGER_STAGE_INLINE auto is(Kind kind, int W, const Value& value) noexcept
      -> decltype(bounded(kind, limbs(W), W, value)) {
    return bounded(kind, limbs(W), W, value);
  }
  // The exact product a * b. Tiers 1 and 2, which take the inputs met in
  // practice, get every multiplication expanded in place; the other fast
  // tiers call one shared copy per operand size, which costs tier 3 nothing
  // measurable and keeps the library's code smaller. The wide tier's
  // product is one function for all sizes (mul_limbs()).
  template <class A, class B>
  static SHEWCHUK_INTEGER_STAGE_INLINE auto times(const A& a, const B& b) noexcept {
    if constexpr (D <= 2 || D == wide_tier) {
      return mul(a, b);
    } else {
      return mul_out_of_line(a, b);
    }
  }

  // a - b for scaled coordinates a and b.
  template <int K>
  static SHEWCHUK_INTEGER_STAGE_INLINE Number<1> difference(const Scaled<K>& s, int a,
                                                             int b) noexcept {
    if constexpr (D == wide_tier) {
      return is(DIFFERENCE, s.width, sub(wide_coordinate(s, a), wide_coordinate(s, b)));
    } else {
      return is(DIFFERENCE, s.width, sub(coordinate<D>(s, a), coordinate<D>(s, b)));
    }
  }
  // p * q for differences p and q.
  static SHEWCHUK_INTEGER_STAGE_INLINE Number<2> product2(int W, const Number<1>& p,
                                                           const Number<1>& q) noexcept {
    return is(PRODUCT2, W, times(p, q));
  }
  // p q - r t for differences p, q, r, t.
  static SHEWCHUK_INTEGER_STAGE_INLINE Number<2> minor2(int W, const Number<1>& p, const Number<1>& q,
                                                         const Number<1>& r,
                                                         const Number<1>& t) noexcept {
    return is(MINOR2, W, sub(product2(W, p, q), product2(W, r, t)));
  }
  // d * m for a difference d and a 2 x 2 minor m.
  static SHEWCHUK_INTEGER_STAGE_INLINE Number<3> product3(int W, const Number<1>& d,
                                                           const Number<2>& m) noexcept {
    return is(PRODUCT3, W, times(d, m));
  }

  static int orient2d(const Scaled<6>& s) noexcept {
    const int W = s.width;
    const Number<1> acx = difference(s, 0, 4), acy = difference(s, 1, 5);
    const Number<1> bcx = difference(s, 2, 4), bcy = difference(s, 3, 5);
    return sign(minor2(W, acx, bcy, acy, bcx));
  }

  static int orient3d(const Scaled<12>& s) noexcept {
    const int W = s.width;
    const Number<1> adx = difference(s, 0, 9), ady = difference(s, 1, 10), adz = difference(s, 2, 11);
    const Number<1> bdx = difference(s, 3, 9), bdy = difference(s, 4, 10), bdz = difference(s, 5, 11);
    const Number<1> cdx = difference(s, 6, 9), cdy = difference(s, 7, 10), cdz = difference(s, 8, 11);
    const Number<2> bc = minor2(W, bdx, cdy, cdx, bdy);
    const Number<2> ca = minor2(W, cdx, ady, adx, cdy);
    const Number<2> ab = minor2(W, adx, bdy, bdx, ady);
    // A partial sum of the three terms is bounded like the whole sum.
    const Number<3> partial = is(MINOR3, W, add(product3(W, adz, bc), product3(W, bdz, ca)));
    return sign(is(MINOR3, W, add(partial, product3(W, cdz, ab))));
  }

  static int incircle(const Scaled<8>& s) noexcept {
    const int W = s.width;
    const Number<1> adx = difference(s, 0, 6), ady = difference(s, 1, 7);
    const Number<1> bdx = difference(s, 2, 6), bdy = difference(s, 3, 7);
    const Number<1> cdx = difference(s, 4, 6), cdy = difference(s, 5, 7);
    const Number<2> bc = minor2(W, bdx, cdy, cdx, bdy);
    const Number<2> ca = minor2(W, cdx, ady, adx, cdy);
    const Number<2> ab = minor2(W, adx, bdy, bdx, ady);
    const Number<2> alift = is(LIFT2, W, add(product2(W, adx, adx), product2(W, ady, ady)));
    const Number<2> blift = is(LIFT2, W, add(product2(W, bdx, bdx), product2(W, bdy, bdy)));
    const Number<2> clift = is(LIFT2, W, add(product2(W, cdx, cdx), product2(W, cdy, cdy)));
    const Number<4> a = is(INCIRCLE_TERM, W, times(alift, bc));
    const Number<4> b = is(INCIRCLE_TERM, W, times(blift, ca));
    const Number<4> c = is(INCIRCLE_TERM, W, times(clift, ab));
    const Number<4> partial = is(INCIRCLE_DET, W, add(a, b));
    return sign(is(INCIRCLE_DET, W, add(partial, c)));
  }

  // x^2 + y^2 + z^2 for differences x, y, z.
  static SHEWCHUK_INTEGER_STAGE_INLINE Number<2> lift3(int W, const Number<1>& x, const Number<1>& y,
                                                        const Number<1>& z) noexcept {
    const Number<2> partial = is(LIFT3, W, add(product2(W, x, x), product2(W, y, y)));
    return is(LIFT3, W, add(partial, product2(W, z, z)));
  }
  // The combination p +- q + r of three PRODUCT3 values.
  static SHEWCHUK_INTEGER_STAGE_INLINE Number<3> minor3(int W, const Number<3>& p,
                                                         bool subtract_q, const Number<3>& q,
                                                         const Number<3>& r) noexcept {
    const Number<3> partial = is(MINOR3, W, subtract_q ? sub(p, q) : add(p, q));
    return is(MINOR3, W, add(partial, r));
  }

  static int insphere(const Scaled<15>& s) noexcept {
    const int W = s.width;
    const Number<1> aex = difference(s, 0, 12), aey = difference(s, 1, 13), aez = difference(s, 2, 14);
    const Number<1> bex = difference(s, 3, 12), bey = difference(s, 4, 13), bez = difference(s, 5, 14);
    const Number<1> cex = difference(s, 6, 12), cey = difference(s, 7, 13), cez = difference(s, 8, 14);
    const Number<1> dex = difference(s, 9, 12), dey = difference(s, 10, 13), dez = difference(s, 11, 14);
    const Number<2> ab = minor2(W, aex, bey, bex, aey);
    const Number<2> bc = minor2(W, bex, cey, cex, bey);
    const Number<2> cd = minor2(W, cex, dey, dex, cey);
    const Number<2> da = minor2(W, dex, aey, aex, dey);
    const Number<2> ac = minor2(W, aex, cey, cex, aey);
    const Number<2> bd = minor2(W, bex, dey, dex, bey);
    // abc = aez bc - bez ac + cez ab, and so on.
    const Number<3> abc =
        minor3(W, product3(W, aez, bc), true, product3(W, bez, ac), product3(W, cez, ab));
    const Number<3> bcd =
        minor3(W, product3(W, bez, cd), true, product3(W, cez, bd), product3(W, dez, bc));
    const Number<3> cda =
        minor3(W, product3(W, cez, da), false, product3(W, dez, ac), product3(W, aez, cd));
    const Number<3> dab =
        minor3(W, product3(W, dez, ab), false, product3(W, aez, bd), product3(W, bez, da));
    const Number<2> alift = lift3(W, aex, aey, aez);
    const Number<2> blift = lift3(W, bex, bey, bez);
    const Number<2> clift = lift3(W, cex, cey, cez);
    const Number<2> dlift = lift3(W, dex, dey, dez);
    // det = (dlift abc - clift dab) + (blift cda - alift bcd)
    const Number<5> left = is(INSPHERE_DET, W,
                               sub(is(INSPHERE_TERM, W, times(dlift, abc)),
                                   is(INSPHERE_TERM, W, times(clift, dab))));
    const Number<5> right = is(INSPHERE_DET, W,
                                sub(is(INSPHERE_TERM, W, times(blift, cda)),
                                    is(INSPHERE_TERM, W, times(alift, bcd))));
    return sign(is(INSPHERE_DET, W, add(left, right)));
  }
};

// Tiers 4 and 5 as functions of their own: their integers are larger, and
// neither their code nor the stack they need is to become part of the
// function that holds tiers 1 to 3.
template <int D>
struct OutOfLine {
  [[maybe_unused]] static SHEWCHUK_INTEGER_STAGE_NOINLINE int orient2d(const Scaled<6>& s) noexcept {
    return Tier<D>::orient2d(s);
  }
  [[maybe_unused]] static SHEWCHUK_INTEGER_STAGE_NOINLINE int orient3d(const Scaled<12>& s) noexcept {
    return Tier<D>::orient3d(s);
  }
  [[maybe_unused]] static SHEWCHUK_INTEGER_STAGE_NOINLINE int incircle(const Scaled<8>& s) noexcept {
    return Tier<D>::incircle(s);
  }
  [[maybe_unused]] static SHEWCHUK_INTEGER_STAGE_NOINLINE int insphere(const Scaled<15>& s) noexcept {
    return Tier<D>::insphere(s);
  }
};

// The bit pattern of each of the `count` doubles at p.
SHEWCHUK_INTEGER_STAGE_INLINE void load_bits(const double* p, int count, limb* bits) noexcept {
  std::memcpy(bits, p, sizeof(double) * static_cast<std::size_t>(count));
}

// Scales the coordinates and evaluates the determinant in the narrowest fast
// tier that holds them. Tiers 1 to 3 are part of this code; coordinates wider
// than those go to beyond_tier_3_<predicate>(), which has tiers 4 and 5, the
// refusal and the wide tier. All coordinates zero (width 0) is decided by
// tier 1. This is the code of the request `exact_or_floating_point`, the one
// the predicates make on the path that matters for speed; up to its last
// line it does what it did when the stage had three tiers, on purpose: the
// machine code of the tiers that take the inputs met in practice is then
// what it was (measured: with tiers 4 and 5 added here, tiers 1 to 3 of one
// predicate or another got 1.5% to 7% slower with each of three compilers).
//
// One fast tier of the dispatch: if tier D accepts the width, it decides.
// `Run` is Tier (the tier's code becomes part of the function) or OutOfLine
// (a call). D is written once per tier, so the tier that runs is the one
// whose threshold was tested, and the threshold is tier_accepts(), which the
// static_asserts above tie to the derivation.
#define SHEWCHUK_INTEGER_STAGE_TIER(D, Run, predicate)                          \
  if (tier_accepts(D, s.width)) {                                               \
    SHEWCHUK_INTEGER_STAGE_RECORD(s.width, D);                                  \
    return Run<D>::predicate(s);                                                \
  }
#define SHEWCHUK_INTEGER_STAGE_DECIDE(predicate, count)                         \
  Scaled<count> s;                                                              \
  Extent extent;                                                                \
  if (!scale(bits, s, extent)) {                                                \
    SHEWCHUK_INTEGER_STAGE_RECORD(-1, 0);                                       \
    return not_finite;                                                          \
  }                                                                             \
  SHEWCHUK_INTEGER_STAGE_TIER(1, Tier, predicate)                               \
  SHEWCHUK_INTEGER_STAGE_TIER(2, Tier, predicate)                               \
  SHEWCHUK_INTEGER_STAGE_TIER(3, Tier, predicate)                               \
  return beyond_tier_3_##predicate(s, extent.low, extent.high)

// Coordinates wider than tier 3 holds: tier 4 or 5 by width; wider than
// those, refused inside the floating-point domain and decided by the wide
// tier outside.
#define SHEWCHUK_INTEGER_STAGE_BEYOND_TIER_3(predicate, degree)                 \
  SHEWCHUK_INTEGER_STAGE_TIER(4, OutOfLine, predicate)                          \
  SHEWCHUK_INTEGER_STAGE_TIER(5, OutOfLine, predicate)                          \
  if (in_floating_point_domain(degree, low, high)) {                            \
    SHEWCHUK_INTEGER_STAGE_RECORD(s.width, 0);                                  \
    return refused;                                                             \
  }                                                                             \
  SHEWCHUK_INTEGER_STAGE_RECORD(s.width, wide_tier);                            \
  return wide_##predicate(s)
static_assert(num_tiers == 5, "the two macros above list the fast tiers explicitly");

// The other two requests, in front of the code above: `prefer_floating_point`
// refuses inside the floating-point domain before any tier is tried, and
// `always_exact` sends coordinates wider than the fast tiers to the wide tier
// without asking where they are. Whatever is left is decided by the code
// above, which then cannot refuse: under `prefer_floating_point` the
// coordinates are outside the domain (or all zero), under `always_exact`
// they fit a fast tier. (The coordinates are scaled twice on these paths.
// They are rare.) `always_exact` is also what orient3d, incircle and insphere
// ask with behind their stage C (predicates.cpp, the *_wide_tier()
// functions): the coordinates are then those of a call that the code above
// refused, wider than the fast tiers, and the wide tier decides.
#define SHEWCHUK_INTEGER_STAGE_OTHER_REQUESTS(predicate, count, degree)        \
  if (request != Request::exact_or_floating_point) {                            \
    Scaled<count> s;                                                            \
    Extent extent;                                                              \
    if (!scale(bits, s, extent)) {                                              \
      SHEWCHUK_INTEGER_STAGE_RECORD(-1, 0);                                     \
      return not_finite;                                                        \
    }                                                                           \
    if (request == Request::prefer_floating_point) {                            \
      if (s.width != 0 && in_floating_point_domain(degree, extent.low, extent.high)) { \
        SHEWCHUK_INTEGER_STAGE_RECORD(s.width, 0);                              \
        return refused;                                                         \
      }                                                                         \
    } else if (!tier_accepts(num_tiers, s.width)) {                             \
      SHEWCHUK_INTEGER_STAGE_RECORD(s.width, wide_tier);                        \
      return wide_##predicate(s);                                               \
    }                                                                           \
  }

// orient2d: the wide tier's determinant, never inlined: the storage of its
// integers is large (docs/proofs/input-domain.md, section 7), and the stack
// it needs must not become part of the frame of the fast tiers.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int wide_orient2d(const Scaled<6>& s) noexcept {
  return Tier<wide_tier>::orient2d(s);
}
// Coordinates wider than tier 3 holds; `low` and `high` are those of the
// Extent (as two integers, so that the caller hands them over in registers).
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int beyond_tier_3_orient2d(
    const Scaled<6>& s, int low, int high) noexcept {
  SHEWCHUK_INTEGER_STAGE_BEYOND_TIER_3(orient2d, 2);
}
// The exact sign (-1, 0, +1), with the sign convention of the public
// function, or `refused`, or `not_finite`: the request
// `exact_or_floating_point`.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int orient2d(
    const double* pa, const double* pb, const double* pc) noexcept {
  limb bits[6];
  load_bits(pa, 2, bits), load_bits(pb, 2, bits + 2), load_bits(pc, 2, bits + 4);
  SHEWCHUK_INTEGER_STAGE_DECIDE(orient2d, 6);
}
// The same under any request.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int orient2d(
    const double* pa, const double* pb, const double* pc, Request request) noexcept {
  limb bits[6];
  load_bits(pa, 2, bits), load_bits(pb, 2, bits + 2), load_bits(pc, 2, bits + 4);
  SHEWCHUK_INTEGER_STAGE_OTHER_REQUESTS(orient2d, 6, 2)
  return orient2d(pa, pb, pc);
}

// orient3d: the wide tier's determinant, never inlined: the storage of its
// integers is large (docs/proofs/input-domain.md, section 7), and the stack
// it needs must not become part of the frame of the fast tiers.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int wide_orient3d(const Scaled<12>& s) noexcept {
  return Tier<wide_tier>::orient3d(s);
}
// Coordinates wider than tier 3 holds; `low` and `high` are those of the
// Extent (as two integers, so that the caller hands them over in registers).
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int beyond_tier_3_orient3d(
    const Scaled<12>& s, int low, int high) noexcept {
  SHEWCHUK_INTEGER_STAGE_BEYOND_TIER_3(orient3d, 3);
}
// The exact sign (-1, 0, +1), with the sign convention of the public
// function, or `refused`, or `not_finite`: the request
// `exact_or_floating_point`.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int orient3d(
    const double* pa, const double* pb, const double* pc, const double* pd) noexcept {
  limb bits[12];
  load_bits(pa, 3, bits), load_bits(pb, 3, bits + 3), load_bits(pc, 3, bits + 6);
  load_bits(pd, 3, bits + 9);
  SHEWCHUK_INTEGER_STAGE_DECIDE(orient3d, 12);
}
// The same under any request.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int orient3d(
    const double* pa, const double* pb, const double* pc, const double* pd, Request request) noexcept {
  limb bits[12];
  load_bits(pa, 3, bits), load_bits(pb, 3, bits + 3), load_bits(pc, 3, bits + 6);
  load_bits(pd, 3, bits + 9);
  SHEWCHUK_INTEGER_STAGE_OTHER_REQUESTS(orient3d, 12, 3)
  return orient3d(pa, pb, pc, pd);
}

// incircle: the wide tier's determinant, never inlined: the storage of its
// integers is large (docs/proofs/input-domain.md, section 7), and the stack
// it needs must not become part of the frame of the fast tiers.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int wide_incircle(const Scaled<8>& s) noexcept {
  return Tier<wide_tier>::incircle(s);
}
// Coordinates wider than tier 3 holds; `low` and `high` are those of the
// Extent (as two integers, so that the caller hands them over in registers).
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int beyond_tier_3_incircle(
    const Scaled<8>& s, int low, int high) noexcept {
  SHEWCHUK_INTEGER_STAGE_BEYOND_TIER_3(incircle, 4);
}
// The exact sign (-1, 0, +1), with the sign convention of the public
// function, or `refused`, or `not_finite`: the request
// `exact_or_floating_point`.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int incircle(
    const double* pa, const double* pb, const double* pc, const double* pd) noexcept {
  limb bits[8];
  load_bits(pa, 2, bits), load_bits(pb, 2, bits + 2), load_bits(pc, 2, bits + 4);
  load_bits(pd, 2, bits + 6);
  SHEWCHUK_INTEGER_STAGE_DECIDE(incircle, 8);
}
// The same under any request.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int incircle(
    const double* pa, const double* pb, const double* pc, const double* pd, Request request) noexcept {
  limb bits[8];
  load_bits(pa, 2, bits), load_bits(pb, 2, bits + 2), load_bits(pc, 2, bits + 4);
  load_bits(pd, 2, bits + 6);
  SHEWCHUK_INTEGER_STAGE_OTHER_REQUESTS(incircle, 8, 4)
  return incircle(pa, pb, pc, pd);
}

// insphere: the wide tier's determinant, never inlined: the storage of its
// integers is large (docs/proofs/input-domain.md, section 7), and the stack
// it needs must not become part of the frame of the fast tiers.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int wide_insphere(const Scaled<15>& s) noexcept {
  return Tier<wide_tier>::insphere(s);
}
// Coordinates wider than tier 3 holds; `low` and `high` are those of the
// Extent (as two integers, so that the caller hands them over in registers).
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int beyond_tier_3_insphere(
    const Scaled<15>& s, int low, int high) noexcept {
  SHEWCHUK_INTEGER_STAGE_BEYOND_TIER_3(insphere, 5);
}
// The exact sign (-1, 0, +1), with the sign convention of the public
// function, or `refused`, or `not_finite`: the request
// `exact_or_floating_point`.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int insphere(
    const double* pa, const double* pb, const double* pc, const double* pd,
    const double* pe) noexcept {
  limb bits[15];
  load_bits(pa, 3, bits), load_bits(pb, 3, bits + 3), load_bits(pc, 3, bits + 6);
  load_bits(pd, 3, bits + 9), load_bits(pe, 3, bits + 12);
  SHEWCHUK_INTEGER_STAGE_DECIDE(insphere, 15);
}
// The same under any request.
[[maybe_unused]] SHEWCHUK_INTEGER_STAGE_NOINLINE int insphere(
    const double* pa, const double* pb, const double* pc, const double* pd,
    const double* pe, Request request) noexcept {
  limb bits[15];
  load_bits(pa, 3, bits), load_bits(pb, 3, bits + 3), load_bits(pc, 3, bits + 6);
  load_bits(pd, 3, bits + 9), load_bits(pe, 3, bits + 12);
  SHEWCHUK_INTEGER_STAGE_OTHER_REQUESTS(insphere, 15, 5)
  return insphere(pa, pb, pc, pd, pe);
}

#undef SHEWCHUK_INTEGER_STAGE_OTHER_REQUESTS
#undef SHEWCHUK_INTEGER_STAGE_BEYOND_TIER_3
#undef SHEWCHUK_INTEGER_STAGE_DECIDE
#undef SHEWCHUK_INTEGER_STAGE_TIER

}  // namespace integer_stage
}  // namespace
}  // namespace shewchuk::detail
