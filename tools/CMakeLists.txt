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
endif()
