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

// A function template that nothing instantiates. The compiler makes no code
// and no counters for it, and llvm-cov does not know that it exists.
template <int N>
inline int never_instantiated(int x) {
  if (x > N) return x - N;
  return x + N;
}

// A class template. One of its members is never used, and its copy is never
// made: boxed() constructs the Box it returns in the caller's variable.
template <int N>
struct Box {
  int value;
  explicit Box(int x) : value{x} {}
  Box(const Box& other) : value(other.value) {}
  int get() const { return value; }
  int unused() const {
    return value + N;
  }
};
template <int N>
inline Box<N> boxed(int x) {
  Box<N> box(x);
  return box;
}

// Braces that are not the body of a function.
enum class Mode { off, on };
inline constexpr int table[2] = {1, 2};

// Two functions whose bodies a macro writes; one is never called.
#define SAMPLE_CONSTANT(name, value) \
  inline int name() { return value; }
SAMPLE_CONSTANT(seven, 7)
SAMPLE_CONSTANT(eight, 8)

}  // namespace sample
