#!/usr/bin/env python3
"""Tests of tools/check_row_alignment.py on made-up input. Standard library only.

    test_check_row_alignment.py        ctest: library.row_alignment_tool

Nothing is compiled or linked: the symbol tables and the disassemblies are
written here, in the two dialects the script has to read (LLVM's objdump,
as on macOS, and GNU's), and their verdicts are known by construction. This
is the negative control of the script that needs no compiler; the one that
has a compiler is negative_control.row_alignment.
"""
import contextlib
import io
import unittest
from unittest import mock

import check_row_alignment as check

PREFIX = "__ZN8shewchuk6detail12_GLOBAL__N_113integer_stage"
SUFFIX = "ENS2_3IntIXplT_T0_EEERKNS4_IXT_EEERKNS4_IXT0_EEE"


def product(n, m):
    return f"{PREFIX}15mul_out_of_lineILi{n}ELi{m}EE{SUFFIX}"


def symbols(entries):
    """`nm -n` output for {address: symbol}; the end of the code follows the last one."""
    lines = [f"{address:016x} t {symbol}" for address, symbol in sorted(entries.items())]
    last = max(entries)
    return "\n".join(lines + [f"{last + 0x1000:016x} T _the_end", "0000000100200000 d _data"])


def row(entry, loads, branch, target, dialect="llvm", tail=None):
    """The disassembly of a function at `entry`: a load at each offset of `loads`, a
    conditional branch at offset `branch` back to offset `target`, then a return; other
    instructions are additions. `tail` = (offset, target offset): a branch back behind the
    return, to a block that the paths share."""
    lines = [f"{entry:016x} <f>:"]
    last = (tail[0] if tail else branch) + 8
    for offset in range(0, last, 4):
        address = entry + offset
        where = f"{address:x}:" if dialect == "llvm" else f"    {address:x}:\t"
        if offset in loads:
            text = "ldp\tx20, x21, [x3, #-0x28]" if offset % 8 else "ldr\tx6, [x1, x10, lsl #3]"
        elif offset == branch:
            label = f"0x{entry + target:x} <f+0x{target:x}>" if dialect == "llvm" else (
                f"{entry + target:x} <f+0x{target:x}>  // b.any")
            text = f"b.ne\t{label}"
        elif offset == branch + 4:
            text = "ret"
        elif tail and offset == tail[0]:
            label = f"0x{entry + tail[1]:x} <f+0x{tail[1]:x}>" if dialect == "llvm" else (
                f"{entry + tail[1]:x} <f+0x{tail[1]:x}>")
            text = f"tbz\tx8, #63, {label}" if dialect == "gnu" else f"tbz\tx8, #0x3f, {label}"
        else:
            text = "adds\tx7, x20, x7"
        lines.append(f"{where} \t{text}")
    return "\n".join(lines) + "\n"


class Reading(unittest.TestCase):
    def test_functions_end_where_the_next_one_starts(self):
        functions = check.parse_functions(symbols({0x1000: "_a", 0x1400: "_b"}))
        self.assertEqual(functions[0], (0x1000, 0x1400, "_a"))
        self.assertEqual(functions[1], (0x1400, 0x2400, "_b"))
        self.assertEqual(functions[2], (0x2400, None, "_the_end"))  # data is no end of code

    def test_products_are_found_by_their_symbols(self):
        functions = check.parse_functions(symbols({
            0x1000: product(5, 10), 0x2000: product(10, 10), 0x3000: product(8, 8),
            0x4000: PREFIX + "9mul_limbsEPyPKyiS5_i", 0x5000: PREFIX + "8orient3dEPKdS4_S4_S4_"}))
        names = [name for _, _, _, name in check.products(functions)]
        self.assertEqual(names, ["mul_out_of_line<5, 10>", "mul_out_of_line<10, 10>",
                                 "mul_out_of_line<8, 8>", "mul_limbs"])

    def test_both_dialects_give_the_same_instructions(self):
        for dialect in ("llvm", "gnu"):
            text = row(0x100056400, {0x38, 0x138}, 0x160, 0x38, dialect)
            instructions = check.parse_disassembly(text)
            self.assertEqual(len(instructions), 0x168 // 4, dialect)
            loads = [(address, text) for address, mnemonic, _, text in instructions
                     if check.LOAD.match(mnemonic)]
            self.assertEqual(loads, [(0x100056438, "ldr x6, [x1, x10, lsl #3]"),
                                     (0x100056538, "ldr x6, [x1, x10, lsl #3]")], dialect)
            branches = [(address, target) for address, _, target, _ in instructions if target]
            self.assertEqual(branches, [(0x100056560, 0x100056438)], dialect)

    def test_a_disassembly_with_the_bytes_is_refused(self):
        with self.assertRaises(check.CheckError):
            check.parse_disassembly("100056438: f86a7826    \tldr\tx6, [x1, x10, lsl #3]\n")

    def test_what_is_a_load(self):
        for mnemonic in ("ldr", "ldp", "ldur", "ldrsw", "ldrb", "ldpsw"):
            self.assertTrue(check.LOAD.match(mnemonic), mnemonic)
        for mnemonic in ("str", "stp", "lsl", "add", "bl", "ldadd_no"):
            self.assertFalse(check.LOAD.match(mnemonic), mnemonic)


class Pairs(unittest.TestCase):
    def pairs(self, entry, loads, branch=0x160, target=0x38, **more):
        text = row(entry, set(loads), branch, target, **more)
        end = entry + (more["tail"][0] if more.get("tail") else branch) + 8
        return [(first - entry, second - entry) for first, second, _, _, _ in
                check.colliding_pairs(check.parse_disassembly(text), entry, end)]

    def test_two_loads_256_bytes_apart_in_a_loop(self):
        self.assertEqual(self.pairs(0x1000, [0x38, 0x44, 0x138]), [(0x38, 0x138)])

    def test_other_distances_are_no_pair(self):
        self.assertEqual(self.pairs(0x1000, [0x38, 0x13c]), [])           # 260 bytes
        self.assertEqual(self.pairs(0x1000, [0x38, 0x134]), [])           # 252 bytes
        self.assertEqual(self.pairs(0x1000, [0x38, 0x238], branch=0x260), [])  # 512 bytes
        self.assertEqual(self.pairs(0x1000, [0x38, 0x438], branch=0x460), [])  # 1024 bytes

    def test_768_bytes_apart_is_a_pair(self):
        self.assertEqual(self.pairs(0x1000, [0x38, 0x338], branch=0x360), [(0x38, 0x338)])

    def test_loads_outside_the_loop_do_not_count(self):
        # The first load stands in front of the loop's first instruction.
        self.assertEqual(self.pairs(0x1000, [0x34, 0x134]), [])
        # The second stands behind the branch that closes the loop.
        self.assertEqual(self.pairs(0x1000, [0x38, 0x138], branch=0x130), [])

    def test_a_branch_back_to_a_shared_block_is_no_loop(self):
        # A return lies between the target and the branch: straight-line code
        # that some path jumps back into, not a loop.
        self.assertEqual(
            self.pairs(0x1000, [0x170, 0x270], branch=0x160, target=0x38, tail=(0x280, 0x150)), [])


class Verdicts(unittest.TestCase):
    def verdict(self, layout, copies=1, every_product=False, known_pairs=()):
        """`layout` = {entry: (symbol, loads, branch)}; returns (refused, passed, text)."""
        functions = check.parse_functions(symbols({entry: symbol
                                                   for entry, (symbol, _, _) in layout.items()}))
        printed = []

        def disassemble(start, end):
            symbol, loads, branch = layout[start]
            return row(start, set(loads), branch, 0x38)

        refused, passed, self.with_pairs = check.check(functions, disassemble, copies,
                                                       printed.append, every_product, known_pairs)
        return refused, passed, "\n".join(printed)

    def aligned(self, first=0x100056400, second=0x10005de00):
        return {first: (product(5, 10), [0x38, 0x138], 0x160),
                second: (product(10, 10), [0x38, 0x138], 0x160),
                0x100060004: (product(8, 8), [0x40, 0xe4], 0x124)}

    def test_the_library_as_it_is(self):
        refused, passed, text = self.verdict(self.aligned())
        self.assertTrue(passed, text)
        self.assertEqual(refused, {0x100056400: [], 0x10005de00: []})

    def test_a_product_that_lost_its_alignment(self):
        # As in the library of the revision before: 288 bytes behind a boundary.
        refused, passed, text = self.verdict(self.aligned(first=0x100056120))
        self.assertFalse(passed)
        self.assertEqual(len(refused[0x100056120]), 2, text)   # the address, and the pair
        self.assertIn("288 bytes behind a 512-byte boundary", text)
        self.assertIn("+0x38 (`ldr x6, [x1, x10, lsl #3]`) and +0x138", text)
        self.assertIn("256 bytes apart, and the function is not on a 512-byte boundary: nothing "
                      "in the source holds it at this place in a 512-byte block", text)
        self.assertEqual(refused[0x10005de00], [])

    def test_an_alignment_to_256_bytes_is_not_enough(self):
        refused, passed, _ = self.verdict(self.aligned(second=0x10005df00))
        self.assertFalse(passed)
        self.assertTrue(refused[0x10005df00])

    def test_a_pair_in_the_second_half_of_a_block_is_refused_although_aligned(self):
        # A compiler that puts the two loads 256 bytes further on: the first
        # then lies 312 bytes behind the boundary, and bit 9 decides.
        layout = self.aligned()
        layout[0x100056400] = (product(5, 10), [0x138, 0x238], 0x260)
        refused, passed, text = self.verdict(layout)
        self.assertFalse(passed)
        # The function is where the source holds it, so it is the link's
        # bit 9 that decides, and the check says so.
        self.assertIn("the first lies 312 bytes behind one: a link can put them where they "
                      "differ in bit 8 and bit 9 only", text)

    def test_a_pair_768_bytes_apart_is_safe_in_the_second_half_only(self):
        layout = self.aligned()
        layout[0x100056400] = (product(5, 10), [0x38, 0x338], 0x360)
        self.assertFalse(self.verdict(layout)[1])
        layout[0x100056400] = (product(5, 10), [0x138, 0x438], 0x460)
        self.assertTrue(self.verdict(layout)[1])

    def test_the_edge_between_the_halves_of_a_block(self):
        # The row of ten limbs was measured to the instruction: fast with
        # the first load 252 bytes behind a multiple of 1024, slow at 256
        # (docs/benchmarking.md, "Two loads 256 bytes apart"). In an aligned
        # product a first load 252 bytes behind the boundary has its partner
        # at 508, in the same 512-byte block, in every link; one at 256 has
        # it at 512, and bit 9 is the link's. 768 bytes apart it is the
        # other way round: 252 and 1020 differ in bit 8 and bit 9 only if
        # the boundary is a multiple of 1024, 256 and 1024 never.
        for first, distance, safe in ((252, 256, True), (256, 256, False),
                                      (252, 768, False), (256, 768, True)):
            layout = self.aligned()
            layout[0x100056400] = (product(5, 10), [first, first + distance],
                                   first + distance + 0x28)
            refused, passed, text = self.verdict(layout)
            where = f"{distance} bytes apart, and the first lies {first} bytes behind one: "
            self.assertEqual(passed, safe, text)
            self.assertEqual(refused[0x100056400] == [], safe, text)
            self.assertEqual(self.with_pairs[0x100056400], True, text)
            self.assertIn(where + ("in no link do they differ in bit 8 and bit 9 only" if safe else
                                   "a link can put them where they differ in bit 8 and bit 9 "
                                   "only"), text)
            self.assertEqual(check.pair_is_safe(True, 0x100056400, 0x100056400 + first,
                                                0x100056400 + first + distance), safe)

    def test_a_pair_in_a_product_that_is_not_aligned(self):
        # Another product whose loop has such a pair: listed with its two
        # instructions, to be measured; it fails the check where the test
        # asks for every product (macOS).
        layout = self.aligned()
        layout[0x100060004] = (product(8, 8), [0x40, 0x140], 0x170)
        refused, passed, text = self.verdict(layout)
        self.assertTrue(passed, text)
        self.assertIn("NOT CHECKED in this product", text)
        self.assertIn("+0x40 (`ldr x6, [x1, x10, lsl #3]`) and +0x140", text)
        refused, passed, text = self.verdict(layout, every_product=True)
        self.assertFalse(passed)
        self.assertEqual(refused, {0x100056400: [], 0x10005de00: []})  # the two are fine
        self.assertIn("mul_out_of_line<8, 8>        ...004    4 bytes behind", text)
        # Why it is refused: nothing holds the function there. Not "a link
        # can put them ...": the library's code is aligned to 512 bytes where
        # the two products are, and then no link moves this pair from one
        # half of a 512-byte block to the other; the next change of the code
        # in front of the product does.
        self.assertIn("the function is not on a 512-byte boundary: nothing in the source holds "
                      "it at this place in a 512-byte block, so a change of the code in front "
                      "of it, or a link where the code of the object is not aligned to 512 "
                      "bytes, can put them where they differ in bit 8 and bit 9 only", text)
        self.assertNotIn("a link can put them", text)
        self.assertNotIn("NOT CHECKED", text)

    def test_a_known_pair_is_listed_and_does_not_fail(self):
        # The product was named where the check is called: measured, or
        # waiting to be. Its pair is shown, and the check passes.
        layout = self.aligned()
        layout[0x100060004] = (product(8, 8), [0x40, 0x140], 0x170)
        refused, passed, text = self.verdict(layout, every_product=True,
                                             known_pairs=["mul_out_of_line<8, 8>"])
        self.assertTrue(passed, text)
        self.assertIn("A KNOWN PAIR (--known-pair)", text)
        self.assertIn("+0x40 (`ldr x6, [x1, x10, lsl #3]`) and +0x140", text)
        self.assertNotIn("REFUSED", text)
        # Another product's pair still fails.
        layout[0x100070008] = (product(6, 9), [0x40, 0x140], 0x170)
        refused, passed, text = self.verdict(layout, every_product=True,
                                             known_pairs=["mul_out_of_line<8, 8>"])
        self.assertFalse(passed)
        self.assertIn("mul_out_of_line<6, 9>        ...008    8 bytes behind", text)

    def test_a_known_pair_that_is_gone_fails(self):
        # The name outlived the pair (another compiler, or the product was
        # aligned): it has to go, or it would excuse the next pair unseen.
        refused, passed, text = self.verdict(self.aligned(), every_product=True,
                                             known_pairs=["mul_out_of_line<8, 8>"])
        self.assertFalse(passed)
        self.assertIn("FAILED: --known-pair names mul_out_of_line<8, 8>", text)
        # ... also when the program has no such product at all.
        refused, passed, text = self.verdict(self.aligned(), every_product=True,
                                             known_pairs=["mul_out_of_line<7, 7>"])
        self.assertFalse(passed)
        self.assertIn("FAILED: --known-pair names mul_out_of_line<7, 7>", text)
        # A pair that no link can make differ in bit 8 and bit 9 only is not
        # one to name either. Only a product that the source aligns has
        # such a pair, in the first half of its 512-byte block. (The command
        # line does not take those two names; check() says the same.)
        refused, passed, text = self.verdict(self.aligned(), every_product=True,
                                             known_pairs=["mul_out_of_line<5, 10>"])
        self.assertFalse(passed)
        self.assertIn("mul_out_of_line<5, 10>       ...400    0 bytes behind a 512-byte "
                      "boundary, 1 pair of loads", text)   # the pair is there, and is safe
        self.assertIn("FAILED: --known-pair names mul_out_of_line<5, 10>", text)

    def test_a_boundary_under_a_product_that_the_source_does_not_align_is_an_accident(self):
        # The 6 x 9 product has a pair, and this link puts the function on
        # a 512-byte boundary, the first load in the first half of the
        # block: what makes a pair of the two aligned products safe. Here
        # nothing holds the function there, so the verdict is the one it
        # gets four bytes further on: refused where every product is
        # checked, listed and passed where it is named.
        for entry in (0x100070000, 0x100070004):
            layout = self.aligned()
            layout[entry] = (product(6, 9), [0x38, 0x138], 0x160)
            line = (f"mul_out_of_line<6, 9>        ...{entry % 4096:03x}  {entry % 512:3d} bytes "
                    "behind a 512-byte boundary, 1 pair of loads")
            # In none of the three verdicts does the check say what a link
            # can do to a function that the source does not align: it has not
            # read whether the code of the object is aligned to 512 bytes.
            said = "nothing in the source holds it at this place in a 512-byte block"
            refused, passed, text = self.verdict(layout)
            self.assertTrue(passed, text)
            self.assertIn(line, text)
            self.assertIn("NOT CHECKED in this product", text)
            self.assertIn(said, text)
            self.assertNotIn("a link can put them", text)
            refused, passed, text = self.verdict(layout, every_product=True)
            self.assertFalse(passed, text)
            self.assertIn(line + " 256 or 768 bytes apart in a loop  <-- REFUSED", text)
            self.assertEqual(refused, {0x100056400: [], 0x10005de00: []})  # the two are fine
            self.assertIn(said, text)
            self.assertNotIn("a link can put them", text)
            refused, passed, text = self.verdict(layout, every_product=True,
                                                 known_pairs=["mul_out_of_line<6, 9>"])
            self.assertTrue(passed, text)
            self.assertIn("A KNOWN PAIR (--known-pair)", text)
            self.assertNotIn("FAILED", text)
            self.assertIn(said, text)
            self.assertNotIn("a link can put them", text)
        # On the boundary the check says why the place counts for nothing.
        self.assertIn("the source does not align the function (it starts on a 512-byte "
                      "boundary in this program by accident): nothing in the source holds it at "
                      "this place in a 512-byte block, so a change of the code in front of it",
                      self.verdict(
                          {**self.aligned(), 0x100070000: (product(6, 9), [0x38, 0x138], 0x160)},
                          every_product=True)[2])

    def test_a_known_pair_does_not_excuse_the_two_products(self):
        # Named or not, a product the source aligns is refused for its pair.
        refused, passed, text = self.verdict(self.aligned(first=0x100056120), every_product=True,
                                             known_pairs=["mul_out_of_line<5, 10>"])
        self.assertFalse(passed)
        self.assertEqual(len(refused[0x100056120]), 2, text)
        # ... and the command line does not take the name, nor a known pair
        # without --every-product or for a negative control.
        base = ["--nm", "nm", "--objdump", "objdump", "a.out"]
        other = ["--known-pair", "mul_out_of_line<8, 8>"]
        for options in (["--every-product", "--known-pair", "mul_out_of_line<5, 10>"],
                        ["--every-product", "--known-pair", "mul_out_of_line<10, 10>"],
                        other, ["--every-product", "--must-fail"] + other):
            with self.assertRaises(SystemExit) as refusal:
                with contextlib.redirect_stderr(io.StringIO()):
                    check.main(options + base)
            self.assertEqual(refusal.exception.code, 2, options)

    def test_a_program_without_the_products_checks_nothing_and_fails(self):
        layout = {0x100060004: (product(8, 8), [0x30, 0xe4], 0x124)}
        refused, passed, text = self.verdict(layout)
        self.assertFalse(passed)
        self.assertEqual(refused, {})
        self.assertIn("0 copies of mul_out_of_line<5, 10>, expected 1", text)

    def test_what_a_negative_control_has_to_show(self):
        failed = check.control_failed_as_it_must
        # The library as it is: nothing is refused, so the control did not fail.
        refused, _, _ = self.verdict(self.aligned())
        self.assertFalse(failed(refused, self.with_pairs))
        # Both products without their alignment, each with its pair: refused.
        refused, _, _ = self.verdict(self.aligned(first=0x100056120, second=0x10005da18))
        self.assertTrue(failed(refused, self.with_pairs))
        # One of the two still aligned: it has a pair and is not refused.
        refused, _, _ = self.verdict(self.aligned(first=0x100056120))
        self.assertFalse(failed(refused, self.with_pairs))
        # Code without such pairs (another compiler's): refused for the
        # address alone, and one copy that a link put on a boundary by
        # accident does not make the control fail.
        layout = {0x100056120: (product(5, 10), [0x38], 0x160),
                  0x10005de00: (product(10, 10), [0x38], 0x160)}
        refused, _, _ = self.verdict(layout)
        self.assertEqual([bool(reasons) for reasons in refused.values()], [True, False])
        self.assertTrue(failed(refused, self.with_pairs))
        # ... but both on a boundary: nothing shows that the alignment is gone.
        layout = {0x100056400: (product(5, 10), [0x38], 0x160),
                  0x10005de00: (product(10, 10), [0x38], 0x160)}
        refused, _, _ = self.verdict(layout)
        self.assertFalse(failed(refused, self.with_pairs))

    def test_the_last_function_of_a_program_is_read_to_the_end(self):
        # A small program whose last function is a product: `nm` gives it
        # no end. Its pair is found all the same.
        functions = [(0x100056120, None, product(5, 10))]
        seen = []

        def disassemble(start, end):
            seen.append(end)
            return row(start, {0x38, 0x138}, 0x160, 0x38)

        refused, passed, _ = check.check(functions, disassemble, 0, lambda text: None)
        self.assertEqual(seen, [None])
        self.assertFalse(passed)
        self.assertEqual(len(refused[0x100056120]), 2)

    def test_the_number_of_copies(self):
        self.assertFalse(self.verdict(self.aligned(), copies=2)[1])
        layout = self.aligned()
        layout[0x100156400] = layout[0x100056400]
        layout[0x10015de00] = layout[0x10005de00]
        self.assertTrue(self.verdict(layout, copies=2)[1])


class CommandLine(unittest.TestCase):
    """What the script returns, which is all that ctest reads of it: main() on a program
    whose `nm` and `objdump` are made up."""

    ALIGNED = {0x100056400: (product(5, 10), [0x38, 0x138], 0x160),
               0x10005de00: (product(10, 10), [0x38, 0x138], 0x160)}
    # As a build without the alignment has them: both off a boundary.
    UNALIGNED = {0x100056120: (product(5, 10), [0x38, 0x138], 0x160),
                 0x10005da18: (product(10, 10), [0x38, 0x138], 0x160)}

    def status(self, layout, *options, runs=True):
        """(exit status, what was printed) of the script with `options` on a program with
        the functions of `layout` = {entry: (symbol, loads, branch)}."""
        table = symbols({entry: symbol for entry, (symbol, _, _) in layout.items()})

        def run(command):
            if command[0] == "nm":
                return table
            if command[0] == "objdump":
                start = next(int(argument.split("=")[1], 16) for argument in command
                             if argument.startswith("--start-address="))
                _, loads, branch = layout[start]
                return row(start, set(loads), branch, 0x38)
            if not runs:
                raise check.CheckError(f"command failed: {command[0]}")
            return "the program ran\n"

        printed = io.StringIO()
        with mock.patch.object(check, "run", run), contextlib.redirect_stdout(printed), \
                contextlib.redirect_stderr(printed):
            status = check.main([*options, "--nm", "nm", "--objdump", "objdump", "a.out"])
        return status, printed.getvalue()

    def test_the_library_passes_and_a_build_without_the_alignment_fails(self):
        status, text = self.status(self.ALIGNED, "--run", "--every-product")
        self.assertEqual(status, 0, text)
        self.assertIn("the program ran", text)
        self.assertIn("OK: the 2 functions that are one of the two products start on a "
                      "512-byte boundary", text)
        status, text = self.status(self.UNALIGNED)
        self.assertEqual(status, 1, text)
        self.assertEqual(text.splitlines()[-1], "FAILED")

    def test_a_negative_control_succeeds_only_if_the_check_fails(self):
        # negative_control.row_alignment is this option and nothing else: if
        # it succeeded whatever was refused, that test could not fail.
        status, text = self.status(self.UNALIGNED, "--must-fail")
        self.assertEqual(status, 0, text)
        self.assertIn("OK: a negative control, and 2 of the 2 functions", text)
        # The library as it is, given as a control: nothing is refused.
        status, text = self.status(self.ALIGNED, "--must-fail")
        self.assertEqual(status, 1, text)
        self.assertIn("FAILED: a negative control, and 0 of the 2 functions", text)
        # One of the two still aligned: it has its pair and is not refused.
        mixed = {0x100056120: self.UNALIGNED[0x100056120],
                 0x10005de00: self.ALIGNED[0x10005de00]}
        status, text = self.status(mixed, "--must-fail")
        self.assertEqual(status, 1, text)
        self.assertIn("FAILED: a negative control, and 1 of the 2 functions", text)

    def test_a_program_that_cannot_be_read_is_neither(self):
        for options in (["--run"], ["--run", "--must-fail"]):
            status, text = self.status(self.UNALIGNED, *options, runs=False)
            self.assertEqual(status, 2, text)
            self.assertIn("ERROR: command failed: a.out", text)


if __name__ == "__main__":
    unittest.main()
