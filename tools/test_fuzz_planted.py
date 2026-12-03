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
    """The defects the script can plant: the mutants of tools/mutants.json.

    That each of them applies to the source is checked by `tools/mutation.py
    verify` (the test mutation.harness), not here: this test also runs on a
    copy of the tree in which the mutation harness has planted a mutant, and
    there the source is not the one the list is written for."""

    def lists(self, *ids):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        edit = {"file": "src/a.cpp", "find": "a", "replace": "b"}
        write(os.path.join(scratch.name, "tools", "mutants.json"), json.dumps({
            "groups": [{"id": "g", "title": "G"}],
            "mutants": [{"id": name, "group": "g", "description": "d", "edits": [edit]}
                        for name in ids]}))
        return scratch.name

    def test_the_defects_are_the_mutants_of_the_mutation_harness(self):
        planted = fuzz_planted.load_planted()
        self.assertEqual(planted, mutation.load_mutants(ROOT)["mutants"])
        root = self.lists("one", *fuzz_planted.LATER_BOUNDS, "two")
        self.assertEqual([entry["id"] for entry in fuzz_planted.load_planted(root)],
                         ["one", *fuzz_planted.LATER_BOUNDS, "two"])

    def test_the_six_later_bounds_are_in_the_list(self):
        # --later-bounds names them, the workflow requires a seed for each,
        # and the seed corpus has one for each.
        self.assertEqual(sorted(fuzz_planted.LATER_BOUNDS),
                         sorted(f"bound.{predicate}.{stage}.1024th"
                                for predicate in ("orient3d", "incircle", "insphere")
                                for stage in "BC"))
        mutants = {mutant["id"]: mutant for mutant in fuzz_planted.load_planted()}
        seeds = os.listdir(os.path.join(ROOT, fuzz_planted.SEEDS))
        for name in fuzz_planted.LATER_BOUNDS:
            self.assertIn(name, mutants)
            # Each is one edit of the line that computes the bound, in the
            # library's source.
            self.assertEqual([edit["file"] for edit in mutants[name]["edits"]],
                             ["src/predicates.cpp"], name)
            self.assertIn("0x1p-10 * (", mutants[name]["edits"][0]["replace"], name)
            _, predicate, stage, _ = name.split(".")
            seed = f"{predicate}-wrong-estimate-in-{stage.lower()}"
            self.assertTrue(any(file.startswith(seed) for file in seeds), seed)

    def test_a_list_without_one_of_the_six_is_refused(self):
        for left_out in fuzz_planted.LATER_BOUNDS:
            root = self.lists("one", *(name for name in fuzz_planted.LATER_BOUNDS
                                       if name != left_out))
            self.assertEqual(refused(fuzz_planted.load_planted, root), 1, left_out)

    def test_a_malformed_list_is_refused(self):
        root = self.lists(*fuzz_planted.LATER_BOUNDS)
        self.assertIsNone(refused(fuzz_planted.load_planted, root))
        root = self.lists(*fuzz_planted.LATER_BOUNDS, "t w o")
        self.assertEqual(refused(fuzz_planted.load_planted, root), 1)
        root = self.lists(*fuzz_planted.LATER_BOUNDS, "two", "two")
        self.assertEqual(refused(fuzz_planted.load_planted, root), 1)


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
            # Seeds violated the property, then a sanitizer stopped the replay
            # before it had counted them (what `wide.32-limbs` does).
            self.record("violation-then-sanitizer", True, 0, "ROUTE NOT ALLOWED for this input"),
            self.record("unknown-stop", True, 0, "stopped without a message that is known"),
            self.record("corpus-too-large", True, 0,
                        "THE SEED CORPUS IS TOO LARGE: at most 256 files and 102400 bytes"),
            {"id": "not-built", "error": "does not compile: x"},
        ]
        self.assertEqual(fuzz_planted.unseen_by_the_seeds(records),
                         ["passes", "route-gate-only", "unknown-stop", "corpus-too-large",
                          "not-built"])

    def test_the_messages_about_the_corpus_are_the_ones_of_the_replay(self):
        # unseen_by_the_seeds() tells them by how they begin: the driver must
        # still print them that way.
        with open(os.path.join(ROOT, "tests", "fuzz", "fuzz_replay.cpp"), encoding="utf-8") as file:
            driver = file.read()
        for message in ("NO SEED TAKES THE ROUTE", "NO SEED on which", "NO SEED that the guard",
                        "NO SEED of any predicate", "NO SEED NEEDS", "NOT IN NORMAL FORM",
                        "THE SAME CALL AS ANOTHER SEED", "THE SEED CORPUS IS TOO LARGE"):
            self.assertIn('"' + message, driver)
            self.assertTrue(message.startswith(fuzz_planted.ABOUT_THE_CORPUS), message)


if __name__ == "__main__":
    unittest.main()
