#!/usr/bin/env python3
"""Run the benchmark suite in several fresh processes and aggregate.

One bench_predicates process is one pass over never-repeated inputs.
Repetitions therefore have to be separate processes: this tool runs the same
binary --runs times, takes the median over the runs for every benchmark, and
reports the run-to-run coefficient of variation, which is the harness's own
noise floor on this machine at this moment.

The chunks of a Delaunay stream or triangulation (--suite delaunay) differ
from each other, so a run that lost chunks to the scheduler measured another
part of the stream than a run that did not. Such a benchmark is combined
chunk by chunk: the median of every chunk over the runs that kept it, then
the total over all chunks. A chunk that no run kept takes the mean of its
nearest kept neighbours; nothing is written if more than 5% of the chunks
are such.

Several implementations (--impl a,b,c) are run in turn, round after round,
so that a change of the machine's load during the measurement meets all of
them alike; one file per implementation is written, and --out needs {impl}
in its name. That matters for whole triangulations, which use tens of
megabytes and slow down when other programs compete for the caches.

Example (the canonical baseline of the pristine reference):

    cmake -S . -B build-bench -DCMAKE_BUILD_TYPE=Release
    cmake --build build-bench -j 10 --target bench_predicates
    tools/bench_suite.py --build-dir build-bench --runs 10 --overhead \\
        --out bench/results/baseline.json

Exit status: 0 success; 1 a benchmark had too few valid runs (machine too
busy; nothing is written unless --allow-invalid); 2 error.
"""
import argparse
import json
import sys

import benchlib


def parse_arguments():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    where = parser.add_mutually_exclusive_group(required=True)
    where.add_argument("--build-dir", help="CMake build directory containing bench_predicates")
    where.add_argument("--binary", help="path of a bench_predicates executable")
    parser.add_argument("--impl", default="reference",
                        help="implementation, or several separated by commas, run in turn "
                             "(default: reference)")
    parser.add_argument("--overhead", action="store_true",
                        help="also measure the harness overhead (implementation 'overhead' on uniform)")
    parser.add_argument("--runs", type=int, default=10, help="fresh processes per implementation (default 10)")
    benchlib.add_suite_arguments(parser)
    parser.add_argument("--pred", help="comma-separated predicates (default: all)")
    parser.add_argument("--workload", help="comma-separated workloads (default: all)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply every workload's calls")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--latency", action="store_true", help="latency mode instead of throughput")
    parser.add_argument("--allow-invalid", action="store_true",
                        help="report benchmarks with too few valid runs instead of failing")
    parser.add_argument("--out", help="write the aggregated JSON here; with several "
                                      "implementations, {impl} stands for the implementation")
    return parser.parse_args()


def aggregate(name, samples, runs, metric):
    """One aggregated benchmark entry from the per-run entries `samples`."""
    valid = [sample for sample in samples if sample["valid"]]
    first = samples[0]
    entry = {
        "name": name,
        "run_name": name,
        "run_type": "aggregate",
        "aggregate_name": "median",
        "repetitions": runs,
        "threads": 1,
        "time_unit": "ns",
        "implementation": first["implementation"],
        "predicate": first["predicate"],
        "workload": first["workload"],
        "calls": first["calls"],
        "runs": runs,
        "runs_valid": len(valid),
        "checksum": first["checksum"],
        # False only for a comparator whose signs differ from the reference's.
        "checksum_checked": all(sample.get("checksum_checked", True) for sample in samples),
        "checksum_ok": all(sample.get("checksum_ok", True) for sample in samples),
        "input_hash": first["input_hash"],
    }
    if valid:
        ns = [sample["real_time"] for sample in valid]
        entry["iterations"] = valid[0]["iterations"]
        entry["real_time"] = entry["cpu_time"] = benchlib.median(ns)
        entry["ns_min"] = min(ns)
        entry["ns_cv_percent"] = benchlib.cv_percent(ns)
        if metric == "cycles":
            cycles = [sample["cycles"] for sample in valid]
            instructions = [sample["instructions"] for sample in valid]
            entry["cycles"] = benchlib.median(cycles)
            entry["cycles_min"] = min(cycles)
            entry["cycles_max"] = max(cycles)
            entry["cycles_cv_percent"] = benchlib.cv_percent(cycles)
            entry["instructions"] = benchlib.median(instructions)
            entry["instructions_cv_percent"] = benchlib.cv_percent(instructions)
    return entry


def combine_probes(probes):
    """The latency probes of the runs (the context entry "latency_probe") as one.

    Every process of a latency measurement first checks that the processor
    does not let the calls of the latency loop overlap, and stops if it does.
    Kept here: in how many runs the check could be made, and per loop the
    median over those runs of the two numbers it compares.
    """
    verified = [probe for probe in probes if probe["verified"]]
    # Without a cycle counter nothing is judged ("verified" is null).
    usable = verified or [probe for probe in probes if probe["verified"] is None]
    combined = {key: value for key, value in probes[0].items() if key not in ("verified", "loops")}
    combined["runs_verified"] = len(verified)
    combined["loops"] = {
        loop: {key: benchlib.median([probe["loops"][loop][key] for probe in usable])
               for key in ("shuffled", "random_order")}
        for loop in (usable[0]["loops"] if usable else {})}
    return combined


# A benchmark that is combined chunk by chunk may have at most this share of
# chunks that no run kept. Such a chunk takes the mean of its nearest kept
# neighbours on either side: the cost of a stream changes slowly along it.
MAX_NEVER_KEPT = 0.05


def aggregate_by_chunk(name, samples, runs, metric):
    """Like aggregate(), for a benchmark whose chunks differ from each other."""
    first = samples[0]
    chunks = first["chunks"]
    calls = chunks * first["chunk_calls"]
    # Per chunk: how many runs kept it.
    kept = [sum(1 for sample in samples if sample["chunk_kept"][i]) for i in range(chunks)]
    entry = {
        "name": name,
        "run_name": name,
        "run_type": "aggregate",
        "aggregate_name": "median per chunk",
        "repetitions": runs,
        "threads": 1,
        "time_unit": "ns",
        "implementation": first["implementation"],
        "predicate": first["predicate"],
        "workload": first["workload"],
        "calls": first["calls"],
        "runs": runs,
        "runs_valid": sum(1 for sample in samples if sample["valid"]),
        "chunks": chunks,
        # How many runs kept the weakest chunk, the median chunk, and how
        # many chunks no run kept (their cost is interpolated).
        "chunk_runs_min": min(kept),
        "chunk_runs_median": benchlib.median(kept),
        "chunks_never_kept": kept.count(0),
        "checksum": first["checksum"],
        "checksum_checked": all(sample.get("checksum_checked", True) for sample in samples),
        "checksum_ok": all(sample.get("checksum_ok", True) for sample in samples),
        "input_hash": first["input_hash"],
    }
    if entry["chunks_never_kept"] > MAX_NEVER_KEPT * chunks:
        return entry

    def combine(key):
        """(total per call, [each run's total over its kept chunks / the medians' total])."""
        medians = [benchlib.median([sample[key][i] for sample in samples if sample["chunk_kept"][i]])
                   if kept[i] else None for i in range(chunks)]
        ratios = []
        for sample in samples:
            mine = sum(sample[key][i] for i in range(chunks) if sample["chunk_kept"][i])
            theirs = sum(medians[i] for i in range(chunks) if sample["chunk_kept"][i])
            if theirs > 0:
                ratios.append(mine / theirs)
        # A chunk no run kept: the mean of the nearest kept chunk on each side.
        known = [i for i in range(chunks) if kept[i]]
        total = 0.0
        for i in range(chunks):
            if kept[i]:
                total += medians[i]
            else:
                sides = ([medians[max(k for k in known if k < i)]] if known[0] < i else []) + \
                        ([medians[min(k for k in known if k > i)]] if known[-1] > i else [])
                total += sum(sides) / len(sides)
        return total / calls, ratios

    entry["iterations"] = calls
    ns, ratios = combine("chunk_ns")
    entry["real_time"] = entry["cpu_time"] = ns
    entry["ns_min"] = ns * min(ratios)
    entry["ns_cv_percent"] = benchlib.cv_percent(ratios)
    if metric == "cycles":
        cycles, ratios = combine("chunk_cycles")
        entry["cycles"] = cycles
        entry["cycles_min"] = cycles * min(ratios)
        entry["cycles_max"] = cycles * max(ratios)
        entry["cycles_cv_percent"] = benchlib.cv_percent(ratios)
        instructions, ratios = combine("chunk_instructions")
        entry["instructions"] = instructions
        entry["instructions_cv_percent"] = benchlib.cv_percent(ratios)
    return entry


def main():
    options = parse_arguments()
    if options.runs < 1:
        sys.exit("--runs must be at least 1")
    if options.end_to_end and (options.suite != "delaunay" or options.overhead or options.pred
                               or options.latency):
        sys.exit("--end-to-end needs --suite delaunay and takes no --overhead, --pred or --latency")
    implementations = options.impl.split(",")
    if len(implementations) > 1 and options.out and "{impl}" not in options.out:
        sys.exit("with several implementations --out needs {impl} in its name")
    try:
        binary = options.binary or benchlib.find_binary(options.build_dir)
        jobs = [(implementation, benchlib.selection_arguments(options))
                for implementation in implementations]
        if options.overhead:
            overhead_options = argparse.Namespace(**vars(options))
            overhead_options.workload = "uniform"
            jobs.append(("overhead", benchlib.selection_arguments(overhead_options)))

        load_before = benchlib.load_average()
        runs = []  # (implementation, parsed JSON)
        for run in range(options.runs):
            for implementation, arguments in jobs:
                print(f"run {run + 1}/{options.runs}: {implementation}", file=sys.stderr, flush=True)
                runs.append((implementation, benchlib.run_bench(binary, ["--impl", implementation, *arguments])))
        load_after = benchlib.load_average()
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2

    # One report and one file per implementation; the overhead goes with the first.
    status = 0
    for index, implementation in enumerate(implementations):
        selected = [(name, data) for name, data in runs
                    if name == implementation or (index == 0 and name == "overhead")]
        out = options.out.replace("{impl}", implementation) if options.out else None
        status = max(status, report(options, selected, load_before, load_after, out))
    return status


def report(options, runs, load_before, load_after, out):
    """Aggregates the runs of one implementation, prints the table, writes `out`."""
    context = dict(runs[0][1]["context"])
    metric, metric_label = benchlib.metric_of(context)
    # Inputs are deterministic: every run must have seen the same ones.
    samples, order, workloads = {}, [], {}
    for _, data in runs:
        for benchmark in data["benchmarks"]:
            name = benchmark["name"]
            if name not in samples:
                samples[name] = []
                order.append(name)
            elif samples[name][0]["input_hash"] != benchmark["input_hash"]:
                print(f"ERROR: {name}: the inputs differ between runs", file=sys.stderr)
                return 2
            samples[name].append(benchmark)
        for workload in data["workloads"]:
            workloads[(workload["predicate"], workload["workload"])] = workload

    benchmarks = [
        (aggregate if samples[name][0].get("chunks_identically_distributed", True)
         else aggregate_by_chunk)(name, samples[name], options.runs, metric)
        for name in order]

    # "implementation" and "implementation_description" stay: they are the
    # measured implementation's (for a comparator: its version and flags).
    for key in ("date", "command", "load_avg"):
        context.pop(key, None)
    context["date"] = runs[0][1]["context"]["date"]
    context["suite_command"] = "tools/bench_suite.py " + " ".join(sys.argv[1:])
    context["runs"] = options.runs
    context["aggregate"] = "median over fresh processes; *_cv_percent is the run-to-run variation"
    if any("chunk_runs_min" in entry for entry in benchmarks):
        context["aggregate"] += (
            ". A Delaunay stream or triangulation (aggregate_name 'median per chunk'): the median "
            "of every chunk over the runs that kept it, summed over the chunks (a chunk no run "
            "kept, counted in chunks_never_kept, takes the mean of its nearest kept neighbours); "
            "its *_cv_percent is the variation, between runs, of a run's kept chunks relative to "
            "those medians")
    context["load_avg_1min_before"] = load_before
    context["load_avg_1min_after"] = load_after
    if "latency_probe" in context:
        context["latency_probe"] = combine_probes(
            [data["context"]["latency_probe"] for _, data in runs])
    result = {"context": context, "workloads": list(workloads.values()), "benchmarks": benchmarks}

    # --- Report
    key = "cycles" if metric == "cycles" else "real_time"
    print(f"Metric: {metric_label}. {options.runs} fresh processes per implementation, "
          f"{context['cxx_compiler']}, {context['cpu']}.")
    print()
    print(f"| benchmark | {metric}/call | run-to-run CV | ns/call (median) | ns/call (min) | valid runs |")
    print("|---|--:|--:|--:|--:|--:|")
    needed = options.runs // 2 + 1
    too_few, noise = [], []
    for entry in benchmarks:
        valid_runs = f"{entry['runs_valid']}/{options.runs}"
        if "chunk_runs_min" in entry:
            # Combined chunk by chunk: what counts is how often a chunk was kept.
            valid_runs = (f"{entry['chunk_runs_median']:g}/{options.runs} for the median chunk, "
                          f"{entry['chunks_never_kept']} of {entry['chunks']} chunks never")
            if entry["chunks_never_kept"] > MAX_NEVER_KEPT * entry["chunks"]:
                too_few.append(entry["name"])
        elif entry["runs_valid"] < needed:
            too_few.append(entry["name"])
        if key not in entry:
            print(f"| `{entry['name']}` | - | - | - | - | {valid_runs} |")
            continue
        cv = entry["cycles_cv_percent"] if metric == "cycles" else entry["ns_cv_percent"]
        if entry["implementation"] != "overhead":
            noise.append((cv, entry["name"]))
        print(f"| `{entry['name']}` | {benchlib.format_number(entry[key])} | {cv:.2f}% | "
              f"{benchlib.format_number(entry['real_time'])} | {benchlib.format_number(entry['ns_min'])} | "
              f"{valid_runs} |")
    print()
    if noise and options.runs > 1:
        noise.sort()
        worst_cv, worst_name = noise[-1]
        median_cv = noise[len(noise) // 2][0]
        result["context"]["noise_cv_percent_median"] = median_cv
        result["context"]["noise_cv_percent_max"] = worst_cv
        result["context"]["noise_cv_percent_max_benchmark"] = worst_name
        print(f"Noise floor (same binary, run-to-run CV of {metric}/call): "
              f"median {median_cv:.2f}%, max {worst_cv:.2f}% ({worst_name}).")
    if load_before is not None:
        print(f"Load average (1 min): {load_before:.2f} before, {load_after:.2f} after.")

    if too_few and not options.allow_invalid:
        print(f"ERROR: fewer than {needed} of {options.runs} runs were valid (for a Delaunay stream or "
              f"triangulation: more than {100 * MAX_NEVER_KEPT:.0f}% of the chunks were kept by no run) "
              f"for: {', '.join(too_few)}.\n"
              "The machine is too busy (chunks were scheduled off the performance cores). "
              "Nothing was written.", file=sys.stderr)
        return 1
    if out:
        with open(out, "w") as file:
            json.dump(result, file, indent=1)
            file.write("\n")
        print(f"Wrote {out}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
