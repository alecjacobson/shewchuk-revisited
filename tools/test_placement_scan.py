#!/usr/bin/env python3
"""Unit tests of tools/placement_scan.py (ctest: bench.placement_scan_unit).

Nothing is linked or measured here: the link commands are made up. What the
tool does with a real build is the test bench.placement_scan_smoke.
Standard library only.
"""
import os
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


if __name__ == "__main__":
    unittest.main()
