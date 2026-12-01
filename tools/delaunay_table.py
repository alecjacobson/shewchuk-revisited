#!/usr/bin/env python3
"""Write the tables of the realistic call streams in docs/benchmarking.md.

    tools/delaunay_table.py            # rewrite the tables
    tools/delaunay_table.py --check    # fail if they are out of date

Five tables, each between its own pair of markers, from committed files in
bench/results:

  delaunay-decided      who decides the calls of each stream (the stages of
                        the 1996 code, the library's integer stage), from
                        delaunay-streams.json, written by delaunay_streams
  delaunay-widths       the width W of the coordinates, from the same file
  delaunay-replay       CPU cycles per call of the replayed streams, 1996 code
                        and library, per compiler, from
                        delaunay-reference-<machine>-<compiler>.json and
                        delaunay-library-<machine>-<compiler>.json
                        (tools/bench_suite.py --suite delaunay)
  delaunay-latency      the same for the streams the first filter decides, when
                        each call waits for the result of the one before, from
                        delaunay-latency-{reference,library}-<machine>-
                        <compiler>.json (bench_suite.py --suite delaunay
                        --latency --workload uniform,delaunay2d_uniform,
                        delaunay3d_uniform)
  delaunay-end-to-end   CPU cycles per inserted point of whole triangulations
                        and the share of the predicates, per compiler, from
                        delaunay-end-to-end-{reference,library,recorded}-
                        <machine>-<compiler>.json
                        (tools/bench_suite.py --suite delaunay --end-to-end
                        --impl reference,library,recorded)

The check also fails if the timed files do not describe the streams of
delaunay-streams.json, or if a checksum of a timed file did not match.
Only the standard library is used and the output is deterministic.
"""
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MACHINE = "apple-m4"
# The first two are required; a further one is shown if its files exist.
COMPILERS = [("appleclang-21", "Apple clang 21"), ("gcc-16", "GCC 16"), ("llvm-22", "LLVM 22")]
REQUIRED_COMPILERS = 2
PREDICATES = ["orient2d", "incircle", "orient3d", "insphere"]
STAGES = ["A0", "A", "B", "Bx", "C", "D"]
TABLE_FILE = os.path.join("docs", "benchmarking.md")
# The fast tiers of the integer stage by the widest W they hold
# (docs/proofs/integer-stage.md).
TIER_1, TIER_2 = 61, 125
# The replayed stream leaves out the calls that do not fill a chunk
# (DELAUNAY_MAX_CHUNKS in bench/bench_predicates.cpp).
MAX_CHUNKS = 1024


def load(name):
    path = os.path.join(ROOT, "bench", "results", name)
    if not os.path.isfile(path):
        return None
    with open(path) as file:
        return json.load(file)


def timed(kind, compiler):
    """({(predicate, workload): benchmark}, {(predicate, workload): manifest entry}) or None."""
    data = load(f"delaunay-{kind}-{MACHINE}-{compiler}.json")
    if data is None:
        return None
    for benchmark in data["benchmarks"]:
        if not benchmark.get("checksum_ok", True):
            sys.exit(f"delaunay-{kind}-{MACHINE}-{compiler}.json: checksum mismatch in {benchmark['name']}")
        if "cycles" not in benchmark:
            sys.exit(f"delaunay-{kind}-{MACHINE}-{compiler}.json: no cycles for {benchmark['name']}")
    return ({(b["predicate"], b["workload"]): b for b in data["benchmarks"]},
            {(w["predicate"], w["workload"]): w for w in data["workloads"]})


def number(value):
    return f"{value:,.0f}" if value >= 100 else f"{value:.1f}"


def percent(part, whole):
    if part == 0:
        return "0"
    share = 100.0 * part / whole
    return "<0.1" if share < 0.05 else f"{share:.1f}"


def family(workload):
    """delaunay2d_rotated_grid -> rotated_grid."""
    return workload.split("_", 1)[1]


def rows_of(streams):
    """(predicate, stream entry, counts) in table order: by predicate, then by stream."""
    return [(predicate, stream, stream["predicates"][predicate])
            for predicate in PREDICATES for stream in streams["streams"]
            if predicate in stream["predicates"]]


def decided_table(streams):
    lines = ["| predicate | point set | calls per point | exactly zero | "
             + " | ".join(STAGES) + " | library: integer stage |",
             "|---|---|--:|--:|" + "--:|" * len(STAGES) + "--:|"]
    for predicate, stream, counts in rows_of(streams):
        calls = counts["calls"]
        cells = [percent(counts["reference_stages"][stage], calls) for stage in STAGES]
        lines.append(
            f"| `{predicate}` | `{family(stream['workload'])}` | {calls / stream['points']:.1f} | "
            f"{percent(counts['signs']['zero'], calls)} | " + " | ".join(cells) +
            f" | {percent(counts['library_stages']['I'], calls)} |")
    return "\n".join(lines) + "\n"


def width_statistics(histogram):
    """(calls, median W, widest W, calls up to tier 1, calls in tier 2, wider calls)."""
    widths = sorted((int(width), calls) for width, calls in histogram.items())
    total = sum(calls for _, calls in widths)
    if total == 0:
        return 0, None, None, 0, 0, 0
    seen, median = 0, None
    for width, calls in widths:
        seen += calls
        if median is None and 2 * seen >= total:
            median = width
    return (total, median, widths[-1][0],
            sum(calls for width, calls in widths if width <= TIER_1),
            sum(calls for width, calls in widths if TIER_1 < width <= TIER_2),
            sum(calls for width, calls in widths if width > TIER_2))


def widths_table(streams):
    lines = ["| predicate | point set | all calls: median W | widest W | "
             "calls behind the first filter | of them W ≤ 61 | 62 to 125 | wider | their widest W |",
             "|---|---|--:|--:|--:|--:|--:|--:|--:|"]
    for predicate, stream, counts in rows_of(streams):
        _, median, widest, _, _, _ = width_statistics(counts["width"]["all"])
        behind, _, widest_behind, tier_1, tier_2, wider = width_statistics(
            counts["width"]["behind_first_filter"])
        shares = ([f"{percent(part, behind)}%" for part in (tier_1, tier_2, wider)]
                  if behind else ["-"] * 3)
        lines.append(
            f"| `{predicate}` | `{family(stream['workload'])}` | {median} | {widest} | "
            f"{behind:,} | " + " | ".join(shares) +
            f" | {widest_behind if behind else '-'} |")
    return "\n".join(lines) + "\n"


def check_same_streams(streams, manifest, where):
    """The timed file measured the streams of delaunay-streams.json."""
    for predicate, stream, counts in rows_of(streams):
        entry = manifest.get((predicate, stream["workload"]))
        if entry is None:
            sys.exit(f"{where}: no {predicate}/{stream['workload']}")
        missing = counts["calls"] - entry["calls"]
        if entry["points"] != stream["points"] or not 0 <= missing < MAX_CHUNKS:
            sys.exit(f"{where}: {predicate}/{stream['workload']} is another stream than the one "
                     "in delaunay-streams.json: regenerate both")


def cycles_table(heading, streams, compilers, old_kind, new_kind):
    """1996 code → library per predicate and workload, for the workloads of the files."""
    lines = [heading, "",
             "| predicate | calls | " + " | ".join(label for _, label, _ in compilers) + " |",
             "|---|---|" + "--:|" * len(compilers)]
    workloads = ["uniform"] + [stream["workload"] for stream in streams["streams"]]
    for predicate in PREDICATES:
        for workload in workloads:
            if not all((predicate, workload) in data[old_kind][0] for _, _, data in compilers):
                continue
            cells = []
            for _, _, data in compilers:
                old = data[old_kind][0][(predicate, workload)]["cycles"]
                new = data[new_kind][0][(predicate, workload)]["cycles"]
                cells.append(f"{number(old)} → {number(new)} (**{old / new:.1f}x**)")
            name = ("independent random points (`uniform`)" if workload == "uniform"
                    else f"`{workload}`")
            lines.append(f"| `{predicate}` | {name} | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def end_to_end_table(streams, compilers):
    lines = []
    for _, label, data in compilers:
        lines += [f"**{label}**, CPU cycles per inserted point:", "",
                  "| triangulation | predicate calls per point | no predicate | 1996 code | "
                  "this library | times faster | share of the predicates: 1996 code | "
                  "this library | cycles per call inside: 1996 code | this library |",
                  "|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|"]
        for stream in streams["streams"]:
            key = ("triangulation", stream["workload"])
            none = data["end-to-end-recorded"][0][key]["cycles"]
            old = data["end-to-end-reference"][0][key]["cycles"]
            new = data["end-to-end-library"][0][key]["cycles"]
            calls = (sum(counts["calls"] for counts in stream["predicates"].values())
                     / stream["points"])
            lines.append(
                f"| `{stream['workload']}` | {calls:.1f} | {number(none)} | "
                f"{number(old)} | {number(new)} | **{old / new:.2f}x** | "
                f"{100.0 * (old - none) / old:.0f}% | {100.0 * (new - none) / new:.0f}% | "
                f"{number((old - none) / calls)} | {number((new - none) / calls)} |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def tables():
    """{marker name: table text}."""
    streams = load("delaunay-streams.json")
    if streams is None:
        sys.exit("bench/results/delaunay-streams.json is missing")
    kinds = ["reference", "library", "latency-reference", "latency-library",
             "end-to-end-reference", "end-to-end-library", "end-to-end-recorded"]
    compilers = []
    for index, (compiler, label) in enumerate(COMPILERS):
        data = {kind: timed(kind, compiler) for kind in kinds}
        missing = [kind for kind in kinds if data[kind] is None]
        if missing and (index < REQUIRED_COMPILERS or len(missing) < len(kinds)):
            sys.exit(f"missing result files of {label}: " +
                     ", ".join(f"delaunay-{kind}-{MACHINE}-{compiler}.json" for kind in missing))
        if missing:
            continue
        for kind in ("reference", "library"):
            check_same_streams(streams, data[kind][1], f"delaunay-{kind}-{MACHINE}-{compiler}.json")
        compilers.append((compiler, label, data))
    return {
        "delaunay-decided": decided_table(streams),
        "delaunay-widths": widths_table(streams),
        "delaunay-replay": cycles_table(
            "CPU cycles per call, 1996 code → this library:", streams, compilers,
            "reference", "library"),
        "delaunay-latency": cycles_table(
            "CPU cycles per call when each call waits for the result of the one before, "
            "1996 code → this library:", streams, compilers, "latency-reference", "latency-library"),
        "delaunay-end-to-end": end_to_end_table(streams, compilers),
    }


def with_tables(document, texts):
    for name, text in texts.items():
        begin, end = f"<!-- {name}:begin -->", f"<!-- {name}:end -->"
        start, stop = document.find(begin), document.find(end)
        if start < 0 or stop < 0:
            sys.exit(f"{TABLE_FILE} has no {name} markers")
        document = document[:start + len(begin)] + "\n" + text + document[stop:]
    return document


def main():
    path = os.path.join(ROOT, TABLE_FILE)
    with open(path, encoding="utf-8", newline="") as file:
        current = file.read().replace("\r\n", "\n")
    wanted = with_tables(current, tables())
    if "--check" in sys.argv[1:]:
        if wanted != current:
            sys.exit(f"out of date: {TABLE_FILE}: run tools/delaunay_table.py")
        return
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(wanted)


if __name__ == "__main__":
    main()
