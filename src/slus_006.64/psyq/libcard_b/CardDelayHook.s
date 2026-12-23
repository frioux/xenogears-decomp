/*
 * A delay that _patch_card2 splices into the BIOS kernel; not a C-callable
 * function.
 *
 * As assembled, the first five words are a call to CardDelayHook. _patch_card2
 * exchanges them with five instructions of the kernel: the kernel then holds the
 * call, and this code holds the displaced instructions, followed by a
 * 200-iteration delay loop and a return into the kernel. The delay clobbers t0.
 *
 * Assembly in the original: the words are patched at run time, and as written
 * they call the function itself.
 */
glabel CardDelayHook
    /* The five words that are exchanged with the kernel's. */
    lui     $t0, %hi(CardDelayHook)
    addiu   $t0, $t0, %lo(CardDelayHook)
    jalr    $t0
     nop
    nop

    nop
    addiu   $t0, $zero, 200
.LCardDelayHook_delay:
    addiu   $t0, $t0, -0x1
    bnez    $t0, .LCardDelayHook_delay
     nop
    jr      $ra
     nop
.size CardDelayHook, . - CardDelayHook
