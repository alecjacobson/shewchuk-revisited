// shewchuk_orient2d() starts on a 64-byte boundary.
//
// src/predicates.cpp promises it (SHEWCHUK_ALIGNED_ENTRY, with the reason;
// docs/benchmarking.md, "Link placement"): where the entry of orient2d lies
// relative to a 4 KiB boundary decides whether a call takes four cycles or
// five on the Apple M4, and behind an entry on a 64-byte boundary it no
// longer does. The promise is made by an attribute on the definition, so it
// has to hold wherever the linker puts the function. This test reads the
// addresses the function has in this program.
//
//   test_entry_alignment shipped   the library as the project's build makes
//                                  it, and the three other builds of the same
//                                  source that the tests link (the hooked
//                                  build, the one without the integer stage,
//                                  the portable one)
//   test_entry_alignment lto       the copies compiled with link-time
//                                  optimization, one with a consumer's flags
//                                  in front of the project's (-O3 -ffast-math),
//                                  and linked into this program by a
//                                  link-time-optimized link (tests/CMakeLists.txt,
//                                  shewchuk_predicates_lto_exact and _contracted)
//
// Several builds, because one address proves little: without the attribute
// the linker still puts an entry on a 64-byte boundary now and then (one
// placement in 16 with clang, one in 4 with GCC), and a single such accident
// would pass. Every build of the source in the program has to be aligned.
//
// Exit status 0: every entry is on a 64-byte boundary. 1: one is not. 77
// (skipped): the compiler has no attribute that aligns a function (MSVC), the
// build is instrumented by a sanitizer (which may put data of its own between
// the boundary and the entry), or, for `lto`, the toolchain has no link-time
// optimization.
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "shewchuk/predicates.h"

extern "C" {
double shewchuk_hooked_orient2d(const double*, const double*, const double*);
double shewchuk_expansion_only_orient2d(const double*, const double*, const double*);
double shewchuk_portable_orient2d(const double*, const double*, const double*);
#if SHEWCHUK_HAVE_LTO_COPY
double shewchuk_lto_exact_orient2d(const double*, const double*, const double*);
#endif
#if SHEWCHUK_HAVE_LTO_COPY_CONTRACTED
double shewchuk_lto_contracted_orient2d(const double*, const double*, const double*);
#endif
}

namespace {

// What SHEWCHUK_ALIGNED_ENTRY in src/predicates.cpp asks for.
const std::uintptr_t PROMISED_ALIGNMENT = 64;

using Orient2d = double(const double*, const double*, const double*);

struct Entry {
  const char* name;
  Orient2d* function;
};

// Returns the number of entries that are not on a boundary.
int check(const Entry* entries, int count) {
  int misplaced = 0;
  for (int i = 0; i < count; i++) {
    // Read back through a volatile object: a link-time optimizer that knows
    // the alignment a function asks for must not answer in place of the
    // address the function got.
    volatile std::uintptr_t address = reinterpret_cast<std::uintptr_t>(entries[i].function);
    const std::uintptr_t offset = address % PROMISED_ALIGNMENT;
    std::printf("  %-34s ...%03" PRIxPTR "  %2" PRIuPTR " bytes past a %" PRIuPTR "-byte boundary%s\n",
                entries[i].name, address % 4096, offset, PROMISED_ALIGNMENT,
                offset ? "  <-- NOT ALIGNED" : "");
    misplaced += offset != 0;
  }
  return misplaced;
}

// Why this build promises nothing, or a null pointer if it does.
const char* skip_reason() {
#if !(defined(__GNUC__) || defined(__clang__))
  return "this compiler has no attribute that aligns a function; the entry of orient2d is "
         "where it puts it";
#elif SHEWCHUK_TEST_SANITIZED
  return "a sanitizer build, which may put data of its own between the boundary and the "
         "entry of a function";
#else
  return nullptr;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  const bool shipped = argc == 2 && std::strcmp(argv[1], "shipped") == 0;
  const bool lto = argc == 2 && std::strcmp(argv[1], "lto") == 0;
  if (!shipped && !lto) {
    std::fprintf(stderr, "usage: %s shipped|lto\n", argv[0]);
    return 2;
  }
  if (const char* reason = skip_reason()) {
    std::printf("SKIPPED: %s\n", reason);
    return 77;
  }
  int misplaced = 0, count = 0;
  if (shipped) {
    const Entry entries[] = {
        {"shewchuk_orient2d", &shewchuk_orient2d},
        {"shewchuk_hooked_orient2d", &shewchuk_hooked_orient2d},
        {"shewchuk_expansion_only_orient2d", &shewchuk_expansion_only_orient2d},
        {"shewchuk_portable_orient2d", &shewchuk_portable_orient2d},
    };
    count = static_cast<int>(sizeof entries / sizeof entries[0]);
    std::printf("the shipped library and the test-only builds of its source:\n");
    misplaced = check(entries, count);
  } else {
#if SHEWCHUK_HAVE_LTO_COPY
    const Entry entries[] = {
        {"shewchuk_lto_exact_orient2d", &shewchuk_lto_exact_orient2d},
#if SHEWCHUK_HAVE_LTO_COPY_CONTRACTED
        {"shewchuk_lto_contracted_orient2d", &shewchuk_lto_contracted_orient2d},
#endif
    };
    count = static_cast<int>(sizeof entries / sizeof entries[0]);
    std::printf("the link-time-optimized copies of the library:\n");
    misplaced = check(entries, count);
#else
    std::printf("SKIPPED: this toolchain has no link-time optimization\n");
    return 77;
#endif
  }
  if (misplaced) {
    std::printf("FAILED: %d of the %d entries of orient2d do not start on a %" PRIuPTR
                "-byte boundary\n", misplaced, count, PROMISED_ALIGNMENT);
    return 1;
  }
  std::printf("OK: all %d entries of orient2d start on a %" PRIuPTR "-byte boundary\n", count,
              PROMISED_ALIGNMENT);
  return 0;
}
