// all_workloads(): the workloads that workloads.cpp lists, and behind them the
// opt-in rows for the widest widths of the floating-point domain, by the
// stage of the reference (docs/benchmarking.md, "The sliver").
//
// Why the rows are here and not in the list of workloads.cpp. The code of
// that list stands in front of the timed loops of sign_kernel.cpp and of the
// library in the program, and every row more makes it longer and moves them:
// by a block of 256 bytes, or by 512, which is a difference between two
// measurements that is none of the predicate's (docs/benchmarking.md, "The
// harness's own placement"). The code of this file lies behind all other
// code of the program (bench/CMakeLists.txt, "The code that lies behind all
// other code"), where its size moves nothing. A new workload goes here.
#include <cstring>

#include "generators.h"
#include "stages.h"
#include "workloads.h"

namespace shewchuk_bench {

using namespace shewchuk_test;

namespace {

std::vector<WorkloadSpec> with_widest_rows(std::vector<WorkloadSpec> workloads) {
  // `sliver_widest`, which workloads.cpp lists: its families (the widest_span
  // families of tests/generators.cpp) and its minimum width (one past the
  // widest fast tier of the integer stage).
  std::vector<Component> widest_span;
  int sliver_width = 0;
  for (const WorkloadSpec& workload : workloads) {
    if (std::strcmp(workload.name, "sliver_widest") == 0) {
      widest_span = workload.components;
      sliver_width = workload.min_width;
    }
  }
  // The same five families for insphere with the bands at the edge of its
  // floating-point domain (find_edge_generator() below): the edge family of
  // library.input_domain.
  const std::vector<Component> edge_span = {{"edge_span_degenerate", 0.2},
                                            {"edge_span_degenerate_ulps", 0.2},
                                            {"edge_span_degenerate_one_coordinate", 0.2},
                                            {"edge_span_box", 0.2},
                                            {"edge_span_box_ulps", 0.2}};
  // The widest three widths of the floating-point domain of insphere, 382 to
  // 384 bits: the widths at which the wide tier of the integer stage computes
  // with seven limbs per coordinate difference where 318 to 381 bits take six
  // (limbs_for_width() of src/integer_stage.h: (width + 3 + 63) / 64). The
  // widest cases of `sliver_widest` are 376 bits wide.
  const int edge_width = 382;
  // Calls are listed as {orient2d, orient3d, incircle, insphere}.
  const std::vector<WorkloadSpec> rows = {
      // The widest widths by the stage of the reference: what a call costs
      // that stage B, Bx or C of 1996 decides, and one that goes through
      // stages B and C into the wide tier, where the wide tier computes with
      // the most limbs that the floating-point domain asks of it (eight for
      // orient3d, seven for incircle; insphere: the edge rows below). Not
      // orient2d, whose sliver is all stage D.
      {"sliver_widest_B", "the `sliver_widest` cases the reference decides in its second filter",
       STAGE_B, widest_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_widest_Bx",
       "the `sliver_widest` cases the reference decides because every difference tail is zero",
       STAGE_BX, widest_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_widest_C", "the `sliver_widest` cases the reference decides in its third filter",
       STAGE_C, widest_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      {"sliver_widest_D", "the `sliver_widest` cases the reference decides in its exact stage",
       STAGE_D, widest_span, {0, 1 << 13, 1 << 13, 1 << 12}, sliver_width, 0, true},
      // insphere at the last three widths of its floating-point domain, where
      // the wide tier takes a seventh limb: the most expensive call of
      // insphere inside the domain is a case of `sliver_edge_D`.
      {"sliver_edge",
       "insphere: the same kind of case at the widest three widths of its floating-point "
       "domain, 382 to 384 bits (exponents 199 to 201 and -130 to -128)",
       REACHES_INTEGER_STAGE, edge_span, {0, 0, 0, 1 << 12}, edge_width, 0, true},
      {"sliver_edge_B", "the `sliver_edge` cases the reference decides in its second filter",
       STAGE_B, edge_span, {0, 0, 0, 1 << 12}, edge_width, 0, true},
      {"sliver_edge_Bx",
       "the `sliver_edge` cases the reference decides because every difference tail is zero",
       STAGE_BX, edge_span, {0, 0, 0, 1 << 12}, edge_width, 0, true},
      {"sliver_edge_C", "the `sliver_edge` cases the reference decides in its third filter",
       STAGE_C, edge_span, {0, 0, 0, 1 << 12}, edge_width, 0, true},
      {"sliver_edge_D", "the `sliver_edge` cases the reference decides in its exact stage",
       STAGE_D, edge_span, {0, 0, 0, 1 << 12}, edge_width, 0, true},
  };
  workloads.insert(workloads.end(), rows.begin(), rows.end());
  return workloads;
}

}  // namespace

const std::vector<WorkloadSpec>& all_workloads() {
  static const std::vector<WorkloadSpec> workloads = with_widest_rows(listed_workloads());
  return workloads;
}

// The edge family of library.input_domain (tests/test_input_domain.cpp, "The
// edge family"): the five families of the sliver for insphere with the
// exponent bands at the edge of its floating-point domain, exponents 199 to
// 201 and -130 to -128. A case with a value of each band is 380 to 384 bits
// wide, less the trailing zeros of its lowest value; a perturbation that
// carries a value into the next binade leaves the domain, and such a case is
// not kept (WorkloadStream::keeps()). The generators are those of the test,
// from tests/generators.cpp, under another name.
const Generator* find_edge_generator(const std::string& name) {
  static const std::vector<Generator> generators =
      span_generators(INSPHERE, "edge_span", 128, 130, 199, 201);
  for (const Generator& generator : generators) {
    if (generator.name == name) return &generator;
  }
  return nullptr;
}

}  // namespace shewchuk_bench
