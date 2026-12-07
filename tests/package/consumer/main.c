/* The C interface of the installed library, from a C file of a project that
 * consumes the package (CMakeLists.txt in this directory; the test
 * library.package builds and runs it). The inputs and their exact signs are
 * those of main.cpp, which says where the signs come from. Here they go
 * through shewchuk_<name>_sign() and through the names of 1996, orient2d()
 * and the others, which <shewchuk/predicates_1996.h> gives a file that asks
 * for them.
 *
 * Every call is printed as "<predicate> <coordinates> <sign>" for the exact
 * oracle of the test, as in main.cpp. Nothing in this file rounds, so the
 * flags it is compiled with (-ffast-math -ffp-contract=fast, /fp:fast)
 * change nothing that it computes. */
#include <shewchuk/predicates_1996.h>

#include <stdio.h>

enum {
  bits_of_the_environment = SHEWCHUK_FP_ROUNDING_NOT_NEAREST | SHEWCHUK_FP_SUBNORMALS_ARE_ZERO |
                            SHEWCHUK_FP_TRAPS_ENABLED | SHEWCHUK_FP_UNKNOWN
};

static int failures = 0;

/* 2^exponent for an exponent that is not positive, exactly: halving a power
 * of two rounds nothing. */
static double pow2(int exponent) {
  double value = 1.0;
  int i;
  for (i = exponent; i < 0; ++i) {
    value *= 0.5;
  }
  return value;
}

static int sign_of(double value) { return (value > 0.0) - (value < 0.0); }

static void report(const char *predicate, const double *coordinates, int count, int sign,
                   double value, int expected) {
  int i;
  printf("%s", predicate);
  for (i = 0; i < count; ++i) {
    printf(" %a", coordinates[i]);
  }
  printf(" %d\n", sign);
  if (sign != expected || sign_of(value) != expected) {
    printf("WRONG: the exact sign is %d; the sign-returning function returned %d and the "
           "value-returning one a double of sign %d\n",
           expected, sign, sign_of(value));
    ++failures;
  }
}

static void orient2d_case(double x, double y, int expected) {
  double p[6] = {1.0, 1.0, -1.0, -1.0, 0.0, 0.0};
  p[4] = x;
  p[5] = y;
  report("orient2d", p, 6, shewchuk_orient2d_sign(p, p + 2, p + 4), orient2d(p, p + 2, p + 4),
         expected);
}

static void orient3d_case(double z, int expected) {
  double p[12] = {1.0, 0.0, 1.0, 0.0, 1.0, 1.0, -1.0, -1.0, -2.0, 0.0, 0.0, 0.0};
  p[9] = pow2(-60);
  p[10] = pow2(-60);
  p[11] = z;
  report("orient3d", p, 12, shewchuk_orient3d_sign(p, p + 3, p + 6, p + 9),
         orient3d(p, p + 3, p + 6, p + 9), expected);
}

static void incircle_case(double x, double y, int expected) {
  double p[8] = {1.0, 0.0, 0.0, 1.0, -1.0, 0.0, 0.0, 0.0};
  p[6] = x;
  p[7] = y;
  report("incircle", p, 8, shewchuk_incircle_sign(p, p + 2, p + 4, p + 6),
         incircle(p, p + 2, p + 4, p + 6), expected);
}

static void insphere_case(double x, double y, double z, int expected) {
  double p[15] = {1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, -1.0, 0.0, 0.0, 0.0, 0.0, 0.0};
  p[12] = x;
  p[13] = y;
  p[14] = z;
  report("insphere", p, 15, shewchuk_insphere_sign(p, p + 3, p + 6, p + 9, p + 12),
         insphere(p, p + 3, p + 6, p + 9, p + 12), expected);
}

int main(void) {
  const double just_below_one = 1.0 - pow2(-53);
  int environment;

  exactinit();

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

  environment = shewchuk_fp_environment();
  printf("fp_environment %d\n", environment);
  if ((environment & ~bits_of_the_environment) != 0) {
    printf("WRONG: shewchuk_fp_environment() returned a bit that the header does not name\n");
    ++failures;
  }

  if (failures != 0) {
    printf("FAIL: %d checks of the installed library, from C, failed\n", failures);
    return 1;
  }
  printf("PASS: 12 calls of the installed library, from C, each in both forms, returned the "
         "exact sign\n");
  return 0;
}
