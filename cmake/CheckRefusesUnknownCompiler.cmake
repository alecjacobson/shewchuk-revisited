# cmake -DROOT=<project source dir> -DWORK_DIR=<scratch directory> -DGENERATOR=<CMake generator>
#       [-DMAKE_PROGRAM=<build tool>] -P CheckRefusesUnknownCompiler.cmake
#
# cmake/StrictFloatingPoint.cmake must refuse, at configure time, a compiler
# whose floating-point flags the project does not know, unless
# SHEWCHUK_ALLOW_UNTESTED_COMPILER is ON; and it must give each compiler it
# does know its flags. This script configures a project that has no language
# (so nothing is compiled and no compiler is looked for), pretends to have a
# given compiler, and includes that file, once per row of the table below.
#
# A row is "<C id>|<C++ id>|<front end variant>|<version>|<opt-in>|<expected>",
# where <expected> is the flags separated by spaces (configured without a
# warning), or REFUSED, or NONE (configured, with the warning for untested
# compilers, and no flag is enforced), or WARNED followed by the flags
# (configured, with that warning, and these flags). The flags are those of
# the C++ compiler, which compiles the library; where the C compiler gets
# others (one of the two is a clang, the other is GCC), the row has them in
# a seventh field.
#
# Required of each row that configures, besides the flags: the target
# shewchuk_strict_fp has them as ONE entry, a group (two entries, one per
# language, where the languages differ), and nothing else. CMake drops an
# entry that a target's options have already; given one by one, a flag of
# the project that a consumer gave earlier was dropped where it was meant
# to stand last (issue #125). And the group is spaced as nobody types it,
# "SHELL: " and the flags with two spaces between them, so that a
# consumer's own group of the same flags is another text and does not make
# CMake drop the project's. What all that does to a build is asked by
# library.consumer_flags (tests/consumer_flags), which builds one.
#
# Then the one entry that can still be dropped, and is refused instead: a
# parent directory that has given, with add_compile_options(), the very
# text of the project's group. And its controls, which are not refused: the
# same flags in the usual spacing, and given one by one.
set(clang_flags "-Xclang -ffp-contract=off -fno-fast-math -ffp-contract=off")
set(rows
  "GNU|GNU||15.2.0|OFF|-fno-fast-math -ffp-contract=off"
  "Clang|Clang|GNU|21.1.8|OFF|${clang_flags}"
  "AppleClang|AppleClang||21.0.0|OFF|${clang_flags}"
  "GNU|Clang|GNU|15.2.0|OFF|${clang_flags}|-fno-fast-math -ffp-contract=off"
  "Clang|GNU|GNU|15.2.0|OFF|-fno-fast-math -ffp-contract=off|${clang_flags}"
  "MSVC|MSVC||19.30.30705.0|OFF|/fp:precise"
  "MSVC|MSVC||19.52.37029.0|OFF|/fp:precise"
  "Clang|Clang|MSVC|21.1.8|OFF|-Xclang -ffp-contract=off /clang:-fno-fast-math /clang:-ffp-contract=off"
  "MSVC|MSVC||19.29.30159.0|OFF|REFUSED"
  "IntelLLVM|IntelLLVM||2025.2.0|OFF|REFUSED"
  "IntelLLVM|IntelLLVM|MSVC|2025.2.0|OFF|REFUSED"
  "Intel|Intel||2021.10.0|OFF|REFUSED"
  "NVHPC|NVHPC||25.5|OFF|REFUSED"
  "ARMClang|ARMClang||6.22|OFF|REFUSED"
  "||||OFF|REFUSED"
  "MSVC|Clang|MSVC|19.52.37029.0|OFF|REFUSED"
  "GNU|IntelLLVM||15.2.0|OFF|REFUSED"
  "IntelLLVM|IntelLLVM||2025.2.0|ON|NONE"
  "MSVC|MSVC||19.29.30159.0|ON|NONE"
  "GNU|IntelLLVM||15.2.0|ON|NONE"
  "ARMClang|ARMClang||6.22|ON|WARNED -fno-fast-math -ffp-contract=off"
  "GNU|ARMClang||15.2.0|ON|WARNED -fno-fast-math -ffp-contract=off"
  "ARMClang|ARMClang|MSVC|6.22|ON|NONE"
  "GNU|GNU||15.2.0|ON|-fno-fast-math -ffp-contract=off")

# A parent's options in front of the project's:
# "<C and C++ id>|<front end variant>|<version>|<what add_compile_options() got>|<expected>",
# where <expected> is REFUSED or CONFIGURED, and a comma separates two
# options given one by one.
set(parent_rows
  "GNU||15.2.0|SHELL: -fno-fast-math  -ffp-contract=off|REFUSED"
  "GNU||15.2.0|SHELL:-fno-fast-math -ffp-contract=off|CONFIGURED"
  "GNU||15.2.0|-fno-fast-math,-ffp-contract=off|CONFIGURED"
  "Clang|GNU|21.1.8|SHELL: -Xclang  -ffp-contract=off  -fno-fast-math  -ffp-contract=off|REFUSED"
  "Clang|GNU|21.1.8|SHELL:${clang_flags}|CONFIGURED"
  "MSVC||19.52.37029.0|SHELL: /fp:precise|REFUSED"
  "MSVC||19.52.37029.0|SHELL:/fp:precise|CONFIGURED"
  "MSVC||19.52.37029.0|/fp:precise|CONFIGURED")

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/source")
file(WRITE "${WORK_DIR}/source/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.20)\n"
  "project(strict_fp_probe LANGUAGES NONE)\n"
  "set(CMAKE_C_COMPILER_ID \"\${PRETEND_C}\")\n"
  "set(CMAKE_CXX_COMPILER_ID \"\${PRETEND_CXX}\")\n"
  "set(CMAKE_C_COMPILER_FRONTEND_VARIANT \"\${PRETEND_VARIANT}\")\n"
  "set(CMAKE_CXX_COMPILER_FRONTEND_VARIANT \"\${PRETEND_VARIANT}\")\n"
  "set(CMAKE_C_COMPILER_VERSION \"\${PRETEND_VERSION}\")\n"
  "set(CMAKE_CXX_COMPILER_VERSION \"\${PRETEND_VERSION}\")\n"
  "if(PRETEND_PARENT_OPTIONS)\n"
  "  add_compile_options(\${PRETEND_PARENT_OPTIONS})\n"
  "endif()\n"
  "include(\"\${STRICT_FP_MODULE}\")\n"
  "foreach(language C CXX)\n"
  "  set(options \"\${SHEWCHUK_STRICT_FP_OPTIONS}\")\n"
  "  if(language STREQUAL \"C\")\n"
  "    set(options \"\${SHEWCHUK_STRICT_FP_OPTIONS_C}\")\n"
  "  endif()\n"
  "  if(NOT options)\n"
  "    set(options NONE)\n"
  "  endif()\n"
  "  string(REPLACE \";\" \" \" options \"\${options}\")\n"
  "  message(STATUS \"strict flags, \${language}: [\${options}]\")\n"
  "endforeach()\n"
  "get_target_property(entries shewchuk_strict_fp INTERFACE_COMPILE_OPTIONS)\n"
  "if(NOT entries)\n"
  "  set(entries NONE)\n"
  "endif()\n"
  "string(REPLACE \";\" \"][\" entries \"\${entries}\")\n"
  "message(STATUS \"entries of the target: [\${entries}]\")\n")

set(generator_args -G "${GENERATOR}")
if(MAKE_PROGRAM)
  list(APPEND generator_args "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()

set(failures 0)
set(index 0)
foreach(row IN LISTS rows)
  math(EXPR index "${index} + 1")
  string(REGEX MATCH
    "^([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)([|](.*))?$" matched "${row}")
  set(c_id "${CMAKE_MATCH_1}")
  set(cxx_id "${CMAKE_MATCH_2}")
  set(variant "${CMAKE_MATCH_3}")
  set(version "${CMAKE_MATCH_4}")
  set(opt_in "${CMAKE_MATCH_5}")
  set(expected "${CMAKE_MATCH_6}")
  set(expected_c "${CMAKE_MATCH_8}")
  set(expect_warning OFF)
  if(expected STREQUAL "NONE")
    set(expect_warning ON)
  elseif(expected MATCHES "^WARNED (.*)$")
    set(expected "${CMAKE_MATCH_1}")
    set(expect_warning ON)
  endif()
  if(expected_c STREQUAL "")
    set(expected_c "${expected}")
  endif()
  # What the target must have: one group, or one per language; a space
  # behind the colon and two between the flags.
  string(REPLACE " " "  " spaced "${expected}")
  string(REPLACE " " "  " spaced_c "${expected_c}")
  if(expected STREQUAL "NONE")
    set(expected_entries "[NONE]")
  elseif(expected STREQUAL expected_c)
    set(expected_entries "[SHELL: ${spaced}]")
  else()
    set(expected_entries
      "[$<$<COMPILE_LANGUAGE:C>:SHELL: ${spaced_c}>][$<$<COMPILE_LANGUAGE:CXX>:SHELL: ${spaced}>]")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${WORK_DIR}/source" -B "${WORK_DIR}/build-${index}"
      ${generator_args} "-DSTRICT_FP_MODULE=${ROOT}/cmake/StrictFloatingPoint.cmake"
      "-DPRETEND_C=${c_id}" "-DPRETEND_CXX=${cxx_id}" "-DPRETEND_VARIANT=${variant}"
      "-DPRETEND_VERSION=${version}" "-DSHEWCHUK_ALLOW_UNTESTED_COMPILER=${opt_in}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  set(text "${output}${errors}")
  set(description
    "C '${c_id}', C++ '${cxx_id}', front end '${variant}', version '${version}', opt-in ${opt_in}")

  # The module's error names the way out; its warning names the opt-in.
  string(FIND "${text}" "SHEWCHUK_ALLOW_UNTESTED_COMPILER=ON" error_position)
  string(FIND "${text}" "SHEWCHUK_ALLOW_UNTESTED_COMPILER is ON" warning_position)
  string(FIND "${text}" "strict flags, CXX: [${expected}]" flags_position)
  string(FIND "${text}" "strict flags, C: [${expected_c}]" c_flags_position)
  string(FIND "${text}" "entries of the target: ${expected_entries}\n" entries_position)
  set(verdict "")
  if(expected STREQUAL "REFUSED")
    if(result EQUAL 0)
      set(verdict "NOT REFUSED")
    elseif(error_position EQUAL -1)
      set(verdict "failed, but not with the module's error")
    endif()
    set(shown "refused at configure time")
  else()
    if(NOT result EQUAL 0)
      set(verdict "the configuration failed")
    elseif(flags_position EQUAL -1)
      set(verdict "expected the flags [${expected}]")
    elseif(c_flags_position EQUAL -1)
      set(verdict "expected the flags [${expected_c}] for the C compiler")
    elseif(entries_position EQUAL -1)
      set(verdict "expected the target to have the flags as ${expected_entries}: one group "
        "per language, which CMake does not take apart")
    elseif(expect_warning AND warning_position EQUAL -1)
      set(verdict "configured without the warning for untested compilers")
    elseif(NOT expect_warning AND NOT warning_position EQUAL -1)
      set(verdict "a known compiler got the warning for untested ones")
    endif()
    set(shown "flags [${expected}]")
    if(NOT expected STREQUAL expected_c)
      string(APPEND shown ", for the C compiler [${expected_c}]")
    endif()
    if(NOT expected STREQUAL "NONE")
      string(APPEND shown ", as one group")
    endif()
    if(expect_warning)
      string(APPEND shown ", with the warning")
    endif()
  endif()

  if(verdict STREQUAL "")
    message(STATUS "ok: ${description}: ${shown}")
  else()
    string(REPLACE ";" "" verdict "${verdict}")
    message(STATUS "WRONG: ${description}: ${verdict}")
    message(SEND_ERROR "${description}: ${verdict}\n${text}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

foreach(row IN LISTS parent_rows)
  math(EXPR index "${index} + 1")
  string(REGEX MATCH "^([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)$" matched "${row}")
  set(id "${CMAKE_MATCH_1}")
  set(variant "${CMAKE_MATCH_2}")
  set(version "${CMAKE_MATCH_3}")
  set(parent_options "${CMAKE_MATCH_4}")
  set(expected "${CMAKE_MATCH_5}")
  string(REPLACE "," ";" parent_argument "${parent_options}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${WORK_DIR}/source" -B "${WORK_DIR}/build-${index}"
      ${generator_args} "-DSTRICT_FP_MODULE=${ROOT}/cmake/StrictFloatingPoint.cmake"
      "-DPRETEND_C=${id}" "-DPRETEND_CXX=${id}" "-DPRETEND_VARIANT=${variant}"
      "-DPRETEND_VERSION=${version}" "-DPRETEND_PARENT_OPTIONS=${parent_argument}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  set(text "${output}${errors}")
  string(REPLACE "," "\" \"" shown_options "${parent_options}")
  set(description
    "'${id}', and a parent directory with add_compile_options(\"${shown_options}\")")
  # (CMake breaks the lines of a message where it likes, and leaves a line
  # that starts with spaces as it is: the entry stands on such a line.)
  string(FIND "${text}" "character for character" refusal_position)
  set(verdict "")
  if(expected STREQUAL "REFUSED")
    string(FIND "${text}" "  ${parent_options}\n" named_position)
    if(result EQUAL 0)
      set(verdict "NOT REFUSED: CMake drops the project's own group as a repetition of the parent's")
    elseif(refusal_position EQUAL -1 OR named_position EQUAL -1)
      set(verdict "failed, but not with the module's error that names the entry")
    endif()
    set(shown "refused at configure time, with the entry named")
  else()
    string(FIND "${text}" "entries of the target: [SHELL: " entries_position)
    if(NOT result EQUAL 0)
      set(verdict "the configuration failed, and this is not the text of the project's group")
    elseif(entries_position EQUAL -1)
      set(verdict "configured, and the target does not have the project's group")
    endif()
    set(shown "configured (the control: not the text of the project's group)")
  endif()
  if(verdict STREQUAL "")
    message(STATUS "ok: ${description}: ${shown}")
  else()
    message(STATUS "WRONG: ${description}: ${verdict}")
    message(SEND_ERROR "${description}: ${verdict}\n${text}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

if(failures EQUAL 0)
  message(STATUS "unknown compilers are refused at configure time, known ones get their flags "
    "as one group, and a parent's copy of that group is refused")
endif()
