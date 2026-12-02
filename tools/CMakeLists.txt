# Build-time tool that derives the stage-instrumented reference copy.
add_executable(instrument_stages instrument_stages.cpp)

# The published mutation table (docs/mutation.md) is what tools/mutation.py
# makes of the committed results, and both name exactly the mutants of
# tools/mutants.json. Running the mutants is not a test: that is the workflow
# "Mutation" (.github/workflows/mutation.yml).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME mutation.table COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/mutation.py" report --check)
  set_tests_properties(mutation.table PROPERTIES TIMEOUT 60)

  # The harness itself: what it refuses as a work directory, what it makes of
  # a test run that was cut off, which results it accepts. It builds nothing
  # of the project and runs no mutant: its test runs are runs of this ctest
  # over a few tests of its own. Running mutants needs git and a POSIX
  # system, and so does this test.
  find_package(Git QUIET)
  if(Git_FOUND AND NOT WIN32)
    add_test(NAME mutation.harness COMMAND "${Python3_EXECUTABLE}"
      "${PROJECT_SOURCE_DIR}/tools/test_mutation.py")
    set_tests_properties(mutation.harness PROPERTIES TIMEOUT 300
      ENVIRONMENT "MUTATION_TEST_CTEST=${CMAKE_CTEST_COMMAND}")
  endif()
endif()
