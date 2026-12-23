/*
 * int SysDeqIntRP(int prio, u_long *entry)
 *
 * BIOS function C(03h). Removes an interrupt handler entry from the BIOS
 * handler chain of the given priority.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xC0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel SysDeqIntRP
    addiu   $t2, $zero, 0xC0                # BIOS C table entry point
    jr      $t2
     addiu  $t1, $zero, 0x3                 # function number, set in the delay slot
.size SysDeqIntRP, . - SysDeqIntRP
    nop                                     # pads the stub to 16 bytes
