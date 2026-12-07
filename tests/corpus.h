// Corpus tiers and the recorded hashes of the reference on each tier.
#pragma once

#include <cstdint>
#include <cstring>

namespace shewchuk_test {

struct Tier {
  const char* name;
  // Cases drawn from each generator (expensive generators draw fewer, see
  // Generator::cost).
  long cases_per_generator;
  // Hash of every generated coordinate. It depends only on the generators
  // (and, for the threshold generators, on the reference), so a mismatch means
  // the corpus itself differs on this platform.
  std::uint64_t corpus_hash;
  // Hash of every value the pristine reference returns on the corpus when
  // built without contraction. Identical for every compiler, optimization
  // level and architecture tested so far; the control for refactor-only
  // changes, which must reproduce it bit for bit.
  std::uint64_t reference_value_hash;
  // Hash of every value the library returns. It differs from the reference's
  // only through the exact integer stage, whose effect on the values is fixed
  // (differential.cpp, integer_stage_value()), so it is as portable as the
  // reference's hash. It changed once since it was first recorded, on
  // purpose: when the wide tier of the integer stage took the place of stage
  // D of orient3d, incircle and insphere (issue #81), a call that the 1996
  // code decides in that stage began to return the sign, as every other
  // call the integer stage decides, and no other value changed.
  std::uint64_t library_value_hash;
};

// Update only on purpose (a generator was added or changed, or the library is
// meant to return other values), with the values
// printed by `differential --impl reference --tier <name>` and
// `differential --impl library --integer-stage --tier <name>`.
inline constexpr Tier TIERS[] = {
    {"quick", 10000, 0x72db943ef4f693b1, 0x3469fcc079369794, 0xfb19d9d3964a29bd},
    {"deep", 200000, 0x4d074c83b330aa60, 0x74d6e8c9edb26b2b, 0x6aeb6a095f087e36},
};

inline const Tier* find_tier(const char* name) {
  for (const Tier& tier : TIERS) {
    if (std::strcmp(tier.name, name) == 0) return &tier;
  }
  return nullptr;
}

}  // namespace shewchuk_test
