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
"-" if a runner has too few usable rounds for the benchmark.

Written: everything between the hosted-table markers of docs/benchmarking.md.
Checked as well: README.md contains the sentence this script derives from the
same numbers (printed by --readme). Only the standard library is used and the
output is deterministic.
"""
import glob
import json
import os
import sys

import bench_rounds
import benchlib
import compare_revs

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ROOT, "bench", "results")
TABLE_FILE = os.path.join("docs", "benchmarking.md")
BEGIN, END = "<!-- hosted-table:begin -->", "<!-- hosted-table:end -->"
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


class Run:
    """One result file: one runner, one compiler."""

    def __init__(self, path):
        with open(path) as file:
            self.data = json.load(file)
        if self.data.get("format") != bench_rounds.FORMAT:
            sys.exit(f"{path}: not a file of tools/bench_rounds.py")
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

    def ratio(self, numerator, denominator, key, metric=None):
        """Statistics of numerator / denominator (two side labels) on one benchmark, or None.

        In the run's own metric (cycles if it has a counter) unless one is named.
        """
        metric = metric or self.metric
        for label in (numerator, denominator):
            if (metric, label) not in self._values:
                self._values[metric, label] = bench_rounds.per_call(self.data, metric, label)
        return bench_rounds.ratio_statistics(self._values[metric, numerator][key],
                                             self._values[metric, denominator][key])

    def speedup(self, target, key, metric=None):
        return self.ratio(f"reference@{target}", f"library@{target}", key, metric)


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


def summary(statistics):
    """(median, smallest, largest) of the runners' ratios, or None if a runner has none."""
    if not statistics or any(entry is None for entry in statistics):
        return None
    ratios = [entry["ratio"] for entry in statistics]
    return benchlib.median(ratios), min(ratios), max(ratios)


def cell(statistics, bold=True):
    """**median**x (smallest-largest) over the runners."""
    result = summary(statistics)
    if result is None:
        return "-"
    middle = f"{times(result[0])}x"
    return (f"**{middle}**" if bold else middle) + f" ({times(result[1])}–{times(result[2])})"


def faster(statistics):
    """The acceptance rule of docs/benchmarking.md, for one runner's reference / library."""
    return compare_revs.classify(1.0 / statistics["ratio"], 1.0 / statistics["high"],
                                 1.0 / statistics["low"]) == "faster"


def percent(value):
    return f"{value:.1f}%" if value < 9.95 else f"{value:.0f}%"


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
    return ", ".join(f"{count} on {cpu}"
                     for cpu, count in sorted(counts.items(), key=lambda item: (-item[1], item[0])))


def headline_table(members, targets, ratio, bold=True):
    """Predicates by headline workloads; one line per target if there are several."""
    several = len(targets) > 1
    lines = ["| | " + ("target | " if several else "") + " | ".join(text for _, text in HEADLINE) + " |",
             "|---|" + ("---|" if several else "") + "--:|" * len(HEADLINE)]
    for predicate in PREDICATES:
        for index, target in enumerate(targets):
            cells = [cell([ratio(run, target, (predicate, workload)) for run in members], bold)
                     for workload, _ in HEADLINE]
            lines.append(f"| {f'`{predicate}`' if index == 0 else ''} | "
                         + (f"`{target}` | " if several else "") + " | ".join(cells) + " |")
    return lines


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
    for compiler, target, key, members, statistics in every_row(runs, machine):
        where = name(key, compiler, target)
        interval += [(50.0 * (entry["high"] - entry["low"]) / entry["ratio"], where) for entry in statistics]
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
            for side, implementation in (("numerator", "1996 code"), ("denominator", "library")):
                which = f"{implementation}, {where}"
                (time_same if same else time_all).append((spread([c[side] for _, _, c in entries]), which))
                counted = [e[side] for run, e, _ in entries if run.metric == "cycles"]
                if same and len(counted) > 1:
                    cycles_same.append((spread(counted), which))
    models = len({run.cpu for run in runs if run.machine == machine})
    between = "between runners with the same processor model (largest over smallest, minus one)"
    lines = [f"- Within one run, the 95% interval of a ratio is ± {distribution(interval)}."]
    if clocks:
        lines.append("- On the runners with a cycle counter, the ratio of wall-clock times of the same "
                     f"rounds differs from the ratio of cycles by {distribution(clocks)}.")
    if ratio_same:
        lines.append(f"- A ratio, {between}: {distribution(ratio_same)}.")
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


def number(value):
    return f"{value:,.0f}" if value >= 100 else f"{value:.1f}"


def cycles_tables(runs):
    """Per processor model with a cycle counter: cycles per call, as in the Apple M4 table."""
    lines = []
    for machine, compiler, members in groups(runs):
        target = members[0].targets[0]
        for cpu in sorted({run.cpu for run in members if run.metric == "cycles"}):
            counted = [run for run in members if run.cpu == cpu and run.metric == "cycles"]
            lines += [f"**{machine}, {compiler}, {cpu}** ({len(counted)} "
                      f"runner{'s' if len(counted) > 1 else ''}), CPU cycles per call, 1996 code → this "
                      f"library" + (f", built for `{target}`:" if machine == "x86-64" else ":"), "",
                      "| | " + " | ".join(text for _, text in HEADLINE) + " |",
                      "|---|" + "--:|" * len(HEADLINE)]
            for predicate in PREDICATES:
                cells = []
                for workload, _ in HEADLINE:
                    statistics = [run.speedup(target, (predicate, workload)) for run in counted]
                    if not all(statistics):
                        cells.append("-")
                        continue
                    old = benchlib.median([entry["numerator"] for entry in statistics])
                    new = benchlib.median([entry["denominator"] for entry in statistics])
                    ratio = benchlib.median([entry["ratio"] for entry in statistics])
                    cells.append(f"{number(old)} → {number(new)} (**{times(ratio)}x**)")
                lines.append(f"| `{predicate}` | " + " | ".join(cells) + " |")
            lines.append("")
    return lines


def target_comparison(runs):
    """x86-64 only: time with the baseline target over time with x86-64-v3, per compiler."""
    lines = []
    for _, compiler, members in groups(runs):
        if members[0].targets != ["x86-64", "x86-64-v3"]:
            continue
        ranges = {}
        for implementation in ("library", "reference"):
            def ratio(run, _, key, implementation=implementation):
                return run.ratio(f"{implementation}@x86-64", f"{implementation}@x86-64-v3", key)
            results = [(summary([ratio(run, None, key) for run in members]), key) for key in members[0].keys]
            low, high = (extreme((result[0], key) for result, key in results if result)
                         for extreme in (min, max))
            ranges[implementation] = (f"from {times(low[0])}x ({name(low[1])}) to "
                                      f"{times(high[0])}x ({name(high[1])})")
            if implementation == "library":
                table = headline_table(members, ["x86-64"], ratio, bold=False)
        lines += [f"**{compiler}**: time per call of this library built for `x86-64` over its time built "
                  "for `x86-64-v3` (above 1: the `x86-64-v3` build is faster), median (smallest–largest) "
                  f"over the runners. Over all {len(members[0].keys)} workloads the library ranges "
                  f"{ranges['library']}, the 1996 code {ranges['reference']}.", "", *table, ""]
    return lines


def self_check(checks):
    """One bullet: what the method reports when a binary is compared with itself."""
    if not checks:
        return []
    deviations, outside = [], 0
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
    jobs = "; ".join(f"{run.compiler} on {run.cpu}" for run in checks)
    return [f"- Self-check (run {', '.join(sorted({run.run_id for run in checks}))}: {jobs}): every "
            f"binary measured against itself as two sides. Of {len(deviations)} ratios that should be 1, "
            f"the distance from 1 is {distribution(deviations)}. The 95% interval of {outside} of them "
            f"does not contain 1; of intervals that keep their promise, at most {len(deviations) // 20} "
            "would not."]


def readme_sentence(runs):
    """The one sentence of README.md about x86-64: the baseline-target headline cells of every runner."""
    cells, compilers, models = [], [], set()
    for machine, compiler, members in groups(runs):
        if machine != "x86-64":
            continue
        compilers.append(compiler)
        models |= {run.cpu for run in members}
        for predicate in PREDICATES:
            for workload, text in HEADLINE:
                for run in members:
                    statistics = run.speedup("x86-64", (predicate, workload))
                    cells.append((statistics["ratio"], predicate, text, faster(statistics)))
    low, high = min(cells), max(cells)
    slower = sorted({f"`{entry[1]}` on {entry[2]}" for entry in cells if not entry[3]})
    verdict = ("faster than the 1996 code on all four workloads of the chart for every predicate"
               if not slower else
               "not faster than the 1996 code everywhere (" + ", ".join(slower) + ")")
    return (f"On x86-64, measured on GitHub-hosted runners with {len(models)} processor models "
            f"({' and '.join(compilers)}), the library is {verdict}, by {times(low[0])}x (`{low[1]}`, "
            f"{low[2]}) to {times(high[0])}x (`{high[1]}`, {high[2]}) depending on predicate, "
            "workload, compiler and processor "
            "([docs/benchmarking.md](docs/benchmarking.md#x86-64)).")


def section(runs, checks):
    lines = runs_table(runs, checks) + [""]
    for machine in dict.fromkeys(machine for machine, _, _ in groups(runs)):
        members_of = [(compiler, members) for group, compiler, members in groups(runs) if group == machine]
        counted = all(run.metric == "cycles" for _, members in members_of for run in members)
        lines += [f"#### {machine}", ""]
        for compiler, members in members_of:
            if counted:  # every runner counts cycles: the cycle tables below say it all
                continue
            lines += [f"**{machine}, {compiler}** ({len(members)} runners: {processors(members)}): "
                      "time per call of the 1996 code over that of this library, as **median** "
                      "(smallest–largest) over the runners.", "",
                      *headline_table(members, members[0].targets, Run.speedup), ""]
        lines += cycles_tables([run for _, members in members_of for run in members])
        count, losses, smallest = not_faster(runs, machine)
        lines.append(f"**{machine}, all workloads** ({count} rows: every workload, compiler and target).")
        if losses:
            lines += [f"The library is not faster than the 1996 code on every runner in {len(losses)} "
                      "of them:", "", *(f"- {loss}" for loss in losses)]
        else:
            lines.append("The library is faster than the 1996 code in every row on every runner; "
                         f"the smallest ratio of any run is {times(smallest[0])}x ({smallest[1]}).")
        lines += ["", *reliability(runs, machine),
                  *self_check([run for run in checks if run.machine == machine]), ""]
        lines += target_comparison([run for _, members in members_of for run in members])
    return "\n".join(lines).rstrip() + "\n"


def print_all(runs):
    """Every workload of every run with its interval: 1996 code / library, then target / target."""
    for machine, compiler, members in groups(runs):
        tables = [(f"`{target}`: 1996 code / library",
                   lambda run, key, target=target: run.speedup(target, key))
                  for target in members[0].targets]
        if members[0].targets == ["x86-64", "x86-64-v3"]:
            tables += [(f"{implementation}: built for `x86-64` / built for `x86-64-v3`",
                        lambda run, key, side=implementation:
                        run.ratio(f"{side}@x86-64", f"{side}@x86-64-v3", key))
                       for implementation in ("library", "reference")]
        for title, ratio in tables:
            print(f"\n**{machine}, {compiler}, {title}**, per run with its 95% interval\n")
            print("| predicate | workload | " + " | ".join(f"{run.run_id} {run.cpu}" for run in members)
                  + " | median (range) |")
            print("|---|---|" + "--:|" * (len(members) + 1))
            for key in members[0].keys:
                statistics = [ratio(run, key) for run in members]
                cells = ["-" if entry is None else
                         f"{times(entry['ratio'])} [{times(entry['low'])}, {times(entry['high'])}]"
                         for entry in statistics]
                print(f"| {key[0]} | `{key[1]}` | " + " | ".join(cells) + f" | {cell(statistics)} |")


def main():
    arguments = sys.argv[1:]
    directory = arguments[arguments.index("--dir") + 1] if "--dir" in arguments else None
    runs, checks = load("paired", directory), load("selfcheck", directory)
    if not runs:
        sys.exit("no result files (paired-github-hosted-*.json)")
    if "--all" in arguments:
        print_all(runs)
        return
    if "--readme" in arguments:
        print(readme_sentence(runs))
        return
    text = section(runs, checks)
    if directory:
        sys.stdout.write(text + "\n" + readme_sentence(runs) + "\n")
        return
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
    with open(os.path.join(ROOT, "README.md"), encoding="utf-8") as file:
        if " ".join(readme_sentence(runs).split()) not in " ".join(file.read().split()):
            stale.append("README.md (its x86-64 sentence: see tools/hosted_table.py --readme)")
    if stale:
        sys.exit("out of date: " + ", ".join(stale) + ": run tools/hosted_table.py")


if __name__ == "__main__":
    main()
