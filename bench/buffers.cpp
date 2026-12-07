// The memory of the harness's buffers (PlacedBuffer, placement.h): every
// block is written whole when it is taken, and on macOS it is wired, so that
// no timed chunk contains work of the system on the pages of its inputs.
// placement.h says why, and docs/benchmarking.md, "The pages of the inputs".
//
// Out of line, and in the program behind all other code (bench/CMakeLists.txt,
// "The code that lies behind all other code"). The timed loops and the
// library lie behind the driver in the program, and what the driver's code
// grows or shrinks by can move them by a block of 256 bytes or by more
// (docs/benchmarking.md, "The harness's own placement"). With the code here,
// the driver calls take_block() and release_block() where it called the
// allocator, with the same arguments.
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "placement.h"

#if SHEWCHUK_BENCH_WIRES_BUFFERS
#include <sys/mman.h>
#endif

namespace shewchuk_bench {
namespace {

// The blocks that are taken now: the harness has three buffers, and a test
// has a few more.
struct Block {
  void* memory = nullptr;
  std::size_t bytes = 0;
  bool wired = false;
};
const int MAX_BLOCKS = 16;
Block g_blocks[MAX_BLOCKS];
long g_taken = 0;

Block* find_block(const void* memory) {
  for (Block& block : g_blocks) {
    if (block.memory == memory) return &block;
  }
  return nullptr;
}

}  // namespace

void* take_block(std::size_t bytes, std::align_val_t alignment) {
  Block* const block = find_block(nullptr);
  if (!block) throw std::bad_alloc();  // more buffers at once than MAX_BLOCKS
  void* const memory = ::operator new(bytes, alignment);
  bool wired = false;
#if SHEWCHUK_BENCH_WIRES_BUFFERS
  // In front of the write: the pages are then wired when they are first
  // touched, and are never on one of the queues from which the system ages.
  if (mlock(memory, bytes) != 0) {
    std::fprintf(stderr,
                 "ERROR: the system refused to wire %zu bytes for a buffer of the benchmark "
                 "harness (mlock: %s). The harness wires the memory that its timed loops read "
                 "and write, so that the system does not age its pages while they are timed "
                 "(docs/benchmarking.md, \"The pages of the inputs\"), and measures nothing "
                 "otherwise. See `ulimit -l` and the sysctl vm.user_wire_limit.\n",
                 bytes, std::strerror(errno));
    std::exit(1);
  }
  wired = true;
#endif
  std::memset(memory, BUFFER_FILL, bytes);
  g_taken++;
  *block = {memory, bytes, wired};
  return memory;
}

void release_block(void* memory, std::align_val_t alignment) noexcept {
  if (!memory) return;
  if (Block* const block = find_block(memory)) {
#if SHEWCHUK_BENCH_WIRES_BUFFERS
    if (block->wired) munlock(memory, block->bytes);
#endif
    *block = Block{};
  }
  ::operator delete(memory, alignment);
}

bool block_is_wired(const void* memory) {
  const Block* const block = memory ? find_block(memory) : nullptr;
  return block && block->wired;
}

long blocks_taken() { return g_taken; }

}  // namespace shewchuk_bench
