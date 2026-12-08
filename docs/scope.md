# Scope

What the library is, and what it is not going to be. The second list is as
much a part of the project as the first: each item is something a reader
could expect of a library of exact predicates, with the reason why this one
does not have it.

## What the library is

Four predicates on points with `double` coordinates, each the sign of a
determinant, exact for every finite input:

| Predicate | Points | The determinant decides |
|---|---|---|
| `orient2d(a, b, c)` | three, in the plane | on which side of the line through `a` and `b` the point `c` is |
| `orient3d(a, b, c, d)` | four, in space | on which side of the plane through `a`, `b`, `c` the point `d` is |
| `incircle(a, b, c, d)` | four, in the plane | whether `d` is inside the circle through `a`, `b`, `c` |
| `insphere(a, b, c, d, e)` | five, in space | whether `e` is inside the sphere through `a`, `b`, `c`, `d` |

and around them:

- **Two forms of each.** `shewchuk_<name>()` returns a `double` whose sign is
  the exact sign, as the functions of 1996 do; `shewchuk_<name>_sign()`
  returns the sign as an `int`, -1, 0 or +1, and `SHEWCHUK_SIGN_NOT_FINITE`
  for a coordinate that is a NaN or an infinity. In C++ the same functions
  are `shewchuk::<name>()` and `shewchuk::<name>_sign()`.
- **The environment function.** `shewchuk_fp_environment()` tells a caller
  whether the calling thread is in the floating-point environment in which
  the signs are exact (rounding to nearest, subnormal numbers kept, no trap).
- **The names of 1996.** `<shewchuk/predicates_1996.h>` gives a file that
  asks for them `orient2d()`, `orient3d()`, `incircle()`, `insphere()` and an
  `exactinit()` that does nothing, so that code written for `predicates.c`
  compiles unchanged.

That is the whole interface: nine exported functions in one static library,
two headers, for a caller in C99, C++11 or any later standard of either.
There is no state, no initialization and no allocation. What "exact" means,
and what it rests on, is in [exactness.md](exactness.md); how the library
has to be built, and how an installed copy is used, in
[building.md](building.md); what it costs a program besides time in
[budgets.md](budgets.md); what a release is, and what was open when it was
made, in [release-notes.md](release-notes.md).

A degenerate input is reported as degenerate: three collinear points give 0,
and so do four cocircular ones. The 1996 file's other functions (the `fast`,
`exact` and `slow` forms of each predicate, its expansion arithmetic) are not
exported.

## What it is not

**Symbolic perturbation.** Variants of the predicates that never return zero
("simulation of simplicity") are not provided: which way a tie is broken is
a decision of the algorithm that calls the predicate, it needs an identity
for every point that the four functions above do not take, and an algorithm
that wants it can add it on top of an exact sign, because the only calls it
has to treat differently are those that return 0.

**Predicates on implicit points.** The points are given by their
coordinates. Predicates on points that are defined as intersections (of two
lines, of a line and a plane, of three planes) are other polynomials of
higher degree, each with filters and exact stages of its own, and the rule
of this project is that every such bound has a written derivation and a test
that can fail ([CONTRIBUTING.md](../CONTRIBUTING.md), "The proof gate"):
they would be another library of the same size, not an addition to this
one.

**A generator of filters.** The library is four predicates whose error
bounds were derived by hand, one by one, and are tied to the code by
`static_assert`s. A tool that writes a filter for any polynomial would have
to carry the proof that every filter it writes is sound, and that proof is
harder than the four it would replace.

**Evaluation on a GPU.** The signs are exact only where every `+`, `-` and
`*` is one correctly rounded operation, performed as written, and the
project gets that by compiling its two sources itself, with flags it has
tested compiler by compiler ([building.md](building.md)). A kernel or shader
compiler is another compiler, with its own rules for contraction and
reordering, which the project neither controls nor tests; and the exact
stages are scalar code with data-dependent branches and stack frames of
tens of kilobytes.

**A single source file to copy into another build** (an amalgamation; it
was the third part of issue #29, and is not going to be made). The sign is
exact only where the library's sources are compiled with the project's
floating-point options behind every other option, and that is what the
project's CMake files do. A single file that a consumer compiles is
compiled with the consumer's command line, and with nothing of the
project's behind it. [building.md](building.md) says what the sources can
take back or refuse of such a command line by themselves, and what they
cannot: with GCC, contraction into fused multiply-adds is the default, no
macro shows it, and a plain `g++ -O2` of `src/predicates.cpp` for a target
that has the instruction is a build that can return wrong signs without a
message
([Unsupported, and nothing detects it](building.md#unsupported-and-nothing-detects-it)).
A file that is made to be copied would invite that build. The way to use
the library without the project's build files in one's own build is the
installed package: the library is compiled once, by the project's own
files, and a project that finds it compiles nothing of it
([The installed package](building.md#the-installed-package)).

**A `float` interface.** A caller with `float` coordinates has an exact
predicate already: every `float` is a `double`, the conversion changes no
value, and the functions above are exact for the converted points. What is
not offered is a second, shorter path for such input, on the argument that
a 24-bit number leaves a 53-bit one room to spare. The next section says
why that argument fails and what a path of that kind would need.

## Float inputs evaluated in double are not exact in general

The claim that was checked (issue #29): if the coordinates are `float`s,
the determinant can be evaluated in plain `double` arithmetic, without
filter and without exact stage, because nothing rounds. It is false in
general, and true only for `orient2d` under a condition that has to be
tested at every call.

**Why it fails.** A `float` has 24 significant bits, but two `float`s can
have exponents that are far apart, and their difference then needs as many
bits as the exponents are apart, and 24 more. `1.0f - 0x1p-60f` is
1 - 2^-60, whose significand has 60 bits (`1.0f + 0x1p-60f` has 61); a
`double` has 53, and the result is rounded to 1.

**An input.** `orient2d` of a = (1, 1), b = (-1, -1), c = (2^-60, 2^-61).
All six coordinates are `float`s. The determinant is

    (ax - cx)(by - cy) - (ay - cy)(bx - cx) = (1 - cx)(-1 - cy) - (1 - cy)(-1 - cx) = 2 (cx - cy),

which is 2^-60: positive, `c` is to the left of the line. In `double`
arithmetic each of the four differences is rounded, to 1, -1, 1 and -1, and
the result is 1·(-1) - 1·(-1) = 0: "collinear". The library returns +1. This
is the first of the twelve inputs that the consumer of the installed
package calls it with (`tests/package/consumer/main.cpp`), and an exact
oracle computes its sign again in that test.

**Where it holds.** Say that all the coordinates of a call are multiples of
one power of two, u, and smaller in magnitude than 2^w u. A difference of
two of them is then a multiple of u below 2^(w+1) u, and a product of k such
differences needs up to k (w + 1) bits.

- `orient2d` is two products of two differences, and their difference:
  2 w + 3 bits at most, which fits a `double` for w up to 25. `float`s of
  one binade have w = 24, those of two adjacent binades 25: for such input
  every operation is exact. For three binades the bound is 55 bits, and
  there are inputs whose result is rounded.
- `orient3d` has products of three differences, `incircle` of four,
  `insphere` of five: 75, 100 and 125 bits for `float`s of one binade. No
  input of `float`s with full significands fits. For the products alone to
  fit 53 bits the coordinates would have to have at most 16, 12 and 9 bits,
  and fewer for the sums of those products.

**What a `float` interface would need.** For `orient2d`: a test, at every
call, that the exponents of the six coordinates lie within two adjacent
binades, with zeros and subnormal numbers accounted for; the proof of the
window, for the expression in the order in which it is evaluated; behind
the test, for every other call, the `double` predicate, which is what makes
the function exact; tests on both sides of the window's edge, with a
negative control; and a measurement, by the rule of
[benchmarking.md](benchmarking.md), that the test costs less than what it
saves, against a first filter that already decides such a call in a few
cycles. For the other three predicates there is no window to test for.
None of this exists, and none of it is planned: a `float` interface is out
of scope unless it goes through such a check.

(The experiment of [float-filter.md](float-filter.md) is something else: a
first filter that narrows `double` input to `float` and says "cannot tell"
where that loses too much. It is not part of the library either.)
