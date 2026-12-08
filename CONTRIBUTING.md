# Contributing

The rule of the project: the sign every predicate returns is exactly the sign
of the determinant, for every finite input, and no change may weaken that.
Speed comes second, and is claimed only when it has been measured.

This page says what a change has to bring with it. The rules are those of
[docs/exactness.md](docs/exactness.md), [docs/testing.md](docs/testing.md),
[docs/benchmarking.md](docs/benchmarking.md) and the roadmap (issue #53),
collected in one place. Two of them are written in none of those and are the
practice of the merged pull requests that changed exactness-critical code
(#60, #71, #76, #77): the code is tied to its derivation by `static_assert`s
(point 2 of the proof gate), and a pull request that adds a check shows that
the check can fail.

## What kind of change is it?

| The change | What it needs |
|---|---|
| touches what a stage may decide: an error-bound constant, a filter or `permanent` expression, a guard or another threshold, an integer tier or its width, the routing between stages, an expansion routine, a buffer capacity, a new approximate stage | [the proof gate](#the-proof-gate) |
| is meant to make something faster | [the benchmark rule](#the-benchmark-rule) |
| rearranges code and changes no returned value | [refactoring only](#refactoring-only) |
| changes the test generators, or is meant to change returned values | [the recorded hashes](#the-recorded-hashes) |
| adds or changes code in `src/`, or removes a test | [the coverage list](#the-coverage-list) |
| adds or changes a figure | [figures](#figures) |
| moves a number of `tools/budgets.json`: the size of the library's code, a stack frame, what the header declares, an exported symbol | [the budgets](#the-budgets) |
| changes the version of the project, or tags a release | [releasing](#releasing) |

A change that adds to what the library offers (another predicate, another
form of one, another kind of input) is measured against
[docs/scope.md](docs/scope.md) first: what the library is, and what it is
not going to be, with the reason for each.

A change can be of several kinds; then each applies. A change to the code of
`src/` is usually of the coverage kind and of the budget kind at once:
[both gates on one change](#both-gates-on-one-change) has the commands.
`reference/predicates.c` is the pristine 1996 file and is never edited.

## The proof gate

Tests are necessary for these changes and never sufficient. A sign test
cannot see a bound that is too optimistic: with the error bound of a first
filter halved the library returns one wrong sign on the 920,000 cases of the
corpus (`orient2d`) or none (the other three predicates), with the bound of
a filter behind the first one halved it returns one (stage B of `orient2d`),
two (stage B of `orient3d`) or none (the other six), and with a guard floor
more than 160 binary orders of magnitude too low it returns none
([docs/mutation.md](docs/mutation.md);
[docs/proofs/input-domain.md](docs/proofs/input-domain.md), section 10). So a
change of the first kind above needs all of this:

1. **A written derivation under [`docs/proofs/`](docs/proofs/)**, added or
   updated, and the ledger [docs/exactness.md](docs/exactness.md) updated with
   the claim, what it rests on and where the proof is. The proof says which of
   its parts are proved, which are inherited from the 1996 paper, which rest
   on reading the code, and what the tests can and cannot show.
2. **The code tied to the derivation by `static_assert`s**, so that the two
   cannot drift apart. The existing proofs do it this way: the bounds are
   computed by `constexpr` code that mirrors the lemmas
   (`src/filter_guard.h`, `src/integer_stage.h`), and the constants are
   asserted against them. A guard floor below the derived one, a formula
   for the tier limits that admits one bit too many, a threshold of an
   integer tier that is one bit off in either direction or an error-bound
   constant that is not the value of its formula does not compile. Not
   everything is tied: a wrong step in the run-time arithmetic of the guard
   compiles, and so does a dispatch that asks the checked thresholds about
   another width or another tier than the one it then runs. Those are held
   by tests alone: `library.filter_guard` compares the guard as it is
   evaluated at run time with the statement of the proof, and the route
   checks compare every call's tier with a restatement of the limits.
   [docs/mutation.md](docs/mutation.md) lists, mutant by mutant, what an
   assertion stops and what it does not.
3. **The tests.** Zero sign mismatches against the exact oracle on a corpus
   that reaches every stage and every route ([docs/testing.md](docs/testing.md)).
   The gates `library.stages` and `library.input_domain` require each stage
   and each route to be taken, so a new one needs inputs that reach it; and
   `fuzz.seed_corpus` requires a checked-in seed for each route
   (`tests/fuzz/fuzz_property.h` lists them), so a new or a removed route
   changes that list and the seeds. It also requires, for each filter whose
   estimate the test-only build records, a seed that needs a fixed share of
   the error bound, and each of those six requirements rests on one seed
   that was found for the filter as it computes now. A change to the order
   of the operations of such a filter changes its rounding errors and can
   fail that test with nothing wrong; the seed is then searched for again
   ([docs/testing.md](docs/testing.md#the-seed-corpus) says how).
4. **An independent adversarial review before it merges.** For #76 and #77
   the review ran about 4.1 million cases against an independent exact
   reference.

The pull requests that changed such code report which wrong versions of it
the tests catch (#60, #71, #75, #76, #77). `tools/mutation.py` runs such a
list, `tools/mutants.json`, and [docs/mutation.md](docs/mutation.md) shows
which mutants the tests kill, which only a `static_assert` stops, and which
nothing stops. A change that rewrites a line which a mutant of the list
edits fails the test `mutation.harness` until the mutant expresses the same
defect in the new code (`tools/mutation.py verify`); the new ways in which
the changed code can be wrong become mutants of the list, and the table is
made again by the workflow `Mutation` ([docs/mutation.md](docs/mutation.md),
"Run it").

## The benchmark rule

No number is claimed until the benchmark harness has produced it. A pull
request may call itself faster when `tools/compare_revs.py` says so under the
acceptance rule of [docs/benchmarking.md](docs/benchmarking.md):

- the exactness suite passes and every benchmark checksum matches;
- every workload it names as its target is faster;
- no other workload is slower or inconclusive;
- the direction is confirmed with a second compiler.

A slowdown the pull request wants to accept anyway is named and argued in the
pull request. Numbers from prototypes only size an opportunity. Follow the
measurement protocol of that page; wall-clock numbers are never evidence.

## Refactoring only

A change is refactoring only if every call takes the route it took and
returns the value it returned, bit for bit. No bound has to be derived again;
what it needs is the evidence that nothing changed:

- `tests/corpus.h` is untouched, and the recorded value hashes are reproduced
  by `differential.library`, `differential.library_hooked` and
  `differential.library_portable`;
- `differential.library_expansion_only`, which runs `differential` with
  `--stages-of-1996` on the library built without its integer stage and
  guard in front, still finds what it found: the 1996 reference's value, bit
  for bit, on every case that the reference decides in a stage the library
  has (every case of `orient2d`; stages A, B, Bx and C of the other three),
  and exactly the oracle's sign as -1.0, +0.0 or +1.0 on the cases that the
  reference decides in its stage D of `orient3d`, `incircle` or `insphere`,
  which the library has not (135,048 of the 920,000 cases of the quick
  tier; on 40,959 of them that is another double than the reference
  returns);
- the route checks (`library.stages`, `library.input_domain`,
  `library.orient2d_first_test`) pass unchanged;
- where a floating-point expression is written differently, the argument that
  it returns the same double is written down in
  [docs/exactness.md](docs/exactness.md) ("The filters", "Differences from
  the 1996 code"). The proof obligation is that argument plus the value hash.

If the change is also meant to be faster, the benchmark rule applies as well.

## The recorded hashes

`tests/corpus.h` records, per tier, a hash of the generated inputs, of the
values the reference returns and of the values the library returns. With
contraction off they are the same for every compiler, optimization level and
platform tested.

- They change only on purpose: when the generators change, and the library's
  also when a change to the library is meant to change returned values, which
  needs its own justification.
- A different hash on a new platform or compiler is a finding to report, not
  a number to update.
- `tests/test_metamorphic.cpp` records hashes of its own inputs on the quick
  tier, and the corpus hash they were recorded for. With another corpus
  `library.metamorphic.<predicate>` fails and prints the values to record:
  record them together with those of `tests/corpus.h`.

## The coverage list

New code in `src/` comes with the test of the quick tier that executes it, or
with an entry in `tests/coverage/uncovered.json` that says why no test does.
The leg `linux clang coverage` of the CI measures which functions, lines and
outcomes of conditions of the shipped library the quick tier does not
execute, and fails unless they are exactly the items of that list
([docs/testing.md](docs/testing.md#source-coverage)):

- code that is not executed and not on the list fails it. That is new code
  without a test, also a template that nothing instantiates, and a test
  that was removed or changed and was the only one to reach something;
- an entry of the list whose code is executed fails it: the entry goes;
- an entry names its code by the text of the source, inside the function it
  names. After an edit of a listed line or condition, or of the name of its
  function (of its declaration, where the entry has a `"signature"`), the
  entry names the new text; `coverage.list` checks that in every leg,
  without a compiler.

`python3 tools/coverage_gate.py run --build <coverage tree> --update` writes
the list as the measurement has it, with a new entry for each new item. A new
entry has no category and no reason, and the list is not valid until it has
both: one of `compile-time`, `unreachable`, `other-platform`, `deep-tier`,
`defensive`, `not-yet`, and a reason that a reader can check against the
code. "Not reached yet" is a reason only together with what would reach it.
The job's artifact has the same proposal, for a change made without clang.
Executed is not tested: the list says what no test can have checked, and
nothing about what the tests check of the rest.

## Figures

A figure is two SVG files under `docs/img/`, `NAME-light.svg` and
`NAME-dark.svg`, written by a tool from committed data and never edited by
hand. Each of the two must be legible by itself on a page of any colour: it
is drawn on an opaque surface of its own, its text has a contrast ratio of
at least 4.5:1 against that surface and its marks at least 3:1. A page shows
the figure through a `<picture>` element with a source for the dark and one
for the light colour scheme. Three more things hold for every figure:

- **Colours.** Any two colours of marks, not only those of neighbours, are
  apart for a reader with deuteranopia, protanopia or tritanopia (8) and for
  normal vision (15; 100 times the distance in OKLab). A palette is
  computed, not judged by eye: `THEMES` in `tools/readme_chart.py` has one
  for five series, and the comment there says what it was held to. And
  every series has a colour of its own: a figure with marks in more than
  one colour has a legend, written as `<g id="legend">` with one key per
  series (a mark in the colour of the series), no two keys have the same
  colour, and every other mark has the colour of a key.
- **Room.** The tool lays the figure out with the text widths of
  `tools/figure_text.py`, which are those of the widest font the figure may
  be drawn with: no two texts overlap there, no text lies on a mark or is
  crossed by a grid line, an axis line or a tick, and every text ends at
  least 8 units inside the image.
- **Narrow screens.** On a screen 360 CSS pixels wide the file the page
  shows has no text below 8 pixels. A figure that is too wide for that gets
  a second pair of files, `NAME-narrow-light.svg` and
  `NAME-narrow-dark.svg`, which the same tool writes and the same test of
  that tool compares. The `<picture>` then has four sources: the two for
  wide screens first, with `(min-width: ...)` beside the colour scheme, the
  two for narrow screens after them, each with the `width` of its file. In
  the other order a reader who has chosen a theme in GitHub's settings gets
  the narrow figure on a wide screen. No file is shown wider than it is:
  no `<source>` says more than the width of its file, and the `<img>`,
  which is all that a viewer without `<picture>` shows, names a file that
  is as wide as the `<img>` says.

The test `bench.figures` checks all of this for every figure and every
Markdown file, with made-up figures and pages that fail each rule;
[docs/benchmarking.md](docs/benchmarking.md#figures) says how, what GitHub
does with a `<picture>`, and what the test leaves unchecked. That a figure is
what its tool writes is checked by a test of that tool
(`bench.readme_chart`, `bench.comparator_table`): a new figure needs one of
its own. No test sees a rendering: look at every file on a white and on a
dark page before the pull request, the wide ones also at half their width
and one with a wide font (Verdana) in the place of the font stack, and say
in the pull request what you looked at.

## The budgets

`library.budgets` compares what the shipped library costs besides time (the
size of its code, the stack frames of its functions, what its header puts
into a translation unit, the symbols it exports) with `tools/budgets.json`,
per compiler ([docs/budgets.md](docs/budgets.md)). It fails when a number is
above its budget and when it is below its floor, so the file follows every
change larger than its tolerance (2%), in both directions.

- A number moves only with `python3 tools/budgets.py record`, which rewrites
  the file and the report: `record --run <CI run>` takes what the legs of a
  CI run of the pull request uploaded, and every entry of the file is the
  configuration of a leg. Nobody edits a number by hand, and no test writes
  one. A header or a set of exported functions that changed is refused
  unless `--accept-interface` says that it is meant.
- The pull request says which numbers moved, by how much and why. The diff
  of `tools/budgets.json` is what the reviewer decides on.
- A number that carries a note in that file ("not an accepted budget") is
  the state of the day, recorded so that it is seen. It is not a target.
- One table of the report is made from `bench/results`: a pull request that
  commits benchmark results runs `python3 tools/budgets.py report`.

### Both gates on one change

A pull request that adds, removes or edits code in `src/` usually moves a
budget and the coverage list together. The two gates share no file and no
number: the budgets are those of the Release legs; the leg `linux clang
coverage` builds a library with counters, where `library.budgets` compares
no number and reports itself as skipped; and the list names source text,
not sizes. They meet in one place. The coverage gate runs the tests of its
tree and fails if one of them fails, and the budget tests are among them.
What `library.budgets` compares in every build it compares there too: the
header and the exported functions. So a pull request that changes what the
header declares or which functions are exported fails `library.budgets` in
that leg as in every other, and the leg ends with `FAILED TESTS in the
coverage tree` although the list may be right, until
`record --accept-interface` has recorded the new interface. (The same holds
for whatever else fails a budget test in every tree: a `tools/budgets.json`
that `record` did not write, a report that is out of date.) A number that
moved fails nothing there. So one CI run of the pull request shows what
both need, and one commit can bring both:

```sh
# 1. Push, and wait for the run. Release legs whose numbers left their
#    window fail in library.budgets; the leg "linux clang coverage" fails if
#    the list has to follow, and also, with "FAILED TESTS in the coverage
#    tree", if the header or the exported functions changed (library.budgets
#    fails there as in every leg); coverage.list fails in every leg if the
#    text of a listed line was edited.

# 2. The budgets, from what the legs of that run measured:
python3 tools/budgets.py record --run <id of the CI run>
#    (--accept-interface if the header or the exported functions are meant
#    to change). It rewrites tools/budgets.json, docs/budgets.md and the
#    table of docs/building.md.

# 3. The coverage list, if that leg says that the list has to follow (a leg
#    that failed on library.budgets alone needs step 2 and not this one).
#    With clang and its llvm-cov at hand, in a coverage tree:
cmake -S . -B build-coverage -DSHEWCHUK_COVERAGE=ON -DSHEWCHUK_BUILD_BENCH=OFF \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build-coverage -j 4
python3 tools/coverage_gate.py run --build build-coverage --update
#    Without clang, instead of these three: the list as --update would write
#    it is in the artifact of the failed leg.
#      gh run download <id of the CI run> --name coverage --dir <a directory>
#      cp <that directory>/coverage-result.proposed-list.json tests/coverage/uncovered.json
#    Either way: add the test that reaches the new code, or write the
#    category and the reason of each new entry.

# 4. Before the next push:
python3 tools/coverage_gate.py verify
python3 tools/budgets.py report --check
```

The pull request then says which numbers moved and why, and which entries
the list gained or lost. A change that is also of the first kind of the
table needs the proof gate before any of this.

## Releasing

A release is a tag on a commit of `main`, `v` and the version, and a GitHub
release of that tag. The version is written in one place, the `project()`
line of the top-level `CMakeLists.txt`; what states it elsewhere reads it
from there or is compared with it by a test
([docs/building.md](docs/building.md#the-version)). The notes of a release
are [docs/release-notes.md](docs/release-notes.md), in the tree, so that
they are reviewed like every other page and are what they were at the tag.

**Before the tag.** All of this is asked of the commit of `main` that is
going to be tagged, in a checkout of it without local changes:

```sh
git fetch origin
git checkout --detach origin/main
git status --short            # prints nothing
commit=$(git rev-parse HEAD)
version=$(sed -n 's/^project(shewchuk_revisited VERSION \([0-9.]*\) .*/\1/p' CMakeLists.txt)
echo "${commit:?} ${version:?not read from the project() line}"
```

The last line prints the two, and stops with a message if one of them is
empty (a `project()` line in a form that the `sed` line does not read,
say): every command below is made of them.

1. **The CI is green on that commit.** The workflow `CI` runs on every
   push to `main`, and its job `all legs` succeeds exactly if every leg
   did:

   ```sh
   gh run list --commit "$commit" --workflow CI --event push --json status,conclusion,url
   gh run list --commit "$commit" --limit 200 --json workflowName,event,status,conclusion,url
   ```

   The first prints one run, which has ended with `success`. The second
   lists the runs of every workflow on the commit, and each of them has
   ended with `success`. (It names a limit because `gh` lists the 20
   newest runs unless it is told otherwise, and the run of the push is the
   oldest: behind twenty runs that were started by hand on the commit, of
   the benchmark workflow for example, it is not on the list, and a list
   without it is green.) A run that failed for a reason that is not the
   commit's (a package mirror, a runner) is run again, its failed jobs
   only, and that is said in the release.

   One sentence of the notes is held by a workflow that no push starts:
   "A build needs CMake 3.20 or newer". The legs of the CI have the CMake
   of their runner images, and the two jobs `CMake 3.20` of the workflow
   `Package variants` build the project and run the quick tier with the
   oldest one ([docs/building.md](docs/building.md#the-tests), "With the
   oldest CMake"). So that workflow is started on the commit, and its run
   is one of the list above, with `success`:

   ```sh
   gh workflow run package-variants.yml --ref main    # while main is at $commit
   ```
2. **The published numbers are of one commit, and the library that is
   tagged is the library that was measured.**

   ```sh
   python3 tools/check_results.py     # the test bench.results_one_revision
   ```

   It passes and names the revision that every timed file of
   `bench/results` is a measurement of. That revision is a commit of
   `main`, and nothing that the shipped library is compiled from has
   changed since:

   ```sh
   git merge-base --is-ancestor <revision> "$commit" && echo "of main"
   git log --oneline <revision>.."$commit" -- src include cmake CMakeLists.txt
   ```

   The second command lists the commits since then that touch what the
   library is compiled from: its sources, the public headers, and the
   CMake files that make the command line of the sources (the project's
   options in `cmake/`, the language standard in the top-level
   `CMakeLists.txt`). It prints nothing, or every pull request that it
   shows (the number at the end of each line) says, with its evidence,
   that the objects of the shipped library are byte for byte what they
   were. Otherwise the results are measured again first
   ([docs/benchmarking.md](docs/benchmarking.md)): a release does not
   publish numbers of another library.
3. **The version is the same everywhere, and the notes are of this
   commit.** The tests `release.version`, `release.notes` and `docs.links`
   pass in the legs of step 1: the tag that the README gives
   `FetchContent_Declare()`, the table of requests of docs/building.md and
   the title of the notes are of the `project()` line, and every
   `find_package()` with a version that the documents show outside that
   table is a request that the installed package answers; every file, test
   and function that the notes name is in the tree; every link of the
   documents leads somewhere. One check needs the network and is therefore
   no test:

   ```sh
   python3 tools/check_release.py notes --online
   ```

   It asks GitHub for every issue and pull request that the notes name as
   open at the release (between their markers `open-at-release`), and
   fails if one of them is not open; it also lists the open issues that
   the notes do not name. A paragraph about something that was closed
   since is rewritten, and an open issue that changes what a user can rely
   on gets its line, in a pull request, before the tag.
4. **The tag does not exist.** `git ls-remote --tags origin "v$version"`
   prints nothing. A tag that is pushed is never moved: a mistake found
   behind it is the next version.

**The tag and the release.**

```sh
git tag -a "v${version:?}" -m "shewchuk-revisited $version" "${commit:?}"
git push origin "v$version"
url=$(gh repo view --json url --jq .url)
gh release create "v$version" --verify-tag --title "shewchuk-revisited $version" \
  --notes "The notes of this release are docs/release-notes.md at its tag: $url/blob/v$version/docs/release-notes.md"
```

The text of the GitHub release is that one sentence and not a copy of the
notes: the notes link to the pages of the tree by paths that mean nothing
on the page of a release, and a copy would be a second text to keep true.
Then, as a check of what was pushed:
`git ls-remote --tags origin "v$version"` names the tag, and
`git rev-parse "v$version^{commit}"` prints `$commit`.

And the one way of the README that nothing can take before the tag
exists, `FetchContent` at the tag: a consumer made of the README's own
lines, which fetches the repository at the tag, reads the version and
builds the library.

```sh
consumer=$(mktemp -d)
{
  echo 'cmake_minimum_required(VERSION 3.20)'
  echo 'project(consumer_of_the_tag LANGUAGES C CXX)'
  sed -n '/^include(FetchContent)/,/^FetchContent_MakeAvailable/p' README.md
  echo 'message(STATUS "fetched: ${shewchuk_revisited_VERSION}")'
} > "$consumer/CMakeLists.txt"
cmake -S "$consumer" -B "$consumer/build"
cmake --build "$consumer/build" --target shewchuk_predicates
```

The file has the five lines of the README from `include(FetchContent)` to
`FetchContent_MakeAvailable(shewchuk_revisited)`, the configuration prints
`fetched:` and `$version`, and the build ends with the archive of the
library.

From the merge of a new version until its tag the README names a tag that
does not exist: a consumer that follows the README then fetches nothing.
So the tag is made as soon as the four points hold of the commit that
brought the version, or of a later one.

**For the next version.** In one pull request:

1. The `project()` line gets the new version. Which number moves follows
   from what the version promises
   ([docs/building.md](docs/building.md#the-version)): the major version if
   a function, a header, the name of the package or the name of the target
   goes or changes its meaning, because the installed package of a new
   major version refuses a consumer that asked for the old one; the minor
   version if the interface gains something (the budget gate says so: the
   header or the exported functions changed, [the budgets](#the-budgets));
   the patch version otherwise.
2. `release.version` then fails and names every place that still has the
   old version: the `GIT_TAG` of the README and its `find_package()`, the
   sentences and the table of docs/building.md, the title of the notes.
   Each is edited where it stands, with the sentence around it read: the
   test finds the numbers, not what is said about them, and not a version
   in other words. Two places of that kind are read by hand: "The first
   release." at the top of the notes, and the request in the message of
   CMake that docs/building.md quotes below its table of requests
   (`requested version "2"`, which is the next major version). The
   requests of `library.package` and `library.package_subdirectory` are
   made of the `project()` line and follow by themselves.
3. docs/release-notes.md is written for the new version, under its title:
   what changed since the last tag for a user of the library, and "Open at
   the release" made again from the issues that are open
   (`python3 tools/check_release.py notes --online` lists those that the notes
   do not name). The notes of a version that is out are not carried along:
   they are the file at its tag. A tag of an older version stands in the
   notes directly behind the word "since" and nowhere else
   (`release.version`): every other tag that they name is their own.

## Issues and pull requests

- One issue per idea, one pull request per change.
- A pull request merges with its exactness evidence and, where it claims
  speed, its before and after measurements. An idea that does not work out is
  closed with the negative result recorded (`result: accepted` /
  `result: rejected`).
- A skipped test is reported as skipped, never as passed. The checks of the
  suite have negative controls ([docs/testing.md](docs/testing.md)), and a
  pull request that adds a check shows that the check can fail.
