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
stack, the function that keeps its locals in the red zone where the ABI has
one (and no reach below the stack pointer where it has none), the chain
below the entry, the call out of the library, and the three things that make
a chain meaningless (a call through a pointer, in a register or kept in a
variable; an address taken; recursion). Then the gate is run on the measured
numbers against budgets that fit, that are too small, that are too large and
that name other symbols, and on a frame that grows where no chain passes,
and must pass the first and fail the others. So every leg shows that the
measuring code reads this compiler's output, and that the gate can fail.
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
                  sanitize="", coverage=""):
    family = re.sub(r"-[\d.]+$", "", key.split("/")[0])
    system, arch = key.split("/")[1].split("-", 1)
    return {"key": key, "family": family, "version": version, "system": system, "arch": arch,
            "isa": key.split("/")[2], "build_type": build_type, "flags": "-O3 -DNDEBUG",
            "sanitize": sanitize, "coverage": coverage}


def measurement(code=100000, entry=48, chain=5000, largest=4000, **changes):
    made = {"schema": budgets.SCHEMA, "configuration": configuration(), "gated": True,
            "not_gated_reason": None,
            "objects": {"predicates": {"code": code, "read_only": 16, "unwind": 0, "data": 0,
                                       "zero": 0}},
            "code": {"predicates": code, "total": code},
            "exported": ["shewchuk_f"], "exported_data": [], "undefined": ["memset"],
            "frames": {"available": True, "source": "made up", "functions": 3, "edges": 2,
                       "indirect_jumps": 0, "external": ["memset"], "notes": [], "problems": [],
                       "all": {"shewchuk_f": entry, "inner": largest, "small": 32},
                       "red_zone": 0, "below_stack_pointer": {},
                       "largest": {"function": "inner", "bytes": largest},
                       "entry": {"shewchuk_f": entry},
                       "chain": {"shewchuk_f": {"bytes": chain, "path": [["shewchuk_f", entry],
                                                                         ["inner", largest]]}}},
            "header": copy.deepcopy(HEADER)}
    made.update(changes)
    return made


def recorded(made, notes=()):
    """A budget file with the entry `record` writes for a measurement."""
    file = {"schema": budgets.SCHEMA, "policy": POLICY, "notes": list(notes),
            "exported": made["exported"], "header": copy.deepcopy(made["header"]),
            "configurations": {}}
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

    def test_memory_below_the_stack_pointer(self):
        # What shewchuk_fp_environment() does on x86-64: no frame, and four
        # bytes below the stack pointer. A leaf that keeps its locals there.
        # An allocation written as an lea, and a positive offset, are neither.
        # Nor is the address at which GCC ends the loop that probes a large
        # frame page by page, as Ubuntu's GCC does by default: an lea touches
        # nothing, and the stack pointer is moved there before anything is.
        text = ("environment:\n\tstmxcsr\t-4(%rsp)\n\tmovl\t-0x4(%rsp), %ecx\n\tret\n"
                "leaf:\n\tmovq\t%rsi, -128(%rsp)\n\tmovl\t%edi, -8(%rsp,%rax,4)\n"
                "\tleaq\t-24(%rsp), %rdi\n\tret\n"
                "allocates:\n\tleaq\t-136(%rsp), %rsp\n\tmovq\t%rdi, 8(%rsp)\n"
                "\tmovq\t-8(%rbp), %rax\n\tret\n"
                "big:\n\tleaq\t-98304(%rsp), %r11\n.LPSRL0:\n\tsubq\t$4096, %rsp\n"
                "\torq\t$0, (%rsp)\n\tcmpq\t%r11, %rsp\n\tjne\t.LPSRL0\n\tsubq\t$1736, %rsp\n"
                "\tret\n")
        scan = budgets.scan_assembly(text, "x86-64",
                                     {"environment", "leaf", "allocates", "big"}, set(),
                                     underscore=False)
        self.assertEqual(scan["below"], {"environment": 4, "leaf": 128})
        text = "f:\n\tleal\t-12(%esp), %esp\n\tmovl\t%eax, -4(%esp)\n\tret\n"
        scan = budgets.scan_assembly(text, "x86-32", {"f"}, set(), underscore=False)
        self.assertEqual(scan["below"], {"f": 4})
        # arm64: a store that moves sp to where it stores is an allocation.
        # (GCC writes the offsets without the #.)
        text = ("f:\n\tstp\tx29, x30, [sp, #-16]!\n\tstr\tx0, [sp, #8]\n\tret\n"
                "g:\n\tstur\tx0, [sp, #-8]\n\tret\n"
                "h:\n\tstp\tx29, x30, [sp, -32]!\n\tstr\tx0, [sp, -24]\n\tret\n")
        scan = budgets.scan_assembly(text, "arm64", {"f", "g", "h"}, set(), underscore=False)
        self.assertEqual(scan["below"], {"g": 8, "h": 24})

    def test_a_call_through_a_pointer_that_is_kept_in_a_variable(self):
        # `hook` is a variable outside the library that holds a pointer. Every
        # form a compiler gives the call is a call through a pointer, and
        # `hook` is among what the function refers to.
        for arch, underscore, text in (
                ("x86-64", False, "f:\n\tcall\t*hook(%rip)\n\tret\n"),
                ("x86-64", False, "f:\n\tmovq\thook@GOTPCREL(%rip), %rax\n\tcall\t*(%rax)\n"),
                ("x86-64", False, "f:\n\tmovq\thook(%rip), %rax\n\tcall\t*%rax\n\tret\n"),
                ("x86-64", True, "f:\n\tmovq\t_hook@GOTPCREL(%rip), %rax\n\tcallq\t*(%rax)\n"),
                ("x86-32", False, "f:\n\tmovl\thook@GOT(%ebx), %ecx\n\tcalll\t*(%ecx)\n"),
                ("x86-32", False, "f:\n\tmovl\thook@GOTOFF(%ebx), %eax\n\tcall\t*%eax\n"),
                ("arm64", False, "f:\n\tadrp\tx0, hook\n\tldr\tx0, [x0, :lo12:hook]\n\tblr\tx0\n"),
                ("arm64", False, "f:\n\tadrp\tx0, hook\n\tldr\tx0, [x0, #:lo12:hook]\n\tblr\tx0\n"),
                ("arm64", False, "f:\n\tadrp\tx8, :got:hook\n\tldr\tx8, [x8, :got_lo12:hook]\n"
                                 "\tldr\tx8, [x8]\n\tblr\tx8\n"),
                ("arm64", True, "f:\n\tadrp\tx8, _hook@PAGE\n\tldr\tx8, [x8, _hook@PAGEOFF]\n"
                                "\tblr\tx8\n"),
                ("arm64", True, "f:\n\tadrp\tx8, _hook@GOTPAGE\n"
                                "\tldr\tx8, [x8, _hook@GOTPAGEOFF]\n\tldr\tx8, [x8]\n\tblr\tx8\n")):
            scan = budgets.scan_assembly(text, arch, {"f"}, {"hook"}, underscore=underscore,
                                         tables_are_named=True)
            self.assertEqual(len(scan["indirect_calls"]), 1, text)
            self.assertEqual(scan["edges"]["f"], {"hook": "address"}, text)
        # A tail call through such a pointer is a jump.
        scan = budgets.scan_assembly("f:\n\tjmp\t*hook(%rip)\n", "x86-64", {"f"}, {"hook"},
                                     underscore=False, tables_are_named=True)
        self.assertEqual(len(scan["indirect_calls"]), 1)
        # A variable with "got" in its name is no entry of the global offset table.
        scan = budgets.scan_assembly(
            "f:\n\tadrp\tx0, forgot\n\tldr\tx0, [x0, :lo12:forgot]\n\tblr\tx0\n", "arm64", {"f"},
            {"forgot"}, underscore=False, tables_are_named=True)
        self.assertEqual(len(scan["indirect_calls"]), 1)

    def test_a_call_through_the_address_of_a_function_is_a_call_of_it(self):
        # The address of `puts` in a register, or its entry in the global
        # offset table: the call is a call of puts, and no pointer.
        for arch, underscore, text in (
                ("x86-64", False, "f:\n\tcall\t*puts@GOTPCREL(%rip)\n\tret\n"),
                ("x86-64", False, "f:\n\tmovq\tputs@GOTPCREL(%rip), %rax\n\tcall\t*%rax\n"),
                ("x86-64", False, "f:\n\tleaq\tputs(%rip), %rax\n\tcall\t*%rax\n\tret\n"),
                ("x86-64", False, "f:\n\tjmp\t*puts@GOTPCREL(%rip)\n"),
                ("x86-32", False, "f:\n\tcalll\t*puts@GOT(%ebx)\n\tret\n"),
                ("arm64", False, "f:\n\tadrp\tx16, :got:puts\n"
                                 "\tldr\tx16, [x16, :got_lo12:puts]\n\tblr\tx16\n"),
                ("arm64", False, "f:\n\tadrp\tx16, puts\n\tadd\tx16, x16, :lo12:puts\n"
                                 "\tblr\tx16\n"),
                ("arm64", True, "f:\n\tadrp\tx16, _puts@GOTPAGE\n"
                                "\tldr\tx16, [x16, _puts@GOTPAGEOFF]\n\tblr\tx16\n")):
            scan = budgets.scan_assembly(text, arch, {"f"}, {"puts"}, underscore=underscore,
                                         tables_are_named=True)
            self.assertEqual(scan["indirect_calls"], [], text)
            self.assertEqual(list(scan["edges"]["f"]), ["puts"], text)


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


class Analysis(unittest.TestCase):
    """analyze_frames() on a stack-usage record and an assembly file that are made up."""

    USAGE = "unit.cpp:1:environment\t0\tstatic\nunit.cpp:5:entry\t16\tstatic\n" \
            "unit.cpp:9:leaf\t0\tstatic\n"
    X86 = ("environment:\n\tstmxcsr\t-4(%rsp)\n\tmovl\t-4(%rsp), %ecx\n\tret\n"
           "entry:\n\tsubq\t$16, %rsp\n\tcallq\tleaf\n\taddq\t$16, %rsp\n\tret\n"
           "leaf:\n\tmovq\t%rsi, -128(%rsp)\n\tret\n")
    ARM = ("environment:\n\tmrs\tx8, FPCR\n\tret\n"
           "entry:\n\tsub\tsp, sp, #16\n\tbl\tleaf\n\tadd\tsp, sp, #16\n\tret\n"
           "leaf:\n\tret\n")

    def analyze(self, arch, object_format, assembly, usage=USAGE, family="clang"):
        names = [line.split("\t")[0].rsplit(":", 1)[-1] for line in usage.splitlines()]
        parsed = {"format": object_format, "arch": arch, "sections": [], "symbols": [
            {"name": name, "defined": True, "external": name != "leaf", "function": True,
             "section": 1, "value": 0} for name in names]}
        with tempfile.TemporaryDirectory() as directory:
            record = os.path.join(directory, "unit.su")
            listing = os.path.join(directory, "unit.s")
            with open(record, "w") as file:
                file.write(usage)
            with open(listing, "w") as file:
                file.write(assembly)
            return budgets.analyze_frames({"unit": parsed}, {"unit": record}, {"unit": listing},
                                          family)

    def test_the_red_zone_is_in_every_chain_of_x86_64(self):
        # What the library's shewchuk_fp_environment() is with clang for
        # x86-64: no frame, and four bytes below the stack pointer. Its chain
        # must be at least the 12 bytes the call touches.
        for object_format in ("elf", "macho"):
            frames = self.analyze("x86-64", object_format, self.X86)
            self.assertEqual(frames["all"], {"entry": 24, "environment": 8, "leaf": 8})
            self.assertEqual(frames["red_zone"], 128)
            self.assertEqual(frames["below_stack_pointer"], {"environment": 4, "leaf": 128})
            self.assertEqual(frames["chain"]["environment"]["bytes"], 8 + 128)
            # entry -> leaf: the return address, 16 bytes, the return address
            # of the call, and the 128 bytes leaf() writes below that.
            self.assertEqual(frames["chain"]["entry"]["bytes"], 24 + 8 + 128)
            self.assertEqual([step for step, _ in frames["chain"]["entry"]["path"]],
                             ["entry", "leaf"])
            self.assertEqual(frames["problems"], [])

    def test_no_red_zone_elsewhere(self):
        frames = self.analyze("arm64", "elf", self.ARM)
        self.assertEqual((frames["red_zone"], frames["below_stack_pointer"]), (0, {}))
        self.assertEqual(frames["chain"]["entry"]["bytes"], 16)
        self.assertEqual(frames["problems"], [])

    def test_a_reach_below_the_stack_pointer_where_no_red_zone_is_known_fails(self):
        # The same code in a COFF object (the Windows ABI has no red zone),
        # and an arm64 function that stores below sp.
        frames = self.analyze("x86-64", "coff", self.X86)
        self.assertEqual(frames["red_zone"], 0)
        self.assertEqual(len(frames["problems"]), 2)
        self.assertIn("leaf addresses memory 128 bytes below the stack pointer, and the tool "
                      "knows of no red zone for x86-64 coff", frames["problems"][1])
        frames = self.analyze("arm64", "macho", self.ARM.replace(
            "leaf:\n", "leaf:\n\tstur\tx0, [sp, #-8]\n"))
        self.assertEqual(len(frames["problems"]), 1)
        self.assertIn("leaf addresses memory 8 bytes below the stack pointer",
                      frames["problems"][0])

    def test_a_reach_beyond_the_red_zone_fails(self):
        frames = self.analyze("x86-64", "elf", self.X86.replace("-128(%rsp)", "-136(%rsp)"))
        self.assertEqual(len(frames["problems"]), 1)
        self.assertIn("beyond the red zone of 128 bytes", frames["problems"][0])

    def test_the_largest_frames_by_rank(self):
        frames = self.analyze("x86-64", "elf", self.X86)
        self.assertEqual(budgets.ranked_frames(frames),
                         [("entry", 24), ("environment", 8), ("leaf", 8)])
        made = measurement()
        made["frames"]["all"] = {f"f{index:02}": 16 * index for index in range(40)}
        metrics = budgets.metrics_of(made)
        ranks = [metric for metric in metrics if metric.startswith("frame.rank.")]
        self.assertEqual(ranks, [f"frame.rank.{rank:02}" for rank in range(2, 17)])
        self.assertEqual((metrics["frame.rank.02"], metrics["frame.rank.16"]), (16 * 38, 16 * 24))


def coff_object(code, relocations, symbols):
    """An x64 COFF object with one code section.

    relocations: [(offset in the code, index of the symbol)];
    symbols: [(name, value, section number or 0, whether a function)], all external."""
    code_at = 20 + 40
    relocations_at = code_at + len(code)
    symbols_at = relocations_at + 10 * len(relocations)
    table, strings = b"", b""
    for name, value, section, function in symbols:
        raw = name.encode()
        if len(raw) > 8:
            field = struct.pack("<II", 0, 4 + len(strings))
            strings += raw + b"\0"
        else:
            field = raw.ljust(8, b"\0")
        table += field + struct.pack("<IhHBB", value, section, 0x20 if function else 0, 2, 0)
    data = struct.pack("<HHIIIHH", 0x8664, 1, 0, symbols_at, len(symbols), 0, 0)
    data += b".text".ljust(8, b"\0") + struct.pack(
        "<IIIIIIHHI", 0, 0, len(code), code_at, relocations_at, 0, len(relocations), 0, 0x60500020)
    data += code
    for offset, index in relocations:
        data += struct.pack("<IIH", offset, index, 4)
    return data + table + struct.pack("<I", 4 + len(strings)) + strings


class Relocations(unittest.TestCase):
    def test_msvc_a_call_through_what_is_stored_at_a_symbol(self):
        # f: call [rip+hook]; ret          hook: a variable outside the library
        # g: call [rip+__imp_puts]; ret    the import pointer of a function
        # h: call f; ret
        code = bytes.fromhex("ff1500000000c3" "ff1500000000c3" "e800000000c3")
        parsed = budgets.parse_object(coff_object(
            code, [(2, 3), (9, 4), (15, 0)],
            [("f", 0, 1, True), ("g", 7, 1, True), ("h", 14, 1, True),
             ("shewchuk_test_hook", 0, 0, False), ("__imp_puts", 0, 0, False)]))
        frames, scan = budgets.coff_stack_analysis(parsed)
        self.assertEqual(frames, {"f": 8, "g": 8, "h": 8})
        self.assertEqual(scan["indirect_calls"], [
            ("f", "a call or jump through the pointer stored in shewchuk_test_hook")])
        self.assertEqual(scan["edges"], {"f": {"shewchuk_test_hook": "address"},
                                         "g": {"__imp_puts": "call"}, "h": {"f": "call"}})


class UndefinedSymbols(unittest.TestCase):
    def test_coff_symbols_without_a_section(self):
        # What an object of clang-cl has besides its code: a constant
        # (@feat.00, section number -1) and the record of its source file
        # (.file, -2). Neither is a reference to something outside.
        parsed = budgets.parse_object(coff_object(
            bytes.fromhex("e800000000c3"), [(1, 1)],
            [("f", 0, 1, True), ("memset", 0, 0, True), ("@feat.00", 0, -1, False),
             (".file", 0, -2, False), ("_fltused", 0, 0, False)]))
        members = {"predicates": parsed}
        defined = [s for s in parsed["symbols"] if s["defined"] and s["external"]]
        self.assertEqual([s["name"] for s in defined], ["f"])
        self.assertEqual(budgets.undefined_symbols(members, defined), ["_fltused", "memset"])

    def test_elf_symbols(self):
        # (An ELF symbol has no such key: every one without a section is a
        # reference.)
        members = {"predicates": {"symbols": [
            {"name": "shewchuk_f", "defined": True, "external": True},
            {"name": "memcpy", "defined": False, "external": True},
            {"name": "shewchuk_f", "defined": False, "external": True}]}}
        defined = [s for s in members["predicates"]["symbols"] if s["defined"]]
        self.assertEqual(budgets.undefined_symbols(members, defined), ["memcpy"])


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

    def test_an_operator_on_a_type_is_no_name(self):
        # What <stddef.h> declares in C++: the name is nullptr_t, not decltype.
        self.assertEqual(budgets.global_names(
            "typedef decltype(nullptr) nullptr_t; typedef __typeof__(sizeof(int)) size_t;"
            " int f(void);"), ["f", "nullptr_t", "size_t"])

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


def elf_object(sections, machine=62, order="<"):
    """A relocatable object with the given sections, [(name, flags, size)], and nothing in
    them (flags: 2 allocated, 1 writable, 4 executable). For x86-64 unless another machine
    is named (the number of the ELF header); order ">" writes it big-endian."""
    names, headers = b"\0", [bytes(64)]
    for name, flags, size in sections:
        headers.append(struct.pack(order + "IIQQQQIIQQ", len(names), 1, flags, 0, 0, size,
                                   0, 0, 1, 0))
        names += name.encode() + b"\0"
    headers.append(struct.pack(order + "IIQQQQIIQQ", len(names), 3, 0, 0, 64, len(names) + 10,
                               0, 0, 1, 0))
    names += b".shstrtab\0"
    return b"\x7fELF\x02" + (b"\x01" if order == "<" else b"\x02") + b"\x01" + bytes(9) + \
        struct.pack(order + "HHIQQQIHHHHHH", 1, machine, 1, 0, 0, 64 + len(names), 0, 64, 0, 0,
                    64, len(headers), len(headers) - 1) + names + b"".join(headers)


# The sections of an object as it ships, and of one that clang compiled with
# -fprofile-instr-generate -fcoverage-mapping.
SHIPPED = [(".text", 6, 1000), (".rodata", 2, 64)]
INSTRUMENTED = SHIPPED + [("__llvm_prf_cnts", 3, 80), ("__llvm_prf_data", 3, 640),
                          ("__llvm_covfun", 2, 400), ("__llvm_covmap", 2, 100)]


class Objects(unittest.TestCase):
    def test_an_object_with_sections(self):
        parsed = budgets.parse_object(elf_object(INSTRUMENTED))
        self.assertEqual(parsed["arch"], "x86-64")
        # (Between the empty first section and the table of the names.)
        self.assertEqual([(section["name"], section["kind"], section["size"])
                          for section in parsed["sections"][1:-1]],
                         [(".text", "code", 1000), (".rodata", "read_only", 64),
                          ("__llvm_prf_cnts", "data", 80), ("__llvm_prf_data", "data", 640),
                          ("__llvm_covfun", "read_only", 400), ("__llvm_covmap", "read_only", 100)])
        self.assertEqual(parsed["sections"][-1]["name"], ".shstrtab")
        self.assertEqual(budgets.section_sizes(parsed)["code"], 1000)

    def test_an_object_of_another_architecture(self):
        # The legs of the CI for s390x (big-endian) and for 32-bit Arm: the
        # sizes are read whatever the byte order, and the configuration is
        # named after the machine. A machine the tool has no name for keeps
        # its number.
        for machine, order, arch in ((22, ">", "s390x"), (40, "<", "arm32"), (62, ">", "x86-64"),
                                     (243, "<", "other-243")):
            parsed = budgets.parse_object(elf_object(SHIPPED, machine, order))
            self.assertEqual(parsed["arch"], arch)
            self.assertEqual([(section["name"], section["kind"], section["size"])
                              for section in parsed["sections"][1:-1]],
                             [(".text", "code", 1000), (".rodata", "read_only", 64)])
            self.assertEqual(budgets.section_sizes(parsed)["code"], 1000)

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

    def test_a_frame_off_the_deepest_chains_moves_a_rank(self):
        # A function on no deepest chain gets a frame of 64 KB. The largest
        # frame, the entry's frame and the chain below it stay what they
        # were; the second largest frame does not.
        made = measurement(largest=213952, chain=214000)
        made["frames"]["all"].update({"guard_failed": 32, "tier": 2080})
        file = recorded(made)
        grown = copy.deepcopy(made)
        grown["frames"]["all"]["guard_failed"] = 65568
        verdict, text = self.verdict(file, grown)
        self.assertEqual(verdict, "failed", text)
        self.assertIn("frame.rank.02 is 65,568, over its budget of 2,122 (recorded: 2,080)", text)
        for metric in ("frame.largest", "frame.entry.shewchuk_f", "frame.chain.shewchuk_f"):
            self.assertNotIn(metric + " is", text)
        # A frame that goes away is seen the same way.
        smaller = copy.deepcopy(made)
        smaller["frames"]["all"]["tier"] = 64
        verdict, text = self.verdict(file, smaller)
        self.assertEqual(verdict, "failed", text)
        self.assertIn("frame.rank.02 is 64, below the floor of 2,038", text)

    def test_what_the_ranks_do_not_see(self):
        # The stated limit: a frame below the sixteenth largest, on no deepest chain.
        made = measurement(largest=213952, chain=214000)
        made["frames"]["all"].update({f"f{index:02}": 4096 - 128 * index for index in range(20)})
        file = recorded(made)
        self.assertEqual(file["configurations"]["gcc-15/linux-x86-64/baseline"]["metrics"]
                         ["frame.rank.16"]["recorded"], 4096 - 128 * 14)
        grown = copy.deepcopy(made)
        grown["frames"]["all"]["small"] = 1024
        self.assertEqual(self.verdict(file, grown)[0], "passed")
        grown["frames"]["all"]["small"] = 4096 - 128 * 14 + 128
        self.assertEqual(self.verdict(file, grown)[0], "failed")

    def test_a_build_that_is_not_gated_is_compared_with_nothing(self):
        file = recorded(measurement())
        debug = configuration(build_type="RelWithDebInfo")
        made = measurement(code=90000, configuration=debug, gated=False,
                           not_gated_reason=budgets.not_gated_reason(debug))
        verdict, text = self.verdict(file, made, required=True)
        self.assertEqual(verdict, "skipped", text)
        for words in ("BELOW THE FLOOR", "OVER THE BUDGET", "floor", "98,000"):
            self.assertNotIn(words, text)
        self.assertIn("code.total", text)
        self.assertIn("compared with nothing", text)

    def test_the_interface_is_compared_in_every_build(self):
        file = recorded(measurement())
        debug = configuration(build_type="Debug")
        sanitized = configuration(build_type="RelWithDebInfo", sanitize="address")

        def made(changed, **header):
            one = measurement(configuration=changed, gated=False,
                              not_gated_reason=budgets.not_gated_reason(changed))
            one["header"]["cxx"].update(header)
            return one

        # The header does not depend on how the library is built.
        for changed in (debug, sanitized):
            verdict, text = self.verdict(file, made(changed, names=["f", "size_t"]))
            self.assertEqual(verdict, "failed", text)
            self.assertIn("the header as C++: names are not the recorded ones; 1 new (size_t)", text)
            self.assertIn("which are compared in every build", text)
            self.assertIn("NOT GATED", text)
            self.assertIn("--accept-interface", text)
        # Nor do the exported functions; a sanitizer may add its own.
        more = made(debug)
        more["exported"] = ["shewchuk_f", "shewchuk_extra"]
        verdict, text = self.verdict(file, more)
        self.assertEqual(verdict, "failed", text)
        self.assertIn("new: shewchuk_extra", text)
        more = made(sanitized)
        more["exported"] = ["shewchuk_f", "shewchuk_extra"]
        verdict, text = self.verdict(file, more)
        self.assertEqual(verdict, "skipped", text)
        self.assertIn("finding, not compared in this build: the exported functions", text)
        # A Release build of a compiler without an entry, where budgets are not required.
        other = measurement(configuration=configuration("gcc-16/linux-x86-64/baseline", "16.1.0"))
        other["header"]["c"]["lines"] = 19
        verdict, text = self.verdict(file, other, required=False)
        self.assertEqual(verdict, "failed", text)
        self.assertIn("the header as C: lines 19, recorded 15", text)
        self.assertIn("no budget is recorded for the configuration", text)

    def test_a_note_belongs_to_the_recorded_number(self):
        # GCC's entry of insphere is recorded as 160 bytes. If it becomes
        # 214 KB that is a regression, and not what the note is about.
        note = {"mark": "89", "metric": "frame.entry.shewchuk_f", "at_least": 100000,
                "text": "not accepted"}
        file = recorded(measurement(entry=160, chain=5160), [note])
        verdict, text = self.verdict(file, measurement(entry=213952, chain=217952,
                                                       largest=213952))
        self.assertEqual(verdict, "failed")
        self.assertIn("frame.entry.shewchuk_f is 213,952, over its budget of 176", text)
        self.assertNotIn("[89]", text)
        self.assertNotIn("not accepted", text)

    def test_the_symbols_outside_the_library_must_be_the_recorded_ones(self):
        file = recorded(measurement())
        more = measurement()
        more["frames"]["external"] = ["malloc", "memset", "shewchuk_test_hook"]
        verdict, text = self.verdict(file, more)
        self.assertEqual(verdict, "failed")
        self.assertIn("the symbols outside the library that its code refers to are not the "
                      "recorded ones; 2 new (malloc, shewchuk_test_hook); 0 gone", text)
        fewer = measurement()
        fewer["frames"]["external"] = []
        verdict, text = self.verdict(file, fewer)
        self.assertIn("0 new; 1 gone (memset)", text)

    def test_the_version_that_belongs_to_a_configuration(self):
        self.assertEqual(budgets.compiler_generation("gcc", "15.2.0"), "15")
        self.assertEqual(budgets.compiler_generation("apple-clang", "21.0.0.21000101"), "21")
        # MSVC has been 19 since Visual Studio 2015: the minor version counts.
        self.assertEqual(budgets.compiler_generation("msvc", "19.52.37029.0"), "19.52")
        old = measurement(configuration=configuration("msvc-19.44/windows-x86-64/baseline",
                                                      "19.44.35222.0"))
        new = measurement(configuration=configuration("msvc-19.52/windows-x86-64/baseline",
                                                      "19.52.37029.0"))
        self.assertEqual(new["configuration"]["family"], "msvc")
        verdict, text = self.verdict(recorded(old), new, required=True)
        self.assertEqual(verdict, "failed")
        self.assertIn("no budget is recorded for the configuration "
                      "msvc-19.52/windows-x86-64/baseline. One is recorded for "
                      "msvc-19.44/windows-x86-64/baseline: the same compiler and target in "
                      "another version", text)

    def test_the_configuration_of_an_msvc_build(self):
        manifest = {"kind": "msvc", "cxx_id": "MSVC", "cxx_version": "19.52.37029.0",
                    "system": "Windows", "config": "Release", "cxx_flags": "/DWIN32 /EHsc",
                    "cxx_flags_release": "/O2"}
        probe, budgets.instruction_set = budgets.instruction_set, lambda manifest: "avx2"
        try:
            self.assertEqual(budgets.configuration_of(manifest, "x86-64")["key"],
                             "msvc-19.52/windows-x86-64/avx2")
        finally:
            budgets.instruction_set = probe

    def test_the_gate_takes_no_part_in_the_mutation_table(self):
        # tools/mutation.py runs the quick tier on every mutant and counts a
        # test that fails as a kill. A mutant that makes a frame or the code
        # larger is not a wrong result: the harness leaves the gate out. It
        # also leaves out the tests of the coverage list, which compare that
        # list with the text of the source and fail for a mutant that edits a
        # listed line, whatever the mutant computes. One expression holds
        # both, and neither takes the other's place.
        import mutation
        command = mutation.ctest_command("build", 2)
        excluded = re.compile(command[command.index("-E") + 1])
        for name in ("library.budgets", "mutation.report", "mutation.table", "mutation.harness",
                     "coverage.list", "coverage.gate_selftest",
                     "coverage.gate_selftest_compiled"):
            self.assertTrue(excluded.search(name), name)
        for name in ("library.symbols", "library.budgets_of_something", "budgets.tool",
                     "budgets.report", "negative_control.budgets", "differential.library",
                     "stages.coverage", "deep.stages.coverage", "library.coverage"):
            self.assertFalse(excluded.search(name), name)

    def test_a_coverage_tree_is_not_gated(self):
        # -DSHEWCHUK_COVERAGE=ON: the objects of the library carry the
        # counters of clang's source-based coverage. The CI job that builds
        # such a tree has the compiler, the target and the build type of a
        # Release leg, so its configuration has an entry, and it has
        # SHEWCHUK_BUDGETS_REQUIRED like every job. Its numbers are those of
        # other code than the library that ships: compared with nothing,
        # whatever they are, and the test reports itself as skipped.
        file = recorded(measurement())
        tree = configuration(coverage="ON")
        self.assertIn(tree["key"], file["configurations"])
        reason = budgets.not_gated_reason(tree)
        self.assertIn("a coverage tree (SHEWCHUK_COVERAGE)", reason)
        made = measurement(code=205000, configuration=tree, gated=False, not_gated_reason=reason,
                           frames={"available": False, "reason": "a coverage tree"})
        for required in (False, True):
            verdict, text = self.verdict(file, made, required=required)
            self.assertEqual(verdict, "skipped", text)
            self.assertIn("NOT GATED: a coverage tree (SHEWCHUK_COVERAGE)", text)
            self.assertIn("compared with nothing", text)
            self.assertIn("frames: not measured: a coverage tree", text)
            self.assertIn("code.total", text)
            self.assertIn("205,000", text)
            self.assertIn("exported functions: 1, the recorded ones", text)
            for words in ("OVER THE BUDGET", "floor", "102,000", "FAILED", "has a budget"):
                self.assertNotIn(words, text)
        # The same measurement, not marked: this is what the job would get.
        verdict, text = self.verdict(file, measurement(code=205000))
        self.assertEqual(verdict, "failed", text)
        # A coverage tree of another build type is a coverage tree first.
        self.assertEqual(budgets.not_gated_reason(configuration(build_type="Debug",
                                                                coverage="ON")), reason)
        # A measurement without the key, as every one made before it existed,
        # is not one of a coverage tree.
        old = configuration()
        del old["coverage"]
        self.assertIsNone(budgets.not_gated_reason(old))
        self.assertIsNone(budgets.not_gated_reason(configuration()))

    def test_the_interface_is_compared_in_a_coverage_tree(self):
        # The counters add no exported function (their symbols are private to
        # the linked image) and nothing to the header: both are held there as
        # in every build without sanitizers.
        file = recorded(measurement())
        tree = configuration(coverage="ON")

        def made():
            return measurement(code=205000, configuration=tree, gated=False,
                               not_gated_reason=budgets.not_gated_reason(tree),
                               frames={"available": False, "reason": "a coverage tree"})

        more = made()
        more["exported"] = ["shewchuk_f", "shewchuk_extra"]
        verdict, text = self.verdict(file, more, required=True)
        self.assertEqual(verdict, "failed", text)
        self.assertIn("new: shewchuk_extra", text)
        self.assertIn("which are compared in every build", text)
        self.assertIn("NOT GATED: a coverage tree", text)
        other = made()
        other["header"]["c"]["names"] = ["f", "size_t"]
        verdict, text = self.verdict(file, other, required=True)
        self.assertEqual(verdict, "failed", text)
        self.assertIn("the header as C: names are not the recorded ones; 1 new (size_t)", text)

    def test_the_manifest_says_that_a_tree_is_a_coverage_tree(self):
        # tests/budgets/CMakeLists.txt writes coverage=ON into the manifest of
        # such a tree, and nothing behind the name in any other.
        manifest = {"kind": "gnu", "cxx_id": "Clang", "cxx_version": "21.1.8", "system": "Linux",
                    "config": "Release", "cxx_flags": "-march=x86-64",
                    "cxx_flags_release": "-O3 -DNDEBUG", "sanitize": "", "coverage": "ON"}
        probe, budgets.instruction_set = budgets.instruction_set, lambda manifest: "baseline"
        try:
            tree = budgets.configuration_of(manifest, "x86-64")
            # The key is the one of the leg "linux clang Release", which has an entry.
            self.assertEqual(tree["key"], "clang-21/linux-x86-64/baseline")
            self.assertIn("a coverage tree", budgets.not_gated_reason(tree))
            for other in ({"coverage": ""}, {}):
                plain = {key: value for key, value in manifest.items() if key != "coverage"}
                plain.update(other)
                self.assertIsNone(budgets.not_gated_reason(
                    budgets.configuration_of(plain, "x86-64")))
        finally:
            budgets.instruction_set = probe

    def test_the_library_of_a_coverage_tree_has_no_frames(self):
        # The build of a coverage tree compiles the library no second time
        # (its manifest names no object with stack-usage records), and the
        # measurement says why it has no frames. The library here is one
        # object with code and counters.
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "libshewchuk_predicates.a")
            with open(path, "wb") as file:
                file.write(archive([("predicates.cpp.o", elf_object(INSTRUMENTED))], "gnu"))
            manifest = {"library": path, "kind": "gnu", "cxx_id": "Clang",
                        "frames_unavailable": "", "coverage": "ON"}
            result, arch = budgets.measure_library(manifest)
            self.assertEqual(arch, "x86-64")
            self.assertEqual(result["code"], {"predicates": 1000, "total": 1000})
            self.assertFalse(result["frames"]["available"])
            self.assertIn("a coverage tree: the build makes no second compilation of the "
                          "library", result["frames"]["reason"])
            manifest["coverage"] = ""
            result, arch = budgets.measure_library(manifest)
            self.assertNotIn("coverage", result["frames"]["reason"])

    def test_a_coverage_tree_whose_library_has_no_counters_is_refused(self):
        # The manifest is written when a tree is configured, the archive when
        # it is built. A Release tree that is configured again with
        # -DSHEWCHUK_COVERAGE=ON and not built has a manifest that says
        # coverage tree and the objects that ship. Left alone, the gate
        # printed their size, said that the counters are in that code, and
        # reported itself as skipped: a reason that was not true.
        self.assertTrue(budgets.carries_counters(budgets.parse_object(elf_object(INSTRUMENTED))))
        self.assertFalse(budgets.carries_counters(budgets.parse_object(elf_object(SHIPPED))))
        for name, expected in (("__DATA,__llvm_prf_cnts", True), ("__llvm_prf_cnts", True),
                               ("__DATA,__llvm_prf_data", False), ("__TEXT,__text", False),
                               ("__LLVM_COV,__llvm_covmap", False), (".text", False),
                               ("x__llvm_prf_cnts", False), ("__llvm_prf_cnts_of_mine", False)):
            self.assertEqual(budgets.carries_counters({"sections": [{"name": name}]}), expected,
                             name)
        with tempfile.TemporaryDirectory() as directory:
            def library(*members):
                path = os.path.join(directory, "libshewchuk_predicates.a")
                with open(path, "wb") as file:
                    file.write(archive([(f"{stem}.cpp.o", elf_object(sections))
                                        for stem, sections in members], "gnu"))
                return {"library": path, "control_library": path, "kind": "gnu",
                        "cxx_id": "Clang", "frames_unavailable": "", "coverage": "ON"}

            # Configured as a coverage tree, not built as one.
            manifest = library(("predicates", SHIPPED), ("fp_environment", SHIPPED))
            with self.assertRaises(budgets.Problem) as refused:
                budgets.measure_library(manifest)
            text = str(refused.exception)
            self.assertIn("the manifest says that this is a coverage tree", text)
            self.assertIn("no section __llvm_prf_cnts in: fp_environment, predicates", text)
            self.assertIn("not built since: build it", text)
            # The check command says so and fails; it is not skipped.
            output = io.StringIO()
            manifest_file = os.path.join(directory, "manifest-Release.txt")
            with open(manifest_file, "w", encoding="utf-8") as file:
                file.write("".join(f"{key}={value}\n" for key, value in manifest.items())
                           + f"work={directory}\nconfig=Release\n")
            with contextlib.redirect_stdout(output):
                status = budgets.main(["check", "--manifest", manifest_file])
            self.assertEqual(status, 1, output.getvalue())
            self.assertNotEqual(status, budgets.EXIT_SKIPPED)
            self.assertIn("FAILED: the manifest says that this is a coverage tree",
                          output.getvalue())
            self.assertNotIn("NOT GATED", output.getvalue())
            # The same archive in a tree that does not claim to be one is measured.
            plain = dict(manifest, coverage="")
            result, _ = budgets.measure_library(plain)
            self.assertEqual(result["code"]["total"], 2000)
            # One object of two without counters is named, and only it.
            manifest = library(("predicates", INSTRUMENTED), ("fp_environment", SHIPPED))
            with self.assertRaises(budgets.Problem) as refused:
                budgets.measure_library(manifest)
            self.assertIn("no section __llvm_prf_cnts in: fp_environment)", str(refused.exception))
            # An object without code has no counters and needs none.
            manifest = library(("predicates", INSTRUMENTED),
                               ("constants", [(".rodata", 2, 64)]))
            result, _ = budgets.measure_library(manifest)
            self.assertEqual(result["code"], {"constants": 0, "predicates": 1000, "total": 1000})
            # The control of the gate is not instrumented in a coverage tree,
            # and is measured there.
            manifest = library(("control", SHIPPED))
            result, _ = budgets.measure_library(manifest, "control_")
            self.assertEqual(result["code"]["total"], 1000)

    def test_a_coverage_tree_that_compiled_the_library_twice_is_refused(self):
        # tests/budgets/CMakeLists.txt makes no second compilation of the
        # library in a coverage tree. If it made one, the frames would be
        # those of code without counters, the test would print them as the
        # frames of the build and still report itself as skipped: only the
        # line "frames: not measured" would be missing.
        with tempfile.TemporaryDirectory() as directory:
            path = os.path.join(directory, "libshewchuk_predicates.a")
            with open(path, "wb") as file:
                file.write(archive([("predicates.cpp.o", elf_object(INSTRUMENTED))], "gnu"))
            twin = os.path.join(directory, "predicates.cpp.o")
            with open(twin, "wb") as file:
                file.write(elf_object(SHIPPED))
            manifest = {"library": path, "control_library": path, "kind": "gnu",
                        "cxx_id": "Clang", "frames_unavailable": "", "coverage": "ON",
                        "stack_usage": twin,
                        "assembly": os.path.join(directory, "predicates.cpp.s")}
            # (Before any of its files is looked for: there is no record
            # next to this one.)
            with self.assertRaises(budgets.Problem) as refused:
                budgets.measure_library(manifest)
            self.assertIn("names a second compilation of the library with -fstack-usage",
                          str(refused.exception))
            # The control's second compilation is named in every such tree.
            del manifest["stack_usage"], manifest["assembly"]
            manifest["control_stack_usage"] = "nowhere/control.cpp.o"
            result, _ = budgets.measure_library(manifest)
            self.assertFalse(result["frames"]["available"])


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
        # Two legs whose flags differ and whose numbers do not (the CI has
        # such pairs) are one line of the output, and what it says is what
        # the command leaves in the file against what was there.
        first, second = measurement(), measurement()
        first["configuration"]["flags"] = "-O3 -DNDEBUG -march=x86-64"
        self.record(first, second)
        status, file = self.record(first, second)
        self.assertEqual(status, 0)
        printed = self.printed.getvalue()
        self.assertEqual(printed.count("recorded: "), 1, printed)
        self.assertIn("recorded: gcc-15/linux-x86-64/baseline (2 measurements, the same "
                      "numbers): the entry is unchanged", printed)
        self.assertEqual(file["configurations"]["gcc-15/linux-x86-64/baseline"]["flags"],
                         "-O3 -DNDEBUG")
        status, file = self.record(measurement(code=120000), measurement(code=120004))
        self.assertEqual(status, 1)
        self.assertIn("two legs with one configuration must measure the same",
                      self.printed.getvalue())

    def test_a_new_configuration_and_a_dropped_one(self):
        new = measurement(configuration=configuration("clang-21/linux-arm64/baseline", "21.1.0"))
        status, file = self.record(new, extra=["--drop", "gcc-15/linux-x86-64/baseline"])
        self.assertEqual(status, 0)
        self.assertEqual(list(file["configurations"]), ["clang-21/linux-arm64/baseline"])

    def test_a_changed_header_is_refused_without_accept_interface(self):
        changed = measurement(code=120000)
        changed["header"]["c"]["lines"] += 4
        changed["header"]["c"]["names"].append("size_t")
        status, file = self.record(changed)
        self.assertEqual(status, 1)
        printed = self.printed.getvalue()
        self.assertIn("NOT RECORDED", printed)
        self.assertIn("the header as C: lines 19, recorded 15", printed)
        self.assertIn("the header as C: names are not the recorded ones; 1 new (size_t)", printed)
        self.assertIn("--accept-interface", printed)
        # Nothing of the measurement was recorded: not the header, not a number.
        self.assertEqual(file["header"]["c"]["lines"], 15)
        self.assertEqual(file["configurations"]["gcc-15/linux-x86-64/baseline"]["metrics"]
                         ["code.total"]["recorded"], 100000)
        status, file = self.record(changed, extra=["--accept-interface"])
        self.assertEqual(status, 0, self.printed.getvalue())
        self.assertEqual(file["header"]["c"]["lines"], 19)
        self.assertEqual(file["header"]["c"]["names"], ["f", "size_t"])
        self.assertEqual(budgets.judge(file, changed, True)[0], "passed")

    def test_accept_interface_records_one_interface(self):
        # Two legs that do not agree about the header: the first is taken,
        # the second is refused and says which one it differs from.
        first = measurement()
        first["header"]["cxx"]["bytes"] = 2400
        second = measurement(configuration=configuration("clang-21/linux-arm64/baseline", "21.1"))
        status, file = self.record(first, second, extra=["--accept-interface"])
        self.assertEqual(status, 1)
        self.assertIn("differs from the interface taken from", self.printed.getvalue())
        self.assertEqual(file["header"]["cxx"]["bytes"], 2400)
        self.assertNotIn("clang-21/linux-arm64/baseline", file["configurations"])

    def test_names_that_differ_from_one_build_to_the_next(self):
        # MSVC names an anonymous namespace by a hash of the source's path.
        def msvc(hash_of_path):
            made = measurement(configuration=configuration("msvc-19.52/windows-x86-64/baseline",
                                                           "19.52.37029.0"))
            inner = f"?insphereexact@?A0x{hash_of_path}@@YANPEBN0000@Z"
            made["frames"]["all"] = {"shewchuk_f": 48, inner: 4000}
            made["frames"]["largest"]["function"] = inner
            made["frames"]["chain"]["shewchuk_f"]["path"] = [["shewchuk_f", 48], [inner, 4000]]
            return made

        status, file = self.record(msvc("3cd068e2"))
        self.assertEqual(status, 0)
        with open(self.file) as written:
            first = written.read()
        self.assertIn("?insphereexact@?A0x@@YANPEBN0000@Z", first)
        self.assertNotIn("3cd068e2", first)
        status, file = self.record(msvc("9fd2798b"))
        self.assertEqual(status, 0)
        with open(self.file) as written:
            self.assertEqual(written.read(), first)
        self.assertIn("msvc-19.52/windows-x86-64/baseline: the entry is unchanged",
                      self.printed.getvalue())

    def test_what_record_says_changed(self):
        made = measurement(code=120000)
        made["frames"]["all"]["new"] = 40
        made["frames"]["external"] = ["bzero"]
        status, file = self.record(made)
        self.assertEqual(status, 0)
        printed = self.printed.getvalue()
        self.assertIn("code.total 100,000 -> 120,000", printed)
        self.assertIn("frame.rank.03 32 -> 40", printed)
        self.assertIn("frame.rank.04 32 (new)", printed)
        self.assertIn("besides the numbers: calls_out_of_the_library, largest_frames", printed)

    def test_a_measurement_of_another_version_of_the_tool_is_refused(self):
        # A chain of schema 1 had no red zone: the numbers are not comparable.
        old = measurement(code=120000)
        old["schema"] = 1
        status, file = self.record(old)
        self.assertEqual(status, 1)
        self.assertIn("measured by another version of this tool (schema 1, this is "
                      f"{budgets.SCHEMA})", self.printed.getvalue())
        self.assertEqual(file["configurations"]["gcc-15/linux-x86-64/baseline"]["metrics"]
                         ["code.total"]["recorded"], 100000)


# --- The control: a real measurement of tests/budgets/control.cpp ----------------

EXPORTED = ["shewchuk_budget_control_address", "shewchuk_budget_control_calls_out",
            "shewchuk_budget_control_entry", "shewchuk_budget_control_recursion",
            "shewchuk_budget_control_red_zone", "shewchuk_budget_control_switch",
            "shewchuk_budget_control_tail", "shewchuk_budget_control_through_pointer",
            "shewchuk_budget_control_through_variable"]
PLANTED = 100000
RED_ZONE_LOCALS = 48


def control(manifest_path):
    manifest = budgets.read_manifest(manifest_path)
    manifest["work"] = os.path.join(manifest["work"], "control")
    os.makedirs(manifest["work"], exist_ok=True)
    result, arch = budgets.measure_library(manifest, "control_")
    made = {"schema": budgets.SCHEMA, "configuration": budgets.configuration_of(manifest, arch),
            "gated": True, "not_gated_reason": None}
    made.update(result)
    made["header"] = budgets.measure_header(manifest)
    # In a coverage tree the library carries counters and the control does
    # not: its configuration is not that of an instrumented library, and the
    # rules below are asked about a build type, not about such a tree.
    made["configuration"]["coverage"] = ""
    frames = made["frames"]
    failed = []

    def check(condition, text):
        print(("ok      " if condition else "FAILED  ") + text)
        if not condition:
            failed.append(text)

    key = made["configuration"]["key"]
    msvc = made["configuration"]["family"] == "msvc"
    print(f"control: {key}, build type {made['configuration']['build_type']}")
    if msvc:
        check(re.match(r"msvc-\d+\.\d+/", key) is not None,
              "the configuration of MSVC has the minor version (the major has been 19 since "
              f"2015): {key}")
    if not frames.get("available"):
        # A sanitizer build, whose runtime also adds symbols of its own, or a
        # compiler whose frames the tool cannot read.
        print(f"SKIPPED: frames are not measured in this build: {frames.get('reason')}")
        return budgets.EXIT_SKIPPED
    check(made["exported"] == EXPORTED and not made["exported_data"],
          f"the exported functions are the nine of the control: {made['exported']}"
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

    # The red zone: 128 bytes below the stack pointer that the System V ABI
    # of x86-64 gives a function, and that no frame counts.
    zone, below = frames["red_zone"], frames["below_stack_pointer"]
    expected = 128 if arch == "x86-64" and made["configuration"]["system"] != "windows" else 0
    check(zone == expected, f"the red zone of this target is {expected} bytes: {zone}")
    red = "shewchuk_budget_control_red_zone"
    if msvc:
        print("note    no assembly is read for this compiler; its ABI has no red zone")
    elif zone and optimized:
        check(every[red] == word,
              f"a function that calls nothing keeps its {RED_ZONE_LOCALS} bytes of locals in "
              f"the red zone: the compiler's frame is the return address alone, {word} bytes: "
              f"{every[red]}")
        check(RED_ZONE_LOCALS <= below.get(red, 0) <= zone,
              f"and the tool sees it reach below the stack pointer, by {RED_ZONE_LOCALS} to "
              f"{zone} bytes: {below.get(red, 0)}")
    elif zone:
        print(f"note    not optimized: the locals of the leaf may be anywhere (frame "
              f"{every[red]}, seen below the stack pointer: {below.get(red, 0)})")
    else:
        check(not below, "no function reaches below the stack pointer on a target without a "
              f"red zone: {below or 'none'}")
        check(every[red] >= RED_ZONE_LOCALS + word,
              f"the {RED_ZONE_LOCALS} bytes of locals of the leaf are in its frame: {every[red]}")
    # (GCC for 32-bit x86 lets the function call its thunk for the program
    # counter, a helper with a frame of 4 bytes: then that is on the path.)
    below_red = frames["chain"].get(red, {"bytes": None, "path": []})
    helpers = [step for step, _ in below_red["path"][1:]]
    check(below_red["path"][:1] == [[red, every[red]]] and
          all(budgets.COMPILER_HELPERS.match(step) for step in helpers) and
          below_red["bytes"] == sum(size for _, size in below_red["path"]) + zone,
          f"the chain below that function is its frame"
          + (f", a helper of the compiler ({', '.join(helpers)})" if helpers else "")
          + f" and the red zone: {below_red['bytes']} = "
          + " + ".join(str(size) for _, size in below_red["path"]) + f" + {zone}")
    entry = "shewchuk_budget_control_entry"
    chain = frames["chain"].get(entry, {"bytes": None, "path": []})
    check([step for step, _ in chain["path"]] == [entry, big, leaf],
          f"the chain below the entry is entry -> big -> leaf: "
          f"{' -> '.join(step for step, _ in chain['path'])}")
    check(chain["bytes"] == every[entry] + every[big] + every[leaf] + zone,
          f"and as deep as the three frames together"
          + (" and the red zone" if zone else "") + f": {chain['bytes']} = "
          f"{every[entry]} + {every[big]} + {every[leaf]}" + (f" + {zone}" if zone else ""))

    # What makes a chain meaningless.
    findings = [problem for problem in frames["problems"]
                if release or "byte for byte" not in problem]
    problems = "\n".join(findings)
    for problem in findings:
        print("  finding: " + problem)
    planted = {
        "register": "a call through a pointer in shewchuk_budget_control_through_pointer",
        "tail": "a call through a pointer in shewchuk_budget_control_tail",
        "stored": "a call through a pointer in shewchuk_budget_control_address",
        "variable": "a call through a pointer in shewchuk_budget_control_through_variable",
        "address": f"the address of {other} is taken",
        "recursion": "recursion: "}
    hook = "shewchuk_budget_control_hook"
    if msvc:
        print("note    a call through a register has no relocation: this compiler's objects "
              "do not show it (docs/budgets.md)")
        # Through memory at a symbol there is a relocation, if the compiler
        # writes the call that way; if it loads the pointer first, the load
        # names the variable.
        check(planted["variable"] in problems or hook in frames["external"],
              "the call through a pointer kept in a variable outside the library is reported, "
              f"or the variable is among the symbols outside the library: "
              f"{'reported' if planted['variable'] in problems else 'the variable is listed'}")
        # Which of the two it is depends on the code the compiler chose. Say
        # what it chose: the bytes in front of each reference to the variable
        # (ff 15: a call through the memory at the symbol; 48 8b 05: a load
        # into rax, which a call through the register follows).
        for _, body, parsed in budgets.load_library(manifest["control_library"]).values():
            indexes = {symbol["index"] for symbol in parsed["symbols"] if symbol["name"] == hook}
            for section in parsed["sections"]:
                if section["kind"] != "code":
                    continue
                for offset, index, _ in budgets.coff_relocations(parsed, section):
                    if index in indexes:
                        at = section["offset"] + offset
                        print(f"note    the code refers to {hook} behind the bytes "
                              f"{body[max(section['offset'], at - 3):at].hex(' ')}")
    else:
        check(planted["register"] in problems, "the call through a pointer is found")
        check(planted["tail"] in problems,
              "and so is the tail call through a pointer, in the assembly a jump through a "
              "register")
        check(planted["stored"] in problems,
              "and the call through a pointer kept in a variable of the library")
        check(planted["variable"] in problems,
              "and the call through a pointer kept in a variable outside the library")
        check(hook in frames["external"],
              "which is then among the symbols outside the library that the code refers to")
    check("shewchuk_budget_control_switch" not in problems,
          f"a switch is no call through a pointer ({frames['indirect_jumps']} of its jumps "
          "go through a table in this build)")
    check(planted["address"] in problems, "the address taken is found")
    check(planted["recursion"] in problems and even in problems and odd in problems,
          "the recursion is found")
    check("shewchuk_budget_control_recursion" not in frames["chain"],
          "and the function that reaches it has no chain")
    others = [problem for problem in findings
              if not any(text in problem for text in planted.values())]
    if optimized:
        check(not others, f"no finding besides the planted ones: {others or 'none'}")
    else:
        print(f"note    not optimized: {len(others)} findings besides the planted ones")
    check("shewchuk_budget_control_outside" in frames["external"],
          "a function outside the library that the code calls is among the symbols outside "
          f"the library: {', '.join(frames['external'])}")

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
        file = {"schema": budgets.SCHEMA, "policy": policy, "notes": [],
                "exported": measured["exported"], "header": copy.deepcopy(measured["header"]),
                "configurations": {}}
        file["configurations"][measured["configuration"]["key"]] = budgets.entry_of(file, measured)
        return file

    result, text = verdict(file_for(clean), clean)
    check(result == "passed", f"the gate passes the budgets recorded from this measurement: "
          f"{result}")
    check(re.search(r"\?A0x[0-9a-f]{8}", json.dumps(file_for(clean))) is None,
          "no name recorded for this build carries the hash of a path")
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
            ("frame.rank.02", 4096, "BELOW THE FLOOR"),
            (f"frame.chain.{entry}", 1000, "OVER THE BUDGET"),
            (f"frame.chain.{red}", (below_red["bytes"] or 0) + 64, "BELOW THE FLOOR"),
            (f"frame.entry.{entry}", every[entry] + 4096, "BELOW THE FLOOR"),
            ("code.total", clean["code"]["total"] // 2, "OVER THE BUDGET"),
            ("code.total", clean["code"]["total"] * 2, "BELOW THE FLOOR")):
        result, text = verdict(with_recorded(metric, value), clean)
        row = [line for line in text.splitlines() if line.startswith(metric + " ")]
        check(result == "failed" and row and expected in row[0],
              f"a budget recorded for {metric} = {value:,} fails: {' '.join(row[0].split()) if row else text}")
    # A frame of 8 KB in a function that no chain of an exported function
    # passes: no chain and no entry frame moves, the ranks do.
    grown = copy.deepcopy(clean)
    grown["frames"]["all"][other] = 8192
    result, text = verdict(file_for(clean), grown)
    rows = [" ".join(line.split()) for line in text.splitlines() if "OVER THE BUDGET" in line]
    check(result == "failed" and rows and all(row.startswith("frame.rank.") for row in rows),
          f"a frame that grows where no chain passes fails, on the ranks alone: {rows[:1]}")
    file = file_for(clean)
    file["configurations"][key]["calls_out_of_the_library"] = [
        name for name in file["configurations"][key]["calls_out_of_the_library"]
        if name != "shewchuk_budget_control_outside"]
    result, text = verdict(file, clean)
    check(result == "failed" and "1 new (shewchuk_budget_control_outside)" in text,
          "a symbol outside the library that is referred to and not recorded fails")
    file = file_for(clean)
    file["exported"] = EXPORTED[:-1]
    result, text = verdict(file, clean)
    check(result == "failed" and "new: shewchuk_budget_control_through_variable" in text,
          "a function that is exported and not recorded fails")
    file = file_for(clean)
    file["header"]["c"]["lines"] += 1
    file["header"]["cxx"]["names"] = file["header"]["cxx"]["names"][:-1]
    result, text = verdict(file, clean)
    check(result == "failed" and "the header as C: lines" in text and
          "the header as C++: names" in text, "a header that is not the recorded one fails")
    other_header = file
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
    # (The control has the sanitizers of the tree, which come first.)
    reason = "a sanitizer build" if debug["configuration"]["sanitize"] else \
        "the build type is 'Debug'"
    check(result == "skipped" and f"NOT GATED: {reason}" in text
          and "OVER THE BUDGET" not in text,
          "a build that is not Release is not gated: skipped, whatever its numbers, and "
          f"compared with nothing (the reason given: {reason})")
    result, text = verdict(other_header, debug)
    check(result == "failed" and "compared in every build" in text,
          "but the header is compared in every build: another one fails there too")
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
