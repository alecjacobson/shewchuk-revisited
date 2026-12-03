#!/usr/bin/env python3
"""Tests of tools/budgets.py. Standard library only.

    test_budgets.py                      ctest: budgets.tool
    test_budgets.py --control MANIFEST   ctest: negative_control.budgets

Without arguments nothing is compiled or measured: the stack-usage records,
the assembly, the archives and the measurements are made up, and the rules of
the gate are applied to them.

With --control the tool measures a library in miniature that the build has
compiled with the flags of the shipped library (tests/budgets/control.cpp),
whose frames, calls and symbols are known by construction. The measurement
must find them: the planted frame, the function that takes nothing from the
stack, the chain below the entry, and the three things that make a chain
meaningless (a call through a pointer, an address taken, recursion). Then the
gate is run on the measured numbers against budgets that fit, that are too
small, that are too large and that name other symbols, and must pass the
first and fail the others. So every leg shows that the measuring code reads
this compiler's output, and that the gate can fail.
"""
import contextlib
import copy
import io
import json
import os
import re
import struct
import sys
import tempfile
import unittest

import budgets

POLICY = {"code": {"percent": 2, "at_least_bytes": 64},
          "frame": {"percent": 2, "at_least_bytes": 16}}
HEADER = {language: {"lines": 15, "bytes": 827, "names": ["f"], "macros": ["M"]}
          for language in ("c", "cxx")}


def configuration(key="gcc-15/linux-x86-64/baseline", version="15.2.0", build_type="Release",
                  sanitize=""):
    family = re.sub(r"-\d+$", "", key.split("/")[0])
    system, arch = key.split("/")[1].split("-", 1)
    return {"key": key, "family": family, "version": version, "system": system, "arch": arch,
            "isa": key.split("/")[2], "build_type": build_type, "flags": "-O3 -DNDEBUG",
            "sanitize": sanitize}


def measurement(code=100000, entry=48, chain=5000, largest=4000, **changes):
    made = {"schema": 1, "configuration": configuration(), "gated": True,
            "not_gated_reason": None,
            "objects": {"predicates": {"code": code, "read_only": 16, "unwind": 0, "data": 0,
                                       "zero": 0}},
            "code": {"predicates": code, "total": code},
            "exported": ["shewchuk_f"], "exported_data": [], "undefined": ["memset"],
            "frames": {"available": True, "source": "made up", "functions": 3, "edges": 2,
                       "indirect_jumps": 0, "external": ["memset"], "notes": [], "problems": [],
                       "largest": {"function": "inner", "bytes": largest},
                       "entry": {"shewchuk_f": entry},
                       "chain": {"shewchuk_f": {"bytes": chain, "path": [["shewchuk_f", entry],
                                                                         ["inner", largest]]}}},
            "header": copy.deepcopy(HEADER)}
    made.update(changes)
    return made


def recorded(made, notes=()):
    """A budget file with the entry `record` writes for a measurement."""
    file = {"schema": 1, "policy": POLICY, "notes": list(notes), "exported": made["exported"],
            "header": copy.deepcopy(made["header"]), "configurations": {}}
    file["configurations"][made["configuration"]["key"]] = budgets.entry_of(file, made)
    return file


class Records(unittest.TestCase):
    def test_clang_stack_usage(self):
        text = ("/src/predicates.cpp:2820:shewchuk_insphere\t213952\tstatic\n"
                "/src/integer_stage.h:662:_ZN8shewchuk6detail9mul_limbsEPyPKyiS5_i\t64\tstatic\n"
                "/src/a.cpp:3:with_alloca\t32\tdynamic\n")
        self.assertEqual(budgets.parse_stack_usage(text), {
            "shewchuk_insphere": (213952, "static"),
            "_ZN8shewchuk6detail9mul_limbsEPyPKyiS5_i": (64, "static"),
            "with_alloca": (32, "dynamic")})

    def test_two_records_for_one_symbol_are_refused(self):
        with self.assertRaises(budgets.Problem):
            budgets.parse_stack_usage("a.c:1:f\t8\tstatic\na.c:9:f\t16\tstatic\n")

    def test_gcc_callgraph_info(self):
        text = "\n".join([
            'graph: { title: "/src/predicates.cpp"',
            'node: { title: "/src/predicates.cpp:_ZN12_GLOBAL__N_1L3bigEi" label: '
            '"int {anonymous}::big(int)\\n/src/predicates.cpp:36:22\\n100016 bytes (static)" }',
            'node: { title: "memset" label: "void* __builtin_memset(void*, int, long unsigned '
            'int)\\n<built-in>" shape : ellipse }',
            'node: { title: "shewchuk_entry" label: "int shewchuk_entry(int)\\n'
            '/src/predicates.cpp:59:16\\n16 bytes (static)" }',
            'edge: { sourcename: "shewchuk_entry" targetname: '
            '"/src/predicates.cpp:_ZN12_GLOBAL__N_1L3bigEi" label: "/src/predicates.cpp:59:65" }',
            'edge: { sourcename: "/src/predicates.cpp:_ZN12_GLOBAL__N_1L3bigEi" targetname: '
            '"memset" }', "}"])
        frames, edges = budgets.parse_callgraph_info(text)
        self.assertEqual(frames, {"_ZN12_GLOBAL__N_1L3bigEi": (100016, "static"),
                                  "shewchuk_entry": (16, "static")})
        self.assertEqual(edges, {("shewchuk_entry", "_ZN12_GLOBAL__N_1L3bigEi"),
                                 ("_ZN12_GLOBAL__N_1L3bigEi", "memset")})

    def test_the_unlikely_part_is_the_function(self):
        self.assertEqual(budgets.without_cold_suffix("f.cold"), "f")
        self.assertEqual(budgets.without_cold_suffix("f.cold.3"), "f")
        self.assertEqual(budgets.without_cold_suffix("f.constprop.0"), "f.constprop.0")

    def test_the_return_address_clang_leaves_out(self):
        self.assertEqual(budgets.return_address_bytes("clang", "x86-64"), 8)
        self.assertEqual(budgets.return_address_bytes("apple-clang", "x86-32"), 4)
        self.assertEqual(budgets.return_address_bytes("clang", "arm64"), 0)
        self.assertEqual(budgets.return_address_bytes("gcc", "x86-64"), 0)


ARM_MACHO = """
	.section	__TEXT,__text,regular,pure_instructions
	.globl	_entry                          ; -- Begin function entry
_entry:                                 ; @entry
	stp	x29, x30, [sp, #-16]!
Lloh0:
	adrp	x16, ___chkstk_darwin@GOTPAGE
Lloh1:
	ldr	x16, [x16, ___chkstk_darwin@GOTPAGEOFF]
	blr	x16
	bl	__ZN12_GLOBAL__N_13bigEi
	b	__ZN12_GLOBAL__N_14tailEi       ; a tail call
__ZN12_GLOBAL__N_13bigEi:               ; @_ZN12_GLOBAL__N_13bigEi
	cbz	w0, LBB1_2
	bl	_bzero
LBB1_2:
	ret
__ZN12_GLOBAL__N_14tailEi:
	mov	x8, x1
	blr	x8                              ; nothing says what x8 holds
	adrp	x0, __ZN12_GLOBAL__N_13bigEi@PAGE
	ret
	.section	__DATA,__data
_table:
	.quad	__ZN12_GLOBAL__N_14tailEi
"""

X86_ELF = """
	.text
	.type	entry, @function
entry:
	pushq	%rbx
	call	_ZL3bigi
	leaq	_ZL5otheri(%rip), %rax
	jne	.L4
	popq	%rbx
	jmp	_ZL4taili@PLT
.L4:
	jmp	entry.cold
	.section	.text.unlikely
	.type	entry.cold, @function
entry.cold:
	call	memset@PLT
	call	*%rax
	jmp	.L4
	.text
_ZL3bigi:
	movq	puts@GOTPCREL(%rip), %rdx
	call	*%rdx
	jmp	*.L9(,%rax,8)
	ret
_ZL4taili:
	call	.L0$pb
	ret
_ZL5otheri:
	call	_ZL5otheri
	ret
"""


class Assembly(unittest.TestCase):
    def test_arm64_macho(self):
        functions = {"entry", "_ZN12_GLOBAL__N_13bigEi", "_ZN12_GLOBAL__N_14tailEi"}
        scan = budgets.scan_assembly(ARM_MACHO, "arm64", functions,
                                     {"__chkstk_darwin", "bzero"}, underscore=True)
        self.assertEqual(scan["seen"], functions)
        # The call through x16 is a call of the symbol loaded into it.
        self.assertEqual(scan["edges"]["entry"], {
            "__chkstk_darwin": "address", "_ZN12_GLOBAL__N_13bigEi": "call",
            "_ZN12_GLOBAL__N_14tailEi": "jump"})
        self.assertEqual(scan["edges"]["_ZN12_GLOBAL__N_13bigEi"], {"bzero": "call"})
        self.assertEqual(scan["indirect_calls"], [("_ZN12_GLOBAL__N_14tailEi", "blr x8")])
        self.assertEqual(sorted(set(scan["address_taken"])), [
            ("_ZN12_GLOBAL__N_14tailEi", "_ZN12_GLOBAL__N_13bigEi"),
            ("data", "_ZN12_GLOBAL__N_14tailEi")])

    def test_x86_elf(self):
        functions = {"entry", "_ZL3bigi", "_ZL4taili", "_ZL5otheri"}
        scan = budgets.scan_assembly(X86_ELF, "x86-64", functions, {"memset", "puts"},
                                     underscore=False)
        self.assertEqual(scan["seen"], functions)
        # The unlikely part belongs to entry, and the jumps between the two
        # parts are no calls.
        self.assertEqual(scan["edges"]["entry"], {
            "_ZL3bigi": "call", "_ZL5otheri": "address", "_ZL4taili": "jump", "memset": "call"})
        self.assertEqual(scan["indirect_calls"], [("entry", "call *%rax")])
        # A call through a register that holds a known symbol is that call;
        # a jump through a table is counted and names nothing.
        self.assertEqual(scan["edges"]["_ZL3bigi"], {"puts": "address"})
        self.assertEqual(scan["indirect_jumps"], 1)
        # A call of a local label (32-bit position-independent code) is no call.
        self.assertEqual(scan["edges"]["_ZL4taili"], {})
        self.assertEqual(scan["edges"]["_ZL5otheri"], {"_ZL5otheri": "call"})
        self.assertEqual(scan["address_taken"], [("entry", "_ZL5otheri")])


    JUMPS = """
entry:
	adrp	x9, lJTI0_0@PAGE
	add	x9, x9, lJTI0_0@PAGEOFF
	ldrb	w11, [x9, x8]
	add	x10, x10, x11, lsl #2
	br	x10
LBB0_2:
	ret
tail:
	cbz	x0, LBB1_2
	mov	x8, x0
	ldp	x29, x30, [sp], #16
	br	x8
LBB1_2:
	ret
"""

    def test_a_jump_through_a_register_is_a_table_or_a_tail_call(self):
        # clang names its jump tables: the jump in `entry` goes through one,
        # the one in `tail` is a tail call through a pointer.
        scan = budgets.scan_assembly(self.JUMPS, "arm64", {"entry", "tail"}, set(),
                                     underscore=False, tables_are_named=True)
        self.assertEqual(scan["indirect_jumps"], 1)
        self.assertEqual(scan["indirect_calls"], [("tail", "br x8")])
        # GCC's assembly does not say which is which: its record of calls does.
        scan = budgets.scan_assembly(self.JUMPS, "arm64", {"entry", "tail"}, set(),
                                     underscore=False)
        self.assertEqual(scan["indirect_jumps"], 2)
        self.assertEqual(scan["indirect_calls"], [])

    def test_the_table_jump_of_x86_with_control_flow_protection(self):
        text = "entry:\n\tleaq\t.L4(%rip), %rdx\n\tnotrack jmp\t*%rax\n\tret\n"
        scan = budgets.scan_assembly(text, "x86-64", {"entry"}, set(), underscore=False)
        self.assertEqual((scan["indirect_jumps"], scan["indirect_calls"]), (1, []))


class Chains(unittest.TestCase):
    FRAMES = {"a": 16, "b": 100, "c": 4000, "d": 8, "r": 8, "s": 8}

    def test_deepest_path(self):
        edges = {"a": {"b": "call", "c": "call", "memset": "call"}, "b": {"d": "call"},
                 "c": {}, "d": {}}
        chains, cycles = budgets.deepest_chains(self.FRAMES, edges, ["a", "b"])
        self.assertEqual(chains, {"a": (4016, ["a", "c"]), "b": (108, ["b", "d"])})
        self.assertEqual(cycles, [])

    def test_recursion_has_no_bound(self):
        edges = {"a": {"b": "call"}, "b": {}, "r": {"s": "call"}, "s": {"r": "jump"}}
        chains, cycles = budgets.deepest_chains(self.FRAMES, edges, ["a", "r"])
        self.assertEqual(chains, {"a": (116, ["a", "b"])})
        self.assertEqual(len(cycles), 1)
        self.assertIn("recursion: r -> s -> r", cycles[0])

    def test_a_function_that_calls_itself(self):
        chains, cycles = budgets.deepest_chains(self.FRAMES, {"a": {"a": "call"}}, ["a"])
        self.assertEqual(chains, {})
        self.assertIn("recursion: a -> a", cycles[0])


class Header(unittest.TestCase):
    def test_c(self):
        text = """
            double shewchuk_orient2d(const double *pa, const double *pb, const double *pc);
            int shewchuk_fp_environment(void);
            extern int counter, table[4];
            typedef unsigned long word; typedef int (*callback)(int);
            struct point { double x, y; }; enum color { red, green = 2, blue };
            static inline int twice(int x) { return 2 * x; }
            int (*signal_like(int number, void (*handler)(int)))(int);
            __attribute__((visibility("default"))) void attributed(void);
            _Static_assert(sizeof(int) == 4, "int");
        """
        self.assertEqual(budgets.global_names(text), sorted([
            "shewchuk_orient2d", "shewchuk_fp_environment", "counter", "table", "word",
            "callback", "point", "color", "red", "green", "blue", "twice", "signal_like",
            "attributed"]))

    def test_cxx(self):
        text = """
            extern "C" { double f(const double *p); int g(void); }
            extern "C" int h(void);
            namespace shewchuk { inline constexpr int hidden = 2;
              inline int also_hidden(int x) { return x; } }
            inline constexpr int visible = 2;
            using alias = int; template <class T> T pick(T a) { return a; }
            enum class kind : int { one, two };
        """
        self.assertEqual(budgets.global_names(text), sorted([
            "f", "g", "h", "shewchuk", "visible", "alias", "pick", "kind", "one", "two"]))

    def test_what_it_cannot_read_is_an_error(self):
        with self.assertRaises(budgets.Problem):
            budgets.global_names("int (void);")

    def test_lines_and_macros(self):
        lines = budgets.normalized('# 1 "x.h"\n\n  int   f(void);\t\n\n#pragma once\nint g;\n')
        self.assertEqual(lines, ["int f(void);", "int g;"])
        self.assertEqual(budgets.defined_macros("#define A 1\n # define B(x) x\nint C;\n"),
                         {"A", "B"})


def archive(members, style):
    """A static library in memory, with the member names as a toolchain writes them."""
    data, names = b"!<arch>\n", b""
    if style == "gnu":
        for name, _ in members:
            names += name.encode() + b"/\n"
        data += b"/               0           0     0     0       4         `\n\0\0\0\0"
        data += b"//".ljust(48) + str(len(names)).encode().ljust(10) + b"`\n" + names
        data += b"\n" * (len(names) & 1)
    offset = 0
    for name, body in members:
        if style == "bsd":
            padded = name.encode() + b"\0" * (4 - len(name) % 4)
            header = f"#1/{len(padded)}".encode().ljust(48) + \
                str(len(padded) + len(body)).encode().ljust(10) + b"`\n"
            data += header + padded + body + b"\n" * ((len(padded) + len(body)) & 1)
        else:
            header = f"/{offset}".encode().ljust(48) + str(len(body)).encode().ljust(10) + b"`\n"
            offset += len(name) + 2
            data += header + body + b"\n" * (len(body) & 1)
    return data


class Objects(unittest.TestCase):
    def test_archive_members(self):
        members = [("predicates.cpp.o", b"abc"), ("fp_environment.cpp.o", b"defg")]
        for style in ("gnu", "bsd"):
            data = archive(members, style)
            if style == "bsd":
                data = data[:8] + b"__.SYMDEF SORTED".ljust(48) + b"4".ljust(10) + b"`\nxxxx" + \
                    data[8:]
            self.assertEqual(budgets.archive_members(data), members, style)
        self.assertEqual(budgets.stem_of("a/b/predicates.cpp.o"), "predicates")
        self.assertEqual(budgets.stem_of("x.dir\\Release\\fp_environment.obj"), "fp_environment")

    def test_not_an_archive(self):
        with self.assertRaises(budgets.Problem):
            budgets.archive_members(b"!<thin>\n")
        with self.assertRaises(budgets.Problem):
            budgets.archive_members(b"\x7fELF....")

    def test_unwind_information(self):
        # A prologue that pushes two registers and allocates 0x34628 bytes
        # (the large form with a 32-bit size), and one that allocates 40.
        large = bytes([1, 11, 5, 0, 11, 0x11]) + struct.pack("<I", 0x34628) + bytes([4, 0x70,
                                                                                   2, 0x30])
        self.assertEqual(budgets.unwind_frame(large, 0), 0x34628 + 16)
        small = bytes([1, 4, 1, 0, 4, 0x42])
        self.assertEqual(budgets.unwind_frame(small, 0), 40)
        # The large form with the size in units of 8 bytes, and a saved register.
        scaled = bytes([1, 9, 4, 0, 9, 0x01]) + struct.pack("<H", 100) + \
            bytes([5, 0x34]) + struct.pack("<H", 3)
        self.assertEqual(budgets.unwind_frame(scaled, 0), 800)


class Gate(unittest.TestCase):
    def verdict(self, file, made, required=False):
        verdict, lines = budgets.judge(file, made, required)
        return verdict, "\n".join(lines)

    def test_the_recorded_numbers_pass(self):
        made = measurement()
        verdict, text = self.verdict(recorded(made), made)
        self.assertEqual(verdict, "passed", text)

    def test_tolerance(self):
        self.assertEqual(budgets.window(POLICY, "code.total", 100000), (98000, 102000))
        self.assertEqual(budgets.window(POLICY, "code.fp_environment", 76), (12, 140))
        self.assertEqual(budgets.window(POLICY, "frame.entry.f", 0), (0, 16))
        self.assertEqual(budgets.window(POLICY, "frame.largest", 213952), (209672, 218232))

    def test_inside_the_tolerance_passes_and_outside_fails(self):
        file = recorded(measurement())
        for code, expected in ((102000, "passed"), (102001, "failed"), (98000, "passed"),
                               (97999, "failed")):
            verdict, text = self.verdict(file, measurement(code=code))
            self.assertEqual(verdict, expected, text)
        verdict, text = self.verdict(file, measurement(code=102001))
        self.assertIn("code.total is 102,001, over its budget of 102,000", text)
        verdict, text = self.verdict(file, measurement(code=97999))
        self.assertIn("below the floor of 98,000", text)
        self.assertIn("the budget has to follow", text)

    def test_a_frame_that_appears(self):
        file = recorded(measurement(entry=0, chain=4000))
        verdict, text = self.verdict(file, measurement(entry=213952, chain=217952,
                                                       largest=213952))
        self.assertEqual(verdict, "failed")
        self.assertIn("frame.entry.shewchuk_f is 213,952, over its budget of 16", text)
        self.assertIn("frame.largest is 213,952", text)

    def test_exported_functions_must_be_the_recorded_ones(self):
        file = recorded(measurement())
        more = measurement(exported=["shewchuk_f", "shewchuk_new"])
        more["frames"]["entry"]["shewchuk_new"] = 0
        more["frames"]["chain"]["shewchuk_new"] = {"bytes": 0, "path": [["shewchuk_new", 0]]}
        verdict, text = self.verdict(file, more)
        self.assertEqual(verdict, "failed")
        self.assertIn("new: shewchuk_new", text)
        self.assertIn("frame.entry.shewchuk_new has no budget", text)
        verdict, text = self.verdict(file, measurement(exported=[]))
        self.assertIn("gone: shewchuk_f", text)
        verdict, text = self.verdict(file, measurement(exported_data=["table"]))
        self.assertEqual(verdict, "failed")
        self.assertIn("external objects the archive defines are not the recorded ones: table, "
                      "recorded none", text)
        # An object that the compiler's own headers define is recorded with the entry.
        with_object = measurement(exported_data=["_Avx2WmemEnabledWeakValue"])
        self.assertEqual(self.verdict(recorded(with_object), with_object)[0], "passed")
        verdict, text = self.verdict(recorded(with_object), measurement())
        self.assertIn("none, recorded _Avx2WmemEnabledWeakValue", text)

    def test_header(self):
        file = recorded(measurement())
        made = measurement()
        made["header"]["cxx"]["lines"] = 52
        made["header"]["c"]["macros"] = ["M", "min"]
        verdict, text = self.verdict(file, made)
        self.assertEqual(verdict, "failed")
        self.assertIn("the header as C++: lines 52, recorded 15", text)
        self.assertIn("the header as C: macros are not the recorded ones; 1 new (min); 0 gone",
                      text)
        # A compiler that cannot list macros is not held to the list.
        made = measurement()
        made["header"]["c"]["macros"] = made["header"]["cxx"]["macros"] = None
        self.assertEqual(self.verdict(file, made)[0], "passed")

    def test_findings_that_make_a_chain_meaningless_fail(self):
        made = measurement()
        file = recorded(made)
        made["frames"]["problems"] = ["predicates: a call through a pointer in f (blr x8)"]
        verdict, text = self.verdict(file, made)
        self.assertEqual(verdict, "failed")
        self.assertIn("a call through a pointer in f", text)

    def test_frames_that_were_recorded_must_be_measured(self):
        file = recorded(measurement())
        made = measurement(frames={"available": False, "reason": "no option"})
        verdict, text = self.verdict(file, made)
        self.assertEqual(verdict, "failed")
        self.assertIn("frame.largest has a budget and was not measured", text)

    def test_builds_that_are_not_gated_are_skipped(self):
        file = recorded(measurement())
        for changed in (configuration(build_type="Debug"), configuration(build_type="RelWithDebInfo"),
                        configuration(sanitize="address,undefined")):
            made = measurement(code=999999, configuration=changed)
            made["not_gated_reason"] = budgets.not_gated_reason(changed)
            made["gated"] = made["not_gated_reason"] is None
            self.assertFalse(made["gated"])
            verdict, text = self.verdict(file, made, required=True)
            self.assertEqual(verdict, "skipped", text)
            self.assertIn("NOT GATED", text)

    def test_a_configuration_without_an_entry(self):
        file = recorded(measurement())
        other = measurement(configuration=configuration("gcc-16/linux-x86-64/baseline", "16.1.0"))
        verdict, text = self.verdict(file, other)
        self.assertEqual(verdict, "skipped")
        # The message says that this is what a compiler update looks like.
        self.assertIn("One is recorded for gcc-15/linux-x86-64/baseline", text)
        self.assertIn("If the compiler of this machine or of the hosted image was updated", text)
        verdict, text = self.verdict(file, other, required=True)
        self.assertEqual(verdict, "failed")
        unknown = measurement(configuration=configuration("clang-21/linux-arm64/baseline", "21.1"))
        verdict, text = self.verdict(file, unknown)
        self.assertEqual(verdict, "skipped")
        self.assertNotIn("One is recorded", text)

    def test_another_version_of_the_recorded_compiler_is_named(self):
        file = recorded(measurement())
        made = measurement(code=110000, configuration=configuration(version="15.3.0"))
        verdict, text = self.verdict(file, made)
        self.assertEqual(verdict, "failed")
        self.assertIn("this compiler is version 15.3.0", text)
        self.assertIn("A compiler update alone can move these numbers", text)
        verdict, text = self.verdict(file, measurement(code=110000))
        self.assertNotIn("A compiler update alone", text)

    def test_notes_are_printed_where_they_apply(self):
        note = {"mark": "89", "metric": "frame.entry.shewchuk_f", "at_least": 100000,
                "text": "not accepted"}
        made = measurement(entry=213952, chain=217952, largest=213952)
        verdict, text = self.verdict(recorded(made, [note]), made)
        self.assertEqual(verdict, "passed")
        self.assertIn("[89] not accepted", text)
        small = measurement()
        self.assertNotIn("[89]", self.verdict(recorded(small, [note]), small)[1])

    def test_a_file_that_record_cannot_have_written(self):
        note = {"mark": "89", "metric": "frame.entry.shewchuk_f", "at_least": 100000,
                "text": "not accepted"}
        file = recorded(measurement(), [note])
        self.assertEqual(len(budgets.consistency_problems(file)), 1)   # the note is stale
        file["notes"] = []
        self.assertEqual(budgets.consistency_problems(file), [])
        key = next(iter(file["configurations"]))
        file["configurations"][key]["metrics"]["code.total"]["budget"] += 50000
        problems = budgets.consistency_problems(file)
        self.assertEqual(len(problems), 1)
        self.assertIn("floor and budget of code.total", problems[0])


class Record(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.file = os.path.join(self.directory.name, "budgets.json")
        budgets.save_budgets(recorded(measurement()), self.file)

    def tearDown(self):
        self.directory.cleanup()

    def record(self, *made, extra=()):
        paths = []
        for index, one in enumerate(made):
            paths.append(os.path.join(self.directory.name, f"measurement-{index}.json"))
            with open(paths[-1], "w") as file:
                json.dump(one, file)
        with contextlib.redirect_stdout(io.StringIO()) as self.printed:
            status = budgets.main(["record", "--budgets", self.file, *paths, *extra])
        return status, budgets.load_budgets(self.file)

    def test_record_rewrites_the_entry(self):
        status, file = self.record(measurement(code=120000))
        self.assertEqual(status, 0)
        self.assertEqual(file["configurations"]["gcc-15/linux-x86-64/baseline"]["metrics"]
                         ["code.total"], {"recorded": 120000, "floor": 117600, "budget": 122400})
        self.assertEqual(budgets.judge(file, measurement(code=120000), True)[0], "passed")

    def test_what_is_not_recorded(self):
        debug = measurement(code=1, configuration=configuration(build_type="Debug"),
                            gated=False, not_gated_reason="the build type is 'Debug'")
        finding = measurement(code=2)
        finding["frames"]["problems"] = ["recursion: a -> a"]
        other_symbols = measurement(code=3, exported=["shewchuk_f", "shewchuk_g"])
        status, file = self.record(debug, finding, other_symbols)
        self.assertEqual(status, 1)
        self.assertEqual(file["configurations"]["gcc-15/linux-x86-64/baseline"]["metrics"]
                         ["code.total"]["recorded"], 100000)

    def test_two_legs_of_one_configuration_must_agree(self):
        status, file = self.record(measurement(code=120000), measurement(code=120000))
        self.assertEqual(status, 0)
        status, file = self.record(measurement(code=120000), measurement(code=120004))
        self.assertEqual(status, 1)
        self.assertIn("two legs with one configuration must measure the same",
                      self.printed.getvalue())

    def test_a_new_configuration_and_a_dropped_one(self):
        new = measurement(configuration=configuration("clang-21/linux-arm64/baseline", "21.1.0"))
        status, file = self.record(new, extra=["--drop", "gcc-15/linux-x86-64/baseline"])
        self.assertEqual(status, 0)
        self.assertEqual(list(file["configurations"]), ["clang-21/linux-arm64/baseline"])


# --- The control: a real measurement of tests/budgets/control.cpp ----------------

EXPORTED = ["shewchuk_budget_control_address", "shewchuk_budget_control_entry",
            "shewchuk_budget_control_recursion", "shewchuk_budget_control_switch",
            "shewchuk_budget_control_tail", "shewchuk_budget_control_through_pointer"]
PLANTED = 100000


def control(manifest_path):
    manifest = budgets.read_manifest(manifest_path)
    manifest["work"] = os.path.join(manifest["work"], "control")
    os.makedirs(manifest["work"], exist_ok=True)
    result, arch = budgets.measure_library(manifest, "control_")
    made = {"schema": 1, "configuration": budgets.configuration_of(manifest, arch),
            "gated": True, "not_gated_reason": None}
    made.update(result)
    made["header"] = budgets.measure_header(manifest)
    frames = made["frames"]
    failed = []

    def check(condition, text):
        print(("ok      " if condition else "FAILED  ") + text)
        if not condition:
            failed.append(text)

    print(f"control: {made['configuration']['key']}, build type "
          f"{made['configuration']['build_type']}")
    if not frames.get("available"):
        # A sanitizer build, whose runtime also adds symbols of its own, or a
        # compiler whose frames the tool cannot read.
        print(f"SKIPPED: frames are not measured in this build: {frames.get('reason')}")
        return budgets.EXIT_SKIPPED
    check(made["exported"] == EXPORTED and not made["exported_data"],
          f"the exported functions are the six of the control: {made['exported']}"
          + (f", and objects: {made['exported_data']}" if made["exported_data"] else ""))
    check(made["code"]["total"] > 0, f"code: {made['code']['total']} bytes")
    print(f"frames: {frames['source']}")
    every = frames["all"]

    def named(name):
        found = [symbol for symbol in every
                 if re.search(rf"(?:\d|\?){name}(?:E|@)", symbol)]
        check(len(found) == 1, f"one function is named {name}: {found}")
        return found[0] if found else None

    leaf, big, other, even, odd = (named(name) for name in ("leaf", "big", "other", "even", "odd"))
    if None in (leaf, big, other, even, odd):
        print("FAILED: the functions of the control were not found")
        return 1
    word = {"x86-64": 8, "x86-32": 4}.get(arch, 0)
    optimized = made["configuration"]["build_type"].lower() in ("release", "relwithdebinfo",
                                                                "minsizerel")
    release = made["configuration"]["build_type"].lower() == "release"
    if release:
        check(frames.get("identical"), "the objects compiled with the stack-usage option are "
              "the members of the archive byte for byte")
    else:
        # GCC records its command line in the debug information of a -g build.
        print(f"note    the objects compiled with the stack-usage option are "
              f"{'' if frames.get('identical') else 'not '}the members of the archive byte for "
              "byte (required in a Release build only)")
    check(PLANTED <= every[big] <= PLANTED + 512,
          f"the planted frame of {PLANTED} bytes is found: {every[big]}")
    check(frames["largest"]["function"] == big, "and it is the largest frame")
    if optimized:
        check(every[leaf] == word, f"a function that takes nothing from the stack has the "
              f"frame of its return address, {word} bytes on {arch}: {every[leaf]}")
    else:
        check(every[leaf] <= word + 64, f"the frame of the leaf is small: {every[leaf]} "
              "(not optimized: not required to be the return address alone)")
    entry = "shewchuk_budget_control_entry"
    chain = frames["chain"].get(entry, {"bytes": None, "path": []})
    check([step for step, _ in chain["path"]] == [entry, big, leaf],
          f"the chain below the entry is entry -> big -> leaf: "
          f"{' -> '.join(step for step, _ in chain['path'])}")
    check(chain["bytes"] == every[entry] + every[big] + every[leaf],
          f"and as deep as the three frames together: {chain['bytes']} = "
          f"{every[entry]} + {every[big]} + {every[leaf]}")
    findings = [problem for problem in frames["problems"]
                if release or "byte for byte" not in problem]
    problems = "\n".join(findings)
    for problem in findings:
        print("  finding: " + problem)
    if made["configuration"]["family"] == "msvc":
        print("note    a call through a register has no relocation: this compiler's objects "
              "do not show it (docs/budgets.md)")
    else:
        check("a call through a pointer in shewchuk_budget_control_through_pointer" in problems,
              "the call through a pointer is found")
        check("a call through a pointer in shewchuk_budget_control_tail" in problems,
              "and so is the tail call through a pointer, in the assembly a jump through a "
              "register")
    check("shewchuk_budget_control_switch" not in problems,
          f"a switch is no call through a pointer ({frames['indirect_jumps']} of its jumps "
          "go through a table in this build)")
    check(f"the address of {other} is taken" in problems, "the address taken is found")
    check("recursion: " in problems and even in problems and odd in problems,
          "the recursion is found")
    check("shewchuk_budget_control_recursion" not in frames["chain"],
          "and the function that reaches it has no chain")
    # through_pointer and tail: one finding each; address: the call through
    # `pointer` and the address in data; recursion: one. (MSVC: no calls
    # through pointers.)
    expected = 2 if made["configuration"]["family"] == "msvc" else 5
    if optimized:
        check(len(findings) == expected, f"the planted findings and no other: {len(findings)}")
    else:
        check(len(findings) >= expected, "at least the planted findings")

    # The gate, on these numbers.
    def verdict(file, measured, required=True):
        result, lines = budgets.judge(file, measured, required)
        return result, "\n".join(lines)

    policy = budgets.load_budgets()["policy"]
    clean = copy.deepcopy(made)
    clean["frames"]["problems"] = []
    for language in ("c", "cxx"):
        if clean["header"][language]["macros"] is None:
            clean["header"][language]["macros"] = []

    def file_for(measured):
        file = {"schema": 1, "policy": policy, "notes": [], "exported": measured["exported"],
                "header": copy.deepcopy(measured["header"]), "configurations": {}}
        file["configurations"][measured["configuration"]["key"]] = budgets.entry_of(file, measured)
        return file

    key = clean["configuration"]["key"]
    result, text = verdict(file_for(clean), clean)
    check(result == "passed", f"the gate passes the budgets recorded from this measurement: "
          f"{result}")
    result, text = verdict(file_for(clean), made)
    check(result == "failed" and "recursion" in text,
          "with the findings in the measurement it fails")

    def with_recorded(metric, value):
        file = file_for(clean)
        limits = file["configurations"][key]["metrics"][metric]
        limits["recorded"] = value
        limits["floor"], limits["budget"] = budgets.window(policy, metric, value)
        return file

    for metric, value, expected in (
            ("frame.largest", 1000, "OVER THE BUDGET"),
            ("frame.largest", 3 * PLANTED, "BELOW THE FLOOR"),
            (f"frame.chain.{entry}", 1000, "OVER THE BUDGET"),
            (f"frame.entry.{entry}", every[entry] + 4096, "BELOW THE FLOOR"),
            ("code.total", clean["code"]["total"] // 2, "OVER THE BUDGET"),
            ("code.total", clean["code"]["total"] * 2, "BELOW THE FLOOR")):
        result, text = verdict(with_recorded(metric, value), clean)
        row = [line for line in text.splitlines() if line.startswith(metric + " ")]
        check(result == "failed" and row and expected in row[0],
              f"a budget recorded for {metric} = {value:,} fails: {' '.join(row[0].split()) if row else text}")
    file = file_for(clean)
    file["exported"] = EXPORTED[:-1]
    result, text = verdict(file, clean)
    check(result == "failed" and "new: shewchuk_budget_control_through_pointer" in text,
          "a function that is exported and not recorded fails")
    file = file_for(clean)
    file["header"]["c"]["lines"] += 1
    file["header"]["cxx"]["names"] = file["header"]["cxx"]["names"][:-1]
    result, text = verdict(file, clean)
    check(result == "failed" and "the header as C: lines" in text and
          "the header as C++: names" in text, "a header that is not the recorded one fails")
    file = file_for(clean)
    del file["configurations"][key]
    result, text = verdict(file, clean, required=True)
    check(result == "failed", f"without an entry for {key} it fails where budgets are required")
    result, text = verdict(file, clean, required=False)
    check(result == "skipped", "and reports itself as skipped where they are not")
    debug = copy.deepcopy(clean)
    debug["configuration"]["build_type"] = "Debug"
    debug["not_gated_reason"] = budgets.not_gated_reason(debug["configuration"])
    debug["gated"] = False
    result, text = verdict(with_recorded("frame.largest", 1000), debug)
    check(result == "skipped" and "NOT GATED" in text,
          "a build that is not Release is not gated: skipped, whatever its numbers")
    if failed:
        print(f"FAILED: {len(failed)} check(s)")
        return 1
    print("PASSED")
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--control":
        try:
            sys.exit(control(sys.argv[2]))
        except budgets.Problem as problem:
            print(f"FAILED: {problem}")
            sys.exit(1)
    unittest.main()
