/*
 * void StartCARD2(void)
 *
 * BIOS B(4Bh): starts the kernel's memory card driver. StartCARD calls it.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the B-table dispatcher
 * at 0xB0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel StartCARD2
    addiu   $t2, $zero, 0xB0                    # BIOS B-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x4B                    # function B(4Bh)
.size StartCARD2, . - StartCARD2
/* Alignment padding. */
    nop
