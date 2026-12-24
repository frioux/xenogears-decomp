/*
 * void ModelDrawPolysAverageZ(ModelPacketNode* pIndices, short count)
 *
 * Draws a run of unlit triangles or quads, depth-sorting each by the average depth
 * of its vertices. It is a ModelPacketRenderFn (include/system/model.h), reached
 * through g_ModelPacketTypes as render mode 0 (and as other modes for packet types
 * that have no handler of their own for them).
 *
 * $a0 points at count 8-byte records of u16 vertex indices (three used for a
 * triangle, four for a quad). $a1 is the count, which may be zero. The vertices come
 * from g_pCurModelVertices; the GTE rotation, translation, projection and Z scale
 * factors must already be set up. One packet per record, starting at
 * g_pCurModelPacket, must already hold its colours and UVs: this writes only the
 * screen coordinates and the tag.
 *
 * A primitive is linked into g_pCurModelOt when vertices 0-2 face the camera (NCLIP
 * result positive), it passes the screen test and OTZ is non-zero; the OT index is
 * OTZ >> g_GfxOTDepthShift. On return g_pCurModelPacket is past the run (advanced
 * for rejected primitives too, and possibly as a KUSEG address) and
 * g_ModelEmittedPacketCount has been increased (a primitive rejected for OTZ = 0 is
 * counted as well).
 *
 * Eight entry points select the packet type: the symbol itself (POLY_GT3), then G3,
 * F3, FT3, and after the triangle code GT4, G4, F4, FT4. The table refers to all but
 * the first by their labels.
 *
 * .LModelDrawPolysAverageZ_exit is the common epilogue of the ModelDraw* handlers,
 * which jump into it from their own files. It expects $s3 = the last packet used (or
 * one packet before the run), $a3 = the packet size and $s2 = the emitted count; it
 * stores the packet pointer one packet further and the count, restores $s0-$s7 from
 * below $sp and returns.
 *
 * Assembly in the original: several entry points into one body, $s0-$s7 saved
 * below $sp with no frame, and an epilogue shared between functions.
 */
glabel ModelDrawPolysAverageZ
    /* Entry stubs, five instructions each. They set $t9 = bytes between the XY
     * words of the packet, $t8 = packet length in the tag's top byte and
     * $a3 = packet size. */
    ori     $t9, $zero, 0xC                     # POLY_GT3
    lui     $t8, (0x9000000 >> 16)
    ori     $a3, $zero, 0x28
    j       .LModelDrawPolysAverageZ_triSetup
     nop
.global ModelDrawPolysAverageZ_G3
ModelDrawPolysAverageZ_G3:
    ori     $t9, $zero, 0x8                     # POLY_G3
    lui     $t8, (0x6000000 >> 16)
    ori     $a3, $zero, 0x1C
    j       .LModelDrawPolysAverageZ_triSetup
     nop
.global ModelDrawPolysAverageZ_F3
ModelDrawPolysAverageZ_F3:
    ori     $t9, $zero, 0x4                     # POLY_F3
    lui     $t8, (0x4000000 >> 16)
    ori     $a3, $zero, 0x14
    j       .LModelDrawPolysAverageZ_triSetup
     nop
.global ModelDrawPolysAverageZ_FT3
ModelDrawPolysAverageZ_FT3:
    ori     $t9, $zero, 0x8                     # POLY_FT3
    lui     $t8, (0x7000000 >> 16)
    ori     $a3, $zero, 0x20
.LModelDrawPolysAverageZ_triSetup:
    sw      $s0, -0x4($sp)                      # save $s0-$s7 below $sp; no frame is allocated
    sw      $s1, -0x8($sp)
    sw      $s2, -0x10($sp)
    sw      $s3, -0x14($sp)
    sw      $s4, -0x18($sp)
    sw      $s5, -0x1C($sp)
    sw      $s6, -0x20($sp)
    sw      $s7, -0x24($sp)
    lui     $s0, %hi(g_pCurModelVertices)
    lw      $s0, %lo(g_pCurModelVertices)($s0)  # $s0 = vertex array (SVECTOR, 8 bytes each)
    lui     $s2, %hi(g_ModelEmittedPacketCount)
    lw      $s2, %lo(g_ModelEmittedPacketCount)($s2) # $s2 = count of primitives emitted
    lui     $s3, %hi(g_pCurModelPacket)
    lw      $s3, %lo(g_pCurModelPacket)($s3)    # $s3 = current packet
    lui     $s4, %hi(g_pCurModelOt)
    lw      $s4, %lo(g_pCurModelOt)($s4)        # $s4 = ordering table
    lui     $v0, %hi(g_ModelClipBottom)
    lw      $v0, %lo(g_ModelClipBottom)($v0)    # $v0 = (screen height - 1) << 16
    lui     $v1, %hi(g_ModelClipRight)
    lw      $v1, %lo(g_ModelClipRight)($v1)     # $v1 = screen width
    lui     $t7, %hi(g_GfxOTDepthShift)
    lw      $t7, %lo(g_GfxOTDepthShift)($t7)    # $t7 = depth to OT index shift
    /* Load the three vertices of the first primitive into V0-V2 (GTE data 0-5).
     * The record holds u16 vertex indices: $t4 = i0 | i1 << 16, $t5 = i2. */
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t0, $t0, $s0
    lwc2    $0, 0($t0)
    lwc2    $1, 0x4($t0)
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $s0
    lwc2    $4, 0($t0)
    lwc2    $5, 0x4($t0)
    subu    $s3, $s3, $a3                       # the loop adds $a3 before using $s3
    lui     $s6, (0xFFFFFF >> 16)
    ori     $s6, $s6, (0xFFFFFF & 0xFFFF)       # $s6 = 24-bit address mask
.LModelDrawPolysAverageZ_triLoop:
    /* Transform the loaded triangle: SXY0-2 and SZ1-SZ3. */
    RTPT
    beqz    $a1, .LModelDrawPolysAverageZ_exit  # $a1 = primitives left
     addiu  $a1, $a1, -0x1
    /* Load the next primitive's vertices while the GTE works on this one. */
    addiu   $a0, $a0, 0x8
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    addu    $s3, $s3, $a3                       # $s3 = this primitive's packet
    andi    $t0, $t4, 0xFFFF
    sll     $t0, $t0, 3
    addu    $t0, $t0, $s0
    lwc2    $0, 0($t0)
    lwc2    $1, 0x4($t0)
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $s0
    lwc2    $4, 0($t0)
    lwc2    $5, 0x4($t0)
    /* This reads GTE data register 31 (LZCR, always 1 to 32), not the FLAG control
     * register that cfc2 would read, so the error test below never branches. */
    mfc2    $t0, $31
    mfc2    $t1, $12                            # SXY0
    bltz    $t0, .LModelDrawPolysAverageZ_triLoop
     sltu   $t0, $t1, $v0
    mfc2    $t2, $13                            # SXY1
    mfc2    $t3, $14                            # SXY2
    NCLIP                                       # MAC0 = signed area of SXY0-2
    /* Screen test. An SXY word is (y << 16) | x. The primitive is kept only if some
     * vertex has 0 <= y < height - 1 (unsigned compare of the whole word, so negative
     * y fails) and some vertex, not necessarily the same one, has 0 <= x < width. */
    bnez    $t0, .LModelDrawPolysAverageZ_triClipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawPolysAverageZ_triClipX
     sltu   $t0, $t3, $v0
    beqz    $t0, .LModelDrawPolysAverageZ_triLoop # no vertex in the y range: next primitive
.LModelDrawPolysAverageZ_triClipX:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawPolysAverageZ_triDraw
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawPolysAverageZ_triDraw
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawPolysAverageZ_triLoop # no vertex in the x range: next primitive
.LModelDrawPolysAverageZ_triDraw:
     mfc2   $t4, $24                            # MAC0
    AVSZ3                                       # OTZ = scaled average of SZ1-SZ3
    blez    $t4, .LModelDrawPolysAverageZ_triLoop # back face or zero area
     and    $s3, $s3, $s6                       # 24-bit packet address for the OT
    /* Store SXY0-2 in the packet, $t9 bytes apart. */
    sw      $t1, 0x8($s3)
    addu    $t0, $s3, $t9
    sw      $t2, 0x8($t0)
    addu    $t0, $t0, $t9
    sw      $t3, 0x8($t0)
    mfc2    $t5, $7                             # OTZ
    addiu   $s2, $s2, 0x1
    /* Link the packet into the OT at OTZ >> shift, as AddPrim does. */
    beqz    $t5, .LModelDrawPolysAverageZ_triLoop
     srav   $t5, $t5, $t7
    sll     $t5, $t5, 2
    addu    $t5, $t5, $s4
    lw      $t1, 0($t5)                         # old head of this OT slot
    sw      $s3, 0($t5)                         # the packet becomes the head
    or      $t1, $t1, $t8                       # packet tag: length | old head
    j       .LModelDrawPolysAverageZ_triLoop
     sw     $t1, 0($s3)
.LModelDrawPolysAverageZ_exit:
    /* Common epilogue, shared with the other ModelDraw* handlers. */
    addu    $s3, $s3, $a3                       # step past the last packet
    lui     $at, %hi(g_ModelEmittedPacketCount)
    sw      $s2, %lo(g_ModelEmittedPacketCount)($at)
    lui     $at, %hi(g_pCurModelPacket)
    sw      $s3, %lo(g_pCurModelPacket)($at)
    lw      $s0, -0x4($sp)                      # restore $s0-$s7
    lw      $s1, -0x8($sp)
    lw      $s2, -0x10($sp)
    lw      $s3, -0x14($sp)
    lw      $s4, -0x18($sp)
    lw      $s5, -0x1C($sp)
    lw      $s6, -0x20($sp)
    jr      $ra
     lw     $s7, -0x24($sp)
    /* Quad entry stubs, with the same $t9, $t8 and $a3 as the triangle ones. */
.global ModelDrawPolysAverageZ_GT4
ModelDrawPolysAverageZ_GT4:
    ori     $t9, $zero, 0xC                     # POLY_GT4
    lui     $t8, (0xC000000 >> 16)
    ori     $a3, $zero, 0x34
    j       .LModelDrawPolysAverageZ_quadSetup
     nop
.global ModelDrawPolysAverageZ_G4
ModelDrawPolysAverageZ_G4:
    ori     $t9, $zero, 0x8                     # POLY_G4
    lui     $t8, (0x8000000 >> 16)
    ori     $a3, $zero, 0x24
    j       .LModelDrawPolysAverageZ_quadSetup
     nop
.global ModelDrawPolysAverageZ_F4
ModelDrawPolysAverageZ_F4:
    ori     $t9, $zero, 0x4                     # POLY_F4
    lui     $t8, (0x5000000 >> 16)
    ori     $a3, $zero, 0x18
    j       .LModelDrawPolysAverageZ_quadSetup
     nop
.global ModelDrawPolysAverageZ_FT4
ModelDrawPolysAverageZ_FT4:
    ori     $t9, $zero, 0x8                     # POLY_FT4
    lui     $t8, (0x9000000 >> 16)
    ori     $a3, $zero, 0x28
.LModelDrawPolysAverageZ_quadSetup:
    sw      $s0, -0x4($sp)                      # save $s0-$s7 below $sp; no frame is allocated
    sw      $s1, -0x8($sp)
    sw      $s2, -0x10($sp)
    sw      $s3, -0x14($sp)
    sw      $s4, -0x18($sp)
    sw      $s5, -0x1C($sp)
    sw      $s6, -0x20($sp)
    sw      $s7, -0x24($sp)
    lui     $s0, %hi(g_pCurModelVertices)
    lw      $s0, %lo(g_pCurModelVertices)($s0)  # $s0 = vertex array (SVECTOR, 8 bytes each)
    lui     $s2, %hi(g_ModelEmittedPacketCount)
    lw      $s2, %lo(g_ModelEmittedPacketCount)($s2) # $s2 = count of primitives emitted
    lui     $s3, %hi(g_pCurModelPacket)
    lw      $s3, %lo(g_pCurModelPacket)($s3)    # $s3 = current packet
    lui     $s4, %hi(g_pCurModelOt)
    lw      $s4, %lo(g_pCurModelOt)($s4)        # $s4 = ordering table
    lui     $v0, %hi(g_ModelClipBottom)
    lw      $v0, %lo(g_ModelClipBottom)($v0)    # $v0 = (screen height - 1) << 16
    lui     $v1, %hi(g_ModelClipRight)
    lw      $v1, %lo(g_ModelClipRight)($v1)     # $v1 = screen width
    lui     $t7, %hi(g_GfxOTDepthShift)
    lw      $t7, %lo(g_GfxOTDepthShift)($t7)    # $t7 = depth to OT index shift
    /* The record holds four u16 vertex indices: $t4 = i0 | i1 << 16, then i2 ($t5)
     * and i3. Vertex 0 is kept as an address in $t6 because V0 is reused for
     * vertex 3; vertices 1 and 2 go to V1 and V2 (GTE data 2-5) now. */
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $s0
    lwc2    $4, 0($t0)
    lwc2    $5, 0x4($t0)
    subu    $s3, $s3, $a3                       # the loop adds $a3 before using $s3
    lui     $s6, (0xFFFFFF >> 16)
    ori     $s6, $s6, (0xFFFFFF & 0xFFFF)       # $s6 = 24-bit address mask
.LModelDrawPolysAverageZ_quadLoop:
    /* V0 = vertex 0, then transform vertices 0-2: SXY0-2 and SZ1-SZ3. */
    lwc2    $0, 0($t6)
    lwc2    $1, 0x4($t6)
    beqz    $a1, .LModelDrawPolysAverageZ_exit  # $a1 = primitives left
     RTPT
    /* Load the next primitive's vertices while the GTE works on this one. */
    addiu   $a1, $a1, -0x1
    addiu   $a0, $a0, 0x8
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    addu    $s3, $s3, $a3                       # $s3 = this primitive's packet
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t0, $t4, 13
    andi    $t0, $t0, 0xFFF8
    addu    $t0, $t0, $s0
    lwc2    $2, 0($t0)
    lwc2    $3, 0x4($t0)
    sll     $t0, $t5, 3
    addu    $t0, $t0, $s0
    lwc2    $4, 0($t0)
    lwc2    $5, 0x4($t0)
    /* This reads GTE data register 31 (LZCR, always 1 to 32), not the FLAG control
     * register that cfc2 would read, so the error tests on $t0 never branch. */
    mfc2    $t0, $31
    NCLIP                                       # MAC0 = signed area of SXY0-2
    bltz    $t0, .LModelDrawPolysAverageZ_quadLoop
     and    $s3, $s3, $s6                       # delay slot: 24-bit packet address for the OT
    lhu     $t0, -0x2($a0)                      # i3 of this primitive ($a0 has moved on)
    mfc2    $t1, $12                            # SXY0
    mfc2    $t4, $24                            # MAC0
    sll     $t0, $t0, 3
    blez    $t4, .LModelDrawPolysAverageZ_quadLoop # back face or zero area
     addu   $t0, $t0, $s0
    mfc2    $t2, $13                            # SXY1
    /* Transform vertex 3 on its own. The FIFOs shift, so it lands in SXY2 and SZ3
     * and SZ0-SZ3 then hold the depths of vertices 0-3. */
    lwc2    $0, 0($t0)
    lwc2    $1, 0x4($t0)
    mfc2    $t3, $14                            # SXY2, read before RTPS shifts the FIFO
    RTPS
    mfc2    $t0, $31
    mfc2    $t4, $14                            # SXY of vertex 3
    bltz    $t0, .LModelDrawPolysAverageZ_quadLoop
     AVSZ4                                      # delay slot: OTZ = scaled average of SZ0-SZ3
    /* Screen test. An SXY word is (y << 16) | x. The primitive is kept only if some
     * vertex has 0 <= y < height - 1 (unsigned compare of the whole word, so negative
     * y fails) and some vertex, not necessarily the same one, has 0 <= x < width. */
    sltu    $t0, $t1, $v0
    bnez    $t0, .LModelDrawPolysAverageZ_quadClipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawPolysAverageZ_quadClipX
     sltu   $t0, $t3, $v0
    bnez    $t0, .LModelDrawPolysAverageZ_quadClipX
     sltu   $t0, $t4, $v0
    beqz    $t0, .LModelDrawPolysAverageZ_quadLoop # no vertex in the y range: next primitive
.LModelDrawPolysAverageZ_quadClipX:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawPolysAverageZ_quadDraw
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawPolysAverageZ_quadDraw
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawPolysAverageZ_quadDraw
     andi   $t0, $t4, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawPolysAverageZ_quadLoop # no vertex in the x range: next primitive
.LModelDrawPolysAverageZ_quadDraw:
     mfc2   $t0, $7                             # OTZ
    addiu   $s2, $s2, 0x1
    beqz    $t0, .LModelDrawPolysAverageZ_quadLoop
     srav   $t0, $t0, $t7
    /* Link the packet into the OT, then store the four XY words in it. */
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    lw      $t5, 0($t0)                         # old head of this OT slot
    sw      $s3, 0($t0)                         # the packet becomes the head
    or      $t0, $t5, $t8                       # packet tag: length | old head
    sw      $t0, 0($s3)
    sw      $t1, 0x8($s3)
    addu    $t0, $s3, $t9
    sw      $t2, 0x8($t0)
    addu    $t0, $t0, $t9
    sw      $t3, 0x8($t0)
    addu    $t0, $t0, $t9
    j       .LModelDrawPolysAverageZ_quadLoop
     sw     $t4, 0x8($t0)
.size ModelDrawPolysAverageZ, . - ModelDrawPolysAverageZ
