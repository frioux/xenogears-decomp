/*
 * void ModelDrawLitPolyFT4(ModelPacketNode* pIndices, short count)
 *
 * Draws a run of textured flat-shaded quads (POLY_FT4), computing each colour from
 * the face normal stored in the light data.
 * It is a ModelPacketRenderFn (include/system/model.h), reached through
 * g_ModelPacketTypes as render mode 1.
 *
 * $a0 points at count 8-byte records of u16 vertex indices. $a1 is the count, which
 * may be zero. The vertices come from g_pCurModelVertices; the GTE rotation,
 * translation and projection, the light and colour matrices and the background
 * colour must already be set up.
 * g_pCurModelLightData points at one SVECTOR normal per quad; it is advanced past
 * every record, drawn or not. One 0x28-byte packet per record starts at
 * g_pCurModelPacket and must already hold its GPU code byte and UVs.
 *
 * A quad is linked into g_pCurModelOt when the triangle of vertices 0-2 faces the
 * camera (NCLIP result positive), the quad passes the screen test and OTZ is
 * non-zero, at index OTZ >> g_GfxOTDepthShift.
 * On return g_pCurModelPacket is past the run (advanced for rejected primitives too,
 * and possibly as a KUSEG address) and g_ModelEmittedPacketCount has been
 * increased (a quad rejected for OTZ = 0 is counted as well). Leaves through
 * .LModelDrawPolysAverageZ_exit.
 *
 * Assembly in the original: $s0-$s7 saved below $sp with no frame, and a jump into
 * another function's epilogue.
 */
glabel ModelDrawLitPolyFT4
    lui     $t8, (0x9000000 >> 16)              # $t8 = packet length (9 words) in the tag's top byte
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
    lui     $t9, %hi(g_pCurModelLightData)
    lw      $t9, %lo(g_pCurModelLightData)($t9) # $t9 = light data: one face normal per quad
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
    addiu   $s3, $s3, -0x28                     # the loop adds the packet size before using $s3
    lui     $s6, (0xFFFFFF >> 16)
    ori     $s6, $s6, (0xFFFFFF & 0xFFFF)       # $s6 = 24-bit address mask
.LModelDrawLitPolyFT4_loop:
    /* V0 = vertex 0, then transform vertices 0-2: SXY0-2 and SZ1-SZ3. */
    lwc2    $0, 0($t6)
    lwc2    $1, 0x4($t6)
    beqz    $a1, .LModelDrawLitPolyFT4_done     # $a1 = primitives left
     RTPT
    /* Load the next primitive's vertices while the GTE works on this one. */
    addiu   $a1, $a1, -0x1
    addiu   $a0, $a0, 0x8
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    addiu   $s3, $s3, 0x28                      # $s3 = this primitive's packet
    sll     $t6, $t4, 3
    andi    $t6, $t6, 0xFFF8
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
    addiu   $t9, $t9, 0x8                       # light data cursor
    /* This reads GTE data register 31 (LZCR, always 1 to 32), not the FLAG control
     * register that cfc2 would read, so the error tests on $t0 never branch. */
    mfc2    $t0, $31
    NCLIP                                       # MAC0 = signed area of SXY0-2
    bltz    $t0, .LModelDrawLitPolyFT4_loop
     and    $s3, $s3, $s6                       # delay slot: 24-bit packet address for the OT
    lhu     $t0, -0x2($a0)                      # i3 of this quad ($a0 has moved on)
    mfc2    $t1, $12                            # SXY0
    mfc2    $t4, $24                            # MAC0
    sll     $t0, $t0, 3
    blez    $t4, .LModelDrawLitPolyFT4_loop     # back face or zero area
     addu   $t0, $t0, $s0
    mfc2    $t3, $14                            # SXY2 (read again below)
    mfc2    $t2, $13                            # SXY1
    /* Transform vertex 3 on its own. The FIFOs shift, so it lands in SXY2 and SZ3
     * and SZ0-SZ3 then hold the depths of vertices 0-3. */
    lwc2    $0, 0($t0)
    lwc2    $1, 0x4($t0)
    mfc2    $t3, $14                            # SXY2, read before RTPS shifts the FIFO
    RTPS
    /* Screen test. An SXY word is (y << 16) | x. The primitive is kept only if some
     * vertex has 0 <= y < height - 1 (unsigned compare of the whole word, so negative
     * y fails) and some vertex, not necessarily the same one, has 0 <= x < width.
     * The first compare is made while RTPS runs. */
    sltu    $t5, $t1, $v0
    mfc2    $t0, $31
    mfc2    $t4, $14                            # SXY of vertex 3
    bltz    $t0, .LModelDrawLitPolyFT4_loop
     AVSZ4                                      # delay slot: OTZ = scaled average of SZ0-SZ3
    bnez    $t5, .LModelDrawLitPolyFT4_clipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawLitPolyFT4_clipX
     sltu   $t0, $t3, $v0
    bnez    $t0, .LModelDrawLitPolyFT4_clipX
     sltu   $t0, $t4, $v0
    beqz    $t0, .LModelDrawLitPolyFT4_loop     # no vertex in the y range: next quad
.LModelDrawLitPolyFT4_clipX:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyFT4_draw
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyFT4_draw
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyFT4_draw
     andi   $t0, $t4, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawLitPolyFT4_loop     # no vertex in the x range: next quad
.LModelDrawLitPolyFT4_draw:
     mfc2   $t0, $7                             # OTZ
    addiu   $s2, $s2, 0x1
    beqz    $t0, .LModelDrawLitPolyFT4_loop     # zero depth: not drawn
     srav   $t0, $t0, $t7
    /* Light it: V0 = the face normal; NCS returns the light colour in RGB2. */
    lwc2    $0, -0x8($t9)
    lwc2    $1, -0x4($t9)
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    NCS
    /* Fill the packet and link it into the OT. */
    lw      $s1, 0($t0)                         # old head of this OT slot
    lbu     $t5, 0x7($s3)                       # GPU code byte already in the packet
    sw      $t1, 0x8($s3)
    sw      $t2, 0x10($s3)
    sw      $t3, 0x18($s3)
    sw      $t4, 0x20($s3)
    mfc2    $t2, $22                            # RGB2
    sll     $t1, $t5, 24
    and     $t2, $t2, $s6
    or      $t1, $t1, $t2
    or      $t2, $s1, $t8                       # packet tag: length | old head
    sw      $t1, 0x4($s3)                       # colour | code
    sw      $s3, 0($t0)                         # the packet becomes the head
    j       .LModelDrawLitPolyFT4_loop
     sw     $t2, 0($s3)
.LModelDrawLitPolyFT4_done:
    /* Run finished: save the light data cursor and use the common epilogue. */
    lui     $at, %hi(g_pCurModelLightData)
    sw      $t9, %lo(g_pCurModelLightData)($at)
    ori     $a3, $zero, 0x28                    # packet size, for the epilogue
    j       .LModelDrawPolysAverageZ_exit
     nop
.size ModelDrawLitPolyFT4, . - ModelDrawLitPolyFT4
