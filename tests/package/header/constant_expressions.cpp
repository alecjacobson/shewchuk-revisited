// A row of library.header_standards (../CheckHeader.cmake): the constants of
// the namespace where C++ asks for a constant expression, in every standard
// a caller can have. They are `constexpr int` in each of them: one inline
// variable in the program from C++17 on, a constant of the translation unit
// before. Both can be a case label, an array bound, a template argument and
// an enumerator, both have the type `const int`, and both have an address.
// The file includes both public headers and calls nothing of the second:
// a translation unit that includes a header and leaves its functions alone
// must be as silent as one that calls them.
#include <shewchuk/predicates.h>
#include <shewchuk/predicates_1996.h>

namespace {

// A template argument.
template <int value> struct twice {
  enum { is = 2 * value };
};

// An array bound.
struct bounds {
  char two[shewchuk::sign_not_finite];
  char eight[shewchuk::fp_unknown];
};

// An enumerator.
enum from_the_namespace {
  not_finite = shewchuk::sign_not_finite,
  rounding = shewchuk::fp_rounding_not_nearest,
  subnormals = shewchuk::fp_subnormals_are_zero,
  traps = shewchuk::fp_traps_enabled,
  unknown = shewchuk::fp_unknown
};

// The initializer of another constant.
constexpr int every_bit = shewchuk::fp_rounding_not_nearest | shewchuk::fp_subnormals_are_zero |
                          shewchuk::fp_traps_enabled | shewchuk::fp_unknown;

// The type, without a header of the standard library to ask it.
template <typename first, typename second> struct same_type {
  enum { is = 0 };
};
template <typename type> struct same_type<type, type> {
  enum { is = 1 };
};

}  // namespace

static_assert(shewchuk::sign_not_finite == SHEWCHUK_SIGN_NOT_FINITE, "the value of the macro");
static_assert(shewchuk::fp_rounding_not_nearest == SHEWCHUK_FP_ROUNDING_NOT_NEAREST,
              "the value of the macro");
static_assert(shewchuk::fp_subnormals_are_zero == SHEWCHUK_FP_SUBNORMALS_ARE_ZERO,
              "the value of the macro");
static_assert(shewchuk::fp_traps_enabled == SHEWCHUK_FP_TRAPS_ENABLED, "the value of the macro");
static_assert(shewchuk::fp_unknown == SHEWCHUK_FP_UNKNOWN, "the value of the macro");
static_assert(every_bit == 15, "the four bits of the environment");
static_assert(twice<shewchuk::fp_traps_enabled>::is == 8, "a template argument");
static_assert(sizeof(bounds) == 10, "two array bounds");
static_assert(not_finite == 2 && rounding == 1 && subnormals == 2 && traps == 4 && unknown == 8,
              "five enumerators");
static_assert(same_type<decltype(shewchuk::sign_not_finite), const int>::is == 1,
              "the constants are of type int");
static_assert(same_type<decltype(shewchuk::fp_unknown), const int>::is == 1,
              "the constants are of type int");

int shewchuk_header_row_case_labels(int value);
const int *shewchuk_header_row_address();

// Case labels. (The second switch: two of the constants have the value 2.)
int shewchuk_header_row_case_labels(int value) {
  switch (value) {
    case shewchuk::fp_subnormals_are_zero:
      return 5;
    default:
      break;
  }
  switch (value) {
    case shewchuk::sign_not_finite:
      return 1;
    case shewchuk::fp_rounding_not_nearest:
      return 2;
    case shewchuk::fp_traps_enabled:
      return 3;
    case shewchuk::fp_unknown:
      return 4;
    default:
      return 0;
  }
}

// An address: of the one object of the program from C++17 on, of this
// translation unit's own before.
const int *shewchuk_header_row_address() { return &shewchuk::sign_not_finite; }
