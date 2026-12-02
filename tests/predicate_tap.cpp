#include "predicate_tap.h"

namespace shewchuk_test {
namespace {

PredicateTap* g_tap = nullptr;

double tap_orient2d(const double* a, const double* b, const double* c) {
  const double coords[6] = {a[0], a[1], b[0], b[1], c[0], c[1]};
  return g_tap->call(ORIENT2D, coords);
}
double tap_orient3d(const double* a, const double* b, const double* c, const double* d) {
  const double coords[12] = {a[0], a[1], a[2], b[0], b[1], b[2],
                             c[0], c[1], c[2], d[0], d[1], d[2]};
  return g_tap->call(ORIENT3D, coords);
}
double tap_incircle(const double* a, const double* b, const double* c, const double* d) {
  const double coords[8] = {a[0], a[1], b[0], b[1], c[0], c[1], d[0], d[1]};
  return g_tap->call(INCIRCLE, coords);
}
double tap_insphere(const double* a, const double* b, const double* c, const double* d,
                    const double* e) {
  const double coords[15] = {a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1],
                             c[2], d[0], d[1], d[2], e[0], e[1], e[2]};
  return g_tap->call(INSPHERE, coords);
}
const char* always_available() { return nullptr; }

}  // namespace

const Implementation& tap_implementation() {
  static const Implementation implementation = {
      "tap", "hands every call to the active PredicateTap (tests and benchmarks only)",
      tap_orient2d, tap_orient3d, tap_incircle, tap_insphere, always_available};
  return implementation;
}

void set_predicate_tap(PredicateTap* tap) { g_tap = tap; }

}  // namespace shewchuk_test
