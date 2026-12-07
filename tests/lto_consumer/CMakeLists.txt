# A consumer of the library that asks for link-time optimization. Not a part
# of the project's own build: the test library.consumer_lto configures and
# builds it (Check.cmake in this directory), once per way of asking, and
# looks at the objects that the target shewchuk_predicates is then made of.
#
#   cmake -S tests/lto_consumer -B <directory> -DSHEWCHUK_ROOT=<the repository>
#         -DSHEWCHUK_CONSUMER_REQUEST=ipo|flags|options
#
#   ipo      CMAKE_INTERPROCEDURAL_OPTIMIZATION is ON, set before the library
#            is added, so that it holds for every target, the library's among
#            them;
#   flags    -flto stands in CMAKE_C_FLAGS and CMAKE_CXX_FLAGS, which are the
#            flags of every target too;
#   options  add_compile_options(-fno-lto) and then
#            add_compile_options(-flto), in front of the library: a consumer
#            that gives the project's own option first and then asks. CMake
#            drops an option that the options of a target have already and
#            keeps the first, so the project's -fno-lto, given as a single
#            option, was dropped behind these two, and the consumer's -flto
#            had the last word (issue #125). The project gives it as a group
#            (cmake/StrictFloatingPoint.cmake, shewchuk_option_group()).
#
# The library is taken as the README says, with add_subdirectory(), and
# nothing of it is changed. The consumer's own code is one object
# (own.cpp), compiled as the consumer asks: the control of the test, which
# must be compiled for link-time optimization.
cmake_minimum_required(VERSION 3.20)
project(shewchuk_lto_consumer LANGUAGES C CXX)

if(SHEWCHUK_CONSUMER_REQUEST STREQUAL "ipo")
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
elseif(SHEWCHUK_CONSUMER_REQUEST STREQUAL "flags")
  string(APPEND CMAKE_C_FLAGS " -flto")
  string(APPEND CMAKE_CXX_FLAGS " -flto")
elseif(SHEWCHUK_CONSUMER_REQUEST STREQUAL "options")
  add_compile_options(-fno-lto)
  add_compile_options(-flto)
else()
  message(FATAL_ERROR "SHEWCHUK_CONSUMER_REQUEST must be ipo, flags or options, and is "
    "'${SHEWCHUK_CONSUMER_REQUEST}'")
endif()

add_subdirectory("${SHEWCHUK_ROOT}" shewchuk)

add_library(shewchuk_lto_consumer_own OBJECT own.cpp)
target_link_libraries(shewchuk_lto_consumer_own PRIVATE shewchuk::predicates)

# For the test: which files the two targets are made of.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/objects-$<CONFIG>.cmake" CONTENT
"set(library_objects \"$<TARGET_OBJECTS:shewchuk_predicates>\")
set(own_objects \"$<TARGET_OBJECTS:shewchuk_lto_consumer_own>\")
")
