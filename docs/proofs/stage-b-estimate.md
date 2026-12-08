# Proof: what the rounding of its estimate adds to the error of orient2d's stage B

Code: `orient2dadapt()` in [`src/predicates.cpp`](../../src/predicates.cpp)
(stage B: the expansion `B`, its estimate `det`, `errbound = ccwerrboundB *
detsum`), `ccwerrboundB` in [`src/constants.h`](../../src/constants.h). The
check that uses the result: `allowance_of()` in
[`tests/hooked_filters.h`](../../tests/hooked_filters.h). Ledger:
[`docs/exactness.md`](../exactness.md), "Stages".

## 1. Claim

Let the coordinates be finite, and let stage B of `orient2d` be evaluated on
a call on which the library trusts it: the coordinates are inside the
floating-point domain ([input-domain.md](input-domain.md), section 5), or the
error bound of the first test is inside its window, the first test did not
decide, and the estimate of stage B is finite (section 4 there). Let `det` be
the estimate that stage B computes, `errbound` its error bound, and `D` the
determinant

    D = (ax - cx)(by - cy) - (ay - cy)(bx - cx).

Then, with ε = 2^-53,

    |det - D| <= errbound + 2ε max(0, |det| - errbound),

and the inequality is strict unless `errbound` is zero, in which case `det`
and `D` are both zero. So if `|det| >= errbound`, which is the comparison by
which stage B decides, `det` has the sign of `D`.

This is the claim under "Stages" in the ledger for stage B of `orient2d`,
with `r` = 2ε, and what `library.filter_soundness` and
`library.orient2d_forced_stages` check on every evaluation. The 2ε is the
paper's (section 4.3 says that the bound for B "takes advantage of Theorem
23"; that theorem is about COMPRESS, and what applies is a remark of section
2.7 that is printed without a proof). The proof below does not use that
remark. It gives (5/3)ε where the claim has 2ε.

Nothing here is about stage B of `orient3d`, `incircle` or `insphere`:
section 6.

## 2. What the proof rests on

| | | status |
|---|---|---|
| R1 | Each `+ - *` is one correctly rounded binary64 operation, round to nearest, ties to even. | assumed (assumptions 1 and 2 of the ledger; R1 of [input-domain.md](input-domain.md)) |
| C | On the calls of the claim every value of the first test and of stage B (the four differences, the two products and their tails, the components of `B`, `det`, `detsum`, `errbound`) is *clean*: it is the value that the same operations give in arithmetic with an unbounded exponent range. | proved in [input-domain.md](input-domain.md): Theorem 3 inside the floating-point domain, Theorem 2 under the window |
| P18 | Theorem 18 of the paper: `Two_Product(a, b)` returns `x = fl(ab)` and `y` with `x + y = ab` exactly, and with round-to-even `x` and `y` are nonadjacent. | inherited from the paper |
| P12 | Theorem 12 of the paper (EXPANSION-SUM): for nonoverlapping expansions `e` and `f` whose components are in order of increasing magnitude, except that any of them may be zero, the result `h` has `h = e + f` exactly, is nonoverlapping, and its components are in order of increasing magnitude, except that any of them may be zero; if `e` and `f` are nonadjacent and round-to-even is used, `h` is nonadjacent. | inherited from the paper. This page needs it for `Two_Two_Diff` alone, and for that macro [fast-expansion-sum.md](fast-expansion-sum.md), Lemma D, proves it from P7 |
| P7 | Theorem 7 of the paper, and the sequence for a two-term subtraction that it gives behind that theorem: `Two_Sum(a, b)` returns `x = fl(a + b)` and `y = a + b - x`, `Two_Diff(a, b)` returns `x = fl(a - b)` and `y = a - b - x`. | inherited from the paper |

The paper's definitions: two doubles `x` and `y` are *nonoverlapping* if
there are integers `r` and `s` with `x = r 2^s` and `|y| < 2^s`, or with
`y = r 2^s` and `|x| < 2^s`; they are *adjacent* if they overlap, if `x`
overlaps `2y`, or if `2x` overlaps `y`. An expansion is nonoverlapping
(nonadjacent) if no two of its components overlap (are adjacent).

P18, P12 and P7 are statements about arithmetic without overflow and
underflow, which is the arithmetic that C gives. From here on every
operation is taken in it: `fl(x)` is the 53-bit number nearest to the real
number `x`, ties to even, with any exponent.

For a nonzero double `x`, write `top(x)` for the power of two with
`top(x) <= |x| < 2 top(x)`, and `low(x)` for the value of its lowest set
bit; `x` is an integer multiple of `low(x)`, and `low(x) <= top(x)`.

**(F)** If `2^k <= |x| <= 2^(k+1)` for a real number `x`, then
`|fl(x) - x| <= ε 2^k`. The doubles of that interval, its two ends among
them, are 2^(k-52) apart. In particular `|fl(x) - x| <= ε |x|`,
`|fl(x) - x| <= ε |fl(x)|`, and `|x| <= (1 + ε) |fl(x)|`.

**(N)** If `f` and `g` are nonzero doubles, `|f| < |g|`, and they are
nonadjacent, then `top(f) <= low(g) / 4`.
*Proof.* `2f` and `g` do not overlap, so (i) `g = r 2^s` and `|2f| < 2^s`,
or (ii) `2f = r 2^s` and `|g| < 2^s`. In case (i) `2^s` divides `g`, so
`2^s <= low(g)` and `top(f) <= |f| < low(g) / 2`; both sides are powers of
two, so `top(f) <= low(g) / 4`. Case (ii) cannot occur: `f` is not zero, so
`2^s <= |2f|` and `|f| < |g| < 2|f|`. `f` and `g` do not overlap either.
If `f = r' 2^t` with `|g| < 2^t`, then `|g| < 2^t <= |f|`, which is false.
If `g = r' 2^t` with `|f| < 2^t`, then `2^t <= |g| < 2|f| < 2^(t+1)`, so
`|g| = 2^t`, hence `2^s > 2^t`, and `f`, a nonzero multiple of `2^(s-1)`,
is at least `2^t` in magnitude, which is false too. ∎

## 3. Lemma: a nonadjacent expansion summed from its smallest component

**Lemma.** Let `f_1, ..., f_n` (n >= 1) be nonzero doubles with
`|f_1| < ... < |f_n|`, each two neighbours nonadjacent. Let `Q_1 = f_1`,
`Q_i = fl(Q_(i-1) + f_i)` and `S = f_1 + ... + f_n`. Then `Q_n` is not zero
and

    |Q_n - S| < (5/3) ε |Q_n|.

*Proof.* Write `t_i = top(f_i)` and `x_i = Q_(i-1) + f_i`, the exact sum that
`Q_i` is the rounding of (`x_1 = f_1`). By (N), `t_(i-1) <= low(f_i) / 4 <=
t_i / 4`.

(a) *`t_i / 2 <= |x_i| < 2 t_i` and `t_i / 2 <= |Q_i| <= 2 t_i`.* For i = 1
that is the definition of `top`. Let it hold for i - 1. Then
`|Q_(i-1)| <= 2 t_(i-1) <= low(f_i) / 2`. `f_i` is a multiple of `low(f_i)`
below `2 t_i` in magnitude, so `|f_i| <= 2 t_i - low(f_i)`, and
`|x_i| <= 2 t_i - low(f_i) / 2 < 2 t_i`. And `|x_i| >= |f_i| - |Q_(i-1)| >=
t_i - low(f_i) / 2 >= t_i / 2`. Rounding is monotonic and `t_i / 2` and
`2 t_i` are doubles, so `Q_i = fl(x_i)` lies between them in magnitude.

(b) *The error of one addition.* Let `ρ_i = Q_i - x_i` (i >= 2). By (a) and
(F), `|ρ_i| <= ε t_i`; and if `|x_i| < t_i`, then `|ρ_i| <= ε t_i / 2`.

(c) *The total.* `Q_n - S = ρ_2 + ... + ρ_n`, because
`Q_i - (f_1 + ... + f_i) = (Q_(i-1) - (f_1 + ... + f_(i-1))) + ρ_i`. With
`t_(n-j) <= t_n / 4^j`,

    |ρ_2| + ... + |ρ_(n-1)| <= ε t_n (1/4 + 1/16 + ...) < ε t_n / 3.

If `|x_n| >= t_n`, then `|Q_n| >= t_n` (monotonic rounding) and
`|Q_n - S| < ε t_n (1 + 1/3) <= (4/3) ε |Q_n|`. If `|x_n| < t_n`, then
`|ρ_n| <= ε t_n / 2` and `|Q_n| >= t_n / 2`, so
`|Q_n - S| < ε t_n (1/2 + 1/3) <= (5/3) ε |Q_n|`. For n = 1 the difference
is zero and `Q_1` is not. ∎

The lemma is what the paper's remark says ("the result errs by less than one
ulp": the two cases give less than 2/3 and less than 5/6 of a unit in the
last place of `Q_n`).
It needs *nonadjacent*: 7 · 2^-56, 1 - 2^-53 and -1 are nonoverlapping, they
add up to 0 from the smallest to the largest, and their value is -2^-56.
Where the hypothesis is used is (N): with nonoverlapping components
`t_(i-1) <= low(f_i) / 2` is all there is, the lower bound of (a) becomes
zero, and the sum can cancel.

## 4. Stage B

The first test computes, and `orient2dadapt()` computes again with the same
operations,

    acx = fl(ax - cx), bcy = fl(by - cy), acy = fl(ay - cy), bcx = fl(bx - cx),
    detleft = fl(acx bcy), detright = fl(acy bcx),
    detsum = fl(|detleft| + |detright|).

Stage B then has `Two_Product(acx, bcy)` = (`detleft`, `detlefttail`),
`Two_Product(acy, bcx)` = (`detright`, `detrighttail`),

    Two_Two_Diff(detleft, detlefttail, detright, detrighttail, B3, B2, B1, B0),
    det = ((B0 + B1) + B2) + B3,       errbound = fl(ccwerrboundB detsum),

with `ccwerrboundB = (2 + 12ε) ε` exactly (a `static_assert` in
`src/constants.h`; `2 + 12ε` is a double and ε is a power of two). Where the
compiler has a two-lane vector type the products and their tails are
computed on pairs; each lane is the scalar operation (ledger, "Differences
from the 1996 code"). Let

    B = acx bcy - acy bcx      and      P = |acx bcy| + |acy bcx|,

both real numbers.

**(i) `B0 + B1 + B2 + B3 = B`, and the nonzero ones among `B0, B1, B2, B3`
are in order of increasing magnitude, each two of them nonadjacent.**
By P18 each product with its tail is a nonoverlapping, nonadjacent expansion
of two components that add up to the exact product, the tail being the
smaller one (`|y| <= ε |x|` by (F)) or both zero. `Two_Two_Diff(a1, a0, b1,
b0)` is

    Two_Diff(a0, b0) = (i, x0);   Two_Sum(a1, i) = (j, z);
    Two_Diff(z, b1)  = (i', x1);  Two_Sum(j, i') = (x3, x2),

which is EXPANSION-SUM applied to `e = (a0, a1)` and `f = (-b0, -b1)`:
GROW-EXPANSION of `(a0, a1)` by `-b0`, then of the two larger components of
the result by `-b1`, with `Two_Diff(a, b)` where the paper has
`Two_Sum(a, -b)`. By P7 the two return the same pair of doubles, so every
value is the one of EXPANSION-SUM. `f` is nonoverlapping, nonadjacent and
ordered because `(b0, b1)` is. P12 gives the statement. (Two nonzero numbers
that do not overlap differ in magnitude, so "increasing" is strict.) Lemma D
of [fast-expansion-sum.md](fast-expansion-sum.md) proves the same statement
for the four lines above as they are, from P7 and the definition of
rounding, without P12.

**(ii) `|det - B| <= (5/3) ε |det|`, and `det = 0` only if `B = 0`.**
Adding a zero changes nothing and is exact, so `det` is the `Q_n` of the
lemma for the nonzero components of `B`, in their order; if there is none,
`det = B = 0`.

**(iii) `|B - D| <= (1 - 2ε) errbound`, strictly if `errbound > 0`.**
By (F), `ax - cx = acx + t` with `|t| <= ε |acx|`, and likewise for the other
three differences. So `(ax - cx)(by - cy)` differs from `acx bcy` by at most
`(2ε + ε²) |acx bcy|`, the other product likewise, and

    |B - D| <= (2ε + ε²) P.

By (F) again, `|acx bcy| <= (1 + ε) |detleft|`, `|acy bcx| <= (1 + ε)
|detright|`, `|detleft| + |detright| <= (1 + ε) detsum` and
`ccwerrboundB detsum <= (1 + ε) errbound`. Hence
`P <= (1 + ε)³ errbound / ((2 + 12ε) ε)` and

    |B - D| <= errbound (2 + ε)(1 + ε)³ / (2 + 12ε).

`(2 + ε)(1 + ε)³ = 2 + 7ε + 9ε² + 5ε³ + ε⁴` and `(1 - 2ε)(2 + 12ε) = 2 + 8ε -
24ε²`; the second exceeds the first by `ε (1 - 33ε - 5ε² - ε³) > 0`. So the
factor of `errbound` is below `1 - 2ε`.

(The 12 of the constant is spent as follows: 1 on the product of the two
relative errors of the differences, 6 on the three roundings between `P` and
`errbound`, 4 on the factor `1 - 2ε` that is needed in section 5, and 1 is
left.)

## 5. The claim

By (ii) and (iii),

    |det - D| <= |det - B| + |B - D| <= (5/3) ε |det| + (1 - 2ε) errbound.

If `|det| <= errbound`, the right side is at most `2ε errbound + (1 - 2ε)
errbound = errbound`. If `|det| > errbound`, it is at most `2ε |det| +
(1 - 2ε) errbound = errbound + 2ε (|det| - errbound)`. That is the claim. If
`errbound > 0`, (iii) is strict and so is the claim. If `errbound = 0`, then
`detsum = 0`, both products are zero, `P = 0`, so `D = B = 0` and, by (ii),
`det = 0`.

If `|det| >= errbound > 0`, then `|det - D| < errbound + 2ε (|det| -
errbound) <= |det|`: `det` and `D` have the same sign, and neither is zero.

By C these are statements about the doubles that the library computes on the
calls of the claim. ∎

## 6. What is proved, what is inherited, what the tests add

| Statement | Status |
|---|---|
| The lemma of section 3; (ii) and (iii) of section 4; section 5 | proved here, from R1 |
| `B` is the exact determinant of the rounded differences, in components of increasing magnitude that are nonadjacent ((i) of section 4) | the paper's Theorems 7 and 18, and for the shape Theorem 12, which [fast-expansion-sum.md](fast-expansion-sum.md) proves for `Two_Two_Diff` (Lemma D); `library.orient2d_stage_d` checks the shape of `B` on every evaluation of stage D |
| The values are those of arithmetic with an unbounded exponent range (C) | [input-domain.md](input-domain.md), Theorems 2 and 3, with what they rest on |

The tests check the claim itself, with the determinant computed exactly, at
every evaluation of stage B: in the shipped flow on the corpus and on the
constructed inputs (`library.filter_soundness`), and with stage B forced
onto every case (`library.orient2d_forced_stages`), which is where `B` has
more than two nonzero components. With an allowance of 0 in place of 2ε the
second test fails on 36 evaluations of the quick tier, by up to 1.352 times
the bound (pull request #100); with ε it passes there. (i), the
nonadjacency of `B`, is checked on its own by `library.orient2d_stage_d`,
on the `B` that stage D computes again from the same operations, on every
case of the corpus. Nothing in the suite pins the constant 5/3 of the
lemma: the check has the paper's 2ε, which is larger.

Not covered: stage B of `orient3d`, `incircle` and `insphere`. Their
expansions are sums made by `fast_expansion_sum_zeroelim`, which does not
preserve the nonadjacent property, so the lemma does not apply to them as
it stands. [stage-b-expansions.md](stage-b-expansions.md) has what can be
said of them: a lemma for the shape their expansions are observed to have
(with 20/7 where this page has 5/3), how far it carries, and why the claim
with 2ε stays the paper's for those three, checked on every evaluation and
not derived.
