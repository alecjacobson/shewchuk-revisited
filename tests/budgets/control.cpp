// The control of the budget gate (negative_control.budgets, tools/test_budgets.py
// --control): a library in miniature whose frames, calls and symbols are known
// by construction. It is built with the flags of the shipped library and
// measured by the code that measures the library, so what the tool reads of
// this compiler's output is checked against something known on every
// platform. Nothing here is called.
//
// What the measurement must find:
//   - four exported functions, the ones declared below, and no exported object;
//   - a frame of at least 100,000 bytes in big(), the largest frame;
//   - leaf(), which takes nothing from the stack but its return address;
//   - below shewchuk_budget_control_entry() the chain entry -> big -> leaf,
//     as deep as the three frames together;
//   - the three things that would make a chain of the library meaningless and
//     that the gate reports for the library: a call through a pointer
//     (shewchuk_budget_control_through_pointer), a function whose address is
//     taken (other, stored in `pointer`), and recursion (even <-> odd).

#if defined(_MSC_VER) && !defined(__clang__)
#define CONTROL_NOINLINE __declspec(noinline)
#else
#define CONTROL_NOINLINE __attribute__((noinline))
#endif

extern "C" {
int shewchuk_budget_control_entry(int x);
int shewchuk_budget_control_through_pointer(int (*function)(int), int x);
int shewchuk_budget_control_address(int x);
int shewchuk_budget_control_recursion(int x);
}

namespace {

CONTROL_NOINLINE int leaf(int x) { return x * 3 + 1; }

CONTROL_NOINLINE int big(int x) {
  volatile char buffer[100000];
  buffer[x & 1023] = static_cast<char>(x);
  return leaf(x) + buffer[x & 1023];  // the addition keeps the call from being a tail call
}

CONTROL_NOINLINE int other(int x) { return x ^ 5; }

int (*volatile pointer)(int) = other;

// The volatile copies keep a compiler from turning the recursion into a loop.
int odd(int x);
CONTROL_NOINLINE int even(int x) {
  volatile int copy = x;
  return copy == 0 ? 0 : odd(copy - 1) + 1;
}
CONTROL_NOINLINE int odd(int x) {
  volatile int copy = x;
  return copy == 0 ? 1 : even(copy - 1) + 2;
}

}  // namespace

extern "C" int shewchuk_budget_control_entry(int x) { return big(x) + 1; }

extern "C" int shewchuk_budget_control_through_pointer(int (*function)(int), int x) {
  return function(x) + 1;
}

extern "C" int shewchuk_budget_control_address(int x) { return pointer(x) + 1; }

extern "C" int shewchuk_budget_control_recursion(int x) { return even(x) + 1; }
