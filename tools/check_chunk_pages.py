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
processes, 6 to 13 of the 640 timed chunks of `narrow` retired 3,200 to
80,000 instructions more than the others and took 1.1 to 3.8 times their
cycles. (The arrays that are written right before a chunk is timed had it by
less: single chunks of the batch filters and of the scalar call with 13 and
24 pages.)

What is judged.

  1. Everywhere: every result says what the program did with the arrays of a
     chunk when it took them ("buffers" in the context), and says what a
     program that writes and wires them says on its system: `written and
     wired when taken` on macOS, `written when taken` elsewhere.
  2. Where the counters count what the system does on behalf of the process
     (macOS with `proc_pid_rusage`, on a machine of its own), and the
     program ran as it is measured, on performance cores: of the chunks that
     the program kept (it keeps a chunk that ran on one performance core
     from start to end), one "reads more" if it retires more than TOLERANCE
     instructions above the median chunk of its kernel, stream and process.
     Over all processes, the chunks of `narrow` that read more may be six
     (of the 640 of 40 processes; 0.6% of them where that is more), or three
     times the share of the chunks of the three batch filters that do: as
     many chunks as those three kernels have together. An interrupt costs a
     chunk instructions too (about 3,600, 5,100 or 9,100 were seen), in
     every kernel alike: one or two of 640 chunks of a kernel on a quiet
     machine. The batch filters are what that is read from.

Where 2 cannot be judged the check says so after it has judged 1, in a line
that starts with SKIPPED: if 1 passed. That is where the counters do not
count the kernel (those of Linux count the instructions of the process in
user mode only; a virtual machine has none), and where the program kept
fewer than half of its chunks: at a low priority (`taskpolicy -b`) it runs
on efficiency cores, keeps no chunk, and an eighth of the chunks of every
kernel are interrupted or preempted, among which a page is not to be seen.
With --binary the check stops behind the first process then.

What 2 can tell. A program without the fix fails it only while the system
is taking the state from pages, and how many pages that is changes from
minute to minute. Of six runs of 40 processes of the program with
std::vectors (8 December 2026), four had 8 to 13 such chunks of `narrow`
next to 2 to 7 of the batch filters and are refused, and two had 5 and 7
next to 4 and 8 and pass (the review that found the defect counted 8 and 13
in two runs). Of two runs of a program with the arrays of this one, written
and not wired, one had 13 next to 8 and is refused, and one had 1 and
passes. What holds in every run is bench.buffer_placement: the arrays are of
the class it checks (PlacedBuffer), every byte of which is written and, on
macOS, wired. And a program that wrote `scratch` before every timed chunk
without wiring anything would pass 2 as well.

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
# interrupt about 3,600, 5,100 or 9,100.
TOLERANCE = 2000
NARROW = "narrow"
CONTROL = ("double", "d", "c")
# The chunks of `narrow` that may read more whatever the control says: with
# the arrays wired, 0 to 2 of 640 did (interrupts), and seven or more of 640
# by chance once in 2,000 runs at that rate.
FLOOR = 6
# The same as a share, for more processes than 40.
FLOOR_SHARE = 0.006
# And the share of them that may, as a multiple of the share of the chunks of
# the control that do: interrupts cost every kernel alike.
TIMES_THE_CONTROL = 3
NUM_KERNELS = 8
# Fewer kept chunks of `narrow` than this judge nothing: the defect reached 1
# to 2 of 100.
MIN_CHUNKS = 64
# The share of the chunks of the judged kernels that the program must have
# kept: on performance cores at the default priority it keeps 99 of 100, and
# at a low priority, on efficiency cores, none.
MIN_KEPT_SHARE = 0.5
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
    """{kernel: [timed chunks, kept chunks, [(name, chunk index, instructions above the
    median)] of the kept chunks]} for the kernels judged, over the streams of one process."""
    found = {}
    for benchmark in result["benchmarks"]:
        kernel = benchmark["kernel"]
        if kernel != NARROW and kernel not in CONTROL:
            continue
        counts = benchmark.get("chunk_instructions")
        if not counts:
            continue
        level = statistics.median(counts)
        entry = found.setdefault(kernel, [0, 0, []])
        entry[0] += len(counts)
        for index, count, kept in zip(benchmark["chunk_index"], counts, benchmark["chunk_kept"]):
            if not kept:
                continue
            entry[1] += 1
            if count - level > tolerance:
                entry[2].append((benchmark["name"], index, count - level))
    return found


def count(results, tolerance=TOLERANCE):
    """(timed chunks of the judged kernels, kept chunks of `narrow`, those that read more
    [(label, name, chunk index, instructions more)], kept chunks of the control, how many of
    them read more) over the processes `results` ([(label, result)])."""
    timed, narrow, narrow_more, control, control_more = 0, 0, [], 0, 0
    for label, result in results:
        for kernel, (chunks, kept, more) in chunks_that_read_more(result, tolerance).items():
            timed += chunks
            if kernel == NARROW:
                narrow += kept
                narrow_more += [(label, *entry) for entry in more]
            else:
                control += kept
                control_more += len(more)
    return timed, narrow, narrow_more, control, control_more


def kept_too_few(results):
    """Why the processes `results` judge nothing: the program did not keep its chunks. None if
    it kept at least MIN_KEPT_SHARE of them."""
    timed, narrow, _, control, _ = count(results)
    if timed and narrow + control >= MIN_KEPT_SHARE * timed:
        return None
    return (f"the program kept {narrow + control} of the {timed} timed chunks of `{NARROW}` and "
            "of the batch filters (a chunk is kept if it ran on one performance core from start "
            "to end): at a low priority, as under `taskpolicy -b`, it runs on efficiency cores "
            "and its chunks are interrupted and preempted too often to tell a page among them")


def judge(results, tolerance=TOLERANCE):
    """(ok, text) for the processes `results` ([(label, result)]), or raises CheckError if
    they have too few kept chunks to judge."""
    _, narrow, narrow_more, control, control_more = count(results, tolerance)
    if narrow < MIN_CHUNKS or control < MIN_CHUNKS:
        raise CheckError(f"{narrow} kept chunks of `{NARROW}` and {control} of the batch filters: "
                         f"too few to judge (at least {MIN_CHUNKS} of each)")
    allowed = max(FLOOR, math.ceil(narrow * FLOOR_SHARE),
                  -(-narrow * TIMES_THE_CONTROL * control_more // control))
    ok = len(narrow_more) <= allowed
    lines = [f"{len(results)} processes. Of the {narrow} timed chunks of `{NARROW}` that the "
             f"program kept, {len(narrow_more)} retired more than {tolerance} instructions above "
             f"the median chunk of their stream and process; of the {control} of the batch "
             f"filters ({', '.join(CONTROL)}), {control_more}. At most {allowed} of `{NARROW}` may"]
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
                    del results[0]  # the smoke run has too few chunks to count
                    for process in range(options.processes):
                        for rotation in range(NUM_KERNELS):
                            path = os.path.join(directory, f"process-{process + 1}-{rotation}.json")
                            run_process([options.binary, "--pred", options.pred, "--workload",
                                         options.workload, "--rotation", str(rotation),
                                         "--out", path])
                            with open(path) as file:
                                results.append((f"process {process + 1}, rotation {rotation}",
                                                json.load(file)))
                            if kept_too_few(results[:1]):
                                break  # nothing will be judged: no need for 39 more
                        if kept_too_few(results[:1]):
                            break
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
        # 2. The instructions of the timed chunks. A failed check must not
        # read as a skipped one (ctest takes a line with SKIPPED: for the
        # verdict of a test).
        skipped = "" if failed else "SKIPPED: "
        judged = [(label, result) for label, result in results
                  if result["context"]["counters"] == COUNTS_THE_KERNEL]
        if not judged:
            reason = why_not_here(results[0][1]["context"])
            print(f"{skipped}the instructions of the timed chunks were not judged: {reason}")
        elif kept_too_few(judged):
            print(f"{skipped}the instructions of the timed chunks were not judged: "
                  f"{kept_too_few(judged)}")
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
