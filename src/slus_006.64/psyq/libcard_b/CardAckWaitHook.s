/*
 * The memory card hook that _patch_card installs; not a C-callable function.
 *
 * The first five words are a trampoline. _patch_card copies them into the kernel
 * routine, and from there they jump to D_8004E894 in this file. (Run in place,
 * they just fall through to it.)
 *
 * The body at D_8004E894 expects v1 = 0x1F800000, the base of the hardware
 * registers, from the kernel code it replaced. If the controller/memory card
 * interrupt (bit 7 of I_MASK) is disabled it returns through $ra. Otherwise it
 * waits until bit 7 of JOY_STAT (the /ACK input) clears and jumps back into the
 * kernel at the address in jtbl_800593E8. It clobbers v0.
 *
 * Assembly in the original: it jumps through registers into and out of patched
 * kernel code.
 */
glabel CardAckWaitHook
    lui     $v0, %hi(D_8004E894)
    addiu   $v0, $v0, %lo(D_8004E894)
    jr      $v0
     nop
    nop

glabel D_8004E894
    lw      $v0, 0x1074($v1)                    # I_MASK
    nop
    andi    $v0, $v0, 0x80                      # IRQ7: controller and memory card
    beqz    $v0, .LCardAckWaitHook_return
     nop
.LCardAckWaitHook_wait:
    lw      $v0, 0x1044($v1)                    # JOY_STAT
    nop
    andi    $v0, $v0, 0x80                      # /ACK input still low
    bnez    $v0, .LCardAckWaitHook_wait
     nop
    lui     $v0, %hi(jtbl_800593E8)
    lw      $v0, %lo(jtbl_800593E8)($v0)        # resume address set by _patch_card
    nop
    jr      $v0
     nop
.LCardAckWaitHook_return:
    jr      $ra
     nop
.size CardAckWaitHook, . - CardAckWaitHook
