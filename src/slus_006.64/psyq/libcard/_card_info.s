/*
 * long _card_info(long chan)
 *
 * BIOS A(ABh): starts a status request to the memory card on channel chan. The
 * outcome is reported through the memory card events, not the return value.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the A-table dispatcher
 * at 0xA0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel _card_info
    addiu   $t2, $zero, 0xA0                    # BIOS A-table entry point
    jr      $t2
     addiu  $t1, $zero, 0xAB                    # function A(ABh)
.size _card_info, . - _card_info
/* Alignment padding. */
    nop
