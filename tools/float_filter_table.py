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
  bench/results/float-filter-census.json   float_filter_census: which calls
                                           each filter certifies (counts)
  bench/results/float-filter-batch-<machine>-<compiler>.json
                                           tools/float_filter_bench.py: CPU
                                           cycles of the batch kernels and of
                                           the library's scalar call

The check also fails if a census stream records a certified sign that is not
the library's, or a call on which the library and the oracle disagree; if the
soundness file records a violation; or if a constant of the header is smaller
than its formula.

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
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
INPUTS = ["as_generated", "as_floats", "translated_5", "translated_10", "translated_20"]
TIMED_WORKLOADS = ["uniform", "mix_easy", "delaunay2d_uniform", "delaunay3d_uniform"]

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
             "one exponent per coordinate", "Delaunay streams"]
    if len(names) != len(short):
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


def timed(compiler):
    data = load(f"float-filter-batch-{MACHINE}-{compiler}.json", required=False)
    if data is None:
        return None
    if data["context"]["primary_metric"] != "cycles":
        sys.exit(f"float-filter-batch-{MACHINE}-{compiler}.json was not measured in CPU cycles")
    return {(b["predicate"], b["workload"], b["kernel"]): b for b in data["benchmarks"]}, data["context"]


def kernel_cost(benchmarks, predicate, kernel):
    """Cycles per call of a kernel: the median over the workloads it was timed on."""
    values = sorted(b["cycles"] for (p, _, k), b in benchmarks.items() if p == predicate and k == kernel)
    middle = len(values) // 2
    return values[middle] if len(values) % 2 else 0.5 * (values[middle - 1] + values[middle])


def first_filter_cost(benchmarks, predicate):
    """L_A: the library's scalar call where its first filter decides every call."""
    return benchmarks[(predicate, "uniform", "library")]["cycles"]


def second_pass_cost(benchmarks, predicate):
    """What the second pass costs when it has nothing to hand on: on `uniform`, where the
    binary64 batch filter certifies every call, that filter then the library minus the filter."""
    return (benchmarks[(predicate, "uniform", "double_then_library")]["cycles"]
            - benchmarks[(predicate, "uniform", "double")]["cycles"])


def in_front_cost(benchmarks, predicate, kernel):
    """Kernel plus second pass: what a filter in front costs per call."""
    return kernel_cost(benchmarks, predicate, kernel) + second_pass_cost(benchmarks, predicate)


def timing_table(compilers):
    lines = []
    for _, label, (benchmarks, context) in compilers:
        lines += [f"**{label}**, CPU cycles per call (kernels: {context['kernels']}):", "",
                  "| predicate | library, scalar call | binary64 filter, 2 lanes | D, 4 lanes | "
                  "C, 4 lanes | binary64 filter over D | over C | pass 2 | "
                  "narrowing, per coordinate |",
                  "|---|--:|--:|--:|--:|--:|--:|--:|--:|"]
        for predicate in PREDICATES:
            library = first_filter_cost(benchmarks, predicate)
            double, d, c, narrow = (kernel_cost(benchmarks, predicate, kernel)
                                    for kernel in ("double", "d", "c", "narrow"))
            lines.append(f"| `{predicate}` | {cycles(library)} | {cycles(double)} | {cycles(d)} | "
                         f"{cycles(c)} | {double / d:.2f}x | {double / c:.2f}x | "
                         f"{cycles(second_pass_cost(benchmarks, predicate))} | {cycles(narrow)} |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def spread_sentence(compilers):
    """How much the cost of a batch kernel differs between the workloads it was timed on."""
    worst = 0.0
    for _, _, (benchmarks, _) in compilers:
        for predicate in PREDICATES:
            for kernel in ("double", "d", "c"):
                values = [b["cycles"] for (p, _, k), b in benchmarks.items()
                          if p == predicate and k == kernel]
                worst = max(worst, (max(values) - min(values)) / min(values))
    noise = max(context["noise_cv_percent_max"] for _, _, (_, context) in compilers)
    load_low = min(min(context["load_avg_1min_before"], context["load_avg_1min_after"])
                   for _, _, (_, context) in compilers)
    load_high = max(max(context["load_avg_1min_before"], context["load_avg_1min_after"])
                    for _, _, (_, context) in compilers)
    runs = compilers[0][2][1]["runs"]
    return (f"Medians of {runs} fresh processes per compiler. A batch kernel has no branch that "
            "depends on its input: its cost on the three workloads it was timed on differs by at "
            f"most {100 * worst:.1f}%, and the table shows the median of the three. The largest "
            f"run-to-run variation of a row of the files is {noise:.1f}%; the load average during "
            f"the measurements was {load_low:.0f} to {load_high:.0f}.\n")


def pipeline_table(compilers, census):
    """Measured: library alone against kernel + library on the rest; and the model."""
    lines = []
    census_rows = {(p, s["workload"]): c for suite in ("standard", "delaunay")
                   for p, s, c in rows_of(census, suite)}
    for _, label, (benchmarks, _) in compilers:
        lines += [f"**{label}**, CPU cycles per call, measured (model):", "",
                  "| predicate | calls | library alone | binary64 filter, then library | "
                  "D, then library | C, then library |",
                  "|---|---|--:|--:|--:|--:|"]
        for predicate in PREDICATES:
            first_filter = first_filter_cost(benchmarks, predicate)
            for workload in TIMED_WORKLOADS:
                if (predicate, workload, "library") not in benchmarks:
                    continue
                alone = benchmarks[(predicate, workload, "library")]["cycles"]
                counts = census_rows[(predicate, workload)]
                cells = []
                for kernel, key in (("double", "double_batch"), ("d", "d"), ("c", "c")):
                    measured = benchmarks[(predicate, workload, kernel + "_then_library")]["cycles"]
                    certified = counts[key] / counts["calls"]
                    model = (in_front_cost(benchmarks, predicate, kernel) + alone
                             - certified * first_filter)
                    cells.append(f"{cycles(measured)} ({cycles(model)})")
                lines.append(f"| `{predicate}` | `{workload}` | {cycles(alone)} | "
                             + " | ".join(cells) + " |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def break_even_table(compilers):
    lines = ["| predicate | compiler | library's first filter, scalar call L_A | "
             "break-even p\\*: binary64 batch filter | D | C |",
             "|---|---|--:|--:|--:|--:|"]
    for predicate in PREDICATES:
        for _, label, (benchmarks, _) in compilers:
            first_filter = first_filter_cost(benchmarks, predicate)
            cells = []
            for kernel in ("double", "d", "c"):
                p_star = 1.0 - in_front_cost(benchmarks, predicate, kernel) / first_filter
                cells.append(f"{100 * p_star:.0f}%" if p_star > 0 else "never")
            lines.append(f"| `{predicate}` | {label} | {cycles(first_filter)} | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def gain_table(compiler, census, suite, selected_input="as_generated"):
    """Cycles per call that the filter in front saves against the library alone."""
    _, label, (benchmarks, _) = compiler
    name = "workload" if suite == "standard" else "point set"
    lines = [f"| predicate | {name} | cannot certify: binary64 batch filter | D | C | "
             "cycles saved per call: binary64 batch filter | D | C |",
             "|---|---|--:|--:|--:|--:|--:|--:|"]
    for predicate, stream, counts in rows_of(census, suite, selected_input):
        first_filter = first_filter_cost(benchmarks, predicate)
        shares, gains = [], []
        for kernel, key in (("double", "double_batch"), ("d", "d"), ("c", "c")):
            certified = counts[key] / counts["calls"]
            shares.append(cannot(counts, key))
            gains.append(signed(certified * first_filter - in_front_cost(benchmarks, predicate, kernel)))
        label_ = stream["workload"] if suite == "standard" else family(stream["workload"])
        lines.append(f"| `{predicate}` | `{label_}` | " + " | ".join(shares + gains) + " |")
    return "\n".join(lines) + "\n"


def percent(part, whole):
    return share(part, whole) + "%"


def summary(compilers, census):
    """The answer in short: every number of it."""
    _, label, (benchmarks, context) = compilers[0]
    names = " / ".join(f"`{predicate}`" for predicate in PREDICATES)

    def per_predicate(function, form=cycles):
        return " / ".join(form(function(predicate)) for predicate in PREDICATES)

    def ratios(kernel):
        values = [kernel_cost(benchmarks, predicate, "double") / kernel_cost(benchmarks, predicate, kernel)
                  for predicate in PREDICATES]
        return f"{min(values):.2f}x to {max(values):.2f}x"

    def p_star(predicate, kernel):
        value = 1.0 - in_front_cost(benchmarks, predicate, kernel) / first_filter_cost(benchmarks, predicate)
        return f"{100 * value:.0f}%" if value > 0 else "never"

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

    def gain(predicate, workload, kernel, key, selected_input="as_generated"):
        counts = rows[(predicate, workload, selected_input)]
        return signed(counts[key] / counts["calls"] * first_filter_cost(benchmarks, predicate)
                      - in_front_cost(benchmarks, predicate, kernel))

    def pipeline(predicate, workload):
        alone = benchmarks[(predicate, workload, "library")]["cycles"]
        d = benchmarks[(predicate, workload, "d_then_library")]["cycles"]
        double = benchmarks[(predicate, workload, "double_then_library")]["cycles"]
        return (f"`{predicate}` {cycles(alone)} for the scalar call alone, {cycles(d)} with "
                f"variant D in front ({alone / d:.2f}x), {cycles(double)} with the binary64 batch "
                f"filter in front ({alone / double:.2f}x)")

    general = ("uniform", "jittered_grid")
    lines = [
        f"Measured on one CPU, an Apple M4 with NEON ({label}; "
        f"{len(compilers) - 1} more compiler{'s' if len(compilers) != 2 else ''} in "
        "[section 10](#10-timing)). `p` is the share of calls a filter cannot certify.",
        "",
        f"- **What a call costs in a batch**, filter only, CPU cycles, {names}: the binary64 "
        f"filter two lanes at a time {per_predicate(lambda p: kernel_cost(benchmarks, p, 'double'))}; "
        f"variant D (differences narrowed) four lanes at a time, the narrowing included, "
        f"{per_predicate(lambda p: kernel_cost(benchmarks, p, 'd'))}; variant C (coordinates "
        f"narrowed once) {per_predicate(lambda p: kernel_cost(benchmarks, p, 'c'))}. The library's "
        f"scalar call on calls its first filter decides: "
        f"{per_predicate(lambda p: first_filter_cost(benchmarks, p))}. So variant D is "
        f"{ratios('d')} cheaper than the binary64 batch filter and variant C {ratios('c')}; "
        "narrowing a point set for variant C costs "
        f"{cycles(kernel_cost(benchmarks, 'insphere', 'narrow'))} cycles per coordinate, once.",
        "- **Break-even.** In front of the library's scalar call (the calls the filter cannot "
        "certify are handed on one by one), a filter pays while its `p` is below, "
        f"{names}: binary64 batch filter {per_predicate(lambda p: p_star(p, 'double'), str)}; "
        f"D {per_predicate(lambda p: p_star(p, 'd'), str)}; "
        f"C {per_predicate(lambda p: p_star(p, 'c'), str)}.",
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
        "- **Measured end to end** (the filter, then the library's scalar call for what it "
        "could not certify), cycles per call on the calls of the triangulation of uniform "
        f"points: {pipeline('incircle', 'delaunay2d_uniform')}; "
        f"{pipeline('insphere', 'delaunay3d_uniform')}; "
        f"{pipeline('orient3d', 'delaunay3d_uniform')}; "
        f"{pipeline('orient2d', 'delaunay2d_uniform')}.",
        "- **Where a filter in front loses**, by the model of [section 10](#10-timing), cycles "
        "per call saved against the scalar call by D then the library (by the binary64 batch "
        f"filter then the library): `incircle` on the circle "
        f"{gain('incircle', 'delaunay2d_circle', 'd', 'd')} "
        f"({gain('incircle', 'delaunay2d_circle', 'double', 'double_batch')}); `insphere` on the "
        "sphere rounded to binary32 "
        f"{gain('insphere', 'delaunay3d_sphere', 'd', 'd', 'as_floats')} "
        f"({gain('insphere', 'delaunay3d_sphere', 'double', 'double_batch', 'as_floats')}); "
        f"`insphere` on the integer grid, where {fails('insphere', 'delaunay3d_grid', 'd')} of "
        "the calls are exact ties and fail every filter, "
        f"{gain('insphere', 'delaunay3d_grid', 'd', 'd')} "
        f"({gain('insphere', 'delaunay3d_grid', 'double', 'double_batch')}).",
        "- **Not measured:** x86-64, any GPU, any device without binary64.",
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
    compilers = []
    for index, (compiler, label) in enumerate(COMPILERS):
        data = timed(compiler)
        if data is None:
            if index == 0:
                sys.exit(f"bench/results/float-filter-batch-{MACHINE}-{compiler}.json is missing")
            continue
        compilers.append((compiler, label, data))
    first = compilers[0]
    return {
        "float-filter-summary": summary(compilers, census),
        "float-filter-constants": constants_table(derivation),
        "float-filter-underflow": underflow_table(derivation),
        "float-filter-soundness": soundness_table(soundness),
        "float-filter-census-total": census_sentence(census),
        "float-filter-census-standard": census_table(census, "standard", "as_generated", False),
        "float-filter-census-delaunay": census_table(census, "delaunay", "as_generated", True),
        "float-filter-census-floats": census_table(census, "delaunay", "as_floats", False),
        "float-filter-census-translated": translated_table(census),
        "float-filter-census-tighter": tighter_table(census),
        "float-filter-timing": timing_table(compilers) + "\n" + spread_sentence(compilers),
        "float-filter-pipelines": pipeline_table(compilers, census),
        "float-filter-break-even": break_even_table(compilers),
        "float-filter-gain-standard": gain_table(first, census, "standard"),
        "float-filter-gain-delaunay": gain_table(first, census, "delaunay"),
        "float-filter-gain-floats": gain_table(first, census, "delaunay", "as_floats"),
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
