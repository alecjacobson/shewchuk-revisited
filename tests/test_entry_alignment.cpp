// shewchuk_orient2d() starts on a 64-byte boundary, and with clang the four
// sign-returning functions do.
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
//   test_entry_alignment sign      the four sign-returning functions of the
//                                  library as the project's build makes it, of
//                                  the hooked build and of the portable one.
//                                  Promised with clang only
//                                  (SHEWCHUK_ALIGNED_SIGN_ENTRY in
//                                  src/predicates.cpp, with the reason: where
//                                  the call in a ten-instruction function
//                                  lies in a 64-byte line decides what the
//                                  function costs)
//
// Several builds, because one address proves little: without the attribute
// the linker still puts an entry on a 64-byte boundary now and then (one
// placement in 16 with clang, one in 4 with GCC), and a single such accident
// would pass. Every build of the source in the program has to be aligned.
//
// Exit status 0: every entry is on a 64-byte boundary. 1: one is not. 77
// (skipped): the compiler has no attribute that aligns a function (MSVC), the
// build is instrumented by a sanitizer (which may put data of its own between
// the boundary and the entry), for `lto`, the toolchain has no link-time
// optimization, or, for `sign`, the compiler is not clang.
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "shewchuk/predicates.h"

extern "C" {
double shewchuk_hooked_orient2d(const double*, const double*, const double*);
double shewchuk_expansion_only_orient2d(const double*, const double*, const double*);
double shewchuk_portable_orient2d(const double*, const double*, const double*);
int shewchuk_hooked_orient2d_sign(const double*, const double*, const double*);
int shewchuk_hooked_orient3d_sign(const double*, const double*, const double*, const double*);
int shewchuk_hooked_incircle_sign(const double*, const double*, const double*, const double*);
int shewchuk_hooked_insphere_sign(const double*, const double*, const double*, const double*,
                                  const double*);
int shewchuk_portable_orient2d_sign(const double*, const double*, const double*);
int shewchuk_portable_orient3d_sign(const double*, const double*, const double*, const double*);
int shewchuk_portable_incircle_sign(const double*, const double*, const double*, const double*);
int shewchuk_portable_insphere_sign(const double*, const double*, const double*, const double*,
                                    const double*);
#if SHEWCHUK_HAVE_LTO_COPY
double shewchuk_lto_exact_orient2d(const double*, const double*, const double*);
#endif
#if SHEWCHUK_HAVE_LTO_COPY_CONTRACTED
double shewchuk_lto_contracted_orient2d(const double*, const double*, const double*);
#endif
}

namespace {

// What SHEWCHUK_ALIGNED_ENTRY and SHEWCHUK_ALIGNED_SIGN_ENTRY in
// src/predicates.cpp ask for.
const std::uintptr_t PROMISED_ALIGNMENT = 64;

// The functions have four signatures; only their addresses are read.
using Function = void();

struct Entry {
  const char* name;
  Function* function;
};

template <class Signature>
Entry entry(const char* name, Signature* function) {
  return {name, reinterpret_cast<Function*>(function)};
}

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

// Why this build promises nothing for the entries asked about (`sign`: the
// sign-returning functions), or a null pointer if it promises something.
const char* skip_reason(bool sign) {
#if !(defined(__GNUC__) || defined(__clang__))
  (void)sign;
  return "this compiler has no attribute that aligns a function; the entry of orient2d is "
         "where it puts it";
#elif SHEWCHUK_TEST_SANITIZED
  (void)sign;
  return "a sanitizer build, which may put data of its own between the boundary and the "
         "entry of a function";
#elif !defined(__clang__)
  return sign ? "the sign-returning functions are aligned with clang only; this compiler "
                "puts them where it puts them"
              : nullptr;
#else
  (void)sign;
  return nullptr;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  const bool shipped = argc == 2 && std::strcmp(argv[1], "shipped") == 0;
  const bool lto = argc == 2 && std::strcmp(argv[1], "lto") == 0;
  const bool sign = argc == 2 && std::strcmp(argv[1], "sign") == 0;
  if (!shipped && !lto && !sign) {
    std::fprintf(stderr, "usage: %s shipped|lto|sign\n", argv[0]);
    return 2;
  }
  if (const char* reason = skip_reason(sign)) {
    std::printf("SKIPPED: %s\n", reason);
    return 77;
  }
  int misplaced = 0, count = 0;
  const char* what = "entries of orient2d";
  if (shipped) {
    const Entry entries[] = {
        entry("shewchuk_orient2d", &shewchuk_orient2d),
        entry("shewchuk_hooked_orient2d", &shewchuk_hooked_orient2d),
        entry("shewchuk_expansion_only_orient2d", &shewchuk_expansion_only_orient2d),
        entry("shewchuk_portable_orient2d", &shewchuk_portable_orient2d),
    };
    count = static_cast<int>(sizeof entries / sizeof entries[0]);
    std::printf("the shipped library and the test-only builds of its source:\n");
    misplaced = check(entries, count);
  } else if (sign) {
    const Entry entries[] = {
        entry("shewchuk_orient2d_sign", &shewchuk_orient2d_sign),
        entry("shewchuk_orient3d_sign", &shewchuk_orient3d_sign),
        entry("shewchuk_incircle_sign", &shewchuk_incircle_sign),
        entry("shewchuk_insphere_sign", &shewchuk_insphere_sign),
        entry("shewchuk_hooked_orient2d_sign", &shewchuk_hooked_orient2d_sign),
        entry("shewchuk_hooked_orient3d_sign", &shewchuk_hooked_orient3d_sign),
        entry("shewchuk_hooked_incircle_sign", &shewchuk_hooked_incircle_sign),
        entry("shewchuk_hooked_insphere_sign", &shewchuk_hooked_insphere_sign),
        entry("shewchuk_portable_orient2d_sign", &shewchuk_portable_orient2d_sign),
        entry("shewchuk_portable_orient3d_sign", &shewchuk_portable_orient3d_sign),
        entry("shewchuk_portable_incircle_sign", &shewchuk_portable_incircle_sign),
        entry("shewchuk_portable_insphere_sign", &shewchuk_portable_insphere_sign),
    };
    count = static_cast<int>(sizeof entries / sizeof entries[0]);
    what = "sign-returning functions";
    std::printf("the sign-returning functions of the shipped library, of the hooked build and "
                "of the portable one:\n");
    misplaced = check(entries, count);
  } else {
#if SHEWCHUK_HAVE_LTO_COPY
    const Entry entries[] = {
        entry("shewchuk_lto_exact_orient2d", &shewchuk_lto_exact_orient2d),
#if SHEWCHUK_HAVE_LTO_COPY_CONTRACTED
        entry("shewchuk_lto_contracted_orient2d", &shewchuk_lto_contracted_orient2d),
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
    std::printf("FAILED: %d of the %d %s do not start on a %" PRIuPTR "-byte boundary\n",
                misplaced, count, what, PROMISED_ALIGNMENT);
    return 1;
  }
  std::printf("OK: all %d %s start on a %" PRIuPTR "-byte boundary\n", count, what,
              PROMISED_ALIGNMENT);
  return 0;
}
