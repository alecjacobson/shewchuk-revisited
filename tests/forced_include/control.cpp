// The control of library.forced_include (cmake/CheckForcedInclude.cmake):
// code without the lines of src/pragma_state.h, compiled with the command
// line of the library and with the same file included in front of it. Its
// object must change with that file. A row whose pragma did not change this
// object shows nothing about the library: the pragma did not reach the
// compiler, or it does nothing for this target with these flags.
//
// One function for each thing that a pragma of the rows changes:
//
//   contraction           the product and the sum of the first function
//                         become one fused multiply-add;
//   reassociation, and    (a + b) - a becomes b;
//   the unsafe math
//   optimizations
//   reassociation alone   (a * 3.0) * 5.0 becomes a * 15.0. With a clang,
//                         "#pragma clang fp reassociate(on)" gives nothing
//                         else, and the difference above is left as it is
//                         where the sign of a zero still counts;
//   no signed zeros       a + 0.0 becomes a;
//   no NaN                a != a becomes false;
//   another direction     the quotient of the constants is rounded by the
//   of rounding           compiler, in that direction;
//   another optimization  every function is other code.
//   level, another
//   target
//
// And one function for the row whose file has no pragma and defines
// SHEWCHUK_PRAGMA_STATE_AS_FOUND, the macro that leaves the lines of
// src/pragma_state.h out: it is there only behind that macro, so that the
// object changes where the file was read.
//
// It includes nothing.
double shewchuk_forced_include_control_muladd(double a, double b, double c) { return a * b + c; }
double shewchuk_forced_include_control_reassociate(double a, double b) { return (a + b) - a; }
double shewchuk_forced_include_control_reassociate_alone(double a) { return (a * 3.0) * 5.0; }
double shewchuk_forced_include_control_signed_zero(double a) { return a + 0.0; }
int shewchuk_forced_include_control_nan(double a) { return a != a; }
double shewchuk_forced_include_control_rounding() { return 1.0 / 3.0; }
#if defined(SHEWCHUK_PRAGMA_STATE_AS_FOUND)
int shewchuk_forced_include_control_lines_left_out() { return 1; }
#endif
