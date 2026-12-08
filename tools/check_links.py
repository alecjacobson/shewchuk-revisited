#!/usr/bin/env python3
"""Every link of the documents leads somewhere (ctest: docs.links).

The Markdown files of the repository (README.md, CONTRIBUTING.md and the
pages of docs/) name each other, sections of each other and files of the
tree. This reads every one of them and requires of each link whose address
is not a place elsewhere (https:, mailto:, ...):

  - the file or the directory it names is in the repository: one that git
    tracks, with the letters as they are written (a file system that does
    not tell upper from lower case would find it under another spelling,
    and GitHub would not). In a tree that is not a git work tree, one that
    is there;
  - the address stays inside the repository;
  - a fragment behind a Markdown file, or alone ("#the-proof-gate"), is the
    anchor of a heading of that page as GitHub makes it, or the id or name
    of an HTML element of it;
  - a fragment behind another file is a line ("#L12", "#L12-L20") that the
    file has.

Links are those of the Markdown text ("[text](address)", also with the text
on several lines, and the definitions "[label]: address") and the
attributes href, src and srcset of HTML tags. Nothing in a code block, in a
code span or in a comment is a link or a heading. Which lines are a code
block is what rendered() of tools/test_figures.py says, which the test of
the figures reads the same pages with; a code span is read here, because it
may go over a line break, as a paragraph that is wrapped has them.

The anchor of a heading is made as GitHub's renderer makes it: the text of
the heading as it is shown (without the marks of code, emphasis and links),
in lower case, without every character that is not a letter, a digit, a
mark, a connecting punctuation ("_"), a hyphen or a space, and with a hyphen
for every space; a second heading of the same text gets "-1" behind it, a
third "-2". tools/test_check_links.py holds that against anchors that GitHub
made of headings of this repository.

Addresses elsewhere are counted and not asked: a test has no network.

    check_links.py [--root DIRECTORY] [--list] [PAGE ...]

Without pages: every Markdown file of the tree. Exit status 1 if a link
leads nowhere.
"""

import argparse
import html
import os
import re
import sys
import unicodedata
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from test_figures import (ELSEWHERE, attributes, blank, markdown_files,  # noqa: E402
                          rendered, tracked_files)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

HEADING = re.compile(r" {0,3}(#{1,6})(?:[ \t]+(.*?))?(?:[ \t]+#+)?[ \t]*$")
# "[text](address)" and "[text](address "title")". The text may have
# brackets in pairs and line breaks, the address parentheses in pairs.
INLINE = re.compile(
    r"\[(?:[^\[\]]|\[[^\[\]]*\])*\]"
    r"\(\s*(<[^<>\n]*>|[^()\s]*(?:\([^()\s]*\)[^()\s]*)*)"
    r"(?:\s+(?:\"[^\"]*\"|'[^']*'|\([^()]*\)))?\s*\)")
DEFINITION = re.compile(r"^ {0,3}\[[^\]\n]+\]:[ \t]*(<[^<>\n]*>|\S+)", re.M)
TAG = re.compile(r"<(a|img|source|link|area|video|audio|iframe)\b[^<>]*>", re.I)
ANCHOR_TAG = re.compile(r"<[A-Za-z][^<>]*\b(?:id|name)\s*=[^<>]*>")
# A code span: backticks, a text without a blank line in it, and as many
# backticks again.
CODE_SPAN = re.compile(r"(?<!`)(`+)(?!`)((?:(?!\n[ \t]*\n).)+?)(?<!`)\1(?!`)", re.S)
LINES = re.compile(r"L(\d+)(?:-L(\d+))?")


def shown_text(source):
    """The text of a heading as a page shows it, from its Markdown source.

    Code spans give their content as it stands. Outside them: a link gives
    its text, an image nothing, an HTML tag nothing, an entity its
    character, a backslash in front of a punctuation character that
    character; and the marks of emphasis go (an underscore inside a word is
    no such mark, and stays).
    """
    spans = []

    def keep(match):
        spans.append(match.group(2).strip() if match.group(2).strip() else match.group(2))
        return f"\0{len(spans) - 1}\0"

    text = re.sub(r"(`+)(.+?)\1(?!`)", keep, source)
    text = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", text)
    text = re.sub(r"\[((?:[^\[\]]|\[[^\[\]]*\])*)\]\([^)]*\)", r"\1", text)
    text = re.sub(r"</?[A-Za-z][^<>]*>", "", text)
    text = html.unescape(text)
    text = re.sub(r"(?<![A-Za-z0-9])(_{1,2})(?=\S)(.+?)(?<=\S)\1(?![A-Za-z0-9])", r"\2", text)
    text = re.sub(r"(\*{1,2})(?=\S)(.+?)(?<=\S)\1", r"\2", text)
    text = re.sub(r"\\([!-/:-@\[-`{-~])", r"\1", text)
    return re.sub(r"\0(\d+)\0", lambda match: spans[int(match.group(1))], text)


def slug(text):
    """The anchor that GitHub gives a heading with this shown text (without a number)."""
    kept = []
    for character in text.strip():
        if "A" <= character <= "Z":
            character = character.lower()
        category = unicodedata.category(character)
        if category[0] in "LM" or category in ("Nd", "Pc") or character in "- ":
            kept.append(character)
    return "".join(kept).replace(" ", "-")


def without_blocks(text):
    """A Markdown text without its comments and its code blocks; line numbers stay.

    The code spans are still in it: a heading needs the text of its own.
    """
    text = re.sub(r"<!--.*?-->", blank, text, flags=re.S)
    # rendered() makes a line of a code block an empty line, and leaves every
    # other line as long as it was.
    return "\n".join("" if written.strip() and not shown else written
                     for written, shown in zip(text.split("\n"), rendered(text).split("\n")))


def without_code(text):
    """The same without its code spans, also those that go over a line break."""
    return CODE_SPAN.sub(blank, without_blocks(text))


def headings(text):
    """[(line number, shown text, anchor)] of the headings of a Markdown text."""
    found, seen = [], {}
    for number, line in enumerate(without_blocks(text).split("\n"), start=1):
        match = HEADING.match(line)
        if match is None:
            continue
        title = shown_text(match.group(2) or "")
        base = slug(title)
        count = seen.get(base, 0)
        seen[base] = count + 1
        found.append((number, title, base if count == 0 else f"{base}-{count}"))
    return found


def anchors(text):
    """The fragments that lead somewhere in a Markdown text."""
    names = {anchor for _, _, anchor in headings(text)}
    for tag in ANCHOR_TAG.finditer(without_code(text)):
        own = attributes(tag.group(0))
        for key in ("id", "name"):
            if own.get(key):
                names.add(own[key])
    return names


def links(text):
    """[(line number, address)] of the links of a Markdown text, in their order."""
    shown = without_code(text)

    def line_of(position):
        return shown.count("\n", 0, position) + 1

    found = []
    for match in INLINE.finditer(shown):
        found.append((match.start(1), match.group(1)))
    for match in DEFINITION.finditer(shown):
        found.append((match.start(1), match.group(1)))
    for match in TAG.finditer(shown):
        own = attributes(match.group(0))
        for key in ("href", "src"):
            if own.get(key):
                found.append((match.start(), own[key]))
        for part in own.get("srcset", "").split(","):
            if part.strip():
                found.append((match.start(), part.split()[0]))
    result = []
    for position, address in sorted(found):
        address = address.strip()
        if address.startswith("<") and address.endswith(">"):
            address = address[1:-1]
        result.append((line_of(position), address))
    return result


def spelled(root, parts):
    """Whether a path exists under root with exactly these names, one directory at a time."""
    folder = root
    for part in parts:
        try:
            names = os.listdir(folder)
        except OSError:
            return False
        if part not in names:
            return False
        folder = os.path.join(folder, part)
    return True


def link_problems(root, pages=None):
    """(problems, counts) of the links of the Markdown files of a tree.

    counts: {"pages", "links", "sections" (to a section of the same page),
    "files" (to a file or a directory of the tree), "file sections" (of them,
    to a section or a line of it), "elsewhere" (not asked)}.
    """
    root = os.path.abspath(root)
    tracked = tracked_files(root)
    known = None
    if tracked is not None:
        known = set(tracked)
        for name in tracked:
            parts = name.split("/")
            for length in range(1, len(parts)):
                known.add("/".join(parts[:length]))
    if pages is None:
        pages = markdown_files(root)
    texts, page_anchors = {}, {}

    def text_of(page):
        if page not in texts:
            with open(os.path.join(root, *page.split("/")), encoding="utf-8") as file:
                texts[page] = file.read()
        return texts[page]

    def anchors_of(page):
        if page not in page_anchors:
            page_anchors[page] = anchors(text_of(page))
        return page_anchors[page]

    problems = []
    counts = {"pages": len(pages), "links": 0, "sections": 0, "files": 0, "file sections": 0,
              "elsewhere": 0}
    for page in pages:
        for line, address in links(text_of(page)):
            counts["links"] += 1
            where = f"{page}:{line}: the link to {address}"
            if ELSEWHERE.match(address):
                counts["elsewhere"] += 1
                continue
            path, _, fragment = address.partition("#")
            path = urllib.parse.unquote(path.split("?")[0])
            fragment = urllib.parse.unquote(fragment)
            if not path:
                counts["sections"] += 1
                if fragment and fragment not in anchors_of(page):
                    problems.append(f"{where} names a section that {page} does not have "
                                    f"(no heading with the anchor \"{fragment}\")")
                continue
            counts["files"] += 1
            if path.startswith("/"):
                parts = path.strip("/").split("/")
            else:
                parts = page.split("/")[:-1] + path.split("/")
            target = []
            outside = False
            for part in parts:
                if part in ("", "."):
                    continue
                if part == "..":
                    if not target:
                        outside = True
                        break
                    target.pop()
                else:
                    target.append(part)
            if outside:
                problems.append(f"{where} leads out of the repository")
                continue
            name = "/".join(target)
            file = os.path.join(root, *target)
            if not target:
                there = True        # the root of the repository
            elif known is not None:
                there = name in known
            else:
                there = os.path.exists(file) and spelled(root, target)
            if not there:
                if os.path.exists(file) and spelled(root, target):
                    problems.append(f"{where} names {name}, which is in the tree and which git "
                                    "does not track: a reader of the repository does not have it")
                elif os.path.exists(file):
                    problems.append(f"{where} names {name}, and the repository has it under "
                                    "another spelling (upper and lower case)")
                else:
                    problems.append(f"{where} names {name}, which the repository does not have")
                continue
            if not fragment:
                continue
            counts["file sections"] += 1
            if name.lower().endswith(".md") and os.path.isfile(file):
                if fragment not in anchors_of(name):
                    problems.append(f"{where} names a section that {name} does not have "
                                    f"(no heading with the anchor \"{fragment}\")")
                continue
            lines = LINES.fullmatch(fragment)
            if lines is None or not os.path.isfile(file):
                problems.append(f"{where} has a fragment, \"{fragment}\", and {name} is not a "
                                "Markdown file: only a line (\"L12\", \"L12-L20\") can be named "
                                "there")
                continue
            with open(file, encoding="utf-8", errors="replace") as text:
                length = sum(1 for _ in text)
            last = int(lines.group(2) or lines.group(1))
            if int(lines.group(1)) < 1 or last < int(lines.group(1)) or last > length:
                problems.append(f"{where} names lines that {name} does not have (it has "
                                f"{length})")
    return problems, counts


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--root", default=ROOT, help="the tree to read (default: this repository)")
    parser.add_argument("--list", action="store_true", help="print every link that is asked")
    parser.add_argument("pages", nargs="*", metavar="PAGE",
                        help="Markdown files, as paths from the root (default: all of them)")
    arguments = parser.parse_args()
    pages = [page.replace(os.sep, "/") for page in arguments.pages] or None
    if arguments.list:
        root = os.path.abspath(arguments.root)
        for page in pages or markdown_files(root):
            with open(os.path.join(root, *page.split("/")), encoding="utf-8") as file:
                for line, address in links(file.read()):
                    print(f"{page}:{line}: {address}")
    problems, counts = link_problems(arguments.root, pages)
    for problem in problems:
        print(f"WRONG: {problem}")
    print(f"{counts['links']} links in {counts['pages']} Markdown files: {counts['sections']} to "
          f"a section of their own page, {counts['files']} to a file or a directory of the "
          f"repository ({counts['file sections']} of them to a section or a line of it), "
          f"{counts['elsewhere']} to a place elsewhere, which are not asked")
    if counts["pages"] == 0:
        print("WRONG: no Markdown file was read")
        return 1
    if problems:
        print(f"{len(problems)} links lead nowhere (the lines WRONG above)")
        return 1
    print("every link to a file or a section of the repository leads somewhere")
    return 0


if __name__ == "__main__":
    sys.exit(main())
