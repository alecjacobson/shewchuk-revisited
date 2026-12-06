#!/bin/sh
# ci_target.sh <fma|no-fma> [--expect <macro>=<value>]... [--expect-undefined <macro>]...
#              <C++ compiler> [flags of the leg ...]
#
# Prints the macros by which the compiler says what it builds for with these
# flags (the instruction set, the byte order, the size of a pointer, whether
# it has a 128-bit integer, how it evaluates floating-point expressions), and
# fails unless
#   - fused multiply-add is available to the build (fma) or is not (no-fma),
#     whichever the CI leg is meant to be;
#   - every macro named with --expect is defined with exactly that value;
#   - no macro named with --expect-undefined is defined.
#
# A leg's name is not enough: what a compiler targets without an -march is a
# property of the runner image (the GCC of the ubuntu-26.04 image targets
# x86-64-v3, its clang baseline x86-64), and whether fused multiply-add is
# available decides what the disassembly gate and the value hashes of that
# leg can show. The legs for other targets say with --expect what makes them
# worth having: the big-endian leg that the compiler's byte order is
# big-endian, the 32-bit legs that a pointer has four bytes, the leg for a
# target without a 128-bit integer that there is none. Run by the Linux legs
# of .github/workflows/ci.yml.
#
# Fused multiply-add is taken to be available if the compiler defines
# __FMA__ (x86), __ARM_FEATURE_FMA (Arm) or __FP_FAST_FMA (GCC, for every
# target whose instruction set has one: the only one of the three on s390x).
#
# FLT_EVAL_METHOD is printed from <float.h>, which needs the headers of the
# target: clang has no predefined macro for it. Where the header cannot be
# read the line says so, and nothing is required of it.
#
# Exit status: 0 as expected, 1 not, 2 usage error.
set -u
usage() {
  echo "usage: ci_target.sh <fma|no-fma> [--expect <macro>=<value>]... [--expect-undefined <macro>]... <C++ compiler> [flags ...]"
  exit 2
}
if [ $# -lt 2 ] || { [ "$1" != "fma" ] && [ "$1" != "no-fma" ]; }; then
  usage
fi
expected=$1
shift
expectations=""
undefined=""
while [ $# -gt 0 ]; do
  case "$1" in
    --expect)
      [ $# -ge 2 ] || usage
      case "$2" in
        *=*) ;;
        *) usage ;;
      esac
      expectations="$expectations $2"
      shift 2
      ;;
    --expect-undefined)
      [ $# -ge 2 ] || usage
      undefined="$undefined $2"
      shift 2
      ;;
    *) break ;;
  esac
done
[ $# -ge 1 ] || usage

all=$("$@" -dM -E -x c++ /dev/null)
macros=$(echo "$all" |
  grep -E '^#define (__(SSE2|AVX|AVX2|FMA)__|__ARM_FEATURE_FMA|__FP_FAST_FMA|__x86_64__|__i386__|__aarch64__|__arm__|__ARM_ARCH|__ARM_FP|__ARM_PCS_VFP|__thumb__|__s390x__|__ARCH__|__VX__|__wasm32__|__EMSCRIPTEN__|__BYTE_ORDER__|__SIZEOF_POINTER__|__SIZEOF_INT128__|__FLT_EVAL_METHOD__) ' |
  sort)
if [ -z "$macros" ]; then
  echo "the compiler defines none of the macros this check knows: $*"
  exit 1
fi
echo "$* defines:"
echo "$macros"
method=$(printf '#include <float.h>\nflt_eval_method_is FLT_EVAL_METHOD\n' |
  "$@" -E -x c++ - 2>/dev/null | grep '^flt_eval_method_is ' | head -n 1)
echo "FLT_EVAL_METHOD of <float.h>: ${method:-not read (no header of the target, or the compiler does not preprocess its standard input)}" |
  sed 's/flt_eval_method_is //'

failed=0
if echo "$macros" | grep -q -E '^#define (__FMA__|__ARM_FEATURE_FMA|__FP_FAST_FMA) '; then
  found=fma
else
  found=no-fma
fi
echo "fused multiply-add: $found (this leg is meant to be: $expected)"
[ "$found" = "$expected" ] || failed=1

for expectation in $expectations; do
  name=${expectation%%=*}
  value=${expectation#*=}
  line=$(echo "$all" | grep -E "^#define $name " | head -n 1)
  if [ "$line" = "#define $name $value" ]; then
    echo "as this leg is meant to be: $line"
  else
    echo "NOT what this leg is meant to be: $name is ${line:-not defined}, expected $value"
    failed=1
  fi
done
for name in $undefined; do
  line=$(echo "$all" | grep -E "^#define $name " | head -n 1)
  if [ -z "$line" ]; then
    echo "as this leg is meant to be: $name is not defined"
  else
    echo "NOT what this leg is meant to be: $line, expected no such macro"
    failed=1
  fi
done
exit $failed
