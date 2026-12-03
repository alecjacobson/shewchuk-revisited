// The control of the budget gate (negative_control.budgets, tools/test_budgets.py
// --control): a library in miniature whose frames, calls and symbols are known
// by construction. It is built with the flags of the shipped library and
// measured by the code that measures the library, so what the tool reads of
// this compiler's output is checked against something known on every
// platform. Nothing here is called.
//
// What the measurement must find:
//   - nine exported functions, the ones declared below, and no exported object;
//   - a frame of at least 100,000 bytes in big(), the largest frame;
//   - leaf(), which takes nothing from the stack but its return address;
//   - below shewchuk_budget_control_entry() the chain entry -> big -> leaf,
//     as deep as the three frames together, plus the red zone where the ABI
//     has one;
//   - shewchuk_budget_control_red_zone(), which calls nothing and has 48
//     bytes of locals. On x86-64 outside Windows an optimizing compiler keeps
//     them below the stack pointer without moving it (the red zone of the
//     System V ABI): the compiler's frame is then the return address alone,
//     the tool must see the function reach below the stack pointer, and its
//     chain must count the red zone. On every other target the tool must see
//     no function of this file reach below the stack pointer;
//   - shewchuk_budget_control_outside, a function that is declared here and
//     defined nowhere, among the symbols outside the library that its code
//     refers to (the gate compares that list with the recorded one);
//   - the call through shewchuk_budget_control_hook, a pointer kept in a
//     variable outside the library: reported as a call through a pointer, or
//     the variable is in that list. (The assembly of an ELF target does not
//     say whether an undefined symbol is a function or a variable.)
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
int shewchuk_budget_control_red_zone(int x);
int shewchuk_budget_control_calls_out(int x);
int shewchuk_budget_control_through_variable(int x);
// Defined nowhere: the control is an archive that nothing links.
int shewchuk_budget_control_outside(int x);
extern int (*shewchuk_budget_control_hook)(int);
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

// Six locals of eight bytes that the compiler must keep in memory, no array
// (which would bring a stack protector and its call), and no call.
extern "C" int shewchuk_budget_control_red_zone(int x) {
  volatile long long a = x;
  volatile long long b = a + 1;
  volatile long long c = b + a;
  volatile long long d = c ^ b;
  volatile long long e = d + 3;
  volatile long long f = e - a;
  return static_cast<int>(a + b + c + d + e + f);
}

// The additions keep the calls from being tail calls.
extern "C" int shewchuk_budget_control_calls_out(int x) {
  return shewchuk_budget_control_outside(x) + 1;
}

extern "C" int shewchuk_budget_control_through_variable(int x) {
  return shewchuk_budget_control_hook(x) + 1;
}
