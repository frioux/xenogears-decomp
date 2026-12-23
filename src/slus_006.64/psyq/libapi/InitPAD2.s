/*
 * void InitPAD2(char *buf1, long len1, char *buf2, long len2)
 *
 * BIOS function B(12h). The BIOS InitPad: registers the two controller receive
 * buffers and their sizes.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel InitPAD2
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x12                # function number, set in the delay slot
.size InitPAD2, . - InitPAD2
    nop                                     # pads the stub to 16 bytes
