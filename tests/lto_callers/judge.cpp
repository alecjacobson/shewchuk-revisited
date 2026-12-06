// The judge of the scan of link-time-optimized callers
// (tools/lto_caller_scan.py). It hands the callers of caller.cpp inputs and
// compares, bit for bit, what each returns with what the same source returns
// when it is built the way the library is shipped: the project's flags, no
// link-time optimization, under other names (ref_<predicate>).
//
//   judge CASES
//
// CASES inputs per family and predicate. One line per predicate on standard
// output, tab-separated:
//   predicate, cases, other values, other signs, values that are not finite,
//   calls with a coordinate that is not finite, such calls that did not
//   return a NaN, calls the caller counted (0 unless it counts),
//   then the other values per family.
//
// The families:
//   uniform    coordinates uniform in [-1, 1);
//   near       the last point computed in doubles to lie on the line, plane,
//              circle or sphere of the others: off it by a few rounding
//              errors;
//   threshold  the same, with one coordinate of the last point moved by 1 to
//              256 units in the last place: around where a first filter
//              begins to certify, which is where a filter with other
//              arithmetic certifies other calls;
//   lattice    integers in [-4, 4]: every operation of a first filter exact;
//   scaled     `threshold` times a power of two between 2^-200 and 2^200.
// Calls with a coordinate that is not finite: a uniform case with one
// coordinate, each in turn, replaced by a NaN, +infinity or -infinity.
//
// Not compiled for link-time optimization and with no option of the
// fast-math family: what a function of the caller returns passes through a
// volatile object, so that nothing the caller's flags promise about that
// value reaches the comparisons made here. A NaN is told by its bits.
//
// Exit status: 0 if it ran. The numbers are the result; the script judges.
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
double scan_orient2d(const double* c, double* calls);
double scan_orient3d(const double* c, double* calls);
double scan_incircle(const double* c, double* calls);
double scan_insphere(const double* c, double* calls);
double ref_orient2d(const double* pa, const double* pb, const double* pc);
double ref_orient3d(const double* pa, const double* pb, const double* pc, const double* pd);
double ref_incircle(const double* pa, const double* pb, const double* pc, const double* pd);
double ref_insphere(const double* pa, const double* pb, const double* pc, const double* pd,
                    const double* pe);
}

namespace {

enum { ORIENT2D, ORIENT3D, INCIRCLE, INSPHERE, NUM_PREDS };
const char* const PRED_NAME[NUM_PREDS] = {"orient2d", "orient3d", "incircle", "insphere"};
const int DIM[NUM_PREDS] = {2, 3, 2, 3};
const int POINTS[NUM_PREDS] = {3, 4, 4, 5};
enum { UNIFORM, NEAR, THRESHOLD, LATTICE, SCALED, NUM_FAMILIES };

struct Random {
  std::uint64_t state;
  std::uint64_t next() {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
  // Uniform in [-1, 1), a multiple of 2^-52.
  double unit() { return static_cast<double>(next() >> 11) * 0x1p-52 - 1.0; }
  int below(int n) { return static_cast<int>(next() % static_cast<std::uint64_t>(n)); }
};

std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}
bool is_nan(double x) {
  const std::uint64_t magnitude = bits_of(x) & 0x7fffffffffffffffull;
  return magnitude > 0x7ff0000000000000ull;
}
bool is_finite(double x) {
  return (bits_of(x) & 0x7ff0000000000000ull) != 0x7ff0000000000000ull;
}
int sign_of(double x) { return (x > 0.0) - (x < 0.0); }

// The last point on the line, plane, circle or sphere of the others, as
// doubles compute it.
void near_degenerate(int pred, Random& random, double* c) {
  const int dim = DIM[pred], points = POINTS[pred];
  double* last = c + dim * (points - 1);
  if (pred == ORIENT2D || pred == ORIENT3D) {
    for (int i = 0; i < dim * (points - 1); i++) c[i] = random.unit();
    for (int k = 0; k < dim; k++) last[k] = c[k];
    for (int p = 1; p < points - 1; p++) {
      const double t = 1.5 * random.unit() + 0.5;
      for (int k = 0; k < dim; k++) last[k] += t * (c[dim * p + k] - c[k]);
    }
    return;
  }
  double centre[3], radius = 0.55 + 0.45 * random.unit();
  for (int k = 0; k < dim; k++) centre[k] = random.unit();
  for (int p = 0; p < points; p++) {
    const double u = random.unit(), v = random.unit();
    if (dim == 2) {
      const double s = 1.0 + u * u;
      c[2 * p] = centre[0] + radius * ((1.0 - u * u) / s);
      c[2 * p + 1] = centre[1] + radius * ((2.0 * u) / s);
    } else {
      const double s = 1.0 + u * u + v * v;
      c[3 * p] = centre[0] + radius * ((2.0 * u) / s);
      c[3 * p + 1] = centre[1] + radius * ((2.0 * v) / s);
      c[3 * p + 2] = centre[2] + radius * ((2.0 - s) / s);
    }
  }
}

void make_case(int pred, int family, Random& random, double* c) {
  const int n = DIM[pred] * POINTS[pred];
  switch (family) {
    case UNIFORM:
      for (int i = 0; i < n; i++) c[i] = random.unit();
      return;
    case NEAR:
      near_degenerate(pred, random, c);
      return;
    case LATTICE:
      for (int i = 0; i < n; i++) c[i] = static_cast<double>(random.below(9) - 4);
      return;
    default: {
      near_degenerate(pred, random, c);
      // One coordinate of the last point, by 2^0 to 2^8 units in the last
      // place, either way.
      double& moved = c[n - 1 - random.below(DIM[pred])];
      const double ulp = std::nextafter(std::fabs(moved), INFINITY) - std::fabs(moved);
      const double mantissa = 1.5 + 0.5 * random.unit();
      const int exponent_of_units = random.below(8);
      const double units = std::floor(std::ldexp(mantissa, exponent_of_units));
      moved += random.below(2) != 0 ? ulp * units : -ulp * units;
      if (family == SCALED) {
        const int exponent = random.below(401) - 200;
        for (int i = 0; i < n; i++) c[i] = std::ldexp(c[i], exponent);
      }
      return;
    }
  }
}

double call_scan(int pred, const double* c, double* calls) {
  volatile double through;
  switch (pred) {
    case ORIENT2D: through = scan_orient2d(c, calls); break;
    case ORIENT3D: through = scan_orient3d(c, calls); break;
    case INCIRCLE: through = scan_incircle(c, calls); break;
    default: through = scan_insphere(c, calls); break;
  }
  return through;
}

double call_reference(int pred, const double* c) {
  switch (pred) {
    case ORIENT2D: return ref_orient2d(c, c + 2, c + 4);
    case ORIENT3D: return ref_orient3d(c, c + 3, c + 6, c + 9);
    case INCIRCLE: return ref_incircle(c, c + 2, c + 4, c + 6);
    default: return ref_insphere(c, c + 3, c + 6, c + 9, c + 12);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: judge CASES\n");
    return 2;
  }
  const long cases = std::atol(argv[1]);
  const double not_finite[3] = {std::nan(""), INFINITY, -INFINITY};
  for (int pred = 0; pred < NUM_PREDS; pred++) {
    const int n = DIM[pred] * POINTS[pred];
    Random random{0x126u + static_cast<std::uint64_t>(pred)};
    long total = 0, other_values = 0, other_signs = 0, values_not_finite = 0;
    long by_family[NUM_FAMILIES] = {0, 0, 0, 0, 0};
    long not_finite_calls = 0, lost_nan = 0;
    double counted = 0.0;
    double c[15];
    for (int family = 0; family < NUM_FAMILIES; family++) {
      for (long i = 0; i < cases; i++) {
        make_case(pred, family, random, c);
        const double value = call_scan(pred, c, &counted);
        const double reference = call_reference(pred, c);
        total++;
        if (!is_finite(value)) values_not_finite++;
        if (bits_of(value) != bits_of(reference)) {
          other_values++;
          by_family[family]++;
        }
        if (!is_finite(value) || sign_of(value) != sign_of(reference)) other_signs++;
        if (family == UNIFORM && i % 8 == 0) {
          const long turn = i / 8;
          c[turn % n] = not_finite[turn % 3];
          not_finite_calls++;
          if (!is_nan(call_scan(pred, c, &counted))) lost_nan++;
        }
      }
    }
    std::printf("%s\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%.0f", PRED_NAME[pred], total, other_values,
                other_signs, values_not_finite, not_finite_calls, lost_nan, counted);
    for (int family = 0; family < NUM_FAMILIES; family++) std::printf("\t%ld", by_family[family]);
    std::printf("\n");
  }
  return 0;
}
