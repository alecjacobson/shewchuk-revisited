// A small made-up library for the self-test of tools/coverage_gate.py
// (tools/test_coverage_gate.py). Not part of the project's library. It has
// one of everything the gate has a kind of item for; what sample_run() in
// sample.cpp does not execute is listed in ../uncovered.json.
#pragma once

namespace sample {

// Evaluated by the compiler only.
constexpr int twice(int x) { return 2 * x; }
static_assert(twice(2) == 4);

// A template with two instantiations, of which one is called.
template <int N>
inline int scaled(int x) {
  if (x < 0) return -N * x;
  return N * x;
}

// Two functions of one name.
inline int pick(int a) { return a; }
inline int pick(int a, int b) {
  if (a > b) {
    // A comment inside a run of lines that are never executed.
    return a;
  }
  return b;
}

// A macro with a condition and a line of its own.
#define SAMPLE_CLAMP(value, limit) \
  if ((value) > (limit)) {         \
    (value) = (limit);             \
  }

}  // namespace sample
