# cmake -DCXX=<C++ compiler> -DFLAGS=<the build's C++ flags> -DKIND=<gnu|msvc|clang-cl>
#       -DROOT=<project source dir> [-DSYSROOT=<macOS SDK>] -P CheckRefusesFastMath.cmake
#
# The library must refuse to compile under fast-math style flags: they let the
# compiler reassociate and contract, and the error-free transformations the
# predicates are built from no longer hold. The project's own build cannot get
# there (its strict flags come last on the command line and undo fast-math), so
# this is about src/predicates.cpp compiled WITHOUT those flags: copied into
# another build system, or built by a CMake target that does not link
# shewchuk_strict_fp. This script compiles the source that way, with the
# build's flags plus one fast-math flag, and fails unless the compiler stops
# at the library's #error.
#
# Two lists of flags per kind of compiler (cmake/StrictFloatingPoint.cmake):
#   required   the compiler must stop at the #error;
#   reported   flags of the same family for which some compilers define no
#              macro. What happens is printed and never fails the test: a row
#              "NOT refused" is a configuration docs/building.md lists as
#              unsupported and undetected.
# Each entry is "<flags>=><part of the expected #error message>"; where the
# guard that stops the compiler depends on the compiler, the messages of
# both, separated by "||".
#
# Prints a line starting with "SKIPPED:" and exits successfully for a kind of
# compiler it has no flags for; the test that runs this script declares that
# line as its skip marker.

set(fast_math_error "the predicates are not exact under fast-math style floating-point flags")
set(contract_error "the predicates are not exact when the compiler may contract")
set(float_control_error "'#pragma float_control(except, on)' is illegal when precise is disabled")

if(KIND STREQUAL "gnu")
  # -Wno-error, behind every other flag: this test is about the #error, and a
  # warning that the build's flags turn into an error would stop the compiler
  # somewhere else. clang 19 and newer warn that -Ofast is deprecated, so
  # with -Werror in the build's flags the driver rejected that row before the
  # source was read. The third required row keeps that case tested in builds
  # whose flags have no -Werror.
  set(syntax_only -std=c++20 -fsyntax-only -Wno-error)
  set(include_flag "-I")
  set(required
    "-ffast-math=>${fast_math_error}"
    "-Ofast=>${fast_math_error}"
    "-Werror -Ofast=>${fast_math_error}")
  # The first three: GCC shows them by a macro; clang, which has none, by
  # the error of the float_control pragma in the source
  # (cmake/CheckRefusesReassociation.cmake requires that, behind the
  # project's options).
  set(reported
    "-funsafe-math-optimizations=>${fast_math_error}||${float_control_error}"
    "-fassociative-math -fno-signed-zeros -fno-trapping-math=>${fast_math_error}||${float_control_error}"
    "-freciprocal-math=>${fast_math_error}||${float_control_error}"
    "-ffp-contract=fast=>${contract_error}")
elseif(KIND STREQUAL "msvc")
  set(syntax_only /nologo /std:c++20 /Zs)
  set(include_flag "/I")
  # /fp:contract goes with /fp:precise only: the compiler itself rejects it
  # next to /fp:strict, which the build's flags may contain.
  set(required
    "/fp:fast=>${fast_math_error}"
    "/fp:precise /fp:contract=>${contract_error}")
  # /fp:contract is a switch of its own: the project's /fp:precise behind it
  # does not take it back, so this row is expected to read "refused" too.
  set(reported
    "/fp:precise /fp:contract /fp:precise=>${contract_error}")
elseif(KIND STREQUAL "clang-cl")
  set(syntax_only /nologo /std:c++20 /Zs)
  set(include_flag "/I")
  set(required
    "/clang:-ffast-math=>${fast_math_error}")
  set(reported
    "/fp:fast=>${fast_math_error}"
    "/fp:precise=>${contract_error}"
    "/clang:-ffp-contract=fast=>${contract_error}")
else()
  message(STATUS "SKIPPED: no fast-math flags are known for a compiler of kind '${KIND}'")
  return()
endif()

separate_arguments(flags NATIVE_COMMAND "${FLAGS}")
if(SYSROOT)
  list(APPEND flags -isysroot "${SYSROOT}")
endif()
set(SOURCE "${ROOT}/src/predicates.cpp")

# Compiles the source with one more set of flags. Sets `outcome` to "refused"
# (stopped at an expected message), "compiled" or "failed" (stopped elsewhere).
function(try_flags entry)
  string(REGEX REPLACE "=>.*$" "" extra "${entry}")
  string(REGEX REPLACE "^.*=>" "" expected "${entry}")
  string(REPLACE "||" ";" alternatives "${expected}")
  separate_arguments(extra_list NATIVE_COMMAND "${extra}")
  execute_process(
    COMMAND "${CXX}" ${flags} ${extra_list} ${syntax_only}
      "${include_flag}${ROOT}/include" "${include_flag}${ROOT}/src" "${SOURCE}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  set(position -1)
  foreach(alternative IN LISTS alternatives)
    if(position EQUAL -1)
      string(FIND "${output}${errors}" "${alternative}" position)
    endif()
  endforeach()
  if(result EQUAL 0)
    set(outcome compiled PARENT_SCOPE)
  elseif(position EQUAL -1)
    set(outcome failed PARENT_SCOPE)
  else()
    set(outcome refused PARENT_SCOPE)
  endif()
  set(flags_tried "${extra}" PARENT_SCOPE)
  set(compiler_output "${output}${errors}" PARENT_SCOPE)
endfunction()

set(failures 0)
foreach(entry IN LISTS required)
  try_flags("${entry}")
  if(outcome STREQUAL "refused")
    message(STATUS "refused, as it must be:  ${flags_tried}")
  elseif(outcome STREQUAL "compiled")
    message(STATUS "NOT REFUSED:             ${flags_tried}")
    message(SEND_ERROR
      "${SOURCE} compiled with '${flags_tried}' and without the project's strict flags: the "
      "#error guard did not stop the compiler, and the predicates are not exact in such a build")
    math(EXPR failures "${failures} + 1")
  else()
    message(STATUS "FAILED ELSEWHERE:        ${flags_tried}")
    message(SEND_ERROR
      "the compilation with '${flags_tried}' failed, but not at the #error guard:\n"
      "${compiler_output}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

foreach(entry IN LISTS reported)
  try_flags("${entry}")
  if(outcome STREQUAL "refused")
    message(STATUS "refused (reported only): ${flags_tried}")
  elseif(outcome STREQUAL "compiled")
    message(STATUS "NOT refused, undetected: ${flags_tried}")
  else()
    message(STATUS "fails elsewhere:         ${flags_tried}")
  endif()
endforeach()

if(failures EQUAL 0)
  message(STATUS "the library refuses to compile under fast-math flags, as it must")
endif()
