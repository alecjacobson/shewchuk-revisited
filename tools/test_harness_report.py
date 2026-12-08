#!/usr/bin/env python3
"""What the harness reports about its own measurement: the run-to-run variation, and the
chunks it discards because they did not run on performance cores.

    tools/test_harness_report.py                       # ctest: bench.suite_noise_unit
    tools/test_harness_report.py --programs BENCH_PREDICATES WORK_DIR
                                                       # ctest: bench.harness_report

Issue 17 asked of the harness that it report the run-to-run variation of the
same binary, in cycles, and that the variation stay under 1% on branching
workloads; and that it discard samples that were not taken on performance
cores. Both existed; these tests hold them.

Without arguments, on made-up numbers: tools/bench_suite.py says how many
benchmarks of a file vary by less than 1% from process to process and names
those that do not, and writes the same into the context of its file.

With --programs, on a built harness:

  1. tools/bench_suite.py, three processes at a small scale: its report has
     the two lines about the noise, and its file the entries (the numbers are
     not judged: a smoke run is short, and a hosted runner has no counter).
  2. the performance-core filter. Where the harness can tell the cores apart
     (macOS on Apple silicon, on a machine of its own: the counters of a
     virtual machine read zero), a process that the system keeps on the
     efficiency cores (`taskpolicy -b`) must discard its chunks: the result
     says that less than half of its cycles ran on performance cores, keeps
     fewer than a quarter of the chunks, and is flagged invalid (exit status
     3), not reported as a number. Elsewhere this part reports itself as
     skipped, with the reason.

Exit status: 0 passed; 1 failed; 77 skipped (with --programs, when only the
second part could not run it is said in the output and the status is 0).
"""
import json
import os
import shutil
import subprocess
import sys
import unittest

import bench_suite

TOOLS = os.path.dirname(os.path.abspath(__file__))


class Noise(unittest.TestCase):
    def test_every_benchmark_below_the_limit(self):
        lines, entries = bench_suite.noise_report(
            [(0.31, "library/orient2d/mix_grid"), (0.05, "library/orient2d/uniform"),
             (0.92, "library/insphere/stage_C")], "cycles")
        self.assertEqual(lines[0], "Noise floor (same binary, run-to-run CV of cycles/call): "
                                   "median 0.31%, max 0.92% (library/insphere/stage_C).")
        self.assertEqual(lines[1], "Run-to-run variation below 1%: 3 of 3 benchmarks.")
        self.assertEqual(entries["noise_at_or_above_limit"], [])
        self.assertEqual(entries["noise_cv_percent_limit"], 1.0)
        self.assertEqual(entries["noise_cv_percent_max_benchmark"], "library/insphere/stage_C")
        self.assertAlmostEqual(entries["noise_cv_percent_median"], 0.31)

    def test_the_benchmarks_at_or_above_it_are_named_the_worst_first(self):
        lines, entries = bench_suite.noise_report(
            [(0.2, "a"), (1.5, "b"), (1.0, "c"), (0.999, "d")], "cycles")
        self.assertEqual(lines[1], "Run-to-run variation below 1%: 2 of 4 benchmarks; not: "
                                   "b (1.50%), c (1.00%).")
        self.assertEqual(entries["noise_at_or_above_limit"], ["b", "c"])
        self.assertAlmostEqual(entries["noise_cv_percent_max"], 1.5)

    def test_another_limit_and_another_metric(self):
        lines, entries = bench_suite.noise_report([(0.2, "a"), (0.6, "b")], "ns", limit=0.5)
        self.assertIn("run-to-run CV of ns/call", lines[0])
        self.assertEqual(lines[1], "Run-to-run variation below 0.5%: 1 of 2 benchmarks; not: "
                                   "b (0.60%).")
        self.assertEqual(entries["noise_at_or_above_limit"], ["b"])


def programs(bench, work):
    failures = []

    def expect(condition, what):
        if not condition:
            failures.append(what)
            print(f"FAILED: {what}")

    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)

    # 1. The report of the suite tool.
    out = os.path.join(work, "suite.json")
    suite = subprocess.run(
        [sys.executable, os.path.join(TOOLS, "bench_suite.py"), "--binary", bench, "--runs", "3",
         "--scale", "0.002", "--allow-invalid", "--impl", "library", "--pred", "orient2d",
         "--workload", "uniform,mix_grid,stage_C", "--out", out],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    expect(suite.returncode == 0, f"tools/bench_suite.py: status {suite.returncode}: "
                                  f"{suite.stderr.strip()[-500:]}")
    if suite.returncode == 0:
        with open(out) as file:
            data = json.load(file)
        context = data["context"]
        if max(benchmark["runs_valid"] for benchmark in data["benchmarks"]) == 0:
            # No process kept a quarter of its chunks: the harness ran on the
            # efficiency cores (a test run at background priority). There is
            # no variation of valid runs to report.
            print("SKIPPED (the report of the suite tool): no run of the smoke measurement was "
                  "valid here, so there is no run-to-run variation to report")
        else:
            expect("Noise floor (same binary, run-to-run CV of" in suite.stdout,
                   "the report has no line about the noise floor")
            said = [line for line in suite.stdout.splitlines()
                    if line.startswith("Run-to-run variation below 1%: ")]
            expect(len(said) == 1 and " benchmarks" in said[0],
                   "the report does not say how many benchmarks vary by less than 1%")
            expect(context.get("noise_cv_percent_limit") == 1.0
                   and isinstance(context.get("noise_at_or_above_limit"), list)
                   and "noise_cv_percent_median" in context
                   and "noise_cv_percent_max" in context,
                   "the file does not have the entries of the noise report")
            print("the suite tool: " + " / ".join(said))

    # 2. The performance-core filter.
    probe = os.path.join(work, "probe.json")
    arguments = [bench, "--impl", "library", "--pred", "orient3d", "--workload", "uniform",
                 "--scale", "0.05"]
    first = subprocess.run(arguments + ["--out", probe], stdout=subprocess.DEVNULL,
                           stderr=subprocess.PIPE, text=True)
    expect(first.returncode in (0, 3), f"bench_predicates: status {first.returncode}: "
                                       f"{first.stderr.strip()[-500:]}")
    reason = None
    if first.returncode in (0, 3):
        with open(probe) as file:
            context = json.load(file)["context"]
        if not context.get("core_type_filter"):
            reason = ("the harness cannot tell performance cores from efficiency cores here "
                      f"(counters: {context.get('counters')}; "
                      f"{context.get('counters_fallback_reason') or 'no core types'})")
        elif shutil.which("taskpolicy") is None:
            reason = "no taskpolicy to keep a process on the efficiency cores"
    if reason is None and first.returncode in (0, 3):
        background = os.path.join(work, "background.json")
        held = subprocess.run(["taskpolicy", "-b"] + arguments + ["--out", background],
                              stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        with open(background) as file:
            benchmark = json.load(file)["benchmarks"][0]
        share, kept, chunks = (benchmark.get("pcore_share"), benchmark["chunks_kept"],
                               benchmark["chunks"])
        print(f"at background priority: {100 * share:.1f}% of the cycles on performance cores, "
              f"{kept} of {chunks} chunks kept, valid: {benchmark['valid']}, exit status "
              f"{held.returncode}")
        if share is not None and share >= 0.5:
            # The system ran it on performance cores after all: nothing to discard.
            print("SKIPPED (this part): the system did not keep the process on the efficiency "
                  "cores")
        else:
            expect(4 * kept < chunks, f"{kept} of {chunks} chunks were kept although "
                                      f"{100 * (1 - share):.1f}% of the cycles did not run on "
                                      "performance cores")
            expect(benchmark["valid"] is False and held.returncode == 3,
                   "a result of chunks that did not run on performance cores is not flagged "
                   f"invalid (valid: {benchmark['valid']}, exit status {held.returncode})")
    elif reason is not None:
        print(f"SKIPPED (the performance-core filter): {reason}")
    if failures:
        print(f"{len(failures)} checks failed")
        return 1
    print("PASS: the suite tool reports the run-to-run variation against 1%"
          + ("" if reason else "; chunks that did not run on performance cores are discarded "
                               "and the result is flagged"))
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--programs":
        sys.exit(programs(*sys.argv[2:]))
    unittest.main()
