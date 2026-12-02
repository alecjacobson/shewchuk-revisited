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
(Windows, most virtual machines including hosted CI runners, Linux with a
restrictive `perf_event_paranoid`) the harness says so, measures wall-clock
nanoseconds only, and labels every output `wall-clock`. Wall-clock numbers are
never evidence for or against a change. The Linux counter path has so far only
been exercised on machines that refuse it; treat its first real numbers with
care.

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

The tags name the reference's stages. The library has no stages B, C and D
of `orient3d`, `incircle` and `insphere`: it decides every input with those
tags in its exact integer stage, in the tier their width selects
(`docs/proofs/integer-stage.md`). `orient2d` keeps its stages B and C, and
the integer stage decides the inputs tagged D:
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
integer stage hold. Such a call of `orient3d`, `incircle` or `insphere` is
decided by the wide tier of the integer stage, which computes with as many
limbs as the width needs. A call of `orient2d` is decided by stage D of 1996
if its coordinates are inside the floating-point domain
([proofs/input-domain.md](proofs/input-domain.md), section 5) and by the wide
tier if they are not. The 1996 code decides all of them in its adaptive
stages, and so did the library, inside the floating-point domain, until
those stages of the three predicates were removed: [what that
cost](#the-sliver-before-and-after) is below. The `sliver` workloads are a
micro-benchmark of exactly that class. They are opt-in: a run measures them
only when they are named with `--workload`, so the standard set, the result
files and the charts are unaffected.

| Workload | Definition |
|---|---|
| `sliver` | cases of the `wide_span` families of the corpus (two exponent bands at least 269 binades apart: exactly degenerate, every coordinate moved by up to 2 ulps, one coordinate moved by up to 2^51 ulps) that are at least 318 bits wide and that the first filter leaves open (for `orient2d`: that reach stage D). Inside the floating-point domain |
| `sliver_B`, `sliver_Bx`, `sliver_C`, `sliver_D` | the `sliver` cases the reference decides in that stage (not `orient2d`, whose `sliver` is all stage D) |
| `sliver_widest` | the same kind of case with the bands as far apart as the floating-point domain of each predicate allows (`widest_span` families, which are not part of the corpus) |
| `sliver_shifted`, `sliver_widest_shifted` | the cases of `sliver` and of `sliver_widest` with every coordinate multiplied by 2^100: the same scaled integers and the same sign, outside the floating-point domain (the largest exponent is above 201) |

```sh
build/bench/bench_predicates --impl library \
  --workload sliver,sliver_B,sliver_Bx,sliver_C,sliver_D,sliver_shifted,sliver_widest,sliver_widest_shifted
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

The shifted workloads draw the same cases as the workloads they are named
after. The reference classifies each case before the shift (it is not exact
outside the floating-point domain), and the checksum of a shifted workload is
the reference's on the unshifted cases, which have the same signs.

#### The sliver, before and after

Until the adaptive stages B, C and D of 1996 were removed from `orient3d`,
`incircle` and `insphere`, they decided the sliver inside the floating-point
domain. This is what the removal cost and gained on exactly that class: CPU
cycles per call with the 1996 stages → with the wide tier, and the ratio
(12 interleaved rounds of `tools/compare_revs.py`, Apple M4):

| predicate | workload | Apple clang 21 | GCC 16 | LLVM 22 |
|---|---|--:|--:|--:|
| orient3d | `sliver` | 1,878 → 2,083 (1.11) | 1,792 → 2,034 (1.14) | 1,850 → 2,054 (1.11) |
| orient3d | `sliver_B` | 479.1 → 2,072 (4.32) | 451.2 → 2,050 (4.54) | 477.5 → 2,039 (4.26) |
| orient3d | `sliver_Bx` | 452.9 → 2,068 (4.57) | 421.0 → 1,993 (4.75) | 450.3 → 2,034 (4.52) |
| orient3d | `sliver_C` | 715.2 → 2,098 (2.93) | 686.1 → 2,035 (2.96) | 729.4 → 2,062 (2.82) |
| orient3d | `sliver_D` | 4,095 → 2,099 (0.51) | 4,077 → 2,073 (0.51) | 4,128 → 2,061 (0.50) |
| orient3d | `sliver_widest` | 1,832 → 3,194 (1.74) | 1,795 → 3,182 (1.77) | 1,755 → 3,199 (1.82) |
| incircle | `sliver` | 4,026 → 3,271 (0.81) | 4,014 → 3,243 (0.81) | 4,119 → 3,232 (0.78) |
| incircle | `sliver_B` | 354.0 → 3,232 (9.13) | 338.7 → 3,252 (9.60) | 388.1 → 3,195 (8.23) |
| incircle | `sliver_Bx` | 1,076 → 3,262 (3.03) | 1,066 → 3,217 (3.02) | 1,112 → 3,222 (2.90) |
| incircle | `sliver_C` | 1,772 → 3,288 (1.86) | 1,770 → 3,238 (1.83) | 1,843 → 3,249 (1.76) |
| incircle | `sliver_D` | 11,379 → 3,284 (0.29) | 11,282 → 3,269 (0.29) | 11,630 → 3,240 (0.28) |
| incircle | `sliver_widest` | 4,128 → 4,228 (1.02) | 4,027 → 4,506 (1.12) | 4,177 → 4,292 (1.03) |
| insphere | `sliver` | 21,197 → 9,564 (0.45) | 21,211 → 9,343 (0.44) | 21,446 → 9,423 (0.44) |
| insphere | `sliver_B` | 3,022 → 9,508 (3.15) | 3,014 → 9,364 (3.10) | 3,018 → 9,358 (3.10) |
| insphere | `sliver_Bx` | 3,696 → 9,458 (2.56) | 3,697 → 9,303 (2.51) | 3,673 → 9,316 (2.53) |
| insphere | `sliver_C` | 9,398 → 9,642 (1.02) | 9,394 → 9,341 (0.99) | 9,411 → 9,480 (1.01) |
| insphere | `sliver_D` | 46,669 → 9,618 (0.21) | 46,822 → 9,384 (0.20) | 47,258 → 9,454 (0.20) |
| insphere | `sliver_widest` | 20,424 → 9,569 (0.47) | 20,378 → 9,399 (0.46) | 20,609 → 9,415 (0.46) |

- `insphere`: the wide tier takes 0.44 to 0.47 of the time, at every width
  the domain admits. It costs the same for every case of a width; the 1996
  stages cost 3,000 cycles where stage B decides and 47,000 where the exact
  stage does.
- `incircle`: 0.78 to 0.81 of the time with six limbs per difference (318 to
  381 bits), and 1.02 to 1.12 times the time with seven (the widest the
  domain admits). The cases stage B of 1996 decides take eight to ten times
  as long, the cases its exact stage decides take 0.28 of the time.
- `orient3d`: slower on average, 1.11 to 1.14 times the time with six limbs
  and 1.74 to 1.82 times with eight (the widest the domain admits). Its 1996
  stages are cheap: two thirds of these cases cost them 420 to 730 cycles,
  and only the cases of the exact stage (a third) cost more than the wide
  tier, twice as much. The stages were removed all the same: the class is
  not reached by any of the standard workloads, the predicate then has one
  route behind its first filter like the other two, and its worst case
  halves. Keeping `orient3dadapt()` is the alternative (about 8 KB of code).
- `orient2d` keeps stage D: 210 to 220 cycles, against 456 to 475 for the
  wide tier at the same width (`sliver_shifted`) and 1,066 to 1,088 at 633
  to 654 bits (`sliver_widest_shifted`).

The other way to decide the sliver without the 1996 stages, more fast tiers
compiled for a fixed number of limbs (6, 7 and 8, in front of the wide
tier), was measured as well and not taken. It is faster than the wide tier,
0.52 to 0.68 of its time, and faster than the 1996 stages except for
`orient3d` at eight limbs (1.13 to 1.17 times their time); for `orient2d` a
compiled tier with six limbs takes 270 to 312 cycles, more than stage D. It
costs about 36 KB of code per tier (108 KB for the three with Apple clang,
on a library of 124 KB), for a class of input that no workload here reaches.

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
`bench.suite_smoke` and `bench.compare_smoke` at a tiny scale. They show that
the code runs on every platform, including the wall-clock fallback. Nothing in
CI judges performance.
