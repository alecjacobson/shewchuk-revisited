#!/usr/bin/env python3
"""Tests of the harness's own placement as the tools see it. Standard library only.

    test_harness_placement.py                    ctest: bench.stack_scan_unit
    test_harness_placement.py --smoke BINARY WORK_DIR (--sanitizer | --no-sanitizer)
                                                 ctest: bench.placement_smoke

Without arguments no benchmark runs: tools/stack_scan.py and the notes of
tools/compare_revs.py are tried on a made-up program that writes down how it
was started and whose cycles depend on the stack offset it is given, and
tools/check_results.py on made-up files (what a timed file must say of the
buffers of its harness, and that it must say which tool wrote it). With
--smoke the real bench_predicates is started the ways the tools start it
(class Smoke); nothing is timed. With --sanitizer the stack of the timed
calls may be reported as not placed (AddressSanitizer's alloca() takes more
than it is asked for), and must then be reported so in every process.
"""
import contextlib
import io
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest

import bench_rounds
import benchlib
import check_results
import compare_revs
import stack_scan

TOOLS = os.path.dirname(os.path.abspath(__file__))

# A stand-in for bench_predicates. It appends how it was started to a log (its
# arguments, the scan's environment variable, its own path) and writes a
# result of two rows: one whose cycles per call depend on the stack offset,
# one that does not. With PLACED it says where it put its stack; with
# UNPLACED_FROM it says that it did not place it from that process on,
# counted over everything the log has, and with MISPLACED_FROM that its inputs
# lay 8 bytes behind where they were asked for from that process on.
# TIMED_LOOPS is what it says about its timed loops. With BUFFERS it says
# that of the memory of its timed loops (None: nothing, as a harness of a
# revision before issue 141 was fixed).
FAKE_BENCH = '''#!{python}
import json, os, sys
arguments = sys.argv[1:]
with open({log!r}, "a") as log:
    log.write(json.dumps({{"arguments": arguments, "program": sys.argv[0],
                          "environment": os.environ.get("SHEWCHUK_BENCH_STACK_SCAN")}}) + "\\n")
with open({log!r}) as log:
    started = sum(1 for line in log)
def option(name, default):
    return int(arguments[arguments.index(name) + 1]) if name in arguments else default
stack, inputs = option("--stack-offset", 32), option("--input-offset", 0)
context = {{"primary_metric": "cycles", "counters_fallback_reason": "", "cpu": "made up",
           "hardware_model": "made up", "os": "made up", "c_compiler": "made up",
           "cxx_compiler": "made up", "c_flags": "", "strict_fp_flags": ""}}
if {placed!r}:
    stack_placed = {stack_placed!r}
    if {unplaced_from!r} is not None and started >= {unplaced_from!r}:
        stack_placed = False
    misplaced = {misplaced_from!r} is not None and started >= {misplaced_from!r}
    context["placement"] = {{"period": 16384, "timed_loops": {timed_loops!r},
                            "stack_offset": stack,
                            "stack_placed": stack_placed, "input_offset": inputs,
                            "input_placed": not misplaced,
                            "input_at": inputs + (8 if misplaced else 0),
                            "table_placed": None, "table_at": None,
                            "lists_placed": None, "lists_at": None}}
    if {buffers!r} is not None:
        context["placement"]["buffers"] = {buffers!r}
chunks = 8
def row(workload, cycles):
    return {{"predicate": "insphere", "workload": workload, "calls": chunks * 100, "chunks": chunks,
            "chunk_calls": 100, "input_hash": "0123456789abcdef", "cycles": cycles,
            "real_time": cycles / 3, "valid": True, "chunks_kept": chunks,
            "chunk_cycles": [cycles * 100] * chunks, "chunk_ns": [cycles * 30] * chunks,
            "chunk_kept": [True] * chunks}}
result = {{"context": context,
          "benchmarks": [row("stage_C", 200 + (4 if stack % 64 == 0 else 0) + inputs / 8),
                         row("uniform", 24.5)]}}
with open(arguments[arguments.index("--out") + 1], "w") as out:
    json.dump(result, out)
'''


class WithFakeBench(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.log = os.path.join(self.directory.name, "started.log")

    def fake(self, name="bench_predicates", placed=True, stack_placed=True, unplaced_from=None,
             misplaced_from=None, timed_loops="placed", buffers=benchlib.BUFFERS_WIRED):
        path = os.path.join(self.directory.name, name)
        with open(path, "w") as file:
            file.write(FAKE_BENCH.format(python=sys.executable, log=self.log, placed=placed,
                                         stack_placed=stack_placed, unplaced_from=unplaced_from,
                                         misplaced_from=misplaced_from, timed_loops=timed_loops,
                                         buffers=buffers))
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
        return path

    def started(self):
        with open(self.log) as log:
            return [json.loads(line) for line in log]


@unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
class Scan(WithFakeBench):
    def scan(self, *arguments, binary=None):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = stack_scan.main(["--binary", binary or self.fake(), *arguments])
        return status, out.getvalue(), err.getvalue()

    def test_one_thing_changes_at_a_time_and_the_default_comes_first(self):
        status, table, _ = self.scan("--stack-offset", "0:48:16", "--input-offset", "8",
                                     "--environment", "5", "--arguments", "3", "--rounds", "1")
        self.assertEqual(status, 0)
        rows = [line.split("|")[1].strip() for line in table.splitlines()
                if line.startswith("| ") and "`" not in line]
        self.assertEqual(rows, ["as it is", "stack offset 0", "stack offset 16", "stack offset 32",
                                "input offset 8", "environment +5", "arguments +3"])
        started = self.started()
        self.assertEqual(len(started), 7)
        for process in started:
            changed = [("--stack-offset" in process["arguments"]),
                       ("--input-offset" in process["arguments"]),
                       process["environment"] != "",
                       process["arguments"][-3] != "0"]  # the seed, in front of --out FILE
            self.assertLessEqual(sum(changed), 1, process)
        # The variable is there in every process, empty by default: `environment +5` is
        # five characters more than the default row has, not five and the variable's name.
        self.assertEqual(started[0]["environment"], "")
        self.assertEqual(started[5]["environment"], "x" * 5)
        self.assertEqual(started[6]["arguments"][-4:-2], ["--seed", "0000"])
        self.assertEqual(started[2]["arguments"][started[2]["arguments"].index("--stack-offset") + 1],
                         "16")

    def test_the_table_has_the_cycles_of_each_offset_and_their_range(self):
        status, table, _ = self.scan("--stack-offset", "0:64:16", "--environment", "8,16",
                                     "--rounds", "2")
        self.assertEqual(status, 0)
        self.assertIn("| stack offset 0 | 204.0 | 24.50 |", table)
        self.assertIn("| stack offset 16 | 200.0 | 24.50 |", table)
        self.assertIn("| environment +16 | 200.0 | 24.50 |", table)
        self.assertIn("`insphere/stage_C`: 200.0 to 204.0 over the stack offsets (1.0200); "
                      "200.0 to 200.0 over environments, paths and arguments of other lengths "
                      "(1.0000)", table)
        self.assertIn("the stack pointer of the timed calls 32 bytes above a multiple of 16384",
                      table)

    def test_there_and_back(self):
        self.scan("--stack-offset", "0,16", "--rounds", "2")
        offsets = [process["arguments"][process["arguments"].index("--stack-offset") + 1]
                   if "--stack-offset" in process["arguments"] else None
                   for process in self.started()]
        self.assertEqual(offsets, [None, "0", "16", "16", "0", None])

    def test_a_longer_path_is_a_copy_with_a_longer_name_that_does_not_stay(self):
        binary = self.fake()
        work = os.path.join(self.directory.name, "work")
        status, table, _ = self.scan("--path", "8,13", "--rounds", "1", "--work-dir", work,
                                     binary=binary)
        self.assertEqual(status, 0)
        programs = [process["program"] for process in self.started()]
        # The default stands where the copies stand: only the name differs in length.
        self.assertEqual([len(program) - len(programs[0]) for program in programs], [0, 8, 13])
        self.assertEqual({os.path.dirname(program) for program in programs}, {work})
        self.assertEqual(os.listdir(work), [])
        self.assertIn("| path +13 |", table)

    def test_a_program_that_does_not_say_where_its_stack_is(self):
        status, table, _ = self.scan("--environment", "16", "--rounds", "1",
                                     binary=self.fake(placed=False))
        self.assertEqual(status, 0)
        self.assertIn("The program does not say where it puts its stack and its inputs", table)

    def test_every_measurement_is_written(self):
        report = os.path.join(self.directory.name, "scan.json")
        self.scan("--stack-offset", "0,16", "--rounds", "2", "--json", report)
        with open(report) as file:
            data = json.load(file)
        self.assertEqual([(entry["axis"], entry["value"]) for entry in data["scan"]],
                         [(None, None), ("stack_offset", 0), ("stack_offset", 16)])
        self.assertEqual(len(data["scan"][1]["samples"]["insphere/stage_C"]), 2)
        self.assertEqual(data["scan"][1]["samples"]["insphere/stage_C"][0]["value"], 204.0)

    def test_what_is_refused(self):
        status, _, message = self.scan("--rounds", "1")
        self.assertEqual(status, 2)
        self.assertIn("nothing to scan", message)
        status, _, message = self.scan("--stack-offset", "a")
        self.assertEqual(status, 2)
        out = io.StringIO()
        with contextlib.redirect_stderr(out):
            status = stack_scan.main(["--stack-offset", "0"])
        self.assertEqual(status, 2)
        self.assertIn("exactly one of --build-dir and --binary", out.getvalue())


class Notes(WithFakeBench):
    """What compare_revs.py says about the stacks of its two sides."""

    PLACED = {"placement": {"period": 16384, "stack_offset": 0, "stack_placed": True,
                            "input_offset": 0}}

    def test_two_programs_that_place_their_stack_get_no_note_at_any_path(self):
        self.assertEqual(compare_revs.placement_notes(self.PLACED, self.PLACED, [40, 48]), [])
        self.assertEqual(compare_revs.placement_notes(self.PLACED, self.PLACED, [40, 40]), [])

    def test_a_program_that_does_not_place_its_stack_is_named(self):
        notes = compare_revs.placement_notes({}, self.PLACED, [40, 48])
        self.assertEqual(len(notes), 1)
        self.assertIn("paths of different lengths (40 and 48 characters), and A does not place",
                      notes[0])
        notes = compare_revs.placement_notes({}, {}, [40, 48])
        self.assertIn("and A and B do not place", notes[0])
        # At paths of one length: nothing for two such programs, a note for one.
        self.assertEqual(compare_revs.placement_notes({}, {}, [40, 40]), [])
        notes = compare_revs.placement_notes(self.PLACED, {}, [40, 40])
        self.assertEqual(len(notes), 1)
        self.assertIn("Note: B does not place the stack of the timed calls and the other side does",
                      notes[0])

    def test_a_stack_that_was_not_placed_counts_as_not_placed(self):
        missed = {"placement": dict(self.PLACED["placement"], stack_placed=False)}
        self.assertFalse(compare_revs.places_its_stack(missed))
        self.assertTrue(compare_revs.places_its_stack(self.PLACED))
        # Nothing placed a stack (null): what a loop, or the triangulator of
        # --end-to-end, says that lost the statement. Not placed either.
        none = {"placement": dict(self.PLACED["placement"], stack_placed=None)}
        self.assertFalse(compare_revs.places_its_stack(none))
        self.assertIn("B does not place", compare_revs.placement_notes(self.PLACED, none,
                                                                      [40, 40])[0])
        self.assertIn("B does not place", compare_revs.placement_notes(self.PLACED, missed,
                                                                      [40, 48])[0])

    def test_every_process_of_a_side_counts_not_the_first(self):
        missed = {"placement": dict(self.PLACED["placement"], stack_placed=False)}
        context, unplaced = compare_revs.side_context([self.PLACED, self.PLACED, missed, missed])
        self.assertIs(context, missed)
        self.assertEqual(unplaced, 2)
        context, unplaced = compare_revs.side_context([self.PLACED, self.PLACED])
        self.assertIs(context, self.PLACED)
        self.assertEqual(unplaced, 0)
        notes = compare_revs.placement_notes(self.PLACED, missed, [40, 40],
                                             {"A": (0, 4), "B": (2, 4)})
        self.assertIn("Note: B (in 2 of its 4 processes) does not place the stack", notes[0])
        notes = compare_revs.placement_notes(missed, missed, [40, 48], {"A": (4, 4), "B": (1, 4)})
        self.assertIn("and A and B (in 1 of its 4 processes) do not place", notes[0])

    def test_offsets_that_differ_are_named(self):
        other = {"placement": dict(self.PLACED["placement"], stack_offset=48, input_offset=8)}
        notes = compare_revs.placement_notes(self.PLACED, other, [40, 40])
        self.assertEqual(len(notes), 2)
        self.assertIn("the stack of their timed calls at different offsets (0 and 48 bytes", notes[0])
        self.assertIn("their inputs at different offsets (0 and 8 bytes", notes[1])

    def test_inputs_that_did_not_lie_where_they_were_asked_for_are_named(self):
        # What a harness says whose loops were handed inputs somewhere else than at the
        # offset: "input_placed": false, and where they lay.
        def said(**values):
            return {"placement": dict(self.PLACED["placement"], **values)}
        good = said(input_placed=True, input_at=0, table_placed=None, lists_placed=None)
        missed = said(input_placed=False, input_at=8, table_placed=None, lists_placed=None)
        self.assertEqual(compare_revs.misplaced_blocks([good, good]), [])
        self.assertEqual(compare_revs.misplaced_notes("A", [good, good]), [])
        self.assertEqual(compare_revs.misplaced_blocks([good, missed, missed]),
                         [("The inputs of the timed loops", 2, 8)])
        notes = compare_revs.misplaced_notes("B", [good, missed, missed])
        self.assertEqual(len(notes), 1)
        self.assertIn("Note: The inputs of the timed loops of B did not lie where the harness "
                      "asked for them, in 2 of its 3 processes (in the first of those 8 bytes",
                      notes[0])
        # The table of a latency loop and the lists of a branching loop the same way.
        table = said(input_placed=True, table_placed=False, table_at=4, lists_placed=None)
        lists = said(input_placed=True, table_placed=None, lists_placed=False, lists_at=16)
        self.assertEqual(compare_revs.misplaced_blocks([table, lists]),
                         [("The tables of places of the latency loops", 1, 4),
                          ("The lists of the branching loops", 1, 16)])
        # null is no statement (no timed loop got inputs: a whole triangulation), and
        # neither is a harness of a revision before, which says nothing.
        none = said(input_placed=None, input_at=None)
        self.assertEqual(compare_revs.misplaced_blocks([none, self.PLACED, {}]), [])

    # What bench_predicates says about its timed loops (bench/placement.h): as it is
    # built, and built with -DSHEWCHUK_BENCH_SUM_NEXT_TO_POINTER=ON.
    APART = "each at a fixed place in a block of 256 bytes"
    NEXT_TO = (APART + "; SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER: the summing loops of the standard "
               "suite keep their sum in x19 and their pointer in x20")

    def test_a_side_built_with_the_sum_next_to_the_pointer_is_named(self):
        def said(timed_loops):
            return {"placement": dict(self.PLACED["placement"], timed_loops=timed_loops)}
        apart, next_to = said(self.APART), said(self.NEXT_TO)
        self.assertEqual(compare_revs.condition_notes([apart, apart], [apart, apart]), [])
        # A harness of a revision before says nothing about its loops, or nothing at all.
        self.assertEqual(compare_revs.condition_notes([self.PLACED, {}], [apart]), [])
        notes = compare_revs.condition_notes([apart, apart], [next_to, next_to])
        self.assertEqual(len(notes), 1)
        self.assertIn("Note: B was built with SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER", notes[0])
        self.assertIn("and A was not", notes[0])
        self.assertIn("not two revisions", notes[0])
        notes = compare_revs.condition_notes([next_to], [apart])
        self.assertEqual(len(notes), 1)
        self.assertIn("Note: A was built with SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER", notes[0])
        self.assertIn("and B was not", notes[0])
        # Both sides: no comparison of the two conditions, and still not the condition
        # of the committed tables.
        notes = compare_revs.condition_notes([next_to], [next_to])
        self.assertEqual(len(notes), 1)
        self.assertIn("Note: A and B were both built with SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER",
                      notes[0])

    @unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
    def test_the_tool_names_the_other_condition_for_real_processes(self):
        apart = self.fake("bench_predicates", timed_loops=self.APART)
        next_to = self.fake("bench_predicates.next", timed_loops=self.NEXT_TO)
        self.assertNotIn("Note:", self.compare(apart, apart))
        table = self.compare(apart, next_to)
        self.assertIn("Note: B was built with SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER", table)
        self.assertGreater(table.index("Note:"), table.index("Verdict:"))

    def test_sides_that_do_not_say_the_same_of_their_buffers_are_named(self):
        def said(buffers):
            return {"placement": dict(self.PLACED["placement"], buffers=buffers)}
        wired, written = said(benchlib.BUFFERS_WIRED), said(benchlib.BUFFERS_WRITTEN)
        # Two harnesses that say the same, and two of a revision before that say nothing.
        self.assertEqual(compare_revs.buffers_notes(wired, wired), [])
        self.assertEqual(compare_revs.buffers_notes(self.PLACED, self.PLACED), [])
        self.assertEqual(compare_revs.buffers_notes({}, {}), [])
        # A harness of a revision before against one that writes and wires.
        notes = compare_revs.buffers_notes(self.PLACED, wired)
        self.assertEqual(len(notes), 1)
        self.assertIn("Note: A says nothing of the memory that its timed loops read and write",
                      notes[0])
        self.assertIn("and B says of that memory `written and wired when taken`", notes[0])
        notes = compare_revs.buffers_notes(wired, {})
        self.assertIn("Note: A says of that memory `written and wired when taken`, and B says "
                      "nothing of the memory", notes[0])
        # Two that say different things (a harness that lost the wiring).
        notes = compare_revs.buffers_notes(wired, written)
        self.assertEqual(len(notes), 1)
        self.assertIn("B says of that memory `written when taken`", notes[0])
        # What a result says, under "placement" or in the context itself (float_filter_bench).
        self.assertEqual(benchlib.buffers_of(wired), benchlib.BUFFERS_WIRED)
        self.assertEqual(benchlib.buffers_of({"buffers": benchlib.BUFFERS_WRITTEN}),
                         benchlib.BUFFERS_WRITTEN)
        self.assertIsNone(benchlib.buffers_of(self.PLACED))
        self.assertIsNone(benchlib.buffers_of({}))
        self.assertEqual(benchlib.expected_buffers({"os": "macOS 26.6.2"}), benchlib.BUFFERS_WIRED)
        for system in ("Linux 6.8.0", "Windows", "unknown"):
            self.assertEqual(benchlib.expected_buffers({"os": system}), benchlib.BUFFERS_WRITTEN)
        self.assertEqual(benchlib.expected_buffers({}), benchlib.BUFFERS_WRITTEN)

    def compare(self, binary_a, binary_b):
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", binary_a,
             "--binary-b", binary_b, "--impl-a", "library", "--impl-b", "library", "--rounds", "6"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertEqual(process.returncode, 0, process.stderr)
        return process.stdout

    @unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
    def test_the_tool_says_it_for_real_processes(self):
        placed = self.fake("bench_predicates")
        longer = self.fake("bench_predicates.longer")
        old = self.fake("bench_predicates.before", placed=False)
        self.assertNotIn("Note:", self.compare(placed, longer))
        table = self.compare(placed, old)
        self.assertIn("and B does not place the stack of the timed calls", table)
        self.assertGreater(table.index("Note:"), table.index("Verdict:"))

    @unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
    def test_a_later_process_that_did_not_place_its_stack_is_noticed(self):
        # The processes of a comparison of 6 rounds start in the order A B B A A B B A A B
        # B A. The second program places its stack in its first two (the 2nd and the 3rd
        # of all) and not from the 6th of all on: in 4 of its 6.
        placed = self.fake("bench_predicates")
        later = self.fake("bench_predicates.later", unplaced_from=6)
        table = self.compare(placed, later)
        self.assertIn("B (in 4 of its 6 processes) does not place the stack of the timed calls",
                      table)

    @unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
    def test_a_process_whose_inputs_lay_elsewhere_is_noticed(self):
        # As above: the second program hands its loops inputs 8 bytes off from the 6th
        # process of all on, which is in 4 of its 6.
        placed = self.fake("bench_predicates")
        later = self.fake("bench_predicates.later", misplaced_from=6)
        table = self.compare(placed, later)
        self.assertIn("Note: The inputs of the timed loops of B did not lie where the harness "
                      "asked for them, in 4 of its 6 processes (in the first of those 8 bytes",
                      table)
        self.assertNotIn("of A did not lie", table)
        self.assertGreater(table.index("Note:"), table.index("Verdict:"))

    @unittest.skipIf(os.name == "nt", "the made-up benchmark is a script with a #! line")
    def test_a_side_that_says_nothing_of_its_buffers_is_noticed(self):
        # A harness of a revision before issue 141 was fixed places its stack and its
        # inputs and says nothing of its buffers.
        here = self.fake("bench_predicates")
        before = self.fake("bench_predicates.before", buffers=None)
        table = self.compare(before, here)
        self.assertIn("Note: A says nothing of the memory that its timed loops read and write",
                      table)
        self.assertIn("and B says of that memory `written and wired when taken`", table)
        self.assertEqual(table.count("Note:"), 1)
        self.assertGreater(table.index("Note:"), table.index("Verdict:"))
        report = os.path.join(self.directory.name, "compare.json")
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", before,
             "--binary-b", here, "--impl-a", "library", "--impl-b", "library", "--rounds", "6",
             "--json", report], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertEqual(process.returncode, 0, process.stderr)
        with open(report) as file:
            self.assertEqual(json.load(file)["buffers"], [None, benchlib.BUFFERS_WIRED])


class Results(unittest.TestCase):
    """What tools/check_results.py requires a timed file to say of the buffers of its harness."""

    OTHER = "0123456789abcdef0123456789abcdef01234567"

    def file(self, revision=OTHER, system="macOS 26.6.2", buffers=None, float_filter=False):
        """A made-up file of tools/bench_suite.py, or of tools/float_filter_bench.py."""
        context = {"git_revision": revision, "git_dirty": False, "os": system}
        if float_filter:
            context["suite_command"] = "tools/float_filter_bench.py --build-dir BUILD_DIR --runs 16"
            if buffers is not None:
                context["buffers"] = buffers
        else:
            context["suite_command"] = "tools/bench_suite.py --build-dir build --runs 10"
            context["placement"] = {"period": 16384, "stack_offset": 0, "stack_placed": True,
                                    "input_offset": 0, "input_placed": True, "input_at": 0,
                                    "table_placed": None, "lists_placed": None}
            # What the tool asks of such a file besides: that the timed loops of
            # its program were read, judged and passed (tools/test_suite_loops.py).
            context["loops_read"] = {"judged": True, "passed": True, "refused": []}
            if buffers is not None:
                context["placement"]["buffers"] = buffers
        return {"context": context, "benchmarks": []}

    def test_a_file_of_the_harness_before_must_say_it_too(self):
        # The revision whose harness took that memory as the allocator gave it and
        # said nothing. While its files were the committed ones the check did not ask
        # them; they have been measured again, and no revision is excepted.
        before = "5a51fb186194e37a07c2489eb7809547303fa980"
        for float_filter in (False, True):
            complaints = check_results.complaints_of(
                "a.json", self.file(revision=before, float_filter=float_filter))
            self.assertEqual(len(complaints), 1, complaints)
            self.assertIn("a.json: the harness does not say what it did with the memory of its "
                          "timed loops", complaints[0])

    def test_a_file_must_say_it(self):
        for float_filter in (False, True):
            complaints = check_results.complaints_of("a.json", self.file(float_filter=float_filter))
            self.assertEqual(len(complaints), 1, complaints)
            self.assertIn("a.json: the harness does not say what it did with the memory of its "
                          "timed loops; one that writes and wires it says `written and wired when "
                          "taken` on macOS 26.6.2", complaints[0])
            self.assertEqual(check_results.complaints_of("a.json", self.file(
                buffers=benchlib.BUFFERS_WIRED, float_filter=float_filter)), [])

    def test_it_must_be_what_a_harness_that_wires_says_on_the_system_of_the_file(self):
        complaints = check_results.complaints_of(
            "a.json", self.file(buffers=benchlib.BUFFERS_WRITTEN))
        self.assertEqual(len(complaints), 1)
        self.assertIn("the harness says of the memory of its timed loops `written when taken`; "
                      "one that writes and wires it says `written and wired when taken` on macOS",
                      complaints[0])
        self.assertEqual(check_results.complaints_of("a.json", self.file(
            system="Linux 7.0.0", buffers=benchlib.BUFFERS_WRITTEN)), [])
        complaints = check_results.complaints_of("a.json", self.file(
            system="Linux 7.0.0", buffers=benchlib.BUFFERS_WIRED))
        self.assertIn("says `written when taken` on Linux 7.0.0", complaints[0])

    def test_the_tool_refuses_such_files(self):
        # The tool itself, on a directory of two files of one other revision.
        with tempfile.TemporaryDirectory() as directory:
            def write(name, data):
                with open(os.path.join(directory, name), "w") as file:
                    json.dump(data, file)

            def check():
                return subprocess.run([sys.executable, os.path.join(TOOLS, "check_results.py"),
                                       "--dir", directory], stdout=subprocess.PIPE,
                                      stderr=subprocess.PIPE, text=True)
            write("suite.json", self.file(buffers=benchlib.BUFFERS_WIRED))
            write("float-filter.json", self.file(float_filter=True))
            process = check()
            self.assertNotEqual(process.returncode, 0)
            self.assertIn("float-filter.json: the harness does not say what it did with the memory "
                          "of its timed loops", process.stderr)
            self.assertNotIn("suite.json", process.stderr)
            write("float-filter.json", self.file(buffers=benchlib.BUFFERS_WIRED, float_filter=True))
            process = check()
            self.assertEqual(process.returncode, 0, process.stderr)
            self.assertIn("each of the 2 files of tools/bench_suite.py and "
                          "tools/float_filter_bench.py says that its harness wrote the memory of "
                          "its timed loops when it took it and, on macOS, wired it", process.stdout)
            # A third file of that revision that names no tool: nothing would ask it for
            # its placement, its loops or its buffers, and the tool refuses it.
            write("no-tool.json", self.stripped(self.file(buffers=benchlib.BUFFERS_WIRED)))
            process = check()
            self.assertNotEqual(process.returncode, 0)
            self.assertIn("no-tool.json: records a revision and does not say which tool wrote it",
                          process.stderr)
            self.assertNotIn("suite.json", process.stderr)

    @staticmethod
    def stripped(data):
        """The file without what says which tool wrote it, and without everything that the
        check asks of a file of that tool."""
        for key in ("suite_command", "placement", "loops_read", "buffers"):
            data["context"].pop(key, None)
        return data

    def test_a_timed_file_must_say_which_tool_wrote_it(self):
        # What a file has to say of its harness is asked by the tool that wrote it,
        # which the check reads from context.suite_command. A file without that entry,
        # and with it without its placement, its loops and its buffers, passed.
        for float_filter in (False, True):
            data = self.file(buffers=benchlib.BUFFERS_WIRED, float_filter=float_filter)
            self.assertEqual(check_results.complaints_of("a.json", data), [])
            complaints = check_results.complaints_of("a.json", self.stripped(data))
            self.assertEqual(len(complaints), 1, complaints)
            self.assertIn("a.json: records a revision and does not say which tool wrote it: no "
                          "context.suite_command", complaints[0])
        # The command of something else is named: here one process of the harness.
        data = self.file(buffers=benchlib.BUFFERS_WIRED)
        data["context"]["suite_command"] = "build/bench/bench_predicates --out a.json"
        complaints = check_results.complaints_of("a.json", data)
        self.assertEqual(len(complaints), 1, complaints)
        self.assertIn("context.suite_command begins with `build/bench/bench_predicates`",
                      complaints[0])
        # A file of tools/bench_rounds.py says which tool wrote it by its format, and
        # has no such command.
        rounds = {"format": bench_rounds.FORMAT, "benchmarks": [],
                  "sides": [{"git_revision": self.OTHER, "git_dirty": False}]}
        self.assertEqual(check_results.complaints_of("a.json", rounds), [])


class Smoke(unittest.TestCase):
    """bench_predicates and the tools around it, on this build. Nothing is timed."""

    binary = None
    work = None
    sanitizer = False
    ROWS = ["--pred", "orient2d,insphere", "--workload", "uniform,near_degenerate"]

    @classmethod
    def setUpClass(cls):
        shutil.rmtree(cls.work, ignore_errors=True)
        os.makedirs(cls.work)

    def bench(self, *arguments, binary=None, environment=None, status=0):
        """The context of one smoke run, or what the program printed if it was refused."""
        out = os.path.join(self.work, "result.json")
        process = subprocess.run([binary or self.binary, "--smoke", "--impl", "library", *self.ROWS,
                                  *arguments, "--out", out],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                                 env=environment)
        self.assertEqual(process.returncode, status, process.stdout + process.stderr)
        if status:
            return process.stdout + process.stderr
        with open(out) as file:
            return json.load(file)["context"]

    def test_every_result_says_where_the_stack_and_the_inputs_were(self):
        placement = self.bench()["placement"]
        self.assertEqual(placement["period"], 16384)
        self.assertEqual(placement["stack_offset"], 0)
        self.assertEqual(placement["input_offset"], 0)
        if not self.sanitizer:
            self.assertIs(placement["stack_placed"], True)
        placement = self.bench("--stack-offset", "4144", "--input-offset", "64")["placement"]
        self.assertEqual((placement["stack_offset"], placement["input_offset"]), (4144, 64))
        if not self.sanitizer:
            self.assertIs(placement["stack_placed"], True)

    def test_every_result_says_what_the_harness_did_with_its_buffers(self):
        # What the harness did with the memory that its timed loops read and write when it
        # took it: written whole, and wired where the harness wires (macOS). A harness that
        # says nothing, or something else than a harness with the fix of issue 141 says on
        # this system, is refused here; tools/check_results.py asks the same of a committed
        # file, and tools/compare_revs.py names two sides that differ in it.
        here = benchlib.BUFFERS_WIRED if sys.platform == "darwin" else benchlib.BUFFERS_WRITTEN
        for arguments in ([], ["--latency"], ["--use", "branch"]):
            context = self.bench(*arguments)
            self.assertIn("buffers", context["placement"],
                          "the result does not say what the harness did with its buffers")
            self.assertEqual(context["placement"]["buffers"], here, arguments)
            self.assertEqual(benchlib.buffers_of(context), benchlib.expected_buffers(context))

    def test_the_inputs_lie_where_the_result_says(self):
        # What the timed loops were handed, which the harness reads off the address it
        # passes to them: a harness that asks its buffer for another offset than the
        # option's reports the option and, here, where the inputs lay instead.
        for offset in (0, 64, 4104, 16376):
            arguments = ["--input-offset", str(offset)] if offset else []
            placement = self.bench(*arguments)["placement"]
            self.assertEqual(placement["input_offset"], offset)
            self.assertEqual(placement["input_at"], offset)
            self.assertIs(placement["input_placed"], True)
        for arguments in (["--latency"], ["--use", "branch"]):
            placement = self.bench(*arguments, "--input-offset", "1000")["placement"]
            self.assertEqual((placement["input_at"], placement["input_placed"]), (1000, True),
                             arguments)

    def test_the_table_and_the_lists_lie_where_the_result_says(self):
        # The two smaller blocks that loops of other modes are handed: the table of places
        # of a latency loop and the two lists of a branching loop. Both on a multiple of
        # the period, by the address the harness hands to the loop; null where no such
        # loop ran.
        placement = self.bench()["placement"]
        self.assertEqual((placement["table_placed"], placement["table_at"]), (None, None))
        self.assertEqual((placement["lists_placed"], placement["lists_at"]), (None, None))
        placement = self.bench("--latency", "--input-offset", "1000")["placement"]
        self.assertEqual((placement["table_placed"], placement["table_at"]), (True, 0))
        self.assertEqual((placement["lists_placed"], placement["lists_at"]), (None, None))
        for implementation in ("library", "library_sign"):
            out = os.path.join(self.work, "lists.json")
            process = subprocess.run([self.binary, "--smoke", "--impl", implementation, *self.ROWS,
                                      "--use", "branch", "--input-offset", "1000", "--out", out],
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            self.assertEqual(process.returncode, 0, process.stdout + process.stderr)
            with open(out) as file:
                placement = json.load(file)["context"]["placement"]
            self.assertEqual((placement["lists_placed"], placement["lists_at"]), (True, 0),
                             implementation)
            self.assertEqual((placement["table_placed"], placement["table_at"]), (None, None))

    def test_a_whole_triangulation_places_its_stack_too(self):
        # --impl recorded times whole triangulations and no loop: the one stack that is
        # placed is the triangulator's.
        out = os.path.join(self.work, "end_to_end.json")
        process = subprocess.run([self.binary, "--suite", "delaunay", "--end-to-end", "--smoke",
                                  "--impl", "recorded", "--stack-offset", "48", "--out", out],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertEqual(process.returncode, 0, process.stdout + process.stderr)
        with open(out) as file:
            placement = json.load(file)["context"]["placement"]
        self.assertEqual(placement["stack_offset"], 48)
        if not self.sanitizer:
            self.assertIs(placement["stack_placed"], True)
        # No timed loop got inputs, a table or lists.
        for key in ("input_placed", "input_at", "table_placed", "table_at", "lists_placed",
                    "lists_at"):
            self.assertIs(placement[key], None, key)

    def test_the_other_loops_place_their_stack_too(self):
        for arguments in (["--latency"], ["--use", "branch"]):
            out = os.path.join(self.work, "loops.json")
            process = subprocess.run([self.binary, "--smoke", "--impl", "library", *self.ROWS,
                                      *arguments, "--stack-offset", "48", "--out", out],
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            self.assertEqual(process.returncode, 0, process.stderr)
            with open(out) as file:
                placement = json.load(file)["context"]["placement"]
            self.assertEqual(placement["stack_offset"], 48)
            if not self.sanitizer:
                self.assertIs(placement["stack_placed"], True, arguments)

    def test_the_path_the_arguments_and_the_environment_do_not_change_what_is_reported(self):
        here = self.bench()["placement"]
        longer = os.path.join(self.work, "bench_predicates" + "x" * 13)
        shutil.copy2(self.binary, longer)
        environment = dict(os.environ, SHEWCHUK_BENCH_STACK_SCAN="x" * 29)
        for placement in (self.bench(binary=longer)["placement"],
                          self.bench(environment=environment)["placement"],
                          self.bench("--seed", "00000000")["placement"]):
            self.assertEqual(placement, here)

    def test_offsets_that_cannot_be_given_are_refused(self):
        for option, value in (("--stack-offset", "8"), ("--stack-offset", "16384"),
                              ("--stack-offset", "-16"), ("--stack-offset", "abc"),
                              ("--input-offset", "4"), ("--input-offset", "16384")):
            text = self.bench(option, value, status=2)
            self.assertIn(f"{option} takes a multiple of", text)

    def test_the_scan_runs_on_this_build(self):
        report = os.path.join(self.work, "scan.json")
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "stack_scan.py"), "--binary", self.binary,
             "--stack-offset", "0,16", "--input-offset", "8", "--environment", "13", "--path", "8",
             "--arguments", "5", "--scale", "0.002", "--rounds", "1", *self.ROWS, "--work-dir",
             os.path.join(self.work, "scan"), "--json", report],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertEqual(process.returncode, 0, process.stderr)
        with open(report) as file:
            data = json.load(file)
        self.assertEqual(len(data["scan"]), 7)
        for entry in data["scan"]:
            self.assertEqual(sorted(entry["samples"]),
                             ["insphere/near_degenerate", "insphere/uniform",
                              "orient2d/near_degenerate", "orient2d/uniform"])
        self.assertIn("| path +8 |", process.stdout)

    def test_a_comparison_with_a_copy_at_a_longer_path_gets_no_note(self):
        longer = os.path.join(self.work, "bench_predicates" + "x" * 8)
        shutil.copy2(self.binary, longer)
        process = subprocess.run(
            [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", self.binary,
             "--binary-b", longer, "--impl-a", "library", "--impl-b", "library", "--rounds", "6",
             "--scale", "0.002", "--pred", "orient2d", "--workload", "uniform"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("Verdict:", process.stdout)
        if not self.sanitizer:
            self.assertNotIn("Note:", process.stdout)


def load_tests(loader, standard_tests, pattern):
    suite = unittest.TestSuite()
    wanted = [Smoke] if Smoke.binary else [Scan, Notes, Results]
    for case in wanted:
        suite.addTests(loader.loadTestsFromTestCase(case))
    return suite


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--smoke":
        if len(sys.argv) != 5 or sys.argv[4] not in ("--sanitizer", "--no-sanitizer"):
            sys.exit("usage: test_harness_placement.py --smoke BINARY WORK_DIR "
                     "(--sanitizer | --no-sanitizer)")
        Smoke.binary, Smoke.work = os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
        Smoke.sanitizer = sys.argv[4] == "--sanitizer"
        sys.argv[1:] = []
    unittest.main()
