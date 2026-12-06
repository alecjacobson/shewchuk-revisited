// The consumer's own code in the consumer project of this directory: one
// object that is compiled with the consumer's flags and without the
// project's options, and whose code changes under each flag that a row of
// library.consumer_flags gives (Check.cmake). It is the control of that
// test: a flag that did not change this object did not reach the compiler,
// or does nothing for this target, and a row with it would show nothing
// about the library.
//
//   contraction         the product and the sum of the first function are one
//                       fused multiply-add where the target has one and the
//                       compiler optimizes;
//   a fast-math model   the compiler says so with a macro, and the object
//                       has one more symbol;
//   link-time           the object holds the compiler's intermediate
//   optimization        representation, whatever the code is;
//   a file included     the file of such a row defines a macro, and the
//   in front            object has one more symbol.
//
// It includes nothing, the library's header neither: it is compiled with the
// language standard that the compiler has when it is told none, and the
// header wants C++17.
double shewchuk_flags_consumer_own(double a, double b, double c) { return a * b + c; }

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
int shewchuk_flags_consumer_own_fast_math = 1;
#endif

#if defined(SHEWCHUK_FLAGS_CONSUMER_FORCED_INCLUDE)
int shewchuk_flags_consumer_own_forced_include = 1;
#endif
