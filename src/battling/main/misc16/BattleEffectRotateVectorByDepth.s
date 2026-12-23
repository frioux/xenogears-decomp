/*
 * void BattleEffectRotateVectorByDepth(SVECTOR* pIn, SVECTOR* pOut, s32 scale)
 *
 * Rotates pIn by the matrix already in the GTE rotation registers, multiplies the
 * result by scale (4.12 fixed point, loaded into IR0) and writes the three s16
 * components to pOut. No translation is applied; pOut->pad is not written. Both
 * steps saturate to s16. No call to it is found in the game.
 *
 * Assembly in the original: the results go through $t0-$t2, one into the jr delay
 * slot, with $v0/$v1/$a3 free.
 */
glabel BattleEffectRotateVectorByDepth
    lwc2    $0, 0x0($a0)                    # VXY0
    lwc2    $1, 0x4($a0)                    # VZ0
    mtc2    $a2, $8                         # IR0 = scale
    nop
    nop
    MVMVA   1, 0, 0, 3, 0                   # MAC1-MAC3 = rotation * V0 >> 12
    /* Feed the rotated vector back in as IR1-IR3. */
    mfc2    $t0, $25
    mfc2    $t1, $26
    mfc2    $t2, $27
    mtc2    $t0, $9
    mtc2    $t1, $10
    mtc2    $t2, $11
    nop
    nop
    GPF     1                               # IR1-IR3 = IR0 * IR1-IR3 >> 12
    mfc2    $t0, $9
    mfc2    $t1, $10
    mfc2    $t2, $11
    sh      $t0, 0x0($a1)
    sh      $t1, 0x2($a1)
    jr      $ra
     sh     $t2, 0x4($a1)                   # delay slot: pOut->vz
.size BattleEffectRotateVectorByDepth, . - BattleEffectRotateVectorByDepth
