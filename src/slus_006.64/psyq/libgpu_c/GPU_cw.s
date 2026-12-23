/*
 * void GPU_cw(u_long command)
 *
 * BIOS A(49h): sends one command word to the GPU's GP0 port.
 *
 * Assembly in the original: a BIOS call stub. It jumps to the A-table dispatcher
 * at 0xA0 with the function number in $t1, leaving the arguments and $ra as the
 * caller set them, so the BIOS returns straight to the caller.
 */
glabel GPU_cw
    addiu   $t2, $zero, 0xA0                    # BIOS A-table entry point
    jr      $t2
     addiu  $t1, $zero, 0x49                    # function A(49h)
.size GPU_cw, . - GPU_cw
/* Alignment padding. */
    nop
