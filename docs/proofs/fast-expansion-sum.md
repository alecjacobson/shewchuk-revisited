# Proof: FAST-EXPANSION-SUM, and the sign of stage D of orient2d

Code: `fast_expansion_sum_zeroelim()`, the macros `Two_Sum`, `Fast_Two_Sum`,
`Two_Diff` and `Two_Two_Diff`, and `orient2d_stage_d()` in
[`src/predicates.cpp`](../../src/predicates.cpp). The tests that check the
statements of this page (section 10 says which of them, and which no test
checks):
[`tests/test_orient2d_stage_d.cpp`](../../tests/test_orient2d_stage_d.cpp)
(`library.orient2d_stage_d`), on the expansions that the library computes,
and [`tests/test_expansion_sum_toy.cpp`](../../tests/test_expansion_sum_toy.cpp)
(`expansions.toy_formats`), exhaustively in formats of 4 and of 5 significand
bits. Ledger: [`docs/exactness.md`](../exactness.md), "Building blocks" and
"Stages".

## 1. The claim, and the result

Stage D of `orient2d` returns the last component of

    D = ((B + u) + u') + u'',

three sums by `fast_expansion_sum_zeroelim()` whose operands `B`, `u`, `u'`
and `u''` are each the four components of a `Two_Two_Diff`. It is the one
place where the library takes a sign from an expansion. The sign is the
determinant's if the components of `D` add up to the determinant, do not
overlap, and are in order of increasing magnitude.

The 1996 paper has the second and the third of these from its Theorem 13:
FAST-EXPANSION-SUM of two *strongly nonoverlapping* expansions is strongly
nonoverlapping. That theorem does not hold as it is printed
([stage-b-expansions.md](stage-b-expansions.md), section 2): the sum of two
nonadjacent expansions can be nonoverlapping, in order, and not strongly
nonoverlapping. And it happens in this stage. On the quick corpus, with
stage D run on every case of `orient2d`, 9 of the 235,000 `C2 = (B + u) + u'`
are not strongly nonoverlapping, 1 of the `C1 = B + u` and 2 of the `D`
([testing.md](../testing.md#the-sums-of-stage-d-of-orient2d)); for such a
`C1` or `C2` the paper has no statement about the next sum.

This page proves what the stage needs, with another property in the place
of "strongly nonoverlapping". `p` is the number of significand bits (53 for
binary64).

**The shape (S).** Nonzero numbers `x_1, ..., x_n` of the format, each lying
below the lowest set bit of the next (so they are in order of increasing
magnitude and no two overlap), such that whenever two neighbours are
*adjacent* (the lowest set bit of the larger is the bit directly above the
highest set bit of the smaller), the smaller is a power of two and is not
adjacent to the component below it.

**Theorem A.** Let `p >= 4`, rounding to nearest with ties to even, no
overflow and no underflow. If `e` and `f` have the shape (S), then
FAST-EXPANSION-SUM of `e` and `f` has the shape (S), and its components add
up to `e + f`.

**Theorem B.** On every call on which the library runs stage D of `orient2d`,
the nonzero components of `B`, `u`, `u'` and `u''` are nonadjacent and in
order; `C1`, `C2` and `D` have the shape (S); the components of `D` add up
to the determinant; and the value that the stage returns, the last
component of `D`, has the sign of the determinant (it is zero exactly if the
determinant is).

| | status |
|---|---|
| Theorem A (sections 2 to 4) | proved here, from correct rounding alone |
| the four components of a `Two_Two_Diff` are nonadjacent and in order (section 6) | proved here, from the exactness of `Two_Sum` and `Two_Diff` (the paper's Theorem 7, inherited) |
| `fast_expansion_sum_zeroelim()` computes the algorithm of Theorem A, also with zeros among the components of its operands (section 7) | by reading the routine; from the paper's Theorems 6 and 7 (inherited) |
| Theorem B (section 8) | proved here, from the three rows above, the exactness of `Two_Product` (the paper's Theorem 18, inherited) and Theorem 3 of [input-domain.md](input-domain.md) (the values are those of arithmetic without overflow and underflow) |
| the statements of the four rows above, on every evaluation of the stage that the suite makes, and exhaustively in formats of 4 and of 5 bits | checked (section 10, which also says which steps of the proofs no test checks) |

What was found on the way, and what was not:

- **No input with a wrong sign, and no expansion that overlaps or is out of
  order**, in the library or in the 1996 code: not in this stage, and not in
  any sum of two expansions of the shape (S) that the searches of section
  10 made.
- **The error of the paper is confined to the last step of the proof of
  Theorem 13.** The statement of its Lemma 16, that the sum of two strongly
  nonoverlapping expansions is nonoverlapping and in order, is true for a
  format of four bits or more: it follows from Theorem A, because a
  strongly nonoverlapping expansion has the shape (S) and an expansion of
  the shape (S) is nonoverlapping and in order. That is a proof of the
  statement, not a check of the paper's proof of it. The paper's own proofs
  of Lemmas 14, 15 and 16 were read for this page without finding a gap,
  which is a reading and not a proof (in the proof of Lemma 16 the
  footnote that assumes that the first offending pair is not separated by
  zeros seems not to be needed: Lemma 15 is stated for a subseries of the
  merged components and applies to the component that brings the offending
  bit wherever it stands). Nothing on this page rests on those three
  lemmas. What fails is the conclusion of the theorem that the sum is
  *strongly* nonoverlapping: the proof takes two adjacent components of the
  result for the roundoffs of two successive additions, and when a zero
  roundoff lies between them the larger one need not be a power of two. So
  the theorem cannot be applied to its own result, which is what stage D
  does twice.
- The paper's Theorems 6, 7, 10 and 12 and their proofs were read as well,
  without finding a gap. Theorems 6 and 7 are inherited (P6 and P7 below);
  section 6 proves what this page needs of Theorem 12 directly; nothing
  here rests on Theorem 10.
- **Corollary 22 of the paper, its statement about the scaling of a strongly
  nonoverlapping expansion, does not hold as printed**: the same mechanism
  in the other routine (section 9 has the instance). Stage D does not scale
  anything, so nothing of this page rests on it.

## 2. What the proof rests on

| | | status |
|---|---|---|
| R1 | Each `+ - *` is one correctly rounded binary64 operation, round to nearest, ties to even. | assumed (assumptions 1 and 2 of the ledger; R1 of [input-domain.md](input-domain.md)) |
| C | On the calls of Theorem B every value of stage D is *clean*: it is the value that the same operations give in arithmetic with an unbounded exponent range. | proved in [input-domain.md](input-domain.md), Theorem 3 |
| P6 | Theorem 6 of the paper (Dekker): if `\|a\| >= \|b\|`, `Fast_Two_Sum(a, b)` returns `x = fl(a + b)` and `y = a + b - x`. | inherited from the paper |
| P7 | Theorem 7 of the paper (Knuth), and the sequence for a two-term subtraction behind it: `Two_Sum(a, b)` returns `x = fl(a + b)` and `y = a + b - x`, `Two_Diff(a, b)` returns `x = fl(a - b)` and `y = a - b - x`. | inherited from the paper |
| P18 | Theorem 18 of the paper: `Two_Product(a, b)` returns `x = fl(ab)` and `y = ab - x`. | inherited from the paper |

P6, P7 and P18 say that a roundoff is computed exactly; they are statements
about one operation each, they are older than the paper, and the paper's
proofs of the first two were read for this page. Nothing about the *shape*
of an expansion is inherited. P6, P7 and P18 are statements about arithmetic
without overflow and underflow, which is the arithmetic that C gives; from
here on every operation is taken in it.

**The format.** `𝔽` is the set of the numbers `m 2^k` with integers `m` and
`k`, `|m| < 2^p`. `fl(x)` is the member of `𝔽` nearest to the real number
`x`; if two are equally near, the one whose `m` is even when it is written
with `2^(p-1) <= |m| < 2^p`. For a nonzero real number `x`, `top(x)` is the
power of two with `top(x) <= |x| < 2 top(x)`. For a nonzero `x` in `𝔽`,
`low(x)` is the value of its lowest set bit, the largest power of two that
divides `x`. So for such an `x`

    low(x) <= top(x) <= 2^(p-1) low(x)   and   |x| <= 2 top(x) - low(x).

Five facts about `fl`. In (F1), (F3) and (F4), `x` is a real number and
`2^e <= |x| < 2^(e+1)`; the members of `𝔽` in `[2^e, 2^(e+1)]` are the
multiples of `w = 2^(e-p+1)` there, both ends among them.

**(F1)** `|x - fl(x)| <= w/2 <= 2^-p |x|`, and `fl(x)` is a multiple of `w`.
If `|x - fl(x)| = w/2`, `fl(x)` is a multiple of `2w` (the tie goes to the
even one, and the even multiples of `w` in that interval are the multiples
of `2w`, `2^(e+1)` among them).

**(F2)** `fl` is monotonic and odd, `fl(x) = x` for `x` in `𝔽`, and
`fl(2^k x) = 2^k fl(x)`. If `x` is a multiple of a power of two `2^k`, so is
`fl(x)`: either `x` is in `𝔽`, or `|x| > 2^p 2^k`, and then `w >= 2^(k+1)`.

**(F3)** (the paper's Lemma 3) For an integer `j`: if `|x - fl(x)| >= 2^j`,
then `|x| >= 2^j (2^p + 1)`; if `|x - fl(x)| > 2^j`, then `|x| > 2^j (2^(p+1)
+ 1)`. *Proof.* The multiples `n 2^j` with `|n| <= 2^p` are in `𝔽`, so a
real number below `2^j (2^p + 1)` in magnitude is less than `2^j` from one
of them. The multiples `n 2^(j+1)` with `|n| <= 2^p` are in `𝔽`, so a real
number of magnitude at most `2^j (2^(p+1) + 1)` is at most `2^j` from one of
them. ∎

**(F4)** (the paper's Corollary 9) If `r = x - fl(x)` is not zero, `fl(x)`
is a multiple of `4 top(r)`. *Proof.* By (F1), `top(r) <= |r| <= w/2`. If
`top(r) <= w/4`, that is (F1). Otherwise `top(r) = w/2 = |r|`, a tie, and
`fl(x)` is a multiple of `2w`. ∎

**(F5)** (the paper's Lemma 1 and Corollary 2) If `a` and `b` are in `𝔽`,
the roundoff `r = a + b - fl(a + b)` is in `𝔽`, and `|r| <= |a|` and `|r|
<= |b|`. *Proof.* `a` is in `𝔽` and `fl` takes the nearest member, so `|r|
<= |a + b - a| = |b|`; likewise `|r| <= |a|`. If `r` is not zero, neither is
`a` or `b`; let `2^k` be the smaller of `low(a)` and `low(b)`. Then `a + b`
is a multiple of `2^k`, by (F2) so is `fl(a + b)`, and so is `r`; and `r` is
at most the operand with that lowest bit in magnitude, which is at most
`(2^p - 1) 2^k`. ∎

## 3. Shapes

An *expansion* is a finite sequence `x_1, ..., x_n` of nonzero members of
`𝔽`, possibly empty. (Zeros among the components of an array are a matter of
section 7.) It is

- *in order and nonoverlapping*, (O), if `2 top(x_j) <= low(x_(j+1))` for
  every `j < n`. Then `|x_1| < ... < |x_n|`, and no two components have a
  bit position in common. A pair of neighbours with `2 top(x_j) =
  low(x_(j+1))` is *adjacent*; any other pair of neighbours has `4 top(x_j)
  <= low(x_(j+1))`;
- *nonadjacent*, (N), if it is (O) and no pair of neighbours is adjacent;
- of *the shape (S)* if it is (O), and for every adjacent pair `(x_j,
  x_(j+1))`: `|x_j| = top(x_j)`, and the pair `(x_(j-1), x_j)` is not
  adjacent (if `j >= 2`);
- *strongly nonoverlapping* if it is (O), and for every adjacent pair both
  components are powers of two and the pair below it is not adjacent.

These are the paper's notions for components in order of increasing
magnitude, and (S) is new: (N) implies strongly nonoverlapping, which
implies (S), which implies (O). The expansion `-1, 6` (binary `-1, 110`) has
the shape (S) and is not strongly nonoverlapping.

For an expansion that is (O) the last component has the sign of the sum,
and the sum is not zero: by Lemma E(a) below the other components add up
to less than `low(x_n) <= |x_n|` in magnitude.

**Lemma E (sums of magnitudes).** Let `x_1, ..., x_n` be (O) and `σ_j =
|x_1| + ... + |x_j|`.

(a) `σ_j < 2 top(x_j)` for `1 <= j <= n`; hence `σ_j < low(x_(j+1))` for
`j < n`, and `σ_j < low(x_(j+1)) / 2` if the pair `(x_j, x_(j+1))` is not
adjacent.

(b) If the expansion has the shape (S): `σ_j < (3/4) low(x_(j+1))` for
`j < n`.

*Proof.* (a) `σ_1 = |x_1| < 2 top(x_1)`. If `σ_(j-1) < 2 top(x_(j-1)) <=
low(x_j)`, then `σ_j < low(x_j) + |x_j| <= 2 top(x_j)`. The rest is the
definition of (O) and of "adjacent". (b) If `(x_j, x_(j+1))` is not
adjacent, (a). If it is, `|x_j| = top(x_j) = low(x_(j+1)) / 2`, and `j = 1`
or `(x_(j-1), x_j)` is not adjacent; then `σ_(j-1) < low(x_j) / 2 =
top(x_j) / 2` by (a) (`low(x_j) = top(x_j)`: a power of two), and `σ_j <
(3/2) top(x_j) = (3/4) low(x_(j+1))`. ∎

## 4. The sum

**The algorithm.** Let `e` and `f` be expansions that are (O), and `g_1,
..., g_N` their components in an order of nondecreasing magnitude. (Within
`e` the magnitudes increase strictly, and within `f`; so two components of
the same magnitude are one of each, the order is fixed up to the order of
such pairs, and it keeps the order of `e` and the order of `f`. The proof
holds for either order of such a pair.) Let

    Q_1 = g_1,    x_i = Q_(i-1) + g_i,    Q_i = fl(x_i),    r_i = x_i - Q_i    (2 <= i <= N).

The *result* `h` is the sequence of the nonzero ones among `r_2, ..., r_N,
Q_N`, in this order; they are members of `𝔽` by (F5). That is
FAST-EXPANSION-SUM of the paper with its zero components left out; section
7 shows that the routine computes it. By induction

    Q_i + r_2 + ... + r_i = g_1 + ... + g_i,                                (Σ)

so the components of `h` add up to `e + f`, whatever their shape.

Notation for the rest of the section: `M_i = |g_1| + ... + |g_i|`, `ρ_i =
|r_2| + ... + |r_i|` (`ρ_1 = 0`), and

    λ_i = the smallest low(g_k) with i < k <= N,        λ_N = infinity:

the lowest set bit of any component that is still to be added after `g_i`.
From (Σ), `x_i = (g_1 + ... + g_i) - (r_2 + ... + r_(i-1))` and `Q_i =
(g_1 + ... + g_i) - (r_2 + ... + r_i)`, so

    |x_i| <= M_i + ρ_(i-1)    and    |Q_i| <= M_i + ρ_i.                    (1)

**Lemma R (the roundoffs so far).** Let `1 <= m <= N`, and let the nonzero
ones among `r_2, ..., r_m`, in this order, be (O). If `M_m <= (1 - 2^-p)
2^c` for an integer `c`, then `ρ_m < 2^(c-p)`.

*Proof.* If all of them are zero, `ρ_m = 0`. Otherwise let `j` be the
largest index with `r_j` not zero. By Lemma E(a) for the nonzero roundoffs,
`ρ_(j-1) < low(r_j) <= |r_j|` and `ρ_m = ρ_j < 2 top(r_j) <= 2 |r_j|`. By
(1) and (F1), `|x_j| <= M_j + ρ_(j-1) < M_m + |r_j| <= M_m + 2^-p |x_j|`,
so `|x_j| < M_m / (1 - 2^-p) <= 2^c`. Then `|x_j| < 2^c` and (F1) give
`|r_j| <= 2^(c-1-p)`, and `ρ_m < 2 |r_j| <= 2^(c-p)`. ∎

**Lemma H (half the lowest bit).** Let `p >= 4`, and let `e` and `f` have
the shape (S). Then for every `i` with `2 <= i <= N`

    |r_i| <= λ_i / 2:

the roundoff of an addition is at most half the lowest set bit of every
component that is added after it.

*Proof.* By induction on `i`; for `i = N` there is nothing to show. Let the
statement hold for every index below `i`.

*The roundoffs so far are (O).* Let `j < i` with `r_j` not zero, and `τ =
top(r_j)`. By the induction hypothesis `τ <= |r_j| <= λ_j / 2`, so every
`g_k` with `k > j` is a multiple of `2τ`, and by (F4) `Q_j` is a multiple
of `4τ`. Then `x_(j+1) = Q_j + g_(j+1)` is a multiple of `2τ`, by (F2) so is
`Q_(j+1)`, hence `r_(j+1)`, and so on: (2) *every `x_k`, `Q_k` and `r_k`
with `k > j` is a multiple of `2 top(r_j)`.* In particular a nonzero `r_k`
with `j < k < i` has `low(r_k) >= 2 top(r_j)`, which for neighbours among
the nonzero roundoffs is the definition of (O). So Lemma R applies to `m =
i - 1`.

*The inequality.* Suppose `|r_i| > λ/2` with `λ = λ_i`, and let `k > i`
with `low(g_k) = λ`. By (F3)

    |x_i| > (2^p + 1/2) λ.                                                  (★)

`g_k` is in `𝔽`, so `|g_k| <= (2^p - 1) λ`, and every component up to `g_k`
is at most that in magnitude. Let `A` be the operand that `g_k` is a
component of, and `B` the other. The components of `A` among `g_1, ...,
g_i` stand below `g_k` in `A`; by Lemma E(b) their magnitudes add up to
`a < (3/4) λ`.

*Case 1: `g_i` is a component of `A`.* Then `2 top(g_i) <= λ`. The
components of `B` among `g_1, ..., g_i` are at most `|g_i|` in magnitude,
so by Lemma E(a) their magnitudes add up to less than `2 top(g_i) <= λ`.
Hence `M_i < (7/4) λ <= (1 - 2^-p) 2λ`, Lemma R gives `ρ_(i-1) < 2^(1-p) λ`,
and by (1) `|x_i| < (7/4 + 2^(1-p)) λ`, which contradicts (★).

*Case 2: `g_i` is a component of `B`.* Let `μ = low(g_i)`. The components
of `B` among `g_1, ..., g_(i-1)` stand below `g_i` in `B`; by Lemma E(b)
their magnitudes add up to `b < (3/4) μ`. So `M_(i-1) = a + b < (3/4)(λ +
μ)`.

*Case 2a: `μ <= λ`.* Then `M_(i-1) < (3/2) λ <= (1 - 2^-p) 2λ`, Lemma R
gives `ρ_(i-1) < 2^(1-p) λ`, and by (1) `|Q_(i-1)| < (3/2 + 2^(1-p)) λ`.
Now `Q_(i-1)` is in `𝔽`. If `|Q_(i-1)| >= λ`, it lies in `[λ, 2λ)` and is
a multiple of `2^(1-p) λ`, as `(3/2) λ` is; so `|Q_(i-1)| <= (3/2) λ` in
every case. Then `|x_i| <= |Q_(i-1)| + |g_i| <= (3/2) λ + (2^p - 1) λ`,
which contradicts (★).

*Case 2b: `μ >= 2λ`.* `g_i` is a multiple of `μ` and below `2^p λ` in
magnitude, and `μ <= top(g_i) <= 2^(p-1) λ` divides `2^p λ`; so `|g_i| <=
2^p λ - μ`. And `M_(i-1) < (3/4)(λ + μ) <= (9/8) μ <= (1 - 2^-p) 2μ`, so
Lemma R gives `ρ_(i-1) < 2^(1-p) μ`. By (1)

    |x_i| <= |g_i| + M_(i-1) + ρ_(i-1) < (2^p + 3/4) λ - (1/4 - 2^(1-p)) μ <= (2^p + 1/2) λ,

because `1/4 - 2^(1-p) >= 1/8` for `p >= 4` and `μ >= 2λ`. That contradicts
(★). ∎

*Case 2a has no room: its bound is attained.* The bounds of the three cases
do not use the supposition, so together they say

    |x_i| <= (2^p + 1/2) λ_i        for 2 <= i < N,                         (3)

of which the lemma is a consequence by (F3), and not the other way round.
Cases 1 and 2b stay below that bound. In Case 2a it is an equality for the
expansion

    2^(p-1) - 1,   2^p,   (2^p - 1) 2^(p+1)        (four bits: 111, 10000, 111100000)

added to itself. It has the shape (S): its last two components are
adjacent, the smaller of them is a power of two, and the first is the
largest number that is not adjacent to `2^p`. The components in order are
each of the three twice, and `λ_5 = λ = 2^(p+1)`. The first two additions
are exact: `x_2 = 2^p - 2`, `x_3 = 2^(p+1) - 2`. The third, `x_4 = 3 · 2^p -
2`, has `p + 1` bits and is a tie that rounds to the even `Q_4 = 3 · 2^p =
(3/2) λ` with `r_4 = -2`. Then `g_5 = (2^p - 1) λ`, the largest component
that the proof allows, and

    x_5 = (3/2) λ + (2^p - 1) λ = (2^p + 1/2) λ,    Q_5 = 2^p λ,    r_5 = λ/2:

every inequality of Case 2a holds with equality, and so does the lemma. The
last addition is a tie again, `x_6 = (2^(p+1) - 1) λ`, and the sum is `-2,
2^p, -2^(p+1), 2^(2p+2)`. With one bit more in the first component, `2^p -
1` in the place of `2^(p-1) - 1`, the expansion is (O) and not of the shape
(S), since both of its pairs are adjacent; then `Q_4 = 2λ`, `x_5 = (2^p +
1) λ` is a tie that rounds to the even `2^p λ` with `r_5 = λ`, twice what
the lemma allows, and the sum `-2, 2^(p+1), -2^(p+1), 2^(2p+2)` overlaps.
(The instance is from the review of this page. `expansions.toy_formats`
checks (3) at every addition of every sum that it makes, has the instance
as a fixed check for 4 and for 5 bits, and its control has the second one.
The exhaustive part of that test reaches an addition with equality in (3)
only for 4 bits and only in the deep tier: the instance needs a window of
`2p + 1` positions.)

**Proof of Theorem A.** Let `e` and `f` have the shape (S) and `p >= 4`.
The value is (Σ). By Lemma H for every index, statement (2) of its proof
holds for every `j` with `r_j` not zero, and `Q_N` is a multiple of
`4 top(r_N)` by (F4) if `r_N` is not zero. Hence:

(i) *`h` is (O).* Every component of `h` behind a nonzero `r_j` is a
nonzero multiple of `2 top(r_j)`.

(ii) *If a component `r_j` of `h` and the next component `y` of `h` are
adjacent, then `|r_j| = top(r_j)` and `λ_j = 2 top(r_j)`.* Let `τ =
top(r_j)`, so that `low(y) = 2τ`. `Q_j` is a multiple of `4τ` by (F4). If
every `g_k` with `k > j` were one (in particular if `j = N`), so would be
every `x_k`, `Q_k` and `r_k` with `k > j`, and `y` is `Q_j` or one of
those. So `λ_j <= 2τ`, and Lemma H gives `τ <= |r_j| <= λ_j / 2 <= τ`.

(iii) *No two pairs of neighbours in a row are adjacent.* Suppose three
successive components of `h` are `r_i`, `r_k` and `y`, both pairs adjacent
(`i < k`; the middle one is a roundoff because `Q_N` is the last component).
Let `τ = top(r_i)`. By (ii), `|r_i| = τ` and `λ_i = 2τ`; `r_k` has `low(r_k)
= 2τ` and is a power of two, so `|r_k| = 2τ`, and `λ_k = 4τ`.

The nonzero roundoffs before `r_i` are (O), and `r_i` is a nonzero multiple
of twice the highest bit of the last of them, so by Lemma E(a) `ρ_(i-1) <
low(r_i) = τ`. By (F3), `|x_i| >= (2^p + 1) τ`, and by (1) `M_i > 2^p τ`.
The components of each operand among `g_1, ..., g_i` are at most `|g_i|`
in magnitude, so by Lemma E(a) `M_i < 4 top(g_i)`. Hence `top(g_i) >
2^(p-2) τ`, that is, `top(g_i) >= 2^(p-1) τ`.

Let `g_a` with `a > i` and `low(g_a) = λ_i = 2τ`, and `A` its operand. `g_i`
is not a component of `A`: it would stand below `g_a` there, with `2
top(g_i) <= 2τ`. So `g_i` is a component of the other operand `B`, and
every component of `B` behind it has a lowest set bit of at least `2
top(g_i) >= 2^p τ`. The lowest set bits of the components of `A` behind
position `i` increase, so the smallest of them is that of the first, which
therefore is `2τ` (it is `λ_i`, and `B` has nothing that low); every other
one is at least twice the highest bit of that first component, which is
not below `g_i` in magnitude: at least `2^p τ`. So of the components behind
position `i`, one has the lowest set bit `2τ` and every other one a lowest
set bit of `2^p τ >= 16τ` or more. No `λ_k` with `k > i` is `4τ`. ∎

(i) is "in order and nonoverlapping", (ii) and (iii) are the two clauses
of (S).

## 5. The hypotheses

*"Strongly" in the conclusion.* Not true, also for nonadjacent operands:
`2^53 + 6` and `-1, -2^53` give `-1, 6`
([stage-b-expansions.md](stage-b-expansions.md), section 2). With (S) in
the hypothesis and in the conclusion the theorem can be applied to its own
result.

*The second clause of (S).* "Of two adjacent components the smaller is a
power of two" alone is not preserved, and is not enough for (O). With four
bits, the expansion

    1, 10, 100, 1000, 10000, 111100000

(a run of adjacent powers of two below a component of four ones) added to
itself gives `-10, 100000, -100000, 10000000000`, whose second and third
components overlap. In binary64 the same with `1, 2, ..., 2^53` below
`(2^53 - 1) 2^54`: the routine returns `-2, 2^54, -2^54, 2^108`
(`library.orient2d_stage_d` calls it on that). In the proof the clause is
the `3/4` of Lemma E(b); without it the bound is 1, and Case 2a has no
room.

*Ties to even.* Needed. With ties rounded away from zero and four bits, `1`
and `10, -11000, 1000000` give `1, -10, 101100`, in which both pairs are
adjacent. In the proof it is (F4).

*Operands that are only (O).* Not enough: the paper's own example behind
its proof of Theorem 13 (`11110000, 1111, 0.1111` added to itself overlaps).

*`p >= 4`.* Used once, in Case 2b. The searches of section 10 are for 4 and
5 bits; a search of the same kind outside the tree found no counterexample
with 2 or 3 bits either (the review of the change reports the same from a
program of its own, 107 and 146 million sums of two expansions of the
shape (S)), and nothing is claimed for them.

## 6. The components of a Two_Two_Diff

`Two_Two_Diff(a1, a0, b1, b0)` is, by P7,

    i  = fl(a0 - b0),   x0 = a0 - b0 - i,
    j  = fl(a1 + i),    z  = a1 + i - j,
    i' = fl(z - b1),    x1 = z - b1 - i',
    x3 = fl(j + i'),    x2 = j + i' - x3.

**Lemma D.** Let each of the pairs `(a0, a1)` and `(b0, b1)` be: two
zeros; or a zero and a nonzero second member; or two nonzero members with
`4 top(a0) <= low(a1)` (nonadjacent, the smaller first). Then `x0 + x1 + x2
+ x3 = a1 + a0 - b1 - b0`, and the nonzero ones among `x0, x1, x2, x3`, in
this order, are (N).

*Proof.* The value: add the four lines. For the shape it is enough that
for `s < t`, if `x_s` and `x_t` are not zero, `x_t` is a multiple of `4
top(x_s)`.

If `x0` is not zero, then by (F5) neither `a0` nor `b0` is, `top(x0) <=
top(a0)` and `top(x0) <= top(b0)`; hence `a1` and `b1` are multiples of `4
top(x0)`, and by (F4) so is `i`. By (F2) then `j`, `z`, `i'`, `x1`, `x3` and
`x2` are multiples of it, one after the other.

If `x1` is not zero, `i'` is a multiple of `4 top(x1)` by (F4); by (F5) `z`
is not zero and `top(x1) <= top(z)`; `z` is the roundoff of `j`, so `j` is a
multiple of `4 top(z)` by (F4), hence of `4 top(x1)`; and then so are `x3`
and `x2` by (F2). If `x2` is not zero, `x3` is a multiple of `4 top(x2)` by
(F4). ∎

This is the paper's EXPANSION-SUM for two components each (its Theorem
12), proved here for the macro as it is.

## 7. The routine

`fast_expansion_sum_zeroelim(elen, e, flen, f, h)` is given arrays that may
have zeros among their components: `B` and each `u` are the four outputs of
a `Two_Two_Diff`, any of which can be zero. Let `e` and `f` be such that
their nonzero components, in the order of the arrays, are (O).

**The routine writes to `h` the result of the algorithm of section 4 for
the nonzero components of `e` and `f`, with the order of two components of
the same magnitude that its comparison takes; if that result is empty, it
writes the one component zero.** By reading it:

- *The order.* While both arrays have a component left, the routine takes
  the next one of `e` if `(fnow > enow) == (fnow > -enow)`, else that of
  `f`. If `enow` is zero the two sides are equal, and the zero of `e` is
  taken. If `fnow` is zero and `enow` is not, they differ, and the zero of
  `f` is taken. If neither is zero, the two sides are equal exactly if
  `|fnow| > |enow|`, or `|fnow| = |enow|` and `fnow` is negative. So a
  component that is not zero is taken only when the head of the other array
  is not a zero either, and then it is the smaller of the two heads in
  magnitude: the nonzero components are taken in an order of nondecreasing
  magnitude, each array in its own order. When one array is used up, the
  rest of the other follows in its order.
- *A zero.* Adding a zero to `Q` gives `Q` and the roundoff zero, which is
  not written (`Two_Sum(Q, 0)`: P7). So the zeros change neither `Q` nor
  what is written.
- *The additions.* `Q` starts as the first component taken. Every addition
  is `Two_Sum(Q, g)`, for which P7 holds, except the second component taken
  if both arrays still have one then: that addition is `Fast_Two_Sum(g,
  Q)`. If neither `g` nor `Q` is zero, `|g| >= |Q|` and P6 applies. If `Q`
  is zero the macro computes `x = g`, `bvirt = g - g = 0`, `y = 0 - 0`; if
  `g` is zero, `x = Q`, `bvirt = Q - 0 = Q`, `y = Q - Q = 0`: exact in both
  cases.
- *What is written:* every roundoff that is not zero, in the order of the
  additions, and then `Q` if it is not zero or nothing was written.

The routine writes at most `elen + flen` components (Lemma L of
[input-domain.md](input-domain.md)), and the comment at the routine says
why it reads no component past the end of an array.

## 8. Stage D of orient2d

**Proof of Theorem B.** The library runs `orient2d_stage_d()` only on input
inside the floating-point domain ([input-domain.md](input-domain.md),
section 4), where every value of the stage is clean (C), so the statements
of sections 2 to 7 are statements about the doubles that it computes.

*The value.* With `acx = fl(ax - cx)` and `acxtail = (ax - cx) - acx`
(`Two_Diff_Tail`, P7), and the same for the other three differences,

    (ax - cx)(by - cy) - (ay - cy)(bx - cx)
      =   (acx bcy - acy bcx)                    [B]
        + (acxtail bcy - acytail bcx)            [u]
        + (acx bcytail - acy bcxtail)            [u']
        + (acxtail bcytail - acytail bcxtail)    [u''].

Each of the eight products is computed by `Two_Product` as a pair `(x, y)`
with `x + y` the product (P18), and each bracket by `Two_Two_Diff` of two
such pairs; by Lemma D its four components add up to the bracket. By (Σ)
and section 7 the components of `C1`, `C2` and `D` add up to `B + u`, `B +
u + u'` and the determinant.

*The shapes.* For a pair `(x, y)` of a `Two_Product`, `y` is the roundoff
of `x`: if `y` is not zero, `x` is a multiple of `4 top(y)` by (F4), and if
`x` is zero the product is zero and so is `y`. So the pairs are as Lemma D
asks, and the nonzero components of `B`, `u`, `u'` and `u''` are (N), which
implies (S). By section 7 and Theorem A, `C1` has the shape (S); then `C2`;
then `D`.

*The sign.* If `D` is the one component zero, the determinant is zero. If
not, its components are nonzero and (O), and the last one has the sign of
their sum (section 3), which is the determinant. ∎

The arrays `C1`, `C2` and `D` have 8, 12 and 16 components, the sums of the
capacities of their operands, which is the most that the routine writes (a
`static_assert` in `orient2d_stage_d()` says so).

## 9. What else the theorem covers, and what it does not

**Stage B of `orient3d` and of `incircle`.** Their expansion `fin1` is a sum
of sums of scaled `Two_Two_Diff`s: `fin1 = (adet + bdet) + cdet`, where for
`orient3d` each `det` is one `scale_expansion_zeroelim` of the four
components of a `Two_Two_Diff`, and for `incircle` the sum of two such
expansions scaled twice. If the scaling of a nonadjacent expansion is
nonadjacent (the paper's Theorem 19: inherited, read for this page without
finding a gap in its argument for nonadjacent operands, and not proved
here), every operand of every sum there has the shape (S), and by Theorem A
`fin1` has it: the premise of Lemma S of
[stage-b-expansions.md](stage-b-expansions.md), which until now was
observed and not proved.

**Not stage B of `insphere`.** It scales sums (`temp48` is `temp24` times a
coordinate difference, and `temp24` is a sum of sums). Whether the scaling
of an expansion of the shape (S) has the shape (S) is not proved here
(issue #157). The
paper's statement for it is its Corollary 22 (the scaling of a strongly
nonoverlapping expansion is strongly nonoverlapping), and **that corollary
does not hold as printed either**: `scale_expansion_zeroelim` of `1 +
2^-51, 2^51, -2^52` by `2^53 - 3` returns three components of which the
last two are adjacent and the last has 52 bits
([stage-b-expansions.md](stage-b-expansions.md), section 2, has the
instance and where the paper's proof stops; `library.orient2d_stage_d`
calls the routine on it). The result has the shape (S). For `insphere` the
shape of `fin1` stays observed.

**The 1996 code**, which the tests and the benchmark use as a witness
(`reference/predicates.c`, never edited). Its stage D of `orient2d` has the
statements of the library's, one for one (the library computes `B` and the
tails of the differences a second time, by the same operations), so Theorem
B is a theorem about it as well, on input inside the floating-point domain.
Its stages D of `orient3d`, `incircle` and `insphere` add many more sums,
among them sums whose operands are scalings of sums; Theorem A covers each
sum of theirs whose operands have the shape (S), and whether all of them
do is the open question of the paragraph above. What holds those three stages of
the witness is what held them before: the oracle's sign on every case of
the corpus that reaches them (`differential.reference`).

## 10. Proved, inherited, checked

| Statement | Status |
|---|---|
| (F1) to (F5), Lemmas E, R and H, Theorem A | proved here, from the definition of `fl` |
| Lemma D | proved here, from P7 |
| Section 7 | by reading `fast_expansion_sum_zeroelim()`; P6 and P7 |
| Theorem B | proved here; P6, P7, P18 inherited from the paper; C from [input-domain.md](input-domain.md) |

**On every evaluation of the stage** (`library.orient2d_stage_d`). The
test-only build keeps the seven expansions of the stage (`src/test_hooks.h`),
and the test runs the stage as the sole decider on every case of `orient2d`
of the corpus, on a family of three points near a line that are spread over
up to 60 binades, on a family of two equal points and a third that is many
binades away, and on inputs that a search found. Checked in exact
arithmetic on each: the nonzero components of the four operands are (N)
(Lemma D); `C1`, `C2` and `D` have the shape (S) (Theorem A); each sum adds
up to its operands, `B` to the determinant of the rounded differences and
`D` to the determinant; each result is, component for component, what the
algorithm of section 4 gives for its operands with the routine's order of a
tie (section 7), every roundoff of that algorithm is the exact one, and
Lemma H holds at every addition; the returned value is the last component
of `D` and has the oracle's sign; no array is filled past its capacity.
(The sign is asked of every evaluation; the rest is asked of those whose
record is complete, which is all of them.) The
test requires that some `C1`, `C2` and `D` are *not* strongly
nonoverlapping, and has fixed inputs for each. The family of two equal
points is there for the order of the merge, on which section 4 rests: its
determinants are zero and its sums cancel expansions of several components,
so that a routine that takes the larger of two heads, whose sign is right
on every other input of the test, returns a nonzero value on 14,157 of the
50,002 cases of its quick tier. In the stage the right
operand of every sum is nonadjacent; the proof has the least room where
both operands have adjacent components (Case 2a of Lemma H), so the test
also calls the routine on pairs of 53-bit expansions of the shape (S) that
are made for that case, and requires the shape, the value and Lemma H of
every such sum.

**Exhaustively, with 4 and 5 bits** (`expansions.toy_formats`, and its deep
tier). Numbers are integers, the rounding is the program's own, and the
routines are ported statement by statement. For every number of a window:
P6 and P7. For every two nonadjacent pairs: Lemma D. For every pair of
expansions of the shape (S) with up to three (in the deep tier also four)
components in a window: Theorem A, Lemma H, Lemma R and the bound (3) at
every addition, the value, the sign of the last component, both orders of
a tie, and the port of the routine against the algorithm. As a fixed
instance for each format: the expansion behind the proof of Lemma H for
which (3) and every inequality of Case 2a are equalities, which the windows
of the quick tier do not hold. For every chain of three sums
whose four operands are nonadjacent expansions of up to four components in
a window, as stage D has them: `C1`, `C2` and `D` have the shape (S). The
search finds the sums of two nonadjacent expansions that are not strongly
nonoverlapping: Theorem 13 is refuted by it, not by an example written into
it.
[testing.md](../testing.md#the-sums-of-stage-d-of-orient2d) has the windows
and the counts.

**The controls** (`negative_control.expansions.toy_formats`, and the
controls inside `library.orient2d_stage_d`): the same checks find what they
look for where a hypothesis is taken away. Ties away from zero: results
without the shape (S). Operands that are only (O), and operands with runs
of adjacent powers of two: results that overlap, and additions at which
Lemma H fails. `Fast_Two_Sum` with the smaller operand first: not exact.
`Two_Two_Diff` of adjacent pairs: not nonadjacent. Lemma R with half of its
bound: false. The instance of equality in (3) with one bit more in its
smallest component, which is then (O) and not (S): the exact sum is beyond
the bound, the roundoff is twice what Lemma H allows, and the result
overlaps.

**What no test of the tree checks**: Lemma E(b), and the separate bounds of
the three cases of the proof of Lemma H (the `7/4` of Case 1, the `3/2` of
Case 2a, the bound of Case 2b); only their common consequence (3) is
checked, and that in the toy formats alone. (F1) to (F5) are checked through
what follows from them. The review of the change reports having checked
Lemma E(b) and the bounds of the three cases with a program of its own,
which is not in the tree.

**What the checks cannot show.** A search in formats of 4 and 5 bits says
nothing about 53, and a test of the stage sees the inputs it is given. The
statement for every input is the proof. The checks are there because a
proof can be wrong: each of the statements that they check is one that the
first input that violates it would have refuted.
