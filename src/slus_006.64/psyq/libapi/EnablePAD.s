/*
 * void EnablePAD(void)
 *
 * Enables the BIOS controller driver: jumps to the routine whose address
 * _patch_pad stored in jtbl_800593AC (offset 0x884 from the BIOS
 * ChangeClearPad routine). _patch_pad must have run first. Clobbers $t1.
 *
 * Assembly in the original: it is a tail jump through a pointer in $t1 that
 * leaves $ra for the target to return with. gcc 2.7.2 calls through a function
 * pointer with a stack frame and jalr.
 */
glabel EnablePAD
    lui     $t1, %hi(jtbl_800593AC)
    lw      $t1, %lo(jtbl_800593AC)($t1)    # $t1 = BIOS routine address
    nop                                     # load delay
    jr      $t1                             # tail jump: the routine returns to our caller
     nop
.size EnablePAD, . - EnablePAD
