# What `cmake --install` installs: the static library, its two public headers
# and a CMake package, so that a project elsewhere writes
#
#   find_package(shewchuk_revisited CONFIG REQUIRED)
#   target_link_libraries(my_target PRIVATE shewchuk::predicates)
#
# and gets the target name it gets with add_subdirectory(). Read by the
# top-level CMakeLists.txt behind the library's directory, and only with
# SHEWCHUK_INSTALL (ON where the project is the top-level one, OFF where it
# is a subdirectory of another: a consumer's `cmake --install` installs
# nothing of this project unless the consumer asks). docs/building.md, "The
# installed package".
#
# Why it matters for exactness. The library is exact only when its two
# sources are compiled by the project's own CMake files with the project's
# floating-point options. An installed library is compiled once, in the
# project's own tree, and a consumer of the package compiles nothing of it:
# the consumer's flags, forced includes and include directories (issue #125)
# never stand on the command line of the library's sources. So what is
# installed is the archive of the build tree, member for member its objects,
# and nothing that a consumer compiles but the two headers, whose C++ part
# forwards and does no arithmetic.
#
# The name of the package is the name of the project, shewchuk_revisited. It
# is the name that the README gives FetchContent_Declare(), so one name
# stands for both ways of taking the library (with FIND_PACKAGE_ARGS, CMake
# 3.24, that declaration takes an installed package where there is one), and
# it does not claim "shewchuk" or "predicates" for a library that is neither
# the 1996 code nor the only port of it.
#
# The version. The package states the version of the project, the one that
# project() names in the top-level CMakeLists.txt, in a version file next to
# the configuration file (write_basic_package_version_file(), below, which
# also says what the file compares of the consumer's target and what it
# cannot). A find_package() without a version finds the package; one with a
# version is answered by that file.
#
# What is installed (GNUInstallDirs; seven files for one configuration):
#   <libdir>/shewchuk_revisited/<config>/<the archive>   the target shewchuk_predicates
#   <includedir>/shewchuk/predicates.h
#   <includedir>/shewchuk/predicates_1996.h
#   <libdir>/cmake/shewchuk_revisited/shewchuk_revisited-config.cmake
#   <libdir>/cmake/shewchuk_revisited/shewchuk_revisited-config-version.cmake
#   <libdir>/cmake/shewchuk_revisited/shewchuk_revisited-targets.cmake
#   <libdir>/cmake/shewchuk_revisited/shewchuk_revisited-targets-<config>.cmake
# and nothing else: not the 1996 file or its library, no test or benchmark
# program, none of the test-only builds of the library, nothing of src/. No
# other file of the project has an install rule. The test library.package
# fails on a file more or less.
#
# A second configuration installed to the same prefix (another tree, or
# `cmake --install <tree> --config <other>` of a tree with several) adds two
# files, the eighth and the ninth: its archive, in the directory of its own
# name, and its shewchuk_revisited-targets-<config>.cmake, which names that
# archive. The other five are the same files for every configuration. So
# each configuration keeps its own objects, and a consumer links those of
# its own configuration (shewchuk_archive_directory, below, says what
# happened without the directory).
#
# What the installed target carries: the archive and the include directory.
# No compile option, no definition, no link option, no library to link: the
# floating-point options are those of the compiled objects, not of the code
# that calls them.
#
# The installed tree can be moved: its files name each other relative to
# themselves, as long as the destinations are relative, which GNUInstallDirs'
# are unless the user gives absolute ones.
#
# No pkg-config file. All such a file could say is where the archive and the
# headers are, and a build that reads it has no way of learning that the
# archive is C++ and wants the C++ compiler for the link; a "Cflags:" line
# is also where a later hand would put an option, which is what this package
# must never give a consumer.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# A sanitizer build and a fuzzing build are test configurations: their
# objects are instrumented, need a run-time library that the package does
# not name (the sanitizer's; the coverage callbacks of the fuzzing engine),
# and are not the code that the project measures. Refused when the tree is
# installed, in front of every other rule, so that no file is copied; not
# when it is configured, so that such a tree configures and builds as it did
# (the legs of the CI that test it configure with the defaults).
#
# A fuzzing build is refused for what it is, whatever SHEWCHUK_SANITIZE
# says. With -DSHEWCHUK_SANITIZE=none it has no sanitizer, and its library
# is instrumented all the same: tests/fuzz/CMakeLists.txt, which is read
# behind this file, gives the shipped target -fsanitize=fuzzer-no-link as a
# private option, which no interface property shows. Such a tree was
# installed, and what linked its archive did not link
# ("___sanitizer_cov_8bit_counters_init", an undefined symbol).
set(shewchuk_test_configuration "")
if(SHEWCHUK_BUILD_FUZZER)
  set(shewchuk_test_configuration "a fuzzing build (SHEWCHUK_BUILD_FUZZER=ON")
  if(SHEWCHUK_SANITIZE)
    string(APPEND shewchuk_test_configuration ", SHEWCHUK_SANITIZE=${SHEWCHUK_SANITIZE})")
  else()
    string(APPEND shewchuk_test_configuration ", without a sanitizer)")
  endif()
elseif(SHEWCHUK_SANITIZE)
  set(shewchuk_test_configuration "a sanitizer build (SHEWCHUK_SANITIZE=${SHEWCHUK_SANITIZE})")
endif()
if(shewchuk_test_configuration)
  install(CODE "message(FATAL_ERROR \"shewchuk-revisited: this build tree is ${shewchuk_test_configuration}, a test configuration, and is not installed: its library is instrumented and is not the library that the project ships. Configure a tree without that option and install it.\")")
  return()
endif()

# The installed target must give the code that links it nothing but the
# archive and the include directory. Asked when the tree is generated, of
# the target as it then is, and refused when the tree is installed, in front
# of every other rule: whatever has given the target an interface option by
# then (a line of this project that should have said PRIVATE; a consumer
# that changes the target of a subdirectory; a coverage tree,
# SHEWCHUK_COVERAGE, whose instrumented library tells what links it to link
# clang's profile run-time, and which is a test configuration like a
# sanitizer build) would otherwise hand that option to every consumer of
# the package.
install(CODE "
set(shewchuk_interface \"\")
foreach(property IN ITEMS
    \"INTERFACE_COMPILE_OPTIONS=$<JOIN:$<TARGET_PROPERTY:shewchuk_predicates,INTERFACE_COMPILE_OPTIONS>, >\"
    \"INTERFACE_COMPILE_DEFINITIONS=$<JOIN:$<TARGET_PROPERTY:shewchuk_predicates,INTERFACE_COMPILE_DEFINITIONS>, >\"
    \"INTERFACE_COMPILE_FEATURES=$<JOIN:$<TARGET_PROPERTY:shewchuk_predicates,INTERFACE_COMPILE_FEATURES>, >\"
    \"INTERFACE_LINK_OPTIONS=$<JOIN:$<TARGET_PROPERTY:shewchuk_predicates,INTERFACE_LINK_OPTIONS>, >\")
  if(NOT property MATCHES \"=$\")
    string(APPEND shewchuk_interface \"\\n  \${property}\")
  endif()
endforeach()
if(shewchuk_interface)
  message(FATAL_ERROR \"shewchuk-revisited: this build tree is not installed. Its library would give the code that links it\${shewchuk_interface}\\nand the installed target must bring nothing but the archive and the include directory: the floating-point options are those of the library's own objects, and a caller is compiled with its own. A coverage tree (SHEWCHUK_COVERAGE) is such a tree, and a test configuration. Configure a tree without that and install it.\")
endif()
")

set(shewchuk_package_directory "${CMAKE_INSTALL_LIBDIR}/cmake/shewchuk_revisited")

# The private link dependencies of the library stay in the build tree.
#
# The library links three INTERFACE libraries privately, for their compile
# options (shewchuk_strict_fp, shewchuk_sanitize,
# shewchuk_kept_out_of_callers; src/CMakeLists.txt). For a static library
# CMake writes a private dependency into the link interface as well, as
# $<LINK_ONLY:...>, because what links an archive may have to link what the
# archive needs; an export then has to name those targets, and they would
# have to be installed with it. These three are nothing to link: sets of
# compile options for the two sources, which are compiled by the time
# anything is installed. So the entries are put inside
# $<BUILD_INTERFACE:...>: in the build tree the link interface is what it
# was, entry for entry, and the export has none. The lines of
# src/CMakeLists.txt that link them, and with them the command line of the
# two sources, are untouched.
#
# Only those three. Anything else in the link interface is a dependency that
# a consumer of the package may really need, and wrapping it would drop it
# without a word: the configuration stops and names it.
get_target_property(shewchuk_link_interface shewchuk_predicates INTERFACE_LINK_LIBRARIES)
if(shewchuk_link_interface)
  foreach(entry IN LISTS shewchuk_link_interface)
    if(NOT entry MATCHES
        "^\\$<LINK_ONLY:(shewchuk_strict_fp|shewchuk_sanitize|shewchuk_kept_out_of_callers)>$")
      message(FATAL_ERROR
        "The link interface of shewchuk_predicates has the entry\n  ${entry}\n"
        "which is not one of the three private INTERFACE libraries that give the library "
        "its compile options. cmake/InstallPackage.cmake keeps those three out of the "
        "installed package; it does not know what the package has to say about this one. "
        "Decide that there: a dependency that a consumer of the installed library needs "
        "must be found by the package's configuration file and named in the export.")
    endif()
  endforeach()
  set_property(TARGET shewchuk_predicates PROPERTY INTERFACE_LINK_LIBRARIES
    "$<BUILD_INTERFACE:${shewchuk_link_interface}>")
endif()

# The archive of a configuration has a directory of that configuration's
# name: <libdir>/shewchuk_revisited/release/, .../debug/, and so on.
#
# The export has one file per installed configuration
# (shewchuk_revisited-targets-<config>.cmake), which is CMake's way of
# keeping several in one prefix: the Debug and the Release library that a
# consumer with a generator of several configurations links, one in each
# of its own (with MSVC the two are not interchangeable: their objects ask
# for different run-time libraries). With one
# place for the archive of every configuration, the second installation
# wrote over the archive of the first, and both of those files named it: a
# Release tree and then a Debug tree installed to one prefix left one
# archive, the Debug objects, and a consumer built in Release linked them
# without a word. So the place names the configuration, and no two can
# share a file. The name is the one that CMake gives the file of the export:
# lower case, and "noconfig" where the tree has no configuration (a
# subdirectory of a consumer that sets no CMAKE_BUILD_TYPE).
#
# Only where the archive is installed. In the build tree the archive has
# the name and the place it had, and so has every object.
set(shewchuk_archive_directory
  "${CMAKE_INSTALL_LIBDIR}/shewchuk_revisited/$<IF:$<STREQUAL:$<CONFIG>,>,noconfig,$<LOWER_CASE:$<CONFIG>>>")

target_include_directories(shewchuk_predicates INTERFACE
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
install(TARGETS shewchuk_predicates EXPORT shewchuk_revisited-targets
  ARCHIVE DESTINATION "${shewchuk_archive_directory}")
install(FILES
  "${PROJECT_SOURCE_DIR}/include/shewchuk/predicates.h"
  "${PROJECT_SOURCE_DIR}/include/shewchuk/predicates_1996.h"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/shewchuk")
install(EXPORT shewchuk_revisited-targets NAMESPACE shewchuk::
  DESTINATION "${shewchuk_package_directory}")
configure_package_config_file(
  "${PROJECT_SOURCE_DIR}/cmake/shewchuk_revisited-config.cmake.in"
  "${PROJECT_BINARY_DIR}/shewchuk_revisited-config.cmake"
  INSTALL_DESTINATION "${shewchuk_package_directory}"
  NO_SET_AND_CHECK_MACRO)

# The version file: what find_package() reads before the configuration file,
# to decide whether this package answers the request.
#
# The version is the project's (PROJECT_VERSION: this file is read by the
# project's own CMakeLists.txt, also where the project is a subdirectory of
# another), and no number is written here, nor in this comment: the version
# is X.Y.Z below.
#
# The compatibility is that of the major version (SameMajorVersion): the
# package answers a request for its own version or an older one of the same
# major version, and no other. A consumer that asks for X.Y gets X.Y.Z and
# every later release of the major version X, and is refused the major
# version X+1; one that asks for the minor version Y+1 is refused X.Y.Z.
# That is the promise the version makes (docs/building.md, "The version"):
# within a major version the nine functions, the two headers, the name of
# the package and the name of the target stay what a caller wrote its code
# and its find_package() for, and a release that takes one of them away or
# changes what one of them means is the next major version. Not
# AnyNewerVersion, which would hand a consumer written for one major
# version the next, which may have dropped what it calls; not
# SameMinorVersion or ExactVersion, which would refuse a consumer the later
# release of its major version that it can use unchanged. A range needs
# both of its ends in this major version (X.Y...<(X+1) is answered,
# X.Y...(X+1) is not): that is CMake's rule for this compatibility. An
# exact request is answered only for the three numbers as project() has
# them (X.Y.Z EXACT, and not X.Y EXACT): CMake's file compares the two
# texts. The test library.package asks all of these of the installed
# package.
#
# The architecture. The archive is machine code for one target, so the file
# is not written with ARCH_INDEPENDENT, and it then compares the one thing
# that CMake's file can: the size of a pointer of the consumer's target
# (CMAKE_SIZEOF_VOID_P) with the size in this tree. A consumer for a 32-bit
# target does not find a 64-bit installation, and the other way round; CMake
# names the file with "(64bit)" or "(32bit)" behind the version. What it
# cannot tell: two targets whose pointers have one size. A consumer for
# x86-64 finds an installation for arm64, and fails at its link, where the
# linker names the architecture (docs/building.md, "What the package does
# not cover", has the measurement). A check of the processor's name was not
# added: CMake has no name for the target that is the same in the tree that
# installs and in the tree that finds (under CMAKE_OSX_ARCHITECTURES=x86_64
# on an arm64 machine CMAKE_SYSTEM_PROCESSOR is still "arm64", and "arm64",
# "aarch64" and "ARM64" are one processor), and a package that refuses its
# own target is worse than a link that fails with the reason. A consumer
# that has enabled no language has no pointer size, and nothing is compared
# for it.
write_basic_package_version_file(
  "${PROJECT_BINARY_DIR}/shewchuk_revisited-config-version.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY SameMajorVersion)
install(FILES
  "${PROJECT_BINARY_DIR}/shewchuk_revisited-config.cmake"
  "${PROJECT_BINARY_DIR}/shewchuk_revisited-config-version.cmake"
  DESTINATION "${shewchuk_package_directory}")

# Said when the tree is installed, behind the last file: the installed
# archive holds LLVM bitcode. That is what a clang makes of the library when
# whoever builds it asks for link-time optimization (-flto among the flags,
# CMAKE_INTERPROCEDURAL_OPTIMIZATION), which the project lets a user do with
# a clang and never does with GCC (src/CMakeLists.txt). Such an archive is
# installed, and it is not what the package is for: its machine code is made
# by the link of the program that consumes it, with the options of that link
# (docs/building.md, "What the package does not cover"). A warning and not a
# refusal: what a build with a clang may ask for was decided with issue
# #126, and is not changed here. Read in the objects that the archive is
# made of, by their first four bytes: bitcode, bare or in Apple's wrapper.
install(CODE "
foreach(shewchuk_object IN ITEMS \"$<JOIN:$<TARGET_OBJECTS:shewchuk_predicates>,\" \">\")
  if(EXISTS \"\${shewchuk_object}\")
    file(READ \"\${shewchuk_object}\" shewchuk_magic LIMIT 4 HEX)
    if(shewchuk_magic MATCHES \"^(4243c0de|dec0170b)$\")
      message(WARNING \"shewchuk-revisited: the installed archive holds LLVM bitcode, not machine code: this build of the library was asked for link-time optimization. The code of the predicates is then made when a program is linked, by that link and with its options, and the installed library is not out of reach of them. The default build has no link-time optimization, and that is the build to install (docs/building.md, 'What the package does not cover').\")
      break()
    endif()
  endif()
endforeach()
")
