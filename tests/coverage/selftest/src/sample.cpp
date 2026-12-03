// See sample.h. Compiled only by tools/test_coverage_gate.py --compile.
#include "sample.h"

#include "../include/sample_api.h"

namespace {

// The line `total -= values[i];` stands twice; the second is never executed.
int accumulate(const int* values, int count) {
  int total = 0;
  for (int i = 0; i < count; i++) {
    if (values[i] < 0) {
      total -= values[i];
    }
    if (values[i] > 100) {
      total -= values[i];
    }
    total += values[i];
  }
  return total;
}

[[maybe_unused]] int never_called(int x) { return x + 1; }

int clamp(int value) {
  SAMPLE_CLAMP(value, 10)
  return value;
}

// A part of an executed line that is never executed, with no condition.
int after_return(int x) {
  return x; x += 1;
}

// The line `return -x;` stands in two functions, and only the one in
// magnitude() is never executed.
int negate(int x) {
  return -x;
}
int magnitude(int x) {
  if (x < 0) {
    return -x;
  }
  return x;
}

// A lambda that is called, one that nothing calls, and a generic one that
// nothing calls: for the last two the compiler makes no code.
int lambdas(int x) {
  auto twice = [](int y) { return 2 * y; };
  auto thrice = [](int y) { return 3 * y; };
  auto next = [](auto y) { return y + 1; };
  (void)thrice;
  (void)next;
  return twice(x);
}

}  // namespace

int sample_run(int argument) {
  const int values[3] = {1, -2, 3};
  int result = accumulate(values, 3);
  result += sample::scaled<1>(argument);
  if (argument > 1000) result += sample::scaled<2>(argument);
  result += sample::pick(result);
  result += sample::pick(1, 2);
  result += clamp(3);
  result += after_return(1);
  result += negate(1) + magnitude(2);
  result += lambdas(1);
  result += sample::boxed<3>(1).get();
  result += sample::seven() + sample::table[static_cast<int>(sample::Mode::on)];
  return result;
}

int main() { return sample_api_run(1) > 0 ? 0 : 1; }
