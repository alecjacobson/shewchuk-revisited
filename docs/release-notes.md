# shewchuk-revisited 1.0.0

The first release. These notes say what it is, what its guarantee rests on,
where it is built and tested, how it has to be built, and what was open
when it was made. Each statement is meant to be checked in the repository
at the tag `v1.0.0`, and the pages named here say more than the notes do.

## What it is

Exact geometric predicates on points with `double` coordinates:
`orient2d`, `orient3d`, `incircle` and `insphere`, each the sign of a
determinant, exact for every finite input: a port of the four adaptive
predicates of the 1996 `predicates.c`, with an exact integer stage and a
guard of the input domain added. [scope.md](scope.md) says what the library
is and what it is not going to be.

- **Nine functions** in one static library. `shewchuk_orient2d()`,
  `shewchuk_orient3d()`, `shewchuk_incircle()` and `shewchuk_insphere()`
  return a `double` whose sign is the exact sign, as the functions of 1996
  do. `shewchuk_orient2d_sign()`, `shewchuk_orient3d_sign()`,
  `shewchuk_incircle_sign()` and `shewchuk_insphere_sign()` return the sign
  as an `int`. `shewchuk_fp_environment()` tells a caller whether the
  calling thread is in the floating-point environment in which the signs
  are exact.
- **Two headers**: `<shewchuk/predicates.h>`, and
  `<shewchuk/predicates_1996.h>` with the names of the 1996 file.
- **A caller needs** C99 or C++11, or any later standard of either
  ([building.md](building.md#the-standard-a-caller-needs)).
- **A build needs** CMake 3.20 or newer and a C++20 compiler that the
  project has floating-point options for: GCC, clang (Apple clang among
  them), MSVC 19.30 or newer, or clang-cl. Another compiler is refused when
  the build is configured ([building.md](building.md#refused)).

## The guarantee, and what it rests on

For finite coordinates every predicate returns a value whose sign is
exactly the sign of the determinant. There is no exponent range to
respect: subnormal coordinates, coordinates next to the largest double and
any mixture are decided exactly, where the 1996 code returns wrong signs,
silently, outside an exponent range. A coordinate that is an infinity or a
NaN gives a NaN, and `SHEWCHUK_SIGN_NOT_FINITE` from the sign-returning
functions. [exactness.md](exactness.md) is the ledger of it: what each
stage claims, what the claim rests on, and where the argument is written
down. What follows is that page in short.

**The conditions** ([Assumptions](exactness.md#assumptions)). Every claim
holds only if

- the library is compiled as the project's build compiles it, so that
  every `+`, `-` and `*` is one correctly rounded operation, performed as
  written: no contraction into a fused multiply-add, no reassociation
  ([How it has to be built](#how-it-has-to-be-built));
- the calling thread rounds to nearest and has neither flush-to-zero nor
  denormals-are-zero on. The predicates neither check that nor set it;
  `shewchuk_fp_environment()` returns 0 only if it is so.

**Proved, and tested.** The exact integer stage
([proofs/integer-stage.md](proofs/integer-stage.md)). The guard of the
first filter and the routing of every finite input
([proofs/input-domain.md](proofs/input-domain.md)); that page says which of
its parts are proofs and which rest on a premise about the 1996 code that
was established by reading it. The floors of the guard and the limits of
the integer tiers are tied to their derivation by `static_assert`s; the
code that applies the guard at run time is not, and a test of its own
holds it (`library.filter_guard`). The sign that the last stage of
`orient2d` returns
([proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md)), in the
place of a theorem of the paper that does not hold as printed; what that
proof rests on is said further down. Of the error-bound constants of the
stages of 1996, one has a derivation in this repository: `ccwerrboundB`,
the bound of stage B of `orient2d`, with the rounding of its estimate
([proofs/stage-b-estimate.md](proofs/stage-b-estimate.md)); that
derivation inherits theorems of the paper about the expansion that the
stage sums.

**Inherited from the 1996 paper.** Apart from rewrites that cannot change
a returned value, the floating-point stages perform the operations of the
1996 code in its order, and their claims are the paper's, where this
section does not name a derivation of this repository. Whether each of the
other error-bound constants is large
enough for every input is not established by a test and not proved again
here: until they have a derivation, they rest on the paper and on decades
of use
([What is and is not established](exactness.md#what-is-and-is-not-established)).

**Tested** ([testing.md](testing.md)). No sign of the library differs from
the sign of an exact oracle on a corpus that reaches every stage and every
route, nor on several hundred thousand inputs outside the range of the
1996 code, up to both ends of the format, where the 1996 code fails. Built
without the integer stage in front of its stages of 1996 and without the
guard, the library returns the values of the 1996 file bit for bit
wherever that file decides in a stage the library has. On the corpus and
on inputs constructed for it, at every evaluation of a filter the estimate
is within what the error bound allows of the exact determinant
(`library.filter_soundness`). The recorded hash of the values that the
library returns on the corpus is reproduced on every target of the table
below (`differential.library`).
[mutation.md](mutation.md) lists wrong versions of the code, one by one:
which of them the tests kill, which only a `static_assert` stops, and which
nothing stops.

**Only observed.** A sign test cannot show that a bound is large enough,
and for three constants the suite shows less than for the others: no
evaluation of the suite requires the constants 26, 44 and 71 of stage C of
`orient3d`, `incircle` and `insphere`. What holds them is the comparison
with the 1996 code, which pins the bounds to the 1996 code's, not to the
determinant.

<!-- open-at-release:begin -->
**Theorem 13 of the paper does not hold as printed, and neither does its
Corollary 22** ([exactness.md](exactness.md#building-blocks), "Theorem 13
and what rests on it"). The sum of two nonadjacent expansions by
`fast_expansion_sum_zeroelim()` is not always strongly nonoverlapping, as
the paper defines it, and neither is the product of a strongly
nonoverlapping expansion and a double by `scale_expansion_zeroelim()`. The
value of every sum and of every product is exact all the same, and no
wrong result is known. What was done about it, and what stays:

- *The last stage of `orient2d`* is the one place where the library reads
  a sign off an expansion that is a sum of sums: stage D returns the
  largest component of the result of three such sums. That this component
  has the sign of the determinant is proved in this repository
  ([proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md), Theorems A
  and B): the sums keep a shape that is nonoverlapping and in order of
  increasing magnitude. Of the paper's statements about expansions that
  proof inherits none. It inherits the exactness of `Fast_Two_Sum`,
  `Two_Sum` and `Two_Product`, and for the values of the stage being those
  of arithmetic without overflow and underflow it rests on
  [proofs/input-domain.md](proofs/input-domain.md), with the status that
  page gives its parts. `library.orient2d_stage_d` checks the statements of
  the two theorems on every evaluation of the stage;
  [exactness.md](exactness.md#orient2d) says which lemmas of the proof a
  test checks, and which none does.
- *Stage B of `orient3d`, `incircle` and `insphere`* compares an estimate
  with a bound and reads no sign off a component. Its claim is the paper's
  and is not derived:
  [proofs/stage-b-expansions.md](proofs/stage-b-expansions.md) derives the
  sign for every decision except one on an estimate that equals its bound
  (`insphere`: one among the four doubles from the bound up), for an
  expansion of the shape that the expansion of stage B is proved to have
  for `orient3d` and `incircle`, with the paper's Theorem 19, and is
  observed to have, on every evaluation of the suite, for `insphere`:
  stage B of `insphere` scales sums, and whether a scaled expansion keeps
  that shape is not known (issue #157, open at this release).
<!-- open-at-release:end -->

## Where it is built and tested

Every pull request and every push to `main` runs the test suite on these
(`.github/workflows/ci.yml`; [building.md](building.md#supported-what-ci-builds-and-tests)
has the legs one by one). The versions are those of the runner images when
this was written, and move with the images.

| Target | Compiler | What runs |
|---|---|---|
| x86-64 Linux, baseline (no AVX, no fused multiply-add) | GCC 15.2, clang 21.1 | the quick tier at `-O3`, `-O2` and `-O0`; at `-O3` the deep tier too |
| x86-64 Linux, `-march=x86-64-v3` (AVX2 and fused multiply-add) | GCC 15.2, clang 21.1 | the quick tier at `-O3` and `-O2`; clang also at `-O0` |
| 32-bit x86 Linux with SSE2 arithmetic | GCC 15.2, clang 21.1 | the quick tier at `-O3` |
| arm64 Linux | GCC 13.3, clang 18.1 | the quick tier at `-O3` |
| arm64 macOS | Apple clang 21 | the quick tier at `-O3` |
| x86-64 Windows | MSVC 19.52 with `/fp:precise`, with `/fp:strict` and with `/fp:precise /arch:AVX2`; clang-cl 22.1 with `/arch:AVX2` | the quick tier in Release |
| s390x Linux, 64-bit and big-endian | GCC 13.3, a cross compiler | the quick tier at `-O3`, under an emulator (`qemu-user`). No processor of the architecture has run the library |
| 32-bit Arm Linux, `armv7-a` with VFPv4 and hardware floating point | GCC 13.3, a cross compiler | the quick tier at `-O3`, under the same emulator |
| WebAssembly, wasm32 | Emscripten 3.1.69 (clang 19.1) | the quick tier at `-O3`, under Node.js |
| x86-64 Linux, instrumented | clang 21.1 | the quick tier with AddressSanitizer and UndefinedBehaviorSanitizer, with ThreadSanitizer, and with source coverage of the library, whose list of what no test executes is a gate ([testing.md](testing.md#source-coverage)) |

What is less than "tested on every pull request":

- **Run by hand, not in the CI**: GCC 16 and LLVM clang 22 on an arm64
  Mac, the machine the library was developed on.
- **Documented, not tested**
  ([building.md](building.md#flags-enforced-but-not-tested)): GCC and clang
  for other architectures and operating systems, MSVC for other targets
  than x86-64, clang-cl for anything but x86-64 with `/arch:AVX2` (for
  baseline x86-64 the suite passed twice on a hosted runner, by hand, and
  no leg builds it), and optimization levels other than `-O0`, `-O2` and
  `-O3`.
  The project sets its options there and nothing more is known; the tests
  to run on such a build are `differential.library` and `library.no_fma`.
- **Measured, and not on every target**: speed. The numbers of
  [Speed](#speed) are of an Apple M4 with three compilers, and of
  GitHub-hosted runners for x86-64 and for arm64 Linux with GCC and clang
  ([benchmarking.md](benchmarking.md#x86-64) says how far the numbers of
  such a runner go). `bench/results` has no measurement of another target
  of the table, and the three legs that run under an emulator or under
  Node.js build no benchmark harness.
- **What the newer legs do not hold** is in [Open at the release](#open-at-the-release).

## How it has to be built

The library has to be built by the project's own CMake files. They compile
its two sources with the floating-point options that exactness depends on,
behind every other option of the command line, and the same sources
compiled otherwise can return wrong signs without a message. Code that
calls the library may be compiled with any flags, link-time optimization
included. The flags, the forced includes and the include directories that
a consuming project gives every target are another matter, because they
stand on the command line of the library's sources too: the build takes
back or refuses what they would do to the library's arithmetic, one kind
at a time, and [building.md](building.md) says which builds are tested,
which are refused, and which are neither and nothing detects
([A consumer's flags in front of the project's options](building.md#a-consumers-flags-in-front-of-the-projects-options),
[Unsupported, and nothing detects it](building.md#unsupported-and-nothing-detects-it)).

Two ways to take it, with the commands in the README
([Installation and use](../README.md#installation-and-use)); both give a
build the target `shewchuk::predicates`:

- **Into the consumer's build**: `FetchContent` at the tag `v1.0.0`, or
  the repository as a subdirectory. The library is then compiled in the
  consumer's build, by the project's CMake files, and the paragraph above
  applies to that build.
- **As an installed package**: `cmake --install` of a tree of the project,
  and `find_package(shewchuk_revisited 1.0 CONFIG REQUIRED)` in the
  consumer. The library is compiled once, in the project's own tree, and a
  project that finds the package compiles nothing of it
  ([The installed package](building.md#the-installed-package)). The
  package states this version and answers a request for it and for an
  older one of the same major version
  ([The version](building.md#the-version)).

## Speed

The comparison with the 1996 code and with other exact implementations is
in the README ([Performance](../README.md#performance)), in
[benchmarking.md](benchmarking.md) and in [comparators.md](comparators.md),
and every timed file of `bench/results` is a measurement of one commit of
`main`, which `python3 tools/check_results.py` names (the test
`bench.results_one_revision`).

## Open at the release

The issues that were open when the release was made and that change what a
user of the library can rely on, each in one sentence; the issue has the
rest. (What Theorem 13 and Corollary 22 of the paper leave is under
[The guarantee](#the-guarantee-and-what-it-rests-on).)

<!-- open-at-release:begin -->
**Exactness and the build**

- #4: the predicates neither check nor repair the floating-point
  environment of the calling thread, so with another rounding mode, or
  with flush-to-zero or denormals-are-zero on, they can return wrong signs
  (a test pins that, nothing fixes it), and the check is the caller's,
  with `shewchuk_fp_environment()`.
- #149: what a consumer that takes the library into its own build can
  still do to it without a message: a file that declares the library's
  functions under a pragma of its own, in front of the sources or in the
  place of the public header (with GCC, and with one pragma of clang's),
  gets the predicates compiled under that pragma, with fused multiply-adds
  in the first filters, for which no wrong sign was found and no proof
  exists; the installed package is out of reach of it.
- #134: with GCC, a library that is compiled for link-time optimization
  (outside the project's CMake files, or by a consumer that brings `-flto`
  to the target behind the project's `-fno-lto`) gets its first filters
  inlined into callers and compiled with the callers' options, fused
  multiply-adds among them; no wrong sign was found through such copies,
  and the bounds of the filters have no derivation for them.
- #65: the sign tests of the corpus alone do not see what clang's
  contraction does to the 1996 code in some configurations (the values
  differ and no sign does), so what catches a contracted build there is
  the recorded value hashes and the check of the object code
  (`differential.library`, `library.no_fma`).

**Targets**

- #135: `shewchuk_fp_environment()` cannot read the environment on s390x,
  32-bit Arm and WebAssembly, where it says `SHEWCHUK_FP_UNKNOWN` and never
  0, also in a thread that has changed nothing.
- #137: what the legs for s390x, 32-bit Arm, WebAssembly and clang-cl do
  not hold: no stack frame is measured there, the stack that a WebAssembly
  program needs for the library is documented from one measurement made by
  hand, clang does not refuse reassociation behind the project's options
  for WebAssembly, and clang-cl has no negative control for contraction or
  reassociation.
- #136: with clang-cl, two headers of `src/` choose their inlining
  attributes as for a compiler they do not know; that is code generation
  only, and the leg reproduces every sign and every recorded value hash.

**Speed**

- #131: at a few placements of the caller's stack a call of `insphere`
  that reaches the integer stage takes considerably longer, and with GCC a
  call of `orient3d` too; the published numbers are measured at a
  placement without that effect.
- #144: on near-degenerate inputs that are too wide for the fast tiers of
  the integer stage (the opt-in `sliver` workloads, no row of the standard
  suite), stages B and Bx of `orient3d` and `incircle` are slower with
  some of the compilers than they were before stage D was removed,
  although their source did not change, and at the widest widths
  `orient3d` gains nothing from the wide tier.
- #120: in one layout of the four sign-returning functions, LLVM 22's
  `shewchuk_orient3d_sign()` takes more cycles than the same instructions
  take in every other layout that was tried; that layout is not the
  library's, and the cause is not known.
- #158: in the layout that the library has, `shewchuk_incircle_sign()`
  takes more cycles per call with the two clangs on the Apple M4, on
  random points and in a caller that sums the signs, than the same
  instructions took before
  stage D of `orient3d`, `incircle` and `insphere` was removed in front of
  them: the four sign-returning functions lie where no alignment was
  chosen for them. It is of the kind of #120, and its cause is not known
  either.
- #69: the library is not the fastest exact implementation on every
  workload; the README's "Performance" and [comparators.md](comparators.md)
  say where another one is.
- #96: the measurements for x86-64 are of GitHub-hosted runners, and some
  of their rows have levels that are not explained (the exact stage of
  `insphere` with GCC, on two runners with the same processor model).
- #121: the time from arguments to result of a single call (the latency
  mode of the benchmark) was measured on the Apple M4 only.
- #132: three rows of `orient2d` take one of two values per process, for a
  reason that is not known, so a comparison of two revisions on them can
  end without a verdict.

**Ideas, not in this release and not promised**: #38 (a first filter that
is inlined from the header), #39 (a batch interface), #40 (one plane or
one circle against many points), #41 (static filters from bounds that the
caller supplies).
<!-- open-at-release:end -->

## What is deliberately not there

[scope.md](scope.md#what-it-is-not) has the list, with the reason for
each: symbolic perturbation, predicates on implicit points, a generator of
filters, evaluation on a GPU, a single source file to copy into another
build, and a `float` interface. And of the package
([building.md](building.md#the-installed-package)): no shared library, no
pkg-config file, and no version macro in the headers.
