// EXPERIMENT (issue 91): see float_filter_kernels.h.
#include "float_filter_kernels.h"

#include <cfloat>
#include <cstdint>
#include <cstring>

#if defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)) && \
    !defined(SHEWCHUK_FLOAT_FILTER_NO_SIMD)
#include <arm_neon.h>
#define SHEWCHUK_FLOAT_FILTER_NEON 1
#endif

namespace shewchuk_bench {
namespace float_filter {

using shewchuk_test::DIMENSION;
using shewchuk_test::NUM_COORDS;
using shewchuk_test::NUM_POINTS;
using shewchuk_test::Pred;

namespace {

// The calls from `first` on, one at a time, with the scalar filters.
template <class T>
void gather(Pred pred, const T* soa, std::size_t stride, std::size_t i, T* coords) {
  for (int k = 0; k < NUM_COORDS[pred]; k++) coords[k] = soa[static_cast<std::size_t>(k) * stride + i];
}
void scalar_double(Pred pred, const double* soa, std::size_t stride, std::size_t first,
                   std::size_t count, signed char* verdicts) {
  double coords[shewchuk_test::MAX_COORDS];
  for (std::size_t i = first; i < count; i++) {
    gather(pred, soa, stride, i, coords);
    verdicts[i] = static_cast<signed char>(filter_double(pred, coords).verdict);
  }
}
void scalar_d(Pred pred, const double* soa, std::size_t stride, std::size_t first,
              std::size_t count, signed char* verdicts) {
  double coords[shewchuk_test::MAX_COORDS];
  for (std::size_t i = first; i < count; i++) {
    gather(pred, soa, stride, i, coords);
    verdicts[i] = static_cast<signed char>(filter_d(pred, coords).verdict);
  }
}
void scalar_c(Pred pred, const float* soa, std::size_t stride, const float* alpha,
              std::size_t first, std::size_t count, signed char* verdicts) {
  float coords[shewchuk_test::MAX_COORDS];
  for (std::size_t i = first; i < count; i++) {
    gather(pred, soa, stride, i, coords);
    verdicts[i] = static_cast<signed char>(filter_c(pred, coords, alpha[i]).verdict);
  }
}
float scalar_narrow(const double* in, std::size_t first, std::size_t count, double origin,
                    float* out, float largest) {
  for (std::size_t i = first; i < count; i++) {
    out[i] = narrow_coordinate(in[i], origin);
    largest = lane_max(largest, lane_abs(out[i]));
  }
  return largest;
}

#ifdef SHEWCHUK_FLOAT_FILTER_NEON

// Four binary32 lanes and two binary64 lanes, with the operations the
// templates of float_filter.h use. Each is one NEON instruction that rounds
// every lane as the scalar operation does. (lane_max of a NaN and a number
// is a NaN here and may be the number in the scalar code; a NaN among the
// differences makes the determinant a NaN either way, and the verdict
// CANNOT_TELL.)
struct F32x4 {
  float32x4_t v;
  F32x4() = default;
  explicit F32x4(float32x4_t x) : v(x) {}
  explicit F32x4(float x) : v(vdupq_n_f32(x)) {}
};
inline F32x4 operator+(F32x4 a, F32x4 b) { return F32x4(vaddq_f32(a.v, b.v)); }
inline F32x4 operator-(F32x4 a, F32x4 b) { return F32x4(vsubq_f32(a.v, b.v)); }
inline F32x4 operator*(F32x4 a, F32x4 b) { return F32x4(vmulq_f32(a.v, b.v)); }
inline F32x4 lane_abs(F32x4 x) { return F32x4(vabsq_f32(x.v)); }
inline F32x4 lane_max(F32x4 a, F32x4 b) { return F32x4(vmaxq_f32(a.v, b.v)); }

struct F64x2 {
  float64x2_t v;
  F64x2() = default;
  explicit F64x2(float64x2_t x) : v(x) {}
  explicit F64x2(double x) : v(vdupq_n_f64(x)) {}
};
inline F64x2 operator+(F64x2 a, F64x2 b) { return F64x2(vaddq_f64(a.v, b.v)); }
inline F64x2 operator-(F64x2 a, F64x2 b) { return F64x2(vsubq_f64(a.v, b.v)); }
inline F64x2 operator*(F64x2 a, F64x2 b) { return F64x2(vmulq_f64(a.v, b.v)); }
inline F64x2 lane_abs(F64x2 x) { return F64x2(vabsq_f64(x.v)); }
inline F64x2 lane_max(F64x2 a, F64x2 b) { return F64x2(vmaxq_f64(a.v, b.v)); }

// Two binary64 lanes converted to binary32 (round to nearest, as the scalar
// conversion), twice: four lanes.
inline F32x4 narrow(F64x2 low, F64x2 high) {
  return F32x4(vcombine_f32(vcvt_f32_f64(low.v), vcvt_f32_f64(high.v)));
}

// Four verdicts as four bytes.
inline void store(int32x4_t verdict, signed char* out) {
  const int16x4_t narrow16 = vmovn_s32(verdict);
  const int8x8_t narrow8 = vmovn_s16(vcombine_s16(narrow16, narrow16));
  const std::uint32_t word = vget_lane_u32(vreinterpret_u32_s8(narrow8), 0);
  std::memcpy(out, &word, sizeof word);
}

// verdict_of() on four lanes.
inline int32x4_t verdicts_of(const Filtered<F32x4>& f) {
  const float32x4_t magnitude = vabsq_f32(f.det.v);
  const uint32x4_t certified = vandq_u32(vcgtq_f32(magnitude, f.errbound.v),
                                         vcleq_f32(magnitude, vdupq_n_f32(FLT_MAX)));
  const int32x4_t sign =
      vbslq_s32(vcgtq_f32(f.det.v, vdupq_n_f32(0.0f)), vdupq_n_s32(1), vdupq_n_s32(-1));
  return vandq_s32(sign, vreinterpretq_s32_u32(certified));
}

// double_verdict_of() on two lanes.
template <Pred P>
inline int32x2_t double_verdicts_of(const DoubleFiltered<F64x2>& f) {
  const float64x2_t magnitude = vabsq_f64(f.det.v);
  uint64x2_t certified =
      P == shewchuk_test::ORIENT2D
          ? vandq_u64(vcgeq_f64(magnitude, f.errbound.v),
                      vcltq_f64(f.errbound.v, vdupq_n_f64(DOUBLE_ORIENT2D_CEILING)))
          : vcgtq_f64(magnitude, f.errbound.v);
  certified = vandq_u64(certified, vcleq_f64(magnitude, vdupq_n_f64(DBL_MAX)));
  certified = vandq_u64(certified, vcgeq_f64(f.errbound.v, f.floor.v));
  const int64x2_t sign =
      vbslq_s64(vcgtq_f64(f.det.v, vdupq_n_f64(0.0)), vdupq_n_s64(1), vdupq_n_s64(-1));
  return vmovn_s64(vandq_s64(sign, vreinterpretq_s64_u64(certified)));
}

// The differences of the two calls at `i` (binary64): every point minus the
// last one.
template <Pred P>
inline void double_differences(const double* soa, std::size_t stride, std::size_t i, F64x2* t) {
  const int dimension = DIMENSION[P], others = NUM_POINTS[P] - 1;
  F64x2 last[3];
  for (int axis = 0; axis < dimension; axis++) {
    last[axis] =
        F64x2(vld1q_f64(soa + static_cast<std::size_t>(others * dimension + axis) * stride + i));
  }
  for (int j = 0; j < others * dimension; j++) {
    t[j] = F64x2(vld1q_f64(soa + static_cast<std::size_t>(j) * stride + i)) - last[j % dimension];
  }
}

template <Pred P>
void neon_double(const double* soa, std::size_t stride, std::size_t count, signed char* verdicts) {
  std::size_t i = 0;
  for (; i + 4 <= count; i += 4) {
    F64x2 low[12], high[12];
    double_differences<P>(soa, stride, i, low);
    double_differences<P>(soa, stride, i + 2, high);
    const int32x2_t first = double_verdicts_of<P>(double_filter_of<F64x2>(P, low));
    const int32x2_t second = double_verdicts_of<P>(double_filter_of<F64x2>(P, high));
    store(vcombine_s32(first, second), verdicts + i);
  }
  scalar_double(P, soa, stride, i, count, verdicts);
}

template <Pred P>
void neon_d(const double* soa, std::size_t stride, std::size_t count, signed char* verdicts) {
  const Constants& k = constants_of(P);
  const F32x4 alpha(ALPHA_DIFFERENCES);
  std::size_t i = 0;
  for (; i + 4 <= count; i += 4) {
    F64x2 low[12], high[12];
    double_differences<P>(soa, stride, i, low);
    double_differences<P>(soa, stride, i + 2, high);
    F32x4 t[12];
    for (int j = 0; j < NUM_DIFFERENCES[P]; j++) t[j] = narrow(low[j], high[j]);
    store(verdicts_of(float_filter_of<F32x4>(P, k, t, alpha)), verdicts + i);
  }
  scalar_d(P, soa, stride, i, count, verdicts);
}

template <Pred P>
void neon_c(const float* soa, std::size_t stride, const float* alpha, std::size_t count,
            signed char* verdicts) {
  const Constants& k = constants_of(P);
  const int dimension = DIMENSION[P], others = NUM_POINTS[P] - 1;
  std::size_t i = 0;
  for (; i + 4 <= count; i += 4) {
    F32x4 last[3];
    for (int axis = 0; axis < dimension; axis++) {
      last[axis] =
          F32x4(vld1q_f32(soa + static_cast<std::size_t>(others * dimension + axis) * stride + i));
    }
    F32x4 t[12];
    for (int j = 0; j < others * dimension; j++) {
      t[j] = F32x4(vld1q_f32(soa + static_cast<std::size_t>(j) * stride + i)) - last[j % dimension];
    }
    store(verdicts_of(float_filter_of<F32x4>(P, k, t, F32x4(vld1q_f32(alpha + i)))), verdicts + i);
  }
  scalar_c(P, soa, stride, alpha, i, count, verdicts);
}

float neon_narrow(const double* in, std::size_t count, double origin, float* out) {
  const float64x2_t center = vdupq_n_f64(origin);
  float32x4_t largest = vdupq_n_f32(0.0f);
  std::size_t i = 0;
  for (; i + 4 <= count; i += 4) {
    const float32x4_t narrowed =
        vcombine_f32(vcvt_f32_f64(vsubq_f64(vld1q_f64(in + i), center)),
                     vcvt_f32_f64(vsubq_f64(vld1q_f64(in + i + 2), center)));
    vst1q_f32(out + i, narrowed);
    largest = vmaxq_f32(largest, vabsq_f32(narrowed));
  }
  return scalar_narrow(in, i, count, origin, out, vmaxvq_f32(largest));
}

#endif  // SHEWCHUK_FLOAT_FILTER_NEON

}  // namespace

const char* batch_backend() {
#ifdef SHEWCHUK_FLOAT_FILTER_NEON
  return "neon";
#else
  return "scalar";
#endif
}

void batch_double(Pred pred, const double* soa, std::size_t stride, std::size_t count,
                  signed char* verdicts) {
#ifdef SHEWCHUK_FLOAT_FILTER_NEON
  switch (pred) {
    case shewchuk_test::ORIENT2D: return neon_double<shewchuk_test::ORIENT2D>(soa, stride, count, verdicts);
    case shewchuk_test::ORIENT3D: return neon_double<shewchuk_test::ORIENT3D>(soa, stride, count, verdicts);
    case shewchuk_test::INCIRCLE: return neon_double<shewchuk_test::INCIRCLE>(soa, stride, count, verdicts);
    default: return neon_double<shewchuk_test::INSPHERE>(soa, stride, count, verdicts);
  }
#else
  scalar_double(pred, soa, stride, 0, count, verdicts);
#endif
}

void batch_d(Pred pred, const double* soa, std::size_t stride, std::size_t count,
             signed char* verdicts) {
#ifdef SHEWCHUK_FLOAT_FILTER_NEON
  switch (pred) {
    case shewchuk_test::ORIENT2D: return neon_d<shewchuk_test::ORIENT2D>(soa, stride, count, verdicts);
    case shewchuk_test::ORIENT3D: return neon_d<shewchuk_test::ORIENT3D>(soa, stride, count, verdicts);
    case shewchuk_test::INCIRCLE: return neon_d<shewchuk_test::INCIRCLE>(soa, stride, count, verdicts);
    default: return neon_d<shewchuk_test::INSPHERE>(soa, stride, count, verdicts);
  }
#else
  scalar_d(pred, soa, stride, 0, count, verdicts);
#endif
}

void batch_c(Pred pred, const float* soa, std::size_t stride, const float* alpha,
             std::size_t count, signed char* verdicts) {
#ifdef SHEWCHUK_FLOAT_FILTER_NEON
  switch (pred) {
    case shewchuk_test::ORIENT2D: return neon_c<shewchuk_test::ORIENT2D>(soa, stride, alpha, count, verdicts);
    case shewchuk_test::ORIENT3D: return neon_c<shewchuk_test::ORIENT3D>(soa, stride, alpha, count, verdicts);
    case shewchuk_test::INCIRCLE: return neon_c<shewchuk_test::INCIRCLE>(soa, stride, alpha, count, verdicts);
    default: return neon_c<shewchuk_test::INSPHERE>(soa, stride, alpha, count, verdicts);
  }
#else
  scalar_c(pred, soa, stride, alpha, 0, count, verdicts);
#endif
}

long long finish_with(const shewchuk_test::Implementation& predicates, Pred pred,
                      const double* soa, std::size_t stride, std::size_t count,
                      const signed char* verdicts) {
  long long checksum = 0;
  double coords[shewchuk_test::MAX_COORDS];
  for (std::size_t i = 0; i < count; i++) {
    if (verdicts[i] != CANNOT_TELL) {
      checksum += verdicts[i];
      continue;
    }
    gather(pred, soa, stride, i, coords);
    checksum += shewchuk_test::sign_of(predicates.call(pred, coords));
  }
  return checksum;
}

float narrow_column(const double* in, std::size_t count, double origin, float* out) {
#ifdef SHEWCHUK_FLOAT_FILTER_NEON
  return neon_narrow(in, count, origin, out);
#else
  return scalar_narrow(in, 0, count, origin, out, 0.0f);
#endif
}

}  // namespace float_filter
}  // namespace shewchuk_bench
