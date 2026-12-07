# A consumer of the library with a floating-point flag of its own among the
# flags that hold for every target, the library's among them. Not a part of
# the project's own build: the test library.consumer_flags configures and
# builds it (Check.cmake in this directory), once per row of its table, and
# compares the objects that the target shewchuk_predicates is then made of
# with those of this same project without the flag.
#
#   cmake -S tests/consumer_flags -B <directory> -DSHEWCHUK_ROOT=<the repository>
#         [-DSHEWCHUK_CONSUMER_OPTIONS=<call>,<call>,...]
#
# The flag comes in by one of the ways a consumer has (issue #125). Four of
# them need nothing of this file, and Check.cmake gives them from outside:
# CMAKE_CXX_FLAGS, CMAKE_CXX_FLAGS_<CONFIG>, the environment variable
# CXXFLAGS, a toolchain file. The fifth is add_compile_options() in the
# directory that adds the library:
#
#   SHEWCHUK_CONSUMER_OPTIONS   calls of add_compile_options(), separated by
#                               ",", made in this order in front of
#                               add_subdirectory(). The arguments of one call
#                               are separated by "|".
#
# The library is taken as the README says, with add_subdirectory(), and
# nothing of it is changed. The consumer's own code is one object
# (own.cpp), compiled as the consumer asks: the control of the test, which
# must change with the flag.
cmake_minimum_required(VERSION 3.20)
project(shewchuk_flags_consumer LANGUAGES C CXX)

string(REPLACE "," ";" calls "${SHEWCHUK_CONSUMER_OPTIONS}")
foreach(call IN LISTS calls)
  string(REPLACE "|" ";" arguments "${call}")
  add_compile_options(${arguments})
endforeach()

add_subdirectory("${SHEWCHUK_ROOT}" shewchuk)

add_library(shewchuk_flags_consumer_own OBJECT own.cpp)
target_link_libraries(shewchuk_flags_consumer_own PRIVATE shewchuk::predicates)

# For the test: which files the two targets are made of.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/objects-$<CONFIG>.cmake" CONTENT
"set(library_objects \"$<TARGET_OBJECTS:shewchuk_predicates>\")
set(own_objects \"$<TARGET_OBJECTS:shewchuk_flags_consumer_own>\")
")
