#!/usr/bin/env python3
"""Every timed loop of the benchmark harness lies at a place where no link can cut it with a
4 KiB boundary or put a branch that closes it at one of the two places that cost a tenth of a
cycle.

    tools/check_loop_placement.py --nm NM --objdump OBJDUMP [--loops N] [--structure-only]
        [--behind-the-call N] [--run] [--must-fail [--refused REGEX]] PROGRAM

On the Apple M4 the timed loop of bench/kernel.cpp obeys the placement rule
of the code it calls (docs/benchmarking.md, "Link placement" and "The
harness's own placement"): with a 4 KiB boundary inside the part in front of
its call or inside the part behind it, a call of the first test of orient2d
took 5.03 cycles in place of 4.13, and 4.23 with the branch that closes the
loop as the first instruction of a 64-byte line or as the last instruction
in front of a 4 KiB boundary. So the harness gives every timed loop a place
of its own (bench/placement.h): a function per loop, and in front of the
loop a branch to the next multiple of 256 bytes, behind which the loop
starts after a fixed number of instructions that do nothing. Whatever is
linked in front of the loop moves it by whole blocks of 256 bytes, and a
4 KiB boundary can stand only between two blocks.

This script reads a linked program and checks, for every function that holds
a timed loop (throughput_, latency_, sign_sum_, sign_branch_ and
value_branch_ of the four predicates: 20 functions):

  1. the function has exactly one such branch (a `b` to the next instruction
     or over nothing but `nop`s), and its target is a multiple of 256 bytes:
     the place the source asks for;
  2. behind it lies a loop with exactly one call, through a pointer: the
     instructions from which the first instruction of the loop can be
     reached again;
  3. the whole loop lies in the block of 256 bytes behind the boundary, the
     boundary included: then no link puts a 4 KiB boundary inside it;
  4. no branch of the loop that goes back (to an instruction of the loop at
     or in front of itself) is the first instruction of a 64-byte line, that
     is, lies 64 bytes behind the boundary;
  5. none of them is the last instruction of the block, which is the last
     instruction in front of a 4 KiB boundary in one link of 16;
  6. with --behind-the-call N, the summing loop of the standard suite
     (throughput_) has at least N instructions behind its call, the branch
     that closes it included. On the M4 a loop with seven read several
     values per process on rows of orient2d that reach the slow stages (GCC
     16: stage_C 27.5 or 27.8 cycles; LLVM 22: a value that the loop of the
     harness before never read), and a loop with eight or nine one; the
     source keeps the loop at eight with GCC and with clang
     (SHEWCHUK_BENCH_BEHIND_THE_CALL of bench/placement.h), and the build
     gives N = 8 for every compiler. The number is listed for every such
     loop.
  7. in a summing loop (throughput_ and sign_sum_), the register that holds
     the sum of the results and the register from which the arguments of the
     next call are computed are not the two registers of one pair (x19 and
     x20, x21 and x22, ... x27 and x28). A function that saves registers on
     the path of its first filter stores the caller's values at its entry
     and loads them at its exit; where it stores a pair with one instruction
     as GCC writes it (`stp x19, x20`) and the loop has its sum in one of the
     two and its pointer in the other, the loop gets its pointer back only
     when the sum that was stored with it is known, which is behind the
     result of the call before, and two calls are under way at a time: GCC
     16's Indirect_Predicates incircle read 39.8 cycles on random points
     where the same instructions take 13.6 (issue #143; docs/benchmarking.md,
     "The registers of the summing loop"). The compilers keep the two apart
     by themselves; the registers are listed for every summing loop. They are
     read from the loop, which has to be one block: what the result of the
     call reaches around the loop (the sum), and which registers that a call
     hands back the arguments of the next call are computed from (the
     pointer). A sum that reaches the arguments is refused as well: such a
     loop waits for every result.

Points 4 and 5 are what was measured on the M4 for the loop around the first
test of orient2d; for the other loops they are a precaution (the summing
loops of the sign-returning functions showed neither effect, and a boundary
through them costs a whole cycle). --structure-only lists what fails points
4 to 7 and does not fail the check: for processors on which nothing of this
was measured.

The addresses are those of one link, and the alignment of the block is read
from that link too: a loop whose source lost its place has no such branch
and fails point 1, and one whose block is aligned to less than 256 bytes
fails it in every link that leaves the boundary off a multiple of 256.

--loops N         the program must contain N functions with a timed loop
                  (default 20): fewer would be checked than are meant to be
--structure-only  points 4 to 7 are listed, not judged
--behind-the-call N  point 6: the least number of instructions behind the call
                  of a summing loop of the standard suite
--run             run the program first; it must exit with status 0
--must-fail       for a negative control, a build whose loops are where the
                  compiler puts them (SHEWCHUK_BENCH_UNPLACED_LOOPS): succeed
                  only if every one of the functions is refused
--refused REGEX   with --must-fail, for a control of one point: succeed only if
                  the functions whose name matches are refused and every other
                  one passes (SHEWCHUK_BENCH_SUM_NEXT_TO_POINTER: the summing
                  loops of the standard suite, `^throughput_`, by point 7)

Exit status: 0 the check passed (with --must-fail: it failed as it has to);
1 it did not; 2 the program could not be read.
"""
import argparse
import re
import sys

import check_row_alignment as reading

# What bench/placement.h asks for.
ALIGNMENT = 256
LINE = 64
LOOPS = 20
# The functions that hold a timed loop, as their mangled names have them.
TIMED = re.compile(r"\d+((?:throughput|latency|sign_sum|sign_branch|value_branch)_"
                   r"(?:orient2d|orient3d|incircle|insphere))E")
# The summing loops of the standard suite: point 6 is about them.
STANDARD = re.compile(r"throughput_")
# The summing loops: point 7 is about them.
SUMMING = re.compile(r"(throughput|sign_sum)_")
# A timed loop calls its predicate through a pointer.
CALL = re.compile(r"blr\w*$")
CONDITIONAL = re.compile(r"(b\.\w+|cbz|cbnz|tbz|tbnz)$")

# Point 7 reads the registers of a loop. SAVED: the registers that a function
# hands back to its caller, and that a compiler saves two at a time, x19 with
# x20, x21 with x22, and so on. ARGUMENTS: x0 to x7.
SAVED = range(19, 29)
ARGUMENTS = 8
# A register in the text of an instruction: general (x, w) or of the
# floating-point unit (d, s, q, v, h, b).
REGISTER = re.compile(r"\b(?:([xw])|[dsqvhb])([12]?[0-9]|3[01])\b")
COMPARES = re.compile(r"(cmp|cmn|tst|fcmpe?)$")
CONDITIONAL_COMPARES = re.compile(r"(ccmp|ccmn|fccmpe?)$")
SETS_FLAGS = re.compile(r"(adds|subs|ands|bics|negs|adcs|sbcs|ngcs)$")
READS_FLAGS = re.compile(r"(cset|csetm|cinc|cinv|cneg|csel|csinc|csinv|csneg|fcsel|adcs?|sbcs?|"
                         r"ngcs?)$")
NO_DESTINATION = re.compile(r"(st[rp]\w*|stur\w*|nop|prfu?m|b|b\.\w+|cbz|cbnz|tbz|tbnz|br|ret)$")
TWO_DESTINATIONS = re.compile(r"ldp(sw)?$")


def timed_functions(functions):
    """[(address, end, name)] of the functions among `functions` that hold a timed loop.

    A part that a compiler split off a function (`name.cold`) is none.
    """
    found = []
    for address, end, symbol in functions:
        name = TIMED.search(symbol)
        if name and not symbol.endswith(".cold"):
            found.append((address, end, name.group(1)))
    return found


def markers(instructions):
    """[(address of the branch, its target)] of the branches that SHEWCHUK_BENCH_LOOP_HEAD
    emits: an unconditional `b` forward by at most ALIGNMENT bytes over nothing but `nop`s."""
    mnemonic_at = {address: mnemonic for address, mnemonic, _, _ in instructions}
    found = []
    for address, mnemonic, target, _ in instructions:
        if mnemonic != "b" or target is None or not address < target <= address + ALIGNMENT:
            continue
        if all(mnemonic_at.get(between) == "nop" for between in range(address + 4, target, 4)):
            found.append((address, target))
    return found


def successors(instructions):
    """{address: [addresses that can be executed next]} inside one function. A call through a
    pointer returns to the instruction behind it; what leaves the function has no successor
    here, and neither has a direct call (`bl`).

    A direct call in a function that holds a timed loop is the compiler's
    own: the failure of the stack protector's check, which does not return.
    The block that happens to stand behind it is not executed next, and read
    as if it were, the code behind the loop would lead back in front of it
    (clang puts a rarely executed block of the function there). A loop that
    did call something directly is no timed loop: it is then not found, and
    the function is refused.
    """
    addresses = [address for address, _, _, _ in instructions]
    known = set(addresses)
    following = dict(zip(addresses, addresses[1:]))
    edges = {}
    for address, mnemonic, target, _ in instructions:
        if mnemonic == "b":
            edges[address] = [target] if target in known else []
        elif mnemonic == "bl" or reading.END_OF_LINE.match(mnemonic):
            edges[address] = []
        else:
            edges[address] = [following[address]] if address in following else []
            if CONDITIONAL.match(mnemonic) and target in known:
                edges[address].append(target)
    return edges


def reachable(start, edges):
    seen, stack = set(), [start]
    while stack:
        node = stack.pop()
        for following in edges.get(node, []):
            if following not in seen:
                seen.add(following)
                stack.append(following)
    return seen


def loop_behind(boundary, instructions):
    """The addresses of the loop that the code behind `boundary` runs into: every instruction
    of the first cycle that the straight line from `boundary` reaches. Empty if that line
    ends, or forks, in front of a loop.

    The loop need not start right at the boundary: a compiler puts an
    instruction or two in front of it (a constant that the loop multiplies
    by; a branch to the block of the loop that is executed first, where the
    blocks are not in the order of execution).
    """
    edges = successors(instructions)
    backwards = {}
    for address, following in edges.items():
        for target in following:
            backwards.setdefault(target, []).append(address)
    at, seen = boundary, set()
    while at in edges and at not in seen:
        loop = reachable(at, edges) & reachable(at, backwards)
        if loop:
            return loop
        seen.add(at)
        if len(edges[at]) != 1:
            break
        at = edges[at][0]
    return set()


def registers_of(text):
    """[(whether it is a general register, its number)] of the registers in the text of an
    instruction, in the order of the text; the mnemonic is not read."""
    operands = text.partition(" ")[2]
    return [(bool(found.group(1)), int(found.group(2))) for found in REGISTER.finditer(operands)
            if not found.group(1) or int(found.group(2)) <= 30]


def summing_registers(texts, call):
    """(the registers of the sum, the registers of the pointer) of a loop that is one block:
    `texts` are its instructions as text in the order of their addresses, `call` is the index
    of its call. Both are sets of numbers of general registers among SAVED.

    The registers of the sum: the saved registers that hold, at the call, a
    value computed from the result of an earlier call. The registers of the
    pointer: the saved registers from whose value, as the call before handed
    it back, an argument of the call is computed. An instruction is read as
    writing its first register from its others, but for the forms that write
    none (a store, a comparison, a branch), two (a load of a pair) or that
    read or write the flags.
    """
    order = texts[call + 1:] + texts[:call]
    nothing = (False, frozenset())
    late, holds = set(), {}
    for _ in range(len(SAVED) + 2):  # until the registers of the sum stand still
        # What every register holds: (whether it waits for a result, the saved
        # registers it was computed from since the call returned).
        holds = {(True, number): (number in late, frozenset([number])) for number in SAVED}
        holds[(True, 0)] = holds[(False, 0)] = (True, frozenset())  # the result
        flags = nothing
        for text in order:
            mnemonic = text.partition(" ")[0]
            registers = registers_of(text)
            compares = COMPARES.match(mnemonic) or CONDITIONAL_COMPARES.match(mnemonic)
            if compares or NO_DESTINATION.match(mnemonic):
                written, read = [], registers
            elif TWO_DESTINATIONS.match(mnemonic):
                written, read = registers[:2], registers[2:]
            else:
                written, read = registers[:1], registers[1:]
            sources = [holds.get(register, nothing) for register in read]
            if READS_FLAGS.match(mnemonic) or CONDITIONAL_COMPARES.match(mnemonic):
                sources.append(flags)
            value = (any(waits for waits, _ in sources),
                     frozenset().union(*[origins for _, origins in sources]))
            for register in written:
                holds[register] = value
            if compares or SETS_FLAGS.match(mnemonic):
                flags = value
        found = {number for number in SAVED if holds[(True, number)][0]}
        if found == late:
            break
        late = found
    pointer = set()
    for number in range(ARGUMENTS):
        pointer |= holds.get((True, number), nothing)[1]
    return late, pointer


def pair_of(number):
    """The two saved registers that a compiler stores with one instruction, as text."""
    first = number - (number - SAVED[0]) % 2
    return f"x{first} and x{first + 1}"


def check_function(name, instructions, out, structure_only=False, behind_the_call=None,
                   registers=None):
    """Whether the loop of one function lies as the script's text says. Prints one line for
    the function, and one for every reason it is refused and every thing it only lists.

    `behind_the_call` is the N of point 6, or None if the point is not judged.
    `registers`, if given, is a dictionary that gets, for a summing loop
    whose registers could be read, {name: {"sum": [...], "arguments_from":
    [...]}}: the registers the line of the function lists, as text.
    """
    reasons, notes = [], []
    found = markers(instructions)
    if len(found) != 1:
        out(f"  {name:24s} {len(found)} branches to a boundary  <-- REFUSED")
        out("      the function must have exactly one branch to the next instruction or over "
            "nothing but `nop`s: the place of its loop (SHEWCHUK_BENCH_LOOP_HEAD of "
            "bench/placement.h)")
        return False
    _, boundary = found[0]
    by_address = {address: (mnemonic, target, text) for address, mnemonic, target, text
                  in instructions}
    if boundary % ALIGNMENT:
        reasons.append(f"the boundary lies {boundary % ALIGNMENT} bytes behind a multiple of "
                       f"{ALIGNMENT}: the block of the loop is not aligned")
    loop = loop_behind(boundary, instructions)
    if not loop:
        out(f"  {name:24s} ...{boundary % 4096:03x}  no loop behind the boundary  <-- REFUSED")
        for reason in reasons:
            out(f"      {reason}")
        return False
    first, last = min(loop), max(loop)
    calls = sorted(address for address in loop if CALL.match(by_address[address][0]))
    back = sorted(address for address in loop
                  if by_address[address][1] in loop and by_address[address][1] <= address)

    def slot(address):
        return f"+{(address - boundary) // 4}"

    if len(calls) != 1:
        reasons.append(f"the loop has {len(calls)} calls, not one: it is no timed loop")
    if first < boundary:
        reasons.append(f"the loop starts {boundary - first} bytes in front of its boundary: a "
                       "link can put a 4 KiB boundary there")
    if last >= boundary + ALIGNMENT:
        reasons.append(f"the loop ends {last + 4 - boundary} bytes behind its boundary, outside "
                       f"its block of {ALIGNMENT} bytes: a link can put a 4 KiB boundary "
                       "inside it")
    for address in back:
        text = by_address[address][2]
        problem = None
        if (address - boundary) % LINE == 0:
            problem = (f"`{text}` at {slot(address)}, which goes back, is the first instruction "
                       "of a 64-byte line")
        elif address - boundary == ALIGNMENT - 4:
            problem = (f"`{text}` at {slot(address)}, which goes back, is the last instruction "
                       "of the block: in front of a 4 KiB boundary in one link of "
                       f"{4096 // ALIGNMENT}")
        if problem and structure_only:
            notes.append(problem + ". NOT JUDGED (--structure-only)")
        elif problem:
            reasons.append(problem)
    # Point 6: how many instructions the loop has behind its call.
    behind = ""
    if STANDARD.match(name) and len(calls) == 1:
        count = sum(1 for address in loop if address > calls[0])
        behind = f", {count} behind the call"
        if behind_the_call is not None and count < behind_the_call:
            problem = (f"the loop has {count} instructions behind its call, fewer than "
                       f"{behind_the_call}: with seven, rows of the slow stages read several "
                       "values per process (SHEWCHUK_BENCH_BEHIND_THE_CALL of bench/placement.h "
                       "keeps the loop at eight)")
            if structure_only:
                notes.append(problem + ". NOT JUDGED (--structure-only)")
            else:
                reasons.append(problem)
    # Point 7: the registers of the sum and of the pointer of a summing loop.
    if SUMMING.match(name) and len(calls) == 1:
        ordered = sorted(loop)
        one_block = (back == [last] and by_address[last][1] == first and not any(
            CONDITIONAL.match(by_address[address][0]) or by_address[address][0] in ("b", "bl")
            for address in ordered[:-1]))
        problem = None
        if not one_block:
            problem = ("the loop is not one block, so the registers of its sum and of its "
                       "pointer cannot be read")
        else:
            texts = [by_address[address][2] for address in ordered]
            late, pointer = summing_registers(texts, ordered.index(calls[0]))

            def listed(numbers):
                return ", ".join(f"x{number}" for number in sorted(numbers)) or "no saved register"

            behind += f"; sum in {listed(late)}, arguments from {listed(pointer)}"
            if registers is not None:
                registers[name] = {"sum": [f"x{number}" for number in sorted(late)],
                                   "arguments_from": [f"x{number}" for number in sorted(pointer)]}
            both = late & pointer
            together = sorted((sum_register, argument) for sum_register in late
                              for argument in pointer if sum_register != argument
                              and pair_of(sum_register) == pair_of(argument))
            if both:
                problem = (f"the arguments of a call are computed from {listed(both)}, which "
                           "holds a sum of the results: every call waits for the result of the "
                           "call before")
            elif together:
                sum_register, argument = together[0]
                problem = (f"the sum is in x{sum_register} and the pointer in x{argument}, the "
                           f"two registers of one pair ({pair_of(argument)}): a function that "
                           "saves the pair with one `stp`, the lower register first, on every "
                           "call hands the pointer back only when the sum is known, and the "
                           "calls wait for each other in twos (issue #143: 39.8 cycles where the "
                           "same instructions take 13.6; docs/benchmarking.md, \"The registers "
                           "of the summing loop\")")
        if problem and structure_only:
            notes.append(problem + ". NOT JUDGED (--structure-only)")
        elif problem:
            reasons.append(problem)
    out(f"  {name:24s} ...{boundary % 4096:03x}  the loop at {slot(first)} to {slot(last)} of "
        f"its block, its call at {', '.join(slot(call) for call in calls) or '-'}, back at "
        f"{', '.join(slot(address) for address in back) or '-'}{behind}"
        + ("" if not reasons else "  <-- REFUSED"))
    for reason in reasons:
        out(f"      {reason}")
    for note in notes:
        out(f"      ({note})")
    return not reasons


def check(functions, disassemble, loops=LOOPS, out=print, structure_only=False,
          behind_the_call=None, registers=None):
    """(whether every function with a timed loop passed, {name: whether it passed}).

    `disassemble(start, end)` returns the disassembly of that range (`end`
    is None for the last function of the program). `registers`: see
    check_function().
    """
    verdicts = {}
    for address, end, name in timed_functions(functions):
        instructions = reading.parse_disassembly(disassemble(address, end))
        verdicts[name] = check_function(name, instructions, out, structure_only, behind_the_call,
                                        registers)
    passed = all(verdicts.values())
    if len(verdicts) < loops:
        out(f"FAILED: the program has {len(verdicts)} functions with a timed loop, expected "
            f"{loops}: the check would check less than it is meant to")
        passed = False
    return passed, verdicts


def disassembler(objdump, program):
    """The `disassemble` of check() for a linked program."""

    def disassemble(start, end):
        stop = [] if end is None else [f"--stop-address={end:#x}"]
        return reading.run([objdump, "-d", "--no-show-raw-insn", f"--start-address={start:#x}",
                            *stop, program])
    return disassemble


def check_program(program, nm, objdump, **how):
    """check() on a linked program, read with `nm` and `objdump`; `how` are the other
    arguments of check(). Raises reading.CheckError if the program cannot be read.

    For a tool that measures a program and reads its loops first
    (tools/bench_suite.py).
    """
    functions = reading.parse_functions(reading.run([nm, "-n", program]))
    return check(functions, disassembler(objdump, program), **how)


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("program", help="a linked program that contains the timed loops")
    parser.add_argument("--nm", required=True)
    parser.add_argument("--objdump", required=True)
    parser.add_argument("--loops", type=int, default=LOOPS)
    parser.add_argument("--structure-only", action="store_true")
    parser.add_argument("--behind-the-call", type=int)
    parser.add_argument("--run", action="store_true")
    parser.add_argument("--must-fail", action="store_true")
    parser.add_argument("--refused")
    options = parser.parse_args(argv)
    if options.refused and not options.must_fail:
        parser.error("--refused is for a negative control: it needs --must-fail")

    try:
        if options.run:
            print(reading.run([options.program]).strip())
        functions = reading.parse_functions(reading.run([options.nm, "-n", options.program]))
        print(f"the timed loops of {options.program}:")
        passed, verdicts = check(functions, disassembler(options.objdump, options.program),
                                 options.loops, structure_only=options.structure_only,
                                 behind_the_call=options.behind_the_call)
    except reading.CheckError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    refused = sum(1 for ok in verdicts.values() if not ok)
    if options.must_fail and options.refused:
        meant = {name for name in verdicts if re.search(options.refused, name)}
        wrong = sorted(name for name, ok in verdicts.items() if ok == (name in meant))
        if len(verdicts) < options.loops or not meant or wrong:
            print(f"FAILED: a negative control of the functions that match `{options.refused}` "
                  f"({len(meant)} of the {len(verdicts)} with a timed loop): they have to be "
                  "refused and every other one has to pass"
                  + (f"; not so: {', '.join(wrong)}" if wrong else ""))
            return 1
        print(f"OK: a negative control, and the {len(meant)} functions that match "
              f"`{options.refused}` were refused; the other {len(verdicts) - len(meant)} passed")
        return 0
    if options.must_fail:
        if len(verdicts) < options.loops or refused != len(verdicts):
            print(f"FAILED: a negative control, and {refused} of the {len(verdicts)} functions "
                  f"with a timed loop were refused: all {options.loops} have to be")
            return 1
        print(f"OK: a negative control, and all {refused} functions with a timed loop were "
              "refused")
        return 0
    if not passed:
        print("FAILED")
        return 1
    judged = ("a 4 KiB boundary cannot cut it" if options.structure_only else
              "a 4 KiB boundary cannot cut it, and no branch that goes back in it is the first "
              "instruction of a 64-byte line or the last one of the block")
    if options.behind_the_call is not None and not options.structure_only:
        judged += (f"; the summing loops of the standard suite have at least "
                   f"{options.behind_the_call} instructions behind their call")
    if not options.structure_only:
        judged += ("; no summing loop has its sum and its pointer in the two registers of one "
                   "pair")
    print(f"OK: each of the {len(verdicts)} timed loops lies in a block of {ALIGNMENT} bytes "
          f"of its own: {judged}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
