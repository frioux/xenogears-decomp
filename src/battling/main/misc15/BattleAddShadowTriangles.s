/*
 * void BattleAddShadowTriangles(VertexIndexSet* pVerts, s16 n)
 *
 * Emits n flat triangles of a drop shadow. Each 8-byte entry of pVerts gives
 * indices v0-v2 (v3 is ignored). Each polygon owns the next 0x14-byte POLY_F3 in
 * the packet buffer, whose colour and code word is already set; a rejected
 * polygon leaves its slot unused. A triangle is linked into the ordering table if
 * some vertex is above the bottom clip, it faces the screen (NCLIP > 0) and some
 * vertex is left of the right clip.
 *
 * Reads g_pCurModelVertices (the projected shadow vertices), g_pCurModelPacket
 * (next free packet), g_pCurModelOt (one ordering table entry, the same for every
 * polygon: no depth sorting), g_ModelClipBottom ((height - 1) << 16) and
 * g_ModelClipRight (width). Writes back g_pCurModelPacket, as a 24-bit address,
 * and g_ModelEmittedPacketCount.
 * g_ModelEmittedPacketCount counts the triangles that pass the vertical test.
 * The GTE matrices must be loaded. One entry past the end of pVerts is read.
 *
 * Assembly in the original: a branch targets a delay slot, and the 24-bit mask is
 * built in $at.
 */
glabel BattleAddShadowTriangles
    /* $a2 = vertices, $a3 = packet count, $t7 = packet, $t8 = OT entry,
       $v0 = bottom clip, $v1 = right clip. */
    lui     $a2, %hi(g_pCurModelVertices)
    lw      $a2, %lo(g_pCurModelVertices)($a2)
    lui     $a3, %hi(g_ModelEmittedPacketCount)
    lw      $a3, %lo(g_ModelEmittedPacketCount)($a3)
    lui     $t7, %hi(g_pCurModelPacket)
    lw      $t7, %lo(g_pCurModelPacket)($t7)
    lui     $t8, %hi(g_pCurModelOt)
    lw      $t8, %lo(g_pCurModelOt)($t8)
    lui     $v0, %hi(g_ModelClipBottom)
    lw      $v0, %lo(g_ModelClipBottom)($v0)
    lui     $v1, %hi(g_ModelClipRight)
    lw      $v1, %lo(g_ModelClipRight)($v1)
    lui     $t9, (0x4000000 >> 16)          # tag length 4 (POLY_F3), in the top byte
    /* Load the first triangle into V0-V2. An index times 8 is its offset in the
       vertex array; (word >> 13) & 0xFFF8 is the second index times 8. */
    lw      $t4, 0x0($a0)
    lhu     $t5, 0x4($a0)
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t0, $t0, $a2
    lwc2    $0, 0x0($t0)
    lwc2    $1, 0x4($t0)
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $a2
    lwc2    $2, 0x0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $a2
    lwc2    $4, 0x0($t0)
    lwc2    $5, 0x4($t0)
    addiu   $t7, $t7, -0x14                 # one packet back: the loop advances before use
    lui     $at, (0xFFFFFF >> 16)           # $t7 is the 24-bit address the ordering table stores
    ori     $at, $at, (0xFFFFFF & 0xFFFF)
    and     $t7, $t7, $at
.LBattleAddShadowTriangles_loop:
    RTPT                                    # project V0-V2; finishes while the next indices are decoded
    beqz    $a1, .LBattleAddShadowTriangles_done
     addiu  $a1, $a1, -0x1                  # delay slot: count this entry
    /* Preload the next triangle into V0-V2. */
    addiu   $a0, $a0, 0x8
    lw      $t4, 0x0($a0)
    lhu     $t5, 0x4($a0)
    addiu   $t7, $t7, 0x14
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t0, $t0, $a2
    lwc2    $0, 0x0($t0)
    lwc2    $1, 0x4($t0)
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $a2
    lwc2    $2, 0x0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $a2
    lwc2    $4, 0x0($t0)
    lwc2    $5, 0x4($t0)
    mfc2    $t1, $12                        # SXY0: y in the high half, x in the low half
    mfc2    $t2, $13                        # SXY1
    /* Vertical clip: an unsigned compare of the whole word, so negative y fails. */
    sltu    $t0, $t1, $v0
    mfc2    $t3, $14                        # SXY2
    NCLIP                                   # MAC0 = winding of the three screen points
    bnez    $t0, .LBattleAddShadowTriangles_facing
     sltu   $t0, $t2, $v0
    bnez    $t0, .LBattleAddShadowTriangles_facing
     sltu   $t0, $t3, $v0
    beqz    $t0, .LBattleAddShadowTriangles_loop
.LBattleAddShadowTriangles_facing:
     mfc2   $t0, $24                        # MAC0; reached in the delay slot and by the branches above
    addiu   $a3, $a3, 0x1                   # counted here, before the facing test
    blez    $t0, .LBattleAddShadowTriangles_loop # back-facing or degenerate
    /* Horizontal clip, likewise unsigned. */
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LBattleAddShadowTriangles_link
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LBattleAddShadowTriangles_link
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LBattleAddShadowTriangles_loop
.LBattleAddShadowTriangles_link:
    /* Visible: store the three screen positions and push the packet on the list. */
     nop
    sw      $t1, 0x8($t7)
    sw      $t2, 0xC($t7)
    sw      $t3, 0x10($t7)
    lw      $t1, 0x0($t8)                   # old head of the list
    sw      $t7, 0x0($t8)
    or      $t1, $t1, $t9
    j       .LBattleAddShadowTriangles_loop
     sw     $t1, 0x0($t7)
    /* Point past the last slot and save the state. */
.LBattleAddShadowTriangles_done:
    addiu   $t7, $t7, 0x14
    lui     $at, %hi(g_ModelEmittedPacketCount)
    sw      $a3, %lo(g_ModelEmittedPacketCount)($at)
    lui     $at, %hi(g_pCurModelPacket)
    sw      $t7, %lo(g_pCurModelPacket)($at)
    jr      $ra
     nop
.size BattleAddShadowTriangles, . - BattleAddShadowTriangles
