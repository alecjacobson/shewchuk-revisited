# Building

The sign a predicate returns is exact only if the translation unit of the
predicates, `src/predicates.cpp`, is compiled so that every `+`, `-` and `*` on
doubles is one correctly rounded IEEE 754 operation, performed as written
(assumptions 1 and 2 of [exactness.md](exactness.md)). That is a property of
the build, not of the source: the same file compiled with other flags returns
wrong signs, silently. So the project sets the flags itself, and this page
says which builds are tested, which are refused, and which are neither.

Build the library with the project's own CMake files (`add_subdirectory` or
`FetchContent`, then link `shewchuk::predicates`). The flags are private to
the library: code that calls it may be compiled with any flags.

## Supported, refused and unsupported build configurations

### What the build enforces

`cmake/StrictFloatingPoint.cmake` puts these options on every target whose
arithmetic matters (the library, the pristine reference, the test support
code):

| Compiler, by CMake's compiler id | Options | What they do |
|---|---|---|
| `GNU`, `Clang`, `AppleClang` with a GCC-style command line | `-fno-fast-math -ffp-contract=off` | undo `-ffast-math`, `-Ofast` and the rest of that family; no contraction into fused multiply-add |
| `MSVC`, version 19.30 (Visual Studio 2022) or newer | `/fp:precise`, or `/fp:strict` if the user's flags contain it | the value-safe model, which since that version does not contract |
| `Clang` with an MSVC-style command line (clang-cl) | `/clang:-fno-fast-math /clang:-ffp-contract=off` | as in the first row |

They are target options, which CMake places behind `CMAKE_<LANG>_FLAGS` and
`CMAKE_<LANG>_FLAGS_<CONFIG>` on the command line, so they win over flags
from the user, the build type or a consuming project. Checked: with
`-ffast-math`, `-funsafe-math-optimizations`, `-fassociative-math
-fno-signed-zeros -fno-trapping-math`, `-freciprocal-math`,
`-ffp-contract=fast`, `-ffp-contract=on`, `-fno-signed-zeros` or
`-ffinite-math-only` in front of them, Apple clang 21 and GCC 16 on arm64
generate the same machine code for `src/predicates.cpp` as without (compared
once, by hand, at `-O2`). With `-Ofast` in front, GCC's code is that of
`-O3`; Apple clang's is not, because its `-Ofast` also switches on
optimizations that have nothing to do with floating point, and the LLVM IR
it generates has no fast-math flag on any instruction. And
`library.lto_fast_math_caller` runs a copy of the library built with
`-O3 -ffast-math` in front of the project's options (`/fp:fast` for MSVC) on
the whole corpus in every CI leg.

After the build, `library.no_fma` disassembles the library's object code and
fails if it finds a fused multiply-add instruction or a call to `fma()`. The
instructions it knows: on arm64 the scalar ones (`fmadd`, `fmsub`, `fnmadd`,
`fnmsub`), the Advanced SIMD ones (`fmla`, `fmls`, on vectors and by element)
and the SVE ones; on x86-64 those of FMA3 and FMA4, scalar and packed. The
vector forms matter because stages B and C of `orient2d` and the first
filter of `insphere` are two-lane vector code (compiled with
`-ffp-contract=fast` by Apple clang 21 for arm64, that filter alone has 12
two-lane fused multiply-adds, `fmla.2d` and `fmls.2d`; the check reports
that build, and a build with one of them planted in the filter), and
disassemblers write them in two ways
(`fmla v2.2d, v1.2d, v0.2d`,
or `fmla.2d v2, v1, v0` for a Mach-O object), both of which the check reads.
It prints how many floating-point multiplications it recognized and under
which mnemonics, so a log shows that the vector forms of that build were
understood. Three negative controls show that the check sees what it looks
for: `negative_control.no_fma` (the contracted 1996 file),
`negative_control.no_fma_vector` (an object with nothing but vector fused
multiply-adds) and `negative_control.no_fma_call`. And the value hashes of
`differential.library` fail if any returned value differs from the recorded
one.

### Supported: what CI builds and tests

"Supported" means: the whole test suite runs on it for every pull request and
for every push to `main` (`.github/workflows/ci.yml`), on GitHub-hosted
runners, with the compilers of the runner images. Versions are those of the
images when this was written; they move with the images.

| Leg | Compiler | Target | Build types |
|---|---|---|---|
| linux gcc, linux clang | GCC 15.2, clang 21.1 | baseline x86-64 (no AVX, no FMA), named with `-march=x86-64` | Release (`-O3`) with the deep tier, RelWithDebInfo (`-O2`), Debug (`-O0`) |
| linux gcc x86-64-v3, linux clang x86-64-v3 | GCC 15.2, clang 21.1 | x86-64 with `-march=x86-64-v3` (AVX2 and FMA available to the whole build) | Release, RelWithDebInfo (`-O2`); clang also Debug |
| linux gcc i386 sse2, linux clang i386 sse2 | GCC 15.2, clang 21.1 | 32-bit x86 with `-m32 -msse2 -mfpmath=sse` | Release |
| linux gcc arm64, linux clang arm64 | GCC 13.3, clang 18.1 | arm64 (FMA always available) | Release |
| linux clang asan+ubsan, tsan | clang 21.1 | x86-64, library and tests instrumented | RelWithDebInfo |
| linux clang coverage | clang 21.1 | baseline x86-64, the two objects of the library with clang's source-based coverage | Release; the quick tier without the benchmark harness, and the list of what it does not execute ([testing.md](testing.md#source-coverage)) |
| comparators linux gcc, linux clang, macos | GCC 15.2, clang 21.1, Apple clang 21 | x86-64 as the image's compiler targets it (GCC: x86-64-v3; clang: baseline), arm64 | Release, with the third-party comparators |
| macos apple-clang | Apple clang 21 | arm64 (FMA always available) | Release |
| windows msvc `/fp:precise`, `/fp:strict`, `/fp:precise /arch:AVX2` | MSVC 19.52 (Visual Studio 2026) | x86-64, baseline and with AVX2 and FMA | Release |

One more job, `all legs`, succeeds exactly if every leg did, so that one
status check can be made a requirement for merging. It stands for the jobs
of `ci.yml` and for nothing else: a job in another workflow file is not
part of it. That it needs every other job of `ci.yml` is checked by its
first step and by the test `ci.all_legs`.

The x86-64 legs name their target with `-march`, because the two compilers
of the `ubuntu-26.04` image do not have the same default: its GCC is
configured with `--with-arch-64=x86-64-v3` (without an `-march` it defines
`__AVX2__` and `__FMA__`), its clang targets baseline x86-64. Each Linux leg
prints the instruction-set macros its compiler defines with the leg's flags
and the compile command of the library, and fails if fused multiply-add is
available to a leg that is meant to be without it, or the other way round
(`tools/ci_target.sh`). Only "comparators linux gcc" builds for the image's
default.

Also run by hand on the development machine, an arm64 Mac, but not in CI:
GCC 16 and LLVM clang 22.

### Flags enforced, but not tested

For these the project sets the options of the table above and nothing more is
known. Run the test suite: `differential.library` (the value hashes) and
`library.no_fma` are the tests that show whether such a build computes what
the tested ones compute.

- GCC and clang on other architectures and operating systems.
  `library.no_fma` knows the fused multiply-add instructions of x86-64 and
  arm64 only and reports itself as skipped elsewhere; the value hashes still
  apply.
- MSVC for other targets than x86-64. (On x86-64 the `/arch:AVX2` leg is the
  one that counts: baseline x86-64 has no fused multiply-add instruction, so
  only there could `library.no_fma` and the hashes see MSVC contract. That
  the check reads fused multiply-adds in `dumpbin`'s disassembly is shown by
  `negative_control.no_fma_vector`, in every MSVC leg.)
- clang-cl. With the options of the table the whole suite passed once on a
  hosted Windows runner (the ClangCL toolset of Visual Studio 2026, clang
  22.1, baseline x86-64), every value hash equal to the recorded one. It is
  not a CI leg, `library.no_fma` reports itself as skipped there (no
  `dumpbin` next to its linker), and it has no reassociation control.
  Without those options clang-cl contracts, also under `/fp:precise`, and
  says so with `_M_FP_CONTRACT`: the library's `#error` stops such a build.
- Optimization levels other than `-O0`, `-O2` and `-O3` (`-O1`, `-Os`,
  `-Og`, ...).
- `-frounding-math`, GCC's `-ffloat-store` and clang's `-ffp-model=strict` in
  the user's flags: the project's options do not undo them and the generated
  code differs. All three ask for stricter semantics, not looser ones.
- Every other floating-point option in the user's flags. The project's
  options undo the fast-math family and contraction and nothing else, and
  not every other option asks for stricter semantics. Seen on arm64: clang's
  `-fdenormal-fp-math=positive-zero` and `=preserve-sign`, which tell the
  compiler that subnormal numbers are read or produced as zero (assumption
  4 of [exactness.md](exactness.md)), stay on its command line behind
  `-fno-fast-math` (Apple clang 21, LLVM clang 22), and GCC 16 keeps
  `-fsignaling-nans` and `-fexcess-precision=fast`. `=preserve-sign` and
  `-fsignaling-nans` change the code generated for `src/predicates.cpp`
  there, the other two do not, and none of them brings a fused multiply-add;
  what they do to the returned values was not examined.

### Refused

**At configure time**, by `cmake/StrictFloatingPoint.cmake`
(test: `library.refuses_unknown_compiler`):

- Any compiler other than those of the table above: IntelLLVM (`icx`, whose
  default floating-point model is `fast` according to its documentation),
  Intel, NVHPC, ARMClang, and so on. None of them was tried. Their flags have
  not been worked out, and without flags the build could return wrong signs
  silently. `-DSHEWCHUK_ALLOW_UNTESTED_COMPILER=ON` builds anyway, with a
  warning, and leaves the verdict to the test suite. A compiler whose id
  contains `Clang` or `GNU` (ARMClang, IBMClang, ...) and whose command line
  is not MSVC-style then gets the two GCC-style options of the table,
  because a compiler derived from clang is likely to contract by default as
  clang does; whether it accepts them and whether they are enough is not
  known. Any other compiler gets no floating-point option from the project,
  and the flags are the user's to supply.
- MSVC older than 19.30. Before Visual Studio 2022, `/fp:precise` allowed
  contraction and there was no `/fp:contract` to switch it off (Microsoft's
  documentation of `/fp`; not tried here).
- A C compiler and a C++ compiler of different kinds (for example `cl` with
  `clang-cl`).

**At compile time**, by `#error` and `static_assert` in `src/predicates.cpp`.
The first two rows are for the source compiled without the project's
options: the project's own build never gets there, because its options undo
those flags. The other three stop the project's build as well: MSVC's
`/fp:contract` is a switch of its own, which the project's `/fp:precise`
behind it does not take back.

| What | Guard | Test |
|---|---|---|
| `-ffast-math`, `-Ofast` (GCC, clang) | `__FAST_MATH__` | `library.refuses_fast_math` |
| MSVC `/fp:fast` | `_M_FP_FAST` (and `FLT_EVAL_METHOD`, which is -1 there) | `library.refuses_fast_math` |
| MSVC `/fp:contract` | `_M_FP_CONTRACT` | `library.refuses_fast_math` |
| x87 arithmetic: GCC with `-mfpmath=387`, which is its default for 32-bit x86 (`-m32`, also `-m32 -msse2`) unless `-mfpmath=sse` is given; clang's `-ffp-eval-method=double` and `=extended` | `FLT_EVAL_METHOD != 0` | `library.refuses_x87` (GCC on x86, with `-mfpmath=387`) |
| a `double` that is not IEEE 754 binary64 | `FLT_RADIX`, `DBL_MANT_DIG` | none |

The rest of the fast-math family is refused only where the compiler defines
a macro for it. `library.refuses_fast_math` prints what happens for each of
these flags with the compiler at hand, and does not fail on them:

| Flags, without the project's options | GCC 15, 16 | clang on arm64 (Apple 21, LLVM 22) | clang 21 on x86-64 |
|---|---|---|---|
| `-funsafe-math-optimizations` | refused (`__ASSOCIATIVE_MATH__`) | refused (`__ARM_FP_FAST`, an arm macro) | **not refused** |
| `-fassociative-math -fno-signed-zeros -fno-trapping-math` | refused (`__ASSOCIATIVE_MATH__`) | **not refused** | **not refused** |
| `-freciprocal-math` | refused (`__RECIPROCAL_MATH__`) | **not refused** | **not refused** |
| `-ffp-contract=fast` | **not refused** | **not refused** | **not refused** |

GCC's `-fsingle-precision-constant` is refused, with or without the
project's options, by the `static_assert`s on the constants in
`src/constants.h`.

### Unsupported, and nothing detects it

These builds can return wrong signs, and neither the build system nor the
compiler says so. Only the test suite, run on that build, would.

- **`src/predicates.cpp` compiled outside the project's CMake files, with
  contraction allowed.** Neither GCC nor clang defines a macro for
  `-ffp-contract`, so the source cannot refuse it, and contraction is what
  both do by default: GCC across statements (for C++ with `-std=c++20` as
  well as with `-std=gnu++20`), clang within an expression. On a target with
  fused multiply-add (arm64; x86-64 with `-march=x86-64-v3`, `-march=native`
  or `-mfma`, or with a GCC whose default target has it, as that of Ubuntu
  26.04) a plain `g++ -O2 -c src/predicates.cpp` is such a build: on
  arm64 the object has 1010 fused multiply-adds with GCC 16, 638 with Apple
  clang 21 and 623 with LLVM clang 22 (`clang++ -std=c++20 -O2`), and none
  with `-ffp-contract=off`. The same goes for the flags marked "not refused"
  above. What such a build returns also depends on which form of the first
  filter of `insphere` its target has
  ([exactness.md](exactness.md#differences-from-the-1996-code)): the two
  forms are one function only with the project's options. Without them, at
  `-O3`, the two-lane form of that filter has 12 two-lane fused
  multiply-adds and the scalar form 29 scalar ones (Apple clang 21 and
  GCC 16 for arm64, counted in the assembly), and none with them.
  `negative_control.lto_fast_math_caller` builds the library with
  `-ffp-contract=fast` on purpose and shows the value hashes catching it; for
  the 1996 code, `negative_control.fp_contract`,
  `negative_control.default_flags` and `negative_control.fast_math` show
  wrong signs.
- **Options that change code generation behind the project's options.**
  A back-end option on the link line of a link-time-optimized program (for
  example `-fp-contract=fast` to the LLVM back end through the linker), or a
  compiler wrapper that appends flags. A caller compiled with `-ffast-math`
  and link-time optimization, with those flags on the link line too, is
  supported and tested
  ([exactness.md](exactness.md#callers-flags-and-link-time-optimization),
  which also says what is not covered: with GCC, a function of the caller
  that is marked `flatten`);
  back-end options are not tested.
- **A floating-point environment other than the default.** The guarantee
  needs rounding to nearest and gradual underflow at the time of the call.
  A thread that has selected another rounding mode, or flush-to-zero or
  denormals-are-zero, can get wrong signs, and the predicates do not check.
  This is not a build configuration of the library, but a build can cause
  it: a program linked with `-ffast-math` can start with flush-to-zero on
  (GCC and clang link `crtfastmath.o` on Linux). Nothing detects it unless
  the caller asks: `shewchuk_fp_environment()` returns 0 only if the calling
  thread has both and no floating-point trap enabled, and otherwise says
  what is different or that it cannot tell (on a target whose control
  register the library cannot read it always says the latter, and never
  returns 0). It does report that start-up code
  (`library.fp_environment_function.fast_math_start_up`). See issue #4 and
  [exactness.md](exactness.md#the-check-shewchuk_fp_environment).

## What the library costs a program

Besides the time of its calls, a program pays for the library with code to
link and with stack to call it on. Both are recorded per compiler and held
by a test on every pull request ([budgets.md](budgets.md)); the table is
generated from those records. The configurations are those of the Release
legs of the table above. The leg `linux clang coverage` is none of them: it
is a Release build of a library that carries counters, and nothing is
recorded for it.

<!-- budgets-consumer:begin -->
| configuration | code, bytes | stack below a call, bytes: `orient2d` | `orient3d` | `incircle` | `insphere` |
|---|--:|--:|--:|--:|--:|
| `clang-18/linux-arm64/baseline` | 167,128 | 3,584 | 8,032 | 26,112 | 233,584 |
| `gcc-13/linux-arm64/baseline` | 189,968 | 3,648 | 8,048 | 26,064 | 213,968 |
| `clang-21/linux-x86-32/baseline` | 438,257 | 4,596 | 8,980 | 26,592 | 235,348 |
| `gcc-15/linux-x86-32/baseline` | 707,325 | 4,864 | 10,432 | 26,324 | 214,196 |
| `clang-21/linux-x86-64/baseline` | 206,949 | 3,920 | 8,088 | 26,568 | 233,736 |
| `gcc-15/linux-x86-64/baseline` | 318,193 | 4,256 | 8,808 | 26,344 | 214,040 |
| `clang-21/linux-x86-64/avx2+fma` | 224,999 | 3,920 | 8,112 | 26,568 | 233,784 |
| `gcc-15/linux-x86-64/avx2+fma` | 321,359 | 4,400 | 8,920 | 26,408 | 214,088 |
| `apple-clang-21/darwin-arm64/baseline` | 152,260 | 3,520 | 7,664 | 26,336 | 233,328 |
| `msvc-19.52/windows-x86-64/baseline` | 302,364 | 4,224 | 8,240 | 22,176 | 164,384 |
| `msvc-19.52/windows-x86-64/avx2` | 308,934 | 4,192 | 8,272 | 22,224 | 164,384 |
| `msvc-19.52/windows-x86-64/baseline+fp-strict` | 304,528 | 4,256 | 8,272 | 22,288 | 164,192 |
<!-- budgets-consumer:end -->

The code is all of the archive: every tier of the integer stage and the
stages of 1996, whichever a program's inputs reach. The stack is an upper
bound on what the library's own functions take below a call, the larger of
the two forms of each predicate: the frames of the deepest path of the call
graph, and on x86-64 outside Windows the 128 bytes below the stack pointer
that the ABI lets the last function use without a frame (the red zone). It
is without what the C library's `memset` or a stack probe takes below that
([budgets.md](budgets.md#what-is-measured) says how it is derived and what
it leaves out). A thread, a coroutine or a handler that calls `insphere`
needs that much stack for the library, and whatever those functions of the
C library take; it is this large because the exact stage of 1996 keeps its
expansions in local arrays (issue #50).

The header `<shewchuk/predicates.h>` includes no other header. It declares
the nine exported functions, in C++ also the namespace `shewchuk`, and
defines six macros, all of them `SHEWCHUK_`; the test fails if that changes.
