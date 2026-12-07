// The pragma state that a file read in front of the library's code left:
// put back, or refused. Read by predicates.cpp and by fp_environment.cpp in
// front of every other file they include, and again behind every file that
// is not the library's own: by fp_environment.cpp where it includes such
// files, and by the headers of the library (constants.h, filter_guard.h,
// integer_stage.h, fp_environment_bits.h) behind theirs, through
// pragma_state_again.h. And behind the one file of the library that the
// sources do not find next to themselves: the public header,
// "shewchuk/predicates.h", which the compiler looks for on the include path,
// where a file of that name in a directory of a consuming project is found
// first (predicates.cpp and fp_environment_bits.h, each behind its include
// of it). So no line of the library's code stands between a file that the
// include path decides on and a read of this one. Nothing else reads it.
//
// Not a header in the usual sense. It has no include guard, because it must
// act each time it is read; it declares one name for a type and nothing
// else; and what it does is meant to outlast it: a compiler keeps the state
// that a pragma sets when the file that has the pragma ends. That is the
// hazard this file is for, and the means it uses.
//
// THE HAZARD (issue 125; docs/building.md, "Pragma state from a forced
// include"). A flag can make the compiler read a file in front of the source
// (-include <file>; /FI<file> with MSVC and clang-cl), and the flags of a
// consuming project are on the command line of the library's sources too
// (CMAKE_CXX_FLAGS, add_compile_options() in a directory above, a toolchain
// file). A pragma of such a file sets the state in which the source is then
// compiled. It is no option: the project's options, which stand behind the
// consumer's flags and take them back, do not take it back, wherever the
// flag stands. Measured on the source without the lines below (the counts
// here and further down are of the source as it was then; it has fewer
// expressions to contract since stage D of 1996 left three predicates):
//   "#pragma clang fp contract(fast)"            fused multiply-adds, and a
//   "#pragma GCC optimize("fp-contract=fast")"   wrong sign for a finite
//                                                input (clang for
//                                                x86-64-v3, GCC);
//   "#pragma STDC FP_CONTRACT ON",               fused multiply-adds, other
//   "#pragma clang fp contract(on)",             values;
//   "#pragma float_control(precise, on)"
//   "#pragma clang optimize off"                 the same, with a clang
//                                                newer than 18: clang gives
//                                                every function of such a
//                                                region the attribute
//                                                optnone, and in a function
//                                                with that attribute its
//                                                front end contracts within
//                                                an expression
//                                                (llvm.fmuladd) whatever
//                                                the options and the
//                                                pragmas at file scope say.
//                                                641 fused multiply-adds in
//                                                predicates.cpp;
//   "#pragma float_control(precise, off)"        reassociation, and
//   (clang)                                      arithmetic that may ignore
//                                                the sign of a zero, a NaN
//                                                and an infinity: wrong
//                                                signs, and no
//                                                SHEWCHUK_SIGN_NOT_FINITE;
//   "#pragma clang fp reassociate(on)"           reassociation alone: other
//                                                values. In a file that a
//                                                flag includes, the guard
//                                                of predicates.cpp, which
//                                                is read first, refuses
//                                                these two (clang's error
//                                                for the float_control
//                                                pragma there). A header
//                                                that the source asks for
//                                                is read behind the guard
//                                                (below);
//   "#pragma GCC optimize("fast-math")" and      GCC 13 to 15 compile them
//   its relatives                                and show them by no macro:
//                                                wrong signs. GCC 16 changes
//                                                the macros, and the guard
//                                                of predicates.cpp, which is
//                                                read first, refuses;
//   "#pragma STDC FENV_ROUND FE_DOWNWARD",       clang says that it does not
//   FE_TOWARDZERO, FE_UPWARD                     support the pragma, and
//                                                rounds the constants of the
//                                                source in that direction;
//   "#pragma fp_contract(on)" (MSVC)             fused multiply-adds, also
//                                                where the model is
//                                                /fp:strict, and wrong
//                                                signs, as under
//                                                /fp:contract;
//   "#pragma float_control(precise, off)"        wrong signs and no
//   (MSVC)                                       SHEWCHUK_SIGN_NOT_FINITE,
//                                                as under /fp:fast. MSVC
//                                                changes none of its _M_FP_
//                                                macros for a pragma, so
//                                                the guard of
//                                                predicates.cpp, which
//                                                refuses both options, saw
//                                                neither pragma.
// The same state can come from a file that is read BEHIND the first line of
// the source: a header that the source asks for. A directory that a
// consuming project gives every target (include_directories() in a directory
// above the library's, -I among its flags) is searched in front of the
// system's, and a float.h or a stdint.h of such a directory is read where
// <cfloat> or <cstdint> asks for that header. Measured with this file read
// once, in front of the other files: a float.h of "#pragma GCC
// optimize("fp-contract=fast")" and "#include_next <float.h>" in such a
// directory gave the library the fused multiply-adds and the wrong sign of
// the first row (GCC 16.2), and one with "#pragma clang fp contract(fast)"
// the same (Apple clang 21 for x86-64-v3). Hence the reads behind every such
// file.
//
// And what a read puts back has to be all that such a header can leave, the
// state that the guard of predicates.cpp answers among it: the guard is read
// once, in front of every header. Measured with this file read behind every
// such file, and with a clang branch that had the lines for optimization,
// for contraction and for the rounding direction and no other: a float.h of
// "#pragma float_control(precise, off)" and "#include_next <float.h>" gave
// the library, without a message, an object whose shewchuk_orient2d returns
// 0 and -0x1p-46 for two inputs with the exact sign +1, a wrong sign on
// 1,473 of 20,000 near-degenerate calls, and -1 in the place of
// SHEWCHUK_SIGN_NOT_FINITE (Apple clang 21 and LLVM clang 22 for arm64); one
// of "#pragma clang fp reassociate(on)" another object too. Hence the two
// lines of the clang branch for the value-safe model. (GCC's line puts
// every option back, and MSVC's branch had its line for the model.)
//
// And the reads have to stand behind EVERY file that the include path
// decides on, the library's own public header among them: the sources name
// it "shewchuk/predicates.h", no file of that name stands next to them, and
// a directory of a consuming project is searched in front of the project's
// "include". predicates.cpp reads it last, behind the read of this file in
// integer_stage.h and in front of the code of the predicates. Measured with
// the reads behind the headers of the standard library and none behind that
// one: a shewchuk/predicates.h of "#include_next <shewchuk/predicates.h>"
// and "#pragma GCC optimize("fp-contract=fast")" gave the fused
// multiply-adds and the wrong sign of the first row again (GCC 16.2; with
// "fast-math" in that place a wrong sign on 1,512 of 20,000 near-degenerate
// calls), and one with "#pragma float_control(precise, off)" the same 1,512
// and -1 in the place of SHEWCHUK_SIGN_NOT_FINITE (Apple clang 21 for
// arm64). Such a file needs no declaration and no macro of its own. Hence
// the read behind that include, in predicates.cpp and in
// fp_environment_bits.h.
//
// PUT BACK, by the lines marked so below. Each undoes what such a file may
// have set and changes nothing where there was no such file: the objects of
// a build without one are, byte for byte, what they are without these lines.
// They hold to the end of the translation unit. In the project's own build
// nothing stands behind a source of the library there (its target is never
// a unity build). In an amalgamation of another build, code that is not the
// library's and stands behind a source of it is compiled in the state that
// these lines leave, whatever the command line asked for it. With GCC that
// is the command line's (with MSVC it was not measured: its lines set the
// value-safe model without contraction). With a clang it is not: no
// contraction within an expression; the value-safe model (under
// -ffast-math, "a / c + b / c" is two divisions again); and math functions
// that set errno, which "#pragma float_control(precise, on)" says too, so
// that std::fma and std::lrint are calls of the C library where the
// platform's default made them instructions, and std::sqrt as well under
// -frounding-math or -ffp-model=strict (Apple clang 21 for arm64, -O2).
// Nothing that the command line asked to be stricter is loosened by it:
// under -ffp-model=strict, -frounding-math, -ftrapping-math and
// -ffp-exception-behavior=maytrap the additions, multiplications and
// divisions of that code are what they were with the lines for contraction
// alone. The library's own
// code calls no such function, and its objects do not change.
//
// REFUSED, by the typedef below: a rounding direction other than to nearest,
// and with it an evaluation of double arithmetic in extended precision
// ("#pragma clang fp eval_method(extended)", for x86), under which the
// compiler does not compute the two sums of that line as binary64 arithmetic
// does either. (The other evaluation methods stop at an error of clang's
// own, where predicates.cpp reads FLT_EVAL_METHOD.)
//
// LEFT AS THEY ARE: pragmas that ask for stricter exception semantics
// ("#pragma clang fp exceptions(strict)" and "(maytrap)", "#pragma STDC
// FENV_ACCESS ON", "#pragma float_control(except, on)"; MSVC's "#pragma
// fenv_access(on)"). They give the object of the option of that meaning,
// which the project does not undo either, and under which no result differs.
// And with GCC 13 to 15 one kind of pragma that is put back incompletely:
// behind "#pragma GCC optimize("O0")", and with two of them behind "O1", the
// object is another one in spite of the line below, without a fused
// multiply-add ("O3" and "Ofast" are put back whole). And with a clang for a
// target for which it has no strict floating-point semantics (WebAssembly,
// 32-bit Arm), "#pragma clang fp reciprocal(on)": clang ignores the line
// that puts the value-safe model back there, and a clang older than 18 does
// not know the pragma that would take this one back alone. The library has
// no division: its object is the same under that pragma (Apple clang 21 for
// arm64, without the line for the model).
//
// NOT DEFENDED: what a file in front does with macros and declarations. It
// can define a macro that the guard of predicates.cpp tests, or one over a
// name that the library uses. And it can declare a function of the library
// under the state it sets, for which an ordinary prefix header is enough,
// one that sets an option for its own code, includes the library's public
// header and puts the options back: GCC keeps the optimization options of
// the first declaration of a function, and the predicates are then compiled
// with them (GCC 16.2, "fp-contract=fast": fused multiply-adds in the
// object). A clang does the same with the attributes of a "#pragma clang
// attribute push" around that header ("optnone": fused multiply-adds, Apple
// clang 21). A header of a consumer's directory can be that file as well as
// one that a flag includes, and so can a shewchuk/predicates.h of the
// consumer's that sets its state IN FRONT of the library's header, which it
// then reads: every read of this file comes behind those declarations. Nor
// the code of the standard library's own headers behind a file
// of a consumer's directory, which is compiled in the state that the file
// left (the library calls std::fabs and std::memcpy: no object differed
// for it where it was tried, and GCC stops where glibc's inline memcpy is
// then of another target than the library's). Nor what a pragma does that
// is not about how arithmetic is compiled, each of which gives another
// object in a build that does not stop: "#pragma pack", "#pragma GCC visibility",
// "#pragma clang section", "#pragma function(fabs, memcpy)" where a clang
// has Microsoft's extensions (the library's code then calls the C library
// for the two; "#pragma intrinsic" behind it does not take that back with a
// clang), and a "#pragma clang attribute push" that one header leaves open
// and a later one pops, which no source can pop for it. The lines below put
// back the state that a pragma leaves about how arithmetic is compiled and
// that a source can put back, for the library's own code.
//
// SHEWCHUK_PRAGMA_STATE_AS_FOUND (test only) leaves all of this out. With a
// clang the line that takes contraction back is a pragma of the source, and
// it has the last word over the command line wherever the front end
// decides: over contraction within an expression (-ffp-contract=on, clang's
// default), and over -ffp-contract=fast where the code is generated at link
// time. (Not where the code generator is told to fuse whatever the source
// says: -ffp-contract=fast in a build without link-time optimization still
// contracts.) The negative control that builds this source with contraction
// and link-time optimization on purpose is compiled with this macro, and so
// is every build of the flag scan (tests/CMakeLists.txt, tests/build_flags).
#if defined(SHEWCHUK_PRAGMA_STATE_AS_FOUND)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunknown-pragmas"
#pragma clang diagnostic ignored "-Wignored-pragmas"
#pragma optimize("", on)  // put back: ends a region of "#pragma optimize("", off)", Microsoft's spelling of "#pragma clang optimize off", which clang reads where it has Microsoft's extensions. Elsewhere clang ignores this line, with a warning that is switched off above
#pragma float_control(precise, on)  // put back: no reassociation, no arithmetic that may ignore the sign of a zero, a NaN or an infinity, no reciprocal in the place of a division, whatever "#pragma float_control(precise, off)", "#pragma clang fp reassociate(on)" or "#pragma clang fp reciprocal(on)" said. It allows contraction within an expression, which the line for contraction below takes back: that line has to stand behind this one. For a target for which clang has no strict floating-point semantics (WebAssembly, 32-bit Arm) it ignores this line, as it ignores "#pragma float_control(precise, off)" there, with a warning that is switched off above
#pragma clang diagnostic pop
#pragma clang optimize on  // put back: ends a region of "#pragma clang optimize off"
#pragma clang fp reassociate(off)  // put back: no reassociation, whatever "#pragma clang fp reassociate(on)" said, also for a target for which clang ignores the float_control line above. (There it has nothing to put back for "#pragma float_control(precise, off)", which it ignores as well)
#pragma clang fp contract(off)  // put back: no contraction, whatever a pragma said ("clang fp contract(fast)" or "(on)", "STDC FP_CONTRACT ON", "float_control(precise, on)", the one above among them)
typedef char shewchuk_refuses_fenv_round_or_eval_method[(1.0 + 0x1p-53 == 1.0 && 1.0 + 0x1.8p-53 > 1.0) ? 1 : -1];  // refused: the compiler does not compute these two sums as binary64 arithmetic that rounds to nearest does. A rounding direction other than to nearest is in force ("#pragma STDC FENV_ROUND FE_UPWARD", FE_DOWNWARD or FE_TOWARDZERO in a file included in front of this one), or an evaluation in extended precision ("#pragma clang fp eval_method(extended)"). Clang computes the constants of the library that way, and its error bounds are then not the proven ones. Take the pragma away
#elif defined(__GNUC__)
#pragma GCC reset_options  // put back: the options of the command line, whatever "#pragma GCC optimize" or "#pragma GCC target" said
#elif defined(_MSC_VER)
#pragma float_control(precise, on)  // put back: the value-safe model, whatever "#pragma float_control(precise, off)" said
#pragma fp_contract(off)  // put back: no contraction, whatever "#pragma fp_contract(on)" said
#pragma optimize("", on)  // put back: ends a region of "#pragma optimize("", off)"
#endif
#if !defined(SHEWCHUK_PRAGMA_STATE_AS_FOUND) && !defined(SHEWCHUK_PRAGMA_STATE_IS_PUT_BACK)
#define SHEWCHUK_PRAGMA_STATE_IS_PUT_BACK  // for pragma_state_again.h: in this translation unit the state is put back again behind every file that is not the library's own
#endif
