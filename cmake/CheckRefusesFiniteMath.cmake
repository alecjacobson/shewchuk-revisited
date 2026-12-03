# cmake -DCXX=<C++ compiler> -DFLAGS=<the build's C++ flags> -DSTRICT=<the project's options>
#       -DKIND=<gnu|msvc|clang-cl> -DROOT=<project source dir> -DWORK_DIR=<scratch directory>
#       [-DSYSROOT=<macOS SDK>] -P CheckRefusesFiniteMath.cmake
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
# Three lists of command lines; {strict} stands for the project's options, as
# the configuration gave them to this script:
#   refused    the compiler must stop at the library's guard. An entry is
#              "<options>=><part of the expected message>";
#   compiles   CONTROLS: the same translation unit must compile. With the
#              project's options alone, and with the option IN FRONT of them,
#              which is where a consumer's flags are in the project's build;
#   probed     clang's two options given alone define no macro. The library
#              refuses them through a diagnostic of clang's (the comment next
#              to the guard in src/predicates.cpp). The script asks the
#              compiler whether it has that diagnostic, the way the guard
#              asks: if so these rows are required to be refused, and if not
#              they are printed as "NOT refused" and do not fail the test.
# What the other options of the fast-math family do in that place is not this
# test's: the scan of tests/build_flags measures it (docs/building.md).
#
# Prints a line starting with "SKIPPED:" and exits successfully for a kind of
# compiler that has no such option; the test that runs this script declares
# that line as its skip marker.

# A quoted argument of if() is a string and never the name of a variable
# (the default of a script only from CMake 4 on).
cmake_policy(SET CMP0054 NEW)

set(finite_error "the predicates lose their contract for a NaN or infinite coordinate")
set(nan_error "use of NaN is undefined behavior due to the currently enabled floating-point options")
set(infinity_error
  "use of infinity is undefined behavior due to the currently enabled floating-point options")

if(NOT KIND STREQUAL "gnu")
  message(STATUS "SKIPPED: this test has no options for a compiler of kind '${KIND}'. MSVC has "
    "none that says \"no value is a NaN or an infinity\" by itself: it is a part of /fp:fast, "
    "which library.refuses_fast_math covers. clang-cl, and a compiler the project does not "
    "know, are not tried")
  return()
endif()

separate_arguments(flags NATIVE_COMMAND "${FLAGS}")
separate_arguments(strict NATIVE_COMMAND "${STRICT}")
if(SYSROOT)
  list(APPEND flags -isysroot "${SYSROOT}")
endif()
if(NOT strict)
  message(FATAL_ERROR "no options of the project were given (-DSTRICT=...): this test is about "
    "options behind them")
endif()
file(MAKE_DIRECTORY "${WORK_DIR}")
set(empty "${WORK_DIR}/empty.cpp")
file(WRITE "${empty}" "")

# -Wno-error, behind every other flag, for the reason given in
# CheckRefusesFastMath.cmake: a warning that the build's flags turn into an
# error must not stop the compiler somewhere else. (It does not undo the
# error that the library's guard asks for with a pragma: the rows for one of
# clang's two options alone would not be refused if it did.)
set(syntax_only -std=c++20 -fsyntax-only -Wno-error)
set(SOURCE "${ROOT}/src/predicates.cpp")

# What this compiler has. clang's two options: asked with an empty file.
execute_process(COMMAND "${CXX}" ${flags} -fno-honor-nans -fno-honor-infinities ${syntax_only}
    "${empty}"
  OUTPUT_VARIABLE ignored ERROR_VARIABLE ignored RESULT_VARIABLE honor_result)
# The diagnostic the library's guard uses for them: asked the way the guard
# asks.
set(probe "${WORK_DIR}/has_warning.cpp")
file(WRITE "${probe}"
  "#if defined(__clang__) && defined(__has_warning)\n"
  "#if __has_warning(\"-Wnan-infinity-disabled\")\n"
  "#error \"this compiler has -Wnan-infinity-disabled\"\n"
  "#endif\n"
  "#endif\n")
execute_process(COMMAND "${CXX}" ${flags} ${syntax_only} "${probe}"
  OUTPUT_VARIABLE probe_output ERROR_VARIABLE probe_errors RESULT_VARIABLE probe_result)
set(has_diagnostic OFF)
if("${probe_output}${probe_errors}" MATCHES "this compiler has -Wnan-infinity-disabled")
  set(has_diagnostic ON)
endif()

set(refused
  "{strict} -ffinite-math-only=>${finite_error}"
  "-ffinite-math-only=>${finite_error}")
set(compiles
  "{strict}"
  "-ffinite-math-only {strict}")
set(probed "")
if(honor_result EQUAL 0)
  message(STATUS "this compiler has -fno-honor-nans and -fno-honor-infinities")
  list(APPEND refused
    "{strict} -fno-honor-nans -fno-honor-infinities=>${finite_error}")
  list(APPEND compiles
    "-fno-honor-nans -fno-honor-infinities {strict}"
    "{strict} -fno-honor-nans -fhonor-nans -fno-honor-infinities -fhonor-infinities")
  set(probed
    "{strict} -fno-honor-nans=>${nan_error}"
    "{strict} -fno-honor-infinities=>${infinity_error}"
    # __FINITE_MATH_ONLY__ is 0 again, and one of the two assumptions is left.
    "{strict} -ffinite-math-only -fhonor-nans=>${infinity_error}"
    "{strict} -ffinite-math-only -fhonor-infinities=>${nan_error}")
  if(has_diagnostic)
    message(STATUS "and the diagnostic -Wnan-infinity-disabled: each of the two is refused alone")
  else()
    message(STATUS "and no diagnostic -Wnan-infinity-disabled: the library cannot see one of "
      "the two given alone")
  endif()
else()
  message(STATUS "this compiler has no -fno-honor-nans and -fno-honor-infinities")
endif()

# Compiles the source with one command line. Sets `outcome` to "refused"
# (stopped at the expected message), "compiled" or "failed" (stopped
# elsewhere).
function(try_flags entry)
  string(REGEX REPLACE "=>.*$" "" extra "${entry}")
  string(REGEX REPLACE "^.*=>" "" expected "${entry}")
  separate_arguments(extra_list NATIVE_COMMAND "${extra}")
  set(command_line "")
  foreach(argument IN LISTS extra_list)
    if(argument STREQUAL "{strict}")
      list(APPEND command_line ${strict})
    else()
      list(APPEND command_line "${argument}")
    endif()
  endforeach()
  execute_process(
    COMMAND "${CXX}" ${flags} ${command_line} ${syntax_only}
      "-I${ROOT}/include" "-I${ROOT}/src" "${SOURCE}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  string(FIND "${output}${errors}" "${expected}" position)
  if(result EQUAL 0)
    set(outcome compiled PARENT_SCOPE)
  elseif(position EQUAL -1)
    set(outcome failed PARENT_SCOPE)
  else()
    set(outcome refused PARENT_SCOPE)
  endif()
  string(REPLACE "{strict}" "${STRICT}" flags_text "${extra}")
  set(flags_tried "${flags_text}" PARENT_SCOPE)
  set(compiler_output "${output}${errors}" PARENT_SCOPE)
endfunction()

set(failures 0)
foreach(entry IN LISTS compiles)
  try_flags("${entry}=>")
  if(outcome STREQUAL "compiled")
    message(STATUS "compiles, as it must (control): ${flags_tried}")
  else()
    message(STATUS "DOES NOT COMPILE (control):      ${flags_tried}")
    message(SEND_ERROR
      "${SOURCE} does not compile with '${flags_tried}', which it must: the guard refuses a "
      "build that the project makes, or the compilation fails for another reason:\n"
      "${compiler_output}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

if(has_diagnostic)
  list(APPEND refused ${probed})
  set(probed "")
endif()
foreach(entry IN LISTS refused)
  try_flags("${entry}")
  if(outcome STREQUAL "refused")
    message(STATUS "refused, as it must be:          ${flags_tried}")
  elseif(outcome STREQUAL "compiled")
    message(STATUS "NOT REFUSED:                     ${flags_tried}")
    message(SEND_ERROR
      "${SOURCE} compiled with '${flags_tried}': the guard did not stop the compiler, and in "
      "such a build the library does not keep its contract for coordinates that are not finite")
    math(EXPR failures "${failures} + 1")
  else()
    message(STATUS "FAILED ELSEWHERE:                ${flags_tried}")
    message(SEND_ERROR
      "the compilation with '${flags_tried}' failed, but not at the guard:\n${compiler_output}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

foreach(entry IN LISTS probed)
  try_flags("${entry}")
  if(outcome STREQUAL "refused")
    message(STATUS "refused (reported only):         ${flags_tried}")
  elseif(outcome STREQUAL "compiled")
    message(STATUS "NOT refused, undetected:         ${flags_tried}")
  else()
    message(STATUS "fails elsewhere:                 ${flags_tried}")
  endif()
endforeach()

if(failures EQUAL 0)
  message(STATUS "the library refuses to compile where the compiler may assume that no value is "
    "a NaN or an infinity, as it must, and compiles where the project's options come last")
endif()
