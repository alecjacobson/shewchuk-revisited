# The installed package and the standard a caller needs (issues #29 and #150;
# cmake/InstallPackage.cmake; docs/building.md, "The installed package").
# This directory depends on the rest of the test suite only through
# shewchuk_add_test().
#
#   library.package            `cmake --install` of this tree to a prefix
#                              installs exactly the seven files of the
#                              package (the archive, in a directory of the
#                              name of its configuration, the two public
#                              headers, the configuration file, the version
#                              file and the two files of the export); the
#                              members of the installed
#                              archive are, byte for byte, the objects of
#                              this tree's library; the installed target
#                              has its include directory and no other
#                              interface property; no installed file names
#                              the build tree, the source tree or the
#                              prefix; an installation with DESTDIR gives
#                              the same files. A second configuration of
#                              the library, built in the scratch directory
#                              and installed to the same prefix, adds its
#                              own archive and its own file of the export,
#                              and each archive keeps the objects of its
#                              own tree. Then the prefix is moved, and a
#                              consumer project (consumer/) that finds the
#                              package and links shewchuk::predicates is
#                              configured, built and run against it: a C++
#                              and a C program, compiled with the strictest
#                              warnings of the compiler as errors and with
#                              -ffast-math -ffp-contract=fast (/fp:fast),
#                              link the archive of their own configuration
#                              and return the exact sign on twelve
#                              near-degenerate inputs each, which an exact
#                              oracle in another language computes again.
#                              The package states the version of the
#                              project: the consumer reads it, asks for it
#                              in the ways listed below (package_requests),
#                              and each request gets the answer listed
#                              there; a consumer whose pointers have
#                              another size is refused (Check.cmake). In a
#                              sanitizer build, a
#                              fuzzing build and a coverage tree, which are
#                              not installed: that `cmake --install` stops
#                              at the project's message and installs
#                              nothing.
#   library.package_subdirectory
#                              a consumer that takes the project with
#                              add_subdirectory() and has an install rule of
#                              its own (subdirectory/): the target is the
#                              alias shewchuk::predicates with the
#                              properties it had; `cmake --install` of the
#                              consumer's tree installs the consumer's own
#                              file and nothing of the library; and with
#                              -DSHEWCHUK_INSTALL=ON also the seven files
#                              of the package (that consumer takes the
#                              project with FetchContent_MakeAvailable()).
#                              Either consumer reads the version of the
#                              project in shewchuk_revisited_VERSION. The
#                              project reads none of the
#                              consumer's own modules of the names of its
#                              files; a find_package() of an installed
#                              package behind the add_subdirectory() is
#                              not found, with the reason; and a consumer
#                              that declares the project with
#                              OVERRIDE_FIND_PACKAGE, so that its
#                              find_package() is answered by the project
#                              itself (CMake 3.24), reads the version
#                              behind its first find_package() and gets,
#                              for every request listed below, the answer
#                              of the installed package
#                              (CheckSubdirectory.cmake).
#   library.header_standards   the two public headers in every standard a
#                              caller can have: compile-only rows for C++11,
#                              C++14, C++17, C++20, C++23 and C++26, and for
#                              C99, C11, C17 and C23, where the compiler has
#                              them, with the strictest warnings as errors.
#                              One source per language names every function
#                              and every constant of both headers; another
#                              uses the constants where the language asks
#                              for a constant expression (a case label, an
#                              array bound, a template argument, an
#                              enumerator). And, read in the text of the
#                              headers: every inline function, which a
#                              caller compiles with its own flags, is one
#                              call of the library's function of its name
#                              or empty (CheckHeader.cmake, header/).
#   negative_control.header_standards
#                              the same rows on a copy of the headers in
#                              which the constants are `inline constexpr`
#                              in every standard, as they were: the rows of
#                              C++11 and C++14 must fail at the header, and
#                              no other row.
#
# The scripts get what they need to know of this tree from a file that is
# written when the tree is generated, one per configuration.
if(CMAKE_INSTALL_LIBDIR)
  set(package_libdir "${CMAKE_INSTALL_LIBDIR}")
  set(package_includedir "${CMAKE_INSTALL_INCLUDEDIR}")
else()
  set(package_libdir "")
  set(package_includedir "")
endif()

# The three kinds of tree that are not installed. Said here a second time,
# and not read from cmake/InstallPackage.cmake: the test fails if that file
# stops refusing one of them, and if it refuses a tree that ships.
set(package_not_installable "")
set(package_not_installable_says "")
if(SHEWCHUK_BUILD_FUZZER)
  # With every value of SHEWCHUK_SANITIZE, "none" among them: the library of
  # a fuzzing build has the coverage instrumentation of the engine
  # (../fuzz/CMakeLists.txt), with or without a sanitizer.
  set(package_not_installable "a fuzzing build (SHEWCHUK_BUILD_FUZZER=ON)")
  set(package_not_installable_says "a fuzzing build (SHEWCHUK_BUILD_FUZZER=ON")
elseif(SHEWCHUK_SANITIZE)
  set(package_not_installable "a sanitizer build (SHEWCHUK_SANITIZE=${SHEWCHUK_SANITIZE})")
  set(package_not_installable_says "${package_not_installable}")
elseif(SHEWCHUK_COVERAGE)
  # Refused for what its library would give a consumer: the option that
  # links clang's profile run-time (../coverage/CMakeLists.txt).
  set(package_not_installable "a coverage tree (SHEWCHUK_COVERAGE)")
  set(package_not_installable_says "INTERFACE_LINK_OPTIONS=-fprofile-instr-generate")
endif()

# Where an object names the place of its compilation, so does the archive:
# with debug information (the directory of the compilation and the sources),
# and with MSVC and clang-cl in every configuration (the object names
# itself). Step 4 of Check.cmake then prints what it finds in the archive
# and requires it of the other six files.
set(package_archive_names_paths "")
if(SHEWCHUK_FP_COMPILER_KIND MATCHES "^(msvc|clang-cl)$")
  set(package_archive_names_paths
    "an object of this compiler names its own file, in every configuration")
else()
  set(package_archive_names_paths
    "$<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:its objects have debug information (the directory of the compilation and the names of the sources)>")
  if("${CMAKE_CXX_FLAGS}" MATCHES "(^| )-g")
    set(package_archive_names_paths
      "its objects have debug information (the directory of the compilation and the names of the sources)")
  endif()
endif()

set(package_emulator "")
if(CMAKE_CROSSCOMPILING AND CMAKE_CROSSCOMPILING_EMULATOR)
  set(package_emulator "${CMAKE_CROSSCOMPILING_EMULATOR}")
endif()
set(package_python "")
if(Python3_FOUND)
  set(package_python "${Python3_EXECUTABLE}")
endif()

# The requests for a version that the consumer of library.package makes of
# the installed package, each as the arguments that stand behind the name in
# find_package(), and the answer each must get. They are made of the
# project's version, so that they follow it, and no version is written
# here. For the version X.Y.Z:
#   found     X, X.Y, X.Y.Z; X.Y.Z EXACT; the range X.Y...<(X+1), which is
#             "this minor version or a later one of this major version";
#   refused   X.(Y+1), a minor version that is not out; X+1, the next major
#             version; X.Y EXACT: CMake's version file answers an exact
#             request only for the version as the project writes it, three
#             numbers; the range X.Y...(X+1), which includes the next
#             major version: CMake's file wants both ends of a range in
#             the major version of the package; and, where X is not 0,
#             X-1, the major version before this one: that request is what
#             a consumer of this major version will make of the next, and
#             it is the row that tells this compatibility from "any newer
#             version".
# (A request without a version is the consumer's first, and is found.)
# docs/building.md, "The version", has them as a table, and the test
# release.version (../release/CMakeLists.txt) requires that table, and
# every versioned find_package() of README.md and docs/, to be of these.
math(EXPR package_next_minor "${PROJECT_VERSION_MINOR} + 1")
math(EXPR package_next_major "${PROJECT_VERSION_MAJOR} + 1")
set(package_this_minor "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
set(package_requests_found
  "${PROJECT_VERSION_MAJOR}"
  "${package_this_minor}"
  "${PROJECT_VERSION}"
  "${PROJECT_VERSION} EXACT"
  "${package_this_minor}...<${package_next_major}")
set(package_requests_refused
  "${PROJECT_VERSION_MAJOR}.${package_next_minor}"
  "${package_next_major}"
  "${package_this_minor} EXACT"
  "${package_this_minor}...${package_next_major}")
if(PROJECT_VERSION_MAJOR GREATER 0)
  math(EXPR package_previous_major "${PROJECT_VERSION_MAJOR} - 1")
  list(APPEND package_requests_refused "${package_previous_major}")
endif()
# For the directory of the documents' tests, which is read behind this one.
set(SHEWCHUK_PACKAGE_REQUESTS_FOUND "${package_requests_found}" PARENT_SCOPE)
set(SHEWCHUK_PACKAGE_REQUESTS_REFUSED "${package_requests_refused}" PARENT_SCOPE)

set(package_facts "${CMAKE_CURRENT_BINARY_DIR}/facts-$<CONFIG>.cmake")
file(GENERATE OUTPUT "${package_facts}" CONTENT
"# Written by tests/package/CMakeLists.txt: what the scripts of that directory
# need to know of this tree.
set(ROOT [==[${PROJECT_SOURCE_DIR}]==])
set(BUILD_DIR [==[${PROJECT_BINARY_DIR}]==])
set(CONFIG [==[$<CONFIG>]==])
set(VERSION [==[${PROJECT_VERSION}]==])
set(REQUESTS_FOUND [==[${package_requests_found}]==])
set(REQUESTS_REFUSED [==[${package_requests_refused}]==])
set(SIZEOF_VOID_P [==[${CMAKE_SIZEOF_VOID_P}]==])
set(INSTALL_RULES [==[${SHEWCHUK_INSTALL}]==])
set(NOT_INSTALLABLE [==[${package_not_installable}]==])
set(NOT_INSTALLABLE_SAYS [==[${package_not_installable_says}]==])
set(INSTALL_PREFIX [==[${CMAKE_INSTALL_PREFIX}]==])
set(LIBDIR [==[${package_libdir}]==])
set(INCLUDEDIR [==[${package_includedir}]==])
set(ARCHIVE_NAME [==[$<TARGET_FILE_NAME:shewchuk_predicates>]==])
set(OBJECTS [==[$<TARGET_OBJECTS:shewchuk_predicates>]==])
set(ARCHIVE_NAMES_PATHS [==[${package_archive_names_paths}]==])
set(GENERATOR [==[${CMAKE_GENERATOR}]==])
set(MAKE_PROGRAM [==[${CMAKE_MAKE_PROGRAM}]==])
set(GENERATOR_TOOLSET [==[${CMAKE_GENERATOR_TOOLSET}]==])
set(GENERATOR_PLATFORM [==[${CMAKE_GENERATOR_PLATFORM}]==])
set(C_COMPILER [==[${CMAKE_C_COMPILER}]==])
set(CXX_COMPILER [==[${CMAKE_CXX_COMPILER}]==])
set(C_FLAGS [==[${CMAKE_C_FLAGS}]==])
set(CXX_FLAGS [==[${CMAKE_CXX_FLAGS}]==])
set(EXE_LINKER_FLAGS [==[${CMAKE_EXE_LINKER_FLAGS}]==])
set(KIND [==[${SHEWCHUK_FP_COMPILER_KIND}]==])
set(COMPILER_ID [==[${CMAKE_CXX_COMPILER_ID}]==])
set(TOOLCHAIN_FILE [==[${CMAKE_TOOLCHAIN_FILE}]==])
set(CROSSCOMPILING [==[${CMAKE_CROSSCOMPILING}]==])
set(SYSTEM_NAME [==[${CMAKE_SYSTEM_NAME}]==])
set(SYSTEM_PROCESSOR [==[${CMAKE_SYSTEM_PROCESSOR}]==])
set(EMULATOR [==[${package_emulator}]==])
set(OSX_ARCHITECTURES [==[${CMAKE_OSX_ARCHITECTURES}]==])
set(PYTHON [==[${package_python}]==])
")

if(SHEWCHUK_INSTALL)
  shewchuk_add_test(library.package
    "${CMAKE_COMMAND}" "-DFACTS=${package_facts}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/installed"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/Check.cmake")
else()
  # A tree of the project that was configured without install rules has
  # nothing to install.
  add_test(NAME library.package COMMAND "${CMAKE_COMMAND}" -E echo
    "SKIPPED: this tree was configured with SHEWCHUK_INSTALL=OFF and has no install rule")
  set_tests_properties(library.package PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

shewchuk_add_test(library.package_subdirectory
  "${CMAKE_COMMAND}" "-DFACTS=${package_facts}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/subdirectory"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckSubdirectory.cmake")

shewchuk_add_test(library.header_standards
  "${CMAKE_COMMAND}" "-DFACTS=${package_facts}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/header_standards"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckHeader.cmake")
shewchuk_add_test(negative_control.header_standards
  "${CMAKE_COMMAND}" "-DFACTS=${package_facts}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/header_standards_control"
  -DPLANT=inline-constexpr
  -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckHeader.cmake")

# A script cannot end with a status of its choice (shewchuk_add_test() reads
# 77 as "skipped"): where one of these has nothing to ask, or could not ask
# all of it, it prints a line that starts with "SKIPPED:" as its last one
# and ends successfully, and ctest reports the test as skipped and not as
# passed. The header rows for a compiler of a kind that the scripts have no
# options for; the consumer's programs in a cross-compiling tree that names
# no emulator (built, and not run); the consumer that redirects
# find_package() to the project, under a CMake older than 3.24, which has no
# such declaration. A script that fails has stopped in front of that line.
if(SHEWCHUK_INSTALL)
  set_tests_properties(library.package PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()
set_tests_properties(library.package_subdirectory library.header_standards
  negative_control.header_standards
  PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
