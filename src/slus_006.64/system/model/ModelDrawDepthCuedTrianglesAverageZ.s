/*
 * void ModelDrawDepthCuedTrianglesAverageZ(ModelPacketNode* pPolys, short count)   (pPolys in a0, count in a1)
 *
 * Draws a run of depth-cued, flat triangles, sorted by average depth (AVSZ3). There are two
 * entry points, which differ only in the packet layout:
 *   the symbol itself (0x8002EEF8): POLY_F3 (tag length 4, 0x14 bytes). g_ModelPacketTypes
 *   does not point at it.
 *   _FT3, 5 instructions in: POLY_FT3 (tag length 7, 0x20 bytes). Render mode 4 of the
 *   FT3 packet types.
 *
 * Called through g_ModelPacketTypes by ModelRenderPacket. a0 points at the run's index
 * records, 8 bytes per polygon: three u16 vertex indices and 2 bytes this routine does not
 * read. a1 is the number of polygons. Vertices are SVECTORs in g_pCurModelVertices.
 *
 * Each triangle is projected, dropped if back-facing or off screen, and otherwise gets its
 * screen coordinates and a colour: g_NearColor blended toward the GTE far colour by IR0, the
 * depth-cue factor of the last vertex projected. The packet's code byte is kept except bit 0
 * (raw texture), which is cleared so that a texture is tinted by the colour. It is linked at
 * g_pCurModelOt[OTZ >> g_GfxOTDepthShift]; OTZ == 0 skips it (the count in
 * g_ModelEmittedPacketCount still includes it). The GTE rotation, translation, projection,
 * ZSF3, far colour and depth-cue coefficients must be set.
 *
 * Reads g_pCurModelVertices, g_pCurModelPacket, g_pCurModelOt, g_ModelClipRight,
 * g_ModelClipBottom, g_GfxOTDepthShift, g_NearColor. Writes the packets, the ordering table,
 * g_ModelEmittedPacketCount and g_pCurModelPacket (advanced by one packet for every polygon,
 * drawn or not; its top address byte can be left cleared). Clobbers at, v0, v1, a0-a3, t0-t9.
 *
 * The "transform overflowed" test reads data register 31 (LZCR) with mfc2, not the FLAG
 * control register (cfc2 $31). LZCR is a small positive count, so the bltz after it is never
 * taken.
 *
 * Hand-written: it saves s0-s7 below $sp without moving $sp, branches to instructions that sit
 * in delay slots, has two entries into one body and builds a mask through $at by hand.
 *
 * All exits go through .LModelDrawPolysAverageZ_exit in ModelDrawPolysAverageZ.s, which adds
 * a3 (the packet size) to s3, stores g_pCurModelPacket and g_ModelEmittedPacketCount, restores
 * s0-s7 and returns.
 */
glabel ModelDrawDepthCuedTrianglesAverageZ
    /* POLY_F3 entry: t9 = distance between the vertex positions, t8 = OT tag length, a3 = packet
     * size.
     */
    ori     $t9, $zero, 0x4
    lui     $t8, (0x4000000 >> 16)
    ori     $a3, $zero, 0x14
    j       .LModelDrawDepthCuedTrianglesAverageZ_setup
     nop

    /* POLY_FT3 entry. */
.global ModelDrawDepthCuedTrianglesAverageZ_FT3
ModelDrawDepthCuedTrianglesAverageZ_FT3:
    ori     $t9, $zero, 0x8
    lui     $t8, (0x7000000 >> 16)
    ori     $a3, $zero, 0x20

    /* Save s0-s7 and load the model globals: s0 = vertices, s2 = emitted count, s3 = packet, s4
     * = OT, v0 = clip bottom, v1 = clip width, t7 = OT depth shift.
     */
.LModelDrawDepthCuedTrianglesAverageZ_setup:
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

    /* Fetch the first polygon's indices. A vertex address is g_pCurModelVertices + index * 8. */
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t0, $t0, $s0
    lwc2    $0, 0x0($t0)                        # VXY0, VZ0 = vertex 0
    lwc2    $1, 0x4($t0)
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

    /* Project the three loaded vertices: SXY0-2, SZ1-3, IR0. */
.LModelDrawDepthCuedTrianglesAverageZ_loop:
    RTPT
    beqz    $a1, .LModelDrawPolysAverageZ_exit                     # all polygons done?
     addiu  $a1, $a1, -0x1

    /* Fetch the next polygon's vertices while the current one is still to be tested (this reads
     * one record past the end of the run).
     */
    addiu   $a0, $a0, 0x8
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    addu    $s3, $s3, $a3
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t0, $t0, $s0
    lwc2    $0, 0x0($t0)                        # VXY0, VZ0 = vertex 0
    lwc2    $1, 0x4($t0)
    srl     $t0, $t4, 13                        # (index 1) * 8
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0x0($t0)                        # VXY1, VZ1 = vertex 1
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $s0
    lwc2    $4, 0x0($t0)                        # VXY2, VZ2 = vertex 2
    lwc2    $5, 0x4($t0)

    /* Backface test (issued here, result read below) and screen test on the current triangle:
     * keep it if some vertex has y above the clip line (unsigned compare of the whole SXY word
     * with (height - 1) << 16, so negative y fails too) and some vertex, not necessarily the
     * same one, has x below the width.
     */
    mfc2    $t0, $31                            # LZCR, not FLAG (see header)
    mfc2    $t1, $12                            # t1 = SXY0
    bltz    $t0, .LModelDrawDepthCuedTrianglesAverageZ_loop
     sltu   $t0, $t1, $v0
    mfc2    $t2, $13                            # t2 = SXY1
    mfc2    $t3, $14                            # t3 = SXY2
    NCLIP                                       # MAC0 = winding of the screen triangle
    bnez    $t0, .LModelDrawDepthCuedTrianglesAverageZ_yOnScreen
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawDepthCuedTrianglesAverageZ_yOnScreen
     sltu   $t0, $t3, $v0
    beqz    $t0, .LModelDrawDepthCuedTrianglesAverageZ_loop
.LModelDrawDepthCuedTrianglesAverageZ_yOnScreen:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawDepthCuedTrianglesAverageZ_onScreen
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawDepthCuedTrianglesAverageZ_onScreen
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawDepthCuedTrianglesAverageZ_loop

    /* Visible: drop it if back-facing, else store the three positions and take the average
     * depth.
     */
.LModelDrawDepthCuedTrianglesAverageZ_onScreen:
     mfc2   $t4, $24                            # t4 = MAC0 from NCLIP
    AVSZ3                                       # OTZ = scaled mean of SZ1-3
    blez    $t4, .LModelDrawDepthCuedTrianglesAverageZ_loop # back-facing or degenerate
     and    $s3, $s3, $s6                       # OT links hold 24-bit addresses
    sw      $t1, 0x8($s3)
    addu    $t0, $s3, $t9
    sw      $t2, 0x8($t0)
    addu    $t0, $t0, $t9
    sw      $t3, 0x8($t0)
    mfc2    $t0, $7                             # t0 = OTZ
    addiu   $s2, $s2, 0x1                       # count the packet
    beqz    $t0, .LModelDrawDepthCuedTrianglesAverageZ_loop
     DPCS                                       # delay slot: RGB2 = depth-cued RGBC

    /* Pack code and cued colour, then link the packet in front of the OT entry. */
    srav    $t0, $t0, $t7
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    lbu     $t1, 0x7($s3)                       # t1 = primitive code byte
    mfc2    $t2, $22                            # t2 = RGB2
    sll     $t1, $t1, 24
    lui     $at, (0xFE000000 >> 16)             # keep the code, clear raw texture
    and     $t1, $t1, $at
    and     $t2, $t2, $s6
    or      $t1, $t1, $t2
    sw      $t1, 0x4($s3)
    lw      $t1, 0x0($t0)
    sw      $s3, 0x0($t0)
    or      $t1, $t1, $t8
    j       .LModelDrawDepthCuedTrianglesAverageZ_loop
     sw     $t1, 0x0($s3)
.size ModelDrawDepthCuedTrianglesAverageZ, . - ModelDrawDepthCuedTrianglesAverageZ
