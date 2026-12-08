// Runs fuzz inputs through the property of the fuzz target without a fuzzing
// engine: a plain program, built by every compiler of the project.
//
//   fuzz_replay PATH...                 every file (of every directory) through
//                                       the property; prints the route table
//   fuzz_replay --seeds DIRECTORY       the same for the checked-in seed corpus
//                                       (tests/fuzz/corpus), with what is
//                                       required of it, below: the test
//                                       fuzz.seed_corpus
//   fuzz_replay --subject NAME --expect-violations PATH...
//                                       NEGATIVE CONTROL: the value half of
//                                       the property for another
//                                       implementation of the table
//                                       (implementations.h), which must be
//                                       caught: negative_control.fuzz_property
//                                       gives it the 1996 code
//   fuzz_replay --select DIRECTORY PATH...
//                                       not a test: writes a seed corpus to
//                                       DIRECTORY, chosen from the files (the
//                                       corpus of a fuzzing run after the
//                                       engine has minimized it), in normal
//                                       form; see Selection below
//
// The files are inputs of the fuzz target (fuzz_case.h): seeds, the corpus
// of a run, or the crash-<hash> file of a finding, which this program runs
// again with any compiler.
//
// What --seeds requires:
//   * no file violates the property (fuzz_property.h);
//   * every file is in normal form, that is, bit patterns and nothing that
//     depends on the generators or on the C library, and no two files are
//     the same call;
//   * every route the library has is taken by at least one seed, for every
//     predicate (the routes of fuzz_property.h: the first test, the recheck,
//     each stage of 1996 that the library has, each fast integer tier inside
//     and outside the floating-point domain, the wide tier behind stage C
//     inside the domain with each number of limbs the domain of the
//     predicate admits, a coordinate that is not finite). Of the wide tier
//     outside the domain: every predicate with the smallest and with the
//     largest number of limbs, 6 and 33, and every second number between
//     them (7, 9, ..., 31) for some predicate;
//   * the guard at work, for every predicate: a seed on which the guard of
//     the first test (orient2d: its window) stops a test that had passed a
//     WRONG sign through its comparison; and a seed that the guard stopped
//     in each group of routes where that can happen (a fast tier outside
//     the domain, the wide tier; for orient2d also a fast tier inside the
//     domain and the stages of 1996);
//   * the seeds come close to the error bounds: for each recorded filter a
//     seed needs at least the share of REQUIRED_SHARE of the filter's bound;
//   * the corpus stays small: at most MAX_SEEDS files and MAX_SEED_BYTES
//     bytes. The run prints how much of both is used.
//
// Exit status: 0 passed, 1 failed, 2 usage.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "fuzz_case.h"
#include "fuzz_property.h"
#include "generators.h"
#include "implementations.h"
#include "predicate_ids.h"

using namespace shewchuk_fuzz;
using namespace shewchuk_test;

namespace {

// How large the seed corpus may get before someone has to decide that it
// may: a limit, not a target. The corpus is meant to stay at about 200 files
// (one or two calls per route, and the findings); the limit leaves room for
// findings, so that a call on which the fuzzer stopped can become a seed
// without a change of this file.
const std::size_t MAX_SEEDS = 256, MAX_SEED_BYTES = 100 * 1024;

using Bytes = std::vector<std::uint8_t>;

bool read_file(const std::filesystem::path& path, Bytes* bytes) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  bytes->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  return true;
}

// The files named, and the regular files of the directories named, each
// directory in the order of its file names.
bool collect(const std::vector<std::string>& paths, std::vector<std::filesystem::path>* files) {
  for (const std::string& name : paths) {
    const std::filesystem::path path(name);
    std::error_code error;
    if (std::filesystem::is_directory(path, error)) {
      std::vector<std::filesystem::path> found;
      for (const auto& entry : std::filesystem::directory_iterator(path, error)) {
        if (entry.is_regular_file()) found.push_back(entry.path());
      }
      std::sort(found.begin(), found.end());
      files->insert(files->end(), found.begin(), found.end());
    } else if (std::filesystem::is_regular_file(path, error)) {
      files->push_back(path);
    } else {
      std::printf("not a file or a directory: %s\n", name.c_str());
      return false;
    }
  }
  return true;
}

Bytes normal_form(const Case& one) {
  Bytes bytes(normal_form_size(one.pred));
  encode(one, bytes.data());
  return bytes;
}

std::uint64_t hash_of(const Bytes& bytes) {
  Hash64 hash;
  for (const std::uint8_t byte : bytes) hash.add(byte);
  return hash.value();
}

// "tier 1, in domain" -> "tier-1-in-domain"
std::string slug(const char* text) {
  std::string out;
  for (const char* p = text; *p != '\0'; p++) {
    const char ch = *p;
    if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
      out += ch;
    } else if (ch >= 'A' && ch <= 'Z') {
      out += static_cast<char>(ch - 'A' + 'a');
    } else if (!out.empty() && out.back() != '-') {
      out += '-';
    }
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out;
}

int group_of(int route) {
  for (int group = 0; group < NUM_ROUTE_GROUPS; group++) {
    if (route >= ROUTE_GROUPS[group].first && route <= ROUTE_GROUPS[group].last) return group;
  }
  return -1;
}

// Which numbers of limbs of the wide tier have a seed. Every predicate has
// the smallest and the largest, 6 and 33. Of the numbers between them every
// second one (7, 9, ..., 31) has a seed of one predicate, the predicates
// taking turns. (The wide tier is one piece of code for every number of
// limbs, which integer_stage.unit runs with each of them.)
bool wide_route_between_has_seed(int route) {
  return route > ROUTE_WIDE_6 && route < ROUTE_WIDE_33 && (route - ROUTE_WIDE_6) % 2 == 1;
}
bool wide_route_has_seed(int pred, int route) {
  return route == ROUTE_WIDE_6 || route == ROUTE_WIDE_33 ||
         (wide_route_between_has_seed(route) && ((route - ROUTE_WIDE_6 - 1) / 2) % 4 == pred);
}

// The routes with two seeds, of different exact signs where the files have
// them: the stages of 1996, the exact route of orient2d behind an overflowed
// stage B, the fast integer tiers, and the wide tier behind stage C inside
// the floating-point domain.
bool route_has_second_seed(int route) {
  return (route >= ROUTE_B && route <= ROUTE_EXACT_AFTER_B) ||
         (route >= ROUTE_TIER_1_IN && route <= ROUTE_TIER_5_OUT) ||
         (route >= ROUTE_WIDE_IN_6 && route <= ROUTE_WIDE_IN_8);
}

// --select: what a seed corpus is made of. Where several files qualify, the
// one whose normal form has the smallest hash is taken, so that the choice
// does not depend on the order of the files.
//   * per predicate and route, one call (of the wide tier: see
//     wide_route_has_seed()). Which exact sign it has, where there is a
//     choice, rotates over the routes, so that the three signs are spread
//     over the tiers and the limb counts;
//   * for the routes of route_has_second_seed(), a second call with another
//     sign;
//   * per predicate, two calls on which the guard stopped a first test that
//     had passed a wrong sign through its comparison;
//   * per predicate and group of routes, a call that the guard stopped;
//   * per recorded filter, the call that needs the largest share of the
//     filter's error bound: how close the corpus comes to each bound.
// (A checked-in corpus may hold more than this selection: findings, that is,
// calls on which the fuzzer stopped. The message of a violated property
// prints the call as the bytes of its normal form, in hexadecimal: those
// bytes are the seed. docs/testing.md says which findings the corpus of the
// project holds.)
struct Selection {
  struct Candidate {
    bool present = false;
    std::uint64_t hash = 0;
    Bytes bytes;

    void offer(std::uint64_t other_hash, const Bytes& other) {
      if (!present || other_hash < hash) *this = {true, other_hash, other};
    }
  };
  Candidate best[NUM_PREDS][NUM_ROUTES][3];
  static constexpr std::size_t SAVED_PER_PREDICATE = 2;
  std::map<std::uint64_t, Bytes> saved[NUM_PREDS];
  Candidate stopped[NUM_PREDS][NUM_ROUTE_GROUPS];
  struct Record {
    bool present = false;
    double needs = 0.0;
    std::uint64_t hash = 0;
    Bytes bytes;
  };
  Record closest[NUM_PREDS][NUM_RECORDED_FILTERS];

  void offer(const Case& one, const Outcome& outcome) {
    if (outcome.route < 0) return;
    const Bytes bytes = normal_form(one);
    const std::uint64_t hash = hash_of(bytes);
    if (outcome.guard_saved) {
      saved[one.pred][hash] = bytes;
      if (saved[one.pred].size() > SAVED_PER_PREDICATE) {
        saved[one.pred].erase(std::prev(saved[one.pred].end()));
      }
    }
    const int group = group_of(outcome.route);
    if (outcome.guard_stopped && group >= 0) stopped[one.pred][group].offer(hash, bytes);
    for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
      if (!outcome.filter_checked[index]) continue;
      Record& record = closest[one.pred][index];
      const double needs = outcome.filter_needs[index];
      if (!record.present || needs > record.needs ||
          (needs == record.needs && hash < record.hash)) {
        record = {true, needs, hash, bytes};
      }
    }
    best[one.pred][outcome.route][outcome.finite ? outcome.exact + 1 : 1].offer(hash, bytes);
  }

  int write(const std::filesystem::path& directory) const {
    std::filesystem::create_directories(directory);
    int written = 0;
    std::set<Bytes> seen;
    auto put = [&](const std::string& stem, std::uint64_t hash, const Bytes& bytes) {
      if (!seen.insert(bytes).second) return;
      char suffix[20];
      std::snprintf(suffix, sizeof suffix, "-%08x", static_cast<unsigned>(hash & 0xffffffffu));
      std::ofstream file(directory / (stem + suffix), std::ios::binary);
      file.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
      written++;
    };
    for (int p = 0; p < NUM_PREDS; p++) {
      const std::string predicate = PRED_NAME[p];
      for (int route = 0; route < NUM_ROUTES; route++) {
        if (route >= ROUTE_WIDE_6 && route <= ROUTE_WIDE_33 && !wide_route_has_seed(p, route)) {
          continue;
        }
        // The exact signs as indices: 0, 1, 2 for -1, 0, +1.
        static const int ORDER[3][3] = {{2, 0, 1}, {0, 2, 1}, {1, 2, 0}};
        int seeds = 0;
        for (const int sign : ORDER[(route + p) % 3]) {
          const Candidate& candidate = best[p][route][sign];
          if (!candidate.present) continue;
          put(predicate + "-" + slug(route_name(route)), candidate.hash, candidate.bytes);
          if (++seeds == (route_has_second_seed(route) ? 2 : 1)) break;
        }
      }
      for (const auto& [hash, bytes] : saved[p]) {
        put(predicate + "-guard-stops-a-wrong-sign", hash, bytes);
      }
      for (int group = 0; group < NUM_ROUTE_GROUPS; group++) {
        const Candidate& candidate = stopped[p][group];
        if (!candidate.present) continue;
        put(predicate + "-guard-stops-" + slug(ROUTE_GROUPS[group].name), candidate.hash,
            candidate.bytes);
      }
      static const char* const FILTER[NUM_RECORDED_FILTERS] = {"a", "b", "c"};
      for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
        const Record& record = closest[p][index];
        if (!record.present) continue;
        put(predicate + "-closest-to-the-bound-of-" + FILTER[index], record.hash, record.bytes);
      }
    }
    return written;
  }
};

// How close the seeds must come to each error bound: the smallest share of
// its bound that the seed closest to it may need. Stage A of the four
// predicates, stages B and C of orient2d. A wrong version of a filter whose
// bound is smaller than this share of the true one fails the replay of the
// seeds (docs/testing.md has what the seeds reach). Stages B and C of
// orient3d, incircle and insphere have a record too, and the property is
// checked on every seed that reaches them, but no seed was searched for
// them and nothing is required of how close the seeds come (0).
const double REQUIRED_SHARE[NUM_PREDS][NUM_RECORDED_FILTERS] = {
    {0.99, 0.999, 0.54}, {0.84, 0.0, 0.0}, {0.75, 0.0, 0.0}, {0.56, 0.0, 0.0}};

// What --seeds requires of the routes (see the top); counts what is missing.
long missing_routes(const Tally& tally) {
  long missing = 0;
  for (int p = 0; p < NUM_PREDS; p++) {
    const Pred pred = static_cast<Pred>(p);
    for (int route = 0; route < NUM_ROUTES; route++) {
      const bool wide = route >= ROUTE_WIDE_6 && route <= ROUTE_WIDE_33;
      if (!route_exists(pred, route) || tally.count[p][route] > 0) continue;
      if (wide && route != ROUTE_WIDE_6 && route != ROUTE_WIDE_33) continue;
      std::printf("NO SEED TAKES THE ROUTE: %s, %s\n", PRED_NAME[p], route_name(route));
      missing++;
    }
    if (tally.guard_saved[p] == 0) {
      std::printf("NO SEED on which the guard stops a first test that passed a wrong sign: %s\n",
                  PRED_NAME[p]);
      missing++;
    }
    for (int group = 0; group < NUM_ROUTE_GROUPS; group++) {
      if (!guard_can_stop(pred, group)) continue;
      long stopped = 0;
      for (int route = ROUTE_GROUPS[group].first; route <= ROUTE_GROUPS[group].last; route++) {
        stopped += tally.guard_stopped[p][route];
      }
      if (stopped == 0) {
        std::printf("NO SEED that the guard stopped ends in: %s, %s\n", PRED_NAME[p],
                    ROUTE_GROUPS[group].name);
        missing++;
      }
    }
  }
  for (int route = ROUTE_WIDE_6; route <= ROUTE_WIDE_33; route++) {
    if (!wide_route_between_has_seed(route)) continue;
    long taken = 0;
    for (int p = 0; p < NUM_PREDS; p++) taken += tally.count[p][route];
    if (taken == 0) {
      std::printf("NO SEED of any predicate TAKES THE ROUTE: %s\n", route_name(route));
      missing++;
    }
  }
  return missing;
}

int usage() {
  std::printf("usage: fuzz_replay [--seeds] [--subject NAME --expect-violations] "
              "[--select DIRECTORY] PATH...\n");
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  bool seeds = false, expect_violations = false;
  const char* subject_name = nullptr;
  const char* select_directory = nullptr;
  std::vector<std::string> paths;
  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--seeds") == 0) {
      seeds = true;
    } else if (std::strcmp(argv[i], "--expect-violations") == 0) {
      expect_violations = true;
    } else if (std::strcmp(argv[i], "--subject") == 0 && i + 1 < argc) {
      subject_name = argv[++i];
    } else if (std::strcmp(argv[i], "--select") == 0 && i + 1 < argc) {
      select_directory = argv[++i];
    } else if (argv[i][0] == '-' && argv[i][1] == '-') {
      return usage();
    } else {
      paths.push_back(argv[i]);
    }
  }
  if (paths.empty() || (expect_violations && subject_name == nullptr)) return usage();
  const Implementation* subject = nullptr;
  if (subject_name != nullptr) {
    initialize_implementations();
    subject = find_implementation(subject_name);
    if (subject == nullptr) {
      std::printf("unknown implementation '%s'\n", subject_name);
      return 2;
    }
    if (const char* reason = subject->unavailable_reason()) {
      std::printf("SKIPPED: %s: %s\n", subject_name, reason);
      return 77;
    }
  }
  std::vector<std::filesystem::path> files;
  if (!collect(paths, &files)) return 2;

  Tally tally;
  Selection selection;
  std::set<Bytes> calls;
  std::map<std::string, long> violations;  // by the property that was violated
  std::size_t total_bytes = 0;
  long not_normal = 0, duplicates = 0, unreadable = 0, shown = 0;
  long wrong_sign = 0, not_finite_value = 0;
  for (const std::filesystem::path& path : files) {
    Bytes bytes;
    if (!read_file(path, &bytes)) {
      std::printf("cannot read %s\n", path.string().c_str());
      unreadable++;
      continue;
    }
    total_bytes += bytes.size();
    const Case one = decode(bytes.data(), bytes.size());
    if (seeds) {
      if (!is_normal_form(bytes.data(), bytes.size())) {
        std::printf("NOT IN NORMAL FORM: %s\n", path.filename().string().c_str());
        not_normal++;
      }
      if (!calls.insert(normal_form(one)).second) {
        std::printf("THE SAME CALL AS ANOTHER SEED: %s\n", path.filename().string().c_str());
        duplicates++;
      }
    }
    const Outcome outcome = subject ? check_value_only(one, *subject) : check(one);
    tally.add(one, outcome, 0.0);
    if (outcome.violated != nullptr) {
      violations[outcome.violated]++;
      if (std::strstr(outcome.violated, "WRONG SIGN") != nullptr) wrong_sign++;
      if (std::strstr(outcome.violated, "finite and the value is not") != nullptr ||
          std::strstr(outcome.violated, "finite and the library returns a value that is not") !=
              nullptr) {
        not_finite_value++;
      }
      if (!expect_violations || shown < 3) {
        std::printf("%s: ", path.filename().string().c_str());
        print_violation(one, outcome, stdout);
        shown++;
      }
    } else if (select_directory != nullptr) {
      selection.offer(one, outcome);
    }
  }

  std::printf("%zu files, %zu bytes\n", files.size(), total_bytes);
  if (subject == nullptr) {
    print_routes(tally, stdout, false);
  } else {
    std::printf("the value half of the property for '%s'\n", subject->name);
  }
  long violated = 0;
  for (const auto& [what, count] : violations) {
    std::printf("%ld files violate: %s\n", count, what.c_str());
    violated += count;
  }
  CHECK(unreadable == 0);

  if (select_directory != nullptr) {
    const int written = selection.write(select_directory);
    std::printf("%d seeds written to %s\n", written, select_directory);
  }

  if (expect_violations) {
    // The control: the property must fail, with wrong signs and with values
    // that are not finite, on finite coordinates.
    std::printf("NEGATIVE CONTROL: %ld of %zu files violate the property (%ld with a wrong "
                "sign, %ld with a value that is not finite for finite coordinates)\n",
                violated, files.size(), wrong_sign, not_finite_value);
    CHECK(wrong_sign >= 5);
    CHECK(not_finite_value >= 5);
    return finish("the property is violated by the subject, as it must be");
  }

  CHECK(violated == 0);
  if (seeds) {
    CHECK(not_normal == 0);
    CHECK(duplicates == 0);
    std::printf("the seed corpus: %zu of at most %zu files, %zu of at most %zu bytes\n",
                files.size(), MAX_SEEDS, total_bytes, MAX_SEED_BYTES);
    if (files.size() > MAX_SEEDS || total_bytes > MAX_SEED_BYTES) {
      std::printf("THE SEED CORPUS IS TOO LARGE: at most %zu files and %zu bytes (MAX_SEEDS and "
                  "MAX_SEED_BYTES of tests/fuzz/fuzz_replay.cpp)\n",
                  MAX_SEEDS, MAX_SEED_BYTES);
    }
    CHECK(files.size() <= MAX_SEEDS);
    CHECK(total_bytes <= MAX_SEED_BYTES);
    CHECK(missing_routes(tally) == 0);
    bool too_far = false;
    for (int p = 0; p < NUM_PREDS; p++) {
      for (int index = 0; index < NUM_RECORDED_FILTERS; index++) {
        if (tally.largest_needs[p][index] < REQUIRED_SHARE[p][index]) {
          std::printf("NO SEED NEEDS %g of the error bound of %s, filter %c: the closest "
                      "needs %.6f\n",
                      REQUIRED_SHARE[p][index], PRED_NAME[p], "ABC"[index],
                      tally.largest_needs[p][index]);
          too_far = true;
        }
        CHECK(tally.largest_needs[p][index] >= REQUIRED_SHARE[p][index]);
      }
    }
    if (too_far) {
      // Each of these requirements rests on one seed, which was found for
      // the filter as it computes now.
      std::printf("(If no seed violates the property: either that filter's error bound has "
                  "grown, or the filter computes its estimate in another way than when the "
                  "seed `...-closest-to-the-bound-of-...` was found, and the seed no longer "
                  "comes as close. Then the seed is replaced: fuzz again, take the new "
                  "`closest-to-the-bound` file of `fuzz_replay --select`, and set "
                  "REQUIRED_SHARE to what it reaches. docs/testing.md, \"The seed corpus\".)\n");
    }
  }
  return finish(seeds ? "the seed corpus holds the property and takes the routes required of it"
                      : "every file holds the property");
}
