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
//                                       engine's -merge=1): one call per
//                                       predicate and route, in normal form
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
//     each stage of 1996, each fast integer tier inside and outside the
//     floating-point domain, the wide tier with each number of limbs, a
//     coordinate that is not finite);
//   * for every predicate, a seed on which the guard of the first test
//     (orient2d: its window) stops a test that had passed a wrong sign
//     through its comparison;
//   * the corpus stays small: at most 200 files and 100 KB.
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

const std::size_t MAX_SEEDS = 200, MAX_SEED_BYTES = 100 * 1024;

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

// --select: the calls kept so far, per predicate and route one for each
// exact sign (the one with the smallest hash, so that the choice does not
// depend on the order of the files).
struct Selection {
  struct Candidate {
    bool present = false;
    std::uint64_t hash = 0;
    Bytes bytes;
  };
  Candidate best[NUM_PREDS][NUM_ROUTES][3];
  // Per predicate, a few more: calls on which the guard stopped a first test
  // that had passed a wrong sign through its comparison (those with the
  // smallest hashes).
  static constexpr std::size_t SAVED_PER_PREDICATE = 3;
  std::map<std::uint64_t, Bytes> saved[NUM_PREDS];

  void offer(const Case& one, const Outcome& outcome) {
    if (outcome.route < 0) return;
    Bytes bytes = normal_form(one);
    const std::uint64_t hash = hash_of(bytes);
    if (outcome.guard_saved) {
      saved[one.pred][hash] = bytes;
      if (saved[one.pred].size() > SAVED_PER_PREDICATE) {
        saved[one.pred].erase(std::prev(saved[one.pred].end()));
      }
    }
    Candidate& slot = best[one.pred][outcome.route][outcome.finite ? outcome.exact + 1 : 1];
    if (!slot.present || hash < slot.hash) slot = {true, hash, std::move(bytes)};
  }

  // One call per predicate and route. Which sign, where there is a choice,
  // rotates over the routes, so that the three signs are spread over the
  // tiers and the limb counts.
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
      for (int route = 0; route < NUM_ROUTES; route++) {
        static const int ORDER[3][3] = {{2, 0, 1}, {0, 2, 1}, {1, 2, 0}};
        const Candidate* chosen = nullptr;
        for (const int sign : ORDER[(route + p) % 3]) {
          if (best[p][route][sign].present) {
            chosen = &best[p][route][sign];
            break;
          }
        }
        if (chosen == nullptr) continue;
        put(std::string(PRED_NAME[p]) + "-" + slug(route_name(route)), chosen->hash,
            chosen->bytes);
      }
      for (const auto& [hash, bytes] : saved[p]) {
        put(std::string(PRED_NAME[p]) + "-guard-stops-a-wrong-sign", hash, bytes);
      }
    }
    return written;
  }
};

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
    if (files.size() > MAX_SEEDS || total_bytes > MAX_SEED_BYTES) {
      std::printf("THE SEED CORPUS IS TOO LARGE: at most %zu files and %zu bytes\n", MAX_SEEDS,
                  MAX_SEED_BYTES);
    }
    CHECK(files.size() <= MAX_SEEDS);
    CHECK(total_bytes <= MAX_SEED_BYTES);
    long missing = 0;
    for (int p = 0; p < NUM_PREDS; p++) {
      for (int route = 0; route < NUM_ROUTES; route++) {
        if (route_exists(static_cast<Pred>(p), route) && tally.count[p][route] == 0) {
          std::printf("NO SEED TAKES THE ROUTE: %s, %s\n", PRED_NAME[p], route_name(route));
          missing++;
        }
      }
    }
    CHECK(missing == 0);
    // The calls the guard is there for.
    for (int p = 0; p < NUM_PREDS; p++) {
      if (tally.guard_saved[p] == 0) {
        std::printf("NO SEED on which the guard stops a first test that passed a wrong sign: "
                    "%s\n", PRED_NAME[p]);
      }
      CHECK(tally.guard_saved[p] > 0);
    }
  }
  return finish(seeds ? "the seed corpus holds the property and takes every route"
                      : "every file holds the property");
}
