/*
 * void ResetStackPointer(void)
 *
 * Sets $sp and $fp to 0x80200000, the top of the 2 MB of RAM, and $gp to _gp.
 * Whatever was on the stack is abandoned, so the caller must not use stack
 * locals or saved registers afterwards. It is also the tail of start, which
 * runs into it with $ra = MainSystemInit.
 *
 * Hand-written: it writes $gp and the stack and frame pointers directly.
 */
glabel ResetStackPointer
    lui     $sp, (0x80200000 >> 16)
    addu    $fp, $sp, $zero
    lui     $gp, %hi(_gp)
    addiu   $gp, $gp, %lo(_gp)
    jr      $ra
     nop
.size ResetStackPointer, . - ResetStackPointer
