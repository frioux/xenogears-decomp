/*
 * void InitCARD2(long val)
 *
 * BIOS B(4Ah): initializes the kernel's memory card driver. val tells it whether
 * the controllers are in use as well. InitCARD calls it.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the B-table dispatcher
 * at 0xB0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel InitCARD2
    addiu   $t2, $zero, 0xB0                    # BIOS B-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x4A                    # function B(4Ah)
.size InitCARD2, . - InitCARD2
/* Alignment padding. */
    nop
