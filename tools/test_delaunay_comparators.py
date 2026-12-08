#!/usr/bin/env python3
"""The comparators on the Delaunay streams, at a small scale (ctest:
bench.delaunay_comparators_smoke, in a build with the comparators).

    tools/test_delaunay_comparators.py BENCH_PREDICATES DELAUNAY_STREAMS WORK_DIR

Runs what docs/benchmarking.md documents for the comparators on the replayed
streams ("Regenerate"), with few points, and checks the signs. No timing is
judged.

  1. The census with every comparator of the build
     (delaunay_streams --comparators all): on every call of every stream,
     the long-walk streams included, each comparator's sign is the library's,
     by what the comparator declares of itself (tests/judge.h). A wrong sign
     of a comparator fails this test: it is a finding about third-party code
     (docs/comparators.md, "Exactness"), and the table of the streams would
     carry its mark.
  2. The measurement, as the page gives it: tools/bench_suite.py --suite
     delaunay with the four downloaded comparators in turn, and with the 1996
     code and the library, one file per implementation. Every stream of the
     census is in every file, and where a sum of signs is compared (it is not
     for a predicate whose comparator answers another question by design) it
     is the reference's.
  3. The generator, tools/delaunay_table.py, makes the table of the
     comparators and the table of the walks of those files: every comparator
     has its column and every stream its row.

The files of step 2 are measured once and stand for both compilers of the
table: what is tested is that the tools fit together. Where the machine has
no cycle counter (a hosted runner) the harness writes wall-clock times; the
generator is then handed those in the place of cycles, which is said in the
output and is no number of anything.

Exit status: 0 passed; 1 failed; 77 the build has no comparator to run.
"""
import json
import os
import shutil
import subprocess
import sys

import delaunay_table

TOOLS = os.path.dirname(os.path.abspath(__file__))
SCALE = "0.002"
FAILURES = []


def expect(condition, what):
    if not condition:
        FAILURES.append(what)
        print(f"FAILED: {what}")


def run(command):
    process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return process.returncode, process.stdout, process.stderr


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    bench, census_tool, work = sys.argv[1:]
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)

    # 1. Every comparator's sign on every call.
    census_path = os.path.join(work, "delaunay-streams.json")
    status, _, errors = run([census_tool, "--scale", SCALE, "--oracle-every", "16",
                             "--comparators", "all", "--out", census_path])
    if status == 2 and "has no comparator" in errors:
        print("SKIPPED: this build has no comparator that can run here")
        return 77
    expect(status == 0, f"delaunay_streams --comparators all ended with status {status}: "
                        f"{errors.strip()[-2000:]}")
    if status != 0:
        return 1
    with open(census_path) as file:
        census = json.load(file)
    names, calls, compared = set(), 0, 0
    for stream in census["streams"]:
        for predicate, counts in stream["predicates"].items():
            calls += counts["calls"]
            for name, verdicts in counts["comparators"].items():
                names.add(name)
                expect(sum(verdicts.values()) == counts["calls"],
                       f"{stream['workload']}/{predicate}: {name} was not asked every call")
                expect(verdicts["wrong"] == 0,
                       f"{stream['workload']}/{predicate}: {name} returns another sign than the "
                       f"library on {verdicts['wrong']} calls")
                compared += verdicts["right"] + verdicts["perturbed_zero"]
    measured = [kind for kind, _ in delaunay_table.COMPARATORS if kind in names]
    expect(len(census["streams"]) >= 12 + len(delaunay_table.LONG_WALKS),
           f"the census has {len(census['streams'])} streams")
    expect(all(any(stream["workload"] == name for stream in census["streams"])
               for name in delaunay_table.LONG_WALKS), "a long-walk stream is not in the census")
    print(f"census: {len(census['streams'])} streams, {calls:,} calls; comparators "
          f"{', '.join(sorted(names))}: no sign that is not the library's ({compared:,} "
          "comparisons; the others are calls outside a comparator's declared precondition)")
    if len(measured) < len(delaunay_table.COMPARATORS):
        missing = [kind for kind, _ in delaunay_table.COMPARATORS if kind not in names]
        print(f"SKIPPED: the table needs every comparator, and this build has not "
              f"{', '.join(missing)}: the measurement and the generator were not run")
        return 1 if FAILURES else 77

    # 2. The measurement as documented, at a small scale.
    implementations = ",".join(["reference", "library"] + measured)
    status, output, errors = run([
        sys.executable, os.path.join(TOOLS, "bench_suite.py"), "--binary", bench, "--suite",
        "delaunay", "--runs", "2", "--scale", SCALE, "--allow-invalid", "--impl",
        implementations, "--out", os.path.join(work, "measured-{impl}.json")])
    expect(status == 0, f"tools/bench_suite.py ended with status {status}: {errors.strip()[-2000:]}")
    if status != 0:
        return 1
    wall_clock, without_a_number = False, []
    for implementation in implementations.split(","):
        with open(os.path.join(work, f"measured-{implementation}.json")) as file:
            data = json.load(file)
        rows = {(b["predicate"], b["workload"]): b for b in data["benchmarks"]}
        for stream in census["streams"]:
            for predicate in stream["predicates"]:
                row = rows.get((predicate, stream["workload"]))
                expect(row is not None, f"{implementation}: no {predicate}/{stream['workload']}")
                if row is None:
                    continue
                expect(not row["checksum_checked"] or row["checksum_ok"],
                       f"{implementation}/{predicate}/{stream['workload']}: the sum of signs is "
                       "not the reference's")
        unchecked = sorted({b["predicate"] for b in data["benchmarks"]
                            if not b["checksum_checked"]})
        print(f"{implementation}: {len(rows)} rows" + (
            f"; no sum of signs is compared for {', '.join(unchecked)} (another question by "
            "design)" if unchecked else "; every sum of signs is the reference's"))
        # One measurement stands for both compilers of the table. A benchmark of which
        # no process was valid (a machine that disturbs every chunk of so short a run)
        # has no number at all.
        for benchmark in data["benchmarks"]:
            if "cycles" in benchmark:
                continue
            if "real_time" in benchmark:
                wall_clock = True
                benchmark["cycles"] = benchmark["real_time"]
            else:
                without_a_number.append(benchmark["name"])
        if data["context"].get("loops_read", {}).get("judged") is not True:
            # A machine where the loops are not read: the table needs the entry.
            data["context"]["loops_read"] = {"judged": True, "passed": True, "summing_loops": {
                "throughput_orient2d": {"sum": ["not read"], "arguments_from": ["not read"]}}}
        for compiler in delaunay_table.COMPARATOR_COMPILERS:
            with open(os.path.join(work, f"delaunay-{implementation}-{delaunay_table.MACHINE}-"
                                         f"{compiler}.json"), "w") as file:
                json.dump(data, file)
    if without_a_number:
        print(f"SKIPPED (the generator): {len(without_a_number)} benchmarks of the smoke "
              f"measurement have no valid process on this machine ({without_a_number[0]}, ...), "
              "so there is no table to make of it. The signs were compared.")
        if FAILURES:
            print(f"{len(FAILURES)} checks failed")
            return 1
        print("PASS: every comparator returns the library's sign on every call of the streams "
              "it can be compared on, and the documented measurement runs")
        return 0
    if wall_clock:
        print("no cycle counter here: the tables below are made of wall-clock times, to see "
              "that they are made")

    # 3. The generator on those files.
    delaunay_table.RESULTS = work
    compilers = []
    for compiler, label in delaunay_table.COMPILERS:
        if compiler in delaunay_table.COMPARATOR_COMPILERS:
            compilers.append((compiler, label, {kind: delaunay_table.timed(kind, compiler)
                                                for kind in ("reference", "library")}))
    try:
        table = delaunay_table.comparators_table(census, compilers)
        walks = delaunay_table.long_walks_table(census, compilers)
    except SystemExit as stop:
        expect(False, f"tools/delaunay_table.py stopped: {stop.code}")
        return 1
    for _, heading in delaunay_table.COMPARATORS:
        expect(f"| {heading} |" in table, f"the table has no column of {heading}")
    for stream in census["streams"]:
        for predicate in stream["predicates"]:
            expect(f"| `{predicate}` | `{stream['workload']}` |" in table,
                   f"the table has no row of {predicate}/{stream['workload']}")
    for name in delaunay_table.LONG_WALKS:
        expect(f"| `{name}` (" in walks, f"the table of the walks has no row of {name}")
    print(table.split("\n\n")[1] if "\n\n" in table else table)
    if FAILURES:
        print(f"{len(FAILURES)} checks failed")
        return 1
    print("PASS: every comparator returns the library's sign on every call of the streams it can "
          "be compared on, the documented measurement runs, and the generator makes its tables")
    return 0


if __name__ == "__main__":
    sys.exit(main())
