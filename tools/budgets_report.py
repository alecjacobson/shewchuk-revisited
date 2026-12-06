"""The generated parts of docs/budgets.md and docs/building.md (tools/budgets.py report).

Each block stands between its own pair of markers and is written from
committed files only:

  budgets-today     tools/budgets.json: the recorded numbers of every
                    configuration, the notes, the header, the symbols
  budgets-history   tools/budgets.json, "history": the old revisions measured
                    with one compiler (tools/budgets.py history), and the
                    row of today from that compiler's configuration
  budgets-versions  tools/budgets.json, "versions": one experiment, the same
                    source built with the compiler versions of three runner
                    images
  budgets-worst     bench/results: the most expensive row of each predicate
                    in the standard suite, library and 1996 code
  budgets-consumer  (docs/building.md) code size and the stack a call can
                    need, per configuration

`report --check` fails if a block is not what the files give, and if
tools/budgets.json is not a file that `record` can have written. Standard
library only; the output is deterministic.
"""
import json
import os
import re
import sys

import budgets

RESULTS = os.path.join(budgets.ROOT, "bench", "results")
MACHINE = "apple-m4"
BENCH_COMPILERS = [("appleclang-21", "Apple clang 21"), ("gcc-16", "GCC 16"), ("llvm-22", "LLVM 22")]
PREDICATES = ["orient2d", "orient3d", "incircle", "insphere"]
SYSTEM_ORDER = {"linux": 0, "darwin": 1, "windows": 2}


def number(value):
    return "-" if value is None else f"{value:,}"


def display_name(symbol):
    """A readable form of a C++ symbol: its qualified name without the parameters."""
    if symbol.startswith("?"):                     # MSVC
        return symbol[1:].split("@")[0]
    suffix = ""
    clone = re.match(r"(_Z.*?)((?:\.[a-z_]+(?:\.\d+)?)+)$", symbol)
    if clone:
        symbol, suffix = clone.group(1), " (" + clone.group(2)[1:] + ")"
    if not symbol.startswith("_Z"):
        return symbol
    parts, position = [], 3 if symbol.startswith("_ZN") else 2
    while position < len(symbol):
        character = symbol[position]
        if character == "L":                       # internal linkage, as GCC marks it
            position += 1
        elif character.isdigit():
            end = position
            while symbol[end].isdigit():
                end += 1
            length = int(symbol[position:end])
            parts.append(symbol[end:end + length])
            position = end + length
            if not symbol.startswith("_ZN"):
                break
        elif character == "I" and parts:           # template arguments: integers only
            arguments = re.match(r"I((?:L[a-z]n?\d+E)+)E", symbol[position:])
            if not arguments:
                break
            values = re.findall(r"L[a-z](n?\d+)E", arguments.group(1))
            parts[-1] += "<" + ", ".join(value.replace("n", "-") for value in values) + ">"
            position += arguments.end()
        else:
            break
    parts = [part for part in parts if not part.startswith("_GLOBAL__N_")]
    while parts[:1] in (["shewchuk"], ["detail"]) and len(parts) > 1:
        parts = parts[1:]
    return ("::".join(parts) or symbol) + suffix


def ordered(configurations):
    def rank(key):
        compiler, target, isa = key.split("/")
        system, arch = target.split("-", 1)
        return (SYSTEM_ORDER.get(system, 9), arch, isa != "baseline", isa, compiler)
    return sorted(configurations, key=rank)


def short(function):
    return function[len("shewchuk_"):] if function.startswith("shewchuk_") else function


def marked(file, metric, entry):
    """A recorded number with the marks of the notes that apply to it."""
    limits = entry["metrics"].get(metric)
    if limits is None:
        return "not measured"
    text = number(limits["recorded"])
    for note in budgets.applicable_notes(file, metric, limits["recorded"]):
        text += f" [{note['mark']}]"
    return text


def today(file):
    configurations = file["configurations"]
    keys = ordered(configurations)
    exported = file["exported"]
    lines = ["Code, in bytes of the executable sections, and the largest frame of any function:",
             "",
             "| configuration | recorded with | `predicates` | `fp_environment` | together | "
             "largest frame | in | called outside the library |",
             "|---|---|--:|--:|--:|--:|---|---|"]
    for key in keys:
        entry = configurations[key]
        compiler = entry["compiler"].split(",")[0]
        lines.append(
            f"| `{key}` | {compiler} | {marked(file, 'code.predicates', entry)} | "
            f"{marked(file, 'code.fp_environment', entry)} | {marked(file, 'code.total', entry)} | "
            f"{marked(file, 'frame.largest', entry)} | "
            + (f"`{display_name(entry['largest_frame'])}`" if "largest_frame" in entry else "")
            + " | " + ", ".join(f"`{name}`" for name in entry["calls_out_of_the_library"]) + " |")
    red_zones = sorted({configurations[key].get("deepest_chain", {}).get("red_zone", 0)
                        for key in keys} - {0})
    for title, kind in (
            ("The frame each exported function sets up itself, in bytes: what every call "
             "pays, whatever decides it.", "entry"),
            ("The deepest chain of frames below each exported function, its own frame "
             "included, in bytes: an upper bound on the stack the library itself needs "
             "for a call."
             + (f" Where the ABI has a red zone (x86-64 outside Windows) its "
                f"{red_zones[0]} bytes are included." if red_zones else ""), "chain")):
        lines += ["", title, "",
                  "| configuration | " + " | ".join(f"`{short(name)}`" for name in exported) + " |",
                  "|---|" + "--:|" * len(exported)]
        for key in keys:
            entry = configurations[key]
            lines.append(f"| `{key}` | " + " | ".join(
                marked(file, f"frame.{kind}.{name}", entry) for name in exported) + " |")
    ranks = range(1, budgets.RANKED_FRAMES + 1)
    lines += ["", f"The {budgets.RANKED_FRAMES} largest frames of each configuration by rank, "
              "in bytes, whichever functions have them. The gate holds each rank, so a frame "
              "that appears or grows anywhere in the library moves a number, also where no "
              "deepest chain passes.", "",
              "| configuration | " + " | ".join(str(rank) for rank in ranks) + " |",
              "|---|" + "--:|" * len(ranks)]
    for key in keys:
        entry = configurations[key]
        lines.append(f"| `{key}` | " + " | ".join(
            marked(file, "frame.largest" if rank == 1 else f"frame.rank.{rank:02}", entry)
            for rank in ranks) + " |")
    lines += ["", "The functions that have them, in that order:", ""]
    for key in keys:
        names = configurations[key].get("largest_frames")
        if names:
            lines.append(f"- `{key}`: " + ", ".join(f"`{display_name(name)}`" for name in names))
    notes = [note for note in file.get("notes", [])]
    if notes:
        lines.append("")
        for note in notes:
            lines += [f"- **[{note['mark']}]** {note['text']}"]
    not_measured = [(key, configurations[key]["frames_not_measured"]) for key in keys
                    if "frames_not_measured" in configurations[key]]
    for key, reason in not_measured:
        lines += ["", f"Frames of `{key}` are not measured: {reason}."]
    lines += ["", "The deepest chain of each configuration, frame by frame:", ""]
    for key in keys:
        entry = configurations[key]
        if "deepest_chain" not in entry:
            continue
        chain = entry["deepest_chain"]
        steps = " → ".join(f"`{display_name(name)}` {number(size)}" for name, size in chain["frames"])
        if chain.get("red_zone"):
            steps += f", and the red zone {number(chain['red_zone'])}"
        total = entry["metrics"][f"frame.chain.{chain['below']}"]["recorded"]
        lines.append(f"- `{key}`, below `{chain['below']}`: {steps}; together {number(total)}")
    header = file["header"]
    lines += [
        "",
        "A translation unit that includes only `<shewchuk/predicates.h>` is, after "
        f"preprocessing, {header['c']['lines']} lines and {number(header['c']['bytes'])} bytes "
        f"as C and {header['cxx']['lines']} lines and {number(header['cxx']['bytes'])} bytes as "
        "C++ (lines that are not empty; runs of white space counted as one space). In the "
        f"global namespace it declares {len(header['c']['names'])} names, the exported "
        "functions: " + ", ".join(f"`{name}`" for name in header["c"]["names"]) + "; as C++ also "
        + ", ".join(f"`{name}`" for name in header["cxx"]["names"]
                    if name not in header["c"]["names"])
        + f". It defines {len(header['c']['macros'])} macros: "
        + ", ".join(f"`{name}`" for name in header["c"]["macros"]) + ".",
        "",
        f"The archive defines {len(exported)} external functions: "
        + ", ".join(f"`{name}`" for name in exported) + "."]
    objects = {}
    for key in keys:
        for name in configurations[key].get("exported_objects", []):
            objects.setdefault(name, []).append(key)
    for name, where in sorted(objects.items()):
        lines.append(f"It also defines the external object `{name}` in "
                     + ", ".join(f"`{key}`" for key in where) + ".")
    if not objects:
        lines.append("It defines no external object.")
    return "\n".join(lines) + "\n"


def history(file):
    recorded = file["history"]
    rows = recorded["revisions"]
    if not all("measured" in row for row in rows):
        sys.exit("tools/budgets.json: a revision of the history has no measurement: run "
                 "tools/budgets.py history")
    lines = [f"Measured with {recorded['compiler']} on the development machine (arm64 macOS), "
             f"each revision's sources compiled with `{recorded['flags']}`; bytes.",
             "",
             "| revision | what it brought | code | largest frame | in | "
             + " | ".join(f"`{name}`: own frame | chain" for name in PREDICATES) + " |",
             "|---|---|--:|--:|---|" + "--:|--:|" * len(PREDICATES)]
    for row in rows:
        measured = row["measured"]
        where = "1996" if row.get("pristine") else f"#{row['pull']}"
        lines.append(
            f"| `{row['revision']}` ({where}) | {row['what']} | {number(measured['code']['total'])} | "
            f"{number(measured['largest']['bytes'])} | `{display_name(measured['largest']['function'])}` | "
            + " | ".join(f"{number(measured['entry'][name])} | {number(measured['chain'][name])}"
                         for name in PREDICATES) + " |")
    key = [key for key, entry in file["configurations"].items()
           if entry["compiler"].startswith(recorded["compiler"])]
    if len(key) == 1:
        entry = file["configurations"][key[0]]
        metrics = entry["metrics"]
        lines.append(
            f"| this tree | what `{key[0]}` records above | {number(metrics['code.total']['recorded'])} | "
            f"{number(metrics['frame.largest']['recorded'])} | `{display_name(entry['largest_frame'])}` | "
            + " | ".join(f"{number(metrics[f'frame.entry.shewchuk_{name}']['recorded'])} | "
                         f"{number(metrics[f'frame.chain.shewchuk_{name}']['recorded'])}"
                         for name in PREDICATES) + " |")
    findings = [(row, problem) for row in rows for problem in row["measured"].get("problems", [])]
    if findings:
        lines += ["", "What the tool reports for these revisions besides numbers:", ""]
        lines += [f"- `{row['revision']}`: {problem}" for row, problem in findings]
    return "\n".join(lines) + "\n"


def versions(file):
    recorded = file["versions"]
    lines = [f"From {recorded['source']}; bytes.", "",
             "| target | compiler | image | code | largest frame | own frame of `insphere` | "
             "chain below " + " | ".join(f"`{name}`" for name in PREDICATES) + " |",
             "|---|---|---|--:|--:|--:|" + "--:|" * len(PREDICATES)]
    for row in recorded["rows"]:
        lines.append(f"| `{row['target']}` | {row['compiler']} | {row['image']} | "
                     f"{number(row['code'])} | {number(row['largest_frame'])} | "
                     f"{number(row['entry']['insphere'])} | "
                     + " | ".join(number(row["chain"][name]) for name in PREDICATES) + " |")
    # Two versions of one major release on one target: what an update of an
    # image is, as long as the major version stays.
    pairs, largest = [], 0.0
    for first in recorded["rows"]:
        for second in recorded["rows"]:
            a, b = first["compiler"].rsplit(" ", 1), second["compiler"].rsplit(" ", 1)
            if first["target"] == second["target"] and a[0] == b[0] and a[1] < b[1] \
                    and a[1].split(".")[0] == b[1].split(".")[0]:
                change = abs(second["code"] - first["code"]) / first["code"]
                largest = max(largest, change)
                frames = all(first[kind] == second[kind]
                             for kind in ("largest_frame", "entry", "chain", "ranks"))
                outside = first["outside"] == second["outside"]
                pairs.append(f"{first['compiler']} and {b[1]}: code {number(first['code'])} and "
                             f"{number(second['code'])}, "
                             + (f"every frame, each of the {len(first['ranks'])} largest by "
                                "rank, and every chain the same" if frames
                                else "frames or chains differ")
                             + (", and the same symbols outside the library" if outside
                                else ", other symbols outside the library"))
    if pairs:
        lines += ["", "Two versions of one major release, on one target: "
                  + "; ".join(pairs) + f". The largest difference in code is "
                  f"{100 * largest:.2f}%."]
    if recorded.get("note"):
        lines += ["", recorded["note"]]
    return "\n".join(lines) + "\n"


def load_results(kind, compiler):
    path = os.path.join(RESULTS, f"{kind}-{MACHINE}-{compiler}.json")
    if not os.path.isfile(path):
        return None
    with open(path, encoding="utf-8") as file:
        return json.load(file)


def worst(file):
    """The most expensive standard workload of each predicate, per compiler."""
    lines = ["CPU cycles per call (median of the runs of the committed result files, "
             "`bench/results/library-apple-m4-*.json` and `baseline-apple-m4-*.json`): the "
             "most expensive of the standard workloads, with its name.",
             "",
             "| predicate | " + " | ".join(
                 f"{label}: library | 1996 code" for _, label in BENCH_COMPILERS) + " |",
             "|---|" + "--:|--:|" * len(BENCH_COMPILERS)]
    tables = {}
    for compiler, label in BENCH_COMPILERS:
        for kind, implementation in (("library", "library"), ("baseline", "reference")):
            data = load_results(kind, compiler)
            if data is None:
                sys.exit(f"bench/results/{kind}-{MACHINE}-{compiler}.json is missing")
            for row in data["benchmarks"]:
                if row["implementation"] == "overhead":
                    continue  # the harness's own loop (bench_suite.py --overhead): no workload
                if row["implementation"] != implementation or "cycles" not in row:
                    sys.exit(f"{kind}-{MACHINE}-{compiler}.json: a row without cycles, or of "
                             f"another implementation: {row.get('name')}")
                best = tables.setdefault((compiler, kind, row["predicate"]), (0, ""))
                if row["cycles"] > best[0]:
                    tables[(compiler, kind, row["predicate"])] = (row["cycles"], row["workload"])
    for predicate in PREDICATES:
        cells = []
        for compiler, _ in BENCH_COMPILERS:
            for kind in ("library", "baseline"):
                cycles, workload = tables[(compiler, kind, predicate)]
                cells.append(f"{cycles:,.0f} (`{workload}`)")
        lines.append(f"| `{predicate}` | " + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


def consumer(file):
    """Per configuration: the code, and the stack a call of each predicate can need."""
    configurations = file["configurations"]
    lines = ["| configuration | code, bytes | stack below a call, bytes: "
             + " | ".join(f"`{name}`" for name in PREDICATES) + " |",
             "|---|--:|" + "--:|" * len(PREDICATES)]
    for key in ordered(configurations):
        metrics = configurations[key]["metrics"]
        cells = []
        for name in PREDICATES:
            chains = [metrics[f"frame.chain.shewchuk_{name}{form}"]["recorded"]
                      for form in ("", "_sign") if f"frame.chain.shewchuk_{name}{form}" in metrics]
            cells.append(number(max(chains)) if chains else "not measured")
        lines.append(f"| `{key}` | {number(metrics['code.total']['recorded'])} | "
                     + " | ".join(cells) + " |")
    return "\n".join(lines) + "\n"


BLOCKS = [(budgets.REPORT_FILE, {"budgets-today": today, "budgets-history": history,
                                 "budgets-versions": versions, "budgets-worst": worst}),
          (budgets.BUILDING_FILE, {"budgets-consumer": consumer})]


def with_blocks(document, texts, name):
    for marker, text in texts.items():
        begin, end = f"<!-- {marker}:begin -->", f"<!-- {marker}:end -->"
        start, stop = document.find(begin), document.find(end)
        if start < 0 or stop < 0:
            sys.exit(f"{name} has no {marker} markers")
        document = document[:start + len(begin)] + "\n" + text + document[stop:]
    return document


def write(check):
    file = budgets.load_budgets()
    problems = budgets.consistency_problems(file)
    for problem in problems:
        print("tools/budgets.json: " + problem)
    stale = []
    for name, blocks in BLOCKS:
        path = os.path.join(budgets.ROOT, name)
        with open(path, encoding="utf-8", newline="") as document:
            current = document.read().replace("\r\n", "\n")
        wanted = with_blocks(current, {marker: make(file) for marker, make in blocks.items()}, name)
        if wanted == current:
            continue
        if check:
            stale.append(name)
        else:
            with open(path, "w", encoding="utf-8", newline="\n") as document:
                document.write(wanted)
    if stale:
        print("out of date: " + ", ".join(stale) + ": run tools/budgets.py report")
    return 1 if stale or problems else 0
