/*
 * Not a function: the four instruction words that _send_pad copies into the BIOS
 * controller code, in two places. SendPadPatchEnd marks where they end. They are
 * never executed here.
 *
 * The symbol's size covers only the first word; the three nops after it belong
 * to the patch too.
 */
glabel SendPadPatch
    and     $v0, $v0, $s5                       # v0 and s5 are the kernel routine's
.size SendPadPatch, . - SendPadPatch
    nop
    nop
    nop
