/*
 * void ChangeClearRCnt(int counter, int clear)
 *
 * BIOS C(0Ah): sets whether the kernel's own handler acknowledges the interrupt of
 * a root counter (0-2) or of the vertical blank (3). setIntr passes 1 when the game
 * installs no handler for that interrupt and 0 when it does.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the C-table dispatcher
 * at 0xC0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel ChangeClearRCnt
    addiu   $t2, $zero, 0xC0                    # BIOS C-table entry point
    jr      $t2
     addiu  $t1, $zero, 0xA                     # function C(0Ah)
.size ChangeClearRCnt, . - ChangeClearRCnt
/* Alignment padding. */
    nop
