/* Which of its two forms shewchuk_fp_environment() has in the shipped library
 * on the target of this build, for the tests that call it: test_api.cpp,
 * test_api_c.c and test_fp_environment_function.cpp. C and C++.
 *
 * Where the library knows the control register of the processor
 * (src/fp_environment.cpp: MXCSR on x86 with SSE2 arithmetic, FPCR on arm64)
 * the function reads it, and returns 0 in a thread that has changed nothing.
 * On every other target it is the fallback code: it asks the C library for
 * the rounding mode, always sets SHEWCHUK_FP_UNKNOWN and never returns 0
 * (include/shewchuk/predicates.h says so).
 *
 * The tests require the first form of every target that is not listed here:
 * a build for a processor that nobody has looked at fails them, which tells
 * whoever makes it that the function cannot answer there. The targets listed
 * here have been looked at (issue 7): the CI builds the library for them and
 * runs the test suite on them (docs/building.md), and the function is the
 * fallback there. For them the tests require what the header promises of the
 * fallback: SHEWCHUK_FP_UNKNOWN in a thread that has changed nothing, the
 * rounding bit with it where the C library reports another rounding mode,
 * and never 0. So a caller on one of these targets is never told that the
 * environment is the one the predicates are exact in, and has to know it by
 * other means; and when the register of one of them is added to the library,
 * the tests fail until the target is taken off this list.
 *
 *   s390x         the register is FPC (rounding mode, trap masks; the
 *                 processor has no flush-to-zero mode). Not read.
 *   32-bit Arm    FPSCR (rounding mode, flush-to-zero, trap enables). Not
 *                 read: the function does not see the flush-to-zero that the
 *                 start-up code of a program linked with -ffast-math enables
 *                 on Linux (it says "unknown" there, as everywhere).
 *   WebAssembly   there is no control register and no other environment:
 *                 every operation rounds to nearest, subnormal numbers are
 *                 kept and nothing traps. The function says "unknown" all
 *                 the same. */
#ifndef SHEWCHUK_TEST_FP_ENVIRONMENT_TARGET_H
#define SHEWCHUK_TEST_FP_ENVIRONMENT_TARGET_H

#if defined(__s390x__) || (defined(__arm__) && !defined(__aarch64__)) || defined(__wasm__)
#define SHEWCHUK_TEST_FP_ENVIRONMENT_IS_FALLBACK 1
#else
#define SHEWCHUK_TEST_FP_ENVIRONMENT_IS_FALLBACK 0
#endif

#endif
