#!/usr/bin/env python3
"""A/B comparison of two revisions (or two implementations) of the predicates.

    tools/compare_revs.py REV_A REV_B [--cc CC --cxx CXX] [--target PATTERN ...]

Builds both git revisions in Release with the same compiler, runs the
benchmark of each in fresh processes interleaved A B B A A B ..., and prints,
per workload, the ratio B/A of CPU cycles per call with a bootstrap 95%
confidence interval, as a Markdown table for the pull request, followed by
the verdict of the acceptance rule below.

Other ways to choose what is compared:
    --impl-a NAME --impl-b NAME      two implementations (default: reference)
    --build-dir-a DIR --build-dir-b DIR   two existing build directories
    --binary-a PATH --binary-b PATH       two existing bench_predicates
(the two may stand at paths of different lengths, and the two implementations
may have names of different lengths: the harness puts the stack of its timed
calls at a fixed offset, whatever the path, the arguments and the environment
of the process put on it. A program of a revision before the harness did that
does not say in its results that it places its stack; for such a program at a
path of another length the tool prints a note under its verdict, and one
where the two sides do not say the same of the memory of their timed loops:
a harness of a revision before issue 141 was fixed says nothing of it. It
prints one as well if a side was built with
-DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON: the table then compares two
conditions of the harness's summing loop, not two revisions)
and what is measured:
    --latency                        each call waits for the result of the one
                                     before (default: throughput)
    --suite delaunay [--end-to-end]  the calls of Delaunay triangulations, or
                                     whole triangulations

THE ACCEPTANCE RULE (docs/benchmarking.md)

Per workload, with r the median over rounds of B/A and [lo, hi] its 95%
confidence interval:

    faster         r <= 0.98 and hi < 0.99
    slower         hi >= 1.01 and lo > 1.00
    inconclusive   hi >= 1.01 and lo <= 1.00   (interval too wide: more rounds)
    no difference  otherwise  (small effects are treated as neutral: code
                   layout alone moves branchy code by up to about 1.5%)
    invalid        fewer than 6 rounds, or fewer than half of them, were
                   usable (the scheduler disturbed the others)

A change is FASTER if every workload named with --target is `faster` and no
other workload is `slower` or `inconclusive`, i.e. no other workload has an
upper bound at or above 1.01. Confirm the direction with a second compiler
(run again with another --cc/--cxx) before claiming it.

Exit status: 0 the comparison ran (whatever the verdict), or 1 with
--fail-on-regression if a workload is slower; 2 error.
"""
import argparse
import fnmatch
import io
import json
import os
import random
import subprocess
import sys
import tarfile

import benchlib

# The rule's constants.
FASTER_RATIO = 0.98        # a win needs the ratio at or below this ...
FASTER_UPPER = 0.99        # ... with the interval's upper bound below this
REGRESSION_UPPER = 1.01    # no other workload may have an upper bound at or above this
CONFIDENCE = 0.95
BOOTSTRAP_RESAMPLES = 4000
# A round counts for a workload only if at least this share of the chunks was
# kept (undisturbed, on a performance core) in both A and B.
MIN_COMMON_CHUNKS = 0.25
# No interval, and no verdict, from fewer valid rounds than this.
MIN_VALID_ROUNDS = 6


def parse_arguments():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("rev_a", nargs="?", help="git revision A (the base)")
    parser.add_argument("rev_b", nargs="?", help="git revision B (the change)")
    parser.add_argument("--cc", help="C compiler for both builds")
    parser.add_argument("--cxx", help="C++ compiler for both builds")
    parser.add_argument("--cmake-arg", action="append", default=[],
                        help="extra argument for both CMake configurations (repeatable)")
    parser.add_argument("--work-dir", help="where revisions are exported and built "
                        "(default: build-compare in the repository)")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="parallel build jobs")
    parser.add_argument("--build-dir-a"), parser.add_argument("--build-dir-b")
    parser.add_argument("--binary-a"), parser.add_argument("--binary-b")
    parser.add_argument("--impl-a", default="reference"), parser.add_argument("--impl-b", default="reference")
    parser.add_argument("--rounds", type=int, default=12, help="A/B rounds (default 12)")
    benchlib.add_suite_arguments(parser)
    parser.add_argument("--latency", action="store_true",
                        help="latency mode instead of throughput: each call waits for the result "
                        "of the one before (docs/benchmarking.md, \"Latency mode\")")
    parser.add_argument("--pred", help="comma-separated predicates (default: all)")
    parser.add_argument("--workload", help="comma-separated workloads (default: all)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply every workload's calls")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--target", action="append", default=[], metavar="PATTERN",
                        help="workload the change is meant to speed up, as predicate/workload; "
                        "shell wildcards allowed, e.g. 'orient2d/*' (repeatable)")
    parser.add_argument("--json", help="write every measurement and the verdicts here")
    parser.add_argument("--fail-on-regression", action="store_true")
    return parser.parse_args()


def run(command, **kwargs):
    process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kwargs)
    if process.returncode != 0:
        output = process.stdout.decode(errors="replace") if isinstance(process.stdout, bytes) else process.stdout
        raise benchlib.BenchError(f"command failed: {' '.join(command)}\n{output[-4000:]}")
    return process.stdout


def build_revision(options, repository, revision, side):
    """Export `revision`, build it in Release and return (sha, bench binary)."""
    sha = run(["git", "-C", repository, "rev-parse", "--verify", revision + "^{commit}"]).decode().strip()
    work = os.path.abspath(options.work_dir or os.path.join(repository, "build-compare"))
    source = os.path.join(work, "src-" + sha[:12])
    build = os.path.join(work, f"build-{side}-{sha[:12]}")
    if not os.path.isdir(source):
        # An export, not a worktree: nothing is registered in the repository.
        archive = run(["git", "-C", repository, "archive", "--format=tar", sha])
        os.makedirs(source + ".partial", exist_ok=True)
        with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
            try:
                tar.extractall(source + ".partial", filter="data")
            except TypeError:  # Python older than 3.12
                tar.extractall(source + ".partial")
        os.rename(source + ".partial", source)
    if not os.path.isfile(os.path.join(source, "bench", "CMakeLists.txt")):
        raise benchlib.BenchError(
            f"revision {revision} ({sha[:12]}) has no bench/ directory: it predates the benchmark "
            "harness and cannot be built by this tool")
    configure = ["cmake", "-S", source, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                 "-DSHEWCHUK_BENCH_GIT_REVISION=" + sha]
    if options.cc:
        configure.append("-DCMAKE_C_COMPILER=" + options.cc)
    if options.cxx:
        configure.append("-DCMAKE_CXX_COMPILER=" + options.cxx)
    print(f"building {side}: {revision} ({sha[:12]}) in {build}", file=sys.stderr, flush=True)
    run(configure + options.cmake_arg)
    run(["cmake", "--build", build, "--config", "Release", "--target", "bench_predicates",
         "-j", str(options.jobs)])
    return sha, benchlib.find_binary(build)


def locate_sides(options):
    """Return [(label, binary), (label, binary)] for A and B."""
    explicit = [options.binary_a, options.binary_b, options.build_dir_a, options.build_dir_b]
    if any(explicit):
        if options.rev_a or options.rev_b:
            raise benchlib.BenchError("give revisions or --binary/--build-dir options, not both")
        sides = []
        for binary, build_dir, side in ((options.binary_a, options.build_dir_a, "a"),
                                        (options.binary_b, options.build_dir_b, "b")):
            if bool(binary) == bool(build_dir):
                raise benchlib.BenchError(f"give exactly one of --binary-{side} and --build-dir-{side}")
            path = binary or benchlib.find_binary(build_dir)
            sides.append((path, path))
        return sides
    repository = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if not options.rev_a:
        raise benchlib.BenchError("nothing to compare: give two revisions (see --help)")
    revisions = [options.rev_a, options.rev_b or options.rev_a]
    sides = []
    for revision, side in zip(revisions, "AB"):
        sha, binary = build_revision(options, repository, revision, side)
        sides.append((f"{revision} ({sha[:12]})", binary))
    return sides


def round_ratio(a, b, metric):
    """(B/A, A per call, B per call) over the chunks valid in both runs, or None."""
    if a["input_hash"] != b["input_hash"] or a["chunk_calls"] != b["chunk_calls"]:
        raise benchlib.BenchError(
            f"{a['predicate']}/{a['workload']}: A and B did not measure the same inputs "
            "(the harness or the generators differ between the two builds)")
    key = "chunk_cycles" if metric == "cycles" else "chunk_ns"
    common = [i for i, (ok_a, ok_b) in enumerate(zip(a["chunk_kept"],
                                                     b["chunk_kept"])) if ok_a and ok_b]
    if len(common) < MIN_COMMON_CHUNKS * len(a[key]) or not common:
        return None
    total_a = sum(a[key][i] for i in common)
    total_b = sum(b[key][i] for i in common)
    if total_a == 0 or total_b == 0:
        return None
    calls = len(common) * a["chunk_calls"]
    return total_b / total_a, total_a / calls, total_b / calls


def bootstrap_interval(ratios, generator):
    """Percentile bootstrap interval of the median of `ratios`."""
    count = len(ratios)
    medians = sorted(
        benchlib.median([ratios[generator.randrange(count)] for _ in range(count)])
        for _ in range(BOOTSTRAP_RESAMPLES))
    tail = (1.0 - CONFIDENCE) / 2.0
    return medians[int(tail * BOOTSTRAP_RESAMPLES)], medians[int((1.0 - tail) * BOOTSTRAP_RESAMPLES) - 1]


def places_its_stack(context):
    """Whether the harness of a result put the stack of its timed calls at a fixed offset.

    A harness that does says so in the context of every result ("placement";
    bench/placement.h): "stack_placed": true. One of a revision before that
    says nothing; one whose loops found their stack elsewhere than at the
    offset says false; and one in which nothing placed a stack says null (a
    loop, or the triangulator of --end-to-end, that lost the statement). Only
    true counts.
    """
    placement = context.get("placement")
    return bool(placement) and placement.get("stack_placed") is True


def side_context(contexts):
    """(the context the notes are made from, how many processes did not place their stack)
    for the processes of one side: every process of a comparison counts, not the first. The
    context is that of the first process that did not place its stack, or of the first
    process if all did."""
    unplaced = [context for context in contexts if not places_its_stack(context)]
    return (unplaced[0] if unplaced else contexts[0]), len(unplaced)


# What a timed loop reads and writes besides its stack, as a harness names it
# under "placement" in the context of a result (bench/placement.h).
PLACED_BLOCKS = (("input_placed", "input_at", "The inputs of the timed loops"),
                 ("table_placed", "table_at", "The tables of places of the latency loops"),
                 ("lists_placed", "lists_at", "The lists of the branching loops"))


def misplaced_blocks(contexts):
    """[(what, in how many processes it did not lie where the harness asked for it, where it
    lay in the first of them)] for the processes of one side.

    A harness says where it handed its loops their inputs: "input_placed" is
    true if they started at the offset, false if they did not, and null if
    no timed loop got any (a whole triangulation); the table of a latency
    loop and the lists of a branching loop the same way. Only false counts:
    a harness of a revision before says nothing, and nothing is known of it.
    """
    found = []
    for placed, at, what in PLACED_BLOCKS:
        missed = [context["placement"] for context in contexts
                  if (context.get("placement") or {}).get(placed) is False]
        if missed:
            found.append((what, len(missed), missed[0].get(at)))
    return found


def misplaced_notes(side, contexts):
    """What the tool says under its verdict about a side whose loops were handed something
    that did not lie where the harness meant to put it."""
    return [f"Note: {what} of {side} did not lie where the harness asked for them, in {missed} of "
            f"its {len(contexts)} processes (in the first of those {at} bytes behind a multiple "
            "of the period, by the address the loops were handed: \"placement\" in the context "
            "of a result). Rows depend on where these lie by up to about 1% "
            "(docs/benchmarking.md, \"The harness's own placement\"): a difference between A "
            "and B may be that."
            for what, missed, at in misplaced_blocks(contexts)]


def placement_notes(context_a, context_b, path_lengths, unplaced_processes=None):
    """What the tool says under its verdict about where the two sides had their stack and
    their inputs: nothing if both placed them, and at the same offsets.

    `unplaced_processes`, if given, is {side: (processes that did not place
    their stack, processes)}: a side of which only some did is named with
    the count.

    The path a program is started under stands on the stack of its process,
    with its arguments and its environment, so their lengths decide where
    every frame lies in a 64-byte line and in a page, and rows of the slow
    stages follow by about 1% (docs/benchmarking.md, "The harness's own
    placement"). A harness that places the stack of its timed calls does not
    depend on that: for two such programs the paths may differ.
    """
    notes = []
    unplaced = [side for side, context in (("A", context_a), ("B", context_b))
                if not places_its_stack(context)]

    def named(side):
        missed, processes = (unplaced_processes or {}).get(side, (0, 0))
        return side if missed == processes else f"{side} (in {missed} of its {processes} processes)"

    if unplaced and path_lengths[0] != path_lengths[1]:
        who = " and ".join(named(side) for side in unplaced)
        notes.append(
            f"Note: A and B were started under paths of different lengths ({path_lengths[0]} and "
            f"{path_lengths[1]} characters), and {who} "
            f"{'does' if len(unplaced) == 1 else 'do'} not place the stack of the timed calls (a "
            "harness of a revision before it did, or one whose compiler it could not allow for). "
            "The path of a program stands on its stack, so the stacks of the two sides lie "
            "differently, and that alone has moved rows of the slow stages by about 1% between "
            "two programs with the same code (docs/benchmarking.md, \"The harness's own "
            "placement\"). Before a difference of that size is quoted, put the two programs at "
            "paths of one length and compare again.")
    elif len(unplaced) == 1:
        notes.append(
            f"Note: {named(unplaced[0])} does not place the stack of the timed calls and the other "
            "side does. Rows of the slow stages depend on where that stack lies by about 1%, and for "
            f"{unplaced[0]} that is decided by the path, the arguments and the environment of "
            "the process (docs/benchmarking.md, \"The harness's own placement\").")
    placements = [context.get("placement") for context in (context_a, context_b)]
    if all(placements):
        for key, what in (("stack_offset", "the stack of their timed calls"),
                          ("input_offset", "their inputs")):
            if placements[0][key] != placements[1][key]:
                notes.append(
                    f"Note: A and B put {what} at different offsets ({placements[0][key]} and "
                    f"{placements[1][key]} bytes from a multiple of {placements[0]['period']}): "
                    "a difference between them may be the offset's.")
    return notes


# What a harness that was built for the other condition of its summing loops
# says about its timed loops under "placement" in the context of a result
# (bench/placement.h).
OTHER_CONDITION = "SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER"


def other_condition(contexts):
    """Whether a process of one side was of a harness built with the sum of its summing loops
    next to their pointer (-DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON)."""
    return any(OTHER_CONDITION in str((context.get("placement") or {}).get("timed_loops"))
               for context in contexts)


def condition_notes(contexts_a, contexts_b):
    """What the tool says under its verdict about the condition of the summing loops of its
    two sides: nothing unless a side was built with the sum next to the pointer.

    Such a build is the same revision in the other condition of the harness's
    loop (docs/benchmarking.md, "The registers of the summing loop"): a row
    of a function that saves the loop's registers reads otherwise in it, by
    up to three times, with the same instructions of the function. A table
    with one such side is a comparison of the two conditions, and a verdict
    of "slower" or "faster" in it says nothing about a revision.
    """
    sides = [side for side, contexts in (("A", contexts_a), ("B", contexts_b))
             if other_condition(contexts)]
    if not sides:
        return []
    where = "docs/benchmarking.md, \"The registers of the summing loop\""
    if len(sides) == 2:
        return [f"Note: A and B were both built with {OTHER_CONDITION}: their summing loops keep "
                "the sum next to the pointer, which is the other condition of the harness's "
                f"loop and not the one of the committed tables ({where})."]
    other = "B" if sides[0] == "A" else "A"
    return [f"Note: {sides[0]} was built with {OTHER_CONDITION} (the summing loops of the "
            f"standard suite keep their sum in x19 and their pointer in x20) and {other} was "
            "not. This table compares the two conditions of the harness's summing loop, not "
            "two revisions: a row of a function that saves those registers on every call "
            "reads otherwise by the loop alone, and the verdict above is about the loop "
            f"({where})."]


def buffers_notes(context_a, context_b):
    """What the tool says under its verdict about the memory that the timed loops of the
    two sides read and write: nothing if both say the same of it.

    A harness says in the context of every result what it did with that
    memory when it took it ("buffers" under "placement"; bench/placement.h):
    written whole, and on macOS wired. One of a revision before says
    nothing: it took its buffers as the allocator gave them, and where a
    buffer was new, macOS aged its pages while they were timed (issue 141).
    """
    said = [benchlib.buffers_of(context) for context in (context_a, context_b)]
    if said[0] == said[1]:
        return []

    def named(side, statement):
        if statement is None:
            return (f"{side} says nothing of the memory that its timed loops read and write (a "
                    "harness of a revision before it wrote and wired that memory when it took it)")
        return f"{side} says of that memory `{statement}`"

    return [f"Note: {named('A', said[0])}, and {named('B', said[1])}. With a harness that does "
            "not wire its buffers, chunks behind a new buffer are timed now and then with work "
            "of the system on the pages of their inputs: the first batch of a replayed Delaunay "
            "stream read 13.7 cycles per call as 16 (docs/benchmarking.md, \"The pages of the "
            "inputs\"). A difference between A and B on such a row may be that."]


def classify(ratio, low, high):
    if ratio <= FASTER_RATIO and high < FASTER_UPPER:
        return "faster"
    if high >= REGRESSION_UPPER:
        return "slower" if low > 1.0 else "inconclusive"
    return "no difference"


def main():
    options = parse_arguments()
    if options.rounds < 2:
        sys.exit("--rounds must be at least 2")
    try:
        (label_a, binary_a), (label_b, binary_b) = locate_sides(options)
        arguments = benchlib.selection_arguments(options)
        commands = {"A": (binary_a, ["--impl", options.impl_a, *arguments]),
                    "B": (binary_b, ["--impl", options.impl_b, *arguments])}
        load_before = benchlib.load_average()
        rounds = []  # per round: {"A": json, "B": json}
        for index in range(options.rounds):
            order = "AB" if index % 2 == 0 else "BA"
            print(f"round {index + 1}/{options.rounds} ({order})", file=sys.stderr, flush=True)
            results = {}
            for side in order:
                results[side] = benchlib.run_bench(*commands[side])
            rounds.append(results)
        load_after = benchlib.load_average()

        context_a, context_b = rounds[0]["A"]["context"], rounds[0]["B"]["context"]
        metric, metric_label = benchlib.metric_of(context_a)
        if benchlib.metric_of(context_b)[0] != metric:
            raise benchlib.BenchError("A and B measured different metrics")
        # What the processes say they measured, not what they were asked for.
        mode = context_a.get("mode", "throughput")
        if context_b.get("mode", "throughput") != mode:
            raise benchlib.BenchError("A and B measured in different modes")
        if mode != ("latency" if options.latency else "throughput"):
            raise benchlib.BenchError(
                f"asked for {'latency' if options.latency else 'throughput'} mode, but the "
                f"benchmark processes measured in {mode} mode")

        generator = random.Random(20240229)
        needed = max(MIN_VALID_ROUNDS, options.rounds // 2)
        rows = []
        for position, benchmark in enumerate(rounds[0]["A"]["benchmarks"]):
            name = benchmark["predicate"] + "/" + benchmark["workload"]
            samples = []
            for results in rounds:
                a, b = results["A"]["benchmarks"][position], results["B"]["benchmarks"][position]
                sample = round_ratio(a, b, metric)
                if sample:
                    samples.append(sample)
            row = {"name": name, "predicate": benchmark["predicate"], "workload": benchmark["workload"],
                   "rounds_valid": len(samples),
                   "target": any(fnmatch.fnmatchcase(name, pattern) for pattern in options.target)}
            if len(samples) >= needed:
                ratios = [sample[0] for sample in samples]
                row["a"] = benchlib.median([sample[1] for sample in samples])
                row["b"] = benchlib.median([sample[2] for sample in samples])
                row["ratio"] = benchlib.median(ratios)
                row["low"], row["high"] = bootstrap_interval(ratios, generator)
                row["ratios"] = ratios
                row["verdict"] = classify(row["ratio"], row["low"], row["high"])
            else:
                row["verdict"] = "invalid"
            rows.append(row)
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2

    for pattern in options.target:
        if not any(fnmatch.fnmatchcase(row["name"], pattern) for row in rows):
            print(f"ERROR: --target {pattern} matches no measured workload", file=sys.stderr)
            return 2

    # --- The table
    same_compiler = context_a["cxx_compiler"] == context_b["cxx_compiler"]
    print(f"**A** = {label_a}, implementation `{options.impl_a}`  ")
    print(f"**B** = {label_b}, implementation `{options.impl_b}`  ")
    print(f"Compiler: {context_a['c_compiler']}" + ("" if same_compiler else f" (A) / {context_b['c_compiler']} (B)")
          + f", flags `{(context_a['c_flags'] + ' ' + context_a['strict_fp_flags']).strip()}`  ")
    how = " in latency mode (each call waits for the result of the one before)" if mode == "latency" else ""
    print(f"Metric: {metric_label} per call{how}; {options.rounds} interleaved rounds of fresh "
          f"processes, {int(100 * CONFIDENCE)}% bootstrap interval of the median ratio  ")
    if options.use != "sum":
        print(f"Timed loop: `--use {options.use}` (what the loop does with a result)  ")
    load = "" if load_before is None else f", load average {load_before:.1f} to {load_after:.1f}"
    print(f"Machine: {context_a['cpu']} ({context_a['hardware_model']}), {context_a['os']}{load}")
    print()
    print(f"| predicate | workload | A {metric}/call | B {metric}/call | B/A | 95% CI | rounds | verdict |")
    print("|---|---|--:|--:|--:|:-:|--:|---|")
    for row in rows:
        mark = " (target)" if row["target"] else ""
        if row["verdict"] == "invalid":
            print(f"| {row['predicate']} | `{row['workload']}`{mark} | - | - | - | - | "
                  f"{row['rounds_valid']}/{options.rounds} | invalid |")
            continue
        verdict = row["verdict"] if row["verdict"] == "no difference" else f"**{row['verdict']}**"
        print(f"| {row['predicate']} | `{row['workload']}`{mark} | {benchlib.format_number(row['a'])} | "
              f"{benchlib.format_number(row['b'])} | {row['ratio']:.4f} | [{row['low']:.4f}, {row['high']:.4f}] | "
              f"{row['rounds_valid']}/{options.rounds} | {verdict} |")
    print()

    # --- The verdict
    def names(verdict, targets=None):
        return [row["name"] for row in rows
                if row["verdict"] == verdict and (targets is None or row["target"] == targets)]

    slower, inconclusive, invalid = names("slower"), names("inconclusive"), names("invalid")
    targets = [row for row in rows if row["target"]]
    targets_faster = bool(targets) and all(row["verdict"] == "faster" for row in targets)
    if slower:
        overall = "REGRESSION: slower on " + ", ".join(slower)
    elif invalid or inconclusive:
        overall = ("INCONCLUSIVE: " + ", ".join(invalid + inconclusive) +
                   " could not be decided (busy machine or too few rounds); run again with more --rounds")
    elif targets_faster:
        overall = ("FASTER: every target workload is faster and no other workload has an upper bound "
                   f"at or above {REGRESSION_UPPER}")
    elif targets:
        overall = "NOT FASTER: target not met on " + ", ".join(
            row["name"] for row in targets if row["verdict"] != "faster")
    elif names("faster"):
        overall = "NO REGRESSION; faster on " + ", ".join(names("faster")) + " (no --target was declared)"
    else:
        overall = "NO DIFFERENCE on every workload"
    print(f"Verdict: **{overall}**")
    if metric != "cycles":
        print("\nThis comparison used wall-clock time. It is not evidence for or against a change.")
    path_lengths = [len(binary_a), len(binary_b)]
    # Where the stack and the inputs were, as every process of each side says it.
    placed = {side: side_context([results[side]["context"] for results in rounds])
              for side in "AB"}
    unplaced_processes = {side: (missed, len(rounds)) for side, (_, missed) in placed.items()}
    notes = placement_notes(placed["A"][0], placed["B"][0], path_lengths, unplaced_processes)
    contexts = {side: [results[side]["context"] for results in rounds] for side in "AB"}
    for side in "AB":
        notes += misplaced_notes(side, contexts[side])
    notes += condition_notes(contexts["A"], contexts["B"])
    notes += buffers_notes(context_a, context_b)
    for note in notes:
        print("\n" + note)

    if options.json:
        with open(options.json, "w") as file:
            json.dump({"a": {"label": label_a, "implementation": options.impl_a, "context": context_a},
                       "b": {"label": label_b, "implementation": options.impl_b, "context": context_b},
                       "rounds": options.rounds, "metric": metric, "use": options.use,
                       "mode": mode, "program_path_lengths": path_lengths,
                       "placement": [placed["A"][0].get("placement"),
                                     placed["B"][0].get("placement")],
                       "processes_without_placed_stack": [placed["A"][1], placed["B"][1]],
                       "misplaced": [[{"what": what, "processes": missed, "at": at}
                                      for what, missed, at in misplaced_blocks(contexts[side])]
                                     for side in "AB"],
                       "sum_next_to_pointer": [other_condition(contexts[side]) for side in "AB"],
                       "buffers": [benchlib.buffers_of(context_a),
                                   benchlib.buffers_of(context_b)],
                       "verdict": overall, "rows": rows,
                       "rule": {"faster_ratio": FASTER_RATIO, "faster_upper": FASTER_UPPER,
                                "regression_upper": REGRESSION_UPPER, "confidence": CONFIDENCE},
                       "load_avg_1min": [load_before, load_after]}, file, indent=1)
            file.write("\n")
    return 1 if slower and options.fail_on_regression else 0


if __name__ == "__main__":
    sys.exit(main())
