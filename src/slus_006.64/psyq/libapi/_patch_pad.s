/*
 * void _patch_pad(void)
 *
 * Patches the BIOS controller driver. It gets the BIOS B table with B(57h)
 * GetB0Table and reads entry 5Bh, the address of the ChangeClearPad routine.
 * From that address it saves two routine addresses (offsets 0x884 and 0x894)
 * in jtbl_800593AC and jtbl_800593B0 for EnablePAD and DisablePAD, zeroes 11
 * words of BIOS code at offset 0x594, and flushes the instruction cache.
 *
 * The body runs inside a critical section that it enters itself; it does not
 * leave it, so the caller calls ExitCriticalSection afterwards. $ra is kept in
 * the global D_800593A4 instead of on the stack.
 *
 * Assembly in the original: it calls the BIOS through a constant address with
 * the function number in $t1, saves $ra in a global, and uses addi, which gcc
 * does not emit for C.
 */
glabel _patch_pad
    lui     $at, %hi(D_800593A4)
    sw      $ra, %lo(D_800593A4)($at)       # save the return address
    jal     EnterCriticalSection
     nop
    /* B(57h) GetB0Table: $v0 = address of the BIOS B function table */
    addiu   $t2, $zero, 0xB0
    jalr    $t2
     addiu  $t1, $zero, 0x57
    lw      $v0, 0x16C($v0)                 # $v0 = entry 0x5B (0x16C / 4), ChangeClearPad
    /* Save the addresses of the routines EnablePAD and DisablePAD jump to. */
    lui     $at, %hi(jtbl_800593AC)
    addi    $v1, $v0, 0x884
    sw      $v1, %lo(jtbl_800593AC)($at)    # EnablePAD's target
    lui     $at, %hi(jtbl_800593B0)
    addi    $v1, $v0, 0x894
    addiu   $t1, $zero, 11                  # number of words to zero
    sw      $v1, %lo(jtbl_800593B0)($at)    # DisablePAD's target
    /* Zero 11 words of BIOS code at $v0 + 0x594 through $v0 + 0x5BC. */
.L_patch_pad_clear:
    addiu   $t1, $t1, -1
    sw      $zero, 0x594($v0)
    bnez    $t1, .L_patch_pad_clear
     addiu  $v0, $v0, 4
    /* The patched code must not be run from a stale instruction cache. */
    jal     FlushCache
     nop
    lui     $ra, %hi(D_800593A4)
    lw      $ra, %lo(D_800593A4)($ra)       # restore the return address
    nop                                     # load delay
    jr      $ra
     nop
.size _patch_pad, . - _patch_pad
