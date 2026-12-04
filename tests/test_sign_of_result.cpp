// What a sign-returning function makes of the value its predicate returned:
// sign_of_result() of src/predicates.cpp, reached through the test-only
// build (shewchuk_hooked_sign_of_result(), src/test_hooks.h).
//
// The contract, for every double:
//
//   value > 0, an infinity included      +1
//   value < 0, an infinity included      -1
//   a zero of either sign                 0
//   a NaN, whatever its sign bit and      SHEWCHUK_SIGN_NOT_FINITE
//   payload, quiet or signalling
//
// The function is written so that compilers make conditional selects of it
// and no branch, in another way for each compiler (see its comment), and such
// forms are easy to get wrong, by the author or by the compiler, for exactly
// the values the predicates rarely or never return: a NaN, a negative zero, a
// subnormal number, an infinity. (One form that was tried was right in the
// source and wrong in the object code of one compiler: MSVC with /fp:precise
// compiled `!(value <= 0.0) - (value > 0.0)`, which is 1 for a NaN, to
// nothing, and this test failed for every NaN.) Through the predicates the
// function sees finite values that are not subnormal and quiet NaNs only, so
// this test hands it bit patterns directly:
//
//   classes   named values of every class: normal numbers of both signs,
//             both zeros, subnormal numbers of both signs, the largest and
//             the smallest magnitudes, both infinities, NaNs with either
//             sign bit, quiet and signalling, with the smallest, the largest
//             and other payloads;
//   sweep     every exponent field (0 to 2047) with both signs and 32
//             significands each, fixed and random; and 2048 more subnormal
//             numbers and 2048 more NaNs with random significands.
//
// What is expected is computed twice, independently of the library: from the
// bit pattern with integer operations (expected_from_bits), and by the chain
// of comparisons that the function used to be for every compiler
// (expected_from_comparisons). The two must agree with each other on every
// value, and the library with both.
//
// Then, through the public interface: the four shewchuk_<name>_sign()
// return, on fixed calls with every outcome, what the conversion makes of
// the value shewchuk_<name>() returns.
//
// test_sign_of_result controls: the negative control. The same checks are
// run on three wrong conversions, and each must be caught in exactly the
// classes it is wrong for:
//
//   nan-as-zero       (value > 0) - (value < 0): a NaN gives 0
//   negative-zero     -0.0 gives -1 (the sign bit read as the sign)
//   signs-exchanged   +1 and -1 exchanged: every nonzero number gets the
//                     opposite sign
//
// test_sign_of_result deep: the deep tier, a differential run of the
// conversion against the two specifications.
//
//   2^32 bit patterns: both signs, every exponent field, and for each of
//             those 4096 pairs 2^20 significands (every value of the ten
//             highest bits, which hold the quiet bit of a NaN, with every
//             value of the ten lowest);
//   corpus    the values the four predicates return on more than ten million
//             cases of the generators of the test corpus (tests/generators.h):
//             shewchuk_<name>_sign() of a case is what the chain of
//             comparisons, the bit pattern and the test-only conversion make
//             of the double shewchuk_<name>() returns for it. Prints which
//             classes of double the predicates returned.
//
// Exit status: 0 passed, 1 failed.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "generators.h"
#include "implementations.h"
#include "predicate_ids.h"
#include "shewchuk/predicates.h"
#include "test_hooks.h"

using shewchuk_test::Rng;

namespace {

const std::uint64_t SIGN_BIT = 0x8000000000000000ull;
const std::uint64_t EXPONENT_MASK = 0x7ff0000000000000ull;
const std::uint64_t SIGNIFICAND_MASK = 0x000fffffffffffffull;
const std::uint64_t QUIET_BIT = 0x0008000000000000ull;

double from_bits(std::uint64_t bits) {
  double value;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}
std::uint64_t to_bits(double value) {
  std::uint64_t bits;
  std::memcpy(&bits, &value, sizeof bits);
  return bits;
}

// The contract, read off the bit pattern: no floating-point operation.
int expected_from_bits(std::uint64_t bits) {
  const std::uint64_t magnitude = bits & ~SIGN_BIT;
  if (magnitude > EXPONENT_MASK) return SHEWCHUK_SIGN_NOT_FINITE;  // a NaN
  if (magnitude == 0) return 0;
  return bits & SIGN_BIT ? -1 : 1;
}

// The contract as the library wrote it before: three comparisons in a chain.
int expected_from_comparisons(double value) {
  if (value > 0.0) return 1;
  if (value < 0.0) return -1;
  if (value == 0.0) return 0;
  return SHEWCHUK_SIGN_NOT_FINITE;
}

// --- The conversions under test: the library's, and the wrong ones.

int nan_as_zero(double value) { return (value > 0.0) - (value < 0.0); }
int negative_zero(double value) {
  if (to_bits(value) == SIGN_BIT) return -1;
  return expected_from_comparisons(value);
}
// Right for a zero and for a NaN, and the opposite sign for everything else.
int signs_exchanged(double value) {
  if (value > 0.0) return -1;
  if (value < 0.0) return 1;
  if (value == 0.0) return 0;
  return SHEWCHUK_SIGN_NOT_FINITE;
}

// --- The values.

enum Class {
  POSITIVE_NORMAL,
  NEGATIVE_NORMAL,
  POSITIVE_ZERO,
  NEGATIVE_ZERO,
  POSITIVE_SUBNORMAL,
  NEGATIVE_SUBNORMAL,
  POSITIVE_INFINITY,
  NEGATIVE_INFINITY,
  QUIET_NAN,
  QUIET_NAN_SIGN_BIT_SET,
  SIGNALLING_NAN,
  SIGNALLING_NAN_SIGN_BIT_SET,
  NUM_CLASSES
};
const char* const CLASS_NAME[NUM_CLASSES] = {
    "positive normal", "negative normal", "+0", "-0", "positive subnormal", "negative subnormal",
    "+infinity", "-infinity", "quiet NaN", "quiet NaN, sign bit set", "signalling NaN",
    "signalling NaN, sign bit set"};

Class class_of(std::uint64_t bits) {
  const bool negative = (bits & SIGN_BIT) != 0;
  const std::uint64_t exponent = bits & EXPONENT_MASK, significand = bits & SIGNIFICAND_MASK;
  if (exponent == EXPONENT_MASK) {
    if (significand == 0) return negative ? NEGATIVE_INFINITY : POSITIVE_INFINITY;
    if (significand & QUIET_BIT) return negative ? QUIET_NAN_SIGN_BIT_SET : QUIET_NAN;
    return negative ? SIGNALLING_NAN_SIGN_BIT_SET : SIGNALLING_NAN;
  }
  if (exponent == 0) {
    if (significand == 0) return negative ? NEGATIVE_ZERO : POSITIVE_ZERO;
    return negative ? NEGATIVE_SUBNORMAL : POSITIVE_SUBNORMAL;
  }
  return negative ? NEGATIVE_NORMAL : POSITIVE_NORMAL;
}

struct Named {
  const char* name;
  std::uint64_t bits;
};
// One of each kind by name; with the sign bit set as well (below).
const Named NAMED[] = {
    {"1", 0x3ff0000000000000ull},
    {"the smallest normal number, 2^-1022", 0x0010000000000000ull},
    {"the largest double", 0x7fefffffffffffffull},
    {"1 + 2^-52", 0x3ff0000000000001ull},
    {"2^-914, about the smallest nonzero value a floating-point stage returns",
     0x06d0000000000000ull},
    {"zero", 0x0000000000000000ull},
    {"the smallest subnormal number, 2^-1074", 0x0000000000000001ull},
    {"the largest subnormal number", 0x000fffffffffffffull},
    {"a subnormal number with one bit, 2^-1023", 0x0008000000000000ull},
    {"infinity", 0x7ff0000000000000ull},
    {"the quiet NaN with no payload (what the predicates return)", 0x7ff8000000000000ull},
    {"the quiet NaN with the largest payload", 0x7fffffffffffffffull},
    {"a quiet NaN with payload 1", 0x7ff8000000000001ull},
    {"the signalling NaN with the smallest payload", 0x7ff0000000000001ull},
    {"the signalling NaN with the largest payload", 0x7ff7ffffffffffffull},
    {"a signalling NaN with one high payload bit", 0x7ff4000000000000ull},
};

struct Counts {
  long values[NUM_CLASSES] = {};
  long wrong[NUM_CLASSES] = {};
  // The first wrong value of each class.
  std::uint64_t first_bits[NUM_CLASSES] = {};
  int first_returned[NUM_CLASSES] = {};
  long specifications_disagree = 0;
};

void judge(int (*conversion)(double), std::uint64_t bits, Counts* counts) {
  const double value = from_bits(bits);
  const Class which = class_of(bits);
  const int expected = expected_from_bits(bits);
  if (expected_from_comparisons(value) != expected) counts->specifications_disagree++;
  const int returned = conversion(value);
  counts->values[which]++;
  if (returned == expected) return;
  if (counts->wrong[which]++ == 0) {
    counts->first_bits[which] = bits;
    counts->first_returned[which] = returned;
  }
}

Counts run(int (*conversion)(double)) {
  Counts counts;
  for (const Named& named : NAMED) {
    judge(conversion, named.bits, &counts);
    judge(conversion, named.bits | SIGN_BIT, &counts);
  }
  // Every exponent field, both signs, 32 significands: 8 fixed, 24 random.
  Rng rng(20261203);
  const std::uint64_t fixed[8] = {0, 1, 2, QUIET_BIT, QUIET_BIT | 1, QUIET_BIT >> 1,
                                  SIGNIFICAND_MASK, SIGNIFICAND_MASK >> 1};
  for (std::uint64_t exponent = 0; exponent < 2048; exponent++) {
    for (int k = 0; k < 32; k++) {
      const std::uint64_t significand = k < 8 ? fixed[k] : rng.u64() & SIGNIFICAND_MASK;
      const std::uint64_t bits = (exponent << 52) | significand;
      judge(conversion, bits, &counts);
      judge(conversion, bits | SIGN_BIT, &counts);
    }
  }
  // The two exponent fields whose values are not normal numbers have one
  // pass of the sweep each: 2048 more subnormal numbers and 2048 more NaNs,
  // of both signs, the NaNs quiet and signalling as the payload falls.
  for (int k = 0; k < 2048; k++) {
    const std::uint64_t significand = (rng.u64() & SIGNIFICAND_MASK) | 1;
    const std::uint64_t sign = k & 1 ? SIGN_BIT : 0;
    judge(conversion, sign | significand, &counts);
    judge(conversion, sign | EXPONENT_MASK | significand, &counts);
  }
  return counts;
}

void print(const char* name, const Counts& counts) {
  std::printf("%s\n", name);
  for (int c = 0; c < NUM_CLASSES; c++) {
    std::printf("  %-30s %7ld values, %7ld wrong", CLASS_NAME[c], counts.values[c], counts.wrong[c]);
    if (counts.wrong[c]) {
      std::printf(" (first: bits %016llx gave %d, expected %d)",
                  static_cast<unsigned long long>(counts.first_bits[c]), counts.first_returned[c],
                  expected_from_bits(counts.first_bits[c]));
    }
    std::printf("\n");
  }
}

int g_failures = 0;
void fail(const std::string& what) {
  g_failures++;
  std::printf("FAILED: %s\n", what.c_str());
}

// Every class has values, and the two specifications are one.
void check_the_test_itself(const Counts& counts) {
  for (int c = 0; c < NUM_CLASSES; c++) {
    if (counts.values[c] < 1) fail(std::string("the test has no values of the class ") + CLASS_NAME[c]);
  }
  if (counts.specifications_disagree) {
    fail("the two specifications of the contract disagree on " +
         std::to_string(counts.specifications_disagree) +
         " values: the bit pattern and the chain of comparisons (is this test compiled with "
         "-ffinite-math-only, or run with denormals-are-zero?)");
  }
}

// --- The public interface: _sign() is the conversion of the value.

// One call per predicate with a known sign: the last point of each.
struct Call {
  const char* what;
  int expected;
  double c2[2];  // orient2d of (0,0), (1,0) and this point
  double d3[3];  // orient3d of (0,0,0), (1,0,0), (0,1,0) and this point
  double q2[2];  // incircle of (0,0), (1,0), (0,1) and this point
  double q3[3];  // insphere of (0,0,0), (1,0,0), (0,1,0), (0,0,-1) and this point
};

void test_public_interface() {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double infinity = std::numeric_limits<double>::infinity();
  // The circle has centre (1/2, 1/2) and passes through (1, 1); the sphere has
  // centre (1/2, 1/2, -1/2) and passes through (1, 1, 0). A point below the
  // plane z = 0 is on the positive side of orient3d.
  const Call calls[] = {
      {"positive", 1, {0.5, 1.0}, {0.25, 0.25, -1.0}, {0.5, 0.5}, {0.5, 0.5, -0.5}},
      {"negative", -1, {0.5, -1.0}, {0.25, 0.25, 1.0}, {2.0, 2.0}, {2.0, 2.0, 2.0}},
      {"zero", 0, {0.5, 0.0}, {0.25, 0.25, 0.0}, {1.0, 1.0}, {1.0, 1.0, 0.0}},
      {"positive, by the last bit", 1, {0.5, 0x1p-1000}, {0.25, 0.25, -0x1p-1000},
       {1.0, 1.0 - 0x1p-53}, {1.0, 1.0, -0x1p-60}},
      {"negative, by the last bit", -1, {0.5, -0x1p-1000}, {0.25, 0.25, 0x1p-1000},
       {1.0, 1.0 + 0x1p-52}, {1.0, 1.0, 0x1p-60}},
      {"a NaN coordinate", SHEWCHUK_SIGN_NOT_FINITE, {0.5, nan}, {0.25, nan, -1.0}, {nan, 0.5},
       {0.5, 0.5, nan}},
      {"an infinite coordinate", SHEWCHUK_SIGN_NOT_FINITE, {infinity, 1.0}, {0.25, 0.25, infinity},
       {0.5, infinity}, {infinity, 0.5, -0.5}},
      {"a negative infinite coordinate", SHEWCHUK_SIGN_NOT_FINITE, {0.5, -infinity},
       {-infinity, 0.25, -1.0}, {-infinity, 0.5}, {0.5, -infinity, -0.5}},
  };
  const double a2[2] = {0, 0}, b2[2] = {1, 0}, c2[2] = {0, 1};
  const double a3[3] = {0, 0, 0}, b3[3] = {1, 0, 0}, c3[3] = {0, 1, 0}, d3[3] = {0, 0, -1};
  const char* const names[4] = {"orient2d", "orient3d", "incircle", "insphere"};
  for (const Call& call : calls) {
    const double values[4] = {shewchuk_orient2d(a2, b2, call.c2), shewchuk_orient3d(a3, b3, c3, call.d3),
                              shewchuk_incircle(a2, b2, c2, call.q2),
                              shewchuk_insphere(a3, b3, c3, d3, call.q3)};
    const int signs[4] = {shewchuk_orient2d_sign(a2, b2, call.c2),
                          shewchuk_orient3d_sign(a3, b3, c3, call.d3),
                          shewchuk_incircle_sign(a2, b2, c2, call.q2),
                          shewchuk_insphere_sign(a3, b3, c3, d3, call.q3)};
    for (int p = 0; p < 4; p++) {
      if (signs[p] != call.expected) {
        fail(std::string("shewchuk_") + names[p] + "_sign() returned " + std::to_string(signs[p]) +
             ", expected " + std::to_string(call.expected) + " (" + call.what + ")");
      }
      if (signs[p] != shewchuk_hooked_sign_of_result(values[p]) ||
          signs[p] != expected_from_bits(to_bits(values[p]))) {
        fail(std::string("shewchuk_") + names[p] + "_sign() is not the conversion of the value "
             "shewchuk_" + names[p] + "() returns (" + call.what + ")");
      }
    }
  }
}

int test_library() {
  const Counts counts = run(shewchuk_hooked_sign_of_result);
  print("sign_of_result() of the library (test-only build)", counts);
  check_the_test_itself(counts);
  for (int c = 0; c < NUM_CLASSES; c++) {
    if (counts.wrong[c]) {
      fail(std::string("sign_of_result() is wrong for ") + std::to_string(counts.wrong[c]) +
           " values of the class " + CLASS_NAME[c]);
    }
  }
  test_public_interface();
  if (g_failures) {
    std::printf("FAIL: %d checks failed\n", g_failures);
    return 1;
  }
  std::printf("PASS: the conversion of a value to the int of the sign-returning interface is the "
              "contract on every class of double, and the four _sign functions apply it\n");
  return 0;
}

// The negative control: each wrong conversion is caught, in exactly the
// classes it is wrong for.
int test_controls() {
  struct Control {
    const char* name;
    int (*conversion)(double);
    bool wrong_for[NUM_CLASSES];
  };
  const Control controls[] = {
      {"nan-as-zero: (value > 0) - (value < 0)", nan_as_zero,
       {false, false, false, false, false, false, false, false, true, true, true, true}},
      {"negative-zero: -0.0 gives -1", negative_zero,
       {false, false, false, true, false, false, false, false, false, false, false, false}},
      {"signs-exchanged: -1 for a positive value, +1 for a negative one", signs_exchanged,
       {true, true, false, false, true, true, true, true, false, false, false, false}},
  };
  for (const Control& control : controls) {
    const Counts counts = run(control.conversion);
    print(control.name, counts);
    check_the_test_itself(counts);
    for (int c = 0; c < NUM_CLASSES; c++) {
      // Wrong for every value of a class it is wrong for, and for no other.
      const long expected = control.wrong_for[c] ? counts.values[c] : 0;
      if (counts.wrong[c] != expected) {
        fail(std::string(control.name) + ": " + std::to_string(counts.wrong[c]) +
             " values of the class " + CLASS_NAME[c] + " were found wrong, expected " +
             std::to_string(expected));
      }
    }
  }
  if (g_failures) {
    std::printf("FAIL: %d checks failed\n", g_failures);
    return 1;
  }
  std::printf("PASS: negative control: each of the three wrong conversions is caught, in exactly "
              "the classes of double it is wrong for\n");
  return 0;
}

int sign_form(shewchuk_test::Pred pred, const double* c) {
  switch (pred) {
    case shewchuk_test::ORIENT2D: return shewchuk_orient2d_sign(c, c + 2, c + 4);
    case shewchuk_test::ORIENT3D: return shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9);
    case shewchuk_test::INCIRCLE: return shewchuk_incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}

// The deep tier (see the top of this file).
int test_deep() {
  // 2^32 bit patterns.
  Counts counts;
  for (std::uint64_t sign = 0; sign < 2; sign++) {
    for (std::uint64_t exponent = 0; exponent < 2048; exponent++) {
      const std::uint64_t top = (sign << 63) | (exponent << 52);
      for (std::uint64_t high = 0; high < 1024; high++) {
        for (std::uint64_t low = 0; low < 1024; low++) {
          judge(shewchuk_hooked_sign_of_result, top | (high << 42) | low, &counts);
        }
      }
    }
  }
  long long patterns = 0;
  for (int c = 0; c < NUM_CLASSES; c++) patterns += counts.values[c];
  print("sign_of_result() of the library (test-only build), 2^32 bit patterns", counts);
  check_the_test_itself(counts);
  if (patterns != (1ll << 32)) fail("the sweep does not have 2^32 bit patterns");
  for (int c = 0; c < NUM_CLASSES; c++) {
    if (counts.wrong[c]) {
      fail(std::string("sign_of_result() is wrong for ") + std::to_string(counts.wrong[c]) +
           " values of the class " + CLASS_NAME[c]);
    }
  }

  // The values the predicates return on the generators of the corpus.
  const long cases_per_generator = 110000;
  long cases[shewchuk_test::NUM_PREDS] = {}, wrong[shewchuk_test::NUM_PREDS] = {};
  long returned_class[NUM_CLASSES] = {}, returned_sign[4] = {};
  const shewchuk_test::Implementation& library = *shewchuk_test::find_implementation("library");
  shewchuk_test::for_each_case(
      cases_per_generator, [&](const shewchuk_test::Generator& generator, const double* c) {
        const double value = library.call(generator.pred, c);
        const int sign = sign_form(generator.pred, c);
        cases[generator.pred]++;
        returned_class[class_of(to_bits(value))]++;
        returned_sign[sign == SHEWCHUK_SIGN_NOT_FINITE ? 3 : sign + 1]++;
        if (sign != expected_from_comparisons(value) || sign != expected_from_bits(to_bits(value)) ||
            sign != shewchuk_hooked_sign_of_result(value)) {
          if (wrong[generator.pred]++ == 0) {
            std::printf("first wrong case of %s: the value has the bits %016llx, the sign-returning "
                        "function gave %d\n",
                        generator.name.c_str(), static_cast<unsigned long long>(to_bits(value)), sign);
          }
        }
      });
  long total = 0;
  std::printf("the values the predicates return on the generators of the corpus\n");
  for (int p = 0; p < shewchuk_test::NUM_PREDS; p++) {
    std::printf("  %-10s %9ld cases, %ld on which shewchuk_%s_sign() is not the conversion of the "
                "value\n",
                shewchuk_test::PRED_NAME[p], cases[p], wrong[p], shewchuk_test::PRED_NAME[p]);
    total += cases[p];
    if (wrong[p]) fail(std::string("shewchuk_") + shewchuk_test::PRED_NAME[p] + "_sign() on the corpus");
  }
  std::printf("  returned signs: %ld negative, %ld zero, %ld positive, %ld not finite\n",
              returned_sign[0], returned_sign[1], returned_sign[2], returned_sign[3]);
  std::printf("  returned values by class:");
  for (int c = 0; c < NUM_CLASSES; c++) {
    if (returned_class[c]) std::printf(" %s %ld;", CLASS_NAME[c], returned_class[c]);
  }
  std::printf("\n");
  if (total < 10000000) fail("fewer than ten million cases of the corpus generators");
  if (returned_sign[0] == 0 || returned_sign[1] == 0 || returned_sign[2] == 0) {
    fail("the cases of the corpus generators do not have every sign");
  }
  if (g_failures) {
    std::printf("FAIL: %d checks failed\n", g_failures);
    return 1;
  }
  std::printf("PASS: on 2^32 bit patterns and on the values the predicates return for %ld cases, "
              "the conversion is the chain of comparisons it replaced\n", total);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::strcmp(argv[1], "controls") == 0) return test_controls();
  if (argc == 2 && std::strcmp(argv[1], "deep") == 0) return test_deep();
  if (argc != 1) {
    std::fprintf(stderr, "usage: test_sign_of_result [controls | deep]\n");
    return 2;
  }
  return test_library();
}
