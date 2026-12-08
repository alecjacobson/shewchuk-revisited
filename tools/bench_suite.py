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

Before the first process the tool reads the timed loops of the program it is
about to measure, with tools/check_loop_placement.py, as the test
bench.loop_placement does in a build tree: where the loops lie, how many
instructions stand behind the call of a summing loop, and which registers
hold its sum and its pointer (docs/benchmarking.md, "The registers of the
summing loop": with the two in the registers of one pair, a comparator's
first filter read three times its cycles). A program whose loops the check
refuses is not measured, and the file of one that passes says what was read
("loops_read" in its context), which tools/check_results.py requires of the
committed files. That is done on macOS for arm64, where the rule was
measured and the committed files are; on other systems nothing is read, and
the file says so. With --allow-invalid a refused program is measured anyway:
the file records the refusal, and is none for the committed results.

Exit status: 0 success; 1 a benchmark had too few valid runs (machine too
busy; nothing is written unless --allow-invalid); 2 error, also a program
whose timed loops the check refuses or cannot read (nothing is measured
unless --allow-invalid).
"""
import argparse
import json
import os
import platform
import re
import sys

import benchlib
import check_loop_placement

# What the check of the timed loops asks of the summing loops of the standard
# suite, as the build does for the test bench.loop_placement
# (bench/CMakeLists.txt): this many instructions behind their call.
BEHIND_THE_CALL = 8
# The run-to-run variation of cycles per call that the harness was asked to
# stay below on every workload, the branching ones included (issue 17): the
# report says how many benchmarks of a file do and names those that do not.
NOISE_LIMIT_PERCENT = 1.0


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
                        help="report benchmarks with too few valid runs instead of failing, and "
                             "measure a program whose timed loops the check refuses or cannot "
                             "read (the file says so)")
    parser.add_argument("--nm", help="the nm that reads the program's symbols for the check of "
                                     "its timed loops (default: CMAKE_NM of --build-dir, or nm)")
    parser.add_argument("--objdump", help="the objdump that disassembles the loops (default: "
                                          "CMAKE_OBJDUMP of --build-dir, or objdump)")
    parser.add_argument("--out", help="write the aggregated JSON here; with several "
                                      "implementations, {impl} stands for the implementation")
    return parser.parse_args()


def tool_of(options, name, cache_entry):
    """The path of nm or objdump: as given, else as the build tree of --build-dir found it
    (its CMakeCache.txt, which is what the test bench.loop_placement of that tree uses), else
    the bare name, for the search path."""
    given = getattr(options, name)
    if given:
        return given
    if options.build_dir:
        try:
            with open(os.path.join(options.build_dir, "CMakeCache.txt")) as cache:
                found = re.search(rf"^{cache_entry}:[A-Z]+=(.+)$", cache.read(), re.MULTILINE)
        except OSError:
            found = None
        if found and not found.group(1).endswith("-NOTFOUND"):
            return found.group(1)
    return name


def loops_are_judged(system=None, machine=None):
    """Whether this tool reads the timed loops of the program it measures: on macOS for
    arm64, where the rule of tools/check_loop_placement.py was measured (the Apple M4)."""
    system = sys.platform if system is None else system
    machine = platform.machine() if machine is None else machine
    return system == "darwin" and machine == "arm64"


def read_loops(binary, nm, objdump, judged=None):
    """(what a result file says about the timed loops of `binary`, the lines of the check).

    The first is the entry "loops_read" of the context of the file:
      "judged"         whether the loops were read and judged (loops_are_judged())
      "reason"         if not: why
      "passed"         whether the check passed
      "refused"        the functions whose loop it refused
      "summing_loops"  per summing loop, the registers that hold its sum and
                       those the arguments of its call are computed from, as
                       the check lists them
      "by"             the check, as a command
    Raises benchlib.BenchError if the program could not be read.
    """
    if judged is None:
        judged = loops_are_judged()
    if not judged:
        return {"judged": False,
                "reason": "the place and the registers of a timed loop are judged on macOS for "
                          "arm64, where the rule was measured (the Apple M4); this is "
                          f"{sys.platform} on {platform.machine()}"}, []
    lines, registers = [], {}
    try:
        passed, verdicts = check_loop_placement.check_program(
            binary, nm, objdump, out=lines.append, behind_the_call=BEHIND_THE_CALL,
            registers=registers)
    except check_loop_placement.reading.CheckError as error:
        raise benchlib.BenchError(f"the timed loops of {binary} could not be read: {error}")
    return {"judged": True, "passed": passed,
            "refused": sorted(name for name, ok in verdicts.items() if not ok),
            "summing_loops": registers,
            "by": f"tools/check_loop_placement.py --behind-the-call {BEHIND_THE_CALL}, before "
                  "the first process"}, lines


def loops_of(options, binary):
    """read_loops() for the program this run measures, or None if that program is not to be
    measured: its loops were refused, or could not be read, and --allow-invalid was not given.
    Says what it found on the standard error stream."""
    try:
        record, lines = read_loops(binary, tool_of(options, "nm", "CMAKE_NM"),
                                   tool_of(options, "objdump", "CMAKE_OBJDUMP"))
    except benchlib.BenchError as error:
        if not options.allow_invalid:
            print(f"ERROR: {error}\nNothing was measured. (--allow-invalid measures a program "
                  "whose loops were not read; the file then says so.)", file=sys.stderr)
            return None
        print(f"NOT READ, and measured anyway (--allow-invalid): {error}", file=sys.stderr)
        return {"judged": False, "reason": str(error)}
    if not record["judged"]:
        print(f"the timed loops of {binary} were not read: {record['reason']}", file=sys.stderr)
        return record
    if record["passed"]:
        print(f"the timed loops of {binary} pass tools/check_loop_placement.py; its summing "
              "loops: " + "; ".join(
                  f"{name} sum {', '.join(found['sum']) or 'in no saved register'}, arguments "
                  f"from {', '.join(found['arguments_from']) or 'no saved register'}"
                  for name, found in sorted(record["summing_loops"].items())),
              file=sys.stderr, flush=True)
        return record
    print(f"the timed loops of {binary}:", file=sys.stderr)
    for line in lines:
        print(line, file=sys.stderr)
    if not options.allow_invalid:
        print(f"ERROR: tools/check_loop_placement.py refuses the timed loops of {binary} "
              f"({', '.join(record['refused']) or 'too few of them'}): what such a program "
              "reads is not what the committed tables are of (docs/benchmarking.md, \"The "
              "harness's own placement\").\nNothing was measured. (--allow-invalid measures it "
              "anyway; the file then says that its loops were refused.)", file=sys.stderr)
        return None
    print("REFUSED LOOPS, and measured anyway (--allow-invalid): the file says so, and is none "
          "for the committed results", file=sys.stderr, flush=True)
    return record


def noise_report(noise, metric, limit=NOISE_LIMIT_PERCENT):
    """What a run says about its own noise: (the lines of the report, the entries of the
    context of its file). `noise` is [(run-to-run CV in percent, benchmark name)] of the
    benchmarks of one implementation, the same binary in every process."""
    ordered = sorted(noise)
    worst_cv, worst_name = ordered[-1]
    median_cv = ordered[len(ordered) // 2][0]
    above = [(cv, name) for cv, name in reversed(ordered) if cv >= limit]
    lines = [f"Noise floor (same binary, run-to-run CV of {metric}/call): "
             f"median {median_cv:.2f}%, max {worst_cv:.2f}% ({worst_name}).",
             f"Run-to-run variation below {limit:g}%: {len(ordered) - len(above)} of "
             f"{len(ordered)} benchmarks"
             + ("; not: " + ", ".join(f"{name} ({cv:.2f}%)" for cv, name in above)
                if above else "") + "."]
    entries = {"noise_cv_percent_median": median_cv, "noise_cv_percent_max": worst_cv,
               "noise_cv_percent_max_benchmark": worst_name,
               "noise_cv_percent_limit": limit,
               "noise_at_or_above_limit": [name for _, name in above]}
    return lines, entries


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
               for key in numbers}
        for loop, numbers in (usable[0]["loops"] if usable else {}).items()}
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
        # The loops of the program, before anything is measured.
        loops = loops_of(options, binary)
        if loops is None:
            return 2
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
        status = max(status, report(options, selected, load_before, load_after, out, loops))
    return status


def report(options, runs, load_before, load_after, out, loops):
    """Aggregates the runs of one implementation, prints the table, writes `out`. `loops` is
    what read_loops() found in the program, for the context of the file."""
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
    context["loops_read"] = loops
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
        lines, entries = noise_report(noise, metric)
        result["context"].update(entries)
        for line in lines:
            print(line)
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
