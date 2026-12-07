# cmake -DFACTS=<file> -DWORK_DIR=<scratch directory> -P tests/package/CheckSubdirectory.cmake
#
# The other way of taking the library, add_subdirectory() or FetchContent,
# next to the installed package (issue #29; cmake/InstallPackage.cmake). It
# must be what it was: the same target name, the same target. And a consumer
# that installs its own project must not find this library among its
# installed files unless it asked: the project creates its install rules
# only where it is the top-level project, or where SHEWCHUK_INSTALL is ON.
#
# This script configures a consumer project (subdirectory/ in this
# directory: add_subdirectory() of the repository, and one install rule of
# the consumer's own, for a text file) twice, with the compiler, the
# generator and the target of the tree it is run from, and installs each
# tree to a prefix:
#
#   default      nothing but the repository's directory is given. Required:
#                shewchuk::predicates is an alias of shewchuk_predicates, a
#                static library, with no compile option, definition, feature
#                or link option for the target that links it, and a link
#                interface of the three private INTERFACE libraries that
#                give the library its options, entry for entry what
#                src/CMakeLists.txt makes it; SHEWCHUK_INSTALL is OFF; and
#                `cmake --install` installs the consumer's file and nothing
#                else. Nothing is built: the consumer's file is a text file.
#   install-on   -DSHEWCHUK_INSTALL=ON. The library is built, in the
#                configuration Debug, where it compiles fastest (what is
#                asked does not depend on the optimization level), and
#                `cmake --install` installs the consumer's file and the six
#                files of the package. The consumer of this row also asks
#                for shared libraries (-DBUILD_SHARED_LIBS=ON): the library
#                is a static library all the same, and what is installed is
#                its archive.
include("${CMAKE_CURRENT_LIST_DIR}/Common.cmake")

set(failures 0)
function(wrong)
  string(CONCAT text ${ARGV})
  message(STATUS "WRONG: ${text}")
  math(EXPR count "${failures} + 1")
  set(failures ${count} PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
package_toolchain_arguments(toolchain_arguments)
set(own_file "share/shewchuk_subdirectory_consumer/own.txt")
set(private_libraries "shewchuk_strict_fp|shewchuk_sanitize|shewchuk_kept_out_of_callers")

foreach(row default install-on)
  set(build "${WORK_DIR}/${row}")
  set(prefix "${WORK_DIR}/${row}-prefix")
  set(arguments ${toolchain_arguments} -DCMAKE_BUILD_TYPE=Debug "-DSHEWCHUK_ROOT=${ROOT}"
    "-DCMAKE_C_FLAGS=${C_FLAGS}" "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}")
  if(row STREQUAL "install-on")
    list(APPEND arguments -DSHEWCHUK_INSTALL=ON -DBUILD_SHARED_LIBS=ON)
  endif()
  execute_process(
    COMMAND ${package_environment} "${CMAKE_COMMAND}" -S "${package_source}/subdirectory"
      -B "${build}" ${arguments}
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${row}: the consumer project was not configured:\n${output}${errors}")
  endif()
  include("${build}/facts.cmake")
  include("${build}/facts-Debug.cmake")

  # The target.
  if(NOT subdirectory_alias_of STREQUAL "shewchuk_predicates"
      OR NOT subdirectory_sees_TYPE STREQUAL "STATIC_LIBRARY")
    wrong("${row}: shewchuk::predicates is not an alias of the static library "
      "shewchuk_predicates (alias of '${subdirectory_alias_of}', TYPE '${subdirectory_sees_TYPE}')")
  endif()
  foreach(property INTERFACE_COMPILE_OPTIONS INTERFACE_COMPILE_DEFINITIONS
      INTERFACE_COMPILE_FEATURES INTERFACE_LINK_OPTIONS)
    if(NOT subdirectory_sees_${property} STREQUAL "value-NOTFOUND")
      wrong("${row}: shewchuk::predicates has ${property} '${subdirectory_sees_${property}}'")
    endif()
  endforeach()
  set(link_interface "${subdirectory_sees_INTERFACE_LINK_LIBRARIES}")
  if(row STREQUAL "default")
    set(expected_include "$<BUILD_INTERFACE:${ROOT}/include>")
    set(expected_option "OFF")
  else()
    set(expected_include "$<BUILD_INTERFACE:${ROOT}/include>;$<INSTALL_INTERFACE:${subdirectory_includedir}>")
    set(expected_option "ON")
    # With install rules, the same entries inside one $<BUILD_INTERFACE:...>.
    if(link_interface MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
      set(link_interface "${CMAKE_MATCH_1}")
    else()
      wrong("${row}: the link interface of the library is not inside $<BUILD_INTERFACE:...>, "
        "and an export of the target would name it: ${link_interface}")
    endif()
  endif()
  set(entries 0)
  foreach(entry IN LISTS link_interface)
    math(EXPR entries "${entries} + 1")
    if(NOT entry MATCHES "^\\$<LINK_ONLY:(${private_libraries})>$")
      wrong("${row}: the link interface of the library has the entry ${entry}")
    endif()
  endforeach()
  if(NOT entries EQUAL 3)
    wrong("${row}: the link interface of the library has ${entries} entries, not the three "
      "private INTERFACE libraries of src/CMakeLists.txt")
  endif()
  if(NOT subdirectory_sees_INTERFACE_INCLUDE_DIRECTORIES STREQUAL expected_include)
    wrong("${row}: the include directories of shewchuk::predicates are "
      "'${subdirectory_sees_INTERFACE_INCLUDE_DIRECTORIES}', not '${expected_include}'")
  endif()
  if(NOT subdirectory_install_option STREQUAL expected_option)
    wrong("${row}: SHEWCHUK_INSTALL is '${subdirectory_install_option}' in the consumer, not "
      "${expected_option}")
  endif()
  message(STATUS "${row}: shewchuk::predicates is an alias of ${subdirectory_alias_of}, a "
    "${subdirectory_sees_TYPE}; include directories "
    "${subdirectory_sees_INTERFACE_INCLUDE_DIRECTORIES}; link interface "
    "${subdirectory_sees_INTERFACE_LINK_LIBRARIES}; SHEWCHUK_INSTALL ${subdirectory_install_option}")

  # What `cmake --install` of the consumer's tree installs.
  set(expected "${own_file}")
  if(row STREQUAL "install-on")
    execute_process(
      COMMAND ${package_environment} "${CMAKE_COMMAND}" --build "${build}" --config Debug
        --target shewchuk_predicates
      OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
      message(FATAL_ERROR "${row}: the library was not built in the consumer project:\n"
        "${output}${errors}")
    endif()
    set(LIBDIR "${subdirectory_libdir}")
    set(INCLUDEDIR "${subdirectory_includedir}")
    package_expected_files(package_files "${subdirectory_archive_name}" Debug)
    list(APPEND expected ${package_files})
    list(SORT expected)
  endif()
  execute_process(
    COMMAND ${package_environment} "${CMAKE_COMMAND}" --install "${build}" --config Debug
      --prefix "${prefix}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${row}: `cmake --install` of the consumer's tree failed:\n"
      "${output}${errors}")
  endif()
  package_files_below("${prefix}" files)
  message(STATUS "${row}: `cmake --install` of the consumer's tree installed:")
  foreach(file IN LISTS files)
    message(STATUS "  ${file}")
  endforeach()
  foreach(file IN LISTS files)
    if(NOT file IN_LIST expected)
      wrong("${row}: a file that this consumer did not ask for is installed: ${file}")
    endif()
  endforeach()
  foreach(file IN LISTS expected)
    if(NOT file IN_LIST files)
      wrong("${row}: not installed: ${file}")
    endif()
  endforeach()
endforeach()

if(failures)
  message(FATAL_ERROR "${failures} findings (the lines WRONG above)")
endif()
message(STATUS "as a subdirectory the project gives the target shewchuk::predicates as it "
  "did and installs nothing of its own; with SHEWCHUK_INSTALL=ON it installs the six files of "
  "the package next to the consumer's")
