#include "kernel.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

#include "placement.h"

// Where a loop starts in its 256-byte block, in instructions (placement.h).
// Experiments move the loops with these; the check of the built harness
// (tools/check_loop_placement.py) says whether a place is a good one.
#ifndef SHEWCHUK_BENCH_THROUGHPUT_SLOT
#define SHEWCHUK_BENCH_THROUGHPUT_SLOT 0
#endif
#ifndef SHEWCHUK_BENCH_LATENCY_SLOT
#define SHEWCHUK_BENCH_LATENCY_SLOT 6
#endif

namespace shewchuk_bench {
namespace {

using shewchuk_test::Implementation;

// Asks for the cache line at `address`, which need not be readable.
inline void prefetch(std::uintptr_t address) {
#if defined(__GNUC__) || defined(__clang__)
  __builtin_prefetch(reinterpret_cast<const void*>(address));
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
  _mm_prefetch(reinterpret_cast<const char*>(address), _MM_HINT_T0);
#elif defined(_MSC_VER) && defined(_M_ARM64)
  __prefetch(reinterpret_cast<const void*>(address));
#else
  (void)address;
#endif
}

// Always zero, but the compiler cannot know: used to make an input address
// depend on the previous result without changing which input is read.
volatile std::uint64_t g_opaque_zero = 0;

inline long long sign_of(double x) { return (x > 0.0) - (x < 0.0); }

// One loop per predicate and mode, each a function of its own. `CALL` uses p,
// the first coordinate of the current case, and fn, the predicate.
//
// Where a loop lies and where the stack of its calls lies is fixed here, next
// to the loop (placement.h): the stack pointer of every call stands at one
// offset in its page, and the loop's first instruction SLOT instructions
// behind a 256-byte boundary. The variables a loop reads and writes are all
// declared in front of it and pass through SHEWCHUK_BENCH_LOOP_HEAD, and the
// loop counts down to zero: nothing is left for the compiler to compute
// between the boundary and the loop.
//
// The summing loop advances its pointer behind the call
// (SHEWCHUK_BENCH_BEHIND_THE_CALL, placement.h, which says what that is for:
// the loop then has eight instructions behind its call with GCC 16 and with
// the two clangs, where with seven some rows read one of several values,
// differently from process to process). Its four variables are declared
// through SHEWCHUK_BENCH_SUMMING_VARIABLE (placement.h): ordinary variables,
// whose registers the compiler chooses and the check of the built harness
// reads, unless a build asks for the sum next to the pointer.
//
// The latency loop reads the place of a case from a table (see kernel.h);
// that load is independent of the results and may run ahead, the loads of the
// coordinates may not. Because the processor cannot guess where the next case
// lies, it does not fetch it into the first-level cache either (the loop then
// measured 0.1 to 3 cycles per call of cache misses, more the larger the
// block). The loop therefore asks for the memory two blocks ahead itself:
// every cache line of it, at most 64 bytes apart.
#define SHEWCHUK_BENCH_LOOPS(name, num_coords, CALL)                                  \
  SHEWCHUK_BENCH_TIMED_LOOP long long throughput_##name(                             \
      const Implementation& impl, const double* cases, std::size_t count) {          \
    SHEWCHUK_BENCH_SUMMING_VARIABLE(decltype(impl.name), fn, PREDICATE, impl.name);   \
    SHEWCHUK_BENCH_SUMMING_VARIABLE(long long, checksum, SUM, 0);                     \
    if (count == 0) return 0;                                                         \
    SHEWCHUK_BENCH_SUMMING_VARIABLE(const double*, p, POINTER, cases);                \
    SHEWCHUK_BENCH_SUMMING_VARIABLE(std::size_t, left, COUNT, count);                 \
    SHEWCHUK_BENCH_PLACE_STACK();                                                     \
    SHEWCHUK_BENCH_LOOP_HEAD(SHEWCHUK_BENCH_THROUGHPUT_SLOT, "+r"(fn), "+r"(p),       \
                             "+r"(left), "+r"(checksum));                             \
    do {                                                                              \
      checksum += sign_of(CALL);                                                      \
      SHEWCHUK_BENCH_BEHIND_THE_CALL(p);                                              \
      p += (num_coords);                                                              \
    } while (--left != 0);                                                            \
    return checksum;                                                                  \
  }                                                                                   \
  SHEWCHUK_BENCH_TIMED_LOOP long long latency_##name(                                \
      const Implementation& impl, const double* cases, const std::uint32_t* places,  \
      std::size_t count) {                                                            \
    auto fn = impl.name;                                                              \
    std::uint64_t mask = g_opaque_zero;                                               \
    long long checksum = 0;                                                           \
    if (count == 0) return checksum;                                                  \
    std::size_t offset = 0;                                                           \
    std::uintptr_t ahead = reinterpret_cast<std::uintptr_t>(cases) +                  \
                           2 * LATENCY_BLOCK * (num_coords) * sizeof(double);         \
    SHEWCHUK_BENCH_PLACE_STACK();                                                     \
    SHEWCHUK_BENCH_LOOP_HEAD(SHEWCHUK_BENCH_LATENCY_SLOT, "+r"(fn), "+r"(cases),      \
                             "+r"(places), "+r"(count), "+r"(mask), "+r"(checksum),   \
                             "+r"(offset), "+r"(ahead));                              \
    do {                                                                              \
      prefetch(ahead);                                                                \
      if ((num_coords) * sizeof(double) > 64) prefetch(ahead + 64);                   \
      const double* p = cases + *places++ * std::size_t{num_coords} + offset;         \
      const double result = CALL;                                                     \
      std::uint64_t bits;                                                             \
      std::memcpy(&bits, &result, sizeof bits);                                       \
      offset = static_cast<std::size_t>(bits & mask);                                 \
      checksum += sign_of(result);                                                    \
      ahead += (num_coords) * sizeof(double);                                         \
    } while (--count != 0);                                                           \
    return checksum;                                                                  \
  }

SHEWCHUK_BENCH_LOOPS(orient2d, 6, fn(p, p + 2, p + 4))
SHEWCHUK_BENCH_LOOPS(orient3d, 12, fn(p, p + 3, p + 6, p + 9))
SHEWCHUK_BENCH_LOOPS(incircle, 8, fn(p, p + 2, p + 4, p + 6))
SHEWCHUK_BENCH_LOOPS(insphere, 15, fn(p, p + 3, p + 6, p + 9, p + 12))

}  // namespace

void draw_places(shewchuk_test::Rng& rng, std::uint32_t* places, std::size_t count) {
  for (std::size_t i = 0; i < count; i++) places[i] = static_cast<std::uint32_t>(i);
  for (std::size_t begin = 0; begin < count; begin += LATENCY_BLOCK) {
    const std::size_t end = std::min(count, begin + LATENCY_BLOCK);
    for (std::size_t i = end - 1; i > begin; i--) {
      std::swap(places[i], places[begin + rng.below(i - begin + 1)]);
    }
  }
}

void scatter_cases(double* cases, const std::uint32_t* places, std::size_t count, int num_coords) {
  const std::size_t width = static_cast<std::size_t>(num_coords);
  double block[LATENCY_BLOCK * shewchuk_test::MAX_COORDS];
  for (std::size_t begin = 0; begin < count; begin += LATENCY_BLOCK) {
    const std::size_t size = std::min(LATENCY_BLOCK, count - begin);
    std::memcpy(block, cases + begin * width, size * width * sizeof(double));
    for (std::size_t i = 0; i < size; i++) {
      std::memcpy(cases + places[begin + i] * width, block + i * width, width * sizeof(double));
    }
  }
}

long long run_kernel(const Implementation& implementation, shewchuk_test::Pred pred, Mode mode,
                     const double* cases, const std::uint32_t* places, std::size_t count) {
  const bool latency = mode == Mode::Latency;
  switch (pred) {
    case shewchuk_test::ORIENT2D:
      return latency ? latency_orient2d(implementation, cases, places, count)
                     : throughput_orient2d(implementation, cases, count);
    case shewchuk_test::ORIENT3D:
      return latency ? latency_orient3d(implementation, cases, places, count)
                     : throughput_orient3d(implementation, cases, count);
    case shewchuk_test::INCIRCLE:
      return latency ? latency_incircle(implementation, cases, places, count)
                     : throughput_incircle(implementation, cases, count);
    default:
      return latency ? latency_insphere(implementation, cases, places, count)
                     : throughput_insphere(implementation, cases, count);
  }
}

}  // namespace shewchuk_bench
