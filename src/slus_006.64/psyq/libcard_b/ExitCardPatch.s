/*
 * Not a function: the first of the zero words (nops) that _ExitCard copies over
 * part of the BIOS exception handler. The padding nop after it is copied too.
 */
glabel ExitCardPatch
    nop
.size ExitCardPatch, . - ExitCardPatch
    nop
