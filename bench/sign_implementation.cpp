// The implementation `library_sign`: the sign-returning interface of the
// library, shewchuk_<name>_sign(), as the harness measures it (sign_kernel.h).
//
// In its own translation unit, like every implementation: the timed loops
// reach the functions through pointers they are handed at run time.
#include "shewchuk/predicates.h"
#include "sign_kernel.h"

namespace shewchuk_bench {
namespace {

// The entry of the implementation table needs functions that return a
// double. These return the sign as one. They are there so that the entry is
// complete (the harness reads its name and description, and a driver that
// knows nothing of the sign interface would get right signs from it); the
// timed loops call the functions of library_sign_implementation() instead.
double as_value_orient2d(const double* a, const double* b, const double* c) {
  return shewchuk_orient2d_sign(a, b, c);
}
double as_value_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return shewchuk_orient3d_sign(a, b, c, d);
}
double as_value_incircle(const double* a, const double* b, const double* c, const double* d) {
  return shewchuk_incircle_sign(a, b, c, d);
}
double as_value_insphere(const double* a, const double* b, const double* c, const double* d,
                         const double* e) {
  return shewchuk_insphere_sign(a, b, c, d, e);
}
const char* always_available() { return nullptr; }

const char* const NAME = "library_sign";
const char* const DESCRIPTION =
    "the library's sign-returning interface, shewchuk_<name>_sign(): the sign as an int "
    "(benchmark only; see --use)";

}  // namespace

const SignImplementation& library_sign_implementation() {
  static const SignImplementation implementation = {
      NAME, DESCRIPTION, shewchuk_orient2d_sign, shewchuk_orient3d_sign, shewchuk_incircle_sign,
      shewchuk_insphere_sign};
  return implementation;
}

const shewchuk_test::Implementation& library_sign_entry() {
  static const shewchuk_test::Implementation implementation = {
      NAME, DESCRIPTION, as_value_orient2d, as_value_orient3d, as_value_incircle,
      as_value_insphere, always_available};
  return implementation;
}

}  // namespace shewchuk_bench
