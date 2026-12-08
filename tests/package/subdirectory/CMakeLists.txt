# A consumer that takes the library as a subdirectory, as the README says,
# and has an install rule of its own. Not a part of the project's own build:
# the test library.package_subdirectory (../CheckSubdirectory.cmake)
# configures it and installs its trees.
#
#   cmake -S tests/package/subdirectory -B <directory> -DSHEWCHUK_ROOT=<the repository>
#         [-DSHEWCHUK_INSTALL=ON]
#         [-DSHEWCHUK_SUBDIRECTORY_BY_FETCHCONTENT=ON]
#         [-DSHEWCHUK_SUBDIRECTORY_FINDS_PACKAGE=ON -DCMAKE_PREFIX_PATH=<prefix>]
#
# Without the first option, `cmake --install` of this tree installs the
# consumer's own file and nothing of the library: the project creates no
# install rule where it is not the top-level project. With the option it
# also installs the library, its two headers and the package, the seven
# files that a tree of the project itself installs.
#
# With the second option the project is taken with
# FetchContent_MakeAvailable(), the other way that the README names, in the
# place of add_subdirectory(). Nothing is fetched: the content is the
# directory of the repository (FETCHCONTENT_SOURCE_DIR_SHEWCHUK_REVISITED,
# CMake's own way of handing FetchContent a directory that is there), so the
# test needs no network, and it is the tree at hand that is read.
cmake_minimum_required(VERSION 3.20)
project(shewchuk_subdirectory_consumer LANGUAGES C CXX)

# The consumer has CMake modules of its own, and three of them have the
# names of files of the library's project (modules/: InstallPackage,
# Sanitizers, StrictFloatingPoint). Its directory stands on the module path
# before the library's project is read, as a consumer's does. The project
# must read its own three files all the same.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/modules")

if(SHEWCHUK_SUBDIRECTORY_BY_FETCHCONTENT)
  include(FetchContent)
  set(FETCHCONTENT_SOURCE_DIR_SHEWCHUK_REVISITED "${SHEWCHUK_ROOT}")
  FetchContent_Declare(shewchuk_revisited SOURCE_DIR "${SHEWCHUK_ROOT}")
  FetchContent_MakeAvailable(shewchuk_revisited)
  set(taken_by "FetchContent_MakeAvailable()")
else()
  add_subdirectory("${SHEWCHUK_ROOT}" shewchuk)
  set(taken_by "add_subdirectory()")
endif()

install(FILES own.txt DESTINATION share/shewchuk_subdirectory_consumer)

# --- For the test -----------------------------------------------------------
set(facts "")

# The version of the project, as this directory can read it behind the line
# that added the project: the project hands it to the scope that added it,
# under the name that find_package() of the installed package sets.
string(APPEND facts
  "set(subdirectory_taken_by [==[${taken_by}]==])\n"
  "set(subdirectory_sees_version [==[${shewchuk_revisited_VERSION}]==])\n")

# Which of the consumer's own modules the library's project read: none.
get_property(modules_read GLOBAL PROPERTY shewchuk_subdirectory_consumer_modules_read)
string(APPEND facts "set(subdirectory_consumer_modules_read [==[${modules_read}]==])\n")

# A find_package() of the installed package behind the add_subdirectory()
# above, in a build that therefore has the target already: the library as
# this build compiles it. The installed package must not report itself as
# found there (the target would stay the one of this build, and what the
# README says of the package, that a project which finds it compiles nothing
# of it, would not hold).
if(SHEWCHUK_SUBDIRECTORY_FINDS_PACKAGE)
  find_package(shewchuk_revisited CONFIG QUIET)
  string(APPEND facts
    "set(subdirectory_find_found [==[${shewchuk_revisited_FOUND}]==])\n"
    "set(subdirectory_find_considered [==[${shewchuk_revisited_CONSIDERED_CONFIGS}]==])\n"
    "set(subdirectory_find_reason [==[${shewchuk_revisited_NOT_FOUND_MESSAGE}]==])\n")
endif()

# What the target is here: the name a consumer links, what it is an alias
# of, and what it gives a target that links it.
if(TARGET shewchuk::predicates)
  get_target_property(aliased shewchuk::predicates ALIASED_TARGET)
  string(APPEND facts "set(subdirectory_alias_of [==[${aliased}]==])\n")
  foreach(property TYPE INTERFACE_INCLUDE_DIRECTORIES INTERFACE_COMPILE_OPTIONS
      INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_FEATURES INTERFACE_LINK_OPTIONS
      INTERFACE_LINK_LIBRARIES)
    get_target_property(value shewchuk::predicates ${property})
    string(APPEND facts "set(subdirectory_sees_${property} [==[${value}]==])\n")
  endforeach()
else()
  string(APPEND facts "set(subdirectory_alias_of [==[]==])\n")
endif()
string(APPEND facts
  "set(subdirectory_install_option [==[${SHEWCHUK_INSTALL}]==])\n"
  "set(subdirectory_libdir [==[${CMAKE_INSTALL_LIBDIR}]==])\n"
  "set(subdirectory_includedir [==[${CMAKE_INSTALL_INCLUDEDIR}]==])\n")
# Written as they are: the properties are generator expressions, which a
# generated file would evaluate.
file(WRITE "${CMAKE_BINARY_DIR}/facts.cmake" "${facts}")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/facts-$<CONFIG>.cmake" CONTENT
"set(subdirectory_archive_name [==[$<TARGET_FILE_NAME:shewchuk_predicates>]==])
")
