#!/usr/bin/env python3
"""Write the tables of the realistic call streams in docs/benchmarking.md.

    tools/delaunay_table.py            # rewrite the tables
    tools/delaunay_table.py --check    # fail if they are out of date

Five tables and two sentences, each between its own pair of markers, from
committed files in bench/results:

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
                        delaunay3d_uniform), and what the latency loop itself
                        costs (the files' latency_probe)
  delaunay-end-to-end   CPU cycles per inserted point of whole triangulations
                        and the share of the predicates, per compiler, from
                        delaunay-end-to-end-{reference,library,recorded}-
                        <machine>-<compiler>.json
                        (tools/bench_suite.py --suite delaunay --end-to-end
                        --impl reference,library,recorded)
  delaunay-chunks       how many of the timed streams and triangulations have
                        chunks that no run kept, whose cost is interpolated
  delaunay-oracle       how many calls the census compared with the exact
                        oracle (delaunay_streams --oracle-every)

A cell of the two tables of cycles per call carries the mark † if its stream
is one that the committed files timed first behind a new input buffer
(READ_HIGH below; issue 141): its numbers read high.

The check also fails if the timed files do not describe the streams of
delaunay-streams.json, if a checksum of a timed file did not match, if the
census records a call on which the library, the 1996 code and the oracle do
not agree, if a latency file comes from runs that did not verify that the
processor waited for each result (docs/benchmarking.md, "Latency mode"), or
if READ_HIGH names a row that its table does not have. Only the standard
library is used and the output is deterministic.
"""
import json
import os
import sys

import benchlib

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
MAX_CHUNKS = 4096
# The streams that a process of the documented commands times first behind a
# new input buffer (docs/benchmarking.md, "What is not fixed"; issue 141). The
# harness of the committed files does not write to a buffer it takes, and the
# first batch of such a stream is timed with work in it that is not the
# predicate's. Which streams they are follows from the sizes of the buffers in
# the order of a process, the same for every compiler and for both
# implementations, so every cell of these rows reads high and carries MARK.
# The lists go when the files are of a harness that writes a new buffer.
READ_HIGH = {
    "delaunay-replay": [("orient2d", "delaunay2d_uniform"), ("orient2d", "delaunay2d_jittered_grid"),
                        ("orient2d", "delaunay2d_clusters"), ("orient3d", "delaunay3d_uniform"),
                        ("orient3d", "delaunay3d_clusters"), ("insphere", "delaunay3d_clusters")],
    "delaunay-latency": [("orient2d", "delaunay2d_uniform"), ("orient3d", "delaunay3d_uniform"),
                         ("insphere", "delaunay3d_uniform")],
}
MARK = "†"
MARK_LEGEND = (
    f"{MARK} Not what the predicates cost, and not to be quoted as that: the stream was timed "
    "first behind a new input buffer of the harness, both numbers of the cell read high, and "
    "they are not the same from one measurement to the next (issue #141; "
    "[What is not fixed](#what-is-not-fixed)). The ratio is nearly what it would be. What these "
    "rows read without that is in the text under the first table of this section.\n")


def load(name):
    path = os.path.join(ROOT, "bench", "results", name)
    if not os.path.isfile(path):
        return None
    with open(path) as file:
        return json.load(file)


def timed(kind, compiler):
    """({(predicate, workload): benchmark}, {(predicate, workload): manifest entry}, context)
    or None."""
    name = f"delaunay-{kind}-{MACHINE}-{compiler}.json"
    data = load(name)
    if data is None:
        return None
    for benchmark in data["benchmarks"]:
        if not benchmark.get("checksum_ok", True):
            sys.exit(f"{name}: checksum mismatch in {benchmark['name']}")
        if "cycles" not in benchmark:
            sys.exit(f"{name}: no cycles for {benchmark['name']}")
    context = data["context"]
    if kind.startswith("latency"):
        # Every run of a latency file checked that the calls did not overlap.
        probe = context.get("latency_probe")
        if (context.get("mode") != "latency" or probe is None
                or probe.get("runs_verified", 0) < context["runs"] // 2 + 1):
            sys.exit(f"{name}: not measured by runs that verified the latency loop: regenerate")
    return ({(b["predicate"], b["workload"]): b for b in data["benchmarks"]},
            {(w["predicate"], w["workload"]): w for w in data["workloads"]}, context)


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


def cycles_table(heading, streams, compilers, old_kind, new_kind, read_high, digits=1):
    """1996 code → library per predicate and workload, for the workloads of the files.

    Every cell of a row of `read_high` carries MARK, and the legend follows the table.
    """
    lines = [heading, "",
             "| predicate | calls | " + " | ".join(label for _, label, _ in compilers) + " |",
             "|---|---|" + "--:|" * len(compilers)]
    workloads = ["uniform"] + [stream["workload"] for stream in streams["streams"]]
    marked = set()
    for predicate in PREDICATES:
        for workload in workloads:
            if not all((predicate, workload) in data[old_kind][0] for _, _, data in compilers):
                continue
            mark = ""
            if (predicate, workload) in read_high:
                mark = MARK
                marked.add((predicate, workload))
            cells = []
            for _, _, data in compilers:
                old = data[old_kind][0][(predicate, workload)]["cycles"]
                new = data[new_kind][0][(predicate, workload)]["cycles"]
                cells.append(f"{number(old)} → {number(new)} (**{old / new:.{digits}f}x**){mark}")
            name = ("independent random points (`uniform`)" if workload == "uniform"
                    else f"`{workload}`")
            lines.append(f"| `{predicate}` | {name} | " + " | ".join(cells) + " |")
    missing = [f"{predicate}/{workload}" for predicate, workload in read_high
               if (predicate, workload) not in marked]
    if missing:
        sys.exit("READ_HIGH names rows that the table of the files does not have: "
                 + ", ".join(missing))
    return "\n".join(lines) + "\n" + ("\n" + MARK_LEGEND if marked else "")


def latency_loop_sentence(compilers):
    """What the latency loop costs around the `overhead` implementation, per compiler."""
    parts = []
    for _, label, data in compilers:
        cycles = [loop["shuffled"] for kind in ("latency-reference", "latency-library")
                  for loop in data[kind][2]["latency_probe"]["loops"].values()]
        parts.append(f"{min(cycles):.1f} to {max(cycles):.1f} cycles with {label}")
    return ("The loop itself, with a subtraction in place of the predicate (`latency_probe` in "
            "the files, over the four loops and both files): " + ", ".join(parts) + ".\n")


def oracle_sentence(streams):
    """How many calls of the census were compared with the exact oracle."""
    calls = checked = 0
    for predicate, stream, counts in rows_of(streams):
        if counts["sign_mismatches"] or counts["oracle_mismatches"]:
            sys.exit(f"delaunay-streams.json: {predicate}/{stream['workload']}: the library, the "
                     "1996 code and the oracle do not agree on every call")
        calls += counts["calls"]
        checked += counts["oracle_checked"]
    every = streams["context"]["oracle_every"]
    if every == 0:
        return (f"The library and the 1996 code return the same sign on all {calls:,} calls. The "
                "committed census was run without the oracle.\n")
    return (f"The committed census is the output of `--oracle-every {every}`: besides finding the "
            f"same sign from the library and the 1996 code on all {calls:,} calls, it compared "
            f"{checked:,} of them with the exact oracle (every call behind the first filter and "
            f"every {every}th of each predicate) and found no difference.\n")


def chunks_sentence(compilers):
    """How many streams and triangulations have chunks whose cost is interpolated."""
    combined = [benchmark for _, _, data in compilers for kind in data
                for benchmark in data[kind][0].values() if "chunks_never_kept" in benchmark]
    interpolated = [benchmark for benchmark in combined if benchmark["chunks_never_kept"]]
    if not interpolated:
        return (f"In the committed files none of the {len(combined)} timed streams and "
                "triangulations has such a chunk.\n")
    worst = max(interpolated, key=lambda benchmark: benchmark["chunks_never_kept"] / benchmark["chunks"])
    return (f"In the committed files {len(interpolated)} of the {len(combined)} timed streams and "
            f"triangulations have such chunks, at most {worst['chunks_never_kept']} of "
            f"{worst['chunks']}.\n")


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
            "reference", "library", READ_HIGH["delaunay-replay"]),
        "delaunay-latency": cycles_table(
            "CPU cycles per call when each call waits for the result of the one before, "
            "1996 code → this library:", streams, compilers, "latency-reference", "latency-library",
            READ_HIGH["delaunay-latency"], digits=2)
        + "\n" + latency_loop_sentence(compilers),
        "delaunay-end-to-end": end_to_end_table(streams, compilers),
        "delaunay-chunks": chunks_sentence(compilers),
        "delaunay-oracle": oracle_sentence(streams),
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
    benchlib.only_known_arguments(sys.argv[1:], __doc__, flags=["--check"])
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
