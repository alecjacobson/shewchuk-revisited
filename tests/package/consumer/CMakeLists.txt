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
# The version that the package states, as this request leaves it. (For the
# test: the requests further down change the variable.)
set(consumer_sees_version "${shewchuk_revisited_VERSION}")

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

# Requests for a version, which the version file of the package answers.
# Which ones, and the answer each must get, is the test's to say: it makes
# them of the project's version (../CMakeLists.txt, package_requests), and
# gives them here as the arguments that stand behind the name, in two
# variables, with "|" between the requests. One that must be refused is made
# without QUIET: what CMake then says is CMake's message for a consumer, and
# the test shows it. Behind everything above, which the requests must not
# disturb: the target is there already.
string(APPEND facts "set(consumer_sees_version [==[${consumer_sees_version}]==])\n")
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

# A consumer for a target whose pointers have another size than those of the
# installed archive. The version file compares CMAKE_SIZEOF_VOID_P, and that
# is all it can compare of the two targets. This project is built for the
# target of the archive, so it is told the other size for one request, in a
# scope of its own: what the file reads is that variable.
function(shewchuk_package_consumer_other_pointer_size)
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(CMAKE_SIZEOF_VOID_P 4)
  else()
    set(CMAKE_SIZEOF_VOID_P 8)
  endif()
  find_package(shewchuk_revisited CONFIG QUIET)
  set(other_pointer_size "${CMAKE_SIZEOF_VOID_P}" PARENT_SCOPE)
  set(other_pointer_size_found "${shewchuk_revisited_FOUND}" PARENT_SCOPE)
  set(other_pointer_size_considered "${shewchuk_revisited_CONSIDERED_VERSIONS}" PARENT_SCOPE)
endfunction()
shewchuk_package_consumer_other_pointer_size()
string(APPEND facts
  "set(consumer_pointer_size [==[${CMAKE_SIZEOF_VOID_P}]==])\n"
  "set(other_pointer_size [==[${other_pointer_size}]==])\n"
  "set(other_pointer_size_found [==[${other_pointer_size_found}]==])\n"
  "set(other_pointer_size_considered [==[${other_pointer_size_considered}]==])\n")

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
