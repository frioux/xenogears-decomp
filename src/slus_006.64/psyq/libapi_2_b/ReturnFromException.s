/*
 * void ReturnFromException(void)
 *
 * BIOS B(17h): leaves the exception handler, restoring the registers saved for the
 * interrupted thread. It does not return to its caller.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the B-table dispatcher
 * at 0xB0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel ReturnFromException
    addiu   $t2, $zero, 0xB0                    # BIOS B-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x17                    # function B(17h)
.size ReturnFromException, . - ReturnFromException
/* Alignment padding. */
    nop
