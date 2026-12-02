# cmake -DSH=<sh> -DSCRIPT=<tools/check_ci_all_legs.sh> -DWORKFLOW=<ci.yml>
#       [-DWORK_DIR=<scratch directory>] -P CheckCiAllLegs.cmake
#
# The aggregate job of the CI workflow, all-legs, is the one status check
# meant to gate merging, and it is only as good as its `needs` list:
# tools/check_ci_all_legs.sh compares that list with the jobs of the file.
#
# Without WORK_DIR: runs the script on the workflow, which must pass.
#
# With WORK_DIR, the negative control: writes copies of the workflow, each
# with one defect, and fails unless the script rejects every one of them (and
# accepts one harmless variation). A defect that cannot be applied to the
# workflow as it is now fails too, so that this list follows the file.

function(run_check file result_variable output_variable)
  execute_process(COMMAND "${SH}" "${SCRIPT}" "${file}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
  set(${result_variable} "${result}" PARENT_SCOPE)
  set(${output_variable} "${output}${errors}" PARENT_SCOPE)
endfunction()

if(NOT WORK_DIR)
  run_check("${WORKFLOW}" result output)
  message(STATUS "${output}")
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "all-legs does not need every other job of ${WORKFLOW}")
  endif()
  return()
endif()

file(READ "${WORKFLOW}" original)
set(new_job "  newleg:\n    runs-on: ubuntu-latest\n    steps:\n      - run: true\n")
set(all_legs_key "\n  all-legs:\n")
set(needs_start "\n    needs: [")

# Each defect: a name, what to find in the workflow, and what to put there.
set(names "")
function(defect name find replace)
  set(names ${names} "${name}" PARENT_SCOPE)
  set(find_${name} "${find}" PARENT_SCOPE)
  set(replace_${name} "${replace}" PARENT_SCOPE)
endfunction()
defect(job_not_needed "${all_legs_key}" "\n${new_job}${all_legs_key}")
defect(job_not_needed_with_a_comment_behind_its_key "${all_legs_key}"
  "\n  newleg:  # a comment\n    runs-on: ubuntu-latest\n    steps:\n      - run: true\n${all_legs_key}")
defect(job_with_a_quoted_key "${all_legs_key}"
  "\n  \"newleg\":\n    runs-on: ubuntu-latest\n    steps:\n      - run: true\n${all_legs_key}")
defect(needed_job_removed "${needs_start}linux, " "${needs_start}")
defect(needs_names_no_job "${needs_start}" "${needs_start}nosuch, ")
defect(needs_as_a_block_list "${needs_start}" "\n    needs:\n      - linux\n    unused: [")

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(failures 0)

foreach(name IN LISTS names)
  string(FIND "${original}" "${find_${name}}" position)
  if(position EQUAL -1)
    message(SEND_ERROR "${name}: the defect cannot be applied, the workflow has no line like it")
    math(EXPR failures "${failures} + 1")
    continue()
  endif()
  string(REPLACE "${find_${name}}" "${replace_${name}}" broken "${original}")
  file(WRITE "${WORK_DIR}/${name}.yml" "${broken}")
  run_check("${WORK_DIR}/${name}.yml" result output)
  if(result EQUAL 1)
    message(STATUS "rejected, as it must be: ${name}")
  else()
    message(STATUS "NOT REJECTED (status ${result}): ${name}")
    message(SEND_ERROR "${name}: the check accepted a workflow with this defect:\n${output}")
    math(EXPR failures "${failures} + 1")
  endif()
endforeach()

# A job added behind all-legs and not needed.
file(WRITE "${WORK_DIR}/job_behind_all_legs.yml" "${original}\n${new_job}")
run_check("${WORK_DIR}/job_behind_all_legs.yml" result output)
if(result EQUAL 1)
  message(STATUS "rejected, as it must be: job_behind_all_legs")
else()
  message(STATUS "NOT REJECTED (status ${result}): job_behind_all_legs")
  message(SEND_ERROR "job_behind_all_legs: the check accepted a workflow with this defect:\n${output}")
  math(EXPR failures "${failures} + 1")
endif()

# Not a defect: a new job that all-legs needs, with a comment behind its key.
string(REPLACE "${all_legs_key}"
  "\n  newleg:  # a comment\n    runs-on: ubuntu-latest\n    steps:\n      - run: true\n${all_legs_key}"
  extended "${original}")
string(REPLACE "${needs_start}" "${needs_start}newleg, " extended "${extended}")
file(WRITE "${WORK_DIR}/job_needed.yml" "${extended}")
run_check("${WORK_DIR}/job_needed.yml" result output)
if(result EQUAL 0)
  message(STATUS "accepted, as it must be: job_needed (a new job, and all-legs needs it)")
else()
  message(STATUS "REJECTED: job_needed")
  message(SEND_ERROR "the check rejected a workflow whose new job all-legs needs:\n${output}")
  math(EXPR failures "${failures} + 1")
endif()

if(failures EQUAL 0)
  message(STATUS "the check of all-legs rejects a workflow in which a job is not needed")
endif()
