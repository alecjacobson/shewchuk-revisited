# cmake -DCXX=<C++ compiler> -DFLAGS=<the build's C++ flags>
#       -DSTRICT=<the project's options for that compiler>
#       -DKIND=gnu|clang-cl|msvc -DCOMPILER_ID=<CMake's id of the C++ compiler>
#       -DWORK_DIR=<scratch directory> [-DROOT=<a tree of the project; default: this one>]
#       [-DSYSROOT=<macOS SDK>] [-DTARGET_ARCH=<processor>] [-DHAS_FMA=ON|OFF]
#       [-DLEVEL=<optimization options>] [-DONLY=<regular expression on row names>]
#       [-DEXTENDED=ON]
#       -P cmake/CheckForcedInclude.cmake
#
# The pragma state that a file in front of a source of the library leaves
# must not reach the library (issue #125, kind C; docs/building.md, "Pragma
# state from a forced include"; src/pragma_state.h). A flag can include such
# a file (-include <file>; /FI<file> with MSVC and clang-cl), a consumer's
# flags are on the command line of the library's sources, and a pragma is no
# option: the project's options behind it do not take it back.
#
# This script compiles the two sources of the library as the project does
# (the build's flags, an optimization level of its own, the project's
# options last), with a file included in front of them by a flag that stands
# where a consumer's flags stand, in front of the project's options. Once
# with an empty file, which gives the reference objects, and once per row
# with a file that has the pragmas of the row.
#
# A second place that such state comes from, behind the first line of the
# source: a header that the source reads itself. A directory that a consumer
# gives every target (include_directories() in a directory above the
# library's; -I among its flags) is searched in front of the system's, and a
# file of such a directory with the name of a header of the standard library
# (a float.h, a stdint.h, a climits) is read where the source asks for that
# header. The rows named "directory-..." have the pragmas in such a file,
# which then reads the header it stands in front of, in a directory that
# every compilation of this script has on its command line where a
# consumer's stand (empty but in those rows). The sources read
# src/pragma_state.h again behind every file that is not the library's own,
# and behind the one file of the library that they do not find next to
# themselves: the public header, "shewchuk/predicates.h", which is searched
# for on the include path, where such a directory stands in front of the
# project's own. The rows named "directory-public-header-..." have a file of
# that name there, which reads the library's header and has the pragmas
# BEHIND it (a third review found that route, with wrong signs; in front of
# the header the pragmas would hold for the declarations of the library, and
# GCC compiles a function with the options of its first declaration: not
# defended, docs/building.md).
#
# Required of a row, by its kind:
#
#   same      each object is, byte for byte (SHA-256), the reference object;
#   refused   src/predicates.cpp does not compile, and the compiler's output
#             has the text that names what was found;
#   refused-or-ignored
#             that, or the compiler does not act on the pragma for this
#             target: the control's object and both objects of the library
#             are those of the reference. For a rounding direction: clang
#             ignores "STDC FENV_ROUND" for a target for which it has no
#             strict floating-point semantics (WebAssembly; those of the
#             targets for which it ignores the float_control pragma of the
#             guard), and says so in a warning. In the long list also for
#             "float_control(precise, off)" and "clang fp reciprocal(on)"
#             in a file that a flag includes, which stop at the guard of
#             src/predicates.cpp, or change no object for such a target;
#   same-or-refused
#             one or the other. For the pragmas that GCC 16 shows by the
#             macros of the fast-math family, and GCC 13 to 15 do not: the
#             guard of the source, which is read in front of
#             src/pragma_state.h, refuses them where it sees them. And for
#             MSVC's "float_control(precise, off)", which MSVC itself does
#             not take where the model is /fp:strict. In the long list also
#             for "clang fp reassociate(on)" in a file that a flag
#             includes: refused at the guard, or put back for a target for
#             which clang ignores the guard's pragma;
#   same-or-ignored
#             as "same", or the compiler does not act on the pragma for this
#             target: the control's object and both objects of the library
#             are those of the reference. For "float_control(precise, off)"
#             with a clang, which ignores every float_control pragma for a
#             target for which it has no strict floating-point semantics
#             (WebAssembly): the one of the row, and the line of
#             src/pragma_state.h that puts it back. A file that is not read
#             at all gives the same, so such a row has the header of a row
#             "same", whose control must change;
#   left      nothing: printed, never a failure. The pragmas that ask for
#             stricter exception semantics, which the project leaves as it
#             leaves the options of that meaning.
#   same-if-shown
#             as "same", but a control that did not change is printed and
#             is no failure. Only among the rows of -DEXTENDED=ON, which are
#             more pragmas of the same kinds, for the measurement on the
#             hosted compilers (tools/forced_include_evidence.py): there a
#             pragma is asked of compilers and targets for which it may do
#             nothing.
#
# The control. A third file, tests/forced_include/control.cpp, is compiled
# with every command line: code without the lines of src/pragma_state.h.
# Required of a row "same": the control's object is NOT the one of the
# reference. A pragma that did not reach the compiler, or that does nothing
# for this target with these flags, would leave the library's objects alone
# and show nothing. For a "directory-..." row the control is
# tests/forced_include/control_behind.cpp: the same functions behind the
# headers of the standard library that those rows put a file in front of,
# so that its object changes only if the directory is searched in front of
# the system's.
#
# How it is compiled. Every compilation has the same command line, the same
# file names and the same working directory, one after the other; a row
# differs from the reference in the contents of the included file, or in
# the one file that its directory has, and in nothing else. So an object that names its source, the directory of its
# compilation or its command line (debug information; MSVC's objects) names
# the same in every row. The optimization level is the lowest at which
# contraction shows: -O1 for a clang, -O2 for GCC, /O2 for MSVC (LEVEL
# overrides it). For x86 a clang is given -mfma (clang-cl and MSVC:
# /arch:AVX2), so that there is a fused multiply-add to contract to where
# the build's flags have none; nothing that is built here is run. GCC is not:
# its rows that ask for contraction ask for the instruction too, with a
# target pragma in the same file. Where the target has no fused multiply-add
# at all (WebAssembly; 32-bit Arm without VFPv4) the rows that need one are
# not run, and the script says so.
#
# A tree from before the remedy can be asked the same (-DROOT=...): that is
# the negative control of this test. The control source is always the one of
# the tree this script is in.
#
# MSVC outside its developer environment (a tree of a Visual Studio
# generator, whose tests are run from any shell) does not know where the
# headers of the standard library are: they are named by INCLUDE, which that
# environment sets. Where INCLUDE is not set and the compiler stands in a
# Visual Studio installation, this script asks the installation's own
# vcvarsall.bat for it, once.
#
# Prints a line starting with "SKIPPED:" and exits successfully where it has
# no rows, or where the compiler still cannot compile the source outside a
# build (the rows for it are then those of library.consumer_flags, which
# builds through the generator).

cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)

get_filename_component(this_tree "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT ROOT)
  set(ROOT "${this_tree}")
endif()

set(is_clang OFF)
if(COMPILER_ID MATCHES "^(Clang|AppleClang)$")
  set(is_clang ON)
endif()
set(is_x86 OFF)
if(TARGET_ARCH MATCHES "^(x86_64|AMD64|amd64|x86|X86|i[3-6]86)$")
  set(is_x86 ON)
endif()

set(fenv_round "'shewchuk_refuses_fenv_round_or_eval_method' declared as an array with a negative size")
set(fast_math "the predicates are not exact under fast-math style floating-point flags")
set(finite_math "the predicates lose their contract for a NaN or infinite coordinate")
set(unsafe_math "is illegal when precise is disabled")

# --- The rows: "<name>@<kind>[:<text>||<text>...]@<needs>@<pragma>[|<pragma>...]" ---
# With a fifth field, "@<header>", the pragmas are not in the file that the
# flag includes but in a file of that name in the directory in front of the
# system's, which then reads the header that it stands in front of. With a
# sixth, "@behind", that file reads the header first and has the pragmas
# behind it. float.h
# is what <cfloat> reads, the first file that src/predicates.cpp includes;
# stdint.h is what <cstdint> reads, in both sources, and with a pragma that
# changes how every function behind it is compiled it asks
# src/fp_environment.cpp too, which has no arithmetic. (Not math.h: the
# <cmath> of libstdc++ asks for it with #include_next, which does not
# search a directory in front of its own, so such a file is not read there
# at all, and a row with it showed nothing: a row that may be "ignored"
# has a header that a row with a control has too.)
# climits is a header that two headers of the library name again, behind
# the sources' own includes, and such a file, which has no include guard,
# is read each time; xmmintrin.h is what src/fp_environment.cpp includes
# for x86, behind a header of the library. The row with a climits has a
# pragma that changes every function behind it ("clang optimize off";
# GCC's "align-functions=64"; MSVC's "optimize("", off)"), because what
# the read of src/pragma_state.h in integer_stage.h protects is the code
# of that header: the code of the predicates behind it is protected a
# second time since src/predicates.cpp reads src/pragma_state.h behind
# the public header, and a row with a contraction pragma there passes
# without the read in integer_stage.h (it had "clang fp contract(fast)"
# and MSVC's "fp_contract(on)" until then, and with a clang no row needed
# that read any more).
#
# With a clang two rows have, in a float.h, a pragma that only the guard at
# the top of src/predicates.cpp answered, and that a clang shows by no
# macro: "float_control(precise, off)" (wrong signs, and no
# SHEWCHUK_SIGN_NOT_FINITE) and "clang fp reassociate(on)". In a file that a
# flag includes they stop at the guard, which is read once, in front of
# every other line; a header stands behind the guard, and
# src/pragma_state.h has to put that state back.
#
# One row of every compiler has its file in the place of the library's own
# public header (the fifth field is "shewchuk/predicates.h"), with a pragma
# that changes how every function behind it is compiled, so that it asks
# both sources on every target: src/predicates.cpp includes that header
# behind every other file, in front of the code of the predicates, and
# src/fp_environment.cpp through fp_environment_bits.h, in front of the code
# of that header. Each needs a read of src/pragma_state.h behind it. (The
# long list has the pragmas of the third review's consumers in that place:
# those that gave wrong signs.)
#
# And with a clang one row has no pragma at all ("lines-left-out"): its file
# defines SHEWCHUK_PRAGMA_STATE_AS_FOUND, the macro (test only) that leaves
# the lines of src/pragma_state.h out. Required as of every row "same": both
# objects are the reference objects, which says that the lines change
# nothing where no file left anything to put back, and the control's object
# is not its reference (the control has a function behind that macro: the
# file was read). The row is there for the line that takes contraction
# back. The line in front of it, "#pragma float_control(precise, on)",
# allows contraction within an expression, in every compilation: without
# the line for contraction the reference objects contract as the objects of
# every row do, and the rows that ask for contraction, which compare with
# the reference, pass. This row then fails.
#
# With GCC a "directory-..." row that asks for contraction does not ask for
# the instruction in its file, as the other rows of GCC do with "GCC
# target("fma")": it is run where the build is known to have a fused
# multiply-add with its flags (field "fma"; -DHAS_FMA, which the project
# sets for arm64, s390x and 32-bit Arm with VFPv4 and for no x86 target,
# also not for x86-64-v3, which has one), and not elsewhere. Behind a header with that
# pragma the C library's own memcpy is a function for that target (glibc
# defines it inline where _FORTIFY_SOURCE is on, in <string.h>, which the
# headers of the library read behind every other). GCC does not inline it
# into the library's code, which is compiled for the target of the command
# line again, and stops: "inlining failed in call to 'always_inline' 'void*
# memcpy(...)': target specific option mismatch" (GCC 15.2 for baseline
# x86-64 and for i386, with the pragma in a cstring and in a climits). That
# is the standard library's code compiled in the state the file left, which
# the library cannot put back (docs/building.md). So that every leg of GCC
# has a row with a pragma in a climits, which is the row that needs the read
# of src/pragma_state.h in integer_stage.h, one more has "GCC
# optimize("align-functions=64")" there: it needs no instruction.
set(extra_flags "")
set(contraction_shows OFF)
if(KIND STREQUAL "gnu" AND is_clang)
  set(default_level -O1 -DNDEBUG)
  if(is_x86)
    set(extra_flags -mfma)
    set(contraction_shows ON)
  elseif(HAS_FMA)
    set(contraction_shows ON)
  endif()
  set(rows
    "contract-fast@same@contraction@clang fp contract(fast)"
    "stdc-fp-contract-on@same@contraction@STDC FP_CONTRACT ON"
    "float-control-precise-on@same@contraction@float_control(precise, on)"
    "optimize-off@same@@clang optimize off"
    "fenv-round-upward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_UPWARD"
    "fenv-round-downward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_DOWNWARD"
    "fenv-round-towardzero@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_TOWARDZERO"
    "fenv-access-on@left@@STDC FENV_ACCESS ON"
    "lines-left-out@same@@define SHEWCHUK_PRAGMA_STATE_AS_FOUND"
    "directory-float-h-contract-fast@same@contraction@clang fp contract(fast)@float.h"
    "directory-float-h-float-control-precise-off@same-or-ignored@@float_control(precise, off)@float.h"
    "directory-float-h-reassociate-on@same@@clang fp reassociate(on)@float.h"
    "directory-climits-optimize-off@same@@clang optimize off@climits"
    "directory-stdint-h-fenv-round-upward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_UPWARD@stdint.h"
    "directory-stdint-h-optimize-off@same@@clang optimize off@stdint.h"
    "directory-xmmintrin-h-optimize-off@same@x86@clang optimize off@xmmintrin.h"
    "directory-public-header-optimize-off@same@@clang optimize off@shewchuk/predicates.h@behind")
  if(EXTENDED)
    # The three with ${unsafe_math} are, in a file that a flag includes,
    # answered by the guard of src/predicates.cpp, which is read in front of
    # src/pragma_state.h: clang's error for the float_control pragma of the
    # guard. Where clang ignores that pragma for the target, the first is
    # put back and the other two change no object.
    list(APPEND rows
      "x-contract-on@same@contraction@clang fp contract(on)"
      "x-exceptions-strict@left@@clang fp exceptions(strict)"
      "x-fenv-round-tonearestfromzero@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_TONEARESTFROMZERO"
      "x-fenv-round-tonearest@same-if-shown@@STDC FENV_ROUND FE_TONEAREST"
      "x-fenv-round-dynamic@left@@STDC FENV_ROUND FE_DYNAMIC"
      "x-reassociate-on@same-or-refused:${unsafe_math}@@clang fp reassociate(on)"
      "x-reciprocal-on@refused-or-ignored:${unsafe_math}@@clang fp reciprocal(on)"
      "x-float-control-precise-off@refused-or-ignored:${unsafe_math}@@float_control(precise, off)"
      "x-exceptions-maytrap@left@@clang fp exceptions(maytrap)"
      "x-float-control-except-on@left@@float_control(except, on)"
      "x-eval-method-extended@left@@clang fp eval_method(extended)"
      "x-eval-method-double@left@@clang fp eval_method(double)"
      "x-optimize-off-and-contract-fast@same@contraction@clang optimize off|clang fp contract(fast)"
      "x-microsoft-optimize-off@same-if-shown@@optimize(\"\", off)"
      "x-directory-public-header-float-control-precise-off@same-or-ignored@@float_control(precise, off)@shewchuk/predicates.h@behind"
      "x-directory-public-header-contract-fast@same@contraction@clang fp contract(fast)@shewchuk/predicates.h@behind"
      "x-directory-public-header-fenv-round-upward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_UPWARD@shewchuk/predicates.h@behind")
  endif()
elseif(KIND STREQUAL "gnu")
  set(default_level -O2 -DNDEBUG)
  set(target_fma "")
  if(is_x86)
    set(target_fma "GCC target(\"fma\")|")
    set(contraction_shows ON)
  elseif(HAS_FMA)
    set(contraction_shows ON)
  endif()
  set(rows
    "fp-contract-fast@same@contraction@${target_fma}GCC optimize(\"fp-contract=fast\")"
    "fast-math@same-or-refused:${fast_math}@@GCC optimize(\"fast-math\")"
    "reassociation@same-or-refused:${fast_math}@@GCC optimize(\"associative-math\", \"no-signed-zeros\", \"no-trapping-math\")"
    "finite-math-only@same-or-refused:${finite_math}@@GCC optimize(\"finite-math-only\")"
    "target-fpmath-387@same@x86@GCC target(\"fpmath=387\")"
    "align-functions@same@@GCC optimize(\"align-functions=64\")"
    "directory-float-h-fp-contract-fast@same@fma@GCC optimize(\"fp-contract=fast\")@float.h"
    "directory-climits-fp-contract-fast@same@fma@GCC optimize(\"fp-contract=fast\")@climits"
    "directory-climits-align-functions@same@@GCC optimize(\"align-functions=64\")@climits"
    "directory-stdint-h-align-functions@same@@GCC optimize(\"align-functions=64\")@stdint.h"
    "directory-xmmintrin-h-align-functions@same@x86@GCC optimize(\"align-functions=64\")@xmmintrin.h"
    "directory-public-header-align-functions@same@@GCC optimize(\"align-functions=64\")@shewchuk/predicates.h@behind")
  if(EXTENDED)
    list(APPEND rows
      "x-unsafe-math-optimizations@same-or-refused:${fast_math}@@GCC optimize(\"unsafe-math-optimizations\")"
      "x-no-signed-zeros@same@@GCC optimize(\"no-signed-zeros\")"
      "x-pushed-fast-math@same-or-refused:${fast_math}@@GCC push_options|GCC optimize(\"fast-math\")"
      "x-optimize-O0@left@@GCC optimize(\"O0\")"
      "x-optimize-O1@left@@GCC optimize(\"O1\")"
      "x-fp-contract-on@same-if-shown@contraction@${target_fma}GCC optimize(\"fp-contract=on\")"
      "x-optimize-Ofast@same-if-shown@@GCC optimize(\"Ofast\")"
      "x-optimize-O3@same-if-shown@@GCC optimize(\"O3\")"
      "x-rounding-math@same-if-shown@@GCC optimize(\"rounding-math\")"
      "x-no-trapping-math@same-if-shown@@GCC optimize(\"no-trapping-math\")"
      "x-target-fma@same-if-shown@x86@GCC target(\"fma\")"
      "x-target-avx2@same-if-shown@x86@GCC target(\"avx2\")"
      "x-target-x86-64-v3@same-if-shown@x86@GCC target(\"arch=x86-64-v3\")"
      "x-target-fma-and-fast-math@same-or-refused:${fast_math}@x86@GCC target(\"fma\")|GCC optimize(\"fast-math\")"
      "x-stdc-fp-contract-on@same-if-shown@@STDC FP_CONTRACT ON"
      "x-stdc-fenv-round-upward@same-if-shown@@STDC FENV_ROUND FE_UPWARD"
      "x-directory-public-header-fp-contract-fast@same@fma@GCC optimize(\"fp-contract=fast\")@shewchuk/predicates.h@behind"
      "x-directory-public-header-fast-math@same@@GCC optimize(\"fast-math\")@shewchuk/predicates.h@behind")
  endif()
elseif(KIND STREQUAL "clang-cl")
  set(default_level /clang:-O1 /DNDEBUG)
  set(extra_flags /arch:AVX2 /Brepro)
  set(contraction_shows ON)
  set(rows
    "contract-fast@same@contraction@clang fp contract(fast)"
    "stdc-fp-contract-on@same@contraction@STDC FP_CONTRACT ON"
    "float-control-precise-on@same@contraction@float_control(precise, on)"
    "optimize-off@same@@clang optimize off"
    "microsoft-optimize-off@same@@optimize(\"\", off)"
    "fenv-round-upward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_UPWARD"
    "fenv-round-downward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_DOWNWARD"
    "fenv-round-towardzero@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_TOWARDZERO"
    "fenv-access-on@left@@fenv_access(on)"
    "lines-left-out@same@@define SHEWCHUK_PRAGMA_STATE_AS_FOUND"
    "directory-float-h-contract-fast@same@contraction@clang fp contract(fast)@float.h"
    "directory-float-h-float-control-precise-off@same-or-ignored@@float_control(precise, off)@float.h"
    "directory-float-h-reassociate-on@same@@clang fp reassociate(on)@float.h"
    "directory-climits-optimize-off@same@@clang optimize off@climits"
    "directory-stdint-h-fenv-round-upward@refused-or-ignored:${fenv_round}@@STDC FENV_ROUND FE_UPWARD@stdint.h"
    "directory-stdint-h-optimize-off@same@@clang optimize off@stdint.h"
    "directory-xmmintrin-h-optimize-off@same@x86@clang optimize off@xmmintrin.h"
    "directory-public-header-optimize-off@same@@clang optimize off@shewchuk/predicates.h@behind")
elseif(KIND STREQUAL "msvc")
  set(default_level /O2 /DNDEBUG)
  set(extra_flags /arch:AVX2 /Brepro)
  set(contraction_shows ON)
  # Under /fp:strict MSVC itself refuses the second pragma, in the included
  # file: "exceptions are not supported in non-precise mode" (C3199).
  set(rows
    "fp-contract-on@same@contraction@fp_contract(on)"
    "float-control-precise-off@same-or-refused:C3199@@float_control(precise, off)"
    "optimize-off@same@@optimize(\"\", off)"
    "fenv-access-on@left@@fenv_access(on)"
    "float-control-except-on@left@@float_control(except, on)"
    "directory-float-h-fp-contract-on@same@contraction@fp_contract(on)@float.h"
    "directory-climits-optimize-off@same@@optimize(\"\", off)@climits"
    "directory-stdint-h-optimize-off@same@@optimize(\"\", off)@stdint.h"
    "directory-xmmintrin-h-optimize-off@same@x86@optimize(\"\", off)@xmmintrin.h"
    "directory-public-header-optimize-off@same@@optimize(\"\", off)@shewchuk/predicates.h@behind")
else()
  message(STATUS "SKIPPED: no rows for a compiler of kind '${KIND}'")
  return()
endif()
if(NOT STRICT)
  message(FATAL_ERROR "no options of the project were given (-DSTRICT=...)")
endif()
if(NOT DEFINED LEVEL)
  set(LEVEL "${default_level}")
endif()
separate_arguments(flags NATIVE_COMMAND "${FLAGS}")
separate_arguments(level NATIVE_COMMAND "${LEVEL}")
separate_arguments(strict NATIVE_COMMAND "${STRICT}")
if(SYSROOT)
  list(APPEND flags -isysroot "${SYSROOT}")
endif()

# --- One compilation ---------------------------------------------------------
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/objects")
set(forced "${WORK_DIR}/forced_include.h")
# The directory of the "directory-..." rows, where a consumer's stand: in
# front of the system's. It has a file only while such a row is compiled.
set(directory "${WORK_DIR}/directory")
file(MAKE_DIRECTORY "${directory}")
if(KIND STREQUAL "gnu")
  set(in_front ${flags} ${extra_flags} "-I${directory}" -include "${forced}" ${level} -std=c++20)
  set(behind ${strict} "-I${ROOT}/include" "-I${ROOT}/src" -c)
  set(output_flag -o)
  set(object_suffix .o)
else()
  set(in_front /nologo ${flags} ${extra_flags} "/I${directory}" "/FI${forced}" ${level} /std:c++20)
  set(behind ${strict} "/I${ROOT}/include" "/I${ROOT}/src" /c)
  set(output_flag "/Fo")
  set(object_suffix .obj)
endif()

# INCLUDE for MSVC, of the installation that the compiler stands in:
# <installation>/VC/Tools/MSVC/<version>/bin/Host<host>/<target>/cl.exe and
# <installation>/VC/Auxiliary/Build/vcvarsall.bat.
if(KIND STREQUAL "msvc" AND "$ENV{INCLUDE}" STREQUAL "")
  set(vc_directory "${CXX}")
  foreach(level RANGE 1 7)
    get_filename_component(vc_directory "${vc_directory}" DIRECTORY)
  endforeach()
  get_filename_component(target_directory "${CXX}" DIRECTORY)
  get_filename_component(target_name "${target_directory}" NAME)
  set(vcvarsall "${vc_directory}/Auxiliary/Build/vcvarsall.bat")
  if(EXISTS "${vcvarsall}")
    file(TO_NATIVE_PATH "${vcvarsall}" vcvarsall_native)
    file(TO_NATIVE_PATH "${WORK_DIR}/environment.bat" environment_script)
    file(WRITE "${WORK_DIR}/environment.bat"
      "@echo off\r\ncall \"${vcvarsall_native}\" ${target_name} >nul 2>&1\r\n"
      "echo INCLUDE=%INCLUDE%\r\n")
    execute_process(COMMAND cmd /c "${environment_script}"
      OUTPUT_VARIABLE environment ERROR_VARIABLE ignored RESULT_VARIABLE ignored)
    if(environment MATCHES "INCLUDE=([^\r\n]+)")
      set(ENV{INCLUDE} "${CMAKE_MATCH_1}")
      message(STATUS "INCLUDE was not set: taken from ${vcvarsall} ${target_name}")
    endif()
  endif()
endif()

# compile_one(<source> <name of the object>): sets `result`, `output` and,
# where an object was made, `digest`.
function(compile_one source name)
  set(object "${WORK_DIR}/${name}${object_suffix}")
  file(REMOVE "${object}")
  if(output_flag STREQUAL "-o")
    set(to -o "${name}${object_suffix}")
  else()
    set(to "/Fo${name}${object_suffix}")
  endif()
  execute_process(COMMAND "${CXX}" ${in_front} ${behind} "${source}" ${to}
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE standard_output ERROR_VARIABLE standard_error RESULT_VARIABLE status)
  set(digest "")
  if(status EQUAL 0 AND EXISTS "${object}")
    file(SHA256 "${object}" digest)
  elseif(status EQUAL 0)
    set(status "no object")
  endif()
  set(result "${status}" PARENT_SCOPE)
  set(output "${standard_output}${standard_error}" PARENT_SCOPE)
  set(digest "${digest}" PARENT_SCOPE)
endfunction()

# compile_all(<control> <source>...): a control (control or control_behind)
# and the given sources of the library (predicates, fp_environment), with
# the included file and the directory as they are now. Sets control_result,
# control_output and control_digest, and the same for each source.
macro(compile_all control)
  compile_one("${this_tree}/tests/forced_include/${control}.cpp" ${control})
  set(control_result "${result}")
  set(control_output "${output}")
  set(control_digest "${digest}")
  foreach(which ${ARGN})
    compile_one("${ROOT}/src/${which}.cpp" ${which})
    set(${which}_result "${result}")
    set(${which}_output "${output}")
    set(${which}_digest "${digest}")
  endforeach()
endmacro()

# chain_line(<header>): sets `chain`, the line with which a file of that
# name in the directory reads the header that it stands in front of. GCC and
# clang have a directive for it. MSVC has none: the file names the header by
# its full path, which the compiler is asked for (/showIncludes), and which
# for the library's own public header is the one of the tree.
function(chain_line header)
  if(NOT KIND STREQUAL "msvc")
    set(chain "#include_next <${header}>\n" PARENT_SCOPE)
    return()
  endif()
  if(header STREQUAL "shewchuk/predicates.h")
    set(chain "#include \"${ROOT}/include/${header}\"\n" PARENT_SCOPE)
    return()
  endif()
  file(WRITE "${WORK_DIR}/asks.cpp" "#include <${header}>\n")
  execute_process(COMMAND "${CXX}" /nologo ${flags} /std:c++20 /Zs /showIncludes "${WORK_DIR}/asks.cpp"
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE standard_output ERROR_VARIABLE standard_error RESULT_VARIABLE status)
  set(asked "${standard_output}${standard_error}")
  if(NOT asked MATCHES "Note: including file:[ ]*([^\r\n]+)")
    message(FATAL_ERROR "the compiler does not say which file <${header}> is (/showIncludes, "
      "${status}):\n${asked}")
  endif()
  file(TO_CMAKE_PATH "${CMAKE_MATCH_1}" path)
  set(chain "#include \"${path}\"\n" PARENT_SCOPE)
endfunction()

# --- The reference: an empty file in front -----------------------------------
string(REPLACE ";" " " shown_in_front "${in_front}")
string(REPLACE ";" " " shown_behind "${behind}")
message(STATUS "the tree whose sources are compiled: ${ROOT}")
message(STATUS "every compilation: ${CXX} ${shown_in_front} ${shown_behind} <source>")
file(WRITE "${forced}" "")
compile_all(control predicates fp_environment)
if(NOT predicates_result EQUAL 0 AND KIND MATCHES "^(msvc|clang-cl)$"
    AND predicates_output MATCHES "C1083|file not found" AND "$ENV{INCLUDE}" STREQUAL "")
  string(REGEX MATCH "[^\r\n]*(C1083|file not found)[^\r\n]*" first "${predicates_output}")
  message(STATUS "SKIPPED: this compiler does not find the headers of the standard library when "
    "it is run outside a build (${first}); the environment of this test has no INCLUDE. The "
    "rows for it are those of library.consumer_flags, which builds through the generator")
  return()
endif()
foreach(which control predicates fp_environment)
  if(NOT ${which}_result EQUAL 0)
    message(FATAL_ERROR "with an empty file included in front of it, ${which}.cpp does not "
      "compile (${${which}_result}):\n${${which}_output}")
  endif()
  set(reference_${which} "${${which}_digest}")
  message(STATUS "reference:   ${which}${object_suffix}=${${which}_digest}")
endforeach()
# The control of the "directory-..." rows.
compile_one("${this_tree}/tests/forced_include/control_behind.cpp" control_behind)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "with an empty file included in front of it, control_behind.cpp does not "
    "compile (${result}):\n${output}")
endif()
set(reference_control_behind "${digest}")
message(STATUS "reference:   control_behind${object_suffix}=${digest}")
# Kept, like the object of every row that is not this one, for whoever wants
# to read them (tools/forced_include_evidence.py does).
file(COPY "${WORK_DIR}/predicates${object_suffix}" DESTINATION "${WORK_DIR}/objects")
file(RENAME "${WORK_DIR}/objects/predicates${object_suffix}"
  "${WORK_DIR}/objects/reference${object_suffix}")

# --- The rows -----------------------------------------------------------------
set(failures 0)
set(rows_same 0)
set(rows_refused 0)
set(rows_left 0)
set(rows_ignored 0)
set(rows_not_run 0)
foreach(row IN LISTS rows)
  string(REGEX MATCH "^([^@]*)@([^@]*)@([^@]*)@([^@]*)(@([^@]*)(@(behind))?)?$" matched "${row}")
  if(NOT matched)
    message(FATAL_ERROR "a row of the table is not of four, five or six fields: ${row}")
  endif()
  set(name "${CMAKE_MATCH_1}")
  set(kind "${CMAKE_MATCH_2}")
  set(needs "${CMAKE_MATCH_3}")
  set(pragmas "${CMAKE_MATCH_4}")
  set(header "${CMAKE_MATCH_6}")
  set(where "${CMAKE_MATCH_8}")
  set(texts "")
  if(kind MATCHES "^([a-z-]+):(.*)$")
    set(kind "${CMAKE_MATCH_1}")
    string(REPLACE "||" ";" texts "${CMAKE_MATCH_2}")
  endif()
  string(REPLACE "|" "\n#pragma " contents "#pragma ${pragmas}\n")
  string(REPLACE "|" "; #pragma " shown "#pragma ${pragmas}")
  set(what "pragma")
  if(pragmas MATCHES "^define ")
    # No pragma: the macro that leaves the lines of src/pragma_state.h out.
    set(contents "#${pragmas}\n")
    set(shown "#${pragmas}")
    set(what "macro")
  endif()
  if(header STREQUAL "shewchuk/predicates.h")
    string(APPEND shown ", in a file ${header} of a directory in front of the project's own, "
      "behind the library's header, which that file reads first")
  elseif(header)
    string(APPEND shown ", in a file ${header} of a directory in front of the system's")
  endif()
  if(DEFINED ONLY AND NOT name MATCHES "${ONLY}")
    continue()
  endif()
  if(needs STREQUAL "contraction" AND NOT contraction_shows)
    message(STATUS "${name}: not run: this target has no fused multiply-add with the flags of "
      "the build ('${FLAGS}'), so a request to contract changes no object and the row could "
      "show nothing: ${shown}")
    math(EXPR rows_not_run "${rows_not_run} + 1")
    continue()
  elseif(needs STREQUAL "fma" AND NOT HAS_FMA)
    message(STATUS "${name}: not run: the build is not known to have a fused multiply-add "
      "with its flags ('${FLAGS}'; known for arm64, s390x and 32-bit Arm with VFPv4, and not "
      "asked for x86), and this row does not ask for one in its file: ${shown}")
    math(EXPR rows_not_run "${rows_not_run} + 1")
    continue()
  elseif(needs STREQUAL "x86" AND NOT is_x86)
    message(STATUS "${name}: not run: for x86 targets only: ${shown}")
    math(EXPR rows_not_run "${rows_not_run} + 1")
    continue()
  endif()

  # The file with the pragmas: the one that the flag includes, or one of the
  # directory, which then reads the header that it stands in front of (or
  # reads it first, where the row says "behind").
  set(control control)
  if(header)
    set(control control_behind)
    chain_line("${header}")
    file(WRITE "${forced}" "")
    if(where STREQUAL "behind")
      file(WRITE "${directory}/${header}" "${chain}${contents}")
    else()
      file(WRITE "${directory}/${header}" "${contents}${chain}")
    endif()
  else()
    file(WRITE "${forced}" "${contents}")
  endif()
  compile_all(${control} predicates fp_environment)
  if(header)
    file(REMOVE_RECURSE "${directory}")
    file(MAKE_DIRECTORY "${directory}")
  endif()
  set(row_reference_control "${reference_${control}}")
  # What became of the source of the predicates: same, another, refused
  # (stopped at one of the texts of the row) or stopped (elsewhere).
  set(named OFF)
  foreach(text IN LISTS texts)
    string(FIND "${predicates_output}" "${text}" position)
    if(NOT position EQUAL -1)
      set(named ON)
    endif()
  endforeach()
  if(predicates_result EQUAL 0 AND predicates_digest STREQUAL reference_predicates)
    set(outcome same)
  elseif(predicates_result EQUAL 0)
    set(outcome another)
    file(RENAME "${WORK_DIR}/predicates${object_suffix}"
      "${WORK_DIR}/objects/${name}${object_suffix}")
  elseif(named)
    set(outcome refused)
  else()
    set(outcome stopped)
  endif()
  string(REGEX MATCH "[^\r\n]*(error|Error)[^\r\n]*" first_error "${predicates_output}")
  string(REPLACE "${ROOT}/" "" first_error "${first_error}")
  set(wrong "")

  if(kind STREQUAL "left")
    if(outcome STREQUAL "same")
      message(STATUS "${name}: left: the reference object: ${shown}")
    elseif(outcome STREQUAL "another")
      message(STATUS "${name}: left: another object, as under the option of that meaning: ${shown}")
    else()
      message(STATUS "${name}: left: does not compile (${first_error}): ${shown}")
    endif()
    math(EXPR rows_left "${rows_left} + 1")
    continue()
  endif()

  if(outcome STREQUAL "refused" AND kind MATCHES "^(refused|same-or-refused|refused-or-ignored)$")
    message(STATUS "${name}: ok: refused, with what was found named (${first_error}): ${shown}")
    math(EXPR rows_refused "${rows_refused} + 1")
    continue()
  elseif(kind STREQUAL "refused-or-ignored" AND outcome STREQUAL "same"
      AND control_result EQUAL 0 AND control_digest STREQUAL row_reference_control
      AND fp_environment_result EQUAL 0
      AND fp_environment_digest STREQUAL reference_fp_environment)
    message(STATUS "${name}: ok: ignored: for this target the compiler does not act on the "
      "pragma (the control's object and both objects of the library are those without it): "
      "${shown}")
    math(EXPR rows_ignored "${rows_ignored} + 1")
    continue()
  elseif(outcome STREQUAL "stopped")
    set(wrong "src/predicates.cpp does not compile, and not at a message that names what was "
      "found:\n${predicates_output}")
  elseif(outcome STREQUAL "refused")
    set(wrong "src/predicates.cpp is refused (${first_error}) where the pragma must be taken back")
  elseif(kind MATCHES "^(refused|refused-or-ignored)$")
    set(wrong "NOT REFUSED. src/predicates.cpp compiles under this pragma")
    if(outcome STREQUAL "same" AND control_result EQUAL 0
        AND NOT control_digest STREQUAL row_reference_control)
      string(APPEND wrong ", to the object without it, and the control's object changed: the "
        "compiler acts on the pragma")
    endif()
    if(outcome STREQUAL "another")
      string(APPEND wrong ", to another object than without it")
    endif()
  else()
    # same, or same-or-refused and not refused: the control, then the bytes.
    set(not_acted_on OFF)
    if(NOT control_result EQUAL 0)
      set(wrong "the control does not compile with this file in front of it:\n${control_output}")
    elseif(control_digest STREQUAL row_reference_control AND kind STREQUAL "same-if-shown")
      message(STATUS "${name}:   not shown: the control's object did not change with the pragma")
    elseif(control_digest STREQUAL row_reference_control AND kind STREQUAL "same-or-ignored")
      # No failure by itself: the objects of the library are compared below,
      # and must be the reference objects too. (Not asked: that the compiler
      # says that it ignores the pragma. Emscripten's compiler, the one that
      # ignores it in the CI, prints nothing of the kind into what this
      # script reads, and the row failed there when it was asked.)
      set(not_acted_on ON)
    elseif(control_digest STREQUAL row_reference_control)
      set(wrong "THE CONTROL FAILED. The object of tests/forced_include/${control}.cpp is the "
        "one without the ${what}: the ${what} did not reach the compiler, or it changes nothing "
        "for this target with these flags, and the row says nothing about the library")
    else()
      message(STATUS "${name}:   ok: the control's object changed with the ${what}")
    endif()
    if(outcome STREQUAL "another")
      message(STATUS "${name}:   WRONG: not the reference object: predicates${object_suffix}=${predicates_digest}")
      if(wrong)
        string(APPEND wrong ". And: ")
      endif()
      if(what STREQUAL "macro")
        string(APPEND wrong "THE OBJECT OF src/predicates.cpp IS ANOTHER ONE WITHOUT THE LINES OF "
          "src/pragma_state.h, where no file in front of it left anything to put back. The lines "
          "change how the library is compiled: one of them sets what another one is there to "
          "take back (with a clang, \"#pragma float_control(precise, on)\" allows contraction "
          "within an expression, and the line for contraction has to stand behind it), and the "
          "reference objects of this test are then not what the project's options make")
      else()
        string(APPEND wrong "THE OBJECT OF src/predicates.cpp IS NOT THE ONE WITHOUT THE PRAGMA. "
          "The pragma state of the file in front reached the library: its code is no longer what "
          "the project's options make it, and the predicates may not be exact (issue #125)")
      endif()
    endif()
    if(NOT fp_environment_result EQUAL 0)
      if(wrong)
        string(APPEND wrong ". And: ")
      endif()
      string(APPEND wrong "src/fp_environment.cpp does not compile:\n${fp_environment_output}")
    elseif(NOT fp_environment_digest STREQUAL reference_fp_environment)
      message(STATUS "${name}:   WRONG: not the reference object: fp_environment${object_suffix}=${fp_environment_digest}")
      if(wrong)
        string(APPEND wrong ". And: ")
      endif()
      string(APPEND wrong "the object of src/fp_environment.cpp is not the one without the ${what}")
    endif()
    if(NOT wrong AND not_acted_on)
      message(STATUS "${name}: ok: ignored: for this target the compiler does not act on the "
        "pragma (the control's object and both objects of the library are those without it): "
        "${shown}")
      math(EXPR rows_ignored "${rows_ignored} + 1")
    elseif(NOT wrong)
      message(STATUS "${name}: ok: both objects of the library are those without the ${what}, "
        "byte for byte: ${shown}")
      math(EXPR rows_same "${rows_same} + 1")
    endif()
  endif()

  if(wrong)
    string(REPLACE ";" "" wrong "${wrong}")
    message(STATUS "${name}: WRONG: ${shown}")
    if(header)
      message(SEND_ERROR "${name} (${shown}): ${wrong}")
    else()
      message(SEND_ERROR "${name} (${shown} in a file included in front of the source): ${wrong}")
    endif()
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

if(failures EQUAL 0)
  message(STATUS "the pragma state of a file read in front of the library's code does not "
    "reach the library: under ${rows_same} such files both objects are those without the file, "
    "byte for byte, while the control's object changed; ${rows_refused} are refused, with what "
    "was found named; ${rows_ignored} are pragmas that the compiler does not act on for this "
    "target; ${rows_left} that ask for stricter semantics are left as they are; "
    "${rows_not_run} rows were not run")
else()
  message(STATUS "${failures} rows are not as they must be")
endif()
