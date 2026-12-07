// Where the stack of the timed calls and the harness's buffers lie
// (placement.h), checked without timing anything.
//
//   test_bench_placement stack
//     Each of the 20 timed loops is called from stacks of different depths
//     (the path, the arguments and the environment of a process, and what the
//     system adds to them, move the stack of a benchmark in just that way).
//     A predicate that notes where its stack pointer stands must find it at
//     one place modulo PLACEMENT_PERIOD in every call of every loop, and
//     g_placement.stack_offset bytes above a multiple of PLACEMENT_PERIOD
//     for each of several offsets. A loop of the test's own that does not
//     place its stack is called the same way and must find as many places as
//     there are depths: otherwise this test could not see a loop that lost
//     its placement.
//
//     The offset itself is judged where the loops read the stack pointer:
//     GCC and clang for arm64 and x86-64. On other targets, where the block
//     that alloca() returns stands for the stack pointer, the test requires
//     one place and prints how far from the offset it lies. Under AddressSanitizer, whose alloca() takes more than it is
//     asked for and returns blocks aligned to 32 bytes, nothing is judged and
//     the test reports itself as skipped.
//
//   test_bench_placement buffers
//     A PlacedBuffer starts at its offset from a multiple of
//     PLACEMENT_PERIOD, keeps its memory while it is large enough and takes
//     new memory at the same offset when it is not.
//
//     And what it hands out has been written by the harness: every byte of a
//     new buffer reads as BUFFER_FILL, also where the buffer grew, where it
//     moved to another offset and where it is 16 MB of memory that the
//     allocator has to ask the system for (which reads as zeros when nothing
//     wrote it), and a buffer that is kept keeps what stands in it. Where
//     the harness wires its buffers (macOS) the system is asked whether the
//     first, the middle and the last page of each buffer are wired; elsewhere
//     no buffer says that it is. docs/benchmarking.md, "The pages of the
//     inputs", says what that is for.
//
// Exit status: 0 passed (or skipped, with a line that starts with SKIPPED:),
// 1 failed, 2 usage.
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif
#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif

#include "implementations.h"
#include "kernel.h"
#include "placement.h"
#include "predicate_ids.h"
#include "sign_kernel.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;

namespace {

int g_failures = 0;
void fail(const std::string& what) {
  g_failures++;
  std::fprintf(stderr, "FAILED: %s\n", what.c_str());
}

// Where the stack pointer stood when a function was called, for a function
// that has nothing on its stack but what the compiler needs to answer: the
// frame record of GCC and clang (16 bytes on arm64; on x86-64 the return
// address and the saved frame pointer), the return address with MSVC. On
// other targets the constant is not known, and nothing depends on it there:
// OFFSET_IS_JUDGED is false.
#if defined(_MSC_VER) && !defined(__clang__)
#define STACK_AT_THE_CALL() (reinterpret_cast<std::uintptr_t>(_AddressOfReturnAddress()) + 8)
#define TEST_NOINLINE __declspec(noinline)
#else
#define STACK_AT_THE_CALL() (reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)) + 16)
#define TEST_NOINLINE __attribute__((noinline))
#endif

// The loops read their stack pointer and call with it where they read it
// (placement.h; not for Windows on x86-64, where a caller keeps room for the
// callee's arguments below it), and the constant above is known.
const bool OFFSET_IS_JUDGED = SHEWCHUK_BENCH_STACK_OFFSET_IS_EXACT;

#if defined(__SANITIZE_ADDRESS__)
#define TEST_ADDRESS_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TEST_ADDRESS_SANITIZER 1
#endif
#endif
#ifndef TEST_ADDRESS_SANITIZER
#define TEST_ADDRESS_SANITIZER 0
#endif

// The predicates of the test: each notes where its stack pointer stood.
const std::size_t CALLS = 40;
std::uintptr_t g_stacks[CALLS];
std::size_t g_noted = 0;
#define NOTE_THE_STACK() g_stacks[g_noted++ % CALLS] = STACK_AT_THE_CALL()
TEST_NOINLINE double note2(const double*, const double*, const double*) {
  NOTE_THE_STACK();
  return 1.0;
}
TEST_NOINLINE double note3(const double*, const double*, const double*, const double*) {
  NOTE_THE_STACK();
  return -1.0;
}
TEST_NOINLINE double note4(const double*, const double*, const double*, const double*,
                           const double*) {
  NOTE_THE_STACK();
  return 1.0;
}
TEST_NOINLINE int sign2(const double*, const double*, const double*) {
  NOTE_THE_STACK();
  return 1;
}
TEST_NOINLINE int sign3(const double*, const double*, const double*, const double*) {
  NOTE_THE_STACK();
  return -1;
}
TEST_NOINLINE int sign4(const double*, const double*, const double*, const double*,
                        const double*) {
  NOTE_THE_STACK();
  return 1;
}
const char* always_available() { return nullptr; }
const Implementation NOTING = {"noting", "notes its stack pointer (test only)", note2, note3,
                               note3, note4, always_available};
const SignImplementation NOTING_SIGN = {"noting_sign", "notes its stack pointer (test only)",
                                        sign2, sign3, sign3, sign4};

double g_cases[CALLS * MAX_COORDS];
std::uint32_t g_places[CALLS];
BranchSides g_sides;

// The five kinds of timed loop.
const char* const KIND_NAME[] = {"throughput", "latency", "sign_sum", "sign_branch",
                                 "value_branch", "a loop that does not place its stack"};
const int NUM_KINDS = 5, UNPLACED = 5;

// The control: a loop as the harness's were before they placed their stack.
// (The sum goes to a volatile object behind the loop, so that the last call
// is a call like the others and not a jump from a frame that is gone.)
volatile long long g_unplaced_sum = 0;
TEST_NOINLINE void unplaced_loop(const Implementation& implementation, const double* cases,
                                 std::size_t count) {
  long long checksum = 0;
  for (std::size_t i = 0; i < count; i++) {
    checksum += static_cast<long long>(implementation.orient2d(cases + 6 * i, cases, cases));
  }
  g_unplaced_sum = checksum;
}

void run_loop(int kind, Pred pred) {
  switch (kind) {
    case 0: run_kernel(NOTING, pred, Mode::Throughput, g_cases, nullptr, CALLS); break;
    case 1: run_kernel(NOTING, pred, Mode::Latency, g_cases, g_places, CALLS); break;
    case 2: run_sign_kernel(NOTING_SIGN, pred, Use::Sum, g_cases, CALLS, nullptr); break;
    case 3: run_sign_kernel(NOTING_SIGN, pred, Use::Branch, g_cases, CALLS, &g_sides); break;
    case 4: run_branch_kernel(NOTING, pred, g_cases, CALLS, &g_sides); break;
    default: unplaced_loop(NOTING, g_cases, CALLS); break;
  }
}

// Calls the loop with `depth` more bytes on the stack of the caller.
TEST_NOINLINE void run_loop_deeper(std::size_t depth, int kind, Pred pred) {
  volatile char* block = static_cast<char*>(SHEWCHUK_BENCH_STACK_BLOCK(depth + 16));
  block[0] = 1;
  block[depth] = 1;
  run_loop(kind, pred);
  block[0] = 0;  // behind the call: the block is there while the loop runs
}

const std::size_t DEPTHS[] = {0, 16, 32, 48, 64, 80, 1040, 4096 + 96, PLACEMENT_PERIOD + 96};
const std::size_t NUM_DEPTHS = sizeof DEPTHS / sizeof DEPTHS[0];

// The places, modulo the period, at which the calls of one loop found their
// stack pointer over all depths.
std::set<std::size_t> places_of(int kind, Pred pred) {
  std::set<std::size_t> places;
  for (const std::size_t depth : DEPTHS) {
    g_noted = 0;
    run_loop_deeper(depth, kind, pred);
    if (g_noted != CALLS) {
      fail(std::string(KIND_NAME[kind]) + "/" + PRED_NAME[pred] + ": " + std::to_string(g_noted) +
           " calls, not " + std::to_string(CALLS));
    }
    for (const std::uintptr_t stack : g_stacks) places.insert(stack % PLACEMENT_PERIOD);
  }
  return places;
}

std::string list(const std::set<std::size_t>& places) {
  std::string text;
  for (const std::size_t place : places) text += (text.empty() ? "" : ", ") + std::to_string(place);
  return text;
}

int test_stack() {
  if (TEST_ADDRESS_SANITIZER) {
    std::printf("SKIPPED: under AddressSanitizer alloca() takes more than it is asked for and "
                "returns blocks aligned to 32 bytes: the stack of the timed calls is not "
                "placed, and the harness says so in its results (\"stack_placed\": false)\n");
    return 0;
  }
  for (std::size_t i = 0; i < CALLS; i++) g_places[i] = static_cast<std::uint32_t>(i);

  // The control first: the test's own depths move the stack of a loop that
  // does not place it.
  const std::set<std::size_t> moving = places_of(UNPLACED, ORIENT2D);
  if (moving.size() != NUM_DEPTHS) {
    fail("a loop that does not place its stack found its stack pointer at " +
         std::to_string(moving.size()) + " places for " + std::to_string(NUM_DEPTHS) +
         " depths of the caller's stack (" + list(moving) +
         "): the test cannot tell a placed stack from one that is not");
  }

  long distance = 0;
  const std::size_t offsets[] = {0, 16, 48, 4096 + 32, PLACEMENT_PERIOD - 16};
  for (const std::size_t offset : offsets) {
    g_placement.stack_offset = offset;
    for (int kind = 0; kind < NUM_KINDS; kind++) {
      for (int p = 0; p < NUM_PREDS; p++) {
        const std::set<std::size_t> places = places_of(kind, static_cast<Pred>(p));
        const std::string loop = std::string(KIND_NAME[kind]) + "/" + PRED_NAME[p];
        if (places.size() != 1) {
          fail(loop + ", offset " + std::to_string(offset) + ": the stack pointer of the calls " +
               "stood at " + std::to_string(places.size()) + " places modulo " +
               std::to_string(PLACEMENT_PERIOD) + " (" + list(places) +
               ") for " + std::to_string(NUM_DEPTHS) + " depths of the caller's stack: the loop " +
               "does not place its stack");
          continue;
        }
        const std::size_t place = *places.begin();
        if (OFFSET_IS_JUDGED && place != offset) {
          fail(loop + ": the stack pointer of the calls stood " + std::to_string(place) +
               " bytes above a multiple of " + std::to_string(PLACEMENT_PERIOD) + ", not " +
               std::to_string(offset));
        }
        distance = static_cast<long>((offset + PLACEMENT_PERIOD - place) % PLACEMENT_PERIOD);
      }
    }
  }
  if (OFFSET_IS_JUDGED && g_placement.stack_misses != 0) {
    fail(std::to_string(g_placement.stack_misses) + " of " +
         std::to_string(g_placement.stack_placements) +
         " placements did not end at the offset, by the loops' own count");
  }
  if (g_failures) return 1;
  std::printf("the stack pointer of every timed call stands at one place modulo %zu, whatever "
              "the stack of the caller, in each of the %d loops and for each of %zu offsets: ",
              PLACEMENT_PERIOD, NUM_KINDS * NUM_PREDS, sizeof offsets / sizeof offsets[0]);
  if (OFFSET_IS_JUDGED) {
    std::printf("at the offset\n");
  } else {
    std::printf("%ld bytes below the offset (not judged for this compiler and target)\n",
                distance);
  }
  return 0;
}

// The first byte of the `count` objects of `buffer` that is not BUFFER_FILL,
// or the number of their bytes if every one is.
template <class T>
std::size_t first_other_byte(const PlacedBuffer<T>& buffer, std::size_t count) {
  const unsigned char* const bytes = reinterpret_cast<const unsigned char*>(buffer.data());
  for (std::size_t i = 0; i < count * sizeof(T); i++) {
    if (bytes[i] != BUFFER_FILL) return i;
  }
  return count * sizeof(T);
}

// Fails unless every byte of the `count` objects of `buffer` is BUFFER_FILL.
template <class T>
void expect_written(const PlacedBuffer<T>& buffer, std::size_t count, const std::string& which) {
  const std::size_t other = first_other_byte(buffer, count);
  if (other == count * sizeof(T)) return;
  char text[160];
  std::snprintf(text, sizeof text, ": byte %zu of %zu is 0x%02x, not 0x%02x: the harness did not "
                                   "write the memory before it handed it out",
                other, count * sizeof(T),
                reinterpret_cast<const unsigned char*>(buffer.data())[other], BUFFER_FILL);
  fail(which + text);
}

// Whether the system says that the page at `address` is wired by the
// process, where it can be asked (-1 where it cannot).
int system_says_wired(const void* address) {
#if defined(__APPLE__)
  mach_vm_address_t region = reinterpret_cast<mach_vm_address_t>(address);
  mach_vm_size_t size = 0;
  vm_region_basic_info_data_64_t info;
  mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
  mach_port_t object = MACH_PORT_NULL;
  if (mach_vm_region(mach_task_self(), &region, &size, VM_REGION_BASIC_INFO_64,
                     reinterpret_cast<vm_region_info_t>(&info), &count, &object) != KERN_SUCCESS ||
      region > reinterpret_cast<mach_vm_address_t>(address)) {
    return -1;
  }
  return info.user_wired_count > 0 ? 1 : 0;
#else
  (void)address;
  return -1;
#endif
}

// Fails unless `buffer`, of `count` objects, is wired where the harness
// wires its buffers and says that it is not where it does not.
template <class T>
void expect_wired(const PlacedBuffer<T>& buffer, std::size_t count, const std::string& which) {
  if (!SHEWCHUK_BENCH_WIRES_BUFFERS) {
    if (buffer.wired()) fail(which + " says that it is wired, where the harness wires nothing");
    return;
  }
  if (!buffer.wired()) {
    fail(which + " is not wired: the system refused, or the harness did not ask");
    return;
  }
  const char* const first = reinterpret_cast<const char*>(buffer.data());
  const std::size_t bytes = count * sizeof(T);
  for (const std::size_t at : {std::size_t{0}, bytes / 2, bytes - 1}) {
    if (system_says_wired(first + at) == 0) {
      fail(which + " says that it is wired, and the system says that the page of its byte " +
           std::to_string(at) + " is not");
    }
  }
}

int test_buffers() {
  const std::size_t offsets[] = {0, 8, 64, 4096 + 24, PLACEMENT_PERIOD - 8};
  const long before = blocks_taken();
  long taken = 0;
  for (const std::size_t offset : offsets) {
    PlacedBuffer<double> buffer;
    if (buffer.data() != nullptr || buffer.size() != 0) fail("a new buffer is not empty");
    if (buffer.wired()) fail("an empty buffer says that it is wired");
    buffer.reserve(1000, offset);
    taken++;
    const double* const first = buffer.data();
    if (reinterpret_cast<std::uintptr_t>(first) % PLACEMENT_PERIOD != offset) {
      fail("a buffer asked for at offset " + std::to_string(offset) + " starts " +
           std::to_string(reinterpret_cast<std::uintptr_t>(first) % PLACEMENT_PERIOD) +
           " bytes behind a multiple of " + std::to_string(PLACEMENT_PERIOD));
    }
    if (buffer.size() != 1000) fail("the size of a buffer is not what was reserved");
    expect_written(buffer, 1000, "a new buffer");
    expect_wired(buffer, 1000, "a new buffer");
    for (std::size_t i = 0; i < 1000; i++) buffer.data()[i] = static_cast<double>(i);
    buffer.reserve(10, offset);
    if (buffer.data() != first || buffer.size() != 1000) {
      fail("a buffer that is large enough was not kept");
    }
    for (std::size_t i = 0; i < 1000; i++) {
      if (buffer.data()[i] != static_cast<double>(i)) {
        fail("a buffer that was kept lost what stood in it");
        break;
      }
    }
    buffer.reserve(100000, offset);
    taken++;
    if (reinterpret_cast<std::uintptr_t>(buffer.data()) % PLACEMENT_PERIOD != offset ||
        buffer.size() != 100000) {
      fail("a buffer that grew does not start at its offset");
    }
    expect_written(buffer, 100000, "a buffer that grew");
    expect_wired(buffer, 100000, "a buffer that grew");
    for (std::size_t i = 0; i < 100000; i++) buffer.data()[i] = static_cast<double>(i);
    const std::size_t other = (offset + 16) % PLACEMENT_PERIOD;
    buffer.reserve(10, other);
    taken++;
    if (reinterpret_cast<std::uintptr_t>(buffer.data()) % PLACEMENT_PERIOD != other) {
      fail("a buffer asked for at another offset stayed where it was");
    }
    expect_written(buffer, 10, "a buffer that moved to another offset");
    expect_wired(buffer, 10, "a buffer that moved to another offset");
  }
  {
    // As large as a batch of a Delaunay stream can make it necessary to ask
    // the system for memory: 16 MB. Such memory reads as zeros until
    // somebody writes it.
    const std::size_t large = std::size_t{1} << 21;
    PlacedBuffer<double> buffer;
    buffer.reserve(large, 0);
    taken++;
    expect_written(buffer, large, "a buffer of 16 MB");
    expect_wired(buffer, large, "a buffer of 16 MB");
  }
  PlacedBuffer<BranchSides> sides;
  sides.reserve(1, 0);
  taken++;
  if (reinterpret_cast<std::uintptr_t>(sides.data()) % PLACEMENT_PERIOD != 0) {
    fail("the two lists of the branching loop do not start on a multiple of the period");
  }
  expect_written(sides, 1, "the two lists of the branching loop");
  expect_wired(sides, 1, "the two lists of the branching loop");
  PlacedBuffer<std::uint32_t> places;
  places.reserve(40000, 0);
  taken++;
  expect_written(places, 40000, "the table of places of a latency loop");
  expect_wired(places, 40000, "the table of places of a latency loop");

  if (blocks_taken() - before != taken) {
    fail("the harness counted " + std::to_string(blocks_taken() - before) +
         " blocks of memory, and the buffers of this test took " + std::to_string(taken));
  }
  // What a result says of the buffers is what was checked here.
  const std::string record = SHEWCHUK_BENCH_BUFFERS;
  const std::string expected =
      SHEWCHUK_BENCH_WIRES_BUFFERS ? "written and wired when taken" : "written when taken";
  if (record != expected) {
    fail("what a result says of the buffers is `" + record + "`, not `" + expected + "`");
  }
  if (g_failures) return 1;
  std::printf("a placed buffer starts at its offset from a multiple of %zu, at each of %zu "
              "offsets, and after it grew; every byte of a new buffer was written by the "
              "harness (0x%02x), in %ld blocks of up to 16 MB; %s\n",
              PLACEMENT_PERIOD, sizeof offsets / sizeof offsets[0], BUFFER_FILL, taken,
              SHEWCHUK_BENCH_WIRES_BUFFERS
                  ? (system_says_wired(sides.data()) < 0
                         ? "each says that it is wired (the system could not be asked)"
                         : "each is wired, by its own account and by the system's")
                  : "none is wired: the harness wires its buffers on macOS only");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::strcmp(argv[1], "stack") == 0) return test_stack();
  if (argc == 2 && std::strcmp(argv[1], "buffers") == 0) return test_buffers();
  std::fprintf(stderr, "usage: test_bench_placement stack|buffers\n");
  return 2;
}
