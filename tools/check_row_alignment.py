#!/usr/bin/env python3
"""The products by a factor of ten limbs start on a 512-byte boundary, and no link can give
the two loads of their loop addresses that differ in bit 8 and bit 9 and in no other bit.

    tools/check_row_alignment.py --nm NM --objdump OBJDUMP [--run] [--every-product]
        [--known-pair PRODUCT]... [--copies N] [--must-fail] PROGRAM

src/integer_stage.h promises the first (mul_out_of_line<5, 10> and <10, 10>,
clang on arm64) and says why. On the Apple M4 the loop of such a product ran
its iterations one after the other, where it could overlap them, at some
placements of the function, and every such placement was one at which two
loads of the loop had addresses that differ in bit 8 and in bit 9 and in no
other bit (docs/benchmarking.md, "Two loads 256 bytes apart"). That relation
of two addresses was necessary in every program that was measured. It is
not sufficient: with it, a row of ten limbs took from nothing to 13 cycles
longer (10.6 in the product of five rows as the compiler writes it, 12.9 in
the one of ten), depending on which store the second load reads, on what
stands in front of the first load and on which of the two has the lower
address, and what the processor does there is not known.
So what this script finds is a place to measure, never a measurement. It
reads a linked program that contains the library and checks, for every copy
of the library's source in it:

  1. the two products start on a multiple of 512 bytes;
  2. no loop of the two products has two loads that some link of the
     library can give such addresses. Two loads of a loop lie d bytes apart
     wherever the function is linked, and they can only differ in exactly
     the bits 8 and 9 if d is 256 (the bits are 01 and 10) or 768 (00 and
     11). A function that the source aligns starts on a multiple of 512 in
     every link, so bit 8 of every address in it is the same in every link:
     a pair 256 bytes apart is safe if the first load lies less than 256
     bytes behind a 512-byte boundary, and a pair 768 bytes apart if it
     lies 256 bytes or more behind one. Where such a function does not
     start on a boundary (1. failed), nothing holds its loads where they
     are, and every pair of it is refused.

The addresses are those of one link. For the two products the script takes
a boundary under the entry for the alignment that the source asks for; what
the object asks for is not read. An alignment that was weakened to less
than 512 bytes is therefore refused only where the link leaves a product
off a boundary (with 256 bytes: each product in about one link of two).

It lists the pairs of loads 256 or 768 bytes apart in the loops of every
other multi-limb product as well (mul_out_of_line<N, M>, mul_limbs), with
their instructions. The source does not align those: where one of them
starts in a 512-byte block follows from the code in front of it, and from
the link only where the code of the library's object is not aligned to 512
bytes. (With the two products aligned it is, as the project builds the
library: every function then keeps its place in a 512-byte block in every
link, and what moves such a product is the next change of the code in
front of it.) The script does not read what the object asks for, and need
not: a place that nothing in the source holds promises nothing, on a
boundary (an accident, one place in 128) as anywhere else. So every pair of
such a product counts, wherever the function lies in the program that is
read, and the script says of it that nothing in the source holds it, not
that a link moves it. A pair there fails the check only with
--every-product, which the test gives on macOS: that is where the processor
in question is, and where a function that has such a pair can be measured
(tools/placement_functions.py --only). The script cannot know whether a
pair costs anything (see above), so a pair in a product that the source
does not align means "measure that function", not "that function is slow".
Until it is measured, and afterwards if it costs nothing, the product is
named with --known-pair: its pairs are then listed and do not fail the
check. A product that is named and has no such pair fails it, so that the
name goes when the pair is gone.

A "loop" is what lies between a branch and its target when the target is
at a lower address in the same function and nothing in between ends the
straight line (a return, an unconditional branch): a compiler also branches
back to a block that several paths share, which is no loop. A loop with an
unconditional branch inside is therefore not read as one. With Apple clang
21 and LLVM 22 no product has such a loop: the one branch back per product
that is not read as a loop there goes to a block of the sign correction
behind the rows, which ends in a return or in a branch to the return.
(Not looked at for other compilers.)

--run            run the program first; it must exit with status 0 (a program
                 that does not run is not read as one that does)
--every-product  a pair of loads 256 or 768 bytes apart in a loop fails the
                 check in every other multi-limb product too, wherever that
                 product lies (nothing in the source holds it there); without
                 it, only a pair of the two that a link can give such
                 addresses does
--known-pair P   with --every-product: such a pair in the product P (as the
                 script prints it, e.g. 'mul_out_of_line<6, 9>') is listed
                 and does not fail the check; P must have one, and must not
                 be one of the two products the source aligns (repeatable)
--copies N       the program must contain N copies of each of the two
                 products (default 1: one build of the library)
--must-fail      for a negative control, a build without the alignment:
                 succeed only if every copy of the two products that has
                 such a pair of loads is refused, and at least one copy (a
                 copy without a pair can only be refused for its address,
                 which one link in 128 puts on a boundary by accident)

Exit status: 0 the check passed (with --must-fail: it failed as it has to);
1 it did not; 2 the program could not be read.
"""
import argparse
import re
import subprocess
import sys

ALIGNMENT = 512
PRODUCT = re.compile(r"mul_out_of_lineILi(\d+)ELi(\d+)EEE")
WIDE_PRODUCT = re.compile(r"\d+mul_limbsE")
# The products the source aligns: (limbs of the first factor, of the second).
ALIGNED_PRODUCTS = [(5, 10), (10, 10)]
# arm64 mnemonics that load from memory, and those that branch to a label.
LOAD = re.compile(r"ld(r|p|ur|rs?[bhw]|urs?[bhw]|psw|np|xr|ar|axr|xp|axp)$")
BRANCH = re.compile(r"(b|b\.\w+|cbz|cbnz|tbz|tbnz)$")
# ... and those behind which the next instruction is not executed next.
END_OF_LINE = re.compile(r"(b|br|ret|braa|brab|braaz|brabz|retaa|retab|udf|brk)$")
# Two addresses can differ in exactly the bits 8 and 9 only at these distances
# (see above).
COLLIDING_DISTANCES = (256, 768)


class CheckError(Exception):
    """The program could not be read."""


def run(command):
    try:
        process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    except OSError as error:
        raise CheckError(f"cannot run {command[0]}: {error}")
    if process.returncode != 0:
        raise CheckError(f"command failed: {' '.join(command)}\n{process.stderr[-2000:]}")
    return process.stdout


def parse_functions(nm_output):
    """[(address, end, symbol)] of the functions that `nm -n` lists, by address.

    A function ends where the next symbol of the code starts; the last one
    has no end (None).
    """
    symbols = []
    for line in nm_output.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] in "Tt":
            symbols.append((int(fields[0], 16), fields[2]))
    symbols.sort()
    functions = []
    for index, (address, symbol) in enumerate(symbols):
        later = [other for other, _ in symbols[index + 1:] if other > address]
        functions.append((address, later[0] if later else None, symbol))
    return functions


def products(functions):
    """[(address, end, symbol, name)] of the multi-limb products among `functions`."""
    found = []
    for address, end, symbol in functions:
        product = PRODUCT.search(symbol)
        if product:
            found.append((address, end, symbol, f"mul_out_of_line<{product.group(1)}, "
                                                f"{product.group(2)}>"))
        elif WIDE_PRODUCT.search(symbol):
            found.append((address, end, symbol, "mul_limbs"))
    return found


def parse_disassembly(text):
    """[(address, mnemonic, branch target or None, the instruction as text)] of the
    instructions in the output of `objdump -d --no-show-raw-insn`, GNU or LLVM."""
    instructions = []
    for line in text.splitlines():
        found = re.match(r"\s*([0-9a-fA-F]+):\s+(\S+)(.*)$", line)
        if not found:
            continue
        mnemonic, operands = found.group(2), found.group(3)
        if re.fullmatch(r"[0-9a-fA-F]{8}", mnemonic):
            raise CheckError("the disassembly shows the bytes of the instructions: it has to be "
                             "made with --no-show-raw-insn")
        target = None
        if BRANCH.match(mnemonic):
            # The last address of the operands: `b.ne 0x1234 <f+0x38>` (LLVM),
            # `b.ne 1234 <f+0x38>` (GNU), `tbz x8, #63, 0x1234 <...>`.
            label = re.search(r"(?:0x)?([0-9a-fA-F]+)(?:\s+<[^\n]*>)?\s*(?://.*)?$", operands)
            if label:
                target = int(label.group(1), 16)
        shown = " ".join((mnemonic + " " + re.sub(r"\s*(;|//).*$", "", operands)).split())
        instructions.append((int(found.group(1), 16), mnemonic, target, shown))
    return instructions


def colliding_pairs(instructions, entry, end):
    """[(first load, second load, branch, text of the first, text of the second)]: the pairs
    of loads of one loop of a function at [entry, end) that lie 256 or 768 bytes apart, with
    the branch that closes the loop."""
    ends = [address for address, mnemonic, _, _ in instructions if END_OF_LINE.match(mnemonic)]
    loops = [(target, address) for address, mnemonic, target, _ in instructions
             if target is not None and entry <= target < address and (end is None or address < end)
             and not any(target <= stop < address for stop in ends)]
    loads = {address: text for address, mnemonic, _, text in instructions if LOAD.match(mnemonic)}
    pairs = {}
    for target, branch in loops:
        inside = [address for address in sorted(loads) if target <= address <= branch]
        for first in inside:
            for distance in COLLIDING_DISTANCES:
                if first + distance in inside:
                    pairs.setdefault((first, first + distance), branch)
    return [(first, second, branch, loads[first], loads[second])
            for (first, second), branch in sorted(pairs.items())]


def pair_is_safe(aligned, entry, first, second):
    """Whether no link can give the loads at `first` and `second` addresses that differ in bit
    8 and bit 9 and in no other bit, given that the function starts at `entry` in this one.

    `aligned`: the source aligns the function to 512 bytes. Only then is a
    boundary under its entry the same in every link, and after every change
    of the code in front of the function. A function that the source does
    not align starts where the code in front of it ends: a boundary under
    it in this program is an accident (one place in 128) and says nothing
    about the next build. Its pairs are never safe here, also where no link
    of the object that was read could move them (an object whose code is
    aligned to 512 bytes): check() says of them what holds in every case.
    """
    if not aligned or entry % ALIGNMENT:
        return False
    behind_boundary = (first - entry) % ALIGNMENT
    if second - first == 256:
        return behind_boundary < 256
    return behind_boundary >= 256


def check(functions, disassemble, copies=1, out=print, every_product=False, known_pairs=()):
    """The verdict on the products among `functions`: {address: [reasons it is refused]} for
    the copies of the two products the source aligns, whether the whole check passed, and
    {address: whether that copy has a pair of loads 256 or 768 bytes apart in a loop}.

    `disassemble(start, end)` returns the disassembly of that range (`end`
    is None for the last function of the program: up to the end of the code).
    With `every_product`, a pair whose addresses a link can make differ in
    bit 8 and bit 9 only fails the check in the other multi-limb products
    too, unless the product is one of `known_pairs` (names as this function
    prints them); without it, it is listed. A name of `known_pairs` whose
    product has no such pair fails the check.
    """
    found = products(functions)
    refused, passed, with_pairs = {}, True, {}
    unsafe_in = set()  # the products, by name, that have a pair which a link decides
    for limbs in ALIGNED_PRODUCTS:
        name = f"mul_out_of_line<{limbs[0]}, {limbs[1]}>"
        count = sum(1 for _, _, _, product in found if product == name)
        if count < copies:
            out(f"FAILED: the program has {count} copies of {name}, expected {copies}: the "
                "check would check less than it is meant to")
            passed = False
    aligned_names = {f"mul_out_of_line<{n}, {m}>" for n, m in ALIGNED_PRODUCTS}
    for entry, end, _, name in found:
        # The last function of a program has no end here (None): everything
        # behind its entry is read, and only what lies between a branch and
        # its target counts.
        reasons, notes = [], []
        behind = entry % ALIGNMENT
        promised = name in aligned_names
        if promised and behind:
            reasons.append(f"it starts {behind} bytes behind a {ALIGNMENT}-byte boundary")
        pairs = colliding_pairs(parse_disassembly(disassemble(entry, end)), entry, end)
        for first, second, branch, first_text, second_text in pairs:
            if behind:
                where = "the function is not on a 512-byte boundary"
            elif promised:
                where = f"the first lies {(first - entry) % ALIGNMENT} bytes behind one"
            else:
                where = ("the source does not align the function (it starts on a 512-byte "
                         "boundary in this program by accident)")
            text = (f"the loads at +{first - entry:#x} (`{first_text}`) and +{second - entry:#x} "
                    f"(`{second_text}`) of the loop that the branch at +{branch - entry:#x} "
                    f"closes are {second - first} bytes apart, and {where}")
            if pair_is_safe(promised, entry, first, second):
                notes.append(text + ": in no link do they differ in bit 8 and bit 9 only")
                continue
            unsafe_in.add(name)
            if promised and not behind:
                # On the boundary that the source gives the function: bit 9
                # of the two addresses is the link's.
                text += ": a link can put them where they differ in bit 8 and bit 9 only"
            else:
                # Not at a place that the source gives it. What moves it is
                # the code in front of it, and a link only if the code of the
                # object is not aligned to 512 bytes: the shipped library's
                # is, with clang on arm64, and no link moves a pair of it
                # from one half of a 512-byte block to the other. The script
                # has not read the object's alignment, so it does not say
                # that a link can: it names both, the link with its condition.
                text += (": nothing in the source holds it at this place in a 512-byte block, so "
                         "a change of the code in front of it, or a link where the code of the "
                         "object is not aligned to 512 bytes, can put them where they differ in "
                         "bit 8 and bit 9 only")
            if promised or (every_product and name not in known_pairs):
                reasons.append(text)
            elif every_product:
                notes.append(text + ". A KNOWN PAIR (--known-pair): whoever named the product "
                             "says what was measured, or where the measurement is tracked")
            else:
                notes.append(text + ". NOT CHECKED in this product (--every-product): to be "
                             "measured on an Apple M4")
        out(f"  {name:28s} ...{entry % 4096:03x}  {behind:3d} bytes behind a {ALIGNMENT}-byte "
            f"boundary, {len(pairs)} pair{'' if len(pairs) == 1 else 's'} of loads 256 or 768 "
            f"bytes apart in a loop" + ("" if not reasons else "  <-- REFUSED"))
        for reason in reasons:
            out(f"      {reason}")
        for note in notes:
            out(f"      ({note})")
        if promised:
            refused[entry] = reasons
            with_pairs[entry] = bool(pairs)
        if reasons:
            passed = False
    if every_product:
        for name in sorted(set(known_pairs) - unsafe_in):
            out(f"FAILED: --known-pair names {name}, and no loop of that product has two loads "
                "whose addresses a link can make differ in bit 8 and bit 9 only (or the program "
                "has no such product): the name is to be removed where the check is called")
            passed = False
    return refused, passed, with_pairs


def control_failed_as_it_must(refused, with_pairs):
    """Whether check() refused a build without the alignment as it has to.

    A copy of the two products that has a pair of loads in a loop is refused
    wherever it lies, so each of those must be refused. A copy without one
    (another compiler's code) can only be refused for its address, which one
    link in 128 puts on a boundary by accident: such a copy may pass, as
    long as some copy is refused.
    """
    return any(refused.values()) and all(
        refused[entry] for entry in refused if with_pairs[entry])


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("program", help="a linked program that contains the library")
    parser.add_argument("--nm", required=True)
    parser.add_argument("--objdump", required=True)
    parser.add_argument("--run", action="store_true")
    parser.add_argument("--every-product", action="store_true")
    parser.add_argument("--known-pair", action="append", default=[], metavar="PRODUCT")
    parser.add_argument("--copies", type=int, default=1)
    parser.add_argument("--must-fail", action="store_true")
    options = parser.parse_args(argv)
    aligned = [f"mul_out_of_line<{n}, {m}>" for n, m in ALIGNED_PRODUCTS]
    if options.known_pair and (not options.every_product or options.must_fail):
        parser.error("--known-pair goes with --every-product, and not with --must-fail")
    for name in options.known_pair:
        if name in aligned:
            parser.error(f"--known-pair: {name} is one of the two products the source aligns; "
                         "a pair there that a link decides is what the check is for")

    def disassemble(start, end):
        stop = [] if end is None else [f"--stop-address={end:#x}"]
        return run([options.objdump, "-d", "--no-show-raw-insn", f"--start-address={start:#x}",
                    *stop, options.program])

    try:
        if options.run:
            print(run([options.program]).strip())
        functions = parse_functions(run([options.nm, "-n", options.program]))
        print(f"the multi-limb products of {options.program}:")
        refused, passed, with_pairs = check(functions, disassemble, options.copies,
                                            every_product=options.every_product,
                                            known_pairs=options.known_pair)
    except CheckError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    if options.must_fail:
        count = sum(1 for reasons in refused.values() if reasons)
        if not control_failed_as_it_must(refused, with_pairs):
            print(f"FAILED: a negative control, and {count} of the {len(refused)} functions "
                  "that are one of the two products were refused: every one that has a pair of "
                  "loads has to be, and at least one")
            return 1
        print(f"OK: a negative control, and {count} of the {len(refused)} functions that are "
              "one of the two products were refused")
        return 0
    if not passed:
        print("FAILED")
        return 1
    scope = ("no loop of a multi-limb product" if options.every_product
             else "no loop of the two")
    known = ("" if not options.known_pair else
             " (but for the known pairs of " + ", ".join(options.known_pair) + ")")
    print(f"OK: the {len(refused)} functions that are one of the two products start on a "
          f"{ALIGNMENT}-byte boundary, and {scope} has two loads whose addresses a link can make "
          f"differ in bit 8 and bit 9 only{known}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
