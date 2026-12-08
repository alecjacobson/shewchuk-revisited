# What the scripts of this directory share (Check.cmake,
# CheckSubdirectory.cmake, CheckHeader.cmake). Each of them is run as
#
#   cmake -DFACTS=<file> -DWORK_DIR=<scratch directory> -P <script>
#
# where FACTS is the file that tests/package/CMakeLists.txt writes when the
# tree is generated: what the build is (its compilers, generator, flags and
# target), where its library is and what it is made of.

# The policies of the project. A script has none unless it says so: without
# this line a CMake older than 4.0 reads `while(TRUE)` as a loop on a
# variable named TRUE, which nothing has set.
cmake_minimum_required(VERSION 3.20)

if(NOT FACTS OR NOT EXISTS "${FACTS}")
  message(FATAL_ERROR "-DFACTS=<file> must name the file that tests/package/CMakeLists.txt "
    "writes (${FACTS})")
endif()
if(NOT WORK_DIR)
  message(FATAL_ERROR "-DWORK_DIR=<scratch directory> is missing")
endif()
include("${FACTS}")
set(package_name shewchuk_revisited)
set(package_source "${CMAKE_CURRENT_LIST_DIR}")

# --- The strictest warnings of the compiler, as errors ------------------------
# What a consumer's own file and the header rows are compiled with, so that a
# construct of a public header that a compiler has a warning for stops the
# compilation.
#
#   GCC       -Wall -Wextra -pedantic and the warnings below, which those
#             three leave out and which a header can trip (GCC has no option
#             for "every warning").
#   a clang   -Weverything, which is every warning that clang has, without
#             five that say nothing about a header:
#               -Wc++98-compat, -Wc++98-compat-pedantic   "constexpr is
#                   incompatible with C++98": the header is for C++11 on;
#               -Wpre-c++17-compat   "inline variables are incompatible with
#                   C++ standards before C++17", said in C++17 of the branch
#                   that the header takes only from C++17 on;
#               -Wunsafe-buffer-usage   a programming model without raw
#                   pointers: it reports the caller's own indexing and its
#                   calls of printf, and the library's interface is pointers
#                   to coordinates, as the 1996 code's;
#               -Wpoison-system-directories   about an include directory of
#                   the machine, not about a file.
#   MSVC, clang-cl   /W4.
# The lists are in the output of the tests.
function(package_strict_flags language out)
  set(flags "")
  if(KIND STREQUAL "gnu" AND COMPILER_ID MATCHES "^(Clang|AppleClang)$")
    set(flags -Weverything -Werror -Wno-unknown-warning-option -Wno-c++98-compat
      -Wno-c++98-compat-pedantic -Wno-pre-c++17-compat -Wno-unsafe-buffer-usage
      -Wno-poison-system-directories)
  elseif(KIND STREQUAL "gnu")
    set(flags -Wall -Wextra -pedantic -Werror -Wshadow -Wconversion -Wsign-conversion
      -Wdouble-promotion -Wundef -Wcast-qual -Wredundant-decls -Wformat=2)
    if(language STREQUAL "CXX")
      list(APPEND flags -Wold-style-cast -Wuseless-cast -Wzero-as-null-pointer-constant
        -Wextra-semi -Wmissing-declarations)
    else()
      list(APPEND flags -Wstrict-prototypes -Wmissing-prototypes -Wold-style-definition
        -Wc++-compat)
    endif()
  elseif(KIND STREQUAL "msvc" OR KIND STREQUAL "clang-cl")
    set(flags /W4 /WX)
  endif()
  set(${out} "${flags}" PARENT_SCOPE)
endfunction()

# --- Files of a directory, as paths below it -----------------------------------
function(package_files_below directory out)
  file(GLOB_RECURSE files LIST_DIRECTORIES false RELATIVE "${directory}" "${directory}/*")
  list(SORT files)
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# Where the archive of a configuration is installed, below the prefix: in a
# directory of that configuration's name, in lower case, as the file of the
# export that names it has it. Said here a second time, and not read from
# cmake/InstallPackage.cmake: two configurations that are installed to one
# prefix must not share a file.
function(package_archive_file out archive_name config)
  string(TOLOWER "${config}" lower_config)
  set(${out} "${LIBDIR}/${package_name}/${lower_config}/${archive_name}" PARENT_SCOPE)
endfunction()

# The files that the project installs, below the prefix, for the
# configurations named behind the name of the archive. Seven for one
# configuration: the archive, the two headers and the four files of the
# package (the configuration file, the version file and the two files of
# the export). Two more for each further one: its archive, and the file of
# the export that names it.
function(package_expected_files out archive_name)
  set(files
    "${INCLUDEDIR}/shewchuk/predicates.h"
    "${INCLUDEDIR}/shewchuk/predicates_1996.h"
    "${LIBDIR}/cmake/${package_name}/${package_name}-config.cmake"
    "${LIBDIR}/cmake/${package_name}/${package_name}-config-version.cmake"
    "${LIBDIR}/cmake/${package_name}/${package_name}-targets.cmake")
  foreach(config IN LISTS ARGN)
    string(TOLOWER "${config}" lower_config)
    package_archive_file(archive "${archive_name}" "${config}")
    list(APPEND files "${archive}"
      "${LIBDIR}/cmake/${package_name}/${package_name}-targets-${lower_config}.cmake")
  endforeach()
  list(SORT files)
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# --- A consumer project, configured for the target of this tree ---------------
# The arguments that give a consumer project the generator, the compilers and
# the target of the tree the test is run from (as tests/consumer_flags does).
function(package_toolchain_arguments out)
  set(arguments -G "${GENERATOR}")
  if(MAKE_PROGRAM)
    list(APPEND arguments "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
  endif()
  if(GENERATOR_TOOLSET)
    list(APPEND arguments -T "${GENERATOR_TOOLSET}")
  endif()
  if(GENERATOR_PLATFORM)
    list(APPEND arguments -A "${GENERATOR_PLATFORM}")
  endif()
  # A Visual Studio generator chooses the compilers itself, and a toolchain
  # file names them.
  if(TOOLCHAIN_FILE)
    list(APPEND arguments "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN_FILE}")
  elseif(NOT GENERATOR MATCHES "Visual Studio")
    list(APPEND arguments "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}")
  endif()
  if(CROSSCOMPILING AND NOT TOOLCHAIN_FILE)
    list(APPEND arguments "-DCMAKE_SYSTEM_NAME=${SYSTEM_NAME}"
      "-DCMAKE_SYSTEM_PROCESSOR=${SYSTEM_PROCESSOR}")
  endif()
  if(OSX_ARCHITECTURES)
    list(APPEND arguments "-DCMAKE_OSX_ARCHITECTURES=${OSX_ARCHITECTURES}")
  endif()
  if(EXE_LINKER_FLAGS)
    list(APPEND arguments "-DCMAKE_EXE_LINKER_FLAGS=${EXE_LINKER_FLAGS}")
  endif()
  set(${out} "${arguments}" PARENT_SCOPE)
endfunction()

# The environment of this process may have CFLAGS and CXXFLAGS of its own (a
# leg of the CI gives its flags that way): a consumer project gets its flags
# from the arguments, and is configured without those two.
set(package_environment "${CMAKE_COMMAND}" -E env --unset=CFLAGS --unset=CXXFLAGS
  --unset=DESTDIR)
