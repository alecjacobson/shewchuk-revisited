// The exact value of a predicate's determinant, and the exact distance of a
// double from it.
//
// The oracle (oracle.h) says only which sign the determinant has. The tests
// of the floating-point filters need to know how far a filter's estimate is
// from the determinant, and whether that distance is within the filter's
// error bound. All three are numbers of the form (integer) * 2^(exponent),
// so the comparison can be made without any rounding: here it is done with
// the oracle's big integers and the determinant formulas of determinants.h.
//
// Nothing here rounds, except ratio_of(), which is for printing only and
// says so.
#pragma once

#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>

#include "bigint.h"
#include "determinants.h"
#include "predicate_ids.h"
#include "width.h"

namespace shewchuk_test {

// mantissa * 2^exponent. A zero has a zero mantissa and any exponent.
struct ExactNumber {
  BigInt mantissa;
  int exponent = 0;
};

// A finite double as an integer times a power of two, read from its bit
// pattern: (fraction) * 2^-1074 for a zero or a subnormal number,
// (2^52 + fraction) * 2^(field - 1075) otherwise. The oracle gets the same
// decomposition from frexp and ldexp; the two share no code, and
// exactly_decomposed() below compares this one with the double.
inline void decompose(double x, std::int64_t* mantissa, int* exponent) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  const int field = static_cast<int>((bits >> 52) & 0x7ff);
  const std::int64_t fraction = static_cast<std::int64_t>(bits & 0xfffffffffffffull);
  const std::int64_t magnitude = field == 0 ? fraction : fraction + (std::int64_t{1} << 52);
  *mantissa = (bits >> 63) != 0 ? -magnitude : magnitude;
  *exponent = field == 0 ? -1074 : field - 1075;
}

// Whether decompose() reproduces x: mantissa * 2^exponent, computed by
// ldexp (exact here: the mantissa has at most 53 bits and the result is x or
// it is not), equals x. False for an infinity or a NaN.
inline bool exactly_decomposed(double x) {
  if (!std::isfinite(x)) return false;
  std::int64_t mantissa;
  int exponent;
  decompose(x, &mantissa, &exponent);
  return std::ldexp(static_cast<double>(mantissa), exponent) == x;
}

// A finite double, exactly.
inline ExactNumber exact_of(double x) {
  std::int64_t mantissa;
  int exponent;
  decompose(x, &mantissa, &exponent);
  return {BigInt(mantissa), exponent};
}

// x.mantissa * 2^(x.exponent - unit), for a unit at or below the exponent of
// every nonzero number it is used with.
inline BigInt in_units_of(const ExactNumber& x, int unit) {
  if (x.mantissa.sign() == 0) return BigInt();
  return x.mantissa.shifted_left(static_cast<unsigned>(x.exponent - unit));
}

// The determinant of the predicate `pred` on finite coordinates, exactly,
// with the sign convention of the reference. The coordinates are scaled by
// one power of two, 2^-low, to integers; the determinant is homogeneous of
// degree DEGREE[pred] in them, so it is the integer determinant times
// 2^(DEGREE[pred] * low).
inline ExactNumber exact_determinant(Pred pred, const double* coords) {
  std::int64_t mantissa[MAX_COORDS];
  int exponent[MAX_COORDS];
  int low = INT_MAX;
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    decompose(coords[i], &mantissa[i], &exponent[i]);
    if (mantissa[i] != 0 && exponent[i] < low) low = exponent[i];
  }
  if (low == INT_MAX) return {};  // every coordinate is zero
  BigInt p[MAX_COORDS];
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    if (mantissa[i] != 0) {
      p[i] = BigInt(mantissa[i]).shifted_left(static_cast<unsigned>(exponent[i] - low));
    }
  }
  return {determinant_translated(pred, p), DEGREE[pred] * low};
}

// n / d for big integers that are not negative, rounded: for printing. The
// relative error is below 2^-50 (the three leading limbs of each, at least
// 65 bits, are converted and divided). 0 / 0 is 0; n / 0 is infinity.
inline double ratio_of(const BigInt& n, const BigInt& d) {
  if (n.sign() == 0) return 0.0;
  if (d.sign() == 0) return std::numeric_limits<double>::infinity();
  auto leading = [](const BigInt& x, int* exponent) {
    const auto& limbs = x.limbs();
    const std::size_t used = limbs.size() < 3 ? limbs.size() : 3;
    double value = 0.0;
    for (std::size_t i = 0; i < used; i++) {
      value = value * 4294967296.0 + static_cast<double>(limbs[limbs.size() - 1 - i]);
    }
    *exponent = 32 * static_cast<int>(limbs.size() - used);
    return value;
  };
  int n_exponent, d_exponent;
  const double n_leading = leading(n, &n_exponent), d_leading = leading(d, &d_exponent);
  return std::ldexp(n_leading / d_leading, n_exponent - d_exponent);
}

// How far a filter's estimate is from the determinant, against what the
// filter's error bound allows.
//
// A filter decides a call if |estimate| exceeds `bound`. What its analysis
// shows about the estimate is not |estimate - determinant| <= bound, but
//
//     |estimate - determinant| <= bound + r * max(0, |estimate| - bound)
//
// for a small `r`, the "allowance": the bound of the 1996 code leaves out the
// rounding error of the last operation that forms the estimate, which is at
// most r |estimate|, and accounts for it in the comparison instead
// ((1 - r) |estimate| > ..., solved for |estimate|). So where the filter does
// not certify, the error is within the bound; where it does, the error may
// exceed the bound by the fraction r of what the estimate exceeds it by. For
// every r < 1 that still makes the certified sign the right one: the error
// is then below |estimate|. With r = 0 it is the plain claim.
struct FilterError {
  // The sign of |estimate - determinant| - (bound + r max(0, |estimate| -
  // bound)): +1 if the error is beyond what the bound allows.
  int against_allowed;
  // The error equals the bound, and so does |estimate|: a filter that
  // decides on |estimate| >= bound then certifies an estimate whose error is
  // as large as itself.
  bool on_the_edge;
  // estimate == determinant.
  bool zero;
  // The fraction of the bound that this evaluation needs: the smallest f for
  // which the inequality above holds with f * bound in place of bound.
  // Rounded (ratio_of); it is above 1 exactly if against_allowed is +1.
  double needed;
  // The plain claim: the sign of |estimate - determinant| - bound, and the
  // rounded quotient of the two.
  int against_bound;
  double ratio;
};

// `estimate` and `bound` must be finite, `bound` not negative, and
// 0 <= allowance < 1.
inline FilterError filter_error(double estimate, double bound, double allowance,
                                const ExactNumber& determinant) {
  const ExactNumber e = exact_of(estimate), b = exact_of(bound);
  int unit = INT_MAX;
  for (const ExactNumber* x : {&e, &b, &determinant}) {
    if (x->mantissa.sign() != 0 && x->exponent < unit) unit = x->exponent;
  }
  if (unit == INT_MAX) return {0, false, true, 0.0, 0, 0.0};  // all three are zero
  BigInt magnitude = in_units_of(e, unit);
  if (magnitude.sign() < 0) magnitude = -magnitude;
  BigInt error = in_units_of(e, unit) - in_units_of(determinant, unit);
  if (error.sign() < 0) error = -error;
  const BigInt limit = in_units_of(b, unit);

  FilterError result;
  result.zero = error.sign() == 0;
  result.against_bound = (error - limit).sign();
  result.ratio = ratio_of(error, limit);
  result.on_the_edge = result.against_bound == 0 && (magnitude - limit).sign() == 0;

  // The allowance is m * 2^-s, an exact number below 1.
  std::int64_t m;
  int exponent;
  decompose(allowance, &m, &exponent);
  const unsigned s = static_cast<unsigned>(-exponent);
  const BigInt excess = magnitude - limit;
  if (m == 0 || excess.sign() <= 0) {
    result.against_allowed = result.against_bound;
  } else {
    // error - bound <= allowance * (|estimate| - bound), times 2^s.
    result.against_allowed = ((error - limit).shifted_left(s) - BigInt(m) * excess).sign();
  }
  if (m == 0 || (error - magnitude).sign() >= 0) {
    // No allowance; or the error is at least as large as the estimate, which
    // then says nothing about the sign: the bound must be at least the
    // error, for the filter not to certify.
    result.needed = result.ratio;
  } else {
    // (error - r |estimate|) / ((1 - r) bound), times 2^s above and below.
    const BigInt numerator = error.shifted_left(s) - BigInt(m) * magnitude;
    const BigInt denominator = (BigInt(1).shifted_left(s) - BigInt(m)) * limit;
    result.needed = numerator.sign() <= 0 ? 0.0 : ratio_of(numerator, denominator);
  }
  return result;
}

}  // namespace shewchuk_test
