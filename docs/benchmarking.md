# Benchmarking

How speed is measured in this project, and the rule a change must pass to be
called faster. Exactness comes first and is covered in [testing.md](testing.md).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="img/comparators-dark.svg">
  <img src="img/comparators-light.svg" width="840"
       alt="Bar chart: this library, Indirect_Predicates, Geogram PCK, CGAL EPICK and GeometricPredicates, each as times faster or slower than the 1996 code, per predicate and workload. The numbers are in the table of the Comparators section.">
</picture>

The chart summarizes the comparison with other exact implementations for one
compiler; the numbers for two compilers are in the table under
[Comparators](#comparators), and what the libraries are, how they were built
and which of their answers were wrong is in [comparators.md](comparators.md).

## Run it

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 10 --target bench_predicates

build/bench/bench_predicates --out result.json   # one pass, about 6 s, prints a table
build/bench/bench_predicates --list              # implementations, predicates, workloads
tools/bench_suite.py --build-dir build --runs 10 # repeat in fresh processes, report the noise
tools/compare_revs.py main my-branch --target 'orient2d/*'   # A/B two revisions
```

Useful options of `bench_predicates`: `--impl NAME`, `--pred LIST`,
`--workload LIST`, `--scale F` (fewer or more calls), `--latency`,
`--wall-clock`, `--manifest`. No process of the benchmark uses more than about
40 MB of memory: inputs are generated chunk by chunk into one reused buffer.

## What is measured

Per predicate call, for one implementation on one workload:

- **CPU cycles** (the metric every decision uses) and **retired instructions**;
- **nanoseconds**, for orientation only.

Cycles are read without privileges from `proc_pid_rusage(RUSAGE_INFO_V6)` on
macOS and from `perf_event_open` on Linux. Where no counter is available
(Windows, virtual machines without a performance-monitoring unit, Linux with
a restrictive `perf_event_paranoid`, which is the default of the hosted CI
runners) the harness says so, measures wall-clock nanoseconds only, and
labels every output `wall-clock`. A wall-clock number is never evidence for
or against a change. What ratios of wall-clock times taken in interleaved
rounds are worth, and where the Linux counter path has run so far (hosted
runners only), is under [x86-64](#x86-64).

## The protocol, and why

Each rule exists because breaking it gave a wrong number on the development
machine (a fanless Apple M4 laptop). Rules 1 and 2 come from exploratory
measurements made before this harness existed; the others were measured with
it.

1. **Cycles, not time.** The clock frequency follows temperature and load: the
   same code ran at very different nanoseconds per call (a factor of two was
   seen) while its cycle count stayed put.
2. **No input is ever repeated.** The branch predictor memorizes benchmark
   inputs: a loop over a small set of inputs reports `orient2d` several times
   cheaper than it is on inputs the processor has not seen. So a process makes
   a single pass over a stream of fresh inputs, and repetitions are new
   processes. (The warm-up runs on a separate stream.)
3. **A separate classification pass.** The stage that decides each input is
   found with the stage-instrumented reference before the timed pass, and the
   timed pass regenerates the same inputs without calling it. Classifying
   right before timing slowed the timed calls by 0.5% to 1.5%.
4. **Chunks, and only undisturbed ones.** A pass is split into 64 chunks that
   are measured separately. A chunk is kept only if it ran on one performance
   core from start to end (at least 99.9% of its cycles on performance cores,
   same CPU number before and after) and the same workload ran undisturbed on
   that CPU just before it for at least 2048 calls or 2 million cycles. An
   efficiency core needs 1.5 times the cycles for the same straight-line code,
   and after a move to another core the expansion stages read 3% to 10% high
   until its branch predictor has settled.
5. **Warm, on other inputs.** A warm-up stream, separate from the timed one,
   feeds 2048 calls before the pass and a short slice (a quarter of a chunk,
   at most 512 calls) right before every chunk. Producing a chunk takes longer
   than timing it, and on a busy machine other work uses the core meanwhile;
   without the slice the run-to-run variation of the rarest stages was 3.6%
   instead of under 1%.
6. **Whole-pass totals.** The result is total cycles over total calls of the
   kept chunks, not a trimmed statistic of the chunks: inputs differ in cost,
   and trimming would remove real work. A result with fewer than a quarter of
   its chunks kept is flagged invalid (exit status 3), not reported as good.
7. **A library call.** The timed loop is in its own translation unit and
   calls the implementation through a function pointer from the table in
   `tests/implementations.cpp`, so every call is a real call into separately
   compiled code. The loop's own cost (argument loads, call, return, sign
   accumulation) is about 3 cycles per call and is included in every number;
   `--impl overhead` measures it. Do not build the harness with link-time
   optimization.
8. **The checksum.** Every run sums the signs it gets and compares the sum
   with the reference's on the same inputs. A mismatch is an error (exit
   status 1): a benchmark of a wrong implementation is not a result. The one
   exception is third-party code measured as a [comparator](#comparators):
   it is measured anyway, and the mismatch is recorded in the result and
   marked in every table.
9. **Everything is recorded.** The JSON (laid out like Google Benchmark's:
   `context` and `benchmarks`, plus `workloads`) carries the machine,
   compiler, flags, git revision, counter backend, load average, the workload
   manifest and the raw per-chunk counts.

`--latency` makes the address of each input depend on the previous result, so
calls cannot overlap; the default measures throughput.

## Workloads

Uniform random input never leaves the first filter, and the later stages cost
up to several hundred times more, so a single "average" number says little. Workloads are
therefore tagged by the stage that decides each input in the reference
(A0: sign test of `orient2d`; A, B, C: the three filters; Bx: the exit taken
when all difference tails are zero; D: the exact stage). The inputs come from
the generator families of the test corpus (`tests/generators.cpp`), looked up
by name.

The tags name the reference's stages. The library decides most inputs tagged
B, Bx, C or D (for `orient2d`: those tagged D) in its exact integer stage
instead, in the tier their width selects (`docs/proofs/integer-stage.md`):
the `near_degenerate`, `degenerate_*`, `stage_B`, `stage_Bx` and `stage_C`
inputs are at most 64 bits wide (tier 1, a few in tier 2) and the `stage_D`
inputs 88 to 126 bits (tier 2, a few in tier 3). The `wide_exponents` inputs
that the first filter leaves open are up to 173 bits wide for `insphere`
(tier 3), 253 for `incircle` (tier 4), 293 for `orient3d` (tiers 4 and 5)
and 333 for `orient2d`: only the widest of `orient2d`'s are too wide for the
fast tiers and fall through to stage D of 1996.

| Workload | Definition |
|---|---|
| `uniform` | coordinates uniform in [-1, 1) |
| `wide_exponents` | every coordinate has its own binary exponent |
| `near_degenerate` | an exactly degenerate real configuration (collinear, coplanar, cocircular, cospherical) rounded to doubles |
| `degenerate_lattice` | exactly degenerate, coordinate differences exact (zero tails) |
| `degenerate_53bit` | exactly degenerate, differences not representable (nonzero tails) |
| `stage_A0`, `stage_A` | `orient2d` only: the `uniform` cases decided by that stage (for the other predicates `uniform` is entirely stage A) |
| `stage_B`, `stage_Bx`, `stage_C` | the `near_degenerate` cases decided by that stage |
| `stage_D` | the cases of the `mixed_magnitudes` family (large and tiny coordinates, a tiny displacement away from degenerate) decided by the exact stage |
| `mix_easy` | 98% `uniform`, 2% `near_degenerate`, drawn independently per call |
| `mix_grid` | 93% `uniform`, 7% `degenerate_lattice` |
| `mix_surface` | 40% `uniform`, 60% `near_degenerate` |

The measured stage distribution of every workload (the manifest) is printed by
`bench_predicates --manifest` and stored in every result file under
`workloads`. It depends only on the generators and is the same for every
compiler tried. Percent of calls decided by each stage:

| predicate | workload | calls | candidates per call | A0 | A | B | Bx | C | D |
| --- | --- | --: | --: | --: | --: | --: | --: | --: | --: |
| orient2d | `uniform` | 2097152 | 1.00 | 44.5 | 55.5 | 0.0 | 0.0 | 0.0 | 0.0 |
| orient2d | `wide_exponents` | 2097152 | 1.00 | 44.4 | 52.2 | 0.1 | 0.0 | 2.6 | 0.8 |
| orient2d | `near_degenerate` | 524288 | 1.00 | 0.0 | 23.3 | 7.4 | 52.8 | 16.5 | 0.0 |
| orient2d | `degenerate_lattice` | 524288 | 1.00 | 11.9 | 0.0 | 0.0 | 88.1 | 0.0 | 0.0 |
| orient2d | `degenerate_53bit` | 524288 | 1.00 | 11.0 | 0.0 | 0.0 | 8.9 | 0.0 | 80.2 |
| orient2d | `stage_A0` | 2097152 | 2.25 | 100.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| orient2d | `stage_A` | 2097152 | 1.80 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| orient2d | `stage_B` | 524288 | 13.63 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 |
| orient2d | `stage_Bx` | 524288 | 1.89 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 |
| orient2d | `stage_C` | 524288 | 6.05 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 |
| orient2d | `stage_D` | 524288 | 5.15 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 |
| orient2d | `mix_easy` | 1048576 | 1.00 | 43.6 | 54.9 | 0.1 | 1.1 | 0.3 | 0.0 |
| orient2d | `mix_grid` | 1048576 | 1.00 | 42.1 | 51.7 | 0.0 | 6.2 | 0.0 | 0.0 |
| orient2d | `mix_surface` | 524288 | 1.00 | 17.8 | 36.2 | 4.4 | 31.6 | 10.0 | 0.0 |
| orient3d | `uniform` | 2097152 | 1.00 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| orient3d | `wide_exponents` | 1048576 | 1.00 | 0.0 | 94.8 | 0.2 | 0.0 | 4.2 | 0.8 |
| orient3d | `near_degenerate` | 65536 | 1.00 | 0.0 | 0.5 | 1.5 | 28.8 | 69.2 | 0.0 |
| orient3d | `degenerate_lattice` | 65536 | 1.00 | 0.0 | 0.0 | 0.9 | 99.1 | 0.0 | 0.0 |
| orient3d | `degenerate_53bit` | 32768 | 1.00 | 0.0 | 0.0 | 11.1 | 0.4 | 0.0 | 88.5 |
| orient3d | `stage_B` | 32768 | 65.83 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 |
| orient3d | `stage_Bx` | 65536 | 3.48 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 |
| orient3d | `stage_C` | 65536 | 1.44 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 |
| orient3d | `stage_D` | 32768 | 4.62 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 |
| orient3d | `mix_easy` | 1048576 | 1.00 | 0.0 | 98.0 | 0.0 | 0.6 | 1.4 | 0.0 |
| orient3d | `mix_grid` | 1048576 | 1.00 | 0.0 | 93.0 | 0.1 | 6.9 | 0.0 | 0.0 |
| orient3d | `mix_surface` | 131072 | 1.00 | 0.0 | 40.4 | 0.9 | 17.3 | 41.4 | 0.0 |
| incircle | `uniform` | 2097152 | 1.00 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| incircle | `wide_exponents` | 262144 | 1.00 | 0.0 | 84.6 | 0.5 | 0.0 | 10.9 | 4.1 |
| incircle | `near_degenerate` | 32768 | 1.00 | 0.0 | 8.8 | 8.5 | 33.3 | 49.3 | 0.0 |
| incircle | `degenerate_lattice` | 65536 | 1.00 | 0.0 | 0.0 | 23.2 | 76.8 | 0.0 | 0.0 |
| incircle | `degenerate_53bit` | 16384 | 1.00 | 0.0 | 0.0 | 33.2 | 17.9 | 0.0 | 48.9 |
| incircle | `stage_B` | 32768 | 11.87 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 |
| incircle | `stage_Bx` | 65536 | 2.99 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 |
| incircle | `stage_C` | 32768 | 2.04 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 |
| incircle | `stage_D` | 16384 | 1.02 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 |
| incircle | `mix_easy` | 524288 | 1.00 | 0.0 | 98.2 | 0.2 | 0.7 | 1.0 | 0.0 |
| incircle | `mix_grid` | 524288 | 1.00 | 0.0 | 93.0 | 1.6 | 5.4 | 0.0 | 0.0 |
| incircle | `mix_surface` | 32768 | 1.00 | 0.0 | 46.0 | 5.0 | 19.8 | 29.2 | 0.0 |
| insphere | `uniform` | 2097152 | 1.00 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| insphere | `wide_exponents` | 131072 | 1.00 | 0.0 | 93.5 | 0.5 | 0.0 | 5.6 | 0.4 |
| insphere | `near_degenerate` | 8192 | 1.00 | 0.0 | 0.4 | 2.0 | 30.7 | 66.8 | 0.0 |
| insphere | `degenerate_lattice` | 32768 | 1.00 | 0.0 | 0.0 | 19.4 | 80.6 | 0.0 | 0.0 |
| insphere | `degenerate_53bit` | 8192 | 1.00 | 0.0 | 0.0 | 8.4 | 3.4 | 0.0 | 88.3 |
| insphere | `stage_B` | 8192 | 55.76 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 | 0.0 |
| insphere | `stage_Bx` | 32768 | 3.12 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 | 0.0 |
| insphere | `stage_C` | 8192 | 1.52 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 | 0.0 |
| insphere | `stage_D` | 8192 | 1.43 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 100.0 |
| insphere | `mix_easy` | 262144 | 1.00 | 0.0 | 98.0 | 0.0 | 0.6 | 1.4 | 0.0 |
| insphere | `mix_grid` | 262144 | 1.00 | 0.0 | 93.0 | 1.3 | 5.7 | 0.0 | 0.0 |
| insphere | `mix_surface` | 16384 | 1.00 | 0.0 | 40.1 | 1.1 | 19.8 | 39.0 | 0.0 |

"Candidates per call" is how many inputs had to be drawn for each one kept by
the stage filter.

## Comparing two revisions

```sh
tools/compare_revs.py REV_A REV_B --cc CC --cxx CXX --target 'orient2d/*'
```

exports both revisions, builds each in Release with the same compiler, runs
them alternately in fresh processes (A B B A A B ...), and prints a Markdown
table for the pull request with, per workload, the ratio B/A of cycles per
call and a bootstrap 95% confidence interval. Because both sides generate
identical inputs, the ratio of a round is taken over the chunks that were kept
in both runs; the estimate is the median over rounds and the interval is the
percentile bootstrap of that median. If the two builds do not produce the same
inputs (the generators or the harness changed between the revisions), the tool
refuses to compare.

Two implementations in one build are compared with
`--build-dir-a build --build-dir-b build --impl-a reference --impl-b NAME`.

## The acceptance rule

Per workload, with r the ratio B/A and [lo, hi] its 95% interval:

| Verdict | Condition |
|---|---|
| faster | r <= 0.98 and hi < 0.99 |
| slower | hi >= 1.01 and lo > 1.00 |
| inconclusive | hi >= 1.01 and lo <= 1.00 (more rounds needed) |
| no difference | otherwise |

A pull request may claim a speedup when

1. the exactness suite passes and every benchmark checksum matches;
2. every workload it declares as its target (`--target`) is **faster**;
3. no other workload is slower or inconclusive, that is, none has an upper
   bound at or above 1.01. A slowdown it wants to accept anyway must be named
   and argued in the pull request;
4. the direction is confirmed with a second compiler (run the tool again with
   another `--cc`/`--cxx`).

Effects below these thresholds are neutral, however small their interval: on
branchy code a change of code layout alone moves the result by up to about
1.5%. Instruction counts are reported but are never the criterion.

The tool's own check: comparing a revision with itself must report no
difference on every workload.

## What limits the first filters

Measured on the Apple M4 while the input-domain guard was designed
(`src/filter_guard.h`); worth knowing before touching a first filter.

- The first filters are limited by two things at once: the four
  floating-point units, and the number of instructions the core takes in per
  cycle (about 8 here, loop of the harness included). `orient3d` and
  `incircle` sit on the first limit, `orient2d` on the second, `insphere` on
  both.
- So **one more floating-point operation in a first filter costs a quarter of
  a cycle**: 2.3% of `orient3d` for one extra comparison. A move from a
  floating-point register to an integer register counts as one, a store and
  an integer load do not.
- **Integer operations are free up to a budget** that differs per predicate:
  about 25 for `orient3d` and `incircle`, about 5 for `orient2d`, 45 to 60
  for `insphere`. Beyond it each costs about an eighth of a cycle. The guard
  of `orient3d` (4 coordinates) and of `incircle` (8) fits; testing the 15
  coordinates of `insphere` does not (+7% to +11%), which is why its guard
  reads the four lifted coordinates instead, and why it still costs 1% to 3%.
- Compilers turn a chain of integer comparisons of bit patterns into vector
  code, and move bits over from the floating-point registers that already
  hold the coordinates: both put the work back on the floating-point units
  (+23% on `orient3d`). The macros `SHEWCHUK_GUARD_FORGET_ORIGIN`,
  `SHEWCHUK_GUARD_KEEP_IN_INTEGER_REGISTER` and
  `SHEWCHUK_GUARD_THROUGH_MEMORY` exist to prevent that. They change code
  generation only.
- **A taken branch costs about a cycle** in a function this short. The first
  test of `orient2d` used to end in a conditional branch that was taken on
  the common path (to the `ret` behind the tail call of the slow path):
  5.0 cycles per call on `uniform`. Laid out so that the common path falls
  through to `ret` and the rare path branches away, the same instructions
  take 4.1 to 4.2. Nothing of the kind was found for the other three first
  filters, which the floating-point units limit: the same hint changed
  nothing for `orient3d` and `incircle` and made clang's `insphere` 5%
  slower (it vectorizes the filter differently).
- **How the compiler pairs scalar operations into two-lane instructions is
  not stable**, and it decides what the stages behind the first test cost.
  Stage B of `orient2d` in scalar source: 77 floating-point operations up to
  the exit of stage Bx with LLVM 22, 89 with Apple clang 21, 96 with GCC 16
  (which pairs nothing), and 86 to 96 again with both clangs after an
  unrelated change to the function. Written with the compiler's two-lane
  vector type it is 75 with both clangs. That is why `orient2dadapt()` is
  written with pairs.
- **A stack frame in the first slow stage is a hazard.** With LLVM 22,
  `orient2d` on mixtures (`mix_grid`, `mix_surface`) took a different number
  of cycles in every process: 8.6 to 11.7 per call on `mix_grid` for one
  binary, depending on where the stack happened to be (it moved with the
  size of the environment when address randomization was off), while the
  same function body from Apple clang took 8.65 every time. The two bodies
  have the same loads and stores and the same branches; they differ in how
  stage B is paired. `orient2dadapt()` now has no stack frame (no array, no
  saved register, no stack protector), and the variation is gone: 8.5 in
  every process. What exactly the processor did was not established.
- A branch that depends on the end of the floating-point chain and is taken
  rarely costs 30 to 70 cycles when it is mispredicted, not the 14 of the
  pipeline: everything fetched behind it in the meantime is thrown away. That
  is the cost of `orient2d`'s branch for two zero products
  (`mix_grid`, `degenerate_lattice`), which the 1996 code returns without a
  branch of its own. Deciding that case on the common path instead (each
  product has a factor whose two coordinates have equal bit patterns, read
  from memory into integer registers, combined with the first test into one
  condition) takes 13 to 18 more instructions per call: `uniform` 4.1 to 6.0
  cycles, and `mix_grid` itself 8.6 to 10.2. Rejected.

## The baseline

`bench/results/` holds the canonical measurement of the pristine reference
(built by `baseline/` with the locked floating-point flags), one file per
compiler. Regenerate with:

```sh
# Apple clang
cmake -S . -B build-bench-appleclang -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++
cmake --build build-bench-appleclang -j 10 --target bench_predicates
tools/bench_suite.py --build-dir build-bench-appleclang --runs 10 --overhead \
  --out bench/results/baseline-apple-m4-appleclang-21.json

# Homebrew LLVM
cmake -S . -B build-bench-llvm22 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/opt/homebrew/opt/llvm/bin/clang \
  -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++
cmake --build build-bench-llvm22 -j 10 --target bench_predicates
tools/bench_suite.py --build-dir build-bench-llvm22 --runs 10 --overhead \
  --out bench/results/baseline-apple-m4-llvm-22.json

# GCC
cmake -S . -B build-bench-gcc16 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/opt/homebrew/bin/gcc-16 -DCMAKE_CXX_COMPILER=/opt/homebrew/bin/g++-16
cmake --build build-bench-gcc16 -j 10 --target bench_predicates
tools/bench_suite.py --build-dir build-bench-gcc16 --runs 10 --overhead \
  --out bench/results/baseline-apple-m4-gcc-16.json

# All three side by side, as a Markdown table
tools/bench_table.py bench/results/baseline-apple-m4-*.json
```

The library is measured the same way with `--impl library` into
`bench/results/library-apple-m4-<compiler>.json` (same build directories, same
commands with `--impl library` added). The performance chart of the README
(`docs/img/performance-light.svg` and `performance-dark.svg`) and the table
below are generated from the two sets of files by `tools/readme_chart.py`;
the test `bench.readme_chart` fails if either disagrees with the files.
Cycles per call include the harness's loop (about 2 cycles, see
`--impl overhead`), so ratios on the cheapest workloads understate the
difference.

<!-- performance-table:begin -->
**Apple clang 21**, CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 34.2 → 4.1 (**8.3x**) | 34.9 → 5.5 (**6.4x**) | 55.9 → 39.1 (**1.4x**) | 219 → 76.2 (**2.9x**) |
| `orient3d` | 13.6 → 11.0 (**1.2x**) | 26.5 → 14.2 (**1.9x**) | 378 → 81.2 (**4.7x**) | 3,396 → 204 (**16.7x**) |
| `incircle` | 15.3 → 11.9 (**1.3x**) | 55.1 → 14.2 (**3.9x**) | 1,173 → 70.3 (**16.7x**) | 15,437 → 201 (**76.7x**) |
| `insphere` | 40.8 → 31.6 (**1.3x**) | 203 → 37.3 (**5.4x**) | 4,720 → 174 (**27.2x**) | 31,697 → 630 (**50.3x**) |

**GCC 16**, CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 44.3 → 4.2 (**10.5x**) | 45.1 → 5.6 (**8.1x**) | 58.0 → 38.9 (**1.5x**) | 225 → 112 (**2.0x**) |
| `orient3d` | 39.8 → 11.0 (**3.6x**) | 52.0 → 14.7 (**3.5x**) | 371 → 100 (**3.7x**) | 3,421 → 239 (**14.3x**) |
| `incircle` | 39.8 → 12.1 (**3.3x**) | 78.9 → 15.2 (**5.2x**) | 1,143 → 85.8 (**13.3x**) | 15,749 → 257 (**61.3x**) |
| `insphere` | 70.8 → 32.9 (**2.2x**) | 235 → 38.9 (**6.0x**) | 4,812 → 195 (**24.6x**) | 32,409 → 722 (**44.9x**) |
<!-- performance-table:end -->

Each number is the median of 10 fresh processes; `cycles_cv_percent` in the
files is the run-to-run variation of the same binary, the harness's noise
floor, and the `context` of each file records the load average during the
run. `bench_suite.py` refuses to write a file if, for some benchmark, fewer
than 6 of the 10 runs were valid. Regenerate the files on a quiet machine
whenever the harness, the generators, the compilers or the machine change;
every earlier number is then retired.

The committed files were taken at a load average of 3 to 6 (the machine was
shared; it rose to 12 by the end of the GCC run of the library). Their
run-to-run variation of cycles per call is 0.2% in the median over the 50
benchmarks. Its maximum is about 1% for the 1996 code and 3% to 17% for the
library, in each case on the 4-cycle `orient2d` rows `stage_A0` and
`stage_A`, where one disturbed process out of ten is enough; the medians of
those rows are within 0.5% of their minima. On a busier machine expect more
discarded chunks and a wider spread; `bench_suite.py` prints both.

## x86-64

There is no x86-64 machine behind this project. Its x86-64 numbers come from
GitHub-hosted runners, measured by `.github/workflows/bench.yml` (started by
hand; it gates nothing). A hosted runner is no benchmark machine: a virtual
machine with four virtual CPUs on a shared host, whose processor is whatever
the job happens to get. What can be trusted there has to be earned by the
method, so this section gives the method, the numbers, and how far each kind
of number goes.

### Method

- **Ratios within a round, not times.** A job builds the harness with one
  compiler twice, for the baseline target (`-march=x86-64`, which is also
  both compilers' default) and for `-march=x86-64-v3`, the two targets CI
  tests. `tools/bench_rounds.py` then runs
  four sides, the 1996 code and the library of each build, once per round:
  each in a fresh process, on identical inputs, pinned to one CPU, in an
  order that rotates from round to round, for 20 rounds (16 in the first
  run). Per benchmark and round it keeps the time per call of every side
  over the chunks kept in all of them. The result of a job is the median
  over its rounds of the ratio of two sides, with the distribution-free 95%
  interval of that median (two order statistics; no assumption about the
  distribution, no random numbers). Whatever the machine does to all sides
  alike (a slow host, a busy neighbour, the clock frequency of the hour)
  cancels in the ratio.
- **One job is one runner.** What a job finds holds for the machine it got.
  The workflow was therefore run several times, and a cell of the tables
  below is the median of the jobs' results with the smallest and the
  largest next to it.
- **Cycles where the runner has them.** The Linux harness counts user-mode
  cycles with `perf_event_open`. The runner image forbids that
  (`kernel.perf_event_paranoid` is 4, "Permission denied"), so the workflow
  lowers the setting to 1. What happens then depends on the host. The
  x86-64 runners on Azure (Hyper-V; every AMD EPYC and the Xeon Platinum
  8370C) have no performance-monitoring unit: the call fails with "No such
  file or directory", and the harness measures wall-clock nanoseconds
  (clock source `tsc`, 20 ns per reading) and says so in every output. The
  x86-64 runners on AWS (KVM; the Xeon 6975P-C) and the arm64 runners
  (Azure, Neoverse-N2) have one, and those runs are measured in cycles:
  the first real numbers of the Linux counter path. A ratio is taken in
  cycles where the run has them and in nanoseconds elsewhere; where a run
  has both, the two ratios are compared below.
- **Everything is recorded.** The result file of a job carries the
  processor (model, family, stepping, microcode revision, which Hyper-V
  hides as `0xffffffff`), the kernel, the runner image, the compiler and its
  flags, the revision, the counter backend and the per-call value of every
  side in every round. The complete output of every process, with its
  per-chunk counts, is in the workflow's artifact (`raw/`).
- **A self-check.** With its `self_check` input the workflow measures every
  binary against itself, as two sides: what the method reports where there
  is nothing to find.
- **A second kind of machine.** The same workflow runs on hosted arm64
  runners, with one target. They are independent of the Apple M4 this page
  otherwise rests on, and they do have a counter.

### Results

Regenerated from `bench/results/paired-github-hosted-*.json` and
`selfcheck-github-hosted-*.json` by `tools/hosted_table.py`; the test
`bench.hosted_table` fails if this page or the README's sentence about
x86-64 disagrees with the files. `tools/hosted_table.py --all` prints every
workload of every run with its interval.

<!-- hosted-table:begin -->
| run | job | processor | kernel | runner image | compiler | revision | measured | rounds |
|---|---|---|---|---|---|---|---|--:|
| 46741964535 | x86-64 gcc | Intel Xeon Platinum 8370C @ 2.80GHz | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | GCC 15.2.0 | a9412a6† | wall-clock time | 16 |
| 46745034396 | x86-64 gcc | Intel Xeon 6975P-C | 7.0.0-1018-aws | ubuntu26 20261122.9.1 | GCC 15.2.0 | 2cee4c3† | CPU cycles | 20 |
| 46747837052 | x86-64 gcc | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | GCC 15.2.0 | 2cee4c3† | wall-clock time | 20 |
| 46750841862 | x86-64 gcc | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | GCC 15.2.0 | 2cee4c3† | wall-clock time | 20 |
| 46753963513 | x86-64 gcc | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | GCC 15.2.0 | 2cee4c3† | wall-clock time | 20 |
| 46756522285 | x86-64 gcc | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | GCC 15.2.0 | 784c2b6 | wall-clock time | 20 |
| 46745034396 | x86-64 clang | Intel Xeon 6975P-C | 7.0.0-1018-aws | ubuntu26 20261122.9.1 | clang 21.1.8 | 2cee4c3† | CPU cycles | 20 |
| 46747837052 | x86-64 clang | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | clang 21.1.8 | 2cee4c3† | wall-clock time | 20 |
| 46750841862 | x86-64 clang | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | clang 21.1.8 | 2cee4c3† | wall-clock time | 20 |
| 46753963513 | x86-64 clang | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | clang 21.1.8 | 2cee4c3† | wall-clock time | 20 |
| 46756522285 | x86-64 clang | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | clang 21.1.8 | 784c2b6 | wall-clock time | 20 |
| 46745034396 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | GCC 15.2.0 | 2cee4c3† | CPU cycles | 20 |
| 46747837052 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 2cee4c3† | CPU cycles | 20 |
| 46750841862 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | GCC 15.2.0 | 2cee4c3† | CPU cycles | 20 |
| 46753963513 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | GCC 15.2.0 | 2cee4c3† | CPU cycles | 20 |
| 46756522285 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | GCC 15.2.0 | 784c2b6 | CPU cycles | 20 |
| 46745034396 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | clang 21.1.8 | 2cee4c3† | CPU cycles | 20 |
| 46747837052 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 2cee4c3† | CPU cycles | 20 |
| 46750841862 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 2cee4c3† | CPU cycles | 20 |
| 46753963513 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 2cee4c3† | CPU cycles | 20 |
| 46756522285 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 784c2b6 | CPU cycles | 20 |
| 46749824518 | x86-64 gcc, self-check | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | GCC 15.2.0 | 2cee4c3† | wall-clock time | 20 |
| 46749824518 | x86-64 clang, self-check | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261122.9.1 | clang 21.1.8 | 2cee4c3† | wall-clock time | 20 |
| 46749824518 | arm64 gcc, self-check | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | GCC 15.2.0 | 2cee4c3† | CPU cycles | 20 |
| 46749824518 | arm64 clang, self-check | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261122.195.1 | clang 21.1.8 | 2cee4c3† | CPU cycles | 20 |

† the harness recorded the checkout as modified when it was built.

#### x86-64

**x86-64, GCC 15** (6 runners: 2 on AMD EPYC 9V74 80-Core, 1 on AMD EPYC 7763 64-Core, 1 on AMD EPYC 9V45 96-Core, 1 on Intel Xeon 6975P-C, 1 on Intel Xeon Platinum 8370C @ 2.80GHz): time per call of the 1996 code over that of this library, as **median** (smallest–largest) over the runners.

| | target | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|---|--:|--:|--:|--:|
| `orient2d` | `x86-64` | **5.6x** (4.9–8.5) | **4.9x** (4.3–6.7) | **1.39x** (1.22–1.44) | **1.39x** (1.26–1.41) |
|  | `x86-64-v3` | **6.2x** (4.9–7.3) | **5.2x** (4.3–6.1) | **1.46x** (1.28–1.48) | **1.49x** (1.39–1.52) |
| `orient3d` | `x86-64` | **3.1x** (2.1–3.8) | **3.2x** (2.4–3.8) | **3.5x** (3.1–3.6) | **9.3x** (8.4–10.2) |
|  | `x86-64-v3` | **2.8x** (2.0–3.6) | **3.0x** (2.3–3.5) | **3.5x** (3.2–3.5) | **9.8x** (8.7–9.9) |
| `incircle` | `x86-64` | **2.2x** (1.76–2.9) | **3.7x** (3.1–4.6) | **10.7x** (9.5–11.5) | **42.1x** (35.2–51.7) |
|  | `x86-64-v3` | **2.2x** (1.73–2.8) | **3.7x** (3.1–4.6) | **10.1x** (9.2–11.1) | **40.3x** (31.4–51.3) |
| `insphere` | `x86-64` | **1.87x** (1.74–2.2) | **4.9x** (4.5–6.0) | **19.6x** (16.4–23.3) | **24.3x** (23.1–30.2) |
|  | `x86-64-v3` | **1.60x** (1.58–2.1) | **4.6x** (4.2–6.1) | **20.0x** (15.1–23.2) | **21.1x** (19.4–28.9) |

**x86-64, clang 21** (5 runners: 2 on AMD EPYC 7763 64-Core, 1 on AMD EPYC 9V45 96-Core, 1 on AMD EPYC 9V74 80-Core, 1 on Intel Xeon 6975P-C): time per call of the 1996 code over that of this library, as **median** (smallest–largest) over the runners.

| | target | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|---|--:|--:|--:|--:|
| `orient2d` | `x86-64` | **6.6x** (5.2–8.8) | **5.6x** (5.1–7.4) | **1.49x** (1.38–1.50) | **1.91x** (1.77–2.2) |
|  | `x86-64-v3` | **6.4x** (5.4–8.7) | **5.3x** (5.2–7.5) | **1.47x** (1.37–1.48) | **1.25x** (1.24–1.36) |
| `orient3d` | `x86-64` | **2.7x** (2.3–4.1) | **2.8x** (2.2–4.0) | **3.6x** (3.4–3.9) | **13.8x** (12.6–15.6) |
|  | `x86-64-v3` | **2.7x** (2.2–3.8) | **2.8x** (2.5–3.7) | **3.4x** (3.3–3.8) | **14.3x** (13.3–15.2) |
| `incircle` | `x86-64` | **2.3x** (1.92–3.2) | **3.8x** (3.3–5.1) | **11.5x** (11.1–14.3) | **54.2x** (47.8–69.1) |
|  | `x86-64-v3` | **1.66x** (1.54–2.3) | **3.0x** (2.7–3.9) | **11.1x** (11.0–13.3) | **55.9x** (53.9–67.7) |
| `insphere` | `x86-64` | **1.72x** (1.58–2.4) | **4.7x** (4.6–6.4) | **22.1x** (20.9–25.7) | **33.1x** (31.3–36.9) |
|  | `x86-64-v3` | **1.77x** (1.74–2.3) | **5.3x** (5.0–6.8) | **20.0x** (18.9–22.4) | **32.5x** (32.1–34.6) |

**x86-64, GCC 15, Intel Xeon 6975P-C** (1 runner), CPU cycles per call, 1996 code → this library, built for `x86-64`:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 48.8 → 9.0 (**5.4x**) | 50.1 → 10.1 (**5.0x**) | 71.7 → 52.8 (**1.36x**) | 302 → 240 (**1.26x**) |
| `orient3d` | 58.6 → 23.0 (**2.5x**) | 74.3 → 25.8 (**2.9x**) | 472 → 151 (**3.1x**) | 4,887 → 479 (**10.2x**) |
| `incircle` | 55.7 → 28.1 (**1.98x**) | 99.1 → 29.3 (**3.4x**) | 1,385 → 145 (**9.5x**) | 20,325 → 516 (**39.4x**) |
| `insphere` | 102 → 55.7 (**1.83x**) | 306 → 66.2 (**4.6x**) | 6,093 → 340 (**17.9x**) | 43,095 → 1,428 (**30.2x**) |

**x86-64, clang 21, Intel Xeon 6975P-C** (1 runner), CPU cycles per call, 1996 code → this library, built for `x86-64`:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 49.1 → 9.4 (**5.2x**) | 50.4 → 10.0 (**5.1x**) | 66.2 → 48.0 (**1.38x**) | 287 → 150 (**1.91x**) |
| `orient3d` | 55.8 → 24.0 (**2.3x**) | 70.6 → 32.2 (**2.2x**) | 483 → 133 (**3.6x**) | 4,656 → 310 (**15.0x**) |
| `incircle` | 55.7 → 29.1 (**1.92x**) | 99.3 → 30.3 (**3.3x**) | 1,386 → 125 (**11.1x**) | 19,580 → 410 (**47.8x**) |
| `insphere` | 104 → 66.1 (**1.58x**) | 303 → 66.4 (**4.6x**) | 5,916 → 268 (**22.1x**) | 40,421 → 1,292 (**31.3x**) |

**x86-64, all workloads** (200 rows: every workload, compiler and target).
The library is faster than the 1996 code in every row on every runner; the smallest ratio of any run is 1.10x (`orient2d` `degenerate_53bit`, clang 21, `x86-64-v3`).

- Within one run, the 95% interval of a ratio is ± median 0.4%, nine in ten below 1.8%, largest 12% (`orient2d` `stage_A0`, clang 21, `x86-64-v3`).
- On the runners with a cycle counter, the ratio of wall-clock times of the same rounds differs from the ratio of cycles by median 0.3%, nine in ten below 1.0%, largest 1.8% (`orient2d` `uniform`, clang 21, `x86-64`).
- A ratio, between runners with the same processor model (largest over smallest, minus one): median 0.2%, nine in ten below 0.9%, largest 2.6% (`orient2d` `uniform`, clang 21, `x86-64-v3`).
- A ratio, between all runners of a compiler (5 processor models): median 27%, nine in ten below 61%, largest 102% (`insphere` `stage_B`, GCC 15, `x86-64-v3`).
- Nanoseconds per call, between runners with the same processor model (largest over smallest, minus one): median 0.9%, nine in ten below 2.9%, largest 4.5% (1996 code, `incircle` `mix_easy`, GCC 15, `x86-64`).
- Nanoseconds per call, between all runners of a compiler: median 62%, nine in ten below 105%, largest 211% (library, `insphere` `stage_B`, GCC 15, `x86-64-v3`).
- Self-check (run 46749824518: clang 21 on AMD EPYC 7763 64-Core; GCC 15 on AMD EPYC 9V74 80-Core): every binary measured against itself as two sides. Of 200 ratios that should be 1, the distance from 1 is median 0.1%, nine in ten below 0.3%, largest 0.7% (library, `orient2d` `uniform`, clang 21, AMD EPYC 7763 64-Core). The 95% interval of 7 of them does not contain 1; of intervals that keep their promise, at most 10 would not.

**GCC 15**: time per call of this library built for `x86-64` over its time built for `x86-64-v3` (above 1: the `x86-64-v3` build is faster), median (smallest–largest) over the runners. Over all 50 workloads the library ranges from 0.93x (`insphere` `stage_D`) to 1.10x (`orient2d` `near_degenerate`), the 1996 code from 0.97x (`orient2d` `stage_D`) to 1.18x (`insphere` `uniform`).

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 1.04x (0.89–1.17) | 1.05x (0.94–1.10) | 1.07x (1.02–1.08) | 1.04x (1.04–1.06) |
| `orient3d` | 1.05x (1.02–1.08) | 1.03x (1.01–1.06) | 1.03x (1.01–1.08) | 1.06x (1.02–1.16) |
| `incircle` | 1.08x (1.03–1.09) | 1.06x (1.03–1.10) | 0.98x (0.98–0.99) | 1.00x (0.98–1.03) |
| `insphere` | 1.01x (0.98–1.10) | 1.02x (1.00–1.10) | 1.03x (1.01–1.23) | 0.93x (0.88–1.01) |

**clang 21**: time per call of this library built for `x86-64` over its time built for `x86-64-v3` (above 1: the `x86-64-v3` build is faster), median (smallest–largest) over the runners. Over all 50 workloads the library ranges from 0.70x (`orient2d` `stage_D`) to 1.33x (`insphere` `uniform`), the 1996 code from 1.01x (`orient2d` `stage_A0`) to 1.32x (`insphere` `uniform`).

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 1.00x (0.99–1.02) | 1.01x (1.00–1.01) | 1.03x (0.98–1.04) | 0.70x (0.65–0.77) |
| `orient3d` | 1.05x (0.96–1.08) | 1.08x (1.01–1.18) | 1.09x (0.97–1.09) | 1.08x (1.00–1.09) |
| `incircle` | 0.80x (0.73–0.92) | 0.82x (0.77–0.94) | 1.01x (0.96–1.03) | 1.03x (0.99–1.19) |
| `insphere` | 1.33x (1.24–1.34) | 1.20x (1.17–1.28) | 0.93x (0.90–0.95) | 1.02x (0.98–1.03) |

#### arm64

**arm64, GCC 15, Neoverse-N2** (5 runners), CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 35.4 → 9.1 (**3.9x**) | 36.6 → 10.5 (**3.5x**) | 63.6 → 47.3 (**1.34x**) | 314 → 200 (**1.57x**) |
| `orient3d` | 51.0 → 25.1 (**2.0x**) | 64.5 → 29.0 (**2.2x**) | 425 → 141 (**3.0x**) | 3,553 → 382 (**9.3x**) |
| `incircle` | 49.7 → 27.5 (**1.80x**) | 87.8 → 30.6 (**2.9x**) | 1,152 → 118 (**9.7x**) | 15,118 → 432 (**35.0x**) |
| `insphere` | 116 → 76.6 (**1.52x**) | 281 → 85.1 (**3.3x**) | 4,900 → 316 (**15.5x**) | 32,432 → 1,302 (**24.9x**) |

**arm64, clang 21, Neoverse-N2** (5 runners), CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 28.8 → 8.8 (**3.3x**) | 30.1 → 10.3 (**2.9x**) | 58.9 → 47.3 (**1.25x**) | 332 → 174 (**1.91x**) |
| `orient3d` | 32.5 → 25.7 (**1.27x**) | 45.9 → 30.7 (**1.49x**) | 418 → 169 (**2.5x**) | 3,542 → 411 (**8.6x**) |
| `incircle` | 35.8 → 26.8 (**1.33x**) | 74.7 → 29.8 (**2.5x**) | 1,169 → 111 (**10.5x**) | 14,990 → 403 (**37.2x**) |
| `insphere` | 110 → 76.4 (**1.45x**) | 274 → 84.6 (**3.2x**) | 4,862 → 323 (**15.0x**) | 32,040 → 1,254 (**25.5x**) |

**arm64, all workloads** (100 rows: every workload, compiler and target).
The library is faster than the 1996 code in every row on every runner; the smallest ratio of any run is 1.11x (`orient2d` `degenerate_lattice`, clang 21, `arm64`).

- Within one run, the 95% interval of a ratio is ± median 0.1%, nine in ten below 0.4%, largest 2.9% (`orient2d` `stage_A0`, GCC 15, `arm64`).
- On the runners with a cycle counter, the ratio of wall-clock times of the same rounds differs from the ratio of cycles by median 0.2%, nine in ten below 0.6%, largest 2.1% (`orient2d` `mix_easy`, clang 21, `arm64`).
- A ratio, between runners with the same processor model (largest over smallest, minus one): median 0.1%, nine in ten below 1.2%, largest 2.8% (`orient2d` `stage_A0`, GCC 15, `arm64`).
- Cycles per call, between runners with the same processor model (largest over smallest, minus one): median 0.1%, nine in ten below 0.5%, largest 3.4% (library, `orient2d` `stage_A0`, GCC 15, `arm64`).
- Nanoseconds per call, between runners with the same processor model (largest over smallest, minus one): median 0.4%, nine in ten below 0.8%, largest 3.6% (library, `orient2d` `stage_A0`, GCC 15, `arm64`).
- Self-check (run 46749824518: clang 21 on Neoverse-N2; GCC 15 on Neoverse-N2): every binary measured against itself as two sides. Of 200 ratios that should be 1, the distance from 1 is median 0.0%, nine in ten below 0.1%, largest 0.3% (library, `orient2d` `stage_A0`, clang 21, Neoverse-N2). The 95% interval of 11 of them does not contain 1; of intervals that keep their promise, at most 10 would not.
<!-- hosted-table:end -->

### What can be quoted

- **That the library is faster than the 1996 code on x86-64, and roughly by
  how much: yes.** Every cell is a ratio measured inside single runners,
  the self-check finds nothing where there is nothing (largest deviation
  0.7%), and no row of any run has the library slower. Quote a cell with
  its range, or as "about" its median. A ratio to two digits is a statement
  about one processor model: between the five models seen it moves by a
  quarter in the median and by a factor of two in the worst rows, while one
  run resolves it to half a percent and a second runner with the same model
  reproduces it within 3%. The differences between processors are real, not
  noise (`tools/hosted_table.py --all` lists every run).
- **A ratio for a named processor: yes, as seen once or twice.** Two pairs
  of model and compiler were measured on two runners (EPYC 9V74 with GCC,
  EPYC 7763 with clang); every other pair rests on one runner.
- **Cycles per call on x86-64: for the Xeon 6975P-C only, and unconfirmed.**
  One runner per compiler had a counter. On arm64 five runners per compiler
  agree within 0.5% on nine rows in ten and within 3.4% on the worst
  (`orient2d` `stage_A0`), so the Neoverse-N2 tables can be quoted as they
  stand.
- **Nanoseconds per call: not as a property of x86-64.** The same binary on
  the same workload differs by more than half between runners in the
  median and by a factor of three in the worst row, and by up to 4.5%
  between two runners with the same processor model.
- **GCC against clang: only through their ratios.** The two compilers'
  jobs are different runners, mostly with different processors.
- **Small differences: no.** The acceptance rule of this page still needs
  cycles on a machine under control. Hosted runners are good for the
  picture, not for deciding whether a change of 2% is real: a second
  runner of the same model reproduces a ratio only within 3%, and on arm64,
  where the intervals are narrowest, those of the self-check miss 1 in 11
  of 200 cases, one more than a 95% interval may.
- **Rows to read with care.** The rows that cost a few nanoseconds,
  `orient2d` `stage_A0` and `stage_A`, vary from process to process (as on
  the Apple M4): their interval within a run reaches ±12%, where the
  typical row has ±0.4%. No row had to be dropped: every benchmark has all
  its rounds, and all its chunks, in every run.

The committed runs were built from the revisions in the first table, which
differ only in the workflow file: the library, the 1996 code, the harness
and the generators are the same in all of them. The mark † there is an
artefact of the workflow, not of the sources: until run 46756522285 it
created its output directory inside the checkout before building, which the
harness (it asks `git status`) records as a modified checkout. That run
writes to an ignored directory and has no mark. The per-round values are in
the committed files; the per-chunk counts behind them exist only in the
workflow artifacts, which GitHub deletes after 90 days.

### x86-64-v3

Both builds of a job run in the same rounds on the same runner, so the
comparison between the baseline target and `x86-64-v3` is as sharp as the
main one. Nothing here uses fused multiply-add: contraction is off in every
build. The numbers are the ratio of the tables above, time built for
`x86-64` over time built for `x86-64-v3`, per runner (every workload:
`tools/hosted_table.py --all`):

- **GCC 15: mostly a small gain.** The library's ratio is between 1.00 and
  1.10 for two thirds of all rows and runners (median 1.03). Below 1 on
  several runners: `orient3d` `wide_exponents` (0.92 to 0.94 on five of
  six) and `insphere` `stage_D` (0.88 to 0.89 on the EPYC 9V74 and 7763).
  One processor gains much more than the others: on the EPYC 7763 the
  integer stage of `insphere` (the near-degenerate rows) reaches 1.25,
  elsewhere 1.00 to 1.06 (with the exception in the last point).
- **clang 21: large, in both directions, on every processor.** The first
  filter of `insphere` gains (`uniform`: 1.24 to 1.34). The exact stage of
  `orient2d` loses (`stage_D`, `degenerate_53bit`: 0.65 to 0.82), and so do
  the first filter of `incircle` (`uniform`: 0.73 to 0.92) and the integer
  stage of `insphere` (the near-degenerate rows: 0.84 to 0.93).
- **One runner, GCC, unexplained.** On the Xeon Platinum 8370C three rows
  are much slower with `x86-64-v3` and vary from process to process where
  the baseline build does not: the library's `insphere` `stage_B` (0.66)
  and `orient2d` `wide_exponents` (0.74), and the 1996 code's `orient2d`
  `degenerate_53bit` (0.78). No other processor shows it.

So `x86-64-v3` is not a uniform gain for this code, and with clang it costs
the library a fifth to a third of the speed of `orient2d`'s exact stage.
Whether a build for newer processors should be selected at all is a
separate question, which these numbers inform but do not settle.

### Reproducing

```sh
gh workflow run bench.yml                 # on GitHub: Actions, "Benchmark on hosted runners"
gh workflow run bench.yml -f self_check=true
gh run download RUN --dir runs/RUN        # one directory per job
cp runs/RUN/*/*-github-hosted-*.json bench/results/
tools/hosted_table.py                     # rewrites the tables above
tools/hosted_table.py --readme            # the sentence for README.md
```

A run takes four jobs of at most 30 minutes (two compilers on x86-64 and on
arm64). A new run is a new set of runners: it adds rows to the first table
and widens or confirms the ranges. `tools/hosted_table.py --dir
runs/RUN/JOB` prints the tables of one job without touching anything.
Locally, the same measurement is

```sh
tools/bench_rounds.py --side reference build reference --side library build library \
  --ratio reference library --rounds 20 --out paired.json
```

## Comparators

Other exact implementations, measured with this harness under the same
protocol: same compiler and `-O3`, same never-repeated inputs, same call
through a function pointer into separately compiled code. What they are,
their pinned versions, licenses and flags, their exactness results and the
caveats of the comparison are in [comparators.md](comparators.md); read its
"Fairness" section before quoting a number from here.

<!-- comparator-table:begin -->
**Apple clang 21**, CPU cycles per call:

| predicate | workload | 1996 | this library | Indirect_Predicates | Geogram PCK | CGAL EPICK | GeometricPredicates | GMP rationals |
|---|---|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 34.2 | **4.1** | **4.1** | 43.9 | 27.8 | 25.5 | 9,151 |
| `orient2d` | `mix_easy` | 34.9 | **5.5** | 5.8 | 48.6 | 37.9 | 26.6 | 9,298 |
| `orient2d` | `mix_surface` | 55.9 | **39.1** | 45.8 | 161 | 313 | 54.8 | 9,406 |
| `orient2d` | `stage_D` | 219 | **76.2** | 260 | 313 | 662 | 153 | 10,750 |
| `orient2d` | `wide_exponents` | 38.9 | 8.8 | **6.4** | 166 | 73.0 | 30.6 | 12,960 |
| `orient3d` | `uniform` | 13.6 | **11.0** | 11.1 | 56.3 | 65.3 | 19.1 | 36,217 |
| `orient3d` | `mix_easy` | 26.5 | **14.2** | 22.6 | 77.5 | 103 | 29.9 | 36,290 |
| `orient3d` | `mix_surface` | 378 | **81.2** | 331 | 651 | 1,154 | 334 | 36,186 |
| `orient3d` | `stage_D` | 3,396 | **204** | 2,871 | 1,951 | 2,090 | 3,931† | 39,451 |
| `orient3d` | `wide_exponents` | 107 | **52.2** | 77.2 | 2,192 | 278 | 126† | 50,619 |
| `incircle` | `uniform` | 15.3 | 11.9 | 16.1 | 96.0‡ | 53.4 | **11.5** | 46,249 |
| `incircle` | `mix_easy` | 55.1 | **14.2** | 76.0 | 273‡ | 79.1 | 50.7 | 46,664 |
| `incircle` | `mix_surface` | 1,173 | **70.3** | 1,721 | 5,206‡ | 750 | 1,094 | 46,611 |
| `incircle` | `stage_D` | 15,437 | **201** | 8,641 | 30,203‡ | 1,635 | 8,603 | 52,710 |
| `incircle` | `wide_exponents` | 1,726 | **145** | 22,302 | 147,149‡ | 333 | 722 | 60,621 |
| `insphere` | `uniform` | 40.8 | 31.6 | **28.7** | 53.1‡ | 96.3 | 35.9 | 203,726 |
| `insphere` | `mix_easy` | 203 | **37.3** | 157 | 212‡ | 180 | 211 | 205,021 |
| `insphere` | `mix_surface` | 4,720 | **174** | 3,741 | 4,565‡ | 2,400 | 5,079 | 204,018 |
| `insphere` | `stage_D` | 31,697 | **630** | 6,441 | 17,858‡ | 5,933 | 34,604 | 218,368 |
| `insphere` | `wide_exponents` | 853 | **131** | 7,888 | 22,306‡ | 745 | 931 | 250,512 |

**GCC 16**, CPU cycles per call:

| predicate | workload | 1996 | this library | Indirect_Predicates | Geogram PCK | CGAL EPICK | GeometricPredicates | GMP rationals |
|---|---|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 44.3 | **4.2** | 5.0 | 40.7 | 29.4 | 25.4 | 9,490 |
| `orient2d` | `mix_easy` | 45.1 | **5.6** | 6.4 | 45.4 | 38.2 | 26.2 | 9,497 |
| `orient2d` | `mix_surface` | 58.0 | **38.9** | 45.7 | 158 | 280 | 50.1 | 9,590 |
| `orient2d` | `stage_D` | 225 | **112** | 191 | 316 | 570 | 143 | 10,867 |
| `orient2d` | `wide_exponents` | 49.7 | 9.4 | **6.9** | 168 | 69.0 | 29.6 | 13,189 |
| `orient3d` | `uniform` | 39.8 | **11.0** | 11.1 | 54.3 | 61.2 | 15.2 | 37,278 |
| `orient3d` | `mix_easy` | 52.0 | **14.7** | 22.1 | 74.7 | 96.1 | 24.6 | 37,232 |
| `orient3d` | `mix_surface` | 371 | **100** | 311 | 631 | 1,075 | 296 | 37,275 |
| `orient3d` | `stage_D` | 3,421 | **239** | 4,068 | 1,977 | 1,889 | 3,682† | 40,374 |
| `orient3d` | `wide_exponents` | 133 | **52.6** | 88.4 | 2,246 | 262 | 102† | 51,983 |
| `incircle` | `uniform` | 39.8 | **12.1** | 39.8 | 81.3‡ | 39.1 | 16.4 | 47,465 |
| `incircle` | `mix_easy` | 78.9 | **15.2** | 87.3 | 263‡ | 61.1 | 52.0 | 47,664 |
| `incircle` | `mix_surface` | 1,143 | **85.8** | 1,354 | 5,285‡ | 671 | 1,018 | 47,745 |
| `incircle` | `stage_D` | 15,749 | **257** | 7,633 | 31,363‡ | 1,533 | 7,627 | 53,305 |
| `incircle` | `wide_exponents` | 1,758 | **154** | 18,978 | 152,996‡ | 290 | 652 | 61,596 |
| `insphere` | `uniform` | 70.8 | **32.9** | 59.0 | 56.1‡ | 80.1 | 33.9 | 210,198 |
| `insphere` | `mix_easy` | 235 | **38.9** | 252 | 215‡ | 167 | 193 | 209,356 |
| `insphere` | `mix_surface` | 4,812 | **195** | 5,607 | 4,594‡ | 2,499 | 4,646 | 209,920 |
| `insphere` | `stage_D` | 32,409 | **722** | 9,486 | 18,318‡ | 5,907 | 31,344 | 222,115 |
| `insphere` | `wide_exponents` | 900 | **138** | 10,982 | 23,240‡ | 729 | 852 | 255,923 |
<!-- comparator-table:end -->

† the comparator's sign checksum differs from the reference's on this
workload: it returned wrong signs. ‡ the comparator answers a different
question by design (Geogram's in-circle and in-sphere tests break ties
symbolically and use other orientation conventions), so no checksum is
compared. Bold: the fastest of the row among the entries whose signs were
checked. Medians of 10 fresh processes; every number includes the harness's
loop and call (about 2 to 3 cycles).

The table and the chart at the top of this page
(`docs/img/comparators-light.svg` and `comparators-dark.svg`) are generated
by `tools/comparator_table.py` from
`bench/results/<name>-apple-m4-<compiler>.json`, and the test
`bench.comparator_table` fails if this page, the chart and the files
disagree.
`tools/comparator_table.py --losses` lists every benchmark, of all
workloads, on which a comparator is faster than the library. Regenerate a
file with the build directories of the next section configured with
`-DSHEWCHUK_BUILD_COMPARATORS=ON`:

```sh
tools/bench_suite.py --build-dir build-bench-appleclang --impl indirect --runs 10 \
  --out bench/results/indirect-apple-m4-appleclang-21.json
# gmp_rational: add --scale 0.05 (a full pass takes seven minutes)
```

## Adding an implementation

Add one entry to the table in `tests/implementations.cpp`. The same entry
makes it available to the exactness drivers and to `bench_predicates --impl`.

## In CI

CI builds the harness and runs `bench.smoke`, `bench.smoke_wall_clock`,
`bench.suite_smoke`, `bench.compare_smoke` and `bench.rounds_smoke` at a tiny
scale. They show that the code runs on every platform, including the
wall-clock fallback. `bench.readme_chart`, `bench.comparator_table` and
`bench.hosted_table` check that the generated charts and tables agree with
the committed result files. Nothing in CI judges performance; the workflow
of the [x86-64](#x86-64) section is separate and started by hand.
