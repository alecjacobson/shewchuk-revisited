# shewchuk_strict_fp: floating-point flags that every exactness-critical
# target links. docs/building.md lists what is tested with them.
#
# Target compile options are placed after CMAKE_<LANG>_FLAGS and
# CMAKE_<LANG>_FLAGS_<CONFIG> on the command line, so these win over flags
# from the user or the build type.
#
# -ffp-contract=off  No fused multiply-add may replace a rounded product.
#                    GCC's GNU-mode default (fast) makes predicates.c return
#                    wrong signs; clang's default (on) changes returned values.
# -fno-fast-math     Undo -ffast-math / -Ofast. Listed first because clang
#                    resets the contraction mode when it sees this flag.
# /fp:precise        MSVC: value-safe model, no contraction.
# /fp:strict         MSVC: /fp:precise plus floating-point environment access.
#                    Used instead of /fp:precise if the user's flags ask for
#                    it, so that this target never weakens the user's model.
#
# The flags are known for three kinds of compiler, by CMake's compiler id:
#   GNU, Clang, AppleClang with a GCC-style command line;
#   MSVC;
#   Clang with an MSVC-style command line (clang-cl), which takes the two
#     GCC-style flags behind /clang:. Its /fp:precise is not used: it means
#     -ffp-contract=on.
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

add_library(shewchuk_strict_fp INTERFACE)
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "msvc")
  if("${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}" MATCHES "[-/]fp:strict")
    target_compile_options(shewchuk_strict_fp INTERFACE /fp:strict)
  else()
    target_compile_options(shewchuk_strict_fp INTERFACE /fp:precise)
  endif()
elseif(SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu")
  target_compile_options(shewchuk_strict_fp INTERFACE -fno-fast-math -ffp-contract=off)
elseif(SHEWCHUK_FP_COMPILER_KIND STREQUAL "clang-cl")
  target_compile_options(shewchuk_strict_fp INTERFACE
    /clang:-fno-fast-math /clang:-ffp-contract=off)
elseif(SHEWCHUK_ALLOW_UNTESTED_COMPILER
    AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
    AND NOT CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
    AND NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  # Derived from GCC or clang, by the id: without -ffp-contract=off such a
  # compiler is likely to contract, as its parent does by default, and no
  # #error can see that.
  target_compile_options(shewchuk_strict_fp INTERFACE -fno-fast-math -ffp-contract=off)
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
