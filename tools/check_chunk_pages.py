#!/usr/bin/env python3
"""The timed chunks of float_filter_bench contain no work of the system on the
pages of the chunk's arrays (issue #141; docs/benchmarking.md, "The pages of
the inputs").

    tools/check_chunk_pages.py --binary build/bench/float_filter_bench
    tools/check_chunk_pages.py result.json [...]     # results of single processes

float_filter_bench times eight kernels on chunks of 8,192 calls, each kernel
on every eighth chunk. Four of the kernels have no branch that depends on
their input and retire the same instructions on every chunk of a stream: the
narrowing (`narrow`) and the three batch filters (`double`, `d`, `c`). The
narrowing writes an array that nothing else touches (`scratch` of a chunk),
so that array is touched once in eight chunks, and always inside the timed
region. In the program that took the arrays of a chunk as std::vectors,
macOS took the "referenced" state from pages of that array between two such
chunks, the next write to such a page cost about 3,300 instructions of the
kernel, and the counters of the program count them with the process: in 40
processes, 8 to 13 of the 640 timed chunks of `narrow` retired 3,300 to
53,000 instructions more than the others and took 1.1 to 3.8 times their
cycles. (The arrays that are written right before a chunk is timed had it by
less: 3 of 1,920 chunks of the batch filters and of the scalar call.)

What is judged.

  1. Everywhere: every result says what the program did with the arrays of a
     chunk when it took them ("buffers" in the context), and says what a
     program that writes and wires them says on its system: `written and
     wired when taken` on macOS, `written when taken` elsewhere.
  2. Where the counters count what the system does on behalf of the process
     (macOS with `proc_pid_rusage`, on a machine of its own): a chunk "reads
     more" if it retires more than TOLERANCE instructions above the median
     chunk of its kernel, stream and process. Over all processes, the share
     of the chunks of `narrow` that read more may be 0.4%, or 0.4% more than
     twice the share of the chunks of the three batch filters that do, and at
     least two chunks. An interrupt costs a chunk instructions too (about
     3,600 or 5,100 were seen), in every kernel alike, and on a busy machine
     or at a low priority that is many chunks: the batch filters are what
     that is read from.

Where 2 cannot be judged (the counters of Linux count the instructions of
the process in user mode only; a virtual machine has none) the check says so
in a line that starts with SKIPPED: after it has judged 1.

A program without the fix fails 2 only while the system is taking the state
from pages, which it does when it is short of free memory; at another moment
such a program passes. And a program that wrote `scratch` before every timed
chunk without wiring anything would pass 2 as well: that the arrays are
wired is held by bench.buffer_placement, for the class that all of them are
(PlacedBuffer).

Exit status: 0 as it should be (or 2 could not be judged: SKIPPED: ...);
1 a result does not say what it should of its buffers, or the chunks of
`narrow` read more; 2 usage or a failed run.
"""

import argparse
import json
import math
import os
import statistics
import subprocess
import sys
import tempfile

import benchlib

# Instructions that a chunk may retire above the median chunk of its kernel.
# The kernels judged here retire the same instructions on every chunk within
# about 60; one page whose state was taken costs about 3,300, and an
# interrupt about 3,600 or 5,100.
TOLERANCE = 2000
NARROW = "narrow"
CONTROL = ("double", "d", "c")
# The share of the chunks of `narrow` that may read more, besides twice the
# share of the control: one interrupted chunk in 250.
MARGIN = 0.004
NUM_KERNELS = 8
# Fewer chunks of `narrow` than this judge nothing: the defect reached 1 to 2
# of 100.
MIN_CHUNKS = 64
COUNTS_THE_KERNEL = "macos-proc_pid_rusage"


class CheckError(Exception):
    pass


def statement_complaint(context, label):
    """What is wrong with what a result says of its buffers, or None."""
    said, expected = benchlib.buffers_of(context), benchlib.expected_buffers(context)
    if said == expected:
        return None
    if said is None:
        return (f"{label}: the result does not say what the program did with the arrays of a "
                f"chunk (no \"buffers\" in its context); a program that writes and wires them "
                f"says `{expected}` on {context.get('os')}")
    return (f"{label}: the result says of the arrays of a chunk `{said}`; a program that writes "
            f"and wires them says `{expected}` on {context.get('os')}")


def chunks_that_read_more(result, tolerance=TOLERANCE):
    """{kernel: [chunks, [(name, chunk index, instructions above the median)]]} for the
    kernels judged, over the streams of one process."""
    found = {}
    for benchmark in result["benchmarks"]:
        kernel = benchmark["kernel"]
        if kernel != NARROW and kernel not in CONTROL:
            continue
        counts = benchmark.get("chunk_instructions")
        if not counts:
            continue
        level = statistics.median(counts)
        entry = found.setdefault(kernel, [0, []])
        entry[0] += len(counts)
        for index, count in zip(benchmark["chunk_index"], counts):
            if count - level > tolerance:
                entry[1].append((benchmark["name"], index, count - level))
    return found


def judge(results, tolerance=TOLERANCE):
    """(ok, text) for the processes `results` ([(label, result)]), or raises CheckError if
    they have too few chunks to judge."""
    narrow, narrow_more, control, control_more = 0, [], 0, 0
    for label, result in results:
        for kernel, (chunks, more) in chunks_that_read_more(result, tolerance).items():
            if kernel == NARROW:
                narrow += chunks
                narrow_more += [(label, *entry) for entry in more]
            else:
                control += chunks
                control_more += len(more)
    if narrow < MIN_CHUNKS or control < MIN_CHUNKS:
        raise CheckError(f"{narrow} timed chunks of `{NARROW}` and {control} of the batch filters: "
                         f"too few to judge (at least {MIN_CHUNKS} of each)")
    allowed = max(2, math.ceil(narrow * (MARGIN + 2 * control_more / control)))
    ok = len(narrow_more) <= allowed
    lines = [f"{len(results)} processes. Of the {narrow} timed chunks of `{NARROW}`, "
             f"{len(narrow_more)} retired more than {tolerance} instructions above the median "
             f"chunk of their stream and process; of the {control} of the batch filters "
             f"({', '.join(CONTROL)}), {control_more}. At most {allowed} of `{NARROW}` may"]
    for label, name, index, more in narrow_more[:40]:
        lines.append(f"    {label}: {name}, chunk {index}: {more:.0f} instructions more")
    if len(narrow_more) > 40:
        lines.append(f"    and {len(narrow_more) - 40} more")
    return ok, "\n".join(lines)


def run_process(command):
    process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if process.returncode not in (0, 3):  # 3: measured, a result rests on too few chunks
        raise CheckError(f"{' '.join(command)} failed with status {process.returncode}:\n"
                         f"{process.stderr[-2000:]}")
    return process


def why_not_here(context):
    """Why the program cannot show the work of the system here, or None."""
    if context["counters"] == COUNTS_THE_KERNEL:
        return None
    if context["counters"] == "wall-clock":
        return ("the program has no instruction counter here ("
                + (context.get("counters_fallback_reason") or "wall-clock") + ")")
    return (f"the counters of this system ({context['counters']}) count the instructions of the "
            "process in user mode only: work of the kernel in a timed chunk would not show")


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*",
                        help="results of single processes of float_filter_bench")
    parser.add_argument("--binary", help="run this float_filter_bench and judge what it measures")
    parser.add_argument("--processes", type=int, default=5,
                        help="with --binary: fresh processes per rotation of the kernels, of "
                             f"which there are {NUM_KERNELS} (default 5: 40 processes)")
    parser.add_argument("--pred", default="orient3d,incircle",
                        help="with --binary (default orient3d,incircle)")
    parser.add_argument("--workload", default="delaunay3d_uniform,delaunay2d_uniform",
                        help="with --binary (default delaunay3d_uniform,delaunay2d_uniform)")
    parser.add_argument("--tolerance", type=float, default=TOLERANCE,
                        help=f"instructions (default {TOLERANCE})")
    parser.add_argument("--keep", help="with --binary: write the results into this directory")
    options = parser.parse_args()
    if bool(options.files) == bool(options.binary):
        parser.error("give result files or --binary")

    try:
        results = []
        if options.files:
            for path in options.files:
                with open(path) as file:
                    results.append((os.path.basename(path), json.load(file)))
        else:
            with tempfile.TemporaryDirectory() as temporary:
                directory = options.keep or temporary
                os.makedirs(directory, exist_ok=True)
                # One small process first: what the program says of its
                # buffers, and whether its counters can show the defect.
                probe = os.path.join(directory, "probe.json")
                run_process([options.binary, "--smoke", "--pred", "orient2d", "--workload",
                             "uniform", "--out", probe])
                with open(probe) as file:
                    results.append(("a smoke run", json.load(file)))
                if why_not_here(results[0][1]["context"]) is None:
                    for process in range(options.processes):
                        for rotation in range(NUM_KERNELS):
                            path = os.path.join(directory, f"process-{process + 1}-{rotation}.json")
                            run_process([options.binary, "--pred", options.pred, "--workload",
                                         options.workload, "--rotation", str(rotation),
                                         "--out", path])
                            with open(path) as file:
                                results.append((f"process {process + 1}, rotation {rotation}",
                                                json.load(file)))
                    del results[0]  # the smoke run has too few chunks to count
        failed = False
        # 1. What the results say of the arrays of a chunk.
        complaints = [complaint for complaint in
                      (statement_complaint(result["context"], label) for label, result in results)
                      if complaint]
        if complaints:
            failed = True
            print("FAILED: " + complaints[0]
                  + (f" (and {len(complaints) - 1} more results)" if len(complaints) > 1 else ""))
        else:
            print(f"{len(results)} result{'s' if len(results) != 1 else ''}: the program says of "
                  f"the arrays of a chunk `{benchlib.buffers_of(results[0][1]['context'])}`")
        # 2. The instructions of the timed chunks.
        judged = [(label, result) for label, result in results
                  if result["context"]["counters"] == COUNTS_THE_KERNEL]
        if not judged:
            reason = why_not_here(results[0][1]["context"])
            print(f"SKIPPED: the instructions of the timed chunks were not judged: {reason}")
        else:
            ok, text = judge(judged, options.tolerance)
            print(("" if ok else "FAILED: ") + text)
            if not ok:
                failed = True
                print("The timed chunks of the narrowing contain work that is not the kernel's: "
                      "the system's, on the pages of the array it writes (docs/benchmarking.md, "
                      "\"The pages of the inputs\")")
    except (CheckError, OSError, KeyError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
