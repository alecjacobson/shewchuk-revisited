#!/bin/sh
# ci_test_counts.sh <build directory> [--part <k>/<n>]
#                   [<name of a test that must have passed> ...]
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
# --part <k>/<n>: the leg ran one part of the tests, `ctest -I <k>,,<n>`,
# which is the tests number k, k + n, k + 2n, ... of the build (an emulated
# target takes several legs for the suite). Then the script requires of a
# named test that it IS a test of the build, by the list that the leg wrote
# with `ctest -N`, and, if its number is one of this part, that it ran here
# and passed. So the legs of the n parts, each with the same names, require
# every named test once; and a name that is no test of the build fails all
# of them.
#
# What is read, as tools/ci_show_tests.sh reads it (a line of the console
# output is a verdict only if it is the next of the run's sequence, "1/163",
# "2/163", ...: a failed test's output is in that file too, and may have
# lines of the same form):
#   <build directory>/ctest-console.log            the verdicts (ctest's -O)
#   <build directory>/Testing/Temporary/LastTest.log   what the tests printed
# and with --part:
#   <build directory>/ctest-list.log               `ctest -N`: every test of
#                                                  the build, with its number
#
# Exit status: 0 if every named test (of this part) passed and no test of
# the run has a verdict other than passed or skipped; 1 otherwise, also if
# the run has no test or a file is missing; 2 usage error.
set -u
usage() {
  echo "usage: ci_test_counts.sh <build directory> [--part <k>/<n>] [<name of a test that must have passed> ...]"
  exit 2
}
[ $# -ge 1 ] || usage
build=$1
shift
part=0
parts=0
if [ $# -ge 1 ] && [ "$1" = "--part" ]; then
  [ $# -ge 2 ] || usage
  case "$2" in
    [1-9]/[1-9]) ;;
    *) usage ;;
  esac
  part=${2%%/*}
  parts=${2##*/}
  [ "$part" -le "$parts" ] || usage
  shift 2
fi
log=$build/Testing/Temporary/LastTest.log
console=$build/ctest-console.log
list=$build/ctest-list.log
for file in "$log" "$console"; do
  if [ ! -f "$file" ]; then
    echo "ci_test_counts.sh: no file $file: ctest has not run in $build with -O $console,"
    echo "or it was stopped before it finished (it writes LastTest.log when it ends)"
    exit 1
  fi
done
if [ "$parts" -ne 0 ] && [ ! -f "$list" ]; then
  echo "ci_test_counts.sh: no file $list: with --part the leg writes it with 'ctest -N'"
  exit 1
fi
[ "$parts" -ne 0 ] || list=/dev/null

REQUIRED_TESTS="$*" PART=$part PARTS=$parts awk '
  BEGIN {
    required_count = split(ENVIRON["REQUIRED_TESTS"], required, " ")
    part = ENVIRON["PART"] + 0
    parts = ENVIRON["PARTS"] + 0
    state = "none"
  }
  { sub(/\r$/, "") }

  # --- the list of ctest -N: "  Test  #14: name"
  FILENAME == ARGV[1] {
    if ($0 !~ /^ *Test +#[0-9]+: /) next
    line = $0
    sub(/^ *Test +#/, "", line)
    number = line
    sub(/:.*$/, "", number)
    sub(/^[0-9]+: */, "", line)
    sub(/ .*$/, "", line)
    number_of[line] = number + 0
    listed++
    next
  }

  # --- the console output: " 12/163 Test  #14: name .....   Passed    1.23 sec"
  FILENAME == ARGV[2] {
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
    if (parts > 0) {
      printf "part %d of %d of the %d tests of the build (the tests number %d, %d, %d, ...)\n", \
        part, parts, listed, part, part + parts, part + 2 * parts
    }
    printf "%d tests ran: %d passed, %d reported themselves as skipped, %d have another verdict\n", \
      tests, passed, skipped, other
    if (not_verdicts > 0) {
      printf "%d lines of the console output look like a verdict and are not the next of the %d of this run: they are output of a test, and no verdict was taken from them\n", \
        not_verdicts, run_total
    }
    failed = 0
    if (tests == 0) {
      print "ci_test_counts.sh: the console output of the run names no test"
      failed = 1
    }
    if (parts > 0 && listed == 0) {
      print "ci_test_counts.sh: the list of ctest -N names no test"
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
      missing = 0; here = 0; elsewhere = 0
      for (i = 1; i <= required_count; i++) {
        name = required[i]
        if (parts > 0) {
          if (!(name in number_of)) {
            print "REQUIRED of this leg and NOT A TEST of the build: " name
            missing++
            continue
          }
          if (number_of[name] < part || (number_of[name] - part) % parts != 0) {
            elsewhere++
            continue
          }
        }
        here++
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
      } else if (parts > 0) {
        printf "of the %d tests that these legs are there for, the %d of this part all ran and passed; the other %d are tests of the build and belong to the other parts\n", \
          required_count, here, elsewhere
      } else {
        printf "the %d tests that this leg is there for all ran and passed\n", required_count
      }
    }
    exit failed
  }
' "$list" "$console" "$log"
