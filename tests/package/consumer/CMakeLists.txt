# A consumer of the INSTALLED library: a project elsewhere that finds the
# CMake package and links the target, as the README says. Not a part of the
# project's own build: the test library.package (../Check.cmake) installs the
# build tree's library to a prefix, moves the prefix, and configures, builds
# and runs this project against it.
#
#   cmake -S tests/package/consumer -B <directory> -DCMAKE_PREFIX_PATH=<prefix>
#
# No language standard is set: the two programs are compiled in the
# compiler's own default (C++14 for MSVC and clang-cl, C++17 or later for GCC
# and clang), which is what a consumer without CMAKE_CXX_STANDARD gets. The
# test gives the flags: the strictest warnings of the compiler as errors, and
# -ffast-math -ffp-contract=fast (/fp:fast for MSVC), which reach the
# consumer's own two files and nothing of the library.
cmake_minimum_required(VERSION 3.20)
project(shewchuk_package_consumer LANGUAGES C CXX)

find_package(shewchuk_revisited CONFIG REQUIRED)

add_executable(shewchuk_package_consumer_cxx main.cpp)
target_link_libraries(shewchuk_package_consumer_cxx PRIVATE shewchuk::predicates)

# The C interface from a C file. The library is C++, so the program is linked
# by the C++ compiler: CMake chooses it by itself, because the imported
# target says which language its code is in.
add_executable(shewchuk_package_consumer_c main.c)
target_link_libraries(shewchuk_package_consumer_c PRIVATE shewchuk::predicates)

# --- For the test, and nothing a consumer needs ----------------------------
# What CMake knows of the imported target, and where the two programs are.
set(facts "")
foreach(property TYPE IMPORTED INTERFACE_INCLUDE_DIRECTORIES INTERFACE_COMPILE_OPTIONS
    INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_FEATURES INTERFACE_LINK_OPTIONS
    INTERFACE_LINK_LIBRARIES INTERFACE_LINK_DIRECTORIES INTERFACE_SOURCES
    INTERFACE_PRECOMPILE_HEADERS)
  get_target_property(value shewchuk::predicates ${property})
  string(APPEND facts "set(consumer_sees_${property} [==[${value}]==])\n")
endforeach()
# The configurations of the library that the prefix holds, and the archive
# of each: a prefix may hold several, and each has its own.
get_target_property(configurations shewchuk::predicates IMPORTED_CONFIGURATIONS)
string(APPEND facts "set(consumer_sees_IMPORTED_CONFIGURATIONS [==[${configurations}]==])\n")
foreach(configuration IN LISTS configurations)
  get_target_property(value shewchuk::predicates IMPORTED_LOCATION_${configuration})
  string(APPEND facts "set(consumer_sees_IMPORTED_LOCATION_${configuration} [==[${value}]==])\n")
endforeach()

# A request for a version. The package states none, so CMake finds its
# configuration file and does not accept it. Behind everything above, which
# it must not disturb: the target is there already.
find_package(shewchuk_revisited 1.0 CONFIG QUIET)
string(APPEND facts
  "set(versioned_request_found [==[${shewchuk_revisited_FOUND}]==])\n"
  "set(versioned_request_considered [==[${shewchuk_revisited_CONSIDERED_CONFIGS}]==])\n"
  "set(versioned_request_versions [==[${shewchuk_revisited_CONSIDERED_VERSIONS}]==])\n")

# A request for an optional component. The package has none, and an optional
# one that is not there does not fail the request: found, and with no reason
# for "not found" left in the variables of this directory. In front of the
# request below, which leaves one.
find_package(shewchuk_revisited CONFIG QUIET OPTIONAL_COMPONENTS exact)
string(APPEND facts
  "set(optional_component_request_found [==[${shewchuk_revisited_FOUND}]==])\n"
  "set(optional_component_request_reason [==[${shewchuk_revisited_NOT_FOUND_MESSAGE}]==])\n")

# And a request for a component. The package has none: not found, with the
# reason.
find_package(shewchuk_revisited CONFIG QUIET COMPONENTS exact)
string(APPEND facts
  "set(component_request_found [==[${shewchuk_revisited_FOUND}]==])\n"
  "set(component_request_reason [==[${shewchuk_revisited_NOT_FOUND_MESSAGE}]==])\n")

file(WRITE "${CMAKE_BINARY_DIR}/facts.cmake" "${facts}")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/facts-$<CONFIG>.cmake" CONTENT
"set(consumer_cxx_program [==[$<TARGET_FILE:shewchuk_package_consumer_cxx>]==])
set(consumer_c_program [==[$<TARGET_FILE:shewchuk_package_consumer_c>]==])
set(consumer_sees_location [==[$<TARGET_FILE:shewchuk::predicates>]==])
")
