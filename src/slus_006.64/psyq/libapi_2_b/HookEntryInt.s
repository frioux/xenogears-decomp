/*
 * void HookEntryInt(jmp_buf buf)
 *
 * BIOS B(19h): makes the kernel's exception handler finish an interrupt by jumping
 * through buf, a setjmp buffer, instead of returning to the interrupted code.
 * startIntr hooks its buffer so that interrupts arrive in trapIntr.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the B-table dispatcher
 * at 0xB0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel HookEntryInt
    addiu   $t2, $zero, 0xB0                    # BIOS B-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x19                    # function B(19h)
.size HookEntryInt, . - HookEntryInt
/* Alignment padding. */
    nop
