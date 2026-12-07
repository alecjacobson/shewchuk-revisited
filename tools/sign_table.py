#!/usr/bin/env python3
"""Write the table of the sign-returning functions in docs/benchmarking.md.

    tools/sign_table.py            # rewrite the table
    tools/sign_table.py --check    # fail if it is out of date

One table between the sign-table markers of the section "The sign-returning
functions", from committed files in bench/results, per compiler:

  library-<machine>-<compiler>.json        the value-returning functions in
                                           the summing loop: the standard
                                           suite (tools/bench_suite.py --impl
                                           library)
  library_sign-<machine>-<compiler>.json   shewchuk_<name>_sign() in the
                                           summing loop (--impl library_sign)
  library-branch-<machine>-<compiler>.json and
  library_sign-branch-<machine>-<compiler>.json
                                           the value-returning functions and
                                           shewchuk_<name>_sign() in the loop
                                           that branches on the result, run
                                           in turn (--impl library_sign,library
                                           --use branch)

the last three measured with --workload uniform,mix_grid. A cell is the
median CPU cycles per call over the fresh processes of the file, and the
line above the table says how many processes that is, as the files have it.

The check also fails if a file was not measured as its name says (the
implementation and the loop are in its context), if the files of the table
are not all of one revision, of an unmodified checkout and of one number of
processes, if a harness did not place the stack of its timed calls, if a sum
of signs did not match the 1996 code's, or if a row rests on too few valid
runs (half of the processes of its file or fewer, the limit of
tools/bench_suite.py). Only the standard library is used and the output is
deterministic. An argument the tool does not know is an error: nothing is
written then.
"""
import argparse
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MACHINE = "apple-m4"
COMPILERS = [("appleclang-21", "Apple clang 21"), ("llvm-22", "LLVM 22"), ("gcc-16", "GCC 16")]
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
WORKLOADS = ["uniform", "mix_grid"]
# (file name prefix, implementation, what the loop does with a result)
KINDS = [("library", "library", "sum"), ("library_sign", "library_sign", "sum"),
         ("library-branch", "library", "branch"), ("library_sign-branch", "library_sign", "branch")]
TABLE_FILE = os.path.join("docs", "benchmarking.md")
BEGIN, END = "<!-- sign-table:begin -->", "<!-- sign-table:end -->"


def load(kind, implementation, use, compiler):
    """({(predicate, workload): benchmark}, context) of one result file, checked."""
    name = f"{kind}-{MACHINE}-{compiler}.json"
    path = os.path.join(ROOT, "bench", "results", name)
    if not os.path.isfile(path):
        sys.exit(f"bench/results/{name} is missing")
    with open(path) as file:
        data = json.load(file)
    context = data["context"]
    if context.get("implementation") != implementation or context.get("use", "sum") != use:
        sys.exit(f"{name}: measured with the implementation {context.get('implementation')} and "
                 f"--use {context.get('use', 'sum')}, not {implementation} and --use {use}")
    if context.get("mode", "throughput") != "throughput" or context.get("scale") != 1:
        sys.exit(f"{name}: not measured in throughput mode at full scale")
    if context.get("git_dirty") is not False:
        sys.exit(f"{name}: measured from a modified checkout")
    if (context.get("placement") or {}).get("stack_placed") is not True:
        sys.exit(f"{name}: the harness did not place the stack of its timed calls")
    runs = context.get("runs")
    if not isinstance(runs, int) or runs < 1:
        sys.exit(f"{name}: the file does not say of how many processes it is (context.runs)")
    # As tools/bench_suite.py: more than half of the processes.
    needed = runs // 2 + 1
    rows = {}
    for benchmark in data["benchmarks"]:
        if benchmark["implementation"] != implementation:
            continue
        if not benchmark.get("checksum_ok", True):
            sys.exit(f"{name}: checksum mismatch in {benchmark['name']}")
        if benchmark.get("runs") != runs:
            sys.exit(f"{name}: {benchmark['name']} is of {benchmark.get('runs')} processes, "
                     f"the file of {runs}")
        if "cycles" not in benchmark or benchmark["runs_valid"] < needed:
            sys.exit(f"{name}: {benchmark['name']} has no cycles, or fewer than "
                     f"{needed} valid runs of {runs}")
        rows[(benchmark["predicate"], benchmark["workload"])] = benchmark
    return rows, context


def number(value):
    return f"{value:.2f}"


def table():
    lines = ["| compiler | predicate | workload | value form, summed | sign form, summed | "
             "value form, branched on | sign form, branched on |",
             "|---|---|---|--:|--:|--:|--:|"]
    revisions, runs, loads = set(), set(), []
    for compiler, label in COMPILERS:
        files = [load(kind, implementation, use, compiler) for kind, implementation, use in KINDS]
        for _, context in files:
            revisions.add(context["git_revision"])
            runs.add(context["runs"])
            loads += [context["load_avg_1min_before"], context["load_avg_1min_after"]]
        for predicate in PREDICATES:
            for workload in WORKLOADS:
                cells = []
                for (kind, _, _), (rows, _) in zip(KINDS, files):
                    if (predicate, workload) not in rows:
                        sys.exit(f"{kind}-{MACHINE}-{compiler}.json has no row {predicate}/{workload}")
                    cells.append(rows[(predicate, workload)]["cycles"])
                value_sum, sign_sum, value_branch, sign_branch = cells
                lines.append(
                    f"| {label} | `{predicate}` | `{workload}` | {number(value_sum)} | "
                    f"{number(sign_sum)} ({sign_sum / value_sum:.2f}x) | {number(value_branch)} | "
                    f"{number(sign_branch)} ({sign_branch / value_branch:.3f}x) |")
    if len(revisions) != 1:
        sys.exit("the files of the table are of different revisions: "
                 + ", ".join(sorted(revision[:12] for revision in revisions)))
    if len(runs) != 1:
        sys.exit("the files of the table are of different numbers of processes: "
                 + ", ".join(str(number_of_runs) for number_of_runs in sorted(runs)))
    note = (f"CPU cycles per call, medians of {runs.pop()} fresh processes, "
            f"revision `{revisions.pop()[:7]}`, "
            f"load average {min(loads):.1f} to {max(loads):.1f}. In parentheses: the sign form "
            "over the value form in the same loop.")
    return note + "\n\n" + "\n".join(lines) + "\n"


def with_table(document, text):
    start, end = document.find(BEGIN), document.find(END)
    if start < 0 or end < 0:
        sys.exit(f"{TABLE_FILE} has no sign-table markers")
    return document[:start + len(BEGIN)] + "\n" + text + document[end:]


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true",
                        help="write nothing; fail if the table is out of date")
    options = parser.parse_args()
    path = os.path.join(ROOT, TABLE_FILE)
    with open(path, encoding="utf-8", newline="") as file:
        current = file.read().replace("\r\n", "\n")
    wanted = with_table(current, table())
    if options.check:
        if wanted != current:
            sys.exit(f"out of date: {TABLE_FILE}: run tools/sign_table.py")
        return
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(wanted)


if __name__ == "__main__":
    main()
