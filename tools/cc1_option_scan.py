#!/usr/bin/env python3
"""What an option for clang's compiler proper does to the library when it
stands among a consumer's flags (issue #125, kind B).

    tools/cc1_option_scan.py --cxx CLANG++ --work DIR [--flags "..."] [--level -O3]
                             [--jobs 2] [--markdown FILE] [--only TEXT]

`-Xclang <option>` hands an option on to the compiler proper as it is, and
the driver puts it behind every option of its own: the project's
-fno-fast-math and -ffp-contract=off, which are options of the driver, take
none of them back, wherever they stand. The project's own
-Xclang -ffp-contract=off (cmake/StrictFloatingPoint.cmake) takes back
contraction and nothing else. So for every other option of the compiler
proper the question is what it does to the library, and this scan asks it
with the compiler at hand.

For each option of the list below, src/predicates.cpp is compiled with the
project's command line and the option IN FRONT of the project's options,
where a consumer's flags stand. One of:

  the project's object    byte for byte the object without the option;
  another object          with the number of fused multiply-adds in it, and
                          two comparisons, each "the same" or "differs":
                          with the option BEHIND the project's options, and
                          with the driver's option of the same meaning
                          behind the project's options, where there is one
                          (docs/building.md, "Options behind the project's
                          own", says what the library returns under those);
  stopped                 the compiler's first error line: a guard of the
                          source, an option the compiler does not take, or
                          the compiler itself failing.

A measurement: no row fails it. Exit status 1 only if the three contraction
modes are not all taken back (--require-contraction-taken-back), or if the
project's command line does not compile.

The list is what `clang -cc1 --help` shows of floating-point semantics, of
what the code generator may assume about them, and of optimization as a
whole, and the options of the code generator (-mllvm) that name the same
things; it is not shown to be complete. An option that needs a second
argument is written with a space.

Needs a disassembler for the count (objdump or llvm-objdump). Every process
is one compilation; --jobs of them at a time.
"""
import argparse
import concurrent.futures
import hashlib
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from lto_caller_scan import CLANG_STRICT, FMA  # noqa: E402

# (the option of the compiler proper, the driver's option of the same meaning or None)
OPTIONS = [
    ("-ffp-contract=fast", None),
    ("-ffp-contract=on", None),
    ("-ffp-contract=fast-honor-pragmas", None),
    ("-ffp-contract=off", None),
    ("-ffast-math", "-ffast-math"),
    ("-ffinite-math-only", "-ffinite-math-only"),
    ("-menable-no-infs", "-fno-honor-infinities"),
    ("-menable-no-nans", "-fno-honor-nans"),
    ("-fno-signed-zeros", "-fno-signed-zeros"),
    ("-mreassociate", None),
    ("-freciprocal-math", "-freciprocal-math"),
    ("-fapprox-func", "-fapprox-func"),
    ("-funsafe-math-optimizations", "-funsafe-math-optimizations"),
    ("-fmath-errno", "-fmath-errno"),
    ("-ffp-exception-behavior=ignore", "-ffp-exception-behavior=ignore"),
    ("-ffp-exception-behavior=maytrap", "-ffp-exception-behavior=maytrap"),
    ("-ffp-exception-behavior=strict", "-ffp-exception-behavior=strict"),
    ("-frounding-math", "-frounding-math"),
    ("-ffp-eval-method=source", "-ffp-eval-method=source"),
    ("-ffp-eval-method=double", "-ffp-eval-method=double"),
    ("-ffp-eval-method=extended", "-ffp-eval-method=extended"),
    ("-fdenormal-fp-math=preserve-sign,preserve-sign", "-fdenormal-fp-math=preserve-sign"),
    ("-fdenormal-fp-math=positive-zero,positive-zero", "-fdenormal-fp-math=positive-zero"),
    ("-fdenormal-fp-math=ieee,ieee", "-fdenormal-fp-math=ieee"),
    ("-fno-strict-float-cast-overflow", "-fno-strict-float-cast-overflow"),
    ("-fprotect-parens", "-fprotect-parens"),
    ("-fexperimental-strict-floating-point", None),
    ("-fcx-limited-range", "-fcx-limited-range"),
    ("-fcx-fortran-rules", "-fcx-fortran-rules"),
    ("-fcomplex-arithmetic=basic", "-fcomplex-arithmetic=basic"),
    ("-mlimit-float-precision 32", None),
    ("-msoft-float", "-msoft-float"),
    ("-mfloat-abi soft", "-mfloat-abi=soft"),
    ("-no-implicit-float", "-mno-implicit-float"),
    ("-mfpmath 387", "-mfpmath=387"),
    ("-mfpmath sse", "-mfpmath=sse"),
    ("-mrecip=all", "-mrecip=all"),
    ("-ffreestanding", "-ffreestanding"),
    ("-fno-builtin", "-fno-builtin"),
    ("-fno-math-builtin", None),
    ("-fno-builtin-fma", "-fno-builtin-fma"),
    ("-ftrapping-math", "-ftrapping-math"),
    ("-fsignaling-nans", "-fsignaling-nans"),
    ("-fsingle-precision-constant", "-fsingle-precision-constant"),
    ("-cl-mad-enable", None),
    ("-cl-fast-relaxed-math", None),
    ("-cl-unsafe-math-optimizations", None),
    ("-cl-finite-math-only", None),
    ("-cl-no-signed-zeros", None),
    ("-O0", "-O0"),
    ("-O1", "-O1"),
    ("-O2", "-O2"),
    ("-Os", "-Os"),
    ("-Ofast", "-Ofast"),
    ("-vectorize-loops", "-fvectorize"),
    ("-vectorize-slp", "-fslp-vectorize"),
    ("-disable-llvm-passes", None),
    ("-disable-O0-optnone", None),
    ("-target-feature +fma", "-mfma"),
    ("-target-feature +avx2", "-mavx2"),
    ("-target-feature +sve", "-march=armv8-a+sve"),
    ("-mllvm -fp-contract=fast", None),
    ("-mllvm -fp-contract=on", None),
    ("-mllvm -enable-unsafe-fp-math", None),
    ("-mllvm -enable-no-infs-fp-math", None),
    ("-mllvm -enable-no-nans-fp-math", None),
    ("-mllvm -enable-no-signed-zeros-fp-math", None),
    ("-mllvm -enable-no-trapping-fp-math", None),
    ("-mllvm -enable-approx-func-fp-math", None),
    ("-mllvm -denormal-fp-math=preserve-sign", None),
    ("-mllvm -enable-fp-mad", None),
    ("-mllvm -fast-isel", None),
    ("-mllvm -global-isel", None),
    ("-mllvm -aarch64-enable-mgather-combine", None),
    ("-mllvm -force-vector-width=2", None),
    ("-mllvm -enable-machine-outliner", None),
    ("-mllvm -x86-experimental-unordered-isel", None),
    ("-mllvm -instcombine-max-iterations=1", None),
    ("-mllvm -disable-fp-call-libfunc-opt", None),
    ("-mllvm -matrix-allow-contract", None),
    ("-mllvm -enable-nonnull-arg-prop=0", None),
    ("-mllvm -recip=all", None),
    ("-mllvm -reassociate-geps-verify-no-dead-code", None),
    ("-mllvm -slp-threshold=-1000", None),
    ("-mllvm -vectorize-loops=0", None),
    ("-mllvm -enable-loop-distribute", None),
]
CONTRACTION = ("-ffp-contract=fast", "-ffp-contract=on", "-ffp-contract=fast-honor-pragmas")


def xclang(option):
    """An option of the compiler proper as the driver takes it: each of its
    words behind an -Xclang; an -mllvm option as it is (the driver has it)."""
    words = option.split()
    if words[0] == "-mllvm":
        return words
    arguments = []
    for word in words:
        arguments += ["-Xclang", word]
    return arguments


class Scan:
    def __init__(self, args):
        self.cxx = args.cxx
        self.work = os.path.abspath(args.work)
        self.flags = args.flags.split()
        self.level = args.level.split() + ["-DNDEBUG", "-std=c++20"]
        self.source = os.path.join(args.root, "src", "predicates.cpp")
        self.include = "-I" + os.path.join(args.root, "include")
        self.disassembler = None
        for name in ("llvm-objdump", "objdump"):
            beside = os.path.join(os.path.dirname(self.cxx), name)
            self.disassembler = beside if os.path.exists(beside) else shutil.which(name)
            if self.disassembler:
                break
        os.makedirs(self.work, exist_ok=True)

    def compile(self, name, in_front, behind):
        """(SHA-256 or None, first error line, the object's path)."""
        output = os.path.join(self.work, name + ".o")
        if os.path.exists(output):
            os.remove(output)
        command = ([self.cxx, self.include] + self.flags + in_front + self.level
                   + ["-Wall", "-Wextra"] + CLANG_STRICT + behind
                   + ["-c", self.source, "-o", output])
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, errors="replace")
        if done.returncode != 0 or not os.path.exists(output):
            errors = [line for line in done.stdout.splitlines() if "rror" in line]
            line = errors[0] if errors else (done.stdout.splitlines() or ["no message"])[0]
            line = line.replace(self.source, "src/predicates.cpp")
            if "PLEASE submit a bug report" in done.stdout or done.returncode < 0:
                line = "the compiler failed (%d): %s" % (done.returncode, line)
            return None, line.strip()[:200], output
        with open(output, "rb") as handle:
            return hashlib.sha256(handle.read()).hexdigest(), "", output

    def fused(self, output):
        if not self.disassembler:
            return "not counted"
        done = subprocess.run([self.disassembler, "-d", output], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True, errors="replace")
        return str(len(FMA.findall(done.stdout)))

    def row(self, index, option, driver, control):
        digest, message, output = self.compile("row%d-front" % index, xclang(option), [])
        if digest is None:
            return [option, "stopped: " + message, "", "", ""]
        if digest == control:
            os.remove(output)
            return [option, "the project's object", "", "", ""]
        count = self.fused(output)
        os.remove(output)
        behind, _, output = self.compile("row%d-behind" % index, [], xclang(option))
        same_behind = "the same" if behind == digest else (
            "differs" if behind else "does not compile there")
        if os.path.exists(output):
            os.remove(output)
        same_driver = "no such option"
        if driver:
            of_driver, _, output = self.compile("row%d-driver" % index, [], driver.split())
            same_driver = "`%s`: %s" % (driver, "the same" if of_driver == digest else (
                "differs" if of_driver else "does not compile there"))
            if os.path.exists(output):
                os.remove(output)
        return [option, "**another object**", count, same_behind, same_driver]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--cxx", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--root", default=ROOT)
    parser.add_argument("--flags", default="")
    parser.add_argument("--level", default="-O3")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--markdown")
    parser.add_argument("--only", help="only the options that contain this text")
    parser.add_argument("--require-contraction-taken-back", action="store_true")
    args = parser.parse_args()
    scan = Scan(args)
    control, message, output = scan.compile("control", [], [])
    if control is None:
        print("the project's command line does not compile: %s" % message)
        return 1
    control_fused = scan.fused(output)
    options = [entry for entry in OPTIONS if not args.only or args.only in entry[0]]
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(lambda numbered: scan.row(numbered[0], numbered[1][0],
                                                       numbered[1][1], control),
                             enumerate(options)))
    version = subprocess.run([args.cxx, "--version"], stdout=subprocess.PIPE,
                             text=True).stdout.splitlines()[0]
    lines = ["%s, flags `%s`, the project's options `%s`. The project's object: %s, with %s "
             "fused multiply-adds." % (version, " ".join(scan.flags + scan.level),
                                       " ".join(CLANG_STRICT), control[:16], control_fused),
             "",
             "| option of the compiler proper, in front of the project's options | the library's "
             "object | fused multiply-adds | the same option behind the project's | the driver's "
             "option of that meaning behind the project's |",
             "|---|---|--:|---|---|"]
    counts = {}
    for row in rows:
        kind = row[1].split(":")[0]
        counts[kind] = counts.get(kind, 0) + 1
        lines.append("| `%s` | %s | %s | %s | %s |" % (
            ("-Xclang " if not row[0].startswith("-mllvm") else "") + row[0],
            row[1].replace("|", "/"), row[2], row[3], row[4]))
    lines += ["", ", ".join("%d %s" % (count, kind) for kind, count in sorted(counts.items()))]
    not_taken_back = [row[0] for row in rows
                      if row[0] in CONTRACTION and row[1] != "the project's object"]
    lines.append("")
    lines.append("The three contraction modes in front of the project's options: "
                 + ("**NOT TAKEN BACK: %s**" % ", ".join(not_taken_back) if not_taken_back
                    else "each the project's object." if not args.only else "(not all asked)"))
    text = "\n".join(lines) + "\n"
    print(text)
    if args.markdown:
        with open(args.markdown, "w", encoding="utf-8") as handle:
            handle.write(text)
    return 1 if args.require_contraction_taken_back and not_taken_back else 0


if __name__ == "__main__":
    sys.exit(main())
