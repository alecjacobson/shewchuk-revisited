// What macOS does with the pages of a new block of memory, and what the next
// access to such a page costs: the measurement behind PlacedBuffer
// (placement.h; docs/benchmarking.md, "The pages of the inputs"; issue 141).
// Not part of the harness: an experiment, for macOS only. It times nothing;
// it counts instructions and asks the system for the state of pages.
//
//   page_aging [--pages N] [--write-first] [--wire] [--work MS] [--wait MS]
//              [--passes N]
//
// The program takes a block of N pages (default 4096: the 64 MB of a batch of
// a Delaunay stream) as PlacedBuffer does. Then, for each pass: it writes
// every page, as the generator of a stream writes a batch (with MS
// milliseconds of other work spread over the pages, default 500); it waits
// (default 300 ms of computing); and it reads one double of every page, as
// the first call of a timed chunk that reaches the page does. Around the
// read of each page it reads the counter of retired instructions that the
// harness reads (proc_pid_rusage), and before the read it asks the system
// which pages are "referenced" (mach_vm_page_range_query).
//
//   --write-first   the block is written once, whole, when it is taken
//   --wire          the block is wired (mlock) when it is taken
//
// Printed per pass: how many pages had lost the "referenced" state when the
// read began, how many pages cost more than the others to read, and how many
// instructions more. The last line repeats the numbers for a script.
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace {

pid_t g_pid;

std::uint64_t instructions() {
  rusage_info_v6 info;
  std::memset(&info, 0, sizeof info);
  proc_pid_rusage(g_pid, RUSAGE_INFO_V6, reinterpret_cast<rusage_info_t*>(&info));
  return info.ri_instructions;
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

volatile double g_sink = 1.0;
void compute_for(double ms) {
  const double end = now_ms() + ms;
  while (now_ms() < end) {
    for (int i = 0; i < 2000; i++) g_sink = g_sink * 1.0000001 + 1e-9;
  }
}

// Which pages of the block the system calls referenced.
std::vector<bool> referenced_pages(const void* block, std::size_t pages, std::size_t page) {
  std::vector<int> disposition(pages, 0);
  mach_vm_size_t count = pages;
  std::vector<bool> referenced(pages, true);
  if (mach_vm_page_range_query(mach_task_self(), reinterpret_cast<mach_vm_offset_t>(block),
                               pages * page,
                               reinterpret_cast<mach_vm_address_t>(disposition.data()),
                               &count) != KERN_SUCCESS) {
    std::fprintf(stderr, "mach_vm_page_range_query failed\n");
    std::exit(1);
  }
  for (std::size_t i = 0; i < pages; i++) {
    referenced[i] = (disposition[i] & VM_PAGE_QUERY_PAGE_REF) != 0;
  }
  return referenced;
}

}  // namespace

int main(int argc, char** argv) {
  std::size_t pages = 4096;
  bool write_first = false, wire = false;
  double work_ms = 500, wait_ms = 300;
  int passes = 2;
  for (int i = 1; i < argc; i++) {
    const std::string arg = argv[i];
    const bool has_value = i + 1 < argc;
    if (arg == "--pages" && has_value) {
      pages = std::strtoull(argv[++i], nullptr, 10);
    } else if (arg == "--write-first") {
      write_first = true;
    } else if (arg == "--wire") {
      wire = true;
    } else if (arg == "--work" && has_value) {
      work_ms = std::atof(argv[++i]);
    } else if (arg == "--wait" && has_value) {
      wait_ms = std::atof(argv[++i]);
    } else if (arg == "--passes" && has_value) {
      passes = std::atoi(argv[++i]);
    } else {
      std::fprintf(stderr, "usage: page_aging [--pages N] [--write-first] [--wire] [--work MS] "
                           "[--wait MS] [--passes N]\n");
      return 2;
    }
  }
  if (pages < 8 || passes < 1) {
    std::fprintf(stderr, "at least 8 pages and one pass\n");
    return 2;
  }
  g_pid = getpid();
  const std::size_t page = static_cast<std::size_t>(getpagesize());
  const std::size_t doubles_per_page = page / sizeof(double);
  rusage before_all;
  getrusage(RUSAGE_SELF, &before_all);

  void* const block = ::operator new(pages * page, std::align_val_t{page});
  double* const data = static_cast<double*>(block);
  bool wired = false;
  if (wire) wired = mlock(block, pages * page) == 0;
  if (write_first) std::memset(block, 0xA5, pages * page);
  std::printf("%zu pages of %zu bytes; the block was %s%s when it was taken\n", pages, page,
              wire ? (wired ? "wired" : "NOT WIRED (the system refused)") : "not wired",
              write_first ? " and written" : " and not written");

  std::string summary;
  std::vector<std::uint64_t> cost(pages);
  for (int pass = 1; pass <= passes; pass++) {
    // The generator: every double of every page, with other work in between.
    for (std::size_t p = 0; p < pages; p++) {
      double* const first = data + p * doubles_per_page;
      for (std::size_t i = 0; i < doubles_per_page; i++) first[i] = static_cast<double>(i + p);
      if (work_ms > 0 && p % 64 == 63) compute_for(work_ms * 64 / static_cast<double>(pages));
    }
    compute_for(wait_ms);
    const std::vector<bool> referenced = referenced_pages(block, pages, page);
    // The timed loop: one double of every page, each read counted by itself.
    double sum = 0;
    for (std::size_t p = 0; p < pages; p++) {
      const std::uint64_t start = instructions();
      sum += data[p * doubles_per_page + 17];
      cost[p] = instructions() - start;
    }
    // What a read of a page costs that was referenced: the two reads of the
    // counter. The median over those pages.
    std::vector<std::uint64_t> usual;
    long not_referenced = 0;
    for (std::size_t p = 0; p < pages; p++) {
      if (referenced[p]) usual.push_back(cost[p]);
      not_referenced += !referenced[p];
    }
    if (usual.empty()) usual = cost;
    std::sort(usual.begin(), usual.end());
    const std::uint64_t floor = usual[usual.size() / 2];
    // The pages that cost 1,000 instructions more than that, by what the
    // system said of them, and what the pages that were not referenced cost
    // above it.
    long more_not_referenced = 0, more_referenced = 0;
    std::uint64_t above = 0;
    for (std::size_t p = 0; p < pages; p++) {
      const bool more = cost[p] > floor + 1000;
      if (!referenced[p]) {
        more_not_referenced += more;
        above += cost[p] > floor ? cost[p] - floor : 0;
      } else {
        more_referenced += more;
      }
    }
    const double per_page =
        not_referenced ? static_cast<double>(above) / static_cast<double>(not_referenced) : 0.0;
    const std::vector<bool> after = referenced_pages(block, pages, page);
    const long not_referenced_after =
        static_cast<long>(std::count(after.begin(), after.end(), false));
    std::printf("pass %d: %ld of %zu pages were not referenced when the read began; of those "
                "%ld cost more than 1,000 instructions above the usual page (%llu), %.0f "
                "instructions more per page; of the %ld referenced pages %ld did; not "
                "referenced after the read: %ld (sum %g)\n",
                pass, not_referenced, pages, more_not_referenced,
                static_cast<unsigned long long>(floor), per_page,
                static_cast<long>(pages) - not_referenced, more_referenced, not_referenced_after,
                sum);
    char text[160];
    std::snprintf(text, sizeof text, " pass%d_not_referenced=%ld pass%d_cost_more=%ld "
                                     "pass%d_instructions_per_page=%.0f",
                  pass, not_referenced, pass, more_not_referenced + more_referenced, pass,
                  per_page);
    summary += text;
  }
  rusage after_all;
  getrusage(RUSAGE_SELF, &after_all);
  std::printf("page reclaims of the process: %ld\n", after_all.ru_minflt - before_all.ru_minflt);
  std::printf("RESULT pages=%zu wired=%d written_first=%d%s reclaims=%ld\n", pages, wired ? 1 : 0,
              write_first ? 1 : 0, summary.c_str(), after_all.ru_minflt - before_all.ru_minflt);
  if (wired) munlock(block, pages * page);
  ::operator delete(block, std::align_val_t{page});
  return 0;
}
