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
  without the benchmark smoke tests. `killed`: at least one test that passes
  on the unmutated tree does not pass on the mutant. The failing tests are
  listed in ctest's order, so the first one named is the first to fail.
  `survives`: every test passes.

  **A mutant that a `static_assert` stops is built a second time with every
  `static_assert` disabled** (a macro forced into every C++ translation
  unit), and the tests run on that build. So the column always says what the
  tests alone would have noticed, which is the question of issue #11, and
  the mutant list does not have to delete assertions by hand.
- **Wrong results, or not.** A killed mutant is marked `wrong results` if a
  failing test saw a predicate return, for finite coordinates, a sign that is
  not the exact one or a value that is not finite: a disagreement with the
  oracle in `differential.*`, `library.input_domain`,
  `library.orient2d_first_test` or `library.lto_fast_math_caller`. Those
  tests are in bold in the table. Otherwise it is marked `crash` if a test
  process died, and `no wrong result` if the tests failed for other reasons
  only: a returned value that is not the one the 1996 reference fixes, a
  call that took another route or stage than the tests expect, a count of
  calls per route, a constant the tests restate, a failed check of the
  integer stage on its own. Such a test pins the code to what it is; it does
  not show that the mutant is wrong.
- **Same object code.** The object file of the shipped library is byte for
  byte the unmutated one: the mutant is in code that this compiler does not
  put into the library (the portable limb arithmetic, the scalar form of
  `orient2d`'s stage B, derivations evaluated at compile time). Only a
  test-only build, or nothing, can tell such a mutant from the original.

A mutant that does not apply exactly once, or that fails to compile for a
reason other than a `static_assert`, is an error and fails the run.

<!-- mutation-table:begin -->
<!-- mutation-table:end -->

## Run it

```sh
tools/mutation.py verify                         # every mutant applies exactly once; builds nothing
tools/mutation.py list
tools/mutation.py run --only 'guard.*' --jobs 4  # judge some mutants here
tools/mutation.py report --check                 # this page is what the committed results give
```

`run` never touches the working tree. It copies the files git tracks (and
the untracked ones git would not ignore) into `build-mutation/`, builds the
unmutated copy, requires every test to pass, and then, per mutant: writes the
mutated files into the copy, rebuilds what depends on them, runs the tests,
and restores the files. It checks that the library really was compiled again,
so that a stale object cannot pass for a survivor.

- **Deterministic.** One mutant at a time; the verdict is read from ctest's
  test order and from the sorted list of assertions, not from what finished
  first.
- **Resumable.** Results are kept in `build-mutation/results.json` under a
  digest of the files that take part in the build, of the mutant's edits and
  of the compiler. A later run judges only what is missing, so an
  interrupted run continues and a mutant added to the list is the only one
  built. `--max-seconds` stops a run after its current mutant (exit status
  3).
- **Capped.** `--jobs` (parallel compilations and tests, default 4),
  `--time-limit` (seconds per mutant, default 900), `--memory-limit-mb`
  (resident memory of any single process, default 1024). A build that hits a
  cap is an error; tests that hit one count as failed.

On the development machine a mutant takes one to three minutes, so only a
sample is run there. **The whole list runs on hosted runners**: the workflow
`Mutation` (`.github/workflows/mutation.yml`, started by hand from the
Actions page) cuts the list into twelve parts, one job each, and its `table`
job joins them
(`tools/mutation.py merge`), writes this page (`tools/mutation.py report`)
and uploads it with `mutation-results.json`. Committing those two files
publishes the run. Re-running the mutants is not part of the test tiers;
the test `mutation.table` only checks that this page is what the committed
results and the list give, and that both name the same mutants.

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
  says so; the mutant is then updated with the code, not dropped.

What is in the list: every error-bound constant the first filters and
`orient2d` use, and the same loosening at the place of use; the filter
comparisons; the guard's floors, ceilings, powers and mechanism; the limits
of the floating-point domain; the tier limits and limb counts of the integer
stage; the routing conditions; the carries, the sign handling and the
conversion of the limb arithmetic; stages B to D of `orient2d`, with the
summation order of the stage-B estimate. It is seeded with the mutants of
[proofs/input-domain.md](proofs/input-domain.md), section 10, and of the
pull requests #60, #71, #75, #76 and #77, which were made by hand.

What is not: stages B to D of `orient3d`, `incircle` and `insphere`, their
constants (`o3derrboundB` and the like) and the expansion routines only they
use, because that code may be retired (issue #81). Two mutants of #60 that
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
- The quick tier only. The deep tier runs the same tests on 20 times the
  cases and was not tried on the survivors.
- Whether a failing test saw a wrong result is read from four lines of test
  output (`WRONG_RESULT_MARKS` in `tools/mutation.py`). `verify` fails when a
  test no longer prints its line, so that the reading cannot go stale
  unnoticed. A failed check of `integer_stage.*`, which calls the integer
  stage directly, is not counted as a wrong result of a predicate.
- Disabling `static_assert` disables the tests' own assertions as well (the
  ones that tie the limits restated in `tests/width.h` and
  `tests/test_orient2d_first_test.cpp` to the library's). Their run-time
  checks stay.
