# Budgets

Every pull request is held to two things by tests: the signs stay exact
([testing.md](testing.md)), and nothing is called faster or allowed to get
slower without a measurement ([benchmarking.md](benchmarking.md)). This page
is about what neither sees: how large the compiled library is, how much
stack a call takes, what the header brings into a translation unit, which
symbols the library exports. The test `library.budgets` compares them with
recorded numbers, per compiler, on every pull request.

It exists because two things happened that nobody decided. The library's
code grew from 31 KB to 152 KB (Apple clang), tier by tier. And with clang,
`shewchuk_insphere()` set up a stack frame of 214 KB on every call, also on
the calls its first filter decides, from the first commit of the library
until the pull request of issue #89, because the exact stage of 1996 was
inlined into it; that was found by accident, while something else was
measured. Both are in the
table under [How the numbers got here](#how-the-numbers-got-here). A gate
does not say that a number is too large. It makes the day a number moves
visible, as a failed test and then as a diff of one file.

## What is measured

Of the static library `shewchuk_predicates` as the project's CMake builds it
in the Release configuration (`src/predicates.cpp`, `src/fp_environment.cpp`),
by `tools/budgets.py`:

| Number | What it is | Where it comes from |
|---|---|---|
| code | the bytes of the executable sections of each member of the archive, and of both together | the section headers of the archive's members; the tool reads `ar` archives, ELF, Mach-O and COFF itself |
| frame of a function | the bytes of stack the function takes for itself, with the return address that a call pushes on x86 | the compiler: clang's `-fstack-usage`, GCC's `-fcallgraph-info=su`; with MSVC the unwind information of the object |
| largest frames | the sixteen largest of them, by rank, whichever functions have them; the first is "the largest frame" | |
| own frame of an exported function | what every call of that function pays, whatever decides it | |
| deepest chain below an exported function | the largest sum of frames over all paths of the call graph that start at the function, plus the red zone where the ABI has one: an upper bound on the stack the library itself needs for one call | the call graph is read from the compiler's assembly output (GCC, clang) or from the relocations of the code (MSVC) |
| symbols outside the library | the functions and objects that the library's code refers to and does not define: what it calls in the C library | the same reading of the assembly or the relocations |
| header | a translation unit that includes only `<shewchuk/predicates.h>`, preprocessed as C and as C++: lines, bytes, the names it declares in the global namespace, the macros it defines | the compiler's preprocessor, with the flags of the build |
| exported symbols | the external symbols the archive defines | the symbol tables of the members |

**The frames are the shipped objects' frames.** A compiler writes the frame
of every function only when asked, so the build compiles the two sources a
second time, with every property of the target `shewchuk_predicates` copied
(`tests/budgets/CMakeLists.txt`) and the stack-usage option added. The gate
requires the objects of that compilation to be the members of the shipped
archive byte for byte. They are, with every compiler tried: the option
changes nothing in the object. If the two ever differ, the test fails and
says so instead of reporting frames of other code.

**Where no frame is measured.** The call graph is read from assembly, and
the tool reads the assembly of x86 and of arm64. For another architecture
(the legs for 32-bit Arm and for s390x) the build makes no second
compilation, no frame is measured, and the entry of the configuration has
the sizes of the code and the symbols only. Compared there: the sizes, the
exported functions and the external objects of the archive. The symbols
outside the library that the code refers to are recorded, and shown in the
table, and not compared: the gate holds that list where it has the call
graph it belongs to. The table says "not measured" for the rest. The same
holds for clang-cl, for which no way to read frames is implemented. Of a WebAssembly build the tool
measures nothing (it reads ELF, Mach-O and COFF objects): the gate and its
control are registered there and report themselves as skipped.

**What a frame counts.** The number is the compiler's: everything the
function subtracts from the stack pointer and pushes, saved registers
included. On x86 a `call` pushes the return address into the callee's part
of the stack. GCC counts it and clang does not, so the tool adds it to
clang's numbers (8 bytes on x86-64, 4 on 32-bit x86); on arm64 there is
nothing to add. A function that touches no stack therefore reads 8 on
x86-64, 4 on 32-bit x86 and 0 on arm64 with either compiler, which
`negative_control.budgets` checks on every leg that measures frames. GCC's
plain `-fstack-usage`
names functions as they are declared, which does not tell two clones of one
function apart; `-fcallgraph-info=su` (GCC 10) names them by their symbols
and also lists the calls GCC knows of, which the tool requires to be among
the calls it reads from the assembly. Where a function also moves the stack
pointer in its body by an amount known at compile time (arguments pushed on
32-bit x86, a frame realigned for wider vectors), GCC says so and gives a
bound for the whole; that bound is the number used. A frame with no bound,
as an `alloca` gives, fails the gate.

**What a frame does not count: the red zone.** On x86-64 the System V ABI
(Linux, macOS) lets a function use the 128 bytes below the stack pointer
without moving it, and a function that calls nothing keeps its locals
there. Neither compiler counts that, and no prologue shows it: with clang,
`shewchuk_fp_environment()` has a frame of 8 bytes, the return address, and
stores the control register 4 bytes below the stack pointer; one tier of the
integer stage has a frame of 896 bytes and writes 128 bytes below it. So a
frame on such a target is what the function moves the stack pointer by, and
**every chain there has 128 bytes added, once**: whichever function a path
ends in may use them. That is the ABI's limit, not what was seen. The tool
also reads the assembly for memory addressed below the stack pointer
(`-24(%rsp)`), prints how many functions do it and how far, and fails if one
reaches beyond 128 bytes. (An address that is only computed is not an
access: GCC computes the address at which the loop ends that probes a large
frame page by page, `leaq -98304(%rsp), %r11`, and moves the stack pointer
there before it touches anything.) A build with frame pointers reaches the
red zone through `%rbp`, which this reading does not see; the 128 bytes do
not depend on it. The Windows x64 ABI has no red zone, nor has 32-bit x86,
and GCC and clang use none on arm64. There the same reading must find no
function that addresses memory below the stack pointer, or the gate fails:
the frames would understate. With MSVC no assembly is read.

One more thing a frame of clang's does not count, on a target without an
entry: for x86-64 macOS, Apple clang pushes a register in front of the call
of the stack probe and takes it off behind the allocation (`pushq %rax`,
`callq ____chkstk_darwin`, `subq %rax, %rsp`, `popq %rax`; in the six
functions with a probe), so for one instruction the stack pointer of such a
function is 8 bytes below its frame. The chains are bounds all the same: no
call into the library is made at that instruction, and the 128 bytes of the
red zone are more.

**What a chain is, and when it is a bound.** The call graph has an edge
wherever the code of one function names another function: a call, a jump (a
tail call, counted like a call although the caller's frame is gone by then),
or anything else. The chain below a function is the path with the largest
sum of frames, plus the red zone. Not every path of the graph is a path a
call can take (the tier dispatch of the integer stage takes one branch, not
all), so the number is an upper bound and can be well above what any input
reaches. It is a bound at all only if the library has no recursion, makes no
call through a pointer and takes the address of none of its functions. The
tool looks for all three, and each fails the gate. What it takes for a call
through a pointer: a call through a register, unless the instructions before
it in the same block put the address of a named symbol into that register
(Apple clang calls its stack probe `___chkstk_darwin` that way); and a call
through memory, unless the memory is the entry of a named symbol in the
global offset table. So a call through a pointer that is kept in a variable
(`call *hook(%rip)`, or a load of what is stored at `hook` and a call
through the register) is one, whether the variable is the library's or not.

A tail call through a pointer is a jump through a register in the assembly,
and so is the dispatch of a `switch` through a table. clang names its tables
(labels with `JTI` in them), so a jump through a register with no such label
in the eight instructions before it is taken for a call through a pointer.
GCC's assembly does not tell the two apart, but its record of calls does:
it lists every call through a pointer, tail calls included, and the tool
reports those. The library has neither kind of jump today, with any
compiler measured.

**What a chain leaves out.** The functions of the C library that the code
calls: `memset` or `bzero`, the stack probes (`__chkstk`,
`___chkstk_darwin`), the stack-protector's failure path. Their frames are
not known and not counted. The table lists them per configuration, and the
gate requires the list to be the recorded one: a call of `malloc` or of
anything else outside the library that was not there before fails, because
its stack is in no chain. Signal handlers and whatever else the platform
puts on a thread's stack are not the library's.

**MSVC** has no option that reports frames. Its static analysis has a
warning for functions with large locals (C6262, `/analyze:stacksize`), which
looks at the source before optimization and says nothing of the frame of
the generated code, and its listing (`/FAs`) shows a prologue to be read by
eye. What the object does state exactly is the unwind information, which on
x64 must describe every stack allocation and push of a prologue. The tool
reads it from the shipped objects (`.xdata`, the `$unwind$` and `$chain$`
records of each function, summed) and adds the return address; a function
without unwind information is a leaf that allocates nothing. The calls come
from the relocations of the code sections: one behind a `call` or `jmp`
opcode is a call or a jump, any other reference to a function takes its
address. A call through what is stored at a symbol (`call QWORD PTR hook`)
has a relocation and is reported as a call through a pointer, unless the
symbol is the import pointer of a function in a DLL (`__imp_…`). A call
through a register has no relocation, so with MSVC the tool cannot see one;
it does see every function of the library whose address is taken, which is
what such a call would need to reach the library's own code, and the load
of a pointer from a variable outside the library names that variable, which
is then among the symbols outside the library. That is what MSVC 19.52 does
in the control: it loads the pointer into `rax` and calls through the
register, so the call is not reported and the variable is listed. The
reading of a call through memory is checked on a made-up object only.

**The header.** The lines counted are those that are not empty, and the
bytes are theirs with every run of white space as one space, so that the
number does not depend on how a preprocessor lays out its output. The names
are found by a scanner for the declarations a C header uses, not by a
parser; it fails on what it cannot read. The macros are the `#define`
directives the compiler reports for the translation unit (`-dD`), minus
those of an empty one; MSVC's undocumented `/d1PP` is tried, and where it
prints nothing the macros are reported as not listed, not as none.

**Compile time is not recorded.** The header includes nothing, and a
translation unit that includes only it takes about as long to compile as an
empty one: what could be measured is the start of the compiler process, on a
machine that others share. The lines and bytes above are what would change
first if the header ever included another, and they are deterministic.

## The gate

`library.budgets` measures the build it runs in and compares the result
with the entry of its configuration in `tools/budgets.json`. A configuration
is a compiler family with its version, an operating system with an
architecture, and the instruction set the build's flags select, for example
`gcc-15/linux-x86-64/baseline`. The version is the major version; of MSVC,
whose major version has been 19 from Visual Studio 2015 to 2026, it is
major and minor (`msvc-19.52`), which is what changes with a toolset. Each
number of an entry is the value that was recorded, a budget and a floor:

- the test fails if the number is **above its budget**;
- it fails if the number is **below its floor**: an improvement, which the
  budget has to follow, or the old number would hide the next regression of
  the same size;
- the exported functions, the names the header declares and its macros must
  be **exactly** the recorded ones, and so must the header's lines and
  bytes, the external objects the archive defines (none, except one with
  MSVC, [below](#what-each-budget-is-for)), and the symbols outside the
  library that its code refers to;
- recursion, a call through a pointer, a function whose address is taken, a
  frame without a bound (an `alloca`), a function without a record, memory
  addressed below the stack pointer where the tool knows of no red zone:
  each fails, because a chain would no longer be a bound.

Budget and floor are the recorded value plus and minus the tolerance of the
file's `policy`: 2% for code, at least 64 bytes; 2% for a frame or a chain,
at least 16 bytes. The tolerance is what lets a compiler update of a runner
image pass ([below](#compilers-and-their-versions)). Inside it nothing is
asked: code that grows by 1%, or the largest frame by 4 KB, passes. So "a
budget follows an improvement" holds for changes beyond the tolerance, and
a number can creep by less than that from one recording to the next;
`record` prints every number that moved, and the diff of the file shows it.
A tier or an exported function is far outside the tolerance. A new frame
is seen where it changes the frame of an exported function, a deepest
chain, or one of the sixteen largest frames: the ranks are there because a
function that is on no deepest chain could otherwise grow by the difference
to the deepest one, about 190 KB below `insphere` with GCC, without moving
a number. What remains unseen is a frame smaller than the sixteenth largest
(768 to 1,824 bytes in the configurations of today) on no deepest chain.

What is compared in which build:

- **The header in every build, the exported functions in every build
  without sanitizers.** Neither depends on the compiler or on its flags, and
  the file records them once. A header that declares another name fails the
  test in a Debug build as in a Release build.
- **The numbers in a Release build without sanitizers that is not a
  coverage tree and whose configuration has an entry.** Any other build
  prints its numbers, says that they are compared with nothing, and the
  test reports itself as skipped, unless the header or the exported
  functions failed it. (`-O2` and `-O0` builds have other code and other
  frames. The budgets are those of the configuration that the benchmarks
  measure and the README describes.)
- **No number in a coverage tree** (`-DSHEWCHUK_COVERAGE=ON`,
  [testing.md](testing.md#source-coverage)), whatever its build type and
  its compiler. The two objects of the library carry the counters of
  clang's source-based coverage there, so the code is not the code that
  ships (about twice its size with Apple clang 21) and neither are the
  frames. The build does not compile the library a second time, so no frame
  is measured; the test prints the size of the instrumented code, says why
  it is compared with nothing and reports itself as skipped, also where
  `SHEWCHUK_BUDGETS_REQUIRED` is set: the CI leg that builds such a tree
  has the compiler and the target of a Release leg, and so a configuration
  with an entry. The header and the exported functions are compared there
  as in every build without sanitizers: the symbols that the counters add
  are hidden from other linked images, and the tool takes for exported only
  what is not (the CI leg requires that it finds the recorded ones).
  `negative_control.budgets` runs in full: its library in miniature is not
  instrumented. `record` takes no entry from such a tree.
  That a tree is one is what CMake wrote down when the tree was configured,
  and the test holds it against the archive: if an object of the library
  has code and no counters (a tree that was built without the option,
  configured again with it and not built since), or if the build did
  compile the library a second time, the test fails and says so. It does
  not print the numbers of the library that ships under a reason that is
  about another one.
- **A Release build whose configuration has no entry**: a compiler nobody
  recorded. Skipped, with the numbers printed. If the environment variable
  `SHEWCHUK_BUDGETS_REQUIRED` is set, as it is for every job of the CI
  workflow, this is a failure instead: there every Release leg has an entry,
  and a leg without one means that the image got another version of its
  compiler. The message then names the entry of the old version and says
  what to do.

When the gate fails and the compiler's version is not the one the entry was
recorded with, the message says that too: a compiler update alone can move
these numbers, and a pull request that touches neither `src/` nor
`include/` has not moved them.

Three more tests belong to it. `negative_control.budgets` runs the same
measurement on a library in miniature (`tests/budgets/control.cpp`) built
with the library's flags, whose frames and calls are known by construction:
a frame of 100,000 bytes, a function that takes nothing from the stack, a
function that calls nothing and has 48 bytes of locals (in the red zone
where there is one: its frame must then be the return address alone, the
tool must see it reach below the stack pointer, and its chain must count
the 128 bytes; on every other target no function may be seen to reach below
the stack pointer), the chain below an entry, a call through a pointer in a
register, one through a pointer kept in a variable of the library and one
through a pointer kept in a variable outside it, a call of a function that
is defined nowhere, an address taken, a recursion. Each must be found, and
the gate must fail against budgets that are too small, too large, for other
symbols or for another header, and on a frame that grows where no chain
passes. It runs on every leg that measures frames (not for 32-bit Arm,
s390x and WebAssembly, and not with clang-cl), so what the tool reads of
each compiler's output is checked against something known there.
`budgets.tool` runs the
readers and the rules on made-up input. `budgets.report` checks the
generated parts of this page and of [building.md](building.md) against the
files, and that every floor and budget of `tools/budgets.json` is what its
policy gives.

The mutation table ([mutation.md](mutation.md)) runs the quick tier on every
mutant and leaves `library.budgets` out. A mutant whose code or frames have
another size would fail it, which is not a test that saw a wrong result:
`var.operand.copied`, a mutant that is correct and copies an operand, moves
the chain below `orient2d` from 3,504 to 4,128 bytes with Apple clang.

## The numbers of today

<!-- budgets-today:begin -->
Code, in bytes of the executable sections, and the largest frame of any function:

| configuration | recorded with | `predicates` | `fp_environment` | together | largest frame | in | called outside the library |
|---|---|--:|--:|--:|--:|---|---|
| `gcc-13/linux-arm32/baseline` | GCC 13.3.0 | 303,000 | 44 | 303,044 | not measured |  | `_GLOBAL_OFFSET_TABLE_`, `__aeabi_unwind_cpp_pr0`, `__ctzdi2`, `__stack_chk_fail`, `__stack_chk_guard`, `fegetround`, `memcpy`, `memset` |
| `clang-18/linux-arm64/baseline` | clang 18.1.3 | 146,900 | 72 | 146,972 | 33,312 | `insphereadapt` | `memset` |
| `gcc-13/linux-arm64/baseline` | GCC 13.3.0 | 170,060 | 68 | 170,128 | 33,072 | `insphereadapt` | `__stack_chk_fail`, `__stack_chk_guard`, `memset` |
| `gcc-13/linux-s390x/baseline` | GCC 13.3.0 | 557,696 | 112 | 557,808 | not measured |  | `__stack_chk_fail`, `fegetround` |
| `clang-21/linux-x86-32/baseline` | clang 21.1.8 | 410,369 | 64 | 410,433 | 33,296 | `insphereadapt` | `memset` |
| `gcc-15/linux-x86-32/baseline` | GCC 15.2.0 | 674,135 | 102 | 674,237 | 33,120 | `insphereadapt` | `__stack_chk_fail_local` |
| `clang-21/linux-x86-64/baseline` | clang 21.1.8 | 180,049 | 60 | 180,109 | 33,232 | `insphereadapt` | `memset` |
| `gcc-15/linux-x86-64/baseline` | GCC 15.2.0 | 286,592 | 113 | 286,705 | 33,072 | `insphereadapt` | `__stack_chk_fail` |
| `clang-21/linux-x86-64/avx2+fma` | clang 21.1.8 | 199,953 | 60 | 200,013 | 33,200 | `insphereadapt` | `memset` |
| `gcc-15/linux-x86-64/avx2+fma` | GCC 15.2.0 | 293,598 | 113 | 293,711 | 33,128 | `insphereadapt` | `__stack_chk_fail` |
| `apple-clang-21/darwin-arm64/baseline` | Apple clang 21.0.0 | 133,088 | 76 | 133,164 | 33,152 | `insphereadapt` | `__chkstk_darwin`, `__stack_chk_fail`, `__stack_chk_guard`, `bzero` |
| `msvc-19.52/windows-x86-64/baseline` | MSVC 19.52.37029 | 275,116 | 155 | 275,271 | 26,192 | `insphereadapt` | `__chkstk`, `__security_check_cookie`, `__security_cookie`, `memcpy`, `memset` |
| `msvc-19.52/windows-x86-64/avx2` | MSVC 19.52.37029 | 284,292 | 156 | 284,448 | 26,128 | `insphereadapt` | `__chkstk`, `__security_check_cookie`, `__security_cookie`, `memcpy`, `memset` |
| `clang-cl-22/windows-x86-64/avx2+fma` | clang-cl 22.1.3 | 139,567 | 121 | 139,688 | not measured |  | `__chkstk`, `__security_check_cookie`, `__security_cookie`, `_fltused`, `memset` |
| `msvc-19.52/windows-x86-64/baseline+fp-strict` | MSVC 19.52.37029 | 276,564 | 155 | 276,719 | 26,192 | `insphereadapt` | `__chkstk`, `__security_check_cookie`, `__security_cookie`, `fabs`, `memcpy`, `memset` |

The frame each exported function sets up itself, in bytes: what every call pays, whatever decides it.

| configuration | `fp_environment` | `incircle` | `incircle_sign` | `insphere` | `insphere_sign` | `orient2d` | `orient2d_sign` | `orient3d` | `orient3d_sign` |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `gcc-13/linux-arm32/baseline` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `clang-18/linux-arm64/baseline` | 0 | 0 | 16 | 32 | 16 | 0 | 16 | 0 | 16 |
| `gcc-13/linux-arm64/baseline` | 0 | 0 | 16 | 32 | 32 | 0 | 16 | 0 | 16 |
| `gcc-13/linux-s390x/baseline` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `clang-21/linux-x86-32/baseline` | 12 | 112 | 32 | 288 | 48 | 80 | 48 | 80 | 32 |
| `gcc-15/linux-x86-32/baseline` | 32 | 96 | 96 | 256 | 272 | 64 | 64 | 96 | 96 |
| `clang-21/linux-x86-64/baseline` | 8 | 56 | 16 | 80 | 16 | 8 | 16 | 32 | 16 |
| `gcc-15/linux-x86-64/baseline` | 32 | 56 | 80 | 64 | 64 | 8 | 16 | 24 | 32 |
| `clang-21/linux-x86-64/avx2+fma` | 8 | 56 | 16 | 64 | 16 | 8 | 16 | 24 | 16 |
| `gcc-15/linux-x86-64/avx2+fma` | 32 | 56 | 80 | 64 | 64 | 8 | 16 | 24 | 32 |
| `apple-clang-21/darwin-arm64/baseline` | 0 | 0 | 16 | 32 | 16 | 0 | 16 | 0 | 16 |
| `msvc-19.52/windows-x86-64/baseline` | 8 | 224 | 48 | 432 | 64 | 80 | 96 | 224 | 48 |
| `msvc-19.52/windows-x86-64/avx2` | 8 | 240 | 48 | 496 | 64 | 80 | 112 | 256 | 48 |
| `clang-cl-22/windows-x86-64/avx2+fma` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `msvc-19.52/windows-x86-64/baseline+fp-strict` | 8 | 256 | 48 | 368 | 64 | 160 | 160 | 256 | 48 |

The deepest chain of frames below each exported function, its own frame included, in bytes: an upper bound on the stack the library itself needs for a call. Where the ABI has a red zone (x86-64 outside Windows) its 128 bytes are included.

| configuration | `fp_environment` | `incircle` | `incircle_sign` | `insphere` | `insphere_sign` | `orient2d` | `orient2d_sign` | `orient3d` | `orient3d_sign` |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `gcc-13/linux-arm32/baseline` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `clang-18/linux-arm64/baseline` | 0 | 15,664 | 15,680 | 53,472 | 53,488 | 3,568 | 3,584 | 9,440 | 9,456 |
| `gcc-13/linux-arm64/baseline` | 0 | 14,784 | 14,800 | 52,096 | 52,096 | 3,632 | 3,648 | 9,248 | 9,264 |
| `gcc-13/linux-s390x/baseline` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `clang-21/linux-x86-32/baseline` | 12 | 17,380 | 17,412 | 55,188 | 55,236 | 4,596 | 4,564 | 10,388 | 10,420 |
| `gcc-15/linux-x86-32/baseline` | 32 | 17,312 | 17,312 | 54,656 | 54,672 | 4,864 | 4,864 | 11,760 | 11,760 |
| `clang-21/linux-x86-64/baseline` | 136 | 16,128 | 16,144 | 53,688 | 53,704 | 3,912 | 3,920 | 9,656 | 9,672 |
| `gcc-15/linux-x86-64/baseline` | 160 | 15,712 | 15,736 | 52,856 | 52,856 | 4,248 | 4,256 | 10,080 | 10,088 |
| `clang-21/linux-x86-64/avx2+fma` | 136 | 15,936 | 15,952 | 53,896 | 53,912 | 3,912 | 3,920 | 9,568 | 9,584 |
| `gcc-15/linux-x86-64/avx2+fma` | 160 | 15,832 | 15,856 | 52,928 | 52,928 | 4,392 | 4,400 | 10,248 | 10,256 |
| `apple-clang-21/darwin-arm64/baseline` | 0 | 15,520 | 15,536 | 53,264 | 53,280 | 3,504 | 3,520 | 9,024 | 9,040 |
| `msvc-19.52/windows-x86-64/baseline` | 8 | 15,024 | 15,072 | 47,200 | 47,264 | 4,208 | 4,224 | 9,248 | 9,296 |
| `msvc-19.52/windows-x86-64/avx2` | 8 | 14,992 | 15,040 | 47,232 | 47,296 | 4,160 | 4,192 | 9,248 | 9,296 |
| `clang-cl-22/windows-x86-64/avx2+fma` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `msvc-19.52/windows-x86-64/baseline+fp-strict` | 8 | 14,928 | 14,976 | 47,136 | 47,200 | 4,256 | 4,256 | 9,248 | 9,296 |

The 16 largest frames of each configuration by rank, in bytes, whichever functions have them. The gate holds each rank, so a frame that appears or grows anywhere in the library moves a number, also where no deepest chain passes.

| configuration | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `gcc-13/linux-arm32/baseline` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `clang-18/linux-arm64/baseline` | 33,312 | 17,296 | 10,272 | 6,560 | 3,584 | 3,056 | 2,752 | 2,464 | 2,160 | 1,408 | 1,376 | 1,328 | 1,296 | 1,120 | 1,072 | 1,008 |
| `gcc-13/linux-arm64/baseline` | 33,072 | 17,408 | 10,320 | 6,624 | 3,488 | 3,440 | 2,768 | 2,752 | 1,824 | 1,760 | 1,328 | 1,184 | 1,184 | 1,024 | 944 | 912 |
| `gcc-13/linux-s390x/baseline` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `clang-21/linux-x86-32/baseline` | 33,296 | 17,184 | 10,240 | 6,560 | 3,872 | 3,760 | 2,800 | 2,656 | 2,448 | 2,112 | 1,920 | 1,168 | 1,168 | 1,104 | 1,072 | 1,040 |
| `gcc-15/linux-x86-32/baseline` | 33,120 | 17,376 | 10,368 | 6,752 | 5,952 | 4,240 | 3,648 | 3,488 | 3,216 | 3,088 | 2,880 | 2,576 | 2,416 | 2,272 | 1,824 | 1,808 |
| `clang-21/linux-x86-64/baseline` | 33,232 | 17,296 | 10,288 | 6,624 | 3,936 | 2,816 | 2,592 | 2,224 | 2,064 | 1,152 | 1,152 | 1,120 | 1,072 | 960 | 896 | 864 |
| `gcc-15/linux-x86-64/baseline` | 33,072 | 17,488 | 10,464 | 6,736 | 3,776 | 3,584 | 2,928 | 2,928 | 2,160 | 2,048 | 1,840 | 1,632 | 1,536 | 1,456 | 1,312 | 1,216 |
| `clang-21/linux-x86-64/avx2+fma` | 33,200 | 17,312 | 10,304 | 6,640 | 3,856 | 2,832 | 2,592 | 2,304 | 2,064 | 1,168 | 1,136 | 1,088 | 1,072 | 960 | 904 | 864 |
| `gcc-15/linux-x86-64/avx2+fma` | 33,128 | 17,504 | 10,496 | 6,752 | 3,872 | 3,624 | 2,976 | 2,944 | 2,176 | 2,080 | 1,888 | 1,696 | 1,568 | 1,472 | 1,312 | 1,248 |
| `apple-clang-21/darwin-arm64/baseline` | 33,152 | 17,296 | 10,272 | 6,560 | 3,728 | 2,768 | 2,592 | 2,080 | 2,080 | 1,232 | 1,072 | 1,072 | 992 | 960 | 944 | 768 |
| `msvc-19.52/windows-x86-64/baseline` | 26,192 | 19,008 | 10,992 | 6,704 | 2,912 | 2,640 | 2,640 | 2,240 | 1,712 | 1,632 | 1,376 | 1,168 | 1,136 | 1,120 | 1,120 | 960 |
| `msvc-19.52/windows-x86-64/avx2` | 26,128 | 19,040 | 10,976 | 6,704 | 2,960 | 2,912 | 2,608 | 2,208 | 1,712 | 1,616 | 1,392 | 1,232 | 1,168 | 1,136 | 1,072 | 944 |
| `clang-cl-22/windows-x86-64/avx2+fma` | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured | not measured |
| `msvc-19.52/windows-x86-64/baseline+fp-strict` | 26,192 | 19,008 | 10,992 | 6,704 | 2,912 | 2,640 | 2,512 | 2,240 | 1,712 | 1,632 | 1,376 | 1,168 | 1,136 | 1,120 | 1,120 | 960 |

The functions that have them, in that order:

- `clang-18/linux-arm64/baseline`: `insphereadapt`, `integer_stage::wide_insphere`, `integer_stage::wide_incircle`, `integer_stage::wide_orient3d`, `incircleadapt`, `integer_stage::Tier<5>::insphere`, `integer_stage::wide_orient2d`, `integer_stage::Tier<4>::insphere`, `integer_stage::insphere`, `integer_stage::OutOfLine<5>::orient3d`, `integer_stage::incircle`, `integer_stage::orient3d`, `integer_stage::OutOfLine<5>::incircle`, `integer_stage::OutOfLine<4>::orient3d`, `orient3dadapt`, `integer_stage::OutOfLine<4>::incircle`
- `gcc-13/linux-arm64/baseline`: `insphereadapt`, `integer_stage::Tier<33>::insphere`, `integer_stage::Tier<33>::incircle`, `integer_stage::Tier<33>::orient3d`, `incircleadapt`, `integer_stage::Tier<5>::insphere`, `integer_stage::Tier<4>::insphere`, `integer_stage::Tier<33>::orient2d`, `integer_stage::Tier<5>::incircle`, `integer_stage::Tier<3>::insphere`, `integer_stage::Tier<4>::incircle`, `integer_stage::Tier<5>::orient3d`, `integer_stage::orient3d`, `integer_stage::Tier<3>::incircle`, `integer_stage::Tier<2>::insphere`, `integer_stage::Tier<4>::orient3d`
- `clang-21/linux-x86-32/baseline`: `insphereadapt`, `integer_stage::wide_insphere`, `integer_stage::wide_incircle`, `integer_stage::wide_orient3d`, `incircleadapt`, `integer_stage::insphere`, `integer_stage::wide_orient2d`, `integer_stage::Tier<5>::insphere`, `integer_stage::incircle`, `integer_stage::Tier<4>::insphere`, `integer_stage::orient3d`, `integer_stage::Tier<2>::insphere`, `integer_stage::OutOfLine<5>::incircle`, `orient3dadapt`, `integer_stage::OutOfLine<5>::orient3d`, `integer_stage::orient2d`
- `gcc-15/linux-x86-32/baseline`: `insphereadapt`, `integer_stage::Tier<33>::insphere`, `integer_stage::Tier<33>::incircle`, `integer_stage::Tier<33>::orient3d`, `integer_stage::Tier<2>::insphere`, `integer_stage::Tier<5>::insphere`, `incircleadapt`, `integer_stage::Tier<4>::insphere`, `integer_stage::orient3d`, `integer_stage::insphere`, `integer_stage::Tier<33>::orient2d`, `integer_stage::incircle`, `integer_stage::Tier<5>::incircle`, `integer_stage::Tier<3>::insphere`, `integer_stage::Tier<4>::incircle`, `integer_stage::Tier<5>::orient3d`
- `clang-21/linux-x86-64/baseline`: `insphereadapt`, `integer_stage::wide_insphere`, `integer_stage::wide_incircle`, `integer_stage::wide_orient3d`, `incircleadapt`, `integer_stage::wide_orient2d`, `integer_stage::Tier<5>::insphere`, `integer_stage::insphere`, `integer_stage::Tier<4>::insphere`, `integer_stage::incircle`, `integer_stage::orient3d`, `orient3dadapt`, `integer_stage::OutOfLine<5>::incircle`, `integer_stage::OutOfLine<5>::orient3d`, `integer_stage::Tier<2>::insphere`, `integer_stage::OutOfLine<4>::incircle`
- `gcc-15/linux-x86-64/baseline`: `insphereadapt`, `integer_stage::Tier<33>::insphere`, `integer_stage::Tier<33>::incircle`, `integer_stage::Tier<33>::orient3d`, `integer_stage::Tier<5>::insphere`, `incircleadapt`, `integer_stage::Tier<33>::orient2d`, `integer_stage::Tier<4>::insphere`, `integer_stage::Tier<3>::insphere`, `integer_stage::Tier<5>::incircle`, `integer_stage::Tier<2>::insphere`, `integer_stage::orient3d`, `integer_stage::Tier<4>::incircle`, `integer_stage::Tier<5>::orient3d`, `integer_stage::insphere`, `integer_stage::Tier<3>::incircle`
- `clang-21/linux-x86-64/avx2+fma`: `insphereadapt`, `integer_stage::wide_insphere`, `integer_stage::wide_incircle`, `integer_stage::wide_orient3d`, `incircleadapt`, `integer_stage::wide_orient2d`, `integer_stage::Tier<5>::insphere`, `integer_stage::insphere`, `integer_stage::Tier<4>::insphere`, `integer_stage::orient3d`, `integer_stage::incircle`, `orient3dadapt`, `integer_stage::OutOfLine<5>::incircle`, `integer_stage::OutOfLine<5>::orient3d`, `integer_stage::Tier<2>::insphere`, `integer_stage::OutOfLine<4>::incircle`
- `gcc-15/linux-x86-64/avx2+fma`: `insphereadapt`, `integer_stage::Tier<33>::insphere`, `integer_stage::Tier<33>::incircle`, `integer_stage::Tier<33>::orient3d`, `integer_stage::Tier<5>::insphere`, `incircleadapt`, `integer_stage::Tier<4>::insphere`, `integer_stage::Tier<33>::orient2d`, `integer_stage::Tier<3>::insphere`, `integer_stage::Tier<5>::incircle`, `integer_stage::Tier<2>::insphere`, `integer_stage::orient3d`, `integer_stage::Tier<4>::incircle`, `integer_stage::Tier<5>::orient3d`, `integer_stage::insphere`, `integer_stage::Tier<3>::incircle`
- `apple-clang-21/darwin-arm64/baseline`: `insphereadapt`, `integer_stage::wide_insphere`, `integer_stage::wide_incircle`, `integer_stage::wide_orient3d`, `incircleadapt`, `integer_stage::wide_orient2d`, `integer_stage::Tier<5>::insphere`, `integer_stage::Tier<4>::insphere`, `integer_stage::insphere`, `integer_stage::OutOfLine<5>::incircle`, `orient3dadapt`, `integer_stage::incircle`, `integer_stage::OutOfLine<4>::incircle`, `integer_stage::orient3d`, `integer_stage::OutOfLine<5>::orient3d`, `integer_stage::Tier<2>::insphere`
- `msvc-19.52/windows-x86-64/baseline`: `insphereadapt`, `insphere`, `incircle`, `orient3d`, `orient2d`, `incircleadapt`, `insphere`, `insphere`, `lift3`, `insphere`, `incircle`, `minor2`, `incircle`, `insphere`, `orient3d`, `orient3d`
- `msvc-19.52/windows-x86-64/avx2`: `insphereadapt`, `insphere`, `incircle`, `orient3d`, `insphere`, `orient2d`, `incircleadapt`, `insphere`, `lift3`, `insphere`, `incircle`, `orient3d`, `minor2`, `insphere`, `incircle`, `orient3d`
- `msvc-19.52/windows-x86-64/baseline+fp-strict`: `insphereadapt`, `insphere`, `incircle`, `orient3d`, `orient2d`, `insphere`, `incircleadapt`, `insphere`, `lift3`, `insphere`, `incircle`, `minor2`, `incircle`, `insphere`, `orient3d`, `orient3d`

Frames of `gcc-13/linux-arm32/baseline` are not measured: the tool reads the assembly of x86 and of arm64 only, and this build is for another architecture (armv7l).

Frames of `gcc-13/linux-s390x/baseline` are not measured: the tool reads the assembly of x86 and of arm64 only, and this build is for another architecture (s390x).

Frames of `clang-cl-22/windows-x86-64/avx2+fma` are not measured: no way to read frames is implemented for this compiler (Clang).

The deepest chain of each configuration, frame by frame:

- `clang-18/linux-arm64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 32 → `insphere_after_filter` 64 → `insphereadapt` 33,312 → `insphere_wide_tier` 16 → `integer_stage::insphere` 528 → `integer_stage::insphere` 2,160 → `integer_stage::beyond_tier_3_insphere` 0 → `integer_stage::wide_insphere` 17,296 → `integer_stage::mul_limbs` 64; together 53,488
- `gcc-13/linux-arm64/baseline`, below `shewchuk_insphere`: `shewchuk_insphere` 32 → `insphere_after_filter` 64 → `insphereadapt` 33,072 → `insphere_wide_tier` 16 → `integer_stage::insphere` 544 → `integer_stage::insphere` 896 → `integer_stage::beyond_tier_3_insphere` 0 → `integer_stage::wide_insphere` 0 → `integer_stage::Tier<33>::insphere` 17,408 → `integer_stage::mul_limbs` 64; together 52,096
- `clang-21/linux-x86-32/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 48 → `shewchuk_insphere` 288 → `insphere_after_filter` 32 → `insphereadapt` 33,296 → `insphere_wide_tier` 16 → `integer_stage::insphere` 544 → `integer_stage::insphere` 3,760 → `integer_stage::beyond_tier_3_insphere` 4 → `integer_stage::wide_insphere` 17,184 → `integer_stage::mul_limbs` 64; together 55,236
- `gcc-15/linux-x86-32/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 272 → `insphere_after_filter` 64 → `insphereadapt` 33,120 → `insphere_wide_tier` 32 → `integer_stage::insphere` 608 → `integer_stage::insphere` 3,088 → `integer_stage::beyond_tier_3_insphere` 8 → `integer_stage::wide_insphere` 4 → `integer_stage::Tier<33>::insphere` 17,376 → `integer_stage::mul_limbs` 96 → `__x86.get_pc_thunk.bx` 4; together 54,672
- `clang-21/linux-x86-64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 80 → `insphere_after_filter` 64 → `insphereadapt` 33,232 → `insphere_wide_tier` 16 → `integer_stage::insphere` 576 → `integer_stage::insphere` 2,224 → `integer_stage::beyond_tier_3_insphere` 8 → `integer_stage::wide_insphere` 17,296 → `integer_stage::mul_limbs` 64, and the red zone 128; together 53,704
- `gcc-15/linux-x86-64/baseline`, below `shewchuk_insphere`: `shewchuk_insphere` 64 → `insphere_after_filter` 64 → `insphereadapt` 33,072 → `insphere_wide_tier` 16 → `integer_stage::insphere` 640 → `integer_stage::insphere` 1,312 → `integer_stage::beyond_tier_3_insphere` 8 → `integer_stage::wide_insphere` 8 → `integer_stage::Tier<33>::insphere` 17,488 → `integer_stage::mul_limbs` 56, and the red zone 128; together 52,856
- `clang-21/linux-x86-64/avx2+fma`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 64 → `insphere_after_filter` 64 → `insphereadapt` 33,200 → `insphere_wide_tier` 16 → `integer_stage::insphere` 720 → `integer_stage::insphere` 2,304 → `integer_stage::beyond_tier_3_insphere` 8 → `integer_stage::wide_insphere` 17,312 → `integer_stage::mul_limbs` 80, and the red zone 128; together 53,912
- `gcc-15/linux-x86-64/avx2+fma`, below `shewchuk_insphere`: `shewchuk_insphere` 64 → `insphere_after_filter` 64 → `insphereadapt` 33,128 → `insphere_wide_tier` 16 → `integer_stage::insphere` 640 → `integer_stage::insphere` 1,312 → `integer_stage::beyond_tier_3_insphere` 8 → `integer_stage::wide_insphere` 8 → `integer_stage::Tier<33>::insphere` 17,504 → `integer_stage::mul_limbs` 56, and the red zone 128; together 52,928
- `apple-clang-21/darwin-arm64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 32 → `insphere_after_filter` 80 → `insphereadapt` 33,152 → `insphere_wide_tier` 16 → `integer_stage::insphere` 544 → `integer_stage::insphere` 2,080 → `integer_stage::beyond_tier_3_insphere` 0 → `integer_stage::wide_insphere` 17,296 → `integer_stage::mul_limbs` 64; together 53,280
- `msvc-19.52/windows-x86-64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 64 → `shewchuk_insphere` 432 → `insphere_after_filter` 96 → `insphereadapt` 26,192 → `insphere_wide_tier` 64 → `insphere` 672 → `insphere` 608 → `beyond_tier_3_insphere` 8 → `wide_insphere` 8 → `insphere` 19,008 → `mul_limbs` 112; together 47,264
- `msvc-19.52/windows-x86-64/avx2`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 64 → `shewchuk_insphere` 496 → `insphere_after_filter` 96 → `insphereadapt` 26,128 → `insphere_wide_tier` 64 → `insphere` 672 → `insphere` 608 → `beyond_tier_3_insphere` 8 → `wide_insphere` 8 → `insphere` 19,040 → `mul_limbs` 112; together 47,296
- `msvc-19.52/windows-x86-64/baseline+fp-strict`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 64 → `shewchuk_insphere` 368 → `insphere_after_filter` 96 → `insphereadapt` 26,192 → `insphere_wide_tier` 64 → `insphere` 672 → `insphere` 608 → `beyond_tier_3_insphere` 8 → `wide_insphere` 8 → `insphere` 19,008 → `mul_limbs` 112; together 47,200

A translation unit that includes only `<shewchuk/predicates.h>` is, after preprocessing, 15 lines and 827 bytes as C and 51 lines and 2,308 bytes as C++ (lines that are not empty; runs of white space counted as one space). In the global namespace it declares 9 names, the exported functions: `shewchuk_fp_environment`, `shewchuk_incircle`, `shewchuk_incircle_sign`, `shewchuk_insphere`, `shewchuk_insphere_sign`, `shewchuk_orient2d`, `shewchuk_orient2d_sign`, `shewchuk_orient3d`, `shewchuk_orient3d_sign`; as C++ also `shewchuk`. It defines 6 macros: `SHEWCHUK_FP_ROUNDING_NOT_NEAREST`, `SHEWCHUK_FP_SUBNORMALS_ARE_ZERO`, `SHEWCHUK_FP_TRAPS_ENABLED`, `SHEWCHUK_FP_UNKNOWN`, `SHEWCHUK_PREDICATES_H`, `SHEWCHUK_SIGN_NOT_FINITE`.

The archive defines 9 external functions: `shewchuk_fp_environment`, `shewchuk_incircle`, `shewchuk_incircle_sign`, `shewchuk_insphere`, `shewchuk_insphere_sign`, `shewchuk_orient2d`, `shewchuk_orient2d_sign`, `shewchuk_orient3d`, `shewchuk_orient3d_sign`.
It also defines the external object `_Avx2WmemEnabledWeakValue` in `msvc-19.52/windows-x86-64/baseline`, `msvc-19.52/windows-x86-64/avx2`, `clang-cl-22/windows-x86-64/avx2+fma`, `msvc-19.52/windows-x86-64/baseline+fp-strict`.
<!-- budgets-today:end -->

What stood out when these numbers were first recorded (3 December 2026):

- The frame of 214 KB in the entry of `shewchuk_insphere()` was there with
  every clang, on every target, and with no GCC and not with MSVC, which
  kept the exact stage out of line and set up 128 to 512 bytes. It is gone
  since the pull request of issue #89, which recorded the tables above:
  what follows the first filter is a function of its own with every
  compiler (`insphere_after_filter()`), and the entry sets up 32 bytes on
  arm64, 64 or 80 on x86-64 (with MSVC 368 to 496, where it set up 368 to
  512) and 256 or 288 on 32-bit x86. On x86-64 that frame is values of the filter that
  find no register (with clang three pairs of 16 bytes and the slot through
  which the guard reads a double, read in the assembly: there are 16 vector
  registers, where arm64 has 32); what the frames on 32-bit x86, which has
  8, consist of was not read. With GCC on x86 the same pull request moved
  one number up:
  `shewchuk_insphere_sign()` contains the filter itself now (GCC inlines
  it there, as it already did for the other three predicates: the chain
  below each `_sign` function is shorter than its own frame plus the chain
  below the function it would call) and sets up 64 bytes on x86-64 where
  it set up 16 and called a function with 128, and 272 on 32-bit x86 where
  it set up 64 and called one with 288. The chain below it is 16 bytes
  shorter on both. With GCC 13 on arm64 the same happened one pull request
  later, when the conversion of the sign-returning functions was rewritten
  without a branch (issue #107): the function contains the filter (644
  bytes more code) and sets up 32 bytes where it set up 16 and called a
  function with 32, and the chain below it is 16 bytes shorter, 213,968.
- The code for 32-bit x86 is more than twice the code for x86-64 of the
  same compiler: 438 KB with clang and 707 KB with GCC. (The integer stage
  computes with 64-bit limbs and 128-bit products, which a 32-bit target
  assembles from 32-bit operations; whether that is all of the cause was
  not examined.) Nobody decided that either.
- GCC's code for x86-64 is 318 KB where its code for arm64 is about 190 KB
  and clang's for x86-64 is 207 KB.
- MSVC keeps `insphereexact()` a function of its own with a frame of
  137 KB, where GCC and clang inline it into its caller and take 214 KB for
  the two together.

Since the pull request of issue #81 the third of these is history too: the
exact stage of 1996 of `insphere` is not in the library (nor the stages D of
`orient3d` and `incircle`; the wide tier of the integer stage decides what
they decided). The tables above are the ones that pull request recorded.
The largest frame is that of `insphereadapt()`, stages B and C of 1996, 33 KB
with GCC and clang and 26 KB with MSVC, where it was 214 KB and 137 KB; the
code is 5% to 13% smaller (Apple clang: 152,260 to 133,164 bytes); and the
note of this page that marked the 214 KB as "not an accepted budget" went
with the frame.

## What each budget is for

- **Code.** Speed is what the tiers of the integer stage are judged by, and
  each one costs code: the two widest fast tiers together are about 52 KB
  with Apple clang. A consumer links all of it. The budget makes a tier, a
  clone or a second copy of a stage a number in the pull request that adds
  it.
- **The frame an exported function sets up itself.** This is paid by every
  call, also by the calls the first filter decides, which are nearly all
  calls of a program whose points are in general position. A frame that
  spans more than a page comes with a stack probe on some platforms. The
  number says nothing about speed by itself; it says where to look.
- **The deepest chain.** The stack a caller must have. A thread with a small
  stack, a coroutine or an interrupt handler that calls `insphere` needs
  this much below the call, plus what the C library's functions take.
  Until issue #81 it came almost entirely from the exact stage of 1996 of
  `insphere` (214 KB; issue #50). Now the deepest chain below `insphere` is
  the 33 KB of its stages B and C of 1996, whose expansions are local
  arrays, with the wide tier of the integer stage counted below them: 47 KB
  to 53 KB. (The gate adds up every frame of the call graph. The adaptive
  stages end in a jump to the wide tier, so an optimized build has released
  their frame by then; an unoptimized one has not.)
- **The largest frame.** The one function to look at first when a chain is
  too deep.
- **The sixteen largest frames, by rank.** A chain is the deepest path of a
  graph, and most calls take a shallower one: the deepest path below
  `insphere` goes through its stages B and C of 1996 with their 33 KB (until
  issue #81: through the exact stage of 1996 with its 214 KB), and the
  integer stage, which decides the near-degenerate calls, is a path of about
  20 KB.
  A frame of 64 KB added to that path changes the stack such calls really
  take and no chain. It changes the second largest frame. The ranks carry no
  names, so that a function that is renamed, split or inlined moves a number
  only if a frame moved.
- **The symbols outside the library.** What the library calls there
  (`memset`, a stack probe) takes stack that no chain counts, and the
  library promises to allocate nothing. A new name in that list is a
  decision.
- **The header.** That including it stays free: no other header, no names
  besides the exported functions and the namespace `shewchuk`, no macros
  besides its own.
- **The exported symbols.** The library promises nine functions.
  `library.symbols` checks the count and the prefix where there is `nm`;
  this compares the names on every platform, MSVC included. There the
  objects also define `_Avx2WmemEnabledWeakValue`, which is not the
  library's: a header of Microsoft's C runtime defines that object in the
  translation units that include it. It is recorded with the MSVC entries,
  so that a second one would fail.

## How the numbers got here

<!-- budgets-history:begin -->
Measured with Apple clang 21.0.0 on the development machine (arm64 macOS), each revision's sources compiled with `-O3 -DNDEBUG -std=c++20 -fno-fast-math -ffp-contract=off`; bytes.

| revision | what it brought | code | largest frame | in | `orient2d`: own frame | chain | `orient3d`: own frame | chain | `incircle`: own frame | chain | `insphere`: own frame | chain |
|---|---|--:|--:|---|--:|--:|--:|--:|--:|--:|--:|--:|
| `3ca9354` (1996) | the 1996 file, all of it: the adaptive predicates, their fast, exact and slow forms, `exactinit()`, the helpers | 68,372 | 873,168 | `shewchuk_ref_insphereslow` | 0 | 544 | 0 | 4,640 | 0 | 26,128 | 80 | 214,144 |
| `3ca9354` (#55) | the library: a port of the four adaptive predicates and of nothing else | 31,052 | 213,952 | `shewchuk_insphere` | 544 | 544 | 4,720 | 4,720 | 26,256 | 26,256 | 213,952 | 213,952 |
| `a116dac` (#58) | first filters of `orient3d`, `incircle`, `insphere` as leaf code | 31,524 | 213,904 | `shewchuk_insphere` | 0 | 576 | 0 | 4,640 | 32 | 26,272 | 213,904 | 213,904 |
| `761771f` (#60) | the exact integer stage: three tiers, up to 189 bits | 77,368 | 213,952 | `shewchuk_insphere` | 0 | 816 | 0 | 4,688 | 0 | 26,320 | 213,952 | 216,800 |
| `bd678f6` (#71) | every finite input: guards, and a tier that holds any double | 134,668 | 213,952 | `shewchuk_insphere` | 0 | 6,544 | 0 | 11,040 | 0 | 26,320 | 213,952 | 241,552 |
| `30cc499` (#76) | integer tiers 4 and 5, up to 317 bits | 187,280 | 213,952 | `shewchuk_insphere` | 0 | 6,048 | 0 | 11,040 | 0 | 26,320 | 213,952 | 241,552 |
| `26a8eda` (#77) | the wide tier with as many limbs as the width needs | 156,664 | 213,952 | `shewchuk_insphere` | 0 | 4,656 | 0 | 13,104 | 0 | 26,320 | 213,952 | 244,032 |
| `d1db606` (#92) | integer stage: checked dispatch, no copies of half-written integers; with `shewchuk_fp_environment()` of #99 | 151,696 | 213,952 | `shewchuk_insphere` | 0 | 3,504 | 0 | 7,648 | 0 | 26,320 | 213,952 | 233,568 |
| `5a51fb1` (#129) | the first filter of `insphere` on pairs, and what follows it out of the entry (#115); the sign-returning functions without a branch (#114); the last revision with the stages D of 1996 of `orient3d`, `incircle` and `insphere` | 152,260 | 213,840 | `insphere_after_filter` | 0 | 3,504 | 0 | 7,648 | 0 | 26,320 | 32 | 233,312 |
| this tree | what `apple-clang-21/darwin-arm64/baseline` records above | 133,164 | 33,152 | `insphereadapt` | 0 | 3,504 | 0 | 9,024 | 0 | 15,520 | 32 | 53,264 |
<!-- budgets-history:end -->

Three things in this table would each have been a failed test on the day
they happened. The port (#55) was 31 KB, less than half of the 1996 file,
and set up the frame of the whole adaptive stage in the entry of all four
predicates. After #58 three of the four entries set up no frame, or 32
bytes; the entry of `insphere` kept its 214 KB until the pull request of
issue #89 (the row of `5a51fb1`: 32 bytes). The
integer stage
and the guards (#60, #71) brought the code to 135 KB, and tiers 4 and 5
(#76) to 187 KB, before the wide tier (#77) took 31 KB back.

The last row is the pull request of issue #81, which was decided and not
found: the stages D of 1996 of `orient3d`, `incircle` and `insphere` went,
and the wide tier of the integer stage decides what they decided. 19 KB of
code less, the largest frame from 214 KB to 33 KB, and the chain below
`insphere` from 233 KB to 53 KB. The chain below `orient3d` is the one
number that grew, from 7,648 to 9,024 bytes: the wide tier's 6.6 KB are now
counted below the 1 KB of `orient3dadapt()`, which ends in a jump to it.

## Compilers and their versions

How much of a number is the compiler's? One experiment, with the versions
the runner images of the CI offer:

<!-- budgets-versions:begin -->
From one run of a workflow on GitHub-hosted runners (run 47044773536, 3 December 2026) that built the library as it was on `main` at `f9b1dc1` in the Release configuration with every GCC and clang that the images ubuntu-24.04, ubuntu-26.04 and ubuntu-24.04-arm offer, the x86-64 builds with `-march=x86-64`; bytes.

| target | compiler | image | code | largest frame | own frame of `insphere` | chain below `orient2d` | `orient3d` | `incircle` | `insphere` |
|---|---|---|--:|--:|--:|--:|--:|--:|--:|
| `linux-arm64/baseline` | GCC 12.4.0 | ubuntu-24.04-arm | 190,316 | 213,904 | 160 | 3,616 | 8,048 | 26,064 | 214,064 |
| `linux-arm64/baseline` | GCC 13.3.0 | ubuntu-24.04-arm | 189,484 | 213,872 | 160 | 3,632 | 8,032 | 26,048 | 214,032 |
| `linux-arm64/baseline` | GCC 14.2.0 | ubuntu-24.04-arm | 193,084 | 213,840 | 160 | 3,648 | 8,016 | 26,112 | 214,000 |
| `linux-arm64/baseline` | clang 16.0.6 | ubuntu-24.04-arm | 154,212 | 213,984 | 213,984 | 3,552 | 7,616 | 26,400 | 233,648 |
| `linux-arm64/baseline` | clang 17.0.6 | ubuntu-24.04-arm | 154,644 | 213,968 | 213,968 | 3,552 | 7,760 | 26,112 | 233,984 |
| `linux-arm64/baseline` | clang 18.1.3 | ubuntu-24.04-arm | 166,600 | 214,160 | 214,160 | 3,568 | 8,016 | 26,096 | 233,840 |
| `linux-x86-64/baseline` | GCC 12.4.0 | ubuntu-24.04 | 310,657 | 213,712 | 160 | 4,704 | 10,008 | 26,168 | 213,904 |
| `linux-x86-64/baseline` | GCC 13.3.0 | ubuntu-24.04 | 310,717 | 213,712 | 160 | 4,128 | 8,712 | 26,168 | 213,920 |
| `linux-x86-64/baseline` | GCC 13.4.0 | ubuntu-26.04 | 310,973 | 213,712 | 160 | 4,128 | 8,712 | 26,168 | 213,920 |
| `linux-x86-64/baseline` | GCC 14.2.0 | ubuntu-24.04 | 301,661 | 213,760 | 160 | 4,120 | 8,656 | 26,176 | 213,960 |
| `linux-x86-64/baseline` | GCC 14.3.0 | ubuntu-26.04 | 301,725 | 213,760 | 160 | 4,120 | 8,656 | 26,176 | 213,960 |
| `linux-x86-64/baseline` | GCC 15.2.0 | ubuntu-26.04 | 317,937 | 213,744 | 128 | 4,120 | 8,672 | 26,192 | 213,912 |
| `linux-x86-64/baseline` | clang 16.0.6 | ubuntu-24.04 | 208,158 | 214,048 | 214,048 | 3,800 | 7,904 | 26,440 | 233,648 |
| `linux-x86-64/baseline` | clang 17.0.6 | ubuntu-24.04 | 208,632 | 214,032 | 214,032 | 3,784 | 8,000 | 26,440 | 233,896 |
| `linux-x86-64/baseline` | clang 18.1.3 | ubuntu-24.04 | 210,181 | 214,016 | 214,016 | 3,704 | 7,952 | 26,472 | 233,672 |
| `linux-x86-64/baseline` | clang 18.1.8 | ubuntu-26.04 | 210,181 | 214,016 | 214,016 | 3,704 | 7,952 | 26,472 | 233,672 |
| `linux-x86-64/baseline` | clang 19.1.7 | ubuntu-26.04 | 209,669 | 214,032 | 214,032 | 3,688 | 7,984 | 26,472 | 233,648 |
| `linux-x86-64/baseline` | clang 20.1.8 | ubuntu-26.04 | 206,437 | 214,080 | 214,080 | 3,752 | 7,976 | 26,440 | 233,696 |
| `linux-x86-64/baseline` | clang 21.1.8 | ubuntu-26.04 | 207,381 | 214,032 | 214,032 | 3,784 | 7,944 | 26,424 | 233,696 |

Two versions of one major release, on one target: GCC 13.3.0 and 13.4.0: code 310,717 and 310,973, every frame, each of the 16 largest by rank, and every chain the same, and the same symbols outside the library; GCC 14.2.0 and 14.3.0: code 301,661 and 301,725, every frame, each of the 16 largest by rank, and every chain the same, and the same symbols outside the library; clang 18.1.3 and 18.1.8: code 210,181 and 210,181, every frame, each of the 16 largest by rank, and every chain the same, and the same symbols outside the library. The largest difference in code is 0.08%.

The chains of this table are sums of frames, as the tool computed them when the experiment ran. The tables of today add the 128 bytes of the red zone to the chains of the x86-64 configurations outside Windows; these rows are without them. What the table is for, the difference between two versions, is the same either way.
<!-- budgets-versions:end -->

What it shows, and what the gate makes of it:

- **A new patch or minor release of the same major version**, which is what
  an image gets from one week to the next, moved the code by less than a
  tenth of a percent in the three pairs the images happen to have, and no
  frame and no chain: not one of the sixteen largest frames, and not the
  list of symbols outside the library. (Between major versions that list
  does change: clang 17 calls `memcpy` and clang 18 does not, GCC 13 calls
  `memset` on x86-64 and GCC 14 does not.) The tolerance of 2% is some
  twenty times the largest difference in code. Three
  pairs are not many, and the tolerance is deliberately not tighter: a gate
  that fails on `main` because an image was updated stops every pull
  request until someone records the numbers again.
- **Another major version** moves the code by up to 8% (clang 17 to 18 on
  arm64) and a chain by up to 13% (GCC 12 to 13 on x86-64). No tolerance that
  still means something covers that. So the major version is part of the
  configuration: an image that gets a new one has no entry, and where
  budgets are required the test fails with a message that names the entry
  of the old version and says that this is a compiler update. The entry is
  then recorded for the new version in a pull request of its own. The legs
  build on `ubuntu-latest`, `macos-latest` and `windows-latest`, so this
  happens without a commit to the repository, and until that pull request
  is merged every pull request has those legs red. That is the price of a
  gate that an image update cannot switch off.
- **MSVC** was not part of the experiment: the image has one. Its major
  version says nothing (19 since 2015), so the configuration has the minor
  version too, which is the toolset (19.44 is toolset 14.44). Every new
  toolset of the image is then a configuration without an entry, with the
  message above. How much a toolset moves the numbers is not known.
- **Another compiler** is another library: GCC's code for x86-64 is half as
  large again as clang's, and the frame `shewchuk_insphere()` set up at
  the revision of the experiment was 214 KB with every clang from 16 to 22
  and 128 to 288 bytes with every GCC. (Since the pull request of issue #89
  the two are alike there: the tables of today.)

## The most expensive call that was measured

Nothing on this page is a time, and the gate times nothing. For
orientation, from the committed results of the standard benchmark suite:

<!-- budgets-worst:begin -->
CPU cycles per call (median of the runs of the committed result files, `bench/results/library-apple-m4-*.json` and `baseline-apple-m4-*.json`): the most expensive of the standard workloads, with its name.

| predicate | Apple clang 21: library | 1996 code | GCC 16: library | 1996 code | LLVM 22: library | 1996 code |
|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | 76 (`stage_D`) | 219 (`stage_D`) | 113 (`stage_D`) | 225 (`stage_D`) | 77 (`stage_D`) | 219 (`stage_D`) |
| `orient3d` | 196 (`stage_D`) | 3,386 (`stage_D`) | 238 (`stage_D`) | 3,430 (`stage_D`) | 208 (`stage_D`) | 3,399 (`stage_D`) |
| `incircle` | 202 (`stage_D`) | 15,439 (`stage_D`) | 257 (`stage_D`) | 15,798 (`stage_D`) | 201 (`stage_D`) | 15,506 (`stage_D`) |
| `insphere` | 610 (`stage_D`) | 31,824 (`stage_D`) | 715 (`stage_D`) | 32,440 (`stage_D`) | 615 (`stage_D`) | 31,848 (`stage_D`) |
<!-- budgets-worst:end -->

These are the worst rows that were measured, not the worst possible calls.
Each is an average over the calls of one workload, and the standard
workloads hardly reach the two most expensive routes. None reaches the wide
tier of the integer stage. What stands behind an integer stage that
declined (inputs wider than 317 bits inside the floating-point domain:
stages B and C of 1996 and the wide tier behind them, for `orient2d` its
stage D) is reached only by the widest inputs of `orient2d`'s
`wide_exponents`; the opt-in `sliver` workloads of
[benchmarking.md](benchmarking.md#the-sliver) time that class, and their
results are not committed.

What bounds the time of a call is structural. Every loop of the library runs
over the limbs of an integer or over the components of an expansion; there
is no recursion (the gate checks) and no allocation. The integer stage works
with at most 33 limbs of 64 bits per coordinate difference, which hold any
finite double ([proofs/integer-stage.md](proofs/integer-stage.md), section
3), so its largest product, in `insphere`, has 165 limbs; the number of limb
operations is fixed by the predicate and the number of limbs, not by the
values. The expansions of the 1996 stages are bounded by the arrays that
hold them, which are the frames of the tables above. So a worst case exists
and is finite. It has not been measured.

## Moving a budget

A number that moves is a decision, and the diff of `tools/budgets.json` is
where a reviewer sees it. Nothing but `tools/budgets.py record` writes that
file; no build and no test does.

```sh
# the compilers of the CI, which are the entries of the file: every leg
# uploads what it measured
python3 tools/budgets.py record --run <id of a CI run of the pull request>

# a compiler at hand, from Release build directories (see below before
# committing an entry that no leg has)
python3 tools/budgets.py record build build-gcc
```

`record` rewrites the entries it has a measurement for, keeps the others and
says which, prints every number that moved, and regenerates the tables of
this page and of [building.md](building.md). It refuses a build that is not
Release, a measurement with one of the findings above, a measurement made by
another version of the tool, two legs of one configuration with different
numbers, and a measurement whose exported functions or header are not the
recorded ones. If those are meant to change, `--accept-interface` records
them as the first measurement has them, and every other measurement of the
command must agree with it. `--drop <configuration>` removes an entry, for
a compiler version that no leg has any more.

The order for a pull request that changes the library: push; the legs whose
numbers left their window fail and print the numbers; `record --run` with
that run; commit the file and the pages; say in the pull request which
numbers moved, by how much and why.

**Every entry of the file is the configuration of a CI leg**, so every entry
is held on every pull request and `record --run` rewrites all of them. A
developer can record an entry for another compiler (`record <build
directory>`) to have the gate at hand, but an entry that no leg has is only
as current as its last recording, and the first change of the library whose
author does not have that compiler leaves it wrong: with it committed, the
test would fail on `main` for whoever has that compiler. `record` says so
when numbers moved and it kept an entry it had no measurement for. The
numbers of GCC 16 and LLVM 22 on the development machine were recorded in
the first version of this page and were removed for that reason; there the
test reports itself as skipped and prints its numbers.

A note in the file (`notes`) marks a recorded number that is not an accepted
budget, as one did for the 214 KB of the exact stage of `insphere` (issue
#50) until the pull request of issue #81 removed that stage; the file has
no note at present.
`budgets.report` fails when a note applies to no recorded number any more,
so the pull request that removes the frame removes the note. That is how
the note on the 214 KB that `shewchuk_insphere()` itself set up with clang
went: the pull request of issue #89 recorded 32 to 288 bytes there, and
`record` then said that the note has to go; and how the note on the exact
stage went with issue #81. A note is printed where the
number it belongs to is recorded, not where a build happens to measure such
a number.

`budgets.report` also fails when the committed benchmark results change,
because [the table of the most expensive calls](#the-most-expensive-call-that-was-measured)
is made from `bench/results`: a pull request that commits new measurements
runs `python3 tools/budgets.py report` as it runs `tools/readme_chart.py`.

## What the gate does not see

- **What a call really takes.** A chain is a bound over the graph, counted
  as if every frame of it stayed on the stack. `library.small_stack`
  ([testing.md](testing.md)) makes the deepest calls of every predicate on a
  thread whose stack is 96 KiB, 1.78 times the largest chain recorded here
  (55,236 bytes, below `shewchuk_insphere_sign()` with clang 21 for 32-bit
  x86; 128 KiB where the C library gives a thread no less, as glibc does for
  arm64), and where it can it measures what they write to: 33 KB with Apple
  clang
  on arm64, where the chain below `shewchuk_insphere()` is 53 KB (the
  adaptive stages end in a jump to the wide tier, so the two largest frames
  of the chain are never on the stack together). That is one measurement of
  eight calls, not a bound, and it is not compared with a recorded number.
- **Another optimization level, other flags, another compiler.** Only the
  Release configuration of the compilers with an entry. A consumer who adds
  `-fPIC`, `-flto` or `-march=native` gets other numbers, and the gate fails
  on such a build with its flags named.
- **Link-time changes.** The numbers are those of the archive. A linker that
  drops unused functions or folds identical ones gives a program less code
  than the archive has.
- **A change inside the tolerance**, and a number that creeps by less than
  the tolerance from one recording to the next. Only the diff of the file
  shows the second.
- **A frame smaller than the sixteenth largest that is on no deepest
  chain.** The sixteenth is between 768 and 1,824 bytes in the
  configurations of today.
- **A number edited by hand together with its floor and its budget.** The
  file does not say who wrote it. The leg of that configuration fails if the
  measured number is outside the edited window, and the diff shows the
  edit; nothing else does.
- **Calls through a register with MSVC**, as said above, and the frames of
  the C library's functions everywhere.
- **The red zone as it is used.** A chain on x86-64 has the 128 bytes the
  ABI allows, whether a function uses 4 of them or all.
- **Time.** Not the time of a call and not the time to compile. Issue #24
  also asks for the worst-case latency of each predicate: it is not here.
  [What was measured](#the-most-expensive-call-that-was-measured) is the
  most expensive workload of the standard suite, which is not the worst
  case, and the worst case has not been timed.
