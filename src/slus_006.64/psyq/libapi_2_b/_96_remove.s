/*
 * void _96_remove(void)
 *
 * BIOS A(72h): removes the kernel's CD-ROM driver (the one _96_init installs).
 * startIntr calls it after hooking the interrupt exit.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the A-table dispatcher
 * at 0xA0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel _96_remove
    addiu   $t2, $zero, 0xA0                    # BIOS A-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x72                    # function A(72h)
.size _96_remove, . - _96_remove
/* Alignment padding. */
    nop
    nop
    nop
