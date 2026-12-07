#!/usr/bin/env python3
"""Write the hosted-runner tables of docs/benchmarking.md from committed result files.

    tools/hosted_table.py            # rewrite the tables
    tools/hosted_table.py --check    # fail if the page or the README is out of date
    tools/hosted_table.py --readme   # print the sentence README.md must contain
    tools/hosted_table.py --all      # print every workload of every run (written nowhere):
                                     # 1996 code / library, and x86-64 / x86-64-v3 builds
    tools/hosted_table.py --dir DIR  # print the tables for the files in DIR (new runs)

Input: bench/results/paired-github-hosted-<machine>-<compiler>-<run>.json, one
file per job of .github/workflows/bench.yml, that is per runner (a virtual
machine) and compiler, written there by tools/bench_rounds.py. A file holds,
per benchmark and round, the time per call of the 1996 reference and of the
library for every target the job built. selfcheck-github-hosted-*.json are
the same with every binary measured against itself.

What is computed. Per file, target and benchmark: the ratio reference /
library of every round, their median, and the distribution-free 95% interval
of that median. Per machine, compiler, target and benchmark: the median over
the files (the runners) of those medians, and the smallest and the largest.
A cell of a table is that median with the range of the runners behind it;
"-" if a runner has too few usable rounds for the benchmark. A cell is marked
if a runner's interval is wide, or if a runner's ratio depends on the chunks
that tools/bench_rounds.py calls disturbed.

Written: everything between the hosted-table markers of docs/benchmarking.md,
which is every number of that page's section "x86-64": the text around the
markers names none. Checked as well: README.md contains the sentence this
script derives from the same numbers (printed by --readme). Only the standard
library is used and the output is deterministic.
"""
import glob
import json
import os
import re
import sys

import bench_rounds
import benchlib
import compare_revs

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ROOT, "bench", "results")
TABLE_FILE = os.path.join("docs", "benchmarking.md")
BEGIN, END = "<!-- hosted-table:begin -->", "<!-- hosted-table:end -->"
# The section of the page that the tables belong to. Outside the markers it
# may name no percentage, no ratio and no decimal number, except these: they
# would not follow the result files.
SECTION = "## x86-64"
NOT_FROM_THE_FILES = ("95%",)  # the confidence of the intervals, a constant of the method
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
# The workloads of the README chart, with its wording.
HEADLINE = [
    ("uniform", "random points"),
    ("mix_easy", "2% near-degenerate"),
    ("mix_surface", "60% near-degenerate"),
    ("stage_D", "hardest cases"),
]
ARCHITECTURES = {"x86_64": "x86-64", "aarch64": "arm64"}
METRICS = {"ns": "wall-clock time", "cycles": "CPU cycles"}
# A cell gets the mark WIDE if, on some runner, the 95% interval of the ratio
# within the run is wider than +- this many percent of the ratio ...
WIDE_INTERVAL = 2.0
WIDE = "°"
# ... and the mark MOVED if, on some runner, the ratio changes by more than
# this many percent when the disturbed chunks are left out.
MOVED_BY = 3.0
MOVED = "‡"
# Two runners with the same processor model are "apart" on a row beyond this many percent.
APART = 3.0
# x86-64 against x86-64-v3: a workload is listed if the median over the
# runners is this many percent away from 1.
TARGET_NOTABLE = 10.0


class Run:
    """One result file: one runner, one compiler."""

    def __init__(self, path):
        with open(path) as file:
            self.data = json.load(file)
        if self.data.get("format") in bench_rounds.EARLIER_FORMATS:
            sys.exit(f"{path}: written in an earlier format, without the chunk statistics. Summarize "
                     "the run again from its artifact: tools/bench_rounds.py --from-raw RAW --like "
                     "FILE --out FILE")
        if self.data.get("format") != bench_rounds.FORMAT:
            sys.exit(f"{path}: not a file of tools/bench_rounds.py")
        self.path = path
        self.context = context = self.data["context"]
        machine = context["machine"]
        self.metric = "cycles" if context["metric"] == "cycles" else "ns"
        self.machine = ARCHITECTURES.get(machine["arch"], machine["arch"])
        self.cpu = machine.get("cpu model name") or machine.get("lscpu Model name") or context["cpu"]
        self.cpu = self.cpu.replace("(R)", "").replace(" CPU @", " @").replace(" Processor", "")
        self.run_id = context["notes"].get("run_id", "?")
        family, version = self.data["sides"][0]["c_compiler"].split()[:2]
        self.compiler_version = {"GNU": "GCC", "Clang": "clang"}.get(family, family) + " " + version
        self.compiler = self.compiler_version.split(".")[0]
        self.targets = [side["label"].partition("@")[2] for side in self.data["sides"]
                        if side["implementation"] == "reference" and "-again@" not in side["label"]]
        self.keys = [(b["predicate"], b["workload"]) for b in self.data["benchmarks"]]
        self._values = {}

    def ratio(self, numerator, denominator, key, metric=None, undisturbed=False):
        """Statistics of numerator / denominator (two side labels) on one benchmark, or None.

        In the run's own metric (cycles if it has a counter) unless one is
        named; over every chunk, or without the disturbed ones.
        """
        metric = metric or self.metric
        for label in (numerator, denominator):
            if (metric, label, undisturbed) not in self._values:
                self._values[metric, label, undisturbed] = bench_rounds.per_call(
                    self.data, metric, label, undisturbed)
        return bench_rounds.ratio_statistics(self._values[metric, numerator, undisturbed][key],
                                             self._values[metric, denominator, undisturbed][key])

    def speedup(self, target, key, metric=None, undisturbed=False):
        return self.ratio(f"reference@{target}", f"library@{target}", key, metric, undisturbed)


def load(kind, directory=None):
    paths = sorted(glob.glob(os.path.join(directory or RESULTS, f"{kind}-github-hosted-*.json")))
    return [Run(path) for path in paths]


def groups(runs):
    """[(machine, compiler, [runs])]: x86-64 first, GCC first."""
    order = sorted({(run.machine, run.compiler) for run in runs},
                   key=lambda key: (key[0] != "x86-64", key[0], not key[1].startswith("GCC"), key[1]))
    return [(machine, compiler, [run for run in runs if (run.machine, run.compiler) == (machine, compiler)])
            for machine, compiler in order]


def times(value):
    """A ratio as text: enough digits to tell 1.04 from 1.12, no more."""
    if value < 1.995:
        return f"{value:.2f}"
    if value < 99.95:
        return f"{value:.1f}"
    return f"{value:,.0f}"


def about(value):
    """A ratio to two significant digits: what a single runner's median supports."""
    return f"{float(f'{value:.2g}'):,.0f}" if value >= 9.95 else f"{value:.2g}"


def summary(statistics):
    """(median, smallest, largest) of the runners' ratios, or None if a runner has none."""
    if not statistics or any(entry is None for entry in statistics):
        return None
    ratios = [entry["ratio"] for entry in statistics]
    return benchlib.median(ratios), min(ratios), max(ratios)


def half_width(entry):
    """Half the 95% interval of a ratio, in percent of the ratio."""
    return 50.0 * (entry["high"] - entry["low"]) / entry["ratio"]


def moved_by(entry, clean):
    """By how many percent a ratio changes without the disturbed chunks (signed), or None."""
    return None if clean is None else 100.0 * (clean["ratio"] / entry["ratio"] - 1.0)


def marks(statistics, clean):
    """The marks of a cell, from every runner's statistics with and without disturbed chunks."""
    if not statistics or any(entry is None for entry in statistics):
        return ""
    wide = any(half_width(entry) > WIDE_INTERVAL for entry in statistics)
    shifts = [moved_by(entry, other) for entry, other in zip(statistics, clean)]
    moved = any(shift is None or abs(shift) > MOVED_BY for shift in shifts)
    return (WIDE if wide else "") + (MOVED if moved else "")


def cell(statistics, bold=True, mark=""):
    """**median**x (smallest-largest) over the runners."""
    result = summary(statistics)
    if result is None:
        return "-"
    middle = f"{times(result[0])}x"
    return (f"**{middle}**" if bold else middle) + f" ({times(result[1])}–{times(result[2])})" + mark


def faster(statistics):
    """The acceptance rule of docs/benchmarking.md, for one runner's reference / library."""
    return compare_revs.classify(1.0 / statistics["ratio"], 1.0 / statistics["high"],
                                 1.0 / statistics["low"]) == "faster"


def percent(value):
    return f"{value:.1f}%" if value < 9.95 else f"{value:.0f}%"


def share(value):
    """A small percentage: two decimals below a tenth of a percent."""
    return f"{value:.2f}%" if value < 0.095 else percent(value)


def three(value):
    """A ratio to three significant digits, for two values that are compared."""
    return f"{value:.2f}x" if value < 9.995 else f"{value:.1f}x" if value < 99.95 else f"{value:,.0f}x"


def spread(values):
    """Largest over smallest, minus one, in percent."""
    return 100.0 * (max(values) / min(values) - 1.0)


def distribution(rows):
    """'median a, nine in ten below b, largest c (where)' for [(value, where), ...]."""
    values = sorted(value for value, _ in rows)
    largest, where = max(rows)
    return (f"median {percent(benchlib.median(values))}, nine in ten below "
            f"{percent(values[(9 * len(values)) // 10])}, largest {percent(largest)} ({where})")


def name(key, compiler=None, target=None):
    extra = ", ".join(text for text in (compiler, f"`{target}`" if target else None) if text)
    return f"`{key[0]}` `{key[1]}`" + (f", {extra}" if extra else "")


def count(number, singular, plural=None):
    return f"{number:,} {singular if number == 1 else plural or singular + 's'}"


# ---------------------------------------------------------------------------
# The pieces of the section
# ---------------------------------------------------------------------------

def runs_table(runs, checks):
    lines = ["| run | job | processor | kernel | runner image | compiler | revision | measured | rounds |",
             "|---|---|---|---|---|---|---|---|--:|"]
    modified = False
    for kind, files in (("", runs), (", self-check", checks)):
        for _, _, members in groups(files):
            for run in members:
                notes, sides = run.context["notes"], run.data["sides"]
                revisions = sorted({side["git_revision"][:7] for side in sides})
                dirty = any(side["git_dirty"] for side in sides)
                modified = modified or dirty
                lines.append(f"| {run.run_id} | {notes.get('job', '?')}{kind} | {run.cpu} | "
                             f"{run.context['machine']['kernel']} | {notes.get('runner_image', '?')} | "
                             f"{run.compiler_version} | {', '.join(revisions)}{'†' if dirty else ''} | "
                             f"{METRICS[run.metric]} | {run.context['rounds']} |")
    if modified:
        lines += ["", "† the harness recorded the checkout as modified when it was built."]
    return lines


def processors(members):
    counts = {}
    for run in members:
        counts[run.cpu] = counts.get(run.cpu, 0) + 1
    return ", ".join(f"{number} on {cpu}"
                     for cpu, number in sorted(counts.items(), key=lambda item: (-item[1], item[0])))


def headline_table(members, targets, ratio, bold=True):
    """Predicates by headline workloads; one line per target if there are several."""
    several = len(targets) > 1
    lines = ["| | " + ("target | " if several else "") + " | ".join(text for _, text in HEADLINE) + " |",
             "|---|" + ("---|" if several else "") + "--:|" * len(HEADLINE)]
    for predicate in PREDICATES:
        for index, target in enumerate(targets):
            cells = []
            for workload, _ in HEADLINE:
                statistics = [ratio(run, target, (predicate, workload)) for run in members]
                clean = [ratio(run, target, (predicate, workload), undisturbed=True) for run in members]
                cells.append(cell(statistics, bold, marks(statistics, clean)))
            lines.append(f"| {f'`{predicate}`' if index == 0 else ''} | "
                         + (f"`{target}` | " if several else "") + " | ".join(cells) + " |")
    return lines


def marks_legend(lines):
    """The footnote for the marks that occur in `lines`."""
    text = "\n".join(lines)
    legend = []
    if WIDE in text:
        legend.append(f"{WIDE} on at least one runner the 95% interval of this ratio within the run is "
                      f"wider than ±{WIDE_INTERVAL:g}%: the value differs from process to process.")
    if MOVED in text:
        legend.append(f"{MOVED} on at least one runner this ratio changes by more than {MOVED_BY:g}% "
                      "when the disturbed chunks are left out (the bullet \"Disturbed chunks\" lists the "
                      "runs and both values for the ratio of the 1996 code to the library).")
    return [" ".join(legend), ""] if legend else []


def every_row(runs, machine):
    """(compiler, target, key, members, statistics of every runner) of every benchmark."""
    for group_machine, compiler, members in groups(runs):
        if group_machine != machine:
            continue
        for target in members[0].targets:
            for key in members[0].keys:
                statistics = [run.speedup(target, key) for run in members]
                if all(statistics):
                    yield compiler, target, key, members, statistics


def not_faster(runs, machine):
    """Rows on which the library is not faster on every runner, and the smallest ratio of any run."""
    rows = list(every_row(runs, machine))
    losses = [f"{name(key, compiler, target)}: {cell(statistics, bold=False)}"
              for compiler, target, key, _, statistics in rows
              if not all(faster(entry) for entry in statistics)]
    smallest = min((min(entry["ratio"] for entry in statistics), name(key, compiler, target))
                   for compiler, target, key, _, statistics in rows)
    return len(rows), losses, smallest


def reliability(runs, machine):
    """Bullets: how much a ratio and a time vary within a run, between runners, between models."""
    interval, clocks, ratio_same, ratio_all = [], [], [], []
    cycles_same, time_same, time_all = [], [], []
    pairs = disjoint = 0
    wide = {}  # workload -> [rows of single runs with a wide interval, all of them]
    for compiler, target, key, members, statistics in every_row(runs, machine):
        where = name(key, compiler, target)
        interval += [(half_width(entry), where) for entry in statistics]
        tally = wide.setdefault(key, [0, 0])
        tally[0] += sum(1 for entry in statistics if half_width(entry) > WIDE_INTERVAL)
        tally[1] += len(statistics)
        # The same rounds by the clock, which every run has.
        wall = [run.speedup(target, key, "ns") for run in members]
        clocks += [(100.0 * abs(clock["ratio"] / entry["ratio"] - 1.0), where)
                   for run, entry, clock in zip(members, statistics, wall) if run.metric == "cycles"]
        by_cpu = {}
        for run, entry, clock in zip(members, statistics, wall):
            by_cpu.setdefault(run.cpu, []).append((run, entry, clock))
        everything = list(zip(members, statistics, wall))
        for entries in list(by_cpu.values()) + [everything]:
            if len(entries) < 2:
                continue
            same = entries is not everything
            (ratio_same if same else ratio_all).append((spread([e["ratio"] for _, e, _ in entries]), where))
            if same:
                for first in range(len(entries)):
                    for second in range(first + 1, len(entries)):
                        a, b = entries[first][1], entries[second][1]
                        pairs += 1
                        disjoint += a["high"] < b["low"] or b["high"] < a["low"]
            for side, implementation in (("numerator", "1996 code"), ("denominator", "library")):
                which = f"{implementation}, {where}"
                (time_same if same else time_all).append((spread([c[side] for _, _, c in entries]), which))
                counted = [e[side] for run, e, _ in entries if run.metric == "cycles"]
                if same and len(counted) > 1:
                    cycles_same.append((spread(counted), which))
    models = len({run.cpu for run in runs if run.machine == machine})
    between = "between runners with the same processor model (largest over smallest, minus one)"
    lines = [f"- Within one run, the 95% interval of a ratio is ± {distribution(interval)}."]
    often = sorted(((tally[0], key) for key, tally in wide.items() if tally[0]),
                   key=lambda item: (-item[0], item[1]))[:4]
    if often:
        lines[0] += (f" It is wider than ±{WIDE_INTERVAL:g}% in "
                     f"{sum(tally[0] for tally in wide.values())} of the {count(len(interval), 'row')} "
                     "of single runs, most often on "
                     + ", ".join(f"{name(key)} ({number} of {wide[key][1]})" for number, key in often) + ".")
    if clocks:
        lines.append("- On the runners with a cycle counter, the ratio of wall-clock times of the same "
                     f"rounds differs from the ratio of cycles by {distribution(clocks)}.")
    if ratio_same:
        apart = sum(1 for value, _ in ratio_same if value > APART)
        lines.append(
            f"- A ratio, {between}: {distribution(ratio_same)}. More than {APART:g}% apart: {apart} of "
            f"the {count(len(ratio_same), 'row')} that two or more such runners measured. The 95% "
            f"intervals of two such runners do not overlap in {disjoint:,} of {pairs:,} cases: the "
            "interval of a run says how well that run resolved its own runner, not how far another "
            "runner is.")
    if ratio_all and models > 1:
        lines.append(f"- A ratio, between all runners of a compiler ({models} processor models): "
                     f"{distribution(ratio_all)}.")
    if cycles_same:
        lines.append(f"- Cycles per call, {between}: {distribution(cycles_same)}.")
    if time_same:
        lines.append(f"- Nanoseconds per call, {between}: {distribution(time_same)}.")
    if time_all and models > 1:
        lines.append(f"- Nanoseconds per call, between all runners of a compiler: {distribution(time_all)}.")
    return lines


def disturbance(runs, machine):
    """Bullet: how many chunks were disturbed, and what the ratios are without them."""
    members = [run for run in runs if run.machine == machine]
    chunks = discarded = disturbed = passes = not_judged = 0
    shares = []
    for run in members:
        counts = bench_rounds.chunk_counts(run.data, run.metric)
        chunks, discarded, disturbed = chunks + counts[0], discarded + counts[1], disturbed + counts[2]
        passes, not_judged = passes + counts[3], not_judged + counts[4]
        shares.append(100.0 * counts[2] / counts[0])
    shifts, moved, rows = [], [], 0
    for compiler, target, key, group, statistics in every_row(runs, machine):
        for run, entry in zip(group, statistics):
            rows += 1
            where = f"{name(key, compiler, target)}, run {run.run_id} ({run.cpu})"
            shift = moved_by(entry, run.speedup(target, key, undisturbed=True))
            if shift is None:
                moved.append((float("inf"), f"{where}: {three(entry['ratio'])}; too few rounds are left "
                              "without the disturbed chunks to say"))
                continue
            shifts.append((shift, where))
            if abs(shift) > MOVED_BY:
                moved.append((abs(shift), f"{where}: {three(entry['ratio'])}, without the disturbed "
                              f"chunks {three(entry['ratio'] * (1.0 + shift / 100.0))}"))
    without = ""
    if shifts:
        signed = benchlib.median([shift for shift, _ in shifts])
        without = ("Without them a ratio differs by "
                   f"{distribution([(abs(shift), where) for shift, where in shifts])}; the median of the "
                   f"signed change is {signed:+.1f}%. ")
    lines = [
        f"- Disturbed chunks. The harness discarded {discarded:,} of the {chunks:,} chunks of these runs: "
        "on Linux it can only tell that a process was moved to another CPU, and the workflow pins "
        "every process to one. Compared across the rounds of a run (a chunk is disturbed if it took "
        f"more than {1.0 + bench_rounds.DISTURBED_EXCESS:.2f} times what the same chunk takes in the "
        f"median round, relative to the median chunk of its pass), {share(100.0 * disturbed / chunks)} "
        f"of the chunks were disturbed ({share(min(shares))} to {share(max(shares))} per run); "
        f"{not_judged:,} of the {passes:,} passes have chunks shorter than "
        f"{bench_rounds.MIN_JUDGED_CHUNK_NS // 1000} microseconds and were not judged. "
        f"Every number of this section includes the disturbed chunks. {without}It differs by more than "
        f"{MOVED_BY:g}% in {len(moved)} of the {count(rows, 'row')} of single runs"
        + (":" if moved else ".")]
    lines += [f"  - {text}" for _, text in sorted(moved, reverse=True)]
    return lines


def number(value):
    return f"{value:,.0f}" if value >= 100 else f"{value:.1f}"


def cycles_tables(runs):
    """Per processor model with a cycle counter: cycles per call, as in the Apple M4 table."""
    lines = []
    for machine, compiler, members in groups(runs):
        target = members[0].targets[0]
        for cpu in sorted({run.cpu for run in members if run.metric == "cycles"}):
            counted = [run for run in members if run.cpu == cpu and run.metric == "cycles"]
            lines += [f"**{machine}, {compiler}, {cpu}** ({count(len(counted), 'runner')}), CPU cycles "
                      "per call, 1996 code → this library"
                      + (f", built for `{target}`:" if machine == "x86-64" else ":"), "",
                      "| | " + " | ".join(text for _, text in HEADLINE) + " |",
                      "|---|" + "--:|" * len(HEADLINE)]
            for predicate in PREDICATES:
                cells = []
                for workload, _ in HEADLINE:
                    statistics = [run.speedup(target, (predicate, workload)) for run in counted]
                    if not all(statistics):
                        cells.append("-")
                        continue
                    clean = [run.speedup(target, (predicate, workload), undisturbed=True)
                             for run in counted]
                    old = benchlib.median([entry["numerator"] for entry in statistics])
                    new = benchlib.median([entry["denominator"] for entry in statistics])
                    ratio = benchlib.median([entry["ratio"] for entry in statistics])
                    cells.append(f"{number(old)} → {number(new)} (**{times(ratio)}x**)"
                                 + marks(statistics, clean))
                lines.append(f"| `{predicate}` | " + " | ".join(cells) + " |")
            lines.append("")
    return lines


def target_comparison(runs):
    """x86-64 only: time with the baseline target over time with x86-64-v3, per compiler."""
    lines = []
    for _, compiler, members in groups(runs):
        if members[0].targets != ["x86-64", "x86-64-v3"]:
            continue
        ranges, notable = {}, {}
        for implementation in ("library", "reference"):
            def ratio(run, _, key, undisturbed=False, implementation=implementation):
                return run.ratio(f"{implementation}@x86-64", f"{implementation}@x86-64-v3", key,
                                 undisturbed=undisturbed)
            results = [(summary([ratio(run, None, key) for run in members]), key) for key in members[0].keys]
            results = [(result, key) for result, key in results if result]
            low, high = (extreme((result[0], key) for result, key in results) for extreme in (min, max))
            ranges[implementation] = (f"from {times(low[0])}x ({name(low[1])}) to "
                                      f"{times(high[0])}x ({name(high[1])})")
            if implementation == "library":
                table = headline_table(members, ["x86-64"], ratio, bold=False)
                single = sorted((ratio(run, None, key)["ratio"], name(key), run) for run in members
                                for _, key in results)
                inside = sum(1 for value, _, _ in single if 1.0 <= value <= 1.10)
                for slower in (True, False):
                    listed = [(result, key) for result, key in results
                              if (round(result[0], 2) <= 1.0 - TARGET_NOTABLE / 100.0 if slower
                                  else round(result[0], 2) >= 1.0 + TARGET_NOTABLE / 100.0)]
                    listed.sort(key=lambda item: item[0][0], reverse=not slower)
                    notable[slower] = ", ".join(
                        f"{name(key)} {times(result[0])}x ({times(result[1])}–{times(result[2])})"
                        for result, key in listed) or "none"
        smallest, largest = single[0], single[-1]
        lines += [f"**{compiler}**: time per call of this library built for `x86-64` over its time built "
                  "for `x86-64-v3` (above 1: the `x86-64-v3` build is faster), median (smallest–largest) "
                  f"over the runners. Over all {len(members[0].keys)} workloads the library ranges "
                  f"{ranges['library']}, the 1996 code {ranges['reference']}.", "", *table, "",
                  f"- The library, every workload on every runner ({count(len(single), 'value')}): "
                  f"median {times(benchlib.median([value for value, _, _ in single]))}x, "
                  f"{100.0 * inside / len(single):.0f}% of them between 1.00x and 1.10x, smallest "
                  f"{times(smallest[0])}x ({smallest[1]}, run {smallest[2].run_id}, {smallest[2].cpu}), "
                  f"largest {times(largest[0])}x ({largest[1]}, run {largest[2].run_id}, "
                  f"{largest[2].cpu}).",
                  f"- Workloads on which the library's `x86-64-v3` build is slower by "
                  f"{TARGET_NOTABLE:g}% or more in the median over the runners: {notable[True]}.",
                  f"- Faster by {TARGET_NOTABLE:g}% or more: {notable[False]}.", ""]
    return lines


def self_check(checks):
    """One bullet: what the method reports when a binary is compared with itself."""
    if not checks:
        return []
    deviations, outside, expected = [], 0, 0.0
    for run in checks:
        for side in run.data["sides"]:
            implementation, _, target = side["label"].partition("@")
            if implementation.endswith("-again"):
                continue
            for key in run.keys:
                statistics = run.ratio(side["label"], f"{implementation}-again@{target}", key)
                if statistics is None:
                    continue
                deviations.append((100.0 * abs(statistics["ratio"] - 1.0),
                                   f"{implementation}, {name(key, run.compiler)}, {run.cpu}"))
                outside += not statistics["low"] <= 1.0 <= statistics["high"]
                expected += 1.0 - bench_rounds.interval_coverage(statistics["rounds"])
    jobs = "; ".join(f"{run.compiler} on {run.cpu}" for run in checks)
    rounds = sorted({run.context["rounds"] for run in checks})
    coverage = " and ".join(f"{100.0 * bench_rounds.interval_coverage(number):.1f}% of the cases with "
                            f"{number} rounds" for number in rounds)
    return [f"- Self-check (run {', '.join(sorted({run.run_id for run in checks}))}: {jobs}): every "
            f"binary measured against itself as two sides. Of {len(deviations)} ratios that should be 1, "
            f"the distance from 1 is {distribution(deviations)}. The 95% interval of {outside} of them "
            f"does not contain 1. Such an interval contains the true value in {coverage}, so about "
            f"{expected:.0f} of {len(deviations)} independent ones would miss it; these are not "
            "independent (the workloads of a job share its processes), so the count neither confirms "
            "the intervals nor shows them too narrow."]


def readme_sentence(runs):
    """The one sentence of README.md about x86-64: the baseline-target headline cells of every runner.

    None if no run is on x86-64. A headline cell without enough usable rounds
    ends the program with a message that names it.
    """
    cells, measured, missing = [], [], []
    for machine, compiler, members in groups(runs):
        if machine != "x86-64":
            continue
        measured.append(f"{compiler} on {count(len(members), 'runner')} with "
                        f"{count(len({run.cpu for run in members}), 'processor model')}")
        for predicate in PREDICATES:
            for workload, text in HEADLINE:
                for run in members:
                    statistics = run.speedup("x86-64", (predicate, workload))
                    if statistics is None:
                        missing.append(f"{predicate}/{workload} of {os.path.basename(run.path)}")
                        continue
                    cells.append((statistics["ratio"], predicate, text, faster(statistics)))
    if missing:
        sys.exit("no sentence for README.md: fewer than "
                 f"{bench_rounds.MIN_VALID_ROUNDS} usable rounds for " + ", ".join(missing))
    if not cells:
        return None
    low, high = min(cells), max(cells)
    slower = sorted({f"`{entry[1]}` on {entry[2]}" for entry in cells if not entry[3]})
    verdict = ("was faster than the 1996 code on all four workloads of the chart for every predicate "
               "on every runner" if not slower else
               "was not faster than the 1996 code everywhere (" + ", ".join(slower) + ")")
    return (f"On x86-64, measured on GitHub-hosted runners ({'; '.join(measured)}), the library "
            f"{verdict}, by about {about(low[0])}x (`{low[1]}`, {low[2]}) to about {about(high[0])}x "
            f"(`{high[1]}`, {high[2]}) depending on predicate, workload, compiler and processor "
            "([docs/benchmarking.md](docs/benchmarking.md#x86-64)).")


def section(runs, checks):
    lines = runs_table(runs, checks) + [""]
    for machine in dict.fromkeys(machine for machine, _, _ in groups(runs)):
        members_of = [(compiler, members) for group, compiler, members in groups(runs) if group == machine]
        counted = all(run.metric == "cycles" for _, members in members_of for run in members)
        tables = []
        for compiler, members in members_of:
            if counted:  # every runner counts cycles: the cycle tables below say it all
                continue
            tables += [f"**{machine}, {compiler}** ({count(len(members), 'runner')}: "
                       f"{processors(members)}): time per call of the 1996 code over that of this "
                       "library, as **median** (smallest–largest) over the runners.", "",
                       *headline_table(members, members[0].targets, Run.speedup), ""]
        tables += cycles_tables([run for _, members in members_of for run in members])
        comparison = target_comparison([run for _, members in members_of for run in members])
        lines += [f"#### {machine}", ""]
        if not any(True for _ in every_row(runs, machine)):
            lines += [f"No workload has the {bench_rounds.MIN_VALID_ROUNDS} usable rounds that a ratio "
                      "needs in every one of these runs.", ""]
            continue
        lines += [*tables, *marks_legend(tables + comparison)]
        rows, losses, smallest = not_faster(runs, machine)
        lines.append(f"**{machine}, all workloads** ({count(rows, 'row')}: every workload, compiler and "
                     "target).")
        if losses:
            lines += [f"The library is not faster than the 1996 code on every runner in {len(losses)} "
                      "of them:", "", *(f"- {loss}" for loss in losses)]
        else:
            lines.append("The library is faster than the 1996 code in every row on every runner; "
                         f"the smallest ratio of any run is {times(smallest[0])}x ({smallest[1]}).")
        lines += ["", *reliability(runs, machine), *disturbance(runs, machine),
                  *self_check([run for run in checks if run.machine == machine]), ""]
        lines += comparison
    return "\n".join(lines).rstrip() + "\n"


def print_all(runs):
    """Every workload of every run with its interval: 1996 code / library, then target / target."""
    for machine, compiler, members in groups(runs):
        tables = [(f"`{target}`: 1996 code / library",
                   lambda run, key, target=target, **how: run.speedup(target, key, **how))
                  for target in members[0].targets]
        if members[0].targets == ["x86-64", "x86-64-v3"]:
            tables += [(f"{implementation}: built for `x86-64` / built for `x86-64-v3`",
                        lambda run, key, side=implementation, **how:
                        run.ratio(f"{side}@x86-64", f"{side}@x86-64-v3", key, **how))
                       for implementation in ("library", "reference")]
        for title, ratio in tables:
            print(f"\n**{machine}, {compiler}, {title}**, per run with its 95% interval\n")
            print("| predicate | workload | " + " | ".join(f"{run.run_id} {run.cpu}" for run in members)
                  + " | median (range) |")
            print("|---|---|" + "--:|" * (len(members) + 1))
            for key in members[0].keys:
                statistics = [ratio(run, key) for run in members]
                clean = [ratio(run, key, undisturbed=True) for run in members]
                cells = ["-" if entry is None else
                         f"{times(entry['ratio'])} [{times(entry['low'])}, {times(entry['high'])}]"
                         + marks([entry], [other])
                         for entry, other in zip(statistics, clean)]
                print(f"| {key[0]} | `{key[1]}` | " + " | ".join(cells)
                      + f" | {cell(statistics, mark=marks(statistics, clean))} |")
    print("\n" + " ".join(marks_legend([WIDE + MOVED])))


def hand_written_numbers(document):
    """Percentages, ratios and decimals ("12%", "3.4x", "0.88") of the section outside the markers."""
    match = re.search("^" + re.escape(SECTION) + "$", document, re.MULTILINE)
    if not match:
        return []
    section_text = document[match.end():]
    following = re.search("^## ", section_text, re.MULTILINE)
    if following:
        section_text = section_text[:following.start()]
    start, end = section_text.find(BEGIN), section_text.find(END)
    if start >= 0 and end >= 0:
        section_text = section_text[:start] + section_text[end:]
    found = re.findall(r"\d[\d.,]*\s?%|\d[\d.,]*x\b|\b\d+\.\d+\b", section_text)
    return [token for token in found if token not in NOT_FROM_THE_FILES]


def main():
    arguments = sys.argv[1:]
    benchlib.only_known_arguments(arguments, __doc__, flags=["--check", "--readme", "--all"],
                                  with_value=["--dir"])
    directory = arguments[arguments.index("--dir") + 1] if "--dir" in arguments else None
    runs, checks = load("paired", directory), load("selfcheck", directory)
    if not runs:
        sys.exit("no result files (paired-github-hosted-*.json)")
    if "--all" in arguments:
        print_all(runs)
        return
    if "--readme" in arguments:
        print(readme_sentence(runs) or "no x86-64 result file: no sentence for README.md")
        return
    text = section(runs, checks)
    if directory:
        sys.stdout.write(text)
        sys.stdout.flush()  # the tables first: the sentence may have a cell to complain about
        sentence = readme_sentence(runs)
        sys.stdout.write(f"\n{sentence}\n" if sentence else "")
        return
    sentence = readme_sentence(runs)
    with open(os.path.join(ROOT, TABLE_FILE), encoding="utf-8", newline="") as file:
        document = file.read().replace("\r\n", "\n")
    start, end = document.find(BEGIN), document.find(END)
    if start < 0 or end < 0:
        sys.exit(f"{TABLE_FILE} has no hosted-table markers")
    wanted = document[:start + len(BEGIN)] + "\n" + text + document[end:]
    if "--check" not in arguments:
        with open(os.path.join(ROOT, TABLE_FILE), "w", encoding="utf-8", newline="\n") as file:
            file.write(wanted)
        return
    stale = [TABLE_FILE] if document != wanted else []
    numbers = hand_written_numbers(document)
    if numbers:
        sys.exit(f"{TABLE_FILE}: the section \"{SECTION[3:]}\" names numbers outside its generated part "
                 f"({', '.join(numbers)}). They would not follow the result files: let "
                 "tools/hosted_table.py write them between the markers.")
    with open(os.path.join(ROOT, "README.md"), encoding="utf-8") as file:
        if not sentence or " ".join(sentence.split()) not in " ".join(file.read().split()):
            stale.append("README.md (its x86-64 sentence: see tools/hosted_table.py --readme)")
    if stale:
        sys.exit("out of date: " + ", ".join(stale) + ": run tools/hosted_table.py")


if __name__ == "__main__":
    main()
