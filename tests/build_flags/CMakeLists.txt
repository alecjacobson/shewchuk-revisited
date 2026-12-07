# Floating-point options that stand BEHIND the project's own on the command
# line of src/predicates.cpp (docs/building.md, "Options behind the project's
# own"). The project puts its options last, so in its own build nothing
# stands there; a build that is not the project's can put an option there,
# and the project's -fno-fast-math then does not undo it.
#
#   library.refuses_finite_math   the source refuses the options that tell
#                                 the compiler that no value is a NaN or an
#                                 infinity, behind the project's options and
#                                 without them, and compiles with the same
#                                 options in front of the project's
#                                 (cmake/CheckRefusesFiniteMath.cmake). In
#                                 every build.
#   library.refuses_finite_math.windows_target
#                                 the same rows on the lines of the guard
#                                 alone, for a Windows target with the MSVC
#                                 environment, where clang defines
#                                 _M_FP_FAST under these options. With a
#                                 clang that has a GCC-style command line.
#   library.refuses_reassociation the source refuses every spelling of the
#                                 permission to reassociate that is not
#                                 -ffast-math itself, behind the project's
#                                 options, and compiles with the same options
#                                 in front of the project's
#                                 (cmake/CheckRefusesReassociation.cmake). In
#                                 every build.
#   build.flag_scan               -DSHEWCHUK_FLAG_SCAN=ON only: for every
#                                 option of the family, which predefined
#                                 macros change and whether a guard stops the
#                                 source, and one more build of the library
#                                 with the option behind the project's
#                                 (cmake/FloatingPointOptionFacts.cmake has
#                                 the list), called on the corpus, on finite
#                                 inputs at both ends of the format and on
#                                 inputs that are not finite, and compared
#                                 with the shipped library, the exact oracle
#                                 and the contract (test_flag_scan.cpp). A
#                                 measurement: the rows never fail it, its
#                                 control and its two negative controls do.

# The project's options as the library gets them, not restated here: the
# list that cmake/StrictFloatingPoint.cmake makes the target's group of
# (library.refuses_unknown_compiler requires that the target has that list
# and nothing else).
set(strict_options ${SHEWCHUK_STRICT_FP_OPTIONS})
string(REPLACE ";" " " strict_text "${strict_options}")

shewchuk_add_test(library.refuses_finite_math
  "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=${CMAKE_CXX_FLAGS}"
  "-DSTRICT=${strict_text}" "-DKIND=${SHEWCHUK_FP_COMPILER_KIND}"
  "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}" "-DCOMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}"
  "-DROOT=${PROJECT_SOURCE_DIR}" "-DSYSROOT=${CMAKE_OSX_SYSROOT}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/refuses_finite_math"
  -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesFiniteMath.cmake")
set_tests_properties(library.refuses_finite_math PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")

# The same rows for a target that no leg of the CI builds for with a GCC-style
# command line: Windows with the MSVC environment (clang++ on Windows). There
# clang defines _M_FP_FAST under each of these options, and the guard has an
# #error for that macro: which message stops a row is not what it is for
# every other target, and one of clang's two options alone must be refused
# there also with -w and as a system header, which only that #error does.
# Run on the lines of the guard alone (GUARD_ONLY,
# cmake/RefusalRows.cmake), with the flag that names the target in place of
# the build's flags, so it needs no header of that target. With a clang
# only: no other compiler of the project takes that flag.
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu" AND CMAKE_CXX_COMPILER_ID MATCHES "^(Clang|AppleClang)$")
  shewchuk_add_test(library.refuses_finite_math.windows_target
    "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=--target=x86_64-pc-windows-msvc"
    "-DSTRICT=${strict_text}" "-DKIND=${SHEWCHUK_FP_COMPILER_KIND}" -DGUARD_ONLY=ON
    "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}" "-DCOMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}"
    "-DROOT=${PROJECT_SOURCE_DIR}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/refuses_finite_math_windows_target"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesFiniteMath.cmake")
  set_tests_properties(library.refuses_finite_math.windows_target PROPERTIES
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

shewchuk_add_test(library.refuses_reassociation
  "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=${CMAKE_CXX_FLAGS}"
  "-DSTRICT=${strict_text}" "-DKIND=${SHEWCHUK_FP_COMPILER_KIND}"
  "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}" "-DCOMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}"
  "-DPROCESSOR=${CMAKE_SYSTEM_PROCESSOR}"
  "-DROOT=${PROJECT_SOURCE_DIR}" "-DSYSROOT=${CMAKE_OSX_SYSROOT}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/refuses_reassociation"
  -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesReassociation.cmake")
set_tests_properties(library.refuses_reassociation PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")

# --- The scan ----------------------------------------------------------------
option(SHEWCHUK_FLAG_SCAN
  "Build the library once more for every floating-point option of the fast-math family, with the option behind the project's own, and compare what it returns (docs/building.md)"
  OFF)
if(NOT SHEWCHUK_FLAG_SCAN)
  return()
endif()
if(NOT SHEWCHUK_FP_COMPILER_KIND MATCHES "^(gnu|msvc)$")
  message(FATAL_ERROR "SHEWCHUK_FLAG_SCAN: no list of options for a compiler of kind "
    "'${SHEWCHUK_FP_COMPILER_KIND}'")
endif()
if(SHEWCHUK_SANITIZE OR SHEWCHUK_COVERAGE OR SHEWCHUK_BUILD_FUZZER)
  message(FATAL_ERROR "SHEWCHUK_FLAG_SCAN measures the library as it ships: not together with "
    "SHEWCHUK_SANITIZE, SHEWCHUK_COVERAGE or SHEWCHUK_BUILD_FUZZER")
endif()
include(FloatingPointOptionFacts)

# The flags in front of the project's options, as the compiler gets them for
# the library: the user's, then the build type's.
set(scan_config "${CMAKE_BUILD_TYPE}")
if(NOT scan_config)
  set(scan_config Release)
endif()
string(TOUPPER "${scan_config}" scan_config)
separate_arguments(scan_front NATIVE_COMMAND "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${scan_config}}")
if(CMAKE_OSX_SYSROOT)
  list(APPEND scan_front -isysroot "${CMAKE_OSX_SYSROOT}")
endif()

# The source without its guards, so that an option the guards refuse can be
# built and measured too. Three kinds of line are replaced by nothing, line
# for line: every #error directive; the line that uses the macro
# SHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS, which is clang's float_control
# pragma that is an error under reassociation; and the pragma that turns
# clang's diagnostic for a NaN or an infinity into an error. (The two lines
# behind that pragma stay: without it they are two names for a type, and
# under clang's two options a warning.) Made again whenever the source
# changes. Each kind is counted by the start of its lines, not by the lines:
# a list of matches is split at every semicolon, and a line of the guard
# may have one in its message or in its comment.
set(scan_dir "${CMAKE_CURRENT_BINARY_DIR}/scan")
file(MAKE_DIRECTORY "${scan_dir}/unguarded")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/src/predicates.cpp")
file(READ "${PROJECT_SOURCE_DIR}/src/predicates.cpp" guarded_source)
string(REGEX MATCHALL "(^|\n)#error" error_directives "${guarded_source}")
list(LENGTH error_directives error_count)
string(REGEX REPLACE "(^|\n)#error[^\n]*" "\\1" unguarded_source "${guarded_source}")
string(REGEX MATCHALL "\nSHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS" float_control_uses
  "${unguarded_source}")
list(LENGTH float_control_uses float_control_count)
string(REGEX REPLACE "\nSHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS[^\n]*" "\n" unguarded_source
  "${unguarded_source}")
string(REGEX MATCHALL "\n#pragma clang diagnostic error" error_pragmas "${unguarded_source}")
list(LENGTH error_pragmas pragma_count)
string(REGEX REPLACE "\n#pragma clang diagnostic error[^\n]*" "\n" unguarded_source
  "${unguarded_source}")
if(error_count LESS 5 OR NOT float_control_count EQUAL 1 OR NOT pragma_count EQUAL 1)
  message(FATAL_ERROR "SHEWCHUK_FLAG_SCAN: src/predicates.cpp has ${error_count} #error "
    "directives at the start of a line, ${float_control_count} lines that use "
    "SHEWCHUK_REFUSES_UNSAFE_MATH_OPTIMIZATIONS and ${pragma_count} pragmas that make a "
    "diagnostic an error; the scan expects at least 5, exactly 1 and exactly 1, each on one "
    "line, and takes them out")
endif()
# One thing more is left out, and not by taking a line out (issue 125): what
# src/pragma_state.h does, which both sources include and which puts back,
# or refuses, the pragma state that a file in front of a source left
# (docs/building.md, "Pragma state from a forced include"). The rows
# "pragma:..." are such files, and with those lines a row would measure the
# remedy and not the pragma. Every build of the scan is compiled with
# SHEWCHUK_PRAGMA_STATE_AS_FOUND, the macro of that file for it; the source
# must include the file, or the macro would say nothing.
if(NOT unguarded_source MATCHES "\n#include \"pragma_state.h\"\n")
  message(FATAL_ERROR "SHEWCHUK_FLAG_SCAN: src/predicates.cpp does not include pragma_state.h: "
    "the scan builds its rows with SHEWCHUK_PRAGMA_STATE_AS_FOUND, which is a macro of that "
    "file")
endif()
# No directive may be left in: one that is indented, or written as "# error".
# The check is on the text, so it also stops at a comment that has the word
# with its "#" inside a line; such a comment has to be worded otherwise.
if(unguarded_source MATCHES "#[ \t]*error")
  message(FATAL_ERROR "SHEWCHUK_FLAG_SCAN: with every #error directive at the start of a line "
    "taken out, src/predicates.cpp still has the text \"#error\": a directive that is indented "
    "or written with a space, which the scan would leave in, or a comment that names the "
    "directive inside a line, which has to be worded otherwise")
endif()
set(unguarded "${scan_dir}/unguarded/predicates.cpp")
set(unguarded_before "")
if(EXISTS "${unguarded}")
  file(READ "${unguarded}" unguarded_before)
endif()
if(NOT unguarded_before STREQUAL unguarded_source)
  file(WRITE "${unguarded}" "${unguarded_source}")
endif()

# One row: the facts the compiler gives without building (written to the rows
# file) and, if it takes the options, two builds of the library:
#   shewchuk_scan_<index>          the predicates under the names
#                                  shewchuk_scan_<index>_orient2d and so on,
#                                  linked into the scan;
#   shewchuk_scan_object_<index>   both objects of the library under their
#                                  own names, linked into nothing: compared
#                                  byte for byte with the control's. Not with
#                                  MSVC, whose objects carry the time and the
#                                  place of their compilation: no two are the
#                                  same file.
set(scan_compares_objects ON)
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "msvc")
  set(scan_compares_objects OFF)
endif()
set(scan_empty "${scan_dir}/empty.cpp")
file(WRITE "${scan_empty}" "")
shewchuk_fp_predefined_macros(scan_control_macros "${CMAKE_CXX_COMPILER}"
  "${SHEWCHUK_FP_COMPILER_KIND}" "${scan_empty}" ${scan_front} ${strict_options})
set(scan_rows_text "")
set(scan_indices "")
set(scan_object_arguments "")
set(scan_libraries "")
function(shewchuk_add_scan_row index entry)
  # An entry "pragma:<text>" (cmake/FloatingPointOptionFacts.cmake): the line
  # "#pragma <text>" in a file of this tree, and the option that includes
  # that file in front of the source. The table shows the pragma and not
  # the path of the file.
  set(options_text "${entry}")
  set(label "${entry}")
  set(is_pragma OFF)
  if(entry MATCHES "^pragma:(.*)$")
    set(is_pragma ON)
    set(pragma_text "${CMAKE_MATCH_1}")
    set(forced "${scan_dir}/forced_include/row_${index}.h")
    set(forced_before "")
    if(EXISTS "${forced}")
      file(READ "${forced}" forced_before)
    endif()
    if(NOT forced_before STREQUAL "#pragma ${pragma_text}\n")
      file(WRITE "${forced}" "#pragma ${pragma_text}\n")
    endif()
    if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "msvc")
      set(options_text "/FI\"${forced}\"")
      set(label "/FI<a file with: #pragma ${pragma_text}>")
    else()
      set(options_text "-include \"${forced}\"")
      set(label "-include <a file with: #pragma ${pragma_text}>")
    endif()
  endif()
  separate_arguments(row_options NATIVE_COMMAND "${options_text}")
  shewchuk_fp_predefined_macros(row_macros "${CMAKE_CXX_COMPILER}" "${SHEWCHUK_FP_COMPILER_KIND}"
    "${scan_empty}" ${scan_front} ${strict_options} ${row_options})
  set(status built)
  set(changes "not listed")
  set(verdict "")
  if(scan_control_macros MATCHES "^NOT-ACCEPTED")
    # The compiler does not print its macros this way: whether it takes the
    # options is asked with the source.
    shewchuk_fp_guard_verdict(verdict "${CMAKE_CXX_COMPILER}" "${SHEWCHUK_FP_COMPILER_KIND}"
      "${PROJECT_SOURCE_DIR}" ${scan_front} ${strict_options} ${row_options})
    if(verdict MATCHES "^fails elsewhere: (.*)$")
      set(status "${CMAKE_MATCH_1}")
    endif()
  elseif(row_macros MATCHES "^NOT-ACCEPTED (.*)$")
    set(status "${CMAKE_MATCH_1}")
    set(changes "")
  else()
    shewchuk_fp_macro_changes(changes "${scan_control_macros}" "${row_macros}")
    if(is_pragma)
      # The macros are listed by the preprocessor alone, which passes a
      # pragma on and does not act on it. Where the compiler proper changes
      # a macro for a pragma before it reads the guard (GCC 16.2 does, for
      # its optimize pragma; GCC 13.3 to 15.2 do not), the column "the
      # source as it is" shows it: the guard on that macro refuses.
      set(changes "not listed (a pragma: the preprocessor alone does not act on it)")
    endif()
    shewchuk_fp_guard_verdict(verdict "${CMAKE_CXX_COMPILER}" "${SHEWCHUK_FP_COMPILER_KIND}"
      "${PROJECT_SOURCE_DIR}" ${scan_front} ${strict_options} ${row_options})
    if(is_pragma AND verdict MATCHES "^fails elsewhere: (.*)$")
      # The compiler does not take the pragma itself with these options
      # (MSVC under /fp:strict: "float_control(precise, off)"), which the
      # preprocessor alone did not say: nothing to build.
      set(status "${CMAKE_MATCH_1}")
    endif()
  endif()
  string(APPEND scan_rows_text "${index}\t${status}\t${label}\t${changes}\t${verdict}\n")
  set(scan_rows_text "${scan_rows_text}" PARENT_SCOPE)
  if(NOT status STREQUAL "built")
    message(STATUS "flag scan, row ${index}: ${label}: not built (${status})")
    return()
  endif()
  message(STATUS "flag scan, row ${index}: ${label}: ${verdict}")

  add_library(shewchuk_scan_${index} STATIC "${unguarded}")
  foreach(predicate orient2d orient3d incircle insphere)
    target_compile_definitions(shewchuk_scan_${index} PRIVATE
      shewchuk_${predicate}=shewchuk_scan_${index}_${predicate}
      shewchuk_${predicate}_sign=shewchuk_scan_${index}_${predicate}_sign)
  endforeach()
  set(row_targets shewchuk_scan_${index})
  if(scan_compares_objects)
    add_library(shewchuk_scan_object_${index} OBJECT "${unguarded}"
      "${PROJECT_SOURCE_DIR}/src/fp_environment.cpp")
    list(APPEND row_targets shewchuk_scan_object_${index})
    list(APPEND scan_object_arguments --objects ${index}
      "$<TARGET_OBJECTS:shewchuk_scan_object_${index}>")
    set(scan_object_arguments "${scan_object_arguments}" PARENT_SCOPE)
  endif()
  foreach(target IN LISTS row_targets)
    target_compile_definitions(${target} PRIVATE SHEWCHUK_PRAGMA_STATE_AS_FOUND)
    target_include_directories(${target} PRIVATE
      "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src")
    # The project's options, and the row's behind them. SHELL: keeps CMake
    # from dropping an option that stands there a second time: one of the
    # project's that its own list repeats (a clang gets -ffp-contract=off
    # twice, once for the compiler proper), and one of the row that the
    # project's list has already.
    if(strict_text)
      target_compile_options(${target} PRIVATE "SHELL:${strict_text}")
    endif()
    if(options_text)
      target_compile_options(${target} PRIVATE "SHELL:${options_text}")
    endif()
  endforeach()
  list(APPEND scan_indices ${index})
  list(APPEND scan_libraries shewchuk_scan_${index})
  set(scan_indices "${scan_indices}" PARENT_SCOPE)
  set(scan_libraries "${scan_libraries}" PARENT_SCOPE)
endfunction()

# Row 0 is the control: the project's options and nothing behind them.
shewchuk_add_scan_row(0 "")
shewchuk_fp_option_rows(scan_options "${SHEWCHUK_FP_COMPILER_KIND}" "${CMAKE_CXX_COMPILER_ID}")
set(scan_index 0)
foreach(scan_entry IN LISTS scan_options)
  math(EXPR scan_index "${scan_index} + 1")
  shewchuk_add_scan_row(${scan_index} "${scan_entry}")
endforeach()

file(WRITE "${scan_dir}/rows.tsv" "${scan_rows_text}")
set(scan_index_macro "")
foreach(index IN LISTS scan_indices)
  string(APPEND scan_index_macro " X(${index})")
endforeach()
file(WRITE "${scan_dir}/flag_scan_indices.h.new"
  "// Written by tests/build_flags/CMakeLists.txt: the rows of the scan that were built.\n"
  "#define SHEWCHUK_FLAG_SCAN_INDICES(X)${scan_index_macro}\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
  "${scan_dir}/flag_scan_indices.h.new" "${scan_dir}/flag_scan_indices.h")

add_executable(test_flag_scan test_flag_scan.cpp)
target_include_directories(test_flag_scan PRIVATE "${scan_dir}")
target_link_libraries(test_flag_scan PRIVATE shewchuk_test_support ${scan_libraries})
if(MSVC)
  # insphereexact() alone needs about 180 KB of stack.
  target_link_options(test_flag_scan PRIVATE /STACK:8388608)
endif()
if(scan_compares_objects)
  foreach(index IN LISTS scan_indices)
    add_dependencies(test_flag_scan shewchuk_scan_object_${index})
  endforeach()
endif()
shewchuk_add_test(build.flag_scan test_flag_scan "${scan_dir}/rows.tsv" ${scan_object_arguments}
  --markdown "${scan_dir}/flag-scan.md")
set_tests_properties(build.flag_scan PROPERTIES TIMEOUT 3600)
