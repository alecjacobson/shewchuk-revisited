# Proof: the exact sign for every finite input

Code: [`src/filter_guard.h`](../../src/filter_guard.h) (the guard of the first
filter, and its derivation as code), [`src/predicates.cpp`](../../src/predicates.cpp)
(where the guard and the routing are, the `*_wide_tier()` functions among
them), [`src/integer_stage.h`](../../src/integer_stage.h)
(`in_floating_point_domain()`, `Request`, the wide tier). Ledger:
[`docs/exactness.md`](../exactness.md).

## 1. Claim

For `orient2d`, `orient3d`, `incircle` and `insphere`, and **any** coordinates
(any bit patterns):

- if every coordinate is finite, the function returns a finite double whose
  sign is the sign of the determinant. Subnormal coordinates, coordinates
  near the largest double, and any mix of them are included: there is no
  exponent domain;
- if a coordinate is an infinity or a NaN, the function returns a NaN.

The 1996 code does not have this property. Its analysis assumes that no
operation overflows or underflows; where one does, it returns zero for a
nonzero determinant, a nonzero value for a zero determinant, the opposite
nonzero sign, a NaN, or an infinity of either sign, with nothing to signal it.

The claim rests on four things, and on nothing else:

| | | status |
|---|---|---|
| R1 | Each `+ - *` of the library is one correctly rounded binary64 operation, round to nearest, ties to even, with gradual underflow (assumptions 1, 2 and 4 of the ledger). | assumed, as before |
| R2 | The claims of the 1996 stages that the library has (ledger, "Stages": A, B, Bx and C of every predicate, D of `orient2d`) **for arithmetic with an unbounded exponent range**: that is what the paper analyses when it assumes that nothing overflows or underflows. | inherited from the paper, as before, with two exceptions that are proved for that arithmetic in this repository: the claim of stage B of `orient2d` ([stage-b-estimate.md](stage-b-estimate.md)), and the claim of stage D of `orient2d`, that the last component of its expansion has the sign of the determinant ([fast-expansion-sum.md](fast-expansion-sum.md), Theorem B). The paper has the second from its Theorem 13, which does not hold as printed (issue #153) |
| R3 | The integer stage returns the exact sign of every finite input it is asked to decide ([integer-stage.md](integer-stage.md)). | proved there |
| R4 | A premise about the structure of the 1996 code, used only in section 5 (which values it multiplies), and the paper's statement that nothing overflows for coordinates below 2^202. | by inspection, and inherited; tested (section 10) |

Sections 2 to 4 are about the first tests, the code almost every call ends
in. Section 5 is about the stages behind them, and about what stands where
the 1996 code has stage D of `orient3d`, `incircle` and `insphere`. Section
6 puts the routing together. Section 10 says what is proved, what is only
tested, and what the mutation tests showed.

## 2. Two arithmetics, and clean values

Let **F** be binary64 arithmetic as the processor does it (R1), and **F∞** the
same arithmetic with an unbounded exponent range: 53-bit significands, every
exponent, the same rounding. Every double, subnormal or not, is a number of
F∞. For a program without branches, write `v` for a value it computes in F
and `v'` for the value the same operations give in F∞ on the same inputs.

**Definition.** `v` is *clean* if it is finite and `v = v'`.

If every value a stage compares is clean, the stage takes the decision it
takes in F∞, and R2 says that decision is right. So the question is when
values stop being clean, and what can be said about them then.

The two arithmetics differ only in two ways. *Overflow*: F returns an
infinity where F∞ returns a number of magnitude 2^1024 or more.
*Underflow*: for a real number `r` with `|r| < 2^-1022`, F rounds `r` to a
multiple of 2^-1074, F∞ to 53 significant bits. For `|r| >= 2^-1022` (below
overflow) both round `r` to the same double.

**Lemma G (grid).** If `r` is an integer multiple of 2^-1074 and
`|r| < 2^1024`, then F and F∞ round `r` to the same double.
*Proof.* If `|r| >= 2^-1022`, see above. Otherwise `r` is a multiple of
2^-1074 below 2^-1022 in magnitude: it has at most 52 significant bits and is
a double. Both arithmetics return it unchanged. ∎

**Lemma D (sums of clean values).** If `x` and `y` are clean and `x ± y` does
not overflow in F, then `fl(x ± y)` is clean. In particular every coordinate
difference `a - b` that does not overflow is clean.
*Proof.* `x` and `y` are doubles, so `x ± y` is a multiple of 2^-1074. Lemma
G. ∎

**Lemma P (products).** Let `x` and `y` be clean and `xy` not overflow in F.
If `|xy| >= 2^-1022` then `fl(xy)` is clean. Otherwise `|fl(xy)| <= 2^-1022`
and `|fl'(xy)| <= 2^-1022`. So: *a product of clean values that is larger
than 2^-1022 in magnitude is clean* (if `|fl(xy)| > 2^-1022` then
`|xy| >= 2^-1022`).
*Proof.* The first case is the remark before Lemma G. In the second,
rounding is monotonic and 2^-1022 is a number of both arithmetics. ∎

To follow values that are not clean, call `v` *β-controlled*, for a real
number β >= 0, if `v` is clean **or** both `|v| <= β` and `|v'| <= β`. A
clean value is 0-controlled; a value larger than β that is β-controlled is
clean. Lemma P says that the product of two clean values is
2^-1022-controlled.

**Lemma S (sums).** If `x` is β_x-controlled, `y` is β_y-controlled, β a power
of two with β >= max(β_x, β_y), and the sum does not overflow, then
`fl(x ± y)` is 2^56 β-controlled.
*Proof.* If both are clean, Lemma D. If neither is clean, `|x ± y| <= 2β` in
both arithmetics, and so is the rounded sum (monotonic rounding; 2β is a
number of F∞, and in F it is a double or lies beyond every finite one). Let
`x` be clean and `y` not, so `|y|, |y'| <= β`.

- If `|x| >= 2^55 β`: let `2^e <= |x| < 2^(e+1)`. The doubles nearest to `x`
  are at distance at least 2^(e-53) from it (the gap below a power of two is
  half the gap above it), in F and in F∞ (the gaps of F are those of F∞, or
  larger in the subnormal range). `|y| <= 2^-55 |x| < 2^(e-54)`, less than
  half that distance, and the same holds for `y'`. So both arithmetics return
  `x`: the sum is clean.
- Otherwise `|x ± y| < (2^55 + 1) β <= 2^56 β` in both arithmetics, and so is
  the rounded sum. ∎

**Lemma P' (products with bounds).** Let `x` be β_x-controlled with
`|x|, |x'| <= X`, and `y` be β_y-controlled with `|y|, |y'| <= Y`, where β_x,
β_y, X, Y are powers of two (or β = 0 for a clean factor), and let the product
not overflow. Then `fl(xy)` is max(2^-1022, β_x Y, X β_y)-controlled, and
`|fl(xy)|, |fl'(xy)| <= XY`.
*Proof.* Both clean: Lemma P. If `x` is not clean, `|xy| <= β_x Y` and
`|x'y'| <= β_x Y`, and the rounded products obey the same bound (monotonic
rounding; if β_x Y is below 2^-1074 the F product is at most 2^-1074, which
is below 2^-1022). Symmetrically for `y`. ∎

Sizes propagate the obvious way: if `|x| <= X` and `|y| <= Y` with powers of
two `X >= Y`, then `|fl(x ± y)| <= 2X`, in both arithmetics.

`src/filter_guard.h` is these lemmas as `constexpr` functions (`sum`,
`product`, `absolute`) on a small record per value: whether it is clean, its
control `2^control2 * D^controlD`, its size `2^size2 * D^sizeD`. `D` is a
power of two, `D >= 1`, that bounds the magnitude of certain coordinate
differences; because `D >= 1`, the maximum of two terms `2^a D^i` and
`2^b D^j` is at most `2^max(a,b) D^max(i,j)`, which is how the code takes
maxima.

## 3. The guard of the first filter: orient3d, incircle, insphere

The first filter computes `det` and `permanent` in plain double arithmetic
and returns `det` if `|det| > errbound`, `errbound = c * permanent` with `c`
the constant of the predicate (`o3derrboundA` etc., all below 2^-48). The
library returns `det` from this stage only if two functions of
`src/filter_guard.h` both say yes. Both read bit patterns and compare
integers:

- `filter_certifies(det, errbound)`: the 1996 test, and `det` is finite;
- the *guard*, `holds()` or `holds_for_squares()`: `errbound` is at least
  `2^floor * D^p` for a power of two `D >= 1` that bounds the differences
  that need a bound.

**What the derivation gives.** Evaluating the expressions of each filter with
the rules of section 2 (`orient3d_filter()`, `incircle_filter()`,
`insphere_filter()` mirror the expressions of `src/predicates.cpp` term by
term, in the order the code adds them) gives:

| | bounded differences | `det` is controlled by | `permanent` is controlled by | guard: `errbound >=` |
|---|---|---|---|---|
| `orient3d` | the z differences `adz, bdz, cdz` | 2^-854 D | 2^-854 D | 2^-853 D |
| `incircle` | all six | 2^-853 D² | 2^-853 D² | 2^-852 D² |
| `insphere` | all twelve | 2^-740 D³ | 2^-684 D³ | 2^-683 D³ |

where `D >= 1` is a power of two with `|difference| <= D` for every bounded
difference. For `orient3d` the x and y differences need no bound: they are
multiplied only with each other, and the products are clean or at most
2^-1022 whatever their size; only a z difference multiplies a value (a 2x2
minor) that may be unclean. The `static_assert`s in the header check that
each guard exceeds both controls, that the power of `D` is at least the
derived one, and that the three floors (-853, -852, -683) are exactly one
above the derived controls: the proof stops there, and a lower floor does
not compile.

Where the numbers come from, for `orient3d`: a product of two differences is
2^-1022-controlled (Lemma P); a 2x2 minor, the difference of two of them, is
2^-966-controlled (Lemma S); a z difference times a minor is 2^-966
D-controlled (Lemma P'); the sum of three such terms is 2^-854 D-controlled
(Lemma S twice). The permanent has the same shape.

**Theorem 1.** Let the coordinates be finite. If `filter_certifies()` and the
guard both hold in the first filter of `orient3d`, `incircle` or `insphere`,
then `det` has the sign of the determinant.

*Proof.* Let `a` be the bit pattern of `det` without its sign bit and `e` the
bit pattern of `errbound`. For nonnegative doubles the bit pattern, read as an
unsigned integer, increases with the value; +infinity has the pattern
`infinity_bits`, every NaN a larger one once its sign bit is cleared, and
every double with the sign bit set a pattern of at least 2^63.

*Step 1: nothing overflowed.* `filter_certifies()` is `e < a < infinity_bits`.
So `det` is finite. An operation `+ - *` with an operand that is not finite
does not return a finite value, so every intermediate of `det` is finite,
including every coordinate difference (each one is a factor of a term of
`det`). And `e` is the pattern of a finite `errbound` that is not negative;
`permanent` is a sum of products of absolute values, so by the same argument
all its intermediates are finite. So no operation of the filter overflowed,
and each returned the correctly rounded result. Also, `|det| > errbound`
holds as a comparison of doubles: for these patterns the two orders agree.

*Step 2: the bound D.* The guard tests `e >= floor_bits`, the pattern of
`2^floor`, a normal number. So the exponent field of `errbound` is `x >= 1`,
`errbound >= 2^(x - 1023)`, and with `q = x - (floor + 1023) >= 0`,
`errbound >= 2^(floor + q)`. The exponent field of `e - floor_bits` is `q`
(the subtraction leaves the fraction field alone), and
`difference_bound_exponent()` returns `j = floor(q / p)`, with `p` the power
of `D` in the guard (`third()` is `floor(q / 3)`, checked for every
`q < 2^12` at compile time). Let `D = 2^j`; `j >= 0`, so `D >= 1`, and

    2^floor * D^p = 2^(floor + p j) <= 2^(floor + q) <= errbound.

It remains to show that `D` bounds the bounded differences, in both
arithmetics (they are clean by Lemma D, so there is one value).

- `holds()` (`orient3d`: the z coordinates of the four points; `incircle`:
  all eight coordinates) tests that the pattern of every given coordinate,
  without its sign, is below `limit`, and `limit` is at most
  `(1022 + j) * 2^52`: exactly that for `p = 3`; for `p = 1, 2` it is
  `(1021 + j) * 2^52` plus the bits the shift by `p - 1` leaves in the
  fraction field, which are less than 2^52. A coordinate whose pattern
  without the sign is below `(F + 1) * 2^52` has an exponent field of at most
  `F`, hence a magnitude below 2^(F - 1022) (also if it is subnormal or
  zero). With `F = 1021 + j`: every tested coordinate is below `2^(j - 1)`,
  the difference of two of them is below `2^j`, and the rounded difference is
  at most `2^j = D`.
- `holds_for_squares()` (`insphere`) tests that each given value is below
  `2^(2j - 1)`. The values are the four lifted coordinates
  `alift ... dlift`, each a rounded sum of the three rounded squares of one
  point's differences, or (when compiled by clang, where that costs less)
  their rounded sum; either way the rounded square `fl(x * x)` of every
  bounded difference `x` is a term of a sum of nonnegative terms that the
  test bounds, and rounding is monotonic, so `fl(x * x) < 2^(2j - 1)`. If
  `x * x < 2^-1022` then `|x| < 2^-511 <= D`. Otherwise the product was
  rounded with a relative error of at most 2^-53, so
  `x * x < 2^(2j - 1) / (1 - 2^-53) < 2^(2j)` and `|x| < D`. (A sum of
  finite lifts that overflowed to +infinity passes the test only if
  `2^(2j - 1)` is beyond every double, `j >= 513`; then `D >= 2^513` bounds
  every `x` anyway, since `fl(x * x)` is finite by step 1.)

*Step 3: the three compared values are clean.* By step 1 no operation
overflowed, so the lemmas of section 2 apply and give the controls of the
table. `errbound = fl(c * permanent) <= permanent`, because `c < 1` and
`permanent` is a double. So `permanent >= errbound >= 2^floor D^p`, which
exceeds its control: `permanent` is clean. `errbound` is the product of the
clean values `c` and `permanent` and is larger than 2^-1022: clean (Lemma P).
`|det| > errbound`, which exceeds the control of `det`: clean.

*Step 4.* So `det = det'`, `errbound = errbound'` and `|det'| > errbound'`:
in F∞ the first filter certifies `det'`, and by R2 `det'` has the sign of the
determinant. ∎

Two remarks. The theorem needs no assumption on the coordinates beyond
finiteness: it holds for inputs far outside the 1996 domain, and many of them
do pass the guard (the guard is relative: it compares the error bound with
the size of the coordinates). And it uses R2 as a black box: no error-bound
constant is re-derived here.

## 4. orient2d: the window, and stages B and C

The first test of `orient2d` computes `detleft`, `detright`,
`det = detleft - detright`, `detsum = |detleft| + |detright|` and
`errbound = ccwerrboundA * detsum`, and returns `det` if `|det| >= errbound`
(one test for stages A0 and A, see the ledger). No value is amplified by a
coordinate difference here, so the guard is a constant *window*:

    2^-600 <= errbound < 2^950.

Inside the window the first test is trusted, and if it does not return,
`orient2dadapt()` runs (stages B, Bx, C), and behind it
`orient2d_after_stage_c()` (the integer stage, or stage D).
The window test is one unsigned comparison of the bit pattern of `errbound`;
a NaN or a negative zero has a pattern above the ceiling's.

**Theorem 2.** Let the coordinates be finite and `errbound` be inside the
window. Then:

1. no operation of the first test overflowed, and `det`, `detsum` and
   `errbound` are clean; if `|det| >= errbound`, `det` has the sign of the
   determinant;
2. otherwise, in `orient2dadapt()`: if the estimate `det` of stage B is not a
   NaN or an infinity, the expansion `B` is the exact determinant of the
   rounded differences and stages B and Bx decide as in F∞; stage C decides
   as in F∞.

*Proof of 1.* `errbound` is finite, so `detsum` is, so both products are, so
all four differences are (a product with a factor that is not finite is not
finite). `|det| <= detsum` by monotonic rounding. `orient2d_filter()` gives:
`det` and `detsum` are 2^-966-controlled. `detsum >= errbound >= 2^-600`
(`ccwerrboundA < 1`): clean. `errbound > 2^-1022`: clean (Lemma P).
If `|det| >= errbound`, then `|det| >= 2^-600`: clean. So the test passes in
F∞, with the same `det`, and R2 applies (the equivalence of the merged test
with the 1996 stages A0 and A, in the ledger, uses only correct rounding and
holds in F∞). The integer comparison of the code is `|det| >= errbound`
because both are finite and `errbound` is not negative. ∎

*Proof of 2.* Here `|det| < errbound`.

*(a) The two products are large.* `ccwerrboundA < 2^-51`, so
`errbound <= 2^-51 detsum` and `detsum >= 2^-549`. If the products had
opposite signs or one were zero, `|det|` would equal `detsum`, which is at
least `errbound`. So they have the same sign, neither is zero, and
`|detleft - detright| <= 2 |det| < 2^-50 detsum`: each product is at least a
quarter of `detsum`, so at least 2^-551 in magnitude. Also
`detsum < 2^52 errbound < 2^1002`.

*(b) `Two_Product` is exact unless `Split` overflows.* Let `a`, `b` be the two
factors of one product, `|ab| >= 2^-552`. Let `u_a` be the unit in the last
place of `a` (2^-1074 if `a` is subnormal), likewise `u_b`. Every value
`Split` derives from `a` is a multiple of `u_a`: the splitter is an integer,
sums and differences of multiples of `u_a` are multiples of `u_a`, and so is
their rounding. So is every exact result in `Split`, and since
`u_a >= 2^-1074` they are clean by Lemma G. The products in
`Two_Product_Tail` are multiples of `u_a u_b`, and `u_a u_b >= 2^-1074`: if
both factors are normal, `u_a u_b > 2^-106 |ab| >= 2^-658`; if `a` is
subnormal, `|b| > 2^-552 / 2^-1022 = 2^470`, so `u_b >= 2^417` and
`u_a u_b >= 2^-657`. So every operation of `Two_Product` returns what it
returns in F∞ (Lemma G), where the paper's Theorem 18 says the result is
exact, provided nothing overflowed. The products themselves are below 2^1003,
and so are their halves' products up to a factor below 2. What can overflow
is `splitter * a` for `|a| >= 2^996` or so. Then `c` is an infinity,
`abig = c - a` is the same infinity, `ahi = c - abig` is a NaN, the tail of
the product is a NaN, every component of `B` is computed from it, and the
estimate `det` is a NaN. Hence: if `det` is finite, no `Split` overflowed,
both products with their tails are exact, the sums of `Two_Two_Diff` are
below 2^1005 and exact as in F∞, `B` is the exact determinant of the rounded
differences, and all of it is clean. The code tests the bit pattern of `det`
first and hands a call whose `det` is not finite to the integer stage
(`orient2d_exact()`).

*(c) Stages B and Bx.* `errbound = ccwerrboundB * detsum >= 2^-53 * 2^-549`:
clean. With `B` and its estimate clean, the test of stage B is the F∞ test.
The tails of the differences are sums of clean values (Lemma D); if all are
zero, stage Bx returns the estimate of the exact determinant, as in F∞.

*(d) Stage C.* The correction is a difference of two sums of two products of
clean values: 2^(-1022 + 2*56)-controlled; added to the clean estimate of
stage B, `det` is 2^(-1022 + 3*56) = 2^-854-controlled. The error bound is
`ccwerrboundC * detsum + resulterrbound * |det|`. Its first term is at least
2^-104 * 2^-549 = 2^-653: clean, and at least 2^55 * 2^-1022, so by the first
case of Lemma S the sum is clean whether or not the second term is. If stage
C certifies, `|det| >= errbound >= 2^-653 > 2^-854`: `det` is clean, and the
test is the F∞ test. ∎

`static_assert`s in `src/filter_guard.h` tie the window to this proof: the
floor exceeds the controls of the first test, `floor + 51 - 104` exceeds
`3 * 56 - 1022 + 56`, and `ceiling + 53 + 3 < 1024`. Those in
`src/predicates.cpp` check the facts about the constants (`ccwerrboundA <
2^-51`, `ccwerrboundC > 2^-104`, every first-filter constant below 2^-48).

After stage C, `orient2d_after_stage_c()` asks the integer stage, which decides the
call unless its coordinates are wider than 317 bits **and** inside the
floating-point domain of section 5; only then does stage D run
(`orient2d_stage_d()`). Stage D starts from the expansion `B` and the
difference tails of stage B; the code computes them a second time there,
with the operations and operands of `orient2dadapt()`, so they are the same
doubles, and Theorem 3 covers them like every other value of stage D.

**Two zero products.** Outside the window the first test returns `det` in
one more case, tested right there: `errbound` is +0 and each product has a
factor that is zero (`acx == 0 || bcy == 0`, and `acy == 0 || bcx == 0`).
`errbound` is +0 only if it is not a NaN, so `detsum` and both products are
finite; a rounded difference of two doubles is zero only if they are equal
(gradual underflow, R1), so a zero factor is an exactly zero difference, both
exact products are zero, the determinant is zero, and `det`, a difference of
two zeros, is a zero. This is the case points on an axis-parallel line and
repeated points reach, and the 1996 code returns the same zero for it.
Products of nonzero differences that underflowed to zero do not have a zero
factor and do not pass.

## 5. The floating-point domain

Let `L` be the binary exponent of the lowest set bit of any coordinate, `H`
the binary exponent of the largest coordinate magnitude, and `d` the degree
of the determinant (2, 3, 4, 5).

**Definition.** The input is in the *floating-point domain* if

    H <= 201   and   d L >= -914.

(`in_floating_point_domain()` in `src/integer_stage.h`, computed from the
integers `low` and `high` that `scale()` derives from the bit patterns;
`-914 = -1074 + 160`.) For `L`, that is `L >= -457, -304, -228, -182` for
`orient2d`, `orient3d`, `incircle`, `insphere`.

**Theorem 3.** For an input in the floating-point domain, no operation of
the stages of 1996 that the library has overflows, and every value they
compute is clean: stages A, B, Bx and C of every predicate and stage D of
`orient2d`. Hence they decide as in F∞, and R2 applies to them as they are.

*Proof, underflow.* Let `u = 2^min(L, 0)`. Every coordinate is an integer
multiple of `u`. Give every value the stages compute a *degree*: the number
of coordinate factors in it (a coordinate, a difference or a tail has degree
1; a product has the sum of the degrees of its factors; a sum has the larger
degree of its operands). The premise R4 is:

> every multiplication in those stages is (i) of two values whose degrees
> add up to at most `d`, or (ii) of the splitter 2^27 + 1 or the constant 2
> with a value, or (iii) of an error-bound constant with a value of degree at
> most `d`, and a value that has an error-bound constant as a factor is never
> multiplied again.

That is the dimensional consistency of the code: every value is a part of the
determinant, which is homogeneous of degree `d`, or an error bound for such a
part. Given R4, by induction every exact result of an operation is an integer
multiple of `u^j` for a value of degree `j` without an error-bound constant,
and of `2^-160 u^j` with one: sums and integer multiples of multiples of a
power of two are multiples of it, so are their roundings, and every
error-bound constant is a multiple of 2^-160 (`on_error_constant_grid()` in
`src/predicates.cpp`, a `static_assert` per constant; the lowest is
`o3derrboundC`, a multiple of 2^-154). Since `j <= d` and `u <= 1`,
`2^-160 u^j >= 2^(d min(L, 0) - 160) >= 2^-1074`. So every exact result is a
multiple of 2^-1074, and by Lemma G and induction every value is clean, as
long as nothing overflows.

*Proof, overflow.* The 1996 paper states that the predicates do not overflow
for coordinates with exponents up to 201; the library keeps that limit, and
this proof does not extend it. For the record, the bound behind it: every
coordinate is below `X = 2^(H+1) <= 2^202`, every difference at most `2X`.
Every double in a stage is a rounded partial sum of terms of the expanded
determinant, or a part of one such term, and the sum of the magnitudes of
all terms is at most `N (2X)^d` with `N = 2, 6, 12, 72` terms. For
`insphere` that is `72 * 2^1015 < 2^1022`, and the largest value `Split`
multiplies by `2^27 + 1` has degree `d - 1`. ∎

*Status.* The underflow half is a proof from R4. R4 itself is established by
reading the code, not mechanically. The overflow half is the paper's
statement with the supporting bound. Both halves are tested where a test can
see them: at the corners of the domain no call that a floating-point stage
decides, and no call that passes stages B and C and is decided behind them,
raises the underflow or the overflow exception flag (section 10).
Neither half is new risk: before this change the same stages ran on every
input, and now they run only inside this domain.

**What the theorem no longer has to cover.** Until issue #81 it was stated
for stages A to D of all four predicates, and R4 was a premise about all of
that code. Stage D of `orient3d`, `incircle` and `insphere` is not in the
library any more (below), so the theorem, R2 and R4 are needed for less:

| | needed for | no longer needed for |
|---|---|---|
| Theorem 3, R2, R4 | stage A of `orient3d`, `incircle`, `insphere` where its guard failed (case 2 of Theorem 4); their stages B, Bx and C; `orient2d` outside its window, and its stage D | the second half of `orient3dadapt()` and of `incircleadapt()` (the products of tails with expansions, `Two_One_Product`, `Square`, `Two_Two_Sum`), and `insphereexact()`, which multiplied the coordinates themselves: 360 terms of size `X^5`, in arrays of up to 5760 components |
| the overflow bound | `N (2X)^d` with `N = 2, 6, 12, 72` | the 360 terms of `insphereexact()` |

Nothing that remains rests on the deleted code: a return of stage B, Bx or C
stands in front of every operation of stage D in the 1996 functions, so the
values those three stages compute, compare and return never depended on it.

**The 1996 code as a witness: its stage D inside the domain.** The table
above is about what the library's results rest on. The test suite and the
benchmark rest on one thing more, because inside the floating-point domain
they use the 1996 code itself as a witness, stage D included: the pristine
`reference/predicates.c` and the copy of it that records the stage it
returns from. For that code the theorem holds as it was stated until issue
#81:

> For an input in the floating-point domain, no operation of stages A to D
> of the 1996 code of any of the four predicates overflows, and every value
> they compute is clean. Hence the 1996 code decides as in F∞ there, and by
> the paper's claims for its stages (stage D: the expansion arithmetic of
> its Theorems 13 and 19) it returns a value with the sign of the
> determinant.

*Proof.* The proof of Theorem 3, with R4 read for all of stages A to D of
the 1996 functions, which is how R4 was established when this section was
first written and how it stood until issue #81. Stage D of these functions
computes the same determinant as the stages in front of it, exactly: every
product in the second halves of `orient3dadapt()` and `incircleadapt()` is
a part of one of its terms with a tail in the place of a difference, and
`insphereexact()` multiplies the coordinates themselves, up to the five
factors of a term; so the degrees of the factors add up to at most `d`
everywhere, which is R4. For the overflow half the sum of the magnitudes of
all terms has one more case: `insphereexact()` works on the coordinates,
360 terms of size `X^5 <= 2^1010`, together below `2^1019`. ∎

*Status, and who needs it.* By reading the 1996 code (R4) and by the
paper's statement about overflow, as for Theorem 3; that code was not read
again for issue #81, and it cannot have changed (`reference/predicates.c`
is never edited). That is the first half of the statement, the clean
values. Its second half, the sign, is the paper's, and the paper's Theorem
13 does not hold as printed (issue #153). For stage D of `orient2d`, whose
text in the 1996 code is the library's, the sign is proved all the same
([fast-expansion-sum.md](fast-expansion-sum.md), Theorem B and section 9).
For stage D of the other three, which adds many more sums and scales sums,
it is not: that proof covers every sum of theirs whose operands have the
shape (S) of that page, and whether a scaling of a sum has that shape is
open. No result of the library rests on this statement. Two
things do:

- the checksums of the opt-in `sliver` rows of the benchmark
  ([benchmarking.md](../benchmarking.md#the-sliver)) are the sums of the
  signs that the 1996 code returns, and a quarter to a third of the cases
  of `orient3d`, `incircle` and `insphere` are decided by its stage D (of
  `orient2d`: all). The paper's own statement does not cover all of
  them: its range ends at 2^-142, and the low bands of `sliver_widest` are at
  2^-401 to 2^-396 (`orient2d`), 2^-248 to 2^-243 (`orient3d`) and 2^-172 to
  2^-167 (`incircle`);
- the sliver family of `library.input_domain` takes from the 1996 code the
  stage in which it decides each case, and the value where that stage is one
  the library has.

It is tested where a test can see it: the same family compares the sign of
the 1996 code's value with the oracle's on every one of its cases, at every
width the family has (up to the edge of the domain of each predicate: 384
bits for `insphere`, 506 for `orient3d`, 430 for `incircle` and 659 for
`orient2d`), and requires that the 1996 code decides at least 50 of
them in its stage D at every number of limbs
([testing.md](../testing.md)); the checksum of a benchmark row is compared
with the sum of the library's signs in every run.

### The capacities of the arrays

The 1996 stages write their expansions into local arrays of fixed size, and
an array that is too small is written past its end. The sizes are the 1996
code's, with one exception that this section justifies.

**Lemma L (lengths).** `fast_expansion_sum_zeroelim(elen, e, flen, f, h)`
writes at most `elen + flen` components to `h`, and
`scale_expansion_zeroelim(elen, e, b, h)` at most `2 elen`, for `elen`,
`flen >= 1`.
*Proof.* By reading the two functions. The first takes one component of
`e` or `f` into `Q` without a write; every further component it takes (in
its first `if`, in its main loop and in its two tail loops) is followed by
at most one write, of `hh`; and at the end it writes `Q` at most once. It
takes `elen + flen` components: at most `(elen + flen - 1) + 1` writes. The
second writes at most one component for `e[0]`, at most two for each of the
other `elen - 1` components, and `Q` at most once: at most
`1 + 2 (elen - 1) + 1`. ∎

So an array that takes a sum is large enough if it has the capacities of
the two operands together, and one that takes a scaled expansion if it has
twice the capacity of the operand. Stage B of each predicate, as the code
has it:

| | the 2x2 minors | scaled | summed | the expansion of stage B |
|---|---|---|---|---|
| `orient3d` | `bc`, `ca`, `ab`: 4 | `adet`, `bdet`, `cdet`: 8 | `abdet`: 16 | `fin1`: 24 |
| `incircle` | `bc`, `ca`, `ab`: 4 | `axbc`: 8, `axxbc`: 16 (and likewise for y, b, c) | `adet`: 32, `abdet`: 64 | `fin1`: 96 |
| `insphere` | `ab` ... `bd`: 4 | `temp8a`: 8; `temp48`: 48; `xdet`: 96 | `temp16`: 16, `temp24`: 24; `xydet`: 192, `adet`: 288, `abdet`: 576 | `fin1`: 1152 |

Every size but two is the 1996 code's. **Not from 1996**: `fin1` of
`orient3d` has 24 components where the 1996 code has 192, and `fin1` of
`incircle` 96 where it has 1152. In the 1996 code those arrays also take
the sums of stage D, which adds up to 168 and 1056 further components to
the expansion of stage B; stage B itself writes one sum into `fin1`, of
`abdet` and `cdet`, which by Lemma L has at most 16 + 8 and 64 + 32
components. `static_assert`s in `orient3dadapt()` and `incircleadapt()`
state each line of the table for those two predicates as an equation of
array sizes, so a capacity that is not the sum, or the double, of what it is
filled from does not compile. `insphereadapt()` has its 1996 declarations
(its `fin1` was never shared with a stage D, which for `insphere` was a
function of its own), and `static_assert`s state its line of the table in
the same way. Stage D of
`orient2d` is unchanged: `B`, `C1`, `C2`, `D` of 4, 8, 12 and 16
components, each sum with a 4-component operand. Their record is read by
`library.orient2d_stage_d`, on every case of `orient2d` of the corpus: no
array is written past its end, and each of the three is filled to its last
component by cases of the quick corpus (8 of 8, 12 of 12, 16 of 16).

What a test can see of this: the builds with AddressSanitizer run the corpus
through these functions, and a write past `fin1` is a stack-buffer overflow
there; and the test-only build records, for every array that one of the two
routines fills, how many components were written, which
`library.forced_stages.<predicate>` compares with the capacity on every
case. How full the arrays get depends on which side of the floating-point
domain the call is.

**Inside the domain no input is known that fills the last array of a
predicate.** On the 920,000 cases of the quick corpus, in the build without
the integer stage in front (where stage B sees every case the first filter
leaves open), the longest expansion of stage B has 15 components of the 24
for `orient3d`, 39 of the 96 for `incircle` and 116 of the 1152 for
`insphere`; with stage B forced onto every case of the corpus, also the
ones the first filter decides, 21, 49 and 116; a search for long expansions
that the test can run again ends at 23, 66 and 265; and a longer annealing
search, which the review of that test ran with a program of its own, at 23,
66 and 274. The ends of both are fixed inputs of the test
([testing.md](../testing.md#the-stages-of-1996-behind-the-integer-stage)).
The arrays of the first scalings are filled (8 of 8), the first sum of
`orient3d` comes to 15 of 16. These are the places where two searches
stopped (for `orient3d` every one of the 6 and of the 30 restarts at 23),
not maxima: that no longer expansion exists is not proved.

**Outside the domain every array is filled to its last component**, by
calls that the library never makes.
`library.forced_stages.<predicate>` forces stage B onto a rescaled slice of
the corpus there, as its negative control. Where a product of coordinate
differences overflows, its roundoff is a NaN; a NaN is not zero, so the two
routines eliminate nothing from then on, and each writes `elen + flen` or
`2 elen` components: the count of Lemma L, exactly. In the quick tier that
happens on 59,445 of the 223,676 forced calls of `orient3d` outside the
domain, on 60,158 of 244,361 of `incircle` and on 51,862 of 240,816 of
`insphere` (every component of those expansions is a NaN), and the test
requires of every array of the table above that some call wrote it to its
last component. So every array is exercised at its capacity in the quick
tier, in the builds with sanitizers too, and **an array that is one
component too small is written past its end by that test**: with
`double fin1[23]` in `orient3dadapt()` and the `static_assert`s defined
away, AddressSanitizer reports a stack-buffer overflow, a write of 8 bytes
behind `fin1` in `fast_expansion_sum_zeroelim`, on the first such call; and
without a sanitizer the test-only build records a length above the
capacity, which the test requires never to happen (and a capacity that is
not one of the table above, which it requires as well). The same was seen
for `fin1` of `incircle` and of `insphere` and for `abdet` and `adet` of
`orient3d`. (The two mutants `capacity.*` of
[mutation.md](../mutation.md) say that no test can fail on such an array:
their table was made before that test existed.)

Why the sums stay below the count of Lemma L inside the domain is not
explained. A necessary condition is plain: an array is full only if none of
the additions that filled it, or its operands, left a zero roundoff, and
the lemma's count lets every addition leave one. No mechanism is known that
forbids it. (A first version of this section gave one: that
`scale_expansion_zeroelim` adds, at every second step, the high part of one
product and the low part of the next, "two values of about the same size,
whose sum is inexact by a single bit at most". That is the typical case for
coordinates of one size and not a property of the routine: in 20,000
scalings of a 2x2 minor by a double, 3.6% of those additions with two
nonzero operands leave a roundoff of more than one bit when the
coordinates are uniform in (-1, 1), and 24% when their exponents range
over 400 binades, as those of the constructed inputs do, up to all 53
bits. Measured with a port of the routine, in the review of this
section.) So that the lemma's count cannot be reached inside the domain is
not proved, and how far below the capacities the longest expansion there
is, is not known. No capacity is smaller than the lemma's on that ground.
The capacity is justified by the lemma and held by the `static_assert`s;
what was observed inside the domain does not justify it, and what the
forced calls outside the domain show is that no smaller capacity would do
for the routines as they are called there.

### Behind stage C: the wide tier in the place of stage D

For `orient3d`, `incircle` and `insphere` the 1996 code decides in stage D
what its stages B, Bx and C leave open: exact expansion arithmetic, which
goes on from the expansion of stage B (`orient3d`, `incircle`) or starts
again from the coordinates (`insphereexact()`). The library does not have
that code. Its `orient3dadapt()`, `incircleadapt()` and `insphereadapt()`
are the 1996 functions up to and including the comparison of stage C, and
then end in `orient3d_wide_tier()`, `incircle_wide_tier()` and
`insphere_wide_tier()`, which ask the integer stage with the request
`always_exact` and return its sign as -1.0, 0.0 or +1.0.

**Theorem 3a (the handoff).** Let the coordinates be finite, more than 317
bits wide and in the floating-point domain, as they are whenever
`*_after_filter()` calls `*adapt()`. Then `*adapt()` returns a finite value
with the sign of the determinant.

*Proof.* (i) *A kept stage returns only when its bound certifies, as
before.* The text of stages B, Bx and C is the 1996 text: the same
operations on the same operands in the same order, the same constants
(`o3derrboundB` ... `isperrboundC`, `resulterrbound`), the same comparisons
`|det| >= errbound`, and the same test of the difference tails. By Theorem 3
every value they compute is clean, so each returns exactly when it returns
in F∞, and by R2 the value it returns then has the sign of the determinant.
It is finite, because nothing overflows. The capacities of the arrays
suffice (Lemma L and the table above).

(ii) *The wide tier decides everything that can arrive.* If none of the
three returns, `*_wide_tier()` asks the integer stage with `always_exact`.
The stage reads the same coordinates again (for `incircle` copies of them,
which the function is handed by value; `scale()` is a function of their bit
patterns and of nothing else, so it finds what the first call found:
finite, the same width `W > 317`). Under `always_exact` it returns
`refused` for no input ([integer-stage.md](integer-stage.md), section 7);
with `W > 317` no fast tier accepts the width, so it is the wide tier that
runs, with `ceil((W + 3) / 64)` limbs per coordinate difference. That tier
holds every intermediate of every finite input (same document, sections 3
and 7: `W <= 2098 <= 64 * 33 - 3`), wherever the exponents of the
coordinates lie: the stage scales by one power of two and computes on
integers, and neither the floating-point domain nor any other exponent
range is a condition of its proof. Inside the floating-point domain the
widths that arrive are in fact at most 506, 430 and 384 bits (`H <= 201`
and `L >= -304, -228, -182`, so `W = H + 1 - L`), that is 6 to 8, 6 to 7
and 6 to 7 limbs, where the tier has room for 33. (Six limbs hold widths
up to `64 * 6 - 3 = 381`. So `insphere` arrives with seven limbs at the
last three widths of its domain, 382 to 384, and with six everywhere else;
a version of this proof said six for all of them, which was wrong, and a
tier compiled for six limbs in this place is not held by the proof of the
integer stage at those three widths and returns wrong signs there (seen at
383 and 384 bits). Nothing in the argument depends on the number: the wide
tier takes it from the width.) By R3 the sign is exact.
`not_finite` cannot come back, since the first call found the coordinates
finite; the functions test for it all the same and return a NaN, which is
what a coordinate that is not finite must give, and not a number that could
pass for a sign. ∎

What the handoff does not need: R2 for stage D of these predicates, R4 for
its code, the overflow bound for `insphereexact()`, and any property of the
expansion of stage B beyond its estimate (stage D of `orient3d` and
`incircle` relied on `fin1` being the exact determinant of the rounded
differences as a nonoverlapping expansion; nothing reads `fin1` behind the
estimate now).

What a test can and cannot show here. That stages B, Bx and C still return
when the 1996 code returns, with its values, is tested per case against the
stage-instrumented 1996 code: on the corpus by `library.stages` and
`differential.library` for the wide cases that reach those stages in the
shipped library, by `differential.library_expansion_only` for every case
the first filter leaves open (in the build without the integer stage in
front), and by the sliver family of `library.input_domain` at every number
of limbs that each domain admits: 6 to 8 for `orient3d`, 6 and 7 for
`incircle`, 6 and 7 for `insphere`. That the wide tier is exact there is
tested against the oracle by the same family. For `insphere` the seventh
limb is needed at three widths only, 382 to 384 bits, and the family has
bands of its own at that edge of the domain; the corpus and the seeds of the
fuzz target that were there before had none, and a tier compiled for six
limbs in the place of the wide tier passed every test that looks at a
result (the mutant `handoff.insphere.six-limbs` of
[mutation.md](../mutation.md)). A test cannot show that an error bound of
stage B or C is large enough: that is R2, as before.

The domain is smaller than "exponents in [-142, 201]", the range of the
paper, in one place: for `insphere` the paper's range allows `L` down to
-194, the domain only to -182. Below that, the product of an error-bound
constant and a tiny `permanent` is rounded in the subnormal range, which the
paper's analysis does not cover. Such inputs are decided by the first filter
under its guard or by the integer stage.

## 6. Every finite input is decided exactly

**Theorem 4.** For finite coordinates each predicate returns a finite value
with the sign of the determinant. For coordinates that are not all finite it
returns a NaN.

*Proof.* By cases, following the code. The integer stage
([integer-stage.md](integer-stage.md), section 7) returns `not_finite` if a
coordinate is not finite; `refused` only
if the input is in the floating-point domain (and, unless asked with
`prefer_floating_point`, wider than 317 bits); never `refused` if asked with
`always_exact`; otherwise the exact sign (R3).

`orient3d`, `incircle`, `insphere`:

1. `filter_certifies()` and the guard hold: `det` is returned. Theorem 1.
2. `filter_certifies()` holds, the guard does not: `*_guard_failed()` asks
   the integer stage with `prefer_floating_point`. A sign is returned as it
   is. `refused`: the input is in the floating-point domain, so stage A
   computed clean values (Theorem 3), its certification is the F∞
   certification (R2), and `det` is returned.
3. `filter_certifies()` does not hold: `*_after_filter()` asks the integer
   stage with the default request. A sign is returned as it is. `refused`:
   the input is finite, wider than 317 bits and in the floating-point
   domain, and `*adapt()` runs: the adaptive stages B, Bx and C of 1996
   (Theorem 3, R2), and behind them the wide tier of the integer stage,
   asked with `always_exact` (Theorem 3a, R3).

`orient2d`:

1. `errbound` inside the window and `|det| >= errbound`: `det`. Theorem 2.
2. Inside the window otherwise: `orient2dadapt()`. Stage B's estimate not
   finite: the integer stage with `always_exact` (the coordinates are finite
   by Theorem 2, part 1). Stages B, Bx, C: Theorem 2. Then the integer stage
   with the default request: a sign, or `refused`, and stage D runs on an
   input in the floating-point domain (Theorem 3, R2).
3. Outside the window, two zero products with a zero factor each: `det`, a
   zero (section 4).
4. Outside the window otherwise: `orient2d_outside_window()` asks the integer
   stage with `prefer_floating_point`: a sign, or `refused`: the input is in
   the floating-point domain, and the 1996 code runs as it is, first test
   included (Theorem 3, R2).

*Coordinates that are not finite.* A coordinate that is an infinity or a NaN
makes every difference it is part of an infinity or a NaN, and with it every
product and sum that depends on that difference. For `orient3d`, `incircle`
and `insphere`, every coordinate is part of a difference that is a factor in
`det`, so `det` is not finite and `filter_certifies()` is false;
`*_after_filter()` gets `not_finite` from the integer stage and returns NaN.
For `orient2d`, every coordinate is part of a difference that is a factor of
`detleft` or `detright`, so `detsum` and `errbound` are not finite: the
window fails (the bit pattern of +infinity or a NaN is above the ceiling's,
or has the sign bit set), `errbound` is not +0, and the integer stage returns
`not_finite`.

*Finite results.* Every returned value is `det` of a first test (finite by
Theorems 1 and 2, or a zero), a sign from the integer stage, or a value of a
1996 stage that the library has, inside the floating-point domain, where
nothing overflows. ∎

## 7. The wide tier, and the stack

The integer stage's tiers are instances of one template, `Tier<D>`, whose
proof ([integer-stage.md](integer-stage.md), sections 3 to 6) is for every
`D`: tier `D` holds every intermediate for widths up to `64 D - 3`. The wide
tier has storage for 33 limbs per difference and computes with the smallest
`D` that holds the width at hand (same document, section 3). The
largest width of a finite input is 2098 (highest set bit at most 2^1023,
lowest at least 2^-1074, `scale()`). `wide_tier = 33` gives
`64 * 33 - 3 = 2109 >= 2098`; 32 would give 2045. `static_assert`s check
both, and `tier_holds_every_intermediate(33, 2109)`.

The wide tier works on integers in fixed-size storage on the stack (it uses
as many of their limbs as the width needs); nothing is allocated on the heap
anywhere in the library. Its largest value is the `insphere` determinant,
`5 * 33` limbs (1320 bytes). The stack frames of the functions that evaluate
the wide tier's determinants, as the compilers report them
(`-fstack-usage`), in bytes:

| wide tier of | GCC 16 `-O3` | Apple clang `-O3` | GCC 16 `-O0` | Apple clang `-O0` |
|---|--:|--:|--:|--:|
| `orient2d` | 2,768 | 2,768 | 9,360 | 9,120 |
| `orient3d` | 6,592 | 6,560 | 28,000 | 27,648 |
| `incircle` | 10,288 | 10,272 | 31,056 | 31,504 |
| `insphere` | 17,264 | 17,296 | 78,896 | 84,800 |

(They were larger while every labelled intermediate was copied: at `-O3`,
3,360 to 21,360 bytes with GCC, 10% to 24% more, and 3,920 to 27,760 with
Apple clang, 42% to 83% more.) They are fixed: the code has no recursion and
no array whose size depends on the input. Below each of them there is one
frame of `mul_limbs` (its result is written to the caller's frame): 64 bytes
optimized, and unoptimized 448 with GCC and 272 with Apple clang. Above them
are the frames of the stage's entry functions and of the predicate. The
largest frame of an entry function, optimized, is that of `insphere` with
clang, 2,080 bytes (Apple clang) and 2,096 (LLVM 22), and that of `orient3d`
with GCC, 1,184 bytes.

Tiers 4 and 5 of the integer stage are functions of their own as well
(`OutOfLine<D>`), for the same reason. Their frames are smaller than the
wide tier's in every case, and they never run together with it: at most
3,408 bytes optimized (GCC, `insphere`, tier 5; Apple clang: 2,592) and at
most 32,224 unoptimized (Apple clang; GCC: 30,832). So they change none of
the worst cases below.

What that does to the library's worst-case stack use, which `insphere` sets.
Until issue #81 the largest frame of the library held the arrays of
`insphereexact()`, the stage D of 1996: about 214,000 bytes optimized
(with clang as a part of `insphere_after_filter()`, so on every call that
left the first filter) and 181,000 unoptimized. That function is gone, and
with it the second half of `incircleadapt()`, whose frame was 26 KB. What
is left, optimized (`-O3`; the numbers are Apple clang 21's, LLVM 22 has
the same and GCC 16 others where it says so):

- the largest frame is that of `insphereadapt()`, stages B, Bx and C of
  `insphere`: 33,152 bytes (GCC: 33,104; its 1996 arrays, of which `fin1`
  and the six it is summed from are 27 KB). It is a function of its own with every
  compiler, entered only by a call that the integer stage has refused;
- behind it the wide tier's determinant of `insphere`, 17,296 bytes, and
  those of `incircle` and `orient3d`; `incircleadapt()` is 3,728 bytes and
  `orient3dadapt()` 1,072 (GCC: 3,504 and 848), where they were 26,240 and
  4,624;
- `*adapt()` ends in a jump to `*_wide_tier()` (a tail call with these
  compilers), so the frame of the adaptive stages is released before the
  wide tier's is set up, and the deepest chain of `insphere` is the 33 KB of
  `insphereadapt()` with the few hundred bytes of the expansion routines
  below it. Counted as if every frame of the call graph stayed (which is
  what `library.budgets` does, and what an unoptimized build does), the
  chain below `shewchuk_insphere()` is 53,264 bytes with Apple clang, where
  it was 233,312.
- Unoptimized (`-O0`), the largest frame is now the wide tier's determinant
  of `insphere`, 84,800 bytes with Apple clang and 78,896 with GCC, and
  `insphereadapt()` is 33,584 and 33,344; the chain through both is about
  120 KB, where the exact stage alone took 181 KB.

These numbers are measurements of three compilers on one target, not a
guarantee for every compiler; the wide tier's functions are never inlined
into the fast tiers (`SHEWCHUK_INTEGER_STAGE_NOINLINE`), so its frames are
paid only by calls that reach it. To measure them, compile the library's
translation unit with its flags and `-fstack-usage`, and read the `.su` file
the compiler writes next to the object (`-O0` in place of `-O3 -DNDEBUG` for
the unoptimized numbers):

```sh
c++ -std=c++20 -O3 -DNDEBUG -fno-fast-math -ffp-contract=off -Iinclude \
    -fstack-usage -c src/predicates.cpp
```

The determinant of the wide tier is the function `Tier<33>::<predicate>`, or
`wide_<predicate>` where the compiler made the first a part of the second
(clang at `-O3`).

The wide tier is slower per limb than the fast tiers: its loops have
run-time bounds and the multiplication is the schoolbook one. What a call
costs depends on the width. On an Apple M4 (Apple clang, wall clock, one
repeated point, so that no filter decides): with exponents from the whole
range (integers of up to 10560 bits) about 0.8 µs (`orient2d`), 6.7 µs
(`orient3d`), 10 µs (`incircle`) and 42 µs (`insphere`), where the
tier computed with all 33 limbs before it chose their number: 1.6, 9.3, 17.6
and 54 µs; with exponents from 2^210 to 2^800 (about 640 bits wide, ten or
eleven limbs per difference) about 0.15, 0.9, 1.3 and 5 µs. (Those were
measured while every labelled intermediate was still copied; without the
copies the wide tier takes up to 15% fewer cycles with clang and 14% to 33%
fewer with GCC on the `sliver_shifted` workloads of
[benchmarking.md](../benchmarking.md), which measure it in CPU cycles: about
460, 2,000, 3,200 and 9,500 cycles per call with six limbs per difference.)

It is reached only by inputs that are wider than 317 bits and not decided
by the first filter under its guard: outside the floating-point domain all
of them, and inside it those of `orient3d`, `incircle` and `insphere` that
their stages B, Bx and C do not decide either (section 5), with at most 8,
7 and 7 limbs.

## 8. Inputs inside the range of the 1996 paper

For inputs whose coordinates are zero or have exponents in [-142, 201], the
library takes the decisions it took before this change and returns the same
values, with these exceptions, none of which changes a sign:

- **Route only, same value.** A call whose first filter certifies but whose
  guard fails goes through `*_guard_failed()`, which finds the input in the
  floating-point domain and returns the filter's `det` (case 2 of Theorem
  4). On the test corpus this happens only for `insphere`, in two kinds of
  case: every coordinate is below 2^-100 in magnitude, where `errbound` can
  be below the guard's floor 2^-683; and coordinates that span more than 253
  bits, where the cube of the guard's bound on the differences can exceed
  `errbound`. `orient2d` with two zero products leaves the first test by its
  own branch and returns the same zero.
- **Different value, same sign.** `insphere` with a coordinate whose lowest
  set bit is below 2^-182 (possible in the paper's range, which goes down to
  2^-194): outside the floating-point domain, so a call the first filter
  does not return under its guard is decided by the integer stage, which
  returns -1, 0 or +1 where a 1996 stage would have returned an estimate of
  the determinant.
- **Different value, same sign, since issue #81.** `orient3d`, `incircle`
  and `insphere` with coordinates more than 317 bits wide, on a call that
  the 1996 code decides in its stage D: the wide tier of the integer stage
  decides it and returns -1, 0 or +1, where stage D returned the largest
  component of the determinant's expansion. On a call that the 1996 code
  decides in stage B, Bx or C the value is the 1996 code's, as before.

The test corpus is inside the paper's range. The recorded hash of the
reference's values is what it was. The recorded hash of the library's values
changed once for the last exception, and for nothing else: 37,855 of the
920,000 cases of the quick corpus (758,406 of the 18.4 million of the deep
corpus) are such calls, every other value has the bits it had, and the sign
of every one of them is the oracle's ([testing.md](../testing.md)).

## 9. What is not claimed

- Nothing about inputs with a coordinate that is not finite beyond "the
  result is a NaN" (and, for the sign-returning functions,
  `SHEWCHUK_SIGN_NOT_FINITE`: ledger, "The two return-value contracts").
- Nothing about the magnitude of a result. Outside the floating-point domain
  the integer stage decides more calls than before, and those return -1, 0
  or +1.
- The claim needs R1: the library's translation unit compiled as the project
  compiles it, round-to-nearest, no flush-to-zero. The guard itself does not
  depend on any of that (it compares integers), but the values it guards do.
- The guard is sufficient, not necessary: it sends calls to the slower exact
  path that the first filter would have decided correctly.

## 10. Proved, tested, and what mutation showed

| Statement | Status |
|---|---|
| Lemmas of section 2; Theorems 1, 2, 4 | proved here, from R1 to R3 |
| The control exponents, floors and powers of the guards | derived by `constexpr` code that mirrors the lemmas, tied to the constants by `static_assert` |
| Theorem 3, underflow | proved from R4; R4 by inspection |
| R2 for stage D of `orient2d`: the last component of its expansion has the sign of the determinant | proved in [fast-expansion-sum.md](fast-expansion-sum.md), from R1 and the exactness of `Fast_Two_Sum`, `Two_Sum` and `Two_Product` (the paper's Theorems 6, 7 and 18) |
| Theorem 3, overflow | the paper's statement, with the bound it rests on |
| The wide tier | [integer-stage.md](integer-stage.md), generic in the number of limbs |

What the tests add (`library.input_domain`, see [testing.md](../testing.md)):

- the exact sign, against the oracle, on a few hundred thousand finite
  inputs from outside the 1996 domain in seven families (rescaled corpus
  slices at every exponent up to both ends of the format, per-axis
  rescaling, exact cancellation at extreme exponents, subnormal coordinates,
  the whole exponent range mixed, and for `insphere` one of the points `a`
  to `d` far from the other four), on all of which the pristine 1996 code
  and the library without guard and integer stage are caught failing;
- every route of section 6 is taken, and on every call the route is one the
  proof allows;
- at the corners of the floating-point domain, no call decided by a
  floating-point stage raises the underflow or overflow exception flag
  (evidence for R4 and for the overflow half of Theorem 3), while the same
  check does fire far outside the domain.

**A sign test cannot validate a threshold.** Mutants of the guard and of the
routing, each built and run against the tests that could notice. "Wrong
results" means that `library.input_domain` or `library.orient2d_first_test`
saw the mutant return a wrong sign, or a NaN or an infinity for a finite
input, in the quick tier. The table was made by hand. The mutants are now
entries of `tools/mutants.json` (all but the floors lowered to 2^-1021: the
list has them at 2^-1022), and [mutation.md](../mutation.md) has what a run
of the whole quick tier makes of each of them and of some 170 others.
Three rows said something else than that run and were wrong; they are
corrected here, each split in two (the lift test of `insphere`, the floor of
the `insphere` guard, the wide tier with 32 limbs).

| Mutant | Wrong results seen | What else fails |
|---|---|---|
| guard removed from the first filter of `orient3d`, `incircle`, `insphere` (1996 test, finite `det`) | **yes** | |
| the coordinate test dropped from the guard of `orient3d` and `incircle` (floor kept, i.e. `D = 1`) | **yes** (spikes) | |
| the test of the lifted coordinates dropped from the guard of `insphere` (floor kept, i.e. `D = 1`) | **yes**, since `library.input_domain` has its family with one point far away, which was added later (issue #89); before that **no** in the quick tier and **yes** in the deep tier (the larger sample of the spikes) | in the quick tier, other tests that were added later: a relation between two results of `insphere` is violated (`library.metamorphic.insphere`), on three seeds of the fuzz target the first filter is trusted beyond its error bound (`fuzz.seed_corpus`), and the guard holds for lifted coordinates beyond the limit of the theorem (`library.filter_guard`, below) |
| `orient3d`'s guard reads the x coordinates instead of z | **yes** (spikes) | |
| `det` not required to be finite in the first filter | **yes** (NaN for finite input) | |
| `orient2d`: window removed (any finite error bound) | **yes** | |
| `orient2d`: two zero products trusted without a zero factor | **yes** | route check |
| `orient2d` stage B: estimate not tested for NaN | **yes** (NaN for finite input) | |
| floating-point domain: every input counts as inside | **yes** | route check |
| floating-point domain: largest exponent 210 or 260 instead of 201 | **yes** (not finite) when the table was made; **no** since issue #81 | route check. (The wrong results came out of stage D of `orient3d`, `incircle` and `insphere`, whose expansions had overflowed. Stages B and C certify nothing on an estimate that is a NaN, and the wide tier behind them is exact for any exponents. That is what the inputs of these tests do; an estimate that overflowed to an infinity would still be certified, so this is no argument for a wider domain) |
| floating-point domain: `d L >= -1200` instead of -914 | **yes** | route check |
| wide tier replaced by tier 3 | **yes** | |
| wide tier with 32 limbs in place of 33 | **yes**, or a crash before a test sees one | the mutant writes past its storage, so what it returns is not a property of the mutant: which tests see a wrong sign and which die depends on the build and has changed with the code around it ([mutation.md](../mutation.md)) |
| floors of the guards of `orient3d` and `incircle` lowered by 100 (2^-953, 2^-952) | **no** | in these two tests only a count: fewer than 100 "rechecked" calls of the predicate. Tests that were added later fail as well: `fuzz.seed_corpus`, in which no seed takes the route of the recheck any more, and `library.filter_guard` (below) |
| floor of the guard of `insphere` lowered by 100 (2^-783) | **no** | nothing in these two tests: 173 calls of `insphere` are still rechecked (339 with the true floor), and 100 are required. Tests that were added later fail: seeds of the fuzz target take another route, so that one route its corpus must reach has no seed then (the wide tier with 6 limbs) and no seed that the guard stopped ends in a fast tier outside the floating-point domain, which the corpus also requires (`fuzz.seed_corpus`); and `library.filter_guard` (below) |
| floors lowered to 2^-1021, and to 2^-1022 | **no** | the same count (and, for the three mutants at 2^-1022 that the list has, the tests that were added later) |
| `orient2d` window floor 2^-800, 2^-1000 or 2^-1022 instead of 2^-600 | **no** | the route check of `library.orient2d_first_test`, which restates the window; for the last two also a count |
| `orient2d` window ceiling 2^1024 instead of 2^950 | **no** | the same route check |
| floating-point domain: `d L >= -1074` instead of -914 (no margin for the error-bound constants) | **no** | the route check against the independent statement of the domain in `tests/width.h` |
| `orient3d`, `incircle`, `insphere` behind stage C: the handoff to the wide tier dropped (the estimate of stage C is returned although its bound did not certify it); the wide tier given two points exchanged; the integer stage asked with a request that it refuses | **yes** | (added with issue #81; these rows are from the run of the whole list, not from the table made by hand) |
| the same three: stages B, Bx and C skipped, the wide tier asked as soon as the integer stage declines | **no** (the wide tier is exact) | the value and the stage of every such call are compared with the 1996 code's: `library.stages`, `differential.library`, `differential.library_expansion_only`, `library.input_domain`, `fuzz.seed_corpus` |
| the wide tier behind stage C wrong only for coordinates below those of the corpus (2^-200, 2^-150) | **yes** | seen by `library.input_domain` (its family of slivers up to the widest width of each domain), by the metamorphic tests and by `library.filter_soundness`; by no test of the corpus, which has no such case, and by no seed of the fuzz target |
| `insphere` behind stage C: a tier compiled for six limbs in the place of the wide tier (right up to 381 bits; the domain admits 384) | **yes**, at 383 and 384 bits only | seen by `library.input_domain` (the family at the edge of the domain of `insphere`: 294 wrong signs in its quick tier) and by the two seeds of the fuzz target for that route. By no test of the corpus, which has six limbs only. Until the review of the change of issue #81 it was seen by no test at all: the family ended at 376 bits, and the proof, the tests and a comment in the source said that six limbs were all that could arrive |
| the array of stage B's expansion one component too small (`orient3d`, `incircle`) | **no** | nothing: no input of the tests fills the array. Does not compile (the `static_assert` on the capacities) |

So the tests have teeth where a mechanism is missing or misdirected: every
part of the guard and of the routing is needed for the suite to pass (the
lift test of `insphere` for the family of `library.input_domain` with one
point far away, which was added for it later, for the deep tier of that
test and, in the quick tier, for three more tests that were added later).
They have none
for the *values* of the thresholds. Guard floors more than 160 binary
orders of magnitude lower than the proved ones, down to the smallest floor
the bit arithmetic allows, still return the exact sign on every case
tried; so do a window floor at 2^-1022, a window without a ceiling, and a
domain without the margin for the error-bound constants. Those mutants fail
only because the tests count how often each route is taken, or compare the
route, or the guard itself, with their own copy of the constant, or require
a seed for a route:
that pins the constants, it does not justify them. And a count sees only
what moves it far enough: the floor of the `insphere` guard lowered by 100
moves no count of these tests below its threshold.

One test, added later, is not about inputs of the predicates at all.
`library.filter_guard` calls `holds()` and `holds_for_squares()` directly
and compares what they return with step 2 of Theorem 1, stated on the
exponents of the doubles: the guard is not true below the floor of the
table of section 3, not true with a coordinate at or beyond 2^(j - 1) or a
lifted coordinate at or beyond 2^(2j - 1), and true wherever the header
says it is. That ties the code that applies the guard at run time, which no
`static_assert` evaluates, to the statement that the proof is about, as
`tests/width.h` does for the domain and the tiers. Every mutant of a
floor of these three guards, of a power of D or of the limit for the
coordinates fails it, the lowered floors of the three guards in the table
above included, and so do the two mutants that
allow the coordinates one binade more than the theorem does, for which
nobody has an input of a predicate ([mutation.md](../mutation.md)). The
test restates the floors and the powers; like the counts, that pins them
and does not justify them.

That is expected. The derivation is deliberately pessimistic in one place:
Lemma S charges a factor 2^56 for every addition that follows an unclean
value, as if every such addition had a clean operand just too small to
absorb it. An input that realizes that worst case at several additions at
once is hard to construct, and neither random nor structured testing found
one. The values of the thresholds are therefore justified by the proof
alone.

The `static_assert`s make the proof and the constants move together: a floor
below the derived control, a window that is too wide, a wide tier that is
too narrow or a domain that the tests' independent statement does not match
does not compile; the mutants above had those assertions removed.
