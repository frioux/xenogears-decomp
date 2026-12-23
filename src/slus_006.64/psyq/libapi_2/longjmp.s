/*
 * void longjmp(jmp_buf buf, int value)
 *
 * Restores ra, sp, fp, s0-s7 and gp from buf, as setjmp saved them, and returns
 * value to the setjmp call that filled buf. value is passed through unchanged:
 * a value of 0 is not turned into 1.
 *
 * The function has no `jr $ra` of its own: it runs on into CLIPEvbf, the empty
 * function that follows it, whose return completes the jump.
 *
 * Assembly in the original: it loads sp and gp from memory and ends without a
 * return.
 */
glabel longjmp
    lw      $ra, 0x0($a0)                       # JB_PC
    lw      $gp, 0x2C($a0)                      # JB_GP
    lw      $sp, 0x4($a0)                       # JB_SP
    lw      $fp, 0x8($a0)                       # JB_FP
    lw      $s0, 0xC($a0)                       # JB_S0..JB_S7
    lw      $s1, 0x10($a0)
    lw      $s2, 0x14($a0)
    lw      $s3, 0x18($a0)
    lw      $s4, 0x1C($a0)
    lw      $s5, 0x20($a0)
    lw      $s6, 0x24($a0)
    lw      $s7, 0x28($a0)
    addu    $v0, $a1, $zero                     # setjmp's second return value
.size longjmp, . - longjmp
