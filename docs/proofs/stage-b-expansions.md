# Stage B of orient3d, incircle and insphere: what is proved about its estimate, and what is only checked

Code: `orient3dadapt()`, `incircleadapt()` and `insphereadapt()` in
[`src/predicates.cpp`](../../src/predicates.cpp) (stage B: the expansion
`fin1`, its estimate `det`, `errbound = <predicate>errboundB * permanent`),
the constants in [`src/constants.h`](../../src/constants.h). The test that
checks every statement of this page on every evaluation:
[`tests/test_forced_stages.cpp`](../../tests/test_forced_stages.cpp)
(`library.forced_stages.<predicate>`). Ledger:
[`docs/exactness.md`](../exactness.md), "Stages".

This page is not a proof of the claim that stage B rests on. It says how far
a proof gets, where it stops, and what is checked in its place. Read section
1 for the result.

## 1. The claim, and the result

Let the coordinates be finite and inside the floating-point domain
([input-domain.md](input-domain.md), section 5), `d` the degree of the
determinant (3, 4, 5), `D` the determinant, `det` the estimate that stage B
computes and `errbound` its error bound. ε = 2^-53. The library returns
`det` from stage B if `|det| >= errbound`. What that rests on is

    (C)   |det - D| <= errbound + 2ε max(0, |det| - errbound),

the claim of the ledger for stage B, in the form in which
[stage-b-estimate.md](stage-b-estimate.md) proves it for `orient2d`. For
these three predicates (C) is **the paper's bound, taken over and checked,
and not derived**:

| | status |
|---|---|
| (C) on every evaluation of stage B that the suite makes: the shipped flow on the corpus, the sliver families and the constructed inputs, and stage B forced onto every case of the corpus | checked, with the determinant computed exactly. No violation. The largest share of its bound that an evaluation needs is in [testing.md](../testing.md) |
| `det` has the sign of `D` whenever `\|det\| >= (1 + kε) errbound`, with `k` = 1 for `orient3d` and `incircle` and `k` = 4 for `insphere` | proved in section 4, **for an expansion of the shape (S)** of section 3 |
| the expansion that stage B sums has the shape (S) | for `orient3d` and `incircle`: **proved** since issue #153, by Theorem A of [fast-expansion-sum.md](fast-expansion-sum.md) (FAST-EXPANSION-SUM of two expansions of the shape (S) has that shape) and the paper's Theorem 19 for the scalings of the 2 x 2 minors, which are nonadjacent (inherited). For `insphere`, which scales sums: **observed** on every evaluation of the suite, not proved. The statement of the paper in this place, Theorem 13, does not hold as it is printed (section 2) |
| `det` has the sign of `D` when `errbound <= \|det\| < (1 + kε) errbound` | not proved. For `orient3d` and `incircle` that interval holds one double, `errbound` itself: an estimate that equals its bound, bit for bit. For `insphere` it holds `errbound` and at most the three doubles above it. The test counts such decisions and has a constructed input for the tie of each predicate. With stage B forced onto every case there is none in the quick corpus, and in the deep corpus there are 6 among the 1,682,704 decisions of stage B of `orient3d` and 52 among the 2,103,828 of `incircle` (the corpus has cases at the thresholds of the stages); the claim (C) holds on them |

So a wrong sign from stage B would need an estimate that is within a few
units in the last place of its bound, or, for `insphere`, an expansion that
is not of the shape (S). Neither has been seen. The second is excluded for
`orient3d` and `incircle` by a proof that rests on the paper's Theorem 19
(inherited: read, no gap found in its argument for nonadjacent operands,
not proved here; the paper's neighbouring statement about the same
routine, Corollary 22, is false as printed: section 2); the first is
excluded for none of the three.

The interval is narrow because the constants have little room: of the 28,
48 and 72 in `(3 + 28ε)ε`, `(4 + 48ε)ε` and `(5 + 72ε)ε`, the count of
section 4 uses 21, 38 and 75 for the rounding of the differences and of the
permanent, before the rounding of the estimate is counted at all. For
`insphere` that is more than the constant has. That is a count of worst
cases that cannot all occur together (section 5), not an input.

## 2. What the paper says about the expansion, and what is true of it

Stage B computes the determinant of the *rounded* coordinate differences as
an expansion: 2 x 2 minors by `Two_Product` and `Two_Two_Diff`, scaled by
`scale_expansion_zeroelim`, summed by `fast_expansion_sum_zeroelim`. Call its
value `B`. The paper's theorems about the three operations (long version,
"Adaptive Precision Floating-Point Arithmetic and Fast Robust Geometric
Predicates", 1996; the numbers are those of that version):

| | |
|---|---|
| Theorem 12 | EXPANSION-SUM of two nonadjacent expansions is nonadjacent (round-to-even). `Two_Two_Diff` is EXPANSION-SUM ([stage-b-estimate.md](stage-b-estimate.md), section 4) |
| Theorem 19 | SCALE-EXPANSION of a nonoverlapping expansion in order of increasing magnitude is one, with the scaled value; nonadjacent if its operand is (round-to-even) |
| Corollary 22 | SCALE-EXPANSION of a strongly nonoverlapping expansion is strongly nonoverlapping (round-to-even). **Does not hold as printed either** (below) |
| Theorem 13 | FAST-EXPANSION-SUM of two strongly nonoverlapping expansions in order of increasing magnitude is strongly nonoverlapping, in that order, and its value is their sum (round-to-even) |

The definitions: two values *overlap* if the lowest set bit of neither is
above the highest set bit of the other; they are *adjacent* if they overlap,
or one overlaps twice the other; an expansion is *nonoverlapping*
(*nonadjacent*) if no two of its components overlap (are adjacent), and
*strongly nonoverlapping* if no two components overlap, no component is
adjacent to two others, and "any pair of adjacent components have the
property that both components can be expressed with a one-bit significand
(that is, both are powers of two)".

By these four statements, if they held, the expansion `fin1` of stage B
would be strongly nonoverlapping, in order of increasing magnitude, and add
up to `B`.

**Theorem 13 does not hold as printed.** Its conclusion "strongly
nonoverlapping" fails for two nonadjacent operands, in the smallest format
the theorem admits and in binary64:

- with 4 significand bits: `e` = 10110, `f` = -1 + -10000 (binary; both
  nonadjacent). The algorithm merges them into -1, -10000, 10110, adds
  -10000 and -1 to -10001, which is a tie and rounds to the even -10000 with
  the roundoff -1, and then adds 10110, exactly: the result is the
  expansion -1, 0, 110. Its components -1 and 110 are adjacent, and 110 is
  not a power of two;
- in binary64, the same with 53 bits: `e` = 2^53 + 6, `f` = -1 + -2^53 give
  -1 and 6. `library.forced_stages.orient3d` calls the library's routine on
  it;
- in the predicates: stage B of `orient3d` on the case

      a = (0x1.661747ec2b1d8p-1, 0x1.001ba008b36dp-4, 0x1.bda38a790169p-1)
      b = (0x1.a4ec0d34d887p-3, -0x1.11ac3c23767a4p-1, 0x1.64b3a1848cf4p-3)
      c = (-0x1.5be5eba01008cp-1, 0x1.1592311f1667p-4, -0x1.4a51212802cc6p-1)
      d = (-0x1.746a8ca5c8f74p-1, -0x1.859b2ba57762ap-1, 0x1.8984a808642c8p-3)

  of the corpus (`orient3d/uniform`) adds the nonadjacent expansions `abdet`
  (5 components) and `cdet` (3) to `fin1` = -0x1.fb044dbf1ep-115, -0x1p-109,
  0x1.4253b5d144fdcp-58, 0x1.d20fd828ed94fp-1, whose second and third
  components are adjacent (bits 2^-109 and 2^-108), and the third has 51
  bits. With stage B forced onto every case, 43 of the 225,000 expansions
  of `orient3d` in the quick corpus are of that kind, 106 of 235,000 of
  `incircle` and 156 of 225,000 of `insphere`.

In each of them the roundoff of one addition is a single bit (a tie), the
next addition cancels and is exact, so that its roundoff is zero, and the
bit above the first roundoff stays in the running sum, which comes out
later as a component of many bits. The proof of the theorem takes two
adjacent components for the roundoffs of two successive additions.

**Corollary 22 does not hold as printed either** (found with issue #153).
The strongly nonoverlapping expansion `1 + 2^-51, 2^51, -2^52`, whose last
two components are adjacent powers of two, scaled by `2^53 - 3`: the
product with the first component rounds to 2^53 with the roundoff
`1 - 3 · 2^-51`; adding `2^51 (2^53 - 3)` to it is a tie that rounds to the
even 2^104 with the roundoff 2^51; adding `-2^52 (2^53 - 3)` is exact, with
a zero roundoff, and leaves `-(2^53 - 6) 2^51`. The routine returns

    0x1.ffffffffffff4p-1,  0x1p+51,  -0x1.ffffffffffffap+103,

whose last two components are adjacent (2^51 and a lowest bit of 2^52), and
the last has 52 bits. With four bits: `101, 10000, -100000` times `1101`
gives `1, 10000, -10100000`. The paper's proof takes the component that is
adjacent to the roundoff of the first of two adjacent powers of two for the
roundoff of the second; when that roundoff is zero the bit comes out later,
in a component of many bits. The result has the shape (S) of section 3.
`library.orient2d_stage_d` calls the library's routine on the 53-bit
instance.

What this changes, and what it does not:

- **The value is not in question.** That the components add up to the sum of
  the operands follows from the exactness of `Two_Sum`, `Fast_Two_Sum` and
  `Two_Product` (the paper's Theorems 6, 7 and 18), whatever shape the
  expansions have, as long as the larger operand of each `Fast_Two_Sum` is
  the larger one. The test compares the sum of the components of `fin1`
  with the determinant of the rounded differences, both in exact
  arithmetic, on every evaluation.
- **No result of the library is known to be wrong.** Every sign and every
  value that the suite checks is what it was.
- **The inherited proof no longer closes.** Theorem 13, Theorem 19 and
  Corollary 22 need operands that are strongly nonoverlapping (or
  nonadjacent, or nonoverlapping in order), and each is used on the result
  of a FAST-EXPANSION-SUM: `fin1` of `orient3d` and `incircle` is a sum of a
  sum, `temp48` of `insphere` is a scaled sum, stage D of `orient2d` adds to
  a sum twice. Where the first result is not strongly nonoverlapping, the
  paper has no statement about the second.
- **The sums are proved again; the scalings of sums are not.** The shape
  (S) below, which is weaker than "strongly nonoverlapping", is preserved
  by FAST-EXPANSION-SUM: Theorem A of
  [fast-expansion-sum.md](fast-expansion-sum.md) (issue #153). That closes
  stage D of `orient2d`, whose returned value is the largest component of
  such a sum of sums (its sign is proved there, Theorem B), and it gives
  the shape (S) for `fin1` of `orient3d` and of `incircle`, whose sums add
  scalings of nonadjacent expansions (nonadjacent by Theorem 19, which is
  inherited: read, no gap found, not proved here). Whether SCALE-EXPANSION
  of an expansion of the shape (S) has that shape is not known to this
  repository (issue #157): `temp48` of `insphere` is such a scaling, and
  Corollary 22, the paper's statement for it, is the one that fails above.
  (In formats of 4 and 5 bits every scaling of an expansion of the shape
  (S) with up to three components in a window of nine positions, by every
  odd multiplier of the format, has the shape (S), and every scaling of a
  nonadjacent one is nonadjacent: 64,944 and 163,936 scalings, by a program
  outside the repository. The review of the change reports the second of
  these from a program of its own, in formats of 4, 5 and 6 bits: 805,424
  scalings of nonadjacent expansions, every result nonadjacent. Both are
  observations.)

## 3. Lemma S: the sum of an expansion from its smallest component

`top(x)` is the power of two with `top(x) <= |x| < 2 top(x)`, `low(x)` the
value of the lowest set bit of `x`, and (F) is the bound of
[stage-b-estimate.md](stage-b-estimate.md), section 2: if `2^k <= |x| <=
2^(k+1)` then `|fl(x) - x| <= ε 2^k`. Arithmetic is that of an unbounded
exponent range (Theorem 3 of [input-domain.md](input-domain.md) gives it
inside the floating-point domain).

**The shape (S).** Nonzero doubles `f_1, ..., f_n` with `|f_1| < ... <
|f_n|`, no two of them overlapping, such that whenever two of them are
adjacent, the smaller one is a power of two and is not adjacent to a
component below it.

(S) is the paper's "strongly nonoverlapping" with "both are powers of two"
weakened to "the smaller is". The expansions of section 2 have it, and the
sum of two expansions that have it has it
([fast-expansion-sum.md](fast-expansion-sum.md), Theorem A).

For `i < j`, nonoverlapping components have `top(f_i) <= low(f_j) / 2`, with
equality exactly if they are adjacent, and then `j = i + 1` (a component
between them would have its bits between `top(f_i)` and `low(f_j)`). Write
`t_i = top(f_i)`, `l_i = low(f_i)`. So `t_(i-1) <= l_i / 4` if `f_(i-1)` and
`f_i` are not adjacent, and if they are: `t_(i-1) = l_i / 2`, `f_(i-1) = ±
t_(i-1)`, and `t_(i-2) <= t_(i-1) / 4`.

**Lemma S.** Let `f_1, ..., f_n` have the shape (S), `Q_1 = f_1`, `Q_i =
fl(Q_(i-1) + f_i)` and `S = f_1 + ... + f_n`. Then `Q_n` is not zero and

    |Q_n - S| <= (20/7) ε |Q_n|.

*Proof.* Let `x_i = Q_(i-1) + f_i` and `ρ_i = Q_i - x_i`, so that `Q_n - S =
ρ_2 + ... + ρ_n`.

(a) *`|Q_i| <= 2 t_i` for every `i`; `|x_i| >= t_i / 2` if `f_(i-1)` and
`f_i` are not adjacent (or `i` = 1); and if they are adjacent, `|Q_(i-1)| <=
(3/2) t_(i-1)` and `|x_i| >= t_i / 4`.* By induction. Not adjacent:
`|Q_(i-1)| <= 2 t_(i-1) <= l_i / 2` and `t_i <= |f_i| <= 2 t_i - l_i`, so
`t_i / 2 <= |x_i| < 2 t_i`. Adjacent: `f_(i-1) = ± t_(i-1)` is not adjacent
to `f_(i-2)`, so `|Q_(i-2)| <= 2 t_(i-2) <= t_(i-1) / 2` and `t_(i-1) / 2 <=
|x_(i-1)| <= (3/2) t_(i-1)`, and `Q_(i-1)` lies between the same two doubles.
Then `|Q_(i-1)| <= (3/4) l_i`. If `f_i` is a power of two, `l_i = t_i` and
`t_i / 4 <= |x_i| <= (7/4) t_i`. If it is not, `t_i + l_i <= |f_i| <= 2 t_i -
l_i`, so `t_i < |x_i| < 2 t_i`. Rounding is monotonic and `2 t_i` is a
double.

(b) *`|ρ_i| <= ε t_i`, and `<= ε t_i / 2` if `|x_i| < t_i`*, by (a) and (F).

(c) *`t_1 + ... + t_(i-1) <= (3/7) t_i` if `f_(i-1)` and `f_i` are not
adjacent, and `<= (5/7) t_i` if they are.* By induction: not adjacent, the
sum is at most `t_(i-1) (1 + 5/7) <= (12/7) t_i / 4`; adjacent, `f_(i-2)`
and `f_(i-1)` are not, and the sum is at most `t_(i-1) (1 + 3/7) = (10/7)
t_i / 2`.

(d) *The last addition.* If `f_(n-1)` and `f_n` are not adjacent, the
earlier errors are at most `(3/7) ε t_n` by (b) and (c). With `|x_n| >= t_n`:
`|Q_n| >= t_n` and the total is at most `(10/7) ε |Q_n|`. With `|x_n| <
t_n`: `|ρ_n| <= ε t_n / 2`, `|Q_n| >= t_n / 2`, total at most `(13/7) ε
|Q_n|`.

If they are adjacent, let `τ = t_(n-1)`, so that `l_n = 2τ`; the errors
before `ρ_(n-1)` are at most `(3/7) ε τ`, and `τ/2 <= |Q_(n-1)| <= (3/2) τ`.

- `f_n` is not a power of two: `t_n >= 4τ`, `|x_n| > t_n`, `|Q_n| >= t_n`,
  and the total is at most `ε t_n (1 + 1/4 + 3/28) = (19/14) ε |Q_n|`.
- `f_n = ± 2τ` with the sign of `Q_(n-1)`: `|x_n| >= (5/2) τ`, `|ρ_n| <= 2 ε
  τ`, total at most `(24/7) ε τ <= (48/35) ε |Q_n|`.
- `f_n = ± 2τ` with the other sign, and `|Q_(n-1)| >= τ`: then `2τ` and
  `|Q_(n-1)|` are within a factor of two of each other, their difference is
  a double, `ρ_n = 0` and `|Q_n| = 2τ - |Q_(n-1)| >= τ / 2`. The total is at
  most `ε τ (1 + 3/7) <= (20/7) ε |Q_n|`.
- the same with `|Q_(n-1)| < τ`: then `|x_(n-1)| < τ`, `|ρ_(n-1)| <= ε τ /
  2`, `τ < |x_n| <= (3/2) τ`, `|ρ_n| <= ε τ`, `|Q_n| >= τ`, total at most
  `(27/14) ε |Q_n|`. ∎

**The paper's remark is not true of such an expansion.** Section 2.7 of the
paper says of the sum from the smallest component that "the result errs by
less than one ulp", which is `2ε |Q_n|` at most. The components

    2^-108 - 2^-55,   2^-1 - 2^-53,   1,   -2

are strongly nonoverlapping (the last two are adjacent powers of two). Their
sum from the first is -2^-1 (the third addition is a tie), their value is
-2^-1 - 2^-53 - 2^-55 + 2^-108, and the difference is `(2.5 - 2^-54) ε`
times the sum: a unit and a quarter in the last place. So the constant of
the lemma is between 2.5 and 20/7, and `2ε`, which (C) has, cannot be
derived from the shape of the expansion alone. (In formats of 4 and of 5
significand bits, every expansion of the shape (S) with up to four
components and bits in a range of 12 and 13 positions was summed, 93,851
and 283,707 expansions: the largest value is 5/2 in both. That was a script
outside the repository, not a test of it.) On the expansions that stage B
computes, the largest value seen is `1.5 ε |det|`.

## 4. From the lemma to the sign

Let `P` be the permanent of the rounded differences: the sum of the
magnitudes of the terms of `B`, in exact arithmetic.

(i) *`|B - D| <= ((1 + ε)^d - 1) P`.* Each exact difference is the rounded
one times `1 + δ` with `|δ| <= ε` (F), every term of the determinant is a
product of `d` differences, and `B` is the same sum of products of the
rounded ones.

(ii) *`c P <= (1 + ε)^(m+1) errbound`*, with `c` the constant of stage B
and `m` the largest number of rounded operations on the way from a term of
`P` to the `permanent` that the first filter computes: by (F), `|x| <= (1 +
ε) |fl(x)|` for each of them and for the product `c * permanent`.

| | `d` | `c` | the rounded operations | `m + 1` |
|---|--:|---|---|--:|
| `orient3d` | 3 | (3 + 28ε) ε | a product of two differences, the sum of two of them, the factor z, the sum of three terms (2) | 6 |
| `incircle` | 4 | (4 + 48ε) ε | the product, the sum, the lift (its squares and their sum: 2), the factor of the lift, the sum of three terms (2) | 8 |
| `insphere` | 5 | (5 + 72ε) ε | the product, the sum, the factor z, the sum of three (2), the lift (3), its factor, the sum of four terms (3) | 13 |

(iii) By (i) and (ii), `|B - D| <= γ errbound` with `γ = ((1 + ε)^d - 1) (1 +
ε)^(m+1) / c`. To first order γ is `(3 + 21ε) / (3 + 28ε)`, `(4 + 38ε) / (4 +
48ε)` and `(5 + 75ε) / (5 + 72ε)`: about `1 - (7/3) ε`, `1 - (5/2) ε` and `1 +
(3/5) ε`.

(iv) If the expansion has the shape (S), Lemma S gives `|det - B| <= (20/7)
ε |det|`, so

    |det - D| <= (20/7) ε |det| + γ errbound.

If `|det| >= (1 + kε) errbound`, the right side is below `|det|` as soon as
`γ < (1 - (20/7) ε)(1 + kε)`, which holds for `k` = 1, 1 and 4: to first
order the right side is `1 - (13/7) ε`, `1 - (13/7) ε` and `1 + (8/7) ε`
against the `1 - (7/3) ε`, `1 - (5/2) ε` and `1 + (3/5) ε` of γ, and with
ε = 2^-53 the inequality between the two rational numbers was evaluated
exactly for each predicate (the smallest `k` for which it holds is between
1/2 and 5/8, between 1/4 and 3/8, and between 27/8 and 7/2). Then `det` and
`D` have the same sign and neither is zero. ∎

The doubles from `errbound` up are more than `ε errbound` apart, so `[errbound,
(1 + ε) errbound)` holds `errbound` alone, and `[errbound, (1 + 4ε)
errbound)` at most four doubles.

## 5. Why the count overstates, and why that is not a proof

(ii) lets every rounded operation lose `ε` of its result, and (i) lets every
difference be off by `ε` of itself, in every term at once. A difference is
off by `ε` of itself only if it is rounded to a power of two, or a few
units in the last place above one: with a significand of `1 + 2jε` the
leading part of the error is smaller by `2jε²` per difference, and the
whole surplus of the count over the constant is 13 of those units for
`insphere`. But the product of two powers of two is exact, and so is the
product of a power of two and anything: with the differences of the largest
terms rounded to powers of two, the multiplications among the rounded
operations lose nothing, and what is left of the count (the additions) is
below the constants. That argument is about the largest terms only, and it
is not made rigorous here: between "a power of two" and "any significand"
there is a trade that would have to be bounded. So (C) stays the paper's.

## 6. What the test checks, on every evaluation of stage B

`library.forced_stages.<predicate>` keeps the expansion that stage B summed
and checks, without rounding:

| | | a failure would mean |
|---|---|---|
| (E1) | the components are in order of increasing magnitude and have the shape (S) | the premise of Lemma S does not hold for an input: the derivation does not cover it. For `orient3d` and `incircle`, where the shape is proved: Theorem A of [fast-expansion-sum.md](fast-expansion-sum.md) or the paper's Theorem 19 is wrong for an input |
| (E2) | the components add up to `B`, the determinant of the rounded differences; `det` is their sum in double arithmetic from the first | the expansion routines do not compute what section 2 says |
| (E3) | `7 \|det - B\| <= 20 ε \|det\|` | Lemma S is wrong |
| (E4) | (i) and (ii) of section 4 | the count of the rounded operations is wrong |
| (C) | the claim, with the exact determinant | **a finding about the 1996 bound** |

and it reports, without requiring anything: the largest `|det - B| / (ε
|det|)`, how many expansions are not nonadjacent and how many of those are
not strongly nonoverlapping (the test requires that there are some on the
corpus: the statement of section 2 is pinned), and how many decisions of
stage B fall into the interval that section 4 leaves open.
[testing.md](../testing.md) has the numbers.
