/*
 * void ChangeClearPAD(long flag)
 *
 * BIOS function B(5Bh). Sets whether the BIOS controller handler acknowledges
 * the vertical blank interrupt itself (nonzero) or leaves it pending for other
 * handlers (zero).
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel ChangeClearPAD
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x5b                # function number, set in the delay slot
.size ChangeClearPAD, . - ChangeClearPAD
    nop                                     # pads the stub to 16 bytes
