# Experiment: a first filter in binary32

The idea of issue 91: narrow binary64 ("double") input to binary32 ("float"),
run a fast and looser first filter there, and pass the larger set of calls it
cannot decide on to something exact. This page is the feasibility experiment:
sound binary32 filters for the four predicates with their error analysis, a
census of which calls they certify, and what they cost in a batch on one CPU.

**Nothing here is part of the library.** The code is under `bench/`
(`float_filter.h`, `float_filter_kernels.*`, `float_filter_census.cpp`,
`float_filter_bench.cpp`), its tests under `tests/`
(`test_float_filter.cpp`). The library's arithmetic, routing and public
interface are unchanged.

**Status of the error bounds.** The derivation below is written so that it
can be checked line by line, `static_assert`s tie the constants in the code
to it, and the tests compare every evaluation with the exact determinant.
That is the standard of an experiment. The bounds have **not** had the
independent proof review that a filter of the shipped library gets
([CONTRIBUTING.md](../CONTRIBUTING.md), "The proof gate"); they must have it
before any of this is shipped.

Every number on this page is written by `tools/float_filter_table.py` from
committed files; the test `bench.float_filter_table` fails if the page and
the files disagree. Words used throughout: a filter *certifies* a call if it
returns the sign of the determinant with a guarantee, and says *cannot tell*
otherwise; `p` is the share of calls a filter cannot certify; a *lane* is
one element of a vector register (a 128-bit register holds two binary64 or
four binary32 lanes).

## The answer in short

<!-- float-filter-summary:begin -->
<!-- float-filter-summary:end -->

The recommendation, and what it rests on, is in
[section 11](#11-the-answer).

## 1. The filters

Every predicate is the sign of a determinant `det(d)` of coordinate
differences `d_i = a_i - c_i`: every point minus the last one, 4 differences
for `orient2d`, 9 for `orient3d`, 6 for `incircle`, 12 for `insphere`. The
`d_i` are real numbers, the exact differences of the binary64 coordinates.

The filter works on binary32 numbers `t_i` that approximate the `d_i`. It
evaluates, in binary32 and operation for operation as the library's first
filter does in binary64 (`src/predicates.cpp`), the determinant estimate
`det` and the `permanent` (the same expression with every term made
positive), and then

    B        = max_i |t_i|                          (exact)
    W        = (B + alpha)^(degree - 1)             (degree - 2 products)
    errbound = (c * permanent + (K * alpha) * W) + tau
    certify the sign of det   if   |det| > errbound   and   |det| is finite

`degree` is the degree of the determinant in the differences (2, 3, 4, 5);
`c`, `K` and `tau` are constants of the predicate ([section 5](#5-the-bound));
`alpha` is a bound on the absolute part of the error of the inputs `t_i`, and
is where the two variants differ:

| variant | the inputs `t_i` | `alpha` |
|---|---|---|
| **D**, differences narrowed | `t_i = (float)(a_i - c_i)`: the subtraction in binary64, then one conversion | the constant 2^-148 |
| **C**, coordinates narrowed | every coordinate `x` of a point set is replaced once by `x' = (float)(x - origin)`, the subtraction in binary64 with one origin per axis for the whole set; then `t_i = a'_i - c'_i` in binary32 | `alpha_of_radius(R) = fl(fl(R * 2^-23 (1 + 2^-20)) + 2^-146)`, with `R` a bound on the magnitudes `\|x'\|` of the set |

Variant D needs binary64 subtraction for every call. Variant C needs
binary64 once per coordinate of the point set and never again: it is the
variant for hardware without binary64, and `alpha_of_radius()` is computed
in binary32 for that reason. The origin this experiment uses is the centre
of the bounding box of the point set, which makes `R` as small as one origin
can; any binary64 origin is sound. `R` is part of the narrowed point set: the
largest `|x'|` found while narrowing it (`narrow_column()` returns it).

A filter never certifies a zero determinant, and it refuses (says "cannot
tell") in exactly two cases: `|det| <= errbound`, or `det` or `errbound` is
not finite. Why that is enough for every finite binary64 input is the
theorem of [section 6](#6-overflow-and-the-theorem).

## 2. Arithmetic

`u = 2^-24` is the unit roundoff of binary32, `v = 2^-53` that of binary64,
`eta0 = 2^-150` half the spacing of the subnormal binary32 numbers. `fl(r)`
is the binary32 number nearest to the real number `r`, ties to even. The
arithmetic is assumed to be IEEE 754 with gradual underflow, one correctly
rounded operation per operator of the source: no fused multiply-add, no
reassociation, no extended precision (the targets that include
`float_filter.h` are compiled with the project's strict floating-point
flags, and the header refuses fast-math and extended evaluation).

**Lemma 1 (one operation).** Let `a`, `b` be binary32 numbers, `w` a
binary64 number, and let the result of the operation be finite. Then

1. `|fl(a ± b) - (a ± b)| <= u |a ± b|`;
2. `|fl(a b) - a b| <= u |a b| + eta0`, and `fl(a b) >= (1 - u) a b - eta0`
   if `a b >= 0`;
3. `|fl(w) - w| <= u |fl(w)| + eta0` for the conversion of `w` to binary32.

*Proof.* Where the exact result `r` has a magnitude in `[2^e, 2^(e+1))`
with `e >= -126`, the spacing of binary32 there is `2^(e-23)`, so the error
is at most `2^(e-24) = u 2^e`, which is at most `u |r|` and at most
`u |fl(r)|` (rounding does not cross `2^e`). Below `2^-126` the spacing is
`2^-149` and the error at most `eta0`. A sum or difference of two binary32
numbers is a multiple of `2^-149`, hence a binary32 number, hence exact, when
it is below `2^-126`: that is why (1) has no `eta0`. ∎

**Bookkeeping.** For a value `x^` the filter computes, let `x` be the same
expression in real arithmetic on the same inputs `t_i`, and `X` its
*absolute expression*: every input replaced by its magnitude, every
subtraction by an addition (`X >= |x|`; the absolute expression of `det` is
the exact value `P` of the permanent). The analysis carries, for every
value, a *depth* `k` and an *underflow term* `mu` with

    |x^ - x| <= ((1 + u)^k - 1) X + mu.

An input has `k = 0` and `mu = 0`.

**Lemma 2 (sums).** If `z^ = fl(x^ ± y^)` then `Z = X + Y`,
`k_z = max(k_x, k_y) + 1` and `mu_z = (1 + u)(mu_x + mu_y)`.

*Proof.* `|x^ ± y^ - (x ± y)| <= ((1+u)^max - 1)(X + Y) + mu_x + mu_y`, so
`|x^ ± y^| <= (1+u)^max (X + Y) + mu_x + mu_y`, and by Lemma 1 the rounding
adds at most `u` times that. ∎

**Lemma 3 (products).** If `z^ = fl(x^ y^)` then `Z = X Y`,
`k_z = k_x + k_y + 1` and

    mu_z = (1 + u) [ (1+u)^k_y Y mu_x + (1+u)^k_x X mu_y + mu_x mu_y ] + eta0.

*Proof.* With `e_x = x^ - x`: `x^ y^ - x y = e_x y + x e_y + e_x e_y`, at
most `((1+u)^(k_x+k_y) - 1) X Y + (1+u)^k_y Y mu_x + (1+u)^k_x X mu_y +
mu_x mu_y` in magnitude; `|x^ y^|` is at most `X Y` more than that; Lemma 1
adds `u |x^ y^| + eta0`. ∎

**Lower bounds.** An expression whose values are all non-negative, such as
the permanent, obeys the same induction from below with
`fl(r) >= (1 - u) r - eta0`: `P^ >= (1 - u)^k P - mu_P`, where `mu_P` follows
the recurrences of Lemmas 2 and 3 with every factor `(1 + u)` replaced by 1
and without the term `mu_x mu_y`.

`derivation::sum()` and `derivation::product()` in `bench/float_filter.h`
are these lemmas as `constexpr` code, and `orient2d_shape()` ...
`insphere_shape()` mirror the expressions of the filters term by term, in
the order the code adds them. The depths they give are in the table of
[section 5](#5-the-bound).

## 3. The inputs

The filter's inputs satisfy, with `rho = u + v + u v`,

    |t_i - d_i| <= rho |t_i| + alpha_0                                  (1)

for an `alpha_0` that depends on the variant, as long as `t_i` is finite.

**Variant D.** `w = fl64(a - c)` is the binary64 difference:
`|w - d| <= v |w|` (a binary64 difference in the subnormal range is exact).
`t = fl(w)`: by Lemma 1, `|t - w| <= u |t| + eta0`, so
`|w| <= (1 + u)|t| + eta0` and

    |t - d| <= u |t| + eta0 + v ((1 + u)|t| + eta0) = rho |t| + (1 + v) eta0.

So `alpha_0 = (1 + v) eta0`. The term is not decoration: a difference below
`2^-126` is converted into the subnormal range and can lose every
significant bit, and it may be multiplied by a difference of `2^100`.

**Variant C.** For one coordinate, the same chain with the origin in the
place of `c` gives `|a' - (a - origin)| <= rho |a'| + (1 + v) eta0`, at most
`rho R + (1 + v) eta0` for a radius `R >= |a'|`. The difference
`t = fl(a' - c')` is one binary32 subtraction: `|t - (a' - c')| <= u |t|`.
The origin cancels in `d = (a - origin) - (c - origin)`, so

    |t - d| <= u |t| + 2 (rho R + (1 + v) eta0),

which is (1) with `alpha_0 = 2 rho R + 2 (1 + v) eta0` (and `u <= rho`).
The error of a difference is relative to the *distance of the points from
the origin*, not to the difference: that is the price of variant C, and why
the origin matters.

**The `alpha` the filter is given** must be at least `alpha_0 + 2 eta0` (the
`2 eta0` pay for underflow, [section 5](#5-the-bound)):

- D: `2^-148 = 4 eta0 >= (3 + v) eta0`.
- C: `alpha_of_radius(R) = fl(fl(R C) + 2^-146)` with `C = 2^-23 (1 + 2^-20)`.
  By Lemma 1, `fl(R C) >= (1 - u) R C - eta0`, and the sum is rounded down by
  at most the factor `1 - u`, so
  `alpha >= (1 - u)^2 C R + (1 - u)(2^-146 - eta0)`. `(1 - u)^2 C >= 2 rho`
  and `(1 - u) 15 eta0 >= (4 + 2 v) eta0`, so
  `alpha >= 2 rho R + (4 + 2 v) eta0 = alpha_0 + 2 eta0`.

Both are `static_assert`s in the header and are checked once more, with
exact rational arithmetic, by `tools/float_filter_table.py`.

## 4. Underflow

Let `B = max_i |t_i|`. An absolute expression with `m` monomials of degree
`g` is at most `m B^g`. Feeding that into Lemmas 2 and 3 gives the underflow
term of every value as a polynomial in `B` times `eta0`. For `det`, and
identically for the permanent (`mu_P`):

<!-- float-filter-underflow:begin -->
<!-- float-filter-underflow:end -->

Where the numbers come from, for `orient3d`: a product of two differences
underflows by at most `eta0`; a 2x2 minor, the difference of two of them, by
`2 eta0`; a z difference times a minor by `2 B eta0`, plus `eta0` of its
own; the sum of three such terms by `(6 B + 3) eta0`.

The polynomials leave out three things, all small, which the "plus 1"
covers. Write `G(B)` for the polynomial and `B_1 = max(1, B)`;
`G(B) <= G(1) B_1^(degree - 2)`, because an underflow error is multiplied by
at most `degree - 2` further inputs.

- The factors `(1 + u)` and `(1 + u)^k` of Lemmas 2 and 3: together at most
  `(1 + u)^24 < 1 + 2^-19` on any path of any of the four expressions.
- The products `mu_x mu_y` of Lemma 3. Both factors carry an underflow term
  only in the product of a lifted coordinate and a minor (`incircle`,
  `insphere`): at most `(3 eta0)((6 B + 3) eta0)`, and `B eta0 < 2^-22`
  because `B` is a finite binary32 number.
- The share of the permanent's underflow in the bound
  ([section 5](#5-the-bound)): `mu_P` times a factor below `17 u`.

Together they are below `eta0 B_1^(degree - 2)`, so

    mu_det + (17 u) mu_P  <=  C_U eta0 max(1, B)^(degree - 2),   C_U = G(1) + 1.   (2)

## 5. The bound

Three inequalities, added up.

**(a) The inputs.** `det` is a polynomial in the differences; expand it
into its `N` monomials of degree `degree` (as the expression is written,
counted with multiplicity). Replacing `t_i` by `d_i = t_i + e_i` with
`|e_i| <= E_i = rho |t_i| + alpha_0` changes a monomial by at most the same
monomial of the `|t_i| + E_i` minus that of the `|t_i|`, so

    |det(d) - det(t)| <= P((1 + rho)|t| + alpha_0) - P(|t|)
                       = ((1 + rho)^degree - 1) P(|t|) + [ P(s + alpha_0) - P(s) ],   s = (1 + rho)|t|.

Each monomial of the bracket grows with every `s_i`, so it is at most
`(S + alpha_0)^degree - S^degree <= degree alpha_0 (S + alpha_0)^(degree-1)`
with `S = (1 + rho) B`:

    |det(d) - det(t)| <= ((1 + rho)^degree - 1) P + N degree alpha_0 ((1 + rho) B + alpha_0)^(degree - 1).

**(b) The evaluation.** By Lemmas 2 and 3,
`|det^ - det(t)| <= ((1 + u)^k_det - 1) P + mu_det`.

**(c) The permanent.** `P <= (P^ + mu_P) / (1 - u)^k_perm`.

**Together**, with (2):

    |det^ - det(d)| <= c_x P^ + N degree alpha_0 ((1 + rho) B + alpha_0)^(degree - 1) + C_U eta0 max(1, B)^(degree - 2),
    c_x = ((1 + u)^k_det - 1 + (1 + rho)^degree - 1) / (1 - u)^k_perm.                    (3)

**(d) What the code computes is at least that.** With `alpha >= alpha_0 +
2 eta0` the middle term of (3) absorbs the last one where `B >= 1`:
`alpha (S + alpha)^(degree-1) >= alpha_0 (S + alpha_0)^(degree-1) +
2 eta0 B^(degree-1)`, and `2 N degree >= C_U`. Where `B < 1` the last term
is at most `C_U eta0`. So the right-hand side of (3) is at most

    c_x P^ + N degree (1 + rho)^(degree - 1) alpha (B + alpha)^(degree - 1) + C_U eta0.   (4)

The code computes `errbound = fl(fl(fl(c P^) + fl(fl(K alpha) W)) + tau)`
with `W` the rounded power of `s = fl(B + alpha)`. Term by term:

- `fl(c P^) >= (1 - u) c P^ - eta0`, and the two sums that follow lose at
  most `(1 - u)^2`. So `c >= c_x / (1 - u)^3` is enough for the first term.
- `K` is an integer and `alpha` a multiple of `2^-149`, so `K alpha` is exact
  in the subnormal range and `fl(K alpha) >= (1 - u) K alpha`. `s >= (1 - u)
  (B + alpha)`, the `degree - 2` products of `W` lose at most `(1 - u)` each,
  the product with `W` and the two sums three more:
  `K (1 - u)^(2 degree + 1) >= N degree (1 + rho)^(degree - 1)` is enough.
  (If a product of `W` underflows, `s < 2^-31`, so `K alpha < 2^-21` and the
  loss is below `eta0`.)
- `(1 - u) tau >= (C_U + 3) eta0` covers `C_U eta0` and the `eta0` each of
  the three products `c P^`, `(K alpha) W` and `W` can lose.

Hence, as long as every value is finite,

    |det^ - det(d)| <= errbound.                                           (5)

The constants, the smallest values the derivation allows for them, and what
they are derived from:

<!-- float-filter-constants:begin -->
<!-- float-filter-constants:end -->

`c` is written as the 1996 code writes its constants, `(a + b u) u`; the
`b` in the fourth column is what the formula needs, the `b` of the code the
next value that makes `c` a binary32 number. For comparison, the binary64
constants of the 1996 filters are `(3 + 16 e) e`, `(7 + 56 e) e`,
`(10 + 96 e) e` and `(16 + 224 e) e` with `e = 2^-53`: the binary32 bounds
are of the same form with `u` in place of `e`, and slightly larger because
this derivation puts the rounding of the last operation into the bound
instead of into the comparison. `K = N degree + 1`.
`derivation::consistent()` in the header is this section as a
`static_assert` per predicate: a `c`, `K` or `tau` below its formula does
not compile.

**How tight is it?** The first term is the 1996 bound in binary32, and the
tests below find evaluations that need two thirds of it. The middle term is
not tight: it replaces every difference by the largest one. For well-shaped
simplices whose differences have comparable sizes it is within a small
factor of the exact first-order bound; where the differences of a call are
of unequal sizes it overestimates by up to `(largest / typical)^(degree-1)`.
In variant D the term is negligible (`alpha = 2^-148`). In variant C it is
what decides most refusals, so [section 9](#9-the-census) also counts what a
tighter term would certify.

## 6. Overflow, and the theorem

**Theorem.** Let the coordinates of a call be finite binary64 numbers, and
let the `t_i` be produced as in variant D, or as in variant C with any
binary64 origin and with `alpha = alpha_of_radius(R)` for an
`R >= |x'|` for every narrowed coordinate `x'` of the call. If `det` and
`errbound` are finite, then `|det - det(d)| <= errbound`. In particular, if
the filter certifies, `det` is not zero and has the sign of the determinant.

*Proof.* An operation `+`, `-`, `*` or a conversion with an operand that is
an infinity or a NaN returns an infinity or a NaN, never a finite number.
Every coordinate difference and every conversion is an operand, directly or
through intermediate values, of `det`; every value of the permanent, `B`,
`s` and `W` is an operand of `errbound`. So if `det` and `errbound` are
finite, no operation of the filter overflowed (binary64 subtractions and
conversions to binary32 included), every operation returned the correctly
rounded result of Lemma 1, and sections 3 to 5 give (5). If moreover
`|det| > errbound`, the determinant differs from `det` by less than `|det|`.
∎

So the condition under which the filter refuses, beyond `|det| <=
errbound`, is: *`det` or `errbound` is not finite*. It plays the role of the
library's input-domain guard at the upper end of the exponent range. At the
lower end the binary32 filter needs no guard at all: underflow is not
excluded, it is bounded, by `tau` and by the `2 eta0` inside `alpha`. (The
library's binary64 filters keep the 1996 constants, whose analysis assumes
that nothing underflows, and therefore need a guard that proves it;
[proofs/input-domain.md](proofs/input-domain.md).)

What the theorem does not say: that the filter certifies often. Outside the
exponent range of binary32 it certifies nothing. A determinant of degree 5
in differences of size `2^-30` is `2^-150`: it underflows whatever the
precision, and the filter refuses the call. Scaling the differences of a
call by a power of two before narrowing them would remove that limit for
variant D; it is not part of this experiment.

**The radius is a precondition.** In variant C the theorem needs
`R >= |x'|` for the coordinates of the call. A point set narrowed by
`narrow_column()` has it by construction. While the test was written, calls
were once narrowed with the origin of another axis than the one their radius
belonged to; the check of section 8 reported the estimates that were
further from the determinant than their bound.

## 7. The binary64 filter of the comparison

To compare like with like, the timing and the census also use the library's
first filter as a batch kernel would run it (`double_filter_of()`,
`batch_double()`): the binary64 arithmetic of stage A of
`src/predicates.cpp`, with the 1996 constants, and the library's
input-domain guard written with floating-point comparisons instead of bit
patterns so that it can be evaluated lane by lane.

- `orient2d`: `2^-600 <= errbound < 2^950` and `|det| >= errbound`
  (Theorem 2, part 1, of [proofs/input-domain.md](proofs/input-domain.md)).
- `orient3d`, `incircle`, `insphere`: `|det| > errbound`, `det` finite, and
  `errbound >= 2^(floor + p + 1) fl(m^p)`, where `m = max(1, largest
  magnitude of the differences Theorem 1 of that proof names)` and
  `(floor, p)` are the theorem's `(-853, 1)`, `(-852, 2)`, `(-683, 3)`. The
  smallest power of two `D >= m` is at most `2 m`, so the test implies the
  theorem's `errbound >= 2^floor D^p`; the extra factor 2 covers the
  roundings of the power.

Its soundness is the library's: it rests on that proof and, through it, on
the 1996 error bounds, which this experiment does not re-derive. It does not
certify a zero; the library's first test of `orient2d` does, through its
branch for two products with a zero factor, which is why the two differ on
grids in the census.

## 8. The tests

`tests/test_float_filter.cpp` (`float_filter.soundness.<predicate>`, and
`deep.float_filter.soundness.<predicate>` in the deep tier) checks claim (5)
at every evaluation, with the determinant computed exactly by the oracle's
big integers (`tests/exact_determinant.h`): no sign test could see a bound
that is too small. It also requires every certified sign to be the exact
one. Variant C is run with three origins: the centre of the bounding box of
the points at hand, zero, and a point 4 to 32,768 extents away, where the
conversion error is the whole error. Inputs:

| section | inputs |
|---|---|
| corpus | the corpus of the tier (10,000 cases per generator in the quick tier, 200,000 in the deep one) |
| corpus as floats | a quarter of it with every coordinate rounded to binary32 |
| exponent sweep | a slice of the corpus rescaled so that its largest coordinate has the binary exponent T, for every T from -175 to 140: through the whole exponent range of binary32 and out of it at both ends |
| one exponent per axis, per coordinate | random coordinates whose exponents come from that range, per axis or per coordinate, around the places where conversions and products become subnormal or overflow: huge differences next to tiny ones |
| Delaunay streams | every call of triangulations of the twelve point-set families, as generated and rounded to binary32, variant C with one origin per point set (the centre, and a point 2^10 extents away) |

"Needs" is the largest `|det - determinant| / errbound` among the
evaluations whose `det` and `errbound` are finite: the share of its bound
that the worst evaluation uses. Above 1 would be a violation of (5).

<!-- float-filter-soundness:begin -->
<!-- float-filter-soundness:end -->

Read the table as the limit of what these inputs can say about a constant.
A constant that is too small by less than the headroom passes, as it passes
every sign test. The first term of the bound is exercised to two thirds
(variant D of `orient2d`, on calls whose two products do not cancel, where
the bound is nearly attained by construction); the conversion term of
variant C is not: for `insphere` no evaluation needs more than a few percent
of its bound, so these inputs could not tell the `K` of the table from one
thirty times smaller. That each constant is large enough for every input
rests on the derivation.

**Negative controls** (`negative_control.float_filter.<name>`): the same
check with one constant made too small, on a quarter of the quick corpus and
the exponent inputs. Each passes only if evaluations of every one of the
four predicates violate (5) or certify a wrong sign, and prints how many:

| control | what is loosened | where it must be caught |
|---|---|---|
| `relative` | `c` divided by 8 | variants D and C on the corpus |
| `narrowing` | `K` divided by 256 | variant C with the origin far away, on the corpus |
| `underflow` | `alpha` without its 2^-148 (D) or 2^-146 (C), and `tau = 0` | variant D on the exponent sweep and the two exponent families |

The divisors are as large as they are because of the headroom in the table
above: `K` divided by a smaller power of two is not caught for `insphere`.

`float_filter.kernels` compares the batch kernels with the scalar filters,
verdict by verdict, on tens of thousands of calls per predicate including
zeros, infinities, NaNs and the ends of both exponent ranges, in batches
that do not fill the last vector. `bench.float_filter_census_smoke` and
`bench.float_filter_bench_smoke` run the census and the timing tool at a
small scale and fail on a certified sign that is not the exact one.

## 9. The census

`float_filter_census` counts, for every call, who certifies it. No timing.

- **Standard suite**: the workloads of [benchmarking.md](benchmarking.md),
  independent calls. Each call is its own point set for variant C: the
  origin is the centre of the bounding box of its three to five points, the
  best any origin can do.
- **Delaunay streams**: the calls of the triangulations of the twelve point
  sets of [benchmarking.md](benchmarking.md#realistic-call-streams).
  Variant C has one origin and one radius for the whole point set, as a
  program that narrows its points once has.

<!-- float-filter-census-total:begin -->
<!-- float-filter-census-total:end -->

All tables give `p`, **percent of the calls that are not certified**.
"Exactly zero" calls have a zero determinant: no filter with an error bound
certifies them. "Library's first test" is what the shipped library decides
without leaving its first filter (stages A0 and A).

### Standard suite

<!-- float-filter-census-standard:begin -->
<!-- float-filter-census-standard:end -->

### Delaunay streams

"C, origin zero" is variant C without re-centring: the coordinates are
narrowed as they are.

<!-- float-filter-census-delaunay:begin -->
<!-- float-filter-census-delaunay:end -->

### Point sets that were binary32 to begin with

The same families with every coordinate rounded to binary32 and stored in
binary64, triangulated again. Such data has its near-degeneracies at the
binary32 rounding level (points of a sphere rounded to binary32 are
cospherical to about 2^-24): far enough from degenerate for the binary64
filter, not for a binary32 one.

<!-- float-filter-census-floats:begin -->
<!-- float-filter-census-floats:end -->

### Far from the origin

The point sets translated by 2^5, 2^10 and 2^20 times their extent along
every axis (in binary64, so a translated set is a slightly different set:
coordinates lose the bits the translation pushes out, and the families with
structure below that, `clusters`, `circle`, `sphere`, `rotated_grid`, change
character). Variant D is shown for comparison: it takes differences in
binary64 and does not care.

<!-- float-filter-census-translated:begin -->
<!-- float-filter-census-translated:end -->

### How much of variant C's `p` is the bound

The conversion term of variant C is loose ([section 5](#5-the-bound)). The
columns between "C" and "D" are **not sound filters**: they show what
variant C would certify if its conversion term were 4, 16 or 64 times
smaller, or absent. "The estimate has no or the wrong sign" is the floor:
calls on which the binary32 estimate of the determinant is zero, not finite,
or has the wrong sign, or whose determinant is zero, so that no error bound
whatsoever could certify them from that estimate. The last column is the
same floor for variant D's estimate.

<!-- float-filter-census-tighter:begin -->
<!-- float-filter-census-tighter:end -->

### What the census shows

- **In general position a binary32 filter on differences loses almost
  nothing.** On `uniform` (synthetic and Delaunay) variant D fails on a few
  calls in a hundred thousand, on `jittered_grid` on a few in a thousand.
- **Exact ties are indifferent.** On the integer grid every filter fails on
  exactly the zero determinants.
- **The band between the two precisions is where binary32 loses**, and
  whole point sets live in it: points of a circle or sphere, a rotated grid
  rounded to binary64 (nearly cocircular to 2^-53: the binary64 filter still
  decides most calls, the binary32 filter does not), and above all data that
  was binary32 to begin with. On the sphere rounded to binary32 the binary64
  filter certifies every `insphere` call and variant D almost none.
- **The exponent range of binary32 is a limit of its own.** `clusters` has
  clusters down to a diameter of 2^-42; a determinant of degree 4 or 5 of
  such differences is below the binary32 range, and most of variant D's
  failures there are estimates that have underflowed to zero (the last
  column of the table above). `wide_exponents` fails almost entirely for the
  same reason.
- **Variant C lives on its origin.** Re-centred, its `p` is the same
  wherever the point set lies. Not re-centred it degrades with the distance
  from the origin measured in extents of the set, and has collapsed at 2^10.
  Even re-centred, its conversion error is relative to the extent of the
  whole set, so `p` grows with the ratio of that extent to the local point
  spacing (compare `uniform` with `jittered_grid`, whose near-degeneracies
  are a thousandth of the spacing): a binary32 coordinate has 24 bits to
  spend on both.

## 10. Timing

`float_filter_bench`, under the protocol of
[benchmarking.md](benchmarking.md): CPU cycles on a performance core, a
single pass per process over inputs it has never seen, repetitions as fresh
processes (`tools/float_filter_bench.py`), a check of every verdict and sum
of signs against exact signs after the timed pass. A stream is cut into
chunks of 8,192 calls, each laid out as structure-of-arrays columns before
it is timed, and chunk `i` is timed with kernel `i mod 8`, right after the
same kernel ran on chunk `i - 1`, so no kernel sees an input twice and all
see inputs of the same kind. Workloads: `uniform` and `mix_easy` of the
standard suite, and the Delaunay streams `delaunay2d_uniform` (`orient2d`,
`incircle`) and `delaunay3d_uniform` (`orient3d`, `insphere`).

- **Library, scalar call**: `shewchuk_<predicate>()` through a function
  pointer, one call after the other, on `uniform`: the loop of the standard
  harness, its cost included.
- **Binary64 filter, 2 lanes**; **D, 4 lanes** (the binary64 subtractions
  and the conversions included); **C, 4 lanes** (on columns that are
  binary32 already): filter only, one verdict byte per call.
- **Narrowing**: variant C's one-time step, per coordinate of the point set.

<!-- float-filter-timing:begin -->
<!-- float-filter-timing:end -->

**A filter, then the library.** The kernel writes its verdicts; a second
pass gives every call it could not certify to the library's scalar call
(its binary64 coordinates gathered from the columns) and sums the signs of
all calls, as the loop of the scalar call does. "Model" is

    kernel + pass 2 + (library alone) - (share the kernel certifies) * L_A

with `L_A` the library's scalar call on `uniform` (a call its first filter
decides) and "pass 2" the cost of the second pass when it has nothing to
hand on (measured: binary64 filter then library, minus the filter, on
`uniform`). It says that a call the kernel certifies saves `L_A`, and that
every other call costs what it costs today.

<!-- float-filter-pipelines:begin -->
<!-- float-filter-pipelines:end -->

## 11. The answer

**Break-even.** By the model, a filter in front of the library pays if

    p < p* = 1 - (kernel + pass 2) / L_A,

independently of how many calls are hard: a hard call costs the same behind
any filter. With the measured costs:

<!-- float-filter-break-even:begin -->
<!-- float-filter-break-even:end -->

**Expected gain per workload.** Cycles per call saved against the library's
scalar call alone, `(1 - p) L_A - kernel - pass 2`, with `p` from the census
and the costs of the first compiler above. Negative: the filter in front
costs more than it saves.

Standard suite:

<!-- float-filter-gain-standard:begin -->
<!-- float-filter-gain-standard:end -->

Delaunay streams:

<!-- float-filter-gain-delaunay:begin -->
<!-- float-filter-gain-delaunay:end -->

Delaunay streams of point sets that were binary32 to begin with:

<!-- float-filter-gain-floats:begin -->
<!-- float-filter-gain-floats:end -->

**Where binary64 is very slow or missing.** There the cost ratio is large
or infinite and only `p` matters: the tables of
[section 9](#9-the-census) are the answer, column "C" (and the columns of
the last table for what a tighter bound could reach). Behind such a filter
there has to be something that decides the remaining share exactly without
binary64 arithmetic. The library has it in principle: its exact stage
(`src/integer_stage.h`) uses 64-bit integer arithmetic only. But that stage
reads binary64 coordinates. For the narrowed coordinates to be enough, the
narrowing has to be exact, which it is exactly when the point set was
binary32 to begin with and the origin is zero; otherwise the device needs
the original coordinates as bit patterns (integers), not as numbers. None of
that exists in this repository, and no device without binary64 was
measured.

**Recommendation.**

1. *The one-call interface: no.* A binary32 filter in front of a scalar call
   saves nothing: a scalar binary32 operation costs what a scalar binary64
   operation costs, and the conversions come on top. The question only
   arises in a batch, where a register holds twice as many binary32 lanes.
2. *A batch entry point (issue 39) is worth more than its filter width.* On
   this CPU the binary64 filter two lanes at a time already beats the scalar
   call for three of the four predicates, and that gain is the same on every
   point set, degenerate or not. It is not worth it for `orient2d`, whose
   scalar first test is as cheap as a batch pass.
3. *A caller-chosen binary32 width on top of it: for `incircle` and
   `insphere` only, and only as an option.* There variant D is markedly
   cheaper than the binary64 batch filter (the ratios are in the table of
   [section 10](#10-timing)) and its break-even `p*` is high; on point sets
   in general position it is the fastest thing measured here. For `orient2d`
   and `orient3d` the gain over the binary64 batch filter is small, of the
   size a different loop layout can change. And it must be the
   caller's choice, because the same filter is a loss on the point sets of
   the band (circle, sphere, anything that was binary32 to begin with and is
   nearly degenerate), where it certifies nothing and every call pays for
   the filter and for the library.
4. *Variant C on a CPU: no.* It is the cheapest kernel, but it adds a
   precondition (a narrowed copy of the point set, its origin and radius
   kept in step with it) and its `p` depends on the extent of the whole
   set. Its place is a device without binary64.

**The next experiments**, in this order: the same kernels on x86-64 with
AVX2 and AVX-512, where the binary64 filter has four and eight lanes and
the ratio between the widths need not be what it is with NEON (with the
hosted runners of the benchmark workflow); a consumer that actually has
batches (the triangulator of this repository asks one question at a time
and waits for the answer, so its streams are a model of which calls occur,
not of how a batch would be formed); and, only if a device without binary64
becomes a target, the exact first-order conversion term for variant C and an
integer stage that reads narrowed coordinates.

## 12. What was not measured, and other limits

- **One CPU.** An Apple M4 (arm64, NEON, 128-bit vectors). No x86-64, no
  GPU, no device without binary64. Hosted CI runners build and test the
  code with its scalar fallback; nothing was timed there.
- **Throughput only.** The kernels are timed as a batch API would run them.
  No latency measurement: a caller that needs each answer before the next
  question cannot use a batch.
- **The guards are part of the kernels.** The binary64 kernel carries its
  input-domain guard, the binary32 kernels their `B`, `W` and `tau`: an
  absolute value and a maximum per difference in each, a larger share of the
  binary64 kernel's operations than of the binary32 kernels'. Cheaper sound
  forms exist for the lifted predicates
  (the lifted coordinates bound the differences, as the library's own guard
  uses); they would speed up both widths and were not tried.
- **The second pass is the simplest one.** One scalar library call per
  uncertified call. Compacting the failures and running the binary64 filter
  on them in a batch as well would lower the cost of the band.
- **Variant C's bound is loose** in its conversion term
  ([section 5](#5-the-bound)); the census brackets what a tighter bound
  could gain, and no tighter bound was derived.
- **The Delaunay streams** are those of one incremental triangulator and of
  synthetic point sets ([benchmarking.md](benchmarking.md#limits)).
- **A busy machine.** The timing files record the load average during their
  runs.

## 13. Regenerate

```sh
B=build-bench-appleclang; T=apple-m4-appleclang-21   # per compiler, as in benchmarking.md
cmake --build $B -j 4 --target float_filter_census float_filter_bench test_float_filter

# The census: one process per part keeps each under two minutes; the result
# is the same from every compiler.
$B/bench/float_filter_census --suite standard --oracle-every 256 --out part-standard.json
for input in as_generated as_floats translated_5 translated_10 translated_20; do
  $B/bench/float_filter_census --suite delaunay --input $input --oracle-every 256 \
    --out part-$input.json
done
tools/float_filter_table.py --merge-census part-standard.json part-as_generated.json \
  part-as_floats.json part-translated_5.json part-translated_10.json part-translated_20.json \
  --out bench/results/float-filter-census.json

# The filters against the exact determinant, as a file.
$B/tests/test_float_filter quick --json bench/results/float-filter-soundness.json

# Timing, on a quiet machine.
tools/float_filter_bench.py --build-dir $B --runs 10 \
  --out bench/results/float-filter-batch-$T.json

tools/float_filter_table.py
```
