/*
 * void ModelDrawEnvMapPolyFT3(ModelPacketNode* pPolys, short count)   (pPolys in a0, count in a1)
 *
 * Draws a run of environment-mapped triangles (POLY_FT3): the texture coordinates are computed
 * each frame from the vertex normals. Every render mode of packet type 16 points here.
 *
 * Called through g_ModelPacketTypes by ModelRenderPacket. a0 points at the run's index
 * records, 8 bytes per polygon: three u16 vertex indices and 2 bytes this routine does not
 * read. a1 is the number of polygons. Vertices are SVECTORs in g_pCurModelVertices.
 *
 * Normals are SVECTORs in g_pCurModelNormals, indexed like the vertices. Each triangle is
 * projected and dropped if back-facing or off screen. Otherwise each vertex normal is rotated
 * by the GTE rotation matrix into (x, y), and u = (x >> uShift) + uOffset, v = (y >> vShift) +
 * vOffset (low bytes) are written to the packet, which is linked at g_pCurModelOt[OTZ >>
 * g_GfxOTDepthShift]; OTZ == 0 skips it. g_ModelEmittedPacketCount is incremented after that
 * test, so here it counts only linked packets. Colour, code, CLUT and texture page are already
 * in the packet. The GTE rotation, translation, projection and ZSF3 must be set.
 *
 * Self-modifying: ModelSetEnvMapUvTransform rewrites the shift counts of the six srl
 * instructions and the immediates of the six addiu instructions that compute u and v,
 * addressing them from the label D_800308D0 below. The values written here (6 and 64) are only
 * the initial ones, and those instructions must not move relative to that label.
 *
 * Reads g_pCurModelVertices, g_pCurModelPacket, g_pCurModelOt, g_ModelClipRight,
 * g_ModelClipBottom, g_GfxOTDepthShift, g_pCurModelNormals. Writes the packets, the ordering
 * table, g_ModelEmittedPacketCount and g_pCurModelPacket (advanced by one packet for every
 * polygon, drawn or not; its top address byte can be left cleared). Clobbers at, v0, v1,
 * a0-a3, t0-t9.
 *
 * The "transform overflowed" test reads data register 31 (LZCR) with mfc2, not the FLAG
 * control register (cfc2 $31). LZCR is a small positive count, so the bltz after it is never
 * taken.
 *
 * Hand-written: patched code, s0-s7 saved below $sp without moving $sp, add and sub (which
 * trap on overflow) and branches to instructions that sit in delay slots.
 *
 * All exits go through .LModelDrawPolysAverageZ_exit in ModelDrawPolysAverageZ.s, which adds
 * a3 (the packet size) to s3, stores g_pCurModelPacket and g_ModelEmittedPacketCount, restores
 * s0-s7 and returns.
 */
glabel ModelDrawEnvMapPolyFT3
    /* Save s0-s7 and load the model globals: s0 = vertices, a3 = normals, s2 = emitted count, s3
     * = packet, s4 = OT, v0 = clip bottom, v1 = clip width, t9 = OT depth shift.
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
    lui     $a3, %hi(g_pCurModelNormals)
    lw      $a3, %lo(g_pCurModelNormals)($a3)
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
    lui     $t9, %hi(g_GfxOTDepthShift)
    lw      $t9, %lo(g_GfxOTDepthShift)($t9)
    lui     $a2, (0xFFFFFF >> 16)               # a2 = 24-bit address mask
    ori     $a2, $a2, (0xFFFFFF & 0xFFFF)

    /* Fetch the first polygon's indices. A vertex address is g_pCurModelVertices + index * 8.
     * The three addresses stay in t6-t8, to find the matching normals later. s3 starts one
     * packet early because the loop advances it first.
     */
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t7, $t4, 13                        # (index 1) * 8
    andi    $t7, $t7, 0xFFF8
    addu    $t7, $t7, $s0
    sll     $t8, $t5, 3
    addu    $t8, $t8, $s0
    lwc2    $2, 0x0($t7)                        # VXY1, VZ1 = vertex 1
    lwc2    $3, 0x4($t7)
    lwc2    $4, 0x0($t8)                        # VXY2, VZ2 = vertex 2
    lwc2    $5, 0x4($t8)
    addiu   $s3, $s3, -0x20
    sub     $a3, $a3, $s0                       # a3 = normals - vertices

    /* Project the three vertices. */
.LModelDrawEnvMapPolyFT3_loop:
    lwc2    $0, 0x0($t6)                        # VXY0, VZ0 = vertex 0
    lwc2    $1, 0x4($t6)
    beqz    $a1, .LModelDrawEnvMapPolyFT3_done  # all polygons done?
     RTPT

    /* s5-s7 = the current triangle's three normals. */
    add     $s5, $t6, $a3
    add     $s6, $t7, $a3
    add     $s7, $t8, $a3

    /* Fetch the next polygon's vertices while the current one is still to be tested (this reads
     * one record past the end of the run).
     */
    addiu   $a1, $a1, -0x1
    addiu   $a0, $a0, 0x8
    lw      $t4, 0x0($a0)                       # t4 = indices 0 (low half) and 1 (high half)
    lhu     $t5, 0x4($a0)                       # t5 = index 2
    addiu   $s3, $s3, 0x20
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t7, $t4, 13                        # (index 1) * 8
    andi    $t7, $t7, 0xFFF8
    addu    $t7, $t7, $s0
    sll     $t8, $t5, 3
    addu    $t8, $t8, $s0
    lwc2    $2, 0x0($t7)                        # VXY1, VZ1 = vertex 1
    lwc2    $3, 0x4($t7)
    lwc2    $4, 0x0($t8)                        # VXY2, VZ2 = vertex 2
    lwc2    $5, 0x4($t8)

    /* Backface test (issued here, result read below) and screen test on the current triangle:
     * keep it if some vertex has y above the clip line (unsigned compare of the whole SXY word
     * with (height - 1) << 16, so negative y fails too) and some vertex, not necessarily the
     * same one, has x below the width.
     */
    mfc2    $t0, $31                            # LZCR, not FLAG (see header)
    mfc2    $t1, $12                            # t1 = SXY0
    bltz    $t0, .LModelDrawEnvMapPolyFT3_loop
     sltu   $t0, $t1, $v0
    mfc2    $t2, $13                            # t2 = SXY1
    mfc2    $t3, $14                            # t3 = SXY2
    NCLIP                                       # MAC0 = winding of the screen triangle
    bnez    $t0, .LModelDrawEnvMapPolyFT3_yOnScreen
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawEnvMapPolyFT3_yOnScreen
     sltu   $t0, $t3, $v0
    beqz    $t0, .LModelDrawEnvMapPolyFT3_loop
.LModelDrawEnvMapPolyFT3_yOnScreen:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawEnvMapPolyFT3_onScreen
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawEnvMapPolyFT3_onScreen
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawEnvMapPolyFT3_loop

    /* Visible: store the positions, drop it if back-facing or at depth 0. */
.LModelDrawEnvMapPolyFT3_onScreen:
     mfc2   $t0, $24                            # t0 = MAC0 from NCLIP
    sw      $t1, 0x8($s3)
    blez    $t0, .LModelDrawEnvMapPolyFT3_loop  # back-facing or degenerate
     sw     $t2, 0x10($s3)
    AVSZ3                                       # OTZ = scaled mean of SZ1-3
    sw      $t3, 0x18($s3)
    mfc2    $t3, $7                             # t3 = OTZ
    and     $s3, $s3, $a2                       # OT links hold 24-bit addresses
    beqz    $t3, .LModelDrawEnvMapPolyFT3_loop
glabel D_800308D0
     lwc2   $0, 0x0($s5)                        # delay slot: V0 = normal 0

    /* Rotate normal 0. V1 and V2 already hold the next triangle, so all three normals go through
     * V0.
     */
    lwc2    $1, 0x4($s5)
    MVMVA   1, 0, 0, 3, 0                       # MAC1-3 = (rotation * V0) >> 12
    addiu   $s2, $s2, 0x1                       # count the packet
    srav    $t3, $t3, $t9
    sll     $t3, $t3, 2
    addu    $t3, $t3, $s4

    /* Read rotated normal 0, rotate normal 1, then store u0, v0. */
    mfc2    $t0, $25                            # t0 = MAC1 (rotated x)
    mfc2    $t1, $26                            # t1 = MAC2 (rotated y)
    lwc2    $0, 0x0($s6)                        # V0 = normal 1
    lwc2    $1, 0x4($s6)
    MVMVA   1, 0, 0, 3, 0                       # MAC1-3 = (rotation * V0) >> 12
    srl     $t0, $t0, 6                         # uShift: patched at run time
    addiu   $t0, $t0, 0x40                      # uOffset: patched at run time
    sb      $t0, 0xC($s3)
    srl     $t1, $t1, 6                         # vShift: patched at run time
    addiu   $t1, $t1, 0x40                      # vOffset: patched at run time
    sb      $t1, 0xD($s3)

    /* Read rotated normal 1, rotate normal 2, then store u1, v1. */
    mfc2    $t0, $25                            # t0 = MAC1 (rotated x)
    mfc2    $t1, $26                            # t1 = MAC2 (rotated y)
    lwc2    $0, 0x0($s7)                        # V0 = normal 2
    lwc2    $1, 0x4($s7)
    MVMVA   1, 0, 0, 3, 0                       # MAC1-3 = (rotation * V0) >> 12
    srl     $t0, $t0, 6                         # uShift: patched at run time
    addiu   $t0, $t0, 0x40                      # uOffset: patched at run time
    sb      $t0, 0x14($s3)
    srl     $t1, $t1, 6                         # vShift: patched at run time
    addiu   $t1, $t1, 0x40                      # vOffset: patched at run time
    sb      $t1, 0x15($s3)

    /* Store u2, v2. */
    mfc2    $t0, $25                            # t0 = MAC1 (rotated x)
    mfc2    $t1, $26                            # t1 = MAC2 (rotated y)
    srl     $t0, $t0, 6                         # uShift: patched at run time
    addiu   $t0, $t0, 0x40                      # uOffset: patched at run time
    sb      $t0, 0x1C($s3)
    srl     $t1, $t1, 6                         # vShift: patched at run time
    addiu   $t1, $t1, 0x40                      # vOffset: patched at run time
    sb      $t1, 0x1D($s3)

    /* Link the packet in front of the OT entry, tag length 7 words. */
    lw      $t1, 0x0($t3)
    sw      $s3, 0x0($t3)
    lui     $at, (0x7000000 >> 16)
    or      $t1, $t1, $at
    j       .LModelDrawEnvMapPolyFT3_loop
     sw     $t1, 0x0($s3)

    /* End of run: leave with a3 = sizeof(POLY_FT3). */
.LModelDrawEnvMapPolyFT3_done:
    ori     $a3, $zero, 0x20
    j       .LModelDrawPolysAverageZ_exit
     nop
.size ModelDrawEnvMapPolyFT3, . - ModelDrawEnvMapPolyFT3
