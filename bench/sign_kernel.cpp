#include "sign_kernel.h"

#include "placement.h"

// Where a loop starts in its 256-byte block, in instructions (placement.h).
#ifndef SHEWCHUK_BENCH_SUM_SLOT
#define SHEWCHUK_BENCH_SUM_SLOT 0
#endif
#ifndef SHEWCHUK_BENCH_BRANCH_SLOT
#define SHEWCHUK_BENCH_BRANCH_SLOT 6
#endif

namespace shewchuk_bench {
namespace {

using shewchuk_test::Implementation;

// The work of the branching caller. `RESULT` is what the predicate returned
// for call number i, a double or an int; the comparisons are with the zero
// of its type. Two different stores, on two paths: the branch stays a branch
// (checked in the object code of the three compilers of
// docs/benchmarking.md).
#define SHEWCHUK_BENCH_SORT_BY_SIGN(RESULT)                                           \
  if ((RESULT) > 0) {                                                                 \
    above[static_cast<std::size_t>(positive++) % BranchSides::RING] =                 \
        static_cast<std::uint32_t>(i);                                                \
  } else if ((RESULT) < 0) {                                                          \
    below[static_cast<std::size_t>(negative++) % BranchSides::RING] =                 \
        static_cast<std::uint32_t>(i);                                                \
  }

// Three loops per predicate, each a function of its own. `CALL` uses p, the
// first coordinate of the current case, and fn, the predicate. As in
// kernel.cpp, the place of every loop and of the stack of its calls is fixed
// next to the loop (placement.h), and the variables of a loop pass through
// SHEWCHUK_BENCH_LOOP_HEAD.
#define SHEWCHUK_BENCH_BRANCH_LOOP(name, RESULT_TYPE, CALL, num_coords)               \
  auto fn = impl.name;                                                                \
  long long positive = sides->positive, negative = sides->negative;                  \
  if (count != 0) {                                                                   \
    std::uint32_t* above = sides->above;                                              \
    std::uint32_t* below = sides->below;                                              \
    const double* p = cases;                                                          \
    std::size_t i = 0;                                                                \
    SHEWCHUK_BENCH_PLACE_STACK();                                                     \
    SHEWCHUK_BENCH_LOOP_HEAD(SHEWCHUK_BENCH_BRANCH_SLOT, "+r"(fn), "+r"(p), "+r"(i),  \
                             "+r"(count), "+r"(positive), "+r"(negative),             \
                             "+r"(above), "+r"(below));                               \
    do {                                                                              \
      const RESULT_TYPE result = CALL;                                                \
      SHEWCHUK_BENCH_SORT_BY_SIGN(result)                                             \
      p += (num_coords);                                                              \
    } while (++i != count);                                                           \
  }                                                                                   \
  const long long checksum = (positive - sides->positive) - (negative - sides->negative); \
  sides->positive = positive;                                                         \
  sides->negative = negative;                                                         \
  return checksum;

#define SHEWCHUK_BENCH_SIGN_LOOPS(name, num_coords, CALL)                             \
  SHEWCHUK_BENCH_TIMED_LOOP long long sign_sum_##name(                               \
      const SignImplementation& impl, const double* cases, std::size_t count) {      \
    auto fn = impl.name;                                                              \
    long long checksum = 0;                                                           \
    if (count == 0) return checksum;                                                  \
    const double* p = cases;                                                          \
    SHEWCHUK_BENCH_PLACE_STACK();                                                     \
    SHEWCHUK_BENCH_LOOP_HEAD(SHEWCHUK_BENCH_SUM_SLOT, "+r"(fn), "+r"(p), "+r"(count), \
                             "+r"(checksum));                                         \
    do {                                                                              \
      checksum += CALL;                                                               \
      p += (num_coords);                                                              \
    } while (--count != 0);                                                           \
    return checksum;                                                                  \
  }                                                                                   \
  SHEWCHUK_BENCH_TIMED_LOOP long long sign_branch_##name(                            \
      const SignImplementation& impl, const double* cases, std::size_t count,        \
      BranchSides* sides) {                                                           \
    SHEWCHUK_BENCH_BRANCH_LOOP(name, int, CALL, num_coords)                           \
  }                                                                                   \
  SHEWCHUK_BENCH_TIMED_LOOP long long value_branch_##name(                           \
      const Implementation& impl, const double* cases, std::size_t count,            \
      BranchSides* sides) {                                                           \
    SHEWCHUK_BENCH_BRANCH_LOOP(name, double, CALL, num_coords)                        \
  }

SHEWCHUK_BENCH_SIGN_LOOPS(orient2d, 6, fn(p, p + 2, p + 4))
SHEWCHUK_BENCH_SIGN_LOOPS(orient3d, 12, fn(p, p + 3, p + 6, p + 9))
SHEWCHUK_BENCH_SIGN_LOOPS(incircle, 8, fn(p, p + 2, p + 4, p + 6))
SHEWCHUK_BENCH_SIGN_LOOPS(insphere, 15, fn(p, p + 3, p + 6, p + 9, p + 12))

}  // namespace

long long run_sign_kernel(const SignImplementation& implementation, shewchuk_test::Pred pred,
                          Use use, const double* cases, std::size_t count, BranchSides* sides) {
  const bool branch = use == Use::Branch;
  switch (pred) {
    case shewchuk_test::ORIENT2D:
      return branch ? sign_branch_orient2d(implementation, cases, count, sides)
                    : sign_sum_orient2d(implementation, cases, count);
    case shewchuk_test::ORIENT3D:
      return branch ? sign_branch_orient3d(implementation, cases, count, sides)
                    : sign_sum_orient3d(implementation, cases, count);
    case shewchuk_test::INCIRCLE:
      return branch ? sign_branch_incircle(implementation, cases, count, sides)
                    : sign_sum_incircle(implementation, cases, count);
    default:
      return branch ? sign_branch_insphere(implementation, cases, count, sides)
                    : sign_sum_insphere(implementation, cases, count);
  }
}

long long run_branch_kernel(const Implementation& implementation, shewchuk_test::Pred pred,
                            const double* cases, std::size_t count, BranchSides* sides) {
  switch (pred) {
    case shewchuk_test::ORIENT2D: return value_branch_orient2d(implementation, cases, count, sides);
    case shewchuk_test::ORIENT3D: return value_branch_orient3d(implementation, cases, count, sides);
    case shewchuk_test::INCIRCLE: return value_branch_incircle(implementation, cases, count, sides);
    default: return value_branch_insphere(implementation, cases, count, sides);
  }
}

}  // namespace shewchuk_bench
