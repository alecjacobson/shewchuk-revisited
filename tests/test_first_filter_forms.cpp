// The two forms of the first filters, compared bit for bit.
//
// The first filter of insphere is written twice in src/predicates.cpp: on
// pairs of doubles (two lanes of a vector register) and in scalar code, the
// 1996 text. Which of the two a build gets depends on the compiler and the
// target. The claim is that it makes no difference to anything a caller can
// see or a test records: every lane performs the operation the scalar code
// performs, on the same operands, in the same order.
//
// This test has both forms in one program: the test-only build of the
// library, which has the form of this target, and a second test-only build
// with the other one (SHEWCHUK_PREDICATES_OTHER_FIRST_FILTER_FORM; where the
// compiler has no vector type, the two-lane source is compiled on a struct
// of two doubles). It calls both on every case and requires, bit for bit:
//   * the returned value;
//   * the stage that decided and the path the call took (so: whether the
//     filter certified, whether its guard held, and what ran behind it);
//   * which filters were evaluated;
//   * the estimate and the error bound that each filter recorded (the first
//     filter of every predicate; stages B and C and the second evaluation of
//     the first test of orient2d).
// Two NaNs count as equal whatever their bits: no operation here promises
// the sign or the payload of a NaN, and no NaN is returned for finite input.
// All four predicates are compared, although only one has two forms: the
// two builds differ in nothing else, and the test would say so if they did.
//
// It also requires of BOTH builds what library.filter_soundness requires of
// the first: a call that stage A decided is one whose recorded estimate and
// bound certify (the hook records the two values that are compared).
//
// The cases:
//   corpus      every case of the tier, all four predicates
//   rescaled    a slice of the corpus at every binary exponent of the format
//               (hooked_filters.h): overflow, underflow, guards that fail
//   extremes    the constructed inputs of filter_extremes.h: estimates that
//               need nearly all of their bound, and estimates equal to it
//   directed    families made here, which give the points and the axes
//               different roles so that two lanes, two points or two
//               coordinates cannot be exchanged unnoticed: one point far from
//               the others, one axis longer than the others, every
//               coordinate with an exponent of its own, small integers
//               (zeros of both signs), at every scale of the format; and
//               coordinates that are not finite
// and what must have been seen among them, so that the comparison is not
// empty: for insphere, calls that the first filter decided with its guard
// holding, calls on which the guard failed, calls behind the filter, calls
// with a coordinate that is not finite, estimates that are infinite or NaN.
//
// --expect-difference: NEGATIVE CONTROL. The second build is given every
// case with the x coordinates of the first two points exchanged between
// them. The comparison must fail then, on most cases.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "corpus.h"
#include "filter_extremes.h"
#include "generators.h"
#include "hooked_filters.h"

// The second test-only build: the symbols of src/test_hooks.h under another
// prefix (tests/CMakeLists.txt renames them on its command line).
extern "C" {
extern int shewchuk_hooked_other_form_last_stage;
extern int shewchuk_hooked_other_form_last_path;
extern int shewchuk_hooked_other_form_filters_evaluated;
extern double shewchuk_hooked_other_form_filter_estimate[SHEWCHUK_NUM_FILTER_STAGES];
extern double shewchuk_hooked_other_form_filter_bound[SHEWCHUK_NUM_FILTER_STAGES];
extern int shewchuk_hooked_other_form_orient2d_pass_on;
extern int shewchuk_hooked_other_form_stages_certified;
extern const int shewchuk_hooked_other_form_first_filter_form;
double shewchuk_hooked_other_form_orient2d(const double* pa, const double* pb, const double* pc);
double shewchuk_hooked_other_form_orient3d(const double* pa, const double* pb, const double* pc,
                                           const double* pd);
double shewchuk_hooked_other_form_incircle(const double* pa, const double* pb, const double* pc,
                                           const double* pd);
double shewchuk_hooked_other_form_insphere(const double* pa, const double* pb, const double* pc,
                                           const double* pd, const double* pe);
}

namespace {

using namespace shewchuk_test;

// hooked_call() of hooked_filters.h for the second build.
HookedCall other_form_call(Pred pred, const double* c) {
  shewchuk_hooked_other_form_last_stage = -1;
  shewchuk_hooked_other_form_last_path = -1;
  shewchuk_hooked_other_form_filters_evaluated = 0;
  shewchuk_hooked_other_form_stages_certified = 0;
  shewchuk_hooked_other_form_orient2d_pass_on = 0;
  HookedCall call;
  switch (pred) {
    case ORIENT2D: call.value = shewchuk_hooked_other_form_orient2d(c, c + 2, c + 4); break;
    case ORIENT3D: call.value = shewchuk_hooked_other_form_orient3d(c, c + 3, c + 6, c + 9); break;
    case INCIRCLE: call.value = shewchuk_hooked_other_form_incircle(c, c + 2, c + 4, c + 6); break;
    default:
      call.value = shewchuk_hooked_other_form_insphere(c, c + 3, c + 6, c + 9, c + 12);
      break;
  }
  call.stage = shewchuk_hooked_other_form_last_stage;
  call.path = shewchuk_hooked_other_form_last_path;
  call.evaluated = shewchuk_hooked_other_form_filters_evaluated;
  call.certified = shewchuk_hooked_other_form_stages_certified;
  for (int s = 0; s < SHEWCHUK_NUM_FILTER_STAGES; s++) {
    call.estimate[s] = shewchuk_hooked_other_form_filter_estimate[s];
    call.bound[s] = shewchuk_hooked_other_form_filter_bound[s];
  }
  return call;
}

const char* form_name(int form) {
  switch (form) {
    case SHEWCHUK_FIRST_FILTER_SCALAR: return "scalar";
    case SHEWCHUK_FIRST_FILTER_PAIRS: return "two lanes of the compiler's vector type";
    case SHEWCHUK_FIRST_FILTER_PAIRS_OF_SCALARS:
      return "the two-lane source on a struct of two doubles";
    default: return "UNKNOWN";
  }
}

// The same bits, or two NaNs.
bool same_double(double x, double y) {
  if (std::isnan(x) || std::isnan(y)) return std::isnan(x) && std::isnan(y);
  return std::memcmp(&x, &y, sizeof x) == 0;
}

const int NUM_PATHS = SHEWCHUK_PATH_NOT_FINITE + 1;
const char* const PATH_NAME[NUM_PATHS] = {"leaf", "zero products", "rechecked", "after",
                                          "not finite"};

// What was seen, per predicate.
struct Tally {
  long calls = 0;
  long differences = 0;
  long path[NUM_PATHS] = {};
  long stage[NUM_LIBRARY_STAGES] = {};
  long first_filter_evaluated = 0;
  // The recorded values of the first filter certify, and stage A did not
  // decide by the direct path: the guard failed.
  long guard_failed = 0;
  long estimate_not_finite = 0;
  long estimate_zero = 0;
  // A call that stage A decided although its recorded values do not
  // certify, in either build.
  long decided_without_certifying = 0;
};

Tally g_tally[NUM_PREDS];
bool g_expect_difference = false;

void print_call(const char* which, Pred pred, const HookedCall& call) {
  std::printf("    %-11s value %a, stage %s, path %s, evaluated 0x%x, first filter: estimate %a, "
              "bound %a\n",
              which, call.value,
              call.stage >= 0 && call.stage < NUM_LIBRARY_STAGES ? STAGE_NAME[call.stage] : "none",
              call.path >= 0 && call.path < NUM_PATHS ? PATH_NAME[call.path] : "none",
              static_cast<unsigned>(call.evaluated), call.estimate[STAGE_A], call.bound[STAGE_A]);
  (void)pred;
}

void compare(Pred pred, const double* c, const char* family) {
  Tally& tally = g_tally[pred];
  const HookedCall here = hooked_call(pred, c);
  double exchanged[MAX_COORDS];
  const double* second = c;
  if (g_expect_difference) {
    // NEGATIVE CONTROL: the x coordinates of the first two points exchanged.
    std::memcpy(exchanged, c, sizeof(double) * NUM_COORDS[pred]);
    exchanged[0] = c[DIMENSION[pred]];
    exchanged[DIMENSION[pred]] = c[0];
    second = exchanged;
  }
  const HookedCall other = other_form_call(pred, second);

  bool same = same_double(here.value, other.value) && here.stage == other.stage &&
              here.path == other.path && here.evaluated == other.evaluated &&
              here.certified == other.certified;
  for (int slot : FILTER_STAGES) {
    if (!here.saw(slot) || !other.saw(slot)) continue;
    same = same && same_double(here.estimate[slot], other.estimate[slot]) &&
           same_double(here.bound[slot], other.bound[slot]);
  }

  tally.calls++;
  if (here.path >= 0 && here.path < NUM_PATHS) tally.path[here.path]++;
  if (here.stage >= 0 && here.stage < NUM_LIBRARY_STAGES) tally.stage[here.stage]++;
  if (here.saw(STAGE_A)) {
    tally.first_filter_evaluated++;
    const double estimate = here.estimate[STAGE_A], bound = here.bound[STAGE_A];
    if (!std::isfinite(estimate)) tally.estimate_not_finite++;
    if (estimate == 0.0) tally.estimate_zero++;
    const bool direct = here.stage == STAGE_A && here.path == SHEWCHUK_PATH_LEAF;
    if (pred != ORIENT2D && recorded_values_certify(pred, STAGE_A, estimate, bound) && !direct) {
      tally.guard_failed++;
    }
  }
  // Stage A decided => the values its hook recorded certify, in both builds.
  for (const HookedCall* call : {&here, &other}) {
    if (pred != ORIENT2D && call->stage == STAGE_A &&
        !(call->saw(STAGE_A) &&
          recorded_values_certify(pred, STAGE_A, call->estimate[STAGE_A], call->bound[STAGE_A]))) {
      if (tally.decided_without_certifying++ < 3) {
        std::printf("DECIDED WITHOUT CERTIFYING %s (%s):", PRED_NAME[pred], family);
        print_case(pred, c);
        print_call(call == &here ? "this form" : "other form", pred, *call);
      }
    }
  }
  if (!same) {
    if (tally.differences++ < 3 && !g_expect_difference) {
      std::printf("DIFFERENCE %s (%s):", PRED_NAME[pred], family);
      print_case(pred, c);
      print_call("this form", pred, here);
      print_call("other form", pred, other);
    }
  }
}

// --- The directed families -------------------------------------------------

// A double with a random 53-bit significand and the binary exponent e, for
// every e a double can have: subnormal below -1022.
double with_any_exponent(Rng& rng, int e) {
  if (e >= -1022) return rng.with_exponent(e);
  // The exponent of the leading bit is e; the bits below 2^-1074 are lost.
  return std::ldexp(rng.with_exponent(0), e);
}

// Points with coordinates of magnitude 2^scale, the coordinates of point
// `far_point` larger by 2^far and the coordinates of axis `long_axis` of
// every point larger by 2^stretch. A coordinate that would not be finite is
// kept as the largest double.
void points(Rng& rng, Pred pred, int scale, int far_point, int far, int long_axis, int stretch,
            double* c) {
  const int dimension = DIMENSION[pred];
  for (int point = 0; point < NUM_POINTS[pred]; point++) {
    for (int axis = 0; axis < dimension; axis++) {
      int e = scale + (point == far_point ? far : 0) + (axis == long_axis ? stretch : 0);
      if (e > 1023) e = 1023;
      if (e < -1074) e = -1074;
      c[point * dimension + axis] = with_any_exponent(rng, e);
    }
  }
}

void directed(Pred pred, bool deep) {
  Rng rng(0x1f1a57f11fe2ull + static_cast<std::uint64_t>(pred));
  double c[MAX_COORDS];
  const int count = NUM_COORDS[pred];
  const int scale_step = deep ? 1 : 5;
  static const int FAR[] = {0, 1, 27, 60, 200, 500};
  // One point far from the others, at every scale. Around the scale at which
  // the guard of the first filter stops holding, the lifted coordinate of
  // the far point is what decides it.
  for (int scale = -1074; scale <= 1023; scale += scale_step) {
    for (int far : FAR) {
      for (int far_point = 0; far_point < NUM_POINTS[pred]; far_point++) {
        points(rng, pred, scale, far_point, far, -1, 0, c);
        compare(pred, c, "one point far");
      }
    }
  }
  // One axis longer than the others.
  for (int scale = -1074; scale <= 1023; scale += scale_step) {
    for (int stretch : FAR) {
      for (int long_axis = 0; long_axis < DIMENSION[pred]; long_axis++) {
        points(rng, pred, scale, -1, 0, long_axis, stretch, c);
        compare(pred, c, "one axis long");
      }
    }
  }
  // One point far along one axis.
  for (int scale = -1074; scale <= 1023; scale += 3 * scale_step) {
    for (int far_point = 0; far_point < NUM_POINTS[pred]; far_point++) {
      for (int long_axis = 0; long_axis < DIMENSION[pred]; long_axis++) {
        points(rng, pred, scale, far_point, 40, long_axis, 40, c);
        compare(pred, c, "one point far along one axis");
      }
    }
  }
  // Every coordinate with an exponent of its own, from windows of several
  // widths: the whole format, its two ends, and the middle.
  static const int WINDOW[][2] = {{-1074, 1023}, {-600, 600}, {-300, 300}, {-60, 60},
                                  {-8, 8},       {900, 1023}, {-1074, -900}};
  const long per_window = deep ? 200000 : 12000;
  for (const auto& window : WINDOW) {
    for (long i = 0; i < per_window; i++) {
      for (int k = 0; k < count; k++) {
        c[k] = with_any_exponent(rng, rng.range(window[0], window[1]));
      }
      compare(pred, c, "an exponent for every coordinate");
    }
  }
  // Small integers times a power of two: exact zeros of both signs,
  // repeated points, estimates that are exactly zero.
  for (int scale = -1074; scale <= 1020; scale += scale_step) {
    for (int repeat = 0; repeat < 8; repeat++) {
      for (int k = 0; k < count; k++) {
        c[k] = std::ldexp(static_cast<double>(rng.range(-2, 2)), scale);
        if (c[k] == 0.0 && rng.coin()) c[k] = -0.0;
      }
      compare(pred, c, "small integers");
    }
  }
  // A coordinate that is not finite.
  const double not_finite[] = {HUGE_VAL, -HUGE_VAL, std::nan("")};
  for (int scale = -1000; scale <= 1000; scale += 100) {
    for (int k = 0; k < count; k++) {
      for (double value : not_finite) {
        points(rng, pred, scale, -1, 0, -1, 0, c);
        c[k] = value;
        compare(pred, c, "not finite");
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  const char* tier_name = "quick";
  int only = -1;
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--predicate") == 0 && i + 1 < argc) {
      i++;
      for (int p = 0; p < NUM_PREDS; p++) {
        if (std::strcmp(argv[i], PRED_NAME[p]) == 0) only = p;
      }
      if (only < 0) {
        std::printf("unknown predicate '%s'\n", argv[i]);
        return 2;
      }
    } else if (std::strcmp(argv[i], "--expect-difference") == 0) {
      g_expect_difference = true;
    } else {
      tier_name = argv[i];
    }
  }
  const Tier* tier = find_tier(tier_name);
  if (!tier) {
    std::printf("usage: test_first_filter_forms [quick|deep] [--predicate NAME] "
                "[--expect-difference]\n");
    return 2;
  }
  const bool deep = std::strcmp(tier->name, "deep") == 0;
  auto selected = [only](Pred pred) { return only < 0 || pred == only; };

  const int this_form = shewchuk_hooked_first_filter_form;
  const int other_form = shewchuk_hooked_other_form_first_filter_form;
  std::printf("The first filter of insphere in the test-only build of this target: %s.\n"
              "In the second build: %s.\n",
              form_name(this_form), form_name(other_form));
  const bool this_scalar = this_form == SHEWCHUK_FIRST_FILTER_SCALAR;
  const bool other_scalar = other_form == SHEWCHUK_FIRST_FILTER_SCALAR;
  const bool forms_known = (this_form == SHEWCHUK_FIRST_FILTER_SCALAR ||
                            this_form == SHEWCHUK_FIRST_FILTER_PAIRS ||
                            this_form == SHEWCHUK_FIRST_FILTER_PAIRS_OF_SCALARS) &&
                           (other_form == SHEWCHUK_FIRST_FILTER_SCALAR ||
                            other_form == SHEWCHUK_FIRST_FILTER_PAIRS ||
                            other_form == SHEWCHUK_FIRST_FILTER_PAIRS_OF_SCALARS);
  if (!forms_known || this_scalar == other_scalar) {
    std::printf("FAIL: the two builds must be one scalar and one two-lane form; a comparison of "
                "a form with itself shows nothing\n");
    return 1;
  }
  if (g_expect_difference) {
    std::printf("NEGATIVE CONTROL: the second build gets every case with the x coordinates of "
                "its first two points exchanged.\n");
  }

  // The corpus.
  for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* c) {
    if (selected(generator.pred)) compare(generator.pred, c, generator.name.c_str());
  });
  // The corpus slice at every exponent of the format.
  const std::vector<SliceCase> slice = corpus_slice(25, only);
  for_each_rescaled_case(slice, deep ? 1 : 8,
                         [&](const SliceCase& one, const double* c, bool upper) {
                           compare(one.pred, c, upper ? "rescaled, upper sweep"
                                                      : "rescaled, lower sweep");
                         });
  // The constructed inputs.
  for (const FilterExtreme& extreme : FILTER_EXTREMES) {
    if (selected(extreme.pred)) compare(extreme.pred, extreme.coords, "extremes");
  }
  for (const FilterTie& tie : FILTER_TIES) {
    if (selected(tie.pred)) compare(tie.pred, tie.coords, "ties");
  }
  // The directed families.
  for (int p = 0; p < NUM_PREDS; p++) {
    if (selected(static_cast<Pred>(p))) directed(static_cast<Pred>(p), deep);
  }

  std::printf("%-9s %10s %11s | %9s %9s %9s %9s %10s | %12s %12s %9s %9s\n", "predicate", "calls",
              "differences", "leaf", "rechecked", "after", "not fin.", "zero prod.",
              "guard failed", "est. not fin.", "est. zero", "stage A");
  bool ok = true;
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(static_cast<Pred>(p))) continue;
    const Tally& tally = g_tally[p];
    std::printf("%-9s %10ld %11ld | %9ld %9ld %9ld %9ld %10ld | %12ld %12ld %9ld %9ld\n",
                PRED_NAME[p], tally.calls, tally.differences, tally.path[SHEWCHUK_PATH_LEAF],
                tally.path[SHEWCHUK_PATH_RECHECKED], tally.path[SHEWCHUK_PATH_AFTER],
                tally.path[SHEWCHUK_PATH_NOT_FINITE], tally.path[SHEWCHUK_PATH_ZERO_PRODUCTS],
                tally.guard_failed, tally.estimate_not_finite, tally.estimate_zero,
                tally.stage[STAGE_A]);
    if (g_expect_difference) {
      // The control: most cases must differ (an exchange of two coordinates
      // changes the estimate unless the two are equal).
      if (2 * tally.differences < tally.calls) {
        std::printf("FAIL: %s: the negative control was not detected on most cases\n",
                    PRED_NAME[p]);
        ok = false;
      }
      continue;
    }
    if (tally.differences != 0 || tally.decided_without_certifying != 0) ok = false;
    // The comparison must have had something to compare: every way through
    // the first filter, and for the predicate that has two forms also the
    // calls on which the guard fails (inside and outside the floating-point
    // domain).
    const bool reached = tally.calls > 0 && tally.path[SHEWCHUK_PATH_LEAF] > 0 &&
                         tally.path[SHEWCHUK_PATH_AFTER] > 0 &&
                         tally.path[SHEWCHUK_PATH_NOT_FINITE] > 0 &&
                         tally.estimate_not_finite > 0 && tally.estimate_zero > 0 &&
                         (p != INSPHERE ||
                          (tally.guard_failed > tally.path[SHEWCHUK_PATH_RECHECKED] &&
                           tally.path[SHEWCHUK_PATH_RECHECKED] > 0));
    if (!reached) {
      std::printf("FAIL: %s: the cases do not reach every kind of call the comparison is for\n",
                  PRED_NAME[p]);
      ok = false;
    }
  }
  if (g_expect_difference) {
    std::printf(ok ? "PASS: the negative control was detected\n"
                   : "FAIL: the negative control was not detected\n");
    return ok ? 0 : 1;
  }
  std::printf(ok ? "PASS: the two forms of the first filter return, decide and record the same, "
                   "bit for bit\n"
                 : "FAIL: the two forms of the first filter differ\n");
  return ok ? 0 : 1;
}
