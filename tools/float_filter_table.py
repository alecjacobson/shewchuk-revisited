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
                                           determinant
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
than its formula; if the kernels of a timing file were not timed on the same
chunks; if no pipeline was timed on a stream on which variant D fails on 5%
to 50% of the calls (the page says where a filter in front pays, and that
cannot be said from streams on which it certifies nearly everything); or if
the files contradict what the prose of the page says about single streams
(PROSE below).

--merge-census joins the outputs of several float_filter_census processes
(one per input of the Delaunay streams keeps every process short) into one
file. Only the standard library is used and the output is deterministic.
"""
import json
import os
import re
import sys
from fractions import Fraction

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


def controls_table():
    """The negative controls, with the divisors the test uses (read from its source)."""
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
    lines = ["| control | what is loosened | where it is caught |",
             "|---|---|---|",
             f"| `relative` | `c` divided by {divisors('RELATIVE_DIVISOR')} ({names}) | variant D "
             "on the directed inputs; variants D and C on the corpus |",
             f"| `narrowing` | `K` divided by {divisors('NARROWING_DIVISOR')} | variant C with the "
             "origin at zero on the directed inputs; variant C with the origin far away on the "
             "corpus |",
             "| `underflow` | `alpha` without its 2^-148 (D) or 2^-146 (C), and `tau = 0` | "
             "variant D on the exponent sweep and the two exponent families |"]
    return "\n".join(lines) + "\n"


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
        # Rows of the file, and those of them with two kept samples of every chunk.
        self.rows = len(data["benchmarks"])
        self.rows_with_two = sum(1 for b in data["benchmarks"] if b["samples_per_chunk_min"] >= 2)
        for predicate in PREDICATES:
            if (predicate, "uniform") not in self.streams:
                sys.exit(f"{name}: {predicate} was not timed on `uniform`")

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
# from it by at least this share (the run-to-run variation is well below it).
THRESHOLD = 0.02


def verdict(timing, predicate, workload, kernel):
    """+1 faster, -1 slower, 0 within THRESHOLD of the scalar call alone."""
    ratio = timing.pipeline(predicate, workload, kernel) / timing.alone(predicate, workload)
    return 1 if ratio <= 1.0 - THRESHOLD else -1 if ratio >= 1.0 + THRESHOLD else 0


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


def pipeline_table(timing, census):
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
    return "\n".join(lines) + "\n"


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
    """What the simple accounting would give as break-even shares, and the range of its error."""
    main = first[LAYOUTS[0][0]]

    def p_star(predicate, kernel):
        value = 1.0 - (main.kernel(predicate, kernel) + main.second_pass(predicate)) \
            / main.first_filter(predicate)
        return f"{100 * value:.0f}%" if value > 0 else "never"

    names = " / ".join(f"`{predicate}`" for predicate in PREDICATES)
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
    return ("With the costs of section 10 (first compiler, columns back to back) this accounting "
            f"gives, as the share below which a filter in front would pay, {names}: binary64 "
            f"batch filter {' / '.join(p_star(predicate, 'double') for predicate in PREDICATES)}; "
            f"D {' / '.join(p_star(predicate, 'd') for predicate in PREDICATES)}; C "
            f"{' / '.join(p_star(predicate, 'c') for predicate in PREDICATES)}. **These shares are "
            "not break-even points.** On the streams where variant D hands on at least "
            f"{100 * MODEL_ROWS:.0f}% of the calls, the measured pipeline differs from the "
            f"accounting by {ranges} per call that is handed on. \"Model\" in the table is the "
            "accounting, `kernel + pass 2 + (library alone) - (1 - p) L_A`, with the costs of "
            "the same layout:\n")


def band_sentence(first, census):
    """The sign of the accounting's error, by the kind of call that variant D hands on."""
    main = first[LAYOUTS[0][0]]
    band, other = [], []
    for predicate in PREDICATES:
        for workload in timed_streams(main, census, predicate):
            if main.fails(predicate, workload, "d") < MODEL_ROWS:
                continue
            errors = [(timing.pipeline(predicate, workload, "d")
                       - timing.model(predicate, workload, "d"))
                      / timing.fails(predicate, workload, "d") for timing in first.values()]
            (band if band_share(main, predicate, workload) > 0.5 else other).append(errors)
    if not band or not other or min(min(errors) for errors in band) <= 0:
        sys.exit("the timing files do not show what section 11 of the page says about the calls "
                 "of the band between the two precisions")
    flat_band = [error for errors in band for error in errors]
    flat_other = [error for errors in other for error in errors]
    return (f"On the {len(band)} rows for variant D on which the binary64 batch filter certifies "
            "more than half of the calls that D hands on, the pipeline is above the accounting "
            f"in both layouts, by {cycles(min(flat_band))} to {cycles(max(flat_band))} cycles per "
            f"handed-on call. On the other {len(other)} rows for variant D the difference is "
            f"{signed(min(flat_other))} to {signed(max(flat_other))} cycles.\n")


# What the prose of section 11 says about single streams (it names them without
# numbers). Checked against the files of the first compiler, both layouts:
# (predicate, workload, kernel, +1 faster / -1 slower / 0 not faster).
PROSE = [
    ("incircle", "delaunay2d_rotated_grid", "d", -1), ("incircle", "delaunay2d_clusters", "d", -1),
    ("incircle", "delaunay2d_circle", "d", -1), ("incircle", "wide_exponents", "d", -1),
    ("insphere", "delaunay3d_clusters", "d", -1), ("insphere", "wide_exponents", "d", -1),
    ("incircle", "uniform", "d", 1), ("incircle", "delaunay2d_uniform", "d", 1),
    ("incircle", "delaunay2d_jittered_grid", "d", 1),
    ("insphere", "uniform", "d", 1), ("insphere", "delaunay3d_uniform", "d", 1),
    ("insphere", "delaunay3d_jittered_grid", "d", 1),
    ("orient2d", "uniform", "d", 0), ("orient2d", "delaunay2d_uniform", "d", 0),
    ("orient2d", "uniform", "double", 0), ("orient2d", "delaunay2d_uniform", "double", 0),
    ("orient3d", "uniform", "double", 1), ("orient3d", "delaunay3d_uniform", "double", 1),
    ("incircle", "uniform", "double", 1), ("incircle", "delaunay2d_uniform", "double", 1),
    ("insphere", "uniform", "double", 1), ("insphere", "delaunay3d_uniform", "double", 1),
    ("orient3d", "delaunay3d_grid", "double", -1), ("orient3d", "mix_surface", "double", -1),
    ("insphere", "delaunay3d_sphere", "double", -1),
]


def check_prose(first):
    for predicate, workload, kernel, wanted in PROSE:
        for timing in first.values():
            found = verdict(timing, predicate, workload, kernel)
            if found != wanted and not (wanted == 0 and found == -1):
                sys.exit(f"{timing.name}: section 11 of the page says something else about "
                         f"{kernel} in front of {predicate} on {workload}")
    # D in front saves more than the binary64 batch filter where it certifies nearly all calls.
    for predicate, workload in (("incircle", "delaunay2d_uniform"), ("insphere", "delaunay3d_uniform")):
        for timing in first.values():
            if not (timing.saved(predicate, workload, "c") > timing.saved(predicate, workload, "d")
                    > 1.5 * timing.saved(predicate, workload, "double") > 0):
                sys.exit(f"{timing.name}: section 11 of the page says something else about "
                         f"the three filters in front of {predicate} on {workload}")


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
    """{marker name: text}."""
    constants = header_constants()
    check_alpha()
    derivation = {predicate: derived(predicate, shape, constants[predicate])
                  for predicate, shape in shapes().items()}
    soundness = load("float-filter-soundness.json")
    census = load("float-filter-census.json")
    compilers = load_timings()
    first = compilers[0][2]
    check_nesting(census)
    check_prose(first)
    return {
        "float-filter-summary": summary(compilers, census),
        "float-filter-constants": constants_table(derivation),
        "float-filter-underflow": underflow_table(derivation),
        "float-filter-soundness": soundness_table(soundness),
        "float-filter-headroom": headroom_sentence(soundness),
        "float-filter-controls": controls_table(),
        "float-filter-census-total": census_sentence(census),
        "float-filter-census-standard": census_table(census, "standard", "as_generated", False),
        "float-filter-census-delaunay": census_table(census, "delaunay", "as_generated", True),
        "float-filter-census-floats": census_table(census, "delaunay", "as_floats", False),
        "float-filter-census-translated": translated_table(census),
        "float-filter-census-tighter": tighter_table(census),
        "float-filter-streams": streams_sentence(first, census),
        "float-filter-layout": layout_text(first),
        "float-filter-timing": timing_table(compilers) + "\n" + spread_sentence(compilers),
        "float-filter-pipelines": pipeline_table(first[LAYOUTS[0][0]], census),
        "float-filter-pipelines-padded": pipeline_table(first[LAYOUTS[1][0]], census),
        "float-filter-where": where_table(first, census),
        "float-filter-model": (model_sentence(first, census) + "\n" + model_table(first, census)
                               + "\n" + band_sentence(first, census) + "\n"
                               + instructions_sentence(first)),
        "float-filter-compilers": compilers_table(compilers, census),
    }


def with_tables(document, texts):
    for name, text in texts.items():
        begin, end = f"<!-- {name}:begin -->", f"<!-- {name}:end -->"
        start, stop = document.find(begin), document.find(end)
        if start < 0 or stop < 0:
            sys.exit(f"{PAGE} has no {name} markers")
        document = document[:start + len(begin)] + "\n" + text + document[stop:]
    return document


def main():
    arguments = sys.argv[1:]
    if arguments and arguments[0] == "--merge-census":
        if "--out" not in arguments or arguments.index("--out") < 2:
            sys.exit("usage: float_filter_table.py --merge-census PART.json ... --out FILE")
        merge_census(arguments[1:arguments.index("--out")], arguments[arguments.index("--out") + 1])
        return
    path = os.path.join(ROOT, PAGE)
    with open(path, encoding="utf-8", newline="") as file:
        current = file.read().replace("\r\n", "\n")
    wanted = with_tables(current, tables())
    if "--check" in arguments:
        if wanted != current:
            sys.exit(f"out of date: {PAGE}: run tools/float_filter_table.py")
        return
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(wanted)


if __name__ == "__main__":
    main()
