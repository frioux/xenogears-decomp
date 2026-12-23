/*
 * void DeliverEvent(unsigned long class, unsigned long spec)
 *
 * BIOS function B(07h). Delivers the event of the given class and spec to the
 * event blocks opened for it.
 *
 * Arguments and return value pass straight between the caller and the BIOS;
 * $t1 and $t2 carry the function number and the table address.
 *
 * Assembly in the original: it jumps to the fixed address 0xB0 with the
 * function number in $t1, which no C call does, and it has no return of its
 * own (the BIOS returns directly to the caller).
 */
glabel DeliverEvent
    addiu   $t2, $zero, 0xB0                # BIOS B table entry point
    jr      $t2
     addiu  $t1, $zero, 0x7                 # function number, set in the delay slot
.size DeliverEvent, . - DeliverEvent
    nop                                     # pads the stub to 16 bytes
