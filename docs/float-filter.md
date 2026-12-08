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

Every measured number on this page, and the table of constants, is written
by `tools/float_filter_table.py` from committed files, and so is every
sentence that says how a named stream compares with the scalar call; the
test `bench.float_filter_table` fails if that text and the files disagree,
and the tests of [section 8](#8-the-tests) fail if the file of that section
is not what they compute. No check reads the hand-written sentences in
between. Words used throughout: a filter *certifies* a call if it
returns the sign of the determinant with a guarantee, and says *cannot tell*
otherwise; `p` is the share of calls a filter cannot certify; a *lane* is
one element of a vector register (a 128-bit register holds two binary64 or
four binary32 lanes).

## The answer in short

<!-- float-filter-summary:begin -->
Measured on one CPU, an Apple M4 with NEON (Apple clang 21; 2 more compilers in [section 10](#10-timing)). `p` is the share of calls a filter cannot certify.

- **What a call costs in a batch**, filter only, CPU cycles, `orient2d` / `orient3d` / `incircle` / `insphere`: the binary64 filter two lanes at a time 3.62 / 8.60 / 9.10 / 23.0; variant D (differences narrowed) four lanes at a time, the narrowing included, 3.17 / 7.48 / 6.06 / 14.5; variant C (coordinates narrowed once) 2.37 / 5.61 / 4.83 / 11.5. The library's scalar call on calls its first filter decides: 4.29 / 11.1 / 12.0 / 24.7. So variant D is 1.14x to 1.58x cheaper than the binary64 batch filter and variant C 1.53x to 2.00x; narrowing a point set for variant C costs 0.51 cycles per coordinate, once.
- **Those costs depend on where the columns of a batch lie in memory.** They are for columns 8,192 values apart, which all have the same address modulo 16 KiB, as arrays that are allocated one by one have. With the columns 8,328 values apart the kernels of `orient3d` (12 columns) take 12.5% to 15.2% fewer cycles and those of `insphere` (15 columns) 7.1% to 10.7% fewer; those of `orient2d` and `incircle` (6 and 8 columns) change by at most 2.6%, and the scalar call by at most 0.5%. The ratios are then 1.15x to 1.62x for D and 1.50x to 1.97x for C.
- **`p` in general position is tiny for D.** On the Delaunay streams of the uniform and the jittered point sets variant D fails on at most 0.158% of the calls of a stream (binary64 filter: 0%), variant C, whose error grows with the extent of the whole point set, on up to 26.0%.
- **`p` is everything in the band between the two precisions.** `incircle` on points of a circle: binary64 filter 8.44%, D 100%. `insphere` on points of a sphere that were rounded to binary32 first: binary64 filter 0%, D 96.4%. On clusters down to a diameter of 2^-42 the determinants of `insphere` leave the exponent range of binary32: D 48.7%.
- **Variant C needs its origin.** `insphere` on uniform points, the set translated by 2^5 and by 2^10 times its extent: re-centred 1.19% and 1.19%, not re-centred 41.4% and 99.4%.
- **Measured end to end where a filter certifies almost every call** (the filter, then the library's scalar call for what it could not certify), cycles per call on the calls of the triangulation of uniform points, columns back to back: `incircle` 12.0 for the scalar call alone, 7.24 with variant D in front (1.66x), 10.3 with the binary64 batch filter in front (1.16x); `insphere` 24.7 for the scalar call alone, 16.0 with variant D in front (1.54x), 24.2 with the binary64 batch filter in front (1.02x); `orient3d` 11.2 for the scalar call alone, 8.71 with variant D in front (1.29x), 9.88 with the binary64 batch filter in front (1.13x); `orient2d` 4.30 for the scalar call alone, 4.35 with variant D in front (0.99x: slower), 4.83 with the binary64 batch filter in front (0.89x: slower).
- **Measured end to end where a filter hands on many calls: there is no break-even `p`.** What a handed-on call costs in the pipeline depends on what kind of call it is and on the column layout, and is not what it costs in the scalar loop ([section 11](#11-the-answer)). `incircle` on the rotated grid (D hands on 19.6% of the calls, 79.3% of which the binary64 batch filter certifies): 17.2 for the scalar call alone, 21.5 with D in front (0.80x: slower; 0.83x with the columns 8,328 apart), 15.4 with the binary64 batch filter in front (1.11x). `insphere` on the clusters (D hands on 49.7% of the calls, 99.8% of which the binary64 batch filter certifies): 25.3 for the scalar call alone, 37.5 with D in front (0.67x: slower; 0.80x with the columns 8,328 apart), 24.8 with the binary64 batch filter in front (1.02x). `incircle` on the integer grid, whose handed-on calls are exact ties (D hands on 22.3% of the calls, 0% of which the binary64 batch filter certifies): 38.6 for the scalar call alone, 33.7 with D in front (1.14x; 1.21x with the columns 8,328 apart), 36.1 with the binary64 batch filter in front (1.07x).
- **Over all timed streams** (11 per predicate; `orient2d` / `orient3d` / `incircle` / `insphere`): variant D in front is faster than the scalar call by 2% or more on 2, 6, 6, 5 of them and slower on 5, 5, 5, 5 (with the columns 8,328 apart: faster on 2, 7, 7, 7, slower on 4, 4, 4, 3); the binary64 batch filter in front is faster than the scalar call by 2% or more on 1, 6, 9, 2 of them and slower on 8, 3, 0, 5 (with the columns 8,328 apart: faster on 3, 9, 10, 6, slower on 8, 2, 0, 2).
- **Not measured:** x86-64, any GPU, any device without binary64. The point sets that were rounded to binary32 were counted, not timed.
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
    W        = (B + alpha)^(degree - 1)             (at most two products)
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
tell") in two cases: `|det| <= errbound`, or `det` or `errbound` is not
finite. Why that is enough for every finite binary64 input is the theorem
of [section 6](#6-overflow-and-the-theorem). (The comparison
`|det| > errbound` alone already refuses in both cases; the second test of
the code, that `|det|` is finite, is redundant, as that section shows, and
is there for the reader.)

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

1. `|fl(a ± b) - (a ± b)| <= u |a ± b|`, and also `<= u |fl(a ± b)|`;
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
| predicate | underflow of `det`, and of `permanent`, in units of η₀ | at B = 1, plus 1 |
|---|---|--:|
| `orient2d` | 2 | 3 |
| `orient3d` | 6 B + 3 | 10 |
| `incircle` | 24 B^2 + 3 | 28 |
| `insphere` | 144 B^3 + 36 B^2 + 4 | 185 |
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
  (B + alpha)`, the products that form `W` from `s` lose at most
  `(1 - u)^(degree - 2)` together, the product with `W` and the two sums
  three factors more:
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
| predicate | degree | monomials N | depth of `det` | depth of `permanent` | `c` | smallest `c` the derivation allows | `K` | smallest `K` | underflow constant | `tau` |
|---|--:|--:|--:|--:|---|---|--:|--:|--:|---|
| `orient2d` | 2 | 2 | 2 | 2 | (4 + 24u)u | (4 + 22.06u)u | 5 | 4.00000 | 3 | 2^-140 |
| `orient3d` | 3 | 6 | 5 | 5 | (8 + 80u)u | (8 + 77.09u)u | 19 | 18.00001 | 10 | 2^-140 |
| `incircle` | 4 | 12 | 7 | 7 | (11 + 144u)u | (11 + 137.13u)u | 49 | 48.00003 | 28 | 2^-140 |
| `insphere` | 5 | 72 | 11 | 12 | (16 + 320u)u | (16 + 305.16u)u | 361 | 360.00032 | 185 | 2^-140 |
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
tests below find evaluations that need most of it. The middle term is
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

**The test for a finite `det` is redundant.** The permanent adds the
magnitudes of the products that `det` adds and subtracts, and rounding is
monotone: a partial result of the permanent is at least the magnitude of the
partial result of `det` it stands for. So where a partial result of `det` is
an infinity, one of the permanent is too, `errbound` is an infinity or a
NaN, and `|det| > errbound` is false; where `det` is a NaN the comparison is
false by itself. The test of section 8 counts the evaluations with
`|det| > errbound` and a `det` that is not finite, and requires that there
are none.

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
| directed | inputs aimed at the two terms of the bound. Every coordinate lies almost half a unit in the last place away from a binary32 number whose significand is just above 1, so that every conversion has nearly the largest relative error it can have. For the first term (variant D) the last point is the origin, so that every difference is a coordinate. For the conversion term (variant C with the origin at zero) all coordinates lie near one power of two, so that the narrowed differences cancel while the differences themselves are off by up to a unit. From the few cases of each kind that need the most of the bound, a hill climb moves one coordinate at a time to a neighbouring binary32 number, to the other side of it, or to the other sign, and keeps the move if more of the bound is needed |

"Needs" is the largest `|det - determinant| / errbound` among the
evaluations whose `det` and `errbound` are finite: the share of its bound
that the worst evaluation uses. Above 1 would be a violation of (5).

<!-- float-filter-soundness:begin -->
| predicate | variant | corpus | corpus as floats | exponent sweep | one exponent per axis | one exponent per coordinate | Delaunay streams | directed | evaluations | of them certified |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | D | 0.666 | 0.667 | 0.497 | 0.623 | 0.699 | 0.909 | 0.999 | 562,716 | 284,171 |
| `orient2d` | C centre | 0.431 | 0.280 | 0.221 | 0.208 | 0.299 | 0.284 | 0.334 | 562,716 | 228,224 |
| `orient2d` | C zero | 0.282 | 0.227 | 0.202 | 0.144 | 0.243 | - | 0.749 | 350,583 | 39,516 |
| `orient2d` | C far | 0.375 | 0.371 | 0.193 | 0.216 | 0.301 | 0.474 | 0.583 | 562,716 | 178,620 |
| `orient3d` | D | 0.522 | 0.527 | 0.236 | 0.440 | 0.489 | 0.619 | 0.678 | 414,946 | 126,097 |
| `orient3d` | C centre | 0.312 | 0.139 | 0.068 | 0.006 | 0.107 | 0.104 | 0.153 | 414,946 | 100,767 |
| `orient3d` | C zero | 0.202 | 0.107 | 0.075 | 0.004 | 0.057 | - | 0.625 | 336,638 | 33,232 |
| `orient3d` | C far | 0.201 | 0.201 | 0.085 | 0.015 | 0.129 | 0.243 | 0.282 | 414,946 | 84,029 |
| `incircle` | D | 0.438 | 0.384 | 0.239 | 0.346 | 0.381 | 0.408 | 0.627 | 524,689 | 192,599 |
| `incircle` | C centre | 0.128 | 0.107 | 0.042 | 0.044 | 0.034 | 0.071 | 0.126 | 524,689 | 156,433 |
| `incircle` | C zero | 0.070 | 0.053 | 0.027 | 0.030 | 0.031 | - | 0.326 | 352,079 | 26,519 |
| `incircle` | C far | 0.119 | 0.066 | 0.018 | 0.020 | 0.066 | 0.103 | 0.193 | 524,689 | 81,233 |
| `insphere` | D | 0.292 | 0.207 | 0.211 | 0.160 | 0.244 | 0.321 | 0.405 | 452,087 | 120,322 |
| `insphere` | C centre | 0.034 | 0.027 | 0.010 | 0.001 | 0.003 | 0.020 | 0.042 | 452,087 | 98,154 |
| `insphere` | C zero | 0.034 | 0.026 | 0.009 | 0.001 | 0.007 | - | 0.320 | 337,629 | 27,087 |
| `insphere` | C far | 0.030 | 0.014 | 0.006 | 0.001 | 0.003 | 0.055 | 0.074 | 452,087 | 33,998 |

In all: 7,240,243 evaluations of a binary32 filter in the quick tier, 1,811,001 of them certified, no certified sign wrong and no finite estimate further from the determinant than its error bound. The binary64 batch rule returned the library's estimate and error bound, bit for bit, on all 920,000 corpus cases, certified 315,518 of them (the library's first test decides 328,394: it also certifies zeros of `orient2d`), and on the 251,804 cases of the slice rescaled over the exponent range of binary64 it certified 16,716, none with a wrong sign.
<!-- float-filter-soundness:end -->

Read the table as the limit of what these inputs can say about a constant.
A constant that is too small by less than the headroom passes, as it passes
every sign test.

<!-- float-filter-headroom:begin -->
The largest share of its bound that any evaluation of the quick tier needs, `orient2d` / `orient3d` / `incircle` / `insphere`: variant D 0.999 / 0.678 / 0.627 / 0.405; variant C, with whichever origin, 0.749 / 0.625 / 0.326 / 0.320. Without the directed inputs: variant D 0.909 / 0.619 / 0.438 / 0.321; variant C 0.474 / 0.312 / 0.128 / 0.055.
<!-- float-filter-headroom:end -->

Random inputs leave much of the bounds of the lifted predicates unused: with
`c` halved they catch `orient2d` and `orient3d` and not `incircle` and
`insphere`, and the conversion term of variant C they hardly exercise at
all. The directed inputs are there for that. With them a halved `c` is
caught for `incircle` too, and a halved `K` for the two orientation tests.
What still passes: a `c` that is half of what the derivation needs for
`insphere`, and a `K` that is half of it for `incircle` and `insphere`. That
each constant is large enough for every input rests on the derivation.

**Negative controls** (`negative_control.float_filter.<name>`): the same
check with one constant made too small, on a quarter of the quick corpus,
the directed inputs and the exponent inputs. Each counts the evaluations
that violate (5) or certify a wrong sign, for the variant and on the inputs
that its constant belongs to. The table gives what each control counts, and
how many it finds there in the quick tier:

<!-- float-filter-controls:begin -->
| control | what is loosened (`orient2d` / `orient3d` / `incircle` / `insphere`) | evaluations it counts | of them violate the bound or certify a wrong sign (`orient2d` / `orient3d` / `incircle` / `insphere`) |
|---|---|---|--:|
| `relative` | `c` divided by 2 / 2 / 2 / 4 | variant D on the directed inputs | 286 / 5 / 4 / 4 |
|  |  | variant D on the corpus | 39 / 1 / 0 / 0 |
|  |  | variant C with the origin at the centre on the corpus | 0 / 0 / 0 / 0 |
| `narrowing` | `K` divided by 2 / 2 / 4 / 4 | variant C with the origin at zero on the directed inputs | 5 / 4 / 3 / 2 |
|  |  | variant C with the origin far away on the corpus | 0 / 0 / 0 / 0 |
| `underflow` | `alpha` without its 2^-148 (D) or 2^-146 (C), and `tau = 0` | variant D on the exponent sweep | 8,046 / 8,308 / 8,346 / 8,174 |
|  |  | variant D with one exponent per axis | 11,952 / 16,538 / 14,363 / 17,199 |
|  |  | variant D with one exponent per coordinate | 2,660 / 1,200 / 1,654 / 435 |

A control passes only if, for every predicate, its counts add up to more than zero. Caught by the directed inputs alone, with nothing found on the corpus: `relative` for `incircle` and `insphere`; `narrowing` for every predicate.
<!-- float-filter-controls:end -->

The divisors are the smallest powers of two that these inputs catch; the
test requires the directed inputs to need at least a stated share of each
bound, so that a change of the generators cannot quietly take the controls'
teeth away.

**The numbers of this section are what the tests compute.** The tables
above are written from `bench/results/float-filter-soundness.json`, and the
registered tests are run with `--expect` and that file: each compares every
row it computes with the file's (every section of its predicate, the counts
of the binary64 rule, the counts of its control) and fails on a difference.
So the file cannot go stale unnoticed, and a platform on which the test
computes anything else fails the test. What the test does with one
predicate does not depend on the other predicates of the process, which is
what lets one process per predicate be compared with one file.

`float_filter.kernels` compares the batch kernels with the scalar filters,
verdict by verdict, on tens of thousands of calls per predicate including
zeros, infinities, NaNs and the ends of both exponent ranges, in batches
that do not fill the last vector. `bench.float_filter_census_smoke` and
`bench.float_filter_bench_smoke` run the census and the timing tool at a
small scale and fail on a certified sign that is not the exact one; the
timing tool checks all three filters on every chunk, whichever kernel was
timed on it. `bench.float_filter_suite_selftest` checks, on made-up runs
whose chunks are known, how the driver combines the processes of a timing
run (section 10).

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
The committed census counts 385,497,507 calls in 74 streams. No filter certified a sign other than the library's on any of them, and the library's sign was compared with the exact oracle on 1,505,791 of them (every 256th call of each predicate and stream) without a difference.
<!-- float-filter-census-total:end -->

All tables give `p`, **percent of the calls that are not certified**.
"Exactly zero" calls have a zero determinant: no filter with an error bound
certifies them. "Library's first test" is what the shipped library decides
without leaving its first filter (stages A0 and A).

### Standard suite

<!-- float-filter-census-standard:begin -->
| predicate | workload | calls | exactly zero | library's first test | binary64 batch filter | D | C |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 2,097,152 | 0 | 0 | 0 | 0 | <0.001 |
| `orient2d` | `wide_exponents` | 2,097,152 | 0 | 3.41 | 3.41 | 62.2 | 95.9 |
| `orient2d` | `near_degenerate` | 524,288 | 0 | 76.7 | 76.7 | 100 | 100 |
| `orient2d` | `degenerate_lattice` | 524,288 | 100 | 88.1 | 100 | 100 | 100 |
| `orient2d` | `degenerate_53bit` | 524,288 | 100 | 89.0 | 100 | 100 | 100 |
| `orient2d` | `stage_A0` | 2,097,152 | 0 | 0 | 0 | 0 | 0 |
| `orient2d` | `stage_A` | 2,097,152 | 0 | 0 | 0 | 0 | <0.001 |
| `orient2d` | `stage_B` | 524,288 | 0 | 100 | 100 | 100 | 100 |
| `orient2d` | `stage_Bx` | 524,288 | 0 | 100 | 100 | 100 | 100 |
| `orient2d` | `stage_C` | 524,288 | 0 | 100 | 100 | 100 | 100 |
| `orient2d` | `stage_D` | 524,288 | 40.5 | 100 | 100 | 100 | 100 |
| `orient2d` | `mix_easy` | 1,048,576 | 0 | 1.54 | 1.54 | 2.01 | 2.01 |
| `orient2d` | `mix_grid` | 1,048,576 | 7.02 | 6.18 | 7.02 | 7.02 | 7.02 |
| `orient2d` | `mix_surface` | 524,288 | 0 | 45.9 | 45.9 | 60.0 | 60.0 |
| `orient3d` | `uniform` | 2,097,152 | 0 | 0 | 0 | <0.001 | <0.001 |
| `orient3d` | `wide_exponents` | 1,048,576 | 0 | 5.21 | 5.21 | 97.0 | 99.9 |
| `orient3d` | `near_degenerate` | 65,536 | 0 | 99.5 | 99.5 | 100 | 100 |
| `orient3d` | `degenerate_lattice` | 65,536 | 100 | 100 | 100 | 100 | 100 |
| `orient3d` | `degenerate_53bit` | 32,768 | 100 | 100 | 100 | 100 | 100 |
| `orient3d` | `stage_B` | 32,768 | 0 | 100 | 100 | 100 | 100 |
| `orient3d` | `stage_Bx` | 65,536 | 0 | 100 | 100 | 100 | 100 |
| `orient3d` | `stage_C` | 65,536 | 0 | 100 | 100 | 100 | 100 |
| `orient3d` | `stage_D` | 32,768 | 36.3 | 100 | 100 | 100 | 100 |
| `orient3d` | `mix_easy` | 1,048,576 | 0 | 2.02 | 2.02 | 2.03 | 2.03 |
| `orient3d` | `mix_grid` | 1,048,576 | 6.95 | 6.95 | 6.95 | 6.95 | 6.95 |
| `orient3d` | `mix_surface` | 131,072 | 0 | 59.6 | 59.6 | 59.9 | 59.9 |
| `incircle` | `uniform` | 2,097,152 | 0 | 0 | 0 | <0.001 | 0.00196 |
| `incircle` | `wide_exponents` | 262,144 | 0 | 15.4 | 15.4 | 95.6 | 99.7 |
| `incircle` | `near_degenerate` | 32,768 | 0 | 91.2 | 91.2 | 100 | 100 |
| `incircle` | `degenerate_lattice` | 65,536 | 100 | 100 | 100 | 100 | 100 |
| `incircle` | `degenerate_53bit` | 16,384 | 100 | 100 | 100 | 100 | 100 |
| `incircle` | `stage_B` | 32,768 | 0 | 100 | 100 | 100 | 100 |
| `incircle` | `stage_Bx` | 65,536 | 0 | 100 | 100 | 100 | 100 |
| `incircle` | `stage_C` | 32,768 | 0 | 100 | 100 | 100 | 100 |
| `incircle` | `stage_D` | 16,384 | 26.0 | 100 | 100 | 100 | 100 |
| `incircle` | `mix_easy` | 524,288 | 0 | 1.84 | 1.84 | 2.03 | 2.03 |
| `incircle` | `mix_grid` | 524,288 | 7.01 | 7.01 | 7.01 | 7.01 | 7.01 |
| `incircle` | `mix_surface` | 32,768 | 0 | 54.0 | 54.0 | 59.4 | 59.4 |
| `insphere` | `uniform` | 2,097,152 | 0 | 0 | 0 | 0.00124 | 0.0297 |
| `insphere` | `wide_exponents` | 131,072 | 0 | 6.52 | 6.52 | 98.8 | 99.968 |
| `insphere` | `near_degenerate` | 8,192 | 0 | 99.6 | 99.6 | 100 | 100 |
| `insphere` | `degenerate_lattice` | 32,768 | 100 | 100 | 100 | 100 | 100 |
| `insphere` | `degenerate_53bit` | 8,192 | 100 | 100 | 100 | 100 | 100 |
| `insphere` | `stage_B` | 8,192 | 0 | 100 | 100 | 100 | 100 |
| `insphere` | `stage_Bx` | 32,768 | 0 | 100 | 100 | 100 | 100 |
| `insphere` | `stage_C` | 8,192 | 0 | 100 | 100 | 100 | 100 |
| `insphere` | `stage_D` | 8,192 | 59.3 | 100 | 100 | 100 | 100 |
| `insphere` | `mix_easy` | 262,144 | 0 | 2.04 | 2.04 | 2.05 | 2.07 |
| `insphere` | `mix_grid` | 262,144 | 7.02 | 7.02 | 7.02 | 7.02 | 7.05 |
| `insphere` | `mix_surface` | 16,384 | 0 | 59.9 | 59.9 | 60.1 | 60.1 |
<!-- float-filter-census-standard:end -->

### Delaunay streams

"C, origin zero" is variant C without re-centring: the coordinates are
narrowed as they are.

<!-- float-filter-census-delaunay:begin -->
| predicate | point set | calls | exactly zero | library's first test | binary64 batch filter | D | C | C, origin zero |
|---|---|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 4,441,946 | 0 | 0 | 0 | <0.001 | 0.0141 | 0.0288 |
| `orient2d` | `grid` | 3,987,203 | 10.7 | 1.53 | 10.7 | 10.7 | 10.7 | 10.7 |
| `orient2d` | `jittered_grid` | 4,322,731 | 0 | 0 | 0 | <0.001 | 1.46 | 5.71 |
| `orient2d` | `rotated_grid` | 4,331,702 | 1.97 | 2.05 | 2.05 | 10.7 | 10.7 | 10.7 |
| `orient2d` | `circle` | 472,586 | 0 | 0 | 0 | 0.0383 | 68.4 | 74.5 |
| `orient2d` | `clusters` | 4,725,468 | <0.001 | <0.001 | <0.001 | 0.163 | 66.3 | 69.6 |
| `orient3d` | `uniform` | 1,682,965 | 0 | 0 | 0 | <0.001 | 0.0150 | 0.0305 |
| `orient3d` | `grid` | 1,431,982 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 |
| `orient3d` | `jittered_grid` | 1,631,305 | 0 | 0 | 0 | 0.00546 | 1.90 | 20.3 |
| `orient3d` | `rotated_grid` | 1,547,849 | 4.55 | 7.61 | 7.61 | 23.5 | 23.5 | 23.5 |
| `orient3d` | `sphere` | 112,419 | 0 | 0 | 0 | <0.001 | 0.171 | 0.317 |
| `orient3d` | `clusters` | 1,782,308 | 0 | 0.0932 | 0.0932 | 8.42 | 67.1 | 70.2 |
| `incircle` | `uniform` | 4,506,944 | 0 | 0 | 0 | <0.001 | 0.707 | 1.39 |
| `incircle` | `grid` | 3,627,478 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 |
| `incircle` | `jittered_grid` | 4,485,821 | 0 | 0 | 0 | 0.0345 | 16.8 | 19.4 |
| `incircle` | `rotated_grid` | 4,477,757 | 0.713 | 2.54 | 2.54 | 19.4 | 19.4 | 19.4 |
| `incircle` | `circle` | 198,866 | 0 | 8.44 | 8.44 | 100 | 100 | 100 |
| `incircle` | `clusters` | 4,502,512 | 0 | 0.00955 | 0.00955 | 37.4 | 77.7 | 80.0 |
| `insphere` | `uniform` | 4,275,553 | 0 | 0 | 0 | 0.00227 | 1.19 | 2.26 |
| `insphere` | `grid` | 2,664,335 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 32.4 |
| `insphere` | `jittered_grid` | 4,118,957 | 0 | 0 | 0 | 0.158 | 26.0 | 42.3 |
| `insphere` | `rotated_grid` | 3,839,347 | 5.49 | 34.0 | 34.0 | 38.6 | 38.6 | 38.6 |
| `insphere` | `sphere` | 88,716 | 0 | 91.8 | 91.8 | 100 | 100 | 100 |
| `insphere` | `clusters` | 4,266,143 | 0 | 0.173 | 0.173 | 48.7 | 80.5 | 83.2 |
<!-- float-filter-census-delaunay:end -->

### Point sets that were binary32 to begin with

The same families with every coordinate rounded to binary32 and stored in
binary64, triangulated again. Such data has its near-degeneracies at the
binary32 rounding level (points of a sphere rounded to binary32 are
cospherical to about 2^-24): far enough from degenerate for the binary64
filter, not for a binary32 one.

<!-- float-filter-census-floats:begin -->
| predicate | point set | calls | exactly zero | library's first test | binary64 batch filter | D | C |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 4,440,867 | 0 | 0 | 0 | <0.001 | 0.0134 |
| `orient2d` | `grid` | 3,987,203 | 10.7 | 1.53 | 10.7 | 10.7 | 10.7 |
| `orient2d` | `jittered_grid` | 4,408,682 | 0.0323 | 0.00540 | 0.0323 | 0.0442 | 1.44 |
| `orient2d` | `rotated_grid` | 4,280,768 | 1.68 | 1.68 | 1.68 | 1.79 | 10.7 |
| `orient2d` | `circle` | 463,385 | 0.0449 | 0.0358 | 0.0449 | 0.0570 | 68.7 |
| `orient2d` | `clusters` | 6,460,321 | 9.78 | 0.232 | 9.78 | 9.79 | 47.6 |
| `orient3d` | `uniform` | 1,683,108 | 0 | 0 | 0 | <0.001 | 0.0144 |
| `orient3d` | `grid` | 1,431,982 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 |
| `orient3d` | `jittered_grid` | 1,681,191 | 0.0523 | 0.0523 | 0.0523 | 0.0572 | 1.88 |
| `orient3d` | `rotated_grid` | 1,541,325 | 6.54 | 6.54 | 6.54 | 9.45 | 23.6 |
| `orient3d` | `sphere` | 114,761 | 0 | 0 | 0 | <0.001 | 0.174 |
| `orient3d` | `clusters` | 2,857,755 | 4.28 | 4.29 | 4.29 | 10.1 | 25.6 |
| `incircle` | `uniform` | 4,507,304 | 0 | 0 | 0 | <0.001 | 0.707 |
| `incircle` | `grid` | 3,627,478 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 |
| `incircle` | `jittered_grid` | 4,486,333 | 0.00221 | 0.00221 | 0.00221 | 0.269 | 16.7 |
| `incircle` | `rotated_grid` | 4,465,718 | 0.566 | 0.566 | 0.566 | 3.79 | 19.4 |
| `incircle` | `circle` | 250,308 | 0 | 0 | 0 | 14.1 | 100 |
| `incircle` | `clusters` | 2,327,941 | 0.481 | 0.485 | 0.485 | 24.7 | 56.9 |
| `insphere` | `uniform` | 4,276,150 | 0 | 0 | 0 | 0.00227 | 1.19 |
| `insphere` | `grid` | 2,664,335 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 |
| `insphere` | `jittered_grid` | 4,116,787 | 0 | 0 | 0 | 0.158 | 25.9 |
| `insphere` | `rotated_grid` | 3,941,911 | 4.31 | 4.34 | 4.34 | 31.8 | 38.9 |
| `insphere` | `sphere` | 87,118 | 0 | 0 | 0 | 96.4 | 100 |
| `insphere` | `clusters` | 2,640,304 | 0.163 | 0.204 | 0.204 | 20.3 | 68.5 |
<!-- float-filter-census-floats:end -->

### Far from the origin

The point sets translated by 2^5, 2^10 and 2^20 times their extent along
every axis (in binary64, so a translated set is a slightly different set:
coordinates lose the bits the translation pushes out, and the families with
structure below that, `clusters`, `circle`, `sphere`, `rotated_grid`, change
character). Variant D is shown for comparison: it takes differences in
binary64 and does not care.

<!-- float-filter-census-translated:begin -->
| predicate | point set | D, by 2^5 extents | D, by 2^10 extents | D, by 2^20 extents | C, not translated: re-centred | origin zero | C, by 2^5 extents: re-centred | origin zero | C, by 2^10 extents: re-centred | origin zero | C, by 2^20 extents: re-centred | origin zero |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | <0.001 | <0.001 | <0.001 | 0.0141 | 0.0288 | 0.0141 | 0.923 | 0.0141 | 29.5 | 0.0144 | >99.999 |
| `orient2d` | `grid` | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.8 | 10.7 | 16.5 | 10.7 | >99.999 |
| `orient2d` | `jittered_grid` | <0.001 | <0.001 | <0.001 | 1.46 | 5.71 | 1.46 | 10.6 | 1.45 | 15.8 | 1.47 | >99.999 |
| `orient2d` | `rotated_grid` | 10.8 | 10.8 | 10.6 | 10.7 | 10.7 | 10.8 | 10.9 | 10.8 | 24.7 | 10.9 | 100 |
| `orient2d` | `circle` | 0.0385 | 0.0399 | 0.0271 | 68.4 | 74.5 | 68.2 | 92.6 | 68.3 | 98.3 | 68.3 | 99.989 |
| `orient2d` | `clusters` | 3.96 | 6.04 | 8.32 | 66.3 | 69.6 | 75.3 | 84.5 | 65.3 | 81.0 | 34.6 | 100 |
| `orient3d` | `uniform` | <0.001 | <0.001 | <0.001 | 0.0150 | 0.0305 | 0.0150 | 0.876 | 0.0150 | 20.4 | 0.0153 | 100 |
| `orient3d` | `grid` | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 27.2 | 25.0 | 100 |
| `orient3d` | `jittered_grid` | 0.00546 | 0.00546 | 0.00502 | 1.90 | 20.3 | 1.90 | 22.9 | 1.90 | 25.0 | 1.91 | 100 |
| `orient3d` | `rotated_grid` | 23.4 | 24.0 | 23.7 | 23.5 | 23.5 | 23.4 | 23.5 | 24.0 | 29.9 | 23.7 | 100 |
| `orient3d` | `sphere` | <0.001 | 0.00176 | 0.00177 | 0.171 | 0.317 | 0.168 | 9.28 | 0.168 | 72.6 | 0.148 | 100 |
| `orient3d` | `clusters` | 6.17 | 54.3 | 14.5 | 67.1 | 70.2 | 65.9 | 78.9 | 72.6 | 85.6 | 35.8 | 100 |
| `incircle` | `uniform` | <0.001 | <0.001 | <0.001 | 0.707 | 1.39 | 0.707 | 35.6 | 0.707 | 99.6 | 0.707 | 100 |
| `incircle` | `grid` | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 25.1 | 22.0 | 99.4 | 22.0 | 100 |
| `incircle` | `jittered_grid` | 0.0345 | 0.0345 | 0.0341 | 16.8 | 19.4 | 16.8 | 21.9 | 16.8 | 99.5 | 16.8 | 100 |
| `incircle` | `rotated_grid` | 20.6 | 20.7 | 20.7 | 19.4 | 19.4 | 20.6 | 36.9 | 20.7 | 99.8 | 20.7 | 100 |
| `incircle` | `circle` | 99.991 | 99.8 | 70.6 | 100 | 100 | 100 | 100 | 100 | 100 | 100 | 100 |
| `incircle` | `clusters` | 28.3 | 17.0 | 1.28 | 77.7 | 80.0 | 74.5 | 88.8 | 70.4 | 99.7 | 59.1 | 100 |
| `insphere` | `uniform` | 0.00227 | 0.00227 | 0.00229 | 1.19 | 2.26 | 1.19 | 41.4 | 1.19 | 99.4 | 1.19 | 100 |
| `insphere` | `grid` | 30.4 | 30.4 | 30.4 | 30.4 | 32.4 | 30.4 | 37.5 | 30.4 | 97.4 | 30.4 | 100 |
| `insphere` | `jittered_grid` | 0.158 | 0.158 | 0.158 | 26.0 | 42.3 | 26.0 | 46.7 | 26.0 | 98.2 | 26.0 | 100 |
| `insphere` | `rotated_grid` | 37.4 | 38.7 | 39.6 | 38.6 | 38.6 | 37.4 | 47.9 | 38.7 | 98.0 | 39.6 | 100 |
| `insphere` | `sphere` | 100 | 100 | 100 | 100 | 100 | 100 | 100 | 100 | 100 | 100 | 100 |
| `insphere` | `clusters` | 44.7 | 39.8 | 18.2 | 80.5 | 83.2 | 79.0 | 92.2 | 77.1 | 99.9 | 68.8 | 100 |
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
| predicate | point set | C | conversion term / 4 | / 16 | / 64 | no conversion term | the estimate has no or the wrong sign | D | D: the estimate has no or the wrong sign |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 0.0141 | 0.00358 | 0.00104 | <0.001 | <0.001 | <0.001 | <0.001 | 0 |
| `orient2d` | `grid` | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 |
| `orient2d` | `jittered_grid` | 1.46 | 0.369 | 0.0852 | 0.0397 | 0.00396 | 0.0292 | <0.001 | <0.001 |
| `orient2d` | `rotated_grid` | 10.7 | 10.7 | 8.16 | 5.08 | 2.49 | 7.25 | 10.7 | 10.1 |
| `orient2d` | `circle` | 68.4 | 52.6 | 29.5 | 8.69 | 0.0605 | 12.6 | 0.0383 | 0.00466 |
| `orient2d` | `clusters` | 66.3 | 63.1 | 61.3 | 58.1 | 52.2 | 52.8 | 0.163 | 0.143 |
| `orient3d` | `uniform` | 0.0150 | 0.00404 | <0.001 | <0.001 | <0.001 | 0 | <0.001 | 0 |
| `orient3d` | `grid` | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 |
| `orient3d` | `jittered_grid` | 1.90 | 0.698 | 0.298 | 0.164 | 0.00570 | 0.00864 | 0.00546 | <0.001 |
| `orient3d` | `rotated_grid` | 23.5 | 23.5 | 23.5 | 22.1 | 15.7 | 15.0 | 23.5 | 20.8 |
| `orient3d` | `sphere` | 0.171 | 0.0471 | 0.0125 | 0.00267 | 0 | <0.001 | <0.001 | 0 |
| `orient3d` | `clusters` | 67.1 | 63.8 | 62.1 | 57.8 | 50.2 | 50.9 | 8.42 | 0.228 |
| `incircle` | `uniform` | 0.707 | 0.182 | 0.0452 | 0.0113 | <0.001 | <0.001 | <0.001 | 0 |
| `incircle` | `grid` | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 |
| `incircle` | `jittered_grid` | 16.8 | 7.58 | 2.23 | 0.628 | 0.0492 | 0.0602 | 0.0345 | 0.00125 |
| `incircle` | `rotated_grid` | 19.4 | 19.4 | 19.4 | 19.4 | 4.87 | 10.1 | 19.4 | 17.0 |
| `incircle` | `circle` | 100 | 100 | 100 | 98.8 | 8.46 | 50.1 | 100 | 50.3 |
| `incircle` | `clusters` | 77.7 | 75.0 | 71.1 | 65.7 | 53.2 | 55.1 | 37.4 | 33.8 |
| `insphere` | `uniform` | 1.19 | 0.318 | 0.0827 | 0.0220 | 0.00227 | <0.001 | 0.00227 | 0 |
| `insphere` | `grid` | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 |
| `insphere` | `jittered_grid` | 26.0 | 13.1 | 5.26 | 2.03 | 0.157 | 0.0177 | 0.158 | 0.00313 |
| `insphere` | `rotated_grid` | 38.6 | 38.6 | 38.6 | 38.6 | 38.5 | 22.8 | 38.6 | 24.4 |
| `insphere` | `sphere` | 100 | 100 | 100 | 100 | 96.7 | 51.7 | 100 | 53.8 |
| `insphere` | `clusters` | 80.5 | 76.6 | 73.3 | 68.1 | 50.4 | 52.4 | 48.7 | 38.5 |
| `orient2d` | `uniform`, as floats | 0.0134 | 0.00369 | <0.001 | <0.001 | <0.001 | <0.001 | <0.001 | 0 |
| `orient2d` | `grid`, as floats | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 | 10.7 |
| `orient2d` | `jittered_grid`, as floats | 1.44 | 0.328 | 0.210 | 0.202 | 0.0442 | 0.0350 | 0.0442 | 0.0350 |
| `orient2d` | `rotated_grid`, as floats | 10.7 | 9.83 | 4.04 | 2.10 | 1.42 | 2.56 | 1.79 | 1.70 |
| `orient2d` | `circle`, as floats | 68.7 | 52.3 | 24.7 | 6.92 | 0.0824 | 5.43 | 0.0570 | 0.0451 |
| `orient2d` | `clusters`, as floats | 47.6 | 45.3 | 38.3 | 22.5 | 20.1 | 20.1 | 9.79 | 9.79 |
| `orient3d` | `uniform`, as floats | 0.0144 | 0.00362 | <0.001 | <0.001 | <0.001 | 0 | <0.001 | 0 |
| `orient3d` | `grid`, as floats | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 | 25.0 |
| `orient3d` | `jittered_grid`, as floats | 1.88 | 0.711 | 0.382 | 0.263 | 0.0572 | 0.0531 | 0.0572 | 0.0525 |
| `orient3d` | `rotated_grid`, as floats | 23.6 | 23.6 | 19.8 | 14.1 | 9.39 | 7.04 | 9.45 | 6.86 |
| `orient3d` | `sphere`, as floats | 0.174 | 0.0566 | 0.0200 | 0.00349 | <0.001 | 0 | <0.001 | 0 |
| `orient3d` | `clusters`, as floats | 25.6 | 23.2 | 22.0 | 19.0 | 13.3 | 12.9 | 10.1 | 4.51 |
| `incircle` | `uniform`, as floats | 0.707 | 0.181 | 0.0459 | 0.0115 | <0.001 | <0.001 | <0.001 | 0 |
| `incircle` | `grid`, as floats | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 | 22.0 |
| `incircle` | `jittered_grid`, as floats | 16.7 | 7.56 | 2.39 | 0.665 | 0.269 | 0.0300 | 0.269 | 0.0300 |
| `incircle` | `rotated_grid`, as floats | 19.4 | 19.4 | 19.4 | 18.8 | 3.47 | 3.18 | 3.79 | 1.87 |
| `incircle` | `circle`, as floats | 100 | 100 | 99.988 | 97.9 | 8.16 | 18.7 | 14.1 | 0.837 |
| `incircle` | `clusters`, as floats | 56.9 | 51.7 | 44.1 | 33.7 | 24.7 | 24.7 | 24.7 | 24.7 |
| `insphere` | `uniform`, as floats | 1.19 | 0.318 | 0.0833 | 0.0220 | 0.00232 | 0 | 0.00227 | 0 |
| `insphere` | `grid`, as floats | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 | 30.4 |
| `insphere` | `jittered_grid`, as floats | 25.9 | 13.1 | 5.24 | 2.02 | 0.157 | 0.00561 | 0.158 | 0.00345 |
| `insphere` | `rotated_grid`, as floats | 38.9 | 38.9 | 38.9 | 38.8 | 31.7 | 5.78 | 31.8 | 5.52 |
| `insphere` | `sphere`, as floats | 100 | 100 | 100 | 100 | 95.1 | 26.2 | 96.4 | 15.4 |
| `insphere` | `clusters`, as floats | 68.5 | 62.3 | 56.9 | 48.5 | 23.0 | 24.6 | 20.3 | 20.2 |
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
processes (`tools/float_filter_bench.py`), and after every timed chunk a
check of every verdict of all three filters and of every sum of signs
against the exact signs.

**Chunks, and a rotation.** A stream is cut into chunks of calls, each laid
out as structure-of-arrays columns before it is timed. There are eight
kernels: the library's scalar call, the three batch filters, a pipeline
for each of the three filters, and the narrowing. In one process chunk `i`
is timed with kernel `(i + r) mod 8`, right after the same kernel ran on
chunk `i - 1`, so no kernel sees an input twice. The chunks of a stream
differ from each other: a triangulation changes along the way, and a
mixture has more hard calls in one chunk than in the next. So the driver
starts its processes with `r` = 0, 1, ..., 7, 0, 1, ...: every kernel is
timed on every chunk, in two processes. The cost of a kernel is the total,
over the chunks for which every kernel of the stream has a kept sample, of
the median of the chunk, per call. **All kernels of a stream are compared
on the same calls**, and the shares of calls that a filter does not
certify, given in the tables below, are those of the same chunks. (They
differ a little from the census of section 9, which counts whole and larger
streams.)

**Streams.** Of the standard suite: `uniform`, `wide_exponents` and the three
mixtures. All twelve Delaunay streams, on the point sets of
[benchmarking.md](benchmarking.md#realistic-call-streams), the large ones
cut down:

<!-- float-filter-streams:begin -->
The point sets of the timed Delaunay streams have 125,000 points in the plane (`grid`, `jittered_grid`, `rotated_grid` 124,609; `circle` 50,000) and 65,000 points in space (`grid`, `jittered_grid`, `rotated_grid` 64,000; `sphere` 5,000). A stream is 64 chunks of 8,192 calls (those of a Delaunay stream spread evenly over the calls of the triangulation); a short stream, or one whose calls cost thousands of cycles, has fewer: `orient2d` on `delaunay2d_circle` (56), `orient3d` on `delaunay3d_sphere` (12), `incircle` on `mix_surface` (16), `incircle` on `delaunay2d_circle` (23), `insphere` on `mix_surface` (16), `insphere` on `delaunay3d_sphere` (9).
<!-- float-filter-streams:end -->

The kernels:

- **Library, scalar call**: `shewchuk_<predicate>()` through a function
  pointer, one call after the other: the loop of the standard harness, its
  cost included.
- **Binary64 filter, 2 lanes**; **D, 4 lanes** (the binary64 subtractions
  and the conversions included); **C, 4 lanes** (on columns that are
  binary32 already): filter only, one verdict byte per call.
- **Narrowing**: variant C's one-time step, per coordinate of the point set.

**The column layout.** Coordinate `k` of call `i` of a chunk is at
`columns[k * stride + i]`: `orient2d` has 6 columns, `orient3d` 12,
`incircle` 8, `insphere` 15.

<!-- float-filter-layout:begin -->
Two layouts were timed.

- **Columns back to back**: `stride` is 8,192, the calls of a chunk. From one column to the next that is 64 KiB of binary64 or 32 KiB of binary32, both multiples of 16 KiB, the page size of this machine. All columns of a chunk then have the same address modulo a page, and compete for the same set of a first-level data cache whose ways are no larger than a page (the usual construction; the one of this CPU holds 128 KiB, and how it is organized was not looked up). Arrays that a caller allocates one by one are aligned to pages and lie the same way. Every number of this page that does not say otherwise is for this layout.
- **Columns 8,328 apart**: 136 values more, which puts every binary64 column 17 cache lines of 64 bytes further on, modulo a page, than the one before it.

With the second layout (first compiler, `uniform`) the three batch kernels of `orient3d` take 12.5% to 15.2% fewer cycles and those of `insphere` 7.1% to 10.7% fewer; those of `orient2d` and `incircle` change by at most 2.6%, and the scalar call, which reads one array call after call, by at most 0.5%.
<!-- float-filter-layout:end -->

Which of the two a batch entry point would meet is its caller's choice, not
its own. An interface that takes the calls one after the other (as the
scalar loop reads them) and splits them into lanes itself would not depend
on it; that was not timed.

<!-- float-filter-timing:begin -->
**Apple clang 21**, CPU cycles per call on `uniform` (kernels: neon):

| predicate | columns of a chunk | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | narrowing, per coordinate |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | back to back | 4.29 | 3.62 | 3.17 | 2.37 | 1.14x | 1.53x | 1.17 | 0.51 |
| `orient2d` | 8,328 apart | 4.31 | 3.57 | 3.10 | 2.38 | 1.15x | 1.50x | 1.13 | 0.52 |
| `orient3d` | back to back | 11.1 | 8.60 | 7.48 | 5.61 | 1.15x | 1.53x | 1.18 | 0.51 |
| `orient3d` | 8,328 apart | 11.2 | 7.52 | 6.42 | 4.76 | 1.17x | 1.58x | 1.15 | 0.51 |
| `incircle` | back to back | 12.0 | 9.10 | 6.06 | 4.83 | 1.50x | 1.88x | 1.20 | 0.51 |
| `incircle` | 8,328 apart | 12.0 | 9.10 | 5.90 | 4.79 | 1.54x | 1.90x | 1.12 | 0.51 |
| `insphere` | back to back | 24.7 | 23.0 | 14.5 | 11.5 | 1.58x | 2.00x | 1.15 | 0.51 |
| `insphere` | 8,328 apart | 24.7 | 21.0 | 13.0 | 10.7 | 1.62x | 1.97x | 1.18 | 0.51 |

**GCC 16**, CPU cycles per call on `uniform` (kernels: neon):

| predicate | columns of a chunk | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | narrowing, per coordinate |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | back to back | 4.30 | 3.27 | 3.06 | 2.24 | 1.07x | 1.46x | 1.41 | 0.52 |
| `orient2d` | 8,328 apart | 4.30 | 3.14 | 2.93 | 2.13 | 1.07x | 1.48x | 1.40 | 0.52 |
| `orient3d` | back to back | 11.1 | 8.35 | 7.83 | 5.60 | 1.07x | 1.49x | 1.44 | 0.51 |
| `orient3d` | 8,328 apart | 11.2 | 7.20 | 6.35 | 4.61 | 1.13x | 1.56x | 1.41 | 0.51 |
| `incircle` | back to back | 12.1 | 8.73 | 6.03 | 4.76 | 1.45x | 1.84x | 1.41 | 0.51 |
| `incircle` | 8,328 apart | 12.1 | 8.68 | 5.75 | 4.58 | 1.51x | 1.90x | 1.44 | 0.51 |
| `insphere` | back to back | 25.0 | 22.0 | 14.2 | 11.2 | 1.55x | 1.97x | 1.35 | 0.51 |
| `insphere` | 8,328 apart | 25.0 | 20.9 | 12.9 | 10.6 | 1.62x | 1.98x | 1.44 | 0.51 |

**LLVM 22**, CPU cycles per call on `uniform` (kernels: neon):

| predicate | columns of a chunk | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | narrowing, per coordinate |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | back to back | 4.30 | 3.58 | 3.17 | 2.37 | 1.13x | 1.51x | 1.20 | 0.51 |
| `orient2d` | 8,328 apart | 4.30 | 3.50 | 3.09 | 2.35 | 1.13x | 1.49x | 1.17 | 0.52 |
| `orient3d` | back to back | 11.1 | 8.66 | 7.51 | 5.60 | 1.15x | 1.55x | 1.18 | 0.51 |
| `orient3d` | 8,328 apart | 11.1 | 7.46 | 6.42 | 4.76 | 1.16x | 1.57x | 1.18 | 0.51 |
| `incircle` | back to back | 12.0 | 9.13 | 6.05 | 4.84 | 1.51x | 1.88x | 1.17 | 0.51 |
| `incircle` | 8,328 apart | 12.0 | 9.06 | 5.90 | 4.79 | 1.53x | 1.89x | 1.18 | 0.51 |
| `insphere` | back to back | 24.7 | 23.0 | 14.4 | 11.6 | 1.60x | 1.99x | 1.19 | 0.51 |
| `insphere` | 8,328 apart | 24.7 | 21.0 | 13.0 | 10.6 | 1.62x | 1.97x | 1.15 | 0.51 |

16 fresh processes per file, two for each of the eight rotations of the kernels over the chunks, so that every kernel was timed on every chunk of a stream in two processes (1,407 of the 1,472 rows of the files have both samples of every chunk, the others at least one). A batch kernel has no branch that depends on its input: over the 44 streams of the first compiler its cost differs from that on `uniform` by at most 6.9% (columns back to back) and 2.1% (columns 8,328 apart). The run-to-run variation of a row (each process's total over the medians' total on its chunks) is at most 0.4% in the median of a file; it is above 2% for 24 rows, the most for `incircle/mix_surface/narrow` (6.2%). The load average during the measurements was 1 to 2.
<!-- float-filter-timing:end -->

**A filter, then the library.** The kernel writes its verdicts; a second
pass gives every call it could not certify to the library's scalar call
(its binary64 coordinates gathered from the columns) and sums the signs of
all calls, as the loop of the scalar call does. The tables give, per
stream: the share of the timed calls that each filter does not certify; of
the calls that variant D hands on, the share that the binary64 batch filter
certifies (the calls of the band between the two precisions, which the
library then decides in its first filter; what becomes of the others is
said under the first table); the cost of the scalar call alone; and what
each filter in front of it saves per call. Negative: the pipeline is slower
than the scalar call alone.

Measured with the first compiler, columns back to back:

<!-- float-filter-pipelines:begin -->
| predicate | calls | not certified, %: binary64 batch filter | D | C | of the calls D hands on: certified by the binary64 batch filter, % | library alone | cycles saved per call by the binary64 batch filter, then library | D, then library | C, then library |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 0 | 0 | <0.001 | - | 4.29 | −0.50 | −0.05 | +0.76 |
| `orient2d` | `wide_exponents` | 3.40 | 62.1 | 95.9 | 94.5 | 9.00 | −0.48 | −15.0 | −10.3 |
| `orient2d` | `mix_easy` | 1.54 | 2.01 | 2.01 | 23.1 | 5.54 | −0.70 | −0.68 | +0.01 |
| `orient2d` | `mix_grid` | 7.03 | 7.03 | 7.03 | 0 | 8.56 | +0.02 | +0.37 | +1.09 |
| `orient2d` | `mix_surface` | 45.9 | 60.0 | 60.0 | 23.4 | 39.5 | +3.97 | −4.69 | −4.39 |
| `orient2d` | `delaunay2d_uniform` | 0 | <0.001 | 0.00668 | 100 | 4.30 | −0.53 | −0.06 | +0.74 |
| `orient2d` | `delaunay2d_grid` | 11.0 | 11.0 | 11.0 | 0 | 9.82 | +0.03 | +0.41 | +1.19 |
| `orient2d` | `delaunay2d_jittered_grid` | 0 | 0.00114 | 0.780 | 100 | 4.30 | −0.52 | −0.06 | +0.23 |
| `orient2d` | `delaunay2d_rotated_grid` | 1.71 | 11.0 | 11.0 | 84.5 | 5.42 | −0.68 | −3.91 | −3.16 |
| `orient2d` | `delaunay2d_circle` | 0 | 0.0390 | 69.5 | 100 | 4.30 | −0.50 | −0.08 | −9.14 |
| `orient2d` | `delaunay2d_clusters` | <0.001 | 0.529 | 66.7 | 99.964 | 4.30 | −0.53 | −0.14 | −6.62 |
| `orient3d` | `uniform` | 0 | 0 | <0.001 | - | 11.1 | +1.36 | +2.49 | +4.38 |
| `orient3d` | `wide_exponents` | 5.19 | 97.0 | 99.9 | 94.6 | 52.1 | +0.17 | −23.8 | −22.3 |
| `orient3d` | `mix_easy` | 2.00 | 2.02 | 2.02 | 0.549 | 14.3 | +0.58 | +1.67 | +3.51 |
| `orient3d` | `mix_grid` | 6.94 | 6.94 | 6.94 | 0 | 21.5 | −0.29 | +0.73 | +2.57 |
| `orient3d` | `mix_surface` | 59.7 | 60.0 | 60.0 | 0.498 | 81.1 | −24.0 | −23.1 | −21.5 |
| `orient3d` | `delaunay3d_uniform` | 0 | 0 | 0.0132 | - | 11.2 | +1.33 | +2.50 | +4.23 |
| `orient3d` | `delaunay3d_grid` | 25.7 | 25.7 | 25.7 | 0 | 44.9 | −7.25 | −6.07 | −4.24 |
| `orient3d` | `delaunay3d_jittered_grid` | 0 | 0.00420 | 1.79 | 100 | 11.2 | +1.30 | +2.43 | +3.14 |
| `orient3d` | `delaunay3d_rotated_grid` | 7.69 | 23.9 | 23.9 | 67.8 | 22.0 | −1.06 | −11.2 | −9.37 |
| `orient3d` | `delaunay3d_sphere` | 0 | 0.00102 | 0.186 | 100 | 11.2 | +1.24 | +2.46 | +4.00 |
| `orient3d` | `delaunay3d_clusters` | 0.102 | 7.53 | 67.9 | 98.6 | 11.3 | +1.23 | −0.25 | −13.9 |
| `incircle` | `uniform` | 0 | <0.001 | 0.00134 | 100 | 12.0 | +1.69 | +4.76 | +6.00 |
| `incircle` | `wide_exponents` | 15.5 | 95.6 | 99.7 | 83.8 | 145 | +0.30 | −20.4 | −18.8 |
| `incircle` | `mix_easy` | 1.84 | 2.03 | 2.04 | 9.50 | 14.4 | +1.56 | +4.40 | +5.52 |
| `incircle` | `mix_grid` | 7.01 | 7.01 | 7.01 | 0.00272 | 20.7 | +1.93 | +4.78 | +6.05 |
| `incircle` | `mix_surface` | 54.4 | 59.9 | 59.9 | 9.08 | 70.0 | −1.08 | −1.73 | −0.43 |
| `incircle` | `delaunay2d_uniform` | 0 | <0.001 | 0.373 | 100 | 12.0 | +1.67 | +4.76 | +5.57 |
| `incircle` | `delaunay2d_grid` | 22.3 | 22.3 | 22.3 | 0 | 38.6 | +2.45 | +4.85 | +6.32 |
| `incircle` | `delaunay2d_jittered_grid` | 0 | 0.0380 | 12.5 | 100 | 12.0 | +1.69 | +4.70 | +0.47 |
| `incircle` | `delaunay2d_rotated_grid` | 4.06 | 19.6 | 19.6 | 79.3 | 17.2 | +1.73 | −4.33 | −3.16 |
| `incircle` | `delaunay2d_circle` | 7.38 | 100 | 100 | 92.6 | 20.6 | +1.47 | −18.6 | −17.0 |
| `incircle` | `delaunay2d_clusters` | 0.0298 | 39.9 | 78.1 | 99.9 | 12.0 | +1.63 | −4.37 | −12.0 |
| `insphere` | `uniform` | 0 | 0.00210 | 0.0307 | 100 | 24.7 | +0.53 | +8.98 | +11.9 |
| `insphere` | `wide_exponents` | 6.53 | 98.8 | 99.973 | 93.4 | 121 | −1.44 | −37.3 | −35.7 |
| `insphere` | `mix_easy` | 2.02 | 2.03 | 2.06 | 0.432 | 29.6 | −0.39 | +8.08 | +10.9 |
| `insphere` | `mix_grid` | 6.99 | 6.99 | 7.02 | 0.0191 | 41.9 | −1.14 | +7.23 | +9.92 |
| `insphere` | `mix_surface` | 59.9 | 60.2 | 60.2 | 0.360 | 157 | −21.1 | −14.1 | −11.4 |
| `insphere` | `delaunay3d_uniform` | 0 | 0.00362 | 1.09 | 100 | 24.7 | +0.54 | +8.69 | +10.5 |
| `insphere` | `delaunay3d_grid` | 30.5 | 30.5 | 30.5 | 0 | 98.3 | −6.20 | +1.46 | +4.13 |
| `insphere` | `delaunay3d_jittered_grid` | 0 | 0.157 | 25.2 | 100 | 24.7 | +0.47 | +8.54 | −2.91 |
| `insphere` | `delaunay3d_rotated_grid` | 35.2 | 39.5 | 39.5 | 11.0 | 109 | −7.50 | −5.53 | −2.82 |
| `insphere` | `delaunay3d_sphere` | 91.3 | 100 | 100 | 8.73 | 190 | −53.1 | −54.6 | −53.8 |
| `insphere` | `delaunay3d_clusters` | 0.119 | 49.7 | 81.1 | 99.8 | 25.3 | +0.50 | −12.2 | −23.9 |

The share in the sixth column is of calls that the library then decides in its first filter. For `orient3d`, `incircle` and `insphere` every other call that D hands on goes on to the stages behind that filter, on every timed stream. For `orient2d` the library's first test also decides calls that no error bound certifies, by its branch for two products with a zero factor ([section 7](#7-the-binary64-filter-of-the-comparison)), and those do not go on either: of the calls that D hands on, 4,356 of 36,878 on `mix_grid` (11.8%), 49,479 of 57,637 on `delaunay2d_grid` (85.8%) and 5 of 57,872 on `delaunay2d_rotated_grid`.
<!-- float-filter-pipelines:end -->

The same with the columns 8,328 values apart:

<!-- float-filter-pipelines-padded:begin -->
| predicate | calls | not certified, %: binary64 batch filter | D | C | of the calls D hands on: certified by the binary64 batch filter, % | library alone | cycles saved per call by the binary64 batch filter, then library | D, then library | C, then library |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 0 | 0 | <0.001 | - | 4.31 | −0.38 | +0.05 | +0.78 |
| `orient2d` | `wide_exponents` | 3.40 | 62.1 | 95.9 | 94.5 | 9.01 | −0.28 | −14.7 | −9.74 |
| `orient2d` | `mix_easy` | 1.54 | 2.01 | 2.01 | 23.1 | 5.55 | −0.58 | −0.55 | +0.14 |
| `orient2d` | `mix_grid` | 7.03 | 7.03 | 7.03 | 0 | 8.56 | +0.21 | +0.56 | +1.25 |
| `orient2d` | `mix_surface` | 45.9 | 60.0 | 60.0 | 23.4 | 39.5 | +4.83 | −3.43 | −3.02 |
| `orient2d` | `delaunay2d_uniform` | 0 | <0.001 | 0.00668 | 100 | 4.32 | −0.41 | +0.05 | +0.79 |
| `orient2d` | `delaunay2d_grid` | 11.0 | 11.0 | 11.0 | 0 | 9.83 | +0.32 | +0.64 | +1.38 |
| `orient2d` | `delaunay2d_jittered_grid` | 0 | 0.00114 | 0.780 | 100 | 4.30 | −0.42 | +0.02 | +0.26 |
| `orient2d` | `delaunay2d_rotated_grid` | 1.71 | 11.0 | 11.0 | 84.5 | 5.40 | −0.56 | −3.63 | −2.96 |
| `orient2d` | `delaunay2d_circle` | 0 | 0.0390 | 69.5 | 100 | 4.30 | −0.43 | −0.01 | −9.07 |
| `orient2d` | `delaunay2d_clusters` | <0.001 | 0.529 | 66.7 | 99.964 | 4.29 | −0.42 | −0.07 | −6.49 |
| `orient3d` | `uniform` | 0 | 0 | <0.001 | - | 11.2 | +2.48 | +3.57 | +5.26 |
| `orient3d` | `wide_exponents` | 5.19 | 97.0 | 99.9 | 94.6 | 52.2 | +1.84 | −21.5 | −20.0 |
| `orient3d` | `mix_easy` | 2.00 | 2.02 | 2.02 | 0.549 | 14.3 | +1.87 | +2.87 | +4.60 |
| `orient3d` | `mix_grid` | 6.94 | 6.94 | 6.94 | 0 | 21.5 | +1.55 | +2.47 | +4.12 |
| `orient3d` | `mix_surface` | 59.7 | 60.0 | 60.0 | 0.498 | 81.2 | −18.3 | −17.6 | −16.3 |
| `orient3d` | `delaunay3d_uniform` | 0 | 0 | 0.0132 | - | 11.2 | +2.44 | +3.53 | +5.19 |
| `orient3d` | `delaunay3d_grid` | 25.7 | 25.7 | 25.7 | 0 | 44.7 | −3.19 | −2.00 | −0.31 |
| `orient3d` | `delaunay3d_jittered_grid` | 0 | 0.00420 | 1.79 | 100 | 11.1 | +2.42 | +3.49 | +4.10 |
| `orient3d` | `delaunay3d_rotated_grid` | 7.69 | 23.9 | 23.9 | 67.8 | 22.1 | +1.06 | −7.97 | −6.32 |
| `orient3d` | `delaunay3d_sphere` | 0 | 0.00102 | 0.186 | 100 | 11.1 | +2.42 | +3.53 | +4.98 |
| `orient3d` | `delaunay3d_clusters` | 0.102 | 7.53 | 67.9 | 98.6 | 11.3 | +2.34 | +0.89 | −12.8 |
| `incircle` | `uniform` | 0 | <0.001 | 0.00134 | 100 | 12.0 | +1.81 | +4.98 | +6.08 |
| `incircle` | `wide_exponents` | 15.5 | 95.6 | 99.7 | 83.8 | 146 | +1.91 | −16.3 | −14.9 |
| `incircle` | `mix_easy` | 1.84 | 2.03 | 2.04 | 9.50 | 14.4 | +1.70 | +4.64 | +5.69 |
| `incircle` | `mix_grid` | 7.01 | 7.01 | 7.01 | 0.00272 | 20.7 | +2.22 | +5.36 | +6.39 |
| `incircle` | `mix_surface` | 54.4 | 59.9 | 59.9 | 9.08 | 69.9 | +1.91 | +1.81 | +3.13 |
| `incircle` | `delaunay2d_uniform` | 0 | <0.001 | 0.373 | 100 | 12.0 | +1.72 | +4.92 | +5.67 |
| `incircle` | `delaunay2d_grid` | 22.3 | 22.3 | 22.3 | 0 | 38.5 | +3.52 | +6.70 | +7.82 |
| `incircle` | `delaunay2d_jittered_grid` | 0 | 0.0380 | 12.5 | 100 | 12.0 | +1.77 | +4.92 | +0.71 |
| `incircle` | `delaunay2d_rotated_grid` | 4.06 | 19.6 | 19.6 | 79.3 | 17.1 | +1.87 | −3.52 | −2.45 |
| `incircle` | `delaunay2d_circle` | 7.38 | 100 | 100 | 92.6 | 20.6 | +1.80 | −16.3 | −14.8 |
| `incircle` | `delaunay2d_clusters` | 0.0298 | 39.9 | 78.1 | 99.9 | 12.1 | +1.73 | −3.52 | −10.9 |
| `insphere` | `uniform` | 0 | 0.00210 | 0.0307 | 100 | 24.7 | +2.47 | +10.5 | +12.8 |
| `insphere` | `wide_exponents` | 6.53 | 98.8 | 99.973 | 93.4 | 121 | +1.50 | −23.9 | −21.6 |
| `insphere` | `mix_easy` | 2.02 | 2.03 | 2.06 | 0.432 | 29.6 | +1.91 | +9.90 | +12.1 |
| `insphere` | `mix_grid` | 6.99 | 6.99 | 7.02 | 0.0191 | 41.9 | +1.77 | +9.72 | +11.9 |
| `insphere` | `mix_surface` | 59.9 | 60.2 | 60.2 | 0.360 | 156 | −8.46 | −0.47 | +1.69 |
| `insphere` | `delaunay3d_uniform` | 0 | 0.00362 | 1.09 | 100 | 24.7 | +2.49 | +10.4 | +11.8 |
| `insphere` | `delaunay3d_grid` | 30.5 | 30.5 | 30.5 | 0 | 98.4 | +1.33 | +9.31 | +11.7 |
| `insphere` | `delaunay3d_jittered_grid` | 0 | 0.157 | 25.2 | 100 | 24.7 | +2.45 | +10.3 | −1.42 |
| `insphere` | `delaunay3d_rotated_grid` | 35.2 | 39.5 | 39.5 | 11.0 | 109 | +0.77 | +4.13 | +6.49 |
| `insphere` | `delaunay3d_sphere` | 91.3 | 100 | 100 | 8.73 | 190 | −34.2 | −33.6 | −32.2 |
| `insphere` | `delaunay3d_clusters` | 0.119 | 49.7 | 81.1 | 99.8 | 25.2 | +2.33 | −6.42 | −15.5 |
<!-- float-filter-pipelines-padded:end -->

**Three cells of this table are one of two values, and the higher one**
(issue #160; [benchmarking.md](benchmarking.md#the-other-timed-program)
has the measurement, of 9 December 2026, with the program of these files).
With the two clangs the pipelines of `orient3d` behind D
and C cost 2% to 5% more at one of the four places that the stack of a
process can have in a 64-byte line, and `float_filter_bench` neither
chooses that place nor records it. The file of this table is of a session
whose processes were all at that place. On `wide_exponents` the pipelines
behind D and C take 73.7 and 72.2 cycles per call there and 71.4 and 69.6
at the other three places: −21.5 and −20.0 in the table, about −19.2 and
−17.4 elsewhere. On `delaunay3d_clusters` the pipeline behind C takes 24.1
and 23.1: −12.8 in the table, about −11.7 elsewhere. In the table above it,
of the columns back to back, the two cells of `wide_exponents` (−23.8 and
−22.3) are of a session in which a part of the processes were at that
place, and are 0.4% and 0.6% above the value of the other places (75.6 and
73.9 cycles). Whether such a pipeline is faster or slower than the scalar
call does not change with it on any row.

All compilers, columns back to back:

<!-- float-filter-compilers:begin -->
| predicate | calls | cycles saved per call by D, then library: Apple clang 21 | GCC 16 | LLVM 22 | by the binary64 batch filter, then library: Apple clang 21 | GCC 16 | LLVM 22 |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | −0.05 | −0.17 | −0.07 | −0.50 | −0.39 | −0.48 |
| `orient2d` | `wide_exponents` | −15.0 | −11.3 | −14.7 | −0.48 | +0.28 | −0.38 |
| `orient2d` | `mix_easy` | −0.68 | −0.50 | −0.67 | −0.70 | −0.29 | −0.66 |
| `orient2d` | `mix_grid` | +0.37 | +1.23 | +0.32 | +0.02 | +1.08 | +0.01 |
| `orient2d` | `mix_surface` | −4.69 | −0.24 | −4.51 | +3.97 | +7.94 | +3.97 |
| `orient2d` | `delaunay2d_uniform` | −0.06 | −0.17 | −0.05 | −0.53 | −0.40 | −0.48 |
| `orient2d` | `delaunay2d_grid` | +0.41 | +1.35 | +0.42 | +0.03 | +1.22 | +0.02 |
| `orient2d` | `delaunay2d_jittered_grid` | −0.06 | −0.20 | −0.09 | −0.52 | −0.41 | −0.48 |
| `orient2d` | `delaunay2d_rotated_grid` | −3.91 | −3.21 | −3.97 | −0.68 | −0.27 | −0.63 |
| `orient2d` | `delaunay2d_circle` | −0.08 | −0.20 | −0.06 | −0.50 | −0.37 | −0.44 |
| `orient2d` | `delaunay2d_clusters` | −0.14 | −0.29 | −0.14 | −0.53 | −0.40 | −0.48 |
| `orient3d` | `uniform` | +2.49 | +1.88 | +2.45 | +1.36 | +1.35 | +1.29 |
| `orient3d` | `wide_exponents` | −23.8 | −18.7 | −23.6 | +0.17 | +1.76 | +0.08 |
| `orient3d` | `mix_easy` | +1.67 | +1.71 | +1.75 | +0.58 | +1.20 | +0.62 |
| `orient3d` | `mix_grid` | +0.73 | +1.45 | +1.08 | −0.29 | +1.08 | −0.08 |
| `orient3d` | `mix_surface` | −23.1 | −10.4 | −20.7 | −24.0 | −10.5 | −21.7 |
| `orient3d` | `delaunay3d_uniform` | +2.50 | +1.87 | +2.44 | +1.33 | +1.34 | +1.31 |
| `orient3d` | `delaunay3d_grid` | −6.07 | −0.27 | −4.74 | −7.25 | −0.52 | −5.85 |
| `orient3d` | `delaunay3d_jittered_grid` | +2.43 | +1.85 | +2.43 | +1.30 | +1.37 | +1.30 |
| `orient3d` | `delaunay3d_rotated_grid` | −11.2 | −8.84 | −10.7 | −1.06 | +0.88 | −0.59 |
| `orient3d` | `delaunay3d_sphere` | +2.46 | +1.82 | +2.42 | +1.24 | +1.31 | +1.17 |
| `orient3d` | `delaunay3d_clusters` | −0.25 | −0.30 | −0.32 | +1.23 | +1.30 | +1.16 |
| `incircle` | `uniform` | +4.76 | +4.66 | +4.74 | +1.69 | +1.97 | +1.69 |
| `incircle` | `wide_exponents` | −20.4 | −13.3 | −19.2 | +0.30 | +3.30 | +1.16 |
| `incircle` | `mix_easy` | +4.40 | +4.52 | +4.40 | +1.56 | +2.09 | +1.55 |
| `incircle` | `mix_grid` | +4.78 | +4.85 | +4.92 | +1.93 | +2.27 | +1.96 |
| `incircle` | `mix_surface` | −1.73 | −0.55 | −1.12 | −1.08 | +0.14 | −0.04 |
| `incircle` | `delaunay2d_uniform` | +4.76 | +4.65 | +4.75 | +1.67 | +1.97 | +1.64 |
| `incircle` | `delaunay2d_grid` | +4.85 | +5.24 | +5.05 | +2.45 | +2.62 | +2.40 |
| `incircle` | `delaunay2d_jittered_grid` | +4.70 | +4.63 | +4.64 | +1.69 | +1.96 | +1.66 |
| `incircle` | `delaunay2d_rotated_grid` | −4.33 | −3.29 | −4.55 | +1.73 | +2.11 | +1.65 |
| `incircle` | `delaunay2d_circle` | −18.6 | −11.2 | −17.7 | +1.47 | +2.00 | +1.59 |
| `incircle` | `delaunay2d_clusters` | −4.37 | −1.21 | −4.09 | +1.63 | +1.89 | +1.64 |
| `insphere` | `uniform` | +8.98 | +9.29 | +9.09 | +0.53 | +1.57 | +0.47 |
| `insphere` | `wide_exponents` | −37.3 | −35.2 | −37.3 | −1.44 | +0.78 | −1.02 |
| `insphere` | `mix_easy` | +8.08 | +9.01 | +8.30 | −0.39 | +1.29 | −0.28 |
| `insphere` | `mix_grid` | +7.23 | +9.17 | +7.59 | −1.14 | +1.44 | −0.91 |
| `insphere` | `mix_surface` | −14.1 | −8.40 | −11.0 | −21.1 | −16.1 | −18.3 |
| `insphere` | `delaunay3d_uniform` | +8.69 | +9.27 | +8.82 | +0.54 | +1.63 | +0.50 |
| `insphere` | `delaunay3d_grid` | +1.46 | +4.18 | +2.45 | −6.20 | −3.37 | −5.53 |
| `insphere` | `delaunay3d_jittered_grid` | +8.54 | +9.16 | +8.53 | +0.47 | +1.60 | +0.40 |
| `insphere` | `delaunay3d_rotated_grid` | −5.53 | −2.39 | −4.57 | −7.50 | −3.45 | −6.77 |
| `insphere` | `delaunay3d_sphere` | −54.6 | −53.7 | −52.6 | −53.1 | −51.9 | −50.0 |
| `insphere` | `delaunay3d_clusters` | −12.2 | −9.87 | −12.3 | +0.50 | +1.48 | +0.31 |

Whether a pipeline is faster than the scalar call, slower, or within 2% of it differs between the compilers on 9 of the 44 rows (`orient2d` on `uniform`, `orient2d` on `mix_surface`, `orient2d` on `delaunay2d_uniform`, `orient2d` on `delaunay2d_jittered_grid`, `orient2d` on `delaunay2d_circle`, `orient3d` on `delaunay3d_grid`, `incircle` on `mix_surface`, `insphere` on `delaunay3d_grid`, `insphere` on `delaunay3d_rotated_grid`) for variant D and on 13 of the 44 rows (`orient2d` on `wide_exponents`, `orient2d` on `mix_grid`, `orient2d` on `delaunay2d_grid`, `orient3d` on `wide_exponents`, `orient3d` on `mix_grid`, `orient3d` on `delaunay3d_grid`, `orient3d` on `delaunay3d_rotated_grid`, `incircle` on `wide_exponents`, `insphere` on `uniform`, `insphere` on `mix_easy`, `insphere` on `mix_grid`, `insphere` on `delaunay3d_jittered_grid`, `insphere` on `delaunay3d_clusters`) for the binary64 batch filter.
<!-- float-filter-compilers:end -->

## 11. The answer

**There is no break-even share.** The obvious accounting says: a call the
kernel certifies saves `L_A`, the library's scalar call on a call its first
filter decides; every other call costs what it costs in the scalar loop;
the kernel and the second pass come on top ("pass 2" in the table of
section 10: what the pass costs when it has nothing to hand on). A filter in
front would then pay exactly while

    p < 1 - (kernel + pass 2) / L_A,

whatever the calls are that it hands on.

<!-- float-filter-model:begin -->
**The share that this accounting gives is not a break-even point.** On the streams where variant D hands on at least 1% of the calls, the measured pipeline with D in front differs from the accounting by −12.7 to +45.9 cycles (columns back to back) and −20.7 to +37.2 cycles (columns 8,328 apart) per call that is handed on. "Model" in the table is the accounting, `kernel + pass 2 + (library alone) - (1 - p) L_A`, with the costs of section 10 for the same layout (first compiler):

| predicate | calls | filter in front | handed on, % | of them certified by the binary64 batch filter, % | columns back to back: measured | model | difference per handed-on call | columns 8,328 apart: measured | model | difference per handed-on call |
|---|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | `wide_exponents` | binary64 batch filter | 3.40 | 0 | 9.48 | 9.65 | −4.95 | 9.30 | 9.55 | −7.29 |
| `orient2d` | `wide_exponents` | D | 62.1 | 94.5 | 24.0 | 11.7 | +19.8 | 23.7 | 11.6 | +19.5 |
| `orient2d` | `mix_easy` | binary64 batch filter | 1.54 | 0 | 6.24 | 6.11 | +8.56 | 6.13 | 6.00 | +8.66 |
| `orient2d` | `mix_easy` | D | 2.01 | 23.1 | 6.23 | 5.68 | +27.2 | 6.10 | 5.55 | +27.5 |
| `orient2d` | `mix_grid` | binary64 batch filter | 7.03 | 0 | 8.55 | 9.37 | −11.7 | 8.35 | 9.24 | −12.7 |
| `orient2d` | `mix_grid` | D | 7.03 | 0 | 8.19 | 8.92 | −10.4 | 8.00 | 8.78 | −11.0 |
| `orient2d` | `mix_surface` | binary64 batch filter | 45.9 | 0 | 35.5 | 42.0 | −14.0 | 34.7 | 41.8 | −15.7 |
| `orient2d` | `mix_surface` | D | 60.0 | 23.4 | 44.2 | 42.1 | +3.45 | 42.9 | 42.0 | +1.55 |
| `orient2d` | `delaunay2d_grid` | binary64 batch filter | 11.0 | 0 | 9.79 | 10.8 | −9.14 | 9.52 | 10.7 | −10.7 |
| `orient2d` | `delaunay2d_grid` | D | 11.0 | 0 | 9.41 | 10.3 | −8.47 | 9.19 | 10.2 | −9.39 |
| `orient2d` | `delaunay2d_rotated_grid` | binary64 batch filter | 1.71 | 0 | 6.09 | 5.99 | +5.84 | 5.95 | 5.85 | +5.76 |
| `orient2d` | `delaunay2d_rotated_grid` | D | 11.0 | 84.5 | 9.33 | 5.94 | +30.7 | 9.02 | 5.79 | +29.3 |
| `orient3d` | `wide_exponents` | binary64 batch filter | 5.19 | 0 | 52.0 | 51.4 | +11.8 | 50.4 | 50.3 | +1.14 |
| `orient3d` | `wide_exponents` | D | 97.0 | 94.6 | 76.0 | 60.5 | +16.0 | 73.7 | 59.4 | +14.7 |
| `orient3d` | `mix_easy` | binary64 batch filter | 2.00 | 0 | 13.7 | 13.1 | +27.8 | 12.4 | 12.0 | +19.5 |
| `orient3d` | `mix_easy` | D | 2.02 | 0.549 | 12.6 | 12.0 | +28.9 | 11.4 | 10.9 | +24.3 |
| `orient3d` | `mix_grid` | binary64 batch filter | 6.94 | 0 | 21.8 | 20.9 | +12.7 | 19.9 | 19.8 | +2.27 |
| `orient3d` | `mix_grid` | D | 6.94 | 0 | 20.7 | 19.8 | +14.0 | 19.0 | 18.7 | +4.82 |
| `orient3d` | `mix_surface` | binary64 batch filter | 59.7 | 0 | 105 | 86.4 | +31.4 | 99.5 | 85.3 | +23.7 |
| `orient3d` | `mix_surface` | D | 60.0 | 0.498 | 104 | 85.3 | +31.6 | 98.8 | 84.3 | +24.2 |
| `orient3d` | `delaunay3d_grid` | binary64 batch filter | 25.7 | 0 | 52.2 | 46.4 | +22.3 | 47.9 | 45.1 | +10.9 |
| `orient3d` | `delaunay3d_grid` | D | 25.7 | 0 | 51.0 | 45.3 | +22.1 | 46.7 | 44.0 | +10.5 |
| `orient3d` | `delaunay3d_rotated_grid` | binary64 batch filter | 7.69 | 0 | 23.1 | 21.5 | +20.3 | 21.0 | 20.5 | +7.35 |
| `orient3d` | `delaunay3d_rotated_grid` | D | 23.9 | 67.8 | 33.1 | 22.2 | +45.9 | 30.1 | 21.2 | +37.2 |
| `orient3d` | `delaunay3d_clusters` | D | 7.53 | 98.6 | 11.6 | 9.71 | +25.1 | 10.4 | 8.59 | +24.6 |
| `incircle` | `wide_exponents` | binary64 batch filter | 15.5 | 0 | 145 | 145 | −3.04 | 144 | 146 | −12.7 |
| `incircle` | `wide_exponents` | D | 95.6 | 83.8 | 165 | 152 | +14.3 | 162 | 152 | +10.3 |
| `incircle` | `mix_easy` | binary64 batch filter | 1.84 | 0 | 12.8 | 12.9 | −4.66 | 12.7 | 12.8 | −5.86 |
| `incircle` | `mix_easy` | D | 2.03 | 9.50 | 9.97 | 9.88 | +4.32 | 9.75 | 9.63 | +6.24 |
| `incircle` | `mix_grid` | binary64 batch filter | 7.01 | 0 | 18.8 | 19.9 | −15.5 | 18.5 | 19.7 | −17.8 |
| `incircle` | `mix_grid` | D | 7.01 | 0.00272 | 15.9 | 16.8 | −12.7 | 15.4 | 16.6 | −17.1 |
| `incircle` | `mix_surface` | binary64 batch filter | 54.4 | 0 | 71.1 | 74.9 | −6.89 | 68.0 | 74.7 | −12.2 |
| `incircle` | `mix_surface` | D | 59.9 | 9.08 | 71.8 | 72.5 | −1.20 | 68.1 | 72.1 | −6.70 |
| `incircle` | `delaunay2d_grid` | binary64 batch filter | 22.3 | 0 | 36.1 | 39.5 | −15.4 | 35.0 | 39.4 | −19.7 |
| `incircle` | `delaunay2d_grid` | D | 22.3 | 0 | 33.7 | 36.5 | −12.5 | 31.8 | 36.2 | −19.6 |
| `incircle` | `delaunay2d_rotated_grid` | binary64 batch filter | 4.06 | 0 | 15.4 | 16.0 | −12.9 | 15.3 | 15.8 | −13.5 |
| `incircle` | `delaunay2d_rotated_grid` | D | 19.6 | 79.3 | 21.5 | 14.8 | +34.2 | 20.7 | 14.5 | +31.5 |
| `incircle` | `delaunay2d_circle` | binary64 batch filter | 7.38 | 0 | 19.1 | 19.8 | −9.00 | 18.8 | 19.7 | −11.9 |
| `incircle` | `delaunay2d_circle` | D | 100 | 92.6 | 39.2 | 27.8 | +11.4 | 36.9 | 27.7 | +9.27 |
| `incircle` | `delaunay2d_clusters` | D | 39.9 | 99.9 | 16.4 | 12.1 | +10.8 | 15.6 | 11.8 | +9.35 |
| `insphere` | `wide_exponents` | binary64 batch filter | 6.53 | 0 | 123 | 122 | +5.50 | 120 | 120 | −9.82 |
| `insphere` | `wide_exponents` | D | 98.8 | 93.4 | 159 | 137 | +22.3 | 145 | 135 | +10.2 |
| `insphere` | `mix_easy` | binary64 batch filter | 2.02 | 0 | 30.0 | 29.6 | +20.7 | 27.7 | 27.7 | +3.12 |
| `insphere` | `mix_easy` | D | 2.03 | 0.432 | 21.5 | 21.1 | +20.3 | 19.7 | 19.6 | +5.80 |
| `insphere` | `mix_grid` | binary64 batch filter | 6.99 | 0 | 43.1 | 43.1 | −0.74 | 40.1 | 41.2 | −14.7 |
| `insphere` | `mix_grid` | D | 6.99 | 0.0191 | 34.7 | 34.7 | +0.59 | 32.2 | 33.1 | −13.2 |
| `insphere` | `mix_surface` | binary64 batch filter | 59.9 | 0 | 178 | 171 | +11.4 | 165 | 169 | −6.44 |
| `insphere` | `mix_surface` | D | 60.2 | 0.360 | 171 | 163 | +13.7 | 157 | 161 | −6.40 |
| `insphere` | `delaunay3d_grid` | binary64 batch filter | 30.5 | 0 | 105 | 105 | −2.56 | 97.1 | 103 | −20.9 |
| `insphere` | `delaunay3d_grid` | D | 30.5 | 0 | 96.9 | 96.8 | +0.09 | 89.1 | 95.4 | −20.7 |
| `insphere` | `delaunay3d_rotated_grid` | binary64 batch filter | 35.2 | 0 | 117 | 117 | −1.83 | 108 | 115 | −19.8 |
| `insphere` | `delaunay3d_rotated_grid` | D | 39.5 | 11.0 | 115 | 110 | +12.1 | 105 | 108 | −8.49 |
| `insphere` | `delaunay3d_sphere` | binary64 batch filter | 91.3 | 0 | 243 | 212 | +34.1 | 224 | 210 | +15.5 |
| `insphere` | `delaunay3d_sphere` | D | 100 | 8.73 | 245 | 206 | +38.9 | 224 | 204 | +19.5 |
| `insphere` | `delaunay3d_clusters` | D | 49.7 | 99.8 | 37.5 | 28.6 | +18.0 | 31.6 | 27.0 | +9.39 |

On the 11 rows for variant D on which the binary64 batch filter certifies more than half of the calls that D hands on (the streams of the band between the two precisions: `orient2d` on `wide_exponents` and `delaunay2d_rotated_grid`, `orient3d` on `wide_exponents`, `delaunay3d_rotated_grid` and `delaunay3d_clusters`, `incircle` on `wide_exponents`, `delaunay2d_rotated_grid`, `delaunay2d_circle` and `delaunay2d_clusters`, `insphere` on `wide_exponents` and `delaunay3d_clusters`), the pipeline is above the accounting in both layouts, by 9.27 to 45.9 cycles per handed-on call. On the other 18 rows for variant D the difference has either sign: −20.7 to +38.9 cycles.

It is not more work that costs the cycles. On `delaunay2d_rotated_grid`, `incircle` with variant D in front retires 86 instructions per call in 21.5 cycles (4.0 per cycle); the scalar loop retires 121 in 17.2 (7.1 per cycle).
<!-- float-filter-model:end -->

The accounting fails in its second assumption: a call that is handed on
does not cost in the second pass what it costs in the scalar loop. The pass
reads the coordinates of the call from as many places as the predicate has
columns, and whether it hands a call on is a branch that goes one way for
some calls and the other way for others; the scalar loop has neither. Where
the calls handed on are mostly ones the binary64 filter certifies, that
comes on top of a call that was cheap; where they are mostly calls that
fail both filters, on top of one that was expensive anyway. The sentences
under the table above say which rows are of which kind and how far the
pipeline is from the accounting on them. None of this can be read off `p`.
The lost cycles were not attributed to their causes (the counters used here
count cycles and instructions, nothing else); that the column layout
changes them shows that reading the columns is one.

So where a filter in front pays is a statement about streams. A pipeline
counts as faster or slower than the scalar call if it differs from it by
2% or more:

<!-- float-filter-where:begin -->
| predicate | filter in front | columns of a chunk | timed streams | faster on | largest `p` among them | slower on | smallest `p` among them | within 2% on |
|---|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | binary64 batch filter | back to back | 11 | 1 | 45.9 | 8 | 0 | 2 |
| `orient2d` | binary64 batch filter | 8,328 apart | 11 | 3 | 45.9 | 8 | 0 | 0 |
| `orient2d` | D | back to back | 11 | 2 | 11.0 | 5 | 0.529 | 4 |
| `orient2d` | D | 8,328 apart | 11 | 2 | 11.0 | 4 | 2.01 | 5 |
| `orient2d` | C | back to back | 11 | 5 | 11.0 | 5 | 11.0 | 1 |
| `orient2d` | C | 8,328 apart | 11 | 6 | 11.0 | 5 | 11.0 | 0 |
| `orient3d` | binary64 batch filter | back to back | 11 | 6 | 2.00 | 3 | 7.69 | 2 |
| `orient3d` | binary64 batch filter | 8,328 apart | 11 | 9 | 7.69 | 2 | 25.7 | 0 |
| `orient3d` | D | back to back | 11 | 6 | 6.94 | 5 | 7.53 | 0 |
| `orient3d` | D | 8,328 apart | 11 | 7 | 7.53 | 4 | 23.9 | 0 |
| `orient3d` | C | back to back | 11 | 6 | 6.94 | 5 | 23.9 | 0 |
| `orient3d` | C | 8,328 apart | 11 | 6 | 6.94 | 4 | 23.9 | 1 |
| `incircle` | binary64 batch filter | back to back | 11 | 9 | 22.3 | 0 | - | 2 |
| `incircle` | binary64 batch filter | 8,328 apart | 11 | 10 | 54.4 | 0 | - | 1 |
| `incircle` | D | back to back | 11 | 6 | 22.3 | 5 | 19.6 | 0 |
| `incircle` | D | 8,328 apart | 11 | 7 | 59.9 | 4 | 19.6 | 0 |
| `incircle` | C | back to back | 11 | 6 | 22.3 | 4 | 19.6 | 1 |
| `incircle` | C | 8,328 apart | 11 | 7 | 59.9 | 4 | 19.6 | 0 |
| `insphere` | binary64 batch filter | back to back | 11 | 2 | 0 | 5 | 6.99 | 4 |
| `insphere` | binary64 batch filter | 8,328 apart | 11 | 6 | 6.99 | 2 | 59.9 | 3 |
| `insphere` | D | back to back | 11 | 5 | 6.99 | 5 | 39.5 | 1 |
| `insphere` | D | 8,328 apart | 11 | 7 | 39.5 | 3 | 49.7 | 1 |
| `insphere` | C | back to back | 11 | 5 | 30.5 | 6 | 25.2 | 0 |
| `insphere` | C | 8,328 apart | 11 | 6 | 39.5 | 4 | 25.2 | 1 |

`p` is the share of the timed calls that the filter of the row does not certify; where the largest `p` of the streams on which a filter in front is faster is above the smallest `p` of those on which it is slower, no share separates the two. Over the 44 timed streams (a predicate on a workload) variant D hands on 0% to 100% of the calls; on 15 of them it is between 5% and 50%.
<!-- float-filter-where:end -->

**Where binary64 is very slow or missing.** There the cost ratio is large
or infinite and only `p` matters: the tables of
[section 9](#9-the-census) are the answer, column "C" (and the columns of
the last table for what a tighter bound could reach). That holds for a
device whose binary32 arithmetic is the one [section 2](#2-arithmetic)
assumes: every operation rounded correctly to nearest, no product and sum
contracted into one fused operation, gradual underflow, infinities on
overflow. Here the build sees to that (the project's strict floating-point
flags, and a header that refuses fast-math and extended precision). Whether
a given device or shading language promises all of it was not checked, and
where one does not, the bounds of [section 5](#5-the-bound) are not derived
for it and column C says nothing. Behind such a filter there has to be
something that decides the remaining share exactly without binary64
arithmetic. The library has it in principle: its exact stage
(`src/integer_stage.h`) uses 64-bit integer arithmetic only. But that stage
reads binary64 coordinates. For the narrowed coordinates to be enough, the
narrowing has to be exact, which it is exactly when the point set was
binary32 to begin with and the origin is zero; otherwise the device needs
the original coordinates as bit patterns (integers), not as numbers. None of
that exists in this repository, and no device without binary64 was
measured.

**Recommendation.**

1. *Not for the one-call interface.* This was not measured, and the
   reasoning is short: one scalar binary32 operation costs what one scalar
   binary64 operation costs, and the conversions come on top. A narrower
   filter can only pay where a register holds twice as many lanes, in a
   batch.
2. *A batch entry point comes first (issue 39), and its second pass is the
   part that needs designing.*

   <!-- float-filter-recommendation-2:begin -->
   Measured, first compiler. A speed is the cost of the scalar call alone over that of the pipeline, so below 1x the filter in front is slower; in a pair of speeds the first is for the columns back to back, the second, after the semicolon, for the columns 8,328 apart. On the streams on which the binary64 batch filter hands on less than 1% of the calls (5, 5, 4, 4 of the 11 timed streams of `orient2d` / `orient3d` / `incircle` / `insphere`), that filter in front is faster than the scalar call on every one for `orient3d` (1.12x to 1.14x; 1.26x to 1.29x) and `incircle` (1.16x; 1.17x to 1.18x); for `insphere` (1.02x; 1.10x to 1.11x) it is faster on every one but `delaunay3d_jittered_grid` with the columns back to back (1.020x) and `delaunay3d_clusters` with the columns back to back (1.020x), where it is within 2% of the scalar call; and it is slower on every one for `orient2d` (0.89x to 0.90x; 0.91x to 0.92x), whose scalar call costs 4.29 cycles where its first filter decides: less than the batch filter and a second pass that hands nothing on (3.62 + 1.17). Where more calls are handed on, the second pass of this experiment can cost more than the scalar loop would have. The binary64 batch filter in front is slower than the scalar call in both layouts on 12 of the 44 timed streams: 8 of the 11 of `orient2d`; `orient3d` on `mix_surface` (0.77x; 0.82x) and `delaunay3d_grid` (0.86x; 0.93x); none of `incircle`; `insphere` on `mix_surface` (0.88x; 0.95x) and `delaunay3d_sphere` (0.78x; 0.85x). Variant D in front is slower in both layouts on 10 of the 11 streams of the band (named above, under the table of the accounting): 0.37x to 0.88x; 0.38x to 0.90x. Not on `orient3d` on `delaunay3d_clusters`, where D hands on 7.53% of the calls (0.98x with the columns back to back, 1.09x with the columns 8,328 apart).
   <!-- float-filter-recommendation-2:end -->

   The second pass of this experiment reads each handed-on call out of its
   columns and gives it to the library's scalar entry, which evaluates the
   first filter once more. The library has no entry behind its first
   filter; a batch interface would need one, and a second pass built for
   batches (the failures compacted first, the binary64 filter run on them
   as a batch, the exact stage entered directly).

3. *Binary32 as a caller-chosen width of that batch: for `incircle` and
   `insphere`, for point sets in general position, and not for `orient2d`
   and `orient3d`.*

   <!-- float-filter-recommendation-3:begin -->
   Measured, first compiler; a speed is one cost over another, so below 1x the filter in front is slower.

   | predicate | timed streams on which D hands on less than 1% of the calls, of 11 | columns of a chunk | D in front, speed against the scalar call | binary64 batch filter in front, against the scalar call | D in front against the binary64 batch filter in front |
   |---|--:|---|--:|--:|--:|
   | `orient2d` | 5 | back to back | 0.97x to 0.99x | 0.89x to 0.90x | 1.09x to 1.11x |
   | `orient2d` | 5 | 8,328 apart | 0.99x to 1.01x | 0.91x to 0.92x | 1.08x to 1.11x |
   | `orient3d` | 4 | back to back | 1.28x to 1.29x | 1.12x to 1.14x | 1.13x to 1.14x |
   | `orient3d` | 4 | 8,328 apart | 1.46x to 1.47x | 1.28x to 1.29x | 1.14x to 1.15x |
   | `incircle` | 3 | back to back | 1.64x to 1.66x | 1.16x | 1.41x to 1.43x |
   | `incircle` | 3 | 8,328 apart | 1.69x to 1.70x | 1.17x to 1.18x | 1.44x to 1.45x |
   | `insphere` | 3 | back to back | 1.53x to 1.57x | 1.02x | 1.50x to 1.54x |
   | `insphere` | 3 | 8,328 apart | 1.72x to 1.74x | 1.11x | 1.55x to 1.57x |

   On these streams D in front is the fastest pipeline measured here that needs no narrowed copy of the point set for `orient3d`, `incircle` and `insphere`, and for `orient2d` it is not faster than the scalar call on any of them. For `incircle` and `insphere` D saves 2.8 to 18.0 times the cycles per call that the binary64 batch filter in front saves (2.7 to 4.3 with the columns 8,328 apart); for `orient3d` the step from the binary64 batch filter to D is smaller than for either. Variant C in front is faster still on those of these streams on which it too hands on less than 1% of the calls (`incircle` on `uniform` and `delaunay2d_uniform`, `insphere` on `uniform`), and needs such a copy. On the streams of the band, D in front with the second pass of this experiment is slower than the scalar call in both layouts on every one of `incircle` and `insphere` (speeds with the columns back to back; with the columns 8,328 apart): `incircle` on `wide_exponents`, `delaunay2d_rotated_grid`, `delaunay2d_circle` and `delaunay2d_clusters` (0.52x to 0.88x; 0.56x to 0.90x), `insphere` on `wide_exponents` and `delaunay3d_clusters` (0.67x to 0.76x; 0.80x to 0.84x).
   <!-- float-filter-recommendation-3:end -->

   The width has to be the caller's choice, with binary64 as the default,
   because of the last sentence above, and a caller seldom knows `p`
   beforehand. An entry point could count the verdicts of its first batches
   and go back to binary64 by itself; that was not built.

4. *Variant C on a CPU: no.* It is the cheapest kernel, but it adds a
   precondition (a narrowed copy of the point set, its origin and radius
   kept in step with it), and its `p` depends on the extent of the whole
   set. Its place is a device without binary64.

So: on this CPU a batch entry point with a caller-chosen filter width is
worth building for `incircle` and `insphere` on point sets in general
position, as an option of a batch entry point that does not exist yet, and
not on its own; and the second pass timed here is not the one to build it
with. Whether that entry point is built is a question about who would call
it, which this experiment does not answer: the triangulator of this
repository asks one question at a time and waits for the answer, so its
streams say which calls occur, not how a batch would be formed.

**The next experiments**, in this order:

1. a second pass built for batches, as in point 2 above: what a handed-on
   call costs decides where a filter in front pays, more than the cost of
   the filter does, and the simplest pass was the only one measured;
2. the same kernels on x86-64 with AVX2 and AVX-512 (the hosted runners of
   the benchmark workflow), where the binary64 filter has four and eight
   lanes and the ratio between the widths need not be what it is with NEON;
3. a consumer that has batches, which also settles the column layout;
4. only if a device without binary64 becomes a target: the exact first-order
   conversion term for variant C, and an integer stage that reads narrowed
   coordinates.

## 12. What was not measured, and other limits

- **One CPU.** An Apple M4 (arm64, NEON, 128-bit vectors). No x86-64, no
  GPU, no device without binary64. Hosted CI runners build and test the
  code: the NEON kernels on the Linux arm64 and the macOS legs, the scalar
  fallback on x86 and with MSVC. Nothing was timed there.
- **Throughput only.** The kernels are timed as a batch API would run them.
  No latency measurement: a caller that needs each answer before the next
  question cannot use a batch.
- **Pipelines were timed on the streams of section 10 and on no others, and
  nothing stands in for the rest.** The share of calls that variant D hands
  on in a timed stream is given under the table of section 11. The point
  sets that were rounded to binary32 and the translated ones were counted
  (section 9), not timed, and this page gives no cost for them: the
  accounting that could be used to compute one is off by more than the
  effects it would predict.
- **Two column layouts, both chosen here.** The costs of the kernels of
  `orient3d` and `insphere`, and with them every comparison with the scalar
  call, depend on where the columns of a batch lie (section 10). Which of
  the two layouts a caller has, or another one, depends on how the caller
  allocates. Calls stored one after the other, batches whose length is not
  a power of two, and batches small enough to stay in the first-level cache
  between the two passes were not timed.
- **The timed Delaunay streams are shorter than those of the census**: the
  point sets are cut down (section 10), and a filter's `p` on them is not
  exactly the census's.
- **The guards are part of the kernels.** The binary64 kernel carries its
  input-domain guard, the binary32 kernels their `B`, `W` and `tau`: an
  absolute value and a maximum per difference in each, a larger share of the
  binary64 kernel's operations than of the binary32 kernels'. Cheaper sound
  forms exist for the lifted predicates
  (the lifted coordinates bound the differences, as the library's own guard
  uses); they would speed up both widths and were not tried.
- **The second pass is the simplest one.** One scalar library call per
  uncertified call, its coordinates gathered from the columns. What it
  costs per handed-on call is measured (section 11); why, was not taken
  apart.
- **Variant C's bound is loose** in its conversion term
  ([section 5](#5-the-bound)); the census brackets what a tighter bound
  could gain, and no tighter bound was derived.
- **The Delaunay streams** are those of one incremental triangulator and of
  synthetic point sets ([benchmarking.md](benchmarking.md#limits)).
- **A busy machine.** The timing files record the load average during their
  runs.
- **Where the stack of a process lies is in two pipelines of `orient3d`
  with the clangs, and the program neither chooses the place nor records
  it** (issue #160). The benchmark harness makes every timed call with its
  stack pointer at one offset in its page
  ([benchmarking.md](benchmarking.md#the-stack-of-the-timed-calls)).
  `float_filter_bench` has that for the scalar call, whose loop is the
  harness's, and not for its batch kernels and the second pass of a
  pipeline, which gathers the coordinates of a handed-on call into an array
  on its own stack. Where that stack lies follows the length of the
  program's path, of its arguments and of its environment. At one of the
  four places that it can have in a 64-byte line, the pipelines of
  `orient3d` behind D and C cost 2% to 5% more, in every process at that
  place. That was measured on a stream of which nearly all calls are
  handed on (Apple clang 21 and LLVM 22, both layouts) and on one of
  which two thirds are (Apple clang 21, the second layout). GCC 16 does
  not have it on the first of the two, and the other three predicates do
  not (Apple clang 21, both layouts). Three cells of the second table of
  pipelines in [section 10](#10-timing) are of a session at that place,
  and two of the first lie half a percent above the value of the other
  places: the paragraph under the second table names them, and
  [benchmarking.md](benchmarking.md#the-other-timed-program) has the
  measurement (9 December 2026, 64 processes per scan, each saying where
  its stack lay). The row of that pipeline in the first table of section
  11 is made of the same cells. Whether a pipeline is faster or slower
  than the scalar call does not change with it on any row. Not measured:
  the other rows process by process (a second session of the committed
  command, at other places, differs from the committed file by less than
  1% on every other row of `orient3d`), and what the processor does
  there.
- **Single narrowing rows of the files of 7 December 2026 contained work
  of the system, and the committed files do not.** Those files were of the
  program that took the arrays of a chunk as `std::vector`s, written once
  and not wired. The narrowing writes an array that nothing else touches,
  once in eight chunks, and macOS took the "referenced" state from pages
  of it in between: the next write to such a page costs about 3,300
  instructions of the kernel, which the counters count with the process
  (issue #141; [benchmarking.md](benchmarking.md#the-other-timed-program)).
  In those files 11 of the 184 narrowing rows retired 0.05% to 0.21% more
  instructions per coordinate than the kernel executes and read up to 2.6%
  more cycles than the median narrowing row of their predicate. The
  program takes those arrays as the benchmark harness takes its buffers
  since, wired and written, and the committed files were measured with it
  (8 December 2026): two of their 184 narrowing rows retire 0.05% and
  0.06% more instructions than the others
  ([benchmarking.md](benchmarking.md#what-is-not-fixed)), and the tables
  of this page are of those files.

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

# The filters against the exact determinant, and what the negative controls
# catch, as a file: the one the registered tests compare themselves with
# (--expect), so it is the same from every compiler and platform.
$B/tests/test_float_filter quick --json bench/results/float-filter-soundness.json

# Timing, on a quiet machine: 16 fresh processes per file, about a minute and
# a half each. The second layout: every stream for the first compiler,
# `--workload uniform` for the others.
W=uniform,wide_exponents,mix_easy,mix_grid,mix_surface
for d in 2d_uniform 2d_grid 2d_jittered_grid 2d_rotated_grid 2d_circle 2d_clusters \
         3d_uniform 3d_grid 3d_jittered_grid 3d_rotated_grid 3d_sphere 3d_clusters; do
  W=$W,delaunay$d
done
tools/float_filter_bench.py --build-dir $B --runs 16 --workload $W \
  --out bench/results/float-filter-batch-$T.json
tools/float_filter_bench.py --build-dir $B --runs 16 --workload $W --column-stride 8328 \
  --out bench/results/float-filter-batch-$T-stride-8328.json

tools/float_filter_table.py
```
