#!/usr/bin/env python3
"""Unit tests of the option --use of the benchmark tools (ctest: bench.use_option_unit).

--use says what the timed loop of bench_predicates does with a result (sum or
branch; docs/benchmarking.md, "The sign-returning functions"). The tools take
it and hand it to every process they start. Also here, because it needs the
same made-up program: the note compare_revs.py prints when its two programs
stand at paths of different lengths (docs/benchmarking.md, "Comparing two
revisions"). No benchmark runs here: the "benchmark" is a made-up program
that writes down the arguments it was started with. And, as the third thing
benchlib.py has: the tools that rewrite the generated tables and charts when
they are given no option stop at an option they do not have, and write
nothing then (only_known_arguments()). Standard library only.
"""
import argparse
import json
import os
import shutil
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


class OnlyKnownArguments(unittest.TestCase):
    """A tool that writes when it is given no option stops at one it does not have."""

    def status(self, arguments, **known):
        """The exit status with which only_known_arguments() stops, or None if it returns."""
        with open(os.devnull, "w") as null:
            streams = sys.stdout, sys.stderr
            sys.stdout = sys.stderr = null
            try:
                benchlib.only_known_arguments(arguments, "usage", **known)
            except SystemExit as stop:
                return stop.code
            finally:
                sys.stdout, sys.stderr = streams
        return None

    def test_the_options_of_the_tool_pass(self):
        self.assertIsNone(self.status([], flags=["--check"]))
        self.assertIsNone(self.status(["--check"], flags=["--check"]))
        self.assertIsNone(self.status(["--all", "--dir", "runs"], flags=["--all"], with_value=["--dir"]))

    def test_an_unknown_or_misspelled_option_stops_with_status_2(self):
        self.assertEqual(self.status(["--chekc"], flags=["--check"]), 2)
        self.assertEqual(self.status(["--check", "extra"], flags=["--check"]), 2)
        self.assertEqual(self.status(["--readme"], flags=["--check"]), 2)

    def test_an_option_without_its_value_stops_with_status_2(self):
        self.assertEqual(self.status(["--dir"], with_value=["--dir"]), 2)

    def test_the_value_of_an_option_is_not_read_as_an_option(self):
        self.assertIsNone(self.status(["--dir", "--check"], with_value=["--dir"]))

    def test_help_prints_the_usage_and_stops_with_status_0(self):
        for spelling in ("-h", "--help"):
            self.assertEqual(self.status([spelling], flags=["--check"]), 0)
            self.assertEqual(self.status(["--check", spelling], flags=["--check"]), 0)

    def test_no_generator_takes_an_unknown_option_for_none(self):
        """Each of the six stops and writes none of its files; with --help it prints its usage."""
        root = os.path.dirname(TOOLS)
        written = [os.path.join(root, "docs", name)
                   for name in ("benchmarking.md", "comparators.md", "float-filter.md")]
        images = os.path.join(root, "docs", "img")
        written += [os.path.join(images, name) for name in sorted(os.listdir(images))]
        before = [os.stat(path).st_mtime_ns for path in written]
        for tool in ("readme_chart.py", "comparator_table.py", "hosted_table.py",
                     "delaunay_table.py", "float_filter_table.py", "sign_table.py"):
            for arguments, status in ((["--no-such-option"], 2), (["--help"], 0)):
                process = subprocess.run([sys.executable, os.path.join(TOOLS, tool), *arguments],
                                         capture_output=True, encoding="utf-8", errors="replace")
                self.assertEqual(process.returncode, status, f"{tool} {arguments}: {process.stderr}")
                if status == 0:
                    self.assertIn(tool, process.stdout)
        self.assertEqual([os.stat(path).st_mtime_ns for path in written], before,
                         "a tool wrote a file although it was given an option it does not have")


@unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
class CompareRevs(unittest.TestCase):
    """compare_revs.py starts both sides with the use it was given, and names unequal paths."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.log = os.path.join(self.directory.name, "arguments.log")
        self.binary = os.path.join(self.directory.name, "bench_predicates")
        with open(self.binary, "w") as file:
            file.write(FAKE_BENCH.format(python=sys.executable, log=self.log))
        os.chmod(self.binary, os.stat(self.binary).st_mode | stat.S_IXUSR)

    def tearDown(self):
        self.directory.cleanup()

    def compare(self, *extra, binary_b=None):
        report = os.path.join(self.directory.name, "report.json")
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", self.binary,
             "--binary-b", binary_b or self.binary, "--impl-a", "library", "--impl-b",
             "library_sign", "--rounds", "6", "--json", report, *extra],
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

    def copy_of_the_binary(self, name):
        """The made-up benchmark once more, under another name in the same directory."""
        path = os.path.join(self.directory.name, name)
        shutil.copy(self.binary, path)
        return path

    def test_paths_of_different_lengths_are_named_under_the_verdict(self):
        """Report two programs whose paths differ in length: their stacks lie differently."""
        longer = self.copy_of_the_binary("bench_predicates.copy")
        table, started, report = self.compare(binary_b=longer)
        self.assertEqual(len(started), 12)
        lengths = [len(self.binary), len(self.binary) + len(".copy")]
        self.assertIn(f"Note: A and B were started under paths of different lengths ({lengths[0]} "
                      f"and {lengths[1]} characters)", table)
        self.assertGreater(table.index("Note: A and B"), table.index("Verdict:"))
        self.assertEqual(report["program_path_lengths"], lengths)
        # The comparison itself is the one of two programs at the same path.
        self.assertIn("| 1,000 | 1,500 | 1.5000 |", table)

    def test_paths_of_one_length_get_no_note(self):
        """Say nothing about two programs at different paths of the same length."""
        other = self.copy_of_the_binary("bench_predicateZ")
        self.assertEqual(len(other), len(self.binary))
        table, started, report = self.compare(binary_b=other)
        self.assertEqual(len(started), 12)
        self.assertNotIn("Note:", table)
        self.assertEqual(report["program_path_lengths"], [len(self.binary)] * 2)

    def test_an_unknown_use_is_refused_before_anything_runs(self):
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", self.binary,
             "--binary-b", self.binary, "--use", "product"], capture_output=True, text=True)
        self.assertNotEqual(process.returncode, 0)
        self.assertFalse(os.path.exists(self.log))


if __name__ == "__main__":
    unittest.main()
