/*
 * void BattleDrawGridSpans(u32* pOt, s32 x, s32 z)
 *
 * Draws the visible part of the 128x128-vertex battle floor as textured, depth
 * cued triangles (POLY_FT3, 0x20 bytes, two per cell). Which cells are drawn
 * comes from two byte tables in the scratchpad, indexed by grid row 0-126:
 * g_BattleSpanTableMax (0x1F800000) is the end column, g_BattleSpanTableMin
 * (0x1F800080) the first column. A row is skipped if the end is 0, the start is
 * 0xFF or the start is not below the end. Cell (col, row) spans world x from
 * col * 256 - x and world z from row * 256 - z, heights from g_BattleGridCells.
 *
 * The flags halfword of a cell picks its texture: bits 0-1 one of four sets of
 * corner UVs at 0x1F800120 + 8 * n (four u16, for the corners (col, row),
 * (col+1, row), (col, row+1), (col+1, row+1)), bits 2-3 one of four tpage/clut
 * words at 0x1F800140, and bits 4-7 and 12-15 are added to u and v. The copy at
 * 0x1F800120 is g_BattleSpanRenderParams.
 *
 * The caller must have loaded the GTE: rotation and translation, depth cue
 * settings, and RGBC with the colour and code 0x24. Packets are written to
 * g_BattleSpanPrimPools[g_BattleDrawBufferIndex] with no overflow check, and
 * linked into pOt at (largest SZ of the three >> 4). 0x1F800100-0x1F80011F holds
 * the four corner SVECTORs. Adds the number of cells in the drawn spans to
 * g_ModelPolyCount and the number of triangles emitted to
 * g_ModelEmittedPacketCount.
 *
 * Assembly in the original: it saves registers below $sp without a frame, issues
 * GTE commands with no padding and uses the trapping add.
 */
glabel BattleDrawGridSpans
    sw      $s0, -0x4($sp)
    sw      $s1, -0x8($sp)
    sw      $s2, -0x10($sp)
    sw      $s3, -0x14($sp)
    sw      $s4, -0x18($sp)
    sw      $s5, -0x1C($sp)
    sw      $s6, -0x20($sp)
    sw      $s7, -0x24($sp)
    lui     $s5, (0xFFFFFF >> 16)           # mask for a 24-bit address
    ori     $s5, $s5, (0xFFFFFF & 0xFFFF)
    lui     $s6, (0xFFFF0000 >> 16)         # mask for the clut half of a tpage/clut word
    lui     $s7, (0x7000000 >> 16)          # tag length 7 (POLY_FT3)
    lui     $t8, (0x1F800000 >> 16)         # scratchpad: span end table
    addu    $t6, $t8, $zero
    addu    $t5, $t8, $zero
    addu    $a3, $t8, $zero
    ori     $t6, $t6, (0x1F800080 & 0xFFFF) # $t6: span start table
    ori     $a3, $a3, (0x1F800100 & 0xFFFF) # $a3: corner vertices
    ori     $t5, $t5, (0x1F800120 & 0xFFFF) # $t5: UV and tpage/clut tables
    /* $s4 = next free packet of this frame's pool. */
    lui     $t0, %hi(g_BattleDrawBufferIndex)
    lbu     $t0, %lo(g_BattleDrawBufferIndex)($t0)
    lui     $t1, %hi(g_BattleSpanPrimPools)
    addiu   $t1, $t1, %lo(g_BattleSpanPrimPools)
    sll     $t0, $t0, 2
    add     $t0, $t0, $t1
    lw      $s4, 0x0($t0)
    addu    $t7, $zero, $zero               # $t7 = row
.LBattleDrawGridSpans_row:
    /* Fetch the row's span: $t2 = end column, $t1 = start column. */
    addu    $t3, $t7, $t8
    lbu     $t2, (0x1F800000 & 0xFFFF)($t3)
    addu    $t3, $t7, $t6
    beqz    $t2, .LBattleDrawGridSpans_nextRow
     nop
    lbu     $t1, 0x0($t3)
    ori     $t0, $zero, 0xFF
    beq     $t1, $t0, .LBattleDrawGridSpans_nextRow
     nop
    sltu    $t0, $t1, $t2
    beqz    $t0, .LBattleDrawGridSpans_nextRow
     subu   $s1, $t2, $t1                   # delay slot: $s1 = cells in the span
    beq     $t1, $t2, .LBattleDrawGridSpans_nextRow
     sll    $t0, $t7, 8
    /* $v1 = z of the row's near edge, $v0 = x of the first column. */
    subu    $v1, $t0, $a2
    sll     $t0, $t1, 8
    subu    $v0, $t0, $a1
    /* Count the cells. */
    lui     $t0, %hi(g_ModelPolyCount)
    lw      $t0, %lo(g_ModelPolyCount)($t0)
    nop
    addu    $t0, $t0, $s1
    lui     $at, %hi(g_ModelPolyCount)
    sw      $t0, %lo(g_ModelPolyCount)($at)
    /* $t4 = first cell of the span (rows are 128 cells), $t9 = its end. */
    sll     $t0, $t7, 7
    addu    $t0, $t0, $t1
    sll     $t0, $t0, 2
    lui     $t3, %hi(g_BattleGridCells)
    lw      $t3, %lo(g_BattleGridCells)($t3)
    sll     $s1, $s1, 2
    addu    $t4, $t3, $t0
    addu    $t9, $t4, $s1
    /* Build the four corners in the scratchpad: V0 = (col, row),
       V1 = (col+1, row+1), V2 = (col+1, row), V3 = (col, row+1). */
.LBattleDrawGridSpans_cell:
    sh      $v0, 0x18($a3)
    sh      $v0, 0x0($a3)
    sh      $v1, 0x14($a3)
    sh      $v1, 0x4($a3)
    addiu   $v0, $v0, 0x100                 # x of the next column, also the start of the next cell
    sh      $v0, 0x10($a3)
    sh      $v0, 0x8($a3)
    addiu   $t0, $v1, 0x100
    sh      $t0, 0x1C($a3)
    sh      $t0, 0xC($a3)
    lw      $t0, 0x0($t4)                   # cell (col, row): height and flags
    lhu     $t1, 0x204($t4)                 # height of cell (col+1, row+1)
    lhu     $t2, 0x4($t4)                   # height of cell (col+1, row)
    lhu     $t3, 0x200($t4)                 # height of cell (col, row+1)
    sh      $t0, 0x2($a3)
    sh      $t1, 0xA($a3)
    sh      $t2, 0x12($a3)
    sh      $t3, 0x1A($a3)
    /* First triangle: V0, V1, V2. */
    lwc2    $0, 0x0($a3)
    lwc2    $1, 0x4($a3)
    lwc2    $2, 0x8($a3)
    lwc2    $3, 0xC($a3)
    lwc2    $4, 0x10($a3)
    lwc2    $5, 0x14($a3)
    srl     $t1, $t0, 16                    # $t1 = flags
    andi    $s1, $t1, 0xF0F0                # $s1 = the cell's UV offset
    RTPT                                    # project the three corners
    /* While it runs: $s2 = UV set, $s3 = tpage (low) and clut (high). */
    andi    $t0, $t1, 0x3
    sll     $t0, $t0, 3
    addu    $s2, $t5, $t0
    andi    $t0, $t1, 0xC
    addu    $t0, $t0, $t5
    lw      $s3, 0x20($t0)
    NCLIP                                   # MAC0 = winding
    /* Load the second triangle's last two vertices: V0, V3, V1. */
    lwc2    $2, 0x18($a3)
    lwc2    $3, 0x1C($a3)
    lwc2    $4, 0x8($a3)
    mfc2    $t0, $24
    lwc2    $5, 0xC($a3)
    blez    $t0, .LBattleDrawGridSpans_second # back-facing
     nop
    DPCS                                    # RGB2 = RGBC depth cued by IR0
    /* Texture words: uv0 | clut at +0xC, uv1 | tpage at +0x14, uv2 at +0x1C. */
    lhu     $t0, 0x0($s2)
    lhu     $t1, 0x6($s2)
    lhu     $t2, 0x2($s2)
    and     $t3, $s3, $s6
    or      $t0, $s1, $t0
    or      $t0, $t0, $t3
    sw      $t0, 0xC($s4)
    sll     $t3, $s3, 16
    or      $t1, $s1, $t1
    or      $t1, $t1, $t3
    sw      $t1, 0x14($s4)
    or      $t2, $s1, $t2
    sh      $t2, 0x1C($s4)
    mfc2    $t0, $17                        # SZ1
    mfc2    $t1, $18                        # SZ2
    mfc2    $t2, $19                        # SZ3
    slt     $t3, $t1, $t0
    bnez    $t3, .LBattleDrawGridSpans_firstMaxZ
     swc2   $22, 0x4($s4)                   # delay slot: RGB2 is the packet's colour and code
    addu    $t0, $t1, $zero
.LBattleDrawGridSpans_firstMaxZ:
    slt     $t3, $t2, $t0
    bnez    $t3, .LBattleDrawGridSpans_firstLink
     and    $s4, $s4, $s5                   # delay slot: keep the packet address to 24 bits
    addu    $t0, $t2, $zero
.LBattleDrawGridSpans_firstLink:
    /* Link at the farthest vertex's depth. */
    srl     $t0, $t0, 4
    sll     $t0, $t0, 2
    addu    $t0, $t0, $a0
    lw      $t1, 0x0($t0)
    swc2    $14, 0x18($s4)                  # xy2 = SXY2
    swc2    $12, 0x8($s4)                   # xy0 = SXY0
    swc2    $13, 0x10($s4)                  # xy1 = SXY1
    sw      $s4, 0x0($t0)
    nop
    or      $t1, $t1, $s7
    addiu   $s4, $s4, 0x20
    sw      $t1, -0x20($s4)                 # tag = old list head, length 7
.LBattleDrawGridSpans_second:
    RTPT                                    # second triangle
    NCLIP
    mfc2    $t0, $24
    addiu   $t4, $t4, 0x4                   # next cell
    blez    $t0, .LBattleDrawGridSpans_nextCell
     nop
    DPCS                                    # RGB2 = depth-cued colour
    /* Same packet layout, with the UVs of V0, V3, V1. */
    lhu     $t0, 0x0($s2)
    lhu     $t1, 0x4($s2)
    lhu     $t2, 0x6($s2)
    and     $t3, $s3, $s6
    or      $t0, $s1, $t0
    or      $t0, $t0, $t3
    sw      $t0, 0xC($s4)
    sll     $t3, $s3, 16
    or      $t1, $s1, $t1
    or      $t1, $t1, $t3
    sw      $t1, 0x14($s4)
    or      $t2, $s1, $t2
    sh      $t2, 0x1C($s4)
    mfc2    $t0, $17
    mfc2    $t1, $18
    mfc2    $t2, $19
    slt     $t3, $t1, $t0
    bnez    $t3, .LBattleDrawGridSpans_secondMaxZ
     swc2   $22, 0x4($s4)
    addu    $t0, $t1, $zero
.LBattleDrawGridSpans_secondMaxZ:
    slt     $t3, $t2, $t0
    bnez    $t3, .LBattleDrawGridSpans_secondLink
     and    $s4, $s4, $s5
    addu    $t0, $t2, $zero
.LBattleDrawGridSpans_secondLink:
    srl     $t0, $t0, 4
    sll     $t0, $t0, 2
    addu    $t0, $t0, $a0
    lw      $t1, 0x0($t0)
    swc2    $14, 0x18($s4)
    swc2    $12, 0x8($s4)
    swc2    $13, 0x10($s4)
    sw      $s4, 0x0($t0)
    nop
    or      $t1, $t1, $s7
    addiu   $s4, $s4, 0x20
    sw      $t1, -0x20($s4)
.LBattleDrawGridSpans_nextCell:
    bne     $t4, $t9, .LBattleDrawGridSpans_cell # more cells in this span
     nop
.LBattleDrawGridSpans_nextRow:
    addiu   $t7, $t7, 0x1
    slti    $t0, $t7, 0x7F                  # rows 0-126
    bnez    $t0, .LBattleDrawGridSpans_row
     nop
    /* Emitted triangles = bytes written to the pool / 0x20. */
    lui     $t0, %hi(g_BattleDrawBufferIndex)
    lbu     $t0, %lo(g_BattleDrawBufferIndex)($t0)
    lui     $t1, %hi(g_BattleSpanPrimPools)
    addiu   $t1, $t1, %lo(g_BattleSpanPrimPools)
    sll     $t0, $t0, 2
    addu    $t0, $t0, $t1
    lw      $t0, 0x0($t0)
    and     $s4, $s4, $s5
    and     $t0, $t0, $s5
    lui     $t1, %hi(g_ModelEmittedPacketCount)
    lw      $t1, %lo(g_ModelEmittedPacketCount)($t1)
    subu    $t0, $s4, $t0
    srl     $v0, $t0, 5
    addu    $t1, $t1, $v0
    lui     $at, %hi(g_ModelEmittedPacketCount)
    sw      $t1, %lo(g_ModelEmittedPacketCount)($at)
    /* Restore. */
    lw      $s0, -0x4($sp)
    lw      $s1, -0x8($sp)
    lw      $s2, -0x10($sp)
    lw      $s3, -0x14($sp)
    lw      $s4, -0x18($sp)
    lw      $s5, -0x1C($sp)
    lw      $s6, -0x20($sp)
    jr      $ra
     lw     $s7, -0x24($sp)
    nop
.size BattleDrawGridSpans, . - BattleDrawGridSpans
