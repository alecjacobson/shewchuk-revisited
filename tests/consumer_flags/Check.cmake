# cmake -DWORK_DIR=<scratch directory> -DGENERATOR=<CMake generator>
#       -DKIND=gnu|msvc|clang-cl -DCOMPILER_ID=<CMake's id of the C++ compiler>
#       -DSTRICT=<the project's options for it>
#       [-DSTRICT_GROUP=<the entry that the target shewchuk_strict_fp has them as>]
#       [-DROOT=<a tree of the project; default: the one this file is in>]
#       [-DMAKE_PROGRAM=<build tool>] [-DGENERATOR_TOOLSET=...] [-DGENERATOR_PLATFORM=...]
#       [-DC_COMPILER=...] [-DCXX_COMPILER=...] [-DC_FLAGS=...] [-DCXX_FLAGS=...]
#       [-DTOOLCHAIN_FILE=...] [-DSYSTEM_NAME=...] [-DSYSTEM_PROCESSOR=...]
#       [-DOSX_ARCHITECTURES=...] [-DTARGET_ARCH=...] [-DHAS_FMA=ON|OFF]
#       [-DLTO_SUPPORTED=ON|OFF] [-DJOBS=<rows built at once>]
#       -P tests/consumer_flags/Check.cmake
#
# A flag among the flags of a consuming project must not reach the library
# (issue #125; docs/building.md, "A consumer's flags in front of the
# project's options"). The project's options stand behind a consumer's on
# the command line of src/predicates.cpp and take them back; two kinds of
# flag got past that, each with a wrong sign for a finite input:
#
#   (A) an option of the project that the consumer gives too, followed by
#       its opposite: add_compile_options(-ffp-contract=off) and then
#       add_compile_options(-ffp-contract=fast). CMake dropped the project's
#       own option as a repetition of the consumer's first, and the
#       consumer's second had the last word.
#   (B) an option for clang's compiler proper, -Xclang -ffp-contract=fast
#       (=on, =fast-honor-pragmas), which the driver puts behind every option
#       of its own, the project's -ffp-contract=off among them. The rows have
#       the mode "fast", by each route: the other two are taken back by a
#       pragma of the source too, and would not show whether the project's
#       option arrived.
#
#   (C) a file that a flag includes in front of every source (-include;
#       /FI with MSVC and clang-cl), with a pragma that sets the state the
#       source is then compiled in: "#pragma clang fp contract(fast)",
#       "#pragma GCC optimize(...)". No option takes a pragma back; the
#       sources of the library put that state back themselves, or refuse it
#       (src/pragma_state.h). library.forced_include has every pragma, on the
#       sources alone; the rows named "include-..." here have some of them in
#       a consumer project, by two of the ways.
#
# This script asks the target that a consumer links, in the place where that
# matters. It configures a consumer project (CMakeLists.txt in this
# directory: the library by add_subdirectory()) once without such a flag and
# once per row of the table below, builds the library's target and one
# object of the consumer's own, and compares the object files, byte for
# byte (by their SHA-256).
#
# Required of a row:
#   - every object of shewchuk_predicates is the one of the consumer project
#     without the flag;
#   - the consumer's own object is NOT (the control: a flag that did not
#     reach the compiler, or that does nothing for this target at this
#     optimization level, would pass the first requirement and show
#     nothing).
# The rows named "group-..." are about the remedy for (A) itself. The
# project gives its options as one group, which CMake does not take apart;
# but CMake would drop the group too if the consumer had given the same
# entry. A consumer that gives the project's options as a group of its own,
# typed as one types it ("SHELL:-fno-fast-math -ffp-contract=off"), and
# then their opposite, must get the library's objects as every other row:
# the project's group is spaced otherwise and is another text. A consumer
# that gives the very text of the project's group (-DSTRICT_GROUP=..., read
# from the target) is refused: required of those rows is that the
# configuration stops, with the message of cmake/StrictFloatingPoint.cmake
# that names the entry.
#
# The routes, which are the ways a consumer has of giving a flag to every
# target (the fields of a row: name, route, argument, what is required, and
# what the row needs of the target):
#   flags      CMAKE_CXX_FLAGS;
#   config     CMAKE_CXX_FLAGS_RELEASE, the flags of the build type;
#   env        the environment variable CXXFLAGS when the project is first
#              configured;
#   toolchain  CMAKE_CXX_FLAGS_INIT in a toolchain file;
#   options    add_compile_options() in the directory that adds the library:
#              the calls separated by ",", the arguments of one call by "|".
#   include-flags, include-options
#              a file that this script writes, included in front of every
#              source by a flag in CMAKE_CXX_FLAGS or given with
#              add_compile_options(). The argument of the row is what the
#              file has: its pragmas, separated by "|". The file also
#              defines a macro that the consumer's own source asks for, so
#              that the consumer's own object changes wherever the file was
#              read in front of it, whatever its pragmas do there;
#   unity      CMAKE_UNITY_BUILD=ON for every target: no flag. The library's
#              target is never a unity build (src/CMakeLists.txt), so its
#              objects are those of the reference, and the consumer's own
#              object is the one of a unity file.
#
# Two more requirements than "same", for the rows of kind (C):
#   build-refused:<text>          the build stops, and its log has the text
#                                 that names what was found;
#   same-or-build-refused:<text>  one or the other. For a pragma that GCC
#                                 16 shows by a macro and GCC 13 to 15 do
#                                 not (the guard of the source refuses it
#                                 where it sees it), and for a rounding
#                                 direction, which is refused with a clang
#                                 but for a target for which clang ignores
#                                 that pragma (WebAssembly).
#
# How the consumer projects are built. With the compiler, the generator and
# the flags of the tree this test is run from, so for the same target, and
# in the configuration Release with an optimization level of their own, the
# lowest at which contraction shows in the library's object: -O2 for GCC,
# -O1 for a clang (at -O0 neither compiler contracts under
# -ffp-contract=fast). The level of the tree does not matter to what is
# asked, and the library compiles two to three times faster than at -O3.
# Every consumer project, the one without a flag too, has -ffp-contract=off
# among its own flags, so that the consumer's own object contracts only
# where a row asks for it; and on x86 -mfma (for clang-cl /arch:AVX2), so
# that there is a fused multiply-add to contract to also where the tree's
# flags have none (nothing that is built here is run). Where the target has
# none at all (WebAssembly, 32-bit Arm without VFPv4), the rows that ask for
# contraction are not run, and the script says so: they could show nothing.
# The consumer projects of MSVC are built with /O2 and /arch:AVX2: MSVC
# contracts under its pragma only where it optimizes and has the
# instruction.
# With MSVC and with clang-cl the consumer projects have /Brepro: without it
# an object carries the time of its compilation, and two are the same file
# only if they were made in the same second. An object of MSVC also names
# the place of its compilation, so with MSVC every consumer project is built
# in one and the same directory, one after the other.
#
# Rows are built JOBS at a time (two unless told otherwise; with clang-cl
# three, with MSVC always one), each in a process of its own: this script
# again, with -DROW_NAME=...
#
# A tree of the project from before the remedy can be asked the same
# questions (-DROOT=...): that is the negative control of this test.

cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)

if(NOT ROOT)
  get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
endif()
set(consumer_source "${CMAKE_CURRENT_LIST_DIR}")

# --- The flags of every consumer project of this script --------------------
set(is_clang OFF)
if(COMPILER_ID MATCHES "^(Clang|AppleClang)$")
  set(is_clang ON)
endif()
set(is_x86 OFF)
if(TARGET_ARCH MATCHES "^(x86_64|AMD64|amd64|x86|X86|i[3-6]86)$")
  set(is_x86 ON)
endif()
set(base_flags "")
set(contraction_shows OFF)
if(KIND STREQUAL "gnu")
  set(base_flags "-ffp-contract=off")
  if(is_x86)
    string(APPEND base_flags " -mfma")
    set(contraction_shows ON)
  elseif(HAS_FMA)
    set(contraction_shows ON)
  endif()
  if(is_clang)
    set(level_flags "-O1 -DNDEBUG")
  else()
    set(level_flags "-O2 -DNDEBUG")
  endif()
elseif(KIND STREQUAL "clang-cl")
  set(base_flags "/clang:-ffp-contract=off /arch:AVX2 /Brepro")
  set(contraction_shows ON)
  set(level_flags "/clang:-O1 /DNDEBUG")
  # Its generator starts slowly, and its rows are the most: three at a time.
  set(default_jobs 3)
elseif(KIND STREQUAL "msvc")
  # /O2 and /arch:AVX2: MSVC contracts under "#pragma fp_contract(on)" only
  # where it optimizes and has the instruction, and a row with that pragma
  # must be able to show something.
  set(base_flags "/arch:AVX2 /Brepro")
  set(level_flags "/O2 /DNDEBUG")
  # An object of MSVC names the place of its compilation: every consumer
  # project is built in the same directory, one after the other.
  set(one_build_directory ON)
else()
  message(STATUS "SKIPPED: no rows for a compiler of kind '${KIND}'")
  return()
endif()
string(STRIP "${CXX_FLAGS} ${base_flags}" consumer_cxx_flags)
if(one_build_directory)
  set(JOBS 1)
elseif(NOT JOBS AND default_jobs)
  set(JOBS ${default_jobs})
elseif(NOT JOBS)
  set(JOBS 2)
endif()

# --- One row, in a process of its own ---------------------------------------
# It leaves in its directory: the logs, the command lines if the generator
# wrote them, and result.cmake with what became of it and the SHA-256 of
# every object of the library and of the consumer's own.
if(DEFINED ROW_NAME)
  set(row_dir "${WORK_DIR}/${ROW_NAME}")
  set(build "${row_dir}/build")
  if(one_build_directory)
    set(build "${WORK_DIR}/build")
    file(REMOVE_RECURSE "${build}")
  endif()
  file(REMOVE_RECURSE "${row_dir}")
  file(MAKE_DIRECTORY "${row_dir}")
  string(TIMESTAMP started "%s" UTC)

  set(arguments -S "${consumer_source}" -B "${build}" -G "${GENERATOR}")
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
  if(NOT GENERATOR MATCHES "Visual Studio" AND NOT TOOLCHAIN_FILE)
    list(APPEND arguments "-DCMAKE_C_COMPILER=${C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}")
  endif()
  if(SYSTEM_NAME)
    list(APPEND arguments "-DCMAKE_SYSTEM_NAME=${SYSTEM_NAME}"
      "-DCMAKE_SYSTEM_PROCESSOR=${SYSTEM_PROCESSOR}")
  endif()
  if(OSX_ARCHITECTURES)
    list(APPEND arguments "-DCMAKE_OSX_ARCHITECTURES=${OSX_ARCHITECTURES}")
  endif()
  list(APPEND arguments -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
    "-DCMAKE_C_FLAGS_RELEASE=${level_flags}" "-DSHEWCHUK_ROOT=${ROOT}")

  # The flag, by the route of the row. The environment of this process may
  # have CFLAGS and CXXFLAGS of its own (a leg of the CI gives its flags
  # that way): every consumer project is configured without them.
  set(environment --unset=CFLAGS --unset=CXXFLAGS)
  set(cxx_flags_release "${level_flags}")
  set(toolchain "${TOOLCHAIN_FILE}")
  set(flags_on_the_command_line ON)
  if(ROW_ROUTE STREQUAL "flags")
    string(APPEND consumer_cxx_flags " ${ROW_ARGUMENT}")
  elseif(ROW_ROUTE STREQUAL "config")
    string(APPEND cxx_flags_release " ${ROW_ARGUMENT}")
  elseif(ROW_ROUTE STREQUAL "env")
    list(APPEND environment "CXXFLAGS=${consumer_cxx_flags} ${ROW_ARGUMENT}")
    set(flags_on_the_command_line OFF)
  elseif(ROW_ROUTE STREQUAL "toolchain")
    set(toolchain "${row_dir}/toolchain.cmake")
    set(text "# Written by tests/consumer_flags/Check.cmake: a toolchain file with a flag.\n")
    if(TOOLCHAIN_FILE)
      string(APPEND text "include(\"${TOOLCHAIN_FILE}\")\n")
    endif()
    string(APPEND text
      "set(CMAKE_CXX_FLAGS_INIT \"${consumer_cxx_flags} ${ROW_ARGUMENT}\")\n")
    if(NOT TOOLCHAIN_FILE AND NOT GENERATOR MATCHES "Visual Studio")
      string(APPEND text "set(CMAKE_C_COMPILER \"${C_COMPILER}\")\n"
        "set(CMAKE_CXX_COMPILER \"${CXX_COMPILER}\")\n")
    endif()
    file(WRITE "${toolchain}" "${text}")
    set(flags_on_the_command_line OFF)
  elseif(ROW_ROUTE STREQUAL "options")
    list(APPEND arguments "-DSHEWCHUK_CONSUMER_OPTIONS=${ROW_ARGUMENT}")
  elseif(ROW_ROUTE MATCHES "^include-(flags|options)$")
    # The file with the pragmas of the row, and the flag that includes it in
    # front of every source.
    set(forced "${row_dir}/forced_include.h")
    string(REPLACE "|" "\n#pragma " contents "#pragma ${ROW_ARGUMENT}\n")
    file(WRITE "${forced}" "${contents}#define SHEWCHUK_FLAGS_CONSUMER_FORCED_INCLUDE 1\n")
    if(KIND STREQUAL "gnu" AND ROW_ROUTE STREQUAL "include-flags")
      string(APPEND consumer_cxx_flags " -include \"${forced}\"")
    elseif(KIND STREQUAL "gnu")
      list(APPEND arguments "-DSHEWCHUK_CONSUMER_OPTIONS=-include|${forced}")
    elseif(ROW_ROUTE STREQUAL "include-flags")
      string(APPEND consumer_cxx_flags " /FI\"${forced}\"")
    else()
      list(APPEND arguments "-DSHEWCHUK_CONSUMER_OPTIONS=/FI${forced}")
    endif()
  elseif(ROW_ROUTE STREQUAL "unity")
    list(APPEND arguments -DCMAKE_UNITY_BUILD=ON)
  elseif(NOT ROW_ROUTE STREQUAL "none")
    message(FATAL_ERROR "row ${ROW_NAME}: no route '${ROW_ROUTE}'")
  endif()
  if(toolchain)
    list(APPEND arguments "-DCMAKE_TOOLCHAIN_FILE=${toolchain}")
  endif()
  if(flags_on_the_command_line)
    list(APPEND arguments "-DCMAKE_CXX_FLAGS=${consumer_cxx_flags}")
  endif()
  list(APPEND arguments "-DCMAKE_C_FLAGS=${C_FLAGS}"
    "-DCMAKE_CXX_FLAGS_RELEASE=${cxx_flags_release}")

  set(status built)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env ${environment} "${CMAKE_COMMAND}" ${arguments}
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  file(WRITE "${row_dir}/configure.log" "${output}${errors}")
  if(NOT result EQUAL 0)
    set(status configure-failed)
  else()
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E env ${environment} "${CMAKE_COMMAND}" --build "${build}"
        --config Release --target shewchuk_predicates shewchuk_flags_consumer_own
      OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
    file(WRITE "${row_dir}/build.log" "${output}${errors}")
    if(NOT result EQUAL 0)
      set(status build-failed)
    endif()
  endif()
  set(library_hashes "")
  set(own_hashes "")
  if(status STREQUAL "built")
    if(EXISTS "${build}/objects-Release.cmake")
      include("${build}/objects-Release.cmake")
    endif()
    if(NOT library_objects OR NOT own_objects)
      set(status no-objects-named)
    endif()
    foreach(kind library own)
      foreach(object IN LISTS ${kind}_objects)
        if(EXISTS "${object}")
          file(SHA256 "${object}" hash)
          get_filename_component(file_name "${object}" NAME)
          list(APPEND ${kind}_hashes "${file_name}=${hash}")
        else()
          set(status object-missing)
        endif()
      endforeach()
    endforeach()
  endif()
  if(EXISTS "${build}/compile_commands.json")
    file(COPY "${build}/compile_commands.json" DESTINATION "${row_dir}")
  endif()
  string(TIMESTAMP ended "%s" UTC)
  math(EXPR seconds "${ended} - ${started}")
  file(WRITE "${row_dir}/result.cmake"
    "set(row_status ${status})\nset(row_seconds ${seconds})\n"
    "set(row_library \"${library_hashes}\")\nset(row_own \"${own_hashes}\")\n")
  return()
endif()

# --- The rows ------------------------------------------------------------------
# "<name>@<route>@<argument>@<required>@<needs>": required is "same" (the
# library's objects are those of the reference, the consumer's own is not)
# or "refused" (the configuration stops at the project's message); needs is
# "contraction" (a fused multiply-add to contract to), "lto", or nothing.
set(rows "reference@none@@@")
if(KIND STREQUAL "gnu")
  list(APPEND rows
    "pair-ffp-contract@options@-ffp-contract=off,-ffp-contract=fast@same@contraction"
    "pair-fno-fast-math@options@-fno-fast-math,-ffast-math@same@")
  if(is_clang)
    # Kind (B) by each of the five routes, and always the mode "fast": the
    # one that nothing but the project's -Xclang -ffp-contract=off takes
    # back. "on" and "fast-honor-pragmas" are taken back by the pragma of the
    # source as well (src/pragma_state.h), so a row with one of them passes
    # with the project's option taken out, and says nothing about the route.
    list(APPEND rows
      "pair-xclang-ffp-contract@options@-Xclang|-ffp-contract=off,SHELL:-Xclang -ffp-contract=fast@same@contraction"
      "xclang-fast-in-flags@flags@-Xclang -ffp-contract=fast@same@contraction"
      "xclang-fast-in-config-flags@config@-Xclang -ffp-contract=fast@same@contraction"
      "xclang-fast-in-env@env@-Xclang -ffp-contract=fast@same@contraction"
      "xclang-fast-in-toolchain-file@toolchain@-Xclang -ffp-contract=fast@same@contraction"
      "xclang-fast-in-options@options@-Xclang|-ffp-contract=fast@same@contraction")
    list(APPEND rows "group-as-typed@options@SHELL:${STRICT},-ffast-math@same@")
    list(APPEND rows
      "include-contract-fast-in-flags@include-flags@clang fp contract(fast)@same@contraction"
      "include-optimize-off-in-options@include-options@clang optimize off@same@"
      "include-fenv-round-downward-in-flags@include-flags@STDC FENV_ROUND FE_DOWNWARD@same-or-build-refused:shewchuk_refuses_fenv_round_or_eval_method@")
  elseif(DEFINED LTO_SUPPORTED AND NOT LTO_SUPPORTED)
    list(APPEND rows "group-as-typed@options@SHELL:${STRICT},-ffast-math@same@")
  else()
    list(APPEND rows
      "pair-fno-lto@options@-fno-lto,-flto@same@lto"
      "group-as-typed@options@SHELL:${STRICT}|SHELL:-fno-lto,-ffast-math|-flto@same@lto"
      "group-fno-lto-copied@options@SHELL: -fno-lto,-flto@refused@")
  endif()
  if(NOT is_clang)
    list(APPEND rows
      "include-fp-contract-fast-in-flags@include-flags@GCC optimize(\"fp-contract=fast\")@same@contraction"
      "include-fast-math-in-options@include-options@GCC optimize(\"fast-math\")@same-or-build-refused:the predicates are not exact under fast-math style floating-point flags@")
  endif()
  set(opposite "-ffast-math")
elseif(KIND STREQUAL "clang-cl")
  list(APPEND rows
    "pair-ffp-contract@options@/clang:-ffp-contract=off,/clang:-ffp-contract=fast@same@contraction"
    "pair-fno-fast-math@options@/clang:-fno-fast-math,/clang:-ffast-math@same@"
    "pair-xclang-ffp-contract@options@-Xclang|-ffp-contract=off,SHELL:-Xclang -ffp-contract=fast@same@contraction"
    "xclang-fast-in-flags@flags@-Xclang -ffp-contract=fast@same@contraction"
    "xclang-fast-in-config-flags@config@-Xclang -ffp-contract=fast@same@contraction"
    "xclang-fast-in-env@env@-Xclang -ffp-contract=fast@same@contraction"
    "xclang-fast-in-toolchain-file@toolchain@-Xclang -ffp-contract=fast@same@contraction"
    "xclang-fast-in-options@options@-Xclang|-ffp-contract=fast@same@contraction"
    "group-as-typed@options@SHELL:${STRICT},/clang:-ffast-math@same@"
    "include-contract-fast-in-flags@include-flags@clang fp contract(fast)@same@contraction"
    "include-microsoft-optimize-off-in-options@include-options@optimize(\"\", off)@same@"
    "include-fenv-round-downward-in-flags@include-flags@STDC FENV_ROUND FE_DOWNWARD@same-or-build-refused:shewchuk_refuses_fenv_round_or_eval_method@")
  set(opposite "/clang:-ffast-math")
else()
  list(APPEND rows
    "pair-fp-model@options@${STRICT},/fp:fast@same@"
    "group-as-typed@options@SHELL:${STRICT},/fp:fast@same@"
    "include-fp-contract-on-in-flags@include-flags@fp_contract(on)@same@"
    "include-optimize-off-in-options@include-options@optimize(\"\", off)@same@")
  set(opposite "/fp:fast")
endif()
# Every compiler: the consumer asks for unity builds.
list(APPEND rows "unity-build@unity@@same@")
# The text of the project's own group, as the target has it (where it has
# one for both languages): copied by a consumer, it is refused.
if(STRICT_GROUP)
  list(APPEND rows "group-copied@options@${STRICT_GROUP},${opposite}@refused@")
endif()

message(STATUS "the tree whose library is consumed: ${ROOT}")
message(STATUS "every consumer project: CMAKE_CXX_FLAGS '${consumer_cxx_flags}', "
  "CMAKE_CXX_FLAGS_RELEASE '${level_flags}'")
if(NOT STRICT)
  message(FATAL_ERROR "no options of the project were given (-DSTRICT=...)")
endif()

# Which rows are run.
set(run_rows "")
foreach(row IN LISTS rows)
  string(REGEX MATCH "^([^@]*)@([^@]*)@([^@]*)@([^@]*)@([^@]*)$" matched "${row}")
  if(NOT matched)
    message(FATAL_ERROR "a row of the table is not of five fields: ${row}")
  endif()
  set(name "${CMAKE_MATCH_1}")
  set(needs "${CMAKE_MATCH_5}")
  if(needs STREQUAL "contraction" AND NOT contraction_shows)
    message(STATUS "${name}: not run: this target has no fused multiply-add with the flags of "
      "the build ('${CXX_FLAGS}'), so a request to contract changes no object and the row "
      "could show nothing")
  elseif(needs STREQUAL "lto" AND DEFINED LTO_SUPPORTED AND NOT LTO_SUPPORTED)
    message(STATUS "${name}: not run: this toolchain has no link-time optimization")
  else()
    list(APPEND run_rows "${row}")
  endif()
endforeach()

# --- Build them, JOBS at a time -----------------------------------------------
# One process per row; a batch is started as one execute_process() with
# several commands, which run at the same time. (They are connected as a
# pipeline, and a row prints nothing to its standard output.)
set(forwarded "")
foreach(variable ROOT WORK_DIR GENERATOR MAKE_PROGRAM GENERATOR_TOOLSET GENERATOR_PLATFORM
    C_COMPILER CXX_COMPILER C_FLAGS CXX_FLAGS TOOLCHAIN_FILE SYSTEM_NAME SYSTEM_PROCESSOR
    OSX_ARCHITECTURES KIND COMPILER_ID TARGET_ARCH HAS_FMA)
  if(DEFINED ${variable})
    list(APPEND forwarded "-D${variable}=${${variable}}")
  endif()
endforeach()
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
string(TIMESTAMP started "%s" UTC)
set(batch "")
set(batch_size 0)
list(LENGTH run_rows row_count)
set(row_index 0)
foreach(row IN LISTS run_rows)
  math(EXPR row_index "${row_index} + 1")
  string(REGEX MATCH "^([^@]*)@([^@]*)@([^@]*)@([^@]*)@([^@]*)$" matched "${row}")
  list(APPEND batch COMMAND "${CMAKE_COMMAND}" ${forwarded} "-DROW_NAME=${CMAKE_MATCH_1}"
    "-DROW_ROUTE=${CMAKE_MATCH_2}" "-DROW_ARGUMENT=${CMAKE_MATCH_3}"
    -P "${CMAKE_CURRENT_LIST_FILE}")
  math(EXPR batch_size "${batch_size} + 1")
  if(batch_size EQUAL JOBS OR row_index EQUAL row_count)
    execute_process(${batch} OUTPUT_VARIABLE output ERROR_VARIABLE errors
      RESULTS_VARIABLE results)
    foreach(result IN LISTS results)
      if(NOT result EQUAL 0)
        message(FATAL_ERROR "a row of the test could not be run (${results}):\n${output}${errors}")
      endif()
    endforeach()
    set(batch "")
    set(batch_size 0)
  endif()
endforeach()
string(TIMESTAMP ended "%s" UTC)
math(EXPR seconds "${ended} - ${started}")

# --- Read them -------------------------------------------------------------------
# The command line of the library's sources in a row, for the reader (a
# generator that writes none is not asked for it).
function(row_commands name)
  set(file "${WORK_DIR}/${name}/compile_commands.json")
  if(NOT EXISTS "${file}")
    return()
  endif()
  file(READ "${file}" commands)
  string(JSON count LENGTH "${commands}")
  math(EXPR last "${count} - 1")
  foreach(index RANGE ${last})
    string(JSON source GET "${commands}" ${index} file)
    if(source MATCHES "/src/predicates\\.cpp$" OR source MATCHES "/consumer_flags/own\\.cpp$")
      string(JSON command GET "${commands}" ${index} command)
      message(STATUS "${name}:   ${command}")
    endif()
  endforeach()
endfunction()

function(row_log name which)
  set(text "")
  if(EXISTS "${WORK_DIR}/${name}/${which}.log")
    file(READ "${WORK_DIR}/${name}/${which}.log" text)
  endif()
  set(row_log_text "${text}" PARENT_SCOPE)
endfunction()

include("${WORK_DIR}/reference/result.cmake")
if(NOT row_status STREQUAL "built")
  row_log(reference configure)
  set(text "${row_log_text}")
  row_log(reference build)
  message(FATAL_ERROR "the consumer project without a flag was not built (${row_status}):\n"
    "${text}${row_log_text}")
endif()
set(reference_library "${row_library}")
set(reference_own "${row_own}")
message(STATUS "reference: built in ${row_seconds} s")
row_commands(reference)
foreach(entry IN LISTS reference_library reference_own)
  message(STATUS "reference:   ${entry}")
endforeach()

set(failures 0)
set(rows_same 0)
set(rows_refused 0)
set(rows_refused_at_build 0)
foreach(row IN LISTS run_rows)
  string(REGEX MATCH "^([^@]*)@([^@]*)@([^@]*)@([^@]*)@([^@]*)$" matched "${row}")
  set(name "${CMAKE_MATCH_1}")
  set(route "${CMAKE_MATCH_2}")
  set(argument "${CMAKE_MATCH_3}")
  set(required "${CMAKE_MATCH_4}")
  if(name STREQUAL "reference")
    continue()
  endif()
  if(route STREQUAL "options")
    string(REPLACE "|" " " shown "${argument}")
    string(REPLACE "," ") add_compile_options(" shown "${shown}")
    set(shown "add_compile_options(${shown}) in front of add_subdirectory()")
  elseif(route STREQUAL "flags")
    set(shown "'${argument}' in CMAKE_CXX_FLAGS")
  elseif(route STREQUAL "config")
    set(shown "'${argument}' in CMAKE_CXX_FLAGS_RELEASE")
  elseif(route STREQUAL "env")
    set(shown "'${argument}' in the environment variable CXXFLAGS")
  elseif(route MATCHES "^include-(flags|options)$")
    string(REPLACE "|" "; #pragma " shown "#pragma ${argument}")
    if(route STREQUAL "include-flags")
      set(shown "a file with '${shown}', included in front of every source by CMAKE_CXX_FLAGS")
    else()
      set(shown "a file with '${shown}', included in front of every source by add_compile_options()")
    endif()
  elseif(route STREQUAL "unity")
    set(shown "CMAKE_UNITY_BUILD=ON")
  else()
    set(shown "'${argument}' in CMAKE_CXX_FLAGS_INIT of a toolchain file")
  endif()
  include("${WORK_DIR}/${name}/result.cmake")
  set(wrong "")
  set(refusal_text "")
  if(required MATCHES "^(build-refused|same-or-build-refused):(.*)$")
    set(required "${CMAKE_MATCH_1}")
    set(refusal_text "${CMAKE_MATCH_2}")
  endif()
  set(refused_at_build OFF)
  if(refusal_text AND row_status STREQUAL "build-failed")
    row_log(${name} build)
    string(FIND "${row_log_text}" "${refusal_text}" refusal_position)
    if(NOT refusal_position EQUAL -1)
      set(refused_at_build ON)
    endif()
  endif()

  if(refused_at_build)
    message(STATUS "${name}: ok: refused when the library is built, with what was found named "
      "(\"${refusal_text}\"): ${shown}")
    math(EXPR rows_refused_at_build "${rows_refused_at_build} + 1")
  elseif(required STREQUAL "build-refused" AND row_status STREQUAL "built")
    set(wrong "NOT REFUSED. The library was built under this pragma")
    row_commands(${name})
  elseif(required STREQUAL "refused")
    row_log(${name} configure)
    string(FIND "${row_log_text}" "character for character" message_position)
    # The entry, as the message shows it on a line of its own.
    string(REGEX REPLACE ",.*$" "" entry "${argument}")
    string(FIND "${row_log_text}" "  ${entry}\n" entry_position)
    if(row_status STREQUAL "configure-failed" AND NOT message_position EQUAL -1
        AND NOT entry_position EQUAL -1)
      message(STATUS "${name}: ok: refused at configure time, with the entry named: ${shown}")
      math(EXPR rows_refused "${rows_refused} + 1")
    elseif(row_status STREQUAL "configure-failed")
      set(wrong "the configuration failed, but not at the project's message that names the "
        "entry:\n${row_log_text}")
    else()
      set(wrong "NOT REFUSED. The consumer gave the project's own group of options, and CMake "
        "drops the project's as a repetition: what the consumer gave behind it has the last "
        "word on the library's command line")
      row_commands(${name})
    endif()
  elseif(row_status STREQUAL "configure-failed")
    row_log(${name} configure)
    set(wrong "the consumer project was not configured:\n${row_log_text}")
  elseif(row_status STREQUAL "build-failed")
    row_log(${name} build)
    row_commands(${name})
    string(REGEX MATCH "the predicates (are not exact|lose their contract)[^\r\n]*" guard
      "${row_log_text}")
    if(guard)
      set(wrong "the library did not build: its source stopped at a guard (\"${guard}\"), so "
        "the consumer's flag had the last word on its command line and the project's options "
        "did not take it back")
    else()
      set(wrong "the consumer project was not built:\n${row_log_text}")
    endif()
  elseif(NOT row_status STREQUAL "built")
    set(wrong "the consumer project was built, and its objects were not found (${row_status})")
  else()
    message(STATUS "${name}: built in ${row_seconds} s: ${shown}")
    row_commands(${name})
    if(row_own STREQUAL reference_own)
      set(wrong "THE CONTROL FAILED. The consumer's own object is the one of the consumer "
        "project without the flag: the flag did not reach the compiler by this route, or it "
        "changes nothing for this target, and the row says nothing about the library")
    else()
      message(STATUS "${name}:   ok: the consumer's own object changed with the flag (the control)")
    endif()
    if(row_library STREQUAL reference_library)
      message(STATUS "${name}:   ok: every object of the library is the one without the flag")
    else()
      foreach(entry IN LISTS row_library)
        if(NOT entry IN_LIST reference_library)
          message(STATUS "${name}:   WRONG: not the object without the flag: ${entry}")
        endif()
      endforeach()
      if(wrong)
        string(APPEND wrong ". And: ")
      endif()
      string(APPEND wrong "AN OBJECT OF THE LIBRARY IS NOT THE ONE OF THE CONSUMER PROJECT "
        "WITHOUT THE FLAG. The consumer's flag reached the library: its code is no longer "
        "what the project's options make it, and the predicates may not be exact (issue #125)")
    endif()
    if(NOT wrong)
      math(EXPR rows_same "${rows_same} + 1")
    endif()
  endif()

  if(wrong)
    string(REPLACE ";" "" wrong "${wrong}")
    message(STATUS "${name}: WRONG: ${shown}")
    message(SEND_ERROR "${name} (${shown}): ${wrong}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

message(STATUS "${row_count} consumer projects in ${seconds} s, ${JOBS} at a time")
if(failures EQUAL 0)
  message(STATUS "a consumer's flags do not reach the library: in ${rows_same} consumer "
    "projects its objects are those of the project without the flag, byte for byte, while "
    "the consumer's own object changed; ${rows_refused} that copy the text of a group of the "
    "project's are refused at configure time; ${rows_refused_at_build} with a pragma in a file "
    "included in front of the sources are refused when the library is built")
else()
  message(STATUS "${failures} rows are not as they must be")
endif()
