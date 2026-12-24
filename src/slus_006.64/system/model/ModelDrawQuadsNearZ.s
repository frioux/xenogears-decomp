/*
 * void ModelDrawQuadsNearZ(ModelPacketNode* pIndices, short count)
 *
 * Draws a run of unlit quads, depth-sorting each by its nearest vertex. It is a
 * ModelPacketRenderFn (include/system/model.h), reached through g_ModelPacketTypes
 * as render mode 3.
 *
 * $a0 points at count 8-byte records of four u16 vertex indices. $a1 is the count,
 * which may be zero. The vertices come from g_pCurModelVertices; the GTE rotation,
 * translation and projection must already be set up. One packet per record,
 * starting at g_pCurModelPacket, must already hold its colours and UVs: this writes
 * only the screen coordinates and the tag.
 *
 * A quad is linked into g_pCurModelOt when the triangle of vertices 0-2 faces the
 * camera (NCLIP result positive), the quad passes the screen test and no vertex has
 * SZ = 0; the OT index is the smallest SZ >> (g_GfxOTDepthShift + 2). On return
 * g_pCurModelPacket is past the run (advanced for rejected quads too, and possibly
 * as a KUSEG address) and g_ModelEmittedPacketCount counts the quads linked.
 *
 * Four entry points select the packet type: the symbol itself (POLY_GT4), then
 * G4, F4 and FT4. The table refers to the last three by their labels.
 *
 * Assembly in the original: several entry points into one body, $s0-$s7 saved
 * below $sp with no frame, and an exit shared with ModelDrawPolysAverageZ.
 */
glabel ModelDrawQuadsNearZ
    /* Entry stubs, five instructions each. They set $t9 = bytes between the XY
     * words of the packet, $t8 = packet length in the tag's top byte and
     * $a3 = packet size. */
    ori     $t9, $zero, 0xC                     # POLY_GT4
    lui     $t8, (0xC000000 >> 16)
    ori     $a3, $zero, 0x34
    j       .LModelDrawQuadsNearZ_setup
     nop
.global ModelDrawQuadsNearZ_G4
ModelDrawQuadsNearZ_G4:
    ori     $t9, $zero, 0x8                     # POLY_G4
    lui     $t8, (0x8000000 >> 16)
    ori     $a3, $zero, 0x24
    j       .LModelDrawQuadsNearZ_setup
     nop
.global ModelDrawQuadsNearZ_F4
ModelDrawQuadsNearZ_F4:
    ori     $t9, $zero, 0x4                     # POLY_F4
    lui     $t8, (0x5000000 >> 16)
    ori     $a3, $zero, 0x18
    j       .LModelDrawQuadsNearZ_setup
     nop
.global ModelDrawQuadsNearZ_FT4
ModelDrawQuadsNearZ_FT4:
    ori     $t9, $zero, 0x8                     # POLY_FT4
    lui     $t8, (0x9000000 >> 16)
    ori     $a3, $zero, 0x28
.LModelDrawQuadsNearZ_setup:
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
    addi    $t7, $t7, 0x2                       # with default ZSF3/ZSF4, SZ is about 4 x OTZ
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
.LModelDrawQuadsNearZ_loop:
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
    mfc2    $t1, $12                            # SXY0
    bltz    $t0, .LModelDrawQuadsNearZ_loop
     mfc2   $t2, $13                            # SXY1
    mfc2    $t3, $14                            # SXY2, read before RTPS shifts the FIFO
    NCLIP                                       # MAC0 = signed area of SXY0-2
    lhu     $t5, -0x2($a0)                      # i3 of this primitive ($a0 has moved on)
    mfc2    $t4, $24                            # MAC0
    sll     $t0, $t5, 3
    blez    $t4, .LModelDrawQuadsNearZ_loop     # back face or zero area
     addu   $t0, $t0, $s0
    /* Transform vertex 3 on its own. The FIFOs shift, so it lands in SXY2 and SZ3
     * and SZ0-SZ3 then hold the depths of vertices 0-3. */
    lwc2    $0, 0($t0)
    lwc2    $1, 0x4($t0)
    RTPS
    mfc2    $t0, $31
    mfc2    $t4, $14                            # SXY of vertex 3
    bltz    $t0, .LModelDrawQuadsNearZ_loop
     sltu   $t0, $t1, $v0
    /* Screen test. An SXY word is (y << 16) | x. The primitive is kept only if some
     * vertex has 0 <= y < height - 1 (unsigned compare of the whole word, so negative
     * y fails) and some vertex, not necessarily the same one, has 0 <= x < width. */
    bnez    $t0, .LModelDrawQuadsNearZ_clipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawQuadsNearZ_clipX
     sltu   $t0, $t3, $v0
    bnez    $t0, .LModelDrawQuadsNearZ_clipX
     sltu   $t0, $t4, $v0
    beqz    $t0, .LModelDrawQuadsNearZ_loop     # no vertex in the y range: next primitive
.LModelDrawQuadsNearZ_clipX:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawQuadsNearZ_draw
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawQuadsNearZ_draw
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawQuadsNearZ_draw
     andi   $t0, $t4, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawQuadsNearZ_loop     # no vertex in the x range: next primitive
.LModelDrawQuadsNearZ_draw:
     sw     $t1, 0x8($s3)
    /* Store the four XY words in the packet, $t9 bytes apart, while collecting the
     * minimum depth in $t1. Any SZ of zero drops the quad. */
    addu    $t0, $s3, $t9
    sw      $t2, 0x8($t0)
    addu    $t0, $t0, $t9
    mfc2    $t1, $16                            # SZ0 (vertex 0)
    sw      $t3, 0x8($t0)
    beqz    $t1, .LModelDrawQuadsNearZ_loop
     addu   $t0, $t0, $t9
    mfc2    $t2, $17                            # SZ1 (vertex 1)
    sw      $t4, 0x8($t0)
    beqz    $t2, .LModelDrawQuadsNearZ_loop
     slt    $t0, $t2, $t1                       # keep the smaller of SZ0 and SZ1
    beqz    $t0, .LModelDrawQuadsNearZ_z1Done
     mfc2   $t3, $18                            # SZ2 (vertex 2)
    addu    $t1, $t2, $zero
.LModelDrawQuadsNearZ_z1Done:
    nop
    beqz    $t3, .LModelDrawQuadsNearZ_loop
     mfc2   $t4, $19                            # SZ3 (vertex 3)
    slt     $t0, $t3, $t1
    beqz    $t0, .LModelDrawQuadsNearZ_z2Done
     and    $s3, $s3, $s6                       # 24-bit packet address for the OT
    addu    $t1, $t3, $zero
.LModelDrawQuadsNearZ_z2Done:
    nop
    beqz    $t4, .LModelDrawQuadsNearZ_loop
     slt    $t2, $t4, $t1
    beqz    $t2, .LModelDrawQuadsNearZ_z3Done
     addiu  $s2, $s2, 0x1                       # count the quad (all depths are non-zero here)
    addu    $t1, $t4, $zero
.LModelDrawQuadsNearZ_z3Done:
    nop
    /* Link the packet into the OT at depth >> shift, as AddPrim does. */
    beqz    $t1, .LModelDrawQuadsNearZ_loop
     srav   $t0, $t1, $t7
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    lw      $t1, 0($t0)                         # old head of this OT slot
    sw      $s3, 0($t0)                         # the packet becomes the head
    or      $t1, $t1, $t8                       # packet tag: length | old head
    j       .LModelDrawQuadsNearZ_loop
     sw     $t1, 0($s3)
.size ModelDrawQuadsNearZ, . - ModelDrawQuadsNearZ
