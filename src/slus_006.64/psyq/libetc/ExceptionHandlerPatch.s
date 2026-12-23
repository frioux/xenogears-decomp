/*
 * Not a callable function: the replacement for the first instructions of the BIOS
 * exception handler. _patch_gte copies these words, and the padding nop after
 * them, over the handler in kernel RAM; execution then runs on into the rest of
 * the handler.
 *
 * It saves at, v0, v1 and ra into the register area of the current thread's
 * control block and reads the COP0 Cause register into v0 for the code that
 * follows. How this differs from the handler it replaces is not visible here.
 *
 * Assembly in the original: exception-entry code that works in $k0, reads a COP0
 * register and does not return.
 */
glabel ExceptionHandlerPatch
    nop
    nop
    addiu   $k0, $zero, 0x100                   # kernel table of tables
    lw      $k0, 0x8($k0)                       # 0x108: process control block
    nop
    lw      $k0, 0x0($k0)                       # current thread control block
    nop
    addi    $k0, $k0, 0x8                       # its saved registers
    sw      $at, 0x4($k0)                       # register n is at offset 4 * n
    sw      $v0, 0x8($k0)
    sw      $v1, 0xC($k0)
    sw      $ra, 0x7C($k0)
    mfc0    $v0, $13                            # COP0 Cause
.size ExceptionHandlerPatch, . - ExceptionHandlerPatch
/* Alignment padding, copied with the patch. */
    nop
