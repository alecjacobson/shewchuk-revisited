// Where the harness puts its own timed loops, the stack of the timed calls
// and its buffers, so that none of them can move a row. See
// docs/benchmarking.md, "The harness's own placement".
//
// On the Apple M4 three addresses that are none of the predicate's decide a
// part of what a call costs in this harness:
//
//   1. Where the timed loop lies. A 4 KiB boundary that cuts the loop costs a
//      whole cycle per call, and the branch that closes it costs a tenth of a
//      cycle as the first instruction of a 64-byte line or as the last one in
//      front of a 4 KiB boundary. So every timed loop is a function of its
//      own (SHEWCHUK_BENCH_TIMED_LOOP) whose loop starts at a fixed place in
//      a block of LOOP_ALIGNMENT bytes (SHEWCHUK_BENCH_LOOP_HEAD): whatever
//      is linked in front of it moves it by whole blocks, a 4 KiB boundary
//      can only stand between two blocks, and where the loop's branches lie
//      in their 64-byte lines is the same in every link.
//      tools/check_loop_placement.py reads that in the built harness.
//   2. Where the stack of the timed calls lies. The path of the program, its
//      arguments and its environment stand on the stack of the process, and
//      the system adds strings of a random length, so the frames of the
//      predicates lie somewhere else in every process, and rows of the slow
//      stages follow: by 1% with the place of the stack pointer in a 64-byte
//      line, and by up to 80% at single places where a page boundary lies in
//      a frame of the integer stage. SHEWCHUK_BENCH_PLACE_STACK(), in the
//      function that holds a timed loop, takes a block from the stack so
//      that the stack pointer stands at a chosen offset from a multiple of
//      PLACEMENT_PERIOD: every timed call is made with it there.
//   3. Where the inputs lie. PlacedBuffer is memory whose first byte lies at
//      a chosen offset from a multiple of PLACEMENT_PERIOD, whatever the
//      allocator did before.
//
// And a fourth thing decides whether a timed chunk contains work that is none
// of the predicate's: what the system does with the pages of the inputs
// (issue 141; docs/benchmarking.md, "The pages of the inputs"). macOS takes
// the "referenced" state from pages of a block that a process has just
// touched for the first time, and the next access to such a page, a read by
// a timed loop included, then costs about 3,300 instructions of the kernel,
// counted with the process. So a PlacedBuffer has written every byte of a
// block before it hands it out, and on macOS the block is wired: the system
// does not age wired pages.
#pragma once

#include <cstddef>
#include <cstdint>
#include <new>

#if defined(_MSC_VER) && !defined(__clang__)
#include <malloc.h>
#endif

namespace shewchuk_bench {

// The stack and the buffers are placed relative to multiples of this many
// bytes: a page of macOS on arm64, four pages of 4 KiB.
inline constexpr std::size_t PLACEMENT_PERIOD = 16384;

// The timed loops are placed relative to multiples of this many bytes. The
// longest of them is shorter, so a loop lies inside one block.
inline constexpr std::size_t LOOP_ALIGNMENT = 256;

// The placement of a process: what was asked for (the defaults, or the
// options --stack-offset and --input-offset of bench_predicates) and what the
// timed loops found.
struct Placement {
  // Bytes from a multiple of PLACEMENT_PERIOD up to the stack pointer of
  // every timed call. A multiple of 16, below PLACEMENT_PERIOD.
  std::size_t stack_offset = 0;
  // Bytes from a multiple of PLACEMENT_PERIOD up to the first case of a
  // chunk (of the first chunk of a batch, where chunks are produced several
  // at a time). A multiple of 8, below PLACEMENT_PERIOD.
  std::size_t input_offset = 0;
  // Written by SHEWCHUK_BENCH_PLACE_STACK(): how often a stack was placed,
  // how often the stack pointer did not end up at stack_offset (a compiler
  // whose alloca() takes more than it is asked for, by an amount that
  // changes), and where it stood the last time, modulo PLACEMENT_PERIOD.
  long stack_placements = 0, stack_misses = 0;
  std::size_t stack_at = 0;
  // Written by note_inputs(): how often inputs were handed to a timed loop,
  // how often their first case did not lie at input_offset, and where it lay
  // the last time, modulo PLACEMENT_PERIOD.
  long input_placements = 0, input_misses = 0;
  std::size_t input_at = 0;
  // Written by note_table() and note_lists(): the same for the two smaller
  // blocks that the loops of other modes read and write, the table of places
  // of a latency loop and the two lists of a branching loop. Both lie on a
  // multiple of PLACEMENT_PERIOD: a miss is a place that is none.
  long table_placements = 0, table_misses = 0;
  std::size_t table_at = 0;
  long lists_placements = 0, lists_misses = 0;
  std::size_t lists_at = 0;
};
inline Placement g_placement;

// Notes where the inputs that a timed loop is about to read start: `first`
// is the first case of a chunk, or of the first chunk of a batch where
// chunks are produced several at a time (the chunks of a batch lie one
// behind the other). The harness calls it with the address it hands to the
// loop, not with what it asked the buffer for, so that its results say
// where the inputs lay and not where they were meant to.
inline void note_inputs(const void* first) {
  g_placement.input_at = reinterpret_cast<std::uintptr_t>(first) % PLACEMENT_PERIOD;
  g_placement.input_placements++;
  if (g_placement.input_at != g_placement.input_offset) g_placement.input_misses++;
}

// The same for the table of places of latency mode (`first` is the place of
// the first case of a batch, as the latency loop gets it) and for the two
// lists of the branching loops (`first` is what such a loop gets).
inline void note_table(const void* first) {
  g_placement.table_at = reinterpret_cast<std::uintptr_t>(first) % PLACEMENT_PERIOD;
  g_placement.table_placements++;
  if (g_placement.table_at != 0) g_placement.table_misses++;
}
inline void note_lists(const void* first) {
  g_placement.lists_at = reinterpret_cast<std::uintptr_t>(first) % PLACEMENT_PERIOD;
  g_placement.lists_placements++;
  if (g_placement.lists_at != 0) g_placement.lists_misses++;
}

// --- 1. The timed loops -----------------------------------------------------

// In front of the definition of a function that holds one timed loop.
#if defined(_MSC_VER) && !defined(__clang__)
#define SHEWCHUK_BENCH_TIMED_LOOP __declspec(noinline)
#else
#define SHEWCHUK_BENCH_TIMED_LOOP __attribute__((noinline))
#endif

// Right in front of a timed loop, which is written as do { } while: the
// statement ends SLOT instructions behind a multiple of LOOP_ALIGNMENT
// bytes, and the loop follows. The arguments are the variables the loop
// reads and writes ("+r"(variable), ...): they pass through the statement,
// so the compiler has all of them in registers in front of it and computes
// none of them behind it, between the boundary and the loop.
//
// Where the loop's first instruction then lies is the same in every link,
// and it is SLOT instructions behind the boundary only where the compiler
// puts nothing in between. The clangs put a constant or a branch to the
// block that runs first in front of the longer loops (SLOT 6: the loop at +6
// or +7). GCC 16 aligns the head of a loop to 32 bytes by itself where that
// takes at most 15 bytes of padding (".p2align 5,,15", read in its assembly
// of the summing loop): with SLOT 0 and 4 the loop starts at +0 and +4, with
// SLOT 5 and 6 at +8, and its longer loops, with SLOT 6, at +7 or +8. The
// check reads where the loop lies in the built harness, not SLOT.
//
// What it emits: a branch to the boundary (over the padding, which is
// therefore never executed), then SLOT instructions that do nothing. The
// branch is how the check finds the loop in a program: no compiler branches
// to the next instruction, or over padding alone, by itself.
//
// An assembler directive, so for GCC and clang, and for the two 64-bit
// targets (a 64-bit sum does not fit one register of 32-bit x86). Elsewhere,
// and with SHEWCHUK_BENCH_UNPLACED_LOOPS (the negative control of the check),
// the loops lie where the compiler puts them, and the harness says so in
// every result.
#if !defined(SHEWCHUK_BENCH_UNPLACED_LOOPS) && (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__x86_64__))
#define SHEWCHUK_BENCH_LOOPS_PLACED 1
#if defined(__aarch64__)
#define SHEWCHUK_BENCH_JUMP "b"
#else
#define SHEWCHUK_BENCH_JUMP "jmp"
#endif
#define SHEWCHUK_BENCH_LOOP_HEAD(SLOT, ...) SHEWCHUK_BENCH_LOOP_HEAD_AT(SLOT, __VA_ARGS__)
#define SHEWCHUK_BENCH_LOOP_HEAD_AT(SLOT, ...)                                              \
  __asm__ volatile(SHEWCHUK_BENCH_JUMP " 1f\n.p2align 8\n1:\n.rept " #SLOT "\nnop\n.endr"   \
                   : __VA_ARGS__)
#else
#define SHEWCHUK_BENCH_LOOPS_PLACED 0
#define SHEWCHUK_BENCH_LOOP_HEAD(SLOT, ...) (void)0
#endif

// In the summing loop of the standard suite, behind the call and in front of
// the statement that advances the pointer to the inputs: the pointer passes
// through this statement, so the compiler cannot advance it in front of the
// call. With clang for arm64 the statement is one instruction that does
// nothing; with GCC it emits none.
//
// What it is for is the number of instructions between the return of the
// call and the branch that closes the loop: eight, with each of the three
// compilers of docs/benchmarking.md. With seven, rows of orient2d whose
// calls reach the slow stages read one of several values, differently from
// process to process (GCC 16: stage_C 27.5 or 27.8 cycles, and mix_grid and
// degenerate_lattice; LLVM 22: stage_C 26.1 to 26.3 in a quarter of the
// processes, which the loop of the harness before never read, and two
// groups of mix_grid with both clangs); with eight or nine they read one,
// and the rows of the first test a tenth of a cycle more (4.21 for 4.11).
// Measured on the Apple M4, with six loops
// around GCC's library and with the clangs' loop with and without the
// instruction: it is the number that decides, not where the pointer is
// advanced (docs/benchmarking.md, "The harness's own placement").
//
// GCC 16 advances the pointer in front of the call if nothing stops it (the
// pointer lives in a register that the callee saves, so the addition can
// stand on either side), and its loop then has seven instructions behind the
// call: with the statement it has eight. The two clangs advance the pointer
// behind the call by themselves and have seven with an empty statement: the
// instruction that does nothing is their eighth. tools/check_loop_placement.py
// counts the instructions in the built harness, for every compiler. For
// other targets the loop is what the compiler writes: nothing was measured
// there.
#if defined(__clang__) && defined(__aarch64__)
#define SHEWCHUK_BENCH_BEHIND_THE_CALL(pointer) __asm__ volatile("nop" : "+r"(pointer))
#elif defined(__GNUC__) || defined(__clang__)
#define SHEWCHUK_BENCH_BEHIND_THE_CALL(pointer) __asm__ volatile("" : "+r"(pointer))
#else
#define SHEWCHUK_BENCH_BEHIND_THE_CALL(pointer) (void)0
#endif

// The registers of the summing loop of the standard suite.
//
// The loop keeps four values across its call: the pointer to the inputs, the
// number of calls left, the sum of the signs and the predicate. Which
// registers they live in is the compiler's choice, and it is part of what a
// row reads for every function that saves registers of its caller
// (docs/benchmarking.md, "The registers of the summing loop"; issue #143;
// measured on the Apple M4). Such a function stores the caller's registers at
// its entry and loads them at its exit, so the values of the loop pass
// through its frame on every call. Where the function stores two registers
// with one instruction as GCC writes it, the lower register first
// (`stp x19, x20`), and the loop keeps its sum in one of the two and its
// pointer in the other, the pointer that the loop gets back is not known
// before the sum that was stored with it, and the sum not before the result
// of the call before: two calls are under way at a time. GCC 16's
// Indirect_Predicates incircle, which saves that pair on the path of its
// first filter, reads 39.8 cycles on random points that way and 13.6 with
// the two in registers of different pairs, with the same instructions. This
// library's first filters save no register and read the same either way; of
// its rows behind them, one reads 6% more with GCC.
//
// The harness measures calls that do not wait for each other (kernel.h,
// Mode::Throughput), so its sum and its pointer must not be the two registers
// of one pair. The compilers of docs/benchmarking.md keep them apart by
// themselves, and tools/check_loop_placement.py reads the registers in the
// built harness (the test bench.loop_placement): a compiler or a change of
// the loop that puts them into one pair fails it. Nothing here names a
// register for that build.
//
// SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER builds the other condition, to measure
// it: the four variables in named registers, the sum in x19 and the pointer
// in x20, which is where GCC 16 had them in the harness before the loops got
// their place. The instructions of the loop are the same but for the
// registers (and, with GCC, the two that close the loop: a subtraction and a
// branch on the register where it has one subtraction that sets the flags).
// A result of such a build says so ("timed_loops" under "placement"), the
// check refuses its four summing loops (negative_control.loop_registers
// requires that), and tools/check_results.py refuses its files among the
// committed results. For arm64 with GCC or clang, which is where the
// registers have these names. A compiler need not keep a named variable in
// its register outside the statements that use it: the control reads the
// registers in the built loops and assumes nothing.
#if defined(SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER)
#if !((defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__))
#error "SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER names registers of arm64 and needs GCC or clang"
#endif
#define SHEWCHUK_BENCH_REGISTER_OF_SUM "x19"
#define SHEWCHUK_BENCH_REGISTER_OF_POINTER "x20"
#define SHEWCHUK_BENCH_REGISTER_OF_COUNT "x21"
#define SHEWCHUK_BENCH_REGISTER_OF_PREDICATE "x22"
#define SHEWCHUK_BENCH_SUMMING_VARIABLE(type, name, WHICH, value)                            \
  register type name __asm__(SHEWCHUK_BENCH_REGISTER_OF_##WHICH) = (value)
#else
#define SHEWCHUK_BENCH_SUMMING_VARIABLE(type, name, WHICH, value) type name = (value)
#endif

// What a result says about its timed loops ("timed_loops" under "placement"):
// where they lie, and the registers of the summing loops if a build named
// them.
#if defined(SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER)
#define SHEWCHUK_BENCH_REGISTERS_SAY                                                         \
  "; SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER: the summing loops of the standard suite keep "      \
  "their sum in x19 and their pointer in x20"
#else
#define SHEWCHUK_BENCH_REGISTERS_SAY ""
#endif
#if SHEWCHUK_BENCH_LOOPS_PLACED
#define SHEWCHUK_BENCH_TIMED_LOOPS_SAY                                                       \
  "each at a fixed place in a block of 256 bytes" SHEWCHUK_BENCH_REGISTERS_SAY
#else
#define SHEWCHUK_BENCH_TIMED_LOOPS_SAY "where the compiler put them" SHEWCHUK_BENCH_REGISTERS_SAY
#endif

// --- 2. The stack -----------------------------------------------------------

#if defined(_MSC_VER) && !defined(__clang__)
#define SHEWCHUK_BENCH_STACK_BLOCK(size) _alloca(size)
#else
#define SHEWCHUK_BENCH_STACK_BLOCK(size) __builtin_alloca(size)
#endif

// Takes `size` bytes from the stack of the function it stands in and stores
// in `where` (a std::uintptr_t) where the stack pointer stands then. With
// GCC and clang for arm64 and x86-64 the stack pointer is read; elsewhere
// the block itself stands for it, which is where the stack pointer is when a
// compiler keeps nothing below what alloca() returns.
//
// SHEWCHUK_BENCH_STACK_OFFSET_IS_EXACT says whether a call of the loop is
// made with the stack pointer at the place that is stored here. It is where
// the stack pointer is read, but for Windows on x86-64: a caller there keeps
// room for the arguments of the callee below its stack pointer (32 bytes, 48
// with a fifth argument), so a predicate is called that much below the
// place. That is the same distance in every process, so the path, the
// arguments and the environment still move nothing; the offset itself is
// then not what a predicate finds, and bench.stack_placement does not judge
// it (it prints the distance).
#if (defined(__GNUC__) || defined(__clang__)) && defined(__aarch64__)
#define SHEWCHUK_BENCH_STACK_OFFSET_IS_EXACT 1
#define SHEWCHUK_BENCH_TAKE_STACK(where, size)                                               \
  do {                                                                                       \
    *static_cast<volatile char*>(SHEWCHUK_BENCH_STACK_BLOCK(size)) = 0;                      \
    __asm__ volatile("mov %0, sp" : "=r"(where));                                            \
  } while (false)
#elif (defined(__GNUC__) || defined(__clang__)) && defined(__x86_64__)
#if defined(_WIN32)
#define SHEWCHUK_BENCH_STACK_OFFSET_IS_EXACT 0
#else
#define SHEWCHUK_BENCH_STACK_OFFSET_IS_EXACT 1
#endif
#define SHEWCHUK_BENCH_TAKE_STACK(where, size)                                               \
  do {                                                                                       \
    *static_cast<volatile char*>(SHEWCHUK_BENCH_STACK_BLOCK(size)) = 0;                      \
    __asm__ volatile("mov %%rsp, %0" : "=r"(where));                                         \
  } while (false)
#else
#define SHEWCHUK_BENCH_STACK_OFFSET_IS_EXACT 0
#define SHEWCHUK_BENCH_TAKE_STACK(where, size)                                               \
  do {                                                                                       \
    (where) = reinterpret_cast<std::uintptr_t>(SHEWCHUK_BENCH_STACK_BLOCK(size));            \
    *reinterpret_cast<volatile char*>(where) = 0;                                            \
  } while (false)
#endif

// In a function that holds a timed loop, in front of the loop: takes blocks
// from the stack until the stack pointer stands g_placement.stack_offset
// bytes above a multiple of PLACEMENT_PERIOD. Every call of the loop is then
// made with the stack pointer at that offset: the predicate's own frame
// starts there on arm64, and 8 bytes below on x86-64, behind the return
// address. The blocks are the function's own and go when it returns: at most
// three of up to PLACEMENT_PERIOD + 64 bytes each, and a first of 16 bytes.
//
// One block is enough where alloca() takes what it is asked for. A second
// and a third attempt exist for a compiler whose alloca() takes more (GCC
// rounds up, and a sanitizer adds red zones): each allows for what the one
// before took besides its block. A placement that still ends elsewhere is
// counted (stack_misses), and the harness says so in its results.
#define SHEWCHUK_BENCH_PLACE_STACK()                                                         \
  do {                                                                                       \
    std::uintptr_t at_;                                                                      \
    SHEWCHUK_BENCH_TAKE_STACK(at_, 16);                                                      \
    std::size_t besides_ = 0;                                                                \
    for (int attempt_ = 0; attempt_ < 3 && at_ % ::shewchuk_bench::PLACEMENT_PERIOD !=       \
                                               ::shewchuk_bench::g_placement.stack_offset;   \
         attempt_++) {                                                                       \
      std::size_t down_ = (at_ - ::shewchuk_bench::g_placement.stack_offset - besides_) %    \
                          ::shewchuk_bench::PLACEMENT_PERIOD;                                \
      if (down_ < 64) down_ += ::shewchuk_bench::PLACEMENT_PERIOD;                           \
      std::uintptr_t next_;                                                                  \
      SHEWCHUK_BENCH_TAKE_STACK(next_, down_);                                               \
      besides_ = at_ - next_ - down_;                                                        \
      at_ = next_;                                                                           \
    }                                                                                        \
    ::shewchuk_bench::g_placement.stack_placements++;                                        \
    ::shewchuk_bench::g_placement.stack_at = at_ % ::shewchuk_bench::PLACEMENT_PERIOD;       \
    if (::shewchuk_bench::g_placement.stack_at != ::shewchuk_bench::g_placement.stack_offset) { \
      ::shewchuk_bench::g_placement.stack_misses++;                                          \
    }                                                                                        \
  } while (false)

// --- 3. The buffers ---------------------------------------------------------

// What a timed loop is handed has been written by the harness before the
// first timed batch, every byte of it, and where the system ages the pages of
// a process by taking their "referenced" state away, it is kept from doing
// that to these pages (issue 141; docs/benchmarking.md, "The pages of the
// inputs").
//
// What happens otherwise, measured on macOS 26 on the Apple M4
// (bench/page_aging.cpp). A page that a process touches for the first time is
// a new page of the system's, and the system takes the "referenced" state
// from such pages within a fraction of a second: from a third to a half of
// the pages of a new block of 64 MB in eight processes of eight on a busy
// machine, and at other moments from none. The next access to such a page, a
// read included, traps into the kernel, which costs about 3,300 instructions
// that the counters of the harness count with the process, and no page fault
// is counted for it. A Delaunay stream is written a batch of up to 64 MB at
// a time and then read chunk by chunk by the timed loops: with a block that
// was new, the first write of a page was the generator's, and the trap was
// taken by the timed read.
//
// Writing the block when it is taken moves the first touch in front of the
// generator, whose write then takes most of the traps. It does not take all
// of them: the system takes the state from some pages later, behind the
// generator's write, and the harness whose std::vector wrote zeros had the
// effect in single processes. Wired pages are not aged at all. So a block is
//
//   written  every byte of it, with BUFFER_FILL, on every system. That is
//            also what a test can read back (bench.buffer_placement): new
//            memory from the system reads as zeros, so a block that was not
//            written does not read as BUFFER_FILL;
//   wired    on macOS, with mlock(), in front of the write. If the system
//            refuses, the process stops with a message: a result says that
//            its buffers were wired (SHEWCHUK_BENCH_BUFFERS), and nothing is
//            measured otherwise. Not on other systems: Linux counts
//            user-mode instructions only and ages pages without a trap where
//            the processor sets the access flag itself, and an unprivileged
//            process may wire 8 MB or less there.
//
// The code that takes a block is not in this header but in buffers.cpp, out
// of line, and in the program it lies behind all other code
// (bench/CMakeLists.txt, "The code that lies behind all other code"): what
// it adds must not move the timed loops or the library, which lie behind the
// driver (section 1 above). take_block() and release_block() take the
// arguments of the allocator's aligned operator new and operator delete,
// which PlacedBuffer called before, so that a compiler makes the same code
// of the driver.
inline constexpr unsigned char BUFFER_FILL = 0xA5;
// Not zero: new memory from the system reads as zeros, and a test that
// compared a block with zeros would pass on one that was never written.
static_assert(BUFFER_FILL != 0);
// What every result says of the buffers ("buffers" under "placement").
#if defined(__APPLE__)
#define SHEWCHUK_BENCH_WIRES_BUFFERS 1
#define SHEWCHUK_BENCH_BUFFERS "written and wired when taken"
#else
#define SHEWCHUK_BENCH_WIRES_BUFFERS 0
#define SHEWCHUK_BENCH_BUFFERS "written when taken"
#endif

// `bytes` bytes that start on a multiple of `alignment`, every one of them
// BUFFER_FILL, and wired where SHEWCHUK_BENCH_WIRES_BUFFERS says so. Never
// null (std::bad_alloc); if the system refuses to wire the block, the process
// ends with a message and exit status 1.
[[nodiscard]] void* take_block(std::size_t bytes, std::align_val_t alignment);
// Gives a block of take_block() back.
void release_block(void* block, std::align_val_t alignment) noexcept;
// Whether a block of take_block() is wired (false for null).
bool block_is_wired(const void* block);
// How many blocks the process has taken so far.
long blocks_taken();

// Memory for objects of a trivial type T whose first byte lies `offset` bytes
// behind a multiple of PLACEMENT_PERIOD. Every byte of it is BUFFER_FILL when
// it is taken, and it is wired where SHEWCHUK_BENCH_WIRES_BUFFERS says so.
template <class T>
class PlacedBuffer {
 public:
  PlacedBuffer() = default;
  PlacedBuffer(const PlacedBuffer&) = delete;
  PlacedBuffer& operator=(const PlacedBuffer&) = delete;
  ~PlacedBuffer() { release(); }

  // Room for at least `size` objects at `offset` (a multiple of alignof(T),
  // below PLACEMENT_PERIOD). What the buffer held is not kept: a buffer that
  // is large enough keeps its memory and what stands in it, and new memory
  // is BUFFER_FILL in every byte. The memory is released before it is taken
  // again: never two buffers at once.
  void reserve(std::size_t size, std::size_t offset) {
    if (size <= size_ && offset == offset_) return;
    release();
    block_ = take_block(size * sizeof(T) + PLACEMENT_PERIOD, std::align_val_t{PLACEMENT_PERIOD});
    data_ = reinterpret_cast<T*>(static_cast<char*>(block_) + offset);
    size_ = size;
    offset_ = offset;
  }
  T* data() { return data_; }
  const T* data() const { return data_; }
  std::size_t size() const { return size_; }
  // Whether the system wired the memory of the buffer.
  bool wired() const { return block_is_wired(block_); }

 private:
  void release() {
    if (block_) release_block(block_, std::align_val_t{PLACEMENT_PERIOD});
    block_ = nullptr;
    data_ = nullptr;
    size_ = 0;
  }
  void* block_ = nullptr;
  T* data_ = nullptr;
  std::size_t size_ = 0, offset_ = 0;
};

}  // namespace shewchuk_bench
