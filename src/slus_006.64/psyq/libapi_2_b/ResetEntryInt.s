/*
 * void ResetEntryInt(void)
 *
 * BIOS B(18h): restores the kernel's default way of leaving the exception handler,
 * undoing HookEntryInt. stopIntr calls it.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the B-table dispatcher
 * at 0xB0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel ResetEntryInt
    addiu   $t2, $zero, 0xB0                    # BIOS B-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x18                    # function B(18h)
.size ResetEntryInt, . - ResetEntryInt
/* Alignment padding. */
    nop
