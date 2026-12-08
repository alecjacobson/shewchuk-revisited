#!/usr/bin/env python3
"""Unit tests of tools/delaunay_table.py, and of the options that take the Delaunay suite
through tools/bench_rounds.py (ctest: bench.delaunay_table_unit).

Nothing is measured: the census and the timed files are made up, in a
temporary directory, and the tool must make of them what it says. What is
held:

  - the tool knows the long-walk workloads of the harness: its list is the
    list of bench/delaunay_orders.cpp, and it has words for every insertion
    order of tests/insertion_orders.h;
  - files without long-walk streams (those of a harness before the rows) give
    the tables without them, and the tool says so: a note, and the block
    delaunay-long-walks. Likewise without a comparator's file;
  - files with them give the rows, the table of the walks with the short walk
    of the same point set in front, and the insertion order in the tables of
    the census;
  - a census with a stream that a timed file lacks, and the reverse, is
    refused with the file and the stream named, also for the files of whole
    triangulations (which used to end in a KeyError);
  - the comparators' table: the marks for wrong signs and for another
    question, the fastest checked entry of a row in bold, the registers of
    the summing loops as the files record them; files of some comparators
    only, or without the registers, are refused;
  - the mark of issue 141 stands in the cells of files whose harness says
    nothing of its buffers, and in no cell of files whose harness wrote and
    wired them;
  - --results and --page read another directory and write another page, and
    an out-of-date page fails --check;
  - tools/bench_rounds.py hands --suite and --workload on to the harness.

    tools/test_delaunay_table.py --census DELAUNAY_STREAMS BENCH_PREDICATES WORK_DIR

is another test (ctest: bench.delaunay_long_walks_census), on a built
harness: the long-walk workloads are rows of the Delaunay suite that a run
measures without being asked to; the census counts them, says the insertion
order of each and of no other stream, finds the library and the 1996 code
agreed on every call and the exact oracle with them on every eighth, and
finds the walk long: a long-walk
stream makes at least 2.5 times the orientation tests per point of the short
walk on the same point set.

Standard library only.
"""
import contextlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest

import bench_rounds
import benchlib
import delaunay_table

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
COMPILERS = ["appleclang-21", "gcc-16", "llvm-22"]
KINDS = ["reference", "library", "latency-reference", "latency-library",
         "end-to-end-reference", "end-to-end-library", "end-to-end-recorded"]
SHORT = {"workload": "delaunay2d_uniform", "dimension": 2, "point_set": "uniform", "points": 1000}
LONG = {"workload": "delaunay2d_uniform_random_order", "dimension": 2, "point_set": "uniform",
        "insertion_order": "random", "points": 400}
SPACE = {"workload": "delaunay3d_grid", "dimension": 3, "point_set": "grid", "points": 512}
# Cycles per call of the made-up files: the 1996 code, the library.
CYCLES = {"reference": 20.0, "library": 5.0, "end-to-end-recorded": 900.0}
PAGE = "".join(f"<!-- {name}:begin -->\nold\n<!-- {name}:end -->\n\n" for name in (
    "delaunay-oracle", "delaunay-chunks", "delaunay-decided", "delaunay-widths",
    "delaunay-replay", "delaunay-latency", "delaunay-end-to-end", "delaunay-long-walks",
    "delaunay-comparators"))


def census_stream(stream, a0=40):
    """One stream of a census: `a0` percent of its orientation tests decided by the sign
    test, one percent behind the first filter."""
    predicates = (["orient2d", "incircle"] if stream["dimension"] == 2
                  else ["orient3d", "insphere"])
    entry = dict(stream, predicates={})
    for index, predicate in enumerate(predicates):
        calls = stream["points"] * (9 if "insertion_order" not in stream or index else 300)
        first = calls * a0 // 100 if index == 0 else 0
        behind = calls // 100
        entry["predicates"][predicate] = {
            "calls": calls, "signs": {"negative": calls // 2, "zero": behind, "positive": 0},
            "reference_stages": {"A0": first, "A": calls - first - behind, "B": 0, "Bx": behind,
                                 "C": 0, "D": 0},
            "library_stages": {"I": behind},
            "width": {"all": {"54": calls}, "behind_first_filter": {"11": behind}},
            "sign_mismatches": 0, "oracle_checked": calls // 16, "oracle_mismatches": 0}
    return entry


def timed_file(kind, streams, cycles, runs=10, context=None, marks=None):
    """A file of tools/bench_suite.py as far as the tool reads it. `marks`: {(predicate,
    workload): "wrong" | "other"} for a comparator's rows."""
    workloads, benchmarks = [], []
    rows = [("orient2d", "uniform"), ("incircle", "uniform"), ("orient3d", "uniform"),
            ("insphere", "uniform")] if not kind.startswith("end-to-end") else []
    for stream in streams:
        if kind.startswith("end-to-end"):
            rows.append(("triangulation", stream["workload"]))
        else:
            rows += [(predicate, stream["workload"]) for predicate in stream["predicates"]]
    for predicate, workload in rows:
        stream = next((s for s in streams if s["workload"] == workload), None)
        calls = (stream["predicates"][predicate]["calls"]
                 if stream and predicate in stream["predicates"] else 1 << 21)
        workloads.append({"predicate": predicate, "workload": workload,
                          "points": stream["points"] if stream else 0, "calls": calls})
        mark = (marks or {}).get((predicate, workload))
        benchmarks.append({
            "name": f"{kind}/{predicate}/{workload}", "predicate": predicate, "workload": workload,
            "cycles": cycles * (10 if predicate.startswith("in") else 1), "chunks": 64,
            "chunks_never_kept": 0, "checksum_checked": mark != "other",
            "checksum_ok": mark != "wrong"})
    data = {"context": dict({"runs": runs}, **(context or {})), "workloads": workloads,
            "benchmarks": benchmarks}
    if kind.startswith("latency"):
        data["context"].update(mode="latency", latency_probe={
            "runs_verified": runs, "loops": {"orient2d": {"shuffled": 17.0}}})
    return data


def loops_read(sum_register, pointer):
    return {"loops_read": {"judged": True, "passed": True, "summing_loops": {
        f"throughput_{predicate}": {"sum": [sum_register], "arguments_from": [pointer]}
        for predicate in ("orient2d", "orient3d", "incircle", "insphere")}}}


# What the context of a file of the harness as it is says of its buffers; a file of the
# harness before issue 141 was fixed says nothing (WROTE_NOTHING).
WIRED = {"placement": {"buffers": benchlib.BUFFERS_WIRED}}
WROTE_NOTHING = {}


class Results:
    """A directory of made-up results: the census, the files of the 1996 code and of the
    library for the three compilers, and what a test adds or takes away."""

    def __init__(self, streams, timed_streams=None, context=None):
        context = WIRED if context is None else context
        self.directory = tempfile.mkdtemp(prefix="delaunay-table-")
        self.census = [census_stream(stream) for stream in streams]
        timed = [census_stream(stream) for stream in (timed_streams or streams)]
        self.write("delaunay-streams.json", {"context": {"oracle_every": 16},
                                             "streams": self.census})
        for compiler in COMPILERS:
            for kind in KINDS:
                cycles = CYCLES.get(kind, CYCLES.get(kind.split("-")[-1]))
                self.write(f"delaunay-{kind}-apple-m4-{compiler}.json",
                           timed_file(kind, timed, cycles * (2 if "end-to-end" in kind and
                                                              kind != "end-to-end-recorded"
                                                              else 1), context=context))

    def write(self, name, data):
        with open(os.path.join(self.directory, name), "w") as file:
            json.dump(data, file)

    def comparators(self, compilers=("appleclang-21", "gcc-16"), kinds=None, context=None,
                    marks=None):
        registers = {"appleclang-21": ("x22", "x20"), "gcc-16": ("x21", "x19")}
        for compiler in compilers:
            for index, (kind, _) in enumerate(delaunay_table.COMPARATORS):
                if kinds is not None and kind not in kinds:
                    continue
                self.write(f"delaunay-{kind}-apple-m4-{compiler}.json", timed_file(
                    kind, self.census, 4.0 + 2.0 * index, runs=10,
                    context=loops_read(*registers[compiler]) if context is None else context,
                    marks=(marks or {}).get(kind)))

    def tables(self):
        """(the tables, the notes), or the message the tool stops with."""
        delaunay_table.RESULTS = self.directory
        try:
            return delaunay_table.tables(), list(delaunay_table.NOTES)
        except SystemExit as stop:
            return str(stop.code), None


class TheLists(unittest.TestCase):
    def test_the_long_walk_workloads_are_those_of_the_harness(self):
        with open(os.path.join(ROOT, "bench", "delaunay_orders.cpp")) as file:
            source = file.read()
        names = re.findall(r'\{"(delaunay[23]d_[a-z_0-9]+)", [23], "', source)
        self.assertEqual(names, delaunay_table.LONG_WALKS)
        self.assertGreaterEqual(len(names), 2)

    def test_every_insertion_order_has_words(self):
        with open(os.path.join(ROOT, "tests", "insertion_orders.h")) as file:
            source = file.read()
        body = source[source.index("insertion_order_name(InsertionOrder order) {"):]
        names = re.findall(r'case InsertionOrder::\w+: return "([a-z_]+)";', body)
        self.assertEqual(names[0], "biased")
        self.assertEqual(sorted(names[1:]),
                         sorted(order for order in delaunay_table.ORDERS if order))
        # And every long-walk workload is named after its order.
        for workload in delaunay_table.LONG_WALKS:
            self.assertTrue(any(workload.endswith(suffix) for suffix in
                                ("_random_order", "_sorted_by_x")), workload)


class FilesWithoutLongWalks(unittest.TestCase):
    """What a harness before the rows wrote: the tables without them, and a tool that says
    so."""

    def test_the_tables_and_what_the_tool_says(self):
        tables, notes = Results([SHORT, SPACE]).tables()
        self.assertIn("| `orient2d` | `delaunay2d_uniform` | 20.0 → 5.0 (**4.0x**) |",
                      tables["delaunay-replay"])
        self.assertNotIn("random_order", tables["delaunay-replay"])
        block = tables["delaunay-long-walks"]
        self.assertIn("have no long-walk stream", block)
        for workload in delaunay_table.LONG_WALKS:
            self.assertIn(f"`{workload}`", block)
        self.assertIn("No comparator has been measured", tables["delaunay-comparators"])
        self.assertEqual(len(notes), 2)
        self.assertIn("no long-walk stream (delaunay2d_uniform_random_order", notes[0])
        self.assertIn("no file of a comparator", notes[1])
        # The point set of a stream without an order is its family, as before.
        self.assertIn("| `orient2d` | `uniform` | 9.0 |", tables["delaunay-decided"])
        self.assertIn("| `insphere` | `grid` | 54 |", tables["delaunay-widths"])


class FilesWithLongWalks(unittest.TestCase):
    def test_the_rows_and_the_table_of_the_walks(self):
        tables, notes = Results([SHORT, SPACE, LONG]).tables()
        self.assertIn("| `orient2d` | `delaunay2d_uniform_random_order` | 20.0 → 5.0 "
                      "(**4.0x**) |", tables["delaunay-replay"])
        self.assertIn("| `orient2d` | `uniform`, inserted in random order | 300.0 |",
                      tables["delaunay-decided"])
        self.assertIn("| `incircle` | `uniform`, inserted in random order | 54 |",
                      tables["delaunay-widths"])
        self.assertIn("| `delaunay2d_uniform_random_order` | 309.0 |",
                      tables["delaunay-end-to-end"])
        walks = tables["delaunay-long-walks"].splitlines()
        rows = [line for line in walks if line.startswith("| `delaunay")]
        # The short walk of the same point set first; no stream of space, which has none.
        self.assertEqual(len(rows), 2)
        self.assertTrue(rows[0].startswith(
            "| `delaunay2d_uniform` (`orient2d`) | 1,000 | biased randomized (rounds along a "
            "space-filling curve) | 9.0 | 40.0% | 1.0% | 20.0 → 5.0 (**4.0x**) |"), rows[0])
        self.assertTrue(rows[1].startswith(
            "| `delaunay2d_uniform_random_order` (`orient2d`) | 400 | random | 300.0 | 40.0% | "
            "1.0% | 20.0 → 5.0 (**4.0x**) |"), rows[1])
        self.assertEqual([note for note in notes if "long-walk" in note], [])

    def test_an_order_without_words_is_refused(self):
        message, _ = Results([SHORT, dict(LONG, insertion_order="hilbert")]).tables()
        self.assertIn("an insertion order that this tool has no words for", message)
        self.assertIn("delaunay2d_uniform_random_order", message)


class MixedFiles(unittest.TestCase):
    """The census and a timed file are of different harnesses."""

    def test_a_timed_file_without_a_stream_of_the_census(self):
        message, _ = Results([SHORT, LONG], timed_streams=[SHORT]).tables()
        self.assertIn("delaunay-reference-apple-m4-appleclang-21.json has no "
                      "delaunay2d_uniform_random_order, which delaunay-streams.json has "
                      "(long-walk streams)", message)
        self.assertIn("nothing was written", message)

    def test_a_timed_file_with_a_stream_the_census_lacks(self):
        message, _ = Results([SHORT], timed_streams=[SHORT, LONG]).tables()
        self.assertIn("delaunay-reference-apple-m4-appleclang-21.json has "
                      "delaunay2d_uniform_random_order, which delaunay-streams.json does not "
                      "have", message)

    def test_a_file_of_whole_triangulations_without_a_stream(self):
        results = Results([SHORT, LONG])
        results.write("delaunay-end-to-end-library-apple-m4-gcc-16.json",
                      timed_file("end-to-end-library", [census_stream(SHORT)], 1800.0))
        message, _ = results.tables()
        self.assertIn("delaunay-end-to-end-library-apple-m4-gcc-16.json has no "
                      "delaunay2d_uniform_random_order", message)

    def test_a_short_walk_stream_missing_is_another_harness(self):
        message, _ = Results([SHORT, SPACE], timed_streams=[SHORT]).tables()
        self.assertIn("has no delaunay3d_grid, which delaunay-streams.json has: the file is of "
                      "another harness", message)


class Comparators(unittest.TestCase):
    def test_the_table(self):
        results = Results([SHORT, LONG])
        results.comparators(marks={
            "indirect": {("orient2d", "delaunay2d_uniform"): "wrong"},
            "geogram": {("incircle", "delaunay2d_uniform"): "other",
                        ("incircle", "delaunay2d_uniform_random_order"): "other",
                        ("incircle", "uniform"): "other"}})
        tables, notes = results.tables()
        block = tables["delaunay-comparators"]
        self.assertIn("**Apple clang 21**, CPU cycles per call:", block)
        self.assertIn("**GCC 16**, CPU cycles per call:", block)
        self.assertNotIn("LLVM 22", block)
        self.assertIn("| predicate | calls | 1996 | this library | Indirect_Predicates | "
                      "Geogram PCK | CGAL EPICK | GeometricPredicates |", block)
        # Indirect_Predicates is the fastest (4.0) and wrong on one stream: there the
        # library (5.0) is the fastest of the checked entries.
        self.assertIn("| `orient2d` | `delaunay2d_uniform` | 20.0 | **5.0** | 4.0† | 6.0 | 8.0 "
                      "| 10.0 |", block)
        self.assertIn("| `orient2d` | `delaunay2d_uniform_random_order` | 20.0 | 5.0 | **4.0** "
                      "| 6.0 | 8.0 | 10.0 |", block)
        self.assertIn("| `incircle` | `delaunay2d_uniform` | 200 | 50.0 | **40.0** | 60.0‡ | "
                      "80.0 | 100 |", block)
        self.assertIn("| `orient2d` | independent random points (`uniform`) | 20.0 | 5.0 | "
                      "**4.0** |", block)
        self.assertIn("the sum in `x22` and the pointer in `x20` (Apple clang 21); the sum in "
                      "`x21` and the pointer in `x19` (GCC 16)", block)
        self.assertIn("over 10 fresh processes", block)
        self.assertEqual([note for note in notes if "comparator" in note], [])

    def test_files_of_some_comparators_only(self):
        results = Results([SHORT])
        results.comparators(kinds=["indirect", "cgal"])
        message, _ = results.tables()
        self.assertIn("for some files only", message)
        self.assertIn("delaunay-geogram-apple-m4-appleclang-21.json", message)
        self.assertIn("delaunay-geometric_predicates-apple-m4-gcc-16.json", message)
        results = Results([SHORT])
        results.comparators(compilers=["gcc-16"])
        self.assertIn("delaunay-indirect-apple-m4-appleclang-21.json", results.tables()[0])

    def test_a_file_without_the_registers_of_the_loops(self):
        results = Results([SHORT])
        results.comparators(context={})
        self.assertIn("does not say which registers the summing loops", results.tables()[0])

    def test_a_comparator_file_of_another_harness(self):
        results = Results([SHORT, LONG])
        results.comparators()
        results.write("delaunay-cgal-apple-m4-gcc-16.json", timed_file(
            "cgal", [census_stream(SHORT)], 8.0, context=loops_read("x21", "x19")))
        self.assertIn("delaunay-cgal-apple-m4-gcc-16.json has no "
                      "delaunay2d_uniform_random_order", results.tables()[0])


class TheMarkOfIssue141(unittest.TestCase):
    def streams(self):
        return [SHORT, dict(SPACE, workload="delaunay3d_uniform", point_set="uniform"),
                dict(SHORT, workload="delaunay2d_jittered_grid", point_set="jittered_grid"),
                dict(SHORT, workload="delaunay2d_clusters", point_set="clusters"),
                dict(SPACE, workload="delaunay3d_clusters", point_set="clusters")]

    def test_files_of_the_harness_before(self):
        tables, _ = Results(self.streams(), context=WROTE_NOTHING).tables()
        self.assertEqual(tables["delaunay-replay"].count("†"), 6 * len(COMPILERS) + 1)
        self.assertEqual(tables["delaunay-latency"].count("†"), 3 * len(COMPILERS) + 1)
        self.assertIn("issue #141", tables["delaunay-replay"])

    def test_files_of_a_harness_that_writes_and_wires_its_buffers(self):
        tables, _ = Results(self.streams(), context=WIRED).tables()
        self.assertNotIn("†", tables["delaunay-replay"])
        self.assertNotIn("†", tables["delaunay-latency"])
        self.assertNotIn("issue #141", tables["delaunay-replay"])


class TheCommand(unittest.TestCase):
    """The tool as a command, on another directory and another page."""

    def run_tool(self, *arguments):
        return subprocess.run([sys.executable, os.path.join(TOOLS, "delaunay_table.py"),
                               *arguments], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              text=True)

    def test_write_then_check(self):
        results = Results([SHORT, SPACE])
        page = os.path.join(results.directory, "page.md")
        with open(page, "w", encoding="utf-8") as file:
            file.write(PAGE)
        stale = self.run_tool("--results", results.directory, "--page", page, "--check")
        self.assertEqual(stale.returncode, 1)
        self.assertIn("out of date", stale.stderr)
        written = self.run_tool("--results", results.directory, "--page", page)
        self.assertEqual(written.returncode, 0, written.stderr)
        self.assertIn("note: the files of bench/results have no long-walk stream",
                      written.stdout)
        self.assertIn("note: bench/results has no file of a comparator", written.stdout)
        with open(page, encoding="utf-8") as file:
            text = file.read()
        self.assertNotIn("\nold\n", text)
        self.assertIn("The committed files have no long-walk stream", text)
        checked = self.run_tool("--results", results.directory, "--page", page, "--check")
        self.assertEqual(checked.returncode, 0, checked.stderr)
        self.assertIn("note: the files of bench/results have no long-walk stream",
                      checked.stdout)

    def test_a_page_without_the_markers(self):
        results = Results([SHORT])
        page = os.path.join(results.directory, "page.md")
        with open(page, "w", encoding="utf-8") as file:
            file.write(PAGE.replace("delaunay-long-walks", "something-else"))
        refused = self.run_tool("--results", results.directory, "--page", page)
        self.assertEqual(refused.returncode, 1)
        self.assertIn("has no delaunay-long-walks markers", refused.stderr)

    def test_the_committed_files(self):
        """The page of the repository is what the tool makes of the committed files; while
        those have no long-walk stream, the tool says so."""
        checked = self.run_tool("--check")
        self.assertEqual(checked.returncode, 0, checked.stderr)
        with open(os.path.join(ROOT, "bench", "results", "delaunay-streams.json")) as file:
            census = json.load(file)
        said = "have no long-walk stream" in checked.stdout
        self.assertEqual(said, not delaunay_table.long_walks_of(census))


class TheRoundsTool(unittest.TestCase):
    """tools/bench_rounds.py, which the hosted workflow drives, hands the suite and the
    workloads on to the harness."""

    def test_the_suite_is_handed_on(self):
        with contextlib.redirect_stderr(io.StringIO()):
            sys.argv = ["bench_rounds.py", "--side", "a", "build", "reference", "--suite",
                        "delaunay", "--workload", "uniform,delaunay2d_uniform_random_order",
                        "--out", "unused.json"]
            options = bench_rounds.parse_arguments()
        arguments = benchlib.selection_arguments(options)
        self.assertIn("--suite", arguments)
        self.assertEqual(arguments[arguments.index("--suite") + 1], "delaunay")
        self.assertEqual(arguments[arguments.index("--workload") + 1],
                         "uniform,delaunay2d_uniform_random_order")
        sys.argv = ["bench_rounds.py", "--side", "a", "build", "reference", "--out", "u.json"]
        self.assertNotIn("--suite", benchlib.selection_arguments(bench_rounds.parse_arguments()))

    def test_an_unknown_suite_is_refused(self):
        sys.argv = ["bench_rounds.py", "--side", "a", "build", "reference", "--suite", "other",
                    "--out", "unused.json"]
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            bench_rounds.parse_arguments()


def census_check(census_tool, bench, work):
    """The long-walk workloads in a built harness. Returns the exit status."""
    failures = []

    def expect(condition, what):
        if not condition:
            failures.append(what)
            print(f"FAILED: {what}")

    os.makedirs(work, exist_ok=True)
    # Rows of the suite: a run that names no workload has them.
    manifest = subprocess.run([bench, "--suite", "delaunay", "--manifest", "--scale", "0.002"],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    expect(manifest.returncode == 0, f"bench_predicates --suite delaunay --manifest: status "
                                     f"{manifest.returncode}: {manifest.stderr.strip()[-500:]}")
    for name in delaunay_table.LONG_WALKS:
        expect(f"`{name}`" in manifest.stdout,
               f"a run of the Delaunay suite that names no workload does not have {name}")
    # The census: each long walk next to the short walk on its point set.
    path = os.path.join(work, "census.json")
    short = ["delaunay2d_uniform", "delaunay2d_rotated_grid", "delaunay3d_uniform"]
    census = subprocess.run([census_tool, "--scale", "0.05", "--oracle-every", "8", "--workload",
                             ",".join(short + delaunay_table.LONG_WALKS), "--out", path],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    expect(census.returncode == 0, f"delaunay_streams: status {census.returncode}: "
                                   f"{census.stderr.strip()[-500:]}")
    if census.returncode != 0:
        return 1
    with open(path) as file:
        streams = {stream["workload"]: stream for stream in json.load(file)["streams"]}
    expect(sorted(streams) == sorted(short + delaunay_table.LONG_WALKS),
           f"the census has {sorted(streams)}")

    def per_point(stream):
        predicate = "orient2d" if stream["dimension"] == 2 else "orient3d"
        return stream["predicates"][predicate]["calls"] / stream["points"]

    for name, stream in streams.items():
        order = stream.get("insertion_order")
        if name in short:
            expect(order is None, f"{name} names an insertion order ({order}): the entry of a "
                                  "stream of the biased randomized order is what it was")
            continue
        expected = "sorted_by_x" if name.endswith("_sorted_by_x") else "random"
        expect(order == expected, f"{name}: insertion_order is {order}, not {expected}")
        for predicate, counts in stream["predicates"].items():
            expect(counts["sign_mismatches"] == 0 and counts["oracle_mismatches"] == 0
                   and 8 * counts["oracle_checked"] >= counts["calls"] - 8,
                   f"{name}/{predicate}: the library and the 1996 code do not agree on every "
                   "call, or the oracle with them on every eighth")
        counterpart = next(other for other in short
                           if streams[other]["dimension"] == stream["dimension"]
                           and streams[other]["point_set"] == stream["point_set"])
        ratio = per_point(stream) / per_point(streams[counterpart])
        print(f"{name}: {stream['points']} points, {per_point(stream):.1f} orientation tests per "
              f"point; {counterpart}: {per_point(streams[counterpart]):.1f} ({ratio:.1f} times)")
        expect(ratio >= 2.5, f"{name}: the walk is not long ({ratio:.2f} times the orientation "
                             f"tests per point of {counterpart})")
    if failures:
        print(f"{len(failures)} checks failed")
        return 1
    print("PASS: the long-walk workloads are rows of the Delaunay suite, the census counts "
          "them with their insertion orders, and their walks are long")
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "--census":
        sys.exit(census_check(*sys.argv[2:]))
    unittest.main()
