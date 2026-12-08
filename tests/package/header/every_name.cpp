// A row of library.header_standards (../CheckHeader.cmake): every name that
// the two public headers give a C++ caller, used once. Compiled, not linked
// and not run, in every C++ standard a caller can have, with the strictest
// warnings of the compiler as errors. It includes no header of the standard
// library, so that the only headers asked are the project's.
#include <shewchuk/predicates.h>
#include <shewchuk/predicates_1996.h>

int shewchuk_header_row_every_name(const double *a, const double *b, const double *c,
                                   const double *d, const double *e);

int shewchuk_header_row_every_name(const double *a, const double *b, const double *c,
                                   const double *d, const double *e) {
  int sum = 0;

  // The functions of the C interface.
  sum += shewchuk_orient2d(a, b, c) > 0.0 ? 1 : 0;
  sum += shewchuk_orient3d(a, b, c, d) > 0.0 ? 1 : 0;
  sum += shewchuk_incircle(a, b, c, d) > 0.0 ? 1 : 0;
  sum += shewchuk_insphere(a, b, c, d, e) > 0.0 ? 1 : 0;
  sum += shewchuk_orient2d_sign(a, b, c);
  sum += shewchuk_orient3d_sign(a, b, c, d);
  sum += shewchuk_incircle_sign(a, b, c, d);
  sum += shewchuk_insphere_sign(a, b, c, d, e);
  sum += shewchuk_fp_environment();

  // Its macros.
  sum += SHEWCHUK_SIGN_NOT_FINITE;
  sum += SHEWCHUK_FP_ROUNDING_NOT_NEAREST;
  sum += SHEWCHUK_FP_SUBNORMALS_ARE_ZERO;
  sum += SHEWCHUK_FP_TRAPS_ENABLED;
  sum += SHEWCHUK_FP_UNKNOWN;

  // The same in the namespace.
  sum += shewchuk::orient2d(a, b, c) > 0.0 ? 1 : 0;
  sum += shewchuk::orient3d(a, b, c, d) > 0.0 ? 1 : 0;
  sum += shewchuk::incircle(a, b, c, d) > 0.0 ? 1 : 0;
  sum += shewchuk::insphere(a, b, c, d, e) > 0.0 ? 1 : 0;
  sum += shewchuk::orient2d_sign(a, b, c);
  sum += shewchuk::orient3d_sign(a, b, c, d);
  sum += shewchuk::incircle_sign(a, b, c, d);
  sum += shewchuk::insphere_sign(a, b, c, d, e);
  sum += shewchuk::fp_environment();
  sum += shewchuk::sign_not_finite;
  sum += shewchuk::fp_rounding_not_nearest;
  sum += shewchuk::fp_subnormals_are_zero;
  sum += shewchuk::fp_traps_enabled;
  sum += shewchuk::fp_unknown;

  // The names of 1996.
  exactinit();
  sum += orient2d(a, b, c) > 0.0 ? 1 : 0;
  sum += orient3d(a, b, c, d) > 0.0 ? 1 : 0;
  sum += incircle(a, b, c, d) > 0.0 ? 1 : 0;
  sum += insphere(a, b, c, d, e) > 0.0 ? 1 : 0;
  return sum;
}
