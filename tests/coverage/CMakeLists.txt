# Source coverage of the shipped library (docs/testing.md, "Source coverage").
# A block of its own: one option, two tests, and, with the option, the
# instrumentation of one target and a third test. It changes nothing of the
# builds above unless SHEWCHUK_COVERAGE is ON.
#
#   coverage.list           the list of what the quick tier does not execute
#                           (uncovered.json, next to this file) is well
#                           formed, every entry has a category and a reason,
#                           and every item names text that the function or
#                           the macro it names has in its source file. It
#                           builds nothing and measures nothing: in every
#                           build, wherever there is Python 3
#   coverage.gate_selftest  the script that measures and compares
#                           (tools/coverage_gate.py), on the committed output
#                           of llvm-cov and of clang's token dump for a small
#                           made-up library (selftest/): the items it makes
#                           of them, and that it reports an item that is not
#                           on the list, an entry that is executed, an entry
#                           whose text is gone and a function that the
#                           compiler makes no code for
#                           (tools/test_coverage_gate.py)
#   coverage.gate_selftest_compiled
#                           the same on what this tree's compiler and tools
#                           make of that library, and what they say of a
#                           profile that is not the object's; in a coverage
#                           tree only
#
# The measurement itself is not a test of this file: it runs the tests.
#   cmake -S . -B build-coverage -DSHEWCHUK_COVERAGE=ON -DSHEWCHUK_BUILD_BENCH=OFF \
#     -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
#   cmake --build build-coverage -j 4
#   python3 tools/coverage_gate.py run --build build-coverage
option(SHEWCHUK_COVERAGE
  "A build tree for the source-coverage gate: the shipped library, and nothing else, compiled with clang's source-based coverage (tools/coverage_gate.py)"
  OFF)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME coverage.list COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/coverage_gate.py" verify)
  add_test(NAME coverage.gate_selftest COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/test_coverage_gate.py")
  set_tests_properties(coverage.list coverage.gate_selftest PROPERTIES TIMEOUT 120)
else()
  message(STATUS "Python 3 not found: coverage.list and coverage.gate_selftest are not registered")
endif()

if(SHEWCHUK_COVERAGE)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(Clang|AppleClang)$" OR MSVC)
    message(FATAL_ERROR "SHEWCHUK_COVERAGE needs clang (source-based coverage); the C++ "
      "compiler is ${CMAKE_CXX_COMPILER_ID}")
  endif()
  if(SHEWCHUK_SANITIZE OR SHEWCHUK_BUILD_FUZZER)
    message(FATAL_ERROR "SHEWCHUK_COVERAGE measures the library as it ships: not with "
      "SHEWCHUK_SANITIZE or SHEWCHUK_BUILD_FUZZER")
  endif()

  # llvm-cov and llvm-profdata of the compiler's own version: a profile is
  # read only by the tools of the release that wrote it. They stand next to
  # LLVM's clang; Apple's are found by xcrun.
  string(REGEX MATCH "^[0-9]+" coverage_major "${CMAKE_CXX_COMPILER_VERSION}")
  get_filename_component(coverage_compiler "${CMAKE_CXX_COMPILER}" REALPATH)
  get_filename_component(coverage_compiler_dir "${coverage_compiler}" DIRECTORY)
  set(coverage_hints "${coverage_compiler_dir}" "/usr/lib/llvm-${coverage_major}/bin")
  if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    execute_process(COMMAND xcrun --find llvm-cov OUTPUT_VARIABLE coverage_xcrun
      OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(coverage_xcrun)
      get_filename_component(coverage_xcrun_dir "${coverage_xcrun}" DIRECTORY)
      list(APPEND coverage_hints "${coverage_xcrun_dir}")
    endif()
  endif()
  foreach(tool cov profdata cxxfilt)
    string(TOUPPER "${tool}" tool_upper)
    find_program(SHEWCHUK_LLVM_${tool_upper} NAMES llvm-${tool} llvm-${tool}-${coverage_major}
      HINTS ${coverage_hints} NO_DEFAULT_PATH)
    find_program(SHEWCHUK_LLVM_${tool_upper} NAMES llvm-${tool}-${coverage_major})
  endforeach()
  if(NOT SHEWCHUK_LLVM_COV OR NOT SHEWCHUK_LLVM_PROFDATA)
    message(FATAL_ERROR "SHEWCHUK_COVERAGE: no llvm-cov and llvm-profdata of version "
      "${coverage_major} next to ${coverage_compiler} (on Debian and Ubuntu they are in the "
      "package llvm-${coverage_major}); set SHEWCHUK_LLVM_COV and SHEWCHUK_LLVM_PROFDATA")
  endif()
  if(NOT SHEWCHUK_LLVM_CXXFILT)
    # Without it an instantiation that never runs is named by its symbol.
    set(SHEWCHUK_LLVM_CXXFILT "")
  endif()

  # The shipped library, and only it: its two objects get the counters and the
  # coverage mapping, with the flags they ship with in front of them and the
  # floating-point flags still last. Its test-only builds (hooked, portable,
  # expansion_only, the link-time-optimized copies) and the tests themselves
  # are not instrumented: what a test executes of a header that it compiles
  # for itself is not the shipped object code.
  #
  # -fprofile-update=atomic: library.threads calls the predicates from four
  # threads at once. With plain increments such a test loses updates, and
  # most counts of lines and of outcomes are differences of two counters: a
  # lost update makes an outcome that never occurred come out as taken once,
  # or one that occurred once as never taken. Measured in a tree without the
  # flag: 40 runs of that one test gave 13 different sets of executed lines
  # and outcomes; with the flag, one.
  #
  # The budget gate (../budgets/CMakeLists.txt, read before this file) asks
  # for SHEWCHUK_COVERAGE too: in such a tree it compiles the library no
  # second time for its frames and compares no number, because these flags
  # change the code and the frames of the two objects.
  target_compile_options(shewchuk_predicates PRIVATE
    -fprofile-instr-generate -fcoverage-mapping -fprofile-update=atomic)
  # Every program that contains those objects needs the profile runtime.
  target_link_options(shewchuk_predicates INTERFACE -fprofile-instr-generate)
  # The compile commands of those two objects, in compile_commands.json at
  # the top of the tree: tools/coverage_gate.py asks clang for the tokens of
  # the two translation units with them, to find the functions that the
  # compiler makes no code for (a template that nothing instantiates has no
  # counters, and llvm-cov does not know that it exists).
  set_target_properties(shewchuk_predicates PROPERTIES EXPORT_COMPILE_COMMANDS ON)

  # What tools/coverage_gate.py needs to know of this tree.
  file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/coverage_tree.json" CONTENT
"{
  \"source_dir\": \"${PROJECT_SOURCE_DIR}\",
  \"objects\": [\"$<JOIN:$<TARGET_OBJECTS:shewchuk_predicates>,\", \">\"],
  \"llvm_cov\": \"${SHEWCHUK_LLVM_COV}\",
  \"llvm_profdata\": \"${SHEWCHUK_LLVM_PROFDATA}\",
  \"llvm_cxxfilt\": \"${SHEWCHUK_LLVM_CXXFILT}\",
  \"ctest\": \"${CMAKE_CTEST_COMMAND}\",
  \"cxx_compiler\": \"${CMAKE_CXX_COMPILER}\",
  \"cxx_compiler_id\": \"${CMAKE_CXX_COMPILER_ID}\",
  \"cxx_compiler_version\": \"${CMAKE_CXX_COMPILER_VERSION}\",
  \"system_name\": \"${CMAKE_SYSTEM_NAME}\",
  \"system_processor\": \"${CMAKE_SYSTEM_PROCESSOR}\",
  \"build_type\": \"$<CONFIG>\"
}
")
  message(STATUS "Coverage tree: shewchuk_predicates with source-based coverage; "
    "${SHEWCHUK_LLVM_COV}, ${SHEWCHUK_LLVM_PROFDATA}")

  # The self-test of the script once more, on what this tree's compiler and
  # tools make of the made-up library of selftest/: the items must be those
  # that the committed output of another version of clang gives.
  if(Python3_FOUND)
    add_test(NAME coverage.gate_selftest_compiled COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/tools/test_coverage_gate.py" --compile "${PROJECT_BINARY_DIR}")
    set_tests_properties(coverage.gate_selftest_compiled PROPERTIES TIMEOUT 120)
  endif()
endif()
