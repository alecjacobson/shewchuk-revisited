/* A program that contains one build of the library, for
 * tools/check_row_alignment.py to read: where the products of the integer
 * stage lie in a linked program, and which of their loads lie how far apart.
 * It calls each predicate once, so that the linker takes the library's
 * object, and checks the four signs, so that a program that does not run is
 * not read as one that does.
 *
 * ROW_ALIGNMENT_PREFIX names the build: shewchuk_ (the shipped library, the
 * default) or the prefix of a test-only build of the same source
 * (tests/CMakeLists.txt). */
#include <stdio.h>

#ifndef ROW_ALIGNMENT_PREFIX
#define ROW_ALIGNMENT_PREFIX shewchuk_
#endif
#define NAME2(prefix, name) prefix##name
#define NAME1(prefix, name) NAME2(prefix, name)
#define NAME(name) NAME1(ROW_ALIGNMENT_PREFIX, name)

double NAME(orient2d)(const double *pa, const double *pb, const double *pc);
double NAME(orient3d)(const double *pa, const double *pb, const double *pc, const double *pd);
double NAME(incircle)(const double *pa, const double *pb, const double *pc, const double *pd);
double NAME(insphere)(const double *pa, const double *pb, const double *pc, const double *pd,
                      const double *pe);

int main(void)
{
  static const double a[3] = {0.0, 0.0, 0.0}, b[3] = {1.0, 0.0, 0.0}, c[3] = {0.0, 1.0, 0.0};
  static const double d[3] = {0.0, 0.0, 1.0}, e[3] = {0.25, 0.25, 0.25}, f[3] = {0.25, 0.25, 0.0};
  const int ok = NAME(orient2d)(a, b, c) > 0.0 && NAME(orient3d)(a, b, c, d) < 0.0 &&
                 NAME(incircle)(a, b, c, f) > 0.0 && NAME(insphere)(a, b, c, d, e) < 0.0;
  printf("%s\n", ok ? "OK: the four predicates of this build answer" : "FAILED: a sign is wrong");
  return ok ? 0 : 1;
}
