#!/usr/bin/env python3
"""Write the comparator chart and table of docs/benchmarking.md from committed result files.

    tools/comparator_table.py            # rewrite the chart and the tables
    tools/comparator_table.py --check    # fail if either is out of date
    tools/comparator_table.py --losses   # list the benchmarks where a comparator beats the library

The chart (docs/img/comparators-light.svg and comparators-dark.svg, one or
the other shown by the reader's colour scheme) summarizes the first compiler
of the table: for every implementation, how many times fewer CPU cycles per
call than the 1996 code, on a logarithmic axis around 1 (no difference).

One table per compiler: for each predicate and workload, median CPU cycles
per call of the 1996 reference, of this library and of every comparator
(docs/comparators.md), from bench/results/<name>-<machine>-<compiler>.json as
written by tools/bench_suite.py.

Marks:
  bold   the fastest in the row among the entries whose signs were checked
  †      the comparator's sign checksum differs from the reference's on this
         workload: it returned wrong signs
  ‡      the comparator answers a different question by design (symbolic
         perturbation, another orientation convention): no checksum is compared
"""
import json
import math
import os
import sys

from readme_chart import MONO, SANS, bar_path, coordinate

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MACHINE = "apple-m4"
COMPILERS = [("appleclang-21", "Apple clang 21"), ("gcc-16", "GCC 16")]
# (file name prefix, column heading)
COLUMNS = [
    ("baseline", "1996"),
    ("library", "this library"),
    ("indirect", "Indirect_Predicates"),
    ("geogram", "Geogram PCK"),
    ("cgal", "CGAL EPICK"),
    ("geometric_predicates", "GeometricPredicates"),
    ("gmp_rational", "GMP rationals"),
]
WORKLOADS = ["uniform", "mix_easy", "mix_surface", "stage_D", "wide_exponents"]
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
BEGIN, END = "<!-- comparator-table:begin -->", "<!-- comparator-table:end -->"
# A comparator is reported as faster than the library only beyond this margin
# (the acceptance rule of docs/benchmarking.md calls anything closer neutral).
MARGIN = 0.98


def load(kind, compiler):
    """{(predicate, workload): benchmark entry} of one result file, or None."""
    path = os.path.join(ROOT, "bench", "results", f"{kind}-{MACHINE}-{compiler}.json")
    if not os.path.isfile(path):
        return None
    with open(path) as file:
        data = json.load(file)
    return {(b["predicate"], b["workload"]): b for b in data["benchmarks"]
            if b["implementation"] != "overhead"}


def number(value):
    if value >= 100:
        return f"{value:,.0f}"
    return f"{value:.1f}"


def mark(entry):
    if not entry.get("checksum_checked", True):
        return "‡"
    if not entry.get("checksum_ok", True):
        return "†"
    return ""


def table():
    lines = []
    for compiler, label in COMPILERS:
        columns = [(heading, load(kind, compiler)) for kind, heading in COLUMNS]
        columns = [(heading, data) for heading, data in columns if data is not None]
        lines.append(f"**{label}**, CPU cycles per call:")
        lines.append("")
        lines.append("| predicate | workload | " + " | ".join(heading for heading, _ in columns) + " |")
        lines.append("|---|---|" + "--:|" * len(columns))
        for predicate in PREDICATES:
            for workload in WORKLOADS:
                entries = [data.get((predicate, workload)) for _, data in columns]
                checked = [e["cycles"] for e in entries if e is not None and not mark(e)]
                best = number(min(checked))  # ties at the printed precision are all bold
                cells = []
                for entry in entries:
                    if entry is None:
                        cells.append("-")
                        continue
                    text = number(entry["cycles"])
                    if not mark(entry) and text == best:
                        text = f"**{text}**"
                    cells.append(text + mark(entry))
                lines.append(f"| `{predicate}` | `{workload}` | " + " | ".join(cells) + " |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def losses():
    """Every benchmark, of all workloads, where a comparator is faster than the library."""
    lines = []
    for compiler, label in COMPILERS:
        library = load("library", compiler)
        for kind, heading in COLUMNS[2:]:
            data = load(kind, compiler)
            if data is None:
                continue
            for key, entry in data.items():
                ours = library.get(key)
                if ours is None or entry["cycles"] >= MARGIN * ours["cycles"]:
                    continue
                lines.append(
                    f"| {label} | `{key[0]}` | `{key[1]}` | {heading}{mark(entry)} | "
                    f"{number(entry['cycles'])} | {number(ours['cycles'])} | "
                    f"{ours['cycles'] / entry['cycles']:.2f}x |")
    header = ["| compiler | predicate | workload | comparator | its cycles | this library | library / comparator |",
              "|---|---|---|---|--:|--:|--:|"]
    return "\n".join(header + lines) + "\n"


TABLE_FILE = os.path.join("docs", "benchmarking.md")
CHART_FILES = {
    "light": os.path.join("docs", "img", "comparators-light.svg"),
    "dark": os.path.join("docs", "img", "comparators-dark.svg"),
}
# The chart: (file name prefix, legend label), one colour each, in this order.
CHART_SERIES = [
    ("library", "this library"),
    ("indirect", "Indirect_Predicates"),
    ("geogram", "Geogram PCK"),
    ("cgal", "CGAL EPICK"),
    ("geometric_predicates", "GeometricPredicates"),
]
CHART_WORKLOADS = [
    ("uniform", "random points"),
    ("mix_easy", "2% near-degenerate"),
    ("mix_surface", "60% near-degenerate"),
    ("stage_D", "hardest cases"),
    ("wide_exponents", "wide exponents"),
]
THEMES = {
    "light": {"series": ["#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac"],
              "text": "#191919", "muted": "#666666", "grid": "#e7e7e7", "axis": "#c2c2c2"},
    "dark": {"series": ["#338ced", "#e76624", "#00a888", "#d28e05", "#e24d8b"],
             "text": "#efefef", "muted": "#9c9c9c", "grid": "#303030", "axis": "#474747"},
}
# Geometry, in SVG user units. The axis runs from 0.01x to 100x.
WIDTH, PANEL_WIDTH, TOP = 840, 420, 66
GUTTER, DECADE, LOW_DECADE, HIGH_DECADE = 126, 46, -2, 2
BAR, BAR_GAP, ROW_GAP = 8, 3, 12
ROW = len(CHART_SERIES) * (BAR + BAR_GAP) - BAR_GAP + ROW_GAP
PANEL_HEIGHT = 28 + len(CHART_WORKLOADS) * ROW + 34


def chart(theme):
    """The SVG text of the chart, or None if a result file is missing."""
    compiler, compiler_label = COMPILERS[0]
    reference = load("baseline", compiler)
    series = [load(kind, compiler) for kind, _ in CHART_SERIES]
    if reference is None or any(data is None for data in series):
        return None
    ink = THEMES[theme]
    c = coordinate
    height = TOP + 2 * PANEL_HEIGHT
    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {WIDTH} {height}" '
        f'width="{WIDTH}" height="{height}" role="img" font-family="{SANS}" font-size="12">',
        "<title>Exact predicate implementations compared with the 1996 predicates.c</title>",
        "<desc>Bars: how many times fewer CPU cycles per call than the 1996 code each "
        "implementation needs, logarithmic axis, bars to the left are slower than the 1996 "
        "code. The numbers are in the table of the Comparators section.</desc>",
        f'<text x="0" y="14" font-size="13" font-weight="600" fill="{ink["text"]}">'
        "Times faster than the 1996 code (bars to the left: slower)</text>",
        f'<text x="0" y="31" font-size="11" fill="{ink["muted"]}">'
        f"Labels: speedup, then CPU cycles per call. {compiler_label}, Apple M4; logarithmic "
        "axis. † wrong signs on this workload; ‡ answers a different question.</text>",
    ]
    x = 0
    for index, (_, label) in enumerate(CHART_SERIES):       # legend: fixed slots
        out.append(f'<rect x="{x}" y="42" width="11" height="11" rx="2" '
                   f'fill="{ink["series"][index]}"/>')
        out.append(f'<text x="{x + 17}" y="52" fill="{ink["muted"]}">{label}</text>')
        x += 168
    for position, predicate in enumerate(PREDICATES):
        left = (position % 2) * PANEL_WIDTH
        top = TOP + (position // 2) * PANEL_HEIGHT
        x0, y0 = left + GUTTER, top + 28
        one = x0 - LOW_DECADE * DECADE                      # where 1x is
        bottom = y0 + len(CHART_WORKLOADS) * ROW
        out.append(f'<text x="{left}" y="{top + 14}" font-family="{MONO}" font-size="13" '
                   f'font-weight="600" fill="{ink["text"]}">{predicate}</text>')
        for decade in range(LOW_DECADE, HIGH_DECADE + 1):
            gx = one + decade * DECADE
            if decade != 0:
                out.append(f'<path d="M{gx} {y0}V{bottom}" stroke="{ink["grid"]}"/>')
            tick = f"{10 ** decade}×" if decade >= 0 else f"{10.0 ** decade:g}×"
            out.append(f'<text x="{gx}" y="{bottom + 15}" font-size="11" '
                       f'text-anchor="middle" fill="{ink["muted"]}">{tick}</text>')
        for row, (workload, text) in enumerate(CHART_WORKLOADS):
            y = y0 + row * ROW + ROW_GAP / 2
            block = len(CHART_SERIES) * (BAR + BAR_GAP) - BAR_GAP
            out.append(f'<text x="{x0 - 8}" y="{c(y + block / 2 + 4)}" '
                       f'text-anchor="end" fill="{ink["text"]}">{text}</text>')
            old = reference[(predicate, workload)]["cycles"]
            for index, data in enumerate(series):
                entry = data.get((predicate, workload))
                if entry is None:
                    continue
                ratio = old / entry["cycles"]
                length = min(max(math.log10(ratio), LOW_DECADE), HIGH_DECADE) * DECADE
                by = y + index * (BAR + BAR_GAP)
                if length >= 0.5:
                    path = bar_path(one, by, length, BAR)
                elif length <= -0.5:                         # slower: mirrored, to the left
                    path = bar_path(0, by, -length, BAR)
                    path = f'{path}" transform="translate({c(one)} 0) scale(-1 1)'
                else:
                    path = None
                if path:
                    out.append(f'<path d="{path}" fill="{ink["series"][index]}"/>')
                speedup = f"{ratio:.1f}×" if ratio >= 0.95 else f"{ratio:.2f}×"
                out.append(
                    f'<text x="{c(one + max(length, 0.0) + 5)}" y="{c(by + BAR)}" font-size="9.5">'
                    f'<tspan font-weight="600" fill="{ink["text"]}">{speedup}</tspan>'
                    f'<tspan dx="4" fill="{ink["muted"]}">{number(entry["cycles"])}'
                    f"{mark(entry)}</tspan></text>")
        out.append(f'<path d="M{one} {y0}V{bottom}" stroke="{ink["axis"]}"/>')
    out.append("</svg>")
    return "\n".join(out) + "\n"


def with_table(document, text):
    start, end = document.find(BEGIN), document.find(END)
    if start < 0 or end < 0:
        sys.exit(f"{TABLE_FILE} has no comparator-table markers")
    return document[:start + len(BEGIN)] + "\n" + text + document[end:]


def main():
    arguments = sys.argv[1:]
    if "--losses" in arguments:
        sys.stdout.write(losses())
        return
    with open(os.path.join(ROOT, TABLE_FILE), encoding="utf-8") as file:
        document = file.read()
    wanted = {TABLE_FILE: with_table(document, table())}
    for theme, path in CHART_FILES.items():
        text = chart(theme)
        if text is not None:
            wanted[path] = text
    if "--check" not in arguments:
        for path, text in wanted.items():
            os.makedirs(os.path.dirname(os.path.join(ROOT, path)), exist_ok=True)
            with open(os.path.join(ROOT, path), "w", encoding="utf-8", newline="\n") as file:
                file.write(text)
        return
    stale = []
    for path, text in wanted.items():
        try:
            with open(os.path.join(ROOT, path), encoding="utf-8", newline="") as file:
                if file.read().replace("\r\n", "\n") != text:
                    stale.append(path)
        except FileNotFoundError:
            stale.append(path)
    stale += [f"{TABLE_FILE} (no reference to {path})" for path in CHART_FILES.values()
              if path in wanted and os.path.basename(path) not in document]
    if stale:
        sys.exit("out of date: " + ", ".join(stale) + ": run tools/comparator_table.py")


if __name__ == "__main__":
    main()
