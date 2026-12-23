#include "common.h"

// Same sentinel as include/main/game.h's WORLD_MAP_AREA_NONE (this unit does not include
// game.h); duplicated here so the name is used, not the literal.
#define WORLD_MAP_AREA_NONE (-1)

#include "system/memory.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

typedef struct {
    /* 0x0 */ s16 left;
    /* 0x2 */ s16 top;
    /* 0x4 */ s16 width;
    /* 0x6 */ s16 height;
    /* 0x8 */ s16 kind;
    /* 0xA */ s16 padA;
    /* 0xC */ u16 value;
    /* 0xE */ s16 mode;
} WorldMapRect; // Size: 0x10

extern int Vsync(int mode);
extern u32 ArchiveGetDebugTable(void);
extern s32 g_WorldMapLoadQueueTail;
extern s32 g_WorldMapLoadRecordCount;
extern WorldMapRect** g_WorldMapRects;
extern void* g_WorldMapAreaRect;
extern void WorldMapSortCdRequestsBySector(WorldMapCdRequest* pRecord);
extern void WorldMapSortFileLoadsByOffset(WorldMapLoadEntry* pRecord);
extern void WorldMapUpdateLoadQueue(void);
extern void WorldMapWrapPosition(void* p);
extern s32 WorldMapGetTileHalfIndex(void* p);
extern s16 WorldMapGetTileKindValue(s16 row, s16 col);

// Scratchpad probe at 0x1F800000: the near/far pair at 0x20/0x30 is projected
// in place and the winning one is copied down to 0x00. v.vx/v.vz is a scratch
// temp; 0x10 and 0x18 are the x- and z-references WorldMapProbeCellEdgeXFromReference and
// WorldMapProbeCellEdgeZFromReference measure from. The three stores of a projection must keep the
// temp first: writing the scaled field first lets gcc forward the temp and drop
// the reload of it that the original does.
typedef struct {
    /* 0x00 */ VECTOR v;      // the edge point the probe settled on
    /* 0x10 */ VECTOR target; // where the step aims (x and z only)
    /* 0x20 */ VECTOR near;   // cell-local offset of the position
    /* 0x30 */ VECTOR far;    // cell-local offset of the target
    /* 0x40 */ s32 clip[3];  // (z << 16) | x per corner, as NormalClip takes them
    /* 0x4C */ s32 pad4C;
    /* 0x50 */ s32 pad50[0x14];
    /* 0xA0 */ SVECTOR cell[2]; // cell index of the position, then of the target
} WorldMapProbe; // Size: 0xAC

s32 WorldMapSelectAreaAtPosition(VECTOR* p, s32 index) {
    WorldMapRect* pRect;
    u16 x;
    u16 z;

    x = (u32)p->vx >> 12;
    pRect = g_WorldMapRects[index];
    z = (u32)p->vz >> 12;
    while (pRect->kind != -1) {
        if ((x >= pRect->left) & (x <= pRect->left + pRect->width) & (z >= pRect->top) &
            (z <= pRect->top + pRect->height)) {
            if (pRect->mode == 4) {
                g_WorldMapAreaRect = (void*)-1;
                g_WorldMapAreaId = WORLD_MAP_AREA_NONE;
                g_WorldMapMode4AreaId = pRect->value;
            } else {
                g_WorldMapAreaRect = pRect;
                g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
                g_WorldMapAreaId = pRect->value;
            }
            return 1;
        }
        pRect++;
    }
    g_WorldMapAreaRect = (void*)-1;
    g_WorldMapAreaId = WORLD_MAP_AREA_NONE;
    g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
    return 0;
}

s32 WorldMapFindAreaOfModeAtPosition(VECTOR* p, s32 index, s32 mode) {
    WorldMapRect* pRect;
    u16 x;
    u16 z;

    x = (u32)p->vx >> 12;
    pRect = g_WorldMapRects[index];
    z = (u32)p->vz >> 12;
    while (pRect->kind != -1) {
        if ((x >= pRect->left) & (x <= pRect->left + pRect->width) & (z >= pRect->top) &
            (z <= pRect->top + pRect->height)) {
            if (pRect->mode == mode) {
                g_WorldMapAreaRect = pRect;
                return 1;
            }
        }
        pRect++;
    }
    return 0;
}

void WorldMapNop(void) {
}

s32 WorldMapProbeCellEdgeXFromReference(VECTOR* pPos, VECTOR* pAim, WorldMapProbe* pProbe, s16 kind) {
    VECTOR* pNear;
    VECTOR* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->vz << 12) / pAim->vx;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pProbe->target.vx & 0xFFF80000) - pPos->vx;
    pProbe->v.vx = edge;
    pNear->vx = edge - 1;
    pFar->vx = pProbe->v.vx;
    pNear->vz = ((scale * pNear->vx) >> 12) + pPos->vz;
    pFar->vz = ((scale * pFar->vx) >> 12) + pPos->vz;
    pNear->vx += pPos->vx;
    pFar->vx += pPos->vx;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 3 : 0;
}

s32 WorldMapProbeCellEdgeXFromPosition(VECTOR* pPos, VECTOR* pAim, WorldMapProbe* pProbe, s16 kind) {
    VECTOR* pNear;
    VECTOR* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->vz << 12) / pAim->vx;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pPos->vx & 0xFFF80000) - pPos->vx;
    pProbe->v.vx = edge;
    pNear->vx = edge;
    pFar->vx = pProbe->v.vx - 1;
    pNear->vz = ((scale * pNear->vx) >> 12) + pPos->vz;
    pFar->vz = ((scale * pFar->vx) >> 12) + pPos->vz;
    pNear->vx += pPos->vx;
    pFar->vx += pPos->vx;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 3 : 0;
}

s32 WorldMapProbeCellEdgeZFromReference(VECTOR* pPos, VECTOR* pAim, WorldMapProbe* pProbe, s16 kind) {
    VECTOR* pNear;
    VECTOR* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->vx << 12) / pAim->vz;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pProbe->target.vz & 0xFFF80000) - pPos->vz;
    pProbe->v.vz = edge;
    pNear->vz = edge - 1;
    pFar->vz = pProbe->v.vz;
    pNear->vx = ((scale * pNear->vz) >> 12) + pPos->vx;
    pFar->vx = ((scale * pFar->vz) >> 12) + pPos->vx;
    pNear->vz += pPos->vz;
    pFar->vz += pPos->vz;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 2 : 0;
}

s32 WorldMapProbeCellEdgeZFromPosition(VECTOR* pPos, VECTOR* pAim, WorldMapProbe* pProbe, s16 kind) {
    VECTOR* pNear;
    VECTOR* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->vx << 12) / pAim->vz;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pPos->vz & 0xFFF80000) - pPos->vz;
    pProbe->v.vz = edge;
    pNear->vz = edge;
    pFar->vz = pProbe->v.vz - 1;
    pNear->vx = ((scale * pNear->vz) >> 12) + pPos->vx;
    pFar->vx = ((scale * pFar->vz) >> 12) + pPos->vx;
    pNear->vz += pPos->vz;
    pFar->vz += pPos->vz;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 2 : 0;
}

// One bit per axis saying which way the target position lies from the position
// the step is resolved at; the two-axis combinations are the cell corners.
#define WORLD_MAP_EDGE_X_POS 0x1
#define WORLD_MAP_EDGE_X_NEG 0x2
#define WORLD_MAP_EDGE_Z_POS 0x4
#define WORLD_MAP_EDGE_Z_NEG 0x8

// A cell is WORLD_MAP_CELL_SIZE sub-units square: a position is rounded down to
// its cell with WORLD_MAP_CELL_MASK and shifted right by WORLD_MAP_CELL_SHIFT
// for the cell index.
#define WORLD_MAP_CELL_SIZE 0x80000
#define WORLD_MAP_CELL_MASK 0xFFF80000
#define WORLD_MAP_CELL_SHIFT 19

// The cells are compared through the scratchpad members they were just stored to.
s32 WorldMapFindBlockedCellEdge(VECTOR* pPos, VECTOR* pDir, s32 scale, s16 kind) {
    WorldMapProbe* pProbe = (WorldMapProbe*)0x1F800000;
    s32 state = 0;
    s32 edges = 0;
    s32 nClip;

    pProbe->target.vx = pPos->vx + ((pDir->vx * scale) >> 12);
    pProbe->target.vz = pPos->vz + ((pDir->vz * scale) >> 12);
pProbe->cell[0].vx = pPos->vx >> WORLD_MAP_CELL_SHIFT;
pProbe->cell[0].vz = pPos->vz >> WORLD_MAP_CELL_SHIFT;
pProbe->cell[1].vx = pProbe->target.vx >> WORLD_MAP_CELL_SHIFT;
pProbe->cell[1].vz = pProbe->target.vz >> WORLD_MAP_CELL_SHIFT;
if (pProbe->cell[1].vx < pProbe->cell[0].vx) { edges = WORLD_MAP_EDGE_X_NEG; } else if (pProbe->cell[0].vx < pProbe->cell[1].vx) { edges = WORLD_MAP_EDGE_X_POS; }
    if (pProbe->cell[0].vz > pProbe->cell[1].vz) {
        edges |= WORLD_MAP_EDGE_Z_NEG;
    } else if (pProbe->cell[1].vz > pProbe->cell[0].vz) {
        edges |= WORLD_MAP_EDGE_Z_POS;
    }
    switch (edges) {
    case 0:
        break;
    case WORLD_MAP_EDGE_X_POS:
        state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
        break;
    case WORLD_MAP_EDGE_X_NEG:
        state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
        break;
    case WORLD_MAP_EDGE_Z_POS:
        state = WorldMapProbeCellEdgeZFromReference(pPos, pDir, pProbe, kind);
        break;
    case WORLD_MAP_EDGE_Z_NEG:
        state = WorldMapProbeCellEdgeZFromPosition(pPos, pDir, pProbe, kind);
        break;
    case WORLD_MAP_EDGE_X_POS | WORLD_MAP_EDGE_Z_POS:
        pProbe->v.vx = (pPos->vx & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->v.vz = (pPos->vz & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->near.vx = (pPos->vx - pProbe->v.vx) >> 12;
        pProbe->near.vz = (pPos->vz - pProbe->v.vz) >> 12;
        pProbe->far.vx = (pProbe->target.vx - pProbe->v.vx) >> 12;
        pProbe->far.vz = (pProbe->target.vz - pProbe->v.vz) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.vz << 16) | (pProbe->near.vx & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.vz << 16) | (pProbe->far.vx & 0xFFFF);
        nClip = NormalClip(pProbe->clip[0], pProbe->clip[1], pProbe->clip[2]);
        if (nClip < 0) {
            state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeZFromReference(pPos, pDir, pProbe, kind);
        } else if (nClip > 0) {
            state = WorldMapProbeCellEdgeZFromReference(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
        } else {
            state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
        }
        break;
    case WORLD_MAP_EDGE_X_NEG | WORLD_MAP_EDGE_Z_POS:
        pProbe->v.vx = pPos->vx & WORLD_MAP_CELL_MASK;
        pProbe->v.vz = (pPos->vz & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->near.vx = (pPos->vx - pProbe->v.vx) >> 12;
        pProbe->near.vz = (pPos->vz - pProbe->v.vz) >> 12;
        pProbe->far.vx = (pProbe->target.vx - pProbe->v.vx) >> 12;
        pProbe->far.vz = (pProbe->target.vz - pProbe->v.vz) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.vz << 16) | (pProbe->near.vx & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.vz << 16) | (pProbe->far.vx & 0xFFFF);
        nClip = NormalClip(pProbe->clip[0], pProbe->clip[1], pProbe->clip[2]);
        if (nClip > 0) {
            state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeZFromReference(pPos, pDir, pProbe, kind);
        } else if (nClip < 0) {
            state = WorldMapProbeCellEdgeZFromReference(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
        } else {
            state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
        }
        break;
    case WORLD_MAP_EDGE_X_POS | WORLD_MAP_EDGE_Z_NEG:
        pProbe->v.vx = (pPos->vx & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->v.vz = pPos->vz & WORLD_MAP_CELL_MASK;
        pProbe->near.vx = (pPos->vx - pProbe->v.vx) >> 12;
        pProbe->near.vz = (pPos->vz - pProbe->v.vz) >> 12;
        pProbe->far.vx = (pProbe->target.vx - pProbe->v.vx) >> 12;
        pProbe->far.vz = (pProbe->target.vz - pProbe->v.vz) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.vz << 16) | (pProbe->near.vx & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.vz << 16) | (pProbe->far.vx & 0xFFFF);
        nClip = NormalClip(pProbe->clip[0], pProbe->clip[1], pProbe->clip[2]);
        if (nClip > 0) {
            state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeZFromPosition(pPos, pDir, pProbe, kind);
        } else if (nClip < 0) {
            state = WorldMapProbeCellEdgeZFromPosition(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
        } else {
            state = WorldMapProbeCellEdgeXFromReference(pPos, pDir, pProbe, kind);
        }
        break;
    case WORLD_MAP_EDGE_X_NEG | WORLD_MAP_EDGE_Z_NEG:
        pProbe->v.vx = pPos->vx & WORLD_MAP_CELL_MASK;
        pProbe->v.vz = pPos->vz & WORLD_MAP_CELL_MASK;
        pProbe->near.vx = (pPos->vx - pProbe->v.vx) >> 12;
        pProbe->near.vz = (pPos->vz - pProbe->v.vz) >> 12;
        pProbe->far.vx = (pProbe->target.vx - pProbe->v.vx) >> 12;
        pProbe->far.vz = (pProbe->target.vz - pProbe->v.vz) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.vz << 16) | (pProbe->near.vx & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.vz << 16) | (pProbe->far.vx & 0xFFFF);
        nClip = NormalClip(pProbe->clip[0], pProbe->clip[1], pProbe->clip[2]);
        if (nClip < 0) {
            state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeZFromPosition(pPos, pDir, pProbe, kind);
        } else if (nClip > 0) {
            state = WorldMapProbeCellEdgeZFromPosition(pPos, pDir, pProbe, kind);
            if (state != 0) {
                return state;
            }
            state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
        } else {
            state = WorldMapProbeCellEdgeXFromPosition(pPos, pDir, pProbe, kind);
        }
        break;
    }
    if (state != 0) {
        return state;
    }
    WorldMapWrapPosition(&pProbe->target);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(&pProbe->target)) != 0) {
        return 0;
    }
    pProbe->v = pProbe->target;
    return 1;
}









extern s32 WorldMapGetTileShapeAxisDirection(VECTOR* p0, VECTOR* p1, VECTOR* p2);
extern s32 WorldMapFindBlockedCellEdge(VECTOR* pPos, VECTOR* pDir, s32 scale, s16 kind);

s32 WorldMapResolveStepAgainstTerrain(void* p0, VECTOR* p1, VECTOR* p2, s32 mode, s16 kind) {
    s32 ret;
    s32 state = 0;
    s32 result;

    state = WorldMapFindBlockedCellEdge(p0, p1, mode, kind);
    switch (state) {
    case 0:
        ret = 1;
        break;
    case 1:
        result = WorldMapGetTileShapeAxisDirection((VECTOR*)0x1F800000, p1, p2);
        ret = 0;
        if (result == 0) {
            p2->vz = 0;
            p2->vy = 0;
            p2->vx = 0;
        }
        break;
    case 2:
        p2->vx = p1->vx < 0 ? -0x1000 : 0x1000;
        p2->vz = 0;
        p2->vy = 0;
        ret = 0;
        break;
    case 3:
        p2->vy = 0;
        p2->vx = 0;
        p2->vz = p1->vz < 0 ? -0x1000 : 0x1000;
        ret = 0;
        break;
    }
    return ret;
}

void WorldMapAlignDirectionToReference(VECTOR* p0, VECTOR* p1, VECTOR* p2) {
    s32 dot = p2->vx * p0->vx + p2->vz * p0->vz;

    if (dot < 0) {
        p1->vx = -p2->vx;
        p1->vz = -p2->vz;
    } else if (dot > 0) {
        p1->vx = p2->vx;
        p1->vz = p2->vz;
    } else {
        p1->vz = 0;
        p1->vx = 0;
    }
    p1->vy = 0;
}

void WorldMapAlignPerpendicularToReference(void* pOut, VECTOR* pDir, VECTOR* pResult) {
    s32 dot;
    s32 nx;

    *(s32*)0x1F800018 = 0;
    *(s32*)0x1F800010 = 0;
    *(s32*)0x1F800014 = -0x1000;
    OuterProduct12((VECTOR*)pOut, (VECTOR*)0x1F800010, (VECTOR*)0x1F800020);
    VectorNormal((VECTOR*)0x1F800020, (VECTOR*)0x1F800000);
    nx = ((VECTOR*)0x1F800000)->vx;
    dot = nx * pDir->vx + ((VECTOR*)0x1F800000)->vz * pDir->vz;
    if (dot < 0) {
        pResult->vx = -nx;
        pResult->vz = -((VECTOR*)0x1F800000)->vz;
    } else if (dot > 0) {
        pResult->vx = nx;
        pResult->vz = ((VECTOR*)0x1F800000)->vz;
    } else {
        pResult->vz = 0;
        pResult->vx = 0;
    }
    pResult->vy = 0;
}
// A step leaves the triangle it started in through one of the triangle's three
// edges, so the mesh carries a neighbour index per edge: -1 where the triangle
// has no neighbour on that side.
typedef struct {
    /* 0x0 */ s16 vert[3];
    /* 0x6 */ s16 next[3];
    /* 0xC */ u16 kind;
} WorldMapStepTriangle; // Size: 0xE

typedef struct {
    /* 0x0 */ u8 pad0[8];
    /* 0x8 */ WorldMapStepTriangle tris[1];
} WorldMapStepMesh; // Size: 0x16

// The walk keeps its working vectors in the scratchpad: one candidate direction
// per mesh edge, the position the step is resolved at, and the normal and the
// interpolated plane height of the triangle it is standing in.
typedef struct {
    /* 0x00 */ u8 pad0[0x30];
    /* 0x30 */ VECTOR dir[3]; // 0x30, 0x40, 0x50
    /* 0x60 */ VECTOR probe;
    /* 0x70 */ VECTOR normalA;
    /* 0x80 */ VECTOR normalB;
} WorldMapStepScratch; // Size: 0x90

#define WORLD_MAP_STEP_SCRATCH ((WorldMapStepScratch*)0x1F800000)

// How a step is resolved: against the terrain only, by searching the sprite
// sets under the new position, or by walking the mesh of the sprite set the
// step is already standing in (2 and 3 share the walk).
#define WORLD_MAP_STEP_TERRAIN 0
#define WORLD_MAP_STEP_SEARCH 1
#define WORLD_MAP_STEP_WALK_EDGE 2
#define WORLD_MAP_STEP_WALK 3

#define WORLD_MAP_STEP_NONE (-1)

// A triangle the step crosses into is adopted when the plane of its normal is
// within this many units of the height the step is being resolved at.
#define WORLD_MAP_STEP_HEIGHT_TOLERANCE 11

// WorldMapGetTriangleClipCode's clip code: inside the triangle, past edge 0/1/2, past the
// corner between two of them, or outside the mesh altogether.
#define WORLD_MAP_CLIP_INSIDE 0
#define WORLD_MAP_CLIP_EDGE01 3
#define WORLD_MAP_CLIP_EDGE02 5
#define WORLD_MAP_CLIP_EDGE12 6

extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern s32 WorldMapFindSpriteSet(void* pPos, s16* pSet);
extern s32 WorldMapGetTriangleClipCode(VECTOR* pPos, VECTOR* pRef, s32 setIndex, s32 triIndex);
extern s32 WorldMapCheckTriangleEdgeSide(VECTOR* pPos, s32 yOffset, u16 setIndex, u16 triIndex);

// The callee was defined in a TU that took its kind as a raw word: an unprototyped
// declaration makes each call copy the s32 rather than narrow it to the s16.
extern s32 WorldMapResolveStepAgainstTerrain();

// Moves pBase along pDelta by scale and settles pOut on the walkable triangle mesh under it, or
// on the terrain where there is none. Returns 0 when the step is blocked; pOut is then the
// direction to slide along.
s32 WorldMapResolveStep(VECTOR* pBase, VECTOR* pDelta, VECTOR* pOut, s32 scale, s32 kind) {
    WorldMapStepTriangle* pTri;
    WorldMapStepScratch* pStep;
    s32 mode;
    s32 ret;
    s32 again;
    s32 count;
    s32 found;
    s32 i;
    s32 mask;
    s32 kindMask;
    s16 setIndex;
    u16 triIndex;

    pStep = WORLD_MAP_STEP_SCRATCH;
    pStep->probe.vx = pBase->vx + ((pDelta->vx * scale) >> 12);
    pStep->probe.vz = pBase->vz + ((pDelta->vz * scale) >> 12);
    WorldMapWrapPosition(&pStep->probe);
    pStep->probe.vy = WorldMapGetTilePlaneHeight(pStep->probe.vx, pStep->probe.vz) - 0x4000;

    pOut->vx = pBase->vx + ((pDelta->vx * scale) >> 12);
    pOut->vz = pBase->vz + ((pDelta->vz * scale) >> 12);
    WorldMapWrapPosition(pOut);
    pOut->vy = WorldMapGetTilePlaneHeight(pOut->vx, pOut->vz) - 0x4000;

    mode = WORLD_MAP_STEP_SEARCH;
    if (g_WorldMapStepSpriteSet != WORLD_MAP_STEP_NONE) {
        mode = WORLD_MAP_STEP_WALK;
    }
    switch (mode) {
    case WORLD_MAP_STEP_TERRAIN:
        ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
        g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
        g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
        break;
    case WORLD_MAP_STEP_SEARCH:
        count = WorldMapFindSpriteSet(&pStep->probe, &setIndex);
        found = 0;
        if (count != 0) {
            for (i = 0; i < count; i += 2) {
                if (WorldMapCheckTriangleEdgeSide(&pStep->probe, 0x70, (u16)setIndex, (u16)g_WorldMapCandidateTriangles[i]) == 0) {
                    g_WorldMapCandidateTriangles[i] = WORLD_MAP_STEP_NONE;
                    found += 2;
                }
            }
            if (found != count) {
                ret = 0;
                for (i = 0; i < count; i += 2) {
                    if ((g_WorldMapCandidateTriangles[i] != WORLD_MAP_STEP_NONE) && (g_WorldMapCandidateTriangles[i + 1] != 1)) {
                        WorldMapProjectTriangleNormal(&pStep->probe, &pStep->normalA, &pStep->normalB, (u16)setIndex, (u16)g_WorldMapCandidateTriangles[i]);
                        if (__builtin_abs(pStep->normalA.vy - (pBase->vy >> 12)) < WORLD_MAP_STEP_HEIGHT_TOLERANCE) {
                            pOut->vy = pStep->normalA.vy << 12;
                            g_WorldMapStepSpriteSet = setIndex;
                            g_WorldMapStepTriangleIndex = g_WorldMapCandidateTriangles[i];
                            ret = 1;
                            break;
                        }
                    }
                }
                if (ret == 0) {
                    WorldMapAlignPerpendicularToReference(&pStep->normalB, pDelta, pOut);
                }
                break;
            }
        }
        ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
        g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
        g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
        break;
    case WORLD_MAP_STEP_WALK_EDGE:
    case WORLD_MAP_STEP_WALK:
        setIndex = g_WorldMapStepSpriteSet;
        triIndex = g_WorldMapStepTriangleIndex;
        pTri = g_WorldMapGroups[setIndex].pMesh->tris;
        again = 1;
        do {
            i = WorldMapGetTriangleClipCode(pBase, &pStep->probe, setIndex, (s16)triIndex);
            switch (i) {
            case WORLD_MAP_CLIP_INSIDE:
                WorldMapProjectTriangleNormal(&pStep->probe, &pStep->normalA, &pStep->normalB, (u16)setIndex, triIndex);
                g_WorldMapStepTriangleIndex = (s16)triIndex;
                pOut->vy = pStep->normalA.vy << 12;
                g_WorldMapStepSpriteSet = setIndex;
                ret = 1;
                again = 0;
                break;
            case 1:
                if (pTri[(s16)triIndex].next[0] == WORLD_MAP_STEP_NONE) {
                    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
                    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
                    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
                    again = 0;
                } else {
                    triIndex = pTri[(s16)triIndex].next[0];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[0]);
                    }
                }
                break;
            case 2:
                if (pTri[(s16)triIndex].next[1] == WORLD_MAP_STEP_NONE) {
                    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
                    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
                    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
                    again = 0;
                } else {
                    triIndex = pTri[(s16)triIndex].next[1];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[1]);
                    }
                }
                break;
            case 4:
                if (pTri[(s16)triIndex].next[2] == WORLD_MAP_STEP_NONE) {
                    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
                    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
                    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
                    again = 0;
                } else {
                    triIndex = pTri[(s16)triIndex].next[2];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[2]);
                    }
                }
                break;
            case WORLD_MAP_CLIP_EDGE01:
                mask = 0;
                if (pTri[(s16)triIndex].next[0] != WORLD_MAP_STEP_NONE) {
                    mask |= 1;
                }
                if (pTri[(s16)triIndex].next[1] != WORLD_MAP_STEP_NONE) {
                    mask |= 2;
                }
                switch (mask) {
                case 0:
                    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
                    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
                    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
                    again = 0;
                    break;
                case 1:
                    triIndex = pTri[(s16)triIndex].next[0];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[0]);
                    }
                    break;
                case 2:
                    triIndex = pTri[(s16)triIndex].next[1];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[1]);
                    }
                    break;
                case 3:
                    kindMask = 0;
                    if (pTri[pTri[(s16)triIndex].next[0]].kind == 0) {
                        kindMask |= 1;
                    }
                    if (pTri[pTri[(s16)triIndex].next[1]].kind == 0) {
                        kindMask |= 2;
                    }
                    switch (kindMask) {
                    case 0:
                        pOut->vz = 0;
                        pOut->vy = 0;
                        pOut->vx = 0;
                        ret = 0;
                        again = 0;
                        break;
                    case 1:
                    case 3:
                        triIndex = pTri[(s16)triIndex].next[0];
                        break;
                    case 2:
                        triIndex = pTri[(s16)triIndex].next[1];
                        break;
                    }
                    break;
                }
                break;
            case WORLD_MAP_CLIP_EDGE02:
                mask = 0;
                if (pTri[(s16)triIndex].next[0] != WORLD_MAP_STEP_NONE) {
                    mask |= 1;
                }
                if (pTri[(s16)triIndex].next[2] != WORLD_MAP_STEP_NONE) {
                    mask |= 2;
                }
                switch (mask) {
                case 0:
                    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
                    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
                    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
                    again = 0;
                    break;
                case 1:
                    triIndex = pTri[(s16)triIndex].next[0];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[0]);
                    }
                    break;
                case 2:
                    triIndex = pTri[(s16)triIndex].next[2];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[2]);
                    }
                    break;
                case 3:
                    kindMask = 0;
                    if (pTri[pTri[(s16)triIndex].next[0]].kind == 0) {
                        kindMask |= 1;
                    }
                    if (pTri[pTri[(s16)triIndex].next[2]].kind == 0) {
                        kindMask |= 2;
                    }
                    switch (kindMask) {
                    case 0:
                        pOut->vz = 0;
                        pOut->vy = 0;
                        pOut->vx = 0;
                        ret = 0;
                        again = 0;
                        break;
                    case 1:
                    case 3:
                        triIndex = pTri[(s16)triIndex].next[0];
                        break;
                    case 2:
                        triIndex = pTri[(s16)triIndex].next[2];
                        break;
                    }
                    break;
                }
                break;
            case WORLD_MAP_CLIP_EDGE12:
                mask = 0;
                if (pTri[(s16)triIndex].next[1] != WORLD_MAP_STEP_NONE) {
                    mask |= 1;
                }
                if (pTri[(s16)triIndex].next[2] != WORLD_MAP_STEP_NONE) {
                    mask |= 2;
                }
                switch (mask) {
                case 0:
                    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
                    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
                    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
                    again = 0;
                    break;
                case 1:
                    triIndex = pTri[(s16)triIndex].next[1];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[1]);
                    }
                    break;
                case 2:
                    triIndex = pTri[(s16)triIndex].next[2];
                    if (pTri[(s16)triIndex].kind == 1) {
                        ret = 0;
                        again = 0;
                        WorldMapAlignDirectionToReference(pDelta, pOut, &pStep->dir[2]);
                    }
                    break;
                case 3:
                    kindMask = 0;
                    if (pTri[pTri[(s16)triIndex].next[1]].kind == 0) {
                        kindMask |= 1;
                    }
                    if (pTri[pTri[(s16)triIndex].next[2]].kind == 0) {
                        kindMask |= 2;
                    }
                    switch (kindMask) {
                    case 0:
                        pOut->vz = 0;
                        pOut->vy = 0;
                        pOut->vx = 0;
                        ret = 0;
                        again = 0;
                        break;
                    case 1:
                    case 3:
                        triIndex = pTri[(s16)triIndex].next[1];
                        break;
                    case 2:
                        triIndex = pTri[(s16)triIndex].next[2];
                        break;
                    }
                    break;
                }
                break;
            case 7:
                break;
            }
        } while (again);
        break;
    }
    return ret;
}










extern void WorldMapProjectTriangleNormal(VECTOR* pPos, VECTOR* pOut, VECTOR* pNormal, u16 setIndex,
                                          u16 triIndex);

// Unprototyped, so kind is passed on as the raw word.
extern s32 WorldMapResolveStepAgainstTerrain();
// The third probe call reaches `probe` through the scratch pointer: no saved
// register is left for it, so the base is rebuilt at the use.
s32 WorldMapResolveFlightStep(VECTOR* pBase, VECTOR* pDelta, VECTOR* pOut, s32 scale, s32 kind) {
    s32 height;
    WorldMapStepScratch* pStep = WORLD_MAP_STEP_SCRATCH;
    s32 count;
    s32 i;
    s32 found;
    s32 ret;
    u16 spriteIndex;

    pStep->probe.vx = pBase->vx + ((pDelta->vx * scale) >> 12);
    pStep->probe.vy = pBase->vy + ((pDelta->vy * scale) >> 12);
    pStep->probe.vz = pBase->vz + ((pDelta->vz * scale) >> 12);
    WorldMapWrapPosition(&pStep->probe);

    pOut->vx = pBase->vx + ((pDelta->vx * scale) >> 12);
    pOut->vy = pBase->vy + ((pDelta->vy * scale) >> 12);
    pOut->vz = pBase->vz + ((pDelta->vz * scale) >> 12);
    WorldMapWrapPosition(pOut);

    height = WorldMapGetTilePlaneHeight(pStep->probe.vx, pStep->probe.vz) - 0x20000;
    if (height > 0x20000) {
        height = 0x20000;
    }
    if ((height < pStep->probe.vy) | (height < -0x280000)) {
        pStep->probe.vy = height;
        pOut->vy = height;
    }
    if ((height > -0x280000) & (pStep->probe.vy < -0x280000)) {
        pStep->probe.vy = -0x280000;
        pOut->vy = -0x280000;
    }

    count = WorldMapFindSpriteSet(&pStep->probe, (s16*)&spriteIndex);
    if (count != 0) {
        found = 0;
        for (i = 0; i < count; i += 2) {
            if (WorldMapCheckTriangleEdgeSide(&pStep->probe, 0x70, spriteIndex, g_WorldMapCandidateTriangles[i]) == 0) {
                g_WorldMapCandidateTriangles[i] = -1;
                found += 2;
            }
        }
        if (found != count) {
            ret = 0;
            pOut->vx = -pDelta->vx >> 1;
            pOut->vy = -pDelta->vy >> 1;
            pOut->vz = -pDelta->vz >> 1;
            goto done;
        }
    }
    ret = WorldMapResolveStepAgainstTerrain(pBase, pDelta, pOut, scale, kind);
done:
    return ret;
}

extern void* g_WorldMapCdRequestQueueLast;
extern void* g_WorldMapFileLoadRequestQueueLast;
extern u8 g_WorldMapCdSyncResultLast;

void WorldMapInitLoadQueues(void) {
    u32 first = ArchiveGetDebugTable();
    u32 second = ArchiveGetDebugTable();
    void** pSlot;
    u8* pName;
    s32 i;

    if ((first == 0) | (second == 0xFFFFFFFF)) {
        pSlot = &g_WorldMapCdRequestQueueLast;
        g_WorldMapLoadQueueHead = 0;
        g_WorldMapLoadQueueTail = 0;
        g_WorldMapCdReadState = 0;
        for (i = 15; i >= 0; i--) {
            *pSlot-- = NULL;
        }
        g_WorldMapCdRequestRecords = HeapAlloc(0x4200, 0);
        g_WorldMapCdSectorRemainder = HeapAlloc(0x800, 0);
        i = 7;
        pName = &g_WorldMapCdSyncResultLast;
        g_WorldMapLoadRecordCount = 0;
        do {
            *pName-- = 0;
        } while (--i >= 0);
    } else {
        pSlot = &g_WorldMapFileLoadRequestQueueLast;
        g_WorldMapLoadQueueHead = 0;
        g_WorldMapLoadQueueTail = 0;
        g_WorldMapCdReadState = 0;
        for (i = 15; i >= 0; i--) {
            *pSlot-- = NULL;
        }
        g_WorldMapFileLoadRecords = HeapAlloc(0x5800, 0);
        g_WorldMapCdSectorRemainder = HeapAlloc(0x800, 0);
        i = 7;
        pName = &g_WorldMapCdSyncResultLast;
        g_WorldMapLoadRecordCount = 0;
        do {
            *pName-- = 0;
        } while (--i >= 0);
    }
}

void WorldMapFreeLoadQueues(void) {
    u32 first = ArchiveGetDebugTable();
    u32 second = ArchiveGetDebugTable();
    void* pDebugTable;

    if ((first == 0) | (second == 0xFFFFFFFF)) {
        pDebugTable = g_WorldMapCdRequestRecords;
    } else {
        pDebugTable = g_WorldMapFileLoadRecords;
    }
    HeapFree(pDebugTable);
    HeapFree(g_WorldMapCdSectorRemainder);
}

void WorldMapWaitForLoadSlotFree(void) {
    u32 first = ArchiveGetDebugTable();
    u32 second = ArchiveGetDebugTable();

    if ((first == 0) | (second == 0xFFFFFFFF)) {
        while (g_WorldMapCdRequestQueue[g_WorldMapLoadQueueTail] != NULL) {
            Vsync(0);
            WorldMapUpdateLoadQueue();
        }
    } else {
        while (g_WorldMapFileLoadRequestQueue[g_WorldMapLoadQueueTail] != NULL) {
            Vsync(0);
            WorldMapUpdateLoadQueue();
        }
    }
}

s32 WorldMapAddCdRequest(s32 sector, u32 size, void* dest) {
    WorldMapCdRequest* p;
    s32 index;

    if (g_WorldMapLoadRecordCount < WORLD_MAP_LOAD_RECORD_COUNT) {
        index = g_WorldMapLoadRecordCount;
        g_WorldMapLoadRecordCount = index + 1;
        p = &g_WorldMapCdRequestRecords[g_WorldMapLoadQueueTail * WORLD_MAP_LOAD_RECORD_COUNT];
        p += index;
        p->sector = sector;
        p->size = size;
        p->dest = dest;
        return 0;
    }
    return -1;
}

s32 WorldMapAddFileLoadRequest(char* pName, s32 offset, s32 size, void* pBuffer) {
    WorldMapLoadEntry* p;
    s32 index;

    if (g_WorldMapLoadRecordCount < WORLD_MAP_LOAD_RECORD_COUNT) {
        index = g_WorldMapLoadRecordCount;
        g_WorldMapLoadRecordCount = index + 1;
        p = &g_WorldMapFileLoadRecords[g_WorldMapLoadQueueTail * WORLD_MAP_LOAD_RECORD_COUNT];
        p += index;
        p->pName = pName;
        p->offset = offset;
        p->size = size;
        p->pBuffer = pBuffer;
        return 0;
    }
    return -1;
}

s32 WorldMapSubmitCdRequests(void) {
    s32 index = g_WorldMapLoadQueueTail;
    WorldMapCdRequest* p = &g_WorldMapCdRequestRecords[index * WORLD_MAP_LOAD_RECORD_COUNT];

    if (p->sector != 0 && g_WorldMapCdRequestQueue[index] == NULL) {
        WorldMapSortCdRequestsBySector(p);
        g_WorldMapLoadRecordCount = 0;
        g_WorldMapCdRequestQueue[g_WorldMapLoadQueueTail] = p;
        g_WorldMapLoadQueueTail = (g_WorldMapLoadQueueTail + 1) & 0xF;
        return 0;
    }
    g_WorldMapLoadRecordCount = 0;
    return -1;
}

void WorldMapSortCdRequestsBySector(WorldMapCdRequest* pList) {
    WorldMapCdRequest* pCur = pList;
    s32 tmp[3];

    while (pCur[1].sector != 0) {
        if (pCur[0].sector > (u32)pCur[1].sector) {
            tmp[0] = pCur[0].sector;
            tmp[1] = pCur[0].size;
            tmp[2] = pCur[0].dest;
            pCur[0].sector = pCur[1].sector;
            pCur[0].size = pCur[1].size;
            pCur[0].dest = pCur[1].dest;
            pCur[1].sector = tmp[0];
            pCur[1].size = tmp[1];
            pCur[1].dest = tmp[2];
            if (pList < pCur) {
                pCur--;
            }
        } else {
            pCur++;
        }
    }
}
void WorldMapSortFileLoadsByOffset(WorldMapLoadEntry* pList) {
    WorldMapLoadEntry* pCur = pList;
    u32 tmp[4];

    while (pCur[1].pName != 0) {
        if ((u32)pCur[0].offset > (u32)pCur[1].offset) {
            tmp[0] = pCur[0].pName;
            tmp[1] = pCur[0].offset;
            tmp[2] = pCur[0].size;
            tmp[3] = pCur[0].pBuffer;
            pCur[0].pName = pCur[1].pName;
            pCur[0].offset = pCur[1].offset;
            pCur[0].size = pCur[1].size;
            pCur[0].pBuffer = pCur[1].pBuffer;
            pCur[1].pName = tmp[0];
            pCur[1].offset = tmp[1];
            pCur[1].size = tmp[2];
            pCur[1].pBuffer = tmp[3];
            if (pList < pCur) {
                pCur--;
            }
        } else {
            pCur++;
        }
    }
}
s32 WorldMapSubmitFileLoads(void) {
    s32 index = g_WorldMapLoadQueueTail;
    WorldMapLoadEntry* p = &g_WorldMapFileLoadRecords[index * WORLD_MAP_LOAD_RECORD_COUNT];

    if (p->pName != 0 && g_WorldMapFileLoadRequestQueue[index] == NULL) {
        WorldMapSortFileLoadsByOffset(p);
        g_WorldMapLoadRecordCount = 0;
        g_WorldMapFileLoadRequestQueue[g_WorldMapLoadQueueTail] = p;
        g_WorldMapLoadQueueTail = (g_WorldMapLoadQueueTail + 1) & 0xF;
        return 0;
    }
    g_WorldMapLoadRecordCount = 0;
    return -1;
}

s32 WorldMapGetQueuedLoadCount(void) {
    s32 diff = g_WorldMapLoadQueueTail - g_WorldMapLoadQueueHead;

    if (diff < 0) {
        diff += 0x10;
    }
    return diff;
}

void WorldMapWaitForQueuedLoads(void) {
    do {
        Vsync(0);
        WorldMapUpdateLoadQueue();
    } while (WorldMapGetQueuedLoadCount() != 0);
}


extern int PCopen(char* name, int flags, int perms);
extern int PClseek(int fd, int offset, int mode);
extern int PCread(int fd, char* buff, int len);
extern int PCclose(int fd);
extern s32 D_8009BE48;
extern s32 D_8009CCB0;

void WorldMapReadFileEntries(WorldMapLoadEntry* pEntry) {
    s32 retry;
    s32 fd;

    D_8009BE48 = 0;
    D_8009CCB0 = 0;
    g_WorldMapCdReadErrorCount = 0;
    g_WorldMapCdRetryCount = 0;
    for (; pEntry->pName != NULL; pEntry++) {
        retry = 0;
        do {
            fd = PCopen(pEntry->pName, 0, 0);
            if (fd != -1) {
                break;
            }
        } while (++retry < 8);
        if (fd == -1) {
            continue;
        }
        PClseek(fd, pEntry->offset, 0);
        retry = 0;
        do {
            if (PCread(fd, pEntry->pBuffer, pEntry->size) != 0) {
                break;
            }
        } while (++retry < 8);
        retry = 0;
        do {
            if (PCclose(fd) == 0) {
                break;
            }
        } while (++retry < 8);
    }
}
