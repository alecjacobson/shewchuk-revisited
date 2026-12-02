// The public predicates start on a 64-byte boundary.
//
// src/predicates.cpp promises it (SHEWCHUK_ENTRY_POINT, with the reason;
// docs/benchmarking.md, "Link placement"): where the entry of orient2d lies
// relative to a 4 KiB boundary decides whether a call takes four cycles or
// five on the Apple M4, and behind an entry on a 64-byte boundary it no
// longer does. The promise is made by an attribute on the eight definitions,
// so it has to hold wherever the linker puts them. This test reads the
// addresses the functions have in this program.
//
//   test_entry_alignment shipped   the library as the project's build makes it
//   test_entry_alignment lto       a copy compiled with a consumer's flags in
//                                  front of the project's (-O3 -ffast-math)
//                                  and link-time optimization, and linked
//                                  into this program by a link-time-optimized
//                                  link (tests/CMakeLists.txt,
//                                  shewchuk_predicates_lto_exact)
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

#if SHEWCHUK_HAVE_LTO_COPY
extern "C" {
double shewchuk_lto_exact_orient2d(const double*, const double*, const double*);
double shewchuk_lto_exact_orient3d(const double*, const double*, const double*, const double*);
double shewchuk_lto_exact_incircle(const double*, const double*, const double*, const double*);
double shewchuk_lto_exact_insphere(const double*, const double*, const double*, const double*,
                                   const double*);
int shewchuk_lto_exact_orient2d_sign(const double*, const double*, const double*);
int shewchuk_lto_exact_orient3d_sign(const double*, const double*, const double*, const double*);
int shewchuk_lto_exact_incircle_sign(const double*, const double*, const double*, const double*);
int shewchuk_lto_exact_insphere_sign(const double*, const double*, const double*, const double*,
                                     const double*);
}
#endif

namespace {

// What SHEWCHUK_ENTRY_POINT in src/predicates.cpp asks for.
const std::uintptr_t PROMISED_ALIGNMENT = 64;

struct Entry {
  const char* name;
  std::uintptr_t address;
};

template <typename Function>
Entry entry(const char* name, Function* function) {
  return {name, reinterpret_cast<std::uintptr_t>(function)};
}

// Returns the number of entries that are not on a boundary.
int check(const Entry* entries, int count) {
  int misplaced = 0;
  for (int i = 0; i < count; i++) {
    // Read back through a volatile object: a link-time optimizer that knows
    // the alignment a function asks for must not answer in place of the
    // address the function got.
    volatile std::uintptr_t address = entries[i].address;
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
  return "this compiler has no attribute that aligns a function; the entries of the "
         "predicates are where it puts them";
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
  int misplaced = 0;
  if (shipped) {
    const Entry entries[] = {
        entry("shewchuk_orient2d", &shewchuk_orient2d),
        entry("shewchuk_orient3d", &shewchuk_orient3d),
        entry("shewchuk_incircle", &shewchuk_incircle),
        entry("shewchuk_insphere", &shewchuk_insphere),
        entry("shewchuk_orient2d_sign", &shewchuk_orient2d_sign),
        entry("shewchuk_orient3d_sign", &shewchuk_orient3d_sign),
        entry("shewchuk_incircle_sign", &shewchuk_incircle_sign),
        entry("shewchuk_insphere_sign", &shewchuk_insphere_sign),
    };
    std::printf("the shipped library:\n");
    misplaced = check(entries, static_cast<int>(sizeof entries / sizeof entries[0]));
  } else {
#if SHEWCHUK_HAVE_LTO_COPY
    const Entry entries[] = {
        entry("shewchuk_lto_exact_orient2d", &shewchuk_lto_exact_orient2d),
        entry("shewchuk_lto_exact_orient3d", &shewchuk_lto_exact_orient3d),
        entry("shewchuk_lto_exact_incircle", &shewchuk_lto_exact_incircle),
        entry("shewchuk_lto_exact_insphere", &shewchuk_lto_exact_insphere),
        entry("shewchuk_lto_exact_orient2d_sign", &shewchuk_lto_exact_orient2d_sign),
        entry("shewchuk_lto_exact_orient3d_sign", &shewchuk_lto_exact_orient3d_sign),
        entry("shewchuk_lto_exact_incircle_sign", &shewchuk_lto_exact_incircle_sign),
        entry("shewchuk_lto_exact_insphere_sign", &shewchuk_lto_exact_insphere_sign),
    };
    std::printf("the link-time-optimized copy built with a consumer's flags:\n");
    misplaced = check(entries, static_cast<int>(sizeof entries / sizeof entries[0]));
#else
    std::printf("SKIPPED: this toolchain has no link-time optimization\n");
    return 77;
#endif
  }
  if (misplaced) {
    std::printf("FAILED: %d of the 8 entry points do not start on a %" PRIuPTR "-byte boundary\n",
                misplaced, PROMISED_ALIGNMENT);
    return 1;
  }
  std::printf("OK: all 8 entry points start on a %" PRIuPTR "-byte boundary\n", PROMISED_ALIGNMENT);
  return 0;
}
