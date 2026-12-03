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
  return result;
}

int main() { return sample_api_run(1) > 0 ? 0 : 1; }
