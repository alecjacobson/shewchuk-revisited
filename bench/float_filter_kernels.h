// EXPERIMENT (issue 91): batch kernels of the filters of float_filter.h over
// structure-of-arrays input. Not part of the library.
//
// Layout. A batch of `count` calls of a predicate with NUM_COORDS[pred]
// coordinates per call (the flat order of tests/predicate_ids.h) is stored as
// NUM_COORDS[pred] columns of `stride` values each: coordinate k of call i is
// at soa[k * stride + i]. A kernel writes one verdict per call: +1 or -1, the
// certified sign of the determinant, or float_filter::CANNOT_TELL (0).
//
// Every kernel returns, call by call, the verdict of the scalar filter of
// float_filter.h (tests/test_float_filter.cpp compares them): on arm64 the
// loops are written with NEON intrinsics, one correctly rounded operation per
// lane and source line; elsewhere, and for the calls that do not fill a
// vector, they are the scalar filters.
#pragma once

#include <cstddef>

#include "float_filter.h"
#include "implementations.h"
#include "predicate_ids.h"

namespace shewchuk_bench {
namespace float_filter {

// "neon" or "scalar": how the loops of this build are written.
const char* batch_backend();

// The library's first filter in binary64 (float_filter.h, double_filter_of),
// two lanes at a time.
void batch_double(shewchuk_test::Pred pred, const double* soa, std::size_t stride,
                  std::size_t count, signed char* verdicts);

// Variant D: binary64 coordinates, the differences taken in binary64 and
// converted, four lanes at a time.
void batch_d(shewchuk_test::Pred pred, const double* soa, std::size_t stride, std::size_t count,
             signed char* verdicts);

// Variant C: binary32 coordinates (narrow_column()), four lanes at a time.
// alpha[i] is alpha_of_radius() of a bound on the magnitudes of the
// coordinates of call i: the same number for all calls on one point set.
void batch_c(shewchuk_test::Pred pred, const float* soa, std::size_t stride, const float* alpha,
             std::size_t count, signed char* verdicts);

// The second pass of a batch entry point: every call the filter could not
// certify (verdict CANNOT_TELL) is given to `predicates`, its binary64
// coordinates gathered from the columns. Returns the sum of the signs of all
// `count` calls: the certified ones as they are, the others as `predicates`
// returns them.
long long finish_with(const shewchuk_test::Implementation& predicates, shewchuk_test::Pred pred,
                      const double* soa, std::size_t stride, std::size_t count,
                      const signed char* verdicts);

// Variant C, the one-time step: out[i] = (float)(in[i] - origin) for one
// coordinate axis of a point set. Returns the largest |out[i]| (0 for an
// empty column).
float narrow_column(const double* in, std::size_t count, double origin, float* out);

}  // namespace float_filter
}  // namespace shewchuk_bench
