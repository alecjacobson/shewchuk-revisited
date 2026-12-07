"""Helpers shared by bench_suite.py, compare_revs.py and the tools that write
the generated tables and charts (standard library only)."""
import json
import os
import subprocess
import sys
import tempfile

# Exit statuses of bench_predicates (see bench/bench_predicates.cpp).
EXIT_OK = 0
EXIT_INVALID = 3  # measured, but some results are flagged invalid


# What the timed loop of bench_predicates can do with a result (--use).
USES = ("sum", "branch")


class BenchError(Exception):
    """A benchmark process failed or produced unusable output."""


# What a harness says it did with the memory that its timed loops read and
# write, when it took it (SHEWCHUK_BENCH_BUFFERS of bench/placement.h):
# written whole, and on macOS wired, so that the system does not age its
# pages while they are timed (issue 141; docs/benchmarking.md, "The pages of
# the inputs"). bench_predicates says it under "placement" in the context of
# a result ("buffers"), float_filter_bench in the context itself.
BUFFERS_WIRED = "written and wired when taken"
BUFFERS_WRITTEN = "written when taken"


def buffers_of(context):
    """What the context of a result says of the buffers of its harness; None if it says
    nothing (a harness of a revision before it wrote and wired them)."""
    placement = context.get("placement")
    if isinstance(placement, dict) and "buffers" in placement:
        return placement["buffers"]
    return context.get("buffers")


def expected_buffers(context):
    """What a harness that writes and wires its buffers says of them on the system of a
    result ("os" in its context): it wires on macOS."""
    return BUFFERS_WIRED if str(context.get("os", "")).startswith("macOS") else BUFFERS_WRITTEN


def find_binary(build_dir):
    """Return the bench_predicates executable inside a CMake build directory."""
    for relative in ("bench", os.path.join("bench", "Release"), os.path.join("bench", "RelWithDebInfo")):
        for name in ("bench_predicates", "bench_predicates.exe"):
            path = os.path.join(build_dir, relative, name)
            if os.path.isfile(path):
                return path
    raise BenchError(f"no bench_predicates executable under {build_dir} (was it built?)")


def run_bench(binary, arguments, keep=None, environment=None):
    """Run one fresh bench_predicates process and return its parsed JSON.

    Results flagged invalid by the harness (too few chunks on performance
    cores) are kept in the returned data with "valid": false; callers decide.
    Any other failure (checksum mismatch, unknown name, crash) raises.
    With `keep`, the process writes its JSON to that path and the file stays.
    With `environment`, the process gets that environment in place of this
    process's.
    """
    if keep:
        path = keep
    else:
        handle, path = tempfile.mkstemp(prefix="bench-", suffix=".json")
        os.close(handle)
    try:
        process = subprocess.run(
            [binary, *arguments, "--out", path],
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, env=environment)
        if process.returncode not in (EXIT_OK, EXIT_INVALID):
            raise BenchError(
                f"{binary} {' '.join(arguments)} exited with status {process.returncode}:\n"
                f"{process.stderr.strip()}")
        with open(path) as file:
            return json.load(file)
    finally:
        if not keep:
            os.unlink(path)


def selection_arguments(options):
    """bench_predicates arguments for the options shared by both tools."""
    arguments = ["--scale", repr(options.scale), "--seed", str(options.seed)]
    if getattr(options, "suite", None) not in (None, "standard"):
        arguments += ["--suite", options.suite]
    if getattr(options, "end_to_end", False):
        arguments += ["--end-to-end"]
    if options.pred:
        arguments += ["--pred", options.pred]
    if options.workload:
        arguments += ["--workload", options.workload]
    if getattr(options, "latency", False):
        arguments += ["--latency"]
    if getattr(options, "use", "sum") != "sum":
        arguments += ["--use", options.use]
    return arguments


def metric_of(context):
    """("cycles" | "ns", label): what a run measured as its primary metric."""
    if context["primary_metric"] == "cycles":
        return "cycles", "CPU cycles"
    return "ns", "WALL-CLOCK ns (no cycle counter: " + context["counters_fallback_reason"] + ")"


def add_suite_arguments(parser):
    """The options that select what bench_predicates measures besides its default suite."""
    parser.add_argument("--suite", default="standard", choices=["standard", "delaunay"],
                        help="standard (default): the synthetic workloads; delaunay: replayed "
                             "calls of Delaunay triangulations, next to `uniform`")
    parser.add_argument("--end-to-end", action="store_true",
                        help="with --suite delaunay: whole triangulations, per inserted point "
                             "(--impl recorded: the triangulator alone)")
    parser.add_argument("--use", default="sum", choices=USES,
                        help="what the timed loop does with a result. sum (default): it adds up "
                             "the signs; branch: it branches on the sign and appends the call to "
                             "one of two lists. With the implementation library_sign the loop "
                             "calls the sign-returning functions")


def only_known_arguments(arguments, usage, flags=(), with_value=()):
    """Stop unless every argument is an option the tool has.

    For the tools that rewrite committed files when they are called without
    an option (the generators of the tables and charts): a misspelled option,
    or one the tool does not have, must not be taken for none. `flags` are
    the options without a value, `with_value` those followed by one. -h and
    --help print `usage` (the tool's docstring) and stop with status 0;
    anything else that is not known prints the reason and stops with status
    2. Nothing has been read or written by then.
    """
    if "-h" in arguments or "--help" in arguments:
        # A usage may name marks that the encoding of a terminal does not have.
        encoding = sys.stdout.encoding or "utf-8"
        sys.stdout.write((usage.strip() + "\n").encode(encoding, "replace").decode(encoding))
        sys.exit(0)
    position = 0
    while position < len(arguments):
        argument = arguments[position]
        if argument in flags:
            position += 1
        elif argument in with_value and position + 1 < len(arguments):
            position += 2
        else:
            reason = ("needs a value" if argument in with_value
                      else "is not an option of this tool")
            sys.stderr.write(f"{os.path.basename(sys.argv[0])}: {argument} {reason}; "
                             "nothing was written (--help prints the usage)\n")
            sys.exit(2)


def median(values):
    ordered = sorted(values)
    middle = len(ordered) // 2
    if len(ordered) % 2:
        return ordered[middle]
    return 0.5 * (ordered[middle - 1] + ordered[middle])


def cv_percent(values):
    """Sample coefficient of variation in percent (0 for fewer than 2 values)."""
    if len(values) < 2:
        return 0.0
    mean = sum(values) / len(values)
    if mean == 0:
        return 0.0
    variance = sum((value - mean) ** 2 for value in values) / (len(values) - 1)
    return 100.0 * variance ** 0.5 / mean


def load_average():
    """1-minute load average, or None where the platform has none."""
    try:
        return os.getloadavg()[0]
    except (AttributeError, OSError):
        return None


def format_number(value):
    """Three or four significant digits, readable in a table."""
    if value >= 1000:
        return f"{value:,.0f}"
    if value >= 100:
        return f"{value:.1f}"
    return f"{value:.2f}"
