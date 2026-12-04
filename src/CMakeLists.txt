# The library: the four adaptive predicates in one compiled translation unit,
# predicates.cpp, and in a second one, fp_environment.cpp, the function that
# reports the floating-point environment of the calling thread. The second
# contains no floating-point arithmetic.
#
# Exactness depends on the floating-point flags of predicates.cpp, so the
# project sets them here (shewchuk_strict_fp) and they come last on the
# command line, after any flags of the user or of the consuming project. Code
# that calls the library may be compiled with any flags.
add_library(shewchuk_predicates STATIC predicates.cpp fp_environment.cpp)
add_library(shewchuk::predicates ALIAS shewchuk_predicates)
target_include_directories(shewchuk_predicates PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_features(shewchuk_predicates PRIVATE cxx_std_20)
target_link_libraries(shewchuk_predicates PRIVATE shewchuk_strict_fp shewchuk_sanitize)

# With GCC the library is never compiled for link-time optimization, whatever
# the consuming project asks for (-flto in its flags,
# CMAKE_INTERPROCEDURAL_OPTIMIZATION): -fno-lto stands last on the command
# line, behind those. The object then holds machine code and nothing a link
# can inline from, so the code of a predicate stays code of the library's
# translation unit, compiled with the flags above.
#
# Why (issue #126; docs/exactness.md, "Callers' flags and link-time
# optimization"). GCC compiles a function with one set of floating-point
# options, and a copy of a predicate that it inlines into a function of
# another translation unit is compiled with that function's. Contraction is
# among them and on by default: a program built with plain -O3 and -flto got
# the first filters of orient3d, incircle and insphere as parts of its own
# functions, with fused multiply-adds, which no proof of the project covers.
# Measured with GCC 13.3, 14.2, 15.2 and 16.2 (tools/lto_caller_scan.py).
#
# Why an option of the build and not an attribute in the source. A function
# marked noinline is not inlined by GCC either, and the sign-returning
# functions are kept out of their callers that way. For the value-returning
# functions both forms of it were built and timed, and each costs a build
# WITHOUT link-time optimization something: with the attribute on them, GCC
# no longer inlines them into the sign-returning functions, which become a
# call and a conversion; with their code in an internal function that both
# exported forms inline, GCC compiles that code a little worse than the
# function it was. With this option the object of such a build is, byte for
# byte, what it was.
#
# What it costs: a link-time-optimized program built with GCC calls the
# predicates where it could have had their first filters inlined.
#
# Only GCC: a copy that clang or MSVC inlines keeps the library's arithmetic
# (the same scan). An INTERFACE library, so that the tests give their own
# link-time-optimized build of the library the same option
# (tests/CMakeLists.txt), and tests/test_lto_caller.cpp holds it.
add_library(shewchuk_kept_out_of_callers INTERFACE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(shewchuk_kept_out_of_callers INTERFACE -fno-lto)
endif()
target_link_libraries(shewchuk_predicates PRIVATE shewchuk_kept_out_of_callers)
if(MSVC)
  target_compile_options(shewchuk_predicates PRIVATE /W3)
else()
  target_compile_options(shewchuk_predicates PRIVATE -Wall -Wextra)
endif()
