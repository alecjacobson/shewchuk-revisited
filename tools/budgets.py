#!/usr/bin/env python3
"""Budgets for what the shipped library costs besides time. Standard library only.

    tools/budgets.py check --manifest FILE      the gate (ctest: library.budgets)
    tools/budgets.py measure --manifest FILE    print what the gate measures, judge nothing
    tools/budgets.py record BUILD_DIR ...       rewrite tools/budgets.json from builds
    tools/budgets.py record --run ID            ... from the measurements of a CI run (needs gh)
    tools/budgets.py report [--check]           write docs/budgets.md and the block in
                                                docs/building.md (ctest: budgets.report)
    tools/budgets.py history --cxx C++ --cc CC  measure the old revisions named in the file

(The negative control of the gate is tools/test_budgets.py --control FILE,
ctest: negative_control.budgets.)

What is measured, of the static library the project's CMake builds
(shewchuk_predicates: src/predicates.cpp and src/fp_environment.cpp), in a
Release build without sanitizers:

  code     the bytes of the executable sections of each member of the archive,
           read from the archive itself, and of both together
  frames   the stack frame of every function, as the compiler states it
           (clang: -fstack-usage; GCC: -fcallgraph-info=su, which names the
           functions by their symbols), from a second compilation of the same
           sources with the library's flags plus that option. The objects of
           that compilation must be the members of the archive byte for byte.
           On x86 a call pushes the return address: GCC's number contains it,
           clang's does not, and it is added to clang's.
           MSVC has no such option. There the frame is read from the unwind
           information of the object (the stack allocation and the pushes of
           the prologue, plus the return address); a function without unwind
           information is a leaf that allocates nothing.
           Besides the largest frame and the frame of each exported function,
           the sixteen largest frames are held by their rank, whichever
           functions have them: a frame that appears or grows anywhere in the
           library moves a rank, also where no deepest chain passes.
  chains   for each exported function, the deepest chain of frames below it:
           the largest sum of frames over all paths of the call graph that
           start there. The call graph is every reference from the code of
           one function to another function, read from the compiler's assembly
           output of the same command (GCC, clang) or from the relocations of
           the code (MSVC). It is an upper bound on the stack the library
           itself needs: not every path of the graph is a path a call can
           take, and a tail call is counted like a call. It is a bound only if
           the library has no recursion, no call through a pointer and no
           function whose address is taken; the tool checks all three and the
           gate fails otherwise. On x86-64 with the System V ABI a function
           may also use 128 bytes below the stack pointer without moving it
           (the red zone), which no frame counts: a chain there is the sum of
           its frames plus those 128 bytes. What the C library needs below
           the library's own calls into it (memset and the like) is not known
           and not counted; the symbols outside the library that its code
           refers to are listed, and must be the recorded ones.
  header   a translation unit that includes only <shewchuk/predicates.h>,
           preprocessed as C and as C++: its lines that are not empty, their
           bytes with runs of white space as one space, the names it declares
           in the global namespace and the macros it defines
  symbols  the external symbols the archive defines

The gate compares these with tools/budgets.json, which has one entry per
configuration: compiler family and version (the major version; of MSVC, whose
major version has been 19 since 2015, major.minor), operating system and
architecture, instruction set. Each number has the value that was recorded,
a budget (the recorded value plus the tolerance of the file's policy) and a
floor (minus the same): the test fails above the budget and below the floor,
so that a budget follows every change larger than the tolerance, in both
directions. Symbols, names and macros must be exactly the recorded ones; the
header and, without sanitizers, the exported functions are compared in every
build, because they do not depend on how the library is compiled. The
numbers of a build that is not Release, has sanitizers or is a coverage tree
(-DSHEWCHUK_COVERAGE=ON: the library's objects carry counters; a tree that
says it is one and whose objects carry none fails) are not compared, and
the test reports itself as skipped. A Release build whose configuration has
no entry is skipped too, unless the environment variable
SHEWCHUK_BUDGETS_REQUIRED is set (the CI workflow sets it): then it fails,
and the message says whether an entry for another version of the same
compiler exists, which is what an update of a hosted image looks like.

Nothing but `record` writes tools/budgets.json. docs/budgets.md says what
each budget is for and how to move one.
"""
import argparse
import glob
import json
import math
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUDGET_FILE = os.path.join(ROOT, "tools", "budgets.json")
REPORT_FILE = os.path.join("docs", "budgets.md")
BUILDING_FILE = os.path.join("docs", "building.md")
# Of tools/budgets.json and of a measurement. 2: a chain includes the red
# zone where the ABI has one; the largest frames are held by rank; the
# configuration of MSVC has its minor version.
SCHEMA = 2
EXIT_SKIPPED = 77
REQUIRED_VARIABLE = "SHEWCHUK_BUDGETS_REQUIRED"
RECORD_COMMAND = "python3 tools/budgets.py record"


class Problem(Exception):
    """Something the tool cannot read, or a finding that makes a number meaningless."""


# --- Object files --------------------------------------------------------------
# Enough of ELF, Mach-O and COFF to list sections with their sizes and kinds,
# symbols, and (COFF) relocations. An object is a dictionary:
#   format   elf | macho | coff
#   arch     x86-64 | x86-32 | arm64 | arm32 | s390x | other-<number>. The
#            frames are read for the first three only (the assembly readers
#            below); of the others the tool has the sizes and the symbols.
#   sections [{name, size, kind, ...}]  kind: code, read_only, unwind, data, zero, other
#   symbols  [{name, defined, external, function, section, value}]; external:
#            visible to whatever links the object, and to other linked images

ELF_MACHINES = {62: "x86-64", 3: "x86-32", 183: "arm64", 40: "arm32", 22: "s390x"}
MACHO_CPUS = {0x0100000C: "arm64", 0x01000007: "x86-64", 7: "x86-32"}
COFF_MACHINES = {0x8664: "x86-64", 0x14C: "x86-32", 0xAA64: "arm64"}
BIGOBJ_CLASS = bytes.fromhex("c7a1bad1eebaa94baf20faf66aa4dcb8")


def c_string(data, offset):
    end = data.find(b"\0", offset)
    return data[offset:end if end >= 0 else len(data)].decode("utf-8", "replace")


def parse_elf(data):
    wide = data[4] == 2
    order = "<" if data[5] == 1 else ">"
    if wide:
        (_, machine, _, _, _, shoff, _, _, _, _, shentsize, shnum, shstrndx) = struct.unpack_from(
            order + "HHIQQQIHHHHHH", data, 16)
        section_format, symbol_format = order + "IIQQQQIIQQ", order + "IBBHQQ"
    else:
        (_, machine, _, _, _, shoff, _, _, _, _, shentsize, shnum, shstrndx) = struct.unpack_from(
            order + "HHIIIIIHHHHHH", data, 16)
        section_format, symbol_format = order + "IIIIIIIIII", order + "IIIBBH"

    def header(index):
        return struct.unpack_from(section_format, data, shoff + index * shentsize)

    if shoff and shnum == 0:          # more sections than the field holds
        shnum = header(0)[5]
    if shstrndx == 0xFFFF:
        shstrndx = header(0)[6]
    headers = [header(index) for index in range(shnum)]
    names_at = headers[shstrndx][4] if headers else 0
    sections = []
    for name, kind_number, flags, _, offset, size, link, _, _, entsize in headers:
        allocated, writable, executable = flags & 2, flags & 1, flags & 4
        section_name = c_string(data, names_at + name)
        if not allocated:
            kind = "other"
        elif executable:
            kind = "code"
        elif kind_number == 8:        # SHT_NOBITS
            kind = "zero"
        elif writable:
            kind = "data"
        elif section_name.startswith((".eh_frame", ".gcc_except_table")) or kind_number == 0x70000001:
            kind = "unwind"
        else:
            kind = "read_only"
        sections.append({"name": section_name, "size": size, "kind": kind, "type": kind_number,
                         "offset": offset, "link": link, "entsize": entsize})
    symbols = []
    for section in sections:
        if section["type"] != 2:      # SHT_SYMTAB
            continue
        strings_at = sections[section["link"]]["offset"]
        size = struct.calcsize(symbol_format)
        for index in range(1, section["size"] // size):
            fields = struct.unpack_from(symbol_format, data, section["offset"] + index * size)
            if wide:
                name, info, other, shndx, value, _ = fields
            else:
                name, value, _, info, other, shndx = fields
            kind = info & 15
            if kind in (3, 4):        # a section, a file name
                continue
            # Global or weak, and visible outside the program or library the
            # object is linked into: a hidden symbol (as the thunks GCC defines
            # for 32-bit position-independent code are) is not exported.
            visible = (info >> 4) in (1, 2) and (other & 3) in (0, 3)
            symbols.append({"name": c_string(data, strings_at + name), "defined": shndx != 0,
                            "external": visible, "function": kind == 2,
                            "section": shndx, "value": value})
    return {"format": "elf", "arch": ELF_MACHINES.get(machine, f"other-{machine}"),
            "sections": sections, "symbols": [s for s in symbols if s["name"]]}


def parse_macho(data):
    _, cpu, _, _, commands, _, _, _ = struct.unpack_from("<IiiIIIII", data, 0)
    position, sections, symbols = 32, [], []
    for _ in range(commands):
        command, size = struct.unpack_from("<II", data, position)
        if command == 0x19:           # LC_SEGMENT_64
            count = struct.unpack_from("<I", data, position + 64)[0]
            for index in range(count):
                at = position + 72 + index * 80
                name = data[at:at + 16].rstrip(b"\0").decode()
                segment = data[at + 16:at + 32].rstrip(b"\0").decode()
                _, section_size, _, _, _, _, flags = struct.unpack_from("<QQIIIII", data, at + 32)
                if flags & 0x80000400:  # pure or some instructions
                    kind = "code"
                elif segment in ("__LD", "__DWARF") and name != "__compact_unwind":
                    kind = "other"
                elif name in ("__eh_frame", "__compact_unwind"):
                    kind = "unwind"
                elif flags & 0xFF == 1:  # S_ZEROFILL
                    kind = "zero"
                elif segment == "__DATA":
                    kind = "data"
                else:
                    kind = "read_only"
                sections.append({"name": f"{segment},{name}", "size": section_size, "kind": kind})
        elif command == 0x2:          # LC_SYMTAB
            offset, count, strings_at, _ = struct.unpack_from("<IIII", data, position + 8)
            for index in range(count):
                name, kind, section, _, value = struct.unpack_from("<IBBHQ", data, offset + index * 16)
                if kind & 0xE0:       # a debugging entry
                    continue
                text = c_string(data, strings_at + name)
                defined = kind & 0x0E == 0x0E
                in_code = defined and 0 < section <= len(sections) and \
                    sections[section - 1]["kind"] == "code"
                symbols.append({"name": text[1:] if text.startswith("_") else text,
                                # external, and not private to the linked image
                                "defined": defined, "external": kind & 0x11 == 0x01,
                                # ltmp1, L123: labels of the assembler, not functions
                                "function": in_code and not text.startswith(("l", "L")),
                                "section": section, "value": value})
        position += size
    return {"format": "macho", "arch": MACHO_CPUS.get(cpu, f"other-{cpu}"),
            "sections": sections, "symbols": [s for s in symbols if s["name"]]}


def parse_coff(data):
    machine, count = struct.unpack_from("<HH", data, 0)
    if machine == 0 and count == 0xFFFF:
        if data[12:28] != BIGOBJ_CLASS:
            raise Problem("an object that holds no machine code (compiled for link-time code "
                          "generation, or an import object)")
        machine = struct.unpack_from("<H", data, 6)[0]
        count, symbols_at, symbol_count = struct.unpack_from("<III", data, 44)
        sections_at, symbol_size, symbol_format = 56, 20, "<8sIiHBB"
    else:
        symbols_at, symbol_count, optional = struct.unpack_from("<IIH", data, 8)
        sections_at, symbol_size, symbol_format = 20 + optional, 18, "<8sIhHBB"
    if machine not in COFF_MACHINES:
        raise Problem(f"not an object file this tool reads (first bytes {data[:4].hex()})")
    strings_at = symbols_at + symbol_count * symbol_size

    def name_of(raw):
        if raw[:4] == b"\0\0\0\0":
            return c_string(data, strings_at + struct.unpack_from("<I", raw, 4)[0])
        text = raw.rstrip(b"\0").decode("utf-8", "replace")
        if text.startswith("/") and text[1:].isdigit():
            return c_string(data, strings_at + int(text[1:]))
        return text

    sections = []
    for index in range(count):
        raw, _, _, size, offset, relocations_at, _, relocations, _, flags = struct.unpack_from(
            "<8sIIIIIIHHI", data, sections_at + index * 40)
        name = name_of(raw)
        if flags & 0x02000A00:        # discardable, or information for the linker
            kind = "other"
        elif flags & 0x20:
            kind = "code"
        elif flags & 0x80:
            kind = "zero"
        elif flags & 0x80000000:
            kind = "data"
        elif name.startswith((".pdata", ".xdata")):
            kind = "unwind"
        else:
            kind = "read_only"
        sections.append({"name": name, "size": size, "kind": kind, "offset": offset,
                         "relocations_at": relocations_at, "relocations": relocations})
    symbols, index = [], 0
    while index < symbol_count:
        raw, value, section, kind, storage, auxiliary = struct.unpack_from(
            symbol_format, data, symbols_at + index * symbol_size)
        # A section number below zero: a constant (-1, as @feat.00) or a
        # record for a debugger (-2, as .file). Defined in no section, and a
        # reference to nothing.
        symbols.append({"name": name_of(raw), "defined": section > 0, "external": storage == 2,
                        "function": kind == 0x20, "section": section, "value": value,
                        "index": index, "storage": storage, "no_reference": section < 0})
        index += 1 + auxiliary
    return {"format": "coff", "arch": COFF_MACHINES[machine], "sections": sections,
            "symbols": [s for s in symbols if s["name"]], "data": data,
            "symbol_size": symbol_size}


def parse_object(data):
    if data[:4] == b"\x7fELF":
        return parse_elf(data)
    if data[:4] == b"\xcf\xfa\xed\xfe":
        return parse_macho(data)
    if data[:4] in (b"\xce\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xfe\xed\xfa\xcf", b"BC\xc0\xde"):
        raise Problem("an object of a kind this tool does not read (32-bit or universal Mach-O, "
                      "or LLVM bitcode of a link-time-optimized build)")
    return parse_coff(data)


def archive_members(data):
    """[(name, bytes)] of the object files in a static library (ar format)."""
    if data[:8] == b"!<thin>\n":
        raise Problem("a thin archive, which holds no object code itself")
    if data[:8] != b"!<arch>\n":
        raise Problem("not a static library (no ar header)")
    position, long_names, members = 8, b"", []
    while position + 60 <= len(data):
        header = data[position:position + 60]
        if header[58:60] != b"`\n":
            raise Problem(f"damaged archive: no member header at offset {position}")
        name = header[:16].decode("latin-1").rstrip()
        size = int(header[48:58])
        body = data[position + 60:position + 60 + size]
        position += 60 + size + (size & 1)
        if name.startswith("#1/"):    # BSD: the name is in front of the member
            length = int(name[3:])
            name, body = body[:length].rstrip(b"\0").decode(), body[length:]
        elif name == "//":            # GNU and Microsoft: the table of long names
            long_names = body
            continue
        elif name in ("/", "/SYM64/"):  # symbol tables
            continue
        elif name.startswith("/") and name[1:].isdigit():
            start = int(name[1:])
            end = min(x for x in (long_names.find(b"/\n", start), long_names.find(b"\0", start),
                                  len(long_names)) if x >= 0)
            name = long_names[start:end].decode()
        else:
            name = name.rstrip("/")
        if name.startswith("__.SYMDEF"):
            continue
        members.append((name, body))
    return members


def stem_of(path):
    """predicates for .../predicates.cpp.o, predicates.obj, predicates.cpp.s."""
    return re.split(r"[\\/]", path)[-1].split(".")[0]


def section_sizes(parsed):
    sizes = {"code": 0, "read_only": 0, "unwind": 0, "data": 0, "zero": 0}
    for section in parsed["sections"]:
        if section["kind"] in sizes:
            sizes[section["kind"]] += section["size"]
    return sizes


# --- Stack frames as the compiler states them ----------------------------------

def without_cold_suffix(name):
    """GCC puts the unlikely part of f under the label f.cold: the same function."""
    return re.sub(r"\.cold(\.\d+)?$", "", name)


def parse_stack_usage(text):
    """clang's .su: file:line:symbol <tab> bytes <tab> static|dynamic. {symbol: (bytes, how)}."""
    frames = {}
    for line in text.splitlines():
        fields = line.split("\t")
        if len(fields) < 3 or not fields[1].strip().isdigit():
            continue
        name = fields[0].rsplit(":", 1)[-1]
        if name in frames:
            raise Problem(f"two stack-usage records for {name}")
        frames[name] = (int(fields[1]), fields[2].strip())
    return frames


CI_NODE = re.compile(r'^node: \{ title: "([^"]*)" label: "([^"]*)"')
CI_EDGE = re.compile(r'^edge: \{ sourcename: "([^"]*)" targetname: "([^"]*)"')
CI_BYTES = re.compile(r"(\d+) bytes \(([a-z,]+)\)")


def parse_callgraph_info(text):
    """GCC's .ci (-fcallgraph-info=su). ({symbol: (bytes, how)}, {(caller, callee)}).

    A node is titled with the symbol, behind the file name and a colon if the
    function has internal linkage. A function GCC only calls has no byte count."""
    frames, edges = {}, set()
    for line in text.splitlines():
        node = CI_NODE.match(line)
        if node:
            size = CI_BYTES.search(node.group(2))
            if size:
                name = node.group(1).rsplit(":", 1)[-1]
                if name in frames:
                    raise Problem(f"two stack-usage records for {name}")
                frames[name] = (int(size.group(1)), size.group(2))
            continue
        edge = CI_EDGE.match(line)
        if edge:
            edges.add((edge.group(1).rsplit(":", 1)[-1], edge.group(2).rsplit(":", 1)[-1]))
    return frames, edges


def record_file(object_path, extension):
    """The .su or .ci file a compiler wrote for the object at object_path."""
    directory, name = os.path.split(object_path)
    candidates = []
    while "." in name:
        name = name.rsplit(".", 1)[0]
        candidates.append(os.path.join(directory, name + extension))
    for candidate in candidates:
        if os.path.isfile(candidate):
            return candidate
    raise Problem(f"no {extension} file next to {object_path} (looked for "
                  f"{', '.join(os.path.basename(c) for c in candidates)}): the compiler did not "
                  "write its stack-usage record there")


# --- The call graph, from the compiler's assembly output ------------------------

LABEL = re.compile(r'^\s*"?([A-Za-z_.$?@][\w.$?@]*)"?:')
TOKEN = re.compile(r"[A-Za-z_.$][\w.$]*")
POINTER_DIRECTIVES = {".quad", ".long", ".xword", ".word", ".8byte", ".4byte", ".dword", ".int"}
CALLS = {"call", "callq", "calll", "bl"}
INDIRECT_CALLS_ARM = {"blr", "blraa", "blraaz", "blrab", "blrabz"}
INDIRECT_JUMPS_ARM = {"br", "braa", "braaz", "brab", "brabz"}
JUMPS_ARM = {"b", "cbz", "cbnz", "tbz", "tbnz"}
REGISTER = re.compile(r"^(?:[xw]\d+|[re]?[abcd]x|[re]?[sd]i|[re]?[sb]p|r\d+d?)$")
# An operand that addresses memory below the stack pointer: -24(%rsp),
# -8(%rsp,%rax,4); [sp, #-16] (GCC writes [sp, -16]) without the `!` that
# moves sp to it.
BELOW_SP_X86 = re.compile(r"(?<![\w.$)])-(0x[0-9a-fA-F]+|\d+)\(%[re]sp\b")
BELOW_SP_ARM = re.compile(r"\[\s*sp\s*,\s*#?-(0x[0-9a-fA-F]+|\d+)\s*\](?!\s*!)")


def red_zone_bytes(object_format, arch):
    """What a function may use below the stack pointer without moving it.

    The System V ABI for x86-64 (Linux, macOS, the BSDs) gives every function
    128 bytes there, and compilers keep the locals of a function that calls
    nothing in them. Neither a stack-usage record nor a prologue shows that
    use, so no frame counts it. The Windows x64 ABI has no such area (MSVC
    and MinGW write COFF objects), nor has 32-bit x86, nor the ABI of arm64
    as GCC and clang use it. Where this returns 0, scan_assembly() still
    looks, and analyze_frames() reports a function that reaches below the
    stack pointer: the frames would understate."""
    return 128 if arch == "x86-64" and object_format in ("elf", "macho") else 0


def reach_below_stack_pointer(mnemonic, operands, arch):
    """How far below the stack pointer an instruction addresses memory, in bytes (0: not)."""
    if arch == "arm64":
        found = BELOW_SP_ARM.findall(operands)
    else:
        # An lea computes an address and touches nothing: leaq -128(%rsp),
        # %rsp is an allocation, and leaq -98304(%rsp), %r11 is where the
        # loop ends with which GCC probes a large frame page by page
        # (-fstack-clash-protection) before the stack pointer gets there.
        if mnemonic.startswith("lea"):
            return 0
        found = BELOW_SP_X86.findall(operands)
    return max((int(number, 16) if number.lower().startswith("0x") else int(number)
                for number in found), default=0)


# A symbol's entry in the global offset table as an x86 operand: sym@GOT(%ebx),
# sym@GOTPCREL(%rip). Not sym@GOTOFF(%ebx), which is the symbol itself. And
# as an arm64 operand: :got:sym, :got_lo12:sym (ELF), sym@GOTPAGE,
# sym@GOTPAGEOFF (Mach-O).
GOT_ENTRY = re.compile(r"@GOT(?:PCREL\w*)?\(")
GOT_ENTRY_ARM = re.compile(r":got(?:_lo12)?:|@GOTPAGE")


def loads_address(mnemonic, operands, arch):
    """Whether an instruction that names a symbol puts the symbol's address
    into a register, and not what is stored at the symbol."""
    if arch == "arm64":
        # adrp x8, sym@PAGE / add x8, x8, sym@PAGEOFF; adrp x8, :got:sym /
        # ldr x8, [x8, :got_lo12:sym]; sym@GOTPAGE / sym@GOTPAGEOFF. But
        # ldr x8, [x8, :lo12:sym] and ldr x8, [x8, sym@PAGEOFF] load from sym.
        return mnemonic in ("adrp", "adr", "add") or GOT_ENTRY_ARM.search(operands) is not None
    # (An address as an immediate, movq $sym, %rax, is not read as one: a call
    # through that register is then reported as a call through a pointer.)
    return mnemonic.startswith("lea") or GOT_ENTRY.search(operands) is not None


def scan_assembly(text, arch, functions, external, underscore, tables_are_named=False):
    """Who refers to whom in one translation unit's assembly.

    functions: the symbols with a stack-usage record; external: the symbols
    the object leaves undefined. Returns a dictionary:
      edges           {function: {target: "call" | "jump" | "address"}}; a
                      target is a function or an external symbol
      indirect_calls  [(function, instruction)]: calls through a register or
                      memory that no load of a known symbol into the register
                      explains; with tables_are_named also such jumps, unless
                      one of the eight instructions before names a jump table
      indirect_jumps  how many other jumps through a register or memory
      address_taken   [(where, function)]: a function named by something that
                      is not a call or a jump to it, or by data
      below           {function: bytes}: how far below the stack pointer the
                      function addresses memory through %rsp, %esp or sp (the
                      red zone of x86-64, where there is one). A function
                      that reaches it through a frame pointer is not seen.
      seen            the functions whose label was found

    A call through a pointer that is kept in a named variable, inside or
    outside the library, is a call through a pointer: call *hook(%rip), or a
    load of what is stored at `hook` into a register and a call through that
    register. Only the ADDRESS of a symbol in a register (lea, a load of the
    symbol's entry in the global offset table, adrp with add) makes the call
    a call of that symbol. `hook` is then also among the symbols outside the
    library, which the gate compares with the recorded ones.

    A jump through a register is the dispatch of a `switch` through a table,
    or a tail call through a pointer. clang names its tables (a label with
    JTI in it), so the two can be told apart there (tables_are_named). GCC's
    assembly does not say; its own record of calls does, and analyze_frames()
    reads that.
    """
    comment = re.compile(r"//|;" if arch == "arm64" else r"#")
    edges = {name: {} for name in functions}
    result = {"edges": edges, "indirect_calls": [], "indirect_jumps": 0, "address_taken": [],
              "below": {}, "seen": set()}
    current, loaded, recent = None, {}, []

    def symbol(token):
        if underscore and token.startswith("_"):
            token = token[1:]
        return token

    for raw in text.splitlines():
        line = comment.split(raw, 1)[0].rstrip()
        if not line.strip():
            continue
        label = LABEL.match(line)
        if label:
            name = symbol(label.group(1))
            whole = without_cold_suffix(name)
            if whole in functions:
                if whole != current:
                    recent = []
                current = whole
                result["seen"].add(whole)
                loaded = {}
            elif not label.group(1).startswith("Lloh"):  # a hint for Apple's linker, no target
                loaded = {}
            line = line[label.end():]
            if not line.strip():
                continue
        words = line.split(None, 1)
        mnemonic, operands = words[0].lower(), words[1] if len(words) > 1 else ""
        if mnemonic == "notrack":     # x86 with CET: the dispatch of a switch through a table
            result["indirect_jumps"] += 1
            loaded = {}
            continue
        tokens = [symbol(token) for token in TOKEN.findall(operands)]
        named = [without_cold_suffix(token) for token in tokens]
        if mnemonic.startswith("."):
            if mnemonic in POINTER_DIRECTIVES:
                for name in named:
                    if name in functions:
                        result["address_taken"].append(("data", name))
            continue
        if current is None:
            continue
        reach = reach_below_stack_pointer(mnemonic, operands, arch)
        if reach:
            result["below"][current] = max(result["below"].get(current, 0), reach)
        if arch == "arm64":
            is_call = mnemonic in CALLS
            is_jump = mnemonic in JUMPS_ARM or mnemonic.startswith("b.")
            indirect_call = mnemonic in INDIRECT_CALLS_ARM
            indirect_jump = mnemonic in INDIRECT_JUMPS_ARM
        else:
            through_pointer = operands.lstrip().startswith("*")
            is_call = mnemonic in CALLS and not through_pointer
            is_jump = mnemonic.startswith("j") and not through_pointer
            indirect_call = mnemonic in CALLS and through_pointer
            indirect_jump = mnemonic.startswith("j") and through_pointer
        targets = [name for name, token in zip(named, tokens)
                   if name in functions or token in external]
        registers = [token for token in tokens if REGISTER.match(token)]
        if indirect_call or indirect_jump:
            # A call through a register that was just loaded with the address
            # of a known symbol is a call of that symbol (Apple clang calls
            # ___chkstk_darwin this way), and so is one through the symbol's
            # own entry in the global offset table. Through any other memory
            # (call *hook(%rip), call *(%rax), call *16(%rax)) it is a call
            # through a pointer that is stored there.
            operand = operands.lstrip()[1:].lstrip()
            if arch != "arm64" and not operand.startswith("%"):
                explained = targets if GOT_ENTRY.search(operand) else []
            else:
                explained = [loaded[r] for r in registers[:1] if r in loaded]
            through_table = indirect_jump and (
                any("JTI" in token for earlier in recent[-8:] for token in earlier)
                or any(token.startswith((".L", "L")) and not REGISTER.match(token)
                       for token in TOKEN.findall(operands)))
            for name in explained:
                edges[current].setdefault(name, "call" if indirect_call else "jump")
            if not explained:
                for name in targets:  # what it names is still referred to
                    edges[current].setdefault(name, "address")
                if indirect_call or (tables_are_named and not through_table):
                    result["indirect_calls"].append((current, " ".join(line.split())))
                else:
                    result["indirect_jumps"] += 1
            loaded = {}
            continue
        recent.append(TOKEN.findall(operands))
        for name, token in zip(named, tokens):
            if name not in functions and token not in external:
                continue
            if name == current and token != current:
                continue              # into the function's own unlikely part, or back
            if is_call or is_jump:
                edges[current].setdefault(name, "call" if is_call else "jump")
            else:
                edges[current].setdefault(name, "address")
                if name in functions:
                    result["address_taken"].append((current, name))
                # Only an instruction that puts the ADDRESS of the symbol into
                # a register makes a later call through that register a call
                # of the symbol. One that loads what is stored at the symbol
                # (a pointer kept in a variable) does not.
                if loads_address(mnemonic, operands, arch):
                    for register in registers:
                        loaded[register] = name
                else:
                    for register in registers:
                        loaded.pop(register, None)
        if is_call:
            loaded = {}
        elif not targets:
            for register in registers:
                loaded.pop(register, None)
    return result


# --- MSVC: frames from the unwind information, calls from the relocations -------

def coff_relocations(parsed, section):
    """[(offset in the section, symbol index, type)]."""
    data = parsed["data"]
    return [struct.unpack_from("<IIH", data, section["relocations_at"] + index * 10)
            for index in range(section["relocations"])]


def unwind_frame(data, at):
    """Bytes a prologue takes from the stack, from an UNWIND_INFO of x64."""
    count = data[at + 2]
    codes = [(data[at + 4 + 2 * index + 1] & 15, data[at + 4 + 2 * index + 1] >> 4,
              struct.unpack_from("<H", data, at + 4 + 2 * index)[0]) for index in range(count)]
    total, index = 0, 0
    while index < count:
        operation, information, _ = codes[index]
        if operation == 0:            # UWOP_PUSH_NONVOL
            total += 8
            index += 1
        elif operation == 1:          # UWOP_ALLOC_LARGE
            if information == 0:
                total += 8 * struct.unpack_from("<H", data, at + 4 + 2 * (index + 1))[0]
                index += 2
            else:
                total += struct.unpack_from("<I", data, at + 4 + 2 * (index + 1))[0]
                index += 3
        elif operation == 2:          # UWOP_ALLOC_SMALL
            total += 8 * information + 8
            index += 1
        elif operation in (4, 8):     # a register saved into the frame
            index += 2
        elif operation in (5, 9):
            index += 3
        elif operation == 10:         # UWOP_PUSH_MACHFRAME
            total += 48 if information else 40
            index += 1
        else:                         # UWOP_SET_FPREG, epilogue codes of version 2
            index += 1
    return total


def coff_stack_analysis(parsed):
    """(frames {function: bytes}, scan result as scan_assembly returns it) of an x64 COFF object.

    frames: the stack allocation and the pushes of each function's prologue
    as its unwind information records them (the sum over the entries of a
    function, if it has several), plus the return address. A function without
    unwind information allocates nothing.
    calls: every relocation in a code section that names a function belongs
    to the function it lies in; one behind a call or jump opcode is a call or
    a jump, any other takes the address. A call through a register has no
    relocation and is not seen: see docs/budgets.md."""
    if parsed["arch"] != "x86-64":
        raise Problem(f"frames of MSVC objects are read for x86-64 only, not {parsed['arch']}")
    data = parsed["data"]
    by_index = {symbol["index"]: symbol for symbol in parsed["symbols"]}
    functions = {}
    for symbol in parsed["symbols"]:
        if symbol["function"] and symbol["defined"]:
            functions[symbol["name"]] = symbol
    frames = {name: 8 for name in functions}
    for symbol in parsed["symbols"]:
        match = re.match(r"\$(?:unwind|chain\$\d+)\$(.*)$", symbol["name"])
        if not match or not symbol["defined"] or match.group(1) not in functions:
            continue
        section = parsed["sections"][symbol["section"] - 1]
        frames[match.group(1)] += unwind_frame(data, section["offset"] + symbol["value"])
    by_section = {}
    for name, symbol in functions.items():
        by_section.setdefault(symbol["section"], []).append((symbol["value"], name))
    edges = {name: {} for name in functions}
    result = {"edges": edges, "indirect_calls": [], "indirect_jumps": 0, "address_taken": [],
              "seen": set(functions)}
    for number, section in enumerate(parsed["sections"], 1):
        if section["kind"] not in ("code", "read_only", "data"):
            continue
        owners = sorted(by_section.get(number, []))
        for offset, index, _ in coff_relocations(parsed, section):
            target = by_index.get(index)
            if target is None:
                continue
            name = target["name"]
            owner = None
            if section["kind"] == "code":
                for start, candidate in owners:
                    if start <= offset:
                        owner = candidate
            before = data[section["offset"] + offset - 1] if offset else 0
            before2 = data[section["offset"] + offset - 2] if offset > 1 else 0
            # call or jmp through what is stored at a symbol (FF 15, FF 25).
            # At __imp_name that is the import pointer of a function in a DLL;
            # at anything else, a pointer that is kept in a variable, of the
            # library or outside it.
            through_memory = owner is not None and before2 == 0xFF and before in (0x15, 0x25)
            if through_memory and not name.startswith("__imp_"):
                result["indirect_calls"].append(
                    (owner, f"a call or jump through the pointer stored in {stable_name(name)}"))
            if not (target["function"] or (not target["defined"] and target["external"])):
                continue
            if section["kind"] != "code":
                if name in functions:
                    result["address_taken"].append(("data", name))
                continue
            if owner is None:
                continue
            if before == 0xE8:
                kind = "call"
            elif before == 0xE9 or (before2 == 0x0F and 0x80 <= before <= 0x8F):
                kind = "jump"
            elif through_memory and name.startswith("__imp_"):
                kind = "call"
            elif through_memory:
                kind = "address"
            else:
                kind = "address"
                if name in functions:
                    result["address_taken"].append((owner, name))
            if name != owner or kind != "address":
                edges[owner].setdefault(name, kind)
    return frames, result


# --- Frames and chains of a library ---------------------------------------------

# Functions a compiler defines in an object without a stack-usage record. They
# take nothing from the stack but their return address.
COMPILER_HELPERS = re.compile(r"^__x86\.get_pc_thunk\.")


def return_address_bytes(family, arch):
    """What a compiler's frame leaves out and a call still pushes."""
    if family in ("clang", "apple-clang") and arch in ("x86-64", "x86-32"):
        return 8 if arch == "x86-64" else 4
    return 0


def deepest_chains(frames, edges, roots):
    """({root: (bytes, [function, ...])}, [recursion]): the largest sum of frames on a path.

    A root from which a cycle of calls can be reached has no chain: no sum
    bounds the stack of a recursion. The cycle is reported instead."""
    best = {}

    def visit(name, path):
        if name in best:
            return best[name]
        if name in path:
            raise Problem("recursion: " + " -> ".join(path[path.index(name):] + (name,)))
        below = None
        for target in sorted(edges.get(name, {})):
            if target in frames:
                candidate = visit(target, path + (name,))
                if below is None or candidate[0] > below[0]:
                    below = candidate
        below = below or (0, [])
        best[name] = (frames[name] + below[0], [name] + below[1])
        return best[name]

    chains, cycles = {}, []
    for root in roots:
        try:
            chains[root] = visit(root, ())
        except Problem as problem:
            cycles.append(f"{problem}, reached from {root}: its chain has no bound")
    return chains, cycles


def analyze_frames(members, records, assembly, family):
    """The frames part of a measurement.

    members   {stem: parsed object}, the shipped objects
    records   {stem: path of the .su (clang) or .ci (GCC) file}, None for MSVC
    assembly  {stem: path of the assembly output}, None for MSVC
    """
    frames, edges, external, problems = {}, {}, set(), []
    indirect_jumps, how = 0, {}
    notes = []
    red_zone, below = 0, {}
    for stem, parsed in sorted(members.items()):
        arch = parsed["arch"]
        red_zone = red_zone_bytes(parsed["format"], arch)
        defined = {without_cold_suffix(s["name"]) for s in parsed["symbols"]
                   if s["function"] and s["defined"]}
        undefined = {s["name"] for s in parsed["symbols"] if not s["defined"]}
        if family == "msvc":
            unit_frames, scan = coff_stack_analysis(parsed)
            recorded = {name: (size, "static") for name, size in unit_frames.items()}
        else:
            with open(records[stem], encoding="utf-8", errors="replace") as file:
                text = file.read()
            if family == "gcc":
                recorded, compiler_edges = parse_callgraph_info(text)
            else:
                recorded, compiler_edges = parse_stack_usage(text), None
            extra = return_address_bytes(family, arch)
            recorded = {name: (size + extra, kind) for name, (size, kind) in recorded.items()}
            for name in sorted(defined - set(recorded)):
                if not COMPILER_HELPERS.match(name):
                    problems.append(f"{stem}: the function {name} of the object has no "
                                    "stack-usage record")
                    continue
                recorded[name] = (8 if arch == "x86-64" else 4 if arch == "x86-32" else 0,
                                  "static")
                notes.append(f"{name}: defined by the compiler without a record; counted as "
                             "its return address")
            for name in sorted(set(recorded) - defined):
                problems.append(f"{stem}: a stack-usage record names {name}, which is not a "
                                "function of the shipped object")
            with open(assembly[stem], encoding="utf-8", errors="replace") as file:
                scan = scan_assembly(file.read(), arch, set(recorded), undefined,
                                     underscore=parsed["format"] == "macho",
                                     tables_are_named=family != "gcc")
            for name in sorted(set(recorded) - scan["seen"]):
                problems.append(f"{stem}: the assembly output has no label for {name}")
            if compiler_edges is not None:
                # GCC's own list of calls must be part of what the assembly shows.
                for caller, callee in sorted(compiler_edges):
                    caller, callee = without_cold_suffix(caller), without_cold_suffix(callee)
                    if callee == "__indirect_call":
                        # Also a tail call, which the assembly shows as a jump
                        # through a register like the dispatch of a switch.
                        if caller in scan["edges"] and caller not in {
                                function for function, _ in scan["indirect_calls"]}:
                            scan["indirect_calls"].append(
                                (caller, "recorded by GCC; in the assembly a jump"))
                        continue
                    if caller in scan["edges"] and caller != callee and \
                            callee not in scan["edges"][caller]:
                        problems.append(f"{stem}: GCC records a call from {caller} to {callee} "
                                        "that the assembly scan did not find")
        for name, (size, kind) in recorded.items():
            if name in frames:
                problems.append(f"the symbol {name} is defined in two objects")
            frames[name] = size
            how[name] = kind
            # GCC's "dynamic,bounded": the function also adjusts the stack in
            # its body (arguments pushed on 32-bit x86, a realigned frame), by
            # an amount known at compile time, and the number bounds the whole.
            if kind not in ("static", "dynamic,bounded"):
                problems.append(f"{stem}: the frame of {name} has no bound ({kind}): it "
                                "allocates on the stack at run time")
        for name, targets in scan["edges"].items():
            edges[name] = targets
            external.update(target for target in targets if target not in recorded)
        indirect_jumps += scan["indirect_jumps"]
        for function, instruction in scan["indirect_calls"]:
            problems.append(f"{stem}: a call through a pointer in {function} ({instruction}): "
                            "the chains below do not follow it")
        for where, name in sorted(set(scan["address_taken"])):
            problems.append(f"{stem}: the address of {name} is taken ({where}): a call or jump "
                            "through a pointer could reach it, and the chains do not follow that")
        # MSVC: no assembly is read, and the Windows ABI has no red zone.
        for name, reach in sorted(scan.get("below", {}).items()):
            below[name] = reach
            if reach > red_zone:
                problems.append(
                    f"{stem}: {name} addresses memory {reach} bytes below the stack pointer, "
                    + (f"beyond the red zone of {red_zone} bytes" if red_zone else
                       f"and the tool knows of no red zone for {arch} {parsed['format']}")
                    + ": no frame counts that, and the chains would not be bounds")
    exported = sorted(s["name"] for parsed in members.values() for s in parsed["symbols"]
                      if s["defined"] and s["external"] and s["function"] and s["name"] in frames)
    external = sorted(name for name in external if name not in frames)
    result = {"available": True, "functions": len(frames),
              "bounded_adjustments": sum(kind == "dynamic,bounded" for kind in how.values()),
              "edges": sum(len(targets) for targets in edges.values()),
              "indirect_jumps": indirect_jumps, "external": external, "notes": notes,
              "all": {name: frames[name] for name in sorted(frames)},
              "red_zone": red_zone, "below_stack_pointer": below}
    chains, cycles = deepest_chains(frames, edges, exported)
    problems.extend(cycles)
    largest = max(sorted(frames), key=lambda name: frames[name]) if frames else None
    result["largest"] = {"function": largest, "bytes": frames.get(largest, 0)}
    result["entry"] = {name: frames[name] for name in exported}
    # Whichever function a path ends in may use the red zone: once per chain.
    result["chain"] = {name: {"bytes": total + red_zone,
                              "path": [[step, frames[step]] for step in path]}
                       for name, (total, path) in chains.items()}
    result["problems"] = problems
    return result


RANKED_FRAMES = 16


def ranked_frames(frames):
    """[(function, bytes)] of the largest frames, the largest first (ties: by name)."""
    return sorted(frames.get("all", {}).items(), key=lambda item: (-item[1], item[0]))[
        :RANKED_FRAMES]


# --- The public header ----------------------------------------------------------

HEADER = "shewchuk/predicates.h"
C_TOKEN = re.compile(r'[A-Za-z_]\w*|\d[\w.]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|::|.')
NOT_NAMES = {"const", "volatile", "restrict", "static", "extern", "inline", "constexpr",
             "noexcept", "unsigned", "signed", "int", "long", "short", "char", "double", "float",
             "void", "bool", "auto", "register", "struct", "union", "enum", "class", "typename",
             "__restrict", "__inline", "__extension__", "__cdecl", "__stdcall", "_Noreturn"}


def global_names(preprocessed):
    """The names a preprocessed translation unit declares in the global namespace.

    A scanner for the forms a C header uses, not a parser: functions, objects,
    typedefs, the tags and enumerators of structs, unions and enums,
    namespaces, using-declarations. It raises Problem where it finds no name
    instead of guessing."""
    tokens = [token for token in C_TOKEN.findall(preprocessed) if not token.isspace()]
    names, position = set(), 0

    def behind_group(index, opening, closing):
        """The index behind the group that opens at or after tokens[index]."""
        depth = 0
        while index < len(tokens):
            if tokens[index] == opening:
                depth += 1
            elif tokens[index] == closing:
                depth -= 1
                if depth == 0:
                    return index + 1
            index += 1
        raise Problem(f"the header ends inside {opening} {closing}")

    while position < len(tokens):
        token = tokens[position]
        following = tokens[position + 1] if position + 1 < len(tokens) else ""
        if token in (";", "}"):       # an empty declaration; the end of a linkage block
            position += 1
        elif token == "extern" and following.startswith('"'):
            # extern "C" { ... } and extern "C" int f(void); declare at this level.
            position += 3 if tokens[position + 2:position + 3] == ["{"] else 2
        elif token == "namespace":
            if is_name(following):
                names.add(following)
            while tokens[position] not in ("{", ";"):
                position += 1
            position = behind_group(position, "{", "}") if tokens[position] == "{" \
                else position + 1
        elif token == "template":
            position = behind_group(position + 1, "<", ">")
        elif token in ("static_assert", "_Static_assert"):
            position = behind_group(position + 1, "(", ")")
        else:
            # One declaration: to its semicolon, or to the end of a function's
            # body. A body in braces becomes one item, a list.
            declaration, depth = [], 0
            while position < len(tokens):
                token = tokens[position]
                if token == "{" and depth == 0:
                    end = behind_group(position, "{", "}")
                    declaration.append(tokens[position + 1:end - 1])
                    position = end
                    if not ({"struct", "union", "enum", "class", "="} & set(
                            item for item in declaration if isinstance(item, str))):
                        break         # the body of a function
                    continue
                position += 1
                if token == ";" and depth == 0:
                    break
                depth += token in ("(", "[")
                depth -= token in (")", "]")
                declaration.append(token)
            names.update(declared_names(declaration))
    return sorted(names)


def is_name(token):
    return isinstance(token, str) and re.match(r"[A-Za-z_]\w*$", token) is not None \
        and token not in NOT_NAMES


def declared_names(declaration):
    """The names one declaration at namespace scope declares (see global_names)."""
    items, index = [], 0
    while index < len(declaration):   # attributes and type operators say nothing about names
        item = declaration[index]
        if item in ("__attribute__", "__declspec", "alignas", "_Alignas", "__asm__", "asm",
                    "decltype", "__decltype", "typeof", "__typeof__", "__typeof"):
            index = skip_group_in(declaration, index + 1)
            continue
        items.append(item)
        index += 1
    if not items:
        return []
    if items[0] == "using":
        if items[1] == "namespace":
            return []
        candidates = [item for item in (items[:items.index("=")] if "=" in items else items)
                      if is_name(item) and item != "using"]
        return candidates[-1:]
    names = []
    for position, item in enumerate(items):
        if item in ("struct", "union", "enum", "class") and position + 1 < len(items):
            rest = items[position + 1:]
            if rest and rest[0] in ("class", "struct"):   # enum class
                rest = rest[1:]
            if rest and is_name(rest[0]):
                names.append(rest[0])
                rest = rest[1:]
            bodies = [at for at, part in enumerate(rest) if isinstance(part, list)]
            if bodies:                # behind the tag: a base or an underlying type, the body
                if item == "enum":
                    first = True
                    for inner in rest[bodies[0]]:
                        if first and is_name(inner):
                            names.append(inner)
                        first = inner == ","
                rest = rest[bodies[0] + 1:]
            items = rest
            break
    # What is left declares objects, functions or typedef names, separated by
    # commas outside parentheses.
    declarators, depth = [[]], 0
    for item in items:
        if isinstance(item, list):
            continue
        if item == "," and depth == 0:
            declarators.append([])
            continue
        depth += item in ("(", "[")
        depth -= item in (")", "]")
        declarators[-1].append(item)
    for declarator in declarators:
        if not declarator:
            continue
        if "(" in declarator:
            at = declarator.index("(")
            if declarator[at + 1:at + 2] in (["*"], ["&"], ["^"]):   # a pointer to a function
                inside = [item for item in declarator[at + 1:] if is_name(item)]
                name = inside[0] if inside else None
            else:
                name = declarator[at - 1] if at else None
        else:
            ends = [declarator.index(mark) for mark in ("=", "[", ":") if mark in declarator]
            before = [item for item in declarator[:min(ends)] if is_name(item)] if ends \
                else [item for item in declarator if is_name(item)]
            name = before[-1] if before else None
        if not is_name(name):
            raise Problem("cannot find the declared name in: " +
                          " ".join(str(item) for item in declarator[:12]))
        names.append(name)
    return names


def skip_group_in(tokens, index):
    """The index behind the parenthesized group that starts at tokens[index]."""
    depth = 0
    while index < len(tokens):
        if tokens[index] == "(":
            depth += 1
        elif tokens[index] == ")":
            depth -= 1
            if depth == 0:
                return index + 1
        index += 1
    return index


def normalized(preprocessed):
    """(lines that are not empty, their bytes with runs of white space as one space)."""
    lines = [" ".join(line.split()) for line in preprocessed.splitlines()]
    lines = [line for line in lines if line and not line.startswith("#")]
    return lines


def run_compiler(command, work):
    process = subprocess.run(command, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if process.returncode != 0:
        raise Problem(f"{' '.join(command)} exited with status {process.returncode}: "
                      f"{process.stderr.decode(errors='replace').strip()[-2000:]}")
    return process.stdout.decode("utf-8", "replace")


def split_flags(flags, msvc):
    return shlex.split(flags, posix=not msvc)


def preprocess(manifest, language, source, defines=False):
    """The preprocessed text of a file, with the flags of the build."""
    msvc = manifest["kind"] in ("msvc", "clang-cl")
    cxx = language == "cxx"
    compiler = manifest["cxx" if cxx else "cc"]
    flags = split_flags(manifest["cxx_flags" if cxx else "c_flags"], msvc)
    if msvc:
        command = [compiler, "/nologo", *flags, "/I", manifest["include"], "/EP",
                   "/TP" if cxx else "/TC"]
        if cxx and manifest.get("cxx_standard_flag"):
            command.append(manifest["cxx_standard_flag"])
        if defines:
            command.append("/d1PP")
    else:
        command = [compiler, *flags, "-I", manifest["include"], "-E", "-P", "-x",
                   "c++" if cxx else "c"]
        if cxx and manifest.get("cxx_standard_flag"):
            command.append(manifest["cxx_standard_flag"])
        if defines:
            command.append("-dD")
    return run_compiler(command + [source], manifest["work"])


def defined_macros(text):
    return {match.group(1) for match in re.finditer(r"^\s*#\s*define\s+(\w+)", text, re.M)}


def measure_header(manifest):
    work = manifest["work"]
    result = {}
    for language, extension in (("c", "c"), ("cxx", "cpp")):
        including = os.path.join(work, f"budget_header.{extension}")
        empty = os.path.join(work, f"budget_empty.{extension}")
        with open(including, "w", encoding="utf-8") as file:
            file.write(f"#include <{HEADER}>\n")
        with open(empty, "w", encoding="utf-8") as file:
            file.write("\n")
        text = preprocess(manifest, language, including)
        lines = normalized(text)
        result[language] = {"lines": len(lines), "bytes": sum(len(line) + 1 for line in lines),
                            "names": global_names("\n".join(lines))}
        try:
            macros = defined_macros(preprocess(manifest, language, including, defines=True))
            macros -= defined_macros(preprocess(manifest, language, empty, defines=True))
        except Problem:
            macros = set()
        # MSVC's /d1PP is not documented. Where it prints nothing, say so
        # instead of reporting that the header defines no macro.
        result[language]["macros"] = sorted(macros) if macros else None
    return result


# --- A build, as the manifest that CMake writes describes it --------------------

FAMILIES = {"GNU": "gcc", "Clang": "clang", "AppleClang": "apple-clang", "MSVC": "msvc"}
FAMILY_NAMES = {"gcc": "GCC", "clang": "clang", "apple-clang": "Apple clang", "msvc": "MSVC",
                "clang-cl": "clang-cl"}
SYSTEM_NAMES = {"linux": "Linux", "darwin": "macOS", "windows": "Windows"}
ISA_PROBE = """
#if defined(__AVX512F__)
shewchuk_isa avx512
#elif defined(__AVX2__) && defined(__FMA__)
shewchuk_isa avx2+fma
#elif defined(__AVX2__)
shewchuk_isa avx2
#elif defined(__AVX__)
shewchuk_isa avx
#elif defined(__SSE4_2__)
shewchuk_isa sse4.2
#elif defined(__ARM_FEATURE_SVE)
shewchuk_isa sve
#else
shewchuk_isa baseline
#endif
#if defined(_M_FP_STRICT)
shewchuk_isa fp-strict
#endif
"""


def read_manifest(path):
    manifest = {}
    with open(path, encoding="utf-8") as file:
        for line in file:
            if "=" in line:
                key, value = line.rstrip("\r\n").split("=", 1)
                manifest[key] = value
    manifest["path"] = path
    os.makedirs(manifest["work"], exist_ok=True)
    return manifest


def find_manifests(build):
    """The manifests of a build directory, the Release one first."""
    found = sorted(glob.glob(os.path.join(build, "tests", "budgets", "manifest-*.txt")),
                   key=lambda path: (not path.lower().endswith("-release.txt"), path))
    if not found:
        raise Problem(f"{build} has no tests/budgets/manifest-*.txt: not a build directory of "
                      "this project with the tests enabled, or configured without Python 3")
    return found


def instruction_set(manifest):
    probe = os.path.join(manifest["work"], "budget_isa.cpp")
    with open(probe, "w", encoding="utf-8") as file:
        file.write(ISA_PROBE)
    text = preprocess(manifest, "cxx", probe)
    found = re.findall(r"^\s*shewchuk_isa\s+(\S+)", text, re.M)
    if not found:
        raise Problem("the compiler printed no instruction-set line for the probe")
    return "+".join(found)


def compiler_generation(family, version):
    """The part of a compiler's version that belongs to the configuration.

    For GCC and clang the major version: a new one is a new optimizer, and
    the releases within one moved no frame and less than 0.1% of the code
    (docs/budgets.md, "Compilers and their versions"). MSVC's major version
    says nothing: it has been 19 from Visual Studio 2015 to 2026. There the
    minor version is what changes with a toolset (19.44 is toolset 14.44),
    so both are taken."""
    parts = version.split(".")
    return ".".join(parts[:2]) if family == "msvc" else parts[0]


def configuration_of(manifest, arch):
    family = "clang-cl" if manifest["kind"] == "clang-cl" else \
        FAMILIES.get(manifest["cxx_id"], manifest["cxx_id"].lower())
    version = manifest["cxx_version"]
    system = manifest["system"].lower()
    isa = instruction_set(manifest)
    config = manifest["config"]
    flags = " ".join((manifest["cxx_flags"] + " " +
                      manifest.get("cxx_flags_" + config.lower(), "")).split())
    return {"key": f"{family}-{compiler_generation(family, version)}/{system}-{arch}/{isa}",
            "family": family, "version": version, "system": system, "arch": arch, "isa": isa,
            "build_type": config, "flags": flags, "sanitize": manifest.get("sanitize", ""),
            "coverage": manifest.get("coverage", "")}


def describe(configuration):
    """GCC 15.2.0, Linux x86-64, baseline."""
    version = ".".join(configuration["version"].split(".")[:3])
    return (f"{FAMILY_NAMES.get(configuration['family'], configuration['family'])} {version}, "
            f"{SYSTEM_NAMES.get(configuration['system'], configuration['system'])} "
            f"{configuration['arch']}, {configuration['isa']}")


# A tree configured with -DSHEWCHUK_COVERAGE=ON (tests/coverage/CMakeLists.txt):
# the objects of the library are compiled with clang's source-based coverage.
# Their compiler, target and build type can be those of a configuration with
# an entry, and their code is about twice the size.
COVERAGE_TREE = ("a coverage tree (SHEWCHUK_COVERAGE): the counters of clang's source-based "
                 "coverage are in the code and in the frames of the library's objects, which "
                 "are not the objects that ship")


# Where clang keeps the counters of an instrumented object: a section of this
# name in ELF and, behind the name of its segment, in Mach-O.
COUNTER_SECTION = re.compile(r"(?:^|,)__llvm_prf_cnts$")


def carries_counters(parsed):
    return any(COUNTER_SECTION.search(section["name"]) for section in parsed["sections"])


def coverage_tree_problem(manifest, members):
    """What makes "a coverage tree" untrue of the library a manifest names, or None.

    The manifest is written when a tree is configured and the archive when
    it is built. A tree that was built without the option, configured again
    with it and not built since has a manifest that says coverage tree and
    the objects that ship: the gate would print their numbers, say that they
    are those of instrumented code and report itself as skipped. And a build
    of such a tree that compiled the library a second time would give the
    frames of code without counters."""
    bare = sorted(stem for stem, parsed in members.items()
                  if section_sizes(parsed)["code"] and not carries_counters(parsed))
    if bare:
        return ("the manifest says that this is a coverage tree (SHEWCHUK_COVERAGE), and "
                f"{manifest['library']} has code without the counters of clang's source-based "
                f"coverage (no section __llvm_prf_cnts in: {', '.join(bare)}). The tree was "
                "configured with -DSHEWCHUK_COVERAGE=ON and not built since: build it. (Or "
                "the option no longer instruments the library.)")
    if manifest.get("stack_usage"):
        return ("the manifest says that this is a coverage tree (SHEWCHUK_COVERAGE) and names "
                "a second compilation of the library with -fstack-usage: its frames would be "
                "those of code without counters, printed as the frames of this build. "
                "tests/budgets/CMakeLists.txt makes no such compilation in a coverage tree")
    return None


def not_gated_reason(configuration):
    if configuration["sanitize"]:
        return (f"a sanitizer build ({configuration['sanitize']}): the instrumentation is in "
                "the code and in the frames")
    if configuration.get("coverage"):     # (a measurement made before the key existed has none)
        return COVERAGE_TREE
    if configuration["build_type"].lower() != "release":
        return (f"the build type is '{configuration['build_type']}': the budgets are for the "
                "Release configuration, which is what the library is shipped as")
    return None


def load_library(path, wanted_prefix=None):
    """{stem: (member name, bytes, parsed)} of a static library."""
    with open(path, "rb") as file:
        members = archive_members(file.read())
    library = {}
    for name, body in members:
        stem = stem_of(name)
        if stem in library:
            raise Problem(f"{path}: two members named {stem}")
        library[stem] = (name, body, parse_object(body))
    if not library:
        raise Problem(f"{path}: an archive without members")
    return library


def undefined_symbols(members, defined):
    """The names that the objects of a library refer to and do not define.

    Not the symbols of a COFF object that stand in no section because they
    are a constant or a record for a debugger: they refer to nothing. (This
    list is what an entry without frames records as "called outside the
    library": the first one made from COFF objects, for clang-cl, named
    `.file` and `@feat.00` there.)"""
    return sorted({s["name"] for parsed in members.values() for s in parsed["symbols"]
                   if not s["defined"] and not s.get("no_reference")} -
                  {s["name"] for s in defined})


def measure_library(manifest, prefix=""):
    """Code, symbols and frames of the library a manifest names (prefix: control_)."""
    library = load_library(manifest[prefix + "library"])
    members = {stem: parsed for stem, (_, _, parsed) in library.items()}
    if not prefix and manifest.get("coverage"):      # (the control is never instrumented)
        problem = coverage_tree_problem(manifest, members)
        if problem:
            raise Problem(problem)
    arch = next(iter(members.values()))["arch"]
    result = {"objects": {stem: section_sizes(parsed) for stem, parsed in sorted(members.items())}}
    result["code"] = {stem: sizes["code"] for stem, sizes in result["objects"].items()}
    result["code"]["total"] = sum(result["code"].values())
    defined = [s for parsed in members.values() for s in parsed["symbols"]
               if s["defined"] and s["external"]]
    result["exported"] = sorted(s["name"] for s in defined if s["function"])
    # MSVC puts constants into sections of their own that the linker may merge
    # (__real@..., __xmm@...): external and defined, but nothing a consumer can
    # name. Anything else that is external and no function is listed.
    result["exported_data"] = sorted(s["name"] for s in defined if not s["function"]
                                     and not re.match(r"__(real|xmm|ymm)@|\?\?_C@", s["name"]))
    result["undefined"] = undefined_symbols(members, defined)
    family = "msvc" if manifest["kind"] == "msvc" else \
        FAMILIES.get(manifest["cxx_id"], manifest["cxx_id"].lower())
    frames = {"available": False}
    if manifest["kind"] == "msvc":
        try:
            frames = analyze_frames(members, None, None, "msvc")
            frames["source"] = ("the unwind information and the relocations of the objects "
                                "(MSVC has no option that reports frames)")
            frames["identical"] = True
        except Problem as problem:
            frames = {"available": False, "reason": str(problem)}
    elif not manifest.get(prefix + "stack_usage"):
        # (In a coverage tree the build compiles the control a second time
        # and the library not.)
        frames["reason"] = manifest.get("frames_unavailable") or (
            "a coverage tree: the build makes no second compilation of the library, whose "
            "objects are instrumented" if manifest.get("coverage") else
            "the build made no second compilation with -fstack-usage")
    else:
        twins = {stem_of(path): path for path in manifest[prefix + "stack_usage"].split(";")}
        assembly = {stem_of(path): path for path in manifest[prefix + "assembly"].split(";")}
        if set(twins) != set(members) or set(assembly) != set(members):
            raise Problem(f"the archive has the members {sorted(members)}, the second "
                          f"compilation {sorted(twins)}, the assembly {sorted(assembly)}")
        different = []
        for stem, path in sorted(twins.items()):
            with open(path, "rb") as file:
                twin = file.read()
            # Apple's ar pads a member to a multiple of 8 bytes.
            body = library[stem][1]
            if twin != body and not (body.startswith(twin) and len(body) - len(twin) < 8
                                     and not body[len(twin):].strip(b"\n\0")):
                different.append(stem)
        extension = ".ci" if family == "gcc" else ".su"
        records = {stem: record_file(path, extension) for stem, path in twins.items()}
        frames = analyze_frames(members, records, assembly, family)
        frames["source"] = ("GCC's -fcallgraph-info=su" if family == "gcc" else
                            "clang's -fstack-usage") + \
            " on a second compilation of the same sources with the library's flags"
        frames["identical"] = not different
        if different:
            frames["problems"].append(
                "the objects compiled with the stack-usage option are not the members of the "
                f"archive byte for byte ({', '.join(different)}): either the option changes "
                "the code, or the second compilation does not have the library's flags "
                "(tests/budgets/CMakeLists.txt copies them from the target), or the flags ask "
                "for debug information, which records the directory of each compilation and, "
                "with GCC, its command line")
        frames["return_address"] = return_address_bytes(family, arch)
    result["frames"] = frames
    return result, arch


def measure(manifest):
    result, arch = measure_library(manifest)
    configuration = configuration_of(manifest, arch)
    reason = not_gated_reason(configuration)
    measurement = {"schema": SCHEMA, "configuration": configuration, "gated": reason is None,
                   "not_gated_reason": reason}
    measurement.update(result)
    measurement["header"] = measure_header(manifest)
    return measurement


# --- Budgets --------------------------------------------------------------------

def metrics_of(measurement):
    """{metric: number}, in the order they are printed."""
    metrics = {}
    for stem, size in measurement["code"].items():
        metrics[f"code.{stem}"] = size
    frames = measurement["frames"]
    if frames.get("available"):
        metrics["frame.largest"] = frames["largest"]["bytes"]
        # The largest frames by rank, whichever functions have them: a frame
        # that appears or grows where no deepest chain passes moves a rank.
        # (The first is frame.largest.)
        for rank, (_, size) in enumerate(ranked_frames(frames)[1:], 2):
            metrics[f"frame.rank.{rank:02}"] = size
        for name, size in frames["entry"].items():
            metrics[f"frame.entry.{name}"] = size
        for name, chain in frames["chain"].items():
            metrics[f"frame.chain.{name}"] = chain["bytes"]
    return metrics


def tolerance(policy, metric, value):
    rule = policy["code" if metric.startswith("code.") else "frame"]
    return max(rule["at_least_bytes"], math.ceil(value * rule["percent"] / 100))


def window(policy, metric, value):
    """(floor, budget) of a recorded value."""
    slack = tolerance(policy, metric, value)
    return max(0, value - slack), value + slack


def applicable_notes(budgets, metric, value):
    return [note for note in budgets.get("notes", [])
            if note["metric"] == metric and value >= note.get("at_least", 0)]


def stable_name(symbol):
    """A symbol as the committed file names it.

    MSVC names an anonymous namespace by a hash of the path of the source
    file (?A0x3cd068e2), which is another one in every checkout and on every
    runner. The numbers do not depend on it; the names in the file must not."""
    return re.sub(r"\?A0x[0-9a-f]{8}", "?A0x", symbol)


def entry_of(budgets, measurement):
    """What to record for a measurement: the entry of its configuration."""
    configuration = measurement["configuration"]
    frames = measurement["frames"]
    entry = {"compiler": describe(configuration), "version": configuration["version"],
             "flags": configuration["flags"], "metrics": {}}
    for metric, value in metrics_of(measurement).items():
        floor, budget = window(budgets["policy"], metric, value)
        entry["metrics"][metric] = {"recorded": value, "floor": floor, "budget": budget}
    entry["read_only_bytes"] = sum(sizes["read_only"] for sizes in measurement["objects"].values())
    entry["exported_objects"] = measurement["exported_data"]
    entry["calls_out_of_the_library"] = frames.get("external", measurement["undefined"])
    if frames.get("available"):
        entry["frames_from"] = frames["source"]
        entry["functions"] = frames["functions"]
        entry["largest_frame"] = stable_name(frames["largest"]["function"])
        # The functions of frame.largest and frame.rank.02 to .16, in that
        # order. For the reader of a diff: the gate compares the numbers.
        entry["largest_frames"] = [stable_name(name) for name, _ in ranked_frames(frames)]
        deepest = max(sorted(frames["chain"]), key=lambda name: frames["chain"][name]["bytes"])
        entry["deepest_chain"] = {
            "below": deepest,
            "frames": [[stable_name(step), size]
                       for step, size in frames["chain"][deepest]["path"]],
            "red_zone": frames.get("red_zone", 0)}
    else:
        entry["frames_not_measured"] = frames.get("reason", "")
    return entry


def same_compiler_other_version(budgets, configuration):
    """Keys of entries for the same compiler family and target in another version."""
    def family_and_target(key):
        compiler, target = key.split("/", 1)
        return re.sub(r"-[\d.]+$", "", compiler), target

    wanted = family_and_target(configuration["key"])
    return sorted(key for key in budgets["configurations"]
                  if key != configuration["key"] and family_and_target(key) == wanted)


def thousands(number):
    return f"{number:,}"


def names_changed(have, want, limit=8):
    """'; 2 new (a, b); 1 gone (c)' for two lists of names."""
    new, gone = sorted(set(have) - set(want)), sorted(set(want) - set(have))
    return (f"; {len(new)} new" + (f" ({', '.join(new[:limit])}"
                                   f"{', ...' if len(new) > limit else ''})" if new else "")
            + f"; {len(gone)} gone" + (f" ({', '.join(gone[:limit])}"
                                       f"{', ...' if len(gone) > limit else ''})" if gone else ""))


def interface_differences(budgets, measurement):
    """(functions, header): how the exported functions and the public header
    of a measurement differ from the recorded ones, as sentences.

    Neither depends on the compiler, the optimization level or the target:
    the file records them once, and they are compared in every build."""
    functions, header = [], []
    if measurement["exported"] != budgets["exported"]:
        extra = sorted(set(measurement["exported"]) - set(budgets["exported"]))
        missing = sorted(set(budgets["exported"]) - set(measurement["exported"]))
        functions.append("the exported functions are not the recorded ones"
                         + (f"; new: {', '.join(extra)}" if extra else "")
                         + (f"; gone: {', '.join(missing)}" if missing else ""))
    for language, label in (("c", "C"), ("cxx", "C++")):
        for field in ("lines", "bytes", "names", "macros"):
            have = measurement["header"][language][field]
            want = budgets["header"][language][field]
            if have is None or have == want:      # None: macros this compiler cannot list
                continue
            if isinstance(have, list):
                header.append(f"the header as {label}: {field} are not the recorded ones"
                              + names_changed(have, want))
            else:
                header.append(f"the header as {label}: {field} {have}, recorded {want}")
    return functions, header


def judge(budgets, measurement, required):
    """(verdict, lines): verdict is passed, failed or skipped.

    The numbers are compared in a gated build (Release, no sanitizer, no
    coverage tree) whose configuration has an entry. The header is compared
    in every build, and the exported functions in every build without
    sanitizers."""
    configuration = measurement["configuration"]
    lines, failures = [], []
    frames = measurement["frames"]
    metrics = metrics_of(measurement)
    gated = measurement["gated"]
    entry = budgets["configurations"].get(configuration["key"])
    # What the numbers are compared with: nothing, in a build that is not gated.
    compared = entry if gated else None
    lines.append(f"configuration: {configuration['key']}  ({describe(configuration)}; "
                 f"{configuration['build_type']}; flags: {configuration['flags'] or 'none'})")
    if frames.get("available"):
        lines.append(f"frames: {frames['source']}")
        lines.append(f"call graph: {frames['functions']} functions, {frames['edges']} "
                     f"references between them and to {len(frames['external'])} symbols "
                     f"outside the library ({', '.join(frames['external']) or 'none'})")
        if frames.get("bounded_adjustments"):
            lines.append(f"  {frames['bounded_adjustments']} frames are bounds: the compiler "
                         "says that these functions also adjust the stack in their body, by "
                         "a bounded amount that the number includes")
        for note in frames.get("notes", []):
            lines.append("  " + note)
        below = frames.get("below_stack_pointer", {})
        if frames.get("red_zone"):
            lines.append(
                f"red zone: the ABI of this target lets a function use {frames['red_zone']} "
                "bytes below the stack pointer without moving it. No frame counts them; every "
                f"chain does, once. {len(below)} functions of this build are seen to use them"
                + (f", up to {max(below.values())} bytes" if below else "") + ".")
    else:
        lines.append(f"frames: not measured: {frames.get('reason', '')}")
    lines.append("")
    width = max(len(metric) for metric in metrics) + 2
    lines.append(f"{'':{width}}{'measured':>10}"
                 + (f"{'floor':>10}{'budget':>10}" if compared else ""))
    recorded = compared["metrics"] if compared else {}
    notes = []
    for metric, value in metrics.items():
        row = f"{metric:{width}}{thousands(value):>10}"
        if metric in recorded:
            limits = recorded[metric]
            row += f"{thousands(limits['floor']):>10}{thousands(limits['budget']):>10}"
            if value > limits["budget"]:
                row += "  OVER THE BUDGET"
                failures.append(
                    f"{metric} is {thousands(value)}, over its budget of "
                    f"{thousands(limits['budget'])} (recorded: {thousands(limits['recorded'])})")
            elif value < limits["floor"]:
                row += "  BELOW THE FLOOR"
                failures.append(
                    f"{metric} is {thousands(value)}, below the floor of "
                    f"{thousands(limits['floor'])} (recorded: {thousands(limits['recorded'])}): "
                    "an improvement, which the budget has to follow so that it cannot hide "
                    "the next regression")
            # A note belongs to the number that was recorded, not to whatever
            # this build measures: a regression must not be printed as noted.
            for note in applicable_notes(budgets, metric, limits["recorded"]):
                row += f"  [{note['mark']}]"
                if note not in notes:
                    notes.append(note)
        elif compared:
            row += "  NO BUDGET"
            failures.append(f"{metric} has no budget in the entry of this configuration")
        lines.append(row)
    for metric in recorded:
        if metric not in metrics:
            failures.append(f"{metric} has a budget and was not measured")
    for note in notes:
        lines.append(f"[{note['mark']}] {note['text']}")
    lines.append("")
    # What does not depend on the configuration, and is compared in every
    # build: the header, and the exported functions unless a sanitizer may
    # have added its own.
    functions, header = interface_differences(budgets, measurement)
    interface = header + ([] if configuration["sanitize"] else functions)
    if not functions:
        lines.append(f"exported functions: {len(measurement['exported'])}, the recorded ones")
    for language, label in (("c", "C"), ("cxx", "C++")):
        text = measurement["header"][language]
        lines.append(f"header as {label}: {text['lines']} lines, {text['bytes']} bytes, "
                     f"{len(text['names'])} names in the global namespace"
                     + ("" if text["macros"] is not None else
                        "; its macros are not listed by this compiler"))
    # What belongs to the entry of the configuration.
    if compared is not None:
        if measurement["exported_data"] != compared["exported_objects"]:
            failures.append("the external objects the archive defines are not the recorded "
                            f"ones: {', '.join(measurement['exported_data']) or 'none'}, "
                            f"recorded {', '.join(compared['exported_objects']) or 'none'}")
        elif measurement["exported_data"]:
            lines.append("external objects, as recorded: "
                         + ", ".join(measurement["exported_data"]))
        if frames.get("available") and frames["external"] != compared["calls_out_of_the_library"]:
            failures.append(
                "the symbols outside the library that its code refers to are not the recorded "
                "ones" + names_changed(frames["external"], compared["calls_out_of_the_library"])
                + ": what a function outside the library takes from the stack is in no chain, "
                "and a pointer kept in a variable outside the library can be called through")
    findings = failures + (functions if configuration["sanitize"] else []) + \
        list(frames.get("problems", []))
    lines.append("")
    if not gated or entry is None:
        if not gated:
            reason = ("NOT GATED: " + measurement["not_gated_reason"] + ". The numbers above "
                      "are those of this build and are compared with nothing.")
        else:
            others = same_compiler_other_version(budgets, configuration)
            reason = f"no budget is recorded for the configuration {configuration['key']}."
            if others:
                reason += (f" One is recorded for {', '.join(others)}: the same compiler and "
                           "target in another version. If the compiler of this machine or of "
                           "the hosted image was updated, this is that update and nothing in "
                           "the library: record the new compiler's numbers "
                           f"({RECORD_COMMAND} --run <CI run>, or with a build directory) in a "
                           "pull request of its own, and remove the old entry with --drop.")
        lines.extend("finding, not compared in this build: " + finding for finding in findings)
        if interface:
            lines.append(f"FAILED: {len(interface)} finding(s) about the header or the "
                         "exported functions, which are compared in every build")
            lines.extend("  - " + finding for finding in interface)
            lines.append(("" if not gated else "Also: ") + reason)
            lines.append(f"If the interface is meant to change: `{RECORD_COMMAND} "
                         "--accept-interface` with a Release build or a CI run "
                         "(CONTRIBUTING.md, docs/budgets.md).")
            return "failed", lines
        if not gated:
            lines.append(reason)
            return "skipped", lines
        if required:
            lines.append("FAILED: " + reason + f" ({REQUIRED_VARIABLE} is set: a Release "
                         "build without a budget is a failure here.)")
            return "failed", lines
        lines.append("SKIPPED: " + reason)
        return "skipped", lines
    failures = failures + interface + list(frames.get("problems", []))
    if failures:
        lines.append(f"FAILED: {len(failures)} finding(s)")
        lines.extend("  - " + failure for failure in failures)
        if entry["version"] != configuration["version"]:
            lines.append(
                f"NOTE: the entry was recorded with {entry['compiler']}; this compiler is "
                f"version {configuration['version']}. A compiler update alone can move these "
                "numbers. If this change does not touch src/ or include/, that is what "
                "happened: record the numbers again in a pull request that says so.")
        if entry["flags"] != configuration["flags"]:
            lines.append(f"NOTE: the entry was recorded with the flags '{entry['flags']}'; this "
                         f"build has '{configuration['flags']}'.")
        lines.append(
            "A number that moves is a decision. If it is meant to move: "
            f"`{RECORD_COMMAND} <build directory>` for the compilers at hand and "
            f"`{RECORD_COMMAND} --run <CI run>` for those of the CI rewrite tools/budgets.json "
            "and docs/budgets.md (with --accept-interface if the header or the exported "
            "functions are meant to change); the pull request says which numbers moved and "
            "why (CONTRIBUTING.md, docs/budgets.md).")
        return "failed", lines
    lines.append("PASSED: every number is between its floor and its budget")
    return "passed", lines


def load_budgets(path=BUDGET_FILE):
    with open(path, encoding="utf-8") as file:
        budgets = json.load(file)
    if budgets.get("schema") != SCHEMA:
        raise Problem(f"{path}: schema {budgets.get('schema')}, this tool reads {SCHEMA}")
    return budgets


def compact_json(value, indent=0):
    """JSON with one line for every list or dictionary of plain values that fits one."""
    plain = json.dumps(value, ensure_ascii=False)
    if not isinstance(value, (dict, list)) or not value:
        return plain
    if len(plain) + indent <= 100 and not any(isinstance(item, (dict, list)) for item in (
            value.values() if isinstance(value, dict) else value)):
        return plain
    pad = " " * (indent + 1)
    if isinstance(value, dict):
        items = [f"{pad}{json.dumps(key, ensure_ascii=False)}: {compact_json(item, indent + 1)}"
                 for key, item in value.items()]
        return "{\n" + ",\n".join(items) + "\n" + " " * indent + "}"
    items = [pad + compact_json(item, indent + 1) for item in value]
    return "[\n" + ",\n".join(items) + "\n" + " " * indent + "]"


def save_budgets(budgets, path=BUDGET_FILE):
    budgets["configurations"] = dict(sorted(budgets["configurations"].items()))
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(compact_json(budgets) + "\n")


def consistency_problems(budgets):
    """Entries that `record` cannot have written."""
    problems = []
    for key, entry in budgets["configurations"].items():
        for metric, limits in entry["metrics"].items():
            if (limits["floor"], limits["budget"]) != window(budgets["policy"], metric,
                                                            limits["recorded"]):
                problems.append(f"{key}: floor and budget of {metric} are not what the policy "
                                f"of the file gives for the recorded {limits['recorded']}")
    marks = [note["mark"] for note in budgets.get("notes", [])]
    for note in budgets.get("notes", []):
        if not any(note["metric"] in entry["metrics"] and
                   entry["metrics"][note["metric"]]["recorded"] >= note.get("at_least", 0)
                   for entry in budgets["configurations"].values()):
            problems.append(f"the note [{note['mark']}] applies to no recorded number any "
                            "more: remove it from tools/budgets.json")
    if len(set(marks)) != len(marks):
        problems.append("two notes have the same mark")
    return problems


# --- Commands -------------------------------------------------------------------

def write_measurement(manifest, measurement):
    path = os.path.join(manifest["work"], f"measurement-{manifest['config']}.json")
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        json.dump(measurement, file, indent=1)
        file.write("\n")
    return path


def command_measure(options):
    manifest = read_manifest(options.manifest)
    measurement = measure(manifest)
    path = write_measurement(manifest, measurement)
    json.dump(measurement, sys.stdout, indent=1)
    print(f"\nwritten to {path}")
    return 0


def command_check(options):
    manifest = read_manifest(options.manifest)
    measurement = measure(manifest)
    path = write_measurement(manifest, measurement)
    budgets = load_budgets(options.budgets)
    verdict, lines = judge(budgets, measurement, bool(os.environ.get(REQUIRED_VARIABLE)))
    print("\n".join(lines))
    problems = consistency_problems(budgets)
    for problem in problems:
        print("FAILED: tools/budgets.json: " + problem)
    print(f"measurement: {path}")
    if verdict == "failed" or problems:
        return 1
    return EXIT_SKIPPED if verdict == "skipped" else 0


def command_record(options):
    budgets = load_budgets(options.budgets)
    measurements = []
    sources = list(options.sources)
    temporary = None
    if options.run:
        temporary = tempfile.mkdtemp(prefix="budgets-run-")
        subprocess.run(["gh", "run", "download", str(options.run), "--pattern", "budgets-*",
                        "--dir", temporary], check=True, cwd=ROOT)
        sources.append(temporary)
    try:
        for source in sources:
            if os.path.isdir(source) and glob.glob(os.path.join(source, "tests", "budgets",
                                                                 "manifest-*.txt")):
                manifests = find_manifests(source)
                if options.config:
                    manifests = [m for m in manifests
                                 if m.lower().endswith(f"-{options.config.lower()}.txt")]
                manifest = read_manifest(manifests[0])
                measurement = measure(manifest)
                write_measurement(manifest, measurement)
                measurements.append((source, measurement))
            elif os.path.isdir(source):
                for path in sorted(glob.glob(os.path.join(source, "**", "measurement-*.json"),
                                             recursive=True)):
                    with open(path, encoding="utf-8") as file:
                        measurements.append((path, json.load(file)))
            else:
                with open(source, encoding="utf-8") as file:
                    measurements.append((source, json.load(file)))
    finally:
        if temporary:
            shutil.rmtree(temporary, ignore_errors=True)
    if not measurements and not options.drop:
        raise Problem("nothing to record: give build directories, measurement files or --run")
    # recorded: {configuration: how many measurements of it were recorded}
    recorded, status, accepted_from, moved = {}, 0, None, False
    before = dict(budgets["configurations"])
    for source, measurement in measurements:
        if measurement.get("schema") != SCHEMA:
            # Its numbers may mean something else: schema 1 had no red zone in a chain.
            print(f"NOT RECORDED: {source}: measured by another version of this tool (schema "
                  f"{measurement.get('schema')}, this is {SCHEMA}): build and measure again, "
                  "or take a CI run of the tree as it is now")
            status = 1
    measurements = [(source, measurement) for source, measurement in measurements
                    if measurement.get("schema") == SCHEMA]
    # The exported functions and the header are one record for every
    # configuration. With --accept-interface they are taken from the first
    # measurement that can be recorded; every measurement must then agree
    # with them, as it must agree with the recorded ones without the option.
    if options.accept_interface:
        for source, measurement in measurements:
            if not measurement["gated"] or measurement["frames"].get("problems"):
                continue
            functions, header = interface_differences(budgets, measurement)
            budgets["exported"] = measurement["exported"]
            for language in ("c", "cxx"):
                for field, value in measurement["header"][language].items():
                    if value is not None:
                        budgets["header"][language][field] = value
            accepted_from = source
            print(f"interface, as measured in {source}:"
                  + ("" if functions + header else " the recorded one"))
            for difference in functions + header:
                print("    " + difference)
            break
    for source, measurement in measurements:
        key = measurement["configuration"]["key"]
        if not measurement["gated"]:
            print(f"not recorded: {source}: {key}: {measurement['not_gated_reason']}")
            continue
        problems = list(measurement["frames"].get("problems", []))
        functions, header = interface_differences(budgets, measurement)
        if functions + header:
            # Refused, so that the gate is not left failing on an interface
            # that nobody accepted.
            problems += functions + header
            problems.append(
                "the exported functions and the header are recorded once, for every "
                "configuration: " + (
                    f"this measurement differs from the interface taken from {accepted_from}"
                    if accepted_from is not None else
                    f"if they are meant to change, `{RECORD_COMMAND} --accept-interface` "
                    "records them as measured (give every configuration's measurement in "
                    "the same command)"))
        if problems:
            print(f"NOT RECORDED: {source}: {key}:")
            for problem in problems:
                print("  - " + problem)
            status = 1
            continue
        entry = entry_of(budgets, measurement)
        if key in recorded and budgets["configurations"][key]["metrics"] != entry["metrics"]:
            print(f"NOT RECORDED: {source}: a second measurement of {key} with other numbers "
                  "than the first: two legs with one configuration must measure the same")
            status = 1
            continue
        # Several legs can have one configuration (their flags differ in what
        # selects no other instruction set). The last one is the entry.
        budgets["configurations"][key] = entry
        recorded[key] = recorded.get(key, 0) + 1
    # What the command leaves, against what was there: once per configuration.
    for key, legs in recorded.items():
        old, entry = before.get(key), budgets["configurations"][key]
        name = key + (f" ({legs} measurements, the same numbers)" if legs > 1 else "")
        if old is None:
            print(f"recorded: {name} (new)")
            continue
        changes = [f"{metric} {old['metrics'][metric]['recorded']:,} -> {limits['recorded']:,}"
                   for metric, limits in entry["metrics"].items()
                   if metric in old["metrics"]
                   and old["metrics"][metric]["recorded"] != limits["recorded"]]
        moved = moved or bool(changes)
        changes += [f"{metric} {limits['recorded']:,} (new)"
                    for metric, limits in entry["metrics"].items() if metric not in old["metrics"]]
        changes += [f"{metric} (gone)" for metric in old["metrics"] if metric not in entry["metrics"]]
        fields = sorted(field for field in set(entry) | set(old)
                        if field != "metrics" and entry.get(field) != old.get(field))
        if fields:
            changes.append("besides the numbers: " + ", ".join(fields))
        print(f"recorded: {name}" + ("".join("\n    " + line for line in changes) if changes
                                     else ": the entry is unchanged"))
    for key in options.drop or []:
        if budgets["configurations"].pop(key, None) is None:
            raise Problem(f"--drop {key}: no such entry")
        print(f"dropped: {key}")
    kept = sorted(set(budgets["configurations"]) - set(recorded))
    if kept:
        print("kept as they were (no measurement given): " + ", ".join(kept))
        if moved:
            print("  Numbers moved in what was recorded. If the library changed, the entries "
                  "that were kept are out of date: measure them as well, or remove them "
                  "(--drop) if no CI leg has that compiler.")
    save_budgets(budgets, options.budgets)
    if options.budgets == BUDGET_FILE:
        import budgets_report
        budgets_report.write(check=False)
        print(f"written: tools/budgets.json, {REPORT_FILE}, {BUILDING_FILE}")
    return status


def command_report(options):
    import budgets_report
    return budgets_report.write(check=options.check)


# --- Old revisions ---------------------------------------------------------------
# The flags the project's Release configuration gives a GCC-style compiler,
# for the library and for the pristine 1996 file (baseline/CMakeLists.txt).
HISTORY_CXX_FLAGS = "-O3 -DNDEBUG -std=c++20 -fno-fast-math -ffp-contract=off"
HISTORY_C_FLAGS = "-O3 -DNDEBUG -std=gnu99 -w -fno-fast-math -ffp-contract=off"
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]


def compiler_identity(compiler):
    """(family, version) of a GCC-style compiler, from what it says of itself."""
    first = run_compiler([compiler, "--version"], ROOT).splitlines()[0]
    version = re.search(r"(\d+\.\d+(?:\.\d+)?)", first.split(")")[-1] if "clang" not in first
                        else first)
    if not version:
        raise Problem(f"cannot read a version in: {first}")
    family = "apple-clang" if first.startswith("Apple clang") else \
        "clang" if "clang" in first else "gcc"
    return family, version.group(1)


def measure_sources(work, sources, family):
    """Code and frames of translation units compiled here: [(stem, command without -o)]."""
    members, records, assembly = {}, {}, {}
    for stem, command in sources:
        compiled = os.path.join(work, stem + ".o")
        options = ["-fstack-usage"] + (["-fcallgraph-info=su"] if family == "gcc" else [])
        run_compiler(command + options + ["-c", "-o", compiled], work)
        assembly[stem] = os.path.join(work, stem + ".s")
        run_compiler(command + ["-S", "-o", assembly[stem]], work)
        records[stem] = record_file(compiled, ".ci" if family == "gcc" else ".su")
        with open(compiled, "rb") as file:
            members[stem] = parse_object(file.read())
    frames = analyze_frames(members, records, assembly, family)
    code = {stem: section_sizes(parsed)["code"] for stem, parsed in sorted(members.items())}
    code["total"] = sum(code.values())
    return code, frames


def command_history(options):
    """Measure the revisions named in tools/budgets.json with one compiler, and record them."""
    import io
    import tarfile
    budgets = load_budgets()
    history = budgets["history"]
    family, version = compiler_identity(options.cxx)
    work = os.path.abspath(options.work or tempfile.mkdtemp(prefix="budgets-history-"))
    os.makedirs(work, exist_ok=True)
    status = 0
    for row in history["revisions"]:
        tree = os.path.join(work, row["revision"] + ("-pristine" if row.get("pristine") else ""))
        shutil.rmtree(tree, ignore_errors=True)
        os.makedirs(tree)
        paths = ["reference", "baseline"] if row.get("pristine") else ["src", "include"]
        archive = subprocess.run(["git", "-C", ROOT, "archive", row["revision"], "--", *paths],
                                 stdout=subprocess.PIPE, check=True).stdout
        with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
            tar.extractall(tree)
        if row.get("pristine"):
            sources = [("predicates_1996", [
                options.cc, *HISTORY_C_FLAGS.split(), "-DSHEWCHUK_REF_PREFIX=shewchuk_ref_",
                "-I", os.path.join(tree, "reference"), "-I", os.path.join(tree, "baseline"),
                os.path.join(tree, "baseline", "shewchuk_ref.c")])]
        else:
            sources = [(stem_of(path), [options.cxx, *HISTORY_CXX_FLAGS.split(), "-I",
                                        os.path.join(tree, "include"), path])
                       for path in sorted(glob.glob(os.path.join(tree, "src", "*.cpp")))]
        code, frames = measure_sources(tree, sources, family)
        prefix = row["prefix"]
        row["measured"] = {
            "code": code,
            "largest": frames["largest"],
            "entry": {name: frames["entry"].get(prefix + name) for name in PREDICATES},
            "chain": {name: frames["chain"].get(prefix + name, {}).get("bytes")
                      for name in PREDICATES},
            "problems": frames["problems"]}
        print(f"{row['revision']} {row['what']}: code {code['total']:,}, largest frame "
              f"{frames['largest']['bytes']:,}")
        for problem in frames["problems"]:
            print("  finding: " + problem)
    history["compiler"] = f"{FAMILY_NAMES[family]} {version}"
    history["family"] = family
    history["flags"] = HISTORY_CXX_FLAGS
    save_budgets(budgets)
    import budgets_report
    budgets_report.write(check=False)
    if not options.work:
        shutil.rmtree(work, ignore_errors=True)
    return status


def parse_arguments(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("check", "measure"):
        command = commands.add_parser(name)
        command.add_argument("--manifest", required=True,
                             help="tests/budgets/manifest-<config>.txt of a build directory")
        command.add_argument("--budgets", default=BUDGET_FILE, help=argparse.SUPPRESS)
    record = commands.add_parser("record")
    record.add_argument("sources", nargs="*", help="build directories, measurement files, or "
                        "directories that contain measurement-*.json")
    record.add_argument("--run", help="a CI run whose legs uploaded their measurements")
    record.add_argument("--config", help="the configuration of a multi-configuration build")
    record.add_argument("--drop", action="append", help="remove the entry of a configuration")
    record.add_argument("--accept-interface", action="store_true",
                        help="also record the exported functions and the header as measured")
    record.add_argument("--budgets", default=BUDGET_FILE, help=argparse.SUPPRESS)
    report = commands.add_parser("report")
    report.add_argument("--check", action="store_true", help="write nothing; fail if out of date")
    history = commands.add_parser("history")
    history.add_argument("--cxx", required=True)
    history.add_argument("--cc", required=True)
    history.add_argument("--work", help="a directory for the exported revisions and objects")
    return parser.parse_args(arguments)


def main(arguments=None):
    options = parse_arguments(arguments)
    command = {"check": command_check, "measure": command_measure, "record": command_record,
               "report": command_report, "history": command_history}[options.command]
    try:
        return command(options)
    except Problem as problem:
        print(f"FAILED: {problem}")
        return 1


if __name__ == "__main__":
    sys.modules.setdefault("budgets", sys.modules["__main__"])
    sys.exit(main())
