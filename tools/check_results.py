#!/usr/bin/env python3
"""Check that the timed files of bench/results are measurements of one commit.

    tools/check_results.py              # fail unless they are; say what they are
    tools/check_results.py --dir DIR    # the files of another directory

docs/benchmarking.md says of the committed results that every one of them
that was timed is a measurement of one commit of main, made from an
unmodified checkout with the harness that places its loops, its stack and its
inputs ("The baseline", "x86-64"). No generator of a table or a chart holds
that: each reads the files of its own table. This check reads all of them.

A file is timed if it records the revision it was built from: the files of
tools/bench_suite.py and of tools/float_filter_bench.py (context.git_revision
and context.git_dirty) and those of tools/bench_rounds.py (git_revision and
git_dirty of each side). The check fails unless

  - all of them name one revision, and every side of a file of
    tools/bench_rounds.py names it;
  - none was built from a modified checkout;
  - no file of tools/bench_suite.py or tools/float_filter_bench.py was
    written with --allow-invalid, with which those tools write a file
    although a benchmark has too few valid runs. (tools/bench_rounds.py
    writes its file in any case, its option of that name changes the exit
    status only, and the workflow always gives it: there the check reads the
    file, in which no benchmark may have fewer usable rounds than that tool
    asks for);
  - every file of tools/bench_suite.py says where the harness put the stack
    of its timed calls (context.placement, which the harness has recorded
    since its loops, its stack and its inputs have their place) and says
    that it was placed, and likewise its inputs, the table of a latency
    loop and the lists of a branching loop where the measurement has them
    (null where it has none: whole triangulations are handed no inputs);
  - no such file is of a harness that was built for the other condition of
    its summing loops, the sum next to the pointer
    (SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER, which such a harness names in
    context.placement.timed_loops): the committed tables are of the harness
    whose sum and pointer lie in registers of different pairs
    (docs/benchmarking.md, "The registers of the summing loop");
  - every such file says that tools/bench_suite.py read the timed loops of
    the program before it measured it, and that tools/check_loop_placement.py
    judged and passed them (context.loops_read, with the registers of the
    summing loops as the check listed them). The option of the point before
    is one way into the other condition; a compiler that gives the loop
    other registers is the other, and no file would say so. The files of the
    revision LOOPS_NOT_READ were measured before the tool read the loops and
    have no such entry: for that revision alone it is not asked for (their
    loops were read by hand, in pull request #146);
  - every file of tools/bench_suite.py or tools/float_filter_bench.py says
    what its harness did with the memory that its timed loops read and
    write when it took it ("buffers" under context.placement, or in the
    context of a file of the second tool), and says what a harness that
    writes and wires that memory says on the system of the file: `written
    and wired when taken` on macOS, `written when taken` elsewhere (issue
    141; docs/benchmarking.md, "The pages of the inputs"). The one
    exception is the revision named below as BEFORE_THE_BUFFERS, whose
    harness took that memory as the allocator gave it and said nothing: the
    committed files are of it until they are measured again, and the check
    says so when it passes;
  - the section "The baseline" of docs/benchmarking.md names that revision
    (its first seven digits, as code), unless --dir names other files.

A JSON file that records no revision (a census, the record of the soundness
tests) is not timed; the check names those it left out. Only the standard
library is used. An argument the tool does not know is an error.

A change that measures some of the files again, at another commit, fails
this check, and is meant to: what the page says about its results would be
false. Such a change measures the other files again as well, or it changes
this check and the page together, so that both say which files are of which
commit. What the check cannot see is how a file was measured: a file of the
right commit from a disturbed session passes it.
"""
import argparse
import glob
import json
import os
import re
import sys

import bench_rounds
import benchlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ROOT, "bench", "results")
PAGE = os.path.join("docs", "benchmarking.md")
SECTION = "## The baseline"
# What a harness built for the other condition of its summing loops says in
# context.placement.timed_loops (bench/placement.h).
OTHER_CONDITION = "SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER"
# The revision whose files were measured before tools/bench_suite.py read the
# timed loops of the program it measures and wrote what it read into the file
# (context.loops_read). A file of any other revision has to have the entry:
# the next measurement of the committed files brings it, and this constant
# then names no file.
LOOPS_NOT_READ = "5a51fb186194e37a07c2489eb7809547303fa980"
# The revision of main whose harness took the memory of its timed loops as
# the allocator gave it, neither written nor wired, and said nothing of it in
# its results (issue 141). The committed files are of it until they are
# measured again: the nine rows that tools/delaunay_table.py marks and the
# `narrow` rows of the float32 experiment are what that cost. A file of any
# other revision must say what its harness did with that memory.
BEFORE_THE_BUFFERS = "5a51fb186194e37a07c2489eb7809547303fa980"
# The tools whose files carry the statement: their processes are those of
# bench_predicates and of float_filter_bench. (The files of
# tools/bench_rounds.py do not record the placement of their processes.)
SAYS_ITS_BUFFERS = ("tools/bench_suite.py ", "tools/float_filter_bench.py ")


def revisions_of(data):
    """[(revision, dirty)] of the builds a result file was measured with; [] if it records none."""
    context = data.get("context", {})
    found = []
    if "git_revision" in context:
        found.append((context["git_revision"], context.get("git_dirty")))
    for side in data.get("sides", []):
        if "git_revision" in side:
            found.append((side["git_revision"], side.get("git_dirty")))
    return found


def before_the_buffers(data):
    """Whether a file is of the revision whose harness said nothing of its buffers."""
    return any(revision == BEFORE_THE_BUFFERS for revision, _ in revisions_of(data))


def complaints_of(name, data):
    """What is wrong with one timed file, apart from its revision."""
    context = data.get("context", {})
    complaints = []
    if any(dirty is not False for _, dirty in revisions_of(data)):
        complaints.append(f"{name}: measured from a modified checkout (git_dirty is not false)")
    suite_command = context.get("suite_command", "")
    if "--allow-invalid" in suite_command.split():
        complaints.append(f"{name}: written with --allow-invalid")
    if data.get("format") == bench_rounds.FORMAT:
        too_few = [f"{benchmark['predicate']}/{benchmark['workload']}"
                   for benchmark in data["benchmarks"]
                   if benchmark["rounds_valid"] < bench_rounds.MIN_VALID_ROUNDS]
        if too_few:
            complaints.append(f"{name}: fewer than {bench_rounds.MIN_VALID_ROUNDS} usable rounds "
                              f"for {', '.join(too_few)}")
    if suite_command.startswith(SAYS_ITS_BUFFERS) and not before_the_buffers(data):
        said, expected = benchlib.buffers_of(context), benchlib.expected_buffers(context)
        if said != expected:
            complaints.append(
                f"{name}: " + ("the harness does not say what it did with the memory of its "
                               "timed loops" if said is None
                               else f"the harness says of the memory of its timed loops `{said}`")
                + f"; one that writes and wires it says `{expected}` on {context.get('os')} "
                "(context.placement.buffers, or context.buffers in a file of "
                "tools/float_filter_bench.py)")
    if suite_command.startswith("tools/bench_suite.py "):
        placement = context.get("placement")
        if placement is None:
            complaints.append(f"{name}: of a harness that does not say where it put its stack "
                              "and its inputs (no context.placement)")
            return complaints
        if placement.get("stack_placed") is not True:
            complaints.append(f"{name}: the harness did not place the stack of its timed calls "
                              "(stack_placed)")
        # Null where the measurement has none: whole triangulations are
        # handed no inputs, only a latency loop has a table of places and
        # only a branching loop has lists.
        for key, what in (("input_placed", "its inputs"),
                          ("table_placed", "the table of its latency loop"),
                          ("lists_placed", "the lists of its branching loop")):
            if placement.get(key) not in (True, None):
                complaints.append(f"{name}: the harness did not place {what} ({key})")
        if OTHER_CONDITION in str(placement.get("timed_loops")):
            complaints.append(f"{name}: of a harness built with {OTHER_CONDITION}, whose "
                              "summing loops keep their sum next to their pointer: not the "
                              "condition of the committed tables")
        loops = context.get("loops_read")
        if loops is None:
            if context.get("git_revision") != LOOPS_NOT_READ:
                complaints.append(f"{name}: does not say that the timed loops of its program "
                                  "were read (no context.loops_read): tools/bench_suite.py reads "
                                  "them before it measures, and only the files of revision "
                                  f"{LOOPS_NOT_READ[:7]} are from before it did")
        elif loops.get("judged") is not True:
            complaints.append(f"{name}: the timed loops of its program were not judged "
                              f"(context.loops_read: {loops.get('reason', 'no reason given')})")
        elif loops.get("passed") is not True:
            complaints.append(f"{name}: tools/check_loop_placement.py refused the timed loops of "
                              f"its program ({', '.join(loops.get('refused', [])) or 'unnamed'}): "
                              "not the condition of the committed tables")
    return complaints


def named_in_the_page(revision):
    """Whether the section "The baseline" of the page names the revision."""
    with open(os.path.join(ROOT, PAGE), encoding="utf-8") as file:
        document = file.read()
    match = re.search("^" + re.escape(SECTION) + "$", document, re.MULTILINE)
    if not match:
        return False
    section = document[match.end():]
    following = re.search("^## ", section, re.MULTILINE)
    if following:
        section = section[:following.start()]
    return f"`{revision[:7]}`" in section


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dir", help="check the JSON files of this directory instead of "
                                      "bench/results (the page is then not read)")
    options = parser.parse_args()
    directory = options.dir or RESULTS
    paths = sorted(glob.glob(os.path.join(directory, "*.json")))
    if not paths:
        sys.exit(f"no JSON file in {directory}")
    by_revision, untimed, complaints = {}, [], []
    says_its_buffers = 0
    for path in paths:
        name = os.path.basename(path)
        with open(path) as file:
            data = json.load(file)
        revisions = revisions_of(data)
        if not revisions:
            untimed.append(name)
            continue
        for revision in sorted({revision for revision, _ in revisions}):
            by_revision.setdefault(revision, []).append(name)
        complaints += complaints_of(name, data)
        says_its_buffers += data.get("context", {}).get("suite_command", "").startswith(
            SAYS_ITS_BUFFERS)
    if not by_revision:
        sys.exit(f"no file of {directory} records a revision")
    if len(by_revision) > 1:
        complaints.append("the timed files are of different revisions:")
        for revision, names in sorted(by_revision.items(), key=lambda item: -len(item[1])):
            shown = ", ".join(names[:4]) + (f" and {len(names) - 4} more" if len(names) > 4 else "")
            complaints.append(f"  {revision[:12]}: {len(names)} file{'s' if len(names) != 1 else ''} "
                              f"({shown})")
    elif not options.dir:
        revision = next(iter(by_revision))
        if not named_in_the_page(revision):
            complaints.append(f"{PAGE}, \"{SECTION[3:]}\": the section does not name the revision "
                              f"of the files, `{revision[:7]}`")
    if complaints:
        sys.exit("\n".join(complaints))
    revision, names = next(iter(by_revision.items()))
    print(f"{len(names)} timed files, all of revision {revision[:12]} and of an unmodified "
          "checkout; none written with --allow-invalid or with too few usable rounds; in every "
          "file of tools/bench_suite.py the stack of the timed calls and what the loops were "
          "handed lie where the harness puts them, and none is of a harness built with "
          f"{OTHER_CONDITION}")
    print("the timed loops of the measured programs: "
          + ("these files are of the revision before tools/bench_suite.py read them and say "
             "nothing about them (read by hand: docs/benchmarking.md, \"The registers of the "
             "summing loop\")" if revision == LOOPS_NOT_READ else
             "read, judged and passed by tools/check_loop_placement.py before every file of "
             "tools/bench_suite.py was measured"))
    if revision == BEFORE_THE_BUFFERS:
        print(f"the {says_its_buffers} files of tools/bench_suite.py and "
              "tools/float_filter_bench.py are of the harness that took the memory of its "
              "timed loops as the allocator gave it and said nothing of it (issue 141: the "
              "marked rows of the Delaunay tables); of any other revision each of them must "
              "say that its harness wrote that memory and, on macOS, wired it")
    else:
        print(f"each of the {says_its_buffers} files of tools/bench_suite.py and "
              "tools/float_filter_bench.py says that its harness wrote the memory of its timed "
              "loops when it took it and, on macOS, wired it")
    print(f"not timed (no revision recorded): {', '.join(untimed) if untimed else 'none'}")


if __name__ == "__main__":
    main()
