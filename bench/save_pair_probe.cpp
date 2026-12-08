// What it costs a summing loop that the function it calls saves two of the
// caller's registers, by the form of the save and by what the loop keeps in
// the two. A probe of the processor, not of any predicate: the experiment
// behind "The registers of the summing loop" of docs/benchmarking.md (issue
// #143). arm64 with GCC or clang only: the loops and the callees are written
// in assembly, so that every register and every instruction is the one meant.
//
//   save_pair_probe            the table, CPU cycles per call (it needs a cycle
//                              counter and a performance core: exit status 77
//                              where there is none). A timing: on the
//                              development machine only while holding the
//                              benchmark lock.
//   save_pair_probe --check    no timing: every callee of a row computes the
//                              same function, and every loop sums the same
//                              signs, so all cells of a row must return one
//                              sum. That is what the test bench.save_pair_probe
//                              runs.
//
// A callee takes pointers to its inputs, loads them, multiplies N times in
// series (3.1 cycles each on the Apple M4: a chain of `fmul d0, d0, d1`,
// read with the counters this file uses by a program that is not in the
// tree, takes 3.09 to 3.10, and docs/benchmarking.md, "From arguments to
// result", has the same figure; so the result is known about 3.1 N cycles
// behind the loads), does M more
// multiplications that nothing waits for, compares, and returns the sign of
// the comparison as a double, as the wrapper of a comparator does. The loop
// is the summing loop of the harness: it adds the sign to a sum and advances
// a pointer.
//
// What differs between the columns is two instructions at the entry of the
// callee and two at its exit, and two registers of the loop:
//
//   the save       nothing; `str x19` and `str x20` with `ldr`, `ldr`;
//                  `stp x20, x19` with `ldp x20, x19`, which is how clang
//                  writes the save of that pair; `stp x19, x20` with
//                  `ldp x19, x20`, which is how GCC writes it;
//   the loop       its sum and its pointer in x19 and x20, either way round,
//                  or apart (the pointer in x19, the count in x20, the sum in
//                  x21), which is where GCC 16 has them in the harness.
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "counters.h"

#if !((defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__))
#error "save_pair_probe.cpp is assembly for arm64 and needs GCC or clang"
#endif

#if defined(__APPLE__)
#define SYM(name) "_" #name
#else
#define SYM(name) #name
#endif

extern "C" {
typedef double (*Callee)(const double*, const double*, const double*, const double*);
typedef long long (*Loop)(Callee, const double*, std::size_t);
}

#define FUNCTION(name, body)                                                               \
  extern "C" double name(const double*, const double*, const double*, const double*);      \
  __asm__(".text\n.p2align 6\n.globl " SYM(name) "\n" SYM(name) ":\n" body)

// The sign of the comparison in `reg`, and a branch that is never taken (a
// first filter has one to the stages behind it).
#define SIGN(reg) "cset " reg ", gt\ncset w9, mi\nsubs " reg ", " reg ", w9\nb.eq 9f\n"
#define NEVER "9:\nbrk #1\n"

// --- "light": three loads through the first pointer, N multiplications in
// series. The function returns the double itself.
#define LIGHT_WORK(N)                                                                      \
  "ldp d0, d1, [x0]\nldr d2, [x0, #16]\n.rept " #N "\nfmul d0, d0, d1\n.endr\nfcmpe d0, d2\n"
#define LIGHT(N)                                                                           \
  FUNCTION(light_none_##N, LIGHT_WORK(N) SIGN("w8") "scvtf d0, w8\nret\n" NEVER);          \
  FUNCTION(light_single_##N, "sub sp, sp, #32\nstr x19, [sp, #16]\nstr x20, [sp, #24]\n"   \
           LIGHT_WORK(N) SIGN("w19") "scvtf d0, w19\nldr x19, [sp, #16]\nldr x20, [sp, #24]\n" \
           "add sp, sp, #32\nret\n" NEVER);                                                \
  FUNCTION(light_down_##N, "sub sp, sp, #32\nstp x20, x19, [sp, #16]\n" LIGHT_WORK(N)      \
           SIGN("w19") "scvtf d0, w19\nldp x20, x19, [sp, #16]\nadd sp, sp, #32\nret\n" NEVER); \
  FUNCTION(light_up_##N, "sub sp, sp, #32\nstp x19, x20, [sp, #16]\n" LIGHT_WORK(N)        \
           SIGN("w19") "scvtf d0, w19\nldp x19, x20, [sp, #16]\nadd sp, sp, #32\nret\n" NEVER)

// --- "filter": the shape of the first filter of a comparator that the
// compiler did not inline into its wrapper. The wrapper keeps a frame record,
// makes eight pointers of its four and converts the int it gets back; the
// function behind it has GCC's frame (the frame record at the bottom of 736
// bytes, the pair above it), loads through the eight pointers (LOADS8) or
// through two of them (LOADS2), multiplies seven times in a tree, SERIES times
// in series behind it and BESIDES times besides, and keeps its result in w19
// (in w8 where it saves nothing).
#define LOADS8                                                                             \
  "ldr d16, [x0]\nldr d17, [x1]\nldr d18, [x2]\nldr d19, [x3]\nldr d20, [x4]\n"            \
  "ldr d21, [x5]\nldr d22, [x6]\nldr d23, [x7]\n"
#define LOADS2                                                                             \
  "ldr d16, [x0]\nldr d17, [x1]\nfmov d18, d16\nfmov d19, d17\nfmov d20, d16\n"            \
  "fmov d21, d17\nfmov d22, d16\nfmov d23, d17\n"
#define FILTER_WORK(LOADS, SERIES, BESIDES)                                                \
  LOADS "fmul d0, d16, d17\nfmul d1, d18, d19\nfmul d2, d20, d21\nfmul d3, d22, d23\n"     \
  "fmul d0, d0, d1\nfmul d2, d2, d3\nfmul d0, d0, d2\n"                                    \
  ".rept " #SERIES "\nfmul d0, d0, d17\n.endr\n.rept " #BESIDES "\nfmul d4, d17, d18\n.endr\n" \
  "fcmpe d0, d19\n"
#define FILTER_CORE(name, SAVE, RESTORE, RESULT, WORK)                                     \
  FUNCTION(name, "sub sp, sp, #0x2e0\nstp x29, x30, [sp]\nmov x29, sp\n" SAVE WORK         \
           SIGN(RESULT) "mov w0, " RESULT "\nldp x29, x30, [sp]\n" RESTORE                  \
           "add sp, sp, #0x2e0\nret\n" NEVER)
#define FILTER_WRAPPER(name, core)                                                         \
  FUNCTION(name, "stp x29, x30, [sp, #-16]!\nadd x7, x3, #8\nmov x29, sp\nmov x6, x3\n"    \
           "add x5, x2, #8\nmov x4, x2\nadd x3, x1, #8\nmov x2, x1\nadd x1, x0, #8\n"      \
           "bl " SYM(core) "\nscvtf d0, w0\nldp x29, x30, [sp], #16\nret\n")
#define FILTER(tag, LOADS, SERIES, BESIDES)                                                \
  FILTER_CORE(tag##_none_core, "", "", "w8", FILTER_WORK(LOADS, SERIES, BESIDES));         \
  FILTER_CORE(tag##_single_core, "str x19, [sp, #0x10]\nstr x20, [sp, #0x18]\n",           \
              "ldr x19, [sp, #0x10]\nldr x20, [sp, #0x18]\n", "w19",                       \
              FILTER_WORK(LOADS, SERIES, BESIDES));                                        \
  FILTER_CORE(tag##_down_core, "stp x20, x19, [sp, #0x10]\n", "ldp x20, x19, [sp, #0x10]\n", \
              "w19", FILTER_WORK(LOADS, SERIES, BESIDES));                                 \
  FILTER_CORE(tag##_up_core, "stp x19, x20, [sp, #0x10]\n", "ldp x19, x20, [sp, #0x10]\n", \
              "w19", FILTER_WORK(LOADS, SERIES, BESIDES));                                 \
  FILTER_WRAPPER(tag##_none, tag##_none_core);                                             \
  FILTER_WRAPPER(tag##_single, tag##_single_core);                                         \
  FILTER_WRAPPER(tag##_down, tag##_down_core);                                             \
  FILTER_WRAPPER(tag##_up, tag##_up_core)

// Every filter has 50 multiplications: the 7 of the tree, of which 3 are in
// series, and the two counts given here.
LIGHT(10);
LIGHT(20);
FILTER(eight_6, LOADS8, 3, 40);
FILTER(eight_16, LOADS8, 13, 30);
FILTER(eight_26, LOADS8, 23, 20);
FILTER(two_16, LOADS2, 13, 30);

// --- the loops: the summing loop of the harness with its four variables in
// named registers. x0: the callee, x1: the inputs (64 bytes a call), x2: the
// number of calls. The sum is the return value.
#define LOOP(name, SUM, POINTER, COUNT, CALLEE)                                            \
  extern "C" long long name(Callee, const double*, std::size_t);                           \
  __asm__(".text\n.p2align 8\n.globl " SYM(name) "\n" SYM(name) ":\n"                      \
          "stp x29, x30, [sp, #-64]!\nmov x29, sp\nstp x19, x20, [sp, #16]\n"              \
          "stp x21, x22, [sp, #32]\nstp x23, x24, [sp, #48]\n"                             \
          "mov " CALLEE ", x0\nmov " POINTER ", x1\nmov " COUNT ", x2\nmov " SUM ", #0\n"  \
          "b 1f\n.p2align 8\n1:\n"                                                         \
          "add x1, " POINTER ", #16\nmov x0, " POINTER "\nadd x3, " POINTER ", #48\n"      \
          "add x2, " POINTER ", #32\nblr " CALLEE "\n"                                     \
          "fcmpe d0, #0.0\ncset w0, gt\ncset w1, mi\nsub w0, w0, w1\n"                     \
          "add " SUM ", " SUM ", w0, sxtw\nsubs " COUNT ", " COUNT ", #1\n"                \
          "add " POINTER ", " POINTER ", #64\nb.ne 1b\n"                                   \
          "mov x0, " SUM "\nldp x19, x20, [sp, #16]\nldp x21, x22, [sp, #32]\n"            \
          "ldp x23, x24, [sp, #48]\nldp x29, x30, [sp], #64\nret\n")
LOOP(loop_apart, "x21", "x19", "x20", "x22");
LOOP(loop_next, "x19", "x20", "x21", "x22");
LOOP(loop_next_other_way, "x20", "x19", "x21", "x22");

namespace {

struct Row {
  const char* what;
  Callee none, single, down, up;
};

#define LIGHT_ROW(N) {"3 loads, " #N " multiplications in series", light_none_##N, light_single_##N, \
                      light_down_##N, light_up_##N}
#define FILTER_ROW(text, tag) {text, tag##_none, tag##_single, tag##_down, tag##_up}
const Row ROWS[] = {
    LIGHT_ROW(10),
    LIGHT_ROW(20),
    FILTER_ROW("behind a wrapper: 8 loads, 6 in series, 44 besides", eight_6),
    FILTER_ROW("behind a wrapper: 8 loads, 16 in series, 34 besides", eight_16),
    FILTER_ROW("behind a wrapper: 8 loads, 26 in series, 24 besides", eight_26),
    FILTER_ROW("behind a wrapper: 2 loads, 16 in series, 34 besides", two_16),
};

struct Column {
  const char* what;
  Callee Row::*callee;
  Loop loop;
};
const Column COLUMNS[] = {
    {"no register saved", &Row::none, loop_apart},
    {"`str`, `str`: sum `x19`, pointer `x20`", &Row::single, loop_next},
    {"`stp x20, x19`: sum `x19`, pointer `x20`", &Row::down, loop_next},
    {"`stp x19, x20`: pointer `x19`, count `x20`, sum `x21`", &Row::up, loop_apart},
    {"`stp x19, x20`: sum `x19`, pointer `x20`", &Row::up, loop_next},
    {"`stp x19, x20`: sum `x20`, pointer `x19`", &Row::up, loop_next_other_way},
};

}  // namespace

int main(int argc, char** argv) {
  const bool check = argc > 1 && std::strcmp(argv[1], "--check") == 0;
  if (argc > 1 && !check) {
    std::fprintf(stderr, "usage: save_pair_probe [--check]\n");
    return 2;
  }
  const std::size_t calls = check ? 4096 : 65536, passes = 9;
  // Inputs near one: the product of N + 7 of them neither overflows nor
  // underflows, and its comparison with one more has both signs.
  std::vector<double> inputs(calls * 8);
  std::uint64_t state = 88172645463325252ull;
  for (double& value : inputs) {
    state ^= state << 13, state ^= state >> 7, state ^= state << 17;
    value = 0.99 + 0.02 * static_cast<double>(state >> 11) / 9007199254740992.0;
  }
  if (check) {
    int failed = 0;
    for (const Row& row : ROWS) {
      const long long expected = COLUMNS[0].loop(row.*COLUMNS[0].callee, inputs.data(), calls);
      bool same = true;
      for (const Column& column : COLUMNS) {
        same = same && column.loop(row.*column.callee, inputs.data(), calls) == expected;
      }
      // A sum that is the number of calls, or its negative, is no test.
      const bool both_signs = expected > -static_cast<long long>(calls) / 2 &&
                              expected < static_cast<long long>(calls) / 2;
      std::printf("%s: the sum of %zu signs is %lld in %s\n", row.what, calls, expected,
                  !same ? "the first column and NOT in every other" : !both_signs
                      ? "every column, and NOT a sum of both signs" : "every column");
      failed += !same || !both_signs;
    }
    std::printf(failed ? "FAILED\n" : "OK: every callee of a row returns the same signs to "
                                      "every loop\n");
    return failed ? 1 : 0;
  }
  const shewchuk_bench::CounterInfo& info = shewchuk_bench::counters_init(false);
  if (!info.has_cycles) {
    std::printf("SKIPPED: no cycle counter (%s)\n", info.fallback_reason.c_str());
    return 77;
  }
  shewchuk_bench::request_performance_cores();
  std::printf("CPU cycles per call: the fastest of %zu passes of %zu calls on a performance "
              "core, each behind a pass that is not timed.\n\n| the callee |",
              passes, calls);
  for (const Column& column : COLUMNS) std::printf(" %s |", column.what);
  std::printf("\n|---|");
  for (std::size_t i = 0; i < sizeof COLUMNS / sizeof COLUMNS[0]; i++) std::printf("--:|");
  std::printf("\n");
  bool measured = true;
  for (const Row& row : ROWS) {
    std::printf("| %s |", row.what);
    for (const Column& column : COLUMNS) {
      double best = 0;
      for (std::size_t pass = 0; pass < passes; pass++) {
        shewchuk_bench::wait_for_performance_core(0.999);
        column.loop(row.*column.callee, inputs.data(), calls);
        const shewchuk_bench::CounterSample before = shewchuk_bench::counters_read();
        column.loop(row.*column.callee, inputs.data(), calls);
        const shewchuk_bench::CounterSample after = shewchuk_bench::counters_read();
        const double cycles = static_cast<double>(after.cycles - before.cycles);
        if (info.has_core_type &&
            static_cast<double>(after.pcore_cycles - before.pcore_cycles) < 0.999 * cycles) {
          continue;  // not on a performance core
        }
        const double per_call = cycles / static_cast<double>(calls);
        if (best == 0 || per_call < best) best = per_call;
      }
      if (best == 0) {
        measured = false;
        std::printf(" - |");
      } else {
        std::printf(" %.1f |", best);
      }
    }
    std::printf("\n");
  }
  if (!measured) {
    std::printf("\nNOTE: a cell without a number had no pass on a performance core.\n");
    return 3;
  }
  return 0;
}
