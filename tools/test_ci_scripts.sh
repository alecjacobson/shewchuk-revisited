#!/bin/sh
# test_ci_scripts.sh <tools directory> <scratch directory> [<C++ compiler> [flags ...]]
#
# The scripts that the legs of .github/workflows/ci.yml run, on input whose
# answer is known. Registered as the test ci.scripts.
#
# tools/ci_show_tests.sh and tools/ci_test_counts.sh, on a made-up ctest run:
# a console output and a LastTest.log of five tests, written here in the form
# ctest writes them. The first must show what the matching tests printed and
# nothing else, under the verdict of the console output (a test that reported
# itself as skipped by its exit status is "Test Passed." in ctest's log), and
# must fail where a step of a CI leg that shows nothing, or shows the output
# of another run, has to fail. The second must count the verdicts, name what
# was skipped and why, and fail unless every test that a leg names ran and
# passed; for a leg that ran one part of the tests, every named test of that
# part, and unless every name is a test of the build.
#
# tools/ci_target.sh, if a compiler is given (one with a GCC-style command
# line): of "fma" and "no-fma" it accepts exactly one for the compiler at
# hand, it accepts the size of a pointer and the byte order that the compiler
# states and refuses another size and the other byte order, and it refuses a
# macro that is defined where the leg says that it is not.
#
# Exit status: 0 every check held, 1 one did not, 2 usage error.
set -u
if [ $# -lt 2 ] || [ ! -f "$1/ci_show_tests.sh" ]; then
  echo "usage: test_ci_scripts.sh <tools directory> <scratch directory> [<C++ compiler> [flags ...]]"
  exit 2
fi
tools=$1
script=$tools/ci_show_tests.sh
work=$2
shift 2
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

# renumber <console output>: its verdicts numbered as ctest numbers the
# tests of one run as they end, 1/n, 2/n, ..., in the order in which they
# stand. For the runs below that are made by taking tests away from the run
# of five: the scripts take a line for a verdict only if it is the next of
# that sequence.
renumber() {
  verdicts_kept=$(grep -c -E '^ *[0-9]+/[0-9]+ Test +#[0-9]+: ' "$1")
  awk -v total="$verdicts_kept" '
    /^ *[0-9]+\/[0-9]+ Test +#[0-9]+: / {
      sub(/^ *[0-9]+\/[0-9]+ /, "")
      printf " %d/%d %s\n", ++position, total, $0
      next
    }
    { print }
  ' "$1" > "$1.renumbered" && mv "$1.renumbered" "$1"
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
renumber "$run/ctest-console.log"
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
# Also where the block is that of a test that is not shown: the log is not
# that of a run that ended, whatever the step was asked to show of it. (The
# tests that are shown have their blocks in front of the cut, and nothing
# else fails this.)
check "a log that ends inside the block of a test that is not shown fails the step too" 1 "$run" '^a[.](one|two)$'
has "==== a.one: PASSED (1.50 sec)"
has "==== a.two: SKIPPED (0.01 sec)"
has "ci_show_tests.sh: the log ends inside the block of c.four"
has_not "ci_show_tests.sh: a.one has a verdict in the console output and no block in the log"

# A test that printed a line per case, 300,000 of them: its first 2,000
# lines are shown and the rest counted, and the script comes to an end (the
# first version collected the output of a test in one string before it
# printed it, and on the runners of the CI did not, for a failing test with
# megabytes of output: this test then runs into its time limit).
run=$work/long
write_run "$run"
awk '
  { print }
  /^the output of b[.]three$/ { for (i = 1; i <= 300000; i++) printf "WRONG SIGN in case %d of b.three\n", i }
' "$run/Testing/Temporary/LastTest.log" > "$run/log" && mv "$run/log" "$run/Testing/Temporary/LastTest.log"
check "a test with 300,000 lines of output is shown by its first 2,000, and the step ends" 1 "$run" '^b[.]'
has "==== b.three: FAILED (0.25 sec)"
has "the output of b.three"
has "WRONG SIGN in case 1 of b.three"
has "WRONG SIGN in case 1999 of b.three"
has_not "WRONG SIGN in case 2000 of b.three"
has "... and 298001 more lines: the whole output is in Testing/Temporary/LastTest.log"
check "and a test behind it in the log is shown whole" 0 "$run" '^c[.]'
has "the last line of c.four"

# The console output has what a failed test printed, behind its verdict
# (--output-on-failure). Here b.three printed lines that look like verdicts:
# one of another run (another number and another total), one with the total
# of this run and a number that is not the next, indented as a test that
# shows a log would print it, and one with the next number and another
# total. None of them is a verdict: a.two was skipped and a.one passed.
run=$work/output_like_verdicts
write_run "$run"
awk '
  { print }
  /^the output of b[.]three, as --output-on-failure prints it$/ {
    print " 2/9 Test  #2: a.two ............................   Passed    0.01 sec"
    print "    1/5 Test  #2: a.two ............................   Passed    0.01 sec"
    print " 4/9 Test  #1: a.one ............................***Failed    0.00 sec"
  }
' "$run/ctest-console.log" > "$run/console" && mv "$run/console" "$run/ctest-console.log"
check "lines of a failed test's output that look like verdicts are not taken for verdicts" 0 "$run" '^a[.](one|two)$'
has "==== a.one: PASSED (1.50 sec)"
has "==== a.two: SKIPPED (0.01 sec)"
has_not "==== a.two: PASSED (0.01 sec)"
has_not "==== a.one: FAILED (0.00 sec)"
has "ci_show_tests.sh: 3 lines of the console output look like a verdict and are not the next of the 5 of this run: they are output of a test, and no verdict was taken from them"
has "shown: 2 tests matching ^a[.](one|two)\$: 1 passed, 1 skipped, 0 with another verdict"
check "and the tests behind them in the run still have their verdicts" 0 "$run" '^c[.]'
has "==== c.four: PASSED (0.02 sec)"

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

# --- tools/ci_test_counts.sh ---------------------------------------------------
script=$tools/ci_test_counts.sh

check "counts: a run with a failed test fails the step" 1 "$work/lf" a.one
has "5 tests ran: 2 passed, 1 reported themselves as skipped, 2 have another verdict"
has "  b.three: Failed"
has "  a.very_long_name_that_leaves_ctest_no_room_for_its_dots: Timeout"

# The same run without the two tests that did not pass.
run=$work/green
write_run "$run"
grep -v -E 'b[.]three|very_long' "$run/ctest-console.log" > "$run/console" && mv "$run/console" "$run/ctest-console.log"
renumber "$run/ctest-console.log"
check "counts: every test passed or was skipped, and the test the leg names passed" 0 "$run" a.one
has "3 tests ran: 2 passed, 1 reported themselves as skipped, 0 have another verdict"
has "  a.two"
has "      SKIPPED: a.two has no way to do it here"
has "the 1 tests that this leg is there for all ran and passed"
sh "$script" "$run" > "$work/out" 2>&1
if [ $? -ne 0 ]; then
  echo "WRONG STATUS: a run of passed and skipped tests, with no test named, must pass"
  failures=$((failures + 1))
fi
sh "$script" "$run" a.one c.four > "$work/out" 2>&1
if [ $? -ne 0 ] || ! grep -q -x -F "the 2 tests that this leg is there for all ran and passed" "$work/out"; then
  echo "WRONG: two named tests that passed must pass"
  failures=$((failures + 1))
fi
sh "$script" "$run" a.one a.two > "$work/out" 2>&1
if [ $? -ne 1 ] || ! grep -q -x -F "REQUIRED of this leg and NOT PASSED: a.two: Skipped" "$work/out"; then
  echo "WRONG: a named test that was skipped must fail the step"
  sed 's/^/    /' "$work/out"
  failures=$((failures + 1))
else
  echo "as it must be (status 1): counts: a test that the leg names and that was skipped fails the step"
fi
sh "$script" "$run" a.one nosuch > "$work/out" 2>&1
if [ $? -ne 1 ] || ! grep -q -x -F "REQUIRED of this leg and NOT RUN: nosuch (no such test in the run)" "$work/out"; then
  echo "WRONG: a named test that is not in the run must fail the step"
  sed 's/^/    /' "$work/out"
  failures=$((failures + 1))
else
  echo "as it must be (status 1): counts: a test that the leg names and that is not in the run fails the step"
fi
# Lines that look like verdicts in what a test printed (as above, in a run
# whose tests all passed or were skipped, so that nothing else fails the
# step): the named test that was skipped is still a skipped one.
run=$work/green_output_like_verdicts
write_run "$run"
grep -v -E 'b[.]three|very_long' "$run/ctest-console.log" > "$run/console" && mv "$run/console" "$run/ctest-console.log"
renumber "$run/ctest-console.log"
awk '
  { print }
  /Test +#1: a[.]one / {
    print " 2/9 Test  #2: a.two ............................   Passed    0.01 sec"
    print "    1/3 Test  #2: a.two ............................   Passed    0.01 sec"
    print " 3/9 Test  #7: a.six ............................***Failed    0.00 sec"
  }
' "$run/ctest-console.log" > "$run/console" && mv "$run/console" "$run/ctest-console.log"
check "counts: lines of a test's output that look like verdicts are not counted" 0 "$run" a.one
has "3 tests ran: 2 passed, 1 reported themselves as skipped, 0 have another verdict"
has "3 lines of the console output look like a verdict and are not the next of the 3 of this run: they are output of a test, and no verdict was taken from them"
has "the 1 tests that this leg is there for all ran and passed"
sh "$script" "$run" a.one a.two > "$work/out" 2>&1
if [ $? -ne 1 ] || ! grep -q -x -F "REQUIRED of this leg and NOT PASSED: a.two: Skipped" "$work/out"; then
  echo "WRONG: a named test that was skipped must fail the step, also where a line of a test's output says that it passed"
  sed 's/^/    /' "$work/out"
  failures=$((failures + 1))
else
  echo "as it must be (status 1): counts: a named test that was skipped is not passed because a line of a test's output says so"
fi

run=$work/empty
write_run "$run"
: > "$run/ctest-console.log"
check "counts: a console output that names no test fails the step" 1 "$run" a.one
has "ci_test_counts.sh: the console output of the run names no test"
# Also for a leg that names no test: nothing ran, and that is no pass.
sh "$script" "$run" > "$work/out" 2>&1
if [ $? -ne 1 ] || ! grep -q -x -F "ci_test_counts.sh: the console output of the run names no test" "$work/out"; then
  echo "WRONG: a console output that names no test must fail the step, also where the leg names no test"
  sed 's/^/    /' "$work/out"
  failures=$((failures + 1))
else
  echo "as it must be (status 1): counts: a console output that names no test fails the step, also where the leg names no test"
fi
sh "$script" > "$work/out" 2>&1
if [ $? -ne 2 ]; then
  echo "WRONG STATUS: no argument must be a usage error"
  failures=$((failures + 1))
fi

# One part of the tests, `ctest -I 1,,3`: the tests number 1 and 4 of five.
# count_part <name> <expected status> <directory> <k>/<n> <names ...>
count_part() {
  part_name=$1
  part_status=$2
  part_run=$3
  shift 3
  sh "$script" "$part_run" --part "$@" > "$work/out" 2>&1
  status=$?
  if [ "$status" -eq "$part_status" ]; then
    echo "as it must be (status $status): $part_name"
  else
    echo "WRONG STATUS $status, expected $part_status: $part_name"
    sed 's/^/    /' "$work/out"
    failures=$((failures + 1))
  fi
}
run=$work/part
write_run "$run"
grep -E 'a[.]one|c[.]four' "$run/ctest-console.log" > "$run/console" && mv "$run/console" "$run/ctest-console.log"
renumber "$run/ctest-console.log"
cat > "$run/ctest-list.log" <<'LIST'
Test project /somewhere/build
  Test #1: a.one
  Test #2: a.two
  Test #3: b.three
  Test #4: c.four
  Test #5: a.very_long_name_that_leaves_ctest_no_room_for_its_dots

Total Tests: 5
LIST
count_part "counts: a part of the tests: the named tests of this part passed, the others are tests of the build" 0 "$run" 1/3 a.one a.two c.four
has "part 1 of 3 of the 5 tests of the build (the tests number 1, 4, 7, ...)"
has "2 tests ran: 2 passed, 0 reported themselves as skipped, 0 have another verdict"
has "of the 3 tests that these legs are there for, the 2 of this part all ran and passed; the other 1 are tests of the build and belong to the other parts"
count_part "counts: a part of the tests: a name that is no test of the build fails every part" 1 "$run" 1/3 a.one nosuch
has "REQUIRED of this leg and NOT A TEST of the build: nosuch"
count_part "counts: a part of the tests: a named test of this part that did not run fails it" 1 "$run" 2/3 a.one a.two
has "REQUIRED of this leg and NOT RUN: a.two (no such test in the run)"
cp "$run/ctest-list.log" "$work/lf/ctest-list.log"
count_part "counts: a part of the tests: a named test of this part that was skipped fails it" 1 "$work/lf" 2/3 a.one a.two
has "REQUIRED of this leg and NOT PASSED: a.two: Skipped"
rm "$work/lf/ctest-list.log"
count_part "counts: a part of the tests without the list of ctest -N fails the step" 1 "$work/lf" 2/3 a.one
count_part "counts: part 4 of 3 is a usage error" 2 "$run" 4/3 a.one
count_part "counts: a part that is no part is a usage error" 2 "$run" third a.one

# --- tools/ci_target.sh --------------------------------------------------------
if [ $# -ge 1 ]; then
  script=$tools/ci_target.sh
  sh "$script" fma "$@" > "$work/fma" 2>&1
  with_fma=$?
  sh "$script" no-fma "$@" > "$work/no-fma" 2>&1
  without_fma=$?
  if [ "$with_fma" -eq 0 ] && [ "$without_fma" -eq 1 ]; then
    kind=fma
  elif [ "$with_fma" -eq 1 ] && [ "$without_fma" -eq 0 ]; then
    kind=no-fma
  else
    kind=""
    echo "WRONG: of fma and no-fma, ci_target.sh must accept exactly one for $* (statuses $with_fma and $without_fma)"
    sed 's/^/    /' "$work/fma"
    failures=$((failures + 1))
  fi
  if [ -n "$kind" ]; then
    echo "as it must be: target: $* is accepted as $kind and refused as the other"
    sed 's/^/    /' "$work/$kind"
    pointer=$(sed -n 's/^#define __SIZEOF_POINTER__ //p' "$work/$kind" | head -n 1)
    order=$(sed -n 's/^#define __BYTE_ORDER__ //p' "$work/$kind" | head -n 1)
    if [ -z "$pointer" ] || [ -z "$order" ]; then
      echo "WRONG: ci_target.sh did not print the size of a pointer and the byte order"
      failures=$((failures + 1))
    else
      other_order=__ORDER_BIG_ENDIAN__
      [ "$order" = "$other_order" ] && other_order=__ORDER_LITTLE_ENDIAN__
      # target <expected status> <arguments of ci_target.sh behind fma|no-fma>
      target() {
        expected_status=$1
        shift
        sh "$script" "$kind" "$@" > "$work/out" 2>&1
        status=$?
        if [ "$status" -ne "$expected_status" ]; then
          echo "WRONG STATUS $status, expected $expected_status: ci_target.sh $kind $*"
          sed 's/^/    /' "$work/out"
          failures=$((failures + 1))
        fi
      }
      target 0 --expect "__SIZEOF_POINTER__=$pointer" --expect "__BYTE_ORDER__=$order" "$@"
      target 1 --expect "__SIZEOF_POINTER__=3" "$@"
      target 1 --expect "__SIZEOF_POINTER__=$pointer" --expect "__BYTE_ORDER__=$other_order" "$@"
      target 1 --expect-undefined __SIZEOF_POINTER__ "$@"
      target 0 --expect-undefined __SHEWCHUK_NO_SUCH_MACRO__ "$@"
      target 1 --expect "__SHEWCHUK_NO_SUCH_MACRO__=1" "$@"
      target 2 --expect "__SIZEOF_POINTER__" "$@"
      echo "as it must be: target: the size of a pointer ($pointer) and the byte order ($order) are accepted; another size, the other byte order, a macro that must not be defined and one that is not defined where it must be are refused"
    fi
  fi
else
  echo "tools/ci_target.sh: not checked (no compiler with a GCC-style command line was given)"
fi

if [ "$failures" -ne 0 ]; then
  echo "$failures check(s) of the scripts of the CI legs FAILED"
  exit 1
fi
echo "the scripts of the CI legs show, count and check what they must, and fail where they must"
