# cmake -DSCRIPT=<CheckNoConditionalBranch.cmake> -DFIXTURES=<directory>
#       [-DWORK=<directory for the texts this script derives>]
#       -P TestCheckNoConditionalBranch.cmake
#
# The control of CheckNoConditionalBranch.cmake: runs it on disassemblies
# whose verdict is known and fails unless every verdict is the known one.
# The disassemblies (cmake/sign_branch_fixtures/) are what the compilers
# named in them made of the sign-returning functions of this library, with
# the conversion as it is now and with the chain of comparisons that it was:
# the chain is the defect the check exists for, so the check must fail on
# every form a compiler gave it (branches behind an inlined predicate, behind
# a call, on arm64 and on x86, as objdump and as dumpbin print them), and on
# nothing else. No compiler and no disassembler runs here, so the control is
# the same on every platform.
#
# Three texts are not a compiler's: this script derives them from a fixture
# by one replacement each, where the question is what the check makes of a
# text that differs from the compiler's in one instruction (the cases of the
# stack protector's check, below).

cmake_minimum_required(VERSION 3.20)

# (Lists with commas: a semicolon would split the argument on its way to the
# script.)
set(four "shewchuk_orient2d_sign,shewchuk_orient3d_sign,shewchuk_incircle_sign,shewchuk_insphere_sign")
set(problems "")
set(cases 0)

# expect(<what> <status: 0 or 1> <text the output must hold> <arguments of the script>...)
function(expect what status needle)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" ${ARGN} -P "${SCRIPT}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
  # A message of CMake is wrapped at 80 columns: compare without line breaks.
  string(REGEX REPLACE "[ \t\r\n]+" " " text "${output} ${errors}")
  if(result EQUAL 0)
    set(got 0)
  else()
    set(got 1)
  endif()
  string(FIND "${text}" "${needle}" position)
  if(NOT got EQUAL status OR position EQUAL -1)
    message(STATUS "NOT AS EXPECTED: ${what}: exit status ${result} (expected ${status}), "
      "and the output must hold '${needle}'. Output:\n${output}${errors}")
    set(problems "${problems};${what}" PARENT_SCOPE)
  else()
    message(STATUS "as expected: ${what}")
  endif()
  math(EXPR cases "${cases} + 1")
  set(cases "${cases}" PARENT_SCOPE)
endfunction()

set(release -DCONFIG=Release)

# The conversion as it is: no conditional branch.
expect("clang, arm64: passes" 0 "no conditional branch in the conversion of shewchuk_orient2d_sign, shewchuk_orient3d_sign, shewchuk_incircle_sign, shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64.txt" "-DFUNCTIONS=${four}" -DARCH=arm64 ${release})
expect("clang, arm64, as otool prints it: passes" 0 "no conditional branch in the conversion of shewchuk_orient3d_sign, shewchuk_orient2d_sign"
  "-DDISASSEMBLY=${FIXTURES}/otool-arm64.txt" "-DFUNCTIONS=shewchuk_orient3d_sign,shewchuk_orient2d_sign"
  -DARCH=arm64 ${release})
expect("GCC 16, arm64: passes" 0 "no conditional branch in the conversion of shewchuk_orient2d_sign, shewchuk_orient3d_sign, shewchuk_incircle_sign, shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/gcc-arm64.txt" "-DFUNCTIONS=${four}" -DARCH=aarch64 ${release})
expect("clang, x86-64: passes" 0 "no conditional branch in the conversion of shewchuk_orient2d_sign, shewchuk_orient3d_sign, shewchuk_incircle_sign, shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/clang-x86-64.txt" "-DFUNCTIONS=${four}" -DARCH=x86_64 ${release})

# The chain of comparisons: caught where a compiler made branches of it.
expect("clang, arm64, the chain behind the inlined predicate: caught" 1
  "conditional branches in the conversion of shewchuk_orient2d_sign (b.le b.pl)"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64-chain.txt" "-DFUNCTIONS=shewchuk_orient2d_sign"
  -DARCH=arm64 ${release})
# ... and not where it made selects: the same chain, behind a call.
expect("clang, arm64, the chain behind a call (three selects): passes" 0
  "no conditional branch in the conversion of shewchuk_orient3d_sign"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64-chain.txt" "-DFUNCTIONS=shewchuk_orient3d_sign"
  -DARCH=arm64 ${release})
expect("GCC 16, arm64, the chain: caught" 1
  "conditional branches in the conversion of shewchuk_orient2d_sign (b.gt b.mi b.gt b.mi), shewchuk_insphere_sign (b.gt b.mi)"
  "-DDISASSEMBLY=${FIXTURES}/gcc-arm64-chain.txt"
  "-DFUNCTIONS=shewchuk_orient2d_sign,shewchuk_insphere_sign" -DARCH=arm64 ${release})
expect("clang, x86-64, the chain: caught" 1
  "conditional branches in the conversion of shewchuk_orient2d_sign (ja ja), shewchuk_orient3d_sign (ja ja)"
  "-DDISASSEMBLY=${FIXTURES}/clang-x86-64-chain.txt"
  "-DFUNCTIONS=shewchuk_orient2d_sign,shewchuk_orient3d_sign" -DARCH=x86_64 ${release})
expect("MSVC, x64, the chain, as dumpbin prints it: caught" 1
  "conditional branches in the conversion of shewchuk_hooked_sign_of_result (jbe jbe jp jne), shewchuk_orient3d_sign (jbe jbe jp jne), shewchuk_insphere_sign (jbe jbe jp jne)"
  "-DDISASSEMBLY=${FIXTURES}/msvc-x64-chain.txt"
  "-DFUNCTIONS=shewchuk_hooked_sign_of_result,shewchuk_orient3d_sign,shewchuk_insphere_sign"
  -DARCH=AMD64 ${release})

# GCC on x86: one branch on the parity flag per conversion. Caught as it is,
# passed where that branch is allowed, and a branch on the sign is still
# caught where it is (the chain, with jp allowed).
expect("GCC 15, x86-64, nothing allowed: caught" 1
  "conditional branches in the conversion of shewchuk_hooked_sign_of_result (jp), shewchuk_orient2d_sign (jp jp), shewchuk_orient3d_sign (jp), shewchuk_incircle_sign (jp), shewchuk_insphere_sign (jp)"
  "-DDISASSEMBLY=${FIXTURES}/gcc-x86-64.txt"
  "-DFUNCTIONS=shewchuk_hooked_sign_of_result,${four}" -DARCH=x86_64 ${release})
expect("GCC 15, x86-64, the branch on the parity flag allowed: passes" 0
  "no conditional branch in the conversion of shewchuk_hooked_sign_of_result, shewchuk_orient2d_sign, shewchuk_orient3d_sign, shewchuk_incircle_sign, shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/gcc-x86-64.txt"
  "-DFUNCTIONS=shewchuk_hooked_sign_of_result,${four}" -DARCH=x86_64 "-DALLOW=jp" ${release})
expect("MSVC, x64, the chain, the branch on the parity flag allowed: caught" 1
  "shewchuk_orient3d_sign (jbe jbe jne)"
  "-DDISASSEMBLY=${FIXTURES}/msvc-x64-chain.txt" "-DFUNCTIONS=shewchuk_orient3d_sign"
  -DARCH=AMD64 "-DALLOW=jp" ${release})

# The check of the stack protector's guard, which stands between the
# conversion and the return where GCC inlines a predicate with a protected
# frame into its sign-returning function (the first filter of insphere, on
# x86-64 and on 32-bit x86). It is not counted, and the script says how many
# it left out. The branch on the parity flag in front of it is counted as
# everywhere, and nothing else passes in its company: the same text with one
# instruction changed is caught, where the comparison in front of the jne
# reads another place than the guard, where another condition stands behind
# the guard's comparison, and where the jne is not the next instruction.
set(guard_note "checks of the stack protector's guard, which are not counted: 1")
expect("GCC 15, x86-64, the check of the stack protector behind the conversion: passes" 0
  "no conditional branch in the conversion of shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/gcc-x86-64-stack-protector.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=x86_64 "-DALLOW=jp" ${release})
expect("GCC 15, x86-64, the check of the stack protector: said to be left out" 0 "${guard_note}"
  "-DDISASSEMBLY=${FIXTURES}/gcc-x86-64-stack-protector.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=x86_64 "-DALLOW=jp" ${release})
expect("GCC 15, x86-64, the check of the stack protector, nothing allowed: the branch on the parity flag caught, and it alone" 1
  "conditional branches in the conversion of shewchuk_insphere_sign (jp):"
  "-DDISASSEMBLY=${FIXTURES}/gcc-x86-64-stack-protector.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=x86_64 ${release})
expect("GCC 15, 32-bit x86, the check of the stack protector behind the conversion: passes" 0
  "no conditional branch in the conversion of shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/gcc-i386-stack-protector.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=i686 "-DALLOW=jp" ${release})
expect("GCC 15, 32-bit x86, the check of the stack protector: said to be left out" 0 "${guard_note}"
  "-DDISASSEMBLY=${FIXTURES}/gcc-i386-stack-protector.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=i686 "-DALLOW=jp" ${release})
if(NOT WORK)
  set(WORK "${CMAKE_CURRENT_BINARY_DIR}")
endif()
file(MAKE_DIRECTORY "${WORK}")
file(READ "${FIXTURES}/gcc-x86-64-stack-protector.txt" protected)
# derive(<file> <text of the fixture> <its replacement>): the fixture with
# that text, which must stand in it exactly once, replaced.
function(derive name old new)
  string(FIND "${protected}" "${old}" first)
  string(FIND "${protected}" "${old}" last REVERSE)
  if(first EQUAL -1 OR NOT first EQUAL last)
    message(FATAL_ERROR "the fixture does not hold '${old}' exactly once: ${name} cannot be derived")
  endif()
  string(REPLACE "${old}" "${new}" derived "${protected}")
  file(WRITE "${WORK}/${name}" "${derived}")
endfunction()
derive(not-the-guard.txt "sub    %fs:0x28,%rdx" "sub    0x28(%rsp),%rdx")
derive(another-condition.txt "\tjne    4da7b <" "\tja     4da7b <")
derive(not-the-next-instruction.txt "\n   4da42:\t75 37 "
  "\n   4da41:\t90                   \tnop\n   4da42:\t75 37 ")
expect("a jne behind a comparison that does not read the guard: caught" 1
  "conditional branches in the conversion of shewchuk_insphere_sign (jne):"
  "-DDISASSEMBLY=${WORK}/not-the-guard.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=x86_64 "-DALLOW=jp" ${release})
expect("another condition behind the comparison of the guard: caught" 1
  "conditional branches in the conversion of shewchuk_insphere_sign (ja):"
  "-DDISASSEMBLY=${WORK}/another-condition.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=x86_64 "-DALLOW=jp" ${release})
expect("a jne that is not the instruction behind the comparison of the guard: caught" 1
  "conditional branches in the conversion of shewchuk_insphere_sign (jne):"
  "-DDISASSEMBLY=${WORK}/not-the-next-instruction.txt" "-DFUNCTIONS=shewchuk_insphere_sign"
  -DARCH=x86_64 "-DALLOW=jp" ${release})

# What is not judged is reported as skipped, with what was found.
expect("a compiler that is not judged: skipped, the branches named" 0
  "with a conditional branch in the conversion: shewchuk_orient3d_sign (jbe jbe jp jne) -- SKIPPED: not judged (the chain)"
  "-DDISASSEMBLY=${FIXTURES}/msvc-x64-chain.txt" "-DFUNCTIONS=shewchuk_orient3d_sign"
  -DARCH=AMD64 "-DSKIP=the chain" ${release})
expect("an unoptimized build: skipped" 0 "SKIPPED: not an optimized build (configuration 'Debug')"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64-chain.txt" "-DFUNCTIONS=shewchuk_orient2d_sign"
  -DARCH=arm64 -DCONFIG=Debug)
expect("an architecture without patterns: skipped" 0
  "SKIPPED: no branch patterns are defined for the architecture 'riscv64'"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64-chain.txt" "-DFUNCTIONS=shewchuk_orient2d_sign"
  -DARCH=riscv64 ${release})

# The inverted verdict, and what must not pass for want of understanding.
expect("the inverted verdict on the chain: detected" 0
  "negative control detected, as expected: shewchuk_orient2d_sign (b.le b.pl)"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64-chain.txt" "-DFUNCTIONS=shewchuk_orient2d_sign"
  -DARCH=arm64 -DEXPECT_BRANCH=ON ${release})
expect("the inverted verdict on a function without a branch: fails" 1
  "negative control was NOT detected"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64.txt" "-DFUNCTIONS=shewchuk_orient2d_sign"
  -DARCH=arm64 -DEXPECT_BRANCH=ON ${release})
expect("a function that is not in the disassembly: fails" 1
  "not found in the disassembly: shewchuk_insphere_sign"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64-chain.txt"
  "-DFUNCTIONS=shewchuk_orient3d_sign,shewchuk_insphere_sign" -DARCH=arm64 ${release})
expect("read with the patterns of another architecture: not understood, fails" 1
  "shewchuk_orient3d_sign: no return behind a floating-point comparison was recognized"
  "-DDISASSEMBLY=${FIXTURES}/clang-arm64.txt" "-DFUNCTIONS=shewchuk_orient3d_sign"
  -DARCH=x86_64 ${release})

if(problems)
  string(REPLACE ";" "\n  " problems "${problems}")
  message(FATAL_ERROR "the check of the conversion's object code is not what it is taken for:${problems}")
endif()
message(STATUS "${cases} cases, each with the verdict it must have")
