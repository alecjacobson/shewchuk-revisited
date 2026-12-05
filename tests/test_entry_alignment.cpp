// shewchuk_orient2d() starts on a 64-byte boundary, and with clang the four
// sign-returning functions start on boundaries of their own:
// shewchuk_insphere_sign() on a multiple of 32 bytes, the other three on a
// multiple of 16.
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
//                                  (SHEWCHUK_ALIGNED_SIGN and
//                                  SHEWCHUK_ALIGNED_INSPHERE_SIGN in
//                                  src/predicates.cpp, with the reasons: the
//                                  four functions take up the bytes they
//                                  took up before their conversion was
//                                  rewritten, so that no other function of
//                                  the object moved; and a 4 KiB boundary
//                                  cannot stand at a wrong place in the copy
//                                  of the first test of orient2d)
//
// Several builds, because one address proves little: without the attribute
// the linker still puts an entry on a 64-byte boundary now and then (one
// placement in 16 with clang, one in 4 with GCC), and a function that may
// start at any multiple of 4 bytes is on a multiple of 16 one time in four.
// Every build of the source in the program has to be aligned.
//
// Exit status 0: every entry is on its boundary. 1: one is not. 77
// (skipped): the compiler has no attribute that aligns a function (MSVC), the
// build is instrumented by a sanitizer (which may put data of its own between
// the boundary and the entry), the target is WebAssembly (a function has no
// address there), for `lto`, the toolchain has no link-time optimization, or,
// for `sign`, the compiler is not clang.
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

// What src/predicates.cpp asks for: SHEWCHUK_ALIGNED_ENTRY for orient2d,
// SHEWCHUK_ALIGNED_INSPHERE_SIGN for shewchuk_insphere_sign(),
// SHEWCHUK_ALIGNED_SIGN for the other three sign-returning functions.
const std::uintptr_t ENTRY_ALIGNMENT = 64;
const std::uintptr_t SIGN_ALIGNMENT = 16;
const std::uintptr_t INSPHERE_SIGN_ALIGNMENT = 32;

// The functions have four signatures; only their addresses are read.
using Function = void();

struct Entry {
  const char* name;
  Function* function;
  std::uintptr_t alignment;
};

template <class Signature>
Entry entry(const char* name, Signature* function, std::uintptr_t alignment = ENTRY_ALIGNMENT) {
  return {name, reinterpret_cast<Function*>(function), alignment};
}

// Returns the number of entries that are not on a boundary.
int check(const Entry* entries, int count) {
  int misplaced = 0;
  for (int i = 0; i < count; i++) {
    // Read back through a volatile object: a link-time optimizer that knows
    // the alignment a function asks for must not answer in place of the
    // address the function got.
    volatile std::uintptr_t pointer = reinterpret_cast<std::uintptr_t>(entries[i].function);
    std::uintptr_t address = pointer;
#if 0  // PLANTED DEFECT (negative control of the armv7 leg)
    // 32-bit Arm: the lowest bit of a pointer to a function says which
    // instruction set the function is in (1: Thumb), and is no part of the
    // address of its first instruction, which is even in both.
    address &= ~std::uintptr_t{1};
#endif
    const std::uintptr_t offset = address % entries[i].alignment;
    std::printf("  %-34s ...%03" PRIxPTR "  %2" PRIuPTR " bytes past a %" PRIuPTR "-byte boundary%s\n",
                entries[i].name, address % 4096, offset, entries[i].alignment,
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
#elif defined(__wasm__)
  (void)sign;
  return "a WebAssembly function has no address in memory: a pointer to one is an index into a "
         "table, and where the engine puts its code is not the program's to know";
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
        entry("shewchuk_orient2d_sign", &shewchuk_orient2d_sign, SIGN_ALIGNMENT),
        entry("shewchuk_orient3d_sign", &shewchuk_orient3d_sign, SIGN_ALIGNMENT),
        entry("shewchuk_incircle_sign", &shewchuk_incircle_sign, SIGN_ALIGNMENT),
        entry("shewchuk_insphere_sign", &shewchuk_insphere_sign, INSPHERE_SIGN_ALIGNMENT),
        entry("shewchuk_hooked_orient2d_sign", &shewchuk_hooked_orient2d_sign,
              SIGN_ALIGNMENT),
        entry("shewchuk_hooked_orient3d_sign", &shewchuk_hooked_orient3d_sign, SIGN_ALIGNMENT),
        entry("shewchuk_hooked_incircle_sign", &shewchuk_hooked_incircle_sign, SIGN_ALIGNMENT),
        entry("shewchuk_hooked_insphere_sign", &shewchuk_hooked_insphere_sign, INSPHERE_SIGN_ALIGNMENT),
        entry("shewchuk_portable_orient2d_sign", &shewchuk_portable_orient2d_sign,
              SIGN_ALIGNMENT),
        entry("shewchuk_portable_orient3d_sign", &shewchuk_portable_orient3d_sign,
              SIGN_ALIGNMENT),
        entry("shewchuk_portable_incircle_sign", &shewchuk_portable_incircle_sign,
              SIGN_ALIGNMENT),
        entry("shewchuk_portable_insphere_sign", &shewchuk_portable_insphere_sign,
              INSPHERE_SIGN_ALIGNMENT),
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
    std::printf("FAILED: %d of the %d %s do not start on the boundary promised for them\n",
                misplaced, count, what);
    return 1;
  }
  std::printf("OK: all %d %s start on the boundary promised for them\n", count, what);
  return 0;
}
