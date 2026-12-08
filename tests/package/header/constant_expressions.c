/* A row of library.header_standards (../CheckHeader.cmake): the constants of
 * the public header where C asks for a constant expression, in every C
 * standard a caller can have: the initializer of an enumerator, a case
 * label, an array bound, a condition of the preprocessor. The file includes
 * both public headers and calls nothing of the second: a translation unit
 * that includes a header and leaves its functions alone must be as silent
 * as one that calls them. */
#include <shewchuk/predicates.h>
#include <shewchuk/predicates_1996.h>

#if SHEWCHUK_SIGN_NOT_FINITE != 2 || SHEWCHUK_FP_ROUNDING_NOT_NEAREST != 1 || \
    SHEWCHUK_FP_SUBNORMALS_ARE_ZERO != 2 || SHEWCHUK_FP_TRAPS_ENABLED != 4 || \
    SHEWCHUK_FP_UNKNOWN != 8
#error "a constant of the public header has another value"
#endif

/* Initializers of enumerators. */
enum from_the_header {
  not_finite = SHEWCHUK_SIGN_NOT_FINITE,
  rounding = SHEWCHUK_FP_ROUNDING_NOT_NEAREST,
  subnormals = SHEWCHUK_FP_SUBNORMALS_ARE_ZERO,
  traps = SHEWCHUK_FP_TRAPS_ENABLED,
  unknown = SHEWCHUK_FP_UNKNOWN,
  every_bit = SHEWCHUK_FP_ROUNDING_NOT_NEAREST | SHEWCHUK_FP_SUBNORMALS_ARE_ZERO |
              SHEWCHUK_FP_TRAPS_ENABLED | SHEWCHUK_FP_UNKNOWN
};

/* Array bounds. The third has a negative size unless the four bits are 15. */
struct bounds {
  char two[SHEWCHUK_SIGN_NOT_FINITE];
  char eight[SHEWCHUK_FP_UNKNOWN];
  char the_four_bits_are_fifteen[every_bit == 15 ? 6 : -1];
};

int shewchuk_header_row_case_labels(int value);

/* Case labels. (The second switch: two of the constants have the value 2.) */
int shewchuk_header_row_case_labels(int value) {
  switch (value) {
    case SHEWCHUK_FP_SUBNORMALS_ARE_ZERO:
      return subnormals + (int)sizeof(struct bounds);
    default:
      break;
  }
  switch (value) {
    case SHEWCHUK_SIGN_NOT_FINITE:
      return not_finite;
    case SHEWCHUK_FP_ROUNDING_NOT_NEAREST:
      return rounding;
    case SHEWCHUK_FP_TRAPS_ENABLED:
      return traps;
    case SHEWCHUK_FP_UNKNOWN:
      return unknown;
    default:
      return 0;
  }
}
