// The scan of floating-point options that stand BEHIND the project's own
// options on the command line of src/predicates.cpp (docs/building.md,
// "Options behind the project's own"). Built only with -DSHEWCHUK_FLAG_SCAN=ON.
//
// The project's build puts its options last, so that they win over the
// user's. A build that is not the project's can put an option behind them: a
// compiler wrapper, a toolchain file, the source copied into another build
// system. For each such option this program answers one question by
// measurement: can the library then return something else than the library
// as it is shipped?
//
// Each row of the scan is one more build of the library in this tree
// (CMakeLists.txt in this directory): the source without the lines of its
// guards that stop a compiler, so that an option the guard refuses can be
// measured as well, the project's options, and the options of the row behind
// them. A row can also be the other spelling a build has for such a request:
// a pragma in a file that the command line includes in front of the source.
// Row 0 has no option: it is the control. Every build is called on
//
//   corpus          every case of the quick tier (inside the range of the
//                   1996 paper);
//   beyond          a slice of it rescaled by a power of two to both ends of
//                   the format, where the first filters overflow and
//                   underflow and the integer stage decides: finite inputs
//                   on which a floating-point stage computes infinities and
//                   NaNs;
//   not finite      the slice with one coordinate replaced by a NaN or an
//                   infinity, at every position; with several replaced; with
//                   all of them replaced
//
// and compared with the exact oracle (finite inputs: the sign of the value
// and the int of the sign-returning form), with the shipped library (finite
// inputs: the double, bit for bit) and with the contract for coordinates that
// are not finite (a NaN; SHEWCHUK_SIGN_NOT_FINITE).
//
// What the program requires, and fails without:
//   * the shipped library is exact on every finite input of the scan and
//     keeps the contract on every input that is not finite;
//   * the control returns the shipped library's value and int on every call,
//     and its values on the corpus have the hash recorded in tests/corpus.h;
//   * two NEGATIVE CONTROLS, wrong libraries written in this file, are seen:
//     the control called with its first two points exchanged (wrong signs on
//     finite input), and the control with a NaN turned into 0 and
//     SHEWCHUK_SIGN_NOT_FINITE into 0 (the contract for coordinates that are
//     not finite lost on every call).
// What a row shows is printed and never fails the program: a row is a
// measurement of a build that the project does not make.
//
// usage: test_flag_scan <rows file> [--objects <index> <the row's two objects,
//          separated by a semicolon>]... [--stride N] [--markdown FILE]
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "corpus.h"
#include "generators.h"
#include "oracle.h"
#include "predicate_ids.h"
#include "width.h"

#include "shewchuk/predicates.h"

// The indices of the rows that were built: SHEWCHUK_FLAG_SCAN_INDICES(X).
#include "flag_scan_indices.h"

extern "C" {
#define SHEWCHUK_FLAG_SCAN_DECLARE(index)                                                       \
  double shewchuk_scan_##index##_orient2d(const double*, const double*, const double*);         \
  double shewchuk_scan_##index##_orient3d(const double*, const double*, const double*,          \
                                          const double*);                                       \
  double shewchuk_scan_##index##_incircle(const double*, const double*, const double*,          \
                                          const double*);                                       \
  double shewchuk_scan_##index##_insphere(const double*, const double*, const double*,          \
                                          const double*, const double*);                        \
  int shewchuk_scan_##index##_orient2d_sign(const double*, const double*, const double*);       \
  int shewchuk_scan_##index##_orient3d_sign(const double*, const double*, const double*,        \
                                            const double*);                                     \
  int shewchuk_scan_##index##_incircle_sign(const double*, const double*, const double*,        \
                                            const double*);                                     \
  int shewchuk_scan_##index##_insphere_sign(const double*, const double*, const double*,        \
                                            const double*, const double*);
SHEWCHUK_FLAG_SCAN_INDICES(SHEWCHUK_FLAG_SCAN_DECLARE)
}

namespace {

using namespace shewchuk_test;

// One build of the library: the four predicates in their two forms.
struct Build {
  double (*orient2d)(const double*, const double*, const double*);
  double (*orient3d)(const double*, const double*, const double*, const double*);
  double (*incircle)(const double*, const double*, const double*, const double*);
  double (*insphere)(const double*, const double*, const double*, const double*, const double*);
  int (*orient2d_sign)(const double*, const double*, const double*);
  int (*orient3d_sign)(const double*, const double*, const double*, const double*);
  int (*incircle_sign)(const double*, const double*, const double*, const double*);
  int (*insphere_sign)(const double*, const double*, const double*, const double*,
                       const double*);

  double value(Pred pred, const double* c) const {
    switch (pred) {
      case ORIENT2D: return orient2d(c, c + 2, c + 4);
      case ORIENT3D: return orient3d(c, c + 3, c + 6, c + 9);
      case INCIRCLE: return incircle(c, c + 2, c + 4, c + 6);
      default: return insphere(c, c + 3, c + 6, c + 9, c + 12);
    }
  }
  int sign(Pred pred, const double* c) const {
    switch (pred) {
      case ORIENT2D: return orient2d_sign(c, c + 2, c + 4);
      case ORIENT3D: return orient3d_sign(c, c + 3, c + 6, c + 9);
      case INCIRCLE: return incircle_sign(c, c + 2, c + 4, c + 6);
      default: return insphere_sign(c, c + 3, c + 6, c + 9, c + 12);
    }
  }
};

const Build SHIPPED = {shewchuk_orient2d,      shewchuk_orient3d,      shewchuk_incircle,
                       shewchuk_insphere,      shewchuk_orient2d_sign, shewchuk_orient3d_sign,
                       shewchuk_incircle_sign, shewchuk_insphere_sign};

struct BuiltRow {
  int index;
  Build build;
};
#define SHEWCHUK_FLAG_SCAN_BUILD(index)                                                         \
  {index,                                                                                       \
   {shewchuk_scan_##index##_orient2d, shewchuk_scan_##index##_orient3d,                         \
    shewchuk_scan_##index##_incircle, shewchuk_scan_##index##_insphere,                         \
    shewchuk_scan_##index##_orient2d_sign, shewchuk_scan_##index##_orient3d_sign,               \
    shewchuk_scan_##index##_incircle_sign, shewchuk_scan_##index##_insphere_sign}},
const BuiltRow BUILT_ROWS[] = {SHEWCHUK_FLAG_SCAN_INDICES(SHEWCHUK_FLAG_SCAN_BUILD)};

// The kinds of input (the comment at the top of this file).
enum Kind { CORPUS, BEYOND, ONE_NOT_FINITE, SEVERAL_NOT_FINITE, ALL_NOT_FINITE, NUM_KINDS };
const char* const KIND_NAME[NUM_KINDS] = {"corpus", "beyond the range of 1996",
                                          "one coordinate not finite",
                                          "several coordinates not finite",
                                          "every coordinate not finite"};
inline bool is_finite_kind(Kind kind) { return kind == CORPUS || kind == BEYOND; }

inline std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}
// Read off the bit pattern, so that the flags this program is compiled with
// do not matter to the verdict.
inline bool is_nan(double x) { return (bits_of(x) << 1) > (0x7ff0000000000000ull << 1); }
inline bool is_finite(double x) { return (bits_of(x) << 1) < (0x7ff0000000000000ull << 1); }
// The sign of a finite double as -1, 0 or +1, from its bits.
inline int sign_of_bits(double x) {
  const std::uint64_t bits = bits_of(x);
  if ((bits << 1) == 0) return 0;
  return (bits >> 63) != 0 ? -1 : 1;
}

// What one build did on the calls of the scan.
struct Tally {
  long calls[NUM_KINDS] = {};
  // Finite input.
  long value_differs[NUM_KINDS] = {};    // not the shipped library's double, bit for bit
  long zero_sign_differs[NUM_KINDS] = {};  // of those: +0 for -0 or -0 for +0
  long wrong_value_sign[NUM_KINDS] = {};  // the value is not finite or has not the exact sign
  long wrong_sign_form[NUM_KINDS] = {};   // the sign-returning form is not the exact sign
  // Input that is not finite.
  long not_nan[NUM_KINDS] = {};      // the value-returning form did not return a NaN
  long not_flagged[NUM_KINDS] = {};  // the sign-returning form: not SHEWCHUK_SIGN_NOT_FINITE
  long returned_instead[4] = {};     // what it returned instead: -1, 0, +1, anything else
  Hash64 corpus_values;              // every value returned on the corpus
  std::string first_wrong;           // the first call with a wrong sign for a finite input

  long sum(const long* counts, bool finite) const {
    long total = 0;
    for (int k = 0; k < NUM_KINDS; k++) {
      if (is_finite_kind(static_cast<Kind>(k)) == finite) total += counts[k];
    }
    return total;
  }
};

std::string describe_call(Pred pred, const double* c) {
  std::string text = PRED_NAME[pred];
  text += "(";
  char buffer[40];
  for (int i = 0; i < NUM_COORDS[pred]; i++) {
    std::snprintf(buffer, sizeof buffer, "%s%a", i == 0 ? "" : ", ", c[i]);
    text += buffer;
  }
  return text + ")";
}

// One call of one build. `exact` is the oracle's sign (finite kinds only);
// `shipped_value` is what the shipped library returned for the same call.
void judge(Tally& tally, const Build& build, Kind kind, Pred pred, const double* c, int exact,
           double shipped_value) {
  const double value = build.value(pred, c);
  const int sign = build.sign(pred, c);
  tally.calls[kind]++;
  if (is_finite_kind(kind)) {
    if (kind == CORPUS) tally.corpus_values.add(bits_of(value));
    if (bits_of(value) != bits_of(shipped_value)) {
      tally.value_differs[kind]++;
      if (is_finite(value) && is_finite(shipped_value) && sign_of_bits(value) == 0 &&
          sign_of_bits(shipped_value) == 0) {
        tally.zero_sign_differs[kind]++;
      }
    }
    const bool value_wrong = !is_finite(value) || sign_of_bits(value) != exact;
    if (value_wrong) tally.wrong_value_sign[kind]++;
    if (sign != exact) tally.wrong_sign_form[kind]++;
    if ((value_wrong || sign != exact) && tally.first_wrong.empty()) {
      char buffer[120];
      std::snprintf(buffer, sizeof buffer, ": exact sign %d, returned %a and %d", exact, value,
                    sign);
      tally.first_wrong = describe_call(pred, c) + buffer;
    }
  } else {
    if (!is_nan(value)) tally.not_nan[kind]++;
    if (sign != SHEWCHUK_SIGN_NOT_FINITE) {
      tally.not_flagged[kind]++;
      tally.returned_instead[sign == -1 ? 0 : sign == 0 ? 1 : sign == 1 ? 2 : 3]++;
    }
  }
}

// The two wrong libraries of the negative controls, made of the control's
// functions (BUILT_ROWS[0]).
const Build& control() { return BUILT_ROWS[0].build; }
double exchanged_orient2d(const double* a, const double* b, const double* c) {
  return control().orient2d(b, a, c);
}
double exchanged_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return control().orient3d(b, a, c, d);
}
double exchanged_incircle(const double* a, const double* b, const double* c, const double* d) {
  return control().incircle(b, a, c, d);
}
double exchanged_insphere(const double* a, const double* b, const double* c, const double* d,
                          const double* e) {
  return control().insphere(b, a, c, d, e);
}
int exchanged_orient2d_sign(const double* a, const double* b, const double* c) {
  return control().orient2d_sign(b, a, c);
}
int exchanged_orient3d_sign(const double* a, const double* b, const double* c, const double* d) {
  return control().orient3d_sign(b, a, c, d);
}
int exchanged_incircle_sign(const double* a, const double* b, const double* c, const double* d) {
  return control().incircle_sign(b, a, c, d);
}
int exchanged_insphere_sign(const double* a, const double* b, const double* c, const double* d,
                            const double* e) {
  return control().insphere_sign(b, a, c, d, e);
}
const Build EXCHANGED = {exchanged_orient2d,      exchanged_orient3d,      exchanged_incircle,
                         exchanged_insphere,      exchanged_orient2d_sign, exchanged_orient3d_sign,
                         exchanged_incircle_sign, exchanged_insphere_sign};

inline double nan_as_zero(double value) { return is_nan(value) ? 0.0 : value; }
inline int flag_as_zero(int sign) { return sign == SHEWCHUK_SIGN_NOT_FINITE ? 0 : sign; }
double unflagged_orient2d(const double* a, const double* b, const double* c) {
  return nan_as_zero(control().orient2d(a, b, c));
}
double unflagged_orient3d(const double* a, const double* b, const double* c, const double* d) {
  return nan_as_zero(control().orient3d(a, b, c, d));
}
double unflagged_incircle(const double* a, const double* b, const double* c, const double* d) {
  return nan_as_zero(control().incircle(a, b, c, d));
}
double unflagged_insphere(const double* a, const double* b, const double* c, const double* d,
                          const double* e) {
  return nan_as_zero(control().insphere(a, b, c, d, e));
}
int unflagged_orient2d_sign(const double* a, const double* b, const double* c) {
  return flag_as_zero(control().orient2d_sign(a, b, c));
}
int unflagged_orient3d_sign(const double* a, const double* b, const double* c, const double* d) {
  return flag_as_zero(control().orient3d_sign(a, b, c, d));
}
int unflagged_incircle_sign(const double* a, const double* b, const double* c, const double* d) {
  return flag_as_zero(control().incircle_sign(a, b, c, d));
}
int unflagged_insphere_sign(const double* a, const double* b, const double* c, const double* d,
                            const double* e) {
  return flag_as_zero(control().insphere_sign(a, b, c, d, e));
}
const Build UNFLAGGED = {unflagged_orient2d,      unflagged_orient3d,      unflagged_incircle,
                         unflagged_insphere,      unflagged_orient2d_sign, unflagged_orient3d_sign,
                         unflagged_incircle_sign, unflagged_insphere_sign};

// A row of the rows file, which the configuration wrote: what the compiler
// did with the options before anything was built.
struct Row {
  int index = -1;
  std::string status;  // "built", or why the row was not built
  std::string flags;   // the options behind the project's own
  std::string macros;  // the predefined macros that differ from the control's
  std::string guard;   // what the source as it is, with its #error lines, does
  const Build* build = nullptr;
  std::string predicates_object, fp_environment_object;
  Tally tally;
};

std::vector<std::string> split(const std::string& line, char separator) {
  std::vector<std::string> fields;
  std::string field;
  std::istringstream stream(line);
  while (std::getline(stream, field, separator)) fields.push_back(field);
  if (!line.empty() && line.back() == separator) fields.push_back("");
  return fields;
}

// True, false, or -1 if a file cannot be read.
int same_bytes(const std::string& a, const std::string& b) {
  std::ifstream first(a, std::ios::binary), second(b, std::ios::binary);
  if (!first || !second) return -1;
  char one[65536], other[65536];
  for (;;) {
    first.read(one, sizeof one);
    second.read(other, sizeof other);
    if (first.gcount() != second.gcount()) return 0;
    if (first.gcount() == 0) return 1;
    if (std::memcmp(one, other, static_cast<std::size_t>(first.gcount())) != 0) return 0;
  }
}

std::string object_verdict(const Row& row, const Row& control_row, bool fp_environment) {
  const std::string& mine = fp_environment ? row.fp_environment_object : row.predicates_object;
  const std::string& reference =
      fp_environment ? control_row.fp_environment_object : control_row.predicates_object;
  if (mine.empty() || reference.empty()) return "not compared";
  const int same = same_bytes(mine, reference);
  return same < 0 ? "not compared (an object is missing)" : same ? "the same" : "differs";
}

std::string count_of(long count, long calls) {
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, "%ld of %ld", count, calls);
  return buffer;
}

// Escapes what Markdown would read as a column separator.
std::string cell(const std::string& text) {
  std::string out;
  for (const char ch : text) {
    if (ch == '|') out += "\\|";
    else out += ch;
  }
  return out;
}

// The macros that change, as code: a name like __FAST_MATH__ would otherwise
// be read as emphasis, and lose its underscores. What is not a list of
// macros ("none", "not listed" and why) stays text.
std::string macros_cell(const std::string& text) {
  if (text.empty() || text == "none" || text.rfind("not listed", 0) == 0) return cell(text);
  return "`" + cell(text) + "`";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <rows file> [--objects <index> <the two objects of the row, "
                         "separated by a semicolon>]... [--stride N] [--markdown FILE]\n",
                 argv[0]);
    return 2;
  }
  std::vector<Row> rows;
  {
    std::ifstream file(argv[1]);
    if (!file) {
      std::fprintf(stderr, "cannot read %s\n", argv[1]);
      return 2;
    }
    std::string line;
    while (std::getline(file, line)) {
      if (line.empty()) continue;
      const std::vector<std::string> fields = split(line, '\t');
      if (fields.size() != 5) {
        std::fprintf(stderr, "%s: a row with %zu fields, expected 5: %s\n", argv[1],
                     fields.size(), line.c_str());
        return 2;
      }
      Row row;
      row.index = std::atoi(fields[0].c_str());
      row.status = fields[1];
      row.flags = fields[2];
      row.macros = fields[3];
      row.guard = fields[4];
      for (const BuiltRow& built : BUILT_ROWS) {
        if (built.index == row.index) row.build = &built.build;
      }
      if ((row.status == "built") != (row.build != nullptr)) {
        std::fprintf(stderr, "row %d is '%s' in %s, and this program %s a build of it\n",
                     row.index, row.status.c_str(), argv[1], row.build ? "has" : "has not");
        return 2;
      }
      rows.push_back(row);
    }
  }
  if (rows.empty() || rows[0].index != 0 || rows[0].build == nullptr) {
    std::fprintf(stderr, "%s: the first row must be the control, row 0, and built\n", argv[1]);
    return 2;
  }
  long stride = 16;
  const char* markdown_path = nullptr;
  for (int i = 2; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--objects" && i + 2 < argc) {
      // The two objects of a row, as CMake names the objects of a target:
      // one argument, the paths separated by semicolons.
      const int index = std::atoi(argv[i + 1]);
      for (Row& row : rows) {
        if (row.index != index) continue;
        for (const std::string& path : split(argv[i + 2], ';')) {
          if (path.find("fp_environment") != std::string::npos) {
            row.fp_environment_object = path;
          } else if (path.find("predicates") != std::string::npos) {
            row.predicates_object = path;
          }
        }
      }
      i += 2;
    } else if (arg == "--stride" && i + 1 < argc) {
      stride = std::atol(argv[++i]);
    } else if (arg == "--markdown" && i + 1 < argc) {
      markdown_path = argv[++i];
    } else {
      std::fprintf(stderr, "unknown argument: %s\n", arg.c_str());
      return 2;
    }
  }
  if (stride < 1) stride = 1;

  Tally shipped, exchanged, unflagged;
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double infinity = std::numeric_limits<double>::infinity();
  const double specials[4] = {nan, -nan, infinity, -infinity};

  // Every build on one call.
  auto call_all = [&](Kind kind, Pred pred, const double* c) {
    const int exact = is_finite_kind(kind) ? oracle_sign(pred, c) : 0;
    const double shipped_value = SHIPPED.value(pred, c);
    judge(shipped, SHIPPED, kind, pred, c, exact, shipped_value);
    judge(exchanged, EXCHANGED, kind, pred, c, exact, shipped_value);
    judge(unflagged, UNFLAGGED, kind, pred, c, exact, shipped_value);
    for (Row& row : rows) {
      if (row.build) judge(row.tally, *row.build, kind, pred, c, exact, shipped_value);
    }
  };

  const Tier* tier = find_tier("quick");
  Hash64 corpus_hash;
  long position = 0;
  Rng choices(0x119);
  for_each_case(tier->cases_per_generator, [&](const Generator& generator, const double* coords) {
    const Pred pred = generator.pred;
    const int count = NUM_COORDS[pred];
    for (int i = 0; i < count; i++) corpus_hash.add_double(coords[i]);
    call_all(CORPUS, pred, coords);
    if (position++ % stride != 0) return;

    // The slice: this case at its own scale and rescaled, exactly, to both
    // ends of the format (the largest exponent 1000 and 1023, the lowest set
    // bit at 2^-1000 and 2^-1074).
    const Extent extent = extent_of(coords, count);
    double scaled[5][MAX_COORDS];
    int scales = 0;
    std::memcpy(scaled[scales++], coords, sizeof(double) * static_cast<std::size_t>(count));
    if (!extent.all_zero) {
      for (const int k : {1000 - (extent.highest - 1), 1023 - (extent.highest - 1),
                          -1000 - extent.lowest, -1074 - extent.lowest}) {
        if (extent.highest - 1 + k > 1023 || extent.lowest + k < -1074) continue;
        for (int i = 0; i < count; i++) scaled[scales][i] = std::ldexp(coords[i], k);
        call_all(BEYOND, pred, scaled[scales]);
        scales++;
      }
    }
    // One coordinate replaced, at every position: at the case's own scale by
    // each of the four special values, at the others by one of them.
    for (int s = 0; s < scales; s++) {
      double c[MAX_COORDS];
      std::memcpy(c, scaled[s], sizeof(double) * static_cast<std::size_t>(count));
      for (int i = 0; i < count; i++) {
        const double saved = c[i];
        if (s == 0) {
          for (const double special : specials) {
            c[i] = special;
            call_all(ONE_NOT_FINITE, pred, c);
          }
        } else {
          c[i] = specials[choices.below(4)];
          call_all(ONE_NOT_FINITE, pred, c);
        }
        c[i] = saved;
      }
      // Several replaced.
      const int first = static_cast<int>(choices.below(static_cast<std::uint64_t>(count)));
      for (int i = 0; i < count; i++) {
        const bool replace = choices.below(3) == 0;
        if (i == first || replace) c[i] = specials[choices.below(4)];
      }
      call_all(SEVERAL_NOT_FINITE, pred, c);
    }
    // Every coordinate replaced: by one value, and by a mixture.
    double c[MAX_COORDS];
    for (const double special : specials) {
      for (int i = 0; i < count; i++) c[i] = special;
      call_all(ALL_NOT_FINITE, pred, c);
    }
    for (int i = 0; i < count; i++) c[i] = specials[choices.below(4)];
    call_all(ALL_NOT_FINITE, pred, c);
  });

  // ---- What is required -----------------------------------------------------
  std::printf("the scan of floating-point options behind the project's own\n");
  for (int k = 0; k < NUM_KINDS; k++) {
    std::printf("  %-32s %9ld calls of each build\n", KIND_NAME[k], shipped.calls[k]);
  }
  CHECK(corpus_hash.value() == tier->corpus_hash);
  // The shipped library: exact, and the contract kept.
  CHECK(shipped.sum(shipped.wrong_value_sign, true) == 0);
  CHECK(shipped.sum(shipped.wrong_sign_form, true) == 0);
  CHECK(shipped.sum(shipped.not_nan, false) == 0);
  CHECK(shipped.sum(shipped.not_flagged, false) == 0);
  CHECK(shipped.corpus_values.value() == tier->library_value_hash);
  CHECK(shipped.calls[BEYOND] > 10000 && shipped.calls[ONE_NOT_FINITE] > 100000 &&
        shipped.calls[SEVERAL_NOT_FINITE] > 10000 && shipped.calls[ALL_NOT_FINITE] > 10000);
  // The control: the shipped library's results.
  const Tally& control_tally = rows[0].tally;
  CHECK(control_tally.sum(control_tally.value_differs, true) == 0);
  CHECK(control_tally.sum(control_tally.wrong_value_sign, true) == 0);
  CHECK(control_tally.sum(control_tally.wrong_sign_form, true) == 0);
  CHECK(control_tally.sum(control_tally.not_nan, false) == 0);
  CHECK(control_tally.sum(control_tally.not_flagged, false) == 0);
  CHECK(control_tally.corpus_values.value() == tier->library_value_hash);
  // NEGATIVE CONTROLS: both kinds of difference are seen.
  const long finite_calls = shipped.sum(shipped.calls, true);
  const long not_finite_calls = shipped.sum(shipped.calls, false);
  std::printf("negative control, the first two points exchanged: %ld of %ld finite calls with a "
              "wrong sign of the value, %ld of the sign-returning form; %ld of %ld calls that "
              "are not finite without a NaN, %ld without SHEWCHUK_SIGN_NOT_FINITE\n",
              exchanged.sum(exchanged.wrong_value_sign, true), finite_calls,
              exchanged.sum(exchanged.wrong_sign_form, true),
              exchanged.sum(exchanged.not_nan, false), not_finite_calls,
              exchanged.sum(exchanged.not_flagged, false));
  CHECK(exchanged.sum(exchanged.wrong_value_sign, true) > finite_calls / 2);
  CHECK(exchanged.sum(exchanged.wrong_sign_form, true) > finite_calls / 2);
  CHECK(exchanged.sum(exchanged.value_differs, true) > finite_calls / 2);
  CHECK(exchanged.sum(exchanged.not_nan, false) == 0);
  CHECK(exchanged.sum(exchanged.not_flagged, false) == 0);
  std::printf("negative control, a NaN and SHEWCHUK_SIGN_NOT_FINITE turned into 0: %ld of %ld "
              "finite calls with a wrong sign; %ld of %ld calls that are not finite without a "
              "NaN, %ld without SHEWCHUK_SIGN_NOT_FINITE\n",
              unflagged.sum(unflagged.wrong_value_sign, true) +
                  unflagged.sum(unflagged.wrong_sign_form, true),
              finite_calls, unflagged.sum(unflagged.not_nan, false), not_finite_calls,
              unflagged.sum(unflagged.not_flagged, false));
  CHECK(unflagged.sum(unflagged.wrong_value_sign, true) == 0);
  CHECK(unflagged.sum(unflagged.wrong_sign_form, true) == 0);
  CHECK(unflagged.sum(unflagged.value_differs, true) == 0);
  CHECK(unflagged.sum(unflagged.not_nan, false) == not_finite_calls);
  CHECK(unflagged.sum(unflagged.not_flagged, false) == not_finite_calls);

  // ---- The table --------------------------------------------------------------
  std::string table;
  table += "| options behind the project's own | predefined macros that change | the source as "
           "it is | object code of `predicates.cpp` | of `fp_environment.cpp` | finite input: "
           "values that are not the shipped library's (of them, a zero of the other sign) | "
           "finite input: wrong sign of the value | of the sign-returning form | not finite: no "
           "NaN | not finite: no `SHEWCHUK_SIGN_NOT_FINITE` (returned instead) |\n";
  table += "|---|---|---|---|---|--:|--:|--:|--:|--:|\n";
  long rows_with_wrong_signs = 0;
  for (const Row& row : rows) {
    const Tally& t = row.tally;
    std::string line = "| " + (row.index == 0 ? std::string("none (the control)")
                                              : "`" + cell(row.flags) + "`");
    line += " | " + macros_cell(row.macros) + " | " + cell(row.guard);
    if (!row.build) {
      line += " | not built: " + cell(row.status) + " | | | | | | |\n";
      table += line;
      continue;
    }
    char instead[96];
    std::snprintf(instead, sizeof instead, " (-1: %ld, 0: %ld, +1: %ld, other: %ld)",
                  t.returned_instead[0], t.returned_instead[1], t.returned_instead[2],
                  t.returned_instead[3]);
    char zeros[48];
    std::snprintf(zeros, sizeof zeros, " (%ld)", t.sum(t.zero_sign_differs, true));
    const long not_flagged = t.sum(t.not_flagged, false);
    line += " | " + (row.index == 0 ? std::string("the control's")
                                    : object_verdict(row, rows[0], false));
    line += " | " + (row.index == 0 ? std::string("the control's")
                                    : object_verdict(row, rows[0], true));
    line += " | " + count_of(t.sum(t.value_differs, true), finite_calls) +
            (t.sum(t.value_differs, true) ? zeros : "");
    line += " | " + count_of(t.sum(t.wrong_value_sign, true), finite_calls);
    line += " | " + count_of(t.sum(t.wrong_sign_form, true), finite_calls);
    line += " | " + count_of(t.sum(t.not_nan, false), not_finite_calls);
    line += " | " + count_of(not_flagged, not_finite_calls) + (not_flagged ? instead : "");
    line += " |\n";
    table += line;
    if (t.sum(t.wrong_value_sign, true) + t.sum(t.wrong_sign_form, true) > 0) {
      rows_with_wrong_signs++;
    }
  }
  std::printf("\n%s\n", table.c_str());
  // Where the differences are, per kind of input, for the rows that have any.
  for (const Row& row : rows) {
    if (!row.build || row.index == 0) continue;
    const Tally& t = row.tally;
    const bool any = t.sum(t.value_differs, true) + t.sum(t.wrong_value_sign, true) +
                     t.sum(t.wrong_sign_form, true) + t.sum(t.not_nan, false) +
                     t.sum(t.not_flagged, false) > 0;
    if (!any) continue;
    std::printf("%s\n", row.flags.c_str());
    for (int k = 0; k < NUM_KINDS; k++) {
      if (is_finite_kind(static_cast<Kind>(k))) {
        std::printf("  %-32s %ld of %ld values differ (%ld a zero of the other sign), %ld wrong "
                    "signs of the value, %ld of the sign-returning form\n",
                    KIND_NAME[k], t.value_differs[k], t.calls[k], t.zero_sign_differs[k],
                    t.wrong_value_sign[k], t.wrong_sign_form[k]);
      } else {
        std::printf("  %-32s %ld of %ld without a NaN, %ld without SHEWCHUK_SIGN_NOT_FINITE\n",
                    KIND_NAME[k], t.not_nan[k], t.calls[k], t.not_flagged[k]);
      }
    }
    if (!t.first_wrong.empty()) {
      std::printf("  the first wrong sign for a finite input: %s\n", t.first_wrong.c_str());
    }
  }
  std::printf("%ld rows with a wrong sign for a finite input\n", rows_with_wrong_signs);
  if (markdown_path) {
    std::ofstream out(markdown_path);
    out << table;
    if (!out) {
      std::fprintf(stderr, "cannot write %s\n", markdown_path);
      return 2;
    }
  }
  return finish("the scan of floating-point options behind the project's own");
}
