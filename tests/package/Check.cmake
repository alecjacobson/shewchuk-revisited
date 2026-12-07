# cmake -DFACTS=<file> -DWORK_DIR=<scratch directory> -P tests/package/Check.cmake
#
# The installed package (issue #29; cmake/InstallPackage.cmake;
# docs/building.md, "The installed package"). An installed library is
# compiled once, by the project's own CMake files, and a project that
# consumes it compiles nothing of it: the strongest answer the project has
# to a consumer's flags on the command line of the library's sources (issue
# #125). So the package has to be right, and this script asks it, on the
# tree it is run from:
#
#   1. `cmake --install` of the tree, to a prefix. The files below the
#      prefix are exactly the six of the package: the archive, the two
#      public headers, the configuration file and the two files of the
#      export. A file more or less fails.
#   2. The members of the installed archive are, byte for byte, the object
#      files that the tree's library is made of (the archive is read here,
#      member by member; see package_archive_members() for why not the file
#      as a whole). What kind of file each is, is printed: machine code, or
#      LLVM bitcode where the tree's library was built for link-time
#      optimization with a clang, which the project lets a user ask for. An
#      object with GCC's link-time representation fails: with GCC the
#      library is never compiled for it (issue #126).
#   3. The installed target gives a consumer its include directory and
#      nothing else: the files of the export set no INTERFACE_ property but
#      INTERFACE_INCLUDE_DIRECTORIES and no IMPORTED_ property but the
#      location, the language and the configuration.
#   4. No installed file names the build tree, the source tree, the prefix
#      or the prefix that the tree was configured with
#      (CMAKE_INSTALL_PREFIX): the files of the package and the headers
#      never, the archive
#      where its objects do not (objects with debug information name the
#      directory they were compiled in, MSVC's name themselves, and LLVM
#      bitcode names its source; that is printed, and is the objects', which
#      step 2 holds).
#   5. Installed again with DESTDIR in front of the tree's own prefix, the
#      files are the same: the package does not depend on where it is
#      installed. (Not on a Windows host, where a prefix with a drive
#      letter takes no DESTDIR.)
#   6. The controls of steps 1, 3 and 4: a copy of the installed tree with a
#      file too many, one with an interface option in the export, and one
#      with the prefix written into the configuration file are each
#      reported.
#   7. The prefix is MOVED, and a consumer project (consumer/ in this
#      directory: find_package(shewchuk_revisited CONFIG REQUIRED), a C++
#      and a C program that link shewchuk::predicates) is configured against
#      the moved tree, built and run, with the compiler, the generator and
#      the target of this tree. Its flags: the tree's, the strictest
#      warnings of the compiler as errors (package_strict_flags(),
#      Common.cmake), and -ffast-math -ffp-contract=fast (/fp:fast for MSVC
#      and clang-cl). The headers are read as the consumer's own files, not
#      as system headers (CMAKE_NO_SYSTEM_FROM_IMPORTED), so that a warning
#      in them is not silenced. Required: it builds; what CMake knows of the
#      imported target has no option, definition, feature or library; a
#      request for a version is not accepted, and one for a component is
#      not found, with the reason; the two programs return the
#      exact sign on twelve near-degenerate inputs each, in both forms of
#      every predicate, and an exact oracle in another language agrees with
#      every printed sign (exact_signs.py, where Python is found).
#
# A tree whose library is instrumented (a sanitizer build, a coverage tree)
# is not installed: `cmake --install` must stop with the project's message
# and leave nothing below the prefix. In such a tree that is all this script
# asks (NOT_INSTALLABLE in the facts).
#
# What a leg that cannot run a program does: it builds the consumer and says
# that the programs were not run (a cross-compiling tree without an
# emulator).
include("${CMAKE_CURRENT_LIST_DIR}/Common.cmake")

set(failures 0)
function(wrong)
  string(CONCAT text ${ARGV})
  message(STATUS "WRONG: ${text}")
  math(EXPR count "${failures} + 1")
  set(failures ${count} PARENT_SCOPE)
endfunction()

# --- Readers ---------------------------------------------------------------------

# package_archive_members(<static library> <out>): the object files that the
# archive holds, each as the hexadecimal text of its bytes.
#
# Why the archive is read and not compared as a file with the one of the
# build tree: on macOS `cmake --install` runs ranlib on the installed copy,
# which writes the table of symbols again with the time of the installation,
# and an archive carries a time stamp per member with some tools. The
# members are what the library is.
#
# The format (ar): "!<arch>\n", then for each member a header of 60 bytes
# (name[16], time[12], owner[6], group[6], mode[8], size[10], "`\n") and the
# data, padded to an even length. Not members of the library: the tables of
# symbols ("/", "/SYM64/", and "__.SYMDEF" in a BSD archive) and the table
# of long names ("//"). A BSD archive has a long name in front of the data
# ("#1/<length>").
function(package_archive_members archive out)
  file(READ "${archive}" hex HEX)
  string(LENGTH "${hex}" length)
  string(SUBSTRING "${hex}" 0 16 magic)
  if(NOT magic STREQUAL "213c617263683e0a")
    message(FATAL_ERROR "${archive} is not a static library in the ar format")
  endif()
  set(position 16)
  set(members "")
  while(position LESS length)
    math(EXPR left "${length} - ${position}")
    if(left LESS 120)
      message(FATAL_ERROR "${archive}: damaged archive: ${left} characters behind the last member")
    endif()
    string(SUBSTRING "${hex}" ${position} 120 header)
    string(SUBSTRING "${header}" 116 4 end_of_header)
    if(NOT end_of_header STREQUAL "600a")
      message(FATAL_ERROR "${archive}: damaged archive: no member header at ${position}")
    endif()
    string(SUBSTRING "${header}" 0 32 name)
    string(SUBSTRING "${header}" 96 20 size)
    string(REGEX REPLACE "(20)+$" "" size "${size}")
    string(REGEX REPLACE "3([0-9])" "\\1" size "${size}")
    if(NOT size MATCHES "^[0-9]+$")
      message(FATAL_ERROR "${archive}: damaged archive: the size of a member is '${size}'")
    endif()
    math(EXPR data_at "${position} + 120")
    math(EXPR data_length "${size} * 2")
    string(SUBSTRING "${hex}" ${data_at} ${data_length} data)
    math(EXPR position "${data_at} + ${data_length} + (${size} % 2) * 2")
    if(name MATCHES "^23312f")
      # "#1/<length>": the name stands in front of the data.
      string(SUBSTRING "${name}" 6 -1 name_length)
      string(REGEX REPLACE "(20)+$" "" name_length "${name_length}")
      string(REGEX REPLACE "3([0-9])" "\\1" name_length "${name_length}")
      math(EXPR name_length "${name_length} * 2")
      string(SUBSTRING "${data}" 0 ${name_length} long_name)
      string(SUBSTRING "${data}" ${name_length} -1 data)
      if(long_name MATCHES "^5f5f2e53594d444546")
        continue()  # __.SYMDEF
      endif()
    elseif(name MATCHES "^2f(2f)?(20)+$" OR name MATCHES "^2f53594d36342f")
      continue()    # "/", "//", "/SYM64/"
    endif()
    list(APPEND members "${data}")
  endwhile()
  set(${out} "${members}" PARENT_SCOPE)
endfunction()

# package_members_are_objects(<static library> <out: empty, or what is wrong>):
# every object of the tree's library is one member of the archive, byte for
# byte, and the archive has no other member. (Apple's ar pads a member to a
# multiple of eight bytes, with newlines: up to seven of them may stand
# behind the object.)
function(package_members_are_objects archive out)
  package_archive_members("${archive}" members)
  list(LENGTH members member_count)
  list(LENGTH OBJECTS object_count)
  set(problem "")
  set(bitcode OFF)
  if(NOT member_count EQUAL object_count)
    set(problem "the archive has ${member_count} object files and the library of the build tree "
      "is made of ${object_count}")
  endif()
  foreach(object IN LISTS OBJECTS)
    if(NOT EXISTS "${object}")
      message(FATAL_ERROR "an object of the library was not built: ${object}")
    endif()
    file(READ "${object}" object_hex HEX)
    string(LENGTH "${object_hex}" object_length)
    set(found OFF)
    set(index 0)
    foreach(member IN LISTS members)
      string(LENGTH "${member}" member_length)
      math(EXPR padding "${member_length} - ${object_length}")
      if(padding GREATER_EQUAL 0 AND padding LESS 16)
        string(SUBSTRING "${member}" 0 ${object_length} start)
        string(SUBSTRING "${member}" ${object_length} -1 rest)
        if(start STREQUAL object_hex AND rest MATCHES "^(0a|00)*$")
          set(found ON)
          list(REMOVE_AT members ${index})
          break()
        endif()
      endif()
      math(EXPR index "${index} + 1")
    endforeach()
    get_filename_component(object_name "${object}" NAME)
    # What kind of file the object is. An object that a clang made for
    # link-time optimization is LLVM bitcode (by its first four bytes, bare
    # or in Apple's wrapper), and one of GCC's holds sections whose names
    # start with ".gnu.lto_" (in a Mach-O object: a segment "__GNU_LTO").
    set(kind "machine code")
    string(FIND "${object_hex}" "2e676e752e6c746f5f" gnu_lto_section)
    string(FIND "${object_hex}" "5f5f474e555f4c544f" gnu_lto_segment)
    if(object_hex MATCHES "^(4243c0de|dec0170b)")
      set(kind "LLVM bitcode: this tree's library was built for link-time optimization, so "
        "its machine code is made when a program is linked, by that link")
      set(bitcode ON)
    elseif(NOT gnu_lto_section EQUAL -1 OR NOT gnu_lto_segment EQUAL -1)
      set(kind "GCC's link-time representation")
      string(APPEND problem "${object_name} holds GCC's link-time representation: with GCC "
        "the library is never compiled for link-time optimization (src/CMakeLists.txt, issue "
        "#126), and an installed archive must not undo that. ")
    endif()
    string(REPLACE ";" "" kind "${kind}")
    if(found)
      file(SHA256 "${object}" hash)
      math(EXPR bytes "${object_length} / 2")
      message(STATUS "  ok: a member of the archive is ${object_name} of the build tree, byte "
        "for byte (${bytes} bytes, SHA-256 ${hash}; ${kind})")
    else()
      string(APPEND problem "no member of the archive is ${object_name} of the build tree, byte "
        "for byte. ")
    endif()
  endforeach()
  string(REPLACE ";" "" problem "${problem}")
  set(${out} "${problem}" PARENT_SCOPE)
  set(package_archive_is_bitcode "${bitcode}" PARENT_SCOPE)
endfunction()

# package_inspect(<installed tree> <prefix it was installed with> <out>): the
# findings about the files of an installed tree, steps 1, 3 and 4 of the
# list above. Empty if there is none.
function(package_inspect tree prefix out)
  set(findings "")
  package_files_below("${tree}" files)
  package_expected_files(expected "${ARCHIVE_NAME}" "${CONFIG}")
  foreach(file IN LISTS files)
    if(NOT file IN_LIST expected)
      list(APPEND findings "a file that the package does not have is installed: ${file}")
    endif()
  endforeach()
  foreach(file IN LISTS expected)
    if(NOT file IN_LIST files)
      list(APPEND findings "a file of the package is not installed: ${file}")
    endif()
  endforeach()

  # The properties that the files of the export set.
  set(directory "${tree}/${LIBDIR}/cmake/${package_name}")
  string(TOUPPER "${CONFIG}" upper_config)
  set(allowed INTERFACE_INCLUDE_DIRECTORIES IMPORTED_CONFIGURATIONS
    "IMPORTED_LINK_INTERFACE_LANGUAGES_${upper_config}" "IMPORTED_LOCATION_${upper_config}")
  file(GLOB exports "${directory}/${package_name}-targets*.cmake")
  set(export_text "")
  foreach(export IN LISTS exports)
    file(READ "${export}" text)
    string(APPEND export_text "${text}")
    string(REGEX MATCHALL "(INTERFACE|IMPORTED)_[A-Z_]+" properties "${text}")
    list(REMOVE_DUPLICATES properties)
    get_filename_component(export_name "${export}" NAME)
    foreach(property IN LISTS properties)
      if(NOT property IN_LIST allowed)
        list(APPEND findings
          "${export_name} sets ${property}: the installed target must give a consumer its include directory and nothing else")
      endif()
    endforeach()
  endforeach()
  set(include_line "INTERFACE_INCLUDE_DIRECTORIES \"\${_IMPORT_PREFIX}/${INCLUDEDIR}\"")
  string(FIND "${export_text}" "${include_line}" at)
  if(exports AND at EQUAL -1)
    list(APPEND findings "the export does not have the line: ${include_line}")
  endif()

  # Absolute paths of this machine. The names as CMake writes them and as
  # Windows does.
  file(TO_NATIVE_PATH "${prefix}" native)
  set(prefix_needles "${prefix}" "${native}")
  set(needles ${prefix_needles})
  foreach(path IN ITEMS "${BUILD_DIR}" "${ROOT}")
    file(TO_NATIVE_PATH "${path}" native)
    list(APPEND needles "${path}" "${native}")
  endforeach()
  # And the prefix that the tree was configured with (CMAKE_INSTALL_PREFIX:
  # /usr/local, or a directory of the system's programs), which a
  # configuration file can carry whatever prefix the tree is then installed
  # to. Unless it is too short to mean anything ("/").
  string(LENGTH "${INSTALL_PREFIX}" configured_prefix_length)
  if(configured_prefix_length GREATER 3)
    file(TO_NATIVE_PATH "${INSTALL_PREFIX}" native)
    list(APPEND needles "${INSTALL_PREFIX}" "${native}")
  endif()
  list(REMOVE_DUPLICATES needles)
  foreach(file IN LISTS files)
    file(READ "${tree}/${file}" hex HEX)
    foreach(needle IN LISTS needles)
      string(HEX "${needle}" needle_hex)
      string(FIND "${hex}" "${needle_hex}" at)
      math(EXPR odd "${at} % 2")
      if(at EQUAL -1 OR odd)
        continue()
      endif()
      if(file STREQUAL "${LIBDIR}/${ARCHIVE_NAME}" AND ARCHIVE_NAMES_PATHS
          AND NOT needle IN_LIST prefix_needles)
        if(NOT package_inspect_a_control)
          message(STATUS "  the installed archive names ${needle}: ${ARCHIVE_NAMES_PATHS}")
        endif()
      else()
        list(APPEND findings "the installed file ${file} contains the absolute path ${needle}")
      endif()
    endforeach()
  endforeach()
  string(REPLACE "[" "(" findings "${findings}")
  string(REPLACE "]" ")" findings "${findings}")
  set(${out} "${findings}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(prefix "${WORK_DIR}/prefix")
set(config_arguments "")
if(CONFIG)
  set(config_arguments --config "${CONFIG}")
endif()
message(STATUS "the tree that is installed: ${BUILD_DIR} (${CONFIG})")

# --- A tree that is not installed --------------------------------------------------
if(NOT_INSTALLABLE)
  execute_process(
    COMMAND ${package_environment} "${CMAKE_COMMAND}" --install "${BUILD_DIR}" ${config_arguments}
      --prefix "${prefix}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  message(STATUS "cmake --install said:\n${output}${errors}")
  package_files_below("${prefix}" files)
  # CMake breaks the lines of a message where it likes: read as one line.
  string(REGEX REPLACE "[ \t\r\n]+" " " said "${output}${errors}")
  string(FIND "${said}" "shewchuk-revisited: this build tree is " at_message)
  string(FIND "${said}" "${NOT_INSTALLABLE_SAYS}" at_reason)
  if(result EQUAL 0)
    wrong("this tree is ${NOT_INSTALLABLE}, and `cmake --install` installed it")
  elseif(at_message EQUAL -1 OR at_reason EQUAL -1 OR NOT said MATCHES "not installed")
    wrong("`cmake --install` failed, but not at the project's message that says why this "
      "tree is not installed (\"${NOT_INSTALLABLE_SAYS}\")")
  endif()
  if(files)
    string(REPLACE ";" ", " files "${files}")
    wrong("`cmake --install` left files below the prefix: ${files}")
  endif()
  if(failures)
    message(FATAL_ERROR "${failures} findings (the lines WRONG above)")
  endif()
  message(STATUS "this tree is ${NOT_INSTALLABLE}: `cmake --install` stops at the project's "
    "message and installs no file, as it must. The installed package is tested in the trees "
    "that ship (the rest of this test is not run here)")
  return()
endif()

# --- 1. Install ---------------------------------------------------------------------
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" --install "${BUILD_DIR}" ${config_arguments}
    --prefix "${prefix}"
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "`cmake --install ${BUILD_DIR} --config ${CONFIG} --prefix ${prefix}` "
    "failed:\n${output}${errors}")
endif()
package_files_below("${prefix}" files)
message(STATUS "installed below the prefix:")
foreach(file IN LISTS files)
  message(STATUS "  ${file}")
endforeach()

# --- 2. The archive ----------------------------------------------------------------
set(installed_archive "${prefix}/${LIBDIR}/${ARCHIVE_NAME}")
set(package_archive_is_bitcode OFF)
if(EXISTS "${installed_archive}")
  message(STATUS "the installed archive, ${LIBDIR}/${ARCHIVE_NAME}:")
  package_members_are_objects("${installed_archive}" problem)
  if(problem)
    wrong("${problem}")
  endif()
endif()
if(package_archive_is_bitcode AND NOT ARCHIVE_NAMES_PATHS)
  # For step 4: bitcode names the source file it was made from.
  set(ARCHIVE_NAMES_PATHS "its members are LLVM bitcode, which names the source it was made from")
endif()

# --- 3., 4. and the list of 1. ----------------------------------------------------
package_inspect("${prefix}" "${prefix}" findings)
foreach(finding IN LISTS findings)
  wrong("${finding}")
endforeach()
if(NOT findings)
  message(STATUS "ok: exactly the six files of the package; the export sets "
    "INTERFACE_INCLUDE_DIRECTORIES and no other INTERFACE_ property; no file names the build "
    "tree, the source tree or the prefix")
endif()
set(export "${prefix}/${LIBDIR}/cmake/${package_name}/${package_name}-targets.cmake")
if(EXISTS "${export}")
  file(STRINGS "${export}" lines REGEX "^(add_library|set_target_properties|  INTERFACE_|\\))")
  message(STATUS "the target, as ${package_name}-targets.cmake creates it:")
  foreach(line IN LISTS lines)
    message(STATUS "  ${line}")
  endforeach()
endif()
file(GLOB per_configuration "${prefix}/${LIBDIR}/cmake/${package_name}/${package_name}-targets-*.cmake")
foreach(export IN LISTS per_configuration)
  file(STRINGS "${export}" lines REGEX "^(set_property|set_target_properties|  IMPORTED_|  \\))")
  get_filename_component(export_name "${export}" NAME)
  message(STATUS "and as ${export_name} completes it:")
  foreach(line IN LISTS lines)
    message(STATUS "  ${line}")
  endforeach()
endforeach()

# --- 5. DESTDIR ---------------------------------------------------------------------
if(CMAKE_HOST_WIN32)
  message(STATUS "DESTDIR: not asked on a Windows host, where a prefix with a drive letter "
    "takes none")
else()
  set(destdir "${WORK_DIR}/destdir")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${destdir}"
      "${CMAKE_COMMAND}" --install "${BUILD_DIR}" ${config_arguments}
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  set(staged "${destdir}${INSTALL_PREFIX}")
  if(NOT result EQUAL 0)
    wrong("`DESTDIR=${destdir} cmake --install ${BUILD_DIR}` failed:\n${output}${errors}")
  else()
    package_files_below("${staged}" staged_files)
    package_files_below("${destdir}" all_staged_files)
    list(LENGTH all_staged_files all_staged_count)
    list(LENGTH staged_files staged_count)
    set(same ON)
    if(NOT staged_files STREQUAL files OR NOT all_staged_count EQUAL staged_count)
      string(REPLACE ";" ", " shown_files "${all_staged_files}")
      wrong("installed with DESTDIR in front of the tree's prefix (${INSTALL_PREFIX}), the "
        "files are not those of the installation to a prefix: ${shown_files}")
      set(same OFF)
    endif()
    foreach(file IN LISTS staged_files)
      if(file STREQUAL "${LIBDIR}/${ARCHIVE_NAME}" OR NOT EXISTS "${prefix}/${file}")
        continue()
      endif()
      file(SHA256 "${staged}/${file}" staged_hash)
      file(SHA256 "${prefix}/${file}" hash)
      if(NOT staged_hash STREQUAL hash)
        wrong("${file} is another file when the tree is installed with DESTDIR in front of "
          "${INSTALL_PREFIX} than when it is installed to a prefix: it depends on where it is "
          "installed")
        set(same OFF)
      endif()
    endforeach()
    if(EXISTS "${staged}/${LIBDIR}/${ARCHIVE_NAME}")
      message(STATUS "the archive installed with DESTDIR:")
      package_members_are_objects("${staged}/${LIBDIR}/${ARCHIVE_NAME}" problem)
      if(problem)
        wrong("${problem}")
        set(same OFF)
      endif()
    endif()
    if(same)
      message(STATUS "ok: installed with DESTDIR in front of the tree's own prefix "
        "(${INSTALL_PREFIX}), the headers and the three files of the package are byte for "
        "byte those of the installation to a prefix, and the archive has the same members")
    endif()
  endif()
endif()

# --- 6. The controls ------------------------------------------------------------------
# Each is a copy of the installed tree with one thing wrong, which the
# inspection above must report.
set(package_directory "${LIBDIR}/cmake/${package_name}")
set(package_inspect_a_control ON)
foreach(control file-too-many interface-option prefix-in-config)
  set(copy "${WORK_DIR}/control-${control}")
  file(COPY "${prefix}/" DESTINATION "${copy}")
  if(control STREQUAL "file-too-many")
    file(WRITE "${copy}/${INCLUDEDIR}/shewchuk/pragma_state.h" "/* not a public header */\n")
    set(expected_finding "a file that the package does not have is installed: ${INCLUDEDIR}/shewchuk/pragma_state.h")
  elseif(control STREQUAL "interface-option")
    set(file "${copy}/${package_directory}/${package_name}-targets.cmake")
    file(READ "${file}" text)
    string(REPLACE "  INTERFACE_INCLUDE_DIRECTORIES"
      "  INTERFACE_COMPILE_OPTIONS \"-ffp-contract=off\"\n  INTERFACE_INCLUDE_DIRECTORIES" text "${text}")
    file(WRITE "${file}" "${text}")
    set(expected_finding "${package_name}-targets.cmake sets INTERFACE_COMPILE_OPTIONS")
  else()
    file(APPEND "${copy}/${package_directory}/${package_name}-config.cmake"
      "set(shewchuk_revisited_INCLUDE_DIR \"${prefix}/${INCLUDEDIR}\")\n")
    set(expected_finding "${package_directory}/${package_name}-config.cmake contains the absolute path")
  endif()
  package_inspect("${copy}" "${prefix}" findings)
  string(FIND "${findings}" "${expected_finding}" at)
  list(LENGTH findings count)
  if(at EQUAL -1)
    string(REPLACE ";" ", " findings "${findings}")
    wrong("the control '${control}' failed: the inspection of a copy of the installed tree "
      "with that defect does not report it (${findings})")
  else()
    message(STATUS "ok: control '${control}': reported (${count} finding(s), among them "
      "\"${expected_finding}\")")
  endif()
endforeach()

# --- 7. The consumer, against the moved tree ---------------------------------------
set(moved "${WORK_DIR}/moved")
file(RENAME "${prefix}" "${moved}")
message(STATUS "the prefix is moved to ${moved}")

package_strict_flags(C strict_c)
package_strict_flags(CXX strict_cxx)
# Warnings are errors where a file is compiled, not where a program is
# linked: flags of CMAKE_<LANG>_FLAGS stand on the link line too, and a
# warning of a linker about the tree's own link options (Emscripten has one
# for threads with a memory that can grow) says nothing about a header.
# CMake has had an option for exactly that since 3.24; an older one gets
# the flag among the flags.
set(warnings_as_errors "")
if(NOT CMAKE_VERSION VERSION_LESS 3.24)
  list(REMOVE_ITEM strict_c -Werror /WX)
  list(REMOVE_ITEM strict_cxx -Werror /WX)
  set(warnings_as_errors -DCMAKE_COMPILE_WARNING_AS_ERROR=ON)
endif()
if(KIND STREQUAL "gnu")
  set(fast -ffast-math -ffp-contract=fast)
else()
  set(fast /fp:fast)
endif()
string(REPLACE ";" " " consumer_c_flags "${C_FLAGS};${strict_c};${fast}")
string(REPLACE ";" " " consumer_cxx_flags "${CXX_FLAGS};${strict_cxx};${fast}")
string(STRIP "${consumer_c_flags}" consumer_c_flags)
string(STRIP "${consumer_cxx_flags}" consumer_cxx_flags)
message(STATUS "the consumer's own flags, C:   ${consumer_c_flags}")
message(STATUS "the consumer's own flags, C++: ${consumer_cxx_flags}")
if(warnings_as_errors)
  message(STATUS "and every warning of a compilation is an error (CMAKE_COMPILE_WARNING_AS_ERROR)")
endif()

package_toolchain_arguments(arguments)
set(consumer "${WORK_DIR}/consumer")
list(APPEND arguments "-DCMAKE_BUILD_TYPE=${CONFIG}" "-DCMAKE_PREFIX_PATH=${moved}"
  -DCMAKE_NO_SYSTEM_FROM_IMPORTED=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ${warnings_as_errors}
  "-DCMAKE_C_FLAGS=${consumer_c_flags}" "-DCMAKE_CXX_FLAGS=${consumer_cxx_flags}")
if(TOOLCHAIN_FILE)
  # A toolchain file for another target may tell find_package() to look
  # below the target's own root alone (Emscripten's does).
  list(APPEND arguments -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH)
endif()
if(EMULATOR)
  list(APPEND arguments "-DCMAKE_CROSSCOMPILING_EMULATOR=${EMULATOR}")
endif()
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" -S "${package_source}/consumer" -B "${consumer}"
    ${arguments}
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "the consumer project was not configured against the moved tree:\n"
    "${output}${errors}")
endif()
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" --build "${consumer}" ${config_arguments}
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "the consumer project was not built, with the strictest warnings of the "
    "compiler as errors:\n${output}${errors}")
endif()
if("${output}${errors}" MATCHES "[^\n]*shewchuk[/\\\\]predicates[^\n]*")
  wrong("the build of the consumer has a message that names a public header: ${CMAKE_MATCH_0}")
else()
  message(STATUS "ok: the consumer builds, and no message of its build names a public header")
endif()
if(EXISTS "${consumer}/compile_commands.json")
  file(READ "${consumer}/compile_commands.json" commands)
  string(JSON count LENGTH "${commands}")
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON command GET "${commands}" ${index} command)
    message(STATUS "  ${command}")
  endforeach()
endif()

include("${consumer}/facts.cmake")
include("${consumer}/facts-${CONFIG}.cmake")
if(NOT consumer_sees_IMPORTED OR NOT consumer_sees_TYPE STREQUAL "STATIC_LIBRARY")
  wrong("shewchuk::predicates is not an imported static library in the consumer "
    "(IMPORTED '${consumer_sees_IMPORTED}', TYPE '${consumer_sees_TYPE}')")
endif()
foreach(property INTERFACE_COMPILE_OPTIONS INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_FEATURES
    INTERFACE_LINK_OPTIONS INTERFACE_LINK_LIBRARIES INTERFACE_LINK_DIRECTORIES INTERFACE_SOURCES
    INTERFACE_PRECOMPILE_HEADERS)
  if(NOT consumer_sees_${property} STREQUAL "value-NOTFOUND")
    wrong("in the consumer, shewchuk::predicates has ${property} '${consumer_sees_${property}}': "
      "the installed target must bring nothing but its include directory")
  endif()
endforeach()
# (Compared as the files they are: CMake finds a package by the real path of
# its directory, which is another text than the one given where a directory
# above is a symbolic link.)
set(seen_include "${consumer_sees_INTERFACE_INCLUDE_DIRECTORIES}")
set(seen_location "${consumer_sees_location}")
set(moved_include "${moved}/${INCLUDEDIR}")
set(moved_location "${moved}/${LIBDIR}/${ARCHIVE_NAME}")
foreach(path seen_include seen_location moved_include moved_location)
  if(EXISTS "${${path}}")
    file(REAL_PATH "${${path}}" ${path})
  endif()
endforeach()
if(NOT seen_include STREQUAL moved_include)
  wrong("in the consumer, the include directory of shewchuk::predicates is "
    "'${consumer_sees_INTERFACE_INCLUDE_DIRECTORIES}' and not the one of the moved tree")
endif()
if(NOT seen_location STREQUAL moved_location)
  wrong("in the consumer, shewchuk::predicates is '${consumer_sees_location}' and not the "
    "archive of the moved tree")
endif()
message(STATUS "what the consumer's CMake knows of shewchuk::predicates: an imported "
  "${consumer_sees_TYPE}, ${consumer_sees_location}, include directory "
  "${consumer_sees_INTERFACE_INCLUDE_DIRECTORIES}; compile options "
  "'${consumer_sees_INTERFACE_COMPILE_OPTIONS}', definitions "
  "'${consumer_sees_INTERFACE_COMPILE_DEFINITIONS}', features "
  "'${consumer_sees_INTERFACE_COMPILE_FEATURES}', link options "
  "'${consumer_sees_INTERFACE_LINK_OPTIONS}', link libraries "
  "'${consumer_sees_INTERFACE_LINK_LIBRARIES}'")
if(versioned_request_found OR NOT versioned_request_versions MATCHES "^unknown(;unknown)*$")
  wrong("find_package(${package_name} 1.0 CONFIG) was answered with FOUND "
    "'${versioned_request_found}' and the version '${versioned_request_versions}': the "
    "package states no version, and a request for one must not be accepted")
else()
  message(STATUS "ok: find_package(${package_name} 1.0 CONFIG QUIET) is not accepted: "
    "${package_name}_FOUND '${versioned_request_found}', considered "
    "'${versioned_request_considered}', version '${versioned_request_versions}'")
endif()

if(component_request_found OR NOT component_request_reason MATCHES "has no components")
  wrong("find_package(${package_name} CONFIG COMPONENTS exact) was answered with FOUND "
    "'${component_request_found}' and the reason '${component_request_reason}': the package "
    "has no components, and must say so")
else()
  message(STATUS "ok: find_package(${package_name} CONFIG QUIET COMPONENTS exact) is not "
    "found: ${package_name}_FOUND '${component_request_found}', \"${component_request_reason}\"")
endif()

# The two programs.
foreach(language cxx c)
  set(program "${consumer_${language}_program}")
  if(NOT EXISTS "${program}")
    wrong("the program of the consumer was not built: ${program}")
    continue()
  endif()
  if(CROSSCOMPILING AND NOT EMULATOR)
    message(STATUS "NOT RUN: ${program} is a program for another machine (${SYSTEM_NAME}, "
      "${SYSTEM_PROCESSOR}) and the tree names no emulator: built, with the strict warnings, "
      "and not run")
    continue()
  endif()
  execute_process(COMMAND ${EMULATOR} "${program}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  message(STATUS "${program}:\n${output}${errors}")
  string(REGEX MATCHALL "\n(orient2d|orient3d|incircle|insphere) [^\n]* (-1|0|1)" calls
    "\n${output}")
  list(LENGTH calls call_count)
  if(NOT result EQUAL 0 OR NOT output MATCHES "PASS: " OR output MATCHES "WRONG")
    wrong("the ${language} program of the consumer failed (exit status ${result})")
  elseif(NOT call_count EQUAL 12)
    wrong("the ${language} program of the consumer printed ${call_count} calls, not 12")
  elseif(PYTHON)
    file(WRITE "${WORK_DIR}/calls-${language}.txt" "${output}")
    execute_process(
      COMMAND "${PYTHON}" "${package_source}/exact_signs.py" "${ROOT}/tools"
        "${WORK_DIR}/calls-${language}.txt"
      OUTPUT_VARIABLE oracle_output ERROR_VARIABLE oracle_errors RESULT_VARIABLE oracle_result)
    string(STRIP "${oracle_output}${oracle_errors}" oracle_text)
    if(NOT oracle_result EQUAL 0)
      wrong("the exact oracle does not agree with what the ${language} program printed:\n"
        "${oracle_text}")
    else()
      message(STATUS "ok: ${oracle_text}")
    endif()
  else()
    message(STATUS "ok: the ${language} program returned the signs it states (Python was not "
      "found: no second oracle computed them again)")
  endif()
endforeach()

if(failures)
  message(FATAL_ERROR "${failures} findings (the lines WRONG above)")
endif()
message(STATUS "the installed package: six files, the objects of the build tree, a target "
  "without options, no path of this machine in the headers and in the files of the package, "
  "and a consumer of the moved tree that is compiled with -ffast-math (/fp:fast) and gets "
  "the exact signs")
