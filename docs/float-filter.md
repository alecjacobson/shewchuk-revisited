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
by `tools/float_filter_table.py` from committed files; the test
`bench.float_filter_table` fails if the page and the files disagree. Words used throughout: a filter *certifies* a call if it
returns the sign of the determinant with a guarantee, and says *cannot tell*
otherwise; `p` is the share of calls a filter cannot certify; a *lane* is
one element of a vector register (a 128-bit register holds two binary64 or
four binary32 lanes).

## The answer in short

<!-- float-filter-summary:begin -->
Measured on one CPU, an Apple M4 with NEON (Apple clang 21; 2 more compilers in [section 10](#10-timing)). `p` is the share of calls a filter cannot certify.

- **What a call costs in a batch**, filter only, CPU cycles, `orient2d` / `orient3d` / `incircle` / `insphere`: the binary64 filter two lanes at a time 3.65 / 8.74 / 9.15 / 23.0; variant D (differences narrowed) four lanes at a time, the narrowing included, 3.20 / 7.61 / 6.14 / 14.6; variant C (coordinates narrowed once) 2.40 / 5.70 / 4.87 / 11.7. The library's scalar call on calls its first filter decides: 4.23 / 11.2 / 12.0 / 31.9. So variant D is 1.14x to 1.57x cheaper than the binary64 batch filter and variant C 1.52x to 1.97x; narrowing a point set for variant C costs 0.51 cycles per coordinate, once.
- **Break-even.** In front of the library's scalar call (the calls the filter cannot certify are handed on one by one), a filter pays while its `p` is below, `orient2d` / `orient3d` / `incircle` / `insphere`: binary64 batch filter never / 12% / 14% / 24%; D never / 22% / 39% / 50%; C 15% / 39% / 50% / 60%.
- **`p` in general position is tiny for D.** On the Delaunay streams of the uniform and the jittered point sets variant D fails on at most 0.158% of the calls of a stream (binary64 filter: 0%), variant C, whose error grows with the extent of the whole point set, on up to 26.0%.
- **`p` is everything in the band between the two precisions.** `incircle` on points of a circle: binary64 filter 8.44%, D 100%. `insphere` on points of a sphere that were rounded to binary32 first: binary64 filter 0%, D 96.4%. On clusters down to a diameter of 2^-42 the determinants of `insphere` leave the exponent range of binary32: D 48.7%.
- **Variant C needs its origin.** `insphere` on uniform points, the set translated by 2^5 and by 2^10 times its extent: re-centred 1.19% and 1.19%, not re-centred 41.4% and 99.4%.
- **Measured end to end** (the filter, then the library's scalar call for what it could not certify), cycles per call on the calls of the triangulation of uniform points: `incircle` 12.0 for the scalar call alone, 7.36 with variant D in front (1.63x), 10.4 with the binary64 batch filter in front (1.16x); `insphere` 32.0 for the scalar call alone, 16.0 with variant D in front (2.01x), 24.0 with the binary64 batch filter in front (1.33x); `orient3d` 11.3 for the scalar call alone, 8.81 with variant D in front (1.28x), 9.81 with the binary64 batch filter in front (1.15x); `orient2d` 4.24 for the scalar call alone, 4.40 with variant D in front (0.96x), 4.83 with the binary64 batch filter in front (0.88x).
- **Where a filter in front loses**, by the model of [section 10](#10-timing), cycles per call saved against the scalar call by D then the library (by the binary64 batch filter then the library): `incircle` on the circle −7.31 (+0.65); `insphere` on the sphere rounded to binary32 −14.7 (+7.73); `insphere` on the integer grid, where 30.4% of the calls are exact ties and fail every filter, +6.42 (−1.96).
- **Not measured:** x86-64, any GPU, any device without binary64.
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
| predicate | variant | corpus | corpus as floats | exponent sweep | one exponent per axis | one exponent per coordinate | Delaunay streams | evaluations | of them certified |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | D | 0.666 | 0.667 | 0.497 | 0.623 | 0.699 | 0.909 | 556,708 | 278,669 |
| `orient2d` | C centre | 0.431 | 0.280 | 0.221 | 0.208 | 0.299 | 0.284 | 556,708 | 222,857 |
| `orient2d` | C zero | 0.282 | 0.227 | 0.202 | 0.144 | 0.243 | - | 344,575 | 35,370 |
| `orient2d` | C far | 0.375 | 0.371 | 0.193 | 0.216 | 0.301 | 0.474 | 556,708 | 173,477 |
| `orient3d` | D | 0.522 | 0.527 | 0.236 | 0.440 | 0.489 | 0.619 | 408,937 | 120,624 |
| `orient3d` | C centre | 0.312 | 0.139 | 0.068 | 0.006 | 0.107 | 0.104 | 408,937 | 95,420 |
| `orient3d` | C zero | 0.202 | 0.107 | 0.075 | 0.004 | 0.057 | - | 330,629 | 29,463 |
| `orient3d` | C far | 0.139 | 0.183 | 0.092 | 0.015 | 0.129 | 0.243 | 408,937 | 78,951 |
| `incircle` | D | 0.438 | 0.384 | 0.239 | 0.346 | 0.381 | 0.408 | 518,679 | 187,987 |
| `incircle` | C centre | 0.128 | 0.107 | 0.042 | 0.044 | 0.034 | 0.071 | 518,679 | 151,958 |
| `incircle` | C zero | 0.070 | 0.053 | 0.027 | 0.030 | 0.031 | - | 346,069 | 23,196 |
| `incircle` | C far | 0.090 | 0.089 | 0.017 | 0.020 | 0.066 | 0.103 | 518,679 | 77,159 |
| `insphere` | D | 0.292 | 0.207 | 0.211 | 0.160 | 0.244 | 0.321 | 446,078 | 115,866 |
| `insphere` | C centre | 0.034 | 0.027 | 0.010 | 0.001 | 0.003 | 0.020 | 446,078 | 93,773 |
| `insphere` | C zero | 0.034 | 0.026 | 0.009 | 0.001 | 0.007 | - | 331,620 | 24,026 |
| `insphere` | C far | 0.021 | 0.019 | 0.003 | 0.001 | 0.003 | 0.055 | 446,078 | 30,619 |

In all: 7,144,099 evaluations of a binary32 filter in the quick tier, 1,739,415 of them certified, no certified sign wrong and no finite estimate further from the determinant than its error bound. The binary64 batch rule returned the library's estimate and error bound, bit for bit, on all 920,000 corpus cases, certified 315,518 of them (the library's first test decides 328,394: it also certifies zeros of `orient2d`), and on the 251,806 cases of the slice rescaled over the exponent range of binary64 it certified 16,710, none with a wrong sign.
<!-- float-filter-soundness:end -->

Read the table as the limit of what these inputs can say about a constant.
A constant that is too small by less than the headroom passes, as it passes
every sign test. The first term of the bound is exercised closely (variant D
of `orient2d` needs most of its bound: on calls whose two products do not
cancel the bound is nearly attained by construction), less so for the
predicates of higher degree. The conversion term of variant C is hardly
exercised at all: for `insphere` no evaluation needs more than a few percent
of its bound, so these inputs could not tell the `K` of the table from one
many times smaller. That each constant is large enough for every input rests
on the derivation.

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
**Apple clang 21**, CPU cycles per call (kernels: neon):

| predicate | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | narrowing, per coordinate |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | 4.23 | 3.65 | 3.20 | 2.40 | 1.14x | 1.52x | 1.18 | 0.52 |
| `orient3d` | 11.2 | 8.74 | 7.61 | 5.70 | 1.15x | 1.53x | 1.15 | 0.51 |
| `incircle` | 12.0 | 9.15 | 6.14 | 4.87 | 1.49x | 1.88x | 1.18 | 0.52 |
| `insphere` | 31.9 | 23.0 | 14.6 | 11.7 | 1.57x | 1.97x | 1.19 | 0.51 |

**GCC 16**, CPU cycles per call (kernels: neon):

| predicate | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | narrowing, per coordinate |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | 4.32 | 3.29 | 3.08 | 2.26 | 1.07x | 1.46x | 1.42 | 0.52 |
| `orient3d` | 11.2 | 8.40 | 7.86 | 5.62 | 1.07x | 1.49x | 1.37 | 0.51 |
| `incircle` | 12.3 | 8.75 | 6.13 | 4.77 | 1.43x | 1.83x | 1.40 | 0.52 |
| `insphere` | 33.0 | 22.0 | 14.3 | 11.2 | 1.54x | 1.96x | 1.37 | 0.51 |

**LLVM 22**, CPU cycles per call (kernels: neon):

| predicate | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | narrowing, per coordinate |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `orient2d` | 4.23 | 3.59 | 3.17 | 2.39 | 1.13x | 1.50x | 1.18 | 0.52 |
| `orient3d` | 11.2 | 8.69 | 7.59 | 5.62 | 1.14x | 1.55x | 1.15 | 0.51 |
| `incircle` | 12.1 | 9.14 | 6.13 | 4.87 | 1.49x | 1.88x | 1.15 | 0.52 |
| `insphere` | 32.4 | 23.0 | 14.4 | 11.7 | 1.59x | 1.97x | 1.14 | 0.51 |

Medians of 10 fresh processes per compiler. A batch kernel has no branch that depends on its input: its cost on the three workloads it was timed on differs by at most 6.5%, and the table shows the median of the three. The largest run-to-run variation of a row of the files is 5.7%; the load average during the measurements was 14 to 14.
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
every other call costs what it costs today. It leaves out what the second
pass loses when a call it has to hand on arrives unpredicted (a mispredicted
branch, and the coordinates gathered from the columns): the measured numbers
are above the model where a percent or two of the calls are handed on.

<!-- float-filter-pipelines:begin -->
**Apple clang 21**, CPU cycles per call, measured (model):

| predicate | calls | library alone | binary64 filter, then library | D, then library | C, then library |
|---|---|--:|--:|--:|--:|
| `orient2d` | `uniform` | 4.23 | 4.83 (4.83) | 4.40 (4.38) | 3.57 (3.58) |
| `orient2d` | `mix_easy` | 5.47 | 6.25 (6.14) | 6.28 (5.70) | 5.53 (4.91) |
| `orient2d` | `delaunay2d_uniform` | 4.24 | 4.83 (4.84) | 4.40 (4.38) | 3.60 (3.59) |
| `orient3d` | `uniform` | 11.2 | 9.92 (9.89) | 8.86 (8.76) | 6.88 (6.84) |
| `orient3d` | `mix_easy` | 14.4 | 13.8 (13.2) | 12.7 (12.1) | 10.8 (10.2) |
| `orient3d` | `delaunay3d_uniform` | 11.3 | 9.81 (9.90) | 8.81 (8.77) | 6.93 (6.86) |
| `incircle` | `uniform` | 12.0 | 10.3 (10.3) | 7.32 (7.31) | 6.04 (6.05) |
| `incircle` | `mix_easy` | 14.3 | 12.8 (12.8) | 10.1 (9.85) | 8.88 (8.58) |
| `incircle` | `delaunay2d_uniform` | 12.0 | 10.4 (10.3) | 7.36 (7.33) | 6.46 (6.15) |
| `insphere` | `uniform` | 31.9 | 24.2 (24.2) | 15.8 (15.8) | 13.0 (12.9) |
| `insphere` | `mix_easy` | 37.5 | 30.3 (30.4) | 21.9 (22.1) | 19.1 (19.1) |
| `insphere` | `delaunay3d_uniform` | 32.0 | 24.0 (24.3) | 16.0 (15.9) | 14.5 (13.4) |

**GCC 16**, CPU cycles per call, measured (model):

| predicate | calls | library alone | binary64 filter, then library | D, then library | C, then library |
|---|---|--:|--:|--:|--:|
| `orient2d` | `uniform` | 4.32 | 4.70 (4.70) | 4.48 (4.50) | 3.65 (3.67) |
| `orient2d` | `mix_easy` | 5.54 | 5.90 (6.00) | 6.19 (5.81) | 5.37 (4.99) |
| `orient2d` | `delaunay2d_uniform` | 4.32 | 4.69 (4.70) | 4.50 (4.50) | 3.67 (3.67) |
| `orient3d` | `uniform` | 11.2 | 9.75 (9.77) | 9.28 (9.23) | 7.10 (6.99) |
| `orient3d` | `mix_easy` | 14.8 | 13.7 (13.6) | 13.2 (13.1) | 11.0 (10.9) |
| `orient3d` | `delaunay3d_uniform` | 11.3 | 9.81 (9.84) | 9.27 (9.30) | 7.16 (7.06) |
| `incircle` | `uniform` | 12.3 | 10.2 (10.1) | 7.58 (7.53) | 6.18 (6.17) |
| `incircle` | `mix_easy` | 15.3 | 12.9 (13.4) | 10.7 (10.9) | 9.30 (9.49) |
| `incircle` | `delaunay2d_uniform` | 12.2 | 10.1 (10.1) | 7.47 (7.52) | 6.49 (6.25) |
| `insphere` | `uniform` | 33.0 | 23.4 (23.4) | 15.8 (15.7) | 12.7 (12.6) |
| `insphere` | `mix_easy` | 39.1 | 29.7 (30.1) | 22.0 (22.4) | 19.0 (19.3) |
| `insphere` | `delaunay3d_uniform` | 33.1 | 23.4 (23.4) | 16.0 (15.7) | 14.0 (13.0) |

**LLVM 22**, CPU cycles per call, measured (model):

| predicate | calls | library alone | binary64 filter, then library | D, then library | C, then library |
|---|---|--:|--:|--:|--:|
| `orient2d` | `uniform` | 4.23 | 4.76 (4.77) | 4.33 (4.35) | 3.55 (3.57) |
| `orient2d` | `mix_easy` | 5.47 | 6.18 (6.07) | 6.24 (5.67) | 5.51 (4.89) |
| `orient2d` | `delaunay2d_uniform` | 4.24 | 4.78 (4.77) | 4.39 (4.36) | 3.59 (3.58) |
| `orient3d` | `uniform` | 11.2 | 9.83 (9.83) | 8.85 (8.74) | 6.82 (6.76) |
| `orient3d` | `mix_easy` | 14.7 | 13.8 (13.5) | 12.8 (12.4) | 10.8 (10.4) |
| `orient3d` | `delaunay3d_uniform` | 11.3 | 9.89 (9.85) | 8.75 (8.76) | 6.88 (6.78) |
| `incircle` | `uniform` | 12.1 | 10.3 (10.3) | 7.31 (7.28) | 6.05 (6.02) |
| `incircle` | `mix_easy` | 14.4 | 12.7 (12.8) | 10.1 (9.86) | 8.86 (8.60) |
| `incircle` | `delaunay2d_uniform` | 12.0 | 10.3 (10.2) | 7.27 (7.23) | 6.41 (6.06) |
| `insphere` | `uniform` | 32.4 | 24.2 (24.1) | 15.6 (15.6) | 12.9 (12.8) |
| `insphere` | `mix_easy` | 37.8 | 30.4 (30.3) | 21.8 (21.7) | 19.2 (19.0) |
| `insphere` | `delaunay3d_uniform` | 32.4 | 23.9 (24.2) | 15.9 (15.6) | 14.3 (13.2) |
<!-- float-filter-pipelines:end -->

## 11. The answer

**Break-even.** By the model, a filter in front of the library pays if

    p < p* = 1 - (kernel + pass 2) / L_A,

independently of how many calls are hard: a hard call costs the same behind
any filter. With the measured costs:

<!-- float-filter-break-even:begin -->
| predicate | compiler | library's first filter, scalar call L_A | break-even p\*: binary64 batch filter | D | C |
|---|---|--:|--:|--:|--:|
| `orient2d` | Apple clang 21 | 4.23 | never | never | 15% |
| `orient2d` | GCC 16 | 4.32 | never | never | 15% |
| `orient2d` | LLVM 22 | 4.23 | never | never | 16% |
| `orient3d` | Apple clang 21 | 11.2 | 12% | 22% | 39% |
| `orient3d` | GCC 16 | 11.2 | 13% | 17% | 37% |
| `orient3d` | LLVM 22 | 11.2 | 12% | 22% | 40% |
| `incircle` | Apple clang 21 | 12.0 | 14% | 39% | 50% |
| `incircle` | GCC 16 | 12.3 | 17% | 39% | 50% |
| `incircle` | LLVM 22 | 12.1 | 15% | 40% | 50% |
| `insphere` | Apple clang 21 | 31.9 | 24% | 50% | 60% |
| `insphere` | GCC 16 | 33.0 | 29% | 53% | 62% |
| `insphere` | LLVM 22 | 32.4 | 25% | 52% | 60% |
<!-- float-filter-break-even:end -->

**Expected gain per workload.** Cycles per call saved against the library's
scalar call alone, `(1 - p) L_A - kernel - pass 2`, with `p` from the census
and the costs of the first compiler above. Negative: the filter in front
costs more than it saves.

Standard suite:

<!-- float-filter-gain-standard:begin -->
| predicate | workload | cannot certify: binary64 batch filter | D | C | cycles saved per call: binary64 batch filter | D | C |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 0 | 0 | <0.001 | −0.60 | −0.14 | +0.65 |
| `orient2d` | `wide_exponents` | 3.41 | 62.2 | 95.9 | −0.75 | −2.78 | −3.41 |
| `orient2d` | `near_degenerate` | 76.7 | 100 | 100 | −3.85 | −4.38 | −3.58 |
| `orient2d` | `degenerate_lattice` | 100 | 100 | 100 | −4.83 | −4.38 | −3.58 |
| `orient2d` | `degenerate_53bit` | 100 | 100 | 100 | −4.83 | −4.38 | −3.58 |
| `orient2d` | `stage_A0` | 0 | 0 | 0 | −0.60 | −0.14 | +0.65 |
| `orient2d` | `stage_A` | 0 | 0 | <0.001 | −0.60 | −0.14 | +0.65 |
| `orient2d` | `stage_B` | 100 | 100 | 100 | −4.83 | −4.38 | −3.58 |
| `orient2d` | `stage_Bx` | 100 | 100 | 100 | −4.83 | −4.38 | −3.58 |
| `orient2d` | `stage_C` | 100 | 100 | 100 | −4.83 | −4.38 | −3.58 |
| `orient2d` | `stage_D` | 100 | 100 | 100 | −4.83 | −4.38 | −3.58 |
| `orient2d` | `mix_easy` | 1.54 | 2.01 | 2.01 | −0.67 | −0.23 | +0.57 |
| `orient2d` | `mix_grid` | 7.02 | 7.02 | 7.02 | −0.90 | −0.44 | +0.35 |
| `orient2d` | `mix_surface` | 45.9 | 60.0 | 60.0 | −2.55 | −2.68 | −1.89 |
| `orient3d` | `uniform` | 0 | <0.001 | <0.001 | +1.36 | +2.49 | +4.40 |
| `orient3d` | `wide_exponents` | 5.21 | 97.0 | 99.9 | +0.77 | −8.42 | −6.84 |
| `orient3d` | `near_degenerate` | 99.5 | 100 | 100 | −9.83 | −8.76 | −6.84 |
| `orient3d` | `degenerate_lattice` | 100 | 100 | 100 | −9.89 | −8.76 | −6.84 |
| `orient3d` | `degenerate_53bit` | 100 | 100 | 100 | −9.89 | −8.76 | −6.84 |
| `orient3d` | `stage_B` | 100 | 100 | 100 | −9.89 | −8.76 | −6.84 |
| `orient3d` | `stage_Bx` | 100 | 100 | 100 | −9.89 | −8.76 | −6.84 |
| `orient3d` | `stage_C` | 100 | 100 | 100 | −9.89 | −8.76 | −6.84 |
| `orient3d` | `stage_D` | 100 | 100 | 100 | −9.89 | −8.76 | −6.84 |
| `orient3d` | `mix_easy` | 2.02 | 2.03 | 2.03 | +1.13 | +2.26 | +4.17 |
| `orient3d` | `mix_grid` | 6.95 | 6.95 | 6.95 | +0.58 | +1.71 | +3.62 |
| `orient3d` | `mix_surface` | 59.6 | 59.9 | 59.9 | −5.35 | −4.25 | −2.34 |
| `incircle` | `uniform` | 0 | <0.001 | 0.00196 | +1.66 | +4.67 | +5.94 |
| `incircle` | `wide_exponents` | 15.4 | 95.6 | 99.7 | −0.19 | −6.78 | −6.01 |
| `incircle` | `near_degenerate` | 91.2 | 100 | 100 | −9.27 | −7.31 | −6.05 |
| `incircle` | `degenerate_lattice` | 100 | 100 | 100 | −10.3 | −7.31 | −6.05 |
| `incircle` | `degenerate_53bit` | 100 | 100 | 100 | −10.3 | −7.31 | −6.05 |
| `incircle` | `stage_B` | 100 | 100 | 100 | −10.3 | −7.31 | −6.05 |
| `incircle` | `stage_Bx` | 100 | 100 | 100 | −10.3 | −7.31 | −6.05 |
| `incircle` | `stage_C` | 100 | 100 | 100 | −10.3 | −7.31 | −6.05 |
| `incircle` | `stage_D` | 100 | 100 | 100 | −10.3 | −7.31 | −6.05 |
| `incircle` | `mix_easy` | 1.84 | 2.03 | 2.03 | +1.44 | +4.43 | +5.70 |
| `incircle` | `mix_grid` | 7.01 | 7.01 | 7.01 | +0.82 | +3.83 | +5.10 |
| `incircle` | `mix_surface` | 54.0 | 59.4 | 59.4 | −4.82 | −2.45 | −1.18 |
| `insphere` | `uniform` | 0 | 0.00124 | 0.0297 | +7.73 | +16.1 | +19.0 |
| `insphere` | `wide_exponents` | 6.52 | 98.8 | 99.968 | +5.65 | −15.4 | −12.9 |
| `insphere` | `near_degenerate` | 99.6 | 100 | 100 | −24.0 | −15.8 | −12.9 |
| `insphere` | `degenerate_lattice` | 100 | 100 | 100 | −24.2 | −15.8 | −12.9 |
| `insphere` | `degenerate_53bit` | 100 | 100 | 100 | −24.2 | −15.8 | −12.9 |
| `insphere` | `stage_B` | 100 | 100 | 100 | −24.2 | −15.8 | −12.9 |
| `insphere` | `stage_Bx` | 100 | 100 | 100 | −24.2 | −15.8 | −12.9 |
| `insphere` | `stage_C` | 100 | 100 | 100 | −24.2 | −15.8 | −12.9 |
| `insphere` | `stage_D` | 100 | 100 | 100 | −24.2 | −15.8 | −12.9 |
| `insphere` | `mix_easy` | 2.04 | 2.05 | 2.07 | +7.08 | +15.5 | +18.4 |
| `insphere` | `mix_grid` | 7.02 | 7.02 | 7.05 | +5.49 | +13.9 | +16.8 |
| `insphere` | `mix_surface` | 59.9 | 60.1 | 60.1 | −11.4 | −3.06 | −0.15 |
<!-- float-filter-gain-standard:end -->

Delaunay streams:

<!-- float-filter-gain-delaunay:begin -->
| predicate | point set | cannot certify: binary64 batch filter | D | C | cycles saved per call: binary64 batch filter | D | C |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 0 | <0.001 | 0.0141 | −0.60 | −0.14 | +0.65 |
| `orient2d` | `grid` | 10.7 | 10.7 | 10.7 | −1.06 | −0.60 | +0.20 |
| `orient2d` | `jittered_grid` | 0 | <0.001 | 1.46 | −0.60 | −0.14 | +0.59 |
| `orient2d` | `rotated_grid` | 2.05 | 10.7 | 10.7 | −0.69 | −0.60 | +0.20 |
| `orient2d` | `circle` | 0 | 0.0383 | 68.4 | −0.60 | −0.15 | −2.24 |
| `orient2d` | `clusters` | <0.001 | 0.163 | 66.3 | −0.60 | −0.15 | −2.16 |
| `orient3d` | `uniform` | 0 | <0.001 | 0.0150 | +1.36 | +2.49 | +4.40 |
| `orient3d` | `grid` | 25.0 | 25.0 | 25.0 | −1.45 | −0.32 | +1.59 |
| `orient3d` | `jittered_grid` | 0 | 0.00546 | 1.90 | +1.36 | +2.49 | +4.19 |
| `orient3d` | `rotated_grid` | 7.61 | 23.5 | 23.5 | +0.50 | −0.15 | +1.76 |
| `orient3d` | `sphere` | 0 | <0.001 | 0.171 | +1.36 | +2.49 | +4.38 |
| `orient3d` | `clusters` | 0.0932 | 8.42 | 67.1 | +1.35 | +1.54 | −3.15 |
| `incircle` | `uniform` | 0 | <0.001 | 0.707 | +1.66 | +4.67 | +5.86 |
| `incircle` | `grid` | 22.0 | 22.0 | 22.0 | −0.98 | +2.04 | +3.31 |
| `incircle` | `jittered_grid` | 0 | 0.0345 | 16.8 | +1.66 | +4.67 | +3.93 |
| `incircle` | `rotated_grid` | 2.54 | 19.4 | 19.4 | +1.36 | +2.35 | +3.62 |
| `incircle` | `circle` | 8.44 | 100 | 100 | +0.65 | −7.31 | −6.05 |
| `incircle` | `clusters` | 0.00955 | 37.4 | 77.7 | +1.66 | +0.19 | −3.37 |
| `insphere` | `uniform` | 0 | 0.00227 | 1.19 | +7.73 | +16.1 | +18.6 |
| `insphere` | `grid` | 30.4 | 30.4 | 30.4 | −1.96 | +6.42 | +9.33 |
| `insphere` | `jittered_grid` | 0 | 0.158 | 26.0 | +7.73 | +16.1 | +10.7 |
| `insphere` | `rotated_grid` | 34.0 | 38.6 | 38.6 | −3.11 | +3.81 | +6.73 |
| `insphere` | `sphere` | 91.8 | 100 | 100 | −21.6 | −15.8 | −12.9 |
| `insphere` | `clusters` | 0.173 | 48.7 | 80.5 | +7.68 | +0.58 | −6.65 |
<!-- float-filter-gain-delaunay:end -->

Delaunay streams of point sets that were binary32 to begin with:

<!-- float-filter-gain-floats:begin -->
| predicate | point set | cannot certify: binary64 batch filter | D | C | cycles saved per call: binary64 batch filter | D | C |
|---|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | `uniform` | 0 | <0.001 | 0.0134 | −0.60 | −0.14 | +0.65 |
| `orient2d` | `grid` | 10.7 | 10.7 | 10.7 | −1.06 | −0.60 | +0.20 |
| `orient2d` | `jittered_grid` | 0.0323 | 0.0442 | 1.44 | −0.60 | −0.15 | +0.59 |
| `orient2d` | `rotated_grid` | 1.68 | 1.79 | 10.7 | −0.67 | −0.22 | +0.20 |
| `orient2d` | `circle` | 0.0449 | 0.0570 | 68.7 | −0.60 | −0.15 | −2.26 |
| `orient2d` | `clusters` | 9.78 | 9.79 | 47.6 | −1.01 | −0.56 | −1.37 |
| `orient3d` | `uniform` | 0 | <0.001 | 0.0144 | +1.36 | +2.49 | +4.40 |
| `orient3d` | `grid` | 25.0 | 25.0 | 25.0 | −1.45 | −0.32 | +1.59 |
| `orient3d` | `jittered_grid` | 0.0523 | 0.0572 | 1.88 | +1.35 | +2.48 | +4.19 |
| `orient3d` | `rotated_grid` | 6.54 | 9.45 | 23.6 | +0.62 | +1.42 | +1.75 |
| `orient3d` | `sphere` | 0 | <0.001 | 0.174 | +1.36 | +2.49 | +4.38 |
| `orient3d` | `clusters` | 4.29 | 10.1 | 25.6 | +0.88 | +1.35 | +1.52 |
| `incircle` | `uniform` | 0 | <0.001 | 0.707 | +1.66 | +4.67 | +5.86 |
| `incircle` | `grid` | 22.0 | 22.0 | 22.0 | −0.98 | +2.04 | +3.31 |
| `incircle` | `jittered_grid` | 0.00221 | 0.269 | 16.7 | +1.66 | +4.64 | +3.94 |
| `incircle` | `rotated_grid` | 0.566 | 3.79 | 19.4 | +1.59 | +4.22 | +3.61 |
| `incircle` | `circle` | 0 | 14.1 | 100 | +1.66 | +2.98 | −6.05 |
| `incircle` | `clusters` | 0.485 | 24.7 | 56.9 | +1.60 | +1.72 | −0.88 |
| `insphere` | `uniform` | 0 | 0.00227 | 1.19 | +7.73 | +16.1 | +18.6 |
| `insphere` | `grid` | 30.4 | 30.4 | 30.4 | −1.96 | +6.42 | +9.33 |
| `insphere` | `jittered_grid` | 0 | 0.158 | 25.9 | +7.73 | +16.1 | +10.8 |
| `insphere` | `rotated_grid` | 4.34 | 31.8 | 38.9 | +6.35 | +5.97 | +6.62 |
| `insphere` | `sphere` | 0 | 96.4 | 100 | +7.73 | −14.7 | −12.9 |
| `insphere` | `clusters` | 0.204 | 20.3 | 68.5 | +7.67 | +9.63 | −2.82 |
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

1. *Not for the one-call interface.* This was not measured, and the
   reasoning is short: one scalar binary32 operation costs what one scalar
   binary64 operation costs, and the conversions come on top. A narrower
   filter can only pay where a register holds twice as many lanes, in a
   batch.
2. *A batch entry point comes first (issue 39), and it needs a second pass
   that does not repeat the first filter.* In general position the binary64
   filter two lanes at a time, followed by the library for the rest, already
   beats the scalar call for `orient3d`, `incircle` and `insphere`; for
   `orient2d` it does not, because the scalar first test is as cheap as a
   batch pass. But where many calls fail the filter it loses for every
   predicate (the grid, the sphere, the near-degenerate workloads in the
   tables above): a call that is handed on goes through the library's scalar
   call, which evaluates the same first filter again. The library has no
   entry point behind its first filter; a batch interface would need one.
3. *Binary32 as a caller-chosen width of that batch: worth building for
   `incircle` and `insphere`, not for `orient2d` and `orient3d`.* For the two
   lifted predicates variant D then the library is the fastest pipeline
   measured here on every point set in general position, and saves about
   twice what the binary64 batch filter saves; its break-even `p*` is high.
   For `orient2d` it never pays and for `orient3d` the gain over the
   binary64 batch filter is small. It has to be the caller's choice, with
   binary64 as the default, because the same filter is a loss on the point
   sets of the band (a circle, a sphere, anything that was binary32 to begin
   with and is nearly degenerate, anything whose determinants leave the
   exponent range of binary32): there it certifies little, and every call
   pays for the binary32 filter and then for the library.
4. *Variant C on a CPU: no.* It is the cheapest kernel, but it adds a
   precondition (a narrowed copy of the point set, its origin and radius
   kept in step with it), and its `p` depends on the extent of the whole
   set. Its place is a device without binary64.

So: a batch entry point with a caller-chosen filter width is worth building
here for `incircle` and `insphere`, as an option of a batch entry point that
does not exist yet, and not on its own. Whether that entry point is built is
a question about who would call it, which this experiment does not answer:
the triangulator of this repository asks one question at a time and waits
for the answer, so its streams say which calls occur, not how a batch would
be formed.

**The next experiments**, in this order:

1. the same kernels on x86-64 with AVX2 and AVX-512 (the hosted runners of
   the benchmark workflow), where the binary64 filter has four and eight
   lanes and the ratio between the widths need not be what it is with NEON;
2. a second pass that enters the library behind its first filter, and one
   that runs the binary64 filter as a batch on what the binary32 filter
   left: both change what a failed call costs, and with it every break-even
   above;
3. a consumer that has batches;
4. only if a device without binary64 becomes a target: the exact first-order
   conversion term for variant C, and an integer stage that reads narrowed
   coordinates.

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
