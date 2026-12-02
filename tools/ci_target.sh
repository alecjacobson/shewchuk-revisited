#!/bin/sh
# ci_target.sh <fma|no-fma> <C++ compiler> [flags of the leg ...]
#
# Prints the instruction-set macros the compiler defines with these flags, and
# fails unless fused multiply-add is available to the build (fma) or is not
# (no-fma), whichever the CI leg is meant to be.
#
# A leg's name is not enough: what a compiler targets without an -march is a
# property of the runner image (the GCC of the ubuntu-26.04 image targets
# x86-64-v3, its clang baseline x86-64), and whether fused multiply-add is
# available decides what the disassembly gate and the value hashes of that
# leg can show. Run by the Linux legs of .github/workflows/ci.yml.
#
# Exit status: 0 as expected, 1 not, 2 usage error.
set -u
if [ $# -lt 2 ] || { [ "$1" != "fma" ] && [ "$1" != "no-fma" ]; }; then
  echo "usage: ci_target.sh <fma|no-fma> <C++ compiler> [flags ...]"
  exit 2
fi
expected=$1
shift

macros=$("$@" -dM -E -x c++ /dev/null |
  grep -E '^#define (__(SSE2|AVX|AVX2|FMA)__|__ARM_FEATURE_FMA|__x86_64__|__i386__|__aarch64__) ' |
  sort)
if [ -z "$macros" ]; then
  echo "the compiler defines none of the macros this check knows: $*"
  exit 1
fi
echo "$* defines:"
echo "$macros"

if echo "$macros" | grep -q -E '^#define (__FMA__|__ARM_FEATURE_FMA) '; then
  found=fma
else
  found=no-fma
fi
echo "fused multiply-add: $found (this leg is meant to be: $expected)"
[ "$found" = "$expected" ]
