/*
 * void ModelDrawTrianglesNearZ(ModelPacketNode* pIndices, short count)
 *
 * Draws a run of unlit triangles, depth-sorting each by its nearest vertex. It is a
 * ModelPacketRenderFn (include/system/model.h), reached through g_ModelPacketTypes
 * as render mode 3.
 *
 * $a0 points at count 8-byte records of u16 vertex indices (three used). $a1 is the
 * count, which may be zero. The vertices come from g_pCurModelVertices; the GTE
 * rotation, translation and projection must already be set up. One packet per
 * record, starting at g_pCurModelPacket, must already hold its colours and UVs:
 * this writes only the screen coordinates and the tag.
 *
 * A triangle is linked into g_pCurModelOt when it faces the camera (NCLIP result
 * positive), passes the screen test and its nearest SZ is non-zero; the OT index is
 * that SZ >> (g_GfxOTDepthShift + 2). On return g_pCurModelPacket is past the run
 * (advanced for rejected triangles too, and possibly as a KUSEG address) and
 * g_ModelEmittedPacketCount has been increased (a triangle rejected for a zero
 * depth is counted as well).
 *
 * Four entry points select the packet type: the symbol itself (POLY_GT3), then
 * G3, F3 and FT3. The table refers to the last three by their labels.
 *
 * Assembly in the original: several entry points into one body, $s0-$s7 saved
 * below $sp with no frame, and an exit shared with ModelDrawPolysAverageZ.
 */
glabel ModelDrawTrianglesNearZ
    /* Entry stubs, five instructions each. They set $t9 = bytes between the XY
     * words of the packet, $t8 = packet length in the tag's top byte and
     * $a3 = packet size. */
    ori     $t9, $zero, 0xC                     # POLY_GT3
    lui     $t8, (0x9000000 >> 16)
    ori     $a3, $zero, 0x28
    j       .LModelDrawTrianglesNearZ_setup
     nop
.global ModelDrawTrianglesNearZ_G3
ModelDrawTrianglesNearZ_G3:
    ori     $t9, $zero, 0x8                     # POLY_G3
    lui     $t8, (0x6000000 >> 16)
    ori     $a3, $zero, 0x1C
    j       .LModelDrawTrianglesNearZ_setup
     nop
.global ModelDrawTrianglesNearZ_F3
ModelDrawTrianglesNearZ_F3:
    ori     $t9, $zero, 0x4                     # POLY_F3
    lui     $t8, (0x4000000 >> 16)
    ori     $a3, $zero, 0x14
    j       .LModelDrawTrianglesNearZ_setup
     nop
.global ModelDrawTrianglesNearZ_FT3
ModelDrawTrianglesNearZ_FT3:
    ori     $t9, $zero, 0x8                     # POLY_FT3
    lui     $t8, (0x7000000 >> 16)
    ori     $a3, $zero, 0x20
.LModelDrawTrianglesNearZ_setup:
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
    addi    $t7, $t7, 0x2                       # with default ZSF3/ZSF4, SZ is about 4 x OTZ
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
.LModelDrawTrianglesNearZ_loop:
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
    bltz    $t0, .LModelDrawTrianglesNearZ_loop
     sltu   $t0, $t1, $v0
    mfc2    $t2, $13                            # SXY1
    mfc2    $t3, $14                            # SXY2
    NCLIP                                       # MAC0 = signed area of SXY0-2
    /* Screen test. An SXY word is (y << 16) | x. The primitive is kept only if some
     * vertex has 0 <= y < height - 1 (unsigned compare of the whole word, so negative
     * y fails) and some vertex, not necessarily the same one, has 0 <= x < width. */
    bnez    $t0, .LModelDrawTrianglesNearZ_clipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawTrianglesNearZ_clipX
     sltu   $t0, $t3, $v0
    beqz    $t0, .LModelDrawTrianglesNearZ_loop # no vertex in the y range: next primitive
.LModelDrawTrianglesNearZ_clipX:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawTrianglesNearZ_draw
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawTrianglesNearZ_draw
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawTrianglesNearZ_loop # no vertex in the x range: next primitive
.LModelDrawTrianglesNearZ_draw:
     mfc2   $t4, $24                            # MAC0
    mfc2    $t5, $18                            # SZ2 (vertex 1)
    blez    $t4, .LModelDrawTrianglesNearZ_loop # back face or zero area
     sw     $t1, 0x8($s3)
    /* Store SXY0-2 in the packet, $t9 bytes apart. */
    addu    $t0, $s3, $t9
    sw      $t2, 0x8($t0)
    addu    $t0, $t0, $t9
    sw      $t3, 0x8($t0)
    /* $t0 = minimum of SZ1, SZ2, SZ3 (the three vertices). */
    mfc2    $t0, $17                            # SZ1 (vertex 0)
    mfc2    $t2, $19                            # SZ3 (vertex 2)
    slt     $t3, $t5, $t0                       # keep the smaller of SZ1 and SZ2
    beqz    $t3, .LModelDrawTrianglesNearZ_z1Done
     and    $s3, $s3, $s6                       # 24-bit packet address for the OT
    addu    $t0, $t5, $zero
.LModelDrawTrianglesNearZ_z1Done:
    slt     $t3, $t2, $t0
    beqz    $t3, .LModelDrawTrianglesNearZ_z2Done
     addiu  $s2, $s2, 0x1                       # delay slot: counted before the zero test
    addu    $t0, $t2, $zero
.LModelDrawTrianglesNearZ_z2Done:
    /* Link the packet into the OT at depth >> shift, as AddPrim does. */
    beqz    $t0, .LModelDrawTrianglesNearZ_loop # zero depth: not drawn
     srav   $t0, $t0, $t7
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    lw      $t1, 0($t0)                         # old head of this OT slot
    sw      $s3, 0($t0)                         # the packet becomes the head
    or      $t1, $t1, $t8                       # packet tag: length | old head
    j       .LModelDrawTrianglesNearZ_loop
     sw     $t1, 0($s3)
.size ModelDrawTrianglesNearZ, . - ModelDrawTrianglesNearZ
