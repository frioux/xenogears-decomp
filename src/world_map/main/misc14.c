#include "common.h"

// Same sentinel as include/main/game.h's WORLD_MAP_AREA_NONE (this unit does not include
// game.h); duplicated here so the name is used, not the literal.
#define WORLD_MAP_AREA_NONE (-1)

#include "system/memory.h"
#include "psyq/libgte.h"

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} SVec; // Size: 0xC

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} SVec4; // Size: 0x10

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
extern s32 g_WorldMapLoadQueueHead;
extern s32 g_WorldMapLoadQueueTail;
extern s32 g_WorldMapLoadRecordCount;
extern SVec* g_WorldMapCdRequestRecords;
extern SVec4* g_WorldMapFileLoadRecords;
extern void* g_WorldMapCdSectorRemainder;
extern void* g_WorldMapCdRequestQueue[16];
extern void* g_WorldMapFileLoadRequestQueue[16];
extern WorldMapRect** g_WorldMapRects;
extern void* g_WorldMapAreaRect;
extern s16 g_WorldMapAreaId;
extern s16 g_WorldMapMode4AreaId;
extern void WorldMapSortCdRequestsBySector(SVec* pRecord);
extern void WorldMapSortFileLoadsByOffset(SVec4* pRecord);
extern void WorldMapUpdateLoadQueue(void);
extern void WorldMapWrapPosition(void* p);
extern s32 WorldMapGetTileHalfIndex(void* p);
extern s16 WorldMapGetTileKindValue(s16 row, s16 col);

// Scratchpad probe at 0x1F800000: the near/far pair at 0x20/0x30 is projected
// in place and the winning one is copied down to 0x00. v.x/v.z is a scratch
// temp; 0x10 and 0x18 are the x- and z-references WorldMapProbeCellEdgeXFromReference and
// WorldMapProbeCellEdgeZFromReference measure from. The three stores of a projection must keep the
// temp first: writing the scaled field first lets gcc forward the temp and drop
// the reload of it that the original does.
typedef struct {
    /* 0x00 */ SVec4 v;      // the edge point the probe settled on
    /* 0x10 */ SVec4 target; // where the step aims (x and z only)
    /* 0x20 */ SVec4 near;   // cell-local offset of the position
    /* 0x30 */ SVec4 far;    // cell-local offset of the target
    /* 0x40 */ s32 clip[3];  // (z << 16) | x per corner, as NormalClip takes them
    /* 0x4C */ s32 pad4C;
    /* 0x50 */ s32 pad50[0x14];
    /* 0xA0 */ SVECTOR cell[2]; // cell index of the position, then of the target
} WorldMapProbe; // Size: 0xAC

s32 WorldMapSelectAreaAtPosition(SVec* p, s32 index) {
    WorldMapRect* pRect;
    u16 x;
    u16 z;

    x = (u32)p->x >> 12;
    pRect = g_WorldMapRects[index];
    z = (u32)p->z >> 12;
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

s32 WorldMapFindAreaOfModeAtPosition(SVec* p, s32 index, s32 mode) {
    WorldMapRect* pRect;
    u16 x;
    u16 z;

    x = (u32)p->x >> 12;
    pRect = g_WorldMapRects[index];
    z = (u32)p->z >> 12;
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

s32 WorldMapProbeCellEdgeXFromReference(SVec* pPos, SVec* pAim, WorldMapProbe* pProbe, s16 kind) {
    SVec4* pNear;
    SVec4* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->z << 12) / pAim->x;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pProbe->target.x & 0xFFF80000) - pPos->x;
    pProbe->v.x = edge;
    pNear->x = edge - 1;
    pFar->x = pProbe->v.x;
    pNear->z = ((scale * pNear->x) >> 12) + pPos->z;
    pFar->z = ((scale * pFar->x) >> 12) + pPos->z;
    pNear->x += pPos->x;
    pFar->x += pPos->x;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 3 : 0;
}

s32 WorldMapProbeCellEdgeXFromPosition(SVec* pPos, SVec* pAim, WorldMapProbe* pProbe, s16 kind) {
    SVec4* pNear;
    SVec4* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->z << 12) / pAim->x;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pPos->x & 0xFFF80000) - pPos->x;
    pProbe->v.x = edge;
    pNear->x = edge;
    pFar->x = pProbe->v.x - 1;
    pNear->z = ((scale * pNear->x) >> 12) + pPos->z;
    pFar->z = ((scale * pFar->x) >> 12) + pPos->z;
    pNear->x += pPos->x;
    pFar->x += pPos->x;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 3 : 0;
}

s32 WorldMapProbeCellEdgeZFromReference(SVec* pPos, SVec* pAim, WorldMapProbe* pProbe, s16 kind) {
    SVec4* pNear;
    SVec4* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->x << 12) / pAim->z;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pProbe->target.z & 0xFFF80000) - pPos->z;
    pProbe->v.z = edge;
    pNear->z = edge - 1;
    pFar->z = pProbe->v.z;
    pNear->x = ((scale * pNear->z) >> 12) + pPos->x;
    pFar->x = ((scale * pFar->z) >> 12) + pPos->x;
    pNear->z += pPos->z;
    pFar->z += pPos->z;
    WorldMapWrapPosition(pNear);
    if (WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pNear)) == 0) {
        pProbe->v = pProbe->near;
        return 1;
    }
    WorldMapWrapPosition(pFar);
    return WorldMapGetTileKindValue(kind, WorldMapGetTileHalfIndex(pFar)) == 0 ? 2 : 0;
}

s32 WorldMapProbeCellEdgeZFromPosition(SVec* pPos, SVec* pAim, WorldMapProbe* pProbe, s16 kind) {
    SVec4* pNear;
    SVec4* pFar;
    s32 scale;
    s32 edge;

    scale = (pAim->x << 12) / pAim->z;
    pNear = &pProbe->near;
    pFar = &pProbe->far;
    edge = (pPos->z & 0xFFF80000) - pPos->z;
    pProbe->v.z = edge;
    pNear->z = edge;
    pFar->z = pProbe->v.z - 1;
    pNear->x = ((scale * pNear->z) >> 12) + pPos->x;
    pFar->x = ((scale * pFar->z) >> 12) + pPos->x;
    pNear->z += pPos->z;
    pFar->z += pPos->z;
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
s32 WorldMapFindBlockedCellEdge(SVec* pPos, SVec* pDir, s32 scale, s16 kind) {
    WorldMapProbe* pProbe = (WorldMapProbe*)0x1F800000;
    s32 state = 0;
    s32 edges = 0;
    s32 nClip;

    pProbe->target.x = pPos->x + ((pDir->x * scale) >> 12);
    pProbe->target.z = pPos->z + ((pDir->z * scale) >> 12);
pProbe->cell[0].vx = pPos->x >> WORLD_MAP_CELL_SHIFT;
pProbe->cell[0].vz = pPos->z >> WORLD_MAP_CELL_SHIFT;
pProbe->cell[1].vx = pProbe->target.x >> WORLD_MAP_CELL_SHIFT;
pProbe->cell[1].vz = pProbe->target.z >> WORLD_MAP_CELL_SHIFT;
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
        pProbe->v.x = (pPos->x & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->v.z = (pPos->z & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->near.x = (pPos->x - pProbe->v.x) >> 12;
        pProbe->near.z = (pPos->z - pProbe->v.z) >> 12;
        pProbe->far.x = (pProbe->target.x - pProbe->v.x) >> 12;
        pProbe->far.z = (pProbe->target.z - pProbe->v.z) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.z << 16) | (pProbe->near.x & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.z << 16) | (pProbe->far.x & 0xFFFF);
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
        pProbe->v.x = pPos->x & WORLD_MAP_CELL_MASK;
        pProbe->v.z = (pPos->z & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->near.x = (pPos->x - pProbe->v.x) >> 12;
        pProbe->near.z = (pPos->z - pProbe->v.z) >> 12;
        pProbe->far.x = (pProbe->target.x - pProbe->v.x) >> 12;
        pProbe->far.z = (pProbe->target.z - pProbe->v.z) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.z << 16) | (pProbe->near.x & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.z << 16) | (pProbe->far.x & 0xFFFF);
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
        pProbe->v.x = (pPos->x & WORLD_MAP_CELL_MASK) + WORLD_MAP_CELL_SIZE;
        pProbe->v.z = pPos->z & WORLD_MAP_CELL_MASK;
        pProbe->near.x = (pPos->x - pProbe->v.x) >> 12;
        pProbe->near.z = (pPos->z - pProbe->v.z) >> 12;
        pProbe->far.x = (pProbe->target.x - pProbe->v.x) >> 12;
        pProbe->far.z = (pProbe->target.z - pProbe->v.z) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.z << 16) | (pProbe->near.x & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.z << 16) | (pProbe->far.x & 0xFFFF);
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
        pProbe->v.x = pPos->x & WORLD_MAP_CELL_MASK;
        pProbe->v.z = pPos->z & WORLD_MAP_CELL_MASK;
        pProbe->near.x = (pPos->x - pProbe->v.x) >> 12;
        pProbe->near.z = (pPos->z - pProbe->v.z) >> 12;
        pProbe->far.x = (pProbe->target.x - pProbe->v.x) >> 12;
        pProbe->far.z = (pProbe->target.z - pProbe->v.z) >> 12;
        pProbe->clip[1] = 0;
        pProbe->clip[0] = (pProbe->near.z << 16) | (pProbe->near.x & 0xFFFF);
        pProbe->clip[2] = (pProbe->far.z << 16) | (pProbe->far.x & 0xFFFF);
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









extern s32 WorldMapGetTileShapeAxisDirection(SVec* p0, SVec* p1, SVec* p2);
extern s32 WorldMapFindBlockedCellEdge(SVec* pPos, SVec* pDir, s32 scale, s16 kind);

s32 WorldMapResolveStepAgainstTerrain(void* p0, SVec* p1, SVec* p2, s32 mode, s16 kind) {
    s32 ret;
    s32 state = 0;
    s32 result;

    state = WorldMapFindBlockedCellEdge(p0, p1, mode, kind);
    switch (state) {
    case 0:
        ret = 1;
        break;
    case 1:
        result = WorldMapGetTileShapeAxisDirection((SVec*)0x1F800000, p1, p2);
        ret = 0;
        if (result == 0) {
            p2->z = 0;
            p2->y = 0;
            p2->x = 0;
        }
        break;
    case 2:
        p2->x = p1->x < 0 ? -0x1000 : 0x1000;
        p2->z = 0;
        p2->y = 0;
        ret = 0;
        break;
    case 3:
        p2->y = 0;
        p2->x = 0;
        p2->z = p1->z < 0 ? -0x1000 : 0x1000;
        ret = 0;
        break;
    }
    return ret;
}

void WorldMapAlignDirectionToReference(SVec* p0, SVec* p1, SVec* p2) {
    s32 dot = p2->x * p0->x + p2->z * p0->z;

    if (dot < 0) {
        p1->x = -p2->x;
        p1->z = -p2->z;
    } else if (dot > 0) {
        p1->x = p2->x;
        p1->z = p2->z;
    } else {
        p1->z = 0;
        p1->x = 0;
    }
    p1->y = 0;
}

void WorldMapAlignPerpendicularToReference(void* pOut, SVec* pDir, SVec* pResult) {
    s32 dot;
    s32 nx;

    *(s32*)0x1F800018 = 0;
    *(s32*)0x1F800010 = 0;
    *(s32*)0x1F800014 = -0x1000;
    OuterProduct12((VECTOR*)pOut, (VECTOR*)0x1F800010, (VECTOR*)0x1F800020);
    VectorNormal((VECTOR*)0x1F800020, (VECTOR*)0x1F800000);
    nx = ((SVec*)0x1F800000)->x;
    dot = nx * pDir->x + ((SVec*)0x1F800000)->z * pDir->z;
    if (dot < 0) {
        pResult->x = -nx;
        pResult->z = -((SVec*)0x1F800000)->z;
    } else if (dot > 0) {
        pResult->x = nx;
        pResult->z = ((SVec*)0x1F800000)->z;
    } else {
        pResult->z = 0;
        pResult->x = 0;
    }
    pResult->y = 0;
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

// One entry of the g_WorldMapGroups sprite-set table (stride 0x54); only the
// mesh of the set is read here.
typedef struct {
    /* 0x00 */ u8 pad0[0x44];
    /* 0x44 */ WorldMapStepMesh* pMesh;
    /* 0x48 */ u8 pad48[0xC];
} WorldMapStepSpriteSet; // Size: 0x54

// The walk keeps its working vectors in the scratchpad: one candidate direction
// per mesh edge, the position the step is resolved at, and the normal and the
// interpolated plane height of the triangle it is standing in.
typedef struct {
    /* 0x00 */ u8 pad0[0x30];
    /* 0x30 */ SVec4 dir[3]; // 0x30, 0x40, 0x50
    /* 0x60 */ SVec probe;
    /* 0x6C */ u32 pad6C;
    /* 0x70 */ SVec normalA;
    /* 0x7C */ u32 pad7C;
    /* 0x80 */ SVec normalB;
} WorldMapStepScratch; // Size: 0x8C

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

extern WorldMapStepSpriteSet* g_WorldMapGroups;
extern s32 g_WorldMapStepSpriteSet;   // sprite set the step is being resolved in, -1 when none
extern s32 g_WorldMapStepTriangleIndex;   // current triangle of that set
extern s16 g_WorldMapCandidateTriangles[]; // candidate triangles: a triangle index and its kind per pair
extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern s32 WorldMapFindSpriteSet(void* pPos, s16* pSet);
extern s32 WorldMapGetTriangleClipCode(SVec* pPos, SVec* pRef, s32 setIndex, s32 triIndex);
extern s32 WorldMapCheckTriangleEdgeSide(SVec* pPos, s32 yOffset, u16 setIndex, u16 triIndex);

// The callee was defined in a TU that took its kind as a raw word: an unprototyped
// declaration makes each call copy the s32 rather than narrow it to the s16.
extern s32 WorldMapResolveStepAgainstTerrain();

// Moves pBase along pDelta by scale and settles pOut on the walkable triangle mesh under it, or
// on the terrain where there is none. Returns 0 when the step is blocked; pOut is then the
// direction to slide along.
s32 WorldMapResolveStep(SVec* pBase, SVec* pDelta, SVec* pOut, s32 scale, s32 kind) {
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
    pStep->probe.x = pBase->x + ((pDelta->x * scale) >> 12);
    pStep->probe.z = pBase->z + ((pDelta->z * scale) >> 12);
    WorldMapWrapPosition(&pStep->probe);
    pStep->probe.y = WorldMapGetTilePlaneHeight(pStep->probe.x, pStep->probe.z) - 0x4000;

    pOut->x = pBase->x + ((pDelta->x * scale) >> 12);
    pOut->z = pBase->z + ((pDelta->z * scale) >> 12);
    WorldMapWrapPosition(pOut);
    pOut->y = WorldMapGetTilePlaneHeight(pOut->x, pOut->z) - 0x4000;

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
                        if (__builtin_abs(pStep->normalA.y - (pBase->y >> 12)) < WORLD_MAP_STEP_HEIGHT_TOLERANCE) {
                            pOut->y = pStep->normalA.y << 12;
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
                pOut->y = pStep->normalA.y << 12;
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
                        pOut->z = 0;
                        pOut->y = 0;
                        pOut->x = 0;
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
                        pOut->z = 0;
                        pOut->y = 0;
                        pOut->x = 0;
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
                        pOut->z = 0;
                        pOut->y = 0;
                        pOut->x = 0;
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










extern void WorldMapProjectTriangleNormal(SVec* pPos, SVec* pOut, SVec* pNormal, u16 setIndex,
                                          u16 triIndex);

// Unprototyped, so kind is passed on as the raw word.
extern s32 WorldMapResolveStepAgainstTerrain();
// The third probe call reaches `probe` through the scratch pointer: no saved
// register is left for it, so the base is rebuilt at the use.
s32 WorldMapResolveFlightStep(SVec* pBase, SVec* pDelta, SVec* pOut, s32 scale, s32 kind) {
    s32 height;
    WorldMapStepScratch* pStep = WORLD_MAP_STEP_SCRATCH;
    s32 count;
    s32 i;
    s32 found;
    s32 ret;
    u16 spriteIndex;

    pStep->probe.x = pBase->x + ((pDelta->x * scale) >> 12);
    pStep->probe.y = pBase->y + ((pDelta->y * scale) >> 12);
    pStep->probe.z = pBase->z + ((pDelta->z * scale) >> 12);
    WorldMapWrapPosition(&pStep->probe);

    pOut->x = pBase->x + ((pDelta->x * scale) >> 12);
    pOut->y = pBase->y + ((pDelta->y * scale) >> 12);
    pOut->z = pBase->z + ((pDelta->z * scale) >> 12);
    WorldMapWrapPosition(pOut);

    height = WorldMapGetTilePlaneHeight(pStep->probe.x, pStep->probe.z) - 0x20000;
    if (height > 0x20000) {
        height = 0x20000;
    }
    if ((height < pStep->probe.y) | (height < -0x280000)) {
        pStep->probe.y = height;
        pOut->y = height;
    }
    if ((height > -0x280000) & (pStep->probe.y < -0x280000)) {
        pStep->probe.y = -0x280000;
        pOut->y = -0x280000;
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
            pOut->x = -pDelta->x >> 1;
            pOut->y = -pDelta->y >> 1;
            pOut->z = -pDelta->z >> 1;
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
extern s32 g_WorldMapCdReadState;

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

s32 WorldMapAddCdRequest(s32 x, s32 y, s32 z) {
    SVec* p;
    s32 index;

    if (g_WorldMapLoadRecordCount < 0x58) {
        index = g_WorldMapLoadRecordCount;
        g_WorldMapLoadRecordCount = index + 1;
        p = &g_WorldMapCdRequestRecords[g_WorldMapLoadQueueTail * 0x58];
        p += index;
        p->x = x;
        p->y = y;
        p->z = z;
        return 0;
    }
    return -1;
}

s32 WorldMapAddFileLoadRequest(s32 x, s32 y, s32 z, s32 w) {
    SVec4* p;
    s32 index;

    if (g_WorldMapLoadRecordCount < 0x58) {
        index = g_WorldMapLoadRecordCount;
        g_WorldMapLoadRecordCount = index + 1;
        p = &g_WorldMapFileLoadRecords[g_WorldMapLoadQueueTail * 0x58];
        p += index;
        p->x = x;
        p->y = y;
        p->z = z;
        p->w = w;
        return 0;
    }
    return -1;
}

s32 WorldMapSubmitCdRequests(void) {
    s32 index = g_WorldMapLoadQueueTail;
    SVec* p = &g_WorldMapCdRequestRecords[index * 0x58];

    if (p->x != 0 && g_WorldMapCdRequestQueue[index] == NULL) {
        WorldMapSortCdRequestsBySector(p);
        g_WorldMapLoadRecordCount = 0;
        g_WorldMapCdRequestQueue[g_WorldMapLoadQueueTail] = p;
        g_WorldMapLoadQueueTail = (g_WorldMapLoadQueueTail + 1) & 0xF;
        return 0;
    }
    g_WorldMapLoadRecordCount = 0;
    return -1;
}

void WorldMapSortCdRequestsBySector(SVec* pList) {
    SVec* pCur = pList;
    s32 tmp[3];

    while (pCur[1].x != 0) {
        if (pCur[0].x > (u32)pCur[1].x) {
            tmp[0] = pCur[0].x;
            tmp[1] = pCur[0].y;
            tmp[2] = pCur[0].z;
            pCur[0].x = pCur[1].x;
            pCur[0].y = pCur[1].y;
            pCur[0].z = pCur[1].z;
            pCur[1].x = tmp[0];
            pCur[1].y = tmp[1];
            pCur[1].z = tmp[2];
            if (pList < pCur) {
                pCur--;
            }
        } else {
            pCur++;
        }
    }
}
void WorldMapSortFileLoadsByOffset(SVec4* pList) {
    SVec4* pCur = pList;
    u32 tmp[4];

    while (pCur[1].x != 0) {
        if ((u32)pCur[0].y > (u32)pCur[1].y) {
            tmp[0] = pCur[0].x;
            tmp[1] = pCur[0].y;
            tmp[2] = pCur[0].z;
            tmp[3] = pCur[0].w;
            pCur[0].x = pCur[1].x;
            pCur[0].y = pCur[1].y;
            pCur[0].z = pCur[1].z;
            pCur[0].w = pCur[1].w;
            pCur[1].x = tmp[0];
            pCur[1].y = tmp[1];
            pCur[1].z = tmp[2];
            pCur[1].w = tmp[3];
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
    SVec4* p = &g_WorldMapFileLoadRecords[index * 0x58];

    if (p->x != 0 && g_WorldMapFileLoadRequestQueue[index] == NULL) {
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


typedef struct {
    /* 0x0 */ char* pName;
    /* 0x4 */ s32 offset;
    /* 0x8 */ s32 size;
    /* 0xC */ char* pBuffer;
} WorldMapLoadEntry; // Size: 0x10

extern int PCopen(char* name, int flags, int perms);
extern int PClseek(int fd, int offset, int mode);
extern int PCread(int fd, char* buff, int len);
extern int PCclose(int fd);
extern s32 D_8009BE48;
extern s32 g_WorldMapCdRetryCount;
extern s32 g_WorldMapCdReadErrorCount;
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
