#!/usr/bin/env python3
"""Run float_filter_bench in several fresh processes and aggregate.

    tools/float_filter_bench.py --build-dir BUILD --runs 10 \\
        --out bench/results/float-filter-batch-apple-m4-appleclang-21.json

The experiment of issue 91 (docs/float-filter.md): what the batch kernels of
the binary32 filters cost next to the library's scalar call. One
float_filter_bench process is one pass over never-repeated inputs, so
repetitions are separate processes: this tool runs the binary --runs times
and writes, per benchmark, the median over the runs that were valid, with the
run-to-run variation.

Exit status: 0 success; 1 a benchmark had too few valid runs (the machine was
too busy) and --allow-invalid was not given: nothing is written; 2 error.
"""
import argparse
import datetime
import json
import os
import subprocess
import sys
import tempfile

EXIT_OK, EXIT_INVALID = 0, 3  # of float_filter_bench


def find_binary(build_dir):
    for relative in ("bench", os.path.join("bench", "Release"), os.path.join("bench", "RelWithDebInfo")):
        for name in ("float_filter_bench", "float_filter_bench.exe"):
            path = os.path.join(build_dir, relative, name)
            if os.path.isfile(path):
                return path
    sys.exit(f"no float_filter_bench executable under {build_dir} (was it built?)")


def run_once(binary, arguments):
    handle, path = tempfile.mkstemp(prefix="float-filter-", suffix=".json")
    os.close(handle)
    try:
        process = subprocess.run([binary, *arguments, "--out", path],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        if process.returncode not in (EXIT_OK, EXIT_INVALID):
            sys.stderr.write(f"{binary} exited with status {process.returncode}:\n"
                             f"{process.stderr.strip()}\n")
            sys.exit(2)
        with open(path) as file:
            return json.load(file)
    finally:
        os.unlink(path)


def median(values):
    ordered = sorted(values)
    middle = len(ordered) // 2
    return ordered[middle] if len(ordered) % 2 else 0.5 * (ordered[middle - 1] + ordered[middle])


def cv_percent(values):
    if len(values) < 2:
        return 0.0
    mean = sum(values) / len(values)
    if mean == 0:
        return 0.0
    return 100.0 * (sum((value - mean) ** 2 for value in values) / (len(values) - 1)) ** 0.5 / mean


def load_average():
    try:
        return os.getloadavg()[0]
    except (AttributeError, OSError):
        return None


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    where = parser.add_mutually_exclusive_group(required=True)
    where.add_argument("--build-dir", help="CMake build directory containing float_filter_bench")
    where.add_argument("--binary", help="path of a float_filter_bench executable")
    parser.add_argument("--runs", type=int, default=10, help="fresh processes (default 10)")
    parser.add_argument("--pred", help="comma-separated predicates (default: all)")
    parser.add_argument("--workload", help="comma-separated workloads (default: all)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply the calls of every stream")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--allow-invalid", action="store_true",
                        help="write benchmarks with too few valid runs instead of failing")
    parser.add_argument("--out", required=True, help="write the aggregated JSON here")
    options = parser.parse_args()

    binary = options.binary or find_binary(options.build_dir)
    arguments = ["--scale", repr(options.scale), "--seed", str(options.seed)]
    if options.pred:
        arguments += ["--pred", options.pred]
    if options.workload:
        arguments += ["--workload", options.workload]

    load_before = load_average()
    runs = []
    for index in range(options.runs):
        runs.append(run_once(binary, arguments))
        sys.stderr.write(f"run {index + 1}/{options.runs}\n")
    load_after = load_average()

    metric = runs[0]["context"]["primary_metric"]
    needed = options.runs // 2 + 1
    benchmarks, too_few = [], []
    for position, first in enumerate(runs[0]["benchmarks"]):
        samples = [run["benchmarks"][position] for run in runs]
        if any(sample["name"] != first["name"] or sample["certified"] != first["certified"]
               or sample["calls"] != first["calls"] for sample in samples):
            sys.exit(f"{first['name']}: the runs did not measure the same stream")
        valid = [sample for sample in samples if sample["valid"]]
        entry = {key: first[key] for key in ("name", "predicate", "workload", "kernel", "unit",
                                             "calls", "certified")}
        entry["runs"] = options.runs
        entry["runs_valid"] = len(valid)
        entry["kept_chunks_median"] = median([sample["kept_chunks"] for sample in samples])
        entry["chunks"] = first["chunks"]
        if valid:
            for key in ("cycles", "instructions", "ns"):
                if key in first:
                    values = [sample[key] for sample in valid]
                    entry[key] = median(values)
                    entry[key + "_min"] = min(values)
                    entry[key + "_max"] = max(values)
                    entry[key + "_cv_percent"] = cv_percent(values)
        if len(valid) < needed:
            too_few.append(first["name"])
        benchmarks.append(entry)

    context = dict(runs[0]["context"])
    context["date"] = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    context["suite_command"] = ("tools/float_filter_bench.py --build-dir BUILD_DIR "
                                f"--runs {options.runs} --scale {options.scale!r} "
                                f"--seed {options.seed}"
                                + (f" --pred {options.pred}" if options.pred else "")
                                + (f" --workload {options.workload}" if options.workload else ""))
    context["runs"] = options.runs
    context["aggregate"] = ("median over the fresh processes whose result was valid; "
                            "*_cv_percent is the run-to-run variation")
    context["load_avg_1min_before"] = load_before
    context["load_avg_1min_after"] = load_after
    cvs = [entry[metric + "_cv_percent"] for entry in benchmarks if metric + "_cv_percent" in entry]
    if cvs:
        context["noise_cv_percent_median"] = median(cvs)
        context["noise_cv_percent_max"] = max(cvs)

    if too_few and not options.allow_invalid:
        sys.stderr.write("too few valid runs (fewer than %d of %d) for: %s\nNothing written; "
                         "repeat on a quieter machine.\n" % (needed, options.runs, ", ".join(too_few)))
        sys.exit(1)
    with open(options.out, "w", encoding="utf-8", newline="\n") as file:
        json.dump({"context": context, "benchmarks": benchmarks}, file, indent=1)
        file.write("\n")
    label = "CPU cycles" if metric == "cycles" else "WALL-CLOCK ns"
    print(f"{label} per call (per coordinate for `narrow`), median of {options.runs} runs")
    for entry in benchmarks:
        if metric in entry:
            print(f"  {entry['name']:55} {entry[metric]:8.2f}  "
                  f"(cv {entry[metric + '_cv_percent']:.1f}%, {entry['runs_valid']} valid)")
        else:
            print(f"  {entry['name']:55} no valid run")
    if too_few:
        print("too few valid runs for: " + ", ".join(too_few))


if __name__ == "__main__":
    main()
