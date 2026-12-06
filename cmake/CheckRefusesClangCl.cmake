# cmake -DCXX=<clang-cl> -DFLAGS=<the build's C++ flags> -DROOT=<project source dir>
#       -P CheckRefusesClangCl.cmake
#
# clang-cl, and what the guard at the top of src/predicates.cpp does for it.
#
# The project gives clang-cl the two GCC-style options behind /clang: and,
# in front of them, -Xclang -ffp-contract=off for the compiler proper
# (cmake/StrictFloatingPoint.cmake), and the guard has lines that only a
# clang for a Windows target with the MSVC environment reaches: there clang
# names MSVC's floating-point model, _M_FP_FAST under every option that lets
# it assume or reorder (one of the two halves of -ffinite-math-only alone,
# reassociation, -fno-signed-zeros, -freciprocal-math) and _M_FP_CONTRACT
# under every contraction mode but off. So for this compiler, and for no
# other of the CI, a request to contract is SEEN, and a build without the
# project's options is refused even with no option at all: clang-cl's default
# floating-point model, /fp:precise, contracts within an expression.
# docs/building.md records these rows as tried once by hand, on the lines of
# the guard alone; this script requires them of the source, in the clang-cl
# leg of the CI.
#
# Three kinds of row, each "<options>=><what the compiler must say>":
#   refused without the project's options: the build's flags and the row's;
#   refused behind the project's options: the build's flags, the project's
#     options, then the row's;
#   controls, which must compile: the project's options alone, with what
#     a consumer's flags may have in front of them, and with what they take
#     back also where it stands behind them.
#
# Contraction is in all three. Asked of the driver (/clang:-ffp-contract=fast)
# it is taken back by the project's option for the compiler proper, which
# the compiler proper reads behind every option of the driver: in front of
# the project's options and behind them, the source compiles (until issue
# 125 the second was refused: the project had no such option). Asked of the
# compiler proper (-Xclang -ffp-contract=fast) it is taken back in front of
# the project's options, where a consumer's flags stand, and behind them it
# is refused: the last word is then "fast", and clang says so with
# _M_FP_CONTRACT.
# The compiler only reads the source (/Zs). A row passes if it stops at the
# #error whose text is given; a row that compiles, or that stops somewhere
# else, fails the test.
#
# Prints a line starting with "SKIPPED:" and exits successfully if the
# compiler is not a clang with MSVC's command line.

set(fast_math_error "the predicates are not exact under fast-math style floating-point flags")
set(contract_error "the predicates are not exact when the compiler may contract")
set(finite_error "the predicates lose their contract for a NaN or infinite coordinate")
# The project's options (the unit test of tools/lto_caller_scan.py compares
# this line with the one of cmake/StrictFloatingPoint.cmake).
set(strict -Xclang -ffp-contract=off /clang:-fno-fast-math /clang:-ffp-contract=off)
string(REPLACE ";" " " strict_shown "${strict}")

execute_process(COMMAND "${CXX}" --version OUTPUT_VARIABLE version ERROR_VARIABLE version_errors
  RESULT_VARIABLE result)
if(NOT result EQUAL 0 OR NOT version MATCHES "clang")
  message(STATUS "SKIPPED: ${CXX} is not clang-cl")
  return()
endif()
string(REGEX REPLACE "\n.*$" "" version_line "${version}")
message(STATUS "${version_line}")

separate_arguments(flags NATIVE_COMMAND "${FLAGS}")
set(SOURCE "${ROOT}/src/predicates.cpp")
set(failures 0)

# try_row(<kind> <options> <expected>): kind is "refused" or "compiles";
# options is a list.
function(try_row kind options expected)
  execute_process(
    COMMAND "${CXX}" ${flags} ${options} /nologo /std:c++20 /Zs
      "/I${ROOT}/include" "/I${ROOT}/src" -- "${SOURCE}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  string(REPLACE ";" " " shown "${options}")
  if(shown STREQUAL "")
    set(shown "(no option)")
  endif()
  set(failed OFF)
  if(kind STREQUAL "compiles")
    if(result EQUAL 0)
      message(STATUS "compiles, as it must (control): ${shown}")
    else()
      message(STATUS "DOES NOT COMPILE (control):      ${shown}")
      message(SEND_ERROR "${SOURCE} does not compile with '${shown}':\n${output}${errors}")
      set(failed ON)
    endif()
  else()
    string(FIND "${output}${errors}" "${expected}" position)
    if(result EQUAL 0)
      message(STATUS "NOT REFUSED:                     ${shown}")
      message(SEND_ERROR "${SOURCE} compiled with '${shown}': no guard stopped the compiler")
      set(failed ON)
    elseif(position EQUAL -1)
      message(STATUS "STOPPED ELSEWHERE:               ${shown}")
      message(SEND_ERROR "with '${shown}' the compiler did not stop at the #error that says "
        "\"${expected}\":\n${output}${errors}")
      set(failed ON)
    else()
      message(STATUS "refused, as it must be:          ${shown}")
    endif()
  endif()
  if(failed)
    math(EXPR failures "${failures} + 1")
    set(failures "${failures}" PARENT_SCOPE)
  endif()
endfunction()

message(STATUS "WITHOUT the project's options (the source in another build):")
# No option at all: clang-cl's own default contracts.
try_row(refused "" "${contract_error}")
try_row(refused "/fp:precise" "${contract_error}")
try_row(refused "/fp:fast" "${fast_math_error}")
try_row(refused "/clang:-ffast-math" "${fast_math_error}")

message(STATUS "BEHIND the project's options (${strict_shown}), which do not undo them:")
try_row(refused "${strict};-Xclang;-ffp-contract=fast" "${contract_error}")
try_row(refused "${strict};-Xclang;-ffp-contract=on" "${contract_error}")
try_row(refused "${strict};-Xclang;-ffp-contract=fast-honor-pragmas" "${contract_error}")
try_row(refused "${strict};/clang:-ffinite-math-only" "${finite_error}")
try_row(refused "${strict};/clang:-fno-honor-nans" "${fast_math_error}")
try_row(refused "${strict};/clang:-fno-honor-infinities" "${fast_math_error}")
try_row(refused "${strict};/clang:-funsafe-math-optimizations" "${fast_math_error}")
try_row(refused
  "${strict};/clang:-fassociative-math;/clang:-fno-signed-zeros;/clang:-fno-trapping-math"
  "${fast_math_error}")
try_row(refused "${strict};/clang:-fno-signed-zeros" "${fast_math_error}")
try_row(refused "${strict};/clang:-freciprocal-math" "${fast_math_error}")

message(STATUS "CONTROLS: the project's options, alone and behind a consumer's flags:")
try_row(compiles "${strict}" "")
try_row(compiles "/fp:fast;${strict}" "")
try_row(compiles "/fp:precise;${strict}" "")
try_row(compiles "/fp:strict;${strict}" "")
try_row(compiles "/fp:except;${strict}" "")
try_row(compiles "/clang:-ffast-math;${strict}" "")
try_row(compiles "/clang:-ffp-contract=fast;${strict}" "")
try_row(compiles "-Xclang;-ffp-contract=fast;${strict}" "")
try_row(compiles "-Xclang;-ffp-contract=on;${strict}" "")
try_row(compiles "-Xclang;-ffp-contract=fast-honor-pragmas;${strict}" "")
message(STATUS "CONTROLS: contraction asked of the driver BEHIND the project's options, which "
  "their option for the compiler proper takes back:")
try_row(compiles "${strict};/clang:-ffp-contract=fast" "")
try_row(compiles "${strict};/clang:-ffp-contract=on" "")

if(failures EQUAL 0)
  message(STATUS "clang-cl: the guard refuses what it must for a Windows target, and the "
    "project's options compile")
else()
  message(FATAL_ERROR "${failures} row(s) are not as they must be")
endif()
