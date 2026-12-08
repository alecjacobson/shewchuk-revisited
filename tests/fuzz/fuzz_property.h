// The property of the fuzz target: what must hold for one call of one
// predicate, whatever its coordinates are. Shared by the fuzzer
// (fuzz_predicates.cpp) and by the plain driver that replays the checked-in
// seeds with every compiler (fuzz_replay.cpp).
//
// For finite coordinates:
//   * the value the shipped library returns is finite and has the sign the
//     exact oracle computes (oracle.h: big integers, exact for every finite
//     double, subnormal numbers and the largest exponents included);
//   * the sign-returning function returns that sign;
//   * the library's two other builds of the same source return the same
//     double, bit for bit: the test-only build with hooks, and the build
//     with the portable limb arithmetic (the one a compiler without a
//     128-bit integer gets);
//   * a call that the integer stage decides returns exactly -1, 0 or +1;
//   * the route that the test-only build reports is one the proofs allow
//     for this input (the rule of test_input_domain.cpp, restated in
//     fuzz_property.cpp): a floating-point stage behind the first filter
//     only inside the floating-point domain and only one the library has,
//     the integer tier that the width and the domain select, the wide tier
//     inside the domain only for orient3d, incircle and insphere and only
//     where the 1996 code needs its stage D, a recheck only inside the
//     domain; and it is a route that the table below has for the predicate
//     (route_exists()), so that a route the table leaves out is found by the
//     first call that takes it and is not passed over;
//   * the first filter was evaluated, and stages B and C only where the
//     proofs admit them (orient2d: under the window of its first test or
//     inside the floating-point domain; the other three: inside the domain,
//     on a call that is more than 317 bits wide);
//   * every filter evaluation that the library is entitled to trust is
//     within what its error bound allows of the exact determinant (the
//     claim and the rule of hooked_filters.h), compared without rounding;
//   * the exact determinant used for that has the oracle's sign.
// For a coordinate that is an infinity or a NaN: every build returns a NaN,
// the sign-returning function returns SHEWCHUK_SIGN_NOT_FINITE, and the
// test-only build reports the path "not finite".
// In both cases the coordinates are the same bits after the calls as before.
#pragma once

#include <cstdio>

#include "fuzz_case.h"
#include "implementations.h"
#include "predicate_ids.h"

namespace shewchuk_fuzz {

// How a call was decided: the rows of the route table.
enum Route {
  // The first test decided, with its guard holding (orient2d: its window).
  ROUTE_A0,  // orient2d: products of opposite signs, or one is zero
  ROUTE_A,
  // orient2d: both products are zeros with a zero factor each.
  ROUTE_ZERO_PRODUCTS,
  // The first filter certified, its guard did not hold (orient2d: the error
  // bound is outside the window), the input is inside the floating-point
  // domain: the filter's value is returned after all.
  ROUTE_RECHECK,
  // The adaptive stages of 1996, input inside the floating-point domain.
  // (D: orient2d only. The other three predicates have the wide tier there.)
  ROUTE_B,
  ROUTE_BX,
  ROUTE_C,
  ROUTE_D,
  // orient2d: stages B, Bx and C under the window of the first test, input
  // outside the floating-point domain.
  ROUTE_B_WINDOW,
  ROUTE_BX_WINDOW,
  ROUTE_C_WINDOW,
  // orient2d: the estimate of stage B is not finite (a Split overflowed on a
  // huge coordinate difference), and the integer stage is asked for the sign
  // whatever the width.
  ROUTE_EXACT_AFTER_B,
  // The fast tiers of the integer stage, input inside the domain ...
  ROUTE_TIER_1_IN,
  ROUTE_TIER_5_IN = ROUTE_TIER_1_IN + 4,
  // ... and outside it.
  ROUTE_TIER_1_OUT,
  ROUTE_TIER_5_OUT = ROUTE_TIER_1_OUT + 4,
  // The wide tier, input outside the domain, by the number of 64-bit limbs
  // per coordinate difference it computes with: 6 to 33.
  ROUTE_WIDE_6,
  ROUTE_WIDE_33 = ROUTE_WIDE_6 + 27,
  // orient3d, incircle, insphere: the wide tier behind stage C, input inside
  // the floating-point domain, where the 1996 code has its stage D. By
  // limbs: 6 to 8 for orient3d (the domain admits 506 bits), 6 and 7 for
  // incircle (430 bits), 6 and 7 for insphere (384 bits: six limbs hold 381,
  // so the last three widths of its domain take seven).
  ROUTE_WIDE_IN_6,
  ROUTE_WIDE_IN_8 = ROUTE_WIDE_IN_6 + 2,
  // A coordinate is an infinity or a NaN.
  ROUTE_NOT_FINITE,
  NUM_ROUTES
};
const char* route_name(int route);
// Whether the library has this route for this predicate at all.
bool route_exists(Pred pred, int route);

// The routes in groups: the lines of the second part of the route table, and
// the groups in which the seed corpus has a call that the guard stopped.
struct RouteGroup {
  const char* name;
  int first, last;
};
inline constexpr RouteGroup ROUTE_GROUPS[] = {
    {"A after recheck", ROUTE_RECHECK, ROUTE_RECHECK},
    {"B, Bx, C, D", ROUTE_B, ROUTE_D},
    {"tiers, in domain", ROUTE_TIER_1_IN, ROUTE_TIER_5_IN},
    {"tiers, outside", ROUTE_TIER_1_OUT, ROUTE_TIER_5_OUT},
    {"wide", ROUTE_WIDE_6, ROUTE_WIDE_33},
    {"wide, in domain", ROUTE_WIDE_IN_6, ROUTE_WIDE_IN_8}};
inline constexpr int NUM_ROUTE_GROUPS = 6;
// Whether the guard of the first test (orient2d: its window) can have
// stopped a call that ends in this group. A fast tier inside the domain and
// the stages of 1996 are reached that way only by orient2d, whose window is
// narrower than its floating-point domain; the wide tier inside the domain
// by none: orient2d has no such route, and a call of the other three that
// the guard stopped is returned by the recheck inside the domain.
inline bool guard_can_stop(Pred pred, int group) {
  if (group == 5) return false;
  return pred == shewchuk_test::ORIENT2D || (group != 1 && group != 2);
}

// The filters whose estimate and error bound the test-only build records:
// stages A, B and C of every predicate.
inline constexpr int NUM_RECORDED_FILTERS = 3;

struct Outcome {
  bool finite = false;  // every coordinate is finite
  int exact = 0;        // the oracle's sign (finite input)
  int route = -1;       // Route; -1 if the hooks reported no stage the suite knows
  // The first test did not return although it could have decided: for
  // orient3d, incircle and insphere the filter certified and its guard did
  // not hold; for orient2d the error bound was outside the window.
  bool guard_stopped = false;
  // ... and what it had computed was wrong: its estimate passed the
  // comparison with its error bound and does not have the exact sign. These
  // are the calls the guard is there for: the 1996 code returns that
  // estimate.
  bool guard_saved = false;
  int stage = -1, path = -1, tier = -1;
  int width = -1;          // tests/width.h
  bool in_domain = false;  // inside the floating-point domain (tests/width.h)
  // Per recorded filter (A, B, C): whether its claim was checked on this
  // call, and the fraction of its error bound that the evaluation needs.
  bool filter_checked[NUM_RECORDED_FILTERS] = {};
  double filter_needs[NUM_RECORDED_FILTERS] = {};
  // The first property that does not hold (a fixed text), or null; and the
  // numbers that go with it.
  const char* violated = nullptr;
  char details[320] = "";
};

// The whole property, for the library.
Outcome check(const Case& one);

// What can be asked of any implementation of the table (implementations.h):
// a finite value with the oracle's sign for finite coordinates, a NaN
// otherwise. For the negative control, which gives the property the 1996
// code.
Outcome check_value_only(const Case& one, const shewchuk_test::Implementation& subject);

// Prints a violated property, the call and how to run it again.
void print_violation(const Case& one, const Outcome& outcome, std::FILE* out);
// The call as hexadecimal floating-point numbers.
void print_case(const Case& one, std::FILE* out);

// What a run saw, per predicate and route.
struct Tally {
  long calls = 0;
  long count[shewchuk_test::NUM_PREDS][NUM_ROUTES] = {};
  long guard_stopped[shewchuk_test::NUM_PREDS][NUM_ROUTES] = {};
  long guard_saved[shewchuk_test::NUM_PREDS] = {};
  long signs[shewchuk_test::NUM_PREDS][3] = {};  // exact sign -1, 0, +1 of the finite calls
  // The number of the call (from 1) that took the route first, 0 if none
  // did, and the seconds from the first call of the run to that one.
  long first_call[shewchuk_test::NUM_PREDS][NUM_ROUTES] = {};
  double first_seconds[shewchuk_test::NUM_PREDS][NUM_ROUTES] = {};
  long filter_checks[shewchuk_test::NUM_PREDS][NUM_RECORDED_FILTERS] = {};
  double largest_needs[shewchuk_test::NUM_PREDS][NUM_RECORDED_FILTERS] = {};

  void add(const Case& one, const Outcome& outcome, double seconds);
  // Routes that exist for their predicate and were taken; and that exist.
  int routes_taken() const;
  static int routes_that_exist();
};

// The route table: one row per route, one column per predicate, the number
// of calls in each cell ("." for none, "-" where the predicate has no such
// route). With `with_first` a second table: when each route was first taken
// (seconds from the first call).
void print_routes(const Tally& tally, std::FILE* out, bool with_first);

}  // namespace shewchuk_fuzz
