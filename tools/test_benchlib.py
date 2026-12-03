#!/usr/bin/env python3
"""Unit tests of the option --use of the benchmark tools (ctest: bench.use_option_unit).

--use says what the timed loop of bench_predicates does with a result (sum or
branch; docs/benchmarking.md, "The sign-returning functions"). The tools take
it and hand it to every process they start. No benchmark runs here: the
"benchmark" is a made-up program that writes down the arguments it was
started with. Standard library only.
"""
import argparse
import json
import os
import stat
import subprocess
import sys
import tempfile
import unittest

import benchlib

TOOLS = os.path.dirname(os.path.abspath(__file__))

# A stand-in for bench_predicates: appends its arguments to a log and writes a
# result of one benchmark whose cycles per call depend on the implementation
# and on --use, so that a comparison has something to compare.
FAKE_BENCH = '''#!{python}
import json, sys
arguments = sys.argv[1:]
with open({log!r}, "a") as log:
    log.write(json.dumps(arguments) + "\\n")
implementation = arguments[arguments.index("--impl") + 1]
use = arguments[arguments.index("--use") + 1] if "--use" in arguments else "sum"
cycles = {{"library": 1000, "library_sign": 1500}}[implementation] * (3 if use == "branch" else 1)
chunks = 8
result = {{
    "context": {{"primary_metric": "cycles", "counters_fallback_reason": "", "cpu": "made up",
                "hardware_model": "made up", "os": "made up", "c_compiler": "made up",
                "cxx_compiler": "made up", "c_flags": "", "strict_fp_flags": ""}},
    "benchmarks": [{{"predicate": "orient2d", "workload": "uniform", "calls": chunks * 100,
                    "chunks": chunks, "chunk_calls": 100, "input_hash": "0123456789abcdef",
                    "chunk_cycles": [cycles * 100] * chunks, "chunk_ns": [cycles * 30] * chunks,
                    "chunk_kept": [True] * chunks}}]}}
with open(arguments[arguments.index("--out") + 1], "w") as out:
    json.dump(result, out)
'''


def options(**values):
    """What a tool's parser returns, as far as selection_arguments() reads it."""
    defaults = {"scale": 1.0, "seed": 0, "suite": "standard", "end_to_end": False, "pred": None,
                "workload": None, "latency": False}
    defaults.update(values)
    return argparse.Namespace(**defaults)


class SelectionArguments(unittest.TestCase):
    def test_the_default_use_adds_no_argument(self):
        """A run that does not ask for a use starts the processes it always started."""
        self.assertNotIn("--use", benchlib.selection_arguments(options(use="sum")))

    def test_a_tool_without_the_option_adds_no_argument(self):
        """bench_rounds.py has no --use: its options have no such attribute."""
        self.assertNotIn("--use", benchlib.selection_arguments(options()))

    def test_branch_is_passed_on(self):
        arguments = benchlib.selection_arguments(options(use="branch", pred="orient2d"))
        self.assertEqual(arguments[arguments.index("--use") + 1], "branch")
        self.assertEqual(arguments[arguments.index("--pred") + 1], "orient2d")

    def test_the_parser_knows_the_uses_and_no_other(self):
        parser = argparse.ArgumentParser()
        benchlib.add_suite_arguments(parser)
        self.assertEqual(parser.parse_args([]).use, "sum")
        for use in benchlib.USES:
            self.assertEqual(parser.parse_args(["--use", use]).use, use)
        with self.assertRaises(SystemExit), open(os.devnull, "w") as null:
            stderr, sys.stderr = sys.stderr, null
            try:
                parser.parse_args(["--use", "product"])
            finally:
                sys.stderr = stderr


@unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
class CompareRevs(unittest.TestCase):
    """compare_revs.py starts both sides with the use it was given."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.log = os.path.join(self.directory.name, "arguments.log")
        self.binary = os.path.join(self.directory.name, "bench_predicates")
        with open(self.binary, "w") as file:
            file.write(FAKE_BENCH.format(python=sys.executable, log=self.log))
        os.chmod(self.binary, os.stat(self.binary).st_mode | stat.S_IXUSR)

    def tearDown(self):
        self.directory.cleanup()

    def compare(self, *extra):
        report = os.path.join(self.directory.name, "report.json")
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", self.binary,
             "--binary-b", self.binary, "--impl-a", "library", "--impl-b", "library_sign",
             "--rounds", "6", "--json", report, *extra],
            capture_output=True, text=True)
        self.assertEqual(process.returncode, 0, process.stderr)
        with open(self.log) as log:
            started = [json.loads(line) for line in log]
        with open(report) as file:
            return process.stdout, started, json.load(file)

    def test_branch_reaches_every_process_of_both_sides(self):
        table, started, report = self.compare("--use", "branch")
        self.assertEqual(len(started), 12)
        for arguments in started:
            self.assertEqual(arguments[arguments.index("--use") + 1], "branch")
        self.assertEqual(sorted({arguments[arguments.index("--impl") + 1] for arguments in started}),
                         ["library", "library_sign"])
        self.assertIn("Timed loop: `--use branch`", table)
        self.assertEqual(report["use"], "branch")
        # The made-up costs: 3000 and 4500 cycles per call.
        self.assertIn("| 3,000 | 4,500 | 1.5000 |", table)

    def test_without_the_option_no_process_is_given_a_use(self):
        table, started, report = self.compare()
        self.assertEqual(len(started), 12)
        for arguments in started:
            self.assertNotIn("--use", arguments)
        self.assertNotIn("Timed loop", table)
        self.assertEqual(report["use"], "sum")
        self.assertIn("| 1,000 | 1,500 | 1.5000 |", table)

    def test_an_unknown_use_is_refused_before_anything_runs(self):
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", self.binary,
             "--binary-b", self.binary, "--use", "product"], capture_output=True, text=True)
        self.assertNotEqual(process.returncode, 0)
        self.assertFalse(os.path.exists(self.log))


if __name__ == "__main__":
    unittest.main()
