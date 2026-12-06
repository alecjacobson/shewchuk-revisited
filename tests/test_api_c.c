/* The public headers are usable from C, including the opt-in 1996 names. */
#include "shewchuk/predicates_1996.h"

#include <stdio.h>

#include "fp_environment_target.h"

int main(void) {
  double a[2] = {0.0, 0.0}, b[2] = {1.0, 0.0}, c[2] = {0.0, 1.0}, d[2] = {0.25, 0.25};
  double p[3] = {0.0, 0.0, 0.0}, q[3] = {1.0, 0.0, 0.0}, r[3] = {0.0, 1.0, 0.0};
  double s[3] = {0.0, 0.0, -1.0}, t[3] = {0.25, 0.25, -0.25};
  volatile double zero = 0.0;
  int failures = 0;

  exactinit();
  failures += !(orient2d(a, b, c) > 0.0);
  failures += !(orient2d(a, c, b) < 0.0);
  failures += !(orient2d(a, b, a) == 0.0);
  failures += !(orient3d(p, q, r, s) > 0.0);
  failures += !(incircle(a, b, c, d) > 0.0);
  failures += !(insphere(p, q, r, s, t) > 0.0);
  failures += !(shewchuk_orient2d(a, b, c) == orient2d(a, b, c));
  failures += !(shewchuk_orient2d_sign(a, b, c) == 1);
  failures += !(shewchuk_orient2d_sign(a, c, b) == -1);
  failures += !(shewchuk_orient2d_sign(a, b, a) == 0);
  failures += !(shewchuk_orient3d_sign(p, q, r, s) == 1);
  failures += !(shewchuk_incircle_sign(a, b, c, d) == 1);
  failures += !(shewchuk_insphere_sign(p, q, r, s, t) == 1);
  a[0] = zero / zero; /* a NaN */
  failures += !(shewchuk_orient2d_sign(a, b, c) == SHEWCHUK_SIGN_NOT_FINITE);
  failures += !(SHEWCHUK_SIGN_NOT_FINITE != 0);
  /* Nothing has changed the floating-point environment of this thread. (0 is
   * returned where the library reads the control register: x86 with SSE2
   * arithmetic, arm64. On a target of its fallback code the function never
   * returns 0 and this check fails by construction, except on the targets
   * that the CI builds with the fallback, fp_environment_target.h: there the
   * function must say that it cannot tell, and nothing else.) */
#if SHEWCHUK_TEST_FP_ENVIRONMENT_IS_FALLBACK
  failures += !(shewchuk_fp_environment() == SHEWCHUK_FP_UNKNOWN);
#else
  failures += !(shewchuk_fp_environment() == 0);
#endif
  failures += !((SHEWCHUK_FP_ROUNDING_NOT_NEAREST | SHEWCHUK_FP_SUBNORMALS_ARE_ZERO |
                 SHEWCHUK_FP_TRAPS_ENABLED | SHEWCHUK_FP_UNKNOWN) == 15);

  if (failures) {
    printf("FAIL: public interface from C (%d failed checks)\n", failures);
    return 1;
  }
  printf("PASS: public interface from C\n");
  return 0;
}
