/*
 * void WorldMapEmitTerrainBlockPrims(u32* pSrc, u_long* pOt, POLY_FT3* pPrims)
 *
 * Draws an 8x8-cell block of terrain as textured triangles, two per cell.
 * WorldMapDrawTerrainBlock has laid out the 9x9 vertices as SVECTORs at
 * 0x1F800000 (8 bytes each, 0x48 per row); pSrc is the matching 9x9 words, of
 * which each cell uses the one at its first corner:
 *   bit 15      which diagonal splits the cell
 *   bits 8-10   texture page: tpage[n] at 0x1F800308
 *   bit 11      clut bank: clut[bit * 32 + depth] at 0x1F800288
 *   bits 13-14  rotation of the texture in quarter turns
 *   bits 16-19  tile u (units of 16 texels)
 *   bits 20-23  tile v
 * (bits 0-7 and 12 are the height and wave bit, already applied by the caller).
 * With a, b, c, d the corners (col, row), (col+1, row), (col, row+1),
 * (col+1, row+1), the triangles are a b c and b d c, or a d c and b d a when
 * bit 15 is set.
 *
 * A triangle is kept if one vertex has x in 0..319 and one y in 0..215, the
 * largest SZ is below 0xF00 and it faces the screen. It is linked into pOt at
 * that SZ >> 4, its clut chosen by the depth cue value IR0 >> 7. A GTE error on a
 * cell's first triangle skips the second too. Only the tag, positions and texture
 * words of each 0x20-byte POLY_FT3 are written, packed one after another from
 * pPrims. The GTE matrices must be loaded.
 *
 * g_WorldMapTerrainPrimCount counts the triangles; no new cell is started once it
 * reaches 0x7FE.
 *
 * Assembly in the original: it saves $s0-$s5 up to 0x18($sp) of a 0x18-byte frame,
 * so the last is in the caller's frame, uses the trapping addi, and a branch
 * targets a delay slot.
 */
glabel WorldMapEmitTerrainBlockPrims
    addiu   $sp, $sp, -0x18
    sw      $s0, 0x4($sp)
    sw      $s1, 0x8($sp)
    sw      $s2, 0xC($sp)
    sw      $s3, 0x10($sp)
    sw      $s4, 0x14($sp)
    sw      $s5, 0x18($sp)
    lui     $a3, (0x1F800288 >> 16)         # $a3 = scratchpad base
    lui     $s5, (0xFFFFFF >> 16)           # mask for a 24-bit address
    ori     $s5, $s5, (0xFFFFFF & 0xFFFF)
    addu    $t0, $a3, $zero                 # $t0 = the cell's first vertex
    lui     $t1, %hi(g_WorldMapTerrainPrimCount) # $t1 = triangles emitted so far
    lw      $t1, %lo(g_WorldMapTerrainPrimCount)($t1)
    ori     $v0, $zero, 0x8                 # $v0 = rows left
.LWorldMapEmitTerrainBlockPrims_row:
    ori     $v1, $zero, 0x8                 # $v1 = cells left in the row
.LWorldMapEmitTerrainBlockPrims_cell:
    /* Decode the cell word. $t9 keeps its low half shifted up, so that bit 15 is
       the sign; $t8 = tile u | (tile v << 8). */
    lw      $t7, 0x0($a0)
    ori     $t6, $zero, 0x1
    ori     $t5, $zero, 0x2
    sll     $t9, $t7, 16
    srl     $t8, $t7, 12
    andi    $t8, $t8, 0xF0
    srl     $t4, $t7, 8
    andi    $t4, $t4, 0xF000
    or      $t8, $t8, $t4
    sra     $t7, $t7, 13                    # $t7 = texture rotation
    andi    $t7, $t7, 0x3
    /* $s0-$s3 = the UVs of corners a, b, c, d: the four corners of a 16x16 tile,
       turned by the rotation. */
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_turn1
     addu   $s0, $t8, $zero
    addiu   $s1, $t8, 0xF
    addiu   $s2, $t8, 0xF00
    j       .LWorldMapEmitTerrainBlockPrims_loadFirst
     addiu  $s3, $t8, 0xF0F
.LWorldMapEmitTerrainBlockPrims_turn1:
    bne     $t7, $t6, .LWorldMapEmitTerrainBlockPrims_turn2
     addiu  $s0, $t8, 0xF
    addu    $s1, $t8, $zero
    addiu   $s2, $t8, 0xF0F
    j       .LWorldMapEmitTerrainBlockPrims_loadFirst
     addiu  $s3, $t8, 0xF00
.LWorldMapEmitTerrainBlockPrims_turn2:
    bne     $t7, $t5, .LWorldMapEmitTerrainBlockPrims_turn3
     addiu  $s0, $t8, 0xF00
    addiu   $s1, $t8, 0xF0F
    addu    $s2, $t8, $zero
    j       .LWorldMapEmitTerrainBlockPrims_loadFirst
     addiu  $s3, $t8, 0xF
.LWorldMapEmitTerrainBlockPrims_turn3:
    addiu   $s0, $t8, 0xF0F
    addiu   $s1, $t8, 0xF00
    addiu   $s2, $t8, 0xF
    addu    $s3, $t8, $zero
.LWorldMapEmitTerrainBlockPrims_loadFirst:
    sltiu   $t8, $t1, 0x7FE                 # packet limit
    beqz    $t8, .LWorldMapEmitTerrainBlockPrims_done
     nop
    /* First triangle: V0 = a, V2 = c. */
    lwc2    $0, (0x1F800000 & 0xFFFF)($t0)
    lwc2    $1, (0x1F800004 & 0xFFFF)($t0)
    lwc2    $4, (0x1F800048 & 0xFFFF)($t0)
    lwc2    $5, (0x1F80004C & 0xFFFF)($t0)
    bgez    $t9, .LWorldMapEmitTerrainBlockPrims_firstAbc # bit 15: the diagonal
     nop
    /* V1 = d, $s4 = its UV. */
    lwc2    $2, 0x50($t0)
    lwc2    $3, 0x54($t0)
    j       .LWorldMapEmitTerrainBlockPrims_first
     addu   $s4, $s3, $zero
.LWorldMapEmitTerrainBlockPrims_firstAbc:
    /* V1 = b, $s4 = its UV. */
    lwc2    $2, (0x1F800008 & 0xFFFF)($t0)
    lwc2    $3, (0x1F80000C & 0xFFFF)($t0)
    addu    $s4, $s1, $zero
    nop
.LWorldMapEmitTerrainBlockPrims_first:
    RTPT                                    # project the three corners
    cfc2    $t8, $31                        # FLAG
    mfc2    $t2, $12
    bltz    $t8, .LWorldMapEmitTerrainBlockPrims_nextCell # bit 31: GTE error; skips the whole cell
     andi   $t8, $t2, 0xFFFF
    /* One of the three x, and one of the three y, must be on screen. */
    mfc2    $t3, $13
    mfc2    $t4, $14
    sltiu   $t7, $t8, 0x140
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_firstClipY
     andi   $t8, $t3, 0xFFFF
    sltiu   $t7, $t8, 0x140
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_firstClipY
     andi   $t8, $t4, 0xFFFF
    sltiu   $t7, $t8, 0x140
    beqz    $t7, .LWorldMapEmitTerrainBlockPrims_loadSecond
.LWorldMapEmitTerrainBlockPrims_firstClipY:
     sra    $t8, $t2, 16
    sltiu   $t7, $t8, 0xD8
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_firstDepth
     sra    $t8, $t3, 16
    sltiu   $t7, $t8, 0xD8
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_firstDepth
     sra    $t8, $t4, 16
    sltiu   $t7, $t8, 0xD8
    beqz    $t7, .LWorldMapEmitTerrainBlockPrims_loadSecond
     nop
.LWorldMapEmitTerrainBlockPrims_firstDepth:
    /* $t5 = largest of SZ1-SZ3. */
    mfc2    $t5, $17
    mfc2    $t6, $18
    mfc2    $t7, $19
    slt     $t8, $t6, $t5
    bnez    $t8, .LWorldMapEmitTerrainBlockPrims_firstMaxZ3
     nop
    addu    $t5, $t6, $zero
.LWorldMapEmitTerrainBlockPrims_firstMaxZ3:
    slt     $t8, $t7, $t5
    bnez    $t8, .LWorldMapEmitTerrainBlockPrims_firstMaxDone
     nop
    addu    $t5, $t7, $zero
.LWorldMapEmitTerrainBlockPrims_firstMaxDone:
    sltiu   $t8, $t5, 0xF00                 # too far
    beqz    $t8, .LWorldMapEmitTerrainBlockPrims_loadSecond
     sra    $t5, $t5, 4                     # delay slot: ordering table index
    NCLIP                                   # winding, into MAC0
    sll     $t5, $t5, 2
    mfc2    $t7, $24                        # MAC0
    mfc2    $t6, $8                         # IR0, the depth cue value
    blez    $t7, .LWorldMapEmitTerrainBlockPrims_loadSecond # back-facing
     addu   $t5, $a1, $t5                   # delay slot: $t5 = ordering table entry
    /* Clamp IR0 to 0xFFF. */
    sltiu   $t8, $t6, 0x1000
    bnez    $t8, .LWorldMapEmitTerrainBlockPrims_firstEmit
     srl    $t7, $t9, 23
    sra     $t6, $s5, 12                    # 0xFFFFFF >> 12 = 0xFFF
.LWorldMapEmitTerrainBlockPrims_firstEmit:
    /* $t7 = tpage id from cell bits 8-10. */
    andi    $t7, $t7, 0xE
    addu    $t7, $t7, $a3
    lhu     $t7, (0x1F800308 & 0xFFFF)($t7)
    /* $t6 = clut id: bank from cell bit 11, shade from IR0 >> 7. */
    srl     $t8, $t9, 21
    andi    $t8, $t8, 0x40
    sra     $t6, $t6, 7
    sll     $t6, $t6, 1
    addu    $t6, $t6, $t8
    addu    $t6, $t6, $a3
    lhu     $t6, (0x1F800288 & 0xFFFF)($t6)
    lw      $t8, 0x0($t5)                   # old list head
    sll     $t6, $t6, 16
    sll     $t7, $t7, 16
    /* Fill and link the packet. uv0 = a, uv1 = $s4, uv2 = c. */
    or      $t6, $t6, $s0
    or      $t7, $t7, $s4
    addiu   $t1, $t1, 0x1
    sw      $t2, 0x8($a2)                   # xy0
    sw      $t3, 0x10($a2)                  # xy1
    sw      $t4, 0x18($a2)                  # xy2
    sh      $s2, 0x1C($a2)
    and     $s4, $a2, $s5                   # 24-bit packet address
    lui     $t2, (0x7000000 >> 16)          # tag length 7 (POLY_FT3)
    or      $t2, $t2, $t8
    addiu   $a2, $a2, 0x20
    sw      $t6, -0x14($a2)                 # uv0 | clut at +0xC
    sw      $t7, -0xC($a2)                  # uv1 | tpage at +0x14
    sw      $t2, -0x20($a2)
    sw      $s4, 0x0($t5)                   # new list head
.LWorldMapEmitTerrainBlockPrims_loadSecond:
    /* Second triangle: V0 = b, V1 = d. */
    lwc2    $0, 0x8($t0)
    lwc2    $1, 0xC($t0)
    lwc2    $2, 0x50($t0)
    lwc2    $3, 0x54($t0)
    bgez    $t9, .LWorldMapEmitTerrainBlockPrims_secondBdc # the diagonal again
     nop
    /* V2 = a, $s4 = its UV. */
    lwc2    $4, 0x0($t0)
    lwc2    $5, 0x4($t0)
    j       .LWorldMapEmitTerrainBlockPrims_second
     addu   $s4, $s0, $zero
.LWorldMapEmitTerrainBlockPrims_secondBdc:
    /* V2 = c, $s4 = its UV. */
    lwc2    $4, 0x48($t0)
    lwc2    $5, 0x4C($t0)
    addu    $s4, $s2, $zero
    nop
.LWorldMapEmitTerrainBlockPrims_second:
    RTPT                                    # project the three corners
    cfc2    $t8, $31                        # FLAG
    mfc2    $t2, $12
    bltz    $t8, .LWorldMapEmitTerrainBlockPrims_nextCell
     andi   $t8, $t2, 0xFFFF
    mfc2    $t3, $13
    mfc2    $t4, $14
    sltiu   $t7, $t8, 0x140
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_secondClipY
     andi   $t8, $t3, 0xFFFF
    sltiu   $t7, $t8, 0x140
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_secondClipY
     andi   $t8, $t4, 0xFFFF
    sltiu   $t7, $t8, 0x140
    beqz    $t7, .LWorldMapEmitTerrainBlockPrims_nextCell
.LWorldMapEmitTerrainBlockPrims_secondClipY:
     sra    $t8, $t2, 16
    sltiu   $t7, $t8, 0xD8
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_secondDepth
     sra    $t8, $t3, 16
    sltiu   $t7, $t8, 0xD8
    bnez    $t7, .LWorldMapEmitTerrainBlockPrims_secondDepth
     sra    $t8, $t4, 16
    sltiu   $t7, $t8, 0xD8
    beqz    $t7, .LWorldMapEmitTerrainBlockPrims_nextCell
     nop
.LWorldMapEmitTerrainBlockPrims_secondDepth:
    /* As for the first triangle. */
    mfc2    $t5, $17
    mfc2    $t6, $18
    mfc2    $t7, $19
    slt     $t8, $t6, $t5
    bnez    $t8, .LWorldMapEmitTerrainBlockPrims_secondMaxZ3
     nop
    addu    $t5, $t6, $zero
.LWorldMapEmitTerrainBlockPrims_secondMaxZ3:
    slt     $t8, $t7, $t5
    bnez    $t8, .LWorldMapEmitTerrainBlockPrims_secondMaxDone
     nop
    addu    $t5, $t7, $zero
.LWorldMapEmitTerrainBlockPrims_secondMaxDone:
    sltiu   $t8, $t5, 0xF00
    beqz    $t8, .LWorldMapEmitTerrainBlockPrims_nextCell
     sra    $t5, $t5, 4
    NCLIP                                   # winding, into MAC0
    sll     $t5, $t5, 2
    mfc2    $t7, $24
    mfc2    $t6, $8
    blez    $t7, .LWorldMapEmitTerrainBlockPrims_nextCell
     addu   $t5, $a1, $t5
    sltiu   $t8, $t6, 0x1000
    bnez    $t8, .LWorldMapEmitTerrainBlockPrims_secondEmit # clamp IR0 to 0xFFF
     srl    $t7, $t9, 23
    sra     $t6, $s5, 12
.LWorldMapEmitTerrainBlockPrims_secondEmit:
    andi    $t7, $t7, 0xE
    addu    $t7, $t7, $a3
    lhu     $t7, (0x1F800308 & 0xFFFF)($t7)
    srl     $t8, $t9, 21
    andi    $t8, $t8, 0x40
    sra     $t6, $t6, 7
    sll     $t6, $t6, 1
    addu    $t6, $t6, $t8
    addu    $t6, $t6, $a3
    lhu     $t6, (0x1F800288 & 0xFFFF)($t6)
    lw      $t8, 0x0($t5)
    /* uv0 = b, uv1 = d, uv2 = $s4. */
    sll     $t6, $t6, 16
    sll     $t7, $t7, 16
    or      $t6, $t6, $s1
    or      $t7, $t7, $s3
    addiu   $t1, $t1, 0x1
    sw      $t2, 0x8($a2)
    sw      $t3, 0x10($a2)
    sw      $t4, 0x18($a2)
    sh      $s4, 0x1C($a2)
    and     $s4, $a2, $s5
    lui     $t2, (0x7000000 >> 16)
    or      $t2, $t2, $t8
    addiu   $a2, $a2, 0x20
    sw      $t6, -0x14($a2)
    sw      $t7, -0xC($a2)
    sw      $t2, -0x20($a2)
    sw      $s4, 0x0($t5)
.LWorldMapEmitTerrainBlockPrims_nextCell:
    addiu   $a0, $a0, 0x4
    addi    $v1, $v1, -0x1                  # cells left
    bnez    $v1, .LWorldMapEmitTerrainBlockPrims_cell
     addiu  $t0, $t0, %lo(D_1F800008)       # delay slot: next vertex (8 bytes)
    /* Skip the ninth word and vertex of the row. */
    addiu   $a0, $a0, 0x4
    addi    $v0, $v0, -0x1
    bnez    $v0, .LWorldMapEmitTerrainBlockPrims_row
     addiu  $t0, $t0, 0x8
.LWorldMapEmitTerrainBlockPrims_done:
    /* Save the count and restore. */
    lui     $at, %hi(g_WorldMapTerrainPrimCount)
    sw      $t1, %lo(g_WorldMapTerrainPrimCount)($at)
    lw      $s5, 0x18($sp)
    lw      $s4, 0x14($sp)
    lw      $s3, 0x10($sp)
    lw      $s2, 0xC($sp)
    lw      $s1, 0x8($sp)
    lw      $s0, 0x4($sp)
    addiu   $sp, $sp, 0x18
    jr      $ra
     nop
.size WorldMapEmitTerrainBlockPrims, . - WorldMapEmitTerrainBlockPrims
