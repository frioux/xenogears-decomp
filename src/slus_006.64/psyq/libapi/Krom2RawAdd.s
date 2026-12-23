/*
 * long Krom2RawAdd(unsigned long sjisCode)
 *
 * BIOS function B(51h). Returns the address in the BIOS ROM of the kanji font
 * bitmap for a Shift-JIS character code.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel Krom2RawAdd
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x51                # function number, set in the delay slot
.size Krom2RawAdd, . - Krom2RawAdd
    nop                                     # pads the stub to 16 bytes
