#!/usr/bin/env python3
"""Placement of single functions of the library: the same instructions, moved inside the object.

    tools/placement_functions.py --build-dir BUILD --list
    tools/placement_functions.py --build-dir BUILD --from FUNCTION [--until FUNCTION]
        [--pads 0:1024:64] [--period 1024] [--pred orient3d] [--workload wide_exponents]
        [--rounds 3] [--cell total] [--discard-binaries]
    tools/placement_functions.py --build-dir BUILD --only FUNCTION ...
    tools/placement_functions.py ... --insert 'FUNCTION+OFFSET:INSTRUCTION'

tools/placement_scan.py moves the library as a whole. This tool moves a part
of it and leaves the rest where it is, which is how one finds the function
that a placement effect belongs to (docs/benchmarking.md, "Link placement").
It compiles src/predicates.cpp once more, with the command of the build, to
assembly; checks that this assembly gives the object of the build, byte for
byte; and then, once per placement, writes padding in front of a function
into a copy of the assembly, assembles it and links bench_predicates with
that object in place of the library's. The compiler runs once, so every
placement has the instructions of the build: only addresses differ.

That needs a compiler whose assembly, assembled, is the object it writes
directly. GCC's is (it always goes through the assembler), and clang's for
arm64 is; clang's for x86 gives the same instructions in other encodings
(clang 21 for x86-64 and for 32-bit x86), and so does a build with debug
information unless the assembler is told what the compiler told it. The
tool refuses such a build: it is for the Release build that the benchmarks
measure.

    --from F              N bytes in front of F: F and everything behind it
                          in the object move by N
    --from F --until G    in addition (PERIOD - N) mod PERIOD bytes in front
                          of G: the functions from F up to G move by N, and
                          G and everything behind it by a whole number of
                          periods, so that they keep their address modulo
                          PERIOD (--period, default 1024)
    --only F              --from F --until the function that follows F

F and G are parts of a function's name as `--list` prints it (the demangled
name, or the symbol); each must select exactly one function. --pads takes
numbers and ranges START:STOP:STEP (STOP excluded), separated by commas.

    --insert F+OFFSET:INSTRUCTION
                          an experiment on the instructions themselves, for
                          arm64: one more line of assembly in front of the
                          instruction that lies OFFSET bytes behind the entry
                          of F in the build's object. `...+0x38:nop` moves the
                          instructions from there on by four bytes relative
                          to those in front of them, which tells which
                          instruction's address an effect follows. Repeatable;
                          F must be among the functions that move. The
                          placements then do not have the instructions of the
                          build, and the table says so. Made for clang's code
                          for arm64, whose functions follow each other without
                          padding: a function with padding behind it is not
                          taken (the padding counts as its bytes; so the
                          function in front of one that the source aligns),
                          and where an alignment behind F takes up a part of
                          what was inserted (GCC's functions) the placements
                          are refused.
    --show F              one more column: where the entry of F lies in every
                          placement (repeatable)

The tool checks what it made: the placement without padding is the build's
own program (every function of the library at the address it has there); in
every placement the functions that were to stay keep their address modulo
PERIOD and the functions that were to move lie N bytes further on, give or
take an alignment the compiler asked for (GCC aligns its functions to 32
bytes where that costs at most 15 bytes of padding; a padding that is no
multiple of 32 then moves a function by another amount, and the table
shows where its entry lies; with a function in the object that is aligned
to more than that, the same holds for it and for what stands behind it).
Two paddings can therefore give the same program (with clang on arm64,
`--from 'mul_out_of_line<5, 10>'`, a function that is aligned to 512 bytes:
sixteen paddings 64 bytes apart are three placements): the tool compares
where every function of the library lies, measures a placement once, and
says in the table which rows are the same program as an earlier one. (With
`--only` such paddings are refused: the code behind the function would not
keep its address modulo PERIOD.)

The numbers are the harness's, read as tools/placement_scan.py reads them:
CPU cycles per call, median over the rounds (the fastest round in
parentheses); `?` marks a cell whose rounds differ by more than 3%, `!` a
round that the harness called invalid. --cell chunk-median: a process counts
with the median of its kept chunks (for a busy machine; good only for
comparing placements).

Every placement is one more copy of bench_predicates in the work directory
(placement-functions in the build directory, about 1.5 MB each with its
object), kept under a digest of what it was made of: a second scan links
only the placements it does not find there, so `--no-run` first and the
same command again measures without building anything in between.
--discard-binaries deletes the placements of a scan when it is done.

Exit status: 0 the scan ran; 2 error.
"""
import argparse
import hashlib
import json
import os
import platform
import re
import shlex
import shutil
import sys

import benchlib
import placement_scan

LIBRARY_SOURCE = "predicates.cpp"
LIBRARY_TARGET = "shewchuk_predicates"
# The exported functions of the object: where they lie in a linked program
# tells where every other function of the object lies.
ANCHORS = ["shewchuk_orient2d", "shewchuk_orient3d", "shewchuk_incircle", "shewchuk_insphere"]
# Lines of the assembly that belong to the start of the function whose label
# follows them: the padding goes in front of them.
PROLOGUE = re.compile(r"\s*\.(globl|global|p2align|align|balign|private_extern|weak_definition|"
                      r"weak|type|hidden|internal|local)\b")
LABEL = re.compile(r"([^\s:;#]+):")
NOP_ARM64 = 0xd503201f
# A function may move by less than this more or less than the padding in
# front of it, or by less than the largest alignment the assembly asks for,
# whichever is larger: an aligned function takes up a part of a padding, or
# adds to it.
ALIGNMENT_SLACK = 64


def parse_arguments(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", required=True,
                        help="CMake build directory in which bench_predicates was built "
                             "(Makefile or Ninja generator)")
    parser.add_argument("--list", action="store_true",
                        help="print the functions of the library's object, in the order of "
                             "the object, and stop")
    parser.add_argument("--from", dest="first", metavar="FUNCTION",
                        help="the padding stands in front of this function")
    parser.add_argument("--until", metavar="FUNCTION",
                        help="the first function behind it that keeps its address modulo PERIOD")
    parser.add_argument("--only", metavar="FUNCTION", help="move this function and no other")
    parser.add_argument("--pads", default="0:1024:64",
                        help="paddings in bytes (default 0:1024:64)")
    parser.add_argument("--period", type=int, default=1024,
                        help="with --until or --only: the code behind keeps its address modulo "
                             "this (default 1024)")
    parser.add_argument("--insert", action="append", default=[],
                        metavar="FUNCTION+OFFSET:INSTRUCTION",
                        help="arm64, an experiment: one more instruction in front of the one at "
                             "that offset of a function that moves (repeatable)")
    parser.add_argument("--show", action="append", default=[], metavar="FUNCTION",
                        help="one more column of the table: where this function's entry lies in "
                             "every placement (repeatable)")
    parser.add_argument("--impl", default="library", help="implementation (default: library)")
    parser.add_argument("--pred", default="orient3d",
                        help="comma-separated predicates, or `all` (default: orient3d)")
    parser.add_argument("--workload", default="wide_exponents",
                        help="comma-separated workloads, or `all` (default: wide_exponents)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply every workload's calls")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--rounds", type=int, default=3,
                        help="fresh processes per placement (default 3)")
    parser.add_argument("--cell", default="total", choices=["total", "chunk-median"],
                        help="what a process counts with (see tools/placement_scan.py)")
    parser.add_argument("--no-run", action="store_true",
                        help="link and print the addresses, measure nothing")
    parser.add_argument("--work-dir",
                        help="where the placements are made (default: placement-functions in "
                             "the build directory)")
    parser.add_argument("--discard-binaries", action="store_true",
                        help="delete the linked placements when the scan is done")
    parser.add_argument("--json", help="write every measurement here")
    return parser.parse_args(argv)


# --- The compile command of the library's source ---------------------------

def makefile_compile_command(build_dir):
    """(tokens, directory) of the compilation of predicates.cpp in a Makefile build, or None."""
    target_dir = os.path.join(build_dir, "src", "CMakeFiles", LIBRARY_TARGET + ".dir")
    flags_file = os.path.join(target_dir, "flags.make")
    if not os.path.isfile(flags_file):
        return None
    with open(flags_file) as file:
        flags = file.read()
    with open(os.path.join(target_dir, "build.make")) as file:
        rules = file.read()
    return compile_command_of_makefiles(flags, rules, target_dir), os.path.join(build_dir, "src")


def compile_command_of_makefiles(flags, rules, where="the build"):
    """The compile command of predicates.cpp from the text of flags.make and build.make."""
    compiler, variables, source = None, {}, None
    for line in flags.splitlines():
        found = re.match(r"# compile CXX with (.+)$", line)
        if found:
            compiler = found.group(1)
        found = re.match(r"(CXX_DEFINES|CXX_INCLUDES|CXX_FLAGS) = (.*)$", line)
        if found:
            variables[found.group(1)] = shlex.split(found.group(2))
    for line in rules.splitlines():
        found = re.search(r" -c (\S*/" + re.escape(LIBRARY_SOURCE) + r")\s*$", line)
        if found:
            source = found.group(1)
    if not compiler or source is None or "CXX_FLAGS" not in variables:
        raise benchlib.BenchError(f"{where}: cannot read the compile command of "
                                  f"{LIBRARY_SOURCE} from flags.make and build.make")
    return (shlex.split(compiler) + variables.get("CXX_DEFINES", [])
            + variables.get("CXX_INCLUDES", []) + variables["CXX_FLAGS"] + ["-c", source])


def ninja_compile_command(build_dir):
    """The same for a Ninja build, or None."""
    if not os.path.isfile(os.path.join(build_dir, "build.ninja")):
        return None
    output = placement_scan.run(["ninja", "-C", build_dir, "-t", "commands", LIBRARY_TARGET])
    for line in output.splitlines():
        tokens = shlex.split(line)
        if tokens and tokens[-1].endswith("/" + LIBRARY_SOURCE) and "-c" in tokens:
            return tokens, build_dir
    raise benchlib.BenchError(f"{build_dir}: ninja names no compilation of {LIBRARY_SOURCE}")


def assembly_command(tokens, output):
    """The compile command `tokens` writing assembly to `output`: -S for -c, no dependency file."""
    command, index = [], 0
    while index < len(tokens):
        token = tokens[index]
        if token in ("-o", "-MF", "-MT", "-MQ"):
            index += 2
            continue
        if token in ("-MD", "-MMD", "-MP"):
            index += 1
            continue
        command.append("-S" if token == "-c" else token)
        index += 1
    if "-S" not in command:
        raise benchlib.BenchError("the compile command of the library has no -c")
    return command + ["-o", output]


def object_of_build(build_dir):
    """The object the build made of predicates.cpp."""
    for directory, _, files in os.walk(os.path.join(build_dir, "src")):
        for name in files:
            if name in (LIBRARY_SOURCE + ".o", LIBRARY_SOURCE + ".obj"):
                if LIBRARY_TARGET + ".dir" in directory:
                    return os.path.join(directory, name)
    raise benchlib.BenchError(f"{build_dir}: no object of {LIBRARY_SOURCE} (was the library built?)")


def is_arm64(tokens):
    """Whether the compile command `tokens` makes code for arm64."""
    for index, token in enumerate(tokens):
        if token == "-arch" and index + 1 < len(tokens):
            return tokens[index + 1] in ("arm64", "arm64e")
        if token.startswith("--target=") or (token == "-target" and index + 1 < len(tokens)):
            target = token.split("=", 1)[1] if "=" in token else tokens[index + 1]
            return target.startswith(("arm64", "aarch64"))
        if token in ("-m32", "-mx32"):
            return False
    return platform.machine() in ("arm64", "aarch64")


# --- The functions of an object and of an assembly file --------------------

def parse_symbols(nm_output):
    """[(address, symbol)] of the functions that `nm -n` lists, by address; a leading underscore
    of Mach-O is kept. Local labels of the assembler (L..., ltmp...) are left out."""
    symbols = []
    for line in nm_output.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1] in "Tt" and not re.match(r"(L|\.L|ltmp)", fields[2]):
            symbols.append((int(fields[0], 16), fields[2]))
    return sorted(symbols)


def text_symbols(nm, path):
    return parse_symbols(placement_scan.run([nm, "-n", path]))


def demangled(symbols):
    """{symbol: readable name}, by c++filt where there is one."""
    filt = shutil.which("c++filt")
    if not filt or not symbols:
        return {symbol: symbol for symbol in symbols}
    output = placement_scan.run([filt], input="\n".join(symbols) + "\n").splitlines()
    return dict(zip(symbols, output))


def select(pattern, functions, names):
    """The index in `functions` of the one function whose name or symbol contains `pattern`.

    A pattern that is the whole name, or the whole symbol, selects that
    function even if it is also a part of another's.
    """
    exact = [i for i, (_, symbol) in enumerate(functions)
             if pattern in (symbol, symbol.lstrip("_"), names[symbol])]
    found = exact or [i for i, (_, symbol) in enumerate(functions)
                      if pattern in names[symbol] or pattern in symbol]
    if len(found) != 1:
        listed = "".join(f"\n    {names[functions[i][1]]}" for i in found[:12])
        raise benchlib.BenchError(
            f"'{pattern}' selects {len(found)} functions of the library, not one{listed}")
    return found[0]


def label_lines(lines, symbols):
    """{symbol: index of the line `symbol:`} for the function labels of an assembly file."""
    wanted, found = set(symbols), {}
    for index, line in enumerate(lines):
        label = LABEL.match(line)
        if label and label.group(1) in wanted:
            if label.group(1) in found:
                raise benchlib.BenchError(f"the assembly defines {label.group(1)} twice")
            found[label.group(1)] = index
    missing = [symbol for symbol in symbols if symbol not in found]
    if missing:
        raise benchlib.BenchError(f"the assembly has no label {missing[0]}")
    return found


def is_instruction(line):
    """Whether a line of assembly is an instruction: no label, directive, comment or blank."""
    text = line.strip()
    return bool(text) and not text.startswith((".", ";", "#", "//", "@")) and not LABEL.match(line)


def padding_directive(size, arm64):
    """`size` bytes that are never executed: nop instructions on arm64, zeros elsewhere."""
    if size % 4 or size < 0:
        raise benchlib.BenchError(f"a padding of {size} bytes is not a multiple of 4")
    if arm64:
        return f"\t.fill\t{size // 4}, 4, {NOP_ARM64:#x}\n"
    return f"\t.space\t{size}\n"


def padded_assembly(lines, labels, paddings, arm64):
    """The assembly with `paddings` = {symbol: bytes} written in front of those functions.

    The padding stands in front of the directives that belong to the label
    (.globl, .p2align, ...), so that the alignment the compiler asked for
    still applies to the function, behind the padding.
    """
    insert = {}
    for symbol, size in paddings.items():
        if not size:
            continue
        at = labels[symbol]
        while at > 0 and PROLOGUE.match(lines[at - 1]):
            at -= 1
        insert[at] = padding_directive(size, arm64)
    return [insert.get(index, "") + line for index, line in enumerate(lines)]


def parse_insert(text):
    """'F+OFFSET:INSTRUCTION' -> (F, offset, instruction)."""
    found = re.match(r"(.+)\+(0[xX][0-9a-fA-F]+|\d+):\s*(\S.*)$", text)
    if not found:
        raise benchlib.BenchError(f"--insert: '{text}' is not FUNCTION+OFFSET:INSTRUCTION")
    offset = int(found.group(2), 0)
    if offset % 4:
        raise benchlib.BenchError(f"--insert: the offset {offset} is not a multiple of 4")
    return found.group(1), offset, found.group(3)


def assembly_with_inserts(lines, labels, inserts, sizes):
    """The assembly with every (symbol, offset, instruction) of `inserts` in place.

    arm64: every instruction is four bytes, so the instruction at an offset
    is found by counting. `sizes` = {symbol: bytes of the function in the
    object}: a function whose lines do not add up to its size (data or an
    alignment inside it) is refused, because the count would be wrong.
    """
    function_starts = sorted(labels.values())
    added = {}
    for symbol, offset, instruction in inserts:
        start = labels[symbol]
        later = [at for at in function_starts if at > start]
        end = later[0] if later else len(lines)
        body = [index for index in range(start + 1, end) if is_instruction(lines[index])]
        if 4 * len(body) != sizes[symbol]:
            raise benchlib.BenchError(
                f"--insert: {symbol} has {len(body)} instructions in the assembly and "
                f"{sizes[symbol]} bytes in the object: offsets in it cannot be counted")
        if offset >= sizes[symbol]:
            raise benchlib.BenchError(
                f"--insert: {symbol} is {sizes[symbol]} bytes long, the offset is {offset}")
        added.setdefault(body[offset // 4], []).append(f"\t{instruction}\n")
    return ["".join(added.get(index, [])) + line for index, line in enumerate(lines)]


def largest_alignment(lines):
    """The largest alignment, in bytes, that a line of the assembly asks for (at least 1).

    `.p2align N` and `.align N` of Mach-O and of ELF for arm are powers of
    two; an `.align N` with N above 15 can only be a number of bytes.
    """
    largest = 1
    for line in lines:
        found = re.match(r"\s*\.(p2align|align|balign)\s+(\d+)", line)
        if found:
            value = int(found.group(2))
            power = found.group(1) == "p2align" or (found.group(1) == "align" and value <= 15)
            largest = max(largest, 1 << value if power else value)
    return largest


def function_sizes(functions, end):
    """{symbol: bytes up to the next function} for [(address, symbol)] in order; the last
    function ends at `end`."""
    ends = [address for address, _ in functions[1:]] + [end]
    return {symbol: stop - address for (address, symbol), stop in zip(functions, ends)}


def paddings_of(pad, period, first, until, growth=0):
    """{index of a function: bytes in front of it} for one placement.

    `growth`: the bytes that --insert added to the functions that move; the
    function `until` stands that much further on already.
    """
    paddings = {first: pad}
    if until is not None:
        paddings[until] = (-pad - growth) % period
    return paddings


# --- Linking ----------------------------------------------------------------

def link_command(tokens, archive, output):
    """The link command of bench_predicates with `archive` in place of the library's."""
    tokens = placement_scan.without_dependency_file(tokens)
    at = [i for i, token in enumerate(tokens)
          if os.path.basename(token) == placement_scan.LIBRARY_ARCHIVE]
    if len(at) != 1:
        raise benchlib.BenchError(
            f"the link command of bench_predicates names {placement_scan.LIBRARY_ARCHIVE} "
            f"{len(at)} times, expected once")
    return [archive if i == at[0] else (output if placement_scan.is_output(tokens, i) else token)
            for i, token in enumerate(tokens)]


def addresses_in_program(program_symbols, object_symbols, where="the program", only=None):
    """{symbol: address in the linked program} for the functions of the library's object.

    Both arguments are [(address, symbol)]. The linker keeps the code of an
    object together and in its order, so a function lies where the exported
    functions say: at the address of an exported function plus the distance
    the two have in the object. Checked: every exported function gives the
    same answer, and the program has the symbol at the address computed for
    it (it may have the same name at other addresses too: the test-only
    builds of the library have functions of the same names).

    With `only`, a set of symbols, exactly those must be in place, and the
    others are left out. Without it, a symbol that is not in place is left
    out: what a compiler puts into another section than the code of its
    functions (the cold halves that GCC splits off, whose addresses in an
    ELF object count from the start of their own section) does not lie
    where this arithmetic puts it, and such code is not what the tool moves.
    """
    in_object = {symbol: address for address, symbol in object_symbols}
    in_program = {}
    for address, symbol in program_symbols:
        in_program.setdefault(symbol, set()).add(address)
    anchors = [symbol for symbol in in_object if symbol.lstrip("_") in ANCHORS]
    if not anchors:
        raise benchlib.BenchError("the library's object exports none of " + ", ".join(ANCHORS))
    slides = set()
    for anchor in anchors:
        if len(in_program.get(anchor, ())) != 1:
            raise benchlib.BenchError(f"{where}: {anchor} is not defined exactly once")
        slides.add(next(iter(in_program[anchor])) - in_object[anchor])
    if len(slides) != 1:
        raise benchlib.BenchError(
            f"{where}: the exported functions of the library do not lie as far apart as in "
            "its object: the linker did not keep the object's code together")
    slide = slides.pop()
    addresses = {}
    for symbol, address in in_object.items():
        if only is not None and symbol not in only:
            continue
        if address + slide in in_program.get(symbol, ()):
            addresses[symbol] = address + slide
        elif only is not None:
            raise benchlib.BenchError(
                f"{where}: {symbol} is not at {address + slide:#x}, where the object's layout "
                "puts it")
    return addresses


def check_placement(reference, addresses, functions, first, until, period, pad, growth=None,
                    slack=ALIGNMENT_SLACK):
    """The functions that were to move moved by the padding, the others kept their place.

    `reference` and `addresses` are {symbol: address} without and with the
    padding; `functions` the object's functions in order; `growth` =
    {symbol: bytes --insert added to it}; `slack`: a function that moves may
    lie less than this from where the padding alone would put it.
    """
    growth = growth or {}
    grown = 0
    for index, (_, symbol) in enumerate(functions):
        moved = addresses[symbol] - reference[symbol]
        if index < first:
            if moved:
                raise benchlib.BenchError(
                    f"padding {pad}: {symbol} moved by {moved} bytes and stands in front of the "
                    "padding")
        elif until is not None and index >= until:
            if moved % period:
                raise benchlib.BenchError(
                    f"padding {pad}: {symbol} moved by {moved} bytes, which is no multiple of "
                    f"{period}: the compiler's alignments took up a part of the padding. Use "
                    "paddings and a period that are multiples of the alignment of its functions")
        else:
            if abs(moved - pad - grown) >= slack:
                raise benchlib.BenchError(
                    f"padding {pad}: {symbol} moved by {moved} bytes, expected {pad + grown}")
            grown += growth.get(symbol, 0)


def describe(address):
    """Where a function lies: its offset in 4 KiB, in 1 KiB and in a 64-byte line."""
    return f"{address % 4096:4d} ({address % 1024:4d}, {address % 64:2d})"


# --- The scan ---------------------------------------------------------------

class Library:
    """The library of a build as assembly, and what it takes to link a variant of it."""

    def __init__(self, build_dir, work):
        self.nm, self.ar = shutil.which("nm"), shutil.which("ar")
        if not self.nm or not self.ar:
            raise benchlib.BenchError("the scan needs `nm` and `ar` on the PATH")
        compile_tokens, compile_dir = (makefile_compile_command(build_dir)
                                       or ninja_compile_command(build_dir) or (None, None))
        if compile_tokens is None:
            raise benchlib.BenchError(
                f"{build_dir}: neither a Makefile nor a Ninja build of the library")
        self.work = work
        self.arm64 = is_arm64(compile_tokens)
        self.compiler = [compile_tokens[0]] + placement_scan.target_flags(compile_tokens)

        # The assembly of the build's object, checked against that object.
        self.built_object = object_of_build(build_dir)
        with open(self.built_object, "rb") as file:
            built_bytes = file.read()
        self.object_key = hashlib.sha256(built_bytes).hexdigest()
        assembly = os.path.join(work, f"predicates.{self.object_key[:12]}.s")
        plain_object = assembly[:-2] + ".o"
        if not (os.path.isfile(assembly) and os.path.isfile(plain_object)):
            placement_scan.run(assembly_command(compile_tokens, assembly + ".partial.s"),
                               cwd=compile_dir)
            placement_scan.run(self.compiler + ["-c", assembly + ".partial.s", "-o", plain_object])
            os.replace(assembly + ".partial.s", assembly)
        with open(plain_object, "rb") as file:
            if file.read() != built_bytes:
                raise benchlib.BenchError(
                    f"the assembly of {LIBRARY_SOURCE}, assembled, is not the object of the "
                    f"build ({self.built_object}): the placements would not have its "
                    "instructions")
        with open(assembly) as file:
            self.lines = file.readlines()
        self.functions = text_symbols(self.nm, plain_object)
        self.names = demangled([symbol for _, symbol in self.functions])
        self.labels = label_lines(self.lines, [symbol for _, symbol in self.functions])

        # The link of the harness, and the other members of the library's archive.
        self.link_tokens, self.link_dir = placement_scan.find_link_command(build_dir)
        archive = next(os.path.normpath(os.path.join(self.link_dir, token))
                       for token in self.link_tokens
                       if os.path.basename(token) == placement_scan.LIBRARY_ARCHIVE)
        self.members = [member for member in placement_scan.run([self.ar, "t", archive]).splitlines()
                        if member and not member.startswith("__.SYMDEF")]
        if os.path.basename(self.built_object) not in self.members:
            raise benchlib.BenchError(
                f"{archive} has no member {os.path.basename(self.built_object)}")
        self.member_dir = os.path.join(work, "members")
        os.makedirs(self.member_dir, exist_ok=True)
        placement_scan.run([self.ar, "x", archive], cwd=self.member_dir)
        self.program_of_build = benchlib.find_binary(build_dir)

    def link(self, lines):
        """(directory, binary, [(address, symbol)] of the object) of the program whose library
        is the assembly `lines`. Kept under a digest of what it is made of."""
        key = hashlib.sha256("\n".join(
            [self.object_key, "".join(lines), " ".join(self.link_tokens)]
            + self.members).encode()).hexdigest()
        stem = os.path.join(self.work, "p-" + key[:16])
        made_object = os.path.join(stem, os.path.basename(self.built_object))
        binary = os.path.join(stem, "bench_predicates")
        if not os.path.isfile(os.path.join(stem, "complete")):
            os.makedirs(stem, exist_ok=True)
            source = os.path.join(stem, "predicates.s")
            with open(source, "w") as file:
                file.writelines(lines)
            placement_scan.run(self.compiler + ["-c", source, "-o", made_object])
            os.unlink(source)
            archive = os.path.join(stem, placement_scan.LIBRARY_ARCHIVE)
            if os.path.exists(archive):
                os.unlink(archive)
            placement_scan.run([self.ar, "qc", archive] + [
                made_object if member == os.path.basename(self.built_object)
                else os.path.join(self.member_dir, member) for member in self.members])
            placement_scan.run([shutil.which("ranlib") or "ranlib", archive])
            placement_scan.run(link_command(self.link_tokens, archive, binary), cwd=self.link_dir)
            with open(os.path.join(stem, "complete"), "w") as file:
                file.write("linked\n")
        return stem, binary, text_symbols(self.nm, made_object)


def main(argv=None):
    options = parse_arguments(argv)
    made = []
    try:
        build_dir = os.path.abspath(options.build_dir)
        work = os.path.abspath(options.work_dir or os.path.join(build_dir, "placement-functions"))
        os.makedirs(work, exist_ok=True)
        library = Library(build_dir, work)
        # The functions that can be moved and checked: those of the object
        # that the program of the build has where the object's layout puts
        # them.
        reference = addresses_in_program(text_symbols(library.nm, library.program_of_build),
                                         library.functions, library.program_of_build)
        functions = [(address, symbol) for address, symbol in library.functions
                     if symbol in reference]
        names = library.names
        if options.list:
            sizes = function_sizes(functions, functions[-1][0])
            for address, symbol in functions:
                size = sizes[symbol] if symbol != functions[-1][1] else ""
                print(f"{address:#8x} {size:>6}  {names[symbol]}")
            return 0
        if options.only and (options.first or options.until):
            raise benchlib.BenchError("--only goes with neither --from nor --until")
        if not options.only and not options.first:
            raise benchlib.BenchError("which function? --from, --only or --list")
        first = select(options.only or options.first, functions, names)
        until = None
        if options.only:
            until = first + 1 if first + 1 < len(functions) else None
        elif options.until:
            until = select(options.until, functions, names)
            if until <= first:
                raise benchlib.BenchError("--until names a function that is not behind --from's")
        shown = [first] + [select(pattern, functions, names) for pattern in options.show]
        if options.period < 4 or options.period % 4:
            raise benchlib.BenchError("--period must be a positive multiple of 4")
        pads = placement_scan.parse_pads(options.pads)
        predicates = (placement_scan.PREDICATES if options.pred == "all"
                      else options.pred.split(","))
        if options.rounds < 1:
            raise benchlib.BenchError("--rounds must be at least 1")

        # --- The instructions of the experiment, if it has any of its own
        lines, growth = library.lines, {}
        if options.insert:
            if not library.arm64:
                raise benchlib.BenchError("--insert counts instructions of four bytes: arm64 only")
            inserts = []
            for text in options.insert:
                pattern, offset, instruction = parse_insert(text)
                index = select(pattern, functions, names)
                if index < first or (until is not None and index >= until):
                    raise benchlib.BenchError(
                        f"--insert: {names[functions[index][1]]} is not among the functions "
                        "that move")
                inserts.append((functions[index][1], offset, instruction))
            sizes = function_sizes(functions, functions[-1][0])
            lines = assembly_with_inserts(lines, library.labels, inserts, sizes)
            stem, _, grown = library.link(lines)
            made.append(stem)
            grown = [(address, symbol) for address, symbol in grown if symbol in reference]
            if [symbol for _, symbol in grown] != [symbol for _, symbol in functions]:
                raise benchlib.BenchError("--insert: the object has other functions than before")
            new_sizes = function_sizes(grown, grown[-1][0])
            growth = {symbol: new_sizes[symbol] - sizes[symbol] for _, symbol in functions[:-1]}
        moving = functions[first:until]
        total_growth = sum(growth.get(symbol, 0) for _, symbol in moving)

        # --- Every placement: pad, assemble, archive, link
        placements = []
        for pad in pads:
            paddings = {functions[index][1]: size for index, size in
                        paddings_of(pad, options.period, first, until, total_growth).items()}
            stem, binary, in_object = library.link(
                padded_assembly(lines, library.labels, paddings, library.arm64))
            made.append(stem)
            addresses = addresses_in_program(text_symbols(library.nm, binary), in_object, binary,
                                             set(reference))
            if pad == 0 and not options.insert and addresses != reference:
                raise benchlib.BenchError(
                    "the placement without padding is not the program of the build: a function "
                    "of the library lies at another address")
            check_placement(reference, addresses, functions, first, until, options.period, pad,
                            growth, max(ALIGNMENT_SLACK, largest_alignment(library.lines)))
            placements.append({"pad": pad, "binary": binary, "addresses": addresses,
                               "layout": tuple(sorted(addresses.items()))})
        # Paddings that gave the same program (an aligned function takes a
        # padding up, or rounds it up) are one placement, measured once.
        repeated = placement_scan.repeated_placements(placements)
        for placement in placements:
            if placement["pad"] in repeated:
                placement["same_program_as"] = repeated[placement["pad"]]
        measured = [placement for placement in placements if placement["pad"] not in repeated]

        # --- Measure
        arguments = ["--impl", options.impl, "--scale", repr(options.scale),
                     "--seed", str(options.seed), "--pred", ",".join(predicates)]
        if options.workload != "all":
            arguments += ["--workload", options.workload]
        columns, context = [], None
        load_before = benchlib.load_average()
        if not options.no_run:
            for index in range(options.rounds):
                # There and back again, so that a drift of the machine does
                # not look like a pattern over the placements.
                order = measured if index % 2 == 0 else measured[::-1]
                print(f"round {index + 1}/{options.rounds}", file=sys.stderr, flush=True)
                for placement in order:
                    result = benchlib.run_bench(placement["binary"], arguments)
                    context = context or result["context"]
                    metric = benchlib.metric_of(result["context"])[0]
                    for benchmark in result["benchmarks"]:
                        name = benchmark["predicate"] + "/" + benchmark["workload"]
                        if name not in columns:
                            columns.append(name)
                        placement.setdefault("samples", {}).setdefault(name, []).append(
                            placement_scan.sample_of(benchmark, metric))
        load_after = benchlib.load_average()
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    finally:
        if options.discard_binaries:
            for stem in made:
                shutil.rmtree(stem, ignore_errors=True)

    moved = names[functions[first][1]]
    kept = None if until is None else names[functions[until][1]]
    if options.json:
        with open(options.json, "w") as file:
            json.dump({"build_dir": os.path.basename(build_dir), "from": moved, "until": kept,
                       "period": options.period, "insert": options.insert,
                       "implementation": options.impl, "cell": options.cell,
                       "rounds": 0 if options.no_run else options.rounds, "context": context,
                       "load_avg_1min": [load_before, load_after],
                       "placements": [{"pad": placement["pad"],
                                       "address": placement["addresses"][functions[first][1]],
                                       "entries": {names[functions[index][1]]:
                                                   placement["addresses"][functions[index][1]]
                                                   for index in shown},
                                       "until_address": None if until is None else
                                       placement["addresses"][functions[until][1]],
                                       "same_program_as": placement.get("same_program_as"),
                                       "samples": placement.get("samples", {})}
                                      for placement in placements]}, file, indent=1)
            file.write("\n")

    # --- The table
    print(f"Build: `{os.path.basename(build_dir)}`; the padding stands in front of `{moved}`"
          + ("; everything behind it moves along  " if kept is None else
             f"; `{kept}` and everything behind it keep their address modulo {options.period}  "))
    if options.insert:
        print("NOT the instructions of the build: " + "; ".join(
            f"`{text}`" for text in options.insert) + "  ")
    if context:
        metric, metric_label = benchlib.metric_of(context)
        print(f"Compiler: {context['c_compiler']}; implementation `{options.impl}`  ")
        of_a_process = ("" if options.cell == "total" else
                        "; of each process the median of its kept chunks, not their total")
        print(f"Metric: {metric_label} per call, median of {options.rounds} fresh processes per "
              f"placement (the fastest in parentheses){of_a_process}  ")
        load = "" if load_before is None else f", load average {load_before:.1f} to {load_after:.1f}"
        print(f"Machine: {context['cpu']} ({context['hardware_model']}), {context['os']}{load}")
    note = placement_scan.repeated_note(
        placements, repeated, lambda placement: placement["addresses"][functions[first][1]])
    if note:
        print(note)
    print()
    print("Entries: offset in 4 KiB (in 1 KiB, in the 64-byte line)."
          + "".join(f" Entry {number}: `{names[functions[index][1]]}`."
                    for number, index in enumerate(shown[1:], 2)))
    print()
    header = (["padding", "entry"] + [f"entry {number}" for number in range(2, len(shown) + 1)]
              + [f"`{name}`" for name in columns])
    print("| " + " | ".join(header) + " |")
    print("|" + "--:|" * len(header))
    cell_key = "value" if options.cell == "total" else "chunk_median"
    cells = {name: [] for name in columns}
    for placement in placements:
        row = [str(placement["pad"])] + [describe(placement["addresses"][functions[index][1]])
                                         for index in shown]
        for name in columns:
            if "same_program_as" in placement:
                row.append(f"= padding {placement['same_program_as']}")
                continue
            median, fastest, mark = placement_scan.summarize(placement["samples"][name], cell_key)
            if median is None:
                row.append("invalid")
            else:
                row.append(f"{benchlib.format_number(median)}{mark} "
                           f"({benchlib.format_number(fastest)})")
                cells[name].append((placement["pad"], median, fastest))
        print("| " + " | ".join(row) + " |")
    if repeated and not columns:
        # Nothing was measured (--no-run): the rows have no cell to say it in.
        print()
        print("The same program: " + "; ".join(
            f"padding {pad} = padding {earlier}" for pad, earlier in sorted(repeated.items()))
            + "  ")
    print()
    for name in columns:
        if not cells[name]:
            print(f"`{name}`: no valid measurement at any placement  ")
            continue
        medians = [median for _, median, _ in cells[name]]
        fastest = [value for _, _, value in cells[name]]
        low, high = min(medians), max(medians)
        print(f"`{name}`: {benchlib.format_number(low)} to {benchlib.format_number(high)} over "
              f"{len(medians)} placements (slowest/fastest {high / low:.3f}, slowest at padding "
              f"{cells[name][medians.index(high)][0]}); fastest round of each placement: "
              f"{benchlib.format_number(min(fastest))} to {benchlib.format_number(max(fastest))} "
              f"({max(fastest) / min(fastest):.3f})  ")
    if context and benchlib.metric_of(context)[0] != "cycles":
        print("\nThis scan used wall-clock time. It is not evidence of anything.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
