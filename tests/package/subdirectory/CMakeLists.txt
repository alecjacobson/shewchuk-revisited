# A consumer that takes the library as a subdirectory, as the README says,
# and has an install rule of its own. Not a part of the project's own build:
# the test library.package_subdirectory (../CheckSubdirectory.cmake)
# configures it and installs its trees.
#
#   cmake -S tests/package/subdirectory -B <directory> -DSHEWCHUK_ROOT=<the repository>
#         [-DSHEWCHUK_INSTALL=ON]
#         [-DSHEWCHUK_SUBDIRECTORY_BY_FETCHCONTENT=ON]
#         [-DSHEWCHUK_SUBDIRECTORY_FINDS_PACKAGE=ON -DCMAKE_PREFIX_PATH=<prefix>]
#         [-DSHEWCHUK_SUBDIRECTORY_REDIRECTS_FIND_PACKAGE=ON
#          -DSHEWCHUK_SUBDIRECTORY_FIRST_REQUEST=<a request>
#          -DSHEWCHUK_PACKAGE_REQUESTS_FOUND=<requests> -DSHEWCHUK_PACKAGE_REQUESTS_REFUSED=<requests>]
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
#
# With SHEWCHUK_SUBDIRECTORY_REDIRECTS_FIND_PACKAGE (CMake 3.24 or newer)
# the project is declared with OVERRIDE_FIND_PACKAGE and never added by a
# line of this file: the first find_package(shewchuk_revisited ...) makes
# the content available, and that call and every later one is answered by
# what stands in CMAKE_FIND_PACKAGE_REDIRECTS_DIR. The requests for a
# version are the test's, as for the consumer of the installed package
# (../consumer/CMakeLists.txt): the first call, and two lists with "|"
# between the requests.
cmake_minimum_required(VERSION 3.20)
project(shewchuk_subdirectory_consumer LANGUAGES C CXX)

# The consumer has CMake modules of its own, and three of them have the
# names of files of the library's project (modules/: InstallPackage,
# Sanitizers, StrictFloatingPoint). Its directory stands on the module path
# before the library's project is read, as a consumer's does. The project
# must read its own three files all the same.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/modules")

if(SHEWCHUK_SUBDIRECTORY_REDIRECTS_FIND_PACKAGE)
  include(FetchContent)
  set(FETCHCONTENT_SOURCE_DIR_SHEWCHUK_REVISITED "${SHEWCHUK_ROOT}")
  FetchContent_Declare(shewchuk_revisited SOURCE_DIR "${SHEWCHUK_ROOT}" OVERRIDE_FIND_PACKAGE)
  # The first call of the build for the package, with a version, as the
  # README writes it for the installed package. It is this call that adds
  # the project: nothing above has.
  if(TARGET shewchuk_predicates)
    message(FATAL_ERROR "the project was added in front of the first find_package()")
  endif()
  string(REPLACE " " ";" first_request "${SHEWCHUK_SUBDIRECTORY_FIRST_REQUEST}")
  find_package(shewchuk_revisited ${first_request} CONFIG REQUIRED)
  set(taken_by "find_package() under OVERRIDE_FIND_PACKAGE")
elseif(SHEWCHUK_SUBDIRECTORY_BY_FETCHCONTENT)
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

# The requests for a version in a build whose find_package() is answered by
# the project itself. Each is asked as the consumer of the installed package
# asks it (../consumer/CMakeLists.txt): one that must be refused without
# QUIET, so that CMake's message for it is in what the configuration says.
if(SHEWCHUK_SUBDIRECTORY_REDIRECTS_FIND_PACKAGE)
  file(GLOB redirects RELATIVE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}"
    "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/*")
  list(SORT redirects)
  string(APPEND facts
    "set(redirected_first_request [==[${SHEWCHUK_SUBDIRECTORY_FIRST_REQUEST}]==])\n"
    "set(redirected_directory [==[${shewchuk_revisited_DIR}]==])\n"
    "set(redirected_redirects_directory [==[${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}]==])\n"
    "set(redirected_files [==[${redirects}]==])\n")
  string(REPLACE "|" ";" requests_found "${SHEWCHUK_PACKAGE_REQUESTS_FOUND}")
  string(REPLACE "|" ";" requests_refused "${SHEWCHUK_PACKAGE_REQUESTS_REFUSED}")
  set(index 0)
  foreach(request IN LISTS requests_found requests_refused)
    string(REPLACE " " ";" arguments "${request}")
    set(quiet QUIET)
    if(request IN_LIST requests_refused)
      set(quiet "")
    endif()
    unset(shewchuk_revisited_VERSION)
    find_package(shewchuk_revisited ${arguments} CONFIG ${quiet})
    string(APPEND facts
      "set(version_request_${index} [==[${request}]==])\n"
      "set(version_request_${index}_found [==[${shewchuk_revisited_FOUND}]==])\n"
      "set(version_request_${index}_version [==[${shewchuk_revisited_VERSION}]==])\n"
      "set(version_request_${index}_considered [==[${shewchuk_revisited_CONSIDERED_VERSIONS}]==])\n")
    math(EXPR index "${index} + 1")
  endforeach()
  string(APPEND facts "set(version_request_count [==[${index}]==])\n")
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
