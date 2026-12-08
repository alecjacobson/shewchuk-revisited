#!/usr/bin/env python3
"""Write the generated tables of docs/float-filter.md (the experiment of issue 91).

    tools/float_filter_table.py            # rewrite the tables
    tools/float_filter_table.py --check    # fail if they are out of date
    tools/float_filter_table.py --merge-census PART.json ... --out FILE

Every number on that page comes from here, from committed files:

  bench/float_filter.h                     the constants of the filters, which
                                           are checked once more, with exact
                                           rational arithmetic, against the
                                           formulas of the page's derivation
  bench/results/float-filter-soundness.json
                                           test_float_filter quick --json: the
                                           filters against the exact
                                           determinant, and what the negative
                                           controls catch (the registered
                                           tests compare what they compute
                                           with this file: --expect)
  tests/test_float_filter.cpp              what its negative controls divide
                                           the constants by
  bench/results/float-filter-census.json   float_filter_census: which calls
                                           each filter certifies (counts)
  bench/results/float-filter-batch-<machine>-<compiler>.json
  bench/results/float-filter-batch-<machine>-<compiler>-stride-8328.json
                                           tools/float_filter_bench.py: CPU
                                           cycles of the batch kernels, of the
                                           library's scalar call and of a
                                           kernel in front of it, for two
                                           layouts of the columns of a batch

The check also fails if a census stream records a certified sign that is not
the library's, or a call on which the library and the oracle disagree; if the
soundness file records a violation; if a constant of the header is smaller
than its formula; if a stream of a timing file is not marked as compared on
the same chunks, or one of its kernels was combined over another number of
chunks than the stream; if no pipeline was timed on a stream on which variant
D fails on 5% to 50% of the calls (the page says where a filter in front
pays, and that cannot be said from streams on which it certifies nearly
everything).

What the check ties to the files, and what it cannot. Every sentence of the
page that says how a named stream, or a class of streams, compares with the
scalar call is written here, between markers: the summary, the sentences
under the tables, and the measured sentences of the recommendation
(recommendation_two(), recommendation_three()). Such a sentence has fixed
words and computed lists and numbers; where the files stop supporting the
fixed words, the script stops instead of writing them (`unsupported()`), and
an edit of the page between the markers makes it out of date. Outside the
markers the check reads the page for one thing only: the hand-written text of
sections 11 and 12 must not name a timed stream (check_hand_written()), so
that a statement about one cannot be added beside the generated ones. A
general sentence without a stream name that contradicts the files, or a
claim about a machine that was not measured, is not caught by anything: the
check cannot read prose.

--merge-census joins the outputs of several float_filter_census processes
(one per input of the Delaunay streams keeps every process short) into one
file. Only the standard library is used and the output is deterministic.
"""
import json
import os
import re
import sys
from fractions import Fraction

import benchlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ROOT, "bench", "results")
PAGE = os.path.join("docs", "float-filter.md")
HEADER = os.path.join("bench", "float_filter.h")
MACHINE = "apple-m4"
# The first is required; the others are shown if their files exist.
COMPILERS = [("appleclang-21", "Apple clang 21"), ("gcc-16", "GCC 16"), ("llvm-22", "LLVM 22")]
# The column layouts that were timed: (suffix of the file name, what the page
# calls it, values from one column of a chunk to the next). The first compiler
# needs both files; of the others the second is shown if it exists.
LAYOUTS = [("", "back to back", 8192), ("-stride-8328", "8,328 apart", 8328)]
# The filters that were timed in front of the library: (kernel, what the page calls it).
FILTERS = [("double", "binary64 batch filter"), ("d", "D"), ("c", "C")]
# The kernels of a stream: the scalar call, each filter alone and in front of the library,
# and the narrowing.
KERNELS = (["library"] + [kernel for kernel, _ in FILTERS]
           + [kernel + "_then_library" for kernel, _ in FILTERS] + ["narrow"])
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
INPUTS = ["as_generated", "as_floats", "translated_5", "translated_10", "translated_20"]

U = Fraction(1, 2 ** 24)
V = Fraction(1, 2 ** 53)
RHO = U + V + U * V
ETA0 = Fraction(1, 2 ** 150)


# ---------------------------------------------------------------------------
# The derivation, once more (docs/float-filter.md, sections 2 to 5), with
# exact rational arithmetic and independently of the constexpr code of the
# header.
# ---------------------------------------------------------------------------
class Value:
    """depth, degree, monomials and the underflow polynomial of one value."""

    def __init__(self, depth, degree, monomials, tiny):
        self.depth, self.degree, self.monomials, self.tiny = depth, degree, monomials, tiny


def an_input():
    return Value(0, 1, 1, {})


def a_sum(x, y):
    assert x.degree == y.degree
    tiny = dict(x.tiny)
    for power, count in y.tiny.items():
        tiny[power] = tiny.get(power, 0) + count
    return Value(max(x.depth, y.depth) + 1, x.degree, x.monomials + y.monomials, tiny)


def a_product(x, y):
    tiny = {0: 1}
    for power, count in x.tiny.items():
        tiny[power + y.degree] = tiny.get(power + y.degree, 0) + count * y.monomials
    for power, count in y.tiny.items():
        tiny[power + x.degree] = tiny.get(power + x.degree, 0) + count * x.monomials
    return Value(x.depth + y.depth + 1, x.degree + y.degree, x.monomials * y.monomials, tiny)


def shapes():
    """{predicate: (det, permanent)}: the expressions of the filters, term by term."""
    d = an_input()
    p = a_product(d, d)
    minor, lift2 = a_sum(p, p), a_sum(a_product(d, d), a_product(d, d))
    orient2d = (a_sum(p, p), a_sum(p, p))
    term3 = a_product(d, minor)
    orient3d = (a_sum(a_sum(term3, term3), term3),) * 2
    term_in = a_product(lift2, minor)
    incircle = (a_sum(a_sum(term_in, term_in), term_in),) * 2
    minor3 = a_sum(a_sum(term3, term3), term3)
    lift3 = a_sum(a_sum(a_product(d, d), a_product(d, d)), a_product(d, d))
    term_is = a_product(lift3, minor3)
    insphere = (a_sum(a_sum(term_is, term_is), a_sum(term_is, term_is)),
                a_sum(a_sum(a_sum(term_is, term_is), term_is), term_is))
    return {"orient2d": orient2d, "orient3d": orient3d, "incircle": incircle, "insphere": insphere}


def header_constants():
    """{predicate: (a, b, K, tau exponent)} as bench/float_filter.h defines them."""
    with open(os.path.join(ROOT, HEADER), encoding="utf-8") as file:
        text = file.read()
    constants = {}
    for predicate in PREDICATES:
        match = re.search(
            r"inline constexpr Constants %s = \{\((\d+)\.0f \+ (\d+)\.0f \* u\) \* u, (\d+)\.0f, "
            r"0x1p(-\d+)f\};" % predicate.upper(), text)
        if not match:
            sys.exit(f"{HEADER}: no constants of {predicate} in the expected form")
        constants[predicate] = tuple(int(group) for group in match.groups())
    for name, exponent in (("ALPHA_DIFFERENCES", -148), ("ALPHA_FLOOR", -146)):
        if not re.search(r"inline constexpr float %s = 0x1p%df;" % (name, exponent), text):
            sys.exit(f"{HEADER}: {name} is not 2^{exponent}")
    if "ALPHA_PER_RADIUS = 0x1p-23f * (1.0f + 0x1p-20f);" not in text:
        sys.exit(f"{HEADER}: ALPHA_PER_RADIUS is not 2^-23 (1 + 2^-20)")
    return constants


def derived(predicate, shape, constants):
    """What the derivation needs of the constants of one predicate, and whether they have it."""
    det, permanent = shape
    a, b, K, tau_exponent = constants
    degree, monomials = det.degree, det.monomials
    c = (a + b * U) * U
    c_needed = ((1 + U) ** det.depth - 1 + (1 + RHO) ** degree - 1) / (1 - U) ** (permanent.depth + 3)
    k_needed = monomials * degree * (1 + RHO) ** (degree - 1) / (1 - U) ** (2 * degree + 1)
    underflow = sum(det.tiny.values()) + 1
    tau = Fraction(2) ** tau_exponent
    ok = (permanent.degree == degree and permanent.monomials == monomials
          and det.tiny == permanent.tiny and max(det.tiny) <= degree - 2
          and c >= c_needed and K >= k_needed and 2 * monomials * degree >= underflow
          and (1 - U) * tau >= (underflow + 3) * ETA0)
    if not ok:
        sys.exit(f"{HEADER}: the constants of {predicate} are smaller than the derivation needs")
    return {"degree": degree, "monomials": monomials, "det_depth": det.depth,
            "permanent_depth": permanent.depth, "a": a, "b": b,
            "b_needed": float((c_needed - a * U) / U ** 2), "K": K, "K_needed": float(k_needed),
            "underflow": underflow, "tau_exponent": tau_exponent,
            "tiny": det.tiny}


def check_alpha():
    """The two alphas are at least what section 3 of the page needs."""
    alpha_d = Fraction(1, 2 ** 148)
    if alpha_d < (1 + V) * ETA0 + 2 * ETA0:
        sys.exit("ALPHA_DIFFERENCES is too small")
    per_radius, floor = Fraction(1, 2 ** 23) * (1 + Fraction(1, 2 ** 20)), Fraction(1, 2 ** 146)
    if (1 - U) ** 2 * per_radius < 2 * RHO or (1 - U) * (floor - ETA0) < (2 * (1 + V) + 2) * ETA0:
        sys.exit("alpha_of_radius() is too small")


# ---------------------------------------------------------------------------
# Files
# ---------------------------------------------------------------------------
def load(name, required=True):
    path = os.path.join(RESULTS, name)
    if not os.path.isfile(path):
        if required:
            sys.exit(f"bench/results/{name} is missing")
        return None
    with open(path, encoding="utf-8") as file:
        return json.load(file)


def merge_census(paths, out_path):
    parts = []
    for path in paths:
        with open(path, encoding="utf-8") as file:
            parts.append(json.load(file))
    context = parts[0]["context"]
    for part in parts[1:]:
        if part["context"] != context:
            sys.exit("the parts were not written with the same seed, scale and --oracle-every")

    def order(stream):
        return (0 if stream["suite"] == "standard" else 1, INPUTS.index(stream["input"]))

    streams = [stream for part in parts for stream in part["streams"]]
    keys = [(stream["suite"], stream["workload"], stream["input"]) for stream in streams]
    if len(set(keys)) != len(keys):
        sys.exit("a stream occurs in two parts")
    streams.sort(key=order)  # stable: the order of the suite within an input
    lines = ["{", '  "context": {']
    items = list(context.items())
    for index, (key, value) in enumerate(items):
        lines.append(f"    {json.dumps(key)}: {json.dumps(value)}" + ("," if index + 1 < len(items) else ""))
    lines += ["  },", '  "streams": [']
    for index, stream in enumerate(streams):
        head = {key: value for key, value in stream.items() if key != "predicates"}
        lines.append("    {" + json.dumps(head)[1:-1] + ",")
        lines.append('     "predicates": {')
        predicates = list(stream["predicates"].items())
        for position, (predicate, counts) in enumerate(predicates):
            lines.append(f"      {json.dumps(predicate)}: {json.dumps(counts)}"
                         + ("," if position + 1 < len(predicates) else ""))
        lines.append("     }}" + ("," if index + 1 < len(streams) else ""))
    lines += ["  ]", "}"]
    with open(out_path, "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join(lines) + "\n")


# ---------------------------------------------------------------------------
# Formatting
# ---------------------------------------------------------------------------
def share(part, whole):
    """A share in percent, three significant digits."""
    if part == 0:
        return "0"
    if part == whole:
        return "100"
    value = 100.0 * part / whole
    if value >= 99.95 and part < whole:
        return f"{value:.3f}" if value < 99.9995 else ">99.999"
    if value >= 10:
        return f"{value:.1f}"
    if value >= 1:
        return f"{value:.2f}"
    if value >= 0.1:
        return f"{value:.3f}"
    if value >= 0.01:
        return f"{value:.4f}"
    if value >= 0.001:
        return f"{value:.5f}"
    return "<0.001"


def cannot(counts, key):
    """Percent of the calls that the filter `key` does not certify."""
    return share(counts["calls"] - counts[key], counts["calls"])


def cycles(value):
    return f"{value:,.0f}" if value >= 100 else f"{value:.1f}" if value >= 10 else f"{value:.2f}"


def signed(value):
    return ("+" if value >= 0 else "−") + cycles(abs(value))


def family(workload):
    """delaunay2d_rotated_grid -> rotated_grid."""
    return workload.split("_", 1)[1]


def and_list(items):
    """a; a and b; a, b and c."""
    items = list(items)
    return items[0] if len(items) == 1 else ", ".join(items[:-1]) + " and " + items[-1]


def unsupported(what):
    """The files no longer show what a generated sentence says in fixed words: the sentence,
    and what the page concludes from it, has to be written again."""
    sys.exit(f"the timing files do not show what the page says: {what}")


def rows_of(census, suite, selected_input="as_generated"):
    """(predicate, stream, counts) in table order: by predicate, then by stream."""
    return [(predicate, stream, stream["predicates"][predicate])
            for predicate in PREDICATES for stream in census["streams"]
            if stream["suite"] == suite and stream["input"] == selected_input
            and predicate in stream["predicates"]]


# ---------------------------------------------------------------------------
# Tables
# ---------------------------------------------------------------------------
def constants_table(derivation):
    lines = ["| predicate | degree | monomials N | depth of `det` | depth of `permanent` | "
             "`c` | smallest `c` the derivation allows | `K` | smallest `K` | underflow constant "
             "| `tau` |",
             "|---|--:|--:|--:|--:|---|---|--:|--:|--:|---|"]
    for predicate in PREDICATES:
        d = derivation[predicate]
        lines.append(
            f"| `{predicate}` | {d['degree']} | {d['monomials']} | {d['det_depth']} | "
            f"{d['permanent_depth']} | ({d['a']} + {d['b']}u)u | ({d['a']} + {d['b_needed']:.2f}u)u | "
            f"{d['K']} | {d['K_needed']:.5f} | {d['underflow']} | 2^{d['tau_exponent']} |")
    return "\n".join(lines) + "\n"


def underflow_table(derivation):
    def polynomial(tiny):
        terms = []
        for power in sorted(tiny, reverse=True):
            terms.append(str(tiny[power]) + ("" if power == 0 else " B" if power == 1 else f" B^{power}"))
        return " + ".join(terms)

    lines = ["| predicate | underflow of `det`, and of `permanent`, in units of η₀ | at B = 1, plus 1 |",
             "|---|---|--:|"]
    for predicate in PREDICATES:
        d = derivation[predicate]
        lines.append(f"| `{predicate}` | {polynomial(d['tiny'])} | {d['underflow']} |")
    return "\n".join(lines) + "\n"


def soundness_table(soundness):
    sections = {section["section"]: section["rows"] for section in soundness["sections"]}
    names = list(sections)
    short = ["corpus", "corpus as floats", "exponent sweep", "one exponent per axis",
             "one exponent per coordinate", "Delaunay streams", "directed"]
    if len(names) != len(short) or not names[-1].startswith("directed"):
        sys.exit("float-filter-soundness.json: unexpected sections")
    lines = ["| predicate | variant | " + " | ".join(short) + " | evaluations | of them certified |",
             "|---|---|" + "--:|" * (len(short) + 2)]
    total = certified = 0
    for predicate in PREDICATES:
        for variant in ("D", "C centre", "C zero", "C far"):
            cells, evaluations, sure = [], 0, 0
            for name in names:
                row = [r for r in sections[name]
                       if r["predicate"] == predicate and r["variant"] == variant]
                if not row:
                    cells.append("-")
                    continue
                if row[0]["violations"] or row[0]["wrong_signs"]:
                    sys.exit(f"float-filter-soundness.json: {predicate} {variant} has a violation")
                cells.append(f"{row[0]['needs']:.3f}")
                evaluations += row[0]["evaluations"]
                sure += row[0]["certified"]
            total += evaluations
            certified += sure
            lines.append(f"| `{predicate}` | {variant} | " + " | ".join(cells)
                         + f" | {evaluations:,} | {sure:,} |")
    rule = soundness["double_rule"]
    if (rule["corpus_wrong_signs"] or rule["rescaled_wrong_signs"]
            or rule["values_differing_from_the_library"]
            or rule["certified_that_the_library_decides_elsewhere"]):
        sys.exit("float-filter-soundness.json: the binary64 rule is not the library's first filter")
    # The totals are those of the rows per predicate, which the tests compare with what they
    # compute.
    by_predicate = soundness["double_rule_by_predicate"]
    if [row["predicate"] for row in by_predicate] != PREDICATES or any(
            rule[key] != sum(row[key] for row in by_predicate) for key in rule):
        sys.exit("float-filter-soundness.json: the counts of the binary64 rule are not the sums "
                 "of its counts per predicate")
    sentence = (
        f"\nIn all: {total:,} evaluations of a binary32 filter in the {soundness['context']['tier']} "
        f"tier, {certified:,} of them certified, no certified sign wrong and no finite estimate "
        "further from the determinant than its error bound. The binary64 batch rule returned the "
        f"library's estimate and error bound, bit for bit, on all {rule['corpus_cases']:,} corpus "
        f"cases, certified {rule['corpus_certified']:,} of them (the library's first test decides "
        f"{rule['library_first_test']:,}: it also certifies zeros of `orient2d`), and on the "
        f"{rule['rescaled_cases']:,} cases of the slice rescaled over the exponent range of "
        f"binary64 it certified {rule['rescaled_certified']:,}, none with a wrong sign.\n")
    return "\n".join(lines) + "\n" + sentence


def headroom_sentence(soundness):
    """The largest share of its bound that any evaluation needs, with and without the directed inputs."""
    def largest(predicate, variants, directed):
        return max(row["needs"] for section in soundness["sections"] for row in section["rows"]
                   if row["predicate"] == predicate and row["variant"] in variants
                   and (directed or not section["section"].startswith("directed")))

    def per_predicate(variants, directed):
        return " / ".join(f"{largest(predicate, variants, directed):.3f}" for predicate in PREDICATES)

    names = " / ".join(f"`{predicate}`" for predicate in PREDICATES)
    c_variants = ("C centre", "C zero", "C far")
    return ("The largest share of its bound that any evaluation of the "
            f"{soundness['context']['tier']} tier needs, {names}: variant D "
            f"{per_predicate(('D',), True)}; variant C, with whichever origin, "
            f"{per_predicate(c_variants, True)}. Without the directed inputs: variant D "
            f"{per_predicate(('D',), False)}; variant C {per_predicate(c_variants, False)}.\n")


# What the result file calls the evaluations a negative control counts
# ("<inputs>, <variant>"), and what the page calls them.
CONTROL_PARTS = {
    "directed, D": "variant D on the directed inputs",
    "corpus, D": "variant D on the corpus",
    "corpus, C centre": "variant C with the origin at the centre on the corpus",
    "directed, C zero": "variant C with the origin at zero on the directed inputs",
    "corpus, C far": "variant C with the origin far away on the corpus",
    "exponent sweep, D": "variant D on the exponent sweep",
    "one exponent per axis, D": "variant D with one exponent per axis",
    "one exponent per coordinate, D": "variant D with one exponent per coordinate",
}


def controls_table(soundness):
    """The negative controls: the divisors the test uses (read from its source), and what each
    control counts and how much of it it finds (from the result file)."""
    path = os.path.join("tests", "test_float_filter.cpp")
    with open(os.path.join(ROOT, path), encoding="utf-8") as file:
        text = file.read()

    def divisors(name):
        match = re.search(r"const float %s\[NUM_PREDS\] = \{([^}]*)\};" % name, text)
        if not match:
            sys.exit(f"{path}: no {name} in the expected form")
        values = [float(value.strip().rstrip("f")) for value in match.group(1).split(",")]
        if len(values) != len(PREDICATES) or any(value != int(value) for value in values):
            sys.exit(f"{path}: {name} is not one whole number per predicate")
        return " / ".join(str(int(value)) for value in values)

    names = " / ".join(f"`{predicate}`" for predicate in PREDICATES)
    loosened = {
        "relative": f"`c` divided by {divisors('RELATIVE_DIVISOR')}",
        "narrowing": f"`K` divided by {divisors('NARROWING_DIVISOR')}",
        "underflow": "`alpha` without its 2^-148 (D) or 2^-146 (C), and `tau = 0`",
    }
    rows = {(row["control"], row["predicate"]): row for row in soundness["controls"]}
    if set(rows) != {(control, predicate) for control in loosened for predicate in PREDICATES}:
        sys.exit("float-filter-soundness.json: not every control has a row for every predicate")
    lines = [f"| control | what is loosened ({names}) | evaluations it counts | of them violate "
             f"the bound or certify a wrong sign ({names}) |",
             "|---|---|---|--:|"]
    alone = {}
    for control, what in loosened.items():
        mine = [rows[(control, predicate)] for predicate in PREDICATES]
        parts = [key for key in mine[0] if key not in ("control", "predicate", "caught")]
        for row in mine:
            if [key for key in row if key not in ("control", "predicate", "caught")] != parts \
                    or row["caught"] != sum(row[part] for part in parts):
                sys.exit(f"float-filter-soundness.json: the counts of the control {control} "
                         "do not add up")
            if row["caught"] <= 0:
                sys.exit(f"float-filter-soundness.json: the control {control} catches nothing "
                         f"for {row['predicate']}")
        for index, part in enumerate(parts):
            if part not in CONTROL_PARTS:
                sys.exit(f"float-filter-soundness.json: unknown part {part!r} of a control")
            lines.append(f"| {'`' + control + '`' if index == 0 else ''} | "
                         f"{what if index == 0 else ''} | {CONTROL_PARTS[part]} | "
                         + " / ".join(f"{row[part]:,}" for row in mine) + " |")
        directed = [part for part in parts if part.startswith("directed")]
        if directed:
            alone[control] = [f"`{row['predicate']}`" for row in mine
                              if row["caught"] == sum(row[part] for part in directed)]

    def only_directed(control):
        found = alone[control]
        return (f"`{control}` for " + ("no predicate" if not found else "every predicate"
                                       if len(found) == len(PREDICATES) else and_list(found)))

    sentence = ("\nA control passes only if, for every predicate, its counts add up to more than "
                "zero. Caught by the directed inputs alone, with nothing found on the corpus: "
                + "; ".join(only_directed(control) for control in alone) + ".\n")
    return "\n".join(lines) + "\n" + sentence


def census_table(census, suite, selected_input, origin_zero):
    name = "workload" if suite == "standard" else "point set"
    lines = [f"| predicate | {name} | calls | exactly zero | library's first test | "
             "binary64 batch filter | D | C" + (" | C, origin zero |" if origin_zero else " |"),
             "|---|---|--:|--:|--:|--:|--:|--:|" + ("--:|" if origin_zero else "")]
    for predicate, stream, counts in rows_of(census, suite, selected_input):
        label = stream["workload"] if suite == "standard" else family(stream["workload"])
        cells = [share(counts["zero"], counts["calls"]), cannot(counts, "library_first_test"),
                 cannot(counts, "double_batch"), cannot(counts, "d"), cannot(counts, "c")]
        if origin_zero:
            cells.append(cannot(counts, "c_origin_zero"))
        lines.append(f"| `{predicate}` | `{label}` | {counts['calls']:,} | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def translated_table(census):
    inputs = ["as_generated", "translated_5", "translated_10", "translated_20"]
    labels = ["not translated", "by 2^5 extents", "by 2^10 extents", "by 2^20 extents"]
    lines = ["| predicate | point set | D, " + " | D, ".join(labels[1:]) + " | "
             + " | ".join(f"C, {label}: re-centred | origin zero" for label in labels) + " |",
             "|---|---|" + "--:|" * (3 + 2 * len(inputs))]
    by_input = {name: {(p, s["workload"]): c for p, s, c in rows_of(census, "delaunay", name)}
                for name in inputs}
    for predicate, stream, _ in rows_of(census, "delaunay"):
        key = (predicate, stream["workload"])
        cells = [cannot(by_input[name][key], "d") for name in inputs[1:]]
        for name in inputs:
            cells += [cannot(by_input[name][key], "c"), cannot(by_input[name][key], "c_origin_zero")]
        lines.append(f"| `{predicate}` | `{family(stream['workload'])}` | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def tighter_table(census):
    lines = ["| predicate | point set | C | conversion term / 4 | / 16 | / 64 | no conversion term | "
             "the estimate has no or the wrong sign | D | D: the estimate has no or the wrong sign |",
             "|---|---|--:|--:|--:|--:|--:|--:|--:|--:|"]
    for selected_input, suffix in (("as_generated", ""), ("as_floats", ", as floats")):
        for predicate, stream, counts in rows_of(census, "delaunay", selected_input):
            calls = counts["calls"]
            cells = [cannot(counts, "c")]
            cells += [share(calls - counts["c_tighter"][key], calls) for key in ("4", "16", "64")]
            cells += [cannot(counts, "c_without_conversion_term"),
                      cannot(counts, "c_estimate_has_sign"), cannot(counts, "d"),
                      cannot(counts, "d_estimate_has_sign")]
            lines.append(f"| `{predicate}` | `{family(stream['workload'])}`{suffix} | "
                         + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def census_sentence(census):
    calls = checked = 0
    for stream in census["streams"]:
        for predicate, counts in stream["predicates"].items():
            if counts["wrong"] or counts["oracle_mismatches"]:
                sys.exit(f"float-filter-census.json: {stream['workload']} ({stream['input']}) "
                         f"{predicate}: a certified sign is wrong, or the library's is")
            calls += counts["calls"]
            checked += counts["oracle_checked"]
    streams = len(census["streams"])
    every = census["context"]["oracle_every"]
    return (f"The committed census counts {calls:,} calls in {streams} streams. No filter certified "
            "a sign other than the library's on any of them, and the library's sign was compared "
            f"with the exact oracle on {checked:,} of them (every {every}th call of each predicate "
            "and stream) without a difference.\n")


class Timing:
    """One timing file of tools/float_filter_bench.py, checked."""

    def __init__(self, name, stride):
        self.name = name
        data = load(name)
        self.context = context = data["context"]
        if context["primary_metric"] != "cycles":
            sys.exit(f"{name} was not measured in CPU cycles")
        if context.get("column_stride") != stride:
            sys.exit(f"{name}: the columns of a chunk are not {stride} values apart")
        if not context.get("same_chunks"):
            sys.exit(f"{name}: the kernels of a stream were not timed on the same chunks")
        self.benchmarks = {(b["predicate"], b["workload"], b["kernel"]): b for b in data["benchmarks"]}
        self.streams = {(s["predicate"], s["workload"]): s for s in data["streams"]}
        for benchmark in data["benchmarks"]:
            if "cycles" not in benchmark:
                sys.exit(f"{name}: {benchmark['name']} was not measured")
        self.check_chunks()
        # Rows of the file, and those of them with two kept samples of every chunk.
        self.rows = len(data["benchmarks"])
        self.rows_with_two = sum(1 for b in data["benchmarks"] if b["samples_per_chunk_min"] >= 2)
        for predicate in PREDICATES:
            if (predicate, "uniform") not in self.streams:
                sys.exit(f"{name}: {predicate} was not timed on `uniform`")

    def check_chunks(self):
        """Every stream, not only the flag of the file: it is marked as compared on common
        chunks, each of its kernels was combined over that many chunks, and its counts of calls
        are those of that many chunks. (Which chunks they are is not in the file: the driver
        takes the same ones for every kernel of a stream, tools/float_filter_bench.py and its
        self-test.)"""
        kernels = {}
        for (predicate, workload, kernel), benchmark in self.benchmarks.items():
            kernels.setdefault((predicate, workload), {})[kernel] = benchmark
        if set(kernels) != set(self.streams):
            sys.exit(f"{self.name}: its streams and its benchmarks are not of the same streams")
        chunk_calls = self.context["chunk_calls"]
        for (predicate, workload), stream in self.streams.items():
            where = f"{self.name}: {predicate}/{workload}"
            compared = stream.get("chunks_compared", 0)
            if not stream.get("same_chunks") or not 0 < compared <= stream["chunks"]:
                sys.exit(f"{where}: its kernels were not timed on the same chunks")
            if stream["calls"] != compared * chunk_calls:
                sys.exit(f"{where}: its calls are not those of the {compared} chunks its kernels "
                         "are compared on")
            if set(kernels[(predicate, workload)]) != set(KERNELS):
                sys.exit(f"{where}: not every kernel was timed")
            for kernel, benchmark in kernels[(predicate, workload)].items():
                units = compared * chunk_calls
                if benchmark.get("chunks") != compared or (
                        benchmark["unit"] == "call" and benchmark.get("units") != units):
                    sys.exit(f"{where}: `{kernel}` was combined over {benchmark.get('chunks')} "
                             f"chunks, the stream is compared on {compared}: its kernels were "
                             "not timed on the same chunks")

    def has(self, predicate, workload):
        return (predicate, workload) in self.streams

    def cost(self, predicate, workload, kernel):
        """Cycles per call (per coordinate for `narrow`)."""
        return self.benchmarks[(predicate, workload, kernel)]["cycles"]

    def fails(self, predicate, workload, kernel):
        """The share of the timed calls that the filter of `kernel` does not certify."""
        stream = self.streams[(predicate, workload)]
        return stream["not_certified"][kernel] / stream["calls"]

    def kernel(self, predicate, kernel):
        """A batch kernel alone: on `uniform`, where the scalar call is measured too."""
        return self.cost(predicate, "uniform", kernel)

    def first_filter(self, predicate):
        """L_A: the library's scalar call where its first filter decides every call."""
        return self.cost(predicate, "uniform", "library")

    def second_pass(self, predicate):
        """What the second pass costs when it has nothing to hand on: on `uniform`, where the
        binary64 batch filter certifies every call, that filter then the library minus the filter."""
        return (self.cost(predicate, "uniform", "double_then_library")
                - self.cost(predicate, "uniform", "double"))

    def alone(self, predicate, workload):
        return self.cost(predicate, workload, "library")

    def pipeline(self, predicate, workload, kernel):
        return self.cost(predicate, workload, kernel + "_then_library")

    def saved(self, predicate, workload, kernel):
        """Cycles per call that the filter in front saves against the scalar call alone."""
        return self.alone(predicate, workload) - self.pipeline(predicate, workload, kernel)

    def model(self, predicate, workload, kernel):
        """The simple accounting: a certified call saves L_A, every other call costs what it
        costs in the scalar loop."""
        return (self.kernel(predicate, kernel) + self.second_pass(predicate)
                + self.alone(predicate, workload)
                - (1.0 - self.fails(predicate, workload, kernel)) * self.first_filter(predicate))


def load_timings():
    """[(compiler, label, {layout suffix: Timing})]: the first compiler with both layouts."""
    compilers = []
    for index, (compiler, label) in enumerate(COMPILERS):
        layouts = {}
        for suffix, _, stride in LAYOUTS:
            name = f"float-filter-batch-{MACHINE}-{compiler}{suffix}.json"
            if os.path.isfile(os.path.join(RESULTS, name)):
                layouts[suffix] = Timing(name, stride)
            elif index == 0:
                sys.exit(f"bench/results/{name} is missing")
        if "" in layouts:
            compilers.append((compiler, label, layouts))
    first = compilers[0][2]
    if set(first[""].streams) != set(first[LAYOUTS[1][0]].streams):
        sys.exit("the two column layouts of the first compiler were not timed on the same streams")
    for _, label, layouts in compilers[1:]:
        if set(layouts[""].streams) != set(first[""].streams):
            sys.exit(f"{label} was not timed on the streams of {compilers[0][1]}")
    check_coverage(first[""])
    return compilers


# A statement about where a filter in front pays needs pipelines that were
# timed where the filter fails often: a stream on which variant D does not
# certify between these shares of the calls, for every predicate.
COVERAGE = (0.05, 0.5)


def check_coverage(timing):
    for predicate in PREDICATES:
        shares = [timing.fails(p, workload, "d") for p, workload in timing.streams if p == predicate]
        if not any(COVERAGE[0] <= share <= COVERAGE[1] for share in shares):
            sys.exit(f"{timing.name}: no pipeline of {predicate} was timed on a stream on which "
                     f"variant D fails on {100 * COVERAGE[0]:.0f}% to {100 * COVERAGE[1]:.0f}% of "
                     "the calls (the largest share timed is "
                     f"{100 * max(shares):.1f}%): the page cannot say where a filter in front pays")


def timed_streams(timing, census, predicate):
    """The workloads `predicate` was timed on, in the order of the suites."""
    order = []
    for stream in census["streams"]:
        if stream["input"] == "as_generated" and stream["workload"] not in order:
            order.append(stream["workload"])
    return [workload for workload in order if timing.has(predicate, workload)]


def ratio_words(alone, pipeline):
    """`1.63x` or `0.76x: slower`."""
    ratio = alone / pipeline
    return f"{ratio:.2f}x" + ("" if ratio >= 1.0 else ": slower")


# A pipeline is called faster or slower than the scalar call if it differs
# from it by at least this share. The run-to-run variation of most rows of
# the files is well below it and that of some is above it: the page counts
# those rows (spread_sentence()), so a verdict near the threshold can change
# from one measurement to the next.
THRESHOLD = 0.02


def verdict(timing, predicate, workload, kernel):
    """+1 faster, -1 slower, 0 within THRESHOLD of the scalar call alone."""
    ratio = timing.pipeline(predicate, workload, kernel) / timing.alone(predicate, workload)
    return 1 if ratio <= 1.0 - THRESHOLD else -1 if ratio >= 1.0 + THRESHOLD else 0


def speed(timing, predicate, workload, kernel):
    """The scalar call alone over the pipeline: below 1 the filter in front is slower."""
    return timing.alone(predicate, workload) / timing.pipeline(predicate, workload, kernel)


def speeds(timing, streams, kernel):
    """`1.13x` or `1.13x to 1.14x`: the speeds of a filter in front on several streams."""
    numbers = [speed(timing, predicate, workload, kernel) for predicate, workload in streams]
    low, high = f"{min(numbers):.2f}x", f"{max(numbers):.2f}x"
    return low if low == high else f"{low} to {high}"


def both_layouts(first, streams, kernel):
    """The speeds of a filter in front in the first layout; in the second."""
    return "; ".join(speeds(first[suffix], streams, kernel) for suffix, _, _ in LAYOUTS)


def stream_names(streams):
    """`incircle` on `a`, `b` and `c`, `insphere` on `d`: grouped by predicate, in table order."""
    groups = []
    for predicate in PREDICATES:
        workloads = [f"`{workload}`" for p, workload in streams if p == predicate]
        if workloads:
            groups.append(f"`{predicate}` on {and_list(workloads)}")
    return ", ".join(groups)


def timing_table(compilers):
    lines = []
    for _, label, layouts in compilers:
        lines += [f"**{label}**, CPU cycles per call on `uniform` (kernels: "
                  f"{layouts[''].context['kernels']}):", "",
                  "| predicate | columns of a chunk | library, scalar call | binary64 filter, 2 lanes | "
                  "D, 4 lanes | C, 4 lanes | binary64 filter over D | over C | pass 2 | "
                  "narrowing, per coordinate |",
                  "|---|---|--:|--:|--:|--:|--:|--:|--:|--:|"]
        for predicate in PREDICATES:
            for suffix, layout, _ in LAYOUTS:
                if suffix not in layouts:
                    continue
                timing = layouts[suffix]
                double, d, c, narrow = (timing.kernel(predicate, kernel)
                                        for kernel in ("double", "d", "c", "narrow"))
                lines.append(
                    f"| `{predicate}` | {layout} | {cycles(timing.first_filter(predicate))} | "
                    f"{cycles(double)} | {cycles(d)} | {cycles(c)} | {double / d:.2f}x | "
                    f"{double / c:.2f}x | {cycles(timing.second_pass(predicate))} | {cycles(narrow)} |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def layout_change(first, predicates, kernels=("double", "d", "c")):
    """(smallest, largest) relative change of the kernels' cost from the first layout to the second."""
    a, b = first[LAYOUTS[0][0]], first[LAYOUTS[1][0]]
    changes = [b.kernel(predicate, kernel) / a.kernel(predicate, kernel) - 1.0
               for predicate in predicates for kernel in kernels]
    return min(changes), max(changes)


def spread_sentence(compilers):
    """Runs, how much a kernel's cost differs between the streams, the noise, the load."""
    first = compilers[0][2]
    parts = []
    for suffix, layout, _ in LAYOUTS:
        timing = first[suffix]
        worst = max(abs(timing.cost(predicate, workload, kernel) / timing.kernel(predicate, kernel) - 1.0)
                    for (predicate, workload) in timing.streams for kernel in ("double", "d", "c"))
        parts.append(f"{100 * worst:.1f}% (columns {layout})")
    every = [timing for _, _, layouts in compilers for timing in layouts.values()]
    runs = sorted({timing.context["runs"] for timing in every})
    rows = sum(timing.rows for timing in every)
    two = sum(timing.rows_with_two for timing in every)
    typical = max(timing.context["noise_cv_percent_median"] for timing in every)
    variations = [(benchmark["cycles_cv_percent"], benchmark["name"])
                  for timing in every for benchmark in timing.benchmarks.values()]
    noisy = [variation for variation in variations if variation[0] > 100 * THRESHOLD]
    worst_row = max(variations)
    loads = [timing.context[key] for timing in every
             for key in ("load_avg_1min_before", "load_avg_1min_after")]
    streams = len(first[""].streams)
    return (f"{' or '.join(str(count) for count in runs)} fresh processes per file, two for each "
            "of the eight rotations of the kernels over the chunks, so that every kernel was "
            f"timed on every chunk of a stream in two processes ({two:,} of the {rows:,} rows of "
            "the files have both samples of every chunk, the others at least one). A batch kernel has no "
            f"branch that depends on its input: over the {streams} streams of the first compiler "
            f"its cost differs from that on `uniform` by at most {' and '.join(parts)}. The "
            "run-to-run variation of a row (each process's total over the medians' total on its "
            f"chunks) is at most {typical:.1f}% in the median of a file; it is above "
            f"{100 * THRESHOLD:.0f}% for {len(noisy)} rows, the most for `{worst_row[1]}` "
            f"({worst_row[0]:.1f}%). The load average during the measurements was "
            f"{min(loads):.0f} to {max(loads):.0f}.\n")


def check_nesting(census):
    """band_share() reads the difference of two counts as a count of calls: the calls the
    binary64 batch filter does not certify must be among those variant D does not certify."""
    for stream in census["streams"]:
        for predicate, counts in stream["predicates"].items():
            if counts["d_not_double"]:
                sys.exit(f"float-filter-census.json: {stream['workload']} ({stream['input']}) "
                         f"{predicate}: variant D certifies a call that the binary64 batch filter "
                         "does not")


def band_share(timing, predicate, workload):
    """Of the calls variant D hands on: the share the binary64 batch filter certifies (the band
    between the two precisions), or None if D hands on none. In the census no call is certified
    by D and not by the binary64 batch filter (check_nesting)."""
    stream = timing.streams[(predicate, workload)]
    handed_on = stream["not_certified"]["d"]
    if not handed_on:
        return None
    return max(0, handed_on - stream["not_certified"]["double"]) / handed_on


def percent_cell(value):
    """A share (0 to 1, or None) as a table cell in percent."""
    return "-" if value is None else share(round(value * 10 ** 9), 10 ** 9)


def pipeline_table(timing, census, with_first_test=False):
    """Measured: the scalar call alone against a filter in front of it."""
    lines = ["| predicate | calls | not certified, %: binary64 batch filter | D | C | "
             "of the calls D hands on: certified by the binary64 batch filter, % | library alone | "
             "cycles saved per call by the binary64 batch filter, then library | D, then library | "
             "C, then library |",
             "|---|---|--:|--:|--:|--:|--:|--:|--:|--:|"]
    for predicate in PREDICATES:
        for workload in timed_streams(timing, census, predicate):
            stream = timing.streams[(predicate, workload)]
            cells = [share(stream["not_certified"][kernel], stream["calls"]) for kernel, _ in FILTERS]
            cells.append(percent_cell(band_share(timing, predicate, workload)))
            cells.append(cycles(timing.alone(predicate, workload)))
            cells += [signed(timing.saved(predicate, workload, kernel)) for kernel, _ in FILTERS]
            lines.append(f"| `{predicate}` | `{workload}` | " + " | ".join(cells) + " |")
    text = "\n".join(lines) + "\n"
    return text + "\n" + first_test_sentence(timing, census) if with_first_test else text


def first_test_sentence(timing, census):
    """Which handed-on calls the library decides in its first test: those of the sixth column of
    the pipeline table, and for `orient2d` also calls that no error bound certifies."""
    without_bound = []
    for predicate in PREDICATES:
        for workload in timed_streams(timing, census, predicate):
            stream = timing.streams[(predicate, workload)]
            failed, easy = stream["not_certified"], stream["handed_on_easy"]
            # Decided by the library's first test although the binary64 batch filter does not
            # certify them.
            extra = easy["double"]
            if easy["d"] != failed["d"] - failed["double"] + extra:
                sys.exit(f"{timing.name}: {predicate}/{workload}: the calls that variant D hands "
                         "on and the library's first test decides are not those the binary64 "
                         "batch filter certifies and those of the first test's own branch")
            if extra:
                if predicate != "orient2d":
                    unsupported(f"the library's first test of {predicate} decides calls of "
                                f"{workload} that the binary64 batch filter does not certify")
                without_bound.append(
                    f"{extra:,} of {failed['d']:,} on `{workload}`"
                    + (f" ({percent(extra, failed['d'])})" if 1000 * extra >= failed["d"] else ""))
    if not without_bound:
        unsupported("no timed stream of orient2d has a call that only the first test's branch "
                    "for zero products decides")
    others = and_list(f"`{predicate}`" for predicate in PREDICATES if predicate != "orient2d")
    return ("The share in the sixth column is of calls that the library then decides in its "
            f"first filter. For {others} every other call that D hands on goes on to the "
            "stages behind that filter, on every timed stream. For `orient2d` the library's first "
            "test also decides calls that no error bound certifies, by its branch for two "
            "products with a zero factor "
            "([section 7](#7-the-binary64-filter-of-the-comparison)), and those do not go on "
            f"either: of the calls that D hands on, {and_list(without_bound)}.\n")


def where_table(first, census):
    """Per predicate and filter: on how many timed streams it pays in front, and at which p."""
    lines = ["| predicate | filter in front | columns of a chunk | timed streams | faster on | "
             "largest `p` among them | slower on | smallest `p` among them | within 2% on |",
             "|---|---|---|--:|--:|--:|--:|--:|--:|"]
    for predicate in PREDICATES:
        for kernel, label in FILTERS:
            for suffix, layout, _ in LAYOUTS:
                timing = first[suffix]
                streams = timed_streams(timing, census, predicate)
                groups = {1: [], -1: [], 0: []}
                for workload in streams:
                    groups[verdict(timing, predicate, workload, kernel)].append(
                        timing.fails(predicate, workload, kernel))
                lines.append(
                    f"| `{predicate}` | {label} | {layout} | {len(streams)} | {len(groups[1])} | "
                    f"{percent_cell(max(groups[1])) if groups[1] else '-'} | {len(groups[-1])} | "
                    f"{percent_cell(min(groups[-1])) if groups[-1] else '-'} | {len(groups[0])} |")
    # What the timed streams cover.
    main = first[LAYOUTS[0][0]]
    shares = [main.fails(predicate, workload, "d") for predicate, workload in main.streams]
    between = sum(1 for value in shares if COVERAGE[0] <= value <= COVERAGE[1])
    sentence = (f"\n`p` is the share of the timed calls that the filter of the row does not "
                "certify; where the largest `p` of the streams on which a filter in front is "
                "faster is above the smallest `p` of those on which it is slower, no share "
                f"separates the two. Over the {len(shares)} timed streams (a predicate on a "
                f"workload) variant D hands on {percent_cell(min(shares))}% to "
                f"{percent_cell(max(shares))}% of the calls; on {between} of them it is between "
                f"{100 * COVERAGE[0]:.0f}% and {100 * COVERAGE[1]:.0f}%.\n")
    return "\n".join(lines) + "\n" + sentence


# The simple accounting is compared with the measurement where a filter
# hands on at least this share of the calls.
MODEL_ROWS = 0.01


def model_table(first, census):
    """The simple accounting against the measurement, per call that is handed on."""
    lines = ["| predicate | calls | filter in front | handed on, % | of them certified by the "
             "binary64 batch filter, % | columns back to back: measured | model | difference per "
             "handed-on call | columns 8,328 apart: measured | model | difference per handed-on "
             "call |",
             "|---|---|---|--:|--:|--:|--:|--:|--:|--:|--:|"]
    main = first[LAYOUTS[0][0]]
    for predicate in PREDICATES:
        for workload in timed_streams(main, census, predicate):
            for kernel, label in FILTERS[:2]:
                handed_on = main.fails(predicate, workload, kernel)
                if handed_on < MODEL_ROWS:
                    continue
                cells = [percent_cell(handed_on),
                         percent_cell(band_share(main, predicate, workload)) if kernel == "d" else "0"]
                for suffix, _, _ in LAYOUTS:
                    timing = first[suffix]
                    measured = timing.pipeline(predicate, workload, kernel)
                    model = timing.model(predicate, workload, kernel)
                    per_call = (measured - model) / timing.fails(predicate, workload, kernel)
                    cells += [cycles(measured), cycles(model), signed(per_call)]
                lines.append(f"| `{predicate}` | `{workload}` | {label} | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def model_sentence(first, census):
    """The range of the error of the simple accounting. (The shares it would give as break-even
    points are not on the page: they are not break-even points.)"""
    main = first[LAYOUTS[0][0]]
    errors = {suffix: [] for suffix, _, _ in LAYOUTS}
    for predicate in PREDICATES:
        for workload in timed_streams(main, census, predicate):
            if main.fails(predicate, workload, "d") < MODEL_ROWS:
                continue
            for suffix, _, _ in LAYOUTS:
                timing = first[suffix]
                errors[suffix].append((timing.pipeline(predicate, workload, "d")
                                       - timing.model(predicate, workload, "d"))
                                      / timing.fails(predicate, workload, "d"))
    ranges = " and ".join(
        f"{signed(min(errors[suffix]))} to {signed(max(errors[suffix]))} cycles (columns {layout})"
        for suffix, layout, _ in LAYOUTS)
    return ("**The share that this accounting gives is not a break-even point.** On the streams "
            f"where variant D hands on at least {100 * MODEL_ROWS:.0f}% of the calls, the "
            f"measured pipeline with D in front differs from the accounting by {ranges} per call "
            "that is handed on. \"Model\" in the table is the accounting, `kernel + pass 2 + "
            "(library alone) - (1 - p) L_A`, with the costs of section 10 for the same layout "
            "(first compiler):\n")


def model_rows(main, census):
    """The timed streams on which variant D hands on at least MODEL_ROWS of the calls, as
    (band, other). The band between the two precisions: the binary64 batch filter certifies
    more than half of the calls that D hands on."""
    band, other = [], []
    for predicate in PREDICATES:
        for workload in timed_streams(main, census, predicate):
            if main.fails(predicate, workload, "d") < MODEL_ROWS:
                continue
            (band if band_share(main, predicate, workload) > 0.5 else other).append(
                (predicate, workload))
    return band, other


def band_sentence(first, census):
    """The sign of the accounting's error, by the kind of call that variant D hands on."""
    main = first[LAYOUTS[0][0]]
    band, other = model_rows(main, census)

    def errors(streams):
        return [(timing.pipeline(predicate, workload, "d") - timing.model(predicate, workload, "d"))
                / timing.fails(predicate, workload, "d")
                for predicate, workload in streams for timing in first.values()]

    if not band or not other:
        unsupported("variant D hands on at least 1% of the calls on streams of the band and on "
                    "other streams")
    flat_band, flat_other = errors(band), errors(other)
    if min(flat_band) <= 0:
        unsupported("with variant D in front the pipeline is above the accounting on every "
                    "stream of the band, in both layouts")
    if not min(flat_other) < 0 < max(flat_other):
        unsupported("on the streams outside the band the difference from the accounting has "
                    "either sign")
    return (f"On the {len(band)} rows for variant D on which the binary64 batch filter certifies "
            "more than half of the calls that D hands on (the streams of the band between the "
            f"two precisions: {stream_names(band)}), the pipeline is above the accounting in "
            f"both layouts, by {cycles(min(flat_band))} to {cycles(max(flat_band))} cycles per "
            f"handed-on call. On the other {len(other)} rows for variant D the difference has "
            f"either sign: {signed(min(flat_other))} to {signed(max(flat_other))} cycles.\n")


# ---------------------------------------------------------------------------
# The measured sentences of the recommendation (section 11). Their fixed
# words are claims: where the files stop supporting one, unsupported() stops
# the script instead of writing it.
# ---------------------------------------------------------------------------
def nearly_all(timing, census, predicate, kernel):
    """The timed streams of a predicate on which a filter certifies nearly every call: it hands
    on less than MODEL_ROWS of them."""
    return [(predicate, workload) for workload in timed_streams(timing, census, predicate)
            if timing.fails(predicate, workload, kernel) < MODEL_ROWS]


def verdicts(first, streams, kernel):
    """The verdicts (+1 faster, -1 slower, 0 within 2%) of a filter in front over these streams
    and both layouts, as a set."""
    return {verdict(timing, predicate, workload, kernel)
            for predicate, workload in streams for timing in first.values()}


def counts_of(streams_by_predicate, main, census):
    """`5, 5, 4, 4 of the 11 timed streams of `orient2d` / ...`."""
    timed = sorted({len(timed_streams(main, census, predicate)) for predicate in PREDICATES})
    names = " / ".join(f"`{predicate}`" for predicate in PREDICATES)
    return (", ".join(str(len(streams_by_predicate[predicate])) for predicate in PREDICATES)
            + f" of the {' or '.join(str(count) for count in timed)} timed streams of {names}")


def recommendation_two(first, census):
    """Where the binary64 batch filter in front pays, and where a second pass costs more than
    the scalar loop."""
    main = first[LAYOUTS[0][0]]
    easy = {predicate: nearly_all(main, census, predicate, "double") for predicate in PREDICATES}
    # Where it certifies nearly every call the filter in front is slower for
    # orient2d and never slower for the other three; "faster" is more than
    # THRESHOLD, and a stream on which it is within THRESHOLD in one layout is
    # named with that layout (a pipeline of insphere that costs 0.978 to 0.981
    # of the scalar call is on either side of it from one measurement to the
    # next).
    within = {}  # predicate -> ["`workload` with the columns LAYOUT (SPEED)"]
    for predicate in PREDICATES:
        found = verdicts(first, easy[predicate], "double") if easy[predicate] else set()
        if predicate == "orient2d":
            if found != {-1}:
                unsupported("the binary64 batch filter in front of orient2d is slower than the "
                            "scalar call on every stream on which it certifies nearly every call")
            continue
        if -1 in found or 1 not in found:
            unsupported(f"the binary64 batch filter in front of {predicate} is never slower than "
                        "the scalar call, and faster on at least one stream, where it certifies "
                        "nearly every call")
        within[predicate] = [
            f"`{workload}` with the columns {layout} "
            f"({speed(first[suffix], predicate, workload, 'double'):.3f}x)"
            for _, workload in easy[predicate] for suffix, layout, _ in LAYOUTS
            if verdict(first[suffix], predicate, workload, "double") == 0]
    scalar, kernel, second = (main.first_filter("orient2d"), main.kernel("orient2d", "double"),
                              main.second_pass("orient2d"))
    if not scalar < kernel + second:
        unsupported("the scalar call of orient2d costs less than its binary64 batch filter and "
                    "a second pass together")

    timed = [(predicate, workload) for predicate in PREDICATES
             for workload in timed_streams(main, census, predicate)]
    slower = [stream for stream in timed if verdicts(first, [stream], "double") == {-1}]
    parts = []
    for predicate in PREDICATES:
        mine = [stream for stream in slower if stream[0] == predicate]
        if len(mine) > 3:
            parts.append(f"{len(mine)} of the {len(timed_streams(main, census, predicate))} of "
                         f"`{predicate}`")
        elif mine:
            parts.append(f"`{predicate}` on " + and_list(
                f"`{workload}` ({both_layouts(first, [(predicate, workload)], 'double')})"
                for _, workload in mine))
        else:
            parts.append(f"none of `{predicate}`")

    band, _ = model_rows(main, census)
    slow_band = [stream for stream in band if verdicts(first, [stream], "d") == {-1}]
    rest = [stream for stream in band if stream not in slow_band]
    if 2 * len(slow_band) <= len(band):
        unsupported("variant D in front is slower than the scalar call on most streams of the "
                    "band")
    exceptions = ""
    if rest:
        exceptions = (" Not on " + and_list(
            f"`{predicate}` on `{workload}`, where D hands on "
            f"{percent_cell(main.fails(predicate, workload, 'd'))}% of the calls ("
            + ", ".join(f"{speed(first[suffix], predicate, workload, 'd'):.2f}x with the "
                        f"columns {layout}" for suffix, layout, _ in LAYOUTS) + ")"
            for predicate, workload in rest) + ".")

    def of(predicate):
        return f"`{predicate}` ({both_layouts(first, easy[predicate], 'double')})"

    every = [predicate for predicate in PREDICATES[1:] if not within[predicate]]
    nearly = [predicate for predicate in PREDICATES[1:] if within[predicate]]
    faster = ""
    if every:
        faster = ("that filter in front is faster than the scalar call on every one for "
                  + and_list(of(predicate) for predicate in every))
    for predicate in nearly:
        faster += (("; for " if faster else "that filter in front is, for ") + of(predicate)
                   + (" it is" if faster else "") + " faster on every one but "
                   + and_list(within[predicate])
                   + f", where it is within {100 * THRESHOLD:.0f}% of the scalar call")
    faster += "; and it is slower on every one for " if nearly else ", and slower on every one for "

    return (
        "Measured, first compiler. A speed is the cost of the scalar call alone over that of "
        "the pipeline, so below 1x the filter in front is slower; in a pair of speeds the "
        f"first is for the columns {LAYOUTS[0][1]}, the second, after the semicolon, for the "
        f"columns {LAYOUTS[1][1]}. On the streams on which the binary64 batch filter "
        f"hands on less than {100 * MODEL_ROWS:.0f}% of the calls "
        f"({counts_of(easy, main, census)}), {faster}"
        f"{of('orient2d')}, whose scalar call costs {cycles(scalar)} cycles "
        "where its first filter decides: less than the batch filter and a second pass that "
        f"hands nothing on ({cycles(kernel)} + {cycles(second)}). Where more calls are handed "
        "on, the second pass of this experiment can cost more than the scalar loop would have. "
        "The binary64 batch filter in front is slower than the scalar call in both layouts on "
        f"{len(slower)} of the {len(timed)} timed streams: {'; '.join(parts)}. Variant D in "
        f"front is slower in both layouts on {len(slow_band)} of the {len(band)} streams of the "
        "band (named above, under the table of the accounting): "
        f"{both_layouts(first, slow_band, 'd')}.{exceptions}\n")


def recommendation_three(first, census):
    """Where variant D in front pays, against the scalar call and against the binary64 batch
    filter in front."""
    main = first[LAYOUTS[0][0]]
    easy = {predicate: nearly_all(main, census, predicate, "d") for predicate in PREDICATES}
    lifted = ["incircle", "insphere"]
    for predicate in lifted + ["orient3d"]:
        if not easy[predicate] or verdicts(first, easy[predicate], "d") != {1}:
            unsupported(f"variant D in front of {predicate} is faster than the scalar call on "
                        "every stream on which it certifies nearly every call")
        if any(not timing.pipeline(predicate, workload, "d")
               < timing.pipeline(predicate, workload, "double")
               for _, workload in easy[predicate] for timing in first.values()):
            unsupported(f"variant D in front of {predicate} is faster than the binary64 batch "
                        "filter in front on every stream on which D certifies nearly every call")
    if not easy["orient2d"] or 1 in verdicts(first, easy["orient2d"], "d"):
        unsupported("variant D in front of orient2d is not faster than the scalar call on any "
                    "stream on which it certifies nearly every call")

    def times(timing):
        values = [timing.saved(predicate, workload, "d") / timing.saved(predicate, workload, "double")
                  for predicate in lifted for _, workload in easy[predicate]]
        return f"{min(values):.1f} to {max(values):.1f}"

    as_much = [(predicate, workload) for predicate in lifted for _, workload in easy[predicate]
               if main.fails(predicate, workload, "c") < MODEL_ROWS]
    if not as_much or any(not timing.pipeline(predicate, workload, "c")
                          < timing.pipeline(predicate, workload, "d")
                          for predicate, workload in as_much for timing in first.values()):
        unsupported("variant C in front is faster than variant D in front where it certifies "
                    "nearly every call too")

    band, _ = model_rows(main, census)
    lifted_band = [stream for stream in band if stream[0] in lifted]
    if not all(any(stream[0] == predicate for stream in lifted_band) for predicate in lifted) \
            or verdicts(first, lifted_band, "d") != {-1}:
        unsupported("variant D in front of incircle and insphere is slower than the scalar call "
                    "on every one of their streams of the band, in both layouts")
    of_band = ", ".join(
        f"{stream_names([s for s in lifted_band if s[0] == predicate])} "
        f"({both_layouts(first, [s for s in lifted_band if s[0] == predicate], 'd')})"
        for predicate in lifted)

    def steps(timing, predicate):
        """The binary64 batch pipeline over the D pipeline, on the streams of `easy`."""
        return [timing.pipeline(predicate, workload, "double") / timing.pipeline(predicate, workload, "d")
                for _, workload in easy[predicate]]

    def step(timing, predicate):
        low, high = (f"{value:.2f}x" for value in (min(steps(timing, predicate)),
                                                  max(steps(timing, predicate))))
        return low if low == high else f"{low} to {high}"

    if any(max(steps(timing, "orient3d")) >= min(steps(timing, predicate))
           for timing in first.values() for predicate in lifted):
        unsupported("the step from the binary64 batch filter in front to variant D in front is "
                    "smaller for orient3d than for incircle and insphere")

    timed = sorted({len(timed_streams(main, census, predicate)) for predicate in PREDICATES})
    lines = ["| predicate | timed streams on which D hands on less than "
             f"{100 * MODEL_ROWS:.0f}% of the calls, of {' or '.join(str(n) for n in timed)} | "
             "columns of a chunk | D in front, speed against the scalar call | binary64 batch "
             "filter in front, against the scalar call | D in front against the binary64 batch "
             "filter in front |",
             "|---|--:|---|--:|--:|--:|"]
    for predicate in PREDICATES:
        for suffix, layout, _ in LAYOUTS:
            timing = first[suffix]
            lines.append(f"| `{predicate}` | {len(easy[predicate])} | {layout} | "
                         f"{speeds(timing, easy[predicate], 'd')} | "
                         f"{speeds(timing, easy[predicate], 'double')} | "
                         f"{step(timing, predicate)} |")

    return (
        "Measured, first compiler; a speed is one cost over another, so below 1x the filter in "
        "front is slower.\n\n" + "\n".join(lines) + "\n\n"
        "On these streams D in front is the fastest pipeline measured here that needs no "
        "narrowed copy of the point set for `orient3d`, `incircle` and `insphere`, and for "
        "`orient2d` it is not faster than the scalar call on any of them. For `incircle` and "
        f"`insphere` D saves {times(main)} times the cycles per call that the binary64 batch "
        f"filter in front saves ({times(first[LAYOUTS[1][0]])} with the columns "
        f"{LAYOUTS[1][1]}); for `orient3d` the step from the binary64 batch filter to D is "
        "smaller than for either. Variant C in front is faster still on those of these streams on "
        f"which it too hands on less than {100 * MODEL_ROWS:.0f}% of the calls "
        f"({stream_names(as_much)}), and needs such a copy. On the streams of the band, D in "
        "front with the second pass of this experiment is slower than the scalar call in both "
        "layouts on every one of `incircle` and `insphere` (speeds with the columns back to "
        f"back; with the columns {LAYOUTS[1][1]}): {of_band}.\n")


# How the timed streams are called in words, and "band", the name of a class
# of them. The hand-written text of sections 11 and 12 must use none of these,
# nor the name of a workload: what it says about a stream would be tied to
# nothing. (A hand-written sentence of the recommendation once said that a
# binary32 filter in front is slower on the streams of the band; one of them
# was a counter-example, in the tables of the same page.)
STREAM_WORDS = ["uniform", "grids?", "jittered", "rotated", "circles?", "spheres?", "clusters?",
                "mixtures?", "wide exponents", "band"]


def check_hand_written(document, timing):
    """Sections 11 and 12 name no timed stream outside their generated text."""
    start, stop = document.find("\n## 11. "), document.find("\n## 13. ")
    if not 0 <= start < stop:
        sys.exit(f"{PAGE}: sections 11 to 13 are not where this script expects them")
    text = re.sub(r"<!-- ([a-z0-9-]+):begin -->.*?<!-- \1:end -->", "", document[start:stop],
                  flags=re.S)
    if ":begin -->" in text or ":end -->" in text:
        sys.exit(f"{PAGE}: a marker of sections 11 and 12 has no partner")
    words = [re.escape(workload) for _, workload in timing.streams] + STREAM_WORDS
    found = [match.group(0) for word in words
             for match in [re.search(r"\b" + word + r"\b", text, re.IGNORECASE)] if match]
    if found:
        sys.exit(f"{PAGE}: sections 11 and 12 name a timed stream, or a class of them, outside "
                 f"their generated text ({', '.join(sorted(set(found)))}): what the page says "
                 "about streams is written by tools/float_filter_table.py from the files, and "
                 "a sentence beside it is tied to nothing")


def instructions_sentence(first):
    """A pipeline that is slower than the scalar loop although it executes less."""
    main = first[LAYOUTS[0][0]]
    predicate, workload = "incircle", "delaunay2d_rotated_grid"
    alone = main.benchmarks[(predicate, workload, "library")]
    pipeline = main.benchmarks[(predicate, workload, "d_then_library")]
    return (f"It is not more work that costs the cycles. On `{workload}`, `{predicate}` with "
            f"variant D in front retires {pipeline['instructions']:.0f} instructions per call in "
            f"{cycles(pipeline['cycles'])} cycles "
            f"({pipeline['instructions'] / pipeline['cycles']:.1f} per cycle); the scalar loop "
            f"retires {alone['instructions']:.0f} in {cycles(alone['cycles'])} "
            f"({alone['instructions'] / alone['cycles']:.1f} per cycle).\n")


def streams_sentence(first, census):
    """How long the timed streams are and how large their point sets, from the first file."""
    main = first[LAYOUTS[0][0]]

    def usual(values):
        """The most frequent value."""
        return max(sorted(set(values)), key=values.count)

    parts = []
    for dimension, where in (("2d", "in the plane"), ("3d", "in space")):
        sets = {workload: stream["points"] for (_, workload), stream in main.streams.items()
                if workload.startswith("delaunay" + dimension)}
        largest = max(sets.values())
        smaller = {}
        for workload, points in sets.items():
            if points != largest:
                smaller.setdefault(points, []).append(f"`{family(workload)}`")
        others = "; ".join(f"{', '.join(names)} {points:,}"
                           for points, names in sorted(smaller.items(), reverse=True))
        parts.append(f"{largest:,} points {where}" + (f" ({others})" if others else ""))
    chunks = usual([stream["chunks"] for stream in main.streams.values()])
    shorter = [f"`{predicate}` on `{workload}` ({main.streams[(predicate, workload)]['chunks']})"
               for predicate in PREDICATES for workload in timed_streams(main, census, predicate)
               if main.streams[(predicate, workload)]["chunks"] != chunks]
    return (f"The point sets of the timed Delaunay streams have {' and '.join(parts)}. A stream is "
            f"{chunks} chunks of {main.context['chunk_calls']:,} calls (those of a Delaunay "
            "stream spread evenly over the calls of the triangulation); a short stream, or one "
            "whose calls cost thousands of cycles, has fewer: " + ", ".join(shorter) + ".\n")


def layout_text(first):
    """The two column layouts, from what the files record, and what the second one changes."""
    main, padded = first[LAYOUTS[0][0]], first[LAYOUTS[1][0]]
    page, cache = main.context["page_bytes"], main.context["l1d_cache_bytes"]
    near, far = LAYOUTS[0][2], LAYOUTS[1][2]
    if near != main.context["chunk_calls"] or (near * 4) % page or ((far - near) * 8) % 64 \
            or not page or not cache:
        sys.exit("the description of the column layouts does not fit the timing files")
    scalar = max(abs(padded.first_filter(predicate) / main.first_filter(predicate) - 1.0)
                 for predicate in PREDICATES)

    def fewer(predicate):
        low, high = layout_change(first, [predicate])
        return f"{-100 * high:.1f}% to {-100 * low:.1f}%"

    low, high = layout_change(first, ["orient2d", "incircle"])
    return (
        "Two layouts were timed.\n\n"
        f"- **Columns back to back**: `stride` is {near:,}, the calls of a chunk. From one column "
        f"to the next that is {near * 8 // 1024} KiB of binary64 or {near * 4 // 1024} KiB of "
        f"binary32, both multiples of {page // 1024} KiB, the page size of this machine. All "
        "columns of a chunk then have the same address modulo a page, and compete for the same "
        "set of a first-level data cache whose ways are no larger than a page (the usual "
        f"construction; the one of this CPU holds {cache // 1024} KiB, and how it is organized "
        "was not looked up). Arrays that a caller allocates one by one are aligned to pages and "
        "lie the same way. Every number of this page that does not say otherwise is for this "
        "layout.\n"
        f"- **Columns {far:,} apart**: {far - near} values more, which puts every binary64 "
        f"column {(far - near) * 8 // 64} cache lines of 64 bytes further on, modulo a page, than "
        "the one before it.\n\n"
        "With the second layout (first compiler, `uniform`) the three batch kernels of `orient3d` "
        f"take {fewer('orient3d')} fewer cycles and those of `insphere` {fewer('insphere')} "
        "fewer; those of `orient2d` and `incircle` change by at most "
        f"{100 * max(abs(low), abs(high)):.1f}%, and the scalar call, which reads one array call "
        f"after call, by at most {100 * scalar:.1f}%.\n")


def compilers_table(compilers, census):
    """The savings of D and of the binary64 batch filter in front, for every compiler."""
    labels = [label for _, label, _ in compilers]
    lines = ["| predicate | calls | cycles saved per call by D, then library: "
             + " | ".join(labels) + " | by the binary64 batch filter, then library: "
             + " | ".join(labels) + " |",
             "|---|---|" + "--:|" * (2 * len(labels))]
    main = compilers[0][2][""]
    differ = {"d": [], "double": []}
    rows = 0
    for predicate in PREDICATES:
        for workload in timed_streams(main, census, predicate):
            rows += 1
            cells = []
            for kernel in ("d", "double"):
                cells += [signed(layouts[""].saved(predicate, workload, kernel))
                          for _, _, layouts in compilers]
                if len({verdict(layouts[""], predicate, workload, kernel)
                        for _, _, layouts in compilers}) > 1:
                    differ[kernel].append(f"`{predicate}` on `{workload}`")
            lines.append(f"| `{predicate}` | `{workload}` | " + " | ".join(cells) + " |")

    def differing(kernel):
        return (f"{len(differ[kernel])} of the {rows} rows"
                + (f" ({', '.join(differ[kernel])})" if differ[kernel] else ""))

    sentence = ("\nWhether a pipeline is faster than the scalar call, slower, or within 2% of it "
                f"differs between the compilers on {differing('d')} for variant D and on "
                f"{differing('double')} for the binary64 batch filter.\n")
    return "\n".join(lines) + "\n" + sentence


def percent(part, whole):
    return share(part, whole) + "%"


def summary(compilers, census):
    """The answer in short: every number of it."""
    _, label, first = compilers[0]
    main, padded = first[LAYOUTS[0][0]], first[LAYOUTS[1][0]]
    names = " / ".join(f"`{predicate}`" for predicate in PREDICATES)

    def per_predicate(function, form=cycles):
        return " / ".join(form(function(predicate)) for predicate in PREDICATES)

    def ratios(timing, kernel):
        values = [timing.kernel(predicate, "double") / timing.kernel(predicate, kernel)
                  for predicate in PREDICATES]
        return f"{min(values):.2f}x to {max(values):.2f}x"

    def fewer(predicates):
        low, high = layout_change(first, predicates)
        return f"{-100 * high:.1f}% to {-100 * low:.1f}%"

    def at_most(predicates):
        low, high = layout_change(first, predicates)
        return f"{100 * max(abs(low), abs(high)):.1f}%"

    rows = {(p, s["workload"], s["input"]): c for suite in ("standard", "delaunay")
            for name in INPUTS for p, s, c in rows_of(census, suite, name)}

    def fails(predicate, workload, key, selected_input="as_generated"):
        counts = rows[(predicate, workload, selected_input)]
        return percent(counts["calls"] - counts[key], counts["calls"])

    def worst(key, workloads):
        """The largest share not certified among the as-generated streams of these point sets."""
        best = None
        for (predicate, workload, selected_input), counts in rows.items():
            if selected_input == "as_generated" and workload.split("_", 1)[-1] in workloads \
                    and workload.startswith("delaunay"):
                value = (counts["calls"] - counts[key]) / counts["calls"]
                if best is None or value > best[0]:
                    best = (value, counts)
        return percent(best[1]["calls"] - best[1][key], best[1]["calls"])

    def pipeline(predicate, workload):
        alone = main.alone(predicate, workload)
        d = main.pipeline(predicate, workload, "d")
        double = main.pipeline(predicate, workload, "double")
        return (f"`{predicate}` {cycles(alone)} for the scalar call alone, {cycles(d)} with "
                f"variant D in front ({ratio_words(alone, d)}), {cycles(double)} with the binary64 "
                f"batch filter in front ({ratio_words(alone, double)})")

    def handed(predicate, workload, what):
        """One stream on which D hands on many calls, in both layouts."""
        band = band_share(main, predicate, workload)
        alone = main.alone(predicate, workload)
        d = main.pipeline(predicate, workload, "d")
        double = main.pipeline(predicate, workload, "double")
        other = padded.alone(predicate, workload) / padded.pipeline(predicate, workload, "d")
        return (f"`{predicate}` on {what} (D hands on "
                f"{percent_cell(main.fails(predicate, workload, 'd'))}% of the calls, "
                f"{percent_cell(band)}% of which the binary64 batch filter certifies): "
                f"{cycles(alone)} for the scalar call alone, {cycles(d)} with D in front "
                f"({ratio_words(alone, d)}; {other:.2f}x with the columns 8,328 apart), "
                f"{cycles(double)} with the binary64 batch filter in front "
                f"({ratio_words(alone, double)})")

    def counts(kernel, timing, wanted):
        """Per predicate: on how many timed streams the filter in front is faster (or slower)."""
        return ", ".join(
            str([verdict(timing, predicate, workload, kernel)
                 for workload in timed_streams(timing, census, predicate)].count(wanted))
            for predicate in PREDICATES)

    def tally(kernel):
        return (f"faster than the scalar call by 2% or more on {counts(kernel, main, 1)} of "
                f"them and slower on {counts(kernel, main, -1)} (with the columns 8,328 apart: "
                f"faster on {counts(kernel, padded, 1)}, slower on {counts(kernel, padded, -1)})")

    timed_per_predicate = sorted({len(timed_streams(main, census, predicate))
                                  for predicate in PREDICATES})
    scalar_change = max(abs(padded.first_filter(predicate) / main.first_filter(predicate) - 1.0)
                        for predicate in PREDICATES)

    general = ("uniform", "jittered_grid")
    lines = [
        f"Measured on one CPU, an Apple M4 with NEON ({label}; "
        f"{len(compilers) - 1} more compiler{'s' if len(compilers) != 2 else ''} in "
        "[section 10](#10-timing)). `p` is the share of calls a filter cannot certify.",
        "",
        f"- **What a call costs in a batch**, filter only, CPU cycles, {names}: the binary64 "
        f"filter two lanes at a time {per_predicate(lambda p: main.kernel(p, 'double'))}; "
        f"variant D (differences narrowed) four lanes at a time, the narrowing included, "
        f"{per_predicate(lambda p: main.kernel(p, 'd'))}; variant C (coordinates "
        f"narrowed once) {per_predicate(lambda p: main.kernel(p, 'c'))}. The library's "
        f"scalar call on calls its first filter decides: "
        f"{per_predicate(main.first_filter)}. So variant D is "
        f"{ratios(main, 'd')} cheaper than the binary64 batch filter and variant C "
        f"{ratios(main, 'c')}; narrowing a point set for variant C costs "
        f"{cycles(main.kernel('insphere', 'narrow'))} cycles per coordinate, once.",
        "- **Those costs depend on where the columns of a batch lie in memory.** They are for "
        "columns 8,192 values apart, which all have the same address modulo 16 KiB, as arrays "
        "that are allocated one by one have. With the columns 8,328 values apart the kernels of "
        f"`orient3d` (12 columns) take {fewer(['orient3d'])} fewer cycles and those of `insphere` "
        f"(15 columns) {fewer(['insphere'])} fewer; those of `orient2d` and `incircle` (6 and 8 "
        f"columns) change by at most {at_most(['orient2d', 'incircle'])}, and the scalar call by "
        f"at most {100 * scalar_change:.1f}%. The ratios are then {ratios(padded, 'd')} for D "
        f"and {ratios(padded, 'c')} for C.",
        "- **`p` in general position is tiny for D.** On the Delaunay streams of the uniform and "
        f"the jittered point sets variant D fails on at most {worst('d', general)} of the calls of "
        f"a stream (binary64 filter: {worst('double_batch', general)}), variant C, whose error "
        f"grows with the extent of the whole point set, on up to {worst('c', general)}.",
        "- **`p` is everything in the band between the two precisions.** `incircle` on points of "
        f"a circle: binary64 filter {fails('incircle', 'delaunay2d_circle', 'double_batch')}, D "
        f"{fails('incircle', 'delaunay2d_circle', 'd')}. `insphere` on points of a sphere that "
        "were rounded to binary32 first: binary64 filter "
        f"{fails('insphere', 'delaunay3d_sphere', 'double_batch', 'as_floats')}, D "
        f"{fails('insphere', 'delaunay3d_sphere', 'd', 'as_floats')}. On clusters down to a "
        "diameter of 2^-42 the determinants of `insphere` leave the exponent range of binary32: "
        f"D {fails('insphere', 'delaunay3d_clusters', 'd')}.",
        "- **Variant C needs its origin.** `insphere` on uniform points, the set translated by "
        "2^5 and by 2^10 times its extent: re-centred "
        f"{fails('insphere', 'delaunay3d_uniform', 'c', 'translated_5')} and "
        f"{fails('insphere', 'delaunay3d_uniform', 'c', 'translated_10')}, not re-centred "
        f"{fails('insphere', 'delaunay3d_uniform', 'c_origin_zero', 'translated_5')} and "
        f"{fails('insphere', 'delaunay3d_uniform', 'c_origin_zero', 'translated_10')}.",
        "- **Measured end to end where a filter certifies almost every call** (the filter, then "
        "the library's scalar call for what it could not certify), cycles per call on the calls "
        "of the triangulation of uniform points, columns back to back: "
        f"{pipeline('incircle', 'delaunay2d_uniform')}; "
        f"{pipeline('insphere', 'delaunay3d_uniform')}; "
        f"{pipeline('orient3d', 'delaunay3d_uniform')}; "
        f"{pipeline('orient2d', 'delaunay2d_uniform')}.",
        "- **Measured end to end where a filter hands on many calls: there is no break-even "
        "`p`.** What a handed-on call costs in the pipeline depends on what kind of call it is "
        "and on the column layout, and is not what it costs in the scalar loop "
        "([section 11](#11-the-answer)). "
        f"{handed('incircle', 'delaunay2d_rotated_grid', 'the rotated grid')}. "
        f"{handed('insphere', 'delaunay3d_clusters', 'the clusters')}. "
        f"{handed('incircle', 'delaunay2d_grid', 'the integer grid, whose handed-on calls are exact ties')}.",
        f"- **Over all timed streams** ({' or '.join(str(n) for n in timed_per_predicate)} per "
        f"predicate; {names}): variant D in front is {tally('d')}; the binary64 batch filter in "
        f"front is {tally('double')}.",
        "- **Not measured:** x86-64, any GPU, any device without binary64. The point sets that "
        "were rounded to binary32 were counted, not timed.",
    ]
    return "\n".join(lines) + "\n"


def tables():
    """({marker name: text}, the timing file of the first compiler and the first layout)."""
    constants = header_constants()
    check_alpha()
    derivation = {predicate: derived(predicate, shape, constants[predicate])
                  for predicate, shape in shapes().items()}
    soundness = load("float-filter-soundness.json")
    census = load("float-filter-census.json")
    compilers = load_timings()
    first = compilers[0][2]
    check_nesting(census)
    return {
        "float-filter-summary": summary(compilers, census),
        "float-filter-constants": constants_table(derivation),
        "float-filter-underflow": underflow_table(derivation),
        "float-filter-soundness": soundness_table(soundness),
        "float-filter-headroom": headroom_sentence(soundness),
        "float-filter-controls": controls_table(soundness),
        "float-filter-census-total": census_sentence(census),
        "float-filter-census-standard": census_table(census, "standard", "as_generated", False),
        "float-filter-census-delaunay": census_table(census, "delaunay", "as_generated", True),
        "float-filter-census-floats": census_table(census, "delaunay", "as_floats", False),
        "float-filter-census-translated": translated_table(census),
        "float-filter-census-tighter": tighter_table(census),
        "float-filter-streams": streams_sentence(first, census),
        "float-filter-layout": layout_text(first),
        "float-filter-timing": timing_table(compilers) + "\n" + spread_sentence(compilers),
        "float-filter-pipelines": pipeline_table(first[LAYOUTS[0][0]], census, True),
        "float-filter-pipelines-padded": pipeline_table(first[LAYOUTS[1][0]], census),
        "float-filter-where": where_table(first, census),
        "float-filter-model": (model_sentence(first, census) + "\n" + model_table(first, census)
                               + "\n" + band_sentence(first, census) + "\n"
                               + instructions_sentence(first)),
        "float-filter-recommendation-2": recommendation_two(first, census),
        "float-filter-recommendation-3": recommendation_three(first, census),
        "float-filter-compilers": compilers_table(compilers, census),
    }, first[LAYOUTS[0][0]]


def with_tables(document, texts):
    """The page with the text between each pair of markers replaced. Markers inside a list item
    are indented, and so is the text between them."""
    for name, text in texts.items():
        begin, end = f"<!-- {name}:begin -->", f"<!-- {name}:end -->"
        start, stop = document.find(begin), document.find(end)
        if start < 0 or stop < start or document.count(begin) != 1 or document.count(end) != 1:
            sys.exit(f"{PAGE} has no {name} markers, or more than one pair")
        indent = document[document.rfind("\n", 0, start) + 1:start]
        if indent.strip():
            sys.exit(f"{PAGE}: the marker {name}:begin is not at the start of its line")
        if indent:
            text = "".join(indent + line if line.strip() else line
                           for line in text.splitlines(True)) + indent
        document = document[:start + len(begin)] + "\n" + text + document[stop:]
    return document


def main():
    arguments = sys.argv[1:]
    if arguments and arguments[0] == "--merge-census":
        if "--out" not in arguments or arguments.index("--out") < 2:
            sys.exit("usage: float_filter_table.py --merge-census PART.json ... --out FILE")
        merge_census(arguments[1:arguments.index("--out")], arguments[arguments.index("--out") + 1])
        return
    benchlib.only_known_arguments(arguments, __doc__, flags=["--check"])
    path = os.path.join(ROOT, PAGE)
    with open(path, encoding="utf-8", newline="") as file:
        current = file.read().replace("\r\n", "\n")
    texts, timing = tables()
    check_hand_written(current, timing)
    wanted = with_tables(current, texts)
    if "--check" in arguments:
        if wanted != current:
            sys.exit(f"out of date: {PAGE}: run tools/float_filter_table.py")
        return
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(wanted)


if __name__ == "__main__":
    main()
