#!/bin/sh
# ci_show_tests.sh <build directory> <extended regular expression>
#
# Prints what the tests whose names match the expression printed in the ctest
# run that the CI leg has made already, each under its name and its verdict.
# No test is run. A leg of .github/workflows/ci.yml runs every test once,
#
#   ctest --test-dir build ... -O <build directory>/ctest-console.log
#
# and the steps behind it show the tables, hashes and counts of some of the
# tests with this script. (They used to run those tests a second time with
# --verbose: in a Debug build that was more than half of the leg.)
#
# What is read:
#   <build directory>/Testing/Temporary/LastTest.log
#       ctest's own log of its last run: for every test, passed or not, a
#       block with all it printed. The verdict of that block is not used: it
#       says "Test Passed." for a test that reported itself as skipped by its
#       exit status.
#   <build directory>/ctest-console.log
#       what ctest printed in that run (its option -O): one line per test
#       with the verdict, "Passed", "***Skipped", "***Failed", ...
#       That file also has what the failed tests printed
#       (--output-on-failure), and a test can print lines of that form (one
#       that runs ctest itself, or shows such a log). ctest numbers its
#       verdicts as the tests end, "1/163", "2/163", ...: a line is taken
#       for a verdict only if it is the next of that sequence, with the
#       total of the first one. Any other is counted and said to be output.
#
# The tests are shown in the order of the log, which is the order in which
# they ended, and every line is printed as it is read: nothing is kept in
# memory but the verdicts. Of a test that printed more than 2,000 lines the
# first 2,000 are shown and the rest counted (a test that fails can print a
# line per case: with megabytes of that, the first version of this script,
# which collected each test's output before printing it, did not come to an
# end). The whole output of every test stays in ctest's log, and that of a
# failed test is in the step "Test" of the leg.
#
# Exit status: 0 if every matching test passed or was skipped; 1 if one of
# them has another verdict, if no test matches, if a matching test has a
# verdict and no block or a block and no verdict (the two files are not of
# one run), or if a file is missing; 2 usage error. A step of a leg that
# shows nothing is a failure, never a pass.
set -u
if [ $# -ne 2 ] || [ -z "$2" ]; then
  echo "usage: ci_show_tests.sh <build directory> <extended regular expression>"
  exit 2
fi
build=$1
wanted=$2
log=$build/Testing/Temporary/LastTest.log
console=$build/ctest-console.log
for file in "$log" "$console"; do
  if [ ! -f "$file" ]; then
    echo "ci_show_tests.sh: no file $file: ctest has not run in $build with -O $console,"
    echo "or it was stopped before it finished (it writes LastTest.log when it ends)"
    exit 1
  fi
done

# One awk program over both files: the console output first (the verdicts),
# then the log (the blocks). The expression goes in through the environment:
# an assignment on awk's command line would process escapes in it.
SHOWN_TESTS=$wanted awk '
  BEGIN { wanted = ENVIRON["SHOWN_TESTS"]; state = "none"; most = 2000; failed = 0 }
  { sub(/\r$/, "") }

  # --- the console output: " 12/163 Test  #14: name .....   Passed    1.23 sec"
  FILENAME == ARGV[1] {
    if ($0 !~ /^ *[0-9]+\/[0-9]+ Test +#[0-9]+: /) next
    # The next verdict of the run, or a line of a test that looks like one.
    line = $0
    sub(/^ */, "", line)
    position = line
    sub(/\/.*$/, "", position)
    total = line
    sub(/^[0-9]+\//, "", total)
    sub(/ .*$/, "", total)
    if (verdicts == 0) run_total = total + 0
    if (position + 0 != verdicts + 1 || total + 0 != run_total) { not_verdicts++; next }
    verdicts++
    sub(/^[0-9]+\/[0-9]+ Test +#[0-9]+: /, "", line)
    name = line
    sub(/ .*$/, "", name)
    if (name !~ wanted) next
    rest = substr(line, length(name) + 1)
    sub(/^ *\.* */, "", rest)
    seconds = "?"
    if (match(rest, / +[0-9.]+ sec *$/)) {
      seconds = substr(rest, RSTART)
      gsub(/ |sec/, "", seconds)
      rest = substr(rest, 1, RSTART - 1)
    }
    sub(/^\*\*\*/, "", rest)
    if (!(name in verdict)) tests++
    verdict[name] = rest
    time[name] = seconds
    next
  }

  # --- the log: a block per test. Every block is followed to its end, also
  # that of a test that is not shown: a line of its output that looks like
  # the first line of a block must not be taken for one.
  state == "none" && /^[0-9]+\/[0-9]+ Test: / {
    current = $0
    sub(/^[0-9]+\/[0-9]+ Test: /, "", current)
    shown = (current ~ wanted)
    state = "header"
    next
  }
  state == "header" {
    if ($0 != "Output:") next
    state = "rule"
    if (!shown) next
    if (current in verdict) {
      printf "==== %s: %s (%s sec)\n", current, toupper(verdict[current]), time[current]
    } else {
      printf "==== %s: its verdict is not in the console output\n", current
      print "ci_show_tests.sh: " current " has a block in the log and no verdict in the console output"
      failed = 1
    }
    lines = 0
    next
  }
  state == "rule" { state = "output"; next }       # the line of dashes
  state == "output" {
    if ($0 == "<end of output>") {
      state = "none"
      if (shown) {
        if (lines > most) {
          printf "... and %d more lines: the whole output is in Testing/Temporary/LastTest.log\n", \
            lines - most
        }
        print ""
        block[current] = 1
      }
      next
    }
    if (shown && ++lines <= most) print
    next
  }

  END {
    passed = 0; skipped = 0; other = 0
    for (name in verdict) {
      if (!(name in block)) {
        print "ci_show_tests.sh: " name " has a verdict in the console output and no block in the log"
        failed = 1
      }
      if (verdict[name] == "Passed") passed++
      else if (verdict[name] == "Skipped") skipped++
      else other++
    }
    if (state != "none") {
      print "ci_show_tests.sh: the log ends inside the block of " current
      failed = 1
    }
    if (not_verdicts > 0) {
      printf "ci_show_tests.sh: %d lines of the console output look like a verdict and are not the next of the %d of this run: they are output of a test, and no verdict was taken from them\n", \
        not_verdicts, run_total
    }
    printf "shown: %d tests matching %s: %d passed, %d skipped, %d with another verdict\n", \
      tests, wanted, passed, skipped, other
    if (tests == 0) {
      print "ci_show_tests.sh: no test of the run matches: nothing was shown"
      failed = 1
    }
    if (other > 0) failed = 1
    exit failed
  }
' "$console" "$log"
