#include "sign_delaunay.h"

#include "delaunay_impl.h"

namespace shewchuk_test {

template class Delaunay<2, shewchuk_bench::SignImplementation>;
template class Delaunay<3, shewchuk_bench::SignImplementation>;

}  // namespace shewchuk_test
