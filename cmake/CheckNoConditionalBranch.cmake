# cmake -DOBJECT=<object file>[;<object file>...] | -DDISASSEMBLY=<text file>
#       -DFUNCTIONS=<symbol>[;<symbol>...] -DARCH=<processor>
#       (the lists of symbols and of mnemonics also with commas)
#       [-DCONFIG=<build configuration>]
#       [-DOBJDUMP=<objdump>] [-DOTOOL=<otool>] [-DDUMPBIN=<dumpbin>]
#       [-DALLOW=<mnemonic>[;<mnemonic>...]] [-DSKIP=<reason>] [-DEXPECT_BRANCH=ON]
#       -P CheckNoConditionalBranch.cmake
#
# Disassembles the object files and fails if one of the FUNCTIONS has a
# conditional branch between a floating-point comparison and the return
# behind it.
#
# What it is for: sign_of_result() of src/predicates.cpp, which turns the
# value of a predicate into the int of the sign-returning interface. It is
# written, for each compiler in another way, so that the compiler emits
# conditional selects and not branches on the sign of a determinant, which
# no branch predictor can know (docs/benchmarking.md, "The sign-returning
# functions"). Whether a compiler does emit selects is a property of its
# object code, and of the object code of the functions that are shipped:
# the four shewchuk_<name>_sign(), in which the conversion stands behind the
# predicate, inlined or called. (The conversion compiled alone,
# shewchuk_hooked_sign_of_result() of the test-only build, is not enough:
# clang makes three selects of a chain of comparisons that stands alone on
# arm64, and branches of the same chain behind the inlined orient2d.) It is
# a check of speed, not of exactness: with a branch the functions return the
# same ints.
#
# The rule. The text of a function is cut into pieces at every return, every
# unconditional jump and every call. A piece that ends in a return is where
# the function makes its result:
#   - if the piece holds a floating-point comparison, it is a conversion, and
#     from its first floating-point comparison to the return there must be no
#     conditional branch. (Conditional branches in front of that comparison
#     are the predicate's: the tests of an inlined first filter.)
#   - if it holds none, the return is reached by a jump with the result
#     already made, and the piece must hold no conditional branch at all
#     (`b.pl ...; mov w0, #-1; ret`, where a compiler branched on the sign).
# Every function must have at least one conversion, or the disassembly was
# not understood and the check fails.
#
# The instructions looked for:
#   arm64          conditional branch: b.<condition>, bc.<condition>, cbz,
#                  cbnz, tbz, tbnz; comparison: fcmp, fcmpe, fccmp, fccmpe;
#                  jump: b, br; call: bl, blr; return: ret
#   x86-64, i386   conditional branch: every mnemonic that starts with j
#                  except jmp, and loop, loope, loopne; comparison: ucomisd,
#                  comisd, cmp..sd, with or without a leading v; jump: jmp;
#                  call: call; return: ret
#
# -DALLOW names conditional branches that are not counted: GCC on x86 keeps
# one, on the parity flag (jp), which only a NaN takes and which is
# therefore not a branch on the sign.
#
# The check of the stack protector is never counted. A function with a
# protected frame compares the guard with its copy on the stack before it
# returns and branches to the call of __stack_chk_fail if they differ: on
# x86, `sub %fs:0x28,<register>` (32-bit: `%gs:0x14`; also with xor or cmp)
# and `jne` as the next instruction. Where a compiler inlines a predicate
# with such a frame into its sign-returning function, that pair stands
# between the conversion and the return (GCC 15 on x86, with the first filter
# of insphere). The branch is taken when the stack was overwritten and at no
# other time: it is not a branch on the sign, and it is recognized only as
# that pair, a `jne` directly behind an instruction that reads the guard. A
# conditional branch behind any other instruction, and any other conditional
# branch behind that one, is counted as before. (No such pair is known for
# arm64 in the builds that are judged; one would be counted, and the check
# would fail and print it.)
#
# Every function is printed, so that the log of a run shows what the
# compiler made of it.
#
# With -DSKIP=<reason> the functions are printed and described and nothing
# is judged: for a compiler that is known to make branches of the form it is
# given, or that is given the chain of comparisons. The script then prints a
# line starting with "SKIPPED:", as it does when the check cannot be made
# (unknown architecture, no disassembler, or CONFIG is Debug or empty: an
# unoptimized build branches wherever the source has a choice); the test
# that runs this script declares that line as its skip marker, so it is
# reported as skipped, never as passed.
# With -DEXPECT_BRANCH=ON the verdict is inverted (negative control: every
# function named must be caught).

# The behaviour of the commands below as of this version, whatever the
# version of the cmake that runs the script.
cmake_minimum_required(VERSION 3.20)

# An unoptimized build has branches wherever the source has a choice.
if(DEFINED CONFIG AND CONFIG MATCHES "^(Debug|)$")
  message(STATUS "SKIPPED: not an optimized build (configuration '${CONFIG}')")
  return()
endif()

if(ARCH MATCHES "^(aarch64|arm64|ARM64)$")
  set(branch_regex "^(b\\.[a-z]+|bc\\.[a-z]+|cbz|cbnz|tbz|tbnz)$")
  set(compare_regex "^(fcmpe?|fccmpe?)$")
  set(jump_regex "^(b|br)$")
  set(call_regex "^(bl|blr)$")
  set(return_regex "^ret$")
  set(guard_regex "")
  set(token_regex "[ \t](b\\.[a-z]+|bc\\.[a-z]+|cbz|cbnz|tbz|tbnz|fcmpe?|fccmpe?|b|br|bl|blr|ret)[ \t\n]")
elseif(ARCH MATCHES "^(x86_64|AMD64|amd64|x64|i[3-6]86|x86|X86)$")
  set(branch_regex "^(j[a-z]+|loop[a-z]*)$")
  set(compare_regex "^v?(u?comisd|cmp[a-z]*sd)$")
  set(jump_regex "^jmp[a-z]?$")
  set(call_regex "^call[a-z]?$")
  set(return_regex "^ret[a-z]?$")
  # The check of the stack protector's guard, as one token: the instruction
  # that compares the guard (the operand %fs:0x28, or %gs:0x14 on 32-bit
  # x86), the bytes objdump may print on a line of their own behind it, and
  # the jne of the next instruction.
  set(guard_regex "^(sub|xor|cmp)[a-z]?[ \t]+%(fs:0x28|gs:0x14),")
  set(guard_token "(sub|xor|cmp)[a-z]?[ \t]+%(fs:0x28|gs:0x14),[^\n]*\n([ \t]*[0-9a-f]+:[ \t]*([0-9a-f][0-9a-f] )+[ \t]*\n)?[^\n]*[ \t]jn[ez]")
  set(token_regex "[ \t](${guard_token}|j[a-z]+|loop[a-z]*|v?u?comisd|v?cmp[a-z]*sd|call[a-z]?|ret[a-z]?)[ \t\n]")
else()
  message(STATUS "SKIPPED: no branch patterns are defined for the architecture '${ARCH}'")
  return()
endif()

if(DISASSEMBLY)
  file(READ "${DISASSEMBLY}" disassembly)
  set(disassembly "\n${disassembly}\n")
else()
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
endif()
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

# judge(<symbol> <text> <found> <understood>): applies the rule at the top to
# the text of one function, prints one line about it, and sets <found> to the
# conditional branches that the rule forbids and <understood> to whether the
# function has a conversion.
function(judge symbol text found_variable understood_variable)
  # The mnemonics the rule looks at, in the order of the text.
  string(REGEX MATCHALL "${token_regex}" tokens " ${text}\n")
  set(returns 0)
  set(conversions 0)
  set(guard_checks 0)     # checks of the stack protector's guard: not counted
  set(found "")
  set(in_conversion OFF)  # a floating-point comparison stands in this piece
  set(in_front "")        # the conditional branches of the piece in front of it
  set(behind "")          # and behind it
  foreach(token IN LISTS tokens)
    string(STRIP "${token}" mnemonic)
    if(guard_regex AND mnemonic MATCHES "${guard_regex}")
      math(EXPR guard_checks "${guard_checks} + 1")
      continue()
    endif()
    if(mnemonic MATCHES "${return_regex}")
      math(EXPR returns "${returns} + 1")
      if(in_conversion)
        math(EXPR conversions "${conversions} + 1")
        list(APPEND found ${behind})
      else()
        list(APPEND found ${in_front})
      endif()
    endif()
    if(mnemonic MATCHES "${return_regex}" OR mnemonic MATCHES "${jump_regex}"
        OR mnemonic MATCHES "${call_regex}")
      set(in_conversion OFF)
      set(in_front "")
      set(behind "")
    elseif(mnemonic MATCHES "${compare_regex}")
      set(in_conversion ON)
    elseif(mnemonic MATCHES "${branch_regex}")
      list(FIND ALLOW "${mnemonic}" allowed)
      if(NOT allowed EQUAL -1)
        # Not counted.
      elseif(in_conversion)
        list(APPEND behind "${mnemonic}")
      else()
        list(APPEND in_front "${mnemonic}")
      endif()
    endif()
  endforeach()
  list(LENGTH found count)
  string(REPLACE ";" " " kinds "${found}")
  if(count EQUAL 0)
    set(kinds "none")
  endif()
  set(guard_text "")
  if(guard_checks GREATER 0)
    set(guard_text "; checks of the stack protector's guard, which are not counted: ${guard_checks}")
  endif()
  message(STATUS "${symbol}: ${returns} returns, ${conversions} of them behind a floating-point "
    "comparison; conditional branches between a comparison and its return, or in front of a "
    "return without one: ${count} (${kinds})${guard_text}")
  set(${found_variable} "${found}" PARENT_SCOPE)
  if(conversions EQUAL 0)
    set(${understood_variable} OFF PARENT_SCOPE)
  else()
    set(${understood_variable} ON PARENT_SCOPE)
  endif()
endfunction()

# Lists may be given with commas, for a caller that cannot pass a semicolon.
string(REPLACE "," ";" FUNCTIONS "${FUNCTIONS}")
string(REPLACE "," ";" ALLOW "${ALLOW}")
if(NOT FUNCTIONS)
  message(FATAL_ERROR "no function was named (-DFUNCTIONS=...)")
endif()
set(with_branches "")
set(without_branches "")
set(not_understood "")
set(missing "")
foreach(symbol IN LISTS FUNCTIONS)
  function_text("${symbol}" text)
  if(text STREQUAL "")
    list(APPEND missing "${symbol}")
    continue()
  endif()
  print_function("${symbol}" "${text}")
  judge("${symbol}" "${text}" found understood)
  if(NOT understood)
    list(APPEND not_understood "${symbol}")
  elseif(found)
    string(REPLACE ";" " " kinds "${found}")
    list(APPEND with_branches "${symbol} (${kinds})")
  else()
    list(APPEND without_branches "${symbol}")
  endif()
endforeach()
string(REPLACE ";" ", " with_branches_text "${with_branches}")
string(REPLACE ";" ", " without_branches_text "${without_branches}")
string(REPLACE ";" ", " not_understood_text "${not_understood}")
string(REPLACE ";" ", " missing_text "${missing}")

if(SKIP)
  if(with_branches)
    message(STATUS "with a conditional branch in the conversion: ${with_branches_text}")
  endif()
  if(not_understood OR missing)
    message(STATUS "not read: ${not_understood_text} ${missing_text}")
  endif()
  message(STATUS "SKIPPED: not judged (${SKIP}). The functions return the same ints with "
    "branches; what they cost is in docs/benchmarking.md")
  return()
endif()

if(missing)
  message(FATAL_ERROR
    "not found in the disassembly: ${missing_text}: wrong file, a bitcode object, or a syntax "
    "of labels this script does not know")
endif()

if(EXPECT_BRANCH)
  if(without_branches OR not_understood)
    message(FATAL_ERROR
      "negative control was NOT detected: no conditional branch was found in the conversion of "
      "${without_branches_text} ${not_understood_text}, which is known to have one")
  endif()
  message(STATUS "negative control detected, as expected: ${with_branches_text}")
  return()
endif()

if(not_understood)
  message(FATAL_ERROR
    "${not_understood_text}: no return behind a floating-point comparison was recognized: the "
    "disassembly was not understood, or the function does not end in the conversion")
endif()
if(with_branches)
  message(FATAL_ERROR
    "conditional branches in the conversion of ${with_branches_text}: this compiler turned the "
    "selections of sign_of_result() into branches on the sign of the result. The functions "
    "still return the right ints; they are slow on signs that cannot be predicted "
    "(docs/benchmarking.md, \"The sign-returning functions\")")
endif()
message(STATUS "no conditional branch in the conversion of ${without_branches_text}")
