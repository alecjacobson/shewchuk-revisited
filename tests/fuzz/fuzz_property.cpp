#include "fuzz_property.h"

#include <cmath>
#include <cstdint>
#include <cstring>

#include "shewchuk/predicates.h"

#include "exact_determinant.h"
#include "hooked_filters.h"
#include "oracle.h"
#include "stages.h"
#include "test_hooks.h"
#include "width.h"

namespace shewchuk_fuzz {

using namespace shewchuk_test;

namespace {

double library_value(Pred pred, const double* c) {
  switch (pred) {
    case ORIENT2D: return shewchuk_orient2d(c, c + 2, c + 4);
    case ORIENT3D: return shewchuk_orient3d(c, c + 3, c + 6, c + 9);
    case INCIRCLE: return shewchuk_incircle(c, c + 2, c + 4, c + 6);
    default: return shewchuk_insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}

int library_sign(Pred pred, const double* c) {
  switch (pred) {
    case ORIENT2D: return shewchuk_orient2d_sign(c, c + 2, c + 4);
    case ORIENT3D: return shewchuk_orient3d_sign(c, c + 3, c + 6, c + 9);
    case INCIRCLE: return shewchuk_incircle_sign(c, c + 2, c + 4, c + 6);
    default: return shewchuk_insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
  }
}

// The library with the integer stage's portable limb arithmetic and the
// scalar stages B and C of orient2d (tests/CMakeLists.txt).
double portable_value(Pred pred, const double* c) {
  static const Implementation& portable = *find_implementation("library_portable");
  return portable.call(pred, c);
}

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// Limbs per coordinate difference of the wide tier at a width: the smallest
// D with width <= 64 D - 3 (src/integer_stage.h, limbs_for_width()), stated
// again here.
int wide_tier_limbs_at(int width) { return (width + 3 + 63) / 64; }

// The row of the route table for what the test-only build reported, or -1.
int route_of(Pred pred, const HookedCall& call, int tier, int width, bool in_domain) {
  switch (call.stage) {
    case STAGE_I:
      if (pred == ORIENT2D && call.saw(STAGE_B) && !std::isfinite(call.estimate[STAGE_B])) {
        return ROUTE_EXACT_AFTER_B;
      }
      if (tier == INTEGER_STAGE_WIDE_TIER) {
        const int limbs = wide_tier_limbs_at(width);
        if (in_domain) return limbs >= 6 && limbs <= 8 ? ROUTE_WIDE_IN_6 + limbs - 6 : -1;
        return limbs >= 6 && limbs <= 33 ? ROUTE_WIDE_6 + limbs - 6 : -1;
      }
      if (tier < 1 || tier > 5) return -1;
      return (in_domain ? ROUTE_TIER_1_IN : ROUTE_TIER_1_OUT) + tier - 1;
    case STAGE_A0:
    case STAGE_A:
      if (call.path == SHEWCHUK_PATH_RECHECKED) return ROUTE_RECHECK;
      if (call.path == SHEWCHUK_PATH_ZERO_PRODUCTS) return ROUTE_ZERO_PRODUCTS;
      if (call.path != SHEWCHUK_PATH_LEAF) return -1;
      return call.stage == STAGE_A0 ? ROUTE_A0 : ROUTE_A;
    case STAGE_B: return in_domain || pred != ORIENT2D ? ROUTE_B : ROUTE_B_WINDOW;
    case STAGE_BX: return in_domain || pred != ORIENT2D ? ROUTE_BX : ROUTE_BX_WINDOW;
    case STAGE_C: return in_domain || pred != ORIENT2D ? ROUTE_C : ROUTE_C_WINDOW;
    case STAGE_D: return ROUTE_D;
    default: return -1;
  }
}

// Whether the route is one the proofs allow for this input
// (docs/proofs/input-domain.md). This is the rule of run_case() in
// test_input_domain.cpp, which that test applies to its six families of
// inputs; the tier and the domain come from tests/width.h, which shares no
// code with the library.
bool route_is_allowed(Pred pred, const double* c, const HookedCall& call, int tier,
                      bool in_domain, int exact) {
  const int stage = call.stage, path = call.path;
  if (stage == STAGE_I) {
    // A fast tier by width; the wide tier outside the domain, and inside it
    // for orient3d, incircle and insphere, behind their stage C: there the
    // stages of 1996 are valid and the library's B, Bx and C are the 1996
    // code's, so the wide tier gets what the 1996 code decides in its stage
    // D, and nothing else. The integer stage is asked behind the first
    // filter; for orient2d, also behind the window of the first test.
    // The witness is the 1996 code itself, with its stages recorded: the one
    // place where this property asks it. (It is asked inside the domain
    // only, where it is valid, and it needs its exactinit(), which no other
    // part of the property does.)
    if (tier == INTEGER_STAGE_WIDE_TIER && in_domain) {
      initialize_implementations();
      int reference_stage = -1;
      staged_reference_call(pred, c, &reference_stage);
      if (reference_stage != STAGE_D) return false;
    }
    return tier != 0 && tier == expected_library_tier(pred, c) &&
           (path == SHEWCHUK_PATH_AFTER || (pred == ORIENT2D && path == SHEWCHUK_PATH_LEAF));
  }
  if (path == SHEWCHUK_PATH_RECHECKED) {
    return in_domain && (stage == STAGE_A || (stage == STAGE_A0 && pred == ORIENT2D));
  }
  if (path == SHEWCHUK_PATH_ZERO_PRODUCTS) {
    return pred == ORIENT2D && stage == STAGE_A0 && exact == 0;
  }
  if (stage == STAGE_B || stage == STAGE_BX || stage == STAGE_C || stage == STAGE_D) {
    // Behind the first filter, floating-point arithmetic only inside the
    // domain. orient2d's stages B, Bx and C may also run under the window
    // of its first test (path LEAF); its stage D may not. The other three
    // predicates have no stage D.
    return library_has_stage(pred, stage) &&
           (in_domain || (pred == ORIENT2D && stage != STAGE_D && path == SHEWCHUK_PATH_LEAF));
  }
  return path == SHEWCHUK_PATH_LEAF &&
         (stage == STAGE_A || (stage == STAGE_A0 && pred == ORIENT2D));
}

bool all_finite(const Case& one) {
  for (int i = 0; i < NUM_COORDS[one.pred]; i++) {
    if (!std::isfinite(one.coords[i])) return false;
  }
  return true;
}

void violation(Outcome& outcome, const char* what) {
  if (outcome.violated == nullptr) outcome.violated = what;
}

// The contract for a coordinate that is not finite
// (include/shewchuk/predicates.h): a NaN from every build, never a sign from
// the sign-returning function, and the path "not finite" in the test-only
// build.
void check_not_finite(const Case& one, Outcome& outcome) {
  const Pred pred = one.pred;
  const double* c = one.coords;
  outcome.route = ROUTE_NOT_FINITE;
  const double value = library_value(pred, c);
  const int sign = library_sign(pred, c);
  shewchuk_hooked_last_integer_tier = -1;
  const HookedCall call = hooked_call(pred, c);
  const double portable = portable_value(pred, c);
  outcome.stage = call.stage;
  outcome.path = call.path;
  if (!std::isnan(value)) {
    violation(outcome, "a coordinate is not finite and the library does not return a NaN");
  }
  if (sign != SHEWCHUK_SIGN_NOT_FINITE) {
    violation(outcome, "a coordinate is not finite and the sign-returning function does not "
                       "return SHEWCHUK_SIGN_NOT_FINITE");
  }
  if (!std::isnan(call.value) || call.path != SHEWCHUK_PATH_NOT_FINITE) {
    violation(outcome, "a coordinate is not finite and the test-only build does not return a NaN "
                       "by the path 'not finite'");
  }
  if (!std::isnan(portable)) {
    violation(outcome, "a coordinate is not finite and the portable build does not return a NaN");
  }
  if (outcome.violated != nullptr) {
    std::snprintf(outcome.details, sizeof outcome.details,
                  "library %a, sign-returning function %d, test-only build %a (stage %d, path "
                  "%d), portable build %a",
                  value, sign, call.value, call.stage, call.path, portable);
  }
}

}  // namespace

const char* route_name(int route) {
  static const char* const FIXED[] = {
      "A0 (first test)", "A (first filter)", "zero products", "A after recheck",
      "B", "Bx", "C", "D", "B under window", "Bx under window", "C under window",
      "exact, B overflowed"};
  static char names[NUM_ROUTES][24];
  if (route < 0 || route >= NUM_ROUTES) return "?";
  if (route <= ROUTE_EXACT_AFTER_B) return FIXED[route];
  if (route == ROUTE_NOT_FINITE) return "not finite";
  if (names[route][0] == '\0') {
    if (route <= ROUTE_TIER_5_IN) {
      std::snprintf(names[route], sizeof names[route], "tier %d, in domain",
                    route - ROUTE_TIER_1_IN + 1);
    } else if (route <= ROUTE_TIER_5_OUT) {
      std::snprintf(names[route], sizeof names[route], "tier %d, outside",
                    route - ROUTE_TIER_1_OUT + 1);
    } else if (route <= ROUTE_WIDE_33) {
      std::snprintf(names[route], sizeof names[route], "wide, %d limbs",
                    route - ROUTE_WIDE_6 + 6);
    } else {
      std::snprintf(names[route], sizeof names[route], "wide in dom., %d l.",
                    route - ROUTE_WIDE_IN_6 + 6);
    }
  }
  return names[route];
}

bool route_exists(Pred pred, int route) {
  switch (route) {
    case ROUTE_A0:
    case ROUTE_ZERO_PRODUCTS:
    case ROUTE_B_WINDOW:
    case ROUTE_BX_WINDOW:
    case ROUTE_C_WINDOW:
    case ROUTE_EXACT_AFTER_B:
    case ROUTE_D: return pred == ORIENT2D;
    // The wide tier inside the floating-point domain: behind stage C of the
    // three predicates without a stage D, at the widths their domains admit:
    // up to 506, 430 and 384 bits, which are 8, 7 and 7 limbs (six limbs hold
    // 381 bits).
    case ROUTE_WIDE_IN_6:
    case ROUTE_WIDE_IN_6 + 1: return pred != ORIENT2D;
    case ROUTE_WIDE_IN_8: return pred == ORIENT3D;
    default: return route >= 0 && route < NUM_ROUTES;
  }
}

namespace {

Outcome check_calls(const Case& one) {
  const Pred pred = one.pred;
  const double* c = one.coords;
  Outcome outcome;
  outcome.finite = all_finite(one);
  if (!outcome.finite) {
    check_not_finite(one, outcome);
    return outcome;
  }
  const int exact = oracle_sign(pred, c);
  outcome.exact = exact;
  outcome.width = width_of(c, NUM_COORDS[pred]);
  outcome.in_domain = in_floating_point_domain(pred, c);

  // The shipped library, both forms.
  const double value = library_value(pred, c);
  const int sign = library_sign(pred, c);
  if (!std::isfinite(value)) {
    violation(outcome, "the coordinates are finite and the library returns a value that is not");
  } else if (sign_of(value) != exact) {
    violation(outcome, "WRONG SIGN: the library's value does not have the exact sign");
  }
  if (sign != exact) {
    violation(outcome, "the sign-returning function does not return the exact sign");
  }

  // The test-only build: the same value, and the route.
  shewchuk_hooked_last_integer_tier = -1;
  const HookedCall call = hooked_call(pred, c);
  const int tier = call.stage == STAGE_I ? shewchuk_hooked_last_integer_tier : -1;
  outcome.stage = call.stage;
  outcome.path = call.path;
  outcome.tier = tier;
  outcome.route = route_of(pred, call, tier, outcome.width, outcome.in_domain);
  if (!same_bits(call.value, value)) {
    violation(outcome, "the test-only build does not return the shipped library's value");
  }
  if (call.stage == STAGE_I && !(value == static_cast<double>(exact))) {
    violation(outcome, "the integer stage decided and the value is not exactly -1, 0 or +1 "
                       "with the exact sign");
  }
  if (outcome.route < 0 || !route_is_allowed(pred, c, call, tier, outcome.in_domain, exact)) {
    violation(outcome, "ROUTE NOT ALLOWED for this input");
  } else if (!route_exists(pred, outcome.route)) {
    // The proofs allow the route and the table says that the predicate has
    // none such: the table is wrong, and what it then asks of the seed corpus
    // and counts as reached leaves this route out.
    violation(outcome, "A ROUTE THE TABLE HAS NOT: route_exists() says that the predicate has "
                       "no such route");
  }

  // The portable build: the same value.
  const double portable = portable_value(pred, c);
  if (!same_bits(portable, value)) {
    violation(outcome, !std::isfinite(portable) || sign_of(portable) != exact
                           ? "WRONG SIGN from the build with the portable limb arithmetic"
                           : "the build with the portable limb arithmetic returns another value");
  }

  // The filters: evaluated where they must be and nowhere else, and within
  // their error bounds wherever the library may trust them.
  const bool first_filter_certified =
      call.saw(STAGE_A) && std::isfinite(call.estimate[STAGE_A]) &&
      std::fabs(call.estimate[STAGE_A]) > call.bound[STAGE_A];
  outcome.guard_stopped =
      pred == ORIENT2D
          ? call.path == SHEWCHUK_PATH_AFTER || call.path == SHEWCHUK_PATH_RECHECKED
          : first_filter_certified && !(call.stage == STAGE_A && call.path == SHEWCHUK_PATH_LEAF);
  // (The first test of orient2d decides on >=, the other first filters on >.)
  const bool passed_comparison =
      pred == ORIENT2D ? call.saw(STAGE_A) && std::isfinite(call.estimate[STAGE_A]) &&
                             std::fabs(call.estimate[STAGE_A]) >= call.bound[STAGE_A]
                       : first_filter_certified;
  outcome.guard_saved = outcome.guard_stopped && passed_comparison &&
                        sign_of(call.estimate[STAGE_A]) != exact;
  if (!call.saw(STAGE_A)) violation(outcome, "the first filter was not evaluated");
  if (call.saw(STAGE_B) || call.saw(STAGE_C)) {
    // orient2d: under the window of its first test, or inside the
    // floating-point domain. The other three: inside the domain, on a call
    // that the integer stage has refused (more than 317 bits wide).
    const bool admitted =
        pred == ORIENT2D ? outcome.in_domain || in_orient2d_window(call.bound[STAGE_A])
                         : outcome.in_domain && outcome.width > INTEGER_STAGE_MAX_WIDTH;
    if (!admitted) {
      violation(outcome, "stage B or C was evaluated where the proofs do not admit the adaptive "
                         "stages of the predicate");
    }
  }
  static const int RECORDED[NUM_RECORDED_FILTERS] = {STAGE_A, STAGE_B, STAGE_C};
  bool determinant_known = false;
  ExactNumber determinant;
  for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
    const int stage = RECORDED[index];
    if (!has_recorded_filter(pred, stage) || !call.saw(stage)) continue;
    if (!filter_is_trusted(pred, stage, c, call, outcome.in_domain)) continue;
    if (!determinant_known) {
      determinant = exact_determinant(pred, c);
      determinant_known = true;
      if (determinant.mantissa.sign() != exact) {
        violation(outcome, "TEST SUITE: the exact determinant (exact_determinant.h) and the "
                           "oracle (oracle.h) disagree about the sign");
      }
    }
    FilterError error;
    const bool violates =
        violates_claim(pred, stage, call.estimate[stage], call.bound[stage], determinant, &error);
    outcome.filter_checked[index] = true;
    outcome.filter_needs[index] = error.needed;
    if (violates && outcome.violated == nullptr) {
      violation(outcome, "FILTER UNSOUND: an estimate the library may trust is further from the "
                         "determinant than its error bound allows");
      std::snprintf(outcome.details, sizeof outcome.details,
                    "stage %s: estimate %a, error bound %a, |estimate - determinant| / bound = "
                    "%.6g, needs %.6g of the bound; decided in stage %s, path %d",
                    STAGE_NAME[stage], call.estimate[stage], call.bound[stage], error.ratio,
                    error.needed, call.stage >= 0 ? STAGE_NAME[call.stage] : "?", call.path);
    }
  }

  if (outcome.violated != nullptr && outcome.details[0] == '\0') {
    std::snprintf(outcome.details, sizeof outcome.details,
                  "exact sign %d; library %a, sign-returning function %d; test-only build %a, "
                  "stage %s, path %d, tier %d; portable build %a; width %d, %s the "
                  "floating-point domain",
                  exact, value, sign, call.value,
                  call.stage >= 0 && call.stage < NUM_LIBRARY_STAGES ? STAGE_NAME[call.stage] : "?",
                  call.path, tier, portable, outcome.width,
                  outcome.in_domain ? "inside" : "outside");
  }
  return outcome;
}

}  // namespace

Outcome check(const Case& one) {
  // The calls are made on a copy, which must come back as it went. (Not a
  // const object: the compiler may assume that such a one never changes.)
  Case given = one;
  Outcome outcome = check_calls(given);
  if (std::memcmp(given.coords, one.coords, sizeof one.coords) != 0) {
    violation(outcome, "the library wrote through its arguments");
  }
  return outcome;
}

Outcome check_value_only(const Case& one, const Implementation& subject) {
  Outcome outcome;
  outcome.finite = all_finite(one);
  const double value = subject.call(one.pred, one.coords);
  if (!outcome.finite) {
    outcome.route = ROUTE_NOT_FINITE;
    if (!std::isnan(value)) {
      violation(outcome, "a coordinate is not finite and the value is not a NaN");
    }
  } else {
    outcome.exact = oracle_sign(one.pred, one.coords);
    outcome.width = width_of(one.coords, NUM_COORDS[one.pred]);
    outcome.in_domain = in_floating_point_domain(one.pred, one.coords);
    if (!std::isfinite(value)) {
      violation(outcome, "the coordinates are finite and the value is not");
    } else if (sign_of(value) != outcome.exact) {
      violation(outcome, "WRONG SIGN: the value does not have the exact sign");
    }
  }
  if (outcome.violated != nullptr) {
    std::snprintf(outcome.details, sizeof outcome.details, "exact sign %d; %s returns %a",
                  outcome.exact, subject.name, value);
  }
  return outcome;
}

void print_case(const Case& one, std::FILE* out) {
  std::fprintf(out, "%s", PRED_NAME[one.pred]);
  for (int i = 0; i < NUM_COORDS[one.pred]; i++) std::fprintf(out, " %a", one.coords[i]);
  std::fprintf(out, "\n");
}

void print_violation(const Case& one, const Outcome& outcome, std::FILE* out) {
  std::fprintf(out, "PROPERTY VIOLATED: %s\n  %s\n  ", outcome.violated, outcome.details);
  print_case(one, out);
  std::fprintf(out, "  the same call as bytes (the normal form of tests/fuzz/fuzz_case.h):\n  ");
  std::uint8_t bytes[MAX_NORMAL_FORM_SIZE];
  const std::size_t size = encode(one, bytes);
  for (std::size_t i = 0; i < size; i++) std::fprintf(out, "%02x", bytes[i]);
  std::fprintf(out, "\n");
}

void Tally::add(const Case& one, const Outcome& outcome, double seconds) {
  calls++;
  const int p = one.pred;
  if (outcome.finite) signs[p][outcome.exact + 1]++;
  if (outcome.route >= 0) {
    if (count[p][outcome.route]++ == 0) {
      first_call[p][outcome.route] = calls;
      first_seconds[p][outcome.route] = seconds;
    }
    if (outcome.guard_stopped) guard_stopped[p][outcome.route]++;
  }
  if (outcome.guard_saved) guard_saved[p]++;
  for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
    if (!outcome.filter_checked[index]) continue;
    filter_checks[p][index]++;
    if (outcome.filter_needs[index] > largest_needs[p][index]) {
      largest_needs[p][index] = outcome.filter_needs[index];
    }
  }
}

int Tally::routes_taken() const {
  int taken = 0;
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int route = 0; route < NUM_ROUTES; route++) {
      if (route_exists(static_cast<Pred>(p), route) && count[p][route] > 0) taken++;
    }
  }
  return taken;
}

int Tally::routes_that_exist() {
  int exist = 0;
  for (int p = 0; p < NUM_PREDS; p++) {
    for (int route = 0; route < NUM_ROUTES; route++) {
      if (route_exists(static_cast<Pred>(p), route)) exist++;
    }
  }
  return exist;
}

void print_routes(const Tally& tally, std::FILE* out, bool with_first) {
  std::fprintf(out, "Route table: %ld calls, %d of %d routes taken\n", tally.calls,
               tally.routes_taken(), Tally::routes_that_exist());
  std::fprintf(out, "  calls per route ('.': none; '-': the predicate has no such route)\n");
  std::fprintf(out, "  %-20s", "route");
  for (int p = 0; p < NUM_PREDS; p++) std::fprintf(out, " %12s", PRED_NAME[p]);
  std::fprintf(out, "\n");
  for (int route = 0; route < NUM_ROUTES; route++) {
    std::fprintf(out, "  %-20s", route_name(route));
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!route_exists(static_cast<Pred>(p), route)) {
        std::fprintf(out, " %12s", "-");
      } else if (tally.count[p][route] == 0) {
        std::fprintf(out, " %12s", ".");
      } else {
        std::fprintf(out, " %12ld", tally.count[p][route]);
      }
    }
    std::fprintf(out, "\n");
  }
  std::fprintf(out, "  of these, calls that the guard of the first test stopped (orient2d: "
                    "error bound outside the window)\n");
  for (const RouteGroup& group : ROUTE_GROUPS) {
    std::fprintf(out, "  %-20s", group.name);
    for (int p = 0; p < NUM_PREDS; p++) {
      long stopped = 0;
      for (int route = group.first; route <= group.last; route++) {
        stopped += tally.guard_stopped[p][route];
      }
      std::fprintf(out, " %12ld", stopped);
    }
    std::fprintf(out, "\n");
  }
  std::fprintf(out, "  ... and the first test had passed a WRONG sign through its comparison "
                    "(what the 1996 code returns)\n  %-20s", "");
  for (int p = 0; p < NUM_PREDS; p++) std::fprintf(out, " %12ld", tally.guard_saved[p]);
  std::fprintf(out, "\n  exact signs of the finite calls (-1, 0, +1)\n  %-20s", "");
  for (int p = 0; p < NUM_PREDS; p++) {
    char cell[64];
    std::snprintf(cell, sizeof cell, "%ld/%ld/%ld", tally.signs[p][0], tally.signs[p][1],
                  tally.signs[p][2]);
    std::fprintf(out, " %s", cell);
  }
  std::fprintf(out, "\n  filter evaluations checked against the exact determinant, and the "
                    "largest share of its error bound that one needed\n");
  static const char* const FILTER_NAME[NUM_RECORDED_FILTERS] = {"A", "B", "C"};
  for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
    for (const bool share : {false, true}) {
      std::fprintf(out, "  %-20s", share ? "  largest share" : FILTER_NAME[index]);
      for (int p = 0; p < NUM_PREDS; p++) {
        if (share) {
          // Rounded down: a share just below 1 is not printed as 1.
          std::fprintf(out, " %12.6f", std::floor(tally.largest_needs[p][index] * 1e6) / 1e6);
        } else {
          std::fprintf(out, " %12ld", tally.filter_checks[p][index]);
        }
      }
      std::fprintf(out, "\n");
    }
  }
  if (!with_first) return;
  std::fprintf(out, "  seconds from the first call to the first call that took the route\n");
  std::fprintf(out, "  %-20s", "route");
  for (int p = 0; p < NUM_PREDS; p++) std::fprintf(out, " %12s", PRED_NAME[p]);
  std::fprintf(out, "\n");
  for (int route = 0; route < NUM_ROUTES; route++) {
    std::fprintf(out, "  %-20s", route_name(route));
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!route_exists(static_cast<Pred>(p), route)) {
        std::fprintf(out, " %12s", "-");
      } else if (tally.count[p][route] == 0) {
        std::fprintf(out, " %12s", "never");
      } else {
        std::fprintf(out, " %12.1f", tally.first_seconds[p][route]);
      }
    }
    std::fprintf(out, "\n");
  }
}

}  // namespace shewchuk_fuzz
