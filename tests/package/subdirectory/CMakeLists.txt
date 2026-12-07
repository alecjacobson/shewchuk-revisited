# A consumer that takes the library as a subdirectory, as the README says,
# and has an install rule of its own. Not a part of the project's own build:
# the test library.package_subdirectory (../CheckSubdirectory.cmake)
# configures it twice and installs each tree.
#
#   cmake -S tests/package/subdirectory -B <directory> -DSHEWCHUK_ROOT=<the repository>
#         [-DSHEWCHUK_INSTALL=ON]
#
# Without the option, `cmake --install` of this tree installs the consumer's
# own file and nothing of the library: the project creates no install rule
# where it is not the top-level project. With the option it also installs
# the library, its two headers and the package, the six files that a tree
# of the project itself installs.
cmake_minimum_required(VERSION 3.20)
project(shewchuk_subdirectory_consumer LANGUAGES C CXX)

add_subdirectory("${SHEWCHUK_ROOT}" shewchuk)

install(FILES own.txt DESTINATION share/shewchuk_subdirectory_consumer)

# --- For the test -----------------------------------------------------------
# What the target is here: the name a consumer links, what it is an alias
# of, and what it gives a target that links it.
set(facts "")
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
