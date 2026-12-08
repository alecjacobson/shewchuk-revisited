#!/usr/bin/env python3
"""The version is written once, and the notes of a release are of the tree
(ctest: release.version, release.notes; CONTRIBUTING.md, "Releasing").

    check_release.py [--root DIRECTORY] version [--project-version X.Y.Z]
                     [--requests-found "A|B|..."] [--requests-refused "A|B|..."]
    check_release.py [--root DIRECTORY] notes [--online]

version. The version of the project is the one that the project() command of
the top-level CMakeLists.txt names, three numbers, and that line is the one
place where it is written. This requires of every other place that names it:

  - README.md, CONTRIBUTING.md and the pages of docs/ (every Markdown file
    of the tree), line by line, code blocks included:
      * a tag, the letter v and three numbers (v2.3.4), is the tag of the
        version. In docs/release-notes.md a tag of an older version may
        stand as well, directly behind the word "since" ("since v2.3.3",
        with or without a code span around the tag): the notes may say
        what changed since, and name the tag of their own version
        everywhere else;
      * what stands behind GIT_TAG is that tag;
      * the three numbers behind the word "version" ("version 2.3.4",
        "version: 2.3.4", in any case of the letters) and behind the name of
        the project ("shewchuk-revisited 2.3.4") are the version. (So the
        documents name the version of another program without that word in
        front: "CMake 3.20", not "CMake version 3.20.6".)
      * a find_package(shewchuk_revisited ...) that asks for a version asks
        in one of the ways that the test library.package asks the installed
        package (below), and in one that the package answers: what the
        documents show a reader to write is a request that was asked of
        the package and found. A request that the package refuses stands
        in the table of requests and nowhere else;
  - README.md has a GIT_TAG, and docs/release-notes.md names the version in
    its title: a check of places that are no longer there would pass;
  - the table of docs/building.md between the comments
    "version-requests:begin" and "version-requests:end" has one row for a
    request without a version and one for each request of library.package,
    each with the answer it gets there ("found" or "refused" as the first
    word of its second cell), and no other row;
  - no CMake file of the project or of the tests of the package, and no
    public header, writes the version as a number: they read
    PROJECT_VERSION, or are given it. (The top-level CMakeLists.txt, the
    files of cmake/, src/CMakeLists.txt, and everything under tests/package,
    tests/release and include/.)

The requests of library.package are made of the version in
tests/package/CMakeLists.txt, and here a second time (requests()); the test
gives this tool the lists of that file and the version as CMake has it, and
they must be the same. For the version X.Y.Z: found are X, X.Y, X.Y.Z,
"X.Y.Z EXACT" and the range X.Y...<(X+1); refused are X.(Y+1), X+1,
"X.Y EXACT", the range X.Y...(X+1) and, where X is not 0, X-1.

What this cannot see: a version in other words ("the first release", "the
major version 1", "This is release 2.3.4"), the request inside a message of
CMake that a page quotes ('requested version "3"'), and whether a sentence
around a number is still true. CONTRIBUTING.md, "Releasing", names the
places of that kind that the documents have, for whoever changes the
version.

notes. docs/release-notes.md is checked against the tree where that is
cheap:

  - its title, the first heading, names the version;
  - a name in a code span whose first part is a directory or a file of the
    top of the repository (`src/predicates.cpp`, `bench/results`) is in the
    repository, and a header in angle brackets (`<shewchuk/predicates.h>`)
    is under include/;
  - a name in a code span that has the form of a test of the suite
    (`library.package`) is a test that a CMakeLists.txt registers;
  - the functions it names (`shewchuk_orient2d()`) are exactly those that
    the public header declares, and a macro it names (`SHEWCHUK_...`) is one
    that the header defines;
  - what it says was open when the release was made stands between the
    comments "open-at-release:begin" and "open-at-release:end", and there
    is such a part, with a number of an issue or of a pull request (#12) in
    it.

With --online it asks GitHub for each of those numbers, and fails unless
every one of them is open; and it lists the open issues that the notes do
not name anywhere, to be read. That needs the network and is never a test:
it is a step of a release (CONTRIBUTING.md, "Releasing"). The repository is
the one that the README gives FetchContent_Declare(). GitHub is asked with
gh where that is installed, and without it by its address, as anybody can.

That every link of the notes leads somewhere is what tools/check_links.py
asks of every page (ctest: docs.links).
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from check_links import CODE_SPAN, headings, without_blocks  # noqa: E402
from test_figures import markdown_files, tracked_files  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACKAGE = "shewchuk_revisited"
NOTES = "docs/release-notes.md"
TABLE_PAGE = "docs/building.md"

PROJECT = re.compile(r"^[ \t]*project\(\s*" + PACKAGE + r"\b([^)]*)\)", re.M)
TAG = re.compile(r"(?<![\w.-])v(\d+\.\d+\.\d+)(?![\w]|\.\d)")
# What stands in front of a tag of an older version that the notes may name.
SINCE = re.compile(r"(?i:\bsince)\s+`?$")
GIT_TAG = re.compile(r"\bGIT_TAG\s+([^\s)]+)")
SAID = re.compile(r"(?i:\bversion):?\s+(\d+\.\d+\.\d+)(?![\w]|\.\d)"
                  r"|\bshewchuk-revisited\s+(\d+\.\d+\.\d+)(?![\w]|\.\d)")
FIND_PACKAGE = re.compile(r"\bfind_package\(\s*" + PACKAGE + r"\b([^)]*)\)")
TEST = re.compile(r"(?:\badd_test\(\s*NAME\s+|\bshewchuk_add_test\(\s*)([\w.${}]+)")
# The files a name in the notes can end in: such a name is a file, not a test.
SUFFIXES = (".md", ".yml", ".json", ".py", ".cmake", ".in", ".h", ".cpp", ".c", ".txt", ".sh",
            ".svg")


def read(root, name):
    with open(os.path.join(root, *name.split("/")), encoding="utf-8") as file:
        return file.read()


def project_version(root):
    """(the version that project() names, or None; problems)."""
    try:
        text = read(root, "CMakeLists.txt")
    except OSError:
        return None, ["CMakeLists.txt: not found"]
    # Comments are no commands.
    text = re.sub(r"#[^\n]*", "", text)
    calls = PROJECT.findall(text)
    if len(calls) != 1:
        return None, [f"CMakeLists.txt: {len(calls)} calls of project({PACKAGE} ...), not one"]
    match = re.search(r"\bVERSION\s+(\S+)", calls[0])
    if match is None:
        return None, [f"CMakeLists.txt: project({PACKAGE} ...) names no VERSION"]
    version = match.group(1)
    if re.fullmatch(r"(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)", version) is None:
        return None, [f"CMakeLists.txt: the version of project() is \"{version}\", not three "
                      "numbers (X.Y.Z)"]
    return version, []


def requests(version):
    """(found, refused): the requests of library.package for a version, as CMake arguments."""
    major, minor, _ = (int(part) for part in version.split("."))
    this_minor = f"{major}.{minor}"
    found = [f"{major}", this_minor, version, f"{version} EXACT", f"{this_minor}...<{major + 1}"]
    refused = [f"{major}.{minor + 1}", f"{major + 1}", f"{this_minor} EXACT",
               f"{this_minor}...{major + 1}"]
    if major > 0:
        refused.append(f"{major - 1}")
    return found, refused


def request_of(arguments):
    """The request for a version among the arguments of a find_package(), or None."""
    words = arguments.split()
    if not words or not words[0][0].isdigit():
        return None
    return words[0] + (" EXACT" if "EXACT" in words[1:] else "")


def older(first, second):
    return tuple(int(part) for part in first.split(".")) < tuple(int(part)
                                                                 for part in second.split("."))


def tree_files(root):
    """The files of a tree, as paths from its root with forward slashes.

    In a git work tree: those git tracks. Elsewhere (a copy of the sources
    without its repository, the made-up trees of the test): those that are
    there, without build trees and without hidden directories other than
    .github.
    """
    tracked = tracked_files(root)
    if tracked is not None:
        return sorted(name for name in tracked
                      if os.path.isfile(os.path.join(root, *name.split("/"))))
    found = []
    for folder, folders, files in os.walk(root):
        folders[:] = sorted(name for name in folders
                            if (not name.startswith(".") or name == ".github")
                            and not os.path.isfile(os.path.join(folder, name, "CMakeCache.txt")))
        for file in files:
            path = os.path.relpath(os.path.join(folder, file), root)
            found.append(path.replace(os.sep, "/"))
    return sorted(found)


def cmake_files(root):
    """The files that must not write the version as a number, as paths from the root."""
    return [name for name in tree_files(root)
            if name in ("CMakeLists.txt", "src/CMakeLists.txt")
            or name.startswith(("cmake/", "tests/package/", "tests/release/", "include/"))]


def table_span(text):
    """(begin, end) of the table of requests of a page, as matches of its two comments; or
    (None, None)."""
    begin = re.search(r"<!--\s*version-requests:begin\s*-->", text)
    end = re.search(r"<!--\s*version-requests:end\s*-->", text)
    if begin is None or end is None or end.start() < begin.end():
        return None, None
    return begin, end


def table_lines(text):
    """The numbers of the lines of a page that stand between the two comments of its table of
    requests: where a request that the package refuses may be shown."""
    begin, end = table_span(text)
    if begin is None:
        return range(0)
    return range(text.count("\n", 0, begin.end()) + 1, text.count("\n", 0, end.start()) + 2)


def table_rows(text):
    """({request: (answer, line)}, problems) of the table of requests of a page."""
    begin, end = table_span(text)
    if begin is None:
        return {}, [f"{TABLE_PAGE}: no table of requests between the comments "
                    "\"version-requests:begin\" and \"version-requests:end\""]
    rows, problems = {}, []
    first = text.count("\n", 0, begin.end()) + 1
    for offset, line in enumerate(text[begin.end():end.start()].split("\n")):
        number = first + offset
        cells = [cell.strip() for cell in line.strip().strip("|").split("|")]
        call = FIND_PACKAGE.search(line)
        if call is None:
            continue
        request = request_of(call.group(1)) or ""
        answer = re.match(r"[A-Za-z]+", cells[-1] if len(cells) > 1 else "")
        answer = answer.group(0).lower() if answer else ""
        if request in rows:
            problems.append(f"{TABLE_PAGE}:{number}: a second row for the request "
                            f"\"{request or 'no version'}\"")
        rows[request] = (answer, number)
    return rows, problems


def version_problems(root, version=None, found=None, refused=None):
    """(problems, the places that name the version) of a tree.

    version, found, refused: what CMake has (the version of the project, the
    requests of library.package); compared with what this reads and derives.
    """
    root = os.path.abspath(root)
    read_version, problems = project_version(root)
    if read_version is None:
        return problems, []
    if version is not None and version != read_version:
        problems.append(f"CMakeLists.txt: this tool reads the version {read_version} in the "
                        f"project() command, and CMake has {version}")
    version = read_version
    own_found, own_refused = requests(version)
    for name, given, own in (("found", found, own_found), ("refused", refused, own_refused)):
        if given is not None and list(given) != own:
            problems.append(f"the requests of library.package that must be {name} are "
                            f"{', '.join(given) or 'none'} (tests/package/CMakeLists.txt), and "
                            f"for the version {version} this tool has {', '.join(own)}: the "
                            "two lists are made of the version in the same way, or one of them "
                            "is wrong")
    asked = set(own_found) | set(own_refused)
    tag = f"v{version}"
    places = []
    pages = markdown_files(root)
    seen_git_tag = False
    for page in pages:
        text = read(root, page)
        refused_may_stand = table_lines(text) if page == TABLE_PAGE else range(0)
        for number, line in enumerate(text.split("\n"), start=1):
            where = f"{page}:{number}"
            for match in GIT_TAG.finditer(line):
                places.append(f"{where}: GIT_TAG {match.group(1)}")
                if page == "README.md":
                    seen_git_tag = True
                if match.group(1) != tag:
                    problems.append(f"{where}: GIT_TAG {match.group(1)}, and the tag of the "
                                    f"version of the project is {tag}")
            for match in TAG.finditer(line):
                places.append(f"{where}: the tag v{match.group(1)}")
                if match.group(1) == version:
                    continue
                if page == NOTES and older(match.group(1), version):
                    if SINCE.search(line[:match.start()]):
                        continue
                    problems.append(f"{where}: the tag v{match.group(1)}, and the tag of the "
                                    f"version of the project is {tag} (the notes may name an "
                                    "older tag directly behind the word \"since\", and not "
                                    "elsewhere)")
                    continue
                problems.append(f"{where}: the tag v{match.group(1)}, and the tag of the version "
                                f"of the project is {tag}")
            for match in SAID.finditer(line):
                said = match.group(1) or match.group(2)
                places.append(f"{where}: {match.group(0)}")
                if said != version:
                    problems.append(f"{where}: \"{match.group(0)}\", and the version of the "
                                    f"project is {version}")
            for match in FIND_PACKAGE.finditer(line):
                request = request_of(match.group(1))
                if request is None:
                    continue
                places.append(f"{where}: find_package({PACKAGE} {request} ...)")
                if request not in asked:
                    problems.append(
                        f"{where}: find_package({PACKAGE} {request} ...) is no request that "
                        f"library.package makes of the installed package for the version "
                        f"{version} (those are: {', '.join(own_found + own_refused)})")
                elif request in own_refused and number not in refused_may_stand:
                    problems.append(
                        f"{where}: find_package({PACKAGE} {request} ...) is a request that "
                        f"the installed package of the version {version} refuses "
                        "(library.package requires that it does), and it stands outside the "
                        f"table of requests of {TABLE_PAGE}: what the documents show a reader "
                        f"to write is a request that is found ({', '.join(own_found)})")
    if "README.md" not in pages:
        problems.append("README.md: not found")
    elif not seen_git_tag:
        problems.append("README.md: no GIT_TAG: the FetchContent_Declare() of the README names "
                        "the tag of the version")
    if NOTES not in pages:
        problems.append(f"{NOTES}: not found")
    else:
        titles = headings(read(root, NOTES))
        title = titles[0][1] if titles else ""
        if re.search(r"(?<![\w.])" + re.escape(version) + r"(?![\w]|\.\d)", title) is None:
            problems.append(f"{NOTES}: its title, \"{title}\", does not name the version of the "
                            f"project, {version}")
        else:
            places.append(f"{NOTES}:{titles[0][0]}: the title, \"{title}\"")
    if TABLE_PAGE not in pages:
        problems.append(f"{TABLE_PAGE}: not found")
    else:
        rows, wrong = table_rows(read(root, TABLE_PAGE))
        problems.extend(wrong)
        if rows or not wrong:
            expected = {"": "found"}
            expected.update({request: "found" for request in own_found})
            expected.update({request: "refused" for request in own_refused})
            for request, answer in expected.items():
                shown = request or "no version"
                if request not in rows:
                    problems.append(f"{TABLE_PAGE}: the table of requests has no row for "
                                    f"\"{shown}\", which library.package asks ({answer})")
                elif rows[request][0] != answer:
                    problems.append(f"{TABLE_PAGE}:{rows[request][1]}: the table of requests "
                                    f"says \"{rows[request][0]}\" for \"{shown}\", and the "
                                    f"answer that library.package requires is \"{answer}\"")
            for request, (answer, number) in rows.items():
                if request not in expected:
                    problems.append(f"{TABLE_PAGE}:{number}: the table of requests has a row "
                                    f"for \"{request}\", which library.package does not ask")
    literal = re.compile(r"(?<![\w.])" + re.escape(version) + r"(?![\w]|\.\d)")
    for name in cmake_files(root):
        with open(os.path.join(root, *name.split("/")), encoding="utf-8", errors="replace") as file:
            for number, line in enumerate(file, start=1):
                if literal.search(line) is None:
                    continue
                if name == "CMakeLists.txt" and PROJECT.search(line):
                    places.append(f"{name}:{number}: project({PACKAGE} VERSION {version} ...)")
                    continue
                problems.append(f"{name}:{number}: the version is written as a number here "
                                f"(\"{line.strip()}\"): project() of the top-level "
                                "CMakeLists.txt is the one place, and every other reads "
                                "PROJECT_VERSION or is given it")
    return problems, places


def registered_tests(root):
    """(the names of the tests that the CMake files register, the beginnings of names that are
    completed by a variable)."""
    names, beginnings = set(), set()
    for name in tree_files(root):
        if not name.endswith(("CMakeLists.txt", ".cmake")):
            continue
        for match in TEST.finditer(re.sub(r"#[^\n]*", "", read(root, name))):
            test = match.group(1)
            if "${" in test:
                beginnings.add(test.split("${")[0])
            else:
                names.add(test)
    return names, beginnings


def declared(root):
    """(the functions that the public header declares, the macros it defines)."""
    try:
        text = read(root, "include/shewchuk/predicates.h")
    except OSError:
        return set(), set()
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    # The C part: what stands in front of the namespace.
    c_part = text.split("namespace shewchuk")[0]
    functions = set(re.findall(r"^(?:double|int)\s+(shewchuk_\w+)\s*\(", c_part, re.M))
    macros = set(re.findall(r"^[ \t]*#[ \t]*define[ \t]+(SHEWCHUK_\w+)", text, re.M))
    macros.discard("SHEWCHUK_PREDICATES_H")
    return functions, macros


def open_numbers(text):
    """(the numbers that the notes name as open at the release, problems)."""
    marks = [(match.start(), match.group(1)) for match in
             re.finditer(r"<!--\s*open-at-release:(begin|end)\s*-->", text)]
    problems = []
    kinds = [kind for _, kind in marks]
    if not marks or kinds != ["begin", "end"] * (len(marks) // 2):
        problems.append(f"{NOTES}: the comments \"open-at-release:begin\" and "
                        "\"open-at-release:end\" do not stand in pairs (what was open when the "
                        "release was made stands between them)")
        return [], problems
    numbers = []
    for (begin, _), (end, _) in zip(marks[0::2], marks[1::2]):
        part = CODE_SPAN.sub("", text[begin:end])
        for match in re.finditer(r"(?<![\w&])#(\d+)\b", part):
            if int(match.group(1)) not in numbers:
                numbers.append(int(match.group(1)))
    if not numbers:
        problems.append(f"{NOTES}: nothing is named as open at the release (no \"#\" and a "
                        "number between the comments \"open-at-release:begin\" and "
                        "\"open-at-release:end\")")
    return numbers, problems


def notes_problems(root):
    """(problems, what was checked: {"paths", "tests", "functions", "macros", "open"})."""
    root = os.path.abspath(root)
    checked = {"paths": [], "tests": [], "functions": [], "macros": [], "open": []}
    try:
        text = read(root, NOTES)
    except OSError:
        return [f"{NOTES}: not found"], checked
    version, problems = project_version(root)
    titles = headings(text)
    title = titles[0][1] if titles else ""
    if version is not None and re.search(
            r"(?<![\w.])" + re.escape(version) + r"(?![\w]|\.\d)", title) is None:
        problems.append(f"{NOTES}: its title, \"{title}\", does not name the version of the "
                        f"project, {version}")
    files = set(tree_files(root))
    top = {name.split("/")[0] for name in files}

    def there(name):
        name = name.rstrip("/")
        return name in files or any(other.startswith(name + "/") for other in files)

    tests, beginnings = registered_tests(root)
    families = {name.split(".")[0] for name in tests | beginnings if "." in name}
    functions, macros = declared(root)
    named_functions = set()
    shown = without_blocks(text)
    for match in CODE_SPAN.finditer(shown):
        name = " ".join(match.group(2).split())
        line = shown.count("\n", 0, match.start()) + 1
        where = f"{NOTES}:{line}: `{name}`"
        header = re.fullmatch(r"<(shewchuk/[\w./-]+)>", name)
        if header:
            checked["paths"].append(name)
            if not there("include/" + header.group(1)):
                problems.append(f"{where}: include/{header.group(1)} is not in the repository")
            continue
        function = re.fullmatch(r"(shewchuk_\w+)\(\)", name)
        if function:
            checked["functions"].append(name)
            named_functions.add(function.group(1))
            if function.group(1) not in functions:
                problems.append(f"{where}: the public header declares no such function")
            continue
        if re.fullmatch(r"SHEWCHUK_[A-Z0-9_]+", name):
            checked["macros"].append(name)
            if name not in macros:
                problems.append(f"{where}: the public header defines no such macro")
            continue
        # A path, alone or as a word of a command (`python3 tools/check_results.py`):
        # a word with a slash whose first part is at the top of the repository,
        # or the name of a file there. (Not the name of a directory there
        # alone: `cmake --install` is a command, and cmake/ a directory.)
        paths = [word for word in name.split()
                 if re.fullmatch(r"[\w.+-]+(/[\w.+-]+)*/?", word) and word.split("/")[0] in top
                 and ("/" in word or word in files)]
        if paths:
            for path in paths:
                checked["paths"].append(path)
                if not there(path):
                    problems.append(f"{where}: {path} is not in the repository")
            continue
        test = re.fullmatch(r"([a-z_0-9]+)((?:\.[a-z0-9_]+)+)(\.<[a-z ]+>)?", name)
        if test and test.group(1) in families and not name.endswith(SUFFIXES):
            checked["tests"].append(name)
            plain = test.group(1) + test.group(2)
            if test.group(3):
                registered = (plain + ".") in beginnings
            else:
                registered = plain in tests or any(plain.startswith(beginning)
                                                   for beginning in beginnings if beginning)
            if not registered:
                problems.append(f"{where}: no CMakeLists.txt registers a test of that name")
    if named_functions and functions - named_functions:
        problems.append(f"{NOTES}: the public header declares "
                        f"{', '.join(sorted(functions - named_functions))}, which the notes do "
                        "not name: they list the functions of the library")
    numbers, wrong = open_numbers(text)
    problems.extend(wrong)
    checked["open"] = numbers
    return problems, checked


def repository(root):
    """owner/name of the repository on GitHub, as the README's FetchContent_Declare() has it."""
    match = re.search(r"GIT_REPOSITORY\s+https://github\.com/([\w.-]+/[\w.-]+?)(?:\.git)?[\s)]",
                      read(root, "README.md"))
    return match.group(1) if match else None


def ask_github(path):
    """The JSON that GitHub's API answers a path with: through gh, or by its address."""
    if shutil.which("gh"):
        asked = subprocess.run(["gh", "api", path], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               timeout=120)
        if asked.returncode != 0:
            raise RuntimeError(asked.stderr.decode("utf-8", "replace").strip())
        return json.loads(asked.stdout.decode("utf-8"))
    request = urllib.request.Request(
        "https://api.github.com/" + path,
        headers={"Accept": "application/vnd.github+json", "User-Agent": "check_release.py"})
    try:
        with urllib.request.urlopen(request, timeout=60) as answer:
            return json.loads(answer.read().decode("utf-8"))
    except urllib.error.URLError as error:
        raise RuntimeError(str(error)) from error


def online_problems(root, numbers, ask=ask_github):
    """(problems, lines to print) of what GitHub says about the numbers named as open."""
    slug = repository(root)
    if slug is None:
        return ["README.md: no GIT_REPOSITORY https://github.com/<owner>/<name>: the repository "
                "to ask is not known"], []
    problems, lines = [], []
    for number in numbers:
        try:
            answer = ask(f"repos/{slug}/issues/{number}")
        except (RuntimeError, ValueError, OSError) as error:
            problems.append(f"#{number}: GitHub was not asked ({error})")
            continue
        kind = "pull request" if "pull_request" in answer else "issue"
        state = answer.get("state")
        lines.append(f"#{number} ({kind}): {state}: {answer.get('title', '')}")
        if state != "open":
            problems.append(f"{NOTES}: the {kind} #{number} is named as open at the release, and "
                            f"GitHub says that it is {state}: \"{answer.get('title', '')}\"")
    named = {int(number) for number in re.findall(r"(?<![\w&])#(\d+)\b", read(root, NOTES))}
    try:
        unnamed, page = [], 1
        while True:
            listed = ask(f"repos/{slug}/issues?state=open&per_page=100&page={page}")
            for issue in listed:
                if "pull_request" not in issue and issue["number"] not in named:
                    unnamed.append(f"#{issue['number']}: {issue['title']}")
            if len(listed) < 100:
                break
            page += 1
        lines.append(f"open issues that the notes do not name ({len(unnamed)}); read them, an "
                     "issue that changes what a user can rely on gets a line:")
        lines.extend(f"  {line}" for line in sorted(unnamed, key=lambda text: int(
            text[1:].split(":")[0])))
    except (RuntimeError, ValueError, OSError, KeyError) as error:
        problems.append(f"the open issues of {slug} were not listed ({error})")
    return problems, lines


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--root", default=ROOT, help="the tree to read (default: this repository)")
    commands = parser.add_subparsers(dest="command", required=True)
    version = commands.add_parser("version", help="every place that names the version")
    version.add_argument("--project-version", help="the version as CMake has it (PROJECT_VERSION)")
    version.add_argument("--requests-found",
                         help="the requests of library.package that must be found, with | "
                              "between them")
    version.add_argument("--requests-refused", help="those that must be refused")
    notes = commands.add_parser("notes", help="the notes of the release against the tree")
    notes.add_argument("--online", action="store_true",
                       help="ask GitHub whether what the notes name as open is open (needs the "
                            "network: a step of a release, never a test)")
    arguments = parser.parse_args()

    if arguments.command == "version":
        found = refused = None
        if arguments.requests_found is not None:
            found = [request for request in arguments.requests_found.split("|") if request]
        if arguments.requests_refused is not None:
            refused = [request for request in arguments.requests_refused.split("|") if request]
        problems, places = version_problems(arguments.root, arguments.project_version, found,
                                            refused)
        for place in places:
            print(f"  {place}")
        for problem in problems:
            print(f"WRONG: {problem}")
        if problems:
            print(f"{len(problems)} findings (the lines WRONG above)")
            return 1
        read_version, _ = project_version(arguments.root)
        print(f"the version of the project is {read_version}, and the {len(places)} places "
              "above that name it or its tag have it; the table of requests of "
              f"{TABLE_PAGE} is the requests of library.package; no CMake file of the package "
              "and no public header writes it as a number")
        return 0

    problems, checked = notes_problems(arguments.root)
    for kind in ("paths", "tests", "functions", "macros"):
        print(f"  {kind} named in a code span: {', '.join(sorted(set(checked[kind]))) or 'none'}")
    print("  named as open at the release: "
          + (", ".join(f"#{number}" for number in checked["open"]) or "nothing"))
    if arguments.online and checked["open"]:
        wrong, lines = online_problems(arguments.root, checked["open"])
        for line in lines:
            print(f"  {line}")
        problems.extend(wrong)
    for problem in problems:
        print(f"WRONG: {problem}")
    if problems:
        print(f"{len(problems)} findings (the lines WRONG above)")
        return 1
    if arguments.online:
        print(f"{NOTES}: its title names the version, what it names is in the tree, and every "
              "issue and pull request that it names as open at the release is open")
    else:
        print(f"{NOTES}: its title names the version, and what it names is in the tree. "
              "Whether what it names as open is open was not asked: that needs the network "
              "(--online)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
