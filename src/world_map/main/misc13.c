#include "common.h"

#include "psyq/libgpu.h"
#include "psyq/libgte.h"

// Same sentinel as include/main/game.h's WORLD_MAP_AREA_NONE (this unit does not include
// game.h); duplicated here so the name is used, not the literal.
#define WORLD_MAP_AREA_NONE (-1)

// An angle is a 4096-step turn counter, and every sum of angles is wrapped back
// into it. Owned by include/main/game.h (identical value); this unit does not
// include it.
#define WORLD_MAP_ANGLE_MASK 0xFFF
// The quarter turn WorldMapBuildDirectionFromPositions adds to ratan2's result
// (which is measured from +x) before rcos/rsin take it.
#define WORLD_MAP_ANGLE_QUARTER_TURN 0x400


// One 16-byte row of the world map tile-kind table. The kinds are read as s16
// pairs over the byte row; a s16 member makes gcc re-form the base address.
typedef struct {
    /* 0x0 */ u8 kind[16];
} WorldMapTileKindRow; // Size: 0x10

// A display-list tag word followed by the rest of a 0x28-byte packet.
typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u8 pad4[0x24];
} WorldMapPrim; // Size: 0x28

// One tile spans WORLD_MAP_TILE_SIZE world-position units; the same define lives in
// include/main/game.h, which this unit does not include.
// WorldMapPos is 12.4 fixed point, so a tile is WORLD_MAP_TILE_SIZE << 12 of those
// (the 0x800000 the wrap functions add, and the 2047 WorldMapGetTileEntry masks to).
#define WORLD_MAP_TILE_SIZE 2048
// A tile cell is four zones of 9x9 sub-cells, each sub-cell a 4-byte record; the zone
// grid is WORLD_MAP_TILE_ZONE_WIDTH wide, which is the row stride WorldMapGetTileEntry
// multiplies the sub-cell row by.
#define WORLD_MAP_TILE_ZONE_COUNT 4
// The quadrant index WorldMapGetTileEntry builds for WorldMapTileCell.zones: the low bit
// selects the far half of the tile in x, bit 1 the far half in z.
#define WORLD_MAP_TILE_ZONE_X_HALF 0x1
#define WORLD_MAP_TILE_ZONE_Z_HALF 0x2
#define WORLD_MAP_TILE_ZONE_WIDTH 9
#define WORLD_MAP_TILE_ZONE_CELLS (WORLD_MAP_TILE_ZONE_WIDTH * WORLD_MAP_TILE_ZONE_WIDTH)
#define WORLD_MAP_TILE_CELL_RECORD_SIZE 4
// A tile is WORLD_MAP_TILE_SUBCELLS x WORLD_MAP_TILE_SUBCELLS sub-cells, which is the
// row length of WorldMapTileCell.values and the reason WorldMapGetTileValue packs the
// two sub-cell indices into one index as 4-bit fields.
#define WORLD_MAP_TILE_SUBCELLS 16
// The shape field of a tile cell value: the low nibble WorldMapGetTileShape
// returns, which WorldMapGetTileHalfIndex indexes the per-shape tables with.
#define WORLD_MAP_TILE_SHAPE_MASK 0xF
// WorldMapWrapDelta/Scaled treat a position delta larger than eight tiles as a wrap and
// move it by the map's span; the same eight tiles in both position forms.
#define WORLD_MAP_WRAP_DELTA_TILES 8

// The four grid-corner heights the tile quad interpolates between: one SVECTOR per
// corner at scratchpad 0x1F8000A0, whose vy is that corner's grid height.
#define WORLD_MAP_TILE_POS ((SVECTOR*)0x1F8000A0)

// The scratchpad block the tile geometry is built in: the three VECTOR slots at the
// base (the edge vectors and their normal) and, at 0xA0, the corner heights the quad
// phase stores.
typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad;
} WorldMapTileCorner; // Size: 0x8

typedef struct {
    /* 0x000 */ VECTOR edges[3];
    /* 0x030 */ u8 pad30[0x70];
    /* 0x0A0 */ WorldMapTileCorner cornerHeight[4];
} WorldMapTileGridScratch; // Size: 0xC0

#define WORLD_MAP_TILE_EDGES ((VECTOR*)0x1F800000)

// World map tile cell: the zone grids (0x510 bytes, where WorldMapGetTileValue
// reads its values at) followed by the sub-cell values.
typedef struct {
    /* 0x000 */ u8 zones[WORLD_MAP_TILE_ZONE_COUNT * WORLD_MAP_TILE_ZONE_CELLS * WORLD_MAP_TILE_CELL_RECORD_SIZE];
    /* 0x510 */ s16 values[WORLD_MAP_TILE_SUBCELLS * WORLD_MAP_TILE_SUBCELLS];
} WorldMapTileCell; // Size: 0x710

// 12.4 fixed point world map position. y is the plane height read back by
// WorldMapGetTilePlaneHeight; WorldMapGetTileValue only reads x and z.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapPos; // Size: 0xC

// WorldMapMenuSlot.state values, followed by WorldMapUpdateAreaNameString: the slot's
// string holds nothing yet, or it holds the current area's name.
#define WORLD_MAP_SLOT_STATE_EMPTY 0
#define WORLD_MAP_SLOT_STATE_NAMED 1

// One slot of the world map slot table g_WorldMapSlots, as the area-name string work
// reads it. state is 0 while the slot's string holds nothing and 1 once it holds the
// current area's name, which is areaId; WorldMapUpdateAreaNameString follows both.
typedef struct {
    /* 0x00 */ u8 pad0[0x20];
    /* 0x20 */ s16 state;
    /* 0x22 */ u8 pad22[0x2E];
    /* 0x50 */ s32 areaId;
    /* 0x54 */ u8 pad54[0x2C];
} WorldMapMenuSlot; // Size: 0x80

// Bit 7 of a zone cell's flags byte: the cell is the "up" corner of its quad, so its
// height is the one the plane normal and the interpolation are measured from.
#define WORLD_MAP_ZONE_CELL_UP_CORNER 0x80

// One 4-byte record of a tile's zone grid, which WorldMapGetTileEntry points at.
// height is that zone cell's terrain height.
typedef struct {
    /* 0x0 */ s8 height;
    /* 0x1 */ u8 flags; // WORLD_MAP_ZONE_CELL_UP_CORNER marks the quad's up corner
    /* 0x2 */ u8 pad2;
    /* 0x3 */ u8 groupBits;
} WorldMapTileZoneCell; // Size: 0x4

// One 0x10-byte row of the per-tile-shape axis table at g_WorldMapTileShapeAxis (the same
// bytes as g_WorldMapCameraPathHeightsMode7 + 0x28, which another unit reads as a
// plain s16 array): the x/z direction a position is projected on. g_WorldMapTileDiagonalAxes
// is two rows of the same shape.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ u8 pad4[4];
    /* 0x8 */ s32 z;
    /* 0xC */ u8 padC[4];
} WorldMapTileShapeAxis; // Size: 0x10

extern void SystemStringFree(void* pString);
extern s32 WorldMapGetTileValue(WorldMapPos* p);
extern u8* WorldMapGetTileEntry(s32 x, s32 z);
extern long SquareRoot0(long a);
extern long ratan2(long y, long x);
extern int rcos(int a);
extern int rsin(int a);

// The world map frame render context g_WorldMapRenderContext points at: partial view of the
// two ordering table heads it fills each frame (the same view misc4.c and misc7.c
// declare); a head's first word is the packet this unit's g_WorldMapAreaNamePanelPrim entry links in.
typedef struct {
    /* 0x00 */ u8 pad0[0x70];
    /* 0x70 */ WorldMapPrim *pOt[2];
} WorldMapRenderContext; // partial view

extern u8 g_WorldMapAreaNameString[];
extern u8 g_WorldMapMode4AreaNameString[];
extern WorldMapTileKindRow g_WorldMapTileKindTable[];
extern WorldMapTileShapeAxis g_WorldMapTileShapeAxis[];
extern s32 g_WorldMapWaveAngle;
extern s32 g_WorldMapWavePhase;
extern WorldMapTileShapeAxis g_WorldMapTileDiagonalAxes[2];
extern WorldMapTileCell* g_WorldMapTileCellPointers[];
extern s32 g_WorldMapTileShapeHalfAxis[];
extern s32 g_WorldMapTileShapeHalfAxisZ[];
extern s32 g_WorldMapTileShapeHalfOrigin[];
extern s32 g_WorldMapTileShapeHalfOriginZ[];
extern s32 g_WorldMapTileColumns;
extern s32 g_WorldMapTileRows;
extern s16 g_WorldMapAreaId;
extern u16 g_WorldMapAreaNamePanelFlags;
extern u8 D_8009D500;
extern s32 SystemStringInit(void* pString, s16 a, s16 b, s16 c, s16 d, s16 e, s16 f);
extern void WorldMapBuildTilePlaneNormal(WorldMapPos* p, s32 x, s32 z);
extern s32 WorldMapInterpolatePlaneHeight(WorldMapPos* p0, WorldMapPos* p1, WorldMapPos* p2);
extern void SystemStringResetIfIdle(void* pString);
extern void SystemStringPushBuffer(void* pString, void* pData);
extern void func_80034888(void* pString, u32 unk, u32 arg);
extern u8* GetStringEntry(u8* pData, s32 index);
extern u8* g_WorldMapSlots;
extern WorldMapRenderContext* g_WorldMapRenderContext;
extern u8* g_WorldMapStringTable;
extern s32 g_WorldMapPrimPacketIndex;
extern s16 g_WorldMapMode4AreaId;
extern POLY_FT4 g_WorldMapAreaNamePanelPrim[];
extern u8 D_8009BDCC;
extern u16 GetTPage(int tp, int abr, int x, int y);
extern u16 GetClut(int x, int y);
extern void SetSemiTrans(void* p, int abe);


s32 WorldMapInitAreaNameString(void) {
    u8* pBuffer;

    pBuffer = g_WorldMapAreaNameString;
    g_WorldMapAreaId = WORLD_MAP_AREA_NONE;
    SystemStringInit(pBuffer, 0x3C0, 0x180, 0xA0, 0x78, 0x20, 1);
    D_8009D500 = 8;
    g_WorldMapAreaNamePanelFlags |= 2;
    SystemStringResetIfIdle(pBuffer);
    return 1;
}

s32 WorldMapUpdateAreaNameString(s32 index) {
    WorldMapMenuSlot* pSlot;

    pSlot = (WorldMapMenuSlot*)(g_WorldMapSlots + index * sizeof(WorldMapMenuSlot));
    switch (pSlot->state) {
    case WORLD_MAP_SLOT_STATE_EMPTY:
        if (g_WorldMapAreaId != WORLD_MAP_AREA_NONE) {
            SystemStringResetIfIdle(g_WorldMapAreaNameString);
            SystemStringPushBuffer(g_WorldMapAreaNameString, GetStringEntry(g_WorldMapStringTable, g_WorldMapAreaId));
            pSlot->state = WORLD_MAP_SLOT_STATE_NAMED;
            pSlot->areaId = g_WorldMapAreaId;
        }
        break;
    case WORLD_MAP_SLOT_STATE_NAMED:
        if (g_WorldMapAreaId == WORLD_MAP_AREA_NONE) {
            SystemStringResetIfIdle(g_WorldMapAreaNameString);
            pSlot->state = WORLD_MAP_SLOT_STATE_EMPTY;
        } else if (g_WorldMapAreaId != pSlot->areaId) {
            SystemStringResetIfIdle(g_WorldMapAreaNameString);
            SystemStringPushBuffer(g_WorldMapAreaNameString, GetStringEntry(g_WorldMapStringTable, g_WorldMapAreaId));
            pSlot->areaId = g_WorldMapAreaId;
        }
        break;
    }
    func_80034888(g_WorldMapAreaNameString, (u32)g_WorldMapRenderContext->pOt[0], (u32)g_WorldMapPrimPacketIndex);
    return 1;
}

void WorldMapFreeAreaNameString(void) {
    SystemStringFree(g_WorldMapAreaNameString);
}

s32 WorldMapInitMode4AreaNameString(void) {
    // The array-typed alias keeps one address register across the read-modify-write.
    extern u16 g_WorldMapMode4AreaNamePanelFlags[] __asm__("g_WorldMapAreaNamePanelFlags");
    u16 flags;

    g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
    SystemStringInit(g_WorldMapMode4AreaNameString, 0x3C0, 0x18D, 0xA0, 0x78, 0x20, 4);
    flags = g_WorldMapMode4AreaNamePanelFlags[0];
    D_8009BDCC = 8;
    g_WorldMapMode4AreaNamePanelFlags[0] = flags | 2;
    SystemStringResetIfIdle(g_WorldMapMode4AreaNameString);
setPolyFT4(g_WorldMapAreaNamePanelPrim);
setXYWH(g_WorldMapAreaNamePanelPrim, 0x98, 0x70, 0x90, 0x44);
setUVWH(g_WorldMapAreaNamePanelPrim, 0x80, 0, 0x7F, 0x3F);
setRGB0(g_WorldMapAreaNamePanelPrim, 0x80, 0x80, 0x80);
g_WorldMapAreaNamePanelPrim->tpage = GetTPage(0, 0, 0x380, 0x100);
g_WorldMapAreaNamePanelPrim->clut = GetClut(0x130, 0x1E4);
    SetSemiTrans(g_WorldMapAreaNamePanelPrim, 1);
    g_WorldMapAreaNamePanelPrim[1] = g_WorldMapAreaNamePanelPrim[0];
    return 1;
}

// Twin of WorldMapUpdateAreaNameString above, over the Mode 4 area-name string and
// slot id, plus the addPrim that links the name panel into the ordering table.
// addPrim is load-bearing: the two P_TAG read-modify-writes spelled by hand measure 99.58%
// (same 118 instructions) by putting the 0xFFFFFF mask in $a3 where retail has $a1, and
// the macro's addr:24 bitfield write is what materialises that mask before the
// g_WorldMapRenderContext load. Do not expand it.
s32 WorldMapUpdateMode4AreaNameString(s32 index) {
    WorldMapMenuSlot* pSlot;

    pSlot = (WorldMapMenuSlot*)(g_WorldMapSlots + index * sizeof(WorldMapMenuSlot));
    switch (pSlot->state) {
    case WORLD_MAP_SLOT_STATE_EMPTY:
        if (g_WorldMapMode4AreaId != WORLD_MAP_AREA_NONE) {
            SystemStringResetIfIdle(g_WorldMapMode4AreaNameString);
            SystemStringPushBuffer(g_WorldMapMode4AreaNameString, GetStringEntry(g_WorldMapStringTable, g_WorldMapMode4AreaId));
            pSlot->state = WORLD_MAP_SLOT_STATE_NAMED;
            pSlot->areaId = g_WorldMapMode4AreaId;
        }
        break;
    case WORLD_MAP_SLOT_STATE_NAMED:
        if (g_WorldMapMode4AreaId == WORLD_MAP_AREA_NONE) {
            SystemStringResetIfIdle(g_WorldMapMode4AreaNameString);
            pSlot->state = WORLD_MAP_SLOT_STATE_EMPTY;
        } else if (g_WorldMapMode4AreaId != pSlot->areaId) {
            SystemStringResetIfIdle(g_WorldMapMode4AreaNameString);
            SystemStringPushBuffer(g_WorldMapMode4AreaNameString, GetStringEntry(g_WorldMapStringTable, g_WorldMapMode4AreaId));
            pSlot->areaId = g_WorldMapMode4AreaId;
        }
        break;
    }
    func_80034888(g_WorldMapMode4AreaNameString, (u32)g_WorldMapRenderContext->pOt[0], (u32)g_WorldMapPrimPacketIndex);
    if (pSlot->state == WORLD_MAP_SLOT_STATE_NAMED) {
        addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapAreaNamePanelPrim[g_WorldMapPrimPacketIndex]);
    }
    return 1;
}

void WorldMapFreeMode4AreaNameString(void) {
    SystemStringFree(g_WorldMapMode4AreaNameString);
}

/* best 92.23% (380 bytes = retail's 380; 92 instructions = retail's 92; frame 40 and
   the saved set s0-s4 identical). What closed 65.59 -> 92.23, all measured:
   - The pixel loop is a GOTO loop: `j = 0; if (j < 0x100) { scan: ...; j++; if (j <
     0x100) goto scan; }`. Without a LOOP_BEG note loop.c no longer hoists the three
     invariant products fr*t / fg*t / fb*t into the row loop, which was the whole
     24-byte / 6-insn gap. 65.59 -> 87.76.
   - `full = 0x1000;` is its own local assigned before the outer loop and the weight is
     `s = full - t` inside it: loop.c hoists the constant into the preheader and
     global-alloc gives it callee-saved s2 (`li s2,4096` / `subu t3,s2,t1`), retail's
     shape. As the literal `0x1000 - t` it stays a per-row caller-saved `li v0,4096`
     (87.92). 87.76 -> 92.11.
   - Loop increments written j++, pIn++, pOut++ (retail's order). 92.11 -> 92.23.
   Residual is one whole-function register mirror, not a spelling: retail keeps i in t7,
   j in t4 and pOut in t5 (its prologue `move t5,a1` survives) and so has a1/t6/t2/t0/
   v1/s4 free for the three product pairs and the OR accumulator; this body coalesces
   pOut into the a1 parameter and shifts everything (i=t5, j=t3, t=t0, s=t2, fg=a0,
   accumulator=v1). Retail also fills the last lhu's load delay with `srl a1,a1,0xf`
   where this body emits a nop - that nop plus retail's extra `move` is why the sizes
   agree. Retail's OR order (mask, R, G, B) IS this body's.
   Tried, all still 380 bytes / 92 insns / 92.23: the OR chain into a named `u16 out`
   local; pOut assigned before the factor loads instead of after; `s = t; s = full - s;`;
   `u16*` vs `u8*` parameters. Permuter 4 min -j 2: PERMUTER_BETTER base=881 best=602,
   but its candidate reuses the `full` variable for the blue channel inside the loop (a
   second row would then compute s from blue), so it is wrong code - rejected.
   Not a preset question: gcc-2.7.2-cdk 72.72, -G0 92.23 (same body).
   Round 616 re-measured, all at 380 bytes / 92 insns / 92.23 unless said otherwise:
   the `i = 0; while (i < count)` outer form is byte-identical to the `for` (so the
   while form is not how retail gets its `move t7,zero` into the `blez` delay slot);
   the inner loop as `for (j = 0; j < 0x100; j++, pIn++, pOut++)` is 69.76% / 364
   bytes / 89 insns - it loses the product hoist, so the goto loop is load-bearing;
   a named single-use copy of the destination (`pPixel = pOut; *pPixel = ...`), which
   is retail's `move t5,a1`, is copy-propagated away; putting the R term first in the
   OR chain (`R | mask` instead of `mask | R`) reads 93.23% but at 368 bytes / 89 insns
   - it too drops the hoist, so the higher score is the worse body.
   NAMED CAUSE: retail's `move t5,a1` is a parm home, and gcc only puts a loop-live
   pseudo in a register other than its parm's when local-alloc has already taken that
   register for a loop-body pseudo; here the mult results land in t8/t7/t6/t4/t1 (and
   the OR accumulator in v1) where retail has a1/t6/t2/t0/v1/a0 - a local-vs-global
   allocator order tie that no C spelling has moved. Permuter this round: base=881
   best=612 (1963 iterations, 241 s); the candidate is a `new_var = pOut` copy plus an
   identical-in-both-arms `if (s) {...} else {...}` block barrier, and its codegen is a
   different shape again (frame 32, s0/a0 swapped, still no copy), so no lead.
   Earlier rounds' measurements on the pre-goto bodies: pFactors[k] inline in the pixel
   loop 65.81, products into a u32 accumulator 65.59, t*fr order 65.59, s32 fr/fg/fb
   locals 61.69, u8 factor locals 60.22, volatile destination 65.59 with the hoist still
   present, gcc-2.6.0 58.52, gcc-2.7.2-cdk did not compile them. */

// Writes count shades of the 256-colour palette pSrc to pDst, each one a step nearer the tint
// in pFactors. Colour 0 is the transparent one and is copied as it is.
void WorldMapBuildFadedCluts(u8* pSrc, u8* pDst, s32 count, u8* pFactors) {
    s32 i;
    s32 j;
    u32 t;
    CVECTOR rgb;
    u16* pIn;
    u16* pOut;
    s32 tintR;
    s32 tintG;
    s32 tintB;
    u32 r;
    u32 g;
    u32 b;
    u32 stp;

    tintR = pFactors[0];
    tintG = pFactors[1];
    tintB = pFactors[2];
    pOut = (u16*)pDst;
    for (i = 0; i < count; i++) {
        t = (i << 12) / count;
        pIn = (u16*)pSrc;
        for (j = 0; j < 0x100; j++, pIn++, pOut++) {
            if (*pIn == 0) {
                *pOut = *pIn;
            } else {
                rgb.r = (*pIn & 0x1F) << 3;
                rgb.g = (*pIn >> 2) & 0xF8;
                rgb.b = (*pIn >> 7) & 0xF8;
                stp = *pIn & 0x8000;
                r = (rgb.r * (0x1000 - t) + tintR * t) >> 15;
                g = (rgb.g * (0x1000 - t) + tintG * t) >> 15;
                b = (rgb.b * (0x1000 - t) + tintB * t) >> 15;
                *pOut = stp | r | (g << 5) | (b << 10);
            }
        }
    }
}














void WorldMapWrapPosition(WorldMapPos* p) {
    if (p->x >= g_WorldMapTileColumns * (WORLD_MAP_TILE_SIZE << 12)) {
        p->x -= g_WorldMapTileColumns * (WORLD_MAP_TILE_SIZE << 12);
    }
    if (p->x < 0) {
        p->x += g_WorldMapTileColumns * (WORLD_MAP_TILE_SIZE << 12);
    }
    if (p->z >= g_WorldMapTileRows * (WORLD_MAP_TILE_SIZE << 12)) {
        p->z -= g_WorldMapTileRows * (WORLD_MAP_TILE_SIZE << 12);
    }
    if (p->z < 0) {
        p->z += g_WorldMapTileRows * (WORLD_MAP_TILE_SIZE << 12);
    }
}

void WorldMapWrapPositionScaled(WorldMapPos* p) {
    if (p->x >= g_WorldMapTileColumns * WORLD_MAP_TILE_SIZE) {
        p->x -= g_WorldMapTileColumns * WORLD_MAP_TILE_SIZE;
    }
    if (p->x < 0) {
        p->x += g_WorldMapTileColumns * WORLD_MAP_TILE_SIZE;
    }
    if (p->z >= g_WorldMapTileRows * WORLD_MAP_TILE_SIZE) {
        p->z -= g_WorldMapTileRows * WORLD_MAP_TILE_SIZE;
    }
    if (p->z < 0) {
        p->z += g_WorldMapTileRows * WORLD_MAP_TILE_SIZE;
    }
}

void WorldMapWrapDelta(WorldMapPos* p) {
    if (p->x < -(WORLD_MAP_WRAP_DELTA_TILES * (WORLD_MAP_TILE_SIZE << 12))) {
        p->x += g_WorldMapTileColumns * (WORLD_MAP_TILE_SIZE << 12);
    } else if (p->x > WORLD_MAP_WRAP_DELTA_TILES * (WORLD_MAP_TILE_SIZE << 12)) {
        p->x -= g_WorldMapTileColumns * (WORLD_MAP_TILE_SIZE << 12);
    }
    if (p->z < -(WORLD_MAP_WRAP_DELTA_TILES * (WORLD_MAP_TILE_SIZE << 12))) {
        p->z += g_WorldMapTileRows * (WORLD_MAP_TILE_SIZE << 12);
    } else if (p->z > WORLD_MAP_WRAP_DELTA_TILES * (WORLD_MAP_TILE_SIZE << 12)) {
        p->z -= g_WorldMapTileRows * (WORLD_MAP_TILE_SIZE << 12);
    }
}

void WorldMapWrapDeltaScaled(WorldMapPos* p) {
    if (p->x < -(WORLD_MAP_WRAP_DELTA_TILES * WORLD_MAP_TILE_SIZE)) {
        p->x += g_WorldMapTileColumns * WORLD_MAP_TILE_SIZE;
    } else if (p->x > WORLD_MAP_WRAP_DELTA_TILES * WORLD_MAP_TILE_SIZE) {
        p->x -= g_WorldMapTileColumns * WORLD_MAP_TILE_SIZE;
    }
    if (p->z < -(WORLD_MAP_WRAP_DELTA_TILES * WORLD_MAP_TILE_SIZE)) {
        p->z += g_WorldMapTileRows * WORLD_MAP_TILE_SIZE;
    } else if (p->z > WORLD_MAP_WRAP_DELTA_TILES * WORLD_MAP_TILE_SIZE) {
        p->z -= g_WorldMapTileRows * WORLD_MAP_TILE_SIZE;
    }
}

s32 WorldMapInterpolatePlaneHeight(WorldMapPos* p0, WorldMapPos* p1, WorldMapPos* p2) {
    p0->y = (-(p2->x * (p0->x - p1->x)) - p2->z * (p0->z - p1->z)) / p2->y;
    p0->y += p1->y;
    return p0->y;
}
u8* WorldMapGetTileEntry(s32 x, s32 z) {
    s16 idx;
    s16 zone;
    s16 sub;

    idx = (z >> 20) / 8 * g_WorldMapTileColumns + (x >> 20) / 8;
    x = (x >> 12) & (WORLD_MAP_TILE_SIZE - 1);
    z = (z >> 12) & (WORLD_MAP_TILE_SIZE - 1);
    zone = 0;
    if (x >= WORLD_MAP_TILE_SIZE / 2) {
        zone = WORLD_MAP_TILE_ZONE_X_HALF;
        x -= WORLD_MAP_TILE_SIZE / 2;
    }
    if (z >= WORLD_MAP_TILE_SIZE / 2) {
        zone |= WORLD_MAP_TILE_ZONE_Z_HALF;
        z -= WORLD_MAP_TILE_SIZE / 2;
    }
    sub = (z >> 4) / 8 * WORLD_MAP_TILE_ZONE_WIDTH + (x >> 4) / 8;
    return g_WorldMapTileCellPointers[idx]->zones +
           zone * (WORLD_MAP_TILE_ZONE_CELLS * WORLD_MAP_TILE_CELL_RECORD_SIZE) + sub * WORLD_MAP_TILE_CELL_RECORD_SIZE;
}
// Tile plane normal from the four zone-cell heights around the cell containing
// (x, z). The two edge vectors and their cross product are built in scratchpad at
// 0x1F800000 as absolute stores; pScratch/pEdge are deliberately the same value in
// two variables, because the second copy is what makes gcc keep the base in a saved
// register across the two calls (one variable is 95.81%).
void WorldMapBuildTilePlaneNormal(WorldMapPos* pNormal, s32 x, s32 z) {
    WorldMapTileZoneCell* pCell;
    VECTOR* pEdge;
    VECTOR* pScratch;
    s32 sum;

    pScratch = (VECTOR*)0x1F800000;
    pCell = (WorldMapTileZoneCell*)WorldMapGetTileEntry(x, z);
    // the quotients replace the parameters: retail keeps them in the parameters'
    // own registers.
    x = (u16)(x / 8);
    z = (u16)(z / 8);
    // sum picks which of the two edge pairs of the quad the position is nearer: the
    // cell's up-corner flag selects which of the table's two diagonal axes the
    // position is measured against.
    // it is written as a negated term so the compiler emits retail's negu+mult+addu.
    if (pCell->flags & WORLD_MAP_ZONE_CELL_UP_CORNER) {
        sum = x * g_WorldMapTileDiagonalAxes[1].x + (-z) * g_WorldMapTileDiagonalAxes[1].z;
        if (sum < 0) {
            *(s32*)0x1F800000 = 0x10;
            *(s32*)0x1F800008 = -0x10;
            *(s32*)0x1F800010 = 0;
            *(s32*)0x1F800018 = -0x10;
            *(s32*)0x1F800004 = pCell[WORLD_MAP_TILE_ZONE_WIDTH + 1].height - pCell[0].height;
            *(s32*)0x1F800014 = pCell[WORLD_MAP_TILE_ZONE_WIDTH].height - pCell[0].height;
        } else {
            *(s32*)0x1F800000 = 0x10;
            *(s32*)0x1F800010 = 0x10;
            *(s32*)0x1F800008 = 0;
            *(s32*)0x1F800018 = -0x10;
            *(s32*)0x1F800004 = pCell[1].height - pCell[0].height;
            *(s32*)0x1F800014 = pCell[WORLD_MAP_TILE_ZONE_WIDTH + 1].height - pCell[0].height;
        }
    } else {
        sum = (x - 0x10000) * g_WorldMapTileDiagonalAxes[0].x + (-z) * g_WorldMapTileDiagonalAxes[0].z;
        if (sum < 0) {
            *(s32*)0x1F800000 = -0x10;
            *(s32*)0x1F800008 = -0x10;
            *(s32*)0x1F800010 = -0x10;
            *(s32*)0x1F800018 = 0;
            *(s32*)0x1F800004 = pCell[WORLD_MAP_TILE_ZONE_WIDTH].height - pCell[1].height;
            *(s32*)0x1F800014 = pCell[0].height - pCell[1].height;
        } else {
            *(s32*)0x1F800000 = 0;
            *(s32*)0x1F800008 = -0x10;
            *(s32*)0x1F800010 = -0x10;
            *(s32*)0x1F800018 = -0x10;
            *(s32*)0x1F800004 = pCell[WORLD_MAP_TILE_ZONE_WIDTH + 1].height - pCell[1].height;
            *(s32*)0x1F800014 = pCell[WORLD_MAP_TILE_ZONE_WIDTH].height - pCell[1].height;
        }
    }
    pEdge = pScratch;
    OuterProduct0(pEdge + 1, pEdge, pEdge + 2);
    VectorNormal(pEdge + 2, (VECTOR*)pNormal);
}
s32 WorldMapGetTilePlaneHeight(s32 x, s32 z) {
    WorldMapPos a;
    WorldMapPos b;
    WorldMapPos c;
    WorldMapTileZoneCell* pCell;

    pCell = (WorldMapTileZoneCell*)WorldMapGetTileEntry(x, z);
    a.x = (u16)(x / 8);
    a.z = -(u16)(z / 8);
    if (pCell->flags & WORLD_MAP_ZONE_CELL_UP_CORNER) {
        b.x = 0;
        b.z = 0;
        b.y = pCell->height << 12;
    } else {
        b.x = 0x10000;
        b.z = 0;
        b.y = pCell[1].height << 12;
    }
    WorldMapBuildTilePlaneNormal(&c, x, z);
    WorldMapInterpolatePlaneHeight(&a, &b, &c);
    return a.y << 3;
}

s32 WorldMapGetWaveHeight(s32 x, s32 z) {
    WorldMapTileZoneCell* pCell;
    WorldMapTileGridScratch* pScratch;
    s32 xa;
    s32 za;
    s32 x0;
    s32 z0;
    s32 angle;
    s32 phase;
    s32 sum;
    s32 subX;
    s32 subZ;

    pCell = (WorldMapTileZoneCell*)WorldMapGetTileEntry(x, z);
    pScratch = (WorldMapTileGridScratch*)0x1F800000;
    xa = ((u32)x >> 19) % 8;
    x0 = xa << 9;
    za = ((u32)z >> 19) % 8;
    z0 = za << 9;

    angle = g_WorldMapWaveAngle + x0;
    phase = (rcos(g_WorldMapWavePhase + z0) << 4) >> 3;
    WORLD_MAP_TILE_POS[0].vy = (rcos(angle) * phase >> 20) + (pCell[0].height * 8);

    xa = xa + 1;
    xa <<= 9;
    angle = g_WorldMapWaveAngle + xa;
    phase = (rcos(g_WorldMapWavePhase + z0) << 4) >> 3;
    WORLD_MAP_TILE_POS[1].vy = (rcos(angle) * phase >> 20) + (pCell[1].height * 8);

    za = za + 1;
    za <<= 9;
    angle = g_WorldMapWaveAngle + x0;
    phase = (rcos(g_WorldMapWavePhase + za) << 4) >> 3;
    WORLD_MAP_TILE_POS[2].vy = (rcos(angle) * phase >> 20) + (pCell[9].height * 8);

    angle = g_WorldMapWaveAngle + xa;
    phase = (rcos(g_WorldMapWavePhase + za) << 4) >> 3;
    WORLD_MAP_TILE_POS[3].vy = (rcos(angle) * phase >> 20) + (pCell[10].height * 8);

    subX = (u16)(x / 8);
    subZ = (u16)(z / 8);
    if (pCell->flags & WORLD_MAP_ZONE_CELL_UP_CORNER) {
        sum = subX * g_WorldMapTileDiagonalAxes[1].x + (-subZ) * g_WorldMapTileDiagonalAxes[1].z;
        if (sum < 0) {
            WORLD_MAP_TILE_EDGES[0].vx = 0x80;
            WORLD_MAP_TILE_EDGES[0].vz = -0x80;
            WORLD_MAP_TILE_EDGES[1].vx = 0;
            WORLD_MAP_TILE_EDGES[1].vz = -0x80;
            WORLD_MAP_TILE_EDGES[0].vy = WORLD_MAP_TILE_POS[3].vy - WORLD_MAP_TILE_POS[0].vy;
            WORLD_MAP_TILE_EDGES[1].vy = WORLD_MAP_TILE_POS[2].vy - WORLD_MAP_TILE_POS[0].vy;
        } else {
            WORLD_MAP_TILE_EDGES[0].vx = 0x80;
            WORLD_MAP_TILE_EDGES[1].vx = 0x80;
            WORLD_MAP_TILE_EDGES[0].vz = 0;
            WORLD_MAP_TILE_EDGES[1].vz = -0x80;
            WORLD_MAP_TILE_EDGES[0].vy = WORLD_MAP_TILE_POS[1].vy - WORLD_MAP_TILE_POS[0].vy;
            WORLD_MAP_TILE_EDGES[1].vy = WORLD_MAP_TILE_POS[3].vy - WORLD_MAP_TILE_POS[0].vy;
        }
    } else {
        sum = (subX - 0x10000) * g_WorldMapTileDiagonalAxes[0].x + (-subZ) * g_WorldMapTileDiagonalAxes[0].z;
        if (sum < 0) {
            WORLD_MAP_TILE_EDGES[0].vx = -0x80;
            WORLD_MAP_TILE_EDGES[0].vz = -0x80;
            WORLD_MAP_TILE_EDGES[1].vx = -0x80;
            WORLD_MAP_TILE_EDGES[1].vz = 0;
            WORLD_MAP_TILE_EDGES[0].vy = WORLD_MAP_TILE_POS[2].vy - WORLD_MAP_TILE_POS[1].vy;
            WORLD_MAP_TILE_EDGES[1].vy = WORLD_MAP_TILE_POS[0].vy - WORLD_MAP_TILE_POS[1].vy;
        } else {
            WORLD_MAP_TILE_EDGES[0].vx = 0;
            WORLD_MAP_TILE_EDGES[0].vz = -0x80;
            WORLD_MAP_TILE_EDGES[1].vx = -0x80;
            WORLD_MAP_TILE_EDGES[1].vz = -0x80;
            WORLD_MAP_TILE_EDGES[0].vy = WORLD_MAP_TILE_POS[3].vy - WORLD_MAP_TILE_POS[1].vy;
            WORLD_MAP_TILE_EDGES[1].vy = WORLD_MAP_TILE_POS[2].vy - WORLD_MAP_TILE_POS[1].vy;
        }
    }
    OuterProduct0(pScratch->edges + 1, pScratch->edges, pScratch->edges + 2);
    VectorNormal(pScratch->edges + 2, pScratch->edges);
    pScratch->edges[1].vx = (x >> 12) & 0x7F;
    pScratch->edges[1].vz = -((z >> 12) & 0x7F);
    if (pCell->flags & 0x80) {
        setVector(&pScratch->edges[2], 0, (s16)pScratch->cornerHeight[0].vy, 0);
    } else {
        setVector(&pScratch->edges[2], 0x80, (s16)pScratch->cornerHeight[1].vy, 0);
    }
    WorldMapInterpolatePlaneHeight((WorldMapPos*)&pScratch->edges[1], (WorldMapPos*)&pScratch->edges[2], (WorldMapPos*)pScratch->edges);
    return pScratch->edges[1].vy << 12;
}




















s32 WorldMapGetTileValue(WorldMapPos* p) {
    s16 idx;
    s32 sub;
    WorldMapTileCell* pCell;
    s16* pValue;

    idx = ((p->z >> 20) / 8) * g_WorldMapTileColumns + (p->x >> 20) / 8;
    pCell = g_WorldMapTileCellPointers[idx];
    sub = (((p->z & ((WORLD_MAP_TILE_SIZE - 1) << 12)) >> 19) << 4) |
          ((p->x & ((WORLD_MAP_TILE_SIZE - 1) << 12)) >> 19);
    pValue = pCell->values;
    return pValue[sub];
}

s32 WorldMapGetTileHalfIndex(WorldMapPos* p) {
    s32 n;
    s32 k;
    s32 dx;
    s32 dz;
    s32 sum;

    n = WorldMapGetTileValue(p);
    k = (n & WORLD_MAP_TILE_SHAPE_MASK) * 4;
    dx = (u16)(p->x / 8) - g_WorldMapTileShapeHalfOrigin[k];
    dz = (u16)(p->z / 8) - g_WorldMapTileShapeHalfOriginZ[k];
    sum = (dx * g_WorldMapTileShapeHalfAxis[k] >> 12) + (dz * g_WorldMapTileShapeHalfAxisZ[k] >> 12);
    if (sum > 0) {
        return ((u32)n >> 4) & 7;
    }
    return ((u32)n >> 7) & 7;
}

s32 WorldMapGetTileShape(WorldMapPos* p) {
    return WorldMapGetTileValue(p) & WORLD_MAP_TILE_SHAPE_MASK;
}

s32 WorldMapGetTileAttrBits10To15(WorldMapPos* p) {
    return ((u32)WorldMapGetTileValue(p) << 16) >> 26;
}

s32 WorldMapGetTileGroup(WorldMapPos* p) {
    WorldMapTileZoneCell* pCell;

    pCell = (WorldMapTileZoneCell*)WorldMapGetTileEntry(p->x, p->z);
    return (pCell->groupBits >> 2) & 0xF;
}

s16 WorldMapGetTileKindValue(s16 row, s16 col) {
    return *(s16*)&g_WorldMapTileKindTable[row].kind[col * 2];
}

s32 WorldMapGetTileShapeAxisDirection(WorldMapPos* p, WorldMapPos* pPos, WorldMapPos* pOut) {
    s16 k;
    s32 sum;

    k = WorldMapGetTileShape(p);
    sum = pPos->x * g_WorldMapTileShapeAxis[k].x + pPos->z * g_WorldMapTileShapeAxis[k].z;
    if (sum == 0) {
        pOut->x = pPos->x;
        pOut->z = pPos->z;
        return 0;
    }
    if (sum < 0) {
        pOut->x = -g_WorldMapTileShapeAxis[k].x;
        pOut->z = -g_WorldMapTileShapeAxis[k].z;
    } else {
        pOut->x = g_WorldMapTileShapeAxis[k].x;
        pOut->z = g_WorldMapTileShapeAxis[k].z;
    }
    return 1;
}
s32 WorldMapGetTileDistance(WorldMapPos* p0, WorldMapPos* p1) {
    s32 dx;
    s32 dz;
    s32 sqx;
    s32 sqz;

    dx = __builtin_abs(p0->x - p1->x);
    sqx = (dx >> 12) * (dx >> 12);
    dz = __builtin_abs(p0->z - p1->z);
    sqz = (dz >> 12) * (dz >> 12);
    return SquareRoot0(sqx + sqz);
}






void WorldMapBuildDirectionFromPositions(WorldMapPos* p0, WorldMapPos* p1, s32* pVector, s16* pAngle) {
    s32 dx;
    s32 dz;

    dx = p1->x - p0->x;
    dz = p1->z - p0->z;
    *pAngle = (ratan2(dz, dx) + WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK;
    pVector[0] = rcos(*pAngle);
    pVector[2] = -rsin(*pAngle);
}

