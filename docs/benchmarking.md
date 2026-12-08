# Benchmarking

How speed is measured in this project, and the rule a change must pass to be
called faster. Exactness comes first and is covered in [testing.md](testing.md).

<p>
<picture>
  <source media="(prefers-color-scheme: dark) and (min-width: 840px)" srcset="img/comparators-dark.svg" width="872">
  <source media="(prefers-color-scheme: light) and (min-width: 840px)" srcset="img/comparators-light.svg" width="872">
  <source media="(prefers-color-scheme: dark)" srcset="img/comparators-narrow-dark.svg" width="332">
  <source media="(prefers-color-scheme: light)" srcset="img/comparators-narrow-light.svg" width="332">
  <img src="img/comparators-light.svg" width="872"
       alt="Bar chart: this library, Indirect_Predicates, Geogram PCK, CGAL EPICK and GeometricPredicates, each as times faster or slower than the 1996 code, per predicate and workload. The numbers are in the table of the Comparators section.">
</picture>
</p>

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
tools/placement_scan.py --build-dir build --pred all         # the same code at other link addresses
tools/placement_functions.py --build-dir build --only shewchuk_orient3d --pads 0:1024:256   # one function moved
tools/stack_scan.py --build-dir build --stack-offset 0:64:16 --path 8,13   # the same program with its stack elsewhere
```

Useful options of `bench_predicates`: `--impl NAME`, `--pred LIST`,
`--workload LIST`, `--scale F` (fewer or more calls), `--latency`,
`--wall-clock`, `--manifest`, and `--stack-offset N` and `--input-offset N`
([The harness's own placement](#the-harnesss-own-placement)). No process of the benchmark uses more than about
40 MB of memory: inputs are generated chunk by chunk into one reused buffer.
`--suite delaunay` selects the workloads of
[Realistic call streams](#realistic-call-streams), which need more.
`--impl library_sign` and `--use branch` measure
[the sign-returning functions](#the-sign-returning-functions) and a caller
that branches on the sign; neither is part of the standard suite.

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
   until its branch predictor has settled. The first of these tests exists
   on macOS only. On Linux the harness can tell nothing but a move to another
   CPU, so a process pinned to one CPU keeps every chunk there, whatever the
   machine did meanwhile; what that means on hosted runners is under
   [x86-64](#x86-64).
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
   `--impl overhead` measures it, and the committed files have it
   ([The baseline](#the-baseline)). Do not build the harness with link-time
   optimization. What the harness adds should not depend on where the
   harness lies: every timed loop has a place of its own in the program,
   every timed call is made with the stack pointer at one offset in its
   page, and the inputs start at one offset in theirs
   ([The harness's own placement](#the-harnesss-own-placement)). Without
   that, a 4 KiB boundary through the loop made a row of the first test a
   cycle slower, and the length of the program's path moved rows of the
   slow stages by 1%. One dependence is left: how far a loop lies from the
   code it calls within a 4 KiB period, which any change of the harness
   can move, and with which two rows of LLVM 22 read up to 2% more
   ([What is not fixed](#what-is-not-fixed)). And the loop must not make
   one call wait for another by what it does with the results: it keeps
   its sum of the signs and its pointer to the inputs in registers of
   different pairs, as the compilers form the pairs when a function saves
   two registers with one instruction (`x19` with `x20`, `x21` with
   `x22`, and so on). A check reads that in the loops of the built
   harness, and `tools/bench_suite.py` runs it on a program before it
   measures it; the check reads the loop alone, not the functions that
   the loop calls. With the two in one pair that a function saves on
   every call, a comparator's first filter read three times its cycles
   ([The registers of the summing loop](#the-registers-of-the-summing-loop)).
8. **The checksum.** Every run sums the signs it gets and compares the sum
   with the reference's on the same inputs. A mismatch is an error (exit
   status 1): a benchmark of a wrong implementation is not a result. The one
   exception is third-party code measured as a [comparator](#comparators):
   it is measured anyway, and the mismatch is recorded in the result and
   marked in every table.
9. **Everything is recorded.** The JSON (laid out like Google Benchmark's:
   `context` and `benchmarks`, plus `workloads`) carries the machine,
   compiler, flags, git revision, counter backend, load average, where the
   harness put its loops, its stack and its inputs (`placement`), the
   workload manifest and the raw per-chunk counts.
10. **The memory of the inputs is the harness's, written and wired.** The
    counters count what the system does on behalf of the process, and macOS
    takes the "referenced" state from pages that a process has just touched
    for the first time: the next access to such a page, a read by a timed
    loop included, costs about 3,300 instructions of the kernel. With
    buffers that the harness took without writing them, the first batch of
    a Delaunay stream behind a new buffer read `orient3d` at 16 cycles per
    call where it takes 13.7, and in the other timed program,
    `float_filter_bench`, 8 to 13 of 640 timed chunks of the narrowing had
    such work in them. So every buffer a timed loop reads or writes is
    written whole when it is taken, and on macOS wired, in both programs
    ([The pages of the inputs](#the-pages-of-the-inputs)).

### Latency mode

The default measures throughput: a call can start before the one before it
has finished. `--latency` measures how long a call takes from its arguments
to its result: the loop adds a zero computed from the previous result to the
address of the next input, so that the calls cannot overlap.

That dependency alone does not make this processor wait. Where the
addresses of the loads advance by a constant stride, the Apple M4 reads the
next input before its address is computed; where the stride is irregular it
does not (which part of the processor does it was not examined). With the
inputs stored back to back, as in throughput mode, a function that only
subtracts two of its
coordinates (`--impl overhead`) took between 3.6 and 17.3 cycles per call in
this mode (Apple clang), differently from chunk to chunk, from process to
process and from predicate to predicate, where the chain of the load, the
subtraction and the way of the result back into the address takes 16.4 to
16.9. The library's `orient2d` measured 20.8 cycles in one session and 9.6
to 12.2 in six processes of another, and the 1996 `insphere` 42 to 46 where
it takes 54. So in latency mode:

- **The inputs lie in shuffled places.** The calls keep their order, but the
  inputs of 16 consecutive calls are stored in a random order inside their
  block of the buffer, and the loop finds each through a table. The stride
  from one call to the next is then irregular. The loop also asks for the
  memory two blocks ahead (a prefetch), because a processor that cannot
  guess an address does not fetch it into the first-level cache either:
  without that the same loop measured 0.1 to 3 cycles of cache misses per
  call.
- **Every process checks that the processor waits** before it measures
  anything. It times the latency loop of each predicate around
  `--impl overhead`, on shuffled inputs and on 128 inputs revisited in a
  random order, which no predictor of addresses can follow and which stay in
  the first-level cache. Of each pass it takes a fast chunk (the one a tenth
  of the way up from the fastest): calls that overlap make some chunks of
  the first pass fast, and nothing else makes a chunk faster than the chain.
  If that chunk of the first pass takes less than 95% of that of the second,
  the process stops with an error (exit status 1). The numbers are in every
  result (`latency_probe`). On the M4 the ratio was 0.975 to 1.026 in 120
  processes of three compilers, none of which was stopped; all 60 processes
  of a build whose places are not shuffled were stopped, by a loop whose
  ratio was 0.22 to 0.94. Where the scheduler disturbs the check itself four
  times in a row, every result of the process is flagged invalid. Without a
  cycle counter nothing is judged.
- **A latency number includes the loop's part of the chain**: the load of
  the input and the way of the result into the next address. The probe's
  number, 16.7 to 18.4 cycles on the M4 depending on the compiler (under the
  [latency table](#cycles-per-call) below), is that part plus one
  subtraction.

With real predicates in place of the subtraction, the shuffled inputs and
128 inputs revisited in a random order agreed within one cycle for all four
predicates and both implementations (a tool outside the tree, Apple clang).
The test `bench.kernel` checks the layout without timing anything (every
input once, in call order, at irregular addresses), and `bench.latency_smoke`
runs the mode, with its check where there is a cycle counter and the process
runs on performance cores.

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

### The sliver

One class of input is in none of the workloads above: near-degenerate cases
whose coordinates span more than 317 bits, the widest the fast tiers of the
integer stage hold. Inside the floating-point domain
([proofs/input-domain.md](proofs/input-domain.md), section 5) such a call is
decided by stages B, Bx and C of 1996 and, where they leave it open, by the
wide tier of the integer stage, which computes with as many limbs as the
width needs (`orient2d`: by its stage D of 1996); outside the domain by the
wide tier alone. The `sliver` workloads are a micro-benchmark of exactly
that class. They are opt-in: a run measures them only when they are
named with `--workload`, so the standard set, the result files and the charts
are unaffected.

| Workload | Definition |
|---|---|
| `sliver` | cases of the `wide_span` families of the corpus (two exponent bands at least 269 binades apart: exactly degenerate, every coordinate moved by up to 2 ulps, one coordinate moved by up to 2^51 ulps) that are at least 318 bits wide and that the first filter leaves open (for `orient2d`: that reach stage D). Inside the floating-point domain |
| `sliver_B`, `sliver_Bx`, `sliver_C`, `sliver_D` | the `sliver` cases the reference decides in that stage (not `orient2d`, whose `sliver` is all stage D). The library decides the first three in the same stage, and those of `sliver_D` in its wide tier, behind stages B and C |
| `sliver_widest` | the same kind of case with the bands about as far apart as the floating-point domain of each predicate allows (`widest_span` families, which are not part of the corpus). Its widest cases are five to eight bits short of the widest width of the domain, and for `insphere` that is short of the three widths, 382 to 384 bits, that take a seventh limb |
| `sliver_widest_B`, `sliver_widest_Bx`, `sliver_widest_C`, `sliver_widest_D` | the `sliver_widest` cases the reference decides in that stage (not `orient2d`): the widest widths by stage, where the wide tier computes with eight limbs for `orient3d` and seven for `incircle` |
| `sliver_edge` | `insphere` only: the same kind of case at the widest three widths of its floating-point domain, 382 to 384 bits, which take a seventh limb in the wide tier. The five families with the bands at the edge of the domain, exponents 199 to 201 and -130 to -128: the edge family of `library.input_domain` ([testing.md](testing.md)), from the same generators. A perturbation that carries a value out of the domain gives a case that is not used |
| `sliver_edge_B`, `sliver_edge_Bx`, `sliver_edge_C`, `sliver_edge_D` | the `sliver_edge` cases the reference decides in that stage. A case of `sliver_edge_D` is the most expensive call of `insphere` inside its floating-point domain |
| `sliver_shifted`, `sliver_widest_shifted` | the cases of `sliver` and of `sliver_widest` with every coordinate multiplied by 2^100: the same scaled integers and the same sign, outside the floating-point domain (the largest exponent is above 201) |

```sh
build/bench/bench_predicates --impl library \
  --workload sliver,sliver_B,sliver_Bx,sliver_C,sliver_D,sliver_shifted,sliver_widest,sliver_widest_shifted
build/bench/bench_predicates --impl library \
  --workload sliver_widest_B,sliver_widest_Bx,sliver_widest_C,sliver_widest_D,sliver_edge,sliver_edge_B,sliver_edge_Bx,sliver_edge_C,sliver_edge_D
tools/compare_revs.py REV_A REV_B --impl-a library --impl-b library --workload sliver,sliver_shifted
```

Stage shares in the reference and widths (`bench_predicates --manifest
--workload ...`); a width of 318 to 381 bits is 6 limbs per coordinate
difference in the wide tier, 382 to 445 is 7, 446 to 509 is 8, 574 to 637 is
10 and 638 to 701 is 11:

| predicate | workload | calls | candidates per call | B | Bx | C | D | width, bits |
| --- | --- | --: | --: | --: | --: | --: | --: | --: |
| orient2d | `sliver` | 32768 | 4.88 | 0.0 | 0.0 | 0.0 | 100.0 | 318 to 347 |
| orient2d | `sliver_widest` | 32768 | 4.90 | 0.0 | 0.0 | 0.0 | 100.0 | 633 to 654 |
| orient3d | `sliver` | 8192 | 1.13 | 7.5 | 22.5 | 37.1 | 32.9 | 320 to 347 |
| orient3d | `sliver_widest` | 8192 | 1.13 | 7.0 | 22.9 | 35.4 | 34.8 | 479 to 501 |
| incircle | `sliver` | 8192 | 1.60 | 8.4 | 35.3 | 31.3 | 25.0 | 318 to 344 |
| incircle | `sliver_widest` | 8192 | 1.57 | 8.7 | 33.8 | 32.0 | 25.6 | 404 to 422 |
| insphere | `sliver` | 4096 | 1.31 | 3.0 | 26.5 | 35.8 | 34.7 | 320 to 344 |
| insphere | `sliver_widest` | 4096 | 1.32 | 3.3 | 26.7 | 35.7 | 34.4 | 358 to 376 |

The widest widths by stage (the same command with the nine workloads of
the second line above):

| predicate | workload | calls | candidates per call | B | Bx | C | D | width, bits |
| --- | --- | --: | --: | --: | --: | --: | --: | --: |
| orient3d | `sliver_widest_B` | 8192 | 16.56 | 100.0 | 0.0 | 0.0 | 0.0 | 481 to 501 |
| orient3d | `sliver_widest_Bx` | 8192 | 4.91 | 0.0 | 100.0 | 0.0 | 0.0 | 479 to 498 |
| orient3d | `sliver_widest_C` | 8192 | 3.17 | 0.0 | 0.0 | 100.0 | 0.0 | 483 to 501 |
| orient3d | `sliver_widest_D` | 8192 | 3.27 | 0.0 | 0.0 | 0.0 | 100.0 | 486 to 502 |
| incircle | `sliver_widest_B` | 8192 | 18.77 | 100.0 | 0.0 | 0.0 | 0.0 | 401 to 422 |
| incircle | `sliver_widest_Bx` | 8192 | 4.36 | 0.0 | 100.0 | 0.0 | 0.0 | 400 to 422 |
| incircle | `sliver_widest_C` | 8192 | 4.95 | 0.0 | 0.0 | 100.0 | 0.0 | 404 to 422 |
| incircle | `sliver_widest_D` | 8192 | 6.28 | 0.0 | 0.0 | 0.0 | 100.0 | 401 to 422 |
| insphere | `sliver_widest_B` | 4096 | 38.68 | 100.0 | 0.0 | 0.0 | 0.0 | 358 to 376 |
| insphere | `sliver_widest_Bx` | 4096 | 4.95 | 0.0 | 100.0 | 0.0 | 0.0 | 358 to 376 |
| insphere | `sliver_widest_C` | 4096 | 3.70 | 0.0 | 0.0 | 100.0 | 0.0 | 363 to 376 |
| insphere | `sliver_widest_D` | 4096 | 3.93 | 0.0 | 0.0 | 0.0 | 100.0 | 359 to 376 |
| insphere | `sliver_edge` | 4096 | 1.90 | 3.2 | 23.9 | 41.5 | 31.4 | 382 to 384 |
| insphere | `sliver_edge_B` | 4096 | 61.49 | 100.0 | 0.0 | 0.0 | 0.0 | 382 to 384 |
| insphere | `sliver_edge_Bx` | 4096 | 8.27 | 0.0 | 100.0 | 0.0 | 0.0 | 382 to 384 |
| insphere | `sliver_edge_C` | 4096 | 4.49 | 0.0 | 0.0 | 100.0 | 0.0 | 382 to 384 |
| insphere | `sliver_edge_D` | 4096 | 6.00 | 0.0 | 0.0 | 0.0 | 100.0 | 382 to 384 |

(A stream that keeps one stage draws more candidates than `sliver_widest`
does, and one of them is a bit wider than its widest case: 502 bits for
stage D of `orient3d`, where the domain admits 506.)

The shifted workloads draw the same cases as the workloads they are named
after. The reference classifies each case before the shift (it is not exact
outside the floating-point domain), and the checksum of a shifted workload is
the reference's on the unshifted cases, which have the same signs. The
checksum of every row here is the sum of the signs that the reference
returns, and it decides a quarter to a third of these cases (of `orient2d`:
all) in its stage D, which the library has only for `orient2d`. That the
1996 code is exact there, also below the 2^-142 at which the range of the
paper ends (the low bands of `sliver_widest` of `orient2d`, `orient3d` and
`incircle`), is the statement "The 1996 code as a witness" of
[proofs/input-domain.md](proofs/input-domain.md), section 5.

#### Who decides the sliver, and what that costs

Until issue #81 the library decided the sliver of `orient3d`, `incircle` and
`insphere` as the 1996 code does, in stages B, Bx, C and D. Whether the wide
tier of the integer stage should take their place was measured stage by
stage: the library of that revision against a build of it that asks the wide
tier as soon as the integer stage has declined (a throwaway build: the
request `always_exact` in the place of the adaptive stages). CPU cycles per
call, the 1996 stages → the wide tier asked directly (ratio; "slower" and
"inconclusive" are the verdicts of the acceptance rule), `tools/compare_revs.py`,
12 rounds:

| predicate | workload | AppleClang 21.0.0.21000101 (load 8.3 to 8.9) | GNU 16.2.0 (load 8.0 to 10.3) | Clang 22.1.5 (load 7.7 to 8.4) |
|---|---|--:|--:|--:|
| orient3d | `sliver` | 1,819 → 2,061 (1.133 slower) | 1,787 → 2,042 (1.141 slower) | 1,847 → 2,056 (1.115 slower) |
| orient3d | `sliver_B` | 483.9 → 2,042 (4.219 slower) | 451.6 → 2,052 (4.526 slower) | 481.7 → 2,036 (4.226 slower) |
| orient3d | `sliver_Bx` | 452.7 → 2,038 (4.503 slower) | 419.4 → 1,997 (4.755 slower) | 452.0 → 2,032 (4.498 slower) |
| orient3d | `sliver_C` | 726.8 → 2,068 (2.847 slower) | 685.7 → 2,037 (2.974 slower) | 722.7 → 2,062 (2.850 slower) |
| orient3d | `sliver_D` | 4,099 → 2,068 (0.504) | 4,081 → 2,074 (0.508) | 4,117 → 2,061 (0.501) |
| orient3d | `sliver_widest` | 1,759 → 3,212 (1.824 slower) | 1,724 → 3,185 (1.842 slower) | 1,767 → 3,189 (1.805 slower) |
| incircle | `sliver` | 4,028 → 3,234 (0.803) | 3,992 → 3,248 (0.814) | 4,081 → 3,222 (0.789) |
| incircle | `sliver_B` | 348.6 → 3,198 (9.173 slower) | 345.5 → 3,256 (9.422 slower) | 394.3 → 3,190 (8.097 slower) |
| incircle | `sliver_Bx` | 1,062 → 3,231 (3.043 slower) | 1,080 → 3,220 (2.978 slower) | 1,121 → 3,213 (2.870 slower) |
| incircle | `sliver_C` | 1,783 → 3,256 (1.829 slower) | 1,759 → 3,238 (1.840 slower) | 1,836 → 3,239 (1.765 slower) |
| incircle | `sliver_D` | 11,398 → 3,250 (0.285) | 11,250 → 3,274 (0.291) | 11,474 → 3,235 (0.282) |
| incircle | `sliver_widest` | 4,052 → 4,330 (1.066 slower) | 4,015 → 4,520 (1.124 slower) | 4,117 → 4,299 (1.044 slower) |
| insphere | `sliver` | 21,226 → 9,475 (0.446) | 21,177 → 9,395 (0.443) | 21,446 → 9,413 (0.439) |
| insphere | `sliver_B` | 3,009 → 9,421 (3.133 slower) | 3,014 → 9,397 (3.111 slower) | 3,023 → 9,354 (3.092 slower) |
| insphere | `sliver_Bx` | 3,668 → 9,368 (2.551 slower) | 3,712 → 9,342 (2.508 slower) | 3,671 → 9,290 (2.532 slower) |
| insphere | `sliver_C` | 9,333 → 9,529 (1.020 slower) | 9,344 → 9,380 (1.002) | 9,405 → 9,462 (1.006) |
| insphere | `sliver_D` | 46,724 → 9,492 (0.203) | 46,708 → 9,455 (0.203) | 47,295 → 9,438 (0.199) |
| insphere | `sliver_widest` | 20,519 → 9,475 (0.462) | 20,386 → 9,422 (0.463) | 20,645 → 9,395 (0.455) |

The wide tier costs about the same on every case of a width (2,000 to 2,070
cycles for `orient3d`, 3,190 to 3,270 for `incircle`, 9,290 to 9,530 for
`insphere`, with six limbs per coordinate difference), and the stages of
1996 cost between a ninth and five times that, by the stage that decides.
So the wide tier beats stage D of each of the three predicates, by a factor
of 2, 3.5 and 5, and loses to stages B, Bx and C by factors of 1.8 to 9.4;
for stage C of `insphere` the two are within 2%. Replacing all four stages,
which a first version of the experiment did, made the sliver of `insphere`
faster as a whole, that of `orient3d` slower, and every case of stages B
and Bx several times slower.

The library therefore keeps stages B, Bx and C and has the wide tier where
stage D was. Stage C of `insphere` stays with them: within 2% either way
there is nothing to gain from asking the wide tier directly, and behind
stages B and Bx it cannot be asked directly anyway (a case that stage C
decides would pay for stage B and then for the wide tier: by the rows above
about 12,400 cycles where it pays 9,340). The library before that change →
the library with it, the same way (the rows `sliver_D` are the targets of
the change; the `_shifted` rows and `orient2d` are controls: nothing they
execute changed):

| predicate | workload | AppleClang 21.0.0.21000101 (load 4.8 to 6.7) | GNU 16.2.0 (load 6.1 to 8.4) | Clang 22.1.5 (load 5.6 to 8.4) |
|---|---|--:|--:|--:|
| orient2d | `sliver` | 212.5 → 211.2 (0.994) | 219.7 → 218.7 (0.993) | 211.4 → 211.7 (1.002) |
| orient2d | `sliver_shifted` | 458.7 → 456.3 (0.995) | 466.8 → 466.3 (0.999) | 457.5 → 456.9 (1.000) |
| orient2d | `sliver_widest` | 210.5 → 209.4 (0.995) | 218.4 → 217.9 (0.998) | 209.9 → 210.3 (1.000) |
| orient2d | `sliver_widest_shifted` | 1,078 → 1,077 (1.000) | 1,082 → 1,079 (0.996) | 1,075 → 1,076 (1.000) |
| orient3d | `sliver` | 1,813 → 1,334 (0.732) | 1,839 → 1,299 (0.709) | 1,896 → 1,326 (0.699) |
| orient3d | `sliver_B` | 484.0 → 502.1 (1.037 slower) | 451.6 → 459.3 (1.014 slower) | 485.0 → 493.9 (1.029 slower) |
| orient3d | `sliver_Bx` | 452.0 → 463.8 (1.027 slower) | 422.1 → 430.8 (1.018 slower) | 449.8 → 457.9 (1.017 slower) |
| orient3d | `sliver_C` | 722.0 → 731.5 (1.013 inconclusive) | 687.1 → 701.5 (1.018 slower) | 739.8 → 743.0 (1.003 inconclusive) |
| orient3d | `sliver_D` | 4,094 → 2,638 (0.644) | 4,079 → 2,618 (0.640) | 4,121 → 2,620 (0.634) |
| orient3d | `sliver_shifted` | 1,987 → 1,990 (1.002) | 1,995 → 2,002 (1.003) | 1,985 → 1,983 (0.999) |
| orient3d | `sliver_widest` | 1,761 → 1,751 (0.988) | 1,796 → 1,714 (0.957) | 1,814 → 1,736 (0.962) |
| orient3d | `sliver_widest_shifted` | 3,123 → 3,133 (1.003) | 3,151 → 3,164 (1.005) | 3,128 → 3,127 (1.000) |
| incircle | `sliver` | 4,025 → 2,368 (0.588) | 3,992 → 2,349 (0.587) | 4,101 → 2,375 (0.579) |
| incircle | `sliver_B` | 349.6 → 368.5 (1.058 slower) | 345.2 → 345.3 (1.002) | 394.9 → 369.8 (0.936) |
| incircle | `sliver_Bx` | 1,064 → 1,105 (1.025 slower) | 1,086 → 1,073 (0.996) | 1,123 → 1,087 (0.978) |
| incircle | `sliver_C` | 1,774 → 1,807 (1.023 slower) | 1,758 → 1,776 (1.010 inconclusive) | 1,840 → 1,830 (0.997) |
| incircle | `sliver_D` | 11,404 → 5,069 (0.444) | 11,301 → 5,072 (0.448) | 11,483 → 5,090 (0.442) |
| incircle | `sliver_shifted` | 3,214 → 3,215 (1.002) | 3,220 → 3,223 (1.001) | 3,193 → 3,200 (1.001) |
| incircle | `sliver_widest` | 4,138 → 2,719 (0.657) | 4,025 → 2,630 (0.651) | 4,206 → 2,705 (0.643) |
| incircle | `sliver_widest_shifted` | 4,281 → 4,280 (1.000) | 4,522 → 4,483 (0.998 inconclusive) | 4,298 → 4,284 (0.997) |
| insphere | `sliver` | 21,169 → 11,516 (0.544) | 21,211 → 11,520 (0.543) | 21,433 → 11,528 (0.537) |
| insphere | `sliver_B` | 3,004 → 3,014 (1.003 slower) | 3,012 → 3,008 (0.997) | 3,013 → 3,006 (0.998) |
| insphere | `sliver_Bx` | 3,671 → 3,722 (1.013 inconclusive) | 3,743 → 3,800 (0.998 inconclusive) | 3,679 → 3,677 (0.996) |
| insphere | `sliver_C` | 9,337 → 9,403 (1.007) | 9,344 → 9,339 (0.999 inconclusive) | 9,395 → 9,368 (0.997) |
| insphere | `sliver_D` | 46,741 → 19,725 (0.422) | 46,758 → 19,711 (0.423) | 47,109 → 19,652 (0.417) |
| insphere | `sliver_shifted` | 9,383 → 9,378 (0.999) | 9,324 → 9,234 (0.991) | 9,346 → 9,346 (1.000) |
| insphere | `sliver_widest` | 20,382 → 11,337 (0.557) | 20,324 → 11,272 (0.555) | 20,566 → 11,293 (0.549) |
| insphere | `sliver_widest_shifted` | 9,381 → 9,374 (1.000) | 9,380 → 9,264 (0.988) | 9,341 → 9,329 (0.998) |

A case of `sliver_D` now pays for stages B and C and then for the wide tier:
2,620 to 2,640 cycles where stage D took 4,080 to 4,120 (`orient3d`), 5,070
to 5,090 for 11,300 to 11,480 (`incircle`), 19,650 to 19,730 for 46,740 to
47,110 (`insphere`). Those are the most expensive of these rows, before
and after.

**At the widths of `sliver_widest`** the wide tier computes with more
limbs for two of the predicates (eight for `orient3d`, seven for
`incircle`; the cases of `insphere` are 358 to 376 bits wide there, which
is still six limbs: the seven limbs that the last three widths of its
domain take, 382 to 384 bits, are measured apart, below) and costs
more, while the stages of 1996 cost
no more than at six limbs (a case of stage D of `orient3d`: 4,090 cycles
at six limbs, 3,720 at eight; of `incircle`: 11,400 and 11,360). The same
comparison on `sliver_widest`, split by the stage of the reference with a
harness that has those rows (they were not workloads of the tree then, and
are since: [the table below](#the-widest-widths-from-the-tree) has them
from the tree):

| predicate | workload | AppleClang 21.0.0.21000101 (load 4.6 to 4.9) | GNU 16.2.0 (load 4.4 to 5.8) | Clang 22.1.5 (load 5.7 to 7.2) |
|---|---|--:|--:|--:|
| orient3d | `sliver_widest` | 1,749 → 1,747 (0.996) | 1,715 → 1,705 (0.995) | 1,753 → 1,735 (0.988) |
| orient3d | `sliver_widest_B` | 475.4 → 498.6 (1.047 slower) | 445.0 → 458.8 (1.026 slower) | 475.5 → 491.2 (1.037 slower) |
| orient3d | `sliver_widest_Bx` | 452.2 → 461.6 (1.020 slower) | 418.4 → 430.8 (1.029 slower) | 451.7 → 456.3 (1.011 slower) |
| orient3d | `sliver_widest_C` | 695.5 → 695.9 (1.002) | 666.6 → 674.8 (1.013 slower) | 694.4 → 696.1 (1.001) |
| orient3d | `sliver_widest_D` | 3,720 → 3,763 (1.011 slower) | 3,681 → 3,718 (1.008 inconclusive) | 3,742 → 3,759 (1.004) |
| incircle | `sliver_widest` | 4,061 → 2,651 (0.653) | 4,012 → 2,623 (0.655) | 4,118 → 2,665 (0.647) |
| incircle | `sliver_widest_B` | 351.9 → 372.2 (1.057 slower) | 339.8 → 347.5 (1.022 slower) | 396.0 → 372.2 (0.939) |
| incircle | `sliver_widest_Bx` | 1,097 → 1,083 (0.998 inconclusive) | 1,094 → 1,084 (0.987) | 1,136 → 1,093 (0.976) |
| incircle | `sliver_widest_C` | 1,756 → 1,794 (1.019 inconclusive) | 1,750 → 1,752 (0.996 inconclusive) | 1,832 → 1,822 (1.004 inconclusive) |
| incircle | `sliver_widest_D` | 11,361 → 6,101 (0.537) | 11,194 → 6,314 (0.562) | 11,445 → 6,156 (0.537) |
| insphere | `sliver_widest` | 20,497 → 11,442 (0.559) | 20,325 → 11,271 (0.556) | 20,693 → 11,382 (0.552) |
| insphere | `sliver_widest_B` | 3,469 → 3,501 (1.009 slower) | 3,466 → 3,472 (1.001 inconclusive) | 3,478 → 3,484 (1.001) |
| insphere | `sliver_widest_Bx` | 3,642 → 3,647 (1.002 inconclusive) | 3,668 → 3,643 (0.993) | 3,685 → 3,652 (0.991 inconclusive) |
| insphere | `sliver_widest_C` | 9,112 → 9,145 (1.004) | 9,114 → 9,066 (0.997) | 9,147 → 9,120 (0.997 inconclusive) |
| insphere | `sliver_widest_D` | 45,252 → 19,487 (0.431) | 44,847 → 19,432 (0.433) | 45,567 → 19,462 (0.426) |

So for `orient3d` the gain of the handoff shrinks from a third at six limbs
to nothing at eight: a case of stage D costs what it cost or up to 2%
more, and the wide tier takes there about the cycles that stage D took. (The
table has 1.004 to 1.011 times, by the compiler. The second review of the
change measured the same kind of row with a harness of its own, the cases of
`sliver_widest` that stage D decides: 1.018 [1.015, 1.020] with Apple clang
over 12 rounds and 1.022 [1.020, 1.026] with GCC 16 over 24, and over the
places of the library and of the harness about 1.3% more, with ranges that
do not overlap for Apple clang, 3,693 to 3,707 cycles before and 3,742 to
3,762 after, and do for GCC.) For `incircle` a case of stage D takes
0.54 to 0.56 times its cycles at seven limbs (0.44 at six), for `insphere`
0.43 at 358 to 376 bits, which are six limbs. Measured in these two tables
were six limbs and the cases of `sliver_widest`; seven limbs of `orient3d`
were not measured apart.

**The worst case of `insphere`** is not in those tables: six limbs hold 381
bits, and its floating-point domain admits 384, so at its last three widths
the wide tier computes with seven. The same comparison on cases of 382 to
384 bits (the bands of the edge family of `library.input_domain`: exponents
199 to 201 and -130 to -128), by the stage of the reference, with a harness
that has those rows (throwaway builds of both revisions with the same five
rows added; they were not workloads of the tree then), 12 rounds;
`sliver_widest` is the row of the tables above, measured again as a
control:

| predicate | workload | AppleClang 21.0.0.21000101 (load 3.7) | GNU 16.2.0 (load 3.5) | Clang 22.1.5 (load 4.0 to 4.2) |
|---|---|--:|--:|--:|
| insphere | `sliver_edge` | 19,348 → 12,058 (0.623) | 19,202 → 11,868 (0.619) | 19,445 → 12,010 (0.618) |
| insphere | `sliver_edge_B` | 3,249 → 3,273 (1.008) | 3,223 → 3,240 (1.003) | 3,253 → 3,268 (1.004) |
| insphere | `sliver_edge_Bx` | 3,690 → 3,702 (1.003) | 3,722 → 3,707 (0.997) | 3,694 → 3,706 (1.003 slower) |
| insphere | `sliver_edge_C` | 9,250 → 9,280 (1.003) | 9,195 → 9,169 (0.998) | 9,285 → 9,245 (0.996) |
| insphere | `sliver_edge_D` | 44,546 → 22,243 (0.499) | 44,226 → 21,866 (0.494) | 44,754 → 22,185 (0.496) |
| insphere | `sliver_widest` | 20,444 → 11,329 (0.554) | 20,348 → 11,260 (0.553) | 20,687 → 11,301 (0.547) |

A call that goes through stages B and C and then the wide tier with seven
limbs takes 21,870 to 22,240 cycles, where stage D took 44,230 to 44,750:
0.49 to 0.50 times, against 0.42 at six limbs. That is the most expensive
call of `insphere` inside its floating-point domain, before and after; the
seventh limb costs the wide tier about 2,500 cycles. Over the mix of these
bands the library takes 0.62 times the cycles. The one verdict that is not
"faster" or "no difference" is `sliver_edge_Bx` with LLVM 22, 1.003
[1.0003, 1.0128], which the rule calls slower for the upper end of its
interval; the three rows of the kept stages measured again with 24 rounds
read 1.003, 1.001 [0.993, 1.005] and 0.997, no difference each.

**The rows of the kept stages moved, although their source did not.**
Stages B, Bx and C are the text they were, but they are compiled as part of
a function that is a quarter of its former length (`orient3d`) or a fifth
(`incircle`), and the compilers make other code of them. With Apple clang,
`orient3dadapt()` has 64 instructions on two lanes, or on one lane, of a
vector register among its 463, where the 1,957 of the function with stage D
had 27: the vectorizer pairs operations that it left scalar before. That
code executes fewer instructions and takes more cycles.
Instructions per call (one process each), and CPU cycles per call over the
places of a scan (`tools/placement_functions.py` with the expansion routines
and everything behind them moved through the 16 places of a 64-byte line;
`tools/stack_scan.py` with the stack of the timed calls at eight other
offsets), the library before → the library with the handoff:

| row | instructions per call, Apple clang | GCC 16 | LLVM 22 |
|---|--:|--:|--:|
| `orient3d/sliver_B` | 1,398 → 1,361 | 1,292 → 1,293 | 1,361 → 1,343 |
| `orient3d/sliver_Bx` | 1,467 → 1,421 | 1,368 → 1,354 | 1,431 → 1,404 |
| `orient3d/sliver_C` | 1,643 → 1,607 | 1,566 → 1,544 | 1,606 → 1,589 |
| `incircle/sliver_B` | 1,982 → 1,907 | 1,744 → 1,719 | 1,959 → 1,911 |
| `incircle/sliver_Bx` | 3,130 → 3,051 | 2,888 → 2,866 | 3,110 → 3,070 |
| `incircle/sliver_C` | 3,686 → 3,603 | 3,512 → 3,466 | 3,655 → 3,618 |
| `insphere/sliver_B` | 7,277 → 7,274 | 6,986 → 6,925 | 7,258 → 7,272 |
| `insphere/sliver_C` | 14,579 → 14,587 | 14,574 → 14,505 | 14,602 → 14,614 |

| scan | row | before: range over the places (median) | with the handoff | the ranges |
|---|---|--:|--:|---|
| Apple clang, slot in the 64-byte line (16) | `orient3d/sliver_B` | 479.4 to 485.1 (482.8) | 489.4 to 507.6 (503.2) | do not overlap |
| Apple clang, slot in the 64-byte line (16) | `orient3d/sliver_Bx` | 449.3 to 454.0 (452.0) | 458.9 to 465.7 (462.8) | do not overlap |
| Apple clang, slot in the 64-byte line (16) | `orient3d/sliver_C` | 719.6 to 737.4 (729.4) | 714.4 to 747.7 (729.0) | overlap |
| Apple clang, slot in the 64-byte line (16) | `incircle/sliver_B` | 347.8 to 359.0 (351.9) | 364.0 to 371.9 (369.2) | do not overlap |
| Apple clang, slot in the 64-byte line (16) | `incircle/sliver_Bx` | 1,060 to 1,105 (1,064) | 1,086 to 1,116 (1,089) | overlap |
| Apple clang, slot in the 64-byte line (16) | `incircle/sliver_C` | 1,753 to 1,844 (1,793) | 1,794 to 1,852 (1,806) | overlap |
| Apple clang, stack offset (9) | `orient3d/sliver_B` | 477.2 to 484.9 (482.1) | 489.7 to 505.9 (502.6) | do not overlap |
| Apple clang, stack offset (9) | `orient3d/sliver_Bx` | 450.3 to 454.9 (452.3) | 462.1 to 465.0 (463.5) | do not overlap |
| Apple clang, stack offset (9) | `incircle/sliver_B` | 347.9 to 350.1 (348.5) | 369.5 to 371.4 (370.4) | do not overlap |
| Apple clang, stack offset (9) | `incircle/sliver_Bx` | 1,061 to 1,093 (1,062) | 1,086 to 1,126 (1,087) | overlap |
| GCC 16, slot in the 64-byte line (11) | `orient3d/sliver_B` | 447.1 to 458.4 (450.3) | 452.2 to 463.1 (456.6) | overlap |
| GCC 16, slot in the 64-byte line (11) | `orient3d/sliver_Bx` | 420.5 to 426.3 (422.7) | 429.3 to 431.9 (430.5) | do not overlap |
| GCC 16, slot in the 64-byte line (11) | `orient3d/sliver_C` | 683.4 to 722.3 (686.4) | 694.1 to 713.2 (698.1) | overlap |
| GCC 16, slot in the 64-byte line (11) | `incircle/sliver_B` | 338.5 to 344.7 (340.7) | 343.0 to 346.6 (344.6) | overlap |
| GCC 16, slot in the 64-byte line (11) | `incircle/sliver_Bx` | 1,073 to 1,095 (1,089) | 1,044 to 1,091 (1,076) | overlap |
| GCC 16, slot in the 64-byte line (11) | `incircle/sliver_C` | 1,751 to 1,831 (1,760) | 1,748 to 1,771 (1,754) | overlap |

Where the two ranges of a row do not overlap, no placement of the old code
is as slow as the fastest placement of the new: the difference is the
code's, not the place's. That is the case for stages B and Bx of `orient3d`
with Apple clang (4% and 2.4% between the medians), for stage B of
`incircle` with Apple clang (5%) and for stage Bx of `orient3d` with GCC
(1.8%). The other rows of the table overlap; their medians are between
1.2% lower and 2.4% higher. LLVM 22 was not scanned; its comparison reads
2.9% and 1.7% slower for stages B and Bx of `orient3d` and 6% and 2%
**faster** for stages B and Bx of `incircle`. `insphere`, whose
`insphereadapt()` lost no code (its stage D was a function of its own),
executes the instructions it did within 0.2% with the two clangs, and its
rows read between 0.9% lower and 1.3% higher, with intervals that include
no difference except for stage B with Apple clang (0.3% slower at six
limbs, 0.9% at the widest width).

So the handoff costs the calls that stage B or Bx of `orient3d` and
`incircle` decides 1% to 6% with some compilers, by the compiler's choice
of instructions for an unchanged source, on calls that take 350 to 1,100
cycles; and it saves the calls that stage D decided 1,450 (`orient3d`),
6,300 (`incircle`) and 27,000 cycles (`insphere`) at six limbs. Over the
mix of the corpus's `wide_span` families (`sliver`) that is 27% to 30%
(`orient3d`), 41% to 42% (`incircle`) and 46% (`insphere`) fewer cycles.

#### The widest widths, from the tree

The tables above for the widest widths (`sliver_widest_B` to `_D`,
`sliver_edge` and `sliver_edge_B` to `_D`) were made with throwaway
harnesses, because the tree had no such workloads. It has them since
(the opt-in rows of [the table at the top](#the-sliver)), so the worst
case inside the floating-point domain can be measured from the tree. The
library of `5e0d165` in the harness of the pull request that added the
rows (its commit `63ddb42`), measured once with each of the three compilers,
five fresh processes each (`tools/bench_suite.py --build-dir B --impl
library --runs 5 --workload` and the ten names; every sum of signs is the
1996 code's, and all five processes of every row were valid). CPU cycles
per call:

| predicate | workload | Apple clang 21 (load 4.4 to 4.3) | GCC 16 (load 4.6 to 4.6) | LLVM 22 (load 4.3 to 4.6) | the tables above, the library with the handoff: Apple clang, GCC, LLVM | the tree against them |
|---|---|--:|--:|--:|--:|--:|
| orient3d | `sliver_widest` | 1,761 | 1,715 | 1,750 | 1,747, 1,705, 1,735 | +0.8%, +0.6%, +0.9% |
| orient3d | `sliver_widest_B` | 493.8 | 460.3 | 493.1 | 498.6, 458.8, 491.2 | -1.0%, +0.3%, +0.4% |
| orient3d | `sliver_widest_Bx` | 465.3 | 428.2 | 457.7 | 461.6, 430.8, 456.3 | +0.8%, -0.6%, +0.3% |
| orient3d | `sliver_widest_C` | 696.3 | 678.6 | 701.9 | 695.9, 674.8, 696.1 | +0.1%, +0.6%, +0.8% |
| orient3d | `sliver_widest_D` | 3,770 | 3,750 | 3,750 | 3,763, 3,718, 3,759 | +0.2%, +0.9%, -0.2% |
| incircle | `sliver_widest` | 2,670 | 2,618 | 2,650 | 2,651, 2,623, 2,665 | +0.7%, -0.2%, -0.6% |
| incircle | `sliver_widest_B` | 373.9 | 346.0 | 373.1 | 372.2, 347.5, 372.2 | +0.5%, -0.4%, +0.2% |
| incircle | `sliver_widest_Bx` | 1,082 | 1,083 | 1,107 | 1,083, 1,084, 1,093 | -0.1%, -0.1%, +1.2% |
| incircle | `sliver_widest_C` | 1,793 | 1,737 | 1,852 | 1,794, 1,752, 1,822 | -0.1%, -0.9%, +1.6% |
| incircle | `sliver_widest_D` | 6,156 | 6,310 | 6,137 | 6,101, 6,314, 6,156 | +0.9%, -0.1%, -0.3% |
| insphere | `sliver_widest` | 11,431 | 11,286 | 11,314 | 11,442, 11,271, 11,382 | -0.1%, +0.1%, -0.6% |
| insphere | `sliver_widest_B` | 3,494 | 3,469 | 3,470 | 3,501, 3,472, 3,484 | -0.2%, -0.1%, -0.4% |
| insphere | `sliver_widest_Bx` | 3,646 | 3,692 | 3,653 | 3,647, 3,643, 3,652 | -0.0%, +1.4%, +0.0% |
| insphere | `sliver_widest_C` | 9,144 | 9,070 | 9,106 | 9,145, 9,066, 9,120 | -0.0%, +0.0%, -0.2% |
| insphere | `sliver_widest_D` | 19,475 | 19,508 | 19,645 | 19,487, 19,432, 19,462 | -0.1%, +0.4%, +0.9% |
| insphere | `sliver_edge` | 12,051 | 11,898 | 12,007 | 12,058, 11,868, 12,010 | -0.1%, +0.3%, -0.0% |
| insphere | `sliver_edge_B` | 3,265 | 3,231 | 3,239 | 3,273, 3,240, 3,268 | -0.2%, -0.3%, -0.9% |
| insphere | `sliver_edge_Bx` | 3,697 | 3,709 | 3,693 | 3,702, 3,707, 3,706 | -0.1%, +0.0%, -0.3% |
| insphere | `sliver_edge_C` | 9,277 | 9,187 | 9,243 | 9,280, 9,169, 9,245 | -0.0%, +0.2%, -0.0% |
| insphere | `sliver_edge_D` | 22,250 | 21,877 | 22,163 | 22,243, 21,866, 22,185 | +0.0%, +0.0%, -0.1% |

**All 60 cells are within 2% of what the tables above have for the
library with the handoff**, and 57 of them within 1%. The largest
differences are `incircle/sliver_widest_C` with LLVM 22 (1.6%),
`insphere/sliver_widest_Bx` with GCC 16 (1.4%) and
`incircle/sliver_widest_Bx` with LLVM 22 (1.2%), rows of the kind that
the comparisons above left undecided; the five processes of a row vary
by 0.5% to 0.8% in the median over the rows of a compiler, and by 2.3%
to 2.9% on the row that varies most (`incircle/sliver_widest_Bx` or
`_C`). So the numbers of the throwaway harnesses are reproduced from the
tree. Whether the streams are the same cases was not checked (the name
of a workload seeds its stream, and those harnesses are not in the
tree). The most expensive call of `insphere` inside its floating-point
domain, a case of `sliver_edge_D`, takes 21,880 to 22,250 cycles; of
`incircle`, a case of `sliver_widest_D`, 6,140 to 6,310; of `orient3d`,
3,750 to 3,770. These rows are opt-in like the other `sliver` rows: no
committed result file has them, and this table is not generated from
one.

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
With `--latency` both sides run in [latency mode](#latency-mode); the tool
reads from every result which mode it was measured in and refuses a
comparison whose processes say something else than was asked for. With
`--suite delaunay` it compares on the calls of triangulations, and with
`--end-to-end` in addition on whole triangulations
([Realistic call streams](#realistic-call-streams)).

Two programs that exist already are compared with `--binary-a PATH
--binary-b PATH` (or `--build-dir-a DIR --build-dir-b DIR`). They may stand
at paths of different lengths, and the two implementations of
`--impl-a library --impl-b library_sign` may have names of different
lengths: the harness puts the stack pointer of its timed calls at a fixed
offset in its page, whatever the path, the arguments and the environment of
the process have put on the stack
([The harness's own placement](#the-harnesss-own-placement)). It did not
always. A program of a revision before that does not say in its results
that it places its stack, and for such a program its path counts: in the
review of pull request #114 the same bytes at a path 8 characters longer
read 0.9% to 1.2% lower on six `insphere` rows, and the tool called two
programs with the same code slower by the rule on exactly those rows (in
the run made for that section, from another path, 0.2% to 0.7% lower and
"no difference"). So when a side does not place
its stack and the two paths differ in length, the tool prints a note under
its verdict, and it prints one when only one of the two sides places its
stack (an old harness against a new one). It reads that in the result of
every process of the comparison: a side places its stack if each of its
processes says `"stack_placed": true`, and a side of which some did not
is named with their number. It reads the same way where the loops of
each process were handed their inputs: a side of which a process says
that its inputs did not start at the offset asked for
(`"input_placed": false`; likewise the table of places of a latency
loop and the two lists of a branching loop) is named under the verdict,
with the number of such processes. And it prints a note where the two
sides do not say the same of the memory of their timed loops (`"buffers"`
under `"placement"`): a harness of a revision before issue #141 was fixed
says nothing of it, took that memory as the allocator gave it, and reads
the first batch of a replayed Delaunay stream behind a new buffer high
([The pages of the inputs](#the-pages-of-the-inputs)). With two revisions
it builds both itself, at paths of one length.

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

The tool's own check: a revision compared with itself must not be called
faster or slower on any workload. "No difference" on every workload is
what such a comparison should say, and at 12 rounds it does not always
say it: a row whose processes scatter comes out "inconclusive" in some
runs although its two sides are one program. What the check can show,
from the comparisons of a build of the harness with itself or with a copy
of itself that were made for pull request #129
([What the harness reads now](#what-the-harness-reads-now)) and in its
two reviews (the standard suite, 12 rounds):

| | comparisons | "no difference" on all 50 rows | 1 to 3 rows "inconclusive" | a row "faster" or "slower" |
|---|--:|--:|--:|--:|
| Apple clang 21, with the loop of seven it had in the first two versions | 7 | 5 | 2 | none |
| LLVM 22, with that loop | 8 (one of them across three sleeps of the machine) | 2 | 6 | none |
| Apple clang 21, with the loop it has now | 3 | 1 | 2 | none |
| LLVM 22, with the loop it has now | 3, and one that was disturbed and made again | 2 | 1 | none |
| GCC 16, with the loop it has now | 7 | 7 | 0 | none |
| Apple clang 21, the program of the committed results (7 December 2026) | 2 | 0 | 2 | none |
| LLVM 22 and GCC 16, the programs of the committed results | 1 each | 1 each | 0 | none |

- **Never faster or slower**, and no relation to the path or the
  arguments of the second program. That is what the check holds.
- **The rows that come out undecided are of three kinds.** Rows of a
  slow stage with few calls: the 18 rows of `orient3d`, `incircle` and
  `insphere` that have at most 65,536 calls of which the first filter
  decides none (their `degenerate_lattice`, `degenerate_53bit`, `stage_B`,
  `stage_Bx`, `stage_C` and `stage_D`; the table of
  [Workloads](#workloads)). The workloads fix that class, not the rows
  that happen to have come out undecided. Its rows scatter from process
  to process with any harness: in the committed files of the library the
  fastest and the slowest of the ten processes of such a row are 0.3% to
  2.6% apart (0.8% in the median of the 54 rows of the three compilers,
  and more than 1% in 19 of them), where those of the other rows are 0.1%
  to 1.5% apart (0.5% in the median of 96, more than 1% in 9). Seven of
  the 18 have been the undecided row of a comparison so far:
  `insphere/stage_B` and `orient3d/stage_B`
  (twelve processes each in the first review: GCC's `insphere/stage_B`
  256.9 to 260.0 and one 268.4 with the harness of the revision before,
  255.4 to 258.6 with the first version of this one; LLVM 22's 213.6 to
  220.5 and 214.2 to 219.0), `incircle/stage_B`,
  `incircle/stage_C` and `orient3d/stage_C`, each in one comparison, and
  `incircle/degenerate_53bit` and
  `incircle/degenerate_lattice` (the last bullet). `orient2d/stage_A0`, in
  which single processes of the whole suite read a third of a cycle more
  ([What is not fixed](#what-is-not-fixed)): once. And, with a loop of
  seven instructions behind its call, the rows with two values per
  process, `orient2d/mix_grid`, `mix_surface` and `stage_C` with the two
  clangs: with that loop eight of the clangs' fifteen comparisons left
  a row undecided, and these three were among the undecided rows of
  each of the five whose rows this page has; with the loop the harness
  has now they were undecided in none of six, although a process still
  differs from the next by 2% on the first two
  ([The timed loops](#the-timed-loops)). A comparison that leaves rows
  of these kinds undecided and every other row at "no difference" has
  passed the check; one that leaves another row undecided has not, and
  is run again.
- **More rounds decide a row that scatters, not one with two values per
  process.** `insphere/stage_B`, undecided in a comparison of the first
  version, read 1.0016 [1.0000, 1.0042] over 24 rounds. The rule is
  one-sided: an interval that reaches 1.01 is
  "inconclusive", one that reaches 0.99 is not. In the first review, a
  file compared with itself over 24 rounds (Apple clang with the loop of
  seven, the rows of `orient2d`) was "no difference" on all 14 rows with
  `mix_grid` at 0.9986 [0.9827, 1.0000] and 14 of its 24 rounds more
  than 0.8% off 1: it passed because its interval reached down and not
  up. For a row with two values per process the number of rounds changes
  how often that happens, not whether.
- **A disturbed comparison is discarded, not counted.** One of LLVM 22's
  left six rows undecided while another compiler ran on the machine:
  single rounds with ratios of 0.51 and 1.64 on rows of the slow stages,
  and rows with 10 or 11 valid rounds of 12. Made again, it left one.
- **The programs of the committed results, each against itself** (7
  December 2026, before the results were measured again; the standard
  suite, 12 rounds, load average 3 to 7). LLVM 22 and GCC 16: "no
  difference" on all 50 rows (ratios 0.9953 to 1.0024 and 0.9969 to
  1.0020). Apple clang 21, twice: 48 and 49 rows, with
  `incircle/degenerate_53bit` undecided both times (1.0018 [0.9971,
  1.0103] and 1.0054 [0.9992, 1.0118]) and `incircle/degenerate_lattice`
  the first time (0.9969 [0.9947, 1.0116]). No row was faster or slower.
  The two are rows of the first kind (16,384 and 65,536 calls, none of
  which the first filter decides), which until then was described by the
  rows that had come out undecided and has its criterion since: 5 or 6 of
  their 12 rounds were more than 0.8% off 1
  (between 0.984 and 1.019). Over 24 rounds of the twelve `incircle` rows
  alone, all twelve are "no difference": the two read 1.0000 [0.9946,
  1.0020] and 0.9992 [0.9966, 1.0022].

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
  written with pairs. The first filter of `insphere` was the second case:
  clang paired a part of its 127 operations, and only as long as the
  adaptive stages were inlined behind it; with them out of line it paired
  nothing, and the filter took 33.4 cycles instead of 31.7. It is written
  with pairs now as well ([From arguments to result](#from-arguments-to-result)),
  and what follows it is a function of its own. The instructions of the
  filter then do not depend on how large that function is: with 64 more
  stores and loads in `insphere_after_filter()` the three compilers emit
  the same instructions for `shewchuk_insphere()`. They do depend on what
  the filter hands over. With a function behind it that takes no
  `permanent`, as it would be without the adaptive stages, the compilers
  drop the argument and give the values of the filter other registers: the
  same sequence of instructions but for one register move with the two
  clangs, and but for two moves and the place of one addition with GCC
  (read in the assembly; not timed).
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

### From arguments to result

The list above is about throughput. How long one call takes from its
arguments to its result ([latency mode](#latency-mode)) has limits of its
own, found while the first filter of `insphere` was rewritten (issue #89).
The filter of `main` at that time took as long from arguments to result as
the 1996 code's with the two clangs, and a triangulation in space was no
faster with the library ([What the streams show](#what-the-streams-show)).
All of this is the Apple M4.

- **An operation in a tree takes about a cycle more than in a chain.** An
  addition takes 2.1 cycles and a multiplication 3.1 where each operation
  takes the result of the one before and a constant: 5.2 for one of each,
  the latencies as they are usually measured. Where both operands are
  results of the level before
  (`t = x + y; u = x - y; x = t * u; y = t - u`), the same two operations
  take 6.6, on scalars and on two lanes alike. In a first filter every
  operation is of that kind. Probes that return an intermediate result of
  the `insphere` filter, with nothing else left in the function (Apple
  clang, latency mode; the loop's own 15 cycles, measured with a single
  subtraction in place of the predicate, are taken off):

  | the function returns | operations in series | their latencies added | measured |
  |---|--:|--:|--:|
  | the 2x2 minor `bc`, two lanes | 3 | 8 | 9.6 |
  | the 3x3 minor `abc`, scalar | 6 | 14 | 18.8 |
  | `det`, scalar | 9 | 21 | 32.4 |
  | `det`, two lanes | 11 | 25 | 36.0 |

  So the way from arguments to result is counted in operations in series,
  at about one cycle more than the latency of each after the first. (The
  last two rows also contain what the four floating-point units cost: the 77
  operations of the scalar `det` are nearly all that four units do in 21
  cycles.) Which part of the processor adds the cycle was not examined.
- **A lane that is moved is an operation in series.** The two-lane form has
  eleven where the scalar code has nine. One is at the top: a pair that
  holds a coordinate of two points, `(aex, bex)`, has to be put together,
  after the subtraction or (measured, the same) from single loads before
  it, because the two do not lie side by side in memory. One is at the
  bottom: `det = (dlift * abc - clift * dab) + (blift * cda - alift * bcd)`
  subtracts across the lanes of its products, so a lane of each product
  pair is taken out first. Variants of the bottom, each measured with the
  three compilers: the last differences on pairs with two shuffles and an
  addition of the two lanes, 1.2 to 1.5 cycles longer with the clangs and
  2.8 with GCC; scalar multiplications by one lane, the same time with the
  clangs, but GCC then multiplies whole vectors by a lane and leaves a
  product nobody asked for in the other.
- **What takes the result is the estimate, and with GCC the order of the
  instructions decides how long that takes.** A first filter computes `det`
  and `permanent` from the same differences and products, returns `det` and
  only compares the bound, so the result waits for the operations of `det`
  alone, if they get the floating-point units first. The processor starts
  the oldest operation that is ready. clang emits the operations of `det`
  first, as the source has them. GCC arranges a block by its own model and
  puts absolute values and sums of the bound between the operations of
  `det`. With an empty volatile assembler statement behind `det`
  (`SHEWCHUK_ESTIMATE_COMES_FIRST`), across which GCC moves nothing, its
  scalar `insphere` takes 50.8 cycles from arguments to result instead of
  59.7, the two-lane form 52.0 instead of 54.9, `incircle` 36.9 instead of
  40.2 and `orient3d` 35.1 instead of 36.4, each with the throughput it had
  (GCC 16; the first two at a load average of 12 to 13, the others of 3;
  `main` itself, whose `insphere` GCC orders a little differently, 59.0).
  The statement is
  compiled in for arm64 only. clang keeps the order of the source by itself:
  its code for `orient3d` and `incircle` is the same with and without the
  statement, and for the two-lane `insphere`, where it is not, the two take
  the same time (24.5 and 24.6 cycles, 50.7 and 50.8). For x86-64 nothing of
  the kind was measured.
- **What was looked at and is not the reason.** Loads of 16 bytes (x and y
  of a point, which lies at any multiple of 8): with every coordinate loaded
  by itself the estimate takes as long (51.8 against 51.4 cycles, and more
  operations). Operations of the bound in the way of the estimate, with
  clang: the two-lane estimate alone, with no bound behind it, takes 51.0
  against 50.8 for the whole filter (the scalar one 47.4 against 49.8). The
  guard: without it (not a valid predicate) the two-lane filter takes 0.9
  cycles less when calls overlap and no less from arguments to result.

**The forms of the `insphere` filter that were measured.** CPU cycles per
call on `uniform`, throughput / latency, each form against `main` in eight
interleaved rounds (`tools/compare_revs.py`; exploratory, at a load average
of 5 to 13; the forms are on the branch `i89-experiments-2`, selected by
macros):

| form | Apple clang 21 | LLVM 22 | GCC 16 |
|---|--:|--:|--:|
| `main` before issue #89 | 31.7 / 55.2 | 31.8 / 55.3 | 33.0 / 59.1 |
| scalar, the slow path out of line | 33.4 / 49.8 | 33.4 / 49.9 | 33.1 / 59.7 |
| the same, the estimate first | (the same code) | (the same code) | 32.9 / 50.8 |
| two lanes, last products scalar by one lane | 25.2 / 50.9 | 25.2 / 50.9 | 24.9 / 54.7 |
| two lanes, last differences on pairs | 24.3 / 52.3 | 24.3 / 52.2 | 24.7 / 57.7 |
| two lanes, last differences scalar | 24.6 / 50.8 | 24.6 / 51.0 | 24.5 / 54.9 |
| the same, the estimate first: **the library now** | 24.5 / 50.7 | (the same code) | 24.8 / 52.0 |
| the 1996 code | 40.9 / 53.8 | 41.0 / 54.0 | 70.5 / 81.1 |

- **The scalar form has the shorter way, by one to two cycles, and the
  two-lane form was taken.** With clang the scalar filter fails the first
  condition: with the slow path out of line it is 5% slower than `main`
  when calls overlap. With GCC it does not, and from arguments to result it
  reads 50.8 where the two-lane form reads 52.0. What decided is the
  application the question came from: the whole triangulation of
  `delaunay3d_uniform` takes 2.8% fewer cycles with the two-lane form than
  with the scalar one (GCC, the estimate first in both: 7,036 against 7,233
  per point, ratio 0.972, 95% interval 0.965 to 0.979; against `main` 0.950
  and 0.982), and with Apple clang 5.5% fewer than `main` where the scalar
  form saves 3.4%. A triangulator's calls overlap in part, and the two-lane
  form does a quarter less work.
- **The two-lane form's time from arguments to result is not one number.**
  The scalar forms repeat from process to process within 0.3 cycles (49.7
  to 49.9 with Apple clang, `main` 55.2). The two-lane filter reads 50.5 to
  52.5: 50.5 to 51.5 in the eight processes of the table above, 51.5 to 52.1
  in the twenty-six of the table below, measured three hours later, and
  within one comparison its values fall into groups half a cycle apart. A
  comparison of several rounds reports their mixture. The two-lane estimate
  alone repeats within 0.3 cycles (50.8 to 51.0), so what varies is behind
  the estimate. That part stores and loads on the stack: the guard gets the
  bits of the lifted coordinates through a slot there, and with it comes a
  small frame; the function that returns the estimate alone touches no
  stack. A stack frame has done this before (see above, `orient2dadapt()`).
  Whether the filter without the slot repeats, and reads 50.8, was not
  tried: it is the guard's helper in `src/filter_guard.h`, and a move from a
  floating-point register to an integer one takes a floating-point unit.
- **`orient3d` and `incircle` stay scalar.** Their determinants have three
  terms, so two go into a pair and one stays scalar. That form has fewer
  operations and a longer way: when calls overlap `orient3d` takes 0.87
  times the cycles with the clangs and 0.90 with GCC, `incircle` 0.90 and
  0.94, and from arguments to result `orient3d` takes 1.06 times with the
  clangs and 1.08 with GCC, `incircle` 1.07 and 1.07 (the pair has to be put
  together, and its lanes added at the end). The goal was a shorter way,
  not a longer one; not taken. (With the two products of the third term
  kept in scalar registers `incircle` reads 0.88 and 1.16 with the clangs.)

**The form in the library against `main`**, `tools/compare_revs.py` on the
two revisions, 8 or 10 interleaved rounds, CPU cycles per call (per inserted
point for the triangulation), with the ratio and its 95% interval; load
average 2 to 12:

| | Apple clang 21 | LLVM 22 | GCC 16 |
|---|--:|--:|--:|
| `insphere`, `uniform`, calls overlapping | 31.65 → 24.51 (0.774, 0.774 to 0.775) | 31.85 → 24.53 (0.770, 0.770 to 0.770) | 32.87 → 24.80 (0.755, 0.754 to 0.755) |
| `insphere`, `mix_easy` | 37.36 → 29.78 (0.797) | 37.47 → 29.86 (0.797) | 38.88 → 31.12 (0.800) |
| `insphere`, `uniform`, from arguments to result | 55.27 → 51.71 (0.936, 0.932 to 0.941) | 55.30 → 51.66 (0.934, 0.931 to 0.940) | 58.99 → 51.77 (0.878, 0.877 to 0.886) |
| `insphere`, the calls of `delaunay3d_uniform`, from arguments to result | 55.65 → 51.56 (0.927, 0.926 to 0.928) | 55.90 → 51.55 (0.926, 0.914 to 0.927) | 59.16 → 52.02 (0.879, 0.875 to 0.881) |
| the same against the 1996 code | 53.90 → 51.61 (0.957, 0.956 to 0.960) | 54.10 → 51.74 (0.958, 0.952 to 0.974) | 76.16 → 52.09 (0.683, 0.682 to 0.690) |
| `incircle`, `uniform`, from arguments to result | 35.05 → 35.05 | 35.11 → 35.11 | 40.18 → 36.95 (0.919, 0.916 to 0.920) |
| `orient3d`, `uniform`, from arguments to result | 34.21 → 34.25 | 34.28 → 34.29 | 36.42 → 35.14 (0.965, 0.965 to 0.975) |
| the whole triangulation of `delaunay3d_uniform` | 7,288 → 6,867 (0.942, 0.939 to 0.946) | 7,262 → 6,923 (0.952, 0.947 to 0.956) | 7,392 → 7,050 (0.953, 0.950 to 0.971) |
| the same against the 1996 code | 7,276 → 6,919 (0.949, 0.940 to 0.959) | 7,266 → 6,890 (0.950, 0.936 to 0.955) | 7,888 → 7,102 (0.898, 0.893 to 0.907) |

The throughput of the filter is the same wherever the library lies: at 16
placements over 1 KiB, 24.49 to 24.50 cycles on `uniform` with both clangs
and 24.78 to 24.80 with GCC (`main`: 31.63 to 31.67, 31.81 to 31.94, 32.85
to 32.86). No `insphere` row of the standard suite is slower with any of
the three compilers, and the four that the filter decides for the most
part (`uniform`, `mix_easy`, `mix_grid`, `wide_exponents`) are faster by
the rule with all three (0.75 to 0.95). The other eight are rows of the
integer stage, where every call pays the filter first, and with clang no
longer the frame of the adaptive stages. By the rule, which calls a ratio
above 0.98 no difference: with Apple clang all eight are faster (0.92 to
0.98); with LLVM 22 seven are (0.93 to 0.96), and `stage_D` reads 0.986
(0.982 when the pull request was reviewed); with GCC, whose `main` had no
such frame to lose, four are (0.979 to 0.980), and `near_degenerate`,
`stage_B`, `stage_D` and `mix_surface` read 0.981 to 0.991 (in the review
0.981, 0.990 and 0.986 for the first, third and fourth).

Rows of other predicates moved without a change of their instructions,
because the code behind the filters lies 144 bytes further on with the
clangs:

- `orient3d/wide_exponents` with LLVM 22 (1.093): the 1 KiB pattern of
  [Link placement](#link-placement). A scan of both builds reads 52.2 at
  twelve of sixteen placements and 56.6 to 57.1 at four, the unpadded link
  of `main` among the twelve and that of the branch among the four.
- `incircle/mix_grid` and `incircle/mix_surface` with both clangs, half a
  percent to one percent: with Apple clang 1.009 [1.006, 1.011] and 1.005
  [1.001, 1.012], which the rule calls slower; with LLVM 22 1.006 and
  1.005 in the first measurement, 1.008 and 1.006 [1.002, 1.011] in the
  review, and 1.007 [1.006, 1.008] and 1.006 [1.002, 1.009] in a third,
  so that the second row is slower by the letter of the rule in one
  measurement of three. It is not where the library as a whole lies: the
  review's scans of both LLVM builds over 16 placements read `mix_grid`
  20.33 to 20.40 for `main` (one cell 20.51) against 20.45 to 20.57, and
  `mix_surface` 69.32 to 69.99 against 69.81 to 70.31. It is where the
  code behind `shewchuk_insphere()` lies in its 64-byte lines: with 48
  bytes of padding behind that function, which make the 144 bytes 192,
  three lines, the two rows read 1.003 [1.001, 1.005] and 1.001 [0.998,
  1.004] with Apple clang and 0.999 [0.997, 1.001] and 1.001 [0.999,
  1.003] with LLVM 22 (12 rounds, load average 5). With GCC
  `incircle/mix_surface` reads 1.004 and 1.006, the upper end below 1.01
  both times.

- **x86-64.** There is no machine to time it on; on hosted runners
  ([x86-64](#x86-64)) the library was timed against a build of itself with
  the scalar form in the same rounds, twice (runs 47045749580 and
  47066108316, one job per compiler each; wall-clock time on the x86-64
  runners, so read it as a direction). The scalar form took longer on
  `uniform` in every case: with clang 21 1.17 and 1.18 times for baseline
  x86-64 and 1.05 and 1.02 for x86-64-v3 (Xeon Platinum 8370C and 8573C),
  with GCC 15 1.60 and 1.55, and 1.58 and 1.60 for x86-64-v3 (EPYC 9V74
  both times); on the three mixtures 1.01 to 1.47. On rows where the filter
  is a hundredth of the call the two builds differ a little in either
  direction: `stage_D` with GCC for baseline x86-64 read 0.978 and 0.995,
  `near_degenerate` with clang for x86-64-v3 0.994 and 1.010. The same runs on
  arm64 (Neoverse-N2, CPU cycles): 1.39 with clang 21 and 1.27 and 1.28
  with GCC 15. So x86 with SSE2 has the two-lane form too. How long a call
  takes from arguments to result there was not measured. And the function
  the filter decides in is not as bare there as on arm64, where a call that
  the filter certifies sets up 32 bytes behind the certifying comparison
  (clang; 16 with GCC 16) and any other call nothing. On x86-64 it sets up
  64 or 80 bytes at its entry, on every call (GCC 15, clang 21): with clang
  for three pairs that find none of the 16 vector registers free and for
  the slot through which the guard reads a double (read in the assembly of
  Apple clang 21 for x86-64 macOS). On 32-bit x86 it is 256 or 288 bytes
  ([budgets.md](budgets.md#the-numbers-of-today), where the gate holds
  these numbers).

## Link placement

The same instructions can take a different number of cycles at another
address. `tools/placement_scan.py` measures that: it links the object files
of `bench_predicates` again, once per placement, with N bytes of padding in
front of the library's code (or in front of everything), and runs every
placement in fresh processes. Nothing is compiled again.

```sh
# the library at every place a link can give it in one 4 KiB period: 64 with
# GCC (steps of a 64-byte line), 8 with clang on arm64 (steps of 512 bytes)
tools/placement_scan.py --build-dir build --pred all
# the harness alone: its timed loops at each of the 16 places a link can give
# them (they move in steps of their blocks, 256 bytes), the library where it
# is in its 4 KiB period
tools/placement_scan.py --build-dir build --where harness --pads 0:4096:256
tools/placement_scan.py --build-dir build --no-run --pred all   # the addresses only
```

Every placement is one more copy of `bench_predicates`, about 1 MB, in
`placement-scan/` of the build directory (64 MB for the first command
above). The copies stay there, because `tools/compare_revs.py --binary-a`
can then measure one placement against another build;
`--discard-binaries` deletes them when the scan is done.

A padding moves the code behind it only in steps of that code's alignment:
the linker rounds the address up. The library is aligned to 64 bytes with
GCC and to 512 with clang on arm64 ([below](#what-the-library-does)), so
with clang on arm64 the 64 paddings of the first command are 8 or 9
placements: the eight places that a 4 KiB period has for such a library
and, where the gap that the linker leaves in front of the library is
smaller than 448 bytes, the first of them again, 4 KiB further on (8 with
Apple clang 21, whose benchmark has a gap of 448 bytes there, and 9 with
LLVM 22, whose gap is 64 bytes; the gap is what the harness in front
leaves, and was another one, with 9 placements for both compilers, before
the harness had the loops of
[the sign-returning functions](#the-sign-returning-functions)). A padding of
64 bytes moves the library by 512 bytes or, where it fits into the gap, not
at all (Apple clang 21, `--pads 0:1024:64`: the entry of `orient3d` at
offset 3408 in its page for the paddings 0 to 448 and at 3920 for 512 to
960). The tool
compares where every symbol of the code lies. A padding that gives the
program of an earlier one is not measured again; its row reads
`= padding N`, and a note above the table says how many placements the
scan has. `--pads 0:4096:512` asks for the eight directly. To move code in
smaller steps than its alignment, move a part of it relative to the rest:
`tools/placement_functions.py`
([Two loads 256 bytes apart](#two-loads-256-bytes-apart)), which says the
same when two of its paddings give one program.

For the same reason `--where all` does not move the harness and the
library together in steps smaller than their alignments. The library moves
in steps of 64 bytes (GCC) or 512 (clang on arm64), and the timed loops of
the harness in steps of 256 bytes: each of them starts at a fixed place in
a block of that size
([The harness's own placement](#the-harnesss-own-placement)). With
`--pads 0:4096:256` the loops take each of the 16 places in a 4 KiB period
that a link can give them, and the library moves along: what such a scan
shows is then the loops' and the library's together. `--where harness`
takes the library out of it: a second padding, in front of the library,
makes 4,096 bytes with the first, so that the harness moves and the
library keeps its place in a 4 KiB period (the tool checks that it did).
With `--where all --pads 0:64:4` the rest of the harness moves by one
instruction per placement. The loops and the library move only where a
padding does not fit into the gap that the linker leaves in front of the
first aligned code behind it, and then by a whole block, 256 bytes. Which
it is depends on the build, and every change of the harness can change
it. In the programs of this revision (read with `nm` in the 16
placements of each): with the two clangs neither the loops nor the
library move at any padding; with GCC 16 the 20 loops, `run_kernel()` and
the library all lie 256 bytes further on at every padding from 4 to 60
(three placements). In the programs of the second version of pull
request #129 it was the other way round: GCC's loops and library did not
move, and the clangs' 20 loops and `run_kernel()` lay 256 bytes further
on at 14 of the 16 paddings with LLVM 22 (8 to 60) and at 10 with Apple
clang 21 (24 to 60), with the library where it was (the second review of
that pull request read this; the page said then that neither moved). And
in GCC's program of the first version every padding from 4 to 60 moved
the loops and the library together. The tool says how many placements
the scan has, and at how many addresses the library lies when that is
fewer; it does not say where the loops lie: read
`throughput_orient2d()` with `nm` in the placements, which stay in the
work directory. Before the loops had a place of their own this was the scan that
told where the timed loop lay
([below](#when-a-beforeafter-measurement-needs-a-scan)), and it is how the
numbers of [What was found](#what-was-found) about the loop were made.

### What was found

On the Apple M4, with Apple clang 21, LLVM 22 and GCC 16 (issue #88). The
first test of `orient2d` took 4.1 or 5.0 cycles per call depending on where
the linker had put `shewchuk_orient2d`: a pull request that touched nothing
of it could move its rows by 20%.

- **The processor takes in a call's instructions in runs.** A run is at most
  16 consecutive instructions (64 bytes), or 15 if it starts 4 bytes past a
  multiple of 8; it ends at a taken branch, and at every address that is a
  multiple of 4096; one run enters per cycle. That is a model: it predicts
  every placement measured below, and which part of the processor does it
  was not examined. The first test of `orient2d` is 28 instructions without
  a taken branch with the two clangs (27 with GCC), which is two runs
  wherever it starts (16 and 12, or 15 and 13); the timed loop of the
  harness is two more (up to the call, and from the return to the loop's
  branch): four cycles per call.
- **The 15 matters for code of other lengths**, which is why the scans of
  this function did not show it. Straight-line functions of `nop`s that end
  in `ret`, called in a loop of their own, with the entry at each of the 16
  instruction slots of a 64-byte line and no 4 KiB boundary near (cycles
  per call, the two of the loop included; every slot of every one of five
  processes within 0.01 of these):

  | instructions | entry on a multiple of 8 (8 slots) | entry 4 bytes past one (8 slots) |
  |--:|--:|--:|
  | 8, 15 | 3.02 | 3.02 |
  | 16 | 3.02 | 4.02 |
  | 17, 24, 28, 30, 31 | 4.02 | 4.02 |
  | 32 | 4.02 | 5.02 |
  | 33 | 5.02 | 5.02 |

  So 16 instructions are one run or two, and 32 are two or three, depending
  on the entry modulo 8, and 31 are two anywhere (15 and 16: a full run
  ends on a multiple of 8, so in straight-line code only the first can
  start 4 bytes past one). A function of 17 to 31 instructions is two runs
  at every entry, which is the case of the first test. The model is for
  code that the front end limits: functions of 47 and of 48 instructions
  took 5.36 cycles, and 5.52 or 6.02, which no count of runs gives (about
  ten instructions per cycle, the loop's included).
- **A 4 KiB boundary inside the test makes it three runs**, five cycles,
  unless it cuts the test into two parts of at most 16 instructions. With
  the entry moved in steps of one instruction (Apple clang; LLVM 22 emits
  the same code and gave the same table within 0.04 cycles):

  | 4 KiB boundary, bytes behind the entry | instructions in front of it, behind it | placements | `uniform` | `stage_A0` | `stage_A` | `mix_easy` |
  |---|---|--:|--:|--:|--:|--:|
  | 0 or less, 112 or more (not inside) | 28, 0 | 12 | 4.12 to 4.16 | 4.14 to 4.18 | 4.13 to 4.19 | 5.44 to 5.48 |
  | 68 to 108 | 17 to 27, 11 to 1 | 11 | 5.01 to 5.04 | 5.04 to 5.09 | 5.03 to 5.08 | 6.17 to 6.18 |
  | 48 to 64 | 12 to 16, 16 to 12 | 5 | 4.11 to 4.15 | 4.15 to 4.21 | 4.15 to 4.17 | 5.46 to 5.48 |
  | 4 to 44 | 1 to 11, 27 to 17 | 11 | 5.01 to 5.07 | 5.04 to 5.08 | 5.04 to 5.10 | 6.11 to 6.18 |

  GCC's object moves in steps of 32 bytes: 5.01 with the boundary 32 or 96
  bytes behind the entry (8 or 24 instructions in front of it), 4.31 with it
  64 bytes behind (16 and 11), and 4.31 where it is not inside. Over a whole
  4 KiB period in steps of 64 bytes, 2 placements of 64 were slow with each
  compiler (GCC: with the entry in the middle of a line; none with the entry
  at the start of one).
- **What it is not.** Not the entry's offset in its 64-byte line: at all 16
  offsets, away from a 4 KiB boundary, `uniform` took 4.11 to 4.18 (for
  this function; one of 16 or of 32 instructions would alternate, as
  above). Not the
  distance between the caller and the function: with 4, 8, 12, 16 and 64 KiB
  more between them a fast placement stayed at 4.11 to 4.17 and a slow one
  at 5.01 to 5.02. Not where the caller lies: moving the harness along with
  the library gave the table above again. And every multiple of 4096 counts,
  not only the boundaries of the 16 KiB pages of the system.
- **The timed loop of the harness obeys the same rule.** (This point and
  the next are about the harness as it was: every timed loop has a place of
  its own since, where neither can happen:
  [The harness's own placement](#the-harnesss-own-placement).) Moved across a
  4 KiB boundary with the library far from one, its 11 instructions (Apple
  clang) took 5.01 to 5.04 cycles on `uniform` at the 9 placements at which
  the boundary cut the part in front of the call or the part behind it, and
  4.12 where it stood right behind the call, where a run ends anyway.
- **A second effect, a tenth of a cycle**, also belongs to the loop: 4.21 to
  4.25 instead of 4.11 to 4.16 on the three first-test workloads where the
  branch that closes the loop is the first instruction of a 64-byte line (1
  placement of the loop in 16 with Apple clang), and where it is the last
  instruction in front of a 4 KiB boundary. In the GCC build measured for
  this section that branch is the first instruction of a line, and
  `orient2d` reads 4.31 on `uniform` at every placement of the library
  where the standard results say 4.2. What causes it was not examined.
- **The first filters of the other three predicates do not depend on it.**
  With a 4 KiB boundary at every eighth byte of the filter (`insphere`:
  every sixteenth; Apple clang, 44, 49 and 56 placements), the fastest of
  three processes took 11.04 to 11.09 cycles for `orient3d`, 11.84 to 11.87
  for `incircle` and 31.59 to 31.80 for `insphere` on `uniform`. Their
  limit is the floating-point units, not the front end (see
  [What limits the first filters](#what-limits-the-first-filters)).

### Two loads 256 bytes apart

On the Apple M4, with Apple clang 21 and LLVM 22 (issue #105). `orient3d`
on coordinates with wide exponent ranges took 52.0 or 56.5 cycles per call
(LLVM 22: 52.3 or 57.2) depending on where the linker had put one function
of the integer stage: slow in one link out of four, and a pull request that
made the code in front of that function longer or shorter could move the
row by 9% without touching it. GCC 16 does not show it.

`tools/placement_functions.py` finds such a function. It compiles the
library once more, with the command of the build, to assembly; requires that
assembly to give the build's object byte for byte (GCC's does, and clang's
for arm64; clang's for x86 gives the same instructions in other encodings,
and the tool refuses it); and then writes padding
in front of one function, and in front of the next one as much as keeps
everything behind it at its address modulo 1 KiB. One function moves, and no
instruction changes. With `--insert` it puts one more instruction into a
function, which tells which instruction's address an effect follows; the
table then says that the placements are not the library's code.

```sh
tools/placement_functions.py --build-dir build --list
# one function moved by 256, 512 and 768 bytes, the rest where it is
tools/placement_functions.py --build-dir build --only shewchuk_orient3d --pads 0:1024:256
# everything from a function on, in steps of one instruction
tools/placement_functions.py --build-dir build --from orient2dadapt --pads 0:64:4
# an experiment: one nop in front of the instruction 0x3c bytes behind the entry
tools/placement_functions.py --build-dir build --only shewchuk_orient3d --pads 0:1024:256 \
  --insert 'shewchuk_orient3d+0x3c:nop'
# a function that is aligned to 512 bytes, alone: in steps of 512 bytes
tools/placement_functions.py --build-dir build --only 'mul_out_of_line<5, 10>' \
  --pads 0:2048:512 --period 2048
```

These commands run on the library as it is: `bench.placement_functions_smoke`
makes the placements of each of them and measures nothing. (The one with
`--insert` is for clang's code for arm64, whose functions follow each other
without padding. With GCC 16 it stops: the padding that GCC puts between
its functions takes up a part of what was inserted.) The experiments below
were made on the library of the revision before the alignment
([What the library does](#what-the-library-does)), and with clang on arm64
those that move `mul_out_of_line<5, 10>()` cannot be made on the library as
it is. A function that is aligned to 512 bytes moves alone in steps of 512
bytes or not at all, so `--only 'mul_out_of_line<5, 10>'` with a smaller
step stops (`--pads 0:1024:256`: "padding 256: ... moved by 768 bytes,
which is no multiple of 1024: the compiler's alignments took up a part of
the padding"), and none of the placements at which the row was slow can be
made. `--insert` does not take the function that stands in front of an
aligned one either (`mul_out_of_line<4, 8>`, `<8, 8>`): the padding behind
it counts as its bytes, and the tool does not count offsets in such a
function. To make these experiments again, build the library without the
alignment (`-DCMAKE_CXX_FLAGS=-DSHEWCHUK_INTEGER_STAGE_UNALIGNED_PRODUCTS`
when the build directory is configured; a build for this purpose only, in
which `library.row_alignment` fails), or the revision before it.

- **The row and its code.** Of the calls of `orient3d/wide_exponents`, 5.2%
  reach the integer stage: 3.5% are decided by tier 5, 1.6% by tier 4. A
  call of tier 5 makes three products of a five-limb difference and a
  ten-limb minor, `mul_out_of_line<5, 10>()`. clang keeps the loop over the
  five limbs of the first factor and writes the row of ten limbs out: 75
  instructions per row. The first instruction of the row loads `a[i]`, the
  multiplier limb. Every limb of the result is loaded, added to and stored
  again, so each row reads what the row before it stored; the 65th
  instruction, 256 bytes behind the first, loads the top limb, which the row
  before stored last, at the end of its carry chain.
- **One function decides.** Each of the twelve functions that such a call
  passes through, moved alone by 256, 512 and 768 bytes (Apple clang, three
  processes per placement): eleven leave the row at 51.94 to 52.12 cycles,
  and `mul_out_of_line<5, 10>()` takes it to 56.53 at one of its three
  placements. With that function alone at 64 placements over 4 KiB, the row
  is slow at the same four of every sixteen (the fastest of three processes
  reads 56.36 to 56.56 there and 51.93 to 52.46 at the other 48; load
  average 7 to 9), so the period is 1 KiB and nothing else in 4 KiB
  matters. With LLVM 22, which emits the same instructions for this
  function, it is the same four.
- **The edges follow the two loads.** In steps of one instruction the row
  is slow exactly where the first load of the loop lies in the second
  quarter of a 1 KiB block, 256 bytes or more and less than 512 behind a
  multiple of 1024: 51.96 with it at 252, 56.48 at 256, 56.49 at 508, 51.99
  at 512. With one `nop` in front of the loop, or as the first instruction of
  the loop (the target of the loop's branch then stays, and the two loads
  move), the edge lies one instruction earlier; with the `nop` behind the
  second load, or in front of the branch, it stays. So it is not the branch
  and not its target.
- **It takes both loads, 256 bytes apart.** With one `nop` between them (260
  bytes) the row takes 51.90 to 51.99 at all sixteen placements; with a
  branch to the next instruction in its place, 51.90 to 52.01.
- **The rule of the two addresses.** The row is slow only where the
  addresses of the two loads differ in bit 8 and in bit 9 and in no other
  bit. 256 bytes further on, bits 8 and 9 both change and no higher bit
  does if they were 01; 768 bytes further on, if they were 00; 512 or 1024
  bytes further on bit 8 stays. "First load" is the load of `a[i]`; a
  placement is called slow if the row reads 56 or more.

  | the two loads | the function alone, moved over | placements | slow | cycles per call |
  |---|---|--:|--:|---|
  | 256 bytes apart (the library before the change) | 4 KiB in steps of 64 bytes | 64 | 16, all with the first load 256 to 511 bytes behind a multiple of 1024 | 51.93 to 52.46; 56.36 to 56.56 (the fastest process) |
  | 260 (one `nop` between them) | 1 KiB in steps of 64 | 16 | 0 | 51.90 to 51.99 |
  | 512 (a branch over 63 `nop`s between them) | 2 KiB in steps of 128 | 16 | 0 | 51.93 to 52.07 |
  | 768 (a branch over 127) | 1 KiB in steps of 64 | 16 | 4, all with the first load 0 to 255 bytes behind a multiple of 1024 | 51.92 to 52.15; 57.22 to 57.45 |
  | 1024 (a branch over 191) | 4 KiB in steps of 256 | 16 | 0 | 51.92 to 52.13 |
  | 1280 (a branch over 255) | 2 KiB in steps of 128 | 16 | 0; at two of them the addresses differ in the bits 8, 9 and 10 and in no other | 51.94 to 52.06 |
  | 2304 (a branch over 511) | 4 KiB in steps of 256 | 16 | 0; at two, in the bits 8, 9 and 11 and in no other | 51.92 to 52.18 |
  | 4352 (a branch over 1023) | 4 KiB in steps of 256 | 16 | 0; at three, in the bits 8, 9 and 12 and in no other | 51.93 to 52.01 |

  So bit 10 is not paired with bit 11 as bit 8 is with bit 9 (1024 bytes
  apart would be slow for a quarter of the placements), and one more bit
  that differs, 10, 11 or 12, is enough for the row to be fast: each of
  them counts by itself, which is why 256 and 768 bytes are the only two
  distances to look for. (The last three rows were measured first by the
  review of this section, at 10, 16 and 16 placements: 51.90 to 52.02.) In
  every program measured for this section, by its review (133 programs,
  the addresses of the loads read from the disassembly of each) and after
  it (128, read the same way): the function as it is; with `nop`s and
  branches in it; the two loads at these eight distances; each other load
  of the row as the second one; the same pair made in another product; no
  placement was slow at which no two loads of the loop had addresses that
  differ in exactly the bits 8 and 9. The alignment relies on that and on
  nothing else.
- **The rule is necessary, not sufficient, and what the processor does is
  not known.** The first version of this section explained the rule by a
  model: the processor keeps what it has learnt about a load waiting for an
  earlier store under a hash of the load's address, in which bit 8 and bit
  9 count only together; two such loads share one record; so the load of
  `a[i]` waits for the store that the load of the top limb has to wait
  for, and a row starts only when the row before it has finished. That
  describes the row as the compiler writes it. It is not what the
  processor does: a review derived what the model says about rows that the
  compiler does not write, and two of the predictions failed. Made again
  for this page with `--insert` (Apple clang, the library of the revision
  before the alignment, the function alone at 16 placements 64 bytes apart,
  three processes per placement, load average 4 to 5; in every program the
  addresses of the two loads were read from the disassembly, and at four of
  the sixteen placements they differ in bits 8 and 9 only):

  | the row | at those 4 placements | at the other 12 | lost per call |
  |---|--:|--:|--:|
  | as the compiler writes it | 56.41 to 56.52 | 51.95 to 52.00 | 4.5 |
  | one taken branch, to the next instruction, as the first instruction of the loop, in front of the load of `a[i]` | 56.95 to 57.02 | 51.92 to 51.99 | 5.0 |
  | two `nop`s in that place | 55.99 to 56.05 | 51.94 to 52.03 | 4.0 |
  | two such branches in that place | 51.95 to 52.00 | 51.92 to 52.04 | 0.0 |
  | the load of `a[i]` executed out of line, 256 bytes *behind* the load of the top limb (the row branches to it and back: the order of execution is what it was, and the two addresses are swapped) | 52.38 to 52.43 | 51.95 to 52.01 | 0.4 |

  The model says "slow" for all five rows. The review, with programs of its
  own, read 51.92 to 52.04 and 52.38 to 52.44 for the last two, and
  measured two more that were not made again: one `nop` at the head of the
  loop, 57.0 to 57.1 at the four placements, and the load of `a[i]` out of
  line 256 bytes *in front of* the other load, with the same three taken
  branches per row as the last row of the table, 55.30 to 55.35. With the
  same relation of the two addresses, then, a call lost 5.1, 5.0, 4.5,
  4.0, 3.3, 0.4 or 0.0 cycles: what stands in front of the first load
  matters, and so does which of the two loads has the lower address. A
  record that two loads share because of their addresses alone explains
  neither. What does was not found (whether the branches taken on the way
  to a load are part of what the processor keeps for it would be the first
  thing to try); no counter of the processor was read.
- **The addresses of code, not of data.** The buffers and the stack are
  where they were at every placement of the function. The review moved
  them instead: with the stack 16, 64, 256, 512, 1024, 2048 and 4096 bytes
  lower (a longer environment; a small program confirmed that the stack
  moves by exactly that), a fast placement read 51.93 to 52.06 and a slow
  one 56.44 to 56.55 at all eight. (The classic aliasing of a load with an
  earlier store 4 KiB away compares the addresses of data.) In
  [latency mode](#latency-mode) the difference stays: 76.2 and 76.3 at two
  fast placements, 81.2 at two slow ones. Both are the review's
  measurements and were not made again.
- **The other load must be one that reads what the row before stored
  last.** A row stores its eleven limbs with six stores. In the same
  function, each of the other loads of the row put 256 bytes behind the
  first one in turn (a branch over `nop`s in front of it; the load of the
  top limb then lies further on): the four loads that read what the first
  five stores of the row before wrote leave the row at 52.03 to 52.35 at all
  four placements 256 bytes apart, and the load of two limbs of which the
  second comes from the last store takes it to 58.1 at the one placement
  with the first load in 256 to 511 (52.08 to 52.13 at the other three).
  The first stores of a row have their data long before the next row asks
  for it; the last one gets its data at the end of the carry chain, late
  enough for a load to be caught reading too early. (Processors commonly
  keep a record of a load that was caught so. Whether this one does, and
  what else besides the load's address the record goes by, these
  placements do not say: see above.)
- **The same in another loop.** The 8 x 8 product of `incircle` (tier 4,
  13% of the calls of `incircle/wide_exponents`, three per call) has a row
  of 62 instructions and no two loads 256 bytes apart: 144.1 to 144.8 at
  sixteen placements. With 19 `nop`s in the row, so that the load that
  reads the last store of the row before lies 256 bytes behind the load of
  `a[i]`: 165.5 to 165.9 at the four placements with the first load in 256
  to 511, 143.9 to 144.3 at the other twelve. With 36 `nop`s that put the
  load of a limb from the middle of the row there instead: 144.0 to 144.6
  at all sixteen.
- **What it costs** is about one cycle per limb for every row but the first:
  4.5 cycles per call of the workload are 127 per call of tier 5, 42 per
  product, 10.6 per row of ten limbs; in the control, 21.6 cycles per call
  are 55 per product and 7.9 per row of eight. That is what rows cost that
  cannot overlap: the carry chain of a row is about as many additions long
  as the row has limbs.
- **Where else.** With the two clangs, `mul_out_of_line<10, 10>()` (tier 5
  of `incircle`) has the same row, with the same two loads, and ten rows
  where the other product has five. No workload of the suite reaches it.
  With one more workload in a copy of the harness (the cases of the corpus
  family `span_tier_5_box_ulps` that reach the integer stage, all of them
  tier 5; three lines in `bench/workloads.cpp`, not in the tree) and that
  function alone at sixteen placements, `incircle` takes 1,186 cycles per
  call at twelve and 1,534 at the four with the first load in 256 to 511:
  116 cycles per product, 12.9 per row. The same workload for `orient3d`,
  with the 5 x 10 product alone: 805.7 at twelve placements, 936.5 to
  939.4 at four. No other product of the
  integer stage has two loads of one loop 256 or 768 bytes apart, and the
  rows of the other predicates that this stage decides do not depend on the
  placement: over the sixteen placements of the library, `orient2d`,
  `incircle` and `insphere` on `wide_exponents` vary by 0.7%, 0.4% and 0.9%
  with Apple clang and by 0.4%, 0.2% and 0.9% with LLVM 22. GCC 16 unrolls
  the 5 x 10 product completely and keeps the row of the 10 x 10 product in
  registers, with one load in its loop: `orient3d/wide_exponents` takes
  52.41 to 52.57 at sixteen placements. The portable build of the integer
  stage (test only) has such a pair in the row of its 6 x 9 product, with a
  second load that reads two limbs from the middle of the row before, and
  as with such a load in the row of ten limbs nothing is to be seen:
  `insphere/wide_exponents`
  with that build takes 207.4 to 209.8 cycles at sixteen placements of the
  whole program, without a block of four.
- **What is not known.** What the processor does: which part of it this
  is, and why two taken branches in front of the first load, or the two
  loads in the other order, take the effect away. A pair of loads with
  such addresses in other code may therefore cost anything between nothing
  and what it costs here: it is a place to measure, and
  `tools/check_row_alignment.py`, which finds such pairs, says no more than
  that. What the bits above 12 do (10, 11 and 12 each count by
  themselves). Whether a load can also be made to wait by a load that is
  not in the same loop: every pair here was. Other processors: only the M4
  was measured.

### What the library does

`shewchuk_orient2d()` starts on a 64-byte boundary
(`SHEWCHUK_ALIGNED_ENTRY` in `src/predicates.cpp`, an attribute on the
definition, GCC and clang). A 4 KiB boundary can then only stand a multiple
of 64 bytes behind the entry, where a run ends anyway. An alignment of 32
would not do: that is GCC's slow placement above. With the entry aligned,
at 33 placements over a 4 KiB period per compiler (32 with LLVM 22): 128
bytes apart, and the one that puts a 4 KiB boundary inside the test, 64
bytes behind the entry. Medians of four processes per placement:

| | `uniform` | `stage_A0` | `stage_A` | `mix_easy` |
|---|--:|--:|--:|--:|
| Apple clang 21 | 4.11 to 4.13 | 4.11 to 4.13 | 4.11 to 4.13 | 5.41 to 5.49 |
| LLVM 22 | 4.11 to 4.13 | 4.11 to 4.13 | 4.11 to 4.15 | 5.44 to 5.49 |
| GCC 16 | 4.31 to 4.33 | 4.31 to 4.34 | 4.31 to 4.33 | 5.61 to 5.63 |

The fastest process of every placement read 4.11 on `uniform` with the two
clangs and 4.31 with GCC, and the placement with the boundary inside the
test read 4.11 and 4.31 like the others. (An earlier scan of 64 placements
per compiler, on a build in which the other seven public functions were
aligned as well, read the same.)

Only that function, for two reasons. The first filters of the other three
predicates do not need it (above). And an aligned function in the middle of
an object is not free: the padding in front of it moves the code behind it
relative to the code in front of it, and rows of the slow stages then
cost what they cost at none of the 32 placements of the unpadded object
that were measured for them (Apple clang). With all eight public functions aligned
(measured, not merged), rows of the slow stages took up to 1.0% more with
the two clangs (`orient2d` on degenerate input and one mixture of
`orient3d`; with Apple clang also `incircle` on degenerate input) and up to
2.3% less (the other `orient3d` rows) than the library of `main` with its
integer stage within 36 bytes of the same address modulo 4096. With the two
clangs `shewchuk_orient2d()` is the first
function of the library's object, so the object is byte for byte the one
without the attribute and only asks for another alignment; with GCC 32
bytes of padding stand in front of the function, and the three first
filters and the `_sign` functions behind it move by that much. No
instruction of the library changed (every function of its object was
compared, with the three compilers).

**What is promised** is one address: with GCC and clang, the out-of-line
function `shewchuk_orient2d` starts on a multiple of 64. The attribute is
in the source, so that holds for a consumer's flags (`-O0`, `-Os`,
`-falign-functions=1`, `-ffunction-sections`, link-time optimization:
`library.entry_alignment_lto`), and `library.entry_alignment` reads the
addresses in a linked program. With clang the four `shewchuk_<name>_sign()`
have alignments of their own, for reasons of their own: a multiple of 32
bytes for `shewchuk_insphere_sign()`, a multiple of 16 for the other three
([The sign-returning functions](#the-sign-returning-functions);
`library.sign_entry_alignment`). **What is not promised:**

- **A copy of the test that is not that function.** A link-time optimizer
  that sees the caller and the library together may inline the first test
  into the caller. In a project that adds this one with
  `add_subdirectory()` and sets `CMAKE_INTERPROCEDURAL_OPTIMIZATION=ON`,
  Apple clang 21 and LLVM 22 (`-flto=thin`) did: a loop that counts the
  positive results of `shewchuk_orient2d()` then has no call in it (32
  instructions with the test inlined), while the function itself stands on
  a 64-byte boundary and that loop never calls it. Where such a loop lies
  is the caller's, and the alignment decides nothing about it. GCC 16
  (`-flto=auto`) kept the call in the same program.
- **`shewchuk_orient2d_sign()`**, which contains its own copy of the test
  (the compilers inline it). When this section was written it was not
  aligned and the harness did not measure the `_sign` functions; a separate
  loop around it did, with the 4 KiB boundary 0 to 40 instructions behind
  its entry and at four places far from it (Apple clang, the library
  without the alignment, uniform input): 22.8 to 23.7 cycles per call, the
  highest with the boundary one instruction behind the entry, while the
  value form in the same programs took 4.15. The function then branched on
  the sign of the result, which nothing can predict on random input, and
  next to that the placement moved it by about 4%: not a reason to align
  it. It has no such branch any more and takes 5.01 cycles in the
  harness's summing loop
  ([The sign-returning functions](#the-sign-returning-functions)). With
  clang it now starts on a multiple of 16 bytes, for a reason given there
  that has nothing to do with this one, and at 64 link placements over a
  4 KiB period it took 5.01 to 5.02 cycles: its 36 instructions are three
  runs, and a 4 KiB boundary a multiple of 4 instructions behind the entry
  leaves them three. With GCC it is still where the compiler puts it, and
  was not scanned. A link-time optimizer no longer inlines it into a
  caller, as it may the value-returning function of the point above
  (`SHEWCHUK_NOINLINE`, for
  [another reason again](exactness.md#callers-flags-and-link-time-optimization)).
- **MSVC**, which has no such attribute: nothing changes there.
- **A build instrumented with clang's `-fsanitize=function`** (part of
  `-fsanitize=undefined` in LLVM 22): the entry lies 8 bytes behind the
  boundary, where the sanitizer puts a signature.
- **Other processors.** Only the M4 was measured: whether another one has
  such a rule is not known, and the hosted x86-64 measurements of this page
  were taken without the alignment.

**The two products by a factor of ten limbs start on a 512-byte boundary**
with clang on arm64 (`mul_out_of_line<5, 10>()` and `<10, 10>()` in
`src/integer_stage.h`, an attribute on two explicit specializations, issue
#105). Behind such a boundary the first of the two loads
([above](#two-loads-256-bytes-apart)), 56 bytes into the function, lies in
the first half of a 512-byte block and the second in the other half: their
addresses differ in bit 8 and never in bit 9. No instruction changed: what
the two clangs write as assembly for the whole library differs from that of
the revision before in two lines, the alignment directives in front of the
two functions, and the machine code of each of the 63 functions of the
object is the same word for word. GCC's object is the same byte for byte
(the attribute is for clang only: GCC 16 has no such pair of loads in these
functions, and an attribute would take the alignment that GCC gives its
functions by itself away from them).

`orient3d/wide_exponents`, CPU cycles per call, three processes per
placement, the range of their medians (load average 4 to 6):

| | Apple clang 21 | LLVM 22 |
|---|--:|--:|
| the library of the revision before, the code in front of the integer stage 0 to 960 bytes longer, 16 placements 64 bytes apart | 51.97 to 52.30 at 12, 56.67 to 56.94 at 4 | 52.38 to 52.68 at 12, 56.77 to 57.33 at 4 |
| the library now, the same 16 placements | 52.06 to 52.45 | 52.34 to 52.75 |
| the same in steps of one instruction, 0 to 60 bytes | 52.06 to 52.34 | 52.33 to 52.73 |
| the code behind the product 0 to 960 bytes further on, 16 placements | 52.08 to 52.45 | 52.41 to 52.85 |
| the library as a whole at the 8 places a linker can give it in 4 KiB | 52.19 to 52.42 | 52.31 to 52.57 |
| the same 8 places, measured again with the sign-returning functions as they are now in the library (load average 5 to 7) | 51.97 to 52.05 | 52.18 to 52.25 |
| the library of the last revision without the alignment, as a whole at 16 placements 64 bytes apart (load average 1.5 to 3) | 51.96 to 52.24 at 12, 56.53 to 56.54 at 4 | 52.21 to 52.27 at 12, 56.65 to 56.74 at 4 |

The last two rows were measured later than the rest. Everything in this
section and in [Two loads 256 bytes apart](#two-loads-256-bytes-apart)
that is not said to be measured again was measured
before the sign-returning functions were rewritten
([The sign-returning functions](#the-sign-returning-functions)): with a
library that differs from the present one in those four functions and in
nothing else (every other function has the same instructions at the same
offset), in a benchmark whose harness did not have their loops yet, so
that the libraries were linked at other addresses than they are now. At
the eight places of the last row but one, the other three rows with wide
exponent ranges read 8.79 to 8.84 (`orient2d`), 144.2 to 144.4
(`incircle`) and 121.4 to 122.4 (`insphere`) with Apple clang, and 8.77
to 8.82, 143.9 to 144.1 and 121.8 to 122.6 with LLVM 22.

The fastest process of each placement reads 52.00 to 52.26 and 52.27 to
52.51 in the second row: 0.5%. On the workload of tier 5 alone (above; a
copy of the harness, Apple clang), at the 16 placements of the second row:
`orient3d` 805.9 to 808.9 cycles and `incircle` 1,186 to 1,188, where the
library of the revision before reads 937 and 1,534 at four of sixteen
placements of the one product and of the other. With the padding in front of the second
function of the object, everything behind `shewchuk_orient2d()` moves in
steps of 64 bytes and the product stays on its boundary, 512 bytes further
on for every 512 bytes of padding. As the benchmark of the revision before
is linked, the product lies at a fast place with Apple clang and at a slow
one with LLVM 22, where the row is 0.915 of what it was (57.16 to 52.27,
95% interval 0.914 to 0.915, 12 rounds; 0.9145 to 0.9149 in four runs).
GCC 16's benchmark program is the same file byte for byte. That is how the
benchmark was linked then. Where a link puts the product is the harness's
doing as much as the library's: with the loops of the sign-returning
functions in the harness, the benchmark of the last revision without the
alignment has the product at a fast place with both compilers (the first
of the two loads 24 bytes behind a multiple of 1024 with LLVM 22, 824 with
Apple clang; the same in a build that records no revision), and against
it as linked the row reads what it read: 52.27 and 52.23 with LLVM 22
(0.9993, 95% interval 0.9986 to 0.9997), 51.97 and 51.97 with Apple clang
(0.9998, 0.9989 to 1.0003), 12 rounds each. With the library without the
alignment at one of the four placements of every sixteen that put the
product at a slow place (its program linked again with padding in front of
the library; the last row of the table), against the library now as
linked, the row is 0.9220 with LLVM 22 (56.63 to 52.20; 0.9212 to 0.9224)
and 0.9183 with Apple clang (56.59 to 51.97; 0.9179 to 0.9190), and the
other three rows with wide exponent ranges do not differ.

**The other 49 rows** against the revision before as it happened to be
linked. No row is slower by the rule for a reason other than where the two
libraries lie, and two kinds of row move with that:

- **`orient2d/mix_grid` with LLVM 22 is slower by the rule**: 1.0065 (95%
  interval 1.0003 to 1.0163) in a run of 12 rounds and 1.0178 (1.0170 to
  1.0186; 8.42 to 8.57 cycles) in 36; the review of the change read 1.0051
  (0.9909 to 1.0157, undecided) and 1.0029 (1.0008 to 1.0107), and the
  runs before it "no difference" (12 rounds, and 24: 1.0004, 0.9871 to
  1.0084) and undecided (12 rounds). It is where the benchmark of the
  revision before happened to be linked. With this compiler the row has
  two values, about 8.41 and 8.56 cycles, and a process reads the one or
  the other, with both libraries and at every placement (the scatter from
  process to process that this row is known for; what decides for a
  process was not found). A placement changes the share, and at three
  neighbouring placements of the library of the revision before most
  processes read the low value. Two scans, nine processes per placement,
  counting the processes that read less than 8.47 cycles; a place is the
  offset of the entry of `shewchuk_orient2d()` in its 4 KiB page. The
  first scan covered a quarter of the 4 KiB period: 16 places 64 bytes
  apart, from 3776 to 640 in the next page (load average 4.5 to 5.6). The
  second, made by a second review of the change, covered the whole period,
  all 64 places (load average 3.3 to 4.5):

  | the entry of `orient2d` at | first scan (16 of the 64 places) | second scan (all 64) |
  |---|--:|--:|
  | 3712 | not scanned | 8 of 9, and 8 of 9 again |
  | 3776 | 6 of 9 | 8 of 9 |
  | 3840 | 6 of 9 | 8 of 9 |
  | the other places of the library of the revision before | 11 of 126 at 14 places | 57 of 549 at 61 places |
  | the eight places a linker can give the library now | 5 of 72 | 14 of 72 |

  The three places do not come back every 1 KiB: in the second scan 640,
  1664 and 2688 read 0, 1 and 2 of 9 (640 in the first scan: 0 of 9), 704,
  1728 and 2752 read 2, 2 and 0, and 768, 1792 and 2816 read 0, 1 and 1. Of
  the 61 other places the highest are 3072 with 5 of 9 and 3136 with 4 of
  9, and no other has more than 3 (at 3072, a multiple of 512, the library
  now reads 3 of 9 in both scans). The medians of the second scan: 8.41 to
  8.43 at the three, 8.42 at 3072, 8.48 to 8.68 at the other 60, and 8.53
  to 8.56 at the eight places of the library now (with the first scan, in
  a run of five processes per placement at a load average of 5.5 to 6.0:
  8.43 and 8.42 at 3776 and 3840, 8.48 to 8.57 at the other fourteen, 8.51
  to 8.57 at the eight). Where the benchmark of the revision before has
  the library depends on the harness in front of it: at 3776 where the
  build records the name of the revision in the harness, as
  `tools/compare_revs.py` builds a revision (the build of the comparisons
  and of the first scan), and at 3712 in a plain build of the same source,
  which records none (the second scan); the library's object is the same
  file in both. Both are among the three. The rounds of the comparisons
  show the two values as well: 30 of 36 ratios at 1.014 to 1.022 and 6
  between 0.996 and 1.005; in the review's 36, twelve at 1.015 to 1.022,
  nineteen between 0.996 and 1.011, five at 0.982 to 0.990. The row runs
  `orient2d`'s first test and `orient2dadapt()`, the first two functions
  of the object, which did not change and did not move relative to each
  other; what changed for them is where a link can put them: the aligned
  library starts on a multiple of 512 bytes, and none of the three places
  is one. The 1.8% is the luck of about 3 links in 64 (the library of the
  revision before is aligned to 64 bytes, so a link gives it one of 64
  places in 4 KiB), which the alignment takes away, and not a cost of the
  code: at the eight places that the library now can have, the library of
  the revision before read 8 of 72 in the second scan. Why these three
  places, and whether the 5 of 9 at 3072 is a fourth, was not examined.
  (`orient2d/mix_surface` in the same runs: 1.0072, 1.0056 to 1.0091, in
  the 36 rounds, no difference by the rule; 39.08 to 39.61 at the sixteen
  places and 38.95 to 39.50 at the eight.) With Apple clang the row
  scatters in the same way and no placement stands out (8.55 to 8.63 for
  the library of the revision before and 8.59 to 8.62 now, in the review's
  scans): undecided in two runs of 12 rounds, slower in the review's run
  of 12 (1.0127, 1.0010 to 1.0205), no difference in 24 rounds and in 36
  (0.997, 0.991 to 1.005, and 0.9994, 0.9986 to 1.0025); `mix_surface`
  undecided in the three runs of 12 and no difference in 24 and in 36.
- **Three `incircle` rows of the integer stage read higher with LLVM 22 in
  every run**: `degenerate_53bit` by 0.5% to 0.8%, `degenerate_lattice` by
  0.3% to 0.6% and `stage_C` by 0.1% to 0.4%, in six runs of the suite or
  of `incircle` (two of 12 rounds before the review of the change, the
  review's 12 and 36, and 12 and 36 after it). By the rule
  `degenerate_53bit` is slower in one of the six, the review's 12 rounds
  (1.0076, 1.0041 to 1.0108), and `degenerate_lattice` undecided in one,
  the first, which ran while the machine was in other use (1.0060, 0.9992
  to 1.0108; 24 rounds right after it: 1.0061, 1.0034 to 1.0091). Every
  other verdict on the three rows is "no difference", with the whole
  interval above 1.0: in the 36 rounds after the review `degenerate_53bit`
  1.0058 (1.0044 to 1.0085), `degenerate_lattice` 1.0039 (1.0027 to
  1.0050), `stage_C` 1.0027 (1.0005 to 1.0043). (The other three rows of
  that stage, `near_degenerate`, `stage_B` and `stage_Bx`, read between
  0.1% lower and 0.4% higher, no difference in every run.) The padding in
  front of the first aligned product
  moves the code between the two products by 736 bytes, which is 32 bytes
  within a 64-byte line (`orient3dadapt()` starts 20 bytes behind a line in
  the revision before and 52 now), and these rows depend on that slot by
  about 1.5% ([below](#when-a-beforeafter-measurement-needs-a-scan)). With
  everything behind the first product moved over one line in steps of an
  instruction (three processes per placement), the two libraries have the
  same range: `degenerate_53bit` 73.43 to 74.65 before and 73.49 to 74.54
  now (as linked 73.66 and 74.12), `degenerate_lattice` 72.82 to 73.86 and
  73.15 to 74.19 (73.22 and 73.61), `stage_C` 73.23 to 74.35 and 73.18 to
  74.14 (73.37 and 73.59). The same range is all that these scans show:
  with three processes per placement, the two libraries differ at one and
  the same slot by up to 1.1 cycles (`degenerate_53bit` with
  `orient3dadapt()` 4 bytes behind a line: 74.59 before and 73.49 now).

Every other row is no difference by the rule: with LLVM 22 the 48 others
in the run of 12 rounds that reads `mix_grid` slower (one of them,
`insphere/mix_grid`, half a percent higher in that run and in every other:
the last point but one of the list below); with Apple clang 43,
47 and 47 of the other 49 in three runs of 12 rounds, and each of the
remaining ones in another of these runs or in more rounds.

**Measured again, against another link.** All of that compares two links,
and the harness in front of the library has changed since (above). The
suite again, the last revision without the alignment against the library
now, each as its benchmark is linked today (12 rounds per compiler, load
average 4):

- **`orient2d/mix_grid` is not slower any more**, with either compiler:
  8.56 and 8.47 cycles with LLVM 22 (0.9933, 95% interval 0.9819 to
  1.0015) and 8.55 and 8.42 with Apple clang (0.9950, 0.9815 to 0.9992);
  `mix_surface` 0.9952 (0.9842 to 1.0012) and 0.9947 (0.9873 to 0.9998).
  The library without the alignment now has the entry of `orient2d` 384
  bytes into its page with LLVM 22 and 2048 with Apple clang, none of the
  three places, and the library with it 512 and 2560. The rounds still
  show the two values of the row (ratios near 0.98 and near 1.00), and
  this time it was the library with the alignment whose processes had the
  low one more often. What decides is as unknown as it was.
- **The `incircle` rows of the integer stage with LLVM 22** read as they
  did, with other rows in front: `degenerate_lattice` 1.0079 (1.0047 to
  1.0107), slower by the rule, `stage_Bx` 1.0082 (1.0038 to 1.0090),
  `stage_C` 1.0047, `stage_B` 1.0029, `near_degenerate` 1.0020, and
  `degenerate_53bit`, the highest of the earlier runs, 0.9900 (0.9893 to
  0.9932). In 36 rounds of the twelve `incircle` rows right after, every
  row is no difference: `degenerate_lattice` 1.0077 (1.0061 to 1.0088),
  `stage_Bx` 1.0049 (1.0036 to 1.0061), `near_degenerate` 1.0043, `stage_C`
  1.0041, `stage_B` 1.0036, `degenerate_53bit` 0.9945 (0.9924 to 0.9987).
  `orient3dadapt()` starts 20 bytes behind a 64-byte line without the
  alignment and 52 with it, as before, so the scans above apply to these
  two libraries (they were not made again). Both libraries as a whole at
  the placements a link can give them (16 of the 64 for the one, the eight
  of the other; three processes each, load average 2), the range of the
  medians: `near_degenerate` 71.72 to 72.17 without the alignment and
  72.12 to 72.47 with it, `degenerate_lattice` 72.58 to 73.31 and 73.12 to
  73.37, `degenerate_53bit` 73.02 to 73.28 and 73.43 to 74.08, `stage_B`
  72.74 to 73.64 and 73.10 to 73.42 (without two placements of the first
  library whose three processes disagreed by more than 3%, at 73.20 and
  73.87), `stage_Bx` 72.85 to 73.53 and 73.11 to 73.97, `stage_C` 72.77 to
  73.41 and 72.88 to 73.49. So with LLVM 22
  these rows cost 0.3% to 0.8% more with the alignment at most places a
  link can give either library: that fits what the 32 bytes within the
  line do to them (the scans above), and it is not what a link draws. (Why
  `degenerate_53bit` reads lower with the alignment in the two comparisons
  and higher in the scan was not examined. The programs of a scan stand at
  other paths and get other arguments than those of a comparison, and
  [the stack moves with both](#comparing-two-revisions).) With Apple
  clang, whose padding in front of the first product is a multiple of 64
  bytes, `orient3dadapt()` starts 52 bytes behind a line in both
  libraries, and the six rows read 0.9984 to 1.0043 (no difference).
- **`insphere/mix_grid` with LLVM 22 reads half a percent higher with the
  alignment, in every run**, and the accounts above do not name it. It is
  no difference by the rule, with the whole interval above 1.0, in each of
  the four runs of the suite whose tables came with the change (12 rounds
  each): 1.0043 (1.0014 to 1.0072), 1.0044 (1.0036 to 1.0062) and 1.0052
  (1.0044 to 1.0059) against the revision before as it was linked then,
  and 1.0060 (1.0027 to 1.0077; 42.80 and 43.05 cycles) in the run of
  this section. A third review of the change found it and measured it
  again (its measurements, not repeated since): 1.0054 (1.0041 to 1.0074)
  in 12 rounds of the suite, 1.0052 (1.0045 to 1.0067; 42.80 and 43.03)
  in 36 rounds of the `insphere` rows, and 1.0087 (1.0078 to 1.0109),
  slower by the rule, in a run of 12 rounds during which the machine went
  to sleep twice. It goes with the object and not with the link: the
  library without the alignment reads 42.66 to 42.85 at 16 placements 64
  bytes apart, and the library with it 42.88 to 43.01 at its eight places
  (three processes each, load average 4; `insphere/mix_easy` in the same
  scans: 29.89 to 30.07 and 29.92 to 30.04). With LLVM 22 the paddings in
  front of the two products are 416 and 264 bytes, so everything behind
  the second product, which is `incircleadapt()` and the whole integer
  stage of `insphere`, lies 680 bytes further on, 40 bytes within a
  64-byte line: the first function of that stage
  (`integer_stage::insphere()`, the one that takes a `Request`) starts 56
  bytes behind a line without the alignment and 32 with it (`nm` on the
  two objects). That is the kind of move that the `incircle` rows go
  with. That it is the cause here was not shown: this row was not scanned
  in steps of an instruction, as those were, and with Apple clang, whose
  paddings move the same code by 420 bytes, 36 within a line, the row
  reads what it read (0.9984 in the run of this section; 0.9998, 0.9984
  to 1.0013, in the review's). Two rows of the same code read lower with
  the alignment in the same four runs, each time with the whole interval
  below 1.0: `insphere/degenerate_lattice` 0.9942 to 0.9964 and
  `insphere/stage_Bx` 0.9957 to 0.9975.
- **Every other row** is no difference by the rule in that run: all 50
  with Apple clang (0.9930 to 1.0043, the largest upper end 1.0070), the
  other 49 with LLVM 22 (0.9900 to 1.0082, the largest upper end 1.0090),
  `insphere/mix_grid` among them.

It costs padding: 420 bytes of the library's code with Apple clang 21 and
680 with LLVM 22 (151,764 to 152,184 and 151,336 to 152,016 bytes), at most
1,016. With LLVM 22 it also takes from the code behind each product the
slot that code had in a 64-byte line (the two paddings are 32 and 8 bytes
more than a multiple of 64), and rows that run that code read higher: the
six `incircle` rows of the integer stage by 0.3% to 0.8% and
`insphere/mix_grid` by about 0.5% (above), which the rule calls no
difference in most runs and slower in some. (With Apple clang the code
behind the second product moved within its line as well, by 36 bytes, and
no row reads higher in every run.) The new slots stay: a change of the
code in front of an aligned product is taken up by its padding, or moves
everything behind it by 512 bytes (with 0 to 960 bytes more in front of
the integer stage, LLVM 22, `orient3dadapt()`, `incircleadapt()` and
`wide_insphere()` stay 52 bytes behind a line), so only a change of the
product itself or of the code behind it moves that code within its line
again. And one function aligned to 512 bytes makes the text of the whole
object aligned to 512 bytes, as the project builds it: with clang on arm64
every function of the library now has the same address modulo 512 in every
link, and a linker can put the library at 8 places in 4 KiB where it had 64.

**What is promised** is two addresses, with clang on arm64, and
`library.row_alignment` reads them, and the two loads, in a linked program
([testing.md](testing.md)). **What is not promised:** a product that a
compiler inlines into its caller (a link-time optimizer may: where the row
then lies is not decided here); another compiler's code, in which other
loads may lie 256 bytes apart (GCC 16 has three such pairs in the loop of
its 10 x 15 product, each with a second load that reads a value which was
put on the stack in front of the loop and waits for no store of the loop;
not measured: no workload reaches that tier of `insphere`; clang 18 for
arm64 Linux, a leg of the CI, has two in the same product, which
`library.row_alignment` lists there and no machine of this project can
time); the wide tier's `mul_limbs()`, whose loops are shorter than 256
bytes; clang-cl for arm64 Windows, which takes the attribute and which no
leg builds; MSVC; other processors. The test-only builds of the same
source (`src/test_hooks.h`; the portable integer stage) get the attribute
as well, which is harmless and, for the portable build, whose products
have other code, of no use.

#### When `library.row_alignment` fails

On macOS the test fails for a pair of loads 256 or 768 bytes apart in the
loop of *any* multi-limb product. In one of the two aligned products it
fails if a link can give the two addresses that differ in bit 8 and bit 9
only: that is the promise, broken. In another product it fails wherever
the function lies, because nothing in the source holds it there, and the
test says that and not what a link can do: with the two products aligned
the code of the library's object is aligned to 512 bytes, every function
keeps its place in a 512-byte block in every link (read in three linked
programs per clang, and in one linked with `-dead_strip`), and it is the
next change of the code in front of the product that moves the pair. For
such a product the failure is a tripwire: the relation of the
addresses is necessary for the effect and not sufficient
([above](#two-loads-256-bytes-apart)), so the pair may cost a tenth of the
product's rows or nothing, and only a measurement says which. It can fail
with no change of the project: a new compiler in the hosted macOS image
writes other code (as the counters of a coverage tree do: LLVM 22 then has
such pairs in four products, which is why the test is skipped there).

- **Whoever sees it** (the author of the pull request whose change moved
  the code; for a failure of `main` after an image update, whoever notices)
  opens an issue with the test's output, which names the product, the two
  loads and their offsets, and names the product in
  `row_alignment_known_pairs` of `tests/CMakeLists.txt`, with the issue.
  The test then lists the pair as known and passes. A name whose product
  has no such pair fails it, so the entry cannot outlive the pair, and the
  two aligned products cannot be named. For the same reason a name stands
  under a condition on the compiler whose code has the pair, wherever
  another clang for arm64 macOS (Apple's, LLVM's) has none in that product.
- **The measurement** needs an Apple M-series machine (the development
  machine, while holding the benchmark lock; no hosted runner has a cycle
  counter): `tools/placement_functions.py --build-dir BUILD --only
  'PRODUCT' --pads 0:1024:64` with a `--pred` and `--workload` that reach
  the product. No workload of the standard suite reaches tier 5 of
  `incircle` or of `insphere`; for those, one more workload in a copy of
  the harness, as for the 10 x 10 product above.
- **If the row has two values**, the product gets its alignment like the
  two (an explicit specialization in `src/integer_stage.h`, the pair in
  `ALIGNED_PRODUCTS` of the script) and leaves the list. **If it has one**,
  the name stays, with the measurement in the comment next to it.

### When a before/after measurement needs a scan

- **A change of the library** no longer moves the entry of `orient2d`
  relative to a line, and it does not move the timed loop: the harness's
  objects are linked in front of the libraries, and the text of a program
  that contains an aligned function starts on a 64-byte boundary. (Aligning
  the entry did move the loop, once: the text of the harness used to start
  on a 4-byte boundary with the two clangs and now starts 56 bytes later.
  The two products that are aligned to 512 bytes moved it once more: with
  the two clangs the text of a program that contains the library now starts
  on a 512-byte boundary, in the benchmark 64 bytes later than before. The
  first-test rows of `orient2d` read 4.11 before and after with both
  compilers; one loop of the sign-returning functions, which a 4 KiB
  boundary had cut, gained a cycle with Apple clang:
  [The sign-returning functions](#the-sign-returning-functions).)
  It does move everything behind the place where the library's code grew or
  shrank, up to the next function that is aligned: see the last points.
- **With the two clangs the attribute also fixes where the library starts
  in a 64-byte line**, and rows of the slow stages depend on that by 1% to
  2%. The text of the library's object used to be aligned to 4 bytes, so a
  link put it at one of 16 instruction slots; with one function aligned to
  64 bytes, the text of the whole object is (as the project builds it; a
  build that gives every function a section of its own, or link-time
  optimization that merges the library into a caller's code, need not keep
  the functions together). The library of the revision before the
  alignment, linked at each of the 16 slots (LLVM 22, three processes
  each): `orient2d/degenerate_lattice` takes 25.62 to 25.67 cycles where the
  library starts on a multiple of 16 bytes, and 25.57 to 25.63, 25.46 to
  25.50 and 25.39 to 25.42 where it starts 4, 8 and 12 bytes past one;
  `orient2d/stage_Bx` 23.33 to 23.41 on a multiple of 8 and 23.28 to 23.30
  otherwise; the `incircle` rows of the integer stage between 72.6 and
  73.9 with no such order; `insphere` on degenerate input 223 to 225 at 14
  slots and 227 to 229 at two. Apple clang shows the same order for
  `orient2d/degenerate_lattice` (25.66 to 25.72 down to 25.41 to 25.56) and
  73.0 to 74.4 for `incircle/degenerate_lattice`. A link used to draw one
  of the slots; now every link has the first, which is a slow one for some
  rows and a fast one for others (slow for `orient2d/degenerate_lattice`
  with both compilers, near the top for `incircle` with LLVM 22, the
  fastest for `incircle/degenerate_lattice` with Apple clang). A comparison
  across the revision that brought the alignment therefore shows
  differences that are no change of the code. Against the revision before
  it as that happened to be linked, `orient2d/degenerate_lattice` reads
  0.8% to 1.0% higher with both clangs, and the `incircle` rows of the
  integer stage 0.4% to 0.9% higher with LLVM 22 and 0.4% to 1.1% lower
  with Apple clang and with GCC. With the two clangs, whose library has the
  same bytes with and without the attribute, the earlier library linked at
  the new address shows these differences against itself as linked, and
  none against the aligned library on any of the 50 rows.
- **A change of the harness, or of anything linked in front of
  `bench/kernel.cpp`**, used to move the timed loop: if the first-test rows
  of `orient2d` (`uniform`, `stage_A0`, `stage_A`, and with them `mix_easy`,
  `mix_grid`, `wide_exponents`) moved together by a tenth of a cycle or by
  a whole one and the change could not explain it, the loop of one of the
  two builds lay at a bad place. Since every timed loop starts at a fixed
  place in a block of 256 bytes of its own
  ([The harness's own placement](#the-harnesss-own-placement)), such a
  change moves a loop by whole blocks or not at all, and at none of the
  16 places a link can give it does a 4 KiB boundary cut it or its
  closing branch stand where it costs a tenth: the rows of the first
  test, and `uniform` of the other three predicates, read the same at
  all 16 with the three compilers. That is what was measured to be flat,
  and it is not every row. **With LLVM 22, `orient3d/mix_grid` and
  `orient3d/mix_surface` read up to 2% more at some of the 16 places**:
  they follow how far the loop lies from the library in a 4 KiB period
  ([What is not fixed](#what-is-not-fixed)). A change that makes the
  harness's code in front of `bench/kernel.cpp` 256 bytes or more longer
  or shorter, or that moves the library by 512 bytes, changes that
  distance, and with it these two rows by up to 2%, which is a verdict
  by the rule. So when those two rows
  of LLVM 22 move in a comparison and the change is not in the code they
  run, scan both builds: `tools/placement_scan.py --build-dir BUILD
  --where harness --pads 0:4096:256 --pred orient3d --workload
  mix_grid,mix_surface`. If the two builds read the same range over
  their 16 places and differ in which place the link gave them, the
  difference is the place's. The test `bench.loop_placement` reads where
  the loops lie in
  the built harness, and it judges all of it only in an optimized build on
  macOS for arm64: in CI those are the two legs with Apple clang, the two
  Linux legs for arm64 judge where the loops lie and list the rest, and
  every other leg reports the test as skipped. The harnesses that are
  measured with GCC 16 and LLVM 22 on macOS are checked where somebody runs
  `ctest` in their build tree and where `tools/bench_suite.py` measures
  them, which runs the check first, and nowhere else: before a harness
  that was changed is measured with another tool (`tools/compare_revs.py`,
  a scan), run it. A comparison of a harness of an earlier
  revision with a later one still shows where the earlier one's loop
  happened to lie: scan the earlier build with `--where all --pads
  0:64:4`. The row of padding 0 is the build as it is; if it reads higher
  than the rows around it, the difference is the loop's.
- **A change of the library that moves a frame of the integer stage**
  moves rows with it, in every process. The stack pointer of the timed
  calls stands at one place now, so where a frame of the library lies in
  its 64-byte line is no longer drawn per process: it is fixed by the
  frames above it. With LLVM 22 the `insphere` rows that reach the integer
  stage read about 0.9% higher at one of the four places a stack pointer
  can have in a line than at the other three
  ([The stack of the timed calls](#the-stack-of-the-timed-calls):
  `degenerate_lattice` 211.4, 211.4, 212.8, 211.3 cycles at 0, 16, 32 and
  48 bytes; in the review's scan 210.96, 210.98, 212.77, 210.84, and
  `near_degenerate` 214.0, 213.3, 215.4, 213.8). A change that makes a
  frame above the integer stage 16 bytes larger or smaller therefore moves
  those rows by that much in every round of a comparison, which is enough
  for a "slower" that is no slower code (an interval around 1.009 reaches
  1.01). Before such a difference is believed, run
  `tools/stack_scan.py --stack-offset 0:64:16` on both builds: if the two
  builds read the same four values and differ in which offset has which,
  the difference is where the frame lies.
- **A number that is to be quoted** (the README, a comparison with another
  library): from a harness whose loops have their place, and whose results
  say so (`"placement"` in the context of every result). A number of an
  earlier harness has to be checked as above.
- **`orient3d/wide_exponents` across the revision that aligned the two
  products.** In results of earlier revisions, with the two clangs, that row
  is 52.0 or 56.5 cycles (LLVM 22: 52.3 or 57.2) depending on where the
  5 x 10 product happened to lie ([above](#two-loads-256-bytes-apart)): the
  9% slowdowns and speedups of that row that pull requests before issue
  #105 reported were of this kind, and a comparison across that revision
  shows 9% or nothing, depending on the link of the older side. From that
  revision on the row does not depend on the link.
- **With clang on arm64 a linker moves the library in steps of 512 bytes
  now**, and so does `tools/placement_scan.py --where library`: a padding
  of 64 bytes moves the library by 512 bytes or not at all, and the tool
  names the paddings that gave one program
  ([above](#link-placement)). What a change of the library's code
  does is something else: it moves the code behind it by its own length, up
  to the next aligned product, whose padding takes the change up, and
  everything behind that product in steps of 512 bytes.
  `tools/placement_functions.py --from FUNCTION` does the same with padding
  (the second function of the object, `orient2dadapt`, for everything
  behind `shewchuk_orient2d()`).
- **A new loop with two loads 256 or 768 bytes apart** is what to look for
  when a row of the integer stage takes one of two values that are a
  twelfth or so apart: `tools/check_row_alignment.py` lists the pairs of
  the multi-limb products of a program, and `tools/placement_functions.py
  --only` moves the function that has one.
- **The other rows** depend on the placement much less. The whole standard
  suite at 16 placements of the library within 1 KiB, 64 bytes apart (all
  eight public functions aligned in this measurement), the fastest of three
  processes per placement (load average 12 to 19):

  | | rows within 1.0% | within 1.5% | the largest ranges |
  |---|--:|--:|---|
  | Apple clang 21 | 36 of 50 | 44 | `orient3d/wide_exponents` 9.0%, `orient2d/mix_surface` 2.9%, `orient2d/mix_grid` 2.3% |
  | LLVM 22 | 28 of 50 | 36 | `orient3d/wide_exponents` 9.9%, `orient3d/stage_B` 2.7%, `incircle/mix_grid` 2.6% |
  | GCC 16 | 39 of 50 | 47 | `incircle/stage_B` 2.0%, `incircle/stage_Bx` 1.7% |

  That is what a before/after of an unrelated change can show on a row of
  the slow stages without any of it being the change's. Before such a
  difference is believed, scan both builds (`tools/placement_scan.py` with
  the row's `--pred` and `--workload`: `--pads 0:1024:64` for GCC's library
  and for a library of a revision before the two products were aligned;
  with clang on arm64 now `--pads 0:4096:512`, the eight places a linker
  can give the library, and `tools/placement_functions.py --from
  orient2dadapt --pads 0:1024:64` for what a change of the code in front of
  the integer stage does): if the two builds have the same values and
  differ only in which placements have which, the difference is the
  placement's.
- A scan must hold the machine as a measurement does. The tool marks cells
  whose processes disagree by more than 3% and prints, per workload, the
  range of the medians and of the fastest process of each placement. On a
  busy machine trust the second, or scan with `--cell chunk-median`: a
  process then counts with the median of its kept chunks instead of their
  total, and a few disturbed chunks among the kept ones do not move a
  median. With four threads spinning next to a scan of 17 placements of the
  aligned library (Apple clang, three processes each), the totals read 4.11
  to 4.35 on `uniform` and 4.11 to 4.58 on `stage_A`, with 22 of the 51
  cells of the three first-test workloads marked, and the median chunks
  read 4.11 at every placement on all three. For a workload whose calls
  all take the same path (`uniform`, `stage_A0`, `stage_A`) the median
  chunk is the total of a quiet machine. For a mixture it is another number
  than the harness reports (rule 6 of the protocol: the chunks differ in
  cost), good for comparing placements with each other and for nothing
  else.

## The harness's own placement

Three things that belong to the harness, and to no implementation, used to
decide a part of what a row reads: where the linker put the timed loops
(issue #106), where the stack of the process happened to lie (issue #124),
and how long the recorded revision string was. `bench/placement.h` fixes
all three, each with a check that reads a built harness. A fourth, what
the system does with the pages of the inputs (issue #141), is not a
placement and is fixed there too
([The pages of the inputs](#the-pages-of-the-inputs)). This section
has the measurements: what the harness of the revision before read
(commit 57612a0, built as `tools/compare_revs.py` builds a revision), what
decides it, and what the harness reads now (the harness of pull request
#129, with the library of that commit). All of it is the Apple M4. A
fifth thing was found afterwards and is checked, not fixed: the registers
that the compiler gives the summing loop
([The registers of the summing loop](#the-registers-of-the-summing-loop)).

### The timed loops

**What was found.** The harness before, linked again with padding in front
of everything (`tools/placement_scan.py --where all`, three processes per
placement, a quarter of the calls, with which a row of the first test
reads 4.13 where a full pass reads 4.11; load average 1.5 to 3.7). Its
loops had no alignment of their own, so every instruction of padding moved
them by one instruction (GCC's by 32 bytes):

| compiler | the loop around the first test of `orient2d` | placements | `uniform` | `stage_A0` | `stage_A` |
|---|---|--:|--:|--:|--:|
| Apple clang 21 (11 instructions, the call the 4th) | at 15 of the 16 slots of a 64-byte line | 15 | 4.13 to 4.14 | 4.13 to 4.15 | 4.13 to 4.14 |
| | the closing branch the first instruction of a line | 1 | 4.23 | 4.23 | 4.23 |
| | the closing branch the last instruction in front of a 4 KiB boundary | 1 | 4.23 | 4.23 | 4.23 |
| | a 4 KiB boundary in the part behind the call | 6 | 5.03 | 5.03 | 5.03 |
| | a 4 KiB boundary right behind the call | 1 | 4.13 | 4.14 | 4.14 |
| | a 4 KiB boundary in the part in front of the call | 3 | 5.03 | 5.03 | 5.03 |
| | the loop next to a 4 KiB boundary, none in it | 3 | 4.13 to 4.14 | 4.13 | 4.13 to 4.16 |
| LLVM 22 (the same loop) | at 15 of the 16 slots | 15 | 4.13 to 4.14 | 4.13 to 4.14 | 4.13 to 4.16 |
| | the closing branch the first instruction of a line | 1 | 4.23 | 4.23 | 4.23 |
| | the closing branch the last instruction in front of a 4 KiB boundary | 1 | 4.23 | 4.23 | 4.23 |
| | a 4 KiB boundary in the part behind the call, in the part in front of it | 6, 3 | 5.02 to 5.03 | 5.03 to 5.04 | 5.03 to 5.04 |
| | a 4 KiB boundary right behind the call | 1 | 4.13 | 4.13 | 4.13 |
| | the loop next to a 4 KiB boundary, none in it | 3 | 4.13 | 4.13 to 4.16 | 4.13 to 4.14 |
| GCC 16 (13 instructions, the call the 5th) | the closing branch the first instruction of a line: as `main` links it, and 64 bytes and 2,496 bytes further on | 3 | 4.32 to 4.33 | 4.33 | 4.33 |
| | the closing branch in the middle of a line | 3 | 4.23 | 4.23 | 4.23 to 4.24 |
| | a 4 KiB boundary in front of the closing branch, in front of the call | 2 | 5.03 | 5.03 | 5.03 |

So a result of the library with GCC measured with that harness contained
a tenth of a cycle of the harness on these rows (4.3 where the loop costs
4.2 at another place), and any change of the harness could have added a
whole cycle with any of the three compilers. (The files of the library that
were committed then were of an earlier revision, 27 November 2026, and read
4.22 with GCC; those committed now read 4.21 with each of the three
compilers.)

The loops of the sign-returning functions
([The sign-returning functions](#the-sign-returning-functions)) the same
way, on `uniform` (the summing loops also with a 4 KiB boundary moved
through the loops of `orient2d` and of `orient3d` in steps of one
instruction):

| compiler | loop | `orient2d` | `orient3d` | `incircle` | `insphere` |
|---|---|--:|--:|--:|--:|
| Apple clang 21 | summing, 16 slots of a line | 5.03 to 5.05 | 11.13 to 11.17 | 12.05 to 12.07 | 24.56 to 24.64 |
| | summing, a 4 KiB boundary inside a part of the loop | 6.03 to 6.04 (6 placements) | 12.04 to 12.08 (7) | not moved there | not moved there |
| | summing, the boundary right behind the call | 5.03 | 11.14 | | |
| | branching on the returned int, 16 slots | 23.45 to 23.84 | 32.23 to 32.33 | 32.88 to 33.00 | 49.37 to 49.84 |
| | branching on the returned double, 16 slots | 22.06 to 22.36 | 31.04 to 31.16 | 31.52 to 31.63 | 46.83 to 47.71 |
| LLVM 22 | summing, 16 slots of a line | 5.03 to 5.04 | 11.13 to 11.17 | 12.05 to 12.06 | 24.62 to 24.75 |
| | summing, a 4 KiB boundary inside a part of the loop | 6.03 to 6.06 (6) | 12.04 to 12.07 (7) | | |
| | summing, the boundary right behind the call | 5.04 | 11.13 | | |
| | branching on the returned int, 16 slots | 23.49 to 23.88 | 32.24 to 32.42 | 32.90 to 33.12 | 48.85 to 49.71 |
| | branching on the returned double, 16 slots | 22.06 to 22.41 | 31.04 to 31.15 | 31.53 to 31.66 | 46.80 to 47.89 |
| GCC 16 | summing, 10 placements 32 bytes apart | 4.28 to 4.29 | 11.33 to 11.34 | 13.19 to 13.21 | 25.27 to 25.32 |
| | branching on the returned int, 3 placements | 23.19 to 23.22 | 32.97 to 33.03 | 33.91 | 47.53 to 47.58 |
| | branching on the returned double, 3 placements | 23.49 to 23.54 | 31.90 to 31.92 | 32.43 to 32.44 | 47.27 to 47.33 |

- **A 4 KiB boundary through a summing loop costs a whole cycle** with the
  two clangs, as it does for the loop of the standard suite, and nothing
  right behind the call. The two places that cost the standard loop a
  tenth cost these loops nothing that this scan shows (5.03 and 5.04 for
  `orient2d` with the closing branch last in front of the boundary and
  first of a line; `orient3d` reads 11.17 at four of the sixteen slots
  where it reads 11.13 to 11.15 at the others, the slot with the closing
  branch first of a line among them). With GCC, whose loop for `orient3d`
  had the boundary between two instructions of the part behind the call at
  one of the ten placements, that placement reads 11.34 like the others:
  GCC has the first filter inside `shewchuk_orient3d_sign()`, and the call
  is not limited by how its instructions are taken in.
- **A loop that branches on the result depends on where it lies in a
  period of 32 bytes**, by up to 1.9% with the clangs: the loop of
  `orient2d` reads 23.45 to 23.51 with its first instruction 4 or 28 bytes
  behind a multiple of 32 and 23.66 to 23.84 elsewhere (Apple clang, the
  returned int); the loop of `insphere` on the returned double reads 46.83
  to 46.97 at the eight slots that are a multiple of 8 bytes and 47.61 to
  47.71 at the other eight (its part in front of the call is 16
  instructions, which one [run](#what-was-found) takes only from a
  multiple of 8). These loops cost half their cycles in mispredicted
  branches, and what a misprediction costs depends on where the code
  behind it lies. There is no place that is the right one. What a fixed
  place gives is one number in every link.

**What the harness does now.** Every timed loop is a function of its own
(20 of them: the summing loop and the latency loop of `bench/kernel.cpp`,
the summing and the two branching loops of `bench/sign_kernel.cpp`, each
for the four predicates), and in front of the loop stands
`SHEWCHUK_BENCH_LOOP_HEAD`: a branch to the next multiple of 256 bytes,
behind which the loop starts after a fixed number of instructions that do
nothing. Whatever is linked in front of a loop then moves it by whole
blocks of 256 bytes or not at all. A 4 KiB boundary can stand only between
two blocks, and every loop is shorter than its block. Where a loop's
branches lie in their 64-byte lines is the same in every link, and it is
chosen: the summing loops start on the boundary, so that the whole loop
lies in one 64-byte line (8 to 14 instructions with the three compilers);
the latency loops and the branching loops, which are longer than a line,
start 6 instructions behind it, which with the three compilers leaves
every branch that goes back in them at least three instructions away from
the start of a line (GCC's loop that branches on a double is the longest:
its blocks reach 43 instructions behind the boundary, which is why a
block is 256 bytes and not 128). The variables of a loop pass through
the statement that places it, and the loops count down, so that a
compiler computes nothing between the boundary and the loop but a
constant or a branch to the block of the loop that runs first (the
latency and the branching loops start up to two instructions later than
the source asks for, the same in every link). The source of the loops
changed with that, and with it their instructions: GCC's summing loop of
`orient2d` is 12 instructions where it was 13, the clangs' is 12 where it
was 11 (one of them does nothing: the next paragraph), and the branching
loops of the clangs keep the two lists in registers.

**How many instructions the summing loop has behind its call** is part of
what it reads, and the source fixes it at eight for the three compilers
(`SHEWCHUK_BENCH_BEHIND_THE_CALL`: the pointer to the inputs is advanced
behind the call and not in front of it, which is where GCC 16 puts the
addition by itself; for the two clangs, which advance it behind the call
anyway and have seven, the statement is one instruction that does
nothing). Six loops around GCC's library, in nine programs:
fresh processes of the programs in turn, 24 of each per hold of the
machine, in three holds (the first, the fifth and the seventh row were in
all three: 72 processes each; load average 2.1 to 4.2), CPU cycles per
call. "Behind the call" counts the instructions from the return of the
call to the branch that closes the loop, that branch included:

| the loop, GCC 16 | instructions in front of the call, behind it | `orient2d/uniform` | `stage_C` | `degenerate_lattice` | `mix_grid` | `degenerate_53bit` |
|---|--:|--:|---|---|---|--:|
| the harness of the revision before: an index that counts up, the pointer advanced behind the call, the loop where the linker put it | 4, 8 | 4.31 to 4.33 (one process: 4.40) | 27.50 to 27.64 | 24.96 to 25.16 | 8.93 to 9.02 (one: 9.08) | 62.8 to 63.6 |
| the same loop in the new harness (`bench/kernel.cpp` of the revision before in it; its closing branch is again the first instruction of a 64-byte line) | 4, 8 | 4.31 | 27.51 to 27.56 | 25.00 to 25.14 | 8.92 to 8.98 | 62.7 to 63.8 |
| the same instructions in a placed block | 4, 8 | 4.21 to 4.22 | 27.51 to 27.60 | 25.00 to 25.09 | 8.87 to 8.96 | 62.9 to 63.4 |
| an index that counts up, the index and the pointer advanced behind the call | 3, 9 | 4.21 to 4.22 | 27.51 to 27.56 | 24.99 to 25.07 | 8.90 to 8.99 | 62.9 to 63.6 |
| counting down, the pointer advanced behind the call: **the loop as it is now** | 3, 8 | 4.21 to 4.24 | 27.50 to 27.66 | 24.96 to 25.07 | 8.89 to 9.00 | 59.0 to 59.6 |
| counting down, the pointer advanced in front of the call, one `nop` behind it | 4, 8 | 4.21 to 4.23 | 27.49 to 27.58 | 24.90 to 25.05 | 8.80 to 8.88 | 58.5 to 59.0 |
| counting down, the pointer advanced in front of the call: the loop of the first version of pull request #129 | 4, 7 | 4.11 to 4.13 | **27.52 to 27.66 in 37 processes, 27.77 to 27.94 in 35** | 24.91 to 25.21 | 8.75 to 9.05 | 58.6 to 59.2 |
| the same loop with the input buffer zeroed when it is allocated, as `std::vector` did | 4, 7 | 4.11 | **27.52 to 27.56 in 17, 27.78 to 27.83 in 7** | 24.91 to 25.11 | 8.75 to 9.03 | 58.5 to 58.9 |
| counting down, the pointer advanced behind the call, the sign added in three instructions where GCC needs four by itself | 3, 7 | 4.11 to 4.12 | **27.53 to 27.58 in 9, 27.82 to 27.85 in 15** | 24.94 to 24.98 in 8, 25.10 to 25.16 in 16 | 8.60 to 8.75 | 62.6 to 63.0 |

- **With seven instructions behind the call `stage_C` has two values per
  process, with eight or nine it has one**: of the 120 processes of the
  three programs with seven, 63 read 27.52 to 27.66 and 57 read 27.77 to
  27.94; of the 240 processes of the six programs with eight or nine,
  none read above 27.66. `mix_grid` is 3.3% wide with seven (1.7% for the
  last row, in two clusters) and 0.7% to 1.2% with eight or nine, and
  `degenerate_lattice` 0.8% to 1.2% against 0.3% to 0.8%. It is the
  number and not where the pointer is advanced: the loop with the
  pointer in front of the call and a `nop` behind it has one value, and
  the loop with the pointer behind the call and a shorter sum has two.
  It is not the placement of the stack or of the inputs, which the first
  review of pull request #129 had excluded by building the harness without
  them, and not the rest of the new harness: the old loop has one value
  in the new harness, and the new loop has two with the buffer zeroed as
  the old harness zeroed it.
- **The same number decides a tenth of a cycle on the rows of the first
  test**: 4.11 with seven behind the call, 4.21 with eight or nine. So
  the loop that reads one value per process reads the first test of
  `orient2d` a tenth higher. That is the choice that was made, for GCC
  first: one value per row, as the harness of the revision before had
  with that compiler, and 4.21 on `uniform` where that harness had 4.31.
- **`degenerate_53bit` follows something else in the loop**: 58.5 to 59.6
  in the four programs whose loop counts down and adds the sign as GCC
  does by itself, 62.6 to 63.8 in the five others. What it is was not
  found for this table, and was found afterwards: the registers that GCC
  gives the loop. With the loop's sum and its pointer in the two
  registers of one pair, where the harness of the revision before had
  them (`x19` and `x20`), the row reads 62.9, and with them apart 59.1
  ([The registers of the summing loop](#the-registers-of-the-summing-loop));
  the registers of the seven other loops of this table were not read
  again.
- **The two clangs advance the pointer behind the call by themselves and
  have seven instructions behind it**, in the harness of the revision
  before and, with an empty statement, in this one: the loop that the
  first two versions of pull request #129 had. A second review of that
  pull request found that this was not the loop the clangs had before:
  with LLVM 22 the new loop of seven gives `orient2d/stage_C` a value
  that the harness of the revision before never reads. Fresh processes
  of the programs in turn, five rows of `orient2d` per process, CPU
  cycles per call: the review's 80 processes of each program (48 of the
  loop of eight; load average 4.6 to 5.7), and 40 of each made again for
  this section, with the loop of eight in the same turns (load average
  4.6 and 3.5):

  | the summing loop | behind the call | LLVM 22, `stage_C`: the review, 80 processes | LLVM 22, `stage_C`: 40 processes | Apple clang 21, `stage_C`: 40 processes | `uniform`, LLVM 22 and Apple clang 21: 40 processes |
  |---|--:|---|---|---|---|
  | the harness of the revision before | 7 | 26.32 to 26.40 in 47, 26.45 to 26.53 in 32, 26.61 in 1 | 26.32 to 26.43 in 23, 26.46 to 26.65 in 17 | 26.33 to 26.67 | 4.11 to 4.15; 4.11 to 4.18 |
  | this harness with an empty statement: the first two versions of the pull request | 7 | **26.10 to 26.26 in 23**, 26.30 to 26.42 in 24, 26.44 to 26.51 in 32, 26.61 in 1 | **26.10 to 26.19 in 10**, 26.27 to 26.38 in 15, 26.47 to 26.51 in 9, 26.58 to 26.69 in 6 | 26.32 to 26.68 | 4.11 to 4.14, and 5.02 in one process; 4.11 to 4.16 |
  | this harness: **the loop as it is now** | 8 | 26.45 to 26.54 in 47, 26.25 in 1 (48 processes) | 26.47 to 26.74 in 39, 26.84 in 1 | 26.45 to 26.74 | 4.21 to 4.27; 4.21 to 4.26, and 4.36 in one process |

  So the loop of seven in this harness widened what two processes of
  LLVM 22 differ by on `stage_C`: in the review 26.10 to 26.51 against
  26.32 to 26.53 (and one process at 26.61 each), 1.6% against 0.8%.
  With eight, one of the 176 processes of the two clangs in the two
  measurements read below 26.45 (26.25, LLVM 22, in the review), and the
  row is as wide as with the harness before, at the upper of its values
  (Apple clang 21 in the review: 26.31 to 26.38 in 30 processes and 26.43
  to 26.53 in 50 with the harness before, 26.46 to 26.56 in 48 of 48
  with eight). `orient2d/mix_grid`, in the 40 processes: two groups with
  both loops of seven (LLVM 22: 8.37 to 8.45 in 10 and 8.53 to 8.65 in
  30 with the harness before, 8.38 to 8.50 in 13 and 8.55 to 8.72 in 27
  with this one; Apple clang 21: 8.37 to 8.49 in 24 and 8.52 to 8.62 in
  16, 8.37 to 8.48 in 19 and 8.51 to 8.62 in 21), and one with eight
  (8.42 to 8.55 in 38 and 8.59, 8.60; 8.42 to 8.57 in 40).
  `orient2d/mix_surface` reads 38.8 to 39.9 with each of the six
  programs, without groups that 40 processes could tell apart. The loop
  of eight is what the harness has. The three compilers then read the
  first test alike, **4.21 cycles, where the clangs read 4.11 with the
  harness of the revision before**: that tenth is the loop's own, and it
  is in the rows that are mostly the first test of `orient2d`
  (`uniform`, `stage_A0`, `stage_A`, and by less `mix_easy`, `mix_grid`
  and `wide_exponents`). The first filters of the other predicates read
  what they read (`orient3d/uniform`, 40 processes of each of the six
  programs: 11.03 to 11.22, the medians 11.05 to 11.07). That it is the
  instruction and nothing else of the program was measured with the two
  loops in one layout (this harness built with an empty statement; 16
  processes of each in turn): LLVM 22's `stage_C` reads 26.12 to 26.28
  in 12 of 16 processes with seven and 26.46 to 26.56 in 16 of 16 with
  eight. The same measurement shows what else the instruction does: it
  moves rows of the slow stages by up to 1.4%, some up and some down
  ([What the harness reads now](#what-the-harness-reads-now) has the
  table).

The check is `tools/check_loop_placement.py`, which reads the built
harness (the test `bench.loop_placement`): each of the 20 functions has
exactly one such branch to a multiple of 256; behind it lies a loop with
one call; the loop lies inside its block; no branch that goes back in it
is the first instruction of a 64-byte line or the last instruction of the
block; and the summing loop of the standard suite has at least eight
instructions behind its call, with every compiler. On macOS all of that
is judged; on other systems for
arm64 the place of the branches and the number behind the call are listed
and only the rest judged, because nothing was measured on their
processors; for other targets and for MSVC the test
reports itself as skipped (the loops are placed for x86-64 too, with GCC
and clang, and nothing there was measured; with MSVC and for 32-bit x86
they lie where the compiler puts them, and every result says so:
`"timed_loops"` under `"placement"`).

### The revision string

Every result records the revision it was built from. The string used to be
compiled into `bench_predicates.cpp`, where its length decided how the
compiler built it: with the 40 characters of a commit, which is what a
build in a checkout and `tools/compare_revs.py REV_A REV_B` record, the
code behind that translation unit lay 4 bytes further on than with 8
characters, and one timed loop stood on a 4 KiB boundary in the one build
and not in the other ([The sign-returning functions](#the-sign-returning-functions)
has the two cells of a table that this made wrong). The string is data
now: `bench/git_revision.cpp` is the one translation unit that sees it and
holds it in an array of 128 bytes, whatever its length (a longer string
does not compile), and the harness reads it from there at run time. The
test `bench.revision_moves_nothing` links the harness a second time with
the same objects and the empty string in place of the revision and
compares the symbol tables of the two programs: every symbol, code and
data, must lie at the same address; and it requires that no other source
of the harness includes the generated header.

### The stack of the timed calls

**What was found** (issue #124). The path a program is started under
stands on the stack of its process (on macOS twice: `argv[0]`, and the path
the system hands the program besides), and so do its arguments, its
environment, and strings that the system adds, some of them random numbers
written without leading zeros. So the stack pointer that `main()` starts
with lies 16 bytes lower for every 8 characters more of the path, or 16
more of an argument or of the environment, and for one command line it
has one of two places 16 bytes apart, differently from process to process
(counted in the review of pull request #114: sixteen processes per
length, addresses read, nothing timed). The slow stages keep their numbers
on the stack, and what they cost depends on where it lies. The harness of
the revision before, LLVM 22:

- **The same bytes at a path 8 characters longer**
  (`tools/compare_revs.py --binary-a --binary-b`, the standard suite, 12
  rounds, load average 4 to 5): the six `insphere` rows that the review of
  pull request #114 named read 0.2% to 0.7% lower at the longer path
  (`near_degenerate` 0.9969, `degenerate_lattice` 0.9947,
  `degenerate_53bit` 0.9983, `stage_B` 0.9934, `stage_Bx` 0.9956, `stage_C`
  0.9952) and `mix_surface` 0.9944, and every other row within 0.25%. By
  the rule all 50 rows are "no difference" in this run, where the review's
  read 0.9% to 1.2% on the six: which of its two places the stack of a
  process takes, and how often, differs from one base path to another, and
  the two runs started from different ones.
- **Paths, environments and arguments of other lengths**
  (`tools/stack_scan.py`, which runs one program in fresh processes and
  changes one thing at a time; three processes each, load average 4 to 5).
  The two quietest of the six rows, `degenerate_lattice` and `stage_Bx`:
  210.8 to 212.0 cycles at 25 of 32 configurations, and 212.5 to 213.2 at
  the other seven: the path 8, 9, 13 and 40 characters longer (and not 1 to
  7, 16 to 32, or 48 to 64: a period of 32 characters, which is 64 bytes of
  stack), the environment 48 characters longer (and not 1 to 32, 64, 1,024
  or 4,096), the arguments 13 and 16 characters longer (and not 1 to 8).
- **By the place of the stack itself.** A library inserted into every
  process says where its argument vector lies, from which the stack
  pointer of `main()` follows (a constant on one system: read with a
  program that prints both). With an environment variable of 0 to 12,288
  characters, four processes each, the six rows and `mix_surface`:

  | `main()`'s stack pointer modulo 64; modulo 16384 | environment longer by | `near_degenerate` | `degenerate_lattice` | `degenerate_53bit` | `stage_B` | `stage_Bx` | `stage_C` | `mix_surface` |
  |---|---|--:|--:|--:|--:|--:|--:|--:|
  | 0; 9152 | 0 | 215.2 | 213.2 | 214.1 | 216.0 | 212.5 | 214.1 | 164.0 |
  | 48 | 16 | 213.6 | 211.1 | 212.5 | 214.7 | 211.6 | 212.6 | 162.8 |
  | 32 | 32 | 213.6 | 211.3 | 212.4 | 214.0 | 210.9 | 212.4 | 162.9 |
  | 16 | 48 | 213.8 | 211.3 | 212.5 | 214.3 | 211.4 | 212.6 | 163.5 |
  | 0 | 64, 1024, 2048, 3072 | 214.6 to 215.0 | 212.7 to 212.9 | 213.9 to 214.4 | 216.1 to 216.6 | 212.6 to 213.0 | 213.8 to 214.6 | 164.4 to 165.2 |
  | 0; 960 and 13248 | 8192, 12288 | 215.2 to 215.4 | 212.9 to 213.0 | 213.7 to 214.8 | 216.6 to 216.7 | 212.8 to 213.1 | 214.1 to 214.2 | 164.5 to 164.8 |
  | 0; **5056** | 4096 | **234.0** | **232.3** | **233.6** | **234.3** | **231.8** | **233.1** | **175.8** |

  Two things, then. The rows have a period of 64 bytes: at one of the four
  places a stack pointer can have in a 64-byte line they read 0.4% to 0.9%
  higher than at the other three, which is the 1% of the issue. And at one
  of the four places 4 KiB apart that were tried, they read 9% higher:
  that one has no period of 4 KiB. It is the 16 KiB of a page of this
  system (below).

**The dependence, with the stack moved alone.** The harness now takes the
place of the stack as an option (below), and `tools/stack_scan.py` runs one
program at many of them. The stack pointer of the timed calls at each of
the 1,024 places it can have in a page, 16 bytes apart, one process each,
on `degenerate_lattice`, all of whose calls reach the integer stage
(`tools/stack_scan.py --stack-offset 0:16384:16`; CPU cycles per call;
load average 4 to 7):

| compiler | predicate | the median of the 1,024 places | places more than 3% above it | what they read | the other places |
|---|---|--:|--:|---|--:|
| Apple clang 21 | `orient2d` | 25.62 | none | | 25.37 to 25.68 |
| | `orient3d` | 90.49 | none | | 89.32 to 92.77 |
| | `incircle` | 72.89 | none | | 72.46 to 73.67 |
| | `insphere` | 207.6 | 20: 1,136 and 1,184 bytes above a page boundary, and 18 of the 25 places from 2,464 to 2,848 | 217.6 to 288.9 (1.05 to 1.39 times) | 206.7 to 208.5 |
| LLVM 22 | `orient2d` | 25.62 | none | | 25.36 to 25.73 |
| | `orient3d` | 88.38 | none | | 87.69 to 89.40 |
| | `incircle` | 73.64 | none | | 73.01 to 74.32 |
| | `insphere` | 211.5 | 20: 1,136, 1,184, and 18 of the 27 places from 2,432 to 2,848 | 218.3 to 297.0 (1.03 to 1.40 times) | 210.3 to 216.7 |
| GCC 16 | `orient2d` | 25.08 | none | | 24.91 to 25.48 |
| | `orient3d` | 101.4 | 2: 336 and 384 | 169.6 and 181.8 (1.67 and 1.79 times) | 100.8 to 102.2 |
| | `incircle` | 86.30 | none | | 85.74 to 87.01 |
| | `insphere` | 237.3 | 8 of the 23 places from 288 to 640 | 251.1 to 334.2 (1.06 to 1.41 times) | 236.5 to 242.3 |

(A first scan of the 256 places of the first 4 KiB with LLVM 22 had the
same 20 places above 3%, and one more at 2.6%.) By the place of the stack
pointer in its 64-byte line, the median of the 256 places of each kind:
`insphere` with LLVM 22 reads 211.4, 211.4, 212.8 and 211.3 at 0, 16, 32
and 48 bytes above a multiple of 64, and no other of the twelve rows
differs by more than 0.1% (Apple clang's `insphere`: 207.6, 207.6, 207.5,
207.6; GCC's: 237.3, 237.3, 237.3, 237.3). The standard suite at the four
places (two processes each): with LLVM 22 the six `insphere` rows read
0.4% to 1.1% higher at 32 than at each of the other three
(`degenerate_lattice` 211.2, 211.5, 213.3, 211.0; `stage_Bx` 211.1, 211.4,
212.9, 211.2), and `insphere/mix_grid` 0.3% to 0.5%. The other rows, and
all rows of the other two compilers, differ between the four places by
0.8% at most (1.0% to 1.8% on `orient2d/mix_grid` and `mix_surface`,
which have two values per process anyway, and 1.3% on GCC's
`insphere/mix_surface`), which two processes per place cannot tell from
what two processes at one place differ by, and no place is the highest
for a group of rows as the third is for the `insphere` rows of LLVM 22.

- **Measured:** the period of 64 bytes (LLVM 22, the `insphere` rows that
  reach the integer stage: one place in four, 0.4% to 1.1%), and single
  places in a page at which a row reads up to 1.8 times what it reads 16
  bytes further up or down. Not measured: what the processor does there.
  **Inferred:** an access that spans a boundary. The stack pointer moves
  in steps of 16 bytes, and a boundary that lies between two objects at
  one place lies between two objects at the next. A row that is slow at
  one place and not at its two neighbours has something with the boundary
  through its middle: two 8-byte limbs that are loaded or stored together,
  8 bytes behind a multiple of 16. Across the boundary of a 64-byte line
  that costs a little each time, and gives the period of 64; across a page
  boundary it costs much more. Which instructions they are was not looked
  for.
- **It is a property of the library, not of the harness, and a caller sees
  it.** A call of `insphere` (with GCC 16 also of `orient3d`) that reaches
  the integer stage while a page boundary of the caller's stack lies at
  one of those places takes up to 1.4 times as long (GCC's `orient3d`: 1.8
  times). That is 2 to 20 of the 1,024 places a stack pointer can have in
  a page, depending on the compiler and the predicate, and none for
  `orient2d` and `incircle`. Nothing in the library was changed here
  (issue #131 has the measurements and what could be tried).

**What the harness does now.** `SHEWCHUK_BENCH_PLACE_STACK()`, in each of
the 20 functions that hold a timed loop, takes a block from the stack in
front of the loop so that the stack pointer stands at a chosen offset from
a multiple of 16,384 bytes, and every call of the loop is made with the
stack pointer there (GCC and clang for arm64 and x86-64 read the stack
pointer; with other compilers the block that `alloca()` returned stands
for it; for Windows on x86-64 a caller keeps room for the arguments of
the callee below its stack pointer, so the predicates are called 32
bytes below the place, 48 with a fifth argument, the same in every
process). The place is fixed next to the loop and not at the start of
`main()`, so that it does not depend on the frames of the harness in
between: a local variable more in the driver does not move it. The whole
triangulations of `--end-to-end` start their triangulator the same way.
The offset is the option `--stack-offset` (a multiple of 16), and every
result says which it was and whether every loop found its stack pointer
there (`"placement"` in the context). The test `bench.stack_placement`
calls each of the 20 loops from stacks of nine depths with a predicate
that notes where its stack pointer stands: one place, and the offset, for
each of five offsets; a loop of the test's own that does not place its
stack must find nine places.

**The offset is 0: the stack pointer of a timed call stands on a page
boundary.** That is a choice, made by this rule before the scans above and
not by their outcome: the frames of a call then start at the top of a page,
and no page boundary lies in the first 16 KiB below the stack pointer,
which is where the integer stage keeps everything it has (the deepest
chain of the 1996 stages is longer, and crosses page boundaries at places
that are then the same in every process). So the harness measures the
library without the page effect, which is what a call costs at 1,004 to
1,024 of the 1,024 places, and this section says what it costs at the
others. (Those counts are of `degenerate_lattice`, whose calls the
integer stage decides in its first tier, and the scan above is of that
workload alone. The other tiers have slow places of their own, which
were not scanned: in the review of pull request #129, LLVM 22's
`insphere/stage_D` read 669.7 and 667.0 cycles with the stack pointer
3,216 and 3,248 bytes above a page boundary, against 617.7 to 622.8 at 0,
3,184, 3,200, 3,232 and 8,000 bytes, three processes each: 8%. Issue
#131.) In its 64-byte line the stack pointer stands on the boundary, one
of four places: for the `insphere` rows of LLVM 22 one of the three that
read the same, so those rows are reported 0.4% to 1.1% lower than a caller
with the stack pointer at the fourth place gets.

**The inputs** start on a multiple of 16,384 bytes (`PlacedBuffer`, the
option `--input-offset`), where a large array from the allocator starts
anyway: the harness used to take its buffer from the allocator, at an
address that depended on what had been allocated before, so that the
inputs of a workload measured alone lay elsewhere than in a run of the
whole suite. With the first case 8 bytes behind a multiple of 16 the rows
of `orient2d` behind the first test read 0.6% to 0.9% higher (LLVM 22,
three processes: `near_degenerate` 41.86 against 41.62, `degenerate_lattice`
25.78 against 25.61, `stage_Bx` 23.60 against 23.39); at 16, 32, 64, 2,048,
4,096 and 8,192 bytes they read what they read at 0. The first filters
depend on it too. In the review of pull request #129 (LLVM 22, three
processes each, the first case 8, 24, 40, 1,000, 4,104, 8,200 and 16,376
bytes behind a multiple of 16,384 against 0 and 16): `orient2d/uniform`
4.14 against 4.11 and 4.12, `incircle/uniform` 11.97 to 12.00 against
11.86 and 11.88 (1.0% to 1.2%), `incircle/degenerate_lattice` 73.5 to
74.0 against 73.1 and 73.0. The harness measures points that start on a
multiple of 16 bytes, which a 2D point of two doubles does in an array
that does; a caller whose points start 8 bytes behind one gets the other
numbers. The two lists of the branching loops and the table of places of
latency mode are placed the same way, on a multiple of 16,384. Every
result says where the inputs of the timed loops lay (`"input_at"` and
`"input_placed"` under `"placement"`), and the same of the table that a
latency loop got and of the lists that a branching loop got
(`"table_at"`, `"table_placed"`, `"lists_at"`, `"lists_placed"`; `null`
where no such loop ran): the address the harness handed to the loop, not
the offset it asked its buffer for. With a Delaunay stream, whose chunks are
produced several at a time and lie one behind the other, it is the first
chunk of each batch that starts at the offset.

**The scan over paths, arguments and environments, with the harness as it
is now.** The same scan as above, the same day, three processes per
configuration: the path 1 to 64 characters longer (17 lengths), the
environment 1 to 4,096 (9), the arguments 1 to 16 (5). (Measured with the
first version of pull request #129. Nothing of the placement of the
stack and of the inputs has changed since; the clangs' summing loop has
one instruction more, and with that loop the tool's comparisons of a
program with a copy at a longer path, started with longer arguments,
are in [What the harness reads now](#what-the-harness-reads-now).)

| compiler, harness | `degenerate_lattice`: the medians of the 32 configurations | its three processes of one configuration differ by: median, at most | `stage_Bx`: the medians | its processes differ by |
|---|--:|--:|--:|--:|
| LLVM 22, the revision before | 210.8 to 213.0 (1.0%) | 0.3%, 1.1% | 210.8 to 213.2 (1.1%) | 0.3%, 1.0% |
| LLVM 22, now | 210.6 to 211.6 (0.5%) | 0.2%, 0.5% | 211.0 to 211.7 (0.3%) | 0.2%, 0.7% |
| Apple clang 21, now | 206.3 to 207.3 (0.5%) | 0.4%, 0.8% | 206.4 to 207.6 (0.6%) | 0.3%, 1.0% |
| GCC 16, now | 237.2 to 239.3 (0.9%) | 0.2%, 1.3% | 250.2 to 251.8 (0.6%) | 0.5%, 1.4% |

With the harness as it is, the medians of the configurations span less
than the three processes of one configuration do at most, in each of the
six rows measured (`near_degenerate`, `degenerate_lattice`,
`degenerate_53bit`, `stage_Bx`, `stage_C`, `mix_surface`) and with each of
the three compilers but for one cell (GCC's `degenerate_53bit`: 1.22%
against 1.20%), and no configuration stands apart: the seven of the
harness before read what the others read (load average 2 to 5). So
`tools/compare_revs.py` no longer has to put its two programs at paths
of one length, and it does not matter that `tools/placement_scan.py`
names its copies `bench_predicates.padN` with one to four digits: for a
harness that places its stack. For a build of a revision before, both
still hold, and the note of the first tool stays for such a program.

### The pages of the inputs

A fourth thing of the harness's own, found when the results were measured
again on 7 December 2026 (issue #141): what the system does with the pages
of the memory that the timed loops read. It is fixed in the harness since;
the committed files are of the harness before the fix
([What is not fixed](#what-is-not-fixed)).

**What was found.** Since pull request #129 the harness took its buffers
with `PlacedBuffer` (`bench/placement.h`), which did not write to the memory
it took, where the `std::vector` of the harness before wrote zeros; and it
takes new memory only for a workload that needs more than every workload
before it in the process. A Delaunay stream times batches of up to 32
chunks, up to 64 MB of inputs that the generator has written once. Where
the buffer was new, chunks of the first batch were timed with work in them
that is not the predicate's: on `orient3d` of `delaunay3d_uniform`, whose
calls the first filter decides and which therefore retires the same
instructions on every call, 18 to 23 of the 27 chunks of the first batch
read 1.6 to 20 instructions per call more than the chunks behind it, in
each of eight processes (Apple clang 21, the harness of `5e0d165`, four
processes of the 1996 code and four of the library; the table below), and
the 1996 code's row read 15.9 to 18.0 cycles per call where it takes 13.6. Which rows
it reached follows from the sizes of the buffers in the order of a process:
with the documented commands the six rows and the three of the latency
table that [Cycles per call](#cycles-per-call) marks, with each of the
three compilers and both implementations, and another selection of
workloads moved it to another row. The standard suite, whose buffer is one
chunk of 1.5 to 4 MB that is read right after it is written, did not show
it (its retired instructions per call are those of the files before plus
the loop's one).

**What the work is: the system takes the "referenced" state from new
pages, and the next access to such a page traps.** `bench/page_aging.cpp`
(an experiment for macOS; it counts, and times nothing) takes a block of
4,096 pages of 16 KiB as `PlacedBuffer` does, writes every page as the
generator of a stream writes a batch (over half a second), computes for
300 ms, and then reads one double of every page, counting the retired
instructions of each read with the counter the harness reads
(`proc_pid_rusage`); before the read it asks the system which pages it
calls referenced (`mach_vm_page_range_query`). It does that twice with one
block. Eight fresh processes of each of three variants, in turn, at
background priority beside builds (macOS 26.6.2, load average 10, 0.6 to
1.0 GB of 32 GB free):

| the block | pages of 4,096 that were not referenced when the first read began, per process | when the second read began (the block written a second time) | instructions more to read such a page | page reclaims of the process |
|---|---|---|--:|--:|
| as the allocator gave it (the harness before) | 1,890, 2,184, 1,329, 1,971, 2,152, 1,927, 1,441, 1,908 | 0 in six processes, 12 and 6 in two | 3,330 to 3,393 | 4,110 |
| written once when it was taken | 0 in five, 96, 710 and 40 in three | 0 in seven, 126 in one | 3,316 to 3,335 | 4,110 (one: 4,109) |
| wired when it was taken | 0 in all eight | 0 in all eight | | 4,110 |

- **Measured:** a page that the system no longer calls referenced costs
  about 3,300 instructions more to read than another, every one of them
  (all 14,802 such pages of the first reads of the first variant read
  more than 1,000 instructions above the usual page; of the pages that
  were referenced, 1 to 6 per pass did, which is what interrupts cost),
  and after the read the system calls it referenced again (in one of the
  eight processes 50 pages were not, at the end of the read). The issue had
  counted 100 to 3,300 instructions more per page of a chunk's inputs.
  **No page fault is counted for it**: every process of every variant
  takes 4,109 or 4,110 page reclaims, which is why the count of faults
  did not show it.
- **Measured:** the state is taken within a fraction of a second of the
  first touch, here from a third to a half of the pages in eight
  processes of eight. How many depends on what the system is doing: in
  two other series of the same afternoon, 592 to 1,869 pages in seven
  processes and none in the eighth, and 1,846 to 4,082 in eight of
  eight; and in the three processes of a first try, 363 pages in one
  and none in two.
- **Measured:** a page from which the state was taken once is rarely
  taken again soon (0 to 12 of 4,096 at the second read). So a block
  that was written when it was taken has lost the state of those pages
  before the generator writes them, and the generator's write, which is
  not timed, takes the trap. Not of all: in three of the eight processes
  that wrote the block first, 40 to 710 pages lost the state behind the
  generator's write, and in a fourth 126 lost it behind the second
  (another series: 11 to 170 pages in six processes of eight, and 507
  behind the second write in one). That is what the harness before pull
  request #129 had, whose `std::vector` wrote zeros: its files have the
  effect in single processes of ten (a maximum of 15.57 cycles where the
  median is 13.65).
- **Measured:** wired pages do not lose the state: none of 4,096 in the
  16 passes here, nor in 16 and 32 passes of two other series.
- **Inferred:** that this is how the system finds out which pages are in
  use: it takes the state away and sees whether it comes back, new pages
  first. The processor's access flag is what tells it, and on this
  system a cleared flag is a trap into the kernel, handled there without
  the bookkeeping of a page fault. The kernel's source was not read for
  this, what makes the system start or stop was not found, and no other
  system was looked at.

**What the harness does now.** A `PlacedBuffer` takes its memory through
`take_block()` (`bench/buffers.cpp`), which

- **wires the block** where the system ages pages this way and lets an
  unprivileged process wire them: on macOS, with `mlock()`. If the system
  refuses, the process stops with a message and measures nothing. On Linux
  the harness wires nothing: its counters there count the instructions of
  the process in user mode only, a processor that sets the access flag
  itself is aged without a trap, and an unprivileged process may wire 8 MB
  or less;
- **writes every byte of it**, on every system, with a value that new
  memory from the system does not have (0xA5), so that a test can read
  back that the harness wrote it.

Every result says so (`"buffers"` under `"placement"`: `written and wired
when taken`, or `written when taken`; a result of `float_filter_bench` has
it in its context); a result of a harness before says nothing there. What
a timed loop is handed has then been written by the harness before the
first timed batch, and on macOS the system does not touch the state of its
pages while they are timed.

**The order is wire, then write.** In the review of this change, a variant
of `float_filter_bench` that wired its arrays behind the zeros a
`std::vector` had written to them, and wrote nothing behind the wiring,
still had the defect (16 and 18 of 640 timed chunks of the narrowing,
where the program without any wiring had 8 and 13); wired in front of the
vector's write it had one such chunk of 640, of the size of an interrupt.
`take_block()` wires and then writes, whatever memory the allocator hands
it, so every page of a block is written by the harness after it was wired.
**Not measured:** whether it matters that the process had touched a page
before (memory that the allocator hands out a second time). The buffers of
a process that runs several workloads are taken behind freed memory, and
neither the seven whole-suite processes of the review (28 rows each) nor
the processes of this section had a chunk that says so.

The other memory a timed loop reads or writes, and whether it had the
defect:

| memory | how it is taken | had the defect |
|---|---|---|
| the inputs of a Delaunay stream (a batch of up to 64 MB) | `PlacedBuffer`, reused while it is large enough | yes: the first batch behind a new buffer, and by less, single chunks behind it (0 to 7 of 40 in a process) |
| the inputs of a synthetic workload (one chunk and its warm-up slice, 1.5 to 4 MB) | the same buffer | in principle, in the first chunk behind a new buffer, which was read a moment after it was first written; the files do not show it |
| the table of places of latency mode (4 bytes per call) | `PlacedBuffer` | yes, with the inputs: it is written with them and read by the timed loop (a twenty-fourth of the pages of the inputs of `orient3d`) |
| the two lists of the branching loops (8 KiB) | `PlacedBuffer`, written when the process starts | no: one page, written by every chunk |
| the per-chunk results | a `std::vector`, written behind the timed region | no: not read or written while a chunk is timed |
| the arrays of a chunk of `float_filter_bench` (two chunks per stream, six arrays of up to 1 MB each) | were `std::vector`s, written with zeros when a stream started and not wired; `PlacedBuffer`s now | yes, found in the review of this change ([The other timed program](#the-other-timed-program)): the array that the narrowing writes and nothing else touches, in 8 to 13 of 640 timed chunks of that kernel; and in single chunks of the other kernels, whose arrays are written right before a chunk is timed |
| a whole triangulation (`--end-to-end`) | the triangulator's own memory, taken and first written inside the timed region, as a triangulation does | no buffer of the harness, and not changed. The committed files do not show such work: the retired instructions per inserted point vary between the ten runs of a triangulation by 0.005% to 0.025% in the median over the triangulations of a file and by 0.09% at most, where those of the marked rows of the replayed calls vary by 0.2% to 2.1% |

**What the rows read with it.** The rows of `orient3d` that the issue
names, with the harness of `5e0d165` and with this one, each program four
fresh processes of the 1996 code and four of the library, one compiler per
hold of the machine. CPU cycles per call of the four processes, lowest to
highest, and in brackets the stream as `tools/bench_suite.py` combines its
processes (the median of every chunk, summed):

| compiler (load average) | row | 1996 code: the harness before | this harness | library: the harness before | this harness |
|---|---|--:|--:|--:|--:|
| Apple clang 21 (7.2 to 8.1) | `orient3d` on `delaunay3d_uniform` | 15.86 to 17.97 (16.41) | 13.63 to 13.65 (13.63) | 13.04 to 14.50 (13.42) | 11.10 to 11.67 (11.11) |
| Apple clang 21 (7.2 to 8.1) | `orient3d` on `delaunay3d_clusters` | 16.35 to 20.79 (17.49) | 14.03 to 14.11 (14.04) | 13.23 to 13.80 (13.35) | 11.29 to 11.39 (11.31) |
| Apple clang 21 (7.2 to 8.1) | `orient3d` on `delaunay3d_uniform`, latency | 43.84 to 49.31 (44.77) | 40.46 to 40.62 (40.54) | 38.12 to 40.41 (38.70) | 34.47 to 34.51 (34.49) |
| LLVM 22 (5.2 to 5.5) | `orient3d` on `delaunay3d_uniform` | 18.02 to 20.98 (19.04) | 13.63 to 13.64 (13.63) | 12.68 to 15.16 (14.19) | 11.10 to 11.15 (11.11) |
| LLVM 22 (5.2 to 5.5) | `orient3d` on `delaunay3d_clusters` | 16.63 to 22.00 (18.13) | 14.01 to 14.04 (14.03) | 13.22 to 17.92 (14.78) | 11.28 to 11.30 (11.28) |
| LLVM 22 (5.2 to 5.5) | `orient3d` on `delaunay3d_uniform`, latency | 44.11 to 48.87 (45.74) | 40.49 to 40.53 (40.53) | 37.96 to 42.21 (38.21) | 34.49 to 34.57 (34.50) |
| GCC 16 (2.8 to 3.5) | `orient3d` on `delaunay3d_uniform` | 39.54 to 39.97 (39.75) | 38.07 to 38.21 (38.14) | 12.90 to 16.26 (13.21) | 11.10 to 11.13 (11.11) |
| GCC 16 (2.8 to 3.5) | `orient3d` on `delaunay3d_clusters` | 40.19 to 40.57 (40.24) | 38.57 to 38.65 (38.60) | 13.01 to 16.09 (13.71) | 11.29 to 11.31 (11.30) |
| GCC 16 (2.8 to 3.5) | `orient3d` on `delaunay3d_uniform`, latency | 55.37 to 56.15 (55.62) | 52.08 to 52.29 (52.20) | 38.18 to 40.70 (38.29) | 34.81 to 34.95 (34.86) |

- **With this harness the four processes of a row are 0.1% to 0.9% apart**
  in 17 of the 18 cells (with the harness before: 1.0% to 36%), and every
  process of a row retires the same instructions per call within 0.02
  (Apple clang, the 1996 code on `delaunay3d_uniform`: 80.01 in each of
  the four, where the harness before read 81.84 to 83.36). The eighteenth:
  one of the four processes of Apple clang's library on `delaunay3d_uniform`
  read 11.67 cycles where the three others read 11.10 and 11.11, with the
  instructions of the others (94.00): cycles and no work, at a load
  average of 8, and the combined stream is 11.11. Measured again for
  this harness (load average 4.1), the four read 11.08 to 11.10, and
  every row is within 0.5%.
- **They read what the files of 2 December read**, whose harness wrote
  zeros to a new buffer, and what the variant of the review of pull
  request #142 read, which wrote the block once. Apple clang, the 1996
  code and the library: 13.63 and 11.11 on `delaunay3d_uniform` (the
  files of 2 December: 13.65 and 11.15; the variant: 13.64 and 11.14),
  14.04 and 11.31 on `delaunay3d_clusters` (14.05 and 11.34; 14.05 and
  11.33), 40.54 and 34.49 in latency mode (40.61 and 34.47; 41.03 and
  34.56). LLVM 22: 13.63 and 11.11, 14.03 and 11.28 (13.66 and 11.16,
  14.06 and 11.37). GCC 16: 38.14 and 11.11, 38.60 and 11.30 (38.17 and
  11.14, 38.66 and 11.33), and 52.20 for the 1996 code in latency mode
  (52.50; the library's row of that file is of another filter).
- **The check of the first batch refused every one of the 48 processes of
  the harness before** (their stream `delaunay3d_uniform`, replayed and in
  latency mode: 13 to 23 of the 27 chunks of its first batch read more
  than 1.5 instructions per call above the chunks behind it) **and none
  of the 48 of this one** (no chunk of a first batch did).

**The checks.** `bench.buffer_placement` (`bench/test_placement.cpp`), on
every system: every byte of a new buffer reads as the value the harness
writes, also where the buffer grew, where it moved to another offset and
where it is 16 MB that the allocator asks the system for; a buffer that is
kept keeps what stands in it; and on macOS the system is asked whether the
first, the middle and the last page of each buffer are wired
(`mach_vm_region`). `bench.first_batch` (`tools/check_first_batch.py`) runs
two fresh processes of the 1996 code and two of the library on `orient3d`
of `delaunay3d_uniform`: the chunks of the first batch that read more than
1.5 instructions per call above the median chunk behind it may be a tenth
of the batch, or a tenth more than twice the share of such chunks behind
the first batch (an interrupt or a preemption costs instructions too, in
every batch alike: at background priority at a load average of 10, 8 of 27
chunks of a wired buffer read 0.5 to 1.5 more), and the median chunk of
the first batch must read that median. It runs where the harness counts
what the system does for the process: macOS on a machine of its own. On a
virtual machine, whose counters read zero, and on Linux, whose counters
count user mode only, it reports itself as skipped, with the reason; so no
hosted CI runner judges it. And a harness without the fix fails it only
while the system is taking the state from pages; at a moment when it is
not, such a harness passes. The first check has no such condition. Nor can
the check of the first batch tell a harness that lost the wiring and still
writes (a variant of that kind passed it in 12 of 12 processes of the
review): the wiring is held by `bench.buffer_placement` alone, which such a
variant fails in every run. `bench.float_filter_pages` is the same pair for
the other program ([The other timed program](#the-other-timed-program)).

**What a result says of its buffers** is read by three tools, so that a
harness that lost the fix does not pass unseen. `bench.placement_smoke`
requires `"buffers"` under `"placement"` of a result of the built harness,
with the value of its system, for each kind of loop.
`tools/check_results.py` (`bench.results_one_revision`) requires it of
every committed file of `tools/bench_suite.py` and of
`tools/float_filter_bench.py`: `written and wired when taken` in a file of
macOS, `written when taken` elsewhere. The one exception is the revision of
the committed files, `5a51fb1`, whose harness took its buffers as the
allocator gave them and said nothing, which the check names when it
passes; a file of any other revision that does not say it is refused. And
`tools/compare_revs.py` prints a note under its verdict where its two
sides do not say the same, as a comparison of `main`'s harness with this
one does.

**The new code lies behind all other code.** The driver and the list of
workloads stand in front of the timed loops and of the library in the
program, and what is added there moves them
([The timed loops](#the-timed-loops)). A first version of this change,
with the write and the wiring in the header, made the driver 516 bytes
longer with Apple clang and moved all 20 loops and the library by 512
bytes. So the code that takes a block (`bench/buffers.cpp`) and the code
of the opt-in rows that were added with it (`bench/widest_workloads.cpp`,
[The sliver](#the-sliver)) are linked into another section than the rest
of the code, which the linker puts behind it (`cmake/CodeBehind.cmake`;
the test `bench.code_behind` reads the built harness); the driver calls
`take_block()` and `release_block()` where it called the allocator, with
the same arguments; what a result says of the buffers is part of a format
string and no argument; and the function that lists the workloads kept its
code under another name. Read with `nm` in `bench_predicates` of `main`
(`40f540c`) and of this harness, built the same way with each of the
three compilers:

| `bench_predicates` | the 20 timed loops | the predicates of the library and of the 1996 code | every other function that both programs have |
|---|---|---|---|
| Apple clang 21 | at the same addresses | at the same addresses | 695 of 763 at the same addresses; 68 lie 16 bytes further on (the stream of a workload in `bench/workloads.cpp`, whose lookup of a generator is one call longer, and behind it `sign_delaunay.cpp` and `sign_implementation.cpp`) |
| LLVM 22 | the same | the same | 698 of 778; 80 lie 16 bytes further on (the same) |
| GCC 16 | the same | the same | 608 of 610; two parts of the stream of a workload lie 8 bytes further up |

`float_filter_bench` is not in this table: its own driver changed with the
arrays of its chunks, and what moved in it is under
[The other timed program](#the-other-timed-program).

The two objects of the library are byte for byte those of `main` with
each of the three compilers, and so are the two objects that hold the
timed loops (`bench/kernel.cpp`, `bench/sign_kernel.cpp`). Read in the
programs of `5e0d165` and of `63ddb42`, the commit that first had this
change: the 20 functions that hold a timed loop have
every instruction at the address it had; the loops themselves (326
instructions with each of the clangs, 386 with GCC) are byte for byte the
same, and outside them 328 instructions of 3,842 with Apple clang, 92 of
3,770 with LLVM 22 and 20 of 2,603 with GCC differ in the operand that
names where a variable of the program or the stub of an imported function
lies (`adrp`, `ldr`, `bl`). `tools/check_loop_placement.py` prints the same
for both programs. **What did move is what lies behind
the code**: the new section stands between the code and the program's
constants, which lie 10,112 bytes further on with Apple clang, 10,192 with
LLVM 22 and 8,352 with GCC 16, the library's among them, and the
variables of the program lie one page further on with Apple clang. The
comparisons below are of the two programs as they are.

**The two programs compared.** `tools/compare_revs.py --build-dir-a
--build-dir-b`, the standard suite, the library on both sides, 12 rounds,
one compiler per hold of the machine: this harness against itself, and
the harness of `5e0d165` against this one (the same library, byte for
byte). How many of the 50 rows the [rule](#the-acceptance-rule) calls "no
difference", with the lowest and the highest ratio and the load average,
and every row with another verdict:

| compiler | this harness against itself | the harness before against this one | rows with another verdict |
|---|---|---|---|
| Apple clang 21 | 50 (0.9980 to 1.0041; load 6.0 to 6.6) | 48 (0.9967 to 1.0075; load 4.6 to 5.2) | inconclusive: `orient2d/mix_surface` 1.0038 [0.9905, 1.0124], `orient3d/degenerate_lattice` 1.0075 [0.9942, 1.0144] |
| LLVM 22 | 50 (0.9965 to 1.0028; load 3.3 to 4.0) | 47 (0.9942 to 1.0045; load 5.6 to 5.1) | **slower: `orient2d/mix_grid` 8.45 → 8.51, 1.0023 [1.0009, 1.0101]**; inconclusive: `orient2d/mix_surface` 1.0045 [0.9979, 1.0130], `incircle/degenerate_53bit` 1.0024 [0.9986, 1.0111] |
| GCC 16 | 50 (0.9979 to 1.0020; load 6.8 to 3.2) | 50 (0.9973 to 1.0018; load 6.3 to 6.0) | none |

- **No row is faster or slower in five of the six comparisons, and one
  row is "slower" in the sixth**: LLVM 22's `orient2d/mix_grid`, by a
  quarter of a percent in the median, with an interval that reaches 1.0101.
  It is one of the two rows of `orient2d` that scatter from process to
  process with the clangs ([What is not fixed](#what-is-not-fixed): 8.42
  to 8.55 in 38 of 40 processes; the committed file has 8.50, its ten
  processes 8.41 to 8.52), and a verdict of this kind on it is what the
  one-sided rule does with such a row
  ([The acceptance rule](#the-acceptance-rule)). It did not repeat. The
  same two programs on the 14 rows of `orient2d` in the order of the
  suite, 24 rounds (load average 3.7 to 3.8): all 14 "no difference",
  `mix_grid` 8.50 and 8.50, 1.0002 [0.9984, 1.0055], `mix_surface` 39.27
  and 39.26, 1.0003 [0.9939, 1.0025]. On `mix_grid`, `mix_surface` and
  `stage_C` alone, 24 rounds: 1.0001 [0.9989, 1.0006], 0.9990 [0.9978,
  1.0010] and 0.9998 [0.9994, 1.0004].
  The program of `5e0d165` against itself on those 14 rows, 24 rounds:
  `mix_grid` 8.50 and 8.50, 0.9986 [0.9953, 1.0004]. And the two
  programs with their loops at each of the 16 places
  (`tools/placement_scan.py --where harness --pads 0:4096:256 --pred
  orient2d --workload mix_grid,mix_surface`, three processes per
  placement, load average 2.9 to 3.3): `mix_grid` reads 8.48 to 8.51 in
  the program of `5e0d165`, and 8.49 to 8.53 at fifteen places and 8.42
  at one in this one (the fastest of the three processes of a placement:
  8.40 to 8.51 and 8.39 to 8.51);
  `mix_surface` reads 39.37 to 39.54 and 39.01 to 39.57 at fifteen
  places and 40.16 and 40.17 at the sixteenth, the same place in both
  programs (2,560 bytes of padding; a place of that row that this page
  did not have, and no effect of this change: issue #132). So the two
  programs read these rows alike at every place of the loops, and the
  8.45 of the comparison was a median of twelve processes of a row that
  reads 8.39 to 8.53 over the places and processes of these scans.
- **The four undecided rows are of the kinds that come out undecided
  with any harness**: `orient2d/mix_surface`, the other row of
  `orient2d` that scatters (this harness against itself read it 39.38
  and 39.07 with Apple clang, the same program on both sides), and two
  rows of a slow stage with few calls. Apple clang's two over 24 rounds,
  these rows alone: `orient2d/mix_surface` 1.0004 [0.9983, 1.0020],
  `orient3d/degenerate_lattice` 0.9982 [0.9946, 1.0017].
- **Measured again when `main` had moved** (`40f540c`, whose programs
  have a longer string of the build flags; with Apple clang 21 the
  driver's code is 16 bytes longer for it, and the 20 loops and the
  library lie where they lay): the program of that commit against this
  harness, 12 rounds. All
  50 rows are "no difference" with Apple clang 21 (0.9958 to 1.0029;
  load average 4.1 to 4.3) and with GCC 16 (0.9977 to 1.0041; 6.2 to
  3.3). With LLVM 22 (6.1 to 6.0), 49 are (0.9982 to 1.0026), and
  **`orient2d/mix_surface` is "slower", 39.05 → 39.49, 1.0047 [1.0004,
  1.0130]**: the other of the two rows that scatter. It did not repeat
  either. Over 24 rounds of the 14 rows of `orient2d` (load average 2.1
  to 2.8) the two programs read it 39.12 and 39.41, 1.0022 [0.9968,
  1.0075], "no difference" like the 13 other rows, where `main`'s
  program against itself (4.6 to 4.1) read 39.38 and 39.38, 0.9995
  [0.9931, 1.0055]; and with the loops at each of their 16 places it
  reads 39.34 to 39.54 in `main`'s program and 39.04 to 39.53 in this
  one at fifteen places, and 40.05 and 40.17 at the sixteenth (2,560
  bytes of padding, as before). So of three comparisons of 12 rounds of
  these two harnesses with LLVM 22, two called one of the two rows
  "slower", a different one each time, and over 24 rounds neither is.
  (A first run of Apple clang's comparison is not used: one disturbed
  process took a round from 20 rows, and five rows were undecided. Those
  five over 24 rounds: 0.9965 to 1.0008, each "no difference".)

### The other timed program

`float_filter_bench`, the timing program of the experiment of
[float-filter.md](float-filter.md), has memory of its own: two chunks per
stream, each with six arrays that its eight kernels read and write while
they are timed. A review of this change found the defect of issue #141
there, and it is fixed there with the same means.

**What was found.** The kernel `narrow` (the narrowing: the columns of a
chunk converted to binary32) writes an array that nothing else touches.
Each kernel is timed on every eighth chunk, so the pages of that array were
touched once in eight chunks, and always inside the timed region. The
arrays were `std::vector`s: written once, with zeros, when a stream
started, and not wired. Between two chunks of the narrowing the system took
the state from some of those pages, and the timed write paid for it. The
narrowing has no branch that depends on its input and retires the same
instructions on every chunk (within about 60), so such a chunk stands out:
it retires a multiple of about 3,317 instructions more.

Reproduced first with the program of `16cc506`, the commit that was
reviewed (Apple clang 21; `float_filter_bench --pred orient3d,incircle
--workload delaunay3d_uniform,delaunay2d_uniform --rotation R`, five fresh
processes for each of the eight rotations; load average 6.0 to 5.8): **13
of the 640 timed chunks of the narrowing retired 3,293 to 53,128
instructions more than the median chunk of their stream and process**, 1,
2, 3, 15 and 16 times what a page costs, and took 1.08 to 2.32 times its
cycles; the narrowing row of one process read 0.612 cycles per coordinate
where the median process reads 0.517. (The review had 8 and 13 of 640, and
3 of 128 in another mode.) Of the 2,560 timed chunks of the three batch
filters and of the scalar call, which retire the same instructions on
every chunk of these streams too, 12 retired more than 2,000 instructions
more: nine of them 3,608 to 5,083, which is what an interrupt costs, and
three of them 10,026, 43,108 and 79,431, the last two 13.0 and 23.9 times
what a page costs, in chunks whose nanoseconds grew as their cycles did
(both 1.46 and both 2.0 times those of the median chunk), where a chunk
that was preempted takes more nanoseconds than cycles. Those kernels read arrays
that are written right before the chunk is timed. **Inferred** from those
two that single pages of those arrays lost the state between that write
and the timed read, as a block that is written and not wired does in the
page experiment above. The smaller ones say nothing: in the program whose
arrays are wired, a kept chunk of these kernels retired up to 28,510
instructions more (in 16,000 chunks of five holds: several interrupts in
one chunk, or a chunk that was preempted and kept).

**What the program does now.** The six arrays of a chunk are
`PlacedBuffer`s, taken through `take_block()`: wired on macOS, then
written. Modulo a page of 16 KiB they lie where the allocator put the
`std::vector`s, which is what the columns of a chunk compete for the
first-level cache by ([float-filter.md](float-filter.md#10-timing)): every
array on a multiple of 16 KiB, but the verdicts of the second chunk of a
stream, which lay half a page behind those of the first (two blocks of
8 KiB in one page) and are put there now. One place is not what it was:
the verdicts of the first chunk of the first stream of a process lay 4,416
to 6,624 bytes into a page, differently from process to process, and lie on
a multiple now like those of every other stream. A result says what the
program did (`"buffers"` in its context).

**The two programs, in turn.** The program of `main` (`40f540c`) and this
one (`c2b84a9`, the commit that changed the program; the commits behind it
change no object of it, read with `cmp`), built the same way with each of
the three compilers; the processes of the reproduction, the two programs
alternating, one compiler per hold of the machine. A chunk "reads more" if
it retires more than 2,000 instructions above the median chunk of its
kernel, stream and process:

| compiler (load average) | chunks of the narrowing that read more, of 640: the program before | this program | chunks of the three batch filters that read more, of 1,920: before | this program | the narrowing row of a process over that of the median process, at most: before | this program |
|---|---|---|--:|--:|--:|--:|
| Apple clang 21 (6.8 to 6.2) | 12: 3,300 to 79,632 instructions more, 1.08 to 2.67 times the cycles | none | 4 | 4 | 1.22 | 1.03 |
| LLVM 22 (6.1 to 6.6) | 11: 3,312 to 79,673, 1.09 to 3.24 times the cycles | 2: 5,023 and 9,981 | 8 | 5 | 1.40 | 1.04 |
| GCC 16 (5.6 to 6.2) | 8: 3,243 to 78,060, 1.09 to 2.75 times the cycles | 2: 5,017 and 5,046 | 7 | 3 | 1.23 | 1.03 |

- **With this program no chunk of the narrowing retires a multiple of a
  page's cost more.** Four of its 1,920 chunks of these holds read more:
  three by 5,017
  to 5,046 instructions, which is an interrupt, and one by 9,981 in a
  chunk that the program did not keep (it did not run on one performance
  core from start to end). The chunks of the batch filters that read more
  do so by 2,134 to 22,466 instructions in this program and by 3,506 to
  18,812 in the program before: interrupts, one or several, and in
  neither program a count that only pages explain.
- **By the rule no row of a kernel is faster or slower for it.** The
  same processes, each pair of one rotation compared on the chunks both
  kept, the median ratio over the pairs with its interval as
  `tools/compare_revs.py` computes it, and the
  [rule](#the-acceptance-rule): all 16 rows of the two streams are "no
  difference" with each compiler (0.9913 to 1.0034 with Apple clang 21,
  0.9962 to 1.0035 with LLVM 22, 0.9941 to 1.0051 with GCC 16; 40 pairs
  each). The narrowing rows are among them: the page work is in one or
  two of a hundred chunks, and the median over the pairs does not see
  it, which is why a file of 16 processes shows it in single rows only
  ([What is not fixed](#what-is-not-fixed)).
- **Nor on `uniform` and `mix_grid`**, the four predicates and eight
  kernels, 64 rows per compiler, six processes of each program for each
  rotation (48 pairs; `orient2d` with Apple clang 21: 80 pairs): all 64
  rows are "no difference" with each of the three compilers (0.9882 to
  1.0053 with Apple clang 21, 0.9914 to 1.0052 with LLVM 22, 0.9824 to
  1.0062 with GCC 16; load average 4.2 to 5.3). A first comparison of 16
  pairs with Apple clang 21 (load average 7.5) had called two rows of
  `orient2d/uniform` "slower", the kernel `d` at 1.0072 [1.0024, 1.0137]
  and the narrowing at 1.0035 [1.0002, 1.0116], and eight rows
  undecided; over 80 pairs those two read 1.0011 [0.9993, 1.0053] and
  1.0005 [0.9977, 1.0025].
- **Rows did move, by less than the rule counts.** Of the 240 rows of
  these comparisons, 25 are more than 0.5% from 1 with an interval that
  excludes 1: six with Apple clang 21 (0.9882 to 0.9930), six with
  LLVM 22 (0.9914 to 1.0052) and thirteen with GCC 16 (0.9824 to
  1.0062). The largest is GCC's batch filter `c` of `orient3d`, 1.7%
  less on `uniform` and on `mix_grid` (0.9830 [0.9800, 0.9861] and
  0.9824 [0.9805, 0.9840]; 0.9941 on the Delaunay stream), next to its
  filter `double`, 0.5% to 0.6% more on all three streams; with Apple
  clang 21 the filter `d` reads 0.7% to 1.2% less on three of the six
  streams of `orient3d` and `incircle`. **Inferred**: that it is the
  place of the code, which this change moved (below) and which nothing
  in this program fixes; the arrays lie where they lay, modulo a page.
  It was not separated from the other things the change does (wired
  memory; a block for every array). The files of the experiment will
  read these rows accordingly when they are measured again.
- **The other column layout**, `--column-stride 8328` on `uniform`
  (Apple clang 21, 48 pairs; load average 6.0 to 5.6): all 32 rows are
  "no difference" (0.9936 to 1.0060), four of them more than 0.5% from 1
  with an interval that excludes 1 (the farthest: the filter `d` of
  `orient2d`, 1.0060 [1.0044, 1.0088]).

**What moved in the program.** The code that takes the arrays is in front
of the kernels in `float_filter_bench`, as the driver of `bench_predicates`
is in front of its loops, and unlike there the code of the driver could not
keep its length: a chunk whose arrays are other objects is other code.
Read with `nm` in the two programs (the kernels: the three batch filters,
the narrowing and the second pass of a pipeline, in
`bench/float_filter_kernels.cpp`, which has no place of its own in the
program; the loop of the scalar call is that of `bench/kernel.cpp`, in its
block of 256 bytes):

| compiler | the batch kernels | the eight loops of the scalar call | the library's predicates | the 1996 code |
|---|---|---|---|---|
| Apple clang 21 | 356 bytes further on | 512 further on | 512 further on | 528 further on |
| LLVM 22 | 4 bytes further up | at the same addresses | at the same addresses | 16 further on |
| GCC 16 | 800 bytes further up | 1,024 further up | 1,024 further up | 1,024 further up |

(The 16 bytes by which the 1996 code lies further on than the library
with the two clangs are the stream of a workload in front of it, which is
one call longer since the opt-in rows:
[the table above](#the-pages-of-the-inputs).) The loop of the
scalar call and the library moved together or not at all, so the distance
between them, which two rows of LLVM 22 follow
([What is not fixed](#what-is-not-fixed)), is what it was. The comparisons
above are of the programs as they are, and they are the evidence that no
row moved for it: with Apple clang 21 and GCC 16 every timed function of
the program lies somewhere else, and all 80 rows of each are "no
difference" by the rule.

**The check.** `bench.float_filter_pages` (`tools/check_chunk_pages.py`).
On every system: a result of the program says what it did with the arrays
of a chunk, in the words of a program that writes and wires them on its
system. Where the counters count what the system does for the process
(macOS, on a machine of its own, at the default priority): 40 fresh
processes, the streams and rotations of the reproduction; of the 640 timed
chunks of the narrowing,
those that read more may be six, or three times the share of the chunks
of the three batch filters that do (interrupts cost every kernel alike:
one or two of 640 chunks of a kernel on a quiet machine, many on a busy
one or at a low priority).
Only the chunks that the program kept are judged, and only a program that
kept at least half of them: at a low priority (`taskpolicy -b`) the program
runs on efficiency cores and keeps none, more than a tenth of the chunks
of every kernel retire thousands of instructions more (79 of 640 of the
narrowing and 213 of 1,920 of the batch filters in one run of this
program), and the check reports itself as skipped behind its first
process.

What it told in this section's holds, by the 40 results of one program of
one hold (kept chunks of the narrowing that read more, next to those of
the batch filters): it refused the program before in four holds of six
(13, 12, 10 and 8 next to 6, 2, 7 and 6) and passed it in two (5 next to
4; 7 next to 8); it refused a program with the arrays of this one and no
wiring in one hold of two (13 next to 8; 1 next to 1); and it passed this
program in five of five (0 to 2 next to 2 to 4). So, like the check of the
first batch, it fails for a program without the fix only while the system
is taking the state from enough pages, which changes from minute to
minute. What holds in every run is `bench.buffer_placement`, for the class
that all six arrays are: the program without wiring fails it each time.
And a program that wrote the narrowing's array before every timed chunk
and wired nothing would pass this check.

### The registers of the summing loop

A fifth thing of the harness that decides what a row reads, found after
the four above (issue #143): **which registers the compiler gives the
variables of the summing loop.** It is not fixed by the source. A check
reads it in the built harness, this section says which condition the
committed tables have, and what the other one reads.

**What was found.** The comparators' files that were committed until 7
December 2026 (measured on 26 November, commit `5b9f830`) had
Indirect_Predicates' `incircle` and `insphere` on random points at 39.80
and 59.05 cycles per call with GCC 16. The harness since pull request #129
reads 13.63 and 29.65, with the same retired instructions per call but for
the loop's one (109.01 and 108.00, 201.01 and 200.01), and the same at
every place of its stack, its inputs and its code that was tried. The
program of the old files, built again from that commit, reads 39.74 and
59.06 (medians of three processes, load average 3.5), and the two functions
of the comparator are instruction for instruction the same in the two
programs. The loops are not:

```
the harness of 5b9f830, GCC 16         the harness now, GCC 16
  add  x1, x20, #0x10                    add  x1, x19, #0x10
  mov  x0, x20                           mov  x0, x19
  add  x3, x20, #0x30                    add  x3, x19, #0x30
  add  x2, x20, #0x20                    add  x2, x19, #0x20
  blr  x22                               blr  x22
  fcmpe d0, #0.0                         fcmpe d0, #0.0
  add  x23, x23, #0x1                    cset w1, gt
  cset w0, gt                            cset w0, mi
  cset w1, mi                            sub  w1, w1, w0
  add  x20, x20, #0x40   ; the pointer   add  x21, x21, w1, sxtw  ; the sum
  sub  w0, w0, w1                        subs x20, x20, #0x1
  add  x19, x19, w0, sxtw  ; the sum     add  x19, x19, #0x40     ; the pointer
  cmp  x21, x23                          b.ne
  b.ne
```

The loop before kept its sum in `x19` and its pointer to the inputs in
`x20`; the loop now has the pointer in `x19`, the number of calls left in
`x20` and the sum in `x21`. Neither was chosen. The source names no
register, and the edit that gave the loops their place changed what GCC
made of it.

**Why those two registers.** GCC does not inline `IPs::incircle` and
`IPs::inSphere` into the wrapper that the harness calls, and each of them
saves two registers of its caller on every call, also on one that the
first filter decides, because it keeps its own result in one of them:

```
IPs::incircle, GCC 16 (the path of the first filter)
  sub  sp, sp, #0x2e0
  stp  x29, x30, [sp]
  stp  x19, x20, [sp, #0x10]    ; the caller's x19 and x20, with one store
  ...                           ; 8 loads and the filter
  cset w19, gt                  ; the result, in x19
  cset w8, mi
  subs w19, w19, w8
  b.eq <the stages behind the filter>
  mov  w0, w19
  ldp  x29, x30, [sp]
  ldp  x19, x20, [sp, #0x10]    ; and back, with one load
  add  sp, sp, #0x2e0
  ret
```

So where the loop has its sum in `x19` and its pointer in `x20`, both pass
through that store and that load on every call. The sum is not known
before the result of the call before. The pointer is what the loads of
the next call wait for.

**Turned on and off.** GCC 16, Indirect_Predicates, `incircle/uniform` and
`insphere/uniform`, CPU cycles per call: medians of five fresh processes
of each program in turn (load average 3.8 to 6.1). The variants of the
harness are its timed loops compiled again and linked with the other
objects of the program; the variants of the comparator are GCC's assembly
of its translation unit with the save and the restore of the two functions
rewritten, assembled and linked in the place of its library. Nothing else
of a program changes:

| the program | the loop's sum, pointer | `incircle` | `insphere` |
|---|---|--:|--:|
| of the old files (`5b9f830`) | `x19`, `x20` | 39.81 | 59.06 |
| the same with its loops out of line: the same 14 instructions, and GCC's choice of registers is another | `x21`, `x19` | 13.63 | 29.35 |
| the harness now | `x21`, `x19` | 13.63 | 29.64 |
| now, the sum next to the pointer | `x19`, `x20` | 39.31 | 60.19 |
| now, the other way round | `x20`, `x19` | 39.28 | 60.14 |
| now, the sum next to the count, the pointer elsewhere | `x19`, `x21` | 13.62 | 29.69 |
| now, the sum next to the predicate's address, the pointer elsewhere | `x19`, `x21` | 13.61 | 29.70 |
| now, the sum and the pointer in a pair that the function does not save | `x21`, `x22` | 13.61 | 29.69 |
| now, the sum in a register that the function does not save | `x23`, `x19` | 13.64 | 29.65 |
| now with the source of the loop before (an index that counts up, no place) | `x20`, `x19` | 39.03 | 59.12 |
| now without the place of the loops; without that of the stack; with the buffer zeroed when it is taken | `x21`, `x19` | 13.63 | 29.64 to 29.65 |
| of the old files, the function's save written `stp x20, x19` and its restore `ldp x20, x19`: the same two slots, the registers in the other order | `x19`, `x20` | 14.11 | 29.54 |
| of the old files, the save as two `str` and the restore as two `ldr` (two instructions more a call) | `x19`, `x20` | 13.63 | 29.03 |
| of the old files, the function without its branch to the stages behind the filter; called without the linker's stub | `x19`, `x20` | 40.34; 39.51 | 57.08; 59.13 |

- **It is the two registers of the pair, and nothing else of the two
  harnesses.** With the sum and the pointer in `x19` and `x20`, either way
  round, the rows read 39 and 60 in either harness; with one of the two in
  another register they read 13.6 and 29.6 in either harness. The place of
  the loops, the place of the stack, the buffer and the number of
  instructions of the loop (14 before, 13 now, 9 and 8 behind the call) do
  not move them.
- **It is the form of the save.** The same function with the pair written
  the other way round, which is how clang writes the save of two registers
  (`stp x20, x19`), or with two single stores and two single loads, reads
  14.1 and 13.6 on `incircle` in the program of the old files: what a
  save costs the loop depends on the instruction, not on the two slots of
  the stack.
- **The row then reads a little more than half of what a call takes from
  its arguments to its result**: in [latency mode](#latency-mode) the two
  functions take 70.5 and 101.0 cycles (the harness now, three processes,
  load average 4.6), and 39.8 and 59.1 are (70.5 + 9) / 2 and
  (101.0 + 17) / 2. Two calls are under way at a time, where in the
  other condition as many are as the processor has room for. That the
  old values equal what the library's own filters took in latency mode
  at the time (40.18 and 58.99) is a coincidence.

**What the processor does with a save**, as far as a probe shows.
`bench/save_pair_probe.cpp` is the summing loop and a callee in assembly,
with the callee's save and the loop's registers as the only things that
change (CPU cycles per call, the fastest of nine passes of 65,536 calls).
A multiplication in series is 3.1 cycles more from the callee's arguments
to its result: a chain of `fmul d0, d0, d1` takes 3.09 to 3.10 cycles
each, read with the same counters in three processes, which is the
figure of [From arguments to result](#from-arguments-to-result); those
"besides" are work that nothing waits for. Ten processes of the probe as
Apple clang 21 builds it and ten as GCC 16 builds it, in turn (load
average 4.2). A cell is the median of the twenty where they lie within
0.2 cycles of each other, and their range where they do not:

| the callee | no register saved | `str`, `str`: sum `x19`, pointer `x20` | `stp x20, x19`: sum `x19`, pointer `x20` | `stp x19, x20`: pointer `x19`, count `x20`, sum `x21` | `stp x19, x20`: sum `x19`, pointer `x20` | `stp x19, x20`: sum `x20`, pointer `x19` |
|---|--:|--:|--:|--:|--:|--:|
| 3 loads, 10 multiplications in series | 4.2 | 4.3 to 4.7 | 4.3 | 7.2 | 12.2 to 14.1 | 12.2 to 13.8 |
| 3 loads, 20 multiplications in series | 6.7 | 6.9 to 7.3 | 6.9 | 7.6 | 13.1 to 14.5 | 13.1 to 14.5 |
| behind a wrapper: 8 loads, 6 in series, 44 besides | 13.3 | 13.3 | 13.3 | 13.3 | 32.4 | 32.5 |
| behind a wrapper: 8 loads, 16 in series, 34 besides | 13.3 | 13.3 | 13.3 | 13.3 | 47.6 | 47.6 |
| behind a wrapper: 8 loads, 26 in series, 24 besides | 14.8 | 15.4 | 15.2 | 15.1 | 62.5 | 62.5 |
| behind a wrapper: 2 loads, 16 in series, 34 besides | 15.0 | 15.1 | 15.0 | 14.9 | 17.5 to 19.7 | 17.5 to 20.1 |

- **Which cells are not one number.** The cells of the callees with two
  or three loads, with the sum next to the pointer, differ from process
  to process: those of the first two rows anywhere in a range of one to
  two cycles, with both builds, and those of the last row between two
  values, 17.5 to 17.8 in all ten processes of Apple clang's build and
  in three of GCC's, 19.2 to 20.1 in the seven others. (A first run of
  the probe, one process of Apple clang's build at a load average of
  2.9, read 13.9 and 13.5, 13.8 and 13.8, and 19.6 and 19.5 there, and
  every other cell within 0.1 of the table.) They are the callees whose
  inputs the processor fetches ahead (below). The cells with eight
  loads, which the rest of this section rests on, are within 0.2 cycles
  in all twenty processes.
- **Measured.** A value of the loop that passes through `str` and `ldr`,
  or through `stp x20, x19` and `ldp x20, x19`, costs the loop a few
  tenths of a cycle at most (4.3 cycles where the callee without a save
  takes 4.2, and 15.2 for 14.8 in the row where it is most; 4.3 to 4.7
  and 15.4 with the two instructions more of `str` and `ldr`), also
  where the sum and the pointer are the two registers. Through
  `stp x19, x20` and `ldp x19, x20` it costs a wait even with the sum
  elsewhere: 7.2 cycles
  a call with a callee that would take 4.2, because the pointer goes
  round through that store once per call (a function of 13 cycles does
  not see it: 13.3 in both). With the sum in the other register of that
  pair the loop takes longer by an amount that grows with the time the
  callee takes from its arguments to its result, and by much more where
  the callee loads through eight pointers than through two or three:
  with eight loads 32.4, 47.6 and 62.5 cycles for 6, 16 and 26
  multiplications in series, where the same callees take 13.3 to 15.1
  with the registers apart. That is 15 cycles more for every ten
  multiplications, which are 31 cycles by which the result comes later:
  **one half, which is what two calls under way at a time give**, each
  call waiting for the result of the call before the last. With two
  loads the callee reads 17.5 to 20.1 for 14.9 to 15.0; with three loads
  and nothing besides, 12.2 to 14.5 for 7.2 to 7.6. Which of the two
  registers holds the sum makes no difference (the last two columns).
- **Inferred.** The M4 hands a store of two registers written the lower
  register first on to the load as a whole: the load gets neither register
  before both halves of the store are known, so the pointer waits for the
  sum, and the sum waits for the result of the call before. A store
  written the other way round, or two single stores, it resolves for each
  register by itself, without a wait. And where a callee has few loads at
  a constant distance from call to call, the processor reads the inputs
  of the next call before their address is known (it predicts the
  addresses, as [latency mode](#latency-mode) found), so the calls
  overlap although the pointer is late; with eight loads it does not.
  None of this was looked up in a description of the processor; the probe
  and the rows above are what it rests on.

**Which rows have a second value.** The harness as it is (A) against the
same sources built with the sum in `x19` and the pointer in `x20` (B:
`-DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON`, below), in the program that has
the comparators (LLVM 22: the program without them),
`tools/compare_revs.py --build-dir-a --build-dir-b`, 12 rounds, one
comparison per implementation and compiler (load average 2.6 to 6.6). The
library, the 1996 code and Indirect_Predicates on all 50 rows of the
standard suite, the other comparators on the 16 rows that their first
filters decide for the most part (`uniform`, `mix_easy`, `mix_grid`,
`mix_surface`). How many rows the [rule](#the-acceptance-rule) calls "no
difference", and every other row with its cycles in A and in B:

| implementation | GCC 16 | Apple clang 21 | LLVM 22 |
|---|---|---|---|
| this library | 49 of 50 (ratios 0.997 to 1.004); `orient2d/degenerate_53bit` 59.2 → 62.9 (1.063 [1.062, 1.064]) | 45 of 50 (0.997 to 1.005); five rows of `orient3d` that reach the integer stage 0.9% to 1.6% more (`stage_C` 90.3 → 91.6, 1.016 [1.007, 1.022]) | 43 of 50 (0.999 to 1.006); seven rows of `orient3d` behind the first filter 1.0% to 4.1% more (`near_degenerate` 88.2 → 91.7, 1.041 [1.039, 1.043]) |
| the 1996 code | 50 of 50 (0.995 to 1.003) | 45 of 50 (0.991 to 1.003); `orient2d/degenerate_lattice`, `stage_B`, `stage_Bx` and `stage_C` 4.9% to 5.5% less (`stage_B` 34.2 → 32.6, 0.951 [0.947, 0.958]); `orient2d/degenerate_53bit` 1.1% more | 43 of 50 (0.995 to 1.007); the same four rows 4.0% to 5.0% less; `insphere/degenerate_lattice` 0.8% more; two rows inconclusive |
| Indirect_Predicates | 42 of 50 (0.996 to 1.006); `incircle/uniform` 13.63 → 39.29 (2.884), `mix_easy` 62.2 → 88.4, `mix_grid` 64.0 → 89.3; `insphere/uniform` 29.65 → 60.20 (2.029), `mix_easy` 222 → 253, `mix_grid` 498 → 531; two rows inconclusive | 40 of 50 (0.992 to 1.003); `orient2d/stage_C` 38.2 → 43.1 (1.129 [1.127, 1.130]) and four more rows of `orient2d` behind the filter 1.3% to 2.8% more; `insphere/uniform` 30.4 → 29.0 (0.955 [0.948, 0.960]); four rows inconclusive | not measured |
| Geogram PCK | 16 of 16 (0.999 to 1.005) | 16 of 16 (0.987 to 1.002) | not measured |
| CGAL EPICK | 15 of 16 (0.997 to 1.001); one row inconclusive | 16 of 16 (0.997 to 1.003) | not measured |
| GeometricPredicates | 16 of 16 (0.998 to 1.003) | 13 of 16 (0.992 to 1.007); `orient3d/uniform` 19.14 → 19.49 (1.018), `orient3d/mix_easy` 1.1% and `incircle/mix_grid` 0.8% more | not measured |

- **Every row that a first filter of this library or of the 1996 code
  decides reads the same in both conditions**, with each of the three
  compilers: neither saves a register on that path (read in the programs,
  and measured: `uniform`, `stage_A0`, `stage_A`, `wide_exponents`,
  `mix_easy` and `mix_grid` of the four predicates are within 0.5% in all
  six comparisons).
- **With GCC, Indirect_Predicates' `incircle` and `insphere` are the two
  functions with a second value on their first filter**, on the six rows
  that are mostly that filter; the save of `x19` and `x20` on every call
  is theirs alone among the functions that the harness calls (the other
  comparators' functions and Indirect_Predicates' `orient2d` and
  `orient3d` save floating-point registers there, or none). The other 92
  rows of the comparators that were measured with GCC are within 0.6%.
- **With GCC, one row of this library has a second value:
  `orient2d/degenerate_53bit`, 59.2 cycles and 62.9.** Eight of its ten
  calls go on to the integer stage, whose functions save `x19` with `x20`
  and `x21` with `x22` as GCC writes it. That is the 6% by which this row
  differed between the harness of the revision before and this one, for
  which [What the harness reads now](#what-the-harness-reads-now) had no
  reason: the harness before kept its sum in `x19` and its pointer in
  `x20`. With the loop's variables in nine arrangements (seven processes
  of each in turn, load average 5.1 to 5.7) the row reads 62.9 to 63.0 in
  the four that have the sum and the pointer in one pair (`x19` with
  `x20` either way round, `x21` with `x22`, and the loop of the harness
  before) and 59.1 in the five others, among them the compiler's own
  registers named, which has the two closing instructions of the named
  loop and nothing else of it. The other rows of the integer stage, whose
  calls take longer, do not show it with GCC.
- **With the clangs no row reads two or three times as much, and rows of
  functions that save the loop's registers move by up to 13%, in both
  directions.** clang writes the save of a pair with the higher register
  first, the form that costs the loop nothing in the probe. Yet the
  1996 code's `orient2d` reads 4% to 5.5% less on the four rows that its
  stages B and C decide, with both clangs; the library's `orient3d` reads
  1% to 4% more on the rows of the integer stage; Indirect_Predicates'
  `orient2d/stage_C` reads 12.9% more and its `insphere/uniform` 4.5%
  less. What the processor does there was not looked for; the next
  paragraph has what was measured about it.

**With clang: a row by the register of the sum, and the eighth
instruction of the loop.** The comparison above has two arrangements of
the registers. Apple clang's loop has the count in `x19`, the pointer in
`x20`, the predicate's address in `x21` and the sum in `x22`; the same
loop with its variables in other registers, and with seven, eight or
nine instructions behind its call (the eighth is the instruction that
does nothing, [The timed loops](#the-timed-loops)), on random points.
Medians of five or seven processes of each of 22 programs in turn, load
average 3.4 to 5.1; the columns are where the sum is, and the numbers of
a cell are for seven, eight and, where it was built, nine instructions:

| row (Apple clang 21, `uniform`) | the sum in `x21` or `x22` (where the loop has it) | the sum in `x23` or `x24` | the sum in `x25` or `x27` | the sum in `x19`, the pointer in `x20` |
|---|---|---|---|---|
| Indirect_Predicates, `insphere` | 29.00, 30.34 to 30.52, 30.46 | 29.60 to 29.62, 29.47 to 29.59 | 28.91 to 28.93, 28.90 to 28.91, 28.93 | 29.64, 28.98 |
| Indirect_Predicates, `incircle` | 16.12, 16.21 to 16.24, 16.32 | 16.10 to 16.13, 16.19 to 16.20 | 16.10 to 16.12, 16.18 to 16.21, 16.30 | 16.11, 16.22 |
| GeometricPredicates, `orient3d` | 19.15, 19.15 | 19.15, 18.74 to 18.78 | 18.41, 18.34 | 19.52, 19.50 |
| GeometricPredicates, `incircle` | 11.49, 11.53 | 11.50 to 11.51, 11.53 | 11.55, 11.58 | 11.57, 11.61 |
| CGAL, `insphere` | 95.21, 92.43, 93.39 | 95.05 to 95.14, 92.37 to 92.43 | 95.19, 92.47, 93.37 | 94.93, 92.50 |
| Geogram, `orient2d` | 45.35, 45.40 | 45.40, 45.31 | 45.51, 45.44 | 44.72, 44.74 |
| this library: `orient2d`; `orient3d`; `incircle`; `insphere` | 4.11, 4.21; 11.04, 11.03; 11.86, 11.89; 24.51, 24.53 | 4.11, 4.21; 11.04, 11.03; 11.87, 11.84; 24.50, 24.51 | 4.11, 4.21; 11.03, 11.03; 11.86, 11.86; 24.50, 24.52 | 4.11, 4.21; 11.03, 11.03; 11.87, 11.88; 24.50, 24.53 |
| the 1996 code: `orient3d`; `incircle`; `insphere` | 13.56; 15.26, 15.25; 40.81 | 13.56; 15.27, 15.25; 40.81 | 13.56; 15.26, 15.25; 40.81 | 13.56; 15.26, 15.25; 40.81 to 40.82 |

- **Indirect_Predicates' `insphere` reads 28.9 to 30.5 by the register of
  the sum, and the eighth instruction moves it only where the sum lies in
  `x19` to `x22`**: by +1.4 cycles (+5%) with the sum in `x21` or `x22`,
  which is where the loop has it, by -0.7 with the sum next to the
  pointer, and by nothing with the sum in `x23` to `x27`. This function
  saves all five pairs on every call, so the sum goes through its frame
  wherever it lies; `x20`/`x19` and `x22`/`x21` are the pairs it stores
  last and loads first. That answers why one instruction of the harness
  moved this row (and `insphere/mix_easy`, which is the same function on
  98 calls of 100) and no row of the library: **the library's and the 1996
  code's first filters save no register, so the sum never leaves its
  register, and their rows read the same wherever it is** (the last two
  rows of the table; `orient2d` reads its tenth of a cycle more with eight
  in every column, which is the count alone).
- **GeometricPredicates' `orient3d` reads 18.3 to 19.5** the same way
  (6%); its `incircle`, which the README compares with the library's,
  11.49 to 11.61 (1%), against the library's 11.84 to 11.89.
- **CGAL's `insphere` does not follow the registers and does follow the
  number of instructions behind the call**: 95.2 with seven, 92.4 with
  eight, 93.4 with nine, in every column. Its wrapper stores the fifteen
  coordinates on its stack as points and the function loads them again;
  which of that waits for what, and why by the length of the loop, was
  not found (issue #132). `insphere/mix_grid` is the same function on 93
  calls of 100 (147.5, 144.6, 145.6).
- **Geogram's `orient2d`**, whose function saves `x20` and `x19` alone,
  reads 1.4% less with the sum in that pair (44.7 against 45.3 to 45.5),
  and the same with seven and eight; `orient2d/wide_exponents` read 168.1
  to 168.7 in all eight programs, so the 1.1% that pull request #142
  measured between seven and eight on that row was not reproduced.
- What the processor does in each of these cases was not looked for. What
  is measured is that a row whose function saves the loop's registers
  carries a part of the loop's register allocation with clang, in either
  direction: up to 6% on these rows of first filters, up to 13% on the
  rows of the comparison above, and nothing on the first filters of the
  library and of the 1996 code.

**What a caller's program sees.** Both conditions are a caller's. A loop
that keeps a value computed from the results across the call (a sum, a
count of the positive ones, the largest so far) and a pointer or an index
for the next call has both in registers that the callee must hand back,
and compilers give those out from `x19` upwards: the harness before had
its sum in `x19` and its pointer in `x20` by GCC's own choice, and has
them apart since by GCC's own choice. Such a caller gets the higher
numbers if the function it calls saves that pair on every call, with one
store, written the lower register first, and reads more inputs than the
processor fetches ahead: of the functions measured here, GCC's builds of
Indirect_Predicates' `incircle` and `insphere`. A caller that branches on
each result, or keeps its sum elsewhere, gets the lower ones. A caller of
this library gets one number either way for every call that a first
filter decides; for the calls behind it the comparison above has what
the other condition costs (6% on one row with GCC, 1% to 4% on rows of
`orient3d` with the clangs).

**What the harness does now.** The source still names no register, and
the timed loops are instruction for instruction what they were (the
objects of the harness are byte for byte those of the revision before,
with the three compilers). What is new is that the condition is checked,
and that the other one can be built:

- **The check** (`tools/check_loop_placement.py`, point 7; the test
  `bench.loop_placement`) reads the summing loops of the built harness,
  the four of the standard suite and the four of the sign-returning
  functions: which registers hold, at the call, a value that a result has
  reached (the sum), and from which registers that the call hands back
  the arguments of the next call are computed (the pointer). A sum and a
  pointer in the two registers of one pair are refused (`x19` with `x20`,
  `x21` with `x22`, and so on, which is how both compilers pair them), and
  so is a loop that is not one block, of which the registers cannot be
  read. The registers are listed for every loop. With the three compilers
  today: the pointer in `x19` and the sum in `x21` (GCC 16), the pointer
  in `x20` and the sum in `x22` (Apple clang 21 and LLVM 22), in all eight
  loops.
- **The other condition** is a build option,
  `-DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON` (arm64, GCC or clang): the
  four variables of the standard suite's summing loop are then declared
  in named registers, the sum in `x19`, the pointer in `x20`, the count in
  `x21` and the predicate's address in `x22`. The loop has the same
  instructions but for the registers, and with GCC but for the two that
  close it (`sub` and `cbnz` where it has `subs` and `b.ne`). Every result
  of such a build says so (`"timed_loops"` under `"placement"`),
  `bench.loop_placement` is registered there as a test that has to fail,
  `tools/bench_suite.py` does not measure such a program unless it is
  told to, `tools/check_results.py` refuses such a file among the
  committed results, and `tools/compare_revs.py` prints a note under its
  verdict when a side is such a build: the table then compares the two
  conditions of the loop, not two revisions, and its "slower" is about
  the loop. To measure a comparator in both conditions:

  ```sh
  cmake -S . -B build-cmp-gcc16 -DCMAKE_BUILD_TYPE=Release -DSHEWCHUK_BUILD_COMPARATORS=ON \
    -DCMAKE_C_COMPILER=/opt/homebrew/bin/gcc-16 -DCMAKE_CXX_COMPILER=/opt/homebrew/bin/g++-16
  cmake -S . -B build-next-gcc16 -DCMAKE_BUILD_TYPE=Release -DSHEWCHUK_BUILD_COMPARATORS=ON \
    -DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON \
    -DCMAKE_C_COMPILER=/opt/homebrew/bin/gcc-16 -DCMAKE_CXX_COMPILER=/opt/homebrew/bin/g++-16
  cmake --build build-cmp-gcc16 -j 4 --target bench_predicates
  cmake --build build-next-gcc16 -j 4 --target bench_predicates
  tools/compare_revs.py --build-dir-a build-cmp-gcc16 --build-dir-b build-next-gcc16 \
    --impl-a indirect --impl-b indirect --pred incircle,insphere
  ```

- **The tool that writes the committed files runs the check first.**
  GCC 16 and LLVM 22 on macOS are no legs of the CI, so no test of a
  pull request reads their loops, and a file says about its loops only
  that they have their place. So `tools/bench_suite.py` reads the loops
  of the program it is given before it starts the first process, with
  the same check and the same count behind the call as
  `bench.loop_placement` (on macOS for arm64, where the rule was
  measured and the committed files are; with the `nm` and the `objdump`
  of the build tree). A program whose loops are refused is not measured:
  the tool prints the lines of the check and stops with status 2, and
  with `--allow-invalid`, which a committed file may not be written
  with, it measures and says so. What it read goes into the file
  (`"loops_read"` in the context): that the loops were judged and passed,
  and for each of the eight summing loops the registers of the sum and
  those the arguments are computed from. `tools/check_results.py`
  requires that entry, judged and passed, of every file of
  `tools/bench_suite.py` but those of the revision that was measured
  before the tool wrote it (`5a51fb1`, whose loops were read by hand for
  this section: the registers above). From the next measurement on, a
  file without the entry does not pass. A
  compiler that puts the sum next to the pointer is then refused before
  anything is measured; the remedy is to name registers for the loop's
  variables, as `SHEWCHUK_BENCH_SUMMING_VARIABLE` of `bench/placement.h`
  does for the other condition, and to measure what that does to the
  rows.
- **What the check does not hold.** It knows the pairs as GCC and clang
  form them. A function that stored other registers together (`x20` with
  `x21`) would pair the sum with the pointer where the check sees none;
  no function of the programs measured here does. It reads the loop, not
  the functions: which of them save what on the path of their first
  filter was read by hand for the table above. And with clang the
  register of the sum still moves rows of functions that save registers,
  by up to 13% and in both directions; no register is the right one
  there, and the harness leaves it where the compiler puts it.

### What the harness reads now

**The loops at each of their 16 places.** `tools/placement_scan.py --where
harness --pads 0:4096:256`: 256 bytes more in front of everything per
placement, and behind the harness as many as keep the library at its
place in a 4 KiB period, so that the loops take each of the 16 places a
link can give them and nothing else that is timed moves. The harness as
it is now, with eight instructions behind the call of its summing loop
for each of the three compilers; three processes per placement, all of
the calls of a row; the lowest and the highest of the 16 medians (load
average 3.0 to 3.7). The rows that the first test of `orient2d` or a
first filter decides:

| compiler | `orient2d/uniform` | `orient2d/stage_A0` | `orient2d/stage_A` | `orient3d/uniform` | `incircle/uniform` | `insphere/uniform` |
|---|--:|--:|--:|--:|--:|--:|
| Apple clang 21 | 4.21 to 4.23 | 4.21 to 4.23 | 4.21 to 4.23 | 11.03 to 11.06 | 11.84 to 11.90 | 24.54 to 24.59 |
| LLVM 22 | 4.21 to 4.22 | 4.21 to 4.23 | 4.21 to 4.24 | 11.03 to 11.06 | 11.85 to 11.91 | 24.53 to 24.60 |
| GCC 16 | 4.21 to 4.22 | 4.21 to 4.22 | 4.22 | 11.07 to 11.12 | 12.02 to 12.08 | 24.86 to 25.01 |

(GCC's three rows of `orient2d` are of a second scan, of those rows
alone, at a load average of 3.4. In the first, which had the eighteen
rows of this table and the next, they read 4.21 to 4.24, 4.22 to 4.28
and 4.22 to 4.26: the 4.28 at a placement two of whose three processes
had kept 60 and 49 of their 64 chunks, and the fastest process of each
placement 4.21 to 4.24 on the three rows.)

The three first-test rows are within 0.03 cycles over the 16 places with
each compiler, and **the three compilers read them alike: 4.21 cycles**
in an undisturbed process, where the harness of the revision before read
4.11 with the clangs and 4.31 with GCC. Both differences are the
harness's own. The summing loop has eight instructions behind its call
with each compiler now, and a loop of eight reads the first test a tenth
of a cycle higher than one of seven, which is what the clangs had
([The timed loops](#the-timed-loops) says what the eighth is for). GCC's
loop had eight before, and its closing branch stood at a place that cost
a tenth more: that tenth is gone.

**The rows that reach the slow stages, in the same scans**: the lowest
and the highest of the 16 medians, and how far apart they are.

| row | Apple clang 21 | LLVM 22 | GCC 16 |
|---|--:|--:|--:|
| `orient2d/stage_C` | 26.46 to 26.55 (0.3%) | 26.50 to 26.65 (0.6%) | 27.52 to 27.72 (0.7%) |
| `orient2d/mix_grid` | 8.42 to 8.51 (1.1%) | 8.38 to 8.53 (1.9%) | 8.91 to 8.99 (0.9%) |
| `orient2d/mix_surface` | 39.20 to 39.60 (1.0%) | 38.99 to 39.54 (1.4%) | 38.83 to 39.10 (0.7%) |
| `orient3d/stage_C` | 90.48 to 91.28 (0.9%) | 88.01 to 89.13 (1.3%) | 122.2 to 123.4 (0.9%) |
| `orient3d/mix_grid` | 21.21 to 21.31 (0.5%) | **21.43 to 21.93 (2.3%)** | 21.46 to 21.59 (0.6%) |
| `orient3d/mix_surface` | 80.58 to 81.62 (1.3%) | **81.23 to 82.79 (1.9%)** | 99.37 to 100.3 (1.0%) |
| `incircle/stage_C` | 72.24 to 73.05 (1.1%) | 72.34 to 73.75 (2.0%) | 102.5 to 103.8 at fifteen places, **106.1** at one (3.5%) |
| `incircle/mix_grid` | 20.60 to 20.71 (0.5%) | 20.46 to 20.64 (0.9%) | 21.35 to 21.57 (1.0%) |
| `incircle/mix_surface` | 70.11 to 70.73 (0.9%) | 70.08 to 70.90 (1.2%) | 85.81 to 86.73 (1.1%) |
| `insphere/stage_C` | 208.3 to 209.8 (0.7%) | 212.6 to 214.0 (0.7%) | 253.7 to 258.2 (1.8%) |
| `insphere/mix_grid` | 42.44 to 42.70 (0.6%) | 42.73 to 43.06 (0.8%) | 45.16 to 45.59 (1.0%) |
| `insphere/mix_surface` | 161.2 to 162.6 (0.9%) | 162.9 to 164.1 (0.8%) | 190.4 to 192.8 (1.2%) |

- **With LLVM 22, `orient3d/mix_grid` and `orient3d/mix_surface` are not
  flat.** The three processes of a placement agree within 0.7% on
  `mix_grid` at fifteen of the sixteen, and the placements differ by
  2.3%: 21.92 and 21.93 at two
  neighbouring places, 21.75 to 21.78 at three more, 21.43 to 21.70 at
  the other eleven. It is a place, it was there before the loops had
  theirs, and this harness does not remove it:
  [What is not fixed](#what-is-not-fixed) has the scans and what the
  place is. With Apple clang 21 and GCC 16 the two rows are flat.
- **The other rows that are more than 1.4% wide scatter from process to
  process, at one place as between places.** LLVM 22's `incircle/stage_C`
  (32,768 calls): the three processes of one placement read 72.2 to
  73.9, 72.5 to 74.6 or 72.8 to 74.0. `orient2d/mix_grid` with LLVM 22 is
  as wide as it is in one program ([The timed loops](#the-timed-loops)).
  GCC's `insphere/stage_C` (8,192 calls): single processes read 257 to
  265 at six of the sixteen placements, two of the three at two of
  them, where the others read 253 to 256; the fastest process of each
  placement reads 252.8 to 254.6.
- **GCC's `incircle/stage_C` reads more at one place.** At 2,560 bytes
  of padding its three processes read 104.5 to 106.4, where the other
  fifteen placements read 102.5 to 103.8. A second scan of this row
  alone (load average 3.4) read 104.0 to 104.5 there and 102.7 to 103.8
  at the fifteen others: the same place, by 1.5% this time. So this row
  of GCC (32,768 calls, all of which reach the integer stage) is not
  flat over the places of the loop either. What that place is was not
  looked for (issue #132).

The loops of the sign-returning functions at their 16 places, on
`uniform`: the scan of the first version of pull request #129 (three
processes per placement, a quarter of the calls, load average 3 to 8).
They were not measured again. These twelve loops have the same
instructions in the program as it is now, with each of the three
compilers. They lie elsewhere (the clangs' blocks 768 bytes further on
than in the first two versions, GCC's 2,048 bytes further on than in
the second), which for a loop is another of the 16 places of this scan;
and the library lies elsewhere too (512 bytes further on with the
clangs, 2,048 with GCC), which this scan does not move:

| compiler | loop | `orient2d` | `orient3d` | `incircle` | `insphere` |
|---|---|--:|--:|--:|--:|
| Apple clang 21 | summing | 5.03 to 5.05 | 11.13 to 11.15 | 12.05 to 12.06 | 24.60 to 24.63 |
| | branching on the returned int | 23.09 to 23.15 | 32.05 to 32.17 | 32.62 to 32.73 | 47.74 to 47.81 |
| | branching on the returned double | 21.67 to 21.70 | 30.60 to 30.66 | 31.42 to 31.51 | 46.23 to 46.46 |
| LLVM 22 | summing | 5.03 to 5.05 | 11.12 to 11.15, and 11.18 at one place | 12.05 to 12.07 | 24.57 to 24.60 |
| | branching on the returned int | 23.08 to 23.13 | 32.08 to 32.26, and **32.80** at one place | 32.64 to 32.70, and 32.91 at one | 48.76 to 48.92 |
| | branching on the returned double | 21.66 to 21.81 | 30.58 to 30.67, and **31.36** at one place | 31.42 to 31.47, and 31.77 at one | 46.62 to 46.73 |
| GCC 16 | summing | 4.17 to 4.18 | 11.33 to 11.34 | 13.19 to 13.21 | 25.18 to 25.22 |
| | branching on the returned int | 22.70 to 22.78 | 32.89 to 32.95 | 33.80 to 33.86 | 47.50 to 47.64 |
| | branching on the returned double | 23.43 to 23.50 | 31.88 to 31.96 | 32.30 to 32.39 | 47.28 to 47.48 |

- **The summing loops are flat**: within 0.02 cycles for `orient2d`, and
  within 0.06 for the others.
- **The branching loops are flat within 0.5% with Apple clang and GCC, and
  with LLVM 22 but for two places.** At one of the 16 (3,328 bytes of
  padding) the three loops of `orient3d` read 2.1% and 2.4% higher
  (branching) and 0.4% higher (summing), and at another (3,840) the two
  branching loops of `incircle` 0.7% and 1.0%. A second scan of the two
  predicates, five processes per placement, read the same: 33.00 against
  32.12 to 32.27 and 31.36 against 30.61 to 30.68 for `orient3d` at
  3,328, and 32.92 against 32.62 to 32.73 and 31.88 against 31.41 to
  31.51 for `incircle` at 3,840. So it is a place and not a disturbed
  run. The three loops of `orient3d` lie at different places in their
  pages there (their blocks start at 2,560, 3,840 and 3,328 bytes) and at
  different distances from the functions they call in a 4 KiB period
  (1,488, 2,992 and 2,256 bytes), so it is neither where a loop lies in
  its page or its block nor that distance, and the library kept its place.
  What it is was not found (issue #132). The rows of the first test and
  of the first filters do not show it in the loop of the standard suite;
  whether it is what two mixtures of `orient3d` show there
  ([What is not fixed](#what-is-not-fixed)) was not examined.
- **The branching loops read less than they did** (Apple clang, on the
  int: 23.1 where the 16 slots of the loop before read 23.45 to 23.84; on
  the double 21.7 against 22.06 to 22.36): their source changed with their
  placement, the two lists stay in registers, and they stand at one of the
  places they used to be moved over. `insphere` in this program reads the
  lower of [its two values](#the-sign-returning-functions) because the
  library happens to lie where it has it (`shewchuk_insphere()` 8 bytes in
  front of a 4 KiB boundary, with Apple clang).

**The tool against itself.** `tools/compare_revs.py --binary-a
--binary-b` on the standard suite, 12 rounds, the harness as it is now
with the library of the revision before: against the same file; against
a copy at a path 8 characters longer; and against a copy at a path 13
characters longer that is started with 21 characters of arguments more
(8 and 13 are two of the lengths at which the harness before read the
`insphere` rows higher). How many of the 50 rows the
[rule](#the-acceptance-rule) calls "no difference", the lowest and the
highest ratio, and every row with another verdict, with its ratio and
interval. The clangs' rows are of the loop of eight (load average 3.5 to
5.5, with other work on the machine). GCC's are of the program of the
second version of pull request #129 (load average 2.8 to 4.8): its
loops and its library have the same instructions in the program as it is
now and lie 2,048 bytes further on there, and the path and the arguments
were compared one at a time:

| compiler | the same file | a copy at a path 8 characters longer | a copy 13 characters longer, with 21 characters of arguments more |
|---|---|---|---|
| Apple clang 21 | 49 (0.9969 to 1.0059); `orient3d/stage_C` inconclusive: 0.9986 [0.9934, 1.0100] | 50 (0.9944 to 1.0025) | 48 (0.9950 to 1.0051); `orient2d/stage_A0` inconclusive: 1.0044 [0.9957, 1.0116]; `incircle/stage_C` inconclusive: 1.0013 [0.9991, 1.0114] |
| LLVM 22 | 50 (0.9962 to 1.0056) | 50 (0.9960 to 1.0031) | 49 (0.9979 to 1.0077); `incircle/stage_B` inconclusive: 1.0077 [0.9987, 1.0106] |
| GCC 16 | 50 (0.9978 to 1.0024) | 50 (0.9978 to 1.0011) | the path: 50 (0.9976 to 1.0017); the arguments: 50 (0.9983 to 1.0031) |

- **No row is "faster" or "slower" in any of these comparisons**, and
  the six `insphere` rows of issue #124 are "no difference" in each.
- **The three rows that had two values per process with the loop of
  seven are "no difference" in every one of the clangs' six**:
  `orient2d/stage_C` has no round more than 0.8% off 1 in any of them
  (its intervals: [0.9986, 1.0009], [0.9977, 1.0007], [0.9989, 1.0018],
  [0.9995, 1.0018], [0.9987, 1.0016], [0.9986, 1.0014]), and
  `orient2d/mix_grid` has 1 to 5 of its 12 rounds there, with intervals
  between [0.9936, 1.0014] and [0.9965, 1.0077]. With the loop of
  seven, which the clangs had in the first two versions of the pull
  request, four of their eight comparisons left one to three rows
  undecided, six of the seven those rows (`orient2d/mix_grid` 1.0001
  [0.9926, 1.0172] and 0.9999 [0.9900, 1.0144], `mix_surface` twice,
  `stage_C` twice), and 3 to 9 of the 12 rounds of `mix_grid` were more
  than 0.8% off 1 in each of the eight. Run again with 24 rounds those
  rows were "no difference", which was the one-sided rule and not a
  decision ([The acceptance rule](#the-acceptance-rule)).
- **Three of the clangs' six comparisons leave one or two rows
  undecided**, four in all, each with a median within 0.8% of 1 and an
  upper end of 1.0100 to 1.0116. Three are rows of a slow stage with
  few calls that scatter by 1% to 2% from process to process with any
  harness (`orient3d/stage_C`, `incircle/stage_C`, `incircle/stage_B`:
  [The acceptance rule](#the-acceptance-rule)), and the fourth is
  `orient2d/stage_A0`, the row with single processes that read a third
  of a cycle more ([What is not fixed](#what-is-not-fixed)): 5 of its 12
  rounds were more than 0.8% off 1, one of them 3.7% and one 2.6%. None
  of the four came out undecided in another of the six.
- **One comparison was discarded and made again**: LLVM 22 against the
  copy at the longer path with the longer arguments. In its second half
  single rounds read ratios of 0.51, 0.77, 1.18 and 1.64 on rows of the
  slow stages, and several rows had 10 or 11 valid rounds; another
  compiler was running on the machine. It left six rows undecided, the three
  with two values per process not among them. The table has its
  repetition.
- **GCC: "no difference" on every row of every comparison.** In none of
  them has `orient2d/mix_grid` a round more than 0.8% off 1, and its
  intervals are [0.9980, 1.0022], [0.9979, 1.0019], [0.9971, 1.0021] and
  [0.9998, 1.0037]. With the loop of the first version, which had
  seven instructions behind its call, three of GCC's five comparisons
  left `orient2d/mix_grid` undecided (1.0081 [0.9919, 1.0129], 1.0044
  [0.9939, 1.0166], 1.0061 [0.9966, 1.0114]), and so did the first
  review's comparison with a copy at a path 45 characters longer
  (1.0028 [0.9898, 1.0120], with 8 of its 12 rounds more than 0.8% off
  1, and `insphere/stage_B` 0.9991 [0.9970, 1.0118]). The same
  comparison with the loop of eight: 50 of 50 (0.9969 to 1.0028),
  `mix_grid` 0.9992 [0.9977, 1.0016] with none of its 12 rounds more
  than 0.8% off 1, and `insphere/stage_B` 1.0003 [0.9961, 1.0068] with
  four. The second review compared that program with itself and with a
  copy at a path 37 characters longer: 50 of 50 both times (0.9966 to
  1.0025, 0.9977 to 1.0026).

**The harness before against the harness now, on one library.** A is the
harness of the revision before and B the harness as it is now. The
objects of the library are the same bytes in the two programs of a
compiler (B has the library of a later revision of `main`, whose two
objects are byte for byte those of the revision before with each of the
three compilers). `tools/compare_revs.py --binary-a --binary-b`, the
standard suite, 12 rounds (load average 3.6 to 5.4):

| compiler | "no difference", of 50 | the other rows | lowest and highest ratio |
|---|--:|---|---|
| Apple clang 21 | 41 | slower: `orient2d/uniform` 4.13 → 4.24 (1.0244), `stage_A0` 1.0250, `stage_A` 1.0222; `orient3d/degenerate_53bit` 125.1 → 126.7 (1.0127 [1.0089, 1.0170]); `orient3d/stage_D` 1.0095 [1.0017, 1.0140]; `incircle/mix_grid` 1.0062 [1.0048, 1.0101]; `insphere/mix_surface` 1.0068 [1.0050, 1.0101]. Inconclusive: `orient2d/mix_surface` 1.0033 [0.9914, 1.0108], `orient3d/stage_B` 1.0050 [0.9957, 1.0132] | 0.9910 to 1.0250 |
| LLVM 22 | 46 | slower: `orient2d/uniform` 4.12 → 4.23 (1.0243), `stage_A0` 1.0241, `stage_A` 1.0247. Inconclusive: `incircle/mix_surface` 1.0008 [0.9967, 1.0112] | 0.9913 to 1.0247 |
| GCC 16 | 47 | faster: `orient2d/degenerate_53bit` 63.42 → 59.45 (0.9375), `stage_A0` 0.9790, `stage_A` 0.9782 (`uniform`: 4.33 → 4.25, 0.9802 [0.9736, 0.9833], which the rule calls "no difference" by 0.0002) | 0.9375 to 1.0059 |

The tool printed its note under each of the three (A does not place the
stack of its timed calls), and under none of the self-comparisons.

- **With the two clangs the rows of the first test of `orient2d` read a
  tenth of a cycle more**, 2.4%, which the rule calls slower; `mix_easy`
  reads 0.5% and 0.7% more. That is the eighth instruction behind the
  call of the loop ([The timed loops](#the-timed-loops)) and nothing
  else: the program of this harness built with an empty statement in its
  place has every loop and the library at the same addresses, and reads
  4.11 (below).
- **The eighth instruction moves rows of the slow stages too, by up to
  1.4% either way.** Fresh processes in turn, 16 of each: the harness of
  the revision before; the second version of pull request #129 (the
  loop of seven; stack, inputs and loops placed); this harness with an
  empty statement in place of the instruction (seven; the 20 blocks and
  the library where this harness has them, read with `nm`); and this
  harness. The medians, and for the two programs that differ in the
  instruction alone how much more the loop of eight reads (load average
  4.4 to 5.1):

  | row | Apple clang 21: the harness before | the second version | this harness with seven | this harness | eight against seven | LLVM 22: this harness with seven | this harness | eight against seven |
  |---|--:|--:|--:|--:|--:|--:|--:|--:|
  | `orient2d/uniform` | 4.11 | 4.11 | 4.11 | 4.21 | +2.5% | 4.11 | 4.22 | +2.5% |
  | `orient2d/stage_C` | 26.34 | 26.38 | 26.35 | 26.52 | +0.6% | 26.17 | 26.52 | +1.3% |
  | `orient2d/mix_grid` | 8.55 | 8.54 | 8.55 | 8.50 | -0.6% | 8.57 | 8.49 | -0.9% |
  | `orient3d/mix_grid` | 21.40 | 21.41 | 21.43 | 21.24 | -0.9% | 21.72 | 21.51 | -0.9% |
  | `orient3d/degenerate_53bit` | 125.2 | 125.3 | 125.5 | 127.3 | **+1.4%** | 125.4 | 125.2 | -0.1% |
  | `orient3d/stage_D` | 195.0 | 194.6 | 195.0 | 196.3 | +0.6% | 201.5 | 201.1 | -0.2% |
  | `incircle/mix_grid` | 20.49 | 20.47 | 20.51 | 20.64 | +0.6% | 20.36 | 20.52 | +0.8% |
  | `incircle/degenerate_lattice` | 72.87 | 72.79 | 72.90 | 72.39 | -0.7% | 73.47 | 72.72 | -1.0% |
  | `insphere/mix_surface` | 160.5 | 160.4 | 160.6 | 162.2 | **+1.0%** | 164.2 | 163.8 | -0.2% |

  So the four rows of the slow stages that the comparison calls slower
  with Apple clang are the instruction's (and not the place of the stack
  in its 64-byte line: with the stack pointer of the calls 0, 16, 32
  and 48 bytes above a multiple of 64 the medians of twelve processes
  each are 127.2 to 127.5, 196.2 to 196.8, 20.64 to 20.68 and 161.3 to
  161.6), and so is what reads lower: `orient3d/mix_grid` by
  0.9% with both clangs, and the six `incircle` rows of the integer
  stage by 0.6% to 0.9% in both comparisons (0.9910 to 0.9941). **With
  Apple clang nothing else of this harness moved these rows**: the
  second version, with everything placed and a loop of seven, reads the
  nine within 0.3% of the harness before (in the comparison of that
  version 47 of 50 rows were "no difference", with every ratio between
  0.9949 and 1.0049). With LLVM 22 the second version read
  `orient3d/mix_grid` 1% above the harness before, "slower" in the
  second review's comparison (21.49 against 21.70, 1.0096 [1.0082,
  1.0116]; 40 processes of each in turn for this section: the medians
  21.58 and 21.78). That was its loop of seven, at a fast place of both
  programs, and not the distance of
  [What is not fixed](#what-is-not-fixed): this harness reads 21.72 with
  seven and 21.51 with eight in one layout, and with eight what the
  harness before reads (21.52 against 21.52, 1.0008 [0.9957, 1.0025]).
  What a loop reads on a row of the slow stages depends, by a percent,
  on how many instructions it has behind its call, and on more of the
  loop than that; why was not looked for. The loop of eight was taken
  for what it does not do: with seven, single processes of one program
  differ by up to 2% on three rows of `orient2d`
  ([The timed loops](#the-timed-loops)).
- **GCC's rows of the first test of `orient2d` read a tenth of a cycle
  less**: `uniform`, `stage_A0` and `stage_A` 4.31 against 4.21 on a quiet
  machine, and below the rule's threshold `mix_easy` 5.63 against 5.57.
  That is the place of the old loop's closing branch, the first
  instruction of a 64-byte line
  ([The timed loops](#the-timed-loops)): the loop before, at a good
  place, read 4.23.
- **GCC's `orient2d/degenerate_53bit` reads 6% less** (63.4 against 59.4),
  and that is the loop too: it reads 58.5 to 59.6 in four of the nine
  programs of the table in [The timed loops](#the-timed-loops) and 62.6 to
  63.8 in the other five, with the stack and the inputs at one place in
  all but the first. (Before that table: the harness before reads 62.8 to
  63.6 in 63 processes with environments of 21 lengths, and the first
  version of this one 58.5 to 59.0 with the stack pointer at each of the
  256 places of the first 4 KiB and at ten more up to 16,320 bytes, and
  58.7 to 59.3 with the inputs at 12 offsets.) What in the loop makes
  four cycles in a row of 60 was not found then. The row's calls end in
  three different stages (A0 11%, Bx 9%, D 80%). It is the registers of
  the loop: the harness before had its sum in `x19` and its pointer in
  `x20`, which the functions of the library's integer stage save
  together, and this harness has them apart
  ([The registers of the summing loop](#the-registers-of-the-summing-loop)).
- **Every other row of GCC is "no difference"**, and but for `mix_easy`
  (1.1% lower) within 0.6%: `orient2d/near_degenerate` 0.6% higher
  (1.0059 [1.0017, 1.0098]), `insphere/stage_B` and `incircle/uniform`
  0.6% and 0.5% lower (12.11 against 12.04). `orient2d/stage_C` reads
  1.0005 [1.0002, 1.0024], where the first version's loop made it
  "slower" (1.0077 [1.0009, 1.0104]). The same comparison with the
  program of the second version, whose code lies 2,048 bytes further
  back, read the same (load average 2.2 to 4.5): 46 "no difference";
  `uniform` (0.9769), `stage_A0`, `stage_A` and `degenerate_53bit`
  (0.9385) faster; but for `mix_easy` every other row within 0.65%, and
  in the second review's run of it within 0.7% (`orient2d/stage_D`
  1.0069 [1.0028, 1.0089], `insphere/degenerate_53bit` 1.0066 [0.9996,
  1.0091]).
- **Linked with the library at A's place in its 4 KiB period, that
  program of GCC read two `insphere` rows 0.8% and 0.9% higher, "slower"
  by the rule**, which as linked were within 0.3% of A:
  `degenerate_53bit` 237.96 against 239.66 and `mix_surface` 191.29
  against 192.90. That was that link and not the harness. It was not
  where the stack lies: with the stack pointer at each of the four
  places of a 64-byte line, five processes each, the program linked that
  way read 239.0 to 239.9 and 191.9 to 192.4, and the program as linked
  238.0 to 238.5 and 190.5 to 191.3, which is what A reads. So one
  harness with its library 2,240 bytes further on differs from itself by
  what the rule calls slower, on two rows of the slow stages; and the
  same place in a 4 KiB period does not make two links alike. That is
  the kind of difference [Link placement](#link-placement) describes,
  and it was not explained further.

**The committed results are of this harness**: they were measured again on
7 December 2026 at `5a51fb1` ([The baseline](#the-baseline)). The files
they replace were older than both programs of the comparison above: of 27
November 2026 (`26a8eda`), before the Delaunay streams were added to the
harness and before the changes of the library since (among them the
dispatch of the integer stage, the aligned entry of `orient2d`, the
`insphere` filter on pairs, the sign-returning functions and the aligned
products). So what moved
between the old files and the new is not what that comparison alone gives.
Old file against new, and beside it the library of the old files against
the library now in this harness (`tools/compare_revs.py --binary-a
--binary-b`, the standard suite, 12 rounds, load average 2.7 to 4.1; A is
this harness linked with the library object of `26a8eda` in the place of
its own):

- **Apple clang 21: the three rows of the first test of `orient2d` read
  4.21 for 4.11**, as the comparison above says, and the two libraries
  read them alike (0.9994 to 0.9998).
- **LLVM 22's and GCC's three rows did not move**: their old files read
  4.21 and 4.22 already, in programs of that day which the comparison
  above does not describe. The two libraries read them alike here too.
- **GCC's `orient2d/degenerate_53bit` reads 6.0% less** (63.1 → 59.3), as
  above, and it is the loop: the two libraries read 0.9973 [0.9964,
  0.9981].
- **Apple clang's six `orient3d` rows of the slow stages read 2.8% to 3.9%
  less, and that is the library**: 0.961 to 0.979 in one harness, with the
  same instructions per call. It is where the library's code lies since
  the integer stage was changed; the pull request of that change (#92)
  measured them 2.6% to 3.8% faster and found every function instruction
  for instruction the same.
- **LLVM 22's `orient3d/mix_grid` reads 2.9% less** (22.14 → 21.50): 1.8%
  between the two libraries in one harness (21.88 → 21.49, 0.9818
  [0.9809, 0.9834]) and the rest the loop of eight, as above. It is the
  row of [What is not fixed](#what-is-not-fixed).
- **Every `insphere` row reads less**, by 2.1% to 22.4% with the clangs
  and by up to 24.5% with GCC (nine of its twelve rows by more than 2%):
  the first filter on pairs
  ([From arguments to result](#from-arguments-to-result)); 0.75 to 0.98
  between the two libraries in one harness.
- **Every other row of `orient2d`, `orient3d` and `incircle` is within
  2.1% of the old file** with each compiler. The largest is Apple clang's
  `incircle/degenerate_53bit`, 2.1% less: the loop of eight (0.6% to 0.9%
  on the six `incircle` rows of the integer stage, above) and 0.7% between
  the two libraries.
- **`orient3d/wide_exponents` did not move in the files and would have
  without the aligned products**: with Apple clang the library of the old
  files reads 56.6 in this harness's link and the library now 51.9
  (0.9168 [0.9161, 0.9172]), where the old file, of another link, had
  52.2 ([What the library does](#what-the-library-does)).

### What is not fixed

**Two rows of LLVM 22 follow the distance between the loop and the
library.** `orient3d/mix_grid` and `orient3d/mix_surface` read up to 2.3%
and 2.2% more at some of the 16 places of the loops than at others, with
the library where it is. A second review of pull request #129 found it:
the scans that were made for the loops had the rows of the first test and
`uniform` alone. The harness of the second version of that pull request
(the loop of seven; `tools/placement_scan.py --where harness --pads
0:4096:256 --pred orient3d`, three processes per placement, all of the
calls), by the padding, 0 to 3,840 bytes, and the same scan of the harness
as it is now, whose loops lie 768 bytes and whose library lies 512 bytes
further on:

| LLVM 22 | `orient3d/mix_grid` at the 16 places | `orient3d/mix_surface` |
|---|---|---|
| the second version: the review, first scan | 21.70, 21.72, 21.67, 21.71, 21.73, 21.90, 21.94, **22.09**, **22.13**, 21.72, 21.76, 21.81, 21.77, 21.86, 21.67, 21.68 | 80.96 to 81.64 at fifteen places, 82.64 at 2,048 |
| the review, second scan | 21.69 to 21.80 at ten places; 21.85, 21.90, 22.14, 22.17 at 1,280 to 2,048; 21.89 at 2,816; 21.95 at 3,328 | |
| the same scan made again (load average 2.5) | 21.79, 21.76, 21.78, 21.72, 21.78, 22.00, 21.89, **22.15**, **22.15**, 21.70, 21.81, 21.92, 21.82, 21.98, 21.82, 21.74 | 81.07 to 81.88 at fifteen places, 82.88 at 2,048 |
| the harness as it is now (load average 3.0 to 3.4) | 21.58, 21.49, 21.49, 21.75, 21.65, 21.77, **21.93**, **21.92**, 21.43, 21.62, 21.70, 21.58, 21.78, 21.49, 21.51, 21.50 | 81.23 to 81.84 at fourteen places, 82.79 at 1,792, 82.29 at 3,072 |

- **It is a place, not a disturbed run.** In the review, 16 fresh
  processes of each of six of those programs in turn read 21.69 to 21.81
  at padding 0, 21.84 to 22.04 at 1,280, 22.08 to 22.15 at 1,792, 22.08 to
  22.30 at 2,048, 21.61 to 21.92 at 2,304 and 21.70 to 21.90 at 3,584: the
  processes at 0 and at 2,048 do not overlap. `orient3d/uniform` reads
  11.05 to 11.08 at all six.
- **It goes with the distance between the loop and the library in a
  4 KiB period.** The review kept the harness and moved the library (24
  processes each): 21.70 as linked and with 512 or 3,072 bytes in front
  of the library, 21.79 with 1,024, 22.20 with 2,048. Counted as a
  distance, the slow places of the three experiments are one: at the two
  slowest places of each harness, and in the program with the library
  2,048 bytes further on, the entry of `shewchuk_orient3d()` lies 1,360
  or 1,616 bytes behind the start of the block of the loop, modulo 4,096
  (the addresses read with `nm`: the paddings 2,048 and 1,792 of the one
  harness, 1,792 and 1,536 of the other). **Measured:** the cycles at
  those places. **Inferred:** that the distance is what counts. Which two
  addresses they are (the library moves as a whole, and the loop only by
  its block) and what the processor does there was not looked for; nor
  whether the branching loops of `orient3d`, which read 2% more at one of
  their 16 places ([above](#what-the-harness-reads-now)), are the same
  thing.
- **The other compilers do not show it on these rows, and LLVM 22's
  other rows do not.** The twelve rows that reach the slow stages in
  [the scans above](#what-the-harness-reads-now): within 1.3% with Apple
  clang 21; within 1.2% with GCC 16 but for `insphere/stage_C`, which
  scatters from process to process, and `incircle/stage_C`, which reads
  1.5% to 3.5% more at one of the 16 places (a place of its own, found
  in these scans and described there); within 1.4% with LLVM 22 but for
  these two, `orient2d/mix_grid` (1.9%, which is how wide that row is in
  one program) and `incircle/stage_C` (2.0%, which scatters).
- **It is older than the placing of the loops.** The harness of the
  revision before, scanned the same way in the review, reads
  `orient3d/mix_grid` 21.51 to 21.90 (21.84 at 1,792, 21.90 at 2,048,
  21.84 at 3,072), and issue #106 names the row. Nothing in this harness
  removes it: a loop moves by whole blocks of 256 bytes and the library
  of the clangs by 512, and every such step is another distance.
- **What it does to a comparison** is in
  [When a before/after measurement needs a scan](#when-a-beforeafter-measurement-needs-a-scan):
  a change of the harness that makes the code in front of
  `bench/kernel.cpp` 256 bytes longer, or one that moves the library by
  512, can move these two rows by up to 2%, which is a verdict by the
  rule. (The 1% by which the second version of this harness read
  `orient3d/mix_grid` above the harness of the revision before, "slower"
  in the review's comparison, was not that: it was its loop of seven,
  at a fast place of both programs.
  [The comparison above](#what-the-harness-reads-now) has it.)
- **A harness that held the distance** (its loops and the library each
  at one place in a 4 KiB period) would take it out of a comparison of two
  harnesses, by the review's measurement with the library moved. None was
  built: which distance to hold is a choice like that of the stack's
  offset, and a caller of the library gets whatever its own link gives
  (issue #132).
- **Where the committed results stand: at the lower values.** The program
  the committed files of LLVM 22 were measured with is the link at
  padding 0 of the last scan of the table: the block of its `orient3d`
  loop starts 3,152 bytes in front of `shewchuk_orient3d()` modulo 4,096,
  not 1,360 or 1,616. A scan of that program made with the files (7
  December 2026, load average 3.9) read `mix_grid` 21.58 as linked, 21.46
  to 21.80 at thirteen other places, and 21.90 and 21.91 at 1,536 and
  1,792 bytes of padding; `mix_surface` 81.22 as linked, 81.15 to 81.81
  at fourteen other places and 82.68 at 1,792. The files have 21.50 and
  81.32. GCC's `incircle/stage_C`, which reads more at one place of its
  loop ([above](#what-the-harness-reads-now)), read 103.0 as linked in
  the same scan of GCC's program, 102.5 to 103.7 at fourteen other places
  and 104.1 at 2,560 bytes of padding; the file has 102.9.

**Rows that scatter from process to process, with the two clangs.**
`orient2d/mix_surface` reads 38.9 to 39.8 cycles in single processes of
one program (2.4%), and `orient2d/mix_grid` 8.42 to 8.60 (2.1%; 8.42 to
8.55 in 38 of 40 processes with LLVM 22). Until the second review of
pull request #129 the clangs' loop had seven instructions behind its
call, and then `mix_grid` had two values per process (8.37 to 8.50 or
8.51 to 8.65), `stage_C` two with the harness before (26.3 or 26.5) and
with LLVM 22 a third with the first two versions of this one (26.1), and
with GCC's loop of seven `stage_C`, `mix_grid` and `degenerate_lattice`
had two. **What decided that is the timed loop: how many instructions it
has behind its call**, measured for GCC, where six loops separate the
number from everything else, and for the clangs with and without their
eighth instruction ([The timed loops](#the-timed-loops)). All three
compilers have eight now. What the processor does with a loop of seven
that it does not do with one of eight was not found, and why a process
fell one way or the other was not either. What was excluded for that
second question, with the loops of seven, stays true:

- **Not the stack pointer of the timed calls**, and so not the page
  boundary the harness puts it on: with LLVM 22, 57 processes at 19 stack
  offsets had both values at 16 of the offsets; with GCC 16 and the loop
  of the first version, `stage_C` had both values at each of ten offsets
  from 64 to 16,320 bytes, six processes each.
- **Not the layout of the address space, as far as it shows.** Started
  with the randomization of the layout off (`_POSIX_SPAWN_DISABLE_ASLR`),
  the processes have their stack in one page and their code at one
  address, and the two values are still there, in other proportions
  (processes at the lower and at the higher value; load average 5 to 6):

  | row | processes of each kind | the layout randomized | the layout fixed |
  |---|--:|---|---|
  | LLVM 22, `orient2d/mix_grid` | 16 | 1 and 15 | 11 and 5 |
  | Apple clang 21, `orient2d/mix_grid` | 16 | 1 and 15 | 11 and 5 |
  | GCC 16 with the loop of the first version, `orient2d/stage_C` | 16 | 2 and 14 | 12 and 4 |
  | LLVM 22, `orient2d/mix_grid`, a library inserted that says where things lie | 32 | 5 and 27 | 28 and 4 |
  | GCC 16 with the loop of the first version, `orient2d/stage_C`, the same | 32 | 4 and 28 | 13 and 19 |

  In the 32 processes with the layout fixed the inserted library's code
  lay at one address (the program's own was not read), the argument
  vector at one of two places 8 bytes apart, with both values at each,
  and a block from the allocator at 31 or 32 different addresses, with no
  relation to the value to be seen in 32 processes.
- **One thing per process decided several rows.** With LLVM 22 and the
  layout fixed, 24 of the 32 processes read the higher `stage_C` and the
  lower `mix_grid`, 4 the reverse, 4 both lower, none both higher.
- **How often a process fell either way depended on the program.** In
  the first review of pull request #129 (LLVM 22, 12 processes each), the
  harness built without the placement of its stack and of its buffers
  read `mix_grid` 8.56 to 8.58 in 12 of 12, where the harness as it was,
  the two builds without one of the two placements, and the harness of
  the revision before had both values.

So the randomization moved how often a process fell either way, the
program did, and it was neither the address of the code nor that of the
stack that decided it. What did remains open (issue #132;
[What the library does](#what-the-library-does)). With the loop of eight
a comparison of a clang's harness with itself can still leave
`orient2d/mix_grid` or `mix_surface` undecided, because single processes
differ by 2%, and it does so less often
([The acceptance rule](#the-acceptance-rule)).

**The outliers of one row.** `orient2d/stage_A0` reads a third of a cycle
to three cycles more in single processes of the whole suite at full
scale, with every chunk of the process kept: 7.01 where it reads 4.11, in
one of ten processes of a scan of the suite with the first version of
this harness; 4.47 and 5.92 in two of 24 processes of the harness of the
revision before, in the comparison of the two paths. In 96 processes that
ran four rows of `orient2d` alone it read 4.11 or 4.12 in every one.
`orient2d/uniform` has them too, a whole cycle, in processes that ran
five or seven rows of `orient2d`: 5.01 or 5.02 where the row reads 4.11
or 4.21, in 4 of 256 processes of LLVM 22's harnesses with a placed loop
(1 of 48 between the two reviews of pull request #129, 2 of 128 in the
second review and 1 of 80 for this section; three of them with the loop
of seven and one with eight), and in none of 132 processes of the
harness of the revision before (92 in that review, 40 here); and in the
second review one process of the twelve of a comparison read `uniform`,
`stage_A0` and `stage_A` all 22% higher. Five of 268 against none of 132
is not a difference that these counts can show: five such processes all
fall into the larger group by chance in one case of seven. It is older
than this section and was not looked into; a comparison of 12 rounds
takes the median over the rounds and is not moved by it. (A disturbed
process is another matter. GCC 16's `orient2d/stage_C` read 27.80 to
28.03 in 3 of 192 processes of the second review, each of which had
kept 45 or 61 of its 64 chunks or ran in a round in which other rows
read high too, and 27.88 in 1 of 24 here, a process with four kept
chunks at 31 to 35 cycles and its median chunk at 27.56. That is no
second value of the row.)

**The branching loops of LLVM 22 at two of their 16 places** (above; issue
#132). (What in the loop moves GCC's `orient2d/degenerate_53bit` stood
here until it was found: the registers of the loop,
[The registers of the summing loop](#the-registers-of-the-summing-loop).)
**The summing loops of the sign-returning functions** were not
looked at for the number of instructions behind their call: GCC's have
three, the clangs' four. The table of
[What the two forms cost](#what-the-two-forms-cost) is of those loops as
they are.

**The register of the loop's sum, for functions that save registers.**
With the clangs a row of a function that saves the loop's registers
follows which register the summing loop keeps its sum in: by up to 6% on
a comparator's first filter (GeometricPredicates' `orient3d`: 18.3 to
19.5 cycles), in one case together with the eighth instruction of the
loop (Indirect_Predicates' `insphere`: 28.9 to 30.5), and by up to 13%
behind a filter (Indirect_Predicates' `orient2d/stage_C`: 38.2 and 43.1
with the sum in `x22` and in `x19`; the 1996 code's `orient2d/stage_B`:
34.2 and 32.6; the library's `orient3d/near_degenerate` with LLVM 22:
88.2 and 91.7). CGAL's `insphere` follows the number of instructions
behind the call whatever the registers (95.2, 92.4 and 93.4 with seven,
eight and nine). The harness leaves the registers where the compiler
puts them and checks one thing, that the sum and the pointer are not in
one pair
([The registers of the summing loop](#the-registers-of-the-summing-loop)):
no register is the right one for the rest. The rows of the library and
of the 1996 code that a first filter decides do not show any of it; they
save no register there.

**The first batch of a replayed Delaunay stream behind a new buffer** (issue
#141) **is fixed in the harness, and the committed files are of the harness
before the fix.** They were measured at `5a51fb1`, when `PlacedBuffer` did
not write to the memory it took: where the buffer was new, chunks of the
first batch of a Delaunay stream were timed with work of the system in them,
and the six rows of the replayed calls and the three of the latency table
that [Cycles per call](#cycles-per-call) marks read high and do not repeat.
[The pages of the inputs](#the-pages-of-the-inputs) says what that work is
(the system takes the "referenced" state from pages that a process has just
touched for the first time, and the next access to such a page costs about
3,300 instructions of the kernel), what the harness does about it since
(every buffer is written when it is taken, and on macOS wired) and what
checks it. The marks and the notes under the two tables stay until the files
are measured again, with the harness that has the fix; until then a marked
cell is not to be quoted. What the fix leaves: the whole triangulations take
and first write their memory inside the timed region, as a triangulation
does, and are not wired; the committed files do not show such work in them
([The pages of the inputs](#the-pages-of-the-inputs)).

**The narrowing rows of the float32 experiment** are of the same harness
before the fix: `float_filter_bench` took the arrays of a chunk as
`std::vector`s until the review of the fix
([The other timed program](#the-other-timed-program)). Read in the
committed files `bench/results/float-filter-batch-*.json`, not measured:
11 of their 184 narrowing rows retire 0.05% to 0.21% more instructions per
coordinate than the median narrowing row of their file (3.5044 with Apple
clang 21, 3.2545 with LLVM 22, 2.7553 with GCC 16), and read up to 2.6%
more cycles than the median narrowing row of their predicate; the largest
is `orient2d/delaunay2d_jittered_grid` with the columns 8,328 apart
(+0.21% instructions, +2.6% cycles, 4.4% from run to run), which
[float-filter.md](float-filter.md#10-timing) names as the row that varies
most. Four of the 552 rows of the three batch filters are 0.05% to 0.09%
above the instructions of the others. `tools/check_results.py` makes the
next measurement include those files, with the program that has the fix.

**Two things that the review of that fix measured and nobody looked
into** (the reviewer's numbers, with `main`'s harness as with this one;
issue #132). *Chunks at a step of the processor's speed are kept.* In one
hold, kept chunks of the `uniform` rows of `orient2d` and `orient3d` took
8/7, 8/6 or 8/5 of the cycles that the fastest process took on the same
chunk, with its instructions: the 1996 code's `orient3d/uniform` read
13.6, 15.5, 18.0 and 21.6 cycles per call at 80.0 instructions in each,
and a row of one process read up to 12% high (4.71 for 4.21, 15.02 for
13.66). It did not repeat as a difference between two harnesses: in the
same suite measured again, one process of three of each had it; in 36
processes of those rows in turn, none; in five comparisons of the
standard suite, 0 to 3 of 4,500 to 9,200 first-filter chunks per program.
`pmset -g therm` recorded no limit, and what it is was not found. It is
of the kind of the outliers above; the harness could drop a chunk whose
cycles are a step above its neighbours' at unchanged instructions, and
does not. *The first timed chunk of a row is a little slower*: it is the
slowest chunk of its row in 11 to 19 of 50 rows per program, where one
would be by chance, 0.25% to 0.45% above the median chunk in the median
over the rows and 0.4% to 3.1% on GCC's first-filter rows, with no more
instructions than the chunks behind it. That adds 0.004% to 0.007% to a
row in the median, and 0.08% at most.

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
How the two files of a chart are drawn, and why two: [Figures](#figures).
Cycles per call include the harness's loop: 3.0 cycles per call for
`orient2d`, `orient3d` and `incircle` and 3.5 to 3.6 for `insphere`, with
each of the three compilers (the rows `overhead/<predicate>/uniform` that
`--overhead` adds to the six files: the loop around a function that
subtracts two of its coordinates). So ratios on the cheapest workloads
understate the difference.

<!-- performance-table:begin -->
**Apple clang 21**, CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 34.2 → 4.2 (**8.1x**) | 35.0 → 5.5 (**6.4x**) | 56.1 → 39.0 (**1.4x**) | 220 → 76.0 (**2.9x**) |
| `orient3d` | 13.6 → 11.0 (**1.2x**) | 26.6 → 14.1 (**1.9x**) | 379 → 80.8 (**4.7x**) | 3,398 → 196 (**17.3x**) |
| `incircle` | 15.3 → 11.8 (**1.3x**) | 55.3 → 14.4 (**3.9x**) | 1,179 → 70.4 (**16.7x**) | 15,438 → 201 (**76.9x**) |
| `insphere` | 40.8 → 24.5 (**1.7x**) | 204 → 29.8 (**6.9x**) | 4,738 → 162 (**29.3x**) | 31,798 → 616 (**51.6x**) |

**GCC 16**, CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 44.1 → 4.2 (**10.5x**) | 45.0 → 5.6 (**8.1x**) | 58.2 → 38.9 (**1.5x**) | 225 → 113 (**2.0x**) |
| `orient3d` | 39.9 → 11.0 (**3.6x**) | 52.1 → 14.7 (**3.6x**) | 372 → 99.7 (**3.7x**) | 3,423 → 238 (**14.4x**) |
| `incircle` | 39.7 → 12.0 (**3.3x**) | 78.8 → 15.1 (**5.2x**) | 1,145 → 86.3 (**13.3x**) | 15,829 → 258 (**61.3x**) |
| `insphere` | 70.4 → 24.8 (**2.8x**) | 234 → 31.1 (**7.5x**) | 4,814 → 192 (**25.1x**) | 32,472 → 715 (**45.4x**) |
<!-- performance-table:end -->

Each number is the median of 10 fresh processes; `cycles_cv_percent` in the
files is the run-to-run variation of the same binary, the harness's noise
floor, and the `context` of each file records the load average during the
run. `bench_suite.py` refuses to write a file if, for some benchmark, fewer
than 6 of the 10 runs were valid, and on macOS for arm64 it does not
measure a program whose timed loops `tools/check_loop_placement.py`
refuses; what it read of the loops goes into the `context` of the file
it writes
([The registers of the summing loop](#the-registers-of-the-summing-loop);
the committed files are from before it did).
Regenerate the files on a quiet machine
whenever the harness, the generators, the compilers or the machine change;
every earlier number is then retired.

The committed files were measured on 7 December 2026 from an unmodified
checkout of one commit of `main`, `5a51fb1`, which every file of
`bench/results` that was timed on this machine names (`tools/bench_table.py`
prints it), with the harness whose loops, stack and inputs have their place
([The harness's own placement](#the-harnesss-own-placement)). The test
`bench.results_one_revision` holds that for every timed file, those of the
hosted runs included: `tools/check_results.py` fails if one of them is of
another revision or of a modified checkout, or if this paragraph names
another commit. The load
average was 4 to 7: the machine was shared. In the six files all 10 runs of
every benchmark were valid. Their run-to-run variation of cycles per call
is 0.2% to 0.3% in the median over the 50 benchmarks of a file; its maximum
is 1.5% for the 1996 code (`orient2d/degenerate_lattice` with LLVM 22) and
0.8% for the library, and no median is more than 1.5% above the fastest of
its ten runs. On a busier machine expect more discarded chunks and a wider
spread; `bench_suite.py` prints both.

## x86-64

There is no x86-64 machine behind this project. Its x86-64 numbers come from
GitHub-hosted runners, measured by `.github/workflows/bench.yml` (started by
hand; it gates nothing). A hosted runner is no benchmark machine: a virtual
machine with four virtual CPUs on a shared host, whose processor is whatever
the job happens to get. What can be trusted there has to be earned by the
method, so this section gives the method, the numbers, and how far each kind
of number goes. Every number of the section stands between the markers of
its part "Results", where `tools/hosted_table.py` writes it from the result
files; the text around them names none, so that it cannot fall behind them.

### Method

- **Ratios within a round, not times.** A job builds the harness with one
  compiler twice, for the baseline target (`-march=x86-64`, which is also
  both compilers' default) and for `-march=x86-64-v3`, the two targets CI
  tests. `tools/bench_rounds.py` then runs
  four sides, the 1996 code and the library of each build, once per round:
  each in a fresh process, on identical inputs, pinned to one CPU, in an
  order that rotates from round to round, for 20 rounds. Per benchmark and
  round it keeps the time per call of every side
  over the chunks kept in all of them. The result of a job is the median
  over its rounds of the ratio of two sides, with the distribution-free 95%
  interval of that median (two order statistics; no assumption about the
  distribution, no random numbers). Whatever the machine does to all sides
  alike (a slow host, a busy neighbour, the clock frequency of the hour)
  cancels in the ratio.
- **No chunk is discarded here, so disturbed chunks are counted, and
  shown.** Rule 4 of the protocol keeps only undisturbed chunks, but on
  Linux the harness can tell nothing but a move to another CPU, and the
  workflow pins every process to one: on these runners the harness keeps
  every chunk. That all chunks were kept therefore says nothing about how
  quiet a runner was. `tools/bench_rounds.py` applies a test of its own,
  which the rounds make possible: chunk number i holds the same inputs in
  every round, so a chunk that took much longer than that chunk does in the
  median round, both taken relative to the median chunk of their pass, was
  disturbed (the threshold is in the bullet "Disturbed chunks" below; a
  process that is slower as a whole and a chunk with more expensive inputs
  are not). The test changes no number of this section: every one of them
  includes every chunk. Its result stands next to them: how many chunks
  were disturbed, what each ratio is without them, and a mark at every cell
  that depends on them. It is a check and not a better estimate. A
  disturbance of a given length is a larger part of a short chunk than of a
  long one, so leaving disturbed chunks out tends to remove more from the
  faster side, and in the median it does raise the ratio a little (the
  bullet gives the size). And what the test finds is not always the
  neighbours: on two processors it is a pattern of the measured code itself
  (see "Rows to read with care").
- **One job is one runner.** What a job finds holds for the machine it got.
  The workflow was therefore run several times, and a cell of the tables
  below is the median of the jobs' results with the smallest and the
  largest next to it.
- **Cycles where the runner has them.** The Linux harness counts user-mode
  cycles with `perf_event_open`. The runner image forbids that
  (`kernel.perf_event_paranoid` is 4, "Permission denied"), so the workflow
  lowers the setting to 1. What happens then depends on the host. The
  x86-64 runners on Azure (Hyper-V; every AMD EPYC, and the Xeon Platinum
  8370C that a job of an earlier measurement got) have no
  performance-monitoring unit: the call fails with "No such file or
  directory", and the harness measures wall-clock nanoseconds (clock
  source `tsc`, 20 ns per reading) and says so in every output. The
  x86-64 runners on AWS (KVM; the Xeon 6975P-C) and the arm64 runners
  (Azure; Neoverse-N2, and one job on a Neoverse-V3) have one, and those
  runs are measured in cycles: the only numbers of the Linux counter path. A ratio is taken in
  cycles where the run has them and in nanoseconds elsewhere; where a run
  has both, the two ratios are compared below.
- **Everything is recorded.** The result file of a job carries the
  processor (model, family, stepping, microcode revision, which Hyper-V
  hides as `0xffffffff`), the kernel, the runner image, the compiler and its
  flags, the revision, the counter backend and the per-call value of every
  side in every round, with and without the disturbed chunks. The complete
  output of every process, with its per-chunk counts, is in the workflow's
  artifact (`raw/`).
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
x86-64 disagrees with the files, and also if the text of this section
outside the markers names a percentage or a ratio. `tools/hosted_table.py
--all` prints every workload of every run with its interval.

<!-- hosted-table:begin -->
| run | job | processor | kernel | runner image | compiler | revision | measured | rounds |
|---|---|---|---|---|---|---|---|--:|
| 47715078435 | x86-64 gcc | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47715088595 | x86-64 gcc | Intel Xeon 6975P-C | 7.0.0-1018-aws | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47715098046 | x86-64 gcc | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47716484302 | x86-64 gcc | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47716493161 | x86-64 gcc | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47717377128 | x86-64 gcc | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47717387627 | x86-64 gcc | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47715078435 | x86-64 clang | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47715088595 | x86-64 clang | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47715098046 | x86-64 clang | Intel Xeon 6975P-C | 7.0.0-1018-aws | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47716484302 | x86-64 clang | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47716493161 | x86-64 clang | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47717377128 | x86-64 clang | AMD EPYC 9V74 80-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47717387627 | x86-64 clang | AMD EPYC 9V45 96-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47715078435 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47715088595 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47715098046 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47716484302 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47716493161 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47717377128 | arm64 gcc | Neoverse-V3 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47717387627 | arm64 gcc | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47715078435 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47715088595 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47715098046 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47716484302 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47716493161 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47717377128 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47717387627 | arm64 clang | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |
| 47715107355 | x86-64 gcc, self-check | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | GCC 15.2.0 | 5a51fb1 | wall-clock time | 20 |
| 47715107355 | x86-64 clang, self-check | AMD EPYC 7763 64-Core | 7.0.0-1020-azure | ubuntu26 20261129.15.1 | clang 21.1.8 | 5a51fb1 | wall-clock time | 20 |
| 47715107355 | arm64 gcc, self-check | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | GCC 15.2.0 | 5a51fb1 | CPU cycles | 20 |
| 47715107355 | arm64 clang, self-check | Neoverse-N2 | 7.0.0-1020-azure | ubuntu26-arm64 20261129.201.1 | clang 21.1.8 | 5a51fb1 | CPU cycles | 20 |

#### x86-64

**x86-64, GCC 15** (7 runners: 2 on AMD EPYC 7763 64-Core, 2 on AMD EPYC 9V45 96-Core, 2 on AMD EPYC 9V74 80-Core, 1 on Intel Xeon 6975P-C): time per call of the 1996 code over that of this library, as **median** (smallest–largest) over the runners.

| | target | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|---|--:|--:|--:|--:|
| `orient2d` | `x86-64` | **6.1x** (5.3–7.4)° | **5.1x** (4.7–6.2) | **1.43x** (1.36–1.46) | **1.41x** (1.25–1.41) |
|  | `x86-64-v3` | **6.4x** (5.4–8.5)° | **5.4x** (5.0–6.9)° | **1.45x** (1.38–1.50)° | **1.48x** (1.39–1.51) |
| `orient3d` | `x86-64` | **3.1x** (2.6–3.5)‡ | **3.2x** (2.9–3.6) | **3.5x** (3.1–3.5) | **9.7x** (8.5–10.3) |
|  | `x86-64-v3` | **2.9x** (2.6–3.4)°‡ | **3.0x** (2.9–3.4)° | **3.5x** (3.2–3.6)° | **9.9x** (8.9–10.0) |
| `incircle` | `x86-64` | **2.3x** (2.1–2.8)° | **3.9x** (3.4–4.5) | **10.9x** (9.6–11.6)° | **44.7x** (35.9–51.4) |
|  | `x86-64-v3` | **2.3x** (2.1–2.8)° | **3.9x** (3.6–4.7)° | **10.4x** (9.2–11.3) | **42.9x** (32.5–51.4)° |
| `insphere` | `x86-64` | **3.0x** (2.1–3.5)° | **7.4x** (5.2–8.4)° | **22.9x** (18.6–24.5) | **24.9x** (22.5–30.2) |
|  | `x86-64-v3` | **2.5x** (2.2–3.1) | **7.1x** (5.5–8.5) | **22.1x** (18.7–24.2) | **21.7x** (19.9–29.1) |

**x86-64, clang 21** (7 runners: 3 on AMD EPYC 9V45 96-Core, 2 on AMD EPYC 9V74 80-Core, 1 on AMD EPYC 7763 64-Core, 1 on Intel Xeon 6975P-C): time per call of the 1996 code over that of this library, as **median** (smallest–largest) over the runners.

| | target | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|---|--:|--:|--:|--:|
| `orient2d` | `x86-64` | **7.3x** (5.2–8.8)°‡ | **6.1x** (5.1–7.6)°‡ | **1.48x** (1.38–1.50) | **2.0x** (1.79–2.2) |
|  | `x86-64-v3` | **7.4x** (5.3–10.0)°‡ | **6.0x** (5.2–7.8)° | **1.46x** (1.35–1.47) | **1.30x** (1.23–1.36) |
| `orient3d` | `x86-64` | **3.1x** (2.3–4.0) | **3.3x** (2.3–4.0)° | **3.7x** (3.3–4.0) | **15.1x** (12.5–15.6) |
|  | `x86-64-v3` | **2.9x** (2.2–3.8) | **3.2x** (2.5–3.7) | **3.5x** (3.3–3.8) | **15.1x** (13.4–15.3) |
| `incircle` | `x86-64` | **2.4x** (1.58–3.3)°‡ | **4.1x** (3.4–5.2) | **13.4x** (11.5–14.3) | **60.7x** (50.7–70.6) |
|  | `x86-64-v3` | **1.73x** (1.54–2.3)° | **3.1x** (2.7–3.9) | **12.1x** (10.9–13.3) | **57.8x** (53.8–68.3) |
| `insphere` | `x86-64` | **2.8x** (1.94–3.4)‡ | **7.3x** (5.5–8.5) | **24.1x** (22.1–27.4) | **34.9x** (32.0–37.5) |
|  | `x86-64-v3` | **2.2x** (1.92–2.7) | **6.6x** (5.3–7.9) | **20.4x** (19.2–22.6) | **33.1x** (32.2–35.9) |

**x86-64, GCC 15, Intel Xeon 6975P-C** (1 runner), CPU cycles per call, 1996 code → this library, built for `x86-64`:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 48.0 → 9.0 (**5.3x**) | 49.4 → 10.0 (**5.0x**) | 71.3 → 52.5 (**1.36x**) | 302 → 241 (**1.25x**) |
| `orient3d` | 59.6 → 23.2 (**2.6x**)‡ | 73.7 → 25.7 (**2.9x**) | 473 → 151 (**3.1x**) | 4,811 → 478 (**10.1x**) |
| `incircle` | 56.3 → 27.4 (**2.1x**) | 99.3 → 29.2 (**3.4x**) | 1,388 → 145 (**9.6x**) | 20,118 → 514 (**39.1x**) |
| `insphere` | 103 → 49.0 (**2.1x**) | 305 → 58.5 (**5.2x**) | 6,098 → 327 (**18.6x**) | 42,396 → 1,407 (**30.2x**) |

**x86-64, clang 21, Intel Xeon 6975P-C** (1 runner), CPU cycles per call, 1996 code → this library, built for `x86-64`:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 49.2 → 9.4 (**5.2x**) | 50.4 → 10.0 (**5.1x**) | 65.8 → 47.8 (**1.38x**) | 289 → 152 (**1.90x**) |
| `orient3d` | 55.0 → 23.7 (**2.3x**) | 71.0 → 30.8 (**2.3x**)° | 493 → 133 (**3.7x**) | 4,676 → 310 (**15.1x**) |
| `incircle` | 54.3 → 34.5 (**1.58x**)°‡ | 100 → 29.5 (**3.4x**) | 1,406 → 123 (**11.5x**) | 19,424 → 384 (**50.7x**) |
| `insphere` | 102 → 52.8 (**1.94x**)‡ | 305 → 55.3 (**5.5x**) | 6,007 → 257 (**23.3x**) | 40,319 → 1,261 (**32.0x**) |

° on at least one runner the 95% interval of this ratio within the run is wider than ±2%: the value differs from process to process. ‡ on at least one runner this ratio changes by more than 3% when the disturbed chunks are left out (the bullet "Disturbed chunks" lists the runs and both values for the ratio of the 1996 code to the library).

**x86-64, all workloads** (200 rows: every workload, compiler and target).
The library is faster than the 1996 code in every row on every runner; the smallest ratio of any run is 1.09x (`orient2d` `degenerate_53bit`, clang 21, `x86-64-v3`).

- Within one run, the 95% interval of a ratio is ± median 0.4%, nine in ten below 1.9%, largest 9.6% (`orient2d` `uniform`, clang 21, `x86-64`). It is wider than ±2% in 127 of the 1,400 rows of single runs, most often on `orient2d` `stage_A` (16 of 28), `orient2d` `stage_A0` (16 of 28), `orient2d` `mix_easy` (11 of 28), `orient2d` `uniform` (8 of 28).
- On the runners with a cycle counter, the ratio of wall-clock times of the same rounds differs from the ratio of cycles by median 0.4%, nine in ten below 1.2%, largest 2.9% (`orient2d` `uniform`, clang 21, `x86-64-v3`).
- A ratio, between runners with the same processor model (largest over smallest, minus one): median 0.3%, nine in ten below 1.2%, largest 15% (`incircle` `wide_exponents`, GCC 15, `x86-64`). More than 3% apart: 10 of the 500 rows that two or more such runners measured. The 95% intervals of two such runners do not overlap in 12 of 700 cases: the interval of a run says how well that run resolved its own runner, not how far another runner is.
- A ratio, between all runners of a compiler (4 processor models): median 26%, nine in ten below 53%, largest 119% (`orient2d` `stage_A`, clang 21, `x86-64-v3`).
- Nanoseconds per call, between runners with the same processor model (largest over smallest, minus one): median 0.2%, nine in ten below 15%, largest 24% (library, `insphere` `stage_D`, GCC 15, `x86-64`).
- Nanoseconds per call, between all runners of a compiler: median 63%, nine in ten below 93%, largest 126% (library, `orient2d` `stage_A`, clang 21, `x86-64-v3`).
- Disturbed chunks. The harness discarded 0 of the 3,584,000 chunks of these runs: on Linux it can only tell that a process was moved to another CPU, and the workflow pins every process to one. Compared across the rounds of a run (a chunk is disturbed if it took more than 1.10 times what the same chunk takes in the median round, relative to the median chunk of its pass), 1.7% of the chunks were disturbed (1.0% to 2.4% per run); 245 of the 56,000 passes have chunks shorter than 10 microseconds and were not judged. Every number of this section includes the disturbed chunks. Without them a ratio differs by median 0.4%, nine in ten below 1.0%, largest 16% (`incircle` `uniform`, clang 21, `x86-64`, run 47715098046 (Intel Xeon 6975P-C)); the median of the signed change is +0.4%. It differs by more than 3% in 13 of the 1,400 rows of single runs:
  - `incircle` `uniform`, clang 21, `x86-64`, run 47715098046 (Intel Xeon 6975P-C): 1.58x, without the disturbed chunks 1.82x
  - `insphere` `uniform`, clang 21, `x86-64`, run 47715098046 (Intel Xeon 6975P-C): 1.94x, without the disturbed chunks 2.12x
  - `orient2d` `stage_A0`, clang 21, `x86-64`, run 47715098046 (Intel Xeon 6975P-C): 2.52x, without the disturbed chunks 2.75x
  - `orient2d` `stage_A`, GCC 15, `x86-64-v3`, run 47715088595 (Intel Xeon 6975P-C): 4.58x, without the disturbed chunks 4.88x
  - `orient2d` `stage_A0`, GCC 15, `x86-64-v3`, run 47715088595 (Intel Xeon 6975P-C): 2.76x, without the disturbed chunks 2.93x
  - `orient3d` `uniform`, GCC 15, `x86-64`, run 47715088595 (Intel Xeon 6975P-C): 2.57x, without the disturbed chunks 2.44x
  - `orient3d` `uniform`, GCC 15, `x86-64-v3`, run 47715088595 (Intel Xeon 6975P-C): 2.56x, without the disturbed chunks 2.45x
  - `orient2d` `stage_A0`, clang 21, `x86-64-v3`, run 47715088595 (AMD EPYC 9V45 96-Core): 4.65x, without the disturbed chunks 4.83x
  - `orient2d` `uniform`, clang 21, `x86-64-v3`, run 47715088595 (AMD EPYC 9V45 96-Core): 9.60x, without the disturbed chunks 9.97x
  - `orient2d` `stage_A`, clang 21, `x86-64-v3`, run 47717387627 (AMD EPYC 9V45 96-Core): 8.08x, without the disturbed chunks 8.39x
  - `orient2d` `uniform`, clang 21, `x86-64`, run 47715088595 (AMD EPYC 9V45 96-Core): 8.33x, without the disturbed chunks 8.64x
  - `orient2d` `mix_easy`, clang 21, `x86-64`, run 47716493161 (AMD EPYC 7763 64-Core): 5.75x, without the disturbed chunks 5.93x
  - `orient2d` `stage_A`, clang 21, `x86-64-v3`, run 47715088595 (AMD EPYC 9V45 96-Core): 8.17x, without the disturbed chunks 8.42x
- Self-check (run 47715107355: clang 21 on AMD EPYC 7763 64-Core; GCC 15 on AMD EPYC 7763 64-Core): every binary measured against itself as two sides. Of 200 ratios that should be 1, the distance from 1 is median 0.1%, nine in ten below 0.6%, largest 1.7% (library, `orient2d` `uniform`, GCC 15, AMD EPYC 7763 64-Core). The 95% interval of 5 of them does not contain 1. Such an interval contains the true value in 95.9% of the cases with 20 rounds, so about 8 of 200 independent ones would miss it; these are not independent (the workloads of a job share its processes), so the count neither confirms the intervals nor shows them too narrow.

**GCC 15**: time per call of this library built for `x86-64` over its time built for `x86-64-v3` (above 1: the `x86-64-v3` build is faster), median (smallest–largest) over the runners. Over all 50 workloads the library ranges from 0.89x (`insphere` `stage_D`) to 1.11x (`orient2d` `near_degenerate`), the 1996 code from 0.97x (`orient2d` `stage_D`) to 1.20x (`insphere` `uniform`).

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 1.05x (1.02–1.16)° | 1.06x (1.03–1.13)° | 1.06x (1.02–1.07)° | 1.04x (1.03–1.07) |
| `orient3d` | 1.05x (1.01–1.07) | 1.04x (1.01–1.05)° | 1.02x (1.00–1.08)° | 1.03x (0.98–1.06) |
| `incircle` | 1.08x (1.06–1.11)° | 1.06x (1.04–1.09)° | 0.98x (0.97–1.00) | 0.99x (0.94–1.01)° |
| `insphere` | 1.04x (1.04–1.10) | 1.04x (1.03–1.09)° | 1.02x (0.99–1.04)° | 0.89x (0.83–1.06)° |

- The library, every workload on every runner (350 values): median 1.04x, 67% of them between 1.00x and 1.10x, smallest 0.83x (`insphere` `stage_D`, run 47715078435, AMD EPYC 7763 64-Core), largest 1.24x (`orient2d` `stage_Bx`, run 47716493161, AMD EPYC 7763 64-Core).
- Workloads on which the library's `x86-64-v3` build is slower by 10% or more in the median over the runners: `insphere` `stage_D` 0.89x (0.83–1.06).
- Faster by 10% or more: `orient2d` `near_degenerate` 1.11x (1.04–1.13), `orient2d` `stage_C` 1.10x (1.04–1.15), `orient2d` `stage_B` 1.10x (1.05–1.16).

**clang 21**: time per call of this library built for `x86-64` over its time built for `x86-64-v3` (above 1: the `x86-64-v3` build is faster), median (smallest–largest) over the runners. Over all 50 workloads the library ranges from 0.67x (`orient2d` `degenerate_53bit`) to 1.07x (`orient3d` `mix_easy`), the 1996 code from 1.00x (`orient2d` `stage_A0`) to 1.32x (`insphere` `uniform`).

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 1.07x (1.01–1.17)° | 1.05x (1.00–1.06)° | 1.03x (0.98–1.04) | 0.69x (0.65–0.76) |
| `orient3d` | 1.05x (0.97–1.06) | 1.07x (1.01–1.15)° | 1.00x (0.97–1.10) | 1.02x (1.00–1.10) |
| `incircle` | 0.80x (0.73–1.14)°‡ | 0.82x (0.77–0.93) | 0.96x (0.95–1.02) | 1.01x (1.00–1.12) |
| `insphere` | 1.06x (1.05–1.15)°‡ | 1.03x (1.02–1.04) | 0.89x (0.84–0.91) | 1.00x (0.97–1.01) |

- The library, every workload on every runner (350 values): median 1.00x, 42% of them between 1.00x and 1.10x, smallest 0.64x (`orient2d` `degenerate_53bit`, run 47715098046, Intel Xeon 6975P-C), largest 1.19x (`orient3d` `stage_Bx`, run 47715078435, AMD EPYC 9V74 80-Core).
- Workloads on which the library's `x86-64-v3` build is slower by 10% or more in the median over the runners: `orient2d` `degenerate_53bit` 0.67x (0.64–0.79), `orient2d` `stage_D` 0.69x (0.65–0.76), `incircle` `uniform` 0.80x (0.73–1.14), `incircle` `mix_easy` 0.82x (0.77–0.93), `insphere` `stage_Bx` 0.86x (0.81–0.89), `insphere` `degenerate_lattice` 0.86x (0.81–0.89), `incircle` `mix_grid` 0.86x (0.85–0.95), `insphere` `degenerate_53bit` 0.87x (0.81–0.89), `insphere` `stage_C` 0.87x (0.81–0.89), `insphere` `near_degenerate` 0.87x (0.81–0.89), `insphere` `stage_B` 0.87x (0.81–0.89), `insphere` `mix_surface` 0.89x (0.84–0.91).
- Faster by 10% or more: none.

#### arm64

**arm64, GCC 15, Neoverse-N2** (6 runners), CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 35.3 → 9.1 (**3.9x**) | 36.7 → 10.6 (**3.5x**) | 63.5 → 47.1 (**1.35x**) | 315 → 198 (**1.59x**) |
| `orient3d` | 50.5 → 25.3 (**2.0x**) | 64.2 → 29.2 (**2.2x**) | 427 → 143 (**3.0x**) | 3,565 → 385 (**9.3x**) |
| `incircle` | 49.4 → 27.4 (**1.80x**) | 87.7 → 30.6 (**2.9x**) | 1,153 → 122 (**9.4x**) | 15,170 → 435 (**34.9x**) |
| `insphere` | 116 → 59.4 (**1.96x**) | 281 → 68.0 (**4.1x**) | 4,899 → 303 (**16.2x**) | 32,624 → 1,291 (**25.3x**) |

**arm64, GCC 15, Neoverse-V3** (1 runner), CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 36.8 → 8.1 (**4.5x**) | 38.1 → 9.4 (**4.0x**) | 61.4 → 44.6 (**1.38x**) | 290 → 169 (**1.71x**) |
| `orient3d` | 52.7 → 27.8 (**1.89x**) | 64.3 → 29.4 (**2.2x**) | 411 → 133 (**3.1x**) | 3,313 → 303 (**10.9x**) |
| `incircle` | 50.9 → 26.6 (**1.91x**) | 87.6 → 29.4 (**3.0x**) | 1,108 → 112 (**9.9x**) | 14,075 → 339 (**41.5x**) |
| `insphere` | 115 → 57.1 (**2.0x**) | 272 → 61.0 (**4.5x**) | 4,670 → 234 (**20.0x**) | 30,305 → 867 (**35.0x**) |

**arm64, clang 21, Neoverse-N2** (7 runners), CPU cycles per call, 1996 code → this library:

| | random points | 2% near-degenerate | 60% near-degenerate | hardest cases |
|---|--:|--:|--:|--:|
| `orient2d` | 29.0 → 8.8 (**3.3x**) | 30.3 → 10.4 (**2.9x**) | 59.6 → 47.4 (**1.26x**) | 332 → 175 (**1.90x**) |
| `orient3d` | 32.6 → 25.7 (**1.27x**) | 46.1 → 30.7 (**1.50x**) | 424 → 169 (**2.5x**) | 3,593 → 413 (**8.7x**) |
| `incircle` | 35.8 → 26.9 (**1.33x**) | 74.5 → 29.9 (**2.5x**) | 1,169 → 111 (**10.6x**) | 15,125 → 414 (**36.5x**) |
| `insphere` | 109 → 55.7 (**1.96x**) | 273 → 63.6 (**4.3x**) | 4,869 → 300 (**16.2x**) | 32,361 → 1,228 (**26.4x**) |

**arm64, all workloads** (100 rows: every workload, compiler and target).
The library is faster than the 1996 code in every row on every runner; the smallest ratio of any run is 1.12x (`orient2d` `stage_B`, clang 21, `arm64`).

- Within one run, the 95% interval of a ratio is ± median 0.1%, nine in ten below 0.2%, largest 1.0% (`orient3d` `uniform`, GCC 15, `arm64`).
- On the runners with a cycle counter, the ratio of wall-clock times of the same rounds differs from the ratio of cycles by median 0.2%, nine in ten below 0.6%, largest 2.1% (`orient2d` `uniform`, GCC 15, `arm64`).
- A ratio, between runners with the same processor model (largest over smallest, minus one): median 0.1%, nine in ten below 0.7%, largest 1.2% (`orient2d` `mix_easy`, GCC 15, `arm64`). More than 3% apart: 0 of the 100 rows that two or more such runners measured. The 95% intervals of two such runners do not overlap in 183 of 1,800 cases: the interval of a run says how well that run resolved its own runner, not how far another runner is.
- A ratio, between all runners of a compiler (2 processor models): median 1.0%, nine in ten below 19%, largest 38% (`insphere` `stage_D`, GCC 15, `arm64`).
- Cycles per call, between runners with the same processor model (largest over smallest, minus one): median 0.1%, nine in ten below 0.3%, largest 1.2% (library, `orient2d` `mix_easy`, GCC 15, `arm64`).
- Nanoseconds per call, between runners with the same processor model (largest over smallest, minus one): median 0.4%, nine in ten below 0.8%, largest 2.4% (library, `orient2d` `stage_A0`, clang 21, `arm64`).
- Nanoseconds per call, between all runners of a compiler: median 0.9%, nine in ten below 9.7%, largest 41% (library, `insphere` `stage_D`, GCC 15, `arm64`).
- Disturbed chunks. The harness discarded 0 of the 1,792,000 chunks of these runs: on Linux it can only tell that a process was moved to another CPU, and the workflow pins every process to one. Compared across the rounds of a run (a chunk is disturbed if it took more than 1.10 times what the same chunk takes in the median round, relative to the median chunk of its pass), 0.01% of the chunks were disturbed (0.00% to 0.02% per run); 0 of the 28,000 passes have chunks shorter than 10 microseconds and were not judged. Every number of this section includes the disturbed chunks. Without them a ratio differs by median 0.0%, nine in ten below 0.0%, largest 0.0% (`orient2d` `stage_A`, clang 21, `arm64`, run 47716493161 (Neoverse-N2)); the median of the signed change is +0.0%. It differs by more than 3% in 0 of the 700 rows of single runs.
- Self-check (run 47715107355: clang 21 on Neoverse-N2; GCC 15 on Neoverse-N2): every binary measured against itself as two sides. Of 200 ratios that should be 1, the distance from 1 is median 0.0%, nine in ten below 0.1%, largest 0.3% (library, `orient2d` `mix_easy`, GCC 15, Neoverse-N2). The 95% interval of 9 of them does not contain 1. Such an interval contains the true value in 95.9% of the cases with 20 rounds, so about 8 of 200 independent ones would miss it; these are not independent (the workloads of a job share its processes), so the count neither confirms the intervals nor shows them too narrow.
<!-- hosted-table:end -->

### What can be quoted

The bullets named here are those of the generated part above.

- **That the library is faster than the 1996 code on x86-64, and roughly by
  how much: yes.** Every cell is a ratio measured inside single runners,
  the self-check finds nothing where there is nothing, and no row of any
  run has the library slower. Quote a cell with its range, or as "about"
  its median.
- **A ratio to two digits: no, not even for a named processor.** Between
  processor models a ratio moves by tens of percent (bullet "A ratio,
  between all runners of a compiler"). Two runners with the same model
  usually agree far more closely, but not always: in a few rows they differ
  by much more than their intervals allow (bullet "A ratio, between runners
  with the same processor model"). In the committed runs four of those
  rows, the worst of all among them, are of GCC's baseline build on its two
  runners with an EPYC 9V45: rows behind the first filters (`incircle`,
  `insphere` and `orient3d` on `wide_exponents`, and `insphere` `stage_D`),
  on which one of the two machines took longer for the 1996 code and, on
  `stage_D`, much longer for the library as well; the worst is `incircle`
  `wide_exponents`. On single rows of other pairs it is the library's time
  alone that differs (`orient3d` `wide_exponents` of GCC's baseline build
  on the EPYC 9V74, `insphere` `stage_D` of its `x86-64-v3` build on the
  EPYC 7763), and all the others are rows of the first test of `orient2d`
  with clang on its runners with an EPYC 9V45, as many as GCC's four,
  whose intervals are wide anyway. Such a difference holds
  from process to process within each of the two runs, so it belongs to
  the virtual machine and not to chance. Nothing that the jobs record
  tells the two machines with the EPYC 9V45 apart: kernel, runner image,
  compiler, flags, processor features and cache sizes are the same (their
  two descriptions differ in the clock frequency of the moment and in
  nothing else), and the ratios of the other workloads agree. The cause
  was not found. (The runs of the first measurement of this section, of 1
  December 2026, had the same on other rows: there the worst was the
  library's `insphere` `stage_D` built by GCC, on two runners with one
  processor.) A ratio from one runner is therefore a statement about that
  runner.
- **Cycles per call on x86-64: for the Xeon 6975P-C only, and on one
  runner per compiler.** Its tables say on how many runners they rest, and
  some of their cells are marked for disturbed chunks. (The first
  measurement of this section also had one runner per compiler on that
  processor. Its cycles of the 1996 code, which is the same file, agree
  closely with these on every cell of the two tables, which is all the
  confirmation there is; its files are in the history of the repository.)
  On arm64 the runners agree with each other (bullet "Cycles per call"), so
  the Neoverse-N2 tables can be quoted as they stand; the Neoverse-V3 table
  rests on the one job that got that processor.
- **Nanoseconds per call: not as a property of x86-64.** The same binary on
  the same workload takes very different times on different runners
  (bullets "Nanoseconds per call"), in single rows also on two runners with
  the same processor model.
- **GCC against clang: only through their ratios.** The two compilers'
  jobs are different runners, mostly with different processors.
- **Small differences: no.** The acceptance rule of this page still needs
  cycles on a machine under control. Hosted runners are good for the
  picture, not for deciding whether a change of a few percent is real. The
  interval of a run says how well that run resolved its own runner: two
  runners with the same processor model differ by more than their
  intervals in a part of the rows on x86-64 and in a larger part on arm64,
  where the intervals are narrowest (the bullet "A ratio, between runners
  with the same processor model" counts both). And what is done with
  disturbed chunks alone moves a ratio by a fraction of a percent, in
  single rows by much more.
- **Rows to read with care.** The cells with a mark.
  - Marked for a wide interval: the ratio differs from process to process.
    The bullet "Within one run" says how often and names the rows where
    it is most frequent: those that cost a few nanoseconds, `orient2d` on
    random points (alone or with a few near-degenerate ones among them)
    and its stages A0 and A, as on the Apple M4. There the library's time
    takes one of two or three values per process, and a median over the
    processes can lie between values that no process produced. Elsewhere
    it is single runs of single rows.
  - Marked for disturbed chunks: the bullet "Disturbed chunks" lists every
    such row of the tables of the 1996 code against the library, with both
    values. All of them are rows that a first test or a first filter
    decides, alone or for nearly every call. About half are on the Xeon
    6975P-C, which one job per
    compiler happened to get (the first table), and there the disturbed
    chunks are a pattern, not accidents: with clang the ratios without
    them are higher, with GCC higher on the rows of `orient2d` and lower
    on `orient3d` `uniform`. (Looked at chunk by chunk in the run of the
    first measurement of this section that got that processor: in cycles,
    a considerable share of the chunks of first-filter rows cost much more
    than the others, at different chunks in every process, with clang
    mostly the library's and with GCC also the 1996 code's. The present
    runs mark the same kind of row and were not taken apart again.) The
    others are rows of the first test of `orient2d` with clang on two AMD
    processors, the rows that cost a few nanoseconds. Whether such chunks
    are disturbance or what that code costs on that processor is not
    known. That is why both values are published and the tables keep
    every chunk.
  - A processor that is not in these runs. In the first measurement of
    this section one job of GCC got a Xeon Platinum 8370C, and there the
    `x86-64-v3` build, of the library and of the 1996 code, had single
    chunks of some workloads that ran much slower than the others (the
    library's `insphere` `stage_B` at one of two speeds, the faster being
    that of the baseline build), which the baseline build did not show. No
    job of the committed runs got that processor, so nothing here says
    whether the library as it is now does the same.

The committed runs are all of one revision, the one in the first table,
and of an unmodified checkout: the workflow was started on `main`, seven
times for the comparison and once for the self-check. They replace the runs
of the first measurement of this section (1 December 2026), which were of
the library before the first filter of `insphere` was rewritten and of the
harness before its loops had their place; those files are in the history of
the repository. The committed files are the ones the jobs uploaded. The
per-chunk counts themselves exist only in the workflow artifacts, which
GitHub deletes after 90 days.

### x86-64-v3

Both builds of a job run in the same rounds on the same runner, so the
comparison between the baseline target and `x86-64-v3` is as sharp as the
main one. Nothing here uses fused multiply-add: contraction is off in every
build. The numbers are the last two tables of the generated part and the
bullets under each: time built for `x86-64` over time built for
`x86-64-v3`, per runner (every workload of every run: `tools/hosted_table.py
--all`).

- **GCC 15: mostly a small gain.** A few percent on most rows; the two
  lists under the table say which workloads move by a tenth in the median.
  The runners differ more than a median shows. The EPYC 7763 gains much
  more than the other processors on some rows of `orient2d` behind its
  first test and more on the degenerate rows of `orient3d`, and gains
  nothing on the near-degenerate rows of `insphere` (its integer stage),
  where the others gain a little. The six `incircle` rows of the integer
  stage are a little slower with `x86-64-v3` on every runner. `orient3d`
  `wide_exponents` is slower on six of the seven runners (on the Xeon
  6975P-C by less than half a percent, on the other five by much more)
  and faster on one with an EPYC 9V45. `insphere` `stage_D` is slower on
  five of the seven, by an amount that differs between processors and
  between the two runners of a processor: it is one of the rows on which
  runners with one processor disagree (above).
- **clang 21: large, in both directions.** The exact stage of `orient2d`
  loses on every processor, and so do the first filter of `incircle` (on
  all but the Xeon 6975P-C, whose cell is marked for disturbed chunks) and
  the integer stage of `insphere`; the list under the table names every
  such workload. The rows of `orient3d`'s integer stage gain much on two
  of the four processors (EPYC 9V74 and 7763) and lose a little on a
  third (EPYC 9V45). The first filter of `insphere` gains a little. In the
  first measurement of this section, whose library had the scalar form of
  that filter, it gained by a third: the form on pairs
  ([From arguments to result](#from-arguments-to-result)) took most of
  that difference into the baseline build.
- **A processor that these runs do not have.** In the first measurement a
  job of GCC on a Xeon Platinum 8370C had a few rows much slower with
  `x86-64-v3`, varying from chunk to chunk where the baseline build did
  not ("Rows to read with care"). No other processor showed it, and no job
  of the committed runs got that one.

So `x86-64-v3` is not a uniform gain for this code, and with clang it costs
the library a considerable part of the speed of `orient2d`'s exact stage.
Whether a build for newer processors should be selected at all is a
separate question, which these numbers inform but do not settle.

### Reproducing

```sh
gh workflow run bench.yml                 # on GitHub: Actions, "Benchmark on hosted runners"
gh workflow run bench.yml --ref BRANCH    # the workflow and the sources of a branch
gh workflow run bench.yml -f self_check=true
gh run download RUN --dir runs/RUN        # one directory per job
cp runs/RUN/*/*-github-hosted-*.json bench/results/
tools/hosted_table.py                     # rewrites the tables above
tools/hosted_table.py --readme            # the sentence for README.md
```

The same workflow can time the library against a variant of itself instead
of against the 1996 code: `gh workflow run bench.yml -f variant_flags=-DMACRO`
builds every target a second time with those C++ flags and measures the
library of the two builds in the same rounds (the file is then called
`variant-...`, and no table of this page is made from it;
`-f predicates=insphere` restricts what is measured). That is how the two
forms of the first filter of `insphere` were compared on x86-64
([What limits the first filters](#from-arguments-to-result)).

And it can measure the streams of
[Realistic call streams](#realistic-call-streams) in the place of the
synthetic workloads: `gh workflow run bench.yml -f suite=delaunay -f
workloads=uniform,delaunay2d_uniform,delaunay2d_uniform_random_order` (the
file is then `delaunay-paired-...`, and no table of this page is made from
it). Name the workloads: a process of the whole Delaunay suite takes
three quarters of a minute on the Apple M4, a round of a job on x86-64 is
four such processes, and a job starts no round that would end later than 22
minutes into its measurement.

A run takes four jobs of at most 30 minutes (two compilers on x86-64 and on
arm64). A new run is a new set of runners: it adds rows to the first table
and widens or confirms the ranges. `tools/hosted_table.py --dir
runs/RUN/JOB` prints the tables of one job without touching anything. While
the artifact of a run exists, its result file can be written again from the
raw output, for instance after the tool has learned to record more:

```sh
tools/bench_rounds.py --from-raw runs/RUN/JOB/raw \
  --like runs/RUN/JOB/paired-github-hosted-MACHINE-COMPILER-RUN.json --out NEW.json
```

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
| `orient2d` | `uniform` | 34.2 | 4.2 | **4.1** | 44.9 | 27.8 | 25.5 | 9,152 |
| `orient2d` | `mix_easy` | 35.0 | **5.5** | 5.9 | 49.4 | 37.8 | 26.5 | 9,255 |
| `orient2d` | `mix_surface` | 56.1 | **39.0** | 45.9 | 163 | 312 | 54.8 | 9,251 |
| `orient2d` | `stage_D` | 220 | **76.0** | 262 | 313 | 665 | 153 | 10,555 |
| `orient2d` | `wide_exponents` | 39.1 | 8.8 | **6.4** | 170 | 73.2 | 30.7 | 12,664 |
| `orient3d` | `uniform` | 13.6 | **11.0** | 11.1 | 56.2 | 65.8 | 19.1 | 35,973 |
| `orient3d` | `mix_easy` | 26.6 | **14.1** | 22.7 | 77.3 | 104 | 29.8 | 35,912 |
| `orient3d` | `mix_surface` | 379 | **80.8** | 332 | 647 | 1,155 | 335 | 35,871 |
| `orient3d` | `stage_D` | 3,398 | **196** | 2,889 | 1,948 | 2,082 | 3,936† | 39,072 |
| `orient3d` | `wide_exponents` | 107 | **51.9** | 77.2 | 2,194 | 278 | 125† | 50,228 |
| `incircle` | `uniform` | 15.3 | 11.8 | 16.2 | 95.9‡ | 53.3 | **11.5** | 46,007 |
| `incircle` | `mix_easy` | 55.3 | **14.4** | 76.2 | 273‡ | 78.3 | 50.6 | 46,324 |
| `incircle` | `mix_surface` | 1,179 | **70.4** | 1,721 | 5,211‡ | 748 | 1,093 | 46,289 |
| `incircle` | `stage_D` | 15,438 | **201** | 8,624 | 30,256‡ | 1,639 | 8,576 | 52,102 |
| `incircle` | `wide_exponents` | 1,730 | **144** | 22,300 | 147,169‡ | 332 | 721 | 60,230 |
| `insphere` | `uniform` | 40.8 | **24.5** | 29.9 | 53.0‡ | 93.5 | 36.0 | 202,959 |
| `insphere` | `mix_easy` | 204 | **29.8** | 161 | 211‡ | 179 | 211 | 203,310 |
| `insphere` | `mix_surface` | 4,738 | **162** | 3,734 | 4,559‡ | 2,398 | 5,084 | 203,137 |
| `insphere` | `stage_D` | 31,798 | **616** | 6,472 | 17,851‡ | 5,913 | 34,623 | 216,732 |
| `insphere` | `wide_exponents` | 856 | **122** | 7,869 | 22,292‡ | 744 | 931 | 248,573 |

**GCC 16**, CPU cycles per call:

| predicate | workload | 1996 | this library | Indirect_Predicates | Geogram PCK | CGAL EPICK | GeometricPredicates | GMP rationals |
|---|---|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 44.1 | **4.2** | 5.0 | 40.7 | 29.4 | 26.4 | 9,427 |
| `orient2d` | `mix_easy` | 45.0 | **5.6** | 6.4 | 45.3 | 38.2 | 27.3 | 9,305 |
| `orient2d` | `mix_surface` | 58.2 | **38.9** | 45.8 | 158 | 277 | 51.1 | 9,450 |
| `orient2d` | `stage_D` | 225 | **113** | 191 | 313 | 572 | 147 | 10,761 |
| `orient2d` | `wide_exponents` | 49.5 | 9.4 | **6.9** | 165 | 69.2 | 30.6 | 13,024 |
| `orient3d` | `uniform` | 39.9 | **11.0** | 11.1 | 54.5 | 60.9 | 15.2 | 36,895 |
| `orient3d` | `mix_easy` | 52.1 | **14.7** | 22.0 | 74.6 | 95.9 | 24.6 | 36,958 |
| `orient3d` | `mix_surface` | 372 | **99.7** | 310 | 627 | 1,076 | 297 | 36,821 |
| `orient3d` | `stage_D` | 3,423 | **238** | 4,097 | 1,960 | 1,882 | 3,688† | 40,178 |
| `orient3d` | `wide_exponents` | 134 | **52.5** | 88.2 | 2,237 | 262 | 103† | 51,690 |
| `incircle` | `uniform` | 39.7 | **12.0** | 13.6 | 81.5‡ | 38.5 | 16.4 | 46,830 |
| `incircle` | `mix_easy` | 78.8 | **15.1** | 61.3 | 262‡ | 60.5 | 51.9 | 46,821 |
| `incircle` | `mix_surface` | 1,145 | **86.3** | 1,358 | 5,273‡ | 674 | 1,017 | 46,993 |
| `incircle` | `stage_D` | 15,829 | **258** | 7,682 | 31,326‡ | 1,520 | 7,651 | 52,623 |
| `incircle` | `wide_exponents` | 1,761 | **154** | 18,981 | 152,682‡ | 289 | 651 | 61,090 |
| `insphere` | `uniform` | 70.4 | **24.8** | 29.7 | 55.9‡ | 80.8 | 33.9 | 207,560 |
| `insphere` | `mix_easy` | 234 | **31.1** | 220 | 216‡ | 167 | 193 | 208,011 |
| `insphere` | `mix_surface` | 4,814 | **192** | 5,570 | 4,604‡ | 2,504 | 4,647 | 207,894 |
| `insphere` | `stage_D` | 32,472 | **715** | 9,469 | 18,313‡ | 5,908 | 31,251 | 219,894 |
| `insphere` | `wide_exponents` | 900 | **131** | 10,943 | 23,212‡ | 735 | 854 | 253,130 |
<!-- comparator-table:end -->

† the comparator's sign checksum differs from the reference's on this
workload: it returned wrong signs. ‡ the comparator answers a different
question by design (Geogram's in-circle and in-sphere tests break ties
symbolically and use other orientation conventions), so no checksum is
compared. Bold: the fastest of the row among the entries whose signs were
checked. Medians of 10 fresh processes; every number includes the harness's
loop and call (3.0 to 3.6 cycles: [The baseline](#the-baseline)).

**The condition of these numbers.** They are of a summing loop that keeps
its sum and its pointer in registers of different pairs (GCC 16: the
pointer in `x19`, the sum in `x21`; Apple clang 21: `x20` and `x22`), which
the test `bench.loop_placement` holds. A caller can be in the other
condition, the sum next to the pointer, and four entries of the table
then read otherwise, all of GCC's Indirect_Predicates: `incircle/uniform`,
`incircle/mix_easy`, `insphere/uniform` and `insphere/mix_easy`, which the
table has at 13.6, 61.3, 29.7 and 220. In a session that measured the
two conditions in turn (12 rounds) they read 13.6, 62.2, 29.7 and 222
with the two apart and 39.3, 88.4, 60.2 and 253 with the sum next to
the pointer
([The registers of the summing loop](#the-registers-of-the-summing-loop),
which has every implementation in both conditions; the two values of
`mix_easy` with the registers apart are two sessions, 1.5% and 0.6%
apart).

The table and the chart at the top of this page
(`docs/img/comparators-light.svg` and `comparators-dark.svg`) are generated
by `tools/comparator_table.py` from
`bench/results/<name>-apple-m4-<compiler>.json`, and the test
`bench.comparator_table` fails if this page, the chart and the files
disagree.
The chart's two files follow the rule of [Figures](#figures).
`tools/comparator_table.py --losses` lists every benchmark, of all
workloads, on which a comparator is faster than the library; the same tool
writes that list into [comparators.md](comparators.md#speed), and the same
test fails if it is out of date there, or if `README.md` does not have the
three numbers of its sentences about the comparators as the files give
them (`tools/comparator_table.py --readme` prints the phrases). Regenerate
a file with a second build directory per compiler, configured as in
[The baseline](#the-baseline) with `-DSHEWCHUK_BUILD_COMPARATORS=ON` in
addition:

```sh
cmake -S . -B build-cmp-appleclang -DCMAKE_BUILD_TYPE=Release -DSHEWCHUK_BUILD_COMPARATORS=ON \
  -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++
cmake --build build-cmp-appleclang -j 10 --target bench_predicates
tools/bench_suite.py --build-dir build-cmp-appleclang --impl indirect --runs 10 \
  --out bench/results/indirect-apple-m4-appleclang-21.json
# gmp_rational: add --scale 0.05 (a full pass takes seven minutes)
```

A second directory, because the program with the comparators is another
link: the code of the comparators' wrappers is in it, and in the programs
of the committed files the timed loops lie 1,536 bytes further on with
Apple clang 21 and 2,048 with GCC 16 than in the program without them,
and the library 1,536 and 2,112 (`nm`). The columns of the 1996 code
and of this library are the files of [The baseline](#the-baseline), from
the program without the comparators, which is the one a build of the
project gives; the comparators' columns are from the other one. Every
file of the table is of one revision, which `bench_table.py` prints.

## Realistic call streams

The workloads above draw every call independently. A program does not call
the predicates that way: a mesh generator asks about points that are close to
each other, in an order that its algorithm fixes. This section measures the
predicates on the calls of one such algorithm, incremental Delaunay
triangulation in two dimensions (`orient2d`, `incircle`) and in three
(`orient3d`, `insphere`), and measures how much of a triangulation the
predicates are.

### The triangulator and the point sets

`tests/delaunay.h` is a Bowyer-Watson triangulator written for this purpose
(no third-party code; it is not part of the library). Points are inserted in
a biased randomized order whose rounds are sorted along a space-filling
curve. A point is located by walking from the simplex created last
(`orient2d`, `orient3d`); the simplices whose circumdisk or circumball
contains it are found by a breadth-first search (`incircle`, `insphere`) and
replaced; the convex hull is closed by ghost simplices. Only the signs of the
four predicates are used and a zero is never perturbed: a point exactly on a
circle or sphere is not inside it, so cocircular and cospherical points get
one of their valid Delaunay triangulations, the same one from every
implementation that returns exact signs. The test `delaunay.triangulators`
validates the result with the exact oracle on every point-set family below,
and `delaunay_validate` does at the sizes of this section, for the library's
values, its sign-returning functions and the 1996 code
([testing.md](testing.md#what-the-triangulation-tests-cover)).

| point set | points, 2D / 3D | definition |
|---|--:|---|
| `uniform` | 500,000 / 100,000 | uniform in the unit square or cube, full 53-bit significands |
| `grid` | 499,849 / 97,336 | an integer grid: exactly cocircular and cospherical points, exact coordinate differences |
| `jittered_grid` | 499,849 / 97,336 | the integer grid with every coordinate moved by up to 0.001 of the spacing |
| `rotated_grid` | 499,849 / 97,336 | a grid of spacing 0.1 turned by a rational rotation, every coordinate rounded to a double: cocircular and cospherical up to the rounding |
| `circle` (2D), `sphere` (3D) | 50,000 / 5,000 | on a circle or a sphere, rounded to doubles |
| `clusters` | 500,000 / 100,000 | eight clusters with diameters from 1 down to 2^-42, the smallest at the origin |

The workloads are called `delaunay2d_<point set>` and `delaunay3d_<point set>`.
Four more workloads of the suite give the same triangulator 100,000 points
in another insertion order, which makes the walk long; their names end in
the order (`delaunay2d_uniform_random_order`), and they have a part of their
own: [Long walks](#long-walks).

### Three measurements

1. **A census** (`delaunay_streams`, no timing). Every call of every
   triangulation is given to the stage-instrumented reference (which stage of
   the 1996 code decides it), to the library's test-only build (which of its
   stages, and which tier of the integer stage) and to `tests/width.h` (the
   width W of its coordinates in bits, as the integer stage defines it). The
   result is `bench/results/delaunay-streams.json`. It depends only on the
   generators, the triangulator and the exact signs, and is byte for byte the
   same from the three compilers. The census is also a check: it fails if the
   library and the 1996 code disagree on the sign of a call, or either with
   the exact oracle on the calls it is asked to compare (`--oracle-every`).
2. **Replayed calls** (`bench_predicates --suite delaunay`). The calls one
   predicate receives during a triangulation, in call order, are a workload
   like the synthetic ones and are timed under the protocol of this page, in
   the same process as `uniform`. Classification and timing stay apart: a
   first run of the triangulation with the stage-instrumented reference
   records one byte per call (predicate, sign, stage); for the timed pass the
   triangulation runs again without evaluating any predicate, every call
   getting its recorded sign, and the arguments of the timed predicate are
   written out, up to 32 chunks at a time. The warm-up stream is the
   triangulation of another point set of the same family, read at the same
   phase of the triangulation as the chunk it precedes, and the first chunk
   of every batch gets the whole warm-up of 2048 calls. A stream has 64 to
   4096 chunks: as many as bring a chunk down to about a million cycles for
   the 1996 code, by an estimate from the recorded stages, because on a busy
   machine the scheduler disturbs longer chunks too often.
3. **Whole triangulations** (`--suite delaunay --end-to-end`): CPU cycles per
   inserted point, with the implementation as the triangulator's predicates,
   called through function pointers as in the replay. `--impl recorded`
   evaluates no predicate (every call returns the sign recorded in an untimed
   run before): that is the triangulator's own cost, and what a triangulation
   costs above it is the share of the predicates, the loading of their
   arguments included. The insertion order is computed before the timed part.
   The three implementations are run in turn, round after round
   (`bench_suite.py --impl reference,library,recorded`), because a
   triangulation uses tens of megabytes and slows down by several percent
   when other programs compete for the caches.

<!-- delaunay-oracle:begin -->
The committed census is the output of `--oracle-every 16`: besides finding the same sign from the library and the 1996 code on all 71,522,893 calls, it compared 7,994,101 of them with the exact oracle (every call behind the first filter and every 16th of each predicate) and found no difference.
<!-- delaunay-oracle:end -->

The chunks of such a stream are not identically distributed (the
triangulation grows, and the insertion order has rounds), so a run that lost
chunks to the scheduler measured another part of the stream than a run that
did not. `bench_suite.py` therefore combines the ten runs chunk by chunk: the
median of every chunk over the runs that kept it, summed over all chunks. A
chunk that no run kept takes the mean of its nearest kept neighbours (the
cost of a stream changes slowly along it); the files record how many there
were (`chunks_never_kept`), and nothing is written if they are more than 5%
of a stream.

<!-- delaunay-chunks:begin -->
In the committed files none of the 276 timed streams and triangulations has such a chunk.
<!-- delaunay-chunks:end -->

### Who decides the calls

Percent of the calls of each stream, from the census. A0 to D are the stages
of the 1996 code as in the table of [Workloads](#workloads); the last column
is what the library's exact integer stage decides (for `orient2d` it stands
behind stages B and C, for the other three directly behind the first filter).

<!-- delaunay-decided:begin -->
| predicate | point set | calls per point | exactly zero | A0 | A | B | Bx | C | D | library: integer stage |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 8.9 | 0 | 40.7 | 59.3 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `grid` | 8.0 | 10.7 | 71.8 | 26.7 | 0 | 1.5 | 0 | 0 | 0 |
| `orient2d` | `jittered_grid` | 8.6 | 0 | 43.5 | 56.5 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `rotated_grid` | 8.7 | 2.0 | 41.4 | 56.6 | <0.1 | 2.0 | <0.1 | <0.1 | <0.1 |
| `orient2d` | `circle` | 9.5 | 0 | 0.4 | 99.6 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `clusters` | 9.5 | <0.1 | 40.3 | 59.7 | 0 | <0.1 | <0.1 | 0 | 0 |
| `incircle` | `uniform` | 9.0 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `incircle` | `grid` | 7.3 | 22.0 | 0 | 78.0 | 0 | 22.0 | 0 | 0 | 22.0 |
| `incircle` | `jittered_grid` | 9.0 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `incircle` | `rotated_grid` | 9.0 | 0.7 | 0 | 97.5 | 0.6 | 2.0 | <0.1 | <0.1 | 2.5 |
| `incircle` | `circle` | 4.0 | 0 | 0 | 91.6 | 3.4 | 4.9 | 0.1 | 0 | 8.4 |
| `incircle` | `clusters` | 9.0 | 0 | 0 | 100.0 | <0.1 | <0.1 | <0.1 | 0 | <0.1 |
| `orient3d` | `uniform` | 16.8 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `orient3d` | `grid` | 14.7 | 25.0 | 0 | 75.0 | 21.1 | 3.9 | 0 | 0 | 25.0 |
| `orient3d` | `jittered_grid` | 16.8 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `orient3d` | `rotated_grid` | 15.9 | 4.5 | 0 | 92.4 | 1.3 | 6.3 | <0.1 | <0.1 | 7.6 |
| `orient3d` | `sphere` | 22.5 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `orient3d` | `clusters` | 17.8 | 0 | 0 | 99.9 | <0.1 | <0.1 | 0.1 | 0 | 0.1 |
| `insphere` | `uniform` | 42.8 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `insphere` | `grid` | 27.4 | 30.4 | 0 | 69.6 | 0 | 30.4 | 0 | 0 | 30.4 |
| `insphere` | `jittered_grid` | 42.3 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `insphere` | `rotated_grid` | 39.4 | 5.5 | 0 | 66.0 | 13.2 | 20.8 | <0.1 | <0.1 | 34.0 |
| `insphere` | `sphere` | 17.7 | 0 | 0 | 8.2 | 14.1 | 76.5 | 1.2 | 0 | 91.8 |
| `insphere` | `clusters` | 42.7 | 0 | 0 | 99.8 | <0.1 | <0.1 | 0.1 | <0.1 | 0.2 |
<!-- delaunay-decided:end -->

### Coordinate widths

The width W of a call is the number of bits its coordinates span together
(`tests/width.h`). It selects the tier of the integer stage: up to 61 bits
the first, up to 125 the second.

<!-- delaunay-widths:begin -->
| predicate | point set | all calls: median W | widest W | calls behind the first filter | of them W ≤ 61 | 62 to 125 | wider | their widest W |
|---|---|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 54 | 74 | 0 | - | - | - | - |
| `orient2d` | `grid` | 11 | 11 | 61,126 | 100.0% | 0% | 0% | 11 |
| `orient2d` | `jittered_grid` | 53 | 54 | 0 | - | - | - | - |
| `orient2d` | `rotated_grid` | 55 | 65 | 88,801 | 98.9% | 1.1% | 0% | 65 |
| `orient2d` | `circle` | 53 | 54 | 0 | - | - | - | - |
| `orient2d` | `clusters` | 54 | 102 | 3 | 33.3% | 66.7% | 0% | 95 |
| `incircle` | `uniform` | 54 | 74 | 0 | - | - | - | - |
| `incircle` | `grid` | 11 | 11 | 797,658 | 100.0% | 0% | 0% | 11 |
| `incircle` | `jittered_grid` | 54 | 54 | 0 | - | - | - | - |
| `incircle` | `rotated_grid` | 55 | 65 | 113,821 | 99.3% | 0.7% | 0% | 65 |
| `incircle` | `circle` | 53 | 54 | 16,787 | 100.0% | 0% | 0% | 54 |
| `incircle` | `clusters` | 54 | 101 | 430 | 70.2% | 29.8% | 0% | 100 |
| `orient3d` | `uniform` | 55 | 72 | 0 | - | - | - | - |
| `orient3d` | `grid` | 10 | 10 | 357,957 | 100.0% | 0% | 0% | 10 |
| `orient3d` | `jittered_grid` | 58 | 60 | 0 | - | - | - | - |
| `orient3d` | `rotated_grid` | 54 | 57 | 117,755 | 100.0% | 0% | 0% | 57 |
| `orient3d` | `sphere` | 54 | 54 | 0 | - | - | - | - |
| `orient3d` | `clusters` | 54 | 105 | 1,662 | 23.7% | 76.3% | 0% | 105 |
| `insphere` | `uniform` | 55 | 72 | 0 | - | - | - | - |
| `insphere` | `grid` | 10 | 10 | 809,216 | 100.0% | 0% | 0% | 10 |
| `insphere` | `jittered_grid` | 58 | 60 | 0 | - | - | - | - |
| `insphere` | `rotated_grid` | 54 | 57 | 1,304,969 | 100.0% | 0% | 0% | 57 |
| `insphere` | `sphere` | 54 | 54 | 81,481 | 100.0% | 0% | 0% | 54 |
| `insphere` | `clusters` | 54 | 105 | 7,383 | 61.4% | 38.6% | 0% | 105 |
<!-- delaunay-widths:end -->

### Cycles per call

<!-- delaunay-replay:begin -->
CPU cycles per call, 1996 code → this library:

| predicate | calls | Apple clang 21 | GCC 16 | LLVM 22 |
|---|---|--:|--:|--:|
| `orient2d` | independent random points (`uniform`) | 34.2 → 4.2 (**8.1x**) | 44.1 → 4.2 (**10.5x**) | 34.3 → 4.2 (**8.2x**) |
| `orient2d` | `delaunay2d_uniform` | 23.1 → 4.6 (**5.0x**)† | 29.8 → 4.6 (**6.5x**)† | 23.0 → 4.6 (**5.0x**)† |
| `orient2d` | `delaunay2d_grid` | 22.7 → 9.6 (**2.4x**) | 25.4 → 10.0 (**2.5x**) | 22.6 → 9.6 (**2.3x**) |
| `orient2d` | `delaunay2d_jittered_grid` | 23.7 → 4.5 (**5.2x**)† | 29.7 → 4.7 (**6.3x**)† | 23.7 → 4.5 (**5.3x**)† |
| `orient2d` | `delaunay2d_rotated_grid` | 23.1 → 5.6 (**4.1x**) | 29.8 → 5.8 (**5.2x**) | 23.1 → 5.6 (**4.1x**) |
| `orient2d` | `delaunay2d_circle` | 16.3 → 4.5 (**3.7x**) | 24.1 → 4.5 (**5.4x**) | 16.7 → 4.5 (**3.7x**) |
| `orient2d` | `delaunay2d_clusters` | 22.8 → 4.5 (**5.1x**)† | 29.4 → 4.5 (**6.6x**)† | 22.7 → 4.7 (**4.8x**)† |
| `incircle` | independent random points (`uniform`) | 15.3 → 11.8 (**1.3x**) | 39.7 → 12.0 (**3.3x**) | 15.3 → 11.9 (**1.3x**) |
| `incircle` | `delaunay2d_uniform` | 15.3 → 11.9 (**1.3x**) | 31.7 → 12.1 (**2.6x**) | 15.3 → 11.9 (**1.3x**) |
| `incircle` | `delaunay2d_grid` | 133 → 38.1 (**3.5x**) | 129 → 40.2 (**3.2x**) | 131 → 37.9 (**3.5x**) |
| `incircle` | `delaunay2d_jittered_grid` | 15.3 → 11.9 (**1.3x**) | 31.4 → 12.1 (**2.6x**) | 15.3 → 11.9 (**1.3x**) |
| `incircle` | `delaunay2d_rotated_grid` | 46.6 → 15.2 (**3.1x**) | 61.1 → 16.0 (**3.8x**) | 46.5 → 15.2 (**3.1x**) |
| `incircle` | `delaunay2d_circle` | 171 → 21.9 (**7.8x**) | 179 → 23.7 (**7.5x**) | 168 → 21.8 (**7.7x**) |
| `incircle` | `delaunay2d_clusters` | 15.5 → 11.9 (**1.3x**) | 32.1 → 12.1 (**2.7x**) | 15.5 → 12.0 (**1.3x**) |
| `orient3d` | independent random points (`uniform`) | 13.6 → 11.1 (**1.2x**) | 39.9 → 11.1 (**3.6x**) | 13.6 → 11.0 (**1.2x**) |
| `orient3d` | `delaunay3d_uniform` | 16.3 → 13.3 (**1.2x**)† | 39.6 → 12.9 (**3.1x**)† | 15.7 → 13.5 (**1.2x**)† |
| `orient3d` | `delaunay3d_grid` | 70.5 → 44.5 (**1.6x**) | 85.7 → 45.4 (**1.9x**) | 70.0 → 45.4 (**1.5x**) |
| `orient3d` | `delaunay3d_jittered_grid` | 13.6 → 11.1 (**1.2x**) | 38.2 → 11.2 (**3.4x**) | 13.7 → 11.1 (**1.2x**) |
| `orient3d` | `delaunay3d_rotated_grid` | 56.3 → 22.2 (**2.5x**) | 79.1 → 23.2 (**3.4x**) | 56.8 → 22.6 (**2.5x**) |
| `orient3d` | `delaunay3d_sphere` | 14.1 → 11.7 (**1.2x**) | 35.6 → 11.8 (**3.0x**) | 14.1 → 11.7 (**1.2x**) |
| `orient3d` | `delaunay3d_clusters` | 16.2 → 13.2 (**1.2x**)† | 39.8 → 13.9 (**2.9x**)† | 16.7 → 13.3 (**1.3x**)† |
| `insphere` | independent random points (`uniform`) | 40.9 → 24.6 (**1.7x**) | 70.4 → 24.8 (**2.8x**) | 40.8 → 24.6 (**1.7x**) |
| `insphere` | `delaunay3d_uniform` | 40.9 → 24.6 (**1.7x**) | 64.0 → 24.9 (**2.6x**) | 40.9 → 24.6 (**1.7x**) |
| `insphere` | `delaunay3d_grid` | 351 → 101 (**3.5x**) | 387 → 111 (**3.5x**) | 350 → 102 (**3.4x**) |
| `insphere` | `delaunay3d_jittered_grid` | 40.8 → 24.6 (**1.7x**) | 63.0 → 24.9 (**2.5x**) | 40.9 → 24.6 (**1.7x**) |
| `insphere` | `delaunay3d_rotated_grid` | 2,123 → 110 (**19.3x**) | 2,183 → 126 (**17.4x**) | 2,131 → 111 (**19.2x**) |
| `insphere` | `delaunay3d_sphere` | 6,691 → 197 (**33.9x**) | 6,825 → 238 (**28.7x**) | 6,686 → 201 (**33.2x**) |
| `insphere` | `delaunay3d_clusters` | 55.8 → 26.0 (**2.1x**)† | 79.2 → 26.5 (**3.0x**)† | 55.8 → 26.1 (**2.1x**)† |

† Not what the predicates cost, and not to be quoted as that: the stream was timed first behind a new input buffer of the harness, both numbers of the cell read high, and they are not the same from one measurement to the next (issue #141; [What is not fixed](#what-is-not-fixed)). The ratio is nearly what it would be. What these rows read without that is in the text under the first table of this section.
<!-- delaunay-replay:end -->

Medians per chunk over 10 fresh processes; every number includes the
harness's loop and call (3.0 to 3.6 cycles). `uniform` is the synthetic
workload, measured in the same processes.

**Six rows of this table read high, and three of the next one** (issue
#141; [What is not fixed](#what-is-not-fixed)); every cell of them is
marked †, and a number of such a cell is not to be quoted as what a
predicate costs until the harness is fixed and the rows are measured again.
They are the streams for
which the harness had just taken a new input buffer: `orient2d` on
`delaunay2d_uniform`, `delaunay2d_jittered_grid` and `delaunay2d_clusters`,
`orient3d` on `delaunay3d_uniform` and `delaunay3d_clusters`, `insphere` on
`delaunay3d_clusters`, and in latency mode the `delaunay2d_uniform` row of
`orient2d` and the `delaunay3d_uniform` rows of `orient3d` and `insphere`.
The first batch of chunks behind a new buffer is timed with work in it
that is not the predicate's, the same for both implementations, so the
ratio of such a row is nearly what it would be and its cycles are not. The
two `orient3d` rows read 1.1 to 2.7 cycles per call too many with every
compiler and implementation: with Apple clang the 1996 code 16.3 and 16.2
where the files of 2 December, whose harness wrote to a new buffer, had
13.7 and 14.1, and the library 13.3 and 13.2 where they had 11.2 and 11.3
(`delaunay3d_jittered_grid`, a stream of the same kind whose buffer was not
new, reads 13.6 and 11.1). The three `orient2d` rows read 0.1 to 0.5
cycles too many and `insphere` on `delaunay3d_clusters` 0.6 to 0.9. In
latency mode `orient3d` on `delaunay3d_uniform` reads 3.4 to 4.6 cycles
too many (a tenth), `insphere` on `delaunay3d_uniform` 0.8 to 1.6 and
`orient2d` on `delaunay2d_uniform` 0.1 to 0.7.

Nor does such a cell repeat. In the files, the run-to-run variation of the
36 marked numbers of the first table (six rows, three compilers, two
implementations) is 0.8% to 19%, 4.3% in the median, and the fastest and the
slowest of their ten processes are 2% to 68% apart (16% in the median),
where the 108 numbers of the other streams vary by 0.2% in the median and
their processes are 0.7% apart; the 18 marked numbers of the second table
vary by 0.7% to 7.0%. In the review of
these files the same commands with four processes instead of ten (Apple
clang) read eight of the twelve marked numbers of the first table 2.3% to
5.1% off what the files have: 4.72 cycles for 4.49 with the library's
`orient2d` on `delaunay2d_clusters`, 15.65 for 16.32 with the 1996 code's
`orient3d` on `delaunay3d_uniform`.

A variant of the harness that writes a new buffer once when it takes it
(not in the repository; Apple clang 21, the commands of this section with
three processes instead of ten, load average 4 to 7) reads the six rows of
this table at 22.8 → 4.3, 23.4 → 4.3 and 22.6 → 4.3 for `orient2d`, 13.6 →
11.1 and 14.1 → 11.3 for `orient3d`, and 55.1 → 25.3 for `insphere`; the
three rows of the next table at 36.6 → 23.7, 41.0 → 34.6 and 53.8 → 51.5;
and every other row of the two tables within 1.6% of what the committed
files have.

The numbers above are throughput: a call can start before the one before it
has finished. A triangulator branches on every result, so it also matters
how long one call takes from its arguments to its result. For the streams
that the first filter decides, in [latency mode](#latency-mode):

<!-- delaunay-latency:begin -->
CPU cycles per call when each call waits for the result of the one before, 1996 code → this library:

| predicate | calls | Apple clang 21 | GCC 16 | LLVM 22 |
|---|---|--:|--:|--:|
| `orient2d` | independent random points (`uniform`) | 44.6 → 23.6 (**1.89x**) | 54.1 → 24.7 (**2.19x**) | 44.6 → 23.6 (**1.89x**) |
| `orient2d` | `delaunay2d_uniform` | 36.7 → 24.2 (**1.52x**)† | 42.3 → 25.0 (**1.69x**)† | 36.9 → 24.1 (**1.53x**)† |
| `incircle` | independent random points (`uniform`) | 44.4 → 34.7 (**1.28x**) | 54.6 → 36.8 (**1.48x**) | 44.3 → 34.8 (**1.27x**) |
| `incircle` | `delaunay2d_uniform` | 44.4 → 34.8 (**1.28x**) | 48.5 → 36.9 (**1.31x**) | 44.4 → 34.8 (**1.27x**) |
| `orient3d` | independent random points (`uniform`) | 41.0 → 34.3 (**1.20x**) | 53.5 → 34.6 (**1.55x**) | 40.6 → 34.3 (**1.18x**) |
| `orient3d` | `delaunay3d_uniform` | 45.2 → 38.2 (**1.18x**)† | 55.9 → 38.4 (**1.45x**)† | 44.9 → 38.1 (**1.18x**)† |
| `insphere` | independent random points (`uniform`) | 53.7 → 51.8 (**1.04x**) | 80.5 → 51.9 (**1.55x**) | 53.9 → 51.7 (**1.04x**) |
| `insphere` | `delaunay3d_uniform` | 55.4 → 53.2 (**1.04x**)† | 76.8 → 53.3 (**1.44x**)† | 55.4 → 53.0 (**1.05x**)† |

† Not what the predicates cost, and not to be quoted as that: the stream was timed first behind a new input buffer of the harness, both numbers of the cell read high, and they are not the same from one measurement to the next (issue #141; [What is not fixed](#what-is-not-fixed)). The ratio is nearly what it would be. What these rows read without that is in the text under the first table of this section.

The loop itself, with a subtraction in place of the predicate (`latency_probe` in the files, over the four loops and both files): 16.7 to 17.1 cycles with Apple clang 21, 17.9 to 18.4 cycles with GCC 16, 16.7 to 17.1 cycles with LLVM 22.
<!-- delaunay-latency:end -->

Medians over 10 fresh processes, each of which first checked that its calls
do not overlap. Every number includes the loop's part of the chain, so the
ratios understate the difference between the predicates themselves.

### Whole triangulations

<!-- delaunay-end-to-end:begin -->
**Apple clang 21**, CPU cycles per inserted point:

| triangulation | predicate calls per point | no predicate | 1996 code | this library | times faster | share of the predicates: 1996 code | this library | cycles per call inside: 1996 code | this library |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `delaunay2d_uniform` | 17.9 | 1,015 | 1,337 | 1,208 | **1.11x** | 24% | 16% | 17.9 | 10.8 |
| `delaunay2d_grid` | 15.2 | 834 | 1,867 | 1,160 | **1.61x** | 55% | 28% | 67.8 | 21.4 |
| `delaunay2d_jittered_grid` | 17.6 | 981 | 1,276 | 1,153 | **1.11x** | 23% | 15% | 16.7 | 9.8 |
| `delaunay2d_rotated_grid` | 17.6 | 973 | 1,566 | 1,182 | **1.32x** | 38% | 18% | 33.7 | 11.9 |
| `delaunay2d_circle` | 13.4 | 683 | 1,474 | 828 | **1.78x** | 54% | 18% | 58.9 | 10.8 |
| `delaunay2d_clusters` | 18.5 | 1,038 | 1,381 | 1,249 | **1.11x** | 25% | 17% | 18.6 | 11.4 |
| `delaunay3d_uniform` | 59.6 | 5,573 | 7,196 | 6,839 | **1.05x** | 23% | 19% | 27.2 | 21.2 |
| `delaunay3d_grid` | 42.1 | 3,679 | 14,181 | 6,987 | **2.03x** | 74% | 47% | 250 | 78.6 |
| `delaunay3d_jittered_grid` | 59.1 | 5,495 | 7,064 | 6,704 | **1.05x** | 22% | 18% | 26.6 | 20.5 |
| `delaunay3d_rotated_grid` | 55.3 | 5,060 | 89,595 | 9,929 | **9.02x** | 94% | 49% | 1,527 | 88.0 |
| `delaunay3d_sphere` | 40.2 | 3,659 | 123,072 | 7,650 | **16.09x** | 97% | 52% | 2,968 | 99.2 |
| `delaunay3d_clusters` | 60.5 | 5,574 | 7,910 | 6,928 | **1.14x** | 30% | 20% | 38.6 | 22.4 |

**GCC 16**, CPU cycles per inserted point:

| triangulation | predicate calls per point | no predicate | 1996 code | this library | times faster | share of the predicates: 1996 code | this library | cycles per call inside: 1996 code | this library |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `delaunay2d_uniform` | 17.9 | 1,056 | 1,420 | 1,291 | **1.10x** | 26% | 18% | 20.3 | 13.1 |
| `delaunay2d_grid` | 15.2 | 872 | 1,823 | 1,240 | **1.47x** | 52% | 30% | 62.4 | 24.1 |
| `delaunay2d_jittered_grid` | 17.6 | 1,027 | 1,351 | 1,231 | **1.10x** | 24% | 17% | 18.4 | 11.6 |
| `delaunay2d_rotated_grid` | 17.6 | 1,017 | 1,633 | 1,260 | **1.30x** | 38% | 19% | 35.0 | 13.8 |
| `delaunay2d_circle` | 13.4 | 732 | 1,518 | 888 | **1.71x** | 52% | 18% | 58.5 | 11.6 |
| `delaunay2d_clusters` | 18.5 | 1,089 | 1,459 | 1,332 | **1.10x** | 25% | 18% | 20.1 | 13.1 |
| `delaunay3d_uniform` | 59.6 | 5,710 | 7,876 | 7,046 | **1.12x** | 28% | 19% | 36.4 | 22.4 |
| `delaunay3d_grid` | 42.1 | 3,787 | 15,217 | 7,423 | **2.05x** | 75% | 49% | 272 | 86.4 |
| `delaunay3d_jittered_grid` | 59.1 | 5,650 | 7,705 | 6,908 | **1.12x** | 27% | 18% | 34.8 | 21.3 |
| `delaunay3d_rotated_grid` | 55.3 | 5,186 | 92,337 | 10,591 | **8.72x** | 94% | 51% | 1,575 | 97.7 |
| `delaunay3d_sphere` | 40.2 | 3,837 | 125,894 | 8,228 | **15.30x** | 97% | 53% | 3,034 | 109 |
| `delaunay3d_clusters` | 60.5 | 5,728 | 8,579 | 7,128 | **1.20x** | 33% | 20% | 47.1 | 23.1 |

**LLVM 22**, CPU cycles per inserted point:

| triangulation | predicate calls per point | no predicate | 1996 code | this library | times faster | share of the predicates: 1996 code | this library | cycles per call inside: 1996 code | this library |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `delaunay2d_uniform` | 17.9 | 999 | 1,316 | 1,193 | **1.10x** | 24% | 16% | 17.7 | 10.9 |
| `delaunay2d_grid` | 15.2 | 821 | 1,849 | 1,146 | **1.61x** | 56% | 28% | 67.5 | 21.4 |
| `delaunay2d_jittered_grid` | 17.6 | 972 | 1,256 | 1,132 | **1.11x** | 23% | 14% | 16.1 | 9.1 |
| `delaunay2d_rotated_grid` | 17.6 | 960 | 1,545 | 1,165 | **1.33x** | 38% | 18% | 33.2 | 11.6 |
| `delaunay2d_circle` | 13.4 | 673 | 1,452 | 819 | **1.77x** | 54% | 18% | 58.0 | 10.8 |
| `delaunay2d_clusters` | 18.5 | 1,025 | 1,364 | 1,235 | **1.10x** | 25% | 17% | 18.4 | 11.4 |
| `delaunay3d_uniform` | 59.6 | 5,581 | 7,205 | 6,840 | **1.05x** | 23% | 18% | 27.3 | 21.1 |
| `delaunay3d_grid` | 42.1 | 3,709 | 14,188 | 7,068 | **2.01x** | 74% | 48% | 249 | 79.8 |
| `delaunay3d_jittered_grid` | 59.1 | 5,507 | 7,073 | 6,709 | **1.05x** | 22% | 18% | 26.5 | 20.4 |
| `delaunay3d_rotated_grid` | 55.3 | 5,066 | 89,838 | 9,997 | **8.99x** | 94% | 49% | 1,532 | 89.1 |
| `delaunay3d_sphere` | 40.2 | 3,759 | 123,088 | 7,737 | **15.91x** | 97% | 51% | 2,966 | 98.9 |
| `delaunay3d_clusters` | 60.5 | 5,586 | 7,912 | 6,894 | **1.15x** | 29% | 19% | 38.5 | 21.6 |
<!-- delaunay-end-to-end:end -->

"No predicate" is the triangulation with `--impl recorded`. The share of the
predicates is what a triangulation costs above it, and the last two columns
divide that by the number of predicate calls: what one call costs where it
is used. They are differences of two measurements: in the plane, where a
point costs about 1,300 cycles and 18 calls, one percent of a triangulation
is 0.7 cycles per call in those two columns, and the two largest random
point sets can read a percent or two more in one session than in another
([Limits](#limits)).

### Long walks

The streams above belong to one insertion order, which keeps point location
short: 8.9 `orient2d` calls per point in the plane and 16.8 `orient3d` calls
in space, whatever the number of points. How long the walk is decides how
many orientation tests a triangulation makes and which of them follow each
other, and with that what the 1996 `orient2d` costs, whose sign test
branches on its input. So the suite has four more workloads: the same
triangulator on points of the same families, in an order that makes the
walk long.

**The option.** `tests/insertion_orders.h` has three insertion orders.
`biased` is the order of the streams above, `delaunay_insertion_order()` of
`tests/delaunay.h`, unchanged, and what a workload has that names no other.
`random` is the shuffle that order starts from, without its rounds: a point
lies anywhere among the points before it, and the walk crosses the
triangulation. `sorted_by_x` is the points sorted by their first coordinate,
a sweep: a new point lies outside the hull of those before it, and the walk
runs along the advancing front. A workload has its order by its name
(`delaunay_order()` of `bench/delaunay_stream.h`), and the census names the
order of a stream where it is not the first (`"insertion_order"`). The four:

| workload | points | point set | insertion order | simplices crossed per point |
|---|--:|---|---|--:|
| `delaunay2d_uniform_random_order` | 100,000 | `uniform` | random | 254.5 |
| `delaunay2d_uniform_sorted_by_x` | 100,000 | `uniform` | sorted by x | 150.9 |
| `delaunay2d_rotated_grid_random_order` | 99,856 | `rotated_grid` | random | 252.3 |
| `delaunay3d_uniform_random_order` | 100,000 | `uniform` | random | 104.6 |

**They are rows of the Delaunay suite, not opt-in.** `bench_predicates
--suite delaunay`, `delaunay_streams` and the tools that drive them run the
four behind the twelve streams above, in the same processes. So the commands
of [Regenerate](#regenerate) write them into the files of this section as
they stand, the census and the timed files cannot have different streams,
and the tables above get a row for each with the next measurement: a later
measurement cannot leave the long walk out by leaving a command out, which
is what a statement about `orient2d` on real streams needs. The chart of the
README is of the standard suite and has nothing of this section. The
float32 experiment keeps the twelve: its programs take their list from
`delaunay_workloads()`, and the suite of this section is `delaunay_suite()`,
that list and the four behind it.

**Where the code is.** In `bench/delaunay_orders.cpp`, whose code lies
behind all other code of the harness's programs, like that of the opt-in
rows of [The sliver](#the-sliver): the list of the twelve stands in front of
the timed loops, and the orders, as a part of `tests/delaunay.cpp`, would
stand in front of the 1996 code and of the library
([The pages of the inputs](#the-pages-of-the-inputs) says what a row more
there does). What changed in front: two calls of the driver go to another
function, and the function that traces a triangulation hands the workload on
where it handed its dimension on. Read with `nm` in `bench_predicates` of
`main` (`5b2bce0`) and of this harness, built the same way with each of the
three compilers:

| `bench_predicates` | the 20 timed loops | the predicates of the library and of the 1996 code | every other function that both programs have |
|---|---|---|---|
| Apple clang 21 | at the same addresses | at the same addresses | 857 of 889 at the same addresses; 32 lie 4 bytes further on: the functions of `bench/delaunay_stream.cpp` behind the one that traces, which is one instruction longer (the workload in a register of its own), up to the first timed loop |
| LLVM 22 | the same | the same | 908 of 948; 40 lie 4 bytes further on (the same) |
| GCC 16 | the same | the same | 816 of 816 at the same addresses |

Among the 32 and the 40 are the four functions of the implementation
`recorded`, which a whole triangulation with no predicate calls: with the
clangs each starts 4 bytes later in its 64-byte line. No timed loop calls
them. **What lies behind the code did move**, as with
[the code of the buffers](#the-pages-of-the-inputs): the section of the
code that lies behind all other code is 10,164 to 11,084 bytes longer, the constants
of the program (`__TEXT,__const`, the library's among them) lie
10,992 to 11,904 bytes further on, and its variables lie one page of 16,384 bytes
further on with LLVM 22 and GCC 16 and where they lay with Apple clang 21.
`tools/check_loop_placement.py` prints the same lines for both programs,
and the two objects of the library, the object of the 1996 code and the
two objects of the timed loops are byte for byte those of `main`.

**The two programs compared**, because of that: `tools/compare_revs.py
--build-dir-a --build-dir-b`, the standard suite, the library on both
sides, 12 rounds, one comparison per hold of the machine (8 December 2026,
load average 2.2 to 4.1): `main`'s harness (`5b2bce0`) against this one
(`80c2ba5`; with Apple clang 21 `030b388`), and this one against itself.
Between those two commits only comments of the harness's sources changed:
with LLVM 22 and GCC 16 the program of `80c2ba5` and the one built from this
page's commit are the same byte for byte but for the revision they name,
the identifier the linker gives a program and its signature. How many of
the 50 rows the [rule](#the-acceptance-rule) calls "no difference", with the
lowest and the highest ratio of the 50, and every row with another verdict:

| compiler | `main`'s harness against this one | this harness against itself | rows with another verdict |
|---|---|---|---|
| Apple clang 21 | 46 (0.9905 to 1.0039; load 2.9 to 2.8) | 48 (0.9957 to 1.0049; load 2.3 to 3.4) | inconclusive, `main`'s against this one: `orient3d/stage_C` 1.0026 [0.9926, 1.0168], `incircle/degenerate_53bit` 1.0019 [0.9969, 1.0135], `incircle/stage_B` 1.0011 [0.9928, 1.0101], `incircle/stage_Bx` 1.0020 [0.9958, 1.0126]; inconclusive, this one against itself: `orient3d/stage_C` 0.9990 [0.9919, 1.0117], `insphere/stage_C` 1.0005 [0.9956, 1.0143] |
| LLVM 22 | 46 (0.9964 to 1.0032; load 2.8) | 49 (0.9969 to 1.0052; load 2.9 to 2.7) | inconclusive, `main`'s against this one: `orient3d/near_degenerate` 1.0010 [0.9952, 1.0121], `incircle/near_degenerate` 1.0032 [0.9983, 1.0117], `insphere/stage_C` 0.9964 [0.9939, 1.0113], `insphere/stage_D` 1.0003 [0.9981, 1.0105]; inconclusive, this one against itself: `orient3d/stage_B` 1.0014 [0.9974, 1.0111] |
| GCC 16 | 50 (0.9976 to 1.0059; load 4.1 to 3.2) | 50 (0.9946 to 1.0034; load 3.0 to 3.1) | none |

- **No row is faster or slower in any of the six comparisons.** The rows
  that 12 rounds leave undecided are rows of the slow stages, 72 to 615
  cycles a call, whose interval is a little wider than the 1% the rule
  allows on each side; this harness leaves three such rows undecided
  against itself.
- **Over 24 rounds the eight undecided rows of `main`'s harness against
  this one are "no difference"**, measured with their neighbours in one
  more hold per compiler. LLVM 22 (nine rows, 0.9979 to 1.0027, load 2.8
  to 3.4): `orient3d/near_degenerate` 1.0001 [0.9978, 1.0014],
  `incircle/near_degenerate` 1.0027 [1.0000, 1.0065], `insphere/stage_C`
  1.0000 [0.9973, 1.0030], `insphere/stage_D` 0.9994 [0.9952, 1.0008].
  Apple clang 21 (twelve rows, 0.9978 to 1.0029, load 2.2 to 3.3):
  `orient3d/stage_C` 0.9989 [0.9926, 1.0057], `incircle/degenerate_53bit`
  0.9995 [0.9939, 1.0058], `incircle/stage_B` 0.9991 [0.9959, 1.0031],
  `incircle/stage_Bx` 1.0029 [0.9993, 1.0053].
- **Rounds that the tool left out**: a round counts for a row only if the
  harness calls both of its processes valid. Every row has all its rounds
  in the three comparisons with `main`'s harness. In the comparison of this
  harness with itself, 33 rows of Apple clang 21 have 11 of 12 rounds and
  one has 10, and two rows of GCC 16 have 11; in the 24 rounds of Apple
  clang 21 one row (`insphere/stage_Bx`) has 23.
- **So what moved behind the code moved no row** that this measurement can
  tell: of the 150 rows of the three compilers, 142 are "no difference" at
  12 rounds and the other eight at 24.

**The size.** 100,000 points each. A long walk makes hundreds of
orientation tests per point, and the harness keeps one byte per call of the
timed triangulation and of the triangulation of its warm-up stream.
Measured (Apple clang 21, one process of the whole suite with the 1996 code
and one with the library, 8 December 2026, load average 5 to 7): with the
four at 100,000 points a process takes 44 and 47 seconds and 531 and 534 MB
at its peak. With the three of the plane at 200,000 points it took 74 and 76
seconds and 662 and 681 MB (the walk is then 473 and 285 `orient2d` calls
per point, of which the sign test decides 2.3%, and the two processes read
5.97 → 4.38 and 5.91 → 4.32 cycles per call). Without the four a process
took about half a minute and up to 400 MB.

**Who decides the calls**, and how wide they are. From a census of the four
streams at commit `80c2ba5` (`delaunay_streams --oracle-every 16 --workload`
with the four names, Apple clang 21): the library and the 1996 code return
the same sign on all 111,588,718 calls, and the exact oracle the same on the
7,489,311 it was asked (every call behind the first filter and every 16th).
The short walk on the same point sets, from the table of
[Who decides the calls](#who-decides-the-calls), stands in front of each
group. Percent of the calls:

| predicate | stream | calls per point | exactly zero | A0 | A | B | Bx | C | D | library: integer stage |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `delaunay2d_uniform` (short walk) | 8.9 | 0 | 40.7 | 59.3 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `delaunay2d_uniform_random_order` | 336.2 | 0 | 3.1 | 96.9 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `delaunay2d_uniform_sorted_by_x` | 201.7 | 0 | 3.0 | 97.0 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `delaunay2d_rotated_grid` (short walk) | 8.7 | 2.0 | 41.4 | 56.6 | <0.1 | 2.0 | <0.1 | <0.1 | <0.1 |
| `orient2d` | `delaunay2d_rotated_grid_random_order` | 335.0 | 0.1 | 2.4 | 96.1 | 0.3 | 0.7 | 0.4 | <0.1 | <0.1 |
| `incircle` | `delaunay2d_uniform` (short walk) | 9.0 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `incircle` | `delaunay2d_uniform_random_order` | 9.0 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `incircle` | `delaunay2d_uniform_sorted_by_x` | 23.7 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `incircle` | `delaunay2d_rotated_grid` (short walk) | 9.0 | 0.7 | 0 | 97.5 | 0.6 | 2.0 | <0.1 | <0.1 | 2.5 |
| `incircle` | `delaunay2d_rotated_grid_random_order` | 8.9 | 0.5 | 0 | 95.5 | 1.1 | 3.4 | <0.1 | 0 | 4.5 |
| `orient3d` | `delaunay3d_uniform` (short walk) | 16.8 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `orient3d` | `delaunay3d_uniform_random_order` | 159.3 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `insphere` | `delaunay3d_uniform` (short walk) | 42.8 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |
| `insphere` | `delaunay3d_uniform_random_order` | 42.6 | 0 | 0 | 100.0 | 0 | 0 | 0 | 0 | 0 |

The coordinates are as wide as on the short walk: the median W of a stream
is 54 or 55 bits and the widest call 74 (`uniform` in the plane), 64 (the
rotated grid) and 72 (in space); the calls behind the first filter, which
only the rotated grid has, are at most 64 bits wide, and the integer stage
decides its part of them in its first two tiers (`orient2d`: 373 and 30
calls; `incircle`: 39,943 and 331).

- **In the plane the sign test of the 1996 code decides 3% of the
  orientation tests of a long walk and 41% of a short one.** A long walk
  asks about edges that are far from the new point, and the two products of
  the determinant then have the same sign, which is the case the sign test
  leaves to the filter (**inferred** from the code; the counts are
  measured).
- **A sweep makes 24 in-circle tests per point where the other two orders
  make 9**: a point of the front is in conflict with the long triangles
  along it.
- **On rounded input a long walk takes orientation tests behind the first
  filter.** On the rotated grid 509,052 of its 33.5 million `orient2d` calls
  get there, and stages B, Bx and C of the 1996 code decide 116,963, 248,055
  and 143,631 of them (stage D 403, which the library decides in its integer
  stage); the short walk on the 499,849 points of `delaunay2d_rotated_grid`
  has 88,801 such calls, nearly all of them exact zeros that stage Bx
  decides.
- **In space the walk changes how many orientation tests there are, 159 per
  point for 17, and not who decides them.** `orient3d` has no test in front
  of its filter, and the filter decides every call of both streams. So the
  long walk has one workload in space, to show that, and three in the plane,
  where the walk changes what a call costs.

**What the calls cost.** Measured on 8 December 2026 at commit `80c2ba5`
(the harness of this section, with the library of `main`), four fresh
processes of the 1996 code and four of the library in turn per compiler,
combined chunk by chunk (`tools/bench_suite.py --suite delaunay --runs 4
--impl reference,library --workload` with `uniform`, the three short-walk
streams below and the four long-walk ones); load average 4.4 to 7.3. CPU
cycles per call, 1996 code → this library. These are not rows of the
tables above: those are of the committed files, which are measured again
as a whole.

| predicate | calls | Apple clang 21 | GCC 16 | LLVM 22 |
|---|---|--:|--:|--:|
| `orient2d` | independent random points (`uniform`) | 34.21 → 4.21 (**8.1x**) | 44.09 → 4.22 (**10.4x**) | 34.15 → 4.21 (**8.1x**) |
| `orient2d` | `delaunay2d_uniform` (short walk) | 22.82 → 4.33 (**5.3x**) | 29.42 → 4.34 (**6.8x**) | 22.89 → 4.34 (**5.3x**) |
| `orient2d` | `delaunay2d_uniform_random_order` | 6.25 → 4.32 (**1.45x**) | 16.91 → 4.32 (**3.9x**) | 6.27 → 4.33 (**1.45x**) |
| `orient2d` | `delaunay2d_uniform_sorted_by_x` | 6.18 → 4.32 (**1.43x**) | 16.79 → 4.36 (**3.9x**) | 6.22 → 4.32 (**1.44x**) |
| `orient2d` | `delaunay2d_rotated_grid` (short walk) | 23.11 → 5.67 (**4.1x**) | 29.74 → 5.80 (**5.1x**) | 23.22 → 5.68 (**4.1x**) |
| `orient2d` | `delaunay2d_rotated_grid_random_order` | 7.39 → 5.74 (**1.29x**) | 18.16 → 5.81 (**3.1x**) | 7.44 → 5.77 (**1.29x**) |
| `incircle` | independent random points (`uniform`) | 15.25 → 11.84 (**1.29x**) | 39.67 → 12.02 (**3.3x**) | 15.30 → 11.92 (**1.28x**) |
| `incircle` | `delaunay2d_uniform` (short walk) | 15.30 → 11.90 (**1.29x**) | 31.15 → 12.09 (**2.6x**) | 15.35 → 11.96 (**1.28x**) |
| `incircle` | `delaunay2d_uniform_random_order` | 15.34 → 11.97 (**1.28x**) | 31.31 → 12.14 (**2.6x**) | 15.39 → 12.01 (**1.28x**) |
| `incircle` | `delaunay2d_uniform_sorted_by_x` | 15.29 → 11.90 (**1.29x**) | 35.34 → 12.09 (**2.9x**) | 15.35 → 11.94 (**1.29x**) |
| `incircle` | `delaunay2d_rotated_grid` (short walk) | 46.65 → 15.17 (**3.1x**) | 61.24 → 15.98 (**3.8x**) | 46.72 → 15.23 (**3.1x**) |
| `incircle` | `delaunay2d_rotated_grid_random_order` | 76.36 → 17.71 (**4.3x**) | 88.84 → 19.24 (**4.6x**) | 76.39 → 17.78 (**4.3x**) |
| `orient3d` | independent random points (`uniform`) | 13.58 → 11.05 (**1.23x**) | 39.79 → 11.06 (**3.6x**) | 13.61 → 11.06 (**1.23x**) |
| `orient3d` | `delaunay3d_uniform` (short walk) | 13.65 → 11.15 (**1.22x**) | 38.12 → 11.15 (**3.4x**) | 13.67 → 11.16 (**1.23x**) |
| `orient3d` | `delaunay3d_uniform_random_order` | 13.65 → 11.15 (**1.22x**) | 34.14 → 11.16 (**3.1x**) | 13.67 → 11.16 (**1.23x**) |
| `insphere` | independent random points (`uniform`) | 40.83 → 24.57 (**1.66x**) | 70.74 → 24.83 (**2.8x**) | 40.83 → 24.56 (**1.66x**) |
| `insphere` | `delaunay3d_uniform` (short walk) | 40.87 → 24.63 (**1.66x**) | 63.89 → 24.90 (**2.6x**) | 40.87 → 24.65 (**1.66x**) |
| `insphere` | `delaunay3d_uniform_random_order` | 40.88 → 24.64 (**1.66x**) | 63.96 → 24.92 (**2.6x**) | 40.90 → 24.66 (**1.66x**) |

- **With the clangs the 1996 `orient2d` costs 6.2 to 6.3 cycles on a long
  walk and the library 4.3: the library is 1.4x faster, where the short
  walk says 5.3x and independent points 8.1x.** The library is not faster
  there by doing less: on a long walk the 1996 code retires 38.2 to 38.5
  instructions per call and the library 40.0, the loop's included
  (**measured**). The 1996 source branches on the signs of its two products
  in front of its filter and on the filter's two comparisons behind them,
  and the library's first test has no branch of that kind; the sign test
  goes the same way on 97 calls of 100 here, where it decides 41 of 100 on
  the short walk and 44 on independent points. What the 1.9 cycles that are
  left between the two are was **not examined**.
  **With GCC it is 3.9x**: GCC's build of the 1996 `orient2d` costs 16.8 to
  16.9 cycles on a long walk, 29.4 on the short one and 44.1 on independent
  points, and the library 4.3 on all of them. So the answer to "how much
  faster is `orient2d` in a triangulation" is between 1.4x and 6.8x by the
  walk and the compiler, and no one of the rows is it.
- **On the rotated grid the long walk is 1.3x** with the clangs (7.4 cycles
  against 5.7) and 3.1x with GCC. One call in 66 leaves the first filter,
  for stages B, Bx and C of both implementations.
- **`orient3d` costs on the long walk what it costs on the short one**:
  13.7 → 11.2 with the clangs, and with them the in-circle and in-sphere
  tests of the three streams of uniform points cost what they cost on
  independent points, whichever order they come in. With GCC the library's
  rows are the same too (11.2, 12.1, 24.9), and the 1996 code's are not:
  its `orient3d` reads 34.1 cycles on the long walk, 38.1 on the short one
  and 39.8 on independent points, and its `incircle` 35.3 on the sweep
  where the other two orders read 31.2 and 31.3. Its filters branch on
  their input in GCC's build ([What the streams show](#what-the-streams-show)).
- **How the rows repeat.** Four processes per row. The run-to-run variation
  of the 108 numbers of the table is 0.01% to 1.86%, and 0.09% to 0.37% in
  the median of each of the six files. Twelve numbers vary by 1% or more,
  all of them the library's: five with GCC (its `orient2d` on the five
  streams, 1.08% to 1.86%), six with LLVM 22 (`orient2d` on three streams,
  `orient3d` on independent points and on the short walk, `incircle` on the
  short walk: 1.00% to 1.45%), one with Apple clang 21 (`incircle` on
  independent points, 1.08%). The fastest and the slowest of the four
  processes of a row are up to 4.1% apart for the library and up to 2.1%
  for the 1996 code, at the same retired instructions: a row of 4.3 cycles
  moves by a percent with four hundredths of a cycle, and the machine was
  at a load average of 4 to 7. Every chunk of every stream was kept by at
  least one process.

<!-- delaunay-long-walks:begin -->
The committed files have no long-walk stream: they were measured before the harness had `delaunay2d_uniform_random_order`, `delaunay2d_uniform_sorted_by_x`, `delaunay2d_rotated_grid_random_order` and `delaunay3d_uniform_random_order`. This table, and the rows of those streams in the tables above, are written when the files are measured again ([Regenerate](#regenerate)).
<!-- delaunay-long-walks:end -->

### Comparators on the streams

`bench_predicates --impl NAME --suite delaunay` replays the streams for a
comparator ([Comparators](#comparators); [comparators.md](comparators.md)
says what they are) as it does for the 1996 code and the library: the same
triangulation, the same calls in the same order, the same summing loop. One
command per compiler measures the four that the build downloads, in turn,
in the build directory that has them ([Regenerate](#regenerate)):
`tools/bench_suite.py --build-dir build-cmp-appleclang --suite delaunay
--impl indirect,geogram,cgal,geometric_predicates`, with one file per
comparator, `bench/results/delaunay-<comparator>-apple-m4-<compiler>.json`.
`tools/delaunay_table.py` writes the table at the end of this part from the
eight files of the two compilers; its columns of the 1996 code and of this
library are those of [Cycles per call](#cycles-per-call), which are of the
program without the comparators. The GMP rationals are not in it: they are
measured at a twentieth of the calls, and a triangulation of a twentieth of
the points is another stream.

**The signs come first, call by call.** The harness compares a
comparator's sum of signs over a stream with the reference's and records a
difference; two wrong signs of opposite kinds would leave a sum as it is.
So the census has an option for it: `delaunay_streams --comparators
indirect,geogram,cgal,geometric_predicates` gives every call of every
stream to each of them and compares the sign with the library's, by what
the comparator declares of itself (`tests/judge.h`: a symbolic
perturbation, an in-circle test that ignores the orientation of the
triangle, a precondition on the orientation). **Measured** at commit
`80c2ba5` with Apple clang 21 and with GCC 16 (8 December 2026; Apple
clang 21 judged the twelve streams of the short walk one commit earlier,
which differs in the size of the long walks only), the sixteen streams at
the sizes of this section, 183,111,611 calls:

| comparator | `orient2d` (109,517,747 calls) | `orient3d` (24,123,788) | `incircle` (25,959,032) | `insphere` (23,511,044) |
|---|---|---|---|---|
| Indirect_Predicates | the library's sign on every call | on every call | on every call | on every call |
| CGAL EPICK | on every call | on every call | on every call | on every call |
| GeometricPredicates | on every call | on every call | on every call | on every call |
| Geogram PCK | on every call | on every call | on 25,125,132; a perturbed sign on the 833,900 exact zeros | no call can be compared: all are outside its precondition |

- **No comparator returns a sign that is not the library's** on a call on
  which the two can be compared, with either compiler. That includes
  GeometricPredicates' `orient3d`, which returns wrong signs on other
  inputs ([comparators.md](comparators.md#exactness)): none of the
  coordinates of a triangulation here is of the kinds it is wrong on.
- **Every in-sphere test of a triangulation is outside the precondition of
  Geogram's `in_sphere_3d_SOS`.** The triangulator keeps its tetrahedra
  positive for the 1996 `orient3d` and asks the 1996 question about them;
  Geogram's function requires the other orientation
  ([comparators.md](comparators.md#sign-conventions-and-contracts)), and on
  these calls its answers mean nothing. No sign is compared and no sum
  (‡ in the table). What its column measures is what a call costs, which by
  that page does not depend on the orientation; it is not the cost of an
  answer to the triangulator's question, which with Geogram would need the
  tetrahedron in the other order.
- **Geogram's `in_circle_2d_SOS` breaks the ties** of cocircular points:
  833,900 of its 25,959,032 calls are exact zeros and get a nonzero sign,
  as declared. A triangulator that uses it builds another triangulation of a
  grid than the one of these streams, so its column too is the cost of the
  calls of this triangulation, not of its own (‡).

The test `bench.delaunay_comparators_smoke` does all of this at a small
scale in the CI legs that build the comparators: the census with every
comparator of the build, the GMP rationals among them, the measurement as
above with two processes, and the generator on the files.

**The condition of the numbers.** The streams are timed by the summing
loops of the standard suite, so what
[The registers of the summing loop](#the-registers-of-the-summing-loop)
says of a comparator's row holds here: the comparators' programs keep the
pointer in `x20` and the sum in `x22` (Apple clang 21) and the pointer in
`x19` and the sum in `x21` (GCC 16), registers of different pairs, which is
the condition of every table of this page; the files record it, and the
generator prints it under its table. What the other condition reads on a
stream was not measured. **Inferred** from the rows of the same functions on
independent points: where a first filter decides the calls, GCC's
Indirect_Predicates would read about 39 cycles for `incircle` and 60 for
`insphere` with the sum next to the pointer, where it reads 13.7 and 29.7
here (`delaunay2d_uniform`, `delaunay3d_uniform` and their long walks).

**Measured once** for this part, on 8 December 2026 at commit `80c2ba5`:
four fresh processes per comparator and compiler, combined chunk by chunk,
on `uniform`, three of the short-walk streams and the four long-walk ones
(`--workload`; the command above measures the whole suite). Load average
3.5 to 8.8, and 11.4 falling to 7.7 for Indirect_Predicates with Apple
clang 21, which was measured right behind a build. CPU cycles per call. The
columns of the 1996 code and of the library are those of the table of
[Long walks](#long-walks), measured in the same hour with the program
without the comparators. These are not rows of a generated table: the
committed files are measured as a whole.

**Apple clang 21**, CPU cycles per call:

| predicate | calls | 1996 | this library | Indirect_Predicates | Geogram PCK | CGAL EPICK | GeometricPredicates |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | independent random points (`uniform`) | 34.21 | 4.21 | **4.13** | 44.69 | 27.83 | 25.45 |
| `orient2d` | `delaunay2d_uniform` | 22.82 | 4.33 | **4.27** | 30.18 | 25.62 | 19.61 |
| `orient2d` | `delaunay2d_uniform_random_order` | 6.25 | 4.32 | **4.24** | 20.40 | 18.27 | 8.20 |
| `orient2d` | `delaunay2d_uniform_sorted_by_x` | 6.18 | 4.32 | **4.23** | 20.43 | 17.98 | 8.09 |
| `orient2d` | `delaunay2d_rotated_grid` | 23.11 | **5.67** | 5.86 | 33.80 | 37.61 | 20.75 |
| `orient2d` | `delaunay2d_rotated_grid_random_order` | 7.39 | 5.74 | **4.55** | 21.24 | 22.20 | 9.53 |
| `incircle` | independent random points (`uniform`) | 15.25 | 11.84 | 16.22 | 96.93‡ | 53.60 | **11.53** |
| `incircle` | `delaunay2d_uniform` | 15.30 | 11.90 | 16.10 | 92.09‡ | 37.99 | **11.32** |
| `incircle` | `delaunay2d_uniform_random_order` | 15.34 | 11.97 | 16.14 | 92.93‡ | 38.29 | **11.38** |
| `incircle` | `delaunay2d_uniform_sorted_by_x` | 15.29 | 11.90 | 16.10 | 87.94‡ | 46.31 | **11.32** |
| `incircle` | `delaunay2d_rotated_grid` | 46.65 | **15.17** | 330.6 | 1,074‡ | 96.90 | 39.23 |
| `incircle` | `delaunay2d_rotated_grid_random_order` | 76.36 | **17.71** | 409.9 | 1,247‡ | 119.4 | 66.68 |
| `orient3d` | independent random points (`uniform`) | 13.58 | **11.05** | 11.13 | 55.42 | 64.45 | 19.17 |
| `orient3d` | `delaunay3d_uniform` | 13.65 | **11.15** | 11.21 | 48.67 | 57.15 | 19.16 |
| `orient3d` | `delaunay3d_uniform_random_order` | 13.65 | **11.15** | 11.21 | 37.21 | 39.22 | 19.16 |
| `insphere` | independent random points (`uniform`) | 40.83 | **24.57** | 30.42 | 53.05‡ | 92.45 | 35.96 |
| `insphere` | `delaunay3d_uniform` | 40.87 | **24.63** | 30.01 | 46.79‡ | 85.09 | 35.99 |
| `insphere` | `delaunay3d_uniform_random_order` | 40.88 | **24.64** | 29.95 | 46.81‡ | 85.27 | 35.99 |

**GCC 16**, CPU cycles per call:

| predicate | calls | 1996 | this library | Indirect_Predicates | Geogram PCK | CGAL EPICK | GeometricPredicates |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | independent random points (`uniform`) | 44.09 | **4.22** | 5.01 | 40.63 | 29.40 | 25.49 |
| `orient2d` | `delaunay2d_uniform` | 29.42 | **4.34** | 4.99 | 27.63 | 26.42 | 19.95 |
| `orient2d` | `delaunay2d_uniform_random_order` | 16.91 | **4.32** | 4.77 | 17.92 | 19.06 | 10.00 |
| `orient2d` | `delaunay2d_uniform_sorted_by_x` | 16.79 | **4.36** | 4.76 | 18.06 | 18.72 | 9.88 |
| `orient2d` | `delaunay2d_rotated_grid` | 29.74 | **5.80** | 6.40 | 31.04 | 36.83 | 20.74 |
| `orient2d` | `delaunay2d_rotated_grid_random_order` | 18.16 | 5.81 | **5.30** | 18.73 | 22.40 | 11.12 |
| `incircle` | independent random points (`uniform`) | 39.67 | **12.02** | 13.64 | 81.51‡ | 38.49 | 16.48 |
| `incircle` | `delaunay2d_uniform` | 31.15 | **12.09** | 13.69 | 74.27‡ | 30.10 | 16.55 |
| `incircle` | `delaunay2d_uniform_random_order` | 31.31 | **12.14** | 13.74 | 74.34‡ | 31.03 | 16.58 |
| `incircle` | `delaunay2d_uniform_sorted_by_x` | 35.34 | **12.09** | 13.69 | 80.62‡ | 34.66 | 16.54 |
| `incircle` | `delaunay2d_rotated_grid` | 61.24 | **15.98** | 225.5 | 1,029‡ | 79.35 | 40.34 |
| `incircle` | `delaunay2d_rotated_grid_random_order` | 88.84 | **19.24** | 287.8 | 1,230‡ | 99.47 | 64.15 |
| `orient3d` | independent random points (`uniform`) | 39.79 | **11.06** | 11.16 | 54.38 | 60.91 | 15.23 |
| `orient3d` | `delaunay3d_uniform` | 38.12 | **11.15** | 11.21 | 49.21 | 51.98 | 15.29 |
| `orient3d` | `delaunay3d_uniform_random_order` | 34.14 | **11.16** | 11.19 | 34.27 | 34.81 | 15.29 |
| `insphere` | independent random points (`uniform`) | 70.74 | **24.83** | 29.68 | 55.89‡ | 80.82 | 33.90 |
| `insphere` | `delaunay3d_uniform` | 63.89 | **24.90** | 29.74 | 50.58‡ | 72.90 | 33.92 |
| `insphere` | `delaunay3d_uniform_random_order` | 63.96 | **24.92** | 29.76 | 50.19‡ | 72.86 | 33.94 |

‡ the comparator answers another question there (above): no sign is
compared. Bold: the fastest of the row among the others.

- **On the streams that a first filter decides the library is the fastest
  or within a few percent of it.** With GCC it is ahead on every one. With
  Apple clang two comparators are ahead on rows of uniform points, as they
  are on independent points ([comparators.md](comparators.md#speed)):
  Indirect_Predicates' `orient2d` by 2% on the short and on the long walk
  (4.23 to 4.27 cycles against 4.32 to 4.33), and GeometricPredicates'
  `incircle` by 5% (11.3 to 11.4 against 11.9 to 12.0).
- **On the long walk across the rotated grid Indirect_Predicates'
  `orient2d` is faster than the library with both compilers**: 4.55 cycles
  against 5.74 with Apple clang (1.26x) and 5.30 against 5.81 with GCC
  (1.10x). One call in 66 leaves the first filter there; the library sends
  it through its stages B and C, and Indirect_Predicates straight to one
  exact evaluation, which is the difference that the rows `stage_B`,
  `stage_Bx` and `stage_C` of the synthetic workloads have
  ([comparators.md](comparators.md#speed)). On the short walk across the
  same grid, where the calls behind the filter are exact zeros, the library
  is ahead by 3% and 10% (5.67 against 5.86, 5.80 against 6.40).
- **The comparators that branch on their input are cheaper on a walk than
  on independent points, as the 1996 code is.** With Apple clang, from
  independent points to the short walk to the long one, Geogram's
  `orient2d` takes 44.7, 30.2 and 20.4 cycles, CGAL's 27.8, 25.6 and 18.3,
  GeometricPredicates' 25.5, 19.6 and 8.2. So the library's `orient2d` is
  6.0x to 10.6x faster than these three on independent points and 1.9x to
  4.7x on a long walk.
- **In-circle tests of rounded points are where the comparators are far
  behind**: on the rotated grid the library takes 15 to 19 cycles, the
  best comparator 39 to 67 (GeometricPredicates), CGAL 79 to 119,
  Indirect_Predicates 226 to 410, Geogram more than 1,000.
- **How the rows repeat.** The run-to-run variation of the 144 numbers of
  the comparators is 0.13% to 0.29% in the median of each of the eight
  files. With Apple clang it is at most 1.15% (Indirect_Predicates'
  `insphere` on independent points). With GCC three rows of
  Indirect_Predicates' `orient2d` vary by 2.7% to 4.5% (the short walk and
  the two long walks of uniform points: this function has a second value
  in single processes, 5.0 cycles and 4.2, as on independent points,
  [comparators.md](comparators.md#speed)), one row of CGAL by 2.4% and two
  of Geogram by 1.5% and 2.0%; every other number varies by less than
  1.5%. Every sum of signs that is compared is the reference's, and no
  chunk of a stream was lost to every process.

<!-- delaunay-comparators:begin -->
No comparator has been measured on the streams in the committed files: the table is written when `bench/results/delaunay-<comparator>-apple-m4-<compiler>.json` exist ([Regenerate](#regenerate)).
<!-- delaunay-comparators:end -->

### What the streams show

Numbers are Apple clang's unless a compiler is named. LLVM 22 is within a
few percent of them; GCC differs where stated. Where a sentence quotes a row
that the note under the first table names (issue #141), it says so.

**In general position the first filter decides every call, and the library's
gain is the ratio of the two first filters.** On `uniform` and
`jittered_grid` not one of 29.5 million calls gets behind the first filter
(for `orient2d`: its sign test, which decides 41% to 44% of the calls, or its
filter), and on `clusters` 9,478 of 15.3 million do. A jitter of a thousandth
of the spacing puts a grid in general position; what makes tests nearly
degenerate is the rounding of the coordinates themselves (`rotated_grid`,
`circle`, `sphere`). On these streams the replayed calls cost the library
what independent random calls cost it (`jittered_grid` in space: 11.1 cycles
for `orient3d` and 24.6 for `insphere`, as on independent points), and the
library is 1.2x faster for `orient3d`, 1.3x for `incircle` and 1.7x for
`insphere`, as on `uniform` (GCC, whose build of the 1996 filters is slower:
3.4x, 2.6x and 2.5x).

**The 1996 code is cheaper on a real stream than on independent points where
it branches on its input.** Its `orient2d` costs 34 cycles on independent
points and 23 on the calls of a triangulation: the two branches of its sign
test are predictable along a walk. With GCC the same holds for its
`incircle` (40 and 31 to 32) and `insphere` (70 and 63 to 64). The library
has no such branch and costs the same on both, so its `orient2d` is 5.0x
faster on the stream where independent points say 8.1x (LLVM 22: 5.0x and
8.2x; GCC: 6.5x and 10.5x; the row of the stream is one of the note's, and
without what the note describes it is 5.3x: 22.8 cycles against 4.3). How
much cheaper depends on the walk, and the walk of these streams is short.
On the long-walk streams of the suite, where the sign test decides 3% of
the calls and not 41%, the 1996 `orient2d` costs 6.2 cycles, the library
4.3, and the library is 1.4x faster ([Long walks](#long-walks): a
measurement of 8 December 2026, not yet a row of the tables above).

**When each call has to wait for the one before, the gains are smaller.**
In latency mode the library's `orient2d` is 1.5x faster on the stream (1.9x
on independent points), its `incircle` 1.3x, its `orient3d` 1.2x and its
`insphere` 1.04x: 51.8 cycles against 53.7 on independent points (GCC:
1.69x, 1.31x, 1.45x and 1.44x). The first filters of the library do the same work in
fewer cycles when calls overlap; from arguments to result the way through a
filter is not much shorter than in the 1996 code, and for `insphere` it was
longer until the filter was written on pairs
([From arguments to result](#from-arguments-to-result)). What an
application gets depends on whether it can go on before it has the answer.

**Exact ties and near-ties are decided by stages B and Bx of the 1996 code;
stage D almost never decides.** On the integer grid 22% of the `incircle`,
30% of the `insphere`, 25% of the `orient3d` and 11% of the `orient2d` calls
are exact zeros. The coordinate differences of nearby points are exact, so
the 1996 code decides them in B or Bx; the library decides them in the first
tier of its integer stage: 133 cycles against 38 per `incircle` call (3.5x),
351 against 101 per `insphere` call (3.5x), 70.5 against 44.5 per `orient3d`
call (1.6x). Rounded input is where the 1996 code is slow, because there B and Bx
work on expansions of full length: `insphere` costs it 2,123 cycles per call
on the rotated grid (34% of the calls behind the first filter) and 6,691 on
the sphere (92%), and the library 110 and 197, which is 19x and 34x. Of the
71.5 million calls of the twelve triangulations, 9,396 are decided by stage C
of the 1996 code and 1,068 by stage D: the "hardest cases" of the chart in
the README weigh nothing here.

**The first two tiers of the integer stage are enough.** A call that the
first filter leaves open is at most 65 bits wide, on `clusters` at most 105.
The integer stage decides 3,609,236 calls, 3,604,108 of them in its first
tier and 5,128 in its second. No call of any stream reaches a wider tier,
the wide tier, or the library's own stages B to D of `orient3d`, `incircle`
and `insphere`. (`orient2d` keeps its stages B and C in front of the integer
stage; they decide 149,813 calls, the integer stage 117, stage D none.)

**How much of a triangulation the predicates are.** In the plane and in
general position (`uniform`, `jittered_grid`, `clusters`) they are 23% to 25%
of the time with the 1996 code and 15% to 17% with the library (GCC: 24% to
26% and 17% to 18%), and the whole triangulation is 1.11x faster (GCC:
1.10x). In space they are 22% to 30% with the 1996 code and 18% to 20% with
the library. These shares grow when other programs compete for the caches:
up to 31% and 24% were measured in the plane (see [Limits](#limits)). With
ties the predicates dominate: 55% of the triangulation of the integer grid
in the plane and 74% in space with the 1996 code (the library makes the
whole triangulation 1.61x and 2.03x faster), and 94% and 97% of the rotated
grid and the sphere in space, which the library triangulates 9.0x and 16.1x
faster and where its predicates are still half of the time.

**In space and in general position the library makes this triangulator a
twentieth faster with clang, and it did not before its `insphere` filter was
rewritten.** `uniform` and `jittered_grid` take 1.05x fewer cycles with the
library (LLVM 22 the same; these numbers vary by 1% to 2% from run to
run),
where the replayed `insphere` calls are 1.7x faster. The replay measures
throughput. When each call waits for the result of the one before, the
library's `insphere` filter takes 51.8 cycles against 53.7, and the
triangulator takes a branch on every in-sphere result, so its calls overlap
less than those of the replay loop (how much less was not measured). Inside
the triangulation a predicate call costs 27.2 cycles with the 1996 code and
21.2 with the library (LLVM 22: 27.3 and 21.1). With GCC, whose build of the
1996 filter is slower both ways (64.0 against 24.9 for the replayed calls,
80.5 against 51.9 from arguments to result), a call costs 36.4 and 22.4 and
the triangulation is 1.12x faster. What the library gains in an application
on input without ties is therefore between what its filters gain from
arguments to result and the ratio of the first filters, depending on how
the application uses the results.

**Before that change** (issue #89;
[From arguments to result](#from-arguments-to-result)) the tables of this
section, measured on 2 December 2026, had `uniform` and `jittered_grid` in
space at 0.99x with Apple clang and 1.00x with LLVM 22: the replayed
`insphere` calls were 1.3x faster, but from arguments to result the
library's filter took 55.2 cycles against 53.7, and a predicate call inside
the triangulation cost 28.7 cycles with the library against 27.6 with the
1996 code. What the change did, by `tools/compare_revs.py` between the two
revisions, CPU cycles, Apple clang 21 / LLVM 22 / GCC 16 (the intervals and
the other rows are under
[From arguments to result](#from-arguments-to-result)):

| `delaunay3d_uniform` | the library before | the library after |
|---|--:|--:|
| `insphere`, replayed calls (throughput) | 31.8 / 31.9 / 32.9 | 24.6 / 24.6 / 24.9 |
| `insphere`, each call waiting for the one before | 55.7 / 55.9 / 59.2 | 51.6 / 51.6 / 52.0 |
| whole triangulation, per inserted point | 7,288 / 7,262 / 7,392 | 6,867 / 6,923 / 7,050 |

and the library after the change against the 1996 code, in comparisons of
their own (other rounds than those above, which is why the library's
numbers are not the same to the last digit):

| `delaunay3d_uniform` | the 1996 code | the library after |
|---|--:|--:|
| `insphere`, each call waiting for the one before | 53.9 / 54.1 / 76.2 | 51.6 / 51.7 / 52.1 |
| whole triangulation, per inserted point | 7,276 / 7,266 / 7,888 | 6,919 / 6,890 / 7,102 |

The tables of this section, measured since, agree with those comparisons:
the replayed `insphere` calls of `delaunay3d_uniform` read 24.6, 24.6 and
24.9 cycles, and the whole triangulation takes 0.95 times the cycles of the
1996 code with Apple clang (6,839 against 7,196) and 0.89 with GCC (7,046
against 7,876). `orient3d` (17 of the 60 predicate calls per point) is
unchanged with the clangs.

### Limits

- **One algorithm, one implementation.** The streams are those of an
  incremental triangulator with a walk, written for this purpose and not
  tuned like a production mesher. Another algorithm asks other questions,
  and a triangulator whose own work is cheaper or dearer has another share
  of predicates. **A second algorithm (a sweep, divide and conquer) was
  considered and is not in the suite.** It would be a second triangulator
  of the size of the first, to be written here (no third-party code is
  copied into the repository) and validated like the first, for one thing
  that the predicates would see of it: another mixture of calls. The
  insertion orders vary that mixture with the triangulator that is
  validated, from 9 to 336 orientation tests per point and from 9 to 24
  in-circle tests ([Long walks](#long-walks); the points sorted by x are
  inserted as a sweep inserts them), and what a call costs follows from who
  decides it, which the census counts for every stream. What an algorithm
  without a walk and without a search of the conflicts would add is not
  known, and is not claimed.
- **The walk.** The tables above are of an insertion order whose
  consecutive points are neighbours; what they say about the orientation
  tests belongs to that order. The four long-walk workloads are in the suite
  for it ([Long walks](#long-walks)), measured once and not yet in the
  committed files: until those are measured again, the tables above have no
  long-walk row. The three long walks of the plane cross the triangulation
  of 100,000 points; a walk that is long for another reason (a point
  location structure that starts far away, a mesh refinement that jumps)
  was not measured.
- **Size, and where the points come from.** Up to 500,000 points in the
  plane and 100,000 in space, from generators. Larger triangulations spend
  more of their time waiting for memory, and the share of the predicates is
  then smaller than here. **Sizes beyond 500,000 points and point sets from
  applications were considered and are not in the suite.** A replayed
  stream costs a byte of memory per call for the stream and for its warm-up
  stream: with the short walk that is nothing, and with a long walk it is
  what limits the size (a process of the suite needs 534 MB with the long
  walks at 100,000 points and 681 MB at 200,000). What the size changes
  about a call is the walk: with the short walk the calls per point and
  who decides them do not depend on the number of points, and with the
  long walk 200,000 points make 473 `orient2d` calls per point where
  100,000 make 336, which one process of each read as 5.97 and 6.25 cycles
  for the 1996 code and 4.38 and 4.35 for the library. A point set of an
  application would be a file of megabytes with a license of its own in a
  repository whose inputs are generators that every platform computes bit
  for bit; what such points do to the predicates is their degeneracy
  (aligned, rounded, clustered, on a surface), which the six families model
  one at a time and the census counts. Whether an application's mixture of
  them is one of these was not examined.
- **A busy machine.** The files were measured on the shared Apple M4 at a
  load average of 2.5 to 9 (7 December 2026; those they replace, of 2
  December, at 5 to 28). The replayed calls do not mind (run-to-run
  variation at most 0.7% in the median over the benchmarks of a file).
  Whole triangulations do, those of the two largest random point sets in
  the plane most, and the load average does not say when. The whole
  triangulations were measured twice on 7 December. The first files, at a
  load average of 4.9 to 7.2, read `delaunay2d_uniform` and
  `delaunay2d_clusters` 2.2% to 4.9% higher than the files here with
  LLVM 22, 0.7% to 2.5% with Apple clang and 0.7% to 1.5% with GCC, with
  the 1996 code, the library and no predicate alike; single runs of ten
  were 18% above their median (24% with no predicate), and the cycles per
  call inside those two triangulations came out at 19.5 and 20.9 with the
  1996 code where the files here have 17.7 and 18.4 (LLVM 22). A review
  that measured again found it, and the files here are of the same
  evening, from sessions at a load average of 2.0 to 5.5: one with Apple
  clang, with which the review's own measurement agrees within 0.4% on
  these two triangulations, two with LLVM 22 and three with GCC, which
  agree with each other within 0.9% on every row but one (the
  triangulation of the sphere with no predicate and LLVM 22, 1.9%). One
  session per compiler is committed. In it the two triangulations vary by
  0.2% to 1.7% between the ten runs of an implementation, where the median
  over the twelve triangulations is 0.4% to 1.5%: in each of the six
  sessions one or two of these six rows have one run of ten that is 5% to
  8% above the median of its row. Against the
  files of 2 December the rows whose code is the same, those of the 1996
  code and of the triangulator alone, read within 0.9% with Apple clang,
  1.9% with LLVM 22 and 1.7% with GCC; with the 1996 code the two
  triangulations read 1.9% less with LLVM 22 and 1.0% to 1.2% less with
  GCC, whose files of 2 December were measured at a load average of 22 to
  28. In an earlier session
  still, that of this section's first Apple clang files (load 16 to 21),
  those two took 14% to 17% more cycles per point than in the files of 2
  December, with either implementation (1,545 against 1,345 for the 1996
  code on `uniform`), and 6% to 7% more with no predicate. The shares of
  the predicates were then 30% and 31% instead of 24% and 25% with the 1996
  code and 22% and 24% instead of 16% and 17% with the library, and a call
  inside cost 26 to 27 cycles with the 1996 code and 18 to 19 with the
  library instead of 18 to 19 and 11. The other ten triangulations were
  within 5%, and the ratio of the two implementations within 0.02 (0.1
  where it is above 8). At a load of 32 to 55, latency measurements of five
  runs each read three of the eight Delaunay rows of Apple clang 1.5% to
  3.3% high (two of them with interpolated chunks) and those of GCC within
  0.2%, and `bench_suite.py` refused the one of LLVM 22 (too many runs
  disturbed). The harness also reads the counters at up to 4096 chunk
  boundaries of a triangulation; what that costs the triangulation was not
  measured.
- **`orient2d` and where the linker puts it.** The library's `orient2d`
  takes 4.2 cycles on `uniform` in the binaries of these files and of the
  standard results above (4.1 to 4.2 in those of 2 December, whose summing
  loop had an instruction less with the clangs:
  [The timed loops](#the-timed-loops)). In the Apple clang binary of this
  section's first files it took 5.0, and every `orient2d` ratio of that
  column was lower (6.8x on independent points, 4.5x on the stream). The
  object code was the same: there the entry of the function was the last
  instruction of a 64-byte line, in the binary of 2 December it lay one
  instruction earlier. A build of the same
  sources with every function aligned to 64 bytes (`-falign-functions=64`),
  run in turn with that one by `compare_revs.py`, took 4.12 cycles where
  that one took 5.01 (ratio 0.821, 95% interval 0.821 to 0.823), 5.45
  instead of 6.17 on `mix_easy`, and the same for the other three
  predicates. Where the entry lies in its line is not the condition: an
  LLVM 22 binary whose entry is the last instruction of a line takes 4.1
  cycles. The condition was found afterwards ([Link placement](#link-placement)):
  a 4 KiB boundary lay 68 bytes behind that entry and cut the 28
  instructions of the first test into 17 and 11. When these files were
  measured nothing in the build decided which of the two a binary got.
  Since then `shewchuk_orient2d()`, and only that function, starts on a
  64-byte boundary. A link can still put a 4 KiB boundary inside its first
  test, but only 64 bytes behind the entry, which cuts the test into 16
  instructions and 12 and costs nothing.
- **Latency on this processor.** The first latency files of this section
  were measured with the inputs stored back to back. The processor then let
  the calls overlap in some rows and not in others (see
  [Latency mode](#latency-mode)): the library's `orient2d` read 7.6 to 20.8
  cycles depending on the compiler and the session where it takes 23.6 to
  24.7, its `incircle` 17 to 33 where it takes 35 to 37 (35 to 40 before
  GCC's filter got its estimate first), and the 1996 `insphere` 43 to 46
  with the clangs where it takes 54, which made the library's filter look
  slower than the 1996 code's. Those files were replaced on 2 December, by
  files that were measured twice in full, 68 minutes apart, with the
  binaries of two revisions and at a load of 15 and of 6: 46 of the 48 rows
  agreed within 0.3%, the other two within 1.3%. Against those, the files
  here read the rows whose code is the same within 1.8% but for the three
  stream rows of the note above (issue #141). Only the Apple M4
  was examined: on another processor the check of the mode tells whether its
  calls overlap, not why.
- **No predicate is not no call.** The triangulation with `--impl recorded`
  still calls a function that returns a recorded sign, and it never reads
  the coordinates; the share of the predicates includes reading them.
- **The tables are of the Apple M4.** On x86-64 the suite can be measured
  on hosted runners since the workflow of [x86-64](#x86-64) takes a suite
  and a list of workloads (`gh workflow run bench.yml -f suite=delaunay -f
  workloads=...`; [Reproducing](#reproducing)): ratios of wall-clock times
  in interleaved rounds, as for the standard suite. One run of it, on 8
  December 2026 (run 47969817392, commit `89c6c56`; `uniform`, three
  short-walk streams and the four long walks; its files are not committed
  and no table is made of them), read the library's `orient2d` on the two
  long walks of uniform points 2.3x to 2.6x faster than the 1996 code on an
  AMD EPYC 7763 (clang 21 and GCC 15, for baseline x86-64 and for
  x86-64-v3; six rounds, wall-clock time), where the short walk read 3.6x
  to 3.8x and independent points 5.7x to 7.3x. On the arm64 runners of that
  run (Neoverse-N2, in cycles, ten and eleven rounds) it read 1.08x with
  clang 21 and 1.55x with GCC 15 on the long walks, 1.9x and 2.2x on the
  short one and 3.3x and 3.9x on independent points. The library is slower
  on no row of the run; the smallest ratio is 1.06 [1.04, 1.09], the long
  walk across the rotated grid on arm64 with clang. So the long walk is
  where the library gains least on each of the three machines, and how
  little depends on the processor and on what the compiler made of the 1996
  code: 1.4x on the M4 with the clangs is neither the smallest nor the
  largest of what was measured.

### Regenerate

```sh
B=build-bench-appleclang; T=apple-m4-appleclang-21   # per compiler, as in "The baseline"
tools/bench_suite.py --build-dir $B --suite delaunay --runs 10 \
  --impl reference,library --out "bench/results/delaunay-{impl}-$T.json"
tools/bench_suite.py --build-dir $B --suite delaunay --runs 10 --latency \
  --impl reference,library --workload uniform,delaunay2d_uniform,delaunay3d_uniform \
  --out "bench/results/delaunay-latency-{impl}-$T.json"
tools/bench_suite.py --build-dir $B --suite delaunay --end-to-end --runs 10 \
  --impl reference,library,recorded --out "bench/results/delaunay-end-to-end-{impl}-$T.json"
$B/bench/delaunay_streams --oracle-every 16 \
  --out bench/results/delaunay-streams.json   # once: the same from every compiler

# The comparators on the streams: in the build directories that have them
# ("Comparators"), with Apple clang 21 and GCC 16
C=build-cmp-appleclang; T=apple-m4-appleclang-21
tools/bench_suite.py --build-dir $C --suite delaunay --runs 10 \
  --impl indirect,geogram,cgal,geometric_predicates \
  --out "bench/results/delaunay-{impl}-$T.json"
$C/bench/delaunay_streams --comparators indirect,geogram,cgal,geometric_predicates \
  --out /dev/null   # every sign of theirs against the library's: no file is kept

tools/delaunay_table.py
```

Every command measures the long-walk workloads with the twelve streams: they
are rows of the suite ([Long walks](#long-walks)). A pass of the replayed
calls takes about three quarters of a minute and up to 540 MB of memory (two
triangulations, a byte per call of each, and a batch of chunks are alive at
a time; half a minute and 400 MB before the suite had the long walks), a
pass of the whole triangulations a few seconds. The test
`bench.delaunay_table` fails if the tables and generated sentences of this
section and the files disagree, if the timed files and the census describe
different streams, if the census records a call on which the signs differ,
or if a latency file comes from runs that did not check that their calls
cannot overlap. `tools/delaunay_table.py` names what it stops for: a timed
file that lacks a stream of the census, or has one that the census lacks (a
file of a harness before the long walks next to one behind them, or a file
of a selection of workloads), and comparators' files of some comparators or
of one compiler only. Files that have no long-walk stream at all, and no
file of a comparator, are what a harness before these rows wrote: the tool
then writes the tables without them, says so in the two parts above and
prints a note; `bench.delaunay_table_unit` holds each of these cases on
made-up files. `tools/compare_revs.py --suite delaunay` (with `--end-to-end`
for whole triangulations) compares two revisions on these workloads the way
it does on the synthetic ones, and `build/bench/delaunay_validate` validates
the sixteen triangulations at these sizes with the exact oracle
([testing.md](testing.md#what-the-triangulation-tests-cover)).

## The sign-returning functions

`shewchuk_<name>_sign()` is the predicate followed by a conversion of its
value to an int (`sign_of_result()` in `src/predicates.cpp`). What that
conversion costs depends on what the caller does with the int, so the
harness measures the four functions, as the implementation `library_sign`,
in three ways. None of them is part of the standard suite: a run measures
them only when it is asked to. The first two are in committed result files
of their own ([What the two forms cost](#what-the-two-forms-cost)); the
whole triangulations are not.

1. **The sign as a number** (`--impl library_sign`). The timed loop adds up
   the ints the functions return, with no comparison of its own. The loop of
   the standard suite does the same for the value-returning functions: it
   takes the sign of each double with two comparisons and no branch.
2. **A caller that branches on the sign** (`--use branch`). The loop appends
   the number of a call with a positive result to one list and of a call with
   a negative result to another, and does nothing for a zero. The two sides
   store to different memory, so the compilers keep the branch (read in the
   object code of the three compilers: `cmp w0, #1; b.ge`, `tbz w0, #31`
   with the two clangs, `cmp w0, #0; b.gt; b.eq` with GCC). With
   `--impl library_sign` the branch is on the returned int; with any other
   implementation (`--impl library --use branch`) it is on `value > 0.0`,
   which is what a caller of the value-returning function writes.
3. **Whole triangulations** (`--suite delaunay --end-to-end --impl
   library_sign`). The triangulator of [Realistic call
   streams](#realistic-call-streams) takes its predicates from the
   sign-returning functions and compares the ints with zero where it
   compares doubles with zero otherwise (`bench/sign_delaunay.h`; the same
   source, instantiated for another table of functions).

```sh
build/bench/bench_predicates --impl library_sign --workload uniform,mix_grid
build/bench/bench_predicates --impl library_sign --use branch --workload uniform,mix_grid
build/bench/bench_predicates --impl library --use branch --workload uniform,mix_grid
build/bench/bench_predicates --impl library_sign --suite delaunay --end-to-end
tools/compare_revs.py REV_A REV_B --impl-a library_sign --impl-b library_sign --use branch
```

In every loop the sum of the signs is compared with the 1996 code's, as in
the standard suite, and a triangulation with the recorded one. `--latency`
has no such loop and is refused with `library_sign` and with `--use branch`.

### What the two forms cost

The four sign-returning functions and the four value-returning ones in the
two loops, on `uniform` and `mix_grid`, from committed files: the programs,
the commit and the session of the standard results of
[The baseline](#the-baseline). `tools/sign_table.py` writes the table, and
the test `bench.sign_table` fails if the table and the files disagree, if a
file was not measured as its name says, or if the files are not all of one
revision, of an unmodified checkout and of one number of processes (the
line above the table has that number from the files).

<!-- sign-table:begin -->
CPU cycles per call, medians of 10 fresh processes, revision `5a51fb1`, load average 3.1 to 5.8. In parentheses: the sign form over the value form in the same loop.

| compiler | predicate | workload | value form, summed | sign form, summed | value form, branched on | sign form, branched on |
|---|---|---|--:|--:|--:|--:|
| Apple clang 21 | `orient2d` | `uniform` | 4.21 | 5.01 (1.19x) | 21.64 | 23.02 (1.064x) |
| Apple clang 21 | `orient2d` | `mix_grid` | 8.46 | 8.99 (1.06x) | 24.17 | 25.47 (1.053x) |
| Apple clang 21 | `orient3d` | `uniform` | 11.03 | 11.12 (1.01x) | 30.60 | 32.07 (1.048x) |
| Apple clang 21 | `orient3d` | `mix_grid` | 21.24 | 21.55 (1.01x) | 38.49 | 40.01 (1.039x) |
| Apple clang 21 | `incircle` | `uniform` | 11.84 | 12.07 (1.02x) | 31.42 | 32.64 (1.039x) |
| Apple clang 21 | `incircle` | `mix_grid` | 20.72 | 20.75 (1.00x) | 38.21 | 39.40 (1.031x) |
| Apple clang 21 | `insphere` | `uniform` | 24.55 | 24.57 (1.00x) | 46.65 | 48.84 (1.047x) |
| Apple clang 21 | `insphere` | `mix_grid` | 42.47 | 42.51 (1.00x) | 63.06 | 64.87 (1.029x) |
| LLVM 22 | `orient2d` | `uniform` | 4.21 | 5.01 (1.19x) | 21.63 | 23.04 (1.065x) |
| LLVM 22 | `orient2d` | `mix_grid` | 8.50 | 8.99 (1.06x) | 24.17 | 25.47 (1.054x) |
| LLVM 22 | `orient3d` | `uniform` | 11.03 | 11.13 (1.01x) | 30.61 | 32.10 (1.049x) |
| LLVM 22 | `orient3d` | `mix_grid` | 21.50 | 21.99 (1.02x) | 38.74 | 40.50 (1.046x) |
| LLVM 22 | `incircle` | `uniform` | 11.86 | 12.07 (1.02x) | 31.42 | 32.64 (1.039x) |
| LLVM 22 | `incircle` | `mix_grid` | 20.51 | 20.60 (1.00x) | 38.07 | 39.29 (1.032x) |
| LLVM 22 | `insphere` | `uniform` | 24.57 | 24.66 (1.00x) | 46.62 | 48.82 (1.047x) |
| LLVM 22 | `insphere` | `mix_grid` | 42.88 | 42.95 (1.00x) | 63.36 | 65.43 (1.033x) |
| GCC 16 | `orient2d` | `uniform` | 4.21 | 4.15 (0.99x) | 23.43 | 22.69 (0.968x) |
| GCC 16 | `orient2d` | `mix_grid` | 8.94 | 8.97 (1.00x) | 25.73 | 25.32 (0.984x) |
| GCC 16 | `orient3d` | `uniform` | 11.04 | 11.35 (1.03x) | 31.89 | 32.90 (1.032x) |
| GCC 16 | `orient3d` | `mix_grid` | 21.45 | 22.21 (1.04x) | 40.04 | 41.27 (1.031x) |
| GCC 16 | `incircle` | `uniform` | 12.01 | 13.19 (1.10x) | 32.35 | 33.84 (1.046x) |
| GCC 16 | `incircle` | `mix_grid` | 21.38 | 22.22 (1.04x) | 39.48 | 41.10 (1.041x) |
| GCC 16 | `insphere` | `uniform` | 24.82 | 25.27 (1.02x) | 47.32 | 47.59 (1.006x) |
| GCC 16 | `insphere` | `mix_grid` | 45.29 | 45.59 (1.01x) | 66.17 | 66.40 (1.003x) |
<!-- sign-table:end -->

- **Summed**, the sign form costs what the value form costs where the
  function calls its predicate, which the three of the clangs do: 0.0 to
  0.2 cycles more on `uniform` (11.12 against 11.03, 12.07 against 11.84,
  24.57 against 24.55 with Apple clang). The clangs'
  `shewchuk_orient2d_sign()`, which has the first test in it, takes 0.8
  cycles more than the value form (5.01 against 4.21). With GCC, which has
  the first filter of every predicate inside its sign-returning function:
  no more for `orient2d` (4.15 against 4.21), 0.3 cycles for `orient3d`,
  0.5 for `insphere` and 1.2 for `incircle` (13.19 against 12.01). The two
  summing loops are not one loop: that of the standard suite has eight
  instructions behind its call, with which the first test of `orient2d`
  reads a tenth of a cycle more than with seven
  ([The timed loops](#the-timed-loops)), and that of the sign form has four
  with the clangs and three with GCC and was not looked at for it.
- **Branched on**, the value form is the cheaper one with the two clangs,
  by 2.8% to 6.1% on these eight rows. With GCC it is cheaper by 0.3% to
  4.4% for `orient3d`, `incircle` and `insphere`, and for `orient2d` the
  sign form is, by 3.2% on `uniform` and 1.6% on `mix_grid`.
- **These are the numbers of the programs as they are linked.** A caller
  that branches on the sign of `insphere` reads a cycle less at one
  placement of the library in eight, and LLVM 22's branching loops read
  more at two of their 16 places (both below, and under
  [What the harness reads now](#what-the-harness-reads-now)); neither was
  scanned again for this table.

Regenerate, per compiler as in [The baseline](#the-baseline):

```sh
B=build-bench-appleclang; T=apple-m4-appleclang-21
tools/bench_suite.py --build-dir $B --impl library_sign --runs 10 --workload uniform,mix_grid \
  --out bench/results/library_sign-$T.json
tools/bench_suite.py --build-dir $B --impl library_sign,library --use branch --runs 10 \
  --workload uniform,mix_grid --out "bench/results/{impl}-branch-$T.json"
tools/sign_table.py
```

### What the conversion cost, and what it costs

Until issue #107 the conversion was a chain, `if (value > 0.0) return 1;
if (value < 0.0) return -1; ...`, and the compilers made conditional branches
on the sign of the result of it: GCC 16 in all four functions, Apple clang
21 and LLVM 22 in `shewchuk_orient2d_sign()`, into which they inline the
predicate (in the other three they call the predicate and select). On
random input that branch is a coin toss. CPU cycles per call on the Apple
M4, before and after the conversion was rewritten: one program, built
with the source of `main` for the library and with the library as it is
now, so that the timed loops are the same code at the same addresses on
both sides (with the two clangs the two programs differ in nothing but the
bytes of the four functions; `tools/compare_revs.py`, 12 rounds; the ratio
in parentheses; bold: faster by [the acceptance rule](#the-acceptance-rule)).
Measured on 4 December 2026, with the first filter of `insphere` of issue
#89 in the library on both sides, which is why the `insphere` rows are
lower than in the first versions of this table. It is the record of what
the change of the conversion did, measured with the harness of that day,
whose loops had no place of their own. What the functions of the library
as it is cost with the harness as it is, is the table of
[What the two forms cost](#what-the-two-forms-cost), and the two differ
where the loops do: the value form in the summing loop reads 4.21 there
for `orient2d` with the three compilers, GCC's sign form 4.15 where this
table has 4.26, and the branching loops 0.2 to 0.5 cycles less for the
sign form of `orient2d`.

| compiler | predicate | workload | value form, summed | sign form, summed: before → after | sign form, branched on: before → after |
|---|---|---|--:|--:|--:|
| Apple clang 21 | `orient2d` | `uniform` | 4.11 | 22.83 → **5.01** (0.22x) | 23.54 → 23.39 (0.994x) |
| Apple clang 21 | `orient2d` | `mix_grid` | 8.45 | 25.35 → **9.04** (0.36x) | 25.98 → 25.78 (0.992x) |
| Apple clang 21 | `orient3d` | `uniform` | 11.04 | 11.33 → 11.14 (0.99x) | 32.81 → 32.29 (0.985x) |
| Apple clang 21 | `orient3d` | `mix_grid` | 21.44 | 21.54 → 21.53 (1.00x) | 40.63 → 40.14 (0.988x) |
| Apple clang 21 | `incircle` | `uniform` | 11.86 | 12.47 → **12.07** (0.97x) | 33.32 → 32.92 (0.987x) |
| Apple clang 21 | `incircle` | `mix_grid` | 20.47 | 20.84 → 20.74 (0.99x) | 40.11 → 39.68 (0.989x) |
| Apple clang 21 | `insphere` | `uniform` | 24.52 | 24.70 → 24.63 (1.00x) | 48.45 → 48.25 (0.996x) |
| Apple clang 21 | `insphere` | `mix_grid` | 42.53 | 42.56 → 42.59 (1.00x) | 64.90 → 64.72 (0.998x) |
| LLVM 22 | `orient2d` | `uniform` | 4.11 | 22.83 → **5.01** (0.22x) | 23.54 → 23.56 (1.000x) |
| LLVM 22 | `orient2d` | `mix_grid` | 8.47 | 25.34 → **8.99** (0.35x) | 25.97 → 25.85 (0.996x) |
| LLVM 22 | `orient3d` | `uniform` | 11.04 | 11.13 → 11.13 (1.00x) | 32.74 → 32.37 (0.989x) |
| LLVM 22 | `orient3d` | `mix_grid` | 21.73 | 22.00 → 21.97 (1.00x) | 41.10 → 40.70 (0.991x) |
| LLVM 22 | `incircle` | `uniform` | 11.86 | 12.07 → 12.07 (1.00x) | 33.17 → 32.93 (0.993x) |
| LLVM 22 | `incircle` | `mix_grid` | 20.47 | 20.75 → 20.71 (1.00x) | 39.78 → 39.42 (0.991x) |
| LLVM 22 | `insphere` | `uniform` | 24.53 | 24.70 → 24.63 (1.00x) | 49.74 → 49.46 (0.994x) |
| LLVM 22 | `insphere` | `mix_grid` | 42.76 | 43.11 → 42.93 (1.00x) | 65.77 → 65.50 (0.996x) |
| GCC 16 | `orient2d` | `uniform` | 4.31 | 23.03 → **4.26** (0.19x) | 23.54 → 23.14 (0.983x) |
| GCC 16 | `orient2d` | `mix_grid` | 8.96 | 25.25 → **8.90** (0.35x) | 26.01 → 25.53 (0.981x) |
| GCC 16 | `orient3d` | `uniform` | 11.04 | 33.16 → **11.33** (0.34x) | 33.34 → 32.94 (0.988x) |
| GCC 16 | `orient3d` | `mix_grid` | 21.46 | 41.26 → **22.26** (0.54x) | 41.53 → 41.29 (0.994x) |
| GCC 16 | `incircle` | `uniform` | 12.08 | 33.56 → **13.19** (0.39x) | 33.87 → 33.90 (1.001x) |
| GCC 16 | `incircle` | `mix_grid` | 21.43 | 40.74 → **22.29** (0.55x) | 41.22 → 41.20 (0.999x) |
| GCC 16 | `insphere` | `uniform` | 24.81 | 47.72 → **25.31** (0.53x) | 47.87 → 47.56 (0.993x) |
| GCC 16 | `insphere` | `mix_grid` | 45.19 | 66.37 → **45.74** (0.69x) | 66.43 → 66.32 (0.999x) |

"Value form, summed" is the standard suite's number for
`shewchuk_<name>()`, for comparison.

- **In the summing loop the branch was most of the call.**
  `shewchuk_orient2d_sign()` took 22.83 cycles on `uniform` with Apple
  clang where the predicate takes 4.11, and takes 5.01 now: 17.82 cycles
  per call, about three quarters of the call, were mispredictions. With
  GCC, which had the branch in all four functions, the four take 23.03,
  33.16, 33.56 and 47.72 cycles before and 4.26, 11.33, 13.19 and 25.31
  after. What the sign-returning form costs above the value-returning one
  in this loop now: 0.1 to 0.2 cycles where the function calls its
  predicate (the three of clang: 11.14 against 11.04, 12.07 against 11.86,
  24.63 against 24.52 with Apple clang), which is a second call, the
  conversion and a second return; 0.9 cycles for clang's
  `shewchuk_orient2d_sign()` (5.01 against 4.11), which is the first test
  and the conversion in one function of 36 instructions, three
  [runs of instructions](#link-placement) where the first test alone is
  two; and with GCC, which has the first filter of every predicate inside
  its sign-returning function (that of `insphere` since the filter of
  issue #89 and this conversion: on `main` GCC 16 still calls there),
  nothing for `orient2d` (4.26, 4.31), 0.3 cycles for `orient3d`, 0.5 for
  `insphere` and 1.1 for `incircle` (13.19 against 12.08).
- **Not all of a number was the library's**, and the table above was
  measured while that was so. The timed loops of `bench/sign_kernel.cpp`
  had no place of their own then, like the loop of the standard suite
  (issue #106), and where the linker put them was part of what they read.
  They have one now, and no link can put a 4 KiB boundary into one of
  them ([The harness's own placement](#the-harnesss-own-placement), which
  has the scans of the loops before and after). The column of the value
  form is of the loop of the standard suite as it was, too: that loop
  has one instruction more behind its call now, with which the first
  test of `orient2d` reads 4.21 with the three compilers where the table
  has 4.11 and 4.31, and rows of the slow stages up to 1.4% more or
  less. What follows is the
  account of the loops as they were. In the Apple clang build of the table
  the branch that closes the summing loop of `orient3d` is the last
  instruction in front of a 4 KiB boundary. Moved together with the
  library in steps of one instruction
  (`tools/placement_scan.py --where all --pads 0:64:4`, three processes
  each), the `orient3d` row reads 11.12 to 11.13 at nine of the sixteen
  places, the one of the table among them, and 12.03 to 12.05 at the seven
  at which the boundary cuts the loop anywhere but right behind its call:
  0.9 cycles that are the loop's and not the library's. A build whose harness lies 4 bytes further on
  has that branch as the first instruction of the next page, and its two
  `orient3d` rows of the summing loop read 12.03 and 21.81 in place of
  11.13 and 21.49, with the library the same code at the same address
  (1.0813 [1.0810, 1.0814] and 1.0151 [1.0129, 1.0163]; measured in the
  review of the pull request). Four bytes is what the length of the
  revision string did to the harness: `tools/compare_revs.py REV_A REV_B`
  builds with the 40 characters of a commit, and an earlier version of this
  table, made that way, had 12.04 → 12.03 and 21.81 → 21.79 in those two
  cells: 0.90 and 0.32 cycles of the harness's own loop on both sides.
  (The string is data of a fixed size now and moves nothing:
  `bench/git_revision.h`.)
  (The scan of this point was made with the library as it was before issue
  #89. In the builds of the table
  above the closing branch of that loop is again the last instruction in
  front of a 4 KiB boundary, read in the program.)
  The alignment of the two products of the integer stage to 512 bytes
  ([What the library does](#what-the-library-does)) moved these loops once
  more: with the two clangs the text of the benchmark starts 64 bytes later
  than it did. In the Apple clang
  program that `tools/compare_revs.py` builds of the last revision before
  that alignment, the closing branch of the same loop is the first
  instruction of a page; with the alignment the loop stands 32 bytes behind
  that boundary. The two `orient3d` rows of the summing loop read 12.03 and
  21.85 before and 11.13 and 21.56 after (0.9246 [0.9244, 0.9248] and
  0.9865 [0.9845, 0.9886], 12 rounds), "faster" by the rule on `uniform`
  and nothing of the library's: with 64 bytes of padding in front of
  everything in the earlier program, so that its loops lie where the later
  one has them, the same two rows read 11.12 and 21.51 against 11.12 and
  21.54, and none of the sixteen rows of the two loops differs (0.9986 to
  1.0014, the largest upper end 1.0021). With LLVM 22 no boundary cuts a
  loop in either program, and the sixteen rows read 0.9967 to 1.0027 as
  linked (the largest upper end 1.0038; `shewchuk_orient3d_sign()` 11.12
  and 11.12).
- **A caller that branches on the sign of `insphere` reads a cycle less at
  one placement of the library**, found when the comparison above called
  two rows slower. With Apple clang, as the benchmark of the last revision
  before the alignment of the two products happens to be linked,
  `shewchuk_insphere()` starts 8 bytes in front of a 4 KiB boundary, and
  the branching loop of `insphere` reads 48.47 cycles on `uniform` where
  the library with the alignment, as linked, reads 49.56 (1.0228 [1.0222,
  1.0233]; `mix_grid` 64.77 and 65.61, 1.0129 [1.0123, 1.0140]: slower by
  the rule, both). It is that one placement, with either library
  (`uniform`, three processes per placement, load average 3 to 6):

  | library | placements | `insphere`, branching loop |
  |---|---|--:|
  | before the alignment | as linked, `shewchuk_insphere()` 8 bytes in front of a 4 KiB boundary | 48.45 |
  | before the alignment | the next fifteen, 64 bytes apart | 49.50 to 49.63 |
  | with the alignment | the one of its eight places that has `shewchuk_insphere()` 8 bytes in front of a 4 KiB boundary | 48.47 |
  | with the alignment | its other seven places, the one as linked among them | 49.54 to 49.60 |
  | with the alignment | as linked, the loop moved in steps of one instruction, sixteen places | 49.46 to 49.86 |

  With the earlier library 64 bytes further on than it is linked (the
  program with the padding in front of everything, above) the two rows
  read 49.56 and 65.50 against 49.56 and 65.59. So the row has two values,
  a link draws one, and the library with the alignment draws the lower one
  in one link of eight where the other had it at one of the sixteen
  placements that were measured (its other 48 were not). What makes that
  placement faster was not examined; in the summing loop the same
  placement reads what the others read (24.59 against 24.55 to 24.59).
  LLVM 22's library with the alignment has the same place: 48.50 at the
  one of its eight with `shewchuk_insphere()` 8 bytes in front of a 4 KiB
  boundary, 49.44 to 49.58 at the other seven. The other three functions
  read the same at all eight places in this loop: 23.39 to 23.43, 32.26
  to 32.29 and 32.95 to 33.00 cycles with LLVM 22, 23.54 to 23.57, 32.24
  to 32.29 and 32.92 to 32.97 with Apple clang. (In these scans every
  program has 4 KiB more padding than its placement asks for, so that all
  of them stand at paths of one length; a place is the offset in the 4 KiB
  page.)
- **A caller that branches paid for one misprediction, not for two.** In
  the branching loop `shewchuk_orient2d_sign()` took 23.54 cycles with the
  branch inside (`uniform`, Apple clang) and takes 23.39 without it, where
  the value-returning function, on whose double the caller branches itself,
  takes 22.30: a cycle more, not the 17.82 of a second misprediction. The
  branch in the library and the branch of the caller were the same
  decision, and the processor mispredicted it once.
- **So a conversion without a branch gains nothing for such a caller, and
  can lose.** The caller's branch cannot be resolved before the int is
  there, and every operation between the comparison and the int delays it.
  Three ways of writing the function without a branch were measured in the
  branching loop against the chain (Apple clang, each as the compiler laid
  it out, in the first version of the pull request for issue #107;
  `orient2d` is the function whose chain had the branch, the other three
  already selected):

  | the conversion as | from the comparison to the int | `orient2d`, `uniform` | the other three, `uniform` |
  |---|---|--:|--:|
  | arithmetic on three comparisons: `positive - negative + 2 * (!(value <= 0) - positive)` | three conditional sets, a subtraction, an addition with a shift | +6.6% | +1.1% to +2.5% |
  | three selections in a row, the last wins (`sign = value == 0 ? 0 : 2; sign = value < 0 ? -1 : sign; ...`) | three conditional selects, each on the one before | +2.0% | -0.2% to -0.1% |
  | one selection between two values that are ready together (`value <= 0 ? -(value < 0) : 2 - (value > 0)`) | two conditional selects | +0.1% | -1.6% to -0.8% |

  With the int two conditional selects behind the comparison the branching
  loop costs what it cost with the branch in the library. That is the form
  the library has, and each compiler needs another source for it: of the
  second row's source GCC 16 makes two conditional selects
  (`csetm; cset; csinc`) where clang makes three in a row, and of the third
  row's source GCC makes a branch. `sign_of_result()` is therefore written
  three ways, for clang, for GCC and for every other compiler (the comment
  there; [exactness.md](exactness.md#the-two-return-value-contracts) shows
  that the three are one function). **One function of one compiler lost a
  little when this was first measured:** GCC's `shewchuk_incircle_sign()`,
  which has the first filter of `incircle` inlined in front of the
  conversion, took 0.6% to 0.8% more in the branching loop than it did
  with the branch (33.85 → 34.06 on `uniform`, 41.06 → 41.41 on `mix_grid`;
  with 32 rounds 1.0066 [1.0058, 1.0071] and 1.0083 [1.0075, 1.0088]). That
  was no difference by the rule, and near its edge: the same instructions
  at another address, which they have if GCC is given the four functions in
  clang's order, read 1.0085 [1.0082, 1.0096] and 1.0105 [1.0093, 1.0110],
  slower by the rule on `mix_grid`. So the order of the four functions is
  clang's for clang only. With the library as it is now, where the code in
  front of the four functions is another and they lie elsewhere, the same
  two rows read 1.0010 [1.0005, 1.0014] and 0.9993 [0.9987, 1.0012] (the
  table above): nothing is left of it, which fits a cost that came and
  went with an address. Next to it stands what the same function gains
  where the sign is used as a number, 33.56 → 13.19.
- **One layout is slow, and it is not known why.** clang does not inline
  `orient3d`, `incircle` and `insphere` into their sign-returning
  functions: each of the three is ten instructions around a call of the
  predicate. With the four functions in the order of the header and none
  of them aligned, LLVM 22 puts `shewchuk_orient3d_sign()` right behind
  `shewchuk_orient2d_sign()`, 52 bytes past a 64-byte boundary, and the
  function takes 13.88 cycles per call in the summing loop where the same
  ten instructions take 11.12 anywhere else that was tried (in a comparison
  of 12 rounds made in the review of the pull request, 13.82 against 11.12:
  1.2424 [1.2415, 1.2444]; in the branching loop, in the first version's
  measurements, 33.44 against 32.26). The first version of the change took the place
  in the line for the cause, because in that layout the call is the last
  instruction of a 64-byte line, and put each of the four functions on a
  64-byte boundary. It is not the cause:

  - **The place in the line decides nothing.** The four functions, not
    aligned, at each of the sixteen places in a 64-byte line (the library
    compiled once to assembly, 0 to 15 instructions of padding in front of
    the four functions, `shewchuk_orient2d_sign()` behind the other three;
    summing loop, `uniform`, three processes per place): with LLVM 22
    `orient3d_sign` takes 11.12 at all sixteen, `incircle_sign` 12.06 to
    12.07, `insphere_sign` 31.85 to 31.92, `orient2d_sign` 5.01; with Apple
    clang 11.12 to 11.13, 12.06 to 12.07, 32.05 to 32.10 and 5.01. At the
    place of the slow layout, 52 bytes past a boundary with the call as the
    last instruction of the line, `orient3d_sign` takes 11.12 with both.
  - **Nor does the number of branch instructions in that line.** In the
    slow layout the call is the fifth branch instruction of its line,
    behind four of the slow path of `shewchuk_orient2d_sign()` (`b`,
    `b.eq`, `bl`, `b`). With two returns and two branches that are never
    executed in front of it in the line, the call again its last
    instruction and its fifth branch instruction, the function takes 11.12;
    with four such branches in front of a call in the middle of a line,
    11.13 (LLVM 22; the builds made the same way with Apple clang, whose
    lines are other ones, read 11.12 to 11.13).
  - One instruction of padding in front of the four functions in the slow
    layout, which moves all of them by 4 bytes: 11.13.

  So the slow layout is that one layout, as far as is known, and what the
  processor does in it was not found (issue #120). The library is not in
  it: the four
  functions, as they are now, at sixteen link placements of the library
  (1 KiB in steps of 64 bytes, three processes each, the median chunk of
  each process) take 5.01, 11.12 to 11.13, 12.06 to 12.07 and 24.55 to
  24.67 cycles with LLVM 22, and 5.01, 11.12 to 11.13, 12.06 to 12.07 and
  24.55 to 24.59 with Apple clang, except that `incircle_sign` reads 12.42
  at one placement of Apple clang's library. That one goes with the
  library's placement and not with the place of the sign-returning
  function: it is the placement at which `shewchuk_incircle()` itself
  starts 312 bytes in front of a 4 KiB boundary, and the layout tried
  before this one read 12.43 there and the two layouts of the first rounds
  12.42, each with `shewchuk_incircle_sign()` at another address. Why it
  reads higher there was not examined.
  A change that moves the four functions should measure them again
  (`tools/placement_scan.py --impl library_sign`).
- **A 4 KiB boundary inside a function that calls its predicate costs a
  cycle, and the layout was chosen for it.** The three functions of clang
  that call their predicate are ten instructions: three up to the call,
  seven behind it. Where such a function lies across two 64-byte lines, one
  link placement of the library in 64 puts a 4 KiB boundary inside it.
  Found by the scan above, made on a layout that was tried before the
  present one (`orient3d_sign` on a multiple of 32 bytes, the other three
  on 16), in which `shewchuk_orient3d_sign()` lies across two lines with
  Apple clang: at one of the sixteen placements it read 14.91 cycles where
  it reads 11.14 to 11.24 at the others. Then measured where a boundary
  stands inside a function, in four builds per compiler (cycles per call in
  the summing loop on `uniform`, the median chunk of three processes; in
  parentheses the same function at the neighbouring placements, 64 bytes
  apart, of the same scan):

  | compiler | library | function | 4 KiB boundary, instructions behind the entry | cycles |
  |---|---|---|--:|--:|
  | Apple clang 21 | the layout tried before | `orient3d_sign` | 8 | **14.85** (11.18 to 11.20) |
  | Apple clang 21 | `main` (12 instructions) | `orient3d_sign` | 3 | 11.72 (11.70 to 11.79) |
  | Apple clang 21 | `main` | `incircle_sign` | 7 | **13.11** (12.57 to 12.63) |
  | Apple clang 21 | `main` | `insphere_sign` | 11 | 25.00 (24.95 to 25.30) |
  | Apple clang 21 | the alignments of the first fix round | `insphere_sign` | 4 | 24.61 (24.57 to 24.60) |
  | LLVM 22 | as it is now | `orient3d_sign` | 4 | **12.03** (11.12 to 11.13) |
  | LLVM 22 | as it is now | `incircle_sign` | 8 | **13.03** (12.06) |
  | LLVM 22 | as it is now | `insphere_sign` | 8 | 24.61 (24.56 to 24.57) |
  | LLVM 22 | the layout tried before | `incircle_sign` | 4 | **13.15** (12.20 to 12.38) |
  | LLVM 22 | the layout tried before | `insphere_sign` | 8 | 25.00 (24.89 to 25.30) |
  | LLVM 22 | `main` (11 instructions) | `orient3d_sign` | 8 | **12.33** (11.54 to 11.67) |
  | LLVM 22 | `main` | `insphere_sign` | 2 | 25.24 (24.96 to 25.15) |

  (The rows of `main` and the two LLVM 22 rows of the layout tried before
  were measured on a busy machine, load average 9 to 12, and read 0.1 to
  0.6 cycles higher throughout than the rows of a quiet one.) So a
  boundary inside `orient3d_sign` or `incircle_sign` costs half a cycle to
  a cycle in the five cases in which it stands some instructions behind the
  call, and 3.7 cycles in the sixth; right behind the call (one case,
  `main`'s `orient3d_sign`) it costs nothing; inside `insphere_sign` it
  costs nothing in the four cases; and the library of `main` has such
  placements as well as this one. Of the 3.7 cycles of the first row this
  much is known: in that build the timed loop of
  `orient3d` itself ends at a 4 KiB boundary (the point about the loops,
  above), and what the two do together was not taken apart. The value form
  at the same placement of the library reads 11.09, and `main`'s
  `orient3d_sign`, which lies elsewhere, 11.45.

  Which functions lie across two lines is a matter of the two alignments.
  Of the 102 orders and alignments in which the four functions take up
  `main`'s bytes (the last point of this list), none keeps both
  `orient3d_sign` and `incircle_sign` inside a line with both compilers:
  the fewest is two of the four cases, and there are 48 different
  placements to choose from. The library has the one in which the two are
  LLVM 22's: with Apple clang none of the three functions lies across two
  lines, so no link has a 4 KiB boundary inside one; with LLVM 22 all three
  do, and at two of the 64 placements of a 4 KiB period one function is a
  cycle slower (the three rows "as it is now"). What a 4 KiB boundary does
  inside GCC's four functions, which contain the first filters, was not
  measured.

  **With clang on arm64 no link has that boundary inside one of the four
  any more**, since the two products of the integer stage start on a
  512-byte boundary there ([What the library does](#what-the-library-does)).
  The text of the library's object is then aligned to 512 bytes, a link
  moves it in steps of 512 bytes, and a 4 KiB boundary can stand only a
  multiple of 512 bytes behind its start. None of the four functions lies
  across such a multiple (`nm` on the object and on the linked benchmark):
  they start 80, 128, 192 and 240 bytes behind one with Apple clang 21 and
  48, 96, 160 and 208 with LLVM 22; the three that call their predicate
  are 40 bytes long and `shewchuk_orient2d_sign()` 212. The three of LLVM
  22 still lie across two 64-byte lines, 64, 128 and 192 bytes behind a
  multiple of 512, where no 4 KiB boundary comes. At the eight places a
  linker can give the library in 4 KiB (the summing loop on `uniform`,
  three processes each, the median chunk; load average 5 to 7) the four
  functions take 5.01, 11.12, 12.06 to 12.07 and 24.55 to 24.60 cycles
  with LLVM 22, and 5.01, 11.12, 12.06 to 12.07 and 24.55 to 24.59 with
  Apple clang, whose placement with `incircle_sign` at 12.42 (above) is not
  among the eight either. The library of the revision before that
  alignment, whose text is aligned to 64 bytes, measured the same way at
  the three of its 64 placements that put a 4 KiB boundary inside one of
  the three functions and at the placement next to them (LLVM 22, load
  average 3): `orient3d_sign` 12.03 with the boundary inside it and 11.12
  at the other three, `incircle_sign` 13.03 and 12.06, `insphere_sign`
  24.60 and 24.55 to 24.56. That
  is one more property of the code as it is, and no test holds it: a
  change in front of the four functions that moves one of them across a
  multiple of 512 bytes gives that function the boundary in one link of
  eight, where the library that was aligned to 64 bytes had it in one of
  64.
- **`shewchuk_orient2d_sign()` and a 4 KiB boundary.** The function has the
  first test of `orient2d` in it: 36 instructions up to the return, three
  runs. With clang it starts on a multiple of 16 bytes, so a 4 KiB boundary
  stands a multiple of 4 instructions behind its entry, and by the count of
  [Link placement](#link-placement) three runs then stay three: a fourth
  takes a boundary 1 to 3, 17 to 19 or 33 to 35 instructions behind the
  entry. Measured at 64 link placements, one 4 KiB period in steps of 64
  bytes (two processes each, the median chunk of a process), which puts
  the boundary 4 and 20 instructions behind the entry with Apple clang
  (the function starts 48 bytes past a 64-byte boundary) and 12 and 28
  with LLVM 22 (16 bytes past one): 5.01 to 5.02 with Apple clang, 5.01
  with LLVM 22. With GCC the function is where the compiler puts it, and
  was not scanned.
- **Whole triangulations.** CPU cycles per inserted point with the
  triangulator on the sign-returning functions, before and after. A round
  is one triangulation, which uses tens of megabytes, and such rows need
  more rounds than the loops do. The twelve triangulations of
  [Realistic call streams](#realistic-call-streams) with 16 rounds, on a
  busy machine, left three rows undecided with Apple clang, one with LLVM
  22 and one with GCC, and one read slower by the rule (GCC,
  `delaunay3d_clusters`, 1.0078 [1.0014, 1.0115]). Six of them again with
  32 rounds, and the rows that were still undecided with 48 and with 96:

| compiler | triangulation | sign form: before → after | ratio, 95% interval | rounds |
|---|---|--:|--:|--:|
| Apple clang 21 | `delaunay2d_uniform` | 1,321 → 1,300 | 0.9919 [0.9832, 1.0086] | 48 |
| Apple clang 21 | `delaunay2d_grid` | 1,194 → 1,189 | 0.9986 [0.9955, 1.0010] | 32 |
| Apple clang 21 | `delaunay2d_clusters` | 1,336 → 1,340 | 1.0039 [0.9986, 1.0056] | 96 |
| Apple clang 21 | `delaunay3d_uniform` | 7,102 → 7,064 | 0.9939 [0.9824, 1.0016] | 32 |
| Apple clang 21 | `delaunay3d_grid` | 7,143 → 7,148 | 1.0002 [0.9927, 1.0078] | 32 |
| Apple clang 21 | `delaunay3d_clusters` | 7,131 → 7,126 | 1.0020 [0.9943, 1.0079] | 32 |
| LLVM 22 | `delaunay2d_uniform` | 1,266 → 1,262 | 0.9961 [0.9875, 1.0055] | 32 |
| LLVM 22 | `delaunay2d_grid` | 1,177 → 1,173 | 0.9982 [0.9946, 1.0013] | 32 |
| LLVM 22 | `delaunay2d_clusters` | 1,299 → 1,298 | 0.9965 [0.9912, 1.0049] | 96 |
| LLVM 22 | `delaunay3d_uniform` | 7,067 → 7,035 | 0.9965 [0.9940, 1.0007] | 32 |
| LLVM 22 | `delaunay3d_grid` | 7,245 → 7,214 | 0.9961 [0.9903, 0.9999] | 32 |
| LLVM 22 | `delaunay3d_clusters` | 7,134 → 7,110 | 0.9959 [0.9942, 0.9980] | 32 |
| GCC 16 | `delaunay2d_uniform` | 1,390 → 1,382 | 0.9963 [0.9923, 1.0084] | 32 |
| GCC 16 | `delaunay2d_grid` | 1,258 → 1,262 | 1.0019 [1.0010, 1.0045] | 32 |
| GCC 16 | `delaunay2d_clusters` | 1,422 → 1,427 | 0.9920 [0.9762, 1.0090] | 32 |
| GCC 16 | `delaunay3d_uniform` | 7,259 → 7,289 | 1.0053 [1.0006, 1.0084] | 32 |
| GCC 16 | `delaunay3d_grid` | 7,557 → 7,568 | 0.9999 [0.9982, 1.0027] | 32 |
| GCC 16 | `delaunay3d_clusters` | 7,316 → 7,342 | 1.0057 [0.9982, 1.0082] | 32 |

  No triangulation is slower with any compiler, and none is left
  undecided. The row that took 96 rounds, `delaunay2d_clusters`, has an
  interval 1.8% to 5.5% wide at 16 to 48 rounds in every comparison that
  was made with it, also where the two sides are the two forms of the
  interface in one program.

  A triangulator branches on every result, and it does a little better
  with the value-returning functions: with Apple clang the twelve
  triangulations took 0.5% to 2.5% more cycles per point on the
  sign-returning functions than on the value-returning ones
  (`delaunay2d_uniform` 1.0168 [1.0011, 1.0369], `delaunay3d_uniform`
  1.0129 [1.0063, 1.0168]; ten of the twelve slower by the rule and two
  undecided; the library as it is now, one program, 16 rounds).
- **The standard suite** calls none of the four functions, and every
  function it does call has the instructions it had (compared function by
  function with the three compilers). What a change of the four functions
  can do to it is move it: clang emits the slow stages of the four
  predicates behind the four sign-returning functions, and
  [what the slow stages cost depends on where they lie](#when-a-beforeafter-measurement-needs-a-scan).

  - **The first version moved them, and it showed.** (This point and the
    next were measured in the first rounds of the change, against the
    `main` of that day, whose first filter of `insphere` was the scalar
    one.) With each of the four
    functions on a 64-byte boundary the code behind them started 52 bytes
    (Apple clang) and 84 bytes (LLVM 22) further on. The suite against the
    library of `main`, 8 rounds: with LLVM 22 four rows slower by the rule,
    all of `incircle`'s slow stages (`degenerate_53bit` 1.0072 [1.0049,
    1.0116], `stage_B` 1.0063 [1.0030, 1.0105], `stage_Bx` 1.0087 [1.0071,
    1.0114], `stage_C` 1.0104 [1.0071, 1.0124]); with Apple clang
    `orient3d/mix_surface` 1.0087 [1.0057, 1.0153]. Other runs of the same
    comparison, in the review of the pull request, had four to six
    `incircle` rows with LLVM 22 and one to three `orient3d` rows with Apple
    clang. A scan says whether such a difference is the link's or the
    object's: both libraries at sixteen link placements, 1 KiB in steps of
    64 bytes, three processes each. With LLVM 22 `incircle/stage_B` took
    72.94 to 73.91 cycles with the library of `main` and 73.54 to 74.15
    with that version, which read higher at 16 of the 16 placements (median
    +0.66%), `incircle/stage_C` 73.06 to 73.94 and 73.47 to 74.25 (15 of
    16, +0.58%); with Apple clang `orient3d/mix_surface` 79.80 to 80.30 and
    80.13 to 81.00 (16 of 16, +0.61%). (The review's scans of the same two
    libraries: 15 and 14 of 16 with LLVM 22, +0.59% and +0.64%; 16 of 16
    with Apple clang, +0.63%.) The two libraries do not have the same
    values at other placements: it was the object. Every link of that
    library had the slow stages 20 bytes (LLVM 22) and 52 bytes (Apple
    clang) off the place in the 64-byte line that `main` has them at.
  - **Without any alignment** the four functions are shorter than they
    were, and the code behind them starts 40 bytes (LLVM 22) and 52 bytes
    (Apple clang) earlier. Measured in the review: the rows above are back,
    `incircle/mix_grid` reads 1.0070 [1.0056, 1.0102] with LLVM 22, slower
    by the rule, and `shewchuk_orient3d_sign()` is in the slow layout of
    the point above.
  - **A change in front of the four functions undoes that, and did once.**
    The two alignments of that round, 16 bytes for the three functions that
    call and 32 for `shewchuk_orient2d_sign()`, made the four take up
    `main`'s bytes while the first filter of `insphere` was the scalar one.
    With the filter of issue #89 in front, the four functions start
    somewhere else in their 64-byte line, and the same source left every
    function behind them 16 bytes in front of its place with both
    compilers. Nothing in the tests says so, and nothing
    can: the attributes hold, and the property was never one of the source.
    It was found by comparing the object with `main`'s function by function,
    which is how it has to be looked for after every such change.
  - **As it is now, nothing has moved.** `shewchuk_orient2d_sign()` is
    defined behind the other three, `shewchuk_insphere_sign()` starts on a
    multiple of 32 bytes and the other three on a multiple of 16
    (`SHEWCHUK_ALIGNED_INSPHERE_SIGN`, `SHEWCHUK_ALIGNED_SIGN`;
    `library.sign_entry_alignment`). With that the four functions take up
    exactly the bytes they take up on `main`, 384 with Apple clang 21 and
    372 with LLVM 22: the text of the library's object has the length it
    has on `main` (151,764 and 151,336 bytes), and each of the other 58
    functions has its instructions at its address. (Those are the lengths
    as they were when this was measured. The two products of the integer
    stage that have been aligned to 512 bytes since
    ([What the library does](#what-the-library-does)) lie behind the four
    functions, and the padding in front of them makes the text 152,184 and
    152,016 bytes long; the 38 functions in front of the first of the two
    products, the four among them, are at the offsets they had.) The numbers
    were found
    by arithmetic, not by trying: the four functions are 40, 40, 40 and 212
    bytes, the block starts and has to end where `main`'s does, and of the
    15,000 orders and alignments of 4 to 64 bytes per function 102 do that
    with both compilers (which of them it is: the point about the 4 KiB
    boundary, above). With GCC the four functions are the last of the
    object, in the order of the header and not aligned, and the 73 in
    front of them are where they were; the four are 520 bytes longer than
    `main`'s, because GCC 16 now inlines the first filter of `insphere`
    into `shewchuk_insphere_sign()` as it does the other three. That
    is what the order and the two numbers are for; they are a property of
    the code as it is today, on arm64, with these two compilers, not a
    promise. (Cross-compiled for x86-64, where a function starts on a
    multiple of 16 bytes anyway, the same source leaves the functions
    behind the four 48 bytes in front of their places with both clangs.) The
    suite against the library of `main`, 12 rounds, two programs that
    differ in the library's source only, and with the two clangs in
    nothing but the bytes of the four functions:

    | compiler | no difference | slower | undecided |
    |---|--:|---|---|
    | Apple clang 21 | 50 of 50 (0.9895 to 1.0035) | none | none |
    | LLVM 22 | 50 of 50 (0.9976 to 1.0044) | none | none |
    | GCC 16 | 50 of 50 (0.9975 to 1.0019) | none | none |

    The largest upper end of an interval is 1.0073, 1.0053 and 1.0047.
    (A first measurement, eight rounds on a busier machine with the
    layout tried before and a program whose other builds of the library,
    which lie behind the shipped one, were `main`'s too, had left rows
    undecided and one slower by the rule, `incircle` on
    `near_degenerate` with LLVM 22 at 1.0041 [1.0023, 1.0119], where the
    instructions that the row runs were the same at the same addresses on
    both sides. Twelve rounds of the cleaner pair settled every row.)

### What a caller can expect

- **Use the sign as a number** (count, index a table, multiply, compare
  later): the sign-returning function costs about what the value-returning
  one does. Before, it could cost five times as much on unpredictable signs.
- **Branch on the sign right away**: either form works. With the clangs
  the value-returning one lets the processor resolve the branch a little
  earlier: 21.64 against 23.02 cycles per call for `orient2d` on random
  input, where the misprediction itself is most of both, and 2.8% to 6.1%
  less over the four predicates on `uniform` and `mix_grid`
  ([What the two forms cost](#what-the-two-forms-cost)). With GCC it is
  0.3% to 4.4% less for `orient3d`, `incircle` and `insphere`, and for
  `orient2d` the sign-returning one takes 1.6% to 3.2% less. The
  value-returning one reports a NaN or infinite coordinate as a NaN, which
  neither
  `> 0` nor `< 0` holds for. The sign-returning one says
  `SHEWCHUK_SIGN_NOT_FINITE`, which code that tests `> 0` takes for
  positive.
- **With link-time optimization the sign-returning functions stay calls.**
  They are marked `SHEWCHUK_NOINLINE`, and no compiler measured inlines
  them into a caller by its own choice (clang with full `-flto` does into a
  function that is marked `flatten`), because a
  copy inlined into a caller compiled with `-ffast-math` is compiled under
  that caller's promise that no value is a NaN. With Apple clang 21 and
  the conversion as it was such a copy returned 0 for a NaN coordinate;
  with the conversion as it is the copy returns the right int, and the
  caller's own test for `SHEWCHUK_SIGN_NOT_FINITE` is answered "no" at
  compile time (clang 21 on macOS and on Linux; GCC 16 in a function of
  the caller that is marked `flatten` and computes with a double of its
  own, where the int is wrong too), so the attribute is
  needed now as it was then
  ([exactness.md](exactness.md#callers-flags-and-link-time-optimization)).
  The library as the project builds it is not link-time optimized, and its
  object code is the same with and without the attribute.
- **With link-time optimization and GCC the value-returning functions stay
  calls too**, and with clang and MSVC they can be inlined. GCC compiles a
  copy of a first filter that a link inlines with the caller's options, so
  with GCC the project's build does not compile the library for link-time
  optimization at all (issue #126;
  [exactness.md](exactness.md#callers-flags-and-link-time-optimization)).
  What that costs a link-time-optimized program was measured with the
  timed loops of this harness calling a predicate directly, compiled with
  the library's own flags (GCC 16, 12 rounds; the patched harness is not a
  part of the repository, and the results of `bench/results` are not made
  that way). On `uniform` input: `orient2d`, whose first filter GCC had
  inlined into the loop, 3.68 → 4.21 cycles per call (1.144x); `orient3d`
  11.29 → 11.03, `incircle` 12.07 → 12.01 and `insphere` 24.81 → 24.79,
  which are no slower called than inlined. On the whole standard suite
  through the same loops (four runs of 50 rows, of which 11 to 13 slower
  by the rule and 1 to 3 faster): the five rows that are mostly the first
  test of `orient2d` are slower by the same half cycle or less per call
  (`uniform`, `stage_A0` and `stage_A` 1.144x to 1.147x, `mix_easy`
  5.13 → 5.56, 1.085x, `wide_exponents` 9.24 → 9.42, 1.019x);
  `orient3d/mix_surface` reads 1.3% to 1.7% higher (98.3 → 99.8) and seven
  rows of the slow stages of `incircle` 0.3% to 1.2% higher (about one
  cycle on 86 to 104), four to six of them slower by the rule in each run;
  every row of `insphere` shows no difference. Those rows of about 1% are
  a part of the price, and not what the place of a program's code does to
  a row of the slow stages
  ([above](#when-a-beforeafter-measurement-needs-a-scan)). With each of the
  two programs linked at sixteen placements, 64 bytes apart
  (`tools/placement_scan.py --where all --pads 0:1024:64`, which moves the
  loops and the library together, also where the library is a part of the
  link-time unit), `orient3d/mix_surface` read 97.5 to 98.5 cycles before
  and 99.1 to 99.9 after, `incircle/stage_B` 102.7 to 103.3 and 103.9 to
  104.6, and on six of those eight rows the two ranges do not meet; and a
  third program, whose library is link-time optimized and whose loops
  call, shows no difference from the program of "after" on any of the 50
  rows. So such a loop pays about one cycle (0.6 to 1.2) for a call of
  `incircle` that leaves the first filter and about 1.5 cycles per call of
  `orient3d` on `mix_surface`, besides the half cycle of `orient2d`. The
  tables, the limits of the scan and what is not known about the cause
  are in
  [exactness.md](exactness.md#callers-flags-and-link-time-optimization).
- **Which compilers.** The numbers are those of the Apple M4 with the three
  compilers of this page. What other compilers make of the conversion alone
  (compiled by Compiler Explorer's builds of them with the project's flags):

  | compiler | target | conditional branches in the conversion |
  |---|---|---|
  | clang 18.1, 21.1; Apple clang 21; LLVM 22 | arm64, x86-64, 32-bit x86 | none |
  | GCC 16.2 | arm64 | none |
  | GCC 13.3, 15.2 | arm64 | two, on zero and on the sign: as with the chain |
  | GCC 13.3 to 16.2 | x86-64, 32-bit x86 | one on the parity flag, which only a NaN takes (13.3: and one on zero); none on the sign |
  | MSVC 19 | x64 | the chain, unchanged: two on the sign, two on zero |

  The conversion alone is not the whole answer: of the chain, clang makes
  three conditional selects on arm64 where it stands alone or behind a
  call, and two branches behind the inlined `orient2d`, which is the 22.83
  cycles of the table at the top. So the CI reads the four shipped
  functions on every leg (`bench.sign_without_branch`; the rule and the
  legs it judges are under [In CI](#in-ci)). In the shipped
  `shewchuk_insphere_sign()` GCC 15 on x86 has one conditional branch more
  behind the conversion, which is none of the conversion's: the check of
  the stack protector, since GCC inlines the first filter of `insphere`
  there and the frame it then has is protected. It is taken when the stack
  was overwritten; the check of the CI does not count it. No x86-64 machine
  and no MSVC build was timed: for those the table says what the object
  code is, not what it costs.
- **MSVC and negated comparisons.** The arithmetic form of the table above
  was compiled wrongly by MSVC with `/fp:precise`: `!(value <= 0.0)` became
  `value > 0.0`, the term for a NaN vanished, and the functions returned 0
  for a NaN or infinite coordinate. The tests caught it on the CI
  (`library.api`, `library.sign_of_result`) and the form was dropped; it is
  why MSVC keeps the chain.

## Experiments

[float-filter.md](float-filter.md) is the feasibility experiment of issue 91:
sound first filters in binary32, which calls they certify, and what they
cost in a batch next to the binary64 filter and the library's scalar call.

## Figures

The repository has two figures: the performance chart of the README
(`tools/readme_chart.py`) and the comparator chart at the top of this page
(`tools/comparator_table.py`). The rule for them and for a figure added
later:

- **Two variants.** A figure is two SVG files under `docs/img/`,
  `NAME-light.svg` and `NAME-dark.svg`, and a page shows it through a
  `<picture>` element with a `<source>` for `(prefers-color-scheme: dark)`,
  a `<source>` for `(prefers-color-scheme: light)` and an `<img>` with an
  alt text, as at the top of this page.
- **Each legible by itself on a page of any colour.** A file is drawn on
  an opaque surface of its own that covers the whole image: white for the
  light variant, `#0d1117` (the canvas of GitHub's dark theme) for the dark
  one, with rounded corners and a hairline border. All text has a contrast
  ratio of at least 4.5:1 against that surface and every mark (a bar, a
  legend swatch) at least 3:1; text is in one of two inks, never in the
  colour of a series; nothing takes its colour from the page (no
  `currentColor`, no opacity). Rules (an axis line, a tick, a grid line)
  are exempt from the contrast rule: they are decoration, and every value
  is written next to its bar.
- **Series that every reader can tell apart, on every pair.** Any two
  colours of marks are at least 8 apart as a reader with deuteranopia,
  protanopia or tritanopia sees them, and at least 15 for normal vision
  (100 times the distance in OKLab; the simulation is that of Machado,
  Oliveira and Fernandes, 2009, at full severity). That holds for every
  pair and not only for the series that stand next to each other, and hue
  alone does not give it for five series: the palette of both charts
  (`THEMES` in `tools/readme_chart.py`: blue, vermilion, aqua, yellow,
  magenta) is also made of steps of lightness. No pair of it is closer
  than 9.2 under any of the three deficiencies or than 17.3 for normal
  vision, in the light and in the dark variant. Those numbers belong to
  that simulation, and the margin over 8 does not cover the choice of
  another: under the simulation of Brettel, Viénot and Mollon (1997)
  vermilion and magenta, the second and the fifth series of the comparator
  chart, are 7.7 (light) and 7.9 (dark) apart for a reader with
  tritanopia. Every other pair stays above 9.2 under it, and under that of
  Viénot, Brettel and Mollon (1999) for protanopia and deuteranopia.
  A rule on pairs of colours does not see two series in the very same
  colour, which are one colour. So a figure says which series it has: its
  legend is a `<g id="legend">` with one key per series, a mark in the
  colour of the series; no two keys have the same colour, and the marks
  outside the legend have the colours of the keys, every one of them and
  no other. A figure with marks in more than one colour needs such a
  legend. Identity never rests on colour alone: the bars of a group stand
  in the order of the legend and every bar has its number.
- **Room for the widest font.** A figure names a stack of fonts that ends
  in a generic family, so the reader's system chooses the font. The wide
  ones (DejaVu Sans on a Linux without Arial or Liberation Sans, Verdana)
  need 6% to 16% more room for a line of the charts than the system font
  of macOS, and Segoe UI and Noto Sans set a line a tenth taller than
  Verdana. The tools lay a figure out with the boxes of
  `tools/figure_text.py`, which has for every character the largest advance
  among the eleven fonts that were measured and for a line their tallest
  ascent and descent: the column of the workload names is as wide as the
  longest name there, the bars of a group are as far apart as a line of
  their labels is high, a decade of the axis shrinks if a label would not
  fit behind its bar, and a title or a note that is too long is broken
  into lines. In those boxes no two texts overlap, no text lies on a mark,
  no rule passes through a text and every text ends at least 8 units
  inside the image. That is why the charts have ticks under each panel and
  no grid lines: a grid line would pass through the labels of the bars
  that end before it.
- **Legible on a narrow screen.** GitHub scales an image down to its
  column, which is 294 CSS pixels on a screen of 360: a chart 872 units
  wide then has text 3 to 4 pixels high. So each chart has a second pair
  of files, `NAME-narrow-light.svg` and `NAME-narrow-dark.svg`, with the
  same bars and numbers: the panels one under the other, the name of a
  workload above its bars, 332 units wide, so that its smallest text is 8
  pixels or more on that screen. The `<picture>` names the sources for wide
  screens first, each with `(min-width: ...)` beside its colour scheme, and
  after them the two for narrow screens with the colour scheme alone; each
  `<source>` has the `width` of its file, so that a narrow figure is not
  stretched to the width of the `<img>`, and the `<img>` names a file for
  wide screens, which is as wide as the `<img>` says: a viewer that
  ignores the sources shows that file at that width. The order matters,
  see below.
- **Generated by a tool** from committed data, never edited by hand, and a
  test compares the files with what the tool writes (`bench.readme_chart`,
  `bench.comparator_table`).
- **Checked by a test, in part.** `bench.figures` (`tools/test_figures.py`)
  reads every SVG under `docs/img/` and every Markdown file that git tracks
  (in a copy of the sources without git: every one it finds).
  It requires the two files of a figure; in each an opaque surface over the
  whole image, light in the light variant and dark in the dark one; the two
  contrast ratios, computed from the colour values in the files; the
  separation of every pair of mark colours for the four kinds of reader;
  the legend with a key for every series, no two keys in one colour and no
  other mark in a colour without a key, so that two series in one colour
  fail; nothing that takes its colour from the page; in the boxes of
  `tools/figure_text.py` no text that overlaps another, lies on a mark, is
  crossed by a rule or ends less than 8 units inside the image; and the
  `<picture>` element with its sources and its alt text, the sources for
  wide screens first, no file shown wider than it is (by the `width` of
  its `<source>`, by that of the `<img>` where the source has none, and
  the file of the `<img>` itself), and no text below 8 pixels in the file
  it shows on a screen of 360 pixels. It fails for a file with something
  it cannot evaluate (a style sheet, a gradient, a colour not written as
  `#rrggbb`, a rotated text or mark, a media condition other than the
  colour scheme and a width in px), and made-up figures and pages in it
  show that each rule can fail.
  It does not check which light and which dark colour the surface has,
  whether it has a border and rounded corners, or whether text keeps to the
  two inks: text in the colour of a series passes where it has 4.5:1. It
  reads how many series the legend has and in which colours, not which
  series a mark belongs to: a legend whose names stand beside the wrong
  keys, and bars that are not in the order of the legend, pass. It
  cannot tell a file that was edited by hand: the test of the tool that
  writes the figure does that, and a figure added later needs such a test
  of its own. And it computes where a text is; it does not render: a font
  wider than those that were measured, and a renderer that sets text
  differently, are outside it.

Why each file needs its own surface although the page chooses the variant:
the choice is only made inside a page that honours the `<picture>` sources.
A file is also seen on a page of another colour. GitHub shows an image file
on a light checkerboard in its dark themes too, a browser tab is white, and
a viewer that ignores the sources shows the `<img>`. With a transparent
background the dark variant was near-white text on white there (1.15:1) and
the light variant near-black text on a dark page (1.08:1). Where the page
does show the variant of its colour scheme, the surface is the page's own
colour in GitHub's light and dark themes (white, `#0d1117`) and only the
border is seen; in its dimmed dark theme (`#22272e`) the dark surface is a
little darker than the page.

What GitHub does with the `<picture>`, found by rendering Markdown through
its API and by loading the hosted pages in a browser at several widths
(December 2026). Its sanitizer keeps the `media` of a `<source>` (the
colour scheme, `min-width`, `max-width` and `not all and ...` were tried)
and its `width`, `height` and `type`; it cuts a `srcset` with several
candidates down to the first and removes `sizes`, and `style` and `class`
from an `<img>`. So a figure for narrow screens can only be chosen
by a media condition, and it is: with `(prefers-color-scheme: dark) and
(min-width: 1100px)` on the sources for wide screens the README shows the
narrow figure up to 1099 pixels and the wide one from 1100, in the reader's
colour scheme. The limits are where the smallest text of the wide chart
reaches about 8 pixels, and they differ because the two pages are laid out
differently:

| screen, CSS px | 360 | 430 | 768 | 900 | 1012 | 1100 | 1280 |
|---|--:|--:|--:|--:|--:|--:|--:|
| column of the README on the front page | 294 | 364 | 406 | 538 | 570 | 658 | 838 |
| column of this page | 294 | 364 | 670 | 802 | 593 | 681 | 861 |

The README has a side bar beside it from 768 pixels, this page a file tree
from 1012. The README shows the wide chart from 1100 pixels, this page from
840; between 1012 and about 1150 pixels the text of the wide chart of this
page is 6.5 to 8 pixels high, which a single limit cannot avoid.

GitHub wraps the element in its own `themed-picture`. For a reader whose
GitHub follows the colour scheme of the system (and for every reader who is
not signed in) that element leaves the sources alone. For a reader who has
chosen a light or a dark theme in the settings it rewrites the `media` of
every source of that theme to a condition that always holds and of the
others to `not all`: the condition on the width is gone, and the browser
takes the first source of the theme. (Read in the script of the element
and seen in the hosted pages with the page's colour mode set to `dark` by
hand; not tried with an account.) That is why the sources for wide screens
come first: such a reader gets the wide figure on every screen, as
everybody did before, and not the narrow one on a wide screen.
`bench.figures` fails for a `<picture>` that has it the other way round.

The test computes; it cannot see a rendering. After changing a figure, look
at every file on a white and on a dark page: the wide ones at the width the
page shows them and at half of it, the narrow ones at their own width, and
one of each with a wide font in the place of the stack. A rasterizer or a
headless browser is not part of the test environment. The hosted runners of
the CI legs have no common one but Firefox (the published software lists of
the Ubuntu, Ubuntu for Arm, macOS and Windows images: Chrome is missing on
the Arm image, an SVG rasterizer on all but the Windows ones), a build
outside CI has none it can count on, and what a browser draws there depends
on the fonts of that machine, not on the reader's.

## Adding an implementation

Add one entry to the table in `tests/implementations.cpp`. The same entry
makes it available to the exactness drivers and to `bench_predicates --impl`.

## In CI

CI builds the harness and runs `bench.smoke`, `bench.smoke_wall_clock`,
`bench.latency_smoke`, `bench.suite_smoke`, `bench.compare_smoke` and
`bench.rounds_smoke` at a tiny scale, `bench.compare_latency_smoke`
(`tools/test_compare_revs.py`: with `--latency` the processes of a
comparison measure in latency mode and the result says so, and a made-up
binary that ignores the option is refused), `bench.kernel` (the contract of the
timed loops), and the same for the Delaunay suite (`bench.delaunay_smoke`,
`bench.delaunay_end_to_end_smoke`, `bench.delaunay_recorded_smoke`,
`bench.delaunay_suite_smoke`, `bench.delaunay_compare_smoke`). They show
that the code runs on every platform, including the wall-clock fallback.
`bench.delaunay_streams_smoke` runs the census on small point sets and fails
if the library and the 1996 code disagree on the sign of a call, or either
with the exact oracle. For the [long walks](#long-walks):
`bench.delaunay_long_walks_smoke` and
`bench.delaunay_long_walks_end_to_end_smoke` replay and triangulate the four
workloads, `bench.delaunay_long_walks_census` requires that a run of the
suite has them without being asked, that the census names the insertion
order of each and of no other stream, and that each makes at least 2.5
times the orientation tests per point of the short walk on its point set;
`bench.delaunay_validate_smoke` validates the sixteen triangulations of the
suite with the exact oracle at a hundredth of their points
([testing.md](testing.md#what-the-triangulation-tests-cover));
`bench.delaunay_table_unit` runs `tools/delaunay_table.py` on made-up files
with and without long-walk streams and comparators; and in the legs that
build the comparators `bench.delaunay_comparators_smoke` compares every
comparator's sign with the library's on every call of the streams, runs the
documented measurement at a small scale and has the generator make its
table ([Comparators on the streams](#comparators-on-the-streams)).
`bench.suite_noise_unit` and `bench.harness_report` hold what the harness
says about itself: `tools/bench_suite.py` reports how many benchmarks vary
by less than 1% from process to process, and where the harness can tell
the cores apart a process that the system keeps on efficiency cores
discards its chunks and flags its result invalid. For [the sign-returning
functions](#the-sign-returning-functions): `bench.sign_kernel` checks the
contract of their loops without timing anything (every case once, in call
order; the sum of the returned ints; the branching loops put every call on
the list of its sign; `library_sign` is the library's four functions; the
triangulator builds, simplex by simplex, the same triangulation from the
sign-returning functions as from the value-returning ones, also on points
with exact ties); `bench.sign_smoke`, `bench.sign_branch_smoke`,
`bench.value_branch_smoke`, `bench.sign_delaunay_smoke` and
`bench.sign_end_to_end_smoke` run every loop and the whole triangulations
at a tiny scale, where a sum of signs that is not the 1996 code's, or a
triangulation that is not the recorded one, is a failure;
`bench.sign_latency_refused`, `bench.branch_latency_refused` and
`bench.branch_end_to_end_refused` require the harness to refuse what it has
no loop for; `bench.sign_compare_smoke` and `bench.use_option_unit`
(`tools/test_benchlib.py`, on a made-up benchmark program that writes down
how it was started) check that the tools hand `--use` to every process,
and the second also that `tools/compare_revs.py` prints its note for two
programs that do not place their stack and stand at paths of different
lengths, and none for two at paths of one length
([Comparing two revisions](#comparing-two-revisions));
`bench.sign_without_branch` reads the object code of the four shipped
`shewchuk_<name>_sign()` and of the conversion alone
(`cmake/CheckNoConditionalBranch.cmake`, which states the rule: no
conditional branch between a floating-point comparison and the return behind
it, and none in front of a return that no comparison precedes). It judges
where the form is known to have no branch on the sign: clang on every
target and GCC from version 16 on arm64 must have no conditional branch
there, GCC from version 15 on x86 none but the one on the parity flag. One
conditional branch is never counted, because it is not on the sign: the
check of the stack protector, a `jne` directly behind the instruction that
compares the guard (`sub %fs:0x28`, on 32-bit x86 `%gs:0x14`), which is
taken when the stack was overwritten. GCC 15 on x86 has it between the
conversion and the return of `shewchuk_insphere_sign()` since it inlines
the first filter of `insphere` there (the filter of issue #89, whose frame
is protected); the script says how many such checks it left out. On
every other leg (GCC 13 on arm64, MSVC, an unoptimized build) it prints what
it found and reports itself as skipped, not as passed.
`negative_control.sign_without_branch` runs the same script on
disassemblies whose verdict is known (`cmake/sign_branch_fixtures/`: what
Apple clang 21, GCC 16, GCC 15 and MSVC 19 made of these functions with the
conversion as it is and with the chain that it was), on every leg: the
chain must be caught as each of them translated it, also where it is
branches only behind the inlined predicate, and nothing else may be. The
check of the stack protector must pass as GCC 15 wrote it for x86-64 and
for 32-bit x86, and the same text with one instruction changed must be
caught: a `jne` behind a comparison that does not read the guard, another
condition behind the comparison of the guard, a `jne` that is not the next
instruction.
`bench.tools_unit` (`tools/test_bench_tools.py`) feeds
`tools/bench_rounds.py` made-up processes with known disturbances: the test
across rounds must find exactly those, `--from-raw` must reproduce a file or
refuse, and the table script must report a missing cell instead of failing
on it. `bench.placement_scan_unit` (`tools/test_placement_scan.py`) gives
`tools/placement_scan.py` made-up link commands and addresses: the padding
must stand in front of the library or of everything and nothing else may
change, and a placement in which the padding moved, or the code did not
follow it, must be refused, and two paddings that give the same program
must be told from two that do not (the same library address is not enough:
the harness may have moved), and a scan whose placements differ while the
library lies at one address in several of them must say so.
`bench.placement_scan_smoke` lets the tool link
three placements of the build it runs in (0, 512 and 4096 bytes of padding)
and run each once, and then reads the addresses in the file the tool wrote:
the entry of `orient2d` must lie somewhere else in each placement, 4096
bytes further in the third, so that a tool whose rows are all the same
placement fails whatever it says about itself. It then scans 0 and 4 bytes
of padding: if the file says that the library did not move, the tool must
have named the second padding as the program of the first and must not
have run it; if it moved, both must have run (not on Windows; the smoke
test needs a Makefile or Ninja generator). `bench.placement_functions_unit`
(`tools/test_placement_functions.py`) gives `tools/placement_functions.py`
made-up assembly, symbol tables and commands: the padding must stand in
front of the directives of the function it moves, an inserted instruction in
front of the one at its offset, and a placement in which a function that was
to stay moved, or one that was to move did not, must be refused.
`bench.placement_functions_smoke` lets that tool compile the library of the
build it runs in to assembly, which must give the build's object byte for
byte, put 0, 64 and 4096 bytes in front of `shewchuk_orient3d` and run each
placement once, and then move that function alone; the test reads the
addresses in the file the tool wrote. It then puts 0 and 4 bytes in front
of the product of five limbs by ten: if the file says that the function
did not move (it is aligned to 512 bytes with clang on arm64), the tool
must have named the second padding as the program of the first; if it
moved, it must not. Last, it runs every command of the tool that this page
shows in a code block, with `--no-run`: each must make its placements on
the build, so that a command which a change of the library has broken
fails the test (three of them stopped once the two products were aligned,
and the page went on showing them); the command with `--insert` is run
where the compiler is a clang, and `bench.placement_functions_unit` checks
on every leg that the tool has the options of these commands (a Release
build without a sanitizer, of GCC or of clang for arm64; not on Windows; a
Makefile or Ninja generator).
For [the harness's own placement](#the-harnesss-own-placement):
`bench.loop_placement` runs `tools/check_loop_placement.py` on the built
harness (each of the 20 timed loops has one branch to a multiple of 256
bytes in front of it and lies in the block behind that boundary, with one
call through a pointer, and no branch that goes back in it is the first
instruction of a 64-byte line or the last of the block; the summing loop
of the standard suite has at least eight instructions behind its call,
with every compiler; and no summing loop keeps its sum and its pointer in
the two registers of one pair, which the check reads from the loop:
[The registers of the summing loop](#the-registers-of-the-summing-loop)).
It judges all of
that on macOS for arm64, where the rule was measured; on other systems
for arm64 it judges where the loops lie and lists where their branches
do, how many instructions stand behind the call and which registers hold
the sum and the pointer; for other targets,
with MSVC, in an unoptimized or a sanitizer build
it reports itself as skipped, with the reason. In CI it is judged in full
in the two legs with Apple clang on macOS, the count behind the call
included, and in part in the two Linux legs for arm64; the builds of
GCC 16 and LLVM 22 on macOS, which are measured, have it where
`ctest` runs in their tree, and where `tools/bench_suite.py` measures
their program: the tool runs the same check first and does not measure
a program that fails it.
`negative_control.loop_placement` builds the same loops without their
place (`SHEWCHUK_BENCH_UNPLACED_LOOPS`) into a program that first runs the
contract test of the loops, and requires the check to refuse all 20: a
control of the first point of the check alone, since a loop without its
place is refused there and nothing else of it is read.
`negative_control.loop_registers` is the compiled control of the seventh
point: the same loops with the sum of the standard suite's summing loop
in `x19` and its pointer in `x20` (`SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER`),
in a program that first runs the contract test of the loops, so that a
loop with named registers is still the loop; the check must refuse the
four summing loops of the standard suite and pass the other sixteen
(where `bench.loop_placement` judges every point: macOS for arm64). The
points in between have no compiled control that is registered as a test;
they have the made-up loops of the next test.
`bench.loop_placement_tool` (`tools/test_check_loop_placement.py`) gives
the script made-up symbol tables and disassemblies in the two dialects it
reads, on every leg: loops of 5 to 15 instructions on the boundary pass,
and a loop with its closing branch at the start of the second, third or
fourth line of the block, at the end of the block, a loop that leaves its
block or starts in front of its boundary, a function without the branch
or with two, a boundary that is no multiple of 256, a loop without a call
or with two or with a direct one, and a program with fewer than 20 such
functions fail; the block behind a call that does not return is not read
as the code behind it; a summing loop passes with eight instructions
behind its call (GCC's, and the clangs' with their instruction that does
nothing) and fails with seven when eight are asked for, in the four
loops of the standard suite and in no other; the registers of the sum
and of the pointer are read from the loops as GCC 16 and the clangs
write them, also from the summing loops of the sign-returning functions
and from the loop that GCC 16 wrote for the harness of 26 November 2026,
which is refused (the sum in `x19`, the pointer in `x20`), as is the sum
next to the pointer the other way round and in another pair; the sum
next to the count or to the predicate's address, two neighbours of
different pairs (`x20`, `x21`) and a sum that is kept in memory pass; a
loop whose arguments are computed from its sum, and a summing loop of
two blocks, are refused; and a control with `--refused` succeeds only if
exactly the functions it names are refused. `bench.save_pair_probe` runs
`bench/save_pair_probe.cpp --check` (arm64 with GCC or clang), which
times nothing: the callees of a row of that probe differ in how they
save two registers and its loops in where they keep their sum, and every
combination must return the same sum of signs, so that a callee that
does not hand a register back, or a loop that sums something else, fails
it. `bench.suite_loops_unit` (`tools/test_suite_loops.py`, every leg)
gives `tools/bench_suite.py` the made-up programs of the test before:
the tool reads the loops on macOS for arm64 and nowhere else, records
the registers of the eight summing loops, does not go on to measure a
program whose summing loops keep the sum next to the pointer or have
seven instructions behind their call, or one it cannot read, and goes
on with `--allow-invalid` and a record that says refused; and
`tools/check_results.py` refuses a made-up file without that record, or
with one that says refused or not judged, and accepts one without it
for the one revision that was measured before. `bench.suite_reads_loops`
(the same file with `--programs`, where `bench.loop_placement` judges
every point: macOS for arm64) runs the tool on the harness of the build,
whose file must have the registers of its eight summing loops, no two of
one pair, and on the program of `negative_control.loop_registers`, which
it must refuse before it starts a process, writing nothing.
`bench.stack_placement` and
`bench.buffer_placement` (`bench/test_placement.cpp`) call each of the 20
loops from stacks of nine depths with a predicate that notes where its
stack pointer stands: it must stand at one place modulo 16,384 for every
depth, and at the offset asked for, for five offsets (the offset itself
is judged where the loops read the stack pointer and call with it where
they read it: GCC and clang for arm64 and x86-64, but not for Windows,
where a caller keeps room for the callee's arguments below it and the
predicates are called 32 or 48 bytes below the place; elsewhere the test
prints how far from the offset the place is), and
a loop of the test's own that does not place its stack must find nine
places for nine depths, without which the test could not see a loop that
lost its placement (skipped under AddressSanitizer, whose `alloca()`
takes more than it is asked for: the harness then says in its results
that the stack was not placed); a `PlacedBuffer` must start at its
offset, also after it grew, and every byte of a new one must read as the
value the harness writes when it takes the memory (also where the buffer
grew, where it moved to another offset, and where it is 16 MB that the
allocator asks the system for), a buffer that is kept must keep what
stands in it, and on macOS the system must call the first, the middle and
the last page of each buffer wired
([The pages of the inputs](#the-pages-of-the-inputs)). `bench.first_batch`
(`tools/check_first_batch.py`) runs two fresh processes of the 1996 code
and two of the library on `orient3d` of `delaunay3d_uniform` and requires
the chunks of the first batch to retire the instructions per call of the
chunks behind it; it judges where the harness counts what the system does
on behalf of the process (macOS on a machine of its own) and reports
itself as skipped elsewhere, with the reason, which is every hosted leg
of the CI. `bench.float_filter_pages` (`tools/check_chunk_pages.py`) is
that check for the other timed program
([The other timed program](#the-other-timed-program)). On every leg it
starts `float_filter_bench` once and requires the result to say what the
program did with the arrays of a chunk (`"buffers"` in its context), in
the words of a program that writes and wires them on its system. Where
the program counts what the system does on behalf of the process, it then
runs 40 fresh processes, five for each rotation of the kernels over the
chunks, on `orient3d` of `delaunay3d_uniform` and `incircle` of
`delaunay2d_uniform`, and fails if more of the 640 timed chunks of the
kernel `narrow` retire over 2,000 instructions above the median chunk of
their stream and process than six, or than three times the share of such
chunks of the three batch filters, counting the chunks that the program
kept. Where the counters do not count the kernel, and where the program
kept fewer than half of its chunks (at a low priority, as under
`taskpolicy -b`, it runs on efficiency cores and keeps none), that part
reports itself as skipped, with the reason, unless the first part failed:
so on every hosted leg.
`bench.first_batch_tool` (`tools/test_check_first_batch.py`)
gives the first script made-up results on every leg: the first batch of
the issue (14 of 27 chunks that read more) and one with four such chunks
are refused, three such chunks pass, chunks that read more behind the first
batch as in it (a busy machine) pass, and 21 of 27 are refused next to
them. It gives the second script made-up processes: eight chunks of the
narrowing of 320 with what 1 to 16 pages cost are refused next to four
interrupted chunks of the batch filters; six interrupted chunks of the
narrowing pass where no chunk of the batch filters is interrupted, and
seven do not; nine pass next to nine of the 960 of the batch filters and
ten do not; on a busy machine 16 of 320 pass next to 48 of 960 of the
batch filters, and so does a chunk in every process, which the check
cannot tell from the machine there, and two in every process do not; the
kernels whose instructions depend on the calls are not counted, nor is
a chunk that the program did not keep; fewer than 64 chunks judge
nothing, and neither does a program that kept no chunk; and a result
that says nothing of its buffers, one of
macOS that says they were not wired and one of Linux that says they were
are refused. And it gives `tools/check_code_behind.py` made-up programs.
`bench.code_behind` runs that script on the built harness (macOS, a
Makefile or Ninja generator): the code that was added to the harness
after its loops got their place (`bench/buffers.cpp`,
`bench/widest_workloads.cpp`) lies in a section of its own behind the
section of all other code, and the timed loops and the library's
predicates in front of it. `bench.page_aging_smoke` runs the experiment
of that section on 64 pages (macOS). `bench.sliver_widest_smoke` measures
the nine opt-in rows of the widest widths ([The sliver](#the-sliver)) at
a small scale, where a sum of signs that is not the 1996 code's is a
failure; `bench.suite_standard_set` runs `tools/bench_suite.py` as the
committed files are made, without `--workload`, and fails if a benchmark
of an opt-in workload is among its rows, and `bench.suite_named_workload`
requires the rows of two that are named. `bench.revision_moves_nothing` links the
harness a second time with the same objects and another revision string
and requires every symbol of the two programs at the same address
(`cmake/CheckSameLayout.cmake`), and that no source of the harness but
`bench/git_revision.cpp` includes the generated header (not with MSVC).
`bench.placement_smoke` (`tools/test_harness_placement.py --smoke`) starts
the built harness: every result says where the stack and the inputs
were, and what the harness did with its buffers when it took them
(`"buffers"`: written and, on macOS, wired), for the three kinds of loop;
the two options are taken and recorded, also by the latency and
the branching loops; the inputs lay where the option says, by the
address the harness handed to its loops (`"input_at"`), for four offsets
and for the three kinds of loop; the table of places that a latency loop
was handed and the two lists that a branching loop was handed lay on a
multiple of 16,384, by their addresses (`"table_at"`, `"lists_at"`), and
a run without such a loop reports neither; a whole triangulation of
`--end-to-end --impl recorded`, which runs no timed loop, reports its
stack as placed and no inputs, table or lists; offsets that cannot be
given are refused (exit
status 2); a copy at a path 13 characters longer, a larger environment
and longer arguments report the same placement; `tools/stack_scan.py`
scans the build over all five of its axes; and `tools/compare_revs.py`
compares the harness with a copy at a longer path and prints no note
about paths. `bench.stack_scan_unit` (the same file without arguments)
runs `tools/stack_scan.py` on a made-up program whose cycles depend on
the stack offset it is given (one thing changes at a time, the default
comes first and has the scan's environment variable empty, so that
`environment +N` is N characters more; the copies for longer paths have
longer names in one directory and do not stay) and the notes of
`tools/compare_revs.py` on made-up results: a side counts as placing its
stack only if every one of its processes says `"stack_placed": true`,
and a side of which some processes did not is named with their number;
a side of which a process says that its inputs, its table or its lists
did not lie where they were asked for (`"input_placed": false`) is named
with the number of those processes and with where they lay; two sides
that do not say the same of their buffers are named, with what each says,
and two that say the same, or nothing, are not; and a side
of a harness built with `SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER` is named,
with the sentence that the table then compares two conditions of the
summing loop and not two revisions
(on Windows, where the made-up program cannot be started,
those cases are skipped). It also gives `tools/check_results.py` made-up
files: one of the revision of the committed files need not say what its
harness did with its buffers, one of any other revision must, with the
value of its system, a file of `tools/float_filter_bench.py` as one of
`tools/bench_suite.py`, and the tool refuses a directory with a file
that does not. `bench.placement_scan_unit` and
`bench.placement_scan_smoke` also cover `--where harness` of
`tools/placement_scan.py`: the two paddings stand in front of the first
object and in front of the library, a library that moved in its 4 KiB
period is refused, and on the build the library keeps its place while the
code of the harness (`run_kernel()`) moves by the padding, or with GNU ld
for arm64 by the padding and whole periods of 4 KiB more (the stubs it
adds for an erratum of the Cortex-A53 come and go with the layout: one
such period was seen, and two).
`bench.readme_chart`,
`bench.comparator_table`, `bench.hosted_table`, `bench.delaunay_table` and
`bench.sign_table` check that the generated charts and tables agree with
the committed result files (`bench.comparator_table` also the list of
[comparators.md](comparators.md#speed) of the benchmarks on which a
comparator is faster than the library, and the three numbers of the
README's sentences about the comparators; `bench.sign_table` also that the
files of its table are of one revision and were measured as their names
say). Each of them reads the files of its own table.
`bench.results_one_revision` (`tools/check_results.py`) reads every timed
file of `bench/results`, those of the hosted runs too, and fails unless all
of them are of one revision and of an unmodified checkout, none was written
with `--allow-invalid`, the stack of the timed calls and the inputs lay
where the harness puts them, none is of a harness built for the other
condition of its summing loops (`SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER`),
every file of `tools/bench_suite.py` says that the timed loops of its
program were read, judged and passed before it was measured (but those
of the revision `5a51fb1`, measured before the tool read them:
[The registers of the summing loop](#the-registers-of-the-summing-loop)),
every file of `tools/bench_suite.py` and of
`tools/float_filter_bench.py` that is not of `5a51fb1` says that its
harness wrote its buffers and, on macOS, wired them, and
[The baseline](#the-baseline) names that revision: a file measured again
alone, at another commit, does not pass unseen. Nothing in CI judges
performance; the
workflow of the [x86-64](#x86-64) section is separate and started by hand.
