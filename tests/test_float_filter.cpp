// Soundness of the binary32 filters of the experiment of issue 91
// (bench/float_filter.h, docs/float-filter.md). They are not part of the
// library.
//
//   test_float_filter [quick|deep] [--predicate NAME] [--json FILE] [--expect FILE]
//   test_float_filter [quick|deep] [--predicate NAME] --control NAME [--expect FILE]
//   test_float_filter kernels
//
// --json writes the table it prints (the counts and the "needs" of every
// section, predicate and variant) as JSON, and with it what the three
// negative controls catch, which it runs for that; bench/results/float-filter-
// soundness.json is that file for the quick tier, and tools/float_filter_table.py
// puts it into docs/float-filter.md.
//
// --expect FILE compares what this process computes with such a file: every
// row of every section, the counts of the binary64 rule, or the counts of the
// control, for the predicates it runs. A difference fails the test. That is
// how the registered tests are run, so the numbers of the page are what the
// tests compute on every platform, and a stale file is noticed.
//
// What the test does with one predicate does not depend on which other
// predicates the process runs: a run of all four is the four runs one after
// the other.
//
// A filter computes an estimate `det` of the determinant and an error bound
// `errbound` in binary32 and certifies the sign of `det` if |det| exceeds the
// bound and is finite. What its derivation claims is
//
//     |det - determinant| <= errbound     whenever det and errbound are finite,
//
// for every finite binary64 input, and that is what this test checks, at
// every evaluation, with the determinant computed exactly
// (exact_determinant.h, the oracle's big integers). No sign test could: a
// bound that is too small returns a wrong sign only on an input whose
// estimate has the wrong sign and still exceeds it. A certified sign must
// also be the exact sign, which follows from the claim and is checked
// separately. And no evaluation may have |det| > errbound with a det that is
// not finite: the page says that the comparison alone refuses whatever has
// overflowed.
//
// The variants (bench/float_filter.h): D, the differences taken in binary64
// and converted; C, the coordinates converted once after an origin has been
// subtracted in binary64, with three origins: the centre of the bounding box
// of the points at hand, zero (no re-centring at all), and a point far away,
// where the conversion error of the coordinates is the whole error.
//
// Inputs:
//   corpus      the corpus of the tier (inside the exponent range of the 1996
//               paper, which reaches far beyond that of binary32);
//   as floats   a quarter of it with every coordinate rounded to binary32:
//               data whose near-degeneracies sit at the binary32 rounding
//               level;
//   sweep       a slice of the corpus rescaled so that its largest coordinate
//               has the binary exponent T, for every T from -175 to 140:
//               across the whole exponent range of binary32 and out of it at
//               both ends, where conversions and products underflow, become
//               subnormal, and overflow;
//   exponents   two random families in which the coordinates of an axis, or
//               every coordinate, have exponents of their own from that
//               range: huge differences next to tiny ones;
//   streams     every predicate call of Delaunay triangulations of the
//               point-set families of point_sets.h, as they are and rounded
//               to binary32, with one origin per point set for variant C;
//   directed    inputs aimed at the two terms of the bound, each followed by
//               a hill climb: coordinates half a unit in the last place away
//               from binary32 numbers just above a power of two, so that
//               every conversion has nearly the largest error it can have,
//               with the last point at the origin (the first term, variant
//               D), or all close to one power of two, so that the narrowed
//               differences cancel (the conversion term, variant C with the
//               origin at zero). Random inputs leave half of the first term
//               of incircle and insphere unused; these do not.
// It prints, per predicate and variant, the largest share of its bound that
// an evaluation needs.
//
// The library's first filter as a batch kernel would run it (the binary64
// rule of float_filter.h) is checked on the corpus too: its estimate and
// error bound are the library's, bit for bit (the hooks of the test-only
// build record them), and what it certifies is the exact sign, also on the
// corpus slice rescaled over the whole exponent range of binary64.
//
// --control NAME is a NEGATIVE CONTROL: the same checks with one constant of
// the filters made too small, which must be caught for every predicate.
//   relative    the constant c of the permanent divided by 2 (insphere: by 4)
//   narrowing   the constant K of the conversion error divided by 2 (incircle
//               and insphere: by 4)
//   underflow   no allowance for underflow: alpha without its 2^-148 (D) or
//               2^-146 (C), and tau = 0
//
// `kernels` compares the batch kernels (bench/float_filter_kernels.h) with
// the scalar filters, verdict by verdict.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "check.h"
#include "corpus.h"
#include "delaunay.h"
#include "exact_determinant.h"
#include "float_filter.h"
#include "float_filter_kernels.h"
#include "generators.h"
#include "hooked_filters.h"
#include "implementations.h"
#include "oracle.h"
#include "point_sets.h"
#include "predicate_ids.h"
#include "predicate_tap.h"
#include "stages.h"
#include "width.h"

using namespace shewchuk_test;
namespace ff = shewchuk_bench::float_filter;

namespace {

enum Variant { VARIANT_D, VARIANT_C_CENTRE, VARIANT_C_ZERO, VARIANT_C_FAR, NUM_VARIANTS };
const char* const VARIANT_NAME[NUM_VARIANTS] = {"D", "C centre", "C zero", "C far"};

// The constants the filters are run with: those of float_filter.h, or a
// negative control's.
struct Settings {
  ff::Constants constants[NUM_PREDS];
  float alpha_differences = ff::ALPHA_DIFFERENCES;
  float alpha_floor = ff::ALPHA_FLOOR;

  Settings() {
    for (int p = 0; p < NUM_PREDS; p++) constants[p] = ff::constants_of(static_cast<Pred>(p));
  }
  // alpha_of_radius() with this floor.
  float alpha_of_radius(float radius) const { return radius * ff::ALPHA_PER_RADIUS + alpha_floor; }
};

// What is counted per predicate and variant in one section.
struct Row {
  long evaluations = 0;
  long not_finite = 0;  // det or errbound is an infinity or a NaN: the filter refuses
  long certified = 0;
  long violations = 0;   // finite, and |det - determinant| > errbound
  long wrong_signs = 0;  // certified, and not the exact sign
  // det is not finite and |det| > errbound all the same: only the second
  // test of verdict_of(), that |det| is finite, refuses. Section 6 of the
  // page says that this cannot happen (that test is redundant).
  long refused_by_finite_test_only = 0;
  // Among the finite evaluations: the largest |det - determinant| / errbound.
  double largest_needed = 0.0;
  std::string largest_where;
};

struct Section {
  const char* name;
  Row rows[NUM_PREDS][NUM_VARIANTS];
  long cases[NUM_PREDS] = {};
  explicit Section(const char* section_name) : name(section_name) {}
};

// Checks one evaluation of a filter against the exact determinant.
void check(Row& row, Pred pred, const ff::Evaluation& e, const ExactNumber& determinant,
           const char* where, const double* c) {
  row.evaluations++;
  if (e.verdict != ff::CANNOT_TELL) {
    row.certified++;
    if (e.verdict != determinant.mantissa.sign()) {
      if (row.wrong_signs++ < 2) {
        std::printf("WRONG SIGN %s (%s): certified %d, the exact sign is %d, input:",
                    PRED_NAME[pred], where, e.verdict, determinant.mantissa.sign());
        print_case(pred, c);
      }
    }
  }
  if (!std::isfinite(e.det) || !std::isfinite(e.errbound)) {
    row.not_finite++;
    if (std::fabs(e.det) > e.errbound) row.refused_by_finite_test_only++;
    return;
  }
  // A finite error bound is at least tau, or zero in the control without it.
  const FilterError error = filter_error(static_cast<double>(e.det), static_cast<double>(e.errbound),
                                         0.0, determinant);
  if (e.errbound < 0.0f || error.against_bound > 0) {
    if (row.violations++ < 2) {
      std::printf("VIOLATION %s (%s): det %a, errbound %a, |det - determinant| / errbound = %.6g, "
                  "input:",
                  PRED_NAME[pred], where, static_cast<double>(e.det),
                  static_cast<double>(e.errbound), error.ratio);
      print_case(pred, c);
    }
  }
  if (error.ratio > row.largest_needed) {
    row.largest_needed = error.ratio;
    row.largest_where = where;
  }
}

// Calls of variant C whose narrowed coordinates exceeded the radius they were
// given: the filter's precondition was not met, which is an error of this
// test and not of the filter. (It happened while the test was written: the
// orient2d calls a triangulation in space makes on projections of its points
// were narrowed with the origin of another axis, and the check below
// reported them as violations of the bound.)
long g_radius_exceeded = 0;

// Variant C on the binary64 coordinates of one call, narrowed around
// `origin`, with the alpha of a radius that bounds them: `radius`, or their
// own largest magnitude if `radius` is negative.
ff::Evaluation variant_c(const Settings& settings, Pred pred, const double* c, const double* origin,
                         float radius) {
  float narrowed[MAX_COORDS];
  const float largest = ff::narrow_call(pred, c, origin, narrowed);
  if (radius >= 0.0f && largest > radius) g_radius_exceeded++;
  return ff::filter_c(pred, narrowed, settings.alpha_of_radius(radius < 0.0f ? largest : radius),
                      settings.constants[pred]);
}

// One call that is a point set of its own: variant D, and variant C with the
// three origins.
void examine(Section& section, const Settings& settings, Pred pred, const double* c,
             const char* where, long index) {
  section.cases[pred]++;
  const ExactNumber determinant = exact_determinant(pred, c);
  check(section.rows[pred][VARIANT_D], pred,
        ff::filter_d(pred, c, settings.constants[pred], settings.alpha_differences), determinant,
        where, c);

  const int dimension = DIMENSION[pred];
  double low[3], high[3], centre[3], zero[3] = {0.0, 0.0, 0.0}, far[3];
  ff::bounding_box(c, NUM_POINTS[pred], dimension, low, high);
  double extent = 0.0;
  for (int axis = 0; axis < dimension; axis++) {
    centre[axis] = ff::centre_of(low[axis], high[axis]);
    extent = std::max(extent, high[axis] - low[axis]);
  }
  // Far: 2^2 to 2^15 extents away along every axis.
  const double distance = std::ldexp(extent > 0.0 ? extent : 1.0, 2 + static_cast<int>(index % 14));
  for (int axis = 0; axis < dimension; axis++) far[axis] = centre[axis] - distance;
  check(section.rows[pred][VARIANT_C_CENTRE], pred, variant_c(settings, pred, c, centre, -1.0f),
        determinant, where, c);
  check(section.rows[pred][VARIANT_C_ZERO], pred, variant_c(settings, pred, c, zero, -1.0f),
        determinant, where, c);
  check(section.rows[pred][VARIANT_C_FAR], pred, variant_c(settings, pred, c, far, -1.0f),
        determinant, where, c);
}

void print_section(const Section& section, int only) {
  bool any = false;
  for (int p = 0; p < NUM_PREDS; p++) any = any || section.cases[p] > 0;
  if (!any) return;  // a negative control leaves out the sections that cannot catch it
  std::printf("\n--- %s\n%-9s %-9s %11s %11s %11s %10s %11s %9s  %s\n", section.name, "predicate",
              "variant", "evaluations", "not finite", "certified", "violations", "wrong signs",
              "needs", "where (needs)");
  for (int p = 0; p < NUM_PREDS; p++) {
    if (only >= 0 && p != only) continue;
    for (int variant = 0; variant < NUM_VARIANTS; variant++) {
      const Row& row = section.rows[p][variant];
      if (row.evaluations == 0) continue;
      std::printf("%-9s %-9s %11ld %11ld %11ld %10ld %11ld %9.6f  %s\n", PRED_NAME[p],
                  VARIANT_NAME[variant], row.evaluations, row.not_finite, row.certified,
                  row.violations, row.wrong_signs, row.largest_needed, row.largest_where.c_str());
    }
  }
}

// ---------------------------------------------------------------------------
// The result file (--json), and the comparison with one (--expect). A row is
// one JSON object on a line of its own, written and compared as text: the
// file is what this program wrote.
// ---------------------------------------------------------------------------
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))  // the compiler checks the arguments against the format
#endif
std::string formatted(const char* format, ...) {
  char buffer[1024];
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(buffer, sizeof buffer, format, arguments);
  va_end(arguments);
  return buffer;
}

// How the rows of one predicate begin, in every array of the file.
std::string rows_of_predicate(int pred) {
  return formatted("{\"predicate\": \"%s\", ", PRED_NAME[pred]);
}

// The rows of one section for one predicate: one per variant it evaluated.
std::vector<std::string> section_rows(const Section& section, int pred) {
  std::vector<std::string> rows;
  for (int variant = 0; variant < NUM_VARIANTS; variant++) {
    const Row& row = section.rows[pred][variant];
    if (row.evaluations == 0) continue;
    rows.push_back(rows_of_predicate(pred) +
                   formatted("\"variant\": \"%s\", \"evaluations\": %ld, \"not_finite\": %ld, "
                             "\"certified\": %ld, \"violations\": %ld, \"wrong_signs\": %ld, "
                             "\"needs\": %.6f, \"where\": \"%s\"}",
                             VARIANT_NAME[variant], row.evaluations, row.not_finite, row.certified,
                             row.violations, row.wrong_signs, row.largest_needed,
                             row.largest_where.c_str()));
  }
  return rows;
}

std::string section_opening(const Section& section) {
  return formatted("{\"section\": \"%s\", \"rows\": [", section.name);
}
const char* const DOUBLE_RULE_OPENING = "\"double_rule_by_predicate\": [";
const char* const CONTROLS_OPENING = "\"controls\": [";

// One array of the file: `opening`, its rows one per line, the closing bracket.
void write_rows(std::FILE* out, const char* indent, const std::string& opening,
                const std::vector<std::string>& rows, const char* closing) {
  std::fprintf(out, "%s%s\n", indent, opening.c_str());
  for (std::size_t i = 0; i < rows.size(); i++) {
    std::fprintf(out, "%s  %s%s\n", indent, rows[i].c_str(), i + 1 < rows.size() ? "," : "");
  }
  std::fprintf(out, "%s%s\n", indent, closing);
}

// The file a run is compared with (--expect).
struct ExpectedFile {
  std::string path, text;
  long differences = 0;

  bool read(const char* file_path) {
    path = file_path;
    std::FILE* in = std::fopen(file_path, "rb");
    if (!in) return false;
    char buffer[65536];
    std::size_t count;
    while ((count = std::fread(buffer, 1, sizeof buffer, in)) > 0) text.append(buffer, count);
    std::fclose(in);
    return true;
  }

  // The rows this process computed for the array that starts with `opening`
  // must be the rows the file has there that begin with `mine`: each of them
  // is in the file, and the file has no other. (No row and no section name
  // contains a bracket, so the array ends at the next one.)
  void compare(const std::string& opening, const std::string& mine,
               const std::vector<std::string>& rows) {
    const std::size_t start = text.find(opening);
    const std::size_t end = start == std::string::npos ? start : text.find(']', start + opening.size());
    if (end == std::string::npos) {
      differences++;
      std::printf("NOT IN %s: %s\n", path.c_str(), opening.c_str());
      return;
    }
    const std::string block = text.substr(start, end - start);
    for (const std::string& row : rows) {
      if (block.find(row) == std::string::npos) {
        differences++;
        std::printf("NOT IN %s, under %s\n  computed: %s\n", path.c_str(), opening.c_str(),
                    row.c_str());
      }
    }
    std::size_t in_file = 0;
    for (std::size_t at = block.find(mine); at != std::string::npos; at = block.find(mine, at + 1)) {
      in_file++;
    }
    if (in_file != rows.size()) {
      differences++;
      std::printf("%s has %zu rows that begin with %s under %s, this run computed %zu\n",
                  path.c_str(), in_file, mine.c_str(), opening.c_str(), rows.size());
    }
  }
};

long violations_of(const Section& section, int pred, int variant) {
  const Row& row = section.rows[pred][variant];
  return row.violations + row.wrong_signs;
}

// ---------------------------------------------------------------------------
// The exponent families: coordinates with exponents from the whole range of
// binary32 and a little beyond, full 53-bit significands.
// ---------------------------------------------------------------------------
const int LOWEST_EXPONENT = -175, HIGHEST_EXPONENT = 140;

// Every coordinate of an axis has the same exponent, the axes have their own:
// differences of very different sizes whose products still stay in range
// often enough.
void axes_case(Rng& rng, Pred pred, double* c) {
  int exponent[3];
  for (int axis = 0; axis < 3; axis++) {
    // Mostly small, so that products of up to five of them do not overflow.
    exponent[axis] = rng.below(4) == 0 ? rng.range(LOWEST_EXPONENT, 127 / DEGREE[pred])
                                       : rng.range(LOWEST_EXPONENT, 20);
  }
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    c[i] = rng.with_exponent(exponent[i % DIMENSION[pred]]);
  }
}

// Every coordinate has an exponent of its own, from a list around the places
// where binary32 conversions and products change behaviour; a third of the
// coordinates are zero or repeat another one.
void spikes_case(Rng& rng, Pred pred, double* c) {
  static const int EXPONENTS[] = {-170, -151, -150, -149, -148, -140, -127, -126, -125, -100,
                                  -75,  -64,  -50,  -40,  -30,  -20,  -10,  -1,   0,    1,
                                  10,   20,   30,   40,   50,   63,   64,   100,  126,  127};
  const int count = static_cast<int>(sizeof EXPONENTS / sizeof EXPONENTS[0]);
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    const std::uint64_t kind = rng.below(6);
    if (kind == 0) {
      c[i] = 0.0;
    } else if (kind == 1 && i > 0) {
      c[i] = c[rng.below(static_cast<std::uint64_t>(i))];
    } else {
      c[i] = rng.with_exponent(EXPONENTS[rng.below(static_cast<std::uint64_t>(count))]);
    }
  }
}

// ---------------------------------------------------------------------------
// Directed inputs: every conversion with nearly the largest error it can have
// ---------------------------------------------------------------------------

// The binary64 number furthest from the binary32 number f, on the side
// `direction` (+1 or -1), that still converts to f: f plus or minus half a
// unit in the last place of f, less 2^-27 of that half. (Right below a power
// of two the binary32 numbers lie half as far apart; the callers do not go
// there.)
double just_inside(float f, int direction) {
  int exponent;
  std::frexp(f, &exponent);  // |f| = m 2^exponent with 0.5 <= m < 1
  const double half_unit = std::ldexp(1.0, exponent - 25);
  return static_cast<double>(f) + direction * half_unit * (1.0 - 0x1p-27);
}

// A binary32 number 2^exponent (1 + k 2^-23) with 1 <= k <= largest: its
// significand is just above 1, where half a unit in the last place is the
// largest share of the number that it can be.
float just_above_a_power_of_two(Rng& rng, int exponent, int largest) {
  return std::ldexp(1.0f + static_cast<float>(rng.range(1, largest)) * 0x1p-23f, exponent);
}

// Aimed at the first term of the bound, through variant D: the last point
// is the origin, so that every difference is a coordinate and no binary64
// subtraction rounds, and every other coordinate converts with nearly the
// largest relative error. Signs, sides and low bits are random: the hill
// climb aligns them.
void aligned_case(Rng& rng, Pred pred, double* c) {
  static const int LARGEST[] = {8, 64, 4096};
  const int exponent = rng.range(-8, 8);
  const int moving = NUM_COORDS[pred] - DIMENSION[pred];
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    if (i >= moving) {
      c[i] = 0.0;
      continue;
    }
    // One draw per statement: the order in which the arguments of a call are
    // evaluated is the compiler's choice, and the cases must be the same
    // with every compiler.
    const int own_exponent = exponent + rng.range(-1, 1);
    const int largest = LARGEST[rng.below(3)];
    float f = just_above_a_power_of_two(rng, own_exponent, largest);
    if (rng.coin()) f = -f;
    const int side = rng.coin() ? 1 : -1;
    c[i] = just_inside(f, side);
  }
}

// Aimed at the conversion term, through variant C with the origin at zero:
// every coordinate is 2^k (1 + m 2^-23) plus or minus almost half a unit in
// the last place, with small m. The narrowed differences are then small
// multiples of the unit 2^(k - 23), they cancel, while the differences
// themselves are off by up to one unit: the points are far from their
// origin, measured in their own extent.
void cancelling_case(Rng& rng, Pred pred, double* c) {
  static const int SPAN[] = {1, 2, 4, 16, 256, 4096};
  const int exponent = rng.range(-20, 60);
  const int span = SPAN[rng.below(6)];
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    // One draw per statement, as in aligned_case().
    const float f = just_above_a_power_of_two(rng, exponent, span);
    const int side = rng.coin() ? 1 : -1;
    c[i] = just_inside(f, side);
  }
}

// The share of its bound that variant D, or variant C with the origin at
// zero, needs on one call (rounded: it only steers the search); 0 if the
// evaluation is not finite.
double needed_by(const Settings& settings, Pred pred, const double* c, Variant variant) {
  const double zero[3] = {0.0, 0.0, 0.0};
  const ff::Evaluation e =
      variant == VARIANT_D
          ? ff::filter_d(pred, c, settings.constants[pred], settings.alpha_differences)
          : variant_c(settings, pred, c, zero, -1.0f);
  if (!std::isfinite(e.det) || !std::isfinite(e.errbound) || !(e.errbound > 0.0f)) return 0.0;
  return filter_error(static_cast<double>(e.det), static_cast<double>(e.errbound), 0.0,
                      exact_determinant(pred, c))
      .ratio;
}

// A hill climb on one call: one of its first `movable` coordinates moves to
// a neighbouring binary32 number (and stays just inside the interval that
// converts to it), changes the side it lies on, or changes its sign; the
// move is kept if the variant then needs more of its bound.
void climb(Rng& rng, const Settings& settings, Pred pred, Variant variant, int movable, int steps,
           double* c) {
  static const int DISTANCE[] = {1, 1, 2, 3, 7, 16, 64, 300, 1000, 3000, 20000};
  double best = needed_by(settings, pred, c, variant);
  for (int step = 0; step < steps; step++) {
    const int i = static_cast<int>(rng.below(static_cast<std::uint64_t>(movable)));
    const double old = c[i];
    float f = static_cast<float>(old);
    int direction = old > static_cast<double>(f) ? 1 : -1;
    const std::uint64_t move = rng.below(4);
    if (move == 0) {
      direction = -direction;
    } else if (move == 1) {
      f = -f;
      direction = -direction;
    } else {
      // The next or an earlier binary32 number of the same sign: their bit
      // patterns are consecutive integers.
      std::uint32_t bits;
      std::memcpy(&bits, &f, sizeof bits);
      const std::uint32_t distance =
          static_cast<std::uint32_t>(DISTANCE[rng.below(sizeof DISTANCE / sizeof DISTANCE[0])]);
      bits = rng.coin() ? bits + distance : bits - distance;
      std::memcpy(&f, &bits, sizeof f);
      if (!std::isfinite(f) || f == 0.0f) continue;
    }
    // Not to the side of a power of two on which the interval is half as wide.
    int exponent;
    if (std::frexp(std::fabs(f), &exponent) == 0.5f && (direction < 0) == (f > 0.0f)) continue;
    c[i] = just_inside(f, direction);
    const double needed = needed_by(settings, pred, c, variant);
    if (needed > best) {
      best = needed;
    } else {
      c[i] = old;
    }
  }
}

// What the directed inputs must reach, per predicate: the share of its bound
// that the worst evaluation of variant D, and of variant C with the origin
// at zero, needs. A tenth or so below what they do reach in the quick tier
// (docs/float-filter.md, section 8, has the numbers); the divisors of the
// negative controls rest on it.
const double DIRECTED_NEEDS[NUM_PREDS][2] = {{0.95, 0.65}, {0.60, 0.55}, {0.55, 0.28}, {0.35, 0.28}};

// What a negative control divides its constant by, per predicate: the
// smallest power of two for which these inputs catch it. Without the
// directed inputs c had to be divided by 8 and K by 256.
const float RELATIVE_DIVISOR[NUM_PREDS] = {2.0f, 2.0f, 2.0f, 4.0f};
const float NARROWING_DIVISOR[NUM_PREDS] = {2.0f, 2.0f, 4.0f, 4.0f};

// The two directed families for one predicate: random cases, then a hill
// climb from each of the few that need the most of the bound. Every case,
// drawn or climbed to, is examined like any other input.
void run_directed(Section& section, const Settings& settings, Pred pred, bool deep) {
  const long count = deep ? 20000 : 3000;
  const int steps = deep ? 20000 : 2500;
  const std::size_t num_starts = 4;
  struct Family {
    const char* name;
    const char* climbed;
    void (*draw)(Rng&, Pred, double*);
    Variant variant;
    int movable;
  };
  const Family families[] = {
      {"aligned", "aligned, climbed", aligned_case, VARIANT_D, NUM_COORDS[pred] - DIMENSION[pred]},
      {"cancelling", "cancelling, climbed", cancelling_case, VARIANT_C_ZERO, NUM_COORDS[pred]}};
  struct Start {
    double needed;
    double c[MAX_COORDS];
  };
  std::uint64_t seed = 0x6469726563746564ull + static_cast<std::uint64_t>(pred);
  for (const Family& family : families) {
    Rng rng(seed);
    seed += 0x100;
    std::vector<Start> starts;  // the num_starts cases that need the most, the first the most
    for (long i = 0; i < count; i++) {
      Start start;
      family.draw(rng, pred, start.c);
      examine(section, settings, pred, start.c, family.name, i);
      start.needed = needed_by(settings, pred, start.c, family.variant);
      std::size_t place = starts.size();
      while (place > 0 && starts[place - 1].needed < start.needed) place--;
      if (place < num_starts) {
        starts.insert(starts.begin() + static_cast<std::ptrdiff_t>(place), start);
        if (starts.size() > num_starts) starts.pop_back();
      }
    }
    for (Start& start : starts) {
      climb(rng, settings, pred, family.variant, family.movable, steps, start.c);
      examine(section, settings, pred, start.c, family.climbed, 0);
    }
  }
}

// ---------------------------------------------------------------------------
// Delaunay call streams
// ---------------------------------------------------------------------------

// Hands every call of a triangulation to the library and checks the filters
// on the calls of one predicate: variant D, and variant C with the origin of
// the whole point set (its box centre, and a point 2^10 extents away).
class StreamChecker : public PredicateTap {
 public:
  StreamChecker(Section& section, const Settings& settings, int only, const char* where,
                const std::vector<double>& points, int dimension)
      : section_(section),
        settings_(settings),
        only_(only),
        dimension_(dimension),
        where_(where),
        library_(*find_implementation("library")) {
    const long count = static_cast<long>(points.size()) / dimension;
    double low[3], high[3];
    ff::bounding_box(points.data(), count, dimension, low, high);
    double extent = 0.0;
    for (int axis = 0; axis < dimension; axis++) extent = std::max(extent, high[axis] - low[axis]);
    for (int axis = 0; axis < dimension; axis++) {
      centre_[axis] = ff::centre_of(low[axis], high[axis]);
      far_[axis] = centre_[axis] - std::ldexp(extent, 10);
    }
    // The radius of the set for each origin: the largest narrowed magnitude.
    for (long i = 0; i < count * dimension; i++) {
      const double x = points[static_cast<std::size_t>(i)];
      radius_centre_ = std::max(radius_centre_,
                                std::fabs(ff::narrow_coordinate(x, centre_[i % dimension])));
      radius_far_ =
          std::max(radius_far_, std::fabs(ff::narrow_coordinate(x, far_[i % dimension])));
    }
  }

  double call(Pred pred, const double* c) override {
    const double value = library_.call(pred, c);
    // A triangulation in space makes a few orient2d calls on projections of
    // its points while it looks for its first three: they are not calls on
    // this point set, and its origin is not theirs.
    if ((only_ >= 0 && pred != only_) || DIMENSION[pred] != dimension_) return value;
    section_.cases[pred]++;
    const ExactNumber determinant = exact_determinant(pred, c);
    if (sign_of(value) != determinant.mantissa.sign()) library_wrong++;
    check(section_.rows[pred][VARIANT_D], pred,
          ff::filter_d(pred, c, settings_.constants[pred], settings_.alpha_differences),
          determinant, where_, c);
    check(section_.rows[pred][VARIANT_C_CENTRE], pred,
          variant_c(settings_, pred, c, centre_, radius_centre_), determinant, where_, c);
    check(section_.rows[pred][VARIANT_C_FAR], pred,
          variant_c(settings_, pred, c, far_, radius_far_), determinant, where_, c);
    return value;
  }

  long library_wrong = 0;

 private:
  Section& section_;
  const Settings& settings_;
  int only_;
  int dimension_;
  const char* where_;
  const Implementation& library_;
  double centre_[3] = {}, far_[3] = {};
  float radius_centre_ = 0.0f, radius_far_ = 0.0f;
};

// Triangulates every point-set family of the dimensions of the selected
// predicates, as it is and with every coordinate rounded to binary32.
// Returns false if a triangulation fails.
bool run_streams(Section& section, const Settings& settings, int only, bool deep,
                 long* library_wrong) {
  bool ok = true;
  for (int dimension = 2; dimension <= 3; dimension++) {
    if (only >= 0 && DIMENSION[only] != dimension) continue;
    const long count = dimension == 2 ? (deep ? 20000 : 2000) : (deep ? 4000 : 400);
    for (const PointSetFamily& family : all_point_set_families()) {
      if (!point_set_family_exists(family.name, dimension)) continue;
      for (int as_floats = 0; as_floats < 2; as_floats++) {
        std::vector<double> points = make_point_set(family.name, dimension, count, 91);
        if (as_floats) {
          for (double& x : points) x = static_cast<double>(static_cast<float>(x));
        }
        const std::string where = std::string("delaunay") + (dimension == 2 ? "2d_" : "3d_") +
                                  family.name + (as_floats ? "_as_floats" : "");
        StreamChecker checker(section, settings, only, where.c_str(), points, dimension);
        set_predicate_tap(&checker);
        AnyDelaunay triangulation(
            dimension, tap_implementation(), points.data(),
            delaunay_insertion_order(points.data(), static_cast<long>(points.size()) / dimension,
                                     dimension, 91));
        const bool built = triangulation.run();
        set_predicate_tap(nullptr);
        *library_wrong += checker.library_wrong;
        if (!built) {
          std::printf("ERROR: %s: %s\n", where.c_str(), triangulation.error().c_str());
          ok = false;
        }
      }
    }
  }
  return ok;
}

// ---------------------------------------------------------------------------
// The binary64 batch rule against the library's first filter
// ---------------------------------------------------------------------------
struct DoubleRule {
  long cases = 0, certified = 0, wrong_signs = 0;
  long differs_from_library = 0;   // det or errbound is not the library's, bit for bit
  long library_first_filter = 0;   // decided by the library's first test (stage A0 or A)
  long certified_not_library = 0;  // certified, and the library decides the call elsewhere
};

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; }

void examine_double_rule(DoubleRule& rule, Pred pred, const double* c, bool compare_values) {
  rule.cases++;
  const ff::DoubleEvaluation e = ff::filter_double(pred, c);
  const HookedCall call = hooked_call(pred, c);
  if (compare_values && (!same_bits(e.det, call.estimate[STAGE_A]) ||
                         !same_bits(e.errbound, call.bound[STAGE_A]))) {
    rule.differs_from_library++;
  }
  const bool first_filter = call.stage == STAGE_A0 || call.stage == STAGE_A;
  if (first_filter) rule.library_first_filter++;
  if (e.verdict != ff::CANNOT_TELL) {
    rule.certified++;
    if (e.verdict != oracle_sign(pred, c)) rule.wrong_signs++;
    if (!first_filter) rule.certified_not_library++;
  }
}

// The counts of the rule on the corpus and on the rescaled slice, as the
// fields of a JSON object.
std::string double_rule_fields(const DoubleRule& corpus, const DoubleRule& rescaled) {
  return formatted("\"corpus_cases\": %ld, \"corpus_certified\": %ld, \"library_first_test\": %ld, "
                   "\"values_differing_from_the_library\": %ld, "
                   "\"certified_that_the_library_decides_elsewhere\": %ld, "
                   "\"corpus_wrong_signs\": %ld, \"rescaled_cases\": %ld, "
                   "\"rescaled_certified\": %ld, \"rescaled_wrong_signs\": %ld}",
                   corpus.cases, corpus.certified, corpus.library_first_filter,
                   corpus.differs_from_library, corpus.certified_not_library, corpus.wrong_signs,
                   rescaled.cases, rescaled.certified, rescaled.wrong_signs);
}

DoubleRule sum_of(const DoubleRule* rules) {
  DoubleRule total;
  for (int p = 0; p < NUM_PREDS; p++) {
    total.cases += rules[p].cases;
    total.certified += rules[p].certified;
    total.wrong_signs += rules[p].wrong_signs;
    total.differs_from_library += rules[p].differs_from_library;
    total.library_first_filter += rules[p].library_first_filter;
    total.certified_not_library += rules[p].certified_not_library;
  }
  return total;
}

// ---------------------------------------------------------------------------
// The batch kernels against the scalar filters
// ---------------------------------------------------------------------------

// Collects calls of one predicate and compares the verdicts of the three
// kernels with those of the scalar filters, in batches whose length is not a
// multiple of the vector length.
class KernelBatch {
 public:
  explicit KernelBatch(Pred pred) : pred_(pred) {}

  void add(const double* c) {
    for (int k = 0; k < NUM_COORDS[pred_]; k++) calls_.push_back(c[k]);
    if (calls_.size() >= static_cast<std::size_t>(BATCH * NUM_COORDS[pred_])) flush();
  }

  void flush() {
    const int coords = NUM_COORDS[pred_], dimension = DIMENSION[pred_];
    const std::size_t count = calls_.size() / static_cast<std::size_t>(coords);
    if (count == 0) return;
    // A stride larger than the batch: the columns are not back to back.
    const std::size_t stride = count + 3;
    std::vector<double> soa(stride * static_cast<std::size_t>(coords), 0.0);
    std::vector<float> narrowed(soa.size(), 0.0f), alpha(count), scalar_narrowed(soa.size(), 0.0f);
    for (std::size_t i = 0; i < count; i++) {
      for (int k = 0; k < coords; k++) {
        soa[static_cast<std::size_t>(k) * stride + i] = calls_[i * static_cast<std::size_t>(coords) + static_cast<std::size_t>(k)];
      }
    }
    // Variant C: one origin per axis for the whole batch, the centre of its
    // box; the columns are narrowed by the kernel.
    float radius = 0.0f, scalar_radius = 0.0f;
    for (int k = 0; k < coords; k++) {
      const double* column = soa.data() + static_cast<std::size_t>(k) * stride;
      double low = column[0], high = column[0];
      for (std::size_t i = 1; i < count; i++) {
        low = std::min(low, column[i]);
        high = std::max(high, column[i]);
      }
      // One origin per axis: that of the first point's column of that axis.
      if (k < dimension) origin_[k] = ff::centre_of(low, high);
      float* out = narrowed.data() + static_cast<std::size_t>(k) * stride;
      radius = std::max(radius, ff::narrow_column(column, count, origin_[k % dimension], out));
      for (std::size_t i = 0; i < count; i++) {
        const float x = ff::narrow_coordinate(column[i], origin_[k % dimension]);
        scalar_narrowed[static_cast<std::size_t>(k) * stride + i] = x;
        scalar_radius = std::max(scalar_radius, std::fabs(x));
      }
    }
    // The kernel's largest magnitude is the scalar one unless a narrowed
    // value is a NaN (which no finite input with a finite origin gives): a
    // maximum with a NaN is not the same number in the two.
    bool any_nan = false;
    for (const float x : scalar_narrowed) any_nan = any_nan || std::isnan(x);
    if (std::memcmp(narrowed.data(), scalar_narrowed.data(), narrowed.size() * sizeof(float)) != 0 ||
        (!any_nan && radius != scalar_radius)) {
      narrow_differences++;
    }
    if (!any_nan) radii_compared++;
    // alpha of each call: of the largest magnitude among its own narrowed
    // coordinates (the radius of the batch would do, but one coordinate
    // outside the range of binary32 would then make the whole batch refuse).
    for (std::size_t i = 0; i < count; i++) {
      float largest = 0.0f;
      for (int k = 0; k < coords; k++) {
        largest = ff::lane_max(largest, std::fabs(narrowed[static_cast<std::size_t>(k) * stride + i]));
      }
      alpha[i] = ff::alpha_of_radius(largest);
    }

    std::vector<signed char> from_double(count, 99), from_d(count, 99), from_c(count, 99);
    ff::batch_double(pred_, soa.data(), stride, count, from_double.data());
    ff::batch_d(pred_, soa.data(), stride, count, from_d.data());
    ff::batch_c(pred_, narrowed.data(), stride, alpha.data(), count, from_c.data());
    for (std::size_t i = 0; i < count; i++) {
      const double* c = calls_.data() + i * static_cast<std::size_t>(coords);
      float call[MAX_COORDS];
      for (int k = 0; k < coords; k++) call[k] = narrowed[static_cast<std::size_t>(k) * stride + i];
      const int expected_double = ff::filter_double(pred_, c).verdict;
      const int expected_d = ff::filter_d(pred_, c).verdict;
      const int expected_c = ff::filter_c(pred_, call, alpha[i]).verdict;
      if (from_double[i] != expected_double || from_d[i] != expected_d || from_c[i] != expected_c) {
        if (differences++ < 3) {
          std::printf("KERNEL DIFFERS %s: double %d (scalar %d), D %d (%d), C %d (%d), input:",
                      PRED_NAME[pred_], from_double[i], expected_double, from_d[i], expected_d,
                      from_c[i], expected_c);
          print_case(pred_, c);
        }
      }
      certified[0] += expected_double != 0;
      certified[1] += expected_d != 0;
      certified[2] += expected_c != 0;
    }
    compared += static_cast<long>(count);
    calls_.clear();
  }

  long compared = 0, differences = 0, narrow_differences = 0, radii_compared = 0;
  long certified[3] = {};

 private:
  // 4 n + 3 calls: every kernel also runs its scalar tail.
  static constexpr int BATCH = 1027;
  Pred pred_;
  std::vector<double> calls_;
  double origin_[3] = {};
};

int run_kernels() {
  std::printf("The batch kernels (%s) against the scalar filters, verdict by verdict.\n",
              ff::batch_backend());
  std::vector<KernelBatch> batches;
  for (int p = 0; p < NUM_PREDS; p++) batches.emplace_back(static_cast<Pred>(p));
  // The quick corpus, every third case as binary32 values and every third
  // scaled into the binary32 range (the corpus reaches 2^201).
  long index = 0;
  for_each_case(find_tier("quick")->cases_per_generator / 4,
                [&](const Generator& generator, const double* c) {
                  double call[MAX_COORDS];
                  const int kind = static_cast<int>(index++ % 3);
                  for (int k = 0; k < NUM_COORDS[generator.pred]; k++) {
                    call[k] = kind == 1 ? static_cast<double>(static_cast<float>(c[k]))
                              : kind == 2 ? std::ldexp(c[k], -60)
                                          : c[k];
                  }
                  batches[generator.pred].add(call);
                });
  // Exponents from the whole range of binary32, and special values: zeros of
  // both signs, infinities, NaNs, the largest and the smallest numbers.
  Rng rng(0x6b65726e656c73ull);
  const double infinity = std::numeric_limits<double>::infinity();
  const double SPECIAL[] = {0.0,       -0.0,     infinity, -infinity,
                            std::numeric_limits<double>::quiet_NaN(),
                            0x1p-1074, 0x1p127,  -0x1p128, 0x1p-149,
                            0x1p-150,  0x1p1023, 1.0};
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    for (long i = 0; i < 40000; i++) {
      double c[MAX_COORDS];
      if (i % 2) {
        axes_case(rng, pred, c);
      } else {
        spikes_case(rng, pred, c);
      }
      if (i % 5 == 0) {
        // One draw per statement, as in aligned_case(): the value first, then
        // the place (the order C++17 gives the two sides of an assignment).
        const double special = SPECIAL[rng.below(sizeof SPECIAL / sizeof SPECIAL[0])];
        c[rng.below(static_cast<std::uint64_t>(NUM_COORDS[p]))] = special;
      }
      batches[static_cast<std::size_t>(p)].add(c);
    }
  }
  std::printf("%-9s %10s %11s %11s %11s %11s\n", "predicate", "calls", "differences",
              "double", "D", "C");
  for (int p = 0; p < NUM_PREDS; p++) {
    KernelBatch& batch = batches[static_cast<std::size_t>(p)];
    batch.flush();
    std::printf("%-9s %10ld %11ld %11ld %11ld %11ld\n", PRED_NAME[p], batch.compared,
                batch.differences, batch.certified[0], batch.certified[1], batch.certified[2]);
    CHECK(batch.differences == 0);
    CHECK(batch.narrow_differences == 0);
    CHECK(batch.radii_compared > 20);
    CHECK(batch.compared > 50000);
    // Each kernel has certified and has refused, many times.
    for (int kernel = 0; kernel < 3; kernel++) {
      CHECK(batch.certified[kernel] > 1000);
      CHECK(batch.compared - batch.certified[kernel] > 5000);
    }
  }
  std::printf("(the last three columns: calls certified by the kernel)\n");
  return finish("every batch kernel returns the verdicts of its scalar filter");
}

// ---------------------------------------------------------------------------
// One run: every section, for the predicates the process runs
// ---------------------------------------------------------------------------
struct Run {
  Section corpus{"the corpus"};
  Section as_floats{"the corpus, every coordinate rounded to binary32"};
  Section sweep{"the corpus slice rescaled over the exponent range of binary32, and beyond"};
  Section axes{"exponents: one per axis"};
  Section spikes{"exponents: one per coordinate"};
  Section streams{"Delaunay call streams (C: one origin per point set; C far: 2^10 extents away)"};
  Section directed{"directed inputs: conversions with the largest error, and a hill climb"};
  DoubleRule rule[NUM_PREDS], rescaled_rule[NUM_PREDS];
  long oracle_checks = 0, oracle_differences = 0, skipped_as_floats = 0, library_wrong = 0;
  bool streams_built = true;

  // In the order of the result file.
  std::vector<const Section*> sections() const {
    return {&corpus, &as_floats, &sweep, &axes, &spikes, &streams, &directed};
  }
};

// The constants of float_filter.h, or those of a negative control.
Settings settings_of(const std::string& control) {
  Settings settings;
  if (control == "relative") {
    for (int p = 0; p < NUM_PREDS; p++) settings.constants[p].c /= RELATIVE_DIVISOR[p];
  } else if (control == "narrowing") {
    for (int p = 0; p < NUM_PREDS; p++) settings.constants[p].K /= NARROWING_DIVISOR[p];
  } else if (control == "underflow") {
    settings.alpha_differences = 0.0f;
    settings.alpha_floor = 0.0f;
    for (ff::Constants& k : settings.constants) k.tau = 0.0f;
  }
  return settings;
}

// Everything the test does with one predicate. What it adds to `run` depends
// on the predicate, the tier and the settings only, not on the other
// predicates of the process: every position that selects a case (which
// corpus case is also examined as binary32 values, how far away the far
// origin is, which case of the slice is rescaled to which exponent) is
// counted among the cases of this predicate.
void run_predicate(Run& run, const Settings& settings, const Tier& tier, Pred pred,
                   const std::string& control) {
  const bool deep = std::strcmp(tier.name, "deep") == 0;
  // A control needs only the sections that can catch it, on a quarter of the
  // corpus.
  const bool run_corpus = control != "underflow";
  const bool run_directed_inputs = control != "underflow";
  const bool run_exponents = control.empty() || control == "underflow";
  const bool run_rest = control.empty();
  const long cases_per_generator = control.empty() ? tier.cases_per_generator
                                                   : tier.cases_per_generator / 4;

  // --- The corpus, and a quarter of it as binary32 values
  if (run_corpus) {
    long index = 0;
    for_each_case(cases_per_generator, [&](const Generator& generator, const double* c) {
      if (generator.pred != pred) return;
      index++;
      examine(run.corpus, settings, pred, c, generator.name.c_str(), index);
      if (index % 8 == 0) {
        run.oracle_checks++;
        if (exact_determinant(pred, c).mantissa.sign() != oracle_sign(pred, c)) {
          run.oracle_differences++;
        }
      }
      if (run_rest) examine_double_rule(run.rule[pred], pred, c, true);
      if (run_rest && index % 4 == 0) {
        double rounded[MAX_COORDS];
        bool finite = true;
        for (int k = 0; k < NUM_COORDS[pred]; k++) {
          rounded[k] = static_cast<double>(static_cast<float>(c[k]));
          finite = finite && std::isfinite(rounded[k]);
        }
        if (finite) {
          examine(run.as_floats, settings, pred, rounded, generator.name.c_str(), index);
        } else {
          run.skipped_as_floats++;
        }
      }
    });
  }

  if (run_exponents) {
    // --- The sweep over the exponent range of binary32
    const std::vector<SliceCase> slice = corpus_slice(25, pred);
    const std::size_t rotation = deep ? 2 : 8;
    for (int target = LOWEST_EXPONENT; target <= HIGHEST_EXPONENT; target++) {
      const std::size_t offset = static_cast<std::size_t>(target - LOWEST_EXPONENT) % rotation;
      for (std::size_t i = offset; i < slice.size(); i += rotation) {
        const SliceCase& one = slice[i];
        double scaled[MAX_COORDS];
        for (int k = 0; k < NUM_COORDS[one.pred]; k++) {
          scaled[k] = std::ldexp(one.coords[k], target - (one.highest - 1));
        }
        examine(run.sweep, settings, one.pred, scaled, one.generator, static_cast<long>(i));
      }
    }
    // --- The exponent families
    const long count = deep ? 400000 : 20000;
    Rng rng(0x666c6f6174ull + static_cast<std::uint64_t>(pred));
    for (long i = 0; i < count; i++) {
      double c[MAX_COORDS];
      axes_case(rng, pred, c);
      examine(run.axes, settings, pred, c, "axes", i);
      spikes_case(rng, pred, c);
      examine(run.spikes, settings, pred, c, "spikes", i);
    }
  }

  // --- Directed inputs
  if (run_directed_inputs) run_directed(run.directed, settings, pred, deep);

  if (run_rest) {
    // --- Delaunay call streams
    if (!run_streams(run.streams, settings, pred, deep, &run.library_wrong)) {
      run.streams_built = false;
    }
    // --- The binary64 rule on the corpus slice rescaled over the range of binary64
    const std::vector<SliceCase> slice = corpus_slice(25, pred);
    for_each_rescaled_case(slice, deep ? 4 : 16, [&](const SliceCase& one, const double* c, bool) {
      examine_double_rule(run.rescaled_rule[pred], one.pred, c, false);
    });
  }
}

// ---------------------------------------------------------------------------
// What a negative control counts
// ---------------------------------------------------------------------------

// The evaluations that violate the claim or certify a wrong sign, of the
// variant and in the sections that the loosened constant belongs to.
struct ControlPart {
  const char* inputs;  // what the result file and the page call the section
  Section Run::*section;
  Variant variant;
};

std::vector<ControlPart> parts_of(const std::string& control) {
  if (control == "relative") {
    return {{"directed", &Run::directed, VARIANT_D},
            {"corpus", &Run::corpus, VARIANT_D},
            {"corpus", &Run::corpus, VARIANT_C_CENTRE}};
  }
  if (control == "narrowing") {
    return {{"directed", &Run::directed, VARIANT_C_ZERO}, {"corpus", &Run::corpus, VARIANT_C_FAR}};
  }
  return {{"exponent sweep", &Run::sweep, VARIANT_D},
          {"one exponent per axis", &Run::axes, VARIANT_D},
          {"one exponent per coordinate", &Run::spikes, VARIANT_D}};
}

// How the row of a control and a predicate begins in the result file.
std::string rows_of_control(const std::string& control, int pred) {
  return formatted("{\"control\": \"%s\", \"predicate\": \"%s\", ", control.c_str(), PRED_NAME[pred]);
}

struct ControlCount {
  long caught = 0, by_directed = 0;
  std::string row;  // of the result file
};

ControlCount control_count(const std::string& control, const Run& run, int pred) {
  ControlCount count;
  std::string parts;
  for (const ControlPart& part : parts_of(control)) {
    const long caught = violations_of(run.*part.section, pred, part.variant);
    count.caught += caught;
    if (part.section == &Run::directed) count.by_directed += caught;
    parts += formatted(", \"%s, %s\": %ld", part.inputs, VARIANT_NAME[part.variant], caught);
  }
  count.row = rows_of_control(control, pred) + formatted("\"caught\": %ld", count.caught) + parts + "}";
  return count;
}

int usage() {
  std::printf("usage: test_float_filter [quick|deep] [--predicate NAME] [--json FILE] "
              "[--expect FILE]\n"
              "       test_float_filter [quick|deep] [--predicate NAME] "
              "--control relative|narrowing|underflow [--expect FILE]\n"
              "       test_float_filter kernels\n");
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  const char* tier_name = "quick";
  int only = -1;
  std::string control;
  const char* json_path = nullptr;
  const char* expect_path = nullptr;
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "kernels") == 0) {
      initialize_implementations();
      return run_kernels();
    } else if (std::strcmp(argv[i], "--predicate") == 0 && i + 1 < argc) {
      i++;
      for (int p = 0; p < NUM_PREDS; p++) {
        if (std::strcmp(argv[i], PRED_NAME[p]) == 0) only = p;
      }
      if (only < 0) {
        std::printf("unknown predicate '%s'\n", argv[i]);
        return 2;
      }
    } else if (std::strcmp(argv[i], "--control") == 0 && i + 1 < argc) {
      control = argv[++i];
    } else if (std::strcmp(argv[i], "--json") == 0 && i + 1 < argc) {
      json_path = argv[++i];
    } else if (std::strcmp(argv[i], "--expect") == 0 && i + 1 < argc) {
      expect_path = argv[++i];
    } else {
      tier_name = argv[i];
    }
  }
  const Tier* tier = find_tier(tier_name);
  const bool known_control = control.empty() || control == "relative" || control == "narrowing" ||
                             control == "underflow";
  if (!tier || !known_control) return usage();
  if (json_path && !control.empty()) {
    // The file of a run holds what the controls catch; a control writes none.
    std::printf("--json cannot be combined with --control\n");
    return usage();
  }
  ExpectedFile expected;
  if (expect_path) {
    if (!expected.read(expect_path)) {
      std::printf("cannot read %s\n", expect_path);
      return 2;
    }
    if (expected.text.find(formatted("\"tier\": \"%s\"", tier->name)) == std::string::npos) {
      std::printf("%s is not a result of the tier %s\n", expect_path, tier->name);
      return 2;
    }
  }
  auto selected = [only](int pred) { return only < 0 || pred == only; };
  initialize_implementations();

  std::printf("The binary32 filters of bench/float_filter.h against the exact determinant (tier "
              "%s%s%s).\n\"needs\": the largest |det - determinant| / errbound among the "
              "evaluations whose det and errbound are\nfinite; above 1 is a violation.\n",
              tier->name, control.empty() ? "" : ", NEGATIVE CONTROL ", control.c_str());

  Run run;
  const Settings settings = settings_of(control);
  for (int p = 0; p < NUM_PREDS; p++) {
    if (selected(p)) run_predicate(run, settings, *tier, static_cast<Pred>(p), control);
  }
  for (const Section* section : run.sections()) print_section(*section, only);
  const DoubleRule rule = sum_of(run.rule), rescaled_rule = sum_of(run.rescaled_rule);
  if (control.empty()) {
    std::printf("\n(%ld corpus cases with a coordinate beyond the range of binary32 left out of "
                "\"%s\")\n",
                run.skipped_as_floats, run.as_floats.name);
    std::printf("\n--- the binary64 batch rule (the library's first filter as a kernel runs it)\n"
                "corpus: %ld cases, %ld certified, %ld decided by the library's first test, "
                "%ld estimates or bounds that are not the library's, %ld certified that the "
                "library decides elsewhere, %ld wrong signs\n"
                "rescaled over the range of binary64: %ld cases, %ld certified, %ld wrong signs\n",
                rule.cases, rule.certified, rule.library_first_filter, rule.differs_from_library,
                rule.certified_not_library, rule.wrong_signs, rescaled_rule.cases,
                rescaled_rule.certified, rescaled_rule.wrong_signs);
  }

  // --- Verdict
  CHECK(run.oracle_differences == 0);
  if (!control.empty()) {
    // NEGATIVE CONTROL: every predicate must be caught, in the variant and
    // the sections the loosened constant belongs to.
    std::printf("\nNEGATIVE CONTROL %s: evaluations that violate the claim or certify a wrong "
                "sign\n",
                control.c_str());
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!selected(p)) continue;
      const ControlCount count = control_count(control, run, p);
      std::printf("  %-9s %ld (of them on the directed inputs: %ld)\n", PRED_NAME[p], count.caught,
                  count.by_directed);
      CHECK(count.caught > 0);
      if (expect_path) expected.compare(CONTROLS_OPENING, rows_of_control(control, p), {count.row});
    }
    if (expect_path) {
      // What the page says the control catches, and where, is what it catches.
      CHECK(expected.differences == 0);
    }
    return finish("the check IS failed by filters with a constant that is too small");
  }

  if (expect_path) {
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!selected(p)) continue;
      for (const Section* section : run.sections()) {
        expected.compare(section_opening(*section), rows_of_predicate(p), section_rows(*section, p));
      }
      expected.compare(DOUBLE_RULE_OPENING, rows_of_predicate(p),
                       {rows_of_predicate(p) + double_rule_fields(run.rule[p], run.rescaled_rule[p])});
    }
    if (expected.differences != 0) {
      std::printf("%s is not what this test computes. If the test or its inputs changed on "
                  "purpose: test_float_filter %s --json FILE, then tools/float_filter_table.py\n",
                  expect_path, tier->name);
    }
    // The committed result file, and with it the page, is what this test computes.
    CHECK(expected.differences == 0);
  }

  if (json_path) {
    // What the three negative controls catch, for the table of the page: the
    // runs that negative_control.float_filter.<name> make (and compare with
    // the file, with --expect).
    std::vector<std::string> control_rows;
    for (const char* name : {"relative", "narrowing", "underflow"}) {
      std::printf("\n--- for the result file: NEGATIVE CONTROL %s (the violations and wrong signs "
                  "printed next are those of filters with a constant that is too small)\n",
                  name);
      Run loosened;
      const Settings loose = settings_of(name);
      for (int p = 0; p < NUM_PREDS; p++) {
        if (selected(p)) run_predicate(loosened, loose, *tier, static_cast<Pred>(p), name);
      }
      for (int p = 0; p < NUM_PREDS; p++) {
        if (!selected(p)) continue;
        control_rows.push_back(control_count(name, loosened, p).row);
        std::printf("%s\n", control_rows.back().c_str());
      }
    }

    std::FILE* out = std::fopen(json_path, "w");
    if (!out) {
      std::printf("cannot write %s\n", json_path);
      return 2;
    }
    std::fprintf(out,
                 "{\n  \"context\": {\"experiment\": \"float32 first filters (issue 91): the "
                 "filters against the exact determinant\", \"tier\": \"%s\",\n"
                 "    \"needs\": \"the largest |det - determinant| / errbound among the evaluations "
                 "whose det and errbound are finite\",\n"
                 "    \"variants\": \"D: differences narrowed; C: coordinates narrowed around the "
                 "centre of the bounding box (of the call's points; of the point set of a Delaunay "
                 "stream), around zero, around a point far away\",\n"
                 "    \"controls\": \"per negative control and predicate: the evaluations that "
                 "violate the claim or certify a wrong sign, in all and by inputs and variant\"},\n"
                 "  \"sections\": [\n",
                 tier->name);
    const std::vector<const Section*> sections = run.sections();
    for (std::size_t i = 0; i < sections.size(); i++) {
      std::vector<std::string> rows;
      for (int p = 0; p < NUM_PREDS; p++) {
        if (!selected(p)) continue;
        for (const std::string& row : section_rows(*sections[i], p)) rows.push_back(row);
      }
      write_rows(out, "    ", section_opening(*sections[i]), rows,
                 i + 1 < sections.size() ? "]}," : "]}");
    }
    std::fprintf(out, "  ],\n  \"double_rule\": {%s,\n",
                 double_rule_fields(rule, rescaled_rule).c_str());
    std::vector<std::string> rule_rows;
    for (int p = 0; p < NUM_PREDS; p++) {
      if (!selected(p)) continue;
      rule_rows.push_back(rows_of_predicate(p) +
                          double_rule_fields(run.rule[p], run.rescaled_rule[p]));
    }
    write_rows(out, "  ", DOUBLE_RULE_OPENING, rule_rows, "],");
    write_rows(out, "  ", CONTROLS_OPENING, control_rows, "]");
    std::fprintf(out, "}\n");
    std::fclose(out);
  }

  CHECK(run.oracle_checks > 1000);
  CHECK(g_radius_exceeded == 0);
  CHECK(run.streams_built);
  CHECK(run.library_wrong == 0);
  for (int p = 0; p < NUM_PREDS; p++) {
    if (!selected(p)) continue;
    for (const Section* section : {&run.corpus, &run.as_floats, &run.sweep, &run.axes, &run.spikes,
                                   &run.streams}) {
      for (int variant = 0; variant < NUM_VARIANTS; variant++) {
        const Row& row = section->rows[p][variant];
        CHECK(row.violations == 0);
        CHECK(row.wrong_signs == 0);
        CHECK(row.refused_by_finite_test_only == 0);
        // Every section evaluates every variant it has, and (but for the
        // origin far away) certifies and refuses.
        if (section == &run.streams && variant == VARIANT_C_ZERO) continue;
        CHECK(row.evaluations == section->cases[p] && row.evaluations > 1000);
        CHECK(row.evaluations - row.certified > 100);
        // Variant D certifies in every section; variant C with the origin at
        // the centre wherever the coordinates of a call have comparable
        // exponents (in the exponent families they do not).
        const bool comparable = section != &run.axes && section != &run.spikes;
        if (variant == VARIANT_D || (variant == VARIANT_C_CENTRE && comparable)) {
          CHECK(row.certified > 100);
        }
      }
    }
    // The sweep leaves the range of binary32 at both ends: evaluations that
    // overflow are refused, and filters certify with an error bound that is
    // far inside the range where products underflow.
    CHECK(run.sweep.rows[p][VARIANT_D].not_finite > 100);
    CHECK(run.spikes.rows[p][VARIANT_D].not_finite > 100);
    // The directed inputs: no violation either, and they need at least these
    // shares of the bound (what makes them worth having: see DIRECTED_NEEDS).
    for (int variant = 0; variant < NUM_VARIANTS; variant++) {
      const Row& row = run.directed.rows[p][variant];
      CHECK(row.violations == 0);
      CHECK(row.wrong_signs == 0);
      CHECK(row.refused_by_finite_test_only == 0);
      CHECK(row.evaluations == run.directed.cases[p] && row.evaluations > 1000);
    }
    CHECK(run.directed.rows[p][VARIANT_D].largest_needed >= DIRECTED_NEEDS[p][0]);
    CHECK(run.directed.rows[p][VARIANT_C_ZERO].largest_needed >= DIRECTED_NEEDS[p][1]);
    // The binary64 rule: the library's values, and exact signs.
    CHECK(run.rule[p].differs_from_library == 0);
    CHECK(run.rule[p].wrong_signs == 0 && run.rescaled_rule[p].wrong_signs == 0);
    CHECK(run.rule[p].certified_not_library == 0);
    CHECK(run.rule[p].certified * 10 > run.rule[p].cases && run.rescaled_rule[p].certified > 1000);
    CHECK(run.rescaled_rule[p].cases - run.rescaled_rule[p].certified > 1000);
  }
  return finish("no binary32 filter certifies a wrong sign, and every finite estimate is within "
                "its error bound of the determinant");
}
