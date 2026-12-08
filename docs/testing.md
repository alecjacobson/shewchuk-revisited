# Testing

The exactness suite. Its rule: every sign an implementation returns equals the
sign computed by an exact oracle, on a corpus that provably reaches every stage
of every predicate.

## Run it

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 10
ctest --test-dir build --output-on-failure -j 4
```

That is the quick tier; `ctest --test-dir build -N` lists its tests (a few
of them are not registered with MSVC). It takes about a minute in an
optimized 64-bit build: from half a minute to two minutes with `-j 4` on the
hosted runners of the CI, which differ that much from each other and from
one run to the next. A 32-bit, an unoptimized or a sanitizer build takes
several times as long. No test process uses more than a few MB of memory:
the corpus is generated as a stream and never stored.

Options:

| CMake option | Effect |
|---|---|
| `-DSHEWCHUK_DEEP_TESTS=ON` | also registers the deep tier (`deep.*` tests, up to 20x the cases, a few minutes) |
| `-DSHEWCHUK_REQUIRE_GMP=ON` | configuration fails if GMP is missing, instead of skipping the GMP cross-check |
| `-DSHEWCHUK_BUILD_COMPARATORS=ON` | downloads and builds third-party exact predicates and registers the `comparator.*` tests ([comparators.md](comparators.md)) |
| `-DSHEWCHUK_SANITIZE=address,undefined` | builds the library and the tests (not the pristine reference) with these sanitizers; `thread` for ThreadSanitizer |
| `-DSHEWCHUK_BUILD_FUZZER=ON` | a build tree for fuzzing: also builds the libFuzzer target `fuzz_predicates` ([Fuzzing](#fuzzing)). Needs LLVM's clang. The tree is built with AddressSanitizer and UndefinedBehaviorSanitizer unless `SHEWCHUK_SANITIZE` names other sanitizers, or `none` |
| `-DSHEWCHUK_FLAG_SCAN=ON` | also builds the library once more for every floating-point option of the fast-math family, with the option behind the project's own, and registers `build.flag_scan`, which compares what those builds return with the shipped library, the oracle and the contract for coordinates that are not finite ([building.md](building.md#options-behind-the-projects-own)). Up to 78 more compilations of `src/predicates.cpp`; a Release build without sanitizers |
| `-DSHEWCHUK_COVERAGE=ON` | a build tree for the source-coverage gate: the two objects of the shipped library, and nothing else, with clang's source-based coverage ([Source coverage](#source-coverage)). Needs clang with the `llvm-cov` and `llvm-profdata` of its version; not together with `SHEWCHUK_SANITIZE` or `SHEWCHUK_BUILD_FUZZER` |

GMP (`libgmp-dev`, `brew install gmp`) and Python 3 are optional; they enable
two extra cross-checks of the oracle.

## What the tests are

| Test | What it proves |
|---|---|
| `reference.sha256` | `reference/predicates.c` is the pinned 1996 file (also checked at configure time) |
| `reference.symbol_prefix` | every external symbol of the reference library has the `shewchuk_ref_` prefix |
| `oracle.unit` | the big-integer arithmetic and the oracle's signs on hand-computed cases; sign convention equals the reference's; two determinant formulations agree on the corpus |
| `oracle.gmp_crosscheck` | the oracle agrees with an independent GMP rational oracle on the corpus (skipped without GMP) |
| `oracle.python_crosscheck` | the oracle agrees with Python `fractions.Fraction` Gaussian elimination on a sample |
| `stages.coverage` | every stage (A0, A, B, Bx, C, D) of every predicate decides at least 2% of its cases; prints the stage table |
| `differential.reference` | the reference has zero sign mismatches against the oracle, and its value hash equals the recorded one |
| `differential.reference_staged` | the instrumented build returns bit-identical values |
| `negative_control.fp_contract` | the same file built with `-O2 -ffp-contract=fast` IS caught returning wrong signs (skipped where the compiler has no such mode). On x86-64 it is built with `-mfma -mno-avx2`: when clang may use AVX2 its contracted code returns different values but no wrong sign on the corpus, which only the value hash sees. For the same reason clang builds it with `-mtune=apple-m1` on arm64: tuned for another core, as by default on Linux, its contracted code changes values and no sign (issue #65). For 32-bit Arm and for s390x, the targets of the cross legs, it is built where the build's flags give the compiler a fused multiply-add to contract to (s390x always; 32-bit Arm with VFPv4), and with GCC it returns wrong signs there too: 125,081 on the quick corpus in the armv7 leg ([Other targets](#other-targets)) |
| `negative_control.default_flags` | the same file built with `-O2` and no floating-point flag at all IS caught returning wrong signs. GCC only (its GNU dialects imply `-ffp-contract=fast`); skipped for other compilers, whose defaults have not been seen to change a sign. On x86-64 the file is built with `-mfma`, as `-march=x86-64-v3` or `-march=native` would, and the test is skipped on a CPU without FMA. For 32-bit Arm and for s390x it is built where the build's flags give the compiler a fused multiply-add |
| `negative_control.fast_math` | the same file built with reassociation allowed and contraction off IS caught returning wrong signs, on a quarter of the quick corpus: `-O2 -fassociative-math -fno-signed-zeros -fno-trapping-math -ffp-contract=off` for GCC and clang, `/fp:fast` with `#pragma fp_contract(off)` for MSVC. This is the part of the fast-math family that is not contraction. The strict build must be exact on the same cases. It also prints whether `exactinit()`, compiled with the same flags, still computes the 1996 constants: it does with GCC and clang, and with MSVC it computes an `epsilon` of 2^-54 instead of 2^-53, so that control has error bounds that are too small as well. In an MSVC Debug build, where `/fp:fast` changes nothing, the test reports itself as skipped |
| `negative_control.fast_math_without_fma` | the object code of that build contains no fused multiply-add, so what the control shows is not contraction: with GCC and clang it is reassociation alone, with MSVC it is `/fp:fast` without contraction, the `epsilon` of the row above included (skipped as `library.no_fma` is) |

Tests of the library (`src/predicates.cpp`):

| Test | What it proves |
|---|---|
| `differential.library_expansion_only` | the library built without the integer stage in front of its stages of 1996 and without its input-domain guard is a refactoring of the 1996 code as far as the library has it: zero sign mismatches, and every value equals the reference's bit for bit wherever the reference decides in a stage the library has, which is every case of `orient2d` and every case of the other three predicates that the reference decides in A, B, Bx or C, at any width (in this build every case the first filter leaves open reaches those stages, not only the wide ones). Where the reference decides one of the three in its stage D, the value is exactly -1.0, 0.0 or +1.0, the oracle's sign: that build asks the integer stage there, as the library does (`differential --stages-of-1996`) |
| `differential.library` | the shipped library: zero sign mismatches against the oracle, and every value is the one the integer-stage contract fixes (below); the value hash equals the recorded library hash |
| `differential.library_hooked` | the same for the library's test-only build |
| `differential.library_portable` | the same, with the same hash, for the library built without compiler extensions (`SHEWCHUK_INTEGER_STAGE_PORTABLE`): the integer stage's portable 64x64->128 multiplication (the one compilers without a 128-bit integer use), and stages B and C of `orient2d` in scalar code instead of the compiler's two-lane vector type |
| `library.stages` | every stage of the library decides enough cases: at least 2% for the stages before the integer stage and for the integer stage, at least 0.5% (and 200 cases) for the stages behind it, which only inputs too wide for the fast tiers of the integer stage reach, and as many for the wide tier behind stage C of `orient3d`, `incircle` and `insphere`; stage D of those three decides none. Every single case is decided by the stage it must be decided in: the reference's stage, or the integer stage if the reference's stage comes after it and the case's width is at most 317, or the integer stage, in its wide tier, if the reference's stage is one the library has not (stage D of the three). The wide tier decides no other case of the corpus. For orient2d the library has one first test where the reference has two (A0 and A); a call that test decides is counted as A0 if its two products have opposite signs or one is zero, the class the reference decides in A0, and as A otherwise. **The input-domain guard is never in the way of the corpus**, which is inside the range of the 1996 paper: every case the reference decides in its first test is decided by the library's first test with its guard holding (exceptions, with the reference's value: `orient2d` with two zero products, which leaves by a branch of its own, and `insphere` with every coordinate below 2^-100, or with coordinates that span more than 253 bits, whose first filter is confirmed by the domain check; within each of these two classes that must stay the exception: at most one in 4 of the first kind and one in 100 of the second, counted against the cases of that class the reference decides in its first filter), every case is inside the floating-point domain, and the wide tier decides none |
| `integer_stage.unit`, `.portable`, `.checked`, `.checked_portable` | the integer stage on its own (`tests/test_integer_stage.cpp`), in four builds: default and portable limb arithmetic, each with and without run-time verification of the proof's bounds. See below |
| `integer_stage.widths` | the bit widths of `docs/proofs/integer-stage.md`, re-derived with exact integers by `tools/integer_stage_widths.py`, agree with the formulas in `src/integer_stage.h` and fit the limbs of every tier, and for every width a finite input can have the number of limbs the wide tier works with holds every intermediate |
| `library.orient2d_first_test` | the library's first test of orient2d on 331776 combinations of special products the corpus does not contain (zeros of both signs, equal and opposite products, subnormal, huge, overflowed to infinity): the exact sign on every one; inside the window of the test's guard, and for two zero products, the reference's value in the reference's stage; outside the window the first test decides nothing by itself. The 1996 code is wrong on thousands of these |
| `library.filter_soundness` | at every evaluation of a floating-point filter in the shipped flow (stages A, B and C of each predicate, and the second evaluation of `orient2d`'s first test for calls outside its window; stages B and C of `orient3d`, `incircle` and `insphere` stand behind the integer stage and are evaluated only on calls more than 317 bits wide) the estimate is within what the filter's error bound allows of the exact determinant, compared without rounding: on the whole corpus; on a slice of it rescaled over the whole exponent range, where the check applies only to the evaluations the library trusts; and on constructed inputs (`tests/filter_extremes.h`) that need 0.81 to more than 0.9999999 of the bounds of the first filters and of `orient2d`, and 0.15 to 0.75 of the bounds of stages B and C of the other three, each of which must still need the share recorded with it. And every stage decides on the values that are checked: inside the floating-point domain "this stage decided the call" is exactly the comparison of the estimate and the bound its hook recorded, `>=` or `>` as the source has it, which an input whose estimate equals its bound tells apart for each of the thirteen comparisons. Prints how much of its bound each filter needs. See [The filters and their error bounds](#the-filters-and-their-error-bounds) |
| `negative_control.filter_soundness` | that check IS failed, for every one of the twelve filters, by a test-only build in which the leading factor of every error-bound constant is too small: a little for the first filters and for `orient2d`, 2.9999999 for 3, 1.999999999999 for 2 and 7.24 for 9 (`orient2d` A, B, C), 6.99992 for 7 (`orient3d`), 9.97 for 10 (`incircle`), 14.9 for 16 (`insphere`); and by as much as the constructed inputs of the shipped flow can tell for stages B and C of the other three, 1.99 for 3 and 4.8 for 26 (`orient3d`), 2.99 for 4 and 6.1 for 44 (`incircle`), 2.84 for 5 and 10.6 for 71 (`insphere`). Run on the constructed inputs only. What must not be zero is the counter that the test above requires to be zero |
| `library.filter_extremes_search`, `library.filter_extremes_refine` | the search that found the constructed inputs (`tests/search_filter_extremes.cpp`) still runs, from its skeletons and from the rows of the table, and no input that it evaluates with the exact determinant violates a filter's claim: any of them, not only the ones a search ends with. (Under two of its three objectives the search does not evaluate an input exactly if the filter certifies on it.) Short runs (a second or two); the table itself comes from longer ones, whose command lines are in `tests/filter_extremes.h` |
| `negative_control.filter_extremes_search` | the second of those runs IS failed by the search built against the library of `negative_control.filter_soundness`: it reports violated claims, and the control passes only if one of them is on an input that is not the last of its search |
| `library.orient2d_forced_stages` | every stage of `orient2d` on every case: stage D as the sole decider returns the oracle's sign; stages B, Bx and C, which the force-stage switch of the test-only build makes see every case, decide only with the oracle's sign and stay within what their error bounds allow, and the first test and stages B and C report "would decide" exactly if the estimate and the bound they recorded pass the comparison. Outside the floating-point domain, where no stage is entitled to decide, stage D alone is wrong on about half of the cases |
| `library.orient2d_stage_d` | the three sums of stage D of `orient2d`, `D = ((B + u) + u') + u''`, against the proof of the sign that the stage returns ([proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md); issue #153). The test-only build keeps the seven expansions of the stage, and the stage is run as the sole decider on every case of `orient2d` of the corpus, on 100,000 cases of three points near a line that are spread over up to 60 binades, on 50,002 cases of two equal points and a third that is many binades away, whose determinant is zero, and on eight inputs that a search found. On every evaluation, without rounding: the nonzero components of `B`, `u`, `u'` and `u''` are nonadjacent and in order; `C1`, `C2` and `D` are in order of increasing magnitude, nonoverlapping, and of the shape (S) of the proof; each sum adds up to its operands, `B` to the determinant of the rounded differences and `D` to the determinant; each result is, component for component, what the algorithm of the proof gives for its operands, with every roundoff verified and the lemma of the proof holding at every addition; the stage returns the last component of `D`, which has the oracle's sign; no array is written past its end. The routine itself is also called on 100,000 pairs of expansions of the shape (S) with adjacent components in both, where the proof has the least room. It requires that some `C1`, `C2` and `D` are NOT strongly nonoverlapping, which the paper's Theorem 13 says cannot be. The cases of two equal points are there for the sign: a routine that merges its operands in the wrong order returns the right sign on every other input of the test, from expansions that are out of order, and a nonzero value for a determinant of zero on more than a quarter of these. [The sums of stage D of orient2d](#the-sums-of-stage-d-of-orient2d) |
| `expansions.toy_formats` | the statements of that proof in formats of 4 and of 5 significand bits, where everything in a window can be enumerated: integers for numbers, a rounding of its own, the library's routines ported statement by statement; standard library only, nothing of the library. Every pair of expansions of the shape (S) with up to three components in a window of 7 bit positions (4.0 and 4.8 million sums): the sum has the shape (S), is exact, and the lemma holds at every addition, as does the bound on the exact sum of an addition that the three cases of its proof have in common; one fixed instance per format at which that bound is attained, which is where the proof has no room and which those windows do not hold; every chain of three sums whose four operands are nonadjacent expansions of up to four components in such a window (3.2 and 3.1 million sums); the error-free transformations; `Two_Two_Diff`; zeros among the components of an operand. The search finds the sums of two nonadjacent expansions that are not strongly nonoverlapping (2,124 and 4,452), which is the refutation of Theorem 13 |
| `negative_control.expansions.toy_formats` | the checks of the row above DO fail where a hypothesis of the theorem is taken away: with ties rounded away from zero (sums of nonadjacent expansions without the shape (S)), with operands that are nonoverlapping and no more, and with operands that have runs of adjacent powers of two (sums that overlap, and additions at which the lemma fails); `Fast_Two_Sum` with the smaller operand first is not exact, and `Two_Two_Diff` of adjacent pairs is not nonadjacent; and with one bit more in the smallest component of the instance at which the bound is attained, the exact sum of an addition is beyond the bound, its roundoff is twice what the lemma allows, and the sum overlaps |
| `library.orient2d_stage_b_estimate` | stage B of `orient2d` returns the double that the 1996 `orient2dadapt()` returns on inputs for which adding the four components of its expansion in the other order gives a different one. Only a forced stage B sees such inputs: behind a first test that did not certify, the expansion has at most two nonzero components, which the test also checks |
| `library.forced_stages.<predicate>` | every stage of `orient3d`, `incircle` and `insphere` on every case, one test per predicate: the first filter, the integer stage where it is asked first, and stages B, Bx and C, which the force-stage switch of the test-only build makes see every case of the corpus (in the shipped flow B, Bx and C see only what is more than 317 bits wide and what the first filter leaves open), decide only with the oracle's sign; the estimates of B and C are within what their error bounds allow of the exact determinant; each reports "would decide" exactly if the estimate and the bound it recorded pass the comparison, `>=` for B and C, which a tie for each of the six tells from `>`; and the call that all of them pass on returns exactly the sign. The expansion that stage B sums is checked against the derivation of its claim, link by link, in exact arithmetic ([proofs/stage-b-expansions.md](proofs/stage-b-expansions.md)): in order of increasing magnitude and of the shape the lemma needs, adding up to the determinant of the rounded differences, its estimate within (20/7)ε of that, and that within what the rounding of the differences and of the permanent allows. No array of stage B is written past its end. Inside the floating-point domain constructed inputs fill the arrays as far as two searches found inputs to (23 of 24, 66 of 96 and 274 of 1152 components of the last array), and one constructed input of `orient3d` needs 0.978 of the bound of stage B. Outside the domain, where no stage is entitled, stages B and C forced onto a call decide with a wrong sign on a quarter of the cases (almost always a zero estimate against a zero bound), and every array is written to its last component, which the test requires: an array that is one component too small is written past its end there. What the test does not show (the constants of stage C; an input near the bound of stage B of `incircle` and `insphere`) is in [The stages of 1996 behind the integer stage](#the-stages-of-1996-behind-the-integer-stage) |
| `library.small_stack` | the deepest calls of the shipped library run on a thread whose stack is 96 KiB: for each predicate a case at the widest width of its floating-point domain that passes stages B and C and ends in the wide tier (`orient2d`: in stage D), and a case 2098 bits wide that the wide tier decides with all 33 limbs; both forms of the predicate, the oracle's sign. The size is 1.78 times the largest chain of frames that `tools/budgets.json` records below an exported function (55,236 bytes, below `shewchuk_insphere_sign()` with clang 21 for 32-bit x86); with the stage D of 1996 the same calls used 233 KB. Where the platform lets a thread run on memory of the program's (POSIX), the test first measures how much stack the calls write to (33 KB with Apple clang) and fails with that number, compared with 96 KiB, instead of overrunning a stack. 96 KiB in an optimized build without sanitizers for x86 or arm64, whose frames the budget gate records; 512 KiB anywhere else, and the test then says that its size is not the tight one. Where the C library refuses a stack that small, the thread gets the smallest it gives, and the test prints it: 128 KiB on Linux for arm64 (glibc's `PTHREAD_STACK_MIN` there), which is also what Windows makes of 96 KiB. Skipped, with a message, where the test knows no way to set a thread's stack size, where the platform refuses the size or the thread, and, with the tight size, where the smallest stack of a thread is above 128 KiB. [Where it runs](#the-small-stack-where-it-runs) |
| `library.first_filter_forms` | the two forms of the first filter of `insphere`, on pairs of doubles and scalar ([exactness.md](exactness.md#differences-from-the-1996-code)), return, decide and record the same, bit for bit: the test-only build of this target against a second one with the other form, on the corpus, on a slice of it at every exponent of the format, on the constructed inputs of the filter tests and on families that give every point and every axis a role of its own. Compared on every call: the value, the deciding stage, the path, the evaluated filters, and every recorded estimate and error bound. It fails if the two builds have the same form, or if the cases do not reach a certified call, a failed guard inside and outside the floating-point domain, a call behind the filter and an estimate that is not finite. See [below](#the-two-forms-of-a-first-filter) |
| `negative_control.first_filter_forms` | the same comparison IS failed, on most cases, when the second build is given each case with two coordinates exchanged |
| `library.input_domain` | **the exact sign for every finite input.** See below |
| `library.filter_guard` | the guard of the first filter of `orient3d`, `incircle` and `insphere` at run time, on its own: `holds()` and `holds_for_squares()` of `src/filter_guard.h`, called directly, return what step 2 of Theorem 1 of [proofs/input-domain.md](proofs/input-domain.md) says the guard is. The statement is made on the exponents of the doubles, without the bit arithmetic of the header, and with the floors and the powers of D of the proof's table restated: the guard is never true for an error bound below the floor; never true with a coordinate at or beyond 2^(j - 1) or a lifted coordinate at or beyond 2^(2j - 1), which is all the theorem needs of the two functions; true wherever the header says it is, so that the guard is not stricter than the one that was derived; and the same whatever the position of a value among the arguments. For every exponent an error bound can have, each with four fractions, and for the smallest and the largest double of the eight binades around the limit: 5.4 million evaluations, and no call of a predicate. `third(q)` is floor(q / 3) for every q an exponent field can give, which the header asserts at compile time. No `static_assert` evaluates the two functions, and the tests that call the predicates have no input on which a limit that is one binade too high returns a wrong sign ([mutation.md](mutation.md)) |
| `negative_control.filter_guard` | those checks ARE failed by five wrong guards written in the test, each the guard as the theorem states it with one thing wrong, and each by exactly the checks it is wrong about: a floor one binary order of magnitude lower is true below the floor and beyond the limit; a power of D one lower, and values halved before they are compared (a limit one binade too high), are true beyond the limit; a floor one higher, and values doubled (a limit one binade too low), refuse what the guard must accept. The guard as the theorem states it passes every check. The control does not call the header: it is about the checks, and it passes whatever the header is |
| `library.fp_environment.<mode>` | what the predicates do when the caller has changed the floating-point environment, one test per mode: `default`, `round_up`, `round_down`, `round_toward_zero`, `flush_to_zero`, `denormals_are_zero`, `flush_to_zero_and_denormals_are_zero`. The integer stage called alone is exact in every mode; the 1996 code is caught returning wrong signs under directed rounding; six fixed known-wrong calls are pinned, among them one per predicate that returns the opposite nonzero sign under flush-to-zero. A mode this test has no way to set on the platform is reported as skipped; a mode it sets and that does not show is a failure on x86, arm64 and MSVC for x86-64. See [below](#the-floating-point-environment) |
| `library.fp_environment_function.<what>` | `shewchuk_fp_environment()`, the exported function that reports the floating-point environment of the calling thread, returns exactly the bits of the environment it is called in, and 0 before and after: one test per environment, set by the code of the test above. `default`; the six other modes of the test above; `traps` (each exception made to trap, and all of them); `alternate_handling` (arm64: `FPCR.FIZ`, `FPCR.AH`, `FPCR.NEP`); `combined` (a rounding mode, flush-to-zero and a trap at once); `register_rounding` (the rounding mode changed by one write to the control register, in the function that asks: on x86 `MXCSR` alone, without the x87 control word); `threads` (two threads in different environments at the same time). The function writes nothing (the thread's control and status registers are the same before and after each call, made once with every exception flag raised and once with none raised), and the environment is the default one again afterwards. An environment the test cannot set on the platform is reported as skipped; one it sets and that does not show is a failure where the way of setting it is known to work. On s390x, 32-bit Arm and WebAssembly, where the shipped library's function is its fallback code, it must return what `.portable` (the next row) returns, in every environment the test can set there: never 0. See [below](#the-function-that-reports-the-environment) |
| `library.fp_environment_function.portable` | the same for the code that the function is on a target whose control register the library cannot read (`src/fp_environment.cpp` compiled a second time, with `SHEWCHUK_FP_ENVIRONMENT_PORTABLE`): it never returns 0, always sets `SHEWCHUK_FP_UNKNOWN`, and sets the rounding bit where the rounding mode is not the default |
| `library.fp_environment_function.lto_fast_math_caller`, `.lto_fast_math_caller_portable` | the same for a caller compiled with `-O3 -ffast-math` (MSVC: `/fp:fast`) and link-time optimization, against the function, and against its portable code, built with those flags in front of the project's and for link-time optimization, in a program linked with the fast-math flags (with clang and MSVC that is what a consumer with those flags and interprocedural optimization gets; with GCC it is more than such a consumer gets since issue #126, because the shipped library, this file of it too, is not compiled for link-time optimization there, and these copies are): the read of the environment is not computed at compile time and not merged with an earlier one when the function is inlined into such a caller (skipped if the toolchain has no link-time optimization) |
| `library.fp_environment_function.fast_math_start_up` | in that program, the function reports the flush-to-zero that the start-up code of a program linked with `-ffast-math` enables, before the test has changed anything (`crtfastmath.o`, which GCC and clang link on Linux). Skipped where the program starts in the default environment: macOS, MSVC |
| `negative_control.fp_environment_function` | those checks ARE failed by a function that returns 0 in every environment, which is what a read computed at compile time amounts to |
| `negative_control.fp_environment_function_clears_flags`, `negative_control.fp_environment_function_raises_flags` | the check that the function writes nothing IS failed by the library's function followed by a store that clears the raised exception flags, and by the same followed by a store that raises them: functions that return the right bits and do not only read. Each control passes only if that check fails with the flags in the state that shows the write (raised for the first, not raised for the second), does not fail in the other state, and no other check fails |
| `library.expansions` | `fast_expansion_sum_zeroelim`, `scale_expansion_zeroelim` and `estimate` return the same components as the reference's routines on random and adversarial expansions, up to the largest lengths any predicate uses |
| `library.constants` | the compile-time constants equal the globals `exactinit()` computes, their formulas and their documented bit patterns |
| `library.api`, `library.api_c` | the public headers from C++ and C, including the opt-in 1996 names; both forms of every predicate (the double with the exact sign, and the sign as -1, 0, +1), `SHEWCHUK_SIGN_NOT_FINITE` for a NaN or infinite coordinate, and `shewchuk_fp_environment()` returning 0 in a thread that has changed nothing (which it does where the library reads the control register: x86 with SSE2 arithmetic and arm64. On any other target the function never returns 0 and these two tests fail by construction, as does `library.fp_environment_function.*`. Except on the three targets that the CI builds with that fallback code, s390x, 32-bit Arm and WebAssembly (`tests/fp_environment_target.h`): there the two tests require `SHEWCHUK_FP_UNKNOWN`, which is what the function must say where it cannot tell: [Other targets](#shewchuk_fp_environment-on-these-targets)) |
| `library.sign_of_result` | the conversion behind the sign-returning functions (`sign_of_result()` of `src/predicates.cpp`, reached through the test-only build) returns +1, -1, 0 or `SHEWCHUK_SIGN_NOT_FINITE` as the contract says for every class of double: normal numbers of both signs, both zeros, subnormal numbers, the largest and the smallest magnitudes, both infinities, quiet and signalling NaNs with either sign bit and several payloads, and every exponent field with both signs and 32 significands (135,200 values; a predicate returns only some of these classes). The expected int is computed twice in the test, from the bit pattern and by the chain of comparisons that the function used to be for every compiler, and the two must agree. The four `shewchuk_<name>_sign()` return it on fixed calls with every outcome. `deep.library.sign_of_result` compares the conversion with both on 2^32 bit patterns (both signs, every exponent field, 2^20 significands each) and on the values the predicates return for more than ten million cases of the corpus generators |
| `negative_control.sign_of_result` | those checks ARE failed by three wrong conversions, each in exactly the classes of double it is wrong for: a NaN reported as zero (`(x > 0) - (x < 0)`), -0.0 reported as negative, and the two signs exchanged |
| `library.threads` | several threads calling the predicates get the single-threaded values |
| `library.metamorphic.<predicate>` | relations between results that hold exactly and need no oracle, one test per predicate: every permutation of the points multiplies the sign by the sign of the permutation; exact transformations of the coordinates (a power of two up to the largest exponent and down into the subnormal range, an exchange of axes, negated axes, a translation that is exact for the case) change the sign as the determinant says; inputs that are zero by construction return zero, also transformed; one predicate against another (`orient3d` against `orient2d`, `insphere` against `incircle`, `incircle` against `orient3d` on the paraboloid, `incircle` and `insphere` against the side of a known circle or sphere); the sign-returning functions against the value-returning ones; the C interface against the C++ one. On every case of the corpus and on constructed cases from the whole format. No violation is allowed; every relation must have compared at least a minimum number of calls; the inputs must be the recorded ones (a hash of every case and of every compared input, so that the test makes the same comparisons with every compiler; recorded for the corpus of `tests/corpus.h`, and with another corpus the test fails and prints what to record); every translation that was found exact must have been applied; and the test-only build, which is asked which stage decided every fourth comparison, must return the shipped library's value on those. `deep.library.metamorphic.<predicate>` repeats it on the deep corpus. See [Relations that need no oracle](#relations-that-need-no-oracle) |
| `negative_control.metamorphic` | those relations ARE violated, every one of them for every predicate, by the same determinants evaluated with the Leibniz formula in double arithmetic |
| `negative_control.metamorphic_scale_1996` | the relation that scales a case to the largest exponent and into the subnormal range IS violated by the pristine 1996 code, for every predicate |
| `negative_control.metamorphic_negated` | the library with every sign negated violates the four fixed calls whose sign the header states, and no relation between two calls: that is the limit of what such relations can see |
| `metamorphic.draw_order` | no statement of the sources of those tests (`tests/metamorphic_cases.h`, `tests/metamorphic_cases.cpp`, `tests/test_metamorphic.cpp`) makes two draws from a random stream in an order that C++ leaves to the compiler: two operands of an operator, two arguments of a call. The recorded hashes see such a pair only where two compilers choose differently. `tools/check_draw_order.py` reads the text; registered where there is Python 3. See [Relations that need no oracle](#relations-that-need-no-oracle). (`tests.draw_order`, below, reads these three files too, among all the others) |
| `negative_control.metamorphic_draw_order` | that check reports each of 39 snippets it must report (the two lines that stood in those sources among them, and the statements that stood in `tests/test_integer_stage.cpp`, `tests/test_input_domain.cpp`, `tests/search_filter_extremes.cpp` and `tests/fuzz/fuzz_case.cpp`), none of 35 whose order is fixed, most of them written in the sources, fails on 3 that it cannot read, and on four sets of files takes a name for a stream only where it is declared as one or in a file that includes the declaration, knows a function whose body draws by its name in another file, and knows the second stream class |
| `tests.draw_order` | the same check for every C++ source of the tests and of the benchmarks: no statement of `tests/*.cpp`, `tests/*.h`, `tests/fuzz/` and `bench/` (the directories are read when the test runs, 78 files now) makes two draws from a random stream in an order that C++ leaves to the compiler. See [The order of random draws](#the-order-of-random-draws) |
| `negative_control.tests_draw_order` | that check, on the same files and two statements planted among them (two draws in two arguments of one call; one stream handed to both operands of a sum), reports those two statements and nothing else |
| `library.symbols` | the library exports the four `shewchuk_` predicates, each in its two forms, `shewchuk_fp_environment`, and nothing else (9 symbols) |
| `library.budgets` | what the shipped library costs besides time is what `tools/budgets.json` records for this compiler, each number between its floor and its budget: the code size of each object of the archive, the sixteen largest stack frames by rank (so that a frame that grows on no deepest chain is seen), the frame each exported function sets up itself, and the deepest chain of frames below each, which on x86-64 outside Windows includes the 128 bytes of the red zone; and the exported functions, the names the public header declares, its macros and the symbols outside the library that its code refers to are exactly the recorded ones. The chains are bounds only without recursion, calls through pointers and functions whose address is taken, so each of those fails the test as well, and so does an external object in the archive that is not recorded. The numbers are compared in a Release build without sanitizers that is not a coverage tree; any other build prints its numbers and reports itself as skipped. The header is compared in every build, and the exported functions in every build without sanitizers: there a difference fails the test whatever the build type. A Release build with a compiler that has no entry is skipped too, except where `SHEWCHUK_BUDGETS_REQUIRED` is set, as in the CI workflow: there it fails, so that an updated runner image cannot switch the gate off. A coverage tree (`-DSHEWCHUK_COVERAGE=ON`), whose library carries counters and whose build measures no frames of it, is skipped there too, with or without an entry for its compiler; a tree that says it is one and whose library has no counters (configured with the option and not built since) fails. Not run by the mutation harness, where a mutant of another size would count as killed. For an architecture whose assembly the tool does not read (it reads that of x86 and of arm64; not that of 32-bit Arm and of s390x) no frame is measured, and the sizes of the code and the symbols are compared; for WebAssembly, whose objects the tool does not read, the test reports itself as skipped. See [budgets.md](budgets.md) |
| `negative_control.budgets` | the same measurement IS able to see what it looks for, and the gate to fail: on a library in miniature built with the library's flags (`tests/budgets/control.cpp`) it finds the planted frame of 100,000 bytes, a function that takes nothing from the stack but its return address, a function that calls nothing and keeps 48 bytes of locals below the stack pointer where the ABI has a red zone (its frame is then the return address alone, the tool must see the reach, and its chain must count 128 bytes; on a target without a red zone no function may be seen to reach below the stack pointer), the chain below the entry frame by frame, a call through a pointer in a register (also where it is a tail call, in the assembly a jump through a register like the dispatch of a `switch`, which it must not report), a call through a pointer kept in a variable, of the library or outside it, a call of a function that is defined nowhere among the symbols outside the library, an address taken and a recursion; and against budgets that are too small, too large, for other symbols or for another header, and on a frame of 8 KB in a function that no chain passes, the gate fails, each time on the row in question. Skipped where the frames are not measured (a sanitizer build; an architecture whose assembly the tool does not read; WebAssembly) |
| `budgets.report` | the generated parts of [budgets.md](budgets.md) and of [building.md](building.md) are what `tools/budgets.py report` makes of `tools/budgets.json` and of `bench/results`; every floor and budget of the file is what its policy gives for the recorded number, and every note still applies to a recorded number |
| `budgets.tool` | the readers of `tools/budgets.py` (stack-usage records of clang and GCC, assembly of arm64 and x86 with what it addresses below the stack pointer and what it calls through a pointer, archives, unwind information and relocations of MSVC's objects, declarations of a header) and the rules of the gate and of `record`, on made-up input (`tools/test_budgets.py`); also that the mutation harness leaves the gate out, and the tests of the coverage list with it |
| `library.entry_alignment` | `shewchuk_orient2d()` starts on a 64-byte boundary in a linked program: the test reads the address the function has in its own process, for the shipped library and for the three test-only builds of the same source (four placements, because without the attribute a linker still puts one entry in 16 on such a boundary, one in 4 with GCC). Not exactness: where that entry lies decided whether a call takes four cycles or five ([benchmarking.md](benchmarking.md#link-placement)). Skipped where the compiler has no attribute that aligns a function (MSVC) and in a sanitizer build, which may put data of its own in front of a function's entry; and for WebAssembly, where a function has no address (a pointer to one is an index into a table). On 32-bit Arm the lowest bit of a pointer to a function says which instruction set the function is in and is not part of the address: the test takes it off |
| `library.entry_alignment_lto` | the same for the copies of the library that `library.lto_fast_math_caller` and its negative control use (one of them with a consumer's `-O3 -ffast-math` in front of the project's flags; both with link-time optimization, except that with GCC the first of them is an ordinary object since issue #126: it is given the project's `-fno-lto` behind its other options, as the shipped library is, so with GCC the one copy that this test's link still optimizes is that of the negative control), linked into the test by a link-time-optimized link: the alignment is a property of the source and survives both (also skipped if the toolchain has no link-time optimization) |
| `library.sign_entry_alignment` | with clang, `shewchuk_insphere_sign()` starts on a multiple of 32 bytes and the other three `shewchuk_<name>_sign()` on a multiple of 16: the same program reads their addresses in the shipped library, in the hooked build and in the portable one (twelve placements). Not exactness either, and not a matter of what these four functions cost: with those two alignments and `shewchuk_orient2d_sign()` defined behind the other three, the four take up the bytes they took up before their conversion was rewritten, so that the slow stages, which clang emits behind them, lie where they lay ([benchmarking.md](benchmarking.md#the-sign-returning-functions)). The test holds the two attributes, not that property, which is one of today's code with two compilers on arm64: the two numbers were others before the first filter of `insphere` in front of the four functions was rewritten, and have to be chosen again when that code changes again. Skipped with every other compiler, which promises nothing here, and in a sanitizer build |
| `library.row_alignment` | clang on arm64, where the source aligns: the two products of the integer stage by a factor of ten limbs (`mul_out_of_line<5, 10>`, `<10, 10>`) start on a 512-byte boundary in a linked program, and no link of the library can give the two loads of their loop addresses which differ in bit 8 and bit 9 and in no other bit. `tools/check_row_alignment.py` reads the symbols (`nm`) and the disassembly (`objdump`) of a small program that contains the shipped library and nothing else of the project, after running it. The addresses are those of that one link, and what the object asks for is not read: an alignment that was weakened to less than 512 bytes fails the test only where the link leaves a product off a boundary (with 256 bytes: each product in about one link of two). Not exactness: on the Apple M4 the rows of such a product ran one after the other at such addresses and at no others, 9% on `orient3d` with wide exponent ranges in one link out of four ([benchmarking.md](benchmarking.md#two-loads-256-bytes-apart)). The script lists the pairs of loads 256 or 768 bytes apart in the loops of the other multi-limb products too, with their instructions; on macOS, where that processor is and a function can be measured, one of them fails the test wherever its product lies (nothing in the source holds it there), on other systems it does not (clang 18 for arm64 Linux has two in its 10 x 15 product). The script cannot know whether a pair costs anything (the relation of the two addresses is necessary, not sufficient), so a failure for another product means that the product has to be measured; who does that, and how the product is named meanwhile so that the test passes, is under [When `library.row_alignment` fails](benchmarking.md#when-libraryrow_alignment-fails). Registered in every build, and reported as skipped, with the reason, where it cannot run: with another compiler or for another target (the source does not align there), in a sanitizer build, in a coverage tree (the counters change the code of the products: LLVM 22 then has such pairs in four of them), and where Python, `nm` or `objdump` is missing |
| `negative_control.row_alignment` | the same check IS failed by a build of the same source without the alignment (`SHEWCHUK_INTEGER_STAGE_UNALIGNED_PRODUCTS`): both products must be refused, each for the pair of loads in its loop and, in 127 links of 128, for its address. Skipped where the test above is, except in a coverage tree: the control is not instrumented there, and runs |
| `library.row_alignment_tool` | `tools/check_row_alignment.py` on made-up symbol tables and disassemblies in the two dialects it reads (LLVM's `objdump` and GNU's), on every leg and without a compiler: an aligned library passes; a product that lost its alignment, one aligned to 256 bytes, a pair in the second half of a 512-byte block, a pair 768 bytes apart in the first half, a pair in a product that is not aligned and a program without the products fail; loads outside the loop, other distances and a branch back to a block that several paths share are no pair; a product that is named as having a known pair passes with its pair listed, a name whose product has no such pair (or, for an aligned product, only one that no link can give such addresses) fails, and neither of the two aligned products can be named; a product that the source does not align and that a link happens to put on a 512-byte boundary gets the verdict it gets four bytes further on (its pair is refused where every product is checked, and passes where the product is named), and the script says of it that nothing in the source holds the function where it is, not what a link can do (the library's code is aligned to 512 bytes where the two products are, and then no link moves such a pair); the edge between the two halves of a 512-byte block, to the instruction (a first load 252 and 256 bytes behind the boundary, at both distances); and what the command line returns, which is all that `ctest` reads: 0 for the library and 1 for a build without the alignment, the other way round for a negative control (`--must-fail`), 2 for a program that cannot be read |
| `library.lto_fast_math_caller` | a caller compiled with `-O3 -ffast-math` (MSVC: `/fp:fast`) and link-time optimization, linked with those flags against a link-time-optimized build of the library that has the same flags in front of the project's strict ones, gets the recorded values bit for bit on the whole corpus; through the same caller the sign-returning form returns the exact sign on the whole corpus and `SHEWCHUK_SIGN_NOT_FINITE` for every 16th case with one coordinate replaced by a NaN or an infinity (57,500 calls), although the caller's flags say that there is no such value; and two functions of the caller per predicate that compare the int with `SHEWCHUK_SIGN_NOT_FINITE` in the file compiled with those flags, through the C interface, say yes for each of the 57,500 calls and no for each case of the corpus: one that does nothing else, and one that counts its calls in a double and is marked `flatten` where the compiler has that attribute (GCC and clang; the count must be the number of calls made). With the library of `main` before issue #107 and Apple clang 21, 42,813 of those 57,500 calls returned 0. With the library as it is and the four functions inlinable (`SHEWCHUK_NOINLINE` taken from them, the mutant `sign.inlinable`), every int that is handed on is right; the first function says no for the same 42,813 calls with Apple clang 21 on arm64 macOS and with clang 21.1.8 on x86-64 Linux (the second does too), and the second says no for all 57,500 with GCC 16 on arm64 macOS. There this test holds the attribute, and it is the only test that does. With LLVM 22, and with GCC 15.2 on x86-64 Linux (the GCC of the CI's x86 legs), it passes without the attribute ([exactness.md](exactness.md#callers-flags-and-link-time-optimization)). **The value-returning form** (issue #126): four more functions of that caller, marked `flatten` and counting their calls, and four of a second caller that is compiled with `-O3` and the compiler's own floating-point options (`tests/lto_caller_default_flags.cpp`; not with MSVC), return the value of a predicate; each must return the recorded value for every case of the corpus, bit for bit (the value hash of `tests/corpus.h`), and a NaN, told by its bits behind a volatile object, for each of the 57,500 calls. The library of this test is a build of its own, and a line of `tests/CMakeLists.txt` gives it the option that the project's build gives the shipped library, with GCC `-fno-lto` behind its other options (`shewchuk_kept_out_of_callers`, `src/CMakeLists.txt`); so this check says what the option does for a caller, and `library.consumer_lto` says whether the shipped target has it. GCC compiles a copy of a predicate that a link inlines with the options of the function it is inlined into, so that a first filter gets fused multiply-adds from a caller that merely has GCC's own options. Without that option (the library of the test compiled for link-time optimization, as it was) the check fails with every GCC that was tried: from the second caller 85,543 of the 920,000 values are not the library's with GCC 15.2 on x86-64 Linux, in each of its seven legs of the CI, and 85,481 with GCC 13.3 on arm64 Linux and with GCC 16.2 on arm64 macOS, where the first caller's are not either (96,528; GCC for x86-64 calls the predicates from the fast-math caller); no sign is wrong and every NaN is returned. With GCC the checks of the sign-returning form above then pass whatever the source does, since that library can no longer be inlined from: they hold the attribute with clang, as before. clang and MSVC pass the new check with a library that is compiled for link-time optimization: a copy that they inline keeps the library's arithmetic, which `tools/lto_caller_scan.py` measures in every shape of caller it has (the workflow `LTO caller scan`, for a pull request that changes the predicates' translation unit, its headers and the public one included, the library's build or the project's floating-point options; it fails if the library, compiled by the scan with the project's options, returns another double through any of them, or if such a row could not be built) (skipped if the toolchain has no link-time optimization, or on an x86-64 CPU without FMA: the test compiles with `-mfma`) |
| `negative_control.lto_fast_math_caller` | the same test IS failed by a library copy built with `-ffp-contract=fast` instead of the strict flags. The criterion is the value hash: with clang this copy returns different values but no wrong sign on the corpus, with GCC it returns wrong signs |
| `library.no_fma` | the library's object code, both objects of it (of `src/predicates.cpp` and of `src/fp_environment.cpp`), contains no fused multiply-add, scalar or vector, and no call to `fma()` (skipped if no disassembler is found or the architecture is none of arm64, x86-64, 32-bit Arm and s390x). It prints the number of floating-point multiplications it recognized, per object and in all, and their mnemonics, vector forms included |
| `negative_control.no_fma` | that check IS triggered by the contracted reference build |
| `library.refuses_x87` | compiled for x87 extended-precision arithmetic (the build's flags plus `-mfpmath=387`), `src/predicates.cpp` stops at its `#error` on `FLT_EVAL_METHOD` (skipped where the compiler has no such mode: not x86, or clang on x86-64 and on 32-bit x86 with SSE2) |
| `library.refuses_fast_math` | compiled with the build's flags plus `-ffast-math`, or plus `-Ofast` (MSVC: `/fp:fast`, or `/fp:contract`), and without the project's strict flags, `src/predicates.cpp` stops at its `#error`. Also with `-Werror`: clang 19 and newer warn that `-Ofast` is deprecated, and the check keeps that warning from stopping the compiler before the source is read. For the other flags of the family the test prints whether this compiler is stopped, without failing (reassociation, which GCC shows by a macro and clang by the error of a pragma in the source, is required by `library.refuses_reassociation`): where it is not, the configuration is one [building.md](building.md) lists as unsupported and undetected |
| `library.refuses_finite_math` | compiled with an option that tells the compiler that no value is a NaN or an infinity, `src/predicates.cpp` stops at its guard: `-ffinite-math-only` behind the project's strict flags, where their `-fno-fast-math` does not undo it, without them, with the source read as a system header (included by another file through a directory given with `-isystem`) and with `-w` (an `#error` is not lost in either way); with clang also `-fno-honor-nans` together with `-fno-honor-infinities`, each of the two alone, and `-ffinite-math-only` with one of the two taken back. Clang defines no macro for one of the two alone: the source refuses them through a diagnostic of clang's. The test asks the compiler whether it has that diagnostic, the way the source asks, and requires those four rows where it has and the build's flags have no `-w`; otherwise they are printed and not required. A clang that is known to have the diagnostic (clang 18 and newer, Apple clang 17 and newer) must have it, so that a pass there says that one option alone is refused. REPORTED, and required only for a target where an `#error` stops them (the end of this row): the two ways in which that diagnostic is lost, `-w` and the source read as a system header, which [building.md](building.md#options-behind-the-projects-own) lists as undetected; the last line of the test says how many such rows compiled. CONTROLS: the same translation unit compiles with the strict flags alone, also read as a system header, with the option in front of them (where a consumer's flags are in the project's build), and with both of clang's options given and taken back behind them. In a tree whose own flags are refused without the project's options (`-ffast-math` in `CMAKE_CXX_FLAGS`) the row without the project's options is reported and not required, because it cannot show which guard stops it. A row for one option alone also takes the `#error` for `_M_FP_FAST` as its refusal: clang defines that macro under each of the two options for a Windows target with the MSVC environment, and the guard tests it in front of the two lines of the diagnostic. The test asks the compiler whether it defines the macro under each of the two options, and where it does, the four rows for the two ways of losing the diagnostic are REQUIRED and not reported, at the message of that `#error` and no other: an `#error` is not lost in either way, and nothing else in the guard stops those rows. A compiler that names MSVC's floating-point model for its target at all (it defines `_M_FP_PRECISE` with the strict flags) must define `_M_FP_FAST` under each of the two options, or the test fails: a pass for such a target says that the four rows were required. Skipped for MSVC, which has no such option outside `/fp:fast` |
| `library.refuses_finite_math.windows_target` | the rows of `library.refuses_finite_math` for a target that no leg builds for with a GCC-style command line: Windows with the MSVC environment (`clang++` on Windows, `--target=x86_64-pc-windows-msvc`), where clang defines `_M_FP_FAST` under each of these options, also under one of its two given alone. Required there: `-ffinite-math-only` stops at its own `#error`, also read as a system header and with `-w` (the guard tests `__FINITE_MATH_ONLY__` in front of `_M_FP_FAST`), one of clang's two options alone stops at clang's diagnostic or at the `#error` for `_M_FP_FAST`, and with `-w` and read as a system header, where the diagnostic is lost, at that `#error` (these four rows are what holds the `#error` for `_M_FP_FAST` with a clang: without it the test fails with `NOT REFUSED` for them); the controls compile. It compiles the lines of the source in front of its first `#include`, which are its comment and its guard, in a file of their own, with the flag that names the target in place of the build's flags: the machine needs no header of that target, and the test says what the guard does there, not that the source compiles for it. It fails if no `#error` stands in front of the first `#include`. Registered with a clang that has a GCC-style command line; skipped if that clang does not take the flag |
| `library.refuses_reassociation` | compiled with the permission to reassociate in a spelling that is not `-ffast-math` itself, behind the project's strict flags, `src/predicates.cpp` stops at a guard: `-fassociative-math -fno-signed-zeros -fno-trapping-math` (also without the strict flags, also with `-w`, also with the source read as a system header), `-funsafe-math-optimizations`, `-ffast-math -fno-finite-math-only`, and with clang `-ffp-model=fast`, `-ffast-math -fhonor-nans -fhonor-infinities` and `-Xclang -mreassociate`; the last also in front of the strict flags, because it is an option of the compiler proper, which their `-fno-fast-math` does not take back wherever it stands; and with clang the request as a pragma in a file that the command line includes in front of the source (`-include`), `clang fp reassociate(on)` and `float_control(precise, off)`, each where the compiler takes the pragma by itself with the build's flags (it refuses the second wherever it stands if those flags ask for strict exception semantics). GCC shows reassociation by the macro `__ASSOCIATIVE_MATH__`; clang shows it by no macro, and the source has a pragma that clang makes an error under it ([building.md](building.md#refused)). The test asks the compiler which of the two it has, with a probe of its own that does not read the source; a compiler that has neither gets every row printed and none required, and a compiler that is known to have one (GCC 13 and newer; clang 18 and newer and Apple clang 17 and newer for x86 and arm64) must have it. The processor is the one CMake names (`CMAKE_SYSTEM_PROCESSOR`), not one the test asks the compiler for: in a cross build that names its target in the flags and not in a toolchain file (`--target=armv7-linux-gnueabihf` in `CMAKE_CXX_FLAGS` on an arm64 machine), and whose target is one for which clang ignores the pragma, the test takes the compiler for one that must show reassociation and fails ("is known to show reassociation, and neither probe found how") where a toolchain file would get every row printed. REPORTED, never required: `-fno-signed-zeros`, `-freciprocal-math` and `-fapprox-func`, which change no sign (clang's error refuses them too; GCC refuses the second and not the first), and `-ffp-contract=fast` and `=on`, which no compiler shows. CONTROLS: the same translation unit compiles with the strict flags alone, also read as a system header, with each of the other spellings in front of them (where a consumer's flags are in the project's build), with `-fno-signed-zeros`, `-freciprocal-math` and `-fapprox-func` in front of them, with `-fassociative-math` alone behind them (no compiler acts on it without the other two), and with a spelling given and taken back behind them. With clang it also requires that the pragma of the guard SETS NOTHING: behind the lines of the guard, in a file of their own, `#pragma float_control(precise, off)` compiles, which clang refuses where strict exception semantics are on; without the pop behind the guard's pragma they would stay on for the whole translation unit, which compiles and is other object code. That check has a control (the same pragma behind `float_control(except, on)` is refused), and is printed as not possible where the build's own flags ask for those semantics. Skipped for MSVC, which reassociates under `/fp:fast` only |
| `build.flag_scan` | only in a tree configured with `-DSHEWCHUK_FLAG_SCAN=ON`: what every floating-point option of the fast-math family does to the library when it stands behind the project's strict flags ([building.md](building.md#options-behind-the-projects-own)). One more build of the library per option, from the source without the lines of its guards that stop a compiler, so that a refused option is measured too; some rows are the other spelling of such a request, a pragma in a file that the command line includes in front of the source (`-include`; `/FI` with MSVC), and since issue #125 every build of the scan is compiled with `SHEWCHUK_PRAGMA_STATE_AS_FOUND`, without which `src/pragma_state.h` would put that state back and the row would measure the remedy; each is called on the quick corpus, on a slice of it rescaled to both ends of the format and on that slice with one, several or all coordinates a NaN or an infinity, and compared with the exact oracle, with the shipped library bit for bit and with the contract for coordinates that are not finite. It prints, per option: the predefined macros that change, whether the source as it is refuses to compile, whether the object code is the control's, and the counts. A measurement: no row fails it. It fails if the shipped library is not exact on these inputs, if the control (no option behind the project's) does not return the shipped library's value and int on every call and the recorded value hash on the corpus, or if one of two NEGATIVE CONTROLS written in the test is not seen as what it is: the control called with its first two points exchanged (wrong signs on more than half of the finite calls, nothing on the others), and the control with a NaN and `SHEWCHUK_SIGN_NOT_FINITE` turned into 0 (every call that is not finite, nothing on the finite ones). The workflow `Flag scan` runs it with the compilers of the CI |
| `build.lto_caller_scan_unit` | the parts of `tools/lto_caller_scan.py` that need no compiler: what it reads in a disassembly of objdump, llvm-objdump and dumpbin (the functions of the caller, the fused multiply-adds in them, the calls of a predicate, and that a sign-returning function or another function's code is not counted), what a cell of its table says, that the option it gives the library is the one `src/CMakeLists.txt` has, exactly once and for GCC (the scan compiles the library itself, and a scan that no longer found the option would measure a library the project does not build), that the floating-point options it compiles the library with are those that `cmake/StrictFloatingPoint.cmake` gives each kind of compiler, a clang's `-Xclang -ffp-contract=off` among them, and what the rows make of its exit status under `--require-library-values`: 1 for another double from the library as the project builds it, and also for such a row that was not built and for a scan without such a row, since nothing was then required; 0 for a row of the measurement that was not built; 2 for a program that failed. It reads the text of `src/CMakeLists.txt` and runs no CMake, so it does not see whether the target `shewchuk_predicates` is given the option: `library.consumer_lto` does. The scan itself (every kind of link-time optimization, set of caller's flags and shape of caller, for the library as the project builds it and for the library without that option) is the workflow `LTO caller scan`, not a test of a build tree |
| `library.consumer_lto` | with GCC, the one compiler that the project keeps out of link-time optimization (issue #126): the SHIPPED target is not compiled for it in a consumer project that asks for it. `tests/lto_consumer/Check.cmake` configures and builds a project (`tests/lto_consumer/CMakeLists.txt`) that takes the library with `add_subdirectory()`, once with `CMAKE_INTERPROCEDURAL_OPTIMIZATION` on, once with `-flto` in `CMAKE_C_FLAGS` and `CMAKE_CXX_FLAGS` and once with `add_compile_options(-fno-lto)` followed by `add_compile_options(-flto)` (the project's own option given by the consumer first: given as a single option, the project's `-fno-lto` behind the two was dropped by CMake as a repetition, issue #125; with the options of the project given one by one again, this request fails for both objects of the library and the other two pass), with the compiler, the generator and the flags of the tree it is run from (and nothing else of that tree: no toolchain file and no other cache entry, so in a tree that is set up by a toolchain file the consumer project may not configure, and the test then fails: it does not pass without having asked), and reads the object files: no object of `shewchuk_predicates` (those of `src/predicates.cpp` and of `src/fp_environment.cpp`) may hold GCC's link-time representation, and the consumer's own object, compiled as the consumer asks, must (the control: without it a request that never reached the compiler, or objects that the script cannot read, would pass). An object is read for the names GCC gives the sections of that representation (`.gnu.lto_` in ELF and COFF, the segment `__GNU_LTO` in Mach-O), among the strings of the file; no tool is needed. It prints the command lines of the library's two sources. This is the test that asks CMake what the target gets: with the line of `src/CMakeLists.txt` that links the library to `shewchuk_kept_out_of_callers` deleted, it failed for both objects of the library in both projects that it then had (`WRONG: an object of the library is compiled for link-time optimization`) and every other test of the tier passed, `library.lto_fast_math_caller` and `build.lto_caller_scan_unit` among them, which is how the review of the pull request found that nothing held the shipped target. It also fails with the option taken from the INTERFACE library. The consumer project is built in the configuration Debug, where the library compiles fastest (5.5 to 9.1 seconds for the whole test on the eight legs of the CI whose compiler is GCC, with the two projects it had before the third): whether an object holds the representation does not depend on the optimization level. Not asked: a consumer that brings `-flto` through an INTERFACE library of its own or a `COMPILE_OPTIONS` or `COMPILE_FLAGS` property of the source file, which comes behind the project's option ([exactness.md](exactness.md#callers-flags-and-link-time-optimization)); and what a link makes of such a consumer, which the scan measures. Registered with GCC; skipped if the toolchain has no link-time optimization |
| `library.consumer_flags` | a flag among the flags of a consuming project does not reach the library (issue #125; [building.md](building.md#a-consumers-flags-in-front-of-the-projects-options)). `tests/consumer_flags/Check.cmake` configures and builds a project (`tests/consumer_flags/CMakeLists.txt`) that takes the library with `add_subdirectory()`, once without a flag and once per row, with the compiler, the generator and the flags of the tree it is run from (also its toolchain file, and for a cross build the name of the system), and compares the object files by their SHA-256. Required of a row: every object of `shewchuk_predicates` is, byte for byte, the one of the consumer without the flag, and the consumer's own object (`own.cpp`, compiled with the consumer's flags and without the project's options) is NOT: the control, without which a flag that never reached the compiler, or that does nothing for the target, would pass. The rows of kind (A), an option of the project that the consumer gives too and then contradicts, which made CMake drop the project's own as a repetition: `add_compile_options(-ffp-contract=off)` and then `add_compile_options(-ffp-contract=fast)`; the same for `-fno-fast-math` and `-ffast-math`; with GCC for `-fno-lto` and `-flto`; with MSVC for `/fp:precise` (or `/fp:strict`) and `/fp:fast`; with clang-cl the `/clang:` forms; with a clang for `-Xclang -ffp-contract=off` and `-Xclang -ffp-contract=fast`. The rows of kind (B), with a clang and with clang-cl, contraction asked of the compiler proper by each way a consumer has: `-Xclang -ffp-contract=fast` in `CMAKE_CXX_FLAGS`, in `CMAKE_CXX_FLAGS_RELEASE`, in the environment variable `CXXFLAGS`, in `CMAKE_CXX_FLAGS_INIT` of a toolchain file and in `add_compile_options()`. Always the mode `fast`, which nothing but the project's `-Xclang -ffp-contract=off` takes back: `on` and `fast-honor-pragmas` are taken back by the pragma of the sources as well (`src/pragma_state.h`), and a row with one of them passes with the project's option taken out (three rows had them, and did). Then the rows about the remedy for (A) itself, which is to give the options as one group that CMake does not take apart: a consumer that gives the project's options as a group of its own in the usual spacing, and then their opposite, must get the library's objects like every other row (`group-as-typed`), and a consumer that copies the very text of the project's group is refused at configure time, with a message that names the entry (`group-copied`; with GCC also for the group of `-fno-lto`). The consumer projects are built in the configuration Release with an optimization level of their own, the lowest at which contraction shows in the library (`-O2` for GCC, `-O1` for a clang; at `-O0` neither contracts under `-ffp-contract=fast`; for MSVC `/O2 /arch:AVX2`, without which its pragma `fp_contract(on)` changes nothing), have `-ffp-contract=off` among their own flags, so that the consumer's own object contracts only where a row asks, and on x86 `-mfma`, so that there is a fused multiply-add to contract to also in a leg for baseline x86-64 (nothing that is built here is run); they are built two at a time, with clang-cl three. Where the target has no fused multiply-add (the leg for WebAssembly) the rows that ask for contraction are not run and the test says so. With MSVC and clang-cl the consumer projects have `/Brepro`, without which an object carries the time of its compilation, and with MSVC they are built one after the other in one directory, because an object of MSVC also names the place of its compilation. NEGATIVE CONTROL: the same script with `main`'s tree in place of its own (`-DROOT=<directory>`). There every row of the kinds (A) and (B) fails: `WRONG: not the object without the flag: predicates.cpp.o=...`, or `the library did not build: its source stopped at a guard` where a guard sees what the consumer's option does (the pair of `-fno-fast-math`, MSVC's pair, and every row of clang-cl, for which clang names contraction with a macro); run with GCC 13.3, 14.2 and 15.2, clang 18.1 and 21.1, Apple clang 21, clang-cl 22.1 and MSVC 19.52 on hosted runners (the workflow `Consumer flags`, `tools/consumer_flags_evidence.py`) and with GCC 16.2, Apple clang 21 and LLVM clang 22 on the development machine. (`group-as-typed` passes on `main`, where nothing was dropped for a consumer's group; it fails with the project's group in the usual spacing, and `group-copied` with the refusal taken out.) The rows of kind (C), a file with a pragma that a flag includes in front of every source (`-include`; `/FI`), written by the script, in `CMAKE_CXX_FLAGS` or given with `add_compile_options()`: with a clang `clang fp contract(fast)` and `clang optimize off` (with clang-cl Microsoft's `optimize("", off)`), with GCC `GCC optimize("fp-contract=fast")` and `GCC optimize("fast-math")`, with MSVC `fp_contract(on)` and `optimize("", off)` (its consumer projects are built with `/O2 /arch:AVX2`, without which the first changes nothing); each must leave the library's objects as they are (with GCC 16.2 the second is refused when the library is built, at the `#error` of the guard that names `-ffast-math`), and a file with `STDC FENV_ROUND FE_DOWNWARD` must stop the build of the library at the line of `src/pragma_state.h` that names it (or leave the objects as they are where clang ignores that pragma for the target: WebAssembly). The file of such a row also defines a macro that `own.cpp` asks for, so that the consumer's own object changes wherever the file was read in front of it; that the pragma itself changes code is the control of `library.forced_include`. And one row that is no flag: a consumer that sets `CMAKE_UNITY_BUILD`, for whom the library's objects must be the two of the reference (the target says `UNITY_BUILD OFF`; on `main` the library is then one object of a unity file) while the consumer's own object is the one of a unity file. On `main`'s tree every one of these rows fails as well. Not asked: a flag behind the project's options, the pragmas that the project leaves or does not defend against ([building.md](building.md#pragma-state-from-a-forced-include)), a generator expression that evaluates to the text of the project's group, and options of clang's compiler proper other than contraction, which `tools/cc1_option_scan.py` measures in the workflow. On the legs of the CI: 22 to 44 seconds with GCC, 26 to 43 with a clang on Linux and 47 and 57 in the two sanitizer legs, 38 and 43 with Apple clang, 23 for WebAssembly, where most rows are not run, 85 with clang-cl, whose generator starts slowly and which builds three consumer projects at a time, and 101 to 118 with MSVC, whose consumer projects are built one after the other and at `/O2` (run 47755289681) |
| `library.forced_include` | the pragma state of a file read in front of the library's code does not reach the library: a file that a flag includes in front of the sources, and a header of a consumer's directory that the sources read in the place of one of the standard library's or of the library's own public header (issue #125, kind (C), and what its three reviews found; [building.md](building.md#pragma-state-from-a-forced-include)). `cmake/CheckForcedInclude.cmake` compiles `src/predicates.cpp` and `src/fp_environment.cpp` as the project does (the build's flags, the project's options last), at an optimization level of its own, the lowest at which contraction shows (`-O1` for a clang, `-O2` for GCC, `/O2` for MSVC), with a file included in front of them by a flag that stands in front of the project's options (`-include`; `/FI`): once empty, which gives the reference objects, and once per row, with the pragmas of the row. Every compilation has the same command line, the same file names and the same directory, one after the other; a row differs from the reference in the contents of the included file and in nothing else, so an object that names its source or its command line names the same in every row. Required, by the row: both objects are the reference objects byte for byte (SHA-256), for what `src/pragma_state.h` takes back (with a clang `clang fp contract(fast)`, `STDC FP_CONTRACT ON`, `float_control(precise, on)` and `clang optimize off`, with clang-cl also Microsoft's `optimize("", off)`; with GCC `GCC optimize("fp-contract=fast")`, `GCC optimize("align-functions=64")`, which is there for `src/fp_environment.cpp` (the pragmas about arithmetic do not change its object, and without this row nothing with GCC required that this source reads `src/pragma_state.h`), and, for x86, `GCC target("fpmath=387")`; with MSVC `fp_contract(on)`, `optimize("", off)` and `float_control(precise, off)`, which MSVC itself refuses where the model is `/fp:strict`); or `src/predicates.cpp` does not compile and the compiler's output names what was found, for a rounding direction with a clang (`STDC FENV_ROUND FE_UPWARD`, `FE_DOWNWARD`, `FE_TOWARDZERO`: "'shewchuk_refuses_fenv_round_or_eval_method' declared as an array with a negative size"), unless the compiler ignores that pragma for the target, which the row then has to show (WebAssembly: the control's object and the library's are the reference objects); one or the other for the pragmas that GCC 16 shows by a macro and GCC 13 to 15 do not (`GCC optimize` with `"fast-math"`, with the three options of reassociation, with `"finite-math-only"`: the reference objects with GCC 13.3 to 15.2, the `#error` of the guard that names the option with GCC 16.2). Printed and not required: a pragma that asks for stricter exception semantics (`STDC FENV_ACCESS ON`; `fenv_access(on)` with clang-cl and MSVC), which the project leaves. With a clang, ONE ROW HAS NO PRAGMA (`lines-left-out`): its file defines `SHEWCHUK_PRAGMA_STATE_AS_FOUND`, the macro that leaves the lines of `src/pragma_state.h` out, and both objects must be the reference objects (the control has a function behind that macro, so its object changes where the file was read). It says that the lines change nothing where no file left anything to put back, and it is the row that needs the line for contraction, `#pragma clang fp contract(off)`, behind the line for the value-safe model: `#pragma float_control(precise, on)` allows contraction within an expression in every compilation, so with the line for contraction taken out, or moved in front of it, the reference objects contract as the objects of every row do, the rows that ask for contraction pass, and this row fails (`WRONG: not the reference object`; Apple clang 21). THE ROWS NAMED `directory-`: the pragma is not in the file that the flag includes but in a header that the sources read themselves. Every compilation has a directory on its command line where a consumer's `include_directories()` stand, in front of the system's; it is empty but in these rows, where it holds one file with the name of a header of the standard library, which has the pragma and then reads the header that it stands in front of (`#include_next`; MSVC has no such directive, and the file names the header by the full path that the compiler gives for it with `/showIncludes`). With a clang: `clang fp contract(fast)` in a `float.h`, which is the consumer that the review of the pull request built (`<cfloat>` is the first file that `src/predicates.cpp` includes behind `src/pragma_state.h`), and `clang optimize off` in a `climits`, a header that `filter_guard.h` and `integer_stage.h` name again behind the sources' own includes (such a file has no include guard and is read each time, so the row needs the read of `src/pragma_state.h` in `integer_stage.h`, which is there for the code of that header: until the third review the row had `clang fp contract(fast)` and needed that read for the code of the predicates behind it, which the read behind the public header now protects a second time, so that the row passed without the read it was there for); `STDC FENV_ROUND FE_UPWARD` in a `stdint.h`, which must be refused at the line that names the cause (the header of a row with a control, because a row that may be "ignored" shows nothing if its file is not read at all: a `math.h` is not, where the standard library is libstdc++, whose `<cmath>` asks for it with `#include_next`); and `clang optimize off` in a `stdint.h`, which both sources read, so that the row asks `src/fp_environment.cpp` too (the pragmas about arithmetic do not change its object), and for x86 in an `xmmintrin.h`, which that source includes behind a header of the library; and, since a second review of the pull request, `float_control(precise, off)` and `clang fp reassociate(on)` in a `float.h`. These two are pragmas that the guard of `src/predicates.cpp` answers in a file that a flag includes, by clang's error for a `float_control` pragma of its own; the guard is read once, in front of every header, and such a header left them in force for the library's code until `src/pragma_state.h` had lines that put the value-safe model back (the first with wrong signs: [building.md](building.md#pragma-state-from-a-forced-include)). The row of the first may also pass as ignored, where the control's object and the library's are the reference objects: for a target for which clang has no strict floating-point semantics (WebAssembly) it ignores every `float_control` pragma, the one of the row and the library's own. A file that is not read at all gives the same (with the directory's file written under another name the row says "ok: ignored", like the row for a rounding direction), so its header is the one of the row of the second pragma, which clang does act on for every target and whose control must change: that row then says `THE CONTROL FAILED`. (For one commit the row passed as ignored only if the compiler's output for the control had the word "ignored"; Emscripten's compiler prints nothing of the kind into what the script reads, and the row failed in its leg.) With GCC `GCC optimize("fp-contract=fast")` in a `float.h` and in a `climits`, run where the build is known to have a fused multiply-add with its flags, which is arm64, s390x and 32-bit Arm with VFPv4, and no x86 target, for which the test does not ask (so not for x86-64-v3 either, which has one; these rows do not ask for the instruction with `GCC target("fma")` in their file, as GCC's other rows do: behind a header with that pragma glibc's inline `memcpy` is a function for that target, which GCC does not inline into the library's code, and the build stops at "target specific option mismatch"; [building.md](building.md#pragma-state-from-a-forced-include)), and `GCC optimize("align-functions=64")` in a `stdint.h`, in a `climits` (which asks on every leg what the contraction row of that header asks where it is run, the read of `src/pragma_state.h` in `integer_stage.h`: for baseline x86-64 and 32-bit x86 no row did) and for x86 in an `xmmintrin.h`; with MSVC `fp_contract(on)` in a `float.h`, and `optimize("", off)` in a `stdint.h`, in a `climits` (which had `fp_contract(on)` until the third review, and was changed with the row of a clang) and in an `xmmintrin.h`. AND ONE ROW OF EVERY COMPILER HAS ITS FILE IN THE PLACE OF THE LIBRARY'S OWN PUBLIC HEADER (`directory-public-header-...`), since a third review of the pull request. The sources ask for that header as `"shewchuk/predicates.h"`; no file of that name stands next to them, so it is found on the include path, where a consumer's directory stands in front of the project's `include`, and a file of that name there is read in its place. The file of the row reads the library's header (`#include_next`; with MSVC by its path in the tree) and has its pragma BEHIND it, one that changes every function behind it, so that the row asks both sources on every target: `clang optimize off` with a clang and with clang-cl, `GCC optimize("align-functions=64")` with GCC, `optimize("", off)` with MSVC. `src/predicates.cpp` includes the public header last, behind the read of `src/pragma_state.h` in `integer_stage.h` and in front of the code of the predicates, and `fp_environment_bits.h` includes it in front of its own code; until that review nothing read `src/pragma_state.h` behind it, and such a file gave wrong signs with GCC and with a clang ([building.md](building.md#pragma-state-from-a-forced-include)). The row needs a read behind each: with the one of `src/predicates.cpp` taken out the object of the predicates is another one, with the second one of `fp_environment_bits.h` taken out the object of `src/fp_environment.cpp` (planted, GCC 16.2, Apple clang 21 and LLVM clang 22 for arm64; every other row passes either way). Since then no row needs the FIRST read of `fp_environment_bits.h`, the one behind `<cstdint>`: the second stands two lines behind it, and the one source that reads that header has read the public header before, so nothing of the library stands between the two (planted: with the first taken out alone every row passes). It stays, like the read of `constants.h`, which no row needs either, so that the rule has no exception. (The read of `filter_guard.h` has a row with a clang since this round: the row with a `climits` fails without it, as it does without the one of `integer_stage.h`.) The pragmas that gave the wrong signs in that place are rows of the long list. With the pragma in FRONT of the library's header the file would ask for something that is not defended, the declarations of the library under the state of a file in front, and no row has that. Their control is `tests/forced_include/control_behind.cpp`, the functions of `control.cpp` behind the headers that these rows put a file in front of, the public header among them, so that its object changes only if the directory is searched in front of the system's and of the project's own. THE CONTROL: a third source, `tests/forced_include/control.cpp`, which has code that each pragma of the rows changes and not the lines of `src/pragma_state.h`, is compiled with every command line, and for a row that requires the reference objects its object must NOT be the reference's: a pragma that did not reach the compiler, or that does nothing for the target, would show nothing. One of its functions is there for `clang fp reassociate(on)` alone, `(a * 3.0) * 5.0`, which clang then makes one multiplication: `(a + b) - a`, the function for reassociation with the other unsafe math optimizations, it leaves as it is while the sign of a zero counts, and the control's object did not change under that pragma. For x86 a clang is given `-mfma` (clang-cl and MSVC `/arch:AVX2`), and GCC's row for contraction has `GCC target("fma")` in its file, so that there is a fused multiply-add to contract to in a leg for baseline x86-64 (nothing that is built here is run); where the target has none at all (WebAssembly) the rows that need one are not run and the test says so. MSVC outside its developer environment does not find the headers of the standard library, and the legs build with a Visual Studio generator: the script asks the installation's `vcvarsall.bat` for `INCLUDE`, and reports itself as skipped if it still cannot compile the source. NEGATIVE CONTROL: the same script with `main`'s tree in place of its own (`-DROOT=<directory>`). There every required row fails: `WRONG: not the reference object: predicates.o=...` for what is taken back, `NOT REFUSED` for the rounding directions (`FE_UPWARD` stops there at a `static_assert` of `src/constants.h`, which the row does not take for a message that names the cause); run with GCC 13.3, 14.2 and 15.2, clang 18.1 and 21.1, Apple clang 21, clang-cl 22.1 and MSVC 19.52 on hosted runners (the workflow `Consumer flags`, `tools/forced_include_evidence.py`, which runs a longer list of rows, `-DEXTENDED=ON`, at the script's level and at `-O3`, and counts the fused multiply-adds of every object that is not the reference object) and with GCC 16.2, Apple clang 21 and LLVM clang 22 on the development machine. On the tree of the pull request before its review (22bf078, which read `src/pragma_state.h` once, in front of the other files) every `directory-` row fails: `WRONG: not the reference object: predicates.o=...`, the object that `main` makes under the same pragma in a file included by a flag, and `NOT REFUSED` for the rounding direction (GCC 16.2, Apple clang 21 and LLVM clang 22 on the development machine). In the workflow `Consumer flags`, run once against that tree, the rows for contraction and for a pragma that changes every function fail there with GCC 13.3, 14.2 and 15.2, clang 18.1 and 21.1, Apple clang 21, clang-cl 22.1 and MSVC 19.52 (the row for the rounding direction with Apple clang 21 and clang-cl 22.1; with clang on Linux its file, then a `math.h`, was not read). On the tree of the pull request before its second review (baefde9, which read `src/pragma_state.h` behind every such file and had no line for the value-safe model in its branch for a clang) the two rows with `float_control(precise, off)` and `clang fp reassociate(on)` in a `float.h` fail, `WRONG: not the reference object: predicates.o=...`, and every other row passes (Apple clang 21 and LLVM clang 22 on the development machine; in the workflow they fail on `main`, where nothing is put back). On the tree of the pull request before its third review (93c970c, which read `src/pragma_state.h` behind the headers of the standard library and not behind the public header) the row `directory-public-header-...` fails, `WRONG: not the reference object: predicates.o=...` and `fp_environment.o=...`, and every other row passes (GCC 16.2, Apple clang 21 and LLVM clang 22 on the development machine; in the workflow it fails on `main`). Planted defects, each failing the rows named for it, are in the pull request of the issue. Not asked: what a file in front does with macros and declarations, a `shewchuk/predicates.h` of a consumer's directory with its pragma in front of the library's header among them; GCC's pragma for an optimization level; the pragmas that are not about how arithmetic is compiled (`pack`, `GCC visibility`, `clang section`, `function(...)`, a `clang attribute push` that a later header pops), which the sources do not answer. On the legs of the CI, with the rows of the three reviews: 51 to 99 seconds with a clang on Linux, 56 and 66 in the two sanitizer legs and 46 with Apple clang, 43 to 89 with GCC, 85 to 117 with MSVC, 83 with clang-cl, 50 for WebAssembly (run 47888124062; the rows for a header of a consumer's directory are four or five more files to compile the three sources under, the second review brought three more with a clang and one more with GCC, and the third one more with every compiler; the runners differ by more than a row adds: in the run before it, with the same rows, it was 62 to 107 seconds with a clang on Linux) |
| `library.package` | the installed package ([building.md](building.md#the-installed-package)): `cmake --install` of the tree, to a prefix, installs exactly seven files (the archive, in a directory of the name of its configuration, the two public headers, the configuration file, the version file and the two files of the export), and a file more or less fails; the members of the installed archive are, byte for byte, the object files of the tree's library (the archive is read member by member: an installed copy has other time stamps, and on macOS a table of symbols written again); the files of the export set `INTERFACE_INCLUDE_DIRECTORIES` and no other `INTERFACE_` property; no installed file contains the path of the build tree, of the source tree, of the prefix or of the prefix that the tree was configured with (for the archive that is printed and not required where its objects name such a path themselves: with debug information, as LLVM bitcode, and with MSVC and clang-cl always; and the lines that CMake itself writes into the two files of the package for a tree that was configured with the prefix `/usr`, which name that prefix, are taken out before it is searched for); a member that holds GCC's link-time representation fails, and one of LLVM bitcode is named, and `cmake --install` must then have warned of it, and must not have where the objects are machine code; installed again with `DESTDIR`, the headers and the files of the package are the same files. Four copies of the installed tree with one defect each (a file too many, the version file missing, an interface option in the export, the prefix written into the configuration file) must each be reported. Then a second configuration is installed to the same prefix: the project is configured a second time, in the test's scratch directory, in another configuration (Debug; for a Debug tree Release, with GCC and the clangs without the flags of that configuration, so that it compiles as fast) and with the flags, the directories and the prefix of the tree, its library is built, and that tree is installed to the prefix of the first. Required: two files more, the second archive in the directory of its own configuration and the file of the export that names it; the first archive still has, byte for byte, the objects of the tree, and the second those of the second tree; each `shewchuk_revisited-targets-<config>.cmake` names the archive of its own configuration; the five files that the configurations share are byte for byte what the first installation wrote. (With one place for the archive of every configuration, the second installation wrote over the first.) On a host that is not Windows the second tree is then configured again with `-DCMAKE_INSTALL_PREFIX=/usr`, as a distribution's is, and installed to a prefix of its own: nothing may be found in it, and a copy of it with `/usr` in one more line of the configuration file must give exactly that finding. Then the prefix is moved, and a consumer project (`tests/package/consumer`: `find_package(shewchuk_revisited CONFIG REQUIRED)`, a C++ and a C program that link `shewchuk::predicates`, no language standard set) is configured against the moved tree, built and run with the compiler, the generator and the target of the tree: with the strictest warnings of the compiler as errors (`-Weverything` without five options for a clang, `-Wall -Wextra -pedantic` and the further warnings of `tests/package/Common.cmake` for GCC, `/W4` for MSVC and clang-cl; the headers are read as the consumer's own files and not as system headers), and with `-ffast-math -ffp-contract=fast` (`/fp:fast`). Each program calls every predicate in both forms on twelve near-degenerate inputs whose signs are derived in its source (a positive, a negative and a zero determinant per predicate, each beyond what plain `double` arithmetic decides), and `tests/package/exact_signs.py` computes every printed sign again with Python's fractions. What CMake knows of the imported target must have no option, definition, feature or library; the target must have the two installed configurations, each with its own archive, and what the consumer links must be the archive of its own configuration. The package must state the version of the project: behind the consumer's `find_package()` without a version, `shewchuk_revisited_VERSION` must be the version of the `project()` line (the test is given it by CMake, and no number is written in the test). Ten requests for a version, made of that version, must each get their answer ([building.md](building.md#the-version) has them as a table): found, with that version, for the major version, for the major and the minor version, for the three numbers, for the three numbers with `EXACT`, and for the range from this minor version to below the next major version; refused for the next minor version, for the next major version, for the two numbers with `EXACT`, for the range that includes the next major version, and for the major version before this one (which is the row that tells the compatibility of the major version from "any newer version"), each with the version of the package as the one that CMake considered, and with CMake's own message for the request in what CMake printed while it configured the consumer, which must name the request and the version that is installed. A consumer that is told the other pointer size for one request (4 bytes where the archive's pointers have 8, and the other way round) must be refused, with the pointer size of the archive behind the version ("(64bit)"). A `find_package()` that asks for an optional component must be found and leave no reason for "not found" behind, and one that asks for a required component must not be found, with the reason. In a sanitizer build, a fuzzing build (with every value of `SHEWCHUK_SANITIZE`, `none` among them) and a coverage tree, which are not installed: `cmake --install` stops at the project's message and leaves no file, and that is all the test asks there; the jobs of the workflow `Fuzz` run the test in their trees, which no leg of the CI has. In a cross-compiling tree without an emulator the consumer is built and not run, and the test ends with a line `SKIPPED:` that says so, which ctest reports as skipped |
| `library.package_subdirectory` | the other way of taking the library is what it was, and installs nothing unasked: a consumer project that takes the repository with `add_subdirectory()` and has one install rule of its own (`tests/package/subdirectory`) is configured twice. By default `shewchuk::predicates` is an alias of the static library `shewchuk_predicates` with no compile option, definition, feature or link option for what links it, its link interface is the three private INTERFACE libraries of `src/CMakeLists.txt`, `SHEWCHUK_INSTALL` is OFF, and `cmake --install` of the consumer's tree installs the consumer's file and nothing else (nothing is built). With `-DSHEWCHUK_INSTALL=ON` the library is built (in the configuration Debug, where it compiles fastest) and `cmake --install` installs the consumer's file and the seven files of the package; that consumer also sets `BUILD_SHARED_LIBS=ON`, and the library is a static library all the same; and it takes the project with `FetchContent_MakeAvailable()`, from the directory of the repository (nothing is fetched), where the consumer of the first row calls `add_subdirectory()`. In both rows the consumer must read the version of the `project()` line in `shewchuk_revisited_VERSION` behind the line that adds the project: the project sets the variable in the scope that added it. The consumer has CMake modules of its own on its module path, three of them with the names of files of the project (`InstallPackage.cmake`, `Sanitizers.cmake`, `StrictFloatingPoint.cmake`): in both rows the project must have read none of them. Last, the tree of the first row is configured again with the prefix of the second on its search path and a `find_package(shewchuk_revisited CONFIG QUIET)` behind its `add_subdirectory()`: the configuration file of the installed package must be read, the package must not be found, with the reason that the build has the target already, and the target must still be the alias of the library of that build. And a fourth configuration, in a tree of its own: the consumer declares the project with `FetchContent_Declare(... OVERRIDE_FIND_PACKAGE)` and adds it by no line of its own, so that its first call, the README's `find_package(shewchuk_revisited ...)` with a version, makes the content available, and that call and every later one is answered from `CMAKE_FIND_PACKAGE_REDIRECTS_DIR`. The first call must leave `shewchuk_revisited_VERSION` with the version of the project, and each of the ten requests of `library.package` must get the answer that the installed package gives it: found with that version, or refused with CMake's message for the request. (FetchContent's own version file there states no version and accepts every request; the project writes its file over it, [building.md](building.md#the-version).) That needs CMake 3.24; with an older one the step is not asked and the test reports itself as skipped, with that reason, behind its other steps |
| `library.header_standards` | the standard a caller needs (issue #150): two sources per language (`tests/package/header`), compiled and not linked with the tree's compiler and flags and the strictest warnings as errors, once per standard that the compiler has: C++11, 14, 17, 20, 23 and 26, and C99, 11, 17 and 23 (MSVC: C++14, 17, 20, 23 and its latest, and its own C, C11 and C17). `every_name` uses every function and every constant of both public headers once; `constant_expressions` uses the constants where the language asks for a constant expression (a case label, an array bound, a template argument, an enumerator, a condition of the preprocessor), requires that the constants of the namespace have the type `const int` and an address in every standard, and includes the header of the 1996 names without calling one of them. Required of every row: the compiler succeeds and says nothing. A standard that the compiler does not have is printed as not run, and a compiler of a kind that the test has no options for makes the test skipped, not passed. The sources include no header of the standard library. The same test reads the text of the two headers and requires that every inline function is one call of the library's function of its name with its own parameters, or empty: the inline functions are what a caller compiles of the library, with the caller's flags |
| `negative_control.header_standards` | the same rows on a copy of the headers in which the five constants are `inline constexpr int` in every standard, as they were: the C++ rows of the standards before C++17 must fail with a message about `inline` that names the header, and every other row must pass |
| `release.version` | the version of the project is written once, in the `project()` command of the top-level `CMakeLists.txt`, and every place that names it or its tag has it (`tools/check_release.py version`; [The documents and the release](#the-documents-and-the-release)): in README.md, CONTRIBUTING.md and the pages of `docs/`, a tag (the letter v and three numbers), what stands behind `GIT_TAG`, the three numbers behind the word "version" and behind the name of the project, and the title of docs/release-notes.md (in the notes a tag of an older version may stand directly behind the word "since", and nowhere else); a `find_package(shewchuk_revisited ...)` that asks for a version asks in one of the ten ways in which `library.package` asks the installed package, and outside the table of requests in one of the five that the package answers; the table of requests of [building.md](building.md#the-version) has exactly those requests and a request without a version, each with the answer that `library.package` requires; README.md has a `GIT_TAG`; and no CMake file of the project or of `tests/package`, and no public header, writes the version as a number. CMake gives the tool its own version of the project and the two lists of requests of `tests/package/CMakeLists.txt`, and the tool, which reads the `project()` line and makes the lists itself, requires them to be the same |
| `release.notes` | docs/release-notes.md is of the tree (`tools/check_release.py notes`): its title names the version of the project; every name in a code span that is a path of the repository is in it, and a header in angle brackets is under `include/`; every name that has the form of a test of the suite is a test that a `CMakeLists.txt` registers; the functions it names are exactly those that the public header declares, and a macro it names is one that the header defines; and what it says was open when the release was made stands between its two marker comments, with a number of an issue in it. Whether those issues are open is asked of GitHub with `--online`, by hand, as a step of a release ([CONTRIBUTING.md](../CONTRIBUTING.md#releasing)); a test has no network |
| `release.tool` | that tool on a made-up tree that is right and on copies of it with one thing wrong each, which must each be reported (`tools/test_check_release.py`): a tag of the README that is a branch, or of the last version; no tag; a sentence, a request, a title of the last version; a request outside the table that the package refuses, in the README, in the notes and on the page of the table; a tag of an older version outside the notes, of a newer one in them, and of an older one in them that does not stand behind "since"; a row of the table with the other answer, a row missing, a row too many, no table; the version as a number in a CMake file of the package and in a public header; a `project()` without a version or with two numbers; a version or a list of requests that CMake has otherwise; in the notes, a file, a header, a test, a family of tests, a function or a macro that is not there, a function of the header that the notes leave out, nothing named as open, and a marker without its pair. And the step that asks GitHub, on answers of the test's own: everything open; one closed; no answer; no repository named in the README |
| `docs.links` | every link of the Markdown files of the repository (README.md, CONTRIBUTING.md, the pages of `docs/`) to a file or a section of the repository leads somewhere (`tools/check_links.py`): the file is one that git tracks, with the letters as they are written, a fragment behind a Markdown file or alone is the anchor of a heading of that page as GitHub makes it, and a fragment behind another file is a line that the file has. Links in a code block, a code span or a comment are not read, and an address elsewhere (`https:`) is counted and not asked |
| `docs.links_tool` | that check on made-up trees with one thing wrong each (`tools/test_check_links.py`): a file that is not there, a section that the page or another page does not have, a heading that stands in a code block, the number behind a second heading of the same text, a link out of the repository, another spelling of a file, a fragment on a file without headings, a line that the file does not have, an address in an HTML tag, and, in a git work tree, a file that git does not track. And it makes the anchors of thirteen headings of this repository for which GitHub's own anchors are recorded in the test |
| `library.refuses_unknown_compiler` | `cmake/StrictFloatingPoint.cmake` stops the configuration for a compiler whose floating-point flags it does not know (IntelLLVM, MSVC before Visual Studio 2022, two kinds of compiler for C and C++, ...) unless `SHEWCHUK_ALLOW_UNTESTED_COMPILER` is `ON`, and gives every compiler it knows its flags: a clang those of GCC with `-Xclang -ffp-contract=off` in front, and where one language has a clang and the other GCC, each its own. With the opt-in it warns, gives a compiler derived from GCC or clang (ARMClang) the GCC-style flags and any other none. It requires that the target `shewchuk_strict_fp` has the flags as ONE entry, a group, spaced as the project spaces it (`SHELL: -fno-fast-math  -ffp-contract=off`): given one by one, CMake dropped a flag of the project that a consumer had given earlier, and in the usual spacing a consumer's own group of the same flags would make it drop the project's (issue #125). And that a parent directory which has given the very text of that group with `add_compile_options()` is refused, with the entry named, while the same flags in the usual spacing or one by one are not. The compiler is pretended in a project without a language, so the test runs everywhere |
| `library.refuses_clang_cl` | registered with clang-cl only: the guard at the top of `src/predicates.cpp` refuses what it must for a Windows target, where clang names MSVC's floating-point model (`cmake/CheckRefusesClangCl.cmake`). WITHOUT the project's options the source stops at an `#error` with no option at all and with `/fp:precise` (clang-cl's default contracts within an expression, and for this target it says so: `_M_FP_CONTRACT`), with `/fp:fast` and with `/clang:-ffast-math`. BEHIND the project's options, which do not undo them, it stops with `-Xclang -ffp-contract=fast`, `=on` and `=fast-honor-pragmas` (a request to contract is seen for this target, and for no other of the CI; asked of the driver, `/clang:-ffp-contract=fast` and `=on` in that place were refused until issue #125 and are now taken back by the project's `-Xclang -ffp-contract=off`, which the compiler proper reads last: two rows require that they compile), with `/clang:-ffinite-math-only` at the `#error` of that name, and at the `#error` for `_M_FP_FAST` with `/clang:-fno-honor-nans`, `/clang:-fno-honor-infinities`, `/clang:-funsafe-math-optimizations`, the three options of reassociation, `/clang:-fno-signed-zeros` and `/clang:-freciprocal-math`. CONTROLS: the source compiles with the project's options alone, and with `/fp:fast`, `/fp:precise`, `/fp:strict`, `/fp:except`, `/clang:-ffast-math`, `/clang:-ffp-contract=fast` or one of the three `-Xclang` contraction modes in front of them, where a consumer's flags are (with the project's `-Xclang -ffp-contract=off` taken out of the rows, the three and the two rows of the driver's option behind the project's do not compile: tried with clang-cl 22.1.5 on the lines of the guard). A row that compiles where it must stop, or stops at another message, fails the test. These are the rows that `library.refuses_finite_math` and `library.refuses_reassociation`, which are skipped for a compiler with MSVC's command line, require of the others |
| `negative_control.no_fma_call` | the half of `library.no_fma` that looks for a call to the C library's `fma()` (an undefined symbol, listed with `nm` or `dumpbin /symbols`) finds one in an object that makes that call |
| `ci.all_legs` | the aggregate job of the CI workflow, `all-legs`, needs every other job of `.github/workflows/ci.yml` (`tools/check_ci_all_legs.sh`, which is also the first step of that job). Registered where there is a POSIX shell, not on Windows |
| `negative_control.ci_all_legs` | that check rejects copies of the workflow with a job `all-legs` does not need: a new job in front of it, behind it, with a comment behind its key, with a quoted key; a job removed from `needs`; a name in `needs` that is no job; `needs` written as a block list. It accepts a new job that is needed |
| `ci.scripts` | the scripts that the legs of the CI run, on input whose answer is known (`tools/test_ci_scripts.sh`). `tools/ci_show_tests.sh`, with which a leg shows what some of its tests printed in its one `ctest` run instead of running them a second time, on a made-up run of five tests with LF and with CRLF line ends: it prints the output of the tests it is asked for and of no other, also where a test's output has lines that look like the first line of another test's block; each under the verdict of `ctest`'s console output (a test that reported itself as skipped by its exit status is "Test Passed." in `ctest`'s own log, and must be shown as skipped); it shows the first 2,000 lines of a test that printed 300,000 and counts the rest, without collecting them (the first version of the script did, and did not come to an end on the megabytes that failing tests printed in two legs); and it fails for a test that failed or ran into its time limit, where no test matches, where the two files it reads are not of one run, and where the log ends inside a block, also the block of a test that it is not asked to show. Both scripts take the verdicts from `ctest`'s console output, which also has what the failed tests printed: a line there is a verdict only if it is the next of the run's sequence (`ctest` numbers them as the tests end, "1/163", "2/163", ...), and lines of a test's output that look like verdicts (of another run; with the run's total and a number that is not the next; with the next number and another total) change no verdict and no count. `tools/ci_test_counts.sh`, with which a leg for a target the suite was not written on requires that the tests it is there for ran and passed: it counts the verdicts, names a skipped test with the line that says why, fails for a named test that was skipped or did not run, fails for a run whose console output names no test (also where the leg names none), and, for a leg that runs one part of the tests, requires the named tests of that part and that every name is a test of the build. `tools/ci_target.sh`, on the compiler of the build where it has a GCC-style command line: of `fma` and `no-fma` it accepts exactly one, it accepts the size of a pointer and the byte order that the compiler states, and refuses another size, the other byte order, a macro that is defined where the leg says it is not and one that is not defined where the leg says it is. Registered where there is a POSIX shell, not on Windows. See [Other targets](#other-targets) |
| `negative_control.no_fma_vector` | the other half counts exactly six fused multiply-adds in an object written to contain six, all in vector forms (`tests/fma_vector.c`: `fmla` and `fmls` on two lanes, by element and scalar by element on arm64; `vfmadd..pd`, `vfmsub..pd`, `vfnmadd..pd`, `vfnmsub..pd` on x86). These are the forms a contracted build of the library's two-lane code would have, a disassembler does not write them the way it writes the scalar ones (`fmla.2d` for a Mach-O object), and `negative_control.no_fma` is caught by its scalar ones alone. With MSVC it is the only control that reads `dumpbin`'s disassembly, and so it is for clang-cl. Skipped for 32-bit Arm and for s390x, for which no such object is written: what the check reads of their fused multiply-adds is shown by `negative_control.no_fma`, on the contracted 1996 file (in the armv7 leg: 2,101 of them, `vfma`, `vfms`, `vfnma` and `vfnms`, next to 424 multiplications), and for 32-bit Arm by the next row |
| `negative_control.no_fma_conditional` | 32-bit Arm, where the build's flags give the compiler a fused multiply-add: the same check counts exactly the 18 fused multiply-adds and the 16 other multiplications of an object in which every one of them is executed under a condition (`tests/fma_conditional.c`). On that architecture an instruction can carry a condition, which a disassembler writes between the mnemonic and the size, `vfmane.f64` for `vfma.f64`: in Arm state every instruction, in Thumb state those of an IT block. The object has one fused multiply-add and one other multiplication under each of the 14 conditions in Arm state, and an IT block of each in Thumb state; the instructions are written out, so that it does not depend on what a compiler chooses. `negative_control.no_fma` cannot show that these forms are read: the contracted file is caught by its unconditional ones. (Until this control was written the check did not read them, and passed an object with four conditional fused multiply-adds.) A compiler does emit such forms: in the armv7 leg GCC 13.3 has two conditional multiplications, `vmulne.f64`, in the contracted 1996 file and in the reassociated one, which the check did not count before (422 and 579 multiplications; 424 and 581 now); it has none in the library, and no conditional fused multiply-add in the contracted file. Two of the conditions have two names, and GNU `objdump` and `llvm-objdump` print different ones (`cs` and `cc`; `hs` and `lo`): both are known |
| `mutation.table` | the published mutation table ([mutation.md](mutation.md)) is what `tools/mutation.py report` makes of the committed results, both name exactly the mutants of `tools/mutants.json`, and each mutant has the edits it was run with. It does not run the mutants, and it does not check that they still apply to the source (the next test does): see [What the suite notices](#what-the-suite-notices-and-what-it-cannot) |
| `mutation.harness` | the mutation harness itself (`tools/test_mutation.py`; not registered on Windows or without git): it refuses a work directory that it did not make, the repository and everything that contains it; a test run that one of its caps cut off is an error and never "killed"; a test that ctest stopped at its time limit is not counted as failed; of the lines a failing test prints, the ones that say that a predicate returned a wrong result are told from the others, for each test whose output the harness reads (a disagreement with the oracle; a violated relation of the metamorphic tests, but not one about another entry point or about coordinates that are not finite; a seed of the fuzz corpus with a wrong sign or a value that is not finite, but not a filter beyond its bound, a route or a missing seed), and each of those lines is still in the source of its test; `merge` and `report` refuse results that are no verdict and results of mutants whose edits changed; SIGTERM also stops the build it waits for, and so does a signal that arrives while that build is being started; a signal that arrives inside the wait for the build does not leave the harness waiting for good. And every mutant of `tools/mutants.json` applies to the source as it is (`tools/mutation.py verify`): a line that a mutant edits cannot be rewritten without the mutant. It builds nothing of the project |
| `fuzz.seed_corpus` | every checked-in seed of the fuzz target (`tests/fuzz/corpus`, 210 calls) holds the property of the fuzz target, in this build and without a fuzzing engine: the exact sign from both forms of the predicate, the same double from the test-only and the portable build, a route the proofs allow, every trusted filter evaluation within its error bound, NaN and `SHEWCHUK_SIGN_NOT_FINITE` for a coordinate that is not finite. The seeds are bit patterns (no generator and no C library call lies between the file and the call), no two are the same call, and together they take every route of every predicate: the first test, the recheck, stages B, Bx and C (and D of `orient2d`), each fast integer tier inside and outside the floating-point domain, the wide tier behind stage C inside the domain with every number of limbs the domain of the predicate admits (6 to 8 for `orient3d`, 6 and 7 for `incircle`, 6 and 7 for `insphere`), and the wide tier outside the domain with its smallest and its largest number of limbs, 6 and 33. Of the 26 numbers of limbs between those two, every second one (7, 9, ..., 31) must have a seed of some predicate; the other 13 need none, and eight of them have none. For every predicate there are calls that the guard of the first test stopped, among them calls on which that test had passed a wrong sign; for every recorded filter a seed needs at least a fixed share of the error bound; and the corpus has at most 256 files and 100 KB. Prints the route table and how much of that limit is used. See [Fuzzing](#fuzzing) |
| `negative_control.fuzz_property` | the value half of that property (a finite value with the exact sign) IS violated by the pristine 1996 code on the same seeds: it must return a wrong sign on at least 5 of them and a value that is not finite on at least 5 (it does on 24 and on 32 of the 210) |
| `fuzz.planted_tool` | the script that plants defects for the fuzzer, itself (`tools/test_fuzz_planted.py`; not registered on Windows or without git): `tools/fuzz_planted.py` refuses as its work directory the repository, everything that contains it and a directory inside it that git does not ignore; the defects it can plant are the mutants of `tools/mutants.json`, and the six error bounds for which the corpus has a seed each (`--later-bounds`) are among them, each with its seed; and a replay that fails only because a required route has lost its seed is not counted as a seed that shows the defect. It builds nothing and runs no fuzzer: see [Planted defects](#planted-defects). (That the mutants apply to the source is checked by `mutation.harness`, not here: this test also runs in the copies of the tree in which the mutation harness has planted a mutant) |
| `coverage.list` | the list of what the quick tier does not execute of the shipped library (`tests/coverage/uncovered.json`) is well formed: every entry has one of six categories and a reason, no item is named twice, every item names text that stands in the source between the braces of the function it names (or in the macro it names), an item of the category `compile-time` is a `constexpr` function, and a function listed as one the compiler makes no code for is a template or a lambda. It measures nothing. The measurement is the CI leg `linux clang coverage` (`tools/coverage_gate.py run` in a tree built with `-DSHEWCHUK_COVERAGE=ON`), which fails if the quick tier leaves a function, a line or an outcome of a condition unexecuted that is not on the list, or executes one that is. See [Source coverage](#source-coverage) |
| `coverage.gate_selftest` | the script of that gate, on the committed output of llvm-cov and of clang's token dump for a small made-up library (`tests/coverage/selftest`): the items it makes of them are those of that library's list, among them the five functions that the compiler makes no code for and llvm-cov says nothing about (a template that nothing instantiates, an unused member and an elided copy constructor of a class template, two lambdas that nothing calls); and the comparison fails as it must: with an entry removed, with an entry for a line that is executed, with an entry for the first of two equal lines where the second is meant, with an entry whose text is not in the function it names, with an entry of another platform, with llvm-cov's records of a template taken away. `--update` adds a new item without a reason, and the result is not a valid list until the reason is written. The check of `coverage.list` against the sources fails for copies of that list in which a line, a condition, a name or a declaration is no longer what the source has, and for copies of the sources in which a listed line is edited while the same line still stands in another function. Which braces are a function body is checked on a snippet for each form the scan knows. A tool that fails or warns, an empty profile, profiles of another build and a platform without a recorded list end a run as "not measured", not as a finding. In a coverage tree, `coverage.gate_selftest_compiled` repeats it on what that tree's compiler and tools make of the same library |

Tests of third-party code ([comparators.md](comparators.md)), registered with
`-DSHEWCHUK_BUILD_COMPARATORS=ON` (`comparator.gmp_rational` whenever GMP is
found):

| Test | What it proves |
|---|---|
| `comparator.geogram`, `.cgal`, `.indirect`, `.gmp_rational` | the comparator, through its wrapper, has zero wrong signs against the oracle on the quick corpus (`gmp_rational`: on a tenth of it), which also shows that the wrapper adapts the argument order and the sign convention correctly. What a comparator declares about itself is honoured: Geogram's symbolically perturbed zeros are counted separately, its orientation-free in-circle test is compared with the exact sign times the exact orientation, and its in-sphere test is checked on the inputs that satisfy its precondition |
| `comparator.geometric_predicates` | GeometricPredicates is recorded as returning wrong signs (its `orient3d`). The test prints them by kind and by generator family and fails if there are none any more, or if there is one on uniform random input, where a wrong sign would mean a wrong wrapper |

Tests of the algorithm that produces the realistic call streams of the
benchmarks ([benchmarking.md](benchmarking.md#realistic-call-streams)):

| Test | What it proves |
|---|---|
| `delaunay.triangulators` | the incremental Delaunay triangulators of `tests/delaunay.h` (two and three dimensions, not part of the library) are correct when driven by exact signs. For every point-set family of `tests/point_sets.h` (uniform, integer grid, jittered grid, rotated grid, circle or sphere, clusters), at a small and at a larger size and with several insertion orders, the triangulation built with the library's predicates is checked with the exact oracle only: every neighbor link is mutual, every finite simplex is positively oriented, no point is strictly inside a circumdisk or circumball or strictly outside a hull facet (small sets: every simplex against every point; larger sets: every simplex against the opposite vertex of each neighbor), every distinct point is a vertex, and the Euler relation holds. The 1996 reference and the library's other builds must build the same simplices, and where the points are in general position two insertion orders must too. Also: repeated points are skipped and counted; input without enough affinely independent points and an implementation that breaks ties symbolically are refused with an error; the grid families do contain exact ties and the rounded families tests the first filter cannot decide; and, as a negative control, the non-robust predicates of the 1996 file (`orient2dfast` and so on) ARE caught on points of a circle or sphere and on the clusters (by the triangulator, or by the validation), while on uniform points and on the integer grid, where they are right, they build the library's triangulation. `deep.delaunay.triangulators` repeats it with larger sets |

Tests of an experiment that is not part of the library: first filters in
binary32 ([float-filter.md](float-filter.md), section 8, which has the
numbers and what these tests cannot see). The code under test is in
`bench/`:

| Test | What it proves |
|---|---|
| `float_filter.soundness.<predicate>` | at every evaluation of a binary32 filter of `bench/float_filter.h` whose estimate and error bound are finite, the estimate is within the bound of the exact determinant, compared without rounding, and no certified sign is wrong: on the corpus, on a quarter of it rounded to binary32, over the exponent range of binary32 and beyond both ends, on Delaunay call streams, and on directed inputs that must need a stated share of each bound. The library's first filter as a batch kernel would run it returns the library's estimate and error bound bit for bit. Every row the test computes is the row of the committed result file `bench/results/float-filter-soundness.json` (`--expect`), from which the page is written: a stale file, or a platform that computes something else, fails the test. One test per predicate; `deep.float_filter.soundness.<predicate>` repeats it with the deep corpus, without the comparison |
| `negative_control.float_filter.relative`, `.narrowing`, `.underflow` | that check IS failed, for every predicate, by filters with one constant too small (the relative constant, the constant of the conversion term, the allowances for underflow). What each control counts, and how many violations it finds where, is compared with the same file |
| `float_filter.kernels` | the batch kernels (`bench/float_filter_kernels.cpp`: NEON on arm64, the scalar filters elsewhere) return the verdicts of the scalar filters, call by call, also on zeros, infinities, NaNs and batches that do not fill the last vector |
| `bench.float_filter_census_smoke`, `bench.float_filter_bench_smoke`, `bench.float_filter_suite_smoke` | the census, the timing tool and its driver run at a small scale, and no filter certifies a sign that is not the exact one |
| `bench.float_filter_census_standard_set`, `bench.float_filter_census_named_workload` | the census of the standard suite counts a workload that has to be asked for (the `sliver` ones) only when it is named, as `bench_predicates` measures it only then: the documented command gives the streams of the committed file and no others, and a named one is counted |
| `bench.float_filter_suite_selftest` | the driver combines its processes chunk by chunk, every kernel of a stream over the same chunks, on made-up runs whose chunks are known |
| `bench.float_filter_table` | the generated text of [float-filter.md](float-filter.md) is what `tools/float_filter_table.py` makes of the committed result files, the constants of the header are at least what the page's derivation needs (exact rational arithmetic), every stream of a timing file has its kernels compared on the same number of chunks, and sections 11 and 12 of the page name no timed stream outside their generated text. It cannot read prose: the docstring of the script says what that leaves unchecked |

A skipped test is reported as skipped, never as passed.

## The whole finite range

`test_input_domain` compares the library's sign with the oracle's on inputs
from everywhere outside the range of the 1996 paper, in seven families:

| family | inputs |
|---|---|
| upper sweep | a slice of the corpus (25 cases per generator, every stage) rescaled by a power of two so that its largest coordinate has binary exponent T, for every T from 201 to 1023 |
| lower sweep | the same with the lowest set bit of any coordinate at 2^T, for every T from -150 to -1074; and every case of the slice at the four exponents just inside the lower edge of the floating-point domain |
| axes | `orient2d`, `orient3d`: each axis rescaled by its own power of two (the sign is unchanged), so that products underflow next to products that do not and next to factors that amplify them |
| spikes | small integers times powers of two from a list of exponents around the thresholds where products of 2 to 5 coordinates overflow or underflow, zeros of both signs: exact cancellation everywhere |
| subnormal | every coordinate a subnormal number or zero |
| full range | every coordinate with its own exponent from the whole format, repeated coordinates |
| far point | `insphere`: four of the five points close together and one of `a`, `b`, `c`, `d` 2^230 to 2^420 times as far away along z, each of the four in turn; x and y so small that the product of an x and a y difference is rounded in the subnormal range |

plus the insphere call for which the 1996 code was reported to return the
opposite nonzero sign. In the quick tier one case of the slice in 48 is used
per exponent (rotating); `deep.library.input_domain` uses six times as many
and larger random families.

The far-point family is there for one thing the others do not reach: the
guard of the first filter of `insphere` learns the size of the coordinate
differences from four lifted coordinates, one per point `a` to `d`, and a
guard that does not get one of them is wrong only where that point alone is
far away. In this family the rounding of the 2x2 minors decides the sign of
the largest term of the determinant, the error bound knows nothing of it,
and the first filter certifies wrong signs: the first filter of the 1996
code, which computes the same estimate and bound, returns a wrong result on
145 to 169 of the 2,000 quick-tier cases of each role. On about two in
three of them the error bound is above the floor of the guard and above
what the guard asks for differences as small as those of the three near
points, so that only the lifted coordinate of the far point stops the
filter: with that one coordinate withheld from the guard, each of the four
in turn (the mutants `forms.insphere.guard-lift`, `-b`, `-c` and `-d` of
[mutation.md](mutation.md)), the library returns wrong signs on 109, 105,
108 and 111 of the 2,000 cases of that role, on none of another role and
in no other family, and the test fails. Before this family only the
comparison of the two forms of the filter noticed such a guard, as another
route on 59 calls (`library.first_filter_forms`), and no test saw a wrong
sign.

What it requires:

- **the library**: zero wrong signs and zero non-finite results;
- **negative control**: the pristine 1996 code and the library without guard
  and integer stage, on the same inputs, are wrong (wrong sign, NaN or
  infinity) more than 20 times in every family and for every predicate; in
  the lower sweep with finite wrong signs, in the upper sweep with NaN or
  infinity; and they are exact as long as the slice stays within the limits
  recorded in docs/exactness.md;
- **routes**: the test-only build reports the stage and the path of every
  call (`shewchuk_hooked_last_stage`, `shewchuk_hooked_last_path`,
  `shewchuk_hooked_last_integer_tier`). On every case the route must be one
  the proof allows: a floating-point stage behind the first filter only
  inside the floating-point domain (`orient2d`: stage D; its stages B and C
  also under the window) and only one the library has (no stage D of the
  other three predicates), the integer tier that the width and the domain
  select (computed independently in `tests/width.h`), the wide tier inside
  the domain only for `orient3d`, `incircle` and `insphere` and only on a
  call that the 1996 code decides in its stage D, a recheck only inside the
  domain. Over the run every route must be taken at least 100 times per
  predicate: the first test with its guard holding, the recheck, the adaptive
  stages, a fast integer tier inside and outside the domain, the wide tier
  outside the domain and, for the three predicates that have that route,
  inside it; and the guard must have stopped the first test at least 300
  times where the 1996 code returned from its own;
- **the sliver**, a family from inside the floating-point domain, where the
  1996 code is exact and is the witness, not a negative control:
  near-degenerate cases more than 317 bits wide, with the two exponent bands
  of the corpus's `wide_span` families moved apart in steps of ten binades
  up to a few bits short of the widest that the domain of each predicate
  admits (501 of 506 bits for `orient3d`, 422 of 430 for `incircle`, 376 of
  384 for `insphere`, 654 of 659 for `orient2d`: the bands leave room for
  what the configurations and the perturbations do to an exponent). For
  `insphere` the last bits change what runs: six limbs hold 381 bits, and
  the last three widths of its domain, 382 to 384, take seven. For
  `orient3d`, `incircle` and `orient2d` they take no more limbs, but the
  widest cases are the ones nearest to underflow and overflow, which is what
  the proof of the domain is about. So every predicate has the same families
  once more with the bands at the edge of its domain itself: exponents 199
  to 201, and the three exponents at which a full significand has its
  lowest bit at the lowest admitted position or one of the two above it
  (-405 to -403, -252 to -250, -176 to -174 and -130 to -128 for
  `orient2d`, `orient3d`, `incircle` and `insphere`), which gives cases up
  to 659, 506, 430 and 384 bits wide; a perturbation that carries a value
  into the next binade leaves the domain there, and such a case is counted
  and not used.
  On every case: the oracle's sign, from the library and from the 1996
  code; the stage that the stage of the 1996 code implies (its own for B,
  Bx and C, the wide tier of the integer stage where it is D; `orient2d`:
  its own); the 1996 code's value, bit for bit, where a stage of 1996
  decides, and exactly -1, 0 or +1 where the wide tier does. Over the run:
  each of B, Bx, C and the wide tier decides at least 50 cases at every
  number of limbs that the domain admits, 6 to 8 for `orient3d`, 6 and 7
  for `incircle`, 6 and 7 for `insphere`; and at each of the three widest
  widths of every domain at least 200 cases, 50 of them decided by the
  stage that the widest cases end in (the wide tier; stage D of
  `orient2d`). The corpus reaches the wide tier with six limbs only; this
  family is what runs it, and the stages in front of it, at seven and
  eight. In the quick tier: 13,791 cases of `orient3d` (774, 936 and 1,951
  decided by the wide tier with 6, 7 and 8 limbs; at 504, 505 and 506 bits
  206, 406 and 412 of 1,392, 1,595 and 1,249 cases), 9,096 of `incircle`
  (466 and 1,552; at 428, 429 and 430 bits 342, 218 and 95 of 1,511, 966
  and 446), 8,879 of `insphere` (1,325 and 1,369; at 382, 383 and 384 bits
  626, 497 and 246 of 2,065, 1,760 and 883), and 18,363 of `orient2d`, all
  of whose stage-D cases its stage D decides (at 657, 658 and 659 bits 219,
  225 and 134 of 1,281, 952 and 534). (Until the
  review of the change of issue #81 the family of `insphere` ended at 376
  bits and the test said that six limbs were all its domain admits. They
  are not, and a tier compiled for six limbs in the place of the wide tier
  passed every test that looks at a result; with the family at the edge it
  returns 294 wrong signs in the quick tier of this test, none of them at
  382 bits);
- **the far-point family**: with the far point in each of the four roles,
  the first filter of the 1996 code returned a wrong result on at least 100
  of the cases, so that the guard had wrong signs to stop in every role;
- **the test-only build** returns the shipped library's value on every case;
- **no exception flags**: at the corners of the floating-point domain, a call
  that a floating-point stage decides does not raise the underflow or the
  overflow flag, and neither does a call that passes stages B and C and is
  decided by the wide tier behind them; far outside, the unguarded stages do
  (so the check can fail). This is measured on the test-only build. The shipped library built
  by Apple clang 21 or by LLVM clang 22 for arm64 macOS raises a spurious
  overflow or underflow flag in insphere's first filter inside the domain
  (its returned values are unaffected and bit-identical to GCC's): one lane
  of a vectorized multiplication computes a product the source does not
  contain and nothing reads
  ([exactness.md](exactness.md#the-floating-point-environment)). The other
  builds tried do not, clang 18.1 for Linux arm64 among them, but callers
  must not rely on the flags;
- **non-finite input**: NaN for a NaN or an infinity at every coordinate
  position, alone and in combinations, at the case's own scale and at both
  ends of the format; and `SHEWCHUK_SIGN_NOT_FINITE` from the sign-returning
  form;
- **the sign-returning form** returns the oracle's sign on every finite case
  of every family.

What these tests cannot do is validate the guard's thresholds; see the
mutation table in [proofs/input-domain.md](proofs/input-domain.md). That
the code applies the thresholds as the proof states them is the subject of
a test that makes no call of a predicate, `library.filter_guard`.

## The floating-point environment

The guarantee holds in the default floating-point environment only
([exactness.md](exactness.md#the-floating-point-environment)).
`test_fp_environment MODE` pins what happens outside it. It sets the mode
with `fesetround()` and the control register of the target (`MXCSR` on x86,
`FPCR` on arm64, `_controlfp_s()` with MSVC, and on 32-bit Arm the one bit
`FPSCR.FZ`; the code is `tests/fp_modes.h`)
around the calls under test and
nothing else: the generators and the oracle run in the default environment.
Before it counts anything it checks, with a few operations on volatile
operands, that the processor behaves as the mode says. If the test has no
way to set the mode on the target (the two halves of flush-to-zero are one
bit on arm64), it reports itself as skipped. If it has one and the mode does
not show, it fails on the targets where that way is known to work (x86 with
SSE2 arithmetic and arm64 with GCC or clang, MSVC for x86-64), so that
mode-setting code that stops working cannot switch the test off unnoticed;
on any other target it reports itself as skipped.

Inputs, per mode: 200 cases of every generator of the corpus (fewer of the
expensive ones; 18,400 calls), and 2,000 per predicate of each of

| family | inputs |
|---|---|
| subnormal | every coordinate a subnormal number or zero |
| bottom | normal coordinates just above the subnormal range whose differences are exact and subnormal |
| mixed | small integers times powers of two from a list with subnormal and ordinary magnitudes: the ordinary terms of the determinant cancel and the subnormal ones decide |
| underflow | normal coordinates so small that the terms of the determinant are in the subnormal range |

What it requires:

- **the integer stage, called alone** (`src/integer_stage.h` is compiled into
  the test) under the request never to decline, **returns the oracle's sign
  on every case in every mode**; and every call of the library's test-only
  build that its integer stage decides has the exact sign;
- **negative controls**: in every mode but the default one the 1996 code
  returns, on some inputs, another value than in the default environment
  (the mode reached the arithmetic), and under each directed rounding mode
  it returns wrong signs on the corpus slice, where it is exact by default;
- **fixed known-wrong cases**, each with the exact sign +1, which must be
  returned wrong where differences of subnormal size vanish and right
  elsewhere, so that a fix has to update the test: `orient2d` of
  (2^-1074, 0), (0, 2^-1074), (0, 0) returns 0; and five calls, one per
  predicate and a second one for `orient3d` in which no coordinate is
  subnormal, return **the opposite nonzero sign**, decided by the first
  filter with its guard holding (required of the test-only build, which must
  return the shipped library's value on them). In these one subnormal
  difference is a factor of the term that decides the sign; the four
  families above contain no such input
  ([exactness.md](exactness.md#the-floating-point-environment) lists the
  calls);
- **the default mode** is the contract: no wrong sign of the library, the
  test-only build returns the shipped library's values, the 1996 code is
  exact on the corpus slice.

What it prints, without thresholds: per predicate, family and deciding stage
how many signs the shipped library gets wrong in the mode (the stage is the
one the test-only build reports for the same call), and, in the default
mode, how many calls that the first filter decides far inside the
floating-point domain raise the overflow or the underflow flag in this
build.

### The function that reports the environment

`shewchuk_fp_environment()` returns 0 only if the calling thread rounds to
nearest, keeps subnormal numbers and has no floating-point trap enabled, and
otherwise says what is different, or that it cannot tell
([exactness.md](exactness.md#the-check-shewchuk_fp_environment)). Where the
library reads the control register (x86 with SSE2 arithmetic, arm64) it does
return 0 in a thread that has changed nothing, and the test requires that.
On a target of the library's fallback code the function never returns 0, so
this test of the shipped library, `library.api` and `library.api_c` fail
there by construction: a failure that tells a port that the register of its
processor has to be added, on a platform that nobody has examined. Three
such targets have been examined and have legs of the CI: s390x, 32-bit Arm
and WebAssembly. For them, and for no other
(`tests/fp_environment_target.h`), the three tests require of the shipped
library what the fallback code promises: `SHEWCHUK_FP_UNKNOWN` in a thread
that has changed nothing, the rounding bit with it under a directed rounding
mode, and never 0
([Other targets](#shewchuk_fp_environment-on-these-targets)). (The fallback
code is also tested on every target of the CI under another name:
`.portable` below.)
`test_fp_environment_function WHAT` calls the function in every environment the suite
can put a thread in. The modes and the code that sets them are those of the
test above (`tests/fp_modes.h`), which also enables traps: one exception at
a time, through the same register, read back and never taken. On arm64 the
test sets the three bits of FEAT_AFP as well.

For every environment the function is called three times by one function
(`tests/fp_environment_caller.cpp`): before the change, inside it, and after
it is undone. The change and its undoing are callbacks, which is what a call
of `fesetround()` is to the optimizer: a call it cannot see through. In
`register_rounding` the caller makes the change itself, by one instruction
that writes the control register (what `_mm_setcsr()` is), with no call and
no store between the read before and the read inside. Required:

- inside, **exactly the bits the environment implies and no other**; before
  and after, 0;
- **the function writes nothing**: what the test can read of the thread's
  control and status without a floating-point operation (the control
  register, the rounding mode, the status register, the raised exception
  flags) is the same before and after each of the three calls. For this the
  three calls are made twice, once with **every exception flag raised**
  before each call and once with **none raised**. The test writes the flags
  by a store to the status register (the low six bits of `MXCSR`, six bits
  of `FPSR`), which does not trap, also not while the exception is unmasked;
  on a target without such a register it would use the C library, and not
  raise the flags while a trap is enabled. It takes both states. A function
  that clears flags changes nothing where none is raised. A function that
  raises a flag changes nothing where that flag is raised already, and
  after the first of the three calls it is: comparing only around the call
  inside, in whatever state the flags happen to be, sees neither (the first
  version of this test did that, and passed a function that executes
  `msr fpsr, xzr`);
- after the change is undone the processor behaves as in the default
  environment again, by the probe of the test above, run without entering a
  mode;
- `threads`: a thread that rounds up and a thread in the default environment
  ask at the same time, and each gets its own answer, in both directions.
  What a thread starts with when its creator rounds up is the platform's
  choice, and the test requires only that the function says what the
  processor does there (it prints which: the creator's mode on Linux, the
  default on macOS and Windows);
- `default`: also 100,000 further calls with the same answer, the C++ name,
  and what the function makes of every single bit of `MXCSR` and of `FPCR`.
  The decoding is integer code that is the same on every target
  (`src/fp_environment_bits.h`), and the test restates the registers from
  the processor manuals bit by bit, so an x86 runner checks the arm64 table
  and the other way round. That matters for the bits no runner of the CI can
  set: see the table below.

An environment the test has no way to set, or that the processor does not
take, is a skip of that test, never a pass. Where the way is known to work
(`must_show()` and `traps_must_be_settable()` in `tests/fp_modes.h`), an
environment that does not show is a failure.

| Environment | x86-64, 32-bit x86 (GCC, clang, MSVC for x86-64) | arm64, Apple M4 (development machine) | arm64 runners of the CI |
|---|---|---|---|
| three directed rounding modes | set | set | set |
| flush-to-zero alone, denormals-are-zero alone | set (`MXCSR.FTZ`, `MXCSR.DAZ`) | skipped: one bit, `FPCR.FZ`, does both | skipped |
| both together | set | set (`FPCR.FZ`) | set |
| rounding toward zero written to the register by the caller | set (`MXCSR` alone) | set (`FPCR`) | set |
| traps, six exceptions | set (the masks of `MXCSR`) | set (the enables of `FPCR`) | set on the macOS runner; skipped on the Linux runners, whose processor (Neoverse N2) has no trapped exceptions |
| `FPCR.FIZ`, `FPCR.AH`, `FPCR.NEP` | skipped: not x86 | set | skipped: no FEAT_AFP |

On the three targets of the fallback code, what the test can set: on s390x
the three rounding modes (`fesetround()`; the processor has no
flush-to-zero mode, and the test writes no trap mask there); on 32-bit Arm
the three rounding modes and flush-to-zero (`FPSCR.FZ`, both halves at
once, as on arm64); for WebAssembly nothing, because it has one
environment. There the test with every environment (`.portable`) requires
that none was set, and the two controls that write exception flags report
themselves as skipped: the target has no flag to write.

The other builds of the same calls:

- **`.portable`**: the caller against `src/fp_environment.cpp` compiled with
  `SHEWCHUK_FP_ENVIRONMENT_PORTABLE`, which selects on every target the code
  of a target whose control register the library cannot read. It must return
  `SHEWCHUK_FP_UNKNOWN` in every environment, with the rounding bit where
  the C library's `fegetround()` says that the rounding mode is not the
  default, and so never 0.
- **`.lto_fast_math_caller`**: the caller compiled with `-O3 -ffast-math`
  (MSVC: `/fp:fast`) and link-time optimization, against a copy of the
  function built with those flags in front of the project's, in a program
  linked with the fast-math flags. These flags tell the compiler to assume
  the default environment, and the link-time optimizer puts the function
  into its caller, where the three calls stand next to each other. Seen in
  the disassembly: three reads of `FPCR` in the caller with GCC 16, LLVM
  clang 22 and Apple clang 21 on the development machine and with GCC 13.3
  and clang 18.1 on a hosted arm64 runner; three reads of `MXCSR` with clang
  21.1 on x86-64. GCC 15.2 on x86 keeps the function out of line there and
  calls it three times, and so does clang in a sanitizer build. A read that
  the optimizer could compute, or answer from the previous one, fails here.
  Three wrong versions of the function pass every other test and fail only
  in this build:
  - the register read by an assembler statement that is not `volatile`: all
    three compilers leave one read of `FPCR` in the caller, and the function
    returns 0 inside every mode;
  - `MXCSR` read with the intrinsic `_mm_getcsr()`: clang 21 on x86-64
    returns stale answers in a program built with `-fsanitize=thread` or
    `-fsanitize=address,undefined`, and right ones without a sanitizer. The
    first version of the function did that, and the two sanitizer legs of
    the CI failed in these two tests;
  - **`.lto_fast_math_caller_portable`**, the portable code calling
    `fegetround()` directly: GCC takes `fegetround()` for a function of
    memory and merges the call inside the change with the call before it
    when nothing was stored in between, so `register_rounding` returns
    "unknown" where it must return "unknown, and not rounding to nearest"
    (GCC 16 on arm64; the two clangs do not merge them). The shipped code
    calls it through a volatile pointer for that reason. This test is the
    only one that holds the pointer in place, and it does so where GCC puts
    the function into its caller, which was seen on arm64. With GCC on x86,
    which keeps the function out of line there, the direct call was not
    tried.
- **`.fast_math_start_up`**: the same program, asked before `main()` has
  changed anything. With GCC and clang on Linux a link with `-ffast-math`
  brings start-up code that enables flush-to-zero for the whole process
  (`crtfastmath.o`): the processor must then flush, and the function must
  have said so. Where the program starts in the default environment the test
  is skipped.

**`negative_control.fp_environment_function`** runs all of it against a
function that returns 0 in every environment, and passes only if the checks
fail.

**`negative_control.fp_environment_function_clears_flags`** and
**`..._raises_flags`** run all of it against the library's function followed
by a store that clears the raised exception flags, and followed by one that
raises them. Both return the right bits in every environment and do not
only read, which is what a function that asked with `feholdexcept()`, or by
doing arithmetic, would do. Each passes only if the check that the function
writes nothing fails where the flags are in the state that shows the write
(raised before the call for the first, not raised for the second), does not
fail in the other state, and no other check fails. On the development
machine each fails that check for all 63 calls made in the one state and
for none of the 63 made in the other.

## Relations that need no oracle

`test_metamorphic` checks statements about signs that follow from what the
predicates are and that need no exact arithmetic to check. What it compares a
call with is another call of the library, or what is known about the input
from the way it was made. The library promises the exact sign for every
finite input, so each statement must hold exactly, and one violation is a
defect.

Each predicate is the determinant of a matrix with one row per point:
`(x, y, 1)` for `orient2d`, `(x, y, z, 1)` for `orient3d`,
`(x, y, x² + y², 1)` for `incircle`, `(x, y, z, x² + y² + z², 1)` for
`insphere`. The top of `tests/test_metamorphic.cpp` derives that from the
library's code, and each relation from it; four fixed calls whose sign the
public header states in words (`anchor`) tie it to the documented convention.

| Relation | The second call | Its sign must be |
|---|---|---|
| `permutation` | the points in another order: all 5, 23, 23 and 119 permutations other than the identity, those that move the last point included, each applied equally often | the first call's, times the sign of the permutation (counted in inversions) |
| `axis-exchange` | the coordinate axes in another order | times the sign of that permutation: exchanging two axes flips every one of the four predicates |
| `negation` | some axes negated | times -1 per negated axis. All axes negated: `orient3d` and `insphere` flip, `orient2d` and `incircle` do not |
| `mirror-and-swap` | one axis negated or two exchanged, and two points exchanged | the same |
| `scale` | every coordinate times 2^k, where no coordinate overflows or loses a bit: until the largest has exponent 1023, until the lowest set bit is 2^-1074, and by a random power in between | the same |
| `axis-scale` | `orient2d`, `orient3d`: each axis times its own power of two | the same |
| `translation` | every point moved by one vector, where every sum is a double (checked without rounding) | the same |
| `composite` | a random product of the above, the translation excepted | times the product of the factors |
| `plane-lift` | `orient3d` of an `orient2d` case put at a height h, with any apex d; `insphere` of an `incircle` case at a height h, with any apex e | s(h - dz) times the sign of `orient2d`; s(ez - h) times the sign of `incircle` |
| `paraboloid` | `orient3d` of the points (x, y, x² + y²) of an `incircle` case, where every x² + y² is a double (checked without rounding) | the sign of `incircle` |
| `circle-side` | `incircle` (`insphere`) with the other points on a circle (sphere) of known centre and radius | the sign of `orient2d` (`orient3d`) of those points times the side the last point is on, which is known in integers |
| `zero/...` | six kinds of input whose determinant is zero by construction, and transformations of them | zero |
| `forms` | the sign-returning function, on the same input | the sign of what the value-returning function returns |
| `interfaces` | the call from C, from C++ (`shewchuk::`) and under the 1996 names | the same double bit for bit, the same sign |
| `not-finite` | a NaN or an infinity among the coordinates; also with the points permuted, an axis negated, two axes exchanged | NaN, and `SHEWCHUK_SIGN_NOT_FINITE` |
| `anchor` | four fixed calls | +1 |

`insphere` with all five points at one height is zero (the axis-parallel
zero family); the relation between `insphere` and `incircle` is the one of
the table, for four points at one height and an apex.

**What it runs on.** Every case of the corpus, and constructed cases whose
coordinates come from the whole format, subnormal numbers and the largest
binade included (`tests/metamorphic_cases.cpp`; 59,000 in the quick tier):

| Constructed family | What is known |
|---|---|
| two equal points; all points on an axis-parallel line or plane | zero |
| integer points of one circle or sphere (every way of writing 25, 65, 325, 1105, 5525 as a sum of two squares and 9, 49, 81, 169, 1105 as a sum of three), moved by integers and scaled by a power of two | zero |
| reflections of one point in the axes and diagonals; corners of an axis-parallel rectangle or box (the coordinates are arbitrary doubles) | zero |
| power-of-two multiples of one vector (two vectors in three dimensions) | zero |
| each of the above with one coordinate moved to the adjacent double | nothing |
| integer points of a circle or sphere and a last point at the centre, twice as far, on it, one unit off it, anywhere | the side the last point is on, computed in integers |
| every coordinate from anywhere in the format | nothing |
| `thin`: a determinant that is one unit of one axis, with coordinates of one to ten bits on another axis, far away in exponent | nothing; made so that an exact translation along the short axis carries the case from one tier of the integer stage into another |
| `near_rectangle` (`incircle`): integer points below 2^26 that are one unit of area away from a rectangle | nothing; the lifted coordinates x² + y² are doubles |

How many transformations a case gets goes by its width. A case that the fast
tiers of the integer stage hold (for `insphere`: its first three) gets 14 to
17 of all kinds if it is a corpus case and, if it is a constructed one,
every permutation of its points (`insphere`: 24 of the 119), every
permutation of the axes and every set of negated axes. A wider case gets
three in all if it is a corpus case (`insphere`: two) and five if it is a
constructed one (`insphere`: three), of kinds taken in turn: such a case is
not tried in every permutation. Which permutation, which power of two and
which axes is taken in turn too, so that over the run every permutation of
the points is applied equally often (the least used one of the 119 of
`insphere` to 7,920 cases, of the 23 of `orient3d` to 38,627). Half of the
calls of each relation go through the value-returning function and half
through the sign-returning one.

Where the test's time goes decided those numbers. The calls that the slow
routes decide are few and take much of it: in a profile of the `insphere`
test before the last of these choices was made, 2% of the calls made through
the value-returning function were decided by the last stage of 1996 and
took, together with the test-only build's call of the same input, 17% of
the test's time; 0.4% were calls of the wide tier of the integer stage on
constructed cases from the whole format and took 10%. So a wide case gets
few transformations; a constructed family takes one case in ten from the
whole format (the family made for that takes all); `axis-scale` goes as far
as the format reaches one time in sixteen; and a narrow corpus case gets one
`plane-lift`, whose second call is a call of the more expensive predicate.

The counts of the quick tier (979,004 cases), the same with the three
compilers of the development machine (Apple clang 21, clang 22.1, GCC 16.2,
arm64):

| Relation | Comparisons | A nonzero sign required | Not exact for the case, not applied |
|---|--:|--:|--:|
| `permutation` | 4,161,479 | 2,988,952 | |
| `axis-exchange` | 861,708 | 614,942 | |
| `negation` | 1,166,444 | 841,681 | |
| `mirror-and-swap` | 867,195 | 622,822 | |
| `scale` | 2,409,197 | 1,732,886 | 0 |
| `axis-scale` | 434,413 | 321,864 | 0 |
| `translation` | 642,928 | 458,739 | 241,420 |
| `composite` | 1,657,470 | 1,192,258 | 0 |
| `plane-lift` | 562,002 | 354,950 | |
| `paraboloid` | 28,116 | 9,828 | 230,885 |
| `circle-side` | 7,000 | 5,111 | |
| `zero/...` (six kinds) | 535,632 | | 7,072 |
| `forms` | 979,004 | 679,186 | |
| `interfaces` | 244,754 | 169,879 | |
| `not-finite` | 244,760 | | |
| `anchor` | 4 | 4 | |
| all | 14,802,106 | 9,993,102 | 479,377 |

A relation between two zeros cannot see a flipped sign, hence the second
column. The third counts transformations, not cases: a case is translated
more than once. For the zero families every one of them is a translation.
Each count has a minimum
per relation and predicate (`MINIMUMS` in the test: half of today's value, a
margin that is a choice and not derived): a change of the generators that
takes a relation's cases away fails the test instead of silencing it.

**The inputs are recorded.** The test hashes every coordinate of every case
and of every input whose sign it compares, and in the quick tier the hashes
must be the recorded ones (`RECORDED_INPUTS`). The cases and every choice of
the test come from one deterministic stream, so a build with other hashes
has a test whose choices depend on the build, and a violation found there
cannot be reproduced elsewhere. The first version of the test had no such
check, and needed one: two draws stood in two arguments of one call, whose
order of evaluation the compiler chooses, and in the deep tier the number of
compared calls of `orient2d` and of `incircle`, the two predicates that
reach that call, differed between GCC and clang on x86-64 (96,203,253
against 96,201,021; 77,798,163 against 77,798,218). On the development
machine all three compilers evaluate the two arguments in the same order, so
nothing showed there. A defective library can change which comparisons are
made, and with them the second hash: a call that returns no sign for a
finite input gets no transformations. Five of the mutants described below do
that, each of them next to violations.

**What the hashes cannot see is an order that every compiler chooses
alike**, and a second pair of that kind stood in the constructed cases until
a reviewer read every draw: two draws in the two operands of one sum, which
every compiler tried evaluates from left to right. With the right one first
the cases of `incircle` and of `insphere` are other cases. So the sources
are read for it. `metamorphic.draw_order` (`tools/check_draw_order.py`)
reports two draws in one statement unless what stands between them fixes
their order or excludes one of them: `;`, the head of an `if` or a `for`,
`&&`, `||`, `?:`, the comma between two declarators or between the elements
of a list in braces, a call and the draws among its own arguments. On the
sources as they were when the first pair was found it reports four
statements: that pair, this one, and two with a draw on each side of an
assignment, which were rewritten then. It is a reader of text with a small
parser of brackets and statements, not a compiler. It reports what is in
doubt (the two sides of an assignment, `<<`), it fails on what it cannot
read, and a draw it does not recognize it does not see: one made through a
callback that is handed no stream, or in a function of a file it was not
given. It was first registered for the sources of these tests only; it now
reads every source of the tests and of the benchmarks
([The order of random draws](#the-order-of-random-draws)).

**The hashes also depend on the corpus.** They were recorded for one corpus,
the one whose hash `tests/corpus.h` records, and with another the test fails
and prints the values to record, as the hashes of that file do: after a
change of the generators both are recorded again together. The first
version left the comparison out for another corpus and passed, with a line
"NOT COMPARED" in an output that ctest does not show. The rule is one
function, and the self-test that every run of the test begins with requires
of it that hashes recorded for another corpus are a failure.

**Which stages meet.** The test-only build reports which stage decided a
call, and must return the shipped library's value on it. It is asked for
every case itself and for every fourth comparison, not for all: its call
takes as long as the call under test, and asked every time it was about a
third of the test, asked every second time about a quarter. For the
comparisons it is asked about, the test prints how many had which pair of
deciding stages, per relation and predicate. In the quick tier 659,774 of
them compare two calls that different stages decided:

- `scale` takes a case out of the range of the 1996 paper: 280,249 of its
  asked comparisons are between a call that a floating-point stage decides
  and the same case, scaled, decided by an integer tier (244,097 by a fast
  one, 36,152 by the wide one). `plane-lift` compares two predicates on
  different numbers: the first filter of `orient3d` or `insphere` takes
  differences that the two-dimensional case never formed.
- `translation`: where every translated coordinate is a double, the
  differences of the coordinates are the same real numbers before and after,
  and the floating-point stages, which start from the rounded differences
  and their roundoff, compute what they computed. What changes is what reads
  the coordinates themselves: the guard of the first filter, the test for
  the floating-point domain, and the integer stage, which gets other
  integers of another width. So a violation of this relation can only come
  from one of those. Of its asked comparisons 2,327 are between different
  stages: 1,866 between two tiers of the integer stage and 461 between an
  integer tier and a stage of 1996. A translation is drawn axis by axis,
  each axis left out one time in four, so that a case is also moved along
  one axis alone. Of the 955,911 attempts of the quick tier (a constructed
  case of a family made for translations gets up to eight) 666,192 were
  applied; in 41,227 the draw left out every axis, which says nothing about
  the case; and in 248,492 none of the candidates was exact on the axes
  that were tried. The test prints these per predicate and requires that
  every translation found exact was applied.
- `negation` and `axis-exchange` compare two calls that do the same
  operations on numbers of the same magnitudes, and a formula evaluated in
  floating-point arithmetic satisfies both by itself, rounding to nearest
  being symmetric: the naive control below violates `negation` only where it
  overflows. The integer stage and the expansion arithmetic are not
  symmetric in that way, and of the 104 defective builds of the library
  described below 40 violate `negation` and 65 `axis-exchange`, a dropped
  carry of a limb addition among them.

**What a relation reaches.** A comparison of two calls that the first
filter decides says nothing about the code behind it, and no relation is
without those. Of the comparisons whose stages were asked, the first filter
decided both calls in 40.1% for `negation`, 39.8% for `axis-scale`, 38.6%
for `axis-exchange`, 38.5% for `translation`, 36.7% for `mirror-and-swap`,
35.8% for `permutation`, 19.9% for `plane-lift`, 13.1% for `composite` and
5.7% for `scale` (the test prints the counts per relation and predicate).
Some relations reach few routes:

- `negation` and `axis-exchange` compare a stage with itself: 0 and 43 of
  their asked comparisons are between different stages; `translation` has
  the 2,327 above.
- `circle-side`: the compared call is decided by the first filter (796 of
  the 1,750 asked) or by tier 1 of the integer stage (954), never by a stage
  of 1996 or a higher tier. Every case is integers below 2^53 times one
  power of two, so it is at most 53 bits wide. For the same reason tier 1
  decides all 14,164 asked calls of the zero family of integer circles and
  spheres.
- the axis-parallel zero family of `orient2d`: 99.2% of the asked calls
  leave by the branch for two zero products.
- `paraboloid` applies to 28,116 of the 259,001 `incircle` cases (for the
  others a lifted coordinate is not a double), 9,828 of them with a nonzero
  sign. Its `orient3d` call is decided by tier 1 (61%) or by the first
  filter (31%); of the 7,029 asked, 536 by a higher tier and one by an
  adaptive stage of 1996.
- `anchor` is four calls, all decided by the first filter, and the only
  thing in these tests that notices every sign negated (below).

Families that take these relations to the other routes (circles wider than
53 bits, lifted coordinates over several tiers) do not exist.

**Negative controls.** The same test with another subject in place of the
library:

- `negative_control.metamorphic`: the four determinants by the Leibniz
  formula in double arithmetic, with a sign function that turns a NaN into
  zero. Every relation must be violated for every predicate.
- `negative_control.metamorphic_scale_1996`: the pristine 1996 code on the
  `scale` relation. It must be violated for every predicate: the 1996 code
  is wrong at the largest exponents and in the subnormal range.
- `negative_control.metamorphic_negated`: the library with every sign
  negated. It must violate the four anchors and nothing else. On a library
  with any other defect this control fails as well: it is not an independent
  detector.

### What these tests can and cannot show

What follows was measured with the mutation harness on hosted runners
(x86-64 Linux, Clang 21.1.8, Release, quick tier), on the test as described
above: every mutant that `tools/mutants.json` had then, 156 of them, and
fifteen defects planted for
these tests (a tier of the integer stage that returns the opposite sign; two
points exchanged on the way to the integer stage, to the 1996 stages, or
behind a failed guard; a sign-returning function that negates, or that
returns 0 for a NaN). The harness changes the files of `src/` only; two
defects of the wrappers in the public headers were planted by hand, in a
copy of the tree on the development machine. The test has been changed
since in what it counts and requires of itself, not in what it compares
(its inputs are the recorded ones), and seven defects of that run were
planted again on the development machine (Apple clang 21, arm64), each with
the counts and the first cases of the hosted run: the error bound of the
first filter of `orient2d` and of `insphere` divided by 1024, two points
exchanged on the way to the integer stage of `orient3d`, tier 3 returning
the opposite sign, the dropped carry of the fast tiers and that of the wide
tier, and `guard.no-lift-test`.

**They can fail, and they add one kill, which hangs on two cases.** Of the
156 mutants the suite killed 140 with these tests in it, and 139 of those
without them. The one more is `guard.no-lift-test` (the test of the lifted
coordinates dropped from the guard of `insphere`), which the mutation table
of that time, made before these tests existed, listed as surviving the
quick tier and killed by the deep one. ([mutation.md](mutation.md) is now
made with these tests in the tier and has the mutant as killed, with a wrong
result seen, by `library.metamorphic.insphere`.) Two constructed cases
of the family `scaled_vectors_one_ulp_off` violate `permutation`, `scale`
and `mirror-and-swap` under it, in 4 of the 2.8 million comparisons of the
`insphere` test: in both, one point has 2^-1074 on one axis and zero on the
others (the coordinate moved to the adjacent double was a zero), next to
coordinates near 2^188 or 2^248. No test with the oracle saw a wrong sign
of that mutant in the quick tier then (`library.input_domain` does since it
has its far-point family, [above](#the-whole-finite-range)). Under the version of this test that was
measured first (commit f4f5c43) no relation was violated by it and the
mutant survived: the kill depends on the stream of choices. All fifteen
planted defects violate a relation, and all fifteen are also caught by at
least three tests that existed before.

**Where an oracle test sees a wrong sign of the shipped library, a relation
is violated.** Of the 140 killed mutants, 91 return a wrong result that a
test with the exact oracle saw. For 6 of those the shipped object is
unchanged (the portable limb arithmetic and the scalar form of stage C of
`orient2d`, which exist only in other builds): these tests call the shipped
library and its test-only twin and cannot see them. For the other 85 a
relation is violated in every case. For some of them, as for
`guard.no-lift-test`, by very few of the 14.8 million comparisons:

| Mutant | Violations | First in case |
|---|--:|--:|
| `guard.no-lift-test` (above) | 4, `insphere` test only | 227,089 |
| `domain.max-exponent-210` (floating-point domain: largest exponent 210 in place of 201) | 6, `insphere` test only | 143,190 |
| `guard.orient3d.reads-x` (the guard of `orient3d` reads another axis) | 17 | 64,379 |
| `bound.orient2d.A.half` (first test of `orient2d`: half the error bound) | 20 | 155,270 |
| `domain.max-exponent-260` | 69 | 133,826 |

Another stream of choices could miss these, and fewer comparisons on the
slow cases find fewer of them: the version measured first (commit f4f5c43),
which gave those cases more transformations, had 9, 78, 39 and 98
violations for the last four. The planted kinds:

| Defect | Tests that fail: violations, first case |
|---|---|
| first filter's error bound divided by 1024, `orient2d` | `orient2d`: 11,753, case 50,024 |
| the same, `orient3d` | `orient3d`: 214,692, case 10,346; `orient2d` (through `plane-lift`): 12,119, case 70; `incircle` (through `paraboloid`): 93, case 239,101 |
| the same, `incircle` | `incircle`: 154,119, case 10,007 |
| the same, `insphere` | `insphere`: 299,518, case 10,002; `incircle` (through `plane-lift`): 23,312, case 1,288 |
| `orient2d`: two points exchanged on the exact route, behind stage C, in stage D | `orient2d`: 1,109, case 10,021; 69,362, case 10,019; 45,605, case 10,095 |
| `incircle`: two points exchanged on the way to the 1996 stages | `incircle`: 14,918, case 153,753 |
| `orient3d`: two points exchanged behind a failed guard | `orient3d`: 4,696, case 29; `orient2d`: 277, case 312; `incircle`: 219, case 247,162; `insphere`: 29, case 229,902 |
| tier 3 of the integer stage returns the opposite sign | all four: 30,633, 22,469, 17,359, 54,022; cases 124, 10,404, 1,449, 10,002 |
| the wide tier returns the opposite sign | all four: 123,171, 22,084, 11,403, 8,796; cases 1, 1, 33, 143,753 |
| the carry of a limb addition dropped | all four: 60,448, 634,822, 1,097,221, 662,466; cases 124, 33, 33, 1 |
| wide tier: the carry into the highest limb of a sum dropped | all four: 8,795, 24,861, 17,888, 12,120; cases 622, 33, 33, 133,753 |
| `shewchuk_orient2d_sign()` returns the opposite sign | `orient2d`: 1,816,883 in ten relations, case 1 |
| the sign-returning functions return 0 for a NaN | all four, `not-finite` only, every comparison of it, case 1 |
| by hand: `shewchuk::incircle()` hands the C function two points exchanged | `incircle`: 1,372,998 in eleven relations, `interfaces` (43,509 of its 64,751 comparisons) and `anchor` among them, case 1. Of the tests that existed before, `library.api` and `library.lto_fast_math_caller` fail |
| by hand: `orient3d()` of the 1996 names does | `orient3d`: 40,635 of the 58,501 comparisons of `interfaces`, and no other relation, case 1. Of the tests that existed before, `library.api` and `library.api_c` fail |

These are limits of what a failure tells:

- **The failing test names the predicate whose cases were run, not the one
  at fault.** With two points exchanged in `orient3d`, the `orient2d` test
  fails through `plane-lift`, the `incircle` test through `paraboloid` and
  the `insphere` test through `circle-side`: three of four failing tests for
  predicates that are intact. The relation says more than the test's name.
- **A violation says that one of two calls is wrong, not which.**
- **Some defects are found late.** A defect behind the integer stage is
  reached only by the widest families of the corpus, after 130,000 to
  155,000 cases of the predicate.
- **A call made for a relation is a special call.** `plane-lift` gives
  `insphere` four points at one height, so a defect of `insphere` that shows
  only where those heights differ is invisible to it. Planted on the
  development machine (Apple clang 21): `insphere` reading the height of b
  from a, in the integer stage, in the first filter, and in the 1996 stages
  behind the integer stage. The `insphere` test finds 513,675, 671,267 and
  19,617 violations, the first in its case 2, 2 and 133,753. The `incircle`
  test, which calls `insphere` 272,999 times through `plane-lift`, finds
  none. And none of the three violates `negation`, under which that defect
  is symmetric.

A metamorphic test fails under 104 of the 171 defective builds of the
harness (89 mutants and the fifteen planted defects), each time with a
violated relation. `translation` was violated under 62 of them: by a tier
of the integer stage that returns another sign than its neighbours, and by
two points exchanged on the way to the integer stage or to the 1996 stages.
It was not violated by two points exchanged behind a failed guard, in
`orient3d` or in `insphere`; `scale` found those. Among those builds
`interfaces` was violated only by two mutants that corrupt memory (their
result is not a function of their input, and tests crash), and `anchor` by
none: that those two relations can fail is shown by the two wrapper defects
of the table and, for the anchors, by the negated control.

**What they cannot see.**

- *A bound that is too small.* With the error bound of the first filter of
  `orient3d`, of `incircle` or of `insphere` halved, no relation is violated
  in 14.8 million comparisons, and in that run no test with the oracle saw
  a wrong sign either. (Since then `library.filter_soundness` has inputs
  that were constructed for those bounds, and on one of them each the
  halved bound of `orient3d` and of `incircle` returns a wrong sign:
  [mutation.md](mutation.md). The relations still see none.) With that of
  `orient2d` halved, 20 are. Relations are no better than the oracle at
  validating a constant.
- *A change that moves no sign.* In that run 45 mutants (tier limits one bit
  too wide, guard floors, a domain limit, routes) were killed only by tests
  that pin a value, a route or a constant; 16 survived every test, these
  included.
- *A defect that respects the relations.* The library with every sign
  negated violates the four anchors and nothing else.
- *The other builds.* The portable limb arithmetic and the scalar code of
  `orient2d` are not called.
- *Magnitudes.* Only signs are compared, except in `forms` and `interfaces`.

## The order of random draws

The inputs of the tests and of the benchmarks come from deterministic
streams: the `Rng` of `tests/generators.h`, and a `Random` of its own in the
search for the constructed filter inputs. C++ leaves open the order in which
the arguments of one call and the operands of most operators are evaluated,
so a statement that makes a draw in each of two such places stands for two
programs, and which of them a build runs is the compiler's choice. The
inputs of such a test depend on the compiler: a failure cannot be reproduced
with another one, and a count that a document quotes is true for the
compiler it was counted with. `tests/generators.h` states the rule (no
expression makes two generator calls whose order is unspecified), and the
generators of the corpus keep it.

`tests.draw_order` holds every source to it. `tools/check_draw_order.py`,
the reader of text described under
[Relations that need no oracle](#relations-that-need-no-oracle), is given
the directories `tests/`, `tests/fuzz/` and `bench/` and reads every `.cpp`
and `.h` file in them when the test runs, so a new source is covered
without a change to the build. `negative_control.tests_draw_order` runs it
on the same files with two statements planted among them and requires that
exactly those two are reported.

When the check was first run on all of them (issue #108) it reported
statements in four sources, and each was rewritten as statements of their
own, one per draw:

| source | what stood there |
|---|---|
| `tests/test_integer_stage.cpp` | five calls with draws in two or three of their arguments (the exponent and the significand of `std::ldexp` in the scaling test; the bit pattern and the anchor of a worst-case input, twice; the lowest exponent, the pattern and the anchor of `extreme_case()`, twice); two assignments with a draw on each side; and, whose order was fixed but which the check does not read, two declarations of two variables each and ten lines of calls separated by the comma operator, all next to template arguments |
| `tests/test_input_domain.cpp` | one assignment with a draw on each side (the full-range family: which coordinate is copied to which) |
| `tests/search_filter_extremes.cpp` | two draws in the two operands of a sum, and of `<<` |
| `tests/fuzz/fuzz_case.cpp` | the mutator of the fuzz target: two draws in the two operands of a sum, in three statements |

The draws are now made in the order of the old line from left to right; for
an assignment the right side first, which is the order C++17 fixes. That is
the order Apple clang 21 and GCC 16 had chosen on arm64 macOS for every
statement that a printed number depends on: the complete output of the ten
tests that are built from these sources (`integer_stage.*`,
`library.input_domain`, `library.filter_extremes_search` and `_refine` with
their negative control, `fuzz.seed_corpus` with its negative control) is the
same before and after the change, byte for byte, for each of the two
compilers, and the same for both. The comparison can see a changed order:
with the draws of the five calls and of the assignment in
`tests/test_input_domain.cpp` made in the opposite order, the negative
control of `integer_stage.unit` reports other counts (745 for 759 of 4,000
signs wrong, and so on in all sixteen lines) and `library.input_domain`
other counts for its full-range family and its routes. Where no printed
number depends on a statement (the scaling test, the wide tier with every
number of limbs), the output says nothing about its order, and the order
written is that of the source. For the mutator, which the replay does not
call, a hash of 800,000 edits and of 400,000 steps drawn from fixed streams
is the same before and after for both compilers (a scratch program, not in
the tree). What the compilers of the x86-64 legs had made of the old lines
was not measured; the metamorphic tests had such a line that GCC and clang
evaluated differently there (above).

What the check does not see is what its header says: a draw made through a
callback that is handed no stream, in a function of a file it was not given,
or from a generator that is neither of the two classes (the triangulator of
`tests/delaunay.cpp` steps a counter of its own, in a statement of its own).
A function whose body draws is known by its name in every file, so two
functions of one name count as one; a variable is a stream only where it is
declared as one, or in a file that includes the declaration.

## What the suite notices, and what it cannot

[mutation.md](mutation.md) records what happens to wrong versions of the
library: for each mutant of `tools/mutants.json` (error bounds, comparisons,
guard floors, domain limits, tier limits, routing, limb arithmetic, copies
of the wide tier's integers, the checks of the checked build), whether a
`static_assert` stops it, which test fails first, or that nothing does.
The mutants are run by `tools/mutation.py` on hosted runners (the workflow
`Mutation`, started by hand), not by the test tiers. What a change to such
code needs besides passing tests is in [CONTRIBUTING.md](../CONTRIBUTING.md).

## The integer stage and the value contract

The library is no longer bit-identical to the 1996 code: its exact integer
stage (`src/integer_stage.h`) knows only the sign and returns -1.0, 0.0 or
+1.0. What the suite requires instead, with `differential --integer-stage`:

- zero sign mismatches against the oracle, as for every implementation;
- per case, exactly this value: the reference's, bit for bit, if the
  reference decides the case in a stage that comes before the integer stage
  (A0, A; for `orient2d` also B, Bx, C), or if the case's width exceeds 317
  (it falls through to the 1996 stages) and the reference decides it in a
  stage the library has (B, Bx, C; for `orient2d`, D); otherwise the
  oracle's sign as -1.0, +0.0 or +1.0. That "otherwise" is the fast tiers
  of the integer stage for the narrow cases and, since issue #81, its wide
  tier for the wide cases of `orient3d`, `incircle` and `insphere` that the
  reference decides in its stage D. The deciding stage comes from the
  stage-instrumented reference and the width from `tests/width.h`
  (`expected_library_stage()`), which shares no code with the library;
- the hash of all these values equals the one recorded in `tests/corpus.h`.

The recorded reference hash binds the reference itself. The library built
without the integer stage in front of its stages of 1996
(`differential.library_expansion_only`) is held to the reference case by
case: the reference's value, bit for bit, wherever the reference decides in
a stage the library has, and the oracle's sign as -1.0, +0.0 or +1.0 where
it decides in stage D of `orient3d`, `incircle` or `insphere`
(`differential --stages-of-1996`; 135,048 of the 920,000 cases of the quick
corpus). That is every stage of 1996 the library has, on every case the
first filter leaves open and not only on the wide ones that reach those
stages in the shipped library. It has no recorded hash of its own: the
comparison is with values whose hash is recorded.

**The recorded library hash changed with issue #81**, on purpose and for
one reason. Where the 1996 code decides a wide call of `orient3d`,
`incircle` or `insphere` in its stage D, the library returned the largest
component of that stage's expansion and now returns the sign from the wide
tier. On the quick corpus that is 37,855 of the 920,000 cases (16,001,
8,218 and 13,636 of the three predicates; 758,406 of the 18.4 million of
the deep corpus). 13,320 of them changed their bits; the other 24,535 are
exact zeros, which both stages return as +0.0. A differential run between
the library of the revision before and this one, stream by stream, over
both tiers: the hash of 13 of the 106 streams changed (the `wide_span` and
`threshold_wide_span` families of the three predicates), each of the 13 has
cases the wide tier decides, no value differs on a case that the 1996 code
does not decide in that stage D, every value that differs is the oracle's
sign as -1.0 or +1.0, and no sign differs on any case of any stream.

`test_integer_stage` calls the stage directly (the header is compiled into
the test):

- limb arithmetic against the oracle's big integers, for the fixed sizes of
  the fast tiers and for the wide tier's run-time sizes (every number of
  limbs from 1 to 66 for sums, every product size of every number of limbs
  per difference from 1 to 33);
- the wide tier's integers are stored in more limbs than a value uses, and
  the unused ones are never written: in a build with AddressSanitizer they
  are poisoned around every operation and around a copy, so that reading one
  is an error (the sanitizer build is how this is checked; without it the
  test compares the values only). The operands are on the heap: in a local
  variable the sanitizer does not check accesses it can see stay inside the
  variable, and a copy of the whole struct would pass;
- the scaling of doubles to integers against an independent decomposition:
  zeros, negative zero, subnormals, the largest doubles, random bit patterns
  from the whole format, infinities and NaNs;
- force-stage: on every corpus case the stage, as the sole decider, returns
  the oracle's sign or declines; it declines exactly the cases wider than
  317 (the corpus is inside the floating-point domain), uses the tier the
  width selects, and every fast tier and the refusal see at least 2% of each
  predicate's cases. Under the request `always_exact` it decides every case
  (the declined ones in the wide tier; one in 16 of them is run), and under
  `prefer_floating_point` it declines exactly the cases inside the
  floating-point domain;
- worst-case magnitudes: every coordinate at the largest value of the width,
  with every sign pattern, at widths exactly at each fast tier's limit and
  one past it (and around the limb boundaries), anywhere in the exponent
  range of a double; for the wide tier at widths from 318 to 2098, the
  largest a finite input can have; and the wide tier run directly with every
  number of limbs per difference from 1 to 33, at the narrowest and the
  widest width of that number;
- a negative control: a tier forced onto inputs 5 bits too wide returns wrong
  signs;
- non-finite coordinates are reported as such under every request, and the
  library returns NaN;
- in the checked builds (`SHEWCHUK_INTEGER_STAGE_CHECKED`): no addition or
  subtraction overflowed, every intermediate stayed within the bit width the
  proof states for it, the worst-case inputs came within 5 bits of every
  bound (for the wide tier: of the bound at the largest width there is), and
  the negative control tripped the checks. The largest values are recorded
  per tier; a run of the wide tier with five or fewer limbs counts for the
  wide tier, not for the fast tier with that many limbs (checked first, on
  empty statistics).

The `wide_span` generator families exist for the fall-through path: their
coordinates come from two exponent bands at least 269 binades apart, so the
integer stage declines them and stages B, Bx and C of the library, the wide
tier behind them and stage D of `orient2d` stay covered. The `span_tier_4` and `span_tier_5` families are the same
near-degenerate configurations with the bands closer together (140 and 206
binades), for the two widest fast tiers of the integer stage.

## The filters and their error bounds

A filter computes an estimate `det` of the determinant and an error bound
`errbound = constant * permanent`, and decides the call if `|det|` exceeds
the bound. No sign test on sampled input can validate the constant: a filter
whose bound is too small returns a wrong sign only on an input whose
estimate has the wrong sign and still exceeds the bound, and mutants with
smaller constants pass every sign test on the corpus (issue #11). Three
tests go at the filters themselves. They use hooks of the test-only build
(`src/test_hooks.h`): a record of `det` and `errbound` at every evaluation
of a filter, whether or not it certifies, and a switch that makes a stage
pass a call on instead of deciding it (one for `orient2d`, one for the
other three predicates). The recorded filters are stages A, B and C of each
predicate, and the second evaluation of `orient2d`'s first test, which a
call whose error bound is outside the window of that test gets in
`orient2d_outside_window()` if its coordinates are inside the
floating-point domain. The tables call that second evaluation A2. Stages B
and C of `orient3d`, `incircle` and `insphere` stand behind the integer
stage: the shipped flow evaluates them only on calls that are more than 317
bits wide, and [their own section](#the-stages-of-1996-behind-the-integer-stage)
has the test that runs them on every case.

**The claim that is checked** is

    |det - determinant| <= errbound + r max(0, |det| - errbound)

([exactness.md](exactness.md), "Stages"), with `r` = ε for stage A, 2ε for
stage B and 0 for stage C, and the determinant computed exactly with the
oracle's big integers (`tests/exact_determinant.h`); the comparison involves
no rounding. The simpler `|det - determinant| <= errbound` is what the test
was first written to check, and it is false: an estimate that is far above
its bound can be off by more than the bound, because the 1996 bounds leave
the rounding of the last operation to the comparison. Where a filter does
not certify, the claim is the simple one. (For stage B the check first used
`r` = 3ε + 8ε², the constant the 1996 code has for the rounding of an
estimate. The 2ε is the paper's, and for the calls on which the library
trusts stage B it is derived in
[proofs/stage-b-estimate.md](proofs/stage-b-estimate.md), which gets (5/3)ε
from correct rounding and from three theorems of the paper about the
expansion that is summed, not from the sentence of the paper that follows
here. The paper says of stage B's bound that it "takes advantage
of Theorem 23, which shows that" the estimate has a relative error below 2ε
(section 4.3). Its Theorem 23 is about another procedure, COMPRESS; what
applies to the estimate is the remark that follows it in section 2.7, which
is printed without a proof: adding the components of an expansion from the
smallest to the largest "errs by less than one ulp". That holds for
nonadjacent expansions, which round-to-nearest-even produces, and not for
every nonoverlapping one: the components 7 · 2^-56, 1 - 2^-53 and -1 add up
to 0 that way, and their value is -2^-56. With 2ε the check holds on
everything the suite has: both tiers of the corpus, the rescaled slice, the
constructed inputs below, and stage B forced onto every case. For stage B
of `orient3d`, `incircle` and `insphere` the 2ε is the paper's as well, and
it is checked and not derived: the expansions those stages sum are not
nonadjacent, and
[proofs/stage-b-expansions.md](proofs/stage-b-expansions.md) says how far a
derivation gets.)

**The stage decides on what its hook records.** The check would say nothing
about a stage that compares other numbers than the ones it recorded: a bound
that is halved behind the hook line, or a comparison with half the recorded
bound. So for every evaluation "this stage decided the call" is compared
with the comparison of the recorded estimate and the recorded bound, as the
source has it: `>=` for the filters of `orient2d` and for stages B and C of
the other three predicates, `>` for the first filters of those three. Inside
the floating-point domain the two must agree. Outside it, where a guard or a
window can keep a stage whose values certify from deciding, a stage that
decided must have recorded values that certify. `library.filter_soundness`
requires this of every evaluation of the shipped flow,
`library.orient2d_forced_stages` and `library.forced_stages.<predicate>` of
every stage on every case. Twelve inputs on which an estimate EQUALS its
bound, bit for bit (`FILTER_TIES` in `tests/filter_extremes.h`, made by
hand), are where `>=` and `>` differ: the three filters of `orient2d`, the
second evaluation of its first test and stages B and C of `orient3d`,
`incircle` and `insphere` must decide them; the first filters of those
three must not. (The six ties of stages B and C are 331 or 333 bits wide,
as a call must be to reach those stages: a small configuration scaled by
2^190, with one coordinate at 2^-140 that changes neither the estimate nor
the bound.) The three first filters call the same function, each from its
own line, so each has a tie of its own, and the test requires one for every
comparison that has a record: with a tie for
`orient3d` alone, this test passed with a `>=` in `incircle` or in
`insphere` (and so did every other test of the quick tier that was run with
the one in `incircle`: all but the benchmark smoke tests).

What this comparison cannot see is a hook that records a number a little
different from the one the stage compares, unless some input lies between
the two. The ties are such inputs: with a recorded bound that is too large
by one part in 2^40, the estimate of a tie no longer equals what was
recorded, and the test fails. Before `insphere` had a tie of its own, that
record in its hook passed this test.

**`library.filter_soundness`** checks the claim on every evaluation, and
prints per filter the largest fraction of its bound that an evaluation
*needs*: the factor by which the bound, and so the constant, could shrink
before the claim fails for that evaluation. What is left of 1 is the
headroom. Next to it, the largest `|det - determinant| / errbound` among the
evaluations on which the filter did not certify: those are the ones whose
sign the constant decides.

| filter | error bound | needs, quick corpus | needs, deep corpus | not certified, deep corpus: largest error / bound | needs, constructed inputs | not certified, constructed: largest error / bound | constructed: an estimate with the wrong sign is this share of the bound |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` A (the first test) | (3ε + 16ε²) detsum | 0.640 | 0.791 | 0.735 | 0.99999997 | 0.99999997 | 0.667 |
| `orient2d` B | (2ε + 12ε²) detsum | 0.763 | 0.972 | 0.972 | 1 - 10^-15 | 1 - 10^-15 | 0.99999997 |
| `orient2d` C | (9ε² + 64ε³) detsum + (3ε + 8ε²) \|det\| | 0.264 | 0.323 | 0.192 | 0.806 | 0.400 | 0.111 |
| `orient3d` A | (7ε + 56ε²) permanent | 0.473 | 0.568 | 0.467 | 0.99999 | 0.92857 | 0.714 |
| `incircle` A | (10ε + 96ε²) permanent | 0.442 | 0.479 | 0.315 | 0.9972 | 0.698 | 0.599 |
| `insphere` A | (16ε + 224ε²) permanent | 0.282 | 0.355 | 0.247 | 0.932 | 0.597 | 0.431 |
| `orient3d` B | (3ε + 28ε²) permanent | 0.631 | not run | | 0.667 | | |
| `orient3d` C | (26ε² + 288ε³) permanent + (3ε + 8ε²) \|det\| | 0.203 | not run | | 0.203 | | |
| `incircle` B | (4ε + 48ε²) permanent | 0.467 | not run | | 0.750 | | |
| `incircle` C | (44ε² + 576ε³) permanent + (3ε + 8ε²) \|det\| | 0.119 | not run | | 0.148 | | |
| `insphere` B | (5ε + 72ε²) permanent | 0.200 | not run | | 0.569 | | |
| `insphere` C | (71ε² + 1408ε³) permanent + (3ε + 8ε²) \|det\| | 0.091 | not run | | 0.156 | | |

The last six rows are of the shipped flow, in which a call reaches those
stages only if it is more than 317 bits wide and the first filter leaves it
open: 45,499 and 32,202 evaluations of stages B and C of `orient3d` in the
quick corpus, 32,353 and 18,328 of `incircle`, 38,627 and 27,238 of
`insphere`. Their constructed inputs are what the search reached from the
corpus's own best cases (`search_filter_extremes --refine`; the search has
no skeletons for these stages), of the kind *needs* only, and for the deep
corpus the six numbers were not run for this table. On a call that the
first filter leaves open the determinant all but cancels, and the estimates
of these stages then need less of their bounds than on an easy call: forced
onto every case of the quick corpus (`library.forced_stages.<predicate>`,
below), stage B needs up to 0.631, 0.467 and 0.389 of its bound and stage C
0.642, 0.639 and 0.661. Those three numbers of stage C are of its result
term, (3ε + 8ε²) |det|, on easy calls, and say nothing about the constants
26, 44 and 71; and one constructed input of the forced test needs 0.978 of
the bound of stage B of `orient3d`
([what that test does not show](#the-stages-of-1996-behind-the-integer-stage)).

The numbers are the same for every compiler tested: they depend only on the
inputs and on IEEE arithmetic. (The test prints nine decimals, and 1.000000000
for the rows of stage B without a violation: they need all of the bound but
one part in 10^15, computed with exact rational arithmetic outside the test.)
In the corpus the error is beyond `errbound`
itself (which the claim allows for estimates above the bound) on 7 of
4,700,000 deep evaluations of `orient2d`'s first test, by up to 1.125 times;
on the constructed inputs it is up to 1.333 times the bound (`orient2d` A),
1.143 times (`orient3d`) and 1.097 times (`incircle`), and for `insphere`
it stays below the bound (0.994).

**The corpus columns** are the limit of what sampling can say about a
constant. A constant that is smaller by less than the headroom passes the
check on the corpus as it passes every sign test: the deep corpus cannot
tell the 10 in the bound of `incircle`'s first filter from a 5, or the 16 of
`insphere`'s from a 6, and where the constant decides the sign it needs
even less of the bound (the fifth column).

**The constructed inputs** (`FILTER_EXTREMES` in `tests/filter_extremes.h`,
a fixed family of the test) are inputs on which the rounding errors of an
estimate are about as large as they can be and all push the same way. They
come from a search, `tests/search_filter_extremes.cpp`, which is
deterministic and can be run again: the command line of every row that it
printed is in the table, and each is one process of less than five minutes.
Three rows are not its output: one that an earlier review made by hand, and
one each for `incircle` and `insphere` that the review of the pull request
which added the table found with a search of its own, started from the
tool's rows. Those two need more of their bounds than the tool's rows do
(0.9972 against 0.9963, 0.932 against 0.890), and a run of the tool that is
short enough to be a registered test turned out to print a row that needs
more of the first test's bound than the row of its long run (0.99999997
against 0.9999997; that row is in the table now). So the table is what
these searches reached, not the most that a search can reach. The comment at
the top of the search says where each rounding error of an estimate comes
from. To first order that explains the constants: a first filter is a sum
of monomials, every monomial passes through a fixed number of rounded
operations before the last one, and the leading factor of the constant is
that number, with every rounding at its largest (ε relative to the result,
which needs a result just above a power of two and half-way between two
doubles) and all of the same sign: 3 for the first test of `orient2d` (two
differences and a product), 7 for `orient3d`, 10 for `incircle`. The
rounding of the last operation is what the claim leaves to the comparison.
Three kinds of row:

- *needs*: the largest share of the bound that the claim needs, on any
  input. The filter may certify with room to spare; what is at its limit is
  the inequality that the test checks.
- *not certified*: the largest `error / bound` on an input on which the
  filter does not certify, which needs a determinant that all but cancels.
- *wrong sign*: an input whose estimate has the sign the determinant does
  not have (or is not zero where the determinant is), and is this share of
  the bound. With a constant smaller by more than that, the library returns
  a wrong sign on the input, from this filter. These rows turn a constant
  that is too small into a failed sign test: with every error bound halved,
  `orient2d`, `orient3d` and `incircle` return wrong signs on them.

Each row must still need at least the share recorded with it, and no more
than the whole bound. Rows for the first test of `orient2d` are run a second
time scaled by 2^-300, where the call is outside the window and the second
evaluation (A2) decides it.

**What the check can now tell apart.** A row that needs the share s of its
bound fails the check as soon as the constant is smaller than s times the
true one. So the check now fails for a leading factor of 2.9999999 in place
of 3 (`orient2d` A), 1.999999999999 in place of 2 (B), 7.24 in place of 9
(C), 6.99992 in place of 7 (`orient3d`), 9.97 in place of 10 (`incircle`)
and 14.9 in place of 16 (`insphere`), and for anything smaller; with the
corpus alone it was 2.4, 1.95, about 2.9, 4.0, 4.8 and 5.7. It does not
fail for 2.99999995, 1.9999999999999996, 7.25, 6.99993, 9.98 or 14.91 (each
tried). That shows
that the constants are not much larger than the claim needs them to be. It
does not show that they are large enough: that still rests on the paper's
derivations ([exactness.md](exactness.md), "What is and is not
established"), and a search finds inputs, not suprema.

**Where a bound is not reached, and why.** These are counts to first order,
with the search as their evidence. None of them is a proof.

- *`orient2d` A and B, `orient3d`, `incircle`*: the claim needs all of the
  bound, to within 3 in 10^8, 1 in 10^15, 1 in 10^5 and 3 in 10^3. For the
  first test and for `orient3d` what is missing is of second order (the
  significands have to be a little above 1 for products of them to be
  ties); for `incircle` more search would probably get closer, as it
  already did once (0.9963 from the tool, 0.9972 from the review's search).
- *`insphere`*: a monomial passes through 15 rounded operations before the
  last (5 differences, the product, the 2 x 2 minor, the factor z, the two
  additions of the 3 x 3 minor, the three roundings of the lift, the factor
  of the lift, the inner subtraction), and the constant has 16. By that
  count the claim cannot need more than 15/16 = 0.9375 of the bound. The
  tool's search reached 0.890, and the review's search, started from that
  row, 0.932.
- *Stage C of `orient2d`*: its 9 is 1 for the product of two difference
  tails, which stage C leaves out, and 2 each for the four products of its
  correction, their two sums, the difference of the sums and the last
  addition. In the inputs that reach those eight, the two differences of an
  axis share the point c and so their tails, and the two products of tails
  cancel: 8/9 at most. The search reached 0.806.
- *Where the filter does not certify*, some terms have to cancel, and the
  rounding errors of terms that cancel cannot all be aligned. For
  `orient3d` the first of its two additions can contribute only half:
  13/14 = 0.92857, which the search reached (0.928570). For `incircle` no
  two monomials without a difference in common can be the only large ones
  (their size conditions contradict each other), so the rounding errors of
  the differences partly cancel; the best arrangement found by sampling
  real-valued skeletons allows 0.85, the one with powers of two that the
  search uses 0.80, and the search reached 0.698. For `insphere` two such
  monomials exist, which cancel in the last addition, so the count stays
  15/16; the search reached 0.597 (thirty roundings to align while the
  determinant stays within a few units in the last place of zero). For
  stage C of `orient2d` the correction has to all but cancel stage B's
  estimate, and what is relative to their sum is lost (0.400).
- *Wrong sign*: an estimate with the wrong sign is a whole number of units
  in the last place of the terms that cancel, and it is at most the error.
  For the first test of `orient2d` the bound is three such units and two is
  the most a wrong-signed estimate was found to be (0.667); for stage B the
  estimate has more bits and reaches 0.99999997 of the bound.

The same test runs a slice of the corpus rescaled over the whole exponent
range of the format, where intermediate results overflow and underflow.
There the hooks record numbers that are not the ones the 1996 analysis is
about, and the check applies only where the proof says the compared values
are clean, which is where the library lets the filter decide
(`filter_is_trusted()` in `tests/hooked_filters.h` states the rule per
filter: inside the floating-point domain always; outside it, stage A of
`orient3d`, `incircle` and `insphere` only if it certified with its guard
holding, the first test of `orient2d` under its window, stage B if its
estimate is finite, stage C only if it certified). The evaluations the rule
keeps out are counted, and most of them fail the check, tens of thousands
per predicate: the rule is needed, and the check can fail. The slice is also
what reaches the second evaluation of `orient2d`'s first test: 2,762 calls
in the quick tier, on 1,368 of which it does not certify.

**`negative_control.filter_soundness`** is the same test, run on the
constructed inputs only, against one more test-only build of the library in
which the leading factor of every error-bound constant is too small:
2.9999999 for 3 (`orient2d` A), 1.999999999999 for 2 (B), 7.24 for 9
(C), 6.99992 for 7 (`orient3d`), 9.97 for 10 (`incircle`), 14.9 for 16
(`insphere`); and for stages B and C of the three predicates behind
`orient2d`, whose constructed inputs need less of their bounds, 1.99 for 3
and 4.8 for 26 (`orient3d`), 2.99 for 4 and 6.1 for 44 (`incircle`),
2.84 for 5 and 10.6 for 71 (`insphere`): for those six the control shows
that the check can fail, not that it tells a constant from one a little
smaller. It passes only if the check fails for every one of the twelve
filters and for the second evaluation of `orient2d`'s first test: if the
counter of violations that `library.filter_soundness` requires to be zero
(on the corpus, on the rescaled slice and on these inputs) is not zero for
any of them. A control that looks at another computation of the same claim
would pass with that counter dead, and the first version of this control
did. The factors are as close to the true ones as the constructed inputs
detect, at the number of digits written: each is the true factor times a
number just below the largest share of the filter's rows, and with the next
closer values (the list under "What the check can now tell apart") the
check fails for no filter. With one factor as registered and the other five
closer, it fails for that filter alone, for each of the six (that was tried
for the six filters the control had first, not for the six of stages B and
C behind the integer stage). Run by
hand on the whole quick corpus and the rescaled slice, that build fails the
check on no evaluation and returns no wrong sign: the constructed inputs
are what notices it (on one of them it returns a wrong sign), and the ties,
none of which is a tie with other constants.

**`negative_control.filter_extremes_search`** is the search itself against
that build, with the command line of `library.filter_extremes_refine`. The
search reports a violated claim at whichever input it evaluates with the
exact determinant, and this control passes only if it reports one on an
input that no search ends with: under its objectives "not certified" and
"wrong sign" the input a search ends with is not the one that needs the
most of its bound, and the first version of the tool looked at the end of
each search only.

**`library.orient2d_forced_stages`** runs every stage of `orient2d` on every
case of the corpus (issue #14). In the shipped flow a stage sees only what
the stages in front of it could not decide, so it is never run on easy
input. Stage D is called on its own, as the sole decider, and must return the
oracle's sign. For stages B, Bx and C the first test and all three are made
to pass the call on, so that each sees every case and reports whether it
would have decided it; "would decide" must imply the oracle's sign, and the
claim above must hold for B and C on the calls that never reach them in the
shipped flow as well. The switch must not change anything else: the values
each filter records are bit for bit those of the shipped flow, and the stage
that decides in the shipped flow is the first that reports "would decide".
And the first test and stages B and C report "would decide" exactly if the
estimate and the bound they recorded pass the comparison (above, "The stage
decides on what its hook records").
On the quick corpus (235,000 cases of `orient2d`) stage B would decide
123,057 cases, 112,763 of which never reach it in the shipped flow; Bx 81,638
(52,412); C 176,279 (129,405); and 224,184 of the cases stage D decides
never reach it. This test asks stage D for the sign and nothing else; what
its expansions are, and why its sign is the determinant's, is
`library.orient2d_stage_d`, [below](#the-sums-of-stage-d-of-orient2d).

A stage is entitled to a call only where the proofs say so
([proofs/input-domain.md](proofs/input-domain.md)): all of the above is
required for input inside the floating-point domain, which the corpus is. On
the rescaled slice outside it nothing is required of a forced stage; the
test counts how often it would decide wrongly there, and requires that stage
D alone is wrong often (it is on about half of those cases). That is what
the domain test in front of stage D is for.

**`library.orient2d_stage_b_estimate`** is about the order in which stage B
adds the four components of its expansion, `((B0 + B1) + B2) + B3` as in
1996. Mutation testing found that the reversed order passes every test,
value hashes included. The reason turned out to be that no input of the
shipped library can show the difference: stage B runs only behind a first
test that did not certify, the two products then cancel to within a few
units in the last place, and the expansion has at most two nonzero
components (the test file gives the argument; it is checked there
exhaustively in toy floating-point formats with 5 and 6 significand bits, and
on 168,000 near-degenerate 53-bit cases, among them a constructed family
with a nonzero `B0`). So the mutant is an equivalent one for the shipped
flow. The order is visible when stage B is forced onto calls its first test
would decide: on about one random call in 22 the two orders give different
doubles. There the test compares the test-only build, bit for bit, with the
1996 `orient2dadapt()` called directly.

### The sums of stage D of orient2d

Stage D of `orient2d` is the one place where the library takes a sign from
an expansion: it returns the last component of `D = ((B + u) + u') + u''`,
three sums by `fast_expansion_sum_zeroelim()` of the four components of a
`Two_Two_Diff` each. That the last component has the sign of the
determinant was the paper's Theorem 13, which does not hold as printed, and
is now Theorem B of
[proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md) (issue #153):
the operands are nonadjacent, the sum of two expansions of the shape (S)
has the shape (S), and an expansion of that shape is nonoverlapping and in
order. Until then what held the stage was a sign test,
`library.orient2d_forced_stages`. Two tests check the proof itself.

**`library.orient2d_stage_d`**, on the expansions that the library
computes. The test-only build keeps the seven expansions of the stage
(`shewchuk_hooked_stage_d_expansion`, `src/test_hooks.h`; the hook expands
to nothing in the shipped library), and the stage is called on its own, as
the sole decider. What is required of every evaluation, in exact
arithmetic:

| | | a failure would mean |
|---|---|---|
| (R1) | all seven expansions are kept; `B`, `u`, `u'`, `u''` have four components, `C1`, `C2`, `D` at least one and at most 8, 12 and 16, the capacities of their arrays, and the record of the lengths that the routines make for every array they fill says the same; every component is finite, and a result has no zero among its components unless it is the one component zero | the routine or the record is not what the page reads; a length above a capacity is a write past the end of an array |
| (R2) | the nonzero components of `B`, `u`, `u'` and `u''` are in order of increasing magnitude and nonadjacent | Lemma D of the proof is wrong for an input |
| (R3) | `C1`, `C2` and `D` are in order of increasing magnitude, nonoverlapping and of the shape (S) | **Theorem A is wrong for an input**; for `D` out of order or overlapping, possibly a wrong sign |
| (R4) | `C1 = B + u`, `C2 = C1 + u'`, `D = C2 + u''` exactly; `B` is the determinant of the rounded differences and `D` the determinant | an error-free transformation is not error-free, or the stage does not add what the page says |
| (R5) | each result is, component for component, what the algorithm of the proof gives for its operands with the routine's order of two components of the same magnitude; every roundoff of that algorithm is the exact one; and the roundoff of every addition is at most half the lowest set bit of every component that is added after it (Lemma H) | the routine does not compute the algorithm that the theorem is about; or Lemma H, which the theorem is proved from, is wrong for an input |
| (R6) | the stage returns the last component of `D`, bit for bit, and its sign is the oracle's | a wrong sign |

None fails. An evaluation whose record fails (R1) is examined no further
for (R2) to (R5), which read the record; the sign of what the stage
returned is asked of it all the same, so that "(R6) 0" is a statement about
every evaluation. The inputs, and what the test counts without requiring a
number (quick tier):

| | evaluations | with a tail that changes the value | determinant zero; of those with operands that are not all zero; with a `C1` of several components | `C1`: longest; not nonadjacent; not strongly nonoverlapping | `C2` | `D` |
|---|--:|--:|---|---|---|---|
| every case of `orient2d` of the corpus | 235,000 | 120,111 | 62,162; 596; 413 | 8 of 8; 1; 1 | 12 of 12; 34; 9 | 16 of 16; 6; 2 |
| three points near a line, their coordinates spread over up to 60 binades, the third moved by up to two neighbouring doubles | 100,000 | 88,541 | 2,083; 287; 0 | 6 of 8; 1; 1 | 8 of 12; 77; 58 | 10 of 16; 3; 1 |
| two equal points and a third, each of the four coordinates at an exponent of its own up to 150 binades from zero, with a significand that is random, 53 ones, 52 ones or two bits; and two fixed inputs of that kind from the review of the change | 50,002 | 0 | 50,002; 49,576; 45,815 | 4 of 8; 0; 0 | 1 of 12; 0; 0 | 1 of 16; 0; 0 |
| inputs that a search found (`test_orient2d_stage_d --search`), three with such a `C1`, two with such a `C2`, three with such a `D` | 8 | 8 | 0 | 5; 3; 3 | 6; 2; 2 | 8; 3; 3 |

The last column of each triple is the finding about Theorem 13 inside this
stage: a `C1` or a `C2` that is not strongly nonoverlapping is an operand
that the paper's theorem does not admit, so for those evaluations the paper
has no statement about the next sum. The test requires that the eight
inputs show it, each for the expansion it was found for, and that the
family near a line has such a `C2`. (The record of the lengths of the three arrays was
made since pull request #147 and read by no test; it is read here, and the
corpus fills each array to its last component.)

**The family for the sign.** With two equal points the determinant is zero,
`B` and `u''` are zero, and `u'` has the value of `-u`: the stage returns a
zero only if its second sum cancels `C1 = u` against `u'` exactly, and with
the third point many binades away `C1` has several components (on 45,815 of
the 50,002 cases; on the corpus on 413 of the 62,162 cases with a
determinant of zero, near a line on none). A sum that adds the components
in another order than that of their magnitudes still adds up to zero,
because `Two_Sum` is exact in any order, and then in several components
that are not zero: the stage returns the largest of them. So this family is
where the order of the merge shows in the *sign*; on every other input of
the test a routine with the wrong order returns the right sign from
expansions that are out of order ("What it fails on", below). The test
requires that every determinant of the family is zero and that `C1` has
several components on three quarters of it.

**The theorem beyond what the stage gives it.** In stage D the right
operand of every sum is nonadjacent, and the proof has the least room where
both operands have adjacent components (Case 2a of Lemma H). So the test
also calls the library's `fast_expansion_sum_zeroelim()` on 100,000 pairs
of expansions of the shape (S) that are made for that: up to eight
components each, a third of them 53 bits wide (half of those 53 ones) and
a third powers of two, many directly below the next component, the two
operands at nearly the same bit positions and often of one sign. In 30,789 pairs both operands have
adjacent components. (R3), (R4) and (R5) hold for every sum; 1,499 results
are not nonadjacent and 283 of those not strongly nonoverlapping; the
longest has 16 components.

In the deep tier (`deep.library.orient2d_stage_d`): 4,700,000 cases of the
corpus (2,402,424 with a tail that changes the value, 1,242,220 with a
determinant of zero; 18 `C1`, 351 `C2` and 72 `D` are not strongly
nonoverlapping), 2,000,000 cases of the family near a line (2, 1,309 and
29), 1,000,002 cases of two equal points (every determinant zero; a `C1`
of several components on 914,651), and 4,000,000 pairs (1,231,322 with
adjacent components in both operands; 60,776 results are not nonadjacent,
11,378 of them not strongly nonoverlapping). No failure. The quick tier
takes 7 to 9 seconds, the deep tier between three and four minutes (Apple
clang, `-O3`, at background priority on the development machine); both
stay below 3 MB.

Its controls, in every run: the checks of the shapes on eight expansions
written by hand; the library's own `fast_expansion_sum_zeroelim()` on an
operand outside the hypothesis of the theorem, 54 adjacent powers of two
below a component of 53 ones, added to itself, for which the routine
returns `-2, 2^54, -2^54, 2^108`: (R3) and (R5) both say so (the result
overlaps, Lemma H fails) and (R4) does not (the value is exact); the
smallest instance against Theorem 13, `2^53 + 6` and `-1, -2^53`, whose sum
`-1, 6` has the shape (S) and is not strongly nonoverlapping; and an
instance against the paper's Corollary 22, its statement about the other
routine, which stage D does not call: `scale_expansion_zeroelim()` of the
strongly nonoverlapping `1 + 2^-51, 2^51, -2^52` by `2^53 - 3` returns
`0x1.ffffffffffff4p-1, 0x1p+51, -0x1.ffffffffffffap+103`, which has the
shape (S) and is not strongly nonoverlapping
([proofs/stage-b-expansions.md](proofs/stage-b-expansions.md), section 2).

**What it fails on.** Nine defects were planted, one at a time, in a copy
of the tree (`src/predicates.cpp`; the test of the quick tier, Apple clang,
`-O3`). The counts are of the corpus, then of the family near a line, then
of the two equal points, then of the pairs (a count that is left out is
zero):

| planted | the first line the test prints | (R1) to (R6) that fail |
|---|---|---|
| `fast_expansion_sum_zeroelim()`: the main loop takes the larger of the two heads | `(R3) DOES NOT HOLD: A RESULT OVERLAPS OR IS OUT OF ORDER` | (R3) 133,914; 72,718; 58,382; 75,702. (R5) the algorithm 152,007; 90,061; 44,225; 78,405, Lemma H 27,480; 3,213; 14,157. **(R6), the sign: 0; 0; 14,157** |
| the same, with all three comparisons of the routine inverted | the same | (R3) 134,661; 74,242; 65,810; 87,267. (R4) 37,474; 5,538; 0. (R5) the algorithm 142,517; 93,051; 45,815; 88,938, Lemma H 35,048; 3,076; 19,995. **(R6), the sign: 0; 0; 19,995** |
| the same loop writes roundoffs that are zero | `(R1) a component that is not finite, or a zero among the components of a result` | (R1) 234,568; 100,000; 50,002. Pairs: (R3) and (R5) 76,355. (R6), asked of every evaluation: 0 |
| `Two_Sum_Tail`: the roundoff of `b` is subtracted | `(R4) B is not the determinant of the rounded differences` | (R2) 616; 959; 807. (R3) 2,637; 3,400; 772; 25,016. (R4) 278,309; 188,926; 36,318; 56,114. (R5) 18,944; 18,118; 1,111; 56,115. (R6) 9,200; 10,788; 35,207 |
| `Two_One_Diff`: the two results of its `Two_Sum` are exchanged | `(R2) DOES NOT HOLD: the components of a Two_Two_Diff are not nonadjacent and in order` | (R2) 141,627; 85,828; 76,353. (R3) 64,497; 45,270; 68,000. (R4) 30; 0; 0. (R5) the algorithm 15; 0; 0, Lemma H 64,490; 45,266; 68,000. **(R6), the sign: 0; 0; 0** |
| stage D: the third sum takes `C1` in the place of `C2` | `(R4) a result is not the sum of its operands` | (R4) 186,590; 146,462; 99,152. (R5) 93,846; 73,987; 49,576. (R6) 7,258; 14,907; 49,576 |
| stage D returns the smallest component of `D` | `(R6) THE SIGN: what the stage returns is not the last component of D, or has not the sign of the determinant` | (R6) 121,729; 77,512; 0 |
| the hook keeps `C2` where it should keep `D` (a defect of the record, not of the library) | `(R1) the record is not the seven expansions of the stage, or an array was written past its end` | (R1) 44,334; 32,707; 0. (R4) 40,722; 38,638; 0. (R5) 21,082; 20,667; 0. (R6) 2,618; 9,402; 0 |
| the array `D` has 15 components | does not compile: `static_assert ... "a sum has at most the components of its two operands together"`, `120 == 128` | before that assertion was written: (R1) on every evaluation |

**The order of the merge and the sign.** Until the review of the change the
test had no input on which a wrong order of the merge gives a wrong sign:
with the first defect of the table it reported "(R6) 0", and (R3) and (R5)
alone saw the defect. Such inputs exist, and the review found them: two
equal points and a third far away in exponent, for which the stage with
that defect returns a nonzero value for a determinant of zero, for example

    a = b = (-0x1.fffffffffffffp-188, -0x1.ffffffffffffep-105),  c = (-0x1.0000000000200p-118, 0x1.ffffffffffffep-167):   D = 0x1p-396, -0x1p-396
    a = b = (0x1.ffffffffffffep-7, 0x1.ffffffffffffep-7),        c = (0x1.fffffffffffffp-119, -0x1.0002000000000p-94):   D = 0x1p-229, -0x1p-229

(the two fixed inputs of the family, with the `D` that the defective
routine gives). On the family the defect returns a wrong sign on 14,157 of
50,002 cases, and on 19,995 with all three comparisons inverted. Two
defects of the table still return the right sign on every case of the
test: the zero roundoffs that the main loop writes, which (R1) sees on
nearly every evaluation, and the exchanged results of `Two_One_Diff`, which
(R2), (R3) and Lemma H see tens of thousands of times in each family. A
test of the sign, which is all that `library.orient2d_forced_stages` asks
of stage D, sees neither. (Other tests do see a wrong order of the merge
and the exchanged results: `library.expansions` compares the routine with
the 1996 routine component for component, and the value hashes change.)

**The sign where the record fails.** With zero roundoffs written, (R1)
fails on all but 432 evaluations, and the test as it was before the review
returned from an evaluation there, so that its "(R6) 0" was a statement
about 432 evaluations. The sign is now asked first. That defect returns
the right sign on every evaluation (the count above); with a second defect
planted beside it, the stage returning the smallest component of `D`, the
test reports (R6) on 170,702 cases of the corpus, 97,867 near a line and
all eight fixed inputs, where the test before the review reported 432, 0
and 0.

**`expansions.toy_formats`**, exhaustively where everything can be
enumerated. A proof can be wrong, and a test on 53-bit inputs sees a
vanishing part of them; in a format of 4 or 5 significand bits every
operand whose bits lie in a window of a few positions can be tried. The
program has integers for numbers and a rounding of its own, includes
nothing of the library, and has the routines of `src/predicates.cpp`
(`Fast_Two_Sum`, `Two_Sum`, `Two_Diff`, `Two_Two_Diff`,
`fast_expansion_sum_zeroelim`) ported statement by statement. Per format:

| | what is enumerated | required |
|---|---|---|
| (T) | every pair of numbers of a window, zero among them | `Two_Sum`, `Two_Diff`, and `Fast_Two_Sum` with the larger operand first, return the rounded result and the exact roundoff |
| (D) | `Two_Two_Diff` of every two pairs of a window that are as `Two_Product` returns them (both zero; a zero tail; a tail below the product and nonadjacent to it) | the four components add up exactly, and the nonzero ones are nonadjacent and in order |
| (P) | every pair of expansions of the shape (S) with up to a number of components in a window, with both orders of two components of the same magnitude | the sum has the shape (S), adds up exactly, Lemma H and Lemma R (the bound for the roundoffs so far that Lemma H is proved with) hold at every addition, the exact sum of every addition but the last is at most `(2^p + 1/2) λ` in magnitude, with `λ` the lowest set bit of a component still to come (statement (3) of the proof: what the three cases of the proof of Lemma H have in common), the last component has the sign of the value; and the port of the routine returns, component for component, what the algorithm gives with the routine's order |
| (H) | one fixed instance per format, the place where the proof of Lemma H has no room: the expansion `2^(p-1) - 1, 2^p, (2^p - 1) 2^(p+1)` added to itself (four bits: `111, 10000, 111100000`, which gives `-10, 10000, -100000, 10000000000`; five bits: `1111, 100000, 11111000000`) | the operand has the shape (S) and is not strongly nonoverlapping; exactly one addition is at the bound (3), the fifth, and there the running sum is `(3/2) λ`, the component `(2^p - 1) λ`, the exact sum `(2^p + 1/2) λ` and the roundoff `λ/2`, which are the four equalities of Case 2a of the proof; Lemma H holds; the sum is `-2, 2^p, -2^(p+1), 2^(2p+2)` and has the shape (S); the port returns it |
| (Z) | every pair of nonadjacent expansions of up to four components in a window, each written into an array of four with its zeros at every possible place | the routine returns what it returns for the components alone |
| (C) | every chain `D = ((B + u) + u') + u''` whose four operands are nonadjacent expansions of up to four components in a window, or zero, computed by the port; the results of a sum are kept as a set, so that every distinct `C1` meets every `u'` and every distinct `C2` every `u''` | all of (P) for each of the three sums |
| (13) | among the sums of (P), those of two nonadjacent operands; among the chains, the `C1` and `C2` | some are not strongly nonoverlapping: the search finds the counterexamples to Theorem 13, none is written into it. The first it prints is `1, 100, 10000` and `-11010`, which give `1, -110` |

The windows, and the counts with 4 and with 5 bits:

| | quick tier | deep tier |
|---|---|---|
| (T) window; pairs | 9; 12,321 and 36,481 | 12; 25,281 and 82,369 |
| (D) window; calls | 7; 281,961 and 413,449 | 9; 2,941,225 and 6,245,001 |
| (P) window, components; expansions; sums | 7, 3; 1,686 and 1,862; 3,982,176 and 4,751,872 | 10, 3; 15,974 and 21,862; 316,131,072 and 584,983,488. And 8, 4; 6,262 and 6,934; 60,189,312 and 72,341,632 |
| (P) of those, results that are not nonadjacent; that have the shape (S) and are not strongly nonoverlapping | 64,864 and 40,576; 11,976 and 14,868 | 7,400,192 and 7,894,216; 1,333,412 and 1,826,584 (window 10) |
| (13) sums of two nonadjacent expansions; not strongly nonoverlapping | 772,208 and 990,864; 2,124 and 4,452 | 106,103,824 and 178,837,072; 356,984 and 452,748 (window 10) |
| (P), (C) sums with an addition at the bound (3), counted and not required | 0 and 0 | 88 and 0 in (P) with window 10; 0 and 0 in the others |
| (Z) window; calls | 5; 390,625 and 474,721 | 6; 2,719,201 and 3,157,729 |
| (C) window; operands; sums of the three steps | 7; 795 and 907; 3,222,119 and 3,094,215 | 9; 5,115 and 6,091; 164,941,075 and 145,522,877 |
| (C) distinct `C1`, `C2`; of them not strongly nonoverlapping; `D` that are not | 977, 1,421; 42, 42; 1,766. And 749, 1,121; 52, 52; 2,388 | 7,306, 12,200; 592, 1,524; 115,087. And 5,508, 7,488; 360, 268; 73,587 |

No sum of any row is without the shape (S), none has a last component with
another sign than its value, neither Lemma H nor Lemma R fails at any
addition, and no exact sum is beyond the bound (3). The quick
tier takes 3 seconds and 2 MB, the deep tier six to six and a half minutes
and 9 MB (Apple clang, `-O3`, at background priority on the development
machine, where it was run as its two formats one after the other: 157 and
198 seconds in one run, 180 and 204 in another).

The instance of (H) was found by the review of the change, which also
found that the quick tier never reached it: the bound of Case 2a is
attained only by operands that need a window of `2p + 1` positions, 9 for
four bits and 11 for five, and the windows of (P) are 7 in the quick tier
and 10 and 8 in the deep tier. So the exhaustive part meets an addition at
the bound in the deep tier and for four bits only (88 sums; 8 in a window
of 9), and for five bits not at all; (H) has the instance for both formats
in every run. With one bit more below it the lemma fails (control 7,
below).

**`negative_control.expansions.toy_formats`** runs the same checks where
they must fail, for both formats:

| | | found (4 and 5 bits) |
|---|---|---|
| 1 | ties rounded away from zero, every pair of nonadjacent expansions (window 7, three components) | 34,332 of 772,208 and 30,560 of 990,864 sums are without the shape (S); the first: `1` and `10, -11000, 1000000` give `1, -10, 101100` |
| 2 | ties to even, every expansion that is nonoverlapping and in order and no more, added to itself (three components, window of three times the bits) | 160 and 372 sums overlap, and Lemma H fails on 1,880 and 10,552, each with an exact sum beyond the bound (3) |
| 3 | ties to even, every expansion with runs of adjacent powers of two (which (S) excludes), added to itself | 4 and 4 sums overlap: `1, 10, 100, 1000, 10000, 111100000` gives `-10, 100000, -100000, 10000000000` |
| 4 | `Fast_Two_Sum` with the smaller operand first | not exact on 2,240 of 9,025 and 5,280 of 25,281 pairs |
| 5 | `Two_Two_Diff` of two pairs that are adjacent | 7,808 of 200,704 and 32,000 of 1,327,104 results are not nonadjacent |
| 6 | Lemma R with half of its bound, on every pair of expansions of the shape (S) (window 7, two components) | the roundoffs so far are beyond it in 145,588 and 237,560 sums: the bound that is checked is not one that holds with room to spare |
| 7 | the instance of (H) with one bit more in its smallest component, `2^p - 1` in the place of `2^(p-1) - 1`, which is then adjacent to the component above it: nonoverlapping, in order, and not of the shape (S) | the running sum of the fifth addition is `2λ` where the proof has `(3/2) λ`, the exact sum `(2^p + 1) λ` is beyond the bound (3), the roundoff is `λ`, twice what Lemma H allows, and the sum overlaps: `1111, 10000, 111100000` added to itself gives `-10, 100000, -100000, 10000000000`, and `11111, 100000, 11111000000` gives `-10, 1000000, -1000000, 1000000000000` |

The value is exact in every one of them, and the port agrees with the
algorithm: what fails is the shape, as it should.

**What these two tests do not show.** The toy formats have 4 and 5 bits and
windows of at most 12 positions; binary64 has 53 bits, and no window. The
test of the stage sees the inputs it is given: 385,010 in the quick tier.
The statement for every input is the proof; the tests are there because a
proof can be wrong, and each statement that they check is one that a single
input would refute. Not every statement of the proof is checked: Lemma E(b)
and the separate bounds of the three cases of the proof of Lemma H are
checked by no test of the tree (only what the three have in common, (3),
and that in the toy formats alone), and Lemma R is checked in the toy
formats and not on the expansions of the library. A format of 6 bits is
not in a tier: `test_expansion_sum_toy plan 6 9 7 9 3 0 0 5 7` runs one
(170 million sums of pairs in a window of 9 and the chains in a window of
7, no failure, 24 seconds), and the review of the change reports 1.07
billion sums and 150 million stages with 6 bits from a program of its own,
without a failure. Neither test says anything about the scaling of an
expansion (`scale_expansion_zeroelim`), which stage D does not use, beyond
the one instance against Corollary 22 (issue #157).

### The stages of 1996 behind the integer stage

Stages B, Bx and C of `orient3d`, `incircle` and `insphere` decide a sign
only for a call that the first filter leaves open, that is more than 317
bits wide (the integer stage decides everything narrower) and that lies
inside the floating-point domain. So they are never run on easy input and
never on narrow input; until `library.forced_stages.<predicate>` what held
them was that the library returns the 1996 code's value and stage wherever
the corpus and the sliver family reach them.

**The switch.** The test-only build has a force-stage switch for the three
predicates (`shewchuk_hooked_pass_on`, `src/test_hooks.h`): the first
filter, the integer stage where it is asked first, and stages B, Bx and C
each pass a call on instead of deciding it, and record whether they would
have decided. With all five passing on, every stage sees every case, and
the call ends in the integer stage asked with the request that it cannot
refuse, which is then the sole decider. Unlike the switch of `orient2d`,
this one can send a call where the library never sends one: stages B, Bx
and C onto input outside the floating-point domain. That is the negative
control.

**What is required** on every case inside the floating-point domain (the
corpus, and the part of a rescaled slice of it that is still inside):
"would decide" implies the oracle's sign; the claim of stages B and C,
checked exactly; "would decide" is the comparison of the recorded estimate
and bound; the recorded values of the forced call are bit for bit those of
the shipped flow, and the stage that decides in the shipped flow is the
first that would have; the call that all pass on returns exactly the sign.
In the quick corpus:

| | cases | A would decide | the integer stage, asked first | B | Bx | C |
|---|--:|--:|--:|--:|--:|--:|
| `orient3d` | 225,000 | 69,727 | 174,427 (64,653) | 84,359 (81,281) | 66,120 (55,901) | 158,609 (142,408) |
| `incircle` | 235,000 | 76,808 | 199,423 (73,584) | 105,460 (102,645) | 88,716 (77,506) | 165,562 (155,452) |
| `insphere` | 225,000 | 69,022 | 181,563 (64,212) | 80,753 (79,513) | 68,402 (58,253) | 152,528 (138,926) |

(in brackets: of cases that never reach the stage in the shipped flow). No
wrong sign and no violated claim. The error of stage B's estimate is beyond
the plain bound on three evaluations of `orient3d`, by up to 1.228 times,
all on calls far above the bound, where the claim allows it.

**The expansion of stage B.** The claim of stage B is the paper's, and
[proofs/stage-b-expansions.md](proofs/stage-b-expansions.md) says why it is
not derived: the paper's theorem about the sum of two expansions (Theorem
13) does not hold as printed, so that what the expansion of stage B is
known to be is less than the paper says; and the constants leave less room
than a worst-case count of the roundings needs. What can be derived covers
every decision of stage B except one on an estimate that equals its bound
(for `insphere`: that is among the four doubles from the bound up), for an
expansion of the shape (S). That shape is proved for `orient3d` and
`incircle` since issue #153
([proofs/fast-expansion-sum.md](proofs/fast-expansion-sum.md), section 9,
with the paper's Theorem 19 for the scalings) and observed, not proved, for
`insphere`, which scales sums. The test-only build
keeps the components that stage B summed, and the test checks every link of
that derivation on every evaluation, in exact arithmetic (for `insphere` in
the quick tier the three links that need exact determinants on one
evaluation in three): the shape; that the components add up to the
determinant of the rounded differences; that the estimate is within
(20/7)ε of that; that the rounded differences and the rounded permanent are
within the counted roundings. None fails. What it observes without
requiring it, on the quick corpus:

| | expansions that are not nonadjacent | of those: not strongly nonoverlapping, as the paper defines it | largest \|estimate - sum\| / (ε \|estimate\|) | decisions of stage B that the derivation does not cover |
|---|--:|--:|--:|--:|
| `orient3d` | 88 | 43 | 1.484 | 0 |
| `incircle` | 199 | 106 | 1.500 | 0 |
| `insphere` | 300 | 156 | 1.480 | 0 |

The second column is the finding about Theorem 13 (the test requires that
it is not zero, and has the smallest instance as a fixed check: the
library's `fast_expansion_sum_zeroelim` on 2^53 + 6 and -1, -2^53 returns
-1 and 6). The third is below the 2 of the paper's remark on everything the
suite has; for a strongly nonoverlapping expansion written by hand it is
2.5, which the test also shows. The ties of `tests/filter_extremes.h` are
decisions that the derivation does not cover; the quick corpus has no
other, and the deep corpus, with stage B forced onto every case, has 6
among the 1,682,704 decisions of stage B of `orient3d` and 52 among the
2,103,828 of `incircle` (estimates that equal their bounds, on cases that
the corpus places at the thresholds of the stages). The claim holds on
them. In those deep runs (4.5 and 4.7 million cases) stage B needs up to
0.664 and 0.524 of its bound and stage C 0.656 and 0.667, the estimate is
off by at most 1.497 and 1.500 ε of itself, 890 and 1,774 expansions are
not strongly nonoverlapping, and the longest have 22 and 52 components.
The deep tier of `insphere` passes in the Release legs of the CI; its
numbers are not on this page.

**The capacities.** The arrays of stage B have the capacities that Lemma L
of [proofs/input-domain.md](proofs/input-domain.md) gives: the sum of the
operands' for a sum, twice the operand's for a scaling. The test-only build
records, for every array that the two expansion routines fill, how many
components were written; the test requires that no array is written past
its end, on any case, also on the cases outside the floating-point domain.
How full the arrays get:

| | the quick corpus, on the calls that the first filter leaves open (the build without the integer stage in front) | with stage B forced onto every case | constructed inputs, inside the domain | stage B forced onto the rescaled slice outside the domain |
|---|--:|--:|--:|--:|
| `orient3d`, `fin1` (24) | 15 | 21 | 23 | 24 |
| `incircle`, `fin1` (96) | 39 | 49 | 66 | 96 |
| `insphere`, `fin1` (1152) | 116 | 116 | 265 and 274 | 1152 |

*Inside the floating-point domain.* The constructed inputs are where two
searches stopped: one that the test can run again
(`test_forced_stages --search-fillers`; the command lines are in the test),
and for `insphere` a longer annealing search that the review of the test
ran with a program of its own, which found 274 components where the first
ended at 265 (for `orient3d` and `incircle` it ended where the first did,
at 23 in every one of 30 restarts and at 63 to 66). They fill the arrays of
the first scalings (8 of 8) and come to 15 of 16 and 23 of 24 for the two
sums of `orient3d`; for `incircle` and `insphere` they stay far from the
capacities (45 of 64, 158 of 576). **No input inside the domain is known
that fills the last array of a predicate**, and the rows are not maxima: a
search that ran longer found a longer one. An array is full only if none of
the additions that filled it and its operands left a zero roundoff; why the
sums of sums stay below that count is not explained
([proofs/input-domain.md](proofs/input-domain.md), "The capacities of the
arrays", also has the measurement against the explanation that this page
gave first). That the count of Lemma L cannot be reached inside the domain
is not proved, and no capacity is reduced.

*Outside it* the count is reached. The test forces stage B onto the part of
the rescaled slice that is outside the domain, which the library never
does. Where a product overflows there, its roundoff is a NaN, a NaN is not
zero, and the routines eliminate nothing: every array of every predicate is
written to its last component (8, 16 and 24 of `orient3d`; 8, 16, 32, 64
and 96 of `incircle`; 8, 16, 24, 48, 96, 192, 288, 576 and 1152 of
`insphere`), on a fifth to a quarter of those calls (59,445, 60,158 and
51,862 in the quick tier; every component of those expansions is a NaN).
The test requires that of each array. So the sanitizers of the CI, which
run the quick tier, see every array of stage B written to its end, and
**an array that is one component too small is written past its end by this
test**: with
`double fin1[23]` in `orient3dadapt()` and the `static_assert`s that tie the
capacities defined away, AddressSanitizer stops the test with a
stack-buffer overflow (a write of 8 bytes behind `fin1`, in
`fast_expansion_sum_zeroelim` called from `orient3dadapt()`); without a
sanitizer the build records 24 components in an array of 23, and the test
fails on a length above its capacity and on a capacity that its table does
not have.

**Outside the floating-point domain** no stage is entitled, and the library
runs none of B, Bx and C. Forced onto the rescaled slice there, stage B
decides with a wrong sign on 57,360 of 223,676 cases of `orient3d`, 70,215
of 244,361 of `incircle` and 70,773 of 240,816 of `insphere`, and stage C
on 57,730, 70,416 and 71,003; the test requires one case in ten for each.
Almost all of them are one kind of decision: an estimate and an error
bound that are both zero after underflow, which `>=` certifies, with the
"sign" zero for a determinant that is not zero. The test counts those
apart. What is left, a decision on an estimate that has a sign or is not
finite, are 177, 172 and 218 cases for stage B and 435, 282 and 385 for
stage C, and the test requires 100 of each, so that the control does not
rest on the zeros alone. (With `>` in the place of `>=` in the stage, which
no longer decides on any tie, 166, 168 and 211 wrong decisions of stage B
are left and 334, 279 and 381 of stage C: planted by hand.)

**What this test does not show.**

- *The constants of stage C.* No evaluation of this test or of
  `library.filter_soundness` requires the 26, 44 and 71. Where stage C needs
  most of its bound (0.642, 0.639 and 0.661 of it, forced onto the quick
  corpus) is an easy call, on which the bound is all but its result term,
  (3ε + 8ε²) |det|, and the error is that of the estimate of stage B. On
  the calls where the terms with the constants matter, the ones that the
  first filter leaves open, the estimate needs 0.21 of the bound or less.
  Planted by hand: with the three constants halved, and with the whole
  bound of stage C at 0.7 of its value, neither test reports a violated
  claim, a wrong sign or a decision that differs from its record, for any
  of the three predicates; the one check that fails is the tie made by
  hand, whose bound is then no longer the estimate. With the result term
  alone at 0.7 of its value both tests pass for all three (stage C then
  needs 0.917, 0.913 and 0.944 of its bound). So the result term may be
  about a third too small before a test notices, and the numbers above say
  nothing about the constants. A search that the review of this test ran
  ended at 0.667, 0.667 and 0.665 for stage C, where the corpus is.
- *An input near the bound of stage B of `incircle` and `insphere`.* On
  the quick corpus the forced stage B needs at most 0.467 and 0.389 of its
  bound. With those two bounds halved this test reports no violated claim:
  it fails on (E4), in each of its three sets of cases, and on the tie.
  (E4) compares the bound
  with the constant restated from `src/constants.h`, to about 2.3ε of it,
  which is sharp, and it is not an input that needs the bound.
  `library.filter_soundness` does report the violated claim, on a
  constructed row of the shipped flow (0.750 and 0.569). For `orient3d`
  both tests report violated claims and a wrong sign with the bound
  halved, and this test has one input more: a narrow one (130 bits, which
  the first filter decides, so that only the forced call brings it to
  stage B) on which the estimate needs 0.978 of the bound, the end of a
  hill-climb of 6 million evaluations made in the review. With it the
  check of the claim fails for a constant that is 3% too small. The same
  search ended at 0.750 for `incircle` and 0.796 for `insphere`; the test
  has no such rows for them.

### The small stack: where it runs

`library.small_stack` has two sizes, and a leg of the CI shows only its
verdict (ctest prints what a test wrote only if it failed). Which size a
build asks for is decided in `tests/CMakeLists.txt`; what the thread then
gets also depends on the C library:

| build | asks for | the system-allocated thread gets |
|---|---|---|
| Release (`-O3`) for x86-64 or 32-bit x86 on Linux, for arm64 on macOS | 96 KiB, the tight size | 96 KiB |
| Release for arm64 on Linux | 96 KiB | 128 KiB: glibc refuses a thread stack below its `PTHREAD_STACK_MIN`, which is 131,072 bytes for arm64 (16,384 for x86), so the test asks for that |
| Release on Windows, MSVC and clang-cl | 96 KiB | 128 KiB: the system rounds a reservation up to a multiple of 64 KiB; nothing is measured there |
| every other build: `-O2`, Debug, with AddressSanitizer, ThreadSanitizer or coverage counters, for s390x, 32-bit Arm or wasm32 | 512 KiB, and the test says that this is not the tight size | 512 KiB |

On every platform that can measure (POSIX), what the calls write to is
measured first, on a block of the program's own, and compared with the
size asked for, whatever the C library's smallest stack is. The test is
skipped, with a message, where it knows no way to set a thread's stack
size, where the platform refuses the size or the thread, and, with the
tight size, where the smallest stack of a thread is above 128 KiB (there a
run would not be one on a small stack). The first version of the test
asked glibc for 96 KiB on arm64 as everywhere, was refused, and reported
itself as skipped on both arm64 legs of the CI while this page said that
it ran there with the tight size; the second row of the table is the
correction. The value 131,072 is glibc's source, read; what the legs show
is the verdict, which was "Skipped" and is "Passed", and on this machine
the two versions of the test were run against a C library that refuses a
stack below 128 KiB as glibc for arm64 does (two functions put in front of
the system's): the first prints `SKIPPED: the platform refused a thread
with a stack of 98304 bytes`, the second `the thread gets 131072 bytes` and
passes.

### The two forms of a first filter

The first filter of `insphere` is in the source twice: on pairs of doubles,
which GCC and clang compile to two-lane instructions for arm64 and for x86
with SSE2, and in scalar code, which every other build gets
([exactness.md](exactness.md#differences-from-the-1996-code)). The claim is
that the two compute the same doubles. The recorded value hashes hold each
form to it where it is the shipped one (`differential.library`, and
`differential.library_portable` for the scalar form on every platform), but
a hash of returned values does not see the error bound, and it sees the
estimate only where the filter certifies.

**`library.first_filter_forms`** has both forms in one program on every
platform: the test-only build, and a second test-only build of the same
source with the macro that selects the form the target does not get (where
the compiler has no vector type, as with MSVC, the source of the two-lane
form is compiled on a struct of two doubles, so that its bookkeeping of
lanes is tested there too, in scalar operations). Each build says which
form it has, and the test fails if the two say the same. On every case it
calls both and compares, bit for bit, the returned value, the stage and the
path, the set of evaluated filters and every recorded estimate and error
bound; two NaNs count as equal. What it runs, in the quick tier (the first
numbers are of all four predicates; only `insphere` has two forms, and the
other three show that the builds differ in nothing else):

| cases | what they are for |
|---|---|
| the corpus, 920,000 | every stage and route behind the filter |
| a slice of the corpus at every binary exponent of the format | overflow and underflow in the filter: estimates and bounds that are infinite, NaN or rounded in the subnormal range, and guards that fail |
| the rows of `tests/filter_extremes.h` | estimates that need nearly all of their bound, and estimates equal to it |
| one point far from the others, one axis longer than the others, one point far along one axis, at every fifth exponent | two lanes, two points or two coordinates that are exchanged change the estimate or the bound; where the guard stops holding, the lifted coordinate of the far point decides it |
| every coordinate with an exponent of its own, from seven windows | everything at once |
| small integers times a power of two, with zeros of both signs | estimates that are exactly zero, and their signs |
| a coordinate that is infinite or NaN | the NaN that both must return |

It requires that these reach, for `insphere`, calls that the filter decides
with its guard holding, calls on which the guard fails inside the
floating-point domain (the estimate is returned after a recheck) and
outside it, calls behind the filter, and estimates that are zero and that
are not finite. It also requires of both builds that a call which stage A
decided is one whose recorded estimate and bound certify, which is what
`library.filter_soundness` requires of the first. What it cannot show: that
the scalar form is right (that is the rest of the suite), and anything about
inputs it does not run.

## Layout

- `reference/predicates.c`: the pristine file. Never edited.
- `baseline/`: builds it unmodified, with locked floating-point flags
  (`cmake/StrictFloatingPoint.cmake`) and renamed symbols. Call
  `shewchuk_ref_exactinit()` once before any predicate.
- `tools/instrument_stages.cpp`: generates, at build time, the test-only copy
  that records which stage decided each call.
- `tests/oracle.*`, `tests/bigint.h`: the dependency-free exact oracle.
- `tests/generators.*`: the stage-targeted, deterministic input generators.
- `tests/differential.cpp`: the driver. `differential --list` shows the
  implementations and tiers; `differential --impl NAME` runs one.
- `comparators/`: wrappers around third-party predicates and the CMake code
  that downloads them (off by default). `tests/judge.h` holds the rule by
  which a returned value is judged, including what a comparator declares
  about its own conventions.
- `src/test_hooks.h`: the library's test-only build. The same source and
  flags as the shipped library, compiled a second time with
  `SHEWCHUK_PREDICATES_TEST_HOOKS`: different symbol names, a record of the
  stage that decided each call, of the path the call took past the
  input-domain guard and of the integer tier, a record of the estimate and
  the error bound of every filter evaluation (the second evaluation of
  `orient2d`'s first test included), a switch that makes stages of
  `orient2d` pass a call on, the expansions of the stages of 1996 (the one
  that stage B of `orient3d`, `incircle` and `insphere` estimates, and the
  operands and results of the three sums of stage D of `orient2d`), and
  exported expansion routines. None of it exists in the shipped library:
  every hook expands to nothing there.
- One more test-only build with those hooks, `shewchuk_predicates_hooked_loosened`:
  the negative control of `library.filter_soundness` and of the short runs
  of the search, with the error-bound constant of every recorded filter a
  little too small.
- With clang on arm64, a build of the library without the alignment of its
  two products by ten limbs, `shewchuk_predicates_unaligned_products`
  (`SHEWCHUK_INTEGER_STAGE_UNALIGNED_PRODUCTS`): the negative control of
  `library.row_alignment`. `tests/row_alignment_program.c` is the small
  program that the check reads, linked once with the shipped library and
  once with that build.
- `tests/exact_determinant.h`: the exact value of a determinant and the exact
  comparison of a filter's error with its bound. `tests/hooked_filters.h`:
  the filter's claim, the rule for where it applies, the comparison of a
  stage's decision with its record, and the rescaled slice.
- `tests/filter_extremes.h`: the constructed inputs that need nearly all of
  each error bound, and the inputs on which an estimate equals its bound.
  `tests/search_filter_extremes.cpp`: the search that found the former (a
  tool; two short runs of it are tests, and a third, against the build with
  loosened constants, is their negative control).
- `tests/test_orient2d_stage_d.cpp`: the seven expansions of stage D of
  `orient2d` against the proof of its sign; with `--search` it is the
  search that printed its inputs with results that are not strongly
  nonoverlapping. `tests/test_expansion_sum_toy.cpp`: the same proof in
  formats of 4 and 5 bits, exhaustively, with its controls; it includes
  nothing of the library and uses no floating-point arithmetic.
- `tests/test_forced_stages.cpp`: every stage of `orient3d`, `incircle` and
  `insphere` on every case, the expansion of stage B against the derivation
  of its claim, and the capacities of the arrays; with `--search-fillers`
  it is the search that printed its inputs with long expansions.
  `tests/test_small_stack.cpp`: the deepest calls of the shipped library on
  a thread with a small stack.
- Two more test-only builds of the same source under other symbol names
  (`tests/CMakeLists.txt`): `library_expansion_only`
  (`SHEWCHUK_PREDICATES_NO_INTEGER_STAGE`) and `library_portable`
  (`SHEWCHUK_INTEGER_STAGE_PORTABLE`).
- `tests/fp_modes.h`: setting a rounding mode, flush-to-zero or a trap on the
  calling thread, per target, and the probe that shows what the processor
  then does. Shared by `test_fp_environment` and
  `test_fp_environment_function`. `tests/fp_environment_caller.cpp`: the
  three calls of `shewchuk_fp_environment()` around a change of the
  environment, compiled once per build under test.
  `tests/fp_environment_target.h`: the targets on which the shipped
  library's function is its fallback code and the tests require that
  code's answers.
- `tools/ci_target.sh`, `tools/ci_target_probe.cpp`,
  `tools/ci_show_tests.sh`, `tools/ci_test_counts.sh`: what the legs of the
  CI run besides `cmake` and `ctest` ([Other targets](#other-targets)), and
  `tools/test_ci_scripts.sh`, their test. `cmake/CheckRefusesClangCl.cmake`:
  the rows of `library.refuses_clang_cl`.
- `tests/budgets/`: the budget gate's CMake code and its control library.
  `tools/budgets.py`: the measurement, the gate and `record`;
  `tools/budgets.json`: the recorded numbers; `tools/budgets_report.py`:
  the generated tables of [budgets.md](budgets.md).
- `tests/width.h`: the width of a case, the position of the integer stage,
  the floating-point domain and the integer tier a case must be decided in,
  all independent of the library.
- `tests/test_metamorphic.cpp`: the relations that need no oracle, each with
  its derivation, and the driver. `tests/metamorphic_cases.*`: the
  constructed inputs (zero by construction, on a known side of a circle,
  nearly degenerate with room for an exact translation), from the whole
  format. `tests/metamorphic_c_interface.c`: the public interface called
  from C. `tools/check_draw_order.py`: reads those sources, and every
  other C++ source of `tests/` and `bench/`, for two draws from a random
  stream in one expression.
- `tests/delaunay.*`, `tests/point_sets.*`, `tests/predicate_tap.*`: the
  Delaunay triangulators, their point-set families, and an implementation
  that hands every predicate call to an object (to count, record or replay
  the calls). Used by `test_delaunay` and by the benchmark harness; how ties
  are resolved is stated at the top of `tests/delaunay.h`. The triangulator
  takes the table of its predicates as a template argument, and its member
  functions are in `tests/delaunay_impl.h`: `tests/delaunay.cpp` instantiates
  them for the value-returning implementations, the benchmark harness for the
  sign-returning functions (`bench/sign_delaunay.cpp`).
- `tests/test_sign_of_result.cpp`: what a sign-returning function makes of
  the value its predicate returned, on every class of double, with its
  negative control and its deep tier.
- `tests/fuzz/`: the fuzz target and what belongs to it (next section).
  `fuzz_case.*`: the mapping from bytes to a call, and the mutator.
  `fuzz_property.*`: the property and the route table. `fuzz_predicates.cpp`:
  the libFuzzer target. `fuzz_replay.cpp`: the plain driver. `corpus/`: the
  seeds. `tools/fuzz_planted.py`: the timing of planted defects, which are
  mutants of `tools/mutants.json`, and its own test,
  `tools/test_fuzz_planted.py`.
- `tests/coverage/`: the source-coverage gate
  ([Source coverage](#source-coverage)). `uncovered.json`: the list of what
  the quick tier does not execute of the shipped library. `CMakeLists.txt`:
  the option `SHEWCHUK_COVERAGE` and the two tests of every build.
  `selftest/`: a small made-up library, its list and the committed output of
  llvm-cov and of clang's token dump for it. `tools/coverage_gate.py`:
  measures and compares; `tools/test_coverage_gate.py`: its self-test.

## Fuzzing

`tests/fuzz` is a fuzz target for libFuzzer. An input is one call of one
predicate, and the property is the suite's own, applied to that call: the
sign the library returns is the sign the exact oracle computes. A fuzzing
engine is not needed to check the inputs that are kept: the seeds are
replayed by a plain program in the quick tier, with every compiler.

```sh
cmake -S . -B build-fuzz -DSHEWCHUK_BUILD_FUZZER=ON \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build-fuzz -j 4 --target fuzz_predicates fuzz_replay
mkdir corpus
build-fuzz/tests/fuzz/fuzz_predicates corpus tests/fuzz/corpus \
  -max_total_time=300 -rss_limit_mb=1024
```

The first directory receives what the engine keeps, the second (the
checked-in seeds) is only read; without directories the run starts from
nothing. libFuzzer comes with LLVM's clang, not with Apple's. The build tree
is one for fuzzing: every object of the library in it carries the sanitizers
and coverage counters. By default the sanitizers are AddressSanitizer and
UndefinedBehaviorSanitizer; `-DSHEWCHUK_SANITIZE=undefined` and
`-DSHEWCHUK_SANITIZE=none` are the other two combinations that are run. A
call that violates the property is printed (the coordinates as hexadecimal
floating-point numbers, and the property), the process aborts, and the
engine writes the input to a file `crash-<hash>`; `fuzz_replay crash-<hash>`
runs it again in any build of the project.

### The property

`tests/fuzz/fuzz_property.cpp`. For finite coordinates:

- the value of the shipped library is finite and has the sign that the
  oracle computes (`tests/oracle.h`: big integers, exact for every finite
  double, subnormal numbers and the largest exponents included);
- the sign-returning function returns that sign;
- the test-only build and the build with the portable limb arithmetic (the
  one a compiler without a 128-bit integer gets) return the same double, bit
  for bit;
- a call that the integer stage decides returns exactly -1, 0 or +1;
- the route that the test-only build reports is one the proofs allow for
  this input: the rule of `library.input_domain` (a floating-point stage
  behind the first filter only inside the floating-point domain, the
  integer tier that the width and the domain select, a recheck only inside
  the domain), with the width and the domain computed by `tests/width.h`;
  and it is a route that the route table has for the predicate
  ([below](#the-routes-it-reaches)), so that a route the table leaves out
  is found by the first call that takes it;
- every filter evaluation that the library may trust is within what its
  error bound allows of the exact determinant: the claim and the rule of
  `library.filter_soundness`;
- the coordinates are unchanged.

For a coordinate that is an infinity or a NaN: every build returns a NaN, the
sign-returning function returns `SHEWCHUK_SIGN_NOT_FINITE`, and the
test-only build reports the path "not finite".

### The input

`tests/fuzz/fuzz_case.h`. Raw bytes read as doubles are almost always in
general position or not finite: the first filter, or the test for a
non-finite coordinate, decides every call. So the bytes are a small program.
Byte 0 selects the predicate and one of two bases: the coordinates as bit
patterns, or a generator family of `tests/generators.h` with a 64-bit seed
(the families are degenerate by construction: collinear, coplanar,
cocircular, cospherical, on a lattice, on a grid of adjacent doubles, in
two distant exponent bands, at a filter threshold). What follows are edits
of four bytes each, applied in order: a coordinate moved by a few units in
the last place or by a power of two of them; every coordinate, one point,
one axis or one coordinate scaled by a power of two; all coordinates
rescaled so that the largest has a given exponent, or the lowest set bit
(up to the largest double and down to the smallest subnormal number); a bit
of a significand flipped, its low bits cleared; a point or a coordinate
copied, two points exchanged, an axis negated; a coordinate replaced by a
special value (zeros, the ends of the subnormal and of the normal range, the
edges of the floating-point domain, infinities, NaNs). Every byte string is
a call.

The target has a custom mutator (`LLVMFuzzerCustomMutator`) that applies
such edits to the decoded call, with exponents drawn half of the time from
next to the places where the library changes its route, and writes the
result in normal form: the bit patterns and nothing else. The normal form
does not depend on the generators or on `ldexp`, so a file in it is the same
call on every platform and after any change to the generators. One mutation
in sixteen is left to the engine's own byte-level mutators.
`SHEWCHUK_FUZZ_MUTATOR=default` in the environment leaves all of them to the
engine, which then changes the bytes of bases and edits. That works, and
less well: in a hosted run of 2 minutes, one of the 12 processes that
started from nothing had taken all 186 routes at the end (the others lacked
the recheck of `orient3d` or of `incircle`), against all 12 within 17
seconds with the mutator of the target, and 30% of the calls had a
coordinate that is not finite, against 4%. On 34 planted defects (next
section) it needed, in the median, 2.5 times as many executions from an
empty corpus, and it missed two of them in some of its runs
(`bound.orient2d.A.half`, `domain.low-off-by-one`) that the mutator of the
target found in every run; on a few it was faster.

The library has few branches, and the engine has covered them within
seconds; after that code coverage has nothing to say. So each call also
marks, as if they were code that ran, its route together with the exact
sign, "the guard stopped the first test" per route, "... and that test had
passed a wrong sign", and per filter the share of its error bound that the
evaluation needed, in steps of 1/32. The engine keeps an input that is the
first to mark one of them, so the corpus has a member for every route and
sign and climbs towards the error bounds, and the engine's minimization
(`-merge=1`) keeps a file for each. The comparison instrumentation
(`trace-cmp`) is off: with it the target ran at a third of the speed.

### The routes it reaches

When a process ends it prints the route table: per predicate, the calls
that each route decided, and when each route was first taken. The routes
are the first test with its guard holding (for `orient2d` A0 and A apart,
and the two zero products), the first filter returned after the recheck,
stages B, Bx and C of 1996 and stage D of `orient2d` (for `orient2d` also
B, Bx and C under the window, outside the floating-point domain, and the
exact route behind a stage B whose estimate overflowed), each fast tier of
the integer stage inside and outside the floating-point domain, the wide
tier outside the domain by the number of limbs it computes with (6 to 33;
from the width, which `tests/width.h` computes), the wide tier behind stage
C inside the domain by its limbs (6 to 8 for `orient3d`, 6 and 7 for
`incircle`, 6 and 7 for `insphere`), and a coordinate that is not finite:
190 routes over the four predicates. (Until issue #81 there were 186: stage
D of `orient3d`, `incircle` and `insphere` was a route, and the wide tier
inside the domain was none. The times below are from runs before that; the
three routes that went are the six-limb routes of the wide tier inside the
domain under another name, and the routes with seven and eight limbs are
new. The table first had 189: it left out the seven limbs of `insphere`,
which the last three widths of its floating-point domain take, 382 to 384
bits. A call that took that route was counted nowhere and held the
property. Now the property also requires that the route of a call is one
the table has for its predicate, so a route that the table leaves out is a
violation on the first call that takes it. The fuzzer reaches that route
from nothing, and it is the slowest of the table to reach: a call takes it
at three widths only, inside the domain, where the 1996 code needs its
stage D. In the two hosted runs of the pull request that added it (60
seconds per process), of the six first processes of the jobs that start
from an empty corpus four had taken it, after 14, 19, 20 and 48 seconds,
and two had not when their 60 seconds ended, with the other 189 routes
taken. The seeds have it.) A second part of the table
counts the calls that the guard of the first test stopped, and those among
them on which that test had passed a wrong sign.

From an empty corpus the fuzzer takes every route but one within a minute,
in most processes within seconds; the one is the seven limbs of `insphere`
inside the domain (above), which the runs of this paragraph did not have
as a route. On hosted
runners (x86-64, clang 21, a pull-request run of 60 seconds per process) each
of the 12 processes that started from nothing had taken all 186 routes after
3 to 17 seconds. Per group of routes, the seconds until the last route of
the group was first taken, as the median over the 12 processes and (in
parentheses) the largest:

| routes | orient2d | orient3d | incircle | insphere |
|---|--:|--:|--:|--:|
| first test (A0, A, zero products) | 0.4 (1) | 0.3 (1) | 0.3 (1) | 0.3 (1) |
| first filter after the recheck | 0.7 (2) | 6.8 (17) | 4.0 (12) | 2.0 (10) |
| stages B, Bx, C, D | 0.9 (1) | 1.2 (2) | 1.3 (5) | 1.4 (3) |
| B, Bx, C under the window; exact behind B | 3.0 (8) | | | |
| fast tiers 1 to 5, inside the domain | 1.6 (6) | 0.9 (2) | 0.9 (1) | 1.0 (2) |
| fast tiers 1 to 5, outside the domain | 1.1 (2) | 0.9 (1) | 0.6 (1) | 0.9 (1) |
| wide tier, 6 to 33 limbs | 3.6 (8) | 2.0 (8) | 0.9 (2) | 2.1 (5) |
| a coordinate that is not finite | 0.6 (1) | 0.6 (1) | 0.3 (1) | 0.5 (1) |

The slowest route is the first filter returned after the recheck: it needs a
filter that certifies, an error bound below the floor of its guard, and
coordinates that are still inside the floating-point domain. In a run of 30
minutes per process the 12 processes from nothing had every route after 2 to
17 seconds, and in an earlier one, before the mutator drew exponents for
that route, after 3 to 63: after 10 minutes there is nothing left to reach.
Those runs all had the same twelve engine seeds
([On hosted runners](#on-hosted-runners)), so that they are one sample of
twelve processes and not several. In three later runs with seeds of their
own (36 processes from nothing, of 1, 2 and 30 minutes) every route had been
taken after 1.3 to 43.6 seconds, and the last one was again the recheck of
`orient3d` or of `incircle`. On the development machine (LLVM 22, arm64, one
process at background priority, about 900 executions per second) a run of
60 seconds had all 186 routes after 59 seconds, a run of 5 minutes after 24
seconds.

No route of the table is one that the fuzzer does not reach. What it never
executes was looked for with source coverage (LLVM's, `fuzz_replay` over
the minimized corpora of the hosted runs, 9,964 inputs). Of the code that
runs in the three builds of the library that the property calls, five
returns were never executed, all of one kind: the answer "not finite" of the
integer stage where it is asked behind a floating-point test that a
coordinate that is not finite cannot pass (in `orient2d_exact()`, in
`orient2d_after_stage_c()` and in the three `..._guard_failed()`). By
reading the code these returns are unreachable: such a coordinate makes the
estimate of a first filter not finite and the error bound of `orient2d`
fall outside its window. Three branch outcomes were never taken either, for
the same kind of reason: in `scale_expansion_zeroelim()` a zero leading
component behind nonzero ones; and in the integer stage, where the library
asks it with a request other than the default one, all coordinates zero
under `prefer_floating_point` and a width that a fast tier holds under
`always_exact` (`integer_stage.unit`, which calls the stage directly, takes
both).

### The seed corpus

`tests/fuzz/corpus` holds 210 seeds, 17,082 bytes in all. 177 of them are
chosen by `fuzz_replay --select` from the corpora of hosted runs, each
minimized by the engine (`-merge=1`):

- one call per predicate and route, with the exact sign rotating over the
  routes; a second call with another sign for the stages of 1996 and the
  fast integer tiers. Of the wide tier every predicate has the smallest and
  the largest number of limbs, 6 and 33, and every second number between
  them has a seed of one predicate (the wide tier is one piece of code for
  every number of limbs, and `integer_stage.unit` runs it with each);
- per predicate, two calls on which the guard stops a first test that had
  passed a wrong sign through its comparison (the calls the guard is there
  for: the 1996 code returns that sign), and a call that the guard stopped
  for each group of routes such a call can end in;
- per filter, the call that needs the largest share of the filter's error
  bound.

The other 33 are there for what the 177 do not show. 25 for defects
([Planted defects](#planted-defects)): 19 calls on which the fuzzer stopped
when a mutant of `tools/mutants.json` was planted (`...-found-on-...`), and
six calls that were searched for, one for each error bound that the property
sees only through a wrong sign (`...-wrong-estimate-in-b`, `-in-c`;
[below](#the-error-bounds-that-have-no-record)). And eight for the routes that
issue #81 added, the wide tier behind stage C inside the floating-point
domain with seven and eight limbs (`orient3d-wide-in-dom-7-l-...`,
`-8-l-...`, `incircle-wide-in-dom-7-l-...`, `insphere-wide-in-dom-7-l-...`,
two of each with different signs): cases of the sliver family of
`library.input_domain` that the 1996 code decides in its stage D, chosen by
`fuzz_replay --select`. The two of `insphere` are from the edge of its
domain, 383 bits wide, and were chosen among the cases on which a
tier compiled for six limbs returns a wrong sign (the mutant
`handoff.insphere.six-limbs` of [mutation.md](mutation.md)), so that the
replay of the seeds fails on that defect. No fuzzing
run has produced them yet. The six seeds of the 177 that were chosen for
stage D of `orient3d`, `incircle` and `insphere` take the same route with
six limbs and have its name now (`...-wide-in-dom-6-l-...`); they are the
calls they were.

A finding of the fuzzer in the library itself is added in the same way. The
message of a violated property ends with the call as the bytes of its normal
form, in hexadecimal, and those bytes are the seed:
`echo <the bytes> | xxd -r -p > tests/fuzz/corpus/<predicate>-found-on-<what>`.
(`fuzz_replay --select` is not the way: it chooses among the files that hold
the property. The file `crash-<hash>` that the engine writes is the same
call, but not always in normal form.) The replay accepts at most 256 files
and 100 KB, and prints how much of that is used: with 210 files and 17 KB
there is room for some forty-five more seeds before `MAX_SEEDS` in
`tests/fuzz/fuzz_replay.cpp` has to be raised, which is then a decision and
not an accident. The corpus is meant to stay at about 200 files.

Each file is in normal form and is named after its predicate and what it was
chosen for. The seeds are one call per route, not a cover of the library's
branches. By LLVM's source coverage the first 196 of them (measured before
the six for the later error bounds were added) execute 1,904 of the 2,097
lines with code of `src/predicates.cpp`, and the minimized corpora of the
hosted runs 2,033 (the rest is code of the build without the integer stage,
which the property does not call, compile-time and test-only code, and the
five returns above). What the seeds leave out are branches inside the stages
D of 1996, which the corpus of the differential tests takes in every build.

`fuzz.seed_corpus` (`fuzz_replay --seeds`) runs every seed through the
property in every build of the CI (GCC, clang, Apple clang and MSVC; x86-64,
32-bit x86 and arm64; the sanitizer builds) and requires what the table at
the top says; it takes a few hundredths of a second, and 0.2 to 0.3 seconds
in the sanitizer builds and on macOS. This is also the regression corpus of
the suite: a finding of the fuzzer becomes a seed, and a route that is added
to the library needs one. `negative_control.fuzz_property` gives the value
half of the property the 1996 code on the same seeds, and requires that it
is caught.

What the seeds add to a fuzzing run is small: a process that starts from
them has every route after 1 to 8 seconds, one that starts from nothing
after 1 to 44 (36 processes each, in the three runs with seeds of their
own). What they add to the suite is the replay: the routes outside
the floating-point domain, the calls that the guard stops and the calls
closest to the error bounds, in every build, without an engine. How close
the seeds come to each bound, as the largest share of its error bound that a
seed needs, next to the largest of the generated corpus (the table of
[The filters and their error bounds](#the-filters-and-their-error-bounds)):

| filter | seeds | quick corpus | deep corpus |
|---|--:|--:|--:|
| `orient2d` A | 0.9997 | 0.640 | 0.791 |
| `orient2d` B | 1 - 4·10^-15 | 0.763 | 0.972 |
| `orient2d` C | 0.541 | 0.264 | 0.323 |
| `orient3d` A | 0.848 | 0.473 | 0.568 |
| `incircle` A | 0.750 | 0.442 | 0.479 |
| `insphere` A | 0.568 | 0.282 | 0.355 |

These six seeds are what the fuzzer had found after 30 minutes by keeping
every input that needs a larger share than any before (a second run of 30
minutes got to 0.904, 0.841 and 0.613 for the last three; those calls are
not among the seeds). The replay requires that they stay this close (shares
of at least 0.99, 0.999, 0.54, 0.84, 0.75 and 0.56), so a filter whose bound
is smaller than that share of the true one fails `fuzz.seed_corpus`, and one
that is smaller by less passes it.

Two things to know about these six requirements.

Four of the six calls are not near-degenerate. For the first filters of
`orient3d`, `incircle` and `insphere` and for stage C of `orient2d` the
estimate is 2^49 to 2^51 times its error bound, and the filter certifies by
that margin. What comes close to the bound there is the rounding error of
the estimate (for `insphere` 0.63 of the bound: about 10 ε of the permanent
against the constant's 16 ε), which is what the constant is derived from. So
`FILTER UNSOUND` on one of these seeds says that the bound no longer covers
the error of the estimate; it does not say that the library returned a wrong
sign on that call, and it did not. (The two for the first test and for stage
B of `orient2d` are near-degenerate: there the estimate is as large as the
bound.)

Each requirement rests on one seed and on the arithmetic of its filter as it
is now: without `incircle-closest-to-the-bound-of-a` the seeds get to 0.26
of that bound, not 0.75. A change to the order of the operations of a filter
changes its rounding errors, and the seed found for the old order may then
need less than the required share. `fuzz.seed_corpus` then fails although
nothing is wrong, and says what to do: fuzz again, take the new
`...-closest-to-the-bound-of-...` file that `fuzz_replay --select` writes,
and set `REQUIRED_SHARE` in `tests/fuzz/fuzz_replay.cpp` to what it reaches.

### Planted defects

`tools/fuzz_planted.py` applies mutants of `tools/mutants.json` to a copy of
the tree, one at a time, replays the seeds and runs the fuzzer three times
from an empty corpus and three times from the seeds, for at most 60 seconds
each (the workflow `Fuzz, planted defects`; a build with AddressSanitizer
and UndefinedBehaviorSanitizer on a hosted runner). The three runs of a
start have the engine seeds 1, 2 and 3 for every defect: the timings can be
repeated, and they are three samples, not more. The four kinds of
defect that a pull request is asked to plant, with the medians over the
three runs from an empty corpus:

| planted defect | mutants | replay of the seeds | fuzzer from nothing | stopped by |
|---|---|---|---|---|
| the error bound of a first filter divided by 1024 | `bound.<predicate>.A.1024th`, four | fails on 8 to 17 seeds | every run; 49 to 190 executions, 0.1 s | a filter beyond its error bound; for `incircle` and `insphere` also a wrong sign |
| two arguments exchanged on a path behind the first filter | `route.orient2d.exact.swapped`, `.after-c.swapped`, `.stage-d.swapped` | fails on 2 to 10 seeds | every run; 75 to 3,117 executions, 0.1 to 0.9 s | wrong sign |
| a sign flipped in a route of the integer stage | `det.orient2d.sign`, `det.orient3d.term`, `det.incircle.term`, `det.insphere.minor3-sign`, `limb.mul.sign-a`, `wide.mul.sign-a` | fails on 6 to 34 seeds | every run; 21 to 148 executions, 0.1 s | wrong sign |
| a carry dropped in the limb arithmetic | `limb.add-carry`, `limb.sub-borrow`, `limb.mul.carry`, `limb.multiply-add.carry-in`, `wide.mul.carry`, `wide.add.top-carry`, `limb.portable.add-carry` | fails on 11 to 54 seeds | every run; 18 to 47 executions, 0.1 s | wrong sign (of the portable build for the last) |

(The seconds include the start of the process.) Over all 156 mutants of the
list:

| | mutants |
|---|--:|
| the replay of the seeds fails | 135 |
| of these: a seed violates the property | 123 |
| of these: no seed violates it, but a required route has no seed any more | 9 |
| of these: a sanitizer stops the replay | 3 |
| the fuzzer stops in every run from an empty corpus | 116 |
| the fuzzer stops in one or two of the three runs | 4 |
| neither the replay nor any run finds it | 21 |

Of the 116, 101 are found within a second and 115 within ten; the slowest, a
limb count of the wide tier that grows one bit of width too late, takes 12
seconds. The replay finds 15 that no run from nothing found within 60
seconds: error bounds of `incircle`, `insphere` and stage C of `orient2d`
that are half or 0.6 of the true ones (the seeds closest to the bounds), and
guard floors and requests of the integer stage that only change which route
a seed takes. The other way round, the fuzzer found more than 20 mutants
that the seeds as `--select` had chosen them did not show; the calls on
which it stopped are the 19 seeds that were then added, and with them the
replay fails on every mutant of the list that a fuzzing run found. That is a
statement about the 156 mutants that the list had then, and it had none of
the error bounds behind the first filter of `orient3d`, `incircle` and
`insphere`: see [the next section](#the-error-bounds-that-have-no-record).
(These numbers are of the corpus as it was then, 195 and 196 seeds. With the
202 seeds of now the replay alone was run again over all 156: it fails on
the same 135 and passes on the same 21, and 27 mutants are shown by one to
seven seeds more than before, none by fewer.)

Six of the 17 mutants that no other test of the quick tier killed then
(the mutation table of that time; [mutation.md](mutation.md) now has
`fuzz.seed_corpus` among the tests of its tier and says which of the six it
kills) were found:
`guard.no-lift-test`, `guard.insphere.no-third`, `guard.incircle.no-halving`
and, with every `static_assert` disabled, `guard.incircle.power-1` and
`guard.insphere.power-2`, by the fuzzer and by the seeds added from it, on a
filter evaluation beyond its error bound; and `guard.insphere.floor-100` by
the replay, through a seed that takes another route. The 21 that nothing
here finds: constants of the derivations and mutants with the same object
code (`guard.absorb-55`, `guard.tiny-product`, `bits.lift3`,
`bits.insphere-det`), stricter or equivalent variants that return no wrong
sign (`guard.orient3d.floor+100`, `guard.third`, `tier.always-exact.wide`,
`route.orient2d.exact-may-refuse`, `route.prefer-fp.all-zero`,
`o2d.estimate-order`, `o2d.pair.tail-lanes`), comparisons that differ only
on an exact tie (`cmp.orient2d.A.strict`, `.B.strict`, `.C.strict`,
`cmp.filter.nonstrict`), and six that are wrong and not found:
`const.ccwerrboundA.ulp`, `const.resulterrbound.half`,
`bound.orient2d.C.no-result-term`, `const.splitter`, `guard.limit.one-binade`
and `guard.limit.squares.one-binade`. Other tests kill all six. For the two
guard limits that is a test which was added later and calls no predicate:
`library.filter_guard` compares the guard itself with the statement of the
proof. No input of a predicate that tells them from the true guard is known.

### The error bounds that have no record

(The title is of the time this was written. Stages B and C of `orient3d`,
`incircle` and `insphere` have a record now, the property checks the claim
of each of their evaluations against the exact determinant, and the engine
is led towards their bounds as towards the others; the last paragraph says
what that changes. What follows up to there is the state before, in which
the numbers of this section were measured.)

The test-only build recorded the estimate and the error bound of stage A of
every predicate and of stages B and C of `orient2d`, and the property
checked each of those evaluations against the exact determinant. Stages B
and C of `orient3d`, `incircle` and `insphere` had no such record
(`src/test_hooks.h`), and when the fuzz target was written
`tools/mutants.json` had no mutant of their six bounds. For these six
filters the property saw a bound that is too small
only through a wrong sign: on a call whose estimate in that stage has the
wrong sign and is still above the bound that is too small.

A review of the fuzz target planted them, each bound divided by 1024. They
are now mutants of the list (`bound.<predicate>.B.1024th` and `.C.1024th`,
with a halved version of each), so that the mutation table has what the
whole quick tier makes of them; they were first a list of their own,
`tools/fuzz_planted.json`, next to it. With
the 196 seeds of that time the replay **passed** for the three bounds of
stage C; for the three of stage B it failed only because seeds of a required
route were now decided one stage earlier, and no seed violated the property.
The fuzzer finds all six, each in every run (a hosted runner, medians of
three runs from an empty corpus; the replay is of the 202 seeds of now):

| planted defect | replay of the seeds | fuzzer from nothing |
|---|---|---|
| `bound.orient3d.B.1024th` | fails on 1 seed, wrong sign | every run; 5,590 executions, 1.4 s |
| `bound.incircle.B.1024th` | fails on 2 seeds, wrong sign | every run; 10,465 executions, 2.5 s |
| `bound.insphere.B.1024th` | fails on 2 seeds, wrong sign | every run; 5,673 executions, 1.0 s |
| `bound.orient3d.C.1024th` | fails on 1 seed, wrong sign | every run; 2,437 executions, 0.5 s |
| `bound.incircle.C.1024th` | fails on 1 seed, wrong sign | every run; 45,833 executions, 11.2 s |
| `bound.insphere.C.1024th` | fails on 1 seed, wrong sign | every run; 6,356 executions, 1.5 s |

The corpus now has a seed for each of the six
(`<predicate>-wrong-estimate-in-b`, `-in-c`): a call on which the estimate
of that stage has the wrong sign and is as large a share of its error bound
as a search found. A build in which the bound is smaller than that share of
the true one returns a wrong sign on the seed:

| filter | the estimate of the seed has the wrong sign and is this share of the bound | the replay fails if the bound is too small by a factor of |
|---|--:|--:|
| `orient3d` B | 0.480 | 2.1 or more |
| `incircle` B | 0.226 | 4.5 or more |
| `insphere` B | 0.189 | 5.3 or more |
| `orient3d` C | 0.086 | 11.6 or more |
| `incircle` C | 0.051 | 19.5 or more |
| `insphere` C | 0.049 | 20.5 or more |

(Measured on the development machine in a copy of the library whose six
bounds take a factor at run time, by bisection of the factor.) A bound that
is half of the true one passes the replay for each of the six. (The whole
quick tier is another matter, and [mutation.md](mutation.md) has it. With
half the bound of stage B of `orient3d` the library returns a wrong sign on
two cases of the corpus, which the differential tests see. With half of any
of the other five it returns none, and the tests notice only because they
compare the stage and the value of every call with the 1996 code's.) How
close a wrong-signed
estimate can come to these bounds at all is not known here: the numbers are
where the search stood after four processes of 280 seconds.

The fuzz target as it is checked in cannot make that search: it has no
record of these estimates, and so no feature that leads the engine towards
them. It finds a wrong sign for a bound divided by 1024 within 12 seconds (the
table above), and, in single runs on the development machine from the 196
seeds: for a bound divided by 16, in stage B after 5,289 to 13,838 calls and
in stage C of `orient3d` after 181,458, not in stage C of `incircle` and
`insphere` within 150 seconds; for a bound divided by 4, in stage B of
`orient3d` after 217,901 calls, and not in stage B of the other two or in
stage C of `orient3d` within 200 seconds; for half a bound in stage B,
nothing within 150 seconds. The six seeds come from a copy of the
tree, not in the repository, in which the test-only build records the six
estimates as well and the target marks, as a feature, the share of its bound
that a wrong-signed estimate is (2.1 million executions; the patch is in the
pull request that added the seeds, #101).

Nothing in the quick tier can require these six seeds, because what they
are for shows only in a build of the library with the defect. The workflow
`Fuzz, planted defects` does it: on a pull request that changes the seeds,
the script or the list of mutants it plants each of the six
(`--later-bounds`), replays the seeds and fails unless a seed violates the
property (`--require-violation`; a required route that has lost its seed
does not count). In the quick tier `fuzz.planted_tool` checks that the six
are mutants of the list, each with its seed in the corpus, and
`mutation.harness` that they still apply to the source.

What closes the gap is a record of these six evaluations in the test-only
build: a change to the hooks of `src/predicates.cpp` that leaves the shipped
object code as it is. It is there since the pull request of issues #11 and
#14: the filter check applies to every evaluation of the six, as it does
for `orient2d`, and the engine climbs towards their bounds as it does for
the others (the share of its bound that an evaluation needs is one of the
features it is told). The numbers above were not measured again with it,
no seed was searched for the six with it, and the replay requires nothing
of how close the seeds come to these six bounds.

### On hosted runners

`.github/workflows/fuzz.yml` (`Fuzz`) builds the target with the three
sanitizer combinations and runs it from the seeds and from an empty corpus:
six jobs, each with as many processes as the runner has processors. It is
started by hand with the number of minutes (1 to 120; anything else stops
the jobs before they build), and it runs for one minute per job on a pull
request that changes the library or anything the fuzz target is built from:
`src/`, `include/`, `tests/fuzz/`, the headers and the sources of the test
support library (the oracle, the width, the filter check, the generators,
the table of implementations), the reference and the CMake files. A violated
property or a sanitizer report fails the job; the input is in the job's
artifact, with the logs and the minimized corpus, and the job's summary has
the route table. There is no scheduled run.

Each job also runs one test of the suite in its tree, in front of the
fuzzing: `library.package`, which requires there that `cmake --install`
refuses the tree ([building.md](building.md#what-is-not-installed-at-all)).
A fuzzing tree is a test configuration with an instrumented library, also
with `-DSHEWCHUK_SANITIZE=none`, and no leg of the CI is one; so a change
of `tests/package/` starts the workflow too.

**The seeds of the engine.** With one seed the engine repeats itself: two
runs of an unchanged target from the same start make the same calls. (On the
development machine two runs of 6,000 executions with `-seed=1001` left the
same 791 files and the same route counts. On hosted runners, two
pull-request runs of the same target with the seeds 2001 to 2004 had the
same sequence of engine events in three of four processes for the whole of
the shorter run, 137,000 to 153,000 executions, and in the fourth for its
first 5,066 executions.) The workflow first gave process `i` of job `j` the
fixed seed `1000 (j + 1) + i`, so every run of it started as the one before.
Now each process gets a seed that is a checksum of a text, its job and its
own number, and the text is

- for a run started by hand: the id and the attempt of the run, so that no
  two runs, and no two runs of a schedule, make the same calls;
- for a run started by hand with the input `seed`: that text, which repeats
  the run that printed it (the summary of every job prints its text);
- on a pull request: the commit. A job that is run again repeats itself, so
  that a failure does not go away by running it again, and every new commit
  is fuzzed with other calls.

A run that was given the seed text of an earlier one (two minutes per
process) had the same 24 seeds and found the same inputs in the same order:
in 23 processes event for event over the whole of the shorter of the two, in
the 24th with the count of executions one higher. So a run can be repeated,
and the repetition is not exact in every case. It was not between the older
runs either: in some pairs the engine's count of features differed by one,
and the two then went different ways. Why is not known.

The runs made before this change all had the same 24 seeds. Where target and
start were the same, a later run was the beginning of an earlier one again:
the one-minute runs on pull requests were, for the most part, the first
minute of a 30-minute run. They are not counted below.

Two runs of 30 minutes per job (24 processes and 12 hours of fuzzing each;
clang 21.1 on `ubuntu-latest`, x86-64) of the target as it is found nothing.
The later one has seeds of its own and the corpus as it is now:

| sanitizers, start | executions | per second and process | peak memory |
|---|--:|--:|--:|
| address,undefined, from the seeds | 17,647,369 | 2,396 to 2,518 | 121 MB |
| address,undefined, from nothing | 33,591,270 | 4,563 to 4,758 | 125 MB |
| undefined, from the seeds | 41,020,746 | 5,381 to 5,996 | 42 MB |
| undefined, from nothing | 34,453,818 | 4,682 to 4,912 | 43 MB |
| none, from the seeds | 58,919,634 | 7,875 to 8,405 | 42 MB |
| none, from nothing | 52,927,564 | 7,209 to 7,586 | 42 MB |

239 million executions in all. The earlier one, with the fixed seeds and the
188 seeds of then, made 235 million, and a run of the same length of an
earlier state of the target 237 million. (The rate is that of the processor
a job happens to get: the two jobs with AddressSanitizer differ by a factor
of two here, and did not in the earlier run.) What the engine counts as
covered (instrumented edges of the three builds, and the features of the
target) was 12,538 to 12,597 at the end of a process with a sanitizer and
12,972 to 13,015 without; after one minute a process is at 12,504 to 12,579
and at 12,942 to 12,992.

### What it can and cannot show

The fuzzer shows a defect only on an input that it executes, and it executes
what its mutator makes: the generator families and edits of them.

- **What it finds fast.** Wrong arithmetic in a stage, a wrong route,
  exchanged arguments, a dropped carry, an error bound that is far too
  small: a large share of all inputs takes the route in question, and the
  oracle, the route rule or the filter check fails on most of them (the
  table above).
- **A constant that is a little too small.** A filter whose bound is too
  small shows only on a call that needs more of the bound than is left.
  Within 60 seconds from nothing the fuzzer found a halved error bound of
  the first test and of stage B of `orient2d` in every run, of the first
  filter of `orient3d` in one run of three, and of stage C of `orient2d`
  and the first filters of `incircle` and `insphere` in none; the seeds
  find all of these, because they hold the calls that longer runs had
  climbed to, and no more than those calls: a bound that is too small by
  less than the shares of the table of [The seed corpus](#the-seed-corpus)
  passes, and so does `ccwerrboundA` one unit in the last place smaller.
  That each constant is large enough for every input rests on the
  derivations, as it does for every other test of the suite.
- **The six error bounds without a record.** The filter check sees stage A
  of every predicate and stages B and C of `orient2d`. It does not see
  stages B and C of `orient3d`, `incircle` and `insphere`: the property
  notices a bound of theirs that is too small only when the library returns
  a wrong sign, and the replay only on the six seeds that were searched for
  that. The fuzzer finds such a bound when it is 1024 times too small, and
  in some runs when it is 16 or 4 times too small; the seeds find it from
  2.1 to 20.5 times too small on
  ([above](#the-error-bounds-that-have-no-record)). A bound of these six
  that is half of the true one passes everything here, the fuzzer and the
  replay; what the rest of the quick tier makes of it is in
  [mutation.md](mutation.md).
- **Thresholds of the guard and of the domain.** Where the suite restates
  a limit (the edges of the floating-point domain and the widths of the
  tiers in `tests/width.h`, the window of `orient2d` in
  `tests/hooked_filters.h`), the fuzzer makes calls exactly at it, and a
  limit that is off by one is a route that is not allowed, within seconds.
  For the guards of the first filters of `orient3d`, `incircle` and
  `insphere` the property has no such second statement. A guard that leaves
  out the size of the
  coordinates, or takes too small a power of it, lets an estimate through
  that is beyond its error bound, and the fuzzer finds such a call within
  ten seconds (also for `incircle` and `insphere`, where the quick tier has
  none; D² in place of D³ for `insphere` only in one run of three). A floor
  that is too low by 100 binary orders of magnitude it does not find, and
  neither a limit for the coordinates that is one binade too generous: no
  call it made realizes the worst case of the derivation. The seeds notice
  such a floor only in so far as a seed then takes another route. The
  values of those constants are held by the proof
  ([proofs/input-domain.md](proofs/input-domain.md), section 10); that the
  code applies them as the proof states is checked without a call of a
  predicate, by `library.filter_guard`.
- **The shipped object code.** The fuzzer runs builds of the library with
  sanitizers and coverage counters (one without sanitizers, still with the
  counters), on x86-64 Linux in the workflow. What it finds there the seeds
  replay in every build of the CI; a defect that only another compiler's
  code has, it cannot find, and the replay sees it only on the seeds.
- **What the property shares with the library.** The oracle, the width and
  the domain are the suite's own code and share none with the library, but
  the route and the filter record come from the test-only build of the same
  source: a route that is reported wrongly is checked wrongly.
- **The parts of the property without an oracle** (the three builds return
  the same double; NaN for a coordinate that is not finite; the sanitizers)
  see disagreement and undefined behaviour, nothing else: three builds of
  one wrong source agree.
- **Everything outside the property**: another floating-point environment
  than the default one ([above](#the-floating-point-environment)), threads,
  speed.
- **A run that finds nothing proves nothing.** The hosted runs reported
  here made about 750 million calls that are not another run's again (runs
  with one fixed seed repeat each other, and were first counted as if they
  did not); `insphere` alone has 2^960 of them.

## Source coverage

Which code of the shipped library does the quick tier never execute? The
answer is a list, `tests/coverage/uncovered.json`: every function, line and
outcome of a condition in `src/` that no test of the tier executes, each
with the reason why. A gate compares the list with a measurement and fails if
the two differ, in either direction. It is not a percentage. A percentage
does not say which code is missing, it stays the same when one line stops
being executed and another starts, and "98%" invites the question about the
other 2% that the list answers.

```sh
cmake -S . -B build-coverage -DSHEWCHUK_COVERAGE=ON -DSHEWCHUK_BUILD_BENCH=OFF \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build-coverage -j 4
python3 tools/coverage_gate.py run --build build-coverage
```

It needs clang with the `llvm-cov` and `llvm-profdata` of its own version
(LLVM's stand next to the compiler; Apple's are found with `xcrun`). In the
CI it is the leg `linux clang coverage`, which takes about three minutes;
`coverage.list` and `coverage.gate_selftest` run in every build.

### What is measured

- **The object code that ships.** `-DSHEWCHUK_COVERAGE=ON` adds clang's
  source-based coverage (`-fprofile-instr-generate -fcoverage-mapping`) to
  the two objects of the library, `src/predicates.cpp` and
  `src/fp_environment.cpp`, and to nothing else: the same sources, macros,
  optimization level and floating-point flags as the library that ships, with
  the floating-point flags still last on the command line. The counters are
  placed in the source, before the optimizer: an inlined function is counted
  as the function it is in the source, and every instantiation of a template
  has counters of its own. The test-only builds of the same source (hooked,
  portable, expansion-only, the link-time-optimized copies) are not
  instrumented, and neither are the tests. So what `integer_stage.unit`
  executes of `src/integer_stage.h`, which it compiles for itself, counts
  for nothing here: it is not the shipped object.
- **The files**: the two sources and the headers with code that they
  include. The inline C++ wrappers of `include/shewchuk/predicates.h` are
  compiled into the caller, not into the library; the script reports them
  and they are not part of the gate.
- **The functions that the compiler makes no code for.** clang writes
  counters for the functions it makes code for, and a record without counts
  for a plain function that it does not emit. For a function template that
  nothing instantiates, for a member of a class template that no code needs
  (also a copy constructor whose every copy the compiler leaves out) and for
  a lambda that nothing calls, it writes neither: llvm-cov has no count for
  their lines and does not know that they exist. So the script finds the function
  bodies itself, in the tokens clang reads for the compile command of each
  object (`-Xclang -dump-tokens`: what the preprocessor keeps, with the
  macros expanded), and a body without a record of llvm-cov is an item of
  its own kind. The scan is checked in every run in the other direction:
  if llvm-cov has counts for a function whose body the scan did not find,
  the run ends without a measurement.
- **Atomic counters** (`-fprofile-update=atomic`). `library.threads` calls
  the predicates from four threads at once, and with plain increments such a
  test loses updates, which makes an outcome that never occurred come out as
  taken once. In a tree without the flag, 40 runs of that one test gave 13
  different sets of executed lines and outcomes; with it, one.
- **The tests**: every test of the tree, one ctest process per test with a
  profile directory of its own, so that the script can say which test
  executed what. Three kinds of test are left out, each named in the list
  with its reason:
  - `library.symbols`, which lists the symbols of the object code and fails
    in such a tree by construction (the counters add symbols);
  - the six tests `library.fp_environment.<mode>` that call the predicates
    in a thread with another rounding mode or with flush-to-zero. There the
    library is outside its contract, its error-free transformations are not
    error-free, and what it executes only there is not tested code;
  - the benchmark harness, if the tree has it: a line that only a benchmark
    executes is not tested.

  A test that fails in the tree fails the gate. A test that reports itself as
  skipped is printed as skipped.

  The budget tests ([budgets.md](budgets.md)) are not left out, although
  `library.budgets` is a test of the object code like `library.symbols`. In
  such a tree it compares no number: the counters are in the code and in the
  frames of the two objects, and the build does not compile the library a
  second time for its frames. It holds the header and the exported
  functions, which the counters do not change, prints the size of the
  instrumented code, and reports itself as skipped, also where
  `SHEWCHUK_BUDGETS_REQUIRED` is set. So it does not fail there by
  construction, and a test that passes or is skipped needs no line in the
  list. It can fail there for a reason: when the header or the exported
  functions are not the recorded ones, as in every tree, and the gate then
  ends with a failed test although the list may be right
  ([CONTRIBUTING.md](../CONTRIBUTING.md#both-gates-on-one-change)); and when
  the library of the tree has no counters, which is a tree that was
  configured with the option and not built since.
  `negative_control.budgets`, whose library in miniature is not
  instrumented, `budgets.report` and `budgets.tool` run as in any tree. None
  of the four calls the library, so none adds to the measurement or takes
  from it: like every test that does not run the library's code, they write
  no profile.

  `library.row_alignment` is a test of the object code too, and is not
  left out either: in such a tree it is registered as skipped, with the
  reason, for a plain `ctest` as for the gate. It reads which loads of the
  multi-limb products lie how far apart, and the counters change that code:
  with LLVM 22 for arm64 macOS four products then have a pair of loads
  that the test refuses (`mul_out_of_line<5, 10>` among them: it stands on
  its boundary, and the first load of its pair lies 280 bytes behind it,
  where the code that ships has it at 56), so there it would fail for code
  that does not ship. Before it was skipped it ran
  there, and the gate failed on the development machine with `FAILED TESTS
  in the coverage tree` while the list was right; the leg of the CI is for
  x86-64, where the test is skipped anyway, and did not show it.
  `negative_control.row_alignment`, whose library is a test-only build
  without counters, runs as in any tree.

### The items

From the counts and the function bodies the script makes items, and the list
has the same items:

| Item | What it is |
|---|---|
| a function without code | the compiler makes no code for it: a template that nothing instantiates, a member of a class template that nothing uses, a lambda that nothing calls (`"not_compiled"`) |
| a function that is never called | it has code, and no instantiation of it is entered. Its lines and conditions are not listed again |
| an instantiation that is never called | one instantiation of a template, while another one is entered: a tier of the integer stage that no test reaches would be such an item |
| lines | a run of consecutive lines with code that are never executed, in a function that is entered. A line counts as executed if **any** instantiation of its function, or any expansion of its macro, executes it. Lines without code (comments, braces, `else`) are not part of a run |
| an outcome of a condition | a condition that is evaluated and is never true, or never false, again over all instantiations and expansions. A condition that is never evaluated stands on a line that is not executed and is not listed again |
| a part of a line | code on an executed line that is never executed, where no condition of that line says so already (code behind a `return`) |

**An item is named by text, not by a line number**: its file; its function,
by name, and by its declaration as it stands in the source where the file
has two functions of that name (`"signature"`), or its macro; and the text
of the lines or of the condition, without comments and with white space
collapsed. Where that text stands more than once in the function,
`"occurrence"` says which one is meant. So an edit elsewhere in the file
leaves every entry valid, also the edit of an equal line in another
function. An edit of a listed line or condition, of the name of its
function or, where the entry has a `"signature"`, of the declaration leaves
an entry that names nothing: `coverage.list` fails in every leg, without a
compiler, and says which entry. It looks for the text of an item between
the braces of the function that the item names; it finds that function in
the text of the file, in every branch of every `#if`.

An entry has an id, a category, a reason and one or more items; an entry
with `"platforms"` holds on those platforms only. The categories:

| Category | Meaning |
|---|---|
| `compile-time` | evaluated by the compiler only, in a `static_assert`: the derivations as code. `coverage.list` checks that such an item is a `constexpr` function |
| `unreachable` | no input reaches it, by an argument that the entry states |
| `other-platform` | executed only on another processor or with another compiler |
| `deep-tier` | reached by the deep tier and not by the quick one |
| `defensive` | kept for a caller the library does not have, or for an invariant that holds |
| `not-yet` | reachable, and no test of the quick tier reaches it yet: the entry says what would |

The list itself is the record of what is not executed and why; this page
repeats none of it. `python3 tools/coverage_gate.py verify` prints its
entries and items by category.

### Reading a failure

`run` ends with one of three exit statuses. 0: the measurement and the list
agree. 1: they differ, or a test failed in the tree; the differences are
printed under two headings. 2: nothing was measured (`NOT MEASURED`), which
says nothing about the tests: a tool failed or warned, a profile is empty,
the tree was built again after the tests ran, the platform is one the list
was not recorded on, or llvm-cov counts a function that the scan of the
tokens did not find.

**Not executed and not on the list.** New code without a test, or a test
that was lost:

```
NOT EXECUTED AND NOT ON THE LIST (2): the quick tier does not execute this code, and tests/coverage/uncovered.json does not say why.
  src/<file>:<line>
    src/<file>, <function>(): the condition `<text>` is never true
  src/<file>:<line>
    src/<file>, <function>(): never executed:
            <the lines>
```

The remedy is a test that reaches the code, or an entry with the reason.
The line numbers are where the code stands now; an entry does not have
them. Removing a test fails the gate only if it was the last one to execute
something: what one test executes, others usually execute too.

**On the list, and not what the measurement has.** The list has to follow:
an entry that says "no test reaches this" must not outlive the test that
does. The report names the entry, what the measurement says of its code now
(`executed: line <n> <count> times`, or that the function has no such
lines), and the tests that execute it.

**The text of a listed line was edited.** `coverage.list`
(`tools/coverage_gate.py verify`) reports this in every build:

```
tests/coverage/uncovered.json:
  entry <id>: <function>() of src/<file> has no such lines, one behind the other
    src/<file>, <function>(): never executed:
            <the lines of the entry>
```

### Updating the list

```sh
python3 tools/coverage_gate.py run --build build-coverage --update
```

rewrites `tests/coverage/uncovered.json` from the measurement: an item that
is executed now, or that is gone from the source, is removed, and each new
item is added as an entry of its own with an empty category and an empty
reason. The list is then not valid: `run` and `coverage.list` reject an
entry without a category and a reason, so that an update cannot be finished
without saying why each new item is not executed, or adding the test that
executes it. One command changes one file, and nothing else records what
the list holds.

Without clang on the machine: when the gate fails, the CI job's artifact
`coverage` has the measurement (`coverage-result.json`) and the list as
`--update` would write it (`coverage-result.proposed-list.json`).

A change to `src/` that is merged after another one may find entries of the
other change in its way. The rule is the same: run the gate, take what
`--update` proposes, write the reasons.

`python3 tools/coverage_gate.py run --build build-coverage --reuse` compares
again without running a test, on the profiles of the last run; with
`--tests EXPRESSION` or `--not-tests EXPRESSION` it says what the gate would
say of a part of the tier; with `--by-test` it prints what each test
executes and what it alone executes. The profiles of a run are read only
with the objects that its tests executed: after the tree is built again,
`--reuse` and `controls` stop, and the tests have to run again.

### The controls of the gate

`python3 tools/coverage_gate.py controls --build build-coverage`, the step
behind the gate in the CI leg, works on the profiles of the run before it
and passes only if all of this holds:

1. the count that the script gives every line is the one of llvm-cov's own
   line view (whether the line has a count, and whether it is zero);
2. with an entry taken off the list, exactly its items are reported as not
   on the list;
3. with an entry added for a line that is executed, exactly that entry is
   reported, with the count of the line;
4. without the tests that execute it, code is reported as not executed. The
   script takes the line, outcome or instantiation that the fewest tests
   execute, leaves those tests out and requires a report;
5. without llvm-cov's records of one template that is entered, which is all
   that llvm-cov would have of a template that nothing instantiates, exactly
   that function is reported, as one without code;
6. ten runs of `library.threads` execute the same lines and outcomes. This
   control fails in a tree without atomic counters.

`coverage.gate_selftest` checks the same comparison, the scan for function
bodies and the list's own checks on a small made-up library
(`tests/coverage/selftest`) in every build, without a compiler, on the
committed output of llvm-cov and of clang's token dump for it. In a coverage
tree `coverage.gate_selftest_compiled` repeats it on what that tree's
compiler and tools make of the same library: the items must not depend on
the version of clang. (Tried: clang 21.1 in the CI leg, LLVM clang 20.1 and
22.1 and Apple clang 21 on the development machine. Not tried: clang 18,
which the arm64 runners of the CI have.)

### Where the platforms differ

The list was recorded on two platforms: `linux-x86_64`, the CI leg, and
`macos-arm64`, the development machine. The entries with `"platforms"` are
about `src/fp_environment_bits.h`, the two tables that decode a control
register: on each platform the table of the other processor is never
called, and on x86-64 no test sets a control bit of `MXCSR` that the table
does not know, where the Mac sets `FPCR.AH` and `FPCR.NEP`. Every other
entry holds on both.

- Only the Linux half is checked on every pull request. The entries of the
  other platform are checked when someone runs the gate there; that their
  text still stands in the source is checked everywhere, by `coverage.list`.
- The Mac half is that of a processor with FEAT_AFP (an Apple M4). On a
  processor without it the test that sets `FPCR.AH` reports itself as
  skipped, so the outcome it executes would be missing and the gate would
  report an item that is not on the list. The key `macos-arm64` does not
  express that, and it was not tried on such a machine.
- On any other platform `run` stops and says that the list was not recorded
  there (`--report-only` measures without comparing).

### What it cannot show

- **Executed is not tested.** A line counts when a test runs it, whatever
  the test then checks. The list says what no test can have checked; what
  the tests check of the rest is the subject of the other sections of this
  page and of [mutation.md](mutation.md). A negative control that runs the
  library counts like any other test.
- **Only the shipped build, and only what the preprocessor keeps.** The
  portable limb arithmetic, the scalar form of stages B and C of `orient2d`,
  the fallback of the environment function, the code for MSVC and everything
  else under an `#if` that this compiler and target leave out is neither
  executed nor on the list. Their tests are `differential.library_portable`,
  `integer_stage.portable`, `library.fp_environment_function.portable` and
  the legs of the CI that compile them.
- **Function bodies are found by a scan, not by a parser.** The scan follows
  the braces of the tokens and classifies each `{` at namespace and class
  scope by the declaration in front of it. llvm-cov checks it in one
  direction only (every function with counts must be found). A function
  without code whose declaration the scan misreads would be missed; the
  forms it knows are those of `tools/test_coverage_gate.py`. The functions
  that one macro writes count as one function, as the instantiations of a
  template do.
- **Outcomes, not combinations, and not per instantiation.** A condition
  that is evaluated and has no item on the list has been true and false
  somewhere; which combinations occurred together is not measured (clang's
  MC/DC mode is not used). An outcome that
  one instantiation of a template, or one use of a macro, never has while
  another has it is not an item: the result file of a run lists those
  (`in_one_instantiation_or_expansion_only`), and their number can grow
  without the gate failing. What is gated at that level is a function or an
  instantiation that is never entered.
- **A condition that is an operand of `&` or `|` has no outcomes of its
  own.** clang counts the outcomes of `&&`, `||`, `?:` and of the conditions
  of statements. The library joins comparisons with `&` and `|` on purpose
  in its first tests (`filter_certifies()`, the window of
  `shewchuk_orient2d()`, the test for two zero products), so that they are
  one branch; which of the joined comparisons were true is not measured.
- **The reasons are arguments.** `coverage.list` checks that an entry has
  one, that a `compile-time` item is a `constexpr` function and that an item
  without code is a template or a lambda. Whether an `unreachable` entry is
  right is for a reader to check against the code and the proofs; the gate
  only guarantees that the entry fails as soon as a test contradicts it.
- **`coverage.list` compares text.** A mutant of `tools/mutants.json` that
  edits a listed line, condition or declaration fails it, which says nothing
  about the mutant. The mutation harness therefore leaves the tests
  `coverage.*` out of the tier it runs.

## Other targets

The suite was written on x86-64 and arm64, and until issue #7 it ran on
nothing else but 32-bit x86. Four more targets have legs of the CI
([building.md](building.md#supported-what-ci-builds-and-tests) lists them
with the others): each is there for a property that no leg had.

| Legs | Built with | What runs the programs | What no other leg has |
|---|---|---|---|
| `linux gcc s390x`, two legs with half of the tests each | GCC's cross compiler of the distribution, on the arm64 runner | `qemu-user`, an emulator, which the kernel starts for every s390x program | a **big-endian** target (64-bit, with a 128-bit integer and a fused multiply-add) |
| `linux gcc armv7 vfpv4`, two legs with half of the tests each | GCC's cross compiler of the distribution, on the arm64 runner, `-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard` | `qemu-user`, which the kernel is told to start for every 32-bit Arm program, also where the processor of the runner could run it | **32-bit Arm**, and a 32-bit target that has a **fused multiply-add**: as in the two i386 legs, the compiler has no 128-bit integer and the shipped library's integer stage is its portable code; unlike there, the compiler could contract |
| `wasm32 emscripten` | Emscripten of the distribution (clang for `wasm32`) | the Node.js of the runner image, `/usr/local/bin/node`: the leg names it to CMake, prints its version, runs the probe with it, and fails unless `ctest` started every test program with it | **WebAssembly**: 32-bit pointers, a 128-bit integer by library calls, one fixed floating-point environment, no address of a function |
| `windows clang-cl /arch:AVX2` | the ClangCL toolset of the image's Visual Studio | the runner | **clang with MSVC's command line**: the project's options behind `/clang:`, and the lines of the guard of `src/predicates.cpp` that only a clang for a Windows target reaches |

### What such a leg shows before it builds

A leg's name is a claim, and three things are checked before the build
(`tools/ci_target.sh`, `tools/ci_target_probe.cpp`):

- **what the compiler builds for**: the macros it predefines with the leg's
  flags are printed (the byte order, the size of a pointer,
  `__SIZEOF_INT128__`, `FLT_EVAL_METHOD`, whether it names a fused
  multiply-add of the target), and the step fails unless they are those of
  the leg: `__ORDER_BIG_ENDIAN__` and 8-byte pointers for s390x; 4-byte
  pointers and **no** `__SIZEOF_INT128__` for armv7; 4-byte pointers and
  `__wasm32__` for WebAssembly; a fused multiply-add available for s390x,
  armv7 and clang-cl, and none for WebAssembly;
- **what a program built for the target is**: `file(1)` must say so (an ELF
  64-bit MSB executable for IBM S/390; an ELF 32-bit LSB executable for ARM,
  EABI5; a WebAssembly module), for a small program before the build and for
  two test programs after it;
- **what runs it**: the small program prints the byte order it finds in an
  integer and in a double, and does six operations on `volatile` operands
  whose results IEEE 754 fixes (two ties that round to even, an exact
  product in the subnormal range and its way back, an overflow, a product
  that a fused multiply-add would not round). The step fails if one is not
  as expected, or if the byte order or the size of a pointer is not the
  leg's. For the two targets that run under `qemu-user` it also fails
  unless the kernel hands a program that is started by its name to the
  emulator, as `ctest` hands every test program to it by naming it.

### What it shows after the tests

`ctest` is content with a test that reports itself as skipped, and on a
target the suite was not written on a test that cannot run does that. So a
leg of this kind names the tests it is there for, and
`tools/ci_test_counts.sh` fails unless each of them **ran and passed**; it
also prints how many tests ran with which verdict, and every skipped test
with the line in which the test says why. The tests named are, on every one
of these legs: the oracle (`oracle.unit`, `oracle.python_crosscheck`), the
value hashes of `tests/corpus.h` (`differential.reference`,
`.reference_staged`, `.library`, `.library_hooked`, `.library_portable`,
`.library_expansion_only`: the corpus, the 1996 values and the library's
values, bit for bit), the routes (`library.stages`, `library.input_domain`,
`fuzz.seed_corpus`), the integer stage with both forms of its arithmetic,
each with and without run-time verification, the filters and their bounds,
the relations that need no oracle, the public interface, the threads, and
the negative controls that the target has. Named too, where they run, are
the tests that were changed or written for these legs, so that one of them
which came to report itself as skipped would fail its leg and not pass
unseen: `library.entry_alignment` and `library.entry_alignment_lto` (s390x,
armv7, clang-cl), `library.sign_entry_alignment` (clang-cl, the only one of
these compilers that the test is for), `library.budgets` (s390x, armv7,
clang-cl), and on armv7 the two tests of flush-to-zero, which set and take
back `FPSCR.FZ` (`library.fp_environment.flush_to_zero_and_denormals_are_zero`
and its twin of `library.fp_environment_function`), and
`negative_control.no_fma_conditional`. That is 59 names for the s390x legs,
63 for armv7, 43 for wasm32 and 47 for clang-cl. The legs differ in the
rest:

| | s390x | armv7 | wasm32 | clang-cl |
|---|---|---|---|---|
| tests of the build; passed, skipped | 122, 61 in each leg; 104 and 18 | 124, 62 in each leg; 110 and 14 | 121; 81 and 40 | 161; 147 and 14 |
| what the leg takes | 8 to 12 minutes each | 9 and 12 minutes | 5 to 8 minutes | 3 to 4 minutes |
| `oracle.gmp_crosscheck` | skipped: the leg installs no GMP for the target (not tried). The oracle is cross-checked there by `oracle.python_crosscheck`, which starts the s390x `differential` under the emulator and compares with Python's fractions on the runner | **runs**, with the distribution's 32-bit Arm GMP | skipped: no GMP | skipped: no GMP (as in the MSVC legs) |
| the shipped library's integer stage | `unsigned __int128` | **the portable code** (no 128-bit integer; so it is in the i386 legs) | `unsigned __int128` (clang calls a routine of its run-time library for the product) | `unsigned __int128` |
| contraction: `negative_control.fp_contract`, `.default_flags` (GCC), `negative_control.lto_fast_math_caller` | run: the contracted 1996 file returns wrong signs, and a contracted library other values | run, the same | skipped: WebAssembly has no fused multiply-add | skipped: not built for this compiler. Without the project's options the source does not compile at all there (`library.refuses_clang_cl`) |
| `library.no_fma`, `negative_control.no_fma` | run: `objdump` of the cross toolchain | run, and with them `negative_control.no_fma_conditional`, for the instructions of this architecture that are executed under a condition | skipped: nothing to look for | `library.no_fma` runs with MSVC's `dumpbin`, which the leg names; its control for this compiler is `negative_control.no_fma_vector` |
| reassociation: `negative_control.fast_math` | runs | runs | runs | skipped: not built for this compiler |
| the refusals | `library.refuses_fast_math`, `_finite_math`, `_reassociation`: all required rows | the same | `library.refuses_finite_math` as with every clang. **Reassociation is not refused on this target**: `library.refuses_reassociation` passes with every row reported and none required, and 14 of them compile, nine of which every other clang leg requires to be refused (clang ignores the pragma that shows reassociation for this target); and of the rows that `library.refuses_fast_math` only reports, the source without the project's options compiles under `-funsafe-math-optimizations`, under the three options of reassociation and under `-freciprocal-math`, which the other clang legs report as refused. Its required rows hold (`-ffast-math`, `-Ofast`). [building.md](building.md#supported-what-ci-builds-and-tests) has the rows and what that means for a build | `library.refuses_fast_math`, and `library.refuses_clang_cl`, which requires the rows of the other two for this compiler |
| rounding modes (`library.fp_environment.round_*`, `library.fp_environment_function.round_*`, `.threads`) | set with `fesetround()`: run | run | skipped: there is no other rounding mode | run (not required to show: `must_show()`) |
| flush-to-zero | skipped: the processor has no such mode | both halves together run (`FPSCR.FZ`); each half alone is skipped, as on arm64 | skipped: no such mode | as in the MSVC legs |
| traps | skipped: the test does not write the register | skipped | skipped: nothing traps | as in the MSVC legs |
| link-time optimization (`library.lto_fast_math_caller`, `library.entry_alignment_lto`, `library.fp_environment_function.lto_*`) | runs | runs | skipped: the distribution's Emscripten has no system libraries for it | runs |
| `library.entry_alignment` | runs | runs: the lowest bit of a pointer to a Thumb function is not part of its address | skipped: a function has no address | runs, and so do `library.entry_alignment_lto` and `library.sign_entry_alignment`: this compiler has the attribute that aligns a function, MSVC has none and skips the three |
| `library.budgets` | the size of the code and the symbols; no frames (the tool reads the assembly of x86 and arm64) | the same | skipped: the tool does not read WebAssembly objects | the size of the code and the symbols; no frames (no way to read them for this compiler) |
| the benchmark harness | not built: a timing of an emulator is of no use | not built | not built | built: its smoke tests run |

In `library.input_domain` one check is not made for WebAssembly, and the
test says so: that a call which a floating-point stage decides inside the
floating-point domain raises neither the overflow nor the underflow flag.
The target has no exception flags.

### What runs the programs, and what that shows

- **s390x: an emulator.** `qemu-user` translates the instructions of the
  program and computes every floating-point operation **in software**
  (its own implementation of IEEE 754 arithmetic; the processor of the
  runner does none of the program's floating-point arithmetic). So the legs
  show the code that GCC generates for a big-endian target, the byte order
  of everything the library and the tests read and write, and the
  arithmetic of that code where every operation is a correct IEEE 754
  operation. They do not show a processor of that architecture: not that
  its floating-point unit computes what the emulator computes, and nothing
  about its speed. The emulator is slow at this (a floating-point
  operation is a call of a routine): the quick tier takes an hour of
  processor time there, as it does for 32-bit Arm under the same emulator,
  against six minutes for the 32-bit Arm programs when the processor of
  the same kind of runner ran them. So the tests are cut into two legs by
  their number
  (`ctest -I 1,,2` and `-I 2,,2`: 8 to 12 minutes each), and the legs run on
  the hosted arm64 runner: with four tests at a time the emulator got
  through the whole tier in 16 minutes there, and on the hosted x86-64
  runner it needed 26 minutes for three heavy tests fewer. The slowest test
  takes three minutes of its ten. Each of the two legs requires the tests
  of its half among those the legs are there for, and that every name on
  that list is a test of the build (`tools/ci_test_counts.sh --part`), so
  that together they require each once.
- **armv7: the same emulator, on purpose.** The leg first ran its
  programs on the processor of the runner: a hosted arm64 runner can have
  a processor that executes 32-bit Arm programs (Neoverse N2: `lscpu` says
  "CPU op-mode(s): 32-bit, 64-bit"), and its kernel starts them. That was
  hardware arithmetic (the VFP unit of an Armv8 core in its 32-bit state)
  at the cost of an arm64 leg, and the quick tier passed there, with the
  recorded hashes, in the four runs that the finished leg made on such a
  runner. But the hosted
  runners are of two kinds, and the 32-bit state is optional in the 64-bit
  architecture: of twelve jobs of these legs whose logs name the
  processor, ten had a Neoverse N2 and two a Neoverse V3 ("CPU op-mode(s):
  64-bit"), and on a V3 the leg stopped in its step "The target" with
  "cannot execute binary file: Exec format error" (run 47491057211). A
  leg that fails on one runner in six cannot be part of a required check. So the programs run under `qemu-user` on
  either kind of runner, with the loader and the libraries of the
  distribution's armhf architecture (GMP among them: `oracle.gmp_crosscheck`
  runs), and what the legs show is what the s390x legs show: GCC's code
  for the target on correct IEEE 754 arithmetic, not a processor. The
  packages register no emulator for 32-bit Arm programs on an arm64
  machine (they take the processor to run them), so the step registers
  `qemu-arm-static` with the kernel (`binfmt_misc`), which then starts it
  for every such program, also on a processor that could run the program
  itself; and the step fails, for s390x too, unless a program that is
  started by its name is handed to the emulator: asked for its version
  through the environment (`QEMU_VERSION`), `qemu-user` answers in the
  place of the program. The quick tier takes an hour of processor time
  (3,528 s summed over the tests, against 383 s on the processor), in two
  legs of 9 and 12 minutes; the slowest test takes 194 s of its 600.
  Under the emulator the tests of the floating-point environment behave
  as on the processor: the rounding modes and `FPSCR.FZ` can be set, show,
  and are taken back.
- **wasm32: an engine on the runner's processor.** Node.js runs the module
  with its WebAssembly engine, which compiles it for the processor it runs
  on: the floating-point operations are that processor's, the x86-64
  runner's. (That is what the engine is documented to do; the leg does not
  look at the code it generates.) Which Node.js: the runner has two. The
  image has its own (`/usr/local/bin/node`, 24.22 when this was written),
  and the package of Emscripten brings the distribution's `nodejs`
  (`/usr/bin/node`, 22.22) for Emscripten's own tools, which is also what
  `emcmake` hands to CMake as the program that runs the tests unless it is
  told otherwise. The leg uses one for everything it runs: the first
  `node` of the `PATH`, the image's. It prints which one that is and its
  version, runs the probe with it, names it to CMake
  (`-DCMAKE_CROSSCOMPILING_EMULATOR`), writes it into the first line of
  the one program that a test starts by name, and, behind the tests, fails
  unless `ctest`'s log says that every test program was started with it
  (86 of the leg's tests are such programs; the others are scripts).
  (Until that step was there, the leg printed the version of the image's
  Node.js and ran the probe with it, and `ctest` ran every test with the
  other.) What WebAssembly adds is its
  specification: every operation is the IEEE 754 operation, rounded to
  nearest, and an engine may not contract two of them. The legs are much
  faster than the emulated ones for it: the quick tier takes three minutes
  there.
- **clang-cl: the runner**, as for the MSVC legs.

### `shewchuk_fp_environment()` on these targets

On s390x, 32-bit Arm and WebAssembly the library has no way to read the
floating-point environment of the thread, and the function is its fallback
code ([exactness.md](exactness.md#the-check-shewchuk_fp_environment)): it
asks the C library for the rounding mode, always sets
`SHEWCHUK_FP_UNKNOWN` and **never returns 0**. A caller on one of these
targets is therefore never told by the library that its thread is in the
environment the predicates are exact in. The predicates are exact there as
everywhere, in that environment; what is missing is the check.

The tests say so instead of failing: `tests/fp_environment_target.h` lists
the three targets, and for them `library.api`, `library.api_c` and
`library.fp_environment_function.*` require of the shipped library what
`.portable` requires of the fallback code on every target:
`SHEWCHUK_FP_UNKNOWN` in a thread that has changed nothing, the rounding
bit with it under a directed rounding mode, and nothing else in any
environment the test can set. On armv7 that includes flush-to-zero: the
test sets `FPSCR.FZ`, results that underflow are flushed (by the emulator,
and by the processor when the leg ran on one), and the function must return
`SHEWCHUK_FP_UNKNOWN` and not `SHEWCHUK_FP_SUBNORMALS_ARE_ZERO`, because it
cannot see it. A program linked with `-ffast-math` starts in that mode on
32-bit Arm Linux, and there
`library.fp_environment_function.fast_math_start_up` reports itself as
**skipped**: the function said that it cannot tell, and did not report what
the start-up code had done. A target that is not on the list and whose
register the library does not read still fails these tests by
construction; and when the register of a listed target is added to the
library, they fail until it is taken off the list.

### The scripts of the legs

`ci.scripts` runs the three scripts on input whose answer is known
(`tools/test_ci_scripts.sh`): `tools/ci_show_tests.sh` and
`tools/ci_test_counts.sh` on a made-up `ctest` run of five tests (passed,
skipped, failed, stopped at its time limit, and one whose output contains
lines that look like `ctest`'s own), with LF and with CRLF line ends; and
`tools/ci_target.sh` on the compiler of the build, which it must accept
with what the compiler says of itself and refuse with another size of a
pointer, the other byte order, and a macro that is defined where the leg
says that it is not.

`tools/ci_show_tests.sh` is also what every leg of the CI but one now
uses to show the stage tables, the hashes, the smoke runs of the benchmarks
and the budgets. (The one is `linux clang coverage`, whose tests are run by
`tools/coverage_gate.py`: its last step runs the four budget tests a second
time with `--verbose`, in under a second.) A leg runs each test once;
the script prints, from `ctest`'s own
log of that run (`Testing/Temporary/LastTest.log`), what the tests it is
asked for printed, each under the verdict that `ctest` printed for it (its
option `-O` keeps that: the log says "Test Passed." for a test that
reported itself as skipped by its exit status). Of a test that printed
more than 2,000 lines it shows the first 2,000 and says how many more
there are; the whole output stays in `ctest`'s log, and that of a failed
test is in the step "Test". That output is in the console output too, the
file the verdicts are read from, and a test can print lines of the form of
a verdict (`ci.scripts` does when it fails: it shows made-up runs). Both
scripts therefore take a line for a verdict only if it is the next of the
run's sequence, "1/163", "2/163", ..., with the total of the first; they
say how many lines of that form they passed over. A line of output with
the next number and the run's total would still be taken for one: nothing
in the console output tells it from a verdict. The legs used to run those
tests a second time with `--verbose`; in the two Debug legs of the
baseline that was more than half of the leg.

### Building for such a target by hand

```sh
# s390x, on a machine with the cross compiler and qemu-user (Ubuntu 24.04:
# g++-s390x-linux-gnu qemu-user-static binfmt-support, where the emulator is
# qemu-s390x-static; newer releases: qemu-user qemu-user-binfmt, as below)
cmake -S . -B build-s390x -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=s390x \
  -DCMAKE_C_COMPILER=s390x-linux-gnu-gcc -DCMAKE_CXX_COMPILER=s390x-linux-gnu-g++ \
  "-DCMAKE_CROSSCOMPILING_EMULATOR=qemu-s390x;-L;/usr/s390x-linux-gnu" \
  -DSHEWCHUK_BUILD_BENCH=OFF
cmake --build build-s390x -j 4
QEMU_LD_PREFIX=/usr/s390x-linux-gnu ctest --test-dir build-s390x -j 4

# WebAssembly, with Emscripten and Node.js. The test programs run under the
# node that Emscripten is configured with (em-config NODE_JS), unless
# -DCMAKE_CROSSCOMPILING_EMULATOR=<node> names another, as the leg does
emcmake cmake -S . -B build-wasm -DEMSCRIPTEN_SYSTEM_PROCESSOR=wasm32 -DSHEWCHUK_BUILD_BENCH=OFF \
  "-DCMAKE_C_FLAGS=-pthread -fexceptions" "-DCMAKE_CXX_FLAGS=-pthread -fexceptions" \
  "-DCMAKE_EXE_LINKER_FLAGS=-pthread -fexceptions -sPROXY_TO_PTHREAD=1 -sEXIT_RUNTIME=1 -sNODERAWFS=1 -sSTACK_SIZE=8MB -sDEFAULT_PTHREAD_STACK_SIZE=8MB -sALLOW_MEMORY_GROWTH=1"
cmake --build build-wasm -j 4
ctest --test-dir build-wasm -j 4
```

The processor of a cross build has to be named
(`CMAKE_SYSTEM_PROCESSOR`): the tests choose their negative controls and
the instructions of `library.no_fma` by it. The emulator has to be named
too: CMake runs a program of the build with it (the tool that writes the
instrumented copy of the 1996 file), and `ctest` every test. One test
starts a program of the build by its name (`oracle.python_crosscheck`):
for that the kernel has to start the emulator itself (`qemu-user-binfmt`,
with `QEMU_LD_PREFIX` naming the libraries of the target), and for
WebAssembly the program needs a first line that names the `node` that runs
the other tests, which the leg writes. The stack of the WebAssembly
programs is named as well: Emscripten's default, 64 KB, does not hold a
call of `insphere` ([building.md](building.md#supported-what-ci-builds-and-tests)).

## The documents and the release

Five tests run no code of the library. They hold two things that a
release needs and that nothing else in the suite sees: that the version
is the same wherever it is named, and that what the documents point at is
there. They are registered in every tree where Python is found
(`tests/release/CMakeLists.txt`), read files and nothing else, and each
takes about a second.

**The version in one place** (`release.version`). The `project()` command
of the top-level `CMakeLists.txt` names the version, and that line is the
only place where a person writes it. The installed package and the
consumer of a subdirectory read it from CMake, which
`library.package` and `library.package_subdirectory` hold
([building.md](building.md#the-version)). The documents cannot read it, so
the test compares them with it: the tag that the README gives
`FetchContent_Declare()`, every tag and every "version" followed by three
numbers in README.md, CONTRIBUTING.md and the pages of `docs/`, every
`find_package()` with a version, the table of requests of building.md, and
the title of docs/release-notes.md. The requests are the link between the
two kinds of test: `tests/package/CMakeLists.txt` makes the ten requests
of `library.package` of the version, the tool makes them a second time,
and CMake hands the tool the first lists to compare. So a request that the
documents show a reader is one that was asked of the installed package in
every leg: in the table of building.md with the answer that the table
gives it, and anywhere else only if the package answers it. (The first
form of the test asked no more of a request outside the table than that
it was one of the ten, and a README that told a reader to write a request
for the next major version passed.) When the version of the `project()`
line changes, the test fails and names every place that still has the old
one, the two sentences of the notes that name the tag among them: the
notes may name the tag of an older version, and only directly behind the
word "since".

What it cannot see: a version in other words ("the first release", "the
major version 1", "this is release" and three numbers), the request in a
message of CMake that a page quotes (`requested version "2"` below the
table of building.md), and whether the sentence around a number is still
true. [CONTRIBUTING.md](../CONTRIBUTING.md#releasing) names the places of
that kind for whoever changes the version.
And one rule of writing follows from it: in the documents the word
"version" in front of three numbers means the version of this project, so
another program is named without it (CMake 3.20, clang 21.1.8).

**The notes of the release** (`release.notes`). docs/release-notes.md is
meant to be checked against the repository at the tag, and the test does
the part of that which is cheap: the files, the headers, the tests, the
functions and the macros that the notes name in code spans are in the
tree, and the functions are all nine of the public header. What the notes
say was open when the release was made stands between two comments,
`open-at-release:begin` and `open-at-release:end`; the test requires that
part and a number in it, and

```sh
python3 tools/check_release.py notes --online
```

asks GitHub whether every one of those numbers is open, fails if one is
not, and lists the open issues that the notes do not name. That is a step
of a release and not a test ([CONTRIBUTING.md](../CONTRIBUTING.md#releasing)):
no test of the suite uses the network. The rest of the notes, which is
most of them, is sentences, and no test reads a sentence.

**The links** (`docs.links`). Every link of a Markdown file of the
repository to a file or to a section must lead somewhere: more than 600
links in 16 files when this was written, about half of them to a section
of their own page and more than a hundred to a section or a line of
another file. A file must be one that
git tracks, under the spelling of the link; a section must be the anchor
of a heading. GitHub makes that anchor of the text of the heading, and the
tool makes it the same way: compared once with GitHub's own rendering of
the fifteen pages of the commit 294a26d, all 261 headings had the anchor
that the tool gives them (GitHub's API returns a page as HTML, in which
the anchor is the `id` of the element behind the heading; the comparison
is not a test, because it needs the network, and thirteen of those
headings, the ones whose anchor is more than their words in lower case,
are recorded in `docs.links_tool` with GitHub's anchors). What it does not
ask: an address elsewhere, of which the pages have a few dozen; and an
image is asked for as a file, while `bench.figures` asks what a page does
with it.

**The controls** (`release.tool`, `docs.links_tool`). Each tool reads
made-up trees in a temporary directory: one that is right, and copies with
one thing wrong each, which must be reported with the file and the line.
The table above lists them. On the committed tree the same was tried by
hand, one edit at a time, when the tests were written: a branch behind
`GIT_TAG` in the README, another version in the `project()` line, a title
of the notes with another version, the version as a number in
`cmake/InstallPackage.cmake`, a link to a section that does not exist, and
a closed issue between the markers of the notes for `--online`; and, after
the review of that pull request, a request for the next major version and
an exact request with two numbers in the README's `find_package()`, and
the tag of an older version in the two sentences of the notes that name
the tag. Each failed with the place named, and the pull request that
brought the tests has what they printed.

## Sanitizers

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSHEWCHUK_SANITIZE=address,undefined
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSHEWCHUK_SANITIZE=thread
```

The option instruments the library and the tests. The pristine reference is
left alone on purpose: it reads one element past the end of an array in
`fast_expansion_sum_zeroelim` (the value is unused), AddressSanitizer reports
that, and the file is never edited. The library does not have that read, and
the sanitizer build of the whole suite is how that is checked. Do not put
`-fsanitize` into `CMAKE_C_FLAGS`. CTest sets the sanitizer run-time options
itself (a small AddressSanitizer quarantine keeps each test process around
100 MB).

## Adding an implementation

Add one entry to the table in `tests/implementations.cpp` and one
`differential.<name>` test in `tests/CMakeLists.txt`. Use `--require-identical`
if the change is declared refactor-only (values must equal the reference's bit
for bit), and `--integer-stage` if it must return the library's values.

## The recorded hashes

`tests/corpus.h` records, per tier, a hash of the generated inputs, a hash of
the values the reference returns, and a hash of the values the library
returns. With contraction off they are the same for every compiler,
optimization level and platform tested. If `differential.reference` reports a
different hash on a new platform, that is a finding to report, not a number
to update. Update the hashes only when the generators change on purpose (the
library's also when a change to the library is meant to change returned
values, which needs its own justification).

`tests/test_metamorphic.cpp` records hashes of its own inputs on the quick
tier (`RECORDED_INPUTS`) and the corpus they were recorded for
(`RECORDED_FOR_CORPUS`, the quick tier's corpus hash of `tests/corpus.h`).
After a change of the generators `library.metamorphic.<predicate>` fails
until both are recorded again, and prints the values. With the corpus and
the test unchanged, a different hash of its inputs is a finding about that
test: its choices then depend on the build.
