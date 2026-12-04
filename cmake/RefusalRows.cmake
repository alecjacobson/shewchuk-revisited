# What CheckRefusesFiniteMath.cmake and CheckRefusesReassociation.cmake share:
# the command lines they compile src/predicates.cpp with, and the three kinds
# of row. Included by those scripts, which are given
#   CXX, FLAGS (the build's C++ flags), STRICT (the project's options), ROOT,
#   WORK_DIR, and SYSROOT for macOS,
# and which set REFUSAL_CONSEQUENCE, the end of the sentence that says what a
# build has lost when a required row compiles.
#
# GUARD_ONLY=ON is for a target that is not the build's, and whose headers
# the machine need not have: FLAGS then name that target, and every row
# compiles the lines of the source in front of its first #include, which are
# its comment and its guard, in a file of their own. That shows what the
# guard does for the target, and not that the source compiles for it. A
# compiler that does not take FLAGS has no such target: REFUSAL_SKIPPED is
# then ON, and the line that says so has been printed.
#
# A row is "<options>=><message>", or "<options>" for a control. In the
# options
#   {strict}          stands for the project's options, as the configuration
#                     gave them to the script;
#   {system-header}   makes the row compile a file that includes the source
#                     through a directory given with -isystem, in place of
#                     the source itself. That is how an amalgamation or a
#                     unity file of another build can read it, and a compiler
#                     drops its warnings there, also one that a pragma has
#                     made an error.
# The message is the part of the compiler's output that shows which guard
# stopped it; several, separated by "||", where the guard that stops the
# compiler depends on the target.
#
#   shewchuk_refusal_setup()   reads the arguments, makes the work directory,
#                              and compiles the source with the build's flags
#                              alone: FLAGS_ALONE_REFUSED says whether a guard
#                              stops that already.
#   shewchuk_refusal_takes(<out> <options>...)
#                              whether the compiler takes these options, asked
#                              with an empty file.
#   shewchuk_refusal_guard_lines(<out>)
#                              the lines of the source in front of its first
#                              #include, as text.
#   shewchuk_refusal_rows(<controls> <refused> <reported>)
#                              runs the three lists and counts in
#                              REFUSAL_FAILURES what a required row did not
#                              do. A control must compile. A refused row must
#                              stop at one of its messages. A reported row is
#                              printed and never fails; REFUSAL_UNDETECTED
#                              counts those that compiled.

# A quoted argument of if() is a string and never the name of a variable
# (the default of a script only from CMake 4 on).
cmake_policy(SET CMP0054 NEW)

set(REFUSAL_FAILURES 0)
set(REFUSAL_UNDETECTED 0)

macro(shewchuk_refusal_setup)
  separate_arguments(refusal_flags NATIVE_COMMAND "${FLAGS}")
  separate_arguments(refusal_strict NATIVE_COMMAND "${STRICT}")
  if(SYSROOT)
    list(APPEND refusal_flags -isysroot "${SYSROOT}")
  endif()
  if(NOT refusal_strict)
    message(FATAL_ERROR "no options of the project were given (-DSTRICT=...): this test is about "
      "options behind them")
  endif()
  file(MAKE_DIRECTORY "${WORK_DIR}")
  set(refusal_empty "${WORK_DIR}/empty.cpp")
  file(WRITE "${refusal_empty}" "")
  set(refusal_wrapper "${WORK_DIR}/as_system_header.cpp")
  file(WRITE "${refusal_wrapper}" "#include <predicates.cpp>\n")
  # -Wno-error, behind every other flag, for the reason given in
  # CheckRefusesFastMath.cmake: a warning that the build's flags turn into an
  # error must not stop the compiler somewhere else. (It does not undo the
  # error that the library's guard asks for with a pragma: the rows for one
  # of clang's two options alone would not be refused if it did.)
  set(refusal_syntax_only -std=c++20 -fsyntax-only -Wno-error)
  set(SOURCE "${ROOT}/src/predicates.cpp")
  set(refusal_source_dir "${ROOT}/src")

  set(REFUSAL_SKIPPED OFF)
  if(GUARD_ONLY)
    shewchuk_refusal_takes(refusal_takes_flags)
    if(NOT refusal_takes_flags)
      set(REFUSAL_SKIPPED ON)
      message(STATUS "SKIPPED: this compiler does not take '${FLAGS}', the flags of a target "
        "that is not the build's")
    endif()
    shewchuk_refusal_guard_lines(refusal_guard_text)
    set(refusal_source_dir "${WORK_DIR}/guard_only")
    set(SOURCE "${refusal_source_dir}/predicates.cpp")
    file(MAKE_DIRECTORY "${refusal_source_dir}")
    file(WRITE "${SOURCE}" "${refusal_guard_text}\n")
  endif()

  # The build's flags alone, without the project's options. A build whose own
  # flags are refused that way (-ffast-math in CMAKE_CXX_FLAGS) cannot show
  # which guard stops a row without the project's options: such a row is
  # then reported and not required.
  set(FLAGS_ALONE_REFUSED OFF)
  if(NOT REFUSAL_SKIPPED)
    shewchuk_refusal_try("=>")
    if(NOT outcome STREQUAL "compiled")
      set(FLAGS_ALONE_REFUSED ON)
      string(REGEX MATCH "[^\r\n]*error[^\r\n]*" refusal_first_error "${compiler_output}")
      message(STATUS "the build's flags alone, without the project's options, do not compile the "
        "source (${refusal_first_error}): a row without the project's options cannot show which "
        "guard stops it, and is reported and not required")
    endif()
  endif()
endmacro()

# The lines of the source in front of its first #include: its comment and
# its guard.
function(shewchuk_refusal_guard_lines out)
  file(READ "${ROOT}/src/predicates.cpp" text)
  string(FIND "${text}" "\n#include" end)
  if(end EQUAL -1)
    message(FATAL_ERROR "${ROOT}/src/predicates.cpp has no #include at the start of a line")
  endif()
  string(SUBSTRING "${text}" 0 ${end} text)
  if(NOT text MATCHES "\n#error ")
    message(FATAL_ERROR "${ROOT}/src/predicates.cpp has no #error directive in front of its "
      "first #include: its guard is expected there")
  endif()
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(shewchuk_refusal_takes out)
  execute_process(COMMAND "${CXX}" ${refusal_flags} ${ARGN} ${refusal_syntax_only}
      "${refusal_empty}"
    OUTPUT_VARIABLE ignored ERROR_VARIABLE ignored RESULT_VARIABLE result)
  if(result EQUAL 0)
    set(${out} ON PARENT_SCOPE)
  else()
    set(${out} OFF PARENT_SCOPE)
  endif()
endfunction()

# Compiles the source with one command line. Sets `outcome` to "refused"
# (stopped at one of the expected messages), "compiled" or "failed" (stopped
# elsewhere), `flags_tried` to the options as text and `compiler_output`.
function(shewchuk_refusal_try entry)
  string(REGEX REPLACE "=>.*$" "" extra "${entry}")
  string(REGEX REPLACE "^.*=>" "" expected "${entry}")
  string(REPLACE "||" ";" alternatives "${expected}")
  separate_arguments(extra_list NATIVE_COMMAND "${extra}")
  set(command_line "")
  set(source "${SOURCE}")
  set(include_source "-I${refusal_source_dir}")
  foreach(argument IN LISTS extra_list)
    if(argument STREQUAL "{strict}")
      list(APPEND command_line ${refusal_strict})
    elseif(argument STREQUAL "{system-header}")
      set(source "${refusal_wrapper}")
      set(include_source -isystem "${refusal_source_dir}")
    else()
      list(APPEND command_line "${argument}")
    endif()
  endforeach()
  execute_process(
    COMMAND "${CXX}" ${refusal_flags} ${command_line} ${refusal_syntax_only}
      "-I${ROOT}/include" ${include_source} "${source}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  set(found OFF)
  foreach(alternative IN LISTS alternatives)
    string(FIND "${output}${errors}" "${alternative}" position)
    if(NOT position EQUAL -1)
      set(found ON)
    endif()
  endforeach()
  if(result EQUAL 0)
    set(outcome compiled PARENT_SCOPE)
  elseif(found)
    set(outcome refused PARENT_SCOPE)
  else()
    set(outcome failed PARENT_SCOPE)
  endif()
  string(REPLACE "{strict}" "${STRICT}" flags_text "${extra}")
  string(REPLACE "{system-header}" "(read as a system header)" flags_text "${flags_text}")
  if(flags_text STREQUAL "")
    set(flags_text "(the build's flags alone)")
  endif()
  set(flags_tried "${flags_text}" PARENT_SCOPE)
  set(compiler_output "${output}${errors}" PARENT_SCOPE)
endfunction()

macro(shewchuk_refusal_rows controls refused reported)
  foreach(entry IN LISTS ${controls})
    shewchuk_refusal_try("${entry}=>")
    if(outcome STREQUAL "compiled")
      message(STATUS "compiles, as it must (control): ${flags_tried}")
    else()
      message(STATUS "DOES NOT COMPILE (control):      ${flags_tried}")
      message(SEND_ERROR
        "${SOURCE} does not compile with '${flags_tried}', which it must: the guard refuses a "
        "build that the project makes, or the compilation fails for another reason:\n"
        "${compiler_output}")
      math(EXPR REFUSAL_FAILURES "${REFUSAL_FAILURES} + 1")
    endif()
  endforeach()

  set(refusal_reported_rows ${${reported}})
  foreach(entry IN LISTS ${refused})
    string(FIND "${entry}" "{strict}" refusal_has_strict)
    if(FLAGS_ALONE_REFUSED AND refusal_has_strict EQUAL -1)
      list(APPEND refusal_reported_rows "${entry}")
      continue()
    endif()
    shewchuk_refusal_try("${entry}")
    if(outcome STREQUAL "refused")
      message(STATUS "refused, as it must be:          ${flags_tried}")
    elseif(outcome STREQUAL "compiled")
      message(STATUS "NOT REFUSED:                     ${flags_tried}")
      message(SEND_ERROR
        "${SOURCE} compiled with '${flags_tried}': the guard did not stop the compiler, and "
        "${REFUSAL_CONSEQUENCE}")
      math(EXPR REFUSAL_FAILURES "${REFUSAL_FAILURES} + 1")
    else()
      message(STATUS "FAILED ELSEWHERE:                ${flags_tried}")
      message(SEND_ERROR
        "the compilation with '${flags_tried}' failed, but not at the guard:\n${compiler_output}")
      math(EXPR REFUSAL_FAILURES "${REFUSAL_FAILURES} + 1")
    endif()
  endforeach()

  foreach(entry IN LISTS refusal_reported_rows)
    shewchuk_refusal_try("${entry}")
    if(outcome STREQUAL "refused")
      message(STATUS "refused (reported only):         ${flags_tried}")
    elseif(outcome STREQUAL "compiled")
      message(STATUS "NOT refused, undetected:         ${flags_tried}")
      math(EXPR REFUSAL_UNDETECTED "${REFUSAL_UNDETECTED} + 1")
    else()
      message(STATUS "stopped elsewhere (reported):    ${flags_tried}")
    endif()
  endforeach()
endmacro()
