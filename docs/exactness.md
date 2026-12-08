# Exactness ledger

What each stage of each predicate claims, what the claim rests on, and where
the argument is written down. The rule of the project: the sign of every
result is exactly the sign of the determinant, and no change may weaken that.

**Current state.** The library (`src/predicates.cpp`) is a port of the four
adaptive predicates of the 1996 `predicates.c`, without stage D of
`orient3d`, `incircle` and `insphere`, and with two additions:

- an exact integer stage (stage I, `src/integer_stage.h`) that is tried
  before the adaptive stages B and C (for `orient2d`: before stage D), and
  that decides, behind stage C of `orient3d`, `incircle` and `insphere`,
  what the 1996 code decides in its stage D;
- an input-domain guard (`src/filter_guard.h`): a floating-point stage is
  used only where no overflow or underflow can have affected it, and the
  integer stage decides every other finite input.

With them **the sign is exact for every finite input**; the 1996 code returns
wrong signs, silently, outside an exponent range. (What the library offers
around the four predicates, and what it does not and why, is in
[scope.md](scope.md).)

- Apart from the rewrites listed under [The filters](#the-filters), which
  cannot change a returned value, the floating-point stages perform the same
  operations in the same order as the 1996 code: built without the integer
  stage in front of them and without the guard, the library returns values
  bit-identical to the pristine file's on every case of the test corpus that
  the pristine file decides in a stage the library has, and with the two
  additions, every value a floating-point stage returns still is (see
  [testing.md](testing.md)). Their claims below are therefore the 1996
  paper's claims, inherited unchanged, with two exceptions that are derived
  in this repository: the claim of stage B of `orient2d`
  ([proofs/stage-b-estimate.md](proofs/stage-b-estimate.md)), and the sign
  that stage D of `orient2d` returns
  ([proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md)), for which
  the paper's own basis, its Theorem 13, does not hold as printed.
- The integer stage is new, and its claim is proved in
  [proofs/integer-stage.md](proofs/integer-stage.md).
- The guard is new, and what it guarantees, together with the routing of
  every finite input, is proved in
  [proofs/input-domain.md](proofs/input-domain.md).

"The paper" is J. R. Shewchuk, *Adaptive Precision Floating-Point Arithmetic
and Fast Robust Geometric Predicates*, Discrete & Computational Geometry
18(3):305-363, 1997 (technical report CMU-CS-96-140R). Theorem and section
numbers are that version's.

## Assumptions

Every claim holds only if all of these do.

| # | Assumption | What enforces or checks it |
|---|---|---|
| 1 | `double` is IEEE 754 binary64, and every `+ - *` is one correctly rounded operation in round-to-nearest, ties-to-even. The rounding mode is never changed by the caller. | `#error` / `static_assert` on the format and on `FLT_EVAL_METHOD`. The rounding mode is the caller's responsibility: the predicates neither check nor set it. A caller can check it with `shewchuk_fp_environment()`, which returns 0 only if the calling thread rounds to nearest ([The check](#the-check-shewchuk_fp_environment); `library.fp_environment_function.*`). What happens under the three directed modes is pinned by `library.fp_environment.round_*`. Required there: the integer stage stays exact, and the 1996 code returns wrong signs on the corpus slice. Printed, not required: the library's own wrong signs, which so far were all decided in stages Bx and D ([The floating-point environment](#the-floating-point-environment)). Fast-Expansion-Sum specifically needs ties-to-even (paper, section 2.4). |
| 2 | Operations are evaluated as written: no contraction into fused multiply-add, no reassociation, no extended precision. | The translation unit is compiled with flags set by the project (`cmake/StrictFloatingPoint.cmake`), plus `#error` on fast-math macros and, for clang, which shows reassociation by no macro, a pragma that it makes an error under reassociation ([building.md](building.md#refused); `library.refuses_fast_math`, `library.refuses_reassociation`). Checked after the build by `library.no_fma` (no fused multiply-add in the object code) and by the value hash. |
| 3 | No intermediate result of a floating-point stage that decides a call overflows or underflows in a way that changes a value. The paper does not analyse overflow or underflow; it states that the four predicates neither overflow nor underflow for inputs whose exponents are in [-142, 201]. | **Enforced at run time**, see [Input domain](#input-domain): the first filter returns only under a guard that proves it, the later stages run only inside a proven exponent domain, and the integer stage decides everything else. |
| 4 | Gradual underflow is on (no flush-to-zero, no denormals-are-zero mode), so that `x - y == 0` only if `x == y`. A difference of coordinates in the subnormal range is then exact. Such a difference can occur in a call that the first filter decides with its guard holding, and the guard's proof relies on it being exact (Lemma D of [proofs/input-domain.md](proofs/input-domain.md)); the stages behind the first filter run only inside the [floating-point domain](#input-domain), where no operation is rounded in the subnormal range, or, for stages B and C of `orient2d`, under the window of its first test. This assumption is also what keeps the first sign tests meaningful at the edge. | The caller's responsibility: the predicates neither check nor set it. A caller can check it with `shewchuk_fp_environment()`, which returns 0 only if neither mode is on, and which reports the flush-to-zero that the start-up code of a program linked with `-ffast-math` enables ([The check](#the-check-shewchuk_fp_environment); `library.fp_environment_function.*`). What happens with flush-to-zero and with denormals-are-zero is pinned by `library.fp_environment.flush_to_zero`, `.denormals_are_zero` and `.flush_to_zero_and_denormals_are_zero`: the integer stage stays exact; `orient2d` returns zero for nonzero determinants of subnormal size; and every predicate can return the opposite nonzero sign, from its first filter with the filter's guard holding, when one subnormal difference is a factor of the term that decides the sign. Six calls of these two kinds are fixed known-wrong cases of the test ([The floating-point environment](#the-floating-point-environment)). |
| 5 | Inputs are finite. | Checked: no stage decides a call with a coordinate that is not finite, and such a call returns a NaN, or `SHEWCHUK_SIGN_NOT_FINITE` from the sign-returning form. The second needs a translation unit whose compiler has not been told that no value is a NaN ([The two return-value contracts](#the-two-return-value-contracts)): the source refuses to compile under `-ffinite-math-only` and its relatives where the compiler shows them (`library.refuses_finite_math`). |

The integer stage needs none of these assumptions: it uses no floating-point
arithmetic. It needs only that a `double` is an IEEE 754 binary64 (checked at
compile time). The guard compares bit patterns and needs no more than that
either. But the floating-point stages decide most calls, so the predicates as
a whole still rest on assumptions 1, 2 and 4; assumptions 3 and 5 are no
longer assumptions about the input.

### The floating-point environment

Assumptions 1 and 4 are about the state of the calling thread at the time of
the call: its rounding mode, and whether results or operands in the subnormal
range are replaced by zero (flush-to-zero, denormals-are-zero). The
predicates neither check that state nor change it. In the default
environment, the one a thread starts in unless start-up code of the program
has changed it, the guarantee holds. Outside it there is no guarantee, and
`library.fp_environment.<mode>` (`tests/test_fp_environment.cpp`) pins what
happens instead, one test per mode, on a slice of the corpus, on four
families of inputs of subnormal size, and on six fixed calls. The library
exports one function with which a caller can find out which of the two it is
in, `shewchuk_fp_environment()`: see [The check](#the-check-shewchuk_fp_environment)
below. A predicate that refuses to run in another environment does not
exist: the predicates do not call that function (issue #4).

Required in every mode, and so no longer only claimed:

- **the integer stage, called alone, returns the exact sign**: it reads the
  bits of the coordinates and computes with integers
  ([proofs/integer-stage.md](proofs/integer-stage.md));
- every call that the integer stage decides inside the library's test-only
  build is exact. (The shipped library returned the value of that build on
  every call of every run so far; the test prints the count and requires
  zero in the default environment only.)

So what a foreign environment can damage is what a floating-point stage
decides. What the test printed when it was added, for its 50,400 calls per
mode (it prints the current numbers on every run), the same on every build
it was run on except for a few calls under directed rounding (thirteen CI
configurations on x86-64, 32-bit x86 and arm64 with GCC, clang, Apple clang
and MSVC, and three compilers on the development machine):

| Mode | Wrong signs of the library on these 50,400 calls | Where |
|---|---|---|
| default | 0 | |
| round toward +infinity, toward -infinity, toward zero | 1,029 to 1,094, all on the corpus slice (18,400 calls) | stages Bx and D, the two that claim exactness, in each of the four predicates: 421 to 483 of the 1,213 calls decided in Bx, 608 to 617 of the 988 decided in D. None in stages A0, A, B, C on these inputs, which is an observation and not a bound: the error bounds assume rounding to nearest |
| flush-to-zero (x86 `MXCSR.FTZ`) | 3,562, all of them zero returned by `orient2d` for a nonzero determinant, on the families of subnormal size (these families hold nothing worse: see below the table) | the first test (A0), 3,532: differences of coordinates that are exact, nonzero and subnormal become zero, the test sees two zero products with a zero factor each and returns 0; stage Bx, 30: the tails of the differences vanish the same way |
| denormals-are-zero (x86 `MXCSR.DAZ`), and both together (x86; arm64 `FPCR.FZ`) | 3,542, of the same kind | the same two places: 3,512 and 30 |

`orient3d`, `incircle` and `insphere` had no wrong sign in the three flush
modes on these inputs: their first filter certified correct signs only, and
every other call went to the integer stage. On x86, flush-to-zero replaces
every result in the subnormal range by zero, exact ones included (measured
by the test, on the processors of the CI runners).

**The table understates the flush modes.** Its inputs are of subnormal size
throughout, and there a vanished difference turns a product into zero. The
worse inputs are those in which one subnormal difference is multiplied by
large ones, so that its term decides the sign, next to a smaller term of
the other sign whose factors are ordinary numbers. Where the subnormal
difference vanishes, the deciding term vanishes with it, and the first
filter certifies what is left: **the opposite nonzero sign**. The filter's
guard holds on such a call. What the guard proves starts from coordinate
differences that are correctly rounded (premise R1 and Lemma D of
[proofs/input-domain.md](proofs/input-domain.md)), and that is what these
modes take away. No coordinate has to be subnormal for it: the difference
of two normal numbers is enough. The four families contain no such input, so the test has them as
fixed cases, one per predicate and a second one for `orient3d`, each with
the exact sign +1:

| Call | Exact determinant | Returned with flush-to-zero |
|---|---|---|
| `orient2d` of (2^-1040, 2^-50), (2^-50, 2^1000), (0, 0) | 2^-40 - 2^-100 | -2^-100 |
| `orient3d` of (2^-1040, 2^-400, 0), (2^-200, 2^500, 0), (0, 0, 2^500), (0, 0, 0) | about 2^-40 | -2^-100 |
| `orient3d` of (2^-1000 + 2^-1040, 2^-400, 0), (2^-200, 2^500, 0), (2^-1000, 0, 2^500), (2^-1000, 0, 0): three of the four points moved by 2^-1000 along the first axis, so that no coordinate is subnormal | about 2^-40 | -2^-100 |
| `incircle` of (2^-1040, 2^-400), (2^-300, 2^399), (0, 2^400), (0, 0) | about 2^158 | -2^100 |
| `insphere` of (2^-1040, 2^-400, 0), (2^-200, 2^450, 0), (0, 0, 2^449), (0, 0, 2^450), (0, 0, 0) | about 2^758 | -2^748 |

(The same values in every flush mode of every build tried: `MXCSR.FTZ`,
`MXCSR.DAZ` and both together on x86-64 with GCC 15.2, clang 21.1 and MSVC
19.52 and on 32-bit x86 with GCC 15.2; `FPCR.FZ` on arm64 with GCC 13.3 and
16, clang 18.1 and 22 and Apple clang 21. The test requires the sign, not
the value.) How often inputs of this kind occur has not been measured: the
test has no family of them.

Two things the test pins so that a change has to be deliberate:

- under each directed rounding mode the 1996 code returns wrong signs on the
  corpus slice (2,423 to 2,592 of 18,400), where it is exact by default, and
  in every mode but the default one it returns other values than by default.
  These are the negative controls: the mode reached the arithmetic;
- `orient2d` of (2^-1074, 0), (0, 2^-1074), (0, 0), whose determinant is
  2^-2148 > 0, returns 0 in the three flush modes and +1 in the others, and
  each of the five calls of the table above returns a negative value in the
  three flush modes and a positive one in the others. The test requires
  exactly that, and for the five that the test-only build decides the call
  in its first filter with the guard holding. A change of the library that
  makes one of these calls exact has to change the test, this section and
  the public header.

**Exception flags and traps.** The predicates may raise the inexact,
overflow, underflow and invalid flags, and the flags a call leaves behind
mean nothing:

- outside the range of the 1996 paper the first filter overflows or
  underflows, and can produce a NaN, before its guard rejects the result and
  the integer stage decides. The sign returned is exact; the flags are
  raised (seen for all four predicates with coordinates of about 2^1022 and
  of about 2^-998, in the Apple clang build);
- inside that range a build may raise overflow or underflow although no
  operation of the source does: a compiler that pairs scalar operations
  into two-lane instructions may fill a lane with a product that the source
  does not contain, and nothing forbids it to. That has happened. Until the
  first filter of `insphere` was written on pairs (issue #89), the arm64
  builds of Apple clang 21 and of LLVM clang 22 raised overflow on every
  `insphere` call with coordinates above about 2^146 and underflow on every
  one below about 2^-146: they computed the last addition of `permanent` in
  a vector register whose second lane held a product of degree 7 in the
  coordinates, where the source has nothing above degree 5, and which
  nothing read. In the two-lane form of the source every lane of every
  operation is an operation of the scalar code, and the builds of the three
  compilers of the development machine raise neither flag on those calls
  (`library.fp_environment.default` prints the counts: 0 of 500 and 0 of 500
  for each predicate, where the Apple clang build of the code before it
  printed 500 of 500 for `insphere` twice). That is an observation of these
  builds, and not a promise: the scalar code of the other predicates, of the
  stages behind the filters and of the scalar form is still paired as the
  compiler sees fit. The returned values are unaffected either way.

So the predicates must not be called with floating-point traps enabled, and
a caller that uses the flags for something else must clear them after a
call. `library.fp_environment.default` prints, per predicate, how many calls
of this kind raise the two flags in the build at hand; it does not fail on
them.

### The check: `shewchuk_fp_environment()`

`int shewchuk_fp_environment(void)` (`shewchuk::fp_environment()` in C++;
`include/shewchuk/predicates.h`, `src/fp_environment.cpp`) tells a caller
whether the calling thread is, at the time of the call, in the environment
of assumptions 1 and 4, with no trap enabled. It returns 0 only if so, and
in every other case, also when it cannot tell, the bitwise OR of:

| Constant | Value | Meaning | What a predicate called now can do |
|---|--:|---|---|
| `SHEWCHUK_FP_ROUNDING_NOT_NEAREST` | 1 | the rounding mode is not round-to-nearest | return a wrong sign (table above) |
| `SHEWCHUK_FP_SUBNORMALS_ARE_ZERO` | 2 | results in the subnormal range are replaced by zero, or subnormal operands are read as zero | return a wrong sign (table above) |
| `SHEWCHUK_FP_TRAPS_ENABLED` | 4 | at least one floating-point exception is set to trap | stop the program: the predicates raise flags on ordinary calls. The signs are not affected |
| `SHEWCHUK_FP_UNKNOWN` | 8 | the function cannot tell: it has no way to read the environment, or all of it, on this target, or the processor is in a mode in which the predicates have not been examined | unknown |

The predicates do not call it, so nothing is added to a predicate call, and
`src/predicates.cpp` and its object code are what they were. The function
only reads: it changes no control bit, raises and clears no exception flag,
has no state, performs no floating-point operation (its object code on arm64
is one read of the register and about 17 integer instructions), and can be
called from any thread, also with traps enabled. That it writes nothing is
tested: `library.fp_environment_function.*` compares the thread's control
and status registers before and after each of the three calls it makes
around an environment, once with every exception flag raised before each
call and once with none raised.

**What is read.**

| Target | Read | Tested |
|---|---|---|
| x86-64 (GCC, clang) | `MXCSR`, with `stmxcsr` in a volatile assembler statement | every Linux leg on x86-64 |
| x86-64 (MSVC) | `MXCSR`, with the intrinsic `_mm_getcsr()` | the three Windows legs |
| 32-bit x86 with SSE2 arithmetic (GCC, clang) | `MXCSR`, as for x86-64 | the two i386 legs |
| arm64 (GCC, clang) | `FPCR`, with `mrs` in a volatile assembler statement | the arm64 legs, Linux and macOS |
| arm64 (MSVC) | `FPCR`, with `_ReadStatusReg()` | **not in CI.** Run by hand on a hosted Windows arm64 runner (MSVC 19.52), where the tests of the function pass; the traps and the bits of FEAT_AFP cannot be set there, and those tests are skipped |
| every other target, among them s390x, 32-bit Arm, WebAssembly, 32-bit x86 with MSVC and Arm64EC | the rounding mode, with `fegetround()`; `SHEWCHUK_FP_UNKNOWN` is always set | on every CI leg, by compiling this code under another name (`library.fp_environment_function.portable`); as the shipped library's function in the legs for s390x, 32-bit Arm and WebAssembly |

On a target of the last row the function never returns 0: it does not answer
"default" for an environment it cannot see. So a caller there is never told
by the library that its thread is in the environment of assumptions 1 and
4, whatever the thread has or has not done. That is the case on three
targets of the CI ([testing.md](testing.md#other-targets)):

- **s390x.** The register is `FPC` (the rounding mode and the trap masks;
  the processor has no flush-to-zero mode). The library does not read it.
- **32-bit Arm.** The register is `FPSCR` (the rounding mode,
  flush-to-zero, the trap enables). The library does not read it, and so
  does not report the flush-to-zero that the start-up code of a program
  linked with `-ffast-math` enables on Linux: it returns
  `SHEWCHUK_FP_UNKNOWN` there, as it does in a thread that has changed
  nothing. Seen in the leg, on the processor of a hosted runner while the
  leg ran its programs there and under the emulator since: results that
  underflow are flushed, and the function says that it cannot tell.
- **WebAssembly.** There is no register, and no other environment: every
  operation rounds to nearest, subnormal numbers are kept, nothing traps.
  The function returns `SHEWCHUK_FP_UNKNOWN` all the same.

The tests that require 0 in a thread that has changed nothing
(`library.api`, `library.api_c`, `library.fp_environment_function.*` for the
shipped library) fail on a target of the last row by construction, which is
what tells a port to a processor that nobody has looked at that the function
cannot answer there. For the three targets above, which have been looked
at, the tests require instead what this section says of the fallback:
`SHEWCHUK_FP_UNKNOWN`, with the rounding bit under a directed rounding mode,
and never 0 (`tests/fp_environment_target.h` is the list; when a register
is added to the library, the tests fail until its target is taken off).

**x86: `MXCSR`, and not the x87 control word.** The library's arithmetic on
doubles is SSE2 arithmetic (a build for x87 arithmetic is refused, assumption
1), and `MXCSR` is the register that governs it: rounding control,
flush-to-zero (`FTZ`), denormals-are-zero (`DAZ`) and the six exception
masks. It is read directly, not through `fegetround()`: glibc's
`fegetround()` returns the rounding mode of the x87 control word only, and a
caller can change `MXCSR` without it (`_mm_setcsr()`,
`_MM_SET_ROUNDING_MODE()`). The x87 control word is not read at all:

- on x86-64 the library's object code contains no x87 instruction (looked
  for in the disassembly of the GCC 15.2 and clang 21.1 builds, for baseline
  x86-64 and for x86-64-v3: none among 48,563 to 73,226 instructions);
- on 32-bit x86 a function that returns a `double` returns it on the x87
  register stack, and that is all the library uses x87 for: the only x87
  instructions in its object code are the load (`fldl`) with which each of
  the four `double`-returning predicates returns its value, and the store
  (`fstpl`) with which a `_sign` function takes the value of the predicate
  it calls (GCC 15.2: 5 and 1; clang 21.1: 10 and 3; no arithmetic, no
  conversion, nothing that touches the control word). A load and a store of
  a value that is a double already are not rounded, whatever the x87
  rounding and precision controls say, so those controls change nothing the
  library computes. An unmasked x87 exception could trap on such a load only
  for a signalling NaN or a subnormal number. That the predicates return
  neither is an argument from the code and not a test: a NaN they return is
  the result of an operation, hence quiet, and the value of a floating-point
  stage is returned only inside the floating-point domain or under a guard
  of the first filter, where a nonzero determinant is no smaller than about
  2^-914.

**arm64: which bits of `FPCR`.** `src/fp_environment_bits.h` decodes both
registers by one rule: every bit is one the file names, or it sets
`SHEWCHUK_FP_UNKNOWN`. A control bit of a later processor is therefore never
read as "default".

| Bits of `FPCR` | Reported as | Why |
|---|---|---|
| `RMode` (22, 23) not 00 | rounding not nearest | |
| `FZ` (24) | subnormals are zero | flushes results, and operands unless `AH` is set |
| `FIZ` (0), FEAT_AFP | subnormals are zero | a subnormal operand is read as zero whatever `FZ` says: what `MXCSR.DAZ` is on x86. Seen on an Apple M4: with `FIZ` alone the processor behaves as the denormals-are-zero mode of x86 |
| `IOE`, `DZE`, `OFE`, `UFE`, `IXE` (8 to 12), `IDE` (15) | traps enabled | on a processor without trapped exceptions these bits cannot be set |
| `AH` (1), `NEP` (2), FEAT_AFP | unknown | the alternate handling that makes arm64 arithmetic resemble x86's. `AH` changes which NaN an invalid operation returns, when underflow is detected, what `FZ` does, and what `FMAX`, `FMIN` and a few other instructions return; `NEP` makes a scalar instruction keep the upper lanes of an operand in its destination, where compiled code expects zeros. Neither changes the result of `+`, `-` or `*` on doubles that are not NaN, but the library was not compiled for a thread that has them set, and no CI runner has FEAT_AFP |
| `DN` (25), `AHP` (26), `FZ16` (19), `EBF` (13), `Len`, `Stride` | nothing | which NaN is returned; half precision; BFloat16; no function in AArch64 state |
| every other bit | unknown | reserved today |

Two observations about `AH` and `NEP`, which the function does not go by.
The floating-point instructions in the object code of `src/predicates.cpp`
in the three arm64 builds of the development machine (Apple clang 21, LLVM
clang 22, GCC 16) are additions, subtractions, multiplications, negations,
absolute values, comparisons and moves (`fadd`, `faddp`, `fsub`, `fabd`,
`fmul`, `fnmul`, `fneg`, `fabs`, `fcmp`, `fcmpe`, `fccmp`, `fcmeq`, `fcsel`,
`fmov`): none of `FMAX`, `FMIN` or the reciprocal estimates, whose results
`AH` changes for operands that are not NaN. And with either
bit or both set for the whole process on an Apple M4, the Apple clang 21
build returned the recorded value hash on the 920,000 cases of the quick
corpus (`differential.library`) and passed `library.input_domain`. That is
one build on one processor.

**The read is not folded, and not answered from an earlier one.** A compiler
that is not told otherwise assumes the default environment and computes
what it can at compile time. A "read" by way of arithmetic (is 1 + 2^-60
still 1?) is therefore folded to "default" before the program runs. And a
read that the optimizer takes for a function of nothing, or of nothing that
changed, is answered with the value of an earlier one across the caller's
change of mode, once link-time optimization lets it see the function next
to its caller. So with GCC and clang the register is read by a *volatile*
assembler statement (`stmxcsr`, `mrs`), with MSVC, which has no assembler
statements for these targets, by an intrinsic (`_mm_getcsr()`,
`_ReadStatusReg()`), and the fallback asks `fegetround()` through a
volatile pointer, so that the compiler does not know what is called.
`library.fp_environment_function.lto_fast_math_caller` and
`.lto_fast_math_caller_portable` test it in a caller compiled with
`-O3 -ffast-math` and link-time optimization, into which GCC 16, LLVM clang
22 and Apple clang 21 inline the function on arm64 (three reads of `FPCR`
in the caller's disassembly, one before, one inside and one after the
change of mode). Each of these precautions was arrived at by seeing the
function give a stale answer without it, and each is held in place by those
two tests and by nothing else:

- without the word `volatile` in the assembler statement, each of the three
  compilers leaves one read in the caller where there were three, and the
  function returns inside the mode what it returned before it (arm64);
- with the intrinsic `_mm_getcsr()` in place of the assembler statement,
  clang 21 on x86-64 gave stale answers in programs built with a sanitizer.
  With `-fsanitize=thread` the caller got the first answer three times
  although its object code executes `stmxcsr` three times; with
  `-fsanitize=address,undefined` two of its three calls of the function
  were removed, and in the test's `main()` the function did not return 0
  after flush-to-zero had been switched off. Without
  a sanitizer the same compiler keeps all three reads and returns the right
  values. What makes the difference inside the compiler was not
  established. The first version of this function used the intrinsic, and
  the two sanitizer legs of the CI are what found it;
- with a direct call of `fegetround()`, GCC 16 uses the value of the call
  before the change again for the call inside it, when the change is made
  by an instruction and nothing is stored in between: GCC takes
  `fegetround()` for a function whose value depends on memory only. (The
  two clangs keep every call.)

In all three cases every other test still passes: where the function is
called in the library as it is shipped, without link-time optimization, the
optimizer never sees the function next to its caller. For MSVC the
intrinsics are all there is; the tests pass there, with whole-program
optimization as well, and nothing more is known.

**What the function cannot know.**

- Anything but the present state of the calling thread. Code that runs after
  the check can change the environment: a library call, a signal handler,
  the start-up code of a module loaded later. Every thread has its own
  environment, and what a new thread starts with is the platform's choice.
- How the library was built. A 0 says nothing about assumption 2: a library
  compiled with contraction or fast-math returns wrong signs in the default
  environment ([building.md](building.md)).
- Whether a trap that is enabled would fire on a given call.

**Start-up code of fast-math programs.** A program linked with `-ffast-math`
by GCC or clang on Linux starts with flush-to-zero enabled for the whole
process (`crtfastmath.o`; seen on the hosted runners for x86-64, 32-bit x86
and arm64). That is how a caller gets into a foreign environment without
having asked for one, and the function reports it:
`library.fp_environment_function.fast_math_start_up` links such a program,
asks before anything else has run, and requires both that the processor
flushes and that the function said so.

Tested by `library.fp_environment_function.*`, with a negative control
([testing.md](testing.md#the-function-that-reports-the-environment)).

### Callers' flags and link-time optimization

Assumption 2 is about the translation unit of the predicates,
`src/predicates.cpp`, only. Code that calls
the library may be compiled with any flags of its own, including `-Ofast` /
`-ffast-math`, and the whole program may be link-time optimized (`-flto`,
`CMAKE_INTERPROCEDURAL_OPTIMIZATION`, MSVC `/GL`), with those flags on the
link line. With clang and MSVC this rests on how the compilers record
floating-point semantics. With GCC it rests on the project's build, which
keeps the library out of link-time optimization:

- GCC stores the optimization options of each function in its link-time
  representation and compiles each function with its own. That covers a
  function of the library for as long as it stays a function. A copy that
  GCC inlines into a function of another translation unit is compiled as a
  part of that function, with that function's options, and GCC does inline
  the predicates: into the plainest function of a program compiled with
  `-O3`, where the copy is then contracted ("The value-returning functions
  in a caller's function", below). So with GCC the project's build never
  compiles the library for link-time optimization: `-fno-lto` stands behind
  the options of the build on its command line (`src/CMakeLists.txt`; which
  options of a consumer can still come behind it is under "The remedy",
  below), the object holds machine code and nothing a link can inline from,
  and every caller calls.
- clang records the permission to contract or reassociate on each
  floating-point instruction, so library code that is inlined into a
  fast-math caller keeps its strict semantics.
- MSVC with `/GL` inlined a predicate only into a function compiled under
  the library's own floating-point model, where the copy has the library's
  arithmetic; under another model (`/fp:fast`, or `/fp:precise` with
  `/fp:contract`) every shape of caller that was tried called
  (`[[msvc::flatten]]` and `[[msvc::forceinline_calls]]` among them; MSVC
  19.52).

"Of its own": a flag that a consuming project also puts on the command
line of `src/predicates.cpp`, in `CMAKE_CXX_FLAGS`, is a flag of the
library's build. The project's options stand behind it and undo the
fast-math family and contraction there, also where the flag asks clang's
compiler proper to contract (`-Xclang -ffp-contract=fast`) and where the
consumer has given one of the project's own options before its opposite,
which made CMake drop the project's. One kind of flag is no option, and
the project's options do nothing about it: a flag that includes a file in
front of the source (`-include`, `/FI`), whose pragmas set the state the
source is compiled in. The sources put that state back themselves, or
refuse it (`src/pragma_state.h`, issue #125): contraction, an
optimization pragma, a rounding direction for constants, and with a clang
the value-safe model itself (no reassociation, no arithmetic that may
ignore the sign of a zero, a NaN or an infinity). They do so again
behind every file that is not the library's own, because such a file can
be the consumer's as well: a directory that a consumer gives every target
is searched in front of the system's, and a `float.h` or a `math.h` of it
is read where the sources ask for the standard library's, with whatever
pragma it leaves in force (a wrong sign with GCC and with clang for
x86-64, found by the review of that work; and wrong signs with a clang
under `#pragma float_control(precise, off)` in such a header, found by a
second review: the guard of `src/predicates.cpp`, which refuses that
pragma in a file that a flag includes, is read in front of every header,
and the lines that put state back had none for it). And behind the
library's own public header, which the sources find on the include path
as they find a header of the standard library, so that a
`shewchuk/predicates.h` of a consumer's directory is read in its place
(wrong signs with GCC and with a clang under a pragma that such a file
leaves behind the library's header, found by a third review: nothing
read the state again behind that include). What a file in front
does with macros and declarations is not defended against, nor is what a
pragma does that is not about how arithmetic is compiled
([building.md](building.md#pragma-state-from-a-forced-include)).

Observed on arm64 with GCC 16, LLVM 22 and Apple clang (thin and full LTO),
in the caller of the test named below: clang inlines `shewchuk_orient2d`
into the fast-math caller, and the linked executable has no fused
multiply-add in any code that came from the library. With GCC that is so
because the library is not compiled for link-time optimization. Until issue
#126 it was. GCC called the library from the first function of that caller,
and this page said of GCC that it keeps every library function out of line
and that no code that came from the library has a fused multiply-add:
neither was true of other functions and other callers (below).

**That is true of the arithmetic and was not true of a comparison with a
NaN.** What clang records per instruction is the permission to contract and
to reassociate. That no value is a NaN it also records per function and per
declaration: in a translation unit compiled with `-ffast-math`, Apple clang
21 and LLVM 22 declare every function that returns a double as never
returning a NaN or an infinity (`declare nofpclass(nan inf) double
@shewchuk_orient3d(...)`, read in the LLVM IR of `tests/lto_caller.cpp`),
the library's four among them. The value-returning functions return a NaN
for a coordinate that is not finite, and the sign-returning ones test for
it. With link-time optimization (`-flto=thin`), Apple clang 21 inlined
`shewchuk_orient3d_sign()`, `shewchuk_incircle_sign()` and
`shewchuk_insphere_sign()` of `main` into a caller compiled with
`-O3 -ffast-math`, and in that copy the comparison that tells a NaN was
gone (`fcmp d0, #0.0; csel w9, w9, wzr, mi; csel w0, w8, w9, gt`: a NaN
gives 0). Through such a caller **42,813 of 57,500 calls with a NaN or
infinite coordinate returned 0, "degenerate", and not
`SHEWCHUK_SIGN_NOT_FINITE`**: every call of the three functions that were
inlined, and none of `shewchuk_orient2d_sign()`, which was not. The signs
for finite coordinates were exact in the same program (920,000 cases).
LLVM 22 inlined the same three functions and kept the comparison. (GCC 16
answered right through that caller, and wrong through a caller of another
shape: below.) That was the conversion as a chain of comparisons, which it
was until issue #107.

**With the conversion as it is now, the same build goes wrong in another
place.** With the four functions inlinable, Apple clang 21 inlines the same
three into such a caller. The int that the copy computes is right, also for
a NaN: it is made by the five instructions of the library's own function
(`fcmp d0, #0.0; csetm w8, mi; mov w9, #0x2; csinc w9, w9, wzr, le;
csel w0, w9, w8, hi`), and a caller that only hands the int on, to code
that is compiled without such flags, loses nothing: 0 of 57,500 such calls
returned a wrong int. What is lost is the caller's own question. Under its
declaration of the predicate a value that is not `<= 0` is positive, so the
conversion can give -1, 0 and +1 and nothing else, and
`shewchuk_orient3d_sign(...) == SHEWCHUK_SIGN_NOT_FINITE` is false at
compile time: a function of the caller that returns that comparison was
compiled to a call of `shewchuk_orient3d()` followed by `mov w0, #0x0`. For
**42,813 of 57,500 calls with a NaN or infinite coordinate the caller was
told that the int is not `SHEWCHUK_SIGN_NOT_FINITE`**: again every call of
the three functions that were inlined, and none of
`shewchuk_orient2d_sign()`. Found in the review of pull request #114, which
had called the attribute a precaution, and reproduced with a caller of a
few lines. What it takes with clang:

- clang 21 and `-flto=thin`: Apple clang 21 on arm64 macOS, and clang
  21.1.8 on x86-64 Linux, where the same test counted the same 42,813 calls
  (the hosted run of the mutant `sign.inlinable`,
  [mutation.md](mutation.md); the object code of that build was not read).
  With full `-flto` Apple clang 21 kept the comparison. LLVM 22 with
  `-flto=thin` inlined the three functions as well and kept it
  (`fcmp d0, d0; cset w0, vs`); LLVM 22 with full `-flto` gave the right
  answers too;
- a caller compiled with `-ffast-math` (at `-O1`, `-O2`, `-O3` or `-Os`),
  with `-Ofast`, or with `-O3` and `-ffinite-math-only` or
  `-fno-honor-nans` alone. With `-O3 -fno-honor-infinities` alone, and with
  `-O3` and none of them, the comparison stayed;
- a caller's file that also uses the value-returning function of the same
  predicate somewhere: the declaration that says "no NaN" is written for a
  function the file uses, and in a file that calls only the sign-returning
  functions the comparison stayed;
- the comparison in a function that calls one predicate, through the C
  interface or through the C++ wrappers alike. In one function with a
  `switch` over the four predicates the same compiler kept all four
  comparisons.

**The first of the two losses was found a second time**, with other
programs, by the work on the build options that the source refuses
(issue #119), on the `main` of that day; both programs were run again on
the library before issue #107 and on the library as it is. A caller of a few
lines that calls `shewchuk_orient3d_sign()` with one NaN coordinate in each
of the twelve positions (the NaN copied into the array as bytes) and
`shewchuk_orient3d()` once with finite coordinates, compiled with `-O3` and
`-fno-honor-nans`, `-ffinite-math-only` or `-ffast-math`, the library with
the same flag in front of the project's options, all with `-flto=thin`:
with Apple clang 21, 0 of the 12 calls returned `SHEWCHUK_SIGN_NOT_FINITE`
before (the first returned 0), and 12 of 12 do now. So do 12 of 12 in
every other build of that program that was made of the library as it is:
Apple clang 21 with `-ffast-math` and full `-flto`, with `-ffast-math` and
no link-time optimization, and with none of the flags and `-flto=thin`;
LLVM 22 with each of the three flags and `-flto=thin`, and with
`-ffast-math` and `-flto`; GCC 16 with `-flto` and `-ffinite-math-only`,
and with `-flto` and `-ffast-math`. A consumer project that takes the
library with `add_subdirectory()`, has `-ffast-math` in `CMAKE_C_FLAGS` and
`CMAKE_CXX_FLAGS` and `CMAKE_INTERPROCEDURAL_OPTIMIZATION` on, and calls
both forms of the four predicates, 164 times with a NaN or an infinite
coordinate: with Apple clang 21, 24 of the 164 calls of the sign-returning
form returned `SHEWCHUK_SIGN_NOT_FINITE` before, and 164 of 164 do now,
with Apple clang 21, LLVM 22 and GCC 16.

**GCC goes wrong in another shape of caller.** GCC compiles a function with
one set of floating-point options. A copy of a library function that it
inlines into a function of the caller is a part of that function, and which
options the copy is compiled with depends on what else the function does.
Found in a later review of the same pull request, whose documents had said
that GCC keeps the comparison. What it takes with GCC is the third row of
this table, measured with GCC 16.2 on arm64 macOS and `-flto`, the four
functions inlinable and the conversion as it is. (The library of `main`,
whose conversion is the chain, was tried with `-O3 -ffast-math` and with
`-O3`, and answered as the table says.) The caller's function asks whether
the int is `SHEWCHUK_SIGN_NOT_FINITE`, or hands the int on:

| the caller's function | the caller's flags | what GCC makes of the call | for a NaN or infinite coordinate |
|---|---|---|---|
| computes with no double of its own | `-ffast-math` at `-O1`, `-O2`, `-O3` or `-Os`; `-Ofast`; `-O3 -ffinite-math-only`; `-O3` | a copy at `-O2` and `-O3`, a call at `-O1` and `-Os` | right |
| counts its calls in a double | the same | a call | right |
| counts its calls in a double and is marked `__attribute__((flatten))` | `-ffast-math` at `-O1`, `-O2`, `-O3` or `-Os`; `-Ofast`; `-O3 -ffinite-math-only` | a copy, compiled under the caller's promise that no value is a NaN | **wrong for each of the four predicates: the question is answered "no", and the int that is handed on is not `SHEWCHUK_SIGN_NOT_FINITE`**. 300 of 300 calls per predicate, and 57,500 of 57,500 calls of the test below |
| the same | `-O3` | a copy | right |
| is marked `flatten` and computes with no double of its own | all of the above | a copy | right |

Whether a copy is contracted is the caller's option in every row. A copy
can have the first filter of its predicate in it: those of `orient3d` and
`incircle` at `-O3`, and in a function marked `flatten` also the one of
`insphere`, at `-O2`, `-O3` and `-Os`. That filter then has 4, 7 and 12 or
13 fused multiply-adds, which no code of the shipped library has
(`library.no_fma`). GCC contracts by default, so this takes no fast-math
flag: a caller at plain `-O3` has them, and one compiled with
`-ffp-contract=off` has none. With the attribute each of these shapes
calls the four functions (GCC does not inline a function marked noinline,
also not into one marked `flatten`; tried with `-O3 -ffast-math` and with
`-O3`), no fused multiply-add is in the caller's functions, and every
answer is right. (The table is what GCC makes of a library that is compiled
for link-time optimization. With GCC the project's build no longer compiles
it so, and no row of the table can occur in a program that links the
library as the project builds it; the table is why the attribute is in the
source all the same.)

So the four sign-returning functions are marked `SHEWCHUK_NOINLINE` in
`src/predicates.cpp`, and with the conversion of today the attribute is
needed as much as it was with the chain. No compiler measured here inlines
them by its own choice, and GCC not into a function marked `flatten`
either: the comparisons are compiled where they stand, in the predicates'
translation unit, as [the contract](#the-two-return-value-contracts)
assumes, and a caller compares an int that a call returned. One way into a
caller is left. clang with full `-flto` inlines a function marked noinline
into a function of the caller that is marked `flatten` (Apple clang 21 and
LLVM 22; with `-flto=thin` the call stays), and with it the first filter
of the predicate. In the programs tried, callers compiled with `-O3
-ffast-math`, every such copy answered right for a NaN and an infinite
coordinate and had no fused multiply-add; nothing but those programs says
that it always does. A caller compiled
with `-ffast-math` that calls the **value-returning** functions with
coordinates that are not finite, in a link-time-optimized program, has
promised its compiler that the NaN it gets back cannot exist: there the
library can keep nothing.

Tested by `library.lto_fast_math_caller`, with a negative control
(see [testing.md](testing.md)): the corpus through both forms of the
interface, 57,500 calls of the sign-returning form with a NaN or an
infinite coordinate, and for every one of these calls the answers of two
functions of the caller per predicate that compare the int with
`SHEWCHUK_SIGN_NOT_FINITE` in the file compiled with `-ffast-math`: one
that does nothing else, and one that counts its calls in a double and is
marked `flatten`. Without the attribute the first of the two fails with
the two clang 21 above (the 42,813 calls), and with clang 21.1.8 on Linux
no other test of the quick tier fails; the second failed with GCC 16 on
arm64 macOS (the 57,500 calls) for as long as the library of that test was
compiled for link-time optimization with GCC. With LLVM 22, and with GCC
15.2 on x86-64 Linux, which is the GCC of the CI's x86 legs, the test
passed without the attribute (for GCC 15.2: a hosted run of the mutant
`sign.inlinable`, [mutation.md](mutation.md)). Since issue #126 the library
of the test is given the option of the shipped one, GCC's `-fno-lto` behind
its other options, so with GCC there is nothing to inline from and the test
cannot tell the source with the attribute from the source without it. So
the test holds the attribute on the legs of the CI whose compiler is a
clang 21, and nothing holds
it elsewhere. What is not covered: options that change code
generation for the whole link regardless of how each translation unit was
compiled (for example passing `-fp-contract=fast` to the LLVM back end
through the linker), and compiling `src/predicates.cpp` outside the project's
build system without the flags of `cmake/StrictFloatingPoint.cmake`. A
program linked with `-ffast-math` may also start with flush-to-zero enabled
(GCC links `crtfastmath.o` on some targets), which is assumption 4, and
which [`shewchuk_fp_environment()`](#the-check-shewchuk_fp_environment)
reports.

**The value-returning functions in a caller's function (issue #126).**
Until that issue the library could be compiled for link-time optimization
with GCC, and a link then inlined the predicates into the program's own
functions, where GCC compiles the copy with the options of the function it
is in. GCC's own option for contraction is `-ffp-contract=fast`, so this
took no unusual flag and no unusual caller. Measured by
`tools/lto_caller_scan.py` (`tests/lto_callers/`) with the library compiled
for link-time optimization with the project's flags, as a consumer with
`CMAKE_INTERPROCEDURAL_OPTIMIZATION` got it, and a program that calls each
value-returning predicate from one function: GCC 13.3, 14.2 and 15.2 for
x86-64 and GCC 13.3 for arm64 on hosted Linux runners, GCC 16.2 on arm64
macOS; 500,000 inputs per predicate and row (uniform, nearly degenerate, at
the threshold of the filter, exactly degenerate, rescaled), compared bit
for bit with the same source built without link-time optimization:

| the caller's flags | the caller's function | what GCC makes of the call |
|---|---|---|
| `-O3` | every shape that was tried: the plainest function there is, one that counts its calls in a double, and either of them marked `flatten`; with `-flto`, with each `-flto-partition`, with `-fwhole-program` | **a copy of each predicate.** `orient2d` with no fused operation and the library's values; `orient3d` with 4 fused multiply-adds, `incircle` with 7, `insphere` with 12 two-lane ones, and another double than the library's for 119,184 to 119,358 (`orient3d`), 166,267 to 167,573 (`incircle`) and 81,979 to 82,195 (`insphere`) of the 500,000 |
| `-O2` | marked `flatten` | the same copies |
| `-O2` | not marked | calls; GCC 13.3 to 15.2 copy `orient2d`, which has no fused operation |
| `-Os` | any | GCC for x86-64: calls. GCC for arm64 (13.3, 16.2): as at `-O2` |
| `-O3 -ffast-math` | marked `flatten` | GCC for arm64 (13.3 and 16.2): the copies, `insphere` with 13 fused operations and another double for 98,360 of the 500,000. GCC for x86-64: calls |
| `-O3 -ffast-math` | not marked | calls |
| `-O3 -ffp-contract=off` | any | copies with no fused operation, and the library's values |

(Every row with each of the five compilers. With the caller's flags also in
front of the project's on the library's command line, as in a consumer
project that has them in `CMAKE_CXX_FLAGS`, every row of the four hosted
compilers was the same.) In those rows the library's object stands on the
link line, as it does where a build links the objects of an OBJECT library.
A consumer of the project's CMake files gets a static library. With the
library as a member of one, made with `gcc-ar`, the four GCCs on Linux made
the same copies with the same counts, in the rows that were run that way
(the plainest function and the one marked `flatten`): a consumer with
`CMAKE_INTERPROCEDURAL_OPTIMIZATION` had them. GCC 16.2 on macOS did not:
its link has no plugin through which to read the members of an archive,
every such row was a call, and a consumer project with
`CMAKE_INTERPROCEDURAL_OPTIMIZATION`, built by hand against `main`, got
calls and the library's values. There the copies needed the library's
object on the link line. No double had another sign than the library's, and each
of the 12,500 calls per predicate and row with a NaN or an infinite
coordinate returned a NaN. So the first statement of this section, that the
code calling the library may be compiled with any flags, was not true of
the values the library returns, for a caller with no flag at all.

The rows are of a program that calls each predicate from a function of its
own, and what GCC copies depends on the caller beyond what the table has.
Into one function that switches over the four predicates, GCC 16.2 at `-O3`
copied `orient2d` alone, which has no fused operation, and called the other
three: every double was the library's (200,000 uniform inputs per
predicate). The same function marked `flatten` got all four, with the 23
fused multiply-adds (4, 7 and 12) of the first row, and returned on those
inputs what four functions with one predicate each return: other doubles
than the library's for `orient3d`, `incircle` and `insphere`.
(Found by the second review of the pull request, in whose callers of this
kind the copies with other values came in the `flatten` shapes only, and
reproduced with another caller.) So the table says what a link can do to a
caller, not what it does to every program. What GCC makes of a program that
calls a predicate from many places was not measured.

*Which operations a copy fuses* (GCC 16.2 for arm64, the callers of the
scan compiled with `-O3`; read in the last tree dump of the link-time unit,
`-fdump-tree-optimized`, where a fused operation is written `.FMA`, and in
the assembly beside it, and counted in the object code). The differences of
coordinates and the products of two differences are the library's in every
copy that was read: each such product is used by the estimate and by the
bound, and no product with two uses was fused. Where the source adds three
products, the copy has two of them fused into the two additions and one
rounded, and which one is rounded differs from sum to sum. In the order of
the source:

- `orient3d`: the estimate is `fma(cdz, m3, fma(adz, m1, fl(bdz * m2)))`,
  with `m1`, `m2`, `m3` the three 2x2 minors: the first and the third
  product of a z difference with a minor are fused and the second is the
  rounded one. The bound has the same form (2 + 2);
- `incircle`: each lifted coordinate is `fma(x, x, fl(y * y))`, the first
  square fused; the estimate is
  `fma(clift, m3, fma(alift, m1, fl(blift * m2)))`, the first and the third
  product with a lift fused, and the bound has the same form (3 + 2 + 2);
- `insphere`, whose first filter computes on pairs: each lift is
  `fma(z, z, fma(x, x, fl(y * y)))`, the first and the third square fused.
  Of the two pairs of 3x3 minors, the pair `(abc, bcd)` has its first
  product rounded and the second and the third fused, and the pair
  `(cda, dab)` its second rounded and the first and the third fused. Each
  of the two sums of the bound has its first and its third product fused
  (4 + 4 + 4 two-lane operations). The four products of a lift with a
  minor, the four of a lift with a sum of the bound, and the last three
  additions of the estimate and of the bound are as the source has them.

So the earlier text of this page, which named the second and the third
product in every place, was wrong in which product stays rounded (found by
the review of the pull request of issue #126); the counts were right. The
arrangement was the same in the four shapes of caller of the scan at `-O3`
(the statements of the copies compared; a caller that counts its calls has
the count beside them), and in a function marked `flatten` at `-O2` and at
`-Os`. It is what one compiler made of these callers, and nothing fixes it:
a derivation for a fused filter would have to hold for every choice of the
rounded product.

With `-ffast-math` on the caller (a function marked `flatten`) the copy of
`insphere` differs from that in three places. The pair `(abc, bcd)` is
added in another order, the third product, rounded, first, then the second
and the first, both fused (the source adds the first and the second, then
the third). The last three operations of the estimate are
`((a - b) + c) - d` where the source has `(a - b) + (c - d)`. And the four
terms of the bound are added as `(d + b) + (a + c)` where the source has
`((a + b) + c) + d`, with the products of `d` and of `a` fused into the
first of those additions: one two-lane operation more, 13. In the callers
of the scan the copies of `orient3d` and `incircle` were those of `-O3`
under these flags too (the same statements). The arrangement also depends
on the function the copy is in: in the callers of the search below (four
pointers as arguments, a count of the calls in a double) the estimates of
`orient3d` and `incircle` were other doubles on the same inputs.

*What no proof covers.* The bound of a first filter is the 1996 bound for
the operations as they are written, each rounded once ([Stages](#stages));
it has not been derived for a filter in which some products are not
rounded. To first order a fused operation takes a rounding away and adds
none: the count of rounded operations on a monomial
([How much of each bound the filters need](#how-much-of-each-bound-the-filters-need))
stays 7 for `orient3d`, 10 for `incircle` and 15 for `insphere`. With the
order of the last additions changed under `-ffast-math` it is 16 for
`insphere`, the leading factor of its constant, and what the second-order
term of the constant then has to cover was not derived. The guard of the
filter is proved for sums of doubles and for rounded products
([proofs/input-domain.md](proofs/input-domain.md), Lemmas D, P and S, and
Theorem 1 on them): the product inside a fused multiply-add is not a
double, and the step that makes a sum "controlled" when one addend was
rounded in the subnormal range does not apply to it.

*What was searched.* For an input on which a copy returns another sign
than the exact one, with GCC 16.2 on arm64 macOS and the library source of
`main` at 8039e11 (the first filters are the same text today), through
functions marked `flatten` of a caller compiled with `-O3` and of one
compiled with `-O3 -ffast-math` that counts its calls in a double; about 90
minutes of machine time:

- *Signs through the copies*, with the exact oracle: the test programs of
  the suite, linked with those callers in place of the library. The quick
  corpus (920,000 cases) and the deep corpus (18,400,000) per caller
  (`differential`): **no wrong sign**; 1,710,971 and 2,006,007 of the
  18,400,000 values are not the ones the library's contract fixes. The
  sweeps of `library.input_domain` over the whole exponent range (158,585
  calls per caller): no wrong sign.
- *The claim of each filter at every evaluation*, with the exact
  determinant ([Stages](#stages); `library.filter_soundness`, linked with
  the test-only build of the library inlined into such callers, so that the
  hooks record what the copy computes; the copies with hooks and the copies
  without returned the same double on all 920,000 cases of the quick
  corpus, for both callers): the quick corpus and its rescaled slice for
  both callers, and the deep corpus for the caller at `-O3` (4,500,000 to
  4,700,000 evaluations per filter): **no violation**.
- *Inputs constructed for the bounds*: the search that made
  `tests/filter_extremes.h` ([testing.md](testing.md#the-filters-and-their-error-bounds)),
  run with its recorded command lines against the copies. 24 runs,
  3.9 billion evaluations of a filter, 140 million of them with the exact
  determinant; **no evaluation violated the claim.** The largest shares of a
  bound that it reached, next to those known for the library's own filters:

  | filter | kind of input | the library | the copy at `-O3` | the copy at `-O3 -ffast-math` |
  |---|---|--:|--:|--:|
  | `orient3d` | needs | 0.99999 | 0.999992 | 0.9999992 |
  | | not certified | 0.92857 | 0.857142 | 0.857142 |
  | | **wrong sign** | 0.714 | **0.785711** | **0.856882** |
  | `incircle` | needs | 0.9972 | 0.8916 | 0.9065 |
  | | not certified | 0.698 | 0.688 | 0.680 |
  | | wrong sign | 0.599 | 0.614 | 0.595 |
  | `insphere` | needs | 0.932 | 0.868 | 0.835 |
  | | not certified | 0.597 | 0.534 | 0.475 |
  | | wrong sign | 0.431 | 0.446 | 0.452 |

  "Wrong sign" is an estimate that has the sign the determinant does not
  have, as a share of its bound: beyond 1 the filter would return it. By
  this measure the copies come nearer to a wrong sign than the library's
  own filters do: for `orient3d` 0.786 of the bound, and with `-ffast-math`
  0.857, against 0.714; for `insphere` 0.446 and 0.452 against 0.431; for
  `incircle` 0.614 at `-O3` against 0.599. None reaches 1.

So no input with a wrong sign was found, and none with a lost NaN. That is
what a search reached in the time it had, and no proof: the shares are
lower limits, as they are for the library's own filters.

*The remedy.* With GCC the project's build never compiles the library for
link-time optimization: `src/CMakeLists.txt` gives the library `-fno-lto`
(the INTERFACE library `shewchuk_kept_out_of_callers`), and CMake puts it
behind a consumer's `-flto` in `CMAKE_CXX_FLAGS`, behind what
`CMAKE_INTERPROCEDURAL_OPTIMIZATION` or the target's property of that name
adds, and behind an option that a consumer gives the target itself
(`target_compile_options(shewchuk_predicates PRIVATE -flto)`). The object
then holds machine code and nothing a link can inline from, in every row of
the table above, and with it every row is a call and returns the library's
values (the same scan: "as the project builds it", which there means
compiled by the scan with the option that it reads in
`src/CMakeLists.txt`). Like the floating-point flags it is a property of
the project's build: a build that compiles `src/predicates.cpp` some other
way does not have it, and the source cannot tell.

It does not stand behind everything. An `-flto` that a consumer brings to
the target through an INTERFACE library of its own, linked to
`shewchuk_predicates` after `add_subdirectory()`, or as a `COMPILE_OPTIONS`
or `COMPILE_FLAGS` property of the source file, comes behind it
(`... -fno-lto -flto`, read on the command lines that CMake 4.0 writes for
GCC 16.2), and the library is compiled for link-time optimization again,
without a message
([building.md](building.md#unsupported-and-nothing-detects-it) lists such
a build among those that nothing detects). An option in those places
stands behind the strict floating-point flags as well:
that is the class of
[Options behind the project's own](building.md#options-behind-the-projects-own)
and of issue #125. The source refuses some floating-point options there;
an `-flto` there it cannot see.

That the target a consumer links gets the option is tested where it
matters: `library.consumer_lto` builds a consumer project that takes the
library with `add_subdirectory()` and asks for link-time optimization, once
with `CMAKE_INTERPROCEDURAL_OPTIMIZATION`, once with `-flto` in the
flags and once with `add_compile_options(-fno-lto)` followed by
`add_compile_options(-flto)` (the project's own option, given by the
consumer first, which made CMake drop the project's as a repetition until
issue #125), and requires that no object of `shewchuk_predicates` holds GCC's
link-time representation and that the consumer's own object does. (Until
the review of the pull request of this issue nothing asked the shipped
target: with the line that links it to the INTERFACE library deleted, every
test passed, because the test below gives the option to a library of its
own and the unit test of the scan reads the other line.)

It is not the attribute that keeps the sign-returning functions out of
their callers, because for the value-returning functions both forms of the
attribute change a build that has no link-time optimization. Measured with
GCC 16.2 on the M4 ([the acceptance rule](benchmarking.md#the-acceptance-rule),
12 rounds each; cycles per call on `uniform` input; the tables are in the
pull request of the issue):

| | the object of a build without link-time optimization | what it costs there |
|---|---|---|
| noinline on the four value-returning functions | at `-O0` and `-O2` byte for byte the one of `main`; at `-O3` the four sign-returning functions, into which GCC had inlined the predicates, are a call and a conversion | `shewchuk_orient2d_sign()` 4.26 → 6.01 (1.41x), `shewchuk_orient3d_sign()` 11.33 → 12.04 (1.06x); `incircle` 13.20 → 13.14 and `insphere` 25.34 → 24.86, no difference by the rule; 17 rows of the standard suite slower |
| the code of each predicate in an internal function that both exported forms inline | at `-O0` the one of `main`; at `-O2` and `-O3` the four predicates have other instructions (88 → 92 for `orient3d`), and at `-O2` the sign-returning functions hold the code where they called | the value-returning `orient3d` 11.04 → 11.29 (1.023x), `incircle` 12.08 → 12.32 (1.020x), `insphere` 24.80 → 25.13 (1.013x), `orient2d` unchanged; 12 rows of the standard suite slower; the sign-returning functions unchanged |
| `-fno-lto` in the build | byte for byte the one of `main` at `-O0`, `-O2` and `-O3`, in the shipped build and the three test-only ones (the source is not touched, and the option changes no byte of an object that is compiled without link-time optimization and without debug information). With `-g`, GCC writes its options into the debug information (`DW_AT_producer`), and the object has the 9 characters of ` -fno-lto` more there: in a Debug build of GCC 16.2 `__debug_info` is 9 bytes longer and the file 8, and the sections of code and data (`__text`, `__const`, `__literal8`, `__cstring`, `__eh_frame`) are the same bytes | nothing |

*What it costs.* A program built with GCC and link-time optimization calls
the predicates where a link could have inlined their first filters. Measured
with the timed loops of the benchmark harness calling a predicate directly
(not through a pointer, as the harness does), compiled for link-time
optimization with the library's own flags, GCC 16.2, 12 rounds, cycles per
call; before: the library compiled for link-time optimization too, as on
`main`; after: as the project builds it now. On `uniform` input:

| | `orient2d` | `orient3d` | `incircle` | `insphere` |
|---|--:|--:|--:|--:|
| a plain loop, before | 3.68 (the first filter in the loop) | 11.29 (in the loop) | 12.07 (in the loop) | 24.81 (a call) |
| a plain loop, after | 4.21 (1.144x) | 11.03 (0.978x) | 12.01 | 24.79 |
| the loop in a function marked `flatten`, before | 3.68 (in the loop) | 11.29 (in the loop) | 12.06 (in the loop) | 24.94 (in the loop) |
| the same, after | 4.21 (1.145x) | 11.03 (0.978x) | 12.00 | 24.81 |

So on `uniform` input the price is half a cycle per call of `orient2d`
(14%) in a loop that GCC inlined it into; the other three cost such a loop
nothing there, and `orient3d` was slower inlined than called.

That table is one workload, and this page first gave it as the whole price.
The standard suite through the same loops (50 rows; three runs: the plain
loops by the review of the pull request, on its own build of the two
programs, and again by the round that answered it, and that round's run of
the loops in functions marked `flatten`; verdicts by
[the acceptance rule](benchmarking.md#the-acceptance-rule), cycles per call
from the second run):

| rows | before → after | ratio in the three runs |
|---|--:|---|
| `orient2d` on `uniform`, `stage_A0`, `stage_A` | 3.68 → 4.21 | 1.144 to 1.147, slower |
| `orient2d/mix_easy` | 5.13 → 5.56 | 1.084 to 1.086, slower |
| `orient2d/wide_exponents` | 9.24 → 9.42 | 1.018 to 1.020, slower |
| `orient3d/mix_surface` | 98.3 → 99.8 | 1.015 to 1.017, slower |
| `incircle` on `near_degenerate`, `degenerate_lattice`, `degenerate_53bit`, `stage_B`, `stage_Bx`, `stage_C`, `mix_surface` | 85.7 to 103.2 → 86.4 to 104.2 | 1.003 to 1.012; six, six and five of the seven slower by the rule, `degenerate_53bit`, `stage_B`, `stage_Bx` and `mix_surface` in every run |
| `orient2d/degenerate_lattice` | 24.8 → 25.0 | 1.014 slower in the first run; 1.007, and 0.964 with an interval from 0.963 to 1.007, no difference in the others |
| `orient3d/uniform` | 11.29 → 11.04 | 0.977 to 0.978, faster |
| `orient2d/degenerate_53bit`, `orient2d/stage_D` | 60.5 → 59.2, 114.7 → 112.4 | 0.978 to 0.981, at the line of "faster": `degenerate_53bit` faster by the rule in two runs, `stage_D` in one, no difference in the others |
| the other 33 rows, all twelve of `insphere` among them (0.995 to 1.004 in the last two runs), also where its first filter had been in the loop | | no difference in every run |

A fourth run, by the second review of the pull request (the plain loops,
on a third build of the two programs), agrees: 11 rows slower and 2 faster.
Its `orient2d/mix_easy` (1.083) and `orient3d/mix_surface` (1.013) lie just
outside the ranges of the table, `orient2d/degenerate_lattice` is slower
again (1.010), and four of the seven rows of `incircle` are slower by the
rule.

The five rows of `orient2d` are the one call of the first table: half a
cycle or less per call (0.53, 0.43 to 0.45 and 0.17 to 0.19 cycles), on
workloads whose calls cost more on average.

**The rows of about 1% are a part of the price too.** This page first said
that they had not been separated from link placement, that the runs said
nothing about another link, and that no scan of placements could be made
of a program whose library is a part of the link-time unit. The second
review of the pull request made that scan
(`tools/placement_scan.py --where all` moves the whole program, the library
with it) and measured a third program, and found that the rows are the
remedy's. Both measurements were made again, on twice the placements and
with the other rows of the table (GCC 16.2, the M4, the plain loops; the
two programs are the ones the review built, by their SHA-256):

- *Sixteen placements of each program*, 64 bytes apart over 1 KiB (the
  loops and the copy of the library move together, in both programs), each
  placement in three fresh processes, the placements in turn. Cycles per
  call: the lowest and the highest median of a program's sixteen placements,
  and the difference of the medians over them. "Pairs": of the 256 pairs of
  a placement of "before" and one of "after", those in which "after" reads
  higher. "Instructions": what a call retires more in "after", by the
  harness's count.

  | row | before | after | after - before | pairs | instructions |
  |---|--:|--:|--:|--:|--:|
  | `orient3d/mix_surface` | 97.52 to 98.45 | 99.14 to 99.86 | +1.44 (1.5%) | 256 | +8.6 |
  | `incircle/stage_B` | 102.68 to 103.34 | 103.89 to 104.58 | +1.17 (1.1%) | 256 | +5.0 |
  | `incircle/stage_Bx` | 102.57 to 103.12 | 103.74 to 104.27 | +1.19 (1.2%) | 256 | +5.0 |
  | `incircle/stage_C` | 102.65 to 103.35 | 103.55 to 104.46 | +0.96 (0.9%) | 256 | +5.0 |
  | `incircle/degenerate_lattice` | 85.62 to 85.99 | 86.43 to 86.69 | +0.83 (1.0%) | 256 | +5.0 |
  | `incircle/degenerate_53bit` | 85.89 to 86.37 | 86.65 to 87.08 | +0.88 (1.0%) | 256 | +4.9 |
  | `incircle/near_degenerate` | 99.47 to 100.17 | 100.01 to 100.87 | +0.59 (0.6%) | 254 | +5.3 |
  | `incircle/mix_surface` | 85.08 to 86.01 | 85.94 to 86.67 | +0.74 (0.9%) | 255 | +6.8 |
  | `orient2d/degenerate_lattice` | 24.60 to 24.85 | 24.97 to 25.03 | +0.33 (1.3%) | 256 | -2.6 |
  | `orient2d/wide_exponents` | 9.20 to 9.41 | 9.41 to 9.43 | +0.18 (1.9%) | 254 | +10.5 |
  | `orient3d` on `near_degenerate`, `degenerate_lattice`, `stage_B`, `stage_Bx`, `stage_C` | 101.48 to 124.06 | 101.09 to 123.32 | -0.28 to -0.57 (0.2% to 0.5% lower) | 8 to 53 | +7.0 |
  | `orient3d/degenerate_53bit` | 127.52 to 128.16 | 126.80 to 127.15 | -0.94 (0.7% lower) | 0 | +7.0 |
  | `orient2d/degenerate_53bit` | 60.46 to 60.78 | 59.03 to 59.39 | -1.43 (2.4% lower) | 0 | -2.7 |
  | `orient2d/stage_D` | 114.46 to 115.40 | 112.14 to 112.60 | -2.32 (2.0% lower) | 0 | -4.0 |

  On six of the eight rows of about 1% the two ranges do not meet, and on
  `incircle/near_degenerate` and `incircle/mix_surface` they overlap at
  their ends, in two pairs and in one pair of the 256. Within a program
  the medians of such a row lie 0.3 to 0.9 cycles apart over its
  placements, which is placement and the scatter of three processes
  together. The scan does see placement where there is some: one of the
  sixteen placements of "before" reads about two cycles lower than the
  other fifteen on four rows of `orient3d` (120.8 to 121.3 against 122.5
  to 124.1), and the one next to it the highest of the sixteen on each.
- *A third program*: the copy of the library compiled for link-time
  optimization, as in "before", and the timed loops not, so that every loop
  calls, as in "after". Against "after", on the standard suite: no
  difference on any of the 50 rows (ratios 0.991 to 1.006). "Before"
  against it: the rows of the table above once more. Slower by the rule:
  the five rows of `orient2d` (1.146, 1.145, 1.145, 1.086, 1.021),
  `orient2d/degenerate_lattice` (1.010), `orient3d/mix_surface` (1.012,
  with an interval from 1.010 to 1.014) and `incircle` on
  `degenerate_53bit`, `stage_B` and `stage_Bx` (1.009 to 1.011); its other
  four rows of the seven read 0.4% to 0.8% higher and are no difference by
  the rule; `orient3d/uniform` is faster (0.977). So the rows follow
  whether the first filter is in the loop or the loop calls, in a third
  link too, and not what the link-time optimizer makes of the slow stages,
  which are other instructions in the three programs (`incircleadapt` has
  2,624 instructions in "before", 2,576 in "after" and 2,560 in the third).

So this is what a loop of a program built with GCC and link-time
optimization pays, besides the half cycle of `orient2d`: **about one cycle
(0.6 to 1.2, which is 0.6% to 1.2%) for a call of `incircle` that leaves
the first filter, about 1.5 cycles (1.5%) per call of `orient3d` on
`mix_surface`**, the mixture of calls that the filter decides and calls
that leave it, and a third of a cycle (1.3%) on
`orient2d/degenerate_lattice`. It gains on `orient3d/uniform` (a quarter
of a cycle, 2.2%), on `orient2d/degenerate_53bit` and `orient2d/stage_D`
(1.4 and 2.3 cycles, 2.4% and 2.0%, at every placement) and, by less than
the rule counts, on the rows of `orient3d` that leave the first filter;
every row of `insphere` is unchanged. These slowdowns are accepted as the
price of the remedy: no first filter is compiled with a caller's options
any more, and a build without link-time optimization, clang and MSVC pay
nothing.

What a call does more in "after" was read and counted; how it becomes
these cycles is not established. Read in the object code: in "before" the
loop holds the first filter and calls the slow path of the predicate where
the filter leaves a call open; in "after" the loop calls the predicate,
which reaches that slow path by a jump. Such a call makes one call and one
return in both, and one jump more in "after". Counted by the harness: it
retires 5 instructions more for `incircle` and 7 more for `orient3d`, and
6.8 and 8.6 more on their `mix_surface`, where a call that the filter
decides is a call that the loop did not make before. The rows of
`orient3d` that leave the first filter pay those 7 instructions and read
no higher, so the count alone is not the cost; why `incircle` pays a cycle
there and `orient3d` does not, and why `orient3d` pays 1.5 cycles on the
mixture, was not examined (the review's guess is the one jump more).

The limits of the scan: one compiler and one machine; one range of 1 KiB
in steps of 64 bytes, in which the loops and the library move together, so
neither the place of the code inside a 64-byte line nor the distance
between a loop and the library was varied; three processes per placement.
It was timed on the loops of the benchmark harness, which link the
library's object; a program whose calls are spread over many functions was
not measured. With clang and with MSVC nothing changes: their
link-time-optimized callers get what they got.

*Only GCC.* clang 18.1 and 21.1 on Linux, Apple clang 21, LLVM 22 and
clang-cl 20.1 inline the predicates as well (with `-flto=thin`
`shewchuk_orient2d()` alone, with full `-flto` all four, into the plainest
caller too), also into callers compiled with
`-O3 -ffast-math -ffp-contract=fast`; no copy has a fused multiply-add, and
every double is the library's in every row of the same scan. That is the per-instruction record of the
first paragraph of this section, measured. MSVC is described there. So the
option is given to GCC alone, and the others keep what a link-time
optimizer gains them.

Tested by two tests, each of which holds one half. What the option is for:
`library.lto_fast_math_caller` gives a link-time-optimized library of its
own the option of the INTERFACE library and asks four functions of each of
two callers for the value: the fast-math caller, and one compiled with
`-O3` and nothing else. Without the option it fails on every GCC leg of the
CI (85,543 of 920,000 values from the second caller are not the library's
with GCC 15.2 for x86-64, 85,481 with GCC 13.3 for arm64, where the first
caller's are not either, 96,528) and with GCC 16.2 here. That the shipped
target has the option: `library.consumer_lto`, above, which fails with GCC
when the target is no longer linked to the INTERFACE library and when the
INTERFACE library no longer has the option. The workflow `LTO caller scan`
runs the scan of the table with the compilers of the CI and fails if the
library, compiled by the scan with the project's options, returns another
double through any caller of it, or if such a row could not be built.

Which builds are tested, which are refused at configure or compile time, and
which are neither is listed in
[building.md](building.md#supported-refused-and-unsupported-build-configurations).

## Building blocks

Each is an error-free transformation: the outputs represent the exact result.

| Operation (macro or function) | Claim | Paper |
|---|---|---|
| `Fast_Two_Sum` | x + y = a + b exactly, if \|a\| >= \|b\| | Theorem 6 |
| `Two_Sum`, `Two_Diff` | x + y = a ± b exactly | Theorem 7 |
| `Split` | a = ahi + alo exactly, each half fits in 26 bits | Theorem 17 |
| `Two_Product`, `Square` | x + y = a * b exactly | Theorem 18 |
| `Two_One_Sum` ... `Two_Two_Diff` | fixed-length expansion sums, exact; the components of a `Two_Two_Diff` of two products with their roundoffs are nonadjacent and in order of increasing magnitude | Theorem 12 (Expansion-Sum); for `Two_Two_Diff` proved from Theorem 7 in [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md), Lemma D |
| `fast_expansion_sum_zeroelim` | h = e + f exactly; h has the shape (S) if e and f have it: in order of increasing magnitude, nonoverlapping, and of two adjacent components the smaller is a power of two that is not adjacent to the one below it. The paper has "strongly nonoverlapping" in the place of (S), and **that does not hold as printed**: see below | Theorem A of [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md), in the place of the paper's Theorem 13 |
| `scale_expansion_zeroelim` | h = b * e exactly; h is nonoverlapping and in order if e is, and nonadjacent if e is. The paper adds that h is strongly nonoverlapping if e is, and **that does not hold as printed** either: see below | Theorem 19 (inherited). Not Corollary 22 |
| `estimate` | one-word approximation of an expansion | section 2.7 |

For a nonoverlapping expansion with zero components eliminated, the most
significant component has the sign of the whole expansion (paper, section
2.8). That is how the exact stages produce their sign.

**Theorem 13 and what rests on it.** The sum of two nonadjacent expansions
by FAST-EXPANSION-SUM is not always strongly nonoverlapping as the paper
defines it: 2^53 + 6 and the expansion -1, -2^53 give -1 and 6, which are
adjacent, and 6 is not a power of two (the same in the smallest format the
theorem admits, four bits: 10110 and -1, -10000 give -1 and 110). With
stage B forced onto every case, 43 of the 225,000 expansions that stage B
of `orient3d` computes on the quick corpus are of that kind, 106 of 235,000
of `incircle` and 156 of 225,000 of `insphere`
([proofs/stage-b-expansions.md](proofs/stage-b-expansions.md), section 2,
has the cases and where the paper's proof stops; `library.forced_stages.*`
pins the count and the smallest instance). In stage D of `orient2d`, run on
every case of `orient2d` of that corpus, 1 of the 235,000 results of the
first sum is of that kind, 9 of the second and 2 of the third
(`library.orient2d_stage_d`). What that leaves, and what was done about it:

- **the value of every sum and product is exact**, whatever the shape of
  the operands: that follows from Theorems 6, 7 and 18 alone, and the test
  compares the sum of the components of stage B's expansion with the
  determinant of the rounded differences, exactly, on every evaluation;
- **no wrong result is known.** Every expansion of stage B that the suite
  has examined is nonoverlapping and in order of increasing magnitude,
  which is all that reading the sign off the largest component would need;
- **the inherited proof had a gap** wherever the result of a
  FAST-EXPANSION-SUM is the operand of another one or of a scaling, because
  Theorem 13, Theorem 19 and Corollary 22 ask for operands that the first
  result is not proved to be: the last sum of stage B of `orient3d`, the
  last two of `incircle`, most of stage B of `insphere`, and the second
  and third sum of stage D of `orient2d`, which is the one place where the
  library takes a sign from such an expansion;
- **the sums are proved again, with another property** (issue #153;
  [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md)). The shape
  (S) of the table above is "strongly nonoverlapping" with "both are powers
  of two" weakened to "the smaller is". FAST-EXPANSION-SUM of two expansions
  of that shape has that shape (Theorem A there: any format of four
  significand bits or more, ties to even), the components of a
  `Two_Two_Diff` have it, and an expansion that has it is nonoverlapping
  and in order of increasing magnitude. So **the sign that stage D of
  `orient2d` returns is proved** (Theorem B there). What that proof rests
  on besides itself: the exactness of `Fast_Two_Sum`, `Two_Sum` and
  `Two_Product`, inherited from the paper (its Theorems 6, 7 and 18), and
  nothing else of the paper about expansions; and, for the values of the
  stage being those of arithmetic without overflow and underflow, Theorem 3
  of [proofs/input-domain.md](proofs/input-domain.md), as before. That
  theorem has the status its own page gives it: its underflow half is
  proved from a premise about the code that was established by reading it
  (R4), and its overflow half is the paper's statement with the bound it
  rests on (for `orient2d`, by that bound: every value of the stage is at
  most `2 (2^203)^2` in magnitude). Theorem A also gives the shape (S) for
  the expansion of stage B of `orient3d` and of `incircle`, whose sums add
  scalings of `Two_Two_Diff`s, with the paper's Theorem 19 for those
  scalings (inherited: read, no gap found, not proved here);
- **what stays open** is the *scaling* of a sum. The paper's statement for
  it, Corollary 22 (SCALE-EXPANSION of a strongly nonoverlapping expansion
  is strongly nonoverlapping), does not hold as printed, for the same
  reason as Theorem 13: `scale_expansion_zeroelim` of the strongly
  nonoverlapping expansion `1 + 2^-51, 2^51, -2^52` by `2^53 - 3` returns
  `0x1.ffffffffffff4p-1, 2^51, -(2^53 - 6) 2^51`, whose last two components
  are adjacent, and the last has 52 bits (four bits: `101, 10000, -100000`
  times `1101` gives `1, 10000, -10100000`; found while this page was
  revised for issue #153, and a fixed check of `library.orient2d_stage_d`).
  Whether the scaling of an expansion of the shape (S) has the shape (S) is
  not known (issue #157). Stage B of `insphere` scales sums, so the shape of its
  expansion is still observed on every evaluation of the suite and not
  proved. No sign is read off that expansion: the stage compares an
  estimate with a bound
  ([proofs/stage-b-expansions.md](proofs/stage-b-expansions.md)).

## Stages

Every predicate evaluates a determinant of coordinate differences. Stage
names are those of the paper (section 4.3 and Figure 21) and of the test suite
(`tests/stages.h`). ε = 2^-53. The error-bound constants are in
`src/constants.h`.

A stage that is "certified" returns its approximation `det` only if
`|det| >= errbound` (`>` in the first filters of `orient3d`, `incircle` and
`insphere`); then `det` has the exact sign. Otherwise the next stage runs.
What the comparison rests on is

    |det - determinant| <= errbound + r max(0, |det| - errbound)

with `r` = ε for stage A, 2ε for stage B and 0 for stage C.
`errbound` is not a bound on the distance between `det` and the determinant:
it leaves out the rounding of the last operation that forms `det`, which is
at most `r |det|`, and the paper accounts for that in the comparison instead
(section 4.3: "A has the correct sign if (1 - ε)|A| > ...", solved for `|A|`;
for stage B the rounding of `estimate`, for which the same section cites
Theorem 23. That theorem is about COMPRESS; what applies is the remark behind
it in section 2.7, printed without a proof, that the sum of the components
of an expansion from the smallest to the largest "errs by less than one
ulp", which holds for the nonadjacent expansions that round-to-nearest-even
produces. For stage B of `orient2d` the claim with 2ε is derived in
[proofs/stage-b-estimate.md](proofs/stage-b-estimate.md), without that
remark: from correct rounding, from the paper's Theorems 7 and 18 and Lemma
D of [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md) (the
paper's Theorem 12 for `Two_Two_Diff`, proved there), which make `B` a
nonadjacent expansion, and from the proof that the values are those of
arithmetic with an unbounded exponent range. The derivation gives
(5/3)ε). So the distance is within
`errbound` wherever a stage does not certify; where it does, the distance can
exceed `errbound` and is still below `|det|`. Measured: in the first test of
`orient2d` it exceeds `errbound` by up to a third on calls whose two products
do not cancel (1.125 times the bound in the corpus, 1.333 times on an input
constructed for it). `library.filter_soundness` checks the claim, with the
determinant computed exactly, at every evaluation of stages A, B and C of
each predicate in the shipped flow, on the corpus and on constructed
inputs (which need nearly all of the bounds of the first filters and of
`orient2d`, and a seventh to three quarters of the bounds of stages B and C
of the other three, which the shipped flow reaches only on wide,
near-degenerate calls); and it checks that each of these stages decides on
the very estimate and bound that are checked ([testing.md](testing.md)).
`library.forced_stages.<predicate>` checks the same for stages B and C of
`orient3d`, `incircle` and `insphere` on every case of the corpus, with a
switch of the test-only build that makes the stages in front of them pass
the call on. For stage B of those three the claim with 2ε is the paper's
and is **not derived**: [proofs/stage-b-expansions.md](proofs/stage-b-expansions.md)
derives the sign for every decision except one on an estimate that equals
its bound (`insphere`: that is among the four doubles from the bound up),
and only for an expansion of the shape (S), which the expansion of stage B
is proved to have for `orient3d` and `incircle`
([proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md), section 9,
with the paper's Theorem 19) and is observed to have on every evaluation of
the suite for `insphere`.

### The integer stage (I), all four predicates

| Stage | Claim | Bound | Proof |
|---|---|---|---|
| I | Exact, or declines. Scales the coordinates by one power of two to integers and evaluates the determinant in fixed-width integers: for a width `W` (bit length of the largest scaled magnitude) of at most 317 in a fast tier (`W <= 61`: one 64-bit limb per coordinate difference, `<= 125`: two, `<= 189`: three, `<= 253`: four, `<= 317`: five), for a wider input in the wide tier (as many limbs as the width needs, at most 33, which hold any finite double). Returns the sign as -1.0, 0.0 or +1.0. Declines, leaving the call to the floating-point stages, only if the input is inside the [floating-point domain](#input-domain) (and, where it is asked behind a first filter that could not certify, wider than 317 bits), and never where it is asked with the request that does not allow it. Reports a coordinate that is not finite. Exact for every finite input it decides, subnormals included. | none | [proofs/integer-stage.md](proofs/integer-stage.md) |

Position: behind stage A for `orient3d`, `incircle` and `insphere`; behind
stage C for `orient2d` (its stages B and C are cheaper than the integer
stage). The stages listed after that position in the tables below run only
when stage I declines, hence only inside the floating-point domain. For
`orient3d`, `incircle` and `insphere` the stage is asked a second time
behind stage C, with the request it cannot decline, in the place of the
stage D of 1996: the row "I, wide tier" of their table.

### The guard of the first filter

| Stage | Claim | Proof |
|---|---|---|
| A (A0 and A for `orient2d`), under its guard | The first filter's `det` is returned only if a guard on bit patterns holds. For `orient3d`, `incircle`, `insphere`: `det` is finite and the error bound is at least `2^-853 D`, `2^-852 D²`, `2^-683 D³`, with `D >= 1` a power of two that bounds the magnitudes of the coordinate differences that can amplify an underflowed value. For `orient2d`: `2^-600 <= errbound < 2^950`. Then `det`, `permanent` (`detsum`) and the error bound are bit for bit what arithmetic with an unbounded exponent range gives, and the 1996 claim for stage A applies. The same window covers stages B and C of `orient2d`. | [proofs/input-domain.md](proofs/input-domain.md), sections 3 and 4 |

The floors and the powers of `D` are tied to their derivation by
`static_assert`s. The code that applies the guard at run time is not
evaluated by any of them; a test of that code on its own compares it with
step 2 of Theorem 1, for every exponent an error bound can have
(`library.filter_guard`, [testing.md](testing.md)).

### orient2d

| Stage | Claim | Bound |
|---|---|---|
| A0 | Exact sign without a bound: the two products have opposite signs or one is zero, so their difference cannot cancel. Relies on assumptions 3 and 4 (a rounded difference or product is zero only if the exact one is); the library's guard makes sure of 3. In the library A0 and A are one comparison, see [orient2d: the merged first test](#orient2d-the-merged-first-test). | none |
| A | Certified. `det` is the determinant in plain double arithmetic. | `ccwerrboundA * detsum`, (3ε + 16ε²)(\|detleft\| + \|detright\|) |
| B | Certified. `B` is the exact determinant of the rounded differences; `det = estimate(B)`. The bound and the rounding of the estimate are derived in [proofs/stage-b-estimate.md](proofs/stage-b-estimate.md). | `ccwerrboundB * detsum`, (2ε + 12ε²) |
| Bx | Exact. All four difference tails are zero, so the differences were exact and `B` is the exact determinant. | none |
| C | Certified. `det` plus a first-order correction for the difference tails. | `ccwerrboundC * detsum + resulterrbound * \|det\|`, (9ε² + 64ε³) and (3ε + 8ε²) |
| D | Exact. The full determinant as an expansion of at most 16 components, the result of three sums of four nonadjacent expansions; returns its most significant component, which has the sign of the determinant because the expansion is nonoverlapping and in order of increasing magnitude. Proved in [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md), Theorem B; the paper's Theorem 13, which the 1996 text rests on, does not hold as printed. | none |

The paper derives the bound for A as a worked example in section 4.3; the
others are stated there. The bound for B is derived in
[proofs/stage-b-estimate.md](proofs/stage-b-estimate.md), and the sign of D
in [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md):
`library.orient2d_stage_d` checks the statements of Theorems A and B, of
Lemmas D and H and of section 7 of that proof on every evaluation of the
stage, with the seven expansions of the stage that the test-only build
keeps. (Lemma R of that proof, and the bound on the exact sum of an
addition that the three cases of the proof of Lemma H have in common, are
checked in formats of 4 and 5 bits only, by `expansions.toy_formats`, which
also has the instance at which that bound is attained; Lemma E(b) and the
separate bounds of the three cases are checked by no test of the tree.)

### orient3d, incircle, insphere

Same structure, without stage A0, and with the integer stage in the place
of stage D. `permanent` is the sum of the absolute values of the terms of
the determinant, computed in double arithmetic.

| Stage | Claim | orient3d | incircle | insphere |
|---|---|---|---|---|
| A | Certified, plain double arithmetic. Bound: `errboundA * permanent` | (7ε + 56ε²) | (10ε + 96ε²) | (16ε + 224ε²) |
| I | The integer stage, asked first: decides, or declines an input wider than 317 bits inside the floating-point domain (above) | | | |
| B | Certified, exact determinant of the rounded differences. Bound: `errboundB * permanent` | (3ε + 28ε²) | (4ε + 48ε²) | (5ε + 72ε²) |
| Bx | Exact: all difference tails are zero | | | |
| C | Certified, first-order tail correction. Bound: `errboundC * permanent + resulterrbound * \|det\|` | (26ε² + 288ε³) | (44ε² + 576ε³) | (71ε² + 1408ε³) |
| I, wide tier | Exact: the integer stage, asked again with the request that never declines. The input is more than 317 bits wide, so its wide tier decides; returns -1.0, 0.0 or +1.0 | 6 to 8 limbs per coordinate difference (up to 506 bits) | 6 or 7 (up to 430 bits) | 6 or 7 (up to 384 bits; six limbs hold 381, so seven at the last three widths of the domain) |

The paper describes these predicates in section 4.4. It does not print the
derivations of their constants; they are the values computed by `exactinit()`
in `predicates.c`.

**Stage D of 1996 is not in the library for these three predicates** (issue
#81): the exact expansion arithmetic that goes on from the expansion of
stage B (`orient3d`, `incircle`) or starts again from the coordinates
(`insphereexact()`, with arrays of 214 KB). Where the 1996 code reaches it,
the library asks its integer stage. The claim it rests on is the integer
stage's (R3 of [proofs/input-domain.md](proofs/input-domain.md)), not the
paper's Theorems 13 and 19 for those expansions; that stages B, Bx and C in
front of it decide what they decided, and that the wide tier decides every
input that can arrive, is Theorem 3a of that proof. Which stages went was
decided by measurement, stage by stage, on the inputs concerned
([benchmarking.md](benchmarking.md#the-sliver)). With six limbs per
coordinate difference, the wide tier asked in the place of all four stages
takes 0.50, 0.28 and 0.20 times the cycles of the 1996 stages of `orient3d`,
`incircle` and `insphere` on the cases that stage D decides, and 1.8 to 9.4
times their cycles on the cases that stage B, Bx or C decides (for stage C
of `insphere`: the same cycles), which is why those three stay. With them
in front of it, as the library has it, a case that stage D decided takes
0.64, 0.44 and 0.42 times the cycles it took; at the widest widths that
were measured, 0.54 to 0.56 times for `incircle` (404 to 422 bits, seven
limbs), 0.49 to 0.50 for `insphere` (382 to 384 bits, the last three widths
of its domain, seven limbs) and as many cycles as before, or up to 2%
more, for `orient3d` (479 to 501 bits, eight limbs: 1.004 to 1.022 times,
by the compiler and the measurement).
`orient2d` keeps its stage D, which takes less than half the cycles of the
wide tier.

## The filters

The filters (stages A, B and C) of every predicate are written differently
from the 1996 code. Each rewrite below returns the same double as the
original, for every input in the first two cases and for every input that does
not make a product NaN in the third, so the claims above are unchanged. The proof obligation is the
argument here plus the recorded value hash, which must still match
(`differential.library`).

**One comparison.** The 1996 code tests `(det > errbound) || (-det > errbound)`;
the library tests `fabs(det) > errbound`. For any `det` that is not NaN,
`(det > e) || (-det > e)` says that the larger of `det` and `-det` exceeds
`e`, and that larger value is `fabs(det)` (for a zero of either sign both are
zero, and the sign of a zero does not affect a comparison). If `det` or `e` is
NaN every one of the comparisons is false. So the two tests are the same
predicate on all doubles, for every `e`. The same holds with `>=` in place of
`>`. The first filters of orient3d, incircle and insphere use `>`, as in 1996.
orient2d's merged first test (below) and the later filters (stages B and C of
every predicate) use `>=`, as in 1996.

**`fabs` for absolute values.** The 1996 macro `Absolute(a)` is
`(a >= 0.0 ? a : -a)`. It equals `fabs(a)` except that `Absolute(-0.0)` is
`-0.0` and that for a NaN the sign bit differs. The absolute values feed only
`permanent`, a sum of products of them. Replacing a `-0.0` term by `+0.0` can
change `permanent` only if `permanent` is a zero, and then only its sign; a
NaN stays a NaN. `permanent` is used only to form error bounds (`errbound =
c * permanent` here, and `c * permanent + resulterrbound * |det|` after it is
passed to the `*adapt` function), and an error bound is used only as the
right-hand side of comparisons, which the sign of a zero and the bits of a NaN
do not affect. No returned value is computed from `permanent`.

Stage C forms its bound as `c * permanent + resulterrbound * Absolute(det)`
(`detsum` in place of `permanent` in orient2d); the library uses `fabs(det)`.
The two differ only for `det` a negative zero or a NaN, which changes the
bound at most in the sign of a zero or in the bits of a NaN, and the bound is
only compared.

### orient2d: the merged first test

With `detleft` and `detright` the two rounded products and
`det = detleft - detright`, the 1996 code is

```c
if (detleft > 0.0) {
  if (detright <= 0.0) return det;            /* A0 */
  else detsum = detleft + detright;
} else if (detleft < 0.0) {
  if (detright >= 0.0) return det;            /* A0 */
  else detsum = -detleft - detright;
} else {
  return det;                                 /* A0 */
}
errbound = ccwerrboundA * detsum;
if ((det >= errbound) || (-det >= errbound)) return det;   /* A */
return orient2dadapt(pa, pb, pc, detsum);
```

and the library is, leaving its input-domain guard aside,

```c
detsum = fabs(detleft) + fabs(detright);
errbound = ccwerrboundA * detsum;
if (fabs(det) >= errbound) return det;
return orient2dadapt(pa, pb, pc, detsum);
```

(With the guard, this code runs as it is when `errbound` is inside the
guard's window or the input is inside the floating-point domain; the
comparison is then done on the bit patterns, which is the same comparison for
a finite `det` and a finite, nonnegative `errbound`. See
[Input domain](#input-domain).)

Both return either `det`, computed identically, or the value of
`orient2dadapt(pa, pb, pc, detsum)`. So it suffices to show that they choose
the same of the two, and pass the same `detsum`. Let neither product be NaN.

1. *Both products positive, or both negative.* The 1996 code reaches the
   filter with `detsum = detleft + detright` or `(-detleft) - detright`. Both
   are the correctly rounded sum of the magnitudes: negation is exact, and
   round-to-nearest is symmetric, so `(-a) - b`, which is `(-a) + (-b)`,
   equals `fabs(a) + fabs(b)` bit for bit when `a` and `b` are negative. So
   `detsum` and `errbound` are the same doubles in both versions, the two
   tests are the same predicate (previous section, with `>=`), and the same
   `detsum` goes to `orient2dadapt`.
2. *Every other case: the products have opposite signs, or at least one is a
   zero (of either sign).* The 1996 code returns `det`. In the library, the
   real number `detleft - detright` has magnitude exactly
   `|detleft| + |detright|`, because the two terms do not cancel. `det` is
   that difference rounded and `detsum` is that sum rounded, and rounding is
   symmetric, so `fabs(det) == detsum`, including when both overflow to
   infinity and when both are zero. `errbound` is `detsum` times a constant
   less than one, rounded; rounding is monotonic and `detsum` is a double, so
   `errbound <= detsum` (and infinity `>=` infinity holds). The test
   `fabs(det) >= errbound` therefore passes and the library returns `det`
   too. This is why the operator must stay `>=`: with two zero products
   `fabs(det)` and `errbound` are both zero.

The argument uses only that each `+`, `-`, `*` is correctly rounded to
nearest; it holds for subnormal and overflowing products as well, outside the
domain of assumption 3. The two products must stay separately rounded doubles.

If a product is NaN (which needs a NaN or infinite intermediate) the 1996
code returns a NaN or calls `orient2dadapt`. The library's guard never lets
this code see such a product: `errbound` is then a NaN, outside the window,
and the integer stage decides the call (or reports a coordinate that is not
finite).

Tests: `library.stages` requires, for every corpus case the reference decides
in A0, that the library's single test decides it; `library.orient2d_first_test`
compares values and stages on special products.

### How much of each bound the filters need

The leading factor of a filter's constant is, to first order, a count. The
estimate is a sum of monomials; a monomial passes through a fixed number of
rounded operations before the last one; each has a relative error of at most
ε; and the constant is what results if every one of them reaches ε with the
same sign. (The rounding of the last operation is the `r` of the claim under
[Stages](#stages).)

| Filter | Leading factor | The count |
|---|--:|---|
| `orient2d` A | 3 | 2 differences, 1 product |
| `orient2d` B | 2 | 2 differences; everything behind them is exact |
| `orient2d` C | 9 | 1 for the product of two difference tails, which stage C leaves out; 2 each for the four products of its correction, their two sums, the difference of the sums and the last addition |
| `orient3d` A | 7 | 3 differences, 1 product, the 2 x 2 minor, the factor z, the first of the two additions |
| `incircle` A | 10 | 4 differences, 1 product, the 2 x 2 minor, 2 for the lift (squares, sum), the factor of the lift, the first addition |
| `insphere` A | 16 | 5 differences, 1 product, the 2 x 2 minor, the factor z, 2 additions of the 3 x 3 minor, 3 for the lift, the factor of the lift, the inner subtraction: 15 |

Inputs on which every rounding is about half a unit in the last place and
all of them push the same way have been constructed, by a search that can be
run again (`tests/filter_extremes.h`, `tests/search_filter_extremes.cpp`;
[testing.md](testing.md#the-filters-and-their-error-bounds) has the table).
On them the claim needs 0.99999997 of the bound of `orient2d`'s first test,
all of stage B's but one part in 10^15, 0.99999 of `orient3d`'s, 0.997 of
`incircle`'s, 0.932 of `insphere`'s and 0.806 of stage C's; the corpus needs
0.32 to 0.97. So:

- the constants of `orient2d`'s first test and stage B, of `orient3d` and of
  `incircle` are not larger than the claim needs, to within 3 parts in 1000
  (`incircle`) or much less;
- the 16 of `insphere` is one more than the count gives (15/16 = 0.9375;
  0.932 found), and the 9 of stage C is not reached either (0.806 found,
  8/9 by the count for the inputs tried). Both are on the safe side;
- where a filter does not certify, which is where its constant decides a
  sign, less of the bound is needed for most filters, because the rounding
  errors of terms that cancel cannot all be aligned: 0.92857 = 13/14 for
  `orient3d` (found, and the most the count allows), 0.698 for `incircle`
  (found; about 0.85 by the count), 0.597 for `insphere` (found; 15/16 by
  the count). For `orient2d`'s first test it is the same 0.99999997.

The shares are what these searches reached, and a later search has already
passed an earlier one three times (`orient2d`'s first test from 0.9999997 to
0.99999997, `incircle` from 0.9963 to 0.9972, `insphere` from 0.890 to
0.932): they are lower limits of what an input can need.

These are measurements on inputs that a search found, and counts to first
order. They show that the constants are not much larger than they have to
be; they are not a proof that the constants are large enough. An input that
needs more than its whole bound has not been found, and has not been
excluded by anything but the paper's derivations.

## Input domain

**Every finite double.** For finite coordinates each predicate returns a
finite value whose sign is the sign of the determinant. There is no exponent
range to respect: subnormal coordinates, coordinates next to the largest
double and any mixture are decided exactly. For a coordinate that is an
infinity or a NaN each predicate returns a NaN. The proof is
[proofs/input-domain.md](proofs/input-domain.md); this section says how the
library gets there.

The 1996 analysis assumes that no operation overflows or underflows, and the
1996 code does not check. Outside an exponent range it returns, silently,
zero for a nonzero determinant, a nonzero value for a zero determinant, the
opposite nonzero sign (when the first filter certifies a determinant computed
from products that underflowed), a NaN, or an infinity of either sign. The
library uses a floating-point stage only where that cannot have happened:

1. **The first filter under a guard.** `det` is returned only if a comparison
   of bit patterns proves that `det` and the error bound are what an unbounded
   exponent range would give (the table above). The guard is relative to the
   size of the coordinates, so it holds far outside the 1996 range too.
2. **The floating-point domain.** With `L` the binary exponent of the lowest
   set bit of any coordinate, `H` the binary exponent of the largest
   magnitude and `d` the degree of the determinant (2, 3, 4, 5), the
   floating-point stages behind the first filter are used only if

       H <= 201   and   d L >= -914,

   that is `L >= -457, -304, -228, -182`. Inside this domain no operation of
   the stages of 1996 that the library has overflows, and none is rounded in
   the subnormal range (proofs/input-domain.md, section 5). `orient2d`'s
   stages B and C also run under the window of its first test, which is
   proved to be enough for them.
3. **The integer stage for everything else.** It has a tier for every finite
   input: outside the floating-point domain it decides whatever the first
   filter does not, and inside it, for `orient3d`, `incircle` and
   `insphere`, whatever stages B, Bx and C leave open.

| Input | What the library returns |
|---|---|
| finite, any exponents | a finite value with the exact sign |
| a NaN or infinite coordinate | NaN |

**The range of the 1996 paper** (every coordinate zero or with a binary
exponent in [-142, 201]) is where the library's values are comparable with
the 1996 code's. Inside it the stages take the decisions they took before
the guard existed and return the same values, with these exceptions, none of
which changes a sign:

- a call whose first filter certifies while its guard fails is returned with
  the filter's value after a check that the input is in the floating-point
  domain. On the test corpus that is `insphere` with every coordinate below
  2^-120 in magnitude (the error bound is then below the guard's floor), and
  it costs time only;
- `insphere` with a coordinate whose lowest set bit is below 2^-182 is
  outside the floating-point domain (the paper's range reaches 2^-194). A
  call the first filter does not return under its guard is then decided by
  the integer stage and returns -1, 0 or +1 instead of an estimate of the
  determinant. The
  reason: there the product of an error-bound constant and a tiny permanent
  is rounded in the subnormal range, which the paper's analysis does not
  cover;
- a call of `orient3d`, `incircle` or `insphere` with coordinates more than
  317 bits wide that the 1996 code decides in its stage D is decided by the
  wide tier of the integer stage and returns -1, 0 or +1, where stage D
  returned the largest component of the determinant's expansion. A call the
  1996 code decides in an earlier stage returns the 1996 code's value.

**What the 1996 code does outside its range** is recorded by
`library.input_domain` as a negative control: on the rescaled corpus slice it
is exact as long as the largest coordinate exponent is at most 510, 339, 254,
203 and the lowest set bit at least 2^-537, 2^-358, 2^-268, 2^-214
(`orient2d`, `orient3d`, `incircle`, `insphere`), that is about 1024 / d and
exactly -floor(1074 / d), and wrong on most of the slice beyond. These are
observations on a sample, not theorems. The library built without guard and
integer stage behaves the same.

## The two return-value contracts

Each predicate has two entry points (`include/shewchuk/predicates.h`).

| Function | Finite coordinates | A NaN or infinite coordinate |
|---|---|---|
| `shewchuk_<name>_sign()` | `+1`, `0` or `-1`: the exact sign | `SHEWCHUK_SIGN_NOT_FINITE` (2) |
| `shewchuk_<name>()` | a finite double with the exact sign; its magnitude means nothing (an estimate of the determinant from a stage of 1996, or -1.0, 0.0, +1.0 from the integer stage, depending on the stage that decides) | NaN |

The sign-returning function is the one to use: an input without a
determinant can never be mistaken for a degenerate one. With the
double-returning function, which is kept because it is the interface of the
1996 code, a caller that maps the result to a sign with `(x > 0) - (x < 0)`,
or that tests only `x > 0` and `x < 0`, turns a NaN into "zero".

`SHEWCHUK_SIGN_NOT_FINITE` is 2: not a sign, and neither is its negation
(code that flips an orientation by negating the result still does not get a
sign). It is not an error code to be ignored: every value other than -1, 0
and +1 means that there was no determinant to take the sign of.

The sign-returning functions are the double-returning ones followed by a
conversion of the value (`sign_of_result()` in `src/predicates.cpp`): +1 if
`value > 0`, -1 if `value < 0`, 0 if `value == 0`, and
`SHEWCHUK_SIGN_NOT_FINITE` otherwise, that is, for a NaN. The comparisons
are made inside the translation unit of the predicates (a caller compiled
with `-ffinite-math-only` could not tell a NaN), and they stay there when
the program is link-time optimized: the four functions are kept out of
their callers (`SHEWCHUK_NOINLINE`), because a copy inlined into a caller
compiled with `-ffast-math` is compiled under that caller's promise that
no value is a NaN: with the conversion as it was, such a copy lost the
comparison that tells a NaN, and with the conversion as it is, the
caller's own test for `SHEWCHUK_SIGN_NOT_FINITE` was answered "no" at
compile time
([Callers' flags and link-time optimization](#callers-flags-and-link-time-optimization),
which also has the one way into a caller that the attribute leaves open).
That this is the contract
above follows from [proofs/input-domain.md](proofs/input-domain.md),
Theorem 4: the double-returning function returns a finite value with the
exact sign for finite coordinates and a NaN otherwise, so the comparisons
give the exact sign in the first case and all fail in the second.

The conversion is written in three ways, one per kind of compiler, and all
three are the same function of a double:

```c
/* clang */  return value <= 0 ? -(value < 0) : SHEWCHUK_SIGN_NOT_FINITE - (value > 0);
/* GCC */    sign = value == 0 ? 0 : SHEWCHUK_SIGN_NOT_FINITE;
             sign = value < 0 ? -1 : sign;
             sign = value > 0 ? 1 : sign;
/* others */ value > 0 ? 1 : value < 0 ? -1 : value == 0 ? 0 : SHEWCHUK_SIGN_NOT_FINITE
```

The last is the chain that the function was for every compiler. Each form
is a function of which of `value > 0`, `value < 0`, `value == 0` holds: at
most one does, and none for a NaN. The second form applies the three
selections one after the other, and since at most one comparison holds, the
order does not matter. In the first, `value <= 0` is `value < 0 ||
value == 0` for every double: where it holds the result is -1 or 0, and
where it fails the value is positive or a NaN, and the result is
`SHEWCHUK_SIGN_NOT_FINITE - 1`, which is +1 as long as the constant is 2
(a `static_assert` next to the function), or `SHEWCHUK_SIGN_NOT_FINITE`.
None of this needs an assumption about the floating-point environment: a
thread in which subnormal operands are read as zero gets the same answers
from the comparisons of every form.

The reason for the forms is speed
([benchmarking.md](benchmarking.md#the-sign-returning-functions)): the
compilers turned the chain into branches on the sign of the result, and each
compiler makes two conditional selects of another form. A fourth form,
`positive - negative + SHEWCHUK_SIGN_NOT_FINITE * (!(value <= 0) - positive)`,
which is the same function as well, was right in the source and **wrong in
the object code of MSVC**: with `/fp:precise`, the model the project builds
the library with, MSVC 19 compiled `!(value <= 0.0)` as `value > 0.0`, so
that the term for a NaN vanished and the sign-returning functions reported
a NaN or infinite coordinate as 0. `library.api` and
`library.sign_of_result` failed on the two `/fp:precise` legs of the CI and
passed with `/fp:strict`; that form was never merged. The rule it leaves
behind: no comparison in the predicates' translation unit is written
negated, and a form of this function is only as good as its object code
with every compiler that compiles it.

Tested by `library.sign_of_result`, which hands the conversion every class
of double through the test-only build (both zeros, subnormal numbers, the
largest and the smallest magnitudes, infinities, quiet and signalling NaNs
with either sign bit; a predicate returns only some of these) and has a
negative control; by `library.api`, `library.api_c`; and, on every case and
every non-finite call of the input-domain test, by `library.input_domain`.
`deep.library.sign_of_result` compares the conversion with the chain on 2^32
bit patterns and on the values the predicates return for more than ten
million cases of the corpus generators.

**The precondition on the build.** Every form of the conversion tells a NaN
by comparisons that all fail for it, and that means something only to a
compiler that has not been told that no value is a NaN.
With `-ffinite-math-only`, or with clang's `-fno-honor-nans` alone, behind
the project's options, where their `-fno-fast-math` does not undo it, a
compiler may take it that one of the comparisons holds, and which one is
its choice. The three compilers of the development machine do: the
value-returning functions still returned a NaN on every one of 5,256,724
calls with a coordinate that is not finite, and the sign-returning functions
returned a sign for it on every one of them, never
`SHEWCHUK_SIGN_NOT_FINITE`: -1 with Apple clang 21, LLVM clang 22 and
GCC 16 (on hosted runners +1 with GCC 13.3 for arm64, and 0 with GCC 14.2
and 15.2 for x86-64; GCC 16 returned +1 until the conversion was rewritten
for issue #107, with the same option).
Nothing changed for finite coordinates (1,149,924 calls: the quick corpus
and a slice of it at both ends of the format, every double and every int
the shipped library's). The project's build never has such an option
behind its own. For a build that does, `src/predicates.cpp` refuses to
compile where the compiler shows the option: by `__FINITE_MATH_ONLY__`,
and for clang's two options given alone, which define no macro, by a
diagnostic of clang's (`library.refuses_finite_math`). That diagnostic is
lost under `-w` and where the source is read as a system header.
[building.md](building.md#options-behind-the-projects-own) has what the
guards see, what they cannot see, and what was measured for every option of
that family. That precondition is about the options the library is
compiled with. What the flags of a caller can do to the same comparison in
a link-time-optimized program, and what keeps it from them, is in
[Callers' flags and link-time optimization](#callers-flags-and-link-time-optimization).

## What is and is not established

- Established by test: built without the integer stage in front of its
  stages of 1996 and without the guard, the library returns the reference's
  values bit for bit wherever the reference decides in a stage the library
  has, and exactly the oracle's sign where it does not (stage D of
  `orient3d`, `incircle`, `insphere`); with the two additions, every value
  on the corpus is the reference's or, where the integer stage decides,
  exactly the oracle's sign; the reference's signs equal an exact oracle's
  on a corpus that reaches every stage above, including stages B and C, and
  the wide tier behind them, with inputs too wide for the fast tiers of the
  integer stage (for `orient2d`: stage D); and outside the 1996 range, on
  several hundred thousand inputs up to both ends of the format, the
  library's sign is the oracle's while the reference fails.
- Proved (and tested): the integer stage, in
  [proofs/integer-stage.md](proofs/integer-stage.md); the sign that stage D
  of `orient2d` returns, in
  [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md) (the sum of
  two expansions by `fast_expansion_sum_zeroelim`, which the paper's
  Theorem 13 does not give as printed; checked on every evaluation of the
  stage by `library.orient2d_stage_d` and exhaustively in formats of 4 and
  5 bits by `expansions.toy_formats`); the guard of the first
  filter and the routing of every finite input, in
  [proofs/input-domain.md](proofs/input-domain.md). The latter says which of
  its parts are proofs, which rest on a premise about the 1996 code that was
  established by reading it, and what the tests can and cannot show (a sign
  test cannot validate a threshold: with a loosened guard floor every sign
  the tests see is still exact, and the tests that fail are those that
  restate the floor, count the calls per route or require a seed for a
  route).
- Established by test, on the corpus and on constructed inputs: at every
  evaluation of a filter (stages A, B and C of every predicate), the
  estimate is within what the error bound allows of the exact determinant
  (the claim under [Stages](#stages), `library.filter_soundness`); each of
  these stages decides on the estimate and the bound that are checked, with
  the comparison the source has (`>=` or `>`, told apart for each of the
  thirteen comparisons on an input whose estimate equals its bound); and
  each stage of every predicate, run on every case, decides only with the
  exact sign and within its claim (`library.orient2d_forced_stages`,
  `library.forced_stages.<predicate>`). The constructed inputs need nearly
  all of the bounds of the first filters and of `orient2d`'s stage B, and
  less of the others (stage B and C of `orient3d`, `incircle`, `insphere`
  in the shipped flow: 0.67 and 0.20, 0.75 and 0.15, 0.57 and 0.16; one
  input of the forced test needs 0.978 of the bound of stage B of
  `orient3d`). **No evaluation of the suite requires the constants 26, 44
  and 71 of stage C of those three**: with each of them halved the two
  tests that check the claim report no violated claim and no wrong sign,
  and what fails in them is a tie made by hand; where stage C needs two
  thirds of its bound, the bound is its result term on an easy call
  ([testing.md](testing.md#the-stages-of-1996-behind-the-integer-stage),
  "What this test does not show"). What holds those constants in the suite
  is the comparison with the 1996 code: with the bound of stage C halved,
  a call is decided a stage earlier than the 1996 code decides it, and the
  tests that compare value and stage fail ([mutation.md](mutation.md),
  `bound.*.C.half`). That pins the bound to the 1996 code's, not to the
  determinant.
- Not established by test, and not re-proved here: that each error-bound
  constant is large enough for every input. A loosened constant can pass
  every sign test on sampled input (issue #11; [mutation.md](mutation.md)
  lists, mutant by mutant, what the tests, the `static_assert`s or nothing
  stops). What the tests now establish is the other direction, that the
  constants are not much larger than the claim needs: with the constructed
  inputs the check above tells a leading factor of 3 from 2.9999999
  (`orient2d`'s first test), 2 from 1.999999999999 (stage B), 9 from 7.24
  (stage C), 7 from 6.99992 (`orient3d`), 10 from 9.97 (`incircle`) and 16
  from 14.9 (`insphere`), where the deep corpus alone could not tell `incircle`'s 10
  from a 5 or `insphere`'s 16 from a 6 ([testing.md](testing.md) has the
  table, and [How much of each bound the filters
  need](#how-much-of-each-bound-the-filters-need) the counts). A constant
  that is too small by less than that still passes, and no test can show
  that none of the inputs nobody has tried needs more than the bound. One
  constant has a derivation under `docs/proofs/`: `ccwerrboundB`, the bound
  of stage B of `orient2d`, with the rounding of its estimate
  ([proofs/stage-b-estimate.md](proofs/stage-b-estimate.md), which inherits
  two theorems of the paper about the expansion it sums, Theorems 7 and 18;
  the third that it cites, Theorem 12, is proved for `Two_Two_Diff` in
  [proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md)). For the bounds
  of stage B of the other three predicates a derivation was attempted and
  does not reach them
  ([proofs/stage-b-expansions.md](proofs/stage-b-expansions.md)): a count
  of the worst cases of every rounding needs more than `isperrboundB` has,
  and what the paper states about the expansion that is summed does not
  hold as printed (above, "Theorem 13 and what rests on it"). What it does
  prove, for an expansion of the shape (S), is the sign of every decision
  but those on an estimate within one (`insphere`: four) units in the last
  place of its bound; the expansion is proved to have that shape for
  `orient3d` and `incircle`, with the paper's Theorem 19, and every
  evaluation of the suite has it for `insphere`. Until the
  others have a derivation, they rest on the paper and on decades of use.
- Any future change to a constant, a filter expression, a guard, an expansion
  routine or a buffer capacity must update this ledger and add its derivation
  (issue #11). What such a change has to bring with it is in
  [CONTRIBUTING.md](../CONTRIBUTING.md), "The proof gate".

## Differences from the 1996 code

- The integer stage (above). It changes returned magnitudes, never signs: a
  call it decides returns -1.0, 0.0 or +1.0 where the 1996 code returns an
  approximation of the determinant.
- **No stage D for `orient3d`, `incircle` and `insphere`** (issue #81).
  `orient3dadapt()` and `incircleadapt()` end behind the comparison of stage
  C and `insphereexact()` is gone; the wide tier of the integer stage
  decides what was left to them (`*_wide_tier()`,
  [proofs/input-domain.md](proofs/input-domain.md), Theorem 3a). With the
  code went its arrays: `fin2`, and the part of `fin1` that only stage D
  wrote, so that `fin1` of `orient3d` has 24 components where the 1996 code
  has 192 and `fin1` of `incircle` 96 where it has 1152 (the same proof,
  "The capacities of the arrays"); and the macros that only stage D used
  (`Square`, `Two_One_Sum`, `Two_Two_Sum`, `Two_One_Product`). Stages B, Bx
  and C are the 1996 text. What a call returns changes only where the 1996
  code decides in stage D, and there only in magnitude.
- The input-domain guard (above). It changes results only where the 1996
  code is outside its analysis: there the library returns the exact sign
  (from the integer stage) where the 1996 code returns whatever its
  floating-point stages produce, and a NaN for a coordinate that is not
  finite.

Same operations, arranged differently (no value changes):

- **The first filter of `insphere` on pairs.** Where the compiler has a
  generic two-lane vector type and the target has two-lane instructions for
  it (GCC and clang, for arm64 and for x86 with SSE2), the first filter of
  `insphere` is computed on pairs of doubles; everywhere else it is the
  scalar code of 1996. The points are taken in a circle (a, b, c, d, a) and
  a pair holds what belongs to two neighbours: the pair `x_ab` is
  (`aex`, `bex`), `bc_cd` is the two 2x2 minors (`bc`, `cd`), and
  `abc_bcd = z_ab * bc_cd - z_bc * ac_bd + z_cd * ab_bc` is the two 3x3
  minors `abc` and `bcd`, each lane the scalar line of 1996. What makes the
  two forms return the same doubles:
  - every lane of every `+`, `-` and `*` is the operation of the scalar
    code on the same two operands, each a correctly rounded binary64
    operation (assumption 1; the flags of assumption 2 apply to the lanes,
    and `library.no_fma` reads the vector forms in the object code);
  - the operations are in the order of the scalar code. Where that code
    writes a sum `x + y` in one place and `y + x` in another (two of the
    six sums of absolute values in `permanent`), the pair computes one of
    them; addition and multiplication of doubles are commutative, also for
    zeros and infinities;
  - moving a lane, and the absolute value (the sign bit cleared, which is
    `fabs`), are exact;
  - the last three operations of `det` and of `permanent` are scalar
    operations on lanes that were taken out of their pairs.

  So `det`, `permanent` and `errbound` have the bits of the scalar form for
  every input, the claim for stage A is the 1996 one unchanged, and the
  guard is given the same four lifted coordinates. This is an argument
  about the source, read line by line against the scalar code; what checks
  it is `library.first_filter_forms`, which has both forms in one program
  on every platform and compares every estimate, every error bound and
  every decision bit for bit, and the value hashes, which each form must
  reproduce where it is the shipped one (`differential.library`,
  `differential.library_portable`). A NaN, which only an infinite
  intermediate produces and which no filter certifies, may differ in its
  sign or payload between the forms. All of this is for the library as the
  project builds it. The argument rests on assumption 2: where a compiler
  may contract, it contracts the two forms differently, each as it is
  written (12 two-lane fused multiply-adds in the one, 29 scalar ones in
  the other: [building.md](building.md#unsupported-and-nothing-detects-it)),
  so a build without the project's flags is wrong in another way on a
  target with the other form.
- **The estimate before the bound.** In the first filters of `orient3d`,
  `incircle` and `insphere` a statement between the last operation of `det`
  and the first of `permanent` (`SHEWCHUK_ESTIMATE_COMES_FIRST`, an empty
  assembler statement, with GCC and clang for arm64 and nothing elsewhere)
  keeps the compiler from moving operations across it. It emits no instruction and no
  operation changes.
- **What follows the first filter of `insphere` is never inlined into it**
  (`insphere_after_filter()`), as for `orient3d` and `incircle`; and the
  stages B, Bx and C of the three (`orient3dadapt()`, `incircleadapt()`,
  `insphereadapt()`) are never inlined into that, nor the `*_wide_tier()`
  functions into them, so that a call the integer stage decides does not
  set up the arrays of those stages.
- **Stages B and C of `orient2d` on pairs.** Where the compiler has a generic
  two-lane vector type (GCC, clang), `orient2dadapt()` computes the two
  products of
  stage B, their tails, the four difference tails and the two correction
  terms of stage C with it: lane 0 holds the operand of the left product,
  lane 1 that of the right one. Each lane of `+`, `-`, `*` is the same
  correctly rounded binary64 operation as on a `double` (assumption 1), the
  no-contraction flags apply to it (assumption 2), and each source line is
  the line of the 1996 macro (`Two_Product`, `Two_Diff_Tail`) applied to
  both lanes, so every lane holds the double the scalar code computes. The
  scalar code is still there for other compilers, and the test-only build
  without compiler extensions (`library_portable`) compiles it:
  `differential.library` and `differential.library_portable` must both
  reproduce the recorded value hash, on every platform of the CI. The
  estimate of stage B is `estimate(4, B)` written out,
  `((B[0] + B[1]) + B[2]) + B[3]`. (The order of that sum does not change a
  value the library returns: behind a first test that did not certify, `B`
  has at most two nonzero components. That is an argument, given in
  `tests/test_orient2d_stage_b_estimate.cpp` and checked there exhaustively
  in small floating-point formats and on samples, not a proof under
  `docs/proofs/`. The same test checks the order against the 1996 function
  where it is visible, with stage B forced onto other calls.)
- **Stage D recomputes its inputs.** `orient2dadapt()` ends after stage C;
  `orient2d_after_stage_c()` asks the integer stage and, if that declines,
  `orient2d_stage_d()` computes the differences, the expansion `B` and the
  tails again, from the same coordinates by the same operations, and runs
  stage D of 1996 on them.
- **One comparison, laid out for the common case.** The first test's window
  and filter comparison are one condition; the code that follows a failed
  condition tests the window again to choose between `orient2dadapt()` and
  the paths outside the window. Which calls take which path is unchanged.

The reason for all of them is speed ([benchmarking.md](benchmarking.md), "What
limits the first filters"); `library.stages`, `library.input_domain` and
`library.orient2d_first_test` check the routes, the value hashes the values,
and `library.first_filter_forms` the two forms of the first filter of
`insphere` against each other.

Not arithmetic:

- The constants are compile-time values. Each is checked against the formula
  `exactinit()` uses and against the globals of the pristine build.
- `fast_expansion_sum_zeroelim` does not load `e[elen]` / `f[flen]`. The 1996
  code loads that element (one past the end) and never uses it. The comment
  on the function in `src/predicates.cpp` states the invariant; the
  `library.expansions` test compares every output component with the 1996
  routine's.
- `shewchuk_orient2d()` starts on a 64-byte boundary
  (`SHEWCHUK_ALIGNED_ENTRY`, an attribute on its definition, for GCC and
  clang). Where code lies, not what it is: with Apple clang 21 and LLVM 22
  the library's object is byte for byte the one without the attribute, and
  with GCC 16 every function has the instructions it has without it. The
  reason is speed ([benchmarking.md](benchmarking.md#link-placement)).
- The two products of the integer stage by a factor of ten limbs,
  `mul_out_of_line<5, 10>()` and `<10, 10>()`, start on a 512-byte boundary
  with clang on arm64 (an attribute on two explicit specializations in
  `src/integer_stage.h`, each of which is the one line of the template it
  specializes). Where code lies, not what it is: the assembly that Apple
  clang 21 and LLVM 22 write for the library differs from that of the
  revision before in the two alignment directives and in nothing else, the
  machine code of every function is the same word for word, and for every
  other compiler and target the source is what it was after preprocessing
  (GCC 16's object is the same byte for byte). The reason is speed
  ([benchmarking.md](benchmarking.md#two-loads-256-bytes-apart)).
- With clang `shewchuk_insphere_sign()` starts on a multiple of 32 bytes
  and the other three `shewchuk_<name>_sign()` on a multiple of 16
  (`SHEWCHUK_ALIGNED_INSPHERE_SIGN`, `SHEWCHUK_ALIGNED_SIGN`), and
  `shewchuk_orient2d_sign()` is defined behind the other three. Again where
  code lies and not what it is: every function but those four has the
  instructions it has on `main`, where the four are in the order of the
  header and have no such attribute (compared function by function with
  Apple clang 21 and LLVM 22, for arm64 and for x86-64, and with GCC 16 for
  arm64, which gets no attribute; the four differ in their conversion,
  which is this change). The reason is speed
  ([benchmarking.md](benchmarking.md#the-sign-returning-functions)).
