#!/bin/sh
# test_ci_show_tests.sh <tools/ci_show_tests.sh> <scratch directory>
#
# tools/ci_show_tests.sh on a made-up ctest run: a console output and a
# LastTest.log of five tests, written here in the form ctest writes them.
# The script must show what the matching tests printed and nothing else,
# under the verdict of the console output (a test that reported itself as
# skipped by its exit status is "Test Passed." in ctest's log), and must fail
# where a step of a CI leg that shows nothing, or shows the output of another
# run, has to fail. Registered as the test ci.show_tests.
#
# Exit status: 0 every check held, 1 one did not, 2 usage error.
set -u
if [ $# -ne 2 ] || [ ! -f "$1" ]; then
  echo "usage: test_ci_show_tests.sh <tools/ci_show_tests.sh> <scratch directory>"
  exit 2
fi
script=$1
work=$2
rm -rf "$work"
mkdir -p "$work"
failures=0

# write_run <directory> [crlf]: the two files of a run with five tests.
write_run() {
  mkdir -p "$1/Testing/Temporary"
  cat > "$1/ctest-console.log" <<'EOF'
Test project /somewhere/build
      Start  1: a.one
      Start  2: a.two
 1/5 Test  #2: a.two ............................***Skipped   0.01 sec
      Start  3: b.three
 2/5 Test  #1: a.one ............................   Passed    1.50 sec
      Start  4: c.four
 3/5 Test  #3: b.three ..........................***Failed    0.25 sec
the output of b.three, as --output-on-failure prints it
      Start  5: a.very_long_name_that_leaves_ctest_no_room_for_its_dots
 4/5 Test  #4: c.four ...........................   Passed    0.02 sec
 5/5 Test  #5: a.very_long_name_that_leaves_ctest_no_room_for_its_dots ...***Timeout 600.03 sec

60% tests passed, 2 tests failed out of 5
EOF
  cat > "$1/Testing/Temporary/LastTest.log" <<'EOF'
Start testing: Dec 05 10:00 UTC
----------------------------------------------------------
2/5 Testing: a.two
2/5 Test: a.two
Command: "/somewhere/build/tests/two"
Directory: /somewhere/build/tests
"a.two" start time: Dec 05 10:00 UTC
Output:
----------------------------------------------------------
SKIPPED: a.two has no way to do it here
<end of output>
Test time =   0.01 sec
----------------------------------------------------------
Test Passed.
"a.two" end time: Dec 05 10:00 UTC
"a.two" time elapsed: 00:00:00
----------------------------------------------------------

1/5 Testing: a.one
1/5 Test: a.one
Command: "/somewhere/build/tests/one" "quick"
Directory: /somewhere/build/tests
"a.one" start time: Dec 05 10:00 UTC
Output:
----------------------------------------------------------
table of a.one
  stage A   12,345
  value hash 0x0123456789abcdef

<end of output>
Test time =   1.50 sec
----------------------------------------------------------
Test Passed.
"a.one" end time: Dec 05 10:00 UTC
"a.one" time elapsed: 00:00:01
----------------------------------------------------------

3/5 Testing: b.three
3/5 Test: b.three
Command: "/somewhere/build/tests/three"
Directory: /somewhere/build/tests
"b.three" start time: Dec 05 10:00 UTC
Output:
----------------------------------------------------------
the output of b.three
<end of output>
Test time =   0.25 sec
----------------------------------------------------------
Test Failed.
"b.three" end time: Dec 05 10:00 UTC
"b.three" time elapsed: 00:00:00
----------------------------------------------------------

4/5 Testing: c.four
4/5 Test: c.four
Command: "/somewhere/build/tests/four"
Directory: /somewhere/build/tests
"c.four" start time: Dec 05 10:00 UTC
Output:
----------------------------------------------------------
c.four prints lines that look like the log's own:
9/9 Test: a.one
Output:
----------------------------------------------------------
 7/9 Test  #7: a.one ............................***Failed    0.00 sec
the last line of c.four
<end of output>
Test time =   0.02 sec
----------------------------------------------------------
Test Passed.
"c.four" end time: Dec 05 10:00 UTC
"c.four" time elapsed: 00:00:00
----------------------------------------------------------

5/5 Testing: a.very_long_name_that_leaves_ctest_no_room_for_its_dots
5/5 Test: a.very_long_name_that_leaves_ctest_no_room_for_its_dots
Command: "/somewhere/build/tests/five"
Directory: /somewhere/build/tests
"a.very_long_name_that_leaves_ctest_no_room_for_its_dots" start time: Dec 05 10:00 UTC
Output:
----------------------------------------------------------
it never ends
<end of output>
Test time = 600.03 sec
----------------------------------------------------------
Test Failed.
"a.very_long_name_that_leaves_ctest_no_room_for_its_dots" end time: Dec 05 10:10 UTC
"a.very_long_name_that_leaves_ctest_no_room_for_its_dots" time elapsed: 00:10:00
----------------------------------------------------------

End testing: Dec 05 10:10 UTC
EOF
  if [ "${2:-}" = "crlf" ]; then
    for file in "$1/ctest-console.log" "$1/Testing/Temporary/LastTest.log"; do
      awk '{ printf "%s\r\n", $0 }' "$file" > "$file.crlf" && mv "$file.crlf" "$file"
    done
  fi
}

# check <name> <expected status> <directory> <expression>: runs the script,
# leaves its output in $work/out.
check() {
  sh "$script" "$3" "$4" > "$work/out" 2>&1
  status=$?
  if [ "$status" -eq "$2" ]; then
    echo "as it must be (status $status): $1"
  else
    echo "WRONG STATUS $status, expected $2: $1"
    sed 's/^/    /' "$work/out"
    failures=$((failures + 1))
  fi
}
# has <text>, has_not <text>: a line of the last output is exactly the text.
has() {
  if ! grep -q -x -F -- "$1" "$work/out"; then
    echo "  MISSING in the output: $1"
    sed 's/^/    /' "$work/out"
    failures=$((failures + 1))
  fi
}
has_not() {
  if grep -q -x -F -- "$1" "$work/out"; then
    echo "  MUST NOT BE in the output: $1"
    failures=$((failures + 1))
  fi
}

for endings in lf crlf; do
  run=$work/$endings
  write_run "$run" "$endings"

  check "$endings: a passed and a skipped test are shown, each under its own verdict" 0 "$run" '^a[.](one|two)$'
  has "==== a.one: PASSED (1.50 sec)"
  has "table of a.one"
  has "  value hash 0x0123456789abcdef"
  has "==== a.two: SKIPPED (0.01 sec)"
  has "SKIPPED: a.two has no way to do it here"
  has "shown: 2 tests matching ^a[.](one|two)\$: 1 passed, 1 skipped, 0 with another verdict"
  has_not "==== a.two: PASSED (0.01 sec)"
  has_not "the output of b.three"
  has_not "Test Passed."
  has_not "the last line of c.four"

  check "$endings: output that looks like the log's own lines is shown as output, whole" 0 "$run" '^c[.]'
  has "==== c.four: PASSED (0.02 sec)"
  has "9/9 Test: a.one"
  has "Output:"
  has "the last line of c.four"
  has_not "table of a.one"
  has_not "==== a.one: FAILED (0.00 sec)"
  has "shown: 1 tests matching ^c[.]: 1 passed, 0 skipped, 0 with another verdict"

  check "$endings: a failed test is shown, and the step fails" 1 "$run" '^b[.]three$'
  has "==== b.three: FAILED (0.25 sec)"
  has "the output of b.three"
  has "shown: 1 tests matching ^b[.]three\$: 0 passed, 0 skipped, 1 with another verdict"

  check "$endings: a test that ran into its time limit fails the step, with a long name" 1 "$run" 'very_long'
  has "==== a.very_long_name_that_leaves_ctest_no_room_for_its_dots: TIMEOUT (600.03 sec)"
  has "it never ends"

  check "$endings: an expression that matches no test fails the step" 1 "$run" '^nosuch$'
  has "ci_show_tests.sh: no test of the run matches: nothing was shown"
done

run=$work/other_console
write_run "$run"
grep -v 'a[.]one' "$run/ctest-console.log" > "$run/console" && mv "$run/console" "$run/ctest-console.log"
check "a block without a verdict (the console output of another run) fails the step" 1 "$run" '^a[.](one|two)$'
has "ci_show_tests.sh: a.one has a block in the log and no verdict in the console output"

run=$work/other_log
write_run "$run"
awk '/^1\/5 Testing: a[.]one$/ { skip = 1 } /^3\/5 Testing: / { skip = 0 } !skip' \
  "$run/Testing/Temporary/LastTest.log" > "$run/log" && mv "$run/log" "$run/Testing/Temporary/LastTest.log"
check "a verdict without a block (the log of another run) fails the step" 1 "$run" '^a[.](one|two)$'
has "ci_show_tests.sh: a.one has a verdict in the console output and no block in the log"

run=$work/cut_off
write_run "$run"
awk '/^the last line of c[.]four$/ { exit } { print }' \
  "$run/Testing/Temporary/LastTest.log" > "$run/log" && mv "$run/log" "$run/Testing/Temporary/LastTest.log"
check "a log that ends inside a block fails the step" 1 "$run" '^c[.]'
has "ci_show_tests.sh: the log ends inside the block of c.four"

run=$work/no_log
write_run "$run"
rm "$run/Testing/Temporary/LastTest.log"
check "a run without ctest's log fails the step" 1 "$run" '^a[.]'

run=$work/no_console
write_run "$run"
rm "$run/ctest-console.log"
check "a run without the console output fails the step" 1 "$run" '^a[.]'

check "an empty expression is a usage error" 2 "$work/lf" ""
sh "$script" "$work/lf" > "$work/out" 2>&1
if [ $? -ne 2 ]; then
  echo "WRONG STATUS: one argument must be a usage error"
  failures=$((failures + 1))
fi

if [ "$failures" -ne 0 ]; then
  echo "$failures check(s) of tools/ci_show_tests.sh FAILED"
  exit 1
fi
echo "tools/ci_show_tests.sh shows the matching tests of a run under their verdicts, and fails where it must"
