// A program of a project that consumes the installed library (CMakeLists.txt
// in this directory; the test library.package builds and runs it). It calls
// every predicate of the C++ interface, in both forms, on near-degenerate
// inputs whose exact signs are known without the library, and uses the
// constants of the namespace where the language asks for a constant
// expression.
//
// Every call is printed as "<predicate> <coordinates> <sign>", the
// coordinates as hexadecimal floating-point numbers: the test hands these
// lines to an exact oracle in another language (tools/oracle_check.py:
// Gaussian elimination over Python's fractions), which computes each sign
// again from the printed coordinates.
//
// The inputs, and why the signs are what the program expects. E is a power
// of two far below the last bit of 1.0, so plain double arithmetic gets every
// one of these determinants as zero or with the wrong sign (1 - 2^-60 rounds
// to 1):
//
//   orient2d  a = (1, 1), b = (-1, -1), c = (x, y): the determinant is
//             (1 - x)(-1 - y) - (1 - y)(-1 - x) = 2 (x - y). Positive for
//             c = (2^-60, 2^-61), negative for (2^-61, 2^-60), zero for
//             (2^-60, 2^-60), which is on the line.
//   orient3d  a = (1, 0, 1), b = (0, 1, 1), c = (-1, -1, -2), three points of
//             the plane z = x + y, and d = (x, y, z): the determinant is
//             linear in d, zero on the plane and -3 for d = (0, 0, 1), so it
//             is -3 (z - x - y). With x = y = 2^-60: negative for
//             z = 2^-59 + 2^-111, positive for z = 2^-59 - 2^-112, zero for
//             z = 2^-59.
//   incircle  a = (1, 0), b = (0, 1), c = (-1, 0), counterclockwise on the
//             unit circle, and d: the sign is that of 1 - |d|^2. For
//             d = (2^-40, -1) that is -2^-80; for d = (2^-40, -(1 - 2^-53))
//             it is 2^-52 - 2^-80 - 2^-106, positive; d = (0, -1) is on the
//             circle.
//   insphere  a = (1, 0, 0), b = (0, 1, 0), c = (0, 0, 1), d = (-1, 0, 0) on
//             the unit sphere, with orient3d(a, b, c, d) > 0 (the determinant
//             is 2), and e: the sign is that of 1 - |e|^2. For
//             e = (2^-40, 2^-40, -1) that is -2^-79; for
//             e = (2^-40, 2^-40, -(1 - 2^-53)) it is 2^-52 - 2^-79 - 2^-106,
//             positive; e = (0, 0, -1) is on the sphere.
//
// The test compiles this file with -ffast-math -ffp-contract=fast (/fp:fast
// for MSVC). Nothing here rounds: the coordinates are powers of two, made by
// halving, and sums of two of them that a double holds exactly. So those
// flags can change nothing that this file computes, and what the calls
// return is the library's, which was compiled elsewhere.
#include <shewchuk/predicates.h>

#include <cstdio>

static_assert(shewchuk::sign_not_finite == SHEWCHUK_SIGN_NOT_FINITE,
              "the constant of the namespace has the value of the macro");
static_assert((shewchuk::fp_rounding_not_nearest | shewchuk::fp_subnormals_are_zero |
               shewchuk::fp_traps_enabled | shewchuk::fp_unknown) == 15,
              "the four bits of shewchuk::fp_environment()");

namespace {

int failures = 0;

// 2^exponent for an exponent that is not positive, exactly: halving a power
// of two rounds nothing.
double pow2(int exponent) {
  double value = 1.0;
  for (int i = exponent; i < 0; ++i) {
    value *= 0.5;
  }
  return value;
}

int sign_of(double value) { return (value > 0.0) - (value < 0.0); }

void report(const char *predicate, const double *coordinates, int count, int sign, double value,
            int expected) {
  std::printf("%s", predicate);
  for (int i = 0; i < count; ++i) {
    std::printf(" %a", coordinates[i]);
  }
  std::printf(" %d\n", sign);
  if (sign != expected || sign_of(value) != expected) {
    std::printf("WRONG: the exact sign is %d; the sign-returning function returned %d and the "
                "value-returning one a double of sign %d\n",
                expected, sign, sign_of(value));
    ++failures;
  }
}

void orient2d_case(double x, double y, int expected) {
  const double p[6] = {1.0, 1.0, -1.0, -1.0, x, y};
  report("orient2d", p, 6, shewchuk::orient2d_sign(p, p + 2, p + 4),
         shewchuk::orient2d(p, p + 2, p + 4), expected);
}

void orient3d_case(double z, int expected) {
  const double p[12] = {1.0, 0.0, 1.0, 0.0, 1.0, 1.0, -1.0, -1.0, -2.0, pow2(-60), pow2(-60), z};
  report("orient3d", p, 12, shewchuk::orient3d_sign(p, p + 3, p + 6, p + 9),
         shewchuk::orient3d(p, p + 3, p + 6, p + 9), expected);
}

void incircle_case(double x, double y, int expected) {
  const double p[8] = {1.0, 0.0, 0.0, 1.0, -1.0, 0.0, x, y};
  report("incircle", p, 8, shewchuk::incircle_sign(p, p + 2, p + 4, p + 6),
         shewchuk::incircle(p, p + 2, p + 4, p + 6), expected);
}

void insphere_case(double x, double y, double z, int expected) {
  const double p[15] = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, -1.0, 0.0, 0.0, x, y, z};
  report("insphere", p, 15, shewchuk::insphere_sign(p, p + 3, p + 6, p + 9, p + 12),
         shewchuk::insphere(p, p + 3, p + 6, p + 9, p + 12), expected);
}

// What the environment function says, by the constants as case labels.
const char *environment_name(int bit) {
  switch (bit) {
    case shewchuk::fp_rounding_not_nearest:
      return "rounding-not-nearest";
    case shewchuk::fp_subnormals_are_zero:
      return "subnormals-are-zero";
    case shewchuk::fp_traps_enabled:
      return "traps-enabled";
    case shewchuk::fp_unknown:
      return "unknown";
    default:
      return "no-such-bit";
  }
}

}  // namespace

int main() {
  const double just_below_one = 1.0 - pow2(-53);

  orient2d_case(pow2(-60), pow2(-61), 1);
  orient2d_case(pow2(-61), pow2(-60), -1);
  orient2d_case(pow2(-60), pow2(-60), 0);

  orient3d_case(pow2(-59) + pow2(-111), -1);
  orient3d_case(pow2(-59) - pow2(-112), 1);
  orient3d_case(pow2(-59), 0);

  incircle_case(pow2(-40), -1.0, -1);
  incircle_case(pow2(-40), -just_below_one, 1);
  incircle_case(0.0, -1.0, 0);

  insphere_case(pow2(-40), pow2(-40), -1.0, -1);
  insphere_case(pow2(-40), pow2(-40), -just_below_one, 1);
  insphere_case(0.0, 0.0, -1.0, 0);

  // Not a sign: what the calling thread's floating-point environment is when
  // this program runs. A program linked with -ffast-math starts with
  // flush-to-zero on some platforms; the inputs above have nothing near the
  // subnormal range, so their signs do not depend on it.
  const int environment = shewchuk::fp_environment();
  std::printf("fp_environment %d", environment);
  for (int bit = 1; bit <= shewchuk::fp_unknown; bit *= 2) {
    if (environment & bit) {
      std::printf(" %s", environment_name(bit));
    }
  }
  std::printf("\n");

  if (failures != 0) {
    std::printf("FAIL: %d calls of the installed library, from C++, did not return the exact "
                "sign\n", failures);
    return 1;
  }
  std::printf("PASS: 12 calls of the installed library, from C++, each in both forms, returned "
              "the exact sign\n");
  return 0;
}
