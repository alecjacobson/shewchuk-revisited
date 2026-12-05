# cmake -DOBJECT=<object file>[;<object file>...] -DARCH=<processor>
#       [-DOBJDUMP=<objdump>] [-DOTOOL=<otool>] [-DDUMPBIN=<dumpbin>] [-DNM=<nm>]
#       [-DEXPECT_FMA=ON | -DEXPECT_FMA_COUNT=<n> [-DEXPECT_MULTIPLY_COUNT=<m>]
#        | -DEXPECT_FMA_CALL=ON]
#       -P CheckNoFma.cmake
#
# Disassembles one object file and fails if it contains a fused multiply-add
# instruction or a call to the C library's fma(). A fused multiply-add in the
# predicates' translation unit means the compiler contracted a*b+c, which
# breaks the error-free transformations the predicates are built from.
#
# OBJECT may be a list of object files, separated by semicolons: all the
# objects of a library. Then every one of them is looked at, the counts are
# those of all of them together, and the output has one line per object with
# the number of floating-point multiplications found in it (an object of the
# library that is not the predicates' may have none).
#
# The instructions looked for, scalar and vector:
#   arm64    fmadd, fmsub, fnmadd, fnmsub; Advanced SIMD fmla, fmls (vector,
#            by element, scalar by element); SVE fmla, fmls, fnmla, fnmls,
#            fmad, fmsb, fnmad, fnmsb
#   x86-64   FMA3 and FMA4, with VEX or EVEX encoding: vfmadd132sd,
#            vfnmsub231pd, vfmaddsub213pd, vfmaddsd, ...
#   32-bit Arm  VFPv4: vfma, vfms, vfnma, vfnms. (vmla, vmls, vnmla and
#            vnmls are not fused: they round the product and then the sum,
#            which is what the source says, and are counted as
#            multiplications.) Each of them also where it is executed under
#            a condition, which a disassembler writes between the mnemonic
#            and the size: vfmane.f64, vmulge.f64. In Arm state every
#            instruction can carry one, in Thumb state those of an IT block.
#   s390x    madbr, madb, msdbr, msdb (and the short forms maebr, ...); with
#            the vector facility wfmadb, wfmsdb, vfmadb, vfmsdb and the
#            negated wfnmadb, wfnmsdb, vfnmadb, vfnmsdb
# The last two were added with the legs of the CI for those targets, read in
# GNU objdump's syntax, and have one negative control each there: the
# contracted 1996 file (EXPECT_FMA). No object with their vector forms alone
# is written (tests/fma_vector.c), so EXPECT_FMA_COUNT alone is skipped for
# them. 32-bit Arm has a second control, for the forms that the contracted
# file need not contain: an object in which every multiplication carries a
# condition (tests/fma_conditional.c; EXPECT_FMA_COUNT with
# EXPECT_MULTIPLY_COUNT).
# What is printed next to the counts is the list of the mnemonics that were
# seen, so that a log shows which forms the disassembler's syntax has.
#
# A call to fma() is an undefined symbol of that name: looked for with nm, or
# with dumpbin /symbols for MSVC. Without either tool that half of the check
# is not made, and the output says so.
#
# With -DEXPECT_FMA=ON the verdict is inverted (negative control: an object
# that was deliberately built with contraction must be caught).
# With -DEXPECT_FMA_COUNT=<n> the object is one written to contain exactly n
# fused multiply-add instructions and no other multiplication, and the script
# fails unless it counts n (negative control for forms that a contracted
# build of scalar code does not contain, or contains next to hundreds of
# scalar ones: tests/fma_vector.c).
# With -DEXPECT_MULTIPLY_COUNT=<m> next to it the object is one written to
# contain exactly n fused multiply-add instructions and exactly m
# multiplications that are not fused, and the script fails unless it counts
# both (negative control for forms of both kinds that a compiler emits only
# now and then: tests/fma_conditional.c). Where a count is not the written
# one, the disassembly is printed.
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
  set(count 0)
  foreach(object IN LISTS OBJECT)
    if(NM)
      execute_process(COMMAND "${NM}" -u "${object}"
        OUTPUT_VARIABLE undefined RESULT_VARIABLE result)
      if(NOT result EQUAL 0)
        message(FATAL_ERROR "${NM} failed on ${object}")
      endif()
      string(REGEX MATCHALL "[ \t_]fma[fl]?[ \t\r]*\n" calls " ${undefined}")
    elseif(DUMPBIN)
      # One line per symbol; an undefined external one reads
      #   00A 00000000 UNDEF  notype ()    External     | fma
      # (__imp_fma when the C runtime is a DLL; _fma on 32-bit x86).
      execute_process(COMMAND "${DUMPBIN}" /nologo /symbols "${object}"
        OUTPUT_VARIABLE symbols RESULT_VARIABLE result)
      if(NOT result EQUAL 0)
        message(FATAL_ERROR "${DUMPBIN} /symbols failed on ${object}")
      endif()
      string(REPLACE ";" ":" symbols "${symbols}")
      string(REGEX MATCHALL
        "UNDEF [^\n|]*External[ \t]*[|][ \t]*(__imp_)?_?fma[fl]?[ \t\r]*\n" calls "${symbols}\n")
    else()
      return()
    endif()
    list(LENGTH calls calls_of_object)
    math(EXPR count "${count} + ${calls_of_object}")
  endforeach()
  set(libm_calls "${count}" PARENT_SCOPE)
endfunction()

# One line per object file, for the log. Where several objects were
# disassembled, with the number of floating-point multiplications found in
# each (object_multiply_counts, a list parallel to OBJECT).
function(print_objects)
  list(LENGTH OBJECT object_count)
  if(DEFINED object_multiply_counts AND object_count GREATER 1)
    foreach(object count IN ZIP_LISTS OBJECT object_multiply_counts)
      message(STATUS "${object}: ${count} floating-point multiplications")
    endforeach()
  else()
    foreach(object IN LISTS OBJECT)
      message(STATUS "${object}")
    endforeach()
  endif()
endfunction()

if(EXPECT_FMA_CALL)
  count_fma_calls()
  if(libm_calls STREQUAL "")
    message(STATUS "SKIPPED: neither nm nor dumpbin was found to list undefined symbols")
    return()
  endif()
  print_objects()
  message(STATUS "${libm_calls} references to fma()")
  if(libm_calls EQUAL 0)
    message(FATAL_ERROR
      "negative control was NOT detected: an object that calls fma() shows no reference to it")
  endif()
  message(STATUS "negative control detected, as expected")
  return()
endif()

if(ARCH MATCHES "^(aarch64|arm64|ARM64)$")
  # A vector instruction is written in one of two ways:
  #   fmla    v2.2d, v1.2d, v0.2d    GNU objdump; llvm-objdump for ELF
  #   fmla.2d v2, v1, v0             llvm-objdump and otool for Mach-O
  # and the scalar-by-element form as "fmla d0, d1, v2.d[1]" or
  # "fmla.d d0, d1, v2[1]". So a mnemonic may end in an arrangement.
  set(arrangement "(\\.[0-9]*[a-z])?")
  set(fma_regex
    "[ \t](fmadd|fmsub|fnmadd|fnmsub|fn?mla|fn?mls|fn?mad|fn?msb)${arrangement}[ \t]")
  set(multiply_regex "[ \t]fmul${arrangement}[ \t]")
elseif(ARCH MATCHES "^(x86_64|AMD64|amd64|x64)$")
  # FMA3 (vfmadd132sd, vfnmsub231pd, ...) and FMA4 (vfmaddsd, ...).
  set(fma_regex "[ \t]vfn?m(add|sub)(add|sub)?[0-9]*[sp][sd][ \t]")
  set(multiply_regex "[ \t]v?mul[sp]d[ \t]")
elseif(ARCH MATCHES "^(arm|armv[0-9][a-z0-9]*)$")
  # 32-bit Arm, VFP: "vmul.f64 d16, d17, d18", "vfma.f64 d0, d1, d2". An
  # instruction that is executed under a condition has the condition behind
  # its mnemonic: "vfmane.f64 d0, d1, d2", "vmulge.f64 d16, d17, d18". (No
  # mnemonic with a condition is another mnemonic without one. "Carry set"
  # and "carry clear" are cs and cc in GNU objdump, hs and lo in
  # llvm-objdump; "al", always, is not printed.)
  set(condition "(eq|ne|cs|hs|cc|lo|mi|pl|vs|vc|hi|ls|ge|lt|gt|le|al)?")
  set(fma_regex "[ \t]vfn?m[as]\\.f(32|64)[ \t]")  # PLANTED DEFECT
  set(multiply_regex "[ \t]vn?m(ul|la|ls)\\.f64[ \t]")  # PLANTED DEFECT
  set(no_vector_control ON)
elseif(ARCH STREQUAL "s390x")
  # "mdbr %f0,%f2", "mdb %f0,0(%r1)", "wfmdb %v0,%v1,%v2"; fused:
  # "madbr %f0,%f2,%f4", "wfmadb %v0,%v1,%v2,%v3".
  set(fma_regex "[ \t](m[as][de]br?|[vw]fn?m[as][ds]b)[ \t]")
  set(multiply_regex "[ \t](mdbr?|[vw]fmdb)[ \t]")
  set(no_vector_control ON)
else()
  message(STATUS "SKIPPED: no fused multiply-add patterns are defined for the architecture '${ARCH}'")
  return()
endif()

if(DEFINED EXPECT_MULTIPLY_COUNT AND NOT DEFINED EXPECT_FMA_COUNT)
  message(FATAL_ERROR "EXPECT_MULTIPLY_COUNT is given together with EXPECT_FMA_COUNT")
endif()
if(DEFINED EXPECT_FMA_COUNT AND NOT DEFINED EXPECT_MULTIPLY_COUNT AND no_vector_control)
  message(STATUS "SKIPPED: no object with nothing but vector fused multiply-adds is written "
    "for the architecture '${ARCH}' (tests/fma_vector.c)")
  return()
endif()

if(OBJDUMP)
  set(command "${OBJDUMP}" -d)
elseif(OTOOL)
  set(command "${OTOOL}" -tV)
elseif(DUMPBIN)
  set(command "${DUMPBIN}" /nologo /disasm)
else()
  message(STATUS "SKIPPED: no disassembler (objdump, llvm-objdump, otool or dumpbin) was found")
  return()
endif()

# The disassembly of all the objects, one after the other.
set(disassembly "")
set(object_multiply_counts "")
foreach(object IN LISTS OBJECT)
  execute_process(COMMAND ${command} "${object}"
    OUTPUT_VARIABLE disassembly_of_object ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "disassembler failed on ${object}: ${errors}")
  endif()
  # Semicolons would split the text into list elements.
  string(REPLACE ";" ":" disassembly_of_object "${disassembly_of_object}")
  string(REGEX MATCHALL "${multiply_regex}" multiplies_of_object "${disassembly_of_object}")
  list(LENGTH multiplies_of_object multiply_count_of_object)
  list(APPEND object_multiply_counts "${multiply_count_of_object}")
  string(APPEND disassembly "${disassembly_of_object}\n")
endforeach()

# count_instructions(<regex> <count variable> <kinds variable>): how many
# instructions of the disassembly match, and which mnemonics they are
# ("fmul fmul.2d fmul.d").
function(count_instructions regex count_variable kinds_variable)
  string(REGEX MATCHALL "${regex}" matches "${disassembly}")
  list(LENGTH matches count)
  set(kinds "")
  foreach(match IN LISTS matches)
    string(STRIP "${match}" mnemonic)
    list(APPEND kinds "${mnemonic}")
  endforeach()
  list(REMOVE_DUPLICATES kinds)
  list(SORT kinds)
  string(REPLACE ";" " " kinds "${kinds}")
  if(kinds STREQUAL "")
    set(kinds "none")
  endif()
  set(${count_variable} "${count}" PARENT_SCOPE)
  set(${kinds_variable} "${kinds}" PARENT_SCOPE)
endfunction()

count_instructions("${multiply_regex}" multiply_count multiply_kinds)
count_instructions("${fma_regex}" fused_count fused_kinds)

if(DEFINED EXPECT_FMA_COUNT)
  message(STATUS "${OBJECT}")
  message(STATUS "${fused_count} fused multiply-add instructions (${fused_kinds}); "
    "the object was written to contain ${EXPECT_FMA_COUNT}")
  set(as_written ON)
  set(not_recognized "fused multiply-add")
  if(NOT fused_count EQUAL EXPECT_FMA_COUNT)
    set(as_written OFF)
  endif()
  if(DEFINED EXPECT_MULTIPLY_COUNT)
    message(STATUS "${multiply_count} multiplications that are not fused (${multiply_kinds}); "
      "the object was written to contain ${EXPECT_MULTIPLY_COUNT}")
    set(not_recognized "fused multiply-add and every multiplication")
    if(NOT multiply_count EQUAL EXPECT_MULTIPLY_COUNT)
      set(as_written OFF)
    endif()
  endif()
  if(NOT as_written)
    if(DEFINED EXPECT_MULTIPLY_COUNT)
      message(STATUS "the disassembly:\n${disassembly}")
    endif()
    message(FATAL_ERROR
      "negative control was NOT detected: the check does not recognize every "
      "${not_recognized} of this object in the disassembler's syntax")
  endif()
  message(STATUS "negative control detected, as expected")
  return()
endif()

# The disassembly must be understood before "no match" means anything: the
# predicates contain hundreds of floating-point multiplications.
math(EXPR recognized "${multiply_count} + ${fused_count}")
if(recognized LESS 100)
  message(FATAL_ERROR
    "only ${recognized} floating-point multiplications found in ${OBJECT}: "
    "the disassembly was not understood (wrong file, bitcode object, or unknown syntax)")
endif()

count_fma_calls()

print_objects()
if(libm_calls STREQUAL "")
  message(STATUS "${multiply_count} floating-point multiplications, "
    "${fused_count} fused multiply-add instructions; references to fma() were NOT looked "
    "for (neither nm nor dumpbin was found)")
  set(libm_calls 0)
else()
  message(STATUS "${multiply_count} floating-point multiplications, "
    "${fused_count} fused multiply-add instructions, ${libm_calls} references to fma()")
endif()
message(STATUS "multiplications seen as: ${multiply_kinds}; fused multiply-adds seen as: "
  "${fused_kinds}")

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
