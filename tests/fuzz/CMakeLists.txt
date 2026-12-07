# The fuzz target, its seed corpus and the test that replays the seeds
# (docs/testing.md, "Fuzzing"). A block of its own: it adds targets and tests
# and changes nothing of the builds above, unless SHEWCHUK_BUILD_FUZZER is ON.
#
#   fuzz_replay       a plain program, built by every compiler: runs fuzz
#                     inputs through the property of the fuzz target
#     fuzz.seed_corpus                 every checked-in seed (corpus/) holds
#                                      the property, and the seeds take every
#                                      route of every predicate
#     negative_control.fuzz_property   the value half of the property IS
#                                      violated by the 1996 code on the seeds
#   fuzz_predicates   the libFuzzer target; only with -DSHEWCHUK_BUILD_FUZZER=ON

# What the fuzzer and the plain driver share: the mapping from bytes to a
# call, and the property.
add_library(shewchuk_fuzz_support STATIC fuzz_case.cpp fuzz_property.cpp)
target_include_directories(shewchuk_fuzz_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(shewchuk_fuzz_support PUBLIC shewchuk_test_support)

add_executable(fuzz_replay fuzz_replay.cpp)
target_link_libraries(fuzz_replay PRIVATE shewchuk_fuzz_support)
if(MSVC)
  # The reference's insphereexact() alone needs about 180 KB of stack.
  target_link_options(fuzz_replay PRIVATE /STACK:8388608)
endif()

set(fuzz_seed_corpus "${CMAKE_CURRENT_SOURCE_DIR}/corpus")
shewchuk_add_test(fuzz.seed_corpus fuzz_replay --seeds "${fuzz_seed_corpus}")
shewchuk_add_test(negative_control.fuzz_property
  fuzz_replay --subject reference --expect-violations "${fuzz_seed_corpus}")

# The script that plants defects and times the fuzzer on them
# (tools/fuzz_planted.py): what it refuses as a work directory, that the six
# error bounds it must find a seed for are mutants of tools/mutants.json, and
# what it counts as a seed that shows a defect. (That the mutants apply to the
# source is the test mutation.harness.) It builds nothing and runs no fuzzer;
# that is the workflow "Fuzz, planted defects". The script needs git and a
# POSIX system, and so does this test.
find_package(Python3 COMPONENTS Interpreter)
find_package(Git QUIET)
if(Python3_FOUND AND Git_FOUND AND NOT WIN32)
  add_test(NAME fuzz.planted_tool COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/test_fuzz_planted.py")
  set_tests_properties(fuzz.planted_tool PROPERTIES TIMEOUT 120)
endif()

if(SHEWCHUK_BUILD_FUZZER)
  # The engine is libFuzzer, which comes with clang (not with Apple's).
  if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR MSVC)
    message(FATAL_ERROR "SHEWCHUK_BUILD_FUZZER needs clang with libFuzzer (LLVM's clang; "
      "Apple clang has no libFuzzer runtime); the C++ compiler is ${CMAKE_CXX_COMPILER_ID}")
  endif()
  include(CheckCXXSourceCompiles)
  set(CMAKE_REQUIRED_FLAGS "-fsanitize=fuzzer")
  set(CMAKE_REQUIRED_LINK_OPTIONS "-fsanitize=fuzzer")
  check_cxx_source_compiles([[
    #include <cstddef>
    #include <cstdint>
    extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t*, std::size_t) { return 0; }
  ]] SHEWCHUK_HAVE_LIBFUZZER)
  unset(CMAKE_REQUIRED_FLAGS)
  unset(CMAKE_REQUIRED_LINK_OPTIONS)
  if(NOT SHEWCHUK_HAVE_LIBFUZZER)
    message(FATAL_ERROR "SHEWCHUK_BUILD_FUZZER: ${CMAKE_CXX_COMPILER} cannot link a program "
      "with -fsanitize=fuzzer (on Debian and Ubuntu the runtime is the package "
      "libclang-rt-<version>-dev)")
  endif()

  # Code coverage is collected where the engine is to look for new behaviour:
  # in the three builds of the library that the property calls, and in the
  # mapping from bytes to a call (which is what lets the engine's own
  # byte-level mutators find the format). The oracle, the generators and the
  # property itself are not instrumented: an input that takes a new path
  # through the big-integer arithmetic of the oracle is not a new behaviour of
  # the library.
  #
  # Without the tracing of comparisons, which that flag also turns on: a call
  # into the engine at every comparison, the limb loops included, from which
  # the engine guesses magic numbers for its own byte-level mutators. The
  # mutator of this target makes no use of it, and with it the target ran at a
  # third of the speed (709 against 2133 executions per second in a
  # 30-second run on the development machine).
  set(fuzz_coverage_flags -fsanitize=fuzzer-no-link -fno-sanitize-coverage=trace-cmp)
  foreach(target shewchuk_predicates shewchuk_predicates_hooked shewchuk_predicates_portable)
    target_compile_options(${target} PRIVATE ${fuzz_coverage_flags})
  endforeach()
  set_source_files_properties(fuzz_case.cpp PROPERTIES COMPILE_OPTIONS "${fuzz_coverage_flags}")
  # Every program of this build tree links those builds, and with them the
  # coverage callbacks: the sanitizer runtime that defines them comes with
  # this link option.
  target_link_options(shewchuk_sanitize INTERFACE -fsanitize=fuzzer-no-link)

  add_executable(fuzz_predicates fuzz_predicates.cpp)
  target_link_libraries(fuzz_predicates PRIVATE shewchuk_fuzz_support)
  target_link_options(fuzz_predicates PRIVATE -fsanitize=fuzzer)
  if(SHEWCHUK_SANITIZE)
    message(STATUS "Fuzz target fuzz_predicates: libFuzzer with ${SHEWCHUK_SANITIZE}")
  else()
    message(STATUS "Fuzz target fuzz_predicates: libFuzzer without sanitizers")
  endif()
endif()
