#!/usr/bin/env python3
"""The code that the harness gained after its timed loops got their place lies
behind all other code of the program (bench/CMakeLists.txt, "The code that
lies behind all other code"; docs/benchmarking.md, "The harness's own
placement").

    tools/check_code_behind.py --nm NM --otool OTOOL build/bench/bench_predicates

What is added in front of the timed loops and the library moves them, by a
block of 256 bytes or by more, and a row can read differently for it. So the
functions of bench/buffers.cpp, bench/widest_workloads.cpp and
bench/delaunay_orders.cpp are linked into
another section than __text, which the linker puts behind the section __text
(__text_behind; with GCC __text_startup, which its programs have anyway).
Checked in the built program (Mach-O, which is where the harness is
measured):

  1. the program has that section, and it starts behind the end of
     __TEXT,__text;
  2. each of the functions named below lies in it;
  3. each of the timed loops and each predicate of the library lies in
     __TEXT,__text, in front of it.

Exit status: 0 as it should be, 1 not, 2 usage or a tool that failed.
"""

import argparse
import re
import subprocess
import sys

# Functions of those files, by a part of their mangled names: of
# bench/buffers.cpp, of bench/widest_workloads.cpp and of
# bench/delaunay_orders.cpp (the long-walk workloads and their insertion
# orders).
BEHIND = ["take_block", "release_block", "block_is_wired", "blocks_taken", "all_workloads",
          "find_edge_generator", "delaunay_suite", "delaunay_order", "stream_insertion_order"]
# What must stay in front: the timed loops (bench/kernel.cpp,
# bench/sign_kernel.cpp) and the library's predicates.
LOOP = re.compile(r"(throughput|latency|sign_sum|sign_branch|value_branch)_"
                  r"(orient2d|orient3d|incircle|insphere)")
PREDICATE = re.compile(r"^_?shewchuk_(orient2d|orient3d|incircle|insphere)(_sign)?$")


class CheckError(Exception):
    pass


def run(command):
    process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if process.returncode != 0:
        raise CheckError(f"{' '.join(command)} failed: {process.stderr.strip()[-500:]}")
    return process.stdout


def sections(otool_output):
    """{(segment, section): (address, size)} from `otool -l`."""
    found = {}
    name = segment = address = None
    for line in otool_output.splitlines():
        words = line.split()
        if len(words) == 2 and words[0] == "sectname":
            name, segment, address = words[1], None, None
        elif len(words) == 2 and words[0] == "segname" and name:
            segment = words[1]
        elif len(words) == 2 and words[0] == "addr" and name:
            address = int(words[1], 16)
        elif len(words) == 2 and words[0] == "size" and name and address is not None:
            found[(segment, name)] = (address, int(words[1], 16))
            name = None
    return found


def text_symbols(nm_output):
    """{name: address} of what `nm` lists in the sections of a program: `t`
    and `T` stand for the section __text alone, and a function of another
    section of code is an `s` or an `S`."""
    symbols = {}
    for line in nm_output.splitlines():
        words = line.split()
        if len(words) == 3 and words[1] in "tTsS":
            symbols[words[2]] = int(words[0], 16)
    return symbols


def check(section_table, symbols, section="__text_behind"):
    """Return the list of what is wrong."""
    wrong = []
    text = section_table.get(("__TEXT", "__text"))
    behind = section_table.get(("__TEXT", section))
    if text is None:
        return ["the program has no section __TEXT,__text"]
    if behind is None:
        return [f"the program has no section __TEXT,{section}: the code of bench/buffers.cpp, "
                "bench/widest_workloads.cpp and bench/delaunay_orders.cpp lies among the other "
                "code"]
    if behind[0] < text[0] + text[1]:
        wrong.append(f"the section {section} starts at {behind[0]:#x}, in front of the end of "
                     f"__text ({text[0] + text[1]:#x})")

    def inside(address, section):
        return section[0] <= address < section[0] + section[1]

    for part in BEHIND:
        names = [name for name in symbols if part in name]
        if not names:
            wrong.append(f"no function with `{part}` in its name: this check is out of date")
        for name in names:
            if not inside(symbols[name], behind):
                wrong.append(f"{name} lies at {symbols[name]:#x}, not in {section} "
                             f"({behind[0]:#x} to {behind[0] + behind[1]:#x})")
    in_front = [name for name in symbols if LOOP.search(name) or PREDICATE.search(name)]
    if len(in_front) < 24:
        wrong.append(f"only {len(in_front)} timed loops and predicates were found: this check is "
                     "out of date")
    for name in in_front:
        if not inside(symbols[name], text):
            wrong.append(f"{name} lies at {symbols[name]:#x}, not in __text")
    return wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--nm", default="nm")
    parser.add_argument("--otool", default="otool")
    parser.add_argument("--section", default="__text_behind",
                        help="the section the code is linked into (default __text_behind; the "
                             "build uses __text_startup with GCC)")
    parser.add_argument("program")
    options = parser.parse_args()
    try:
        section_table = sections(run([options.otool, "-l", options.program]))
        symbols = text_symbols(run([options.nm, options.program]))
    except (CheckError, OSError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    wrong = check(section_table, symbols, options.section)
    for line in wrong:
        print(f"FAILED: {line}")
    if wrong:
        return 1
    text = section_table[("__TEXT", "__text")]
    behind = section_table[("__TEXT", options.section)]
    print(f"__text {text[0]:#x} to {text[0] + text[1]:#x}, with the timed loops and the library's "
          f"predicates; {options.section} {behind[0]:#x} to {behind[0] + behind[1]:#x}, with the "
          f"functions of bench/buffers.cpp and bench/widest_workloads.cpp")
    return 0


if __name__ == "__main__":
    sys.exit(main())
