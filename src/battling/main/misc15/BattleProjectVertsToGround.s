/*
 * void BattleProjectVertsToGround(SVECTOR* pSrc, SVECTOR* pDst, s32 n)
 *
 * Projects n vertices onto the plane y = 0 along rays from a point light, for the
 * drop shadows. The light is at g_BattleShadowPlaneNormal, which
 * BattleProjectShadowVerts sets to a direction of length about 0x10000 (far away,
 * despite the name). Each vertex is first transformed by the GTE rotation matrix
 * and translation already loaded, giving P. With L the light:
 *
 *     pDst->vx = (P.x * L.y - L.x * P.y) / (L.y - P.y)
 *     pDst->vz = (P.z * L.y - L.z * P.y) / (L.y - P.y)
 *
 * pDst->vy and pad are not written. A vertex level with the light (P.y == L.y)
 * leaves its pDst entry as it was. n must be at least 1. One SVECTOR past the end
 * of pSrc is read. Products are kept to 32 bits.
 *
 * Assembly in the original: the arithmetic runs in $t0-$t9 with $v0/$v1/$a3
 * never touched.
 */
glabel BattleProjectVertsToGround
    /* $t6, $t5, $t4 = L.x, L.y, L.z. */
    lui     $t0, %hi(g_BattleShadowPlaneNormal)
    addiu   $t0, $t0, %lo(g_BattleShadowPlaneNormal)
    lw      $t6, 0x0($t0)
    lw      $t5, 0x4($t0)
    lw      $t4, 0x8($t0)
    /* Preload V0 with the first vertex. */
    lwc2    $0, 0x0($a0)
    lwc2    $1, 0x4($a0)
    addiu   $a0, $a0, 0x8
.LBattleProjectVertsToGround_loop:
    nop
    MVMVA   1, 0, 0, 0, 0                   # MAC1-MAC3 = P = R * V0 + TR
    nop
    /* Preload the next vertex. */
    lwc2    $0, 0x0($a0)
    lwc2    $1, 0x4($a0)
    mfc2    $t8, $26                        # MAC2 = P.y
    mfc2    $t9, $25                        # MAC1 = P.x
    subu    $t2, $t5, $t8                   # $t2 = L.y - P.y
    beqz    $t2, .LBattleProjectVertsToGround_skip
     mult   $t9, $t5
    mflo    $t0
    mfc2    $t3, $27                        # MAC3 = P.z
    addiu   $a1, $a1, 0x8
    /* pDst->vx. The break instructions are the assembler's division checks
       (zero divisor, and 0x80000000 / -1). */
    mult    $t6, $t8
    mflo    $t1
    subu    $t0, $t0, $t1
    negu    $t7, $t3
    div     $zero, $t0, $t2
    bnez    $t2, .LBattleProjectVertsToGround_xNonZero
     nop
    break   7
.LBattleProjectVertsToGround_xNonZero:
    addiu   $at, $zero, -0x1
    bne     $t2, $at, .LBattleProjectVertsToGround_xDivide
     lui    $at, (0x80000000 >> 16)         # delay slot
    bne     $t0, $at, .LBattleProjectVertsToGround_xDivide
     nop
    break   6
.LBattleProjectVertsToGround_xDivide:
    mflo    $t0                             # quotient: x
    mult    $t7, $t5                        # meanwhile start the z numerator, (-P.z) * L.y
    sh      $t0, -0x8($a1)                  # pDst->vx (pDst was already advanced)
    mflo    $t3
    addiu   $a2, $a2, -0x1
    addiu   $a0, $a0, 0x8
    /* pDst->vz. */
    mult    $t4, $t8
    mflo    $t1
    addu    $t0, $t3, $t1
    negu    $t0, $t0
    div     $zero, $t0, $t2
    bnez    $t2, .LBattleProjectVertsToGround_zNonZero
     nop
    break   7
.LBattleProjectVertsToGround_zNonZero:
    addiu   $at, $zero, -0x1
    bne     $t2, $at, .LBattleProjectVertsToGround_zDivide
     lui    $at, (0x80000000 >> 16)
    bne     $t0, $at, .LBattleProjectVertsToGround_zDivide
     nop
    break   6
.LBattleProjectVertsToGround_zDivide:
    mflo    $t0                             # quotient: z
    bnez    $a2, .LBattleProjectVertsToGround_loop
     sh     $t0, -0x4($a1)                  # delay slot: pDst->vz
    jr      $ra
     nop
.LBattleProjectVertsToGround_skip:
    /* Degenerate vertex: step over it. */
    addiu   $a2, $a2, -0x1
    addiu   $a0, $a0, 0x8
    bnez    $a2, .LBattleProjectVertsToGround_loop
     addiu  $a1, $a1, 0x8
    jr      $ra
     nop
.size BattleProjectVertsToGround, . - BattleProjectVertsToGround
