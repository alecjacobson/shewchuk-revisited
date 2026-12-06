#include "git_revision.h"

#include "bench_git_revision.h"

// The control of the test bench.revision_moves_nothing: the same harness with
// a revision string of another length (the empty one, which no build
// records: without a revision the string is "unknown").
#ifdef SHEWCHUK_BENCH_OTHER_REVISION
#undef SHEWCHUK_BENCH_GIT_REVISION
#define SHEWCHUK_BENCH_GIT_REVISION ""
#endif

namespace shewchuk_bench {

// A string of GIT_REVISION_CAPACITY characters or more is an error here: it
// does not fit the array.
const char GIT_REVISION[GIT_REVISION_CAPACITY] = SHEWCHUK_BENCH_GIT_REVISION;
const bool GIT_DIRTY = SHEWCHUK_BENCH_GIT_DIRTY;

}  // namespace shewchuk_bench
