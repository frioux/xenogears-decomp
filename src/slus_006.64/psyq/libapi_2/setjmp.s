/*
 * int setjmp(jmp_buf buf)
 *
 * Saves the state longjmp needs to come back here -- ra, sp, fp, s0-s7 and gp --
 * into buf (12 words, indexed by the JB_ constants of psyq/setjmp.h) and
 * returns 0. A later longjmp on buf makes this call return a second time.
 *
 * Assembly in the original: it stores ra, gp, sp, fp and s0-s7 at fixed offsets,
 * which no C expresses.
 */
glabel setjmp
    sw      $ra, 0x0($a0)                       # JB_PC
    sw      $gp, 0x2C($a0)                      # JB_GP
    sw      $sp, 0x4($a0)                       # JB_SP
    sw      $fp, 0x8($a0)                       # JB_FP
    sw      $s0, 0xC($a0)                       # JB_S0..JB_S7
    sw      $s1, 0x10($a0)
    sw      $s2, 0x14($a0)
    sw      $s3, 0x18($a0)
    sw      $s4, 0x1C($a0)
    sw      $s5, 0x20($a0)
    sw      $s6, 0x24($a0)
    sw      $s7, 0x28($a0)
    addu    $v0, $zero, $zero
    jr      $ra
     nop
.size setjmp, . - setjmp
