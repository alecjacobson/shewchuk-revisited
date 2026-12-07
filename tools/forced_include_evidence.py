#!/usr/bin/env python3
"""What the pragma state of a file included in front of the library's
sources does to the library, asked of two trees of the project with the
compiler at hand (issue #125, kind C; src/pragma_state.h).

    tools/forced_include_evidence.py --base DIR --head DIR --work DIR
                                     [--cmake-arg ARG]... [--level "OPTIONS"]...
                                     [--candidate "NAME=LINE|LINE..."]...
                                     [--markdown FILE]

--base is a tree of the project from before the remedy (main), --head one
with it. The head is configured with the given arguments; the command of its
test library.forced_include (cmake/CheckForcedInclude.cmake) is read from
ctest, and that script is run with its long list of rows (-DEXTENDED=ON),
once on each tree:

  head       must succeed: under every file with a pragma that the remedy
             takes back, both objects of the library are those without the
             file, byte for byte, and the pragmas that it refuses stop the
             compiler with what was found named;
  base       must fail: the negative control of the test, with this
             compiler. Which rows are wrong there is the table.

Each --level runs both once more with that optimization level in place of
the script's own (which is the lowest at which contraction shows).

For a row whose object is not the reference object the fused multiply-adds
in it are counted, where a disassembler is found (objdump, llvm-objdump,
or dumpbin for an object of MSVC's), and its instructions are compared with
those of the reference object: the mnemonics in their order, without the
ones that fill the space between functions. "The same instructions" then
says that the two objects differ in where the code stands or in operands
and not in what is computed; it does not say that operands are the same.

--candidate is for working out a remedy with a compiler that the
development machine does not have. It names a copy of the head in which
src/pragma_state.h gets the given lines as its branch for MSVC (`#elif
defined(_MSC_VER)`, in front of the last #endif; a branch that is there is
replaced), and the script is run on that copy too. In the lines, ' stands
for a double quote. A candidate never decides the exit status.

With MSVC it also prints, for each pragma of a list, which of the macros
that name the floating-point model the compiler then defines (asked with a
file that has the pragma in front of an #ifdef per macro).

Prints what it found as Markdown (also to --markdown). Exit status 0 if the
head passes and the base fails, 1 if not, 2 if a step could not be run.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from consumer_flags_evidence import StepFailed, configure, copy_tree, run  # noqa: E402
from lto_caller_scan import FMA  # noqa: E402

MSVC_MACROS = ("_M_FP_PRECISE", "_M_FP_STRICT", "_M_FP_FAST", "_M_FP_EXCEPT", "_M_FP_CONTRACT")
MSVC_PRAGMAS = ("", "float_control(precise, off)", "float_control(except, on)",
                "fenv_access(on)", "fp_contract(on)", "fp_contract(off)",
                "optimize(\"\", off)")
ROW = re.compile(r"^-- ([A-Za-z0-9-]+): (ok|WRONG|left|not run): ?(.*)$", re.M)


def test_command(build):
    listed = run(["ctest", "--test-dir", build, "-C", "Release", "--show-only=json-v1",
                  "-R", "^library[.]forced_include$"]).stdout
    tests = json.loads(listed)["tests"]
    if len(tests) != 1:
        raise StepFailed("ctest lists %d tests named library.forced_include" % len(tests))
    return tests[0]["command"]


def argument(command, name):
    for entry in command:
        if entry.startswith("-D%s=" % name):
            return entry[len(name) + 3:]
    return ""


def with_arguments(command, **values):
    """The command with -D<NAME>=<value> set: replaced where it is there,
    put in front of the -P otherwise."""
    out = list(command)
    for name, value in values.items():
        entry = "-D%s=%s" % (name, value)
        for index, old in enumerate(out):
            if old.startswith("-D%s=" % name):
                out[index] = entry
                break
        else:
            out.insert(out.index("-P"), entry)
    return out


def disassembler(command):
    """(the program, its arguments) that disassembles an object of this
    compiler, or None."""
    cxx = argument(command, "CXX")
    if argument(command, "KIND") in ("msvc", "clang-cl"):
        found = shutil.which("dumpbin")
        return (found, ["/nologo", "/disasm"]) if found else None
    for name in ("llvm-objdump", "objdump"):
        beside = os.path.join(os.path.dirname(cxx), name)
        found = beside if os.path.exists(beside) else shutil.which(name)
        if found:
            return (found, ["-d"])
    return None


INSTRUCTION = re.compile(
    r"^\s*[0-9a-fA-F]+:\s+(?:[0-9a-fA-F]{2}\s|[0-9a-fA-F]{8}\s)+\s*([a-z][a-z0-9.]*)", re.M)
PADDING = ("nop", "nopw", "nopl", "int3", "data16", "cs", "xchg", "udf")


def disassembly(tool, path):
    if not tool or not os.path.exists(path):
        return None
    return subprocess.run([tool[0]] + tool[1] + [path], stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, text=True, errors="replace").stdout


def fused(tool, path):
    text = disassembly(tool, path)
    return "not counted" if text is None else str(len(FMA.findall(text)))


def mnemonics(tool, path):
    text = disassembly(tool, path)
    if text is None:
        return None
    return [name for name in INSTRUCTION.findall(text) if name not in PADDING]


def against_reference(tool, path, reference):
    """How the instructions of an object compare with the reference's."""
    one, other = mnemonics(tool, path), mnemonics(tool, reference)
    if not one or not other:
        return "instructions not read"
    if one == other:
        return "the same %d instructions as the reference object, padding aside" % len(one)
    return "%d instructions, the reference object %d: not the same" % (len(one), len(other))


def run_rows(command, root, work, level, tool):
    """(exit status, {row: (verdict, text)}, the rows in order, output)."""
    this = with_arguments(command, ROOT=root, WORK_DIR=work, EXTENDED="ON")
    if level:
        this = with_arguments(this, LEVEL=level)
    done = run(this, check=False)
    rows = {}
    order = []
    for name, verdict, text in ROW.findall(done.stdout):
        if name not in rows:
            order.append(name)
        elif rows[name][0] == "WRONG":
            continue
        rows[name] = (verdict, text.strip())
    suffix = ".obj" if argument(command, "KIND") in ("msvc", "clang-cl") else ".o"
    for name in order:
        path = os.path.join(work, "objects", name + suffix)
        if os.path.exists(path):
            rows[name] = (rows[name][0], rows[name][1] + " [another object, %s fused "
                          "multiply-adds; %s]" % (fused(tool, path), against_reference(
                              tool, path, os.path.join(work, "objects", "reference" + suffix))))
    return done.returncode, rows, order, done.stdout


def candidate_tree(head, destination, lines):
    copy_tree(head, destination)
    path = os.path.join(destination, "src", "pragma_state.h")
    with open(path, encoding="utf-8") as handle:
        text = handle.read()
    end = text.rindex("#endif")
    branch = text.find("#elif defined(_MSC_VER)")
    if branch != -1:
        end_of_code = branch
    else:
        end_of_code = end
    text = text[:end_of_code] + "#elif defined(_MSC_VER)\n" + "".join(
        line + "\n" for line in lines) + text[end:]
    with open(path, "w", encoding="utf-8") as handle:
        handle.write(text)


def msvc_macros(command, work, lines):
    cxx = argument(command, "CXX")
    flags = argument(command, "FLAGS").split()
    strict = argument(command, "STRICT").split()
    os.makedirs(work, exist_ok=True)
    lines.append("**Which macros MSVC defines behind a pragma** (`%s`):" % " ".join(
        flags + strict))
    lines.append("")
    lines.append("| pragma in front | " + " | ".join("`%s`" % macro for macro in MSVC_MACROS)
                 + " |")
    lines.append("|---|" + "---|" * len(MSVC_MACROS))
    for pragma in MSVC_PRAGMAS:
        source = os.path.join(work, "macros.cpp")
        with open(source, "w", encoding="utf-8") as handle:
            if pragma:
                handle.write("#pragma %s\n" % pragma)
            for macro in MSVC_MACROS:
                handle.write("#ifdef %s\n#pragma message(\"DEFINED %s\")\n#endif\n"
                             % (macro, macro))
        done = run([cxx, "/nologo", "/c", "/Zs"] + flags + strict + [source], cwd=work,
                   check=False)
        cells = ["defined" if "DEFINED %s" % macro in done.stdout else "" for macro in MSVC_MACROS]
        if done.returncode != 0:
            cells = ["does not compile"] * len(MSVC_MACROS)
        lines.append("| %s | %s |" % ("`#pragma %s`" % pragma if pragma else "(none)",
                                      " | ".join(cells)))
    lines.append("")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--base", required=True)
    parser.add_argument("--head", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--cmake-arg", action="append", default=[])
    parser.add_argument("--level", action="append", default=[])
    parser.add_argument("--candidate", action="append", default=[])
    parser.add_argument("--markdown")
    args = parser.parse_args()
    args.base, args.head, args.work = (os.path.abspath(path)
                                       for path in (args.base, args.head, args.work))
    os.makedirs(args.work, exist_ok=True)
    lines = []
    holds = True
    try:
        tree = os.path.join(args.work, "tree")
        build = os.path.join(args.work, "build")
        copy_tree(args.head, tree)
        configure(tree, build, "Release", args.cmake_arg)
        command = test_command(build)
        base = os.path.join(args.work, "base-tree")
        copy_tree(args.base, base)
        trees = [("head", tree), ("base (the negative control)", base)]
        for index, candidate in enumerate(args.candidate):
            name, _, text = candidate.partition("=")
            destination = os.path.join(args.work, "candidate-%d" % index)
            text = text.replace("'", '"')
            candidate_tree(args.head, destination, text.split("|"))
            trees.append(("candidate %s: `%s`" % (name, text.replace("|", "`, `")), destination))
        tool = disassembler(command)
        if argument(command, "KIND") == "msvc":
            msvc_macros(command, os.path.join(args.work, "macros"), lines)
        for level in [""] + args.level:
            results = []
            for index, (name, root) in enumerate(trees):
                work = os.path.join(args.work, "rows-%d-%d" % (len(lines), index))
                status, rows, order, output = run_rows(command, root, work, level, tool)
                print(output)
                results.append((name, status, rows, order))
                if "SKIPPED:" in output:
                    lines.append("%s: %s" % (name, output.strip().splitlines()[-1]))
            command_line = [line for line in output.splitlines()
                            if line.startswith("-- every compilation:")]
            lines.append("**`library.forced_include`, every row%s**%s" % (
                ", with `%s` for its optimization level" % level if level else "",
                ": `%s`" % command_line[0][len("-- every compilation: "):].replace(
                    args.work, "WORK") if command_line else ""))
            lines.append("")
            lines.append("| row | " + " | ".join(name for name, _, _, _ in results) + " |")
            lines.append("|---|" + "---|" * len(results))
            order = results[0][3]
            for row in order:
                cells = []
                for _, _, rows, _ in results:
                    verdict, text = rows.get(row, ("", "(no line)"))
                    text = text.replace(args.work, "WORK").replace("|", "/")
                    cells.append("**WRONG** " + text if verdict == "WRONG"
                                 else "%s: %s" % (verdict, text))
                lines.append("| `%s` | %s |" % (row, " | ".join(cells)))
            lines.append("| exit status | " + " | ".join(
                str(status) for _, status, _, _ in results) + " |")
            lines.append("")
            head_status, head_rows = results[0][1], results[0][2]
            base_status, base_rows = results[1][1], results[1][2]
            if head_status != 0 or any(verdict == "WRONG" for verdict, _ in head_rows.values()):
                holds = False
            required = any(verdict == "ok" for verdict, _ in head_rows.values())
            if required and (base_status == 0 or not any(
                    verdict == "WRONG" for verdict, _ in base_rows.values())):
                holds = False
            if not head_rows:
                lines.append("The script reported itself as skipped: nothing is shown here.")
                lines.append("")
            elif not required:
                lines.append("No row is required with this compiler: every one is printed as "
                             "it came out, and the base need not fail.")
                lines.append("")
    except StepFailed as failure:
        print("\n".join(lines))
        print("A STEP FAILED:\n%s" % failure)
        return 2
    lines.append("The head passes, and the base fails where a row is required."
                 if holds else "**NOT AS IT MUST BE.**")
    text = "\n".join(lines) + "\n"
    print(text)
    if args.markdown:
        with open(args.markdown, "w", encoding="utf-8") as handle:
            handle.write(text)
    return 0 if holds else 1


if __name__ == "__main__":
    sys.exit(main())
