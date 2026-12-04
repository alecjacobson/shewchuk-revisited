// The Delaunay triangulators of tests/delaunay.h with the sign-returning form
// of the predicates: every predicate call of the triangulation is a call of
// shewchuk_<name>_sign() (or of another SignImplementation), and the
// triangulator compares the returned int with zero where it compares a
// double with zero otherwise. For finite points both build the same
// triangulation.
//
// The member functions are instantiated in sign_delaunay.cpp, a translation
// unit of its own: the object code of the triangulators that the tests and
// the standard benchmark use (tests/delaunay.cpp) is what it is without this.
#pragma once

#include "delaunay.h"
#include "sign_kernel.h"

namespace shewchuk_test {

extern template class Delaunay<2, shewchuk_bench::SignImplementation>;
extern template class Delaunay<3, shewchuk_bench::SignImplementation>;

}  // namespace shewchuk_test

namespace shewchuk_bench {

using SignDelaunay2D = shewchuk_test::Delaunay<2, SignImplementation>;
using SignDelaunay3D = shewchuk_test::Delaunay<3, SignImplementation>;

}  // namespace shewchuk_bench
