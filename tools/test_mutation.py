#!/usr/bin/env python3
"""Tests of the mutation harness itself (the test `mutation.harness`).

    python3 tools/test_mutation.py [-v] [TestCase[.test_name] ...]

What tools/mutation.py refuses and what it records, checked without building
the project: the trees are small git repositories made here, the test runs
are real runs of ctest over tests written here, and the lists and results
are made up. Needs git and ctest, as the harness does; POSIX only.
"""
import argparse
import contextlib
import copy
import io
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
# The ctest that runs this test, if it says where it is (tools/CMakeLists.txt):
# the harness calls "ctest" by name.
if os.environ.get("MUTATION_TEST_CTEST"):
    os.environ["PATH"] = (os.path.dirname(os.environ["MUTATION_TEST_CTEST"]) + os.pathsep
                          + os.environ.get("PATH", ""))
import mutation  # noqa: E402

# Nothing is built here, so the caps can be watched more often, and a write
# into the copy need not wait for the second after a build.
mutation.POLL_SECONDS = 0.1
mutation.Scratch.next_second = staticmethod(lambda: None)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as file:
        file.write(text)


def read(path):
    with open(path, "rb") as file:
        return file.read()


def snapshot(directory):
    """{relative path: content} of every file under `directory`, and the
    directories, without git's own files."""
    found = {}
    for where, directories, names in os.walk(directory):
        if ".git" in directories:
            directories.remove(".git")
        for name in directories:
            found[os.path.relpath(os.path.join(where, name), directory) + os.sep] = None
        for name in names:
            path = os.path.join(where, name)
            found[os.path.relpath(path, directory)] = read(path)
    return found


def harness_options(work, **more):
    values = dict(work=work, jobs=1, time_limit=60.0, memory_limit_mb=0, cc=None, cxx=None,
                  cmake_arg=[], again=False)
    values.update(more)
    return argparse.Namespace(**values)


class TemporaryTree(unittest.TestCase):
    """A directory of its own for every test, with a small git repository in
    it: self.root. Its files are not committed, like an edit in progress; the
    harness copies what git tracks or would track."""

    FILES = {".gitignore": "/build*/\n", "src/a.h": "int a;\n", "src/b.cpp": "int b;\n",
             "tools/list.json": "{}\n"}

    def setUp(self):
        self.temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
        self.addCleanup(shutil.rmtree, self.temp, True)
        self.root = os.path.join(self.temp, "outer", "tree")
        os.makedirs(self.root)
        made = subprocess.run(["git", "init", "-q", self.root], stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True)
        self.assertEqual(made.returncode, 0, made.stdout)
        for name, text in self.FILES.items():
            write(os.path.join(self.root, name), text)
        self.tree = {name.replace("/", os.sep): text.encode() for name, text in self.FILES.items()}

    def scratch(self, work, **more):
        scratch = mutation.Scratch(harness_options(work, **more), self.root)
        self.addCleanup(scratch.lock.close)
        return scratch

    def files_of(self, directory):
        return {name: data for name, data in snapshot(directory).items() if data is not None}


class WorkDirectory(TemporaryTree):
    """The harness deletes and overwrites files in its work directory. It
    takes a directory it made, a new one or an empty one, and nothing else."""

    def refused(self, work):
        before = snapshot(self.temp)
        with self.assertRaises(mutation.UsageError) as caught:
            self.scratch(work)
        self.assertEqual(snapshot(self.temp), before, "the refusal created or removed something")
        return str(caught.exception)

    def test_the_repository_is_refused(self):
        self.refused(self.root)

    def test_a_directory_that_contains_the_repository_is_refused(self):
        self.refused(os.path.dirname(self.root))
        self.refused(self.temp)

    def test_the_marker_file_does_not_open_the_repository(self):
        # The file that marks a work directory, found where it does not belong.
        for directory in (self.root, os.path.dirname(self.root),
                          os.path.join(self.root, "src")):
            marker = os.path.join(directory, mutation.WORK_MARKER)
            write(marker, "")
            self.refused(directory)
            os.remove(marker)

    def test_a_directory_the_harness_did_not_make_is_refused(self):
        work = os.path.join(self.temp, "W")
        write(os.path.join(work, "src", "project", "notes.txt"), "x\n")
        write(os.path.join(work, "src", "README.txt"), "y\n")
        self.assertIn(mutation.WORK_MARKER, self.refused(work))

    def test_a_place_in_the_repository_that_git_does_not_ignore_is_refused(self):
        self.assertIn("ignore", self.refused(os.path.join(self.root, "docs", "work")))
        self.assertIn("ignore", self.refused(os.path.join(self.root, "src")))

    def test_a_file_is_refused(self):
        work = os.path.join(self.temp, "file")
        write(work, "")
        self.refused(work)

    def test_a_new_or_an_empty_directory_is_claimed_and_the_tree_is_left_alone(self):
        empty = os.path.join(self.temp, "empty")
        os.makedirs(empty)
        for work in (os.path.join(self.temp, "new", "deeper"), empty, None):
            scratch = self.scratch(work)
            scratch.sync()
            self.assertTrue(os.path.isfile(os.path.join(scratch.work, mutation.WORK_MARKER)))
            self.assertEqual(self.files_of(scratch.source), self.tree)
        self.assertEqual(scratch.work, os.path.join(self.root, "build-mutation"))
        self.assertEqual({name: read(os.path.join(self.root, name))
                          for name in mutation.tree_files(self.root)},
                         {name.replace(os.sep, "/"): data for name, data in self.tree.items()})

    def test_the_copy_follows_the_tree(self):
        work = os.path.join(self.temp, "work")
        first = self.scratch(work)
        first.sync()
        # A file that an interrupted run left mutated, and one the tree no longer has.
        write(os.path.join(first.source, "src", "a.h"), "int mutated;\n")
        write(os.path.join(first.source, "src", "old.h"), "int old;\n")
        first.lock.close()
        again = self.scratch(work)
        again.sync()
        self.assertEqual(self.files_of(again.source), self.tree)

    def test_one_run_at_a_time(self):
        work = os.path.join(self.temp, "work")
        first = self.scratch(work)
        with self.assertRaises(mutation.UsageError) as caught:
            mutation.Scratch(harness_options(work), self.root)
        self.assertIn("another", str(caught.exception))
        first.lock.close()
        self.scratch(work)

    def clean(self, work):
        with contextlib.redirect_stdout(io.StringIO()):
            return mutation.command_clean(harness_options(work))

    def test_clean_removes_what_the_harness_made_and_nothing_else(self):
        work = os.path.join(self.temp, "work")
        scratch = self.scratch(work)
        scratch.sync()
        write(os.path.join(scratch.build_directory("normal"), "Makefile"), "")
        write(scratch.results_file, "{}")
        scratch.lock.close()
        write(os.path.join(work, "mine.txt"), "kept\n")
        self.clean(work)
        self.assertEqual(sorted(os.listdir(work)),
                         sorted(["mine.txt", mutation.WORK_MARKER, mutation.WORK_LOCK]))
        os.remove(os.path.join(work, "mine.txt"))
        self.clean(work)
        self.assertFalse(os.path.lexists(work))
        self.clean(work)  # nothing to remove

    def test_clean_refuses_a_directory_the_harness_did_not_make(self):
        work = os.path.join(self.temp, "W")
        write(os.path.join(work, "src", "notes.txt"), "x\n")
        before = snapshot(work)
        with self.assertRaises(mutation.UsageError):
            self.clean(work)
        self.assertEqual(snapshot(work), before)

    def test_clean_refuses_a_directory_in_use(self):
        work = os.path.join(self.temp, "work")
        scratch = self.scratch(work)
        scratch.sync()
        with self.assertRaises(mutation.UsageError):
            self.clean(work)
        self.assertEqual(self.files_of(scratch.source), self.tree)


# What the tests of the ctest directories do, as Python programs.
PASS = ""
FAIL = "raise SystemExit(1)"
WRONG = "print('FAIL: 3 results disagree with the exact oracle')\nraise SystemExit(1)"
SEGFAULT = "import os, signal\nos.kill(os.getpid(), signal.SIGSEGV)"
ABORT = "import os, signal\nos.kill(os.getpid(), signal.SIGABRT)"
SKIP = "raise SystemExit(77)"
SLEEP = "import time\ntime.sleep(120)"
HOG = "block = b'x' * (200 << 20)\nimport time\ntime.sleep(120)"


class TestRuns(TemporaryTree):
    """What the harness makes of a run of ctest. self.declare() writes the
    tests of the build directory of the "normal" build."""

    def setUp(self):
        super().setUp()
        self.harness = self.scratch(os.path.join(self.temp, "work"))
        self.build = self.harness.build_directory("normal")
        os.makedirs(self.build)

    def declare(self, *tests):
        """Each test: (name, program) or (name, program, properties). A
        program of None is a command that does not exist."""
        lines = []
        for name, program, *properties in tests:
            if program is None:
                command = os.path.join(self.build, "no-such-program")
            else:
                write(os.path.join(self.build, name + ".py"), program + "\n")
                command = f"{sys.executable}]==] [==[{os.path.join(self.build, name + '.py')}"
            lines.append(f"add_test([==[{name}]==] [==[{command}]==])")
            if properties:
                lines.append(f"set_tests_properties([==[{name}]==] PROPERTIES {properties[0]})")
        write(os.path.join(self.build, "CTestTestfile.cmake"), "\n".join(lines) + "\n")
        return [name for name, *_ in tests]

    def judge(self, base, seconds=60.0):
        return self.harness.tests_of("normal", "mutant", time.monotonic() + seconds, base)

    def test_every_status_of_ctest_is_read(self):
        self.declare(("passes", PASS), ("fails", FAIL), ("wrong", WRONG), ("segfault", SEGFAULT),
                     ("aborts", ABORT), ("skipped", SKIP, "SKIP_RETURN_CODE 77"),
                     ("slow", SLEEP, "TIMEOUT 1"), ("missing", None))
        verdicts, printed = self.harness.test("normal", "statuses", time.monotonic() + 60)
        self.assertEqual({name: verdict for name, (_, verdict) in verdicts.items()},
                         {"passes": "passed", "fails": "failed", "wrong": "failed",
                          "segfault": "crashed", "aborts": "crashed", "skipped": "skipped",
                          "slow": "timed_out", "missing": "not_run"})
        self.assertEqual(sorted(verdicts, key=lambda name: verdicts[name][0]),
                         ["passes", "fails", "wrong", "segfault", "aborts", "skipped", "slow",
                          "missing"])
        self.assertIn("FAIL: 3 results disagree", printed["wrong"])
        self.assertNotIn("passes", printed)

    def test_a_status_that_is_not_known_is_not_a_failure(self):
        line = "1/1 Test #1: library.api ......................***Interrupted   0.50 sec\n"
        with self.assertRaises(mutation.HarnessError):
            mutation.test_verdicts(line)

    def test_tests_cut_off_by_the_time_limit_are_no_verdict(self):
        names = self.declare(("first", PASS), ("second", SLEEP), ("third", PASS))
        with self.assertRaises(mutation.HarnessError) as caught:
            self.judge({"passed": names, "skipped": []}, seconds=1.0)
        self.assertIn("the time limit", str(caught.exception))
        self.assertIn("no verdict", str(caught.exception))

    def test_tests_cut_off_by_the_time_limit_after_a_failure_are_no_verdict(self):
        names = self.declare(("first", FAIL), ("second", SLEEP), ("third", PASS))
        with self.assertRaises(mutation.HarnessError) as caught:
            self.judge({"passed": names, "skipped": []}, seconds=1.0)
        self.assertIn("the time limit", str(caught.exception))

    def test_tests_cut_off_by_the_memory_limit_are_no_verdict(self):
        self.harness.options.memory_limit_mb = 64
        names = self.declare(("first", PASS), ("second", HOG), ("third", PASS))
        with self.assertRaises(mutation.HarnessError) as caught:
            self.judge({"passed": names, "skipped": []})
        self.assertIn("the memory limit", str(caught.exception))

    def test_the_unmutated_tree_cut_off_is_an_error(self):
        self.declare(("first", PASS), ("second", SLEEP))
        with self.assertRaises(mutation.HarnessError) as caught:
            self.harness.test("normal", "unmutated", time.monotonic() + 1.0)
        self.assertIn("the time limit", str(caught.exception))

    def test_killed(self):
        names = self.declare(("passes", PASS), ("fails", FAIL), ("wrong", WRONG),
                             ("segfault", SEGFAULT), ("skipped", SKIP, "SKIP_RETURN_CODE 77"))
        result = self.judge({"passed": names[:4], "skipped": ["skipped"]})
        self.assertEqual(result, {"build": "normal", "outcome": "killed",
                                  "failed": ["fails", "wrong", "segfault"],
                                  "wrong_results": ["wrong"], "crashed": ["segfault"],
                                  "timed_out": []})
        self.assertEqual(mutation.record_problems(self.record(result), names), [])

    def test_survives(self):
        names = self.declare(("first", PASS), ("second", PASS))
        result = self.judge({"passed": names, "skipped": []})
        self.assertEqual((result["outcome"], result["failed"], result["timed_out"]),
                         ("survives", [], []))

    def test_a_test_that_fails_on_the_unmutated_tree_too_does_not_count(self):
        self.declare(("first", PASS), ("skipped", FAIL))
        result = self.judge({"passed": ["first"], "skipped": ["skipped"]})
        self.assertEqual(result["outcome"], "survives")

    def test_a_test_stopped_at_its_own_time_limit_is_not_a_failed_test(self):
        names = self.declare(("first", PASS), ("slow", SLEEP, "TIMEOUT 1"), ("third", PASS))
        result = self.judge({"passed": names, "skipped": []})
        self.assertEqual((result["outcome"], result["failed"], result["timed_out"]),
                         ("timed_out", [], ["slow"]))
        line = mutation.describe(self.record(result))
        self.assertIn("NO VERDICT", line)
        self.assertNotIn("killed", line)

    def test_a_failed_test_kills_whatever_else_was_stopped(self):
        names = self.declare(("slow", SLEEP, "TIMEOUT 1"), ("fails", FAIL))
        result = self.judge({"passed": names, "skipped": []})
        self.assertEqual((result["outcome"], result["failed"], result["timed_out"]),
                         ("killed", ["fails"], ["slow"]))
        line = mutation.describe(self.record(result))
        self.assertIn("killed by fails", line)
        self.assertIn("slow", line)

    def test_a_test_that_did_not_run_is_an_error(self):
        names = self.declare(("first", PASS), ("missing", None))
        with self.assertRaises(mutation.HarnessError) as caught:
            self.judge({"passed": names, "skipped": []})
        self.assertIn("missing (not_run)", str(caught.exception))
        names = self.declare(("first", PASS), ("skips", SKIP, "SKIP_RETURN_CODE 77"))
        with self.assertRaises(mutation.HarnessError) as caught:
            self.judge({"passed": names, "skipped": []})
        self.assertIn("skips (skipped)", str(caught.exception))

    def test_other_tests_than_those_of_the_unmutated_tree_are_an_error(self):
        self.declare(("first", PASS), ("second", PASS))
        with self.assertRaises(mutation.HarnessError):
            self.judge({"passed": ["first"], "skipped": []})
        with self.assertRaises(mutation.HarnessError):
            self.judge({"passed": ["first", "second", "third"], "skipped": []})

    @staticmethod
    def record(tests):
        return {"id": "m", "group": "g", "description": "d", "edits": "0" * 16, "compile": None,
                "object_changed": True, "tests": tests}


class Signals(unittest.TestCase):
    def test_sigterm_stops_the_command_the_harness_waits_for(self):
        temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
        self.addCleanup(shutil.rmtree, temp, True)
        program = (f"import sys, time\nsys.path.insert(0, {HERE!r})\nimport mutation\n"
                   "mutation.stop_on_signals()\n"
                   "mutation.run_capped(['sh', '-c', 'echo $$ > pid; exec sleep 300'], "
                   "sys.argv[1], sys.argv[1] + '/log', time.monotonic() + 300, 0)\n")
        harness = subprocess.Popen([sys.executable, "-c", program, temp],
                                   stderr=subprocess.PIPE, text=True)
        self.addCleanup(harness.stderr.close)
        pid_file, pid = os.path.join(temp, "pid"), None
        waited_until = time.monotonic() + 30
        while pid is None and time.monotonic() < waited_until and harness.poll() is None:
            time.sleep(0.05)
            if os.path.isfile(pid_file) and read(pid_file).strip():
                pid = int(read(pid_file))
        if pid is None:
            harness.kill()
            self.fail("the command did not start: " + harness.communicate()[0])

        def alive():
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                return False
            return True

        self.assertTrue(alive())
        harness.send_signal(signal.SIGTERM)
        status = harness.wait(timeout=30)
        waited_until = time.monotonic() + 5
        while alive() and time.monotonic() < waited_until:
            time.sleep(0.05)
        outlived = alive()
        if outlived:
            os.kill(pid, signal.SIGKILL)  # do not leave it behind
        self.assertFalse(outlived, "the command outlived the harness that was told to stop")
        self.assertEqual(status, 128 + signal.SIGTERM)


class Records(unittest.TestCase):
    """What `merge` and `report` accept and what the table says, on a made-up
    list of four mutants and their results."""

    TESTS = ["library.constants", "library.stages", "differential.library"]

    def setUp(self):
        self.temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
        self.addCleanup(shutil.rmtree, self.temp, True)

        def mutant(name, replace, **more):
            return dict({"id": name, "group": "bounds", "description": "bound " + name,
                         "edits": [{"file": "src/a.h", "find": "0.5 * (x)", "replace": replace}]},
                        **more)

        self.data = {"groups": [{"id": "bounds", "title": "Bounds"}],
                     "mutants": [mutant("killed", "0.25 * (x)"),
                                 mutant("pinned", "0.4 * (x)"),
                                 mutant("asserted", "0.3 * (x)", note="Held by the proof."),
                                 mutant("alive", "0.45 * (x)", note="Equivalent.")]}

        def result(mutant, outcome, failed=(), wrong=(), asserts=None):
            return {"id": mutant["id"], "group": mutant["group"],
                    "description": mutant["description"], "edits": mutation.edits_digest(mutant),
                    "compile": asserts and {"asserts": [asserts], "count": 1},
                    "object_changed": True,
                    "tests": {"build": "static_asserts_off" if asserts else "normal",
                              "outcome": outcome, "failed": list(failed),
                              "wrong_results": list(wrong), "crashed": [], "timed_out": []}}

        killed, pinned, asserted, alive = self.data["mutants"]
        self.document = {
            "format": mutation.HARNESS_VERSION,
            "run": {"commit": "0" * 40, "uncommitted_changes": False, "tree": "1" * 64,
                    "compiler": "Clang 21", "system": "Linux x86_64", "build": "Release",
                    "tests": self.TESTS, "skipped": [], "object_code_reproducible": True,
                    "configuration": {}},
            "mutants": [result(killed, "killed", self.TESTS[1:], self.TESTS[2:]),
                        result(pinned, "killed", self.TESTS[:1],
                               asserts={"file": "tests/t.cpp", "expression": "a == b"}),
                        result(asserted, "survives",
                               asserts={"file": "src/a.h", "expression": "c == d"}),
                        result(alive, "survives")]}

    def by_id(self, document, name):
        return next(result for result in document["mutants"] if result["id"] == name)

    def reasons(self, document=None, data=None):
        return mutation.stale_reasons(data or self.data, document or self.document)

    def merge(self, *documents):
        """Runs `merge` on the documents; returns (error or None, the file it
        wrote or None)."""
        paths = []
        for number, document in enumerate(documents):
            paths.append(os.path.join(self.temp, f"part-{number}.json"))
            write(paths[-1], json.dumps(document))
        out = os.path.join(self.temp, f"merged-{len(os.listdir(self.temp))}.json")
        options = argparse.Namespace(results=paths, out=out, url=None, date="2026-01-01")
        load, mutation.load_mutants = mutation.load_mutants, lambda: self.data
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                mutation.command_merge(options)
            error = None
        except mutation.HarnessError as caught:
            error = str(caught)
        finally:
            mutation.load_mutants = load
        return error, (mutation.load_results(out) if os.path.isfile(out) else None)

    def test_the_made_up_results_are_accepted(self):
        self.assertEqual(self.reasons(), [])
        error, merged = self.merge(self.document)
        self.assertIsNone(error)
        self.assertEqual(merged["mutants"], self.document["mutants"])
        page = mutation.render(self.data, merged)
        for line in ("| stopped at compile time by a `static_assert` | 2 |",
                     "| &nbsp;&nbsp;of those, by an assertion of the library (`src/`) | 1 |",
                     "| killed by the tests | 2 |",
                     "| not killed by any test | 2 |",
                     "| `alive` | bound alive | compiles | **survives** |  |"):
            self.assertIn(line, page)
        self.assertIn("only by an assertion in the source of a test: the library alone "
                      "compiles | 1 |", page)
        self.assertNotIn("no verdict", page)
        self.assertIn("together stop 3 of 4 (75.0%)", page)

    def test_edits_that_are_not_the_ones_that_were_run(self):
        data = copy.deepcopy(self.data)
        data["mutants"][0]["edits"][0]["replace"] = "2.0 * (x)"
        self.assertEqual(self.reasons(data=data),
                         ["killed: the edits in tools/mutants.json are not the ones that were run"])

    def test_tests_stopped_by_a_cap_are_not_a_record(self):
        document = copy.deepcopy(self.document)
        self.by_id(document, "alive")["tests"].update(
            outcome="killed", failed=self.TESTS, stopped_by="the time limit")
        reasons = self.reasons(document)
        self.assertEqual(len(reasons), 1)
        self.assertIn("alive: the tests were stopped by the time limit", reasons[0])
        error, merged = self.merge(document)
        self.assertIn("alive: the tests were stopped by the time limit", error)
        self.assertIsNone(merged, "merge wrote a file although it refused a result")

    def test_an_error_is_not_a_record(self):
        document = copy.deepcopy(self.document)
        record = self.by_id(document, "alive")
        del record["tests"], record["compile"], record["object_changed"]
        record["error"] = "the tests were stopped by the time limit"
        self.assertEqual(len(self.reasons(document)), 1)
        error, merged = self.merge(document)
        self.assertIn("alive: the recorded result is an error", error)
        self.assertIsNone(merged, "merge wrote a file although a mutant is in error")

    def test_results_of_another_version_of_the_harness(self):
        document = copy.deepcopy(self.document)
        document["format"] = mutation.HARNESS_VERSION - 1
        for result in document["mutants"]:
            del result["tests"]["timed_out"]
        self.assertEqual(len(self.reasons(document)), 1)
        self.assertIn("version", self.reasons(document)[0])
        error, merged = self.merge(document)
        self.assertIn("version", error)
        self.assertIsNone(merged)

    def test_a_record_that_contradicts_itself(self):
        for change in (dict(outcome="killed"), dict(outcome="survives", failed=self.TESTS[:1]),
                       dict(outcome="timed_out"), dict(failed=["no.such.test"], outcome="killed"),
                       dict(failed=self.TESTS[::-1], outcome="killed"),
                       dict(wrong_results=self.TESTS[:1]), dict(build="static_asserts_off"),
                       dict(timed_out=self.TESTS[:1])):
            document = copy.deepcopy(self.document)
            self.by_id(document, "alive")["tests"].update(change)
            self.assertEqual(len(self.reasons(document)), 1, change)
            self.assertIsNone(self.merge(document)[1], change)
        document = copy.deepcopy(self.document)
        del self.by_id(document, "alive")["tests"]["timed_out"]
        self.assertEqual(len(self.reasons(document)), 1)

    def test_no_verdict_is_published_as_no_verdict(self):
        document = copy.deepcopy(self.document)
        self.by_id(document, "killed")["tests"].update(
            outcome="timed_out", failed=[], wrong_results=[], timed_out=self.TESTS[1:2])
        self.assertEqual(self.reasons(document), [])
        page = mutation.render(self.data, document)
        self.assertIn("| `killed` | bound killed | compiles | **no verdict** | stopped at the "
                      "test's time limit: `library.stages` |", page)
        self.assertIn("| killed by the tests | 1 |", page)
        self.assertIn("| not killed by any test | 2 |", page)
        self.assertIn("test's time limit | 1 |", page)
        self.assertIn("together stop 2 of 4 (50.0%)", page)
        self.assertIn("- `killed`: bound killed. **No explanation recorded.**", page)

    def test_a_stopped_test_next_to_a_failed_one_is_shown(self):
        document = copy.deepcopy(self.document)
        self.by_id(document, "killed")["tests"].update(
            failed=self.TESTS[2:], timed_out=self.TESTS[1:2])
        self.assertEqual(self.reasons(document), [])
        self.assertIn("| killed, wrong results | **`differential.library`**; stopped at the "
                      "test's time limit: `library.stages` |",
                      mutation.render(self.data, document))


class SignFormMarks(unittest.TestCase):
    """What the harness reads as a wrong result of the sign-returning form.

    The lines are those of tests/test_input_domain.cpp and
    tests/test_lto_caller.cpp, as those tests print them (`verify` requires
    the texts to stand in the files)."""

    def seen(self, output):
        return bool(mutation.WRONG_RESULT.search(output))

    def test_ints_that_are_not_the_exact_sign_are_a_wrong_result(self):
        self.assertTrue(self.seen(
            "sweep done\n116600 results of the sign-returning form are not the exact sign\n"
            "FAIL: 1 checks failed\n"))
        self.assertTrue(self.seen(
            "920000 cases, 0 wrong signs\n"
            "the sign-returning form: 3 of 920000 ints are not the exact sign; 0 of 57500 calls "
            "with a NaN or infinite coordinate did not return SHEWCHUK_SIGN_NOT_FINITE\n"))

    def test_a_coordinate_that_is_not_finite_is_not_one(self):
        # The contract for a NaN or infinite coordinate is not a result for
        # finite coordinates: a test that fails on it alone saw no wrong sign.
        self.assertFalse(self.seen(
            "996 calls with a non-finite coordinate: the sign-returning form did not return "
            "SHEWCHUK_SIGN_NOT_FINITE\nFAIL: 1 checks failed\n"))
        self.assertFalse(self.seen(
            "920000 cases, 0 wrong signs\n"
            "the sign-returning form: 0 of 920000 ints are not the exact sign; 57500 of 57500 "
            "calls with a NaN or infinite coordinate did not return SHEWCHUK_SIGN_NOT_FINITE\n"))

    def test_a_count_of_zero_is_not_one(self):
        self.assertFalse(self.seen(
            "920000 cases, 0 wrong signs\n"
            "the sign-returning form: 0 of 920000 ints are not the exact sign; 0 of 57500 calls "
            "with a NaN or infinite coordinate did not return SHEWCHUK_SIGN_NOT_FINITE\n"))
        self.assertFalse(self.seen("0 results of the sign-returning form are not the exact sign\n"))

    def test_the_line_must_start_a_line(self):
        self.assertFalse(self.seen(
            "note: 5 results of the sign-returning form are not the exact sign\n"))


class CommandLine(unittest.TestCase):
    """The harness as a command, on the real list."""

    def harness(self, *arguments):
        return subprocess.run([sys.executable, os.path.join(HERE, "mutation.py"), *arguments],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def test_usage_errors_exit_with_status_2(self):
        for arguments in (["list", "--shard", "12/12"], ["list", "--only", "no.such.mutant*"],
                          ["list", "--no-such-option"]):
            done = self.harness(*arguments)
            self.assertEqual(done.returncode, 2, arguments)
            self.assertEqual(done.stdout, "")
        self.assertEqual(self.harness("list", "--shard", "11/12").returncode, 0)

    def test_run_refuses_a_work_directory_it_did_not_make(self):
        temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
        self.addCleanup(shutil.rmtree, temp, True)
        work = os.path.join(temp, "W")
        write(os.path.join(work, "src", "project", "notes.txt"), "x\n")
        write(os.path.join(work, "src", "README.txt"), "y\n")
        before = snapshot(work)
        done = self.harness("run", "--work", work, "--only", "no.such.mutant*")
        self.assertEqual(done.returncode, 2)
        first = mutation.load_mutants()["mutants"][0]["id"]
        done = self.harness("run", "--work", work, "--only", first, "--cc", "/nonexistent-cc")
        self.assertEqual(snapshot(work), before, "the harness changed a directory it did not make")
        self.assertEqual(done.returncode, 2, done.stderr)
        self.assertIn(mutation.WORK_MARKER, done.stderr)


if __name__ == "__main__":
    unittest.main()
