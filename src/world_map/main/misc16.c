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

/* 97.46% re-measured this round - 1644 bytes (retail's exact size), 411 insns, 138
//    differing lines. Un-parked, diffed and re-parked unchanged: the body below IS the
//    97.46 one, and everything it earns still holds (free pass and all four nest bodies
//    match instruction for instruction; the prologue, its save order and the epilogue
//    match too, so the saved set is retail's ten).
//    NAMED RESIDUAL, two allocator hand-outs, no structural difference left:
//    (1) the tile-id walk index. -da/-dl on this body names it pseudo 78: 20 refs across
//        24 insns, dies in 4 places, NO call crossed, and global.c gives it a preference
//        for $v0, so it lands in $v0 in all eight places (li/sll pairs). Retail keeps the
//        same value in $s0 even though its live range is three instructions and it is dead
//        before the first loop call, which only a call-crossing or block-spanning allocno
//        reaches - and every spelling that makes it span one changes the instruction count
//        (assigning it above the ArchiveDecodeSector call: 409 insns / 1636 bytes, round
//        405). -dg this round: 40 allocnos, hard regs 2-8 and 16-23 + 30, one spill of $t0,
//        so the register file is retail's exactly.
//    (2) the two 4-iteration corner loops are a 4-cycle of the same four saved registers:
//        retail (s0,s1,s3,s4) = (cellPointers+id pointer, cornerIndices base, hasSector,
//        id), ours (id, pointer, cornerIndices base, hasSector); ours also hoists the
//        tileIds base into s6 (where our 'loaded' just died) where retail re-forms it
//        through $at each iteration. Same instructions, permuted registers.
//    MEASURED AND REJECTED, do not repeat: 'grid[idx++]' 413 insns / 1652 bytes 95.92;
//    u32 idx and a separate stride-9 index variable both byte-identical; sharing i
//    between the free pass and the nests 96.90; a separate id variable in a corner loop
//    414 insns 92.86; declaration order of the loop locals changes nothing; presets cdk
//    85.85, -O3 96.96, -G0 and 2.6.0 do not compile. Unit flags are right.
//    NEXT LEVER if anyone retries: the $v0 *preference* on pseudo 78, not the allocator
//    order - identify what gives it that preference (it is the only preferred allocno in
//    the second half) and remove the source shape that creates it; a permuter run is
//    pointless while the instruction stream is exact.
// */
// ROUND 557 re-measure (park lane): 97.46% / 1644 bytes (retail's exact size) / 411 insns / 138 differing lines, identical to every note above; un-parked, diffed and re-parked unchanged. NEW evidence this round from cc1 -da -dumpbase: the walk index is pseudo 78 with '78 preferences: 2' - gcc gives it a hard-reg preference for $v0, the only preferred allocno in the second half, and its conflict set does NOT contain 16, so $s0 is free and it is the preference (not the conflicts) that pins $v0. Verified instruction by instruction: the second corner loop (file-load path) is instruction-identical to retail apart from registers (both re-form the tileIds address per iteration as lui at, addu at,at,v0, lh reg,lo(at)); the only NON-register delta left is the first corner loop (CD path), where our body hoists the g_WorldMapGridTileIds base into s6 (lui+addiu in the preheader, addu inside) and retail re-forms it through $at per iteration. Two scored runs this round, no new best, STOP RULE. NEXT handle: the $v0 preference on pseudo 78 (in gcc 2.7.2 a hard-reg preference comes from a copy between the pseudo and a hard register; nothing in this body visibly copies $2, so the source shape that creates it is the thing to find) plus that first-loop address hoist.
// ROUND 641 (park lane): re-measured 97.46% / 1644 bytes = retail's exact size / 411-411 insns / 138 differing lines, then TWO source splits of retail's own register fingerprint were measured and BOTH compile BYTE-IDENTICALLY (same 138 lines), so this is the ordered-allocno tie the notes above describe, not a missing variable:
//  (a) the corner loops' id is a separate local (`cellId`, nests keep `id`) - retail's corner-loop id sits in $s4 while its nest id sits in $s0, which one shared allocno cannot produce: no change;
//  (b) hasImage/hasSector declared per branch (retail: CD path $s5/$s3, file path $s3/$s1 - four allocnos, not two): no change either.
// The reference can now be read off retail exactly, if anyone retries: nests are ours instruction for instruction except idx ($v0 vs $s0); corner loops are rotated by one saved register (ours s0=id s1=ptr s3=cornerIndices s4=hasSector s6=tileIds base, retail s0=ptr s1=cornerIndices s4=id s3=hasSector and the tileIds base re-formed through $at). Retail has THREE free saved regs (s6/s7/s8) in that loop and still re-forms the symbol base, so the hoist we get into $s6 is not register pressure - it is reload forming a SYMBOL_REF+reg address, which is the only non-register delta left in the whole body.
// ROUND 607 re-measure (park lane): 97.46% / 1644 bytes (retail's exact size) / 411 insns / 138 differing lines, unchanged. One fresh -dl/-dg read CLOSES the $v0-preference handle from round 557: `.lreg` prints `Register 78 used 20 times across 24 insns; dies in 4 places` with NO `in block N`, so 78 is a GLOBAL allocno (not a local-alloc qty) - and its conflict set is only pseudos plus $sp/$29 and $64/$65/$66, i.e. it has ZERO conflicts with $2-$7, so nothing forces it out of a caller-saved register and the $2 preference decides. That inverts the retail reading: retail's index sits in $s0 BECAUSE at its `li` sites all six caller-saved registers are taken by conflicting allocnos, ours has none of those conflicts, so the knob is a conflict-set difference and not the preference itself. The whole hand-out is otherwise monotone and `Spilling reg 8` is the same single $t0 spill the note above records. Two scored runs, no new best, STOP RULE; below 99% so no permuter.
// ROUND 642 (redo lane): base park re-measured 97.46 / 1644 / 411 / 138 lines, then a NEW BEST 98.11% /
// 1640 bytes / 410 insns / 107 differing lines from the CD-path corner loop only - and that body is ONE
// INSTRUCTION SHORT of retail's 411, so it is a reading aid, not a candidate: the parked body below is a
// `k = 0; if (k < 4) { cdCorner: ... k++; if (k < 4) goto cdCorner; }` goto loop with an explicit
// `u16* pCorner` walk. Two effects, both retail's: loop.c no longer hoists the g_WorldMapGridTileIds base
// out of that loop (retail re-forms it through $at per iteration - the round-557/607/641 "only
// non-register delta"), and it no longer strength-reduces the corner-array index.
// MEASURED THIS ROUND, all scored, in address order of the change:
//   both corner loops `for` (= the round-641 park, no pCorner): 97.46 / 1644 / 411 / 138 rows;
//   CD goto + index form (no pCorner): 97.75 / 1644 / 411 / 130 rows - THE BEST SIZE-CORRECT BODY (retail's
//     exact 1644 bytes): delete the `u16* pCorner` local, `pCorner = ...` and `pCorner++`, and spell the
//     read `g_WorldMapGridTileIds.grid[g_WorldMapGridCornerTileIndices[k]]` again;
//   CD goto + pCorner walk (the park): 98.11 / 1640 / 410 - 1 insn short;
//   the same with `s16* pCorner`: 97.54 / 1640 / 410 (the `lh` spelling loses a row, so the array wants the
//     unsigned pointer even though it is declared s16[]);
//   CD goto + file loop goto (BOTH index form, no pCorner): 97.17 / 1648 / 412;
//   CD pCorner walk + file loop goto = retail's exact asymmetry at retail's exact size (411 / 1644):
//     97.52 / 188 rows - the file loop's goto re-allocates the whole function (the prologue and the
//     free-pass loop move), so retail's asymmetry is not reachable from any source shape tried.
// THE 4 BYTES ARE THE FILE-PATH CORNER LOOP'S PREHEADER, and that is the handle for the next lane: with a
// `for` there, gcc strength-reduces it (`lui s3; addiu s3` + `addiu s3,s3,2` in the back-branch slot) where
// retail has the plain INDEX form (`sll v0,s2,0x1; lui at; addu at,at,v0; lh v0,0(at)`); every spelling that
// produces retail's index form there either leaves the function one instruction short or perturbs the
// allocation. Everything else in the body (the nests, the free pass, the prologue, the tail) still matches
// instruction for instruction apart from the idx-in-$v0 hand-out of rounds 557/607.
// PARKED at the best SIZE-CORRECT body: 97.75% / 1644 bytes = retail's exact .size / 411-411 insns / 130 differing lines.
// ROUND 664 (park lane) re-measured the round-642 park (CD goto + pCorner walk) at 98.11% / 1640 / 410 and
// then measured FOUR more shapes on this body; the park below is now the CD-goto + INDEX form (no pCorner),
// which is the only >=97.75 body that can LINK (the 98.11 one is one instruction short of retail, so it is a
// reading aid, not a candidate). All four runs this round, in order, every one a full diff:
//   corner fetched into a u16 local then indexed (file loop): 97.29 / 1640 / 410 - same size, register map rotates;
//   BOTH corner loops for + index (the round-641 park): 97.46 / 1644 / 411 / 138 rows;
//   BOTH corner loops pCorner walks (CD goto, file for): 96.08 / 1648 / 412 - the file loop's preheader gains
//     lui+addiu and the loop body loses retail's sll, so 4 bytes over and the map rotates (untried before);
//   CD goto + index (this park): 97.75 / 1644 / 411 / 130 rows - reproduces the round-642 number exactly.
// WHAT IS STILL OPEN, unchanged from rounds 557/607/641/642 and now confirmed twice: (1) the nest walk index
// in $v0 where retail has $s0 (pseudo 78, a global allocno with no conflict on $2-$7 and a $v0 hard-reg
// preference - a conflict-set difference, not a preference to remove); (2) the file-path corner loop: retail
// keeps the plain INDEX form there (sll in the bnez slot + lui $at/addu/lh in the body, no preheader hoist),
// which is what a goto back edge gives - but with a goto there the loop also loses retail's rotation and the
// function comes out at 412, and with a for loop.c strength-reduces the corner base into a saved register
// (this park is that file loop: the CD loop is a goto, the file loop is a for). Getting loop.c to decline the
// reduction while keeping the rotation is the remaining handle; nothing in the source spelling tried so far
// (index vs pointer, goto vs for vs both, s16* vs u16*, separate local) separates the two.
// ROUND 706 (park lane) re-measured 97.75 / 1644 bytes = retail's exact .size / 411-411 insns / 130 differing lines, correct code, and CLOSED the shape grid: the 130 rows are exactly three groups and nothing else. (1) EIGHT rows, the nest walk index: retail keeps it in s0 at all four entries (li s0,1 / li s0,73 / li s0,9 / li s0,17 then sll v0,s0,1) and this body has the same single allocno in v0 (li v0,N / sll v0,v0,N); id and the cellPointers element address are in s0/s1 in BOTH bodies, so that hand-out is the whole nest residual. (2) The CD corner loop: retail walks cornerIndices with a pointer biv in s1 (lui/addiu in the preheader, lh v0,0(s1), addiu s1,s1,2 in the bnez slot) and re-forms the tileIds base through lui at/addu at,at,v0/lh %lo(at); this body (goto + index) has the index form there. (3) The file corner loop is the mirror: retail is the INDEX form (sll v0,s2,1 in the preheader AND duplicated in the bnez slot, lui at/addu at,at,v0/lh per iteration, no pointer) while this body's for loop is strength-reduced to a pointer biv (lui/addiu in the preheader, lh v0,0(s3), addiu s3,s3,2 in the slot). Everything else - prologue, save order, free pass, both nest pairs, both div expansions, the tail - is instruction for instruction retail's at retail's size. NEW THIS ROUND, the one shape the round-642/664 grids did not have: CD loop as a for (so loop.c reduces it, retail's shape) PLUS file loop as a goto+index = 97.70 / 1648 bytes / 412-412 insns / 139 rows - ONE INSTRUCTION OVER retail, and the extra is not the file loop's entry test but the tileIds base: with the CD loop under loop.c the reduction drags lui s6/addiu s6 into the preheader and the body reads addu v0,v0,s6 + lh s0,0(v0), where retail re-forms the base through at. So retail has the corner-array reduction WITHOUT the tileIds hoist in the CD loop, a split no for/goto/pointer spelling of this body reached (this also re-reads round 642's 98.11 CD-pCorner body: its 1640 comes from losing that same hoist plus a preheader insn). Not retried, per the notes above: the CD-pCorner 1640/98.11 body (unlinkable), both-goto 1648, CD pCorner + file goto 1644/188 rows, preset grid cdk 75.72 / 2.6.0 does not compile / -O3 = -O2. Below 99 percent so no permuter run per the lane brief.
// ROUND 715 (redo lane): re-measured 97.75% / 1644 bytes = retail's exact .size / 411-411 insns / 130 differing lines, correct code, unchanged. ONE NEW AXIS MEASURED AND CLOSED - the nest walk index allocno: splitting the single `idx` into four per-loop variables (idxA..idxD, disjoint live ranges, one per nest loop) is BYTE-IDENTICAL to the park (97.75 / 1644 / 411 / 130 rows), so gcc unified the four allocnos and the round-607 read stands: the tie is not the variable's whole-function live range. Read the tie off the emitted code instead: retail's `sll v0,s0,0x1` is NOT in place while this body's is `sll v0,v0,0x1`, i.e. idx dies in that shift in BOTH bodies (retail reduces grid[idx] to `addiu s3,s3,2` exactly as this body does) and only the register hand-out differs - so the knob is combine_regs' tie on a dying block-local qty, not the source spelling of the index. Two scored runs this round (baseline + the split), no new best; the remaining 130 rows are the three groups round 706 names (8 idx rows, the CD corner loop, the file corner loop). Not retried, all measured in rounds 642/664/706: for/goto/pointer combos, both-for-index (138 rows), CD-pCorner+file-goto (188 rows), preset grid cdk 75.72 / 2.6.0 does not compile / -O3 = -O2. Park is honest.
// ROUND 741 (park lane): re-measured 97.75% / 1644 bytes = retail's exact .size / 411-411 insns / 130 differing lines, correct code, unchanged. ONE NEW AXIS MEASURED AND CLOSED - the do-while BARRIER lever on the round-706 (CD-loop-as-for + file-loop-as-goto) body, whose only defect is the tileIds base hoist: wrapping the CD corner fetch (`id = g_WorldMapGridTileIds.grid[g_WorldMapGridCornerTileIndices[k]];`) in a one-iteration do-while measures 97.60 / 1648 / 412-412 / 153 rows - the block split does NOT stop loop.c hoisting `lui s6,%hi(g_WorldMapGridTileIds)` into the preheader (still 4 bytes over retail), so a 411-instruction body with retail's CD reduction AND retail's file index form is not reachable through the barrier either. Two scored runs this round (baseline + the barrier), no new best. Park is honest.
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
