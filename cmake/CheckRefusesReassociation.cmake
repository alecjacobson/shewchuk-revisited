# cmake -DCXX=<C++ compiler> -DFLAGS=<the build's C++ flags> -DSTRICT=<the project's options>
#       -DKIND=<gnu|msvc|clang-cl> -DCOMPILER_ID=<CMake's id of the compiler>
#       -DCOMPILER_VERSION=<its version> -DPROCESSOR=<the target's processor>
#       -DROOT=<project source dir> -DWORK_DIR=<scratch directory> [-DSYSROOT=<macOS SDK>]
#       -P CheckRefusesReassociation.cmake
#
# The library must refuse to compile when the compiler may reassociate, in
# every spelling of that permission that stands BEHIND the project's options,
# where their -fno-fast-math does not undo it. Under reassociation the
# library returns wrong signs for finite inputs (66,345 of the 920,000 cases
# of the quick corpus; docs/building.md, "Options behind the project's own").
# cmake/CheckRefusesFastMath.cmake requires -ffast-math and -Ofast to be
# refused without the project's options; this script requires the spellings
# that are not __FAST_MATH__.
#
# How a compiler shows reassociation:
#   GCC     by the macro __ASSOCIATIVE_MATH__, which the source refuses with
#           an #error;
#   clang   by no macro (for an Arm target, some spellings define
#           __ARM_FP_FAST). The source has a pragma that clang makes an error
#           exactly when reassociation, or another of the unsafe math
#           optimizations, is on: float_control(except, on), between a push
#           and a pop, so that it changes nothing where it is accepted. An
#           error, not a warning: -w does not silence it, and it is not lost
#           where the source is read as a system header. Two rows require
#           both.
# The script asks the compiler which of the two it has, with a probe of its
# own that does not read the source. A compiler that has neither (clang for
# a target where it ignores that pragma) gets every row reported and none
# required. A compiler that is known to have one must have it: the test
# fails if the probe does not find it there, so that "passed" on such a
# compiler says that reassociation is refused.
#
# Three lists of command lines (cmake/RefusalRows.cmake says how a row is
# written and how it is run):
#   refused    the compiler must stop at one of the library's guards. One
#              spelling is refused in front of the project's options as
#              well: clang's -Xclang -mreassociate is an option of the
#              compiler proper, which the driver's -fno-fast-math does not
#              take back wherever it stands;
#   controls   the same translation unit must compile: with the project's
#              options alone, with each spelling that is an option of the
#              driver IN FRONT of them (where a consumer's flags are in the
#              project's build), also the other unsafe math optimizations
#              that clang's error refuses behind them, with
#              -fassociative-math alone (which no compiler acts on without
#              the two options that go with it), and with a spelling given
#              and taken back behind them;
#   reported   printed, and never fails the test: the other unsafe math
#              optimizations, which change no sign (clang's error cannot tell
#              them from reassociation and refuses them too; GCC shows
#              -freciprocal-math by a macro that is refused, and
#              -fno-signed-zeros by one that is not), and contraction, which
#              no compiler shows and the library cannot refuse.
#
# Prints a line starting with "SKIPPED:" and exits successfully for a kind of
# compiler it has no options for; the test that runs this script declares
# that line as its skip marker.

include("${CMAKE_CURRENT_LIST_DIR}/RefusalRows.cmake")

set(fast_math_error "the predicates are not exact under fast-math style floating-point flags")
set(float_control_error "'#pragma float_control(except, on)' is illegal when precise is disabled")
set(either "${fast_math_error}||${float_control_error}")
set(REFUSAL_CONSEQUENCE "in such a build the library returns wrong signs for finite inputs")

if(NOT KIND STREQUAL "gnu")
  message(STATUS "SKIPPED: this test has no options for a compiler of kind '${KIND}'. MSVC "
    "reassociates under /fp:fast only, which library.refuses_fast_math covers. clang-cl, and a "
    "compiler the project does not know, are not tried")
  return()
endif()

shewchuk_refusal_setup()

set(trio "-fassociative-math -fno-signed-zeros -fno-trapping-math")
separate_arguments(trio_list NATIVE_COMMAND "${trio}")

# How this compiler shows reassociation: two probes, compiled with the three
# options that switch it on behind the project's own.
set(macro_probe "${WORK_DIR}/associative_math_macro.cpp")
file(WRITE "${macro_probe}"
  "#if defined(__ASSOCIATIVE_MATH__)\n"
  "#error \"this compiler defines __ASSOCIATIVE_MATH__\"\n"
  "#endif\n")
execute_process(COMMAND "${CXX}" ${refusal_flags} ${refusal_strict} ${trio_list}
    ${refusal_syntax_only} "${macro_probe}"
  OUTPUT_VARIABLE probe_output ERROR_VARIABLE probe_errors RESULT_VARIABLE probe_result)
set(has_macro OFF)
if("${probe_output}${probe_errors}" MATCHES "this compiler defines __ASSOCIATIVE_MATH__")
  set(has_macro ON)
endif()
set(pragma_probe "${WORK_DIR}/float_control.cpp")
file(WRITE "${pragma_probe}"
  "#pragma float_control(push)\n"
  "#pragma float_control(except, on)\n"
  "#pragma float_control(pop)\n")
execute_process(COMMAND "${CXX}" ${refusal_flags} ${refusal_strict} ${trio_list}
    ${refusal_syntax_only} "${pragma_probe}"
  OUTPUT_VARIABLE probe_output ERROR_VARIABLE probe_errors RESULT_VARIABLE probe_result)
set(has_pragma_error OFF)
string(FIND "${probe_output}${probe_errors}" "${float_control_error}" position)
if(NOT position EQUAL -1)
  set(has_pragma_error ON)
endif()

# What is known. GCC 13.3 to 16.2 define the macro. clang 18.1, 21.1 and
# 22.1 and Apple clang 21 have the error for x86-64, 32-bit x86 and arm64
# (Apple clang 17 is the first that is built from a clang of 18 or newer).
set(must_see OFF)
if(COMPILER_ID STREQUAL "GNU" AND NOT COMPILER_VERSION VERSION_LESS 13)
  set(must_see ON)
elseif(((COMPILER_ID STREQUAL "Clang" AND NOT COMPILER_VERSION VERSION_LESS 18)
      OR (COMPILER_ID STREQUAL "AppleClang" AND NOT COMPILER_VERSION VERSION_LESS 17))
    AND "${PROCESSOR}" MATCHES "^(x86_64|AMD64|amd64|i[3-6]86|x86|aarch64|arm64|ARM64)$")
  set(must_see ON)
endif()

set(refused
  "{strict} ${trio}=>${either}"
  "{strict} -funsafe-math-optimizations=>${either}"
  # -ffast-math with a part of it taken back: no longer __FAST_MATH__, and
  # reassociation is still on.
  "{strict} -ffast-math -fno-finite-math-only=>${either}"
  "${trio}=>${either}"
  # Not lost the two ways in which a diagnostic is lost.
  "{system-header} {strict} ${trio}=>${either}"
  "{strict} ${trio} -w=>${either}")
set(controls
  "{strict}"
  "${trio} {strict}"
  "-funsafe-math-optimizations {strict}"
  "-ffast-math {strict}"
  "-ffast-math -fno-finite-math-only {strict}"
  # The other unsafe math optimizations, which clang's error refuses behind
  # the project's options: in front of them they are undone like the rest.
  "-fno-signed-zeros {strict}"
  "-freciprocal-math {strict}"
  "{strict} -fassociative-math"
  "{strict} -funsafe-math-optimizations -fno-fast-math"
  "{system-header} {strict}")
set(reported
  "{strict} -fno-signed-zeros=>${either}"
  "{strict} -freciprocal-math=>${either}"
  "{strict} -ffp-contract=fast=>${either}"
  "{strict} -ffp-contract=on=>${either}")
# clang's own spellings, where the compiler takes them: refused behind the
# project's options, and a control in front of them.
foreach(options IN ITEMS "-ffp-model=fast" "-ffast-math -fhonor-nans -fhonor-infinities")
  separate_arguments(options_list NATIVE_COMMAND "${options}")
  shewchuk_refusal_takes(takes ${options_list})
  if(takes)
    list(APPEND refused "{strict} ${options}=>${either}")
    list(APPEND controls "${options} {strict}")
  else()
    message(STATUS "this compiler does not take ${options}")
  endif()
endforeach()
# An option of the compiler proper: the driver's -fno-fast-math does not take
# it back, so it is reassociation in front of the project's options too.
shewchuk_refusal_takes(takes -Xclang -mreassociate)
if(takes)
  list(APPEND refused
    "{strict} -Xclang -mreassociate=>${either}"
    "-Xclang -mreassociate {strict}=>${either}")
else()
  message(STATUS "this compiler does not take -Xclang -mreassociate")
endif()
shewchuk_refusal_takes(takes -fapprox-func)
if(takes)
  list(APPEND reported "{strict} -fapprox-func=>${either}")
  list(APPEND controls "-fapprox-func {strict}")
endif()

if(has_macro)
  message(STATUS "this compiler shows reassociation by the macro __ASSOCIATIVE_MATH__")
elseif(has_pragma_error)
  message(STATUS "this compiler shows reassociation by no macro, and by an error of its pragma "
    "float_control(except, on)")
else()
  message(STATUS "this compiler shows reassociation neither by a macro nor by an error of a "
    "float_control pragma: the library cannot see it, and every row is reported")
  list(APPEND reported ${refused})
  set(refused "")
  if(must_see)
    message(SEND_ERROR
      "${COMPILER_ID} ${COMPILER_VERSION} for ${PROCESSOR} is known to show reassociation, and "
      "neither probe found how: without that this test requires nothing")
    math(EXPR REFUSAL_FAILURES "${REFUSAL_FAILURES} + 1")
  endif()
endif()

shewchuk_refusal_rows(controls refused reported)

if(REFUSAL_FAILURES EQUAL 0)
  if(has_macro OR has_pragma_error)
    message(STATUS "the library refuses to compile where the compiler may reassociate, as it "
      "must, and compiles where the project's options come last. NOT refused, in "
      "${REFUSAL_UNDETECTED} rows above: contraction, which no compiler shows, and with GCC "
      "-fno-signed-zeros, which changes no sign (docs/building.md, \"What the guards cannot "
      "see\")")
  else()
    message(STATUS "the library compiles where the project's options come last. NOT refused "
      "with this compiler, in ${REFUSAL_UNDETECTED} rows above: reassociation, which it does "
      "not show (docs/building.md, \"What the guards cannot see\")")
  endif()
endif()
