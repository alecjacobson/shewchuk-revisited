#!/usr/bin/env python3
"""Measure several builds or implementations side by side, in interleaved rounds.

    tools/bench_rounds.py \\
        --side reference@x86-64 build-x86-64 reference \\
        --side library@x86-64   build-x86-64 library \\
        --ratio reference@x86-64 library@x86-64 \\
        --rounds 16 --raw-dir raw --out paired.json

For machines whose absolute times cannot be trusted: virtual machines and
hosted CI runners, which have no cycle counter, a clock frequency nobody
controls and neighbours. A side is a label, a build directory (or a
bench_predicates executable) and an implementation. A round runs every side
once, each in a fresh process, on identical inputs; the order rotates from
round to round, so that every side is measured next to every other and under
the same conditions on average. What is trustworthy on such a machine is the
ratio of two sides within a round, not a time: the tool keeps, per benchmark
and round, the time per call of every side over the chunks that were kept in
all of them, and --ratio prints the median over rounds of a ratio with its
95% confidence interval.

--out receives one JSON file: the machine, every side's build, and per
benchmark the per-call value of every side in every round (null where a round
was unusable). --raw-dir keeps the complete output of every process.
tools/hosted_table.py turns committed files of this kind into the table of
docs/benchmarking.md.

Exit status: 0 success; 1 a benchmark had too few usable rounds, or fewer
rounds than --min-rounds fitted into --max-minutes (the file is written
anyway, and says so); 2 error.
"""
import argparse
import json
import math
import os
import platform
import re
import subprocess
import sys
import time

import benchlib

FORMAT = "shewchuk-revisited bench_rounds 1"
# A round counts for a benchmark only if at least this share of its chunks
# was kept in every side (the same rule as tools/compare_revs.py).
MIN_COMMON_CHUNKS = 0.25
# No interval, and no ratio, from fewer usable rounds than this.
MIN_VALID_ROUNDS = 6
CONFIDENCE = 0.95
# Recorded if the processor has them (x86: /proc/cpuinfo "flags"; arm64: "Features").
CPU_FEATURES = ["sse4_2", "avx", "avx2", "fma", "bmi1", "bmi2", "adx", "avx512f", "avx512vl",
                "hypervisor", "asimd", "sve", "sve2"]


def parse_arguments():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--side", nargs=3, action="append", required=True,
                        metavar=("LABEL", "BUILD", "IMPLEMENTATION"),
                        help="a side: its label, a CMake build directory or a bench_predicates "
                        "executable, and the implementation to measure (repeat; at least two)")
    parser.add_argument("--ratio", nargs=2, action="append", default=[],
                        metavar=("NUMERATOR", "DENOMINATOR"),
                        help="print the ratio of two sides (labels) per benchmark (repeatable)")
    parser.add_argument("--rounds", type=int, default=12, help="rounds (default 12)")
    parser.add_argument("--max-minutes", type=float,
                        help="start no round that would end later than this after the start")
    parser.add_argument("--min-rounds", type=int, default=MIN_VALID_ROUNDS,
                        help=f"fail if fewer rounds were completed (default {MIN_VALID_ROUNDS})")
    parser.add_argument("--pred", help="comma-separated predicates (default: all)")
    parser.add_argument("--workload", help="comma-separated workloads (default: all)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply every workload's calls")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--wall-clock", action="store_true",
                        help="do not use hardware counters (tests the fallback)")
    parser.add_argument("--note", action="append", default=[], metavar="KEY=VALUE",
                        help="recorded in the output, e.g. the CI run (repeatable)")
    parser.add_argument("--raw-dir", help="keep the JSON of every process in this directory")
    parser.add_argument("--allow-invalid", action="store_true",
                        help="exit with status 0 even if a benchmark has too few usable rounds")
    parser.add_argument("--out", required=True, help="write the JSON here")
    return parser.parse_args()


# ---------------------------------------------------------------------------
# The machine
# ---------------------------------------------------------------------------

def read_text(path):
    try:
        with open(path) as file:
            return file.read().strip()
    except OSError:
        return None


def cpu_times():
    """Clock ticks of all CPUs since boot, from /proc/stat, or None."""
    text = read_text("/proc/stat")
    if not text or not text.startswith("cpu "):
        return None
    fields = [int(field) for field in text.splitlines()[0].split()[1:]]
    names = ["user", "nice", "system", "idle", "iowait", "irq", "softirq", "steal"]
    return dict(zip(names, fields))


def describe_machine():
    """What can be learned about this machine without privileges. Linux says most."""
    machine = {"system": platform.system(), "kernel": platform.release(),
               "arch": platform.machine(), "cpus": os.cpu_count()}
    if hasattr(os, "sched_getaffinity"):
        machine["affinity"] = sorted(os.sched_getaffinity(0))
    cpuinfo = read_text("/proc/cpuinfo")
    if cpuinfo:
        first = {}
        for line in cpuinfo.split("\n\n")[0].splitlines():
            key, _, value = line.partition(":")
            first[key.strip()] = value.strip()
        for key in ("vendor_id", "model name", "cpu family", "model", "stepping", "microcode",
                    "CPU implementer", "CPU architecture", "CPU variant", "CPU part", "CPU revision"):
            if key in first:
                machine["cpu " + key.replace("cpu ", "").replace("CPU ", "")] = first[key]
        present = set((first.get("flags") or first.get("Features") or "").split())
        machine["cpu features"] = [name for name in CPU_FEATURES if name in present]
    try:
        lscpu = subprocess.run(["lscpu"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                               text=True, env={**os.environ, "LC_ALL": "C"}).stdout
    except OSError:
        lscpu = ""
    for line in lscpu.splitlines():
        key, _, value = line.partition(":")
        if key.strip() in ("Model name", "Hypervisor vendor", "Virtualization type",
                           "Thread(s) per core", "Core(s) per socket", "Socket(s)",
                           "L1d cache", "L2 cache", "L3 cache"):
            machine["lscpu " + key.strip()] = value.strip()
    for name, path in (
            ("os", "/etc/os-release"),
            ("system vendor", "/sys/class/dmi/id/sys_vendor"),
            ("system product", "/sys/class/dmi/id/product_name"),
            ("clocksource", "/sys/devices/system/clocksource/clocksource0/current_clocksource"),
            ("perf_event_paranoid", "/proc/sys/kernel/perf_event_paranoid")):
        text = read_text(path)
        if text is None:
            continue
        if name == "os":
            match = re.search(r'^PRETTY_NAME="?([^"\n]*)', text, re.MULTILINE)
            text = match.group(1) if match else None
        if text:
            machine[name] = text
    try:
        machine["perf event sources"] = sorted(os.listdir("/sys/bus/event_source/devices"))
    except OSError:
        pass
    if "affinity" in machine and len(machine["affinity"]) <= 4:
        siblings = {}
        for cpu in machine["affinity"]:
            text = read_text(f"/sys/devices/system/cpu/cpu{cpu}/topology/thread_siblings_list")
            if text:
                siblings[str(cpu)] = text
        if siblings:
            machine["thread siblings"] = siblings
    return machine


# ---------------------------------------------------------------------------
# Statistics
# ---------------------------------------------------------------------------

def median_interval(values, confidence=CONFIDENCE):
    """Distribution-free confidence interval of the median, or None.

    The k-th smallest and the k-th largest value, with the largest k for which
    a fair coin gives fewer than k heads in len(values) tosses with probability
    at most (1 - confidence) / 2. No assumption about the distribution, no
    random numbers. None for fewer than 6 values at 95%.
    """
    count = len(values)
    tail, cumulative, rank = (1.0 - confidence) / 2.0, 0.0, 0
    for heads in range(count):
        cumulative += math.comb(count, heads) / 2.0 ** count
        if cumulative > tail:
            break
        rank = heads + 1
    if rank == 0:
        return None
    ordered = sorted(values)
    return ordered[rank - 1], ordered[count - rank]


def ratio_statistics(numerator, denominator):
    """Median and interval of numerator / denominator over the rounds, or None.

    The arguments are per-round values (None for an unusable round). None is
    returned if fewer than MIN_VALID_ROUNDS rounds have both.
    """
    pairs = [(a, b) for a, b in zip(numerator, denominator) if a is not None and b is not None]
    if len(pairs) < MIN_VALID_ROUNDS:
        return None
    ratios = [a / b for a, b in pairs]
    low, high = median_interval(ratios)
    return {"ratio": benchlib.median(ratios), "low": low, "high": high, "rounds": len(pairs),
            "numerator": benchlib.median([a for a, _ in pairs]),
            "denominator": benchlib.median([b for _, b in pairs]),
            "ratio_cv_percent": benchlib.cv_percent(ratios)}


def per_call(data, metric, label):
    """{(predicate, workload): per-round values} of one side of a bench_rounds file."""
    return {(benchmark["predicate"], benchmark["workload"]): benchmark[metric][label]
            for benchmark in data["benchmarks"]}


# ---------------------------------------------------------------------------
# Measurement
# ---------------------------------------------------------------------------

def round_order(sides, index):
    """The sides in the order of round `index`: rotated, and every other cycle reversed."""
    count = len(sides)
    shift = index % count
    order = sides[shift:] + sides[:shift]
    return order[::-1] if (index // count) % 2 else order


def summarize_round(results, labels, keys):
    """Per benchmark: the per-call values of every side over their common kept chunks.

    `results` is {label: parsed JSON of one process}. Returns a list, in
    benchmark order, of ({key: {label: value or None}}, common chunks).
    """
    rows = []
    first = results[labels[0]]["benchmarks"]
    for position, benchmark in enumerate(first):
        entries = {label: results[label]["benchmarks"][position] for label in labels}
        for label, entry in entries.items():
            same = all(entry[field] == benchmark[field]
                       for field in ("predicate", "workload", "input_hash", "chunk_calls", "chunks"))
            if not same:
                raise benchlib.BenchError(
                    f"{benchmark['predicate']}/{benchmark['workload']}: {label} did not measure the "
                    f"same inputs as {labels[0]} (the harness or the generators differ between the builds)")
        common = [chunk for chunk in range(benchmark["chunks"])
                  if all(entry["chunk_kept"][chunk] for entry in entries.values())]
        usable = bool(common) and len(common) >= MIN_COMMON_CHUNKS * benchmark["chunks"]
        calls = len(common) * benchmark["chunk_calls"]
        values = {}
        for key, chunk_key in keys.items():
            values[key] = {}
            for label, entry in entries.items():
                total = sum(entry[chunk_key][chunk] for chunk in common) if usable else 0
                values[key][label] = total / calls if total > 0 else None
        rows.append((values, len(common)))
    return rows


def significant(value, digits=6):
    return None if value is None else float(f"{value:.{digits}g}")


def write_result(path, context, sides, benchmarks):
    """One benchmark per line: the file stays small and its diffs readable."""
    with open(path, "w") as file:
        file.write('{\n "format": ' + json.dumps(FORMAT) + ',\n "context": ')
        file.write(json.dumps(context, indent=1).replace("\n", "\n ") + ',\n "sides": [\n')
        file.write(",\n".join("  " + json.dumps(side) for side in sides) + '\n ],\n "benchmarks": [\n')
        file.write(",\n".join("  " + json.dumps(benchmark) for benchmark in benchmarks) + "\n ]\n}\n")


def main():
    options = parse_arguments()
    labels = [label for label, _, _ in options.side]
    if len(labels) < 2 or len(set(labels)) != len(labels):
        sys.exit("give at least two --side options with different labels")
    for pair in options.ratio:
        for label in pair:
            if label not in labels:
                sys.exit(f"--ratio {label}: no such side")
    if options.rounds < 2:
        sys.exit("--rounds must be at least 2")
    notes = {}
    for note in options.note:
        key, separator, value = note.partition("=")
        if not separator:
            sys.exit(f"--note {note}: expected KEY=VALUE")
        notes[key] = value

    try:
        sides = []
        for label, build, implementation in options.side:
            binary = build if os.path.isfile(build) else benchlib.find_binary(build)
            arguments = ["--impl", implementation, *benchlib.selection_arguments(options)]
            if options.wall_clock:
                arguments.append("--wall-clock")
            sides.append((label, binary, arguments))
        if options.raw_dir:
            os.makedirs(options.raw_dir, exist_ok=True)

        machine = describe_machine()
        load_before, times_before = benchlib.load_average(), cpu_times()
        started = time.monotonic()
        rounds, orders, slowest = [], [], 0.0
        for index in range(options.rounds):
            elapsed = time.monotonic() - started
            if options.max_minutes is not None and index > 0 and \
                    elapsed + slowest > 60.0 * options.max_minutes:
                print(f"stopping after {index} rounds: the next one would not end within "
                      f"{options.max_minutes:g} minutes", file=sys.stderr, flush=True)
                break
            order = round_order(sides, index)
            round_started = time.monotonic()
            results = {}
            for label, binary, arguments in order:
                keep = None
                if options.raw_dir:
                    name = re.sub(r"[^A-Za-z0-9._-]", "_", label)
                    keep = os.path.join(options.raw_dir, f"round-{index + 1:02d}-{name}.json")
                results[label] = benchlib.run_bench(binary, arguments, keep=keep)
            slowest = max(slowest, time.monotonic() - round_started)
            print(f"round {index + 1}/{options.rounds} ({' '.join(label for label, _, _ in order)}): "
                  f"{time.monotonic() - round_started:.0f} s", file=sys.stderr, flush=True)
            rounds.append(results)
            orders.append(" ".join(label for label, _, _ in order))
        elapsed = time.monotonic() - started
        load_after, times_after = benchlib.load_average(), cpu_times()

        contexts = {label: rounds[0][label]["context"] for label in labels}
        metrics = {benchlib.metric_of(context)[0] for results in rounds for context in
                   (result["context"] for result in results.values())}
        if len(metrics) != 1:
            raise benchlib.BenchError("the processes did not all measure the same metric "
                                      "(some had a cycle counter, some had not)")
        has_cycles = metrics == {"cycles"}
        keys = {"ns": "chunk_ns"}
        if has_cycles:
            keys["cycles"] = "chunk_cycles"
        summaries = [summarize_round(results, labels, keys) for results in rounds]
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2

    benchmarks, too_few = [], []
    for position, benchmark in enumerate(rounds[0][labels[0]]["benchmarks"]):
        entry = {"predicate": benchmark["predicate"], "workload": benchmark["workload"],
                 "calls": benchmark["calls"], "chunks": benchmark["chunks"],
                 "chunk_calls": benchmark["chunk_calls"], "input_hash": benchmark["input_hash"],
                 "chunks_common": [summary[position][1] for summary in summaries]}
        for key in keys:
            entry[key] = {label: [significant(summary[position][0][key][label]) for summary in summaries]
                          for label in labels}
        usable = sum(1 for summary in summaries
                     if all(value is not None for value in summary[position][0]["ns"].values()))
        entry["rounds_valid"] = usable
        if usable < MIN_VALID_ROUNDS:
            too_few.append(f"{benchmark['predicate']}/{benchmark['workload']}")
        benchmarks.append(entry)

    first = contexts[labels[0]]
    context = {
        "date": first["date"],
        # Absolute paths are shortened to their last component: a result file
        # says nothing about the directory layout of the machine it came from.
        "command": "tools/bench_rounds.py " + " ".join(
            os.path.basename(argument) if os.path.isabs(argument) else argument
            for argument in sys.argv[1:]),
        "metric": "cycles" if has_cycles else "wall-clock ns",
        "counters": first["counters"],
        "counters_fallback_reason": first["counters_fallback_reason"],
        "rounds": len(rounds),
        "rounds_requested": options.rounds,
        "round_orders": orders,
        "protocol": "every side once per round, each in a fresh process on identical inputs; "
                    "per-call values over the chunks kept in every side of the round",
        "scale": options.scale,
        "seed": options.seed,
        "elapsed_seconds": round(elapsed),
        "cpu": first["cpu"],
        "os": first["os"],
        "machine": machine,
        "notes": notes,
        "load_avg_1min": [load_before, load_after],
    }
    if times_before and times_after:
        delta = {name: times_after[name] - times_before[name] for name in times_before}
        total = sum(delta.values())
        if total > 0:
            # Of all CPUs of the machine together: 1 of 4 busy is 25%.
            context["machine_busy_percent"] = round(
                100.0 * (total - delta["idle"] - delta["iowait"]) / total, 2)
            context["machine_steal_percent"] = round(100.0 * delta["steal"] / total, 3)
    side_entries = []
    for label, _, implementation in options.side:
        build = contexts[label]
        overheads = [results[label]["context"]["read_overhead"]["ns"] for results in rounds]
        side_entries.append({
            "label": label, "implementation": implementation,
            **{key: build[key] for key in ("library_build_type", "c_compiler", "c_flags",
                                           "cxx_compiler", "cxx_flags", "strict_fp_flags",
                                           "git_revision", "git_dirty")},
            "read_overhead_ns": benchlib.median(overheads)})
    write_result(options.out, context, side_entries, benchmarks)

    # --- Report
    metric = "cycles" if has_cycles else "ns"
    print(f"Metric: {benchlib.metric_of(first)[1]} per call. {len(rounds)} rounds of "
          f"{len(labels)} fresh processes, {first['cxx_compiler']}, {first['cpu']}, {first['os']}.")
    with open(options.out) as file:
        data = json.load(file)
    for numerator, denominator in options.ratio:
        above, below = per_call(data, metric, numerator), per_call(data, metric, denominator)
        print(f"\n**{numerator} / {denominator}**\n")
        print(f"| predicate | workload | {numerator} | {denominator} | ratio | 95% CI | "
              "round-to-round CV | rounds |")
        print("|---|---|--:|--:|--:|:-:|--:|--:|")
        for key in above:
            statistics = ratio_statistics(above[key], below[key])
            if statistics is None:
                print(f"| {key[0]} | `{key[1]}` | - | - | - | - | - | too few |")
                continue
            print(f"| {key[0]} | `{key[1]}` | {benchlib.format_number(statistics['numerator'])} | "
                  f"{benchlib.format_number(statistics['denominator'])} | {statistics['ratio']:.3f} | "
                  f"[{statistics['low']:.3f}, {statistics['high']:.3f}] | "
                  f"{statistics['ratio_cv_percent']:.1f}% | {statistics['rounds']}/{len(rounds)} |")
    print(f"\nWrote {options.out}", file=sys.stderr)

    status = 0
    if len(rounds) < options.min_rounds:
        print(f"ERROR: only {len(rounds)} rounds were completed, fewer than --min-rounds "
              f"{options.min_rounds}.", file=sys.stderr)
        status = 1
    if too_few:
        print(f"{'WARNING' if options.allow_invalid else 'ERROR'}: fewer than {MIN_VALID_ROUNDS} "
              f"usable rounds for: {', '.join(too_few)}.", file=sys.stderr)
        if not options.allow_invalid:
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main())
