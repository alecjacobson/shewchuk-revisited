#!/usr/bin/env python3
"""How long does the fuzz target need to find a planted defect?

    tools/fuzz_planted.py --work DIRECTORY [options] MUTANT...
    tools/fuzz_planted.py --table RESULT.json...

MUTANT: ids of tools/mutants.json or of tools/fuzz_planted.json (shell
wildcards allowed). The second list holds defects that the first does not
have: the error bounds of the filters behind the first one of orient3d,
incircle and insphere. For each id, a copy of the tree with the defect
applied is built as a fuzzing build (-DSHEWCHUK_BUILD_FUZZER=ON;
docs/testing.md, "Fuzzing"), and then

  1. the checked-in seeds are replayed (fuzz_replay --seeds, which is what
     the test fuzz.seed_corpus runs): does the replay fail, on how many
     seeds, and with which property;
  2. the fuzzer runs --runs times from an empty corpus and --runs times from
     the seed corpus, each for at most --seconds: does it stop on a violated
     property (or on a sanitizer report), after how many seconds and how many
     executions, and with which property.

The unmutated tree is built and judged first, the same way: its replay must
pass and its fuzzing runs must find nothing.

The record of every run is written to --out (JSON), and a table is printed:
per mutant, what the replay says, and for the fuzzer the number of runs that
found the defect and the median of the seconds and of the executions they
needed (a run that did not find it counts as longer than any that did).
--shard I/N takes every N-th of the mutants named, from the I-th; --starts
empty or --starts seeds leaves out the fuzzing runs of the other start, and
--starts none all of them (the replay alone); --table prints the table of
the records of several such runs and builds nothing.

--require-violation makes it a check of the seed corpus: for every defect
named, a seed must violate the property in the replay (that a required
route has lost its seed is not enough), or the exit status is 1. --own-list
names every defect of tools/fuzz_planted.json. The workflow runs both, with
--starts none, on a pull request that changes the seeds.

The working tree is never touched: the copy and the build are in the work
directory, which must be a directory this script made, a new one or an
empty one, and not the repository, a directory that contains it, or one
inside it that git does not ignore (its files would be taken for files of
the tree). Mutants that a static_assert stops are built with every
static_assert disabled, as tools/mutation.py does, and marked so.

The fuzzer reads its environment (tests/fuzz/fuzz_predicates.cpp):
SHEWCHUK_FUZZ_MUTATOR=default runs it with the engine's own byte-level
mutators in place of the target's structure-aware one.

Caps: --jobs (parallel compilations, default 4); one fuzzer process at a
time, with -rss_limit_mb (--memory-limit-mb, default 1024) and at most
--seconds (default 60) of fuzzing per run.

Exit status: 0 done; 1 a build failed, the unmutated tree is not clean, or
(--require-violation) no seed violates the property for a defect; 2 usage.
"""
import argparse
import fnmatch
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mutation  # noqa: E402

ROOT = os.path.dirname(HERE)
MARKER = "made-by-fuzz_planted.py"
SEEDS = os.path.join("tests", "fuzz", "corpus")
PLANTED_FILE = os.path.join("tools", "fuzz_planted.json")
UNMUTATED = "(unmutated)"


def fail(text, status=1):
    print("fuzz_planted.py: " + text, file=sys.stderr)
    sys.exit(status)


def load_planted(root=None):
    """The defects that can be planted: the mutants of tools/mutants.json,
    then the entries of tools/fuzz_planted.json, which have the form of a
    mutant without a group. An id names one defect of the two lists."""
    root = root or ROOT
    planted = list(mutation.load_mutants(root)["mutants"])
    with open(os.path.join(root, PLANTED_FILE), encoding="utf-8") as file:
        data = json.load(file)
    problems, seen = [], {mutant["id"] for mutant in planted}
    for index, entry in enumerate(data.get("planted") or []):
        name = entry.get("id", f"entry {index + 1}")
        for key in ("id", "description", "edits"):
            if not entry.get(key):
                problems.append(f"{name}: no \"{key}\"")
        for key in set(entry) - {"id", "description", "edits", "note"}:
            problems.append(f"{name}: unknown key \"{key}\"")
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]*", str(entry.get("id", ""))):
            problems.append(f"{name}: an id is made of letters, digits and . _ + -")
        if name in seen:
            problems.append(f"{name}: the id is used twice, here or in tools/mutants.json")
        seen.add(name)
        for number, edit in enumerate(entry.get("edits") or [], 1):
            for key in ("file", "find", "replace"):
                if not isinstance(edit.get(key), str) or (key != "replace" and not edit[key]):
                    problems.append(f"{name}, edit {number}: no \"{key}\"")
            for key in set(edit) - {"file", "find", "replace", "after", "before"}:
                problems.append(f"{name}, edit {number}: unknown key \"{key}\"")
            if edit.get("find") == edit.get("replace"):
                problems.append(f"{name}, edit {number}: the replacement changes nothing")
        planted.append(entry)
    if problems:
        fail(f"{PLANTED_FILE}:\n  " + "\n  ".join(problems))
    return planted


def claim(work, root=None):
    """The work directory: one this script made, a new one or an empty one.
    Not the repository, not a directory that contains it, and not one inside
    it that git does not ignore: sync() copies every file that git tracks or
    would track, and would take the copy and its builds for such files."""
    work, root = os.path.realpath(work), os.path.realpath(root or ROOT)
    if mutation.contains(work, root):
        fail(f"the work directory may not be the repository or a directory that contains "
             f"it: {work}", 2)
    if mutation.contains(root, work):
        inside = os.path.join(os.path.relpath(work, root), MARKER)
        ignored = subprocess.run(["git", "-C", root, "check-ignore", "-q", "--", inside],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
        if ignored != 0:
            fail(f"the work directory is inside the repository and git does not ignore "
                 f"it: {work}", 2)
    if os.path.lexists(work) and (os.path.islink(work) or not os.path.isdir(work)):
        fail(f"the work directory is not a directory: {work}", 2)
    if os.path.isdir(work) and os.listdir(work) and not os.path.isfile(os.path.join(work, MARKER)):
        fail(f"the work directory is not empty and this script did not make it: {work}", 2)
    os.makedirs(work, exist_ok=True)
    with open(os.path.join(work, MARKER), "w", encoding="utf-8") as file:
        file.write("The work directory of tools/fuzz_planted.py; it may be deleted.\n")
    return work


def sync(source):
    """Makes `source` a copy of the working tree (the files git tracks or
    would track), touching only files whose content differs."""
    files = mutation.tree_files(ROOT)
    wanted = set(files)
    for directory, _, names in os.walk(source):
        for name in names:
            path = os.path.join(directory, name)
            if os.path.relpath(path, source).replace(os.sep, "/") not in wanted:
                os.remove(path)
    for file in files:
        origin, target = os.path.join(ROOT, file), os.path.join(source, file)
        with open(origin, "rb") as handle:
            data = handle.read()
        try:
            with open(target, "rb") as handle:
                same = handle.read() == data
        except OSError:
            same = False
        if not same:
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target, "wb") as handle:
                handle.write(data)
            shutil.copymode(origin, target)


def run(command, log, cwd=None, env=None, timeout=None):
    """(exit status, output) of a command; the output is also appended to `log`."""
    try:
        done = subprocess.run(command, cwd=cwd, env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=timeout)
        status, output = done.returncode, done.stdout.decode(errors="replace")
    except subprocess.TimeoutExpired as expired:
        status, output = -1, (expired.stdout or b"").decode(errors="replace") + "\nTIMED OUT\n"
    with open(log, "a", encoding="utf-8") as file:
        file.write("$ " + " ".join(command) + "\n" + output + f"\n(exit status {status})\n")
    return status, output


class Builds:
    """The copy of the tree and its fuzzing builds: one with the source as it
    is, and one, made when a mutant needs it, with every static_assert
    disabled."""

    def __init__(self, options, work):
        self.options, self.work = options, work
        self.source = os.path.join(work, "src")
        self.logs = os.path.join(work, "logs")
        os.makedirs(self.logs, exist_ok=True)
        sync(self.source)
        self.configured = set()

    def directory(self, kind):
        return os.path.join(self.work, "build" if kind == "normal" else "build-no-static-assert")

    def build(self, kind, log):
        directory = self.directory(kind)
        if kind not in self.configured:
            command = ["cmake", "-S", self.source, "-B", directory, "-G", "Unix Makefiles",
                       "-DCMAKE_BUILD_TYPE=Release", "-DSHEWCHUK_BUILD_BENCH=OFF",
                       "-DSHEWCHUK_BUILD_FUZZER=ON", "-DSHEWCHUK_SANITIZE=" + self.options.sanitize,
                       "-DCMAKE_C_COMPILER=" + self.options.cc,
                       "-DCMAKE_CXX_COMPILER=" + self.options.cxx]
            if kind != "normal":
                header = os.path.join(self.work, "no_static_assert.h")
                with open(header, "w", encoding="utf-8") as file:
                    file.write("/* Written by tools/fuzz_planted.py: no static_assert is "
                               "evaluated. */\n#define static_assert(...)\n")
                command.append(f"-DCMAKE_CXX_FLAGS=-include {header}")
            status, output = run(command, log)
            if status != 0:
                fail(f"the fuzzing build does not configure:\n{output[-3000:]}")
            self.configured.add(kind)
        return run(["cmake", "--build", directory, "-j", str(self.options.jobs),
                    "--target", "fuzz_predicates", "fuzz_replay"], log)

    def write(self, files):
        # Make compares time stamps, some versions to the second only: a file
        # written in the second in which the last build ended would not be
        # seen as newer.
        time.sleep(1.05 - time.time() % 1.0)
        for file, text in files.items():
            mutation.write_text(os.path.join(self.source, file), text)

    def read(self, file):
        return mutation.read_text(os.path.join(self.source, file))


# What a replay can fail with that is about the corpus as a whole and not
# about one seed, as what_was_found() reports it; and its answer when it
# knows no message.
ABOUT_THE_CORPUS = ("NO SEED", "NOT IN NORMAL FORM", "THE SAME CALL",
                    "THE SEED CORPUS IS TOO LARGE", "stopped without a message")


def what_was_found(output):
    """One line about why a run of the fuzzer or of the replay stopped."""
    found = re.search(r"PROPERTY VIOLATED: (.*)", output)
    if found:
        return found.group(1).strip()
    found = re.search(r"(ERROR: (?:AddressSanitizer|LeakSanitizer|libFuzzer)[^\n]*|"
                      r"[^\n]*runtime error:[^\n]*|NO SEED[^\n]*|NOT IN NORMAL FORM[^\n]*|"
                      r"THE SAME CALL[^\n]*|THE SEED CORPUS IS TOO LARGE[^\n]*)", output)
    return found.group(1).strip() if found else "stopped without a message that is known"


def judge(builds, kind, name, log):
    """The record of one build: the replay of the seeds and the fuzzing runs."""
    options = builds.options
    directory = os.path.join(builds.directory(kind), "tests", "fuzz")
    seeds = os.path.join(builds.source, SEEDS)
    env = dict(os.environ, ASAN_OPTIONS="quarantine_size_mb=16",
               UBSAN_OPTIONS="print_stacktrace=1")
    record = {"id": name}

    status, output = run([os.path.join(directory, "fuzz_replay"), "--seeds", seeds], log, env=env,
                         timeout=600)
    violating = sum(int(count) for count in re.findall(r"(\d+) files violate:", output))
    record["replay"] = {"fails": status != 0, "seeds": len(os.listdir(seeds)),
                        "violating": violating,
                        "found": what_was_found(output) if status != 0 else None}

    scratch = os.path.join(builds.work, "corpus")
    for start in ("empty", "seeds"):
        runs = []
        for number in range(1, options.runs + 1 if start in options.starts else 1):
            shutil.rmtree(scratch, ignore_errors=True)
            os.makedirs(scratch)
            command = [os.path.join(directory, "fuzz_predicates"), scratch]
            if start == "seeds":
                command.append(seeds)
            command += [f"-max_total_time={options.seconds}", f"-seed={number}",
                        "-print_final_stats=1",
                        f"-rss_limit_mb={options.memory_limit_mb}",
                        "-artifact_prefix=" + os.path.join(builds.work, "artifact-")]
            began = time.monotonic()
            status, output = run(command, log, env=env, timeout=options.seconds + 300)
            seconds = time.monotonic() - began
            calls = re.search(r"after (\d+) calls of this process", output)
            executed = re.search(r"stat::number_of_executed_units: (\d+)", output) or \
                re.search(r"Done (\d+) runs", output)
            runs.append({"found": what_was_found(output) if status != 0 else None,
                         "seconds": round(seconds, 2),
                         "executions": int(calls.group(1)) if calls else
                         int(executed.group(1)) if executed else None})
        record[start] = runs
    shutil.rmtree(scratch, ignore_errors=True)
    return record


def median_of_found(runs, key):
    """The median over all runs of `key`, a run that found nothing counting as
    larger than any other; None if that median is such a run."""
    values = sorted(float("inf") if not run["found"] else
                    -1 if run[key] is None else run[key] for run in runs)
    middle = statistics.median_low(values)
    return None if middle == float("inf") else middle


# What a run was stopped by, in a few words, for the table.
LABELS = (
    ("WRONG SIGN: the library", "wrong sign"),
    ("WRONG SIGN from the build with the portable", "wrong sign (portable build)"),
    ("FILTER UNSOUND", "filter beyond its error bound"),
    ("ROUTE NOT ALLOWED", "route not allowed"),
    ("the coordinates are finite and the library returns", "value not finite"),
    ("the sign-returning function does not return the exact sign", "sign-returning form"),
    ("the test-only build does not return", "value of the test-only build"),
    ("the build with the portable limb arithmetic returns", "value of the portable build"),
    ("the integer stage decided and the value", "value of the integer stage"),
    ("a coordinate is not finite", "NaN contract"),
    ("the first filter was not evaluated", "filter not evaluated"),
    ("stage B or C of orient2d was evaluated", "stage B or C not admitted"),
    ("TEST SUITE", "oracle disagrees with itself"),
    ("ERROR: AddressSanitizer", "AddressSanitizer"),
    ("ERROR: libFuzzer", "engine (time or memory limit)"),
)


def label(found):
    for start, short in LABELS:
        if found.startswith(start):
            return short
    return "UndefinedBehaviorSanitizer" if "runtime error:" in found else found[:60]


def table(records, seconds):
    """Markdown: per defect, the replay of the seeds and the fuzzing runs."""
    lines = [f"Fuzzing runs of at most {seconds} s. \"found\": runs that stopped on the defect; "
             "the seconds and the executions are medians over all runs of the cell, a run that "
             "found nothing counting as longer than any other.", "",
             "| planted defect | seed replay | from an empty corpus: found, seconds, executions "
             "| from the seeds: found, seconds, executions | stopped by |",
             "|---|---|---|---|---|"]
    for record in records:
        replay = record.get("replay")
        if replay is None:
            lines.append(f"| `{record['id']}` | {record['error']} | | | |")
            continue
        cells = [f"`{record['id']}`" + (" (every `static_assert` disabled)"
                                       if record.get("static_asserts_off") else "")]
        cells.append(f"FAILS on {replay['violating']} of {replay['seeds']} seeds"
                     if replay["fails"] and replay["violating"] else
                     "FAILS: " + replay["found"] if replay["fails"] else "passes")
        labels = [label(replay["found"])] if replay["fails"] else []
        for start in ("empty", "seeds"):
            runs = record[start]
            found = [run for run in runs if run["found"]]
            labels += [label(run["found"]) for run in found]
            if not runs:
                cells.append("not run")
                continue
            cell = f"{len(found)} of {len(runs)}"
            middle = median_of_found(runs, "seconds")
            if middle is not None:
                # (A run that a sanitizer stopped inside the library may not
                # have printed how many executions it had made.)
                executions = median_of_found(runs, "executions")
                cell += f", {middle:.1f} s, {'?' if executions == -1 else executions}"
            cells.append(cell)
        cells.append(", ".join(sorted(set(labels), key=labels.index)))
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("mutants", nargs="*", metavar="MUTANT")
    parser.add_argument("--work")
    parser.add_argument("--table", action="store_true")
    parser.add_argument("--shard", default=None, metavar="I/N")
    parser.add_argument("--out", default=None)
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--starts", default="empty,seeds",
                        help="where the fuzzing runs start: empty, seeds, both (the default: "
                        "empty,seeds) or none (the replay of the seeds alone)")
    parser.add_argument("--require-violation", action="store_true",
                        help="exit with 1 unless a seed violates the property for every defect")
    parser.add_argument("--own-list", action="store_true",
                        help="also every defect of tools/fuzz_planted.json")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--memory-limit-mb", type=int, default=1024)
    parser.add_argument("--sanitize", default="address,undefined")
    parser.add_argument("--cc", default="clang")
    parser.add_argument("--cxx", default="clang++")
    options = parser.parse_args()

    if options.table:
        records, seconds = [], None
        for path in options.mutants:
            with open(path, encoding="utf-8") as file:
                data = json.load(file)
            seconds = data["seconds"]
            for record in data["records"]:
                if record["id"] == UNMUTATED:
                    # One row per part: every part built and judged the tree
                    # as it is.
                    record = dict(record, id=f"{UNMUTATED}, {os.path.basename(path)}")
                records.append(record)
        records.sort(key=lambda record: not record["id"].startswith(UNMUTATED))
        print(table(records, seconds))
        return
    if not options.work:
        fail("--work DIRECTORY is needed", 2)
    options.starts = [] if options.starts == "none" else options.starts.split(",")
    if any(start not in ("empty", "seeds") for start in options.starts):
        fail("--starts takes empty, seeds, empty,seeds or none", 2)

    mutants = load_planted()
    chosen = []
    for pattern in options.mutants:
        matching = [m for m in mutants if fnmatch.fnmatchcase(m["id"], pattern)]
        if not matching:
            fail(f"no mutant has an id like {pattern}", 2)
        chosen += [m for m in matching if m not in chosen]
    if options.own_list:
        # (A mutant of tools/mutants.json has a group; an entry of the other
        # list may not have one.)
        chosen += [m for m in mutants if "group" not in m and m not in chosen]

    if options.shard:
        match = re.fullmatch(r"(\d+)/(\d+)", options.shard)
        if not match or not int(match.group(1)) < int(match.group(2)):
            fail("--shard I/N needs 0 <= I < N", 2)
        chosen = chosen[int(match.group(1))::int(match.group(2))]
        if not chosen:
            print("no mutant in this part")
            if options.out:
                with open(options.out, "w", encoding="utf-8") as file:
                    json.dump({"seconds": options.seconds, "runs": options.runs,
                               "sanitize": options.sanitize, "records": []}, file, indent=1)
            return

    builds = Builds(options, claim(options.work))
    records = []

    def save():
        if options.out:
            with open(options.out, "w", encoding="utf-8") as file:
                json.dump({"seconds": options.seconds, "runs": options.runs,
                           "sanitize": options.sanitize,
                           "mutator": os.environ.get("SHEWCHUK_FUZZ_MUTATOR", "custom"),
                           "records": records}, file, indent=1)

    log = os.path.join(builds.logs, "unmutated.log")
    status, output = builds.build("normal", log)
    if status != 0:
        fail(f"the unmutated tree does not build:\n{output[-3000:]}")
    base = judge(builds, "normal", UNMUTATED, log)
    records.append(base)
    save()
    print(f"{UNMUTATED}: the replay {'FAILS' if base['replay']['fails'] else 'passes'}",
          flush=True)
    clean = not base["replay"]["fails"] and not any(
        run["found"] for start in ("empty", "seeds") for run in base[start])

    for mutant in chosen:
        log = os.path.join(builds.logs, mutant["id"] + ".log")
        if os.path.exists(log):
            os.remove(log)
        mutated = mutation.mutate(mutant, builds.read)
        original = {file: builds.read(file) for file in mutated}
        record = None
        try:
            builds.write(mutated)
            status, output = builds.build("normal", log)
            kind = "normal"
            if status != 0:
                if not mutation.static_asserts(output, builds.source):
                    record = {"id": mutant["id"], "error": "does not compile: " +
                              mutation.first_error(output, builds.source)}
                else:
                    kind = "static_asserts_off"
                    status, output = builds.build(kind, log)
                    if status != 0:
                        record = {"id": mutant["id"], "error": "does not compile, also with "
                                  "every static_assert disabled"}
            if record is None:
                record = judge(builds, kind, mutant["id"], log)
                record["static_asserts_off"] = kind != "normal"
        finally:
            builds.write(original)
        record["description"] = mutant["description"]
        records.append(record)
        save()
        print(f"{mutant['id']}: done", flush=True)

    print(table(records, options.seconds))
    if not clean:
        fail("the unmutated tree is not clean: its replay fails or its fuzzing runs found "
             "something (see the first row)")
    if options.require_violation:
        unseen = unseen_by_the_seeds(records)
        if unseen:
            fail("no seed violates the property with: " + ", ".join(unseen))


def unseen_by_the_seeds(records):
    """The planted defects of `records` that no seed shows in the replay: it
    passes, or it fails only because of what is required of the corpus as a
    whole (a required route has no seed any more), or the defect was not
    built. A seed shows a defect if it violates the property or a sanitizer
    stops the replay on it. (A replay that a sanitizer stops has printed no
    count of the seeds that violate the property, so the count alone does
    not tell: what the replay stopped on does.)"""
    def shown(replay):
        return replay["fails"] and (replay["violating"] > 0 or
                                    not replay["found"].startswith(ABOUT_THE_CORPUS))
    return [record["id"] for record in records
            if record["id"] != UNMUTATED and not (record.get("replay") and shown(record["replay"]))]


if __name__ == "__main__":
    main()
