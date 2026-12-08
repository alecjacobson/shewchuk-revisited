# cmake -DFACTS=<file> -DWORK_DIR=<scratch directory> [-DPLANT=inline-constexpr]
#       -P tests/package/CheckHeader.cmake
#
# The standard a caller needs for the public headers (issue #150). The
# library is built as C++20; a caller's translation unit is compiled in
# whatever standard the caller's project has, and the headers are then read
# in that standard. They are for C99 and C++11, and for every later standard
# of either.
#
# This script compiles, and does not link or run, four sources (header/ in
# this directory) once per standard that the compiler of this tree has, with
# the tree's flags and the strictest warnings of the compiler as errors
# (package_strict_flags(), Common.cmake):
#
#   every_name.cpp, every_name.c   every function and every constant of both
#       public headers, used once;
#   constant_expressions.cpp       the constants of the namespace as a case
#       label, an array bound, a template argument, an enumerator and the
#       initializer of a constant; their type, `const int`; their address;
#   constant_expressions.c         the macros as the initializer of an
#       enumerator, a case label, an array bound and a condition of the
#       preprocessor.
#
# The standards: C++11, 14, 17, 20, 23 and 26, and C99, 11, 17 and 23. A
# standard that the compiler does not know is not run, and the script says
# so (MSVC has no C++11 and no C99: its rows start at C++14, and its C rows
# are its own default, C11 and C17; C++23 is asked of MSVC and clang-cl by
# both names it has had, the one of the preview and the final one).
# Required of every row: the compiler succeeds and says nothing.
#
# The sources include no header of the standard library, so the compiler is
# started as it is, with no environment of a build.
#
# And one thing that is read and not compiled: the inline functions of the
# two headers, which are what a caller compiles of the library, with the
# caller's flags. Each must be one call of the library's function of its
# name with its own parameters in their order, or empty (the part of this
# script that reads them says why).
#
# -DPLANT=inline-constexpr is the negative control. It runs the same rows on
# a copy of the headers in which the constants of the namespace are `inline
# constexpr int` in every standard, as they were before issue #150: the C++
# rows of the standards before C++17, which have no inline variables, must
# then fail with a message that names the header, and every other row must
# pass.
include("${CMAKE_CURRENT_LIST_DIR}/Common.cmake")

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(include "${ROOT}/include")
if(PLANT STREQUAL "inline-constexpr")
  file(COPY "${ROOT}/include/" DESTINATION "${WORK_DIR}/include")
  set(include "${WORK_DIR}/include")
  file(READ "${include}/shewchuk/predicates.h" text)
  string(REGEX MATCHALL "\nconstexpr int " planted "${text}")
  list(LENGTH planted planted_count)
  string(REPLACE "\nconstexpr int " "\ninline constexpr int " text "${text}")
  file(WRITE "${include}/shewchuk/predicates.h" "${text}")
  if(NOT planted_count EQUAL 5)
    message(FATAL_ERROR "the control expected five constants of the header that are "
      "`constexpr int` without `inline` for a standard before C++17, and found "
      "${planted_count}: the header has changed, and the control must follow")
  endif()
  message(STATUS "NEGATIVE CONTROL: a copy of the headers in which the five constants are "
    "`inline constexpr int` in every standard")
elseif(PLANT)
  message(FATAL_ERROR "-DPLANT=${PLANT}: no such control")
endif()

# --- The standards, by the kind of compiler --------------------------------------
# "<name>@<option>@<before C++17>".
if(KIND STREQUAL "gnu")
  set(cxx_standards "C++11@-std=c++11@yes" "C++14@-std=c++14@yes" "C++17@-std=c++17@"
    "C++20@-std=c++20@" "C++23@-std=c++23@" "C++26@-std=c++26@")
  set(c_standards "C99@-std=c99@" "C11@-std=c11@" "C17@-std=c17@" "C23@-std=c23@")
  set(only_syntax -fsyntax-only)
  set(include_option -I)
  set(quiet "")
elseif(KIND STREQUAL "msvc")
  set(cxx_standards "C++14@/std:c++14@yes" "C++17@/std:c++17@" "C++20@/std:c++20@"
    "C++23@/std:c++23@" "C++23 (preview)@/std:c++23preview@" "the latest C++@/std:c++latest@")
  set(c_standards "MSVC's own C@@" "C11@/std:c11@" "C17@/std:c17@")
  set(only_syntax /Zs)
  set(include_option /I)
  set(quiet /nologo)
elseif(KIND STREQUAL "clang-cl")
  set(cxx_standards "C++11@/clang:-std=c++11@yes" "C++14@/std:c++14@yes" "C++17@/std:c++17@"
    "C++20@/std:c++20@" "C++23@/std:c++23@" "C++23 (preview)@/std:c++23preview@"
    "the latest C++@/std:c++latest@")
  set(c_standards "C99@/clang:-std=c99@" "C11@/std:c11@" "C17@/std:c17@")
  set(only_syntax /Zs)
  set(include_option /I)
  set(quiet /nologo)
else()
  message(STATUS "SKIPPED: no rows for a compiler of kind '${KIND}'")
  return()
endif()

set(failures 0)
set(rows_run 0)
set(rows_failed_as_they_must 0)
set(standards_not_run 0)
foreach(language CXX C)
  if(language STREQUAL "CXX")
    set(compiler "${CXX_COMPILER}")
    separate_arguments(flags NATIVE_COMMAND "${CXX_FLAGS}")
    set(standards "${cxx_standards}")
    set(extension cpp)
  else()
    set(compiler "${C_COMPILER}")
    separate_arguments(flags NATIVE_COMMAND "${C_FLAGS}")
    set(standards "${c_standards}")
    set(extension c)
  endif()
  package_strict_flags(${language} strict)
  string(REPLACE ";" " " shown "${compiler};${quiet};${flags};${strict};<standard>;${only_syntax}")
  message(STATUS "${language}: ${shown} ${include_option} <the headers> <source>")
  file(WRITE "${WORK_DIR}/empty.${extension}" "\n")

  foreach(standard IN LISTS standards)
    string(REGEX MATCH "^([^@]*)@([^@]*)@([^@]*)$" matched "${standard}")
    set(name "${CMAKE_MATCH_1}")
    set(option ${CMAKE_MATCH_2})
    set(before_cxx17 "${CMAKE_MATCH_3}")

    # Does the compiler have the standard? Asked with a file of one empty
    # line. A compiler that does not know the option refuses it, or (MSVC,
    # clang-cl) warns and goes on in its default: anything it says counts.
    execute_process(
      COMMAND "${compiler}" ${quiet} ${flags} ${option} ${only_syntax} "${WORK_DIR}/empty.${extension}"
      OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
    string(REPLACE "empty.${extension}" "" said "${output}${errors}")
    string(REGEX REPLACE "[\r\n]+" " " said "${said}")
    string(STRIP "${said}" said)
    if(NOT result EQUAL 0 OR said)
      message(STATUS "${name}: not run: the compiler does not have it (${option}: ${said})")
      math(EXPR standards_not_run "${standards_not_run} + 1")
      continue()
    endif()

    foreach(source every_name constant_expressions)
      set(file "${package_source}/header/${source}.${extension}")
      execute_process(
        COMMAND "${compiler}" ${quiet} ${flags} ${strict} ${option} ${only_syntax}
          ${include_option} "${include}" "${file}"
        OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
      # MSVC names the source it compiles; nothing else may be said.
      string(REPLACE "${source}.${extension}" "" said "${output}${errors}")
      string(STRIP "${said}" said)
      math(EXPR rows_run "${rows_run} + 1")
      set(must_fail OFF)
      if(PLANT AND before_cxx17)
        set(must_fail ON)
      endif()
      if(must_fail)
        if(result EQUAL 0)
          message(STATUS "${name}, ${source}.${extension}: WRONG: compiled, and the control "
            "requires that it does not")
          math(EXPR failures "${failures} + 1")
        elseif(NOT said MATCHES "predicates\\.h" OR NOT said MATCHES "inline")
          message(STATUS "${name}, ${source}.${extension}: WRONG: failed, but not at a message "
            "about `inline` in the header:\n${said}")
          math(EXPR failures "${failures} + 1")
        else()
          string(REGEX MATCH "[^\n]*predicates\\.h[^\n]*inline[^\n]*" first "${said}")
          if(NOT first)
            string(REGEX MATCH "[^\n]*inline[^\n]*" first "${said}")
          endif()
          message(STATUS "${name}, ${source}.${extension}: ok: refused, as the control "
            "requires: ${first}")
          math(EXPR rows_failed_as_they_must "${rows_failed_as_they_must} + 1")
        endif()
      elseif(NOT result EQUAL 0 OR said)
        message(STATUS "${name}, ${source}.${extension}: WRONG: the compiler says (exit status "
          "${result}):\n${said}")
        math(EXPR failures "${failures} + 1")
      else()
        message(STATUS "${name}, ${source}.${extension}: ok: compiles without a message")
      endif()
    endforeach()
  endforeach()
endforeach()

if(rows_run EQUAL 0)
  message(FATAL_ERROR "no row was run: the compiler has none of the standards asked")
endif()

# --- The inline functions of the headers only forward ---------------------------
# They are the one part of the library that a caller compiles, with the
# caller's flags (-ffast-math, /fp:fast, anything). Read in the text of the
# two headers: every inline function is one call of the library's function
# of its name, with its own parameters in their order, or is empty
# (exactinit). No operator, no constant, no conversion: nothing for a
# floating-point flag to change. A function that does anything else fails
# here, in every leg and without a compiler.
set(forwarding 0)
if(NOT PLANT)
  foreach(header predicates.h predicates_1996.h)
    file(READ "${include}/shewchuk/${header}" text)
    # Without the comments, and with another character for the semicolon, so
    # that a function can be an element of a list.
    while(TRUE)
      string(FIND "${text}" "/*" start)
      if(start EQUAL -1)
        break()
      endif()
      string(SUBSTRING "${text}" 0 ${start} before)
      string(SUBSTRING "${text}" ${start} -1 rest)
      string(FIND "${rest}" "*/" end)
      if(end EQUAL -1)
        message(FATAL_ERROR "${header}: a comment that does not end")
      endif()
      math(EXPR end "${end} + 2")
      string(SUBSTRING "${rest}" ${end} -1 rest)
      set(text "${before} ${rest}")
    endwhile()
    string(REGEX REPLACE "//[^\n]*" "" text "${text}")
    string(REPLACE ";" "@" text "${text}")
    string(REGEX MATCHALL "inline [^{}@]*\\(" declared "${text}")
    string(REGEX MATCHALL "inline [^{}@]*\\{[^{}]*\\}" functions "${text}")
    list(LENGTH declared declared_count)
    list(LENGTH functions function_count)
    if(NOT declared_count EQUAL function_count OR function_count EQUAL 0)
      message(STATUS "${header}: WRONG: ${declared_count} inline functions are declared and "
        "${function_count} were read: this check does not understand the header any more")
      math(EXPR failures "${failures} + 1")
    endif()
    foreach(function IN LISTS functions)
      string(REGEX REPLACE "[ \t\r\n]+" " " function "${function}")
      if(function MATCHES "^inline void exactinit\\(void\\) \\{ ?\\}$")
        math(EXPR forwarding "${forwarding} + 1")
      elseif(function MATCHES
          "^inline (int|double) ([a-z0-9_]+)\\(([^()]*)\\) \\{ return (shewchuk_[a-z0-9_]+)\\(([a-z, ]*)\\)@ \\}$")
        set(name "${CMAKE_MATCH_2}")
        set(parameters "${CMAKE_MATCH_3}")
        set(callee "${CMAKE_MATCH_4}")
        set(arguments "${CMAKE_MATCH_5}")
        string(REPLACE "const double *" "" parameters "${parameters}")
        if(callee STREQUAL "shewchuk_${name}" AND arguments STREQUAL parameters)
          math(EXPR forwarding "${forwarding} + 1")
        else()
          message(STATUS "${header}: WRONG: ${name}(${parameters}) calls ${callee}(${arguments}): "
            "not the library's function of its name with its own parameters in their order")
          math(EXPR failures "${failures} + 1")
        endif()
      else()
        string(REPLACE "@" ";" function "${function}")
        message(STATUS "${header}: WRONG: an inline function that is more than one call of the "
          "library's function of its name: ${function}")
        math(EXPR failures "${failures} + 1")
      endif()
    endforeach()
  endforeach()
  message(STATUS "the inline functions of the two public headers, which a caller compiles "
    "with its own flags: ${forwarding} read, each one call of the library's function of its "
    "name with its own parameters, or empty")
endif()
if(PLANT)
  if(rows_failed_as_they_must EQUAL 0)
    message(STATUS "WRONG: no C++ row of a standard before C++17 was run, so the control shows "
      "nothing")
    math(EXPR failures "${failures} + 1")
  endif()
  if(failures)
    message(FATAL_ERROR "the negative control failed: ${failures} rows are not as they must be")
  endif()
  message(STATUS "the control: with `inline constexpr` in every standard, "
    "${rows_failed_as_they_must} C++ rows of the standards before C++17 are refused at the "
    "header, and the other rows compile")
elseif(failures)
  message(FATAL_ERROR "${failures} findings (the lines WRONG above): a public header is not "
    "silent under the strictest warnings in a standard that a caller can have, or an inline "
    "function of a header does more than forward")
else()
  message(STATUS "${rows_run} rows: the public headers compile without a message in every "
    "standard that this compiler has (${standards_not_run} of those asked it does not have)")
endif()
