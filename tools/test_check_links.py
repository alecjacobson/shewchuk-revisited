#!/usr/bin/env python3
"""tools/check_links.py on pages whose answer is known (ctest: docs.links_tool).

The check of the committed pages (docs.links) passes as long as every link
leads somewhere, and says nothing about whether it would notice one that
does not. Here it reads made-up trees with one thing wrong each, and must
report that thing and nothing else; and it makes the anchors of headings of
this repository whose anchors GitHub made, and must make the same.

Writes its trees into a temporary directory. No network.
"""

import os
import sys
import tempfile
import unittest
import unittest.mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import check_links  # noqa: E402

# Headings of the pages of this repository, as they are written, and the
# anchors that GitHub gave them (read in GitHub's rendering of the commit
# 294a26d, where the anchor of a heading is the id of the element behind it
# without "user-content-"; all 261 headings of the fifteen pages of that
# commit were compared with what the tool makes, and these are the ones
# whose anchor is more than the words in lower case with hyphens between
# them).
GITHUB = [
    ("# shewchuk-revisited", "shewchuk-revisited"),
    ("#### When `library.row_alignment` fails", "when-libraryrow_alignment-fails"),
    ("### x86-64-v3", "x86-64-v3"),
    ("### A static library, and position-independent code",
     "a-static-library-and-position-independent-code"),
    ("### The check: `shewchuk_fp_environment()`", "the-check-shewchuk_fp_environment"),
    ("### Callers' flags and link-time optimization", "callers-flags-and-link-time-optimization"),
    ("## The two return-value contracts", "the-two-return-value-contracts"),
    ("### Integer stage: copies of a wide-tier integer, labels and statistics",
     "integer-stage-copies-of-a-wide-tier-integer-labels-and-statistics"),
    ("## 5. The floating-point domain", "5-the-floating-point-domain"),
    ("### `shewchuk_fp_environment()` on these targets",
     "shewchuk_fp_environment-on-these-targets"),
    ("### A consumer's flags in front of the project's options",
     "a-consumers-flags-in-front-of-the-projects-options"),
    ("## Supported, refused and unsupported build configurations",
     "supported-refused-and-unsupported-build-configurations"),
    ("### orient3d, incircle, insphere", "orient3d-incircle-insphere"),
]


class Tree:
    """A directory of made-up pages."""

    def __init__(self, files):
        self.directory = tempfile.TemporaryDirectory()
        self.root = self.directory.name
        for name, text in files.items():
            path = os.path.join(self.root, *name.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as file:
                file.write(text)

    def problems(self):
        return check_links.link_problems(self.root)

    def close(self):
        self.directory.cleanup()


class Anchors(unittest.TestCase):
    def test_the_anchors_are_those_that_github_made(self):
        for heading, anchor in GITHUB:
            with self.subTest(heading=heading):
                self.assertEqual(check_links.headings(heading), [(1, unittest.mock.ANY, anchor)])

    def test_a_second_heading_of_the_same_text_gets_a_number(self):
        # docs/benchmarking.md has "## x86-64" and, further down, "#### x86-64":
        # GitHub made "x86-64" and "x86-64-1" of them.
        text = "## x86-64\n\ntext\n\n#### x86-64\n\n## x86-64\n"
        self.assertEqual([anchor for _, _, anchor in check_links.headings(text)],
                         ["x86-64", "x86-64-1", "x86-64-2"])

    def test_what_is_not_a_heading(self):
        text = "\n".join([
            "# One",
            "```sh",
            "# a comment of a shell script",
            "```",
            "<!--",
            "# In a comment",
            "-->",
            "",
            "    # in an indented code block",
            "",
            "#no space behind the mark",
            "####### seven marks",
            "## Two ##",
        ])
        self.assertEqual([(title, anchor) for _, title, anchor in check_links.headings(text)],
                         [("One", "one"), ("Two", "two")])

    def test_the_shown_text_of_a_heading(self):
        for source, shown in [
                ("The `a_b` of **it** and *that*", "The a_b of it and that"),
                ("A [link](other.md#there) and a tail", "A link and a tail"),
                ("snake_case stays, _this_ does not", "snake_case stays, this does not"),
                ("An entity: &amp; and \\*", "An entity: & and *"),
                ("`x < y`", "x < y")]:
            with self.subTest(source=source):
                self.assertEqual(check_links.shown_text(source), shown)

    def test_an_element_with_an_id_is_an_anchor(self):
        text = '# Page\n\n<a id="here"></a>\n\n<p name="there">text</p>\n\n`<a id="not">`\n'
        self.assertEqual(check_links.anchors(text), {"page", "here", "there"})


class Links(unittest.TestCase):
    def test_the_links_that_are_read(self):
        text = "\n".join([
            "A [link](one.md) and [another one, on",                              # 1
            "two lines](two.md#part \"a title\"), and an ![image](img/a.svg).",   # 2
            "",
            "[with [brackets] in it](three.md) <https://example.org/not-read>",  # 4
            "`[in a code span](no.md)` and a span over a line break: `[still",   # 5
            "a span](no.md)`.",
            "",
            "```",
            "[in a code block](no.md)",
            "```",
            "<!-- [in a comment](no.md) -->",
            "[label]: four.md",                                                   # 12
            '<a href="five.md#x">five</a> <img src="img/b.svg">',                 # 13
            '<source srcset="img/c.svg 2x, img/d.svg" width="1">',               # 14
            "[parentheses](six(1).md)",                                           # 15
        ])
        self.assertEqual(check_links.links(text), [
            (1, "one.md"), (2, "two.md#part"), (2, "img/a.svg"), (4, "three.md"),
            (12, "four.md"), (13, "five.md#x"), (13, "img/b.svg"), (14, "img/c.svg"),
            (14, "img/d.svg"), (15, "six(1).md")])

    def test_a_tree_whose_links_all_lead_somewhere(self):
        tree = Tree({
            "README.md": "# Top\n\n[the page](docs/page.md#a-section), [itself](#top), "
                         "[a file](src/code.cpp#L2), [a directory](docs), "
                         "[elsewhere](https://example.org/x#y), "
                         "[without a scheme](//example.org/z)\n",
            "docs/page.md": "# Page\n\n## A section\n\n[up](../README.md#top), "
                            "[from the root](/docs/page.md), [here](page.md#page)\n",
            "src/code.cpp": "one\ntwo\n",
        })
        problems, counts = tree.problems()
        tree.close()
        self.assertEqual(problems, [])
        self.assertEqual(counts, {"pages": 2, "links": 9, "sections": 1, "files": 6,
                                  "file sections": 4, "elsewhere": 2})

    def one_problem(self, files, *words):
        tree = Tree(files)
        problems, _ = tree.problems()
        tree.close()
        self.assertEqual(len(problems), 1, problems)
        for word in words:
            self.assertIn(word, problems[0])

    def test_a_file_that_is_not_there(self):
        self.one_problem({"README.md": "# Top\n\n[gone](docs/gone.md)\n"},
                         "README.md:3:", "docs/gone.md", "does not have")

    def test_a_section_that_the_other_page_does_not_have(self):
        self.one_problem({"README.md": "# Top\n\n[there](docs/page.md#the-proof-gates)\n",
                          "docs/page.md": "# Page\n\n## The proof gate\n"},
                         "README.md:3:", "docs/page.md", "the-proof-gates")

    def test_a_section_that_the_page_itself_does_not_have(self):
        self.one_problem({"README.md": "# Top\n\n## Part one\n\n[there](#part-two)\n"},
                         "README.md:5:", "part-two")

    def test_a_heading_in_a_code_block_is_no_section(self):
        self.one_problem({"README.md": "# Top\n\n```\n## Part\n```\n\n[there](#part)\n"},
                         "README.md:7:", "\"part\"")

    def test_the_number_of_a_second_heading_counts(self):
        page = "# Top\n\n## Part\n\n## Part\n\n[a](#part) [b](#part-1) [c](#part-2)\n"
        self.one_problem({"README.md": page}, "README.md:7:", "part-2")

    def test_a_link_out_of_the_repository(self):
        self.one_problem({"README.md": "# Top\n\n[out](../elsewhere.md)\n"},
                         "README.md:3:", "out of the repository")

    def test_another_spelling_of_a_file(self):
        self.one_problem({"README.md": "# Top\n\n[page](docs/Page.md)\n",
                          "docs/page.md": "# Page\n"},
                         "README.md:3:", "docs/Page.md")

    def test_a_fragment_on_a_file_without_headings(self):
        self.one_problem({"README.md": "# Top\n\n[code](code.cpp#the-function)\n",
                          "code.cpp": "one\n"},
                         "README.md:3:", "not a Markdown file")

    def test_a_line_that_the_file_does_not_have(self):
        self.one_problem({"README.md": "# Top\n\n[code](code.cpp#L3)\n", "code.cpp": "one\ntwo\n"},
                         "README.md:3:", "it has 2")

    def test_an_address_in_an_html_tag(self):
        self.one_problem({"README.md": '# Top\n\n<img src="img/figure.svg" alt="a figure">\n'},
                         "README.md:3:", "img/figure.svg")

    def test_a_file_that_git_does_not_track(self):
        # In a git work tree a file counts only if git tracks it: a page that
        # is on the disk of whoever writes and not in the repository is not
        # there for a reader.
        import shutil
        import subprocess
        if shutil.which("git") is None:
            self.skipTest("no git")
        tree = Tree({"README.md": "# Top\n\n[notes](notes.md) [page](page.md)\n",
                     "page.md": "# Page\n", "notes.md": "# Notes\n"})
        quiet = {"stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL, "check": True}
        subprocess.run(["git", "-C", tree.root, "init", "-q"], **quiet)
        subprocess.run(["git", "-C", tree.root, "add", "README.md", "page.md"], **quiet)
        problems, counts = tree.problems()
        tree.close()
        self.assertEqual(counts["pages"], 2)
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("notes.md", problems[0])
        self.assertIn("does not track", problems[0])


class Committed(unittest.TestCase):
    def test_every_link_of_the_committed_pages_leads_somewhere(self):
        problems, counts = check_links.link_problems(check_links.ROOT)
        self.assertEqual(problems, [])
        self.assertGreater(counts["pages"], 10)
        self.assertGreater(counts["sections"], 100)
        self.assertGreater(counts["file sections"], 50)


if __name__ == "__main__":
    unittest.main()
