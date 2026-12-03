# Budgets

What the library costs besides time, and the gate that keeps those costs from
moving unnoticed.

## The numbers of today

<!-- budgets-today:begin -->
Code, in bytes of the executable sections, and the largest frame of any function:

| configuration | recorded with | `predicates` | `fp_environment` | together | largest frame | in | called outside the library |
|---|---|--:|--:|--:|--:|---|---|
| `apple-clang-21/darwin-arm64/baseline` | Apple clang 21.0.0 | 151,620 | 76 | 151,696 | 213,952 [#50] | `shewchuk_insphere` | `__chkstk_darwin`, `__stack_chk_fail`, `__stack_chk_guard`, `bzero` |
| `clang-22/darwin-arm64/baseline` | clang 22.1.5 | 151,192 | 72 | 151,264 | 213,952 [#50] | `shewchuk_insphere` | `__stack_chk_fail`, `__stack_chk_guard`, `bzero` |
| `gcc-16/darwin-arm64/baseline` | GCC 16.2.0 | 191,416 | 68 | 191,484 | 213,840 [#50] | `insphereadapt` | `memset` |

The frame each exported function sets up itself, in bytes: what every call pays, whatever decides it.

| configuration | `fp_environment` | `incircle` | `incircle_sign` | `insphere` | `insphere_sign` | `orient2d` | `orient2d_sign` | `orient3d` | `orient3d_sign` |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `apple-clang-21/darwin-arm64/baseline` | 0 | 0 | 16 | 213,952 [#89] | 16 | 0 | 16 | 0 | 16 |
| `clang-22/darwin-arm64/baseline` | 0 | 0 | 16 | 213,952 [#89] | 16 | 0 | 16 | 0 | 16 |
| `gcc-16/darwin-arm64/baseline` | 0 | 0 | 16 | 176 | 16 | 0 | 16 | 0 | 16 |

The deepest chain of frames below each exported function, its own frame included, in bytes: an upper bound on the stack the library itself needs for a call.

| configuration | `fp_environment` | `incircle` | `incircle_sign` | `insphere` | `insphere_sign` | `orient2d` | `orient2d_sign` | `orient3d` | `orient3d_sign` |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `apple-clang-21/darwin-arm64/baseline` | 0 | 26,320 | 26,336 | 233,568 | 233,584 | 3,504 | 3,520 | 7,648 | 7,664 |
| `clang-22/darwin-arm64/baseline` | 0 | 26,384 | 26,400 | 233,568 | 233,584 | 3,504 | 3,520 | 7,648 | 7,664 |
| `gcc-16/darwin-arm64/baseline` | 0 | 26,096 | 26,112 | 214,016 | 214,032 | 3,584 | 3,600 | 8,000 | 8,016 |

- **[#89]** Not an accepted budget: the state of today, recorded so that it is seen and cannot grow unnoticed. With clang the exact stage of 1996 is inlined into shewchuk_insphere(), which therefore sets up this frame on every call, also on the calls its first filter decides. Issue #89 puts that stage out of line; the pull request that does it records the new number and removes this note.
- **[#50]** The frame of the exact stage of insphere as the 1996 code has it (its expansions are local arrays). Recorded as the state of today: issue #50 is about these frames, and the experiment of issue #81 would delete the stage.

The deepest chain of each configuration, frame by frame:

- `apple-clang-21/darwin-arm64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 213,952 → `insphere_guard_failed` 32 → `integer_stage::insphere` 144 → `integer_stage::insphere` 2,080 → `integer_stage::beyond_tier_3_insphere` 0 → `integer_stage::wide_insphere` 17,296 → `integer_stage::mul_limbs` 64; together 233,584
- `clang-22/darwin-arm64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 213,952 → `insphere_guard_failed` 32 → `integer_stage::insphere` 144 → `integer_stage::insphere` 2,096 → `integer_stage::beyond_tier_3_insphere` 0 → `integer_stage::wide_insphere` 17,280 → `integer_stage::mul_limbs` 64; together 233,584
- `gcc-16/darwin-arm64/baseline`, below `shewchuk_insphere_sign`: `shewchuk_insphere_sign` 16 → `shewchuk_insphere` 176 → `insphereadapt` 213,840 → `scale_expansion_zeroelim` 0; together 214,032

A translation unit that includes only `<shewchuk/predicates.h>` is, after preprocessing, 15 lines and 827 bytes as C and 51 lines and 2,308 bytes as C++ (lines that are not empty; runs of white space counted as one space). In the global namespace it declares 9 names, the exported functions: `shewchuk_fp_environment`, `shewchuk_incircle`, `shewchuk_incircle_sign`, `shewchuk_insphere`, `shewchuk_insphere_sign`, `shewchuk_orient2d`, `shewchuk_orient2d_sign`, `shewchuk_orient3d`, `shewchuk_orient3d_sign`; as C++ also `shewchuk`. It defines 6 macros: `SHEWCHUK_FP_ROUNDING_NOT_NEAREST`, `SHEWCHUK_FP_SUBNORMALS_ARE_ZERO`, `SHEWCHUK_FP_TRAPS_ENABLED`, `SHEWCHUK_FP_UNKNOWN`, `SHEWCHUK_PREDICATES_H`, `SHEWCHUK_SIGN_NOT_FINITE`.

The archive defines 9 external symbols, all of them functions: `shewchuk_fp_environment`, `shewchuk_incircle`, `shewchuk_incircle_sign`, `shewchuk_insphere`, `shewchuk_insphere_sign`, `shewchuk_orient2d`, `shewchuk_orient2d_sign`, `shewchuk_orient3d`, `shewchuk_orient3d_sign`.
<!-- budgets-today:end -->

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
| this tree | what `apple-clang-21/darwin-arm64/baseline` records above | 151,696 | 213,952 | `shewchuk_insphere` | 0 | 3,504 | 0 | 7,648 | 0 | 26,320 | 213,952 | 233,568 |
<!-- budgets-history:end -->

## The most expensive call that was measured

<!-- budgets-worst:begin -->
CPU cycles per call (median of the runs of the committed result files, `bench/results/library-apple-m4-*.json` and `baseline-apple-m4-*.json`): the most expensive of the standard workloads, with its name.

| predicate | Apple clang 21: library | 1996 code | GCC 16: library | 1996 code | LLVM 22: library | 1996 code |
|---|--:|--:|--:|--:|--:|--:|
| `orient2d` | 76 (`stage_D`) | 219 (`stage_D`) | 112 (`stage_D`) | 225 (`stage_D`) | 77 (`stage_D`) | 219 (`stage_D`) |
| `orient3d` | 204 (`stage_D`) | 3,396 (`stage_D`) | 239 (`stage_D`) | 3,421 (`stage_D`) | 204 (`stage_D`) | 3,403 (`stage_D`) |
| `incircle` | 201 (`stage_D`) | 15,437 (`stage_D`) | 257 (`stage_D`) | 15,749 (`stage_D`) | 202 (`stage_D`) | 15,404 (`stage_D`) |
| `insphere` | 630 (`stage_D`) | 31,697 (`stage_D`) | 722 (`stage_D`) | 32,409 (`stage_D`) | 632 (`stage_D`) | 31,759 (`stage_D`) |
<!-- budgets-worst:end -->
