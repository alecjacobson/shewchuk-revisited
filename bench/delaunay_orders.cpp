// The insertion orders of the Delaunay replay workloads, and the long-walk
// workloads: delaunay_suite(), delaunay_order(), stream_insertion_order() of
// delaunay_stream.h. docs/benchmarking.md, "Long walks".
//
// The workloads that delaunay_workloads() lists insert their points in the
// biased randomized order of tests/delaunay.h, which keeps point location
// short: about 9 orient2d calls per point in the plane. What the orientation
// tests cost on such a stream belongs to that order. The workloads here are
// the same triangulator on the same kind of points in an order that makes
// the walk long (tests/insertion_orders.h): a plain random order, and the
// points sorted by their first coordinate.
//
// Why the rows are here and not in the list of delaunay_stream.cpp, and why
// the orders are not part of tests/delaunay.cpp. The code of
// delaunay_stream.cpp stands in front of the timed loops in the program, and
// the object of tests/delaunay.cpp in front of the 1996 code and of the
// library; what either grows by moves them, by a block of 256 bytes or by
// more, which is a difference between two measurements that is none of the
// predicate's (docs/benchmarking.md, "The harness's own placement"). The
// code of this file lies behind all other code of the program
// (bench/CMakeLists.txt, "The code that lies behind all other code"), where
// its size moves nothing. A new Delaunay workload goes here.
#include <cstring>

#include "delaunay_stream.h"
#include "insertion_orders.h"
#include "predicate_ids.h"

namespace shewchuk_bench {

using namespace shewchuk_test;

namespace {

struct LongWalk {
  const char* name;
  int dimension;
  const char* family;
  // Points at scale 1. A long walk makes hundreds of orientation tests per
  // point where the short one makes 9 or 17 (336 in the plane with 100,000
  // points in a random order, and more with more points: the walk grows
  // like their square root), and the harness records one byte per call of
  // the timed triangulation and of the one of its warm-up stream. With
  // 100,000 points a row takes a few seconds and a process of the suite
  // 534 MB at its peak, where 200,000 in the plane took 681 MB
  // (docs/benchmarking.md, "Long walks", has what was measured).
  long points;
  InsertionOrder order;
  const char* description;
};

const LongWalk LONG_WALKS[] = {
    {"delaunay2d_uniform_random_order", 2, "uniform", 100000, InsertionOrder::Random,
     "Delaunay triangulation of points uniform in the unit square, inserted in a plain random "
     "order: a long walk"},
    {"delaunay2d_uniform_sorted_by_x", 2, "uniform", 100000, InsertionOrder::SortedByX,
     "Delaunay triangulation of points uniform in the unit square, inserted in the order of "
     "their first coordinate: a long walk along the advancing front"},
    {"delaunay2d_rotated_grid_random_order", 2, "rotated_grid", 100000, InsertionOrder::Random,
     "Delaunay triangulation of a rotated grid rounded to doubles, inserted in a plain random "
     "order: a long walk through nearly collinear points"},
    {"delaunay3d_uniform_random_order", 3, "uniform", 100000, InsertionOrder::Random,
     "Delaunay triangulation of points uniform in the unit cube, inserted in a plain random "
     "order: a long walk"},
};

std::vector<WorkloadSpec> with_long_walks(std::vector<WorkloadSpec> workloads) {
  for (const LongWalk& walk : LONG_WALKS) {
    WorkloadSpec workload = {walk.name, walk.description, -1, {}, {0, 0, 0, 0}};
    workload.calls[walk.dimension == 2 ? ORIENT2D : ORIENT3D] = 1;
    workload.calls[walk.dimension == 2 ? INCIRCLE : INSPHERE] = 1;
    workload.dimension = walk.dimension;
    workload.point_set = walk.family;
    workload.points = walk.points;
    workloads.push_back(workload);
  }
  return workloads;
}

}  // namespace

const std::vector<WorkloadSpec>& delaunay_suite() {
  static const std::vector<WorkloadSpec> suite = with_long_walks(delaunay_workloads());
  return suite;
}

InsertionOrder delaunay_order(const WorkloadSpec& spec) {
  for (const LongWalk& walk : LONG_WALKS) {
    if (std::strcmp(walk.name, spec.name) == 0) return walk.order;
  }
  return InsertionOrder::Biased;
}

std::vector<int> stream_insertion_order(const double* points, long count,
                                        const WorkloadSpec& spec, std::uint64_t seed) {
  return insertion_order(delaunay_order(spec), points, count, spec.dimension, seed);
}

}  // namespace shewchuk_bench
