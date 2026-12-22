#include "common.h"
#include "system/memory.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"

#define WORLD_MAP_GRID_CELL_COUNT 81
#define WORLD_MAP_GRID_WIDTH 9
#define WORLD_MAP_TILE_SECTOR_SIZE 0x710
#define WORLD_MAP_COORD_WRAP 0x800000
#define WORLD_MAP_SLOT_WRAP_Z_LOW 1
#define WORLD_MAP_SLOT_WRAP_Z_HIGH 2
#define WORLD_MAP_SLOT_WRAP_X_LOW 4
#define WORLD_MAP_SLOT_WRAP_X_HIGH 8

// Distance of the four view-space corners from a plane through the eye.
#define WORLD_MAP_PLANE_DISTANCES(plane, axis)                                                  \
    d0 = (pView[0].axis * plane.axis + pView[0].vz * plane.vz) >> 12; \
    d1 = (pView[1].axis * plane.axis + pView[1].vz * plane.vz) >> 12; \
    d2 = (pView[2].axis * plane.axis + pView[2].vz * plane.vz) >> 12; \
    d3 = (pView[3].axis * plane.axis + pView[3].vz * plane.vz) >> 12

#define WORLD_MAP_COUNT_OUTSIDE_EDGES(n) \
    n = 0;                               \
    if (d0 < 0 && d1 < 0) n++;           \
    if (d1 < 0 && d3 < 0) n++;           \
    if (d3 < 0 && d2 < 0) n++;           \
    if (d2 < 0 && d0 < 0) n++

extern VECTOR g_WorldMapClipPlaneAxisY;
extern VECTOR g_WorldMapClipPlaneAxisX;
extern VECTOR g_WorldMapClipPlaneDirXNeg;
extern VECTOR g_WorldMapClipPlaneDirXPos;
extern VECTOR g_WorldMapClipPlaneDirYNeg;
extern VECTOR g_WorldMapClipPlaneDirYPos;
extern VECTOR g_WorldMapClipPlaneYZ1;
extern VECTOR g_WorldMapClipPlaneXZ0;
extern VECTOR g_WorldMapClipPlaneXZ1;
extern VECTOR g_WorldMapClipPlaneYZ0;

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapMisc16Struct; // Size: 0xC

extern u16 g_WorldMapSlotUpdateFlags;
// the tile column (vx) and row (vz) of the grid's first cell; vz is also named
// g_WorldMapGridTileRowOrigin in the symbol map
extern SVECTOR g_WorldMapGridOrigin;

typedef struct {
    /* 0x0 */ s16 sin;
    /* 0x2 */ s16 pad2;
} WorldMapMisc16TblEntry; // Size: 0x4

typedef struct {
    /* 0x0 */ u32 vxy;
    /* 0x4 */ s16 vz;
    /* 0x6 */ u16 pad6;
} WorldMapMisc16Pkt; // Size: 0x8

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 pad2;
    /* 0x4 */ s16 y;
} WorldMapMisc16Rect; // Size: 0x6

typedef struct {
    /* 0x0 */ s16 grid[81];
} WorldMapMisc16Grid; // Size: 0xA2

extern WorldMapMisc16Grid g_WorldMapPrevGridTileIds;
extern WorldMapMisc16Grid g_WorldMapGridTileIds;
extern s32 g_WorldMapTileColumns;
extern s32 g_WorldMapTileRows;

extern WorldMapMisc16TblEntry D_800523F0[];
extern s32 g_WorldMapGridShadePhase;
extern s32 g_WorldMapGridAngle;

void WorldMapComputeClipPlaneVectors(void) {
    OuterProduct0(&g_WorldMapClipPlaneDirXNeg, &g_WorldMapClipPlaneAxisY, &g_WorldMapClipPlaneXZ0);
    OuterProduct0(&g_WorldMapClipPlaneAxisY, &g_WorldMapClipPlaneDirXPos, &g_WorldMapClipPlaneXZ1);
    OuterProduct0(&g_WorldMapClipPlaneDirYNeg, &g_WorldMapClipPlaneAxisX, &g_WorldMapClipPlaneYZ0);
    OuterProduct0(&g_WorldMapClipPlaneAxisX, &g_WorldMapClipPlaneDirYPos, &g_WorldMapClipPlaneYZ1);
}

void WorldMapUpdateSlotGridOrigin(WorldMapMisc16Struct* p) {
    s32 x;
    s32 z;

    x = p->x;
    z = p->z;
    g_WorldMapSlotUpdateFlags = 0;
    if (x < -WORLD_MAP_COORD_WRAP) {
        p->x = x + WORLD_MAP_COORD_WRAP;
        g_WorldMapSlotUpdateFlags = WORLD_MAP_SLOT_WRAP_X_LOW;
    } else if (x > WORLD_MAP_COORD_WRAP) {
        p->x = x - WORLD_MAP_COORD_WRAP;
        g_WorldMapSlotUpdateFlags = WORLD_MAP_SLOT_WRAP_X_HIGH;
    }
    if (z < -WORLD_MAP_COORD_WRAP) {
        p->z += WORLD_MAP_COORD_WRAP;
        g_WorldMapSlotUpdateFlags |= WORLD_MAP_SLOT_WRAP_Z_LOW;
    } else if (z > WORLD_MAP_COORD_WRAP) {
        p->z -= WORLD_MAP_COORD_WRAP;
        g_WorldMapSlotUpdateFlags |= WORLD_MAP_SLOT_WRAP_Z_HIGH;
    }
    g_WorldMapGridOrigin.vx = (p->x >> 23) + 2;
    g_WorldMapGridOrigin.vz = (p->z >> 23) + 2;
}
void WorldMapBuildTileIdGrid(WorldMapMisc16Struct* p) {
    s32 col;
    s32 row;
    s32 w;
    s32 h;
    s32 colBase;
    s32 rowOff;
    s32 i;
    s32 j;
    s16* pGrid;

    w = g_WorldMapTileColumns;
    h = g_WorldMapTileRows;
    col = (p->x >> 12) / 8 - ((g_WorldMapGridOrigin.vx + 2) << 8);
    row = (p->z >> 12) / 8 - ((g_WorldMapGridOrigin.vz + 2) << 8);
    if (col < 0) {
        col += w << 8;
    } else if ((w << 8) < col) {
        col -= w << 8;
    }
    if (row < 0) {
        row += h << 8;
    } else if ((h << 8) < row) {
        row -= h << 8;
    }
    col >>= 8;
    row >>= 8;
    g_WorldMapPrevGridTileIds = g_WorldMapGridTileIds;
    colBase = col;
    pGrid = g_WorldMapGridTileIds.grid;
    for (i = WORLD_MAP_GRID_WIDTH - 1; i != -1; i--) {
        if (!(row < h)) {
            row = 0;
        }
        col = colBase;
        rowOff = row * w;
        for (j = WORLD_MAP_GRID_WIDTH - 1; j != -1; j--) {
            if (col >= w) {
                col = 0;
            }
            *pGrid++ = rowOff + col;
            col++;
        }
        row++;
    }
}


typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad6;
} WorldMapMisc16Point; // Size: 0x8

typedef struct {
    /* 0x0 */ u32 unk0;
    /* 0x4 */ u32 unk4;
} WorldMapMisc16Tex; // Size: 0x8

typedef struct {
    /* 0x0 */ s16 corner[4];
} WorldMapMisc16Clip; // Size: 0x8

typedef struct {
    /* 0x0 */ WorldMapMisc16Tex entry[25];
} WorldMapMisc16TileMask; // Size: 0xC8

extern WorldMapMisc16Clip D_8009D650[];
extern s16 g_WorldMapGridCellClipResult[];
extern WorldMapMisc16TileMask D_8009B7A8[];
extern MATRIX g_WorldMapGridMatrix;
extern MATRIX g_WorldMapViewMatrix;
extern s32 func_800987AC(WorldMapMisc16Point* p0, WorldMapMisc16Point* p1, WorldMapMisc16Point* p2, WorldMapMisc16Point* p3);

// the scratchpad while the grid cells are clipped
typedef struct {
    /* 0x000 */ u8 unk0[0x40];
    /* 0x040 */ VECTOR origin;
    /* 0x050 */ u8 unk50[0x50];
    /* 0x0A0 */ SVECTOR point[9]; // a cell's corners (0-3), edge midpoints and centre (4-8)
    /* 0x0E8 */ u8 unkE8[8];
    /* 0x0F0 */ MATRIX grid;
    /* 0x110 */ MATRIX composed;
} WorldMapClipScratch;

#define WORLD_MAP_CLIP_POINT(n) ((WorldMapMisc16Point*)&pScratch->point[n])

// PARKED at 92.73% (objdiff), 1056 bytes / 264 insns vs retail 1036 / 259, XenoWorldMap. New shape:
// a typed scratchpad (VECTOR origin, SVECTOR point[9], chained vy = 0) gives retail's address
// derivations and store order, replacing the raw-offset body (89.71%, 1040). Residual: retail keeps
// pClip in s5 and spills the addresses of points 4 and 5 (0x38/0x40 sp); here the point 5 address
// takes a saved register and pClip is spilled, which costs the 5 extra instructions, and the saved
// registers rotate. Tried: pClip++ at end/after the store, index k, row * 5 + col, s32 nClip, pTex
// set later.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_800983A0);
#else
void func_800983A0(WorldMapMisc16Struct* p) {
    WorldMapClipScratch* pScratch;
    WorldMapMisc16Tex* pTex;
    WorldMapMisc16Tex* pMaskEntry;
    s16* pClip;
    s16 nClip;
    s32 nPack;
    s32 row;
    s32 col;

    pScratch = (WorldMapClipScratch*)0x1F800000;
    pScratch->grid = g_WorldMapGridMatrix;
    CompMatrix(&g_WorldMapViewMatrix, &pScratch->grid, &pScratch->composed);
    SetRotMatrix(&pScratch->composed);
    SetTransMatrix(&pScratch->composed);

    pClip = g_WorldMapGridCellClipResult;
    pTex = (WorldMapMisc16Tex*)D_8009D650;

    pScratch->origin.vx = -((p->x >> 12) & 0x7FF) - 0x1000;
    pScratch->origin.vz = -((p->z >> 12) & 0x7FF) - 0x1000;
    pScratch->point[0].vy = pScratch->point[1].vy = pScratch->point[2].vy = pScratch->point[3].vy =
        pScratch->point[4].vy = pScratch->point[5].vy = pScratch->point[6].vy = pScratch->point[7].vy =
            pScratch->point[8].vy = 0;
    pScratch->point[0].vz = -pScratch->origin.vz;

    for (row = 0; row < 5; row++) {
        pScratch->point[0].vx = pScratch->origin.vx;
        for (col = 0; col < 5; col++) {
            pScratch->point[1].vx = pScratch->point[0].vx + 0x800;
            pScratch->point[1].vz = pScratch->point[0].vz;
            pScratch->point[2].vx = pScratch->point[0].vx;
            pScratch->point[2].vz = pScratch->point[0].vz - 0x800;
            pScratch->point[3].vx = pScratch->point[0].vx + 0x800;
            pScratch->point[3].vz = pScratch->point[0].vz - 0x800;
            nClip = func_800987AC(WORLD_MAP_CLIP_POINT(0), WORLD_MAP_CLIP_POINT(1), WORLD_MAP_CLIP_POINT(2), WORLD_MAP_CLIP_POINT(3));
            *pClip++ = nClip;
            if (nClip == 0) {
                pScratch->point[4].vx = pScratch->point[0].vx + 0x400;
                pScratch->point[4].vz = pScratch->point[0].vz;
                pScratch->point[5].vx = pScratch->point[0].vx;
                pScratch->point[5].vz = pScratch->point[0].vz - 0x400;
                pScratch->point[6].vx = pScratch->point[1].vx;
                pScratch->point[6].vz = pScratch->point[5].vz;
                pScratch->point[7].vx = pScratch->point[4].vx;
                pScratch->point[7].vz = pScratch->point[2].vz;
                pScratch->point[8].vx = pScratch->point[4].vx;
                pScratch->point[8].vz = pScratch->point[5].vz;
                nClip = func_800987AC(WORLD_MAP_CLIP_POINT(0), WORLD_MAP_CLIP_POINT(4), WORLD_MAP_CLIP_POINT(5), WORLD_MAP_CLIP_POINT(8));
                nPack = nClip & 0xFFFF;
                nClip = func_800987AC(WORLD_MAP_CLIP_POINT(4), WORLD_MAP_CLIP_POINT(1), WORLD_MAP_CLIP_POINT(8), WORLD_MAP_CLIP_POINT(6));
                nPack |= nClip << 16;
                pTex->unk0 = nPack;
                nClip = func_800987AC(WORLD_MAP_CLIP_POINT(5), WORLD_MAP_CLIP_POINT(8), WORLD_MAP_CLIP_POINT(2), WORLD_MAP_CLIP_POINT(7));
                nPack = nClip & 0xFFFF;
                nClip = func_800987AC(WORLD_MAP_CLIP_POINT(8), WORLD_MAP_CLIP_POINT(6), WORLD_MAP_CLIP_POINT(7), WORLD_MAP_CLIP_POINT(3));
                nPack |= nClip << 16;
            } else {
                nPack = nClip & 0xFFFF;
                nPack |= nPack << 16;
                pTex->unk0 = nPack;
            }
            pTex->unk4 = nPack;
            pTex++;
            pScratch->point[0].vx += 0x800;
        }
        pScratch->point[0].vz -= 0x800;
    }

    col = (((p->x >> 12) & 0x7FF) < 0x400) ^ 1;
    if (((p->z >> 12) & 0x7FF) >= 0x400) {
        col |= 2;
    }
    pMaskEntry = D_8009B7A8[col].entry;
    pTex = D_8009D650;
    for (row = 0; row < 25; row++) {
        pTex->unk0 |= pMaskEntry->unk0;
        pTex->unk4 |= pMaskEntry->unk4;
        pMaskEntry++;
        pTex++;
    }
}
#endif
















// Frustum test of the quad p0..p3 against the four side planes of the view: -1 when
// one plane has all four edges outside, 1 when no edge is outside any plane, else 0.
s32 func_800987AC(WorldMapMisc16Point* p0, WorldMapMisc16Point* p1, WorldMapMisc16Point* p2,
                  WorldMapMisc16Point* p3) {
    s32 d0;
    s32 d1;
    s32 d2;
    s32 d3;
    s16 nXZ0;
    s16 nXZ1;
    s16 nYZ0;
    s16 nYZ1;
    VECTOR* pView;

    pView = (VECTOR*)0x1F800000;
    gte_ldv0(p0);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pView[0]);
    gte_ldv0(p1);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pView[1]);
    gte_ldv0(p2);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pView[2]);
    gte_ldv0(p3);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pView[3]);

    WORLD_MAP_PLANE_DISTANCES(g_WorldMapClipPlaneXZ0, vx);
    WORLD_MAP_COUNT_OUTSIDE_EDGES(nXZ0);
    if (nXZ0 == 4) {
        goto outside;
    }
    WORLD_MAP_PLANE_DISTANCES(g_WorldMapClipPlaneXZ1, vx);
    WORLD_MAP_COUNT_OUTSIDE_EDGES(nXZ1);
    if (nXZ1 == 4) {
        goto outside;
    }
    WORLD_MAP_PLANE_DISTANCES(g_WorldMapClipPlaneYZ0, vy);
    WORLD_MAP_COUNT_OUTSIDE_EDGES(nYZ0);
    if (nYZ0 == 4) {
        goto outside;
    }
    WORLD_MAP_PLANE_DISTANCES(g_WorldMapClipPlaneYZ1, vy);
    WORLD_MAP_COUNT_OUTSIDE_EDGES(nYZ1);
    if (nYZ1 == 4) {
    outside:
        return -1;
    }
    return (s16)(nXZ1 | nXZ0 | nYZ0 | nYZ1) == 0;
}
extern s32 g_WorldMapGridImageFileIndex;
extern s32 g_WorldMapGridColumnImageFileIndex;
extern s16 g_WorldMapGridCornerTileIndices[];
extern u8* g_WorldMapTileCellPointers[];
extern u32 ArchiveGetDebugTable(void);
extern s32 ArchiveDecodeSector(s32 entryIndex);
extern u8* ArchiveGetFilePath(s32 entryIndex);
extern s32 WorldMapAddCdRequest(s32 x, s32 y, s32 z);
extern s32 WorldMapAddFileLoadRequest(s32 x, s32 y, s32 z, s32 w);
extern s32 WorldMapSubmitCdRequests(void);
extern s32 WorldMapSubmitFileLoads(void);

// Frees the tile images that left the grid, then queues loads for the cells that entered it,
// from the CD or from files.
// PARKED at 97.75% (objdiff), 1644 bytes / 411 insns = retail's size, XenoWorldMap, 130 differing
// rows in three groups: (1) the load nests' walk index sits in v0 where retail has s0; (2) the
// CD-path corner loop (goto + index here) is a pointer walk of cornerIndices in retail, with the
// tileIds base still re-formed through at; (3) the file-path corner loop (for) is strength-reduced
// here but indexed in retail. Ruled out: for/goto/while/pointer mixes of the two corner loops,
// split idx locals, unsigned/short idx, idx set in the for-init, up-counting loops, a do-while
// barrier, other presets.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_80098CC0);
#else
void func_80098CC0(void) {
    s32 cell;
    u8* pSector;
    u8* pPath;
    s32 i;
    s32 j;
    s32 k;
    s32 idx;
    s32 id;
    s32 loaded;
    s32 hasImage;
    s32 hasSector;
    u32 first;
    u32 second;

    for (i = 0; i < WORLD_MAP_GRID_CELL_COUNT; i++) {
        id = g_WorldMapPrevGridTileIds.grid[i];
        if (g_WorldMapTileCellPointers[id] != NULL) {
            for (j = 0; j < WORLD_MAP_GRID_CELL_COUNT; j++) {
                if (g_WorldMapGridTileIds.grid[j] == id) {
                    break;
                }
            }
            if (j == WORLD_MAP_GRID_CELL_COUNT) {
                HeapFree(g_WorldMapTileCellPointers[id]);
                g_WorldMapTileCellPointers[id] = NULL;
            }
        }
    }

    first = ArchiveGetDebugTable();
    second = ArchiveGetDebugTable();
    loaded = 0;
    if ((first == 0) | (second == 0xFFFFFFFF)) {
        pSector = (u8*)ArchiveDecodeSector(g_WorldMapGridImageFileIndex);
        idx = 1;
        for (j = 1; j != -1; j--) {
            for (cell = 6; cell != -1; cell--) {
                id = g_WorldMapGridTileIds.grid[idx];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddCdRequest((s32)(pSector + id), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                    loaded |= 2;
                }
                idx++;
            }
            idx = 0x49;
        }
        pSector = (u8*)ArchiveDecodeSector(g_WorldMapGridColumnImageFileIndex);
        idx = 9;
        for (j = 1; j != -1; j--) {
            for (cell = 6; cell != -1; cell--) {
                id = g_WorldMapGridTileIds.grid[idx];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddCdRequest((s32)(pSector + ((id % g_WorldMapTileColumns) * g_WorldMapTileRows + id / g_WorldMapTileColumns)), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                    loaded |= 1;
                }
                idx += WORLD_MAP_GRID_WIDTH;
            }
            idx = 0x11;
        }
        hasImage = loaded & 2;
        hasSector = loaded & 1;
        k = 0;
        if (k < 4) {
        cdCorner:
            id = g_WorldMapGridTileIds.grid[g_WorldMapGridCornerTileIndices[k]];
            if (g_WorldMapTileCellPointers[id] == NULL) {
                g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                if (hasImage) {
                    pSector = (u8*)ArchiveDecodeSector(g_WorldMapGridImageFileIndex);
                    WorldMapAddCdRequest((s32)(pSector + id), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                } else if (hasSector) {
                    pSector = (u8*)ArchiveDecodeSector(g_WorldMapGridColumnImageFileIndex);
                    WorldMapAddCdRequest((s32)(pSector + ((id % g_WorldMapTileColumns) * g_WorldMapTileRows + id / g_WorldMapTileColumns)), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                }
            }
            k++;
            if (k < 4) {
                goto cdCorner;
            }
        }
        WorldMapAddCdRequest(0, 0, 0);
        WorldMapSubmitCdRequests();
    } else {
        pPath = ArchiveGetFilePath(g_WorldMapGridImageFileIndex);
        idx = 1;
        for (j = 1; j != -1; j--) {
            for (cell = 6; cell != -1; cell--) {
                id = g_WorldMapGridTileIds.grid[idx];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddFileLoadRequest((s32)pPath, id << 11, WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                    loaded |= 2;
                }
                idx++;
            }
            idx = 0x49;
        }
        pPath = ArchiveGetFilePath(g_WorldMapGridColumnImageFileIndex);
        idx = 9;
        for (j = 1; j != -1; j--) {
            for (cell = 6; cell != -1; cell--) {
                id = g_WorldMapGridTileIds.grid[idx];
                if (g_WorldMapTileCellPointers[id] == NULL) {
                    g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                    WorldMapAddFileLoadRequest((s32)pPath, ((id % g_WorldMapTileColumns) << 11) * g_WorldMapTileRows + ((id / g_WorldMapTileColumns) << 11), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                    loaded |= 1;
                }
                idx += WORLD_MAP_GRID_WIDTH;
            }
            idx = 0x11;
        }
        hasImage = loaded & 2;
        hasSector = loaded & 1;
        for (k = 0; k < 4; k++) {
            id = g_WorldMapGridTileIds.grid[g_WorldMapGridCornerTileIndices[k]];
            if (g_WorldMapTileCellPointers[id] == NULL) {
                g_WorldMapTileCellPointers[id] = HeapAlloc(WORLD_MAP_TILE_SECTOR_SIZE, 0);
                if (hasImage) {
                    pPath = ArchiveGetFilePath(g_WorldMapGridImageFileIndex);
                    WorldMapAddFileLoadRequest((s32)pPath, id << 11, WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                } else if (hasSector) {
                    pPath = ArchiveGetFilePath(g_WorldMapGridColumnImageFileIndex);
                    WorldMapAddFileLoadRequest((s32)pPath, ((id % g_WorldMapTileColumns) << 11) * g_WorldMapTileRows + ((id / g_WorldMapTileColumns) << 11), WORLD_MAP_TILE_SECTOR_SIZE, (s32)g_WorldMapTileCellPointers[id]);
                }
            }
        }
        WorldMapAddFileLoadRequest(0, 0, 0, 0);
        WorldMapSubmitFileLoads();
    }
}
#endif












extern u16 g_WorldMapTileClutIds[];
extern u16 g_WorldMapTpageIds[];
extern s32 D_8009D7DC;
extern void func_80099708(u32* pSrc, u8* p1, u8* p2, WorldMapMisc16Rect* pRect);
extern void func_8009980C(u32* pSrc, u8* p1, u8* p2);

// the scratchpad while the ground grid is drawn
typedef struct {
    /* 0x000 */ u8 unk0[0x288];
    /* 0x288 */ u16 clut[0x40];
    /* 0x308 */ u16 tpage[8];
    /* 0x318 */ VECTOR origin;
    /* 0x328 */ SVECTOR corner[4]; // cell corners, x and z only
    /* 0x348 */ u8 unk348[8];
    /* 0x350 */ MATRIX grid;
    /* 0x370 */ MATRIX composed;
} WorldMapGridScratch;

// Draws the 5x5 cells of ground around the camera: each unclipped cell is four tile quadrants, and
// a quadrant is skipped when its corner is clipped.
void func_8009932C(u8* p0, u8* p1, WorldMapMisc16Struct* p) {
    WorldMapGridScratch* pScratch;
    s32 i;
    s32 row;
    s32 k;
    s16 clip;
    u8* pImg;

    pScratch = (WorldMapGridScratch*)0x1F800000;
    for (i = 0; i < 0x40; i++) {
        pScratch->clut[i] = g_WorldMapTileClutIds[i];
    }
    for (i = 0; i < 7; i++) {
        pScratch->tpage[i] = g_WorldMapTpageIds[i];
    }
    pScratch->grid = g_WorldMapGridMatrix;
    CompMatrix(&g_WorldMapViewMatrix, &pScratch->grid, &pScratch->composed);
    SetRotMatrix(&pScratch->composed);
    SetTransMatrix(&pScratch->composed);
    pScratch->origin.vx = -((p->x >> 12) & 0x7FF) - 0x1000;
    pScratch->origin.vz = -((p->z >> 12) & 0x7FF) - 0x1000;
    D_8009D7DC = 0;
    pScratch->corner[0].vz = -pScratch->origin.vz;
    k = 0;
    for (row = 0; row < 5; row++) {
        pScratch->corner[0].vx = pScratch->origin.vx;
        for (i = 0; i < 5; i++, k++) {
            if (g_WorldMapGridCellClipResult[k] != -1) {
                pImg = g_WorldMapTileCellPointers[g_WorldMapGridTileIds.grid[(row + g_WorldMapGridOrigin.vz) * WORLD_MAP_GRID_WIDTH + i + g_WorldMapGridOrigin.vx]];
                pScratch->corner[3].vx = pScratch->corner[1].vx = pScratch->corner[0].vx + 0x400;
                pScratch->corner[1].vz = pScratch->corner[0].vz;
                pScratch->corner[2].vx = pScratch->corner[0].vx;
                pScratch->corner[3].vz = pScratch->corner[2].vz = pScratch->corner[0].vz - 0x400;
                clip = D_8009D650[k].corner[0] | D_8009D650[k].corner[1] | D_8009D650[k].corner[2] | D_8009D650[k].corner[3];
                if (clip != -1) {
                    func_80099708((u32*)pImg, p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[0]);
                    func_80099708((u32*)(pImg + 0x144), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[1]);
                    func_80099708((u32*)(pImg + 0x288), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[2]);
                    func_80099708((u32*)(pImg + 0x3CC), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[3]);
                } else {
                    if (D_8009D650[k].corner[0] != clip) {
                        func_80099708((u32*)pImg, p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[0]);
                    }
                    if (D_8009D650[k].corner[1] != clip) {
                        func_80099708((u32*)(pImg + 0x144), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[1]);
                    }
                    if (D_8009D650[k].corner[2] != clip) {
                        func_80099708((u32*)(pImg + 0x288), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[2]);
                    }
                    if (D_8009D650[k].corner[3] != clip) {
                        func_80099708((u32*)(pImg + 0x3CC), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)&pScratch->corner[3]);
                    }
                }
            }
            pScratch->corner[0].vx += 0x800;
        }
        pScratch->corner[0].vz -= 0x800;
    }
}

















// PARKED at 99.60% (objdiff), 260 bytes = retail's size, XenoWorldMap. Residual, 3 lines: retail
// increments xCur, pPkt, p in that order ('addiu a3 / addiu t0 / addiu t3'), this body pPkt, xCur,
// p (plus the reloc-only 'addiu t0,t0,%lo(D_1F800008)' = 'addiu t0,t0,8'). Writing 'xCur += 0x80'
// first in the source rotates the loop's four temps instead. The do-while is one macro-like block
// around the vertex write and advances; reusing v for the masked x is what puts it in v1 and the
// shade in v0. 5-minute permuter: only the same three lines.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_80099708);
#else
void func_80099708(u32* pSrc, u8* p1, u8* p2, WorldMapMisc16Rect* pRect) {
    WorldMapMisc16Pkt* pPkt;
    WorldMapMisc16TblEntry* pTbl;
    u32* p;
    s32 x;
    s32 y;
    s32 xCur;
    s32 col;
    s32 iCol;
    s32 idx;
    s32 oi;
    s32 ii;
    s32 sinVal;
    s32 prod;
    u32 v;
    s32 c;
    s32 sc;
    s32 sum;

    pPkt = (WorldMapMisc16Pkt*)0x1F800000;
    p = pSrc;
    oi = 8;
    pTbl = D_800523F0;
    col = g_WorldMapGridShadePhase;
    x = pRect->x;
    y = pRect->y;
    for (; oi != -1; oi--) {
        xCur = x;
        iCol = pTbl[col & 0xFFF].sin * 2;
        idx = g_WorldMapGridAngle;
        for (ii = 8; ii != -1; ii--) {
            v = *p;
            if (v & 0x1000) {
                sinVal = pTbl[idx & 0xFFF].sin;
                prod = sinVal * iCol;
                sc = (s8)v << 3;
                sum = (prod >> 20) + sc;
                c = sum << 16;
            } else {
                c = (s8)v << 19;
            }
            do {
                v = xCur & 0xFFFF;
                pPkt->vxy = c | v;
                pPkt->vz = y;
                pPkt++;
                xCur += 0x80;
                p++;
            } while (0);
            idx += 0x200;
        }
        y -= 0x80;
        col += 0x200;
    }
    func_8009980C(pSrc, p1, p2);
}
#endif











INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_8009980C);
// Hand-written assembly, not C: it saves $s0/$s1 at 4($sp)/8($sp) of an 8-byte frame,
// the second of which is in the caller's frame.
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_80099BFC);
