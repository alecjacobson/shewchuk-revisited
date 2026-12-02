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
# (configured, with that warning, and these flags).
set(rows
  "GNU|GNU||15.2.0|OFF|-fno-fast-math -ffp-contract=off"
  "Clang|Clang|GNU|21.1.8|OFF|-fno-fast-math -ffp-contract=off"
  "AppleClang|AppleClang||21.0.0|OFF|-fno-fast-math -ffp-contract=off"
  "GNU|Clang|GNU|15.2.0|OFF|-fno-fast-math -ffp-contract=off"
  "MSVC|MSVC||19.30.30705.0|OFF|/fp:precise"
  "MSVC|MSVC||19.52.37029.0|OFF|/fp:precise"
  "Clang|Clang|MSVC|21.1.8|OFF|/clang:-fno-fast-math /clang:-ffp-contract=off"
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
  "include(\"\${STRICT_FP_MODULE}\")\n"
  "get_target_property(options shewchuk_strict_fp INTERFACE_COMPILE_OPTIONS)\n"
  "if(NOT options)\n"
  "  set(options NONE)\n"
  "endif()\n"
  "string(REPLACE \";\" \" \" options \"\${options}\")\n"
  "message(STATUS \"strict flags: [\${options}]\")\n")

set(generator_args -G "${GENERATOR}")
if(MAKE_PROGRAM)
  list(APPEND generator_args "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()

set(failures 0)
set(index 0)
foreach(row IN LISTS rows)
  math(EXPR index "${index} + 1")
  string(REGEX MATCH "^([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)[|](.*)$" matched "${row}")
  set(c_id "${CMAKE_MATCH_1}")
  set(cxx_id "${CMAKE_MATCH_2}")
  set(variant "${CMAKE_MATCH_3}")
  set(version "${CMAKE_MATCH_4}")
  set(opt_in "${CMAKE_MATCH_5}")
  set(expected "${CMAKE_MATCH_6}")
  set(expect_warning OFF)
  if(expected STREQUAL "NONE")
    set(expect_warning ON)
  elseif(expected MATCHES "^WARNED (.*)$")
    set(expected "${CMAKE_MATCH_1}")
    set(expect_warning ON)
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
  string(FIND "${text}" "strict flags: [${expected}]" flags_position)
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
    elseif(expect_warning AND warning_position EQUAL -1)
      set(verdict "configured without the warning for untested compilers")
    elseif(NOT expect_warning AND NOT warning_position EQUAL -1)
      set(verdict "a known compiler got the warning for untested ones")
    endif()
    if(expect_warning)
      set(shown "flags [${expected}], with the warning")
    else()
      set(shown "flags [${expected}]")
    endif()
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
  message(STATUS "unknown compilers are refused at configure time, known ones get their flags")
endif()
