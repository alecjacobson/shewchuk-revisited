#!/usr/bin/env python3
"""The parts of tools/lto_caller_scan.py that need no compiler.

    tools/test_lto_caller_scan.py

What the scan reads in a disassembly (the functions of the caller, the fused
multiply-adds in them, the calls of a predicate), in the forms that objdump,
llvm-objdump and dumpbin print; what a cell of its table says; and that the
option it gives the library is the one the project's build has: the scan
compiles the library itself and reads the option from src/CMakeLists.txt,
and a scan that no longer finds it there would measure a library the project
does not build and call every row "no remedy".
"""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lto_caller_scan as scan  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def library_cmakelists():
    with open(os.path.join(ROOT, "src", "CMakeLists.txt"), encoding="utf-8") as source:
        return source.read()

# llvm-objdump for arm64 macOS: a copy of a first filter in the caller.
ARM64_COPY = """
0000000100003c40 <_scan_orient3d>:
100003c40:     	ldp	d31, d20, [x0, #0x50]
100003c44:     	fsub	d26, d26, d20
100003c48:     	fmul	d0, d0, d24
100003c4c:     	fmadd	d0, d25, d21, d0
100003c50:     	fmadd	d0, d26, d22, d0
100003c54:     	fmla.2d	v28, v6, v6
100003c58:     	fmls.2d	v26, v30, v5
100003c5c:     	b.hi	0x100003c68 <_scan_orient3d+0x28>
100003c60:     	ret
100003c64:     	b	0x100003b28 <__ZN12_GLOBAL__N_1L21orient3d_after_filterEPKdS1_S1_S1_d.lto_priv.0>

0000000100003c70 <_scan_incircle>:
100003c70:     	mov	x4, x0
100003c74:     	b	0x100004000 <_shewchuk_incircle>

0000000100003c80 <_main>:
100003c80:     	fmadd	d0, d1, d2, d3
"""

# GNU objdump for x86-64 Linux: calls, and a tail call of a clone.
X86_64 = """
0000000000001230 <scan_orient2d>:
    1230:	sub    $0x8,%rsp
    1234:	call   1500 <shewchuk_orient2d>
    1239:	add    $0x8,%rsp
    123d:	ret

0000000000001240 <scan_orient3d>:
    1240:	vmovsd (%rdi),%xmm0
    1244:	vfmadd231sd %xmm1,%xmm2,%xmm0
    1249:	vfnmadd132pd %xmm3,%xmm4,%xmm5
    124e:	jmp    1600 <shewchuk_orient3d.part.0>

0000000000001260 <scan_insphere>:
    1260:	call   1700 <shewchuk_insphere_sign>
    1265:	ret
"""

# dumpbin /disasm:nobytes for x64.
DUMPBIN = """
Dump of file program.exe

File Type: EXECUTABLE IMAGE

scan_orient3d:
  0000000140001000: sub         rsp,28h
  0000000140001004: call        shewchuk_orient3d
  0000000140001009: add         rsp,28h
  000000014000100D: ret
scan_incircle:
  0000000140001010: vfmadd213sd xmm0,xmm1,xmm2
  0000000140001015: ret
"""


class ReadFunctions(unittest.TestCase):
    def test_a_copy_on_arm64(self):
        found = scan.read_functions(ARM64_COPY)
        self.assertEqual(sorted(found), ["incircle", "orient3d"])
        self.assertEqual(found["orient3d"], {"instructions": 10, "fma": 4, "calls": 0})
        self.assertEqual(found["incircle"], {"instructions": 2, "fma": 0, "calls": 1})

    def test_calls_on_x86_64(self):
        found = scan.read_functions(X86_64)
        self.assertEqual(found["orient2d"], {"instructions": 4, "fma": 0, "calls": 1})
        # A jump to a part that the compiler split off is a call of the
        # predicate; two fused operations stand in front of it.
        self.assertEqual(found["orient3d"], {"instructions": 4, "fma": 2, "calls": 1})
        # The sign-returning function is another function.
        self.assertEqual(found["insphere"], {"instructions": 2, "fma": 0, "calls": 0})

    def test_dumpbin(self):
        found = scan.read_functions(DUMPBIN)
        self.assertEqual(found["orient3d"], {"instructions": 4, "fma": 0, "calls": 1})
        self.assertEqual(found["incircle"], {"instructions": 2, "fma": 1, "calls": 0})

    def test_nothing_else_is_counted(self):
        # The fused operation of main() belongs to no caller's function.
        self.assertNotIn("main", scan.read_functions(ARM64_COPY))

    def test_every_fused_form_of_x86_64_is_counted(self):
        # The forms that add in one lane and subtract in the next, and those
        # of FMA4, are fused multiply-adds like the others: an object with
        # three of the first kind was counted as having 520 where
        # library.no_fma reads 523.
        found = scan.read_functions("""
0000000000001240 <scan_orient3d>:
    1240:\tvfmaddsub213pd %ymm1,%ymm2,%ymm0
    1245:\tvfmsubadd231pd %ymm3,%ymm4,%ymm5
    124a:\tvfmaddsd %xmm0,%xmm1,%xmm2,%xmm3
    124f:\tvfnmsub231sd %xmm1,%xmm2,%xmm0
    1254:\tvaddsubpd %ymm1,%ymm2,%ymm0
    1258:\tret
""")
        self.assertEqual(found["orient3d"], {"instructions": 6, "fma": 4, "calls": 0})
        for mnemonic in ("vfmaddsub132ps", "vfmsubadd213pd", "vfmaddsubpd", "vfnmaddss"):
            self.assertTrue(scan.FMA.search("    10:\t%s %%xmm0,%%xmm1,%%xmm2" % mnemonic), mnemonic)
        for mnemonic in ("vaddsubpd", "vmulsd", "fmul", "vfpclasssd"):
            self.assertFalse(scan.FMA.search("    10:\t%s %%xmm0,%%xmm1,%%xmm2" % mnemonic), mnemonic)


class Cells(unittest.TestCase):
    ENTRY = {"cases": 500000, "other_values": 0, "other_signs": 0, "values_not_finite": 0,
             "not_finite_calls": 12500, "lost_nan": 0, "counted": 0, "instructions": 5, "fma": 0,
             "calls": 1}

    def test_a_call(self):
        self.assertEqual(scan.describe(self.ENTRY), "a call; the library's values")

    def test_a_copy_with_other_values(self):
        entry = dict(self.ENTRY, calls=0, fma=4, instructions=89, other_values=119184)
        text = scan.describe(entry)
        self.assertIn("**a copy**: 89 instructions, 4 fused multiply-adds", text)
        self.assertIn("**119,184 of 500,000 other values**, 0 other signs", text)

    def test_a_lost_nan_is_said(self):
        text = scan.describe(dict(self.ENTRY, lost_nan=7))
        self.assertIn("7 of 12,500 calls with a coordinate that is not finite did not return a NaN",
                      text)

    def test_object_code_that_was_not_read(self):
        entry = dict(self.ENTRY, calls=None, fma=None, instructions=None)
        self.assertEqual(scan.describe(entry), "object code not read; the library's values")


class TheVerdict(unittest.TestCase):
    """--require-library-values: what the rows make of the exit status. A row
    of the library as the project builds it that was not built is not a row
    that passed."""

    CLEAN = dict(Cells.ENTRY)
    OTHER = dict(Cells.ENTRY, other_values=3)

    def row(self, library, status="ok", entry=None):
        return {"library": library, "status": status,
                "predicates": {"orient3d": entry or self.CLEAN} if status == "ok" else {}}

    def test_the_library_s_values_in_every_row(self):
        rows = [self.row("as the project builds it"),
                self.row("without -fno-lto", entry=self.OTHER)]
        self.assertEqual(scan.verdict(rows, True), (0, []))

    def test_another_double_from_the_library_as_the_project_builds_it(self):
        rows = [self.row("as the project builds it (no remedy)", entry=self.OTHER)]
        status, messages = scan.verdict(rows, True)
        self.assertEqual(status, 1)
        self.assertIn("1 rows of the library as the project builds it returned", messages[0])
        self.assertEqual(scan.verdict(rows, False), (0, []))

    def test_a_row_that_was_not_built_is_not_a_row_that_passed(self):
        refused = "not built: the caller: error: unrecognized command-line option"
        rows = [self.row("as the project builds it", status=refused),
                self.row("as the project builds it", status=refused)]
        status, messages = scan.verdict(rows, True)
        self.assertEqual(status, 1)
        self.assertEqual(len(messages), 1)
        self.assertIn("2 rows of the library as the project builds it were not built", messages[0])
        self.assertIn(refused, messages[0])
        # One row that was not built among rows that were is enough.
        rows = [self.row("as the project builds it"),
                self.row("as the project builds it", status=refused)]
        self.assertEqual(scan.verdict(rows, True)[0], 1)
        # Without the requirement the scan is a measurement, and says so in
        # its table only.
        self.assertEqual(scan.verdict(rows, False), (0, []))

    def test_a_measurement_row_that_was_not_built_fails_nothing(self):
        rows = [self.row("as the project builds it"),
                self.row("without -fno-lto", status="not built: the link: error")]
        self.assertEqual(scan.verdict(rows, True), (0, []))

    def test_no_row_of_the_library_as_the_project_builds_it(self):
        rows = [self.row("without -fno-lto")]
        status, messages = scan.verdict(rows, True)
        self.assertEqual(status, 1)
        self.assertIn("no row of the library as the project builds it", messages[0])
        self.assertEqual(scan.verdict([], True)[0], 1)

    def test_a_program_that_failed(self):
        rows = [self.row("as the project builds it"),
                self.row("without -fno-lto", status="the program failed (139)")]
        self.assertEqual(scan.verdict(rows, True), (2, ["1 rows: the program failed"]))
        self.assertEqual(scan.verdict(rows, False), (2, ["1 rows: the program failed"]))


class TheArchiver(unittest.TestCase):
    """The static library of --library-in-archive is made with the archiver
    that belongs to the compiler: one that a link-time optimizer of that
    compiler can read the members of."""

    def kind(self, directory, compiler, name, version, tools):
        for tool in [compiler] + tools:
            with open(os.path.join(directory, tool), "w", encoding="utf-8"):
                pass
        kind = object.__new__(scan.Kind)
        kind.cxx = os.path.join(directory, compiler)
        kind.name = name
        kind.version = version
        kind.macos = False
        return kind

    def test_gcc_with_a_version_in_its_name(self):
        with tempfile.TemporaryDirectory() as directory:
            kind = self.kind(directory, "g++-13", "gcc", "g++-13 (Ubuntu) 13.3.0",
                             ["gcc-ar-13", "gcc-ar", "ar"])
            self.assertEqual(os.path.basename(kind.archiver()), "gcc-ar-13")

    def test_gcc_without_one(self):
        with tempfile.TemporaryDirectory() as directory:
            kind = self.kind(directory, "g++", "gcc", "g++ (Ubuntu) 15.2.0", ["gcc-ar", "ar"])
            self.assertEqual(os.path.basename(kind.archiver()), "gcc-ar")

    def test_clang_takes_llvm_ar_of_its_version(self):
        with tempfile.TemporaryDirectory() as directory:
            kind = self.kind(directory, "clang++", "clang", "Ubuntu clang version 18.1.3",
                             ["llvm-ar-18", "ar"])
            self.assertEqual(os.path.basename(kind.archiver()), "llvm-ar-18")

    def test_msvc_has_none_in_the_scan(self):
        with tempfile.TemporaryDirectory() as directory:
            kind = self.kind(directory, "cl.exe", "msvc", "", ["lib.exe"])
            self.assertIsNone(kind.archiver())


class TheOptionOfTheBuild(unittest.TestCase):
    def test_the_scan_finds_the_option_of_src_cmakelists(self):
        text = library_cmakelists()
        found = scan.REMEDY_LINE.findall(text)
        self.assertEqual(len(found), 1, "the line that gives shewchuk_kept_out_of_callers its "
                         "option must be in src/CMakeLists.txt exactly once")
        self.assertEqual(found[0].split(), ["-fno-lto"])

    def test_the_mutant_of_the_docstring_applies_exactly_once(self):
        text = library_cmakelists()
        find = "shewchuk_target_option_group(shewchuk_kept_out_of_callers INTERFACE -fno-lto)"
        self.assertIn(find, scan.__doc__)
        self.assertEqual(text.count(find), 1)
        mutated = text.replace(
            find, "shewchuk_target_option_group(shewchuk_kept_out_of_callers INTERFACE)")
        self.assertEqual(scan.REMEDY_LINE.search(mutated).group(1).split(), [])

    def test_only_gcc_is_given_it(self):
        text = library_cmakelists()
        self.assertEqual(scan.REMEDY_COMPILERS, ("gcc",))
        guarded = text[text.index('if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")'):]
        self.assertTrue(guarded.split("\n")[1].strip().startswith(
            "shewchuk_target_option_group(shewchuk_kept_out_of_callers INTERFACE"))

    def test_the_line_of_a_tree_before_the_option_groups_is_read_too(self):
        found = scan.REMEDY_LINE.findall(
            "target_compile_options(shewchuk_kept_out_of_callers INTERFACE -fno-lto)")
        self.assertEqual([entry.split() for entry in found], [["-fno-lto"]])


class TheFloatingPointOptionsOfTheBuild(unittest.TestCase):
    """The scan compiles the library with constants of its own: they must be
    the options that cmake/StrictFloatingPoint.cmake gives each kind of
    compiler, in its order."""

    def module(self):
        path = os.path.join(ROOT, "cmake", "StrictFloatingPoint.cmake")
        with open(path, encoding="utf-8") as source:
            return source.read()

    def test_gcc(self):
        self.assertEqual(
            self.module().count("    set(options " + " ".join(scan.GNU_STRICT) + ")\n"), 2,
            "once for GCC and clang, once for a compiler derived from them")

    def test_clang_has_the_option_of_the_compiler_proper_in_front(self):
        in_front = scan.CLANG_STRICT[:len(scan.CLANG_STRICT) - len(scan.GNU_STRICT)]
        self.assertEqual(in_front + scan.GNU_STRICT, scan.CLANG_STRICT)
        self.assertEqual(in_front, ["-Xclang", "-ffp-contract=off"])
        self.assertEqual(
            self.module().count("      list(PREPEND options " + " ".join(in_front) + ")\n"), 1)

    def test_clang_cl(self):
        self.assertEqual(
            self.module().count("    set(options " + " ".join(scan.CLANG_CL_STRICT) + ")\n"), 1)

    def test_the_rows_for_clang_cl_have_them_too(self):
        # cmake/CheckRefusesClangCl.cmake compiles the source with the
        # project's options, which it restates.
        path = os.path.join(ROOT, "cmake", "CheckRefusesClangCl.cmake")
        with open(path, encoding="utf-8") as source:
            self.assertEqual(
                source.read().count("\nset(strict " + " ".join(scan.CLANG_CL_STRICT) + ")\n"), 1)

    def test_msvc(self):
        self.assertEqual(
            self.module().count("      set(options " + " ".join(scan.MSVC_STRICT) + ")\n"), 1)

    def test_each_kind_of_compiler_is_given_its_own(self):
        def strict(name):
            kind = object.__new__(scan.Kind)
            kind.name = name
            holder = object.__new__(scan.Scan)
            holder.kind = kind
            return holder.strict()
        self.assertEqual(strict("gcc"), scan.GNU_STRICT)
        self.assertEqual(strict("clang"), scan.CLANG_STRICT)
        self.assertEqual(strict("clang-cl"), scan.CLANG_CL_STRICT)
        self.assertEqual(strict("msvc"), scan.MSVC_STRICT)


if __name__ == "__main__":
    unittest.main()
