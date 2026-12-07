#!/usr/bin/env python3
"""tools/check_first_batch.py, tools/check_chunk_pages.py and
tools/check_code_behind.py on made-up results and made-up programs: no
benchmark runs and nothing is linked.

    tools/test_check_first_batch.py

Each case that must be refused is one of the defects the three checks exist
for: a first batch that retires more instructions per call than the chunks
behind it, timed chunks of the narrowing of float_filter_bench that retire
more instructions than the others (both issue #141), a result that does not
say what its program did with its buffers, and code of the harness that lies
among the code it must not move.
"""

import contextlib
import io
import sys

import check_chunk_pages
import check_code_behind
import check_first_batch

FAILURES = []


def expect(condition, what):
    if not condition:
        FAILURES.append(what)
        print(f"FAILED: {what}")


def result(per_call, chunk_calls=25118, batch=None, counters="macos-proc_pid_rusage",
           stage_counts=None, suite="delaunay", workload="delaunay3d_uniform"):
    """A result of one process with one stream of `orient3d`."""
    calls = chunk_calls * len(per_call)
    benchmark = {"name": f"reference/orient3d/{workload}", "predicate": "orient3d",
                 "workload": workload, "chunk_calls": chunk_calls, "chunks": len(per_call),
                 "chunk_instructions": [round(value * chunk_calls) for value in per_call]}
    if batch is not None:
        benchmark["batch_chunks"] = batch
    return {"context": {"counters": counters, "suite": suite},
            "workloads": [{"predicate": "orient3d", "workload": workload, "calls": calls,
                           "stage_counts": stage_counts or {"A0": 0, "A": calls, "B": 0}}],
            "benchmarks": [benchmark]}


def judged(made_up, tolerance=check_first_batch.TOLERANCE):
    """(failures, judged, text) of judge_result() on a made-up result."""
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        failures, count = check_first_batch.judge_result(made_up, "made up", tolerance)
    return failures, count, out.getvalue()


def test_first_batch():
    flat = [80.0] * 67
    failures, count, text = judged(result(flat))
    expect((failures, count) == (0, 1), "a stream whose chunks all read alike is refused: " + text)

    # What issue 141 measured: 15 of the first 27 chunks read 81.7 to 99.4.
    defect = [80.0 + (1.7 + i if i % 2 == 0 and i < 30 else 0.0) for i in range(27)] + [80.0] * 40
    failures, count, text = judged(result(defect))
    expect((failures, count) == (1, 1) and "FAILED" in text,
           "a first batch with 14 chunks that read 1.7 to 27.7 more is not refused: " + text)

    # More than a tenth of the batch reads more, the median chunk does not.
    few = [85.0] * 4 + [80.0] * 63
    failures, _, text = judged(result(few))
    expect(failures == 1, "a first batch with 4 of 27 chunks that read 5 more is not refused")
    # A tenth of the batch (three of 27) may: an interrupt, a preemption.
    failures, _, text = judged(result([85.0] * 3 + [80.0] * 64))
    expect(failures == 0, "a first batch with 3 of 27 chunks that read more is refused: " + text)
    # Chunks behind the first batch that read more are listed, not judged.
    failures, _, text = judged(result([80.0] * 27 + [90.0] * 5 + [80.0] * 35))
    expect(failures == 0 and "5 of 40 chunks" in text,
           "chunks behind the first batch that read more are judged, or not listed: " + text)
    # A busy machine: chunks read more in the first batch as behind it. Eight
    # of 27 are allowed where five of 40 do behind (a tenth and twice an
    # eighth of 27 is 9.45), and what the harness of the issue read is still
    # refused next to them: 21 of 27.
    busy = [83.0] * 8 + [80.0] * 19 + [83.0] * 5 + [80.0] * 35
    failures, _, text = judged(result(busy))
    expect(failures == 0, "a busy machine is taken for the defect: " + text)
    failures, _, text = judged(result([86.0] * 21 + [80.0] * 6 + [83.0] * 10 + [80.0] * 30))
    expect(failures == 1, "21 of 27 chunks that read more pass because 10 of 40 behind them do")
    # What an interrupt costs is below the tolerance.
    failures, _, text = judged(result([81.4] * 9 + [80.0] * 58))
    expect(failures == 0, "chunks that read 1.4 more are taken for the defect: " + text)
    # Every chunk of the first batch a little more: the median says so.
    failures, _, _ = judged(result([80.4] * 27 + [80.0] * 40), tolerance=0.3)
    expect(failures == 1, "a first batch whose every chunk reads 0.4 more passes a tolerance of 0.3")

    # The size of a batch: what the result says, or what the harness computes.
    expect(check_first_batch.batch_chunks({"suite": "delaunay"}, result(flat)["benchmarks"][0]) == 27,
           "67 chunks of 25,118 calls of orient3d are not taken for batches of 27")
    expect(check_first_batch.batch_chunks({"suite": "delaunay"},
                                          result(flat, batch=5)["benchmarks"][0]) == 5,
           "the batch size that a result records is not used")
    expect(check_first_batch.batch_chunks({"suite": "standard"},
                                          result(flat, workload="uniform")["benchmarks"][0]) == 1,
           "a synthetic workload is not taken to be timed chunk by chunk")
    small = result([80.0] * 64, chunk_calls=2625)
    expect(check_first_batch.batch_chunks({"suite": "delaunay"}, small["benchmarks"][0]) == 32,
           "64 small chunks are not taken for batches of 32")

    # What is not judged: a stream with calls behind the first filter (their
    # instructions differ from chunk to chunk), and one with a single batch.
    calls = 25118 * 67
    failures, count, _ = judged(result(defect, stage_counts={"A0": 0, "A": calls - 1, "B": 1}))
    expect((failures, count) == (0, 0), "a stream with a call behind the first filter is judged")
    failures, count, _ = judged(result([80.0] * 20))
    expect((failures, count) == (0, 0), "a stream of one batch is judged")
    try:
        judged({"context": {}, "benchmarks": []})
        expect(False, "a file that is no result of one process is accepted")
    except check_first_batch.CheckError:
        pass


def kernel_result(more, rotation=0, chunks=8, buffers="written and wired when taken",
                  counters="macos-proc_pid_rusage", system="macOS 26.6.2", not_kept=()):
    """A result of one process of float_filter_bench with one stream of `orient3d`: every
    kernel on `chunks` chunks. `more` is {kernel: {position of the chunk: instructions more}},
    `not_kept` the positions of the chunks of every kernel that the program did not keep."""
    level = {"library": 770000, "double": 580000, "d": 520000, "c": 410000,
             "double_then_library": 600000, "d_then_library": 540000, "c_then_library": 430000,
             "narrow": 344000}
    benchmarks = []
    for position, (kernel, count) in enumerate(level.items()):
        counts = [count + (index * 7) % 60 for index in range(chunks)]
        for index, above in more.get(kernel, {}).items():
            counts[index] += above
        benchmarks.append({"name": f"orient3d/delaunay3d_uniform/{kernel}", "kernel": kernel,
                           "chunk_index": [(position - rotation) % 8 + 8 * index
                                           for index in range(chunks)],
                           "chunk_kept": [0 if index in not_kept else 1
                                          for index in range(chunks)],
                           "chunk_instructions": counts})
    context = {"counters": counters, "os": system}
    if buffers is not None:
        context["buffers"] = buffers
    return {"context": context, "benchmarks": benchmarks}


def test_chunk_pages():
    pages = check_chunk_pages

    def processes(count, more_of=lambda process: {}):
        return [(f"process {process + 1}", kernel_result(more_of(process), rotation=process % 8))
                for process in range(count)]

    # 40 processes, 320 chunks of each kernel, none that reads more.
    ok, text = pages.judge(processes(40))
    expect(ok and "Of the 320 timed chunks of `narrow` that the program kept, 0 retired" in text,
           "chunks that all retire the same instructions are refused: " + text)
    # What the program with std::vectors read: 13 chunks of `narrow` of 640 with 1 to 16
    # pages of 3,317 instructions, next to 7 interrupted chunks of 1,920 of the batch
    # filters. Here in half as many chunks.
    def defect(process):
        more = {}
        if process % 5 == 0:
            more["narrow"] = {process % 8: 3317 * (1 + process % 16)}
        if process % 13 == 0:
            more["double"] = {3: 5050}
        return more
    ok, text = pages.judge(processes(40, defect))
    expect(not ok and "8 retired more" in text and "At most 6 of" in text,
           "8 chunks of the narrowing of 320 with the cost of 1 to 16 pages are not refused: "
           + text)
    expect("process 6: orient3d/delaunay3d_uniform/narrow, chunk 42: 19912 instructions more"
           in text, "the chunks that read more are not listed with what they read: " + text)
    # Interrupts: six chunks of the narrowing pass, also where no chunk of the batch
    # filters has one, and seven do not.
    ok, text = pages.judge(processes(40, lambda process: {"narrow": {2: 5100}} if process < 6
                                     else {}))
    expect(ok, "six interrupted chunks of the narrowing of 320 are taken for the defect: " + text)
    ok, text = pages.judge(processes(40, lambda process: {"narrow": {2: 5100}} if process < 7
                                     else {}))
    expect(not ok, "seven chunks of the narrowing of 320 that read more pass where no chunk of "
                   "the batch filters does")
    # The allowance follows the batch filters: 9 of their 960 chunks allow 9 of the
    # narrowing's 320, three times their share, and not 10.
    def with_control(narrow_chunks):
        return lambda process: {
            **({"narrow": {1: 6700}} if process < narrow_chunks else {}),
            **({"d": {4: 5050}} if 20 <= process < 29 else {})}
    ok, text = pages.judge(processes(40, with_control(9)))
    expect(ok and "At most 9 of" in text, "9 chunks of the narrowing are refused next to 9 of the "
           "batch filters: " + text)
    ok, text = pages.judge(processes(40, with_control(10)))
    expect(not ok, "10 chunks of the narrowing pass next to 9 of the batch filters")
    # A busy machine: a twentieth of the chunks of every kernel is interrupted. 16 of 320
    # chunks of the narrowing pass next to 48 of 960 of the batch filters. What the check
    # cannot tell there: a chunk of the narrowing in every process passes too (40, where
    # 48 may); two in every process do not.
    def busy(process, defect=0):
        more = {kernel: ({1: 4000, 5: 9000} if process % 5 == 0 else {})
                for kernel in ("double", "d", "c")}
        if defect:
            more["narrow"] = {(process + index) % 8: 30000 for index in range(defect)}
        elif process % 5 == 0:
            more["narrow"] = {0: 4000, 6: 4000}
        return more
    ok, text = pages.judge(processes(40, busy))
    expect(ok and "16 retired more" in text and "960 of the batch filters (double, d, c), 48" in text,
           "a busy machine is taken for the defect: " + text)
    ok, text = pages.judge(processes(40, lambda process: busy(process, defect=1)))
    expect(ok and "40 retired more" in text and "At most 48 of" in text,
           "the allowance of a busy machine is not three times the share of the batch filters: "
           + text)
    ok, text = pages.judge(processes(40, lambda process: busy(process, defect=2)))
    expect(not ok and "80 retired more" in text,
           "two chunks of the narrowing per process that read more pass on a busy machine: " + text)
    # More processes: 0.6% of the chunks of the narrowing where that is more than six.
    ok, text = pages.judge(processes(160, lambda process: {"narrow": {2: 5100}} if process < 8
                                     else {}))
    expect(ok and "At most 8 of" in text, "8 of 1,280 chunks of the narrowing are refused: " + text)
    # What an interrupt costs the scalar call or a pipeline, whose instructions depend on
    # the calls, is not counted.
    ok, text = pages.judge(processes(40, lambda process: {"library": {1: 90000},
                                                          "c_then_library": {2: 90000}}))
    expect(ok and "(double, d, c), 0." in text, "the kernels whose instructions depend on their "
           "input are judged: " + text)
    # Too few chunks judge nothing.
    try:
        pages.judge(processes(4))
        expect(False, "32 chunks of the narrowing are judged")
    except pages.CheckError:
        pass
    # A chunk that the program did not keep (it was preempted, or did not run on a
    # performance core) is not judged: what it retires more is the scheduler's.
    preempted = [(f"process {process + 1}",
                  kernel_result({"narrow": {3: 30000}} if process < 20 else {}, rotation=process % 8,
                                not_kept=(3,)))
                 for process in range(40)]
    ok, text = pages.judge(preempted)
    expect(ok and "Of the 280 timed chunks of `narrow` that the program kept, 0 retired" in text,
           "chunks that the program did not keep are judged: " + text)
    expect(pages.kept_too_few(preempted) is None,
           "a program that kept seven of eight chunks is taken to have kept too few")
    # A program that kept no chunk, as at a low priority, judges nothing, whatever it read.
    low = [(f"process {process + 1}",
            kernel_result({"narrow": {1: 9000, 5: 4000}, "d": {2: 9000}}, rotation=process % 8,
                          not_kept=range(8)))
           for process in range(40)]
    reason = pages.kept_too_few(low)
    expect(reason is not None and "kept 0 of the 1280 timed chunks" in reason
           and "taskpolicy -b" in reason,
           f"a program that kept no chunk is judged: {reason}")
    expect(pages.kept_too_few(processes(40)) is None, "a program that kept every chunk is not judged")

    # What a result says of the arrays of a chunk.
    said = lambda **values: pages.statement_complaint(kernel_result({}, **values)["context"], "x")
    expect(said() is None, "a result of macOS that says `written and wired when taken` is refused")
    expect(said(buffers="written when taken", system="Linux 6.8") is None,
           "a result of Linux that says `written when taken` is refused")
    expect(said(buffers=None) is not None and "does not say" in said(buffers=None),
           "a result that says nothing of its buffers is not refused")
    expect(said(buffers="written when taken") is not None
           and "`written and wired when taken` on macOS" in said(buffers="written when taken"),
           "a result of macOS whose program did not wire its buffers is not refused")
    expect(said(buffers="written and wired when taken", system="Linux 6.8") is not None,
           "a result of Linux that says its buffers were wired is not refused")
    # Where the counters cannot show the work of the system.
    expect(pages.why_not_here({"counters": "macos-proc_pid_rusage"}) is None,
           "the counters of macOS are taken not to count the kernel")
    expect("user mode only" in pages.why_not_here({"counters": "linux-perf_event_open"}),
           "the counters of Linux are taken to count the kernel")
    expect("no instruction counter" in pages.why_not_here(
        {"counters": "wall-clock", "counters_fallback_reason": "a virtual machine"}),
        "a program without counters is judged")


def test_code_behind():
    loops = {f"__ZN14shewchuk_bench12_GLOBAL__N_1{len(kind) + 1 + len(pred)}{kind}_{pred}E": 0x2000
             + 256 * index
             for index, (kind, pred) in enumerate(
                 (kind, pred) for kind in ("throughput", "latency", "sign_sum", "sign_branch",
                                           "value_branch")
                 for pred in ("orient2d", "orient3d", "incircle", "insphere"))}
    predicates = {f"_shewchuk_{pred}": 0x8000 + 0x400 * index
                  for index, pred in enumerate(("orient2d", "orient3d", "incircle", "insphere"))}
    behind = {f"__ZN14shewchuk_bench{len(name)}{name}Ev": 0x10000 + 64 * index
              for index, name in enumerate(check_code_behind.BEHIND)}
    sections = {("__TEXT", "__text"): (0x1000, 0xF000), ("__TEXT", "__text_behind"): (0x10000, 0x1000)}
    symbols = {**loops, **predicates, **behind}
    expect(check_code_behind.check(sections, symbols) == [],
           "a program with its new code behind all other code is refused: "
           + "; ".join(check_code_behind.check(sections, symbols)))

    # The defect: the code of buffers.cpp among the other code.
    among = dict(symbols)
    name = next(name for name in among if "take_block" in name)
    among[name] = 0x1800
    wrong = check_code_behind.check(sections, among)
    expect(len(wrong) == 1 and "take_block" in wrong[0],
           "take_block() in front of the timed loops is not refused")
    wrong = check_code_behind.check({("__TEXT", "__text"): (0x1000, 0x10000)}, symbols)
    expect(len(wrong) == 1 and "no section __TEXT,__text_behind" in wrong[0],
           "a program without the section is not refused")
    wrong = check_code_behind.check(
        {("__TEXT", "__text"): (0x1000, 0xF000), ("__TEXT", "__text_behind"): (0x800, 0x400)},
        {**loops, **predicates, **{name: 0x800 + 8 * i for i, name in enumerate(behind)}})
    expect(any("in front of the end of __text" in line for line in wrong),
           "a section __text_behind in front of __text is not refused")
    moved = dict(symbols)
    moved["_shewchuk_orient3d"] = 0x10800
    wrong = check_code_behind.check(sections, moved)
    expect(len(wrong) == 1 and "_shewchuk_orient3d" in wrong[0],
           "a predicate of the library behind the new code is not refused")
    wrong = check_code_behind.check(sections, {**loops, **predicates})
    expect(len(wrong) == len(check_code_behind.BEHIND),
           "a program without the functions it is asked about is not refused")

    # The two readers.
    otool = """Load command 1
      cmd LC_SEGMENT_64
Section
  sectname __text
   segname __TEXT
      addr 0x0000000100001400
      size 0x00000000000d55e4
    offset 5120
Section
  sectname __text_behind
   segname __TEXT
      addr 0x00000001000d69e4
      size 0x0000000000001a2c
"""
    table = check_code_behind.sections(otool)
    expect(table == {("__TEXT", "__text"): (0x100001400, 0xd55e4),
                     ("__TEXT", "__text_behind"): (0x1000d69e4, 0x1a2c)},
           f"the sections of a program are read as {table}")
    nm = ("0000000100057400 T _shewchuk_orient2d\n                 U _memset\n"
          "0000000100012530 t _loop\n00000001000d69e4 S _behind\n0000000100140000 D _data\n")
    expect(check_code_behind.text_symbols(nm) == {"_shewchuk_orient2d": 0x100057400,
                                                  "_loop": 0x100012530, "_behind": 0x1000d69e4},
           "the functions of a program are not read from nm")


def main():
    test_first_batch()
    test_chunk_pages()
    test_code_behind()
    if FAILURES:
        print(f"{len(FAILURES)} checks failed")
        return 1
    print("check_first_batch.py refuses a first batch that reads more than the chunks behind it "
          "and accepts one that does not; check_chunk_pages.py refuses chunks of the narrowing "
          "that read more than the others where the batch filters do not, and a result that "
          "does not say what its program did with its buffers; check_code_behind.py refuses new "
          "code among the timed loops and the library")
    return 0


if __name__ == "__main__":
    sys.exit(main())
