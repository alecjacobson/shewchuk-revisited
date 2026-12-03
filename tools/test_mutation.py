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

    def test_the_unmutated_tree_is_tested_again_after_a_change_to_any_file(self):
        # The list of mutants and the pages take no part in the build, so the
        # recorded results of the mutants stay valid when they change. But a
        # test that the harness runs may read them (fuzz.planted_tool reads
        # the list), and a change that makes it fail on the unmutated tree
        # must not be read as a kill of every mutant: the record "the
        # unmutated tree passes its tests" is not trusted any more.
        work = os.path.join(self.temp, "work")
        record = {"passed": ["a.test"], "skipped": [], "object": "0"}
        first = self.scratch(work)
        first.save_state({"normal": record})
        first.lock.close()
        same = self.scratch(work)
        self.assertEqual(same.load_state().get("normal"), record)
        same.lock.close()
        for file in (mutation.MUTANTS_FILE, "docs/page.md", ".github/workflows/ci.yml"):
            self.assertFalse(mutation.takes_part_in_build(file))
            write(os.path.join(self.root, file), "changed\n")
            changed = self.scratch(work)
            self.assertEqual(changed.tree, first.tree, file)
            self.assertEqual(changed.load_state(), {}, file)
            changed.save_state({"normal": record})
            self.assertEqual(changed.load_state().get("normal"), record)
            changed.lock.close()
        # A file that takes part in the build changes both digests.
        write(os.path.join(self.root, "src", "a.h"), "int changed;\n")
        rebuilt = self.scratch(work)
        self.assertNotEqual(rebuilt.tree, first.tree)
        self.assertEqual(rebuilt.load_state(), {})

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
# A metamorphic test and the replay of the fuzz seeds, each failing with a
# line that says that a predicate returned a wrong result, among lines that do
# not; and each failing without such a line. The lines are those the tests
# print (tests/test_metamorphic.cpp, tests/fuzz/fuzz_replay.cpp).
RELATION_LINE = ("VIOLATION of permutation, in insphere/scaled_vectors_one_ulp_off, case 227089 "
                 "of insphere, after 2704513 calls: the value-returning function returned sign 1 "
                 "(decided by A), the relation requires -1")
SEED_LINE = ("insphere-found-on-guard-no-lift-test: PROPERTY VIOLATED: WRONG SIGN: the library's "
             "value does not have the exact sign")


def failing(*lines):
    return "".join(f"print({line!r})\n" for line in lines) + "raise SystemExit(1)"


RELATION = failing("The first violations:", RELATION_LINE,
                   "    for insphere 0x1p+0 0x0p+0 0x0p+0", "", "4 violations",
                   "FAIL: 4 violations", "FAIL")
RELATION_OF_ANOTHER_KIND = failing(
    "The first violations:",
    "VIOLATION of not-finite, in the corpus, case 16 of orient2d, after 300 calls: the "
    "sign-returning function returned sign 0 (decided by nf), the relation requires 2",
    "VIOLATION of interfaces, in the corpus, case 4 of orient2d, after 80 calls: another value or "
    "sign from C, or under the 1996 names, than from C++ returned sign 1 (decided by A), the "
    "relation requires 1",
    "", "2 violations", "FAIL: 2 violations",
    "FAIL: scale, orient2d: 3 comparisons of calls decided by different stages, at least 5 are "
    "required", "FAIL")
SEED = failing(SEED_LINE, "  exact sign -1; library 0x1p+0, sign-returning function 1",
               "202 files, 16322 bytes",
               "1 files violate: WRONG SIGN: the library's value does not have the exact sign",
               "FAIL")
SEED_OF_ANOTHER_KIND = failing(
    "orient3d-closest-to-the-bound-of-a-0f3d2c1b: PROPERTY VIOLATED: FILTER UNSOUND: an estimate "
    "the library may trust is further from the determinant than its error bound allows",
    "incircle-tier-2-outside-02802658: PROPERTY VIOLATED: ROUTE NOT ALLOWED for this input",
    "202 files, 16322 bytes",
    "1 files violate: FILTER UNSOUND: an estimate the library may trust is further from the "
    "determinant than its error bound allows",
    "1 files violate: ROUTE NOT ALLOWED for this input",
    "NO SEED TAKES THE ROUTE: insphere, C",
    "NO SEED NEEDS 0.84 of the error bound of orient3d, filter A: the closest needs 0.424000",
    "FAIL")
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

    def test_a_violated_relation_and_a_seed_with_a_wrong_sign_are_wrong_results(self):
        names = self.declare(
            ("library.metamorphic.insphere", RELATION),
            ("library.metamorphic.orient2d", RELATION_OF_ANOTHER_KIND),
            ("fuzz.seed_corpus", SEED), ("fuzz.other_seeds", SEED_OF_ANOTHER_KIND))
        result = self.judge({"passed": names, "skipped": []})
        self.assertEqual(result["failed"], names)
        self.assertEqual(result["wrong_results"],
                         ["library.metamorphic.insphere", "fuzz.seed_corpus"])
        self.assertIn("wrong results seen", mutation.describe(self.record(result)))

    def test_failures_of_those_tests_that_are_no_wrong_result(self):
        names = self.declare(("library.metamorphic.orient2d", RELATION_OF_ANOTHER_KIND),
                             ("fuzz.seed_corpus", SEED_OF_ANOTHER_KIND))
        result = self.judge({"passed": names, "skipped": []})
        self.assertEqual((result["outcome"], result["failed"], result["wrong_results"]),
                         ("killed", names, []))
        self.assertIn("no wrong result seen", mutation.describe(self.record(result)))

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


class Marks(unittest.TestCase):
    """WRONG_RESULT_MARKS: the lines of a failing test's output that say that
    a predicate returned a wrong result for finite coordinates."""

    PROPERTY = "incircle-b-50ea7d48: PROPERTY VIOLATED: "
    WRONG = (
        "FAIL: 3 results disagree with the exact oracle",
        "WRONG in spikes: the library returns 0x1p+0, the exact sign is -1",
        "wrong sign: a=(0x1p+0, 0x1p+0)",
        "3000 cases, 2 wrong signs",
        # The check of the filters, which also compares every returned sign.
        "wrong signs of the test-only build: 1; exact value and oracle disagree on 0 of 146477 "
        "cases compared;",
        # The metamorphic tests: a relation between results for finite
        # coordinates, a case that is zero by construction, an anchor, the
        # two functions of the library on one input.
        RELATION_LINE,
        "VIOLATION of zero/equal-points, in orient3d/zero, case 3 of orient3d, after 9 calls: "
        "the sign-returning function returned sign 1 (decided by -), the relation requires 0",
        "VIOLATION of plane-lift, in the corpus, case 70 of orient2d, after 5001 calls: the "
        "value-returning function returned sign -1 (decided by I3), the relation requires 1",
        "VIOLATION of anchor, in the anchors, case 0 of incircle, after 1 calls: the "
        "value-returning function returned sign -1 (decided by A), the relation requires 1",
        "VIOLATION of forms, in the corpus, case 1 of orient2d, after 2 calls: the sign-returning "
        "function against the value-returning one returned sign -1 (decided by A0), the relation "
        "requires 1",
        # The replay of the fuzz seeds: the shipped library's value, its
        # sign-returning function, the build with the portable limb arithmetic.
        SEED_LINE,
        PROPERTY + "the coordinates are finite and the library returns a value that is not",
        PROPERTY + "the sign-returning function does not return the exact sign",
        PROPERTY + "WRONG SIGN from the build with the portable limb arithmetic",
        # The fuzzer prints the same line without the name of a file.
        "PROPERTY VIOLATED: WRONG SIGN: the library's value does not have the exact sign",
        # Lines that no test prints today and that would be wrong results
        # all the same: a relation with a digit, an underscore or a capital
        # in its name, a seed in a file with a space in its name, a line that
        # ends with a carriage return.
        "VIOLATION of scale_by_3, in the corpus, case 4 of orient2d, after 80 calls: the "
        "value-returning function returned sign 1 (decided by A), the relation requires -1",
        "VIOLATION of zero/Box2, in orient3d/zero, case 3 of orient3d, after 9 calls: the "
        "sign-returning function returned sign 1 (decided by -), the relation requires 0",
        "a seed of 2026: PROPERTY VIOLATED: WRONG SIGN: the library's value does not have the "
        "exact sign",
        SEED_LINE + "\r",
    )
    NOT_WRONG = (
        "3000 cases, 0 wrong signs",
        "wrong signs of the test-only build: 0; exact value and oracle disagree on 0 of 146477 "
        "cases compared;",
        # The negative control of that check, on a build whose constants are
        # loosened on purpose.
        "The build under test returns a wrong sign on 1 of the 30 rows.",
        # Another value from another entry point, and the contract for
        # coordinates that are not finite.
        "VIOLATION of interfaces, in the corpus, case 4 of orient2d, after 80 calls: another "
        "value or sign from C, or under the 1996 names, than from C++ returned sign 1 (decided "
        "by A), the relation requires 1",
        "VIOLATION of not-finite, in the corpus, case 16 of orient2d, after 300 calls: the value "
        "is not a NaN returned sign 2 (decided by nf), the relation requires 2",
        # A relation whose name only begins like the name of one that counts.
        "VIOLATION of interfaces, in permutation, in the corpus, case 4 of orient2d",
        # What a metamorphic test requires of itself.
        "4 violations",
        "FAIL: 4 violations",
        "FAIL: scale, orient2d: 3 comparisons, at least 5 are required",
        "FAIL: the test-only build returned another value than the shipped library on 2 calls: "
        "the stages reported are not those of the shipped calls",
        "THE TEST-ONLY BUILD RETURNS 0x1p+0, the shipped library -0x1p+0:",
        "scale                 orient2d        1000        900         100          0          3"
        "  the first in case 17 (orient2d/near_collinear)",
        # The other properties of the fuzz target, the summary of the replay
        # and what the replay requires of the corpus.
        PROPERTY + "FILTER UNSOUND: an estimate the library may trust is further from the "
        "determinant than its error bound allows",
        PROPERTY + "ROUTE NOT ALLOWED for this input",
        PROPERTY + "ROUTE NOT ALLOWED for this input\r",
        "a seed of 2026: PROPERTY VIOLATED: ROUTE NOT ALLOWED for this input",
        PROPERTY + "the test-only build does not return the shipped library's value",
        PROPERTY + "the integer stage decided and the value is not exactly -1, 0 or +1 with the "
        "exact sign",
        PROPERTY + "the build with the portable limb arithmetic returns another value",
        PROPERTY + "a coordinate is not finite and the library does not return a NaN",
        PROPERTY + "a coordinate is not finite and the sign-returning function does not return "
        "SHEWCHUK_SIGN_NOT_FINITE",
        PROPERTY + "the first filter was not evaluated",
        PROPERTY + "the library wrote through its arguments",
        PROPERTY + "TEST SUITE: the exact determinant (exact_determinant.h) and the oracle "
        "(oracle.h) disagree about the sign",
        "2 files violate: ROUTE NOT ALLOWED for this input",
        "NO SEED TAKES THE ROUTE: insphere, C",
        "NO SEED on which the guard stops a first test that passed a wrong sign: orient3d",
        "NO SEED NEEDS 0.84 of the error bound of orient3d, filter A: the closest needs 0.424000",
        "NOT IN NORMAL FORM: incircle-b-50ea7d48",
        # The negative control of the replay: the wrong signs of the 1996 code.
        PROPERTY + "WRONG SIGN: the value does not have the exact sign",
        PROPERTY + "the coordinates are finite and the value is not",
        "NEGATIVE CONTROL: 61 of 202 files violate the property (38 with a wrong sign, 23 with a "
        "value that is not finite for finite coordinates)",
    )

    @staticmethod
    def source(file):
        return mutation.read_text(os.path.join(mutation.ROOT, file))

    def test_lines_that_say_wrong_result(self):
        for line in self.WRONG:
            self.assertTrue(mutation.WRONG_RESULT.search("first line\n" + line + "\nlast line\n"),
                            line)

    def test_lines_that_do_not(self):
        for line in self.NOT_WRONG:
            self.assertFalse(mutation.WRONG_RESULT.search("first line\n" + line + "\nlast line\n"),
                             line)
        self.assertFalse(mutation.WRONG_RESULT.search("\n".join(self.NOT_WRONG)))

    def test_the_tests_print_the_lines_that_are_read(self):
        self.assertEqual(mutation.missing_marks(self.source), [])

    def test_a_test_that_words_its_line_differently_is_noticed(self):
        count = 0
        for _, texts in mutation.WRONG_RESULT_MARKS:
            self.assertTrue(texts)
            for file, text in texts:
                def reworded(name, file=file, text=text):
                    return self.source(name).replace(text, "") if name == file else self.source(name)
                problems = mutation.missing_marks(reworded)
                self.assertTrue(any(file in problem and repr(text) in problem
                                    for problem in problems), (file, text, problems))
                count += 1
        # Every mark names the line it reads; the relations and the
        # properties that are told apart are named too.
        self.assertGreaterEqual(count, 16)
        self.assertEqual(mutation.missing_marks(lambda name: ""),
                         [f"{file} does not have {text!r} any more"
                          for _, texts in mutation.WRONG_RESULT_MARKS for file, text in texts])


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
        try:
            status = harness.wait(timeout=30)
        except subprocess.TimeoutExpired:
            harness.kill()  # leave neither of the two behind
            harness.wait()
            if alive():
                os.kill(pid, signal.SIGKILL)
            self.fail("the harness that was told to stop did not end")
        waited_until = time.monotonic() + 5
        while alive() and time.monotonic() < waited_until:
            time.sleep(0.05)
        outlived = alive()
        if outlived:
            os.kill(pid, signal.SIGKILL)  # do not leave it behind
        self.assertFalse(outlived, "the command outlived the harness that was told to stop")
        self.assertEqual(status, 128 + signal.SIGTERM)

    def test_a_signal_that_arrives_while_the_command_is_started_stops_it_too(self):
        # The signal reaches the harness inside subprocess.Popen(), when the
        # command runs and run_capped() does not have its process yet: the
        # moment at which the test above failed on a loaded machine, once in
        # some hundred runs. Here the harness is made to send the signal to
        # itself at that moment.
        for name, stops in (("SIGTERM", True), ("SIGHUP", True), ("SIGINT", False)):
            with self.subTest(signal=name):
                temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
                self.addCleanup(shutil.rmtree, temp, True)
                program = (
                    f"import os, signal, subprocess, sys\nsys.path.insert(0, {HERE!r})\n"
                    "import mutation\n"
                    "class Late(subprocess.Popen):\n"
                    "    first = True\n"
                    "    def __init__(self, *arguments, **options):\n"
                    "        super().__init__(*arguments, **options)\n"
                    "        if not Late.first:  # the harness starts `ps` to stop the command\n"
                    "            return\n"
                    "        Late.first = False\n"
                    "        with open(os.path.join(sys.argv[1], 'pid'), 'w') as file:\n"
                    "            file.write(str(self.pid))\n"
                    f"        os.kill(os.getpid(), signal.{name})\n"
                    "        for _ in range(100000):  # the handler runs in here\n"
                    "            pass\n"
                    "mutation.subprocess.Popen = Late\n"
                    # A shell without job control starts a background job with
                    # SIGINT ignored, and Python then leaves it ignored: the
                    # test is about a harness that the signal does stop.
                    + ("mutation.stop_on_signals()\n" if stops else
                       "signal.signal(signal.SIGINT, signal.default_int_handler)\n") +
                    "import time\n"
                    "mutation.run_capped(['sleep', '300'], sys.argv[1], sys.argv[1] + '/log', "
                    "time.monotonic() + 300, 0)\n")
                harness = subprocess.Popen([sys.executable, "-c", program, temp],
                                           stderr=subprocess.PIPE, text=True)
                try:
                    errors = harness.communicate(timeout=30)[1]
                except subprocess.TimeoutExpired:
                    harness.kill()
                    errors = "the harness did not stop: " + harness.communicate()[1]
                pid_file = os.path.join(temp, "pid")
                self.assertTrue(os.path.isfile(pid_file), "the command did not start: " + errors)
                pid = int(read(pid_file))

                def alive():
                    try:
                        os.kill(pid, 0)
                    except ProcessLookupError:
                        return False
                    return True

                waited_until = time.monotonic() + 5
                while alive() and time.monotonic() < waited_until:
                    time.sleep(0.05)
                outlived = alive()
                if outlived:
                    os.kill(pid, signal.SIGKILL)  # do not leave it behind
                self.assertFalse(outlived, "the command outlived the harness that was told to "
                                           "stop while it started the command: " + errors)
                number = getattr(signal, name)
                # SIGTERM and SIGHUP end the harness with 128 plus the number;
                # Python ends itself with SIGINT after a KeyboardInterrupt.
                self.assertEqual(harness.returncode, 128 + number if stops else -number, errors)

    def test_a_held_signal_is_delivered_when_the_block_ends(self):
        seen = []
        for number in (signal.SIGTERM, signal.SIGHUP):
            before = signal.signal(number, lambda number, frame: seen.append(number))
            self.addCleanup(signal.signal, number, before)
        mine = signal.getsignal(signal.SIGTERM)
        with mutation.signals_held():
            signal.raise_signal(signal.SIGTERM)
            for _ in range(1000):  # a handler of Python runs between two instructions
                pass
            signal.raise_signal(signal.SIGHUP)
            for _ in range(1000):
                pass
            self.assertEqual(seen, [])
        for _ in range(1000):
            pass
        # The first of them: one signal stops the harness, and its number is
        # the exit status.
        self.assertEqual(seen, [signal.SIGTERM])
        self.assertIs(signal.getsignal(signal.SIGTERM), mine)

    def test_a_signal_that_was_set_to_ignored_inside_the_block_stays_ignored(self):
        # What the handler of stop_on_signals() does to the other signals, so
        # that a second one does not interrupt the cleaning up: the end of the
        # block must not undo it.
        before = signal.signal(signal.SIGTERM, lambda number, frame: None)
        self.addCleanup(signal.signal, signal.SIGTERM, before)
        with mutation.signals_held():
            signal.signal(signal.SIGTERM, signal.SIG_IGN)
        self.assertEqual(signal.getsignal(signal.SIGTERM), signal.SIG_IGN)

    def test_a_signal_inside_the_wait_for_the_command_does_not_hang_the_harness(self):
        # Popen.wait(timeout) takes a lock of the Popen object. A signal whose
        # handler raises right after that leaves the lock taken, and a
        # harness that then waited for the killed command with Popen.wait()
        # never ended. The harness is made to send itself the signal at that
        # moment, through a lock that is wrapped. Where Python's wait takes no
        # such lock, the moment does not exist and the test says so.
        temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
        self.addCleanup(shutil.rmtree, temp, True)
        program = (
            f"import os, signal, subprocess, sys, time\nsys.path.insert(0, {HERE!r})\n"
            "import mutation\n"
            "class Lock:\n"
            "    def __init__(self, lock):\n"
            "        self.lock, self.first = lock, True\n"
            "    def acquire(self, *arguments, **options):\n"
            "        taken = self.lock.acquire(*arguments, **options)\n"
            "        if taken and self.first:\n"
            "            self.first = False\n"
            "            open(os.path.join(sys.argv[1], 'signalled'), 'w').close()\n"
            "            os.kill(os.getpid(), signal.SIGTERM)\n"
            "            for _ in range(100000):  # the handler raises in here\n"
            "                pass\n"
            "        return taken\n"
            "    def release(self):\n"
            "        self.lock.release()\n"
            "    def __enter__(self):\n"
            "        self.acquire()\n"
            "    def __exit__(self, *exception):\n"
            "        self.release()\n"
            "class Waited(subprocess.Popen):\n"
            "    first = True\n"
            "    def __init__(self, *arguments, **options):\n"
            "        super().__init__(*arguments, **options)\n"
            "        if Waited.first and hasattr(self, '_waitpid_lock'):\n"
            "            Waited.first = False\n"
            "            with open(os.path.join(sys.argv[1], 'pid'), 'w') as file:\n"
            "                file.write(str(self.pid))\n"
            "            self._waitpid_lock = Lock(self._waitpid_lock)\n"
            "mutation.subprocess.Popen = Waited\n"
            "mutation.stop_on_signals()\n"
            # The time limit ends a harness whose wait never takes the lock.
            "mutation.run_capped(['sleep', '300'], sys.argv[1], sys.argv[1] + '/log', "
            "time.monotonic() + 3, 0)\n")
        harness = subprocess.Popen([sys.executable, "-c", program, temp],
                                   stderr=subprocess.PIPE, text=True)
        hung = False
        try:
            errors = harness.communicate(timeout=30)[1]
        except subprocess.TimeoutExpired:
            hung = True
            harness.kill()
            errors = harness.communicate()[1]
        pid_file = os.path.join(temp, "pid")
        if os.path.isfile(pid_file):
            pid = int(read(pid_file))
            waited_until = time.monotonic() + 5
            while time.monotonic() < waited_until:
                try:
                    os.kill(pid, 0)
                except ProcessLookupError:
                    break
                time.sleep(0.05)
            else:
                # A zombie of a killed harness is gone with it; anything else
                # must not be left behind.
                try:
                    os.kill(pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                if not hung:
                    self.fail("the command outlived the harness: " + errors)
        self.assertFalse(hung, "the harness killed its command and did not end: " + errors)
        if not os.path.isfile(os.path.join(temp, "signalled")):
            self.assertEqual(harness.returncode, 0, errors)
            self.skipTest("this Python's Popen.wait(timeout) takes no lock that a signal "
                          "could leave taken")
        self.assertEqual(harness.returncode, 128 + signal.SIGTERM, errors)

    def test_an_ignored_signal_stays_ignored_while_a_command_is_started(self):
        # What a command inherits: a handler is reset when the command is
        # executed, "ignored" is not.
        before = signal.signal(signal.SIGHUP, signal.SIG_IGN)
        self.addCleanup(signal.signal, signal.SIGHUP, before)
        with mutation.signals_held():
            self.assertEqual(signal.getsignal(signal.SIGHUP), signal.SIG_IGN)
            signal.raise_signal(signal.SIGHUP)
        self.assertEqual(signal.getsignal(signal.SIGHUP), signal.SIG_IGN)

    def test_the_handlers_are_put_back_when_the_command_cannot_be_started(self):
        before = {number: signal.getsignal(number) for number in mutation.STOPPING_SIGNALS}
        temp = os.path.realpath(tempfile.mkdtemp(prefix="mutation-test-"))
        self.addCleanup(shutil.rmtree, temp, True)
        with self.assertRaises(OSError):
            mutation.run_capped([os.path.join(temp, "no-such-command")], temp,
                                os.path.join(temp, "log"), time.monotonic() + 30, 0)
        self.assertEqual({number: signal.getsignal(number)
                          for number in mutation.STOPPING_SIGNALS}, before)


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

    def test_every_mutant_of_the_list_applies_to_the_source(self):
        # `verify`: a line that a mutant edits was rewritten, or a test no
        # longer prints a line that the harness reads.
        done = self.harness("verify")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("each applies exactly once", done.stdout)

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
