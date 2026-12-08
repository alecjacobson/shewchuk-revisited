#!/usr/bin/env python3
"""Unit tests of tools/bench_rounds.py and tools/hosted_table.py, and of the bars of the
chart of tools/comparator_table.py (ctest: bench.tools_unit).

No benchmark runs here: the processes of a run are made up, with known
disturbances, and the tools must find them. Standard library only.
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import bench_rounds
import comparator_table
import hosted_table

TOOLS = os.path.dirname(os.path.abspath(__file__))
CHUNKS, CHUNK_CALLS = 16, 1000
LABELS = ["reference@t", "library@t"]
# Nanoseconds per call of the two sides, and the chunks whose inputs cost more.
COST = {"reference@t": 200.0, "library@t": 50.0}
EXPENSIVE_CHUNKS = {3: 1.4, 11: 0.8}


def chunk_ns(label, slow_process=1.0, disturbed=()):
    """The chunks of one made-up pass: the same inputs in every round."""
    values = []
    for chunk in range(CHUNKS):
        value = COST[label] * CHUNK_CALLS * EXPENSIVE_CHUNKS.get(chunk, 1.0) * slow_process
        if chunk in disturbed:
            value *= 1.5
        values.append(round(value))
    return values


def process(label, **how):
    """What bench_predicates writes for one process, as far as bench_rounds.py reads it."""
    values = chunk_ns(label, **how)
    return {
        "context": {"primary_metric": "wall-clock ns", "counters_fallback_reason": "made up"},
        "benchmarks": [{
            "predicate": "orient2d", "workload": "uniform", "calls": CHUNKS * CHUNK_CALLS,
            "chunks": CHUNKS, "chunk_calls": CHUNK_CALLS, "input_hash": "0123456789abcdef",
            "chunk_ns": values, "chunk_kept": [True] * CHUNKS}]}


def made_up_rounds(count=8):
    """Rounds in which the library has one disturbed chunk in round 2 and a slow process in round 5."""
    rounds = []
    for index in range(count):
        rounds.append({
            "reference@t": process("reference@t"),
            "library@t": process("library@t", disturbed=(6,) if index == 2 else (),
                                 slow_process=1.3 if index == 5 else 1.0)})
    return rounds


class DisturbedChunks(unittest.TestCase):
    """The test across rounds finds a disturbed chunk and nothing else."""

    def flags(self, passes, kept=None, durations=None):
        kept = kept or [[True] * len(row) for row in passes]
        return bench_rounds.disturbed_chunks(passes, durations or passes, kept)

    def test_one_disturbed_chunk_is_found(self):
        passes = [chunk_ns("library@t") for _ in range(8)]
        passes[2] = chunk_ns("library@t", disturbed=(6,))
        flags = self.flags(passes)
        self.assertEqual([(r, c) for r, row in enumerate(flags) for c, flag in enumerate(row) if flag],
                         [(2, 6)])

    def test_expensive_inputs_are_not_a_disturbance(self):
        # Chunk 3 costs 1.4 times the others in every round: real work.
        flags = self.flags([chunk_ns("library@t") for _ in range(8)])
        self.assertFalse(any(any(row) for row in flags))

    def test_a_slow_process_is_not_a_disturbance(self):
        passes = [chunk_ns("library@t") for _ in range(8)]
        passes[5] = chunk_ns("library@t", slow_process=1.3)
        self.assertFalse(any(any(row) for row in self.flags(passes)))

    def test_the_threshold(self):
        for factor, expected in ((1.09, False), (1.11, True)):
            passes = [[100_000] * CHUNKS for _ in range(8)]
            passes[0][4] = round(100_000 * factor)
            self.assertEqual(self.flags(passes)[0][4], expected, factor)

    def test_short_chunks_are_not_judged(self):
        # 9 microseconds per chunk: the clock decides there, not the machine.
        passes = [[9_000] * CHUNKS for _ in range(8)]
        passes[0][4] = 90_000
        self.assertFalse(any(any(row) for row in self.flags(passes)))
        # Judged by the duration even where the cost is counted in cycles.
        cycles = [[30_000] * CHUNKS for _ in range(8)]
        cycles[0][4] = 300_000
        self.assertFalse(any(any(row) for row in self.flags(cycles, durations=passes)))
        self.assertTrue(self.flags(cycles, durations=[[11_000] * CHUNKS for _ in range(8)])[0][4])

    def test_chunks_the_harness_discarded_take_no_part(self):
        passes = [chunk_ns("library@t") for _ in range(8)]
        kept = [[True] * CHUNKS for _ in range(8)]
        for row, keep in zip(passes, kept):  # discarded and wildly off in every round but one
            row[9], keep[9] = row[9] * 7, False
        kept[0][9] = True
        flags = self.flags(passes, kept)
        self.assertFalse(any(any(row) for row in flags))

    def test_a_pass_that_cost_nothing(self):
        passes = [[0] * CHUNKS for _ in range(8)]
        self.assertFalse(any(any(row) for row in self.flags(passes)))


class Summarize(unittest.TestCase):
    """The file holds both: every kept chunk, and the undisturbed ones."""

    def setUp(self):
        self.entry = bench_rounds.summarize(made_up_rounds(), LABELS, {"ns": "chunk_ns"})[0]

    def test_values_over_every_chunk_include_the_disturbed_one(self):
        clean = sum(chunk_ns("library@t")) / (CHUNKS * CHUNK_CALLS)
        with_it = sum(chunk_ns("library@t", disturbed=(6,))) / (CHUNKS * CHUNK_CALLS)
        self.assertAlmostEqual(self.entry["ns"]["library@t"][0], clean, places=3)
        self.assertAlmostEqual(self.entry["ns"]["library@t"][2], with_it, places=3)
        self.assertGreater(with_it, 1.02 * clean)

    def test_undisturbed_values_leave_it_out_of_every_side(self):
        without = [chunk for chunk in range(CHUNKS) if chunk != 6]
        for label in LABELS:
            expected = sum(chunk_ns(label)[chunk] for chunk in without) / (len(without) * CHUNK_CALLS)
            self.assertAlmostEqual(self.entry["undisturbed"]["ns"][label][2], expected, places=3)
        self.assertEqual(self.entry["chunks_undisturbed"]["ns"], [16, 16, 15, 16, 16, 16, 16, 16])
        self.assertEqual(self.entry["chunks_disturbed"]["ns"], {"reference@t": 0, "library@t": 1})
        self.assertEqual(self.entry["chunks_discarded"], {"reference@t": 0, "library@t": 0})
        self.assertEqual(self.entry["passes_not_judged"]["ns"], {"reference@t": 0, "library@t": 0})

    def test_passes_too_short_to_judge_are_counted(self):
        rounds = made_up_rounds()
        for results in rounds[:3]:  # 9 microseconds per chunk in three passes of the library
            results["library@t"]["benchmarks"][0]["chunk_ns"] = [9_000] * CHUNKS
        entry = bench_rounds.summarize(rounds, LABELS, {"ns": "chunk_ns"})[0]
        self.assertEqual(entry["passes_not_judged"]["ns"], {"reference@t": 0, "library@t": 3})
        self.assertEqual(entry["chunks_disturbed"]["ns"], {"reference@t": 0, "library@t": 0})

    def test_the_ratio_without_disturbed_chunks_is_the_true_one(self):
        def ratio(values):
            return bench_rounds.ratio_statistics(values["reference@t"], values["library@t"])
        true = sum(chunk_ns("reference@t")) / sum(chunk_ns("library@t"))
        # Rounds 2 and 5 are off; the median over 8 rounds does not care, the round does.
        self.assertAlmostEqual(ratio(self.entry["ns"])["ratio"], true, places=3)
        self.assertLess(self.entry["ns"]["reference@t"][2] / self.entry["ns"]["library@t"][2], 0.98 * true)
        undisturbed = self.entry["undisturbed"]["ns"]
        self.assertAlmostEqual(undisturbed["reference@t"][2] / undisturbed["library@t"][2], true, places=2)

    def test_too_few_undisturbed_chunks_make_a_round_unusable(self):
        # Seven chunks disturbed in one side and seven others in the other
        # leave two of sixteen: fewer than a quarter, so no undisturbed value.
        rounds = made_up_rounds()
        rounds[1]["reference@t"] = process("reference@t", disturbed=tuple(range(0, 7)))
        rounds[1]["library@t"] = process("library@t", disturbed=tuple(range(7, 14)))
        entry = bench_rounds.summarize(rounds, LABELS, {"ns": "chunk_ns"})[0]
        self.assertEqual(entry["chunks_undisturbed"]["ns"][1], 2)
        self.assertEqual(entry["chunks_disturbed"]["ns"], {"reference@t": 7, "library@t": 8})
        for label in LABELS:
            self.assertIsNone(entry["undisturbed"]["ns"][label][1])
            self.assertIsNotNone(entry["ns"][label][1])
        self.assertEqual(entry["rounds_valid"], len(rounds))

    def test_different_inputs_are_refused(self):
        rounds = made_up_rounds()
        rounds[3]["library@t"]["benchmarks"][0]["input_hash"] = "fedcba9876543210"
        with self.assertRaises(bench_rounds.benchlib.BenchError):
            bench_rounds.summarize(rounds, LABELS, {"ns": "chunk_ns"})


class Intervals(unittest.TestCase):
    def test_interval_of_twenty_rounds(self):
        values = list(range(1, 21))
        self.assertEqual(bench_rounds.median_interval(values), (6, 15))
        self.assertAlmostEqual(bench_rounds.interval_coverage(20), 0.9586, places=4)

    def test_coverage_is_at_least_the_confidence(self):
        for count in range(6, 41):
            self.assertGreaterEqual(bench_rounds.interval_coverage(count), bench_rounds.CONFIDENCE)

    def test_too_few_values(self):
        self.assertIsNone(bench_rounds.median_interval([1, 2, 3, 4, 5]))
        self.assertIsNone(bench_rounds.interval_coverage(5))


class FromRaw(unittest.TestCase):
    """--from-raw gives a file of the run the fields of the current format, or refuses."""

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.raw = os.path.join(self.directory.name, "raw")
        os.mkdir(self.raw)
        rounds = made_up_rounds()
        for index, results in enumerate(rounds):
            for label, result in results.items():
                name = f"round-{index + 1:02d}-{bench_rounds.raw_name(label)}.json"
                with open(os.path.join(self.raw, name), "w") as file:
                    json.dump(result, file)
        # The file the run wrote, in the format that had no chunk statistics.
        benchmarks = bench_rounds.summarize(rounds, LABELS, {"ns": "chunk_ns"})
        for benchmark in benchmarks:
            for key in ("undisturbed", "chunks_undisturbed", "chunks_disturbed", "chunks_discarded",
                        "passes_not_judged"):
                del benchmark[key]
        self.old = {
            "format": bench_rounds.EARLIER_FORMATS[0],
            "context": {"metric": "wall-clock ns", "counters_fallback_reason": "made up",
                        "rounds": len(rounds), "cpu": "made up", "os": "made up"},
            "sides": [{"label": label, "cxx_compiler": "made up"} for label in LABELS],
            "benchmarks": benchmarks}
        self.like = os.path.join(self.directory.name, "like.json")
        self.out = os.path.join(self.directory.name, "out.json")

    def run_tool(self):
        with open(self.like, "w") as file:
            json.dump(self.old, file)
        return subprocess.run(
            [sys.executable, os.path.join(TOOLS, "bench_rounds.py"), "--from-raw", self.raw,
             "--like", self.like, "--out", self.out, "--ratio", *LABELS],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)

    def test_the_fields_are_added_and_the_rest_is_kept(self):
        process = self.run_tool()
        self.assertEqual(process.returncode, 0, process.stderr)
        with open(self.out) as file:
            new = json.load(file)
        self.assertEqual(new["format"], bench_rounds.FORMAT)
        self.assertEqual(new["sides"], self.old["sides"])
        for key, value in self.old["context"].items():
            self.assertEqual(new["context"][key], value)
        self.assertIn("from_raw", new["context"])
        benchmark = new["benchmarks"][0]
        for key, value in self.old["benchmarks"][0].items():
            self.assertEqual(benchmark[key], value)
        self.assertEqual(benchmark["chunks_disturbed"]["ns"], {"reference@t": 0, "library@t": 1})
        self.assertIn("1 (0.39%) were disturbed", process.stdout)
        self.assertIn("0 of 16 passes", process.stdout)

    def test_a_file_that_is_not_of_these_processes_is_refused(self):
        self.old["benchmarks"][0]["ns"]["library@t"][4] *= 1.001
        process = self.run_tool()
        self.assertEqual(process.returncode, 2)
        self.assertIn("is not what", process.stderr)
        self.assertFalse(os.path.exists(self.out))

    def test_a_missing_process_is_refused(self):
        os.remove(os.path.join(self.raw, "round-03-library_t.json"))
        process = self.run_tool()
        self.assertEqual(process.returncode, 2)
        self.assertFalse(os.path.exists(self.out))


def statistics(ratio, low, high):
    return {"ratio": ratio, "low": low, "high": high}


class HostedTable(unittest.TestCase):
    def test_marks(self):
        steady, wide = statistics(2.0, 1.99, 2.01), statistics(2.0, 1.9, 2.1)
        self.assertEqual(hosted_table.marks([steady, steady], [steady, steady]), "")
        self.assertEqual(hosted_table.marks([steady, wide], [steady, wide]), hosted_table.WIDE)
        moved = statistics(2.1, 2.09, 2.11)
        self.assertEqual(hosted_table.marks([steady, steady], [steady, moved]), hosted_table.MOVED)
        self.assertEqual(hosted_table.marks([steady], [None]), hosted_table.MOVED)
        self.assertEqual(hosted_table.marks([wide], [moved]), hosted_table.WIDE + hosted_table.MOVED)
        self.assertEqual(hosted_table.marks([steady, None], [steady, None]), "")

    def test_two_digits_for_a_single_runner(self):
        for value, text in ((1.22, "1.2"), (69.1, "69"), (9.96, "10"), (105.3, "110"), (4.449, "4.4")):
            self.assertEqual(hosted_table.about(value), text)

    def test_hand_written_numbers_are_found(self):
        section = ("## x86-64\n\nThe ratio is 3.2x on one runner and 4% off on another, a 95% interval.\n"
                   "<!-- hosted-table:begin -->\n| **2.2x** | 17% |\n<!-- hosted-table:end -->\n"
                   "Built for `x86-64`, within 3 %, from 0.88 to 0.89 in 20 rounds.\n\n"
                   "## Comparators\n\n9.5x and 12% are not ours.\n")
        self.assertEqual(hosted_table.hand_written_numbers(section),
                         ["3.2x", "4%", "3 %", "0.88", "0.89"])

    def committed(self, kind="paired"):
        runs = hosted_table.load(kind)
        self.assertTrue(runs, "no committed result files")
        return runs

    def test_the_readme_sentence_names_a_missing_cell(self):
        runs = self.committed()
        run = next(run for run in runs if run.machine == "x86-64")
        benchmark = next(b for b in run.data["benchmarks"]
                         if (b["predicate"], b["workload"]) == ("incircle", "stage_D"))
        benchmark[run.metric]["library@x86-64"] = [None] * run.context["rounds"]
        with self.assertRaises(SystemExit) as raised:
            hosted_table.readme_sentence(runs)
        self.assertIn("incircle/stage_D", str(raised.exception))
        self.assertIn(os.path.basename(run.path), str(raised.exception))

    def test_runs_without_enough_rounds_are_reported(self):
        runs = [run for run in self.committed() if run.machine == "arm64"][:1]
        for benchmark in runs[0].data["benchmarks"]:
            for values in (benchmark, benchmark["undisturbed"]):
                for metric in ("ns", "cycles"):
                    for label in values[metric]:
                        values[metric][label] = values[metric][label][:3] + [None] * 17
        text = hosted_table.section(runs, [])
        self.assertIn("No workload has the 6 usable rounds", text)

    def test_an_earlier_format_is_refused(self):
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "paired-github-hosted-made-up.json")
            with open(path, "w") as file:
                json.dump({"format": bench_rounds.EARLIER_FORMATS[0]}, file)
            with self.assertRaises(SystemExit) as raised:
                hosted_table.load("paired", directory)
            self.assertIn("--from-raw", str(raised.exception))

    def test_committed_files_are_consistent(self):
        """Every committed file: all rounds, the chunk counts add up, undisturbed chunks are a subset."""
        for run in self.committed() + self.committed("selfcheck"):
            rounds = run.context["rounds"]
            for benchmark in run.data["benchmarks"]:
                self.assertEqual(len(benchmark["chunks_common"]), rounds)
                for metric, counts in benchmark["chunks_undisturbed"].items():
                    self.assertEqual(len(counts), rounds)
                    for clean, common in zip(counts, benchmark["chunks_common"]):
                        self.assertLessEqual(clean, common)
                    lost = sum(benchmark["chunks_common"]) - sum(counts)
                    self.assertLessEqual(lost, sum(benchmark["chunks_disturbed"][metric].values()))
                    for label, values in benchmark["undisturbed"][metric].items():
                        self.assertEqual(len(values), rounds)


class ComparatorChart(unittest.TestCase):
    """The bars of the comparators chart: every label stands behind a bar."""

    # A bar as bar_path() draws it, and the label that is written behind every bar.
    BAR = re.compile(r'<path d="M[^"]*a[^"]*z"(?: transform="[^"]*")? fill="#[0-9a-f]{6}"/>')
    LABEL = '<tspan font-weight="600"'

    def test_every_label_of_the_committed_charts_has_its_bar(self):
        # The wide chart had 100 labels and 99 bars: a ratio of 1.02 is less than half
        # a unit long on its axis, and such a bar was left out.
        for variant in comparator_table.LAYOUTS:
            for theme in ("light", "dark"):
                text = comparator_table.chart(theme, variant)
                self.assertIsNotNone(text)
                labels = text.count(self.LABEL)
                self.assertEqual(labels, len(comparator_table.PREDICATES)
                                 * len(comparator_table.CHART_WORKLOADS)
                                 * len(comparator_table.CHART_SERIES))
                self.assertEqual(len(self.BAR.findall(text)), labels, (variant, theme))

    def test_a_ratio_next_to_one_has_a_bar_and_a_ratio_of_one_has_none(self):
        # Made-up files: against 100 cycles of the 1996 code, in the order of the
        # series, a ratio of 2, of 1.001, of 0.999, of exactly 1 and of 10.
        cycles = dict(zip([kind for kind, _ in comparator_table.CHART_SERIES],
                          [50.0, 99.9, 100.1, 100.0, 10.0]), baseline=100.0)

        def load(kind, compiler):
            return {(predicate, workload): {"cycles": cycles[kind]}
                    for predicate in comparator_table.PREDICATES
                    for workload, _ in comparator_table.CHART_WORKLOADS}

        rows = len(comparator_table.PREDICATES) * len(comparator_table.CHART_WORKLOADS)
        with mock.patch.object(comparator_table, "load", load):
            for variant in comparator_table.LAYOUTS:
                text = comparator_table.chart("light", variant)
                bars = self.BAR.findall(text)
                # Four of the five have a bar, and the one of 0.999 points to the left.
                self.assertEqual(len(bars), 4 * rows, variant)
                self.assertEqual(sum("scale(-1 1)" in bar for bar in bars), rows, variant)
                self.assertEqual(text.count(self.LABEL), 5 * rows)
                # The two next to 1 are the shortest bar that is drawn, not a sliver: a
                # horizontal part of no length and two corners of MIN_BAR.
                shortest = f"h0a{comparator_table.MIN_BAR:g} {comparator_table.MIN_BAR:g} "
                self.assertEqual(sum(shortest in bar for bar in bars), 2 * rows, variant)
        self.assertGreaterEqual(comparator_table.MIN_BAR, 1.0)


if __name__ == "__main__":
    unittest.main()
