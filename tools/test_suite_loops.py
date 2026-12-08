#!/usr/bin/env python3
"""Tests of what tools/bench_suite.py does with the timed loops of the program it measures,
and of what tools/check_results.py asks a result file about them. Standard library only.

    test_suite_loops.py                                ctest: bench.suite_loops_unit
    test_suite_loops.py --programs BENCH_PREDICATES CONTROL NM OBJDUMP WORK_DIR
                                                       ctest: bench.suite_reads_loops

Without arguments nothing is compiled, linked or measured: the programs are
the made-up symbol tables and disassemblies of test_check_loop_placement.py,
and the result files are made-up contexts.

With --programs, on macOS for arm64, where tools/bench_suite.py reads the
loops: BENCH_PREDICATES is the harness of the build, whose loops pass, and
CONTROL the program of negative_control.loop_registers, which has the timed
loops compiled with the sum next to the pointer
(SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER). The tool must measure the first and
write what it read into its file, in a form that tools/check_results.py
accepts for a file of any revision; it must refuse the second before it
starts a process, and write nothing. Nothing is timed (a pass of a
five-hundredth of the calls, as in bench.suite_smoke).
"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import bench_suite
import benchlib
import check_loop_placement
import check_results
import test_check_loop_placement as made_up

TOOLS = os.path.dirname(os.path.abspath(__file__))


def reader(loop, other=None):
    """What stands in for check_row_alignment.run(): the symbol table and the disassembly of a
    made-up program whose twenty timed loops are `loop`, but for the functions that are keys
    of `other`. Anything but `nm` and `objdump` cannot be run."""
    entries = {0x100010000 + 0x400 * index: name for index, name in enumerate(made_up.NAMES)}
    table = "\n".join([f"{address:016x} t {made_up.symbol(name)}"
                       for address, name in entries.items()]
                      + [f"{max(entries) + 0x400:016x} T _the_end"])

    def run(command):
        if command[0] == "nm":
            return table
        if command[0] == "objdump":
            start = int(next(part for part in command if part.startswith("--start-address"))
                        .split("=")[1], 16)
            return made_up.render(start, made_up.placed((other or {}).get(entries[start], loop)))
        raise check_loop_placement.reading.CheckError(f"cannot run {command[0]}")
    return run


def read(loop, other=None, **how):
    with mock.patch.object(check_loop_placement.reading, "run", reader(loop, other)):
        return bench_suite.read_loops("program", "nm", "objdump", **how)


# The summing loops of the standard suite with the sum next to the pointer, as GCC 16
# wrote them for the harness of 26 November 2026; the sixteen other loops as they are.
STANDARD_NEXT = {name: made_up.SUMMING_GCC_BEFORE for name in made_up.NAMES
                 if name.startswith("throughput_")}


class Reading(unittest.TestCase):
    def test_the_loops_are_judged_on_macos_for_arm64(self):
        self.assertTrue(bench_suite.loops_are_judged("darwin", "arm64"))
        self.assertFalse(bench_suite.loops_are_judged("linux", "aarch64"))
        self.assertFalse(bench_suite.loops_are_judged("darwin", "x86_64"))
        self.assertFalse(bench_suite.loops_are_judged("win32", "ARM64"))

    def test_elsewhere_nothing_is_read_and_the_record_says_so(self):
        def run(command):
            raise AssertionError(f"{command[0]} was run")
        with mock.patch.object(check_loop_placement.reading, "run", run):
            record, lines = bench_suite.read_loops("program", "nm", "objdump", judged=False)
        self.assertEqual(lines, [])
        self.assertIs(record["judged"], False)
        self.assertIn("judged on macOS for arm64", record["reason"])
        self.assertNotIn("passed", record)

    def test_the_registers_of_the_summing_loops_are_recorded(self):
        record, lines = read(made_up.SUMMING_GCC, judged=True)
        self.assertIs(record["judged"], True)
        self.assertIs(record["passed"], True)
        self.assertEqual(record["refused"], [])
        # The eight summing loops, and no other.
        self.assertEqual(sorted(record["summing_loops"]),
                         sorted(name for name in made_up.NAMES
                                if name.startswith(("throughput_", "sign_sum_"))))
        self.assertEqual(record["summing_loops"]["throughput_incircle"],
                         {"sum": ["x21"], "arguments_from": ["x19"]})
        self.assertIn("--behind-the-call 8", record["by"])
        self.assertEqual(len(lines), 20)

    def test_a_sum_next_to_the_pointer_does_not_pass(self):
        record, lines = read(made_up.SUMMING_GCC, STANDARD_NEXT, judged=True)
        self.assertIs(record["passed"], False)
        self.assertEqual(record["refused"], sorted(STANDARD_NEXT))
        self.assertEqual(record["summing_loops"]["throughput_incircle"],
                         {"sum": ["x19"], "arguments_from": ["x20"]})
        self.assertIn("the two registers of one pair (x19 and x20)", "\n".join(lines))

    def test_the_instructions_behind_the_call_are_asked_for(self):
        # GCC's loop with the pointer advanced in front of the call: seven behind it.
        record, _ = read(made_up.SUMMING_GCC_AHEAD, judged=True)
        self.assertIs(record["passed"], False)
        self.assertEqual(record["refused"], sorted(STANDARD_NEXT))

    def test_a_program_that_cannot_be_read_is_an_error(self):
        def run(command):
            raise check_loop_placement.reading.CheckError("cannot run nm: no such file")
        with mock.patch.object(check_loop_placement.reading, "run", run):
            with self.assertRaises(benchlib.BenchError) as raised:
                bench_suite.read_loops("program", "nm", "objdump", judged=True)
        self.assertIn("could not be read: cannot run nm", str(raised.exception))


class Deciding(unittest.TestCase):
    """What the tool does with what it read: loops_of() is None for a program that is not to
    be measured."""

    def decide(self, loop, other=None, allow_invalid=False, judged=True, run=None):
        options = mock.Mock(nm="nm", objdump="objdump", build_dir=None,
                            allow_invalid=allow_invalid)
        said = io.StringIO()
        with mock.patch.object(check_loop_placement.reading, "run", run or reader(loop, other)), \
                mock.patch.object(bench_suite, "loops_are_judged", lambda: judged), \
                contextlib.redirect_stderr(said):
            return bench_suite.loops_of(options, "program"), said.getvalue()

    def test_loops_that_pass_are_measured(self):
        record, said = self.decide(made_up.SUMMING_GCC)
        self.assertIs(record["passed"], True)
        self.assertIn("throughput_incircle sum x21, arguments from x19", said)

    def test_refused_loops_are_not_measured(self):
        record, said = self.decide(made_up.SUMMING_GCC, STANDARD_NEXT)
        self.assertIsNone(record)
        self.assertIn("refuses the timed loops of program (throughput_incircle, "
                      "throughput_insphere, throughput_orient2d, throughput_orient3d)", said)
        self.assertIn("Nothing was measured", said)
        self.assertIn("<-- REFUSED", said)

    def test_with_allow_invalid_they_are_and_the_record_says_refused(self):
        record, said = self.decide(made_up.SUMMING_GCC, STANDARD_NEXT, allow_invalid=True)
        self.assertIs(record["judged"], True)
        self.assertIs(record["passed"], False)
        self.assertIn("REFUSED LOOPS, and measured anyway (--allow-invalid)", said)

    def test_a_program_that_cannot_be_read_is_not_measured(self):
        def run(command):
            raise check_loop_placement.reading.CheckError("cannot run nm: no such file")
        record, said = self.decide(None, run=run)
        self.assertIsNone(record)
        self.assertIn("ERROR: the timed loops of program could not be read", said)
        record, said = self.decide(None, run=run, allow_invalid=True)
        self.assertIs(record["judged"], False)
        self.assertIn("cannot run nm", record["reason"])

    def test_where_nothing_is_judged_the_program_is_measured(self):
        record, said = self.decide(made_up.SUMMING_GCC, STANDARD_NEXT, judged=False)
        self.assertIs(record["judged"], False)
        self.assertIn("were not read", said)

    def test_the_tools_of_the_build_tree_are_used(self):
        with tempfile.TemporaryDirectory() as tree:
            with open(os.path.join(tree, "CMakeCache.txt"), "w") as cache:
                cache.write("CMAKE_NM:FILEPATH=/somewhere/nm\n"
                            "CMAKE_OBJDUMP:FILEPATH=CMAKE_OBJDUMP-NOTFOUND\n")
            options = mock.Mock(nm=None, objdump=None, build_dir=tree)
            self.assertEqual(bench_suite.tool_of(options, "nm", "CMAKE_NM"), "/somewhere/nm")
            # Not found by the build: the search path.
            self.assertEqual(bench_suite.tool_of(options, "objdump", "CMAKE_OBJDUMP"), "objdump")
        # No tree at all: the search path, unless the tool is given.
        options = mock.Mock(nm=None, objdump="/given/objdump", build_dir=None)
        self.assertEqual(bench_suite.tool_of(options, "nm", "CMAKE_NM"), "nm")
        self.assertEqual(bench_suite.tool_of(options, "objdump", "CMAKE_OBJDUMP"),
                         "/given/objdump")


def context(revision="0123456789abcdef0123456789abcdef01234567", **more):
    """The context of a file of tools/bench_suite.py that tools/check_results.py accepts but
    for what `more` says about its loops. (It says of its buffers what a harness says on a
    system that is not macOS: the context names no system.)"""
    found = {"git_revision": revision, "git_dirty": False,
             "suite_command": "tools/bench_suite.py --build-dir BUILD --runs 10",
             "placement": {"period": 16384, "stack_offset": 0, "stack_placed": True,
                           "timed_loops": "each at a fixed place in a block of 256 bytes",
                           "input_offset": 0, "input_placed": True, "table_placed": None,
                           "lists_placed": None, "buffers": benchlib.BUFFERS_WRITTEN}}
    found.update(more)
    return {"context": found, "benchmarks": []}


class Results(unittest.TestCase):
    """What tools/check_results.py asks a file of tools/bench_suite.py about its loops."""

    def complaints(self, data):
        return check_results.complaints_of("file.json", data)

    def test_a_file_whose_loops_were_read_and_passed_is_accepted(self):
        record, _ = read(made_up.SUMMING_GCC, judged=True)
        self.assertEqual(self.complaints(context(loops_read=record)), [])

    def test_a_file_that_says_nothing_about_its_loops_is_refused(self):
        found = self.complaints(context())
        self.assertEqual(len(found), 1)
        self.assertIn("does not say that the timed loops of its program were read", found[0])

    def test_no_revision_is_excepted(self):
        # The files of this revision were measured before the tool read the loops,
        # and the check did not ask them for the entry while they were committed.
        # They have been measured again: such a file is refused like any other.
        once_excepted = "5a51fb186194e37a07c2489eb7809547303fa980"
        found = self.complaints(context(revision=once_excepted))
        self.assertEqual(len(found), 1)
        self.assertIn("does not say that the timed loops of its program were read", found[0])
        record, _ = read(made_up.SUMMING_GCC, judged=True)
        self.assertEqual(self.complaints(context(revision=once_excepted, loops_read=record)), [])

    def test_refused_loops_are_refused(self):
        record, _ = read(made_up.SUMMING_GCC, STANDARD_NEXT, judged=True)
        found = self.complaints(context(loops_read=record))
        self.assertEqual(len(found), 1)
        self.assertIn("refused the timed loops of its program (throughput_incircle, ", found[0])

    def test_loops_that_were_not_judged_are_refused(self):
        record, _ = bench_suite.read_loops("program", "nm", "objdump", judged=False)
        found = self.complaints(context(loops_read=record))
        self.assertEqual(len(found), 1)
        self.assertIn("were not judged", found[0])


class Programs(unittest.TestCase):
    """With --programs: the tool on the harness of the build and on the control."""

    bench = control = nm = objdump = work = None

    def suite(self, binary, out, *more):
        return subprocess.run(
            [sys.executable, os.path.join(TOOLS, "bench_suite.py"), "--binary", binary, "--nm",
             self.nm, "--objdump", self.objdump, "--runs", "1", "--scale", "0.002", "--pred",
             "incircle", "--workload", "uniform", "--out", out, *more],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def test_the_harness_is_measured_and_its_file_says_what_was_read(self):
        out = os.path.join(self.work, "harness.json")
        if os.path.exists(out):
            os.remove(out)
        # --allow-invalid as in bench.suite_smoke: a busy machine must not fail this
        # test. The loops pass without it.
        process = self.suite(self.bench, out, "--allow-invalid")
        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("pass tools/check_loop_placement.py", process.stderr)
        self.assertNotIn("REFUSED", process.stderr)
        with open(out) as file:
            data = json.load(file)
        record = data["context"]["loops_read"]
        self.assertIs(record["judged"], True)
        self.assertIs(record["passed"], True)
        self.assertEqual(record["refused"], [])
        self.assertEqual(len(record["summing_loops"]), 8)
        for name, found in record["summing_loops"].items():
            self.assertEqual(len(found["sum"]), 1, name)
            self.assertEqual(len(found["arguments_from"]), 1, name)
            self.assertNotEqual(check_loop_placement.pair_of(int(found["sum"][0][1:])),
                                check_loop_placement.pair_of(int(found["arguments_from"][0][1:])),
                                name)
        # What tools/check_results.py asks of a file of any revision about its loops.
        asked = context(loops_read=record)
        self.assertEqual(check_results.complaints_of("harness.json", asked), [])

    def test_the_control_is_refused_before_anything_is_measured(self):
        out = os.path.join(self.work, "control.json")
        if os.path.exists(out):
            os.remove(out)
        process = self.suite(self.control, out)
        self.assertEqual(process.returncode, 2, process.stderr)
        self.assertIn("refuses the timed loops of", process.stderr)
        self.assertIn("(throughput_incircle, throughput_insphere, throughput_orient2d, "
                      "throughput_orient3d)", process.stderr)
        self.assertIn("the two registers of one pair (x19 and x20)", process.stderr)
        self.assertIn("Nothing was measured", process.stderr)
        # No process was started: the tool says "run 1/1" when it starts one.
        self.assertNotIn("run 1/1", process.stderr)
        self.assertFalse(os.path.exists(out))


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--programs":
        if len(sys.argv) != 7:
            sys.exit("usage: test_suite_loops.py --programs BENCH_PREDICATES CONTROL NM OBJDUMP "
                     "WORK_DIR")
        (Programs.bench, Programs.control, Programs.nm, Programs.objdump,
         Programs.work) = sys.argv[2:]
        os.makedirs(Programs.work, exist_ok=True)
        if not bench_suite.loops_are_judged():
            sys.exit("--programs is for macOS on arm64, where tools/bench_suite.py reads the loops")
        suite = unittest.defaultTestLoader.loadTestsFromTestCase(Programs)
        sys.exit(0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1)
    suite = unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(case)
                               for case in (Reading, Deciding, Results))
    sys.exit(0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1)
