/* Negative control for the instruction half of cmake/CheckNoFma.cmake on
 * 32-bit Arm: an object in which every floating-point multiplication carries
 * a condition. On that architecture an instruction can be executed under a
 * condition, and a disassembler writes the condition between the mnemonic
 * and the size: "vfmane.f64 d0, d1, d2" is the fused multiply-add
 * "vfma.f64" executed if the last comparison found a difference. A compiler
 * emits such forms where it turns a branch into conditional instructions.
 * The check has to count them as it counts the unconditional ones, which the
 * contracted 1996 file of negative_control.no_fma shows it by the thousand:
 * that file would be caught whether or not a conditional form is seen.
 *
 * The instructions are written out, so that the object contains them
 * whatever the compiler would have chosen. tests/CMakeLists.txt passes the
 * two numbers to the check:
 *
 *   18 fused multiply-adds: in Arm state one under each of the 14
 *      conditions, through vfma, vfms, vfnma and vfnms, with operands of 64
 *      and of 32 bits; in Thumb state the four in one IT block;
 *   16 multiplications that are not fused: in Arm state one under each of
 *      the 14 conditions, through vmul, vnmul, vmla, vmls, vnmla and vnmls
 *      (the last four round the product and then the sum); in Thumb state
 *      two in one IT block.
 *
 * The conditions "carry set" and "carry clear" have two names each, and
 * disassemblers differ in the one they print: GNU objdump writes cs and cc,
 * llvm-objdump hs and lo. The check knows both.
 *
 * The directives name the architecture and the floating-point unit, so that
 * the file is assembled whatever the flags of the build are. The object is
 * never linked and never run. */

#if defined(__arm__) && !defined(__aarch64__)

__asm__(
    "\t.syntax unified\n"
    "\t.arch armv7-a\n"
    "\t.fpu neon-vfpv4\n"
    "\t.text\n"
    "\t.arm\n"
    "\t.global shewchuk_test_conditional_fma_arm\n"
    "\t.type shewchuk_test_conditional_fma_arm, %function\n"
    "shewchuk_test_conditional_fma_arm:\n"
    "\tcmp r0, #0\n"
    /* 14 fused multiply-adds, one under each condition. */
    "\tvfmaeq.f64 d0, d1, d2\n"
    "\tvfmsne.f64 d0, d1, d2\n"
    "\tvfnmacs.f64 d0, d1, d2\n"
    "\tvfnmscc.f64 d0, d1, d2\n"
    "\tvfmami.f64 d0, d1, d2\n"
    "\tvfmspl.f64 d0, d1, d2\n"
    "\tvfnmavs.f64 d0, d1, d2\n"
    "\tvfnmsvc.f64 d0, d1, d2\n"
    "\tvfmahi.f32 s0, s1, s2\n"
    "\tvfmsls.f32 s0, s1, s2\n"
    "\tvfnmage.f32 s0, s1, s2\n"
    "\tvfnmslt.f32 s0, s1, s2\n"
    "\tvfmagt.f32 s0, s1, s2\n"
    "\tvfmsle.f32 s0, s1, s2\n"
    /* 14 multiplications that are not fused, one under each condition. */
    "\tvmuleq.f64 d0, d1, d2\n"
    "\tvnmulne.f64 d0, d1, d2\n"
    "\tvmlacs.f64 d0, d1, d2\n"
    "\tvmlscc.f64 d0, d1, d2\n"
    "\tvnmlami.f64 d0, d1, d2\n"
    "\tvnmlspl.f64 d0, d1, d2\n"
    "\tvmulvs.f64 d0, d1, d2\n"
    "\tvnmulvc.f64 d0, d1, d2\n"
    "\tvmlahi.f64 d0, d1, d2\n"
    "\tvmlsls.f64 d0, d1, d2\n"
    "\tvnmlage.f64 d0, d1, d2\n"
    "\tvnmlslt.f64 d0, d1, d2\n"
    "\tvmulgt.f64 d0, d1, d2\n"
    "\tvnmulle.f64 d0, d1, d2\n"
    "\tbx lr\n"
    "\t.size shewchuk_test_conditional_fma_arm, .-shewchuk_test_conditional_fma_arm\n"
    "\t.thumb\n"
    "\t.global shewchuk_test_conditional_fma_thumb\n"
    "\t.thumb_func\n"
    "\t.type shewchuk_test_conditional_fma_thumb, %function\n"
    "shewchuk_test_conditional_fma_thumb:\n"
    "\tcmp r0, #0\n"
    /* 4 fused multiply-adds in one IT block. */
    "\titttt ne\n"
    "\tvfmane.f64 d0, d1, d2\n"
    "\tvfmsne.f64 d0, d1, d2\n"
    "\tvfnmane.f64 d0, d1, d2\n"
    "\tvfnmsne.f64 d0, d1, d2\n"
    /* 2 multiplications that are not fused in one IT block. */
    "\titt eq\n"
    "\tvmuleq.f64 d0, d1, d2\n"
    "\tvmlaeq.f64 d0, d1, d2\n"
    "\tbx lr\n"
    "\t.size shewchuk_test_conditional_fma_thumb, .-shewchuk_test_conditional_fma_thumb\n");

#else

/* Written for 32-bit Arm only: tests/CMakeLists.txt builds this file for no
 * other target. */
typedef int shewchuk_test_conditional_fma_unavailable;

#endif
