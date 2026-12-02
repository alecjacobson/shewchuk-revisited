// The contract of the timed loops (kernel.h), checked without timing anything:
//
//   - both loops call the predicate once on every case, in call order, with
//     the points of the case as arguments, and return the sum of the signs;
//   - the places of latency mode are a permutation that keeps every case in
//     its block, and scatter_cases() puts every case at its place;
//   - in latency mode the address of the case advances irregularly from call
//     to call. A constant stride is what a processor that predicts load
//     addresses follows, and then the calls overlap although each address
//     depends on the result before it (docs/benchmarking.md).
//
// Exit status: 0 passed, 1 failed.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <vector>

#include "generators.h"
#include "implementations.h"
#include "kernel.h"
#include "predicate_ids.h"

using namespace shewchuk_test;
using namespace shewchuk_bench;

namespace {

int g_failures = 0;
void check(bool condition, const char* what, int pred, long count) {
  if (condition) return;
  g_failures++;
  std::fprintf(stderr, "FAILED: %s (%s, %ld cases)\n", what, PRED_NAME[pred], count);
}

// A recording implementation: every call notes where its first point lies
// and whether the other points follow it, and returns the case's second
// coordinate.
std::vector<const double*> g_calls;
bool g_points_in_place = true;
double record(const double* a, std::initializer_list<const double*> others, int dimension) {
  g_calls.push_back(a);
  int index = 1;
  for (const double* point : others) g_points_in_place = g_points_in_place && point == a + dimension * index++;
  return a[1];
}
double record_orient2d(const double* a, const double* b, const double* c) {
  return record(a, {b, c}, 2);
}
double record_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return record(a, {b, c, d}, 3);
}
double record_incircle(const double* a, const double* b, const double* c, const double* d) {
  return record(a, {b, c, d}, 2);
}
double record_insphere(const double* a, const double* b, const double* c, const double* d,
                       const double* e) {
  return record(a, {b, c, d, e}, 3);
}
const char* always_available() { return nullptr; }
const Implementation RECORDER = {"recorder", "records its calls (test only)",
                                 record_orient2d, record_orient3d, record_incircle,
                                 record_insphere, always_available};

// Case i: its number in the first coordinate, a value whose sign depends on
// the number in the second, the coordinate's own number in the others.
void write_cases(std::vector<double>& cases, long count, int num_coords) {
  cases.assign(static_cast<std::size_t>(count) * static_cast<std::size_t>(num_coords), 0.0);
  for (long i = 0; i < count; i++) {
    double* c = &cases[static_cast<std::size_t>(i) * static_cast<std::size_t>(num_coords)];
    c[0] = static_cast<double>(i);
    c[1] = static_cast<double>(i % 3 - 1);
    for (int k = 2; k < num_coords; k++) c[k] = static_cast<double>(i) * 16.0 + k;
  }
}

// The recorded calls are the cases 0, 1, 2, ... with all their coordinates.
bool calls_in_order(long count, int num_coords) {
  if (g_calls.size() != static_cast<std::size_t>(count)) return false;
  for (long i = 0; i < count; i++) {
    const double* c = g_calls[static_cast<std::size_t>(i)];
    if (c[0] != static_cast<double>(i) || c[1] != static_cast<double>(i % 3 - 1)) return false;
    for (int k = 2; k < num_coords; k++) {
      if (c[k] != static_cast<double>(i) * 16.0 + k) return false;
    }
  }
  return true;
}

void test(Pred pred, long count, Rng& rng) {
  const int num_coords = NUM_COORDS[pred];
  long long expected = 0;
  for (long i = 0; i < count; i++) expected += i % 3 - 1;
  std::vector<double> cases;

  // Throughput: the cases back to back.
  write_cases(cases, count, num_coords);
  g_calls.clear();
  g_points_in_place = true;
  long long checksum = run_kernel(RECORDER, pred, Mode::Throughput, cases.data(), nullptr,
                                  static_cast<std::size_t>(count));
  check(checksum == expected, "throughput: the sum of the signs", pred, count);
  check(calls_in_order(count, num_coords) && g_points_in_place,
        "throughput: every case once, in call order", pred, count);
  bool back_to_back = true;
  for (long i = 0; i < count; i++) {
    back_to_back = back_to_back && g_calls[static_cast<std::size_t>(i)] ==
                                       cases.data() + static_cast<std::size_t>(i) * static_cast<std::size_t>(num_coords);
  }
  check(back_to_back, "throughput: the cases are read where they were written", pred, count);

  // Latency: the same cases at their places.
  std::vector<std::uint32_t> places(static_cast<std::size_t>(count));
  draw_places(rng, places.data(), static_cast<std::size_t>(count));
  std::vector<bool> taken(static_cast<std::size_t>(count), false);
  bool permutation = true, in_block = true;
  for (long i = 0; i < count; i++) {
    const std::uint32_t place = places[static_cast<std::size_t>(i)];
    if (place >= static_cast<std::uint32_t>(count) || taken[place]) {
      permutation = false;
      break;
    }
    taken[place] = true;
    in_block = in_block && place / LATENCY_BLOCK == static_cast<std::size_t>(i) / LATENCY_BLOCK;
  }
  check(permutation, "the places are a permutation", pred, count);
  check(in_block, "every case stays in its block", pred, count);
  if (!permutation) return;

  write_cases(cases, count, num_coords);
  scatter_cases(cases.data(), places.data(), static_cast<std::size_t>(count), num_coords);
  g_calls.clear();
  g_points_in_place = true;
  checksum = run_kernel(RECORDER, pred, Mode::Latency, cases.data(), places.data(),
                        static_cast<std::size_t>(count));
  check(checksum == expected, "latency: the sum of the signs", pred, count);
  check(calls_in_order(count, num_coords) && g_points_in_place,
        "latency: every case once, in call order", pred, count);
  if (g_calls.size() != static_cast<std::size_t>(count)) return;

  // The strides between consecutive calls. In a random permutation of a block
  // of 16, two strides in a row are equal with probability 1/30 and seven in
  // a row practically never.
  long equal = 0, run = 0, longest = 0;
  for (long i = 2; i < count; i++) {
    const std::size_t at = static_cast<std::size_t>(i);
    if (g_calls[at] - g_calls[at - 1] == g_calls[at - 1] - g_calls[at - 2]) {
      equal++;
      run++;
    } else {
      run = 0;
    }
    longest = std::max(longest, run);
  }
  if (count >= 4 * static_cast<long>(LATENCY_BLOCK)) {
    check(8 * equal <= count, "latency: the stride between consecutive cases is irregular", pred,
          count);
    check(longest < static_cast<long>(LATENCY_BLOCK) / 2,
          "latency: no run of equal strides between consecutive cases", pred, count);
  }
}

}  // namespace

int main() {
  Rng rng(20261202);
  const long counts[] = {1, 2, 15, 16, 17, 64, 1000, 4096, 32768 + 5};
  for (int p = 0; p < NUM_PREDS; p++) {
    for (const long count : counts) test(static_cast<Pred>(p), count, rng);
  }
  if (g_failures) {
    std::fprintf(stderr, "%d checks failed\n", g_failures);
    return 1;
  }
  std::printf("the timed loops visit every case once, in call order, and in latency mode at "
              "irregular addresses\n");
  return 0;
}
