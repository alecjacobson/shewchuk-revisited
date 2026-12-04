#!/usr/bin/env python3
"""Mutation harness: which wrong versions of the library are stopped, and by what?

    tools/mutation.py verify           # every mutant applies exactly once; builds nothing
    tools/mutation.py list             # the mutants
    tools/mutation.py run [--only PATTERN] [--shard I/N] [--jobs N] ...
    tools/mutation.py merge SHARD.json ... [--url URL]
    tools/mutation.py report [--check]
    tools/mutation.py clean [--work DIRECTORY]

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
     that is not finite: by the oracle, or by a relation between two
     results that cannot both be exact) and which crashed. A test can also
     fail because a value, a route, a count or a restated constant is not
     what it expects, or because a filter is beyond its error bound on a
     call whose sign is right, which pins the code or its bounds without
     showing a wrong result of the mutant. Only a
     test that ran to its end and that ctest reported as failed counts. A
     test that ctest stopped at the test's own time limit is recorded apart,
     and a mutant on which that happens and no test fails has no verdict;
  3. whether the object code of the shipped library changed at all.

`merge` joins the result files of the shards of one run into
docs/mutation-results.json, and `report` writes the table and the score of
docs/mutation.md from that file and the notes of tools/mutants.json.
`report --check` (the test `mutation.table`) fails if the page is not what
the two files give, if they do not list the same mutants, or if a mutant's
edits are not the ones that were run.

These are errors: a mutant that does not apply exactly once; one that fails
to compile for a reason other than a static_assert; a build or a test run
that a cap of the harness stopped (the tests that had not finished have no
verdict, so the mutant has none). An error is reported, the command fails,
and the result is neither kept for a later run nor accepted by `merge` and
`report`. A mutant is never skipped.

The run is deterministic (one mutant at a time, verdicts by ctest's test
order, the assertions sorted) and resumable: results are kept in the work
directory under the digest of the tree, of the mutant and of the build, and
a later run judges only what is missing (--again judges the selected mutants
once more).

The work directory (--work, default build-mutation in the repository) is
the only place `run` writes to. It has to be a directory the harness made
(it holds the file "made-by-mutation.py"), a new one or an empty one; the
repository, a directory that contains it and a place inside it that git
does not ignore are refused. One run at a time uses a work directory.
`clean` removes what the harness put there.

Caps: --jobs (parallel compilations and tests, default 4); --time-limit
(seconds for one pass over one mutant, its build and its tests, default
900; a mutant that a static_assert stops takes two passes, and the build
and the tests of the unmutated tree, once per work directory and kind of
build, may take four times as long); --memory-limit-mb (resident memory of
any one process, default 1024); --max-seconds (start no further mutant
after this long; exit status 3 if some are left). SIGINT, SIGTERM and
SIGHUP stop the run and the build or the tests it is waiting for.

Needs git, CMake 3.20, make, GCC or clang, and (`run`, `clean`) a POSIX
system. Exit status: 0 done, 1 a mutant or the unmutated tree is in error,
2 usage (also: a work directory that is refused or in use), 3 stopped by
--max-seconds with mutants left.
"""
import argparse
import contextlib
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
# 2: "failed" holds only the tests that ctest reported as failed; a test that
# ctest stopped at its time limit is in "timed_out"; a test run that a cap of
# the harness stopped is an error, not a record.
# 3: "wrong_results" also holds a metamorphic test that reported a violated
# relation between results for finite coordinates, the replay of the fuzz
# seeds if a seed returned a wrong sign or a value that is not finite, and
# the check of the filters if the test-only build returned a wrong sign
# (WRONG_RESULT_MARKS). A record of version 2 lists such a test as failed
# without a wrong result.
# 4: "wrong_results" also holds library.input_domain and
# library.lto_fast_math_caller if the sign-returning form of a predicate
# returned an int that is not the exact sign for finite coordinates
# (WRONG_RESULT_MARKS). A record of version 3 lists such a test as failed
# without a wrong result.
HARNESS_VERSION = 4
# Files that take no part in the build of the library and of the tests: a
# change to them leaves the recorded results of the mutants valid. A test
# that the harness runs may still read one of them (ci.all_legs reads the
# workflow under .github/, fuzz.planted_tool the list of mutants and this
# file). No mutant of src/ changes what such a test says, but a change to
# the file can make it fail on the unmutated tree, and it would then "kill"
# every mutant that is judged afterwards. So the record that the unmutated
# tree passes its tests is kept under a digest of every file of the tree,
# these included (Scratch.load_state): after a change to any of them the
# tests of the unmutated tree are run again before a mutant is judged.
NOT_BUILT_PREFIXES = ("docs/", ".github/")
NOT_BUILT_FILES = (MUTANTS_FILE, "tools/mutation.py", "tools/test_mutation.py")
# The work directory: the file that says the harness made it, the file that
# is locked while a run uses it, and everything else the harness puts there.
WORK_MARKER = "made-by-mutation.py"
WORK_LOCK = "lock"
WORK_ENTRIES = ("src", "build", "build-no-static-assert", "logs", "no_static_assert.h",
                "state.json", "state.json.part", "results.json", "results.json.part")
# The harness's own consistency check is about the published table, which no
# mutant of the source can change. The tests of the coverage list compare
# that list with the text of the source: coverage.list fails for a mutant
# that edits a line or a declaration the list names, whatever the mutant
# computes, and would turn a mutant that survives into one that is killed.
EXCLUDED_TESTS = "^(mutation|coverage)[.]"
LIBRARY_TARGET = "shewchuk_predicates"
POLL_SECONDS = 2.0
# How a test says that a predicate returned a WRONG RESULT for finite
# coordinates (a sign that is not the exact one, or a value that is not
# finite), as opposed to another value, another route, a count or a restated
# constant. Each entry: the pattern in the test's output, and the texts the
# pattern rests on, each with the file it stands in (`verify` fails if one is
# not there any more, so that a reworded test cannot silently stop being
# read).
WRONG_RESULT_MARKS = (
    (r"^FAIL: \d+ results disagree with the exact oracle",
     (("tests/differential.cpp", "FAIL: %ld results disagree with the exact oracle"),)),
    (r"^WRONG in .*: the library returns",
     (("tests/test_input_domain.cpp", "WRONG in %s: the library returns"),)),
    # The same test compares the int of the sign-returning form with the
    # exact sign on every finite case it judges, and prints how often they
    # differ (nothing if they never do).
    (r"^[1-9]\d* results of the sign-returning form are not the exact sign",
     (("tests/test_input_domain.cpp",
       "%ld results of the sign-returning form are not the exact sign"),)),
    (r"^wrong sign: a=", (("tests/test_orient2d_first_test.cpp", "wrong sign: a="),)),
    (r"^\d+ cases, [1-9]\d* wrong signs",
     (("tests/test_lto_caller.cpp", "%ld cases, %ld wrong signs"),)),
    # The same corpus through the sign-returning form of the same caller.
    (r"^the sign-returning form: [1-9]\d* of \d+ ints are not the exact sign",
     (("tests/test_lto_caller.cpp",
       "the sign-returning form: %ld of %ld ints are not the exact sign"),)),
    # library.filter_soundness: besides the filters, the test compares the
    # sign that the test-only build returns with the sign of the exact
    # determinant, on the corpus, on the rescaled slice and on the
    # constructed inputs, and prints how often they differ. (Its negative
    # control, which runs a build with loosened constants, ends before that
    # line and words its count differently.)
    (r"^wrong signs of the test-only build: [1-9]\d*",
     (("tests/test_filter_soundness.cpp", "wrong signs of the test-only build: %ld"),
      ("tests/test_filter_soundness.cpp",
       "The build under test returns a wrong sign on %ld of the %ld rows."))),
    # library.metamorphic.<predicate>: a relation between results is violated.
    # No oracle is asked: the signs that two calls returned for finite
    # coordinates cannot both be exact (or the one call of an anchor, of a
    # case that is zero by construction, or of `forms`, where the two
    # functions of the library disagree about one input). Two relations are
    # left out. `not-finite` is about coordinates that are not finite. Under
    # `interfaces` two entry points returned another double or another sign,
    # and the line does not say which: another double with the same sign is
    # another value, not a wrong one.
    # The test describes the first two violations of every relation, twelve
    # in all, and a test is one predicate (--predicate), so that the two
    # relations left out fill at most four of the twelve: if any other
    # relation is violated, a line of it is printed. The lines are not
    # printed by the negative controls (--expect-violations).
    # (The name of a relation is read up to its comma, whatever characters a
    # later relation has in its name.)
    (r"^VIOLATION of (?!interfaces,|not-finite,)[^,\n]+, in ",
     (("tests/test_metamorphic.cpp",
       "VIOLATION of %s, in %s, case %lld of %s, after %lld calls: %s returned sign %d "),
      ("tests/test_metamorphic.cpp", "if (t.violations > 2 || reports_.size() >= 12) return;"),
      ("tests/test_metamorphic.cpp", "if (!reports_.empty() && !options_.expect_violations) {"),
      ("tests/CMakeLists.txt", "test_metamorphic quick --predicate ${predicate})"),
      ("tests/test_metamorphic.cpp", '"interfaces",'),
      ("tests/test_metamorphic.cpp", '"not-finite",'))),
    # fuzz.seed_corpus: a seed violates the property of the fuzz target with
    # a wrong sign or with a value that is not finite, from the shipped
    # library (either of its two forms) or from the build with the portable
    # limb arithmetic. The other ways the replay can fail are not wrong
    # results: a filter beyond its error bound on a call that returned the
    # exact sign, a route that is not allowed, another value from another
    # build, the contract for coordinates that are not finite, and what is
    # required of the corpus as a whole (a route without a seed, no seed
    # close enough to an error bound, a seed that is not in normal form).
    # The property names the first of its checks that fails, and the checks
    # of the shipped library's sign come first. (The negative control of the
    # replay words its wrong signs differently: they are the 1996 code's.)
    # (The name of the seed's file may hold any character, and the line may
    # end with a carriage return.)
    (r"^(?:[^\n]*: )?PROPERTY VIOLATED: (?:"
     r"WRONG SIGN: the library's value does not have the exact sign|"
     r"WRONG SIGN from the build with the portable limb arithmetic|"
     r"the coordinates are finite and the library returns a value that is not|"
     r"the sign-returning function does not return the exact sign)\r?$",
     (("tests/fuzz/fuzz_property.cpp", 'std::fprintf(out, "PROPERTY VIOLATED: %s\\n'),
      ("tests/fuzz/fuzz_replay.cpp", 'std::printf("%s: ", path.filename().string().c_str());'),
      ("tests/fuzz/fuzz_property.cpp",
       '"WRONG SIGN: the library\'s value does not have the exact sign"'),
      ("tests/fuzz/fuzz_property.cpp",
       '"WRONG SIGN from the build with the portable limb arithmetic"'),
      ("tests/fuzz/fuzz_property.cpp",
       '"the coordinates are finite and the library returns a value that is not"'),
      ("tests/fuzz/fuzz_property.cpp",
       '"the sign-returning function does not return the exact sign"'))),
)
WRONG_RESULT = re.compile("|".join(mark[0] for mark in WRONG_RESULT_MARKS), re.M)


class HarnessError(Exception):
    """A mutant, the unmutated tree or a result is in error (exit status 1)."""


class UsageError(HarnessError):
    """The command line asks for something the harness does not do (exit status 2)."""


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
                raise UsageError(f"--only {pattern}: no mutant has such an id")
        chosen = [m for m in chosen if any(fnmatch.fnmatchcase(m["id"], p) for p in patterns)]
    if options.shard:
        match = re.fullmatch(r"(\d+)/(\d+)", options.shard)
        if not match or not int(match.group(1)) < int(match.group(2)):
            raise UsageError("--shard I/N needs 0 <= I < N")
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
    reap(process)


def reap(process):
    """Waits for a command that was killed, without Popen.wait().

    Popen.wait(timeout) takes a lock of the Popen object. An exception that
    a signal raises there, after the lock is taken and before the `try` that
    gives it back, leaves the lock taken, and Popen.wait() would then wait
    for it for good: a harness that was told to stop would kill its command
    and never end."""
    if process.returncode is not None:
        return
    try:
        _, status = os.waitpid(process.pid, 0)
    except ChildProcessError:  # it has been waited for
        return
    process.returncode = (-os.WTERMSIG(status) if os.WIFSIGNALED(status)
                          else os.WEXITSTATUS(status))


# The signals that end the harness as an exception in the main thread: SIGINT
# as Python delivers it, SIGTERM and SIGHUP after stop_on_signals().
STOPPING_SIGNALS = tuple(getattr(signal, name) for name in ("SIGINT", "SIGTERM", "SIGHUP")
                         if hasattr(signal, name))


@contextlib.contextmanager
def signals_held():
    """Holds the signals that stop the harness back while a command is started.

    run_capped() kills the command it waits for when an exception ends it.
    An exception that a signal raises inside subprocess.Popen(), after the
    command has started and before run_capped() has its process, would leave
    the command running in a session of its own, with no cap on it and
    nothing that waits for it. So inside this block such a signal is only
    noted, and it is sent again when the block ends: the caller has the
    process by then, or the command never started. Only a signal whose
    handler is a Python function raises an exception, so no other is
    touched: one that is ignored stays ignored, which is what the command
    inherits. A handler is put back only where the block's own is still in
    place: the handler of stop_on_signals() ignores the signals from then
    on, and that is not undone. Outside the main thread, where Python lets
    no handler be set, nothing is held."""
    noted, before = [], {}

    def note(number, frame):
        noted.append(number)

    try:
        for number in STOPPING_SIGNALS:
            try:
                if callable(signal.getsignal(number)):
                    before[number] = signal.signal(number, note)
            except ValueError:  # not the main thread
                break
        yield
    finally:
        for number, handler in before.items():
            if signal.getsignal(number) is note:
                signal.signal(number, handler)
        if noted:
            signal.raise_signal(noted[0])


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
        process = None
        try:
            with signals_held():
                process = subprocess.Popen(command, cwd=cwd, stdout=out, stderr=subprocess.STDOUT,
                                           stdin=subprocess.DEVNULL, env=environment,
                                           start_new_session=True)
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
            if process is not None:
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


def stop_on_signals():
    """SIGTERM and SIGHUP end the harness the way SIGINT does: as an exception
    in the main thread, so that run_capped() kills the command it is waiting
    for with all its processes (a build that outlived the harness would run
    on with no cap on it) and the mutated files of the copy are restored. The
    exit status is 128 plus the signal's number."""
    signals = [getattr(signal, name) for name in ("SIGTERM", "SIGHUP") if hasattr(signal, name)]

    def stop(number, frame):
        for other in signals:  # a second signal must not interrupt the cleaning up
            signal.signal(other, signal.SIG_IGN)
        print(f"mutation.py: stopped by signal {number}", file=sys.stderr)
        raise SystemExit(128 + number)

    for number in signals:
        signal.signal(number, stop)


# ---------------------------------------------------------------------------
# The work directory
# ---------------------------------------------------------------------------

def contains(directory, path):
    """Whether `path` is `directory` or lies inside it (both resolved)."""
    return path == directory or path.startswith(directory.rstrip(os.sep) + os.sep)


def claim_work_directory(work, root):
    """Makes `work` the harness's own directory, or refuses. The harness
    deletes and overwrites files there, so it must be a directory that the
    harness made (it holds the marker file), a new one or an empty one, and it
    must not be the repository, contain it, or be a part of it that git does
    not ignore (its files would be taken for files of the tree)."""
    if re.search(r"\s", work):
        raise UsageError(f"the work directory may not contain white space: {work}")
    if contains(work, root):
        raise UsageError(f"the work directory may not be the repository or a directory that "
                         f"contains it: {work}")
    if contains(root, work):
        inside = os.path.join(os.path.relpath(work, root), WORK_MARKER)
        ignored = subprocess.run(["git", "-C", root, "check-ignore", "-q", "--", inside],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
        if ignored != 0:
            raise UsageError(f"the work directory is inside the repository and git does not "
                             f"ignore it: {work}")
    marker = os.path.join(work, WORK_MARKER)
    if os.path.lexists(work):
        if os.path.islink(work) or not os.path.isdir(work):
            raise UsageError(f"the work directory is not a directory: {work}")
        if not os.path.isfile(marker) and os.listdir(work):
            raise UsageError(f"{work} is not empty and was not made by this harness (it has no "
                             f"file \"{WORK_MARKER}\"): the harness deletes files in its work "
                             f"directory, so name a new or an empty one")
    os.makedirs(work, exist_ok=True)
    if not os.path.isfile(marker):
        write_text(marker, "The work directory of tools/mutation.py: a copy of the tree, its "
                           "builds, logs and results.\n`tools/mutation.py clean --work "
                           "DIRECTORY` removes them.\n")


def lock_work_directory(work):
    """One run at a time: returns the open, locked lock file of the work
    directory. The lock ends with the process."""
    import fcntl  # POSIX only, as `run` is; `report` has to work everywhere
    handle = open(os.path.join(work, WORK_LOCK), "a+")
    try:
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        handle.close()
        raise UsageError(f"another tools/mutation.py is using the work directory {work}")
    except OSError as error:
        handle.close()
        raise UsageError(f"the work directory {work} cannot be locked: {error}")
    return handle


def work_directory(options, root):
    return os.path.realpath(options.work or os.path.join(root, "build-mutation"))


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
    """{test name: (number, verdict)} from ctest's output, for the tests that
    ctest reported on. The verdict is "passed", "skipped", "failed" (the test
    ran to its end and did not pass), "crashed" (the test process was ended by
    a signal), "timed_out" (ctest stopped the test at the test's own time
    limit) or "not_run" (ctest could not start it). A status that is none of
    these is an error: it is not taken for a failure."""
    verdicts = {}
    for number, name, status in TEST_LINE.findall(output):
        status = " ".join(status.replace("*", " ").split())
        if status == "Passed":
            verdict = "passed"
        elif status.startswith("Skipped"):
            verdict = "skipped"
        elif status.startswith("Not Run"):
            verdict = "not_run"
        elif status.startswith("Timeout"):
            verdict = "timed_out"
        elif "Exception" in status or "aborted" in status:
            verdict = "crashed"
        elif status.startswith("Failed"):
            verdict = "failed"
        else:
            raise HarnessError(f"ctest's verdict on the test {name} was not understood: {status!r}")
        verdicts[name] = (int(number), verdict)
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


def tree_digest(root, files, every_file=False):
    """A digest of the files that take part in the build, or of every file."""
    digest = hashlib.sha256()
    for file in files:
        if every_file or takes_part_in_build(file):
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


# A test that fails on a mutant for what the mutant costs, not for what it
# computes, is left out as well: the budget gate (docs/budgets.md) fails when
# the code or a stack frame of the library has another size than the recorded
# one, and would count as a kill by a test that saw no wrong value.
NOT_ABOUT_RESULTS = "^library[.]budgets$"


def ctest_command(directory, jobs):
    """The quick tier of a build tree, without the tests the harness leaves out."""
    return ["ctest", "--test-dir", directory, "-j", str(jobs),
            "-E", f"{EXCLUDED_TESTS}|{NOT_ABOUT_RESULTS}"]


class Scratch:
    """A copy of the tree and two build directories of it: "normal", and
    "static_asserts_off", in which every static_assert of the C++ code is
    disabled by a macro."""

    BUILDS = ("normal", "static_asserts_off")

    def __init__(self, options, root):
        """Claims and locks the work directory (see claim_work_directory):
        nothing below writes or deletes outside it."""
        self.options, self.root = options, os.path.realpath(root)
        self.work = work_directory(options, self.root)
        self.source = os.path.join(self.work, "src")
        self.logs = os.path.join(self.work, "logs")
        self.state_file = os.path.join(self.work, "state.json")
        self.results_file = os.path.join(self.work, "results.json")
        claim_work_directory(self.work, self.root)
        self.lock = lock_work_directory(self.work)
        if os.path.islink(self.source):
            raise UsageError(f"the copy of the tree is a symbolic link: {self.source}")
        self.files = tree_files(self.root)
        inside = [file for file in self.files
                  if contains(self.work, os.path.realpath(os.path.join(self.root, file)))]
        if inside:
            raise UsageError(f"files of the tree lie in the work directory {self.work}: "
                             + ", ".join(inside[:3]))
        self.tree = tree_digest(self.root, self.files)
        # What the tests of the unmutated tree were run on: every file.
        self.whole_tree = tree_digest(self.root, self.files, every_file=True)
        os.makedirs(self.logs, exist_ok=True)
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
        content differs (a file left mutated by an interrupted run is one).
        Files of the copy that the tree does not have are deleted: the copy
        is the harness's own, in a work directory that __init__ has claimed."""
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
        """({name: (number, verdict)}, {name: what a test that did not pass
        printed}) of the quick tier: a verdict for every test, or an error.
        Tests that a cap of the harness cut off have no verdict, and those
        that had not started are not even in ctest's output, so a test run
        that a cap stopped says nothing about what was tested."""
        directory = self.build_directory(kind)
        last = os.path.join(directory, "Testing", "Temporary", "LastTest.log")
        if os.path.isfile(last):
            os.remove(last)
        command = ctest_command(directory, self.options.jobs)
        status, output, cap = self.command(command, directory, log, deadline)
        if cap:
            done = len(TEST_LINE.findall(output))
            raise HarnessError(f"the tests were stopped by {cap} after {done} of them had "
                               "finished: no verdict (see --time-limit and --memory-limit-mb)")
        verdicts = test_verdicts(output)
        total = TEST_TOTAL.search(output)
        if (not total or int(total.group(1)) != len(verdicts) or
                (status == 0) != all(v in ("passed", "skipped") for _, v in verdicts.values())):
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
        return verdicts, printed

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
        same = (state.get("tree") == self.tree and state.get("whole_tree") == self.whole_tree
                and state.get("configuration") == self.configuration())
        return state if same else {}

    def save_state(self, state):
        state.update(tree=self.tree, whole_tree=self.whole_tree,
                     configuration=self.configuration())
        with open(self.state_file + ".part", "w", encoding="utf-8") as file:
            json.dump(state, file, indent=1)
        os.replace(self.state_file + ".part", self.state_file)

    def prepare(self, kind):
        """Configures and builds the unmutated tree in the build directory of
        that kind and requires every test to pass (once per state of the
        tree, every file of it, and configuration; a later run trusts the
        record). Returns the record:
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
            try:
                verdicts, _ = self.test(kind, log, deadline)
            except HarnessError as error:
                raise HarnessError(f"the unmutated tree ({kind}): {error}")
            failed = sorted(f"{name} ({verdict})" for name, (_, verdict) in verdicts.items()
                            if verdict not in ("passed", "skipped"))
            if failed:
                raise HarnessError(f"the unmutated tree fails its tests ({kind}): "
                                   + ", ".join(failed))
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
        """What the tests say about the mutant built in that build directory.
        `base` is the record of the unmutated tree in the same build directory.

        "failed" are the tests that pass on the unmutated tree and that ctest
        reported as failed on the mutant, crashes included: tests that ran to
        their end. A test that ctest stopped at the test's own time limit is
        in "timed_out": the mutant may hang it, or the machine may have been
        too slow, and the harness cannot tell which. The outcome is "killed"
        if a test failed, "timed_out" (no verdict) if none failed and one was
        stopped, "survives" if every test passed. Anything else is an error."""
        verdicts, printed = self.test(kind, log, deadline)
        expected = base["passed"] + base["skipped"]
        if sorted(verdicts) != sorted(expected):
            raise HarnessError("ctest did not report on the tests of the unmutated tree: "
                               + ", ".join(sorted(set(verdicts) ^ set(expected))))
        of = {name: verdicts[name][1] for name in base["passed"]}
        unexpected = [f"{name} ({verdict})" for name, verdict in of.items()
                      if verdict not in ("passed", "failed", "crashed", "timed_out")]
        if unexpected:
            raise HarnessError("tests that pass on the unmutated tree neither passed nor "
                               "failed: " + ", ".join(unexpected))
        failed = [name for name in base["passed"] if of[name] in ("failed", "crashed")]
        timed_out = [name for name in base["passed"] if of[name] == "timed_out"]
        return {"build": kind,
                "outcome": "killed" if failed else "timed_out" if timed_out else "survives",
                "failed": failed,
                # The failed tests that saw a predicate return a wrong result,
                # and those that crashed.
                "wrong_results": [name for name in failed
                                  if WRONG_RESULT.search(printed.get(name, ""))],
                "crashed": [name for name in failed if of[name] == "crashed"],
                "timed_out": timed_out}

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
    stopped = (f"ctest stopped {', '.join(tests['timed_out'])} at the time limit of the test"
               if tests.get("timed_out") else "")
    if tests["outcome"] == "killed":
        more = f" and {len(tests['failed']) - 1} more" if len(tests["failed"]) > 1 else ""
        seen = ("wrong results seen" if tests["wrong_results"] else
                "a test crashed" if tests["crashed"] else "no wrong result seen")
        parts.append(f"killed by {tests['failed'][0]}{more} ({seen})")
        if stopped:
            parts.append(stopped)
    elif tests["outcome"] == "timed_out":
        parts.append(f"NO VERDICT: no test failed, and {stopped}")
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

def missing_marks(read):
    """The texts of WRONG_RESULT_MARKS that are not in their files any more,
    as lines for a message. `read(file)` gives the text of a file of the tree."""
    problems = []
    for _, texts in WRONG_RESULT_MARKS:
        for file, text in texts:
            try:
                found = text in read(file)
            except OSError:
                found = False
            if not found:
                problems.append(f"{file} does not have {text!r} any more")
    return problems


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
    problems = missing_marks(lambda file: read_text(os.path.join(ROOT, file)))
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


def in_order_of(names, tests):
    """Whether `names` are some of `tests`, each once, in the order of `tests`."""
    return names == [name for name in tests if name in set(names)]


def record_problems(result, tests):
    """Why a recorded result is not one that this version of the harness
    writes for a mutant it has judged; [] if it is one. `tests` are the tests
    of the run, in ctest's order. `run` keeps only such records for a later
    run, and `merge` and `report` accept no others."""
    if "error" in result:
        return [f"the recorded result is an error: {result['error']}"]
    problems = []
    try:
        record, stopped = result["tests"], result["compile"]
        for key in ("id", "group", "description", "edits"):
            if not isinstance(result[key], str):
                problems.append(f"\"{key}\" is not a text")
        if stopped is not None and not (stopped["asserts"] and stopped["asserts"][0]["file"]
                                        and stopped["count"] >= 1):
            problems.append("stopped at compile time, and no static_assert is named")
        if record["build"] != ("static_asserts_off" if stopped else "normal"):
            problems.append(f"the tests ran on the build \"{record['build']}\"")
        if "stopped_by" in record:
            problems.append(f"the tests were stopped by {record['stopped_by']}: that is no "
                            "verdict on the mutant")
        if record["outcome"] == "not_built":
            if not stopped or not isinstance(record["error"], str):
                problems.append("\"not_built\" is the outcome of a mutant that a static_assert "
                                "stops and that does not build without it either")
            return problems
        failed, timed_out = record["failed"], record["timed_out"]
        if (not in_order_of(failed, tests) or not in_order_of(timed_out, tests)
                or set(failed) & set(timed_out)):
            problems.append("\"failed\" and \"timed_out\" are not tests of the run, each once, "
                            "in ctest's order")
        for key in ("wrong_results", "crashed"):
            if not in_order_of(record[key], failed):
                problems.append(f"\"{key}\" names tests that did not fail")
        outcome = "killed" if failed else "timed_out" if timed_out else "survives"
        if record["outcome"] != outcome:
            problems.append(f"the outcome \"{record['outcome']}\" is not the one its tests give "
                            f"(\"{outcome}\")")
    except (KeyError, IndexError, TypeError, AttributeError) as error:
        problems.append(f"not a record of this version of the harness "
                        f"({type(error).__name__}: {error})")
    return problems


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
    # Every mutant of the whole list must apply before anything is built.
    command_verify(options)
    scratch = Scratch(options, ROOT)
    scratch.sync()
    base = scratch.prepare("normal")
    commit, dirty = git_commit(ROOT)
    run = {"commit": commit, "uncommitted_changes": dirty, "tree": scratch.tree,
           "compiler": base["compiler"], "system": f"{platform.system()} {platform.machine()}",
           "build": "Release", "tests": base["passed"], "skipped": base["skipped"],
           "object_code_reproducible": base["object_reproducible"],
           "configuration": scratch.configuration()}
    # Results of earlier runs on the same tree with the same build, by id.
    # They stay in the work directory's file whatever this run selects. An
    # error is not a result: such a mutant is judged again.
    store = {}
    try:
        previous = load_results(scratch.results_file)
        if previous["format"] == HARNESS_VERSION and all(
                previous["run"].get(key) == run[key]
                for key in ("tree", "configuration", "compiler", "tests")):
            digests = {mutant["id"]: edits_digest(mutant) for mutant in data["mutants"]}
            store = {r["id"]: r for r in previous["mutants"]
                     if not record_problems(r, run["tests"]) and digests.get(r["id"]) == r["edits"]}
    except (OSError, ValueError, KeyError, TypeError):
        pass

    def save(path, ids):
        save_results(path, run, [store[m["id"]] for m in data["mutants"]
                                 if m["id"] in store and m["id"] in ids])

    errors, left = 0, 0
    print(f"{len(chosen)} mutants; {base['compiler']}; {len(base['passed'])} tests "
          f"({len(base['skipped'])} skipped); work directory {scratch.work}", flush=True)
    for number, mutant in enumerate(chosen, 1):
        old = None if options.again else store.get(mutant["id"])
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
    undecided = [mutant["id"] for mutant in chosen
                 if store.get(mutant["id"], {}).get("tests", {}).get("outcome") == "timed_out"]
    if undecided:
        print("no verdict (no test failed, and ctest stopped a test at the test's time limit): "
              + ", ".join(undecided) + "; --again judges them once more")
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
        if document.get("format") != HARNESS_VERSION:
            raise HarnessError(f"{path}: {other_version(document)}")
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
    # Nothing is written unless every mutant has a result that `report` takes.
    problems = [f"{name}: {problem}" for name in wanted
                for problem in record_problems(merged[name], run["tests"])]
    if problems:
        raise HarnessError("results that are not a verdict on their mutant (nothing was "
                           "written):\n  " + "\n  ".join(problems))
    run = {key: value for key, value in run.items() if key != "configuration"}
    run["date"] = options.date or datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")
    if options.url:
        run["url"] = options.url
    out = options.out or os.path.join(ROOT, RESULTS_FILE)
    save_results(out, run, [merged[name] for name in wanted])
    print(f"{len(wanted)} results: {out}")


def other_version(document):
    return (f"made by version {document.get('format')} of the harness's records, and this is "
            f"version {HARNESS_VERSION}: run the mutants again")


def command_clean(options):
    """Removes what the harness put into its work directory, and the
    directory if nothing else is in it. Refuses a directory without the
    harness's marker file, and one that a run is using."""
    work = work_directory(options, ROOT)
    if not os.path.lexists(work):
        print(f"nothing to remove: {work} does not exist")
        return
    if os.path.islink(work) or not os.path.isfile(os.path.join(work, WORK_MARKER)):
        raise UsageError(f"{work} was not made by this harness (it has no file "
                         f"\"{WORK_MARKER}\"): nothing was removed")
    lock = lock_work_directory(work)
    for entry in WORK_ENTRIES:
        path = os.path.join(work, entry)
        if os.path.isdir(path) and not os.path.islink(path):
            shutil.rmtree(path)
        elif os.path.lexists(path):
            os.remove(path)
    others = sorted(set(os.listdir(work)) - {WORK_MARKER, WORK_LOCK})
    if others:
        print(f"removed the harness's files in {work}; left alone, not the harness's: "
              + ", ".join(others))
    else:
        os.remove(os.path.join(work, WORK_LOCK))
        os.remove(os.path.join(work, WORK_MARKER))
        os.rmdir(work)
        print(f"removed {work}")
    lock.close()


# ---------------------------------------------------------------------------
# The published table
# ---------------------------------------------------------------------------

def cell(text):
    return text.replace("|", "\\|").replace("\n", " ")


def code(text):
    return f"`{text}`" if "`" not in text else f"`` {text} ``"


def tests_cell(tests, limit=6):
    """The failing tests in ctest's order, in bold those that saw a wrong
    result; then, apart, the tests that ctest stopped at their time limit."""
    names = [f"**{code(name)}**" if name in tests["wrong_results"] else
             f"{code(name)} (crashed)" if name in tests["crashed"] else code(name)
             for name in tests["failed"][:limit]]
    more = len(tests["failed"]) - len(names)
    parts = [", ".join(names) + (f" and {more} more" if more > 0 else "")] if names else []
    if tests["timed_out"]:
        parts.append("stopped at the test's time limit: "
                     + ", ".join(code(name) for name in tests["timed_out"]))
    return "; ".join(parts)


def render(data, document):
    """The generated part of docs/mutation.md."""
    run = document["run"]
    results = {result["id"]: result for result in document["mutants"]}
    mutants = data["mutants"]
    notes = {mutant["id"]: mutant.get("note", "") for mutant in mutants}
    origin = {mutant["id"]: mutant.get("from", "") for mutant in mutants}
    rows = [results[mutant["id"]] for mutant in mutants]
    stopped = [r for r in rows if r["compile"]]
    # The assertions are recorded with those of src/ first: if the first one
    # is in a test's source, no assertion of the library fired.
    stopped_library = [r for r in stopped if r["compile"]["asserts"][0]["file"].startswith("src/")]
    killed = [r for r in rows if r["tests"]["outcome"] == "killed"]
    killed_wrong = [r for r in killed if r["tests"]["wrong_results"]]
    killed_crash = [r for r in killed if r["tests"]["crashed"] and not r["tests"]["wrong_results"]]
    unjudged = [r for r in rows if r["tests"]["outcome"] == "not_built"]
    undecided = [r for r in rows if r["tests"]["outcome"] == "timed_out"]
    alive = [r for r in rows if r["tests"]["outcome"] == "survives"]
    alive_stopped = [r for r in alive if r["compile"]]
    alive_free = [r for r in alive if not r["compile"]]
    stopped_somehow = [r for r in rows if r["compile"] or r["tests"]["outcome"] == "killed"]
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
        f"| &nbsp;&nbsp;of those, by an assertion of the library (`src/`) | {len(stopped_library)} |",
        "| &nbsp;&nbsp;of those, only by an assertion in the source of a test: the library alone "
        f"compiles | {len(stopped) - len(stopped_library)} |",
        f"| killed by the tests | {len(killed)} |",
        f"| &nbsp;&nbsp;of those, a test saw a wrong result | {len(killed_wrong)} |",
        f"| &nbsp;&nbsp;of those, no wrong result seen, but a test crashed | {len(killed_crash)} |",
        "| &nbsp;&nbsp;of those, neither (another value, another route, a count, a seed that "
        "is required for a route, a restated constant, a filter beyond its error bound on a "
        f"call whose sign is right, a check of the guard or of the integer stage on its own) | "
        f"{len(killed) - len(killed_wrong) - len(killed_crash)} |",
        f"| not killed by any test | {len(alive)} |",
        f"| &nbsp;&nbsp;of those, stopped by a `static_assert` | {len(alive_stopped)} |",
        f"| &nbsp;&nbsp;of those, stopped by nothing | {len(alive_free)} |",
    ]
    if undecided:
        lines.append("| no verdict of the tests: none failed, and ctest stopped one at the "
                     f"test's time limit | {len(undecided)} |")
    if unjudged:
        lines.append("| not judged by the tests: does not build even with every `static_assert` "
                     f"disabled | {len(unjudged)} |")
    lines += [
        "",
        f"The tests alone kill {share(len(killed))}, {share(len(killed_wrong))} by a wrong result. "
        f"The tests and the `static_assert`s together stop {share(len(stopped_somehow))}.",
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
            elif tests["outcome"] == "timed_out":
                verdict, failing = "**no verdict**" + same, tests_cell(tests)
            elif tests["outcome"] == "survives":
                verdict, failing = "**survives**" + same, ""
            else:
                verdict, failing = "not built", cell(tests["error"])
            what = r["description"] + (f" ({origin[r['id']]})" if origin[r["id"]] else "")
            lines.append(f"| {code(r['id'])} | {cell(what)} | {cell(compile_cell)} | {verdict} | "
                         f"{failing} |")
        lines.append("")

    lines += ["### Mutants the tests do not kill", ""]
    if not alive and not undecided:
        lines += ["None.", ""]
    for title, members in (("Stopped by a `static_assert` only", alive_stopped),
                           ("Stopped by nothing", alive_free),
                           ("No verdict: no test failed, and ctest stopped a test at the test's "
                            "time limit", undecided)):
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
    """Why the result file is not about the list of mutants, if it is not: the
    two do not name the same mutants, a result is not a verdict that this
    version of the harness records, or a mutant is not the one that was run
    (its description, its group or its edits differ)."""
    if document.get("format") != HARNESS_VERSION:
        return [other_version(document)]
    listed = {mutant["id"]: mutant for mutant in data["mutants"]}
    recorded = {result["id"]: result for result in document["mutants"]}
    reasons = [f"{name}: in {MUTANTS_FILE}, no result" for name in listed if name not in recorded]
    reasons += [f"{name}: a result, not in {MUTANTS_FILE}" for name in recorded if name not in listed]
    for name, mutant in listed.items():
        result = recorded.get(name)
        if not result:
            continue
        problems = record_problems(result, document["run"]["tests"])
        if problems:
            reasons += [f"{name}: {problem}" for problem in problems]
        elif result["description"] != mutant["description"] or result["group"] != mutant["group"]:
            reasons.append(f"{name}: the description or the group differs from the recorded one")
        elif result["edits"] != edits_digest(mutant):
            reasons.append(f"{name}: the edits in {MUTANTS_FILE} are not the ones that were run")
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
    notes = {mutant["id"]: mutant.get("note") for mutant in data["mutants"]}
    unexplained = [r["id"] for r in document["mutants"]
                   if r["tests"]["outcome"] in ("survives", "timed_out") and not notes[r["id"]]]
    if unexplained:
        raise HarnessError("mutants that the tests do not kill, or give no verdict on, and that "
                           f"have no \"note\" in {MUTANTS_FILE}: " + ", ".join(unexplained))


def parse_arguments(arguments=None):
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
    work_help = ("the harness's own directory for the copy of the tree, the builds, the logs and "
                 "the results (default: build-mutation in the repository). A directory the "
                 "harness made, a new one or an empty one")
    run.add_argument("--work", help=work_help)
    run.add_argument("--out", help="also write the results to this file")
    run.add_argument("--again", action="store_true",
                     help="judge the selected mutants once more, also those the work directory "
                     "has a result for")
    run.add_argument("--jobs", type=int, default=4, help="parallel compilations and tests (default 4)")
    run.add_argument("--time-limit", type=float, default=900.0,
                     help="seconds for one pass over one mutant, its build and its tests "
                     "(default 900). A mutant that a static_assert stops takes two passes; the "
                     "build and the tests of the unmutated tree may take four times as long")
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
    clean = commands.add_parser("clean", help="remove what the harness put into its work directory")
    clean.add_argument("--work", help="default: build-mutation in the repository")
    return parser.parse_args(arguments)


def main(arguments=None):
    options = parse_arguments(arguments)
    handler = {"verify": command_verify, "list": command_list, "run": command_run,
               "merge": command_merge, "report": command_report,
               "clean": command_clean}[options.command]
    if options.command == "run":
        stop_on_signals()
    try:
        return handler(options) or 0
    except UsageError as error:
        print(f"mutation.py: {error}", file=sys.stderr)
        return 2
    except HarnessError as error:
        print(f"mutation.py: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
