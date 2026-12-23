/*
 * void CardLongDelayLoop(void)
 *
 * Busy-waits by counting t6 down from 0x31FFFF to -1. Nothing calls it.
 *
 * Assembly in the original: it counts in $t6 while every lower register is free.
 */
glabel CardLongDelayLoop
    /* D_31FFFF is not an object: its "address" is the count 0x31FFFF. */
    lui     $t6, %hi(D_31FFFF)
    addiu   $t6, $t6, %lo(D_31FFFF)
.LCardLongDelayLoop_delay:
    bnez    $t6, .LCardLongDelayLoop_delay
     addiu  $t6, $t6, -0x1
    jr      $ra
     nop
.size CardLongDelayLoop, . - CardLongDelayLoop
/* Alignment padding. */
    nop
    nop
    nop
