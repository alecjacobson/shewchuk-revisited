#!/usr/bin/env python3
"""tools/check_release.py on trees whose answer is known (ctest: release.tool).

The checks of the committed tree (release.version, release.notes) pass as
long as every place has the version of the project() line and the notes
name what is there, and say nothing about whether they would notice a place
that fell behind. Here the tool reads a made-up tree that is right, of the
version 2.3.4, and copies of it with one thing wrong each, and must report
that thing; and the step that asks GitHub is given answers of its own.

Writes its trees into a temporary directory. No network.
"""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import check_release  # noqa: E402

TABLE = """<!-- version-requests:begin -->
| Request | Answer |
|---|---|
| `find_package(shewchuk_revisited CONFIG)` | found |
| `find_package(shewchuk_revisited 2 CONFIG)` | found |
| `find_package(shewchuk_revisited 2.3 CONFIG)` | found. What a consumer writes |
| `find_package(shewchuk_revisited 2.3.4 CONFIG)` | found |
| `find_package(shewchuk_revisited 2.3.4 EXACT CONFIG)` | found |
| `find_package(shewchuk_revisited 2.3...<3 CONFIG)` | found |
| `find_package(shewchuk_revisited 2.4 CONFIG)` | refused: not out |
| `find_package(shewchuk_revisited 3 CONFIG)` | refused |
| `find_package(shewchuk_revisited 2.3 EXACT CONFIG)` | refused |
| `find_package(shewchuk_revisited 2.3...3 CONFIG)` | refused |
| `find_package(shewchuk_revisited 1 CONFIG)` | refused |
<!-- version-requests:end -->
"""

RIGHT = {
    "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\n"
                      "# project(shewchuk_revisited VERSION 9.9.9) in a comment is no command\n"
                      "project(shewchuk_revisited VERSION 2.3.4 LANGUAGES C CXX)\n",
    "cmake/InstallPackage.cmake": "write_basic_package_version_file(file\n"
                                  "  VERSION \"${PROJECT_VERSION}\" COMPATIBILITY "
                                  "SameMajorVersion)\n",
    "README.md": "# The project\n\nThis is version 2.3.4.\n\n```cmake\n"
                 "FetchContent_Declare(shewchuk_revisited\n"
                 "  GIT_REPOSITORY https://github.com/an-owner/a-repository.git\n"
                 "  GIT_TAG v2.3.4)\n"
                 "find_package(shewchuk_revisited 2.3 CONFIG REQUIRED)\n```\n\n"
                 "Built with CMake 3.20 and tested with GCC 15.2 and clang 21.1.8.\n",
    "docs/building.md": "# Building\n\n" + TABLE,
    "docs/release-notes.md":
        "# shewchuk-revisited 2.3.4\n\n"
        "The functions are `shewchuk_orient2d()` and `shewchuk_fp_environment()`, in\n"
        "`<shewchuk/predicates.h>` (`src/predicates.cpp`, `src/`, `.github/workflows/ci.yml`);\n"
        "a coordinate that is\n"
        "not finite gives `SHEWCHUK_SIGN_NOT_FINITE`. Tested by `library.api`, by\n"
        "`library.fp_environment.round_up` and by `library.forced_stages.<predicate>`;\n"
        "`python3 tools/check.py` and `cmake --install` are commands, `-march=x86-64-v3`\n"
        "and `orient2d/mix_grid` are neither files nor tests.\n\n"
        "<!-- open-at-release:begin -->\n- #7: one thing. `#99` is in a code span.\n"
        "- #12: another.\n<!-- open-at-release:end -->\n\n#30 was closed long ago.\n",
    "include/shewchuk/predicates.h":
        "/* double shewchuk_in_a_comment(void); */\n#ifndef SHEWCHUK_PREDICATES_H\n"
        "#define SHEWCHUK_PREDICATES_H\ndouble shewchuk_orient2d(const double *pa);\n"
        "#define SHEWCHUK_SIGN_NOT_FINITE 2\nint shewchuk_fp_environment(void);\n"
        "namespace shewchuk {\ninline double orient2d(const double *pa);\n}\n#endif\n",
    "src/predicates.cpp": "// the library\n",
    ".github/workflows/ci.yml": "name: CI\n",
    ".hidden/file.txt": "not read\n",
    "tools/check.py": "# a tool\n",
    "cmake/Other.cmake": "# no test here\n",
    "tests/CMakeLists.txt":
        "shewchuk_add_test(library.api test_api)\n"
        "foreach(mode round_up round_down)\n"
        "  shewchuk_add_test(library.fp_environment.${mode} test_fp_environment ${mode})\n"
        "endforeach()\n"
        "foreach(predicate orient3d incircle)\n"
        "  add_test(NAME library.forced_stages.${predicate} COMMAND test ${predicate})\n"
        "endforeach()\n"
        "# shewchuk_add_test(library.in_a_comment x)\n",
}

FOUND = ["2", "2.3", "2.3.4", "2.3.4 EXACT", "2.3...<3"]
REFUSED = ["2.4", "3", "2.3 EXACT", "2.3...3", "1"]


class Tree:
    """A copy of the right tree with some files changed."""

    def __init__(self, changed=None):
        self.directory = tempfile.TemporaryDirectory()
        self.root = self.directory.name
        files = dict(RIGHT)
        files.update(changed or {})
        for name, text in files.items():
            if text is None:
                continue
            path = os.path.join(self.root, *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as file:
                file.write(text)

    def close(self):
        self.directory.cleanup()


def changed(name, old, new):
    """The right text of a file with one part replaced: {name: text}."""
    assert RIGHT[name].count(old) == 1, (name, old)
    return {name: RIGHT[name].replace(old, new)}


class Version(unittest.TestCase):
    def problems(self, files=None, **given):
        tree = Tree(files)
        problems, places = check_release.version_problems(tree.root, **given)
        tree.close()
        return problems, places

    def one_problem(self, files, *words, **given):
        problems, _ = self.problems(files, **given)
        self.assertEqual(len(problems), 1, problems)
        for word in words:
            self.assertIn(word, problems[0])

    def test_the_right_tree(self):
        problems, places = self.problems(version="2.3.4", found=FOUND, refused=REFUSED)
        self.assertEqual(problems, [])
        # The project() line, the sentence, the tag twice (GIT_TAG and the
        # tag as such), the request of the README, the ten versioned rows of
        # the table, and the title of the notes twice (as a place that names
        # the version, and as the title).
        self.assertEqual(len(places), 17, places)

    def test_the_requests_follow_the_version(self):
        self.assertEqual(check_release.requests("2.3.4"), (FOUND, REFUSED))
        self.assertEqual(check_release.requests("1.0.0"),
                         (["1", "1.0", "1.0.0", "1.0.0 EXACT", "1.0...<2"],
                          ["1.1", "2", "1.0 EXACT", "1.0...2", "0"]))
        self.assertEqual(check_release.requests("10.19.0")[1][:2], ["10.20", "11"])
        # No major version stands in front of 0.
        self.assertEqual(check_release.requests("0.4.1"),
                         (["0", "0.4", "0.4.1", "0.4.1 EXACT", "0.4...<1"],
                          ["0.5", "1", "0.4 EXACT", "0.4...1"]))

    def test_a_version_that_cmake_has_otherwise(self):
        self.one_problem(None, "2.3.4", "CMake has 2.3.5", version="2.3.5")

    def test_requests_that_the_package_test_makes_otherwise(self):
        self.one_problem(None, "must be refused", "2.4, 3", refused=["2.4", "3"])

    def test_the_tag_of_the_readme_is_a_branch(self):
        self.one_problem(changed("README.md", "GIT_TAG v2.3.4", "GIT_TAG main"),
                         "README.md:8:", "GIT_TAG main", "v2.3.4")

    def test_the_tag_of_the_readme_is_of_the_last_version(self):
        # Two findings on one line: what stands behind GIT_TAG, and the tag as such.
        problems, _ = self.problems(changed("README.md", "GIT_TAG v2.3.4", "GIT_TAG v2.3.3"))
        self.assertEqual(len(problems), 2, problems)
        self.assertTrue(all("README.md:8:" in problem and "v2.3.3" in problem
                            for problem in problems))

    def test_the_readme_without_a_tag(self):
        self.one_problem(changed("README.md", "  GIT_TAG v2.3.4)\n", ")\n"),
                         "README.md", "no GIT_TAG")

    def test_a_sentence_with_the_last_version(self):
        self.one_problem(changed("README.md", "This is version 2.3.4.", "This is version 2.3.3."),
                         "README.md:3:", "version 2.3.3")

    def test_a_request_of_the_readme_that_the_package_test_does_not_make(self):
        self.one_problem(changed("README.md", "find_package(shewchuk_revisited 2.3 CONFIG",
                                 "find_package(shewchuk_revisited 2.2 CONFIG"),
                         "README.md:9:", "2.2", "no request that library.package makes")

    def test_a_request_outside_the_table_that_the_package_refuses(self):
        # A request of library.package, and one that the package must refuse:
        # the next major version, and an exact request with two numbers. In
        # the README, in the notes, and on the page of the table outside it.
        self.one_problem(changed("README.md", "find_package(shewchuk_revisited 2.3 CONFIG",
                                 "find_package(shewchuk_revisited 3 CONFIG"),
                         "README.md:9:", "find_package(shewchuk_revisited 3 ...)", "refuses",
                         "outside the table")
        self.one_problem(changed("README.md", "find_package(shewchuk_revisited 2.3 CONFIG",
                                 "find_package(shewchuk_revisited 2.3 EXACT CONFIG"),
                         "README.md:9:", "2.3 EXACT", "refuses")
        shown = "\nA consumer writes `find_package(shewchuk_revisited 2.4 CONFIG REQUIRED)`.\n"
        self.one_problem({"docs/release-notes.md": RIGHT["docs/release-notes.md"] + shown},
                         "docs/release-notes.md", "2.4", "refuses")
        self.one_problem({"docs/building.md": RIGHT["docs/building.md"] + shown},
                         "docs/building.md:19:", "2.4", "refuses")
        # A request that is found may stand anywhere.
        found = shown.replace("2.4", "2.3...<3")
        problems, _ = self.problems({"docs/building.md": RIGHT["docs/building.md"] + found,
                                     "docs/release-notes.md": RIGHT["docs/release-notes.md"]
                                     + found})
        self.assertEqual(problems, [])

    def test_the_title_of_the_notes(self):
        # The title is asked for twice: as a place that names a version, and as the title.
        problems, _ = self.problems(changed("docs/release-notes.md", "# shewchuk-revisited 2.3.4",
                                            "# shewchuk-revisited 2.3.3"))
        self.assertEqual(len(problems), 2, problems)
        self.assertTrue(any("its title" in problem for problem in problems))

    def test_an_older_tag_in_the_notes_and_elsewhere(self):
        older = "\nSince v2.3.3 nothing was taken away.\n"
        notes = RIGHT["docs/release-notes.md"]
        problems, _ = self.problems({"docs/release-notes.md": notes + older})
        self.assertEqual(problems, [])
        self.one_problem({"docs/building.md": RIGHT["docs/building.md"] + older},
                         "docs/building.md", "v2.3.3")
        self.one_problem({"docs/release-notes.md": RIGHT["docs/release-notes.md"]
                          + "\nUntil v2.4.0 is out.\n"}, "docs/release-notes.md", "v2.4.0")
        # In a code span too, and only directly behind the word: a sentence
        # of the notes that names the tag of the release itself, and fell
        # behind, is not a sentence about what changed since.
        problems, _ = self.problems({"docs/release-notes.md": notes
                                     + "\nNothing was taken away since `v2.3.3`.\n"})
        self.assertEqual(problems, [])
        for stale in ("\nChecked in the repository at the tag `v2.3.3`.\n",
                      "\nSince then, `FetchContent` at the tag v2.3.3.\n"):
            self.one_problem({"docs/release-notes.md": notes + stale},
                             "docs/release-notes.md:18:", "v2.3.3", "\"since\"")

    def test_a_row_of_the_table_with_the_other_answer(self):
        self.one_problem(changed("docs/building.md", "2.4 CONFIG)` | refused: not out",
                                 "2.4 CONFIG)` | found"),
                         "docs/building.md:12:", "says \"found\" for \"2.4\"", "\"refused\"")

    def test_a_row_of_the_table_that_is_missing(self):
        row = "| `find_package(shewchuk_revisited 2.3...3 CONFIG)` | refused |\n"
        self.one_problem(changed("docs/building.md", row, ""), "no row for \"2.3...3\"")

    def test_the_row_without_a_version_is_missing(self):
        self.one_problem(changed("docs/building.md",
                                 "| `find_package(shewchuk_revisited CONFIG)` | found |\n", ""),
                         "no row for \"no version\"")

    def test_a_table_of_the_last_version(self):
        # Every row that names a number of the old version is a finding: as a
        # request that the package test does not make, and as a row too many;
        # and the rows of the new version are missing.
        old = (RIGHT["docs/building.md"].replace("2.3.4", "2.3.3"))
        problems, _ = self.problems({"docs/building.md": old})
        self.assertGreaterEqual(len(problems), 4, problems)
        self.assertTrue(any("no row for \"2.3.4\"" in problem for problem in problems))
        self.assertTrue(any("2.3.3" in problem and "does not ask" in problem
                            for problem in problems))

    def test_no_table(self):
        self.one_problem({"docs/building.md": "# Building\n"}, "no table of requests")

    def test_the_version_as_a_number_in_a_cmake_file(self):
        self.one_problem(changed("cmake/InstallPackage.cmake", "\"${PROJECT_VERSION}\"", "2.3.4"),
                         "cmake/InstallPackage.cmake:2:", "written as a number")

    def test_the_version_as_a_number_in_a_public_header(self):
        self.one_problem({"include/shewchuk/predicates.h": RIGHT["include/shewchuk/predicates.h"]
                          + "#define SHEWCHUK_VERSION \"2.3.4\"\n"},
                         "include/shewchuk/predicates.h", "written as a number")

    def test_a_project_without_a_version(self):
        self.one_problem(changed("CMakeLists.txt", " VERSION 2.3.4", ""), "names no VERSION")

    def test_a_version_of_two_numbers(self):
        self.one_problem(changed("CMakeLists.txt", "VERSION 2.3.4", "VERSION 2.3"),
                         "not three numbers")

    def test_numbers_that_are_no_version_of_the_project(self):
        # Versions of other programs, a target, an address: none is a finding.
        more = ("\nGCC 15.2.0, clang 21.1.8, Emscripten 3.1.69, `-march=x86-64-v3`, "
                "https://example.org/v2/1.2.3/, CGAL release 6.2.1, 10.0.0.1.\n")
        problems, _ = self.problems({"README.md": RIGHT["README.md"] + more})
        self.assertEqual(problems, [])


class Notes(unittest.TestCase):
    def problems(self, files=None):
        tree = Tree(files)
        problems, checked = check_release.notes_problems(tree.root)
        tree.close()
        return problems, checked

    def one_problem(self, files, *words):
        problems, _ = self.problems(files)
        self.assertEqual(len(problems), 1, problems)
        for word in words:
            self.assertIn(word, problems[0])

    def test_the_right_tree(self):
        problems, checked = self.problems()
        self.assertEqual(problems, [])
        self.assertEqual(checked["open"], [7, 12])
        self.assertEqual(sorted(checked["paths"]),
                         [".github/workflows/ci.yml", "<shewchuk/predicates.h>", "src/",
                          "src/predicates.cpp", "tools/check.py"])
        self.assertEqual(sorted(checked["tests"]),
                         ["library.api", "library.forced_stages.<predicate>",
                          "library.fp_environment.round_up"])
        self.assertEqual(sorted(checked["functions"]),
                         ["shewchuk_fp_environment()", "shewchuk_orient2d()"])
        self.assertEqual(checked["macros"], ["SHEWCHUK_SIGN_NOT_FINITE"])

    def test_a_title_of_the_last_version(self):
        self.one_problem(changed("docs/release-notes.md", "# shewchuk-revisited 2.3.4",
                                 "# shewchuk-revisited 2.3.3"), "its title", "2.3.4")

    def test_a_file_that_is_not_there(self):
        self.one_problem(changed("docs/release-notes.md", "`src/predicates.cpp`",
                                 "`src/predicate.cpp`"), "`src/predicate.cpp`", "not in the")

    def test_a_file_in_a_command_that_is_not_there(self):
        self.one_problem(changed("docs/release-notes.md", "`python3 tools/check.py`",
                                 "`python3 tools/checks.py`"), "tools/checks.py", "not in the")

    def test_a_header_that_is_not_there(self):
        self.one_problem(changed("docs/release-notes.md", "`<shewchuk/predicates.h>`",
                                 "`<shewchuk/predicates_1996.h>`"),
                         "include/shewchuk/predicates_1996.h")

    def test_a_test_that_is_not_registered(self):
        self.one_problem(changed("docs/release-notes.md", "`library.api`", "`library.abi`"),
                         "`library.abi`", "registers")

    def test_a_test_that_only_a_comment_registers(self):
        self.one_problem(changed("docs/release-notes.md", "`library.api`",
                                 "`library.in_a_comment`"), "`library.in_a_comment`")

    def test_a_family_of_tests_that_is_not_registered(self):
        self.one_problem(changed("docs/release-notes.md", "`library.forced_stages.<predicate>`",
                                 "`library.forced_stage.<predicate>`"),
                         "`library.forced_stage.<predicate>`")

    def test_a_function_that_the_header_does_not_declare(self):
        # In a comment of the header it is not declared.
        self.one_problem({"docs/release-notes.md": RIGHT["docs/release-notes.md"]
                          + "\nAnd `shewchuk_in_a_comment()`.\n"},
                         "`shewchuk_in_a_comment()`", "declares no such function")

    def test_a_function_of_the_header_that_the_notes_do_not_name(self):
        self.one_problem({"include/shewchuk/predicates.h":
                          RIGHT["include/shewchuk/predicates.h"].replace(
                              "namespace shewchuk",
                              "int shewchuk_orient2d_sign(const double *pa);\nnamespace shewchuk")},
                         "shewchuk_orient2d_sign", "do not name")

    def test_a_macro_that_the_header_does_not_define(self):
        self.one_problem(changed("docs/release-notes.md", "`SHEWCHUK_SIGN_NOT_FINITE`",
                                 "`SHEWCHUK_SIGN_UNKNOWN`"), "`SHEWCHUK_SIGN_UNKNOWN`", "macro")

    def test_nothing_named_as_open(self):
        self.one_problem(changed("docs/release-notes.md", "- #7: one thing. `#99` is in a code "
                                 "span.\n- #12: another.\n", "Nothing.\n"),
                         "nothing is named as open")

    def test_a_part_that_does_not_end(self):
        self.one_problem(changed("docs/release-notes.md", "<!-- open-at-release:end -->\n", ""),
                         "do not stand in pairs")


class Online(unittest.TestCase):
    """What the step that asks GitHub makes of its answers, with answers of this test's own."""

    def answer(self, states, more_open=()):
        asked = []

        def ask(path):
            asked.append(path)
            if "?" in path:
                issues = [{"number": number, "title": f"issue {number}"}
                          for number in (7, 12) + tuple(more_open)]
                issues.append({"number": 40, "title": "a pull request", "pull_request": {}})
                return issues
            number = int(path.rsplit("/", 1)[1])
            answer = {"state": states[number], "title": f"number {number}"}
            if number == 12:
                answer["pull_request"] = {}
            return answer

        tree = Tree()
        problems, lines = check_release.online_problems(tree.root, [7, 12], ask)
        tree.close()
        return problems, lines, asked

    def test_everything_named_as_open_is_open(self):
        problems, lines, asked = self.answer({7: "open", 12: "open"}, more_open=(30, 31))
        self.assertEqual(problems, [])
        self.assertEqual(asked[:2], ["repos/an-owner/a-repository/issues/7",
                                     "repos/an-owner/a-repository/issues/12"])
        self.assertIn("#7 (issue): open: number 7", lines)
        self.assertIn("#12 (pull request): open: number 12", lines)
        # Open and not named anywhere in the notes: 31. (30 is named, as
        # closed; 40 is a pull request.)
        self.assertEqual([line.strip() for line in lines if line.startswith("  ")],
                         ["#31: issue 31"])

    def test_one_that_is_closed(self):
        problems, _, _ = self.answer({7: "open", 12: "closed"})
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("the pull request #12 is named as open", problems[0])
        self.assertIn("closed", problems[0])

    def test_github_does_not_answer(self):
        def ask(path):
            raise RuntimeError("no network")

        tree = Tree()
        problems, _ = check_release.online_problems(tree.root, [7], ask)
        tree.close()
        self.assertEqual(len(problems), 2, problems)
        self.assertIn("#7: GitHub was not asked (no network)", problems[0])

    def test_a_readme_without_the_repository(self):
        tree = Tree(changed("README.md", "https://github.com/an-owner/a-repository.git",
                            "https://example.org/a-repository.git"))
        problems, _ = check_release.online_problems(tree.root, [7], lambda path: {})
        tree.close()
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("not known", problems[0])


class Committed(unittest.TestCase):
    def test_the_committed_tree_names_its_version_in_every_place(self):
        problems, places = check_release.version_problems(check_release.ROOT)
        self.assertEqual(problems, [])
        self.assertGreater(len(places), 10)

    def test_the_committed_notes_are_of_the_committed_tree(self):
        problems, checked = check_release.notes_problems(check_release.ROOT)
        self.assertEqual(problems, [])
        # The nine functions of the library.
        self.assertEqual(len(set(checked["functions"])), 9)
        self.assertGreater(len(checked["open"]), 5)


if __name__ == "__main__":
    unittest.main()
