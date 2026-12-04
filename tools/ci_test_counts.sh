#!/bin/sh
# ci_test_counts.sh <build directory> [<name of a test that must have passed> ...]
#
# Says how many tests the ctest run of a CI leg ran and with which verdicts,
# names every test that reported itself as skipped, with the lines of its
# output that say why, and fails unless each of the tests named on the
# command line PASSED. No test is run.
#
# For the legs that build for a target the test suite was not written on (a
# cross compiler and an emulator, WebAssembly, another compiler driver):
# there a test that cannot run reports itself as skipped, ctest is satisfied
# with any number of those, and a leg in which the tests that matter were all
# skipped would be green and worth nothing. So such a leg names the tests it
# is there for, and this script requires of each: it ran, and it passed.
#
# What is read, as tools/ci_show_tests.sh reads it:
#   <build directory>/ctest-console.log            the verdicts (ctest's -O)
#   <build directory>/Testing/Temporary/LastTest.log   what the tests printed
#
# Exit status: 0 if every named test passed and no test of the run has a
# verdict other than passed or skipped; 1 otherwise, also if the run has no
# test or a file is missing; 2 usage error.
set -u
if [ $# -lt 1 ]; then
  echo "usage: ci_test_counts.sh <build directory> [<name of a test that must have passed> ...]"
  exit 2
fi
build=$1
shift
log=$build/Testing/Temporary/LastTest.log
console=$build/ctest-console.log
for file in "$log" "$console"; do
  if [ ! -f "$file" ]; then
    echo "ci_test_counts.sh: no file $file: ctest has not run in $build with -O $console,"
    echo "or it was stopped before it finished (it writes LastTest.log when it ends)"
    exit 1
  fi
done

REQUIRED_TESTS="$*" awk '
  BEGIN {
    required_count = split(ENVIRON["REQUIRED_TESTS"], required, " ")
    state = "none"
  }
  { sub(/\r$/, "") }

  # --- the console output: " 12/163 Test  #14: name .....   Passed    1.23 sec"
  FILENAME == ARGV[1] {
    if ($0 !~ /^ *[0-9]+\/[0-9]+ Test +#[0-9]+: /) next
    line = $0
    sub(/^ *[0-9]+\/[0-9]+ Test +#[0-9]+: /, "", line)
    name = line
    sub(/ .*$/, "", name)
    rest = substr(line, length(name) + 1)
    sub(/^ *\.* */, "", rest)
    if (match(rest, / +[0-9.]+ sec *$/)) rest = substr(rest, 1, RSTART - 1)
    sub(/^\*\*\*/, "", rest)
    if (!(name in verdict)) order[++tests] = name
    verdict[name] = rest
    next
  }

  # --- the log: of every block, the lines that say why a test was skipped
  state == "none" && /^[0-9]+\/[0-9]+ Test: / {
    current = $0
    sub(/^[0-9]+\/[0-9]+ Test: /, "", current)
    state = "header"
    next
  }
  state == "header" {
    if ($0 == "Output:") state = "rule"
    next
  }
  state == "rule" { state = "output"; next }
  state == "output" {
    if ($0 == "<end of output>") { state = "none"; next }
    if ($0 ~ /SKIPPED/) why[current] = why[current] "      " $0 "\n"
    next
  }

  END {
    passed = 0; skipped = 0; other = 0
    for (i = 1; i <= tests; i++) {
      name = order[i]
      if (verdict[name] == "Passed") passed++
      else if (verdict[name] == "Skipped") skipped++
      else other++
    }
    printf "%d tests ran: %d passed, %d reported themselves as skipped, %d have another verdict\n", \
      tests, passed, skipped, other
    failed = 0
    if (tests == 0) {
      print "ci_test_counts.sh: the console output of the run names no test"
      failed = 1
    }
    if (other > 0) {
      print "not passed and not skipped:"
      for (i = 1; i <= tests; i++) {
        name = order[i]
        if (verdict[name] != "Passed" && verdict[name] != "Skipped") {
          print "  " name ": " verdict[name]
        }
      }
      failed = 1
    }
    if (skipped > 0) {
      print "skipped, with what each says about it:"
      for (i = 1; i <= tests; i++) {
        name = order[i]
        if (verdict[name] != "Skipped") continue
        print "  " name
        printf "%s", (name in why) ? why[name] : "      (its output has no line with SKIPPED)\n"
      }
    }
    if (required_count > 0) {
      missing = 0
      for (i = 1; i <= required_count; i++) {
        name = required[i]
        if (!(name in verdict)) {
          print "REQUIRED of this leg and NOT RUN: " name " (no such test in the run)"
          missing++
        } else if (verdict[name] != "Passed") {
          print "REQUIRED of this leg and NOT PASSED: " name ": " verdict[name]
          missing++
        }
      }
      if (missing > 0) {
        failed = 1
      } else {
        printf "the %d tests that this leg is there for all ran and passed\n", required_count
      }
    }
    exit failed
  }
' "$console" "$log"
