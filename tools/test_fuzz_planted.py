#!/usr/bin/env python3
"""Tests of tools/fuzz_planted.py itself (the test `fuzz.planted_tool`).

    python3 tools/test_fuzz_planted.py [-v]

What the script refuses as a work directory, which defects it knows, and
what it counts as "a seed shows the defect". Nothing is built and no fuzzer
runs: the repositories are small ones made here. Needs git; POSIX only.
"""
import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fuzz_planted  # noqa: E402
import mutation  # noqa: E402

ROOT = os.path.dirname(HERE)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as file:
        file.write(text)


def refused(function, *arguments):
    """The exit status with which `function` gives up, or None if it does not."""
    try:
        with contextlib.redirect_stderr(io.StringIO()):
            function(*arguments)
    except SystemExit as stop:
        return stop.code
    return None


class WorkDirectory(unittest.TestCase):
    """claim(): the directory in which the script deletes and overwrites."""

    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory()
        self.addCleanup(self.scratch.cleanup)
        self.base = os.path.realpath(self.scratch.name)
        self.root = os.path.join(self.base, "outer", "repository")
        write(os.path.join(self.root, ".gitignore"), "/build*/\n")
        write(os.path.join(self.root, "src", "file.cpp"), "int x;\n")
        subprocess.run(["git", "init", "-q", self.root], check=True)

    def test_the_repository_and_what_contains_it_are_refused(self):
        for work in (self.root, os.path.join(self.base, "outer"), self.base):
            self.assertEqual(refused(fuzz_planted.claim, work, self.root), 2, work)
        self.assertFalse(os.path.exists(os.path.join(self.root, fuzz_planted.MARKER)))

    def test_a_directory_inside_that_git_does_not_ignore_is_refused(self):
        # sync() would copy the copy: `git ls-files --others` lists its files.
        for work in (os.path.join(self.root, "planted"), os.path.join(self.root, "src", "work")):
            self.assertEqual(refused(fuzz_planted.claim, work, self.root), 2, work)
            self.assertFalse(os.path.exists(work), "a refused directory was made")

    def test_a_directory_inside_that_git_ignores_is_taken(self):
        work = os.path.join(self.root, "build-planted")
        self.assertEqual(fuzz_planted.claim(work, self.root), work)
        self.assertTrue(os.path.isfile(os.path.join(work, fuzz_planted.MARKER)))

    def test_a_new_an_empty_and_an_own_directory_are_taken(self):
        new = os.path.join(self.base, "new")
        self.assertEqual(fuzz_planted.claim(new, self.root), new)
        # Its own, with files in it.
        write(os.path.join(new, "logs", "one.log"), "x\n")
        self.assertEqual(fuzz_planted.claim(new, self.root), new)
        empty = os.path.join(self.base, "empty")
        os.makedirs(empty)
        self.assertEqual(fuzz_planted.claim(empty, self.root), empty)

    def test_a_directory_with_files_of_someone_else_is_refused(self):
        foreign = os.path.join(self.base, "foreign")
        write(os.path.join(foreign, "notes.txt"), "keep me\n")
        self.assertEqual(refused(fuzz_planted.claim, foreign, self.root), 2)
        self.assertEqual(os.listdir(foreign), ["notes.txt"])
        file = os.path.join(self.base, "a-file")
        write(file, "x\n")
        self.assertEqual(refused(fuzz_planted.claim, file, self.root), 2)


class PlantedList(unittest.TestCase):
    """tools/fuzz_planted.json next to tools/mutants.json."""

    def test_the_checked_in_list_has_the_six_later_bounds(self):
        planted = fuzz_planted.load_planted()
        ids = [entry["id"] for entry in planted]
        self.assertEqual(len(ids), len(set(ids)))
        for predicate in ("orient3d", "incircle", "insphere"):
            for stage in "BC":
                self.assertIn(f"bound.{predicate}.{stage}.1024th", ids)
        # The mutants of the mutation harness come first, all of them.
        mutants = [mutant["id"] for mutant in mutation.load_mutants(ROOT)["mutants"]]
        self.assertEqual(ids[:len(mutants)], mutants)

    def test_every_defect_of_the_list_applies_to_the_source(self):
        # Each edit is found exactly once in the tree as it is (mutate()
        # raises otherwise) and changes it: a defect that no longer applies
        # after a change to the library is noticed here, not on a runner.
        with open(os.path.join(ROOT, fuzz_planted.PLANTED_FILE), encoding="utf-8") as file:
            own = json.load(file)["planted"]
        self.assertEqual(len(own), 6)

        def read(file):
            return mutation.read_text(os.path.join(ROOT, file))

        for entry in own:
            mutated = mutation.mutate(entry, read)
            self.assertEqual(list(mutated), ["src/predicates.cpp"], entry["id"])
            self.assertNotEqual(mutated["src/predicates.cpp"], read("src/predicates.cpp"))

    def lists(self, planted):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        edit = {"file": "src/a.cpp", "find": "a", "replace": "b"}
        write(os.path.join(scratch.name, "tools", "mutants.json"), json.dumps({
            "groups": [{"id": "g", "title": "G"}],
            "mutants": [{"id": "one", "group": "g", "description": "d", "edits": [edit]}]}))
        write(os.path.join(scratch.name, fuzz_planted.PLANTED_FILE),
              json.dumps({"planted": planted}))
        return scratch.name, edit

    def test_an_entry_is_appended_to_the_mutants(self):
        root, edit = self.lists([])
        write(os.path.join(root, fuzz_planted.PLANTED_FILE), json.dumps(
            {"note": "n", "planted": [{"id": "two", "description": "d", "edits": [edit]}]}))
        self.assertEqual([entry["id"] for entry in fuzz_planted.load_planted(root)],
                         ["one", "two"])

    def test_a_malformed_list_is_refused(self):
        root, edit = self.lists([])
        same = dict(edit, replace="a")
        for planted in ([{"id": "one", "description": "d", "edits": [edit]}],   # id of a mutant
                        [{"id": "two", "description": "d", "edits": [edit]}] * 2,
                        [{"id": "two", "edits": [edit]}],
                        [{"id": "two", "description": "d", "edits": []}],
                        [{"id": "two", "description": "d", "edits": [same]}],
                        [{"id": "two", "description": "d", "edits": [edit], "group": "g"}],
                        [{"id": "t w o", "description": "d", "edits": [edit]}]):
            write(os.path.join(root, fuzz_planted.PLANTED_FILE), json.dumps({"planted": planted}))
            self.assertEqual(refused(fuzz_planted.load_planted, root), 1, planted)


class RequiredViolation(unittest.TestCase):
    """--require-violation: which records count as "a seed shows the defect"."""

    @staticmethod
    def record(name, fails, violating, found):
        return {"id": name, "replay": {"fails": fails, "seeds": 202, "violating": violating,
                                       "found": found}, "empty": [], "seeds": []}

    def test_only_a_seed_that_fails_counts(self):
        records = [
            self.record(fuzz_planted.UNMUTATED, False, 0, None),
            self.record("wrong-sign", True, 3, "WRONG SIGN: the library's value does not have "
                        "the exact sign"),
            self.record("passes", False, 0, None),
            self.record("route-gate-only", True, 0, "NO SEED TAKES THE ROUTE: insphere, C"),
            self.record("sanitizer", True, 0, "ERROR: AddressSanitizer: stack-buffer-overflow"),
            self.record("undefined", True, 0, "integer_stage.h:1:2: runtime error: shift"),
            {"id": "not-built", "error": "does not compile: x"},
        ]
        self.assertEqual(fuzz_planted.unseen_by_the_seeds(records),
                         ["passes", "route-gate-only", "not-built"])


if __name__ == "__main__":
    unittest.main()
