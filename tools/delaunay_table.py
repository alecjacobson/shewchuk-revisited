#!/usr/bin/env python3
"""Write the tables of the realistic call streams in docs/benchmarking.md.

    tools/delaunay_table.py            # rewrite the tables
    tools/delaunay_table.py --check    # fail if they are out of date

Seven tables and two sentences, each between its own pair of markers, from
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
  delaunay-long-walks   the orientation tests of the long-walk streams (the
                        triangulator on points in another insertion order:
                        bench/delaunay_orders.cpp) next to those of the short
                        walk on the same point set: calls per point, who
                        decides them, cycles per call, from the same files
  delaunay-comparators  CPU cycles per call of the other exact
                        implementations (docs/comparators.md) on the replayed
                        streams, next to the 1996 code and the library, per
                        compiler, from delaunay-<comparator>-<machine>-
                        <compiler>.json (tools/bench_suite.py --suite delaunay
                        --impl indirect,geogram,cgal,geometric_predicates in a
                        build with the comparators)

The long-walk streams and the comparators' files came after the committed
results. A census without long-walk streams, and timed files without them,
are what a harness before those rows wrote: the tables then have no such row,
the block delaunay-long-walks says that they are not measured, and the tool
prints a note that names them. Likewise the block delaunay-comparators while
no comparator's file exists. What is refused, with the file and the streams
named: a timed file that lacks a stream of the census or has one that the
census lacks (the two are of different harnesses, or one was written for a
selection of workloads), and comparators' files of some compilers or
comparators only.

A cell of the two tables of cycles per call carries the mark † if its stream
is one that the committed files timed first behind a new input buffer
(READ_HIGH below; issue 141): its numbers read high. That holds for the files
of the harness that took its buffers as the allocator gave them; files that
say that their harness wrote and wired them carry no mark.

The check also fails if the timed files do not describe the streams of
delaunay-streams.json, if a checksum of a timed file did not match, if the
census records a call on which the library, the 1996 code and the oracle do
not agree, if a latency file comes from runs that did not verify that the
processor waited for each result (docs/benchmarking.md, "Latency mode"), or
if READ_HIGH names a row that its table does not have. Only the standard
library is used and the output is deterministic.

    tools/delaunay_table.py --results DIR --page FILE [--check]

reads the files of another directory and writes another page (the unit test
of this tool, tools/test_delaunay_table.py, does).
"""
import json
import os
import sys

import benchlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Where the files are read: bench/results, or the directory of --results.
RESULTS = os.path.join(ROOT, "bench", "results")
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
# The long-walk workloads of the harness (LONG_WALKS of
# bench/delaunay_orders.cpp; tools/test_delaunay_table.py compares the two
# lists): what a census and a timed file of the Delaunay suite have since the
# harness has them, and what this tool names when the files are from before.
LONG_WALKS = ["delaunay2d_uniform_random_order", "delaunay2d_uniform_sorted_by_x",
              "delaunay2d_rotated_grid_random_order", "delaunay3d_uniform_random_order"]
# A stream of the census says in which order its points are inserted where
# that is not the biased randomized order ("insertion_order";
# tests/insertion_orders.h). In words:
ORDERS = {None: "biased randomized (rounds along a space-filling curve)",
          "random": "random", "sorted_by_x": "sorted by x"}
# The comparators that are measured on the streams: (file name part, column
# heading), as in tools/comparator_table.py, without the GMP rationals, which
# are measured at a twentieth of the calls and would be other streams.
COMPARATORS = [("indirect", "Indirect_Predicates"), ("geogram", "Geogram PCK"),
               ("cgal", "CGAL EPICK"), ("geometric_predicates", "GeometricPredicates")]
# The compilers the comparators are measured with (tools/comparator_table.py).
COMPARATOR_COMPILERS = ["appleclang-21", "gcc-16"]
WRONG, OTHER_QUESTION = "†", "‡"
# What the tool has to say about the files besides the tables (main() prints
# them): that they have no long-walk stream, no comparator's file.
NOTES = []
MARK = "†"
MARK_LEGEND = (
    f"{MARK} Not what the predicates cost, and not to be quoted as that: the stream was timed "
    "first behind a new input buffer of the harness, both numbers of the cell read high, and "
    "they are not the same from one measurement to the next (issue #141; "
    "[What is not fixed](#what-is-not-fixed)). The ratio is nearly what it would be. What these "
    "rows read without that is in the text under the first table of this section.\n")


def load(name):
    path = os.path.join(RESULTS, name)
    if not os.path.isfile(path):
        return None
    with open(path) as file:
        return json.load(file)


def timed(kind, compiler, comparator=False):
    """({(predicate, workload): benchmark}, {(predicate, workload): manifest entry}, context)
    or None. A comparator's file may record a sum of signs that is not the reference's (its
    cell is then marked); a file of this project's code may not."""
    name = f"delaunay-{kind}-{MACHINE}-{compiler}.json"
    data = load(name)
    if data is None:
        return None
    for benchmark in data["benchmarks"]:
        if not benchmark.get("checksum_ok", True) and not comparator:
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


def point_set(stream):
    """The cell "point set" of a stream: its family, and its insertion order where the
    stream names one (a long walk)."""
    order = stream.get("insertion_order")
    if order is None:
        return f"`{family(stream['workload'])}`"
    return f"`{stream['point_set']}`, inserted in {ORDERS.get(order, order)} order"


def long_walks_of(streams):
    """The streams of the census that name an insertion order."""
    return [stream for stream in streams["streams"] if "insertion_order" in stream]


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
            f"| `{predicate}` | {point_set(stream)} | {calls / stream['points']:.1f} | "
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
            f"| `{predicate}` | {point_set(stream)} | {median} | {widest} | "
            f"{behind:,} | " + " | ".join(shares) +
            f" | {widest_behind if behind else '-'} |")
    return "\n".join(lines) + "\n"


def check_same_streams(streams, manifest, where, end_to_end=False):
    """The timed file measured the streams of delaunay-streams.json: every one of them, and
    no other. (`end_to_end`: a file of whole triangulations, one entry per stream.)"""
    census = {stream["workload"]: stream for stream in streams["streams"]}
    lacking = sorted({stream["workload"] for predicate, stream, _ in rows_of(streams)
                      if ("triangulation" if end_to_end else predicate, stream["workload"])
                      not in manifest}, key=list(census).index)
    if lacking:
        only_long = all("insertion_order" in census[workload] for workload in lacking)
        sys.exit(f"{where} has no {', '.join(lacking)}, which delaunay-streams.json has"
                 + (" (long-walk streams): the file is of a harness before those rows, or of a "
                    "selection of workloads" if only_long else
                    ": the file is of another harness, or of a selection of workloads")
                 + ". Measure it again with the harness that wrote the census "
                 "(docs/benchmarking.md, \"Regenerate\"); nothing was written.")
    unknown = sorted({workload for _, workload in manifest
                      if workload.startswith("delaunay") and workload not in census})
    if unknown:
        sys.exit(f"{where} has {', '.join(unknown)}, which delaunay-streams.json does not have: "
                 "the census is of a harness before those streams. Write it again "
                 "(delaunay_streams --oracle-every 16; docs/benchmarking.md, \"Regenerate\"); "
                 "nothing was written.")
    if end_to_end:
        return
    for predicate, stream, counts in rows_of(streams):
        entry = manifest[(predicate, stream["workload"])]
        missing = counts["calls"] - entry["calls"]
        if entry["points"] != stream["points"] or not 0 <= missing < MAX_CHUNKS:
            sys.exit(f"{where}: {predicate}/{stream['workload']} is another stream than the one "
                     "in delaunay-streams.json: regenerate both")


def reads_high(data, kinds):
    """Whether files of one compiler are of the harness that took its buffers as the
    allocator gave them and said nothing of it (issue 141): the rows of READ_HIGH then read
    high. A harness that writes and wires them says so in its results."""
    return any(benchlib.buffers_of(data[kind][2]) is None for kind in kinds)


def cycles_table(heading, streams, compilers, old_kind, new_kind, read_high, digits=1):
    """1996 code → library per predicate and workload, for the workloads of the files.

    A cell of a row of `read_high` carries MARK where its files are of the harness before
    issue 141 was fixed (reads_high()), and the legend follows the table.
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
            cells = []
            for _, _, data in compilers:
                mark = ""
                if (predicate, workload) in read_high and reads_high(data, (old_kind, new_kind)):
                    mark = MARK
                    marked.add((predicate, workload))
                old = data[old_kind][0][(predicate, workload)]["cycles"]
                new = data[new_kind][0][(predicate, workload)]["cycles"]
                cells.append(f"{number(old)} → {number(new)} (**{old / new:.{digits}f}x**){mark}")
            name = ("independent random points (`uniform`)" if workload == "uniform"
                    else f"`{workload}`")
            lines.append(f"| `{predicate}` | {name} | " + " | ".join(cells) + " |")
    missing = [f"{predicate}/{workload}" for predicate, workload in read_high
               if (predicate, workload) not in marked]
    if missing and any(reads_high(data, (old_kind, new_kind)) for _, _, data in compilers):
        sys.exit("READ_HIGH names rows that the table of the files does not have: "
                 + ", ".join(missing))
    return "\n".join(lines) + "\n" + ("\n" + MARK_LEGEND if marked else "")


def long_walks_table(streams, compilers):
    """The orientation tests of the long-walk streams next to those of the short walk on the
    same point set; a sentence that says so where the files have no long-walk stream."""
    walks = long_walks_of(streams)
    if not walks:
        NOTES.append(
            "the files of bench/results have no long-walk stream ("
            + ", ".join(LONG_WALKS) + "): they are of a harness before those rows. The tables "
            "have no row of them and the block delaunay-long-walks says so; they come with the "
            "next measurement (docs/benchmarking.md, \"Regenerate\")")
        return ("The committed files have no long-walk stream: they were measured before the "
                "harness had "
                + ", ".join(f"`{name}`" for name in LONG_WALKS[:-1]) + f" and `{LONG_WALKS[-1]}`"
                + ". This table, and the rows of those streams in the tables above, are written "
                "when the files are measured again ([Regenerate](#regenerate)).\n")
    lines = ["CPU cycles per orientation test, 1996 code → this library:", "",
             "| stream | points | insertion order | orientation tests per point | decided by "
             "the sign test (A0) | behind the first filter | "
             + " | ".join(label for _, label, _ in compilers) + " |",
             "|---|--:|---|--:|--:|--:|" + "--:|" * len(compilers)]
    shown = []
    for walk in walks:
        # The short walk on the same point set first, once.
        short = [stream for stream in streams["streams"]
                 if "insertion_order" not in stream and stream["dimension"] == walk["dimension"]
                 and stream["point_set"] == walk["point_set"]]
        for stream in short + [walk]:
            if stream["workload"] in shown:
                continue
            shown.append(stream["workload"])
            predicate = "orient2d" if stream["dimension"] == 2 else "orient3d"
            counts = stream["predicates"][predicate]
            calls, stages = counts["calls"], counts["reference_stages"]
            behind = calls - stages["A0"] - stages["A"]
            cells = []
            for _, _, data in compilers:
                old = data["reference"][0][(predicate, stream["workload"])]["cycles"]
                new = data["library"][0][(predicate, stream["workload"])]["cycles"]
                cells.append(f"{number(old)} → {number(new)} (**{old / new:.1f}x**)")
            lines.append(
                f"| `{stream['workload']}` (`{predicate}`) | {stream['points']:,} | "
                f"{ORDERS.get(stream.get('insertion_order'), stream.get('insertion_order'))} | "
                f"{calls / stream['points']:.1f} | {percent(stages['A0'], calls)}% | "
                f"{percent(behind, calls)}% | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def comparators_table(streams, compilers):
    """Cycles per call of the comparators on the replayed streams, per compiler, next to the
    1996 code and the library; a sentence that says so where no comparator was measured."""
    found = {compiler: {kind: timed(kind, compiler, comparator=True) for kind, _ in COMPARATORS}
             for compiler in COMPARATOR_COMPILERS}
    names = [f"delaunay-{kind}-{MACHINE}-{compiler}.json"
             for compiler in COMPARATOR_COMPILERS for kind, _ in COMPARATORS
             if found[compiler][kind] is not None]
    if not names:
        NOTES.append(
            "bench/results has no file of a comparator on the streams (delaunay-<comparator>-"
            f"{MACHINE}-<compiler>.json): the block delaunay-comparators says so; they are "
            "measured with the commands of docs/benchmarking.md, \"Regenerate\"")
        return ("No comparator has been measured on the streams in the committed files: the "
                "table is written when `bench/results/delaunay-<comparator>-"
                f"{MACHINE}-<compiler>.json` exist ([Regenerate](#regenerate)).\n")
    lacking = [f"delaunay-{kind}-{MACHINE}-{compiler}.json"
               for compiler in COMPARATOR_COMPILERS for kind, _ in COMPARATORS
               if found[compiler][kind] is None]
    if lacking:
        sys.exit("the comparators were measured on the streams for some files only; missing: "
                 + ", ".join(lacking) + ". Measure every comparator with both compilers "
                 "(docs/benchmarking.md, \"Regenerate\"); nothing was written.")
    by_compiler = {compiler: (label, data) for compiler, label, data in compilers}
    lines, runs, registers = [], set(), []

    def mark(entry):
        if not entry.get("checksum_checked", True):
            return OTHER_QUESTION
        return "" if entry.get("checksum_ok", True) else WRONG

    for compiler in COMPARATOR_COMPILERS:
        if compiler not in by_compiler:
            sys.exit(f"the comparators were measured with {compiler}, and the files of the 1996 "
                     "code and of the library for that compiler are missing")
        label, data = by_compiler[compiler]
        columns = [("1996", data["reference"]), ("this library", data["library"])]
        for kind, heading in COMPARATORS:
            name = f"delaunay-{kind}-{MACHINE}-{compiler}.json"
            check_same_streams(streams, found[compiler][kind][1], name)
            columns.append((heading, found[compiler][kind]))
            context = found[compiler][kind][2]
            runs.add(context["runs"])
            # The registers of the summing loops that timed the streams
            # (docs/benchmarking.md, "The registers of the summing loop": for two
            # functions of a comparator they decide the row).
            loops = (context.get("loops_read") or {}).get("summing_loops", {})
            pairs = sorted({(", ".join(loop["sum"]), ", ".join(loop["arguments_from"]))
                            for loop_name, loop in loops.items()
                            if loop_name.startswith("throughput_")})
            if not pairs:
                sys.exit(f"{name} does not say which registers the summing loops of its program "
                         "keep their sum and their pointer in (context.loops_read): a "
                         "comparator's row depends on them. Measure it with tools/bench_suite.py "
                         "on macOS for arm64, which reads them")
            for sum_register, pointer in pairs:
                said = f"the sum in `{sum_register}` and the pointer in `{pointer}` ({label})"
                if said not in registers:
                    registers.append(said)
        lines += [f"**{label}**, CPU cycles per call:", "",
                  "| predicate | calls | " + " | ".join(heading for heading, _ in columns) + " |",
                  "|---|---|" + "--:|" * len(columns)]
        for predicate in PREDICATES:
            for workload in ["uniform"] + [stream["workload"] for stream in streams["streams"]]:
                entries = [column[0].get((predicate, workload)) for _, column in columns]
                if entries[0] is None:
                    continue
                best = number(min(entry["cycles"] for entry in entries
                                  if entry is not None and not mark(entry)))
                cells = []
                for entry in entries:
                    if entry is None:
                        cells.append("-")
                        continue
                    text = number(entry["cycles"])
                    if not mark(entry) and text == best:
                        text = f"**{text}**"
                    cells.append(text + mark(entry))
                name = ("independent random points (`uniform`)" if workload == "uniform"
                        else f"`{workload}`")
                lines.append(f"| `{predicate}` | {name} | " + " | ".join(cells) + " |")
        lines.append("")
    lines.append(
        f"{WRONG} the comparator's sum of signs over the stream is not the reference's: it "
        f"returned wrong signs. {OTHER_QUESTION} the comparator answers another question by "
        "design ([comparators.md](comparators.md#sign-conventions-and-contracts)): no sum is "
        "compared. Bold: the fastest of the row among the entries whose signs were checked. "
        f"Medians per chunk over {' or '.join(str(count) for count in sorted(runs))} fresh "
        "processes; the columns of the 1996 code and of this library are the files of the "
        "table of [Cycles per call](#cycles-per-call), from the program without the "
        "comparators. The summing loops of the comparators' programs keep "
        + "; ".join(registers) + " (`loops_read` in the files).")
    return "\n".join(lines) + "\n"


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
    for compiler, label, data in compilers:
        lines += [f"**{label}**, CPU cycles per inserted point:", "",
                  "| triangulation | predicate calls per point | no predicate | 1996 code | "
                  "this library | times faster | share of the predicates: 1996 code | "
                  "this library | cycles per call inside: 1996 code | this library |",
                  "|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|"]
        for kind in ("end-to-end-recorded", "end-to-end-reference", "end-to-end-library"):
            check_same_streams(streams, data[kind][1],
                               f"delaunay-{kind}-{MACHINE}-{compiler}.json", end_to_end=True)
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
    """{marker name: table text}. What there is to say about the files besides is in NOTES."""
    del NOTES[:]
    streams = load("delaunay-streams.json")
    if streams is None:
        sys.exit("bench/results/delaunay-streams.json is missing")
    unknown = [stream["workload"] for stream in long_walks_of(streams)
               if stream["insertion_order"] not in ORDERS]
    if unknown:
        sys.exit("delaunay-streams.json: an insertion order that this tool has no words for ("
                 + ", ".join(unknown) + "): add it to ORDERS")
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
        "delaunay-long-walks": long_walks_table(streams, compilers),
        "delaunay-comparators": comparators_table(streams, compilers),
    }


def with_tables(document, texts, page=TABLE_FILE):
    for name, text in texts.items():
        begin, end = f"<!-- {name}:begin -->", f"<!-- {name}:end -->"
        start, stop = document.find(begin), document.find(end)
        if start < 0 or stop < 0:
            sys.exit(f"{page} has no {name} markers")
        document = document[:start + len(begin)] + "\n" + text + document[stop:]
    return document


def main():
    global RESULTS
    arguments = sys.argv[1:]
    benchlib.only_known_arguments(arguments, __doc__, flags=["--check"],
                                  with_value=["--results", "--page"])
    page = TABLE_FILE
    if "--results" in arguments:
        RESULTS = arguments[arguments.index("--results") + 1]
    if "--page" in arguments:
        page = arguments[arguments.index("--page") + 1]
    path = os.path.join(ROOT, page)
    with open(path, encoding="utf-8", newline="") as file:
        current = file.read().replace("\r\n", "\n")
    wanted = with_tables(current, tables(), page)
    for note in NOTES:
        print(f"note: {note}.")
    if "--check" in arguments:
        if wanted != current:
            sys.exit(f"out of date: {page}: run tools/delaunay_table.py")
        return
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(wanted)


if __name__ == "__main__":
    main()
