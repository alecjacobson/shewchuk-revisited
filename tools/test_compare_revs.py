#!/usr/bin/env python3
"""Test of tools/compare_revs.py --latency (ctest: bench.compare_latency_smoke).

    tools/test_compare_revs.py BENCH_PREDICATES WORK_DIRECTORY

Compares the benchmark binary with itself at a tiny scale, twice, in two
rounds each (the fewest the tool takes: no timing is judged here, so the rows
may be too few for a verdict), and reads what the tool wrote:
  * with --latency the processes must have measured in latency mode (the
    harness says in every result which mode it measured in, and a latency
    result carries the check that its calls did not overlap), and the table
    and the JSON of the tool must say so;
  * without it they must have measured throughput.
A tool that accepts the option and does not pass it on fails the first.

Then, where a script can stand in for the binary (not on Windows), a made-up
benchmark binary that ignores --latency: the tool must refuse its results
instead of printing a latency table of throughput numbers.

No timing is judged. Standard library only. Exit status: 0 passed, 1 failed.
"""
import json
import os
import stat
import subprocess
import sys

TOOLS = os.path.dirname(os.path.abspath(__file__))

# What bench_predicates writes, as far as compare_revs.py reads it; the mode
# is always "throughput", whatever was asked.
FAKE_BINARY = r'''#!/usr/bin/env python3
import json, sys
out = sys.argv[sys.argv.index("--out") + 1]
chunks = 8
json.dump({
    "context": {"primary_metric": "cycles", "mode": "throughput", "cpu": "made up",
                "hardware_model": "made up", "os": "made up", "c_compiler": "made up",
                "cxx_compiler": "made up", "c_flags": "", "strict_fp_flags": ""},
    "benchmarks": [{"predicate": "orient3d", "workload": "uniform", "chunk_calls": 1000,
                    "input_hash": "0123456789abcdef", "chunk_cycles": [11000] * chunks,
                    "chunk_ns": [2500] * chunks, "chunk_kept": [True] * chunks}]}, open(out, "w"))
'''


def compare(binary, json_path, *extra):
    command = [sys.executable, os.path.join(TOOLS, "compare_revs.py"), "--binary-a", binary,
               "--binary-b", binary, "--impl-a", "library", "--impl-b", "library", "--rounds", "2",
               "--scale", "0.002", "--pred", "orient3d", "--workload", "uniform",
               "--json", json_path, *extra]
    process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    # Without the tool's progress lines.
    errors = "\n".join(line for line in process.stderr.splitlines() if not line.startswith("round "))
    return process.returncode, process.stdout, errors


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    binary, work = sys.argv[1], sys.argv[2]
    os.makedirs(work, exist_ok=True)
    failures = []

    def check(condition, what):
        print(("ok    " if condition else "FAIL  ") + what)
        if not condition:
            failures.append(what)

    # --latency: the processes measured in latency mode.
    path = os.path.join(work, "latency.json")
    status, table, errors = compare(binary, path, "--latency")
    check(status == 0, f"--latency: the comparison runs (status {status}) {errors.strip()[-300:]}".rstrip())
    if status == 0:
        with open(path) as file:
            result = json.load(file)
        for side in "ab":
            context = result[side]["context"]
            check(context.get("mode") == "latency",
                  f"--latency: side {side.upper()} measured in latency mode (the harness says: "
                  f"{context.get('mode')})")
            check("latency_probe" in context,
                  f"--latency: side {side.upper()} carries the check that its calls did not overlap")
        check(result.get("mode") == "latency", "--latency: the JSON of the tool says latency")
        check("in latency mode" in table, "--latency: the table says latency mode")
        check(any(row["name"] == "orient3d/uniform" for row in result["rows"]),
              "--latency: the row that was asked for is there")

    # Without the option: throughput.
    path = os.path.join(work, "throughput.json")
    status, table, errors = compare(binary, path)
    check(status == 0, f"default: the comparison runs (status {status}) {errors.strip()[-300:]}".rstrip())
    if status == 0:
        with open(path) as file:
            result = json.load(file)
        check(result["a"]["context"].get("mode") == "throughput" and
              result.get("mode") == "throughput" and "latency_probe" not in result["a"]["context"],
              "default: the processes measured throughput, and the JSON of the tool says so")
        check("in latency mode" not in table, "default: the table does not say latency mode")

    # A binary that ignores --latency: the tool must refuse.
    if os.name == "nt":
        print("skip  a made-up binary that ignores --latency (needs an executable script)")
    else:
        fake = os.path.join(work, "bench_predicates_ignoring_latency")
        with open(fake, "w") as file:
            file.write(FAKE_BINARY)
        os.chmod(fake, os.stat(fake).st_mode | stat.S_IXUSR)
        status, table, errors = compare(fake, os.path.join(work, "fake.json"), "--latency")
        check(status == 2 and "measured in throughput mode" in errors,
              f"a binary that ignores --latency is refused (status {status}: "
              f"{errors.strip().splitlines()[-1] if errors.strip() else 'no message'})")
        status, table, errors = compare(fake, os.path.join(work, "fake-throughput.json"))
        check(status == 0, f"the same binary is accepted without --latency (status {status})")

    print("PASS" if not failures else f"FAIL: {len(failures)} checks")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
