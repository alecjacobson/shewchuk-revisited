#!/usr/bin/env python3
"""tools/check_first_batch.py and tools/check_code_behind.py on made-up results
and made-up programs: no benchmark runs and nothing is linked.

    tools/test_check_first_batch.py

Each case that must be refused is one of the defects the two checks exist
for: a first batch that retires more instructions per call than the chunks
behind it (issue #141), and code of the harness that lies among the code it
must not move.
"""

import contextlib
import io
import sys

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
    test_code_behind()
    if FAILURES:
        print(f"{len(FAILURES)} checks failed")
        return 1
    print("check_first_batch.py refuses a first batch that reads more than the chunks behind it "
          "and accepts one that does not; check_code_behind.py refuses new code among the timed "
          "loops and the library")
    return 0


if __name__ == "__main__":
    sys.exit(main())
