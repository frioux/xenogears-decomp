#include "common.h"
#include "main/game.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "world_map/world_map.h"

// Entries of the prim-block table g_WorldMapPrimBlocks points at
#define WORLD_MAP_PRIM_BLOCK_COUNT 256
// CLUT ids the tile palette is built from, one GetClut per entry
#define WORLD_MAP_CLUT_ID_COUNT 16
// Tile vertices in g_WorldMapCloudPositions, one path entry each
#define WORLD_MAP_CLOUD_COUNT 80
// Bit 1 of a primitive code byte: the primitive is drawn semi-transparent
#define WORLD_MAP_PRIM_CODE_SEMI_TRANS 0x2
// The 5x5 window of grid tiles this frame's tile pass fills, and the row stride of the
// level's tile-id table
#define WORLD_MAP_GRID_WINDOW 5
#define WORLD_MAP_GRID_WIDTH 9
// Halfword offset from the scratchpad base at 0x1F800000 to its clut id table
#define WORLD_MAP_SPAD_CLUT_ID_OFFSET 0x34
// A rotated angle is a 12-bit fraction of a turn
#define WORLD_MAP_ANGLE_MASK 0xFFF

extern s32 g_WorldMapLevelIndex;
extern u16 g_WorldMapWaypointModelIds[];
extern u_char* g_WorldMapPrimBlocks;
extern u_char* g_WorldMapCloudPositions;
extern u16 g_WorldMapClutIds[];
extern u_char* g_WorldMapSpritePrims[];
extern u_char* g_WorldMapSpritePrimCopy;
extern u_char* g_WorldMapCloudPrims[];
extern u_char* g_WorldMapCloudPrimCopy;
// Interleaved {parent id, child id} pairs of the sprite-set parent table; the
// pairs are offsets from the level's group base and a parent of -1 ends the list
extern s16 g_WorldMapSpriteSetParentPairs[];
extern u16 g_WorldMapDriftModelIds[];
extern u16 g_WorldMapYawLayerIds[];
extern u16 g_WorldMapYawSecondLayerIds[];
extern u16 g_WorldMapRollLayerIds[];
extern u16 g_WorldMapRollSecondLayerIds[];

extern MATRIX g_WorldMapViewMatrix;
extern MATRIX g_WorldMapIdentityMatrix;
extern s16 g_WorldMapSpritePrimWriteIndex;
extern u32* g_WorldMapRenderContext;
extern u_char* g_WorldMapCloudSteps;
extern s16 g_WorldMapGridCellClipResult[];
extern s16 g_WorldMapGridTileIds[];
extern s32 g_WorldMapPrimPacketIndex;


void WorldMapSetSpriteSetParent(s32 arg0, s32 arg1);
s32 WorldMapSetSceneLayerTPages(s32 arg0);
void WorldMapEmitGridSprites(u8* pSrc, s32 count, u32 arg2, u8* pPrim);

// 0x80-byte slot in the g_WorldMapSlots table
typedef struct {
    /* 0x00 */ u8 pad0[0x20];
    /* 0x20 */ u16 state; // the per-state handler table switches on it
    /* 0x22 */ u8 pad22[0x6];
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ u8 pad34[0x4];
    /* 0x38 */ s32 dirX;
    /* 0x3C */ s32 dirY;
    /* 0x40 */ s32 dirZ;
    /* 0x44 */ u8 pad44[0x6];
    /* 0x4A */ u16 moveSpeed;
    /* 0x4C */ u8 pad4C[0x4];
    /* 0x50 */ WorldMapSlotWork work;
    /* 0x78 */ u8 pad78[0x8];
} WorldMapPlayer; // Size: 0x80

// 0x54-byte scene-layer entry in the g_WorldMapGroups table
typedef struct WorldMapSceneLayer {
    /* 0x00 */ s16 hidden; // nonzero: the sprite-set draw pass skips this entry
    /* 0x02 */ s16 partIndex; // index into the model's parts
    /* 0x04 */ u16 flags; // from the sprite-set definition; indexes g_WorldMapModelRenderModes
    /* 0x06 */ u16 pad6;
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ s32 z;
    /* 0x14 */ s32 pad14;
    /* 0x18 */ SVECTOR rot;
    /* 0x20 */ MATRIX mat;
    /* 0x40 */ u8* pPrimHeader; // header whose +0x4 is the prim count
    /* 0x44 */ u8 pad44[0x4];
    /* 0x48 */ u8* pPrims; // vertex buffer
    /* 0x4C */ u8* pPrimsCopy; // copy destination for pPrims
    /* 0x50 */ struct WorldMapSceneLayer* pParent;
} WorldMapSceneLayer; // Size: 0x54

extern WorldMapPlayer* g_WorldMapSlots;
extern WorldMapSceneLayer* g_WorldMapGroups;


typedef struct {
    /* 0x0 */ s32 offset;
    /* 0x4 */ s32 count;
} WorldMapTableEntry; // Size: 0x8

// 0x10-byte cloud offset entry in the g_WorldMapCloudOffsetsX / g_WorldMapCloudOffsetsZ tables
typedef struct {
    /* 0x0 */ s32 offset;
    /* 0x4 */ s32 pad4;
    /* 0x8 */ s32 pad8;
    /* 0xC */ s32 padC;
} WorldMapCloudOffset; // Size: 0x10

// 0x10-byte cloud position built in g_WorldMapCloudPositions
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 padC;
} WorldMapCloudPosition; // Size: 0x10

// 0x8-byte entry of g_WorldMapCloudSteps and g_WorldMapWaypointHeadings
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 uvSet;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 pad6;
} WorldMapPathEntry; // Size: 0x8

extern WorldMapCloudOffset g_WorldMapCloudOffsetsX[];
extern WorldMapCloudOffset g_WorldMapCloudOffsetsZ[];
extern int rand(void);

// The eight waypoint tiles of the current world map zone, in 1/4096 tile units
extern u16 g_WorldMapWaypointTileX[8];
extern u16 g_WorldMapWaypointTileZ[8];

// 0x20 headings of the waypoint-following model, a ring its followers read behind it.
extern WorldMapPathEntry g_WorldMapWaypointHeadings[];

// 12.4 fixed point world map position
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapPos; // Size: 0xC

extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
extern void WorldMapWrapDeltaScaled(WorldMapPos* p);
s32 WorldMapSetWaypointModelParents(s32 index);
extern s32 WorldMapGetTileDistance(WorldMapPos* p0, WorldMapPos* p1);

void WorldMapSetLayerTPages(WorldMapSceneLayer* pLayer, u8* pSrc, s32 count, s32 abr);

void WorldMapRelocateMapEntryOffsets(void) {
    WorldMapTableEntry* pEntry;
    s32 base;
    s32 i;

    base = (s32)g_WorldMapPrimBlocks;
    pEntry = (WorldMapTableEntry*)g_WorldMapPrimBlocks;
    for (i = 0; i < WORLD_MAP_PRIM_BLOCK_COUNT; i++, pEntry++) {
        if (pEntry->offset != 0) {
            pEntry->offset += base;
        }
    }
    for (i = 0; i < WORLD_MAP_CLUT_ID_COUNT; i++) {
        g_WorldMapClutIds[i] = GetClut(0xF0, i + 0x1F0);
    }
}

// Best: 92.27% (324 bytes = retail's exact size). The ONLY delta is how
// &g_WorldMapSpritePrims is materialised: retail computes it into s0 (lui/addiu), so
// the store of HeapAlloc #1 fills the second call's delay slot (sw v0,0(s0)) and the
// later reload is `lw v1,0(s0)`; we get the assembler's `lui $at / sw v0,sym` macro
// plus a fresh `lui v1 / lw` - the same four instructions, but `li a1,1` takes the
// delay slot instead, which shifts the whole tail. Measured non-solutions, all
// 92.27: `u_char** pp = &g_WorldMapSpritePrims` (declaration initialiser AND
// assigned form), `mem_addr pp = (mem_addr)&g_...` with *(u_char**)pp, and the
// plain symbol below. The 0x200-iteration POLY_FT4 loop and the trailing 0x5000
// copy are byte-exact (the copy must be typed: memcpy of `u_char*` globals emits
// lwl/lwr and scores 60%). WorldMapAllocCloudPrimBuffers shows the identical idiom with
// g_WorldMapCloudPrims. Screen: cdk 92.21, 2.6.0 92.27, best 92.27 here - not
// a compiler miss.
void WorldMapAllocSpritePrimBuffers(void) {
    POLY_FT4* pPrim;
    POLY_FT4* pDst;
    POLY_FT4* pSrc;
    s32 i;

    g_WorldMapSpritePrims[0] = HeapAlloc(0x5000, 1);
    g_WorldMapSpritePrimCopy = HeapAlloc(0x5000, 1);
    pPrim = (POLY_FT4*)g_WorldMapSpritePrims[0];
    for (i = 0; i < 0x200; i++, pPrim++) {
        setPolyFT4(pPrim);
        setRGB0(pPrim, 0x80, 0x80, 0x80);
        pPrim->u0 = 0;
        pPrim->v0 = 0x40;
        pPrim->u1 = 0x1F;
        pPrim->v1 = 0x40;
        pPrim->u2 = 0;
        pPrim->v2 = 0x6F;
        pPrim->u3 = 0x1F;
        pPrim->v3 = 0x6F;
        setClut(pPrim, 0xF0, 0x1FF);
        setTPage(pPrim, 0, 0, 0x380, 0x100);
    }
    pSrc = (POLY_FT4*)g_WorldMapSpritePrims[0];
    pDst = (POLY_FT4*)g_WorldMapSpritePrimCopy;
    memcpy(pDst, pSrc, 0x5000);
}
void WorldMapFreeSpritePrimBuffers(void) {
    HeapFree(g_WorldMapSpritePrimCopy);
    HeapFree(g_WorldMapSpritePrims[0]);
}
// objdiff reads 99.97% / 644 bytes (retail's exact size, 161 insns) and the whole residual is
// splat's hi/lo inference on the clut copy's loop-back `addiu $v1,$v1,2`: it paired that
// addiu with the `lui $v1,0x1F80` above it and printed `%lo(D_1F800002)`, so the expected
// object holds imm 0 plus an R_MIPS_LO16 to the absolute scratchpad symbol and ours holds the
// literal 2 with no relocation. The linked word is 0x24030002 either way (tools/scripts/check_bin.sh
// world_map: OK). What the body needed, after every round up to 442 blamed a compiler split:
// the loop-invariant g_WorldMapRenderContext[0x1C] read hoisted into its own local (that is
// what kept g_WorldMapGridCellClipResult's address out of a sixth callee-saved register and brought the frame
// back to 0x28), `pDst[0x34 + i]` off the scratchpad base instead of `pDst = 0x1F800068`
// (retail stores at 0x68 off 0x1F800000), the origin pair read as an s16 pointer based at
// g_WorldMapGridTileRowOrigin (displacements 0 and -4, i.e. the column is the s16 below the
// row), `pEntry = pTable - (-id)` for retail's in-place `addu v0,v0,s3`, and `row = 0;` before
// the two pointer statements so the preheader emits `move s1,zero` first.
void WorldMapDrawGridSprites(void) {
    WorldMapTableEntry* pEntry;
    WorldMapTableEntry* pTable;
    s16* pRowOrigin;
    u32 otHead;
    u16* pSrc;
    u16* pDst;
    s32 row;
    s32 id;
    s32 i;

    ((SVECTOR*)0x1F800000)->vx = -0x18;
    ((SVECTOR*)0x1F800000)->vy = -0x48;
    ((SVECTOR*)0x1F800000)->vz = 0;
    ((SVECTOR*)0x1F800008)->vx = 0x18;
    ((SVECTOR*)0x1F800008)->vy = -0x48;
    ((SVECTOR*)0x1F800008)->vz = 0;
    ((SVECTOR*)0x1F800010)->vx = -0x18;
    ((SVECTOR*)0x1F800010)->vy = 0;
    ((SVECTOR*)0x1F800010)->vz = 0;
    ((SVECTOR*)0x1F800018)->vx = 0x18;
    ((SVECTOR*)0x1F800018)->vy = 0;
    ((SVECTOR*)0x1F800018)->vz = 0;
    *(MATRIX*)0x1F800028 = g_WorldMapViewMatrix;
    *(MATRIX*)0x1F800048 = g_WorldMapIdentityMatrix;
    RotMatrixZ(-g_WorldMapCameraRot->vz, (MATRIX*)0x1F800048);
    pSrc = g_WorldMapClutIds;
    pDst = (u16*)0x1F800000;
    for (i = 0; i < WORLD_MAP_CLUT_ID_COUNT; i++) {
        pDst[WORLD_MAP_SPAD_CLUT_ID_OFFSET + i] = *pSrc++;
    }
    g_WorldMapSpritePrimWriteIndex = 0;
    row = 0;
    pRowOrigin = &g_WorldMapGridOrigin.vz;
    pTable = (WorldMapTableEntry*)g_WorldMapPrimBlocks;
    for (; row < WORLD_MAP_GRID_WINDOW; row++) {
        for (i = 0; i < WORLD_MAP_GRID_WINDOW; i++) {
            if (g_WorldMapGridCellClipResult[row * WORLD_MAP_GRID_WINDOW + i] == -1) {
                continue;
            }
            // the origin pair is addressed from the row; the column is the s16 below it
            id = g_WorldMapGridTileIds[(row + pRowOrigin[0]) * WORLD_MAP_GRID_WIDTH + i + pRowOrigin[-2]];
            pEntry = (WorldMapTableEntry*)(id * sizeof(WorldMapTableEntry) + (s32)pTable);
            if (pEntry->count != 0) {
                otHead = g_WorldMapRenderContext[0x1C];
                WorldMapEmitGridSprites((u8*)pEntry->offset, pEntry->count, otHead,
                              g_WorldMapSpritePrims[g_WorldMapPrimPacketIndex] + g_WorldMapSpritePrimWriteIndex * 0x28);
            }
        }
    }
}


// The vertices are bumped in the inner for's increment list, and loop 2's random
// distance is spelled with `x` instead of a scratch of its own: both are what put
// s3 = pVertex, s2 = x and s2 = loop 2's distance (the tidy spellings hand s2 to
// pVertex and land 93.98 / 392 / 98), so do not "fix" these two lines.
void WorldMapAllocCloudBuffers(void) {
    WorldMapPathEntry* pPath;
    s32 xoff;
    s32 yoff;
    s32 x;
    s32 y;
    s32 i;
    WorldMapCloudPosition* pVertex;

    g_WorldMapCloudPositions = HeapAlloc(0x500, 0);
    g_WorldMapCloudSteps = HeapAlloc(0x280, 0);
    pVertex = (WorldMapCloudPosition*)g_WorldMapCloudPositions;
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 4; x++) {
            xoff = x << 11;
            yoff = y << 11;
            for (i = 0; i < 5; i++, pVertex++) {
                pVertex->x = (g_WorldMapCloudOffsetsX[i].offset + xoff) << 12;
                pVertex->z = (g_WorldMapCloudOffsetsZ[i].offset + yoff) << 12;
                pVertex->y = ((-(rand() >> 10) << 3) - 0x200) << 12;
            }
        }
    }
    pPath = (WorldMapPathEntry*)g_WorldMapCloudSteps;
    for (i = 0; i < WORLD_MAP_CLOUD_COUNT; i++) {
        x = (rand() & 3) + 1;
        pPath->x = x * 3547;
        pPath->z = -(x << 11);
        pPath->uvSet = rand() & 1;
        pPath++;
    }
}






void WorldMapFreeCloudBuffers(void) {
    HeapFree(g_WorldMapCloudSteps);
    HeapFree(g_WorldMapCloudPositions);
}
// The array form of the extern is deliberate: it is what makes gcc materialise the
// global's ADDRESS into a callee-saved register (retail: lui/addiu into s0, store of
// HeapAlloc #1 in the second call's delay slot, reload through s0) instead of the
// assembler's lui $at / sw %lo(sym) macro. Same lever as WorldMapAllocSpritePrimBuffers above.
void WorldMapAllocCloudPrimBuffers(void) {
    POLY_FT4* pPrim;
    POLY_FT4* pSrc;
    POLY_FT4* pDst;
    s32 i;
    s32 primCode;
    s32 primShade;
    s32 primLen;

    g_WorldMapCloudPrims[0] = HeapAlloc(0x2D00, 1);
    g_WorldMapCloudPrimCopy = HeapAlloc(0x2D00, 1);
    pPrim = (POLY_FT4*)g_WorldMapCloudPrims[0];
    // The three packet values are load-bearing locals: gcc hoists a value that is
    // assigned in the loop into a callee-saved register, which is how retail gets
    // 0x26/9/0x2C into s3/s5/s4 and a 0x30 frame; literals leave one of them as an
    // in-loop li (frame 0x28, 53%).
    primShade = 0x26;
    for (i = 0; i < 0x120; i++, pPrim++) {
        primLen = 9;
        primCode = 0x2C;
        setlen(pPrim, primLen);
        setcode(pPrim, primCode);
        setRGB0(pPrim, primShade, primShade, primShade);
        pPrim->tpage = GetTPage(0, 1, 0x3C0, 0x100);
        pPrim->clut = GetClut(0x130, 0x1FE);
        SetSemiTrans(pPrim, 1);
    }
    pSrc = (POLY_FT4*)g_WorldMapCloudPrims[0];
    pDst = (POLY_FT4*)g_WorldMapCloudPrimCopy;
    memcpy(pDst, pSrc, 0x2D00);
}

void WorldMapFreeCloudPrimBuffers(void) {
    HeapFree(g_WorldMapCloudPrimCopy);
    HeapFree(g_WorldMapCloudPrims[0]);
}

void WorldMapMoveClouds(void) {
    WorldMapCloudPosition* pDst = (WorldMapCloudPosition*)g_WorldMapCloudPositions;
    WorldMapPathEntry* pSrc = (WorldMapPathEntry*)g_WorldMapCloudSteps;
    s32 i;

    for (i = 0; i < WORLD_MAP_CLOUD_COUNT; i++) {
        s32 x = pDst[i].x + pSrc[i].x;
        s32 y = pDst[i].z + pSrc[i].z;

        if (x > 0x1FFFFFF) {
            x -= 0x2000000;
        }
        if (x < 0) {
            x += 0x2000000;
        }
        if (y > 0x1FFFFFF) {
            y -= 0x2000000;
        }
        if (y < 0) {
            y += 0x2000000;
        }
        pDst[i].x = x;
        pDst[i].z = y;
    }
}
// Scratchpad work area of the ground renderer
typedef struct {
    /* 0x000 */ SVECTOR coarseQuads[12];  // three quads drawn near the camera
    /* 0x060 */ SVECTOR midQuads[48];  // twelve quads drawn at middle distance
    /* 0x1E0 */ u16 uv[8];
    /* 0x1F0 */ SVECTOR quad[4];
    /* 0x210 */ VECTOR camera;
    /* 0x220 */ VECTOR cameraTile;
    /* 0x230 */ u32 edge0;
    /* 0x234 */ u32 edge1;
    /* 0x238 */ u32 pad238[2];
    /* 0x240 */ VECTOR origin;
    /* 0x250 */ MATRIX tile;
    /* 0x270 */ MATRIX view;
    /* 0x290 */ MATRIX yaw;
    /* 0x2B0 */ MATRIX product;
    /* 0x2D0 */ s32 step;
    /* 0x2D4 */ s32 flag;
    /* 0x2D8 */ s32 otz;
    /* 0x2DC */ s32 sz[4];
    /* 0x2EC */ SVECTOR* pVert;
    /* 0x2F0 */ s32 primCount;
    /* 0x2F4 */ s32 quadCount;
} WorldMapGroundScratch;

extern void (*g_WorldMapMoveCloudsCallback)(void);
extern SVECTOR g_WorldMapCloudMidVertices[];
extern SVECTOR g_WorldMapCloudCoarseVertices[];
extern u16 g_WorldMapCloudUvs[];

// Any corner inside the screen rectangle
#define WORLD_MAP_QUAD_ON_SCREEN()                                                             \
    (((xy0 & 0xFFFF) < 320 || (xy1 & 0xFFFF) < 320 || (xy2 & 0xFFFF) < 320 ||                  \
      (xy3 & 0xFFFF) < 320) &&                                                                 \
     ((xy0 >> 16) < 216 || (xy1 >> 16) < 216 || (xy2 >> 16) < 216 || (xy3 >> 16) < 216))

// Ordering table depth of the quad: the farthest of its four corners
#define WORLD_MAP_QUAD_DEPTH()                                                                 \
    if (s->sz[0] > s->sz[1]) {                                                                 \
        s->otz = s->sz[0];                                                                     \
    } else {                                                                                   \
        s->otz = s->sz[1];                                                                     \
    }                                                                                          \
    if (s->sz[2] > s->otz) {                                                                   \
        s->otz = s->sz[2];                                                                     \
    } else if (s->sz[3] > s->otz) {                                                            \
        s->otz = s->sz[3];                                                                     \
    }

// PARKED 98.44%, 3960 bytes = retail; register allocation only. From the global-alloc dump: here
// xy0-xy3 have 48 refs over 164-187 insns (priority 12800-14600), above j (6970) and pPrim (4670),
// so they take t1-t3 and t6. Retail gives them t6-t9 in declaration order, below pPrim but above
// the &s->flag pointer (3650): that fits 48 refs over the whole ~520-insn tile loop, i.e. the four
// values are live around the loop, not set afresh in each block. An in/out asm operand makes them
// live from entry, across the calls, and is far worse. k also has to outrank the reduced prim
// pointers (15200 here, about 21100 needed) to get a2. With xy pinned to t6-t9 (diagnostic only) k
// and the near block's y0 shift order are all that is left; k and l stay one variable each (split
// per block is worse). Writing the tile address as i * sizeof(T) + (s32)buf fixes one addu order.
// Ruled out: xy locals scoped to the block, nine spellings of the near block, cx/cz updated in
// place, xy as two 8-byte pairs or an array of four (they go to the stack), as unions or as long.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc9", WorldMapDrawClouds);
#else
void WorldMapDrawClouds(void) {
    WorldMapGroundScratch* s;
    WorldMapCloudPosition* pTile;
    POLY_FT4* pPrim;
    u32 xy0;
    u32 xy1;
    u32 xy2;
    u32 xy3;
    s32 i;
    s32 j;
    s32 k;
    s32 l;
    s32 x1;
    s32 z1;
    u16 uv;

    g_WorldMapMoveCloudsCallback();
    s = (WorldMapGroundScratch*)0x1F800000;
    for (i = 0; i < 48; i++) {
        s->midQuads[i] = g_WorldMapCloudMidVertices[i];
    }
    for (i = 0; i < 12; i++) {
        s->coarseQuads[i] = g_WorldMapCloudCoarseVertices[i];
    }
    for (i = 0; i < 8; i++) {
        s->uv[i] = g_WorldMapCloudUvs[i];
    }
    s->camera.vx = g_WorldMapCameraTarget.vx & 0x1FFFFFF;
    s->camera.vz = g_WorldMapCameraTarget.vz & 0x1FFFFFF;
    s->cameraTile.vx = (g_WorldMapCameraTarget.vx >> 12) & 0x7FF;
    s->cameraTile.vz = (g_WorldMapCameraTarget.vz >> 12) & 0x7FF;
    s->tile = g_WorldMapIdentityMatrix;
    s->view = s->tile;
    s->yaw = s->tile;
    RotMatrixX((g_WorldMapCameraRot->vx + 0x400) / 8, &s->tile);
    RotMatrixY(-g_WorldMapCameraRot->vy, &s->view);
    RotMatrixY(g_WorldMapCameraRot->vy, &s->yaw);
    MulMatrix0(&s->tile, &s->view, &s->product);
    MulMatrix0(&s->yaw, &s->product, &s->tile);
    s->edge0 = (rsin(g_WorldMapCameraRot->vy - 0x169) << 16) |
               (rcos(g_WorldMapCameraRot->vy - 0x169) & 0xFFFF);
    s->edge1 = (rsin(g_WorldMapCameraRot->vy + 0x169) << 16) |
               (rcos(g_WorldMapCameraRot->vy + 0x169) & 0xFFFF);
    s->origin.vx = g_WorldMapPathFrame.eye.vx * 2 + (-rcos(g_WorldMapCameraRot->vy) >> 1);
    s->origin.vz = g_WorldMapPathFrame.eye.vz * 2 + (-rsin(g_WorldMapCameraRot->vy) >> 1);

    pPrim = (POLY_FT4*)g_WorldMapCloudPrims[g_WorldMapPrimPacketIndex];
    s->quadCount = 0;
    s->primCount = 0;
    for (i = 0; i < WORLD_MAP_CLOUD_COUNT; i++) {
        if (s->primCount >= 0xF1) {
            break;
        }
        pTile = (WorldMapCloudPosition*)g_WorldMapCloudPositions + i;
        k = (pTile->x - s->camera.vx) >> 12;
        l = (pTile->z - s->camera.vz) >> 12;
        if (k < -0x1000) {
            k += 0x2000;
        } else if (k >= 0x1000) {
            k -= 0x2000;
        }
        if (l < -0x1000) {
            l += 0x2000;
        } else if (l >= 0x1000) {
            l -= 0x2000;
        }
        l = -l;

        j = ((l - s->origin.vz) << 16) | ((k - s->origin.vx) & 0xFFFF);
        gte_ldsxy3(j, s->edge1, 0);
        gte_nclip();
        gte_stopz(&s->flag);
        if (s->flag > 0) {
            continue;
        }
        j = ((l - s->origin.vz) << 16) | ((k - s->origin.vx) & 0xFFFF);
        gte_ldsxy3(0, s->edge0, j);
        gte_nclip();
        gte_stopz(&s->flag);
        if (s->flag > 0) {
            continue;
        }

        s->tile.t[0] = k;
        s->tile.t[1] = ((WorldMapCloudPosition*)g_WorldMapCloudPositions)[i].y >> 12;
        s->tile.t[2] = l;
        gte_SetRotMatrixRows_gpr(&g_WorldMapViewMatrix);
        gte_ldclmv(&s->tile);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv(&s->view);
        gte_ldclmv((char*)&s->tile + 2);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv((char*)&s->view + 2);
        gte_ldclmv((char*)&s->tile + 4);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv((char*)&s->view + 4);
        gte_SetTransMatrix_gpr(&g_WorldMapViewMatrix);
        gte_ldlv0(&s->tile.t[0]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&s->view.t[0]);
        gte_SetRotMatrixRows_gpr(&s->view);
        gte_SetTransMatrix_gpr(&s->view);

        s->quad[0].vx = s->quad[0].vy = s->quad[0].vz = 0;
        gte_ldv0(&s->quad[0]);
        gte_rtps();
        s->step = ((WorldMapPathEntry*)g_WorldMapCloudSteps)[i].uvSet * 4;
        gte_stflg(&s->flag);
        if (s->flag & 0x7F85E000) {
            continue;
        }
        gte_stsz(&s->sz[0]);

        if (s->sz[0] >= 0x581) {
            s->pVert = s->coarseQuads;
            for (j = 0; j < 3; j++) {
                gte_ldv3c(s->pVert);
                gte_rtpt();
                uv = s->uv[s->step++];
                gte_stflg(&s->flag);
                if (!(s->flag & 0x80000000)) {
                    gte_stsxy3_val(xy0, xy1, xy2);
                    gte_ldv0(s->pVert + 3);
                    gte_rtps();
                    gte_stflg(&s->flag);
                    if (!(s->flag & 0x80000000)) {
                        gte_stsxy2_val(xy3);
                        if (WORLD_MAP_QUAD_ON_SCREEN()) {
                            gte_stsz4c(&s->sz[0]);
                            WORLD_MAP_QUAD_DEPTH();
                            if (s->otz >= 0xD01) {
                                break;
                            }
                            gte_addPrimFT4((u_long*)g_WorldMapRenderContext[0x1C] + (s->otz >> 4), pPrim);
                            *(u32*)&pPrim->x0 = xy0;
                            *(u32*)&pPrim->x1 = xy1;
                            *(u32*)&pPrim->x2 = xy2;
                            *(u32*)&pPrim->x3 = xy3;
                            *(u16*)&pPrim->u0 = uv;
                            *(u16*)&pPrim->u1 = uv | 0x3F;
                            *(u16*)&pPrim->u2 = uv | 0x3F00;
                            *(u16*)&pPrim->u3 = uv | 0x3F3F;
                            pPrim++;
                            s->primCount++;
                            if (s->otz >= 0xB01) {
                                break;
                            }
                        }
                    }
                }
                s->pVert += 4;
                s->quadCount++;
            }
        } else if (s->sz[0] >= 0x401) {
            s->pVert = s->midQuads;
            for (j = 0; j < 3; j++) {
                for (k = 0; k < 4; k++) {
                    gte_ldv3c(s->pVert);
                    gte_rtpt();
                    uv = s->uv[j + s->step] + ((k & 2) << 12) + ((k & 1) << 5);
                    gte_stflg(&s->flag);
                    if (!(s->flag & 0x80000000)) {
                        gte_stsxy3_val(xy0, xy1, xy2);
                        gte_ldv0(s->pVert + 3);
                        gte_rtps();
                        gte_stflg(&s->flag);
                        if (!(s->flag & 0x80000000)) {
                            gte_stsxy2_val(xy3);
                            if (WORLD_MAP_QUAD_ON_SCREEN()) {
                                gte_stsz4c(&s->sz[0]);
                                WORLD_MAP_QUAD_DEPTH();
                                gte_addPrimFT4((u_long*)g_WorldMapRenderContext[0x1C] + (s->otz >> 4), pPrim);
                                *(u32*)&pPrim->x0 = xy0;
                                *(u32*)&pPrim->x1 = xy1;
                                *(u32*)&pPrim->x2 = xy2;
                                *(u32*)&pPrim->x3 = xy3;
                                *(u16*)&pPrim->u0 = uv;
                                *(u16*)&pPrim->u1 = uv | 0x1F;
                                *(u16*)&pPrim->u2 = uv | 0x1F00;
                                *(u16*)&pPrim->u3 = uv | 0x1F1F;
                                pPrim++;
                                s->primCount++;
                            }
                        }
                    }
                    s->pVert += 4;
                    s->quadCount++;
                }
            }
        } else {
            for (j = 0; j < 3; j++) {
                s16 x0 = s->coarseQuads[0].vx;
                s16 z0 = s->coarseQuads[0].vz;
                s16 y0 = s->coarseQuads[0].vy;

                s->quad[0].vx = s->quad[2].vx = x0;
                s->quad[0].vz = s->quad[1].vz = z0;
                k = x0 + 0x180;
                l = z0 - 0x180;
                s->quad[1].vx = s->quad[3].vx = k;
                s->quad[2].vz = s->quad[3].vz = l;
                s->quad[0].vy = s->quad[1].vy = s->quad[2].vy = s->quad[3].vy = y0 - j * 8;
                gte_ldv0(&s->quad[0]);
                gte_rtps();
                gte_stflg(&s->flag);
                if (s->flag & 0x7F85E000) {
                    continue;
                }
                gte_ldv3c(&s->quad[1]);
                gte_rtpt();
                gte_stflg(&s->flag);
                if (s->flag & 0x7F85E000) {
                    continue;
                }
                for (k = 0; k < 4; k++) {
                    for (l = 0; l < 4; l++) {
                        s16 cx = s->coarseQuads[0].vx + l * 0x60;
                        s16 cz = s->coarseQuads[0].vz - k * 0x60;

                        x1 = cx + 0x60;
                        z1 = cz - 0x60;
                        s->quad[0].vx = s->quad[2].vx = cx;
                        s->quad[0].vz = s->quad[1].vz = cz;
                        s->quad[1].vx = s->quad[3].vx = x1;
                        s->quad[2].vz = s->quad[3].vz = z1;
                        gte_ldv3c(&s->quad[0]);
                        gte_rtpt();
                        uv = s->uv[j + s->step] + ((k << 12) + (l << 4));
                        gte_stflg(&s->flag);
                        if (!(s->flag & 0x7F85E000)) {
                            gte_stsxy3_val(xy0, xy1, xy2);
                            gte_ldv0(&s->quad[3]);
                            gte_rtps();
                            gte_stflg(&s->flag);
                            if (!(s->flag & 0x7F85E000)) {
                                gte_stsxy2_val(xy3);
                                if (WORLD_MAP_QUAD_ON_SCREEN()) {
                                    gte_stsz4c(&s->sz[0]);
                                    WORLD_MAP_QUAD_DEPTH();
                                    gte_addPrimFT4((u_long*)g_WorldMapRenderContext[0x1C] + (s->otz >> 4), pPrim);
                                    *(u32*)&pPrim->x0 = xy0;
                                    *(u32*)&pPrim->x1 = xy1;
                                    *(u32*)&pPrim->x2 = xy2;
                                    *(u32*)&pPrim->x3 = xy3;
                                    *(u16*)&pPrim->u0 = uv;
                                    *(u16*)&pPrim->u1 = uv | 0xF;
                                    *(u16*)&pPrim->u2 = uv | 0xF00;
                                    *(u16*)&pPrim->u3 = uv | 0xF0F;
                                    pPrim++;
                                    s->primCount++;
                                }
                            }
                        }
                        s->quadCount++;
                    }
                }
            }
        }
    }
}
#endif
s32 WorldMapInitSlotAngleStep8(s32 index) {
    WorldMapPlayer* pSlot = &g_WorldMapSlots[index];

    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.step0 = 8;
    return 1;
}
s32 WorldMapUpdateSlotRotationMatrices(s32 index) {
    WorldMapPlayer* pSlot = &g_WorldMapSlots[index];
    SVECTOR* pVec0 = (SVECTOR*)0x1F8000A0;
    SVECTOR* pVec1 = (SVECTOR*)0x1F8000A8;
    WorldMapSceneLayer* pLayers;
    u16 angle;

    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pLayers = g_WorldMapGroups;
    pVec1->vx = 0;
    pVec0->vx = 0;
    pVec0->vy = pLayers[12].rot.vy;
    pVec1->vy = pLayers[14].rot.vy;
    angle = pSlot->work.spin.angle0;
    pVec1->vz = angle;
    pVec0->vz = angle;
    RotMatrix(pVec0, &pLayers[12].mat);
    RotMatrix(pVec1, &pLayers[14].mat);
    return 1;
}
s32 WorldMapInitSceneLayerRollStep(s32 index) {
    WorldMapPlayer* pSlot = &g_WorldMapSlots[index];

    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.step0 = 8;
    return 1;
}
s32 WorldMapUpdateSceneLayerRollMatrices(s32 index) {
    WorldMapPlayer* pSlot = &g_WorldMapSlots[index];
    WorldMapSceneLayer* pLayers = g_WorldMapGroups;
    s32 entryIndex = g_WorldMapLevelIndex * 2;
    s32 index1 = g_WorldMapRollLayerIds[entryIndex];
    s32 index2 = g_WorldMapRollSecondLayerIds[entryIndex];
    SVECTOR* pVec0 = (SVECTOR*)0x1F8000A0;
    SVECTOR* pVec1 = (SVECTOR*)0x1F8000A8;
    WorldMapSceneLayer* pLayer1;
    WorldMapSceneLayer* pLayer2;
    u16 angle;
    long tmp[2]; // unused: reproduces retail's 0x20-byte stack frame

    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pLayer1 = &pLayers[index1];
    pVec1->vx = 0;
    pVec0->vx = 0;
    pVec0->vy = pLayer1->rot.vy;
    pLayer2 = &pLayers[index2];
    pVec1->vy = pLayer2->rot.vy;
    angle = pSlot->work.spin.angle0;
    pVec1->vz = angle;
    pVec0->vz = angle;
    RotMatrix(pVec0, &pLayer1->mat);
    RotMatrix(pVec1, &pLayer2->mat);
    return 1;
}
void WorldMapSetLayerTPages(WorldMapSceneLayer* pLayer, u8* pSrc, s32 count, s32 abr) {
    long tmp[2]; // unused: reproduces retail's 0x30-byte stack frame
    POLY_FT4* pPrim;
    s32 rows = count;
    s32 tpageAbr = abr;
    s32 i = 0;

    if (rows > 0) {
        pPrim = (POLY_FT4*)pSrc;
        do {
            pPrim->tpage = GetTPage(0, tpageAbr, 0x1A0, 0xA0);
            pPrim->code |= WORLD_MAP_PRIM_CODE_SEMI_TRANS;
            pPrim++;
        } while (++i < rows);
    }
    memcpy(pLayer->pPrimsCopy, pLayer->pPrims, rows * sizeof(POLY_FT4));
}
s32 WorldMapInitSceneLayerYawStep(s32 index) {
    WorldMapPlayer* pSlot = &g_WorldMapSlots[index];

    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.step0 = 0x10;
    WorldMapSetSceneLayerTPages(index);
    return 1;
}
s32 WorldMapSetSceneLayerTPages(s32 index) {
    WorldMapSceneLayer* pLayers = g_WorldMapGroups;
    WorldMapSceneLayer* pLayer1;
    WorldMapSceneLayer* pLayer2;
    s32 entryIndex;
    long tmp[2]; // unused: reproduces retail's 0x10-byte stack slot

    entryIndex = g_WorldMapLevelIndex * 2;
    pLayer1 = &pLayers[g_WorldMapYawLayerIds[entryIndex]];
    pLayer2 = &pLayers[g_WorldMapYawSecondLayerIds[entryIndex]];
    WorldMapSetLayerTPages(pLayer1, pLayer1->pPrims, ((u16*)pLayer1->pPrimHeader)[2], 3);
    WorldMapSetLayerTPages(pLayer2, pLayer2->pPrims, ((u16*)pLayer2->pPrimHeader)[2], 3);
    return 1;
}
s32 WorldMapUpdateSceneLayerYawMatrices(s32 index) {
    WorldMapPlayer* pSlot = &g_WorldMapSlots[index];
    WorldMapSceneLayer* pLayers = g_WorldMapGroups;
    s32 entryIndex = g_WorldMapLevelIndex * 2;
    s32 index1 = g_WorldMapYawLayerIds[entryIndex];
    s32 index2 = g_WorldMapYawSecondLayerIds[entryIndex];
    SVECTOR* pVec0 = (SVECTOR*)0x1F8000A0;
    SVECTOR* pVec1 = (SVECTOR*)0x1F8000A8;
    WorldMapSceneLayer* pLayer1 = &pLayers[index1];
    WorldMapSceneLayer* pLayer2;
    u16 angle;
    long tmp[2]; // unused: reproduces retail's 0x20-byte stack frame

    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pVec1->vz = 0;
    pVec0->vz = 0;
    pVec1->vx = 0;
    pVec0->vx = 0;
    angle = pSlot->work.spin.angle0;
    pVec1->vy = angle;
    pVec0->vy = angle;
    pLayer2 = &pLayers[index2];
    RotMatrix(pVec0, &pLayer1->mat);
    RotMatrix(pVec1, &pLayer2->mat);
    return 1;
}

void WorldMapBuildBasisMatrix(VECTOR* pVec, VECTOR* pWork, MATRIX* pMat) {
    pWork->vz = 0;
    pWork->vx = 0;
    pWork->vy = 0x1000;
    OuterProduct12(pWork, pVec, pWork);
    VectorNormal(pWork, pWork);
    pMat->m[0][0] = pWork->vx;
    pMat->m[0][1] = pWork->vy;
    pMat->m[0][2] = pWork->vz;
    OuterProduct12(pVec, pWork, pWork);
    VectorNormal(pWork, pWork);
    pMat->m[1][0] = pWork->vx;
    pMat->m[1][1] = pWork->vy;
    pMat->m[1][2] = pWork->vz;
    pMat->m[2][0] = pVec->vx;
    pMat->m[2][1] = pVec->vy;
    pMat->m[2][2] = pVec->vz;
    TransposeMatrix(pMat, pMat);
}

s32 WorldMapInitWaypointSlot(s32 index) {
    WorldMapPlayer* pSlot;
    WorldMapSceneLayer* pLayer;
    WorldMapPos* pPos;
    s32 tileIndex;
    s32 dist;
    s32 i;

    tileIndex = g_WorldMapWaypointModelIds[g_WorldMapLevelIndex];
    WorldMapSetWaypointModelParents(index);
    pSlot = &g_WorldMapSlots[index];
    pPos = (WorldMapPos*)0x1F800000;
    pSlot->moveSpeed = 0x4000;
    pLayer = &g_WorldMapGroups[tileIndex];
    pSlot->state = 0;
    if (g_GameState.fieldScriptMemory[0] < 0xCD) {
        pSlot->x = 0xD80000;
        pSlot->z = 0x7280000;
        pLayer->mat = g_WorldMapIdentityMatrix;
        pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
    } else {
        if (g_GameState.playerSlotInitCount == 0) {
            g_GameState.playerSlotInitCount++;
            pSlot->work.waypoint.index = 0;
            pSlot->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] << 12;
            pSlot->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] << 12;
            pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        } else {
            pSlot->work.waypoint.index = g_GameState.playerTileIndex;
            pSlot->x = g_GameState.playerMapPosX << 12;
            pSlot->z = g_GameState.playerMapPosZ << 12;
            pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        }
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] << 12;
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] << 12;
        dist = abs(WorldMapGetTileDistance(&pSlot->x, pPos));
        if (dist < 8) {
            pSlot->work.waypoint.index = (pSlot->work.waypoint.index + 1) & 7;
        }
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] - (pSlot->x >> 12);
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] - (pSlot->z >> 12);
        pPos->y = 0;
        WorldMapWrapDeltaScaled(pPos);
        VectorNormal((VECTOR*)pPos, (VECTOR*)pPos);
        for (i = 0; i < 32; i++) {
            g_WorldMapWaypointHeadings[i].x = pPos->x;
            g_WorldMapWaypointHeadings[i].z = pPos->z;
        }
        pSlot->work.waypoint.headingReadIndex = 1;
        pSlot->work.waypoint.headingWriteIndex = 0;
        pSlot->dirX = g_WorldMapWaypointHeadings[1].x;
        pSlot->dirZ = g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingReadIndex].z;
        pSlot->dirY = 0;
    }
    return 1;
}

s32 WorldMapSetWaypointModelParents(s32 index) {
    s32 value = g_WorldMapWaypointModelIds[g_WorldMapLevelIndex];

    WorldMapSetSpriteSetParent(value, value - 4);
    WorldMapSetSpriteSetParent(value, value - 3);
    WorldMapSetSpriteSetParent(value, value - 2);
    WorldMapSetSpriteSetParent(value, value - 1);
    return 1;
}
void WorldMapWrapPosition(WorldMapPos* p);
void WorldMapExtractRotationFromMatrix(MATRIX* pMtx, SVECTOR* pRot);
void WorldMapInitSpriteGroupSprites(s32 arg0, void* pSrc, void* pRot);
void WorldMapDeactivateSpriteGroup(s32 arg0);
void WorldMapQueueZoneEntry(s32 arg0, s32* pVec, s32 arg2, s32 arg3);

// 99.92% and byte-identical (check_bin OK): the two differing rows are splat's
// symbol names for the scratchpad addends (expected/ holds `addiu s0,s4,%lo(D_1F800150)`
// where this body folds the same 0x150 into the immediate), and naming the symbols in C
// costs a `lui`+`addiu` each. Two spellings here are load-bearing: the pPos assignment
// comes first (that alone took the body from 96.81 to 99.75 by letting retail's `lui s4`
// and the g_WorldMapSlots load sit in the prologue, and it is what leaves v0 live for the
// branch-delay `addu s2`), and the sprite-group call passes its scratchpad address as
// `(u32)pPos | 0xA0` because retail encodes `ori a1,s4,0xA0` there.
s32 WorldMapUpdateWaypointSlot(s32 index) {
    WorldMapPlayer* pSlot;
    WorldMapSceneLayer* pLayer;
    WorldMapPos* pPos;
    WorldMapPos* pSlotPos;
    SVECTOR* pRot;
    s32 tileIndex;
    s32 tileDist;
    s32 dist;

    pPos = (WorldMapPos*)0x1F800000;
    tileIndex = g_WorldMapWaypointModelIds[g_WorldMapLevelIndex];
    pSlot = &g_WorldMapSlots[index];
    pLayer = &g_WorldMapGroups[tileIndex];
    if (g_GameState.fieldScriptMemory[0] < 0xCD) {
        pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        pLayer->x = pSlot->x >> 12;
        pLayer->y = pSlot->y >> 12;
        pLayer->z = pSlot->z >> 12;
    } else {
        pSlotPos = (WorldMapPos*)&pSlot->x;
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] << 12;
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] << 12;
        tileDist = WorldMapGetTileDistance(pSlotPos, pPos);
        if (tileDist < 0) {
            tileDist = -tileDist;
        }
        if (tileDist < 8) {
            pSlot->work.waypoint.index = (pSlot->work.waypoint.index + 1) & 7;
        }
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] - (pSlot->x >> 12);
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] - (pSlot->z >> 12);
        pPos->y = 0;
        WorldMapWrapDeltaScaled(pPos);
        VectorNormal((VECTOR*)pPos, (VECTOR*)pPos);
        pSlot->dirX = ((pPos->x + pSlot->dirX * 63) << 6) >> 12;
        pSlot->dirZ = ((pPos->z + pSlot->dirZ * 63) << 6) >> 12;
        VectorNormal((VECTOR*)&pSlot->dirX, (VECTOR*)&pSlot->dirX);
        g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingWriteIndex].x = pSlot->dirX;
        g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingWriteIndex].z = pSlot->dirZ;
        pSlot->work.waypoint.headingWriteIndex = (pSlot->work.waypoint.headingWriteIndex + 1) & 0x1F;
        pPos->x = pSlot->dirX;
        pPos->y = pSlot->dirY;
        pPos->z = -pSlot->dirZ;
        WorldMapBuildBasisMatrix((VECTOR*)pPos, (VECTOR*)0x1F800010, (MATRIX*)0x1F8000F0);
        pLayer->mat = *(MATRIX*)0x1F8000F0;
        pSlot->x += g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingReadIndex].x * ((s16)pSlot->moveSpeed >> 12);
        pSlot->z += g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingReadIndex].z * ((s16)pSlot->moveSpeed >> 12);
        pSlot->work.waypoint.headingReadIndex = (pSlot->work.waypoint.headingReadIndex + 1) & 0x1F;
        WorldMapWrapPosition(pSlotPos);
        pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        pLayer->x = pSlot->x >> 12;
        pLayer->y = pSlot->y >> 12;
        pLayer->z = pSlot->z >> 12;
        pPos->x = *(u16*)&g_GameState.scriptPosX - (pSlot->x >> 12);
        pPos->z = *(u16*)&g_GameState.scriptPosZ - (pSlot->z >> 12);
        pPos->y = g_GameState.scriptPosY;
        WorldMapWrapDeltaScaled(pPos);
        dist = SquareRoot0(pPos->x * pPos->x + pPos->z * pPos->z);
        if (dist < 0x100 && pPos->y >= -0xBF) {
            pSlot->moveSpeed = 0;
        } else if (dist < 0x300 && pPos->y >= -0xBF) {
            pSlot->moveSpeed -= 0x100;
            if ((s16)pSlot->moveSpeed < 0) {
                pSlot->moveSpeed = 0;
            }
        } else {
            pSlot->moveSpeed += 0x200;
            if ((s16)pSlot->moveSpeed > 0x4000) {
                pSlot->moveSpeed = 0x4000;
            }
        }
        if ((s16)pSlot->moveSpeed >= 0x1001) {
            pRot = (SVECTOR*)((u8*)pPos + 0xA0);
            pRot->vx = pLayer->x;
            pRot->vy = pLayer->y;
            pRot->vz = pLayer->z;
            TransposeMatrix(&pLayer->mat, (MATRIX*)((u8*)pPos + 0x150));
            WorldMapExtractRotationFromMatrix((MATRIX*)((u8*)pPos + 0x150), (SVECTOR*)((u8*)pPos + 0xA8));
            // the scratchpad's low half is zero, so `|` is the offset retail encodes with ori
            WorldMapInitSpriteGroupSprites(0x13, (SVECTOR*)((u32)pPos | 0xA0), (SVECTOR*)((u8*)pPos + 0xA8));
        } else {
            WorldMapDeactivateSpriteGroup(0x13);
        }
    }
    g_GameState.playerMapPosX = pSlot->x >> 12;
    g_GameState.playerMapPosZ = pSlot->z >> 12;
    g_GameState.playerTileIndex = pSlot->work.waypoint.index;
    pPos->x = pSlot->x;
    pPos->y = pSlot->y + 0x30000;
    pPos->z = pSlot->z;
    WorldMapQueueZoneEntry(index, (s32*)pPos, 0x80, 0xB0);
    return 1;
}
s32 WorldMapInitDriftModelSlot(s32 index) {
    WorldMapPlayer* pSlot;

    WorldMapSetDriftModelParents();
    pSlot = &g_WorldMapSlots[index];
    pSlot->work.spin.step0 = 4;
    pSlot->state = 0;
    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.angle1 = 0;
    pSlot->work.spin.step1 = 0xC;
    if (g_GameState.playerPlaced == 0) {
        g_GameState.playerPlaced++;
        pSlot->x = 0;
        pSlot->y = 0xFFD80000;
        pSlot->z = 0x4800000;
    } else {
        s32 mapX = *(s16*)&g_GameState.mapPosX;
        u32 fracX = g_GameState.mapPosXFraction;

        pSlot->y = 0xFFD80000;
        pSlot->x = mapX * 0x1000 + fracX;
        pSlot->z = *(s16*)&g_GameState.mapPosZ * 0x1000 + g_GameState.mapPosZFraction;
    }
    pSlot->dirZ = 0xB50;
    pSlot->dirX = 0xB50;
    pSlot->dirY = 0;
    pSlot->moveSpeed = 1;
    g_GameState.mapPosXFraction = pSlot->x;
    g_GameState.mapPosX = pSlot->x >> 12;
    g_GameState.mapPosZFraction = pSlot->z;
    g_GameState.mapPosZ = pSlot->z >> 12;
    return 1;
}

s32 WorldMapSetDriftModelParents(void) {
    s32 base = g_WorldMapDriftModelIds[g_WorldMapLevelIndex];
    s32 i = 0;

    while (g_WorldMapSpriteSetParentPairs[i * 2] != -1) {
        WorldMapSetSpriteSetParent(base + g_WorldMapSpriteSetParentPairs[i * 2], base + g_WorldMapSpriteSetParentPairs[i * 2 + 1]);
        i++;
    }
    return 1;
}
// Four-word position quad copied whole out of the scratchpad
 typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} WorldMapPos4; // Size: 0x10

// One entry of the g_WorldMapGroups table (stride 0x54); this unit only touches the
// position quad and the matrix a rotation step propagates down the entry chain.
typedef struct {
    /* 0x00 */ u8 pad0[0x8];
    /* 0x08 */ WorldMapPos4 pos;
    /* 0x18 */ u8 pad18[0x8];
    /* 0x20 */ MATRIX matrix;
    /* 0x40 */ u8 pad40[0x14];
} WorldMapEntry; // Size: 0x54

s32 WorldMapUpdateDriftModelSlot(s32 index) {
    WorldMapPlayer* pSlot;
    WorldMapEntry* pEntries;
    WorldMapEntry* pParent;
    WorldMapEntry* pEntry;
    WorldMapPos* pPos;
    WorldMapPos* pSlotPos;
    SVECTOR* pRot;
    s32 tileIndex;
    s32 dist;

    pSlot = &g_WorldMapSlots[index];
    tileIndex = g_WorldMapDriftModelIds[g_WorldMapLevelIndex];
    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pSlot->work.spin.angle1 = (pSlot->work.spin.angle1 + pSlot->work.spin.step1) & WORLD_MAP_ANGLE_MASK;
    // the two Y-rotation source vectors, in scratchpad
    pRot = (SVECTOR*)0x1F8000A0;
    pRot[0].vz = 0;
    pRot[0].vx = 0;
    pRot[0].vy = pSlot->work.spin.angle0;
    pRot[1].vz = 0;
    pRot[1].vx = 0;
    pRot[1].vy = pSlot->work.spin.angle1;
    RotMatrixYXZ(pRot, (MATRIX*)0x1F8000F0);
    RotMatrixYXZ(pRot + 1, (MATRIX*)0x1F800110);
    // the global is re-read per copy run: one pointer local makes gcc CSE the load
    // and hand the base to a register retail does not use
    pEntries = (WorldMapEntry*)(tileIndex * sizeof(WorldMapEntry) + (u32)g_WorldMapGroups);
    pEntries[5].matrix = *(MATRIX*)0x1F8000F0;
    pParent = (WorldMapEntry*)(tileIndex * sizeof(WorldMapEntry) + (u32)g_WorldMapGroups);
    pParent[3].matrix = *(MATRIX*)0x1F800110;
    pParent[2].matrix = pParent[3].matrix;
    pParent[1].matrix = pParent[2].matrix;
    pParent[0].matrix = pParent[1].matrix;
    pPos = (WorldMapPos*)0x1F800000;
    pPos->x = *(u16*)&g_GameState.scriptPosX - (pSlot->x >> 12);
    pPos->z = *(u16*)&g_GameState.scriptPosZ - (pSlot->z >> 12);
    pPos->y = g_GameState.scriptPosY;
    WorldMapWrapDeltaScaled(pPos);
    dist = SquareRoot0(pPos->x * pPos->x + pPos->z * pPos->z);
    if (dist < 0x300 && pPos->y < -0x240) {
        pSlot->moveSpeed = 0;
    } else {
        pSlot->moveSpeed = 1;
    }
    pSlotPos = (WorldMapPos*)&pSlot->x;
    pSlot->x += pSlot->dirX * (s16)pSlot->moveSpeed;
    pSlot->z += pSlot->dirZ * (s16)pSlot->moveSpeed;
    WorldMapWrapPosition(pSlotPos);
    pPos->x = pSlot->x >> 12;
    pPos->y = pSlot->y >> 12;
    pPos->z = pSlot->z >> 12;
    pEntry = (WorldMapEntry*)(tileIndex * sizeof(WorldMapEntry) + (u32)g_WorldMapGroups);
    pEntry[12].pos = *(WorldMapPos4*)pPos;
    WorldMapQueueZoneEntry(index, (s32*)pSlotPos, 0x180, 0xC0);
    g_GameState.mapPosXFraction = pSlot->x;
    g_GameState.mapPosX = pSlot->x >> 12;
    g_GameState.mapPosZFraction = pSlot->z;
    g_GameState.mapPosZ = pSlot->z >> 12;
    return 1;
}


