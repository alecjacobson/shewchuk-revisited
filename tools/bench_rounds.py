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
and round, the time per call of every side over the chunks that the harness
kept in all of them, and --ratio prints the median over rounds of a ratio
with its 95% confidence interval.

DISTURBED CHUNKS. On Linux the harness can discard a chunk only when the
process was moved to another CPU, which cannot happen to a process pinned to
one: there it keeps every chunk, whatever else the machine did meanwhile. The
rounds give a second test, because chunk number i holds the same inputs in
every round. A chunk is called disturbed if it took more than 1.10 times what
that chunk takes in the median round, both relative to the median chunk of
their pass (so neither a process that is slower as a whole nor a chunk whose
inputs cost more counts). Passes whose median chunk lasts less than 10
microseconds are not judged: there the clock decides. The published per-call
values still cover every chunk the harness kept. Next to them the file holds
the values over the chunks that are disturbed in no side ("undisturbed") and
the number of disturbed chunks, so that a reader can see how much of a
result rests on them. A disturbance of a given length is more than a tenth of
a short chunk sooner than of a long one, so leaving disturbed chunks out
removes more from the faster side: the "undisturbed" ratio is a check, not a
better estimate.

--out receives one JSON file: the machine, every side's build, and per
benchmark the per-call value of every side in every round (null where a round
was unusable). --raw-dir keeps the complete output of every process.
tools/hosted_table.py turns committed files of this kind into the tables of
docs/benchmarking.md.

    tools/bench_rounds.py --from-raw raw --like paired.json --out new.json

summarizes again from the kept output of every process (the artifact of a
run of .github/workflows/bench.yml): machine and builds are taken from the
file the run wrote, the numbers are computed from raw/, and nothing is
written unless every number of that file is reproduced exactly. This is how a
file of an earlier format gets the fields of the current one.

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

FORMAT = "shewchuk-revisited bench_rounds 2"
# Files of this format can be brought to the current one with --from-raw.
EARLIER_FORMATS = ["shewchuk-revisited bench_rounds 1"]
# A round counts for a benchmark only if at least this share of its chunks
# was kept in every side (the same rule as tools/compare_revs.py).
MIN_COMMON_CHUNKS = 0.25
# No interval, and no ratio, from fewer usable rounds than this.
MIN_VALID_ROUNDS = 6
CONFIDENCE = 0.95
# A chunk is disturbed if it cost more than 1 + this, times what the same
# chunk costs in the median round, relative to the median chunk of the pass.
# Why a tenth: on the hosted jobs measured when the rule was written, a
# quiet chunk varies far less (arm64, counted in cycles: 0.01% of the chunks
# exceed it), and the choice matters little. Of the x86-64 chunks 4.0% are
# disturbed at 0.05, 1.7% at 0.10 and 0.65% at 0.20, and the median change
# of a ratio without them is 0.6%, 0.3% and 0.1%. It is a diagnostic, not
# an estimator: no published number leaves a disturbed chunk out.
DISTURBED_EXCESS = 0.10
# Passes whose median chunk is shorter than this are not judged.
MIN_JUDGED_CHUNK_NS = 10_000
# Recorded if the processor has them (x86: /proc/cpuinfo "flags"; arm64: "Features").
CPU_FEATURES = ["sse4_2", "avx", "avx2", "fma", "bmi1", "bmi2", "adx", "avx512f", "avx512vl",
                "hypervisor", "asimd", "sve", "sve2"]


def parse_arguments():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--side", nargs=3, action="append", default=[],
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
    parser.add_argument("--suite", default="standard", choices=["standard", "delaunay"],
                        help="standard (default): the synthetic workloads; delaunay: the "
                        "replayed calls of Delaunay triangulations, next to `uniform` (a round of "
                        "the whole suite takes several times as long: name workloads)")
    parser.add_argument("--pred", help="comma-separated predicates (default: all)")
    parser.add_argument("--workload", help="comma-separated workloads (default: all)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply every workload's calls")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--wall-clock", action="store_true",
                        help="do not use hardware counters (tests the fallback)")
    parser.add_argument("--note", action="append", default=[], metavar="KEY=VALUE",
                        help="recorded in the output, e.g. the CI run (repeatable)")
    parser.add_argument("--raw-dir", help="keep the JSON of every process in this directory")
    parser.add_argument("--from-raw", metavar="DIR",
                        help="measure nothing: summarize the processes kept in DIR by --raw-dir "
                        "(needs --like)")
    parser.add_argument("--like", metavar="FILE",
                        help="with --from-raw: the file the run wrote; its machine and builds are "
                        "kept, and every number in it must be reproduced")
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

def interval_rank(count, confidence=CONFIDENCE):
    """The k of median_interval() for `count` values: 0 if there are too few."""
    tail, cumulative, rank = (1.0 - confidence) / 2.0, 0.0, 0
    for heads in range(count):
        cumulative += math.comb(count, heads) / 2.0 ** count
        if cumulative > tail:
            break
        rank = heads + 1
    return rank


def median_interval(values, confidence=CONFIDENCE):
    """Distribution-free confidence interval of the median, or None.

    The k-th smallest and the k-th largest value, with the largest k for which
    a fair coin gives fewer than k heads in len(values) tosses with probability
    at most (1 - confidence) / 2. No assumption about the distribution, no
    random numbers. None for fewer than 6 values at 95%.
    """
    count = len(values)
    rank = interval_rank(count, confidence)
    if rank == 0:
        return None
    ordered = sorted(values)
    return ordered[rank - 1], ordered[count - rank]


def interval_coverage(count, confidence=CONFIDENCE):
    """How often median_interval() of `count` independent values contains the median.

    At least `confidence`, and more wherever no pair of order statistics hits
    it exactly: 95.9% for 20 values. None if there are too few values.
    """
    rank = interval_rank(count, confidence)
    if rank == 0:
        return None
    return 1.0 - 2.0 * sum(math.comb(count, heads) for heads in range(rank)) / 2.0 ** count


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


def per_call(data, metric, label, undisturbed=False):
    """{(predicate, workload): per-round values} of one side of a bench_rounds file.

    Over every chunk the harness kept, or over the undisturbed chunks only.
    """
    return {(benchmark["predicate"], benchmark["workload"]):
            (benchmark["undisturbed"] if undisturbed else benchmark)[metric][label]
            for benchmark in data["benchmarks"]}


def chunk_counts(data, metric):
    """Counts of a bench_rounds file, over all its processes.

    (chunks, chunks the harness discarded, disturbed chunks, passes, passes
    that were not judged).
    """
    chunks = discarded = disturbed = passes = not_judged = 0
    for benchmark in data["benchmarks"]:
        passes += len(benchmark["chunks_common"]) * len(data["sides"])
        chunks += benchmark["chunks"] * len(benchmark["chunks_common"]) * len(data["sides"])
        discarded += sum(benchmark["chunks_discarded"].values())
        disturbed += sum(benchmark["chunks_disturbed"][metric].values())
        not_judged += sum(benchmark["passes_not_judged"][metric].values())
    return chunks, discarded, disturbed, passes, not_judged


def pass_median(costs, durations, kept):
    """The median cost of the kept chunks of one pass, or None if the pass is not judged.

    Not judged: no chunk kept, a median chunk that costs nothing, or one that
    lasted less than MIN_JUDGED_CHUNK_NS.
    """
    middle = benchlib.median([cost for cost, keep in zip(costs, kept) if keep] or [0])
    duration = benchlib.median([time for time, keep in zip(durations, kept) if keep] or [0])
    return middle if middle > 0 and duration >= MIN_JUDGED_CHUNK_NS else None


def disturbed_chunks(values, durations, kept):
    """Which chunks of one side on one benchmark were disturbed: [round][chunk] booleans.

    `values[round][chunk]` is what a chunk cost (nanoseconds or cycles),
    `durations` the same in nanoseconds and `kept` what the harness kept.
    Chunk i holds the same inputs in every round. Its cost relative to the
    median chunk of its pass is compared with the median of that over the
    rounds: more than 1 + DISTURBED_EXCESS times it is disturbed. Chunks the
    harness discarded take no part, and neither do passes that are not
    judged (pass_median).
    """
    relative = []
    for costs, times, keep in zip(values, durations, kept):
        middle = pass_median(costs, times, keep)
        relative.append([cost / middle if middle and k else None for cost, k in zip(costs, keep)])
    flags = [[False] * len(costs) for costs in values]
    for chunk in range(len(values[0]) if values else 0):
        seen = [row[chunk] for row in relative if row[chunk] is not None]
        if not seen:
            continue
        limit = (1.0 + DISTURBED_EXCESS) * benchlib.median(seen)
        for flag, row in zip(flags, relative):
            flag[chunk] = row[chunk] is not None and row[chunk] > limit
    return flags


# ---------------------------------------------------------------------------
# Measurement
# ---------------------------------------------------------------------------

def round_order(sides, index):
    """The sides in the order of round `index`: rotated, and every other cycle reversed."""
    count = len(sides)
    shift = index % count
    order = sides[shift:] + sides[:shift]
    return order[::-1] if (index // count) % 2 else order


def significant(value, digits=6):
    return None if value is None else float(f"{value:.{digits}g}")


def summarize(rounds, labels, metrics):
    """The benchmark entries of the result file, from the parsed output of every process.

    `rounds` is [{label: parsed JSON of one process}], `metrics` maps "ns"
    (and "cycles") to the per-chunk field of the harness. Per benchmark and
    round, every side's per-call value over the chunks the harness kept in
    all sides; the same over the chunks that are also disturbed in no side;
    and how many chunks of each side were disturbed.
    """
    benchmarks = []
    first = rounds[0][labels[0]]["benchmarks"]
    for position, benchmark in enumerate(first):
        name = f"{benchmark['predicate']}/{benchmark['workload']}"
        entries = []
        for results in rounds:
            entries.append({label: results[label]["benchmarks"][position] for label in labels})
            for label, entry in entries[-1].items():
                same = all(entry[field] == benchmark[field]
                           for field in ("predicate", "workload", "input_hash", "chunk_calls", "chunks"))
                if not same:
                    raise benchlib.BenchError(
                        f"{name}: {label} did not measure the same inputs as {labels[0]} in the first "
                        "round (the harness or the generators differ between the builds)")
        chunks, chunk_calls = benchmark["chunks"], benchmark["chunk_calls"]
        common = [[chunk for chunk in range(chunks)
                   if all(entry["chunk_kept"][chunk] for entry in round_entries.values())]
                  for round_entries in entries]
        result = {"predicate": benchmark["predicate"], "workload": benchmark["workload"],
                  "calls": benchmark["calls"], "chunks": chunks, "chunk_calls": chunk_calls,
                  "input_hash": benchmark["input_hash"],
                  "chunks_common": [len(chunk_list) for chunk_list in common]}
        undisturbed = {
            "chunks_discarded": {label: sum(round_entries[label]["chunk_kept"].count(False)
                                            for round_entries in entries) for label in labels},
            "undisturbed": {}, "chunks_undisturbed": {}, "chunks_disturbed": {},
            "passes_not_judged": {}}

        def values_over(chunk_lists, field):
            """Per label and round: the per-call value over the chunks of that round's list."""
            values = {label: [] for label in labels}
            for round_entries, chunk_list in zip(entries, chunk_lists):
                usable = bool(chunk_list) and len(chunk_list) >= MIN_COMMON_CHUNKS * chunks
                for label in labels:
                    total = sum(round_entries[label][field][chunk] for chunk in chunk_list) if usable else 0
                    values[label].append(
                        significant(total / (len(chunk_list) * chunk_calls)) if total > 0 else None)
            return values

        for metric, field in metrics.items():
            result[metric] = values_over(common, field)
            passes = {label: ([round_entries[label][field] for round_entries in entries],
                              [round_entries[label]["chunk_ns"] for round_entries in entries],
                              [round_entries[label]["chunk_kept"] for round_entries in entries])
                      for label in labels}
            flags = {label: disturbed_chunks(*passes[label]) for label in labels}
            clean = [[chunk for chunk in chunk_list
                      if not any(flags[label][index][chunk] for label in labels)]
                     for index, chunk_list in enumerate(common)]
            undisturbed["undisturbed"][metric] = values_over(clean, field)
            undisturbed["chunks_undisturbed"][metric] = [len(chunk_list) for chunk_list in clean]
            undisturbed["chunks_disturbed"][metric] = {
                label: sum(sum(row) for row in flags[label]) for label in labels}
            undisturbed["passes_not_judged"][metric] = {
                label: sum(1 for one_pass in zip(*passes[label]) if pass_median(*one_pass) is None)
                for label in labels}
        result["rounds_valid"] = sum(
            1 for index in range(len(rounds))
            if all(result["ns"][label][index] is not None for label in labels))
        result.update(undisturbed)
        benchmarks.append(result)
    return benchmarks


def write_result(path, context, sides, benchmarks):
    """One benchmark per line: the file stays small and its diffs readable."""
    with open(path, "w") as file:
        file.write('{\n "format": ' + json.dumps(FORMAT) + ',\n "context": ')
        file.write(json.dumps(context, indent=1).replace("\n", "\n ") + ',\n "sides": [\n')
        file.write(",\n".join("  " + json.dumps(side) for side in sides) + '\n ],\n "benchmarks": [\n')
        file.write(",\n".join("  " + json.dumps(benchmark) for benchmark in benchmarks) + "\n ]\n}\n")


def raw_name(label):
    """The label as part of a file name in --raw-dir."""
    return re.sub(r"[^A-Za-z0-9._-]", "_", label)


def metrics_of(rounds):
    """{"ns": field, and "cycles": field if every process counted cycles}."""
    measured = {benchlib.metric_of(result["context"])[0] for results in rounds
                for result in results.values()}
    if len(measured) != 1:
        raise benchlib.BenchError("the processes did not all measure the same metric "
                                  "(some had a cycle counter, some had not)")
    metrics = {"ns": "chunk_ns"}
    if measured == {"cycles"}:
        metrics["cycles"] = "chunk_cycles"
    return metrics


DISTURBED_RULE = (
    f"a chunk is disturbed if it cost more than {1.0 + DISTURBED_EXCESS:.2f} times what the same chunk "
    "(the same inputs) costs in the median round, both relative to the median chunk of their pass; "
    f"passes whose median chunk is shorter than {MIN_JUDGED_CHUNK_NS} ns are not judged. 'undisturbed' "
    "holds the per-call values over the chunks that are disturbed in no side, 'chunks_disturbed' the "
    "number of disturbed chunks of each side over all rounds, 'passes_not_judged' the number of its "
    "passes that were not judged, 'chunks_discarded' the number of chunks the harness itself discarded")


def measure(options, labels):
    """Run the rounds. Returns (context, sides, benchmarks)."""
    notes = {}
    for note in options.note:
        key, separator, value = note.partition("=")
        if not separator:
            sys.exit(f"--note {note}: expected KEY=VALUE")
        notes[key] = value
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
                keep = os.path.join(options.raw_dir, f"round-{index + 1:02d}-{raw_name(label)}.json")
            results[label] = benchlib.run_bench(binary, arguments, keep=keep)
        slowest = max(slowest, time.monotonic() - round_started)
        print(f"round {index + 1}/{options.rounds} ({' '.join(label for label, _, _ in order)}): "
              f"{time.monotonic() - round_started:.0f} s", file=sys.stderr, flush=True)
        rounds.append(results)
        orders.append(" ".join(label for label, _, _ in order))
    elapsed = time.monotonic() - started
    load_after, times_after = benchlib.load_average(), cpu_times()

    contexts = {label: rounds[0][label]["context"] for label in labels}
    metrics = metrics_of(rounds)
    benchmarks = summarize(rounds, labels, metrics)

    first = contexts[labels[0]]
    context = {
        "date": first["date"],
        # Absolute paths are shortened to their last component: a result file
        # says nothing about the directory layout of the machine it came from.
        "command": "tools/bench_rounds.py " + " ".join(
            os.path.basename(argument) if os.path.isabs(argument) else argument
            for argument in sys.argv[1:]),
        "metric": "cycles" if "cycles" in metrics else "wall-clock ns",
        "counters": first["counters"],
        "counters_fallback_reason": first["counters_fallback_reason"],
        "rounds": len(rounds),
        "rounds_requested": options.rounds,
        "round_orders": orders,
        "protocol": "every side once per round, each in a fresh process on identical inputs; "
                    "per-call values over the chunks kept in every side of the round",
        "disturbed_chunks": DISTURBED_RULE,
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
    return context, side_entries, benchmarks


def from_raw(options):
    """Summarize the kept output of a run again. Returns (context, sides, benchmarks)."""
    if not options.like:
        sys.exit("--from-raw needs --like FILE, the result file the run wrote")
    with open(options.like) as file:
        like = json.load(file)
    if like.get("format") not in [FORMAT, *EARLIER_FORMATS]:
        sys.exit(f"{options.like}: not a file of tools/bench_rounds.py")
    labels = [side["label"] for side in like["sides"]]
    rounds = []
    for index in range(like["context"]["rounds"]):
        results = {}
        for label in labels:
            path = os.path.join(options.from_raw, f"round-{index + 1:02d}-{raw_name(label)}.json")
            try:
                with open(path) as file:
                    results[label] = json.load(file)
            except (OSError, ValueError) as error:
                raise benchlib.BenchError(f"{path}: {error}")
        rounds.append(results)
    benchmarks = summarize(rounds, labels, metrics_of(rounds))
    # Every number the run wrote must come out of its raw output again.
    if len(benchmarks) != len(like["benchmarks"]):
        raise benchlib.BenchError(f"{options.like} has {len(like['benchmarks'])} benchmarks, "
                                  f"{options.from_raw} has {len(benchmarks)}")
    for old, new in zip(like["benchmarks"], benchmarks):
        for key, value in old.items():
            if new.get(key) != value:
                raise benchlib.BenchError(
                    f"{old['predicate']}/{old['workload']}: \"{key}\" of {options.like} is not what "
                    f"{options.from_raw} gives; these are not the processes of that run")
    context = dict(like["context"])
    context["disturbed_chunks"] = DISTURBED_RULE
    if like["format"] != FORMAT:
        context["from_raw"] = (
            f"summarized again from the kept output of every process; the run wrote this file in the "
            f"format \"{like['format']}\", and every number of that file was reproduced")
    return context, like["sides"], benchmarks


def report(options, data, rounds):
    """Print the --ratio tables, and how many chunks were disturbed."""
    context = data["context"]
    metric = "cycles" if context["metric"] == "cycles" else "ns"
    side = data["sides"][0]
    measured = "CPU cycles" if metric == "cycles" else \
        f"WALL-CLOCK ns (no cycle counter: {context['counters_fallback_reason']})"
    print(f"Metric: {measured} per call. {rounds} rounds of {len(data['sides'])} fresh processes, "
          f"{side['cxx_compiler']}, {context['cpu']}, {context['os']}.")
    chunks, discarded, disturbed, passes, not_judged = chunk_counts(data, metric)
    print(f"\nChunks: {chunks} in all processes. The harness discarded {discarded} of them. Compared "
          f"across the rounds, {disturbed} ({100.0 * disturbed / max(chunks, 1):.2f}%) were disturbed; "
          "the ratios below count them, and the last column leaves them out. Not judged, because "
          f"their chunks are too short or were all discarded: {not_judged} of {passes} passes.")
    for numerator, denominator in options.ratio:
        above, below = per_call(data, metric, numerator), per_call(data, metric, denominator)
        clean_above = per_call(data, metric, numerator, undisturbed=True)
        clean_below = per_call(data, metric, denominator, undisturbed=True)
        print(f"\n**{numerator} / {denominator}**\n")
        print(f"| predicate | workload | {numerator} | {denominator} | ratio | 95% CI | "
              "round-to-round CV | rounds | without disturbed chunks |")
        print("|---|---|--:|--:|--:|:-:|--:|--:|--:|")
        for key in above:
            statistics = ratio_statistics(above[key], below[key])
            if statistics is None:
                print(f"| {key[0]} | `{key[1]}` | - | - | - | - | - | too few | - |")
                continue
            clean = ratio_statistics(clean_above[key], clean_below[key])
            print(f"| {key[0]} | `{key[1]}` | {benchlib.format_number(statistics['numerator'])} | "
                  f"{benchlib.format_number(statistics['denominator'])} | {statistics['ratio']:.3f} | "
                  f"[{statistics['low']:.3f}, {statistics['high']:.3f}] | "
                  f"{statistics['ratio_cv_percent']:.1f}% | {statistics['rounds']}/{rounds} | "
                  + ("-" if clean is None else f"{clean['ratio']:.3f}") + " |")


def main():
    options = parse_arguments()
    if options.from_raw:
        if options.side:
            sys.exit("--from-raw measures nothing: give no --side")
    else:
        labels = [label for label, _, _ in options.side]
        if len(labels) < 2 or len(set(labels)) != len(labels):
            sys.exit("give at least two --side options with different labels")
        if options.rounds < 2:
            sys.exit("--rounds must be at least 2")
    try:
        if options.from_raw:
            context, sides, benchmarks = from_raw(options)
        else:
            context, sides, benchmarks = measure(options, labels)
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    labels = [side["label"] for side in sides]
    for pair in options.ratio:
        for label in pair:
            if label not in labels:
                sys.exit(f"--ratio {label}: no such side")
    write_result(options.out, context, sides, benchmarks)
    with open(options.out) as file:
        data = json.load(file)
    rounds = context["rounds"]
    report(options, data, rounds)
    print(f"\nWrote {options.out}", file=sys.stderr)

    too_few = [f"{benchmark['predicate']}/{benchmark['workload']}" for benchmark in benchmarks
               if benchmark["rounds_valid"] < MIN_VALID_ROUNDS]
    status = 0
    if not options.from_raw and rounds < options.min_rounds:
        print(f"ERROR: only {rounds} rounds were completed, fewer than --min-rounds "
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
