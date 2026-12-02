// Point-set families for the Delaunay triangulators (delaunay.h): what the
// inputs of a mesh generator look like, from general position to exactly
// degenerate.
//
// Like the predicate generators (generators.h) they are deterministic and
// bit-identical on every platform: randomness comes from the splitmix64
// stream, and coordinates are built from +, -, *, /, sqrt, ldexp and integer
// conversions only (all correctly rounded).
#pragma once

#include <cstdint>
#include <vector>

namespace shewchuk_test {

struct PointSetFamily {
  const char* name;
  const char* description;
};

// The families, in a fixed order. Every family exists in two and in three
// dimensions, except `circle` (two only) and `sphere` (three only).
const std::vector<PointSetFamily>& all_point_set_families();
bool point_set_family_exists(const char* family, int dimension);

// About `count` points of the family (a grid is the largest whole grid with
// at most `count` points; never fewer than 8 are asked for), `dimension`
// coordinates each, back to back. Deterministic in the arguments. Empty if
// the family does not exist in that dimension.
std::vector<double> make_point_set(const char* family, int dimension, long count,
                                   std::uint64_t seed);

}  // namespace shewchuk_test
