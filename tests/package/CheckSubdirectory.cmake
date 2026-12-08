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
# tree to a prefix. The consumer has CMake modules of its own on its module
# path, three of them with the names of files of the library's project
# (InstallPackage, Sanitizers, StrictFloatingPoint): in both rows the
# project must have read none of them. (It read its own files by their
# names once, and a consumer's file of the name InstallPackage.cmake was
# read in the place of the project's: no install rule under
# SHEWCHUK_INSTALL=ON, and no message.)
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
#                `cmake --install` installs the consumer's file and the
#                seven files of the package. The consumer of this row also
#                asks for shared libraries (-DBUILD_SHARED_LIBS=ON): the
#                library is a static library all the same, and what is
#                installed is its archive. And it takes the project with
#                FetchContent_MakeAvailable() (from the directory of the
#                repository: nothing is fetched), where the consumer of
#                the first row calls add_subdirectory(): the two ways that
#                the README names.
#
# In both rows the consumer must be able to read the version of the project
# behind the line that added it: shewchuk_revisited_VERSION, the name that
# find_package() of the installed package sets, with the version that
# project() names (VERSION in the facts of this tree). The project sets it
# in the scope that added it.
#
# And a third step, with the prefix of the row install-on, which holds an
# installed package by then:
#
#   find-behind  the tree of the row default is configured again, with that
#                prefix on its search path and a find_package() of the
#                installed package behind its add_subdirectory(). Required:
#                the configuration file of the installed package is read,
#                and the package is NOT found, with the reason: the build
#                has the target already, and it is the library as this
#                build compiles it. The target is still that alias. (The
#                file of the export leaves an existing target alone, and
#                the package reported itself as found with it: FOUND, the
#                directory of the installed package, and the library
#                compiled in the consumer's build all the same.)
#
# And a fourth, in a tree of its own, where the CMake that runs this script
# has it (3.24 or newer):
#
#   redirected   the consumer declares the project with
#                FetchContent_Declare(... OVERRIDE_FIND_PACKAGE) and adds it
#                by no line of its own: its first call is the README's
#                find_package() with a version, which makes the content
#                available, and then it makes every request for a version
#                that the consumer of library.package makes of the installed
#                package (REQUESTS_FOUND and REQUESTS_REFUSED of the facts).
#                FetchContent answers the find_package() of such a build
#                from CMAKE_FIND_PACKAGE_REDIRECTS_DIR, with a version file
#                of its own that states no version and accepts every
#                request, so the project writes its version file there (the
#                top-level CMakeLists.txt). Required: the first call leaves
#                shewchuk_revisited_VERSION with the version of the project;
#                every request gets the answer that the installed package
#                gives it, found with that version or refused with CMake's
#                message for it; and the target is still the alias of the
#                library of this build. Nothing is built. (Without the
#                project's file every request is found, a request for the
#                next major version among them, and the variable is empty.)
#                With an older CMake a consumer cannot write such a
#                declaration: the step is not asked, and the script ends
#                with a line "SKIPPED:" that says so, so that ctest reports
#                the test as skipped and not as passed.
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
    list(APPEND arguments -DSHEWCHUK_INSTALL=ON -DBUILD_SHARED_LIBS=ON
      -DSHEWCHUK_SUBDIRECTORY_BY_FETCHCONTENT=ON)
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

  # The consumer's own modules of the names of the project's files.
  if(subdirectory_consumer_modules_read)
    string(REPLACE ";" ", " shown_modules "${subdirectory_consumer_modules_read}")
    wrong("${row}: the library's project read the consumer's own module of the name of one "
      "of its files, in the place of its own: ${shown_modules}")
  else()
    message(STATUS "${row}: the consumer has modules of its own of the names InstallPackage, "
      "Sanitizers and StrictFloatingPoint on its module path, and the library's project read "
      "none of them")
  endif()

  # The version, where the consumer reads it.
  if(row STREQUAL "install-on")
    set(expected_taken_by "FetchContent_MakeAvailable()")
  else()
    set(expected_taken_by "add_subdirectory()")
  endif()
  if(NOT subdirectory_taken_by STREQUAL expected_taken_by)
    wrong("${row}: the consumer took the project with '${subdirectory_taken_by}', and this "
      "row is the one with ${expected_taken_by}")
  elseif(NOT VERSION OR NOT subdirectory_sees_version STREQUAL VERSION)
    wrong("${row}: behind ${subdirectory_taken_by} the consumer reads "
      "${package_name}_VERSION '${subdirectory_sees_version}', and the version of the "
      "project is '${VERSION}': a consumer of a subdirectory cannot read the version")
  else()
    message(STATUS "${row}: behind ${subdirectory_taken_by} the consumer reads "
      "${package_name}_VERSION '${subdirectory_sees_version}', the version of the project")
  endif()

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
    set(installed_package_directory "${subdirectory_libdir}/cmake/${package_name}")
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

# --- find-behind: find_package() behind add_subdirectory() ---------------------
set(build "${WORK_DIR}/default")
set(installed_prefix "${WORK_DIR}/install-on-prefix")
set(arguments -DSHEWCHUK_SUBDIRECTORY_FINDS_PACKAGE=ON "-DCMAKE_PREFIX_PATH=${installed_prefix}")
if(TOOLCHAIN_FILE)
  # A toolchain file for another target may tell find_package() to look
  # below the target's own root alone (Emscripten's does).
  list(APPEND arguments -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH)
endif()
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" -S "${package_source}/subdirectory"
    -B "${build}" ${arguments}
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "find-behind: the consumer project was not configured again:\n"
    "${output}${errors}")
endif()
include("${build}/facts.cmake")
# (Compared as the files they are, as in Check.cmake.)
set(installed_config
  "${installed_prefix}/${installed_package_directory}/${package_name}-config.cmake")
set(read_installed_config OFF)
if(EXISTS "${installed_config}")
  file(REAL_PATH "${installed_config}" installed_config)
  foreach(considered IN LISTS subdirectory_find_considered)
    if(EXISTS "${considered}")
      file(REAL_PATH "${considered}" considered)
    endif()
    if(considered STREQUAL installed_config)
      set(read_installed_config ON)
    endif()
  endforeach()
endif()
if(NOT read_installed_config)
  wrong("find-behind: find_package(${package_name} CONFIG QUIET) did not read the "
    "configuration file of the package that the row install-on installed (considered: "
    "'${subdirectory_find_considered}'), so this step shows nothing")
elseif(subdirectory_find_found)
  wrong("find-behind: behind add_subdirectory(), find_package(${package_name} CONFIG) reports "
    "the installed package as found (FOUND '${subdirectory_find_found}'), and the target "
    "shewchuk::predicates is the library as this build compiles it (an alias of "
    "'${subdirectory_alias_of}'): what is linked is not the installed library, and nothing "
    "says so")
elseif(NOT subdirectory_find_reason MATCHES "is not the installed library")
  wrong("find-behind: the installed package is not found, but not with the reason that the "
    "build has the target already ('${subdirectory_find_reason}')")
else()
  message(STATUS "find-behind: behind add_subdirectory(), find_package(${package_name} CONFIG "
    "QUIET) reads the installed package and does not find it: ${package_name}_FOUND "
    "'${subdirectory_find_found}', \"${subdirectory_find_reason}\"")
endif()
if(NOT subdirectory_alias_of STREQUAL "shewchuk_predicates")
  wrong("find-behind: behind the find_package(), shewchuk::predicates is no longer the alias "
    "of the library of this build (alias of '${subdirectory_alias_of}')")
endif()

# --- redirected: a build whose find_package() is answered by the project ------
set(redirected_not_asked "")
if(CMAKE_VERSION VERSION_LESS 3.24)
  string(CONCAT redirected_not_asked
    "CMake ${CMAKE_VERSION} has no OVERRIDE_FIND_PACKAGE and no "
    "CMAKE_FIND_PACKAGE_REDIRECTS_DIR (both are of CMake 3.24), so a consumer that it "
    "configures cannot redirect find_package() to the project")
else()
  set(build "${WORK_DIR}/redirected")
  # The request of the README: the major and the minor version.
  string(REGEX MATCH "^[0-9]+\\.[0-9]+" first_request "${VERSION}")
  # One argument for each list: a list would be taken apart on the way.
  string(REPLACE ";" "|" requests_found "${REQUESTS_FOUND}")
  string(REPLACE ";" "|" requests_refused "${REQUESTS_REFUSED}")
  set(arguments ${toolchain_arguments} -DCMAKE_BUILD_TYPE=Debug "-DSHEWCHUK_ROOT=${ROOT}"
    "-DCMAKE_C_FLAGS=${C_FLAGS}" "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}"
    -DSHEWCHUK_SUBDIRECTORY_REDIRECTS_FIND_PACKAGE=ON
    "-DSHEWCHUK_SUBDIRECTORY_FIRST_REQUEST=${first_request}"
    "-DSHEWCHUK_PACKAGE_REQUESTS_FOUND=${requests_found}"
    "-DSHEWCHUK_PACKAGE_REQUESTS_REFUSED=${requests_refused}")
  if(TOOLCHAIN_FILE)
    # As in the step find-behind: the directory of the redirections is in
    # the build tree, not below the root of the target.
    list(APPEND arguments -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH)
  endif()
  execute_process(
    COMMAND ${package_environment} "${CMAKE_COMMAND}" -S "${package_source}/subdirectory"
      -B "${build}" ${arguments}
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "redirected: the consumer project, whose first call is "
      "find_package(${package_name} ${first_request} CONFIG REQUIRED) under "
      "OVERRIDE_FIND_PACKAGE, was not configured:\n${output}${errors}")
  endif()
  # CMake breaks the lines of a message where it likes: read as one line.
  string(REGEX REPLACE "[ \t\r\n]+" " " configure_said "${output}${errors}")
  set(version_request_count 0)
  include("${build}/facts.cmake")

  # That the step shows something: the package was found where FetchContent
  # redirects it, and a version file is there.
  set(seen_directory "${redirected_directory}")
  set(redirects_directory "${redirected_redirects_directory}")
  foreach(path seen_directory redirects_directory)
    if(EXISTS "${${path}}")
      file(REAL_PATH "${${path}}" ${path})
    endif()
  endforeach()
  string(REPLACE ";" ", " shown_files "${redirected_files}")
  if(NOT subdirectory_taken_by STREQUAL "find_package() under OVERRIDE_FIND_PACKAGE"
      OR NOT redirects_directory OR NOT seen_directory STREQUAL redirects_directory
      OR NOT "${package_name}-config-version.cmake" IN_LIST redirected_files)
    wrong("redirected: the first find_package() of the consumer was not answered from the "
      "directory of FetchContent's redirections (taken by '${subdirectory_taken_by}', "
      "${package_name}_DIR '${redirected_directory}', CMAKE_FIND_PACKAGE_REDIRECTS_DIR "
      "'${redirected_redirects_directory}' with the files '${shown_files}'), so this step "
      "shows nothing")
  elseif(NOT VERSION OR NOT subdirectory_sees_version STREQUAL VERSION)
    wrong("redirected: find_package(${package_name} ${redirected_first_request} CONFIG "
      "REQUIRED), the first call of a build that declares the project with "
      "OVERRIDE_FIND_PACKAGE, leaves ${package_name}_VERSION '${subdirectory_sees_version}', "
      "and the version of the project is '${VERSION}': the version file that answered is not "
      "the project's (FetchContent's own states no version and accepts every request)")
  else()
    message(STATUS "redirected: find_package(${package_name} ${redirected_first_request} CONFIG "
      "REQUIRED), the first call of a build that declares the project with "
      "OVERRIDE_FIND_PACKAGE, adds the project and leaves ${package_name}_VERSION "
      "'${subdirectory_sees_version}', the version of the project; the directory of the "
      "redirections holds ${shown_files}")
  endif()

  # The requests, each with the answer that the installed package gives it
  # (as Check.cmake asks them of that package).
  set(expected_requests ${REQUESTS_FOUND} ${REQUESTS_REFUSED})
  list(LENGTH expected_requests expected_request_count)
  if(NOT version_request_count EQUAL expected_request_count OR expected_request_count EQUAL 0)
    wrong("redirected: the consumer made ${version_request_count} requests for a version, and "
      "the facts of this tree have ${expected_request_count}")
  endif()
  set(request_index 0)
  foreach(request IN LISTS expected_requests)
    set(made "${version_request_${request_index}}")
    set(found "${version_request_${request_index}_found}")
    set(stated "${version_request_${request_index}_version}")
    set(considered "${version_request_${request_index}_considered}")
    math(EXPR request_index "${request_index} + 1")
    string(REPLACE ";" ", " shown_considered "${considered}")
    if(NOT made STREQUAL request)
      wrong("redirected: the consumer asked for '${made}' where the facts of this tree have "
        "the request '${request}'")
    elseif(request IN_LIST REQUESTS_FOUND)
      if(NOT found OR NOT stated STREQUAL VERSION)
        wrong("redirected: find_package(${package_name} ${request} CONFIG) was answered with "
          "FOUND '${found}' and the version '${stated}' (considered: '${shown_considered}'): "
          "the project has the version ${VERSION}, and the installed package answers this "
          "request with it")
      else()
        message(STATUS "redirected: find_package(${package_name} ${request} CONFIG QUIET) is "
          "found: ${package_name}_VERSION '${stated}'")
      endif()
    else()
      set(only_this_version ON)
      foreach(version IN LISTS considered)
        if(NOT version STREQUAL VERSION)
          set(only_this_version OFF)
        endif()
      endforeach()
      # CMake's own message for the request, as for the installed package.
      string(REGEX REPLACE " .*$" "" requested "${request}")
      string(FIND "${configure_said}" "requested version \"${requested}\"" at_requested)
      if(at_requested EQUAL -1)
        string(FIND "${configure_said}" "requested version range \"${requested}\"" at_requested)
      endif()
      string(FIND "${configure_said}" "${package_name}-config.cmake, version: ${VERSION}"
        at_version)
      if(found OR NOT considered OR NOT only_this_version)
        wrong("redirected: find_package(${package_name} ${request} CONFIG) was answered with "
          "FOUND '${found}' (considered: '${shown_considered}'): the project has the version "
          "${VERSION}, the installed package refuses this request, and a build that takes "
          "the project itself must not be told that it has what it asked for")
      elseif(at_requested EQUAL -1 OR at_version EQUAL -1)
        wrong("redirected: find_package(${package_name} ${request} CONFIG) is refused, and "
          "what CMake said while it configured the consumer does not name the request and "
          "the version of the project (\"requested version \"${requested}\"\", "
          "\"${package_name}-config.cmake, version: ${VERSION}\"): ${configure_said}")
      else()
        message(STATUS "redirected: find_package(${package_name} ${request} CONFIG) is "
          "refused: ${package_name}_FOUND '${found}', considered and not accepted: version "
          "'${shown_considered}'")
      endif()
    endif()
  endforeach()
  if(NOT subdirectory_alias_of STREQUAL "shewchuk_predicates")
    wrong("redirected: behind the requests, shewchuk::predicates is not the alias of the "
      "library of this build (alias of '${subdirectory_alias_of}')")
  endif()
endif()

if(failures)
  message(FATAL_ERROR "${failures} findings (the lines WRONG above)")
endif()
if(redirected_not_asked)
  # The last line, and only behind everything that could fail: ctest reads
  # it as "skipped" (SKIP_REGULAR_EXPRESSION, CMakeLists.txt).
  message(STATUS "SKIPPED: in part. ${redirected_not_asked}: the step redirected was not "
    "asked. Everything else of this test was asked and holds")
  return()
endif()
message(STATUS "as a subdirectory the project gives the target shewchuk::predicates as it "
  "did, reads its own files and none of the consumer's, and installs nothing of its own; with "
  "SHEWCHUK_INSTALL=ON it installs the seven files of the package next to the consumer's; "
  "either way a consumer reads the version of the project in ${package_name}_VERSION; an "
  "installed package does not report itself as found in a build that compiles the library "
  "itself; and a build that redirects find_package() to the project gets the answers of the "
  "installed package to its requests for a version")
