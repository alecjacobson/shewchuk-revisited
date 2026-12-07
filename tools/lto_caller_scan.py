#!/usr/bin/env python3
"""What a link-time optimizer makes of a caller of the value-returning predicates.

    tools/lto_caller_scan.py --cxx CXX [--work DIR] [--cases N] [--jobs N]
                             [--source ROOT] [--lto NAMES] [--flags SETS] [--shapes NAMES]
                             [--target-flags "FLAGS"] [--library-sees-caller-flags]
                             [--library-in-archive]
                             [--without-remedy] [--only-without-remedy]
                             [--markdown FILE] [--tsv FILE] [--require-library-values]

The library is compiled with the options the project's build gives it for a
consumer that asks for link-time optimization (the project's options last on
the command line; what that covers is under WHAT "AS THE PROJECT BUILDS IT"
MEANS HERE), and linked with a caller (tests/lto_callers/caller.cpp) that is
compiled with a caller's flags. A link-time optimizer may put a copy of a predicate into a
function of the caller. Whether the copy is compiled with the library's
floating-point options or with the caller's is the compiler's choice, and
GCC chooses the caller's: the copy of a first filter then has fused
multiply-adds, which no proof of the project covers (docs/exactness.md,
"Callers' flags and link-time optimization"; issue #126). This script
measures it: one row per kind of link-time optimization, set of caller's
flags and shape of caller, and per predicate
  - whether the caller's function still calls the predicate (read in the
    disassembly of the linked program, where there is a disassembler);
  - the fused multiply-adds in the caller's function (the same);
  - how many of the returned doubles are not the ones the same source
    returns when it is built without link-time optimization, bit for bit;
    how many have another sign; and how many calls with a NaN or infinite
    coordinate did not return a NaN (tests/lto_callers/judge.cpp).

--library-in-archive links the library as the one member of a static
library, which is how a consumer of the project's CMake files gets it,
made with the archiver that belongs to the compiler (gcc-ar, llvm-ar; for
MSVC the scan has none, and the rows are "not built"). Without it the
library's object stands on the link line itself, as it does where a build
links the objects of an OBJECT library. The two can differ: a link-time
optimizer that reads the members of an archive only through a linker
plugin (GCC) does not see the library's code in an archive where it has no
plugin, and then every row is a call whatever the options were.

THE REMEDY, and the rows without it. With GCC the project's build never
compiles the library for link-time optimization: src/CMakeLists.txt puts
-fno-lto behind the options of the build (the INTERFACE library
shewchuk_kept_out_of_callers; which options a consumer can still put behind
it is said there). The scan reads that option from the
CMakeLists.txt of the tree it scans and gives it to the library as that
build does. --without-remedy adds each row once more for the library
compiled without it: what the compiler at hand does when nothing keeps the
predicates out of their callers, which is what says whether it needs the
option. --only-without-remedy makes those rows alone. For a compiler that
gets no such option from the project (clang, MSVC), and for a tree that has
none (main before issue #126), every row is a row without a remedy, and the
two options add nothing.

WHAT "AS THE PROJECT BUILDS IT" MEANS HERE. The scan runs no CMake. It
compiles the library itself: with the options of a Release build, the
project's floating-point options (the constants below, which are those of
cmake/StrictFloatingPoint.cmake) and, behind them, the option that
src/CMakeLists.txt gives the INTERFACE library, read as text. That the
target a consumer links, shewchuk_predicates, gets that option from the
project's CMake files, behind the consumer's request for link-time
optimization, is not seen by the scan: the test library.consumer_lto asks
it (tests/lto_consumer/Check.cmake), in every build tree made with GCC.

The mutants that tools/mutants.json should get for it, siblings of
`sign.inlinable` (their texts occur exactly once in src/CMakeLists.txt).
The option taken away:
    find     shewchuk_target_option_group(shewchuk_kept_out_of_callers INTERFACE -fno-lto)
    replace  shewchuk_target_option_group(shewchuk_kept_out_of_callers INTERFACE)
and the library no longer given it (which this scan and its unit test do not
see, and library.consumer_lto does):
    find     target_link_libraries(shewchuk_predicates PRIVATE shewchuk_kept_out_of_callers)
    replace  (nothing)

A measurement: the rows fail nothing, unless --require-library-values is
given. Then the exit status is 1 if a row of the library as the project
builds it returned another double, another sign or something else than a NaN
for a coordinate that is not finite, in any shape of caller of the scan; and
also if such a row was not built, or if the scan has no such row: a
requirement holds only where it was asked. (Without that option a compiler
that does not take an option of a row makes that row "not built", which
fails nothing.) Exit status 2: a program of the scan failed.

Needs nothing but a C++ compiler and, for the two columns that are read in
the object code, a disassembler: objdump or llvm-objdump (otool on macOS),
dumpbin with MSVC. Every process is small: the compiler's, and the judge,
which keeps no input.
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PREDICATES = ("orient2d", "orient3d", "incircle", "insphere")
FAMILIES = ("uniform", "near", "threshold", "lattice", "scaled")

# The option of the project's build that keeps the predicates out of their
# callers, as src/CMakeLists.txt has it, and the compilers it is given to
# there (CMAKE_CXX_COMPILER_ID STREQUAL "GNU"). The line is a call of
# shewchuk_target_option_group() (cmake/StrictFloatingPoint.cmake), which
# gives a target its options as one group that CMake does not take apart
# (issue #125); in a tree from before that it is target_compile_options().
REMEDY_LINE = re.compile(
    r"(?:shewchuk_target_option_group|target_compile_options)"
    r"\(shewchuk_kept_out_of_callers INTERFACE([^)]*)\)")
REMEDY_COMPILERS = ("gcc",)

# The project's floating-point options (shewchuk_strict_fp_option_list() of
# cmake/StrictFloatingPoint.cmake, whose lines the unit test compares these
# with), and the options of a Release build. They are those of the tree
# this file is in: a clang gets the first two also where the scan is given
# a tree from before issue #125, which did not have them.
GNU_STRICT = ["-fno-fast-math", "-ffp-contract=off"]
CLANG_STRICT = ["-Xclang", "-ffp-contract=off"] + GNU_STRICT
GNU_RELEASE = ["-O3", "-DNDEBUG", "-std=c++20"]
MSVC_STRICT = ["/fp:precise"]
MSVC_RELEASE = ["/O2", "/Ob2", "/DNDEBUG", "/std:c++20", "/EHsc", "/nologo"]
CLANG_CL_STRICT = ["-Xclang", "-ffp-contract=off",
                   "/clang:-fno-fast-math", "/clang:-ffp-contract=off"]

# The fused multiply-adds of arm64 and of x86-64, as cmake/CheckNoFma.cmake
# has them: for x86-64 also the forms that add in one lane and subtract in
# the next (vfmaddsub213pd, vfmsubadd231pd) and those of FMA4, which have no
# digits (vfmaddsd).
FMA = re.compile(r"\b(fmadd|fmsub|fnmadd|fnmsub|fmla|fmls|vfn?m(add|sub)(add|sub)?\d*[ps][sd])\b")


class Kind:
    """What the scan knows about a compiler: gcc, clang, msvc or clang-cl."""

    def __init__(self, cxx):
        self.cxx = cxx
        base = os.path.basename(cxx).lower()
        if base in ("cl", "cl.exe"):
            self.name = "msvc"
            self.version = first_line(run([cxx], check=False).stderr)
        elif base.startswith("clang-cl"):
            self.name = "clang-cl"
            self.version = first_line(run([cxx, "--version"]).stdout)
        else:
            self.version = first_line(run([cxx, "--version"]).stdout)
            self.name = "clang" if "clang" in self.version.lower() else "gcc"
        self.msvc_style = self.name in ("msvc", "clang-cl")
        machine = ""
        if not self.msvc_style:
            machine = run([cxx, "-dumpmachine"]).stdout.strip()
        self.x86 = bool(re.match(r"(x86_64|amd64|i[3-6]86)", machine)) or self.msvc_style
        self.macos = "apple" in machine or "darwin" in machine
        self.linker = []

    def archiver(self):
        """The archiver that makes a static library a link-time optimizer of
        this compiler can read, or None."""
        directory, base = os.path.split(self.cxx)
        candidates = []
        if self.name == "gcc":
            named = re.match(r"^(.*?)g\+\+(-[\d.]+)?$", base)
            if named:
                candidates.append(named.group(1) + "gcc-ar" + (named.group(2) or ""))
            candidates.append("gcc-ar")
        elif self.name == "clang":
            if self.macos and directory in ("/usr/bin", ""):
                candidates.append("ar")
            major = re.search(r"version (\d+)", self.version)
            if major:
                candidates.append("llvm-ar-" + major.group(1))
            candidates.append("llvm-ar")
        else:
            return None
        # One that stands beside the compiler first, whatever its name: an
        # archiver of another installation that is found on the path may be
        # of another version.
        for name in candidates:
            beside = os.path.join(directory, name)
            if directory and os.path.exists(beside):
                return beside
        for name in candidates:
            found = shutil.which(name)
            if found:
                return found
        return None

    def choose_linker(self, work):
        """clang where the system's linker does not read bitcode: lld."""
        if self.name != "clang" or self.macos:
            return
        source = os.path.join(work, "linker_probe.cpp")
        with open(source, "w", encoding="utf-8") as out:
            out.write("int main() { return 0; }\n")
        program = os.path.join(work, "linker_probe")
        if run([self.cxx, "-flto=thin", source, "-o", program], check=False).returncode != 0:
            self.linker = ["-fuse-ld=lld"]

    def lto_modes(self):
        """name -> (options of a compilation, options of the link)."""
        if self.name == "gcc":
            return {
                "-flto": (["-flto"], ["-flto"]),
                "-flto -flto-partition=none": (["-flto"], ["-flto", "-flto-partition=none"]),
                "-flto -flto-partition=one": (["-flto"], ["-flto", "-flto-partition=one"]),
                "-flto -flto-partition=max": (["-flto"], ["-flto", "-flto-partition=max"]),
                "-flto -fwhole-program": (["-flto"], ["-flto", "-fwhole-program"]),
            }
        if self.name == "clang":
            return {
                "-flto=thin": (["-flto=thin"], ["-flto=thin"] + self.linker),
                "-flto=full": (["-flto=full"], ["-flto=full"] + self.linker),
            }
        if self.name == "msvc":
            return {"/GL": (["/GL"], ["/LTCG"])}
        # clang-cl: lld-link reads the bitcode; the link needs no option.
        return {"-flto=thin": (["-flto=thin"], []), "-flto=full": (["-flto=full"], [])}

    def flag_sets(self):
        """The caller's flags, and with which kinds of link-time optimization."""
        if self.name == "gcc":
            everywhere = ["-O3"]
            first = ["-O3 -ffast-math", "-O2", "-Os", "-O3 -ffp-contract=off"]
        elif self.name == "clang":
            everywhere = ["-O3 -ffast-math -ffp-contract=fast", "-O3 -ffp-contract=fast", "-O3"]
            first = []
        elif self.name == "msvc":
            # /fp:fast: another model than the library's. /fp:contract: the
            # library's model, and contraction, which the library's has not.
            # /arch:AVX2: so that there is a fused multiply-add.
            everywhere = ["/O2 /fp:fast", "/O2 /fp:fast /arch:AVX2",
                          "/O2 /fp:precise /fp:contract /arch:AVX2", "/O2 /fp:precise /arch:AVX2"]
            first = []
        else:
            everywhere = ["/O2 /fp:fast /arch:AVX2", "/O2 /clang:-ffast-math /arch:AVX2"]
            first = []
        modes = list(self.lto_modes())
        return [(mode, flags) for mode in modes for flags in everywhere] + \
               [(modes[0], flags) for flags in first]

    def shapes(self):
        shapes = ["plain", "plain, own double", "flatten", "flatten, own double"]
        if self.name != "gcc":
            shapes.append("forced")
        return shapes

    def target_flags(self):
        """So that the compiler has a fused multiply-add to contract to."""
        if self.msvc_style or not self.x86:
            return []
        return ["-mfma"]


def first_line(text):
    return text.strip().splitlines()[0].strip() if text.strip() else ""


def run(command, check=True, cwd=None):
    done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                          cwd=cwd, errors="replace")
    if check and done.returncode != 0:
        raise RuntimeError("command failed (%d): %s\n%s%s" % (
            done.returncode, " ".join(command), done.stdout[-4000:], done.stderr[-4000:]))
    return done


SHAPE_DEFINES = {
    "plain": [],
    "plain, own double": ["SHAPE_FP"],
    "flatten": ["SHAPE_FLATTEN"],
    "flatten, own double": ["SHAPE_FLATTEN", "SHAPE_FP"],
    "forced": ["SHAPE_FORCED"],
}


class Scan:
    def __init__(self, args, kind):
        self.args = args
        self.kind = kind
        self.work = os.path.abspath(args.work)
        self.source_root = os.path.abspath(args.source)
        self.callers = os.path.join(ROOT, "tests", "lto_callers")
        self.target = args.target_flags.split() if args.target_flags is not None \
            else kind.target_flags()
        self.object_suffix = ".obj" if kind.msvc_style else ".o"
        self.program_suffix = ".exe" if kind.msvc_style else ""
        self.lock = threading.Lock()
        self.libraries = {}
        self.library_results = {}

    # --- command lines -----------------------------------------------------
    def define(self, name, value=None):
        text = name if value is None else "%s=%s" % (name, value)
        return ("/D" if self.kind.msvc_style else "-D") + text

    def include(self, directory):
        return ("/I" if self.kind.msvc_style else "-I") + directory

    def compile(self, source, output, options, cwd=None):
        if self.kind.msvc_style:
            command = [self.kind.cxx, "/c", source, "/Fo" + output] + options
        else:
            command = [self.kind.cxx, "-c", source, "-o", output] + options
        return run(command, check=False, cwd=cwd)

    def strict(self):
        if self.kind.name == "msvc":
            return MSVC_STRICT
        if self.kind.name == "clang-cl":
            return CLANG_CL_STRICT
        if self.kind.name == "clang":
            return CLANG_STRICT
        return GNU_STRICT

    def release(self):
        if self.kind.name == "clang-cl":
            # The standard library of a Visual Studio newer than the clang at
            # hand refuses to be compiled by it unless told this.
            return MSVC_RELEASE + ["/D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH"]
        return MSVC_RELEASE if self.kind.msvc_style else GNU_RELEASE

    def library_options(self, in_front):
        includes = [self.include(os.path.join(self.source_root, "include")),
                    self.include(os.path.join(self.source_root, "src"))]
        return in_front + self.release() + self.target + self.strict() + includes

    # --- the pieces --------------------------------------------------------
    def remedy(self):
        """The options the project's build gives the library, behind every
        other, to keep it out of its callers: [] if the tree has none, or
        none for this compiler."""
        if self.kind.name not in REMEDY_COMPILERS:
            return []
        path = os.path.join(self.source_root, "src", "CMakeLists.txt")
        with open(path, encoding="utf-8") as source:
            found = REMEDY_LINE.search(source.read())
        return found.group(1).split() if found else []

    def build_common(self):
        """The reference (the source as it is, not link-time optimized, under
        other names) and the judge."""
        os.makedirs(self.work, exist_ok=True)
        self.kind.choose_linker(self.work)
        self.reference = os.path.join(self.work, "reference" + self.object_suffix)
        renames = []
        for predicate in PREDICATES:
            renames.append(self.define("shewchuk_" + predicate, "ref_" + predicate))
            renames.append(self.define("shewchuk_%s_sign" % predicate, "ref_%s_sign" % predicate))
        done = self.compile(os.path.join(self.source_root, "src", "predicates.cpp"),
                            self.reference, self.library_options([]) + renames)
        if done.returncode != 0:
            raise RuntimeError("the reference does not compile:\n" + done.stdout + done.stderr)
        self.judge = os.path.join(self.work, "judge" + self.object_suffix)
        options = (["/O2", "/std:c++20", "/EHsc", "/nologo",
                    "/D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH"] if self.kind.msvc_style
                   else ["-O2", "-std=c++20"])
        done = self.compile(os.path.join(self.callers, "judge.cpp"), self.judge, options)
        if done.returncode != 0:
            raise RuntimeError("the judge does not compile:\n" + done.stdout + done.stderr)

    def library_object(self, without_remedy, in_front, compile_lto):
        """The library compiled for link-time optimization: once per source,
        set of flags in front and kind of link-time optimization. Returns
        (path, None) or (None, the compiler's message)."""
        key = (without_remedy, tuple(in_front), tuple(compile_lto))
        with self.lock:
            if key not in self.libraries:
                self.libraries[key] = threading.Lock()
                self.library_results[key] = None
            waiting = self.libraries[key]
        with waiting:
            if self.library_results[key] is None:
                path = os.path.join(self.work, "library%02d%s" % (
                    list(self.libraries).index(key), self.object_suffix))
                options = self.library_options(in_front) + compile_lto
                if not without_remedy:
                    options += self.remedy()
                done = self.compile(os.path.join(self.source_root, "src", "predicates.cpp"),
                                    path, options)
                self.library_results[key] = (path, None) if done.returncode == 0 else \
                    (None, last_line(done))
            return self.library_results[key]

    def row(self, index, mode, flags, shape, without_remedy):
        """Builds and runs one row. Returns a dict."""
        compile_lto, link_lto = self.kind.lto_modes()[mode]
        result = {"lto": mode, "flags": flags, "shape": shape,
                  "library": "without %s" % " ".join(self.remedy()) if without_remedy
                  else ("as the project builds it" if self.remedy() else
                        "as the project builds it (no remedy)"),
                  "status": "ok", "predicates": {}}
        directory = os.path.join(self.work, "row%03d" % index)
        os.makedirs(directory, exist_ok=True)
        caller_flags = flags.split()
        in_front = caller_flags if self.args.library_sees_caller_flags else []
        library, message = self.library_object(without_remedy, in_front, compile_lto)
        if library is None:
            result["status"] = "not built: the library: " + message
            return result
        caller = os.path.join(directory, "caller" + self.object_suffix)
        defines = [self.define(name) for name in SHAPE_DEFINES[shape]]
        standard = (["/std:c++20", "/EHsc", "/nologo", "/D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH"]
                    if self.kind.msvc_style else ["-std=c++20"])
        done = self.compile(os.path.join(self.callers, "caller.cpp"), caller,
                            caller_flags + standard + self.target + defines + compile_lto +
                            [self.include(os.path.join(self.source_root, "include"))])
        if done.returncode != 0:
            result["status"] = "not built: the caller: " + last_line(done)
            return result
        program = os.path.join(directory, "program" + self.program_suffix)
        if self.args.library_in_archive:
            archiver = self.kind.archiver()
            if archiver is None:
                result["status"] = "not built: the scan has no archiver for this compiler"
                return result
            archive = os.path.join(directory, "libshewchuk_scan.lib" if self.kind.msvc_style
                                   else "libshewchuk_scan.a")
            done = run([archiver, "rcs", archive, library], check=False)
            if done.returncode != 0:
                result["status"] = "not built: the archive: " + last_line(done)
                return result
            library = archive
        objects = [self.judge, caller, library, self.reference]
        if self.kind.name == "msvc":
            # /DEBUG: the names of the functions, for the disassembler.
            command = [self.kind.cxx, "/nologo"] + caller_flags + objects + \
                ["/Fe" + program, "/link", "/DEBUG", "/OPT:REF", "/INCREMENTAL:NO"] + link_lto
        elif self.kind.name == "clang-cl":
            command = [self.kind.cxx, "/nologo", "-fuse-ld=lld"] + caller_flags + objects + \
                ["/Fe" + program, "/link", "/DEBUG", "/OPT:REF", "/INCREMENTAL:NO"] + link_lto
        else:
            command = [self.kind.cxx] + caller_flags + self.target + link_lto + objects + \
                ["-o", program]
        done = run(command, check=False, cwd=directory)
        if done.returncode != 0:
            result["status"] = "not built: the link: " + last_line(done)
            return result
        code = self.disassembly(program)
        done = run([program, str(self.args.cases)], check=False)
        if done.returncode != 0:
            result["status"] = "the program failed (%d)" % done.returncode
            return result
        for line in done.stdout.splitlines():
            fields = line.split("\t")
            numbers = [int(float(field)) for field in fields[1:]]
            entry = dict(zip(("cases", "other_values", "other_signs", "values_not_finite",
                              "not_finite_calls", "lost_nan", "counted"), numbers[:7]))
            entry["by_family"] = dict(zip(FAMILIES, numbers[7:]))
            entry.update(code.get(fields[0], {"instructions": None, "fma": None, "calls": None}))
            result["predicates"][fields[0]] = entry
        if not self.args.keep:
            shutil.rmtree(directory, ignore_errors=True)
        return result

    # --- the object code ---------------------------------------------------
    def disassembly(self, program):
        """Per predicate: instructions, fused multiply-adds and calls of the
        predicate in the caller's function scan_<predicate>. {} if nothing
        here can read the program."""
        text = None
        if self.kind.msvc_style:
            tool = shutil.which("dumpbin") or shutil.which("llvm-objdump")
            if tool and "dumpbin" in os.path.basename(tool).lower():
                done = run([tool, "/nologo", "/disasm:nobytes", program], check=False)
                text = done.stdout if done.returncode == 0 else None
            elif tool:
                done = run([tool, "-d", "--no-show-raw-insn", program], check=False)
                text = done.stdout if done.returncode == 0 else None
        else:
            candidates = []
            if self.kind.name == "clang":
                beside = os.path.join(os.path.dirname(self.kind.cxx), "llvm-objdump")
                candidates.append(beside)
            candidates += ["objdump", "llvm-objdump"]
            for tool in candidates:
                path = tool if os.path.isabs(tool) and os.path.exists(tool) else shutil.which(tool)
                if not path:
                    continue
                done = run([path, "-d", "--no-show-raw-insn", program], check=False)
                if done.returncode == 0 and done.stdout.strip():
                    text = done.stdout
                    break
        if text is None:
            return {}
        return read_functions(text)


def last_line(done):
    lines = [line for line in (done.stdout + "\n" + done.stderr).splitlines() if line.strip()]
    errors = [line for line in lines if "error" in line.lower()]
    return (errors or lines or ["no message"])[0].strip()[:200]


LABEL = re.compile(r"^(?:[0-9a-fA-F]+\s+)?<?_?([A-Za-z_][\w.$@?]*)>?:\s*$")


def read_functions(text):
    """The functions scan_<predicate> in a disassembly of objdump, otool or
    dumpbin: a label line, then one instruction per line up to the next
    label."""
    found = {}
    current = None
    for line in text.splitlines():
        label = LABEL.match(line.strip())
        if label:
            name = label.group(1)
            current = name[5:] if name.startswith("scan_") and name[5:] in PREDICATES else None
            if current:
                found[current] = {"instructions": 0, "fma": 0, "calls": 0}
            continue
        if current is None or not line.strip():
            continue
        # An instruction line: an address, then a mnemonic.
        parts = line.strip().split(None, 2)
        if len(parts) < 2 or not re.match(r"^[0-9a-fA-F]+:?$", parts[0]):
            continue
        entry = found[current]
        entry["instructions"] += 1
        rest = " ".join(parts[1:])
        if FMA.search(rest):
            entry["fma"] += 1
        mnemonic = parts[1].lower()
        if mnemonic in ("bl", "b", "call", "callq", "jmp", "jmpq") and \
                re.search(r"shewchuk_%s(?![a-z_])" % current, rest):
            entry["calls"] += 1
    return found


def describe(entry):
    """One cell of the table."""
    parts = []
    if entry["calls"] is None:
        parts.append("object code not read")
    elif entry["calls"] > 0 and not entry["fma"]:
        parts.append("a call")
    elif entry["calls"] > 0:
        parts.append("a call, and %d fused multiply-adds" % entry["fma"])
    else:
        parts.append("**a copy**: %d instructions, %d fused multiply-adds" %
                     (entry["instructions"], entry["fma"]))
    if entry["other_values"] or entry["other_signs"]:
        parts.append("**%s of %s other values**, %s other signs" % (
            format(entry["other_values"], ","), format(entry["cases"], ","),
            format(entry["other_signs"], ",")))
    else:
        parts.append("the library's values")
    if entry["lost_nan"]:
        parts.append("**%s of %s calls with a coordinate that is not finite did not return a NaN**"
                     % (format(entry["lost_nan"], ","), format(entry["not_finite_calls"], ",")))
    return "; ".join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--cxx", required=True)
    parser.add_argument("--work", default="lto-caller-scan")
    parser.add_argument("--source", default=ROOT, help="the tree whose src/ and include/ are built")
    parser.add_argument("--cases", type=int, default=100000, help="inputs per family and predicate")
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--lto", help="kinds of link-time optimization, separated by ';'")
    parser.add_argument("--flags", help="sets of caller's flags, separated by ';'")
    parser.add_argument("--shapes", help="shapes of caller, separated by ';'")
    parser.add_argument("--target-flags", help="in place of -mfma for an x86 target")
    parser.add_argument("--library-sees-caller-flags", action="store_true",
                        help="the caller's flags stand in front of the project's on the command "
                             "line of the library too, as in a consumer project that has them in "
                             "CMAKE_CXX_FLAGS")
    parser.add_argument("--library-in-archive", action="store_true",
                        help="the library is the one member of a static library, as a consumer "
                             "of the project's CMake files gets it")
    parser.add_argument("--without-remedy", action="store_true")
    parser.add_argument("--only-without-remedy", action="store_true")
    parser.add_argument("--require-library-values", action="store_true")
    parser.add_argument("--keep", action="store_true", help="keep the programs of the rows")
    parser.add_argument("--markdown")
    parser.add_argument("--tsv")
    args = parser.parse_args()

    kind = Kind(args.cxx)
    scan = Scan(args, kind)
    scan.build_common()
    cells = kind.flag_sets()
    if args.lto:
        wanted = [name.strip() for name in args.lto.split(";")]
        cells = [cell for cell in cells if cell[0] in wanted]
    if args.flags:
        wanted = [name.strip() for name in args.flags.split(";")]
        modes = sorted({cell[0] for cell in cells}, key=list(kind.lto_modes()).index)
        cells = [(mode, flags) for mode in modes for flags in wanted]
    shapes = kind.shapes()
    if args.shapes:
        shapes = [name.strip() for name in args.shapes.split(";")]
    variants = [False]
    if args.without_remedy or args.only_without_remedy:
        if not scan.remedy():
            print("the project's build has no option that keeps the predicates out of their "
                  "callers for this compiler, or this tree has none: every row is a row without "
                  "one", file=sys.stderr)
        else:
            variants = [True] if args.only_without_remedy else [False, True]

    jobs = [(mode, flags, shape, variant) for variant in variants for mode, flags in cells
            for shape in shapes]
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = [pool.submit(scan.row, index, *job) for index, job in enumerate(jobs)]
        rows = [future.result() for future in futures]

    lines = []
    lines.append("Compiler: `%s`. Target flags: `%s`. The library: `%s`%s, the project's options "
                 "last (`%s`)%s. %s inputs per predicate, and %s calls with a coordinate that is "
                 "not finite." % (
                     kind.version, " ".join(scan.target) or "none", " ".join(scan.release()),
                     " behind the caller's flags" if args.library_sees_caller_flags else "",
                     " ".join(scan.strict() + scan.remedy()),
                     ", linked as the one member of a static library made with `%s`" %
                     os.path.basename(kind.archiver() or "no archiver")
                     if args.library_in_archive else ", its object on the link line",
                     format(args.cases * len(FAMILIES), ","),
                     format((args.cases + 7) // 8, ",")))
    lines.append("")
    lines.append("| link-time optimization | the caller's flags | the caller's function | the "
                 "library | " + " | ".join("`%s`" % name for name in PREDICATES) + " |")
    lines.append("|---|---|---|---|" + "---|" * len(PREDICATES))
    for row in rows:
        if row["status"] != "ok":
            cells_text = [row["status"]] + [""] * (len(PREDICATES) - 1)
        else:
            cells_text = [describe(row["predicates"][name]) for name in PREDICATES]
        lines.append("| `%s` | `%s` | %s | %s | %s |" % (
            row["lto"], row["flags"], row["shape"], row["library"], " | ".join(cells_text)))
    markdown = "\n".join(lines) + "\n"
    print(markdown)
    if args.markdown:
        with open(args.markdown, "w", encoding="utf-8") as out:
            out.write(markdown)
    if args.tsv:
        with open(args.tsv, "w", encoding="utf-8") as out:
            out.write("lto\tflags\tshape\tlibrary\tstatus\tpredicate\tcases\tother_values\t"
                      "other_signs\tvalues_not_finite\tnot_finite_calls\tlost_nan\tcounted\t"
                      "instructions\tfma\tcalls\t" + "\t".join(FAMILIES) + "\n")
            for row in rows:
                head = "\t".join((row["lto"], row["flags"], row["shape"], row["library"],
                                  row["status"]))
                if row["status"] != "ok":
                    out.write(head + "\n")
                    continue
                for name in PREDICATES:
                    entry = row["predicates"][name]
                    numbers = [entry[key] for key in (
                        "cases", "other_values", "other_signs", "values_not_finite",
                        "not_finite_calls", "lost_nan", "counted", "instructions", "fma",
                        "calls")] + [entry["by_family"][family] for family in FAMILIES]
                    out.write(head + "\t" + name + "\t" +
                              "\t".join("" if n is None else str(n) for n in numbers) + "\n")

    status, messages = verdict(rows, args.require_library_values)
    for message in messages:
        print(message, file=sys.stderr)
    return status


def verdict(rows, require_library_values):
    """What the rows make of the scan: (exit status, messages).

    A requirement holds only where it was asked. So with
    --require-library-values a row of the library as the project builds it
    that was not built fails the scan as one with another double does, and
    so does a scan that has no such row at all: a compiler that refused
    every row would otherwise pass with nothing required of it."""
    failed = [row for row in rows if row["status"].startswith("the program failed")]
    if failed:
        return 2, ["%d rows: the program failed" % len(failed)]
    if not require_library_values:
        return 0, []
    library = [row for row in rows if row["library"].startswith("as the project builds it")]
    bad = [row for row in library if row["status"] == "ok" and any(
        entry["other_values"] or entry["other_signs"] or entry["lost_nan"]
        for entry in row["predicates"].values())]
    not_built = [row for row in library if row["status"] != "ok"]
    messages = []
    if bad:
        messages.append("FAIL: %d rows of the library as the project builds it returned "
                        "something else than the library built without link-time optimization"
                        % len(bad))
    if not_built:
        messages.append("FAIL: %d rows of the library as the project builds it were not built, "
                        "and nothing could be required of them: %s" % (
                            len(not_built), "; ".join(sorted({row["status"] for row in not_built}))))
    if not library:
        messages.append("FAIL: the scan has no row of the library as the project builds it: "
                        "nothing was required")
    return (1 if messages else 0), messages


if __name__ == "__main__":
    sys.exit(main())
