#!/usr/bin/env python3
"""Mutation harness: which wrong versions of the library are stopped, and by what?

    tools/mutation.py verify           # every mutant applies exactly once; builds nothing
    tools/mutation.py list             # the mutants
    tools/mutation.py run [--only PATTERN] [--shard I/N] [--jobs N] ...
    tools/mutation.py merge SHARD.json ... [--url URL]
    tools/mutation.py report [--check]

A mutant is a small wrong edit of the library's source, described in
tools/mutants.json: a file, a text that must occur in it exactly once, and
its replacement. `run` applies the mutants one at a time to a copy of the
tree, never to the working tree, and records for each one

  1. whether the library and the tests still compile. A mutant that a
     static_assert stops is recorded with the assertion that fired, and is
     then built a second time with every static_assert disabled, so that
     the next step can say what the tests alone would have noticed;
  2. which tests of the quick tier fail that pass on the unmutated tree
     ("killed", with the first such test in ctest's order), or that none
     does ("survives"); and of the failing tests, which saw a predicate
     return a wrong result (a sign that is not the exact one, or a value
     that is not finite) and which crashed. A test can also fail because a
     value, a route, a count or a restated constant is not what it expects,
     which pins the code without showing that the mutant is wrong;
  3. whether the object code of the shipped library changed at all.

`merge` joins the result files of the shards of one run into
docs/mutation-results.json, and `report` writes the table and the score of
docs/mutation.md from that file and the notes of tools/mutants.json.
`report --check` (the test `mutation.table`) fails if the page is not what
the two files give, or if they do not list the same mutants.

A mutant that does not apply exactly once, or that fails to compile for a
reason other than a static_assert, is an error: it is reported and the
command fails. It is never skipped.

The run is deterministic (one mutant at a time, verdicts by ctest's test
order, the assertions sorted) and resumable: results are kept in the work
directory under the digest of the tree, of the mutant and of the build, and
a later run judges only what is missing.

Caps: --jobs (parallel compilations and tests, default 4), --time-limit
(seconds per mutant, default 900), --memory-limit-mb (resident memory of
any one process, default 1024), --max-seconds (start no further mutant
after this long; exit status 3 if some are left).

Needs git, CMake 3.20, make, and GCC or clang. Exit status: 0 done, 1 a
mutant or the unmutated tree is in error, 2 usage, 3 stopped by
--max-seconds with mutants left.
"""
import argparse
import datetime
import fnmatch
import glob
import hashlib
import json
import os
import platform
import re
import shutil
import signal
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MUTANTS_FILE = "tools/mutants.json"
RESULTS_FILE = "docs/mutation-results.json"
TABLE_FILE = "docs/mutation.md"
BEGIN, END = "<!-- mutation-table:begin -->", "<!-- mutation-table:end -->"
# Bumped when a change to this file changes what a recorded result means.
HARNESS_VERSION = 1
# Files that take no part in the build or in a test the harness runs: a
# change to them leaves recorded results valid.
NOT_BUILT_PREFIXES = ("docs/", ".github/")
NOT_BUILT_FILES = (MUTANTS_FILE, "tools/mutation.py")
# The harness's own consistency check is about the published table, which no
# mutant of the source can change.
EXCLUDED_TESTS = "^mutation[.]"
LIBRARY_TARGET = "shewchuk_predicates"
POLL_SECONDS = 2.0
# How a test says that a predicate returned a WRONG RESULT for finite
# coordinates (a sign that is not the exact one, or a value that is not
# finite), as opposed to another value, another route, a count or a restated
# constant. Each entry: the file that prints the line, the text as it stands
# in that file (`verify` fails if it is not there any more, so that a reworded
# test cannot silently stop being read), and the pattern in the test's output.
WRONG_RESULT_MARKS = (
    ("tests/differential.cpp", "FAIL: %ld results disagree with the exact oracle",
     r"^FAIL: \d+ results disagree with the exact oracle"),
    ("tests/test_input_domain.cpp", "WRONG in %s: the library returns",
     r"^WRONG in .*: the library returns"),
    ("tests/test_orient2d_first_test.cpp", "wrong sign: a=", r"^wrong sign: a="),
    ("tests/test_lto_caller.cpp", "%ld cases, %ld wrong signs", r"^\d+ cases, [1-9]\d* wrong signs"),
)
WRONG_RESULT = re.compile("|".join(mark[2] for mark in WRONG_RESULT_MARKS), re.M)


class HarnessError(Exception):
    pass


# ---------------------------------------------------------------------------
# The list of mutants
# ---------------------------------------------------------------------------

def load_mutants(root=ROOT):
    """The checked-in list, validated: {"groups": [...], "mutants": [...]}."""
    with open(os.path.join(root, MUTANTS_FILE), encoding="utf-8") as file:
        data = json.load(file)
    problems, seen = [], set()
    groups = {group["id"] for group in data["groups"]}
    for index, mutant in enumerate(data["mutants"]):
        name = mutant.get("id", f"entry {index + 1}")
        for key in ("id", "group", "description", "edits"):
            if not mutant.get(key):
                problems.append(f"{name}: no \"{key}\"")
        for key in set(mutant) - {"id", "group", "description", "from", "edits", "note"}:
            problems.append(f"{name}: unknown key \"{key}\"")
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]*", str(mutant.get("id", ""))):
            problems.append(f"{name}: an id is made of letters, digits and . _ + -")
        if name in seen:
            problems.append(f"{name}: the id is used twice")
        seen.add(name)
        if mutant.get("group") not in groups:
            problems.append(f"{name}: unknown group \"{mutant.get('group')}\"")
        for number, edit in enumerate(mutant.get("edits") or [], 1):
            for key in ("file", "find", "replace"):
                if not isinstance(edit.get(key), str) or (key != "replace" and not edit[key]):
                    problems.append(f"{name}, edit {number}: no \"{key}\"")
            for key in set(edit) - {"file", "find", "replace", "after", "before"}:
                problems.append(f"{name}, edit {number}: unknown key \"{key}\"")
            if edit.get("find") == edit.get("replace"):
                problems.append(f"{name}, edit {number}: the replacement changes nothing")
    if problems:
        raise HarnessError(f"{MUTANTS_FILE}:\n  " + "\n  ".join(problems))
    return data


def occurrences(text, needle, start, end):
    positions, at = [], text.find(needle, start, end)
    while at >= 0:
        positions.append(at)
        at = text.find(needle, at + 1, end)
    return positions


def locate(edit, text):
    """The span of edit["find"] in `text`. It must be there exactly once,
    between the texts "after" and "before" if the edit names them (each of
    which must be there exactly once too)."""
    start, end = 0, len(text)
    for key in ("after", "before"):
        if key in edit:
            found = occurrences(text, edit[key], start, end)
            if len(found) != 1:
                raise HarnessError(f"the \"{key}\" text occurs {len(found)} times, not once: "
                                   f"{edit[key]!r}")
            if key == "after":
                start = found[0] + len(edit[key])
            else:
                end = found[0]
    found = occurrences(text, edit["find"], start, end)
    if len(found) != 1:
        raise HarnessError(f"the text to replace occurs {len(found)} times, not once: "
                           f"{edit['find']!r}")
    return found[0], found[0] + len(edit["find"])


def mutate(mutant, read):
    """{file: mutated text} for one mutant. `read(file)` gives the unmutated
    text; every edit is located in that text, and edits may not overlap."""
    spans = {}
    for number, edit in enumerate(mutant["edits"], 1):
        try:
            begin, end = locate(edit, read(edit["file"]))
        except (HarnessError, OSError) as error:
            raise HarnessError(f"{mutant['id']}, edit {number} ({edit['file']}): {error}")
        spans.setdefault(edit["file"], []).append((begin, end, edit["replace"]))
    mutated = {}
    for file, edits in spans.items():
        text, parts, at = read(file), [], 0
        for begin, end, replacement in sorted(edits):
            if begin < at:
                raise HarnessError(f"{mutant['id']}: two edits of {file} overlap")
            parts += [text[at:begin], replacement]
            at = end
        mutated[file] = "".join(parts) + text[at:]
    return mutated


def edits_digest(mutant):
    return hashlib.sha256(json.dumps(mutant["edits"], sort_keys=True).encode()).hexdigest()[:16]


def read_text(path):
    with open(path, encoding="utf-8", newline="") as file:
        return file.read()


def write_text(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="") as file:
        file.write(text)


def selected(mutants, options):
    """The mutants this invocation is about, in the order of the list."""
    chosen = list(mutants)
    patterns = [p for value in (options.only or []) for p in value.split(",") if p]
    if patterns:
        for pattern in patterns:
            if not any(fnmatch.fnmatchcase(m["id"], pattern) for m in mutants):
                raise HarnessError(f"--only {pattern}: no mutant has such an id")
        chosen = [m for m in chosen if any(fnmatch.fnmatchcase(m["id"], p) for p in patterns)]
    if options.shard:
        match = re.fullmatch(r"(\d+)/(\d+)", options.shard)
        if not match or not int(match.group(1)) < int(match.group(2)):
            raise HarnessError("--shard I/N needs 0 <= I < N")
        index, count = int(match.group(1)), int(match.group(2))
        chosen = [m for position, m in enumerate(chosen) if position % count == index]
    return chosen


# ---------------------------------------------------------------------------
# Running a command under the caps
# ---------------------------------------------------------------------------

def process_table():
    """{pid: (parent pid, resident kilobytes, command)} of every process."""
    listing = subprocess.run(["ps", "-e", "-o", "pid=", "-o", "ppid=", "-o", "rss=", "-o", "comm="],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True).stdout
    table = {}
    for line in listing.splitlines():
        fields = line.split(None, 3)
        if len(fields) == 4 and fields[0].isdigit() and fields[1].isdigit() and fields[2].isdigit():
            table[int(fields[0])] = (int(fields[1]), int(fields[2]), fields[3])
    return table


def descendants(root_pid, table):
    children = {}
    for pid, (parent, _, _) in table.items():
        children.setdefault(parent, []).append(pid)
    found, queue = [], [root_pid]
    while queue:
        pid = queue.pop()
        found.append(pid)
        queue += children.get(pid, [])
    return found


def kill_tree(process):
    for pid in reversed(descendants(process.pid, process_table())):
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except OSError:
        pass
    process.wait()


def run_capped(command, cwd, log, deadline, memory_mb):
    """Runs `command` with its output appended to the file `log`. Returns
    (exit status, output, cap), where cap is None or says which cap stopped
    the command: the deadline (time.monotonic()), or the resident memory of
    one of its processes."""
    environment = dict(os.environ, LC_ALL="C", LANG="C")
    for name in ("CLICOLOR_FORCE", "CTEST_OUTPUT_ON_FAILURE", "CMAKE_BUILD_PARALLEL_LEVEL",
                 "CTEST_PARALLEL_LEVEL", "MAKEFLAGS"):
        environment.pop(name, None)
    capture = log + ".part"
    cap = None
    with open(capture, "wb") as out:
        process = subprocess.Popen(command, cwd=cwd, stdout=out, stderr=subprocess.STDOUT,
                                   stdin=subprocess.DEVNULL, env=environment,
                                   start_new_session=True)
        try:
            while True:
                try:
                    process.wait(timeout=POLL_SECONDS)
                    break
                except subprocess.TimeoutExpired:
                    pass
                if time.monotonic() > deadline:
                    cap = "the time limit"
                elif memory_mb:
                    table = process_table()
                    for pid in descendants(process.pid, table):
                        if pid in table and table[pid][1] > memory_mb * 1024:
                            cap = (f"the memory limit ({os.path.basename(table[pid][2])}: "
                                   f"{table[pid][1] // 1024} MB resident)")
                            break
                if cap:
                    kill_tree(process)
                    break
        except BaseException:
            kill_tree(process)
            raise
    with open(capture, "rb") as file:
        output = file.read().decode(errors="replace")
    os.remove(capture)
    with open(log, "a", encoding="utf-8") as file:
        file.write(f"$ {' '.join(command)}\n{output[-200000:]}\n")
        if cap:
            file.write(f"[stopped by {cap}]\n")
    return process.returncode, output, cap


# ---------------------------------------------------------------------------
# Reading the compiler and ctest
# ---------------------------------------------------------------------------

# A static_assert that is false, or whose condition the compiler could not
# evaluate (GCC and clang word both differently).
ASSERT_LINE = re.compile(
    r"^(?P<file>[^\s:][^:\n]*):(?P<line>\d+):(?:\d+:)? (?:fatal )?error: "
    r"(?:static(?: assertion|_assert) failed|static assertion expression is not an integral "
    r"constant expression|non-constant condition for static assertion)", re.M)
ERROR_LINE = re.compile(r"^(?P<file>[^\s:][^:\n]*):(?P<line>\d+):(?:\d+:)? (?:fatal )?error: "
                        r"(?P<text>.*)$", re.M)
TEST_LINE = re.compile(
    r"^\s*(?:\d+/\d+\s+)?Test\s+#(\d+):\s+(\S+)\s+\.*\s*(.*?)\s+[0-9.]+\s+sec\s*$", re.M)
# "100% tests passed, 0 tests failed out of 34"; some versions of ctest leave
# the middle part out when nothing failed.
TEST_TOTAL = re.compile(r"tests passed(?:, \d+ tests failed)? out of (\d+)")
TEST_SECTION = re.compile(r"^\d+/\d+ Testing: (\S+)\n(.*?)^<end of output>$", re.M | re.S)


def relative_to(source, path):
    path = os.path.realpath(path)
    if path.startswith(source + os.sep):
        return path[len(source) + 1:].replace(os.sep, "/")
    return os.path.basename(path)


def asserted_expression(text, line):
    """The arguments of the static_assert the compiler reported on the given
    line: the last one that starts on that line or before it (clang names the
    line of the keyword, GCC a line of the condition)."""
    end_of_line = sum(len(l) + 1 for l in text.split("\n")[:line])
    at = text.rfind("static_assert", 0, end_of_line)
    at = text.find("(", at) if at >= 0 else -1
    if at < 0:
        return ""
    depth, end = 0, at
    while end < len(text):
        depth += (text[end] == "(") - (text[end] == ")")
        end += 1
        if depth == 0:
            break
    expression = " ".join(text[at + 1:end - 1].split())
    return expression if len(expression) <= 150 else expression[:147] + "..."


def static_asserts(output, source):
    """The static_asserts the compiler reported, each once, as
    {"file", "expression"}: those of src/ first, then by file and line."""
    found = {}
    for match in ASSERT_LINE.finditer(output):
        file, line = relative_to(source, match.group("file")), int(match.group("line"))
        try:
            expression = asserted_expression(read_text(os.path.join(source, file)), line)
        except OSError:
            expression = ""
        found[(not file.startswith("src/"), file, line)] = {"file": file, "expression": expression}
    return [found[key] for key in sorted(found)]


def first_error(output, source):
    match = ERROR_LINE.search(output)
    if not match:
        return "the build failed (no compiler error in its output)"
    return f"{relative_to(source, match.group('file'))}: {match.group('text').strip()}"


def test_verdicts(output):
    """{test name: (number, "passed" | "skipped" | "failed" | "crashed")} from
    ctest's output. "crashed": the test process was ended by a signal."""
    verdicts = {}
    for number, name, status in TEST_LINE.findall(output):
        status = status.replace("*", " ").strip()
        verdicts[name] = (int(number), "passed" if status == "Passed" else
                          "skipped" if status.startswith("Skipped") else
                          "crashed" if "Exception" in status or "aborted" in status else "failed")
    return verdicts


# ---------------------------------------------------------------------------
# The scratch copy and its two builds
# ---------------------------------------------------------------------------

def tree_files(root):
    """Every file of the working tree that git tracks or would track."""
    listing = subprocess.run(["git", "-C", root, "ls-files", "-co", "--exclude-standard", "-z"],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if listing.returncode != 0:
        raise HarnessError("git ls-files failed: " + listing.stderr.decode(errors="replace").strip())
    return sorted(file for file in listing.stdout.decode().split("\0")
                  if file and os.path.isfile(os.path.join(root, file)))


def takes_part_in_build(file):
    return not (file.startswith(NOT_BUILT_PREFIXES) or file.endswith(".md") or
                file in NOT_BUILT_FILES)


def tree_digest(root, files):
    digest = hashlib.sha256()
    for file in files:
        if takes_part_in_build(file):
            with open(os.path.join(root, file), "rb") as handle:
                data = handle.read()
            digest.update(f"{file}\0{len(data)}\0".encode() + data)
    return digest.hexdigest()


def git_commit(root):
    """(commit, True if a file that takes part in the build differs from it)."""
    def git(*arguments):
        return subprocess.run(["git", "-C", root, *arguments], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True).stdout
    changed = [line[3:] for line in git("status", "--porcelain").splitlines()]
    return git("rev-parse", "HEAD").strip(), any(takes_part_in_build(file) for file in changed)


class Scratch:
    """A copy of the tree and two build directories of it: "normal", and
    "static_asserts_off", in which every static_assert of the C++ code is
    disabled by a macro."""

    BUILDS = ("normal", "static_asserts_off")

    def __init__(self, options, root):
        self.options, self.root = options, root
        self.work = os.path.realpath(options.work or os.path.join(root, "build-mutation"))
        if re.search(r"\s", self.work):
            raise HarnessError(f"the work directory may not contain white space: {self.work}")
        self.source = os.path.join(self.work, "src")
        self.logs = os.path.join(self.work, "logs")
        self.state_file = os.path.join(self.work, "state.json")
        self.results_file = os.path.join(self.work, "results.json")
        self.files = tree_files(root)
        self.tree = tree_digest(root, self.files)
        self.ready = {}

    # -- files ---------------------------------------------------------------
    def read(self, file):
        return read_text(os.path.join(self.source, file))

    @staticmethod
    def next_second():
        """Waits for the next full second. Make decides what to rebuild by
        time stamps, and some versions of make compare them to the second
        only: a source file written in the second in which the last build
        ended would not be seen as newer than what that build made, and the
        stale object would then be tested in place of the mutant. Every write
        into the copy therefore happens in a later second than any build."""
        time.sleep(1.05 - time.time() % 1.0)

    def write(self, files):
        """Writes {file: text} into the copy."""
        self.next_second()
        for file, text in files.items():
            write_text(os.path.join(self.source, file), text)

    def sync(self):
        """Makes the copy equal to the working tree, touching only files whose
        content differs (a file left mutated by an interrupted run is one)."""
        wanted = set(self.files)
        for directory, _, names in os.walk(self.source):
            for name in names:
                path = os.path.join(directory, name)
                if os.path.relpath(path, self.source).replace(os.sep, "/") not in wanted:
                    os.remove(path)
        waited = False
        for file in self.files:
            origin, target = os.path.join(self.root, file), os.path.join(self.source, file)
            with open(origin, "rb") as handle:
                data = handle.read()
            try:
                with open(target, "rb") as handle:
                    same = handle.read() == data
            except OSError:
                same = False
            if not same:
                if not waited:
                    self.next_second()
                    waited = True
                os.makedirs(os.path.dirname(target), exist_ok=True)
                with open(target, "wb") as handle:
                    handle.write(data)
                shutil.copymode(origin, target)

    # -- commands ------------------------------------------------------------
    def build_directory(self, kind):
        return os.path.join(self.work, "build" if kind == "normal" else "build-no-static-assert")

    def command(self, command, cwd, log, deadline):
        return run_capped(command, cwd, os.path.join(self.logs, log + ".log"), deadline,
                          self.options.memory_limit_mb)

    def build(self, kind, log, deadline, target=None, keep_going=False):
        command = ["cmake", "--build", self.build_directory(kind), "-j", str(self.options.jobs)]
        if target:
            command += ["--target", target]
        if keep_going:
            command += ["--", "-k"]
        status, output, cap = self.command(command, self.work, log, deadline)
        if status != 0 and keep_going and not cap:
            # Compilers that run side by side write their diagnostics into
            # each other's lines. What failed is built once more, one job at
            # a time, and that output is the one that is read.
            command[command.index("-j") + 1] = "1"
            status, output, cap = self.command(command, self.work, log, deadline)
        if cap:
            raise HarnessError(f"a build was stopped by {cap}")
        return status == 0, output

    def test(self, kind, log, deadline):
        """({name: (number, verdict)}, {name: what a failed test printed}, cap)
        of the quick tier."""
        directory = self.build_directory(kind)
        last = os.path.join(directory, "Testing", "Temporary", "LastTest.log")
        if os.path.isfile(last):
            os.remove(last)
        command = ["ctest", "--test-dir", directory, "-j", str(self.options.jobs),
                   "-E", EXCLUDED_TESTS]
        status, output, cap = self.command(command, directory, log, deadline)
        verdicts = test_verdicts(output)
        total = TEST_TOTAL.search(output)
        if not cap and (not total or int(total.group(1)) != len(verdicts) or
                        (status == 0) != all(v in ("passed", "skipped")
                                             for _, v in verdicts.values())):
            raise HarnessError("ctest's output was not understood; see "
                               + os.path.join(self.logs, log + ".log"))
        printed = {}
        if os.path.isfile(last):
            with open(last, "rb") as file:
                for name, text in TEST_SECTION.findall(file.read().decode(errors="replace")):
                    if verdicts.get(name, (0, "failed"))[1] not in ("passed", "skipped"):
                        printed[name] = text
        with open(os.path.join(self.logs, log + ".log"), "a", encoding="utf-8") as out:
            for name, text in printed.items():
                out.write(f"--- {name} ---\n{text[:20000]}\n")
        return verdicts, printed, cap

    def library_object(self, kind):
        """(path, sha256) of the object file of the shipped library."""
        pattern = os.path.join(self.build_directory(kind), "src", "CMakeFiles",
                               LIBRARY_TARGET + ".dir", "predicates.cpp.o*")
        paths = [p for p in glob.glob(pattern) if p.endswith((".o", ".obj"))]
        if len(paths) != 1:
            raise HarnessError(f"expected one object file of the library, found {len(paths)}: {pattern}")
        with open(paths[0], "rb") as file:
            return paths[0], hashlib.sha256(file.read()).hexdigest()

    # -- the unmutated tree --------------------------------------------------
    def configuration(self):
        options = self.options
        return {"harness": HARNESS_VERSION, "cc": options.cc, "cxx": options.cxx,
                "cmake_args": options.cmake_arg, "build_type": "Release"}

    def load_state(self):
        try:
            with open(self.state_file, encoding="utf-8") as file:
                state = json.load(file)
        except (OSError, ValueError):
            return {}
        same = state.get("tree") == self.tree and state.get("configuration") == self.configuration()
        return state if same else {}

    def save_state(self, state):
        state.update(tree=self.tree, configuration=self.configuration())
        with open(self.state_file + ".part", "w", encoding="utf-8") as file:
            json.dump(state, file, indent=1)
        os.replace(self.state_file + ".part", self.state_file)

    def prepare(self, kind):
        """Configures and builds the unmutated tree in the build directory of
        that kind and requires every test to pass (once per tree and
        configuration; a later run trusts the record). Returns the record:
        {"passed": [names, in ctest's order], "skipped": [...], "object": sha256}."""
        if kind in self.ready:
            return self.ready[kind]
        state = self.load_state()
        options, directory = self.options, self.build_directory(kind)
        deadline = time.monotonic() + 4 * options.time_limit
        configure = ["cmake", "-S", self.source, "-B", directory, "-G", "Unix Makefiles",
                     "-DCMAKE_BUILD_TYPE=Release", "-DSHEWCHUK_BUILD_BENCH=OFF"]
        if options.cc:
            configure.append("-DCMAKE_C_COMPILER=" + options.cc)
        if options.cxx:
            configure.append("-DCMAKE_CXX_COMPILER=" + options.cxx)
        if kind == "static_asserts_off":
            header = os.path.join(self.work, "no_static_assert.h")
            text = ("/* Written by tools/mutation.py: no static_assert is evaluated. */\n"
                    "#define static_assert(...)\n")
            if not os.path.isfile(header) or read_text(header) != text:  # keep its time stamp
                write_text(header, text)
            configure.append(f"-DCMAKE_CXX_FLAGS=-include {header}")
        configure += options.cmake_arg
        log = "unmutated-" + kind
        status, output, cap = self.command(configure, self.work, log, deadline)
        if status != 0 or cap:
            raise HarnessError(f"the unmutated tree does not configure ({kind}):\n{output[-3000:]}")
        built, output = self.build(kind, log, deadline)
        if not built:
            raise HarnessError(f"the unmutated tree does not build ({kind}):\n{output[-3000:]}")
        record = state.get(kind)
        if not record:
            verdicts, _, cap = self.test(kind, log, deadline)
            failed = sorted(name for name, (_, verdict) in verdicts.items()
                            if verdict not in ("passed", "skipped"))
            if cap or failed:
                raise HarnessError(f"the unmutated tree fails its tests ({kind}): "
                                   + (f"stopped by {cap}" if cap else ", ".join(failed)))
            ordered = sorted(verdicts, key=lambda name: verdicts[name][0])
            record = {"passed": [n for n in ordered if verdicts[n][1] == "passed"],
                      "skipped": [n for n in ordered if verdicts[n][1] == "skipped"]}
            path, record["object"] = self.library_object(kind)
            # Is the object code a function of the source alone? Compile the
            # same source once more and compare.
            self.next_second()
            source = os.path.join(self.source, "src", "predicates.cpp")
            os.utime(source)
            built, output = self.build(kind, log, deadline, target=LIBRARY_TARGET)
            if not built or os.stat(path).st_mtime_ns < os.stat(source).st_mtime_ns:
                raise HarnessError("the library was not compiled again after its source was touched")
            record["object_reproducible"] = self.library_object(kind)[1] == record["object"]
            built, output = self.build(kind, log, deadline)
            if not built:
                raise HarnessError(f"the unmutated tree does not build ({kind}):\n{output[-3000:]}")
            state[kind] = record
            self.save_state(state)
        record = dict(record, compiler=self.compiler(kind))
        self.ready[kind] = record
        return record

    def compiler(self, kind):
        """"<id> <version>" of the C++ compiler, as CMake identified it."""
        pattern = os.path.join(self.build_directory(kind), "CMakeFiles", "*", "CMakeCXXCompiler.cmake")
        for path in sorted(glob.glob(pattern)):
            text = read_text(path)
            name = re.search(r'set\(CMAKE_CXX_COMPILER_ID "([^"]*)"\)', text)
            version = re.search(r'set\(CMAKE_CXX_COMPILER_VERSION "([^"]*)"\)', text)
            if name and version:
                return f"{name.group(1)} {version.group(1)}"
        return "unknown"

    # -- one mutant ----------------------------------------------------------
    def tests_of(self, kind, log, deadline, base):
        """What the tests say about the mutant built in that build directory."""
        verdicts, printed, cap = self.test(kind, log, deadline)
        failed = [name for name in base["passed"] if verdicts.get(name, (0, ""))[1] != "passed"]
        result = {"build": kind, "outcome": "killed" if failed else "survives", "failed": failed,
                  # The failed tests that saw a predicate return a wrong result,
                  # and those that crashed.
                  "wrong_results": [name for name in failed
                                    if WRONG_RESULT.search(printed.get(name, ""))],
                  "crashed": [name for name in failed
                              if verdicts.get(name, (0, ""))[1] == "crashed"]}
        if cap:
            result["stopped_by"] = cap
            if not failed:
                raise HarnessError(f"the tests were stopped by {cap} before one of them failed")
        return result

    def require_fresh_objects(self, kind, files, written):
        """Every object file that depends on one of `files` (by the
        dependency files the compiler wrote) must have been compiled after
        those files were written, at `written`. A stale object would be the
        unmutated code, and the mutant would pass for a survivor."""
        # A mutated file as a prerequisite in a dependency file: its path,
        # followed by white space or by the backslash that continues the line.
        named = re.compile("|".join(re.escape(os.sep + file.replace("/", os.sep))
                                    for file in files).join(("(?:", r")(?=\s|\\|$)")))
        directory = self.build_directory(kind)
        dependents, stale = 0, []
        # Only what the compiler wrote for an object (the linker writes
        # dependency files too, and those name objects, not sources).
        for depfile in glob.glob(os.path.join(directory, "**", "*.o.d"), recursive=True):
            with open(depfile, "rb") as handle:
                text = handle.read().decode(errors="replace")
            if named.search(text):
                dependents += 1
                compiled = depfile[:-len(".d")]
                if not os.path.isfile(compiled) or os.stat(compiled).st_mtime_ns < written:
                    stale.append(os.path.relpath(compiled, directory))
        if stale or not dependents:
            raise HarnessError("not compiled again after the mutant was applied: "
                               + (", ".join(sorted(stale)) or "nothing depends on the mutated files"))

    def object_changed(self, kind, base):
        """Whether the object code of the shipped library differs from the
        unmutated build's (None if this compiler's object code is not a
        function of the source alone)."""
        return (self.library_object(kind)[1] != base["object"]
                if base["object_reproducible"] else None)

    def build_mutant(self, kind, mutated, log):
        """Applies the mutant and builds everything in the build directory of
        that kind, going on after errors so that the compiler's whole verdict
        is seen. Returns (built, output, object changed, deadline)."""
        base = self.prepare(kind)
        deadline = time.monotonic() + self.options.time_limit
        self.write(mutated)
        written = max(os.stat(os.path.join(self.source, file)).st_mtime_ns for file in mutated)
        built, output = self.build(kind, log, deadline, keep_going=True)
        if not built:
            return built, output, None, deadline
        self.require_fresh_objects(kind, mutated, written)
        return built, output, self.object_changed(kind, base), deadline

    def judge(self, mutant):
        """The result record of one mutant."""
        log = mutant["id"]
        try:
            os.remove(os.path.join(self.logs, log + ".log"))
        except OSError:
            pass
        result = {"id": mutant["id"], "group": mutant["group"],
                  "description": mutant["description"], "edits": edits_digest(mutant)}
        self.prepare("normal")
        mutated = mutate(mutant, self.read)
        if not all(file.startswith("src/") for file in mutated):
            raise HarnessError("a mutant edits the library's source (src/), nothing else")
        original = {file: self.read(file) for file in mutated}
        try:
            built, output, changed, deadline = self.build_mutant("normal", mutated, log)
            if built:
                result.update(compile=None, object_changed=changed)
                result["tests"] = self.tests_of("normal", log, deadline, self.prepare("normal"))
                return result
            asserts = static_asserts(output, self.source)
            if not asserts:
                raise HarnessError("does not compile, and no static_assert is the reason: "
                                   + first_error(output, self.source))
            result["compile"] = {"asserts": asserts[:1], "count": len(asserts)}
            # What would the tests alone have noticed? The same mutant with
            # every static_assert disabled. (The unmutated tree is restored
            # first: that build directory may have to be set up from it.)
            self.write(original)
            kind = "static_asserts_off"
            built, output, changed, deadline = self.build_mutant(kind, mutated, log)
            if not built:
                result["tests"] = {"build": kind, "outcome": "not_built",
                                   "error": first_error(output, self.source)}
                return result
            result["object_changed"] = changed
            result["tests"] = self.tests_of(kind, log, deadline, self.prepare(kind))
            return result
        finally:
            self.write(original)


def describe(result):
    """One line about a result, for the terminal."""
    if "error" in result:
        return "ERROR: " + result["error"]
    parts = []
    if result["compile"]:
        first = result["compile"]["asserts"][0]
        parts.append(f"stopped by static_assert({first['expression']}) in {first['file']}")
    tests = result["tests"]
    if tests["outcome"] == "killed":
        more = f" and {len(tests['failed']) - 1} more" if len(tests["failed"]) > 1 else ""
        seen = ("wrong results seen" if tests["wrong_results"] else
                "a test crashed" if tests["crashed"] else "no wrong result seen")
        parts.append(f"killed by {tests['failed'][0]}{more} ({seen})")
    elif tests["outcome"] == "survives":
        parts.append("SURVIVES the tests")
    else:
        parts.append("does not build without static_asserts either")
    if result.get("object_changed") is False:
        parts.append("same object code")
    return "; ".join(parts)


# ---------------------------------------------------------------------------
# Commands
# ---------------------------------------------------------------------------

def command_verify(options):
    data = load_mutants()
    problems = []
    for mutant in data["mutants"]:
        try:
            mutate(mutant, lambda file: read_text(os.path.join(ROOT, file)))
        except HarnessError as error:
            problems.append(str(error))
    if problems:
        raise HarnessError("mutants that do not apply exactly once:\n  " + "\n  ".join(problems))
    for file, phrase, _ in WRONG_RESULT_MARKS:
        if phrase not in read_text(os.path.join(ROOT, file)):
            problems.append(f"{file} does not print {phrase!r} any more")
    if problems:
        raise HarnessError("the harness reads these lines of the tests' output to tell a wrong "
                           "result from another failure (WRONG_RESULT_MARKS):\n  "
                           + "\n  ".join(problems))
    print(f"{len(data['mutants'])} mutants, each applies exactly once")


def command_list(options):
    for mutant in selected(load_mutants()["mutants"], options):
        print(f"{mutant['id']:44} {mutant['description']}")


def load_results(path):
    with open(path, encoding="utf-8") as file:
        return json.load(file)


def save_results(path, run, results):
    document = {"format": HARNESS_VERSION, "run": run, "mutants": results}
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path + ".part", "w", encoding="utf-8", newline="\n") as file:
        json.dump(document, file, indent=1, ensure_ascii=False)
        file.write("\n")
    os.replace(path + ".part", path)


def command_run(options):
    started = time.monotonic()
    data = load_mutants()
    chosen = selected(data["mutants"], options)
    scratch = Scratch(options, ROOT)
    # Every mutant of the whole list must apply before anything is built.
    command_verify(options)
    os.makedirs(scratch.logs, exist_ok=True)
    scratch.sync()
    base = scratch.prepare("normal")
    commit, dirty = git_commit(ROOT)
    run = {"commit": commit, "uncommitted_changes": dirty, "tree": scratch.tree,
           "compiler": base["compiler"], "system": f"{platform.system()} {platform.machine()}",
           "build": "Release", "tests": base["passed"], "skipped": base["skipped"],
           "object_code_reproducible": base["object_reproducible"],
           "configuration": scratch.configuration()}
    # Results of earlier runs on the same tree with the same build, by id.
    # They stay in the work directory's file whatever this run selects.
    store = {}
    try:
        previous = load_results(scratch.results_file)
        if all(previous["run"].get(key) == run[key] for key in ("tree", "configuration", "compiler")):
            digests = {mutant["id"]: edits_digest(mutant) for mutant in data["mutants"]}
            store = {r["id"]: r for r in previous["mutants"]
                     if "error" not in r and digests.get(r["id"]) == r["edits"]}
    except (OSError, ValueError, KeyError):
        pass

    def save(path, ids):
        save_results(path, run, [store[m["id"]] for m in data["mutants"]
                                 if m["id"] in store and m["id"] in ids])

    errors, left = 0, 0
    print(f"{len(chosen)} mutants; {base['compiler']}; {len(base['passed'])} tests "
          f"({len(base['skipped'])} skipped); work directory {scratch.work}", flush=True)
    for number, mutant in enumerate(chosen, 1):
        old = store.get(mutant["id"])
        if old:
            old.update(description=mutant["description"], group=mutant["group"])
            print(f"[{number}/{len(chosen)}] {mutant['id']}: (kept) {describe(old)}", flush=True)
            continue
        if options.max_seconds and time.monotonic() - started > options.max_seconds:
            left += 1
            continue
        begun = time.monotonic()
        try:
            result = scratch.judge(mutant)
        except HarnessError as error:
            result = {"id": mutant["id"], "group": mutant["group"],
                      "description": mutant["description"], "edits": edits_digest(mutant),
                      "error": str(error)}
            errors += 1
        store[mutant["id"]] = result
        save(scratch.results_file, set(store))
        print(f"[{number}/{len(chosen)}] {mutant['id']}: {describe(result)} "
              f"({time.monotonic() - begun:.0f} s)", flush=True)
    save(scratch.results_file, set(store))
    if options.out:
        save(options.out, {mutant["id"] for mutant in chosen})
    print(f"results: {options.out or scratch.results_file}")
    if errors:
        raise HarnessError(f"{errors} mutants are in error (see above)")
    if left:
        print(f"stopped by --max-seconds with {left} mutants left; run again to continue")
        return 3
    return 0


def command_merge(options):
    data = load_mutants()
    run, merged = None, {}
    for path in options.results:
        document = load_results(path)
        if run is None:
            run = document["run"]
        for key in ("tree", "commit", "compiler", "system", "tests", "skipped", "configuration"):
            if document["run"].get(key) != run.get(key):
                raise HarnessError(f"{path}: not from the same tree and build as "
                                   f"{options.results[0]} (\"{key}\" differs)")
        for result in document["mutants"]:
            if result["id"] in merged:
                raise HarnessError(f"{path}: {result['id']} is in two result files")
            merged[result["id"]] = result
    wanted = [mutant["id"] for mutant in data["mutants"]]
    missing = [name for name in wanted if name not in merged]
    extra = [name for name in merged if name not in set(wanted)]
    if missing or extra:
        raise HarnessError("the result files do not cover the list: "
                           f"missing {missing or 'none'}, not in the list {extra or 'none'}")
    run = {key: value for key, value in run.items() if key != "configuration"}
    run["date"] = options.date or datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")
    if options.url:
        run["url"] = options.url
    out = options.out or os.path.join(ROOT, RESULTS_FILE)
    save_results(out, run, [merged[name] for name in wanted])
    print(f"{len(wanted)} results: {out}")
    errors = [name for name in wanted if "error" in merged[name]]
    if errors:
        raise HarnessError("mutants in error: " + ", ".join(errors))


# ---------------------------------------------------------------------------
# The published table
# ---------------------------------------------------------------------------

def cell(text):
    return text.replace("|", "\\|").replace("\n", " ")


def code(text):
    return f"`{text}`" if "`" not in text else f"`` {text} ``"


def tests_cell(tests, limit=6):
    """The failing tests in ctest's order; in bold those that saw a wrong result."""
    names = [f"**{code(name)}**" if name in tests["wrong_results"] else
             f"{code(name)} (crashed)" if name in tests["crashed"] else code(name)
             for name in tests["failed"][:limit]]
    more = len(tests["failed"]) - len(names)
    return ", ".join(names) + (f" and {more} more" if more > 0 else "")


def render(data, document):
    """The generated part of docs/mutation.md."""
    run = document["run"]
    results = {result["id"]: result for result in document["mutants"]}
    mutants = data["mutants"]
    notes = {mutant["id"]: mutant.get("note", "") for mutant in mutants}
    origin = {mutant["id"]: mutant.get("from", "") for mutant in mutants}
    rows = [results[mutant["id"]] for mutant in mutants]
    stopped = [r for r in rows if r["compile"]]
    killed = [r for r in rows if r["tests"]["outcome"] == "killed"]
    killed_wrong = [r for r in killed if r["tests"]["wrong_results"]]
    killed_crash = [r for r in killed if r["tests"]["crashed"] and not r["tests"]["wrong_results"]]
    unjudged = [r for r in rows if r["tests"]["outcome"] == "not_built"]
    alive = [r for r in rows if r["tests"]["outcome"] == "survives"]
    alive_stopped = [r for r in alive if r["compile"]]
    alive_free = [r for r in alive if not r["compile"]]
    total = len(rows)

    def share(count):
        return f"{count} of {total} ({100.0 * count / total:.1f}%)"

    where = f"commit `{run['commit'][:12]}`"
    if run.get("uncommitted_changes"):
        where += " with uncommitted changes"
    source = f"[run {run['url'].rstrip('/').split('/')[-1]}]({run['url']})" if run.get("url") \
        else "a run outside the hosted workflow"
    lines = [
        f"Generated by `tools/mutation.py report` from "
        f"[`{os.path.basename(RESULTS_FILE)}`]({os.path.basename(RESULTS_FILE)}): {where}, "
        f"{run['compiler']} on {run['system']}, {run['build']}, {source}, {run.get('date', '')}. "
        f"The quick tier had {len(run['tests'])} tests"
        + (f" ({len(run['skipped'])} more were skipped: "
           + ", ".join(code(name) for name in run["skipped"]) + ")" if run["skipped"] else "")
        + ".",
        "",
        f"**Score.** {total} mutants.",
        "",
        "| | mutants |",
        "|---|--:|",
        f"| stopped at compile time by a `static_assert` | {len(stopped)} |",
        f"| killed by the tests | {len(killed)} |",
        f"| &nbsp;&nbsp;of those, a test saw a wrong result | {len(killed_wrong)} |",
        f"| &nbsp;&nbsp;of those, no wrong result seen, but a test crashed | {len(killed_crash)} |",
        "| &nbsp;&nbsp;of those, neither (another value, another route, a count, a restated "
        f"constant, a check of the integer stage on its own) | "
        f"{len(killed) - len(killed_wrong) - len(killed_crash)} |",
        f"| not killed by any test | {len(alive)} |",
        f"| &nbsp;&nbsp;of those, stopped by a `static_assert` | {len(alive_stopped)} |",
        f"| &nbsp;&nbsp;of those, stopped by nothing | {len(alive_free)} |",
    ]
    if unjudged:
        lines.append("| not judged by the tests: does not build even with every `static_assert` "
                     f"disabled | {len(unjudged)} |")
    lines += [
        "",
        f"The tests alone kill {share(len(killed))}, {share(len(killed_wrong))} by a wrong result. "
        f"The tests and the `static_assert`s together stop {share(total - len(alive_free))}.",
        "",
    ]
    for group in data["groups"]:
        members = [r for r in rows if r["group"] == group["id"]]
        if not members:
            continue
        lines += [f"### {group['title']}", ""]
        if group.get("text"):
            lines += [group["text"], ""]
        lines += ["| mutant | what is changed | compile time | tests | failing tests |",
                  "|---|---|---|---|---|"]
        for r in members:
            if r["compile"]:
                first = r["compile"]["asserts"][0]
                more = r["compile"]["count"] - 1
                compile_cell = (f"stopped: {code(first['expression'])} in {code(first['file'])}"
                                + (f" and {more} more" if more else ""))
            else:
                compile_cell = "compiles"
            tests = r["tests"]
            same = " (same object code)" if r.get("object_changed") is False else ""
            if tests["outcome"] == "killed":
                seen = ("wrong results" if tests["wrong_results"] else
                        "crash" if tests["crashed"] else "no wrong result")
                verdict, failing = f"killed, {seen}{same}", tests_cell(tests)
            elif tests["outcome"] == "survives":
                verdict, failing = "**survives**" + same, ""
            else:
                verdict, failing = "not built", cell(tests["error"])
            what = r["description"] + (f" ({origin[r['id']]})" if origin[r["id"]] else "")
            lines.append(f"| {code(r['id'])} | {cell(what)} | {cell(compile_cell)} | {verdict} | "
                         f"{failing} |")
        lines.append("")

    lines += ["### Mutants the tests do not kill", ""]
    if not alive:
        lines += ["None.", ""]
    for title, members in (("Stopped by a `static_assert` only", alive_stopped),
                           ("Stopped by nothing", alive_free)):
        if not members:
            continue
        lines += [f"**{title}** ({len(members)}):", ""]
        for r in members:
            note = notes[r["id"]] or "**No explanation recorded.**"
            lines.append(f"- {code(r['id'])}: {r['description']}. {note}")
        lines.append("")

    single = {}
    for r in killed:
        if len(r["tests"]["failed"]) == 1:
            single.setdefault(r["tests"]["failed"][0], []).append(r["id"])
    lines += ["### Mutants a single test kills", ""]
    if single:
        lines += ["Each of these is killed by one test only, the one named.", ""]
        for name in run["tests"]:
            if name in single:
                lines.append(f"- {code(name)}: " + ", ".join(code(i) for i in single[name]))
    else:
        lines.append("None.")
    return "\n".join(lines) + "\n"


def stale_reasons(data, document):
    """Why the result file is not about the list of mutants, if it is not."""
    listed = {mutant["id"]: mutant for mutant in data["mutants"]}
    recorded = {result["id"]: result for result in document["mutants"]}
    reasons = [f"{name}: in {MUTANTS_FILE}, no result" for name in listed if name not in recorded]
    reasons += [f"{name}: a result, not in {MUTANTS_FILE}" for name in recorded if name not in listed]
    for name, mutant in listed.items():
        result = recorded.get(name)
        if result and "error" in result:
            reasons.append(f"{name}: the recorded result is an error: {result['error']}")
        elif result and (result["description"] != mutant["description"] or
                         result["group"] != mutant["group"]):
            reasons.append(f"{name}: the description or the group differs from the recorded one")
    return reasons


def command_report(options):
    data = load_mutants()
    results_path = options.results or os.path.join(ROOT, RESULTS_FILE)
    table_path = os.path.join(ROOT, TABLE_FILE)
    remedy = ("run the workflow \"Mutation\" (or tools/mutation.py run), then "
              "tools/mutation.py merge and tools/mutation.py report")
    try:
        document = load_results(results_path)
    except OSError as error:
        raise HarnessError(f"{error}: {remedy}")
    reasons = stale_reasons(data, document)
    if reasons:
        raise HarnessError(f"{RESULTS_FILE} is not about the mutants of {MUTANTS_FILE}:\n  "
                           + "\n  ".join(reasons) + f"\n{remedy}")
    page = read_text(table_path).replace("\r\n", "\n")
    start, end = page.find(BEGIN), page.find(END)
    if start < 0 or end < start:
        raise HarnessError(f"{TABLE_FILE} has no mutation-table markers")
    wanted = page[:start + len(BEGIN)] + "\n" + render(data, document) + page[end:]
    if options.check:
        if page != wanted:
            raise HarnessError(f"{TABLE_FILE} is out of date: run tools/mutation.py report")
        print(f"{TABLE_FILE} lists the {len(data['mutants'])} mutants of {MUTANTS_FILE}")
    else:
        with open(table_path, "w", encoding="utf-8", newline="\n") as file:
            file.write(wanted)
        print(f"wrote {TABLE_FILE}")
    unexplained = [r["id"] for r in document["mutants"]
                   if r["tests"]["outcome"] == "survives" and
                   not {m["id"]: m for m in data["mutants"]}[r["id"]].get("note")]
    if unexplained:
        raise HarnessError("mutants that the tests do not kill and that have no \"note\" in "
                           f"{MUTANTS_FILE}: " + ", ".join(unexplained))


def parse_arguments():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("verify", help="every mutant applies exactly once")
    for name, text in (("list", "print the mutants"), ("run", "judge mutants")):
        sub = commands.add_parser(name, help=text)
        sub.add_argument("--only", action="append", metavar="PATTERN",
                         help="only the mutants whose id matches (shell wildcards; repeatable, "
                         "or separated by commas)")
        sub.add_argument("--shard", metavar="I/N",
                         help="only every N-th of them, starting with the I-th (from 0)")
    run = commands.choices["run"]
    run.add_argument("--work", help="scratch directory for the copy of the tree, the builds, the "
                     "logs and the results (default: build-mutation in the repository)")
    run.add_argument("--out", help="also write the results to this file")
    run.add_argument("--jobs", type=int, default=4, help="parallel compilations and tests (default 4)")
    run.add_argument("--time-limit", type=float, default=900.0,
                     help="seconds for one build and test of one mutant (default 900)")
    run.add_argument("--memory-limit-mb", type=int, default=1024,
                     help="resident memory of any one process (default 1024; 0: no limit)")
    run.add_argument("--max-seconds", type=float, default=0.0,
                     help="start no further mutant after this many seconds (default: no limit)")
    run.add_argument("--cc", help="C compiler"), run.add_argument("--cxx", help="C++ compiler")
    run.add_argument("--cmake-arg", action="append", default=[],
                     help="extra argument for the CMake configurations (repeatable)")
    merge = commands.add_parser("merge", help="join the result files of one run")
    merge.add_argument("results", nargs="+", help="result files written by `run`")
    merge.add_argument("--out", help=f"default: {RESULTS_FILE}")
    merge.add_argument("--url", help="where the run can be looked up")
    merge.add_argument("--date", help="date of the run (default: today, UTC)")
    report = commands.add_parser("report", help=f"write the table of {TABLE_FILE}")
    report.add_argument("--results", help=f"default: {RESULTS_FILE}")
    report.add_argument("--check", action="store_true", help="write nothing; fail if out of date")
    return parser.parse_args()


def main():
    options = parse_arguments()
    handler = {"verify": command_verify, "list": command_list, "run": command_run,
               "merge": command_merge, "report": command_report}[options.command]
    try:
        return handler(options) or 0
    except HarnessError as error:
        print(f"mutation.py: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
