// The timed loops.
//
// They live in their own translation unit and receive the implementation as a
// table of function pointers at run time, so every predicate call is a real,
// non-inlined call into another translation unit: the "library call"
// scenario, which is what a user of a compiled predicates library gets.
// (Do not build the harness with link-time optimization.)
#pragma once

#include <cstddef>
#include <cstdint>

#include "generators.h"
#include "implementations.h"
#include "predicate_ids.h"

namespace shewchuk_bench {

enum class Mode {
  // Independent calls: the next call can start before the previous one has
  // finished (what a loop over independent queries sees).
  Throughput,
  // The address of each input depends on the previous result and cannot be
  // guessed, so calls cannot overlap (what a caller that waits for each
  // answer sees).
  Latency,
};

// Latency mode and the places of the cases.
//
// The loop adds a zero, computed from the previous result, to the address of
// the next case. That alone does not make a processor wait: one that predicts
// the addresses of loads (the Apple M4 does for loads that advance by a
// constant stride) reads the next case before the address is computed, and
// the calls overlap after all, in some functions and some processes and not
// in others. So in latency mode the cases do not lie in call order. The call
// order stays what it is; case i lies at place places[i], and the places of
// the cases of a block of LATENCY_BLOCK consecutive calls are a random
// permutation of that block. The stride from one call to the next is then
// irregular, and the cases still pass through the caches front to back, as
// they do in throughput mode (the loop asks for the memory ahead itself,
// because a processor that cannot guess an address does not fetch it).
inline constexpr std::size_t LATENCY_BLOCK = 16;

// Draws the places of `count` cases: a permutation of 0..count-1 that keeps
// every case inside its block (the last block may be shorter).
void draw_places(shewchuk_test::Rng& rng, std::uint32_t* places, std::size_t count);

// Moves case i of the `count` cases stored back to back in `cases`
// (num_coords doubles each) to place places[i], for places from
// draw_places().
void scatter_cases(double* cases, const std::uint32_t* places, std::size_t count, int num_coords);

// Calls the predicate on `count` cases in call order and returns the sum of
// the signs of the results (the checksum). Throughput: the cases are stored
// back to back in `cases`, and `places` is not read. Latency: case i lies at
// cases + places[i] * NUM_COORDS[pred].
long long run_kernel(const shewchuk_test::Implementation& implementation,
                     shewchuk_test::Pred pred, Mode mode, const double* cases,
                     const std::uint32_t* places, std::size_t count);

}  // namespace shewchuk_bench
