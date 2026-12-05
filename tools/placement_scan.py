#!/usr/bin/env python3
"""Link placement scan: the same object code at many addresses.

    tools/placement_scan.py --build-dir BUILD [--pads 0:4096:64] [--where library]
        [--pred orient2d] [--workload uniform,stage_A0,stage_A,mix_easy] [--rounds 3]
        [--impl library] [--use sum] [--cell total] [--discard-binaries]

What a call costs can depend on where the linker happens to put the function
(docs/benchmarking.md, "Link placement"). This tool measures that. It takes
the link command of bench_predicates from a CMake build directory and links
the same object files again, once per placement, with one more object in
front of the library's code: N bytes of padding in the text section. Nothing
is compiled again, so every placement runs the same instructions; only their
addresses differ. It then runs the benchmark of every placement in fresh
processes, round after round, and prints per placement where the entry points
lie and the cycles per call of every workload.

    --where library   the padding stands in front of the library's archive: the
                      library's code moves, the harness (the timed loop that
                      calls it) does not. The default.
    --where all       the padding stands in front of the first object: the
                      harness moves, and the library behind it in steps of
                      the library's own alignment. With a padding that is a
                      multiple of that alignment the two move together; with
                      a smaller one the harness moves and the library stays
                      where it is, and a note above the table says at how
                      many addresses the library lies. (The timed loops of
                      the harness move in steps of their own blocks, 256
                      bytes: bench/placement.h.)
    --where harness   two paddings: N bytes in front of the first object, and
                      in front of the library's archive as many as make 4096
                      with them. The harness moves, and the library keeps its
                      place in a 4 KiB period: for what belongs to the timed
                      loops and not to the code they call. The tool checks
                      that the library stayed (it does where N is a multiple
                      of every alignment in the harness: --pads 0:4096:256
                      puts the loops at each of their 16 places).

--pads takes single numbers and ranges START:STOP:STEP (STOP excluded),
separated by commas. The linker rounds the address of what follows the
padding up to the alignment of that code, so a padding moves a function only
in steps of its alignment; the table shows the addresses that resulted. Two
paddings can therefore give the same program: with clang on arm64 the
library is aligned to 512 bytes (two of its functions are), a padding of 64
bytes moves it by 512 or, where it fits into the gap in front of it, not at
all, and the 64 default paddings give 8 or 9 placements: the eight places
that a 4 KiB period has for such a library, and the first of them again,
4 KiB further on, if the gap is smaller than 448 bytes (8 with Apple
clang 21, 9 with LLVM 22, as the benchmark was linked when this was
written). The tool compares where every
symbol of the code lies; a placement that an earlier padding gave already
is not measured again, its row says which one it is, and a note above the
table says how many placements the scan has. (To move the code in smaller
steps than its alignment allows, move a part of it:
tools/placement_functions.py.)

--no-run links the placements, prints the addresses and measures nothing.

--impl library_sign measures the sign-returning functions, and the entries
in the table are then theirs (shewchuk_<name>_sign); --use branch measures
the loop that branches on each result (docs/benchmarking.md, "The
sign-returning functions").

The numbers are the harness's: CPU cycles per call over the chunks it kept,
median over the rounds. A cell is marked `?` if its rounds differ by more
than 3% and `!` if a round was invalid (too few undisturbed chunks: such a
round is left out, and a cell without a valid round reads `invalid`). Under
the table, per workload: the range of the medians over the placements, and
the range of the fastest round of each placement, which one disturbed
process in three does not move. Without a cycle counter the tool measures
wall-clock nanoseconds and says so; such numbers are not evidence.

    --cell total          a process counts with the total of its kept chunks,
                          which is the number the harness reports. The default.
    --cell chunk-median   a process counts with the median of its kept chunks.
                          A few disturbed chunks do not move it, so a scan on
                          a busy machine stays readable. For a workload whose
                          calls all take the same path (uniform, stage_A0,
                          stage_A) it is the total of a quiet machine; for a
                          mixture it is another number than the harness
                          reports, and good only for comparing placements.

Every placement is one more copy of bench_predicates in the work directory
(about 1 MB each: 64 MB for the default scan), named bench_predicates.padN.
They stay there, so that tools/compare_revs.py --binary-a can measure one
against another build; --discard-binaries deletes them, and the padding
objects, once the scan has run.

Exit status: 0 the scan ran; 2 error (also: the linker did not put the
padding where the scan needs it, which the tool checks in every placement).
"""
import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys

import benchlib

PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
# The archive whose code --where library moves, and the symbol of a predicate:
# of its value-returning function, and of its sign-returning one, which is
# what the implementation SIGN_IMPLEMENTATION calls.
LIBRARY_ARCHIVE = "libshewchuk_predicates.a"
SYMBOL = "shewchuk_{}"
SIGN_SYMBOL = "shewchuk_{}_sign"
SIGN_IMPLEMENTATION = "library_sign"
# A cell whose rounds differ by more than this is marked.
SPREAD_MARK = 0.03
# No code that the padding moves is assumed to be aligned to more than this.
MAX_ALIGNMENT = 4096
# The global labels at the start and at the end of the padding, and of the
# second padding of --where harness.
PADDING_MARKER = "shewchuk_placement_padding"
PADDING_END_MARKER = "shewchuk_placement_padding_end"
COUNTER_MARKER = "shewchuk_placement_counter_padding"
COUNTER_END_MARKER = "shewchuk_placement_counter_padding_end"
# --where harness keeps the library at its place in a period of this many bytes.
PERIOD = 4096


def parse_pads(text):
    """'0:128:64,4000' -> [0, 64, 4000]: sorted, without repetitions."""
    pads = set()
    for part in text.split(","):
        fields = part.split(":")
        try:
            numbers = [int(field, 0) for field in fields]
        except ValueError:
            raise benchlib.BenchError(f"--pads: '{part}' is not a number or START:STOP:STEP")
        if len(numbers) == 1:
            pads.add(numbers[0])
        elif len(numbers) == 3 and numbers[2] > 0:
            pads.update(range(*numbers))
        else:
            raise benchlib.BenchError(f"--pads: '{part}' is not a number or START:STOP:STEP")
    if not pads or min(pads) < 0:
        raise benchlib.BenchError("--pads: no placement, or a negative padding")
    return sorted(pads)


def parse_arguments():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build-dir", required=True,
                        help="CMake build directory in which bench_predicates was built "
                             "(Makefile or Ninja generator)")
    parser.add_argument("--pads", default="0:4096:64",
                        help="paddings in bytes (default 0:4096:64: one 4 KiB period in "
                             "steps of a 64-byte line, or of the library's alignment where "
                             "that is more)")
    parser.add_argument("--where", default="library", choices=["library", "all", "harness"],
                        help="what the padding stands in front of (default: library); harness: "
                             "in front of everything, with a second padding that keeps the "
                             "library at its place in a 4 KiB period")
    parser.add_argument("--impl", default="library", help="implementation (default: library)")
    parser.add_argument("--use", default="sum", choices=benchlib.USES,
                        help="what the timed loop does with a result: sum (default) or branch")
    parser.add_argument("--pred", default="orient2d",
                        help="comma-separated predicates, or `all` (default: orient2d)")
    parser.add_argument("--workload", default="uniform,stage_A0,stage_A,mix_easy",
                        help="comma-separated workloads, or `all` (default: uniform,stage_A0,"
                             "stage_A,mix_easy; a workload a predicate does not have is left out)")
    parser.add_argument("--scale", type=float, default=1.0, help="multiply every workload's calls")
    parser.add_argument("--seed", type=int, default=0, help="seed of the input streams")
    parser.add_argument("--rounds", type=int, default=3,
                        help="fresh processes per placement (default 3)")
    parser.add_argument("--cell", default="total", choices=["total", "chunk-median"],
                        help="what a process counts with: the total of its kept chunks (the "
                             "harness's number, the default) or their median (for a busy machine)")
    parser.add_argument("--no-run", action="store_true",
                        help="link and print the addresses, measure nothing")
    parser.add_argument("--work-dir",
                        help="where the placements are linked (default: placement-scan in "
                             "the build directory); the binaries stay there, about 1 MB per "
                             "placement, unless --discard-binaries is given")
    parser.add_argument("--discard-binaries", action="store_true",
                        help="delete the linked placements and their padding objects when "
                             "the scan is done")
    parser.add_argument("--json", help="write every measurement here")
    return parser.parse_args()


def run(command, **kwargs):
    try:
        process = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 text=True, **kwargs)
    except OSError as error:
        raise benchlib.BenchError(f"cannot run {command[0]}: {error}")
    if process.returncode != 0:
        raise benchlib.BenchError(
            f"command failed: {' '.join(command)}\n{process.stdout[-4000:]}")
    return process.stdout


def is_output(tokens, index):
    return (index > 0 and tokens[index - 1] == "-o"
            and os.path.basename(tokens[index]) == "bench_predicates")


def expand_response_files(tokens, directory):
    """The tokens with every @file replaced by the arguments that file holds."""
    expanded = []
    for token in tokens:
        if token.startswith("@") and os.path.isfile(os.path.join(directory, token[1:])):
            with open(os.path.join(directory, token[1:])) as file:
                expanded += shlex.split(file.read())
        else:
            expanded.append(token)
    return expanded


def find_link_command(build_dir):
    """(tokens, directory to run them in) of the link of bench_predicates."""
    link_script = os.path.join(build_dir, "bench", "CMakeFiles", "bench_predicates.dir", "link.txt")
    if os.path.isfile(link_script):
        with open(link_script) as file:
            lines = [shlex.split(line) for line in file if line.strip()]
        directory = os.path.join(build_dir, "bench")
    elif os.path.isfile(os.path.join(build_dir, "build.ninja")):
        output = run(["ninja", "-C", build_dir, "-t", "commands", "bench_predicates"])
        lines, directory = [], build_dir
        for line in output.splitlines():
            tokens, command = shlex.split(line), []
            for token in tokens + ["&&"]:
                if token == "&&":
                    lines.append(command)
                    command = []
                else:
                    command.append(token)
    else:
        raise benchlib.BenchError(
            f"{build_dir}: neither bench/CMakeFiles/bench_predicates.dir/link.txt nor build.ninja. "
            "The scan needs the link command of bench_predicates, which it can find in a build "
            "directory of a Makefile or Ninja generator after bench_predicates was built")
    links = [tokens for tokens in lines
             if any(is_output(tokens, index) for index in range(len(tokens)))]
    if len(links) != 1:
        raise benchlib.BenchError(
            f"{build_dir}: found {len(links)} link commands of bench_predicates, expected 1")
    return expand_response_files(links[0], directory), directory


def is_object(token):
    return token.endswith((".o", ".obj")) and not token.startswith("-")


def target_flags(tokens):
    """The flags of the link command that select what an object is built for."""
    flags, index = [], 1
    while index < len(tokens):
        token = tokens[index]
        if token in ("-arch", "-target", "-isysroot") and index + 1 < len(tokens):
            flags += [token, tokens[index + 1]]
            index += 1
        elif token in ("-m32", "-m64", "-mx32") or token.startswith(("--target=", "--sysroot=")):
            flags.append(token)
        index += 1
    return flags


def without_dependency_file(tokens):
    """The tokens without the option that makes the linker write a dependency file.

    CMake asks GNU-style linkers for one (-Xlinker --dependency-file=FILE, or
    inside -Wl,...): a placement must not overwrite the file of the build.
    """
    kept = []
    for token in tokens:
        if token.startswith("--dependency-file=") and kept and kept[-1] == "-Xlinker":
            kept.pop()
        elif token.startswith("-Wl,"):
            parts = [part for part in token.split(",")[1:]
                     if not part.startswith("--dependency-file=")]
            if parts:
                kept.append(",".join(["-Wl"] + parts))
        else:
            kept.append(token)
    return kept


def placement_command(tokens, where, pad_object, output, counter_object=None):
    """The link command with the padding object in place, writing `output`.

    Nothing else changes, so it must run in the directory of the link it was
    taken from; `pad_object` and `output` are absolute paths. With `where`
    "harness" the padding stands in front of the first object and
    `counter_object`, the second padding, in front of the library's archive.
    """
    tokens = without_dependency_file(tokens)
    first_object = next((i for i, token in enumerate(tokens) if is_object(token)), None)
    archive = next((i for i, token in enumerate(tokens)
                    if os.path.basename(token) == LIBRARY_ARCHIVE), None)
    if first_object is None:
        raise benchlib.BenchError("the link command of bench_predicates names no object file")
    if where in ("library", "harness") and archive is None:
        raise benchlib.BenchError(
            f"the link command of bench_predicates does not name {LIBRARY_ARCHIVE}: "
            f"--where {where} cannot tell where the library's code starts")
    insert_at = archive if where == "library" else first_object
    command = []
    for index, token in enumerate(tokens):
        if index == insert_at:
            command.append(pad_object)
        if where == "harness" and index == archive:
            command.append(counter_object)
        command.append(output if is_output(tokens, index) else token)
    return command


def placement_files(work, pad):
    """(binary, padding source, padding object): the files a placement leaves in `work`."""
    return (os.path.join(work, f"bench_predicates.pad{pad}"),
            os.path.join(work, f"padding_{pad}.s"), os.path.join(work, f"padding_{pad}.o"))


def counter_files(work, pad):
    """(source, object) of the second padding that --where harness leaves in `work`."""
    return (os.path.join(work, f"counter_{pad}.s"), os.path.join(work, f"counter_{pad}.o"))


def counter_padding(pad):
    """The size of the second padding of --where harness: what makes a period with `pad`."""
    return -pad % PERIOD


def make_padding(compiler, flags, source, target, size, marker=PADDING_MARKER,
                 end_marker=PADDING_END_MARKER):
    """An object file with `size` bytes of text between two global labels, and nothing else."""
    with open(source, "w") as file:
        file.write(f"\t.text\n\t.globl\t{marker}\n{marker}:\n"
                   + (f"\t.space\t{size}\n" if size else "")
                   + f"\t.globl\t{end_marker}\n{end_marker}:\n")
        if sys.platform != "darwin":
            # ELF: say that this object needs no executable stack.
            file.write('\t.section\t.note.GNU-stack,"",%progbits\n')
    run([compiler, *flags, "-c", source, "-o", target])


def symbol_addresses(nm_output, binary, names):
    """{name: address} of the defined symbols `names` (with or without a leading underscore)
    in the output of `nm` for `binary`."""
    wanted = {}
    for name in names:
        wanted[name] = wanted["_" + name] = name
    found = {}
    for line in nm_output.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[2] in wanted and fields[1] in "Tt":
            found[wanted[fields[2]]] = int(fields[0], 16)
    missing = [name for name in names if name not in found]
    if missing:
        raise benchlib.BenchError(f"{binary}: no symbol {', '.join(missing)}")
    return found


def code_layout(nm_output):
    """Where the code of a linked program lies: (address, symbol) of every symbol of its text
    in the output of `nm`, sorted, without the label at the end of the padding (which lies
    where the padding ends, whatever the code does).

    Two placements with the same layout are the same program but for the
    bytes of the padding, which are never executed: the linker rounded the
    address of the code behind the padding up to that code's alignment, and
    both paddings fit into the gap in front of it.
    """
    layout = []
    for line in nm_output.splitlines():
        fields = line.split()
        if (len(fields) == 3 and fields[1] in "Tt"
                and fields[2].lstrip("_") != PADDING_END_MARKER):
            layout.append((int(fields[0], 16), fields[2]))
    return tuple(sorted(layout))


def repeated_placements(placements):
    """{padding: the first padding of the scan whose placement is the same program}.

    Every placement has a "layout": something that is equal for two
    placements exactly if every symbol of their code has the same address
    (code_layout). A scan that measured such placements again would report
    more placements than it has.
    """
    first, repeated = {}, {}
    for placement in placements:
        if placement["layout"] in first:
            repeated[placement["pad"]] = first[placement["layout"]]
        else:
            first[placement["layout"]] = placement["pad"]
    return repeated


def repeated_note(placements, repeated, entry):
    """What a scan says above its table if some of its paddings gave the same program, or "".

    `entry(placement)` is the address of a function that the padding moves:
    the note says in which steps it moved.
    """
    if not repeated:
        return ""
    distinct = [placement for placement in placements if placement["pad"] not in repeated]
    # The addresses the function has: two placements may have it at one
    # (--where all, where the code in front of it moved), which is no step.
    entries = sorted({entry(placement) for placement in distinct})
    steps = sorted({later - earlier for earlier, later in zip(entries, entries[1:])})
    moved = ("" if not steps else
             f" The code moved in steps of {', '.join(str(step) for step in steps)} bytes.")
    return (f"NOTE: {len(distinct)} placement{'' if len(distinct) == 1 else 's'}, not "
            f"{len(placements)}: {len(repeated)} of the {len(placements)} paddings give a "
            "program that an earlier padding of this scan gave already, with every symbol of "
            "the code at the same address. The address of aligned code behind a padding is "
            "rounded up to its alignment, and a padding that fits into the gap in front of it "
            f"moves nothing.{moved} Such a placement is not measured again, and its row says "
            "which one it is. Code moves in smaller steps than its alignment only relative to "
            "other code: with a padding in front of a function that stands in front of the "
            "aligned one (tools/placement_functions.py --from).  ")


def stayed_note(placements, repeated, entry, name):
    """What a scan says above its table if the entry it reports on lies at fewer addresses
    than the scan has placements, or "".

    `entry(placement)` is the address of the function `name`. Placements
    that are different programs and have that function at one address
    differ in the code in front of it only: --where all with paddings
    smaller than the library's alignment, where the harness moves and the
    library does not. The table of such a scan shows one address in every
    row.
    """
    distinct = [placement for placement in placements if placement["pad"] not in repeated]
    addresses = {entry(placement) for placement in distinct}
    if len(addresses) == len(distinct):
        return ""
    return (f"NOTE: `{name}` lies at {len(addresses)} "
            f"address{'' if len(addresses) == 1 else 'es'} in the {len(distinct)} placements of "
            "this scan. The padding stands in front of other code, which moved with it; the "
            "library is aligned to more than the steps of the padding and moved only where a "
            "padding did not fit into the gap in front of it. Placements that have the library "
            "at one address differ in where the code in front of it lies, and in nothing else.  ")


def check_moved(placements, symbols):
    """The padding must stand where it was put, and the code right behind it.

    A linker that orders its input in another way, or drops the padding,
    would make every row the same placement, and the scan would show a flat
    line that means nothing. So: the padding starts at the same address in
    every placement and has its size, every entry lies behind its end, and
    at the same distance from its end in every placement, give or take the
    alignment of the code that follows the padding (which the linker rounds
    up to).
    """
    first = placements[0]
    for placement in placements:
        start = placement["addresses"][PADDING_MARKER]
        end = placement["addresses"][PADDING_END_MARKER]
        if start != first["addresses"][PADDING_MARKER]:
            raise benchlib.BenchError(
                f"padding {placement['pad']}: the padding starts at {start:#x}, and at "
                f"{first['addresses'][PADDING_MARKER]:#x} with padding {first['pad']}: the linker "
                "does not lay the input out in the order of the command line")
        if end - start != placement["pad"]:
            raise benchlib.BenchError(
                f"padding {placement['pad']}: the padding is {end - start} bytes long in the "
                "linked program")
        for symbol in symbols:
            behind = placement["addresses"][symbol] - end
            behind_first = first["addresses"][symbol] - first["addresses"][PADDING_END_MARKER]
            if behind < 0 or abs(behind - behind_first) >= MAX_ALIGNMENT:
                raise benchlib.BenchError(
                    f"padding {placement['pad']}: {symbol} lies {behind} bytes behind the end of "
                    f"the padding, and {behind_first} bytes with padding {first['pad']}: the "
                    "padding does not stand in front of the code it was meant to move")


def check_stayed(placements, symbols):
    """--where harness: every entry must lie where it lies in the first placement, modulo
    PERIOD. The second padding brings the library back only if the code in between moved by
    exactly the first one, which it does not where the padding is no multiple of an
    alignment in the harness (the timed loops are aligned to 256 bytes)."""
    first = placements[0]
    for placement in placements:
        for symbol in symbols:
            moved = (placement["addresses"][symbol] - first["addresses"][symbol]) % PERIOD
            if moved:
                raise benchlib.BenchError(
                    f"padding {placement['pad']}: {symbol} lies {moved} bytes further on in its "
                    f"{PERIOD}-byte period than with padding {first['pad']}: the second padding "
                    "did not bring the library back. Use paddings that are multiples of the "
                    "alignments in the harness (--pads 0:4096:256)")


def sample_of(benchmark, metric):
    """What one process measured on one workload, per call.

    "value" is the harness's number: the total over the kept chunks.
    "chunk_median" is the median over the kept chunks (0.0 without one).
    """
    counts = benchmark["chunk_cycles" if metric == "cycles" else "chunk_ns"]
    kept = [count for count, ok in zip(counts, benchmark["chunk_kept"]) if ok]
    chunk_median = benchlib.median(kept) / benchmark["chunk_calls"] if kept else 0.0
    return {"value": benchmark["cycles" if metric == "cycles" else "real_time"],
            "chunk_median": chunk_median, "valid": benchmark["valid"],
            "chunks_kept": benchmark["chunks_kept"]}


def summarize(samples, key="value"):
    """(median, fastest, mark) of the valid rounds of one cell, or (None, None, "").

    `key` is what a round counts with: "value" or "chunk_median" (see
    sample_of). A round the harness calls invalid (too few undisturbed
    chunks) is left out and marked `!`; rounds that differ by more than
    SPREAD_MARK are marked `?`.
    """
    values = [sample[key] for sample in samples if sample["valid"] and sample[key] > 0]
    if not values:
        return None, None, ""
    median = benchlib.median(values)
    mark = "" if len(values) == len(samples) else "!"
    if (max(values) - min(values)) / median > SPREAD_MARK:
        mark += "?"
    return median, min(values), mark


def entry_symbols(predicates, implementation):
    """The functions whose entries the table shows: the ones the timed loop calls."""
    symbol = SIGN_SYMBOL if implementation == SIGN_IMPLEMENTATION else SYMBOL
    return [symbol.format(name) for name in predicates]


def bench_arguments(options, predicates):
    """The arguments every process of the scan is started with."""
    arguments = ["--impl", options.impl, "--scale", repr(options.scale),
                 "--seed", str(options.seed), "--pred", ",".join(predicates)]
    if options.workload != "all":
        arguments += ["--workload", options.workload]
    if options.use != "sum":
        arguments += ["--use", options.use]
    return arguments


def describe(address):
    """Where an entry lies: its offset in a 4 KiB page and in a 64-byte line."""
    return f"{address % 4096:4d} ({address % 64:2d})"


def left_behind(work, pads):
    """(number of files, their bytes) that the placements `pads` have in `work`."""
    sizes = [os.path.getsize(path) for pad in pads
             for path in placement_files(work, pad) + counter_files(work, pad)
             if os.path.isfile(path)]
    return len(sizes), sum(sizes)


def discard(work, pads):
    """Delete the files of the placements `pads`, and `work` itself if nothing else is in it."""
    for pad in pads:
        for path in placement_files(work, pad) + counter_files(work, pad):
            if os.path.isfile(path):
                os.unlink(path)
    try:
        os.rmdir(work)
    except OSError:  # something else is in it: not this scan's to delete
        pass


def main():
    options = parse_arguments()
    try:
        pads = parse_pads(options.pads)
        predicates = PREDICATES if options.pred == "all" else options.pred.split(",")
        unknown = [name for name in predicates if name not in PREDICATES]
        if unknown:
            raise benchlib.BenchError(f"--pred: unknown predicate {', '.join(unknown)}")
        if options.rounds < 1:
            raise benchlib.BenchError("--rounds must be at least 1")
        build_dir = os.path.abspath(options.build_dir)
        tokens, directory = find_link_command(build_dir)
        work = os.path.abspath(options.work_dir or os.path.join(build_dir, "placement-scan"))
        os.makedirs(work, exist_ok=True)
        nm = shutil.which("nm")
        if not nm:
            raise benchlib.BenchError("no `nm` on the PATH: the scan cannot read the addresses")
        symbols = entry_symbols(predicates, options.impl)

        # --- Link every placement
        flags = target_flags(tokens)
        placements = []
        for pad in pads:
            binary, pad_source, pad_object = placement_files(work, pad)
            counter_source, counter_object = counter_files(work, pad)
            make_padding(tokens[0], flags, pad_source, pad_object, pad)
            if options.where == "harness":
                make_padding(tokens[0], flags, counter_source, counter_object,
                             counter_padding(pad), COUNTER_MARKER, COUNTER_END_MARKER)
            run(placement_command(tokens, options.where, pad_object, binary, counter_object),
                cwd=directory)
            listing = run([nm, binary])
            placements.append({"pad": pad, "binary": binary, "addresses": symbol_addresses(
                listing, binary, symbols + [PADDING_MARKER, PADDING_END_MARKER]),
                "layout": code_layout(listing)})
        if options.where == "harness":
            check_stayed(placements, symbols)
        else:
            check_moved(placements, symbols)
        # Paddings that gave the same program are one placement, measured once.
        repeated = repeated_placements(placements)
        for placement in placements:
            if placement["pad"] in repeated:
                placement["same_program_as"] = repeated[placement["pad"]]
        measured = [placement for placement in placements if placement["pad"] not in repeated]

        # --- Measure
        arguments = bench_arguments(options, predicates)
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
                            sample_of(benchmark, metric))
        load_after = benchlib.load_average()
    except benchlib.BenchError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2

    # --- What the scan leaves in the work directory (after an error: everything)
    files, size = left_behind(work, pads)
    if options.discard_binaries:
        discard(work, pads)
        print(f"deleted the {len(pads)} placements ({files} files, {size / 1e6:.1f} MB) in {work}",
              file=sys.stderr)
    else:
        print(f"the {len(pads)} placements ({files} files, {size / 1e6:.1f} MB) stay in {work}; "
              "--discard-binaries deletes them", file=sys.stderr)

    # --- Every measurement, before anything is made of it
    if options.json:
        with open(options.json, "w") as file:
            json.dump({"build_dir": os.path.basename(build_dir), "where": options.where,
                       "implementation": options.impl, "use": options.use, "cell": options.cell,
                       "rounds": 0 if options.no_run else options.rounds, "context": context,
                       "load_avg_1min": [load_before, load_after],
                       "placements": [{key: value for key, value in placement.items()
                                       if key not in ("binary", "layout")}
                                      for placement in placements]},
                      file, indent=1)
            file.write("\n")

    # --- The table
    what = {"library": "the library's code", "all": "the harness and the library",
            "harness": "the harness, and a second one behind it keeps the library at its place "
                       f"in a {PERIOD}-byte period"}[options.where]
    print(f"Build: `{os.path.basename(build_dir)}`; the padding stands in front of {what}  ")
    if context:
        metric, metric_label = benchlib.metric_of(context)
        use = "" if options.use == "sum" else f", timed loop `--use {options.use}`"
        print(f"Compiler: {context['c_compiler']}; implementation `{options.impl}`{use}  ")
        of_a_process = ("" if options.cell == "total" else
                        "; of each process the median of its kept chunks, not their total")
        print(f"Metric: {metric_label} per call, median of {options.rounds} fresh processes per "
              f"placement{of_a_process}  ")
        load = "" if load_before is None else f", load average {load_before:.1f} to {load_after:.1f}"
        print(f"Machine: {context['cpu']} ({context['hardware_model']}), {context['os']}{load}")
    notes = [repeated_note(placements, repeated,
                           lambda placement: placement["addresses"][symbols[0]])]
    if options.where != "harness":  # there the library stays by design, and the header says so
        notes.append(stayed_note(placements, repeated,
                                 lambda placement: placement["addresses"][symbols[0]], symbols[0]))
    for note in notes:
        if note:
            print(note)
    print()
    print("Entries: offset in the 4 KiB page (offset in the 64-byte line).")
    print()
    header = (["padding"] + [f"`{symbol[len('shewchuk_'):]}` entry" for symbol in symbols] +
              [f"`{c}`" for c in columns])
    print("| " + " | ".join(header) + " |")
    print("|" + "--:|" * len(header))
    cells = {name: [] for name in columns}  # per column: (padding, median, fastest round)
    cell_key = "value" if options.cell == "total" else "chunk_median"
    for placement in placements:
        row = [str(placement["pad"])]
        row += [describe(placement["addresses"][symbol]) for symbol in symbols]
        for name in columns:
            if "same_program_as" in placement:
                row.append(f"= padding {placement['same_program_as']}")
                continue
            median, fastest, mark = summarize(placement["samples"][name], cell_key)
            if median is None:
                row.append("invalid")
            else:
                row.append(benchlib.format_number(median) + mark)
                cells[name].append((placement["pad"], median, fastest))
        print("| " + " | ".join(row) + " |")
    if repeated and not columns:
        # Nothing was measured (--no-run): the rows have no cell to say it in.
        print()
        print("The same program: " + "; ".join(
            f"padding {pad} = padding {first}" for pad, first in sorted(repeated.items())) + "  ")
    print()
    for name in columns:
        if not cells[name]:
            print(f"`{name}`: no valid measurement at any placement  ")
            continue
        medians = [median for _, median, _ in cells[name]]
        fastest = [value for _, _, value in cells[name]]
        low, high = min(medians), max(medians)
        slowest = cells[name][medians.index(high)][0]
        print(f"`{name}`: {benchlib.format_number(low)} to {benchlib.format_number(high)} over "
              f"{len(medians)} placements (slowest/fastest {high / low:.3f}, slowest at "
              f"padding {slowest}); fastest round of each placement: "
              f"{benchlib.format_number(min(fastest))} to {benchlib.format_number(max(fastest))} "
              f"({max(fastest) / min(fastest):.3f})  ")
    if context and benchlib.metric_of(context)[0] != "cycles":
        print("\nThis scan used wall-clock time. It is not evidence of anything.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
