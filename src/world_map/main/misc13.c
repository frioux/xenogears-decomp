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

// One 0x28-byte world map primitive packet at g_WorldMapAreaNamePanelPrim. The first word is the
// display-list tag (its top byte is the packet length, set by the assembler's
// setlen); the rest is written field by field through the g_WorldMapAreaNamePanelPrim+ offsets.
typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u8 unk4[0x24];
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
// phase stores. volatile because the block is shared memory: the tail read has to
// happen where it is written.
typedef struct {
    /* 0x000 */ VECTOR edges[3];
    /* 0x030 */ u8 unk30[0x70];
    /* 0x0A0 */ volatile u16 cornerHeight[4 * 2];
} WorldMapTileGridScratch; // Size: 0xB0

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
    /* 0x00 */ u8 unk0[0x20];
    /* 0x20 */ s16 state;
    /* 0x22 */ u8 unk22[0x2E];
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
    /* 0x2 */ u8 unk2;
    /* 0x3 */ u8 unk3;
} WorldMapTileZoneCell; // Size: 0x4

// One 0x10-byte row of the per-tile-shape axis table at g_WorldMapTileShapeAxis (the same
// bytes as g_WorldMapCameraPathHeightsMode7 + 0x28, which another unit reads as a
// plain s16 array): the x/z direction a position is projected on. g_WorldMapTileDiagonalAxes
// is two rows of the same shape.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ u8 unk4[4];
    /* 0x8 */ s32 z;
    /* 0xC */ u8 unkC[4];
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
    /* 0x00 */ u8 unk0[0x70];
    /* 0x70 */ WorldMapPrim *pOt[2];
} WorldMapRenderContext; // partial view

extern u8 g_WorldMapAreaNameString[];
extern u8 g_WorldMapMode4AreaNameString[];
extern WorldMapTileKindRow g_WorldMapTileKindTable[];
extern WorldMapTileShapeAxis g_WorldMapTileShapeAxis[];
extern s32 g_WorldMapGridAngle;
extern s32 g_WorldMapGridShadePhase;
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
extern WorldMapPrim g_WorldMapAreaNamePanelPrim[];
extern u8 D_8009BDCC;
extern u16 D_8009D2C0;
extern u16 D_8009D2C2;
extern u16 D_8009D2C8;
extern u16 D_8009D2CA;
extern u16 D_8009D2D0;
extern u16 D_8009D2D2;
extern u16 D_8009D2D8;
extern u16 D_8009D2DA;
extern u8 D_8009D2BB;
extern u8 D_8009D2BC;
extern u8 D_8009D2BD;
extern u8 D_8009D2BE;
extern u8 D_8009D2BF;
extern u8 D_8009D2C4;
extern u8 D_8009D2C5;
extern u8 D_8009D2CC;
extern u8 D_8009D2CD;
extern u8 D_8009D2D4;
extern u8 D_8009D2D5;
extern u8 D_8009D2DC;
extern u8 D_8009D2DD;
extern u16 D_8009D2C6;
extern u16 D_8009D2CE;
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

// best 97.97% (480 bytes = retail 480, 120 insns both), and only reachable with the alias below.
// The body reads and writes the panel flags through an ARRAY-typed alias (block-scope
// 'extern u16 g_WorldMapMode4AreaNamePanelFlags[];' plus [0] accesses): register
// g_WorldMapMode4AreaNamePanelFlags = 0x8009D4A8 in config/symbol_addrs.world_map.txt
// before un-parking, and note the relocation name then differs from retail's, so objdiff
// can never read 100.00 here (2 of the 20 differing rows ARE that name). An array type is
// per DECLARATION, so flipping this unit's own 'extern u16 g_WorldMapAreaNamePanelFlags;'
// (line 145) instead takes the already-matched WorldMapInitAreaNameString from 100.00 to
// 86.14 - that one's retail really does re-form the address twice (lui v0 + lhu
// v0,%lo(v0), then lui at + sh), which is why 92DF8 needs its own name for the address.
// Residual with the alias body is two SCHEDULER slots, not a spelling: retail's li
// t0,0x98 sits five insns above its first store and our li v1,0x98 two, retail's li
// v0,0xB4 sits above the 0x128 pair and ours below it, and retail's three constants take
// v0/v1/t0 while ours reuses v0. The store order is retail's in both.
// Statement orders measured this round (the 0x98 store hoisted above the 0x70 pair's
// second store is what makes cc1 reorder the stores at all, as retail's stream needs):
// C2,C0,CA,C8,D8,D0 = 97.97 (the body below); C0,C2,CA,C8,D8,D0 = 97.93;
// C2,CA,C0,C8,D8,D0 = 96.26; C2,C0,D0,CA,C8,D8 = 97.58; 0xB4 pair moved up beside C0 =
// 97.64; the whole 0x98 pair before the 0x70 pair (exactly retail's li ORDER) = 95.76,
// because cc1 then emits the stores in source order without reordering.
// With the scalar declaration (the body as parked before round 433) the same statements
// measure 91.17, same 480 bytes. A plain 'u16* pFlags = &g_WorldMapAreaNamePanelFlags;'
// local is folded straight back to the scalar form (91.17), so the base-register shape is
// only reachable through the declaration (levers.md k-unbounded-array-extern-global).
// Presets: 2.6.0 91.17 (and five matched functions drop to 99.4-99.9), 2.7.2-cdk 91.17
// (most matched functions 84-100), -fschedule-insns on the unit .i leaves the li order
// unchanged. The tail is a 0x28-byte struct copy (g_WorldMapAreaNamePanelPrim[1] = g_WorldMapAreaNamePanelPrim[0];) and the
// 21 scalar stores really are through the absolute D_8009D2Bx symbols (retail uses lui at
// + store per site, never a base register), so a typed WorldMapPrim field spelling of them
// would change the code - leave them as symbols.
// best 98.05% (480 bytes = retail 480, 120 insns both). The alias below is an
// ARRAY-typed declaration carrying retail s own symbol name:
//   extern u16 g_WorldMapMode4AreaNamePanelFlags[] __asm__("g_WorldMapAreaNamePanelFlags");
// That single line replaces the old plan (a second symbol_addrs name for 0x8009D4A8, which
// left 2 relocation-name rows that objdiff could never match): the array type per
// DECLARATION still gives the base-register shape retail has (lui v0 + lhu v0,%lo(v0))
// while the relocation says g_WorldMapAreaNamePanelFlags, so at 98.05 the 16 differing
// rows are ALL li placement and none are a name. Do not flip this unit s own scalar
// declaration (line 145) instead: that takes matched WorldMapInitAreaNameString from
// 100.00 to 86.14, because that function s retail really re-forms the address twice.
// Residual: retail hoists each constant exactly ONE STORE PAIR early (li t0,0x98 five
// insns above its stores, li v1,0x128 above the 0x70 pair, li v0,0xB4 above the 0x128
// pair, li v1,0x80 above the 0x98 pair, li t0,0xFF above the 0xB4 pair) and so needs
// v0/v1/t0 where we reuse v0/v1/v2. Our store order already IS retail s. That is a
// scheduling shape, not a spelling: every statement order that puts the li s in retail s
// order also emits the stores in source order (whole 0x98 pair before the 0x70 pair =
// 95.76), so the li order and the store order cannot both be expressed from source.
// Measured statement orders, all 480 bytes / 120 insns: C2,C0,CA,C8,D8,D0 (below) 98.05
// with the alias; C0,C2,CA,C8,D8,D0 97.93; C2,CA,C0,C8,D8,D0 96.26; C2,C0,D0,CA,C8,D8
// 97.58; 0xB4 pair moved up beside C0 97.64; scalar declaration 91.17 for the same
// statements. Presets: 2.6.0 91.17 (five matched functions in the unit drop to
// 99.4-99.9), 2.7.2-cdk 91.17, -fschedule-insns on the unit .i leaves the li order
// unchanged. The 21 scalar stores really are through the absolute D_8009D2Bx symbols
// (lui at + store per site, never a base register), so a typed WorldMapPrim field
// spelling of them would change the code - leave them as symbols. The tail is a
// 0x28-byte struct copy (g_WorldMapAreaNamePanelPrim[1] = g_WorldMapAreaNamePanelPrim[0];).
// Round 601 re-measured: 98.05 (480 bytes = retail 480, 120 insns both), 16 differing
// rows, ALL of them li placement - the store order, the constant registers' roles and
// the tail copy are retail's. What the sequence says: retail's source store order IS the
// store order (no store reordering), but each li is issued before the PREVIOUS group's
// stores (0x98 in t0 ten insns before its first store), i.e. retail's cc1 hoisted the
// loads and this one emits each li immediately before its own store. Nothing reachable
// from statement order: the li order and the store order are the same permutation, so any
// source that hoists a li also moves its store. Scheduling is the only pass that
// separates them, and both -fschedule-insns and -fschedule-insns2 (measured this round
// with the unit's own cc1 on the unit .i, raw cc1 stream, no maspsx) leave the li/store
// order byte-for-byte unchanged, so no flag on this compiler separates them either.
// The 21 absolute stores are ONE POLY_FT4 at g_WorldMapAreaNamePanelPrim (r,g,b at 0xBC-0xBE, code by
// SetSemiTrans, x0/y0 0xC0/0xC2, u0/v0 0xC4/0xC5, clut 0xC6, x1/y1 0xC8/0xCA, u1/v1
// 0xCC/0xCD, tpage 0xCE, x2/y2 0xD0/0xD2, u2/v2 0xD4/0xD5, x3/y3 0xD8/0xDA, u3/v3
// 0xDC/0xDD) with the quad (0x98,0x70) (0x128,0x70) (0x98,0xB4) (0x128,0xB4) and uv
// (0x80,0) (0xFF,0) (0x80,0x3F) (0xFF,0x3F), then copied over packet [1] for double
// buffering. Field names are not in the object; a name round can use that layout.
// Round 610 re-measured: 98.05% (480 bytes = retail's 480, 120 insns both), 16 differing
// rows, ALL of them li placement - retail hoists the 0x98 li five insns above its first
// store (li t0,0x98 sits before the 0x2C store) and we hoist it four (li v1,0x98 right
// after the li v0,0x70), which then rotates the three constants through t0/v0/v1. The
// emitted STORE order is retail's in both, so nothing below the li's is in question.
// Measured this round, all rejected:
//  - permuter run 1 (4 min / 1772 iters): base=240 best=225 by moving 'D_8009D2C2 = 0x70;'
//    above the 0x2C store -> 97.96% / 480 / 120, 12 differing rows, but sched2 then emits
//    the 0x128 store PAIR BEFORE the 0x70 pair (retail has 0x70, 0x128), i.e. it trades a
//    li row for retail's store order and is worse. Run 2 from that body: PERMUTER_NONE
//    (2178 iterations, base=225 best=225). So the permuter's local optimum is off-retail.
//  - a 'u16 x0 = 0x98;' local used at BOTH 0x98 stores (defined after the 0x2C store, the
//    position retail's li occupies): byte-identical to the body above, 98.05 / 480 / 120.
//    gcc folds a constant local back into each store, so a named local cannot move a li.
//  - writing the 0x98 pair (C0, D0) AFTER the 0x128 pair, i.e. retail's EMITTED store
//    order as the source order: 93.34% / 484 bytes / 121 insns, and the 0x98 value goes
//    callee-saved (sw s1,36(sp), frame 0x30) because its two uses are then far apart. So
//    retail's source order is the one below, not the emitted order.
// Conclusion: the residual is ONE sched2 hoist position (the 0x98 li landing before vs
// after the previous store's lui/sb pair) with an identical instruction stream otherwise;
// no source order, constant local, or permuter edit reaches it. Park.
// Round 643 re-measured: 98.05% again (480 bytes = retail 480, 120 insns both), 16 differing rows, all li placement / constant-register roles - retail spreads 0x98/0x70/0x128 over t0/v0/v1 because its li for the NEXT group is hoisted above the current group's stores, ours reuses v0 for all three. New spelling measured this round: a chained assignment giving one pseudo per twice-used constant (D_8009D2CA = D_8009D2C2 = 0x70; etc.) is byte-identical, 98.05 / 480 / 120 - cse already merges the two literals, so the pseudo structure is not the handle. No other lead: statement order (7 orders), constant locals, the array-typed alias, 2.6.0/cdk and the li order all measured in the note below. Park.
// Round 660 (redo lane) re-measured the park as-is (98.05 / 480 bytes / 120 insns, 16 differing
// rows) and tried the two orders that move ONE coordinate's first store up by one group, which is
// the shape retail's li placement implies:
//  - 0x98's first store (0x2C0) above the 0x70 pair: 98.02 / 480 / 120, still 16 rows. It DOES put
//    retail's 152 li in retail's POSITION (right after the li 44, before the 0x2BF store) and keeps
//    retail's store order, but the constant lands in v1 where retail has t0 and 112/296 keep our
//    v0/v0 roles, so that pair is swapped.
//  - that plus 0x128's first store (0x2C8) above the 0x70's second store (0x2CA): 97.96 / 480 / 120
//    with only 12 differing rows - li t0,152 is retail's instruction AND register in retail's slot -
//    but the emitted store order then flips to the 296 pair before the 112 pair. Matching a li
//    position costs the store order, which is the round-643 conclusion seen from the other side.
// Both are 480 bytes / 120 insns, so neither is a size question. Park at 98.05, the body below.
// Round 681 re-measured the park (98.05 / 480 / 120, 16 rows) and measured the one statement order the
// note above never lists: the 21 stores in ADDRESS order (C0, C2, C4, C5, C8, CA, CC, CD, D0, D2, D4,
// D5, D8, DA, DC, DD, then BC-BE, then the two calls) = 92.28 / 480 / 120, 46 rows. So the store order
// retail emits really is the source order: cc1 does not reorder these stores, it only hoists each li
// above the previous group's pair, which is the round-601/643 conclusion from one more direction. Park.
// Round 700 re-measured live: 98.05% / 480 bytes / 120 insns, 16 differing rows; the only residual is retail's li t0,0x98 sitting ONE instruction above the 0x2BF store (ours sits one below, in v1), which rotates 0x98/0x128 through v1/v0. Store order, tail struct copy and every other row are retail's. See the note above for the 7 statement orders, chained assignments, constant locals and presets already measured; do not redo them.
// Round 742 re-measured live at 98.05% / 480 / 120 / 16 rows and closed the two axes the notes above never
// measured: (a) the one-iteration `do { } while (0);` BARRIER (levers.md round 583/564) between the 0x2C store
// and the 0x70 pair is 93.00% / 480 / 120 / 22 rows - it cannot help, because the residual wants a li EARLIER
// (before the 0x2BF store) and a block boundary only lets an li sink; (b) both 0x98 stores written before the
// 0x2BF store (a permutation no note lists) is 91.42% / 480 / 120 / 26 rows. cc1's own stream for the shipped
// body (build/src/world_map/main/misc13.c.s) confirms the mechanism: it emits `li 44 / sb 2BF / li 112 / li 152
// / sh 2C2 / sh 2CA / li 296 ...` where retail has `li 44 / li 152 / sb 2BF / li 112 / li 296 / sh 2C2 / sh 2CA`,
// i.e. retail hoisted EVERY li above the previous group's stores, which is why its 112 and 296 overlap and take
// v0/v1 while ours reuse v0 throughout. Park at 98.05.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc13", func_80092DF8);
#else
s32 func_80092DF8(void) {
    extern u16 g_WorldMapMode4AreaNamePanelFlags[] __asm__("g_WorldMapAreaNamePanelFlags");
    u16 flags;

    g_WorldMapMode4AreaId = WORLD_MAP_AREA_NONE;
    SystemStringInit(g_WorldMapMode4AreaNameString, 0x3C0, 0x18D, 0xA0, 0x78, 0x20, 4);
    flags = g_WorldMapMode4AreaNamePanelFlags[0];
    D_8009BDCC = 8;
    g_WorldMapMode4AreaNamePanelFlags[0] = flags | 2;
    SystemStringResetIfIdle(g_WorldMapMode4AreaNameString);
    D_8009D2BB = 9;
    D_8009D2BF = 0x2C;
    D_8009D2C2 = 0x70;
    D_8009D2C0 = 0x98;
    D_8009D2CA = 0x70;
    D_8009D2C8 = 0x128;
    D_8009D2D8 = 0x128;
    D_8009D2D0 = 0x98;
    D_8009D2D2 = 0xB4;
    D_8009D2DA = 0xB4;
    D_8009D2C4 = 0x80;
    D_8009D2C5 = 0;
    D_8009D2CC = 0xFF;
    D_8009D2CD = 0;
    D_8009D2D4 = 0x80;
    D_8009D2D5 = 0x3F;
    D_8009D2DC = 0xFF;
    D_8009D2DD = 0x3F;
    D_8009D2BC = 0x80;
    D_8009D2BD = 0x80;
    D_8009D2BE = 0x80;
    D_8009D2CE = GetTPage(0, 0, 0x380, 0x100);
    D_8009D2C6 = GetClut(0x130, 0x1E4);
    SetSemiTrans(g_WorldMapAreaNamePanelPrim, 1);
    g_WorldMapAreaNamePanelPrim[1] = g_WorldMapAreaNamePanelPrim[0];
    return 1;
}
#endif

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
// best 92.23% (380 bytes = retail's 380, 92 insns = retail's 92, frame 40, saved set s0-s4 identical); residual is a whole-function allocator mirror, see the long note above.
// best 92.71% (380 bytes = retail 380, 92 insns both, frame 40, saved set s0-s4). New this round: wrapping the pixel else-arm in `do { ... } while (0);` (a block boundary that emits nothing) beats the 92.23 body by 0.48 at the same size, 90 -> 76 differing lines: the mult results then land in t6/t5/t4/t2/t0 where the plain body had t8/t7/t6/t4/t1, i.e. it is the right AXIS (block structure, not declaration order) but the mapping is still one register short of retail. NB the barrier is not shippable-looking C, only a probe.
// Measured this round, all 380 bytes / 92 insns unless said: the destination as the incrementing PARAMETER (`pDst += 2;` with `*(u16*)pDst`, no pOut local) 92.23, byte-identical to the pOut-local body - so the `move t5,a1` is not a lost parm copy, the allocator keeps the pointer in a1 either way; named r/g/b sums (`r = (rgb[0]*s+fr*t)>>15;` etc, store `| r | g | b`) 84.47 / 364 bytes / 88 insns (it hoists the whole chain and loses a mult); the barrier around only the three rgb lines 71.28 / 404 / 96 - BUT it is the one edit seen to move the pointer OUT of a1 (`sh a1,0(t7)`, pOut in t7, a1 free for the R sum, retail pattern) at the cost of 4 insns, because the split block re-loads *pIn; a barrier that keeps 92 insns and still frees a1 has not been found.
// Residual (unchanged in kind): a1/pOut vs t5/pOut. Retail has pOut in t5 (a parm copy at entry), i in t7, j in t4 and a1 free for the fr*t mflo and the R sum; this body has pOut in a1, i in t8, j in t7 and the four mflo results one t-register up (t5/t4/t2/t0 against a1/t2/t0/v1), plus the unfilled `lhu v1,0(a3)` slot that retail fills with `srl a1,a1,0xf`. A global_alloc hand-out of the pointer, then local_alloc inside the pixel block; below 99 so no permuter run under the lane rule, and the earlier permuter runs on the 92.23 body found nothing usable.
// Round 657 (redo lane): the 92.71 body re-measured unchanged (380 bytes / 92 insns) and the residual is
// now ARITHMETICALLY pinned, not just "an allocator tie". `cc1 -O2 -G8 -da -dl -dg` on the unit .i (the
// only .greg block with 20 allocnos is this function; 72 in s1 = pSrc) reads the six mult-result pseudos as
// GLOBAL allocnos 118/119/127/128/138/139, each 6 refs with live 18/17/15/14/13/12 insns, i.e. quotient
// floor_log2(refs)*refs/live*size = 2.67 / 2.82 / 3.20 / 3.43 / 3.69 / 4.00, against pOut (84) 3*10/57*4 =
// 2.1, j (77) 3*8/42*4 = 2.28 and i (76) 3*10/56*4 = 2.14. global_alloc processes in descending quotient,
// so all six land before pOut and take t6/t5/t4/t2/t0 (and s4 after the spill) - retail's map needs pOut in
// t5 and j in t4, i.e. ABOVE five of the six, which at 10 refs means a live range under 30 insns against the
// 57 retail's own stream pins (entry copy to the last store). So no body emitting retail's 92 instructions
// ranks those three the other way; retail's map came from an RTL whose mult results were not global
// allocnos. Read this before spending another body on the pointer.
// Measured this round and dead: the INVERTED test form (`if (*pIn != 0) { blend } else { copy }`, the
// lib_gear lever) 7.55% / 380 bytes / 92 insns - it flips every branch and re-splits the pixel body (two
// `sh a1,...` tail stores) and i then takes t5, so it does move the hand-out, just not toward retail.
// Dropping the do-while barrier leaves the global allocno SET identical (same 20) and only permutes the
// order (84 moves up two places); the barrier scores better, so it stays. Earlier rounds' measurements of
// statement order, constant locals, aliases, presets and the permuter all stand.
// best 92.71% (380 bytes = retail's 380, 92 insns = retail's 92); residual is the allocator hand-out, see the notes above.
// ROUND 670 (redo lane) re-measured this body LIVE: 92.71 / 380 bytes / 92 insns, 76 differing rows, and
// confirmed the residual is one allocator rotation, not a spelling: retail homes fr,fg,fb in s0,t9,t8,
// i in t7, j in t4, pOut in t5 (its 'move t5,a1' survives) and the OR accumulator in a0, so its a1 is free
// for one mflo result (mflo a1) and v1 for another; this body puts fg in a0 (lbu a0,1(a3)), i in t8, j in
// t7, keeps pOut threaded into a1 (no parm copy) and the accumulator in v1, and the six mult results then
// run one t-register up (t6,t5,t4,t2,t0,s4 against retail's t6,a1,t2,t0,v1,s4). Retail also saves s3 and
// never uses it, so its stream lost one callee-saved value in a late pass - not reachable from source.
// Measured this round, all rejected: u8 fr/fg/fb locals BYTE-IDENTICAL to the s32 ones (92.71 / 380 / 92);
// factors read straight from pFactors[0..2] (loop.c hoists them) 68.07 / 376 bytes / 92 insns - it drops
// the frame to 0x20, moves pSrc to t9 and puts the three factor lbu's INSIDE the pixel loop; a top-scope
// 'u16 out' accumulator with the mask term LAST and the store separate 85.71 / 368 bytes / 89 insns (the
// same 89-insn family the round-616 'R term first' body fell into - the mask-first single expression is
// load-bearing for retail's 92 insns); the do-while barrier moved to wrap only the store line (the rgb
// bytes outside it) 70.71 / 404 bytes / 96 insns. The round-657 qty argument and every earlier measurement
// stand, so this is parked at 92.71 with the body below.
// Round 721 re-measured live: 92.71% / 380 bytes / 92 insns, 76 differing rows (retail's size and
// insn count both). One new spelling measured and dead: `pOut = (u16*)pDst;` placed ABOVE the three
// `fr/fg/fb = pFactors[n];` loads is BYTE-IDENTICAL to the body below, so the entry block's statement
// order is not what creates retail's entry `addu t5,a1,zero` - the copy is the allocator's, as the
// round-657 quotient table says. Park stays.
// Round 700 re-measured live: 92.71% / 380 bytes / 92 insns, 76 differing rows. The whole residual is the a1 hand-out: retail copies pDst into t5 at entry (move t5,a1) leaving a1 for the fr*t mflo result and a0 for the OR accumulator, while this body keeps pOut in a1 and puts the same products in t5/t4/t2/t0/v1 with the accumulator in v1. The round-657 -da quotient table says no body emitting retail's 92 insns ranks pOut above five of the six mult results, so the difference is which RTL retail's products came from, not a spelling; every statement order, local type, alias, preset and two permuter runs measured above stand.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc13", func_800931D8);
#else
void func_800931D8(u8* pSrc, u8* pDst, s32 count, u8* pFactors) {
    s32 i;
    s32 j;
    u32 t;
    u32 s;
    s32 fr;
    s32 fg;
    s32 fb;
    u8 rgb[3];
    u16* pIn;
    u16* pOut;
    u32 full;

    full = 0x1000;
    fr = pFactors[0];
    fg = pFactors[1];
    fb = pFactors[2];
    pOut = (u16*)pDst;
    for (i = 0; i < count; i++) {
        t = (i << 12) / count;
        s = full - t;
        pIn = (u16*)pSrc;
        j = 0;
        if (j < 0x100) {
        scan:
            if (*pIn == 0) {
                *pOut = *pIn;
            } else {
                do {
                    rgb[0] = (*pIn & 0x1F) << 3;
                    rgb[1] = (*pIn >> 2) & 0xF8;
                    rgb[2] = (*pIn >> 7) & 0xF8;
                    *pOut = (*pIn & 0x8000) | ((rgb[0] * s + fr * t) >> 15) |
                            (((rgb[1] * s + fg * t) >> 15) << 5) |
                            (((rgb[2] * s + fb * t) >> 15) << 10);
                } while (0);
            }
            j++;
            pIn++;
            pOut++;
            if (j < 0x100) goto scan;
        }
    }
}
#endif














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
// Round 721: re-measured the body below at 96.73% / 1076 bytes / 269 insns (34 differing lines) and read
// cc1's OWN stream (build/src/world_map/main/misc13.c.s) at the tail branch. It corrects the round-686
// residual 1 reading: our else block head IS the constant (`lhu $2,170($17) / li $3,0x80 / sw $3,32($17)`
// under `$L108:`), but the beqz delay slot is taken by the FALL-THROUGH steal of the then arm's volatile
// `lhu $2,162($17)` (`beq $2,$0,$L108` + that lhu), so reorg never considers the target block. Retail's
// slot holds the TARGET's `addiu v1,zero,0x80` and its then arm keeps a bare `lhu` - i.e. the residual is
// reorg's CHOICE OF SLOT SOURCE (fall-through steal vs target thread), not the arm's block head and not
// the arm's statement order (both measured byte-identical in rounds 665/686). For retail's shape the
// fall-through steal has to FAIL while the else block's first scheduled insn is the li; nothing in the
// body below suppresses that steal (a do-while around the then arm leaves the same next-insn stream).
/* ROUND 686 (this lane): ENTERED AT 94.51% (1076 / 269) and the quotient-locals change below
   took it to 96.73% / 1076 bytes / 269 insns against retail's 1072 / 268, 108 -> 34 differing
   lines. Everything in this note stack older than this paragraph describes bodies that scored
   71-94%; the numbers in them are history, the tried-shape lists are still valid.
   WHAT CLOSED IT (kept in the body below): the two sub-cell quotients get their OWN locals
   (`subX = (u16)(x / 8); subZ = (u16)(z / 8);`) instead of being written back into xa/za.
   That does two things at once, both of which retail shows: the quotients land in a0/a1
   (retail's `sra v0,a0,3 / andi a0,v0,0xffff`, `andi a1,v1,0xffff`, dead across the arms only),
   and xa/za now DIE at the last quad arm instead of being resurrected mid-function, which is
   what flips the whole callee-saved hand-out into retail's order - compare the `-dg` reading
   in levers.md (a-global-allocno-priority-is: priority is floor_log2(refs)*refs/live, so a
   name reused at the tail stretches the live range of the value that owns it).
   NAMED RESIDUALS, all that is left (34 lines):
   1. ONE instruction (269 vs 268, the reason it cannot link): retail hoists the else arm's
      `li v1,0x80` into the `beqz` delay slot, this body leaves a nop and materialises the
      constant inside the arm. Measured: the two statements of the else arm in EITHER order
      (`height = ...; x = 0x80;` and `x = 0x80; height = ...;`) are BYTE-IDENTICAL, so the
      arm's source order is not the knob - reorg does not steal the constant from a block
      whose head is the lhu. The same one-instruction shortfall was reported by round 656.
   2. The tail join's block order: retail `sw z / sll 16 / sra 16 / sw y / ori a0 / ori a1 /
      jal + move a2`, this body `sll / sra / ori a0 / ori a1 / move a2 / sw z / jal + sw y` -
      reorg sinks our two stores into the call's delay region and puts the third argument
      copy before it instead. Not a statement-order question (measured).
   3. `sll s3,s1,0x9` (x0) sits two instructions later in this body than in retail. The def
      order of the two pairs was re-measured here: grouping (xa,za then x0,z0) and
      interleaving (xa,x0 then za,z0) are BYTE-IDENTICAL, i.e. sched2 decides it, confirming
      the round-674 note.
   NOT residuals, relocation-only (levers.md SECOND-EXCEPTION class, identical linked bytes):
   `g_WorldMapTileDiagonalAxes+0x10/+0x18/+0x8` against retail's D_8009B254 / D_8009B25C /
   D_8009B24C, and `addiu s0,s1,32` against retail's `%lo(D_1F800020)`.
   Try next: a `-da -dl -dg` read of this body is the only lever left for residual 3, and
   residual 1 needs a body whose else-block head IS the constant load.
*/
/* Round 597 re-measured this body un-parked: 71.71%, 1080 bytes / 270 insns against
   retail's 1072 / 268 - the round-427 numbers still stand, no shape below improved them.
   best: 71.71% (RE-MEASURED round 427 from this exact text: 1080 bytes vs retail 1072
   = 268 insns; ours 270). Structure is right: same 8 rcos calls in the same order,
   same multiply/shift chain, same four scratch stores at 0xA2/0xAA/0xB2/0xBA, same
   four sum arms, same GTE pair, same interpolate call. The earlier 71.82 note could
   not be reproduced because its parked text did not compile (it used s32 bases
   D_8009B254/D_8009B25C/D_8009B24C); the body below compiles and spells those as
   g_WorldMapTileDiagonalAxes[1].x, [1].z and [0].z. Residual facts, all measured:
   - Retail keeps BOTH parameters in callee-saved registers (s7 = x, s8 = z); this
     body spills z to 16(sp) and reloads it twice, and its frame is 64 against
     retail's 56. The quad block needs 9 live values (x, z, pTile, xa, x0, za, z0,
     angle, phase) and retail fits exactly that in s7,fp,s6,s1,s3,s0,s2,s5,s4.
   - Retail does NOT keep the four corner heights in registers: it stores each to
     scratch and re-reads them with lh in the arms, keeping only the last corner's
     height (h11) in a2. This body keeps h00/h01/h10/h11 in registers and emits no lh
     at all - that is the 4-ish instruction difference plus most of the pressure.
   - Retail builds the scratch base ONCE (lui s1,0x1F80 in the delay slot of the
     first bgez) and then stores sw v0,0(s1), calling OuterProduct0 with move a1,s1 /
     ori a0,s1,0x10 / addiu s0,s1,D_1F800020; this body re-forms every scratch address
     with a fresh lui/at (about 10 instructions).
     Round 551 read the whole .s: that is only true for the 0x0 word of each arm and
     the OuterProduct0 arguments. Every OTHER scratch site in retail is the same
     lui at,0x1F80 + sw/sh/lh at-displacement pair this body emits, including the four
     height stores (0xA2/0xAA/0xB2/0xBA) and the height read-backs in the arms, so a
     s32* pScratch pointer local is NOT what retail had - do not spend a body on it.
     Retail's 9 live values really are x in s7, z in fp, pTile s6, xa/x1 s1, x0 s3,
     za/z1 s0, z0 s2, angle s5, phase s4, with 16 bytes of frame left over; the four
     heights are never locals.
   Tried and worse: heights read back from scratch in the arms 63.88 (gcc then keeps
   the 0xA2 address in a saved register instead of retail's fresh lui), a single
   shared height variable 66.24, s16 heights 67.35, the quads as a 2x2 loop 46.68
   (gcc 2.7.2 does not unroll it), x1/z1 inlined into the angle sums 71.71
   (identical). A permuter run from this body found nothing usable (its best
   candidates changed the stored values). 268 insns of this size is not a hand-edit
   job: park.
   ROUND 638 (redo lane) rebuilt this body and re-measured: 91.65% (1092 bytes / 273
   insns against retail's 1072 / 268; 164 differing rows, was 71.71). What closed it,
   all kept in the body below:
   - the tile entry is a WorldMapTileZoneCell*, so the four corner terms are
     pCell[0/1/9/10].height and retail's plain `lb`; the old u8* pTile with an (s8)
     cast gave lbu+sll24+sra21. `height * 8` (not `<< 3`) is the spelling that also
     gives retail's `sll v0,v0,3` - cc1 probe: `int h = p[0]; h << 3` does too,
     `p[0] << 3` never does.
   - pScratch/pEdge is the two-variable idiom of the matched neighbour
     WorldMapBuildTilePlaneNormal, with the arm constants left as literal casts
     (retail: `sw v0,0(s1)` for the zero-offset word, a fresh lui for the other five).
   - the corners are written to the scratchpad SVECTORs at 0x1F8000A0 and read back in
     the arms through the WORLD_MAP_TILE_POS macro, which is what makes gcc emit
     retail's per-site `lui a0,0x1f80 / lh a0,162(a0)`; a pointer local puts the base
     in a saved register instead (63.88).
   - xa = (xa + 1) << 9 and za = (za + 1) << 9 reuse the nibble variables, retail's
     `addiu s1,s1,1 / sll s1,s1,0x9`.
   Residual is ONE allocator hand-out (5 extra insns): retail homes
   xa,x0,za,z0,angle,phase in s1,s3,s0,s2,s5,s4, this body in s5,s1,s4,s0,s3,s2, and
   both (xa+1)<<9 pairs come out through a temp where retail is in place; every other
   row is the same instruction with the mirrored register. Measured on this body: the
   quotients written back into the parameters (`x = (u16)(x / 8);`, the neighbour's
   spelling) 91.23 / 200 rows, the quotients then going to s6/s7 instead of retail's
   a0/a1. The older dead shapes above still hold.
   Not a hand job at 268 insns: levers.md regalloc tie / qty_compare. */
/* ROUND 656 (redo lane) re-measured this body and improved it: best 93.41%
   (1080 bytes / 270 insns against retail's 1072 / 268). What closed it, all
   kept in the body below:
   - the interpolate call's arguments and the pos/base field offsets need NO
     pPos/pBase locals: writing them as ((WorldMapPos*)&pEdge[1])->x etc. at each
     site makes gcc emit retail's ori a0,s1,0x10 / ori a1,s1,0x20 with the stores
     at 16/24/32/36/40(s1). The two locals cost 2 insns (addiu s1,s2,16 +
     move a0,s1).
   - the tail corner read is lhu 162(s1) + sll 16 + sra 16, i.e. a VOLATILE
     unsigned-16 read: cc1 probe, plain u16 and (s16) of a u16 lvalue and a
     s16:16 bitfield ALL fold to lh; only (s16)*(volatile u16*) emits
     lhu+sll+sra. The arms' reads stay plain lh through the SVECTOR macro, so the
     original had both spellings of the same 16-bit word.
   - that read is base-relative (162(s1), not a fresh lui), so the corner heights
     have to be reached from the SAME scratch structure as the edge vectors: a
     member at 0xA0 of one WorldMapTileGridScratch whose pointer is the unit's
     only scratch base is what gives retail's single s1. A second pointer local
     to 0x1F800000 makes gcc keep a second base in s2 and costs 2 insns.
   Residual, 270 vs 268: retail hoists li v1,128 into the beqz delay slot of the
   flags test where this body leaves a nop (the volatile load cannot fill it), and
   retail stores pBase->z / pBase->y before the call's ori pair, this body after
   it. Everything else is the round-638 allocator hand-out: xa,x0,za,z0,angle,
   phase in s5,s1,s4,s0,s3,s2 against retail's s1,s3,s0,s2,s5,s4, plus both
   (xa+1)<<9 pairs coming out through a temp. */
// ROUND 665 re-measured two bodies to close the aliasing row: with a SINGLE scratch variable
// (pScratch->edges everywhere, no pEdge local) the arms' j delay slots carry retail's exact
// 'ori a0,s1,0x10' and the base stays in s1 for the whole function - 94.04% / 1084 bytes /
// 271 insns against retail's 1072 / 268, the best score measured on this function. It is
// +12 bytes because the single variable costs the 8-byte vars area (.frame vars=8, frame 64
// against retail's 56): the quotients land in s4/s5 instead of retail's a0/a1, one live
// value too many. The two-variable body below measures 93.41% / 1080 bytes / 270 insns -
// frame 56, retail's prologue and saved set exactly - and its only structural defect is the
// 'move s1,s0' aliasing pEdge=pScratch->edges once per arm jump, which is the 2 insns that
// version is over. So: single variable fixes the tail and spills one value; two variables
// give retail's frame and add two moves. Neither reaches 1072/268.
// Also measured: else-arm statement order (x=0x80 before the cornerHeight read) is
// byte-identical to the read-first order - gcc does not tie the 0x20 store's position to it.
// Do NOT retry the aliasing row with a third spelling; the two ends are measured.
// ROUND 665 (redo lane): 94.37% / 1076 bytes / 269 insns against retail's 1072 / 268 - the
// best body measured on this function, and the first with retail's frame (.frame 56, vars=0,
// 10 saved, retail's prologue). What closed it, all kept in the body below:
// - the pEdge alias is GONE. Retail has ONE scratch base (lui s1,0x1F800000 in the beqz delay
//   slot of the /8 block) live to the end, with s1 recycled from xa; the two-variable
//   pScratch/pEdge idiom made gcc keep the base in s0 through the arms and emit 'move s1,s0'
//   in each arm's j delay slot where retail has 'ori a0,s1,0x10'. Writing every tail use as
//   pScratch->edges[N] removes those two moves and the alias, and (measured, do not skip this)
//   the same edit also drops the 8-byte vars area the pEdge declaration cost: the two-variable
//   body was .frame 64 / vars=8, 270 insns / 1080 bytes / 93.41%.
// - the tail return had to follow the same edit: '((WorldMapPos*)&pScratch->edges[1])->y << 12'
//   (with the pEdge declaration dropped, leaving it in the return would have read an
//   uninitialised local - round-274 trap).
// Residual, 269 vs 268 - ONE instruction, the nop in the beqz delay slot of the tail corner
// test. Retail hoists the else arm's 'li v1,0x80' into that slot (reorg's eager fill of the
// branch target); our compile leaves the nop there and materialises the constant inside the
// arm. Tried and byte-identical: the else arm's statements in the other order (x=0x80 before
// the cornerHeight read), so the slot is not a statement-order question (levers.md
// c-a-call-argument-constant-beats: the fill takes the target block's first SCHEDULED insn and
// sched2 ranks the lhu chain above the store-only constant). The rest of the 116 differing rows
// are the allocator hand-out: retail homes xa,x0,za,z0,angle,phase in s1,s3,s0,s2,s5,s4 and the
// quotients in a0/a1, this body in s5,s1,s4,s0,s3,s2 with the quotients in s4/s5 (no vars, so
// nothing spilled), plus both (xa+1)<<9 pairs coming out through a temp, and the tail's three
// stores landing after 'move a2,s1' instead of before the ori pair. The four g_WorldMapTileDiagonalAxes
// reads and 'addiu s0,s1,32' against retail's %lo(D_1F800020) are the same addresses (+8/+0x10/+0x18
// of 0x8009B244) so those rows are equivalent.
// Earlier attempts on this function, all re-measured and still worse: heights read back from
// scratch in the arms 63.88, one shared height variable 66.24, s16 heights 67.35, 2x2 loop 46.68,
// x1/z1 inlined into the angle sums 71.71, quotients written back into the parameters 91.23,
// pEdge as a VECTOR* alias 93.41 (see above).
// ROUND 674 (best: objdiff 94.51% / 1076 bytes / 269 insns against retail's 1072 / 268; 108 differing lines, down from 116 at 94.37).
// Two levers from levers.md's in-place family closed the instruction-SHAPE residuals (both kept in the body below):
// we-a-two-statement-in-place-mask-raises-a-pseudos-refs-across-the-floor_log2-step: 'xa = ((u32)x >> 19) & 7;'
// in one expression makes cc1 shift into a scratch ('srl v1 / andi s5'); writing 'xa = (u32)x >> 19; xa &= 7;' emits
// retail's in-place 'srl sN,sN,0x13 / andi sN,sN,0x7' (94.37 -> 94.37 alone, but it is what the allocator rows below are
// relative to).
// we-an-in-place-division-pulls-a-whole-callee-saved-pair-into-retails-order (same axis, shift instead of div):
// 'xa = (xa + 1) << 9;' emits 'addiu v0,s5,1 / sll s5,v0,0x9' through a temp, retail has both in place; writing
// 'xa = xa + 1; xa <<= 9;' gives 'addiu sN,sN,1 / sll sN,sN,0x9' and 94.37 -> 94.51 (116 -> 108 differing lines).
// NAMED RESIDUAL, 269 vs 268 and all but a few rows: the callee-saved hand-out of the six grid locals. Retail homes
// za,xa,z0,x0,phase,angle in s0,s1,s2,s3,s4,s5; this body homes z0,x0,phase,za,xa,angle in s0,s1,s2,s3,s4,s5 - i.e.
// retail is the same priority list rotated so that za/xa come FIRST and phase drops to fifth. The relative order inside
// each pair (za above xa, z0 above x0) and angle's s5 already agree, so only the group order differs. Measured dead on
// this body: the def order of the pairs (xa/za defined before x0/z0 or interleaved) is BYTE-IDENTICAL, matching the
// levers' register-choice entries that say statement and declaration order do not move a hand-out whose allocnos are
// created in the same instruction stream. Next lane: read the -dg hand-out list (';; N regs to allocate: ...' plus
// 'Register dispositions') before spelling again; per a-pair-flip-needs-two-more-refs-on-the-losing-side the quotient is
// floor_log2(refs)*refs/live, and za/xa now have retail's own in-place ref counts, so the flip has to come from live
// length, not from more references.
// The one INSTRUCTION shortfall is still the tail's 'beqz' delay-slot nop: retail hoists the else arm's 'li v1,0x80'
// into it, this body materialises it inside the arm; the else arm's two statements in either order is byte-identical
// (sched2 ranks the lhu chain first), so that slot is not a statement-order question.
// Everything else in the body is unchanged from ROUND 665 (see the note above the stub, which lists the nine earlier
// spellings and their percentages).
// ROUND 741: 97.35% / 1072 bytes / 268 insns = retail's size and insn count exactly (was 94.51 / 1076 / 269). The permuter found the last instruction: a named constant local 'new_var = 0x80' assigned before the tail flags test and used BOTH as the mask and as the else arm's stored x - that keeps 0x80 live across the branch in a register, so reorg fills the beqz delay slot with retail's 'li v1,128' instead of a nop, and the 4 bytes come back. Semantically identical to the literal (0x80 & flags, store 0x80). Rename new_var to a real constant name when the field round lands.
// Residual, 29 differing lines, all but two families equivalent-or-scheduling: (1) the three g_WorldMapTileDiagonalAxes reads print 'lw v0,16/24/8(v0)' where retail names the absolute D_8009B254/B25C/B24C (same addresses, +0x10/+0x18/+0x8 of 0x8009B244 - typed-form/second-exception rows); (2) 'addiu s0,s1,32' against retail's 'addiu s0,s1,%lo(D_1F800020)' (same address); (3) retail emits 'sll s3,s1,0x9' (x0) before the z pair, this body after it - sched2, and the source order already matches retail's; (4) THE ONLY REAL ONE, the tail's three stores: retail keeps 'sw zero,40(s1)' and 'sw v0,36(s1)' before the ori a0/a1 pair and leaves 'move a2,s1' in the jal delay slot, this body sinks both stores past the arg setup and reorg then steals the slot for 'sw v0,36'. Measured this round and byte-identical in score: the two tail stores in either order (z,y and y,z both 97.35 / 268). No hand shape left that moves the store/arg-setup boundary.
// Preset screened: gcc-2.7.2-cdk-psx is far worse (63.10 on this function; every already-matched function in the unit stays 100.00 under it), so the unit is not a cdk unit. Permuter this round: base=585 best=275 (823 iterations, 241 s) - the constant local above; run it again from this body before trying anything else.
// best 98.30% (1072 bytes = retail 1072, 268 insns both; 25 differing rows, of which 21 are relocation-equivalent). NEW this round: wrapping the two tail edges[2] stores in do { ... } while (0) splits the tail block and keeps them BEFORE the call's ori pair (97.35 -> 98.30, 29 -> 25 rows); a second barrier between the two stores changes nothing (do-while around a lone store is folded). Remaining real residual, all scheduler position with an identical instruction multiset: (a) the tail's 'sw zero,40(s1)' (edges[2].z = 0) sits after the height sll/sra here and before them in retail, (b) sched2 sinks both prologue folds: retail 'srl/andi/sll/srl/andi/sll', ours 'srl/andi/srl/andi/sll/sll'. Both are rank_for_schedule (INSN_PRIORITY) decisions, the class levers.md c-a-call-argument-constant-beats/round-431 calls 'statement order is not the lever'; every statement order measured in the notes above stands. NOTE the do-while is a probe (emits nothing), not shippable C.
// ROUND 766 re-measured: 98.30% / 1072 bytes / 268 insns = retail's exact size and instruction count, 25 differing rows (21 relocation-equivalent).
// Two shapes measured this round on the fold-order residual, both dead:
// (1) an empty do { } while (0); between 'x0 = xa << 9;' and the z pair DOES produce retail's fold order
//     ('sll s3,s1,0x9' immediately after 'andi s1,s1,0x7') - the round-604 barrier-pin lever works here - but the
//     region split spills the z PARAMETER: prologue becomes 'sw a1,16(sp)' with an 'lw a3,16(sp)' reload at each
//     later use, 94.28% / 1092 bytes / 273 insns. Moving 'za = (u32)z >> 19; za &= 7;' to the near side of the
//     barrier (only 'z0 = za << 9;' beyond it) is the same 94.28 with the same spill, so the cost is the barrier
//     itself, not which quotient is split.
// (2) computing 'angle' above the z pair (lazy z0) is BYTE-IDENTICAL to the body below: 98.30 / 1072 / 268, same
//     two residuals - sched2 restores the source order, as every earlier prologue-order measurement found.
// So the fold order IS reachable but no body pays for it without the parameter spill; the barrier axis is spent.
// The two do-while blocks around the tail edges[2] stores are load-bearing for the 98.30 (plain stores = 97.35).
// ROUND 767: re-measured 98.30% / 1072 bytes / 268 insns = retail's exact size and instruction count, 25 differing rows (21 relocation-equivalent; only the two sched2 placements below are real).
// Ruled out this round: (a) the two masks from one expression (xa = ((u32)x >> 19) & 7, za likewise, slls on their own lines) is BYTE-IDENTICAL to the two-statement in-place form - 98.30 / 1072 / 268, same two rows - so the delayed x0 sll is a scheduler decision on an identical RTL, not a source-order one;
// (b) a barrier around the y store only (plain z store, do-while on y) also lands 98.30 and the z store still sinks after the height sll/sra, so the block boundary is not what places it.
// Permuter re-run from this body: base=155 best=155, 1221 iterations, 181 s, PERMUTER_NONE (the round-741 constant local is already in).
// Preset screens: gcc-2.6.0-psx 92.39 (and it would drop the preset's --dont-expand-li), gcc-2.7.2-cdk-psx 63.10 - not a preset question.
// NAMED RESIDUAL: sched2 placement only - retail 'sll s3,s1,0x9' (x0) sits immediately after its andi, ours after both z-pair folds; retail 'sw zero,40(s1)' (edges[2].z = 0) sits before the height sll/sra, ours after. Identical instruction multiset, identical registers, nothing spilled (frame 56, vars=0), so this is rank_for_schedule alone.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc13", func_80093A5C);
#else
s32 func_80093A5C(s32 x, s32 z) {
    WorldMapTileZoneCell* pCell;
    WorldMapTileGridScratch* pScratch;
    s32 xa;
    s32 za;
    s32 x0;
    s32 new_var;
    s32 z0;
    s32 angle;
    s32 phase;
    s32 height;
    s32 sum;
    s32 subX;
    s32 subZ;

    pCell = (WorldMapTileZoneCell*)WorldMapGetTileEntry(x, z);
    pScratch = (WorldMapTileGridScratch*)0x1F800000;
    xa = (u32)x >> 19;
    xa &= 7;
    x0 = xa << 9;
    za = (u32)z >> 19;
    za &= 7;
    z0 = za << 9;

    angle = g_WorldMapGridAngle + x0;
    phase = (rcos(g_WorldMapGridShadePhase + z0) << 4) >> 3;
    WORLD_MAP_TILE_POS[0].vy = (rcos(angle) * phase >> 20) + (pCell[0].height * 8);

    xa = xa + 1;
    xa <<= 9;
    angle = g_WorldMapGridAngle + xa;
    phase = (rcos(g_WorldMapGridShadePhase + z0) << 4) >> 3;
    WORLD_MAP_TILE_POS[1].vy = (rcos(angle) * phase >> 20) + (pCell[1].height * 8);

    za = za + 1;
    za <<= 9;
    angle = g_WorldMapGridAngle + x0;
    phase = (rcos(g_WorldMapGridShadePhase + za) << 4) >> 3;
    WORLD_MAP_TILE_POS[2].vy = (rcos(angle) * phase >> 20) + (pCell[9].height * 8);

    angle = g_WorldMapGridAngle + xa;
    phase = (rcos(g_WorldMapGridShadePhase + za) << 4) >> 3;
    WORLD_MAP_TILE_POS[3].vy = (rcos(angle) * phase >> 20) + (pCell[10].height * 8);

    subX = (u16)(x / 8);
    subZ = (u16)(z / 8);
    if (pCell->flags & WORLD_MAP_ZONE_CELL_UP_CORNER) {
        sum = subX * g_WorldMapTileDiagonalAxes[1].x + (-subZ) * g_WorldMapTileDiagonalAxes[1].z;
        if (sum < 0) {
            *(s32*)0x1F800000 = 0x80;
            *(s32*)0x1F800008 = -0x80;
            *(s32*)0x1F800010 = 0;
            *(s32*)0x1F800018 = -0x80;
            *(s32*)0x1F800004 = WORLD_MAP_TILE_POS[3].vy - WORLD_MAP_TILE_POS[0].vy;
            *(s32*)0x1F800014 = WORLD_MAP_TILE_POS[2].vy - WORLD_MAP_TILE_POS[0].vy;
        } else {
            *(s32*)0x1F800000 = 0x80;
            *(s32*)0x1F800010 = 0x80;
            *(s32*)0x1F800008 = 0;
            *(s32*)0x1F800018 = -0x80;
            *(s32*)0x1F800004 = WORLD_MAP_TILE_POS[1].vy - WORLD_MAP_TILE_POS[0].vy;
            *(s32*)0x1F800014 = WORLD_MAP_TILE_POS[3].vy - WORLD_MAP_TILE_POS[0].vy;
        }
    } else {
        sum = (subX - 0x10000) * g_WorldMapTileDiagonalAxes[0].x + (-subZ) * g_WorldMapTileDiagonalAxes[0].z;
        if (sum < 0) {
            *(s32*)0x1F800000 = -0x80;
            *(s32*)0x1F800008 = -0x80;
            *(s32*)0x1F800010 = -0x80;
            *(s32*)0x1F800018 = 0;
            *(s32*)0x1F800004 = WORLD_MAP_TILE_POS[2].vy - WORLD_MAP_TILE_POS[1].vy;
            *(s32*)0x1F800014 = WORLD_MAP_TILE_POS[0].vy - WORLD_MAP_TILE_POS[1].vy;
        } else {
            *(s32*)0x1F800000 = 0;
            *(s32*)0x1F800008 = -0x80;
            *(s32*)0x1F800010 = -0x80;
            *(s32*)0x1F800018 = -0x80;
            *(s32*)0x1F800004 = WORLD_MAP_TILE_POS[3].vy - WORLD_MAP_TILE_POS[1].vy;
            *(s32*)0x1F800014 = WORLD_MAP_TILE_POS[2].vy - WORLD_MAP_TILE_POS[1].vy;
        }
    }
    OuterProduct0(pScratch->edges + 1, pScratch->edges, pScratch->edges + 2);
    VectorNormal(pScratch->edges + 2, pScratch->edges);
    ((WorldMapPos*)&pScratch->edges[1])->x = (x >> 12) & 0x7F;
    ((WorldMapPos*)&pScratch->edges[1])->z = -((z >> 12) & 0x7F);
    new_var = 0x80;
    if (pCell->flags & new_var) {
        height = (s16)pScratch->cornerHeight[1];
        ((WorldMapPos*)&pScratch->edges[2])->x = 0;
    } else {
        height = (s16)pScratch->cornerHeight[5];
        ((WorldMapPos*)&pScratch->edges[2])->x = new_var;
    }
    do {
        ((WorldMapPos*)&pScratch->edges[2])->z = 0;
    } while (0);
    do {
        ((WorldMapPos*)&pScratch->edges[2])->y = height;
    } while (0);
    WorldMapInterpolatePlaneHeight((WorldMapPos*)&pScratch->edges[1], (WorldMapPos*)&pScratch->edges[2], (WorldMapPos*)pScratch->edges);
    return ((WorldMapPos*)&pScratch->edges[1])->y << 12;
}
#endif




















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
    return (pCell->unk3 >> 2) & 0xF;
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

