# Mutation testing

Does anything notice when the library is made wrong? A *mutant* is a small
wrong edit of the library's source: an error bound halved, a guard floor
lowered, a carry dropped, a tier that takes one bit too many.
`tools/mutation.py` applies the mutants of [`tools/mutants.json`](../tools/mutants.json)
one at a time to a copy of the tree, builds it, runs the quick test tier, and
records what stopped each one. This page is its result.

It exists because a sign test cannot validate a threshold: a filter with an
error bound that is too small, or a guard with a floor that is too low,
returns the exact sign on almost every input (issue #11;
[proofs/input-domain.md](proofs/input-domain.md), section 10). The table
shows, mutant by mutant, which thresholds the tests hold, which only the
`static_assert`s of the proofs hold, and which nothing holds. What follows
from that for a change to such code is in [CONTRIBUTING.md](../CONTRIBUTING.md).

## What is recorded

- **Compile time.** `compiles`, or the `static_assert` that stops the mutant.
  If several fire, the one named is the first by file and line, those of
  `src/` before those of the tests.
- **Tests.** The quick tier ([testing.md](testing.md)) of a Release build,
  without the benchmark smoke tests and without two kinds of test that can
  fail for a mutant whatever it computes: the budget gate
  (`library.budgets`, [budgets.md](budgets.md)), which fails when a mutant's
  code or stack frames have another size, and the tests of the coverage
  list (`coverage.*`, [testing.md](testing.md#source-coverage)), which
  compare that list with the text of the source and fail for a mutant that
  edits a line or a declaration the list names. Neither says anything about
  a mutant's results. (The harness leaves out its own tests as well,
  `mutation.*`: they are about this page and about the harness, which no
  mutant of the source changes.) `killed`: at least one test that passes
  on the unmutated tree ran to its end on the mutant and failed, or crashed.
  The failing tests are listed in ctest's order, so the first one named is
  the first to fail. `survives`: every test passes.

  Only a test that ctest reports as failed counts. If a cap of the harness
  cuts the tests off, the ones that had not finished have no verdict, so the
  mutant has none: that is an error of the run, never a result. A test that
  ctest stops at the test's own time limit (600 seconds in the quick tier)
  is recorded apart from the failed ones, because the harness cannot tell a
  mutant that hangs a test from a machine that was too slow. A mutant on
  which that happens and no test fails is listed as `no verdict`, counted
  apart in the score, and needs a note like a mutant that survives.

  **A mutant that a `static_assert` stops is built a second time with every
  `static_assert` disabled** (a macro forced into every C++ translation
  unit), and the tests run on that build. So the column always says what the
  tests alone would have noticed, which is the question of issue #11, and
  the mutant list does not have to delete assertions by hand.
- **Wrong results, or not.** A killed mutant is marked `wrong results` if a
  failing test saw a predicate return, for finite coordinates, a sign that is
  not the exact one or a value that is not finite. That is: a disagreement
  with the oracle in `differential.*`, `library.input_domain`,
  `library.orient2d_first_test`, `library.lto_fast_math_caller` (these two
  for both forms of the interface: the value, and the int of the
  sign-returning function) or
  `library.filter_soundness` (which compares the sign of every call it
  makes, besides the filters); a seed of
  the fuzz target on which the library returns a wrong sign or a value that
  is not finite (`fuzz.seed_corpus`); or a violated relation between results
  in `library.metamorphic.<predicate>`, where no oracle is asked and what is
  seen is two results that cannot both be exact (or one that contradicts
  what is known by construction). Those tests are in bold in the table.
  Otherwise the mutant is marked `crash` if a test process died, and `no
  wrong result` if the tests failed for other reasons only: a returned value
  that is not the one the 1996 reference fixes, a call that took another
  route or stage than the tests expect, a count of calls per route, a seed
  that the fuzz corpus requires for a route, a constant the tests restate, a
  filter evaluation that is further from the determinant than its error
  bound allows on a call whose sign is right, a failed check of the guard of
  the first filter or of the integer stage on its own. Such a test pins the
  code to what it is, or shows that a bound no longer covers an error or
  that a guard no longer is the one the proof is about; it does not show a
  wrong result of the mutant.
- **Same object code.** The object file of the shipped library is byte for
  byte the unmutated one: the mutant is in code that this compiler does not
  put into the library (the portable limb arithmetic, the scalar forms of
  `orient2d`'s stage B and of the first filter of `insphere`, derivations
  evaluated at compile time, the form of the sign-returning functions'
  conversion that another compiler gets), or it is an attribute that only
  a link-time optimizer reads, which the shipped library is built
  without. Only a
  test-only build, or nothing, can tell such a mutant from the original.

A mutant that does not apply exactly once, one that fails to compile for a
reason other than a `static_assert`, and one whose build or tests a cap of
the harness stopped are errors: the run fails, and the result is neither
kept for a later run nor accepted into this page.

## The table

<!-- mutation-table:begin -->
Generated by `tools/mutation.py report` from [`mutation-results.json`](mutation-results.json): commit `2e9810b65081`, Clang 21.1.8 on Linux x86_64, Release, [run 47775792700](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47775792700), 2026-12-07. The quick tier had 113 tests (5 more were skipped: `negative_control.default_flags`, `library.fp_environment_function.alternate_handling`, `library.row_alignment`, `negative_control.row_alignment`, `library.refuses_x87`).

**Score.** 246 mutants.

| | mutants |
|---|--:|
| stopped at compile time by a `static_assert` | 51 |
| &nbsp;&nbsp;of those, by an assertion of the library (`src/`) | 45 |
| &nbsp;&nbsp;of those, only by an assertion in the source of a test: the library alone compiles | 6 |
| killed by the tests | 232 |
| &nbsp;&nbsp;of those, a test saw a wrong result | 149 |
| &nbsp;&nbsp;of those, no wrong result seen, but a test crashed | 0 |
| &nbsp;&nbsp;of those, neither (another value, another route, a count, a seed that is required for a route, a restated constant, a filter beyond its error bound on a call whose sign is right, a check of the guard or of the integer stage on its own) | 83 |
| not killed by any test | 14 |
| &nbsp;&nbsp;of those, stopped by a `static_assert` | 4 |
| &nbsp;&nbsp;of those, stopped by nothing | 10 |

The tests alone kill 232 of 246 (94.3%), 149 of 246 (60.6%) by a wrong result. The tests and the `static_assert`s together stop 236 of 246 (95.9%).

### Error-bound constants

The constants of `src/constants.h` that the first filters and the stages of `orient2d` use. Each is guarded by a `static_assert` against the formula of the 1996 `exactinit()`.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `const.ccwerrboundA.half` | `ccwerrboundA` halved | stopped: `ccwerrboundA == (3.0 + 16.0 * epsilon) * epsilon` in `src/constants.h` and 1 more | killed, wrong results | `library.constants`, `library.stages`, `library.orient2d_first_test`, `library.input_domain`, **`differential.library_expansion_only`**, **`differential.library`** and 10 more |
| `const.ccwerrboundA.ulp` | `ccwerrboundA` one unit in the last place smaller | stopped: `ccwerrboundA == (3.0 + 16.0 * epsilon) * epsilon` in `src/constants.h` | killed, no wrong result | `library.constants`, `library.filter_soundness`, `library.orient2d_stage_b_estimate` |
| `const.ccwerrboundB.half` | `ccwerrboundB` halved | stopped: `ccwerrboundB == (2.0 + 12.0 * epsilon) * epsilon` in `src/constants.h` and 1 more | killed, wrong results | `library.constants`, `library.stages`, `library.input_domain`, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 8 more |
| `const.ccwerrboundC.half` | `ccwerrboundC` halved (issue #11) | stopped: `ccwerrboundC == (9.0 + 64.0 * epsilon) * epsilon * epsilon` in `src/constants.h` and 1 more | killed, no wrong result | `library.constants`, `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 4 more |
| `const.resulterrbound.half` | `resulterrbound` halved | stopped: `resulterrbound == (3.0 + 8.0 * epsilon) * epsilon` in `src/constants.h` | killed, no wrong result | `library.constants`, `differential.library_expansion_only`, `library.orient2d_forced_stages` |
| `const.o3derrboundA.half` | `o3derrboundA` halved | stopped: `o3derrboundA == (7.0 + 56.0 * epsilon) * epsilon` in `src/constants.h` and 1 more | killed, wrong results | `library.constants`, `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked` and 6 more |
| `const.iccerrboundA.half` | `iccerrboundA` halved | stopped: `iccerrboundA == (10.0 + 96.0 * epsilon) * epsilon` in `src/constants.h` and 1 more | killed, wrong results | `library.constants`, `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 5 more |
| `const.iccerrboundA.6` | `iccerrboundA` with 6 in place of 10: (6 + 96ε)ε (issue #11) | stopped: `iccerrboundA == (10.0 + 96.0 * epsilon) * epsilon` in `src/constants.h` and 1 more | killed, no wrong result | `library.constants`, `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 5 more |
| `const.isperrboundA.half` | `isperrboundA` halved | stopped: `isperrboundA == (16.0 + 224.0 * epsilon) * epsilon` in `src/constants.h` and 1 more | killed, no wrong result | `library.constants`, `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked` and 6 more |
| `const.splitter` | `splitter` 2^27 in place of 2^27 + 1 | stopped: `run_exactinit_loop().splitter == splitter` in `src/constants.h` and 2 more | killed, no wrong result | `library.constants` |

### Filter comparisons and error bounds

The same loosening where the bound is used, which no `static_assert` sees, and the comparisons themselves.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `bound.orient2d.A.half` | `orient2d` first test: the error bound is half of `ccwerrboundA * detsum` | compiles | killed, wrong results | `library.stages`, `library.orient2d_first_test`, `library.input_domain`, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 10 more |
| `bound.orient2d.A.1024th` | `orient2d` first test: the error bound is 1/1024 of `ccwerrboundA * detsum` | compiles | killed, wrong results | `library.stages`, `library.orient2d_first_test`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 12 more |
| `bound.orient2d.B.half` | `orient2d` stage B: the error bound is half of `ccwerrboundB * detsum` | compiles | killed, wrong results | `library.stages`, `library.input_domain`, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 7 more |
| `bound.orient2d.C.half` | `orient2d` stage C: the error bound halved | compiles | killed, no wrong result | `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `library.lto_fast_math_caller` and 4 more |
| `bound.orient2d.C.no-result-term` | `orient2d` stage C: the error bound without its term `resulterrbound * \|det\|` | compiles | killed, no wrong result | `library.orient2d_forced_stages` |
| `bound.orient3d.A.half` | `orient3d` first filter: the error bound is half of `o3derrboundA * permanent` | compiles | killed, wrong results | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 5 more |
| `bound.orient3d.A.1024th` | `orient3d` first filter: the error bound is 1/1024 of `o3derrboundA * permanent` | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 12 more |
| `bound.incircle.A.half` | `incircle` first filter: the error bound is half of `iccerrboundA * permanent` | compiles | killed, wrong results | `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `library.lto_fast_math_caller` and 4 more |
| `bound.incircle.A.1024th` | `incircle` first filter: the error bound is 1/1024 of `iccerrboundA * permanent` | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 10 more |
| `bound.insphere.A.half` | `insphere` first filter: the error bound is half of `isperrboundA * permanent` | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 5 more |
| `bound.insphere.A.1024th` | `insphere` first filter: the error bound is 1/1024 of `isperrboundA * permanent` | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 11 more |
| `cmp.orient2d.A.strict` | `orient2d` first test: `>` in place of `>=` | compiles | killed, no wrong result | `library.filter_soundness` |
| `cmp.orient2d.A.always` | `orient2d` first test: the comparison dropped (inside the window `det` is always returned) (PR #75) | compiles | killed, wrong results | `library.stages`, `library.orient2d_first_test`, **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 12 more |
| `cmp.orient2d.B.strict` | `orient2d` stage B: `>` in place of `>=` | compiles | killed, no wrong result | `library.filter_soundness`, `library.orient2d_forced_stages` |
| `cmp.orient2d.B.always` | `orient2d` stage B: the comparison dropped (its estimate is always returned) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 10 more |
| `cmp.orient2d.C.strict` | `orient2d` stage C: `>` in place of `>=` | compiles | killed, no wrong result | `library.filter_soundness`, `library.orient2d_forced_stages` |
| `cmp.orient2d.C.always` | `orient2d` stage C: the comparison dropped (its estimate is always returned) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 8 more |
| `cmp.orient2d.Bx.one-tail` | `orient2d` stage Bx: the tail of `acx` is not tested | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 9 more |
| `cmp.filter.nonstrict` | first filter of `orient3d`, `incircle`, `insphere`: `>=` in place of `>` | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `library.lto_fast_math_caller` and 5 more |
| `cmp.filter.not-finite` | first filter of `orient3d`, `incircle`, `insphere`: `det` is not required to be finite (input-domain.md, section 10) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`**, **`library.metamorphic.incircle`**, **`library.metamorphic.insphere`**, `negative_control.metamorphic_negated` and 3 more |
| `cmp.filter.always` | first filter of `orient3d`, `incircle`, `insphere`: the comparison dropped (every finite `det` is certified) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 16 more |

### Error bounds of stages B and C of orient3d, incircle and insphere

The filters behind the first one of these three predicates (stages B and C of 1996), which the shipped library reaches only when its integer stage declines a call. The test-only build records no estimate for them, so no test compares one of their estimates with its bound: a bound that is too small shows as a wrong sign on an input that needs more of it, or as a call that is decided one stage earlier than the 1996 code decides it.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `bound.orient3d.B.1024th` | `orient3d` stage B: the error bound is 1/1024 of `o3derrboundB * permanent` (PR #101) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 7 more |
| `bound.orient3d.C.1024th` | `orient3d` stage C: the error bound is 1/1024 of `o3derrboundC * permanent + resulterrbound * \|det\|` (PR #101) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 8 more |
| `bound.incircle.B.1024th` | `incircle` stage B: the error bound is 1/1024 of `iccerrboundB * permanent` (PR #101) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 7 more |
| `bound.incircle.C.1024th` | `incircle` stage C: the error bound is 1/1024 of `iccerrboundC * permanent + resulterrbound * \|det\|` (PR #101) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 6 more |
| `bound.insphere.B.1024th` | `insphere` stage B: the error bound is 1/1024 of `isperrboundB * permanent` (PR #101) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 8 more |
| `bound.insphere.C.1024th` | `insphere` stage C: the error bound is 1/1024 of `isperrboundC * permanent + resulterrbound * \|det\|` (PR #101) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 8 more |
| `bound.orient3d.B.half` | `orient3d` stage B: the error bound is half of `o3derrboundB * permanent` (PR #112) | compiles | killed, wrong results | `library.stages`, `library.input_domain`, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 4 more |
| `bound.orient3d.C.half` | `orient3d` stage C: the error bound is half of `o3derrboundC * permanent + resulterrbound * \|det\|` (PR #112) | compiles | killed, no wrong result | `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `library.lto_fast_math_caller` |
| `bound.incircle.B.half` | `incircle` stage B: the error bound is half of `iccerrboundB * permanent` (PR #112) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 1 more |
| `bound.incircle.C.half` | `incircle` stage C: the error bound is half of `iccerrboundC * permanent + resulterrbound * \|det\|` (PR #112) | compiles | killed, no wrong result | `differential.library_expansion_only` |
| `bound.insphere.B.half` | `insphere` stage B: the error bound is half of `isperrboundB * permanent` (PR #112) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 1 more |
| `bound.insphere.C.half` | `insphere` stage C: the error bound is half of `isperrboundC * permanent + resulterrbound * \|det\|` (PR #112) | compiles | killed, no wrong result | `library.stages`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `library.lto_fast_math_caller` |

### Behind stage C of orient3d, incircle and insphere: the wide tier, and the capacities of stage B

Where the 1996 code has its stage D for these three predicates, the library asks its integer stage with the request `always_exact` (`*_wide_tier()` in `src/predicates.cpp`), and the array that stage B sums into has the capacity stage B needs. A call gets there only with coordinates more than 317 bits wide inside the floating-point domain. The corpus has such calls with six limbs per coordinate difference; `library.input_domain` has them with seven and eight, and for `insphere`, whose domain admits a seventh limb at its last three widths only (382 to 384 bits), with a family of its own at that edge of the domain.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `handoff.orient3d.dropped` | `orient3d` behind stage C: the handoff to the wide tier is dropped, and the estimate of stage C is returned although its error bound did not certify it (issue #81) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 14 more |
| `handoff.orient3d.swapped` | `orient3d` behind stage C: the wide tier gets two points exchanged (issue #81) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 13 more |
| `handoff.orient3d.may-refuse` | `orient3d` behind stage C: the integer stage is asked with the default request, which refuses these inputs, and the refusal is returned as a value (issue #81) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 14 more |
| `handoff.orient3d.stages-skipped` | `orient3d`: what the integer stage refuses goes to the wide tier at once, and stages B, Bx and C never run (exact, other values and another route) (issue #81) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 2 more |
| `handoff.incircle.dropped` | `incircle` behind stage C: the handoff to the wide tier is dropped, and the estimate of stage C is returned although its error bound did not certify it (issue #81) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 12 more |
| `handoff.incircle.swapped` | `incircle` behind stage C: the wide tier gets two points exchanged (issue #81) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`** and 11 more |
| `handoff.incircle.may-refuse` | `incircle` behind stage C: the integer stage is asked with the default request, which refuses these inputs, and the refusal is returned as a value (issue #81) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 12 more |
| `handoff.incircle.stages-skipped` | `incircle`: what the integer stage refuses goes to the wide tier at once, and stages B, Bx and C never run (exact, other values and another route) (issue #81) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 2 more |
| `handoff.insphere.dropped` | `insphere` behind stage C: the handoff to the wide tier is dropped, and the estimate of stage C is returned although its error bound did not certify it (issue #81) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 14 more |
| `handoff.insphere.swapped` | `insphere` behind stage C: the wide tier gets two points exchanged (issue #81) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 13 more |
| `handoff.insphere.may-refuse` | `insphere` behind stage C: the integer stage is asked with the default request, which refuses these inputs, and the refusal is returned as a value (issue #81) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 13 more |
| `handoff.insphere.stages-skipped` | `insphere`: what the integer stage refuses goes to the wide tier at once, and stages B, Bx and C never run (exact, other values and another route) (issue #81) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 2 more |
| `handoff.orient3d.wrong-below-the-corpus` | `orient3d` behind stage C: the sign of the wide tier is flipped where the first coordinate is below 2^-200 in magnitude: smaller than any coordinate of the corpus (2^-142 and more), and inside the floating-point domain of `orient3d`, which admits a lowest set bit of 2^-304 (issue #81) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`**, `negative_control.metamorphic_negated`, **`library.filter_soundness`** |
| `handoff.incircle.wrong-below-the-corpus` | `incircle` behind stage C: the sign of the wide tier is flipped where the first coordinate is below 2^-150 in magnitude: smaller than any coordinate of the corpus (2^-142 and more), and inside the floating-point domain of `incircle`, which admits a lowest set bit of 2^-228 (issue #81) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.incircle`**, **`library.filter_soundness`** |
| `handoff.insphere.six-limbs` | `insphere` behind stage C: a tier compiled for six limbs per coordinate difference in the place of the wide tier. It holds the widths up to 381 bits, which are all that the corpus has, and not the 382 to 384 bits that the floating-point domain of `insphere` also admits (seven limbs). The test-only build records the wide tier all the same, so no check of a route sees the difference (the review of pull request #140 (issue #81)) | compiles | killed, wrong results | **`library.input_domain`**, **`fuzz.seed_corpus`** |
| `handoff.orient3d.not-finite-unchecked` | `orient3d` behind stage C: the answer `not_finite` of the integer stage is not tested for, and would be returned as a value (issue #81) | compiles | **survives** |  |
| `capacity.orient3d.fin1` | `orient3d` stage B: the array of its expansion has 23 components in place of 24 (issue #81) | stopped: `sizeof abdet == sizeof adet + sizeof bdet && sizeof fin1 == sizeof abdet + sizeof cdet, "a sum has at most the components of its two operands toget...` in `src/predicates.cpp` | **survives** (same object code) |  |
| `capacity.incircle.fin1` | `incircle` stage B: the array of its expansion has 95 components in place of 96 (issue #81) | stopped: `sizeof adet == sizeof axxbc + sizeof ayybc && sizeof bdet == sizeof bxxca + sizeof byyca && sizeof cdet == sizeof cxxab + sizeof cyyab && sizeof ab...` in `src/predicates.cpp` | **survives** (same object code) |  |

### The guard of the first filter

Floors, ceilings and the mechanism of `src/filter_guard.h`, and where `src/predicates.cpp` applies them.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `guard.removed` | guard removed from the first filter of `orient3d` and `incircle` (`holds()` is always true) (input-domain.md, section 10) | compiles | killed, wrong results | **`library.input_domain`**, `library.fp_environment.default`, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`**, **`library.metamorphic.incircle`**, `negative_control.metamorphic_negated` and 3 more |
| `guard.removed.squares` | guard removed from the first filter of `insphere` (`holds_for_squares()` is always true) (input-domain.md, section 10) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.incircle`**, **`library.metamorphic.insphere`**, `negative_control.metamorphic_negated`, **`library.filter_soundness`**, `library.first_filter_forms` and 2 more |
| `guard.no-coordinate-test` | the coordinate test dropped from the guard of `orient3d` and `incircle` (floor kept, i.e. D = 1) (input-domain.md, section 10) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.orient3d`**, `negative_control.metamorphic_negated`, `library.filter_guard`, **`fuzz.seed_corpus`** |
| `guard.no-lift-test` | the test of the lifted coordinates dropped from the guard of `insphere` (floor kept, i.e. D = 1) (input-domain.md, section 10) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.insphere`**, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.no-floor-test` | the floor test dropped from the guard of `orient3d` and `incircle` | compiles | killed, wrong results | **`library.input_domain`**, `library.fp_environment.default`, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`**, **`library.metamorphic.incircle`**, `negative_control.metamorphic_negated` and 3 more |
| `guard.no-floor-test.squares` | the floor test dropped from the guard of `insphere` | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.incircle`**, **`library.metamorphic.insphere`**, `negative_control.metamorphic_negated`, **`library.filter_soundness`**, `library.filter_guard` and 1 more |
| `guard.orient3d.reads-x` | `orient3d`'s guard reads the x coordinates instead of z (input-domain.md, section 10) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.orient3d`**, `negative_control.metamorphic_negated`, `fuzz.seed_corpus` |
| `guard.orient3d.floor-100` | floor of the `orient3d` guard lowered by 100: 2^-953 in place of 2^-853 (input-domain.md, section 10) | stopped: `sound(orient3d_guard, orient3d_filter())` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.input_domain`, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.orient3d.floor-1022` | floor of the `orient3d` guard at 2^-1022, the lowest the bit arithmetic allows (input-domain.md, section 10) | stopped: `sound(orient3d_guard, orient3d_filter())` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.input_domain`, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.incircle.floor-100` | floor of the `incircle` guard lowered by 100: 2^-952 in place of 2^-852 (input-domain.md, section 10) | stopped: `sound(incircle_guard, incircle_filter())` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.input_domain`, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.incircle.floor-1022` | floor of the `incircle` guard at 2^-1022, the lowest the bit arithmetic allows (input-domain.md, section 10) | stopped: `sound(incircle_guard, incircle_filter())` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.input_domain`, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.insphere.floor-100` | floor of the `insphere` guard lowered by 100: 2^-783 in place of 2^-683 (input-domain.md, section 10) | stopped: `sound(insphere_guard, insphere_filter())` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.insphere.floor-1022` | floor of the `insphere` guard at 2^-1022, the lowest the bit arithmetic allows (input-domain.md, section 10) | stopped: `sound(insphere_guard, insphere_filter())` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.input_domain`, `library.first_filter_forms`, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.orient3d.floor+100` | floor of the `orient3d` guard raised by 100: 2^-753 (stricter than the proof needs; still exact) | stopped: `needed_floor(orient3d_filter()) == orient3d_guard.floor_exponent` in `src/filter_guard.h` | killed, no wrong result | `library.filter_guard` |
| `guard.insphere.floor+100` | floor of the `insphere` guard raised by 100: 2^-583 (stricter than the proof needs; still exact) (PR #92) | stopped: `needed_floor(insphere_filter()) == insphere_guard.floor_exponent` in `src/filter_guard.h` | killed, no wrong result | `library.stages`, `library.fp_environment.flush_to_zero`, `library.fp_environment.denormals_are_zero`, `library.fp_environment.flush_to_zero_and_denormals_are_zero`, `library.filter_guard` |
| `guard.insphere.floor+30` | floor of the `insphere` guard raised by 30: 2^-653 (stricter than the proof needs; still exact) (PR #92) | stopped: `needed_floor(insphere_filter()) == insphere_guard.floor_exponent` in `src/filter_guard.h` | killed, no wrong result | `library.stages`, `library.fp_environment.flush_to_zero`, `library.fp_environment.denormals_are_zero`, `library.fp_environment.flush_to_zero_and_denormals_are_zero`, `library.filter_guard` |
| `guard.incircle.power-1` | `incircle` guard: D in place of D² | stopped: `sound(incircle_guard, incircle_filter())` in `src/filter_guard.h` | killed, no wrong result | `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.insphere.power-2` | `insphere` guard: D² in place of D³ | stopped: `sound(insphere_guard, insphere_filter())` in `src/filter_guard.h` | killed, no wrong result | `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.incircle.no-halving` | `incircle` guard: the exponent of D is q in place of floor(q / 2) | compiles | killed, no wrong result | `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.insphere.no-third` | `insphere` guard: the exponent of D is q in place of floor(q / 3) | compiles | killed, wrong results | **`library.input_domain`**, `library.filter_guard`, `fuzz.seed_corpus` |
| `guard.insphere.fourth` | `insphere` guard: the exponent of D is floor(q / 4) in place of floor(q / 3) (stricter than the proof needs; still exact) | compiles | killed, no wrong result | `library.fp_environment.flush_to_zero`, `library.fp_environment.denormals_are_zero`, `library.fp_environment.flush_to_zero_and_denormals_are_zero`, `library.filter_guard` |
| `guard.limit.one-binade` | guard of `orient3d` and `incircle`: the coordinates may be one binade larger than the proof allows | compiles | killed, no wrong result | `library.filter_guard` |
| `guard.limit.squares.one-binade` | guard of `insphere`: the lifted coordinates may be one binade larger than the proof allows | compiles | killed, no wrong result | `library.filter_guard` |
| `guard.limit.squares.as-coordinates` | guard of `insphere`: the lifted coordinates are held to the limit of the coordinates, 2^(j - 1) in place of 2^(2j - 1) (stricter than the proof needs; still exact) | compiles | killed, no wrong result | `library.stages`, `library.fp_environment.flush_to_zero`, `library.fp_environment.denormals_are_zero`, `library.fp_environment.flush_to_zero_and_denormals_are_zero`, `library.filter_guard` |
| `guard.third` | floor(q / 3) computed with a multiplier one too small | stopped: `third_is_exact()` in `src/filter_guard.h` | killed, no wrong result | `library.filter_guard` |
| `guard.absorb-55` | derivation: 2^55 in place of 2^56 per addition after an unclean value (Lemma S) | stopped: `needed_floor(orient3d_filter()) == orient3d_guard.floor_exponent` in `src/filter_guard.h` and 2 more | **survives** (same object code) |  |
| `guard.tiny-product` | derivation: a product is called clean above 2^-1023 in place of 2^-1022 (Lemma P) | stopped: `needed_floor(orient3d_filter()) == orient3d_guard.floor_exponent` in `src/filter_guard.h` and 2 more | **survives** (same object code) |  |
| `guard.orient2d.floor-800` | `orient2d` window: floor 2^-800 in place of 2^-600 (input-domain.md, section 10) | stopped: `orient2d_floor_exponent + 51 - 104 > 3 * absorb + tiny_product + absorb` in `src/filter_guard.h` | killed, no wrong result | `library.orient2d_first_test`, `library.filter_soundness`, `negative_control.filter_soundness`, `fuzz.seed_corpus` |
| `guard.orient2d.floor-1000` | `orient2d` window: floor 2^-1000 in place of 2^-600 (input-domain.md, section 10) | stopped: `orient2d_filter().det.control2 < orient2d_floor_exponent && orient2d_filter().permanent.control2 < orient2d_floor_exponent && orient2d_filter().det...` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.orient2d_first_test`, `library.input_domain`, `library.filter_soundness`, `negative_control.filter_soundness`, `fuzz.seed_corpus` |
| `guard.orient2d.floor-1022` | `orient2d` window: floor 2^-1022 in place of 2^-600 (input-domain.md, section 10) | stopped: `orient2d_filter().det.control2 < orient2d_floor_exponent && orient2d_filter().permanent.control2 < orient2d_floor_exponent && orient2d_filter().det...` in `src/filter_guard.h` and 1 more | killed, no wrong result | `library.orient2d_first_test`, `library.input_domain`, `library.filter_soundness`, `negative_control.filter_soundness`, `fuzz.seed_corpus` |
| `guard.orient2d.ceiling-1024` | `orient2d` window: ceiling 2^1024 in place of 2^950 (input-domain.md, section 10) | stopped: `orient2d_ceiling_exponent + 53 + 3 < 1024` in `src/filter_guard.h` | killed, no wrong result | `library.orient2d_first_test`, `library.filter_soundness`, `fuzz.seed_corpus` |
| `guard.orient2d.no-window` | `orient2d`: window removed (any finite error bound) (input-domain.md, section 10) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, `library.fp_environment.default`, `library.fp_environment.round_down`, `library.fp_environment.round_toward_zero`, **`library.metamorphic.orient2d`** and 6 more |
| `guard.orient2d.window-not-in-test` | `orient2d`: the window dropped from the first condition (still tested before stage B) (PR #75) | compiles | killed, wrong results | `library.api`, **`library.orient2d_first_test`**, **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked` and 13 more |
| `guard.orient2d.adapt-outside-window` | `orient2d`: stages B and C entered outside the window (PR #75) | compiles | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 13 more |

### The floating-point domain

The limits of `in_floating_point_domain()` in `src/integer_stage.h`.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `domain.always-inside` | floating-point domain: every input counts as inside (input-domain.md, section 10) | stopped: `stage::floating_point_max_exponent == FLOATING_POINT_MAX_EXPONENT && stage::floating_point_min_grid == FLOATING_POINT_MIN_GRID, "tests/width.h must...` in `tests/test_integer_stage.cpp` | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` and 12 more |
| `domain.max-exponent-202` | floating-point domain: largest exponent 202 in place of 201 | stopped: `stage::floating_point_max_exponent == FLOATING_POINT_MAX_EXPONENT && stage::floating_point_min_grid == FLOATING_POINT_MIN_GRID, "tests/width.h must...` in `tests/test_integer_stage.cpp` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.orient2d_forced_stages` and 1 more |
| `domain.max-exponent-210` | floating-point domain: largest exponent 210 in place of 201 (input-domain.md, section 10) | stopped: `stage::floating_point_max_exponent == FLOATING_POINT_MAX_EXPONENT && stage::floating_point_min_grid == FLOATING_POINT_MIN_GRID, "tests/width.h must...` in `tests/test_integer_stage.cpp` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.orient2d_forced_stages` and 1 more |
| `domain.max-exponent-260` | floating-point domain: largest exponent 260 in place of 201 (input-domain.md, section 10) | stopped: `stage::floating_point_max_exponent == FLOATING_POINT_MAX_EXPONENT && stage::floating_point_min_grid == FLOATING_POINT_MIN_GRID, "tests/width.h must...` in `tests/test_integer_stage.cpp` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.orient2d_forced_stages` and 1 more |
| `domain.min-grid-1200` | floating-point domain: `d L >= -1200` in place of -914 (input-domain.md, section 10) | stopped: `stage::floating_point_max_exponent == FLOATING_POINT_MAX_EXPONENT && stage::floating_point_min_grid == FLOATING_POINT_MIN_GRID, "tests/width.h must...` in `tests/test_integer_stage.cpp` | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` and 8 more |
| `domain.min-grid-1074` | floating-point domain: `d L >= -1074` in place of -914 (no margin for the error-bound constants) (input-domain.md, section 10) | stopped: `stage::floating_point_max_exponent == FLOATING_POINT_MAX_EXPONENT && stage::floating_point_min_grid == FLOATING_POINT_MIN_GRID, "tests/width.h must...` in `tests/test_integer_stage.cpp` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.filter_soundness` and 2 more |
| `domain.degree-ignored` | floating-point domain: `L >= -914` whatever the degree d | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` and 8 more |
| `domain.high-off-by-one` | floating-point domain: the largest exponent is read one too low (H <= 202 passes) | compiles | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.orient2d_forced_stages` and 1 more |
| `domain.low-off-by-one` | floating-point domain: the lowest set bit is read one too high | compiles | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.filter_soundness` and 2 more |

### Integer stage: tier limits and limb counts

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `tier.limit-formula` | tier limit `64 D - 2` in place of `64 D - 3` (PR #60) | stopped: `tier_holds_every_intermediate(1, max_width(1))` in `src/integer_stage.h` and 9 more | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 6 more |
| `tier.1.one-bit-more` | tier 1 takes widths one bit beyond its limit | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `fuzz.seed_corpus` |
| `tier.2.one-bit-more` | tier 2 takes widths one bit beyond its limit | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `fuzz.seed_corpus` |
| `tier.3.one-bit-more` | tier 3 takes widths one bit beyond its limit | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `fuzz.seed_corpus` |
| `tier.4.one-bit-more` | tier 4 takes widths one bit beyond its limit (PR #76) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `fuzz.seed_corpus` |
| `tier.5.one-bit-more` | tier 5 takes widths one bit beyond its limit (PR #76) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 5 more |
| `tier.4.eight-bits-more` | tier 4 takes widths eight bits beyond its limit (PR #76) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 19 more |
| `tier.5.eight-bits-more` | tier 5 takes widths eight bits beyond its limit (PR #76) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 20 more |
| `tier.accepts.one-bit-more` | `tier_accepts()`: every fast tier takes widths one bit beyond its limit (PR #92) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 5 more |
| `tier.accepts.four-bits-more` | `tier_accepts()`: every fast tier takes widths four bits beyond its limit (issue #66, PR #92) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 20 more |
| `tier.accepts.one-bit-less` | `tier_accepts()`: every fast tier stops one bit below its limit (exact, another route) (PR #92) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 5 more |
| `tier.dispatch.next-tier` | the dispatch enters tier D on the threshold of tier D + 1 (PR #92) | compiles | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 26 more |
| `tier.dispatch.width-minus-one` | the dispatch asks `tier_accepts()` about the width minus one: every fast tier takes widths one bit beyond its limit | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 5 more |
| `tier.4.stops-early` | tier 4 stops 32 bits above the limit of tier 3; tier 5 takes the rest (exact, another route) (PR #76) | stopped: `dispatch_thresholds_are_right()` in `src/integer_stage.h` | killed, no wrong result | `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `fuzz.seed_corpus` |
| `tier.2.runs-tier-1` | tier 2 computes with one limb per difference | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 24 more |
| `tier.3.runs-tier-2` | tier 3 computes with two limbs per difference | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 19 more |
| `tier.4.runs-tier-3` | tier 4 computes with three limbs per difference (PR #76) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 19 more |
| `tier.5.runs-tier-4` | tier 5 computes with four limbs per difference (PR #76) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 20 more |
| `tier.5.dropped` | tier 5 dropped: its widths are refused or go to the wide tier (exact, another route) (PR #76) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 19 more |
| `tier.out-of-line.orient3d` | the out-of-line `orient3d` of tier D computes in tier D - 1 (PR #76) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 17 more |
| `tier.always-exact.wide` | under `always_exact`, widths of tiers 4 and 5 go to the wide tier (exact, another route) (PR #76) | compiles | killed, no wrong result | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` |
| `tier.always-exact.wide.tier-5` | under `always_exact`, widths of tier 5 go to the wide tier (exact, another route) (PR #92) | compiles | killed, no wrong result | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` |
| `wide.32-limbs` | wide tier with 32 limbs per difference in place of 33 (input-domain.md, section 10) | stopped: `max_width(wide_tier) >= max_finite_width, "the wide tier must hold every finite input"` in `src/integer_stage.h` and 2 more | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked` (crashed) and 8 more |
| `wide.runs-tier-3` | wide tier replaced by tier 3 (input-domain.md, section 10) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.limbs-for-width.late` | wide tier: the limb count grows one bit of width too late (PR #77) | stopped: `limbs_for_width_is_right()` in `src/integer_stage.h` and 2 more | killed, wrong results | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `integer_stage.widths`, **`fuzz.seed_corpus`** |
| `wide.limbs-for-width.more` | wide tier: one limb more than the width needs (PR #77) | stopped: `limbs_for_width_is_right()` in `src/integer_stage.h` and 2 more | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked` (crashed), `integer_stage.checked_portable` (crashed) and 7 more |
| `bits.lift3` | derivation: the bound of the sum of three squares one bit too small | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable`, `integer_stage.widths` |
| `bits.insphere-det` | derivation: the bound of the `insphere` determinant one bit too small | compiles | killed, no wrong result (same object code) | `integer_stage.widths` |

### Routing

Which stage is asked, and what is done with its answer.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `route.not-finite` | integer stage: a coordinate that is not finite is not reported | compiles | killed, no wrong result | `library.api`, `library.api_c`, `library.input_domain`, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked` and 10 more |
| `route.prefer-fp.all-zero` | integer stage, `prefer_floating_point`: all coordinates zero is refused instead of decided | compiles | killed, no wrong result | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, `library.orient2d_forced_stages` |
| `route.refusal-inverted` | integer stage: a wide input is refused outside the floating-point domain instead of inside | compiles | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, `differential.library`, `differential.library_hooked`, `differential.library_portable` and 14 more |
| `route.never-refuses` | integer stage: never refuses; wide inputs inside the floating-point domain go to the wide tier (exact, another route) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 5 more |
| `route.requests-ignored` | integer stage: `prefer_floating_point` and `always_exact` are treated as the default request | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 22 more |
| `route.orient2d.zero-products` | `orient2d`: two zero products trusted without a zero factor (input-domain.md, section 10) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, `library.fp_environment.default`, `library.fp_environment.round_down`, `library.fp_environment.round_toward_zero`, **`library.metamorphic.orient2d`** and 4 more |
| `route.orient2d.stage-b-nan` | `orient2d` stage B: the estimate is not tested for NaN or infinity (input-domain.md, section 10) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`library.metamorphic.orient2d`**, `negative_control.metamorphic_negated`, **`fuzz.seed_corpus`** |
| `route.orient2d.exact-may-refuse` | `orient2d`: the exact route asks the integer stage with the default request, which may refuse | compiles | **survives** |  |
| `route.orient2d.outside-window.request` | `orient2d` outside the window: the integer stage is asked with the default request (exact, another route) | compiles | killed, no wrong result | `library.input_domain`, `library.filter_soundness`, `library.orient2d_forced_stages`, `negative_control.filter_soundness`, `fuzz.seed_corpus` |
| `route.orient2d.after-c.refusal-returned` | `orient2d` behind stage C: a refusal of the integer stage is returned as a sign | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`** and 12 more |
| `route.orient2d.outside-window.refusal-returned` | `orient2d` outside the window: a refusal of the integer stage is returned as a sign | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.incircle`**, `negative_control.metamorphic_negated`, **`library.filter_soundness`** and 3 more |
| `route.orient2d.exact.swapped` | `orient2d`: the exact route gets two points exchanged (PR #75) | compiles | killed, wrong results | **`library.input_domain`**, **`library.metamorphic.orient2d`**, `negative_control.metamorphic_negated`, **`fuzz.seed_corpus`** |
| `route.orient2d.after-c.swapped` | `orient2d` behind stage C: the integer stage gets two points exchanged (PR #75) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`**, `library.fp_environment.default` and 11 more |
| `route.orient2d.stage-d.swapped` | `orient2d`: stage D gets two points exchanged (PR #75) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`** and 6 more |
| `route.insphere.after-filter.swapped` | `insphere` behind the first filter: what follows gets two points exchanged (issue #89) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 16 more |
| `route.insphere.after-filter.bound-for-permanent` | `insphere` behind the first filter: the adaptive stages get the error bound in place of the permanent (issue #89) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 8 more |
| `route.insphere.guard-failed.bound-for-estimate` | `insphere`, the filter certifies and its guard fails: the recheck gets the error bound in place of the estimate, and returns it (issue #89) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`**, `library.fp_environment.default` and 4 more |

### Integer stage: carries, signs and conversion

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `limb.add-carry` | the carry of a limb addition is dropped | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators`, `integer_stage.unit` and 21 more |
| `limb.sub-borrow` | the borrow of a limb subtraction is dropped | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 23 more |
| `limb.multiply-add.carry-in` | limb multiplication: the carry coming in is not added | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 23 more |
| `limb.multiply-add.high` | limb multiplication: the top bit of the high limb is dropped | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 23 more |
| `limb.portable.add-carry` | portable limb addition: the carry of the second addition is dropped | compiles | killed, wrong results (same object code) | **`differential.library_portable`**, `delaunay.triangulators`, `integer_stage.portable`, `integer_stage.checked_portable`, **`fuzz.seed_corpus`** |
| `limb.portable.sub-borrow` | portable limb subtraction: the borrow of the second subtraction is dropped | compiles | killed, wrong results (same object code) | **`differential.library_portable`**, `delaunay.triangulators`, `integer_stage.portable`, `integer_stage.checked_portable`, **`fuzz.seed_corpus`** |
| `limb.portable.multiply` | portable 64x64 multiplication: the carry out of the middle sum is dropped | compiles | killed, wrong results (same object code) | **`differential.library_portable`**, `delaunay.triangulators`, `integer_stage.portable`, `integer_stage.checked_portable`, **`fuzz.seed_corpus`** |
| `limb.portable.multiply-add` | portable limb multiplication: the carry of the first addend is dropped | compiles | killed, wrong results (same object code) | **`differential.library_portable`**, `delaunay.triangulators`, `integer_stage.portable`, `integer_stage.checked_portable`, **`fuzz.seed_corpus`** |
| `limb.portable.bit-length` | portable bit count: the search starts at 16 bits in place of 32 | compiles | killed, wrong results (same object code) | **`differential.library_portable`**, `delaunay.triangulators`, `integer_stage.portable`, `integer_stage.checked_portable`, **`fuzz.seed_corpus`** |
| `limb.is-negative` | fast tiers: the sign is read from the lowest limb | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 26 more |
| `limb.mul.carry` | fast tiers, product: the last carry of a row is dropped | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 26 more |
| `limb.mul.sign-a` | fast tiers, product: no sign correction for the first factor | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 26 more |
| `limb.mul.sign-b` | fast tiers, product: no sign correction for the second factor | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 26 more |
| `limb.sign.low-limb` | fast tiers: the sign ignores the lowest limb (a small determinant is zero) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 23 more |
| `limb.sign.zero` | fast tiers: a zero determinant is reported as positive | compiles | killed, wrong results | `library.api`, **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 27 more |
| `limb.coordinate.not-negated` | fast tiers: a negative coordinate is not negated | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 26 more |
| `limb.coordinate.high-part` | fast tiers: the part of a coordinate that crosses a limb is shifted one bit too far | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 21 more |
| `limb.scale.sign` | scaling: every coordinate is taken as positive | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 26 more |
| `limb.scale.implicit-bit` | scaling: a subnormal coordinate gets the implicit leading bit | compiles | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 23 more |
| `limb.scale.subnormal-exponent` | scaling: the exponent of a subnormal coordinate is one too low | compiles | killed, wrong results | **`library.input_domain`**, `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable`, **`library.metamorphic.orient2d`** and 7 more |
| `limb.scale.width` | scaling: the width is one bit too small | compiles | killed, wrong results | `library.stages`, `library.input_domain`, `differential.library`, `differential.library_hooked`, `differential.library_portable`, `integer_stage.unit` and 7 more |
| `wide.mul.sign-a` | wide tier, product: no sign correction for the first factor (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.mul.sign-b` | wide tier, product: no sign correction for the second factor (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.mul.carry` | wide tier, product: the last carry of a row is dropped (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 20 more |
| `wide.mul.limb-count` | wide tier: a product reports one limb fewer than it has (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 20 more |
| `wide.add.top-carry` | wide tier: the carry into the highest limb of a sum is dropped (PR #77) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 18 more |
| `wide.sub.top-borrow` | wide tier: the borrow from the highest limb of a difference is dropped (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.add.subtracts` | wide tier: `add()` describes a difference (PR #92) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 19 more |
| `wide.sub.adds` | wide tier: `sub()` describes a sum (PR #92) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.evaluate.ignores-subtract` | wide tier: `evaluate()` adds whatever the operation says (PR #92) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.sum.into-operand` | wide tier: a sum or a difference is computed in the storage of its first operand (the result aliases an operand) and copied from there | compiles | killed, no wrong result | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` |
| `wide.mul.reads-result` | wide tier: a product reads its first factor from the storage of the result (the result aliases an operand) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.sign.low-limbs` | wide tier: the sign looks at the highest limb only (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `wide.coordinate.high-part` | wide tier: the part of a coordinate that crosses a limb lands one limb too high (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 20 more |
| `wide.coordinate.not-negated` | wide tier: a negative coordinate is not negated (PR #77) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 21 more |
| `det.orient2d.sign` | integer `orient2d`: the two products exchanged (opposite sign) | compiles | killed, wrong results | **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `integer_stage.unit` and 18 more |
| `det.minor2.sum` | integer stage: a 2x2 minor adds its two products | compiles | killed, wrong results | `library.api`, **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 27 more |
| `det.orient3d.term` | integer `orient3d`: the third term is subtracted | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 21 more |
| `det.incircle.term` | integer `incircle`: the third term is subtracted | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 19 more |
| `det.insphere.minor3-sign` | integer `insphere`: one term of the 3x3 minor `cda` has the opposite sign | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 20 more |
| `det.minor3.ignores-subtract` | integer `insphere`: every 3x3 minor adds its second term (PR #92) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 20 more |
| `det.lift3` | integer `insphere`: the lifted coordinate is x² - y² + z² | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, `delaunay.triangulators` and 19 more |

### Integer stage: copies of a wide-tier integer, labels and statistics

A wide-tier integer (`Var`) uses the first `n` limbs of its storage, and the rest is never written: nothing may read it, a copy included. The checked build labels every intermediate with its kind and records the largest value of each kind per tier. The shipped library copies no `Var` and has no labels, so most of these mutants leave its object code as it is.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `var.copy.all-storage` | a copy of a `Var` copies all of its storage, the limbs that were never written included (PR #92) | compiles | **survives** (same object code) |  |
| `var.copy.defaulted` | the copy constructor of `Var` is the compiler's: a copy of the whole struct (PR #92) | compiles | **survives** (same object code) |  |
| `var.copy.one-limb-short` | a copy of a `Var` leaves out its highest limb (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` |
| `var.copy.n-minus-1` | a copy of a `Var` has one limb fewer than the original (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.unit`, `integer_stage.portable`, `integer_stage.checked`, `integer_stage.checked_portable` |
| `var.operand.copied` | the description of a sum or a difference holds a copy of its second operand in place of a reference (correct, and a copy more) | compiles | **survives** |  |
| `label.wide.limbs` | checked build: the wide tier labels its values with the 33 limbs of its storage in place of the limbs in use (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |
| `label.wide.sums-not-checked` | checked build: the sums and differences of the wide tier are not checked (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |
| `label.wide.products-not-checked` | checked build: the products of the wide tier are not checked (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |
| `label.lift3-as-lift2` | checked build: the sum of three squares is labelled as a sum of two (`LIFT2`) (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |
| `check.wide.overflow-inverted` | checked build: the overflow check of the wide tier applies the rule of a sum to a difference and the rule of a difference to a sum (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |
| `stats.wide.fast-index` | checked build: a run of the wide tier with five or fewer limbs is recorded as a run of the fast tier with that many (issue #66, PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |
| `stats.fast.not-recorded` | checked build: the fast tiers record no statistics (PR #92) | compiles | killed, no wrong result (same object code) | `integer_stage.checked`, `integer_stage.checked_portable` |

### orient2d behind its first test

Stages B, Bx, C and D of `orient2d` and the error-free transformations they are made of.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `o2d.estimate-order` | stage B: the estimate is summed from the largest component down, `((B3 + B2) + B1) + B0` (PR #75) | compiles | killed, no wrong result | `library.orient2d_stage_b_estimate` |
| `o2d.pair.b-not-swapped` | stage B on pairs: the lanes of `b` are not exchanged (PR #75) | compiles | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 14 more |
| `o2d.pair.split` | stage B on pairs: the low part of a split has the opposite sign (PR #75) | compiles | killed, wrong results | `library.stages`, **`library.orient2d_first_test`**, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 13 more |
| `o2d.pair.tail-operand` | stages Bx and C on pairs: the tail of `bc` is computed with the wrong operand (PR #75) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 12 more |
| `o2d.pair.correction` | stage C on pairs: the two tails of the correction are exchanged (PR #75) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 10 more |
| `o2d.pair.tail-lanes` | stage Bx on pairs: the two lanes of the tail of `ac` are exchanged (PR #75) | compiles | **survives** (same object code) |  |
| `o2d.stage-c.sign` | stage C: the correction of the right product is added | compiles | killed, wrong results | `library.api`, `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 12 more |
| `o2d.scalar-only` | stage C, scalar code only (compilers without the two-lane vector type): a wrong sign in the correction (PR #75) | compiles | killed, wrong results (same object code) | **`differential.library_portable`**, **`fuzz.seed_corpus`** |
| `o2d.stage-d.tail` | stage D: one difference tail is not recomputed (taken as zero) (PR #75) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`** and 6 more |
| `o2d.stage-d.coordinate` | stage D: one difference uses the wrong coordinate (PR #75) | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`** and 6 more |
| `o2d.stage-d.no-tail-products` | stage D: the sign is taken before the products of two tails are added | compiles | killed, wrong results | **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`**, **`library.lto_fast_math_caller`** and 5 more |
| `kernel.two-product` | `Two_Product_Tail`: one term of the error has the opposite sign | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 12 more |
| `kernel.two-diff-tail` | `Two_Diff_Tail`: the roundoff of `b` has the opposite sign | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, **`differential.library_portable`** and 13 more |
| `kernel.fast-two-sum` | `Fast_Two_Sum_Tail`: the tail has the opposite sign | compiles | killed, wrong results | `library.expansions`, `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`** and 11 more |

### The first filter of insphere on pairs

The two-lane form of the first filter of `insphere` in `src/predicates.cpp`, its scalar twin, the choice between the two, and the statement that orders the operations. (What the filter hands on to is under Routing.)

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `forms.insphere.estimate-lanes` | `insphere` on pairs: the two lanes of the products (dlift abc, alift bcd) are exchanged where they are taken out (issue #89) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 18 more |
| `forms.insphere.z-pair` | `insphere` on pairs: the pair (bez, cez) is made of the other halves, (dez, aez) (issue #89) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 11 more |
| `forms.insphere.other-lane` | `insphere` on pairs: the second lane of (dey, aey) takes the other lane of its operand, aex (issue #89) | compiles | killed, wrong results | `library.stages`, **`library.input_domain`**, **`differential.library_expansion_only`**, **`differential.library`**, **`differential.library_hooked`**, `delaunay.triangulators` and 14 more |
| `forms.insphere.estimate-order` | `insphere` on pairs: the three terms of abc and of bcd are added in another order (issue #89) | compiles | killed, no wrong result | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `library.lto_fast_math_caller` and 4 more |
| `forms.insphere.scalar-order` | `insphere`, scalar form: the three terms of abc are added in another order, so that the two forms differ (issue #89) | compiles | killed, no wrong result (same object code) | `differential.library_portable`, `library.first_filter_forms` |
| `forms.insphere.bound-pair` | `insphere` on pairs: a pair of the permanent is made of the other halves, (cd, da) in place of (ab, bc); the estimate is untouched (issue #89) | compiles | killed, wrong results | `library.stages`, `library.input_domain`, `differential.library_expansion_only`, `differential.library`, `differential.library_hooked`, `library.lto_fast_math_caller` and 6 more |
| `forms.insphere.bound-order` | `insphere` on pairs: the four terms of the permanent are added in the opposite order (issue #89) | compiles | killed, no wrong result | `float_filter.soundness.insphere`, `library.first_filter_forms` |
| `forms.insphere.guard-lift` | `insphere` on pairs: the guard is given dlift twice and alift never (issue #89) | compiles | killed, wrong results | **`library.input_domain`**, `library.first_filter_forms` |
| `forms.insphere.guard-lift-b` | `insphere` on pairs: the guard is given clift twice and blift never (issue #89) | compiles | killed, wrong results | **`library.input_domain`**, `library.first_filter_forms` |
| `forms.insphere.guard-lift-c` | `insphere` on pairs: the guard is given blift twice and clift never (issue #89) | compiles | killed, wrong results | **`library.input_domain`**, `library.first_filter_forms`, `fuzz.seed_corpus` |
| `forms.insphere.guard-lift-d` | `insphere` on pairs: the guard is given alift twice and dlift never (issue #89) | compiles | killed, wrong results | **`library.input_domain`**, `library.first_filter_forms`, `fuzz.seed_corpus` |
| `forms.other-form-ignored` | the macro of the tests that selects the other form of the first filter selects the form the target has anyway (issue #89) | compiles | killed, no wrong result (same object code) | `library.first_filter_forms`, `negative_control.first_filter_forms` |
| `forms.estimate-first.dropped` | code generation, arm64: the statement that keeps the operations of the estimate in front of those of the error bound is dropped (`orient3d`, `incircle`, `insphere`) (issue #89) | compiles | **survives** (same object code) |  |

### The sign-returning functions

What a `shewchuk_<name>_sign()` makes of the value its predicate returned (`sign_of_result()` in `src/predicates.cpp`), and which predicate each of the four calls with which points. The conversion is written in three ways, one for clang, one for GCC and the chain of comparisons for every other compiler; a run of this table compiles one of them, and a mutant of another has the object code of the original. The last mutant removes the attribute that keeps the four functions from being inlined into a caller by a link-time optimizer.

| mutant | what is changed | compile time | tests | failing tests |
|---|---|---|---|---|
| `sign.nan-as-zero` | clang's form: the selection of `SHEWCHUK_SIGN_NOT_FINITE` dropped, a NaN gives 0 (issue #107) | compiles | killed, no wrong result | `library.api`, `library.api_c`, `library.input_domain`, `library.lto_fast_math_caller`, `library.metamorphic.orient2d`, `library.metamorphic.orient3d` and 5 more |
| `sign.not-finite-inverted` | clang's form: a positive value gives `SHEWCHUK_SIGN_NOT_FINITE` and a NaN gives +1 (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.arms-exchanged` | clang's form: the two arms of the selection exchanged (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.split.strict` | clang's form: `value < 0.0` in place of `value <= 0.0` in the selection, a zero gives `SHEWCHUK_SIGN_NOT_FINITE` (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.split.direction` | clang's form: `value >= 0.0` in place of `value <= 0.0` in the selection, a positive value gives 0 and a negative one `SHEWCHUK_SIGN_NOT_FINITE` (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.zero-is-negative` | clang's form: `value <= 0.0` in place of `value < 0.0`, a zero gives -1 (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.negative.sign-bit` | clang's form: the sign bit in place of `value < 0.0`, -0.0 gives -1 (issue #107) | compiles | killed, wrong results | **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`**, **`library.metamorphic.incircle`**, `negative_control.metamorphic_negated` and 2 more |
| `sign.negative.dropped` | clang's form: a negative value gives 0 (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.opposite` | clang's form: +1 for a negative value and -1 for a positive one (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 5 more |
| `sign.gcc.nan-as-zero` | GCC's form: the selection of `SHEWCHUK_SIGN_NOT_FINITE` dropped, a NaN gives 0 (issue #107) | compiles | **survives** (same object code) |  |
| `sign.gcc.zero-is-negative` | GCC's form: `value <= 0.0` in place of `value < 0.0`, a zero gives -1 (issue #107) | compiles | **survives** (same object code) |  |
| `sign.gcc.opposite` | GCC's form: the two comparisons with zero exchanged, every nonzero value gets the opposite sign (issue #107) | compiles | **survives** (same object code) |  |
| `sign.orient2d.swapped` | `shewchuk_orient2d_sign()` hands its predicate two points exchanged (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, `negative_control.metamorphic_negated` and 2 more |
| `sign.orient3d.calls-incircle` | `shewchuk_orient3d_sign()` calls `incircle`, which takes the same arguments (issue #107) | compiles | killed, wrong results | `library.api`, `library.api_c`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.orient2d`**, **`library.metamorphic.orient3d`** and 3 more |
| `sign.insphere.comparison` | `shewchuk_insphere_sign()` returns the comparison `value > 0` in place of the sign: 1 or 0 (issue #107) | compiles | killed, wrong results | `library.api`, **`library.input_domain`**, **`library.lto_fast_math_caller`**, **`library.metamorphic.incircle`**, **`library.metamorphic.insphere`**, `negative_control.metamorphic_negated` and 2 more |
| `sign.inlinable` | the four sign-returning functions may be inlined into a caller (`SHEWCHUK_NOINLINE` dropped) (issue #107) | compiles | killed, no wrong result (same object code) | `library.lto_fast_math_caller` |

### Mutants the tests do not kill

**Stopped by a `static_assert` only** (4):

- `capacity.orient3d.fin1`: `orient3d` stage B: the array of its expansion has 23 components in place of 24. Stopped at compile time: a `static_assert` in `orient3dadapt()` states the capacity of the array as the sum of the capacities of the two expansions that stage B adds into it (16 + 8 components). With the assertions disabled no test of the quick tier fails, and none can: the array is written past its end only by an expansion of 24 components, and the longest that stage B writes on the 920,000 cases of the quick corpus, in the build without the integer stage in front, where stage B sees every case the first filter leaves open, has 15. The capacity rests on the lemma about lengths in docs/proofs/input-domain.md, section 5, and on the assertion; a write past the array would be a stack-buffer overflow in the builds with AddressSanitizer, which this table does not run.
- `capacity.incircle.fin1`: `incircle` stage B: the array of its expansion has 95 components in place of 96. Stopped at compile time: a `static_assert` in `incircleadapt()` states the capacity of the array as the sum of the capacities of the two expansions that stage B adds into it (64 + 32 components). With the assertions disabled no test of the quick tier fails, and none can: the array is written past its end only by an expansion of 96 components, and the longest that stage B writes on the 920,000 cases of the quick corpus, in the build without the integer stage in front, where stage B sees every case the first filter leaves open, has 39. The capacity rests on the lemma about lengths in docs/proofs/input-domain.md, section 5, and on the assertion; a write past the array would be a stack-buffer overflow in the builds with AddressSanitizer, which this table does not run.
- `guard.absorb-55`: derivation: 2^55 in place of 2^56 per addition after an unclean value (Lemma S). A constant of the derivation, used at compile time only (Lemma S; [proofs/input-domain.md](proofs/input-domain.md), section 2): the object code is the same, so there is nothing for a test to see. The assertions compare the floors with what the derivation gives; that 2^56 is the right factor is a matter of the proof.
- `guard.tiny-product`: derivation: a product is called clean above 2^-1023 in place of 2^-1022 (Lemma P). As `guard.absorb-55`: the threshold of Lemma P, used at compile time only. The object code is the same.

**Stopped by nothing** (10):

- `handoff.orient3d.not-finite-unchecked`: `orient3d` behind stage C: the answer `not_finite` of the integer stage is not tested for, and would be returned as a value. Equivalent for the shipped library, by an argument: `orient3d_wide_tier()` is called only behind a first call of the integer stage that refused, and a refusal says that every coordinate is finite, so the second call on the same coordinates cannot answer `not_finite`. The build without the integer stage in front of the stages of 1996 does reach the test, with a coordinate that is not finite, and no test of the quick tier gives that build such a coordinate.
- `route.orient2d.exact-may-refuse`: `orient2d`: the exact route asks the integer stage with the default request, which may refuse. Equivalent, by an argument and not by construction. `orient2d_exact()` is reached only when the estimate of stage B is not finite, which needs a `Split` that overflowed, hence a coordinate difference of about 2^996 or more (Theorem 2, proof of part 2 (b)). Such an input is outside the floating-point domain, where the integer stage refuses under no request. The request `always_exact` makes the route independent of that argument; no test can tell the two apart.
- `o2d.pair.tail-lanes`: stage Bx on pairs: the two lanes of the tail of `ac` are exchanged. Equivalent by construction: the four tails are read separately only in the test that all four are zero. Clang produces the same object code; GCC does not, and the tests still cannot tell the two apart.
- `var.copy.all-storage`: a copy of a `Var` copies all of its storage, the limbs that were never written included. Not a wrong result: the copy has the same `n` and the same limbs below `n`, so every value computed from it is the same. What is wrong is the read of limbs that were never written, which is undefined behaviour in C++20 (issue #66, item 2; [proofs/integer-stage.md](proofs/integer-stage.md), section 8), and a Release build has nothing that sees such a read. `test_unused_limbs_are_not_read()` of `integer_stage.unit` poisons those limbs in a build with AddressSanitizer, and there this mutant aborts the test with `use-after-poison` (run by hand with Apple clang 21; CI has such a build, the leg `linux clang asan+ubsan`). The table is that of a Release build without a sanitizer. The shipped library copies no `Var`, so its object code is the unmutated one.
- `var.copy.defaulted`: the copy constructor of `Var` is the compiler's: a copy of the whole struct. As `var.copy.all-storage`: the compiler's copy of the struct reads every limb, written or not. In the build with AddressSanitizer `integer_stage.unit` aborts in the `memcpy` of that copy (run by hand); the Release build of the table cannot see it, and the object code of the library is the unmutated one.
- `var.operand.copied`: the description of a sum or a difference holds a copy of its second operand in place of a reference (correct, and a copy more). Not a wrong library: the copy constructor copies `n` and the limbs below `n`, which is well defined, and the sum or difference is computed from the copy. The mutant costs one copy of `n` limbs for every sum and difference of the wide tier, and nothing else. That the wide tier copies no `Var` is a statement about time and stack. Pull request #92 showed it with the object code and with a counter put into the copy constructor by hand; no test counts copies, so none can fail.
- `forms.estimate-first.dropped`: code generation, arm64: the statement that keeps the operations of the estimate in front of those of the error bound is dropped (`orient3d`, `incircle`, `insphere`). An equivalent mutant: the statement is an empty assembler statement, which emits no instruction and changes no value; it only keeps a compiler from moving operations of the error bound in front of operations of the estimate, and only a build for arm64 has it at all (the object code of any other build is the same without it). What it is for is a measurement, not a test ([benchmarking.md](benchmarking.md#from-arguments-to-result)).
- `sign.gcc.nan-as-zero`: GCC's form: the selection of `SHEWCHUK_SIGN_NOT_FINITE` dropped, a NaN gives 0. GCC's form of the conversion, which clang does not compile: in the run of this table the object code is the unmutated one and no test can tell the mutant from the original. A run with GCC (GCC 15.2 on Linux x86-64, the workflow's `compiler` input, [run 47064686578](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47064686578), commit `96a412b7014c`) killed it: `library.api`, `library.api_c`, `library.input_domain`, the four `library.metamorphic.*`, `library.sign_of_result` and `fuzz.seed_corpus` failed.
- `sign.gcc.zero-is-negative`: GCC's form: `value <= 0.0` in place of `value < 0.0`, a zero gives -1. GCC's form of the conversion, which clang does not compile: in the run of this table the object code is the unmutated one and no test can tell the mutant from the original. A run with GCC (GCC 15.2 on Linux x86-64, the workflow's `compiler` input, [run 47064686578](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47064686578), commit `96a412b7014c`) killed it: `library.api`, `library.api_c`, `library.input_domain`, the four `library.metamorphic.*`, `library.sign_of_result` and `fuzz.seed_corpus` failed.
- `sign.gcc.opposite`: GCC's form: the two comparisons with zero exchanged, every nonzero value gets the opposite sign. GCC's form of the conversion, which clang does not compile: in the run of this table the object code is the unmutated one and no test can tell the mutant from the original. A run with GCC (GCC 15.2 on Linux x86-64, the workflow's `compiler` input, [run 47064686578](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47064686578), commit `96a412b7014c`) killed it: `library.api`, `library.api_c`, `library.input_domain`, the four `library.metamorphic.*`, `library.sign_of_result` and `fuzz.seed_corpus` failed.

### Mutants a single test kills

Each of these is killed by one test only, the one named.

- `library.constants`: `const.splitter`
- `differential.library_expansion_only`: `bound.incircle.C.half`
- `integer_stage.widths`: `bits.insphere-det`
- `library.lto_fast_math_caller`: `sign.inlinable`
- `library.filter_soundness`: `cmp.orient2d.A.strict`
- `library.orient2d_forced_stages`: `bound.orient2d.C.no-result-term`
- `library.orient2d_stage_b_estimate`: `o2d.estimate-order`
- `library.filter_guard`: `guard.orient3d.floor+100`, `guard.limit.one-binade`, `guard.limit.squares.one-binade`, `guard.third`
<!-- mutation-table:end -->

## What the run shows

This section is about the run above and has to be read again when the table
is regenerated.

- **What this run is.** The list of the run before it
  ([run 47729552447](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47729552447),
  245 mutants, 113 tests) with one mutant more, on tests that the review of
  the pull request of issue #81 changed. The mutant is
  `handoff.insphere.six-limbs`: a tier compiled for six limbs per
  coordinate difference where `insphere` asks the wide tier behind its
  stage C. Six limbs hold 381 bits, the corpus has no wider call of that
  kind, and the floating-point domain of `insphere` admits 384; the proof,
  the tests and a comment in the source had said that six limbs were all
  that could arrive there. With the tests of the run before, every test of
  the quick tier that this page counts passed on that mutant (the review
  found that; on the development machine, with Apple clang, the one test
  that failed for what the mutant is was `library.budgets`, on the size of
  the code). The tests that changed: `library.input_domain` has the sliver
  families of `insphere` once more with the exponent bands at the edge of
  its domain, where the last three widths, 382 to 384 bits, take a seventh
  limb, and it compares the sign of the 1996 code with the oracle's on
  every case of its sliver family; the fuzz target has the route "wide tier
  inside the domain, seven limbs" for `insphere` and two seeds for it, and
  its property requires that the route of a call is one the route table
  has. 246 mutants, 113 tests.
  The new mutant is killed by a wrong result, by two tests and no other:
  `library.input_domain`, where it returns wrong signs on cases of 383 and
  384 bits of the new family (294 in the quick tier, none of them at 382
  bits; counted on the development machine), and `fuzz.seed_corpus`, on the
  two new seeds, which were chosen among such cases. For each of the 245
  the record is that of the run before: the compile-time record, the
  verdict, the tests that fail, their order and their marks. So the tests
  kill 232 mutants where they killed 231, 149 of them by a wrong result
  where it was 148, and fourteen are not killed, as before.
- **The run before this one** was the list of the run before it
  ([run 47266867678](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47266867678),
  228 mutants, 107 tests) with the seventeen mutants of the group "Behind
  stage C" next to it, on a library that no longer has the stage D of 1996
  of `orient3d`, `incircle` and `insphere` (issue #81: the wide tier of the
  integer stage stands in its place): 245 mutants, and 113 tests, the six
  more being tests that other pull requests added in between. No mutant of
  the list was in the code that went, so none left it.
  For 224 of the 228 the compile-time record and the verdict are those of
  the run before. Four changed, none in whether it is killed:
  - `domain.max-exponent-210` and `domain.max-exponent-260` (a
    floating-point domain that admits exponents up to 210 and up to 260) are
    stopped by the `static_assert` and killed by the route checks as before,
    and **no test sees a wrong result of them any more**.
    `library.filter_soundness` and two metamorphic tests did: inside such a
    domain the stages of 1996 overflow, and stage D returned what its
    expansions had become. Stages B and C certify nothing on an estimate
    that is a NaN, the call goes on to the wide tier, and the wide tier is
    exact whatever the exponents are. That is a property of the inputs of
    these tests and no proof for such a domain: an estimate that overflowed
    to an infinity would still be certified.
  - `route.requests-ignored` (the integer stage treats every request as the
    default one) and `tier.5.dropped` (no tier 5, so that widths of 254 to
    317 bits are refused inside the floating-point domain) were killed
    without a wrong result and are killed with one now. Behind stage C the
    library asks with a request that must not be refused; with either
    mutant the refusal comes back and is returned as a value.

  More tests fail for mutants that were killed already.
  `differential.library_expansion_only` fails for 45 more: the build
  without the integer stage in front of the stages of 1996 has the integer
  stage behind stage C now, so the mutants of its tiers and of its limb
  arithmetic show there, as wrong signs. The corpus tests of the shipped
  library (`differential.library` and its two siblings,
  `library.lto_fast_math_caller`) fail for 15 more, 14 of them mutants of
  the wide tier, which the corpus did not reach before and reaches now
  behind stage C; and `library.input_domain` for 15 more, by its family of
  slivers, which compares stages B, Bx and C with the 1996 code up to the
  widest width of each floating-point domain.

  Of the seventeen new mutants, eleven are killed by a wrong result: the
  handoff dropped, two points exchanged, or a request that is refused, for
  each of the three predicates; and, for two of them, a wide tier that is
  wrong only for coordinates below 2^-200 or 2^-150, which is below every
  coordinate of the corpus. Those two are seen by `library.input_domain`,
  by the metamorphic tests and by `library.filter_soundness`, and by no
  test of the corpus and no seed of the fuzz target. Three are killed
  without a wrong result (stages B, Bx and C skipped: the wide tier is
  exact, and the stage and the value of such a call are not the 1996
  code's). Two are stopped by a `static_assert` and by no test (an array of
  stage B one component too small: no input of the tier fills it). One
  survives: the test for an answer of the integer stage that cannot come.
- **The run two before this one** was the list and the tests of the run
  before it
  ([run 47205788599](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47205788599),
  228 mutants, 107 tests) with one test changed, after the second review of
  pull request #114: the caller of `library.lto_fast_math_caller` now also
  asks, in the file that is compiled with `-O3 -ffast-math`, whether the
  int that a sign-returning function returned is
  `SHEWCHUK_SIGN_NOT_FINITE`, and the test requires its answer. For 227 of
  the 228 mutants the record is that of the run before: the compile-time
  record, the verdict, the tests that fail, their order and their marks.
  The one that changed is `sign.inlinable`, the attribute that keeps the
  four sign-returning functions out of a caller. It survived, and is killed
  now, by that test alone and without a wrong result in the sense of this
  page (the remark about the sign-returning functions, below). So the
  tests kill 217 mutants where they killed 216, 137 of them by a wrong
  result as before, and eleven are not killed where twelve were. A run of
  that one mutant, made when the test had been changed and before this run
  ([run 47264505790](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47264505790)),
  had given the same record for it.
- **The run before that** was the list of the run before it
  ([run 47158939256](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47158939256),
  212 mutants, 104 tests) with the sixteen mutants of the sign-returning
  functions (issue #107) next to it: 228 mutants and 107 tests, the three
  new tests being the test of the conversion that those functions apply
  (`library.sign_of_result`), its negative control and the test of where
  clang puts the four functions (`library.sign_entry_alignment`). For each
  of the 212 the compile-time record and the verdict were the same, and the
  tests that had failed failed again, in the same order and with the same
  marks, but for one thing: `library.lto_fast_math_caller`, which since
  then also asks the sign-returning functions about coordinates that are
  not finite, failed for two more (`guard.orient2d.window-not-in-test`,
  `route.not-finite`). Of the tests that were new, `library.sign_of_result`
  failed for 33 of the 212, on its comparison of the four functions with
  the conversion of the value that their predicate returns (26 of them are
  mutants of the limb arithmetic); the other two failed for none. The
  harness read two lines more as a wrong result than it had for the run
  before, the count of ints of the sign-returning form that are not the
  exact sign in `library.input_domain` and in
  `library.lto_fast_math_caller`; for the 212 that added no mark, because
  the same tests already said so of the values. Of the sixteen, twelve
  were killed, eleven of them by a wrong result, and four had the
  unmutated object code; the twelve mutants that no test killed were the
  eight of the run before it and those four. The two lists were run apart
  before they were joined: the sixteen with the 196 of the list before
  both
  ([run 47163918849](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47163918849),
  on the branch of pull request #114, 105 tests) and the 212 in the run
  of the next remark. For each of the sixteen that run had the record of
  the first, and for the 196 the record of the second.
- **The run before that one** was the list of the run before it
  ([run 47098745686](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47098745686),
  196 mutants, 102 tests) with the sixteen mutants of the first filter of
  `insphere` on pairs (issue #89) next to it: 212 mutants and 104 tests, the
  two new tests being the comparison of the two forms of that filter and
  its negative control. For each of the 196 the compile-time record was the
  same, and the tests that had failed failed again, in the same order and
  with the same marks, but for two things that come with that issue.
  `library.first_filter_forms`, which also requires of each of its builds
  that a call the first filter decided is one whose recorded estimate and
  bound certify, fails for nine of them besides (`cmp.filter.always`,
  `.nonstrict` and `.not-finite`, `domain.always-inside`,
  `guard.insphere.floor-1022`, `guard.removed.squares`,
  `guard.orient2d.adapt-outside-window`, `guard.orient2d.window-not-in-test`,
  `route.not-finite`). And `library.input_domain` has a family more, in
  which one of the points `a` to `d` of `insphere` is far from the other
  four ([testing.md](testing.md#the-whole-finite-range)); it sees wrong
  signs of two mutants of the guard. One is the missing test of the lifted
  coordinates (`guard.no-lift-test`), of which the quick tier had shown a
  wrong result in a metamorphic test only. The other is the exponent of D
  not divided by three (`guard.insphere.no-third`), and that is the one
  verdict that changed: killed without a wrong result before, with one
  since. Of the sixteen, fifteen are killed, eleven of them by a wrong
  result, and one is equivalent; the eight mutants that no test killed in
  that run were the seven of the run before it and that one. The remarks
  below were written for the run of the 196 mutants and are changed where
  a later run contradicts them; where they say "the table before this
  one", they mean the table of 184 mutants that the run of the 196
  replaced.
- **The two-lane first filter of `insphere`.** Of its thirteen mutants one
  is equivalent (a statement that orders instructions and changes no value)
  and twelve are killed. A wrong lane in the estimate returns wrong signs
  and fails 17 to 24 tests. Another order of the same sum changes last
  places only: in the estimate it fails the value hashes; in the scalar
  form, which this build does not ship, it fails
  `differential.library_portable` and `library.first_filter_forms`; in the
  bound it fails `library.first_filter_forms` and the soundness test of the
  binary32 experiment, which compares its own bound with the library's. A
  pair of the bound that is made of the wrong halves fails eleven tests,
  one of them, `library.metamorphic.incircle`, with a violated relation
  between results.
  A lifted coordinate that the guard does not get, any of the four, returns
  wrong signs in `library.input_domain`: in its family with one point far
  away, on 105 to 111 of the 8,000 cases, all of them cases in which the
  point whose coordinate is missing is the far one (counted on the
  development machine, [testing.md](testing.md#the-whole-finite-range)).
  That family was added for these mutants, after a review of the pull
  request: before it, the one mutant of the kind that the list had was seen
  by `library.first_filter_forms` alone, as another route on 59 of its
  458,783 `insphere` calls, and by no test of signs. That test fails on all
  four, and `fuzz.seed_corpus` on two of them. `library.filter_guard`, which
  calls the guard directly, cannot see them: the guard is right, and is
  handed the wrong values. A macro that gives the tests the same form twice
  is seen by `library.first_filter_forms` and its negative control. The
  three mutants of what the filter hands on to (two points exchanged, the
  error bound in place of the permanent or of the estimate) return wrong
  signs and fail 10 to 22 tests.
- **The sign-returning functions: every mutant of the form that the run
  compiles is killed, eleven of the thirteen by a wrong result.** Twelve
  are the nine mutants of clang's form of `sign_of_result()` and the three
  of the four functions (points exchanged, another predicate, a comparison
  in place of the sign), each killed by 8 to 11 tests; the thirteenth is
  the attribute (below).
  `library.sign_of_result`, which hands the conversion every class of
  double and compares the four functions with it on fixed calls, fails for
  all twelve. Eleven return an int that is not the exact sign for finite
  coordinates, and `library.input_domain` and `library.lto_fast_math_caller`
  say so in lines that the harness reads since the second table of pull
  request #114 (its first called these eleven "no wrong result"); the
  metamorphic tests and the seeds of the fuzz target say it too. The
  twelfth, `sign.nan-as-zero`, is right for every finite coordinate and
  wrong for a NaN: eleven tests fail for it, none with a wrong result in
  the sense of this page. The three mutants of GCC's form survive with the
  unmutated object code, because clang does not compile that form; a run
  of those three with GCC killed them (their notes). `sign.inlinable`
  has the unmutated object code as well, and one test kills it,
  `library.lto_fast_math_caller`. It removes the attribute that keeps the
  four functions from being inlined into a caller by a link-time
  optimizer. The shipped library is not link-time optimized; the copy of
  the library in that test is, and with the compiler of this table the
  test's caller, which is compiled with `-O3 -ffast-math`, then says for
  42,813 of the 57,500 calls with a NaN or infinite coordinate that the
  int is not `SHEWCHUK_SIGN_NOT_FINITE`. Apple clang 21 gives the same
  count, and there the object code was read: three of the four functions
  are inlined into the caller, and the caller's comparison is decided at
  compile time
  ([exactness.md](exactness.md#callers-flags-and-link-time-optimization)).
  Every int that the functions return is right, so the
  harness marks no wrong result. In the table before this one the mutant
  survived, and the page called the attribute a precaution: the caller
  only handed the int on then, and no test asked what a caller asks. Its
  note in `tools/mutants.json`, which this page prints only for a mutant
  that survives, says which compilers do this, and that a run with one
  that does not (LLVM 22) has the mutant survive without that
  being a reason to drop the attribute. (GCC 16 was named there as
  another such compiler, and it is not: without the attribute it answers
  wrong through a caller of another shape, which the test did not have
  when this table was made. The test has it since; the last remark of
  this section says what that means for the table.) No run of the table
  compiles the
  third form, the
  chain of comparisons that every other compiler gets: it has no mutant
  here, and what tests it is `library.sign_of_result` on the Windows legs
  of the CI.
- **A gross error shows as a wrong sign.** All but one of the mutants of the
  limb arithmetic, the conversion and the integer determinants return wrong
  signs (the one: `wide.sum.into-operand`, below), and so do an error bound
  that is 1024 times too small, a filter that certifies everything, a guard
  that is removed or reads the wrong coordinates, a tier that computes with
  one limb too few, and a floating-point domain that is much too large. For
  a first filter, 1/1024 of the bound is 491 to 33,367 wrong signs on the
  920,000 cases of the corpus, depending on the predicate. For one of the six
  filters behind the first filters of `orient3d`, `incircle` and `insphere`
  it is 143 to 2,334 in the shipped library, which reaches those stages only
  with the calls its integer stage declines, and 5,554 to 18,200 in the
  build without the integer stage. Two mutants that the tables before this
  one had as changing a route and no sign return one: a width that is one
  bit too small (`limb.scale.width`) and a limb count of the wide tier that
  grows one bit of width too late (`wide.limbs-for-width.late`) return the
  opposite sign of `insphere` on a call of width 2046, which is a seed of the
  fuzz target and the only input of the quick tier on which they do.
- **A bound that is half as large does not, or on very few inputs.** With
  the error bound of its first test or of stage B halved, `orient2d` returns
  one wrong sign on its 235,000 corpus cases. With the bound of the first
  filter halved, `orient3d`, `incircle` and `insphere` return none on the
  corpus. Of the six bounds behind the first filters of those three, one
  returns wrong signs when it is halved: stage B of `orient3d`, on two of
  the 225,000 corpus cases of the predicate (three in the build without the
  integer stage), both in the family `orient3d/wide_span_box_ulps`. The
  other five return none. All of these mutants are killed, because the suite
  compares every returned value and every deciding stage with the 1996
  reference's (`differential.*`, `library.stages`) and because
  `library.constants` restates the constants; half the bound of stage C of
  `incircle` is killed by one test, the comparison of values in
  `differential.library_expansion_only`. A `splitter` of 2^27 is seen by
  `library.constants` alone. So the sign tests on the corpus pin the bounds
  to their 1996 values; they do not show that those values are large enough.
  That is the finding of issue #11.
- **The filters that have a record are now held to their bounds, by inputs
  made for it; the six that have none are not.** `library.filter_soundness`
  compares the error of every recorded filter evaluation with what its
  bound allows, and since pull request #100 it does so on inputs that were
  constructed to need 0.81 to more than 0.9999999 of each bound
  (`tests/filter_extremes.h`), and on one input per comparison on which the
  estimate equals the bound. It fails for every halved bound of a recorded
  filter (the first filters of the four predicates, stages B and C of
  `orient2d`) and for `incircle`'s 10 changed to 6, and so does the seed
  corpus of the fuzz target, whose seeds need 0.54 to 0.999 of those bounds;
  the tables before this one had it fail for two of them. Among the
  constructed inputs are estimates with the wrong sign that come as close to
  the bound as a search found: 0.71 of it for `orient3d`, 0.60 for
  `incircle`, 0.43 for `insphere`. So with half the bound of its first
  filter `orient3d` and `incircle` now return a wrong sign on one input
  each, which that test counts, and `insphere` still returns none.
  `ccwerrboundA` one unit in the last place too small is seen by
  `library.constants`, by `library.orient2d_stage_b_estimate`, which
  compares the values of a build of the library with the 1996 code's, and
  now by the tie: the input on which the estimate equalled the bound is
  then no tie. Stages B and C of `orient3d`,
  `incircle` and `insphere` have no record, so for their six bounds there
  is nothing but the signs, the stages and the values: a halved bound is
  noticed as a change against the 1996 code, and what an input that needs
  more of those bounds than the corpus does would show is not known (issue
  #11; issue #81 proposes to retire those stages).
- **The thresholds of the guard are held by the proof, and the code that
  applies them by one test.** A floor 100 to 339 binary orders of magnitude
  too low returns no wrong sign; the assertion that the floor is the derived
  one stops it, and behind the assertion a count of calls per route notices
  for `orient3d` and `incircle`, and the seeds of the fuzz target for all
  three: with the floor of `insphere` 100 orders too low, where no count
  moves far enough, one route of the corpus has no seed any more (the wide
  tier with 6 limbs), and no seed that the guard stopped ends in a fast tier
  outside the floating-point domain, which the corpus also requires. The
  arithmetic that turns the error bound into the limit for the coordinates
  at run time (`holds()`, `holds_for_squares()`,
  `difference_bound_exponent()`) is evaluated by no `static_assert`. Six
  mutants of it loosen the guard. One returns wrong signs and was always
  killed (the coordinate test dropped, `guard.no-coordinate-test`). Of the
  other five the table before this one had none killed in the quick tier:
  the test of the lifted coordinates of `insphere` dropped, the exponent of
  D not halved (`incircle`) and not divided by three (`insphere`), and the
  limit one binade too high, for the coordinates and for the lifted ones.
  Now all five are, in two ways. Tests that call the predicates kill three.
  The missing test of the lifted coordinates violates a relation between
  results on two constructed cases of `library.metamorphic.insphere`, which
  is a wrong sign of one of two calls, and it fails three seeds of the fuzz
  target. A power of D that is too small, for `incircle` and for `insphere`,
  fails one and two seeds, and the same two errors written in the constant
  fail one seed each once the assertion that stops them is disabled. (Since
  this run two of the three also return wrong signs to the oracle: the
  missing test of the lifted coordinates and the exponent of D that is not
  divided by three, in the family of `library.input_domain` with one point
  far away.) Those
  seeds are the calls on which the fuzzer stopped when exactly these mutants
  were planted (pull request #101), and on them the first filter is trusted
  with an estimate that is beyond its error bound while its sign is still
  right: the corpus remembers a finding, and says nothing about a guard that
  is wrong in a way nobody planted. The two mutants that allow the
  coordinates one binade more than the proof does pass every test that calls
  a predicate, in the quick tier and in the deep tier, and the fuzzer did
  not find them either. What kills them, and the other three, and every
  mutant of a floor or of a power of D of the three guards, is a test of the
  guard on its own.
  `library.filter_guard` calls `holds()` and `holds_for_squares()` directly,
  for every exponent an error bound can have and for values on both sides of
  the limit, and compares what they return with step 2 of Theorem 1, stated
  on the exponents of the doubles
  ([proofs/input-domain.md](proofs/input-domain.md), section 3). With the
  limit one binade too high `holds(orient3d_guard, ...)` is true for an
  error bound of 2^-853 (1 + 2^-52) and a coordinate of 2^-1, where the
  theorem needs the coordinate below 2^-1, and `holds_for_squares()` is true
  for 2^-683 and a lifted coordinate of 2^-1. That test fails for 24
  of the 34 mutants of this group, and for four of them it is the only
  one. (The ten for which it passes are about the window of `orient2d`,
  which is applied in `src/predicates.cpp`, about the coordinates that
  `orient3d` hands to its guard, and two constants of the derivation.) It
  compares the code with the statement of the proof and restates the
  floors and the powers of D; whether that statement is enough is the
  proof's matter, and no input is known on which a guard between the two
  returns a wrong sign.
- **A guard that is stricter than the proof needs is seen by that test, and
  for `insphere` also by a count per class of case.** Such a guard returns
  exact signs; it sends calls that the first filter decides through the
  domain check, which costs time. Since pull request #92 `library.stages`
  counts those calls in the two classes of corpus case in which they occur
  at all, each against the cases of its class: at most one in 4 of the cases
  with every coordinate below 2^-100 that the reference decides in its first
  filter, and at most one in 100 of those that span more than 253 bits (136
  of 1,271 and 16 of 7,393 on the unmutated library). With the floor of the
  guard raised by 30 binary orders of magnitude the first count is 774 of
  1,271, and that limit is the only check of the test that fails; with the
  floor raised by 100 it is 1,219. With the lifted coordinates held to the
  limit of the coordinates the second count is 789 of 7,393. The second
  limit has room for a guard that is a little too strict: with floor(q / 4)
  in place of floor(q / 3) for the exponent of D, `library.stages` passes
  (30 of 7,393, counted with Apple clang on arm64 macOS), and what kills the
  mutant among the tests that call the predicates is the three that record
  what the library returns when flush-to-zero or denormals-are-zero is set
  (`library.fp_environment.*`): for the one `insphere` call they pin, the
  stricter guard sends the call to the integer stage, and the recorded
  value, a wrong sign out of the first filter, is not returned any more.
  `orient3d` and `incircle` have no such count. With the floor of `orient3d`
  raised by 100 (`guard.orient3d.floor+100`), or with a division by three
  that errs to the strict side (`guard.third`), no test that calls a
  predicate fails. `library.filter_guard` kills both, and the four stricter
  guards of `insphere` as well: it requires the guard to hold wherever the
  header says it does, which needs no count.
- **The limits of the tiers are held by an assertion and pinned by a second
  statement, the limits of the floating-point domain by the second statement
  only.** Since pull request #92 the thresholds at which the stage enters a
  fast tier are one function, `tier_accepts()`, and a `static_assert`
  (`dispatch_thresholds_are_right()`) compares it with the limits of the
  derivation for every fast tier and every width. It stops 11 mutants: a
  threshold that is one bit off in either direction, for one tier or for
  all, four or eight bits too wide, and a tier that stops early. The
  assertion is about that function and no more: the dispatch that calls it
  compiles when it asks about the width minus one or about the next tier,
  when it runs the code of another tier than the one it asked about, and
  when the line of a tier is missing (`tier.dispatch.*`,
  `tier.N.runs-tier-*`, `tier.5.dropped`). Those are held by the tests
  alone, which restate the limits (`tests/width.h`) and compare the route of
  every call with the restatement; the seeds of the fuzz target, which have
  a call for every route, now fail for each of them as well. A limit that is
  one bit or one exponent off returns no wrong sign, because the bounds of
  the proofs are upper bounds, and is killed by that comparison, also with
  the assertions disabled; four or eight bits or nine exponents off return
  wrong signs. Six of the 49 mutants that a `static_assert` stops are
  stopped by an assertion of that restatement only: `domain.always-inside`,
  the three `domain.max-exponent-*` and the two `domain.min-grid-*` fail in
  `tests/test_integer_stage.cpp`, and the library alone compiles them.
- **Of a wide-tier integer the tests see the value, and this build sees
  nothing else.** A sum with the wrong sign, a product that reads a factor
  from its own storage or reports one limb too few and a dropped borrow
  return wrong signs. A sum that is computed in the storage of its first
  operand returns none, because the determinants never use that operand
  again; the stage's own tests kill it (`integer_stage.*`), as they kill a
  copy that is one limb short, which the shipped library never makes. Two
  mutants return every value right and are wrong all the same: a copy that
  reads the limbs that were never written, in a loop over all the storage or
  as the compiler's copy of the struct, is undefined behaviour (issue #66).
  They survive, because the table is that of a Release build. In a build
  with AddressSanitizer the test that pull request #92 added for them aborts
  on both with `use-after-poison` and passes on the unmutated code
  (`test_unused_limbs_are_not_read()` of `integer_stage.unit`; run by hand
  with Apple clang 21 on arm64 macOS; CI has such a build, the leg
  `linux clang asan+ubsan`). A third survivor makes a copy that is well
  defined, of the limbs in use. Nothing in the suite counts copies: that the
  wide tier makes none was shown in that pull request by the object code and
  by its measurements, and no test holds it. The labels and the statistics
  of the checked build are held by `integer_stage.checked` and its portable
  twin, and by nothing else, because the shipped library has none of that
  code: a label of the wrong kind, a check that is left out or turned round,
  and statistics that are filed under another tier or not at all each fail
  them.
- **What survives the assertions and the quick tier** is fourteen mutants.
  Three came with issue #81 and are described under "The run before this
  one": the
  two arrays of stage B that are one component too small, which a
  `static_assert` stops, and the test for an answer that cannot come. Of
  the other eleven, three are of the sign-returning functions and are no gap of the tests
  (the remark about them above): they are of a form that the compiler of
  this run does not compile. (A twelfth survivor of the table before this
  one was a gap: the attribute that keeps the four functions out of a
  caller, which the test of the link-time-optimized caller kills since
  its caller asks for `SHEWCHUK_SIGN_NOT_FINITE` itself.) The other eight
  are the seven that are left of the twenty that the table of pull request
  #92 had, and one of the first filter of `insphere` on pairs. Two are
  stopped by a `static_assert` and by no test behind it: two constants of
  the derivation of the guard, which leave the object code as it is. Six
  are stopped by nothing: three that are equivalent (one by construction,
  one by an argument about where the code is reached from, and the
  statement that keeps the operations of a first filter's estimate in front
  of those of its bound, which emits no instruction), and the three copies
  of a wide-tier integer (above). None of them is known to change a value
  that the library returns; the notes under the table say why for each. Of
  the thirteen of those twenty that
  are killed now, three are the comparisons that differ only on an exact
  tie: for each of them pull request #100 made an input by hand on which the
  estimate equals the bound, and a stage that then does not decide fails
  `library.filter_soundness`. Six are mutants of the guard that the seeds of
  the fuzz target kill and, one of them, a metamorphic test; the test of the
  guard kills them too. Four are killed by the test of the guard alone
  (above): the two limits that are one binade too high, the floor of
  `orient3d` raised by 100, and the division by three that errs to the
  strict side.
- **Many kills hang on one test, and some on one input.** Eight tests are
  the only ones to kill a mutant, eleven mutants in all (the list under the
  table). Four of them are killed by `library.filter_guard` alone;
  `cmp.orient2d.A.strict` on one input of one test; `bound.incircle.C.half`
  by the comparison of values in one build; `sign.inlinable` by
  `library.lto_fast_math_caller` alone, and only with a compiler that
  folds the caller's comparison (above). Four mutants of the guard are
  killed by two tests, `library.filter_guard` and `fuzz.seed_corpus`, the
  second on one or two seeds or on a route without a seed. And
  `guard.no-lift-test`, which four tests kill, shows a wrong result on two
  constructed cases of the 2.8 million comparisons of one of them
  (`library.metamorphic.insphere`), fails three seeds of another, and since
  issue #89 returns wrong signs in the family of `library.input_domain`
  with one point far away.
- **The deep tier killed none of the survivors when it was run, before the
  test of the guard existed.** The eleven mutants that the quick tier did
  not kill then were run against the deep tier (`-DSHEWCHUK_DEEP_TESTS=ON`,
  122 tests;
  [run 47054741342](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47054741342),
  on commit `1d507b8`), and every one survived it: the deep tier has more
  inputs, not another kind of build, and none of its inputs realizes what
  the two guard limits allow. Three of the eleven survivors of this table
  are the mutants of GCC's form of the conversion, which leave the object
  code of this run as it is and which no tier can tell from the original.
  Of the other
  eight, seven are seven of those eleven; the eighth, the equivalent mutant
  of the first filters (issue #89), survived the deep tier of its own time
  ([run 47074385050](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47074385050),
  123 tests). The deep tier was not run again for the eight: its tests are
  those of these runs and the tests that the quick tier has got since (for
  the seven: the test of the guard, its control and three tests of the
  budgets), and the run above has those pass on the eight; the family of
  `library.input_domain` with one point far away, which is new in both
  tiers, was run on them in its quick size only. In the tables before this
  one the
  deep tier killed two mutants that the quick tier did not,
  `guard.no-lift-test` and `guard.insphere.no-third`, both with wrong signs
  of `insphere` in the larger sample of the spikes family of
  `deep.library.input_domain` (three runs, the last of them
  [run 46979429165](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/46979429165)).
  The quick tier kills both now, and they were not run in the deep tier
  again.
- **Section 10 of [proofs/input-domain.md](proofs/input-domain.md)** has a
  table of mutants that was made by hand before this harness existed. Three
  of its rows said something else than this table, the table was right each
  time, and the rows are corrected there. (a) With the floors of the three
  guards lowered by 100, section 10 had the count of rechecked calls fail
  for every predicate. It fails for `orient3d` and `incircle`; for
  `insphere` 173 calls are still rechecked where 100 are required, and what
  fails is the seed corpus and, since it exists, the test of the guard
  (`guard.insphere.floor-100`). (b) Section 10
  listed "the coordinate / lift test dropped" as one mutant that returns
  wrong results in `library.input_domain`. The half of `orient3d` and
  `incircle` does (`guard.no-coordinate-test`); the half of `insphere`
  (`guard.no-lift-test`) did not in the quick tier of that test, and did
  in its deep tier, until the test got its family with one point far away
  (issue #89): since this run it does in the quick tier, and the row of
  section 10 says so. (c) Section 10 listed the wide tier with 32 limbs under
  wrong results. `wide.32-limbs` writes past its storage, and what a mutant
  with undefined behaviour does is not a property of the mutant: in the
  tables made before pull request #92 six tests crashed and no test got as
  far as a wrong sign; in this run seven tests see wrong signs and the two
  checked tests of the stage crash.
- **The record of the run of the 196 mutants against the tables before
  it.** The table before that run
  (184 mutants, 70 tests; [run 46972052491](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/46972052491))
  was made on the branch of pull request #92, before the tests of pull
  requests #100 to #103 were on main. That run had 196 mutants, the twelve
  later error bounds being new, and 102 tests, and what follows is its
  record, which the three runs since have again for each of the 196 (the
  first three remarks above name the differences). For each of the 184, the
  tests
  of that time that fail are the same in the same order and with the same
  marks, with two exceptions. Three tests that pull request #100 extended
  (`library.filter_soundness`, `library.orient2d_forced_stages`,
  `negative_control.filter_soundness`) fail for 31 mutants for which they
  did not. And `library.filter_soundness` is in bold for 92 mutants, because
  the harness has only now learnt to read the wrong signs that this test
  counts. Nineteen verdicts changed: the thirteen survivors that are killed
  (above), and six mutants that were killed without a wrong result and are
  now killed with one. For two of the six the wrong result is new: a seed of
  the fuzz target (`limb.scale.width`, `wide.limbs-for-width.late`). For
  four it is the wrong sign that `library.filter_soundness` counts on a
  constructed input, with half the bound of the first filter of `orient3d`
  or of `incircle`, at the constant or where it is used. Of the tests that
  were new in the tier then, the four metamorphic tests fail for 70 to 96
  of the 228 mutants of this run, each time with a violated relation that
  the harness counts as a wrong result except for `route.not-finite` and
  `sign.nan-as-zero`, which violate the relation about coordinates that are
  not finite and no other; the control of those tests that negates the
  library fails for 115, because any other defect makes it fail;
  the seed corpus of the fuzz target fails for 172, for 115 of them with a
  wrong sign or a value that is not finite; the test of the guard for 24,
  with no call of a predicate; the searches for filter extremes
  for 4 and 27; and the four tests of the binary32 experiment, which compare
  their own first filters with the library's, for 29 to 35. The seven
  halved or lowered constants of `src/constants.h` trip one assertion more
  than before, the one pull request #100 added. The other new tests fail for
  no mutant: they read sources, or test something that no mutant of the
  list changes. The control of the test of the guard is one of them: it
  runs the checks of that test on guards that are written in the test, and
  does not call the header. (The budget gate, `library.budgets`, is not in
  the tier: it fails for what a mutant costs, not for what it computes.)
  The record has not depended on the run so far. A complete run made before
  the test of the guard existed and before pull request #113 was merged
  ([run 47046296600](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47046296600),
  on commit `1d507b8`, 97 tests; its table had the four mutants that only
  the test of the guard kills as survivors) gave, for all 196 mutants, the
  record of that run on the tests it had. A complete run one commit
  before that ([run 47041433411](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47041433411)),
  made before the harness read the line of `library.filter_soundness`, gave
  the same but for that mark, and so did two runs of a selection, of 27 and
  of 5 mutants. A run of 39 mutants with the test of the guard, made before
  that run
  ([run 47094218054](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47094218054)),
  gave its record but for the control of that test, which called the header
  then and so failed for the 24 mutants for which the test fails; the
  control was rewritten before that run. Earlier tables were compared
  in the same way: three complete runs with clang when the tier had 32 tests
  gave one record, and so did the same list with GCC 15.2 (156 mutants then;
  the one difference was that GCC's object code of `o2d.pair.tail-lanes` is
  not the unmutated one). No run with GCC has been made since, and none with
  the present tier. The three runs since are three more: for the 196 each gave
  the record of the run before it. And a complete run of the list as it was
  on the branch of issue #89 before the two lists were joined
  ([run 47136559239](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47136559239),
  200 mutants, 100 tests, with the harness that read four kinds of line
  for a wrong result where it reads nine now) had, for each of its
  mutants, the failing tests of the run above among the tests it had. So
  had the run of the list with the sign-returning functions before the
  two lists were joined (the second remark): for 210 of its 212 mutants the
  tests of that run that fail are the same in the same order, and for the
  other two (`guard.no-lift-test`, `guard.insphere.no-third`)
  `library.input_domain` fails besides, with a wrong result, in the family
  that came with issue #89.
- **Since this run one test asks one question more, and the table was not
  made again.** After the third review of pull request #114 the caller of
  `library.lto_fast_math_caller` has four more functions, one per
  predicate: each asks whether the int is `SHEWCHUK_SIGN_NOT_FINITE`,
  counts its calls in a double and is marked `flatten`. That is the shape
  of caller in which GCC 16 on arm64 macOS answers wrong when the
  attribute of `sign.inlinable` is missing
  ([exactness.md](exactness.md#callers-flags-and-link-time-optimization)).
  With clang and `-flto=thin`, which is what the run of the table builds
  that test with, such a function calls a sign-returning function that is
  marked noinline (read in the object code of Apple clang 21 and LLVM 22,
  not of the compiler of the table), and then says what the int says. So
  for the 227 mutants that leave the attribute alone the test fails with
  the new functions where it failed without them, and for `sign.inlinable`
  it failed already. A run of the sixteen mutants of the sign-returning
  functions on the tree with the new functions
  ([run 47302065285](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47302065285),
  commit `11ef700c1b69`, the compiler and the 107 tests of the table) gave
  the sixteen records of the table, field for field; for `sign.inlinable`
  the new functions answer wrong for the same 42,813 calls as the ones the
  caller had. The other 212 mutants were not run again. With GCC that
  mutant survives
  ([run 47303544850](https://github.com/alecjacobson/shewchuk-revisited/actions/runs/47303544850),
  GCC 15.2.0 on Linux x86-64, the same commit, 108 tests): the test
  passes without the attribute there. The new functions hold the
  attribute with GCC 16 on arm64 macOS, where they answer wrong for each
  of the 57,500 calls, and not with the GCC of that run.

## Run it

```sh
tools/mutation.py verify                         # every mutant applies exactly once; builds nothing
tools/mutation.py list
tools/mutation.py run --only 'guard.*' --jobs 4  # judge some mutants here
tools/mutation.py report --check                 # this page is what the committed results give
tools/mutation.py clean                          # remove the work directory
```

`run` never touches the working tree. It copies the files git tracks (and
the untracked ones git would not ignore) into its work directory, builds the
unmutated copy, requires every test to pass, and then, per mutant: writes the
mutated files into the copy, rebuilds what depends on them, runs the tests,
and restores the files. A stale object must not pass for a survivor: every
write into the copy happens in a later second than any build (some versions
of make compare time stamps to the second), and after a mutant is built
every object that depends on a mutated file, by the compiler's dependency
files, has to be younger than those files, or the mutant is an error.

**The work directory** is `build-mutation/` in the repository (which git
ignores) or the one named with `--work`. The harness deletes and overwrites
files there, so it takes only a directory that it made itself (it puts the
file `made-by-mutation.py` into it), a new one or an empty one. It refuses
the repository, a directory that contains the repository, a place inside
the repository that git does not ignore, and any other directory that has
files in it. One run at a time uses a work directory; a second one is
refused. `clean` removes what the harness put there, and only that.

- **Deterministic.** One mutant at a time; the verdict is read from ctest's
  test order and from the sorted list of assertions, not from what finished
  first.
- **Resumable.** Results are kept in `build-mutation/results.json` under a
  digest of the files that take part in the build, of the mutant's edits and
  of the compiler. A later run judges only what is missing, so an
  interrupted run continues and a mutant added to the list is the only one
  built. An error is not kept: such a mutant is judged again. `--again`
  judges the selected mutants once more whatever is kept. `--max-seconds`
  stops a run after its current mutant (exit status 3). That the unmutated
  tree passes its tests is recorded under a digest of every file of the
  tree, not only of those that take part in the build: a test may read a
  file that is not built (the list of mutants, a workflow, a page), and
  after a change to such a file the tests of the unmutated tree are run
  again before a mutant is judged, so that a test which that change broke
  stops the run and is not counted as a kill of every mutant.
- **Capped.** `--jobs` (parallel compilations and tests, default 4);
  `--time-limit` (default 900 seconds) for one pass over one mutant, its
  build and its tests; `--memory-limit-mb` (resident memory of any single
  process, default 1024). A mutant that a `static_assert` stops takes two
  passes, each with its own limit, and the build and the tests of the
  unmutated tree, which happen once per work directory and kind of build,
  may take four times the limit. A build or a test run that hits a cap is
  an error of that mutant (exit status 1): raise the limit and run again.
  The harness does not turn a cut-off test run into a verdict.
- **Stopped as a whole.** On SIGINT, SIGTERM or SIGHUP the harness kills the
  build or the tests it is waiting for, with all their processes, before it
  exits. A signal that arrives while such a command is being started is held
  until the harness has the command's process, and stops both then. A second
  SIGINT while the harness is killing those processes interrupts that, as a
  second Ctrl-C is meant to, and can leave some of them running; a second
  SIGTERM or SIGHUP is ignored.

A mutant takes one to several minutes, so only a sample is run on the
development machine. **The whole list runs on hosted runners**: the workflow
`Mutation` (`.github/workflows/mutation.yml`, started by hand from the
Actions page) cuts the list into twenty parts, one job each: 22 to 41
minutes with clang for the 246 mutants of the run above (eighteen parts
took 20 to 44 minutes for 245, which was one minute short of what a part
may take; 18 to 38 minutes for 228; and sixteen parts took 19 to 38 minutes
when the list had 212). Its `table` job
joins them
(`tools/mutation.py merge`), writes this page (`tools/mutation.py report`)
and uploads it with `mutation-results.json`. Committing those two files
publishes the run. The
workflow can also be given a compiler (clang or GCC), a selection of mutants
and the deep tier; a selection writes no table.

Re-running the mutants is not part of the test tiers. The test
`mutation.table` only checks that this page is what the committed results
and the list give, that both name the same mutants, that each mutant has the
description, the group and the edits it was run with, and that every result
is a verdict this version of the harness records. It does not check that
the mutants still apply to the source: `tools/mutation.py verify` does, and
the workflow runs it first. The test `mutation.harness`
(`tools/test_mutation.py`) is about the harness itself: the work
directories it refuses, what it makes of a test run that was cut off or of
a test that ctest stopped, which lines of a failing test's output say
"wrong result" and which do not, which results `merge` and `report` accept.
It also runs `verify`, so that a change to a line that a mutant edits fails
the quick tier until the mutant is brought up to date. It builds nothing of
the project and runs no mutant.

## The list

`tools/mutants.json` holds the groups (the sections of the table) and the
mutants:

```json
{
  "id": "guard.orient3d.floor-100",
  "group": "guard",
  "description": "floor of the `orient3d` guard lowered by 100: 2^-953 in place of 2^-853",
  "from": "input-domain.md, section 10",
  "edits": [
    {"file": "src/filter_guard.h",
     "find": "orient3d_guard = {-853, 1}", "replace": "orient3d_guard = {-953, 1}"}
  ],
  "note": "why no test can see it, with the reference to the proof"
}
```

- An edit replaces `find`, a literal text that must occur **exactly once** in
  the file; no line numbers, so unrelated edits of the file do not disturb
  it. Where the same text occurs more than once, `after` and `before` (each
  again a text that occurs exactly once) bound the part of the file that is
  searched. A mutant may have several edits; they may not overlap.
- Only files under `src/` are mutated.
- `note` is required for a mutant that no test kills: it says why, and where
  the proof is that holds the threshold instead. `report` fails without it,
  so a new survivor cannot go unnoticed.
- When a line that a mutant targets is rewritten, `tools/mutation.py verify`
  says so, and a run fails until the mutant is brought up to date or taken
  out of the list.

What is in the list: every error-bound constant the first filters and
`orient2d` use, and the same loosening at the place of use; the filter
comparisons; the guard's floors, ceilings, powers and mechanism; the limits
of the floating-point domain; the tier limits and limb counts of the integer
stage, the thresholds at which it enters a tier and the dispatch that asks
for them; the routing conditions; the carries, the sign handling and the
conversion of the limb arithmetic; the wide tier's operations, the copies of
its integers, and the labels and statistics of the checked build; stages B
to D of `orient2d`, with the summation order of the stage-B estimate; the
error bounds of stages B and C of `orient3d`, `incircle` and `insphere`
where they are used, each 1024 times too small and halved; the first
filter of `insphere` on pairs of doubles (issue #89): lanes that are
exchanged or taken from the wrong pair, another order of its operations in
the two-lane or in the scalar form, each of the four lifted coordinates
withheld from the guard, the macro that gives the tests the other form, and
what the filter hands on to; and what a sign-returning function makes of
the value of its predicate, which predicate each of the four calls with
which points, and the attribute that keeps the four from being inlined into
a caller. It is seeded with
the mutants of [proofs/input-domain.md](proofs/input-domain.md), section 10,
and of the pull requests #60, #71, #75, #76, #77, #92, #101, #112, #114 and
#115, which were made by hand. `tools/fuzz_planted.py`, which times the fuzz target on
planted defects, plants the mutants of this list.

The conversion of the sign-returning functions (`sign_of_result()`) is
written in one way for clang and in another for GCC, and a run compiles one
of them. The list has the mutants of clang's form, which the run of the
table judges, and three of GCC's (`sign.gcc.*`), which that run cannot tell
from the original: their notes say what a run with GCC made of them.

What is not: the rest of stages B to D of `orient3d`, `incircle` and
`insphere` (their comparisons, their constants as constants, `o3derrboundB`
and the like, their arithmetic) and the expansion routines only they use,
because that code may be retired (issue #81). Two mutants of #60 that
removed one limb from a single intermediate are not expressible as an edit
of the present code, in which every tier is an instance of one template; the
mutants "tier D computes with D - 1 limbs" stand in for them.

## Limits

- The score describes this list, not the code. The mutants are written by
  hand, one change each, at the places where a wrong constant or condition
  would matter; they are not the output of mutation operators applied
  everywhere.
- One compiler on one platform per run, named at the top of the table.
  `same object code` and, for mutants that cause undefined behaviour (an
  integer that no longer fits its limbs), which tests fail can differ
  elsewhere.
- The table is that of the quick tier. The deep tier was run on the mutants
  that the quick tier did not kill before it had the test of the guard, the
  survivors of this table among them, and on no others.
- The tests run in a Release build without a sanitizer. A mutant whose only
  fault is undefined behaviour that returns the right value survives here,
  also where the suite has a test that stops it in a sanitizer build: the
  two copies of a wide-tier integer that read limbs which were never written
  (`var.copy.all-storage`, `var.copy.defaulted`).
- Whether a failing test saw a wrong result is read from nine lines of test
  output (`WRONG_RESULT_MARKS` in `tools/mutation.py`). `verify` fails when a
  test no longer prints its line, so that the reading cannot go stale
  unnoticed. Those nine are not every way in which a test of the tier says
  that a result did not have the exact sign. The following tests compare a
  result with the oracle, or with a sign that is known, in words that the
  harness does not read, so that a mutant which only they catch with a wrong
  sign is recorded as killed without a wrong result: `library.api` and
  `library.api_c` (the signs of a few fixed calls);
  `library.orient2d_forced_stages` (a stage of `orient2d` that
  decides with a wrong sign when the test forces it onto a call it would not
  see, and the sign of the unforced call beside it);
  `library.fp_environment.default` and `float_filter.soundness.<predicate>`,
  which count the wrong signs of the shipped library on their own inputs;
  `delaunay.triangulators` (a triangulation that is not Delaunay); and
  `integer_stage.*`, which call the integer stage directly, not a
  predicate. In the kept output of this run that changes no
  verdict. Of the 83 mutants recorded as killed without a wrong result, 33
  fail a test of `integer_stage.*`. `route.not-finite` and
  `sign.nan-as-zero` fail `library.api` on its checks for a coordinate that
  is not finite and on no other, and `library.api_c` on one check, which
  that test does not name (it has one for such a coordinate). Six mutants of the limits of the floating-point
  domain (`domain.max-exponent-202`, `domain.max-exponent-210`,
  `domain.max-exponent-260`, `domain.min-grid-1074`,
  `domain.high-off-by-one`, `domain.low-off-by-one`) fail the check of
  `library.orient2d_forced_stages` that a call which every stage passes on
  is decided, outside the domain, by the integer stage and with the exact
  sign; counted apart in a copy of the test (Apple clang on arm64 macOS),
  another stage decides 27 to 2,140 of the 211,173 calls and no sign is
  wrong (the two that widen the largest exponent to 210 and to 260, which
  a test saw return a wrong result as long as the library had stage D of
  `orient3d`, `incircle` and `insphere`: 241 and 1,578 calls). `sign.inlinable` fails `library.lto_fast_math_caller` on what
  the test's caller answers when it asks whether the int is
  `SHEWCHUK_SIGN_NOT_FINITE`, which is none of these checks and no wrong
  int: every int that the functions returned was right. No other check
  named here fails for any of the 83; the three that skip stages B, Bx and
  C (`handoff.*.stages-skipped`) fail none of the tests named here.
  Two of the nine lines say less than a disagreement with the oracle does.
  A violated relation of a metamorphic test says that one of two results is
  wrong, not which; relations about another entry point (`interfaces`) and
  about coordinates that are not finite (`not-finite`) are not counted. The
  replay of the fuzz seeds names, for each seed, the first check of its
  property that fails, and the checks of the shipped library's sign come
  first. A wrong sign of the test-only build alone shows there as "the
  test-only build does not return the shipped library's value", which is
  not read (a metamorphic test reports the same difference in words of its
  own, which are not read either); and a wrong sign of the portable build
  is not seen on a seed on which one of three earlier checks fails: that
  one, an integer stage whose value is not exactly -1, 0 or +1, a route
  that is not allowed.
- Disabling `static_assert` disables the tests' own assertions as well (the
  ones that tie the limits restated in `tests/width.h` and
  `tests/test_orient2d_first_test.cpp` to the library's). Their run-time
  checks stay.
