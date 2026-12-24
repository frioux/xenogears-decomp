// Portable BattleDrawGridSpans: the visible part of the 128x128-vertex battle floor as
// textured, depth cued triangles (POLY_FT3), two per cell. Which cells are drawn comes from
// the span tables in the scratchpad; see BattleSpanScratch and
// src/battling/main/misc2/BattleDrawGridSpans.s. The caller loads the GTE (rotation,
// translation, projection, depth cue, and RGBC with the colour and code 0x24). No overflow
// check on the packet pool.
//
// Verified by portable/test/run.py against the retail routine: random spans (including
// empty and inverted ones), heights, texture flags, transforms; packets, ordering table,
// counters and scratchpad compared.
#include "portable/gte.h"
#include "portable/port.h"
#include "portable/battling.h"

#define GRID_ROWS 127           // rows of cells
#define GRID_VERTICES 128       // per row
#define GRID_SPACING 0x100      // world units between vertices
#define SPAN_NO_START 0xFF
#define SPAN_TAG_LENGTH (7u << 24)
#define SPAN_DEPTH_SHIFT 4
#define SPAN_LINK_MASK 0x00FFFFFF

// The scratchpad from 0x1F800000, as the routine and BattleRenderShadedSpans use it.
typedef struct {
    /* 0x000 */ u8 spanEnd[0x80];    // per row: column past the last cell, 0 for none
    /* 0x080 */ u8 spanStart[0x80];  // per row: first column, 0xFF for none
    /* 0x100 */ SVECTOR corners[4];  // the cell being drawn: (0,0) (1,1) (1,0) (0,1)
    /* 0x120 */ u16 uv[4][4];        // corner UVs per texture set: (0,0) (1,0) (0,1) (1,1)
    /* 0x140 */ u32 texPage[4];      // tpage (low) and clut (high)
} BattleSpanScratch;  // Size: 0x150
STATIC_ASSERT_SIZEOF(BattleSpanScratch, 0x150);

// Transforms V0-V2 and, if they face the camera, emits the triangle with the given corner
// UVs. Returns the next free packet.
static u8* EmitTriangle(u8* pPacket, u32* pOt, u32 texPage, u32 uvOffset, u16 uv0, u16 uv1, u16 uv2) {
    POLY_FT3* pPoly = (POLY_FT3*)pPacket;
    u32 depth;
    u32* pEntry;
    u32 next;
    int i;

    if ((s32)GteReadData(GTE_MAC0) <= 0) {
        return pPacket;
    }
    GteCommand(GTE_CMD_DPCS);
    *(u32*)&pPoly->u0 = uvOffset | uv0 | (texPage & 0xFFFF0000);
    *(u32*)&pPoly->u1 = uvOffset | uv1 | texPage << 16;
    *(u16*)&pPoly->u2 = uvOffset | uv2;
    *(u32*)&pPoly->r0 = GteReadData(GTE_RGB2);
    // the farthest vertex's depth
    depth = GteReadData(GTE_SZ1);
    for (i = 1; i < 3; i++) {
        u32 z = GteReadData(GTE_SZ1 + i);

        if (z >= depth) {
            depth = z;
        }
    }
    pEntry = &pOt[depth >> SPAN_DEPTH_SHIFT];
    next = *pEntry;
    *(u32*)&pPoly->x0 = GteReadData(GTE_SXY0);
    *(u32*)&pPoly->x1 = GteReadData(GTE_SXY1);
    *(u32*)&pPoly->x2 = GteReadData(GTE_SXY2);
    *pEntry = PortLinkAddress(pPacket) & SPAN_LINK_MASK;
    *(u32*)pPacket = next | SPAN_TAG_LENGTH;
    return pPacket + sizeof(POLY_FT3);
}

static void SetCorner(SVECTOR* pCorner, int x, int y, int z) {
    pCorner->vx = x;
    pCorner->vy = y;
    pCorner->vz = z;
}

void BattleDrawGridSpans(u32* pOt, s32 x, s32 z) {
    BattleSpanScratch* pScratch = (BattleSpanScratch*)g_PortScratchpad;
    u8* pPool = g_BattleSpanPrimPools[g_BattleDrawBufferIndex];
    u8* pPacket = pPool;
    const BattleGridCell* pCell;
    const u16* pUv;
    u32 texPage;
    u32 uvOffset;
    int row, column, end;
    int worldX, worldZ;
    int flags;

    for (row = 0; row < GRID_ROWS; row++) {
        column = pScratch->spanStart[row];
        end = pScratch->spanEnd[row];
        if (end == 0 || column == SPAN_NO_START || column >= end) {
            continue;
        }
        worldZ = row * GRID_SPACING - z;
        worldX = column * GRID_SPACING - x;
        g_ModelPolyCount += end - column;
        pCell = &g_BattleGridCells[row * GRID_VERTICES + column];
        for (; column < end; column++, pCell++, worldX += GRID_SPACING) {
            SetCorner(&pScratch->corners[0], worldX, pCell[0].fields.height, worldZ);
            SetCorner(&pScratch->corners[1], worldX + GRID_SPACING, pCell[GRID_VERTICES + 1].fields.height,
                      worldZ + GRID_SPACING);
            SetCorner(&pScratch->corners[2], worldX + GRID_SPACING, pCell[1].fields.height, worldZ);
            SetCorner(&pScratch->corners[3], worldX, pCell[GRID_VERTICES].fields.height, worldZ + GRID_SPACING);
            flags = (u16)pCell->fields.flags;
            uvOffset = flags & 0xF0F0;
            pUv = pScratch->uv[flags & 3];
            texPage = pScratch->texPage[(flags >> 2) & 3];

            GteLoadVertex(0, &pScratch->corners[0]);
            GteLoadVertex(1, &pScratch->corners[1]);
            GteLoadVertex(2, &pScratch->corners[2]);
            GteCommand(GTE_CMD_RTPT);
            GteCommand(GTE_CMD_NCLIP);
            pPacket = EmitTriangle(pPacket, pOt, texPage, uvOffset, pUv[0], pUv[3], pUv[1]);

            // V0 stays corner (0,0)
            GteLoadVertex(1, &pScratch->corners[3]);
            GteLoadVertex(2, &pScratch->corners[1]);
            GteCommand(GTE_CMD_RTPT);
            GteCommand(GTE_CMD_NCLIP);
            pPacket = EmitTriangle(pPacket, pOt, texPage, uvOffset, pUv[0], pUv[2], pUv[3]);
        }
    }
    g_ModelEmittedPacketCount += (pPacket - pPool) / sizeof(POLY_FT3);
}
