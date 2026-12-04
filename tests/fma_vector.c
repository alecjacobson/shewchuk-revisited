/* Negative control for the instruction half of cmake/CheckNoFma.cmake: an
 * object whose only floating-point instructions are fused multiply-adds in
 * their vector forms, six of them, one per function (tests/CMakeLists.txt
 * passes that number to the check). The library computes stages B and C of
 * orient2d on two-lane vectors, so a build that contracted that code would
 * contain these forms, and disassemblers do not all write them the way they
 * write the scalar ones: for a Mach-O object the arrangement is part of the
 * mnemonic (fmla.2d, fmls.d). The object is never linked and never run. */

#if defined(__aarch64__) || defined(_M_ARM64)

#include <arm_neon.h>

/* fmla, fmls: two lanes. */
float64x2_t shewchuk_test_vector_fma_1(float64x2_t a, float64x2_t b, float64x2_t c) {
  return vfmaq_f64(c, a, b);
}
float64x2_t shewchuk_test_vector_fma_2(float64x2_t a, float64x2_t b, float64x2_t c) {
  return vfmsq_f64(c, a, b);
}
/* fmla, fmls by element: two lanes times one lane of a vector. */
float64x2_t shewchuk_test_vector_fma_3(float64x2_t a, float64x2_t b, float64x2_t c) {
  return vfmaq_laneq_f64(c, a, b, 1);
}
float64x2_t shewchuk_test_vector_fma_4(float64x2_t a, float64x2_t b, float64x2_t c) {
  return vfmsq_laneq_f64(c, a, b, 1);
}
/* fmla, fmls, scalar by element: a double times one lane of a vector. */
double shewchuk_test_vector_fma_5(double a, double b, float64x2_t c) {
  return vfmad_laneq_f64(a, b, c, 1);
}
double shewchuk_test_vector_fma_6(double a, double b, float64x2_t c) {
  return vfmsd_laneq_f64(a, b, c, 1);
}

#elif defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)

#include <immintrin.h>

/* GCC and clang need the instruction set for the intrinsics, whatever the
 * build targets; MSVC accepts them as they are. */
#if defined(__GNUC__) || defined(__clang__)
#define SHEWCHUK_TEST_FMA_TARGET __attribute__((target("avx,fma")))
#else
#define SHEWCHUK_TEST_FMA_TARGET
#endif

/* vfmadd..pd, vfmsub..pd, vfnmadd..pd, vfnmsub..pd: two lanes. */
SHEWCHUK_TEST_FMA_TARGET __m128d shewchuk_test_vector_fma_1(__m128d a, __m128d b, __m128d c) {
  return _mm_fmadd_pd(a, b, c);
}
SHEWCHUK_TEST_FMA_TARGET __m128d shewchuk_test_vector_fma_2(__m128d a, __m128d b, __m128d c) {
  return _mm_fmsub_pd(a, b, c);
}
SHEWCHUK_TEST_FMA_TARGET __m128d shewchuk_test_vector_fma_3(__m128d a, __m128d b, __m128d c) {
  return _mm_fnmadd_pd(a, b, c);
}
SHEWCHUK_TEST_FMA_TARGET __m128d shewchuk_test_vector_fma_4(__m128d a, __m128d b, __m128d c) {
  return _mm_fnmsub_pd(a, b, c);
}
/* The same on four lanes. */
SHEWCHUK_TEST_FMA_TARGET __m256d shewchuk_test_vector_fma_5(__m256d a, __m256d b, __m256d c) {
  return _mm256_fmadd_pd(a, b, c);
}
SHEWCHUK_TEST_FMA_TARGET __m256d shewchuk_test_vector_fma_6(__m256d a, __m256d b, __m256d c) {
  return _mm256_fmsub_pd(a, b, c);
}

#else

/* No vector fused multiply-add is written for this target: the check that
 * reads this object has no patterns for it, or (32-bit Arm, s390x) is not
 * asked to count vector forms, and reports itself as skipped. */
typedef int shewchuk_test_vector_fma_unavailable;

#endif
