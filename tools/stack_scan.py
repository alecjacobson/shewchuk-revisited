#!/usr/bin/env python3
"""Stack and input placement scan: the same program with its stack and its inputs elsewhere.

    tools/stack_scan.py --build-dir BUILD [--stack-offset 0:64:16] [--input-offset LIST]
        [--environment LIST] [--path LIST] [--arguments LIST]
        [--impl library] [--pred insphere] [--workload LIST] [--rounds 3]
        [--cell total] [--scale F] [--seed N] [--work-dir DIR] [--json FILE]

What a call of a slow stage costs depends on where the stack of the call
lies (docs/benchmarking.md, "The harness's own placement"). The harness puts
the stack pointer of every timed call at a fixed offset from a multiple of
16384 bytes, and the first case of the inputs of a timed loop at another, so that
the path of the program, its arguments and its environment, which all stand
on the stack of the process, cannot move a row. This tool measures both
halves of that: what a row costs at other offsets, and that it costs the
same under paths, arguments and environments of other lengths. It runs one
bench_predicates in fresh processes and changes one thing at a time:

    --stack-offset LIST   the option --stack-offset of the program: where the
                          stack pointer of the timed calls stands (multiples
                          of 16 below 16384)
    --input-offset LIST   the option --input-offset: where the first case of a
                          chunk lies (multiples of 8 below 16384; of the first
                          chunk of a batch, for the Delaunay streams)
    --environment LIST    an environment variable N characters longer (the
                          variable is there, empty, in every other process of
                          the scan, the default row included)
    --path LIST           a copy of the program at a path N characters longer
                          (in the work directory; the copies are deleted)
    --arguments LIST      arguments N characters longer: the seed is written
                          with N more leading zeros, which is the same seed

A LIST is numbers and ranges START:STOP:STEP (STOP excluded), separated by
commas. Every other thing stays what it is by default: the offsets the
program has by itself, the environment of this process with the scan's
variable empty, the program where it is. The first row of the table is that
default. A program of a revision
before the options existed takes --environment, --path and --arguments, and
that is how its rows are shown to move.

The numbers are the harness's: CPU cycles per call over the chunks it kept,
median over the rounds; --cell chunk-median counts a process with the
median of its kept chunks (see tools/placement_scan.py, which marks cells
the same way: `?` if the rounds differ by more than 3%, `!` if a round was
invalid). Under the table, per row of the benchmark: the range over the
stack offsets and over the input offsets, which is what the row depends on,
and the range over environments, paths and arguments, which is what must
not move it.

Exit status: 0 the scan ran; 2 error.
"""
import argparse
import json
import os
import shutil
import sys
import tempfile

import benchlib
import placement_scan

# The axes of a scan, in the order of the table: (option, what a row is called).
AXES = [("stack_offset", "stack offset"), ("input_offset", "input offset"),
        ("environment", "environment +"), ("path", "path +"), ("arguments", "arguments +")]
# The axes that are the program's own options, and those that only move the
# stack of the process.
PLACEMENT_AXES = ("stack_offset", "input_offset")
ENVIRONMENT_VARIABLE = "SHEWCHUK_BENCH_STACK_SCAN"


def parse_arguments(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", help="CMake build directory with bench_predicates")
    parser.add_argument("--binary", help="a bench_predicates (instead of --build-dir)")
    for name, _ in AXES:
        parser.add_argument("--" + name.replace("_", "-"), default="")
    parser.add_argument("--impl", default="library")
    parser.add_argument("--use", default="sum", choices=benchlib.USES)
    parser.add_argument("--pred", default="insphere")
    parser.add_argument("--workload",
                        default="near_degenerate,degenerate_lattice,degenerate_53bit,stage_B,"
                                "stage_Bx,stage_C,mix_surface",
                        help="comma-separated workloads, or `all`")
    parser.add_argument("--scale", type=float, default=1.0)
    parser.add_argument("--seed", type=int, default=0)
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--cell", default="total", choices=["total", "chunk-median"])
    parser.add_argument("--work-dir", help="where the copies for --path are made (default: a "
                                           "temporary directory next to the program)")
    parser.add_argument("--json", help="write every measurement here")
    return parser.parse_args(argv)


def configurations(options):
    """[(axis, value)] of the scan: the default first (None, None), then every value of every
    axis that was asked for."""
    found = [(None, None)]
    for name, _ in AXES:
        text = getattr(options, name)
        if text:
            found += [(name, value) for value in placement_scan.parse_pads(text)]
    return found


def process_of(binary, copies, options, axis, value):
    """(program, arguments, environment) of one process of the scan."""
    arguments = ["--impl", options.impl, "--scale", repr(options.scale),
                 "--pred", options.pred]
    if options.workload != "all":
        arguments += ["--workload", options.workload]
    if options.use != "sum":
        arguments += ["--use", options.use]
    seed = str(options.seed)
    # The variable is there, empty, in every process of a scan, the default
    # included: `environment +N` is then N characters more than the default
    # row has, not N and the name of the variable and its `=`.
    environment = dict(os.environ)
    environment[ENVIRONMENT_VARIABLE] = ""
    program = binary
    if axis in PLACEMENT_AXES:
        arguments += ["--" + axis.replace("_", "-"), str(value)]
    elif axis == "environment":
        environment[ENVIRONMENT_VARIABLE] = "x" * value
    elif axis == "path":
        program = copies[value]
    elif axis == "arguments":
        seed = "0" * value + seed
    return program, arguments + ["--seed", seed], environment


def label_of(axis, value):
    if axis is None:
        return "as it is"
    return dict(AXES)[axis] + (" " if axis in PLACEMENT_AXES else "") + str(value)


def main(argv=None):
    options = parse_arguments(argv)
    work = None
    try:
        if bool(options.build_dir) == bool(options.binary):
            raise benchlib.BenchError("give exactly one of --build-dir and --binary")
        binary = os.path.abspath(options.binary or benchlib.find_binary(options.build_dir))
        if options.rounds < 1:
            raise benchlib.BenchError("--rounds must be at least 1")
        scan = configurations(options)
        if len(scan) == 1:
            raise benchlib.BenchError(
                "nothing to scan: give --stack-offset, --input-offset, --environment, --path or "
                "--arguments")
        # --path: copies whose names are N characters longer, all in one directory.
        copies = {}
        lengths = [value for axis, value in scan if axis == "path"]
        if lengths:
            work = options.work_dir or tempfile.mkdtemp(prefix="stack-scan-",
                                                        dir=os.path.dirname(binary))
            os.makedirs(work, exist_ok=True)
            for value in [0] + lengths:
                copies[value] = os.path.join(work, "bench_predicates" + "x" * value)
                shutil.copy2(binary, copies[value])
            binary = copies[0]  # the default stands where the copies stand

        samples = {configuration: {} for configuration in scan}
        columns, context = [], None
        load_before = benchlib.load_average()
        for index in range(options.rounds):
            # There and back again, as in a placement scan.
            order = scan if index % 2 == 0 else scan[::-1]
            print(f"round {index + 1}/{options.rounds}", file=sys.stderr, flush=True)
            for axis, value in order:
                program, arguments, environment = process_of(binary, copies, options, axis, value)
                result = benchlib.run_bench(program, arguments, environment=environment)
                context = context or result["context"]
                metric = benchlib.metric_of(result["context"])[0]
                for benchmark in result["benchmarks"]:
                    name = benchmark["predicate"] + "/" + benchmark["workload"]
                    if name not in columns:
                        columns.append(name)
                    samples[(axis, value)].setdefault(name, []).append(
                        placement_scan.sample_of(benchmark, metric))
        load_after = benchlib.load_average()
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    finally:
        if work and not options.work_dir:
            shutil.rmtree(work, ignore_errors=True)
        elif work:
            for path in copies.values():
                if os.path.isfile(path):
                    os.unlink(path)

    if options.json:
        with open(options.json, "w") as file:
            json.dump({"implementation": options.impl, "use": options.use, "cell": options.cell,
                       "rounds": options.rounds, "context": context,
                       "load_avg_1min": [load_before, load_after],
                       "scan": [{"axis": axis, "value": value, "samples": samples[(axis, value)]}
                                for axis, value in scan]}, file, indent=1)
            file.write("\n")

    # --- The table
    metric, metric_label = benchlib.metric_of(context)
    placement = context.get("placement")
    use = "" if options.use == "sum" else f", timed loop `--use {options.use}`"
    print(f"Compiler: {context['c_compiler']}; implementation `{options.impl}`{use}  ")
    if placement:
        print(f"The program by itself: the stack pointer of the timed calls "
              f"{placement['stack_offset']} bytes above a multiple of {placement['period']}, the "
              f"first case of a chunk {placement['input_offset']} bytes behind one  ")
    else:
        print("The program does not say where it puts its stack and its inputs: a harness of a "
              "revision before it did  ")
    of_a_process = ("" if options.cell == "total" else
                    "; of each process the median of its kept chunks, not their total")
    print(f"Metric: {metric_label} per call, median of {options.rounds} fresh processes per "
          f"row{of_a_process}  ")
    load = "" if load_before is None else f", load average {load_before:.1f} to {load_after:.1f}"
    print(f"Machine: {context['cpu']} ({context['hardware_model']}), {context['os']}{load}")
    print()
    print("| | " + " | ".join(f"`{name}`" for name in columns) + " |")
    print("|---|" + "--:|" * len(columns))
    cell_key = "value" if options.cell == "total" else "chunk_median"
    medians = {}  # (axis, value, column) -> median
    for axis, value in scan:
        row = [label_of(axis, value)]
        for name in columns:
            median, _, mark = placement_scan.summarize(samples[(axis, value)].get(name, []),
                                                       cell_key)
            if median is None:
                row.append("invalid")
            else:
                row.append(benchlib.format_number(median) + mark)
                medians[(axis, value, name)] = median
        print("| " + " | ".join(row) + " |")
    print()
    groups = [("the stack offsets", ("stack_offset",)), ("the input offsets", ("input_offset",)),
              ("environments, paths and arguments of other lengths",
               ("environment", "path", "arguments"))]
    for name in columns:
        parts = []
        for what, axes in groups:
            values = [median for (axis, _, column), median in medians.items()
                      if column == name and (axis in axes or axis is None)]
            if len(values) > 1 and any(axis in axes for axis, _ in scan):
                parts.append(f"{benchlib.format_number(min(values))} to "
                             f"{benchlib.format_number(max(values))} over {what} "
                             f"({max(values) / min(values):.4f})")
        print(f"`{name}`: " + "; ".join(parts) + "  ")
    if metric != "cycles":
        print("\nThis scan used wall-clock time. It is not evidence of anything.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
