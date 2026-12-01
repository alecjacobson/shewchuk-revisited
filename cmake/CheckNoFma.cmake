# cmake -DOBJECT=<object file> -DARCH=<processor> [-DOBJDUMP=<objdump>]
#       [-DOTOOL=<otool>] [-DDUMPBIN=<dumpbin>] [-DNM=<nm>]
#       [-DEXPECT_FMA=ON | -DEXPECT_FMA_CALL=ON] -P CheckNoFma.cmake
#
# Disassembles one object file and fails if it contains a fused multiply-add
# instruction or a call to the C library's fma(). A fused multiply-add in the
# predicates' translation unit means the compiler contracted a*b+c, which
# breaks the error-free transformations the predicates are built from.
#
# A call to fma() is an undefined symbol of that name: looked for with nm, or
# with dumpbin /symbols for MSVC. Without either tool that half of the check
# is not made, and the output says so.
#
# With -DEXPECT_FMA=ON the verdict is inverted (negative control: an object
# that was deliberately built with contraction must be caught).
# With -DEXPECT_FMA_CALL=ON the object is one that does nothing but call
# fma(), and the script fails unless it finds that call (negative control for
# the symbol half of the check; no disassembly is needed for it).
#
# Prints a line starting with "SKIPPED:" and exits successfully when the check
# cannot be made (unknown architecture, no disassembler); the test that runs
# this script declares that line as its skip marker, so it is reported as
# skipped, never as passed.

# A call to the C library's fma() / fmaf() / fmal(). Sets libm_calls to their
# number, or to "" if no tool is there to look.
function(count_fma_calls)
  set(libm_calls "" PARENT_SCOPE)
  if(NM)
    execute_process(COMMAND "${NM}" -u "${OBJECT}"
      OUTPUT_VARIABLE undefined RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
      message(FATAL_ERROR "${NM} failed on ${OBJECT}")
    endif()
    string(REGEX MATCHALL "[ \t_]fma[fl]?[ \t\r]*\n" calls " ${undefined}")
  elseif(DUMPBIN)
    # One line per symbol; an undefined external one reads
    #   00A 00000000 UNDEF  notype ()    External     | fma
    # (__imp_fma when the C runtime is a DLL; _fma on 32-bit x86).
    execute_process(COMMAND "${DUMPBIN}" /nologo /symbols "${OBJECT}"
      OUTPUT_VARIABLE symbols RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
      message(FATAL_ERROR "${DUMPBIN} /symbols failed on ${OBJECT}")
    endif()
    string(REPLACE ";" ":" symbols "${symbols}")
    string(REGEX MATCHALL
      "UNDEF [^\n|]*External[ \t]*[|][ \t]*(__imp_)?_?fma[fl]?[ \t\r]*\n" calls "${symbols}\n")
  else()
    return()
  endif()
  list(LENGTH calls count)
  set(libm_calls "${count}" PARENT_SCOPE)
endfunction()

if(EXPECT_FMA_CALL)
  count_fma_calls()
  if(libm_calls STREQUAL "")
    message(STATUS "SKIPPED: neither nm nor dumpbin was found to list undefined symbols")
    return()
  endif()
  message(STATUS "${OBJECT}")
  message(STATUS "${libm_calls} references to fma()")
  if(libm_calls EQUAL 0)
    message(FATAL_ERROR
      "negative control was NOT detected: an object that calls fma() shows no reference to it")
  endif()
  message(STATUS "negative control detected, as expected")
  return()
endif()

if(ARCH MATCHES "^(aarch64|arm64|ARM64)$")
  # Scalar and vector fused multiply-add / multiply-subtract.
  set(fma_regex "[ \t](fmadd|fmsub|fnmadd|fnmsub|fmla|fmls)[ \t]")
  set(multiply_regex "[ \t]fmul[ \t]")
elseif(ARCH MATCHES "^(x86_64|AMD64|amd64|x64)$")
  # FMA3 (vfmadd132sd, vfnmsub231pd, ...) and FMA4 (vfmaddsd, ...).
  set(fma_regex "[ \t]vfn?m(add|sub)(add|sub)?[0-9]*[sp][sd][ \t]")
  set(multiply_regex "[ \t]v?mul[sp]d[ \t]")
else()
  message(STATUS "SKIPPED: no fused multiply-add patterns are defined for the architecture '${ARCH}'")
  return()
endif()

if(OBJDUMP)
  set(command "${OBJDUMP}" -d "${OBJECT}")
elseif(OTOOL)
  set(command "${OTOOL}" -tV "${OBJECT}")
elseif(DUMPBIN)
  set(command "${DUMPBIN}" /nologo /disasm "${OBJECT}")
else()
  message(STATUS "SKIPPED: no disassembler (objdump, llvm-objdump, otool or dumpbin) was found")
  return()
endif()

execute_process(COMMAND ${command}
  OUTPUT_VARIABLE disassembly ERROR_VARIABLE errors RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "disassembler failed on ${OBJECT}: ${errors}")
endif()
# Semicolons would split the text into list elements.
string(REPLACE ";" ":" disassembly "${disassembly}")

# The disassembly must be understood before "no match" means anything: the
# predicates contain hundreds of floating-point multiplications.
string(REGEX MATCHALL "${multiply_regex}" multiplies "${disassembly}")
list(LENGTH multiplies multiply_count)
string(REGEX MATCHALL "${fma_regex}" fused "${disassembly}")
list(LENGTH fused fused_count)
math(EXPR recognized "${multiply_count} + ${fused_count}")
if(recognized LESS 100)
  message(FATAL_ERROR
    "only ${recognized} floating-point multiplications found in ${OBJECT}: "
    "the disassembly was not understood (wrong file, bitcode object, or unknown syntax)")
endif()

count_fma_calls()

message(STATUS "${OBJECT}")
if(libm_calls STREQUAL "")
  message(STATUS "${multiply_count} floating-point multiplications, "
    "${fused_count} fused multiply-add instructions; references to fma() were NOT looked "
    "for (neither nm nor dumpbin was found)")
  set(libm_calls 0)
else()
  message(STATUS "${multiply_count} floating-point multiplications, "
    "${fused_count} fused multiply-add instructions, ${libm_calls} references to fma()")
endif()

math(EXPR total "${fused_count} + ${libm_calls}")
if(EXPECT_FMA)
  if(total EQUAL 0)
    message(FATAL_ERROR
      "negative control was NOT detected: an object built with contraction shows no fused multiply-add")
  endif()
  message(STATUS "negative control detected, as expected")
elseif(NOT total EQUAL 0)
  message(FATAL_ERROR
    "the object contains fused multiply-add: the compiler contracted floating-point "
    "expressions, and the predicates are not exact in this build")
endif()
