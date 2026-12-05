#!/usr/bin/env python3
"""Every timed loop of the benchmark harness lies at a place where no link can cut it with a
4 KiB boundary or put a branch that closes it at one of the two places that cost a tenth of a
cycle.

    tools/check_loop_placement.py --nm NM --objdump OBJDUMP [--loops N] [--structure-only]
        [--behind-the-call N] [--run] [--must-fail] PROGRAM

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
     that closes it included. With GCC 16 on the M4 a loop with seven read
     two values per process on rows of orient2d that reach the slow stages
     (stage_C 27.5 or 27.8 cycles), and a loop with eight or nine one; the
     source keeps GCC's loop at eight (SHEWCHUK_BENCH_BEHIND_THE_CALL of
     bench/placement.h), and the build gives N = 8 for GCC. The number is
     listed for every such loop. It is not judged for the clangs, whose loop
     has seven and whose rows have the two values.

Points 4 and 5 are what was measured on the M4 for the loop around the first
test of orient2d; for the other loops they are a precaution (the summing
loops of the sign-returning functions showed neither effect, and a boundary
through them costs a whole cycle). --structure-only lists what fails points
4 to 6 and does not fail the check: for processors on which nothing of this
was measured.

The addresses are those of one link, and the alignment of the block is read
from that link too: a loop whose source lost its place has no such branch
and fails point 1, and one whose block is aligned to less than 256 bytes
fails it in every link that leaves the boundary off a multiple of 256.

--loops N         the program must contain N functions with a timed loop
                  (default 20): fewer would be checked than are meant to be
--structure-only  points 4 to 6 are listed, not judged
--behind-the-call N  point 6: the least number of instructions behind the call
                  of a summing loop of the standard suite
--run             run the program first; it must exit with status 0
--must-fail       for a negative control, a build whose loops are where the
                  compiler puts them (SHEWCHUK_BENCH_UNPLACED_LOOPS): succeed
                  only if every one of the functions is refused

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
# A timed loop calls its predicate through a pointer.
CALL = re.compile(r"blr\w*$")
CONDITIONAL = re.compile(r"(b\.\w+|cbz|cbnz|tbz|tbnz)$")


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


def check_function(name, instructions, out, structure_only=False, behind_the_call=None):
    """Whether the loop of one function lies as the script's text says. Prints one line for
    the function, and one for every reason it is refused and every thing it only lists.

    `behind_the_call` is the N of point 6, or None if the point is not judged.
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
                       f"{behind_the_call}: with seven, rows of the slow stages read two values "
                       "per process (SHEWCHUK_BENCH_BEHIND_THE_CALL of bench/placement.h keeps "
                       "the pointer's addition behind the call)")
            if structure_only:
                notes.append(problem + ". NOT JUDGED (--structure-only)")
            else:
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
          behind_the_call=None):
    """(whether every function with a timed loop passed, {name: whether it passed}).

    `disassemble(start, end)` returns the disassembly of that range (`end`
    is None for the last function of the program).
    """
    verdicts = {}
    for address, end, name in timed_functions(functions):
        instructions = reading.parse_disassembly(disassemble(address, end))
        verdicts[name] = check_function(name, instructions, out, structure_only, behind_the_call)
    passed = all(verdicts.values())
    if len(verdicts) < loops:
        out(f"FAILED: the program has {len(verdicts)} functions with a timed loop, expected "
            f"{loops}: the check would check less than it is meant to")
        passed = False
    return passed, verdicts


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
    options = parser.parse_args(argv)

    def disassemble(start, end):
        stop = [] if end is None else [f"--stop-address={end:#x}"]
        return reading.run([options.objdump, "-d", "--no-show-raw-insn",
                            f"--start-address={start:#x}", *stop, options.program])

    try:
        if options.run:
            print(reading.run([options.program]).strip())
        functions = reading.parse_functions(reading.run([options.nm, "-n", options.program]))
        print(f"the timed loops of {options.program}:")
        passed, verdicts = check(functions, disassemble, options.loops,
                                 structure_only=options.structure_only,
                                 behind_the_call=options.behind_the_call)
    except reading.CheckError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    refused = sum(1 for ok in verdicts.values() if not ok)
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
    print(f"OK: each of the {len(verdicts)} timed loops lies in a block of {ALIGNMENT} bytes "
          f"of its own: {judged}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
