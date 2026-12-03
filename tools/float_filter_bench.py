#!/usr/bin/env python3
"""Run float_filter_bench in several fresh processes and aggregate.

    tools/float_filter_bench.py --build-dir BUILD --runs 16 \\
        --out bench/results/float-filter-batch-apple-m4-appleclang-21.json
    tools/float_filter_bench.py --self-test

The experiment of issue 91 (docs/float-filter.md): what the batch kernels of
the binary32 filters cost next to the library's scalar call. One
float_filter_bench process is one pass over never-repeated inputs, so
repetitions are separate processes.

The chunks of a stream differ from each other (a Delaunay stream changes
along the triangulation; a mixture has more hard calls in one chunk than in
another), and one process times every chunk with one kernel only. So run r
is started with --rotation r mod K (K kernels): over K runs every kernel is
timed on every chunk. A benchmark is then combined chunk by chunk, as
tools/bench_suite.py combines the Delaunay streams: the median of every
chunk over the runs that timed it with that kernel and kept it, then the
total over the chunks of the stream that EVERY kernel has such a median for.
All kernels of a stream are so compared on the same calls, and the counts of
what those calls are (exact zeros, decided behind the library's first test,
not certified by each filter, and not certified by it although the library's
first test decides them) are those of the same chunks. With 2 K runs
every chunk has two samples per kernel, and the run-to-run variation is
that of each run's total over the medians' total on the same chunks.

With fewer than K runs, with --no-rotation, or where the scheduler took more
than a tenth of a stream's chunks away from some kernel, a stream has no such
common chunks: each kernel is then combined over its own chunks and the
stream is marked "same_chunks": false.

Exit status: 0 success; 1 a stream that should have common chunks has none,
or a benchmark has no chunk at all (the machine was too busy), and
--allow-invalid was not given: nothing is written; 2 error.
"""
import argparse
import datetime
import json
import os
import subprocess
import sys
import tempfile

EXIT_OK, EXIT_INVALID = 0, 3  # of float_filter_bench
# A stream is compared on common chunks if all but this share of its chunks
# have a kept sample for every kernel.
MAX_LOST_CHUNKS = 0.1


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


def aggregate(runs, metrics, expect_common):
    """(streams, benchmarks, problems) of the aggregated file.

    `runs` are the parsed outputs of float_filter_bench, `metrics` the per-chunk
    counts they carry ("cycles", "instructions", "ns"), `expect_common` whether
    the rotations of the runs cover every kernel on every chunk.
    """
    first = runs[0]
    for run in runs[1:]:
        if run["streams"] != first["streams"]:
            sys.exit("the runs did not measure the same streams")
        if [b["name"] for b in run["benchmarks"]] != [b["name"] for b in first["benchmarks"]]:
            sys.exit("the runs did not measure the same benchmarks")

    # samples[name][metric][chunk] = [(run, count), ...] over the runs that kept the chunk.
    samples = {}
    for index, run in enumerate(runs):
        for benchmark in run["benchmarks"]:
            mine = samples.setdefault(benchmark["name"], {metric: {} for metric in metrics})
            for position, chunk in enumerate(benchmark["chunk_index"]):
                if benchmark["chunk_kept"][position]:
                    for metric in metrics:
                        mine[metric].setdefault(chunk, []).append(
                            (index, benchmark["chunk_" + metric][position]))

    streams, benchmarks, problems = [], [], []
    for stream in first["streams"]:
        key = (stream["predicate"], stream["workload"])
        members = [b for b in first["benchmarks"] if (b["predicate"], b["workload"]) == key]
        count = stream["chunks"]
        covered = {b["name"]: set(samples[b["name"]][metrics[0]]) for b in members}
        common = set(range(count))
        for chunks in covered.values():
            common &= chunks
        same_chunks = len(common) >= (1.0 - MAX_LOST_CHUNKS) * count
        if expect_common and not same_chunks:
            problems.append(f"{key[0]}/{key[1]}: only {len(common)} of {count} chunks were kept "
                            "for every kernel")
        used_by_all = sorted(common) if same_chunks else None

        entry = {"predicate": key[0], "workload": key[1], "points": stream["points"],
                 "chunks": count, "same_chunks": same_chunks,
                 "chunks_compared": len(common) if same_chunks else 0}
        # What the calls of the compared chunks are (of all chunks if the
        # kernels have no common ones).
        counted = used_by_all if same_chunks else list(range(count))
        entry["calls"] = len(counted) * first["context"]["chunk_calls"]
        entry["zero"] = sum(stream["chunk_zero"][i] for i in counted)
        entry["behind_first_test"] = sum(stream["chunk_behind_first_test"][i] for i in counted)
        for name in ("not_certified", "handed_on_easy"):
            entry[name] = {filter_name: sum(values[i] for i in counted)
                           for filter_name, values in stream["chunk_" + name].items()}
        streams.append(entry)

        for benchmark in members:
            name = benchmark["name"]
            used = used_by_all if same_chunks else sorted(covered[name])
            result = {key: benchmark[key] for key in ("name", "predicate", "workload", "kernel", "unit")}
            result["runs"] = len(runs)
            result["runs_valid"] = sum(
                1 for run in runs for b in run["benchmarks"] if b["name"] == name and b["valid"])
            result["chunks"] = len(used)
            if not used:
                problems.append(f"{name}: no chunk was kept")
                benchmarks.append(result)
                continue
            units = len(used) * benchmark["chunk_units"]
            result["units"] = units
            result["samples_per_chunk_min"] = min(len(samples[name][metrics[0]][i]) for i in used)
            for metric in metrics:
                mine = samples[name][metric]
                medians = {i: median([value for _, value in mine[i]]) for i in used}
                total = sum(medians.values())
                result[metric] = total / units
                # Each run's total over its chunks against the medians' total on the same chunks.
                ratios = []
                for index in range(len(runs)):
                    own = [(i, value) for i in used for run, value in mine[i] if run == index]
                    theirs = sum(medians[i] for i, _ in own)
                    if own and theirs > 0:
                        ratios.append(sum(value for _, value in own) / theirs)
                result[metric + "_min"] = result[metric] * min(ratios)
                result[metric + "_max"] = result[metric] * max(ratios)
                result[metric + "_cv_percent"] = cv_percent(ratios)
            benchmarks.append(result)
    return streams, benchmarks, problems


def self_test():
    """aggregate() on made-up runs whose chunks and costs are known. Returns the exit status."""
    kernels, base = ["k0", "k1", "k2", "k3"], [10, 20, 30, 40]  # raw counts per unit
    chunks, units, chunk_calls = 20, 100, 50
    weight = [index + 1 for index in range(chunks)]  # the chunks differ in cost
    not_certified = [3 * index for index in range(chunks)]

    def made_up_run(rotation, factor, lost=()):
        """One process: chunk i timed with kernel (i + rotation) mod 4; `lost`: (kernel, chunk)."""
        stream = {"predicate": "p", "workload": "w", "points": 0, "chunks": chunks,
                  "chunk_zero": [1] * chunks, "chunk_behind_first_test": [2] * chunks,
                  "chunk_not_certified": {"d": not_certified},
                  "chunk_handed_on_easy": {"d": [1] * chunks}}
        benchmarks = []
        for number, kernel in enumerate(kernels):
            mine = [index for index in range(chunks) if (index + rotation) % len(kernels) == number]
            benchmarks.append({
                "name": f"p/w/{kernel}", "predicate": "p", "workload": "w", "kernel": kernel,
                "unit": "call", "valid": True, "chunk_units": units, "chunk_index": mine,
                "chunk_kept": [0 if (kernel, index) in lost else 1 for index in mine],
                "chunk_cycles": [round(base[number] * weight[index] * units * factor) for index in mine]})
        return {"context": {"chunk_calls": chunk_calls}, "streams": [stream], "benchmarks": benchmarks}

    failures = []

    def expect(what, condition):
        if not condition:
            failures.append(what)

    def close(a, b):
        return abs(a - b) <= 1e-9 * abs(b)

    # Two samples of every kernel on every chunk, 2% apart: the median is 1% up.
    rotated = [made_up_run(index % 4, 1.0 if index < 4 else 1.02) for index in range(8)]
    streams, benchmarks, problems = aggregate(rotated, ["cycles"], True)
    mean_weight = sum(weight) / chunks
    expect("rotated runs: no problem", not problems)
    expect("rotated runs: all chunks are compared",
           streams[0]["same_chunks"] and streams[0]["chunks_compared"] == chunks
           and streams[0]["calls"] == chunks * chunk_calls
           and streams[0]["not_certified"]["d"] == sum(not_certified))
    for number, entry in enumerate(benchmarks):
        expect(f"rotated runs: the cost of {entry['kernel']}",
               close(entry["cycles"], base[number] * mean_weight * 1.01)
               and entry["chunks"] == chunks and entry["samples_per_chunk_min"] == 2
               and close(entry["cycles_min"], entry["cycles"] / 1.01)
               and close(entry["cycles_max"], entry["cycles"] * 1.02 / 1.01))

    # One kernel loses a chunk in both runs that time it there: every kernel is
    # then compared without that chunk, and so are the counts of the calls.
    lost = [made_up_run(index % 4, 1.0, lost={("k1", 6)}) for index in range(8)]
    streams, benchmarks, problems = aggregate(lost, ["cycles"], True)
    rest = [index for index in range(chunks) if index != 6]
    expect("a lost chunk: no problem, it is one of twenty", not problems)
    expect("a lost chunk: it is left out of the counts",
           streams[0]["same_chunks"] and streams[0]["chunks_compared"] == chunks - 1
           and streams[0]["not_certified"]["d"] == sum(not_certified[index] for index in rest))
    for number, entry in enumerate(benchmarks):
        expect(f"a lost chunk: {entry['kernel']} is combined without it",
               entry["chunks"] == chunks - 1
               and close(entry["cycles"], base[number] * sum(weight[index] for index in rest) / len(rest)))

    # Too many lost chunks: reported, and every kernel combined over its own.
    many = {("k1", index) for index in range(0, chunks, 4)}
    streams, benchmarks, problems = aggregate(
        [made_up_run(index % 4, 1.0, lost=many) for index in range(8)], ["cycles"], True)
    expect("many lost chunks: reported", len(problems) == 1 and not streams[0]["same_chunks"])
    expect("many lost chunks: the other kernels keep all their chunks",
           benchmarks[0]["chunks"] == chunks and benchmarks[1]["chunks"] == chunks - len(many))

    # Without rotation every kernel has its own chunks, which differ in cost.
    streams, benchmarks, problems = aggregate(
        [made_up_run(0, 1.0) for index in range(4)], ["cycles"], False)
    expect("no rotation: not a problem, but not the same chunks",
           not problems and not streams[0]["same_chunks"] and streams[0]["chunks_compared"] == 0)
    for number, entry in enumerate(benchmarks):
        own = [weight[index] for index in range(chunks) if index % 4 == number]
        expect(f"no rotation: {entry['kernel']} over its own chunks",
               entry["chunks"] == len(own) and close(entry["cycles"], base[number] * sum(own) / len(own)))

    # Runs that saw different calls are refused.
    other = made_up_run(1, 1.0)
    other["streams"][0]["chunk_zero"][3] += 1
    try:
        aggregate([made_up_run(0, 1.0), other], ["cycles"], False)
        expect("runs with different streams are refused", False)
    except SystemExit:
        pass

    for failure in failures:
        print("SELF-TEST FAILED: " + failure)
    print(f"float_filter_bench.py --self-test: {'FAIL' if failures else 'PASS'}")
    return 1 if failures else 0


def write_result(path, context, streams, benchmarks):
    """One stream and one benchmark per line: the file stays readable in a diff."""
    lines = ["{", ' "context": {']
    items = list(context.items())
    for index, (key, value) in enumerate(items):
        lines.append(f"  {json.dumps(key)}: {json.dumps(value)}" + ("," if index + 1 < len(items) else ""))
    lines += [" },", ' "streams": [']
    lines += ["  " + json.dumps(entry) + ("," if index + 1 < len(streams) else "")
              for index, entry in enumerate(streams)]
    lines += [" ],", ' "benchmarks": [']
    lines += ["  " + json.dumps(entry) + ("," if index + 1 < len(benchmarks) else "")
              for index, entry in enumerate(benchmarks)]
    lines += [" ]", "}"]
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join(lines) + "\n")


def main():
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    where = parser.add_mutually_exclusive_group(required=True)
    where.add_argument("--build-dir", help="CMake build directory containing float_filter_bench")
    where.add_argument("--binary", help="path of a float_filter_bench executable")
    parser.add_argument("--runs", type=int, default=16,
                        help="fresh processes (default 16: two samples of every kernel on every chunk)")
    parser.add_argument("--pred", help="comma-separated predicates (default: all)")
    parser.add_argument("--workload", help="comma-separated workloads (default: those of the binary)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply the calls of every stream")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--column-stride", type=int,
                        help="the columns of a chunk are this many values apart (default: back to back)")
    parser.add_argument("--no-rotation", action="store_true",
                        help="every run times chunk i with kernel i mod K: the kernels are then "
                             "timed on different chunks")
    parser.add_argument("--allow-invalid", action="store_true",
                        help="write the file although chunks or whole benchmarks are missing")
    parser.add_argument("--out", required=True, help="write the aggregated JSON here")
    options = parser.parse_args()
    if options.runs < 1:
        sys.exit("--runs must be at least 1")

    binary = options.binary or find_binary(options.build_dir)
    arguments = ["--scale", repr(options.scale), "--seed", str(options.seed)]
    if options.pred:
        arguments += ["--pred", options.pred]
    if options.workload:
        arguments += ["--workload", options.workload]
    if options.column_stride:
        arguments += ["--column-stride", str(options.column_stride)]

    load_before = load_average()
    runs, num_kernels = [], None
    for index in range(options.runs):
        rotation = 0 if options.no_rotation or num_kernels is None else index % num_kernels
        runs.append(run_once(binary, arguments + ["--rotation", str(rotation)]))
        num_kernels = runs[-1]["context"]["num_kernels"]
        if runs[-1]["context"]["rotation"] != rotation:
            sys.exit(f"run {index + 1} did not use rotation {rotation}")
        sys.stderr.write(f"run {index + 1}/{options.runs}\n")
    load_after = load_average()

    metric = runs[0]["context"]["primary_metric"]
    metrics = ["cycles", "instructions", "ns"] if metric == "cycles" else ["ns"]
    expect_common = not options.no_rotation and options.runs >= num_kernels
    streams, benchmarks, problems = aggregate(runs, metrics, expect_common)

    context = dict(runs[0]["context"])
    del context["rotation"]
    context["date"] = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    context["suite_command"] = ("tools/float_filter_bench.py --build-dir BUILD_DIR "
                                f"--runs {options.runs} --scale {options.scale!r} "
                                f"--seed {options.seed}"
                                + (f" --pred {options.pred}" if options.pred else "")
                                + (f" --workload {options.workload}" if options.workload else "")
                                + (f" --column-stride {options.column_stride}"
                                   if options.column_stride else "")
                                + (" --no-rotation" if options.no_rotation else ""))
    context["runs"] = options.runs
    context["rotations"] = ("0 in every run" if options.no_rotation
                            else f"run r (from 0) has rotation r mod {num_kernels}")
    context["aggregate"] = ("per chunk the median over the runs that timed it with the kernel and "
                            "kept it, then the total over the chunks every kernel of the stream has "
                            "such a median for (same_chunks), per call; *_cv_percent is the "
                            "variation of each run's total over the medians' total on its chunks")
    context["same_chunks"] = all(stream["same_chunks"] for stream in streams)
    context["load_avg_1min_before"] = load_before
    context["load_avg_1min_after"] = load_after
    cvs = [entry[metric + "_cv_percent"] for entry in benchmarks if metric + "_cv_percent" in entry]
    if cvs:
        context["noise_cv_percent_median"] = median(cvs)
        context["noise_cv_percent_max"] = max(cvs)

    if problems and not options.allow_invalid:
        sys.stderr.write("\n".join(problems) + "\nNothing written; repeat on a quieter machine.\n")
        sys.exit(1)
    write_result(options.out, context, streams, benchmarks)
    label = "CPU cycles" if metric == "cycles" else "WALL-CLOCK ns"
    print(f"{label} per call (per coordinate for `narrow`), {options.runs} runs, per chunk the "
          "median over the runs that timed it")
    for entry in benchmarks:
        if metric in entry:
            print(f"  {entry['name']:60} {entry[metric]:8.2f}  "
                  f"(cv {entry[metric + '_cv_percent']:.1f}%, {entry['chunks']} chunks, "
                  f"at least {entry['samples_per_chunk_min']} samples each)")
        else:
            print(f"  {entry['name']:60} no chunk was kept")
    if not context["same_chunks"]:
        print("the kernels of some stream were not timed on the same chunks")
    for problem in problems:
        print(problem)


if __name__ == "__main__":
    main()
