/*
 * void _bu_init(void)
 *
 * BIOS function A(70h). Initializes the memory card file system (the "bu"
 * devices).
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xA0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel _bu_init
    addiu   $t2, $zero, 0xA0                # BIOS A table entry point
    jr      $t2
     addiu  $t1, $zero, 0x70                # function number, set in the delay slot
.size _bu_init, . - _bu_init
    nop                                     # pads the stub to 16 bytes
