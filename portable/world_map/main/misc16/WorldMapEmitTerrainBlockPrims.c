// Portable WorldMapEmitTerrainBlockPrims: an 8x8-cell block of terrain as textured
// triangles (POLY_FT3), two per cell, packed one after another from pPrims. The caller
// (WorldMapDrawTerrainBlock) lays out the 9x9 vertices, cluts and texture pages in the
// scratchpad (WorldMapTerrainScratch) and loads the GTE; pSrc is the matching 9x9 cell
// words. The cell word and the culling are described in
// src/world_map/main/misc16/WorldMapEmitTerrainBlockPrims.s. No new cell is started once
// g_WorldMapTerrainPrimCount reaches 0x7FE.
//
// Verified by portable/test/run.py against the retail routine: random cell words,
// vertices (including ones that raise GTE errors), transforms, cluts, texture pages and
// counts near the limit; packets, ordering table and counter compared.
#include "portable/gte.h"
#include "portable/port.h"
#include "portable/world_map.h"
#include "psyq/libgpu.h"

#define TERRAIN_CELLS 8
#define TERRAIN_VERTICES 9  // per row
#define TERRAIN_PRIM_LIMIT 0x7FE
#define TERRAIN_SCREEN_WIDTH 320
#define TERRAIN_SCREEN_HEIGHT 216
#define TERRAIN_MAX_DEPTH 0xF00
#define TERRAIN_DEPTH_SHIFT 4
#define TERRAIN_MAX_CUE 0xFFF
#define TERRAIN_CUE_SHIFT 7  // cue to shade, 32 levels
#define TERRAIN_TAG_LENGTH (7u << 24)
#define TERRAIN_CELL_DIAGONAL 0x8000

typedef struct {
    /* 0x000 */ SVECTOR vertices[TERRAIN_VERTICES][TERRAIN_VERTICES];
    /* 0x288 */ u16 cluts[2][32];  // bank, shade
    /* 0x308 */ u16 texPages[8];
} WorldMapTerrainScratch;
STATIC_ASSERT_SIZEOF(WorldMapTerrainScratch, 0x318);

// The UVs of the corners of a 16x16 tile, turned by quarter turns: a (col, row),
// b (col + 1, row), c (col, row + 1), d (col + 1, row + 1).
typedef struct {
    u16 a, b, c, d;
} TerrainUv;

static TerrainUv CellUv(u32 cell) {
    // tile u and v in units of 16 texels, at bits 4 and 12
    int origin = ((cell >> 12) & 0xF0) | ((cell >> 8) & 0xF000);
    int u0v0 = origin, u1v0 = origin + 0xF, u0v1 = origin + 0xF00, u1v1 = origin + 0xF0F;

    switch ((cell >> 13) & 3) {
    case 0:
        return (TerrainUv){u0v0, u1v0, u0v1, u1v1};
    case 1:
        return (TerrainUv){u1v0, u0v0, u1v1, u0v1};
    case 2:
        return (TerrainUv){u0v1, u1v1, u0v0, u1v0};
    default:
        return (TerrainUv){u1v1, u0v1, u1v0, u0v0};
    }
}

typedef enum {
    TERRAIN_TRIANGLE_DONE,
    TERRAIN_TRIANGLE_ERROR,  // the GTE flagged an error
} TerrainResult;

// Transforms one triangle and, if visible, emits it at *ppPacket.
static TerrainResult EmitTriangle(u32 cell, const SVECTOR* p0, const SVECTOR* p1, const SVECTOR* p2, u16 uv0,
                                  u16 uv1, u16 uv2, u_long* pOt, u8** ppPacket, s32* pNumPrims) {
    const WorldMapTerrainScratch* pScratch = (const WorldMapTerrainScratch*)g_PortScratchpad;
    POLY_FT3* pPoly = (POLY_FT3*)*ppPacket;
    u_long* pEntry;
    u32 sxy[3];
    u32 next;
    u32 depth;
    u32 cue;
    int inX = 0;
    int inY = 0;
    int i;

    GteLoadVertex(0, p0);
    GteLoadVertex(1, p1);
    GteLoadVertex(2, p2);
    GteCommand(GTE_CMD_RTPT);
    if ((s32)GteReadControl(GTE_FLAG) < 0) {
        return TERRAIN_TRIANGLE_ERROR;
    }
    for (i = 0; i < 3; i++) {
        sxy[i] = GteReadData(GTE_SXY0 + i);
        inX |= (sxy[i] & 0xFFFF) < TERRAIN_SCREEN_WIDTH;
        inY |= (u32)((s32)sxy[i] >> 16) < TERRAIN_SCREEN_HEIGHT;
    }
    if (!inX || !inY) {
        return TERRAIN_TRIANGLE_DONE;
    }
    depth = GteReadData(GTE_SZ1);
    for (i = 1; i < 3; i++) {
        u32 z = GteReadData(GTE_SZ1 + i);

        if (z >= depth) {
            depth = z;
        }
    }
    if (depth >= TERRAIN_MAX_DEPTH) {
        return TERRAIN_TRIANGLE_DONE;
    }
    GteCommand(GTE_CMD_NCLIP);
    if ((s32)GteReadData(GTE_MAC0) <= 0) {
        return TERRAIN_TRIANGLE_DONE;
    }
    cue = GteReadData(GTE_IR0);
    if (cue > TERRAIN_MAX_CUE) {
        cue = TERRAIN_MAX_CUE;
    }
    pEntry = &pOt[depth >> TERRAIN_DEPTH_SHIFT];
    next = *pEntry;
    (*pNumPrims)++;
    *(u32*)&pPoly->x0 = sxy[0];
    *(u32*)&pPoly->x1 = sxy[1];
    *(u32*)&pPoly->x2 = sxy[2];
    *(u16*)&pPoly->u2 = uv2;
    *(u32*)&pPoly->u0 = uv0 | (u32)pScratch->cluts[(cell >> 11) & 1][cue >> TERRAIN_CUE_SHIFT] << 16;
    *(u32*)&pPoly->u1 = uv1 | (u32)pScratch->texPages[(cell >> 8) & 7] << 16;
    *(u32*)pPoly = next | TERRAIN_TAG_LENGTH;
    *pEntry = PortLinkAddress(pPoly);
    *ppPacket = (u8*)(pPoly + 1);
    return TERRAIN_TRIANGLE_DONE;
}

void WorldMapEmitTerrainBlockPrims(u32* pSrc, u_long* pOt, POLY_FT3* pPrims) {
    const WorldMapTerrainScratch* pScratch = (const WorldMapTerrainScratch*)g_PortScratchpad;
    const SVECTOR* a;
    const SVECTOR* b;
    const SVECTOR* c;
    const SVECTOR* d;
    u8* pPacket = (u8*)pPrims;
    s32 numPrims = g_WorldMapTerrainPrimCount;
    TerrainResult result;
    TerrainUv uv;
    u32 cell;
    int row, column;

    for (row = 0; row < TERRAIN_CELLS; row++) {
        for (column = 0; column < TERRAIN_CELLS; column++) {
            cell = pSrc[row * TERRAIN_VERTICES + column];
            uv = CellUv(cell);
            if ((u32)numPrims >= TERRAIN_PRIM_LIMIT) {
                g_WorldMapTerrainPrimCount = numPrims;
                return;
            }
            a = &pScratch->vertices[row][column];
            b = &pScratch->vertices[row][column + 1];
            c = &pScratch->vertices[row + 1][column];
            d = &pScratch->vertices[row + 1][column + 1];
            // bit 15 picks the diagonal: a b c and b d c, or a d c and b d a
            if (cell & TERRAIN_CELL_DIAGONAL) {
                result = EmitTriangle(cell, a, d, c, uv.a, uv.d, uv.c, pOt, &pPacket, &numPrims);
            } else {
                result = EmitTriangle(cell, a, b, c, uv.a, uv.b, uv.c, pOt, &pPacket, &numPrims);
            }
            if (result == TERRAIN_TRIANGLE_ERROR) {
                continue;
            }
            if (cell & TERRAIN_CELL_DIAGONAL) {
                EmitTriangle(cell, b, d, a, uv.b, uv.d, uv.a, pOt, &pPacket, &numPrims);
            } else {
                EmitTriangle(cell, b, d, c, uv.b, uv.d, uv.c, pOt, &pPacket, &numPrims);
            }
        }
    }
    g_WorldMapTerrainPrimCount = numPrims;
}
