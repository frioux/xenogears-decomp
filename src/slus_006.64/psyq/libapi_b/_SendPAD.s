/*
 * void _SendPAD(void* pDest, int destSize, void* pSrc, int srcSize)
 *
 * Calls the BIOS kernel routine whose address _send_pad left in g_PadSendHook,
 * passing a0-a3 through untouched. SendPAD is its only caller, and the game uses
 * it to send data (the actuator values) to the controllers. Valid only after
 * _send_pad has run, which InitPAD and PAD_init do.
 *
 * Assembly in the original: it keeps $ra at 0x14($sp) of a 0x18-byte frame, not
 * where the compiler puts it.
 */
glabel _SendPAD
    lui     $t1, %hi(g_PadSendHook)
    lw      $t1, %lo(g_PadSendHook)($t1)
    addiu   $sp, $sp, -0x18
    sw      $ra, 0x14($sp)
    jalr    $t1                                 # into the kernel
     nop
    lw      $ra, 0x14($sp)
    addiu   $sp, $sp, 0x18
    jr      $ra
     nop
.size _SendPAD, . - _SendPAD
