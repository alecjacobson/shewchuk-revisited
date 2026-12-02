#!/bin/sh
# check_ci_all_legs.sh <workflow file>
#
# The job `all-legs` of the workflow must need every other job of the file.
# It is the one status check that says whether every leg succeeded, and a job
# that is missing from its `needs` could fail without that check failing.
# The first step of `all-legs` runs this script on .github/workflows/ci.yml.
#
# The file is read as text, not parsed as YAML, so one layout is accepted
# and every other one fails the check:
#   - the jobs are the keys with two spaces of indentation under `jobs:`,
#     each written `  name:` with nothing behind the colon but a comment;
#   - the `needs` of all-legs is one line, `    needs: [a, b, c]`.
# A line at the level of the job keys that is not of that form (a quoted
# key, a key with a value on its line) fails the check: it is never skipped.
#
# Exit status: 0 the two lists are equal, 1 they are not or the file was not
# understood, 2 usage error.
set -u
if [ $# -ne 1 ] || [ ! -f "$1" ]; then
  echo "usage: check_ci_all_legs.sh <workflow file>"
  exit 2
fi
workflow=$1

# The lines with exactly two spaces of indentation inside `jobs:`, without
# comment lines.
level=$(awk '
  /^jobs:/ { in_jobs = 1; next }
  /^[^ #]/ { in_jobs = 0 }
  in_jobs && /^  [^ #]/ { print }' "$workflow")

unreadable=$(printf '%s\n' "$level" | grep -Ev '^  [A-Za-z0-9_-]+:[[:space:]]*(#.*)?$')
if [ -n "$unreadable" ]; then
  echo "lines at the level of the job keys that this check cannot read:"
  printf '%s\n' "$unreadable"
  exit 1
fi

jobs=$(printf '%s\n' "$level" | sed -E 's/^  ([A-Za-z0-9_-]+):.*$/\1/' |
  grep -v '^all-legs$' | sort | tr '\n' ' ')
needs=$(sed -n '/^  all-legs:/,$p' "$workflow" | grep -E '^    needs:' | head -n 1 |
  sed -n -E 's/^    needs:[[:space:]]*\[([^]]*)\][[:space:]]*(#.*)?$/\1/p' |
  tr ',' '\n' | tr -d ' \t' | grep -v '^$' | sort | tr '\n' ' ')

echo "jobs of the workflow: $jobs"
echo "needs of all-legs:    $needs"
if [ -z "$jobs" ] || [ "$jobs" != "$needs" ]; then
  echo "all-legs does not need exactly the other jobs of $workflow"
  exit 1
fi
echo "all-legs needs every other job of $workflow"
