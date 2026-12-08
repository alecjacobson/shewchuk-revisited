# Comparators

Other exact implementations of the four predicates, plugged into the same
harness as the 1996 reference and this library: the differential test checks
their signs against the exact oracle, and `bench_predicates --impl NAME`
measures them on the same workloads.

**Timings:** a chart of every library against the 1996 code is at the top of
[benchmarking.md](benchmarking.md), and the table of cycles per call is in
its section [Comparators](benchmarking.md#comparators).

Nothing of the comparators is in this repository. They are downloaded when
the build is configured with the option below, at the pinned versions of the
table, and each archive is verified by its SHA-256
(`comparators/CMakeLists.txt`). The licenses in the table are those of the
downloaded code and apply to whoever builds and runs it.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSHEWCHUK_BUILD_COMPARATORS=ON
cmake --build build -j 10
ctest --test-dir build -R '^comparator[.]' --output-on-failure
build/bench/bench_predicates --impl indirect
```

The option is off by default: the library, the default build and its tests
need no network and no third-party code. With it on, the configuration
downloads about 6 MB (13 MB on arm64) and prints one line per comparator: its
version and flags, or why it was skipped. CGAL needs the Boost headers, GMP
and MPFR on the machine (`brew install boost gmp mpfr`,
`apt install libboost-dev libgmp-dev libmpfr-dev`); without them it is
skipped. A comparator can be left out with `-DSHEWCHUK_COMPARATOR_<NAME>=OFF`.
`gmp_rational` is not downloaded code: it is built whenever GMP is found.

## What is compared

| `--impl` | Upstream | Pinned version | License | Entry points |
|---|---|---|---|---|
| `indirect` | [Indirect_Predicates](https://github.com/MarcoAttene/Indirect_Predicates) with its numeric kernel [NFG](https://github.com/MarcoAttene/nfg); on arm64 also [SIMDe](https://github.com/simd-everywhere/simde), which NFG includes there | commits `f8f243d18a6851fe3128b7e09af5b3574259d700` and `aeec97547a67dc6904ab84b39b15d20c6d62f65a`; SIMDe 0.8.2 (`71fd833d9666141edcd1d3c109a80e228303d8d7`) | LGPL 3.0 or later; SIMDe: MIT | `orient2d`, `orient3d`, `IPs::incircle`, `IPs::inSphere` on double coordinates |
| `geogram` | Geogram's PCK predicates, standalone distribution [geogram.psm.Predicates](https://github.com/BrunoLevy/geogram.psm.Predicates) | commit `8468ac11314dd4356a31dbf8b5f59ae29980e7e6` | BSD 3-Clause | `GEO::PCK::orient_2d`, `orient_3d`, `in_circle_2d_SOS`, `in_sphere_3d_SOS` |
| `cgal` | [CGAL](https://github.com/CGAL/cgal), `Exact_predicates_inexact_constructions_kernel` | release 6.2.1 (`CGAL-6.2.1-library.tar.xz`) | LGPL 3.0 or later (the kernel packages) | `CGAL::orientation` (2D, 3D), `side_of_oriented_circle`, `side_of_oriented_sphere` |
| `geometric_predicates` | [GeometricPredicates](https://github.com/wlenthe/GeometricPredicates), a C++ template port of the 1996 code | commit `ebc50200a90684e045419ce1bb634524eb63704c` | BSD 3-Clause | `predicates::adaptive::orient2d`, `orient3d`, `incircle`, `insphere` |
| `gmp_rational` | the suite's second oracle (`tests/oracle_gmp.cpp`): the determinant evaluated with GMP rationals | the GMP installed on the machine (6.3.0 for the committed results) | this repository's code; GMP: LGPL 3.0 or later / GPL 2.0 or later | - |

How each one works, as far as it matters for reading the numbers:

- **Indirect_Predicates**: a semi-static floating-point filter; then
  expansion arithmetic (for `inSphere`: none); then a big-float number type
  that allocates.
- **Geogram PCK**: a generated floating-point filter that scales its error
  bound by the largest input difference, found with comparisons and
  branches; then expansion arithmetic on the full formula.
- **CGAL EPICK**: a static filter, then interval arithmetic, then exact
  rational arithmetic on GMP numbers.
- **GeometricPredicates**: the stages of the 1996 code as C++ templates over
  fixed-size expansion types. Where the compiler says that `std::fma` is fast
  (arm64, and x86-64 when FMA is enabled) the product's rounding error comes
  from one fused multiply-add instead of Dekker's splitting.
- **GMP rationals**: no filter. A reference point for "exact, and no effort
  spent on speed".

## Flags

Each comparator is one translation unit, `comparators/<name>.cpp`, compiled
with the build type's optimization flags (`-O3 -DNDEBUG` in Release, as
everything else) followed by the floating-point flags its upstream
prescribes. The harness prints them (`bench_predicates --list`) and records
them in every result file (`implementation_description`).

| `--impl` | Floating-point flags | Where they come from |
|---|---|---|
| `indirect` | `-frounding-math -ffp-contract=off` (MSVC: `/fp:strict`); on x86-64 also `-mavx2 -mfma` | the `README.md` and `CMakeLists.txt` of the pinned commit. AVX2 with FMA is upstream's default for x86-64; the harness reports the comparator as unavailable on a CPU without them |
| `geogram` | `-ffp-contract=off` (MSVC: `/fp:strict`), `GEO_STATIC_LIBS` | the `CMakeLists.txt` of the pinned commit |
| `cgal` | GCC: `-frounding-math`; clang: none; MSVC: `/fp:strict /fp:except-` | `cmake/modules/CGAL_SetupCGALDependencies.cmake` of the release; linked with GMP and MPFR, as CGAL's own configuration does. `NDEBUG` turns CGAL's assertions off |
| `geometric_predicates` | `-ffp-contract=off` (MSVC: `/fp:strict`) | upstream names no flags. It uses the error-free transformations of the 1996 code, which a contracted multiply-add breaks, so it gets the flag this project gives the reference |

## Sign conventions and contracts

The wrappers adapt the argument order and the sign to those of the 1996
functions and do nothing else. That the adaptation is right is not argued
but tested: the `comparator.*` tests run every wrapper against the exact
oracle on the whole quick corpus (760,000 cases).

- CGAL's 3D orientation and oriented-sphere test, Geogram's `orient_3d` and
  Indirect_Predicates' `orient3d` and `inSphere` have the opposite sign of
  the 1996 functions. The wrappers negate.
- Geogram has no in-circle or in-sphere test that reports a degenerate input:
  `in_circle_2d_SOS` and `in_sphere_3d_SOS` break ties with a symbolic
  perturbation and never return zero.
- Geogram's `in_circle_2d_SOS` answers "is the last point inside the circle
  through the other three" whatever the orientation of the three: the 1996
  sign times the sign of `orient2d` of the triangle.
- Geogram's `in_sphere_3d_SOS` requires a tetrahedron that is positive for
  its own `orient_3d`. On other tetrahedra its filter and its exact stage use
  different conventions and its answers mean nothing. The cost of a call does
  not depend on the orientation.

The last three are not hidden behind extra work in the wrapper, which would
make Geogram look slower than it is. The table of implementations declares
them instead (`perturbs_zero`, `unoriented`, `required_base_orientation` in
`tests/implementations.h`), and the drivers act on the declaration:
`tests/judge.h` compares an unoriented answer with the exact sign times the
exact orientation, skips inputs outside a declared precondition, and counts
a nonzero answer for an exact zero separately where a perturbation is
declared; `bench_predicates` does not compare the sign checksum for those
predicates (`"checksum_checked": false`).

## Exactness

Wrong signs against the exact oracle on the quick corpus, 760,000 cases, all
inside the input domain the 1996 paper states (every coordinate zero or with
a binary exponent in [-142, 201]). The counts are the same with Apple clang
21 and GCC 16 on arm64. Reproduce with
`build/tests/differential --impl NAME --tier quick --comparator`, which also
prints the first wrong cases as hexadecimal floats.

| `--impl` | `orient2d` (195,000) | `orient3d` (185,000) | `incircle` (195,000) | `insphere` (185,000) |
|---|--:|--:|--:|--:|
| `indirect` | 0 | 0 | 0 | 0 |
| `cgal` | 0 | 0 | 0 | 0 |
| `geogram` | 0 | 0 | 0 of the 168,295 comparable | 0 of the 82,580 inside its precondition |
| `geometric_predicates` | 0 | **17,506 wrong** | 0 | 0 |
| `gmp_rational` | 0 | 0 | 0 | 0 |

**Geogram** is exact on this corpus within its own contracts (previous
section). For `incircle`, 26,705 cases have a collinear triangle, for which
an orientation-free in-circle test has no defined answer; of the others,
49,709 are exactly cocircular and get a nonzero sign from the symbolic
perturbation. For `insphere`, 102,420 cases have a tetrahedron that is flat
or of the orientation `in_sphere_3d_SOS` does not accept; of the others,
25,197 are exactly cospherical and get a perturbed sign. A caller that needs
to know that four points are cocircular cannot get that from Geogram.

**GeometricPredicates returns wrong signs from `orient3d`**, on inputs that
are inside the 1996 domain: 16,339 times a nonzero sign for exactly coplanar
points and 1,167 times the opposite of a nonzero sign. Its other three
predicates agree with the oracle everywhere. The wrong results are confined
to these generator families of `orient3d` (none in the uniform,
near-degenerate or lattice families), with both compilers:

| generator family | wrong | of |
|---|--:|--:|
| `shared_coordinates` | 595 | 10,000 |
| `degenerate_wide` | 4,506 | 10,000 |
| `degenerate_wide_ulps` | 74 | 10,000 |
| `degenerate_wide_one_coordinate` | 1,898 | 10,000 |
| `degenerate_53bit` | 4,656 | 10,000 |
| `mixed_magnitudes` | 886 | 10,000 |
| `threshold_mixed_magnitudes` | 13 | 1,250 |
| `threshold_degenerate_wide` | 328 | 1,250 |
| `wide_span_degenerate` | 2,821 | 10,000 |
| `wide_span_degenerate_ulps` | 144 | 10,000 |
| `wide_span_degenerate_one_coordinate` | 1,300 | 10,000 |
| `wide_span_box_ulps` | 84 | 10,000 |
| `threshold_wide_span` | 201 | 1,250 |

(Counted before the exponent bands of the `wide_span` families were moved
further apart and the `span_tier_4` and `span_tier_5` families were added;
the rows of those families have not been counted again.)

One reproducer (coordinates of a, b, c, d as hexadecimal floats; the points
are exactly coplanar and `predicates::adaptive::orient3d` returns a negative
value):

```
orient3d 0x1p+1 0x1p+1 0x1.f7c883ec0b782p+27  0x1p+1 -0x1.48550a13c39cap-1 0x1.f7c883ec0b782p+27  0x1p+1 0x1p+1 0x1.f7c883ec0b782p+27  -0x1.48550a13c39cap-1 0x1.f7c883ec0b782p+27 0x1p+1
```

The benchmark marks every workload on which this shows in the sign checksum
(†). The cause was not investigated, and no upstream report has been filed
from this project.

### On the calls of a triangulation

The corpus is made of independent cases. The calls of an algorithm are
another kind of input, and the benchmark replays the calls of sixteen
Delaunay triangulations
([benchmarking.md](benchmarking.md#comparators-on-the-streams)). On every
one of those calls each comparator's sign was compared with this library's,
by the same rule as above (`tests/judge.h`):
`build/bench/delaunay_streams --comparators indirect,geogram,cgal,geometric_predicates`.
Calls on which the comparator's sign is not the library's, of 183,111,611
(8 December 2026, commit `80c2ba5`; the same counts with Apple clang 21 and
GCC 16 on arm64; Apple clang 21 judged the twelve streams of the short walk
one commit earlier, at `1cdd7b3`, which differs in the size of the
long-walk workloads only):

| `--impl` | `orient2d` (109,517,747) | `orient3d` (24,123,788) | `incircle` (25,959,032) | `insphere` (23,511,044) |
|---|--:|--:|--:|--:|
| `indirect` | 0 | 0 | 0 | 0 |
| `cgal` | 0 | 0 | 0 | 0 |
| `geogram` | 0 | 0 | 0; 833,900 exact zeros get a perturbed sign | none can be compared |
| `geometric_predicates` | 0 | 0 | 0 | 0 |

- **No wrong sign from any of them.** GeometricPredicates' `orient3d`
  returns the library's sign on all 24 million calls: the point sets of the
  triangulations have none of the coordinates on which it is wrong above
  (the widest call is 105 bits wide).
- **Geogram's `in_sphere_3d_SOS` is asked nothing it answers.** The
  triangulator keeps every tetrahedron positive for the 1996 `orient3d`, and
  the function requires the other orientation (above): all 23,511,044
  in-sphere calls are outside its precondition. A triangulator written for
  Geogram would hand it the tetrahedron in the other order; this one, which
  is written for the 1996 signs and refuses an implementation that declares
  another contract, never builds a triangulation with it, and the benchmark
  of its `insphere` on the streams is the cost of calls whose answers mean
  nothing.

The test `bench.delaunay_comparators_smoke` repeats the comparison on small
triangulations, with the GMP rationals too, wherever the comparators are
built.

### Beyond the corpus: the exponent range

`build/tests/test_input_domain --sweep NAME [STEP]` rescales a slice of the
corpus (about 460 cases per predicate) by powers of two, so that the largest
coordinate has binary exponent T, or the lowest set bit of any coordinate is
2^T, and compares with the oracle. The first T at which a wrong result
appears, going up from 150 and down from -150:

| | `orient2d` | `orient3d` | `incircle` | `insphere` |
|---|---|---|---|---|
| this library | none / none | none / none | none / none | none / none |
| the 1996 code (`reference`) | 511 / -538 | 340 / -359 | 255 / -269 | 204 / -215 |
| `indirect` | 511 / -538 | 341 / -359 | none up to 1023 / -270 | 222 / -215 |
| `geogram` (every second T) | 512 / -538 | 342 / -360 | **170 / -180** | 204 / -216 |
| `cgal` (every fifth T) | none / none | none / none | none / none | none / none |
| `geometric_predicates` | 512 / -538 | wrong everywhere (above) | 255 / -269 | 204 / -215 |

The 1996 domain corresponds to T <= 201 and T >= -194. Two things stand out:

- **This library and CGAL had no wrong result anywhere in the sweep**, up to
  the largest and down to the smallest doubles. For this library that is the
  contract, proved in [proofs/input-domain.md](proofs/input-domain.md) and
  tested far beyond this sweep (`library.input_domain`): the exact sign for
  every finite input. Before it had its input-domain guard it had the limits
  of the 1996 code, whose floating-point stages it uses. For CGAL it is an
  observation on this sample.
- **Geogram's `in_circle_2d_SOS` returns wrong signs inside the 1996
  domain**, for coordinates of magnitude 2^170 and above (exact at 2^168)
  and for coordinates whose lowest set bit is 2^-180 or below (exact at
  2^-178), silently: the results are finite. The limits are those of a
  formula of degree 6 in the coordinates (1024 / 6 and 1074 / 6), where the
  1996 formulation has degree 4. Whether Geogram documents an input domain
  was not checked: this is an observed difference in domain, not a claim
  that Geogram breaks a promise. One reproducer
  (a, b, c, d; d is inside the circle through the counterclockwise triangle
  a, b, c and Geogram answers "outside"):

  ```
  incircle 0x1.e9f3db6dd845cp+170 0x1.6dff5e5e1e554p+170  0x1.e9ac65e39eb1p+167 0x1.7c9c388772f98p+170  -0x1.bbcae50862e2p+169 0x1.f8171bdc2adfp+169  -0x1.8eabe31701058p+168 -0x1.c03c7c2e15d1ap+170
  ```

Outside its limits the 1996 code returns NaN or an infinity when an
intermediate overflows (never a finite wrong sign on this sample) and a
silently wrong sign when one underflows; Indirect_Predicates, Geogram and
GeometricPredicates return silently wrong signs in both directions.

These are observations on a sample, not statements about what any of these
libraries guarantees.

## Speed

The table for the main workloads is in
[benchmarking.md](benchmarking.md#comparators); the result files in
`bench/results/` hold every workload. In short, on an Apple M4:

- On mixtures of random and near-degenerate inputs (`mix_easy`,
  `mix_surface`) and on the hardest cases (`stage_D`) this library is the
  fastest of the exact implementations for every predicate and both
  compilers. On `stage_D` the margin over the best comparator is 1.3x to 2.0x
  for `orient2d` and 6x to 10x for the other three predicates.
- **On uniform random input it is level with the best or ahead, with two
  exceptions, both with Apple clang and both small.** GeometricPredicates
  is 3% faster for `incircle`, and Indirect_Predicates is 2% faster for
  `orient2d` (4.12 cycles against 4.21, a tenth of a cycle; with GCC the
  library is 19% ahead there by the medians, on a row of
  Indirect_Predicates that has a second value in single processes: 5.01
  cycles in nine of the ten of its file and 4.22, level with the library,
  in one). For `insphere` the library is 1.2x ahead of
  the best comparator with both compilers since its first filter works on
  pairs of doubles; before, Indirect_Predicates' was 9% faster with Apple
  clang. (That is the condition of the tables. With the sum of the
  harness's loop next to its pointer, GCC's Indirect_Predicates reads
  60.2 cycles there for 29.7, the best comparator is then
  GeometricPredicates at 33.9, and the library is 1.4x ahead:
  [Fairness](#fairness), the point about the registers of the loop.)
- **On inputs whose coordinates have very different exponents
  (`wide_exponents`) it is the fastest for `orient3d`, `incircle` and
  `insphere`** (1.5x to 6.1x over the best comparator) since the integer
  stage has tiers up to 317 bits, **and loses for `orient2d`**, where
  Indirect_Predicates is 1.37x to 1.38x faster.

**On the calls of a Delaunay triangulation** the picture is the same, by one
measurement of 8 December 2026 that is not yet in the committed files
([benchmarking.md](benchmarking.md#comparators-on-the-streams)): the
library is the fastest or within 5% of the fastest on every stream that a
first filter decides, and far ahead where points are rounded (15 to 19
cycles per in-circle test on a rotated grid against 39 to 67 for the best
comparator). One row goes the other way with both compilers:
Indirect_Predicates' `orient2d` on a long walk across the rotated grid, 4.55
cycles against 5.74 with Apple clang and 5.30 against 5.81 with GCC, for the
reason of the `orient2d` rows of the list below.

Every benchmark, of all workloads, on which a comparator beats the library by
more than 2% (`tools/comparator_table.py --losses`). The comparators' numbers
and the library's are medians of separate sessions, and of two programs
([Fairness](#fairness)). The paired same-session comparisons made for an
earlier version of the library were not repeated, but for the three rows of
`orient2d` that are new in the list: in the comparators' program and one
session the library takes 1.0214 [1.0206, 1.0222], 1.0214 [1.0211, 1.0227]
and 1.0219 [1.0214, 1.0220] times Indirect_Predicates' cycles on `uniform`,
`stage_A0` and `stage_A` (`tools/compare_revs.py --impl-a indirect --impl-b
library --pred orient2d`, 12 rounds, Apple clang 21), and 0.94 times on
`mix_easy`:

<!-- comparator-losses:begin -->
| compiler | predicate | workload | comparator | its cycles | this library | library / comparator |
|---|---|---|---|--:|--:|--:|
| Apple clang 21 | `orient2d` | `uniform` | Indirect_Predicates | 4.1 | 4.2 | 1.02x |
| Apple clang 21 | `orient2d` | `wide_exponents` | Indirect_Predicates | 6.4 | 8.8 | 1.37x |
| Apple clang 21 | `orient2d` | `degenerate_lattice` | Indirect_Predicates | 21.4 | 25.6 | 1.20x |
| Apple clang 21 | `orient2d` | `stage_A0` | Indirect_Predicates | 4.1 | 4.2 | 1.02x |
| Apple clang 21 | `orient2d` | `stage_A` | Indirect_Predicates | 4.1 | 4.2 | 1.02x |
| Apple clang 21 | `orient2d` | `stage_Bx` | Indirect_Predicates | 21.5 | 23.2 | 1.08x |
| Apple clang 21 | `orient2d` | `degenerate_lattice` | GeometricPredicates | 22.6 | 25.6 | 1.13x |
| Apple clang 21 | `orient2d` | `stage_B` | GeometricPredicates | 17.2 | 19.4 | 1.13x |
| Apple clang 21 | `incircle` | `uniform` | GeometricPredicates | 11.5 | 11.8 | 1.03x |
| GCC 16 | `orient2d` | `wide_exponents` | Indirect_Predicates | 6.9 | 9.4 | 1.38x |
| GCC 16 | `orient2d` | `degenerate_lattice` | Indirect_Predicates | 21.2 | 25.0 | 1.18x |
| GCC 16 | `orient2d` | `stage_Bx` | Indirect_Predicates | 21.3 | 22.3 | 1.05x |
| GCC 16 | `orient2d` | `stage_C` | Indirect_Predicates | 25.2 | 27.5 | 1.09x |
| GCC 16 | `orient2d` | `degenerate_lattice` | GeometricPredicates | 23.4 | 25.0 | 1.07x |
| GCC 16 | `orient2d` | `degenerate_53bit` | GeometricPredicates | 53.0 | 59.3 | 1.12x |
| GCC 16 | `orient2d` | `stage_B` | GeometricPredicates | 16.0 | 18.4 | 1.15x |
| GCC 16 | `orient3d` | `degenerate_lattice` | GeometricPredicates | 93.2 | 101 | 1.09x |
<!-- comparator-losses:end -->

What the comparators do differently there, as far as their code was read
(none of this was confirmed by profiling):

- `orient2d` on `wide_exponents` (Indirect_Predicates): after the filter it
  goes straight to one exact expansion evaluation. The library runs stages B
  and C first and then scales the coordinates for its integer stage.
- `orient2d` on exactly degenerate lattice inputs and on the inputs of
  stages B, Bx and C (Indirect_Predicates, GeometricPredicates): their
  expansion evaluation behind the filter costs 16 to 25 cycles, less than
  the library's path through its own stages (18 to 28).
- `orient2d` on uniform input and on the inputs of stages A0 and A
  (Indirect_Predicates, Apple clang): nothing that was found in the code.
  Both do a handful of operations there. The summing loop of the harness
  has one instruction more behind its call than it had
  ([benchmarking.md](benchmarking.md#what-the-harness-reads-now)), and in
  it the library's first test reads a tenth of a cycle more (4.21 for
  4.11) and Indirect_Predicates' four hundredths (4.12 for 4.08: the
  comparators' program with a loop of seven and with the loop it has,
  12 rounds). With the loop before, the two were within 1%.

The slow sides of the comparators, for balance: Geogram's filters cost 40 to
100 cycles on random input (their error bound needs the largest input
difference, found with data-dependent branches, which never-repeated inputs
make unpredictable); CGAL's static filter costs 28 to 94 cycles; and
everything behind the first filter costs each comparator hundreds to tens of
thousands of cycles where the library's integer stage takes 70 to 720.

## Fairness

- Same compiler, same `-O3`, same machine, same never-repeated inputs, same
  call scenario for everyone: a function pointer into separately compiled
  code, no link-time optimization.
- That scenario is the one this library and Geogram are made for. CGAL,
  Indirect_Predicates and GeometricPredicates are header-only and are
  normally inlined into the caller. Here they are compiled into their
  wrapper and the wrapper is called, so they pay the call that a compiled
  library pays: 3.0 to 3.6 cycles per call, the harness's own
  `--impl overhead` figure, which is included in every number of every
  column. On the cheapest workloads (5 to 15 cycles) that is a large share.
  Not every one of their functions is inlined into its wrapper. Read in
  the sixteen wrappers of each of the two programs (GCC 16 and Apple
  clang 21; `objdump -d
  --disassemble-symbols=_shewchuk_comparator_<name>_<predicate>` on
  `bench_predicates`, the stubs of GCC's link resolved with `otool -Iv`):
  with both compilers Indirect_Predicates' `incircle` and `inSphere` and
  all four functions of GeometricPredicates stay functions of their own,
  which the wrapper calls (the four wrappers of GeometricPredicates are
  ten instructions each); with Apple clang so do CGAL's static filters of
  `orient3d`, `incircle` and `insphere`, behind wrappers of 43, 32 and 48
  instructions that store the points and call them, where GCC inlines
  all four of CGAL's (294 to 471 instructions) and Apple clang its
  `orient2d`. A call of the harness is two calls there.
  Indirect_Predicates' `orient2d` and `orient3d` are inlined by both.
  (Geogram, which is made to be called, is one call or two as well: GCC
  inlines its `orient_2d`, `orient_3d` and `in_circle_2d_SOS` into the
  wrapper and calls `in_sphere_3d_SOS`; with Apple clang each of the
  four wrappers calls, the one of `in_circle_2d_SOS` its filter.)
  Inlined into a loop over
  independent queries they would also overlap more with the caller's work.
  This was not measured.
- CGAL's wrapper builds `Point_2` / `Point_3` objects from the coordinates on
  every call. A program that stores CGAL points does not.
- Geogram's two "simulation of simplicity" predicates do more than the
  others on an exactly degenerate input: they also resolve the tie.
- The comparators were built with the flags above and nothing was tuned
  further, for or against. In particular Indirect_Predicates on arm64 runs
  its SSE/AVX intrinsics through SIMDe, as its upstream sets it up.
- Two programs. The comparators' numbers are of a program that has the
  comparators linked in; the 1996 code's and the library's are of the
  program that a build of the project gives
  ([benchmarking.md](benchmarking.md#comparators)).
- The timed loop and the place of the code move a comparator's rows as
  they move the library's, and they were chosen on the library's rows
  ([benchmarking.md](benchmarking.md#the-harnesss-own-placement)), not on
  the comparators'. Measured with Apple clang, the comparators' program
  with a summing loop of seven instructions behind its call against the
  same program with the loop of eight that the harness has (12 rounds):
  Indirect_Predicates' `insphere` on random points reads 28.75 cycles and
  30.33 (1.054 [1.039, 1.057]), CGAL's 96.37 and 93.49 (0.970 [0.969,
  0.972]), Geogram's `orient2d` 44.68 in both. Over the 16 places that
  the loop can have, Indirect_Predicates' row reads 29.6 to 30.4 and
  CGAL's 93.4 to 93.7. Why one instruction of the loop moves these rows
  and none of the library's is the next point for Indirect_Predicates,
  and is not known for CGAL, whose row follows the number of instructions
  behind the call whichever registers the loop uses (95.2 with seven,
  92.4 with eight, 93.4 with nine). With GCC, GeometricPredicates'
  `orient2d` reads whole cycles more or less from one link to the next and
  from one process to the next (7.0 to 10.0 on the inputs of stage A0 over
  nine links). Pull requests #142 and #146 have the tables.
- **The registers of the harness's loop are part of a comparator's number,
  and for two functions with GCC they decide it.** The loop sums the signs
  it gets and advances a pointer, and keeps both in registers. A function
  that saves registers of its caller on every call, also on one that its
  first filter decides, takes both through its stack frame
  ([benchmarking.md](benchmarking.md#the-registers-of-the-summing-loop)).
  With GCC that is Indirect_Predicates' `incircle` and `inSphere`: they
  save `x19` and `x20` with one instruction, `stp x19, x20`, and by what
  was measured the Apple M4 hands such a store on to the load that
  restores the two as a whole. A loop with its sum in
  one of the two and its pointer in the other therefore gets its pointer
  back only when the sum is known, the sum waits for the result of the
  call before, and two calls are under way at a time where otherwise as
  many are as the processor has room for. The two rows read **13.6 and
  29.7 cycles on random points in the tables here, which are of a loop
  that keeps the two apart, and 39.3 and 60.2 with the sum next to the
  pointer** (88.4 and 253 for 62.2 and 222 on `mix_easy`, where 2 calls of
  100 leave the filter; 89.3 and 531 for 64.0 and 498 on `mix_grid`; the
  other 44 rows of the comparator are within 0.6%. Both numbers of a
  pair are of one session that measured the two conditions in turn; the
  tables, which are of the committed files, have 61.3 and 220 on
  `mix_easy` where that session read 62.2 and 222). The files of
  26 November 2026 had 39.8 and 59.1 because GCC had given the loop of
  that day those registers, and the loop has had others since pull
  request #129; neither was chosen. **Both are a caller's
  numbers**: a loop that accumulates the results in a register is in
  either condition by its own compiler's choice, and one that branches on
  each result is in the first. No other function of the tables has a
  second value of that kind with GCC (the others save floating-point
  registers on that path, or none), and none has with Apple clang, which
  writes the save of a pair in the other order, `stp x20, x19`, a form the
  processor resolves without a wait: the same two functions read 16.2 and
  29.0 there with the sum next to the pointer. What is left with clang is
  smaller and goes both ways: a comparator's row whose function saves the
  loop's registers follows which register holds the sum, by up to 6% on
  random points (GeometricPredicates' `orient3d` 18.3 to 19.5 cycles,
  Indirect_Predicates' `insphere` 28.9 to 30.5, of which the loop's eighth
  instruction is +1.4 where the sum lies in `x21` or `x22` and nothing
  where it lies in `x23` to `x27`) and by 13% on one row behind a filter
  (Indirect_Predicates' `orient2d/stage_C`, 38.2 and 43.1). This library's
  first filters save no register, and every row of it that a first filter
  decides reads the same in both conditions with the three compilers. Its
  rows behind the filter are not free of it: with the sum next to the
  pointer, `orient2d/degenerate_53bit` reads 62.9 for 59.2 with GCC, and
  rows of `orient3d` that reach the integer stage read 1% to 4% more with
  the clangs; the 1996 code's `orient2d` reads 4% to 5.5% less on the rows
  of its stages B and C with the clangs. The harness checks which
  condition its loop is in (`bench.loop_placement`), the tool that
  writes the files of the tables runs that check on a program before it
  measures it and records the registers in the file, and
  `-DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON` builds the other one.
- GMP rationals are measured at one twentieth of the calls
  (`--scale 0.05`): a full pass takes seven minutes.
- One machine, one architecture (Apple M4). x86-64, where
  Indirect_Predicates uses AVX2 and FMA directly and GeometricPredicates has
  no fast `fma` by default, is not measured.

## Not included

- `libigl/predicates` and the `predicates.c` copies in TetGen, Triangle and
  others: the same 1996 file, which the reference column already is.
- CDT's `predicates.h`: derived from GeometricPredicates, 2D only.
- Boost.Geometry's side strategies, dengwirda/robust-predicate and others
  from the list of the tracking issue: not evaluated.
- `long double` or `__float128` evaluation: not exact, so not a comparator.

## Adding a comparator

1. `comparators/<name>.cpp`: the four functions of `comparators/comparators.h`
   around the third-party entry points. Return the sign as -1.0, 0.0 or +1.0.
2. `comparators/CMakeLists.txt`: download it at a pinned version with its
   SHA-256 and call `shewchuk_add_comparator` with upstream's flags.
3. One entry in `tests/implementations.cpp` with `comparator = true`, and a
   `comparator.<name>` test in `tests/CMakeLists.txt`.
4. Run the test. A sign convention adapted the wrong way shows up as wrong
   signs on the uniform random families.
