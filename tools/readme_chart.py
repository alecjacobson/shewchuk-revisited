#!/usr/bin/env python3
"""Draw the performance chart of README.md from committed result files.

    tools/readme_chart.py            # rewrite the chart, the table and the sentence
    tools/readme_chart.py --check    # fail if one of them is out of date

The chart compares bench/results/baseline-<machine>-<compiler>.json (the
pristine 1996 reference) with bench/results/library-<machine>-<compiler>.json
(this library), both written by tools/bench_suite.py. A bar is the ratio of
median CPU cycles per call, reference / library, on a logarithmic axis that
starts at 1 (no difference); its label repeats the ratio and both medians.

Written: four files under docs/img. performance-light.svg and
performance-dark.svg are the chart for a wide screen, two panels side by
side; performance-narrow-light.svg and performance-narrow-dark.svg are the
same bars and numbers for a narrow one, the panels one under the other and
the name of a workload above its bars. The README shows one of the four, by
the reader's colour scheme and the width of the screen; each is drawn on an
opaque surface of its own and can be read on a page of any colour. And the
same numbers as a table in docs/benchmarking.md between the
performance-table markers. And, between the harness-loop markers of that
page, the sentence that says what the harness's own loop costs: the rows
`overhead/<predicate>/uniform` that `tools/bench_suite.py --overhead` adds
to the baseline and library files, over every compiler that has both files
(the chart has two compilers; the sentence also the third, if its files are
there). Only the standard library is used and the output is deterministic.

The room of every text is reserved for the widest font the chart may be
drawn with (figure_text.py): the column of the workload names is as wide as
the longest of them there, and a decade of the axis shrinks if a label would
not fit behind its bar.
"""
import json
import math
import os
import sys

import benchlib
from figure_text import text_width, wrapped

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MACHINE = "apple-m4"
COMPILERS = [("appleclang-21", "Apple clang 21"), ("gcc-16", "GCC 16")]
WORKLOADS = [
    ("uniform", "random points"),
    ("mix_easy", "2% near-degenerate"),
    ("mix_surface", "60% near-degenerate"),
    ("stage_D", "hardest cases"),
]
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
BEGIN, END = "<!-- performance-table:begin -->", "<!-- performance-table:end -->"
LOOP_BEGIN, LOOP_END = "<!-- harness-loop:begin -->", "<!-- harness-loop:end -->"
# The compilers whose files the sentence about the harness's loop reads: those
# of the chart and, if its two files exist, a third.
LOOP_COMPILERS = ["appleclang-21", "gcc-16", "llvm-22"]
COUNT = {2: "two", 3: "three", 4: "four", 6: "six"}
TABLE_FILE = os.path.join("docs", "benchmarking.md")
CHART_FILES = {
    ("wide", "light"): os.path.join("docs", "img", "performance-light.svg"),
    ("wide", "dark"): os.path.join("docs", "img", "performance-dark.svg"),
    ("narrow", "light"): os.path.join("docs", "img", "performance-narrow-light.svg"),
    ("narrow", "dark"): os.path.join("docs", "img", "performance-narrow-dark.svg"),
}
# The colours of this chart and of the comparator chart (which uses all five
# series, this one the first two). Each variant is drawn on an opaque surface
# of its own, so that either file can be read on a page of any colour: white
# for the light variant and the canvas of GitHub's dark theme for the dark
# one, which is the page's own colour where the page shows the variant of its
# colour scheme. "border" is the hairline around the surface; "text" and
# "muted" are the inks of all text, at least 4.5:1 against the surface;
# "axis" is the rule at 1x and the ticks.
#
# "series" has one colour per compiler or implementation: blue, vermilion,
# aqua, yellow, magenta. Any two of the five are apart for a reader with
# deuteranopia, protanopia or tritanopia (at least 9.2, where 8 is the
# target: 100 times the distance in OKLab of the two colours as that reader
# sees them) and for normal vision (at least 17.3, where 15 is the floor),
# and each has 3:1 against its surface. Hue alone does not give that for
# five colours: the series are also steps of lightness (in the light
# variant blue, vermilion and magenta are dark, aqua and yellow light). The
# dark variant has a lighter step of each hue. The numbers are those of the
# simulation of Machado et al. (2009), which the thresholds belong to. They
# depend on it: under that of Brettel et al. (1997) vermilion and magenta
# are 7.7 (light) and 7.9 (dark) apart for tritanopia, below the target.
# tools/test_figures.py holds the files that are written to all of this, and
# to a colour of its own for every series of the legend (docs/benchmarking.md,
# "Figures").
THEMES = {
    "light": {"surface": "#ffffff", "border": "#d1d9e0",
              "series": ["#1873d6", "#d62a00", "#00a888", "#c48601", "#bc3995"],
              "text": "#191919", "muted": "#666666", "axis": "#c2c2c2"},
    "dark": {"surface": "#0d1117", "border": "#3d444d",
             "series": ["#2582e3", "#e33301", "#14b795", "#d28e05", "#ca459d"],
             "text": "#efefef", "muted": "#9c9c9c", "axis": "#474747"},
}
SANS = "-apple-system,BlinkMacSystemFont,'Segoe UI',Helvetica,Arial,sans-serif"
MONO = "ui-monospace,SFMono-Regular,Menlo,Consolas,monospace"

# Geometry, in SVG user units. A chart is drawn in 0..width; "decade" is the
# length of a factor of ten on the axis (1x..100x) unless a label needs it
# shorter; "above" puts the name of a workload on a line above its bars
# instead of into a column left of them.
LAYOUTS = {
    "wide": {"width": 840, "columns": 2, "decade": 76, "above": False},
    "narrow": {"width": 300, "columns": 1, "decade": 88, "above": True},
}
DECADES = 2
BAR, BAR_GAP, GROUP_GAP = 10, 4.5, 12         # a bar, between two bars, between two workloads
PAD, CORNER = 16, 6                           # the surface: margin around the chart, corner radius
NAME_GAP, LABEL_GAP, HEAD = 8, 5, 19          # name to axis, bar to label, the line of a name above
PANEL_HEAD, PANEL_FOOT, TICK = 28, 32, 4      # the name of a panel, its tick labels, a tick
COLUMN_GAP, LEGEND_GAP = 6, 22                # between a label and the next panel, legend entries
TITLE_LINE, NOTE_LINE = 18, 16                # from one line of the title, of the note, to the next


def cycles(kind, compiler):
    path = os.path.join(ROOT, "bench", "results", f"{kind}-{MACHINE}-{compiler}.json")
    with open(path) as file:
        data = json.load(file)
    # A baseline file made with the documented command (`bench_suite.py
    # --overhead`) also holds the harness's own loop, as the implementation
    # `overhead` on `uniform`. It is no row of the chart, and without this
    # condition it would stand in the place of the 1996 code on that workload.
    return {(b["predicate"], b["workload"]): b["cycles"] for b in data["benchmarks"]
            if b["implementation"] != "overhead"}


def number(value):
    return f"{value:,.0f}" if value >= 100 else f"{value:.1f}"


def measurements():
    return [(cycles("baseline", compiler), cycles("library", compiler))
            for compiler, _ in COMPILERS]


def table(data):
    lines = []
    for (compiler, label), (reference, library) in zip(COMPILERS, data):
        lines.append(f"**{label}**, CPU cycles per call, 1996 code → this library:")
        lines.append("")
        lines.append("| | " + " | ".join(text for _, text in WORKLOADS) + " |")
        lines.append("|---|" + "--:|" * len(WORKLOADS))
        for predicate in PREDICATES:
            cells = []
            for workload, _ in WORKLOADS:
                old, new = reference[(predicate, workload)], library[(predicate, workload)]
                cells.append(f"{number(old)} → {number(new)} (**{old / new:.1f}x**)")
            lines.append(f"| `{predicate}` | " + " | ".join(cells) + " |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def loop_sentence():
    """What the harness's own loop costs, from the `overhead` rows of the files."""
    cost, files, compilers = {}, 0, 0
    for compiler in LOOP_COMPILERS:
        paths = [os.path.join(ROOT, "bench", "results", f"{kind}-{MACHINE}-{compiler}.json")
                 for kind in ("baseline", "library")]
        if not all(os.path.isfile(path) for path in paths):
            continue
        compilers += 1
        for path in paths:
            with open(path) as file:
                rows = [b for b in json.load(file)["benchmarks"] if b["implementation"] == "overhead"]
            if sorted(b["predicate"] for b in rows) != sorted(PREDICATES):
                sys.exit(f"{os.path.basename(path)}: no row of the harness's own loop for each "
                         "predicate: make the file with tools/bench_suite.py --overhead")
            files += 1
            for b in rows:
                cost.setdefault(b["predicate"], []).append(b["cycles"])
    groups = []  # [(what it costs, [predicates])] in the order of the predicates
    for predicate in PREDICATES:
        low, high = f"{min(cost[predicate]):.1f}", f"{max(cost[predicate]):.1f}"
        said = low if low == high else f"{low} to {high}"
        for group in groups:
            if group[0] == said:
                group[1].append(f"`{predicate}`")
                break
        else:
            groups.append((said, [f"`{predicate}`"]))
    parts = [f"{said}{' cycles per call' if index == 0 else ''} for "
             + (" and ".join(names) if len(names) < 3 else ", ".join(names[:-1]) + " and " + names[-1])
             for index, (said, names) in enumerate(groups)]
    listed = parts[0] if len(parts) == 1 else ", ".join(parts[:-1]) + " and " + parts[-1]
    return (f"Cycles per call include the harness's loop: {listed}, over the "
            f"{COUNT.get(files, files)} files of the {COUNT.get(compilers, compilers)} compilers (the "
            "rows `overhead/<predicate>/uniform` that `--overhead` adds to them: the loop around a "
            "function that subtracts two of its coordinates).\n")


def coordinate(value):
    text = f"{value:.1f}"
    return text[:-2] if text.endswith(".0") else text


def bar_path(x, y, length, thickness):
    """A horizontal bar: square at the baseline, rounded at the data end."""
    radius = min(4.0, length, thickness / 2)
    c = coordinate
    return (f"M{c(x)} {c(y)}h{c(length - radius)}"
            f"a{c(radius)} {c(radius)} 0 0 1 {c(radius)} {c(radius)}"
            f"v{c(thickness - 2 * radius)}"
            f"a{c(radius)} {c(radius)} 0 0 1 -{c(radius)} {c(radius)}"
            f"h-{c(length - radius)}z")


def svg_open(width, height):
    """The <svg> tag of a chart drawn in 0..width by 0..height: PAD more on every side."""
    wide, high = coordinate(width + 2 * PAD), coordinate(height + 2 * PAD)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{-PAD} {-PAD} {wide} {high}" '
            f'width="{wide}" height="{high}" role="img" font-family="{SANS}" font-size="12">')


def surface(width, height, ink):
    """The opaque surface under such a chart: the whole viewBox, its border just inside."""
    c = coordinate
    return (f'<rect x="{c(0.5 - PAD)}" y="{c(0.5 - PAD)}" width="{width + 2 * PAD - 1}" '
            f'height="{c(height + 2 * PAD - 1)}" rx="{CORNER}" fill="{ink["surface"]}" '
            f'stroke="{ink["border"]}"/>')


def heading(ink, width, title, note, legend):
    """(elements, height) of the title, the note under it and the legend of a chart `width` wide.

    title and note are lists of parts (sentences, clauses) that figure_text
    puts on lines that fit, a part whole where it can. The legend stands
    right of the title where there is room for it on that line, else in rows
    under the note. It is a group with the id "legend" and has one key per
    series, a swatch in the colour of the series, each followed by its name:
    tools/test_figures.py reads the series of a figure there. The height is
    where the first panel starts.
    """
    out = []
    y = 14
    lines = wrapped(title, 13, width, "bold")
    entries = [(label, 17 + text_width(label, 12)) for label in legend]
    row = sum(wide for _, wide in entries) + LEGEND_GAP * (len(entries) - 1)
    beside = (len(lines) == 1
              and text_width(lines[0], 13, "bold") + 2 * LEGEND_GAP + row <= width)
    for line in lines:
        out.append(f'<text x="0" y="{y}" font-size="13" font-weight="600" '
                   f'fill="{ink["text"]}">{line}</text>')
        y += TITLE_LINE
    for line in wrapped(note, 11, width):
        out.append(f'<text x="0" y="{y}" font-size="11" fill="{ink["muted"]}">{line}</text>')
        y += NOTE_LINE
    x, top = (width - row, 4) if beside else (0, y - 4)
    out.append('<g id="legend">')
    for index, (label, wide) in enumerate(entries):
        if not beside and x > 0 and x + wide > width:
            x, top = 0, top + 18
        out.append(f'<rect x="{coordinate(x)}" y="{top}" width="11" height="11" rx="2" '
                   f'fill="{ink["series"][index]}"/>')
        out.append(f'<text x="{coordinate(x + 17)}" y="{top + 10}" fill="{ink["muted"]}">'
                   f"{label}</text>")
        x += wide + LEGEND_GAP
    out.append("</g>")
    return out, (y - 1 if beside else top + 24)


def frame(layout, names, bars, bar, first_tick):
    """The measures of a panel that both charts share.

    names are the names of the groups of bars (the workloads), bars the
    number of bars in a group, bar the thickness of one, first_tick the label
    of the first tick of the axis. Returns the width of a panel, the distance
    from its left edge to where its axis starts, the height of the bars of a
    group, and the height of a group with what is above and below it.
    """
    panel_width = layout["width"] / layout["columns"]
    if layout["above"]:
        # The first tick label is centred on the start of the axis.
        indent = math.ceil(text_width(first_tick, 11) / 2)
    else:
        indent = math.ceil(max(text_width(name, 12) for name in names)) + NAME_GAP
    block = bars * bar + (bars - 1) * BAR_GAP
    return panel_width, indent, block, (HEAD if layout["above"] else 0) + block + GROUP_GAP


def chart(data, theme, variant="wide"):
    ink, layout = THEMES[theme], LAYOUTS[variant]
    c = coordinate
    width, above = layout["width"], layout["above"]
    names = [text for _, text in WORKLOADS]
    panel_width, indent, block, group = frame(layout, names, len(COMPILERS), BAR, "1×")
    panel_height = PANEL_HEAD + len(WORKLOADS) * group + PANEL_FOOT
    # What is drawn behind each bar, and the decade that leaves room for it.
    labels, decade = {}, layout["decade"]
    room = panel_width - indent - LABEL_GAP - COLUMN_GAP
    for predicate in PREDICATES:
        for workload, _ in WORKLOADS:
            for index, (reference, library) in enumerate(data):
                old, new = reference[(predicate, workload)], library[(predicate, workload)]
                ratio = old / new
                speedup, medians = f"{ratio:.1f}×", f"{number(old)} → {number(new)}"
                wide = text_width(speedup, 10.5, "bold") + 5 + text_width(medians, 10.5)
                # A ratio below 1 (slower) would need a bar to the left: clamp
                # the bar, the label still states the ratio.
                decades = min(max(math.log10(ratio), 0.0), DECADES)
                if decades > 0:
                    decade = min(decade, math.floor((room - wide) / decades))
                labels[(predicate, workload, index)] = (decades, speedup, medians)
    if decade < 20 or room < max(text_width(s, 10.5, "bold") + 5 + text_width(m, 10.5)
                                 for _, s, m in labels.values()):
        sys.exit(f"the {variant} chart has no room for its labels: {room:g} units behind the axis")
    head, top_of_panels = heading(
        ink, width, ["Times faster than the 1996 code"],
        [["Labels: speedup, then CPU cycles per call,", "1996 code → this library."],
         "Apple M4; logarithmic axis."], [label for _, label in COMPILERS])
    rows = math.ceil(len(PREDICATES) / layout["columns"])
    height = top_of_panels + rows * panel_height - (PANEL_FOOT - 22)
    out = [
        svg_open(width, height),
        "<title>Speedup of this library over the 1996 predicates.c</title>",
        "<desc>Bars: how many times fewer CPU cycles per call than the 1996 code, "
        "logarithmic axis, for four predicates, four workloads and two compilers. "
        "The numbers are tabulated in docs/benchmarking.md.</desc>",
        surface(width, height, ink),
    ] + head
    for position, predicate in enumerate(PREDICATES):
        left = (position % layout["columns"]) * panel_width
        top = top_of_panels + (position // layout["columns"]) * panel_height
        x0, y0 = left + indent, top + PANEL_HEAD
        bottom = y0 + len(WORKLOADS) * group
        out.append(f'<text x="{c(left)}" y="{c(top + 14)}" font-family="{MONO}" font-size="13" '
                   f'font-weight="600" fill="{ink["text"]}">{predicate}</text>')
        for decade_index in range(DECADES + 1):
            gx = x0 + decade_index * decade
            out.append(f'<path d="M{c(gx)} {c(bottom)}v{TICK}" stroke="{ink["axis"]}"/>')
            out.append(f'<text x="{c(gx)}" y="{c(bottom + 17)}" font-size="11" '
                       f'text-anchor="middle" fill="{ink["muted"]}">{10 ** decade_index}×</text>')
        for row, (workload, text) in enumerate(WORKLOADS):
            y = y0 + row * group + GROUP_GAP / 2
            if above:
                out.append(f'<text x="{c(left)}" y="{c(y + 12)}" fill="{ink["text"]}">{text}'
                           "</text>")
                y += HEAD
                out.append(f'<path d="M{c(x0)} {c(y - 2)}v{c(block + 4)}" stroke="{ink["axis"]}"/>')
            else:
                out.append(f'<text x="{c(x0 - NAME_GAP)}" y="{c(y + block / 2 + 4)}" '
                           f'text-anchor="end" fill="{ink["text"]}">{text}</text>')
            for index in range(len(COMPILERS)):
                decades, speedup, medians = labels[(predicate, workload, index)]
                length = decades * decade
                by = y + index * (BAR + BAR_GAP)
                if length > 0:
                    out.append(f'<path d="{bar_path(x0, by, length, BAR)}" '
                               f'fill="{ink["series"][index]}"/>')
                out.append(
                    f'<text x="{c(x0 + length + LABEL_GAP)}" y="{c(by + BAR - 1)}" '
                    'font-size="10.5">'
                    f'<tspan font-weight="600" fill="{ink["text"]}">{speedup}</tspan>'
                    f'<tspan dx="5" fill="{ink["muted"]}">{medians}</tspan>'
                    "</text>")
        if not above:
            out.append(f'<path d="M{c(x0)} {c(y0)}V{c(bottom)}" stroke="{ink["axis"]}"/>')
    out.append("</svg>")
    return "\n".join(out) + "\n"


def with_table(document, text, begin=BEGIN, end=END):
    start, stop = document.find(begin), document.find(end)
    if start < 0 or stop < 0:
        sys.exit(f"{TABLE_FILE} has no {begin[5:-10]} markers")
    return document[:start + len(begin)] + "\n" + text + document[stop:]


def main():
    benchlib.only_known_arguments(sys.argv[1:], __doc__, flags=["--check"])
    data = measurements()
    wanted = {path: chart(data, theme, variant) for (variant, theme), path in CHART_FILES.items()}
    with open(os.path.join(ROOT, TABLE_FILE), encoding="utf-8") as file:
        wanted[TABLE_FILE] = with_table(with_table(file.read(), table(data)), loop_sentence(),
                                        LOOP_BEGIN, LOOP_END)
    if "--check" not in sys.argv[1:]:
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
    with open(os.path.join(ROOT, "README.md"), encoding="utf-8") as file:
        readme = file.read()
    stale += [f"README.md (no reference to {path})" for path in CHART_FILES.values()
              if path.replace(os.sep, "/") not in readme]
    if stale:
        sys.exit("out of date: " + ", ".join(stale) + ": run tools/readme_chart.py")


if __name__ == "__main__":
    main()
