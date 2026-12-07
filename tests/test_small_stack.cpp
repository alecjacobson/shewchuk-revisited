// The deepest calls of the shipped library on a thread with a small stack.
//
//   test_small_stack BYTES tight|loose
//
// The library allocates nothing on the heap: the expansions of the stages of
// 1996 and the integers of the wide tier are local arrays, so what a call
// costs in memory is stack. While orient3d, incircle and insphere had the
// stage D of 1996, the largest frame of the library was 214 KB and the
// deepest chain of frames below shewchuk_insphere() 233 KB: a call from a
// thread with a stack of 128 KB, which is what some C libraries give a
// thread, ran off its end. Since the wide tier of the integer stage stands
// in the place of that stage, the largest frame is 33 KB (insphereadapt()).
// library.budgets holds every frame and every chain to what
// tools/budgets.json records, by reading the assembly. This test runs the
// calls.
//
// THE SIZE. BYTES is what tests/CMakeLists.txt hands over:
//   tight   96 KiB (98,304 bytes), in an optimized build without sanitizers
//           for a target whose frames tools/budgets.json records. The
//           largest recorded chain below an exported function is 55,236
//           bytes (shewchuk_insphere_sign(), clang 21 for 32-bit x86, 48
//           bytes more than below shewchuk_insphere(); 47,200 to 54,672 in
//           the other configurations), counted as if every frame of the
//           call graph stayed on the stack. The thread gets 1.78 times
//           that. The difference, 43 KB, is the stated margin: for what
//           stands above the predicate on the thread (its start routine,
//           the function of this test, and where the C library keeps the
//           thread's own data on its stack), for what the dynamic loader
//           needs to bind a function at its first call, and for a compiler
//           whose frames are 2% larger than the recorded ones, which is what
//           the budget gate lets through. It is below the 128 KB named
//           above, and far below the 233 KB that the library needed;
//   loose   512 KiB, everywhere else: an unoptimized build (whose chain
//           through insphereadapt() and the wide tier is about 120 KB), a
//           build with sanitizers or coverage counters, a target whose
//           frames are not recorded. There the test shows that the calls
//           run on a thread of that size, and says that the size is not the
//           tight one.
//
// THE CALLS, each made with the value-returning and with the sign-returning
// function, on the thread, and required to return the oracle's sign:
//   * inside the floating-point domain, at its widest width: for orient3d,
//     incircle and insphere a case that passes stages B and C and ends in
//     the wide tier of the integer stage (8, 7 and 7 limbs per coordinate
//     difference), which is the deepest route of the library: the arrays of
//     the stages of 1996 first, then those of the wide tier; for orient2d a
//     case that ends in its stage D. They are drawn from the edge family of
//     test_input_domain.cpp;
//   * outside it, a case 2098 bits wide, the widest that doubles can be,
//     which the wide tier decides with all of its 33 limbs.
// The test-only build says, on the main thread, that each case takes that
// route; the calls on the small stack are of the shipped library.
//
// WHAT IS MEASURED. Where the platform lets a thread run on memory that the
// program hands it (POSIX), the calls are first made on a thread whose stack
// is BYTES at the top of a larger block, the rest of it filled with a
// pattern: the lowest byte that was written says how much stack the calls
// used, and if that is more than BYTES the test fails with the number
// instead of running off a stack. Then the calls are made on a thread whose
// stack the system allocates, with BYTES (and its guard page). On Windows
// only the second: the test cannot measure there, and the system rounds the
// size up to a multiple of 64 KiB (96 KiB become 128 KiB).
//
// THE SMALLEST STACK OF THE PLATFORM. A C library has a smallest size for
// the stack of a thread and refuses a smaller one: with glibc
// pthread_attr_setstacksize() returns EINVAL below PTHREAD_STACK_MIN, which
// is 16 KiB for x86 and 128 KiB for arm64. So on Linux for arm64 no thread
// can have 96 KiB. (The first version of this test asked for them there,
// was refused, and reported itself as skipped on both arm64 legs of the CI,
// which nothing said.) The thread that the system allocates therefore gets
// BYTES or the smallest size of the platform, whichever is more
// (stack_for_thread(), below), and the test prints both. The measured half
// is not affected: its block is the program's own, and what the calls use is
// compared with BYTES on every platform that can measure. A run with the
// tight size counts as one on a small stack only up to 128 KiB, the size
// named at the top and what Windows makes of 96 KiB: where the smallest
// stack of a thread is more than that, the test reports itself as skipped.
//
// SKIPPED (exit status 77), each with a message: where the test knows no way
// to set a thread's stack size; where the platform refuses the size or the
// thread; and, with the tight size, where the smallest stack of a thread is
// above 128 KiB.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "shewchuk/predicates.h"

#include "check.h"
#include "generators.h"
#include "hooked_filters.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

#if defined(_WIN32)
#define SHEWCHUK_SMALL_STACK_WINDOWS 1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__unix__) || defined(__APPLE__) || defined(__EMSCRIPTEN__)
#define SHEWCHUK_SMALL_STACK_POSIX 1
#include <limits.h>
#include <pthread.h>
#include <unistd.h>
#endif

using namespace shewchuk_test;

namespace {

struct Call {
  Pred pred;
  const char* what;
  double coords[MAX_COORDS];
  int exact;         // the oracle's sign
  double value = 0;  // what the calls on the small stack returned
  int sign = 0;
};

// What the thread runs: every call, in both forms.
struct Work {
  std::vector<Call>* calls;
};
void run_calls(Work* work) {
  for (Call& call : *work->calls) {
    const double* c = call.coords;
    switch (call.pred) {
      case ORIENT2D:
        call.value = shewchuk_orient2d(c, c + 2, c + 4);
        call.sign = shewchuk_orient2d_sign(c, c + 2, c + 4);
        break;
      case ORIENT3D:
        call.value = shewchuk_orient3d(c, c + 3, c + 6, c + 9);
        call.sign = shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9);
        break;
      case INCIRCLE:
        call.value = shewchuk_incircle(c, c + 2, c + 4, c + 6);
        call.sign = shewchuk_incircle_sign(c, c + 2, c + 4, c + 6);
        break;
      default:
        call.value = shewchuk_insphere(c, c + 3, c + 6, c + 9, c + 12);
        call.sign = shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
        break;
    }
  }
}

// The size to ask for, for a thread that is to have `bytes` of stack on a
// platform whose smallest stack for a thread is `smallest` bytes (0: the
// platform does not say) and whose pages have `page` bytes (0: unknown):
// `bytes`, or the smallest size if that is more, as a whole number of pages
// (which some systems require of the size).
long stack_for_thread(long bytes, long smallest, long page) {
  if (smallest <= bytes) return bytes;
  if (page <= 0) return smallest;
  return (smallest + page - 1) / page * page;
}
// The largest stack that a run with the tight size may give its thread.
const long TIGHT_LIMIT = 131072;

#if defined(SHEWCHUK_SMALL_STACK_POSIX)
void* thread_main(void* argument) {
  run_calls(static_cast<Work*>(argument));
  return nullptr;
}

// The smallest stack that the C library gives a thread, 0 if it does not
// say.
long smallest_thread_stack() {
  long smallest = 0;
#if defined(_SC_THREAD_STACK_MIN)
  smallest = sysconf(_SC_THREAD_STACK_MIN);
#endif
#if defined(PTHREAD_STACK_MIN)
  if (smallest <= 0) smallest = static_cast<long>(PTHREAD_STACK_MIN);
#endif
  return smallest > 0 ? smallest : 0;
}
long page_size() { return sysconf(_SC_PAGESIZE); }

// Runs the calls on a thread with a stack of `bytes` that the system
// allocates. False if the platform refuses the size or the thread.
bool run_on_small_stack(Work* work, std::size_t bytes) {
  pthread_attr_t attributes;
  if (pthread_attr_init(&attributes) != 0) return false;
  bool ran = false;
  if (pthread_attr_setstacksize(&attributes, bytes) == 0) {
    pthread_t thread;
    if (pthread_create(&thread, &attributes, thread_main, work) == 0) {
      ran = pthread_join(thread, nullptr) == 0;
    }
  }
  pthread_attr_destroy(&attributes);
  return ran;
}

// Runs the calls on a thread whose stack is the block [base, base + total),
// filled with a pattern, and returns the number of bytes between the lowest
// byte that was written and the top of the block; -1 if the platform does
// not let a thread run on such a block.
const unsigned char PATTERN = 0xA5;
long measure_stack_use(Work* work, std::size_t total) {
  const long page = sysconf(_SC_PAGESIZE);
  if (page <= 0 || total % static_cast<std::size_t>(page) != 0) return -1;
  void* block = nullptr;
  if (posix_memalign(&block, static_cast<std::size_t>(page), total) != 0) return -1;
  std::memset(block, PATTERN, total);
  long used = -1;
  pthread_attr_t attributes;
  if (pthread_attr_init(&attributes) == 0) {
    if (pthread_attr_setstack(&attributes, block, total) == 0) {
      pthread_t thread;
      if (pthread_create(&thread, &attributes, thread_main, work) == 0 &&
          pthread_join(thread, nullptr) == 0) {
        const unsigned char* bytes = static_cast<const unsigned char*>(block);
        std::size_t untouched = 0;
        while (untouched < total && bytes[untouched] == PATTERN) untouched++;
        used = static_cast<long>(total - untouched);
      }
    }
    pthread_attr_destroy(&attributes);
  }
  std::free(block);
  return used;
}
const bool CAN_SET_STACK_SIZE = true;
const char* const HOW = "pthread_attr_setstacksize()";
#elif defined(SHEWCHUK_SMALL_STACK_WINDOWS)
DWORD WINAPI thread_main(LPVOID argument) {
  run_calls(static_cast<Work*>(argument));
  return 0;
}
bool run_on_small_stack(Work* work, std::size_t bytes) {
  // The size is the reservation: what the stack can grow to.
  const HANDLE thread =
      CreateThread(nullptr, bytes, thread_main, work, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
  if (thread == nullptr) return false;
  const bool ran = WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0;
  CloseHandle(thread);
  return ran;
}
long measure_stack_use(Work*, std::size_t) { return -1; }
// The system has no smallest size that it refuses: it rounds what it is
// asked for.
long smallest_thread_stack() { return 0; }
long page_size() { return 0; }
const bool CAN_SET_STACK_SIZE = true;
const char* const HOW =
    "CreateThread() with STACK_SIZE_PARAM_IS_A_RESERVATION (rounded up to a multiple of 64 KiB)";
#else
bool run_on_small_stack(Work*, std::size_t) { return false; }
long measure_stack_use(Work*, std::size_t) { return -1; }
long smallest_thread_stack() { return 0; }
long page_size() { return 0; }
const bool CAN_SET_STACK_SIZE = false;
const char* const HOW = "nothing";
#endif

// The limbs per coordinate difference of the wide tier at a width
// (src/integer_stage.h, stated again as in test_input_domain.cpp).
int limbs_at(int width) { return (width + 3 + 63) / 64; }

// The widest width of the floating-point domain of each predicate, and the
// bands of the edge family of test_input_domain.cpp.
const int WIDEST_WIDTH[NUM_PREDS] = {659, 506, 430, 384};
const int EDGE_LOW_MAX[NUM_PREDS] = {405, 252, 176, 130};

// A case of the edge family, at one of the three widest widths of the
// domain, that the library decides in its last stage: the wide tier behind
// stages B and C (orient2d: stage D behind them).
bool widest_case(Pred pred, Call* call) {
  const std::vector<Generator> generators =
      span_generators(pred, "small_stack", EDGE_LOW_MAX[pred] - 2, EDGE_LOW_MAX[pred], 199, 201);
  for (const Generator& generator : generators) {
    Hash64 seed;
    for (char ch : generator.name) seed.add(static_cast<unsigned char>(ch));
    Rng rng(seed.value());
    for (int n = 0; n < 4000; n++) {
      double c[MAX_COORDS] = {};
      generator.fn(rng, c);
      if (!in_floating_point_domain(pred, c)) continue;
      const int width = width_of(c, NUM_COORDS[pred]);
      if (width < WIDEST_WIDTH[pred] - 2 || width > WIDEST_WIDTH[pred]) continue;
      shewchuk_hooked_last_integer_tier = -1;
      const HookedCall hooked = hooked_call(pred, c);
      const bool last_stage =
          pred == ORIENT2D
              ? hooked.stage == STAGE_D
              : hooked.stage == STAGE_I &&
                    shewchuk_hooked_last_integer_tier == INTEGER_STAGE_WIDE_TIER;
      if (!last_stage || !hooked.saw(STAGE_B) || !hooked.saw(STAGE_C)) continue;
      call->pred = pred;
      std::memcpy(call->coords, c, sizeof c);
      std::printf("  %-9s inside the floating-point domain, %d bits wide: stages B and C, then "
                  "%s",
                  PRED_NAME[pred], width, pred == ORIENT2D ? "stage D\n" : "the wide tier, ");
      if (pred != ORIENT2D) std::printf("%d limbs\n", limbs_at(width));
      return true;
    }
  }
  return false;
}

// A case outside the floating-point domain whose coordinates span the whole
// format (2098 bits): the points have coordinates of 2^1023, and differ in
// one coordinate each by 2^971; the last point is the smallest subnormal
// number on one axis and zero on the others. The products of the first
// filter overflow, so it certifies nothing, and the wide tier decides the
// call with all of its 33 limbs.
bool whole_format_case(Pred pred, Call* call) {
  const double huge = 0x1p+1023, step = 0x1p+971, tiny = 0x1p-1074;
  double c[MAX_COORDS] = {};
  const int dimension = DIMENSION[pred], points = NUM_POINTS[pred];
  for (int point = 0; point + 1 < points; point++) {
    for (int axis = 0; axis < dimension; axis++) c[point * dimension + axis] = huge;
    // The first point is the corner; each of the others is one step from it
    // along an axis of its own (the last axis first).
    if (point > 0) c[point * dimension + (dimension - point % dimension) % dimension] = huge - step;
  }
  c[(points - 1) * dimension] = tiny;
  shewchuk_hooked_last_integer_tier = -1;
  const HookedCall hooked = hooked_call(pred, c);
  const int width = width_of(c, NUM_COORDS[pred]);
  if (in_floating_point_domain(pred, c) || hooked.stage != STAGE_I ||
      shewchuk_hooked_last_integer_tier != INTEGER_STAGE_WIDE_TIER || limbs_at(width) != 33) {
    std::printf("  %-9s THE CASE FOR THE WHOLE FORMAT is %d bits wide and decided in stage %s, "
                "tier %d\n",
                PRED_NAME[pred], width, hooked.stage >= 0 ? STAGE_NAME[hooked.stage] : "none",
                shewchuk_hooked_last_integer_tier);
    return false;
  }
  call->pred = pred;
  std::memcpy(call->coords, c, sizeof c);
  std::printf("  %-9s outside the floating-point domain, %d bits wide: the wide tier, %d limbs\n",
              PRED_NAME[pred], width, limbs_at(width));
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  const long bytes = argc > 1 ? std::atol(argv[1]) : 0;
  const bool tight = argc > 2 && std::strcmp(argv[2], "tight") == 0;
  if (bytes < 16384 || argc != 3 || (!tight && std::strcmp(argv[2], "loose") != 0)) {
    std::printf("usage: test_small_stack BYTES tight|loose\n");
    return 2;
  }
  // The size of the thread that the system allocates, on numbers that no
  // one platform has together: a smallest stack below the size asked for,
  // above it, and above it without being a whole number of pages.
  CHECK(stack_for_thread(98304, 16384, 4096) == 98304);
  CHECK(stack_for_thread(98304, 131072, 4096) == 131072);
  CHECK(stack_for_thread(98304, 131072, 65536) == 131072);
  CHECK(stack_for_thread(98304, 100000, 16384) == 114688);
  CHECK(stack_for_thread(98304, 100000, 0) == 100000);
  CHECK(stack_for_thread(524288, 131072, 4096) == 524288);
  CHECK(stack_for_thread(98304, 0, 4096) == 98304);
  if (!CAN_SET_STACK_SIZE) {
    std::printf("SKIPPED: this platform has no way that the test knows to give a thread a stack "
                "of a chosen size\n");
    return failure_count() == 0 ? 77 : 1;
  }

  // --- The calls, chosen on the main thread with the test-only build.
  std::printf("The deepest calls of the library:\n");
  std::vector<Call> calls;
  long missing = 0;
  for (int p = 0; p < NUM_PREDS; p++) {
    Call call{};
    call.what = "widest";
    if (widest_case(static_cast<Pred>(p), &call)) {
      calls.push_back(call);
    } else {
      std::printf("  %-9s NO CASE of the edge family ends in the last stage\n", PRED_NAME[p]);
      missing++;
    }
    call = Call{};
    call.what = "whole format";
    if (whole_format_case(static_cast<Pred>(p), &call)) {
      calls.push_back(call);
    } else {
      missing++;
    }
  }
  CHECK(missing == 0);
  for (Call& call : calls) call.exact = oracle_sign(call.pred, call.coords);
  Work work{&calls};
  auto verify = [&](const char* where) {
    long wrong = 0;
    for (Call& call : calls) {
      if (!std::isfinite(call.value) || sign_of(call.value) != call.exact ||
          call.sign != call.exact) {
        std::printf("WRONG %s (%s, %s): the library returns %a and the sign %d, exact sign %d\n",
                    where, PRED_NAME[call.pred], call.what, call.value, call.sign, call.exact);
        wrong++;
      }
      call.value = std::nan("");
      call.sign = 99;
    }
    return wrong;
  };

  // --- How much stack the calls use: a thread on a block of our own.
  const std::size_t stack_bytes = static_cast<std::size_t>(bytes);
  const std::size_t block_bytes = stack_bytes + (std::size_t{4} << 20);
  const long used = measure_stack_use(&work, block_bytes);
  bool fits = true;
  if (used < 0) {
    std::printf("The stack that the calls use cannot be measured on this platform.\n");
  } else {
    CHECK(verify("on the measured stack") == 0);
    fits = used <= bytes;
    std::printf("The calls used %ld bytes of stack (from the top of the thread's stack to the "
                "lowest byte written, the\nthread's own start included): %s the %ld bytes of "
                "the small stack.\n",
                used, fits ? "within" : "MORE THAN", bytes);
    CHECK(fits);
    // The measurement measures: the arrays of insphereadapt() alone are
    // 27 KB, and the calls went through them.
    CHECK(used >= 16384);
    CHECK(static_cast<std::size_t>(used) < block_bytes);
  }

  // --- The calls on a thread with a stack of BYTES, or of the smallest size
  // that the platform gives a thread if that is more.
  if (fits) {
    const long smallest = smallest_thread_stack();
    const long thread_bytes = stack_for_thread(bytes, smallest, page_size());
    if (smallest > 0) {
      std::printf("The smallest stack that this platform gives a thread: %ld bytes.\n", smallest);
    }
    if (thread_bytes != bytes) {
      std::printf("THAT IS MORE THAN THE %ld BYTES ASKED FOR: the thread gets %ld bytes.\n", bytes,
                  thread_bytes);
    }
    if (tight && thread_bytes > TIGHT_LIMIT) {
      std::printf("SKIPPED: no thread of this platform can have a stack of %ld bytes or less, so "
                  "no run here is one on a small stack\n",
                  TIGHT_LIMIT);
      return failure_count() == 0 ? 77 : 1;
    }
    const bool ran = run_on_small_stack(&work, static_cast<std::size_t>(thread_bytes));
    if (!ran) {
      std::printf("SKIPPED: the platform refused a thread with a stack of %ld bytes (%s)\n",
                  thread_bytes, HOW);
      return failure_count() == 0 ? 77 : 1;
    }
    CHECK(verify("on the small stack") == 0);
    std::printf("%zu calls in both forms ran on a thread with a stack of %ld bytes (%s) and "
                "returned the exact sign.\n",
                calls.size(), thread_bytes, HOW);
  }
  if (!tight) {
    std::printf("NOT THE TIGHT SIZE: this build is unoptimized, or has sanitizers or coverage "
                "counters, or is for a target whose\nframes tools/budgets.json does not record. "
                "The size chosen from the recorded chains is 98304 bytes.\n");
  }
  return finish("the deepest calls of every predicate run on a thread with a small stack");
}
