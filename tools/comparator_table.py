#!/usr/bin/env python3
"""Write the comparator chart and table of docs/benchmarking.md from committed result files.

    tools/comparator_table.py            # rewrite the chart and the tables
    tools/comparator_table.py --check    # fail if one of them is out of date
    tools/comparator_table.py --losses   # print the benchmarks where a comparator beats the library
    tools/comparator_table.py --readme   # print the phrases README.md must contain

The list of --losses is also written, and checked, between the
comparator-losses markers of docs/comparators.md. Checked as well: README.md
has the numbers of its sentences about the comparators as the files give
them (--readme prints the phrases it must contain), the number of rows of
that list among them.

The chart summarizes the first compiler of the table: for every
implementation, how many times fewer CPU cycles per call than the 1996 code,
on a logarithmic axis around 1 (no difference). It is four files under
docs/img: comparators-light.svg and comparators-dark.svg for a wide screen,
comparators-narrow-light.svg and comparators-narrow-dark.svg with the same
bars and numbers for a narrow one. The page shows one of the four, by the
reader's colour scheme and the width of the screen; each is drawn on an
opaque surface of its own, with room for its texts in the widest font it may
be drawn with (readme_chart.py, figure_text.py).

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

import benchlib
from figure_text import text_width
from readme_chart import (BAR_GAP, COLUMN_GAP, GROUP_GAP, HEAD, LABEL_GAP, MONO, NAME_GAP,
                          PANEL_HEAD, THEMES, TICK, bar_path, coordinate, frame, heading, surface,
                          svg_open)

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
# The list of --losses, in the page about the comparators.
LOSSES_FILE = os.path.join("docs", "comparators.md")
LOSSES_BEGIN, LOSSES_END = "<!-- comparator-losses:begin -->", "<!-- comparator-losses:end -->"
# A comparator is reported as faster than the library only beyond this margin
# (the acceptance rule of docs/benchmarking.md calls anything closer neutral).
MARGIN = 0.98
# The workloads of exactly degenerate inputs and of the stages of the 1996 code
# behind its first filter and in front of its last: where README.md says by how
# much a comparator's `orient2d` is ahead at most.
BEHIND_THE_FILTER = ["degenerate_lattice", "degenerate_53bit", "stage_B", "stage_Bx", "stage_C"]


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


def readme_phrases():
    """The phrases of README.md that quote these files, with the numbers the files give.

    README.md says these things about the comparators with a number in them. Its
    words are written by hand; the numbers are these:
      - by how much the library is ahead of the best comparator on the hardest
        cases (`stage_D`) of `orient3d`, `incircle` and `insphere`: the smallest
        and the largest of the ratios over both compilers, as whole numbers;
      - by how much GeometricPredicates' `incircle` is faster on random points
        (`uniform`) with the first compiler, in percent of its own cycles, and
        by how much Indirect_Predicates' `orient2d` is there;
      - by how much Indirect_Predicates' `orient2d` is faster on
        `wide_exponents`: the larger of the two compilers' ratios;
      - by how much a comparator's `orient2d` is faster at most on exactly
        degenerate inputs and on the inputs of the stages B, Bx and C of the
        1996 code (BEHIND_THE_FILTER), over both compilers;
      - on how many rows a comparator is ahead of the library by more than
        the margin: the rows of losses(), which the README points to. The
        README named two of them and read as if they were all.
    A comparator counts on a workload only if its signs were checked and right.
    """
    ahead = []
    for compiler, _ in COMPILERS:
        library = load("library", compiler)
        for predicate in PREDICATES[1:]:
            best = min(data[(predicate, "stage_D")]["cycles"]
                       for data in (load(kind, compiler) for kind, _ in COLUMNS[2:])
                       if data is not None and not mark(data[(predicate, "stage_D")]))
            ahead.append(best / library[(predicate, "stage_D")]["cycles"])
    first = COMPILERS[0][0]
    incircle = (load("library", first)[("incircle", "uniform")]["cycles"]
                / load("geometric_predicates", first)[("incircle", "uniform")]["cycles"])
    orient2d = (load("library", first)[("orient2d", "uniform")]["cycles"]
                / load("indirect", first)[("orient2d", "uniform")]["cycles"])
    wide = max(load("library", compiler)[("orient2d", "wide_exponents")]["cycles"]
               / load("indirect", compiler)[("orient2d", "wide_exponents")]["cycles"]
               for compiler, _ in COMPILERS)
    behind = max(load("library", compiler)[("orient2d", workload)]["cycles"]
                 / data[("orient2d", workload)]["cycles"]
                 for compiler, _ in COMPILERS
                 for data in (load(kind, compiler) for kind, _ in COLUMNS[2:])
                 if data is not None
                 for workload in BEHIND_THE_FILTER
                 if not mark(data[("orient2d", workload)]))
    rows = len(losses().splitlines()) - 2  # without the two lines of the table's head
    return [
        f"by {min(ahead):.0f}x to {max(ahead):.0f}x on the hardest `orient3d`, `incircle` and "
        "`insphere` inputs",
        f"GeometricPredicates' `incircle` is about {100 * (incircle - 1):.0f}% faster with "
        f"{COMPILERS[0][1].rsplit(' ', 1)[0]}",
        f"and Indirect_Predicates' `orient2d` about {100 * (orient2d - 1):.0f}%",
        f"Indirect_Predicates' `orient2d` is about {wide:.1f}x faster",
        f"a comparator's `orient2d` is up to {behind:.1f}x faster on exactly degenerate inputs",
        f"lists the {rows} rows on which a comparator is more than "
        f"{100 * (1 - MARGIN):.0f}% ahead",
    ]


TABLE_FILE = os.path.join("docs", "benchmarking.md")
CHART_FILES = {
    ("wide", "light"): os.path.join("docs", "img", "comparators-light.svg"),
    ("wide", "dark"): os.path.join("docs", "img", "comparators-dark.svg"),
    ("narrow", "light"): os.path.join("docs", "img", "comparators-narrow-light.svg"),
    ("narrow", "dark"): os.path.join("docs", "img", "comparators-narrow-dark.svg"),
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
# The colours are those of readme_chart.py, THEMES, and the measures of a
# panel those of its frame(). Geometry, in SVG user units, for the chart of a
# wide screen (two panels side by side) and of a narrow one (one under the
# other, the name of a workload above its bars). The axis runs from 0.01x to
# 100x; "decade" is the length of a factor of ten unless a label needs it
# shorter.
LAYOUTS = {
    "wide": {"width": 840, "columns": 2, "decade": 46, "above": False},
    "narrow": {"width": 300, "columns": 1, "decade": 56, "above": True},
}
LOW_DECADE, HIGH_DECADE = -2, 2
BAR = 9
PANEL_FOOT = 34
# The shortest bar that is drawn. A ratio within a few percent of 1 has a bar
# of less than half a unit on this axis, which nobody sees and which was left
# out of the wide chart while its label stood there (1.0×, a row with four
# bars and five labels). Such a ratio gets a bar of this length on its side of
# the axis; only a ratio of exactly 1 has none.
MIN_BAR = 1.0


def chart(theme, variant="wide"):
    """The SVG text of the chart, or None if a result file is missing."""
    compiler, compiler_label = COMPILERS[0]
    reference = load("baseline", compiler)
    series = [load(kind, compiler) for kind, _ in CHART_SERIES]
    if reference is None or any(data is None for data in series):
        return None
    ink, layout = THEMES[theme], LAYOUTS[variant]
    c = coordinate
    width, above = layout["width"], layout["above"]
    names = [text for _, text in CHART_WORKLOADS]
    panel_width, indent, block, group = frame(layout, names, len(CHART_SERIES), BAR, "0.01×")
    panel_height = PANEL_HEAD + len(CHART_WORKLOADS) * group + PANEL_FOOT
    # What is drawn behind each bar, and the decade that leaves room for it:
    # the label of a bar to the left stands right of the axis.
    labels, decade = {}, layout["decade"]
    room = panel_width - indent - LABEL_GAP - COLUMN_GAP
    for predicate in PREDICATES:
        for workload, _ in CHART_WORKLOADS:
            old = reference[(predicate, workload)]["cycles"]
            for index, data in enumerate(series):
                entry = data.get((predicate, workload))
                if entry is None:
                    continue
                ratio = old / entry["cycles"]
                speedup = f"{ratio:.1f}×" if ratio >= 0.95 else f"{ratio:.2f}×"
                count = number(entry["cycles"]) + mark(entry)
                wide = text_width(speedup, 9.5, "bold") + 4 + text_width(count, 9.5)
                decades = min(max(math.log10(ratio), LOW_DECADE), HIGH_DECADE)
                decade = min(decade, math.floor((room - wide) / (max(decades, 0.0) - LOW_DECADE)))
                labels[(predicate, workload, index)] = (decades, speedup, count)
    if decade < 12:
        sys.exit(f"the {variant} chart has no room for its labels: {room:g} units behind the "
                 "start of the axis")
    head, top_of_panels = heading(
        ink, width, ["Times faster than the 1996 code", "(bars to the left: slower)"],
        ["Labels: speedup, then CPU cycles per call.",
         f"{compiler_label}, Apple M4; logarithmic axis.",
         ["† wrong signs on this workload;", "‡ answers a different question."]],
        [label for _, label in CHART_SERIES])
    rows = math.ceil(len(PREDICATES) / layout["columns"])
    height = top_of_panels + rows * panel_height - (PANEL_FOOT - 22)
    out = [
        svg_open(width, height),
        "<title>Exact predicate implementations compared with the 1996 predicates.c</title>",
        "<desc>Bars: how many times fewer CPU cycles per call than the 1996 code each "
        "implementation needs, logarithmic axis, bars to the left are slower than the 1996 "
        "code. The numbers are in the table of the Comparators section.</desc>",
        surface(width, height, ink),
    ] + head
    for position, predicate in enumerate(PREDICATES):
        left = (position % layout["columns"]) * panel_width
        top = top_of_panels + (position // layout["columns"]) * panel_height
        x0, y0 = left + indent, top + PANEL_HEAD
        one = x0 - LOW_DECADE * decade                      # where 1x is
        bottom = y0 + len(CHART_WORKLOADS) * group
        out.append(f'<text x="{c(left)}" y="{c(top + 14)}" font-family="{MONO}" font-size="13" '
                   f'font-weight="600" fill="{ink["text"]}">{predicate}</text>')
        for decade_index in range(LOW_DECADE, HIGH_DECADE + 1):
            gx = one + decade_index * decade
            out.append(f'<path d="M{c(gx)} {c(bottom)}v{TICK}" stroke="{ink["axis"]}"/>')
            tick = f"{10 ** decade_index}×" if decade_index >= 0 else f"{10.0 ** decade_index:g}×"
            out.append(f'<text x="{c(gx)}" y="{c(bottom + 17)}" font-size="11" '
                       f'text-anchor="middle" fill="{ink["muted"]}">{tick}</text>')
        for row, (workload, text) in enumerate(CHART_WORKLOADS):
            y = y0 + row * group + GROUP_GAP / 2
            if above:
                out.append(f'<text x="{c(left)}" y="{c(y + 12)}" fill="{ink["text"]}">{text}'
                           "</text>")
                y += HEAD
                out.append(f'<path d="M{c(one)} {c(y - 2)}v{c(block + 4)}" '
                           f'stroke="{ink["axis"]}"/>')
            else:
                out.append(f'<text x="{c(x0 - NAME_GAP)}" y="{c(y + block / 2 + 4)}" '
                           f'text-anchor="end" fill="{ink["text"]}">{text}</text>')
            for index in range(len(CHART_SERIES)):
                if (predicate, workload, index) not in labels:
                    continue
                decades, speedup, count = labels[(predicate, workload, index)]
                length = decades * decade
                by = y + index * (BAR + BAR_GAP)
                if length > 0:
                    path = bar_path(one, by, max(length, MIN_BAR), BAR)
                elif length < 0:                             # slower: mirrored, to the left
                    path = bar_path(0, by, max(-length, MIN_BAR), BAR)
                    path = f'{path}" transform="translate({c(one)} 0) scale(-1 1)'
                else:                                        # exactly as fast: no bar
                    path = None
                if path:
                    out.append(f'<path d="{path}" fill="{ink["series"][index]}"/>')
                out.append(
                    f'<text x="{c(one + max(length, 0.0) + LABEL_GAP)}" y="{c(by + BAR - 1)}" '
                    'font-size="9.5">'
                    f'<tspan font-weight="600" fill="{ink["text"]}">{speedup}</tspan>'
                    f'<tspan dx="4" fill="{ink["muted"]}">{count}</tspan></text>')
        if not above:
            out.append(f'<path d="M{c(one)} {c(y0)}V{c(bottom)}" stroke="{ink["axis"]}"/>')
    out.append("</svg>")
    return "\n".join(out) + "\n"


def with_table(document, text, begin=BEGIN, end=END, name=TABLE_FILE):
    start, stop = document.find(begin), document.find(end)
    if start < 0 or stop < 0:
        sys.exit(f"{name} has no {begin[5:-10]} markers")
    return document[:start + len(begin)] + "\n" + text + document[stop:]


def main():
    arguments = sys.argv[1:]
    benchlib.only_known_arguments(arguments, __doc__, flags=["--check", "--losses", "--readme"])
    if "--losses" in arguments:
        sys.stdout.write(losses())
        return
    if "--readme" in arguments:
        print("\n".join(readme_phrases()))
        return
    with open(os.path.join(ROOT, TABLE_FILE), encoding="utf-8") as file:
        document = file.read()
    with open(os.path.join(ROOT, LOSSES_FILE), encoding="utf-8") as file:
        losses_document = file.read()
    wanted = {TABLE_FILE: with_table(document, table()),
              LOSSES_FILE: with_table(losses_document, losses(), LOSSES_BEGIN, LOSSES_END,
                                      LOSSES_FILE)}
    for (variant, theme), path in CHART_FILES.items():
        text = chart(theme, variant)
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
    with open(os.path.join(ROOT, "README.md"), encoding="utf-8") as file:
        readme = " ".join(file.read().split())
    stale += [f"README.md (the files give: \"{phrase}\"; see tools/comparator_table.py --readme)"
              for phrase in readme_phrases() if phrase not in readme]
    if stale:
        sys.exit("out of date: " + ", ".join(stale) + ": run tools/comparator_table.py")


if __name__ == "__main__":
    main()
