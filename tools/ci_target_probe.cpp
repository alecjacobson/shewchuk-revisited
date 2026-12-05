// What a program built for the target of a CI leg says about itself when it
// runs there, and whether what runs it (a processor, or an emulator) does
// IEEE 754 binary64 arithmetic the way the predicates need it. Compiled and
// run, before the build, by the legs of .github/workflows/ci.yml that build
// for a target no hosted runner is (s390x, 32-bit Arm, WebAssembly): a leg
// whose programs are not what its name says, or whose arithmetic is not IEEE
// arithmetic, stops here. (Not by the clang-cl leg: its programs are
// programs for the runner, which runs them as it runs those of the MSVC
// legs.)
//
//   ci_target_probe [big-endian|little-endian] [<bytes of a pointer>]
//
// The arguments are what the leg is meant to be; without them nothing is
// required of the byte order and of the pointer.
//
// Exit status: 0 the program is what the leg says and the arithmetic is as
// expected; 1 not; 2 usage error.
//
// Nothing of the library is included or linked. This file is compiled with
// the flags of the leg and no floating-point flag of the project: every
// operation below is done on volatile operands, one operation per statement,
// so that no compiler computes it and none contracts it.
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

std::uint64_t bits_of(double x) {
  std::uint64_t bits;
  std::memcpy(&bits, &x, sizeof bits);
  return bits;
}

int failures = 0;

void require(bool condition, const char* what) {
  std::printf("  %s: %s\n", condition ? "as expected" : "NOT AS EXPECTED", what);
  if (!condition) failures++;
}

}  // namespace

int main(int argc, char** argv) {
  const char* expected_order = argc > 1 ? argv[1] : nullptr;
  const long expected_pointer = argc > 2 ? std::strtol(argv[2], nullptr, 10) : 0;
  if (argc > 3 || (expected_order != nullptr && std::strcmp(expected_order, "big-endian") != 0 &&
                   std::strcmp(expected_order, "little-endian") != 0)) {
    std::printf("usage: ci_target_probe [big-endian|little-endian] [<bytes of a pointer>]\n");
    return 2;
  }

  // The first byte in memory of the integer 1 and of the double -2.0
  // (0xC000000000000000).
  const std::uint32_t one = 1;
  const double minus_two = -2.0;
  unsigned char integer_bytes[sizeof one], double_bytes[sizeof minus_two];
  std::memcpy(integer_bytes, &one, sizeof one);
  std::memcpy(double_bytes, &minus_two, sizeof minus_two);
  const bool integer_is_little = integer_bytes[0] == 1;
  const bool double_is_little = double_bytes[sizeof minus_two - 1] == 0xC0;
  std::printf("byte order of an integer: %s (the bytes of 1: %02x %02x %02x %02x)\n",
              integer_is_little ? "little-endian" : "big-endian", integer_bytes[0],
              integer_bytes[1], integer_bytes[2], integer_bytes[3]);
  std::printf("byte order of a double:   %s (the bytes of -2.0: %02x %02x ... %02x %02x)\n",
              double_is_little ? "little-endian" : "big-endian", double_bytes[0], double_bytes[1],
              double_bytes[6], double_bytes[7]);
  std::printf("a pointer has %d bytes, a long %d, a long double %d\n",
              static_cast<int>(sizeof(void*)), static_cast<int>(sizeof(long)),
              static_cast<int>(sizeof(long double)));
#if defined(__SIZEOF_INT128__)
  std::printf("the compiler has a 128-bit integer (__SIZEOF_INT128__)\n");
#else
  std::printf("the compiler has no 128-bit integer (no __SIZEOF_INT128__)\n");
#endif
  std::printf("FLT_EVAL_METHOD is %d, DBL_MANT_DIG %d, FLT_RADIX %d\n",
              static_cast<int>(FLT_EVAL_METHOD), DBL_MANT_DIG, FLT_RADIX);
#if defined(__FP_FAST_FMA) || defined(__FMA__) || defined(__ARM_FEATURE_FMA)
  std::printf("the compiler says that the target has a fused multiply-add\n");
#else
  std::printf("the compiler names no fused multiply-add of the target\n");
#endif

  std::printf("what the leg requires:\n");
  // An integer and a double have the same byte order: the library reads the
  // bits of a double as one 64-bit integer.
  require(integer_is_little == double_is_little,
          "an integer and a double have the same byte order");
  require(bits_of(minus_two) == 0xC000000000000000ull, "the bits of -2.0 are 0xC000000000000000");
  if (expected_order != nullptr) {
    require(integer_is_little == (std::strcmp(expected_order, "little-endian") == 0),
            expected_order);
  }
  if (expected_pointer != 0) {
    require(static_cast<long>(sizeof(void*)) == expected_pointer, "the size of a pointer");
  }

  // The arithmetic of whatever runs this program.
  volatile double unit = 1.0, half_ulp = 0x1p-53, ulp = 0x1p-52, smallest_normal = 0x1p-1022;
  volatile double half = 0.5, largest = 0x1.fffffffffffffp+1023, two = 2.0;
  volatile double sum_tie_down = unit + half_ulp;           // a tie: to the even 1.0
  volatile double odd = unit + ulp;
  volatile double sum_tie_up = odd + half_ulp;              // a tie: to the even 1 + 2^-51
  volatile double subnormal = smallest_normal * half;       // 2^-1023, exact
  volatile double back = subnormal * two;                   // 2^-1022 again
  volatile double overflow = largest * two;                 // +infinity
  // A product whose low half is lost by a rounded multiplication and kept by
  // a fused multiply-add: (1 + 2^-27)^2 = 1 + 2^-26 + 2^-54.
  volatile double factor = 1.0 + 0x1p-27;
  volatile double product = factor * factor;                // rounded: 1 + 2^-26
  volatile double difference = product - (1.0 + 0x1p-26);   // 0 without contraction
  require(sum_tie_down == 1.0, "1 + 2^-53 rounds to 1 (round to nearest, ties to even)");
  require(sum_tie_up == 1.0 + 0x1p-51, "(1 + 2^-52) + 2^-53 rounds to 1 + 2^-51");
  require(bits_of(subnormal) == 0x0008000000000000ull, "2^-1022 * 0.5 is the subnormal 2^-1023");
  require(back == 0x1p-1022, "and twice that is 2^-1022 again (gradual underflow)");
  require(overflow > largest && overflow == overflow, "the largest double times 2 is +infinity");
  require(product == 1.0 + 0x1p-26 && difference == 0.0,
          "(1 + 2^-27)^2 is rounded to 1 + 2^-26 before 1 + 2^-26 is subtracted");

  if (failures != 0) {
    std::printf("FAIL: %d of the requirements above do not hold\n", failures);
    return 1;
  }
  std::printf("PASS: the program is what the leg says, and its arithmetic is IEEE 754 binary64 "
              "with rounding to nearest and gradual underflow\n");
  return 0;
}
