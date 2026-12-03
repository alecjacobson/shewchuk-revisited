/* The public interface of the library called from C, for the metamorphic
 * tests (test_metamorphic.cpp), which compare what a C caller gets with what
 * a C++ caller gets from the shewchuk:: functions on the same input:
 *   shewchuk_<name>()        the value-returning functions,
 *   shewchuk_<name>_sign()   the sign-returning functions,
 *   orient2d() ...           the 1996 names of shewchuk/predicates_1996.h.
 * `pred` is 0, 1, 2, 3 for orient2d, orient3d, incircle, insphere and `c` the
 * coordinates point after point (tests/predicate_ids.h). */
#include "shewchuk/predicates_1996.h"

double shewchuk_test_c_value(int pred, const double *c);
int shewchuk_test_c_sign(int pred, const double *c);
double shewchuk_test_c_value_1996(int pred, const double *c);
int shewchuk_test_c_sign_not_finite(void);

double shewchuk_test_c_value(int pred, const double *c) {
  switch (pred) {
    case 0: return shewchuk_orient2d(c, c + 2, c + 4);
    case 1: return shewchuk_orient3d(c, c + 3, c + 6, c + 9);
    case 2: return shewchuk_incircle(c, c + 2, c + 4, c + 6);
    default: return shewchuk_insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}

int shewchuk_test_c_sign(int pred, const double *c) {
  switch (pred) {
    case 0: return shewchuk_orient2d_sign(c, c + 2, c + 4);
    case 1: return shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9);
    case 2: return shewchuk_incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}

double shewchuk_test_c_value_1996(int pred, const double *c) {
  exactinit();
  switch (pred) {
    case 0: return orient2d(c, c + 2, c + 4);
    case 1: return orient3d(c, c + 3, c + 6, c + 9);
    case 2: return incircle(c, c + 2, c + 4, c + 6);
    default: return insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}

/* What a C caller sees as the value that is no sign. */
int shewchuk_test_c_sign_not_finite(void) { return SHEWCHUK_SIGN_NOT_FINITE; }
