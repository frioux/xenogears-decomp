/*
 * long OpenEvent(unsigned long class, long spec, long mode, long (*func)())
 *
 * BIOS function B(08h). Allocates an event control block and returns its
 * descriptor, or -1 on failure. The event starts disabled.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel OpenEvent
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x8                 # function number, set in the delay slot
.size OpenEvent, . - OpenEvent
    nop                                     # pads the stub to 16 bytes
