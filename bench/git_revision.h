// The revision a benchmark was built from, for the "context" of every result.
//
// Data, not code. The two values are defined in git_revision.cpp, the only
// translation unit of bench_predicates that sees the generated header
// bench_git_revision.h, as objects of a fixed size. No instruction of the
// harness depends on the revision string, so two builds that differ in
// nothing else (a build in a checkout, which records the 40 characters of a
// commit, and a build of an exported tree, which records "unknown" or what it
// is told to) have every function and every object at the same address: the
// test bench.revision_moves_nothing links the harness with another string and
// compares. When the string was compiled into bench_predicates.cpp, its
// length decided how the compiler built it, the code behind it lay 4 bytes
// further on for the 40 characters of a commit than for 8, and a timed loop
// stood on a 4 KiB boundary in the one build and not in the other
// (docs/benchmarking.md, "The harness's own placement").
#pragma once

#include <cstddef>

namespace shewchuk_bench {

// A revision string has at most this many characters less one. A longer one
// (SHEWCHUK_BENCH_GIT_REVISION of the CMake cache) does not compile.
inline constexpr std::size_t GIT_REVISION_CAPACITY = 128;

extern const char GIT_REVISION[GIT_REVISION_CAPACITY];
extern const bool GIT_DIRTY;

}  // namespace shewchuk_bench
