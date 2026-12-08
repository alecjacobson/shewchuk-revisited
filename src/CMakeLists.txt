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
target_include_directories(shewchuk_predicates PUBLIC
  "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>")
target_compile_features(shewchuk_predicates PRIVATE cxx_std_20)
target_link_libraries(shewchuk_predicates PRIVATE shewchuk_strict_fp shewchuk_sanitize)
# Never a unity build, whatever CMAKE_UNITY_BUILD says in a consuming
# project: the library is the two translation units that every test and
# every measurement of the project is made on. (A unity file of the two
# compiles today, to other object code; the lines of pragma_state.h, which
# hold to the end of a translation unit, would then hold for whatever such a
# file has behind predicates.cpp. library.consumer_flags builds a consumer
# that asks for unity builds.)
set_target_properties(shewchuk_predicates PROPERTIES UNITY_BUILD OFF)
# The name of the installed target, with the namespace of the export:
# shewchuk::predicates, as the alias above (cmake/InstallPackage.cmake).
set_target_properties(shewchuk_predicates PROPERTIES EXPORT_NAME predicates)

# With GCC the library is never compiled for link-time optimization, whatever
# the consuming project asks for in its flags or of CMake: -fno-lto stands
# behind -flto in CMAKE_CXX_FLAGS, behind what
# CMAKE_INTERPROCEDURAL_OPTIMIZATION (or the property of that name on this
# target) adds, and behind an option that a consumer gives this target
# itself. The object then holds machine code and nothing a link can inline
# from, so the code of a predicate stays code of the library's translation
# unit, compiled with the flags above.
#
# Not behind everything. An option that a consumer brings to this target
# through an INTERFACE library of its own that it links to the target, or
# as a COMPILE_OPTIONS or COMPILE_FLAGS property of the source file, comes
# behind every option given here (read on the command lines that CMake
# writes for GCC 16). An -flto in such a place puts the library back into
# link-time optimization, as a floating-point option in such a place stands
# behind the strict ones: the class of issue #125 (docs/building.md,
# "Options behind the project's own").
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
# byte, what it was. (Of a build without debug information. With -g, GCC
# writes its options into the debug information, and the object differs
# there by the name of the option: in no section of code or data.)
#
# What it costs: a link-time-optimized program built with GCC calls the
# predicates where it could have had their first filters inlined.
#
# Given as a group and not as a single option
# (shewchuk_target_option_group(), cmake/StrictFloatingPoint.cmake): CMake
# drops a single option that the options of a directory above have already.
# A consumer with add_compile_options(-fno-lto) and, later,
# add_compile_options(-flto) got "-fno-lto -flto" for the library, without
# the project's -fno-lto behind them, and both objects compiled for
# link-time optimization again (issue #125; library.consumer_lto and
# library.consumer_flags each build that consumer).
#
# Only GCC: a copy that clang or MSVC inlines keeps the library's arithmetic
# (the same scan). An INTERFACE library, so that the tests can give the
# option to a link-time-optimized build of the library of their own
# (tests/CMakeLists.txt). Two tests hold it, each one half.
# library.consumer_lto (tests/lto_consumer/) holds that THIS target gets the
# option: in a consumer project that asks for link-time optimization it
# reads the objects the target is made of, and it fails without the line
# that links the target to the INTERFACE library.
# library.lto_fast_math_caller (tests/test_lto_caller.cpp) holds what the
# option is for, on that library of the tests: the values a caller gets,
# which without the option are not the library's.
add_library(shewchuk_kept_out_of_callers INTERFACE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  shewchuk_target_option_group(shewchuk_kept_out_of_callers INTERFACE -fno-lto)
endif()
target_link_libraries(shewchuk_predicates PRIVATE shewchuk_kept_out_of_callers)
if(MSVC)
  target_compile_options(shewchuk_predicates PRIVATE /W3)
else()
  target_compile_options(shewchuk_predicates PRIVATE -Wall -Wextra)
endif()
