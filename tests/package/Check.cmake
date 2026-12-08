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
#      prefix are exactly the seven of the package: the archive, the two
#      public headers, the configuration file, the version file and the two
#      files of the export. A file more or less fails.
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
#      or the prefix that a tree was configured with
#      (CMAKE_INSTALL_PREFIX): the files of the package and the headers
#      never, but for the lines that CMake itself writes into the two files
#      of the package for a tree that was configured with the prefix /usr
#      (package_inspect() says what they are); the archive
#      where its objects do not (objects with debug information name the
#      directory they were compiled in, MSVC's name themselves, and LLVM
#      bitcode names its source; that is printed, and is the objects', which
#      step 2 holds).
#   5. Installed again with DESTDIR in front of the tree's own prefix, the
#      files are the same: the package does not depend on where it is
#      installed. (Not on a Windows host, where a prefix with a drive
#      letter takes no DESTDIR.)
#   6. The controls of steps 1, 3 and 4: a copy of the installed tree with a
#      file too many, one without its version file, one with an interface
#      option in the export, and one with the prefix written into the
#      configuration file are each reported.
#   7. A SECOND CONFIGURATION is installed to the same prefix. The project
#      is configured a second time, in the scratch directory, in another
#      configuration than this tree's (Debug; Release for a Debug tree),
#      its library is built, and that tree is installed to the prefix of
#      step 1. Required: two files more, the second archive in the
#      directory of its own configuration and the file of the export that
#      names it; the first archive still has, byte for byte, the objects of
#      this tree, and the second those of the second tree; each file of the
#      export names the archive of its own configuration; steps 3 and 4
#      again, for both. (With one place for every configuration's archive
#      the second installation wrote over the first, and a consumer of
#      either configuration linked the objects of the one installed last,
#      without a word.) The five files that the configurations share are
#      byte for byte what the first installation wrote: the second tree is
#      configured with the prefix and the directories of this one. Then, on
#      a host that is not Windows, the second tree is configured again as a
#      distribution configures one, with -DCMAKE_INSTALL_PREFIX=/usr, and
#      installed to a prefix of its own. CMake writes its lines for a "/usr
#      move" into the two files of such a package, the one place where a
#      file of the package may name a prefix: steps 3 and 4 hold for it, and
#      a copy of it with that prefix in one more line of the configuration
#      file must be reported.
#   8. The prefix is MOVED, and a consumer project (consumer/ in this
#      directory: find_package(shewchuk_revisited CONFIG REQUIRED), a C++
#      and a C program that link shewchuk::predicates) is configured against
#      the moved tree, built and run, with the compiler, the generator, the
#      target and the configuration of this tree. Its flags: the tree's,
#      the strictest warnings of the compiler as errors
#      (package_strict_flags(), Common.cmake), and -ffast-math
#      -ffp-contract=fast (/fp:fast for MSVC and clang-cl). The headers are
#      read as the consumer's own files, not as system headers
#      (CMAKE_NO_SYSTEM_FROM_IMPORTED), so that a warning in them is not
#      silenced. Required: it builds; what CMake knows of the imported
#      target has no option, definition, feature or library; the target has
#      the two installed configurations, each with its own archive, and what
#      the consumer links is the archive of its own; the package states the
#      version of the project (VERSION in the facts: what project() names),
#      and answers the consumer's requests for a version as the facts say
#      (REQUESTS_FOUND, REQUESTS_REFUSED, made of that version: the version
#      itself, with one, two and three numbers, exactly, and as a range;
#      the next minor version, the next major version, an exact request
#      with two numbers, a range that includes the next major version and
#      the major version before this one, which are refused, each with
#      CMake's message, which names the request and the version that is
#      installed); a
#      consumer whose pointers have another size than the archive's is
#      refused; a request for an optional component is found and leaves no
#      reason behind, and one for a required component is not found, with
#      the reason; the two programs return the exact sign on twelve
#      near-degenerate inputs each, in both forms of every predicate, and an
#      exact oracle in another language agrees with every printed sign
#      (exact_signs.py, where Python is found).
#
# A tree whose library is instrumented (a sanitizer build, a fuzzing build,
# a coverage tree) is not installed: `cmake --install` must stop with the
# project's message and leave nothing below the prefix. In such a tree that
# is all this script asks (NOT_INSTALLABLE in the facts).
#
# What `cmake --install` says of an archive of LLVM bitcode is required too:
# the project's warning where step 2 finds bitcode, and no such warning
# where it does not.
#
# What a tree that cannot run a program does: it builds the consumer, does
# not run the programs, and ends with a line "SKIPPED:" that says so, so
# that ctest reports the test as skipped and not as passed (a
# cross-compiling tree without an emulator).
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

# package_members_are_objects(<static library> <the object files of a tree's
# library> <out: empty, or what is wrong>): every one of the objects is one
# member of the archive, byte for byte, and the archive has no other member.
# (Apple's ar pads a member to a multiple of eight bytes, with newlines: up
# to seven of them may stand behind the object.)
function(package_members_are_objects archive objects out)
  package_archive_members("${archive}" members)
  list(LENGTH members member_count)
  list(LENGTH objects object_count)
  set(problem "")
  set(bitcode OFF)
  if(NOT member_count EQUAL object_count)
    set(problem "the archive has ${member_count} object files and the library of the build tree "
      "is made of ${object_count}")
  endif()
  foreach(object IN LISTS objects)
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

# package_objects_name_paths(<configuration> <out>): empty, or why the
# objects that a compiler of this tree's kind makes in that configuration,
# with this tree's flags, name paths of this machine. Where they do, so does
# an archive of them, and step 4 prints what it finds there and requires
# nothing of it. (For this tree's own configuration the facts say it,
# ARCHIVE_NAMES_PATHS.)
function(package_objects_name_paths config out)
  string(TOLOWER "${config}" lower_config)
  set(reason "")
  if(KIND MATCHES "^(msvc|clang-cl)$")
    set(reason "an object of this compiler names its own file, in every configuration")
  elseif(lower_config MATCHES "^(debug|relwithdebinfo)$" OR "${CXX_FLAGS}" MATCHES "(^| )-g")
    set(reason "its objects have debug information (the directory of the compilation and the "
      "names of the sources)")
  endif()
  string(REPLACE ";" "" reason "${reason}")
  set(${out} "${reason}" PARENT_SCOPE)
endfunction()

# package_inspect(<installed tree> <prefix it was installed with> <out>): the
# findings about the files of an installed tree, steps 1, 3 and 4 of the
# list above. Empty if there is none. What the caller's variables say of the
# tree:
#   package_installed_configurations   the configurations installed to it;
#   package_names_paths_<config>       (<config> in lower case) empty, or why
#                                      the archive of that configuration
#                                      names paths of this machine;
#   package_configured_prefixes        the prefixes that the installed trees
#                                      were configured with
#                                      (CMAKE_INSTALL_PREFIX).
# And what it tells the caller besides the findings:
#   package_inspect_archive_names_paths   ON if an archive names a path, as
#                                         its objects do (printed);
#   package_inspect_cmake_lines           the files of the package that have
#                                         CMake's own lines for a prefix
#                                         (below).
function(package_inspect tree prefix out)
  set(findings "")
  package_files_below("${tree}" files)
  package_expected_files(expected "${ARCHIVE_NAME}" ${package_installed_configurations})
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
  set(allowed INTERFACE_INCLUDE_DIRECTORIES IMPORTED_CONFIGURATIONS)
  foreach(config IN LISTS package_installed_configurations)
    string(TOUPPER "${config}" upper_config)
    list(APPEND allowed "IMPORTED_LINK_INTERFACE_LANGUAGES_${upper_config}"
      "IMPORTED_LOCATION_${upper_config}")
  endforeach()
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

  # Each configuration's file of the export names the archive of that
  # configuration, in the directory of its name: no two name one file.
  set(archives "")
  foreach(config IN LISTS package_installed_configurations)
    string(TOUPPER "${config}" upper_config)
    string(TOLOWER "${config}" lower_config)
    package_archive_file(archive "${ARCHIVE_NAME}" "${config}")
    list(APPEND archives "${archive}")
    set(export "${directory}/${package_name}-targets-${lower_config}.cmake")
    if(EXISTS "${export}")
      file(READ "${export}" text)
      set(location_line "IMPORTED_LOCATION_${upper_config} \"\${_IMPORT_PREFIX}/${archive}\"")
      string(FIND "${text}" "${location_line}" at)
      if(at EQUAL -1)
        list(APPEND findings
          "${package_name}-targets-${lower_config}.cmake does not have the line: ${location_line}")
      endif()
    endif()
  endforeach()

  # Absolute paths of this machine. The names as CMake writes them and as
  # Windows does.
  file(TO_NATIVE_PATH "${prefix}" native)
  set(prefix_needles "${prefix}" "${native}")
  set(needles ${prefix_needles})
  foreach(path IN ITEMS "${BUILD_DIR}" "${ROOT}")
    file(TO_NATIVE_PATH "${path}" native)
    list(APPEND needles "${path}" "${native}")
  endforeach()
  # And the prefix that a tree was configured with (CMAKE_INSTALL_PREFIX:
  # /usr/local, or a directory of the system's programs), which a
  # configuration file can carry whatever prefix the tree is then installed
  # to. Unless it is too short to mean anything ("/").
  #
  # One thing may name it. For a tree whose package directory is below /lib
  # or /usr/lib (the prefix /usr, which is what a distribution configures
  # with), CMake itself writes into the configuration file and into the file
  # of the export
  #
  #   # Use original install prefix when loaded through a "/usr move"
  #   # cross-prefix symbolic link such as /lib -> /usr/lib.
  #   get_filename_component(_realOrig "<prefix>/<package directory>" REALPATH)
  #   if(_realCurr STREQUAL _realOrig)
  #     set(PACKAGE_PREFIX_DIR "<prefix>")      (set(_IMPORT_PREFIX ...) in the export)
  #   endif()
  #
  # for a system on which /lib is a symbolic link to /usr/lib: the lines
  # take effect only where the package is read from that very directory, and
  # everywhere else the files find each other relative to themselves, as
  # they do without them. A package with them can be moved like any other
  # (step 8 consumes one). So exactly those lines are taken out of the two
  # files before the prefix is searched for; the prefix in any other line is
  # a finding, as it was.
  set(cmake_lines "")
  foreach(configured IN LISTS package_configured_prefixes)
    string(LENGTH "${configured}" configured_prefix_length)
    if(configured_prefix_length GREATER 3)
      file(TO_NATIVE_PATH "${configured}" native)
      list(APPEND needles "${configured}" "${native}")
    endif()
    set(configured_directory "${configured}/${LIBDIR}/cmake/${package_name}")
    if(configured_directory MATCHES "^(/usr)?/lib(64|x32)?/")
      list(APPEND cmake_lines
        "# Use original install prefix when loaded through a \"/usr move\""
        "# cross-prefix symbolic link such as /lib -> /usr/lib."
        "get_filename_component(_realOrig \"${configured_directory}\" REALPATH)"
        "  set(PACKAGE_PREFIX_DIR \"${configured}\")"
        "  set(_IMPORT_PREFIX \"${configured_directory}\")")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES needles)
  set(archive_names_paths OFF)
  set(files_with_cmake_lines "")
  foreach(file IN LISTS files)
    set(names_paths "")
    foreach(config IN LISTS package_installed_configurations)
      string(TOLOWER "${config}" lower_config)
      package_archive_file(archive "${ARCHIVE_NAME}" "${config}")
      if(file STREQUAL archive)
        set(names_paths "${package_names_paths_${lower_config}}")
      endif()
    endforeach()
    get_filename_component(file_directory "${file}" DIRECTORY)
    if(cmake_lines AND file_directory STREQUAL "${LIBDIR}/cmake/${package_name}"
        AND file MATCHES "\\.cmake$")
      file(READ "${tree}/${file}" text)
      foreach(line IN LISTS cmake_lines)
        string(FIND "${text}" "${line}" at)
        if(NOT at EQUAL -1)
          string(REPLACE "${line}" "" text "${text}")
          list(APPEND files_with_cmake_lines "${file}")
        endif()
      endforeach()
      string(HEX "${text}" hex)
    else()
      file(READ "${tree}/${file}" hex HEX)
    endif()
    foreach(needle IN LISTS needles)
      string(HEX "${needle}" needle_hex)
      string(FIND "${hex}" "${needle_hex}" at)
      math(EXPR odd "${at} % 2")
      if(at EQUAL -1 OR odd)
        continue()
      endif()
      if(file IN_LIST archives AND names_paths AND NOT needle IN_LIST prefix_needles)
        set(archive_names_paths ON)
        if(NOT package_inspect_a_control)
          message(STATUS "  the installed archive ${file} names ${needle}: ${names_paths}")
        endif()
      else()
        list(APPEND findings "the installed file ${file} contains the absolute path ${needle}")
      endif()
    endforeach()
  endforeach()
  list(REMOVE_DUPLICATES files_with_cmake_lines)
  string(REPLACE "[" "(" findings "${findings}")
  string(REPLACE "]" ")" findings "${findings}")
  set(${out} "${findings}" PARENT_SCOPE)
  set(package_inspect_archive_names_paths "${archive_names_paths}" PARENT_SCOPE)
  set(package_inspect_cmake_lines "${files_with_cmake_lines}" PARENT_SCOPE)
endfunction()

# package_show_export(<installed tree>): the lines of the files of the export
# that say anything about the target.
function(package_show_export tree)
  set(directory "${tree}/${LIBDIR}/cmake/${package_name}")
  set(export "${directory}/${package_name}-targets.cmake")
  if(EXISTS "${export}")
    file(STRINGS "${export}" lines REGEX "^(add_library|set_target_properties|  INTERFACE_|\\))")
    message(STATUS "the target, as ${package_name}-targets.cmake creates it:")
    foreach(line IN LISTS lines)
      message(STATUS "  ${line}")
    endforeach()
  endif()
  file(GLOB per_configuration "${directory}/${package_name}-targets-*.cmake")
  list(SORT per_configuration)
  foreach(export IN LISTS per_configuration)
    file(STRINGS "${export}" lines REGEX "^(set_property|set_target_properties|  IMPORTED_|  \\))")
    get_filename_component(export_name "${export}" NAME)
    message(STATUS "and as ${export_name} completes it:")
    foreach(line IN LISTS lines)
      message(STATUS "  ${line}")
    endforeach()
  endforeach()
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
string(REGEX REPLACE "[ \t\r\n]+" " " install_said "${output}${errors}")
package_files_below("${prefix}" files)
message(STATUS "installed below the prefix:")
foreach(file IN LISTS files)
  message(STATUS "  ${file}")
endforeach()

# --- 2. The archive ----------------------------------------------------------------
package_archive_file(archive_file "${ARCHIVE_NAME}" "${CONFIG}")
set(installed_archive "${prefix}/${archive_file}")
set(package_archive_is_bitcode OFF)
if(EXISTS "${installed_archive}")
  message(STATUS "the installed archive, ${archive_file}:")
  package_members_are_objects("${installed_archive}" "${OBJECTS}" problem)
  if(problem)
    wrong("${problem}")
  endif()
endif()
if(package_archive_is_bitcode AND NOT ARCHIVE_NAMES_PATHS)
  # For step 4: bitcode names the source file it was made from.
  set(ARCHIVE_NAMES_PATHS "its members are LLVM bitcode, which names the source it was made from")
endif()
# What the installation said of it: the project's warning for an archive of
# LLVM bitcode (cmake/InstallPackage.cmake), there if and only if the
# objects are bitcode.
string(FIND "${install_said}" "the installed archive holds LLVM bitcode" at_bitcode_warning)
if(package_archive_is_bitcode AND at_bitcode_warning EQUAL -1)
  wrong("the installed archive holds LLVM bitcode, whose machine code a consumer's link makes, "
    "and `cmake --install` did not say so: ${install_said}")
elseif(package_archive_is_bitcode)
  message(STATUS "ok: `cmake --install` warned that the installed archive holds LLVM bitcode")
elseif(NOT at_bitcode_warning EQUAL -1)
  wrong("`cmake --install` warned of an archive of LLVM bitcode, and the objects of this tree "
    "are not bitcode: ${install_said}")
endif()

# --- 3., 4. and the list of 1. ----------------------------------------------------
string(TOLOWER "${CONFIG}" lower_config)
set(package_installed_configurations "${CONFIG}")
set(package_names_paths_${lower_config} "${ARCHIVE_NAMES_PATHS}")
set(package_configured_prefixes "${INSTALL_PREFIX}")
package_inspect("${prefix}" "${prefix}" findings)
foreach(finding IN LISTS findings)
  wrong("${finding}")
endforeach()
if(NOT findings)
  set(but_the_archive "")
  if(package_inspect_archive_names_paths)
    set(but_the_archive " but the archive, whose objects name them (the lines above),")
  endif()
  message(STATUS "ok: exactly the seven files of the package; the export sets "
    "INTERFACE_INCLUDE_DIRECTORIES and no other INTERFACE_ property; no file${but_the_archive} "
    "names the build tree, the source tree or the prefix")
  if(package_inspect_cmake_lines)
    message(STATUS "  (this tree was configured with the prefix ${INSTALL_PREFIX}: the files of "
      "the package have CMake's own lines for a symbolic link from /lib to /usr/lib, which "
      "name that prefix and take effect only in that directory)")
  endif()
endif()
package_show_export("${prefix}")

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
      if(file STREQUAL archive_file OR NOT EXISTS "${prefix}/${file}")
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
    if(EXISTS "${staged}/${archive_file}")
      message(STATUS "the archive installed with DESTDIR:")
      package_members_are_objects("${staged}/${archive_file}" "${OBJECTS}" problem)
      if(problem)
        wrong("${problem}")
        set(same OFF)
      endif()
    endif()
    if(same)
      message(STATUS "ok: installed with DESTDIR in front of the tree's own prefix "
        "(${INSTALL_PREFIX}), the headers and the four files of the package are byte for "
        "byte those of the installation to a prefix, and the archive has the same members")
    endif()
  endif()
endif()

# --- 6. The controls ------------------------------------------------------------------
# Each is a copy of the installed tree with one thing wrong, which the
# inspection above must report.
set(package_directory "${LIBDIR}/cmake/${package_name}")
set(package_inspect_a_control ON)
foreach(control file-too-many no-version-file interface-option prefix-in-config)
  set(copy "${WORK_DIR}/control-${control}")
  file(COPY "${prefix}/" DESTINATION "${copy}")
  if(control STREQUAL "file-too-many")
    file(WRITE "${copy}/${INCLUDEDIR}/shewchuk/pragma_state.h" "/* not a public header */\n")
    set(expected_finding "a file that the package does not have is installed: ${INCLUDEDIR}/shewchuk/pragma_state.h")
  elseif(control STREQUAL "no-version-file")
    file(REMOVE "${copy}/${package_directory}/${package_name}-config-version.cmake")
    set(expected_finding "a file of the package is not installed: ${package_directory}/${package_name}-config-version.cmake")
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
set(package_inspect_a_control OFF)

# --- 7. A second configuration, in the same prefix ------------------------------------
# Another tree of the project, in another configuration, installed to the
# prefix that this tree was installed to. In the configuration Debug, where
# the library compiles fastest; for a Debug tree, in Release, and with a
# compiler of the GNU kind without the flags of that configuration, so that
# the test stays short there too (what is asked is where the files of a
# configuration go, not what its objects are made with). With the flags, the
# compilers, the directories and the prefix of this tree: two trees that
# are configured alike write the same five files for every configuration.
# (Trees that are not: CMake's own rule of the export takes the files of the
# other configurations away when the file of the export changes. A tree
# configured for /usr and one configured for another prefix are such a
# pair, as the last part of this step shows for the file itself.)
if(lower_config STREQUAL "debug")
  set(second_config Release)
else()
  set(second_config Debug)
endif()
string(TOLOWER "${second_config}" lower_second_config)
string(TOUPPER "${second_config}" upper_second_config)
set(second "${WORK_DIR}/second")
package_toolchain_arguments(arguments)
list(APPEND arguments "-DCMAKE_BUILD_TYPE=${second_config}" -DSHEWCHUK_BUILD_TESTS=OFF
  "-DCMAKE_C_FLAGS=${C_FLAGS}" "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}"
  "-DCMAKE_INSTALL_LIBDIR=${LIBDIR}" "-DCMAKE_INSTALL_INCLUDEDIR=${INCLUDEDIR}"
  "-DCMAKE_INSTALL_PREFIX=${INSTALL_PREFIX}")
if(second_config STREQUAL "Release" AND KIND STREQUAL "gnu")
  list(APPEND arguments -DCMAKE_C_FLAGS_RELEASE= -DCMAKE_CXX_FLAGS_RELEASE=)
endif()
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" -S "${ROOT}" -B "${second}" ${arguments}
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "the project was not configured a second time, in the configuration "
    "${second_config}:\n${output}${errors}")
endif()
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" --build "${second}" --config "${second_config}"
    --target shewchuk_predicates
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "the library was not built a second time, in the configuration "
    "${second_config}:\n${output}${errors}")
endif()
# The five files that every configuration installs, as the first
# installation wrote them.
package_expected_files(shared_files "${ARCHIVE_NAME}")
set(first_hashes "")
foreach(file IN LISTS shared_files)
  set(hash "not installed")
  if(EXISTS "${prefix}/${file}")
    file(SHA256 "${prefix}/${file}" hash)
  endif()
  list(APPEND first_hashes "${hash}")
endforeach()
execute_process(
  COMMAND ${package_environment} "${CMAKE_COMMAND}" --install "${second}" --config "${second_config}"
    --prefix "${prefix}"
  OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "`cmake --install` of the second tree (${second_config}) to the prefix of "
    "the first failed:\n${output}${errors}")
endif()
set(index 0)
foreach(file IN LISTS shared_files)
  set(hash "not installed")
  if(EXISTS "${prefix}/${file}")
    file(SHA256 "${prefix}/${file}" hash)
  endif()
  list(GET first_hashes ${index} first_hash)
  math(EXPR index "${index} + 1")
  if(NOT hash STREQUAL first_hash)
    wrong("the installation of a second configuration changed ${file}, which the "
      "configurations share: a tree that is configured like this one must write the same file")
  endif()
endforeach()
package_files_below("${prefix}" files)
message(STATUS "a second tree of the project, configured as ${second_config}"
  " (${second}), is installed to the same prefix. Below the prefix now:")
foreach(file IN LISTS files)
  message(STATUS "  ${file}")
endforeach()

# The archive of each configuration is made of the objects of its own tree.
message(STATUS "the archive of ${CONFIG}, ${archive_file}, behind the second installation:")
if(NOT EXISTS "${prefix}/${archive_file}")
  wrong("behind the installation of a second configuration, the archive of ${CONFIG} is not "
    "where it was: ${archive_file}")
else()
  package_members_are_objects("${prefix}/${archive_file}" "${OBJECTS}" problem)
  if(problem)
    wrong("behind the installation of a second configuration (${second_config}) to the same "
      "prefix, the archive of ${CONFIG} is not what it was. A consumer built as ${CONFIG} "
      "links that file: ${problem}")
  endif()
endif()
package_archive_file(second_archive_file "${ARCHIVE_NAME}" "${second_config}")
file(GLOB_RECURSE second_objects "${second}/src/*.o" "${second}/src/*.obj")
list(LENGTH second_objects second_object_count)
list(LENGTH OBJECTS object_count)
package_objects_name_paths("${second_config}" package_names_paths_${lower_second_config})
message(STATUS "the archive of ${second_config}, ${second_archive_file}:")
if(NOT second_object_count EQUAL object_count)
  wrong("the library of the second tree is made of ${second_object_count} object files (those "
    "below ${second}/src), and the library of this tree of ${object_count}")
elseif(NOT EXISTS "${prefix}/${second_archive_file}")
  wrong("the archive of the second configuration is not in the directory of its own: "
    "${second_archive_file}")
else()
  package_members_are_objects("${prefix}/${second_archive_file}" "${second_objects}" problem)
  if(problem)
    wrong("the archive of ${second_config}: ${problem}")
  endif()
  if(package_archive_is_bitcode AND NOT package_names_paths_${lower_second_config})
    set(package_names_paths_${lower_second_config}
      "its members are LLVM bitcode, which names the source it was made from")
  endif()
endif()

# Steps 3 and 4 again, for the two.
set(package_installed_configurations "${CONFIG}" "${second_config}")
package_inspect("${prefix}" "${prefix}" findings)
foreach(finding IN LISTS findings)
  wrong("with ${CONFIG} and ${second_config} installed to one prefix: ${finding}")
endforeach()
if(NOT findings)
  set(but_the_archives "")
  if(package_inspect_archive_names_paths)
    set(but_the_archives " but an archive whose objects name them (the lines above)")
  endif()
  message(STATUS "ok: ${CONFIG} and ${second_config} in one prefix: two files more, the archive "
    "of ${second_config} in the directory of its own and the file of the export that names "
    "it; each archive has the objects of its own tree; each file of the export names the "
    "archive of its own configuration; the five files that the two share are byte for byte "
    "those of the first installation; no file${but_the_archives} names the build tree, the "
    "source tree, the prefix or the prefix that the trees were configured with")
endif()
package_show_export("${prefix}")

# A tree that is configured as a distribution configures one, with the
# prefix /usr: the second tree, configured again (its library is built and
# stays as it is), and installed to a prefix of its own. Not on a Windows
# host, where /usr is no absolute path.
if(NOT CMAKE_HOST_WIN32)
  set(usr_prefix "${WORK_DIR}/prefix-of-a-tree-for-usr")
  execute_process(
    COMMAND ${package_environment} "${CMAKE_COMMAND}" -S "${ROOT}" -B "${second}"
      -DCMAKE_INSTALL_PREFIX=/usr
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "the second tree was not configured again, with the prefix /usr:\n"
      "${output}${errors}")
  endif()
  # Always with --prefix: the tree is configured for /usr.
  execute_process(
    COMMAND ${package_environment} "${CMAKE_COMMAND}" --install "${second}"
      --config "${second_config}" --prefix "${usr_prefix}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "`cmake --install` of the second tree, configured with the prefix "
      "/usr, to a prefix of its own failed:\n${output}${errors}")
  endif()
  # The directories of that tree, as its cache has them now. They need not
  # be those of this one: where the system has a directory of libraries per
  # architecture (Debian, Ubuntu), GNUInstallDirs gives a tree with the
  # prefix /usr that directory, lib/<architecture>, and it gives it to a
  # tree whose prefix becomes /usr too, whatever the directory was before.
  set(tree_libdir "${LIBDIR}")
  set(tree_includedir "${INCLUDEDIR}")
  foreach(directory LIBDIR INCLUDEDIR)
    file(STRINGS "${second}/CMakeCache.txt" entry REGEX "^CMAKE_INSTALL_${directory}:[A-Z]+=")
    if(NOT entry MATCHES "^CMAKE_INSTALL_${directory}:[A-Z]+=(.*)$")
      message(FATAL_ERROR "the cache of the second tree has no CMAKE_INSTALL_${directory}")
    endif()
    set(${directory} "${CMAKE_MATCH_1}")
  endforeach()
  set(package_directory "${LIBDIR}/cmake/${package_name}")
  package_files_below("${usr_prefix}" files)
  message(STATUS "the second tree, configured again with the prefix /usr (its directory of "
    "libraries is then ${LIBDIR}), installed to a prefix of its own:")
  foreach(file IN LISTS files)
    message(STATUS "  ${file}")
  endforeach()
  set(package_installed_configurations "${second_config}")
  set(package_configured_prefixes /usr)
  package_inspect("${usr_prefix}" "${usr_prefix}" findings)
  foreach(finding IN LISTS findings)
    wrong("a tree configured with the prefix /usr, installed to another prefix: ${finding}")
  endforeach()
  if(package_inspect_cmake_lines)
    string(REPLACE ";" ", " shown_files "${package_inspect_cmake_lines}")
    set(cmake_lines_said "CMake's own lines for a symbolic link from /lib to /usr/lib (in "
      "${shown_files}) name that prefix, and no other line does")
  else()
    set(cmake_lines_said "CMake wrote no lines of its own for it into the files of the package "
      "(it does for a package directory below /usr/lib, /usr/lib64 or /usr/libx32; here it is "
      "/usr/${package_directory}), and no line names that prefix")
  endif()
  string(REPLACE ";" "" cmake_lines_said "${cmake_lines_said}")
  if(NOT findings)
    message(STATUS "ok: the second tree, configured again with the prefix /usr, as a "
      "distribution's is, and installed to a prefix of its own: ${cmake_lines_said}")
  endif()
  # The control: that prefix in one more line of the configuration file.
  set(copy "${WORK_DIR}/control-configured-prefix")
  file(COPY "${usr_prefix}/" DESTINATION "${copy}")
  file(APPEND "${copy}/${package_directory}/${package_name}-config.cmake"
    "set(shewchuk_revisited_INCLUDE_DIR \"/usr/${INCLUDEDIR}\")\n")
  set(expected_finding
    "${package_directory}/${package_name}-config.cmake contains the absolute path /usr")
  set(package_inspect_a_control ON)
  package_inspect("${copy}" "${usr_prefix}" findings)
  set(package_inspect_a_control OFF)
  string(FIND "${findings}" "${expected_finding}" at)
  list(LENGTH findings count)
  if(at EQUAL -1 OR NOT count EQUAL 1)
    string(REPLACE ";" ", " findings "${findings}")
    wrong("the control 'configured-prefix' failed: a copy of that tree with the prefix /usr in "
      "one more line of the configuration file must give that one finding, and gives ${count} "
      "(${findings})")
  else()
    message(STATUS "ok: control 'configured-prefix': reported (\"${expected_finding}\")")
  endif()
  set(package_installed_configurations "${CONFIG}" "${second_config}")
  set(package_configured_prefixes "${INSTALL_PREFIX}")
  set(LIBDIR "${tree_libdir}")
  set(INCLUDEDIR "${tree_includedir}")
  set(package_directory "${LIBDIR}/cmake/${package_name}")
endif()

# --- 8. The consumer, against the moved tree ---------------------------------------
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
# The requests for a version, as one argument each: a list would be taken
# apart on the way.
string(REPLACE ";" "|" requests_found "${REQUESTS_FOUND}")
string(REPLACE ";" "|" requests_refused "${REQUESTS_REFUSED}")
list(APPEND arguments "-DCMAKE_BUILD_TYPE=${CONFIG}" "-DCMAKE_PREFIX_PATH=${moved}"
  -DCMAKE_NO_SYSTEM_FROM_IMPORTED=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ${warnings_as_errors}
  "-DCMAKE_C_FLAGS=${consumer_c_flags}" "-DCMAKE_CXX_FLAGS=${consumer_cxx_flags}"
  "-DSHEWCHUK_PACKAGE_REQUESTS_FOUND=${requests_found}"
  "-DSHEWCHUK_PACKAGE_REQUESTS_REFUSED=${requests_refused}")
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
# What CMake said while it configured the consumer: its messages for the
# requests that the package refuses are in it.
set(consumer_configure_said "${output}${errors}")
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
set(moved_location "${moved}/${archive_file}")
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
  wrong("the consumer, built as ${CONFIG}, links '${consumer_sees_location}' and not the "
    "archive of ${CONFIG} of the moved tree, ${archive_file}")
endif()
# The two installed configurations, each with its own archive.
set(expected_configurations "")
foreach(config IN LISTS package_installed_configurations)
  string(TOUPPER "${config}" upper_config)
  list(APPEND expected_configurations "${upper_config}")
  package_archive_file(file "${ARCHIVE_NAME}" "${config}")
  set(expected_location "${moved}/${file}")
  set(seen_configuration_location "${consumer_sees_IMPORTED_LOCATION_${upper_config}}")
  foreach(path expected_location seen_configuration_location)
    if(EXISTS "${${path}}")
      file(REAL_PATH "${${path}}" ${path})
    endif()
  endforeach()
  if(NOT seen_configuration_location STREQUAL expected_location)
    wrong("in the consumer, the archive of shewchuk::predicates for the configuration ${config} "
      "is '${consumer_sees_IMPORTED_LOCATION_${upper_config}}' and not ${file} of the moved tree")
  endif()
endforeach()
set(seen_configurations "${consumer_sees_IMPORTED_CONFIGURATIONS}")
list(SORT expected_configurations)
list(SORT seen_configurations)
if(NOT seen_configurations STREQUAL expected_configurations)
  string(REPLACE ";" ", " shown_seen "${seen_configurations}")
  string(REPLACE ";" ", " shown_expected "${expected_configurations}")
  wrong("in the consumer, shewchuk::predicates has the configurations ${shown_seen}, and "
    "${shown_expected} were installed")
endif()
string(REPLACE ";" ", " shown_configurations "${consumer_sees_IMPORTED_CONFIGURATIONS}")
message(STATUS "what the consumer's CMake knows of shewchuk::predicates: an imported "
  "${consumer_sees_TYPE}, built as ${CONFIG} it links ${consumer_sees_location}, include "
  "directory ${consumer_sees_INTERFACE_INCLUDE_DIRECTORIES}; compile options "
  "'${consumer_sees_INTERFACE_COMPILE_OPTIONS}', definitions "
  "'${consumer_sees_INTERFACE_COMPILE_DEFINITIONS}', features "
  "'${consumer_sees_INTERFACE_COMPILE_FEATURES}', link options "
  "'${consumer_sees_INTERFACE_LINK_OPTIONS}', link libraries "
  "'${consumer_sees_INTERFACE_LINK_LIBRARIES}'; configurations "
  "${shown_configurations}, and for ${upper_second_config} the archive "
  "${consumer_sees_IMPORTED_LOCATION_${upper_second_config}}")

# The version. What the package states is the version of the project, the
# one that project() names: nothing in between writes a number.
if(NOT consumer_sees_version STREQUAL VERSION)
  wrong("find_package(${package_name} CONFIG REQUIRED) leaves ${package_name}_VERSION "
    "'${consumer_sees_version}', and the version of the project is ${VERSION}")
else()
  message(STATUS "ok: find_package(${package_name} CONFIG REQUIRED), a request without a "
    "version, is found, and ${package_name}_VERSION is ${consumer_sees_version}, the version "
    "of the project")
endif()
# The requests for a version, each with the answer it must get. Every
# request of the facts must have been made: the consumer makes those it is
# given, in the order of the two lists.
set(expected_requests ${REQUESTS_FOUND} ${REQUESTS_REFUSED})
list(LENGTH expected_requests expected_request_count)
if(NOT version_request_count EQUAL expected_request_count OR expected_request_count EQUAL 0)
  wrong("the consumer made ${version_request_count} requests for a version, and the facts "
    "of this tree have ${expected_request_count}")
endif()
# CMake breaks the lines of a message where it likes: read as one line.
string(REGEX REPLACE "[ \t\r\n]+" " " configure_said "${consumer_configure_said}")
set(request_index 0)
foreach(request IN LISTS expected_requests)
  set(made "${version_request_${request_index}}")
  set(found "${version_request_${request_index}_found}")
  set(stated "${version_request_${request_index}_version}")
  set(considered "${version_request_${request_index}_considered}")
  math(EXPR request_index "${request_index} + 1")
  string(REPLACE ";" ", " shown_considered "${considered}")
  if(NOT made STREQUAL request)
    wrong("the consumer asked for '${made}' where the facts of this tree have the request "
      "'${request}'")
  elseif(request IN_LIST REQUESTS_FOUND)
    if(NOT found OR NOT stated STREQUAL VERSION)
      wrong("find_package(${package_name} ${request} CONFIG) was answered with FOUND '${found}' "
        "and the version '${stated}' (considered: '${shown_considered}'): the package states "
        "the version ${VERSION}, and must answer this request")
    else()
      message(STATUS "ok: find_package(${package_name} ${request} CONFIG QUIET) is found: "
        "${package_name}_VERSION '${stated}'")
    endif()
  else()
    # Every file that CMake considered is one of this package, with the
    # version of the project and nothing behind it (no "(64bit)": the
    # consumer is built for the target of the archive).
    set(only_this_version ON)
    foreach(version IN LISTS considered)
      if(NOT version STREQUAL VERSION)
        set(only_this_version OFF)
      endif()
    endforeach()
    # CMake's own message for the request: it names what was asked for (a
    # version, or a range of versions) and the version that is installed.
    string(REGEX REPLACE " .*$" "" requested "${request}")
    string(FIND "${configure_said}" "requested version \"${requested}\"" at_requested)
    if(at_requested EQUAL -1)
      string(FIND "${configure_said}" "requested version range \"${requested}\"" at_requested)
    endif()
    string(FIND "${configure_said}" "${package_name}-config.cmake, version: ${VERSION}" at_version)
    if(found OR NOT considered OR NOT only_this_version)
      wrong("find_package(${package_name} ${request} CONFIG) was answered with FOUND '${found}' "
        "(considered: '${shown_considered}'): the package states the version ${VERSION}, and "
        "must refuse this request, as a package of that version")
    elseif(at_requested EQUAL -1 OR at_version EQUAL -1)
      wrong("find_package(${package_name} ${request} CONFIG) is refused, and what CMake said "
        "while it configured the consumer does not name the request and the installed "
        "version (\"requested version \"${requested}\"\", \"${package_name}-config.cmake, "
        "version: ${VERSION}\"): ${configure_said}")
    else()
      message(STATUS "ok: find_package(${package_name} ${request} CONFIG) is refused: "
        "${package_name}_FOUND '${found}', considered and not accepted: version "
        "'${shown_considered}'")
    endif()
  endif()
endforeach()
# CMake's messages for the refused requests, as a consumer reads them.
string(REPLACE "\r\n" "\n" consumer_configure_said "${consumer_configure_said}")
string(REGEX MATCHALL "CMake Warning at [^\n]*find_package[^\n]*\n(  [^\n]*\n|\n)*" warnings
  "${consumer_configure_said}\n")
foreach(warning IN LISTS warnings)
  string(STRIP "${warning}" warning)
  message(STATUS "CMake said:\n${warning}")
endforeach()
# A consumer whose pointers have another size than the archive's.
if(SIZEOF_VOID_P AND consumer_pointer_size)
  math(EXPR archive_bits "${SIZEOF_VOID_P} * 8")
  set(expected_considered "${VERSION} (${archive_bits}bit)")
  set(only_this_version ON)
  foreach(version IN LISTS other_pointer_size_considered)
    if(NOT version STREQUAL expected_considered)
      set(only_this_version OFF)
    endif()
  endforeach()
  string(REPLACE ";" ", " shown_considered "${other_pointer_size_considered}")
  if(NOT consumer_pointer_size STREQUAL SIZEOF_VOID_P)
    wrong("the consumer's pointers have ${consumer_pointer_size} bytes and those of this tree "
      "${SIZEOF_VOID_P}: the consumer is not built for the target of the archive, and the "
      "rows above show nothing")
  elseif(other_pointer_size_found OR NOT other_pointer_size_considered OR NOT only_this_version)
    wrong("a consumer whose pointers have ${other_pointer_size} bytes was answered with FOUND "
      "'${other_pointer_size_found}' (considered: '${shown_considered}'): the archive is for "
      "pointers of ${SIZEOF_VOID_P} bytes, and the version file must refuse such a consumer "
      "and say so (\"${expected_considered}\")")
  else()
    message(STATUS "ok: a consumer whose pointers have ${other_pointer_size} bytes (this one "
      "is told that size for one request; its own is ${consumer_pointer_size}) is refused: "
      "${package_name}_FOUND '${other_pointer_size_found}', considered and not accepted: "
      "version '${shown_considered}'")
  endif()
else()
  wrong("the pointer size of this tree ('${SIZEOF_VOID_P}') or of the consumer "
    "('${consumer_pointer_size}') is not known: the version file compares them")
endif()

if(NOT optional_component_request_found OR optional_component_request_reason)
  wrong("find_package(${package_name} CONFIG OPTIONAL_COMPONENTS exact) was answered with FOUND "
    "'${optional_component_request_found}' and the reason "
    "'${optional_component_request_reason}': an optional component that is not there does not "
    "fail the request, and a request that is found must leave no reason for \"not found\" in "
    "the caller's variables")
else()
  message(STATUS "ok: find_package(${package_name} CONFIG QUIET OPTIONAL_COMPONENTS exact) is "
    "found, ${package_name}_FOUND '${optional_component_request_found}', and leaves "
    "${package_name}_NOT_FOUND_MESSAGE empty")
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
set(programs_not_run "")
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
    list(APPEND programs_not_run "${program}")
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
if(programs_not_run)
  # The last line, and only behind everything that could fail: ctest reads
  # it as "skipped" (SKIP_REGULAR_EXPRESSION, CMakeLists.txt).
  message(STATUS "SKIPPED: in part. The consumer's two programs are programs for another "
    "machine (${SYSTEM_NAME}, ${SYSTEM_PROCESSOR}) and this tree names no emulator, so they "
    "were built and not run: no sign was asked of the installed library. Everything else of "
    "this test was asked and holds")
  return()
endif()
message(STATUS "the installed package: seven files for a configuration and two more for a "
  "second, the objects of the build trees, a target without options, no path of this machine "
  "in the headers and in the files of the package, and a consumer of the moved tree that is "
  "compiled with -ffast-math (/fp:fast) and gets the exact signs")
