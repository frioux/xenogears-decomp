/*
 * void ModelDrawLitPolyFT3(ModelPacketNode* pPolys, short count)   (pPolys in a0, count in a1)
 *
 * Draws a run of flat textured triangles (POLY_FT3), lit at draw time. Render mode 1 of the
 * FT3 packet type.
 *
 * Called through g_ModelPacketTypes by ModelRenderPacket. a0 points at the run's index
 * records, 8 bytes per polygon: three u16 vertex indices and 2 bytes this routine does not
 * read. a1 is the number of polygons. Vertices are SVECTORs in g_pCurModelVertices.
 *
 * g_pCurModelLightData holds one face normal (SVECTOR, 8 bytes) per triangle. Each triangle is
 * projected and dropped if back-facing or off screen; otherwise NCS turns its normal into a
 * light colour, which replaces the packet's colour (the code byte is kept), and the packet is
 * linked at g_pCurModelOt[OTZ >> g_GfxOTDepthShift]; OTZ == 0 skips it (the count in
 * g_ModelEmittedPacketCount still includes it). UVs, CLUT and texture page are already in the
 * packet. The GTE rotation, translation, projection, light matrix, light colour matrix and
 * back colour must be set. ZSF3 too.
 *
 * Reads g_pCurModelVertices, g_pCurModelPacket, g_pCurModelOt, g_ModelClipRight,
 * g_ModelClipBottom, g_GfxOTDepthShift, g_pCurModelLightData. Writes the packets, the ordering
 * table, g_ModelEmittedPacketCount, g_pCurModelLightData (advanced past the whole run) and
 * g_pCurModelPacket (advanced by one packet for every polygon, drawn or not; its top address
 * byte can be left cleared). Clobbers at, v0, v1, a0-a3, t0-t9.
 *
 * The "transform overflowed" test reads data register 31 (LZCR) with mfc2, not the FLAG
 * control register (cfc2 $31). LZCR is a small positive count, so the bltz after it is never
 * taken.
 *
 * Hand-written: it saves s0-s7 below $sp without moving $sp, branches to instructions that sit
 * in delay slots.
 *
 * All exits go through .LModelDrawPolysAverageZ_exit in ModelDrawPolysAverageZ.s, which adds
 * a3 (the packet size) to s3, stores g_pCurModelPacket and g_ModelEmittedPacketCount, restores
 * s0-s7 and returns.
 */
glabel ModelDrawLitPolyFT3
    /* Save s0-s7 and load the model globals: s0 = vertices, s2 = emitted count, s3 = packet, s4
     * = OT, v0 = clip bottom, v1 = clip width, t7 = OT depth shift. t8 = OT tag length (7
     * words), t9 = light data.
     */
    sw      $s0, -0x4($sp)                      # s0-s7 are saved below $sp; no frame
    sw      $s1, -0x8($sp)
    sw      $s2, -0x10($sp)
    sw      $s3, -0x14($sp)
    sw      $s4, -0x18($sp)
    sw      $s5, -0x1C($sp)
    sw      $s6, -0x20($sp)
    sw      $s7, -0x24($sp)
    lui     $s0, %hi(g_pCurModelVertices)
    lw      $s0, %lo(g_pCurModelVertices)($s0)
    lui     $s2, %hi(g_ModelEmittedPacketCount)
    lw      $s2, %lo(g_ModelEmittedPacketCount)($s2)
    lui     $s3, %hi(g_pCurModelPacket)
    lw      $s3, %lo(g_pCurModelPacket)($s3)
    lui     $s4, %hi(g_pCurModelOt)
    lw      $s4, %lo(g_pCurModelOt)($s4)
    lui     $v0, %hi(g_ModelClipBottom)
    lw      $v0, %lo(g_ModelClipBottom)($v0)
    lui     $v1, %hi(g_ModelClipRight)
    lw      $v1, %lo(g_ModelClipRight)($v1)
    lui     $t7, %hi(g_GfxOTDepthShift)
    lw      $t7, %lo(g_GfxOTDepthShift)($t7)
    lui     $s6, (0xFFFFFF >> 16)               # s6 = 24-bit address / colour mask
    ori     $s6, $s6, (0xFFFFFF & 0xFFFF)
    lui     $t8, (0x7000000 >> 16)
    lui     $t9, %hi(g_pCurModelLightData)
    lw      $t9, %lo(g_pCurModelLightData)($t9)

    /* Fetch the first polygon's indices. A vertex address is g_pCurModelVertices + index * 8.
     * Vertex 0 stays as a pointer in t6, since lighting overwrites V0. s3 starts one packet
     * early because the loop advances it first.
     */
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t0, $t4, 13                        # (index 1) * 8
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0x0($t0)                        # VXY1, VZ1 = vertex 1
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $s0
    lwc2    $4, 0x0($t0)                        # VXY2, VZ2 = vertex 2
    lwc2    $5, 0x4($t0)
    addiu   $s3, $s3, -0x20

    /* Project the three vertices. */
.LModelDrawLitPolyFT3_loop:
    lwc2    $0, 0x0($t6)                        # VXY0, VZ0 = vertex 0
    lwc2    $1, 0x4($t6)
    beqz    $a1, .LModelDrawLitPolyFT3_done     # all polygons done?
     RTPT

    /* Fetch the next polygon's vertices while the current one is still to be tested (this reads
     * one record past the end of the run). t9 is then one normal ahead of the current triangle.
     */
    addiu   $a1, $a1, -0x1
    addiu   $a0, $a0, 0x8
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    addiu   $s3, $s3, 0x20
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    addiu   $t9, $t9, 0x8
    srl     $t0, $t4, 13                        # (index 1) * 8
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0x0($t0)                        # VXY1, VZ1 = vertex 1
    lwc2    $3, 0x4($t0)
    sll     $t1, $t5, 3
    addu    $t1, $t1, $s0
    lwc2    $4, 0x0($t1)                        # VXY2, VZ2 = vertex 2
    lwc2    $5, 0x4($t1)

    /* Backface test (issued here, result read below) and screen test on the current triangle:
     * keep it if some vertex has y above the clip line (unsigned compare of the whole SXY word
     * with (height - 1) << 16, so negative y fails too) and some vertex, not necessarily the
     * same one, has x below the width.
     */
    mfc2    $t0, $31                            # LZCR, not FLAG (see header)
    mfc2    $t1, $12                            # t1 = SXY0
    bltz    $t0, .LModelDrawLitPolyFT3_loop
     sltu   $t0, $t1, $v0
    mfc2    $t2, $13                            # t2 = SXY1
    mfc2    $t3, $14                            # t3 = SXY2
    NCLIP                                       # MAC0 = winding of the screen triangle
    bnez    $t0, .LModelDrawLitPolyFT3_yOnScreen
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawLitPolyFT3_yOnScreen
     sltu   $t0, $t3, $v0
    beqz    $t0, .LModelDrawLitPolyFT3_loop
.LModelDrawLitPolyFT3_yOnScreen:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyFT3_onScreen
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyFT3_onScreen
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawLitPolyFT3_loop

    /* Visible: store the positions, drop it if back-facing or at depth 0. */
.LModelDrawLitPolyFT3_onScreen:
     mfc2   $t0, $24                            # t0 = MAC0 from NCLIP
    sw      $t1, 0x8($s3)
    blez    $t0, .LModelDrawLitPolyFT3_loop     # back-facing or degenerate
     sw     $t2, 0x10($s3)
    AVSZ3                                       # OTZ = scaled mean of SZ1-3
    sw      $t3, 0x18($s3)
    and     $s3, $s3, $s6                       # OT links hold 24-bit addresses
    mfc2    $t0, $7                             # t0 = OTZ
    addiu   $s2, $s2, 0x1                       # count the packet
    beqz    $t0, .LModelDrawLitPolyFT3_loop
     lwc2   $0, -0x8($t9)                       # delay slot: V0 = face normal
    lwc2    $1, -0x4($t9)
    NCS                                         # RGB2 = light colour for V0
    srav    $t0, $t0, $t7
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4

    /* Lit colour plus the packet's code byte, then link the packet. */
    lbu     $t1, 0x7($s3)
    mfc2    $t2, $22                            # t2 = RGB2
    sll     $t1, $t1, 24
    and     $t2, $t2, $s6
    or      $t1, $t1, $t2
    sw      $t1, 0x4($s3)
    lw      $t1, 0x0($t0)
    sw      $s3, 0x0($t0)
    or      $t1, $t1, $t8
    j       .LModelDrawLitPolyFT3_loop
     sw     $t1, 0x0($s3)

    /* End of run: save the light data cursor, then leave with a3 = packet size. */
.LModelDrawLitPolyFT3_done:
    lui     $at, %hi(g_pCurModelLightData)
    sw      $t9, %lo(g_pCurModelLightData)($at)
    ori     $a3, $zero, 0x20                    # a3 = sizeof(POLY_FT3)
    j       .LModelDrawPolysAverageZ_exit
     nop
.size ModelDrawLitPolyFT3, . - ModelDrawLitPolyFT3
