// The consumer's own code in the project of the test library.consumer_lto
// (CMakeLists.txt and Check.cmake in this directory): one function that
// calls the library. It is compiled as the consumer asks, for link-time
// optimization, and the test requires that it is: an object of the consumer
// that is not would mean that the request never reached the compiler, or
// that the test cannot tell such an object from another, and then it says
// nothing about the library's objects either.
#include "shewchuk/predicates.h"

double shewchuk_lto_consumer_own(const double* c) {
  return shewchuk_orient3d(c, c + 3, c + 6, c + 9);
}
