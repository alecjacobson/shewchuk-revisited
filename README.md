# shewchuk-revisited

Revisiting Jonathan Shewchuk's
[robust geometric predicates](https://www.cs.cmu.edu/~quake/robust.html)
(`orient2d`, `orient3d`, `incircle`, `insphere`) with modern C++: faster, and
still exact.

## Installation and use

This is version 1.0.0; [docs/release-notes.md](docs/release-notes.md) says
what the release is, and what was open when it was made.

Building the library needs CMake 3.20 or newer and a C++20 compiler. The code
that calls it needs less: C99 or C++11, or any later standard of either. Add
the repository as a subdirectory, or fetch it:

```cmake
include(FetchContent)
FetchContent_Declare(shewchuk_revisited
  GIT_REPOSITORY https://github.com/alecjacobson/shewchuk-revisited.git
  GIT_TAG v1.0.0)
FetchContent_MakeAvailable(shewchuk_revisited)  # or: add_subdirectory(shewchuk-revisited)

target_link_libraries(my_target PRIVATE shewchuk::predicates)
```

Or build it once, install it, and find the package from any other project:

```sh
cmake -S shewchuk-revisited -B build -DSHEWCHUK_BUILD_TESTS=OFF
cmake --build build
cmake --install build --prefix <prefix>
```

```cmake
find_package(shewchuk_revisited 1.0 CONFIG REQUIRED)  # with -DCMAKE_PREFIX_PATH=<prefix>
target_link_libraries(my_target PRIVATE shewchuk::predicates)
```

The installed library is compiled by the project's own files, and a project
that finds the package compiles nothing of it: it is out of reach of that
project's flags ([docs/building.md](docs/building.md#the-installed-package)).
That request is answered by this version and by every later one of the same
major version ([docs/building.md](docs/building.md#the-version)).

```cpp
#include <shewchuk/predicates.h>
#include <cstdio>

int main() {
  const double a[2] = {0.0, 0.0}, b[2] = {1.0, 0.0}, c[2] = {0.5, 1e-30};
  // > 0: counterclockwise, < 0: clockwise, == 0: exactly collinear.
  const double side = shewchuk::orient2d(a, b, c);
  std::printf("%s\n", side > 0 ? "left" : side < 0 ? "right" : "collinear");
}
```

The header declares `orient2d`, `orient3d`, `incircle` and `insphere`, as
`shewchuk::name` in C++ and `shewchuk_name` in C. Only the sign of the result
is exact. It is exact for every finite input, whatever the magnitudes of the
coordinates (the 1996 code silently returns wrong signs when an intermediate
overflows or underflows), provided the caller has not changed the rounding
mode or enabled flush-to-zero (`shewchuk::fp_environment()`,
`shewchuk_fp_environment()` in C, returns 0 only if that is so for the
calling thread); a NaN or infinite coordinate gives NaN.
`shewchuk::orient2d_sign` etc. (`shewchuk_orient2d_sign` in C) return the sign
as an `int`: -1, 0 or +1, and `SHEWCHUK_SIGN_NOT_FINITE` for a NaN or infinite
coordinate. There is no initialization call and no global state. Code written
for the 1996 `predicates.c` can include `<shewchuk/predicates_1996.h>` to get
the original names (`exactinit()` does nothing).

The library must be built by its own CMake files: they compile it with the
floating-point flags that exactness depends on (no contraction into fused
multiply-add, no fast-math), and copying the source into a build with other
flags can silently give wrong signs. Your own code can use any flags,
including link-time optimization. Flags and include directories that your
project gives to every target, the library's among them (`CMAKE_CXX_FLAGS`, a
toolchain file, `add_compile_options()` or `include_directories()` above the
library), are another matter: the build takes back or refuses what they would
do to the library's arithmetic, and what it cannot is listed in
[docs/building.md](docs/building.md#a-consumers-flags-in-front-of-the-projects-options).
Tested in CI: GCC and clang on Linux
(x86-64, 32-bit x86 with SSE2, arm64), Apple clang on macOS (arm64), MSVC and
clang-cl on Windows (x86-64); also GCC for big-endian s390x and for 32-bit Arm
under an emulator, and Emscripten for wasm32 under Node.js. Which builds are
supported, refused and unsupported is listed in
[docs/building.md](docs/building.md#supported-refused-and-unsupported-build-configurations).

## Performance

Against the original 1996 `predicates.c`, same compiler and optimization
level, on an Apple M4. "Near-degenerate" inputs are almost collinear,
coplanar, cocircular or cospherical points, where the original falls back to
its slow exact stages; "hardest cases" need its last stage.

<p>
<picture>
  <source media="(prefers-color-scheme: dark) and (min-width: 1100px)" srcset="docs/img/performance-dark.svg" width="872">
  <source media="(prefers-color-scheme: light) and (min-width: 1100px)" srcset="docs/img/performance-light.svg" width="872">
  <source media="(prefers-color-scheme: dark)" srcset="docs/img/performance-narrow-dark.svg" width="332">
  <source media="(prefers-color-scheme: light)" srcset="docs/img/performance-narrow-light.svg" width="332">
  <img src="docs/img/performance-light.svg" width="872"
       alt="Bar chart: how many times faster this library is than the 1996 code, per predicate, workload and compiler. The numbers are tabulated in docs/benchmarking.md.">
</picture>
</p>

Against other exact implementations (CGAL 6.2.1 `EPICK`, Geogram PCK,
Indirect_Predicates, GeometricPredicates), measured the same way
([docs/comparators.md](docs/comparators.md)): this library is the fastest on
mixtures of random and near-degenerate points and on the hardest cases, by 6x
to 10x on the hardest `orient3d`, `incircle` and `insphere` inputs. It is not
the fastest everywhere. On random points GeometricPredicates' `incircle` is
about 2% faster with Apple clang, and Indirect_Predicates' `orient2d` about
2%. When coordinates span very different magnitudes Indirect_Predicates'
`orient2d` is about 1.4x faster, and a comparator's `orient2d` is up to 1.2x
faster on exactly degenerate inputs and on inputs that the 1996 code decides
in its stages B, Bx or C. [docs/comparators.md](docs/comparators.md#speed)
lists the 17 rows on which a comparator is more than 2% ahead.

Both implementations return the exact sign on every input tested inside the
1996 code's exponent range (over 15 million cases checked against exact
arithmetic); outside it only this library does. The numbers are medians over
10 fresh processes; the chart is regenerated from
[`bench/results`](bench/results) by `tools/readme_chart.py`, and the same
numbers as a table, the method, every workload and a third compiler are in
[docs/benchmarking.md](docs/benchmarking.md). On x86-64, measured on
GitHub-hosted runners (GCC 15 on 7 runners with 5 processor models; clang 21
on 7 runners with 5 processor models), the library was faster than the 1996
code on all four workloads of the chart for every predicate on every runner,
by about 1.2x (`orient2d`, 60% near-degenerate) to about 70x (`incircle`,
hardest cases) depending on predicate, workload, compiler and processor
([docs/benchmarking.md](docs/benchmarking.md#x86-64)).
