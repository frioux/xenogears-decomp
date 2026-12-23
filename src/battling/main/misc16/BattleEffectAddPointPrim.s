/*
 * void BattleEffectAddPointPrim(SVECTOR* pPoint, u32* pOt)
 *
 * Meant to link a primitive with a 3-word body into the ordering table at a depth
 * taken from the GTE, with a GTE screen position at offset 8. It does not work as
 * written, and no call to it is found in the game:
 *   - it forms (view origin - *pPoint) on the stack and loads it into V0, but
 *     issues no perspective transform, so SXY2 and SZ3 are left over from
 *     whatever ran before;
 *   - the primitive's address is pPoint plus the stack address of that vector;
 *   - it lowers $sp by 0x28 and returns without restoring it.
 *
 * The draw buffer index is read and the result discarded. The primitive's words
 * at +4 and +0xC are not written.
 *
 * Assembly in the original: the GTE loads are followed by two nops and no command
 * word, and the 24-bit address mask is built in $at.
 */
glabel BattleEffectAddPointPrim
    addiu   $sp, $sp, -0x28
    addu    $a2, $a0, $zero
    sw      $ra, 0x20($sp)
    /* sp+0x10 = SVECTOR (view origin - *pPoint), from the low halfwords of the
       origin's vx, vy and vz. */
    lui     $t0, %hi(g_BattleViewOrigin)
    lhu     $t0, %lo(g_BattleViewOrigin)($t0)
    lhu     $t1, 0x0($a0)
    nop
    subu    $t0, $t0, $t1
    sh      $t0, 0x10($sp)
    lui     $t0, %hi(g_BattleViewOriginY)
    lhu     $t0, %lo(g_BattleViewOriginY)($t0)
    lhu     $t1, 0x2($a0)
    nop
    subu    $t0, $t0, $t1
    sh      $t0, 0x12($sp)
    lui     $t0, %hi(D_80096FB0)
    lhu     $t0, %lo(D_80096FB0)($t0)
    lhu     $t1, 0x4($a0)
    nop
    subu    $t0, $t0, $t1
    sh      $t0, 0x14($sp)
    /* This value is overwritten by the next address before any use. */
    lui     $v0, %hi(g_BattleDrawBufferIndex)
    lbu     $v0, %lo(g_BattleDrawBufferIndex)($v0)
    nop
    sll     $v0, $v0, 4
    addiu   $v0, $v0, 0x10
    addiu   $v0, $sp, 0x10
    addu    $a2, $a2, $v0                   # $a2 = the primitive: pPoint + (sp + 0x10)
    lwc2    $0, 0x0($v0)                    # VXY0
    lwc2    $1, 0x4($v0)                    # VZ0
    nop                                     # no GTE command follows
    nop
    addiu   $v0, $a2, 0x8
    swc2    $14, 0x0($v0)                   # SXY2 -> primitive + 8
    addiu   $v0, $sp, 0x18
    mfc2    $t4, $19                        # SZ3
    nop
    sra     $t4, $t4, 2
    sw      $t4, 0x0($v0)
    /* Byte offset of the ordering table entry: (SZ3 >> 4) words. */
    lw      $a0, 0x18($sp)
    nop
    sra     $a0, $a0, 2
    sll     $a0, $a0, 2
    addu    $a0, $a1, $a0
    /* Link: the entry gets the primitive's 24-bit address, the primitive's tag
       gets the old entry and length 3. */
    addu    $a1, $a2, $zero
    lui     $at, (0xFFFFFF >> 16)
    ori     $at, $at, (0xFFFFFF & 0xFFFF)
    and     $a1, $a1, $at
    lw      $t0, 0x0($a0)
    sw      $a1, 0x0($a0)
    lui     $at, (0x3000000 >> 16)
    or      $t0, $t0, $at
    sw      $t0, 0x0($a2)
    jr      $ra
     nop
.size BattleEffectAddPointPrim, . - BattleEffectAddPointPrim
