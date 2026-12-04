// The timed loops for the sign-returning interface, and the loop of a caller
// that branches on the sign. See docs/benchmarking.md, "The sign-returning
// functions".
//
// kernel.h has one use of a result: the loop adds up the signs. What the
// sign-returning functions (shewchuk_<name>_sign() of the public header) cost
// next to the value-returning ones depends on what the caller does with the
// sign, so there are two uses here, and both forms of the interface in each:
//
//   Use::Sum      The sign is a number: the loop adds the returned ints, with
//                 no comparison of its own. (For the value form this is the
//                 throughput loop of kernel.h, which takes the sign of the
//                 double with two comparisons and no branch.)
//   Use::Branch   The caller branches on the sign and does different work on
//                 the two sides: a call with a positive result is appended to
//                 one list, a call with a negative result to another, a zero
//                 to neither. Each side stores to memory of its own, so a
//                 compiler cannot turn the branch into a conditional move.
//                 The loop for the value form branches on `result > 0.0`,
//                 the loop for the sign form on `sign > 0`.
//
// Like the loops of kernel.h these are in their own translation unit and call
// the implementation through a function pointer: every call is a real call.
// Throughput only: there is no latency form of these loops.
#pragma once

#include <cstddef>
#include <cstdint>

#include "implementations.h"
#include "predicate_ids.h"

namespace shewchuk_bench {

// What the caller does with a result.
enum class Use { Sum, Branch };

// The sign-returning form of the four predicates, as the public header
// declares it (shewchuk_<name>_sign()): the sign as an int, -1, 0 or +1 for
// finite coordinates. A table of its own, next to the table of the
// value-returning implementations (tests/implementations.h), because its
// functions have another type.
struct SignImplementation {
  const char* name;
  const char* description;
  int (*orient2d)(const double* pa, const double* pb, const double* pc);
  int (*orient3d)(const double* pa, const double* pb, const double* pc, const double* pd);
  int (*incircle)(const double* pa, const double* pb, const double* pc, const double* pd);
  int (*insphere)(const double* pa, const double* pb, const double* pc, const double* pd,
                  const double* pe);
  // The signs are the 1996 signs for every predicate. (Asked by the Delaunay
  // triangulator, as of an Implementation: sign_delaunay.h.)
  bool same_signs_as_reference(shewchuk_test::Pred) const { return true; }
};

// The implementation `library_sign`: the library's shewchuk_<name>_sign().
const SignImplementation& library_sign_implementation();

// The same as an entry of the implementation table, for the parts of the
// harness that describe an implementation (name, description, availability).
// Its four functions return the sign as a double; no timed loop calls them.
const shewchuk_test::Implementation& library_sign_entry();

// The two sides of the branching caller.
struct BranchSides {
  // A side remembers the calls it saw last: a ring of this many call numbers.
  static constexpr std::size_t RING = 1024;
  // Calls with a positive result, and with a negative one, so far.
  long long positive = 0, negative = 0;
  // above[k % RING] is the number (in its run_*_kernel call) of the k-th call
  // with a positive result; below[], of the k-th with a negative one.
  std::uint32_t above[RING] = {};
  std::uint32_t below[RING] = {};
};

// Calls the sign-returning predicate on `count` cases stored back to back in
// `cases`, in call order, and returns the sum of the returned ints (the
// checksum). Use::Branch also sorts the calls into `sides`, which must not be
// null then; the sum is then the number of calls appended to `above` minus
// the number appended to `below`.
long long run_sign_kernel(const SignImplementation& implementation, shewchuk_test::Pred pred,
                          Use use, const double* cases, std::size_t count, BranchSides* sides);

// The branching caller around a value-returning implementation: as
// run_sign_kernel() with Use::Branch, the branch being on the returned double.
long long run_branch_kernel(const shewchuk_test::Implementation& implementation,
                            shewchuk_test::Pred pred, const double* cases, std::size_t count,
                            BranchSides* sides);

}  // namespace shewchuk_bench
