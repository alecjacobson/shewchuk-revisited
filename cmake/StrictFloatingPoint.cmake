# shewchuk_strict_fp: floating-point flags that every exactness-critical
# target links. docs/building.md lists what is tested with them.
#
# Target compile options are placed after CMAKE_<LANG>_FLAGS and
# CMAKE_<LANG>_FLAGS_<CONFIG> on the command line, and after the options that
# a parent directory gave with add_compile_options(), so these win over
# flags from the user, the build type or a consuming project. Two things
# that such flags did to them all the same, and what stands against each
# (issue #125; docs/building.md, "A consumer's flags in front of the
# project's options"):
#
#   - CMake removes repeated options from a target's command line and keeps
#     the first. An option of the project that a consumer had given earlier
#     (add_compile_options(-ffp-contract=off)) was dropped where it was meant
#     to stand, and the consumer's later -ffp-contract=fast had the last
#     word. So a target is given the options as ONE group ("SHELL:..."),
#     which CMake compares as a whole and hands on as it is.
#   - An option for clang's compiler proper (-Xclang <option>) is put behind
#     every option of the driver, wherever it stands, so the driver's
#     -ffp-contract=off does not take back a consumer's
#     -Xclang -ffp-contract=fast. The same option with "off" does, where it
#     stands behind the consumer's: the compiler proper reads the -Xclang
#     options in the order of the command line.
#
# -ffp-contract=off  No fused multiply-add may replace a rounded product.
#                    GCC's GNU-mode default (fast) makes predicates.c return
#                    wrong signs; clang's default (on) changes returned values.
# -fno-fast-math     Undo -ffast-math / -Ofast. Listed in front of it because
#                    clang resets the contraction mode when it sees this flag.
# -Xclang -ffp-contract=off
#                    A clang only: no contraction, said to the compiler
#                    proper. In front of the other two, which stay the last
#                    words of the command line.
# /fp:precise        MSVC: value-safe model, no contraction.
# /fp:strict         MSVC: /fp:precise plus floating-point environment access.
#                    Used instead of /fp:precise if the user's flags ask for
#                    it, so that this target never weakens the user's model.
#
# The flags are known for three kinds of compiler, by CMake's compiler id:
#   GNU, Clang, AppleClang with a GCC-style command line;
#   MSVC;
#   Clang with an MSVC-style command line (clang-cl), which takes the two
#     GCC-style flags behind /clang: and the one for the compiler proper as
#     it is. Its /fp:precise is not used: it means -ffp-contract=on.
# Any other compiler (IntelLLVM, whose default floating-point model is fast;
# Intel, NVHPC, ARMClang, ...) is refused at configure time: its flags have not
# been worked out, and a build without them can return wrong signs silently.
# The C and the C++ compiler must be of the same kind.
#
# SHEWCHUK_ALLOW_UNTESTED_COMPILER=ON builds anyway, with a warning. A
# compiler whose id says that it is derived from GCC or clang (ARMClang,
# IBMClang, ...) and that has a GCC-style command line is then given the two
# GCC-style flags, untested; any other gets no flag from the project. Either
# way the flags are the user's to complete and the test suite's to judge.
option(SHEWCHUK_ALLOW_UNTESTED_COMPILER
  "Build with a compiler whose floating-point flags the project has not tested"
  OFF)

# shewchuk_fp_compiler_kind(<out> <id> <frontend variant> <version>): gnu,
# msvc, clang-cl or unknown.
function(shewchuk_fp_compiler_kind out id frontend_variant version)
  if(id STREQUAL "MSVC")
    # Before Visual Studio 2022 (compiler version 19.30), /fp:precise allowed
    # contraction and there was no /fp:contract to tell the two apart.
    if(version VERSION_LESS 19.30)
      set(${out} unknown PARENT_SCOPE)
    else()
      set(${out} msvc PARENT_SCOPE)
    endif()
  elseif(id MATCHES "^(GNU|Clang|AppleClang)$" AND NOT frontend_variant STREQUAL "MSVC")
    set(${out} gnu PARENT_SCOPE)
  elseif(id STREQUAL "Clang")
    set(${out} clang-cl PARENT_SCOPE)
  else()
    set(${out} unknown PARENT_SCOPE)
  endif()
endfunction()

shewchuk_fp_compiler_kind(shewchuk_fp_kind_c "${CMAKE_C_COMPILER_ID}"
  "${CMAKE_C_COMPILER_FRONTEND_VARIANT}" "${CMAKE_C_COMPILER_VERSION}")
shewchuk_fp_compiler_kind(shewchuk_fp_kind_cxx "${CMAKE_CXX_COMPILER_ID}"
  "${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}" "${CMAKE_CXX_COMPILER_VERSION}")
if(shewchuk_fp_kind_c STREQUAL shewchuk_fp_kind_cxx)
  set(SHEWCHUK_FP_COMPILER_KIND "${shewchuk_fp_kind_cxx}")
else()
  set(SHEWCHUK_FP_COMPILER_KIND unknown)
endif()

# shewchuk_strict_fp_option_list(<out> <kind> <compiler id>): the options
# for the compiler of one language, as a list. <kind> is one of the three
# above, or "derived" for an untested compiler that is given the two
# GCC-style flags because of its name, or anything else for no option.
function(shewchuk_strict_fp_option_list out kind id)
  set(options "")
  if(kind STREQUAL "msvc")
    if("${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}" MATCHES "[-/]fp:strict")
      set(options /fp:strict)
    else()
      set(options /fp:precise)
    endif()
  elseif(kind STREQUAL "gnu")
    set(options -fno-fast-math -ffp-contract=off)
    if(id MATCHES "^(Clang|AppleClang)$")
      list(PREPEND options -Xclang -ffp-contract=off)
    endif()
  elseif(kind STREQUAL "clang-cl")
    set(options -Xclang -ffp-contract=off /clang:-fno-fast-math /clang:-ffp-contract=off)
  elseif(kind STREQUAL "derived")
    set(options -fno-fast-math -ffp-contract=off)
  endif()
  set(${out} "${options}" PARENT_SCOPE)
endfunction()

set(shewchuk_strict_fp_kind "${SHEWCHUK_FP_COMPILER_KIND}")
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "unknown")
  if(SHEWCHUK_ALLOW_UNTESTED_COMPILER
      AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
      AND NOT CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
      AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    # Derived from GCC or clang, by the id: without -ffp-contract=off such a
    # compiler is likely to contract, as its parent does by default, and no
    # #error can see that.
    set(shewchuk_strict_fp_kind derived)
    message(WARNING
      "SHEWCHUK_ALLOW_UNTESTED_COMPILER is ON: the C compiler is "
      "'${CMAKE_C_COMPILER_ID}' and the C++ compiler is '${CMAKE_CXX_COMPILER_ID}'. The "
      "project has tested neither, and passes the flags it gives GCC and clang "
      "(-fno-fast-math -ffp-contract=off) because of their names. Whether these flags are "
      "accepted and are enough is not known: the predicates are exact only if the build "
      "forbids contraction into fused multiply-add, reassociation and extended precision. "
      "Run the test suite: the value hashes (differential.library) and library.no_fma show "
      "whether this build is usable.")
  elseif(SHEWCHUK_ALLOW_UNTESTED_COMPILER)
    message(WARNING
      "SHEWCHUK_ALLOW_UNTESTED_COMPILER is ON: the C compiler is "
      "'${CMAKE_C_COMPILER_ID}' and the C++ compiler is '${CMAKE_CXX_COMPILER_ID}', and the "
      "project enforces no floating-point flags for them. The predicates are exact only if "
      "your own flags forbid contraction into fused multiply-add, reassociation and extended "
      "precision. Run the test suite: the value hashes (differential.library) and "
      "library.no_fma show whether this build is usable.")
  else()
    message(FATAL_ERROR
      "The C compiler is '${CMAKE_C_COMPILER_ID}' and the C++ compiler is "
      "'${CMAKE_CXX_COMPILER_ID}'. The project knows the floating-point flags that exactness "
      "depends on (no contraction into fused multiply-add, no fast-math) only for GCC, Clang, "
      "AppleClang and MSVC, with the same kind of compiler for both languages, and enforces "
      "none for others: such a build can return wrong signs silently. To build anyway, pass "
      "the equivalent flags yourself, set -DSHEWCHUK_ALLOW_UNTESTED_COMPILER=ON and run the "
      "test suite. See docs/building.md.")
  endif()
endif()

# The options as plain lists, for whoever has to read them (the tests that
# compile the source themselves, the benchmark harness, which records them):
# SHEWCHUK_STRICT_FP_OPTIONS for the C++ compiler, which compiles the
# library, and SHEWCHUK_STRICT_FP_OPTIONS_C for the C compiler, which
# compiles the 1996 file. The two differ where one compiler is a clang and
# the other is GCC. Read these, and not the property of the target: that is
# the group below.
shewchuk_strict_fp_option_list(SHEWCHUK_STRICT_FP_OPTIONS
  "${shewchuk_strict_fp_kind}" "${CMAKE_CXX_COMPILER_ID}")
shewchuk_strict_fp_option_list(SHEWCHUK_STRICT_FP_OPTIONS_C
  "${shewchuk_strict_fp_kind}" "${CMAKE_C_COMPILER_ID}")

# shewchuk_option_group(<out> <option>...): the options as one entry of a
# target's compile options, "SHELL: <option>  <option> ...", or nothing for
# no option.
#
# CMake drops an entry that the options of a target have already and keeps
# the first. Given one by one, an option of the project that a consumer's
# add_compile_options() gave earlier is dropped, and whatever the consumer
# gave behind it has the last word. A group is one entry, and CMake hands
# on what is in it as it is, repetitions included.
#
# A group is dropped too if the target has the same entry already, and the
# comparison is on the text. So the text is spaced as nobody types it: a
# space behind the colon and two between the options, which CMake reads as
# it reads one. An entry of a consumer that says the same in the usual
# spacing ("SHELL:-fno-fast-math -ffp-contract=off") is another text, and
# the project's group stays behind it.
#
# What can still be dropped is this very text, copied from the target. It
# is refused here, at configure time, where it can be seen: among the
# options that the directory in which the function is called inherits from
# a consuming project. (Not seen: a generator expression that evaluates to
# it, which CMake evaluates when it generates.)
function(shewchuk_option_group out)
  set(group "")
  if(ARGN)
    string(REPLACE ";" "  " text "${ARGN}")
    set(group "SHELL: ${text}")
    get_directory_property(inherited COMPILE_OPTIONS)
    if(inherited AND group IN_LIST inherited)
      message(FATAL_ERROR
        "The compile options of this directory, which a consuming project gave with "
        "add_compile_options() in front of add_subdirectory(), contain the entry\n"
        "  ${group}\n"
        "which is, character for character, a group of options that the project gives its "
        "own targets. CMake keeps the first of two equal entries and drops the second: the "
        "project's options would not stand behind the other options of the consumer, and an "
        "option behind them (-ffp-contract=fast, -ffast-math, -flto) would not be taken "
        "back, so the predicates would not be exact. Take that entry out of the consumer's "
        "options. The project gives it to its own targets, and a target of the consumer "
        "that wants the floating-point options can link shewchuk_strict_fp. See "
        "docs/building.md.")
    endif()
  endif()
  set(${out} "${group}" PARENT_SCOPE)
endfunction()

# shewchuk_target_option_group(<target> <scope> <option>...): gives the
# target the options as one such group.
function(shewchuk_target_option_group target scope)
  shewchuk_option_group(group ${ARGN})
  if(group)
    target_compile_options(${target} ${scope} "${group}")
  endif()
endfunction()

add_library(shewchuk_strict_fp INTERFACE)
if(SHEWCHUK_STRICT_FP_OPTIONS STREQUAL SHEWCHUK_STRICT_FP_OPTIONS_C)
  shewchuk_target_option_group(shewchuk_strict_fp INTERFACE ${SHEWCHUK_STRICT_FP_OPTIONS})
else()
  # A clang for one language and GCC for the other: each its own group.
  shewchuk_option_group(shewchuk_strict_fp_group ${SHEWCHUK_STRICT_FP_OPTIONS})
  shewchuk_option_group(shewchuk_strict_fp_group_c ${SHEWCHUK_STRICT_FP_OPTIONS_C})
  target_compile_options(shewchuk_strict_fp INTERFACE
    "$<$<COMPILE_LANGUAGE:C>:${shewchuk_strict_fp_group_c}>"
    "$<$<COMPILE_LANGUAGE:CXX>:${shewchuk_strict_fp_group}>")
endif()
