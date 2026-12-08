# Exactness test suite. See docs/testing.md.

# --- Stage-instrumented reference (generated at build time, never checked in)
set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(staged_source "${generated_dir}/predicates_staged.c")
add_custom_command(
  OUTPUT "${staged_source}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${generated_dir}"
  COMMAND instrument_stages "${SHEWCHUK_REFERENCE_DIR}/predicates.c" "${staged_source}"
  DEPENDS instrument_stages "${SHEWCHUK_REFERENCE_DIR}/predicates.c"
  COMMENT "Generating the stage-instrumented copy of predicates.c"
  VERBATIM)
add_custom_target(shewchuk_staged_source DEPENDS "${staged_source}")

shewchuk_add_reference(shewchuk_ref_staged shewchuk_staged_ "${generated_dir}")
target_compile_definitions(shewchuk_ref_staged PRIVATE SHEWCHUK_REF_STAGED)
target_link_libraries(shewchuk_ref_staged PRIVATE shewchuk_strict_fp)
add_dependencies(shewchuk_ref_staged shewchuk_staged_source)

# --- Negative control: the pristine file with cross-statement contraction
# This is what plain `gcc -O2` does in GNU mode and what `clang
# -ffp-contract=fast` does. It returns wrong signs, and the suite must notice.
# -O2 is forced because the miscompilation depends on the optimization level
# (clang happens to produce correct code at -O0 and -O3).
# The architecture being compiled for. In a macOS cross build (universal or
# Rosetta) CMAKE_SYSTEM_PROCESSOR is the host's.
set(target_arch "${CMAKE_SYSTEM_PROCESSOR}")
if(CMAKE_OSX_ARCHITECTURES)
  set(target_arch "${CMAKE_OSX_ARCHITECTURES}")
endif()
set(contracted_flags "")
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
  if(target_arch MATCHES "^(aarch64|arm64|ARM64)$")
    set(contracted_flags -O2 -ffp-contract=fast)
  elseif(target_arch MATCHES "^(x86_64|AMD64|amd64)$")
    # Baseline x86-64 has no fused multiply-add; enable it so that the
    # compiler has something to contract to. Checked at run time.
    # AVX2 is turned off because clang, when it may use AVX2 (for example
    # with -march=x86-64-v3 in the user's flags), contracts this file in a
    # way that changes thousands of returned values but not one sign on the
    # corpus: such a build would not be a negative control for the sign test.
    set(contracted_flags -O2 -ffp-contract=fast -mfma -mno-avx2)
  elseif(target_arch MATCHES "^(arm|armv[0-9][a-z0-9]*|s390x)$")
    # The targets of the cross legs of the CI: 32-bit Arm and s390x. As on
    # arm64, if the build's flags give the compiler a fused multiply-add to
    # contract to: s390x always has one, 32-bit Arm with VFPv4
    # (-mfpu=neon-vfpv4). Without one this build would be the strict one,
    # and no control.
    include(CheckCSourceCompiles)
    check_c_source_compiles("
#if !defined(__FP_FAST_FMA) && !defined(__ARM_FEATURE_FMA)
#error no fused multiply-add
#endif
int main(void) { return 0; }
" SHEWCHUK_TARGET_HAS_FMA)
    if(SHEWCHUK_TARGET_HAS_FMA)
      set(contracted_flags -O2 -ffp-contract=fast)
    endif()
  endif()
endif()

# --- The library's test-only build (src/test_hooks.h)
# The same source and the same flags as the shipped library, plus stage
# recording and exported expansion routines, under different symbol names.
add_library(shewchuk_predicates_hooked STATIC "${PROJECT_SOURCE_DIR}/src/predicates.cpp")
target_compile_definitions(shewchuk_predicates_hooked PRIVATE SHEWCHUK_PREDICATES_TEST_HOOKS)
target_include_directories(shewchuk_predicates_hooked PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(shewchuk_predicates_hooked PRIVATE shewchuk_strict_fp shewchuk_sanitize)

# --- Further test-only builds of the library under other symbol names
# The same source and flags as the shipped library plus the given compile
# definitions; the four predicates are exported as <prefix>orient2d etc.
function(shewchuk_add_library_variant target prefix)
  add_library(${target} STATIC "${PROJECT_SOURCE_DIR}/src/predicates.cpp")
  target_compile_definitions(${target} PRIVATE ${ARGN}
    shewchuk_orient2d=${prefix}orient2d shewchuk_orient3d=${prefix}orient3d
    shewchuk_incircle=${prefix}incircle shewchuk_insphere=${prefix}insphere
    shewchuk_orient2d_sign=${prefix}orient2d_sign shewchuk_orient3d_sign=${prefix}orient3d_sign
    shewchuk_incircle_sign=${prefix}incircle_sign shewchuk_insphere_sign=${prefix}insphere_sign)
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(${target} PRIVATE shewchuk_strict_fp shewchuk_sanitize)
endfunction()
# Without the exact integer stage in front of the stages of 1996 and without
# the guard: must return the 1996 values bit for bit wherever the 1996 code
# decides in a stage the library has, which for orient3d, incircle and
# insphere is every stage but D (there the integer stage is asked, behind
# stage C, as in the shipped library).
shewchuk_add_library_variant(shewchuk_predicates_expansion_only shewchuk_expansion_only_
  SHEWCHUK_PREDICATES_NO_INTEGER_STAGE)
# With the integer stage's portable arithmetic (the one compilers without a
# 128-bit integer and bit-counting builtins get) forced, so that it is tested
# on every platform.
shewchuk_add_library_variant(shewchuk_predicates_portable shewchuk_portable_
  SHEWCHUK_INTEGER_STAGE_PORTABLE)

# --- Support library shared by the test executables
add_library(shewchuk_test_support STATIC
  generators.cpp implementations.cpp oracle.cpp oracle_gmp.cpp
  delaunay.cpp point_sets.cpp predicate_tap.cpp)
target_include_directories(shewchuk_test_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(shewchuk_test_support PUBLIC
  shewchuk_ref shewchuk_ref_staged shewchuk_predicates shewchuk_predicates_hooked
  shewchuk_predicates_expansion_only shewchuk_predicates_portable
  shewchuk_strict_fp shewchuk_sanitize)
if(TARGET shewchuk_comparators)
  target_link_libraries(shewchuk_test_support PRIVATE shewchuk_comparators)
endif()
if(MSVC)
  target_compile_options(shewchuk_test_support PUBLIC /W3)
else()
  target_compile_options(shewchuk_test_support PUBLIC -Wall -Wextra)
endif()

if(contracted_flags)
  shewchuk_add_reference(shewchuk_ref_contracted shewchuk_contracted_)
  target_compile_options(shewchuk_ref_contracted PRIVATE ${contracted_flags})
  target_link_libraries(shewchuk_test_support PUBLIC shewchuk_ref_contracted)
  target_compile_definitions(shewchuk_test_support PRIVATE SHEWCHUK_HAVE_CONTRACTED_REFERENCE=1)
else()
  # The test is still registered and reports itself as skipped.
  message(STATUS "The contraction negative control is not available for "
    "${CMAKE_C_COMPILER_ID} on ${target_arch}: negative_control.fp_contract will be skipped")
  target_compile_definitions(shewchuk_test_support PRIVATE SHEWCHUK_HAVE_CONTRACTED_REFERENCE=0)
endif()

# --- Negative control: the pristine file with the compiler's default flags
# Plain `gcc -O2`: no floating-point flag at all. GCC's GNU dialects (the
# default, and what predicates.c needs) imply -ffp-contract=fast. Clang's
# default (-ffp-contract=on) contracts only within one expression; that changes
# returned values but has not been seen to change a sign, so there is no such
# control for clang.
set(default_flags "")
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
  if(target_arch MATCHES "^(aarch64|arm64|ARM64)$")
    set(default_flags -O2)
  elseif(target_arch MATCHES "^(x86_64|AMD64|amd64)$")
    # As above: baseline x86-64 has no fused multiply-add (-march=x86-64-v3
    # and -march=native usually do). Checked at run time.
    set(default_flags -O2 -mfma)
  elseif(SHEWCHUK_TARGET_HAS_FMA)
    # 32-bit Arm with VFPv4 and s390x, as for the contraction control above.
    set(default_flags -O2)
  endif()
endif()
if(default_flags)
  shewchuk_add_reference(shewchuk_ref_default_flags shewchuk_default_flags_)
  target_compile_options(shewchuk_ref_default_flags PRIVATE ${default_flags})
  target_link_libraries(shewchuk_test_support PUBLIC shewchuk_ref_default_flags)
  target_compile_definitions(shewchuk_test_support PRIVATE SHEWCHUK_HAVE_DEFAULT_FLAGS_REFERENCE=1)
else()
  # The test is still registered and reports itself as skipped.
  message(STATUS "The default-flags negative control is not available for "
    "${CMAKE_C_COMPILER_ID} on ${target_arch}: negative_control.default_flags will be skipped")
  target_compile_definitions(shewchuk_test_support PRIVATE SHEWCHUK_HAVE_DEFAULT_FLAGS_REFERENCE=0)
endif()

find_package(GMP)
if(GMP_FOUND)
  target_link_libraries(shewchuk_test_support PRIVATE GMP::GMP)
  target_compile_definitions(shewchuk_test_support PRIVATE SHEWCHUK_HAVE_GMP=1)
elseif(SHEWCHUK_REQUIRE_GMP)
  message(FATAL_ERROR "SHEWCHUK_REQUIRE_GMP is ON but GMP was not found")
else()
  message(STATUS "GMP not found: the oracle.gmp_crosscheck test will be skipped")
  target_compile_definitions(shewchuk_test_support PRIVATE SHEWCHUK_HAVE_GMP=0)
endif()

# --- Test executables
foreach(name test_oracle test_oracle_gmp test_stage_coverage differential
    test_constants test_expansions test_threads test_orient2d_first_test
    test_input_domain test_delaunay)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE shewchuk_test_support)
  if(MSVC)
    # insphereexact() alone needs about 180 KB of stack.
    target_link_options(${name} PRIVATE /STACK:8388608)
  endif()
endforeach()

# The integer stage on its own (src/integer_stage.h is compiled into the test),
# in each configuration of its limb arithmetic, with and without the run-time
# verification of the proof's bounds.
function(shewchuk_add_integer_stage_test target)
  add_executable(${target} test_integer_stage.cpp)
  target_link_libraries(${target} PRIVATE shewchuk_test_support)
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_compile_definitions(${target} PRIVATE SHEWCHUK_INTEGER_STAGE_TEST_HOOKS ${ARGN})
  if(MSVC)
    # It also calls the library, whose insphere needed about 180 KB of stack
    # while it had the stage D of 1996 (docs/budgets.md: what it needs now).
    target_link_options(${target} PRIVATE /STACK:8388608)
  endif()
endfunction()
shewchuk_add_integer_stage_test(test_integer_stage)
shewchuk_add_integer_stage_test(test_integer_stage_portable SHEWCHUK_INTEGER_STAGE_PORTABLE)
shewchuk_add_integer_stage_test(test_integer_stage_checked SHEWCHUK_INTEGER_STAGE_CHECKED)
shewchuk_add_integer_stage_test(test_integer_stage_checked_portable
  SHEWCHUK_INTEGER_STAGE_CHECKED SHEWCHUK_INTEGER_STAGE_PORTABLE)

find_package(Threads REQUIRED)
target_link_libraries(test_threads PRIVATE Threads::Threads)

# The public headers alone, from C++ and from C, with the default flags.
add_executable(test_api test_api.cpp)
target_link_libraries(test_api PRIVATE shewchuk::predicates shewchuk_sanitize)
add_executable(test_api_c test_api_c.c)
target_link_libraries(test_api_c PRIVATE shewchuk::predicates shewchuk_sanitize)
set_target_properties(test_api_c PROPERTIES LINKER_LANGUAGE CXX)

# --- A fast-math caller with link-time optimization (test_lto_caller.cpp)
# Two more builds of the library, each with a caller (lto_caller.cpp) compiled
# with fast-math flags, all link-time optimized and linked on a link line that
# carries the fast-math flags too:
#   exact       what a consumer gets who puts fast-math flags in
#               CMAKE_CXX_FLAGS and turns on interprocedural optimization: the
#               consumer's flags first, the project's strict flags last;
#   contracted  NEGATIVE CONTROL: the strict flags replaced by
#               -ffp-contract=fast.
# The predicates are renamed on the command line so that these builds can be
# linked next to the shipped library.
add_executable(test_lto_caller test_lto_caller.cpp)
target_link_libraries(test_lto_caller PRIVATE shewchuk_test_support)
include(CheckIPOSupported)
check_ipo_supported(RESULT lto_supported OUTPUT lto_output LANGUAGES CXX)
if(lto_supported)
  if(MSVC)
    set(fast_math_flags /fp:fast)
    set(lto_target_flags "")
  else()
    set(fast_math_flags -O3 -ffast-math)
    set(lto_target_flags "")
    if(target_arch MATCHES "^(x86_64|AMD64|amd64)$")
      # So that the compiler has an instruction to contract to. Checked at run
      # time.
      set(lto_target_flags -mfma)
      target_compile_definitions(test_lto_caller PRIVATE SHEWCHUK_LTO_CALLER_USES_FMA=1)
    endif()
    target_link_options(test_lto_caller PRIVATE ${fast_math_flags})
  endif()

  # shewchuk_add_lto_caller(<tag>): the library and its caller as two
  # link-time-optimized object libraries, added to test_lto_caller. The caller
  # is the function shewchuk_lto_caller_<tag>().
  function(shewchuk_add_lto_caller tag)
    set(library shewchuk_predicates_lto_${tag})
    set(caller shewchuk_lto_caller_${tag})
    add_library(${library} OBJECT "${PROJECT_SOURCE_DIR}/src/predicates.cpp")
    add_library(${caller} OBJECT lto_caller.cpp)
    target_compile_definitions(${caller} PRIVATE SHEWCHUK_LTO_CALLER=${caller})
    target_compile_options(${caller} PRIVATE ${fast_math_flags} ${lto_target_flags})
    foreach(target ${library} ${caller})
      foreach(predicate orient2d orient3d incircle insphere)
        target_compile_definitions(${target} PRIVATE
          shewchuk_${predicate}=shewchuk_lto_${tag}_${predicate}
          shewchuk_${predicate}_sign=shewchuk_lto_${tag}_${predicate}_sign)
      endforeach()
      target_include_directories(${target} PRIVATE
        "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src")
      set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
      target_sources(test_lto_caller PRIVATE $<TARGET_OBJECTS:${target}>)
    endforeach()
  endfunction()

  # A target's own options precede those of the interface libraries it links,
  # so the strict flags come last here, as they do in the shipped library.
  shewchuk_add_lto_caller(exact)
  target_compile_options(shewchuk_predicates_lto_exact PRIVATE
    ${fast_math_flags} ${lto_target_flags})
  target_link_libraries(shewchuk_predicates_lto_exact PRIVATE shewchuk_strict_fp)
  set_target_properties(test_lto_caller PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
  target_compile_definitions(test_lto_caller PRIVATE SHEWCHUK_HAVE_LTO_CALLER=1)

  if(contracted_flags)
    # No fast-math flags on this copy of the library: its #error guards would
    # reject them. Contraction defines no macro, so nothing rejects that.
    shewchuk_add_lto_caller(contracted)
    target_compile_options(shewchuk_predicates_lto_contracted PRIVATE ${contracted_flags})
    target_compile_definitions(test_lto_caller PRIVATE SHEWCHUK_HAVE_LTO_CALLER_CONTRACTED=1)
  endif()
else()
  # The tests are still registered and report themselves as skipped.
  message(STATUS "Link-time optimization is not available (${lto_output}): "
    "library.lto_fast_math_caller will be skipped")
endif()

# --- Tests
# Exit status 77 means "skipped", and is reported as such.
function(shewchuk_add_test name)
  add_test(NAME ${name} COMMAND ${ARGN})
  set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
  if(SHEWCHUK_SANITIZE)
    # A small quarantine keeps AddressSanitizer's memory use around 100 MB per
    # test process; with the default (256 MB) the oracle's many small
    # allocations push it past 800 MB.
    set_tests_properties(${name} PROPERTIES ENVIRONMENT
      "ASAN_OPTIONS=quarantine_size_mb=16:detect_stack_use_after_return=1:strict_string_checks=1;UBSAN_OPTIONS=print_stacktrace=1;TSAN_OPTIONS=halt_on_error=1")
  endif()
endfunction()

shewchuk_add_test(reference.sha256
  "${CMAKE_COMMAND}" "-DSUMS=${SHEWCHUK_REFERENCE_DIR}/SHA256SUMS"
  -P "${PROJECT_SOURCE_DIR}/cmake/VerifySha256.cmake")

if(CMAKE_NM AND NOT MSVC)
  shewchuk_add_test(reference.symbol_prefix
    "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}" "-DLIBRARY=$<TARGET_FILE:shewchuk_ref>"
    -DPREFIX=shewchuk_ref_ -P "${PROJECT_SOURCE_DIR}/cmake/CheckSymbolPrefix.cmake")
endif()

shewchuk_add_test(oracle.unit test_oracle)
shewchuk_add_test(oracle.gmp_crosscheck test_oracle_gmp)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  shewchuk_add_test(oracle.python_crosscheck
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/oracle_check.py"
    "$<TARGET_FILE:differential>")
else()
  message(STATUS "Python 3 not found: the oracle.python_crosscheck test is not registered")
endif()

shewchuk_add_test(stages.coverage test_stage_coverage quick)
shewchuk_add_test(differential.reference
  differential --impl reference --tier quick --check-golden)
shewchuk_add_test(differential.reference_staged
  differential --impl reference_staged --tier quick --check-golden --require-identical)
shewchuk_add_test(negative_control.fp_contract
  differential --impl reference_contracted --tier quick --check-golden --expect-mismatch)
shewchuk_add_test(negative_control.default_flags
  differential --impl reference_default_flags --tier quick --check-golden --expect-mismatch)

# --- Tests of the library (src/, include/)
shewchuk_add_test(library.constants test_constants)
shewchuk_add_test(library.expansions test_expansions)
shewchuk_add_test(library.api test_api)
shewchuk_add_test(library.api_c test_api_c)
shewchuk_add_test(library.threads test_threads)
shewchuk_add_test(library.stages test_stage_coverage quick library)
shewchuk_add_test(library.orient2d_first_test test_orient2d_first_test)
shewchuk_add_test(library.input_domain test_input_domain)
# Without the integer stage in front of them, the library's stages of 1996
# are a refactoring of the 1996 code: every value that one of them returns
# must equal the reference's, on every case of the corpus and not only on
# the wide ones that reach them in the shipped library. Where the reference
# decides in a stage the library has not (stage D of orient3d, incircle and
# insphere), the value must be exactly the sign (differential.cpp,
# stages_of_1996_value()).
shewchuk_add_test(differential.library_expansion_only
  differential --impl library_expansion_only --tier quick --check-golden --stages-of-1996)
# With it (the shipped library): zero sign mismatches, and every value is the
# one the integer-stage contract fixes (differential.cpp): the reference's
# when the first filter or a 1996 stage decides, exactly -1, 0 or +1 when the
# integer stage does. The hash of those values is recorded too, and the build
# with the portable multiplication must reproduce it.
shewchuk_add_test(differential.library
  differential --impl library --tier quick --check-golden --integer-stage)
shewchuk_add_test(differential.library_hooked
  differential --impl library_hooked --tier quick --check-golden --integer-stage)
shewchuk_add_test(differential.library_portable
  differential --impl library_portable --tier quick --check-golden --integer-stage)

# --- Comparators (third-party code, docs/comparators.md)
# Every wrapper against the exact oracle on the whole quick corpus: this is
# what shows that its argument order and sign convention were adapted
# correctly. A comparator recorded as returning wrong signs is run with
# --known-wrong: the test prints them and fails if they disappear or if any
# appears on uniform random input.
if(GMP_FOUND)
  # About 50 microseconds per insphere call: a tenth of the quick corpus.
  shewchuk_add_test(comparator.gmp_rational
    differential --impl gmp_rational --cases-per-generator 1000 --comparator)
endif()
foreach(name geogram cgal indirect)
  if(TARGET shewchuk_comparator_${name})
    shewchuk_add_test(comparator.${name}
      differential --impl ${name} --tier quick --check-golden --comparator)
  endif()
endforeach()
if(TARGET shewchuk_comparator_geometric_predicates)
  shewchuk_add_test(comparator.geometric_predicates
    differential --impl geometric_predicates --tier quick --check-golden --comparator --known-wrong)
endif()

# The Delaunay triangulators that produce the realistic call streams of the
# benchmarks (delaunay.h), validated with the exact oracle.
shewchuk_add_test(delaunay.triangulators test_delaunay quick)

# The integer stage on its own; see test_integer_stage.cpp.
shewchuk_add_test(integer_stage.unit test_integer_stage quick)
shewchuk_add_test(integer_stage.portable test_integer_stage_portable quick)
shewchuk_add_test(integer_stage.checked test_integer_stage_checked quick)
shewchuk_add_test(integer_stage.checked_portable test_integer_stage_checked_portable quick)
if(Python3_FOUND)
  # The bit widths of docs/proofs/integer-stage.md, re-derived with exact
  # integers from the expressions and compared with the header's formulas.
  shewchuk_add_test(integer_stage.widths
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/integer_stage_widths.py"
    "${PROJECT_SOURCE_DIR}/src/integer_stage.h")
endif()

# The caller's flags and link-time optimization do not reach the library's
# arithmetic; and the test notices when they do.
shewchuk_add_test(library.lto_fast_math_caller test_lto_caller exact)
shewchuk_add_test(negative_control.lto_fast_math_caller test_lto_caller contracted)

# --- The floating-point environment (test_fp_environment.cpp) ----------------
# What the predicates do when the caller has changed the rounding mode or
# enabled flush-to-zero / denormals-are-zero: one test per mode, so that a
# mode this platform cannot set is reported as skipped by itself. The integer
# stage (src/integer_stage.h) is compiled into the test, which calls it alone.
# This block depends on nothing below it.
add_executable(test_fp_environment test_fp_environment.cpp)
target_link_libraries(test_fp_environment PRIVATE shewchuk_test_support)
target_include_directories(test_fp_environment PRIVATE "${PROJECT_SOURCE_DIR}/src")
if(MSVC)
  # The reference's insphereexact() needs about 180 KB of stack, and the
  # wide tier of the library's integer stage some tens of KB.
  target_link_options(test_fp_environment PRIVATE /STACK:8388608)
endif()
foreach(mode default round_up round_down round_toward_zero flush_to_zero denormals_are_zero
    flush_to_zero_and_denormals_are_zero)
  shewchuk_add_test(library.fp_environment.${mode} test_fp_environment ${mode})
endforeach()

# --- shewchuk_fp_environment() (test_fp_environment_function.cpp) -------------
# The exported function that reports the floating-point environment of the
# calling thread, called in every environment the test can put a thread in.
# One test per environment, so that one this platform cannot set is reported
# as skipped by itself. The code that calls the function
# (fp_environment_caller.cpp) is compiled several times:
#   for test_fp_environment_function, with the flags of the tests:
#     against the shipped library;
#     against a copy of src/fp_environment.cpp built with
#       SHEWCHUK_FP_ENVIRONMENT_PORTABLE, the code of the targets whose
#       control register the library cannot read, under another symbol name;
#     as the NEGATIVE CONTROL, with a function that returns 0 in every
#       environment in place of the library's;
#     as the two NEGATIVE CONTROLS of the check that the function writes
#       nothing, with the library's function followed by a store that clears
#       the exception flags of the thread, and by one that raises them;
#   for test_fp_environment_function_fast_math, with -O3 -ffast-math (MSVC:
#     /fp:fast) and link-time optimization, against a copy of
#     src/fp_environment.cpp built with those flags and for link-time
#     optimization (the consumer's flags first, the project's strict ones
#     last), and against such a copy of the portable code, in a program
#     linked with the fast-math flags. With clang and MSVC that is what a
#     consumer with those flags and interprocedural optimization gets. With
#     GCC it is more than such a consumer gets since issue #126: the shipped
#     library, this file of it too, is not compiled for link-time
#     optimization there (shewchuk_kept_out_of_callers, src/CMakeLists.txt),
#     and these copies, which are not given that option, are. The function
#     is asked where a link can inline it, which is the stricter test. With
#     GCC and clang on Linux that link also brings start-up code that enables
#     flush-to-zero for the whole process (crtfastmath.o), which the function
#     has to report: library.fp_environment_function.fast_math_start_up.
# This block uses lto_supported, the result of check_ipo_supported() above,
# and depends on nothing below it.
find_package(Threads REQUIRED)
# (The caller includes no header of the library: it declares the function it
# calls, whose name the build may give it.)
function(shewchuk_add_fp_environment_caller target)
  add_library(${target} OBJECT fp_environment_caller.cpp)
  target_compile_definitions(${target} PRIVATE ${ARGN})
  target_link_libraries(${target} PRIVATE shewchuk_sanitize)
endfunction()
# A copy of the function, with the project's strict flags last as in the
# shipped library.
function(shewchuk_add_fp_environment_copy target)
  add_library(${target} OBJECT "${PROJECT_SOURCE_DIR}/src/fp_environment.cpp")
  target_compile_definitions(${target} PRIVATE ${ARGN})
  target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(${target} PRIVATE shewchuk_strict_fp shewchuk_sanitize)
endfunction()
function(shewchuk_add_fp_environment_test target)
  add_executable(${target} test_fp_environment_function.cpp)
  # src: fp_environment_bits.h, whose decoding of the registers the test checks.
  target_include_directories(${target} PRIVATE
    "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(${target} PRIVATE shewchuk_sanitize Threads::Threads)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W3)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
  foreach(objects ${ARGN})
    target_sources(${target} PRIVATE $<TARGET_OBJECTS:${objects}>)
  endforeach()
endfunction()

shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller)
shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller_portable
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller_portable
  SHEWCHUK_FP_ENVIRONMENT_FUNCTION=shewchuk_fp_environment_portable)
shewchuk_add_fp_environment_copy(shewchuk_fp_environment_portable
  SHEWCHUK_FP_ENVIRONMENT_PORTABLE shewchuk_fp_environment=shewchuk_fp_environment_portable)
shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller_always_default
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller_always_default
  SHEWCHUK_FP_ENVIRONMENT_CALLER_ALWAYS_DEFAULT)
shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller_clears_flags
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller_clears_flags
  SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN=shewchuk_test_clear_exception_flags)
shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller_raises_flags
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller_raises_flags
  SHEWCHUK_FP_ENVIRONMENT_CALLER_THEN=shewchuk_test_raise_exception_flags)
shewchuk_add_fp_environment_test(test_fp_environment_function
  shewchuk_fp_environment_caller shewchuk_fp_environment_caller_portable
  shewchuk_fp_environment_portable shewchuk_fp_environment_caller_always_default
  shewchuk_fp_environment_caller_clears_flags shewchuk_fp_environment_caller_raises_flags)
target_link_libraries(test_fp_environment_function PRIVATE shewchuk::predicates)

if(MSVC)
  set(fp_environment_fast_math_flags /fp:fast)
else()
  set(fp_environment_fast_math_flags -O3 -ffast-math)
endif()
string(REPLACE ";" " " fp_environment_fast_math_text "${fp_environment_fast_math_flags}")
# A target's own options precede those of the interface libraries it links,
# so the strict flags come last on the copy of the function, as they do in
# the shipped library.
set(fp_environment_fast_math_targets
  shewchuk_fp_environment_caller_fast_math shewchuk_fp_environment_fast_math
  shewchuk_fp_environment_caller_portable_fast_math shewchuk_fp_environment_portable_fast_math)
shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller_fast_math
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller)
shewchuk_add_fp_environment_copy(shewchuk_fp_environment_fast_math)
shewchuk_add_fp_environment_caller(shewchuk_fp_environment_caller_portable_fast_math
  SHEWCHUK_FP_ENVIRONMENT_CALLER=shewchuk_test_fp_environment_caller_portable
  SHEWCHUK_FP_ENVIRONMENT_FUNCTION=shewchuk_fp_environment_portable)
shewchuk_add_fp_environment_copy(shewchuk_fp_environment_portable_fast_math
  SHEWCHUK_FP_ENVIRONMENT_PORTABLE shewchuk_fp_environment=shewchuk_fp_environment_portable)
foreach(target ${fp_environment_fast_math_targets})
  target_compile_options(${target} PRIVATE ${fp_environment_fast_math_flags})
endforeach()
shewchuk_add_fp_environment_test(test_fp_environment_function_fast_math
  ${fp_environment_fast_math_targets})
target_compile_definitions(test_fp_environment_function_fast_math PRIVATE
  SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_BUILD=1
  "SHEWCHUK_FP_ENVIRONMENT_FAST_MATH_FLAGS=\"${fp_environment_fast_math_text}\"")
if(NOT MSVC)
  target_link_options(test_fp_environment_function_fast_math PRIVATE
    ${fp_environment_fast_math_flags})
endif()
if(lto_supported)
  set_target_properties(${fp_environment_fast_math_targets}
    test_fp_environment_function_fast_math PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
  target_compile_definitions(test_fp_environment_function_fast_math PRIVATE
    SHEWCHUK_FP_ENVIRONMENT_HAVE_LTO=1)
endif()

foreach(what default round_up round_down round_toward_zero flush_to_zero denormals_are_zero
    flush_to_zero_and_denormals_are_zero traps alternate_handling combined register_rounding
    threads)
  shewchuk_add_test(library.fp_environment_function.${what} test_fp_environment_function ${what})
endforeach()
shewchuk_add_test(library.fp_environment_function.portable
  test_fp_environment_function all --subject portable)
shewchuk_add_test(negative_control.fp_environment_function
  test_fp_environment_function all --subject always_default --expect-failure)
shewchuk_add_test(negative_control.fp_environment_function_clears_flags
  test_fp_environment_function all --subject clears_flags --expect-written-flags)
shewchuk_add_test(negative_control.fp_environment_function_raises_flags
  test_fp_environment_function all --subject raises_flags --expect-written-flags)
shewchuk_add_test(library.fp_environment_function.lto_fast_math_caller
  test_fp_environment_function_fast_math all --require-lto)
shewchuk_add_test(library.fp_environment_function.lto_fast_math_caller_portable
  test_fp_environment_function_fast_math all --subject portable --require-lto)
shewchuk_add_test(library.fp_environment_function.fast_math_start_up
  test_fp_environment_function_fast_math start_up)

# The shipped library exports the four predicates, each in its two forms,
# shewchuk_fp_environment(), and nothing else. (Skipped
# in sanitizer builds, whose runtime adds symbols of its own.)
if(CMAKE_NM AND NOT MSVC AND NOT SHEWCHUK_SANITIZE)
  shewchuk_add_test(library.symbols
    "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}" "-DLIBRARY=$<TARGET_FILE:shewchuk_predicates>"
    -DPREFIX=shewchuk_ -DEXPECTED_COUNT=9 -P "${PROJECT_SOURCE_DIR}/cmake/CheckSymbolPrefix.cmake")
endif()

# --- The two products by a factor of ten limbs start on a 512-byte boundary
# (src/integer_stage.h, mul_out_of_line<5, 10> and <10, 10>; clang on arm64),
# and no link can give the two loads of their loop addresses that differ in
# bit 8 and bit 9 and in no other bit: on the Apple M4 the row was slow at
# such addresses and at no others (docs/benchmarking.md, "Link placement").
# tools/check_row_alignment.py reads the symbols and the disassembly of a
# program that contains one build of the library and nothing else of the
# project.
#   library.row_alignment           the shipped library. On macOS, where that
#                                   processor is and such a function can be
#                                   measured, a pair of that kind fails the
#                                   test in every multi-limb product; on other
#                                   systems the script lists them (clang 18
#                                   for arm64 Linux has two in its 10 x 15
#                                   product);
#   negative_control.row_alignment  the same source built without the
#                                   alignment: the check must refuse both
#                                   products;
#   library.row_alignment_tool      the script on made-up symbol tables and
#                                   disassemblies, every leg, no compiler.
# The first two are registered in every build and report themselves as
# skipped, with the reason, where they cannot run: where the source does not
# align (another compiler than clang, another target than arm64), in a
# sanitizer build (other code, and a sanitizer may put data of its own in
# front of a function), and where Python, nm or an objdump is missing. In a
# coverage tree (SHEWCHUK_COVERAGE, coverage/CMakeLists.txt) the counters
# change the code of the shipped library's products (other loads, at other
# distances: LLVM 22 for arm64 macOS then has such pairs in four products),
# so the check of the shipped library is skipped there too; the control is
# not instrumented and runs. (The option is declared in a file that is read
# after this one; given on the command line it is in the cache by now.)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME library.row_alignment_tool COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/test_check_row_alignment.py")
  set_tests_properties(library.row_alignment_tool PROPERTIES TIMEOUT 120)
endif()

# Why neither test can run in this build, and why the first cannot: empty
# where they can. (No semicolon in a reason: it is one argument of a command.)
set(row_alignment_skipped "")
set(row_alignment_shipped_skipped "")
if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang"
    OR NOT target_arch MATCHES "^(aarch64|arm64|ARM64)$")
  set(row_alignment_skipped "the source aligns the two products with clang on arm64 only, \
and this build is ${CMAKE_CXX_COMPILER_ID} for ${target_arch}")
elseif(MSVC)
  set(row_alignment_skipped "clang-cl: the source aligns the two products, and the check has \
never read this toolchain's symbol tables and disassembly")
elseif(SHEWCHUK_SANITIZE)
  set(row_alignment_skipped "a sanitizer build (${SHEWCHUK_SANITIZE}): its code is not the \
library's, and a sanitizer may put data of its own in front of a function")
elseif(NOT Python3_FOUND)
  set(row_alignment_skipped "the source aligns the two products in this build, and no Python 3 \
was found to run tools/check_row_alignment.py")
elseif(NOT CMAKE_NM)
  set(row_alignment_skipped "the source aligns the two products in this build, and no nm was \
found to read their addresses")
elseif(NOT CMAKE_OBJDUMP)
  set(row_alignment_skipped "the source aligns the two products in this build, and no objdump \
was found to read their loads")
elseif(SHEWCHUK_COVERAGE)
  set(row_alignment_shipped_skipped "a coverage tree: the counters change the code of the \
shipped library's products, so their loads are not those of the library that ships")
endif()
if(NOT row_alignment_shipped_skipped)
  set(row_alignment_shipped_skipped "${row_alignment_skipped}")
endif()

# Products of the shipped library, other than the two, in which this build's
# compiler is known to put two loads of a loop 256 or 768 bytes apart (wherever
# the product lies: nothing in the source holds it there): such a pair
# fails library.row_alignment on macOS until its product is named here (the
# script's name for it, e.g. "mul_out_of_line<6, 9>"), each with the issue
# that tracks its measurement or with the measurement that showed what the
# pair costs (docs/benchmarking.md, "When library.row_alignment fails"). A
# name whose product has no such pair fails the test as well: the entry goes.
# The pair is one compiler's code, so a name is appended under a condition
# on the compiler that has it (CMAKE_CXX_COMPILER_ID, and the version if it
# takes one) wherever another clang for arm64 macOS has no such pair in that
# product: its build would fail for the name. None is known.
set(row_alignment_known_pairs "")

if(row_alignment_shipped_skipped)
  message(STATUS "library.row_alignment will be skipped: ${row_alignment_shipped_skipped}")
  add_test(NAME library.row_alignment
    COMMAND "${CMAKE_COMMAND}" -E echo "SKIPPED: ${row_alignment_shipped_skipped}")
  set_tests_properties(library.row_alignment PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
else()
  add_executable(row_alignment_program row_alignment_program.c)
  target_link_libraries(row_alignment_program PRIVATE shewchuk_predicates)
  set(row_alignment_scope "")
  if(APPLE)
    set(row_alignment_scope --every-product)
    foreach(row_alignment_known_pair IN LISTS row_alignment_known_pairs)
      list(APPEND row_alignment_scope "--known-pair=${row_alignment_known_pair}")
    endforeach()
  endif()
  shewchuk_add_test(library.row_alignment "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/check_row_alignment.py" "--nm=${CMAKE_NM}"
    "--objdump=${CMAKE_OBJDUMP}" --run ${row_alignment_scope}
    "$<TARGET_FILE:row_alignment_program>")
endif()
if(row_alignment_skipped)
  add_test(NAME negative_control.row_alignment
    COMMAND "${CMAKE_COMMAND}" -E echo "SKIPPED: ${row_alignment_skipped}")
  set_tests_properties(negative_control.row_alignment PROPERTIES
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
else()
  shewchuk_add_library_variant(shewchuk_predicates_unaligned_products shewchuk_unaligned_
    SHEWCHUK_INTEGER_STAGE_UNALIGNED_PRODUCTS)
  add_executable(row_alignment_control row_alignment_program.c)
  target_compile_definitions(row_alignment_control PRIVATE
    ROW_ALIGNMENT_PREFIX=shewchuk_unaligned_)
  target_link_libraries(row_alignment_control PRIVATE shewchuk_predicates_unaligned_products)
  shewchuk_add_test(negative_control.row_alignment "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tools/check_row_alignment.py" "--nm=${CMAKE_NM}"
    "--objdump=${CMAKE_OBJDUMP}" --run --must-fail "$<TARGET_FILE:row_alignment_control>")
endif()

# --- Budgets for code size, stack frames, the header and the exported symbols
# (tests/budgets/CMakeLists.txt; tools/budgets.py; docs/budgets.md).
add_subdirectory(budgets)

# --- shewchuk_orient2d() starts on a 64-byte boundary (test_entry_alignment.cpp;
# src/predicates.cpp, SHEWCHUK_ALIGNED_ENTRY; docs/benchmarking.md, "Link
# placement"). The test reads the addresses the function has in its own
# program, in every build of the source that the program contains:
#   library.entry_alignment      the shipped library and its three test-only
#                                builds (hooked, expansion_only, portable);
#   library.entry_alignment_lto  the copies of the library that test_lto_caller
#                                uses (above), one of them what a consumer with
#                                fast-math flags and link-time optimization
#                                gets, linked into this program by a
#                                link-time-optimized link.
# Skipped where the compiler has no attribute that aligns a function (MSVC),
# in a sanitizer build, and the second without link-time optimization.
add_executable(test_entry_alignment test_entry_alignment.cpp)
target_link_libraries(test_entry_alignment PRIVATE shewchuk_test_support)
if(SHEWCHUK_SANITIZE)
  target_compile_definitions(test_entry_alignment PRIVATE SHEWCHUK_TEST_SANITIZED=1)
endif()
if(lto_supported)
  target_sources(test_entry_alignment PRIVATE $<TARGET_OBJECTS:shewchuk_predicates_lto_exact>)
  target_compile_definitions(test_entry_alignment PRIVATE SHEWCHUK_HAVE_LTO_COPY=1)
  if(TARGET shewchuk_predicates_lto_contracted)
    target_sources(test_entry_alignment PRIVATE
      $<TARGET_OBJECTS:shewchuk_predicates_lto_contracted>)
    target_compile_definitions(test_entry_alignment PRIVATE SHEWCHUK_HAVE_LTO_COPY_CONTRACTED=1)
  endif()
  set_target_properties(test_entry_alignment PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
endif()
shewchuk_add_test(library.entry_alignment test_entry_alignment shipped)
shewchuk_add_test(library.entry_alignment_lto test_entry_alignment lto)

# No fused multiply-add in the library's object code (cmake/CheckNoFma.cmake).
set(disassembler_args "")
if(MSVC)
  get_filename_component(linker_dir "${CMAKE_LINKER}" DIRECTORY)
  find_program(SHEWCHUK_DUMPBIN dumpbin HINTS "${linker_dir}")
  if(SHEWCHUK_DUMPBIN)
    set(disassembler_args "-DDUMPBIN=${SHEWCHUK_DUMPBIN}")
  endif()
elseif(CMAKE_OBJDUMP)
  set(disassembler_args "-DOBJDUMP=${CMAKE_OBJDUMP}")
else()
  find_program(SHEWCHUK_OBJDUMP NAMES llvm-objdump objdump)
  find_program(SHEWCHUK_OTOOL otool)
  if(SHEWCHUK_OBJDUMP)
    set(disassembler_args "-DOBJDUMP=${SHEWCHUK_OBJDUMP}")
  elseif(SHEWCHUK_OTOOL)
    set(disassembler_args "-DOTOOL=${SHEWCHUK_OTOOL}")
  endif()
endif()
if(CMAKE_NM AND NOT MSVC)
  list(APPEND disassembler_args "-DNM=${CMAKE_NM}")
endif()
shewchuk_add_test(library.no_fma
  "${CMAKE_COMMAND}" "-DOBJECT=$<TARGET_OBJECTS:shewchuk_predicates>" "-DARCH=${target_arch}"
  ${disassembler_args} -P "${PROJECT_SOURCE_DIR}/cmake/CheckNoFma.cmake")
set_tests_properties(library.no_fma PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
if(contracted_flags)
  # The check must see the fused multiply-adds of the contracted reference.
  shewchuk_add_test(negative_control.no_fma
    "${CMAKE_COMMAND}" "-DOBJECT=$<TARGET_OBJECTS:shewchuk_ref_contracted>" "-DARCH=${target_arch}"
    ${disassembler_args} -DEXPECT_FMA=ON -P "${PROJECT_SOURCE_DIR}/cmake/CheckNoFma.cmake")
  set_tests_properties(negative_control.no_fma PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

# The library refuses to compile for x87 extended-precision arithmetic
# (cmake/CheckRefusesX87.cmake). Skipped where the compiler has no such mode.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
  shewchuk_add_test(library.refuses_x87
    "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=${CMAKE_CXX_FLAGS}"
    "-DROOT=${PROJECT_SOURCE_DIR}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/refuses_x87"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesX87.cmake")
  set_tests_properties(library.refuses_x87 PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

# --- Build configurations (docs/building.md) ---------------------------------
# What the build refuses, and the negative control for the part of fast-math
# that is not contraction. This block depends on nothing below it.

# The library refuses to compile under fast-math flags when the project's
# strict flags are not there to undo them (cmake/CheckRefusesFastMath.cmake).
shewchuk_add_test(library.refuses_fast_math
  "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=${CMAKE_CXX_FLAGS}"
  "-DKIND=${SHEWCHUK_FP_COMPILER_KIND}" "-DROOT=${PROJECT_SOURCE_DIR}"
  "-DSYSROOT=${CMAKE_OSX_SYSROOT}"
  -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesFastMath.cmake")
set_tests_properties(library.refuses_fast_math PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")

# A compiler whose floating-point flags the project does not know is refused
# at configure time (cmake/CheckRefusesUnknownCompiler.cmake).
shewchuk_add_test(library.refuses_unknown_compiler
  "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/refuses_unknown_compiler"
  "-DGENERATOR=${CMAKE_GENERATOR}" "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
  -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesUnknownCompiler.cmake")

# Options behind the project's own: the library refuses the ones that tell
# the compiler that no value is a NaN or an infinity, and, opt-in, a scan of
# what the whole fast-math family does there (build_flags/CMakeLists.txt). A
# block of its own, in a file of its own.
add_subdirectory(build_flags)

# Negative control: the pristine file with reassociation allowed and
# contraction off (test_negative_control_fast_math.cpp). The flags are the
# three that make up -fassociative-math, the member of the fast-math family
# that breaks the error-free transformations without a fused multiply-add;
# -O2 is forced as for the other controls. MSVC has one switch for the whole
# family, /fp:fast; contraction is taken out of it again by a pragma in
# baseline/shewchuk_ref.c. Its optimization level is the configuration's: /O2
# cannot be combined with the Debug flags, and without optimization /fp:fast
# changes nothing, so in the Debug configuration the test reports itself as
# skipped if the control is not caught.
set(reassociated_flags "")
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu")
  set(reassociated_flags
    -O2 -fassociative-math -fno-signed-zeros -fno-trapping-math -ffp-contract=off)
elseif(SHEWCHUK_FP_COMPILER_KIND STREQUAL "msvc")
  set(reassociated_flags /fp:fast)
endif()
add_executable(test_negative_control_fast_math test_negative_control_fast_math.cpp)
target_link_libraries(test_negative_control_fast_math PRIVATE shewchuk_test_support)
if(MSVC)
  target_link_options(test_negative_control_fast_math PRIVATE /STACK:8388608)
endif()
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "msvc")
  target_compile_definitions(test_negative_control_fast_math PRIVATE
    $<$<CONFIG:Debug>:SHEWCHUK_REASSOCIATED_REFERENCE_UNOPTIMIZED=1>)
endif()
if(reassociated_flags)
  shewchuk_add_reference(shewchuk_ref_reassociated shewchuk_reassociated_)
  target_compile_definitions(shewchuk_ref_reassociated PRIVATE
    SHEWCHUK_REF_NEGATIVE_CONTROL_FAST_MATH)
  target_compile_options(shewchuk_ref_reassociated PRIVATE ${reassociated_flags})
  target_link_libraries(test_negative_control_fast_math PRIVATE shewchuk_ref_reassociated)
  string(REPLACE ";" " " reassociated_flags_text "${reassociated_flags}")
  target_compile_definitions(test_negative_control_fast_math PRIVATE
    SHEWCHUK_HAVE_REASSOCIATED_REFERENCE=1
    "SHEWCHUK_REASSOCIATED_FLAGS=\"${reassociated_flags_text}\"")
else()
  # The test is still registered and reports itself as skipped.
  message(STATUS "The reassociation negative control is not available for a compiler of kind "
    "'${SHEWCHUK_FP_COMPILER_KIND}': negative_control.fast_math will be skipped")
endif()
shewchuk_add_test(negative_control.fast_math test_negative_control_fast_math)
if(reassociated_flags)
  # ... and its object code has no fused multiply-add, so that what the control
  # shows is not contraction. (With GCC and clang it is reassociation alone;
  # MSVC's /fp:fast also makes exactinit() compute another epsilon, which the
  # test prints.)
  shewchuk_add_test(negative_control.fast_math_without_fma
    "${CMAKE_COMMAND}" "-DOBJECT=$<TARGET_OBJECTS:shewchuk_ref_reassociated>"
    "-DARCH=${target_arch}" ${disassembler_args}
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckNoFma.cmake")
  set_tests_properties(negative_control.fast_math_without_fma PROPERTIES
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

# The contraction control (negative_control.fp_contract, the build with
# contracted_flags at the top of this file) with clang on arm64. clang
# contracts the 1996 file in a way that changes signs only where it tunes for
# an Apple core, which is its default on macOS. Tuned for any other core, its
# default on Linux, the contracted code returns about 100,000 other values on
# the quick corpus and not one wrong sign (clang 16, 17 and 18 at -O1, -O2
# and -O3, with and without the vectorizers; clang 18 and 21 at -O2 and -Os):
# such a build would not be a negative control for the sign test. The same
# reason as -mno-avx2 on x86-64. -mtune changes cost models only; the code
# runs on every arm64 processor.
if(TARGET shewchuk_ref_contracted AND CMAKE_C_COMPILER_ID STREQUAL "Clang"
    AND target_arch MATCHES "^(aarch64|arm64|ARM64)$")
  target_compile_options(shewchuk_ref_contracted PRIVATE -mtune=apple-m1)
endif()

# Negative control for the other half of cmake/CheckNoFma.cmake: a call to the
# C library's fma() is found in an object that makes one (fma_call.c).
add_library(shewchuk_fma_call OBJECT fma_call.c)
if(MSVC)
  target_compile_options(shewchuk_fma_call PRIVATE /Oi-)
else()
  target_compile_options(shewchuk_fma_call PRIVATE -fno-builtin)
endif()
shewchuk_add_test(negative_control.no_fma_call
  "${CMAKE_COMMAND}" "-DOBJECT=$<TARGET_OBJECTS:shewchuk_fma_call>" "-DARCH=${target_arch}"
  ${disassembler_args} -DEXPECT_FMA_CALL=ON -P "${PROJECT_SOURCE_DIR}/cmake/CheckNoFma.cmake")
set_tests_properties(negative_control.no_fma_call PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")

# Negative control for the instruction half, on the forms that a contracted
# build of the library's two-lane code would contain: an object with six
# vector fused multiply-adds and no other multiplication (fma_vector.c) must
# be counted as six. Disassemblers do not write the vector forms the way they
# write the scalar ones (fmla.2d for a Mach-O object), and the contracted
# reference of negative_control.no_fma has more than a thousand scalar ones:
# it is caught whether or not the vector ones are recognized. For MSVC, which
# has no contracted reference, this is the only control that reads dumpbin's
# disassembly.
add_library(shewchuk_fma_vector OBJECT fma_vector.c)
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu")
  # As for the other controls: the intrinsics are one instruction each at any
  # level, but only an optimizing build keeps the multiply-subtract forms.
  target_compile_options(shewchuk_fma_vector PRIVATE -O2)
endif()
shewchuk_add_test(negative_control.no_fma_vector
  "${CMAKE_COMMAND}" "-DOBJECT=$<TARGET_OBJECTS:shewchuk_fma_vector>" "-DARCH=${target_arch}"
  ${disassembler_args} -DEXPECT_FMA_COUNT=6 -P "${PROJECT_SOURCE_DIR}/cmake/CheckNoFma.cmake")
set_tests_properties(negative_control.no_fma_vector PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")

# --- Metamorphic and property tests (test_metamorphic.cpp) --------------------
# Relations between results of the predicates that hold exactly and need no
# oracle (docs/testing.md, "Relations that need no oracle"): permutations of
# the points, exact transformations of the coordinates, inputs that are zero
# by construction, one predicate against another, one interface against
# another. On the corpus and on constructed cases from the whole format
# (metamorphic_cases.cpp). The C interface is called from a C translation
# unit (metamorphic_c_interface.c). This block depends on nothing below it.
add_executable(test_metamorphic test_metamorphic.cpp metamorphic_cases.cpp
  metamorphic_c_interface.c)
target_link_libraries(test_metamorphic PRIVATE shewchuk_test_support)
if(MSVC)
  # The reference's insphereexact() alone needs about 180 KB of stack.
  target_link_options(test_metamorphic PRIVATE /STACK:8388608)
endif()
# One process per predicate, so that the four run side by side.
foreach(predicate orient2d orient3d incircle insphere)
  shewchuk_add_test(library.metamorphic.${predicate}
    test_metamorphic quick --predicate ${predicate})
endforeach()
# NEGATIVE CONTROLS: the same test with another subject in place of the
# library, on a part of the corpus.
#   naive     the determinants by the Leibniz formula in double arithmetic:
#             every relation must be violated, for every predicate;
#   1996      the pristine 1996 code on the scale relation, which takes every
#             case to the largest exponent and into the subnormal range: it
#             must be violated for every predicate;
#   negated   the library with every sign negated: the four anchors must be
#             violated and nothing else, which is the limit of what relations
#             between calls can see.
shewchuk_add_test(negative_control.metamorphic
  test_metamorphic --cases-per-generator 1000 --subject naive --expect-violations)
shewchuk_add_test(negative_control.metamorphic_scale_1996
  test_metamorphic --cases-per-generator 300 --subject reference --relation scale
  --expect-violations)
shewchuk_add_test(negative_control.metamorphic_negated
  test_metamorphic --cases-per-generator 300 --subject negated --expect-violations)
# The cases and the choices of these tests come from deterministic streams,
# and the recorded hashes of the inputs see two draws made in an order that
# C++ leaves to the compiler only when two compilers choose differently. So
# the sources are read for it (tools/check_draw_order.py): no statement of
# them makes two draws from a stream whose order the language does not fix.
# NEGATIVE CONTROL: the same check on snippets it must report, the two lines
# that stood in these sources among them, and on snippets it must not. The
# check reads text and builds nothing; without Python 3 the two tests are not
# registered.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  shewchuk_add_test(metamorphic.draw_order
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_draw_order.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/metamorphic_cases.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/metamorphic_cases.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_metamorphic.cpp")
  shewchuk_add_test(negative_control.metamorphic_draw_order
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_draw_order.py" --self-test)
else()
  message(STATUS "Python 3 not found: metamorphic.draw_order and its negative control are "
    "not registered")
endif()
if(SHEWCHUK_DEEP_TESTS)
  foreach(predicate orient2d orient3d incircle insphere)
    shewchuk_add_test(deep.library.metamorphic.${predicate}
      test_metamorphic deep --predicate ${predicate})
    set_tests_properties(deep.library.metamorphic.${predicate}
      PROPERTIES TIMEOUT 3600 LABELS deep)
  endforeach()
endif()

# --- The aggregate job of the CI workflow (tools/check_ci_all_legs.sh) --------
# all-legs, the job meant to be the one required status check, must need
# every other job of .github/workflows/ci.yml. Its first step checks that; so
# does ci.all_legs here, in every leg and on a developer's machine, before the
# aggregate job gets to run. The negative control gives the check workflows
# with a job that is not needed, in several ways of writing it, and one with
# a needed new job (cmake/CheckCiAllLegs.cmake). Where there is a POSIX shell
# and the workflow file; not on Windows, where a checkout may have other line
# endings. This block depends on nothing else in this file.
find_program(SHEWCHUK_SH sh)
set(ci_workflow "${PROJECT_SOURCE_DIR}/.github/workflows/ci.yml")
if(SHEWCHUK_SH AND NOT WIN32 AND EXISTS "${ci_workflow}")
  set(ci_all_legs_args "-DSH=${SHEWCHUK_SH}"
    "-DSCRIPT=${PROJECT_SOURCE_DIR}/tools/check_ci_all_legs.sh" "-DWORKFLOW=${ci_workflow}")
  shewchuk_add_test(ci.all_legs
    "${CMAKE_COMMAND}" ${ci_all_legs_args} -P "${PROJECT_SOURCE_DIR}/cmake/CheckCiAllLegs.cmake")
  shewchuk_add_test(negative_control.ci_all_legs
    "${CMAKE_COMMAND}" ${ci_all_legs_args} "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/ci_all_legs"
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckCiAllLegs.cmake")
endif()

# --- The fuzz target, its seed corpus and the test that replays the seeds
# (tests/fuzz/CMakeLists.txt). A block of its own, in a file of its own.
add_subdirectory(fuzz)

# --- The filters against their error bounds, and the stages of orient2d on
# every case (docs/testing.md, "The filters and their error bounds"). A block
# of its own: executables, one more test-only build of the library, tests and
# their deep tier.
#   test_filter_soundness            |estimate - determinant| <= error bound,
#                                    compared exactly, at every evaluation of
#                                    a filter; prints the headroom
#   test_orient2d_forced_stages      every stage of orient2d on every case
#   test_orient2d_stage_b_estimate   the summation order of stage B's estimate
#   search_filter_extremes           not a test: the search that produced the
#                                    constructed inputs of
#                                    tests/filter_extremes.h, which are a
#                                    fixed family of test_filter_soundness
foreach(name test_filter_soundness test_orient2d_forced_stages test_orient2d_stage_b_estimate
    search_filter_extremes)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE shewchuk_test_support)
  if(MSVC)
    target_link_options(${name} PRIVATE /STACK:8388608)
  endif()
endforeach()
shewchuk_add_test(library.filter_soundness test_filter_soundness quick)
shewchuk_add_test(library.orient2d_forced_stages test_orient2d_forced_stages quick)
shewchuk_add_test(library.orient2d_stage_b_estimate test_orient2d_stage_b_estimate)

# A short run of the search, so that the tool keeps working: from the
# skeletons for one filter, and from the rows of the table for all of them.
# It fails if a filter's claim does not hold on any input that the search
# evaluates with the exact determinant (not only on the inputs it ends
# with); negative_control.filter_extremes_search below shows that it can.
shewchuk_add_test(library.filter_extremes_search
  search_filter_extremes --filter orient2d.B --evaluations 20000 --restarts 2 --quiet)
shewchuk_add_test(library.filter_extremes_refine
  search_filter_extremes --refine --evaluations 2000 --restarts 1 --quiet)

# NEGATIVE CONTROL of the soundness check: the library's test-only build once
# more, with the leading factor of the error-bound constant of every filter
# that the test checks replaced by a smaller one, so that every bound is a
# little too small. The test is run on the constructed inputs of
# tests/filter_extremes.h and must fail for every one of the six filters
# (and for the second evaluation of orient2d's first test).
#
# The factors. A constructed input that needs the share s of its bound fails
# the check as soon as the constant is smaller than s times the true one, so
# the smallest loosening the suite detects is 1 - (the largest share among
# the filter's rows). Each factor below is the true one times a number just
# below that largest share (docs/testing.md has the shares): as close to
# the true factor as the rows detect, at the number of digits written here.
# Tried by hand: with the six factors of the last column the check fails
# for no filter, and with one factor as here and the other five from the
# last column it fails for that filter alone.
#   constant        true  here            the rows need up to       too close
#   ccwerrboundA    3     2.9999999       0.999999973 of the bound  2.99999995
#   ccwerrboundB    2     1.999999999999  1 - 1e-15                 1.9999999999999996
#   ccwerrboundC    9     7.24            0.805555504               7.25
#   o3derrboundA    7     6.99992         0.999989475               6.99993
#   iccerrboundA    10    9.97            0.997219976               9.98
#   isperrboundA    16    14.9            0.931738132               14.91
# One build for the six: a filter's rows do not depend on the constants of
# the other filters, except that a row for stage B or C of orient2d has to
# get past the first test, which these factors do not change.
#
# The symbols of the test-only build are renamed on the command line, for the
# library and for the test that is compiled against it, so that this build can
# be linked next to the real one. A symbol missing from the list is a
# duplicate-symbol error at link time.
add_library(shewchuk_predicates_hooked_loosened STATIC "${PROJECT_SOURCE_DIR}/src/predicates.cpp")
target_compile_definitions(shewchuk_predicates_hooked_loosened PRIVATE
  SHEWCHUK_PREDICATES_TEST_HOOKS)
# PUBLIC: the test prints the factors.
target_compile_definitions(shewchuk_predicates_hooked_loosened PUBLIC
  SHEWCHUK_PREDICATES_LOOSENED_BOUNDS
  SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDA=2.9999999
  SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDB=1.999999999999
  SHEWCHUK_PREDICATES_LOOSENED_CCWERRBOUNDC=7.24
  SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDA=6.99992
  SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDA=9.97
  SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDA=14.9)
foreach(symbol orient2d orient3d incircle insphere
    orient2d_sign orient3d_sign incircle_sign insphere_sign
    last_stage last_path last_integer_tier
    filters_evaluated filter_estimate filter_bound stages_certified orient2d_pass_on
    fast_expansion_sum_zeroelim scale_expansion_zeroelim estimate orient2d_stage_d
    first_filter_form)
  target_compile_definitions(shewchuk_predicates_hooked_loosened PUBLIC
    shewchuk_hooked_${symbol}=shewchuk_hooked_loosened_${symbol})
endforeach()
target_include_directories(shewchuk_predicates_hooked_loosened PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(shewchuk_predicates_hooked_loosened PRIVATE shewchuk_strict_fp shewchuk_sanitize)
add_executable(test_filter_soundness_loosened test_filter_soundness.cpp)
target_link_libraries(test_filter_soundness_loosened PRIVATE
  shewchuk_predicates_hooked_loosened shewchuk_test_support)
if(MSVC)
  target_link_options(test_filter_soundness_loosened PRIVATE /STACK:8388608)
endif()
shewchuk_add_test(negative_control.filter_soundness
  test_filter_soundness_loosened --expect-violation)

# NEGATIVE CONTROL of the two short runs of the search above: the command
# line of library.filter_extremes_refine with the search built against that
# same library. The search must report that a filter's claim is violated,
# and not only on the inputs it ends with: the control passes only if a
# violation is counted on an input that is not the last one of its search.
add_executable(search_filter_extremes_loosened search_filter_extremes.cpp)
target_link_libraries(search_filter_extremes_loosened PRIVATE
  shewchuk_predicates_hooked_loosened shewchuk_test_support)
if(MSVC)
  target_link_options(search_filter_extremes_loosened PRIVATE /STACK:8388608)
endif()
shewchuk_add_test(negative_control.filter_extremes_search
  search_filter_extremes_loosened --expect-violation --refine --evaluations 2000 --restarts 1
  --quiet)

if(SHEWCHUK_DEEP_TESTS)
  # One process per predicate: each stays within a few minutes.
  foreach(predicate orient2d orient3d incircle insphere)
    shewchuk_add_test(deep.library.filter_soundness.${predicate}
      test_filter_soundness deep --predicate ${predicate})
    set_tests_properties(deep.library.filter_soundness.${predicate}
      PROPERTIES TIMEOUT 3600 LABELS deep)
  endforeach()
  shewchuk_add_test(deep.library.orient2d_forced_stages test_orient2d_forced_stages deep)
  set_tests_properties(deep.library.orient2d_forced_stages PROPERTIES TIMEOUT 3600 LABELS deep)
endif()

if(SHEWCHUK_DEEP_TESTS)
  shewchuk_add_test(deep.library.stages test_stage_coverage deep library)
  shewchuk_add_test(deep.library.input_domain test_input_domain deep)
  shewchuk_add_test(deep.library.expansions test_expansions 60000)
  shewchuk_add_test(deep.differential.library
    differential --impl library --tier deep --check-golden --integer-stage)
  shewchuk_add_test(deep.differential.library_expansion_only
    differential --impl library_expansion_only --tier deep --check-golden --stages-of-1996)
  shewchuk_add_test(deep.differential.library_portable
    differential --impl library_portable --tier deep --check-golden --integer-stage)
  shewchuk_add_test(deep.integer_stage.checked test_integer_stage_checked deep)
  shewchuk_add_test(deep.integer_stage.checked_portable test_integer_stage_checked_portable deep)
  shewchuk_add_test(deep.delaunay.triangulators test_delaunay deep)
  set_tests_properties(deep.delaunay.triangulators PROPERTIES TIMEOUT 3600 LABELS deep)
  set_tests_properties(deep.library.stages deep.library.input_domain deep.library.expansions
    deep.differential.library
    deep.differential.library_expansion_only deep.differential.library_portable
    deep.integer_stage.checked deep.integer_stage.checked_portable
    PROPERTIES TIMEOUT 3600 LABELS deep)
  shewchuk_add_test(deep.stages.coverage test_stage_coverage deep)
  shewchuk_add_test(deep.differential.reference
    differential --impl reference --tier deep --check-golden)
  shewchuk_add_test(deep.negative_control.fp_contract
    differential --impl reference_contracted --tier deep --check-golden --expect-mismatch)
  set_tests_properties(deep.stages.coverage deep.differential.reference
    deep.negative_control.fp_contract PROPERTIES TIMEOUT 3600 LABELS deep)
endif()

# --- EXPERIMENT (issue 91): first filters in binary32 -------------------------
# bench/float_filter.h and docs/float-filter.md. Nothing here is part of the
# library. A block of its own: one executable, its tests, their negative
# controls and their deep tier.
#   float_filter.soundness.<predicate>   |estimate - determinant| <= error
#                                        bound, compared exactly, at every
#                                        evaluation of the binary32 filters, on
#                                        the corpus, over the exponent range
#                                        of binary32, on Delaunay call
#                                        streams and on inputs directed at
#                                        the terms of the bound; no certified
#                                        sign is wrong
#   float_filter.kernels                 the batch kernels return the verdicts
#                                        of the scalar filters
#   negative_control.float_filter.<c>    the same check IS failed, for every
#                                        predicate, by filters with one
#                                        constant too small
# The quick tests also compare what they compute with the committed result
# file that docs/float-filter.md is written from (--expect): every row of
# every section, and what each control catches and where. A stale file, or a
# platform that computes something else, fails them.
set(float_filter_soundness_file
  "${PROJECT_SOURCE_DIR}/bench/results/float-filter-soundness.json")
add_executable(test_float_filter test_float_filter.cpp
  "${PROJECT_SOURCE_DIR}/bench/float_filter_kernels.cpp")
target_include_directories(test_float_filter PRIVATE "${PROJECT_SOURCE_DIR}/bench")
target_link_libraries(test_float_filter PRIVATE shewchuk_test_support)
if(MSVC)
  target_link_options(test_float_filter PRIVATE /STACK:8388608)
  # fopen() is fine here.
  target_compile_definitions(test_float_filter PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
foreach(predicate orient2d orient3d incircle insphere)
  shewchuk_add_test(float_filter.soundness.${predicate}
    test_float_filter quick --predicate ${predicate}
    --expect "${float_filter_soundness_file}")
endforeach()
shewchuk_add_test(float_filter.kernels test_float_filter kernels)
foreach(control relative narrowing underflow)
  shewchuk_add_test(negative_control.float_filter.${control}
    test_float_filter quick --control ${control}
    --expect "${float_filter_soundness_file}")
endforeach()
if(SHEWCHUK_DEEP_TESTS)
  # One process per predicate: each stays within a few minutes.
  foreach(predicate orient2d orient3d incircle insphere)
    shewchuk_add_test(deep.float_filter.soundness.${predicate}
      test_float_filter deep --predicate ${predicate})
    set_tests_properties(deep.float_filter.soundness.${predicate}
      PROPERTIES TIMEOUT 3600 LABELS deep)
  endforeach()
endif()

# --- The two forms of the first filters (test_first_filter_forms.cpp) ---------
# The first filter of insphere is written on pairs of doubles and in scalar
# code (src/predicates.cpp, "The first filters on pairs"); a target gets one
# of the two. One more test-only build of the library has the OTHER form
# (where the compiler has no vector type: the two-lane source on a struct of
# two doubles), under renamed symbols, so that both are in one program on
# every platform:
#   library.first_filter_forms           the two builds return, decide and
#                                        record the same, bit for bit, on the
#                                        corpus, at every exponent of the
#                                        format, on the constructed inputs of
#                                        filter_extremes.h and on families
#                                        that give every point and every axis
#                                        a role of its own
#   negative_control.first_filter_forms  the same comparison IS failed when
#                                        the second build is given two
#                                        coordinates exchanged
# (The scalar form of the shipped library is what differential.library_portable
# runs, on every platform.) A block of its own; it depends on nothing below it.
add_library(shewchuk_predicates_hooked_other_form STATIC "${PROJECT_SOURCE_DIR}/src/predicates.cpp")
target_compile_definitions(shewchuk_predicates_hooked_other_form PRIVATE
  SHEWCHUK_PREDICATES_TEST_HOOKS SHEWCHUK_PREDICATES_OTHER_FIRST_FILTER_FORM)
# Every symbol of the test-only build: one that is missing here is a
# duplicate-symbol error at link time.
foreach(symbol orient2d orient3d incircle insphere
    orient2d_sign orient3d_sign incircle_sign insphere_sign
    last_stage last_path last_integer_tier
    filters_evaluated filter_estimate filter_bound stages_certified orient2d_pass_on
    fast_expansion_sum_zeroelim scale_expansion_zeroelim estimate orient2d_stage_d
    first_filter_form)
  target_compile_definitions(shewchuk_predicates_hooked_other_form PRIVATE
    shewchuk_hooked_${symbol}=shewchuk_hooked_other_form_${symbol})
endforeach()
target_include_directories(shewchuk_predicates_hooked_other_form PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(shewchuk_predicates_hooked_other_form PRIVATE
  shewchuk_strict_fp shewchuk_sanitize)
add_executable(test_first_filter_forms test_first_filter_forms.cpp)
target_link_libraries(test_first_filter_forms PRIVATE
  shewchuk_predicates_hooked_other_form shewchuk_test_support)
if(MSVC)
  # insphereexact() alone needs about 180 KB of stack.
  target_link_options(test_first_filter_forms PRIVATE /STACK:8388608)
endif()
shewchuk_add_test(library.first_filter_forms test_first_filter_forms quick)
shewchuk_add_test(negative_control.first_filter_forms
  test_first_filter_forms quick --expect-difference)
if(SHEWCHUK_DEEP_TESTS)
  shewchuk_add_test(deep.library.first_filter_forms test_first_filter_forms deep)
  set_tests_properties(deep.library.first_filter_forms PROPERTIES TIMEOUT 3600 LABELS deep)
endif()

# --- The conversion of a predicate's value to the int of the sign-returning
# interface: sign_of_result() of src/predicates.cpp, which is written without
# a branch (test_sign_of_result.cpp). A block of its own.
#   library.sign_of_result           the conversion returns what the contract
#                                    says for every class of double (both
#                                    zeros, subnormal numbers, infinities,
#                                    NaNs of every kind), reached through the
#                                    test-only build; and the four
#                                    shewchuk_<name>_sign() apply it
#   negative_control.sign_of_result  the same checks ARE failed by three
#                                    wrong conversions, each in exactly the
#                                    classes it is wrong for
#   deep.library.sign_of_result      a differential run: the conversion
#                                    against the chain of comparisons it
#                                    replaced, on 2^32 bit patterns and on
#                                    the values the predicates return
# That the object code has no branch is a matter of speed and is checked with
# the benchmark harness (bench/CMakeLists.txt, bench.sign_without_branch).
add_executable(test_sign_of_result test_sign_of_result.cpp)
target_link_libraries(test_sign_of_result PRIVATE shewchuk_test_support)
# The other test-only builds (shewchuk_predicates_hooked_loosened and
# shewchuk_predicates_hooked_other_form, above) have the conversion too, and
# every symbol of them needs a name of its own.
target_compile_definitions(shewchuk_predicates_hooked_loosened PUBLIC
  shewchuk_hooked_sign_of_result=shewchuk_hooked_loosened_sign_of_result)
target_compile_definitions(shewchuk_predicates_hooked_other_form PRIVATE
  shewchuk_hooked_sign_of_result=shewchuk_hooked_other_form_sign_of_result)
shewchuk_add_test(library.sign_of_result test_sign_of_result)
shewchuk_add_test(negative_control.sign_of_result test_sign_of_result controls)
if(SHEWCHUK_DEEP_TESTS)
  # 2^32 bit patterns, and the values the predicates return on more than ten
  # million cases of the corpus generators.
  shewchuk_add_test(deep.library.sign_of_result test_sign_of_result deep)
  set_tests_properties(deep.library.sign_of_result PROPERTIES TIMEOUT 3600 LABELS deep)
endif()

# With clang shewchuk_insphere_sign() starts on a multiple of 32 bytes and the
# other three sign-returning functions on a multiple of 16
# (src/predicates.cpp, SHEWCHUK_ALIGNED_INSPHERE_SIGN and
# SHEWCHUK_ALIGNED_SIGN, with the reasons). The program of
# library.entry_alignment (above) reads their addresses in the shipped
# library, in the hooked build and in the portable one; skipped with every
# other compiler and in a sanitizer build.
shewchuk_add_test(library.sign_entry_alignment test_entry_alignment sign)

# --- The order of random draws, in every test and benchmark source -----------
# The inputs of the tests and of the benchmarks come from deterministic
# streams, and a statement that makes two draws from one stream in an order
# that C++ leaves to the compiler (two arguments of one call, two operands of
# an operator) makes those inputs depend on the compiler: a failure cannot be
# reproduced with another one, and a count that a document quotes is true for
# the compiler it was counted with. tools/check_draw_order.py reads the
# sources for such statements (docs/testing.md, "The order of random draws").
# A block of its own; it builds nothing and depends on nothing above.
#   tests.draw_order                    no such statement in any C++ source of
#                                       tests/, tests/fuzz/ and bench/ (the
#                                       directories are read when the test
#                                       runs, so a new source is covered)
#   negative_control.tests_draw_order   the same check on the same sources and
#                                       two statements planted among them IS
#                                       failed: it reports those two and
#                                       nothing else
# (The check on snippets whose verdict is known, --self-test, is
# negative_control.metamorphic_draw_order, registered with the metamorphic
# tests, whose sources this test reads as well.) Without Python 3 the two
# tests are not registered.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  set(draw_order_directories "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/fuzz" "${PROJECT_SOURCE_DIR}/bench")
  shewchuk_add_test(tests.draw_order
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_draw_order.py"
    ${draw_order_directories})
  shewchuk_add_test(negative_control.tests_draw_order
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_draw_order.py" --planted
    ${draw_order_directories})
else()
  message(STATUS "Python 3 not found: tests.draw_order and its negative control are not "
    "registered")
endif()

# --- The guard of the first filter at run time (test_filter_guard.cpp) --------
# holds() and holds_for_squares() of src/filter_guard.h turn the error bound
# of a first filter into a limit for the coordinates. The static_asserts of
# the header check the constants of the guard against their derivation; they
# do not evaluate that code, and a test that calls the predicates sees a
# wrong step in it only on an input that the suite does not have
# (docs/mutation.md). The test calls the two functions directly, for every
# exponent an error bound can have and for values on both sides of the limit,
# and compares the verdict with step 2 of Theorem 1 of
# docs/proofs/input-domain.md, stated on the exponents of the doubles. A
# block of its own; it depends on nothing below it and builds no library.
#   library.filter_guard            the guard holds only where the theorem
#                                   needs it to (not below the floor, not
#                                   with a value at or beyond the limit),
#                                   and wherever the header says it does
#   negative_control.filter_guard   those checks ARE failed by five wrong
#                                   guards written in the test (the guard as
#                                   the theorem states it with a wrong floor,
#                                   a wrong power of D, or values that are
#                                   halved or doubled): each by the checks it
#                                   is wrong about, and by no other; and the
#                                   guard as the theorem states it passes.
#                                   The control does not call the header
add_executable(test_filter_guard test_filter_guard.cpp)
target_link_libraries(test_filter_guard PRIVATE shewchuk_test_support)
shewchuk_add_test(library.filter_guard test_filter_guard)
shewchuk_add_test(negative_control.filter_guard test_filter_guard --expect-violations)

# --- Stages B, Bx and C of orient3d, incircle and insphere: their records,
# every stage on every case, the capacities of their arrays, and the deepest
# calls on a small stack (docs/testing.md, "The stages of 1996 behind the
# integer stage"). A block of its own: it builds two executables and no
# library, and depends on nothing below it.
#   library.forced_stages.<predicate>  every stage of the predicate on every
#                                      case of the corpus, with the
#                                      force-stage switch of the test-only
#                                      build: it decides only with the exact
#                                      sign, its estimate is within what its
#                                      error bound allows, and what it would
#                                      decide is the comparison it recorded;
#                                      the expansion of stage B is what the
#                                      derivation of its claim says it is;
#                                      no array is written past its end;
#                                      inside the floating-point domain
#                                      constructed inputs fill the arrays as
#                                      far as two searches found inputs to
#                                      (not to their capacities), and outside
#                                      it the forced calls write every array
#                                      to its last component
#   library.small_stack                the deepest call of each predicate, in
#                                      the shipped library, on a thread whose
#                                      stack is as small as the recorded
#                                      chains of frames allow, or as small
#                                      as the C library gives a thread
# The record of the six filters is checked in the shipped flow by
# library.filter_soundness, and their loosened constants are those of
# negative_control.filter_soundness (the block of test_filter_soundness.cpp,
# above).
#
# The symbols that the test-only build has for this (src/test_hooks.h) need a
# name of their own in the other test-only builds, as every symbol of them.
foreach(symbol pass_on expansion_slots expansion_capacity expansion_length
    stage_b_length stage_b_expansion)
  target_compile_definitions(shewchuk_predicates_hooked_loosened PUBLIC
    shewchuk_hooked_${symbol}=shewchuk_hooked_loosened_${symbol})
  target_compile_definitions(shewchuk_predicates_hooked_other_form PRIVATE
    shewchuk_hooked_${symbol}=shewchuk_hooked_other_form_${symbol})
endforeach()
# The loosened build of negative_control.filter_soundness (above) has the
# constants of these six filters too. The factors are chosen as those of the
# block above are: each is the true factor times a number just below the
# largest share that a row of tests/filter_extremes.h needs of the bound.
# Those rows are of the shipped flow, where a call reaches these stages only
# if the first filter leaves it open, and need less of their bounds than the
# rows of the first filters do: the control shows for these six that the
# check can fail, and how small a constant has to be for it to. The rows
# for stage C have an estimate of stage B below 1/32 of its bound: a row
# that the stage B of this build decided would say nothing about stage C,
# and the bound of stage C has a term that this build leaves as it is,
# resulterrbound times that estimate, which is why the factors of stage C
# are a little further below the shares than the others (the bound is too
# small by less than its constant is).
#   constant        true  here    the rows need up to
#   o3derrboundB    3     1.99    0.666666667 of the bound
#   o3derrboundC    26    4.8     0.196346697
#   iccerrboundB    4     2.99    0.750000000
#   iccerrboundC    44    6.1     0.147652785
#   isperrboundB    5     2.84    0.568603458
#   isperrboundC    71    10.6    0.156013048
target_compile_definitions(shewchuk_predicates_hooked_loosened PUBLIC
  SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDB=1.99
  SHEWCHUK_PREDICATES_LOOSENED_O3DERRBOUNDC=4.8
  SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDB=2.99
  SHEWCHUK_PREDICATES_LOOSENED_ICCERRBOUNDC=6.1
  SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDB=2.84
  SHEWCHUK_PREDICATES_LOOSENED_ISPERRBOUNDC=10.6)
add_executable(test_forced_stages test_forced_stages.cpp)
target_link_libraries(test_forced_stages PRIVATE shewchuk_test_support)
foreach(predicate orient3d incircle insphere)
  shewchuk_add_test(library.forced_stages.${predicate}
    test_forced_stages quick --predicate ${predicate})
  if(SHEWCHUK_DEEP_TESTS)
    shewchuk_add_test(deep.library.forced_stages.${predicate}
      test_forced_stages deep --predicate ${predicate})
    set_tests_properties(deep.library.forced_stages.${predicate}
      PROPERTIES TIMEOUT 3600 LABELS deep)
  endif()
endforeach()

# The small stack (test_small_stack.cpp, which says where the two sizes come
# from). The tight one, 96 KiB, where tools/budgets.json records the frames
# of the build: an optimized build without sanitizers and without coverage
# counters, for x86 or arm64. 512 KiB everywhere else, and the test says so.
# Where the C library refuses a thread stack of 96 KiB (glibc for arm64: its
# smallest is 128 KiB) the test asks for the smallest that it gives, and
# prints it; docs/testing.md, "The small stack: where it runs", has the
# table.
add_executable(test_small_stack test_small_stack.cpp)
target_link_libraries(test_small_stack PRIVATE shewchuk_test_support Threads::Threads)
if(NOT SHEWCHUK_SANITIZE AND NOT SHEWCHUK_COVERAGE
    AND target_arch MATCHES "^(x86_64|AMD64|amd64|i[3-6]86|x86|aarch64|arm64|ARM64)$")
  shewchuk_add_test(library.small_stack test_small_stack
    "$<IF:$<CONFIG:Release>,98304,524288>" "$<IF:$<CONFIG:Release>,tight,loose>")
else()
  shewchuk_add_test(library.small_stack test_small_stack 524288 loose)
endif()

# --- Stage D of orient2d, and the sum that its sign rests on (issue 153;
# docs/proofs/fast-expansion-sum.md; docs/testing.md, "The sums of stage D of
# orient2d"). A block of its own: two executables and no library, and it
# depends on nothing below it.
#   library.orient2d_stage_d   the seven expansions of stage D (the operands
#                              and the results of its three sums), which the
#                              test-only build keeps, against the proof, on
#                              every case of the corpus and on two families
#                              of its own (three points near a line; two
#                              equal points and a third far away, where a
#                              wrong order of the merge shows in the sign):
#                              the operands are nonadjacent, the
#                              results have the shape (S) of the proof, every
#                              sum is exact and D is the determinant, every
#                              addition has the roundoff that the lemma of
#                              the proof allows, and the last component of D
#                              has the oracle's sign; no array is written
#                              past its end. It requires results that are not
#                              strongly nonoverlapping, which is what the
#                              paper's Theorem 13 says cannot be
#   expansions.toy_formats     the same statements in formats of 4 and of 5
#                              significand bits, where every operand of a
#                              window can be enumerated: every sum of two
#                              expansions of the shape (S), every chain of
#                              three sums as stage D has them, the
#                              error-free transformations and Two_Two_Diff,
#                              and the instance at which the bound of the
#                              proof's lemma is attained;
#                              standard library only, and nothing of the
#                              library but a port of its routine onto
#                              integers. The search finds the sums that
#                              refute Theorem 13
#   negative_control.expansions.toy_formats
#                              the same checks fail where a hypothesis is
#                              taken away: ties rounded away from zero,
#                              operands that are merely nonoverlapping,
#                              operands with runs of adjacent powers of two,
#                              one bit more in that instance
#
# The symbols that the test-only build has for the record of stage D
# (src/test_hooks.h) need a name of their own in the other test-only builds,
# as every symbol of them.
foreach(symbol stage_d_kept stage_d_length stage_d_expansion)
  target_compile_definitions(shewchuk_predicates_hooked_loosened PUBLIC
    shewchuk_hooked_${symbol}=shewchuk_hooked_loosened_${symbol})
  target_compile_definitions(shewchuk_predicates_hooked_other_form PRIVATE
    shewchuk_hooked_${symbol}=shewchuk_hooked_other_form_${symbol})
endforeach()
add_executable(test_orient2d_stage_d test_orient2d_stage_d.cpp)
target_link_libraries(test_orient2d_stage_d PRIVATE shewchuk_test_support)
shewchuk_add_test(library.orient2d_stage_d test_orient2d_stage_d quick)
# Integers only: no floating-point option of the build reaches what it
# computes. Not linked to the test support, whose libraries it does not use.
add_executable(test_expansion_sum_toy test_expansion_sum_toy.cpp)
target_include_directories(test_expansion_sum_toy PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_expansion_sum_toy PRIVATE shewchuk_sanitize)
if(MSVC)
  target_compile_options(test_expansion_sum_toy PRIVATE /W3)
else()
  target_compile_options(test_expansion_sum_toy PRIVATE -Wall -Wextra)
endif()
shewchuk_add_test(expansions.toy_formats test_expansion_sum_toy quick)
shewchuk_add_test(negative_control.expansions.toy_formats test_expansion_sum_toy controls)
if(SHEWCHUK_DEEP_TESTS)
  shewchuk_add_test(deep.library.orient2d_stage_d test_orient2d_stage_d deep)
  shewchuk_add_test(deep.expansions.toy_formats test_expansion_sum_toy deep)
  set_tests_properties(deep.library.orient2d_stage_d deep.expansions.toy_formats
    PROPERTIES TIMEOUT 3600 LABELS deep)
endif()

# --- Source coverage of the shipped library: the tree the gate measures, the
# list of what the quick tier does not execute, and the tests of the list and
# of the script (tests/coverage/CMakeLists.txt). A block of its own, in a file
# of its own.
add_subdirectory(coverage)

# --- library.lto_fast_math_caller and issue #126: the library of the "exact"
# test given the option of the shipped one, and one more caller. A block of
# its own.
#
# With GCC the project never compiles the library for link-time optimization
# (shewchuk_kept_out_of_callers, src/CMakeLists.txt). The link-time-optimized
# library of the "exact" test stands for what a consumer with fast-math flags
# and interprocedural optimization gets, so it is given that option too,
# behind its other options: with GCC it is then an ordinary object, and with
# every other compiler what it was. It is given here, by a line of this
# file: this test says what the option does to a caller's values, and
# nothing about whether the shipped target has it (library.consumer_lto, at
# the end of this file, asks that). (The library of the negative control is
# left as it is: built for link-time optimization, with contraction.)
#
# The caller: -O3 and the compiler's own floating-point options
# (lto_caller_default_flags.cpp), four functions that call the
# value-returning predicates and that the test requires the library's values
# from. With GCC that is the caller into which the first filters are copied,
# with fused multiply-adds, from a library that is compiled for link-time
# optimization: GCC's own option for contraction is "fast", and it is the
# caller's options that a copy is compiled with. Not with MSVC, whose own
# options do not contract and which has no `flatten` for a function.
if(lto_supported)
  target_link_libraries(shewchuk_predicates_lto_exact PRIVATE shewchuk_kept_out_of_callers)
endif()
if(lto_supported AND NOT MSVC)
  add_library(shewchuk_lto_caller_default_flags OBJECT lto_caller_default_flags.cpp)
  target_compile_definitions(shewchuk_lto_caller_default_flags PRIVATE
    SHEWCHUK_LTO_CALLER=shewchuk_lto_caller_default_flags)
  target_compile_options(shewchuk_lto_caller_default_flags PRIVATE -O3 ${lto_target_flags})
  foreach(predicate orient2d orient3d incircle insphere)
    target_compile_definitions(shewchuk_lto_caller_default_flags PRIVATE
      shewchuk_${predicate}=shewchuk_lto_exact_${predicate}
      shewchuk_${predicate}_sign=shewchuk_lto_exact_${predicate}_sign)
  endforeach()
  target_include_directories(shewchuk_lto_caller_default_flags PRIVATE
    "${PROJECT_SOURCE_DIR}/include")
  set_target_properties(shewchuk_lto_caller_default_flags PROPERTIES
    INTERPROCEDURAL_OPTIMIZATION ON)
  target_sources(test_lto_caller PRIVATE $<TARGET_OBJECTS:shewchuk_lto_caller_default_flags>)
  target_compile_definitions(test_lto_caller PRIVATE SHEWCHUK_HAVE_LTO_CALLER_DEFAULT_FLAGS=1)
endif()

# The parts of the scan of link-time-optimized callers that need no compiler
# (tools/lto_caller_scan.py, which the workflow "LTO caller scan" runs): what
# it reads in a disassembly, what a cell of its table says, and that the
# option it gives the library is the one src/CMakeLists.txt has.
if(Python3_FOUND)
  shewchuk_add_test(build.lto_caller_scan_unit
    "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/test_lto_caller_scan.py")
endif()

# What the SHIPPED target is made of where a consumer asks for link-time
# optimization (lto_consumer/Check.cmake). The test above reads the text of
# src/CMakeLists.txt, and library.lto_fast_math_caller a library of its own
# that the block above gives the option by a line of its own: neither asks
# CMake what the target shewchuk_predicates gets. This one does. It
# configures and builds a consumer project (lto_consumer/CMakeLists.txt:
# the library by add_subdirectory(), once with
# CMAKE_INTERPROCEDURAL_OPTIMIZATION, once with -flto in the flags and once
# with add_compile_options(-fno-lto) followed by add_compile_options(-flto))
# and requires that no object of shewchuk_predicates is compiled for link-time
# optimization there, and that the consumer's own object is. With GCC, the
# one compiler the project gives such an option; the script reads GCC's
# objects.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  shewchuk_add_test(library.consumer_lto
    "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/lto_consumer"
    "-DGENERATOR=${CMAKE_GENERATOR}" "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
    "-DC_COMPILER=${CMAKE_C_COMPILER}" "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DC_FLAGS=${CMAKE_C_FLAGS}" "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
    "-DLTO_SUPPORTED=${lto_supported}"
    -P "${PROJECT_SOURCE_DIR}/tests/lto_consumer/Check.cmake")
  set_tests_properties(library.consumer_lto PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

# --- The scripts of the CI legs, and the legs for other targets (issue 7;
# docs/testing.md, "Other targets"). A block of its own: it depends on
# nothing above but shewchuk_add_test() and, for its last test, on the
# disassembler that library.no_fma found (disassembler_args, target_arch,
# SHEWCHUK_TARGET_HAS_FMA), and it builds one object, for 32-bit Arm.
#   ci.scripts                 the scripts that the legs of
#                              .github/workflows/ci.yml run, on input whose
#                              answer is known (tools/test_ci_scripts.sh):
#                              tools/ci_show_tests.sh, which prints what the
#                              tests of the leg's one ctest run printed
#                              instead of running them again, shows a test
#                              under the verdict it had and fails where it
#                              has nothing to show; tools/ci_test_counts.sh
#                              fails unless every test that a leg names ran
#                              and passed; tools/ci_target.sh accepts what
#                              the compiler at hand says of its target and
#                              refuses what it does not. Where there is a
#                              POSIX shell; not on Windows, where the steps
#                              of the legs run the first script themselves
#   library.refuses_clang_cl   clang-cl only: the guard at the top of
#                              src/predicates.cpp refuses what it must for a
#                              Windows target (cmake/CheckRefusesClangCl.cmake):
#                              the source without the project's options, also
#                              with no option at all (clang-cl's default
#                              contracts), and a request to the compiler
#                              proper to contract, or a request to assume
#                              that no value is a NaN or an infinity or to
#                              reorder, behind the project's options; and
#                              the project's options compile, alone, behind
#                              a consumer's /fp:fast or request to contract,
#                              and in front of such a request to the driver
#   negative_control.no_fma_conditional
#                              32-bit Arm only, where the build's flags give
#                              the compiler a fused multiply-add: the check
#                              of library.no_fma counts the 18 fused
#                              multiply-adds and the 16 other
#                              multiplications of an object in which every
#                              one of them is executed under a condition
#                              (fma_conditional.c: "vfmane.f64" for
#                              "vfma.f64"; in Arm state under each of the 14
#                              conditions, in Thumb state in an IT block).
#                              The contracted 1996 file of
#                              negative_control.no_fma is caught by its
#                              unconditional ones whether or not these forms
#                              are read. Not for an older 32-bit Arm: a
#                              disassembler reads an object for it with its
#                              instruction set, which has no IT block
find_program(SHEWCHUK_SH sh)
if(SHEWCHUK_SH AND NOT WIN32)
  set(ci_scripts_compiler "")
  if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "gnu")
    # The compiler and the flags of this build: what a leg hands to
    # tools/ci_target.sh.
    separate_arguments(ci_scripts_flags NATIVE_COMMAND "${CMAKE_CXX_FLAGS}")
    set(ci_scripts_compiler "${CMAKE_CXX_COMPILER}" ${ci_scripts_flags})
  endif()
  shewchuk_add_test(ci.scripts
    "${SHEWCHUK_SH}" "${PROJECT_SOURCE_DIR}/tools/test_ci_scripts.sh" "${PROJECT_SOURCE_DIR}/tools"
    "${CMAKE_CURRENT_BINARY_DIR}/ci_scripts" ${ci_scripts_compiler})
endif()
if(SHEWCHUK_FP_COMPILER_KIND STREQUAL "clang-cl")
  shewchuk_add_test(library.refuses_clang_cl
    "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=${CMAKE_CXX_FLAGS}"
    "-DROOT=${PROJECT_SOURCE_DIR}" -P "${PROJECT_SOURCE_DIR}/cmake/CheckRefusesClangCl.cmake")
  set_tests_properties(library.refuses_clang_cl PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()
if(target_arch MATCHES "^(arm|armv[0-9][a-z0-9]*)$" AND SHEWCHUK_TARGET_HAS_FMA)
  add_library(shewchuk_fma_conditional OBJECT fma_conditional.c)
  shewchuk_add_test(negative_control.no_fma_conditional
    "${CMAKE_COMMAND}" "-DOBJECT=$<TARGET_OBJECTS:shewchuk_fma_conditional>"
    "-DARCH=${target_arch}" ${disassembler_args}
    -DEXPECT_FMA_COUNT=18 -DEXPECT_MULTIPLY_COUNT=16
    -P "${PROJECT_SOURCE_DIR}/cmake/CheckNoFma.cmake")
  set_tests_properties(negative_control.no_fma_conditional PROPERTIES
    SKIP_REGULAR_EXPRESSION "SKIPPED:")
endif()

# --- A consumer's flags do not reach the library (issue 125; docs/building.md,
# "A consumer's flags in front of the project's options"). A block of its
# own: it depends on nothing above but shewchuk_add_test(), target_arch,
# SHEWCHUK_TARGET_HAS_FMA and lto_supported.
#   library.consumer_flags   configures and builds a consumer project
#                            (consumer_flags/CMakeLists.txt: the library by
#                            add_subdirectory()) once without a flag and once
#                            per way in which a flag of the consumer got to
#                            the library's translation units. An option of
#                            the project given by the consumer too and then
#                            its opposite, which made CMake drop the
#                            project's own as a repetition
#                            (add_compile_options(-ffp-contract=off) and
#                            then -ffp-contract=fast; the same for
#                            -fno-fast-math, for the -fno-lto of GCC, for
#                            MSVC's /fp:precise and for the forms of
#                            clang-cl). And, with a clang, each contraction
#                            mode asked of the compiler proper
#                            (-Xclang -ffp-contract=fast, =on,
#                            =fast-honor-pragmas), by CMAKE_CXX_FLAGS,
#                            CMAKE_CXX_FLAGS_RELEASE, the environment
#                            variable CXXFLAGS, a toolchain file and
#                            add_compile_options(). Requires that every
#                            object of shewchuk_predicates is, byte for
#                            byte, the one of the consumer project without
#                            the flag, and that the consumer's own object is
#                            not. The same of a consumer that gives the
#                            project's options as a group of its own; and a
#                            consumer that copies the very text of the
#                            project's group is refused at configure time
#                            (consumer_flags/Check.cmake).
#                            With the compiler, the generator and the flags
#                            of this tree, two consumer projects at a time
set(consumer_flags_has_fma OFF)
if(target_arch MATCHES "^(aarch64|arm64|ARM64)$" OR SHEWCHUK_TARGET_HAS_FMA)
  set(consumer_flags_has_fma ON)
endif()
set(consumer_flags_target "")
if(CMAKE_TOOLCHAIN_FILE)
  list(APPEND consumer_flags_target "-DTOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}")
elseif(CMAKE_CROSSCOMPILING)
  list(APPEND consumer_flags_target "-DSYSTEM_NAME=${CMAKE_SYSTEM_NAME}"
    "-DSYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR}")
endif()
if(CMAKE_OSX_ARCHITECTURES)
  list(APPEND consumer_flags_target "-DOSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}")
endif()
string(REPLACE ";" " " consumer_flags_strict "${SHEWCHUK_STRICT_FP_OPTIONS}")
# The entry that the target has them as, where it is one for both languages
# (a consumer that copies it is refused).
get_target_property(consumer_flags_group shewchuk_strict_fp INTERFACE_COMPILE_OPTIONS)
if(NOT consumer_flags_group OR consumer_flags_group MATCHES "[$;]")
  set(consumer_flags_group "")
endif()
shewchuk_add_test(library.consumer_flags
  "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/consumer_flags"
  "-DGENERATOR=${CMAKE_GENERATOR}" "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
  "-DGENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
  "-DGENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
  "-DC_COMPILER=${CMAKE_C_COMPILER}" "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
  "-DC_FLAGS=${CMAKE_C_FLAGS}" "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
  "-DKIND=${SHEWCHUK_FP_COMPILER_KIND}" "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
  "-DSTRICT=${consumer_flags_strict}" "-DSTRICT_GROUP=${consumer_flags_group}"
  "-DTARGET_ARCH=${target_arch}"
  "-DHAS_FMA=${consumer_flags_has_fma}" "-DLTO_SUPPORTED=${lto_supported}"
  ${consumer_flags_target}
  -P "${PROJECT_SOURCE_DIR}/tests/consumer_flags/Check.cmake")
set_tests_properties(library.consumer_flags PROPERTIES
  SKIP_REGULAR_EXPRESSION "SKIPPED:" PROCESSORS 2)

# --- The pragma state of a file in front of the library's sources does not
# reach the library (issue 125, kind C; docs/building.md, "Pragma state from
# a forced include"; src/pragma_state.h). A block of its own: it depends on
# nothing above but shewchuk_add_test(), target_arch and
# SHEWCHUK_TARGET_HAS_FMA.
#   library.forced_include   compiles the two sources of the library with
#                            the build's flags and the project's options,
#                            and with a file included in front of them by a
#                            flag that stands where a consumer's flags
#                            stand (-include; /FI): once empty and once per
#                            pragma that such a file can leave in force.
#                            Requires, by the pragma: both objects are,
#                            byte for byte, those of the empty file, while
#                            the object of a control without the lines of
#                            src/pragma_state.h is not (contraction in every
#                            spelling, "clang optimize off", "GCC optimize"
#                            and "GCC target", MSVC's "fp_contract(on)",
#                            "float_control(precise, off)" and
#                            "optimize("", off)"); or the source is
#                            refused, with what was found named (a
#                            rounding direction, with clang; where clang
#                            ignores that pragma for the target, the row
#                            has to show that). Pragmas that ask for
#                            stricter exception semantics are printed and
#                            not required (cmake/CheckForcedInclude.cmake).
#                            The same of a pragma in a header that the
#                            sources read themselves: a file with the name
#                            of a header of the standard library (float.h,
#                            stdint.h, climits; xmmintrin.h for x86) in a
#                            directory that stands in front of the
#                            system's, where a consumer's
#                            include_directories() stand. The
#                            sources and the headers of the library read
#                            src/pragma_state.h again behind every file
#                            that is not the library's own. And of a file
#                            in the place of the library's own public
#                            header, shewchuk/predicates.h, which the
#                            sources find on the include path too, behind
#                            that directory: one row has a file of that
#                            name there, which reads the library's header
#                            and then has a pragma that changes every
#                            function. The sources read src/pragma_state.h
#                            behind that header as well. With a clang
#                            such a header also has the pragmas that the
#                            guard of src/predicates.cpp answers in a file
#                            that a flag includes ("float_control(precise,
#                            off)", "clang fp reassociate(on)"): a header
#                            is read behind the guard. And with a clang
#                            one row has no pragma: its file leaves the
#                            lines of src/pragma_state.h out
#                            (SHEWCHUK_PRAGMA_STATE_AS_FOUND), and the
#                            objects must be those with the lines.
#                            One compilation at a time, in one directory.
#                            library.consumer_flags has rows with such a
#                            flag among a consumer's flags, built through
#                            the generator.
set(forced_include_has_fma OFF)
if(target_arch MATCHES "^(aarch64|arm64|ARM64)$" OR SHEWCHUK_TARGET_HAS_FMA)
  set(forced_include_has_fma ON)
endif()
string(REPLACE ";" " " forced_include_strict "${SHEWCHUK_STRICT_FP_OPTIONS}")
shewchuk_add_test(library.forced_include
  "${CMAKE_COMMAND}" "-DCXX=${CMAKE_CXX_COMPILER}" "-DFLAGS=${CMAKE_CXX_FLAGS}"
  "-DSTRICT=${forced_include_strict}" "-DKIND=${SHEWCHUK_FP_COMPILER_KIND}"
  "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}" "-DROOT=${PROJECT_SOURCE_DIR}"
  "-DSYSROOT=${CMAKE_OSX_SYSROOT}" "-DTARGET_ARCH=${target_arch}"
  "-DHAS_FMA=${forced_include_has_fma}"
  "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/forced_include"
  -P "${PROJECT_SOURCE_DIR}/cmake/CheckForcedInclude.cmake")
set_tests_properties(library.forced_include PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:")
# The negative control of library.lto_fast_math_caller is a copy of the
# library built with -ffp-contract=fast and without the project's options.
# With a clang the line of src/pragma_state.h that takes contraction back
# has the last word over that option too, and the copy would not contract:
# it is compiled without those lines.
if(TARGET shewchuk_predicates_lto_contracted)
  target_compile_definitions(shewchuk_predicates_lto_contracted PRIVATE
    SHEWCHUK_PRAGMA_STATE_AS_FOUND)
endif()

# --- The installed package, and the standard a caller needs for the public
# headers (issues 29 and 150; cmake/InstallPackage.cmake; docs/building.md,
# "The installed package"). A block of its own, in a file of its own: it
# depends on nothing above but shewchuk_add_test() and on whether Python was
# found. Four tests (package/CMakeLists.txt): library.package,
# library.package_subdirectory, library.header_standards and
# negative_control.header_standards.
add_subdirectory(package)

# --- The documents and the release: the version is written once and every
# place that names it has it, the notes of the release are of the tree, and
# every link of the documents leads somewhere (docs/testing.md, "The
# documents and the release"; CONTRIBUTING.md, "Releasing"). A block of its
# own, in a file of its own: it depends on nothing above but
# shewchuk_add_test(), on whether Python was found, and on the requests for
# a version that package/CMakeLists.txt makes of the project's version,
# which is why it stands behind that directory. Five tests
# (release/CMakeLists.txt): release.version, release.notes, release.tool,
# docs.links and docs.links_tool.
add_subdirectory(release)
