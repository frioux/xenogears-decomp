/*
 * void PAD_init2(char *buf1, long len1, char *buf2, long len2)
 *
 * BIOS function B(15h). The BIOS PAD_init, an older call that sets up and
 * starts controller reading. BIOS documentation gives its arguments as (type,
 * button_dest, unused, unused); libapi.c passes its two buffers and their
 * lengths through.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel PAD_init2
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x15                # function number, set in the delay slot
.size PAD_init2, . - PAD_init2
    nop                                     # pads the stub to 16 bytes
