/*
 * void ModelDrawLitPolyG3(ModelPacketNode* pIndices, short count)
 *
 * Draws a run of Gouraud-shaded triangles (POLY_G3), computing the three vertex
 * colours from the vertex normals in g_pCurModelNormals.
 * It is a ModelPacketRenderFn (include/system/model.h), reached through
 * g_ModelPacketTypes as render mode 1.
 *
 * $a0 points at count 8-byte records of u16 vertex indices. $a1 is the count, which
 * may be zero. The vertices come from g_pCurModelVertices; the GTE rotation,
 * translation and projection, the light and colour matrices and the background
 * colour must already be set up.
 * g_pCurModelLightData points at one RGBC word per triangle, the unlit colour and
 * GPU code; it is advanced past every record, drawn or not.
 * One 0x1C-byte packet per record starts at g_pCurModelPacket. The first three words
 * of the scratchpad (0x1F800000) are overwritten.
 *
 * A triangle is linked into g_pCurModelOt when it faces the camera (NCLIP result
 * positive), passes the screen test and OTZ is non-zero, at index
 * OTZ >> g_GfxOTDepthShift.
 * On return g_pCurModelPacket is past the run (advanced for rejected primitives too,
 * and possibly as a KUSEG address) and g_ModelEmittedPacketCount counts the
 * primitives linked. Leaves through
 * .LModelDrawPolysAverageZ_exit.
 *
 * Assembly in the original: $s0-$s7 saved below $sp with no frame, and a jump into
 * another function's epilogue, plus the trapping add and sub.
 */
glabel ModelDrawLitPolyG3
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
    lui     $a3, %hi(g_pCurModelNormals)
    lw      $a3, %lo(g_pCurModelNormals)($a3)   # $a3 = normal array, one per vertex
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
    lui     $t9, %hi(g_GfxOTDepthShift)
    lw      $t9, %lo(g_GfxOTDepthShift)($t9)    # $t9 = depth to OT index shift
    lui     $s7, %hi(g_pCurModelLightData)
    lw      $s7, %lo(g_pCurModelLightData)($s7) # $s7 = light data: one RGBC word per triangle
    lui     $s6, (0xFFFFFF >> 16)
    ori     $s6, $s6, (0xFFFFFF & 0xFFFF)       # $s6 = 24-bit address mask
    lui     $a2, (0x1F800008 >> 16)             # $a2 = scratchpad, holds three normal addresses
    /* $t6-$t8 = addresses of the first triangle's vertices. */
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t7, $t4, 13
    andi    $t7, $t7, 0xFFF8
    addu    $t7, $t7, $s0
    sll     $t8, $t5, 3
    addu    $t8, $t8, $s0
    addiu   $s3, $s3, -0x1C                     # the loop adds the packet size before using $s3
    sub     $a3, $a3, $s0                       # vertex address + $a3 = normal address
.LModelDrawLitPolyG3_loop:
    /* V0-V2 = this triangle's vertices; transform them: SXY0-2 and SZ1-SZ3. */
    lwc2    $0, 0($t6)
    lwc2    $1, 0x4($t6)
    lwc2    $2, 0($t7)
    lwc2    $3, 0x4($t7)
    lwc2    $4, 0($t8)
    lwc2    $5, 0x4($t8)
    beqz    $a1, .LModelDrawLitPolyG3_done      # $a1 = primitives left
     RTPT
    /* Put the three normal addresses aside: lighting happens only if it is drawn. */
    add     $t6, $t6, $a3
    add     $t7, $t7, $a3
    add     $t8, $t8, $a3
    sw      $t6, (0x1F800000 & 0xFFFF)($a2)
    sw      $t7, (0x1F800004 & 0xFFFF)($a2)
    sw      $t8, (0x1F800008 & 0xFFFF)($a2)
    /* Advance and compute the next triangle's vertex addresses. */
    addiu   $a1, $a1, -0x1
    addiu   $a0, $a0, 0x8
    addiu   $s7, $s7, 0x4
    lw      $t4, 0($a0)
    lhu     $t5, 0x4($a0)
    addiu   $s3, $s3, 0x1C                      # $s3 = this triangle's packet
    andi    $t6, $t4, 0xFFFF
    sll     $t6, $t6, 3
    addu    $t6, $t6, $s0
    srl     $t7, $t4, 13
    andi    $t7, $t7, 0xFFF8
    addu    $t7, $t7, $s0
    sll     $t8, $t5, 3
    addu    $t8, $t8, $s0
    /* This reads GTE data register 31 (LZCR, always 1 to 32), not the FLAG control
     * register that cfc2 would read, so the error test below never branches. */
    mfc2    $t0, $31
    mfc2    $t1, $12                            # SXY0
    bltz    $t0, .LModelDrawLitPolyG3_loop
     sltu   $t0, $t1, $v0
    mfc2    $t2, $13                            # SXY1
    mfc2    $t3, $14                            # SXY2
    NCLIP                                       # MAC0 = signed area of SXY0-2
    /* Screen test. An SXY word is (y << 16) | x. The primitive is kept only if some
     * vertex has 0 <= y < height - 1 (unsigned compare of the whole word, so negative
     * y fails) and some vertex, not necessarily the same one, has 0 <= x < width. */
    bnez    $t0, .LModelDrawLitPolyG3_clipX
     sltu   $t0, $t2, $v0
    bnez    $t0, .LModelDrawLitPolyG3_clipX
     sltu   $t0, $t3, $v0
    beqz    $t0, .LModelDrawLitPolyG3_loop      # no vertex in the y range: next triangle
.LModelDrawLitPolyG3_clipX:
     andi   $t0, $t1, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyG3_draw
     andi   $t0, $t2, 0xFFFF
    sltu    $t0, $t0, $v1
    bnez    $t0, .LModelDrawLitPolyG3_draw
     andi   $t0, $t3, 0xFFFF
    sltu    $t0, $t0, $v1
    beqz    $t0, .LModelDrawLitPolyG3_loop      # no vertex in the x range: next triangle
.LModelDrawLitPolyG3_draw:
     mfc2   $t0, $24                            # MAC0
    sw      $t1, 0x8($s3)
    blez    $t0, .LModelDrawLitPolyG3_loop      # back face or zero area
     sw     $t2, 0x10($s3)
    /* Visible: finish storing SXY0-2 and get the average depth. */
    AVSZ3                                       # OTZ = scaled average of SZ1-SZ3
    sw      $t3, 0x18($s3)
    and     $s3, $s3, $s6                       # 24-bit packet address for the OT
    mfc2    $t0, $7                             # OTZ
    nop
    beqz    $t0, .LModelDrawLitPolyG3_loop      # zero depth: not drawn
     lw     $t2, (0x1F800000 & 0xFFFF)($a2)
    addiu   $s2, $s2, 0x1
    /* Light it: V0-V2 = the three normals, RGBC (GTE data 6) = the triangle's colour.
     * NCCT returns the lit colours in RGB0-2 (GTE data 20-22). */
    lwc2    $0, 0($t2)
    lw      $t1, (0x1F800004 & 0xFFFF)($a2)
    lwc2    $1, 0x4($t2)
    lw      $t2, (0x1F800008 & 0xFFFF)($a2)
    lwc2    $2, 0($t1)
    lwc2    $3, 0x4($t1)
    lw      $t1, -0x4($s7)                      # this triangle's RGBC word
    lwc2    $4, 0($t2)
    lwc2    $5, 0x4($t2)
    mtc2    $t1, $6
    NCCT
    srav    $t0, $t0, $t9                       # OT index, then &ot[index]
    sll     $t0, $t0, 2
    addu    $t0, $t0, $s4
    mfc2    $t2, $20                            # RGB0
    /* First colour word: RGB0 with the GPU code byte of the source colour. */
    lui     $at, (0xFF000000 >> 16)
    and     $t1, $t1, $at
    and     $t2, $t2, $s6
    or      $t1, $t1, $t2
    sw      $t1, 0x4($s3)
    swc2    $21, 0xC($s3)                       # RGB1
    swc2    $22, 0x14($s3)                      # RGB2
    /* Link into the OT, as AddPrim does; the packet length is 6 words. */
    lw      $t1, 0($t0)                         # old head of this OT slot
    sw      $s3, 0($t0)                         # the packet becomes the head
    lui     $at, (0x6000000 >> 16)
    or      $t1, $t1, $at
    j       .LModelDrawLitPolyG3_loop
     sw     $t1, 0($s3)
.LModelDrawLitPolyG3_done:
    /* Run finished: save the light data cursor and use the common epilogue. */
    lui     $at, %hi(g_pCurModelLightData)
    sw      $s7, %lo(g_pCurModelLightData)($at)
    ori     $a3, $zero, 0x1C                    # packet size, for the epilogue
    j       .LModelDrawPolysAverageZ_exit
     nop
.size ModelDrawLitPolyG3, . - ModelDrawLitPolyG3
