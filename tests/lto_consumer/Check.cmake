# cmake -DROOT=<project source dir> -DWORK_DIR=<scratch directory>
#       -DGENERATOR=<CMake generator> [-DMAKE_PROGRAM=<build tool>]
#       -DC_COMPILER=<C compiler> -DCXX_COMPILER=<C++ compiler>
#       [-DC_FLAGS=<the build's C flags>] [-DCXX_FLAGS=<the build's C++ flags>]
#       [-DLTO_SUPPORTED=<what check_ipo_supported() said>]
#       -P tests/lto_consumer/Check.cmake
#
# With GCC the library is never compiled for link-time optimization, whatever
# the consuming project asks for (src/CMakeLists.txt; docs/exactness.md,
# "Callers' flags and link-time optimization"; issue #126). This script asks
# the target that a consumer links, shewchuk_predicates, in the place where
# that matters: it configures a consumer project (CMakeLists.txt in this
# directory) that takes the library with add_subdirectory() and asks for
# link-time optimization, builds the library's target and one object of the
# consumer's own, and reads the object files. Once per way of asking:
#
#   ipo      CMAKE_INTERPROCEDURAL_OPTIMIZATION is ON;
#   flags    -flto stands in CMAKE_C_FLAGS and CMAKE_CXX_FLAGS;
#   options  add_compile_options(-fno-lto), then add_compile_options(-flto):
#            the project's own option, given by the consumer first. Given as
#            a single option, the project's was dropped by CMake as a
#            repetition and the library was compiled for link-time
#            optimization again (issue #125).
#
# Required, in each: no object of shewchuk_predicates is compiled for
# link-time optimization, and the consumer's own object IS (the control:
# without it an object that this script cannot read, or a request that never
# reached the compiler, would pass).
#
# How an object is read. GCC writes its link-time representation into
# sections whose names start with ".gnu.lto_" (ELF, COFF) and, for Mach-O,
# into a segment "__GNU_LTO" whose section names it keeps in a table of such
# names; an object that was compiled with -fno-lto behind -flto has neither.
# The script looks for those names among the strings of the file. It needs
# no tool, and knows GCC's objects only: the test is registered with GCC.
#
# What it does not ask: the optimization level and the other options of the
# tree it is run from (the consumer project is built in the configuration
# Debug, where the library compiles fastest: whether an object holds the
# link-time representation does not depend on them), and what a link makes
# of such a consumer (tools/lto_caller_scan.py measures that).
#
# Prints a line starting with "SKIPPED:" and exits successfully where the
# toolchain has no link-time optimization; the test that runs this script
# declares that line as its skip marker.

if(DEFINED LTO_SUPPORTED AND NOT LTO_SUPPORTED)
  message(STATUS "SKIPPED: this toolchain has no link-time optimization")
  return()
endif()

set(generator_args -G "${GENERATOR}")
if(MAKE_PROGRAM)
  list(APPEND generator_args "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()
set(lto_marks "(\\.gnu\\.lto_|__GNU_LTO)")

# is_lto_object(<variable> <file>): whether the file holds GCC's link-time
# representation.
function(is_lto_object variable object)
  file(STRINGS "${object}" marks REGEX "${lto_marks}" LIMIT_COUNT 1)
  if(marks)
    set(${variable} ON PARENT_SCOPE)
  else()
    set(${variable} OFF PARENT_SCOPE)
  endif()
endfunction()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(library_objects_for_lto 0)
set(controls_not_seen 0)
foreach(request ipo flags options)
  set(build "${WORK_DIR}/${request}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${ROOT}/tests/lto_consumer" -B "${build}" ${generator_args}
      "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
      "-DCMAKE_C_FLAGS=${C_FLAGS}" "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}"
      -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
      "-DSHEWCHUK_ROOT=${ROOT}" "-DSHEWCHUK_CONSUMER_REQUEST=${request}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "the consumer project (${request}) was not configured:\n"
      "${output}${errors}")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${build}" --config Debug
      --target shewchuk_predicates shewchuk_lto_consumer_own
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "the consumer project (${request}) was not built:\n${output}${errors}")
  endif()
  if(NOT EXISTS "${build}/objects-Debug.cmake")
    message(FATAL_ERROR "the consumer project (${request}) did not say which objects its "
      "targets are made of")
  endif()
  include("${build}/objects-Debug.cmake")
  if(NOT library_objects OR NOT own_objects)
    message(FATAL_ERROR "the consumer project (${request}) names no object of the library, or "
      "none of its own")
  endif()

  # The command lines of the library's sources, for the reader (a generator
  # that writes none is not asked for them).
  if(EXISTS "${build}/compile_commands.json")
    file(READ "${build}/compile_commands.json" commands)
    string(JSON count LENGTH "${commands}")
    math(EXPR last "${count} - 1")
    foreach(index RANGE ${last})
      string(JSON source GET "${commands}" ${index} file)
      if(source MATCHES "/src/[a-z_]+\\.cpp$")
        string(JSON command GET "${commands}" ${index} command)
        message(STATUS "${request}: ${command}")
      endif()
    endforeach()
  endif()

  foreach(object IN LISTS own_objects)
    if(NOT EXISTS "${object}")
      message(FATAL_ERROR "${request}: the consumer's own object was not built: ${object}")
    endif()
    file(RELATIVE_PATH name "${build}" "${object}")
    is_lto_object(found "${object}")
    if(found)
      message(STATUS "${request}: ok: the consumer's own object is compiled for link-time "
        "optimization (the control): ${name}")
    else()
      message(STATUS "${request}: WRONG: the consumer's own object is not seen as compiled for "
        "link-time optimization (the control): ${name}")
      math(EXPR controls_not_seen "${controls_not_seen} + 1")
    endif()
  endforeach()
  foreach(object IN LISTS library_objects)
    if(NOT EXISTS "${object}")
      message(FATAL_ERROR "${request}: an object of the library was not built: ${object}")
    endif()
    file(RELATIVE_PATH name "${build}" "${object}")
    is_lto_object(found "${object}")
    if(found)
      message(STATUS "${request}: WRONG: an object of the library is compiled for link-time "
        "optimization: ${name}")
      math(EXPR library_objects_for_lto "${library_objects_for_lto} + 1")
    else()
      message(STATUS "${request}: ok: not compiled for link-time optimization: ${name}")
    endif()
  endforeach()
endforeach()

if(controls_not_seen GREATER 0)
  message(SEND_ERROR "the control failed ${controls_not_seen} times: the consumer's own "
    "object, which is compiled as the consumer asks, is not seen as an object compiled for "
    "link-time optimization. Either the request did not reach the compiler or this script "
    "cannot read the objects of this compiler; it then says nothing about the library's.")
endif()
if(library_objects_for_lto GREATER 0)
  message(SEND_ERROR "${library_objects_for_lto} objects of shewchuk_predicates are compiled "
    "for link-time optimization in a consumer project that asks for it. A link can then put "
    "a copy of a predicate into a function of the caller, and GCC compiles such a copy with "
    "the caller's floating-point options (issue #126). The target must get -fno-lto behind "
    "the consumer's request (shewchuk_kept_out_of_callers, src/CMakeLists.txt).")
endif()
if(controls_not_seen EQUAL 0 AND library_objects_for_lto EQUAL 0)
  message(STATUS "a consumer project that asks for link-time optimization gets a library "
    "that is not compiled for it")
endif()
