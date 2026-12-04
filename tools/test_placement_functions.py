#!/usr/bin/env python3
"""Tests of tools/placement_functions.py. Standard library only.

    test_placement_functions.py                              ctest: bench.placement_functions_unit
    test_placement_functions.py --smoke BUILD_DIR WORK_DIR [COMPILER]
                                                             ctest: bench.placement_functions_smoke

Without arguments nothing is compiled, linked or measured: the assembly, the
symbol tables and the commands are made up (and the commands that
docs/benchmarking.md shows are read: class Page). With --smoke the tool moves
functions of a real build, and the test reads what it wrote (class Smoke);
COMPILER is the build's CMAKE_CXX_COMPILER_ID.
"""
import contextlib
import io
import json
import os
import shlex
import subprocess
import sys
import unittest

import benchlib
import placement_functions as tool

# The page that shows commands of the tool, and how it names the tool.
PAGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "benchmarking.md")
SCRIPT = "tools/placement_functions.py"


def commands_of_a_page(text, script=SCRIPT):
    """[[argument, ...]] of the commands of `script` that a Markdown page shows in its fenced
    blocks: a line that starts with the script's path, with the lines that a backslash at its
    end continues, without the script's path and without a comment behind the command."""
    commands, fenced, pending = [], False, None
    for line in text.splitlines():
        if line.startswith("```"):
            fenced, pending = not fenced, None
            continue
        if not fenced:
            continue
        if pending is not None:
            pending += " " + line
        elif line.startswith(script + " "):
            pending = line
        else:
            continue
        if pending.endswith("\\"):
            pending = pending[:-1]
            continue
        commands.append(shlex.split(pending, comments=True)[1:])
        pending = None
    return commands

# An assembly file as clang writes it for Mach-O: three functions, the second
# with a loop, and a constant behind the code.
ASSEMBLY = """\
\t.section\t__TEXT,__text,regular,pure_instructions
\t.globl\t_shewchuk_orient2d              ; -- Begin function shewchuk_orient2d
\t.p2align\t6
_shewchuk_orient2d:                     ; @shewchuk_orient2d
\t.cfi_startproc
; %bb.0:
\tldp\td0, d1, [x0]
\tret
\t.cfi_endproc
                                        ; -- End function
\t.p2align\t2                               ; -- Begin function _ZN1a3mulEv
__ZN1a3mulEv:                           ; @_ZN1a3mulEv
\t.cfi_startproc
; %bb.0:
\tmov\tx10, #0                         ; =0x0
LBB1_1:                                 ; =>This Inner Loop Header: Depth=1
\tldr\tx6, [x1, x10, lsl #3]
\tadd\tx10, x10, #1
\tcmp\tx10, #5
\tb.ne\tLBB1_1
; %bb.2:
\tret
\t.cfi_endproc
                                        ; -- End function
\t.globl\t_shewchuk_orient3d              ; -- Begin function shewchuk_orient3d
\t.p2align\t2
_shewchuk_orient3d:                     ; @shewchuk_orient3d
\t.cfi_startproc
\tret
\t.cfi_endproc
\t.section\t__TEXT,__literal8,8byte_literals
\t.p2align\t3, 0x0
lCPI0_0:
\t.quad\t0x3cb0000000000008
.subsections_via_symbols
"""
LINES = ASSEMBLY.splitlines(keepends=True)
# What `nm -n` says of its object: addresses in the object.
OBJECT = [(0x0, "_shewchuk_orient2d"), (0x8, "__ZN1a3mulEv"), (0x20, "_shewchuk_orient3d")]
NAMES = {"_shewchuk_orient2d": "_shewchuk_orient2d", "__ZN1a3mulEv": "a::mul()",
         "_shewchuk_orient3d": "_shewchuk_orient3d"}
LINK = ("/usr/bin/c++ -O3 -DNDEBUG -arch arm64 "
        "CMakeFiles/bench_predicates.dir/bench_predicates.cpp.o -o bench_predicates "
        "../tests/libshewchuk_test_support.a ../src/libshewchuk_predicates.a "
        "../tests/libshewchuk_predicates_hooked.a")


def program(slide, moved=None):
    """`nm` symbols of a program whose library lies `slide` behind the object's addresses;
    `moved` = {symbol: bytes it lies further on}. A second, test-only copy of the internal
    function lies elsewhere, as in the harness."""
    moved = moved or {}
    return ([(address + slide + moved.get(symbol, 0), symbol) for address, symbol in OBJECT]
            + [(0x9000, "__ZN1a3mulEv"), (0x100, "_main")])


class Commands(unittest.TestCase):
    FLAGS = ("# CMAKE generated file: DO NOT EDIT!\n\n# compile CXX with /usr/bin/clang++\n"
             "CXX_DEFINES = -DA=1\n\nCXX_INCLUDES = -I/src/include\n\n"
             "CXX_FLAGS = -O3 -DNDEBUG -std=c++20 -arch arm64 -Wall -fno-fast-math\n")
    RULES = ("src/CMakeFiles/shewchuk_predicates.dir/predicates.cpp.o: /src/src/predicates.cpp\n"
             "\tcd /build/src && /usr/bin/clang++ $(CXX_DEFINES) $(CXX_INCLUDES) $(CXX_FLAGS) "
             "-MD -MT src/x.o -MF x.o.d -o x.o -c /src/src/predicates.cpp\n")

    def test_the_compile_command_of_a_makefile_build(self):
        tokens = tool.compile_command_of_makefiles(self.FLAGS, self.RULES)
        self.assertEqual(tokens, ["/usr/bin/clang++", "-DA=1", "-I/src/include", "-O3", "-DNDEBUG",
                                  "-std=c++20", "-arch", "arm64", "-Wall", "-fno-fast-math",
                                  "-c", "/src/src/predicates.cpp"])

    def test_a_build_without_the_source_is_refused(self):
        with self.assertRaises(benchlib.BenchError):
            tool.compile_command_of_makefiles(self.FLAGS, "nothing\n")

    def test_assembly_instead_of_an_object_and_no_dependency_file(self):
        tokens = ["c++", "-O3", "-MD", "-MT", "x.o", "-MF", "x.o.d", "-o", "x.o", "-c", "p.cpp"]
        self.assertEqual(tool.assembly_command(tokens, "/work/p.s"),
                         ["c++", "-O3", "-S", "p.cpp", "-o", "/work/p.s"])
        with self.assertRaises(benchlib.BenchError):
            tool.assembly_command(["c++", "p.cpp"], "/work/p.s")

    def test_the_architecture(self):
        self.assertTrue(tool.is_arm64(["c++", "-arch", "arm64", "-c", "p.cpp"]))
        self.assertFalse(tool.is_arm64(["c++", "-arch", "x86_64", "-c", "p.cpp"]))
        self.assertTrue(tool.is_arm64(["c++", "--target=aarch64-linux-gnu"]))
        self.assertFalse(tool.is_arm64(["c++", "-m32"]))

    def test_the_library_is_exchanged_and_nothing_else(self):
        tokens = LINK.split()
        command = tool.link_command(tokens, "/work/p/libshewchuk_predicates.a", "/work/p/out")
        self.assertEqual(command[command.index("-o") + 1], "/work/p/out")
        at = command.index("/work/p/libshewchuk_predicates.a")
        self.assertEqual(command[at - 1], "../tests/libshewchuk_test_support.a")
        self.assertEqual(command[at + 1], "../tests/libshewchuk_predicates_hooked.a")
        command[at] = "../src/libshewchuk_predicates.a"
        command[command.index("/work/p/out")] = "bench_predicates"
        self.assertEqual(command, tokens)
        with self.assertRaises(benchlib.BenchError):
            tool.link_command(["c++", "a.o", "-o", "bench_predicates"], "/work/x.a", "/work/out")


class Functions(unittest.TestCase):
    def test_the_functions_of_a_symbol_table(self):
        listing = ("0000000000000008 t __ZN1a3mulEv\n0000000000000000 T _shewchuk_orient2d\n"
                   "0000000000000000 t ltmp0\n0000000000000030 s lCPI0_0\n"
                   "                 U _memset\n0000000000000020 T _shewchuk_orient3d\n"
                   "0000000000000040 t .Ltmp3\n")
        self.assertEqual(tool.parse_symbols(listing), OBJECT)

    def test_a_pattern_selects_one_function(self):
        self.assertEqual(tool.select("mul", OBJECT, NAMES), 1)
        self.assertEqual(tool.select("a::mul()", OBJECT, NAMES), 1)
        # The whole name wins over a part of another's.
        self.assertEqual(tool.select("shewchuk_orient3d", OBJECT, NAMES), 2)
        for pattern in ("shewchuk_orient", "nothing"):
            with self.assertRaises(benchlib.BenchError, msg=pattern):
                tool.select(pattern, OBJECT, NAMES)

    def test_the_labels_of_the_functions(self):
        labels = tool.label_lines(LINES, [symbol for _, symbol in OBJECT])
        self.assertTrue(LINES[labels["__ZN1a3mulEv"]].startswith("__ZN1a3mulEv:"))
        self.assertEqual(sorted(labels.values()), [3, 11, 26])
        with self.assertRaises(benchlib.BenchError):
            tool.label_lines(LINES, ["_missing"])
        with self.assertRaises(benchlib.BenchError):
            tool.label_lines(LINES + ["__ZN1a3mulEv:\n"], ["__ZN1a3mulEv"])

    def test_sizes_and_the_largest_alignment(self):
        self.assertEqual(tool.function_sizes(OBJECT, 0x24),
                         {"_shewchuk_orient2d": 8, "__ZN1a3mulEv": 24, "_shewchuk_orient3d": 4})
        self.assertEqual(tool.largest_alignment(LINES), 64)
        self.assertEqual(tool.largest_alignment(["\t.p2align\t9\n", "\t.align 2\n"]), 512)
        self.assertEqual(tool.largest_alignment(["\t.p2align 5,,15\n", "\t.align 16\n"]), 32)
        self.assertEqual(tool.largest_alignment(["\tret\n"]), 1)


class Padding(unittest.TestCase):
    def setUp(self):
        self.labels = tool.label_lines(LINES, [symbol for _, symbol in OBJECT])

    def padded(self, paddings, arm64=True):
        return "".join(tool.padded_assembly(LINES, self.labels, paddings, arm64))

    def test_the_padding_stands_in_front_of_the_alignment_of_the_function(self):
        text = self.padded({"__ZN1a3mulEv": 256})
        self.assertIn("                                        ; -- End function\n"
                      "\t.fill\t64, 4, 0xd503201f\n"
                      "\t.p2align\t2                               ; -- Begin function _ZN1a3mulEv\n"
                      "__ZN1a3mulEv:", text)
        self.assertEqual(text.count(".fill"), 1)
        self.assertEqual(text.replace("\t.fill\t64, 4, 0xd503201f\n", ""), ASSEMBLY)

    def test_in_front_of_a_global_function_it_stands_in_front_of_its_directives(self):
        text = self.padded({"_shewchuk_orient3d": 8})
        self.assertIn("\t.fill\t2, 4, 0xd503201f\n\t.globl\t_shewchuk_orient3d", text)

    def test_zeros_where_the_code_is_not_arm64(self):
        self.assertIn("\t.space\t64\n\t.p2align\t2", self.padded({"__ZN1a3mulEv": 64}, arm64=False))

    def test_no_padding_changes_nothing(self):
        self.assertEqual(self.padded({"__ZN1a3mulEv": 0}), ASSEMBLY)

    def test_a_padding_that_is_no_multiple_of_an_instruction_is_refused(self):
        with self.assertRaises(benchlib.BenchError):
            self.padded({"__ZN1a3mulEv": 6})

    def test_what_stands_in_front_of_which_function(self):
        self.assertEqual(tool.paddings_of(256, 1024, 1, None), {1: 256})
        self.assertEqual(tool.paddings_of(256, 1024, 1, 2), {1: 256, 2: 768})
        self.assertEqual(tool.paddings_of(0, 1024, 1, 2), {1: 0, 2: 0})
        self.assertEqual(tool.paddings_of(1024, 1024, 1, 2), {1: 1024, 2: 0})
        # With four bytes that --insert added to the function that moves.
        self.assertEqual(tool.paddings_of(256, 1024, 1, 2, growth=4), {1: 256, 2: 764})


class Inserts(unittest.TestCase):
    def setUp(self):
        self.labels = tool.label_lines(LINES, [symbol for _, symbol in OBJECT])
        self.sizes = tool.function_sizes(OBJECT, 0x24)

    def test_reading_the_option(self):
        self.assertEqual(tool.parse_insert("mul_out_of_line<5, 10>+0x38:nop"),
                         ("mul_out_of_line<5, 10>", 0x38, "nop"))
        self.assertEqual(tool.parse_insert("Int<5 + 10> mul+60: b .+256"),
                         ("Int<5 + 10> mul", 60, "b .+256"))
        for text in ("mul", "mul+0x38", "mul:nop", "mul+0x3:nop", "mul+0x38:"):
            with self.assertRaises(benchlib.BenchError, msg=text):
                tool.parse_insert(text)

    def test_an_instruction_in_front_of_the_one_at_an_offset(self):
        # +0x4 of the second function is the first instruction of its loop:
        # the new one stands behind the label of the loop.
        lines = tool.assembly_with_inserts(LINES, self.labels, [("__ZN1a3mulEv", 4, "nop")],
                                           self.sizes)
        self.assertIn("LBB1_1:                                 ; =>This Inner Loop Header: "
                      "Depth=1\n\tnop\n\tldr\tx6, [x1, x10, lsl #3]\n", "".join(lines))
        self.assertEqual(len(lines), len(LINES))  # the labels keep their places
        self.assertEqual("".join(lines).replace("\tnop\n", ""), ASSEMBLY)

    def test_several_at_one_place_stay_in_their_order(self):
        lines = tool.assembly_with_inserts(
            LINES, self.labels, [("__ZN1a3mulEv", 8, "b .+8"), ("__ZN1a3mulEv", 8, "nop")],
            self.sizes)
        self.assertIn("\tb .+8\n\tnop\n\tadd\tx10, x10, #1\n", "".join(lines))

    def test_an_offset_outside_the_function_is_refused(self):
        with self.assertRaises(benchlib.BenchError):
            tool.assembly_with_inserts(LINES, self.labels, [("__ZN1a3mulEv", 24, "nop")],
                                       self.sizes)

    def test_a_function_whose_lines_do_not_add_up_is_refused(self):
        # Eight bytes of data inside the function: counting instructions
        # would find another place than the offset means.
        sizes = dict(self.sizes, __ZN1a3mulEv=32)
        with self.assertRaises(benchlib.BenchError):
            tool.assembly_with_inserts(LINES, self.labels, [("__ZN1a3mulEv", 4, "nop")], sizes)

    def test_what_an_instruction_is(self):
        for line in ("\tldr\tx6, [x1, x10, lsl #3]\n", "\tret\n", "  b.ne LBB1_1 ; comment\n"):
            self.assertTrue(tool.is_instruction(line), line)
        for line in ("LBB1_1:  ; =>This Inner Loop Header\n", "\t.cfi_startproc\n", "; %bb.0:\n",
                     "\n", "__ZN1a3mulEv:\n", "# comment\n", "\t.p2align\t2\n"):
            self.assertFalse(tool.is_instruction(line), line)


class Addresses(unittest.TestCase):
    def test_where_the_functions_of_the_object_lie(self):
        addresses = tool.addresses_in_program(program(0x4000), OBJECT)
        self.assertEqual(addresses, {"_shewchuk_orient2d": 0x4000, "__ZN1a3mulEv": 0x4008,
                                     "_shewchuk_orient3d": 0x4020})

    def test_exported_functions_that_do_not_lie_as_in_the_object(self):
        # A linker that puts the two exported functions somewhere else
        # relative to each other did not keep the object together.
        with self.assertRaises(benchlib.BenchError):
            tool.addresses_in_program(program(0x4000, {"_shewchuk_orient3d": 64}), OBJECT)

    def test_a_function_that_is_not_in_place(self):
        moved = program(0x4000, {"__ZN1a3mulEv": 16})
        # Without a list it is left out (code of another section) ...
        self.assertEqual(sorted(tool.addresses_in_program(moved, OBJECT)),
                         ["_shewchuk_orient2d", "_shewchuk_orient3d"])
        # ... and where it is expected, that is an error.
        with self.assertRaises(benchlib.BenchError):
            tool.addresses_in_program(moved, OBJECT, only={"__ZN1a3mulEv", "_shewchuk_orient2d"})
        only = tool.addresses_in_program(program(0x4000), OBJECT, only={"__ZN1a3mulEv"})
        self.assertEqual(only, {"__ZN1a3mulEv": 0x4008})

    def test_an_object_without_an_exported_predicate(self):
        with self.assertRaises(benchlib.BenchError):
            tool.addresses_in_program(program(0x4000), [(0x8, "__ZN1a3mulEv")])


class Moved(unittest.TestCase):
    REFERENCE = {"_shewchuk_orient2d": 0x4000, "__ZN1a3mulEv": 0x4008, "_shewchuk_orient3d": 0x4020}

    def check(self, moves, first, until, pad, period=1024, **more):
        addresses = {symbol: address + moves.get(symbol, 0)
                     for symbol, address in self.REFERENCE.items()}
        tool.check_placement(self.REFERENCE, addresses, OBJECT, first, until, period, pad, **more)

    def test_everything_behind_the_padding_moves(self):
        self.check({"__ZN1a3mulEv": 256, "_shewchuk_orient3d": 256}, 1, None, 256)

    def test_one_function_moves_and_the_rest_keeps_its_place_modulo_the_period(self):
        self.check({"__ZN1a3mulEv": 256, "_shewchuk_orient3d": 1024}, 1, 2, 256)

    def test_what_is_refused(self):
        cases = [
            ({"_shewchuk_orient2d": 4, "__ZN1a3mulEv": 256, "_shewchuk_orient3d": 256}, 1, None, 256),
            ({"_shewchuk_orient3d": 256}, 1, None, 256),                       # the function stayed
            ({"__ZN1a3mulEv": 256, "_shewchuk_orient3d": 256}, 1, 2, 256),     # the rest moved along
            ({"__ZN1a3mulEv": 512, "_shewchuk_orient3d": 512}, 1, None, 256),  # by another amount
        ]
        for moves, first, until, pad in cases:
            with self.assertRaises(benchlib.BenchError, msg=str(moves)):
                self.check(moves, first, until, pad)

    def test_an_aligned_function_takes_up_a_part_of_the_padding(self):
        # 64 bytes of padding in front of a function aligned to 512 bytes
        # move it by 0 or by 512, and what stands behind it likewise.
        moves = {"__ZN1a3mulEv": 512, "_shewchuk_orient3d": 512}
        with self.assertRaises(benchlib.BenchError):
            self.check(moves, 1, None, 64)
        self.check(moves, 1, None, 64, slack=512)

    def test_bytes_that_an_insert_added(self):
        moves = {"__ZN1a3mulEv": 256, "_shewchuk_orient3d": 1024}
        self.check(moves, 1, 2, 256, growth={"__ZN1a3mulEv": 4})


class Page(unittest.TestCase):
    """The commands of the tool that docs/benchmarking.md shows. Here: that they are found
    and that the tool has their options. That they run on a build is the smoke test's."""

    def test_the_commands_of_a_page(self):
        text = ("Text with `tools/placement_functions.py --build-dir build --from prose`.\n"
                "```sh\n"
                "tools/placement_scan.py --build-dir build --pred all\n"
                "tools/placement_functions.py --build-dir build --only f --pads 0:8:4   # moved\n"
                "# a comment\n"
                "tools/placement_functions.py --build-dir build --only 'g<5, 10>' \\\n"
                "  --insert 'g<5, 10>+0x3c:nop'\n"
                "```\n"
                "tools/placement_functions.py --build-dir build --from outside\n")
        self.assertEqual(commands_of_a_page(text), [
            ["--build-dir", "build", "--only", "f", "--pads", "0:8:4"],
            ["--build-dir", "build", "--only", "g<5, 10>", "--insert", "g<5, 10>+0x3c:nop"]])

    def test_the_tool_has_the_options_of_the_commands_of_the_page(self):
        with open(PAGE) as file:
            commands = commands_of_a_page(file.read())
        self.assertGreaterEqual(len(commands), 5, "the page shows fewer commands of the tool "
                                "than it did: are they still found?")
        for arguments in commands:
            with contextlib.redirect_stderr(io.StringIO()) as complaint:
                try:
                    options = tool.parse_arguments(arguments)
                except SystemExit:
                    self.fail(f"{' '.join(arguments)}: {complaint.getvalue()}")
            self.assertEqual(options.build_dir, "build", arguments)


class Smoke(unittest.TestCase):
    """The tool on a real build (ctest: bench.placement_functions_smoke). No timing is judged.

        test_placement_functions.py --smoke BUILD_DIR WORK_DIR [COMPILER]

    The tool compiles the library of BUILD_DIR to assembly, requires that
    assembly to give the build's object, and links placements with padding
    in front of shewchuk_orient3d. The tool has checks of its own; this test
    does not rely on them: it reads the addresses out of the file the tool
    writes, and a scan in which nothing moved must fail here.
    """
    build_dir = None  # set by --smoke
    work_dir = None
    compiler = ""     # CMAKE_CXX_COMPILER_ID of the build, if the test was told

    def scan(self, *options):
        """Run the tool; return (exit status, what it printed, its JSON or None)."""
        result_file = os.path.join(self.work_dir, "scan.json")
        if os.path.exists(result_file):
            os.unlink(result_file)
        script = os.path.join(os.path.dirname(os.path.abspath(__file__)), "placement_functions.py")
        process = subprocess.run(
            [sys.executable, script, "--build-dir", self.build_dir,
             "--work-dir", os.path.join(self.work_dir, "placements"), "--json", result_file,
             *options],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(process.stdout, flush=True)
        result = None
        if os.path.exists(result_file):
            with open(result_file) as file:
                result = json.load(file)
        return process.returncode, process.stdout, result

    def test_functions_of_this_build(self):
        os.makedirs(self.work_dir, exist_ok=True)
        status, output, _ = self.scan("--list")
        self.assertEqual(status, 0, "--list failed")
        for name in ("shewchuk_orient2d", "shewchuk_orient3d", "shewchuk_insphere"):
            self.assertIn(name, output)

        # --- Everything from shewchuk_orient3d on moves, and it ran
        status, output, result = self.scan(
            "--from", "shewchuk_orient3d", "--show", "shewchuk_insphere", "--pads", "0,64,4096",
            "--rounds", "1", "--scale", "0.002", "--workload", "uniform")
        self.assertEqual(status, 0, "the scan failed")
        self.assertIsNotNone(result, "the scan wrote no result file")
        placements = result["placements"]
        self.assertEqual([placement["pad"] for placement in placements], [0, 64, 4096])
        entries = [placement["address"] for placement in placements]
        print("entries of shewchuk_orient3d:", " ".join(f"{entry:#x}" for entry in entries))
        self.assertLess(entries[0], entries[1], "64 bytes of padding did not move the function: "
                        "the scan scanned nothing")
        self.assertEqual(entries[2] - entries[0], 4096)
        behind = [next(address for name, address in placement["entries"].items()
                       if "shewchuk_insphere" in name) for placement in placements]
        self.assertEqual(behind[2] - behind[0], 4096, "the code behind the function did not "
                         "move along")
        for placement in placements:
            self.assertEqual(sorted(placement["samples"]), ["orient3d/uniform"])
            self.assertEqual(len(placement["samples"]["orient3d/uniform"]), 1)
        for pad in (0, 64, 4096):
            self.assertRegex(output, rf"(?m)^\| {pad} \| ", f"no row of padding {pad} in the table")

        # --- One function moves, and what stands behind it keeps its place
        # modulo the period; nothing is measured, and the placements go.
        status, output, result = self.scan(
            "--only", "shewchuk_orient3d", "--pads", "0,256", "--no-run", "--discard-binaries")
        self.assertEqual(status, 0, "the scan with --only failed")
        first, second = result["placements"]
        self.assertEqual(second["address"] - first["address"], 256)
        self.assertEqual(second["until_address"] - first["until_address"], 1024)
        self.assertIsNotNone(result["until"])
        self.assertEqual(first["samples"], {})

    def test_a_padding_that_moves_nothing_is_not_a_second_placement(self):
        """Four bytes of padding in front of a function either move it or fit into the gap
        that its alignment leaves in front of it (with clang on arm64 the product by ten limbs
        is aligned to 512 bytes). The tool must say which: a placement that is the program of
        padding 0 is named as that."""
        os.makedirs(self.work_dir, exist_ok=True)
        status, output, _ = self.scan("--list")
        self.assertEqual(status, 0, "--list failed")
        # The product, by its symbol (the list has the readable name where
        # there is a c++filt). A build in which that selects no function, or
        # more than one (a compiler's clones of it): any other function.
        product = "mul_out_of_lineILi5ELi10E"
        listed = [line for line in output.splitlines()
                  if product in line or "mul_out_of_line<5, 10>" in line]
        function = product if len(listed) == 1 else "shewchuk_orient3d"
        status, output, result = self.scan(
            "--from", function, "--pads", "0,4", "--no-run", "--discard-binaries")
        self.assertEqual(status, 0, "the scan failed")
        first, second = result["placements"]
        # The padding stands in front of the function: where the function
        # stayed, everything behind it stayed, and nothing in front moves.
        moved = second["address"] != first["address"]
        print(f"4 bytes of padding in front of {function}",
              "moved it" if moved else "moved nothing")
        if moved:
            self.assertIsNone(second["same_program_as"])
            self.assertNotIn("NOTE:", output)
            self.assertNotIn("The same program", output)
        else:
            self.assertEqual(second["same_program_as"], 0,
                             "two paddings gave every function of the library the same "
                             "address, and the tool did not say that they are one placement")
            self.assertIn("NOTE: 1 placement, not 2: 1 of the 2 paddings", output)
            self.assertIn("The same program: padding 4 = padding 0", output)
        self.assertIsNone(first["same_program_as"])

    def test_the_commands_of_the_page_run_on_this_build(self):
        """docs/benchmarking.md shows commands of the tool. Each must make its placements on
        this build (with --no-run: nothing is measured), so that a change of the library that
        a command of the page does not survive, as when two products were aligned to 512
        bytes, fails here. A command with --insert is for clang's code for arm64, as the page
        says (GCC pads between its functions, which takes up a part of what is inserted): it
        is run where the test is told that the compiler is a clang, and named elsewhere."""
        os.makedirs(self.work_dir, exist_ok=True)
        with open(PAGE) as file:
            commands = commands_of_a_page(file.read())
        self.assertGreaterEqual(len(commands), 5, "the page shows fewer commands of the tool "
                                "than it did: are they still found?")
        ran = []
        for arguments in commands:
            at = arguments.index("--build-dir")
            arguments = arguments[:at] + arguments[at + 2:]
            shown = SCRIPT + " " + " ".join(shlex.quote(argument) for argument in arguments)
            if arguments in ran:
                continue  # the page shows it twice
            if "--insert" in arguments and "Clang" not in self.compiler:
                print(f"--- NOT RUN, a command for clang's code (this build: "
                      f"{self.compiler or 'the test was not told'}): {shown}", flush=True)
                continue
            print(f"--- the page's command: {shown}", flush=True)
            status, _, _ = self.scan(*arguments, "--no-run", "--discard-binaries")
            self.assertEqual(status, 0, "a command of docs/benchmarking.md does not run on this "
                             f"build: {shown}")
            ran.append(arguments)
        self.assertGreaterEqual(len(ran), 4)


def load_tests(loader, standard_tests, pattern):
    """Without --smoke: everything but the smoke test, which needs a build."""
    suite = unittest.TestSuite()
    for case in (Commands, Functions, Padding, Inserts, Addresses, Moved, Page):
        suite.addTests(loader.loadTestsFromTestCase(case))
    return suite


if __name__ == "__main__":
    if len(sys.argv) in (4, 5) and sys.argv[1] == "--smoke":
        Smoke.build_dir, Smoke.work_dir = (os.path.abspath(path) for path in sys.argv[2:4])
        Smoke.compiler = sys.argv[4] if len(sys.argv) == 5 else ""
        unittest.main(argv=[sys.argv[0], "Smoke"])
    else:
        unittest.main()
