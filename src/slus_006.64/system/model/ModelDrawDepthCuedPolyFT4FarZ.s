/*
 * void ModelDrawDepthCuedPolyFT4FarZ(ModelPacketNode* pPolys, short count)   (pPolys in a0, count in a1)
 *
 * Draws a run of depth-cued, flat textured quads (POLY_FT4), sorted by the farthest of their
 * four vertices. Render mode 5 of the FT4 packet types.
 *
 * Called through g_ModelPacketTypes by ModelRenderPacket. a0 points at the run's index
 * records, 8 bytes per polygon: four u16 vertex indices. a1 is the number of polygons.
 * Vertices are SVECTORs in g_pCurModelVertices.
 *
 * Each quad is projected, dropped if back-facing (judged on the first three vertices) or off
 * screen, and otherwise gets its four screen coordinates and a colour: g_NearColor blended
 * toward the GTE far colour by IR0, the depth-cue factor of vertex 3. The packet's code byte
 * is kept except bit 0 (raw texture), which is cleared so that a texture is tinted by the
 * colour. It is linked at g_pCurModelOt[maxSZ >> (g_GfxOTDepthShift + 2)]; maxSZ == 0 skips it
 * (the count in g_ModelEmittedPacketCount still includes it). The GTE rotation, translation,
 * projection, far colour and depth-cue coefficients must be set. UVs, CLUT and texture page
 * are already in the packet.
 *
 * Reads g_pCurModelVertices, g_pCurModelPacket, g_pCurModelOt, g_ModelClipRight,
 * g_ModelClipBottom, g_GfxOTDepthShift, g_NearColor. Writes the packets, the ordering table,
 * g_ModelEmittedPacketCount and g_pCurModelPacket (advanced by one packet for every polygon,
 * drawn or not; its top address byte can be left cleared). Clobbers at, v0, v1, a0-a3, t0-t9.
 *
 * The "transform overflowed" test reads data register 31 (LZCR) with mfc2, not the FLAG
 * control register (cfc2 $31). LZCR is a small positive count, so the bltz after it is never
 * taken. This applies to both copies of the test.
 *
 * Hand-written: it saves s0-s7 below $sp without moving $sp, branches to instructions that sit
 * in delay slots, uses addi (which traps on overflow) and builds a mask through $at by hand.
 *
 * All exits go through .LModelDrawPolysAverageZ_exit in ModelDrawPolysAverageZ.s, which adds
 * a3 (the packet size) to s3, stores g_pCurModelPacket and g_ModelEmittedPacketCount, restores
 * s0-s7 and returns.
 */
glabel ModelDrawDepthCuedPolyFT4FarZ
    /* Packet layout: t9 = distance between the vertex positions, t8 = OT tag length (9 words),
     * a3 = packet size.
     */
    ori     $t9, $zero, 0x8
    lui     $t8, (0x9000000 >> 16)
    ori     $a3, $zero, 0x28

    /* Save s0-s7 and load the model globals: s0 = vertices, s2 = emitted count, s3 = packet, s4
     * = OT, v0 = clip bottom, v1 = clip width, t7 = OT depth shift.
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

    /* Fetch the first polygon's indices. A vertex address is g_pCurModelVertices + index * 8.
     * Vertex 0 stays as a pointer in t6, since vertex 3 later overwrites V0.
     */
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    addi    $t7, $t7, 0x2                       # 2 more bits: raw SZ is about 4 x OTZ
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

    /* RGBC = g_NearColor, the input of every DPCS. s3 starts one packet early because the loop
     * advances it first.
     */
    lui     $t0, %hi(g_NearColor)
    lw      $t0, %lo(g_NearColor)($t0)
    subu    $s3, $s3, $a3
    mtc2    $t0, $6
    lui     $s6, (0xFFFFFF >> 16)               # s6 = 24-bit address / colour mask
    ori     $s6, $s6, (0xFFFFFF & 0xFFFF)

    /* Project vertices 0-2: SXY0-2, SZ1-3. */
.LModelDrawDepthCuedPolyFT4FarZ_loop:
    lwc2    $0, 0x0($t6)                        # VXY0, VZ0 = vertex 0
    lwc2    $1, 0x4($t6)
    beqz    $a1, .LModelDrawPolysAverageZ_exit                     # all polygons done?
     RTPT

    /* Fetch the next polygon's vertices while the current one is still to be tested (this reads
     * one record past the end of the run).
     */
    addiu   $a1, $a1, -0x1
    addiu   $a0, $a0, 0x8
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    addu    $s3, $s3, $a3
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

    /* Backface test on the first three vertices, then project vertex 3. RTPS pushes the FIFOs,
     * so SXY2 is vertex 3 and SZ0-3 are vertices 0-3.
     */
    mfc2    $t0, $31                            # LZCR, not FLAG (see header)
    mfc2    $t1, $12                            # t1 = SXY0
    bltz    $t0, .LModelDrawDepthCuedPolyFT4FarZ_loop
     mfc2   $t2, $13                            # t2 = SXY1
    mfc2    $t3, $14                            # t3 = SXY2
    NCLIP                                       # MAC0 = winding of the screen triangle
    lhu     $t5, -0x2($a0)                      # t5 = index 3 of the current polygon
    and     $s3, $s3, $s6                       # OT links hold 24-bit addresses
    mfc2    $t4, $24                            # t4 = MAC0 from NCLIP
    sll     $t0, $t5, 3
    blez    $t4, .LModelDrawDepthCuedPolyFT4FarZ_loop # back-facing or degenerate
     addu   $t0, $t0, $s0
    lwc2    $0, 0x0($t0)
    lwc2    $1, 0x4($t0)
    RTPS                                        # project vertex 3, which also sets IR0
    mfc2    $t0, $31                            # LZCR, not FLAG (see header)
    mfc2    $t4, $14                            # t4 = SXY2 = vertex 3
    bltz    $t0, .LModelDrawDepthCuedPolyFT4FarZ_loop

    /* Screen test: keep the quad if some vertex has y above the clip line (unsigned compare of
     * the whole SXY word with (height - 1) << 16, so negative y fails too) and some vertex, not
     * necessarily the same one, has x below the width.
     */
     sltu   $t0, $t1, $v0
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_yOnScreen
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_yOnScreen
     sltu   $t0, $t3, $v0
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_yOnScreen
     sltu   $t0, $t4, $v0
    beqz    $t0, .LModelDrawDepthCuedPolyFT4FarZ_loop
.LModelDrawDepthCuedPolyFT4FarZ_yOnScreen:
     DPCS                                       # delay slot: RGB2 = depth-cued RGBC
    andi    $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_onScreen
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_onScreen
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_onScreen
     andi   $t0, $t4, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawDepthCuedPolyFT4FarZ_loop

    /* Visible: store the four positions, and take t1 = max(SZ0..SZ3), the depth of the farthest
     * vertex.
     */
.LModelDrawDepthCuedPolyFT4FarZ_onScreen:
     sw     $t1, 0x8($s3)
    addu    $t0, $s3, $t9
    sw      $t2, 0x8($t0)
    addu    $t0, $t0, $t9
    mfc2    $t1, $16                            # t1 = SZ0
    sw      $t3, 0x8($t0)
    addu    $t0, $t0, $t9
    mfc2    $t2, $17                            # t2 = SZ1
    sw      $t4, 0x8($t0)
    slt     $t0, $t2, $t1
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_haveMax01
     mfc2   $t3, $18                            # t3 = SZ2
    addu    $t1, $t2, $zero
.LModelDrawDepthCuedPolyFT4FarZ_haveMax01:
    lbu     $t5, 0x7($s3)                       # t5 = primitive code byte
    mfc2    $t4, $19                            # t4 = SZ3
    slt     $t0, $t3, $t1
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_haveMax012
     mfc2   $t2, $22                            # t2 = RGB2
    addu    $t1, $t3, $zero
.LModelDrawDepthCuedPolyFT4FarZ_haveMax012:
    sll     $t5, $t5, 24
    slt     $t0, $t4, $t1
    bnez    $t0, .LModelDrawDepthCuedPolyFT4FarZ_haveMax
     addiu  $s2, $s2, 0x1                       # count the packet
    addu    $t1, $t4, $zero

    /* Pack code and cued colour, then link the packet in front of the OT entry. */
.LModelDrawDepthCuedPolyFT4FarZ_haveMax:
    lui     $at, (0xFE000000 >> 16)             # keep the code, clear raw texture
    and     $t5, $t5, $at
    beqz    $t1, .LModelDrawDepthCuedPolyFT4FarZ_loop
     srav   $t0, $t1, $t7
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    and     $t2, $t2, $s6
    or      $t5, $t5, $t2
    sw      $t5, 0x4($s3)
    lw      $t1, 0x0($t0)
    sw      $s3, 0x0($t0)
    or      $t1, $t1, $t8
    j       .LModelDrawDepthCuedPolyFT4FarZ_loop
     sw     $t1, 0x0($s3)
.size ModelDrawDepthCuedPolyFT4FarZ, . - ModelDrawDepthCuedPolyFT4FarZ
