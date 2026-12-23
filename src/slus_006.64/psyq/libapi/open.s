/*
 * long open(char *name, unsigned long mode)
 *
 * BIOS function B(32h). Opens a file or device and returns a file descriptor,
 * or -1 on failure.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel open
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x32                # function number, set in the delay slot
.size open, . - open
    nop                                     # pads the stub to 16 bytes
