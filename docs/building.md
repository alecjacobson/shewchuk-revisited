# Building

The sign a predicate returns is exact only if the translation unit of the
predicates, `src/predicates.cpp`, is compiled so that every `+`, `-` and `*` on
doubles is one correctly rounded IEEE 754 operation, performed as written
(assumptions 1 and 2 of [exactness.md](exactness.md)). That is a property of
the build, not of the source: the same file compiled with other flags returns
wrong signs, silently. So the project sets the flags itself, and this page
says which builds are tested, which are refused, and which are neither.

Build the library with the project's own CMake files: `add_subdirectory` or
`FetchContent`, then link `shewchuk::predicates`; or build it once in a
tree of its own, install it, and find the package
([The installed package](#the-installed-package)), which gives a consumer
the same target and compiles nothing of the library in the consumer's
build. (What the library offers, and what it is not going to offer, is in
[scope.md](scope.md).) The flags are private to
the library: code that calls it may be compiled with any flags. Flags that a
consuming project gives to every target (`CMAKE_CXX_FLAGS`,
`add_compile_options()` in the directory that adds the library, a toolchain
file) are another matter: they are on the library's command line too, in
front of the project's options, which take them back. Three kinds of flag
got past that, each with a wrong sign for a finite input or with fused
multiply-adds in the library (issue #125). Each has a remedy now, and a
test builds a consumer with each
([A consumer's flags in front of the project's options](#a-consumers-flags-in-front-of-the-projects-options)):
an option of the project that the consumer gives too and then contradicts,
which made CMake drop the project's own as a repetition; contraction
asked of clang's compiler proper, `-Xclang -ffp-contract=fast`; and a
pragma in a file that a flag includes in front of the source
(`-include <file>`, `/FI<file>`), which no option takes back. Such a
pragma the sources now take back or refuse themselves, where it is about
how arithmetic is compiled and a source can do either
([Pragma state from a forced include](#pragma-state-from-a-forced-include),
which also lists the pragmas that are left).
The review of that work found a fourth way, with a wrong sign too: a
directory that a consumer gives every target (`include_directories()`,
`-I`) is searched in front of the system's, and a header of it that
stands in the place of one of the standard library's is read by the
library's sources behind their first line, with whatever pragma it
leaves in force. The sources now put the state back behind every file
that is not the library's own (the same section). A second review found
that what they put back there was not all that such a header can leave:
with a clang, not the state that only the guard at the top of
`src/predicates.cpp` answered, which is read once, in front of every
header (`#pragma float_control(precise, off)`: wrong signs again). The
lines for a clang put that back too. A third review found the one file
that the sources still read behind their last read of that state, and
that they find as they find a header of the standard library: the
library's own public header, `shewchuk/predicates.h`, in whose place a
file of that name in a consumer's directory is read (wrong signs with
GCC and with a clang). The sources put the state back behind it as well.
Not defended is what a file in front does with macros and declarations;
for the second an ordinary prefix header is enough, one that includes the
library's public header under an option of its own, and a header of a
consumer's directory can do the same. What
the flags of a caller can and cannot do to the library's code in a
link-time-optimized program is in
[exactness.md](exactness.md#callers-flags-and-link-time-optimization). With
GCC a link-time optimizer compiled the copy of a predicate that it inlined
into a caller with the caller's options (issue #126), so with GCC the
project's build never compiles the library for link-time optimization:
`-fno-lto` stands behind the options of the build on its command line
(`src/CMakeLists.txt`), behind a consumer's `-flto` in `CMAKE_CXX_FLAGS`,
behind what `CMAKE_INTERPROCEDURAL_OPTIMIZATION` adds and behind an option
that a consumer gives the target itself (the test `library.consumer_lto`
builds a consumer of each of the first two kinds and reads the library's
objects; the third was read on the command line that CMake writes, and no
test asks it). Also where the consumer gives `-fno-lto` itself and then
`-flto` (`add_compile_options(-fno-lto)`, later
`add_compile_options(-flto)`): until issue #125 CMake dropped the
project's `-fno-lto` there as a repetition of the consumer's, and both
objects of the library were compiled for link-time optimization again
(GCC 16.2; `... -fno-lto -flto -Wall -Wextra -fno-fast-math
-ffp-contract=off` on the command line). The option is now given as a
group that CMake does not take apart, and `library.consumer_lto` and
`library.consumer_flags` each build that consumer. It does not stand
behind an option that a consumer brings to the target through an INTERFACE
library of its own or as a `COMPILE_OPTIONS` or `COMPILE_FLAGS` property of
the source file: those come behind every option of the project, the strict
floating-point ones too. Which floating-point options the source refuses in
that place is under
[Options behind the project's own](#options-behind-the-projects-own); an
`-flto` there is refused by nothing, and such a build is in the list of
[what nothing detects](#unsupported-and-nothing-detects-it).

## Supported, refused and unsupported build configurations

### What the build enforces

`cmake/StrictFloatingPoint.cmake` puts these options on every target whose
arithmetic matters (the library, the pristine reference, the test support
code):

| Compiler, by CMake's compiler id | Options | What they do |
|---|---|---|
| `GNU` | `-fno-fast-math -ffp-contract=off` | undo `-ffast-math`, `-Ofast` and the rest of that family; no contraction into fused multiply-add |
| `Clang`, `AppleClang` with a GCC-style command line | `-Xclang -ffp-contract=off -fno-fast-math -ffp-contract=off` | as for GCC; and no contraction said to the compiler proper as well, which takes back a contraction mode that a flag in front of it asked of the compiler proper (`-Xclang -ffp-contract=fast`) |
| `MSVC`, version 19.30 (Visual Studio 2022) or newer | `/fp:precise`, or `/fp:strict` if the user's flags contain it | the value-safe model, which since that version does not contract |
| `Clang` with an MSVC-style command line (clang-cl) | `-Xclang -ffp-contract=off /clang:-fno-fast-math /clang:-ffp-contract=off` | as in the second row |

They are target options, which CMake places behind `CMAKE_<LANG>_FLAGS`,
`CMAKE_<LANG>_FLAGS_<CONFIG>` and the options of the directories above on
the command line, so they win over flags from the user, the build type or
a consuming project. A target gets them as one group (one entry of its
compile options, `SHELL: -fno-fast-math  -ffp-contract=off`), because CMake
takes a list of single options apart
([A consumer's flags in front of the project's options](#a-consumers-flags-in-front-of-the-projects-options)
has the argument and what broke it, issue #125).
Checked: with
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
and the SVE ones; on x86-64 those of FMA3 and FMA4, scalar and packed; on
32-bit Arm those of VFPv4 (`vfma`, `vfms`, `vfnma`, `vfnms`; `vmla` and its
relatives round the product first and are multiplications), each also
where it is executed under a condition, which a disassembler writes behind
the mnemonic (`vfmane.f64`; in Arm state every instruction can carry one,
in Thumb state those of an IT block); on s390x
`madbr`, `msdbr`, their forms with an operand in memory and those of the
vector facility (`wfmadb`, `vfmadb`, ...). The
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
multiply-adds) and `negative_control.no_fma_call`; on 32-bit Arm a fourth,
`negative_control.no_fma_conditional` (an object in which every
multiplication, fused or not, is executed under a condition: the
contracted file is caught by its unconditional ones whether or not those
forms are read). And the value hashes of
`differential.library` fail if any returned value differs from the recorded
one.

### A consumer's flags in front of the project's options

A project that takes the library with `add_subdirectory()` or
`FetchContent` has five ways of giving a flag to every target, the
library's among them: `CMAKE_CXX_FLAGS`, set in its own files or on the
command line of `cmake`; the environment variable `CXXFLAGS` and
`CMAKE_CXX_FLAGS_INIT` of a toolchain file, which are what
`CMAKE_CXX_FLAGS` starts as; `CMAKE_CXX_FLAGS_<CONFIG>`; and
`add_compile_options()` in a directory above the library's. CMake writes
them on the command line of `src/predicates.cpp` in this order, and the
library's own options behind them:

```
<compiler> <CMAKE_CXX_FLAGS> <CMAKE_CXX_FLAGS_<CONFIG>> -std=c++20
           <what add_compile_options() gave above> -Wall -Wextra
           <the project's options> -c src/predicates.cpp
```

(Read with the Makefile generator of CMake 4.0. A Visual Studio generator
writes the flags into a project file, where the later of two contradicting
ones counts as well: the test below passes with it, for MSVC and for
clang-cl.) A compiler lets the last of two contradicting options win, so
the project's options take back what stands in front of them. That is the
argument, and until issue #125 nothing but the argument held it. Three
kinds of flag got past it. Each has a remedy, and what a remedy does not
reach is listed with it ("Not covered" below, and for the third kind
"Left as they are" and "Not defended" in its own section);
`library.consumer_flags` builds a consumer for each of them, for the
second by each of the five ways and for the third by two. A fourth way,
which is no flag about floating point at all, was found when the remedies
were reviewed: a header of a consumer's own include directory, read in
the place of one of the standard library's. It is answered with the third
kind, and `library.forced_include` has it
([A header of a consumer's directory](#pragma-state-from-a-forced-include)):
at the third attempt. The first put back less behind such a header than
the guard of the source refuses in front of it, and the second read the
state again behind the headers of the standard library and not behind
the library's own public header, which the sources find on the same
path.

The counts of this section and of the next (fused multiply-adds in an
object that contracts, and the digests and returned values that go with
them) are of the source as it was when each was measured: `main` from
87b1975 to 5a51fb1, and the trees of the pull request of the issue as
they are named. Issue #81 has since taken stage D of 1996 out of
`orient3d`, `incircle` and `insphere`, and the source has fewer
expressions to contract. On `main` at 5e0d165 the same rows of the
workflow `Consumer flags` give, at `-O3` (MSVC: `/O2 /arch:AVX2`): 414
fused multiply-adds under
`GCC optimize("fp-contract=fast")` where there were 1,028 (GCC 13.3,
14.2, 15.2); 247, 178, 172 and 182 under `clang fp contract(fast)` where
there were 609, 502, 518 and 526 (clang 18.1 for arm64, clang 21.1 for
x86-64 with `-mfma` and for x86-64-v3, Apple clang 21); 255 under `clang
optimize off` where there were 641; 337 under MSVC's `fp_contract(on)`
where there were 790. Which build contracts, which is refused and which
is the project's is as the two sections say, and the tests hold it on the
source as it is.

**(A) An option of the project that the consumer gives too, and then
contradicts.** CMake removes repetitions from the options of a target and
keeps the first. A consumer with

```cmake
add_compile_options(-ffp-contract=off)
add_compile_options(-ffp-contract=fast)
add_subdirectory(shewchuk-revisited)
```

got `-ffp-contract=off -ffp-contract=fast -Wall -Wextra -fno-fast-math` for
the library: the project's own `-ffp-contract=off`, which was meant to
stand last, was dropped as a repetition of the consumer's, and the
consumer's second option had the last word. No message. Built that way by
GCC 16.2 for arm64 (`main` at 87b1975), the library has 998 scalar fused
multiply-adds, `shewchuk_orient2d` of
(-0x1.a2362bbe6d694p-18, 0x1.2015c0e9f1682p-138),
(-0x1.2d36fcd3190a1p-138, 0x1.efa58ec9d86a8p-20),
(0x1.ccbed75a3fa5ap+138, 0x1.6e8d0336b9223p+128) returns
0x1.87860af423938p+212 where the exact sign is negative, and `incircle`
of the points of the next paragraph returns -0x1.f9e32e36e1b58p-264 where
the determinant is zero. The same mechanism dropped any option of the
project that a consumer had given: `-fno-fast-math` (the consumer's
`-ffast-math` behind it then stops the source at its guard, which is a
message, though not one that names the cause), the `-fno-lto` of GCC
(the library is compiled for link-time optimization again), MSVC's
`/fp:precise`, the forms for clang-cl.

The remedy: a target gets the project's options as one entry, a group
(`SHELL: -fno-fast-math  -ffp-contract=off`), which CMake compares as a
whole and whose options it hands on as they are. A group is dropped too if
the target has the very same entry already, and the comparison is on the
text; so the project's is spaced as nobody types it, with a space behind
the colon and two between the options. A consumer that gives the project's
options as a group of its own, in the usual spacing, does not make CMake
drop the project's (a row of the test; a generator expression that
evaluates to such a group does not either, read once on the command line
that CMake 4.0 writes). What is left is the very text of the project's
group, copied from the target. Among the options that a directory
inherits it is refused at configure time, with a message that names the
entry (`library.refuses_unknown_compiler`, and a row of
`library.consumer_flags`). In two places it is not seen, and CMake then
drops the project's group without a word, as it did: in a generator
expression (read on the command line once; no test), and among the
options of an INTERFACE library that the consumer gives every target
with `link_libraries()` in front of `add_subdirectory()`. The refusal
reads the options that a directory inherits, not what the libraries of a
directory bring: with `target_compile_options(consumer_iface INTERFACE
"SHELL: -fno-fast-math  -ffp-contract=off" -ffp-contract=fast)` and
`link_libraries(consumer_iface)` the library's command line ends in
`-fno-fast-math -ffp-contract=off -ffp-contract=fast -fno-lto` (GCC 16.2,
CMake 4.0; read on the command line, no test), and with `SHELL: -fno-lto`
and `-flto` there in `-fno-lto -flto -fno-fast-math -ffp-contract=off`.
Such a library without the copied text stands in front of the project's
options, which take it back.

The project's options are one entry of the target `shewchuk_strict_fp`
since then: a consumer that reads its `INTERFACE_COMPILE_OPTIONS` gets
that one text and no list of options. The list is the variable
`SHEWCHUK_STRICT_FP_OPTIONS` of the project's own directory, which a
directory above does not see.

**(B) Contraction asked of clang's compiler proper.**
`-Xclang <option>` hands an option on to the compiler proper as it is,
and the driver puts every such option behind those it makes of its own
(`clang++ -###`, Apple clang 21 and LLVM clang 22: the compiler proper
gets the driver's `-ffp-contract=off` first and the `-Xclang` options
after it, in the order of the command line). So the project's
`-ffp-contract=off`, an option of the driver, did not take back a
consumer's `-Xclang -ffp-contract=fast`, wherever the two stood. Built by
Apple clang 21 for x86-64-v3 with that flag in `CMAKE_CXX_FLAGS` (`main`
at 87b1975, run under Rosetta), the library has 523 fused multiply-adds
and returns -0x1.3b8ec354ec74ap-235 for `incircle` of
(-0x1.201b3b2010556p-125, 0x1.f14ca240e8edfp+162) twice,
(0x1.201b3b2010556p-125, -0x1.f14ca240e8edfp+162) and
(-0x1.f14ca240e8edfp+162, 0x1.201b3b2010556p-125), whose determinant is
zero. `=on` and `=fast-honor-pragmas` contract too.

The remedy: the project gives a clang the same option with `off`,
`-Xclang -ffp-contract=off`, in front of its two driver options. The
compiler proper reads it behind the consumer's and behind the driver's
own, and it has the last word on contraction: with any of the three modes
in front of the project's options the object is the project's, byte for
byte. It also takes back a request to contract that the driver gets
BEHIND the project's options (`-ffp-contract=fast`, `=on`,
`-ffp-model=precise`: [Options behind the project's own](#options-behind-the-projects-own)),
and it does not take back `-Xclang -ffp-contract=fast` behind them.

It takes back contraction and nothing else. What the other options of
the compiler proper do in front of the project's options was asked of 86
of them (`tools/cc1_option_scan.py`: what `clang -cc1 --help` shows of
floating-point semantics, of what the code generator may assume and of
optimization as a whole, and options of the code generator given with
`-mllvm`; the list is not shown to be complete), with clang 18.1 for
arm64, clang 21.1 for baseline x86-64 and for x86-64-v3 and Apple clang 21
for arm64, at `-O3` (the workflow `Consumer flags`,
`.github/workflows/consumer-flags.yml`). None of them puts a
fused multiply-add into the library. By what they do:

| Option of the compiler proper, in front of the project's options | The library |
|---|---|
| `-ffp-contract=fast`, `=on`, `=fast-honor-pragmas` (and `=off`) | **the project's object** |
| `-ffast-math`, `-menable-no-nans`, `-menable-no-infs`, `-fno-signed-zeros`, `-mreassociate`, `-freciprocal-math`, `-fapprox-func`, `-funsafe-math-optimizations`, `-ffp-eval-method=double` and `=extended`; the OpenCL spellings `-cl-fast-relaxed-math`, `-cl-unsafe-math-optimizations`, `-cl-no-signed-zeros`; with clang 18.1 also `-ffinite-math-only` and `-cl-finite-math-only`, which do nothing with clang 21 | **refused**, at a guard of the source ([Refused](#refused); `-menable-no-nans` and `-menable-no-infs` not with `-w` among the flags) |
| `-ffp-exception-behavior=maytrap` and `=strict`, `-frounding-math`, `-fdenormal-fp-math=preserve-sign,preserve-sign` | another object: byte for byte the one of the driver's option of that name behind the project's options, which asks for stricter semantics or changes no result ([Options behind the project's own](#options-behind-the-projects-own), the row of `-frounding-math`) |
| `-no-implicit-float`, `-fno-builtin` (with Apple clang also `-ffreestanding`, which stops in a header of the standard library elsewhere), `-O0`, `-O1`, `-O2`, `-Os`, `-disable-llvm-passes`, `-target-feature +fma` or `+avx2` or `+sve` where the target has not the feature already; `-mllvm -fast-isel`, `-mllvm -force-vector-width=2`, `-mllvm -enable-machine-outliner`, `-mllvm -slp-threshold=-1000`, `-mllvm -vectorize-loops=0` | another object, without a fused multiply-add: options of code generation and of the optimization level, not of floating-point semantics. Where the driver has an option of that meaning (`-mno-implicit-float`, `-fno-builtin`, `-O2`, `-Os`, `-mfma`, `-mavx2`, `-march=armv8-a+sve`), the object is byte for byte the one of that option behind the project's options, except for `-O1`, for `-O0` with the clang for x86-64, and with Apple clang for `-Os` and `-ffreestanding`, where the driver's option does more than the one of the compiler proper. **Not tested**: such a build is one of [Flags enforced, but not tested](#flags-enforced-but-not-tested), like an optimization level that no leg has |
| `-fmath-errno`, `-ffp-exception-behavior=ignore`, `-ffp-eval-method=source`, `-fdenormal-fp-math=positive-zero,positive-zero` and `=ieee,ieee`, `-fno-strict-float-cast-overflow`, `-fprotect-parens`, `-fexperimental-strict-floating-point`, `-fcx-limited-range`, `-fcx-fortran-rules`, `-fcomplex-arithmetic=basic` (clang 18.1 does not know it), `-mlimit-float-precision 32`, `-mfloat-abi soft`, `-mrecip=all`, `-fno-math-builtin`, `-fno-builtin-fma`, `-cl-mad-enable`, `-Ofast`, `-vectorize-loops`, `-vectorize-slp`, `-disable-O0-optnone`; for x86-64 `-mfpmath sse`; `-mllvm -matrix-allow-contract` and four more `-mllvm` options that have nothing to do with floating point | the project's object |
| `-ftrapping-math`, `-fsignaling-nans`, `-fsingle-precision-constant`, `-mfpmath 387` (and for arm64 `-mfpmath sse`); `-mllvm -fp-contract=fast` and `=on`, `-mllvm -enable-unsafe-fp-math`, `-enable-no-nans-fp-math`, `-enable-no-infs-fp-math`, `-enable-no-signed-zeros-fp-math`, `-enable-no-trapping-fp-math`, `-enable-approx-func-fp-math`, `-denormal-fp-math=preserve-sign`, `-enable-fp-mad`, `-recip=all` (options of `llc`, which the compiler does not have), and three more `-mllvm` options that these clangs do not have | not taken by the compiler: the build stops at its message |
| `-msoft-float` for x86-64, `-mllvm -global-isel` | the compiler itself fails (for arm64, `-msoft-float` gives the project's object) |

**(C) A pragma in a file that a flag includes in front of the source**
(`-include <file>`; `/FI` with MSVC and clang-cl), such as
`#pragma clang fp contract(fast)`, `#pragma STDC FP_CONTRACT ON`,
`#pragma GCC optimize("fp-contract=fast")` or MSVC's
`#pragma fp_contract(on)`. It sets the state that the source is compiled
in, wherever the flag stands, and no option takes it back: with it in
front of the project's options the object was the one with it behind
them. The remedy is in the sources, which put that state back or refuse
it. It has a section of its own, with what such builds returned, what is
left and what is not defended:
[Pragma state from a forced include](#pragma-state-from-a-forced-include).

**What `library.consumer_flags` holds.** It configures and builds a
consumer project (`tests/consumer_flags`) that takes the library with
`add_subdirectory()`, once without a flag and once per row, with the
compiler, the generator and the flags of the tree it is run from, and
compares the object files. Required of every row: each object of
`shewchuk_predicates` is byte for byte the one of the consumer without the
flag, and the consumer's own object, which is compiled with the same
flags and without the project's options, is not (the control: a flag that
did not arrive, or that does nothing for the target, would show nothing).

| Row | Compilers | The flag, and how it comes |
|---|---|---|
| `pair-ffp-contract`, `pair-fno-fast-math` | GCC, clang, clang-cl (as `/clang:` options) | `add_compile_options()` with the project's option, then with its opposite |
| `pair-fno-lto` | GCC | `add_compile_options(-fno-lto)`, then `add_compile_options(-flto)` (also the third request of `library.consumer_lto`, which reads the library's objects for GCC's link-time representation) |
| `pair-fp-model` | MSVC | `add_compile_options()` with the project's `/fp:precise` or `/fp:strict`, then with `/fp:fast` |
| `pair-xclang-ffp-contract` | clang, clang-cl | `add_compile_options(-Xclang -ffp-contract=off)`, then `-Xclang -ffp-contract=fast` |
| `xclang-fast-in-flags` | clang, clang-cl | `-Xclang -ffp-contract=fast` in `CMAKE_CXX_FLAGS` |
| `xclang-fast-in-config-flags` | clang, clang-cl | `-Xclang -ffp-contract=fast` in `CMAKE_CXX_FLAGS_RELEASE` |
| `xclang-fast-in-env` | clang, clang-cl | `-Xclang -ffp-contract=fast` in the environment variable `CXXFLAGS` |
| `xclang-fast-in-toolchain-file` | clang, clang-cl | `-Xclang -ffp-contract=fast` in `CMAKE_CXX_FLAGS_INIT` of a toolchain file |
| `xclang-fast-in-options` | clang, clang-cl | `add_compile_options(-Xclang -ffp-contract=fast)` |
| `group-as-typed` | all | the project's options as a group of the consumer's own, in the usual spacing (with GCC also `SHELL:-fno-lto`), then their opposite |
| `include-contract-fast-in-flags` | clang, clang-cl | a file with `#pragma clang fp contract(fast)`, included in front of every source by `-include <file>` (`/FI<file>`) in `CMAKE_CXX_FLAGS` |
| `include-optimize-off-in-options` | clang; MSVC | a file with `#pragma clang optimize off` (MSVC: `#pragma optimize("", off)`), by `add_compile_options(-include <file>)` (`/FI<file>`) |
| `include-microsoft-optimize-off-in-options` | clang-cl | a file with `#pragma optimize("", off)`, by `add_compile_options(/FI<file>)` |
| `include-fenv-round-downward-in-flags` | clang, clang-cl | a file with `#pragma STDC FENV_ROUND FE_DOWNWARD`, in `CMAKE_CXX_FLAGS`: **refused** when the library is built, at the line of `src/pragma_state.h` that names it (for WebAssembly, where clang ignores the pragma: the library's objects) |
| `include-fp-contract-fast-in-flags` | GCC | a file with `#pragma GCC optimize("fp-contract=fast")`, in `CMAKE_CXX_FLAGS` |
| `include-fast-math-in-options` | GCC | a file with `#pragma GCC optimize("fast-math")`, by `add_compile_options()`: the library's objects with GCC 13.3 to 15.2; with GCC 16.2 **refused** when the library is built, at the `#error` for `__FAST_MATH__` |
| `include-fp-contract-on-in-flags` | MSVC | a file with `#pragma fp_contract(on)`, by `/FI<file>` in `CMAKE_CXX_FLAGS` |
| `unity-build` | all | no flag: `CMAKE_UNITY_BUILD=ON`. The library's target is never a unity build, and its objects are the two of the reference |
| `group-copied`, `group-fno-lto-copied` | all; GCC | the text of the project's group, then the opposite: **refused** at configure time, with the entry named |

Kind (B) has the mode `fast` by each of the five ways. It is the mode
that nothing but the project's `-Xclang -ffp-contract=off` takes back.
`on` and `fast-honor-pragmas` in front of the project's options are taken
back twice, by that option and by the pragma that the sources have of
their own (`#pragma clang fp contract(off)`, `src/pragma_state.h`), so a
row with one of them passes with the project's option taken out: three
rows of this test had them, by `CMAKE_CXX_FLAGS_RELEASE`, by the
environment variable and by a toolchain file, and passed that way, so that
those three ways were not tested for this kind. All three modes in front
of the project's options are asked by `tools/cc1_option_scan.py`, in the
workflow `Consumer flags`. The file of an
`include-` row is written by the test, and also defines a macro that the
consumer's own source asks for, so that the consumer's own object changes
wherever the file was read in front of it; that each pragma changes code
that has not the lines of `src/pragma_state.h` is the control of
`library.forced_include`, which has every pragma
([Pragma state from a forced include](#pragma-state-from-a-forced-include)).
MSVC's consumer projects are built with `/O2 /arch:AVX2`, without which
its contraction pragma changes nothing. Where the target has no
fused multiply-add (WebAssembly; 32-bit Arm without VFPv4) the rows that
ask for contraction are not run, because no object could change, and the
test says so. Given `main`'s tree in place of its own
(`-DROOT=<directory>`), every row of the kinds (A), (B) and (C) and the
row of a unity build fails, with every compiler it was asked of (the workflow `Consumer flags`, which also
compares the objects of a build without such a flag with `main`'s;
[testing.md](testing.md) has the compilers and what the rows print). The
row `group-as-typed` passes there, as it must: without the group nothing
was dropped for a consumer's group. It fails where the project's group is
given in the usual spacing.

**Not covered**, by the remedies or by the test:

- An option BEHIND the project's options: a compiler wrapper that appends
  flags, an INTERFACE library of the consumer's linked to the library's
  target, a `COMPILE_OPTIONS` or `COMPILE_FLAGS` property of the source
  file. [Options behind the project's own](#options-behind-the-projects-own)
  says what the source refuses there and what it cannot see;
  `-Xclang -ffp-contract=fast` there still contracts (with clang-cl it is
  refused: for a Windows target clang names contraction with a macro).
- Two flags that stand in FRONT of the project's options and put an
  option behind them all the same, because they speak to the driver about
  what it hands to the compiler proper. GCC's `-specs=<file>`, with a file
  of the two lines `*cc1_options:` and `+ -ffp-contract=fast`: the
  compiler proper gets that option behind the project's, and GCC 16.2 for
  arm64 makes the object of `-ffp-contract=fast` behind them, with 998
  scalar and 33 two-lane fused multiply-adds (`-O3`). And clang's
  environment variable `CCC_OVERRIDE_OPTIONS`, which is no flag of the
  build at all: with `+-Xclang +-ffp-contract=fast` in it the driver adds
  the two words at the end of every command line (and says so on its
  standard error), and the object has the fused multiply-adds of
  `-Xclang -ffp-contract=fast` behind the project's options, 536 with
  Apple clang 21 and 519 with LLVM clang 22 for arm64. No source can
  defend against either, and nothing in the build sees them.
- The text of the project's group in a generator expression among a
  consumer's options, or among the options of an INTERFACE library that
  the consumer gives every target with `link_libraries()` (above).
- The options of the compiler proper of the table above that give another
  object and are not one of the four of its third row: they change code
  generation and not floating-point semantics, and nothing was run with
  them.
- A consumer that changes the library's target itself (its properties,
  its sources, the libraries it links).
- Of kind (C), what
  [Pragma state from a forced include](#pragma-state-from-a-forced-include)
  lists as left and as not defended: a pragma that asks for stricter
  exception semantics, GCC's pragma for an optimization level, with a
  clang for a target where it ignores `float_control` the pragma `clang
  fp reciprocal(on)`, what a file in front does with macros and
  declarations (a consumer's own `shewchuk/predicates.h` that sets its
  state in front of the library's header among them), and the pragmas
  that are not about how arithmetic is compiled: `pack`, `GCC
  visibility`, `clang section`, `function(...)` where a clang has
  Microsoft's extensions, and a `clang attribute push` that one header
  leaves open for a later one to pop. Each of these gives another object
  in a build that does not stop, so for them the rule "the project's
  object, or no build" does not hold.

### Pragma state from a forced include

The third kind of flag of issue #125 is no option. A flag can make the
compiler read a file in front of every source (`-include <file>`;
`/FI<file>` with MSVC and clang-cl), and a pragma of such a file sets the
state in which the source is then compiled: whether the compiler may
contract, which optimization options hold, in which direction it rounds
the constants. Where the flag stands does not matter, and no option takes
a pragma back, so the project's options behind a consumer's flags did
nothing about it. A file earlier in a unity build does the same.

**What it did** on `main` at 87b1975, each time in a build that ended
without a message. The counts are fused multiply-adds in the object of
`src/predicates.cpp`, which has none in the project's build, at `-O3`
(MSVC: `/O2 /arch:AVX2`), from the hosted compilers of the workflow
`Consumer flags` and from the development machine; what such a build
returns on the corpus is in the table of
[Options behind the project's own](#options-behind-the-projects-own),
whose rows are these files.

| Pragma of a file included in front of the sources | Compiler | The library |
|---|---|---|
| `clang fp contract(fast)` | every clang | fused multiply-adds: 609 (clang 18.1, arm64), 502 and 518 (clang 21.1, x86-64 with `-mfma` and x86-64-v3), 526 (Apple clang 21, arm64). **Wrong signs** with clang for x86-64 (502 of the 920,000 corpus cases with clang 21.1 for x86-64-v3; with Apple clang 21 for x86-64-v3, run under Rosetta, the `incircle` of kind (B) returns -0x1.3b8ec354ec74ap-235 where the determinant is zero) |
| `clang fp contract(on)`, `STDC FP_CONTRACT ON`, `float_control(precise, on)` | every clang | one and the same object, contraction within an expression: 1,832 (clang 18.1), 575 and 579 (clang 21.1), 1,873 (Apple clang 21). Other values, no wrong sign |
| `clang optimize off`; with clang-cl also Microsoft's spelling, `optimize("", off)` | clang 21.1, Apple clang 21, LLVM clang 22, clang-cl 22.1 | **641 fused multiply-adds** in an unoptimized object (663 with clang-cl), where `-O0` on the command line gives none. What such a build returns is what contraction within an expression returns: 94,416 other values on the corpus and no wrong sign (clang 21.1 for x86-64-v3, Apple clang 21). Clang 18.1 gives an unoptimized object without one. Below |
| `STDC FENV_ROUND FE_DOWNWARD`, `FE_TOWARDZERO`, `FE_TONEARESTFROMZERO` | every clang | another object, with one warning in the included file ("pragma STDC FENV_ROUND is not supported"): clang does not make the program round that way, and does round in that direction what it computes itself, which is every constant of the source. No returned value differed on the inputs of the scan (clang 18.1, 21.1, Apple clang 21); what such a build loses is the proof, whose error bounds are constants rounded to nearest. `FE_UPWARD` gave another object with clang 18.1 and stopped the others, at a `static_assert` of `src/constants.h` that names an epsilon and not the cause |
| `GCC optimize("fp-contract=fast")` | GCC 13.3 to 16.2 | 1,028 fused multiply-adds (13.3, 14.2, 15.2), **wrong signs** for 34,293 of the 920,000 corpus cases |
| `GCC optimize` with `"fast-math"`, `"unsafe-math-optimizations"`, `"finite-math-only"` or the three options of reassociation | GCC 13.3, 14.2, 15.2 | compiled, with **wrong signs** for 67,194 to 68,594 (under `"finite-math-only"` no wrong sign, and no `SHEWCHUK_SIGN_NOT_FINITE`): these GCCs change no macro for the pragma where the guard, which refuses the option of that name, could test it. GCC 16.2 does, and the guard refused |
| `GCC target("fpmath=387")`; `("fma")`, `("avx2")`, `("arch=x86-64-v3")` for a target without them | GCC for x86-64 | another object: x87 arithmetic behind a guard that had read `FLT_EVAL_METHOD` as 0; other instructions (no fused multiply-add: the project's `-ffp-contract=off` still held). Nothing was run with them |
| `fp_contract(on)` | MSVC 19.52 | 790 fused multiply-adds (659 where the model is `/fp:strict`, under which MSVC takes the pragma too), and **wrong signs** for 42,151 of the corpus cases, the count of `/fp:contract`: `orient3d` of (0x1.70ce137c5dbc5p-125, 0x1.70ce137c5dbc5p-128, 0x1.1df92397d3824p-122), (-0x1.cc89f02fbcfc2p-126, -0x1.cc89f02fbcfc2p-129, -0x1.013ff07c7b7b1p+158), (0x1.2b374bac7b550p+147, 0x1.2b374bac7b550p+144, 0x1.7e4721993fee3p+155), (-0x1.2c3fa2fdb4cddp+152, -0x1.2c3fa2fdb4cddp+149, -0x1.013ff07c7b7b1p+158) returns -0x1.a5ef179d9edd9p+403 where the determinant is zero |
| `float_control(precise, off)` | MSVC 19.52 | **wrong signs** for 47,963 of the corpus cases, and -1 in place of `SHEWCHUK_SIGN_NOT_FINITE` on every one of 5,256,724 calls with a coordinate that is not finite, as under `/fp:fast`: `orient2d` of (-0x1.4baa63aaa527bp-48, -0x1.d34fa325c8466p-65), (0x1.c4f1f5a1d0128p-77, -0x1.54c0ad805fbd1p-139), (-0x1.a9d4b585479a5p+131, 0x1.804c424f2a6c8p+78) returns 0 where the exact sign is +1. (Where the model is `/fp:strict` MSVC does not take the pragma: C3199) |
| `optimize("", off)` | MSVC 19.52 | another object, and no result differs |

MSVC changes none of its `_M_FP_` macros for a pragma (asked with an
`#ifdef` behind each pragma), so the guard of `src/predicates.cpp`, which
refuses `/fp:contract` and `/fp:fast`, saw neither of the two.

**Why `clang optimize off` contracts.** The pragma gives every function
that is defined behind it the attribute `optnone`, and in a function with
that attribute the front end of a clang newer than 18 computes
`a * b + c` as one `llvm.fmuladd`, which the code generator makes a fused
multiply-add where the target has one. It does so whatever `-ffp-contract`
says, to the driver or to the compiler proper, and whatever a contraction
pragma at file scope says; only a pragma inside the function takes it
back. A function written with `__attribute__((optnone))` gets the same,
and `-O0` on the command line does not: there the attribute is added
behind the front end. (Read in the LLVM IR of a function of one line,
`-S -emit-llvm`, with Apple clang 21 and LLVM clang 22: `call double
@llvm.fmuladd.f64` in the function with the attribute, `fmul` and `fadd`
in the one without. The 641 are the expressions of that shape in
`src/predicates.cpp`: the count is the same with Apple clang 21 for arm64
and with clang 21.1 for x86-64, where the counts of the contraction modes
differ.) So the remedy is to end the region, and forbidding contraction
does not help.

**The remedy is in the sources.** Both include `src/pragma_state.h` in
front of every other file, in the place of a blank line, so that no line of
code has another number. It has, by compiler:

| Compiler | Line | What it does |
|---|---|---|
| clang, clang-cl | `#pragma clang optimize on` | ends a region of `clang optimize off` |
| | `#pragma optimize("", on)` | ends a region of Microsoft's `optimize("", off)`, which clang reads where it has Microsoft's extensions; elsewhere it ignores the line, and the warning for that is switched off around it |
| | `#pragma float_control(precise, on)` | the value-safe model again, whatever `float_control(precise, off)`, `clang fp reassociate(on)` or `clang fp reciprocal(on)` said: no reassociation, no arithmetic that may ignore the sign of a zero, a NaN or an infinity, no reciprocal in the place of a division. The pragma also allows contraction within an expression, so it stands in front of the line for contraction. For a target for which clang has no strict floating-point semantics (WebAssembly, 32-bit Arm, MIPS) clang ignores it, as it ignores `float_control(precise, off)` there; the warning for that is switched off around it. Since the second review of this work (below, "All that such a header can leave") |
| | `#pragma clang fp reassociate(off)` | no reassociation, whatever `clang fp reassociate(on)` said, also for such a target, where clang does act on that pragma. A clang that does not know the option would stop at this line: an unknown option of `#pragma clang fp` is an error and no warning (a made-up option, Apple clang 21 and LLVM clang 22). The third review reads clang as having `reassociate` since version 11; no clang older than 18.1 was run with the project |
| | `#pragma clang fp contract(off)` | no contraction, whatever a pragma said: `clang fp contract(fast)` and `(on)`, `STDC FP_CONTRACT ON`, `float_control(precise, on)`, the line above among them |
| | a `typedef` of an array type whose size is negative unless 1 + 2^-53 is 1 and 1 + 1.5·2^-53 is more than 1, as the compiler computes them | **refuses** a rounding direction other than to nearest: the first fails upward and to nearest with ties away from zero, the second downward and toward zero. With them it refuses `clang fp eval_method(extended)` for x86, under which the first fails too. The error names `shewchuk_refuses_fenv_round_or_eval_method`, and the line ends in a comment that says what to do. An error and no warning: `-w` and a system header do not lose it. Under `-frounding-math`, where the direction is the program's to set, the compiler computes both in the default direction, and the object is the one of `main` (Apple clang 21 and LLVM clang 22, arm64 and x86-64-v3) |
| GCC | `#pragma GCC reset_options` | the options of the command line again, whatever `GCC optimize` and `GCC target` pragmas said |
| MSVC | `#pragma float_control(precise, on)` | the value-safe model again, whatever `float_control(precise, off)` said |
| | `#pragma fp_contract(off)` | no contraction, whatever `fp_contract(on)` said |
| | `#pragma optimize("", on)` | ends a region of `optimize("", off)` |

Each line undoes what a file in front may have set and does nothing where
there was none. The rounding direction is refused and not put back: the
pragma that would put it back, `STDC FENV_ROUND FE_DYNAMIC`, is one that
clang itself reports as not supported, and `FE_TONEAREST` would take a
user's `-frounding-math` away. For a target for which clang ignores
`STDC FENV_ROUND` (WebAssembly; it says so in a warning) there is nothing
to refuse, and the tests require that the objects are then those without
the pragma. MSVC's three lines were chosen among five candidates on hosted
runners, by what each took back; the other two, `float_control(except,
off)` and `fenv_access(off)`, would take back what the project leaves.

**A header of a consumer's directory, in the place of one of the standard
library's.** Such state can also come from a file that is read behind the
first line of the source: a header that the source asks for. A directory
that a consumer gives every target (`include_directories()` in a directory
above the library's, `-I` in `CMAKE_CXX_FLAGS`) stands on the library's
command line in front of the project's own and is searched in front of the
system's. A file of it with the name of a header of the standard library,
a `float.h` or a `stdint.h` of the consumer's own that goes on to the
system's with `#include_next`, is read where `<cfloat>` or `<cstdint>`
asks for that header. (Which headers can be had that way depends on the
standard library: the `<cmath>` of libstdc++ asks for `math.h` with
`#include_next` itself, which does not search a directory in front of its
own, and the one of libc++ and of MSVC's library with `#include`.) With
`src/pragma_state.h` read once, in front of the other files, which is what
the sources did until the review of this work (the pull request at
22bf078), a consumer with

```cmake
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/compat")
add_subdirectory(shewchuk-revisited)
```

and a `compat/float.h` of two lines, `#pragma GCC
optimize("fp-contract=fast")` and `#include_next <float.h>`, got without a
message, from GCC 16.2 for arm64, a library with 998 scalar and 33
two-lane fused multiply-adds, whose `shewchuk_orient2d` returns
0x1.87860af423938p+212 for the points of kind (A), where the exact sign is
negative, and whose `incircle` returns -0x1.f9e32e36e1b58p-264 for the
points of kind (B), where the determinant is zero. With `#pragma clang fp
contract(fast)` in that file, Apple clang 21 for x86-64-v3 gave 518 (424
scalar, 94 packed), and -0x1.3b8ec354ec74ap-235 for that `incircle`. The
objects are those that `main` made under the same pragma in a file
included by a flag. Every compiler of the CI did the same on that tree
(the workflow `Consumer flags`, run once against it; `-O3`): 1,028 fused
multiply-adds with GCC 13.3, 14.2 and 15.2, 609 with clang 18.1 for arm64,
502 and 518 with clang 21.1 for x86-64 with `-mfma` and for x86-64-v3, 526
with Apple clang 21, 633 with clang-cl 22.1 (`-O1`), and with MSVC 19.52
and `#pragma fp_contract(on)` in that file 790 (659 where the model is
`/fp:strict`), which are the counts of the table above.

So the state is put back, or refused, again behind every file that is not
the library's own. `src/fp_environment.cpp` reads `src/pragma_state.h`
again in the two places where it includes such files, and the four headers
of the library that include headers of the standard library
(`constants.h`, `filter_guard.h`, `integer_stage.h`,
`fp_environment_bits.h`) read it behind them, through
`src/pragma_state_again.h`. No line of the library's code and no
declaration of it then stands between a header of the standard library
and a read of `src/pragma_state.h` (for the one header of the library's
own that is found the same way, see "The library's own public header"
below). That holds for a file without an include
guard too, which is read again each time a header of the library names the
header it stands for (a `climits` of the consumer's, named by
`filter_guard.h` and by `integer_stage.h` behind the sources' own
includes): the reason why the sources do not simply read the file a second
time behind their own includes. `src/pragma_state_again.h` does nothing in
a translation unit that is not a source of the library: a test or the
benchmark harness that includes a header of the library keeps the pragma
state it has. Each read stands in the place of a blank line, and no file
that the sources include moved, so the compiler sees the tokens it saw, in
their order.

What the library cannot put back is the state in which the standard
library's own headers behind such a file are compiled: their code is not
the library's. The library calls `std::fabs` and `std::memcpy` of them
(and `std::fegetround` where it reads no control register). No object of
the library differed for that where it was tried: under a pragma that
changes how every function behind it is compiled, in a `float.h` of the
consumer's, which is the first header that the source of the predicates
reads (`clang optimize off` with Apple clang 21 and LLVM clang 22, `GCC
optimize("align-functions=64")` with GCC 16.2; by hand, at `-O3`), and in
a `stdint.h` (rows of the test, below). A standard library whose
`std::fabs` is a function that such a pragma changes would give another
object there, with the library's own code as it is; none of the CI is
known to. One case of this kind stops the build, with GCC for x86 on
Linux: behind a header of the consumer's with `#pragma GCC target("fma")`
that stands in front of `<string.h>`, the C library's own `memcpy` is a
function for that target (glibc defines it inline where `_FORTIFY_SOURCE`
is on), and GCC does not inline it into the library's code, which is
compiled for the target of the command line: "inlining failed in call to
'always_inline' 'void* memcpy(void*, const void*, size_t) noexcept':
target specific option mismatch" (GCC 15.2 for baseline x86-64 and for
32-bit x86, with that pragma in a `cstring` and in a `climits`: the first
two forms of a row of the test, in the legs `linux gcc -O2` and `linux gcc
i386 sse2`). A build that does not build, at a message of GCC's own that
names neither the header nor the pragma. The rows of GCC that ask for
contraction in such a header therefore ask for no instruction in their
file, and are run where the build is known to have one with its flags
(arm64, s390x, 32-bit Arm with VFPv4; not for x86).

**The library's own public header, found on the include path.** One file
of the library is found as a header of the standard library is. The
sources ask for the public header as `"shewchuk/predicates.h"`; no file
of that name stands next to them, so the compiler looks for it on the
include path, and a consumer's directory stands there in front of the
project's own `include`. A `shewchuk/predicates.h` of the consumer's is
then read in its place. `src/predicates.cpp` includes that header last,
behind the read of `src/pragma_state.h` in `integer_stage.h` and in front
of all the code of the predicates, and `fp_environment_bits.h` in front
of its own code. Until a third review of this work (the pull
request at 93c970c) nothing read `src/pragma_state.h` behind it, and the
documents called such a file one "with declarations, and not defended".
It needs no declaration and no macro of its own. A file of two lines that
goes on to the library's header and leaves a pragma behind it,

```c++
#include_next <shewchuk/predicates.h>
#pragma GCC optimize("fp-contract=fast")
```

in the directory of the consumer above, gave without a message on the
tree of 93c970c (Release; the review found it, and each number was made
again):

| The second line | Compiler | The library |
|---|---|---|
| `#pragma GCC optimize("fp-contract=fast")` | GCC 16.2, arm64 | 1,031 fused multiply-adds, byte for byte the object that `main` at 5a51fb1 makes for the kinds (A) and (C); `shewchuk_orient2d` returns 0x1.87860af423938p+212 for the points of kind (A), where the exact sign is negative, and `incircle` -0x1.f9e32e36e1b58p-264 for those of kind (B), where the determinant is zero |
| `#pragma GCC optimize("fast-math")` | GCC 16.2, arm64 | no fused multiply-add; **1,512 wrong signs** on 20,000 near-degenerate calls (5,000 of each predicate), 0 for the first input of the second review where the exact sign is +1, and +1 in the place of `SHEWCHUK_SIGN_NOT_FINITE`. GCC 16's guard, which refuses this pragma in a file that a flag includes, is read in front of the header |
| `#pragma float_control(precise, off)` | Apple clang 21, arm64 | 39 fused multiply-adds, byte for byte the object that `main` at 5a51fb1 makes under that pragma in a `float.h`; 0 and -0x1p-46 for the two inputs of the second review, **1,512 wrong signs** of those 20,000, -1 for a coordinate that is not finite |
| `#pragma clang fp contract(fast)`; `#pragma clang optimize off` | Apple clang 21, arm64 | 526 and 641 fused multiply-adds (no wrong sign on those calls) |

So `src/predicates.cpp` reads `src/pragma_state.h` once more, behind that
include, and `fp_environment_bits.h` reads it a second time (through
`src/pragma_state_again.h`), each in the place of a blank line. With the
two reads every consumer of the table gets the project's object, byte for
byte, and its values, with no wrong sign on the 20,000 calls (GCC 16.2,
Apple clang 21 and LLVM clang 22 for arm64). No line of the library's
code stands between a file that the include path decides on and a read of
`src/pragma_state.h` since. (`fp_environment_bits.h` now reads it twice
within three lines, behind `<cstdint>` and behind the public header. The
first of the two is needed by no test since: the one source that reads
that header has read the public header before, so nothing of the library
stands between them. It stays so that the rule has no exception.)

One case of this file stays as it was, and it is of the kind that is not
defended (below): the pragma IN FRONT of the `#include_next`. The
functions of the library are then first declared under the state that the
consumer's file set, and every read of `src/pragma_state.h` comes behind
those declarations. GCC compiles a function with the optimization options
of its first declaration: with `#pragma GCC optimize("fp-contract=fast")`
in front, GCC 16.2 for arm64 makes an object with 22 scalar and 24
two-lane fused multiply-adds, the object of the prefix header below (with
the two reads; without them it was the one of the first row). A clang
does not keep contraction, a model or `optimize off` for a declaration
(with the pragmas of the table in front of the `#include_next` it makes
the project's object), and does keep the attributes of a `#pragma clang
attribute push` that is still open there (below).

**All that such a header can leave.** The reads were there, and what they
put back with a clang was what `src/pragma_state.h` had been written for
when the only file in front was one that a flag includes: contraction, an
optimization pragma, a rounding direction. A file that a flag includes is
read in front of the guard of `src/predicates.cpp` too, and the guard
answers more than those three: reassociation and the other unsafe math
optimizations, by clang's error for a `float_control` pragma of the
guard's own, and a compiler that may assume that no value is a NaN or an
infinity, by clang's diagnostic ([Refused](#refused)). The guard is read
once, in front of every other line. A header that the sources ask for is
read behind it, and a pragma of such a header that asks for what the guard
refuses reached the library's code. A second review, of the pull request
at baefde9, built the consumer above with a `compat/float.h` of `#pragma
float_control(precise, off)` and `#include_next <float.h>`. Apple clang 21
and LLVM clang 22 for arm64 made, without a message, a library whose
`shewchuk_orient2d` returns 0 for (-0x1.3d8de11ce6bc4p-1,
-0x1.f65888b9d3c7cp-1), (-0x1.bc0b472f5a282p+3, -0x1.58c4dcb76b96cp+3),
(0x1.8f62f5e72178cp+3, 0x1.164f296b3228cp+3) and -0x1p-46 for
(-0x1.f41d6e9b67be3p+1, -0x1.bac857fec0084p+1), (-0x1.e0ed93c3d1692p+3,
-0x1.ad00bfe87a2b6p+3), (0x1.3dd75512c522ep+1, 0x1.20c6cc7a0a2bp+1). The
exact sign of both is +1, and the project's build returns
0x1.de29da9bfd2aap-46 and 0x1.8f830ded6982p-51. On 20,000 near-degenerate
calls, 5,000 of each predicate, 1,473 signs were wrong, of the returned
double and of the returned int alike, and a coordinate that is not finite
gave -1 in the place of `SHEWCHUK_SIGN_NOT_FINITE`. The object had no
fused multiply-add: the line for contraction had taken that part of the
pragma back, and no line the rest. (`main` returns the same for those
inputs, from an object with 39 fused multiply-adds as well.) With `#pragma
clang fp reassociate(on)` in that file the object was another one too,
without a message and without a wrong sign on those calls (on the corpus,
reassociation alone changes 284 or 545 values and no sign:
[Options behind the project's own](#options-behind-the-projects-own)).
With `clang fp reciprocal(on)` it was the project's: the source has no
division.

So the branch for a clang has two more lines, `#pragma
float_control(precise, on)` and `#pragma clang fp reassociate(off)` (the
table above). With them that consumer gets the project's object, byte for
byte, under each of the three pragmas, and its library returns what the
project's returns, with no wrong sign on those 20,000 calls (Apple clang
21 and LLVM clang 22 for arm64; with Apple clang 21 for x86-64-v3 the
object under the first of them, built and not run). GCC and MSVC were not
affected. GCC's one line puts back every
option, the fast-math family among them (GCC 16.2: the project's object
under `GCC optimize("fast-math")`, `("unsafe-math-optimizations")` and
`("fp-contract=fast")` in such a header), and the branch for MSVC had its
line for the model (read, not run for this).

In a file that a flag includes, these pragmas are still refused and not
put back, as on `main`: such a file is read in front of the guard, which
stops at clang's error ("'#pragma float_control(except, on)' is illegal
when precise is disabled"). Either way no such build is made without a
word.

What is left, with a clang, is a target for which it has no strict
floating-point semantics (WebAssembly, 32-bit Arm, MIPS). There it ignores
every `float_control` pragma, and says so in a warning: the one of a
consumer's header, which then does nothing, and the library's own, which
has nothing to put back for it. `clang fp reassociate(on)` it does act on,
which is what the second line is for. `clang fp reciprocal(on)` it acts on
too, and for such a target nothing puts it back: the pragma that would,
`clang fp reciprocal(off)`, is one that clang has had only since version
18 (what an older one makes of it was not tried), and the pragma changes
no object of a source that has no division. (Read in the LLVM IR of a few functions behind
`src/pragma_state.h`, with LLVM clang 22 for wasm32, for 32-bit Arm and
for MIPS; the rows of the test are run in the leg `wasm32 emscripten`.)

**With GCC 16 the guard comes first.** `src/predicates.cpp` reads its guard
in front of `src/pragma_state.h`, and GCC 16 changes `__FAST_MATH__`,
`__ASSOCIATIVE_MATH__` and `__FINITE_MATH_ONLY__` for an `optimize` pragma
before the guard is read. So a file with `GCC optimize("fast-math")` (or
one of the other three of that row) is refused there, by the `#error`
that names the option of that meaning, as it was on `main`; with GCC 13.3
to 15.2 the pragma is taken back and the object is the project's. Either
way no such build is made without a word. (In a header of a consumer's
directory the same pragma is read behind the guard, and is taken back by
GCC 16 too.)

**Left as they are.** Pragmas that ask for stricter exception semantics:
`clang fp exceptions(strict)` and `(maytrap)`, `STDC FENV_ACCESS ON`,
`float_control(except, on)`, MSVC's `fenv_access(on)`. They give another
object, without a fused multiply-add, as the option of that meaning does
(`-ffp-exception-behavior=strict`, `/fp:except`), which the project does
not undo either and under which no result differs
([Options behind the project's own](#options-behind-the-projects-own)).
`STDC FENV_ROUND FE_DYNAMIC` and `FE_TONEAREST` give the project's object
with these clangs. And one pragma that changes nothing in this library:
`clang fp reciprocal(on)`, for a target where clang ignores the line that
puts the model back ("All that such a header can leave", above).

**Put back incompletely: GCC's pragma for a lower optimization level.**
Behind `GCC optimize("O0")` the object is another one in spite of
`reset_options` with GCC 13.3, 14.2 and 15.2, without a fused
multiply-add. With GCC 15.2, and with 13.3 for arm64, it has the
instructions of the project's object in their order and differs in where
they stand. With GCC 13.3 and 14.2 for x86-64-v3 it has nearly half as
many again (60,012 against 42,157 at `-O2`), behind `("O1")` as well: the
code of neither level. `("O3")` and `("Ofast")` are put back whole by all
of them, and GCC 16.2 puts back `("O0")` too. No way is known for the
source to see such a pragma with these GCCs (they do not change the
macros of the fast-math family for a pragma either), and nothing was run
with such an object: it is one of
[Flags enforced, but not tested](#flags-enforced-but-not-tested), like an
optimization level among the flags, and the tests print it and do not
require it.

**Not defended.** A file in front of the source can hold any code. It can
define a macro that the guard tests, or a macro over a name that the
library uses, or declare a function of the library under the state it
sets (GCC keeps the optimization options of the first declaration of a
function). For the last no file written to break the library is needed.
An ordinary prefix header is enough: one that sets an option for its own
code, includes the library's public header, and puts the options back,

```c++
#pragma GCC optimize("fp-contract=fast")
#include <shewchuk/predicates.h>
#pragma GCC reset_options
```

given with `-include` in `CMAKE_CXX_FLAGS`. The predicates are then
compiled with the options of their first declaration, and the library's
`#pragma GCC reset_options` behind it changes nothing about that: GCC
16.2 for arm64 at `-O3` makes an object with 22 scalar and 24 two-lane
fused multiply-adds (with `optimize("O3")` in that place the object is
the project's). The file need not be one that a flag includes. A header
of a consumer's directory does the same: a `float.h` with those three
lines in front of its `#include_next <float.h>` (GCC 16.2 for arm64 at
`-O2`: 23 fused multiply-adds), and a `shewchuk/predicates.h` of the
consumer's with the pragma in front of the library's header ("The
library's own public header", above). And a clang has the class too, by
another pragma: with `#pragma clang attribute
push(__attribute__((optnone)), apply_to = function)` in front of the
public header and `#pragma clang attribute pop` behind it, the functions
that the header declares have that attribute, under which clang's front
end contracts whatever the options and the pragmas say ("Why `clang
optimize off` contracts", above): 23 fused multiply-adds in the object of
the predicates, without a message (Apple clang 21 and LLVM clang 22 for
arm64 at `-O1`, in a file that a flag includes). The line is: the library
puts back, or refuses, the
compiler state that a pragma leaves about how arithmetic is compiled and
that a source can put back or
see. It does not defend against the macros and the declarations of a file
in front. `SHEWCHUK_PRAGMA_STATE_AS_FOUND` is such a macro, and the
project's own: it leaves `src/pragma_state.h` out, for the scan and for
one negative control (below).

Nor is pragma state that is not about how arithmetic is compiled put
back. Each of these gives another object in a build that does not stop
(two of them with a warning), from a file that a flag includes and from a
header of a consumer's directory alike, so the rule "the project's
object, or no build" does not hold for them. The same on `main`. Nothing
was run with such objects.

- `#pragma pack(1)`: another object of `src/predicates.cpp` (Apple clang
  21, which warns about it, and GCC 16.2).
- `#pragma GCC visibility push(hidden)`: another object of both sources,
  without a fused multiply-add.
- `#pragma clang section text="..."`: another object of both sources (of
  `src/predicates.cpp` alone from a `float.h`, which the other source
  does not read), without a message.
- `#pragma function(fabs, memcpy)`, where a clang has Microsoft's
  extensions (`-fms-extensions`; clang-cl always has them): the compiler
  no longer treats the two as built in, and the object of the predicates
  has 28 calls of `fabs` and 78 of `memcpy` where the project's has none,
  without a message (Apple clang 21 and LLVM clang 22 for arm64 with
  `-fms-extensions`, at `-O1`; without that option the pragma is an
  unknown one, ignored with a warning). `#pragma intrinsic(fabs, memcpy)` behind it does not take that
  back with a clang (the same object), so the sources have no line for
  it. No value can differ, since the C library's `fabs` and `memcpy`
  compute what the instructions do; every filter then calls the C
  library. MSVC documents the same for its own pragma of that name (read,
  not run).
- `#pragma clang attribute push` in one header, with its `pop` in a later
  one. A `cstring` of the consumer's without an include guard that pushes
  on its first read and pops on its second encloses the code of
  `filter_guard.h`, which reads `<cstring>` in front of its code as
  `integer_stage.h` does behind it. With `optnone` the object of the
  predicates is another one, with seven warnings ("always_inline
  attribute ignored"); with `noinline` another one without any message
  (Apple clang 21 for arm64, `-O1`). `src/pragma_state.h` has no answer
  to it: no source can pop a push that it does not know of. A push that
  one file leaves open to the end of the translation unit is clang's own
  error. The region that two reads of a header of the standard library
  can enclose is the code of `filter_guard.h`, which by its own account
  does not depend on the floating-point flags.

**What it changes for a build that has no such file: nothing.** The six
objects of the shipped library and of its test-only builds are byte for
byte those of `main`, in Release, RelWithDebInfo and Debug: with GCC 13.3
(arm64, x86-64-v3), 14.2 and 15.2 (x86-64, x86-64-v3), clang 18.1 (arm64)
and Apple clang 21 on hosted runners (the workflow `Consumer flags`), and
with GCC 16.2, Apple clang 21 and LLVM clang 22 on the development machine
(the clangs for arm64, baseline x86-64 and x86-64-v3). With clang 21.1 for
Linux, MSVC 19.52 and clang-cl 22.1 the Release objects are byte for byte
`main`'s, and those with debug information differ in their sections of
debug information and in no other (`.debug_line`; `.debug$S`, `.debug$T`
and MSVC's `.chks64`, which holds a checksum of every other section):
these compilers record a checksum of every source file there, and a
comment of `src/predicates.cpp` changed (clang-cl also records its command
line, which has one more option since the remedy for kind (B)). The
sections of code and of data and their relocations are the same, one by
one. Both comparisons were made again with the two lines that the second
review brought, which set the floating-point model of every compilation
with a clang where the lines before them only ended what a file had
begun: the same, with every one of these compilers. And with a clang
`library.forced_include` holds it in every leg, for the flags of the leg
at the test's optimization level: its row `lines-left-out` compiles the
sources without the lines and requires the objects of the sources with
them.

Three kinds of file are not `main`'s, and none of them is machine code.
The first is the bitcode that a clang makes
for link-time optimization (`-flto`, `-flto=thin`: the copies of the
library that the test suite builds that way, and the library of a consumer
who asks for it). It records, for each statement of inline assembly, where
in the translation unit the statement stands, and the lines that include
`src/pragma_state.h` moved that. Disassembled, the bitcode of both sources
differs from `main`'s in that metadata (`!srcloc`) and, for thin link-time
optimization, in the hash of the module, which is made from the file; no
instruction and no attribute of a function differs (LLVM clang 22 for
arm64 at `-O3`, thin and full, with `llvm-dis`; the review of the pull
request read 13 pairs of such objects of Apple clang 21 the same way,
with debug information also the checksum of the source file). The second
is the assembly that the budget tests have the compiler write for the
library (`shewchuk_predicates_budget_assembly`), in a tree with debug
information and with a clang: its `.file` lines name a checksum of every
source file, and files of `src/` changed. The assembly of both sources
differs from `main`'s in those lines and in no other (Apple clang 21 and
LLVM clang 22, for arm64, baseline x86-64 and x86-64-v3, at `-O2 -g` and
`-O0 -g`: 24 files; without `-g` they are the same files, and GCC 16.2
writes the same file with it). The third is GCC's object for link-time
optimization, which three test-only targets are
(`shewchuk_predicates_lto_contracted`,
`shewchuk_fp_environment_fast_math`,
`shewchuk_fp_environment_portable_fast_math`). That it differs from
`main`'s says nothing either way: such an object is not the same file for
the same source compiled twice, and with `-frandom-seed=1`, which makes
it one, it is another file for a source with one comment made longer,
whose machine-code object is the same (GCC 16.2). The second review found
these two.

**What it changes besides.** Five things, the first three wanted and the
last two consequences of the lines for the value-safe model:

- *The lines hold to the end of the translation unit.* A source has no way
  to put `optimize off` or a contraction mode back for a file behind it.
  In the project's build nothing stands behind a source of the library:
  the target `shewchuk_predicates` is never a unity build
  (`UNITY_BUILD OFF`, `src/CMakeLists.txt`), also where a consumer sets
  `CMAKE_UNITY_BUILD`. Until then such a consumer got the library as one
  object of a unity file, which compiled without a warning to other
  object code than the two (GCC 16.2, Apple clang 21). In an amalgamation
  of another build, code behind a source of the library is compiled in
  the state that the lines leave: with GCC the options of the command
  line, with a clang not (the last point of this list).
- *With a clang, contraction within an expression can no longer be asked
  for by an option either.* A pragma of the source has the last word over
  the command line: `-Xclang -ffp-contract=on` and `=fast-honor-pragmas`
  behind the project's options, which contracted, now give the project's
  object, and the source compiled outside the project's build with clang's
  default, which is `on`, has no fused multiply-add (it had 629 with Apple
  clang 21 for arm64 at `-O2`). Not `fast`: `-Xclang -ffp-contract=fast`
  behind the project's options, and `-ffp-contract=fast` in a build
  without them, tell the code generator to fuse whatever the source says,
  and still do (536 and 523 fused multiply-adds with Apple clang 21 for
  arm64 and x86-64-v3, 519 and 415 with LLVM clang 22, at `-O3`; with
  Apple clang 21 these are byte for byte the objects that `main` makes
  with that flag in front of the project's options). GCC's line puts the
  command line back and so takes back no option; nor do MSVC's take back
  `/fp:contract` or `/fp:fast`, which the guard refuses.
- *A copy of the library that is to contract needs the macro.*
  `negative_control.lto_fast_math_caller` builds one with
  `-ffp-contract=fast` and link-time optimization, where the code is
  generated at link time from what the front end marked; with the pragma
  nothing was marked, and the control failed in every clang leg that has
  it until that copy was compiled with `SHEWCHUK_PRAGMA_STATE_AS_FOUND`.
- *With a clang, the value-safe model is the source's too, behind the
  guard.* `#pragma float_control(precise, on)` and `#pragma clang fp
  reassociate(off)` have the last word over the command line, like the
  line for contraction. For an option that the guard sees, nothing
  changes: the guard is read in front of them and refuses as it did. For
  what the guard does not see
  ([What the guards cannot see](#options-behind-the-projects-own)), the
  build is another one than it was and no more the project's than it was.
  With `-w -Xclang -menable-no-nans` among a consumer's flags, where `-w`
  silences the diagnostic that stops the source, the object is another
  one than before the lines and not the project's, and the sign-returning
  functions still do not return `SHEWCHUK_SIGN_NOT_FINITE` for a
  coordinate that is not finite: +1 where they returned -1 (four calls;
  no wrong sign on 20,000 finite ones either way; Apple clang 21 for
  arm64). And for a target where clang ignores the `float_control` pragma
  of the guard, where every spelling of reassociation compiles, the
  second line takes the permission to reassociate back from an option
  too: behind `-fassociative-math -fno-signed-zeros -fno-trapping-math`
  the instructions of a function that stands behind the lines are marked
  `nsz` where they were marked `reassoc nsz`, behind `-Xclang
  -mreassociate` they are not marked, and behind
  `-funsafe-math-optimizations` they keep `nsz arcp afn` (read in the
  LLVM IR of four functions behind `src/pragma_state.h`, LLVM clang 22
  for wasm32). Nothing was built or run for such a target with such an
  option, and such a build stays one that nothing detects.
- *With a clang, code of another project behind a source of the library
  in one translation unit gets the library's model, and math functions
  that set `errno`.* Only an amalgamation of another build has such
  code; the project's build has none. `#pragma float_control(precise,
  on)` says more than "no reassociation": it also says that math
  functions set `errno`, and that holds, like the model, for everything
  behind it. Measured on six functions that are not the library's, behind
  `src/pragma_state.h` in one file (Apple clang 21 for arm64, `-O2`; with
  the lines as they are, with those of before the second review, and
  without them): with the default flags of the platform `std::fma` and
  `std::lrint` are calls of `fma()` and `lrint()` where they were one and
  two instructions; under `-frounding-math`, `-ffp-model=strict`,
  `-ftrapping-math` or `-ffp-exception-behavior=maytrap` `std::sqrt` is a
  call of `sqrt()` as well; under `-ffast-math`, `a / c + b / c` is two
  divisions again and `(a + b) - a` is computed. Nothing that such a
  build asked to be stricter is loosened: under those four options the
  additions, multiplications and divisions of that code are what they
  were with the lines for contraction alone. The library's own objects do
  not show it: its code calls no function of that kind
  (`library.forced_include`, row `lines-left-out`, holds that the lines
  change no object of the library).

**Tests.** `library.forced_include` (`cmake/CheckForcedInclude.cmake`)
compiles the two sources as the project does, with a file included in
front of them by a flag that stands in front of the project's options:
once empty, which gives the reference objects, and once per row. Every
compilation has the same command line and the same file names; only the
contents of the included file differ. A third source,
`tests/forced_include/control.cpp`, has code without the lines of
`src/pragma_state.h` and is compiled the same way: for a row that requires
the reference objects, the control's object must NOT be its reference, or
the pragma did nothing for the target and the row shows nothing.

The rows named `directory-` have the pragma in a header of a consumer's
directory instead: every compilation has a directory on its command line
where a consumer's stand, in front of the system's, which is empty but in
those rows. There it holds one file with the name of a header of the
standard library, which has the pragma and then reads the header that it
stands in front of (`#include_next`; with MSVC, which has no such
directive, by the full path that the compiler names for the header). The
control of those rows is `tests/forced_include/control_behind.cpp`, the
same functions behind the headers of the standard library, so that its
object changes only if the directory is searched in front of the
system's. One row of every compiler has its file in the place of the
library's own public header instead, `shewchuk/predicates.h` in that
directory: it reads the library's header first (`#include_next`; with
MSVC by its path in the tree) and has the pragma behind it. The control
includes the public header by the name the sources use, so its object
changes only if that file was read in the header's place.

| Rows | Compilers | Required |
|---|---|---|
| `clang fp contract(fast)`, `STDC FP_CONTRACT ON`, `float_control(precise, on)`, `clang optimize off`; with clang-cl also `optimize("", off)` | clang, clang-cl | both objects of the library are the reference objects, byte for byte, and the control's is not |
| `STDC FENV_ROUND FE_UPWARD`, `FE_DOWNWARD`, `FE_TOWARDZERO` | clang, clang-cl | `src/predicates.cpp` does not compile, at the line that names the cause; or, where clang ignores the pragma for the target, the control's object and the library's are the reference objects |
| `GCC optimize("fp-contract=fast")` (for x86 with `GCC target("fma")` in front of it), `GCC target("fpmath=387")` (x86), `GCC optimize("align-functions=64")` | GCC | the reference objects, and the control's is not. The third is there for `src/fp_environment.cpp`, whose object the pragmas about arithmetic do not change: without it no row of GCC's required that this source reads `src/pragma_state.h` |
| `GCC optimize` with `"fast-math"`, with the three options of reassociation, with `"finite-math-only"` | GCC | the reference objects (13.3 to 15.2), or the refusal of the guard that names the option (16.2) |
| `fp_contract(on)`, `optimize("", off)`, `float_control(precise, off)` | MSVC | the reference objects, and the control's is not; for the third, where the model is `/fp:strict`, MSVC's own refusal of the pragma |
| `STDC FENV_ACCESS ON`; `fenv_access(on)` with clang-cl and MSVC, `float_control(except, on)` with MSVC | all but GCC | nothing: printed |
| `directory-`: `clang fp contract(fast)` in a `float.h` | clang, clang-cl | the reference objects, and the control's is not: the consumer of the review |
| `directory-`: `clang optimize off` in a `climits` | clang, clang-cl | the same. Two headers of the library name `<climits>` behind the sources' own includes, and the file, which has no include guard, is read each time: the row needs the read of `src/pragma_state.h` behind the last of them, in `integer_stage.h`, which is there for the code of that header. Until the third review the row had `clang fp contract(fast)` and needed that read for the code of the predicates behind the header. Since `src/predicates.cpp` reads `src/pragma_state.h` behind the public header that code is protected a second time, and the row with contraction passed without the read in `integer_stage.h` (planted, Apple clang 21): hence a pragma that changes every function. With it the row fails without that read (Apple clang 21 for arm64 and x86-64-v3, LLVM clang 22), and also without the one in `filter_guard.h`, which no row needed before |
| `directory-`: `float_control(precise, off)` in a `float.h` | clang, clang-cl | the reference objects, and the control's is not: the consumer of the second review, and the row that needs `#pragma float_control(precise, on)`. Or, where clang ignores every `float_control` pragma for the target (WebAssembly), the control's object and the library's are the reference objects. A file that was not read gives that too, so the header is the one of the next row, whose control must change |
| `directory-`: `clang fp reassociate(on)` in a `float.h` | clang, clang-cl | the reference objects, and the control's is not. Where clang ignores `float_control` for the target, the row needs `#pragma clang fp reassociate(off)`; elsewhere either of the two lines is enough for it |
| `lines-left-out`: no pragma; the file defines `SHEWCHUK_PRAGMA_STATE_AS_FOUND`, which leaves the lines of `src/pragma_state.h` out | clang, clang-cl | the reference objects, and the control's is not (it has a function behind that macro). The lines change nothing where no file left anything to put back. This is the row that needs `#pragma clang fp contract(off)`, and needs it behind `float_control(precise, on)`: that pragma allows contraction within an expression in every compilation, so without the line for contraction the reference objects contract like the objects of every row, and the rows that ask for contraction, which compare with the reference, pass |
| `directory-`: `STDC FENV_ROUND FE_UPWARD` in a `stdint.h` | clang, clang-cl | refused at the line that names the cause, or ignored for the target: the refusal holds behind a header as it holds behind a file that a flag includes. In the header of the next row, whose control shows that such a file is read: a row that may be "ignored" shows nothing if its file is not read at all, and a `math.h` is not read where the standard library is libstdc++, whose `<cmath>` asks for it with `#include_next` |
| `directory-`: `clang optimize off` in a `stdint.h`, and for x86 in an `xmmintrin.h` | clang, clang-cl | the reference objects, and the control's is not. Both sources read `<cstdint>`, so the first asks `src/fp_environment.cpp` too, whose object the pragmas about arithmetic do not change; the second is the header that this source includes for x86 behind a header of the library, and needs the read behind it |
| `directory-`: `GCC optimize("fp-contract=fast")` in a `float.h` and in a `climits`, where the build is known to have a fused multiply-add with its flags (arm64, s390x, 32-bit Arm with VFPv4; for x86 the test does not ask, so these rows are not run there, also not for x86-64-v3, which has one); `GCC optimize("align-functions=64")` in a `stdint.h`, in a `climits` and, for x86, in an `xmmintrin.h` | GCC | the reference objects, and the control's is not. The row with `align-functions=64` in a `climits` is run on every leg: it needs the read of `src/pragma_state.h` in `integer_stage.h`, which for baseline x86-64 and 32-bit x86 no row needed while the contraction row was the only one with that header |
| `directory-`: `fp_contract(on)` in a `float.h`; `optimize("", off)` in a `stdint.h`, in a `climits` and in an `xmmintrin.h` | MSVC | the reference objects, and the control's is not. The row with a `climits` had `fp_contract(on)` until the third review, and has the pragma that changes every function for the reason of the row of a clang (not planted with MSVC) |
| `directory-public-header-`: a `shewchuk/predicates.h` that reads the library's header and then has `clang optimize off` (clang, clang-cl), `GCC optimize("align-functions=64")` (GCC) or `optimize("", off)` (MSVC) | all | the reference objects, and the control's is not: the file of the third review. A pragma that changes every function behind it, so that the row asks both sources on every target: it needs the read of `src/pragma_state.h` behind the public header in `src/predicates.cpp` (the object of the predicates) and the second one in `fp_environment_bits.h` (the object of the other source, where the target has a control register that it reads). The pragmas that gave wrong signs in that place (`GCC optimize("fp-contract=fast")` and `("fast-math")`, `float_control(precise, off)`, `clang fp contract(fast)`) and a rounding direction are rows of the long list, which the workflow `Consumer flags` runs |

It runs in every leg (51 to 99 seconds with a clang on Linux, 56 and 66
in the two sanitizer legs and 46 with Apple clang, 43 to 89 with GCC, 85
to 117 with MSVC, 83 with clang-cl, 50 for WebAssembly; run 47888124062,
with the rows of the three reviews: four or five files more for a header
of a consumer's directory, since the second review three more with a
clang and one more with GCC, and since the third one more with every
compiler, each a file to compile the three sources under. The runners
differ by more than a row adds: in the run before it, with the same rows,
it was 62 to 107 seconds with a clang on Linux and 28 with Apple clang).
Where the target
has no fused multiply-add
(WebAssembly) the rows that need one are not run, and the test says so.
`library.consumer_flags` has rows of this kind in a consumer project,
built through the generator
([above](#a-consumers-flags-in-front-of-the-projects-options)). Given
`main`'s tree in place of its own (`-DROOT=<directory>`), every required
row fails (`WRONG: not the reference object`, `NOT REFUSED`) but
`lines-left-out`, which asks about the lines of a file that `main` has
not, with every
compiler it was asked of: GCC 13.3, 14.2 and 15.2, clang 18.1 and 21.1,
Apple clang 21, clang-cl 22.1 and MSVC 19.52 on hosted runners (the
workflow `Consumer flags`: `tools/forced_include_evidence.py`, which runs
a longer list of rows, at the test's optimization level and at `-O3`), and
GCC 16.2, Apple clang 21 and LLVM clang 22 on the development machine. On
the tree of the pull request before its review (22bf078), which read
`src/pragma_state.h` once, the rows named `directory-` fail and the others
pass: with the three compilers of the development machine, and in the
workflow, run once against that tree, with every compiler of the CI (the
rows for contraction and for a pragma that changes every function; the row
for a rounding direction with Apple clang 21 and clang-cl 22.1). On the
tree before its second review (baefde9), which read the file behind every
header and had no line for the value-safe model with a clang, the two
rows with `float_control(precise, off)` and `clang fp reassociate(on)` in
a `float.h` fail and the others pass (Apple clang 21 and LLVM clang 22 on
the development machine). With `#pragma clang fp reassociate(off)` alone
taken out of the tree as it is, every row passes for a target where clang
has strict floating-point semantics, where the line in front of it has
done the same, and the row of that pragma fails for WebAssembly: the leg
`wasm32 emscripten` at the commit that did not have the line yet
(`directory-float-h-reassociate-on: WRONG: not the reference object`). On
the tree before its third review (93c970c), which read the file behind
the headers of the standard library and not behind the public header,
the row `directory-public-header-` fails in both objects and the others
pass (GCC 16.2, Apple clang 21 and LLVM clang 22 on the development
machine). With one of the two reads behind that header taken out of the
tree as it is, the row fails in the object of that source and every
other row passes: the object of the predicates without the read in
`src/predicates.cpp`, the object of `src/fp_environment.cpp` without the
second read in `fp_environment_bits.h` (the same three compilers).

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
| windows clang-cl `/arch:AVX2` | clang-cl 22.1 (the ClangCL toolset of Visual Studio 2026) | x86-64 with AVX2 and FMA | Release |
| linux gcc s390x, two legs with half of the tests each | GCC 13.3, the distribution's cross compiler | s390x: 64-bit, **big-endian**, FMA always available. Its programs run under an emulator, `qemu-user` 8.2 | Release, without the benchmark harness |
| linux gcc armv7 vfpv4, two legs with half of the tests each | GCC 13.3, the distribution's cross compiler | 32-bit Arm with hardware floating point, `-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard` (FMA available, no 128-bit integer). Its programs run under an emulator, `qemu-user` 8.2, also on a runner whose processor could run them | Release, without the benchmark harness |
| wasm32 emscripten | Emscripten 3.1.69 (clang 19.1) | WebAssembly, 32-bit, with threads. Its programs run under the Node.js of the runner image (24.22; not the distribution's `nodejs` 22.22, which the package of Emscripten brings for Emscripten's own tools) | Release, without the benchmark harness |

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

The last four rows are targets that the test suite was not written on.
[testing.md](testing.md#other-targets) says what each of these legs holds,
what it skips there and why, and what runs its programs. Four things about
them belong on this page:

- **What "supported" means for s390x and for 32-bit Arm.** The legs show
  the code that GCC generates for the target (for s390x: a big-endian
  one), executed by an emulator that computes every floating-point
  operation in software. Every test of the quick tier that can run there
  passes, with the recorded value hashes. No processor of the s390x
  architecture has run the library. For 32-bit Arm a processor has, and
  no leg holds it: until the leg was moved to the emulator it ran its
  programs on the processor of the hosted arm64 runner (a Neoverse N2, in
  its 32-bit state), and the quick tier passed there, with the same
  hashes, in the four runs that the finished leg made on such a runner.
  Not every run gets one: some hosted runners have a processor that
  executes no 32-bit program, and there the leg could not start one
  ([testing.md](testing.md#what-runs-the-programs-and-what-that-shows)).
- **`shewchuk_fp_environment()` cannot answer on s390x, 32-bit Arm and
  WebAssembly.** The library does not read the control register of the
  first two (`FPC`, `FPSCR`), and WebAssembly has none, so the function is
  its fallback code there: it always says `SHEWCHUK_FP_UNKNOWN` and never
  returns 0, as the header documents for a processor that the library does
  not know. The predicates are exact on these targets in the default
  environment, which is what the legs test; a caller there cannot have the
  library confirm that its thread is in that environment
  ([exactness.md](exactness.md#the-check-shewchuk_fp_environment)). On
  32-bit Arm Linux that matters for a program linked with `-ffast-math`,
  whose start-up code enables flush-to-zero: the function does not report
  it.
- **On wasm32 the source does not refuse reassociation.** It is the one
  supported target with clang on which it does not. Clang shows
  reassociation by no macro; the guard has a pragma that clang makes an
  error under it, and for WebAssembly clang ignores that pragma
  ([What the guards cannot see](#options-behind-the-projects-own)). In the
  leg (clang 19.1 of Emscripten 3.1.69), `library.refuses_reassociation`
  finds neither way of seeing it, requires no row and prints 14 as "NOT
  refused, undetected". Nine of them are rows that every other clang leg
  requires to be refused: `-fassociative-math -fno-signed-zeros
  -fno-trapping-math` behind the project's options (also with `-w`, and
  with the source read as a system header) and without them,
  `-funsafe-math-optimizations`, `-ffast-math -fno-finite-math-only`,
  `-ffast-math -fhonor-nans -fhonor-infinities` and `-Xclang
  -mreassociate` behind them, and the last also in front of them. The
  other five are reported in every leg: `-fno-signed-zeros`,
  `-freciprocal-math` and `-fapprox-func`, which clang's error refuses
  elsewhere, and the two options of contraction, which no compiler shows.
  `library.refuses_fast_math` prints three more for the source without
  the project's options (`-funsafe-math-optimizations`, the three options
  of reassociation, `-freciprocal-math`), which the other clang legs
  report as refused. What is refused there as everywhere: `-ffast-math`
  and `-Ofast`, everything that `library.refuses_finite_math` requires,
  and `-ffp-model=fast`, which that clang stops at an `#error` of the
  guard. The project's own build is not touched by this: its options come
  last, and the leg reproduces the recorded value hashes. A build that
  has such an option behind them (a compiler wrapper, the source copied
  into another build) reassociates without a word, and reassociation
  changes signs: `negative_control.fast_math` shows the 1996 file
  returning 42,584 wrong signs on a quarter of the quick corpus in that
  leg.
- **The stack on WebAssembly.** A call of `insphere` that its first filter
  does not decide needs about 234 KB of stack for the library
  ([below](#what-the-library-costs-a-program): that is the bound on the
  other targets of clang; the budget gate measures nothing for
  WebAssembly), and Emscripten gives a program 64 KB unless it is told
  otherwise (`-sSTACK_SIZE`, and `-sDEFAULT_PTHREAD_STACK_SIZE` for the
  stack of a thread it starts). With the default such a call does not
  return. Measured once, with the Emscripten and the Node.js of the leg,
  in a step that is not in the tree (run 47491057211): a program that
  calls `insphere` on five points of the unit sphere ended in
  "RuntimeError: memory access out of bounds", and with Emscripten's check
  of the stack pointer (`-sSTACK_OVERFLOW_CHECK=2`) in "stack overflow
  (Attempt to set SP to 0xfffdd5b0, with stack limits [0x00001830 -
  0x00011830])", which is 213,632 bytes below the top of the stack; the
  call before it, which the first filter decides, returned. The same with
  the library compiled without threads. Three calls (one that the first
  filter decides, the five points of the sphere, and coordinates from
  2^-400 to 2^400 with a repeated point) all returned under that check
  with a stack of 240 KB, and not with 224 KB. That is one program and no
  bound: a program that calls the library is linked with room to spare.
  The test programs of the leg have 8 MB, for both settings.

Also run by hand on the development machine, an arm64 Mac, but not in CI:
GCC 16 and LLVM clang 22.

### Flags enforced, but not tested

For these the project sets the options of the table above and nothing more is
known. Run the test suite: `differential.library` (the value hashes) and
`library.no_fma` are the tests that show whether such a build computes what
the tested ones compute.

- GCC and clang on other architectures and operating systems than those of
  the table: among them clang for 32-bit Arm and for s390x (the legs for
  these two build with GCC), every 32-bit Arm target without VFPv4 or with
  another float ABI, RISC-V, PowerPC, and WebAssembly outside Emscripten.
  `library.no_fma` knows the fused multiply-add instructions of x86-64,
  arm64, 32-bit Arm and s390x and reports itself as skipped elsewhere; the
  value hashes still apply. `shewchuk_fp_environment()` never returns 0 on
  a processor whose control register the library does not read, and
  `library.api` fails there until somebody has looked at the target
  (`tests/fp_environment_target.h`).
- MSVC for other targets than x86-64. (On x86-64 the `/arch:AVX2` leg is the
  one that counts: baseline x86-64 has no fused multiply-add instruction, so
  only there could `library.no_fma` and the hashes see MSVC contract. That
  the check reads fused multiply-adds in `dumpbin`'s disassembly is shown by
  `negative_control.no_fma_vector`, in every MSVC leg.)
- clang-cl for anything but x86-64 with `/arch:AVX2`, which is the leg of
  the table above. For baseline x86-64 the whole suite passed twice on a
  hosted Windows runner, by hand (the ClangCL toolset of Visual Studio
  2026, clang 22.1; the second time with the guard as it is now), every
  value hash equal to the recorded one. For arm64 Windows nothing was
  built: only the lines of the guard were tried for it, in a file of their
  own, and clang-cl 22.1 reads them without a message with the options of
  the table under `/W4 /WX`.
  In the leg, `library.no_fma` reads the objects with MSVC's `dumpbin`,
  which the leg has to name: it does not stand next to clang-cl's linker,
  where the build looks for it, and without the name the test reports
  itself as skipped. clang-cl has no reassociation control and no
  contraction control (`negative_control.fast_math` and
  `negative_control.fp_contract` are not built for it); what it has in
  their place is that the source does not compile there under either.
  Without the project's options clang-cl contracts, also under
  `/fp:precise` and with no option at all, and says so with
  `_M_FP_CONTRACT`: the library's `#error` stops such a build. Behind the
  options of the table, `/clang:-funsafe-math-optimizations`, the three
  options of reassociation, `/clang:-fno-signed-zeros`,
  `/clang:-freciprocal-math`, `/clang:-ffinite-math-only`,
  `/clang:-fno-honor-nans` and `/clang:-fno-honor-infinities` each stop it
  at an `#error` before it reaches the pragma: for a Windows target clang
  defines `_M_FP_FAST` under each of them. (`/clang:-ffinite-math-only`
  stops at the `#error` for `__FINITE_MATH_ONLY__`, which the guard tests
  first.) Contraction there depends on whom it is asked of. Asked of the
  compiler proper, `-Xclang -ffp-contract=fast`, `=on` and
  `=fast-honor-pragmas` behind the options of the table stop the source at
  the `#error` for `_M_FP_CONTRACT`: for this compiler, and for no other
  of the CI, the one request that the project's options do not take back
  behind them is refused. Asked of the driver, `/clang:-ffp-contract=fast`
  and `=on` there compile, with contraction off: the compiler proper reads
  the project's `-Xclang -ffp-contract=off` behind every option of the
  driver (until issue #125 the project had no such option, and the two
  were refused). With `/fp:fast`, `/fp:precise`, `/fp:strict` or
  `/fp:except` among the user's flags, in front of the options of the
  table, the source compiles, and so it does with any of the three
  `-Xclang` contraction modes there.
  `library.refuses_clang_cl` requires all of this in the leg, of the whole
  source.
- Clang with a GCC-style command line for a Windows target with the MSVC
  environment (`clang++` on Windows), which the project takes for a
  compiler of the first row of the table. Nothing was built for it. Its
  macros are those of clang-cl. `_M_FP_FAST`: under each option that lets
  the compiler assume that no value is a NaN or an infinity, ignore the
  sign of a zero, reassociate, or use reciprocals or approximate
  functions (seen under `-ffinite-math-only`, `-fno-honor-nans` and
  `-fno-honor-infinities`, each alone, `-fno-signed-zeros`,
  `-freciprocal-math`, `-fapprox-func`, `-funsafe-math-optimizations`,
  the three options of reassociation, `-Xclang -mreassociate` and
  `-Xclang -menable-no-nans`; Apple clang 21 and LLVM clang 22, for
  x86-64, arm64 and 32-bit x86). `_M_FP_CONTRACT`: under every
  contraction mode but `-ffp-contract=off`, its default among them. For
  Windows with the MinGW environment clang defines neither. So there the
  `#error` for `_M_FP_FAST` stops what clang's error and clang's
  diagnostic stop for other targets, and `-w` or a system header does not
  lose it. Not with `-frounding-math` or `-ffp-model=strict` among the
  same flags: clang then defines `_M_FP_FAST` under none of these options
  (the same two clangs, x86-64), they are stopped as for every other
  target, and `-w` and a system header lose `-fno-honor-nans` and
  `-fno-honor-infinities` given alone as they do there.
  `library.refuses_finite_math.windows_target` runs the rows of
  `library.refuses_finite_math` for that target with every clang of the
  CI, on the lines of the guard alone (they need no header of the
  target), and requires what is only reported for other targets: one of
  the two options alone stops at the `#error` for `_M_FP_FAST` also with
  `-w` and with the lines read as a system header. The rows of
  `library.refuses_reassociation` were run that way by hand, with Apple
  clang 21 and LLVM clang 22, and passed; no test runs them for that
  target.
- Optimization levels other than `-O0`, `-O2` and `-O3` (`-O1`, `-Os`,
  `-Og`, ...).
- With GCC 13.3, 14.2 and 15.2, a file included in front of the sources
  (`-include <file>`) with `#pragma GCC optimize("O0")`, and with 13.3
  and 14.2 for x86-64 also with `("O1")`: `src/pragma_state.h` puts the
  options of the command line back, and the object is another one all the
  same, without a fused multiply-add
  ([Pragma state from a forced include](#pragma-state-from-a-forced-include)).
- With a clang, options of the compiler proper and of the code generator
  among the user's flags (`-Xclang <option>`, `-mllvm <option>`) that
  change how code is generated and not what the arithmetic means: an
  optimization level given that way, `-no-implicit-float`, `-fno-builtin`,
  a target feature, a setting of the vectorizers or of instruction
  selection. The project's options do not undo them, any more than they
  undo `-O1` or `-march`. Of 86 options that were tried in that place,
  16 to 18 give another object than the project's, by compiler and target,
  none of them with a fused multiply-add. Four of those are the objects of
  driver options that the scan of
  [Options behind the project's own](#options-behind-the-projects-own)
  has run (stricter exception or rounding semantics,
  `-fdenormal-fp-math=preserve-sign`); nothing was run with the others
  ([A consumer's flags in front of the project's options](#a-consumers-flags-in-front-of-the-projects-options)
  has the list).
- `-frounding-math`, GCC's `-ffloat-store` and clang's `-ffp-model=strict` in
  the user's flags: the project's options do not undo them and the generated
  code differs. All three ask for stricter semantics, not looser ones, and
  no returned value differed on the inputs of the scan of
  [Options behind the project's own](#options-behind-the-projects-own),
  where they were behind the project's options.
- Every other floating-point option in the user's flags. The project's
  options undo the fast-math family and contraction and nothing else, and
  not every other option asks for stricter semantics. Seen on arm64: clang's
  `-fdenormal-fp-math=positive-zero` and `=preserve-sign`, which tell the
  compiler that subnormal numbers are read or produced as zero (assumption
  4 of [exactness.md](exactness.md)), stay on its command line behind
  `-fno-fast-math` (Apple clang 21, LLVM clang 22), and GCC 16 keeps
  `-fsignaling-nans` and `-fexcess-precision=fast`. `=preserve-sign` and
  `-fsignaling-nans` change the code generated for `src/predicates.cpp`
  there, the other two do not, and none of them brings a fused multiply-add.
  No returned value differed on the inputs of the scan of
  [Options behind the project's own](#options-behind-the-projects-own), in
  the default environment; what `=preserve-sign` does in a thread that has
  flush-to-zero on was not examined.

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
- A consuming project that has given, with `add_compile_options()` in
  front of `add_subdirectory()`, the very text of the group that the
  project gives its own targets (`SHELL: -fno-fast-math  -ffp-contract=off`
  in the project's spacing; with GCC also `SHELL: -fno-lto`). CMake would
  drop the project's group as a repetition, and what the consumer gave
  behind its copy would have the last word. The message names the entry
  ([A consumer's flags in front of the project's options](#a-consumers-flags-in-front-of-the-projects-options)).

**At compile time**, by `#error`, by an error and a diagnostic of clang's
own and by `static_assert` in `src/predicates.cpp`. The first six rows are
for a build that is not the project's: the source compiled without the
project's options, or with an option behind them
([Options behind the project's own](#options-behind-the-projects-own)). The
project's own build never gets there, because its options come last and
undo those flags. All but one given with clang's `-Xclang`: the guard then
refuses the project's build too, where it sees the option, and it does not
see `-Xclang -menable-no-nans` or `-Xclang -menable-no-infs` if `-w` is
among the same flags, because `-w` switches clang's diagnostic off
(at the root of the repository, `clang++ -std=c++20 -Iinclude -w -Xclang
-menable-no-nans -fno-fast-math -ffp-contract=off -fsyntax-only
src/predicates.cpp` compiles, with Apple clang 21 and LLVM clang 22;
without the `-w` it is refused). The other three stop the
project's build as well: MSVC's
`/fp:contract` is a switch of its own, which the project's `/fp:precise`
behind it does not take back.

| What | Guard | Test |
|---|---|---|
| `-ffast-math`, `-Ofast` (GCC, clang) | `__FAST_MATH__` | `library.refuses_fast_math` |
| MSVC `/fp:fast`; with clang for a Windows target with the MSVC environment, each option of the rows below that is not `__FINITE_MATH_ONLY__` (reassociation in every spelling, `-fno-signed-zeros`, `-freciprocal-math`, `-fapprox-func`, `-fno-honor-nans` or `-fno-honor-infinities` alone) | `_M_FP_FAST` (and with MSVC `FLT_EVAL_METHOD`, which is -1 there) | `library.refuses_fast_math` (MSVC); `library.refuses_finite_math.windows_target` (clang: one of its two options alone with `-w`, and with the lines of the guard read as a system header, where clang's diagnostic is lost and only this `#error` stops the compiler; no test has the other options of this row for that target) |
| reassociation in a spelling that is not `__FAST_MATH__`, with GCC: `-fassociative-math -fno-signed-zeros -fno-trapping-math`, `-funsafe-math-optimizations`, `-ffast-math` with a part of it taken back (`-ffast-math -fno-finite-math-only`); and `-freciprocal-math`. The pragma `GCC optimize` with one of them, in a file in front of the source, is refused by GCC 16.2, which changes the macros for it; GCC 13.3, 14.2 and 15.2 do not, and there `src/pragma_state.h` takes the pragma back ([Pragma state from a forced include](#pragma-state-from-a-forced-include)) | `__ASSOCIATIVE_MATH__`, `__RECIPROCAL_MATH__` | `library.refuses_reassociation` |
| the same with clang, which defines no macro for it (for an Arm target `__ARM_FP_FAST`, for some of the spellings); clang's `-ffp-model=fast` and the pragma `clang fp reassociate(on)` in a file in front of the source; and `-Xclang -mreassociate`, also in front of the project's options: it is an option of the compiler proper, which their `-fno-fast-math` does not take back wherever it stands. With clang also `-fno-signed-zeros`, `-freciprocal-math` and `-fapprox-func`, which change no sign and which this guard cannot tell from reassociation | an error of clang's: `#pragma float_control(except, on)` "is illegal when precise is disabled". The source has that pragma between a push and a pop, where it changes nothing if clang accepts it (the test requires that strict exception semantics are off again behind the guard). An error and not a warning: `-w` does not silence it, and it is not lost where the source is read as a system header. Clang 18 and newer were tried; not for a target where clang ignores the pragma ([What the guards cannot see](#options-behind-the-projects-own)) | `library.refuses_reassociation` |
| `-ffinite-math-only` (GCC, clang); clang's `-fno-honor-nans` together with `-fno-honor-infinities` | `__FINITE_MATH_ONLY__` is not 0 | `library.refuses_finite_math` |
| clang's `-fno-honor-nans` alone, `-fno-honor-infinities` alone | no macro: clang's diagnostic `-Wnan-infinity-disabled`, which the source makes an error for two lines that test for a NaN and for an infinity (two names for an array type; no `static_assert`, which the mutation harness defines away in one of its builds). Clang 18 and newer. Lost in two ways, the option then unseen: `-w` on the command line silences it, and clang drops it where the source is read as a system header (included by another file through a directory given with `-isystem`), unless `-Wsystem-headers` is given | `library.refuses_finite_math` |
| MSVC `/fp:contract` | `_M_FP_CONTRACT` | `library.refuses_fast_math` |
| x87 arithmetic: GCC with `-mfpmath=387`, which is its default for 32-bit x86 (`-m32`, also `-m32 -msse2`) unless `-mfpmath=sse` is given; clang's `-ffp-eval-method=double` and `=extended` | `FLT_EVAL_METHOD != 0` | `library.refuses_x87` (GCC on x86, with `-mfpmath=387`) |
| a `double` that is not IEEE 754 binary64 | `FLT_RADIX`, `DBL_MANT_DIG` | none |
| with clang, a rounding direction other than to nearest for the rest of the file: `#pragma STDC FENV_ROUND FE_UPWARD`, `FE_DOWNWARD`, `FE_TOWARDZERO` or `FE_TONEARESTFROMZERO` in a file in front of the source. This one is for the project's own build too: a forced include among a consumer's flags ([Pragma state from a forced include](#pragma-state-from-a-forced-include)) | no macro: a line of `src/pragma_state.h` that declares a name for an array type whose size is negative unless 1 + 2^-53 is 1 and 1 + 1.5·2^-53 is more than 1, as the compiler computes them. An error and no warning. The message is clang's own, "'shewchuk_refuses_fenv_round_or_eval_method' declared as an array with a negative size", and the line ends in a comment that says what to do | `library.forced_include`; a row of `library.consumer_flags` |

Each `#error` names the option and says what to do about it. The three
refusals that are clang's own messages have a fixed text that names no
option ("'#pragma float_control(except, on)' is illegal when precise is
disabled"; "use of NaN is undefined behavior due to the currently enabled
floating-point options", and the same with "infinity"). There the source
line is written through a macro
whose name clang prints in a note behind the error
(`SHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS`,
`SHEWCHUK_REFUSES_FNO_HONOR_NANS`, `SHEWCHUK_REFUSES_FNO_HONOR_INFINITIES`),
also with `-fno-caret-diagnostics`, and ends in a comment that names the
options and says what to do, which clang prints where it shows the source
line. A tool that keeps only the first line of a diagnostic shows neither,
and neither does a build that preprocesses the source first and compiles
it afterwards (a compiler cache, a distributed build): there clang prints
its own message and the pragma or the declaration as the preprocessor
left it, under the number of the line of `src/predicates.cpp` that has
the comment. Each message advises to take the option away or to put
`-fno-fast-math -ffp-contract=off` behind it. The second takes back an
option of the driver; for an option given with `-Xclang` and for a pragma
in a file included in front of the source, which the project's own
options do not take back either, only the first helps, and the comments
of clang's three lines say so.
`-ffinite-math-only` with one half taken back (`-fhonor-nans` or
`-fhonor-infinities` behind it) is reported under the name of the half that
is left. Two messages name an option that was not typed. Clang's
`-fno-honor-nans` together with `-fno-honor-infinities` is refused under
the name of `-ffinite-math-only`, which is what the two amount to
(`__FINITE_MATH_ONLY__` is 1). And clang-cl with `/fp:fast`, without the
project's options, stops at the message for `__FAST_MATH__`, which names
`-ffast-math` and `-Ofast` and advises the GCC-style options: clang-cl
defines that macro under `/fp:fast`, and the guard tests it first (clang-cl
22.1, on the lines of the guard). So the message that names `/fp:fast` is
reached by MSVC, and by clang where `_M_FP_FAST` is defined without
`__FAST_MATH__`.

The rest of the fast-math family is refused only where the compiler shows
it. `library.refuses_fast_math` prints what happens for each of these flags
with the compiler at hand, without the project's options, and does not fail
on them; `library.refuses_reassociation` requires the first two behind the
project's options:

| Flags, without the project's options | GCC 15, 16 | clang for arm64 (Apple 21, LLVM 22) | clang for x86-64 (Apple 21 and LLVM 22, asked for that target on the development machine) | clang for wasm32 (19.1, of Emscripten 3.1.69, in the leg of the CI) |
|---|---|---|---|---|
| `-funsafe-math-optimizations` | refused (`__ASSOCIATIVE_MATH__`) | refused (`__ARM_FP_FAST`, an arm macro) | refused (clang's error) | **not refused** |
| `-fassociative-math -fno-signed-zeros -fno-trapping-math` | refused (`__ASSOCIATIVE_MATH__`) | refused (clang's error) | refused (clang's error) | **not refused** |
| `-freciprocal-math` | refused (`__RECIPROCAL_MATH__`) | refused (clang's error) | refused (clang's error) | **not refused** |
| `-ffp-contract=fast` | **not refused** | **not refused** | **not refused** | **not refused** |

GCC's `-fsingle-precision-constant` is refused, with or without the
project's options, by the `static_assert`s on the constants in
`src/constants.h`.

### Options behind the project's own

The project's options undo what stands in front of them. An option behind
them is not undone: `-fno-fast-math -ffp-contract=off -ffinite-math-only`
is a finite-math build. The project's CMake files put nothing there; flags
appended behind a target's own, a compiler wrapper, or the source copied
into a build that has the project's two options and then one more, do. For
every option of the fast-math family and its relatives in that place, this
is what the compilers do, measured (issue #119):

- **the macros** that change (`-dM -E`; for MSVC the five `_M_FP_` macros)
  and whether the source stops at a guard;
- **what the library then returns**, from one more build of it per option,
  made from the source without the lines of its guards that stop a
  compiler, so that a refused option is measured too: on the 920,000
  cases of the quick corpus, on 229,924
  finite cases at both ends of the format (a slice of the corpus rescaled,
  where the first filters overflow and underflow), and on 5,256,724 calls
  with one, several or all coordinates a NaN or an infinity. Compared with
  the exact oracle, with the shipped library bit for bit, and with the
  contract (a NaN; `SHEWCHUK_SIGN_NOT_FINITE`).

Compilers: GCC 13.3 (arm64), 14.2 and 15.2 (x86-64-v3; 15.2 also baseline
x86-64), 16.2 (arm64); clang 18.1 (arm64), 21.1 (x86-64 baseline and
x86-64-v3), Apple clang 21 and LLVM clang 22.1 (arm64); MSVC 19.52 (x86-64
with `/fp:precise`, with `/fp:strict` and with `/arch:AVX2`). "With FMA" is
arm64 and x86-64-v3. No finite case at the ends of the format changed under
any option: there the integer stage decides, behind a guard that compares
bit patterns.

| Option behind the project's | Macro | The source | What the build without the guard returns |
|---|---|---|---|
| `-ffast-math`; clang's `-Ofast` and `-ffp-model=aggressive` (and `-ffp-model=fast` of clang 18) | `__FAST_MATH__` | **refused** | wrong signs for 67,230 to 91,482 of the 920,000 corpus cases, and no `SHEWCHUK_SIGN_NOT_FINITE` on any call |
| GCC's `-Ofast` | `__GCC_IEC_559_COMPLEX` only: the `-fno-fast-math` in front still undoes it | compiles | the same object code |
| `-ffinite-math-only`; clang's `-fno-honor-nans -fno-honor-infinities` | `__FINITE_MATH_ONLY__` 1 | **refused** | finite input: the shipped library's results. Not finite: a NaN from the value-returning form, and from the sign-returning form **never `SHEWCHUK_SIGN_NOT_FINITE`**, on all 5,256,724 calls: -1 (every clang, and GCC 16.2 for arm64), +1 (GCC 13.3 for arm64), **0** (GCC 14.2 and 15.2 for x86-64). Which int it is depends on how the conversion is written as well: until issue #107 rewrote it, GCC 16.2 returned +1 |
| clang's `-fno-honor-nans` alone | none | **refused**, through clang's diagnostic | as the row above: -1 on all 5,256,724 calls |
| clang's `-fno-honor-infinities` alone | none | **refused**, through clang's diagnostic | other object code, and no result differs |
| `-fassociative-math -fno-signed-zeros -fno-trapping-math` | GCC: `__ASSOCIATIVE_MATH__`; clang: none | **refused**: GCC by the macro, clang by its error for the `float_control` pragma | **wrong signs**: 66,345 of the 920,000 corpus cases (every clang), 67,194 (every GCC) |
| `-funsafe-math-optimizations`; `-ffp-model=fast` of clang 21 and newer; `-ffast-math` with a part of it taken back (`-ffast-math -fno-finite-math-only`) | GCC: `__ASSOCIATIVE_MATH__`, `__RECIPROCAL_MATH__`; clang for arm64: `__ARM_FP_FAST`; clang for x86-64: none (`-ffp-model=fast` and the third there: only `__NO_MATH_ERRNO__`, as under `-fno-math-errno`) | **refused**: GCC and clang for arm64 by a macro, clang for x86-64 by its error | **wrong signs**: 66,345 (clang 21.1, baseline x86-64) to 67,194 |
| clang's `-Xclang -mreassociate`: reassociation alone, which its driver switches on for `-fassociative-math` only together with the other two options | none | **refused**, by clang's error, also in front of the project's options | 284 of the 920,000 values are not the shipped library's (Apple clang 21, LLVM clang 22) or 545 (clang 18.1 and 21.1); no wrong sign |
| `-ffp-contract=fast` | none | **compiles** | GCC, with FMA: **wrong signs** for 34,293 of the 920,000 corpus cases (13.3, 14.2, 15.2, 16.2); without FMA the same object code. A clang: **the same object code** since issue #125, because its compiler proper reads the project's `-Xclang -ffp-contract=off` behind every option of the driver, this one too (clang 18.1 and 21.1, Apple clang 21). Until then: **wrong signs** for 502 with clang 21.1 for x86-64-v3, and 92,574 to 93,338 other values for arm64 |
| clang's `-Xclang -ffp-contract=fast`, `=on` and `=fast-honor-pragmas`: contraction asked of the compiler proper, behind the project's options (in front of them the project's own `-Xclang -ffp-contract=off` takes it back: [A consumer's flags in front of the project's options](#a-consumers-flags-in-front-of-the-projects-options)) | none | **compiles** | with FMA, `fast`: **wrong signs** for 502 of the 920,000 corpus cases with clang 21.1 for x86-64-v3, and 87,430 other values; for arm64 92,574 (Apple clang 21) and 93,053 (clang 18.1) other values and no wrong sign. `fast-honor-pragmas`: **wrong signs** for 502 with clang 21.1 for x86-64-v3, and 41,387 other values; for arm64 the counts of `fast`. `on`: 94,416 other values and no wrong sign (clang 18.1 and 21.1, Apple clang 21). Without FMA: no result differs (`on` gives other object code, the other two the same) |
| `-ffp-contract=on`; clang's `-ffp-model=precise`, which means it | none | compiles | GCC, with FMA: 71,397 other values (14.2, 15.2, 16.2), no wrong sign; GCC 13.3 reads `on` as `off`. A clang: the same object code since issue #125, as in the row of `-ffp-contract=fast` (until then 94,416 other values) |
| `-fno-signed-zeros` | GCC: `__NO_SIGNED_ZEROS__`; clang: none | GCC: compiles; clang: **refused**, by its error, which cannot tell the option from reassociation | 31 of the 920,000 values are a zero of the other sign; no sign changes (every compiler) |
| `-freciprocal-math`; clang's `-fapprox-func` | GCC: `__RECIPROCAL_MATH__`; clang: none | **refused**: GCC by the macro, clang by its error | no result differs (the source has no division); clang: the same object code |
| `-fassociative-math` alone | none | compiles | the same object code: it takes effect only with the two options of the row further up |
| `-frounding-math` (GCC and clang); `-fno-trapping-math`, `-fsignaling-nans`, `-ffloat-store` (GCC); `-ffp-model=strict`, `-ffp-exception-behavior=maytrap` and `=strict`, `-fdenormal-fp-math=preserve-sign` (clang) | GCC: `__ROUNDING_MATH__`, `__NO_TRAPPING_MATH__`, `__SUPPORT_SNAN__`; clang: none | compiles | other object code, and no result differs |
| `-fno-math-errno`, `-fmath-errno`, `-fcx-limited-range`, `-fexcess-precision=fast` (GCC and clang); `-fno-trapping-math`, `-ffp-exception-behavior=ignore`, `-fdenormal-fp-math=positive-zero`, and `-ffloat-store` and `-fsignaling-nans`, which it ignores with a warning (clang) | `__NO_MATH_ERRNO__`, or none | compiles | the same object code |
| MSVC `/fp:fast` | `_M_FP_FAST` | **refused** | wrong signs for 47,963 of the 920,000 corpus cases (48,920 with `/arch:AVX2`), and -1 in place of `SHEWCHUK_SIGN_NOT_FINITE` on all 5,256,724 calls |
| MSVC `/fp:contract` | `_M_FP_CONTRACT` | **refused** (the compiler itself refuses it next to `/fp:strict`) | with `/arch:AVX2`: wrong signs for 42,151 of the 920,000 corpus cases; without: no result differs |
| MSVC `/fp:except`, `/fp:except-`, `/fp:strict` behind `/fp:precise`, `/fp:precise` behind `/fp:strict` | `_M_FP_EXCEPT`, `_M_FP_STRICT` | compiles | no result differs |

The same requests have a second spelling, which needs no option: a pragma
in a file that stands in front of the source. The scan has it as a file of
one line that the command line includes first (`-include`), behind the
project's options; a forced include or a file earlier in a unity build
does the same. Where the `-include` stands on the command line does not
matter, so a forced include among a consumer's flags reached the library
too, until issue #125: with it in front of the project's options the
object code was the one with it behind them, and not the project's (Apple
clang 21 with `clang fp contract(fast)`: 526 fused multiply-adds; GCC 16
with `GCC optimize("fp-contract=fast")`: 1,019; the project's build has
none). The sources now put such state back or refuse it
([Pragma state from a forced include](#pragma-state-from-a-forced-include)).
The scan builds its rows without that (`SHEWCHUK_PRAGMA_STATE_AS_FOUND`),
so the last column of the table says what a pragma does to a source that
has no such lines, which is what it did to `main`; the column in front of
it is the source as it is.
`-dM -E` does not show what a pragma does to the macros, because the
preprocessor alone does not act on it.

"Taken back" in the middle column is since issue #125: the source compiles,
and its object is the project's
([Pragma state from a forced include](#pragma-state-from-a-forced-include);
`library.forced_include` requires it). Until then each of those rows
compiled to what the last column says.

| Pragma in front of the source | The source as it is | What the build without `src/pragma_state.h` and without the guard returns |
|---|---|---|
| GCC: `GCC optimize("fp-contract=fast")` | **taken back** (13.3 to 16.2) | as `-ffp-contract=fast`: with FMA, **wrong signs** for 34,293 of the 920,000 corpus cases |
| GCC: `GCC optimize("fp-contract=on")` | taken back | as `-ffp-contract=on`: with FMA, 71,397 other values (14.2, 15.2); GCC 13.3 reads `on` as `off` |
| GCC: `GCC optimize("no-signed-zeros")` | taken back | as `-fno-signed-zeros`: 31 values are a zero of the other sign |
| GCC: `GCC optimize` with `"finite-math-only"`, with `"associative-math", "no-signed-zeros", "no-trapping-math"`, with `"unsafe-math-optimizations"`, with `"fast-math"` | GCC 13.3, 14.2 and 15.2 (Linux): **taken back**; they change no macro for the pragma where the guard could test it, and until issue #125 the source compiled. GCC 16.2 (macOS): **refused**, by the `#error` that stops the option of that name, which is read in front of `src/pragma_state.h` | as the option of that name: **wrong signs** for 67,194 (the second and the third) and for 67,230 to 68,594 (the fourth); never `SHEWCHUK_SIGN_NOT_FINITE` (the first and the fourth) |
| GCC: `GCC optimize("Ofast")` | taken back | the same object code |
| clang: `clang fp contract(fast)` | **taken back** | as `-ffp-contract=fast`: with FMA, 41,387 to 93,338 other values, and **wrong signs** for 502 with clang 21.1 for x86-64-v3 |
| clang: `STDC FP_CONTRACT ON`, `clang fp contract(on)`, `float_control(precise, on)` | **taken back** | as `-ffp-contract=on`: with FMA, 94,416 other values, no wrong sign |
| clang: `clang optimize off` | **taken back** | clang 21.1 for x86-64-v3 and Apple clang 21: 94,416 other values, the count of contraction within an expression, and no wrong sign (the front end contracts in a function of such a region whatever the options say). Clang 18.1, and clang 21.1 for baseline x86-64: other object code, and no result differs |
| clang: `clang fp reassociate(on)` | **refused**, by clang's error at the guard, which such a file is read in front of. In a header that the source reads behind the guard: **taken back**, since the second review of issue #125 ([Pragma state from a forced include](#pragma-state-from-a-forced-include)) | as `-Xclang -mreassociate`: 284 or 545 other values, no wrong sign |
| clang: `float_control(precise, off)` | **refused**, by clang's error, and by its diagnostic for a NaN and for an infinity, at the guard. In a header that the source reads behind the guard: **taken back**, since that review; until then it reached the library, with wrong signs | much as `-ffast-math`: wrong signs for 67,648 to 91,220, and no `SHEWCHUK_SIGN_NOT_FINITE` on any call |
| clang: `STDC FENV_ROUND FE_DOWNWARD`, `FE_TOWARDZERO` | **refused**, by the line of `src/pragma_state.h` for it (until issue #125: compiled, with one warning in the included file) | other object code, and no result differs (clang 18.1 and 21.1, Apple clang 21): clang rounds the constants of the source in that direction and not the program's arithmetic |
| clang: `STDC FENV_ACCESS ON`, `clang fp exceptions(strict)` | compiles: stricter semantics, left | other object code, and no result differs |
| MSVC: `fp_contract(on)` | **taken back** | as `/fp:contract`: with `/arch:AVX2`, **wrong signs** for 42,151 of the 920,000 corpus cases; without, no result differs |
| MSVC: `float_control(precise, off)` | **taken back**; where the model is `/fp:strict`, MSVC does not take the pragma (C3199) | as `/fp:fast`: **wrong signs** for 47,963, and -1 in place of `SHEWCHUK_SIGN_NOT_FINITE` on all 5,256,724 calls |
| MSVC: `optimize("", off)` | **taken back** | no result differs |
| MSVC: `fenv_access(on)`, `float_control(except, on)` | compiles: stricter semantics, left | no result differs |

The object code of `src/fp_environment.cpp` is the same under every one of
these options and pragmas with GCC and clang but `clang optimize off`,
under which it is unoptimized code: it has no floating-point operation,
and it has no guard. (MSVC's objects are not compared in the scan.)

**What the guards cannot see**, because the compiler shows it by no macro,
no error and no diagnostic that the source could use:

- Contraction asked by an option behind the project's: with GCC
  `-ffp-contract=fast` and `=on`; with a clang `-Xclang -ffp-contract=fast`,
  asked of the compiler proper (asked of the driver, `-ffp-contract=fast`,
  `=on` and `-ffp-model=precise` are taken back by the project's
  `-Xclang -ffp-contract=off` also where they stand behind it; and
  `-Xclang -ffp-contract=on` and `=fast-honor-pragmas` there are taken
  back since issue #125 by the pragma that the source has of its own,
  [Pragma state from a forced include](#pragma-state-from-a-forced-include)).
  Wrong signs with GCC, and with clang for x86-64-v3. (Contraction asked
  by a pragma in a file in front of the source, and with GCC 13.3 to 15.2
  the pragma `GCC optimize` with `"fast-math"` and its relatives, which
  those compilers show by no macro, were of this list until that issue:
  the sources now take them back.)
- Reassociation with clang for a target where it ignores the pragma
  `float_control` (it says so in a warning, which the guard switches off).
  Apple clang 21 and LLVM clang 22, given the lines of the guard alone with
  `-fsyntax-only`, ignore it for 32-bit Arm, WebAssembly, MIPS, LoongArch
  and SPARC, and have the error for x86, arm64, RISC-V, PowerPC and
  SystemZ. One of the first kind is built and tested: WebAssembly, in the
  leg `wasm32 emscripten` with clang 19.1, where the whole source compiles
  under every spelling of reassociation that the other clang legs require
  to be refused
  ([Supported](#supported-what-ci-builds-and-tests) has the rows). With
  clang, nothing was built for the other targets of this list or for
  RISC-V, PowerPC and SystemZ (the legs for 32-bit Arm and s390x build
  with GCC, which shows reassociation by a macro). Clang older than 18
  was not tried. (Since the second review of issue #125 the sources have
  `#pragma clang fp reassociate(off)`, for a header that left that pragma
  on; it takes the permission to reassociate back from an option as well,
  for the instructions behind it, and leaves what else such an option
  allows. What such a build returns was not measured, and it stays a
  build that nothing detects:
  [Pragma state from a forced include](#pragma-state-from-a-forced-include),
  "What it changes besides".)
- With clang, `-fno-honor-nans` and `-fno-honor-infinities` given alone, in
  three cases: a clang older than 18, which has not the diagnostic; `-w` on
  the command line; and the source read as a system header, that is,
  included by another file through a directory given with `-isystem`
  (`printf '#include <predicates.cpp>\n' > unity.cpp` and
  `clang++ -isystem src ... -fno-honor-nans -c unity.cpp` compiles without
  a message; with `-Wsystem-headers` it is refused again). The `#error`s
  and clang's error for reassociation are not lost in either of the last
  two ways (`library.refuses_finite_math` and
  `library.refuses_reassociation` require that).

**Options of clang's compiler proper.** `-Xclang <option>` hands an option
on to the compiler proper as it is, and the driver puts it behind every
option that it makes of its own, wherever it stands on the command line.
So the two driver options of the project undo none of them, behind or in
front: such an option among a consumer's flags reaches the library like
one behind the project's own. Tried with Apple clang 21 and LLVM clang 22,
for arm64 and for x86-64-v3, behind the project's options and in front of
them, with the same outcome in both places: `-mreassociate`,
`-fno-signed-zeros`, `-freciprocal-math`, `-fapprox-func` and
`-funsafe-math-optimizations` stop at clang's error for the
`float_control` pragma or at `__ARM_FP_FAST`, `-menable-no-nans` and
`-menable-no-infs` at clang's diagnostic (and so not with `-w` among the
flags, [Refused](#refused)), `-ffast-math` at `__FAST_MATH__`.
`-Xclang -ffinite-math-only` does nothing with these clangs: the object
code is the project's (clang 18.1 defines `__FINITE_MATH_ONLY__` for it,
and the source stops at that guard).

**Contraction is the one that compiled**, `-ffp-contract=fast`, `=on` and
`=fast-honor-pragmas`: until issue #125, with `-Xclang -ffp-contract=fast`
in front of the project's options the object code of the library was,
byte for byte, the one of `-ffp-contract=fast` behind them (536 fused
multiply-adds for arm64 and 523 for x86-64-v3 with Apple clang 21, 573 and
426 with LLVM clang 22; the project's build has none), with a wrong sign
for a finite input, and in the project's own tree configured with that
flag in `CMAKE_CXX_FLAGS` the library built without a message
(`library.no_fma` and `differential.library` failed). The project now
gives a clang the same option with `off`, `-Xclang -ffp-contract=off`,
among its own, and the compiler proper reads the options it is handed in
the order of the command line: in front of the project's options all
three modes are taken back, by every way a consumer has of putting them
there
([A consumer's flags in front of the project's options](#a-consumers-flags-in-front-of-the-projects-options),
which also has what 86 options of the compiler proper do in that place).
Behind the project's options `fast` still contracts: it tells the code
generator to fuse whatever the source says. `on` and `fast-honor-pragmas`
there contracted until the source had a pragma of its own
(`#pragma clang fp contract(off)`, `src/pragma_state.h`), which has the
last word over them: the object is the project's (Apple clang 21 and LLVM
clang 22, for arm64 and for x86-64-v3, at `-O3`). The row of the table
above is the scan's, which builds the source without that pragma.

Seen and not refused: `-fno-signed-zeros` with GCC, which defines
`__NO_SIGNED_ZEROS__` for it. A returned zero can have the other sign, and
no sign changes. (Clang refuses it, because its error cannot tell it from
reassociation.)

Each of these builds that returns something else than the project's fails
the test suite, when the suite is run on it:
`differential.library` compares every returned value with a recorded hash,
and contraction, reassociation and `-fno-signed-zeros` each change values
on the corpus (the table); `library.no_fma` reads the object code for a
fused multiply-add; `library.api`, `library.input_domain` and
`fuzz.seed_corpus` require `SHEWCHUK_SIGN_NOT_FINITE`. So the test of the
build exists, and what a foreign build system lacks is the build, not the
test. Nothing in the library itself notices. Two things that could were
looked at and are not in the library:

- *Pragmas in the source for the whole family*, so that the semantics do
  not depend on the command line. A part of it is in the library since
  issue #125, for the state that a file in front of the source left:
  `#pragma clang fp contract(off)` and `#pragma GCC reset_options`
  ([Pragma state from a forced include](#pragma-state-from-a-forced-include)).
  With a clang the first also takes back contraction within an expression
  where an option asked for it; GCC's line puts the command line back and
  takes back no option. The pragma for the rest of the family with a
  clang, `#pragma float_control(precise, on)`, was measured for this
  purpose and left out (issue #119), and is in the library since the
  second review of issue #125, for the state that a header left, behind
  the guards. What was measured then, with Apple clang 21 for arm64 and
  that pragma next to `#pragma clang fp contract(off)` behind the guards:
  the object code of the project's build is unchanged, and it is that same
  object code under `-fassociative-math -fno-signed-zeros
  -fno-trapping-math`, `-fno-signed-zeros`, `-ffp-contract=on` and
  `-ffp-model=precise`. It is still other object code under
  `-ffp-contract=fast` (which clang documents as disregarding pragmas),
  `-funsafe-math-optimizations`, `-ffp-model=fast` and `-fno-honor-nans`.
  So it closes a part of the list for one compiler family and not the
  list, and the guards stay as they are: they are read in front of it and
  refuse those options where they see them, also the ones whose object
  code the pragma would make the project's. The evidence that it changes
  no object of a build without such an option or pragma, which it needed
  for every clang, is under
  [Pragma state from a forced include](#pragma-state-from-a-forced-include).
  (The `float_control` pragma of the guard is of another kind: it sets
  nothing, between a push and a pop, and is there for the error that clang
  makes of it under reassociation. With it reassociation is refused, not
  undone.)
- *A self-test when the library is loaded.* It would need a constructor in
  a library that has no initialization and no state, an answer to what a
  library does when the test fails, and inputs the compiler cannot fold;
  and it would be compiled under the very options it is to detect.

To reproduce the tables: `-DSHEWCHUK_FLAG_SCAN=ON` builds the library once
more per option and per pragma and registers the test `build.flag_scan`,
which prints one table of both for the compiler at hand
(`tests/build_flags`); the workflow `Flag scan`
(`.github/workflows/flag-scan.yml`) runs it with the compilers above, one
to five minutes each. The scan fails if the shipped library is
not exact on its inputs, if the build with no option behind the project's
does not return the shipped library's results, or if one of its two
negative controls (the first two points exchanged; a NaN and
`SHEWCHUK_SIGN_NOT_FINITE` turned into 0) is not seen. A row never fails
it.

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
  With a clang the counts of that plain command are now 0: the pragma
  that the source has since issue #125 takes back clang's default, which
  is contraction within an expression, and such a build contracts only
  where it is asked to with `-ffp-contract=fast` (958 fused multiply-adds
  with Apple clang 21 for arm64 at `-O2`, with or without that pragma).
  GCC's count is what it was.
  `negative_control.lto_fast_math_caller` builds the library with
  `-ffp-contract=fast` on purpose (and with
  `SHEWCHUK_PRAGMA_STATE_AS_FOUND`, without which a clang no longer
  contracts that copy) and shows the value hashes catching it; for
  the 1996 code, `negative_control.fp_contract`,
  `negative_control.default_flags` and `negative_control.fast_math` show
  wrong signs.
- **Options that change code generation behind the project's options.**
  A compiler wrapper that appends flags, or an INTERFACE library of a
  consumer's own linked to the library's target; or a back-end option on
  the link line of a link-time-optimized program. (A file with a pragma
  in front of the source was of this list until issue #125, and is no
  longer for the pragmas about how arithmetic is compiled; which pragmas
  and which declarations of such a file still give another object
  without a message is listed under
  [Pragma state from a forced include](#pragma-state-from-a-forced-include),
  "Not defended".)
  Which appended flags the source refuses, and what the others do to the
  results (wrong signs under contraction), is measured in
  [Options behind the project's own](#options-behind-the-projects-own). A
  caller compiled with `-ffast-math`
  and link-time optimization, with those flags on the link line too, is
  supported and tested
  ([exactness.md](exactness.md#callers-flags-and-link-time-optimization),
  which also says what keeps the library's arithmetic out of a caller's
  functions with GCC: the library is not compiled for link-time
  optimization there, issue #126);
  back-end options are not tested. One was tried once, on macOS only:
  `-fp-contract=fast` to the LLVM back end through the system linker
  (`-Wl,-mllvm,-fp-contract=fast`, Apple clang 21 and LLVM clang 22, the
  library compiled with `-flto` and the project's options). The linker's
  LTO library takes the option (it rejects one it does not know), the
  object it generates for a program that calls every predicate has no
  fused multiply-add (828 and 803 `fmul`), and 80,000 calls return what
  they return without the option. So that example changes nothing there;
  lld on Linux and other back-end options were not tried.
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
- **With GCC, the library compiled for link-time optimization**
  (issue #126). All that keeps a link from putting a copy of a predicate
  into a function of the caller, where GCC compiles it with the caller's
  floating-point options (contraction among them, which is GCC's default),
  is the `-fno-lto` that the project's build gives the library behind its
  other options. Two kinds of build do not have it there, and nothing says
  so: one that compiles `src/predicates.cpp` with `-flto` outside the
  project's CMake files; and a consumer of the project's CMake files that
  brings an `-flto` to the target behind the project's option, through an
  INTERFACE library of its own that it links to `shewchuk_predicates`, or
  as a `COMPILE_OPTIONS` or `COMPILE_FLAGS` property of the source file
  (`... -fno-lto -flto` for each of the three on the command lines that
  CMake 4.0 writes for GCC 16.2). What a program then gets was measured
  with the library compiled that way: at plain `-O3` the first filters of
  `orient3d`, `incircle` and `insphere` as parts of its own functions,
  with 4, 7 and 12 fused multiply-adds, and another double than the
  library's for a sixth to a third of the calls of those three. No wrong
  sign was found through such copies, and no proof of the project covers
  them
  ([exactness.md](exactness.md#callers-flags-and-link-time-optimization)).
  No test of the suite sees such a build: `library.consumer_lto` builds
  the consumers that ask in the usual ways
  (`CMAKE_INTERPROCEDURAL_OPTIMIZATION`; `-flto` in the flags or in
  `add_compile_options()`), and
  `library.lto_fast_math_caller` a library of its own. What tells is the
  values a caller gets, which `tools/lto_caller_scan.py` measures for a
  library that it compiles itself.

## The installed package

Everything above is about a consumer that takes the library into its own
build, where the consumer's flags, forced includes and include directories
stand on the command line of the library's two sources and have to be
taken back or refused one by one. An installed library does not have that
problem. It is compiled once, in a tree of the project itself, by the
project's own CMake files, and a project that consumes it compiles nothing
of it: there is no command line of `src/predicates.cpp` in the consumer's
build for a flag to stand on. That is the strongest form of "the library
must be built by its own CMake files" that the project has, so what is
installed has to be the objects of the project's build and nothing that a
consumer compiles (issue #29; `cmake/InstallPackage.cmake`).

```sh
cmake -S shewchuk-revisited -B build -DSHEWCHUK_BUILD_TESTS=OFF
cmake --build build
cmake --install build --prefix <prefix>
```

```cmake
find_package(shewchuk_revisited 1.0 CONFIG REQUIRED)   # with -DCMAKE_PREFIX_PATH=<prefix>
target_link_libraries(my_target PRIVATE shewchuk::predicates)
```

The target has the name it has with `add_subdirectory()`, so a project can
change from one way to the other without touching its targets. The package
has the name of the project, `shewchuk_revisited`, which is also the name
that the README gives `FetchContent_Declare()`: with `FIND_PACKAGE_ARGS`
(CMake 3.24) that declaration takes an installed package where there is one
and fetches the repository where there is none.

### What is installed

Seven files for one configuration, in the directories of `GNUInstallDirs`
(`lib` and `include` below the prefix unless the platform or the user says
otherwise), and nothing else:

| File | What it is |
|---|---|
| `<libdir>/shewchuk_revisited/<config>/libshewchuk_predicates.a` (`shewchuk_predicates.lib`) | the archive of the build tree: the objects of `src/predicates.cpp` and `src/fp_environment.cpp`, in a directory of the name of its configuration (`release`, `debug`, ...) |
| `<includedir>/shewchuk/predicates.h` | the public header |
| `<includedir>/shewchuk/predicates_1996.h` | the names of 1996, for a file that asks for them |
| `<libdir>/cmake/shewchuk_revisited/shewchuk_revisited-config.cmake` | what `find_package()` reads |
| `<libdir>/cmake/shewchuk_revisited/shewchuk_revisited-config-version.cmake` | the version of the project, and the answer to a `find_package()` that asks for one ([The version](#the-version)) |
| `<libdir>/cmake/shewchuk_revisited/shewchuk_revisited-targets.cmake` | the target `shewchuk::predicates` |
| `<libdir>/cmake/shewchuk_revisited/shewchuk_revisited-targets-<config>.cmake` | where the archive of that configuration is |

Not installed: the 1996 file and its library, the test and benchmark
programs, the test-only builds of the library, and everything under `src/`
(`pragma_state.h` and the other headers there are not public). No other
directory of the project has an install rule, and `library.package` fails
on an eighth file as on a missing one.

The members of the installed archive are the object files of the build
tree, byte for byte. The test reads the archive member by member to hold
that, and does not compare the two archive files: on macOS `cmake
--install` runs `ranlib` on the copy, which writes its table of symbols
again, and an archive has a time stamp for every member with some tools.

The package states the version of the project, and its version file
answers a `find_package()` that asks for one: the next section. There are
no components: a request for one that is required is answered with "not
found", and with the reason; one for an optional component is found, since
nothing that was required is missing.

There is no pkg-config file. All such a file could say is where the archive
and the headers are, and a build that reads it does not learn that the
archive is C++ and has to be linked by the C++ compiler; and a `Cflags:`
line is where an option would end up one day, which is what this package
must never hand a consumer.

### The version

The version of the project is written in one place, the `project()`
command of the top-level `CMakeLists.txt`. This is version 1.0.0. Whatever
else states the version reads it from that line, or a test compares it
with that line:

- **The installed package** states it in
  `shewchuk_revisited-config-version.cmake`, which CMake's
  `write_basic_package_version_file()` writes from `PROJECT_VERSION`. A
  consumer reads it in `shewchuk_revisited_VERSION` behind its
  `find_package()`.
- **A build that takes the project with `add_subdirectory()` or
  `FetchContent`** reads it in the same variable,
  `shewchuk_revisited_VERSION`, behind the line that adds the project.
  `project()` sets that variable in the project's own directory and
  nowhere else, so the project also sets it in the scope that added the
  directory (`FetchContent_MakeAvailable()` is a macro, and that scope is
  its caller's). A consumer that adds the directory inside a function of
  its own has the variable in that function and not behind it.
  `library.package_subdirectory` reads the variable in a consumer of each
  kind. (`find_package()` also sets `shewchuk_revisited_VERSION_MAJOR`,
  `_MINOR` and `_PATCH`, which is CMake's doing; a build that adds the
  project has the one variable and not those three.)
- **A build whose `find_package()` is answered by the project itself.** A
  `FetchContent_Declare()` with `OVERRIDE_FIND_PACKAGE`, or with
  `FIND_PACKAGE_ARGS` where no installed package was found (CMake 3.24),
  makes every `find_package(shewchuk_revisited ...)` of the build find the
  project that was added, through a configuration file and a version file
  that FetchContent writes into the build's
  `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`. That version file states no version
  and accepts every request. In such a build a request for the next major
  version was found, an exact request for a version that does not exist
  too, and each call left `shewchuk_revisited_VERSION` empty, also behind
  a `FetchContent_MakeAvailable()` that had set it (CMake 4.0). CMake
  leaves the version to the project that is added, so the project, where
  FetchContent has put its configuration file under the name of the
  package, writes its own version file over CMake's: the file that the
  installed package has. A request for a version then gets the answer of
  the table below whichever way the library is taken, and the variable
  has the version behind every call that is found. That holds for the
  first `find_package()` of the build as well: it makes the content
  available, and so reads the project, before it looks for a version
  file. `library.package_subdirectory` makes the requests of the table in
  such a build, with the README's `find_package()` as its first call.
  Not covered: a declaration under another name than
  `shewchuk_revisited` (FetchContent names its files after the
  declaration, and that name is not the package's); and the configuration
  file there stays CMake's, which defines nothing, so a request for a
  required component is found there (by hand, CMake 4.0), where the
  installed package refuses it.
- **The documents.** The tag that the README gives `FetchContent_Declare()`,
  every `find_package()` with a version in the README and on the pages of
  `docs/`, the table below and the title of the
  [release notes](release-notes.md) are compared with the `project()` line
  by the test `release.version`
  ([CONTRIBUTING.md](../CONTRIBUTING.md#releasing) says what a release
  changes, and in which order).

**The public headers define no version macro**, and `include/` is in this
release what it was before the project had a version. A header is found
along the include path of a compilation and the archive along the search
path of a link: a macro would state the version of the header that was
read, and an older or a newer archive may be found next to that header.
The version of the compiled library is a fact of the package that was
found, or of the project that was added, and that is where a build asks.
(What the header does define, six macros, is held by the budget gate:
[budgets.md](budgets.md).)

**What a request for a version gets.** The version file is written with
the compatibility `SameMajorVersion`: the package answers a request for its
own version or for an older one of the same major version, and no other.

<!-- version-requests:begin -->
| Request | The answer of the installed package |
|---|---|
| `find_package(shewchuk_revisited CONFIG)` | found |
| `find_package(shewchuk_revisited 1 CONFIG)` | found |
| `find_package(shewchuk_revisited 1.0 CONFIG)` | found. What a consumer of this release writes; every later release of the same major version answers it too |
| `find_package(shewchuk_revisited 1.0.0 CONFIG)` | found |
| `find_package(shewchuk_revisited 1.0.0 EXACT CONFIG)` | found |
| `find_package(shewchuk_revisited 1.0...<2 CONFIG)` | found. A range, which a consumer's CMake has from 3.19 on: this minor version or a later one, below the next major version |
| `find_package(shewchuk_revisited 1.1 CONFIG)` | refused: a minor version that is not out |
| `find_package(shewchuk_revisited 2 CONFIG)` | refused: another major version |
| `find_package(shewchuk_revisited 1.0 EXACT CONFIG)` | refused: CMake's version file answers an exact request only for the version as the project writes it, with three numbers |
| `find_package(shewchuk_revisited 1.0...2 CONFIG)` | refused: a range must have both of its ends in the major version of the package, and this one includes the next |
| `find_package(shewchuk_revisited 0 CONFIG)` | refused: the major version before this one. No release has it; the row is what a consumer of this major version will get from the package of the next |
<!-- version-requests:end -->

These are the requests that the consumer of `library.package` makes of the
installed package, in every leg of the CI, and `release.version` compares
the table with them. A request that is refused is answered in CMake's
words, which name the version that is there:

```
CMake Error at CMakeLists.txt:3 (find_package):
  Could not find a configuration file for package "shewchuk_revisited" that
  is compatible with requested version "2".

  The following configuration files were considered but not accepted:

    <prefix>/lib/cmake/shewchuk_revisited/shewchuk_revisited-config.cmake, version: 1.0.0
```

(CMake 4.0, with `REQUIRED`. Without it the same text is a warning, and
`shewchuk_revisited_FOUND` is false.)

**What the major version stands for**, which is why the compatibility is
that of the major version. A release of the same major version keeps what
a caller of this one wrote its code and its build for: the nine functions
with their contracts (the exact sign for every finite input, and what a
coordinate that is not finite gives), the two headers for a caller in C99
or C++11, the name of the package and the name of the target. It may add
to them. A release that takes one of them away, or changes what one of
them means, has the next major version, and its package refuses a consumer
that asked for this one. With `AnyNewerVersion` such a consumer would be
handed that release; with `SameMinorVersion` or `ExactVersion` a consumer
would be refused a later release that it can use unchanged. Not promised
from one release to the next: the magnitude of the `double` that
`shewchuk_<name>()` returns, which the contract leaves open (another stage
may decide a call, with another value of the same sign), the object code,
its size and its stack ([budgets.md](budgets.md)), and the time of a call.

**What the version file compares of the target.** The archive is machine
code for one target, so the file is not written as independent of the
architecture (`ARCH_INDEPENDENT`), and it then compares the one thing that
CMake's file can: the size of a pointer. A consumer for a 32-bit target
does not find a 64-bit installation, nor the other way round, and CMake
says why behind the version. Measured with a consumer for 32-bit Arm (LLVM
clang 22, `--target=armv7-none-eabi`) against the arm64 installation of
Apple clang 21: "The following configuration files were considered but not
accepted: ... shewchuk_revisited-config.cmake, version: 1.0.0 (64bit)". No
leg of the CI links for one target against the installation of another;
the consumer of `library.package` is told the other pointer size for one
request, in every leg, and must be refused in those words. What the file
cannot compare is in
[What the package does not cover](#what-the-package-does-not-cover).

### Several configurations in one prefix

A second configuration that is installed to the same prefix (another tree
of the project, or `cmake --install build --config Debug` behind `--config
Release` of a tree with several, which is what a Visual Studio tree is)
adds two files, the eighth and the ninth: its own archive, in the directory
of its own name, and its own `shewchuk_revisited-targets-<config>.cmake`,
which names that archive. The other five files are the same for every
configuration. A consumer then
links the archive of its own configuration, as CMake chooses among the
configurations of an imported target. (With MSVC the two are not
interchangeable: the objects of Debug and of Release ask for different
run-time libraries. What a link of the wrong one does there was not run.)

The directory is why that holds. The first form of the package installed
the archive of every configuration as `<libdir>/libshewchuk_predicates.a`:
a Release tree and then a Debug tree installed to one prefix left seven
files and one archive, both files of the export named it, its members were
the Debug objects (1,726,624 bytes for `predicates.cpp.o`, where the
Release object has 147,064; Apple clang 21), and a consumer configured with
`CMAKE_BUILD_TYPE=Release` linked it without a message. The signs were
exact, as they are in every configuration; what the consumer got was not
the code it asked for. `library.package` now builds the library a second
time, in another configuration, installs that tree to the prefix of the
first and requires nine files, each archive with the objects of its own
tree, each file of the export naming the archive of its own configuration,
and a consumer that links the archive of its own.

Two things about it are CMake's and not the package's:

- A consumer in a configuration that is not installed gets one of those
  that are: the one that `CMAKE_MAP_IMPORTED_CONFIG_<CONFIG>` names, and
  without it the first of the target's list, which is in the order of the
  names of the files. With Release and Debug installed, a consumer built
  as RelWithDebInfo or as MinSizeRel links the **Debug** archive, and the
  Release one with `-DCMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO=Release`
  (CMake 4.0). The package leaves that to CMake and to the consumer: a
  consumer that builds in such a configuration says which library it
  wants. With one configuration installed that is the one, for a consumer
  in any configuration.
- The trees have to be configured alike: with the same directories, and
  with prefixes that CMake writes the same file for. When a tree installs
  a `shewchuk_revisited-targets.cmake` that differs from the one in the
  prefix, CMake removes the `-targets-<config>.cmake` files of the other
  configurations and says so ("Old export file ... will be replaced.
  Removing files ..."). Two trees of the project write the same file
  unless one of them is configured with the prefix `/usr` and the other is
  not ([below](#moving-the-installed-tree)); installed to one prefix, the
  second of such a pair takes the first configuration out of the package,
  and its archive stays behind as a file that nothing names.

And one is the package's: the trees have to be of one version. The version
file is one of the five files that the configurations share, and the tree
that is installed last writes it. A Release tree and then a Debug tree
whose `project()` line names the next patch version, installed to one
prefix, leave nine files and the later version in the version file, and a
consumer built as Release reads that version and links the Release archive
of the earlier one, without a message (Apple clang 21, CMake 4.0; by
hand, and no test installs two versions). A prefix holds the
configurations of one commit.

### What the installed target carries

The archive, the language it is in, and the include directory:

```cmake
add_library(shewchuk::predicates STATIC IMPORTED)

set_target_properties(shewchuk::predicates PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${_IMPORT_PREFIX}/include"
)
```

```cmake
set_property(TARGET shewchuk::predicates APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(shewchuk::predicates PROPERTIES
  IMPORTED_LINK_INTERFACE_LANGUAGES_RELEASE "CXX"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/lib/shewchuk_revisited/release/libshewchuk_predicates.a"
  )
```

(the lines of the two files of the export that say anything about the
target; installed from a Release tree of Apple clang 21). No compile
option, no definition, no compile feature, no link option and no library
to link. The floating-point options are those of the two compiled objects
and are of no use to the code that calls them, which may be compiled with
any flags; a C++20 requirement would be wrong too, since the headers need
C++11.

In the build tree the library gets its options from three INTERFACE
libraries that it links privately (`shewchuk_strict_fp`,
`shewchuk_sanitize`, `shewchuk_kept_out_of_callers`; `src/CMakeLists.txt`).
For a static library CMake writes a private dependency into the link
interface as well, as `$<LINK_ONLY:...>`, and an export then has to name
those targets and install them. They are nothing to link: sets of compile
options for two sources that are compiled by the time anything is
installed. So `cmake/InstallPackage.cmake` puts the three entries of the
link interface inside one `$<BUILD_INTERFACE:...>`: in the build tree the
link interface is what it was, entry for entry, and the export has none.
The lines that link the three libraries are untouched, and so is the
command line of the two sources: in Release the two objects are byte for
byte those of `main` with every compiler that was asked (below,
"What it changes for a build that takes the library as before"). Any other
entry in the link interface stops the configuration, with the entry named:
a dependency that a consumer of the package really needs must not be
dropped by a line that was written for three sets of options.

`IMPORTED_LINK_INTERFACE_LANGUAGES` is CMake's own: it makes a project that
has enabled C++ link a C program that uses the library with the C++
compiler. A project that has enabled C alone links with the C compiler,
which works where the objects ask nothing of the C++ run-time library. For
arm64, on the development machine, they do not (`nm -u` of the archive):
with Apple clang 21 they ask for `bzero`, the two symbols of the stack
protector (`__stack_chk_fail`, `__stack_chk_guard`) and the stack probe
`__chkstk_darwin`; with LLVM clang 22 for `bzero` and the two of the stack
protector; with GCC 16.2 for `memset` alone. That is not promised.

By default CMake hands a consumer the include directory of an imported
target as a system directory (`-isystem`, `/external:I`), where compilers
report no warning. `library.package` builds its consumer with
`CMAKE_NO_SYSTEM_FROM_IMPORTED`, so that a warning in a public header would
stop it.

### Moving the installed tree

The files of the package name each other relative to themselves
(`${_IMPORT_PREFIX}`, `${CMAKE_CURRENT_LIST_DIR}`), so the installed tree
can be moved, and an installation with `DESTDIR` in front of a prefix gives
the same files as one to another prefix. `library.package` holds both: it
moves the prefix before its consumer is configured, compares the files of
an installation with `DESTDIR` with those of the installation to a prefix,
and searches every installed file for the path of the build tree, of the
source tree, of the prefix and of the prefix that the tree was configured
with. The four files of the package and the two headers have none, with
one exception that is CMake's own. For a tree whose package directory is
below `/usr/lib` or `/lib`, which is a tree configured with
`-DCMAKE_INSTALL_PREFIX=/usr` as a distribution's build is, CMake writes
into the configuration file and into `shewchuk_revisited-targets.cmake`

```cmake
# Use original install prefix when loaded through a "/usr move"
# cross-prefix symbolic link such as /lib -> /usr/lib.
get_filename_component(_realCurr "${CMAKE_CURRENT_LIST_DIR}" REALPATH)
get_filename_component(_realOrig "/usr/lib/cmake/shewchuk_revisited" REALPATH)
if(_realCurr STREQUAL _realOrig)
  set(PACKAGE_PREFIX_DIR "/usr")
endif()
```

(`set(_IMPORT_PREFIX "/usr/lib/cmake/shewchuk_revisited")` in the file of
the export). On Debian and Ubuntu the directory in them is
`/usr/lib/<architecture>/cmake/shewchuk_revisited`: GNUInstallDirs gives a
tree with the prefix `/usr` the directory of libraries
`lib/<architecture>` there (`lib/x86_64-linux-gnu` on the runners of the
CI), and the archive and the package are installed below it. Those lines
name the configured prefix. They take effect only
where the package is read from that very directory, and everywhere else
the files find each other relative to themselves: a package with them is
moved like any other. `library.package` takes exactly those lines out
before it searches for the configured prefix, so that the prefix in any
other line is still a finding; to hold that, it configures its second tree
again with the prefix `/usr`, installs it to a prefix of its own, and
requires no finding there and one finding in a copy with `/usr` in one
more line of the configuration file. (Until then the test failed in a tree
configured with the prefix `/usr`, at those lines, and this paragraph said
"have none" without the exception. A tree configured with `/usr` and
installed to another prefix passes the whole test, its consumer included.)

The archive has what its objects have: nothing in a build without debug
information with GCC or a clang, the directory of the compilation and the
names of the sources with debug information, the name of the source in
LLVM bitcode, and with MSVC and clang-cl the path of each object file in
every configuration. Those are the objects' own, which the comparison of
the members holds, and the test prints them and does not require them.

This is so for relative destinations, which are `GNUInstallDirs`' own. An
absolute `CMAKE_INSTALL_LIBDIR` or `CMAKE_INSTALL_INCLUDEDIR` is written
into the files as it is given, and such a tree is where it is.

### What is not installed at all

- **A sanitizer build** (`SHEWCHUK_SANITIZE`). Its objects are
  instrumented, need the sanitizer's run-time library, which the package
  does not name, and are not the code that the project measures. `cmake
  --install` of such a tree stops in front of the first file, with a
  message that says so. The tree still configures and builds: the refusal
  is a rule of the installation, not of the configuration.
- **A fuzzing build** (`SHEWCHUK_BUILD_FUZZER`), with every value of
  `SHEWCHUK_SANITIZE`. With `-DSHEWCHUK_SANITIZE=none`, one of the three
  combinations that the workflow `Fuzz` builds, the tree has no sanitizer,
  and its library is instrumented all the same: `tests/fuzz/CMakeLists.txt`
  compiles the shipped target with `-fsanitize=fuzzer-no-link`, as a
  private option that no interface property shows. Such a tree was
  installed by the first form of the package: `cmake --install` ended with
  0 and six files, the archive had the undefined symbols
  `___sanitizer_cov_8bit_counters_init` and `___sanitizer_cov_pcs_init`
  (LLVM clang 22), and a consumer of that package did not link. It is
  refused for what it is, like a sanitizer build.
- **A tree whose library would give a consumer an option.** When the tree
  is generated, `cmake/InstallPackage.cmake` asks the target for its
  `INTERFACE_COMPILE_OPTIONS`, `INTERFACE_COMPILE_DEFINITIONS`,
  `INTERFACE_COMPILE_FEATURES` and `INTERFACE_LINK_OPTIONS`, and `cmake
  --install` stops in front of the first file if one of them is not empty,
  naming it. A coverage tree (`SHEWCHUK_COVERAGE`) is such a tree, and a
  test configuration like the first: its instrumented library tells what
  links it to link clang's profile run-time (`INTERFACE_LINK_OPTIONS`).
  So is a tree in which a later change of the project, or a consumer that
  has the project as a subdirectory, has given the target an interface
  option: the package of such a tree would hand it to every consumer.

`library.package` runs in the two sanitizer legs and in the coverage leg of
the CI, where it requires exactly that: the message, and no file below the
prefix. No leg of the CI is a fuzzing tree, so the six jobs of the workflow
`Fuzz` run that one test in theirs, in front of the fuzzing.

### As a subdirectory

A project that takes the library with `add_subdirectory()` or
`FetchContent` and installs itself does not find this library among its
installed files: the install rules are created only where the project is
the top-level one. `-DSHEWCHUK_INSTALL=ON` creates them in a subdirectory
too (the option is ON by default at the top level and OFF below), and the
consumer's `cmake --install` then installs the seven files next to its own.
A consumer that exports a static library of its own which links
`shewchuk::predicates` needs that: CMake requires every target that such a
library links to be in an export, and says so when the tree is generated.
`library.package_subdirectory` installs a consumer's tree both ways.

With the option OFF, which is the default below the top level, the
target is what it was before the package existed, but for two things that
no build sees: its include directory is written inside
`$<BUILD_INTERFACE:...>`, and it has a name for an export. And the scope
that adds the project has one variable more behind that line,
`shewchuk_revisited_VERSION`, and a build that redirects `find_package()`
to the project has the project's version file in the place of CMake's in
its directory of redirections ([The version](#the-version)).

A consumer that installs a static library of its own which links
`shewchuk::predicates`, and has no export, gets no such message: its
archive is installed, needs this library's functions, and this library's
archive is not installed unless `SHEWCHUK_INSTALL` is ON. That is as it was
before the package existed.

**One way of taking the library per build.** A build that has taken the
project with `add_subdirectory()` or `FetchContent` and then calls
`find_package(shewchuk_revisited CONFIG)` has the target
`shewchuk::predicates` already, and it is the library as that build
compiles it, with the build's flags in front of the project's options. The
file of an export leaves an existing target alone, and so the installed
package reported itself as found there (`shewchuk_revisited_FOUND` 1,
`shewchuk_revisited_DIR` the directory of the installed package), while
the build compiled the library's two sources itself: the opposite of what
the package is for, and no message. The configuration file now looks:
where the target exists and is not an imported one, the package is not
found, and says why ("This build has a target shewchuk::predicates
already, and it is not the installed library ..."); with `REQUIRED` that
stops the configuration. `library.package_subdirectory` asks it of a
consumer. In the other order CMake itself stops, at the project's
`add_library(shewchuk::predicates ALIAS ...)`: "another target with the
same name already exists". A `FetchContent_Declare()` with
`OVERRIDE_FIND_PACKAGE` (CMake 3.24) answers the `find_package()` calls of
a build with the fetched project, and what a request for a version gets
there is in [The version](#the-version). The installed configuration file
is not read for a request that the fetched project answers. For one that
it refuses CMake goes on searching, and an installed package of a version
that answers the request is then read and is not found, with the reason
above (by hand: a request for the next patch version, with an
installation of that version on the search path).

**The project's own files, and a consumer's of the same names.** The
top-level `CMakeLists.txt` reads `cmake/StrictFloatingPoint.cmake`,
`cmake/Sanitizers.cmake` and `cmake/InstallPackage.cmake` by their paths.
It read them by their names (`include(InstallPackage)`), and a name is
looked for along `CMAKE_MODULE_PATH`, where the directories of a consuming
project stand in front of the project's own. A consumer with a file of its
own called `InstallPackage.cmake` there got that file read: with
`-DSHEWCHUK_INSTALL=ON` no install rule of the library was created, and
nothing said so. With a `Sanitizers.cmake` of its own, a common name, the
consumer's link failed at a library `shewchuk_sanitize`, which is the
project's INTERFACE library and was never made. With a
`StrictFloatingPoint.cmake` of its own the library was compiled without
the group of the project's options (`-O3 -DNDEBUG -std=c++20 -arch arm64
-Wall -Wextra` and no more, in Release, with Apple clang 21 and LLVM clang
22), and the link of what used it failed in the same way; the object had
no fused multiply-add all the same, by the pragma of
`src/pragma_state.h`, and with GCC 16.2 the configuration stopped at
`Unknown CMake command "shewchuk_target_option_group"`. No wrong sign came
of it; it was one file name away from a library without its options. The
consumer of `library.package_subdirectory` has
three such files on its module path, and the test requires that none of
them is read. The CMake files of the tests still read two files of the
project by their names (`FloatingPointOptionFacts`, and the find module
for GMP); a consumer does not build the tests.

### A static library, and position-independent code

The library is a static library whatever `BUILD_SHARED_LIBS` says
(`library.package_subdirectory` builds it for a consumer that sets it). A
shared library would be another link of the same objects that nothing
tests: which
symbols it exports and how (the budget gate holds the nine exported
functions of the archive), and whether a call from one of its functions to
another can be taken over by a function of that name in the program (the
table below shows what GCC makes of that question for an archive already).
A consumer whose own libraries are shared links the archive into them, and
for that the objects have to be position-independent on most ELF targets.

That is not what the project builds unless it is asked.
`-DCMAKE_POSITION_INDEPENDENT_CODE=ON`, given when the library's tree is
configured, makes CMake put `-fPIC` on the command line of the two sources,
in front of the project's options. What that does to the objects (the
library alone, in Release; on hosted runners by the workflow `Package
variants`, `.github/workflows/package-variants.yml`, which is started by
hand: run 47931775782, made from a branch that starts those jobs by a
push; and on the development machine):

| Compiler | The objects with `-fPIC` |
|---|---|
| clang 21.1 for x86-64 (baseline and x86-64-v3) and clang 18.1 for arm64, on Linux; Apple clang 21, LLVM clang 22 and GCC 16 for arm64 on macOS, where all code is position-independent; MSVC 19.52, for which CMake has no option of that meaning | byte for byte those without |
| GCC 15.2 for x86-64 (baseline; x86-64-v3) and GCC 13.3 for arm64, on Linux | another object of `src/predicates.cpp`: 289,402 bytes of code for 291,656 (295,650 for 297,614; 172,660 for 174,348). The four `shewchuk_<name>_sign()` are no longer the code of the predicate with the conversion behind it (83, 119, 153 and 198 instructions for baseline x86-64) but a call of `shewchuk_<name>()` and the conversion (16, 16, 16 and 14 instructions): under `-fPIC` GCC does not inline a function that a program could replace by one of its own into its neighbour. The object of `src/fp_environment.cpp` is the same |

So position-independent code is not the default: with GCC on Linux it is
other code than the project measures and tests (the benchmarks, the budget
gate and the value hashes of the CI are those of the default build), most
of all in the functions that return the sign. A consumer that needs it asks
for it when it configures the library's tree, and runs the test suite of
that tree. With a clang the objects are the same either way. (The compilers
of these Linux images make position-independent executables by default,
`-fPIE`, and the default objects are of that kind; whether an archive of
them links into a shared library depends on the target and on the linker,
and was not tried.)

### What the package does not cover

A consumer of the package compiles nothing of the library but the inline
functions of the two headers, and what it does to its own program is its
own. Four things are left where they were:

- **The inline functions of the headers** are compiled by the caller, with
  the caller's flags: the nine of the namespace `shewchuk`, and the five
  names of 1996. Each is one call of the library's function of its name
  with its own parameters, and `exactinit()` is empty: no operator, no
  constant and no conversion that a floating-point flag could change.
  `library.header_standards` reads that in the text of the headers, in
  every leg. Measured once besides: an object that holds all fourteen (a
  table of their addresses makes the compiler emit them) is byte for byte
  the same with and without `-ffast-math -ffp-contract=fast`, at `-O0`,
  `-O2` and `-O3`, with Apple clang 21, LLVM clang 22 and GCC 16 for arm64,
  and in it each is one branch to the library's function.
- **A caller that links with link-time optimization.** With GCC the
  installed archive holds machine code and nothing else, whatever the
  build of the library was asked for: the project's `-fno-lto` stands
  behind a `-flto` among the flags and behind what
  `CMAKE_INTERPROCEDURAL_OPTIMIZATION` adds (issue #126; with either, GCC
  15.2 for x86-64, GCC 13.3 for arm64 and GCC 16.2 make byte for byte the
  objects of a build without). A consumer's link has nothing of the library
  to inline, and `library.package` fails on an installed object that holds
  GCC's link-time representation. With a clang the project lets whoever
  builds the library ask for link-time optimization (a copy of a predicate
  that clang inlines into a caller keeps the library's arithmetic:
  [exactness.md](exactness.md#callers-flags-and-link-time-optimization)),
  and the installed archive is then no machine code: with `-flto` among the
  flags of the library's build, or with
  `CMAKE_INTERPROCEDURAL_OPTIMIZATION=ON`, clang 18.1, clang 21.1 and Apple
  clang 21 install an archive of two files of LLVM bitcode (the same
  workflow; `library.package` prints what it finds), which also name the
  source file they were made from. (LLVM clang 22 on the development
  machine does with the second; with the first, the system's `ar` and
  LLVM's `ranlib` made no archive of its bitcode there, on `main` as
  here.) The machine code of such a library is
  made when a program is linked, by the consumer's linker, with the options
  of that link: an installation of that kind does not have the property
  that this section started with. What the project has tested of it is what
  `library.lto_fast_math_caller` tests in the build tree, and once here:
  the consumer of `library.package`, compiled and linked with `-ffast-math
  -ffp-contract=fast` against such an archive (Apple clang 21), gets the
  exact sign on its twelve inputs. A back-end option on the link line of
  such a program is in the list of
  [what nothing detects](#unsupported-and-nothing-detects-it). Measured
  with Apple clang 21: a program compiled with `-ffast-math
  -ffp-contract=fast -flto` and linked with `-flto
  -Wl,-mllvm,-fp-contract=fast` against the archive of bitcode has 121
  fused multiply-adds; linked without that back-end option it has none,
  and against the default archive of machine code it has none with or
  without it, so the 121 are in the code of the library. (The few signs
  that program asked were exact, which shows nothing about the others.)
  The default build has no link-time optimization, and that is the build
  to install.
  (MSVC's `/GL` was not tried.) `cmake --install` of a tree whose objects
  are LLVM bitcode says so, with a warning as its last message ("the
  installed archive holds LLVM bitcode, not machine code ..."), and
  installs: what a build with a clang may ask for was decided with issue
  #126 and is not changed by the package. `library.package` requires the
  warning where it finds bitcode, and no such warning where it does not.
- **Whether the archive is for the consumer's target**, beyond the size of
  a pointer. The version file compares that size
  ([The version](#the-version)) and nothing else of the two targets:
  CMake's file has nothing else. So a consumer for another target whose
  pointers have the same size finds the package and fails at the link: a
  project configured with `-DCMAKE_OSX_ARCHITECTURES=x86_64` against an
  arm64 installation is configured without a message
  (`shewchuk_revisited_FOUND` 1 for the versioned request of the
  README), and its link ignores both members of the archive ("found
  architecture 'arm64', required architecture 'x86_64'") and ends with
  undefined symbols (Apple clang 21; as it was before the package had a
  version file). A check of the processor's name was not added. CMake has
  no name for a target that is the same in the tree that installs and in
  the tree that finds: in that consumer for x86-64
  `CMAKE_SYSTEM_PROCESSOR` is `arm64`, the host's, and `arm64`, `aarch64`
  and `ARM64` are one processor. A package that refuses its own target
  would be worse than a link that names the architecture. A consumer that
  has enabled no language (`project(... LANGUAGES NONE)`) has no pointer
  size; nothing is compared for it, and it finds the package.
- **The floating-point environment of the calling thread.** The consumer of
  `library.package` is compiled and linked with `-ffast-math`, and on some
  platforms a program linked that way starts with flush-to-zero enabled.
  The signs are exact only in the default environment
  ([exactness.md](exactness.md#the-floating-point-environment)); an
  installed library changes nothing about that, and the inputs of the
  test's consumer have nothing near the subnormal range. The programs
  print what `shewchuk_fp_environment()` returns: 2, subnormal numbers
  replaced by zero, in the Linux legs for x86 and for arm64, where the
  start-up code of such a program enables that; 0 on macOS and on Windows;
  and 8, "cannot tell", for s390x, 32-bit Arm and WebAssembly, where the
  function reads no control register.

### The standard a caller needs

The library is built as C++20. A caller's translation unit is compiled in
the standard of the caller's project, and reads the headers in that
standard. They are for **C99 and C++11, and every later standard of
either** (issue #150): `<shewchuk/predicates.h>` and
`<shewchuk/predicates_1996.h>` compile without a message under the
strictest warnings of GCC, clang, MSVC and clang-cl in every standard that
the compilers of the CI have, from C++11 (MSVC: C++14, the oldest it has)
to C++26 and from C99 to C23 (`library.header_standards`).

Until then the C++ part of the public header declared its five constants,
`shewchuk::sign_not_finite` and the four `shewchuk::fp_*`, as `inline
constexpr int`, and inline variables are C++17. In a standard before that
(Apple clang's own default is C++14), GCC and the clangs warned five times
in every file that included the header (GCC 16 and Apple clang 21, on
`main`'s header, with `-std=c++11` and `-std=c++14`), and refused it where
warnings are errors; MSVC, whose own default is C++14 too, did not compile
such a file at all (`error C7525: inline variables require at least
'/std:c++17'`, MSVC 19.52: what the control of the test gets). Three forms
were possible, and they differ in what a constant is for a caller:

| Form | In which standards | Type | Address |
|---|---|---|---|
| `inline constexpr int` | C++17 on | `const int` | one object in the whole program |
| `constexpr int` at namespace scope | C++11 on | `const int` | one object per translation unit (internal linkage) |
| an enumerator of an unnamed `enum` | every C++ | the enumeration | none: not an object |

The header now has the first where the compiler has inline variables (by
the feature-test macro `__cpp_inline_variables`) and the second elsewhere.
For a caller in C++17 or later nothing changes: the header is, token for
token, what it was. A caller in C++11 or C++14 gets constants of the same
name, type and value, usable wherever a constant expression is asked for;
what they lack is a single address, which shows to code that takes the
address of a constant or binds a reference to it (and is why such code in
an inline function of two translation units is, by the letter of the
standard, two definitions that differ: the reason the language got inline
variables). For a caller in C++11 or C++14 with GCC or a clang that is a
change of behaviour, not only a property: those compilers took the old
header in those standards with five warnings per file, inline variables as
an extension, and the constants were then one object in the program. Two
translation units that compare the address of
`shewchuk::sign_not_finite` got "the same" with the header of `main` and
get "not the same" with this one, with `-std=c++11` and `-std=c++14`
(Apple clang 21, LLVM clang 22, GCC 16.2); from C++17 on they get "the
same" with both. The enumerator would have that problem in no standard, but it
changes the type of every constant, for the callers of C++17 too:
`std::max(sign, shewchuk::sign_not_finite)` no longer compiles (GCC 16,
Apple clang 21: no function matches an `int` and an enumeration), and
`auto` and a template deduce an enumeration. `library.header_standards`
holds the type (`const int`) and that the address can be taken, in every
standard.

The macros of the C part (`SHEWCHUK_SIGN_NOT_FINITE`, `SHEWCHUK_FP_...`)
are what they were, in C and in C++.

### What it changes for a build that takes the library as before

Nothing in the library's code. `src/CMakeLists.txt` has two changes, the
include directory inside `$<BUILD_INTERFACE:...>` and the name of the
exported target, and the top-level `CMakeLists.txt` reads the project's
three CMake files by their paths; none of that reaches a command line.
The header is, in the standard the library is built in, the tokens it
was. The command line of `src/predicates.cpp` is the same text, option for
option, and in Release the two objects of the shipped library are byte for
byte those of `main` at 5b2bce0 with Apple clang 21, LLVM clang 22 and GCC
16.2 on the development machine. On hosted runners the workflow `Consumer
flags` compares the objects of the shipped library, of its three test-only
builds and of the 1996 file with those of the tree that the pull request
starts from: byte for byte in Release with GCC 13.3, 14.2 and 15.2, clang
18.1 and 21.1, Apple clang 21, MSVC 19.52 and clang-cl 22.1 (run
47965640654, of the commit fdacd7a, against `main` at 5b2bce0; behind that
commit only documents changed. Run 47932541804 found the same for the
first version, against `main` at 40f540c).
With debug information (RelWithDebInfo, Debug) they are the same files
with the clangs. With GCC and with MSVC some of them differ in their
sections of debug information and in no other: one object of six with GCC
13.3 to 15.2 (`.debug_info`), four with MSVC (`.debug$S` and `.chks64`).
With GCC 16.2 for macOS four differ too; the two of the shipped library
were compared section by section, and differ by five and six bytes of
`__debug_info` and in no other section. The five constants of the
namespace stand on other lines of the header than they did, which GCC
records for each, and MSVC records a checksum of every file it read.

The version changed nothing of that either. `project()` names a `VERSION`,
the top-level `CMakeLists.txt` sets one variable in the scope that adds
the project and, where that build redirects `find_package()` to the
project, writes one file into its directory of redirections, and
`cmake/InstallPackage.cmake` writes one file more: none of it reaches a
command line, and no file under `src/` or `include/` was touched.
`CXX_DEFINES`, `CXX_INCLUDES` and `CXX_FLAGS` of the library's sources
are the same text as on `main` at 294a26d, and in Release the two objects
are byte for byte those of that commit with Apple clang 21, LLVM clang 22
and GCC 16.2 on the development machine. On hosted runners the workflow
`Consumer flags`, started by hand for it, found the six objects (the
shipped library, its three test-only builds, the 1996 file) byte for byte
those of `main` in Release, in RelWithDebInfo and in Debug in all twelve
of its jobs: GCC 13.3, 14.2 and 15.2, clang 18.1 and 21.1, Apple clang
21, MSVC 19.52 and clang-cl 22.1 (run 48011619056, of the commit 0e0a510,
against `main` at 294a26d; behind that commit only this page and a
comment of the installed configuration file changed. Run 47989976232
found the same for the commit e3fcbb9, before the top-level file wrote
the version file of a build that redirects `find_package()`). With debug
information too, this time: no line of a source or of a header moved.

### The tests

| Test | What it holds |
|---|---|
| `library.package` | the seven files and no eighth; the members of the installed archive are the objects of the tree; the installed target has the include directory and nothing else; no path of the machine in the files of the package and in the headers, but for CMake's own lines for the prefix `/usr`; `DESTDIR`; a second configuration installed to the same prefix adds its own archive and its own file of the export, and each archive keeps the objects of its own tree; a consumer of the moved tree, in C++ and in C, compiled with the strictest warnings as errors and with `-ffast-math -ffp-contract=fast` (`/fp:fast`), links the archive of its own configuration and gets the exact signs; the version that the package states is the project's, every request of the table of [The version](#the-version) gets the answer it has there, and a consumer whose pointers have another size is refused; a request for an optional component is found and one for a required component is not; the warning of an archive of LLVM bitcode; in a sanitizer build, a fuzzing build and a coverage tree, the refusal |
| `library.package_subdirectory` | as a subdirectory the target is what it was and nothing of the library is installed; with `SHEWCHUK_INSTALL=ON` the seven files are; a consumer reads the version of the project in `shewchuk_revisited_VERSION`, behind `add_subdirectory()` and behind `FetchContent_MakeAvailable()`; the project reads its own files and none of a consumer's of the same names; an installed package is not found by a build that has the library as a subdirectory; a consumer that declares the project with `OVERRIDE_FIND_PACKAGE` gets, from its first `find_package()` on, the version and the answers of the installed package to the requests of the table of [The version](#the-version) (with CMake 3.24 or newer; with an older one that step is not asked, and the test reports itself as skipped) |
| `library.header_standards`, `negative_control.header_standards` | the two headers in every standard a caller can have, with the strictest warnings as errors; the inline functions only forward; and `inline constexpr` in every standard is refused before C++17 |
| `release.version` | the tag and the versions that README.md, CONTRIBUTING.md and the pages of `docs/` name are the version of the `project()` line, the table of [The version](#the-version) is the requests of `library.package` with their answers, every other `find_package()` with a version that the documents show is a request that the package answers, and no CMake file of the package writes the version as a number ([testing.md](testing.md#the-documents-and-the-release)) |

**With the oldest CMake.** `cmake_minimum_required()` names CMake 3.20,
and the legs of the CI have the CMake of their runner images, which is
years newer (4.5 on the Linux image when this was written). Nothing ran
the project with the version it promises to work with, so the workflow
`Package variants`, which is started by hand, has two jobs that take
CMake 3.20.6 from Kitware's release, by its checksum, build the whole
project with it and run the quick tier with its `ctest`, with GCC 15.2
and with clang 21.1 for baseline x86-64: 201 and 200 tests, none failed,
11 and 12 skipped: the tests that the same compilers skip in the legs of
the CI, and `library.package_subdirectory`, which reports itself as
skipped for one step that a consumer cannot be asked with that CMake (run
48011613264, of the commit 0e0a510; run 47989980236, of the commit
e3fcbb9, had 10 and 11 skipped, before the test had that step). The tests
of this table are among them, so the version file, the files of the
export and the two consumers were written, configured, built and
installed by that CMake, and the consumer's ten requests, a range among
them, were answered by its `find_package()`. What the project uses of a
newer CMake stands behind a check: one option of the consumer of
`library.package` (`CMAKE_COMPILE_WARNING_AS_ERROR`, CMake 3.24); the
version file that the project writes for a build that redirects
`find_package()` to it ([The version](#the-version)), into a directory
that CMake has from 3.24 on, and nothing where the variable that names
that directory is empty; and the step of `library.package_subdirectory`
that asks such a build, which an older CMake is not asked.
`FIND_PACKAGE_ARGS` and `OVERRIDE_FIND_PACKAGE` themselves are what a
consumer with CMake 3.24 can write, and no file of the project's own
build uses them. On the development machine CMake 3.20 did not run: the
project was built and tested there with CMake 4.0.

They run in every leg of the CI ([testing.md](testing.md) has what each
requires and the controls). The consumer's two programs are programs for
the leg's target: under the emulator in the legs for s390x and 32-bit Arm,
under Node.js for WebAssembly. A cross-compiling tree that names no
emulator builds them and does not run them, and the test is then reported
as skipped, with that reason, and not as passed; so are the header rows
for a compiler of a kind that the test has no options for.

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
| `gcc-13/linux-arm32/baseline` | 303,044 | not measured | not measured | not measured | not measured |
| `clang-18/linux-arm64/baseline` | 146,972 | 3,584 | 9,456 | 15,680 | 53,488 |
| `gcc-13/linux-arm64/baseline` | 170,128 | 3,648 | 9,264 | 14,800 | 52,096 |
| `gcc-13/linux-s390x/baseline` | 557,808 | not measured | not measured | not measured | not measured |
| `clang-21/linux-x86-32/baseline` | 410,433 | 4,596 | 10,420 | 17,412 | 55,236 |
| `gcc-15/linux-x86-32/baseline` | 674,237 | 4,864 | 11,760 | 17,312 | 54,672 |
| `clang-21/linux-x86-64/baseline` | 180,109 | 3,920 | 9,672 | 16,144 | 53,704 |
| `gcc-15/linux-x86-64/baseline` | 286,705 | 4,256 | 10,088 | 15,736 | 52,856 |
| `clang-21/linux-x86-64/avx2+fma` | 200,013 | 3,920 | 9,584 | 15,952 | 53,912 |
| `gcc-15/linux-x86-64/avx2+fma` | 293,711 | 4,400 | 10,256 | 15,856 | 52,928 |
| `apple-clang-21/darwin-arm64/baseline` | 133,164 | 3,520 | 9,040 | 15,536 | 53,280 |
| `msvc-19.52/windows-x86-64/baseline` | 275,271 | 4,224 | 9,296 | 15,072 | 47,264 |
| `msvc-19.52/windows-x86-64/avx2` | 284,448 | 4,192 | 9,296 | 15,040 | 47,296 |
| `clang-cl-22/windows-x86-64/avx2+fma` | 139,688 | not measured | not measured | not measured | not measured |
| `msvc-19.52/windows-x86-64/baseline+fp-strict` | 276,719 | 4,256 | 9,296 | 14,976 | 47,200 |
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
