/*
 * void BattleAddShadowQuads(VertexIndexSet* pVerts, s16 n)
 *
 * Emits n flat quads of a drop shadow. Each 8-byte entry of pVerts gives indices
 * v0-v3. Each polygon owns the next 0x18-byte POLY_F4 in the packet buffer, whose
 * colour and code word is already set; a rejected polygon leaves its slot unused.
 * A quad is linked into the ordering table if v0-v2 face the screen (NCLIP > 0),
 * some vertex is above the bottom clip and some vertex is left of the right clip.
 *
 * Reads g_pCurModelVertices (the projected shadow vertices), g_pCurModelPacket
 * (next free packet), g_pCurModelOt (one ordering table entry, the same for every
 * polygon: no depth sorting), g_ModelClipBottom ((height - 1) << 16) and
 * g_ModelClipRight (width). Writes back g_pCurModelPacket, as a 24-bit address,
 * and g_ModelEmittedPacketCount.
 * g_ModelEmittedPacketCount counts every entry, drawn or not.
 * The GTE matrices must be loaded. One entry past the end of pVerts is read.
 *
 * Assembly in the original: a branch targets a delay slot, and the 24-bit mask is
 * built in $at.
 */
glabel BattleAddShadowQuads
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
    lui     $t9, (0x5000000 >> 16)          # tag length 5 (POLY_F4), in the top byte
    /* Decode the first quad: $t6 = address of vertex 0, V1 and V2 loaded with
       vertices 1 and 2. An index times 8 is its offset in the vertex array;
       (word >> 13) & 0xFFF8 is the second index times 8. */
    lw      $t4, 0x0($a0)
    lhu     $t5, 0x4($a0)
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t6, $t0, $a2
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $a2
    lwc2    $2, 0x0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $a2
    lwc2    $4, 0x0($t0)
    lwc2    $5, 0x4($t0)
    addiu   $t7, $t7, -0x18                 # one packet back: the loop advances before use
    lui     $at, (0xFFFFFF >> 16)           # $t7 is the 24-bit address the ordering table stores
    ori     $at, $at, (0xFFFFFF & 0xFFFF)
    and     $t7, $t7, $at
.LBattleAddShadowQuads_loop:
    lwc2    $0, 0x0($t6)                    # V0 = vertex 0
    lwc2    $1, 0x4($t6)
    beqz    $a1, .LBattleAddShadowQuads_done
     RTPT                                   # delay slot: project V0-V2
    addiu   $a1, $a1, -0x1
    /* Preload the next quad's vertices 0-2. */
    addiu   $a0, $a0, 0x8
    lw      $t4, 0x0($a0)
    lhu     $t5, 0x4($a0)
    addiu   $t7, $t7, 0x18
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t6, $t0, $a2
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
    mfc2    $t3, $14                        # SXY2
    NCLIP                                   # MAC0 = winding of the three screen points
    /* $t0 = address of this quad's vertex 3 ($a0 already points at the next). */
    lhu     $t0, -0x2($a0)
    nop
    sll     $t0, $t0, 3
    addu    $t0, $t0, $a2
    mfc2    $t4, $24                        # MAC0
    addiu   $a3, $a3, 0x1
    blez    $t4, .LBattleAddShadowQuads_loop # back-facing or degenerate
     lwc2   $0, 0x0($t0)                    # delay slot: V0 = vertex 3
    lwc2    $1, 0x4($t0)
    RTPS                                    # project vertex 3
    mfc2    $t4, $14                        # SXY2 = vertex 3 on screen
    /* Vertical clip: an unsigned compare of the whole word, so negative y fails. */
    sltu    $t0, $t1, $v0
    bnez    $t0, .LBattleAddShadowQuads_clipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LBattleAddShadowQuads_clipX
     sltu   $t0, $t3, $v0
    bnez    $t0, .LBattleAddShadowQuads_clipX
     sltu   $t0, $t4, $v0
    beqz    $t0, .LBattleAddShadowQuads_loop
.LBattleAddShadowQuads_clipX:
    /* Horizontal clip, likewise unsigned. */
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LBattleAddShadowQuads_link
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LBattleAddShadowQuads_link
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LBattleAddShadowQuads_link
     andi   $t0, $t4, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LBattleAddShadowQuads_loop
.LBattleAddShadowQuads_link:
     nop
    /* Visible: store the four screen positions and push the packet on the list. */
    sw      $t1, 0x8($t7)
    sw      $t2, 0xC($t7)
    sw      $t3, 0x10($t7)
    sw      $t4, 0x14($t7)
    lw      $t1, 0x0($t8)                   # old head of the list
    sw      $t7, 0x0($t8)
    or      $t1, $t1, $t9
    j       .LBattleAddShadowQuads_loop
     sw     $t1, 0x0($t7)
    /* Point past the last slot and save the state. */
.LBattleAddShadowQuads_done:
    addiu   $t7, $t7, 0x18
    lui     $at, %hi(g_ModelEmittedPacketCount)
    sw      $a3, %lo(g_ModelEmittedPacketCount)($at)
    lui     $at, %hi(g_pCurModelPacket)
    sw      $t7, %lo(g_pCurModelPacket)($at)
    jr      $ra
     nop
.size BattleAddShadowQuads, . - BattleAddShadowQuads
