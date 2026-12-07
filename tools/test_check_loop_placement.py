#!/usr/bin/env python3
"""Tests of tools/check_loop_placement.py on made-up input. Standard library only.

    test_check_loop_placement.py        ctest: bench.loop_placement_tool

Nothing is compiled or linked: the symbol tables and the disassemblies are
written here, in the two dialects the script reads (LLVM's objdump, as on
macOS, and GNU's), and their verdicts are known by construction. This is the
negative control of the script that needs no compiler; the one that has a
compiler is negative_control.loop_placement.
"""
import contextlib
import io
import re
import unittest
from unittest import mock

import check_loop_placement as check
import check_row_alignment as reading

PREFIX = "__ZN14shewchuk_bench12_GLOBAL__N_1"
NAMES = [f"{kind}_{predicate}"
         for kind in ("throughput", "latency", "sign_sum", "sign_branch", "value_branch")
         for predicate in ("orient2d", "orient3d", "incircle", "insphere")]


def symbol(name):
    return f"{PREFIX}{len(name)}{name}ERKN13shewchuk_test14ImplementationEPKdm"


def render(entry, program, dialect="llvm"):
    """The disassembly of a function at `entry`. An instruction is its text, or (mnemonic,
    target as an offset from `entry` in bytes) for a branch."""
    lines = [f"{entry:016x} <f>:"]
    for index, instruction in enumerate(program):
        address = entry + 4 * index
        if isinstance(instruction, tuple):
            mnemonic, offset = instruction
            operands = {"cbz": "x19, ", "cbnz": "x19, ", "tbz": "w0, #0x1f, ", "tbnz": "w0, #31, "}
            label = (f"0x{entry + offset:x} <f+0x{offset:x}>" if dialect == "llvm"
                     else f"{entry + offset:x} <f+0x{offset:x}>")
            text = f"{mnemonic}\t{operands.get(mnemonic, '')}{label}"
            if dialect == "gnu" and mnemonic.startswith("b."):
                text += "  // b.any"
        else:
            text = instruction
        where = f"{address:x}:" if dialect == "llvm" else f"    {address:x}:\t"
        lines.append(f"{where} \t{text}")
    return "\n".join(lines) + "\n"


def placed(loop, prologue=5, slot=0, boundary_offset=256, in_front=()):
    """A function whose loop is placed as bench/placement.h places it: `prologue`
    instructions, the branch to the boundary `boundary_offset` bytes behind the entry, the
    padding, `slot` instructions that do nothing, `in_front` (instructions between the
    boundary and the loop), then `loop`. The targets of the loop's branches count from the
    loop's first instruction, in instructions. Behind the loop: an epilogue."""
    program = ["stp\tx29, x30, [sp, #-0x10]!"] * prologue + [("b", boundary_offset)]
    program += ["nop"] * (boundary_offset // 4 - len(program))
    program += ["nop"] * slot + list(in_front)
    start = len(program)
    for instruction in loop:
        if isinstance(instruction, tuple):
            program.append((instruction[0], 4 * (start + instruction[1])))
        else:
            program.append(instruction)
    return program + ["mov\tx0, x22", "ret"]


# The summing loop of the first test, as clang writes it by itself: 11 instructions, the
# call the fourth, the closing branch the last, seven of them behind the call.
SUMMING = ["add\tx1, x20, #0x10", "add\tx2, x20, #0x20", "mov\tx0, x20", "blr\tx21",
           "fcmp\td0, #0.0", "cset\tw8, mi", "cinc\tx9, x22, gt", "sub\tx22, x9, x8",
           "add\tx20, x20, #0x30", "subs\tx19, x19, #0x1", ("b.ne", 0)]
# The same loop as the harness has it with clang: the instruction that does nothing
# (SHEWCHUK_BENCH_BEHIND_THE_CALL) is the eighth behind the call.
SUMMING_CLANG = SUMMING[:8] + ["nop"] + SUMMING[8:]
# The same loop as GCC 16 writes it. With the pointer held behind the call
# (SHEWCHUK_BENCH_BEHIND_THE_CALL): 12 instructions, eight of them behind the call.
SUMMING_GCC = ["add\tx1, x19, #0x10", "mov\tx0, x19", "add\tx2, x19, #0x20", "blr\tx22",
               "fcmpe\td0, #0.0", "cset\tw1, gt", "cset\tw0, mi", "sub\tw1, w1, w0",
               "add\tx21, x21, w1, sxtw", "subs\tx20, x20, #0x1", "add\tx19, x19, #0x30",
               ("b.ne", 0)]
# Without it GCC advances the pointer in front of the call: seven behind the call.
SUMMING_GCC_AHEAD = ["add\tx1, x19, #0x10", "mov\tx0, x19", "add\tx2, x19, #0x20",
                     "add\tx19, x19, #0x30", "blr\tx22", "fcmpe\td0, #0.0", "cset\tw1, gt",
                     "cset\tw0, mi", "sub\tw1, w1, w0", "add\tx21, x21, w1, sxtw",
                     "subs\tx20, x20, #0x1", ("b.ne", 0)]
# The summing loop of `incircle` in the harness before the loops had their place, as GCC 16
# wrote it: an index that counts up, the sum in x19 and the pointer in x20, which a
# function saves as one pair (issue #143).
SUMMING_GCC_BEFORE = ["add\tx1, x20, #0x10", "mov\tx0, x20", "add\tx3, x20, #0x30",
                      "add\tx2, x20, #0x20", "blr\tx22", "fcmpe\td0, #0.0", "add\tx23, x23, #0x1",
                      "cset\tw0, gt", "cset\tw1, mi", "add\tx20, x20, #0x40", "sub\tw0, w0, w1",
                      "add\tx19, x19, w0, sxtw", "cmp\tx21, x23", ("b.ne", 0)]
# The summing loops of the sign-returning functions, as GCC 16 and the clangs write them.
SIGN_SUMMING_GCC = ["add\tx2, x19, #0x20", "add\tx1, x19, #0x10", "mov\tx0, x19",
                    "add\tx19, x19, #0x30", "blr\tx22", "add\tx21, x21, w0, sxtw",
                    "subs\tx20, x20, #0x1", ("b.ne", 0)]
SIGN_SUMMING_CLANG = ["add\tx1, x20, #0x10", "add\tx2, x20, #0x20", "mov\tx0, x20", "blr\tx21",
                      "add\tx22, x22, w0, sxtw", "add\tx20, x20, #0x30", "subs\tx19, x19, #0x1",
                      ("b.ne", 0)]


def renamed(loop, registers):
    """`loop` with its general registers renumbered: {19: 21, 21: 19} exchanges two."""
    def rename(text):
        return re.sub(r"\b([xw])(\d+)\b", lambda found: found.group(1) + str(
            registers.get(int(found.group(2)), int(found.group(2)))), text)
    return [instruction if isinstance(instruction, tuple) else rename(instruction)
            for instruction in loop]


# The branching loop as clang writes it: the block that is executed first is the fourth of
# its five, and the function branches to it.
BRANCHING = ["mov\tx8, x23", "add\tx23, x23, #0x1", "mov\tx9, x25",       # a positive result
             "and\tx8, x8, #0x3ff", "str\tw27, [x9, x8, lsl #2]",          # the store
             "add\tx27, x27, #0x1", "add\tx0, x22, #0x10", "cmp\tx20, x27", ("b.eq", 20),
             "add\tx22, x0, #0x20", "add\tx1, x0, #0x10", "mov\tx2, x22", "blr\tx21",
             "cmp\tw0, #0x1", ("b.ge", 0), ("tbz", 5),
             "mov\tx8, x24", "add\tx24, x24, #0x1", "mov\tx9, x26", ("b", 3)]


def loop_of(length, call=3):
    """A summing loop of `length` instructions with its call at instruction `call`."""
    body = ["add\tx20, x20, #0x30"] * (length - 1) + [("b.ne", 0)]
    body[call] = "blr\tx21"
    return body


def verdict(program, entry=0x100012000, name="throughput_orient2d", structure_only=False,
            dialect="llvm", behind_the_call=None):
    """(whether the function passes, what the script printed for it)."""
    printed = []
    instructions = reading.parse_disassembly(render(entry, program, dialect))
    passed = check.check_function(name, instructions, printed.append, structure_only,
                                  behind_the_call)
    return passed, "\n".join(printed)


class Reading(unittest.TestCase):
    def test_the_functions_with_a_timed_loop_are_found_by_their_names(self):
        table = "\n".join(
            [f"{0x100010000 + 0x400 * index:016x} t {symbol(name)}" for index, name in enumerate(NAMES)]
            + ["0000000100009000 T __ZN14shewchuk_bench10run_kernelERKN13shewchuk_test14Impl",
               "0000000100020000 t " + symbol("throughput_orient2d") + ".cold",
               "0000000100021000 t __ZN14shewchuk_bench11draw_placesERN13shewchuk_test3RngEPjm"])
        found = check.timed_functions(reading.parse_functions(table))
        self.assertEqual([name for _, _, name in found], NAMES)
        self.assertEqual(found[0][:2], (0x100010000, 0x100010400))

    def test_the_marker_is_a_branch_over_nothing_but_padding(self):
        program = placed(SUMMING, prologue=5)
        instructions = reading.parse_disassembly(render(0x100012000, program))
        self.assertEqual(check.markers(instructions), [(0x100012014, 0x100012100)])
        # A branch to the next instruction: the boundary needed no padding.
        program = placed(SUMMING, prologue=63)
        instructions = reading.parse_disassembly(render(0x100012000, program))
        self.assertEqual(check.markers(instructions), [(0x1000120fc, 0x100012100)])
        # A forward branch over instructions is the compiler's own.
        program = ["mov\tx0, x1", ("b", 16), "add\tx0, x0, #0x1", "nop", "ret"]
        self.assertEqual(check.markers(reading.parse_disassembly(render(0x1000, program))), [])

    def test_both_dialects_give_the_same_verdict(self):
        for dialect in ("llvm", "gnu"):
            passed, text = verdict(placed(SUMMING), dialect=dialect)
            self.assertTrue(passed, text)
            self.assertIn("the loop at +0 to +10 of its block, its call at +3, back at +10", text)
            passed, text = verdict(placed(loop_of(17)), dialect=dialect)
            self.assertFalse(passed, dialect)


class Loops(unittest.TestCase):
    def test_a_loop_is_what_can_be_reached_again(self):
        instructions = reading.parse_disassembly(render(0x100012000, placed(BRANCHING, slot=6,
                                                                              in_front=[("b", 0)])))
        # in_front's branch counts from the entry: put the real one in by hand below.
        boundary = 0x100012100
        program = placed(BRANCHING, slot=6)
        program.insert(64 + 6, ("b", 4 * (64 + 6 + 1 + 9)))   # to the block with the call
        for index in range(64 + 7, len(program)):                # the loop moved by one
            if isinstance(program[index], tuple):
                program[index] = (program[index][0], program[index][1] + 4)
        instructions = reading.parse_disassembly(render(0x100012000, program))
        loop = check.loop_behind(boundary, instructions)
        self.assertEqual(min(loop), boundary + 4 * 7)
        self.assertEqual(max(loop), boundary + 4 * 26)
        self.assertEqual(len(loop), 20)

    def test_the_block_behind_a_call_that_does_not_return_is_not_executed_next(self):
        # As clang lays the function out: behind the loop the check of the stack protector,
        # whose failure is a direct call, and behind that call a block of the code in front
        # of the loop, which ends with a branch back in front of the marker.
        program = placed(SUMMING, prologue=5)
        end = len(program)
        program[3] = ("b.ne", 4 * (end + 1))                 # to the block behind the call
        program += ["bl\t0x1000cd0a4 <___stack_chk_fail>", "sub\tw9, w13, w10", ("b", 16)]
        instructions = reading.parse_disassembly(render(0x100012000, program))
        loop = check.loop_behind(0x100012100, instructions)
        self.assertEqual((min(loop), max(loop), len(loop)), (0x100012100, 0x100012128, 11))
        passed, text = verdict(program)
        self.assertTrue(passed, text)

    def test_a_loop_with_a_direct_call_is_not_a_timed_loop(self):
        body = list(SUMMING)
        body[3] = "bl\t0x100003f00 <_shewchuk_orient2d>"
        passed, text = verdict(placed(body))
        self.assertFalse(passed)
        self.assertIn("no loop behind the boundary", text)

    def test_straight_code_is_no_loop(self):
        program = placed(["add\tx0, x0, #0x1", "blr\tx21", "add\tx0, x0, #0x1"])
        instructions = reading.parse_disassembly(render(0x100012000, program))
        self.assertEqual(check.loop_behind(0x100012100, instructions), set())


class Verdicts(unittest.TestCase):
    def test_a_loop_in_its_line_passes(self):
        for length in range(5, 16):
            passed, text = verdict(placed(loop_of(length)))
            self.assertTrue(passed, text)

    def test_the_branching_loop_passes_at_its_slot(self):
        program = placed(BRANCHING, slot=6)
        program.insert(64 + 6, ("b", 4 * (64 + 6 + 1 + 9)))
        for index in range(64 + 7, len(program)):
            if isinstance(program[index], tuple):
                program[index] = (program[index][0], program[index][1] + 4)
        passed, text = verdict(program, name="sign_branch_orient2d")
        self.assertTrue(passed, text)
        self.assertIn("the loop at +7 to +26 of its block, its call at +19, back at +21, +22, +26",
                      text)

    def test_the_same_loop_right_behind_the_boundary_is_refused(self):
        # Without the six instructions in front, the branch for a zero result is the first
        # instruction of the second line of the block.
        program = placed(BRANCHING, slot=0)
        program.insert(64, ("b", 4 * (64 + 1 + 9)))
        for index in range(65, len(program)):
            if isinstance(program[index], tuple):
                program[index] = (program[index][0], program[index][1] + 4)
        passed, text = verdict(program, name="sign_branch_orient2d")
        self.assertFalse(passed)
        self.assertIn("at +16, which goes back, is the first instruction of a 64-byte line", text)

    def test_a_closing_branch_at_the_start_of_a_line_is_refused(self):
        passed, text = verdict(placed(loop_of(17)))
        self.assertFalse(passed)
        self.assertIn("at +16, which goes back, is the first instruction of a 64-byte line", text)
        # One instruction further on it is not.
        self.assertTrue(verdict(placed(loop_of(17), slot=1))[0])
        self.assertTrue(verdict(placed(loop_of(18)))[0])
        # The third and the fourth line of the block.
        self.assertFalse(verdict(placed(loop_of(33)))[0])
        self.assertFalse(verdict(placed(loop_of(49)))[0])

    def test_a_closing_branch_at_the_end_of_the_block_is_refused(self):
        passed, text = verdict(placed(loop_of(64)))
        self.assertFalse(passed)
        self.assertIn("is the last instruction of the block: in front of a 4 KiB boundary in one "
                      "link of 16", text)
        self.assertTrue(verdict(placed(loop_of(63)))[0])

    def test_structure_only_lists_the_two_places_and_passes(self):
        passed, text = verdict(placed(loop_of(17)), structure_only=True)
        self.assertTrue(passed)
        self.assertIn("NOT JUDGED (--structure-only)", text)
        # ... and still refuses what a 4 KiB boundary can cut.
        self.assertFalse(verdict(placed(loop_of(66)), structure_only=True)[0])

    def test_the_instructions_behind_the_call_are_counted(self):
        # Listed for the summing loop of the standard suite, whatever is asked for.
        passed, text = verdict(placed(SUMMING_GCC))
        self.assertTrue(passed, text)
        self.assertIn("its call at +3, back at +11, 8 behind the call", text)
        passed, text = verdict(placed(SUMMING_GCC_AHEAD))
        self.assertTrue(passed, text)
        self.assertIn("its call at +4, back at +11, 7 behind the call", text)
        # Judged with --behind-the-call: eight pass, seven do not.
        self.assertTrue(verdict(placed(SUMMING_GCC), behind_the_call=8)[0])
        passed, text = verdict(placed(SUMMING_GCC_AHEAD), behind_the_call=8)
        self.assertFalse(passed)
        self.assertIn("the loop has 7 instructions behind its call, fewer than 8", text)
        self.assertIn("<-- REFUSED", text)
        # The clangs' loop has seven by itself and is refused; with the instruction that
        # does nothing it has eight.
        passed, text = verdict(placed(SUMMING), behind_the_call=8)
        self.assertFalse(passed)
        self.assertIn("its call at +3, back at +10, 7 behind the call", text)
        self.assertTrue(verdict(placed(SUMMING), behind_the_call=7)[0])
        passed, text = verdict(placed(SUMMING_CLANG), behind_the_call=8)
        self.assertTrue(passed, text)
        self.assertIn("its call at +3, back at +11, 8 behind the call", text)
        # Both dialects.
        self.assertFalse(verdict(placed(SUMMING_GCC_AHEAD), behind_the_call=8, dialect="gnu")[0])
        self.assertTrue(verdict(placed(SUMMING_GCC), behind_the_call=8, dialect="gnu")[0])

    def test_the_count_is_for_the_loop_of_the_standard_suite_alone(self):
        # The summing loop of the sign-returning functions is shorter, and nothing was
        # measured about its length.
        for name in ("sign_sum_orient2d", "latency_orient2d", "value_branch_orient2d"):
            passed, text = verdict(placed(SUMMING_GCC_AHEAD), name=name, behind_the_call=8)
            self.assertTrue(passed, text)
            self.assertNotIn("behind the call", text)

    def test_structure_only_lists_the_count_and_passes(self):
        passed, text = verdict(placed(SUMMING_GCC_AHEAD), behind_the_call=8, structure_only=True)
        self.assertTrue(passed, text)
        self.assertIn("the loop has 7 instructions behind its call, fewer than 8", text)
        self.assertIn("NOT JUDGED (--structure-only)", text)

    def test_a_loop_that_leaves_its_block_is_refused(self):
        passed, text = verdict(placed(loop_of(12), slot=60))
        self.assertFalse(passed)
        self.assertIn("outside its block of 256 bytes: a link can put a 4 KiB boundary inside it",
                      text)
        self.assertTrue(verdict(placed(loop_of(12), slot=50))[0])

    def test_a_loop_that_starts_in_front_of_its_boundary_is_refused(self):
        # The compiler put a block of the loop in front of the marker.
        program = (["add\tx20, x20, #0x30", ("b", 4 * 66)] + ["stp\tx29, x30, [sp, #-0x10]!"] * 3
                   + [("b", 256)])
        program += ["nop"] * (64 - len(program))
        program += ["add\tx1, x20, #0x10", "blr\tx21", "subs\tx19, x19, #0x1", ("b.ne", 0),
                    "mov\tx0, x22", "ret"]
        # +66 is the subs: the block at the entry is part of the loop.
        passed, text = verdict(program)
        self.assertFalse(passed)
        self.assertIn("the loop starts 256 bytes in front of its boundary", text)

    def test_a_function_without_the_marker_is_refused(self):
        program = ["stp\tx29, x30, [sp, #-0x10]!"] * 5 + [
            "add\tx1, x20, #0x10", "blr\tx21", "subs\tx19, x19, #0x1", ("b.ne", 20), "ret"]
        passed, text = verdict(program)
        self.assertFalse(passed)
        self.assertIn("0 branches to a boundary", text)

    def test_two_markers_are_refused(self):
        program = placed(SUMMING)
        program[2] = ("b", 12)
        passed, text = verdict(program)
        self.assertFalse(passed)
        self.assertIn("2 branches to a boundary", text)

    def test_a_block_that_is_not_aligned_is_refused(self):
        passed, text = verdict(placed(SUMMING), entry=0x100012040)
        self.assertFalse(passed)
        self.assertIn("the boundary lies 64 bytes behind a multiple of 256", text)

    def test_a_loop_without_a_call_or_with_two_is_refused(self):
        body = ["add\tx20, x20, #0x30"] * 6 + [("b.ne", 0)]
        passed, text = verdict(placed(body))
        self.assertFalse(passed)
        self.assertIn("the loop has 0 calls, not one", text)
        body[1] = body[3] = "blr\tx21"
        passed, text = verdict(placed(body))
        self.assertFalse(passed)
        self.assertIn("the loop has 2 calls, not one", text)

    def test_no_loop_behind_the_boundary_is_refused(self):
        passed, text = verdict(placed(["add\tx0, x0, #0x1", "blr\tx21"]))
        self.assertFalse(passed)
        self.assertIn("no loop behind the boundary", text)


class Registers(unittest.TestCase):
    """Point 7: the registers of the sum and of the pointer of a summing loop."""

    def registers(self, loop):
        """(the registers of the sum, of the pointer) of a loop as the tests write one."""
        texts = [" ".join((instruction[0] if isinstance(instruction, tuple) else instruction)
                          .split()) for instruction in loop]
        call = next(index for index, text in enumerate(texts) if text.startswith("blr"))
        return check.summing_registers(texts, call)

    def test_the_registers_of_the_loops_as_the_compilers_write_them(self):
        self.assertEqual(self.registers(SUMMING), ({22}, {20}))
        self.assertEqual(self.registers(SUMMING_CLANG), ({22}, {20}))
        self.assertEqual(self.registers(SUMMING_GCC), ({21}, {19}))
        # The pointer advanced in front of the call: it is still x19 that the arguments
        # of the next call come from.
        self.assertEqual(self.registers(SUMMING_GCC_AHEAD), ({21}, {19}))
        self.assertEqual(self.registers(SIGN_SUMMING_GCC), ({21}, {19}))
        self.assertEqual(self.registers(SIGN_SUMMING_CLANG), ({22}, {20}))
        self.assertEqual(self.registers(SUMMING_GCC_BEFORE), ({19}, {20}))
        passed, text = verdict(placed(SUMMING_GCC))
        self.assertTrue(passed, text)
        self.assertIn("8 behind the call; sum in x21, arguments from x19", text)
        passed, text = verdict(placed(SIGN_SUMMING_CLANG), name="sign_sum_orient2d")
        self.assertTrue(passed, text)
        self.assertIn("back at +7; sum in x22, arguments from x20", text)

    def test_the_sum_next_to_the_pointer_is_refused(self):
        # The loop of the harness before the loops had their place, as GCC 16 wrote it:
        # the sum in x19, the pointer in x20.
        for dialect in ("llvm", "gnu"):
            passed, text = verdict(placed(SUMMING_GCC_BEFORE), dialect=dialect)
            self.assertFalse(passed, text)
            self.assertIn("sum in x19, arguments from x20", text)
            self.assertIn("the sum is in x19 and the pointer in x20, the two registers of one "
                          "pair (x19 and x20)", text)
            self.assertIn("<-- REFUSED", text)
        # The other way round, and in another pair.
        passed, text = verdict(placed(renamed(SUMMING_GCC, {21: 20, 20: 21})))
        self.assertFalse(passed, text)
        self.assertIn("the sum is in x20 and the pointer in x19, the two registers of one pair "
                      "(x19 and x20)", text)
        passed, text = verdict(placed(renamed(SUMMING_GCC, {21: 28, 19: 27})))
        self.assertFalse(passed, text)
        self.assertIn("the two registers of one pair (x27 and x28)", text)
        # The clangs' loop, and the summing loop of the sign-returning functions.
        self.assertFalse(verdict(placed(renamed(SUMMING_CLANG, {22: 19, 19: 22})))[0])
        passed, text = verdict(placed(renamed(SIGN_SUMMING_GCC, {21: 20, 20: 21})),
                               name="sign_sum_insphere", dialect="gnu")
        self.assertFalse(passed, text)
        self.assertIn("the two registers of one pair (x19 and x20)", text)

    def test_the_sum_next_to_another_value_of_the_loop_passes(self):
        # Next to the count (x19 with x20, the pointer in x21) and next to the predicate.
        loop = renamed(SUMMING_GCC, {21: 19, 19: 21})
        self.assertEqual(self.registers(loop), ({19}, {21}))
        self.assertTrue(verdict(placed(loop))[0])
        loop = renamed(SUMMING_GCC, {21: 19, 19: 21, 22: 20, 20: 22})
        self.assertEqual(self.registers(loop), ({19}, {21}))
        self.assertTrue(verdict(placed(loop))[0])

    def test_neighbours_of_two_pairs_pass(self):
        # x20 and x21 are neighbours and not one pair.
        loop = renamed(SUMMING_GCC, {19: 20, 20: 19})
        self.assertEqual(self.registers(loop), ({21}, {20}))
        passed, text = verdict(placed(loop))
        self.assertTrue(passed, text)

    def test_a_sum_that_reaches_the_arguments_is_refused(self):
        # A loop that adds a value computed from the result to its pointer, as the
        # latency loop does: under the name of a summing loop it is refused.
        loop = ["mov\tx0, x19", "blr\tx22", "fmov\tx8, d0", "and\tx8, x8, x23",
                "add\tx21, x21, x8", "add\tx19, x19, #0x30", "add\tx19, x19, x8",
                "subs\tx20, x20, #0x1", ("b.ne", 0)]
        self.assertEqual(self.registers(loop), ({19, 21}, {19, 23}))
        passed, text = verdict(placed(loop))
        self.assertFalse(passed, text)
        self.assertIn("the arguments of a call are computed from x19, which holds a sum of the "
                      "results: every call waits for the result of the call before", text)

    def test_the_registers_are_read_in_the_summing_loops_alone(self):
        for name in ("latency_orient2d", "sign_branch_orient2d", "value_branch_orient2d"):
            passed, text = verdict(placed(SUMMING_GCC_BEFORE), name=name)
            self.assertTrue(passed, text)
            self.assertNotIn("sum in", text)
        for name in ("throughput_incircle", "sign_sum_incircle"):
            self.assertFalse(verdict(placed(SUMMING_GCC_BEFORE), name=name)[0])

    def test_structure_only_lists_the_registers_and_passes(self):
        passed, text = verdict(placed(SUMMING_GCC_BEFORE), structure_only=True)
        self.assertTrue(passed, text)
        self.assertIn("the two registers of one pair (x19 and x20)", text)
        self.assertIn("NOT JUDGED (--structure-only)", text)

    def test_a_summing_loop_of_two_blocks_is_refused(self):
        # A branch inside the loop: what the registers hold depends on the way taken.
        loop = SUMMING_GCC[:9] + [("cbz", 11), "add\tx21, x21, w1, sxtw"] + SUMMING_GCC[9:]
        passed, text = verdict(placed(loop))
        self.assertFalse(passed, text)
        self.assertIn("the loop is not one block, so the registers of its sum and of its pointer "
                      "cannot be read", text)

    def test_a_sum_that_is_kept_in_memory_is_in_no_register(self):
        loop = ["add\tx1, x19, #0x10", "mov\tx0, x19", "blr\tx22", "fcmpe\td0, #0.0",
                "cset\tw1, gt", "cset\tw0, mi", "sub\tw1, w1, w0", "ldr\tx8, [sp, #0x8]",
                "add\tx8, x8, w1, sxtw", "str\tx8, [sp, #0x8]", "subs\tx20, x20, #0x1",
                "add\tx19, x19, #0x30", ("b.ne", 0)]
        self.assertEqual(self.registers(loop), (set(), {19}))
        passed, text = verdict(placed(loop))
        self.assertTrue(passed, text)
        self.assertIn("sum in no saved register, arguments from x19", text)

    def test_what_an_instruction_writes_and_reads(self):
        # The forms of the loops: a comparison writes the flags alone, a conditional
        # instruction reads them, a subtraction that sets the flags writes its register too.
        loop = ["mov\tx0, x19", "blr\tx22", "cmp\tw0, #0x0", "csel\tx23, x24, x25, gt",
                "ccmp\tx23, x26, #0x4, ne", "cinc\tx27, x27, eq", "subs\tx20, x20, #0x1",
                "csinc\tx28, x28, x28, ne", "add\tx19, x19, #0x30", ("b.ne", 0)]
        # x23: from the flags of the result. x27: through the conditional comparison. x28:
        # from the flags of the count, which no result reaches.
        self.assertEqual(self.registers(loop), ({23, 27}, {19}))
        # A store writes no register: what it stores still waits for the result.
        loop = ["mov\tx0, x19", "blr\tx22", "fmov\tx8, d0", "str\tx8, [x23]",
                "add\tx21, x21, x8", "add\tx19, x19, #0x30", "subs\tx20, x20, #0x1", ("b.ne", 0)]
        self.assertEqual(self.registers(loop), ({21}, {19}))
        # A load of a pair writes two.
        loop = ["mov\tx0, x19", "blr\tx22", "ldp\tx23, x24, [x0]", "add\tx19, x19, #0x30",
                "subs\tx20, x20, #0x1", ("b.ne", 0)]
        self.assertEqual(self.registers(loop), ({23, 24}, {19}))
        self.assertEqual(check.registers_of("add x21, x21, w1, sxtw"),
                         [(True, 21), (True, 21), (True, 1)])
        self.assertEqual(check.registers_of("fcmpe d0, #0.0"), [(False, 0)])
        self.assertEqual(check.registers_of("ldp x19, x20, [sp, #0x10]"), [(True, 19), (True, 20)])
        self.assertEqual(check.pair_of(19), "x19 and x20")
        self.assertEqual(check.pair_of(20), "x19 and x20")
        self.assertEqual(check.pair_of(27), "x27 and x28")


class Programs(unittest.TestCase):
    def program(self, names, loop, other=None):
        """(nm output, disassemble) of a program with the functions `names`, each `loop`; the
        functions whose name is a key of `other` have that loop."""
        entries = {0x100010000 + 0x400 * index: name for index, name in enumerate(names)}
        table = "\n".join([f"{address:016x} t {symbol(name)}" for address, name in entries.items()]
                          + [f"{max(entries) + 0x400:016x} T _the_end"])

        def disassemble(start, end):
            return render(start, placed((other or {}).get(entries[start], loop)))
        return table, disassemble

    def run_check(self, names, loop, **more):
        table, disassemble = self.program(names, loop)
        printed = []
        passed, verdicts = check.check(reading.parse_functions(table), disassemble,
                                       out=printed.append, **more)
        return passed, verdicts, "\n".join(printed)

    def test_twenty_placed_loops_pass(self):
        passed, verdicts, text = self.run_check(NAMES, SUMMING)
        self.assertTrue(passed, text)
        self.assertEqual(len(verdicts), 20)

    def test_a_program_with_fewer_loops_fails(self):
        passed, verdicts, text = self.run_check(NAMES[:19], SUMMING)
        self.assertFalse(passed)
        self.assertIn("the program has 19 functions with a timed loop, expected 20", text)
        self.assertTrue(self.run_check(NAMES[:19], SUMMING, loops=19)[0])

    def test_one_bad_loop_fails_the_program(self):
        passed, verdicts, _ = self.run_check(NAMES, loop_of(17))
        self.assertFalse(passed)
        self.assertFalse(any(verdicts.values()))

    def command_line(self, names, loop, arguments, other=None):
        """The exit status of main() and what it printed, for a made-up program."""
        table, disassemble = self.program(names, loop, other)

        def run(command):
            if "-n" in command:
                return table
            if command[0] == "objdump":
                start = int(next(part for part in command if part.startswith("--start-address"))
                            .split("=")[1], 16)
                return disassemble(start, None)
            raise reading.CheckError(f"cannot run {command[0]}")
        out = io.StringIO()
        with mock.patch.object(reading, "run", run), contextlib.redirect_stdout(out), \
                contextlib.redirect_stderr(out):
            status = check.main(["--nm", "nm", "--objdump", "objdump", *arguments, "program"])
        return status, out.getvalue()

    def test_what_the_command_line_returns(self):
        status, text = self.command_line(NAMES, SUMMING, [])
        self.assertEqual(status, 0, text)
        self.assertIn("OK: each of the 20 timed loops lies in a block of 256 bytes of its own", text)
        status, text = self.command_line(NAMES, loop_of(17), [])
        self.assertEqual(status, 1, text)
        self.assertIn("FAILED", text)
        self.assertEqual(self.command_line(NAMES, loop_of(17), ["--structure-only"])[0], 0)
        # A negative control must be refused in every function ...
        status, text = self.command_line(NAMES, loop_of(17), ["--must-fail"])
        self.assertEqual(status, 0, text)
        self.assertIn("OK: a negative control, and all 20 functions", text)
        # ... a harness with its loops in place is no control ...
        status, text = self.command_line(NAMES, SUMMING, ["--must-fail"])
        self.assertEqual(status, 1, text)
        # ... and neither is a program that has fewer loops than the harness.
        self.assertEqual(self.command_line(NAMES[:3], loop_of(17), ["--must-fail"])[0], 1)

    def test_the_command_line_judges_the_instructions_behind_the_call(self):
        status, text = self.command_line(NAMES, SUMMING_GCC, ["--behind-the-call", "8"])
        self.assertEqual(status, 0, text)
        self.assertIn("the summing loops of the standard suite have at least 8 instructions "
                      "behind their call", text)
        status, text = self.command_line(NAMES, SUMMING_GCC_AHEAD, ["--behind-the-call", "8"])
        self.assertEqual(status, 1, text)
        # The four loops of the standard suite, and no other.
        self.assertEqual(text.count("<-- REFUSED"), 4)
        self.assertEqual(self.command_line(NAMES, SUMMING_GCC_AHEAD, [])[0], 0)
        status, text = self.command_line(NAMES, SUMMING_GCC_AHEAD,
                                         ["--behind-the-call", "8", "--structure-only"])
        self.assertEqual(status, 0, text)
        self.assertNotIn("have at least 8 instructions", text)

    def test_the_command_line_judges_the_registers(self):
        status, text = self.command_line(NAMES, SUMMING_GCC, [])
        self.assertEqual(status, 0, text)
        self.assertIn("no summing loop has its sum and its pointer in the two registers of one "
                      "pair", text)
        # The eight summing loops with the sum next to the pointer, and no other.
        status, text = self.command_line(NAMES, SUMMING_GCC_BEFORE, [])
        self.assertEqual(status, 1, text)
        self.assertEqual(text.count("<-- REFUSED"), 8)
        status, text = self.command_line(NAMES, SUMMING_GCC_BEFORE, ["--structure-only"])
        self.assertEqual(status, 0, text)
        self.assertEqual(text.count("NOT JUDGED (--structure-only)"), 8)
        self.assertNotIn("no summing loop has", text)

    def test_a_control_of_the_registers_names_the_functions_that_have_to_be_refused(self):
        standard = {name: SUMMING_GCC_BEFORE for name in NAMES if name.startswith("throughput_")}
        # The four loops of the standard suite refused, the sixteen others passed.
        status, text = self.command_line(NAMES, SUMMING_GCC, ["--must-fail", "--refused",
                                                              "^throughput_"], other=standard)
        self.assertEqual(status, 0, text)
        self.assertIn("OK: a negative control, and the 4 functions that match `^throughput_` "
                      "were refused; the other 16 passed", text)
        # A harness that keeps the sum apart is no control ...
        status, text = self.command_line(NAMES, SUMMING_GCC, ["--must-fail", "--refused",
                                                              "^throughput_"])
        self.assertEqual(status, 1, text)
        self.assertIn("not so: throughput_incircle, throughput_insphere, throughput_orient2d, "
                      "throughput_orient3d", text)
        # ... nor one in which another loop is refused as well ...
        status, text = self.command_line(NAMES, SUMMING_GCC_BEFORE, ["--must-fail", "--refused",
                                                                     "^throughput_"])
        self.assertEqual(status, 1, text)
        self.assertIn("not so: sign_sum_incircle", text)
        # ... nor one that has fewer loops than the harness, or a pattern that names none.
        self.assertEqual(self.command_line(NAMES[:4], SUMMING_GCC_BEFORE,
                                           ["--must-fail", "--refused", "^throughput_"])[0], 1)
        self.assertEqual(self.command_line(NAMES, SUMMING_GCC, ["--must-fail", "--refused",
                                                                "^no_such_loop"])[0], 1)
        # The plain control still wants every function refused.
        self.assertEqual(self.command_line(NAMES, SUMMING_GCC, ["--must-fail"],
                                           other=standard)[0], 1)
        # --refused is for a control.
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            check.main(["--nm", "nm", "--objdump", "objdump", "--refused", "x", "program"])

    def test_a_program_that_cannot_be_read_is_status_2(self):
        def run(command):
            raise reading.CheckError("cannot run nm: no such file")
        out = io.StringIO()
        with mock.patch.object(reading, "run", run), contextlib.redirect_stderr(out):
            status = check.main(["--nm", "nm", "--objdump", "objdump", "program"])
        self.assertEqual(status, 2)
        self.assertIn("ERROR: cannot run nm", out.getvalue())


if __name__ == "__main__":
    unittest.main()
