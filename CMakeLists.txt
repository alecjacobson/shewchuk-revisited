cmake_minimum_required(VERSION 3.20)
# The version of the project, and the one place where it is written as a
# number. Whatever else states it reads it from here or is held to it by a
# test: the version file of the installed package
# (cmake/InstallPackage.cmake), the variable a consumer of a subdirectory
# reads and the version file of a build whose find_package() is answered by
# this directory (both below), and the tag and the version that README.md,
# CONTRIBUTING.md and the pages of docs/ name (the test release.version;
# CONTRIBUTING.md, "Releasing"). The public headers define no version macro
# (docs/building.md, "The version").
project(shewchuk_revisited VERSION 1.0.0 LANGUAGES C CXX)

# Is this the top-level project, or is it being consumed with
# add_subdirectory() / FetchContent?
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(shewchuk_is_top_level ON)
else()
  set(shewchuk_is_top_level OFF)
endif()

# The version, for a consumer that takes the project with add_subdirectory()
# or FetchContent: shewchuk_revisited_VERSION in the scope that added the
# directory, which is the name that find_package() of the installed package
# sets. (project() sets it in this directory alone. FetchContent_MakeAvailable()
# is a macro, so its caller is that scope; a consumer that adds the directory
# inside a function of its own has the variable in that function.)
#
# And for a build whose find_package(shewchuk_revisited ...) is answered by
# this directory: a FetchContent_Declare() with OVERRIDE_FIND_PACKAGE, or
# with FIND_PACKAGE_ARGS where no installed package was found (CMake 3.24).
# In front of the add_subdirectory(), FetchContent then writes a
# configuration file and a version file of the name of the declaration into
# CMAKE_FIND_PACKAGE_REDIRECTS_DIR, where every find_package() of that build
# looks first. Its version file states no version and accepts every request:
# a request for the next major version was found in such a build, an exact
# request for any version too, and each call left shewchuk_revisited_VERSION
# empty. CMake leaves the version to the project that is added (the
# documentation of FetchContent_MakeAvailable(): "it may choose to overwrite
# the generated config version file ... with one that also sets
# PACKAGE_VERSION"), so the project writes its own over that one: the file
# that the installed package has, with the compatibility that
# cmake/InstallPackage.cmake decides and explains, so that a request for a
# version gets one answer whichever way the library is taken. That covers
# the first find_package() of such a build as well, which makes the content
# available, and so reads this file, before it looks for a version file.
#
# Only where FetchContent has put its configuration file under the name of
# the package: a build that adds the directory and redirects nothing gets no
# file, and a declaration under another name is another package's name. An
# older CMake has no such directory and no such declaration. The
# compatibility is written here a second time and not read from the other
# call (that file is read only with SHEWCHUK_INSTALL): the requests of
# library.package hold the one, and the same requests, asked of such a build
# by library.package_subdirectory, hold this one.
if(NOT shewchuk_is_top_level)
  set(shewchuk_revisited_VERSION "${PROJECT_VERSION}" PARENT_SCOPE)
  if(CMAKE_FIND_PACKAGE_REDIRECTS_DIR
      AND EXISTS "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/shewchuk_revisited-config.cmake")
    include(CMakePackageConfigHelpers)
    write_basic_package_version_file(
      "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/shewchuk_revisited-config-version.cmake"
      VERSION "${PROJECT_VERSION}"
      COMPATIBILITY SameMajorVersion)
  endif()
endif()

if(shewchuk_is_top_level AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Tests are off by default for a consumer.
option(SHEWCHUK_BUILD_TESTS "Build the exactness test suite" ${shewchuk_is_top_level})
option(SHEWCHUK_DEEP_TESTS "Also register the deep (slow) test tier" OFF)
option(SHEWCHUK_REQUIRE_GMP "Fail the configuration if GMP is not found" OFF)
option(SHEWCHUK_BUILD_BENCH "Build the benchmark harness (needs the test suite)"
  ${shewchuk_is_top_level})
option(SHEWCHUK_BUILD_COMPARATORS
  "Download and build third-party exact predicates as comparators (docs/comparators.md)" OFF)
set(SHEWCHUK_SANITIZE "" CACHE STRING
  "Sanitizers for the library and the tests, e.g. address,undefined or thread")
option(SHEWCHUK_BUILD_FUZZER
  "Build the fuzz target (tests/fuzz): a build tree for fuzzing; needs clang with libFuzzer" OFF)
# Install rules are off by default for a consumer: its `cmake --install`
# installs nothing of this project unless it asks (cmake/InstallPackage.cmake).
option(SHEWCHUK_INSTALL
  "Create install rules: the static library, its two headers and the CMake package shewchuk_revisited"
  ${shewchuk_is_top_level})
if(SHEWCHUK_BUILD_FUZZER AND NOT SHEWCHUK_BUILD_TESTS)
  message(FATAL_ERROR "SHEWCHUK_BUILD_FUZZER needs SHEWCHUK_BUILD_TESTS: the fuzz target is "
    "built from the test suite")
endif()
# A fuzzing build has AddressSanitizer and UndefinedBehaviorSanitizer unless it
# names other sanitizers, or "none".
if(SHEWCHUK_BUILD_FUZZER AND SHEWCHUK_SANITIZE STREQUAL "")
  set(SHEWCHUK_SANITIZE "address,undefined")
elseif(SHEWCHUK_SANITIZE STREQUAL "none")
  set(SHEWCHUK_SANITIZE "")
endif()

# The project's own files are read by their paths, not by their names. A
# name is looked for along CMAKE_MODULE_PATH, where the directories of a
# consuming project stand in front of this one, and a consumer with a file
# of its own of that name there got its file read in the place of the
# project's. Measured, with Apple clang 21: InstallPackage.cmake, no install
# rule under SHEWCHUK_INSTALL=ON, without a word; Sanitizers.cmake (a
# common name), no target shewchuk_sanitize, and the consumer's link fails
# at a library of that name; StrictFloatingPoint.cmake, the library
# compiled without the project's options, and the same failure of the link.
# (library.package_subdirectory builds a consumer with three such files.)
list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include("${PROJECT_SOURCE_DIR}/cmake/StrictFloatingPoint.cmake")
include("${PROJECT_SOURCE_DIR}/cmake/Sanitizers.cmake")

# The pristine 1996 file lives here and is never edited.
set(SHEWCHUK_REFERENCE_DIR "${PROJECT_SOURCE_DIR}/reference")

if(shewchuk_is_top_level)
  add_subdirectory(baseline)
else()
  add_subdirectory(baseline EXCLUDE_FROM_ALL)
endif()

# The library: the modern port of the four adaptive predicates.
add_subdirectory(src)

# What `cmake --install` installs: the library, its two headers and the CMake
# package, and nothing of any other directory of the project.
if(SHEWCHUK_INSTALL)
  include("${PROJECT_SOURCE_DIR}/cmake/InstallPackage.cmake")
endif()

if(SHEWCHUK_BUILD_TESTS)
  enable_testing()
  if(SHEWCHUK_BUILD_COMPARATORS)
    add_subdirectory(comparators)
  endif()
  add_subdirectory(tools)
  add_subdirectory(tests)
  if(SHEWCHUK_BUILD_BENCH)
    add_subdirectory(bench)
  endif()
endif()
