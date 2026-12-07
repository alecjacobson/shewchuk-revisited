#!/usr/bin/env python3
"""The chunks of the first batch of a stream retire the instructions per call
of the chunks behind it (issue #141; docs/benchmarking.md, "The pages of the
inputs").

    tools/check_first_batch.py --binary build/bench/bench_predicates
    tools/check_first_batch.py result.json [...]     # results of single processes

A Delaunay stream is timed in batches of up to 32 chunks, up to 64 MB of
inputs that the harness has written and then reads chunk by chunk. On a
stream whose calls the first filter decides, the predicate retires the same
instructions on every call, so every chunk of the stream must read the same
instructions per call, the first batch behind a new buffer included. It did
not in the harness that took its buffers without writing or wiring them:
macOS takes the "referenced" state from pages of a block that a process has
just touched for the first time, the next access to such a page costs about
3,300 instructions of the kernel, and the counters of the harness count them
with the process. Half of the chunks of a first batch then read 2 to 19
instructions per call more.

What is judged, per process and stream. A chunk "reads more" if it retires
more than TOLERANCE instructions per call above the median chunk behind the
first batch. The share of the chunks of the first batch that read more must
be at most a tenth, or a tenth more than twice the share of the chunks
behind the first batch that do: an interrupt or a preemption costs a chunk
instructions too, in the first batch as behind it, and on a busy machine or
at a low priority that is many chunks. And the median chunk of the first
batch must read that median within TOLERANCE.

Where it can run: where the harness counts what the system does on behalf of
the process, which is macOS with `proc_pid_rusage` (a machine of its own, not
a virtual one, where the counters read zero). The counters of Linux
(`perf_event_open`) count the instructions of the process in user mode only:
work of the kernel in a timed chunk would not show, and the check reports
itself as skipped. So it does without a counter.

A harness without the fix fails this check only while the system is taking
the state from pages, which it does when it is short of free memory: on a
machine that is not, such a harness passes. What holds everywhere, in every
run, is bench.buffer_placement (every byte of a block is written when it is
taken; on macOS it is wired).

Exit status: 0 the streams are as they should be, or nothing could be judged
(SKIPPED: ...); 1 a first batch reads more; 2 usage or a failed run.
"""

import argparse
import json
import math
import os
import statistics
import subprocess
import sys
import tempfile

# Instructions per call that a chunk may read above the median chunk behind
# the first batch. One page of inputs whose state was taken costs a chunk of
# 25,000 calls 0.13, and the chunks of a first batch that the defect reached
# read 0.8 to 19 more, half of them 5 or more. A chunk that was interrupted
# or preempted a few times reads 0.2 to 1.5 more (seen at background
# priority at a load average of 10: 8 of 27 chunks between 0.5 and 1.5).
TOLERANCE = 1.5
NUM_COORDS = {"orient2d": 6, "orient3d": 12, "incircle": 8, "insphere": 15}
# bench/bench_predicates.cpp: DELAUNAY_BATCH_CHUNKS and BATCH_DOUBLES. For a
# result that does not say how many chunks its batches had.
DELAUNAY_BATCH_CHUNKS = 32
BATCH_DOUBLES = 1 << 23
COUNTS_THE_KERNEL = "macos-proc_pid_rusage"


class CheckError(Exception):
    pass


def batch_chunks(context, benchmark):
    """How many chunks the harness produced before it timed them."""
    if "batch_chunks" in benchmark:
        return benchmark["batch_chunks"]
    if context.get("suite") != "delaunay" or not benchmark["workload"].startswith("delaunay"):
        return 1
    needed = benchmark["chunk_calls"] * NUM_COORDS[benchmark["predicate"]]
    return min(DELAUNAY_BATCH_CHUNKS, benchmark["chunks"], max(1, BATCH_DOUBLES // max(needed, 1)))


def first_filter_stream(result, benchmark):
    """Whether the first test or the first filter decides every call."""
    for workload in result.get("workloads", []):
        if (workload["predicate"], workload["workload"]) == (benchmark["predicate"],
                                                             benchmark["workload"]):
            counts = workload["stage_counts"]
            return counts.get("A0", 0) + counts.get("A", 0) == workload["calls"]
    return False


def judge(result, benchmark, tolerance=TOLERANCE):
    """Return (ok, text) for one stream of one process, or None if the stream
    has no chunk behind a first batch to compare with."""
    context = result["context"]
    batch = batch_chunks(context, benchmark)
    per_call = [count / benchmark["chunk_calls"] for count in benchmark["chunk_instructions"]]
    first, behind = per_call[:batch], per_call[batch:]
    if batch < 2 or len(behind) < 2:
        return None
    level = statistics.median(behind)
    high = [value for value in first if value > level + tolerance]
    high_behind = [value for value in behind if value > level + tolerance]
    share = max(0.1, 0.1 + 2 * len(high_behind) / len(behind))
    allowed = max(2, math.ceil(share * len(first)))
    median_first = statistics.median(first)
    ok = len(high) <= allowed and abs(median_first - level) <= tolerance
    text = (f"{benchmark['name']}: {len(per_call)} chunks of {benchmark['chunk_calls']} calls, "
            f"batches of {batch}. Behind the first batch the median chunk retires {level:.2f} "
            f"instructions per call ({len(high_behind)} of {len(behind)} chunks more than "
            f"{tolerance} above it). The first batch: median {median_first:.2f}, "
            f"{len(high)} of {len(first)} chunks more than {tolerance} above "
            f"{level:.2f}" + (f" ({min(high):.2f} to {max(high):.2f})" if high else "") +
            f"; at most {allowed} may be")
    return ok, text


def judge_result(result, label, tolerance=TOLERANCE):
    """Judge every first-filter stream of one result. Returns (failures, judged)."""
    context = result["context"]
    if not context.get("counters"):
        raise CheckError(f"{label}: not a result of one process of bench_predicates")
    failures = judged = 0
    for benchmark in result["benchmarks"]:
        if "chunk_instructions" not in benchmark or not first_filter_stream(result, benchmark):
            continue
        verdict = judge(result, benchmark, tolerance)
        if verdict is None:
            continue
        judged += 1
        ok, text = verdict
        print(("  " if ok else "FAILED: ") + f"{label}: {text}")
        failures += not ok
    return failures, judged


def run_json(command):
    process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if process.returncode not in (0, 3):  # 3: measured, a result is flagged invalid
        raise CheckError(f"{' '.join(command)} failed with status {process.returncode}:\n"
                         f"{process.stderr[-2000:]}")
    return process


def why_not_here(binary):
    """Why the harness cannot show the work of the system here, or None."""
    probe = run_json([binary, "--smoke", "--pred", "orient3d", "--workload", "uniform"])
    context = json.loads(probe.stdout)["context"]
    if context["counters"] == COUNTS_THE_KERNEL:
        return None
    if context["counters"] == "wall-clock":
        return ("the harness has no instruction counter here ("
                + (context.get("counters_fallback_reason") or "wall-clock") + ")")
    return (f"the counters of this system ({context['counters']}) count the instructions of the "
            "process in user mode only: work of the kernel in a timed chunk would not show")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*", help="results of single processes of bench_predicates")
    parser.add_argument("--binary", help="run this bench_predicates and judge what it measures")
    parser.add_argument("--processes", type=int, default=2,
                        help="with --binary: fresh processes per implementation (default 2)")
    parser.add_argument("--impl", default="reference,library",
                        help="with --binary: implementations (default reference,library)")
    parser.add_argument("--pred", default="orient3d", help="with --binary (default orient3d)")
    parser.add_argument("--workload", default="delaunay3d_uniform",
                        help="with --binary: streams of the suite delaunay that the first filter "
                             "decides (default delaunay3d_uniform)")
    parser.add_argument("--latency", action="store_true", help="with --binary: latency mode")
    parser.add_argument("--tolerance", type=float, default=TOLERANCE,
                        help=f"instructions per call (default {TOLERANCE})")
    parser.add_argument("--keep", help="with --binary: write the results into this directory")
    options = parser.parse_args()
    if bool(options.files) == bool(options.binary):
        parser.error("give result files or --binary")

    try:
        failures = judged = 0
        if options.files:
            for path in options.files:
                with open(path) as file:
                    result = json.load(file)
                if result["context"].get("counters") != COUNTS_THE_KERNEL:
                    print(f"  {path}: not judged, its counters are {result['context'].get('counters')}")
                    continue
                more, count = judge_result(result, os.path.basename(path), options.tolerance)
                failures += more
                judged += count
        else:
            reason = why_not_here(options.binary)
            if reason:
                print(f"SKIPPED: {reason}")
                return 0
            with tempfile.TemporaryDirectory() as temporary:
                directory = options.keep or temporary
                os.makedirs(directory, exist_ok=True)
                for implementation in options.impl.split(","):
                    for process in range(options.processes):
                        path = os.path.join(directory, f"{implementation}-{process + 1}.json")
                        command = [options.binary, "--suite", "delaunay", "--impl", implementation,
                                   "--pred", options.pred, "--workload", options.workload,
                                   "--out", path]
                        if options.latency:
                            command.append("--latency")
                        run_json(command)
                        with open(path) as file:
                            result = json.load(file)
                        more, count = judge_result(
                            result, f"{implementation}, process {process + 1}", options.tolerance)
                        failures += more
                        judged += count
    except (CheckError, OSError, KeyError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    if judged == 0:
        print("ERROR: no stream was judged: none whose calls the first filter decides and that "
              "has chunks behind a first batch", file=sys.stderr)
        return 2
    if failures:
        print(f"{failures} of {judged} streams read more instructions per call in their first "
              "batch than behind it: the harness timed work that is not the predicate's "
              "(docs/benchmarking.md, \"The pages of the inputs\")")
        return 1
    print(f"{judged} streams: the first batch retires the instructions per call of the chunks "
          "behind it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
