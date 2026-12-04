# cmake -DCXX=<C++ compiler> -DFLAGS=<the build's C++ flags> -DSTRICT=<the project's options>
#       -DKIND=<gnu|msvc|clang-cl> -DCOMPILER_ID=<CMake's id of the compiler>
#       -DCOMPILER_VERSION=<its version> -DROOT=<project source dir>
#       -DWORK_DIR=<scratch directory> [-DSYSROOT=<macOS SDK>] [-DGUARD_ONLY=ON]
#       -P CheckRefusesFiniteMath.cmake
#
# The library must refuse to compile when the compiler has been told that no
# value is a NaN or an infinity (-ffinite-math-only; clang's -fno-honor-nans
# and -fno-honor-infinities, each of which can be given alone). The contract
# for coordinates that are not finite rests on comparisons that are false for
# a NaN, and a compiler that may assume there is none removes them.
#
# cmake/CheckRefusesFastMath.cmake is about the source compiled WITHOUT the
# project's options. This script is about an option that stands BEHIND them,
# where the project's -fno-fast-math does not undo it: flags appended behind
# a target's own, a compiler wrapper, the source copied into a build that has
# the project's options and then one more. -ffast-math in that place defines
# __FAST_MATH__ and was always refused; -ffinite-math-only alone was not.
#
# Three lists of command lines (cmake/RefusalRows.cmake says how a row is
# written and how it is run):
#   refused    the compiler must stop at the library's guard. Also with the
#              source read as a system header and with -w: an #error is not
#              a warning, and is not lost there;
#   controls   the same translation unit must compile. With the project's
#              options alone, and with the option IN FRONT of them, which is
#              where a consumer's flags are in the project's build;
#   reported   printed, and never fails the test: what the library is known
#              not to refuse (docs/building.md, "What the guards cannot see").
# clang's two options given alone define no macro. The library refuses them
# through a diagnostic of clang's (the comment next to the guard in
# src/predicates.cpp), which exists from clang 18 on and which two things
# switch off: -w on the command line, and the source read as a system header.
# So the rows for one option alone are
#   required   where the compiler has the diagnostic (asked the way the guard
#              asks) and the build's flags have no -w;
#   reported   otherwise, and for the two ways of losing it (but see the
#              next paragraph).
# A clang of a version that is known to have the diagnostic must have it:
# the test fails if the probe does not find it there, so that "passed" on
# such a compiler says that one option alone is refused.
#
# For a Windows target with the MSVC environment clang has one thing more:
# it defines _M_FP_FAST under each of its two options (and under the options
# of reassociation and their relatives), and the guard has an #error for that
# macro in front of the two lines of the diagnostic. So there one option
# alone stops at that #error, also with -w and as a system header, and the
# rows for one option alone take either message. The script asks the
# compiler whether it defines the macro under each of the two options. Where
# it does, the rows for the two ways of losing the diagnostic are REQUIRED,
# at the message of that #error and no other: nothing else in the guard
# stops them, so they are the rows that hold that #error with a clang. A
# compiler that names MSVC's floating-point model for its target at all
# (_M_FP_PRECISE with the project's options) must name it _M_FP_FAST under
# each of the two options: the test fails if it does not, so that "passed"
# for such a target says that those rows were required. -ffinite-math-only
# must stop at its own message there as everywhere: the guard tests
# __FINITE_MATH_ONLY__ in front of _M_FP_FAST. No leg of the CI builds for
# that target with a GCC-style command line (clang++ on Windows), so a
# second test runs this script for it with GUARD_ONLY=ON
# (cmake/RefusalRows.cmake): on the lines of the guard alone, which need no
# header of the target.
#
# What the other options of the fast-math family do in that place is not this
# test's: cmake/CheckRefusesReassociation.cmake has reassociation, and the
# scan of tests/build_flags measures all of them (docs/building.md).
#
# Prints a line starting with "SKIPPED:" and exits successfully for a kind of
# compiler that has no such option; the test that runs this script declares
# that line as its skip marker.

include("${CMAKE_CURRENT_LIST_DIR}/RefusalRows.cmake")

set(finite_error "the predicates lose their contract for a NaN or infinite coordinate")
set(nan_error "use of NaN is undefined behavior due to the currently enabled floating-point options")
set(infinity_error
  "use of infinity is undefined behavior due to the currently enabled floating-point options")
# A part of the guard's #error for _M_FP_FAST, and of no other message.
set(m_fp_fast_error "(_M_FP_FAST is defined)")
set(REFUSAL_CONSEQUENCE
  "in such a build the library does not keep its contract for coordinates that are not finite")

if(NOT KIND STREQUAL "gnu")
  message(STATUS "SKIPPED: this test has no options for a compiler of kind '${KIND}'. MSVC has "
    "none that says \"no value is a NaN or an infinity\" by itself: it is a part of /fp:fast, "
    "which library.refuses_fast_math covers. clang-cl, and a compiler the project does not "
    "know, are not tried")
  return()
endif()

shewchuk_refusal_setup()
if(REFUSAL_SKIPPED)
  return()
endif()

# What this compiler has. clang's two options: asked with an empty file.
shewchuk_refusal_takes(has_honor_options -fno-honor-nans -fno-honor-infinities)
# The diagnostic the library's guard uses for them: asked the way the guard
# asks.
set(probe "${WORK_DIR}/has_warning.cpp")
file(WRITE "${probe}"
  "#if defined(__clang__) && defined(__has_warning)\n"
  "#if __has_warning(\"-Wnan-infinity-disabled\")\n"
  "#error \"this compiler has -Wnan-infinity-disabled\"\n"
  "#endif\n"
  "#endif\n")
execute_process(COMMAND "${CXX}" ${refusal_flags} ${refusal_syntax_only} "${probe}"
  OUTPUT_VARIABLE probe_output ERROR_VARIABLE probe_errors RESULT_VARIABLE probe_result)
set(has_diagnostic OFF)
if("${probe_output}${probe_errors}" MATCHES "this compiler has -Wnan-infinity-disabled")
  set(has_diagnostic ON)
endif()
# The versions that are known to have it: clang 18.1, 21.1 and 22.1 and Apple
# clang 21 were measured; Apple clang 17 is the first that is built from a
# clang of 18 or newer.
set(must_have_diagnostic OFF)
if((COMPILER_ID STREQUAL "Clang" AND NOT COMPILER_VERSION VERSION_LESS 18)
    OR (COMPILER_ID STREQUAL "AppleClang" AND NOT COMPILER_VERSION VERSION_LESS 17))
  set(must_have_diagnostic ON)
endif()
# -w switches every warning off, also one that a pragma has made an error.
list(FIND refusal_flags "-w" position_of_w)
set(silenced OFF)
if(NOT position_of_w EQUAL -1)
  set(silenced ON)
endif()
# Whether the compiler defines a macro with the build's flags, the project's
# options and the given options behind them: asked with a file of its own
# that does not read the source.
function(compiler_defines out macro)
  set(macro_probe "${WORK_DIR}/defines${macro}.cpp")
  file(WRITE "${macro_probe}"
    "#if defined(${macro})\n"
    "#error \"this compiler defines ${macro}\"\n"
    "#endif\n")
  execute_process(COMMAND "${CXX}" ${refusal_flags} ${refusal_strict} ${ARGN}
      ${refusal_syntax_only} "${macro_probe}"
    OUTPUT_VARIABLE macro_output ERROR_VARIABLE macro_errors RESULT_VARIABLE macro_result)
  if("${macro_output}${macro_errors}" MATCHES "this compiler defines ${macro}")
    set(${out} ON PARENT_SCOPE)
  else()
    set(${out} OFF PARENT_SCOPE)
  endif()
endfunction()

set(refused
  "{strict} -ffinite-math-only=>${finite_error}"
  "-ffinite-math-only=>${finite_error}"
  # Not lost the two ways in which a diagnostic is lost: the refusal is an
  # #error, and not a warning that something has made an error.
  "{system-header} {strict} -ffinite-math-only=>${finite_error}"
  "{strict} -ffinite-math-only -w=>${finite_error}")
set(controls
  "{strict}"
  "-ffinite-math-only {strict}"
  "{system-header} {strict}")
set(reported "")
set(single_required OFF)
set(error_for_single OFF)
if(has_honor_options)
  message(STATUS "this compiler has -fno-honor-nans and -fno-honor-infinities")
  list(APPEND refused
    "{strict} -fno-honor-nans -fno-honor-infinities=>${finite_error}")
  list(APPEND controls
    "-fno-honor-nans -fno-honor-infinities {strict}"
    "{strict} -fno-honor-nans -fhonor-nans -fno-honor-infinities -fhonor-infinities")
  # One option alone: clang's diagnostic, or for a Windows target the #error
  # for _M_FP_FAST, which stands in front of it.
  set(single
    "{strict} -fno-honor-nans=>${nan_error}||${m_fp_fast_error}"
    "{strict} -fno-honor-infinities=>${infinity_error}||${m_fp_fast_error}"
    # __FINITE_MATH_ONLY__ is 0 again, and one of the two assumptions is left.
    "{strict} -ffinite-math-only -fhonor-nans=>${infinity_error}||${m_fp_fast_error}"
    "{strict} -ffinite-math-only -fhonor-infinities=>${nan_error}||${m_fp_fast_error}")
  if(has_diagnostic AND NOT silenced)
    message(STATUS "and the diagnostic -Wnan-infinity-disabled: each of the two is refused alone")
    list(APPEND refused ${single})
    set(single_required ON)
  elseif(has_diagnostic)
    message(STATUS "and the diagnostic -Wnan-infinity-disabled, which the -w in the build's "
      "flags switches off: with these flags the library cannot see one of the two given alone")
    list(APPEND reported ${single})
  else()
    message(STATUS "and no diagnostic -Wnan-infinity-disabled: the library cannot see one of "
      "the two given alone")
    list(APPEND reported ${single})
    if(must_have_diagnostic)
      message(SEND_ERROR
        "${COMPILER_ID} ${COMPILER_VERSION} is known to have the diagnostic "
        "-Wnan-infinity-disabled, and the probe did not find it: without it this test requires "
        "nothing for one of the two options given alone")
      math(EXPR REFUSAL_FAILURES "${REFUSAL_FAILURES} + 1")
    endif()
  endif()
  # The two ways in which the diagnostic is lost where the compiler has it:
  # reported. Not where the compiler defines _M_FP_FAST under each of the two
  # options (a Windows target with the MSVC environment): the guard's #error
  # for that macro stands in front of the diagnostic, an #error is not lost
  # in either way, and nothing else stops these rows. Required there, at
  # that message.
  compiler_defines(names_the_model _M_FP_PRECISE)
  compiler_defines(fast_under_no_nans _M_FP_FAST -fno-honor-nans)
  compiler_defines(fast_under_no_infinities _M_FP_FAST -fno-honor-infinities)
  if(fast_under_no_nans AND fast_under_no_infinities)
    set(error_for_single ON)
    message(STATUS "and it defines _M_FP_FAST under each of the two: the guard's #error for that "
      "macro must stop one of them alone where the diagnostic is lost, with -w and with the "
      "source read as a system header")
    list(APPEND refused
      "{strict} -fno-honor-nans -w=>${m_fp_fast_error}"
      "{strict} -fno-honor-infinities -w=>${m_fp_fast_error}"
      "{system-header} {strict} -fno-honor-nans=>${m_fp_fast_error}"
      "{system-header} {strict} -fno-honor-infinities=>${m_fp_fast_error}")
  else()
    list(APPEND reported
      "{strict} -fno-honor-nans -w=>${nan_error}||${m_fp_fast_error}"
      "{strict} -fno-honor-infinities -w=>${infinity_error}||${m_fp_fast_error}"
      "{system-header} {strict} -fno-honor-nans=>${nan_error}||${m_fp_fast_error}"
      "{system-header} {strict} -fno-honor-infinities=>${infinity_error}||${m_fp_fast_error}")
    if(names_the_model)
      message(SEND_ERROR
        "this compiler names MSVC's floating-point model for its target (it defines "
        "_M_FP_PRECISE with the project's options), and it does not define _M_FP_FAST under "
        "each of -fno-honor-nans and -fno-honor-infinities behind them (the first: "
        "${fast_under_no_nans}, the second: ${fast_under_no_infinities}): the guard's #error "
        "for _M_FP_FAST does not stop one of the two alone there, and this test requires "
        "nothing for it with -w or with the source read as a system header")
      math(EXPR REFUSAL_FAILURES "${REFUSAL_FAILURES} + 1")
    endif()
  endif()
else()
  message(STATUS "this compiler has no -fno-honor-nans and -fno-honor-infinities")
endif()

shewchuk_refusal_rows(controls refused reported)

if(REFUSAL_FAILURES EQUAL 0)
  if(NOT has_honor_options)
    message(STATUS "the library refuses to compile under -ffinite-math-only, as it must, and "
      "compiles where the project's options come last. This compiler has no option for one of "
      "the two assumptions alone")
  elseif(single_required AND error_for_single)
    message(STATUS "the library refuses to compile where the compiler may assume that no value "
      "is a NaN or an infinity, as it must, also under one of clang's two options given alone, "
      "and there also with -w and with the source read as a system header (for this target the "
      "#error for _M_FP_FAST stops them), and compiles where the project's options come last")
  elseif(single_required)
    message(STATUS "the library refuses to compile where the compiler may assume that no value "
      "is a NaN or an infinity, as it must, also under one of clang's two options given alone, "
      "and compiles where the project's options come last. NOT refused, in ${REFUSAL_UNDETECTED} "
      "rows above: one of the two options alone with -w, or with the source read as a system "
      "header (docs/building.md, \"What the guards cannot see\")")
  else()
    message(STATUS "the library refuses to compile under -ffinite-math-only and under clang's "
      "two options together, as it must, and compiles where the project's options come last. "
      "NOT refused with this compiler and these flags, in ${REFUSAL_UNDETECTED} rows above: one "
      "of clang's two options given alone (docs/building.md, \"What the guards cannot see\")")
  endif()
endif()
