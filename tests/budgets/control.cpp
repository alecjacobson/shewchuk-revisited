// The control of the budget gate (negative_control.budgets, tools/test_budgets.py
// --control): a library in miniature whose frames, calls and symbols are known
// by construction. It is built with the flags of the shipped library and
// measured by the code that measures the library, so what the tool reads of
// this compiler's output is checked against something known on every
// platform. Nothing here is called.
//
// What the measurement must find:
//   - six exported functions, the ones declared below, and no exported object;
//   - a frame of at least 100,000 bytes in big(), the largest frame;
//   - leaf(), which takes nothing from the stack but its return address;
//   - below shewchuk_budget_control_entry() the chain entry -> big -> leaf,
//     as deep as the three frames together;
//   - the three things that would make a chain of the library meaningless and
//     that the gate reports for the library: a call through a pointer
//     (shewchuk_budget_control_through_pointer; shewchuk_budget_control_tail,
//     where it is a tail call, in the assembly a jump through a register), a
//     function whose address is taken (other, stored in `pointer`), and
//     recursion (even <-> odd);
//   - and nothing of the kind in shewchuk_budget_control_switch(), whose
//     switch a compiler may dispatch through a table: also a jump through a
//     register, and no call.

#if defined(_MSC_VER) && !defined(__clang__)
#define CONTROL_NOINLINE __declspec(noinline)
#else
#define CONTROL_NOINLINE __attribute__((noinline))
#endif

extern "C" {
int shewchuk_budget_control_entry(int x);
int shewchuk_budget_control_through_pointer(int (*function)(int), int x);
int shewchuk_budget_control_tail(int (*function)(int), int x);
int shewchuk_budget_control_address(int x);
int shewchuk_budget_control_recursion(int x);
int shewchuk_budget_control_switch(int x);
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

volatile int sink;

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

extern "C" int shewchuk_budget_control_tail(int (*function)(int), int x) { return function(x); }

extern "C" int shewchuk_budget_control_address(int x) { return pointer(x) + 1; }

// Eight cases that do different things, so that no table of values replaces
// the jumps.
extern "C" int shewchuk_budget_control_switch(int x) {
  switch (x) {
    case 0: sink = 3; return 1;
    case 1: sink = sink + 5; return 4;
    case 2: sink = sink * 7; return 9;
    case 3: sink = sink - x; return 16;
    case 4: sink = sink ^ 9; return 25;
    case 5: sink = sink | 1; return 36;
    case 6: sink = sink << 2; return 49;
    case 7: sink = -sink; return 64;
    default: return 0;
  }
}

extern "C" int shewchuk_budget_control_recursion(int x) { return even(x) + 1; }
