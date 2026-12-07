// Inputs that drive each floating-point filter to its error bound, and inputs
// on which an estimate equals its bound: two fixed families of
// test_filter_soundness.cpp.
//
// On the corpus no evaluation of a filter needs more than 0.32 to 0.97 of
// its error bound (docs/testing.md), so the soundness test could not tell an
// error-bound constant from one that is a good deal smaller. On the rows of
// FILTER_EXTREMES the rounding errors of the estimate are about as large as
// they can be and add up. The test requires that every row still needs at
// least the share recorded with it, and no more than the whole bound; its
// negative control, a build with constants that are a little too small,
// must fail on them. (That is said of the first filters and of orient2d. The
// rows at the end of the table, for stages B and C of orient3d, incircle and
// insphere, need 0.57 to 0.75 and 0.15 to 0.20 of their bounds, and the
// constants of the control are too small by as much.)
//
// WHERE THE ROWS COME FROM. From search_filter_extremes.cpp, whose comment
// says how such inputs are constructed and searched for. The comment above
// each group of rows is the command line that printed them (the tool is
// built with the tests; every run is one process of less than five minutes
// on the machine the table was made on). The search is deterministic, so
// the same command line prints the same rows again. Three rows are not the
// output of that tool, and their comments say so: the first, which the
// review of pull request #87 constructed by hand and which was the first to
// show that the corpus was far from the bounds; and one row each for
// incircle and insphere that the review of the pull request which added
// this table found with a search of its own, started from the tool's rows
// (it needs more of the bound than they do: the tool's rows are what one
// search reached, not the most there is to reach).
//
// A row records the share that was measured, rounded down in the seventh
// decimal place.
#pragma once

#include "predicate_ids.h"
#include "stages.h"

namespace shewchuk_test {

// What a row is an extreme of. `share` is, by kind:
//   EXTREME_NEEDS       the share of its bound that the evaluation needs
//                       (FilterError::needed): the claim the test checks.
//                       The filter may certify, with room to spare
//   EXTREME_UNDECIDED   |estimate - determinant| / bound of an evaluation on
//                       which the filter does not certify: one whose sign
//                       the constant decides
//   EXTREME_WRONG_SIGN  |estimate| / bound of an estimate that has the sign
//                       the determinant does not have (or is not zero where
//                       the determinant is); the filter does not certify.
//                       With a constant smaller by more than this share the
//                       library returns a wrong sign on the input
enum ExtremeKind { EXTREME_NEEDS = 0, EXTREME_UNDECIDED = 1, EXTREME_WRONG_SIGN = 2 };
inline constexpr int NUM_EXTREME_KINDS = 3;

struct FilterExtreme {
  Pred pred;
  int stage;  // STAGE_A, STAGE_B or STAGE_C: the filter the row is aimed at
  ExtremeKind kind;
  double share;
  double coords[MAX_COORDS];
};

inline constexpr FilterExtreme FILTER_EXTREMES[] = {
    // Constructed by hand in the review of pull request #87: every rounding
    // of the first test maximal and aligned, the estimate exactly 0, the
    // determinant positive.
    {ORIENT2D, STAGE_A, EXTREME_UNDECIDED, 0.9999992,
     {0x1.0000004000004p+0, -0x1.0000004p+0, -0x1.0000002000001p+0, 0x1.0000001fffffep+0,
      -0x1.ffffep-54, -0x1.ffffep-54}},
    // search_filter_extremes --refine --filter orient2d.A --objective undecided --evaluations 2000 --restarts 1
    // (--refine with --restarts 1 starts from the first row of the kind in
    // this table, which is the row above and has to stay the first for the
    // command line to print this row again. It needs 0.99999997 of the bound,
    // more than any other row for this filter.)
    {ORIENT2D, STAGE_A, EXTREME_UNDECIDED, 0.9999998,
     {0x1.0000004000004p+0, -0x1.0000003ffffffp+0, -0x1.0000002000001p+0, 0x1.0000001fffffep+0,
      -0x1.ffffff7ffffe9p-54, -0x1.ffffff7ffffe8p-54}},
    // search_filter_extremes --filter orient2d.A --seed 1 --evaluations 6000000
    {ORIENT2D, STAGE_A, EXTREME_NEEDS, 0.9999995,
     {0x1.0000029f6de47p+0, -0x1.6cee175a2801bp-26, -0x1.672b922c8b9d5p-28, 0x1.000002a218a8cp+0,
      0x1p-53, 0x1.0000000000002p-53}},
    {ORIENT2D, STAGE_A, EXTREME_UNDECIDED, 0.9999993,
     {0x1.00000a73e6b3dp+0, 0x1.00000a85526e8p+0, 0x1.00000144b0c3p+0, 0x1.000001561c7d7p+0,
      0x1p-53, 0x1p-53}},
    {ORIENT2D, STAGE_A, EXTREME_WRONG_SIGN, 0.6666665,
     {0x1.fffc489390a2bp-1, 0x1.0000002f68342p+0, 0x1.0000002ee1963p+0, 0x1.0001dc17f6333p+0,
      0x1.d726ab0e783f8p-31, 0x1p-53}},
    // search_filter_extremes --filter orient2d.B --seed 1 --evaluations 6000000
    {ORIENT2D, STAGE_B, EXTREME_NEEDS, 0.9999998,
     {0x1.0000000000001p+0, -0x1p+0, -0x1.0000000000003p+0, 0x1.0000000000001p+0,
      -0x1p-53, 0x1.ffffffffffffep-54}},
    {ORIENT2D, STAGE_B, EXTREME_UNDECIDED, 0.9999998,
     {0x1.0000000000001p+0, -0x1.0000000000002p+0, -0x1.0000000000001p+0, 0x1.0000000000001p+0,
      0x1.fffffffffffffp-54, 0x1.fffffffffffffp-54}},
    {ORIENT2D, STAGE_B, EXTREME_WRONG_SIGN, 0.9999998,
     {0x1.000000139d28cp+0, -0x1.000000e47203ep+0, -0x1p+0, 0x1.000000d0d4db3p+0,
      0x1.fffffff9da392p-54, 0x1.ffffffd991522p-54}},
    // search_filter_extremes --filter orient2d.C --seed 1 --evaluations 6000000
    {ORIENT2D, STAGE_C, EXTREME_NEEDS, 0.8055554,
     {0x1.000000589ac35p+0, -0x1.000000589ac34p+0, -0x1.00000080e11c2p+0, 0x1.00000080e11c1p+0,
      -0x1.ffffff01bf259p-54, -0x1.fffffffffffffp-54}},
    {ORIENT2D, STAGE_C, EXTREME_UNDECIDED, 0.3999998,
     {0x1.0000000000194p+0, -0x1.00000000001b7p+0, -0x1.000000000017dp+0, 0x1.000000000019ep+0,
      -0x1.fffffffffffffp-54, -0x1.ffffffffff9afp-54}},
    {ORIENT2D, STAGE_C, EXTREME_WRONG_SIGN, 0.1111090,
     {0x1.0000000000001p+0, -0x1.0000df155ec63p+0, -0x1.0000000000002p+0, 0x1.0000df155ec62p+0,
      -0x1.00000000092e3p-53, -0x1.ffffffffeda39p-54}},
    // search_filter_extremes --filter orient3d.A --objective needs --seed 1 --evaluations 12000000
    {ORIENT3D, STAGE_A, EXTREME_NEEDS, 0.9999893,
     {0x1.0003f97eb9863p+0, 0x1.000004dfbf4ccp+0, 0x1.fc71dda3e63afp-37, 0x1.032784e315ef8p-6,
      -0x1.000188c1ec28ep+0, -0x1.000009acfd5dp+0, 0x1.00008c1fe140ap+0, 0x1.fcb776d177fddp-68,
      -0x1.00016da14e62p-25, 0x1p-53, 0x1.fffffffffffc6p-54, 0x1.000094f5b8001p-53}},
    // search_filter_extremes --filter orient3d.A --objective undecided --seed 1 --evaluations 12000000
    {ORIENT3D, STAGE_A, EXTREME_UNDECIDED, 0.9285706,
     {0x1.5c493cc9e8b8ap-28, -0x1.00000d6427fbdp+0, -0x1.0000052832f24p+0, 0x1.0000016f678d2p+0,
      0x1.0000054cedadbp+0, -0x1.a01d1ef0643efp-26, 0x1.000007b7a97bfp+0, -0x1.0dc1367cdae29p-30,
      -0x1.000003afb4751p+0, 0x1p-53, 0x1.0000000000001p-53, 0x1p-53}},
    // search_filter_extremes --filter orient3d.A --objective wrong_sign --seed 1 --evaluations 12000000
    {ORIENT3D, STAGE_A, EXTREME_WRONG_SIGN, 0.7142743,
     {-0x1.000333994ae7cp+0, -0x1.4bd1b6553c76fp-50, -0x1.0000d267e3d43p+0, 0x1.0000456eabfefp+0,
      -0x1.fffb8a743e4cbp-1, 0x1.22463f17bc174p-52, 0x1.eef430989ae02p-114, 0x1.ffffe3995c5b1p-1,
      0x1.000010d7107c4p+0, 0x1.1a38c7eae2cb5p-53, 0x1.90ea52b4cf1f7p-54, 0x1.e22837d676d67p-54}},
    // search_filter_extremes --filter incircle.A --objective needs --seed 1 --evaluations 16000000
    {INCIRCLE, STAGE_A, EXTREME_NEEDS, 0.9606497,
     {0x1.000fffb3e88b2p+0, 0x1.e75c2bce4caecp-25, 0x1.000ff1d3dc19fp-20, 0x1.b6fd948ce3b45p-42,
      -0x1.2aa92bcc77a3p-32, 0x1.000f80b3ffcp+0, 0x1.00065p-53, 0x1.00000081a5c01p-53}},
    // search_filter_extremes --filter incircle.A --objective needs --seed 3 --evaluations 16000000
    {INCIRCLE, STAGE_A, EXTREME_NEEDS, 0.9962507,
     {0x1.00100500c701dp+0, 0x1.fed2fc6722dcdp-11, 0x1.0010001bee0b9p-20, 0x1.500db49037fffp-70,
      0x1.ff97f56eda3acp-21, 0x1.0010044ad31afp+0, 0x1.00065p-53, 0x1.00001b04e6272p-53}},
    // Not from the tool: found by the review of the pull request that added
    // this table, by hill climbing with moves of its own from the row above.
    {INCIRCLE, STAGE_A, EXTREME_NEEDS, 0.9972199,
     {0x1.00100500c581bp+0, 0x1.fed2fc6722dbap-11, 0x1.0010001bee0cp-20, 0x1.50460a07e02eep-70,
      0x1.ff984588a35a8p-21, 0x1.0010044ad31aep+0, 0x1.0005300007ad9p-53, 0x1.00009ae514727p-53}},
    // search_filter_extremes --filter incircle.A --objective undecided --seed 1 --evaluations 24000000
    {INCIRCLE, STAGE_A, EXTREME_UNDECIDED, 0.6978715,
     {-0x1.001006392084ep-40, 0x1.001500a067f6ap+0, -0x1.001007e0781d2p-40, -0x1.0010077b16c8fp+0,
      -0x1.0013061e5c23p+0, 0x1.0010039e3a06dp+20, 0x1.00000111bdp-53, 0x1.000f9p-33}},
    // search_filter_extremes --filter incircle.A --objective wrong_sign --seed 1 --evaluations 24000000
    {INCIRCLE, STAGE_A, EXTREME_WRONG_SIGN, 0.5994204,
     {0x1.fffe431953bp-41, 0x1.0011082145af8p+0, 0x1.000de36ee0e91p-40, -0x1.000e84a9952a1p+0,
      0x1.000ff9af40bd4p+0, 0x1.001081fa3c968p+20, -0x1.ffffbc723e283p-54, 0x1.ff916p-34}},
    // search_filter_extremes --filter insphere.A --objective needs --seed 1 --evaluations 12000000
    {INSPHERE, STAGE_A, EXTREME_NEEDS, 0.8665899,
     {-0x1.03566c3e237aap-20, 0x1.f2eb996880696p-32, 0x1.001002ffb997dp+0, 0x1.0010075fff386p-20,
      0x1.265408b18b20dp-51, 0x1.fc887f4396f55p-53, -0x1.1c8c3b1c5184ap-22, 0x1.001000803633p+0,
      -0x1.06a59a48ae0ecp-22, 0x1.000fafdef9fa2p+0, -0x1.00bd0de0a20f7p-75, -0x1.694f9cd832086p-27,
      0x1.0000900000001p-53, 0x1.000c36828a0eep-53, 0x1.0000001ff0232p-53}},
    // search_filter_extremes --filter insphere.A --objective needs --seed 3 --evaluations 10000000
    {INSPHERE, STAGE_A, EXTREME_NEEDS, 0.8904493,
     {-0x1.0004c9ea81fb4p+2, -0x1.0000072be6849p+0, 0x1.fff8e3788159cp-12, 0x1.000006afefe4cp+10,
      -0x1.f8399c66cc8b8p-11, -0x1.3dd3d2d0e3977p-16, 0x1.000031fc3c21dp+0, 0x1.15fab2aead0d8p-55,
      0x1.1f3591b7bbc1ep-27, -0x1.00000354b5676p+0, -0x1.ec23922313e46p-36, 0x1.000004411310cp+0,
      0x1.fc7ffffffffffp-44, -0x1.cf9f543e7affcp-49, 0x1.60fe3f06ap-45}},
    // Not from the tool: found by the review of the pull request that added
    // this table, by hill climbing with moves of its own from the row above.
    {INSPHERE, STAGE_A, EXTREME_NEEDS, 0.9317381,
     {-0x1.0004c9ea6f10ep+2, -0x1.0000072be4e0dp+0, 0x1.fffb81605a3dap-12, 0x1.010006b69f7b2p+10,
      -0x1.f838e46d8c65ap-11, -0x1.3989a335b8de5p-16, 0x1.000031fc48707p+0, 0x1.049defab63e2p-55,
      0x1.1f0387b57f7bdp-27, -0x1.00000358ee136p+0, -0x1.ec211056ad611p-36, 0x1.000004411256ep+0,
      0x1.fe7fffd7f48fcp-44, -0x1.cfe4c74a2b6fbp-49, 0x1.60ffff30657dcp-45}},
    // search_filter_extremes --filter insphere.A --objective undecided --seed 1 --evaluations 12000000
    {INSPHERE, STAGE_A, EXTREME_UNDECIDED, 0.5965546,
     {0x1.fc100b2220a24p+29, 0x1.ef9721ac39b23p-47, -0x1.041002f7bd1ccp+15, -0x1.fded91b9c9981p-1,
      0x1.203a0f9b4cefcp-22, -0x1.a9b7ef87e30bbp-30, -0x1.00100607ffca9p+0, 0x1.000f033f3bba3p-30,
      -0x1.30c0e5a3bf744p-22, -0x1.001006ffff3fp+30, 0x1.000ff876e4bp+15, -0x1.881e0c112db51p-23,
      0x1.ffffffd4p-24, 0x1.fffffffd90001p-39, 0x1.ffffffeff03p-39}},
    // search_filter_extremes --filter insphere.A --objective wrong_sign --seed 1 --evaluations 12000000
    {INSPHERE, STAGE_A, EXTREME_WRONG_SIGN, 0.4015236,
     {0x1.f80e7bfea4cccp+29, 0x1.b86df886be3c3p-24, 0x1.056a449f028bp+15, 0x1.fc10038b6b914p-1,
      0x1.4a5e91a158806p-22, 0x1.0401fec511eap-30, 0x1.04100f1fffffcp+0, 0x1.fc1006400fe52p-31,
      0x1.72b9949e9b499p-22, 0x1.040ff13e7269cp+30, 0x1.fc1005d018f76p+14, -0x1.dbd033eba70ebp+4,
      0x1.fffffff7a0989p-24, 0x1.00000012031f7p-38, 0x1.ffffffe635a5fp-39}},
    // search_filter_extremes --filter insphere.A --objective wrong_sign --seed 2 --evaluations 12000000
    {INSPHERE, STAGE_A, EXTREME_WRONG_SIGN, 0.4305822,
     {0x1.e49f24ae514d9p+33, 0x1.f04f1d21dd8b9p-44, 0x1.0c2c99e0049bbp+44, 0x1.f422a592b3c32p-1,
      0x1.ed38d722d860ep-24, -0x1.c49690892370fp-27, 0x1.0bec513707874p+0, 0x1.2301ca9e38f6fp-49,
      0x1.970d58eecec91p-22, -0x1.0bf6bb0e0d63fp+30, 0x1.4d0751fc49107p+14, 0x1.9b830473b0589p+2,
      -0x1.e17bef147f15cp-9, 0x1.f04f5d6649374p-44, 0x1.fffa72dc3df97p-37}},
    // --- Stages B and C of orient3d, incircle and insphere: calls that reach them
    // in the shipped flow, so more than 317 bits wide, with the first filter
    // not certifying. The search has no skeletons for these stages; each
    // search started from the first row of its filter, a case of the corpus,
    // which has to stay the first for the command line to print its row
    // again. Rows of the kind "needs" only. A row for stage C has an
    // estimate of the stage B in front of it that is below 1/32 of its bound
    // (the search requires that), so that the row still reaches stage C in the
    // build of the negative control, whose bound of stage B is too small, and
    // so that the term of the bound of stage C that the control leaves as it
    // is, resulterrbound times that estimate, is a small part of the bound.
    //
    // The case of the quick corpus that needs the most of this bound in the
    // shipped flow (library.filter_soundness prints it): where the search of
    // the next row starts.
    {ORIENT3D, STAGE_B, EXTREME_NEEDS, 0.6310030,
     {-0x1.fb007069059fbp+149, -0x1.14e2839bf9f7bp-122, -0x1.0857ee848a952p-125,
      0x1.fb007069059ffp+149, 0x1.14e2839bf9f7ap-122, 0x1.0857ee848a954p-125,
      0x1.fb007069059fcp+149, -0x1.14e2839bf9f7dp-122, -0x1.0857ee848a954p-125,
      -0x1.fb007069059fdp+149, 0x1.14e2839bf9f7cp-122, 0x1.0857ee848a953p-125}},
    // search_filter_extremes --refine --filter orient3d.B --objective needs
    // --evaluations 24000000 --restarts 1
    {ORIENT3D, STAGE_B, EXTREME_NEEDS, 0.6666665,
     {0x1.f2500810aeae9p+71, -0x1.1478fcae3542fp-122, -0x1.078b716121f31p-125,
      0x1.619590ed724dap+183, -0x1.da1583788940dp-82, 0x1.bdbf201c4fe33p-136,
      0x1.7e51f73afd2a4p+77, -0x1.1478fcae35431p-122, -0x1.078b716121f33p-125,
      0x1.f250080cb1ae9p+71, 0x1.d70e06a3957a8p-123, 0x1.f0e91d3dbc1ap-126}},
    // The case of the quick corpus that needs the most of this bound in the
    // shipped flow (library.filter_soundness prints it): where the search of
    // the next row starts.
    {ORIENT3D, STAGE_C, EXTREME_NEEDS, 0.2029474,
     {-0x1.24a64a03a9e16p+150, 0x1.700ab916bbf36p-122, 0x1.5740aabb3f7c5p+155,
      0x1.24a64a03a9e17p+150, -0x1.700ab916bbf33p-122, -0x1.5740aabb3f7c8p+155,
      0x1.24a64a03a9e17p+150, 0x1.700ab916bbf33p-122, 0x1.5740aabb3f7c8p+155,
      -0x1.24a64a03a9e14p+150, -0x1.700ab916bbf34p-122, -0x1.5740aabb3f7c6p+155}},
    // search_filter_extremes --refine --filter orient3d.C --objective needs
    // --evaluations 24000000 --restarts 1
    {ORIENT3D, STAGE_C, EXTREME_NEEDS, 0.1963465,
     {-0x1.22d2142d9f079p+150, 0x1.700ab916bbeccp-122, 0x1.5740aabb40683p+155,
      0x1.24a29c29af8c1p+150, -0x1.700ab0d65becbp-122, -0x1.5740aabb40de4p+155,
      0x1.24b2626fdd85cp+150, 0x1.700ab916bbecdp-122, 0x1.5740aabb3e759p+155,
      -0x1.22e3f4dd578ccp+150, -0x1.700ab0d65bf34p-122, -0x1.5740aabb3ef1ep+155}},
    // The case of the quick corpus that needs the most of this bound in the
    // shipped flow (library.filter_soundness prints it): where the search of
    // the next row starts.
    {INCIRCLE, STAGE_B, EXTREME_NEEDS, 0.4667941,
     {0x1.24d61e0395898p+159, -0x1.05a7bac6397d5p-123, -0x1.24d61e0395898p+159,
      0x1.05a7bac6397d5p-123, -0x1.24d61e0395896p+159, 0x1.05a7bac6397d6p-123,
      0x1.24d61e0395895p+159, -0x1.05a7bac6397d6p-123}},
    // search_filter_extremes --refine --filter incircle.B --objective needs
    // --evaluations 24000000 --restarts 1
    {INCIRCLE, STAGE_B, EXTREME_NEEDS, 0.7499998,
     {0x1.b6178c521f8d4p+158, -0x1.ffc2bfd70eccep-124, -0x1.24f439d6f039ap+159,
      0x1.001ea0147899cp-123, -0x1.24f439d6f039cp+159, 0x1.001ea0147899ep-123,
      0x1.b6178c521f8cep+158, -0x1.ffc2bfd70eccep-124}},
    // The case of the quick corpus that needs the most of this bound in the
    // shipped flow (library.filter_soundness prints it): where the search of
    // the next row starts.
    {INCIRCLE, STAGE_C, EXTREME_NEEDS, 0.1186743,
     {0x1.15dc445c4312ap+147, 0x1.7a8adee806ac8p-125, -0x1.15dc445c4312ep+147,
      0x1.7a8adee806ac9p-125, 0x1.15dc445c4312ep+147, -0x1.7a8adee806ac8p-125,
      -0x1.15dc445c4312dp+147, -0x1.7a8adee806ac9p-125}},
    // search_filter_extremes --refine --filter incircle.C --objective needs
    // --evaluations 24000000 --restarts 1
    {INCIRCLE, STAGE_C, EXTREME_NEEDS, 0.1476526,
     {0x1.15dc445c4312ep+147, 0x1.de95ba789ff07p-125, -0x1.15dc445c5212bp+147,
      0x1.15c39a6c0c41cp-137, 0x1.15dc445c4312ep+147, -0x1.279c90b33456cp-133,
      -0x1.15dc445c1172dp+147, -0x1.7a8b9ee806ba1p-101}},
    // The case of the quick corpus that needs the most of this bound in the
    // shipped flow (library.filter_soundness prints it): where the search of
    // the next row starts.
    {INSPHERE, STAGE_B, EXTREME_NEEDS, 0.1995997,
     {0x1.008369f3fcdc8p+159, 0x1.74af6bc2630bp-126, 0x1.60b9676cdc298p-123,
      -0x1.008369f3fcdc8p+159, 0x1.74af6bc2630aep-126, 0x1.60b9676cdc298p-123,
      -0x1.008369f3fcdc6p+159, -0x1.74af6bc2630afp-126, 0x1.60b9676cdc296p-123,
      0x1.008369f3fcdc6p+159, -0x1.74af6bc2630acp-126, -0x1.60b9676cdc294p-123,
      -0x1.008369f3fcdc5p+159, -0x1.74af6bc2630bp-126, -0x1.60b9676cdc295p-123}},
    // search_filter_extremes --refine --filter insphere.B --objective needs
    // --evaluations 6000000 --restarts 1
    {INSPHERE, STAGE_B, EXTREME_NEEDS, 0.5686033,
     {0x1.002ff137b22f5p+159, 0x1.d601585449554p-50, 0x1.6p-107, -0x1.ffa01d909ba19p+158,
      0x1.b02c541be00f3p-100, 0x1.2fabce1e051f3p-57, 0x1.644c8f497155bp+161,
      0x1.8e5d7b2a98ec8p+166, 0x1.0430b0ac15b3cp-57, 0x1.002ff137b22fbp+159,
      -0x1.2a37c947e8092p-13, -0x1.ep-107, -0x1.ffa01d909ba18p+158, -0x1.68dd8c694f97dp-15,
      0x1.2fabce1e051f3p-57}},
    // The case of the quick corpus that needs the most of this bound in the
    // shipped flow (library.filter_soundness prints it): where the search of
    // the next row starts.
    {INSPHERE, STAGE_C, EXTREME_NEEDS, 0.0908226,
     {0x1.0cf0fe2312472p+148, 0x1.d3b7187eb075cp-122, -0x1.5d1677fa4ea34p-124,
      -0x1.0cf0fe231246fp+148, -0x1.d3b7187eb075bp-122, -0x1.5d1677fa4ea36p-124,
      -0x1.0cf0fe2312471p+148, 0x1.d3b7187eb075dp-122, -0x1.5d1677fa4ea35p-124,
      0x1.0cf0fe2312473p+148, -0x1.d3b7187eb075dp-122, -0x1.5d1677fa4ea34p-124,
      0x1.0cf0fe231247p+148, 0x1.d3b7187eb0759p-122, 0x1.5d1677fa4ea35p-124}},
    // search_filter_extremes --refine --filter insphere.C --objective needs
    // --evaluations 6000000 --restarts 1
    {INSPHERE, STAGE_C, EXTREME_NEEDS, 0.1560129,
     {0x1.0cf0fe2332072p+148, 0x1.d3b70070971c7p-123, -0x1.5d1077fa84e16p-124,
      -0x1.0cf0fe233246bp+148, 0x1.d3b6c83be9bffp-122, -0x1.5d167802f02a6p-124,
      -0x1.0cf0fe233246dp+148, 0x1.81f86b346a36ep-122, -0x1.5d16780668ecap-124,
      0x1.0cf0fe2b50769p+148, -0x1.d3b73884d6759p-97, -0x1.5d1473e4199c5p-124,
      0x1.0cf102232247p+148, 0x1.d3b6c839700b3p-122, 0x1.5d1677f8b824dp-124}},
    // --- (end of the rows of those six filters)
};

// Inputs on which the estimate of a filter EQUALS its error bound, bit for
// bit: the filters of orient2d and stages B and C of the other three
// predicates compare with >= and decide such a call, the first filters of
// orient3d, incircle and insphere compare with > and do not. Nothing else
// in the suite is such a tie, so nothing else can tell >= from >. One tie
// for every comparison that has a record (the test requires that): the
// three predicates behind orient2d call the same function,
// guard::filter_certifies, but each from its own line, and a tie for one
// of them says nothing about a `>=` written at another. Made by hand:
//   orient2d A   b - c = (1, 1) and c = 0, so that the two products are ax
//                and ay, 4 units in the last place apart, with a sum S for
//                which ccwerrboundA * S rounds to 2^-51
//   orient2d B   the same with the products 1 - 2^-51 and 1 - 2^-50, whose
//                sum S has ccwerrboundB * S = 2^-51 (rounded); the first
//                test does not certify
//   orient2d C   the rounded differences are +-1, the two products are
//                equal, and the tails t = 2^-103 and s (c = (-t, -s)) add
//                up to 2 (s + t) = ccwerrboundC * 2 exactly
//   orient3d A   one term, adz (bdx cdy - cdx bdy) with adz = cdy = bdy = 1,
//                products 8 units in the last place apart whose sum P has
//                o3derrboundA * P = 2^-50 (rounded)
//   incircle A   a = (1, 0), b = (0, y), c = (x, 0), d = 0, with x = 1 + 10
//                units in the last place. The lift of a is 1 and that of c
//                is x^2, so the estimate is fl(x^2 y) - fl(x y) and the
//                permanent is the sum of the two; y is chosen so that
//                iccerrboundA * permanent rounds to that difference, 2^-48
//   insphere A   the same in three dimensions: a = (1, 0, 0), b = (0, y, 0),
//                c = (0, 0, 1), d = (x, 0, 0), e = 0, with x = 1 + 16 units
//                in the last place; estimate and bound are 1.25 * 2^-48
// (The two last were constructed by the review of the pull request that
// added the ties, which found that the test passed with a `>=` in incircle
// or in insphere.)
//
// Stages B and C of orient3d, incircle and insphere run only on a call that
// is more than 317 bits wide and that the first filter leaves open. Each of
// their six ties is a small configuration scaled by 2^190, with one
// coordinate at 2^-140 that makes the case 331 or 333 bits wide and changes
// neither the estimate nor the bound (written w below; before the scaling
// it is 2^-330). Where a value had to be found, the few hundred doubles next
// to the one that the first-order equation gives were tried. They are also
// the only decisions of stage B in the suite that the derivation of
// docs/proofs/stage-b-expansions.md does not cover.
//   orient3d B   the tie of orient3d A with products 4 units in the last
//                place apart, whose sum P has o3derrboundB * P = 2^-51
//                (rounded); the first filter does not certify. The z
//                coordinates of b, c and d are -w: two z differences are
//                zero and the third is 1 + w, rounded to 1
//   orient3d C   the tie of orient2d C in the plane z = -w, with a above d:
//                b - d and c - d are (1, -1) and (-1, 1) with the tails
//                t = 13 * 2^-105 and s = 9 * 2^-154, and 2 (s + t) =
//                o3derrboundC * 2 exactly
//   incircle B   a = (p, w), b = (0, y), c = (x, 0), d = 0 with p = 1 - 15
//                units in the last place and x = p + 8: the determinant is
//                p x y (x - p) and the permanent p x y (x + p), and y is
//                chosen so that iccerrboundB * permanent rounds to the
//                estimate
//   incircle C   the rounded differences are (3, 1), (2, 4) and (-1, 3),
//                three points on a circle through the origin, so that
//                stage B's expansion is zero; d = (-t, -w), and the
//                correction of stage C, 20 t, is iccerrboundC * 440
//                (rounded)
//   insphere B   the same as incircle B in three dimensions: a = (p, w, 0),
//                b = (0, y, 0), c = (0, 0, 1), d = (x, 0, 0), e = 0, with
//                p = 1 - 17 units and x = p + 10
//   insphere C   the rounded differences are (4, 3, 1), (3, 5, 4),
//                (-2, 1, 1) and (2, -1, 1), four points on a sphere through
//                the origin; e = (-t, -w, 0), and the correction of stage
//                C, 120 t, is isperrboundC times the permanent (rounded)
struct FilterTie {
  Pred pred;
  int stage;
  double coords[MAX_COORDS];
};

inline constexpr FilterTie FILTER_TIES[] = {
    {ORIENT2D, STAGE_A, {0x1.5555555555554p-1, 0x1.555555555555p-1, 1.0, 1.0, 0.0, 0.0}},
    {ORIENT2D, STAGE_B, {0x1.ffffffffffffcp-1, 0x1.ffffffffffff8p-1, 1.0, 1.0, 0.0, 0.0}},
    {ORIENT2D, STAGE_C, {1.0, -1.0, -1.0, 1.0, -0x1p-103, -0x1.000000000002p-106}},
    {ORIENT3D, STAGE_A,
     {0.0, 0.0, 1.0, 0x1.2492492492492p-1, 1.0, 0.0, 0x1.249249249248ap-1, 1.0, 0.0, 0.0, 0.0,
      0.0}},
    {INCIRCLE, STAGE_A, {1.0, 0.0, 0.0, 0x1.999999999997ap+0, 0x1.000000000000ap+0, 0.0, 0.0, 0.0}},
    {INSPHERE, STAGE_A,
     {1.0, 0.0, 0.0, 0.0, 0x1.3ffffffffffd9p+0, 0.0, 0.0, 0.0, 1.0, 0x1.000000000001p+0, 0.0, 0.0,
      0.0, 0.0, 0.0}},
    {ORIENT3D, STAGE_B,
     {0.0, 0.0, 0x1p+190, 0x1.5555555555551p+189, 0x1p+190, -0x1p-140, 0x1.555555555554dp+189,
      0x1p+190, -0x1p-140, 0.0, 0.0, -0x1p-140}},
    {ORIENT3D, STAGE_C,
     {-0x1.ap+88, -0x1.2p+39, 0x1p+190, 0x1p+190, -0x1p+190, -0x1p-140, -0x1p+190, 0x1p+190,
      -0x1p-140, -0x1.ap+88, -0x1.2p+39, -0x1p-140}},
    {INCIRCLE, STAGE_B,
     {0x1.ffffffffffff1p+189, 0x1p-140, 0.0, 0x1.00000004p+190, 0x1.ffffffffffff9p+189, 0.0, 0.0,
      0.0}},
    {INCIRCLE, STAGE_C,
     {0x1.8p+191, 0x1p+190, 0x1p+191, 0x1p+192, -0x1p+190, 0x1.8p+191, -0x1.e40000000000dp+93,
      -0x1p-140}},
    {INSPHERE, STAGE_B,
     {0x1.fffffffffffefp+189, 0x1p-140, 0.0, 0.0, 0x1.0000028400003p+190, 0.0, 0.0, 0.0, 0x1p+190,
      0x1.ffffffffffff9p+189, 0.0, 0.0, 0.0, 0.0, 0.0}},
    {INSPHERE, STAGE_C,
     {0x1p+192, 0x1.8p+191, 0x1p+190, 0x1.8p+191, 0x1.4p+192, 0x1p+192, -0x1p+191, 0x1p+190,
      0x1p+190, 0x1p+191, -0x1p+190, 0x1p+190, -0x1.e493333333346p+94, -0x1p-140, 0.0}},
};

}  // namespace shewchuk_test
