/*
 * void FlushCache(void)
 *
 * BIOS function A(44h). Flushes the instruction cache; needed after code has
 * been written or patched in memory.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xA0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel FlushCache
    addiu   $t2, $zero, 0xA0                # BIOS A table entry point
    jr      $t2
     addiu  $t1, $zero, 0x44                # function number, set in the delay slot
.size FlushCache, . - FlushCache
    nop                                     # pads the stub to 16 bytes
