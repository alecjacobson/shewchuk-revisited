# cmake -DOBJECT=<object file>[;<object file>...] -DFUNCTION=<symbol> -DARCH=<processor>
#       [-DCONFIG=<build configuration>]
#       [-DOBJDUMP=<objdump>] [-DOTOOL=<otool>] [-DDUMPBIN=<dumpbin>]
#       [-DNOT_JUDGED=<reason>] [-DEXPECT_BRANCH=ON] [-DSHOW=<symbol>[;<symbol>...]]
#       -P CheckNoConditionalBranch.cmake
#
# Disassembles the object files, finds the function FUNCTION and fails if its
# object code contains a conditional branch.
#
# What it is for: sign_of_result() of src/predicates.cpp, which turns the
# value of a predicate into the int of the sign-returning interface. It is
# written, for each compiler in another way, so that the compiler emits
# conditional selects and not branches on the sign of a determinant, which
# no branch predictor can know (docs/benchmarking.md, "The sign-returning
# functions"). Whether a compiler does emit selects is a property of its
# object code, and this script reads it, in the function of the test-only
# build that is nothing but that conversion
# (shewchuk_hooked_sign_of_result(), src/test_hooks.h). It is a check of
# speed, not of exactness: with a branch the function returns the same ints.
#
# The instructions looked for:
#   arm64          b.<condition>, bc.<condition>, cbz, cbnz, tbz, tbnz
#   x86-64, i386   every j<condition> (all mnemonics that start with j, except
#                  jmp), loop, loope, loopne
# The function must also be understood before "no branch" means anything: its
# text must hold a floating-point comparison (fcmp, fcmpe, fccmp; ucomisd,
# comisd, cmp..sd, with or without a leading v) and a return.
#
# The whole function is printed, so that the log of a run shows what the
# compiler made of it. With -DSHOW the functions named there are printed as
# well (the four shewchuk_<name>_sign() of the shipped library, in which the
# conversion is inlined behind the predicate); they are not judged.
#
# With -DNOT_JUDGED=<reason> a conditional branch is reported and is not a
# failure: for a compiler that is known to make branches of the form it is
# given, or that is given the chain of comparisons, the test prints what it
# found and says that it did not judge.
# With -DEXPECT_BRANCH=ON the verdict is inverted (negative control: a
# function that is known to branch must be caught).
#
# Prints a line starting with "SKIPPED:" and exits successfully when the check
# cannot be made (unknown architecture, no disassembler, or CONFIG is Debug or
# empty: an unoptimized build branches wherever the source has a choice); the
# test that runs
# this script declares that line as its skip marker, so it is reported as
# skipped, never as passed.

# An unoptimized build has branches wherever the source has a choice.
if(DEFINED CONFIG AND CONFIG MATCHES "^(Debug|)$")
  message(STATUS "SKIPPED: not an optimized build (configuration '${CONFIG}')")
  return()
endif()

if(ARCH MATCHES "^(aarch64|arm64|ARM64)$")
  set(branch_regex "[ \t](b\\.[a-z]+|bc\\.[a-z]+|cbz|cbnz|tbz|tbnz)[ \t]")
  set(compare_regex "[ \t](fcmpe?|fccmpe?)[ \t]")
  set(return_regex "[ \t]ret[ \t\r\n]")
elseif(ARCH MATCHES "^(x86_64|AMD64|amd64|x64|i[3-6]86|x86|X86)$")
  set(branch_regex "[ \t](j[a-z]+|loop[a-z]*)[ \t]")
  set(compare_regex "[ \t]v?(u?comisd|cmp[a-z]*sd)[ \t]")
  set(return_regex "[ \t]ret[a-z]?[ \t\r\n]")
else()
  message(STATUS "SKIPPED: no branch patterns are defined for the architecture '${ARCH}'")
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

set(disassembly "\n")
foreach(object IN LISTS OBJECT)
  execute_process(COMMAND ${command} "${object}"
    OUTPUT_VARIABLE disassembly_of_object ERROR_VARIABLE errors RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "disassembler failed on ${object}: ${errors}")
  endif()
  string(APPEND disassembly "${disassembly_of_object}\n")
endforeach()
# Semicolons and brackets would be read as list syntax; a carriage return
# (dumpbin) would stand in front of every line end.
string(REPLACE ";" ":" disassembly "${disassembly}")
string(REPLACE "[" "(" disassembly "${disassembly}")
string(REPLACE "]" ")" disassembly "${disassembly}")
string(REPLACE "\r" "" disassembly "${disassembly}")

# function_text(<symbol> <variable>): the lines of the function, from the line
# behind its label to the line in front of the next label. A label is a line
# that ends in a colon and is either one word (otool, dumpbin) or an address
# and a name in angle brackets (objdump); the symbol may have a leading
# underscore (Mach-O, 32-bit Windows). Empty if there is no such function.
# (Plain searches, and a pattern only on the text behind the label: the
# disassembly of the library is megabytes long.)
function(function_text symbol variable)
  set(${variable} "" PARENT_SCOPE)
  set(start -1)
  foreach(label "\n${symbol}:\n" "\n_${symbol}:\n" " <${symbol}>:\n" " <_${symbol}>:\n")
    string(FIND "${disassembly}" "${label}" start)
    if(NOT start EQUAL -1)
      string(LENGTH "${label}" label_length)
      break()
    endif()
  endforeach()
  if(start EQUAL -1)
    return()
  endif()
  math(EXPR start "${start} + ${label_length}")
  # No function that is looked at here is as long as this.
  string(SUBSTRING "${disassembly}" ${start} 100000 rest)
  # The function ends in front of the next label, or at an empty line if that
  # comes first (objdump puts one behind every function, and the name of the
  # next object file behind the last function of an object).
  string(REGEX MATCH "\n([0-9a-fA-F]+ <[^>\n]+>|[^ \t\n]+):[ \t]*\n" next "\n${rest}")
  if(NOT next STREQUAL "")
    string(FIND "\n${rest}" "${next}" end)
    string(SUBSTRING "${rest}" 0 ${end} rest)
  endif()
  string(FIND "${rest}" "\n\n" end)
  if(NOT end EQUAL -1)
    string(SUBSTRING "${rest}" 0 ${end} rest)
  endif()
  set(${variable} "${rest}" PARENT_SCOPE)
endfunction()

# Prints a function, one instruction per line.
function(print_function symbol text)
  message(STATUS "${symbol}:")
  string(REGEX REPLACE "\n+$" "" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  foreach(line IN LISTS lines)
    message(STATUS "  ${line}")
  endforeach()
endfunction()

function_text("${FUNCTION}" text)
if(text STREQUAL "")
  message(FATAL_ERROR
    "the function ${FUNCTION} was not found in the disassembly of ${OBJECT}: wrong file, a "
    "bitcode object, or a syntax of labels this script does not know")
endif()
print_function("${FUNCTION}" "${text}")

# Conditional branches: on x86 every mnemonic that starts with j but jmp.
string(REGEX MATCHALL "${branch_regex}" candidates " ${text}")
set(branches "")
foreach(candidate IN LISTS candidates)
  string(STRIP "${candidate}" mnemonic)
  if(NOT mnemonic MATCHES "^jmp[a-z]?$")
    list(APPEND branches "${mnemonic}")
  endif()
endforeach()
list(LENGTH branches branch_count)
string(REPLACE ";" " " branch_kinds "${branches}")
string(REGEX MATCHALL "${compare_regex}" compares " ${text}")
list(LENGTH compares compare_count)
string(REGEX MATCHALL "${return_regex}" returns " ${text}\n")
list(LENGTH returns return_count)

foreach(symbol IN LISTS SHOW)
  function_text("${symbol}" shown)
  if(shown STREQUAL "")
    message(STATUS "${symbol}: not found in the disassembly (not judged)")
  else()
    print_function("${symbol}" "${shown}")
  endif()
endforeach()

if(EXPECT_BRANCH)
  message(STATUS "${FUNCTION}: ${branch_count} conditional branches (${branch_kinds})")
  if(branch_count EQUAL 0)
    message(FATAL_ERROR
      "negative control was NOT detected: no conditional branch was found in a function that "
      "is known to have one")
  endif()
  message(STATUS "negative control detected, as expected")
  return()
endif()

if(return_count EQUAL 0 OR compare_count EQUAL 0)
  message(FATAL_ERROR
    "${FUNCTION}: ${compare_count} floating-point comparisons and ${return_count} returns were "
    "recognized: the disassembly was not understood, or the function is not the conversion")
endif()
message(STATUS "${FUNCTION}: ${compare_count} floating-point comparisons, ${branch_count} "
  "conditional branches")
if(branch_count EQUAL 0)
  return()
endif()
if(NOT_JUDGED)
  message(STATUS "NOT JUDGED (${NOT_JUDGED}): the function has conditional branches "
    "(${branch_kinds}). It returns the same ints with them; what they cost is in "
    "docs/benchmarking.md")
  return()
endif()
message(FATAL_ERROR
  "${FUNCTION} contains conditional branches (${branch_kinds}): this compiler turned the "
  "selections of sign_of_result() into branches on the sign of the result. The function still "
  "returns the right ints; it is slow on signs that cannot be predicted "
  "(docs/benchmarking.md, \"The sign-returning functions\")")
