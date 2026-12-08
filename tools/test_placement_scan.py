#!/usr/bin/env python3
"""Tests of tools/placement_scan.py. Standard library only.

    test_placement_scan.py                              ctest: bench.placement_scan_unit
    test_placement_scan.py --smoke BUILD_DIR WORK_DIR   ctest: bench.placement_scan_smoke

Without arguments nothing is linked or measured: the link commands, the
addresses and the processes are made up. With --smoke the tool scans three
placements of a real build, and the test reads what it wrote (class Smoke).
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile
import unittest

import benchlib
import placement_scan

LINK = ("/usr/bin/c++ -O3 -DNDEBUG -arch arm64 -Wl,-search_paths_first "
        "CMakeFiles/bench_predicates.dir/bench_predicates.cpp.o "
        "CMakeFiles/bench_predicates.dir/kernel.cpp.o -o bench_predicates "
        "../tests/libshewchuk_test_support.a ../baseline/libshewchuk_ref.a "
        "../src/libshewchuk_predicates.a ../tests/libshewchuk_predicates_hooked.a "
        "/opt/lib/libgmp.dylib")


def placement(pad, start, entry, length=None):
    """A linked placement: where the padding starts, how long it is, where the entry lies."""
    return {"pad": pad, "addresses": {
        placement_scan.PADDING_MARKER: start,
        placement_scan.PADDING_END_MARKER: start + (pad if length is None else length),
        "shewchuk_orient2d": entry}}


class Pads(unittest.TestCase):
    def test_numbers_and_ranges(self):
        self.assertEqual(placement_scan.parse_pads("0:128:64,4000,64"), [0, 64, 4000])
        self.assertEqual(placement_scan.parse_pads("0x40"), [64])
        self.assertEqual(len(placement_scan.parse_pads("0:4096:64")), 64)

    def test_what_is_refused(self):
        for text in ("", "a", "1:2", "0:64:0", "0:64:-4", "-4", "8:8:4"):
            with self.assertRaises(benchlib.BenchError, msg=text):
                placement_scan.parse_pads(text)


class LinkCommand(unittest.TestCase):
    def setUp(self):
        self.tokens = LINK.split()

    def command(self, where):
        return placement_scan.placement_command(self.tokens, where, "/work/padding.o", "/work/out")

    def test_the_padding_stands_in_front_of_the_library(self):
        command = self.command("library")
        at = command.index("/work/padding.o")
        self.assertEqual(command[at + 1], "../src/libshewchuk_predicates.a")
        self.assertEqual(command[at - 1], "../baseline/libshewchuk_ref.a")
        self.assertEqual(command.count("/work/padding.o"), 1)

    def test_the_padding_stands_in_front_of_everything(self):
        command = self.command("all")
        at = command.index("/work/padding.o")
        self.assertEqual(command[at + 1], "CMakeFiles/bench_predicates.dir/bench_predicates.cpp.o")
        self.assertFalse(any(placement_scan.is_object(token) for token in command[:at]))

    def test_nothing_else_changes(self):
        for where in ("library", "all"):
            command = self.command(where)
            self.assertEqual(command[command.index("-o") + 1], "/work/out")
            # Every other token is there, as it was and in its order.
            command.remove("/work/padding.o")
            command[command.index("/work/out")] = "bench_predicates"
            self.assertEqual(command, self.tokens)

    def test_the_harness_alone_takes_two_paddings(self):
        command = placement_scan.placement_command(self.tokens, "harness", "/work/padding.o",
                                                   "/work/out", "/work/counter.o")
        first = command.index("/work/padding.o")
        second = command.index("/work/counter.o")
        self.assertEqual(command[first + 1], "CMakeFiles/bench_predicates.dir/bench_predicates.cpp.o")
        self.assertEqual(command[second + 1], "../src/libshewchuk_predicates.a")
        self.assertEqual(command[second - 1], "../baseline/libshewchuk_ref.a")
        command.remove("/work/padding.o")
        command.remove("/work/counter.o")
        command[command.index("/work/out")] = "bench_predicates"
        self.assertEqual(command, self.tokens)
        # The two paddings make a whole period, so that the library comes back.
        for pad in (0, 4, 256, 4092, 4096, 5000):
            self.assertEqual((pad + placement_scan.counter_padding(pad)) % 4096, 0)
            self.assertLess(placement_scan.counter_padding(pad), 4096)

    def test_no_dependency_file_is_written(self):
        # CMake 3.27 and newer, GNU-style linkers: the option, in both forms.
        for option in (["-Xlinker", "--dependency-file=CMakeFiles/bench_predicates.dir/link.d"],
                       ["-Wl,--dependency-file=CMakeFiles/bench_predicates.dir/link.d"],
                       ["-Wl,--dependency-file=link.d,--gc-sections"]):
            self.tokens = LINK.split()
            self.tokens[2:2] = option
            command = self.command("library")
            self.assertFalse(any("dependency-file" in token for token in command), command)
            self.assertNotIn("-Xlinker", command)
            self.assertEqual("-Wl,--gc-sections" in command, "--gc-sections" in option[-1])
            self.assertIn("-Wl,-search_paths_first", command)
            self.assertEqual(command[command.index("/work/padding.o") + 1],
                             "../src/libshewchuk_predicates.a")

    def test_a_link_without_the_library_is_refused(self):
        self.tokens = [token for token in self.tokens
                       if not token.endswith("libshewchuk_predicates.a")]
        with self.assertRaises(benchlib.BenchError):
            self.command("library")
        self.command("all")

    def test_target_flags(self):
        self.assertEqual(placement_scan.target_flags(self.tokens), ["-arch", "arm64"])
        self.assertEqual(placement_scan.target_flags(
            ["cc", "-m32", "-O2", "--target=aarch64-linux-gnu", "a.o", "-o", "b"]),
            ["-m32", "--target=aarch64-linux-gnu"])

    def test_the_link_command_of_a_makefile_build(self):
        with tempfile.TemporaryDirectory() as build:
            with self.assertRaises(benchlib.BenchError):
                placement_scan.find_link_command(build)
            directory = os.path.join(build, "bench", "CMakeFiles", "bench_predicates.dir")
            os.makedirs(directory)
            with open(os.path.join(directory, "link.txt"), "w") as file:
                file.write(LINK + "\n")
            tokens, where = placement_scan.find_link_command(build)
            self.assertEqual(tokens, self.tokens)
            self.assertEqual(where, os.path.join(build, "bench"))
            # Objects named in a response file are found as well.
            objects = [token for token in self.tokens if placement_scan.is_object(token)]
            with open(os.path.join(build, "bench", "objects.rsp"), "w") as file:
                file.write(" ".join(objects) + "\n")
            with open(os.path.join(directory, "link.txt"), "w") as file:
                file.write(LINK.replace(" ".join(objects), "@objects.rsp") + "\n")
            self.assertEqual(placement_scan.find_link_command(build)[0], self.tokens)
            # Two links, or none, of bench_predicates: refused.
            with open(os.path.join(directory, "link.txt"), "a") as file:
                file.write(LINK + "\n")
            with self.assertRaises(benchlib.BenchError):
                placement_scan.find_link_command(build)


class Arguments(unittest.TestCase):
    """What the processes of a scan are started with, and whose entries are shown."""

    def options(self, **values):
        defaults = {"impl": "library", "scale": 1.0, "seed": 0, "workload": "uniform", "use": "sum"}
        defaults.update(values)
        return argparse.Namespace(**defaults)

    def test_the_default_scan_starts_what_it_always_started(self):
        self.assertEqual(
            placement_scan.bench_arguments(self.options(), ["orient2d", "incircle"]),
            ["--impl", "library", "--scale", "1.0", "--seed", "0", "--pred", "orient2d,incircle",
             "--workload", "uniform"])
        self.assertNotIn("--workload",
                         placement_scan.bench_arguments(self.options(workload="all"), ["orient2d"]))

    def test_the_use_is_passed_on(self):
        arguments = placement_scan.bench_arguments(
            self.options(impl="library_sign", use="branch"), ["orient3d"])
        self.assertEqual(arguments[arguments.index("--use") + 1], "branch")
        self.assertEqual(arguments[arguments.index("--impl") + 1], "library_sign")

    def test_the_entries_are_those_of_the_functions_that_are_called(self):
        self.assertEqual(placement_scan.entry_symbols(["orient2d", "insphere"], "library"),
                         ["shewchuk_orient2d", "shewchuk_insphere"])
        self.assertEqual(placement_scan.entry_symbols(["orient2d", "insphere"], "library_sign"),
                         ["shewchuk_orient2d_sign", "shewchuk_insphere_sign"])
        # Any other implementation is in another archive: the library's entries
        # are still what the padding moves.
        self.assertEqual(placement_scan.entry_symbols(["orient3d"], "reference"),
                         ["shewchuk_orient3d"])


class Stayed(unittest.TestCase):
    """--where harness: the library must lie where it lay, modulo 4 KiB."""

    def test_a_library_one_period_further_on_stayed(self):
        placement_scan.check_stayed([placement(0, 0x1000, 0x8200), placement(256, 0x1000, 0x9200),
                                     placement(512, 0x1000, 0x9200)], ["shewchuk_orient2d"])

    def test_a_library_that_moved_in_its_period_is_refused(self):
        with self.assertRaises(benchlib.BenchError) as refused:
            placement_scan.check_stayed([placement(0, 0x1000, 0x8200),
                                         placement(4, 0x1000, 0x8400)], ["shewchuk_orient2d"])
        self.assertIn("lies 512 bytes further on in its 4096-byte period", str(refused.exception))


class Moved(unittest.TestCase):
    """The tool's check that the padding stands in front of the code."""

    def check(self, *placements):
        placement_scan.check_moved(list(placements), ["shewchuk_orient2d"])

    def test_code_behind_the_padding(self):
        # Unaligned code follows the padding byte for byte; aligned code is
        # rounded up, here to 64.
        self.check(placement(0, 1000, 1500), placement(4, 1000, 1504), placement(4096, 1000, 5596))
        self.check(placement(0, 1000, 1536), placement(4, 1000, 1536), placement(68, 1000, 1600))

    def test_padding_that_moved_is_refused(self):
        with self.assertRaises(benchlib.BenchError):
            self.check(placement(0, 1000, 1500), placement(64, 1064, 1564))

    def test_padding_of_another_size_is_refused(self):
        # The padding was dropped: nothing moved, and nothing would be seen.
        with self.assertRaises(benchlib.BenchError):
            self.check(placement(0, 1000, 1500), placement(64, 1000, 1500, length=0))

    def test_code_in_front_of_the_padding_is_refused(self):
        with self.assertRaises(benchlib.BenchError):
            self.check(placement(0, 1000, 500), placement(64, 1000, 500))

    def test_code_that_did_not_follow_is_refused(self):
        with self.assertRaises(benchlib.BenchError):
            self.check(placement(0, 1000, 9000), placement(8192, 1000, 9200))


NM = """\
0000000100003f00 T _main
0000000100004000 T _shewchuk_placement_padding
{end:016x} T _shewchuk_placement_padding_end
{entry:016x} T _shewchuk_orient2d
{inner:016x} t __ZN12_GLOBAL__N_113orient2dadaptEPKdS1_S1_d
{behind:016x} T _shewchuk_ref_orient2d
0000000100200000 D _some_data
                 U _memset
"""


def listing(pad, entry, loop=0x100003f40, behind=None):
    """What `nm` prints for a placement: the padding of `pad` bytes at 0x100004000, the
    library's entry at `entry`, the timed loop at `loop`, the code behind the library."""
    text = NM.format(end=0x100004000 + pad, entry=entry, inner=entry + 0xac,
                     behind=entry + 0x30000 if behind is None else behind)
    return text + f"{loop:016x} t __ZL10timed_loopv\n"


class SamePrograms(unittest.TestCase):
    """Two paddings that give the same program are one placement."""

    def placements(self, *listings):
        return [{"pad": pad, "layout": placement_scan.code_layout(text),
                 "addresses": placement_scan.symbol_addresses(text, "a.out", ["shewchuk_orient2d"])}
                for pad, text in listings]

    def test_the_layout_is_every_symbol_of_the_code_but_the_end_of_the_padding(self):
        layout = placement_scan.code_layout(listing(64, 0x100004200))
        self.assertEqual([symbol for _, symbol in layout], [
            "_main", "__ZL10timed_loopv", "_shewchuk_placement_padding", "_shewchuk_orient2d",
            "__ZN12_GLOBAL__N_113orient2dadaptEPKdS1_S1_d", "_shewchuk_ref_orient2d"])
        self.assertEqual(layout[3], (0x100004200, "_shewchuk_orient2d"))

    def test_paddings_that_fit_into_the_gap_give_the_same_program(self):
        # A library that is aligned to 512 bytes, with 448 bytes between the
        # padding and the library: paddings of 0 to 448 bytes move nothing,
        # 512 to 960 move it by 512.
        scan = self.placements(
            *[(pad, listing(pad, 0x100004200 if pad <= 448 else 0x100004400))
              for pad in range(0, 1024, 64)])
        repeated = placement_scan.repeated_placements(scan)
        self.assertEqual(repeated, {**{pad: 0 for pad in range(64, 512, 64)},
                                    **{pad: 512 for pad in range(576, 1024, 64)}})
        note = placement_scan.repeated_note(
            scan, repeated, lambda placement: placement["addresses"]["shewchuk_orient2d"])
        self.assertIn("NOTE: 2 placements, not 16: 14 of the 16 paddings give a program that "
                      "an earlier padding", note)
        self.assertIn("The code moved in steps of 512 bytes.", note)

    def test_placements_that_differ_are_not_the_same_program(self):
        scan = self.placements(*[(pad, listing(pad, 0x100004200 + pad)) for pad in (0, 64, 128)])
        repeated = placement_scan.repeated_placements(scan)
        self.assertEqual(repeated, {})
        self.assertEqual(placement_scan.repeated_note(scan, repeated, lambda placement: 0), "")

    def test_a_library_at_the_same_address_is_not_enough(self):
        # --where all: the harness moves with every padding, the aligned
        # library only in steps of its alignment. Another program.
        scan = self.placements((0, listing(0, 0x100004200)),
                               (64, listing(64, 0x100004200, loop=0x100003f80)))
        self.assertEqual(placement_scan.repeated_placements(scan), {})
        # ... and so is code behind the library that lies somewhere else.
        scan = self.placements((0, listing(0, 0x100004200)),
                               (64, listing(64, 0x100004200, behind=0x100034240)))
        self.assertEqual(placement_scan.repeated_placements(scan), {})

    def stayed(self, scan):
        return placement_scan.stayed_note(
            scan, placement_scan.repeated_placements(scan),
            lambda placement: placement["addresses"]["shewchuk_orient2d"], "shewchuk_orient2d")

    def test_a_library_that_stays_while_the_harness_moves_is_named(self):
        # --where all in steps of one instruction: three programs, and the
        # library, which is aligned to 512 bytes, at one address in all.
        scan = self.placements(*[(pad, listing(pad, 0x100004200, loop=0x100003f40 + pad))
                                 for pad in (0, 4, 8)])
        self.assertEqual(placement_scan.repeated_placements(scan), {})
        self.assertIn("NOTE: `shewchuk_orient2d` lies at 1 address in the 3 placements",
                      self.stayed(scan))
        # The note gives no alignment of any compiler's library: the tool
        # reads addresses and does not know what built the code.
        self.assertNotRegex(self.stayed(scan), r"GCC|clang|\d+ bytes")
        # The last padding did not fit into the gap: two addresses.
        scan = self.placements((0, listing(0, 0x100004200)),
                               (4, listing(4, 0x100004200, loop=0x100003f44)),
                               (8, listing(8, 0x100004400, loop=0x100003f48)))
        self.assertIn("NOTE: `shewchuk_orient2d` lies at 2 addresses in the 3 placements",
                      self.stayed(scan))
        # With a harness that moves in steps of its own alignment, two of
        # three paddings give one program, and the library has one address
        # in the two programs: no step of the library, and none of 0 bytes.
        scan = self.placements((0, listing(0, 0x100004200)),
                               (4, listing(4, 0x100004200, loop=0x100003f60)),
                               (8, listing(8, 0x100004200, loop=0x100003f60)))
        repeated = placement_scan.repeated_placements(scan)
        self.assertEqual(repeated, {8: 4})
        note = placement_scan.repeated_note(
            scan, repeated, lambda placement: placement["addresses"]["shewchuk_orient2d"])
        self.assertIn("NOTE: 2 placements, not 3", note)
        self.assertNotIn("The code moved in steps", note)
        self.assertIn("lies at 1 address in the 2 placements", self.stayed(scan))

    def test_a_library_that_moves_with_every_placement_is_not_named(self):
        scan = self.placements(*[(pad, listing(pad, 0x100004200 + pad)) for pad in (0, 64, 128)])
        self.assertEqual(self.stayed(scan), "")
        # Paddings that gave the same program are one placement: the library
        # did not stay behind in a second one.
        scan = self.placements(
            *[(pad, listing(pad, 0x100004200 if pad <= 448 else 0x100004400))
              for pad in range(0, 1024, 64)])
        self.assertEqual(len(placement_scan.repeated_placements(scan)), 14)
        self.assertEqual(self.stayed(scan), "")


class Cells(unittest.TestCase):
    """What the table makes of the rounds of one placement and workload."""

    @staticmethod
    def rounds(*values, invalid=()):
        return [{"value": value, "valid": index not in invalid, "chunks_kept": 64}
                for index, value in enumerate(values)]

    def test_median_and_fastest_round(self):
        self.assertEqual(placement_scan.summarize(self.rounds(4.11, 4.13, 4.12)), (4.12, 4.11, ""))

    def test_rounds_that_disagree_are_marked(self):
        self.assertEqual(placement_scan.summarize(self.rounds(4.11, 4.12, 5.0)), (4.12, 4.11, "?"))

    def test_an_invalid_round_is_left_out_and_marked(self):
        # A round without a kept chunk reports 0 cycles: not a measurement.
        self.assertEqual(placement_scan.summarize(self.rounds(4.11, 0.0, 4.13, invalid=(1,))),
                         (4.12, 4.11, "!"))
        self.assertEqual(placement_scan.summarize(self.rounds(0.0, 0.0, invalid=(0, 1))),
                         (None, None, ""))

    @staticmethod
    def process(chunk_cycles, chunk_kept, calls=100):
        """What the harness reports for one workload: the total over the kept chunks."""
        kept = [count for count, ok in zip(chunk_cycles, chunk_kept) if ok]
        return {"cycles": sum(kept) / (calls * len(kept)) if kept else 0.0, "real_time": 1.0,
                "chunk_cycles": chunk_cycles, "chunk_ns": [1] * len(chunk_cycles),
                "chunk_kept": chunk_kept, "chunk_calls": calls, "chunks_kept": len(kept),
                "valid": len(kept) >= len(chunk_cycles) / 4}

    def test_the_median_chunk_of_a_process(self):
        # Five chunks of 100 calls: three undisturbed ones at 4.1 cycles per
        # call, one disturbed one that the harness kept, one it did not keep.
        sample = placement_scan.sample_of(
            self.process([410, 410, 900, 410, 5000], [True, True, True, True, False]), "cycles")
        self.assertAlmostEqual(sample["value"], 5.325)
        self.assertAlmostEqual(sample["chunk_median"], 4.1)
        self.assertEqual((sample["valid"], sample["chunks_kept"]), (True, 4))
        # Without a kept chunk: nothing, as the total.
        sample = placement_scan.sample_of(self.process([410, 410], [False, False]), "cycles")
        self.assertEqual((sample["value"], sample["chunk_median"], sample["valid"]),
                         (0.0, 0.0, False))
        # Wall-clock: the nanoseconds.
        sample = placement_scan.sample_of(self.process([410, 410], [True, True]), "ns")
        self.assertEqual((sample["value"], sample["chunk_median"]), (1.0, 0.01))

    def test_a_cell_of_median_chunks(self):
        # Three processes, the second with a disturbed chunk among the kept ones:
        # the totals disagree and are marked, the median chunks agree.
        samples = [placement_scan.sample_of(self.process(chunks, [True] * 4), "cycles")
                   for chunks in ([410, 411, 412, 413], [410, 900, 412, 411], [411, 411, 412, 412])]
        median, fastest, mark = placement_scan.summarize(samples)
        self.assertEqual(mark, "?")
        self.assertAlmostEqual(median, 4.115)
        median, fastest, mark = placement_scan.summarize(samples, "chunk_median")
        self.assertEqual(mark, "")
        self.assertAlmostEqual(median, 4.115)
        self.assertAlmostEqual(fastest, 4.115)


class Files(unittest.TestCase):
    """What a scan leaves in its work directory, and what --discard-binaries deletes."""

    def test_the_files_of_the_placements_are_counted_and_deleted(self):
        with tempfile.TemporaryDirectory() as parent:
            work = os.path.join(parent, "placement-scan")
            os.makedirs(work)
            for pad in (0, 64):
                for path, size in zip(placement_scan.placement_files(work, pad), (1000, 10, 100)):
                    with open(path, "wb") as file:
                        file.write(b"\0" * size)
            self.assertEqual(sorted(os.listdir(work)), [
                "bench_predicates.pad0", "bench_predicates.pad64",
                "padding_0.o", "padding_0.s", "padding_64.o", "padding_64.s"])
            self.assertEqual(placement_scan.left_behind(work, [0, 64]), (6, 2220))
            # A placement that was never linked counts nothing.
            self.assertEqual(placement_scan.left_behind(work, [0, 128]), (3, 1110))
            # Somebody else's file stays, and the directory with it.
            other = os.path.join(work, "result.json")
            with open(other, "w") as file:
                file.write("{}\n")
            placement_scan.discard(work, [0])
            self.assertEqual(sorted(os.listdir(work)), [
                "bench_predicates.pad64", "padding_64.o", "padding_64.s", "result.json"])
            os.unlink(other)
            # The last placement gone: the directory goes too.
            placement_scan.discard(work, [0, 64])
            self.assertFalse(os.path.exists(work))


class Smoke(unittest.TestCase):
    """The tool on a real build (ctest: bench.placement_scan_smoke). No timing is judged.

        test_placement_scan.py --smoke BUILD_DIR WORK_DIR

    The tool links three placements of the library of BUILD_DIR, with 0, 512
    and 4096 bytes of padding, and runs each once at a tiny scale. (512 and
    not less: with clang on arm64 two functions of the library are aligned
    to 512 bytes, and the linker then rounds the library's address up to a
    multiple of 512. A smaller padding moves the library by 512 bytes or,
    where it fits into the gap in front of it, not at all.) The tool
    has its own check that the padding moved the code (check_moved); this
    test does not rely on it. It reads the addresses out of the file the
    tool writes: a scan in which every row is the same placement must fail
    here, whatever the tool says about itself.
    """
    build_dir = None  # set by --smoke
    work_dir = None
    PADS = [0, 512, 4096]

    def scan(self, *options):
        """Run the tool on PADS; return (exit status, what it printed, its JSON or None)."""
        result_file = os.path.join(self.work_dir, "scan.json")
        if os.path.exists(result_file):
            os.unlink(result_file)
        tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "placement_scan.py")
        process = subprocess.run(
            [sys.executable, tool, "--build-dir", self.build_dir,
             "--pads", ",".join(str(pad) for pad in self.PADS), "--rounds", "1",
             "--scale", "0.002", "--work-dir", os.path.join(self.work_dir, "placements"),
             "--json", result_file, *options],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(process.stdout, flush=True)
        result = None
        if os.path.exists(result_file):
            with open(result_file) as file:
                result = json.load(file)
        return process.returncode, process.stdout, result

    def test_three_placements_of_this_build(self):
        os.makedirs(self.work_dir, exist_ok=True)
        placements_dir = os.path.join(self.work_dir, "placements")
        status, output, result = self.scan()
        self.assertEqual(status, 0, "the scan failed")
        self.assertIsNotNone(result, "the scan wrote no result file")

        # --- Three placements, and the code somewhere else in each
        placements = result["placements"]
        self.assertEqual([placement["pad"] for placement in placements], self.PADS)
        entries = [placement["addresses"]["shewchuk_orient2d"] for placement in placements]
        print("entries of shewchuk_orient2d:", " ".join(f"{entry:#x}" for entry in entries))
        self.assertLess(entries[0], entries[1],
                        f"512 bytes of padding did not move shewchuk_orient2d ({entries[0]:#x} "
                        f"with no padding, {entries[1]:#x} with 512 bytes): the scan scanned "
                        "nothing")
        self.assertLessEqual(entries[1] - entries[0], placement_scan.MAX_ALIGNMENT)
        # 4096 is a multiple of every alignment the code can have, so the
        # code moves by exactly that much.
        self.assertEqual(entries[2] - entries[0], 4096,
                         f"4096 bytes of padding moved shewchuk_orient2d by {entries[2] - entries[0]} "
                         "bytes: the padding does not stand in front of the library")

        # --- Every placement ran, once, on the default workloads
        workloads = ["orient2d/" + name for name in ("uniform", "stage_A0", "stage_A", "mix_easy")]
        for placement in placements:
            self.assertEqual(sorted(placement["samples"]), sorted(workloads))
            for name in workloads:
                self.assertEqual(len(placement["samples"][name]), 1)
                self.assertEqual(sorted(placement["samples"][name][0]),
                                 ["chunk_median", "chunks_kept", "valid", "value"])
        for pad in self.PADS:
            self.assertRegex(output, rf"(?m)^\| {pad} \| ", f"no row of padding {pad} in the table")

        # --- The binaries stay, and --discard-binaries deletes them
        for pad in self.PADS:
            for path in placement_scan.placement_files(placements_dir, pad):
                self.assertTrue(os.path.isfile(path), path)
        status, output, result = self.scan("--no-run", "--discard-binaries")
        self.assertEqual(status, 0, "the scan with --no-run --discard-binaries failed")
        self.assertEqual([placement["pad"] for placement in result["placements"]], self.PADS)
        self.assertFalse(os.path.exists(placements_dir),
                         "--discard-binaries left files in the work directory")

    def test_the_harness_moved_alone(self):
        """--where harness: the code of the harness moves by the padding, and the library
        keeps its place in a 4 KiB period (read in the file the tool wrote, and in the
        programs it linked)."""
        os.makedirs(self.work_dir, exist_ok=True)
        self.PADS = [0, 256, 2048]
        placements_dir = os.path.join(self.work_dir, "placements")
        self.addCleanup(placement_scan.discard, placements_dir, self.PADS)
        status, output, result = self.scan("--where", "harness", "--no-run")
        self.assertEqual(status, 0, "the scan failed")
        entries = [entry["addresses"]["shewchuk_orient2d"] for entry in result["placements"]]
        print("entries of shewchuk_orient2d:", " ".join(f"{entry:#x}" for entry in entries))
        self.assertEqual({entry % 4096 for entry in entries}, {entries[0] % 4096},
                         "the library moved in its 4 KiB period")
        # The harness did move: the function that hands out the timed loops (its name as
        # the compiler mangles it; not main(), which GCC keeps in a section of its own) lies
        # further on by the padding, in each program.
        moved = []
        for pad in self.PADS:
            binary = placement_scan.placement_files(placements_dir, pad)[0]
            listing = subprocess.run(["nm", binary], stdout=subprocess.PIPE, text=True).stdout
            addresses = [int(line.split()[0], 16) for line in listing.splitlines()
                         if len(line.split()) == 3 and line.split()[1] in "Tt"
                         and "10run_kernelE" in line.split()[2]]
            self.assertEqual(len(addresses), 1, "no run_kernel() in the program, or several")
            moved.append(addresses[0])
        # By its size, or by whole periods of 4 KiB more or less: GNU ld for arm64 puts
        # stubs of its own into the code (its fix for an erratum of the Cortex-A53), whose
        # blocks of 4 KiB come and go with the layout: one more was seen in a program with
        # padding, and two, and one less (the program without padding had a block that the
        # one with 256 bytes of padding had not: the code lay 3840 bytes further up). What
        # the scan needs is the place of the harness in a 4 KiB period, and that moves by
        # the padding.
        for pad, address in zip(self.PADS, moved):
            distance = address - moved[0]
            self.assertTrue((distance - pad) % 4096 == 0,
                            f"{pad} bytes of padding in front of the harness moved its code by "
                            f"{distance} bytes: not by the padding, and not by the padding and "
                            "whole periods of 4096 bytes")
        for pad in self.PADS:
            for path in placement_scan.counter_files(placements_dir, pad):
                self.assertTrue(os.path.isfile(path), path)

    def test_a_padding_that_moves_nothing_is_not_a_second_placement(self):
        """Four bytes of padding either move the library or fit into the gap in front of it
        (an aligned library: 64 bytes with GCC, 512 with clang on arm64). The tool must say
        which: a placement that is the program of padding 0 is named as that and not run."""
        os.makedirs(self.work_dir, exist_ok=True)
        self.PADS = [0, 4]
        status, output, result = self.scan("--discard-binaries")
        self.assertEqual(status, 0, "the scan failed")
        first, second = result["placements"]
        moved = (second["addresses"]["shewchuk_orient2d"]
                 != first["addresses"]["shewchuk_orient2d"])
        print("4 bytes of padding", "moved the library" if moved else "moved nothing")
        if moved:
            self.assertNotIn("same_program_as", second)
            self.assertTrue(second["samples"], "the second placement was not run")
            self.assertNotIn("NOTE:", output)
        else:
            self.assertEqual(second.get("same_program_as"), 0,
                             "two paddings gave the library the same address, and the tool "
                             "did not say that they are one placement")
            self.assertNotIn("samples", second, "the same program was run as a second placement")
            self.assertIn("NOTE: 1 placement, not 2: 1 of the 2 paddings", output)
            self.assertRegex(output, r"(?m)^\| 4 \| .*= padding 0 \|$")


def load_tests(loader, standard_tests, pattern):
    """Without --smoke: everything but the smoke test, which needs a build."""
    suite = unittest.TestSuite()
    for case in (Pads, LinkCommand, Arguments, Moved, SamePrograms, Cells, Files):
        suite.addTests(loader.loadTestsFromTestCase(case))
    return suite


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--smoke":
        Smoke.build_dir, Smoke.work_dir = (os.path.abspath(path) for path in sys.argv[2:])
        unittest.main(argv=[sys.argv[0], "Smoke"])
    else:
        unittest.main()
