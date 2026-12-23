/*
 * unsigned long GetGp(void)
 *
 * Returns the value of $gp, the global pointer.
 *
 * Assembly in the original: the move from $gp sits in the return delay slot.
 * gcc 2.7.2 places such a copy before the jr $ra and leaves a nop in the slot.
 */
glabel GetGp
    jr      $ra
     addu   $v0, $gp, $zero                 # return value = $gp
.size GetGp, . - GetGp
    nop                                     # two nops pad the function to 16 bytes
    nop
