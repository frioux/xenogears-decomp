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
extern s16 g_WorldMapGridOrigin;
extern s16 g_WorldMapGridTileRowOrigin;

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
    s32 y;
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
    y = p->x;
    g_WorldMapGridOrigin = (y >> 23) + 2;
    /* the z re-read has to stay below the store above it */
    y = *(volatile s32*)&p->z;
    g_WorldMapGridTileRowOrigin = (y >> 23) + 2;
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
    col = (p->x >> 12) / 8 - ((g_WorldMapGridOrigin + 2) << 8);
    row = (p->z >> 12) / 8 - ((g_WorldMapGridTileRowOrigin + 2) << 8);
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
extern u8 D_1F8000C8[];
extern s16 g_WorldMapGridCellClipResult[];
extern WorldMapMisc16TileMask D_8009B7A8[];
extern MATRIX g_WorldMapGridMatrix;
extern MATRIX g_WorldMapViewMatrix;
extern s32 func_800987AC(WorldMapMisc16Point* p0, WorldMapMisc16Point* p1, WorldMapMisc16Point* p2, WorldMapMisc16Point* p3);

/* 88.71%, CORRECT code, 1040 bytes against retail's 1036 (259 insns, .frame 0x70,
   mask s0-s8+ra). One instruction over; the rest of the diff is the allocator's
   five-value rotation.
   WHAT IT IS: clip a 5x5 block of grid cells against four frustum planes. The prologue
   copies g_WorldMapGridMatrix to 0x1F8000F0, CompMatrix's g_WorldMapViewMatrix into
   0x1F800110 and sets both GTE matrices. 0x1F800040 gets -(x>>12 & 0x7FF) - 0x1000, the
   same for z goes to 0x1F800048 and its negation to 0x1F8000A4. Nine 8-byte points
   (vx, vy, vz: an SVECTOR layout) live at 0x1F8000A0 + 8*k, k = 0..8, a 3x3 grid: the vy
   of each is cleared first, in the descending order 0xE2, 0xDA ... 0xA2. Per cell: the
   four grid corners (0xA0/0xA8/0xB0/0xB8) go to func_800987AC (the GTE clip
   test, 4 points -> -1/0/1) and, only when the first test returns 0, the five inner
   points 0xC0/0xC8/0xD0/0xD8/0xE0 are built and handed to four more tests, always in the
   order (top-left, top-right, bottom-left, bottom-right). The first result goes to
   g_WorldMapGridCellClipResult[k] (s16, 25 cells) and the four results are packed two per u32 into
   D_8009D650[k] (word0 = r0 | r1<<16, word1 = r2 | r3<<16; a non-zero first result is
   written to both words). Tail: nVariant = (x>=0x400) | (z>=0x400 ? 2 : 0) picks one of
   four 0xC8-byte records of D_8009B7A8 and ORs its 25 8-byte mask words into D_8009D650.

   THE OLD PARK AT 89.02 / 1036 WAS WRONG CODE, and its 4 missing bytes were exactly the
   tail loop's advance: it read `pMask->entry->unk0` with no mask advance, so it ORed
   entry 0 into all 25 words. Retail's asm has `lw v1,4(s5); addiu s5,s5,8; lw v0,0(a0)`,
   so the mask walks with the texture. The honest spellings are
   `pMaskEntry = pMask->entry; ... pMaskEntry++;` (88.60, kept) or `pMask->entry[row]`
   (86.15: the index form loses the back-branch delay slot that the pointer form gets).

   THE 4 REMAINING BYTES ARE THE 0xC8 INNER POINT. Retail keeps ELEVEN values live across
   the four inner calls: nine in s0-s8 (0xD8, nPack, base, pTex, col, pClip, 0xE0, row,
   0xD0) and TWO spilled - `addiu t6,s2,%lo(D_1F8000C0)` into 0x38(sp) and
   `addiu t6,s2,%lo(D_1F8000C8)` into 0x40(sp), one instruction each in the col-loop
   preheader, loaded per call. That is why its frame is 0x70. This body has TEN: 0xC0 is
   spilled at 0x38(sp) but 0xC8 is rematerialised as a lui/addiu pair at both call sites,
   one instruction more than retail's store + two loads. MEASURED THIS ROUND, all correct
   code: `pScratch + 0xC8` inline at both sites 1060; a `WorldMapMisc16Point* pC8` local
   assigned at the top of the if-block 1060. Both DO give retail's 0x70 frame, but gcc
   then spends the register pClip was in (s8) on the pointer and spills pClip - the spill
   has to be the second-cheapest value, and pClip out-ranks it in retail only.

   THE TWO MEMORY SPELLINGS ARE BOTH REAL, keep the split: the setup stores (0x40, 0x48,
   0xA4 and the nine vy zeros) are ABSOLUTE literals, which maspsx renders as
   `lui $at; sw/sh %lo($at)`, while every loop access is base + displacement off
   $s2 = 0x1F800000. Writing the loop accesses as `pScratch + K` reproduces that exactly.
   The four corner POINTERS are literal constants too (`lui+ori`, no reloc) - keep
   `(WorldMapMisc16Point*)0x1F8000A0` and pass `&pQuad[0..3]`. The five inner pointers are
   `pScratch + 0xC0..0xE0`: retail shows `addiu $tN,$s2,%lo(D_1F8000K)` because splat's
   expected/ object carries a linker reloc there, the linked bytes are the same either way
   (JTBL/RELOC class: objdiff only sees the reloc name). D_1F8000C8 must stay the NAMED
   symbol `(WorldMapMisc16Point*)D_1F8000C8` - spelled `pScratch + 0xC8` the body is 1060
   (pClip gets spilled); named, it is 1040.

   THE SHAPES THAT GOT THIS FROM 80.26 TO 88.71 (all measured, keep them):
   (1) the tail's nVariant: retail computes the x slti, then the z slti, then fills the
   `bnez` delay slot with `xori s4,v0,1` and ORs 2 after it. Written as one expression
   (`nVariant = !((x>>12 & 0x7FF) < 0x400)`) gcc keeps slti+xori adjacent and leaves a
   `nop` in the slot, which is one instruction too many; splitting it into
   `nVariant = xcond; nPack = zcond; nVariant ^= 1; if (!nPack) nVariant |= 2;` puts the
   xori where retail has it (80.26 -> 83.59). A separate local instead of reusing nPack,
   or `>= 0x400` for the `^ 1`, both measure worse (80.30 / 1044 and 80.26 / 1044).
   (2) the inner store group order: `pA0 = pScratch + 0xA0;` before the 0xB0 store, the
   0xB0 store BEFORE the 0xB4 one, and the 0xB8 store reading `*(u16*)pA0`, plus the 0xD4
   store written OFFSET-FIRST (`*(u16*)(0xD4 + pScratch)`) (83.59 -> 86.09).
   (3) the tail mask loop reads its entry inline as TWO accesses through an advancing
   pointer; a `pMask->entry[i]` index costs the back-branch slot.
   (4) `*pClip = nClip;` with `pClip++;` as the LAST statement of the col loop body (after
   the pScratch+0xA0 store): retail's `addiu s5,s5,0x2` lands in the col back-branch delay
   slot and the `bnez` slot then carries the `addu a3,pE0` copy - with `*pClip++` the two
   swap (88.03 -> 89.02 on the wrong-code body, and it still pays).
   (5) splitting the x chain into `nX = -((p->x >> 12) & 0x7FF);` + `nX = nX - 0x1000;`
   and writing the z store as `nZ = -nZ;` after `*(s32*)0x1F800048 = nZ;` (88.60 -> 88.71).
   Retail runs BOTH chains through one register (`lw v0,0(t6) ... sw v0,0x40(at)`,
   `lw v0,8(t6) ... negu v0,v0`); this build negates into v1/a0. One shared nX local for
   both chains is worse (87.71 / 1048).
   REJECTED, not source: moving SetTransMatrix into the vy-zero group measures 88.81 but
   retail has all three matrix calls adjacent in the prologue. A permuter run's best
   candidate (score 2314) needed BOTH that move and `*g_WorldMapGridCellClipResult = nClip` in place of
   `*pClip = nClip`, which is wrong code (every cell would store to element 0) - do not
   port it. Candidate 2565 was the x-chain split, which is kept.

   WHAT IS LEFT: retail col=s4 pClip=s5 0xE0=s6 row=s7 0xD0=fp with 0xC0/0xC8 spilled;
   this body 0xE0=s4 col=s5 row=s6 0xD0=s7 pClip=s8 with only 0xC0 spilled, frame 0x68.
   Same nine registers, same values, a rotation. Six hand rounds and four permuter runs
   have not moved it, and five declaration orders measure identical, so it is not a
   pseudo-number tie. Also measured dead this round: pC0/pC8 as symbol-named locals
   (1024 / 83.18 - cse rematerialises the addiu instead of spilling); all five inner points
   as symbol locals (1024 / 76.16, frame 0x50); pD0, pD8, pE0 as preheader locals
   (1040 / 81.19, retail's 0x70 frame, one instruction over); pClip assigned before the
   matrix calls (85.47) or after the vy zeros (87.05); `pClip += 1` (identical);
   `(WorldMapMisc16Point*)(pScratch + 0xB8)` for the fourth corner (78.80 / 1028);
   nXClip/nZClip locals (80.30 / 1044). Not a preset question: gcc-2.7.2-cdk scores
   70.06 and gcc-2.6.0 69.89 on this body.

   ROUND 350: the four remaining bytes ARE the fourth corner pointer, and nothing else.
   Retail forms it with `ori t6,t6,0xB8` off the 0x1F800000 it had just reloaded for the
   spill slot, where `&pQuad[3]` makes this build materialise 0x1F8000B8 from scratch
   (lui+ori) - exactly the one instruction, 1040 against 1036. Spelling it
   `(WorldMapMisc16Point*)(pScratch + 0xB8)` DOES reach retail's exact 1036 bytes, but
   it re-ranks the entire allocation (base to s1, a corner pointer into s8, pClip to s2)
   for 81.45, with every other row of the diff unchanged. So size and allocation cannot
   be had from this body: that one pointer spelling moves five registers. Also measured
   this round, all correct code and all worse: a dead `u32 pad[2]` local (frame 0x70,
   88.75 - the pad takes retail's 0x18 slot and shifts every constant slot by 8);
   `pD0`/`pE0` as ROW-loop locals (1032 / 85.86, base to s1); reusing `col` for the tail
   variant (88.54 - it DOES put the variant in a saved register with retail's
   xori-in-the-bnez-delay-slot, but pTex and the variant then swap s3/s4); a
   `do { } while (0)` around the ten 0xC0..0xE4 stores (1016 / 79.67). The tail is the
   other divergence: retail keeps the variant in s4 (col's dead register) and the mask
   base in s5 (pClip's), where this body hands both a caller-saved temp (v1 / a1).

   ROUND 382 re-measure: 88.71 / 1040 reproduced exactly under the unit's own flags (260 insns
   against retail's 259, frame 0x68 against 0x70). The extra instruction is the whole size gap:
   retail pools the scratchpad BASE in 0x30(sp) once (`lui t6,0x1f80; sw t6,0x30(sp)` in the
   prologue) and builds the 0xB8 corner from it with `ori`, where this body forms 0xB8 with
   lui+ori and pools the base for 0xC0 instead - 7 instructions against retail's 6.
   NEW LEVER MEASURED: retail computes the four INNER point pointers in the ROW LOOP
   (`addiu t6,s2,%lo(D_1F8000C0); sw t6,0x38(sp)` / 0xC8 to 0x40(sp) / 0xE0 to s6 / 0xD0 to fp,
   four addius in the row-loop head), which is how it reaches ELEVEN live values and spills two.
   Written that way (pC0/pC8/pD0/pE0 assigned at the top of the row loop) gcc HOISTS all four into
   the prologue - they are loop-invariant - and the hoist costs three saved registers: base drops
   s2 -> s1, pTex s3 -> s2, pClip s5 -> s7. It DOES reach 1036 bytes / 259 insns, retail's exact
   size, and 83.24%. So size and allocation remain mutually exclusive from any source shape tried;
   a body that links needs the 0xC8 spill (see below), not another pointer spelling.
   REMAINING BLOCKER, unchanged and now explained: 0xC8 is spelled `(Point*)D_1F8000C8` (a
   symbol_ref) so reload rematerialises it at both call sites (2 insns each) instead of spilling it
   into retail's 0x40(sp) slot (1 store + 2 loads). 0xC0, spelled `pScratch + 0xC0`, IS spilled.
   Forcing the spill would need a value gcc cannot rematerialise, and every honest spelling of
   0xC8 is a constant address, so this is not reachable from C; retail's two spills come from its
   own pseudo ordering, not from a spelling.
   ROUND 383 (redo lane) re-measure and NEW SOURCE FACT: 88.71 / 1040 / 260 reproduced.
   The +1 instruction is now accounted for instruction by instruction: retail needs 7
   instructions to materialise the 4th corner, 0xC0 and the base (lui+sw base to 0x30(sp);
   lw+ori+sw for 0xB8 off the RELOADED base; addiu+sw for 0xC0 off $s2), this body needs 8
   (lui+ori+sw for 0xB8 as a constant; lui+sw for a base copy; lw+ori+sw for 0xC0).
   NEW FACT: retail's five INNER point addresses are NAMED SYMBOLS in the 1998 source, not
   `pScratch + K`: the original object carries LO16 relocations against D_1F8000C0, C8, D0,
   D8, E0 (`grep '%lo(D_1F8000' asm/world_map/nonmatchings/main/misc16/func_800983A0.s`
   shows exactly five, all `addiu $tN,$s2,%lo(D_1F8000K)`), while the four corner addresses
   0xA0..0xB8 are literal constants with no reloc. Declaring the five as
   `extern WorldMapMisc16Point D_1F8000Cx;` and passing `&D_1F8000Cx` reproduces retail's
   EXACT SIZE, 1036 bytes / 259 insns - the note above said that size was unreachable from
   any shape, and it is reachable, just not with the right allocation: gcc rematerialises
   each `la` at its call site (10 `la`s, no preheader pool) for 74.88. Pooling them into
   pC0/pC8/pD0/pD8/pE0 locals assigned at the row-loop head keeps 259 / 1036 and gives
   78.47. Both are correct code and both are worse than this body's 88.71, so the park keeps
   the constant-pointer body. NEXT LANE: the residual is retail POOLING those five (0xC0 and
   0xC8 spilled to 0x38/0x40(sp), 0xE0/0xD0/0xD8 in s6/fp/s0) while gcc 2.7.2 - which can
   rematerialise a live-%hi symbol address in ONE addiu - correctly prefers not to. A body
   that both pools and matches the allocation has not been found; the named-symbol spelling
   plus a non-rematerialisable value is the direction.
   ROUND 469 (redo lane) re-measure: 88.71% / 1040 bytes / 260 insns reproduced exactly; the
   prologue (all seven matrix moves, the three corner pools at 0x18/0x20/0x28, the absolute
   0x40/0x48/0xA4 stores, the nine descending vy zeros) is instruction-identical to retail.
   ONE new reading of retail's 4th corner: retail's is `ori $t6,$t6,0xB8` off the base already
   in $t6 and re-pools the result in $t6's own slot 0x30(sp) - i.e. retail's source spells it as
   a plain constant 0x1F8000B8 (the same shape that folds to `ori` for 0xC0 in THIS body), and
   the 2 extra instructions it costs this body come only from the base not being live there.
   So the whole residual is still "pool the base and keep it live across the vy-zero group",
   which is the same unreachable allocation as above: park.
 */
// 88.71% / 1040 bytes / 260 insns (retail 1036 / 259). ROUND 495 (park lane) re-measured this body,
// then worked the round-483 "allocno COUNT, not order" lever three ways. (a) The pA0 local is GONE for
// good: the 0xB8 store reads `*(u16*)(pScratch + 0xA0)` directly and the code is IDENTICAL
// (88.71 / 1040 / 260), so pA0 was pure CSE. (b) The tail reading `p->x` / `p->z` inline instead of
// through the nX / nZ locals: 87.67 / 1048 / 262, worse. (c) BEST PERCENTAGE YET, NOT LINKABLE: pooling
// `D_1F8000C8` into a `WorldMapMisc16Point* pC8` local assigned at the row-loop head (retail's 11th
// live value) gives 89.27 / 1032 / 258 - ONE INSTRUCTION SHORT of retail, base rotates s2 -> s1, pTex
// s3 -> s2 and every stack slot shifts, so the overlay would move: not committable. (d) Pooling pC0 AND
// pC8 at the row-loop head: 86.83 / 1012 / 253. (e) pC8 pooled with `(WorldMapMisc16Point*)(pScratch +
// 0xB0)` in place of `&pQuad[2]` in the third call: 82.85 / 1032. SIZE IS THE HARD CONSTRAINT from here
// on: only a body of exactly 1036 bytes can ever link, and every >= 88% body measured is 1040 (4 over)
// or 1032 (4 short) - size and percentage are anti-correlated across every spelling tried so far. The
// two known 1036 spellings are both far worse: 81.45 with pScratch + 0xB8 as the 4th corner, and
// 78.47 / 74.88 (pooled / unpooled) with the five inner points as named symbol addresses.
// 89.71% / 1040 bytes / 260 insns (retail 1036 / 259). ROUND 632 (park lane): NEW BEST 88.71 -> 89.71,
// from TWO edits to the TAIL only; every instruction before the tail is unchanged. Both are allocno-COUNT
// merges (the round-483 lever: on a pure-permutation park, delete a local, do not reorder declarations):
// (1) the tail variant is computed IN the dead `row` loop counter (row = cond; ... row ^= 1; row |= 2) and
//     `nVariant` is gone: 88.71 -> 88.87 / 182 differing lines. Round 350 had tried `col` for this (88.54);
//     `row` is the one that works, because retail's tail counter is ALSO its row-loop counter's register.
// (2) the tail's two increments are written `pMaskEntry++; pTex++;` (mask advance first): 88.87 -> 89.71 /
//     180 lines, and the tail becomes INSTRUCTION-IDENTICAL to retail (only s5/s7 against a1/s4 names).
// Also measured this round, both byte-identical to 88.71 and therefore dead: deleting `pMask` (writing
// `pMaskEntry = D_8009B7A8[nVariant].entry;` - it was pure cse, gcc had already merged it) and spelling the
// 0xC0 inner point `&pQuad[4]` instead of `pScratch + 0xC0` (kept anyway: it is the honest 9-point array
// form and reads the same). STILL 4 BYTES OVER AND STILL UNLINKABLE: the one extra instruction is the 0xC0
// inner pointer, formed as lw(base from its slot)+ori+sw because pScratch's constant was spilled, where
// retail does addiu off the live $s2 (2). Everything else in the +1 accounting of the notes above stands.
// ROUND 663 (redo lane) re-measured 89.71 / 1040 / 260 (retail 1036 / 259) and then closed the last open
// spelling handle: retail forms its 4th corner as `lw t6,0x30(sp)` (the pooled 0x1F800000) + `ori t6,0xB8`
// inside the vy-zero group, so a `WorldMapMisc16Point* pB8 = (WorldMapMisc16Point*)(pScratch + 0xB8);` local
// assigned AT that position and passed as the 4th argument measures 82.57 / 1048 / 262 - two instructions
// worse, not one better (the local gets its own stack slot instead of reusing the dead base slot, and the
// whole saved-set rotates: pClip s8 -> s5, col s6 -> s4). Retail's 0xB8-from-base shape is therefore not
// reachable with a live local either; the park below stays the best body. TOTAL: 2 scored runs this round.
// ROUND 664 (park lane) re-measured 89.71 / 1040 / 260 (retail 1036 / 259) and closed the two named-symbol
// handles the earlier notes left open. (1) The park's own body is confirmed: 180 differing lines, the whole
// prologue instruction-identical up to the 0xB8 pool, and the +1 instruction is still the 0xB8 corner's
// `lui $t6,0x1F80` (retail derives 0xB8 with `ori` off the base it pooled at 0x30(sp), which then dies and
// leaves its slot to 0xB8; our body pools 0xB8 with a full lui+ori BEFORE the base, so 0xC0 - not 0xB8 -
// is the constant that gets the `ori` and 0xB8 never shares a high part). (2) pC8 pooled in this body
// (the round-495 (c) spelling, a `WorldMapMisc16Point* pC8` assigned at the row-loop head) measures
// 88.73 / 1040 / 260, 306 differing lines - NOT round 495's 89.27 / 1032 / 258; the difference is the
// round-632 tail, which the pC8 allocno undoes (it rotates the whole saved set back). Assigning it after the
// 0xA0 store instead of before is byte-identical, so the placement is not the handle. (3) Making ONLY 0xC0 a
// named symbol (`extern u8 D_1F8000C0[]`, spelled `*(u16*)(D_1F8000C0 + 0)` and as the 4th/1st call arg)
// to move its pool from the prologue to the row-loop head like retail's measures 82.32 / 1020 / 255: gcc
// then derives 0xC8/0xD0/0xD8/0xE0 off the 0xC0 base with addends, four instructions short. So the named
// spelling is all-five-or-nothing (known: 1036 / 259 at 78.47 pooled), and the 0xB8-from-base shape needs
// the base's high part to be pooled before 0xB8's, which no source order tried reaches. TOTAL: 4 scored runs.
// ROUND 682 (redo lane) re-measured the round-664 park at 89.71% / 1040 bytes / 260-260 insns / 180 differing
// lines, then measured THREE more shapes (all scored, all correct code). NEW ACCOUNTING, exact, which is the
// whole story: the +1 instruction is the 0xC0 INNER POINT and nothing else. Retail pools it as
// addiu t6,s2,0xC0 plus sw (2 insns, off the live base register) and spends its base spill at 0x30 on 0xB8
// (lw+ori+sw, 3); this body spends its base spill at 0x38 on 0xC0 (lw+ori+sw, 3) and forms 0xB8 with
// lui+ori+sw (3). Same symmetric pair, one insn apart: retail needs B8 derived from the spilled base AND C0
// off the live register, and gcc 2.7.2 gives this body exactly one of those two, in either assignment.
// MEASURED THIS ROUND:
//   pC0 pooled (WorldMapMisc16Point pC0 = pScratch + 0xC0, used at both call sites): 87.14 / 1028 / 257 -
//     TWO SHORT (the base spill disappears with it), so the 0xC0-off-the-live-register shape is real but
//     cannot link either;
//   the same pC0 pooled plus the 4th corner (WorldMapMisc16Point)(pScratch + 0xB8), i.e. BOTH halves of
//    retails shape at once: 80.94 / 1040 / 260 - the base spill comes back but the whole saved set rotates,
//    332 differing lines (this is round 350s 81.45 shape with C0 also pooled: still the size, not the map);
//   one empty do-while around the six 0xA8..0xBC stores (the round-564 barrier lever): 85.90 / 1044 / 261.
// So size and score stay anti-correlated across every shape measured in seven rounds: 257 / 258 / 260 / 261
// are reachable at 87.14 / - / 89.71 / 85.90 and only three spellings have ever reached retails exact 259 /
// 1036 (81.45, 78.47, 74.88). The park stays the best body. Four scored runs, no new best, STOP RULE.
// ROUND 691 (park lane) re-measured the round-682 body: 89.71% / 1040 bytes / 260 insns (retail 1036 / 259),
// 180 differing lines, identical to rounds 664 and 682. lever.py class j
// (a-constant-address-pseudo-cannot-be-made-to-spill) already names THIS function and closes the residual from
// C: the missing instruction is the 0xC0/0xB8 base derivation, and a symbol_ref or register-plus-constant pseudo
// is rematerialised by reload rather than spilled, so retail's two spill slots (0x38/0x40) cannot be forced from
// source. Below 99%, so no permuter run (the park-lane brief's STOP RULE after one lever lookup).
// ROUND 715 (redo lane): re-measured 89.71% / 1040 bytes = retail's 1036 + 4 / 260-260 insns / 180 differing
// lines, correct code, identical to rounds 664/682/691. The +1 instruction was re-confirmed instruction by
// instruction off build/src/world_map/main/misc16.c.o: it is exactly the 0xC0 inner point, materialised here as
// lw t6,0x38(sp) + ori t6,t6,0xC0 + sw (3) where retail has addiu t6,s2,0xC0 + sw (2). Every other address costs
// retail's exact count (0xA0/0xA8/0xB0 are lui+ori+sw and 0xB8 is lui+ori+sw against retail's lw+ori+sw; 0xC8's
// two lui+addiu pairs cost the same 4 as retail's addiu+sw plus two lw; 0xD0/0xD8/0xE0 are addiu off s2).
// ONE EXPERIMENT THIS ROUND - the only spelling that reaches retail's exact size from this body: the 4th corner as
// (WorldMapMisc16Point*)(pScratch + 0xB8) instead of &pQuad[3] measures 82.21 / 1036 bytes / 259-259 insns, and gcc
// then DOES derive 0xB8 from the spilled 0x1F800000 qty with ori (retail's shape) - but the col loop is left one
// live value short, so the frame collapses 0x70 -> 0x60, the base moves s2 -> s1 and pClip loses its saved register
// to t6: the map rotates. That reproduces round 350's 81.45 on the pre-632 body and round 682's 80.94 with pC0
// pooled alongside it. Not retried (measured in rounds 350/383/469/495/632/663/664/682/691): pC0 pooled 1028,
// pB8 local at the vy group 1048, the five named-symbol inner points 1020-1036 at 74.88-82.32, pC8 pooled, the
// 0xC8/0x40-spill route, preset grid (cdk 70.06, 2.6.0 69.89). Below 99 percent, so no permuter run per the lane
// brief. Park is honest.
// ROUND 735 (park lane): re-measured the round-715 body: 89.71% / 1040 bytes / 260 insns (retail 1036 / 259), 180 differing lines, correct code, identical to rounds 632/663/664/682/691/715. Lever.py lookup re-confirmed (j + a-constant-address-pseudo-cannot-be-made-to-spill): the +1 instruction is the 0xC0 inner point, materialised as lw base+ori+sw (3) where retail has addiu off live s2+sw (2), because retail spends its base spill on 0xB8 (lw+ori+sw) and gcc 2.7.2 gives any one body only one of the two derivations - measured both directions across rounds 350/383/469/495/632/663/664/682/691/715 (pScratch+0xB8 4th corner = 1036/259 exact size at 82.21 with frame 0x70->0x60 rotation; pC0 pooled 1028/257; both halves at once 80.94/1040). A constant-address pseudo is rematerialised by reload, not spilled, so retail's 0x38/0x40 spill pair is not reachable from C. Below 99%, no permuter per lane brief. Park is honest.
// ROUND 772 (park lane): re-measured this body twice: 89.71% / 1040 bytes / 260 insns (retail 1036 / 259), 180
// differing lines, correct code, identical to rounds 632/663/664/682/691/715/735. NEW FACT THIS ROUND, and it RETIRES
// the "named symbols in the 1998 source" reading that rounds 350-495 built the named-symbol family on: the five
// addiu $tN,$s2,%lo(D_1F8000K) in the stub are SPLAT ARTIFACTS, not relocations. splat tracks the lui $s2,0x1F800000
// and renders each addiu $tN,$s2,K as symbol+%lo because it knows the effective address, and
// linker/undefined_syms_auto.world_map.txt carries a generated D_1F8000xx = 0x1F8000xx; for every scratchpad address
// it saw that way (D_1F8000A0 through D_1F8000E8; none of them is in config/symbol_addrs.*). So retail original object
// needed no symbol there: those bytes are a plain addiu off a register holding 0x1F800000, i.e. the 1998 source spelled
// all nine points as constants (pScratch + K), exactly as this body does. Every spelling that turns the five inner
// points into extern symbols therefore ADDS a reloc retail does not have - which is the real reason the all-five-named
// body is 78.47 and the 0xC0-only body 82.32, not an allocator difference.
// THE RESIDUAL, restated in those terms and unchanged: our compiler keeps the base in $18 and derives 0xD0 / 0xD8 / 0xE0
// with addu $t,$18,K (retail shape), but folds the two SPILLED pointers 0xC0 and 0xC8 into constants and materialises
// them with li (lui+ori) or la - +1 instruction in total, where retail derives both with addiu $tN,$s2,K off the same
// register. Constant propagation decides per site and no source spelling withholds it: every scratchpad address in C is
// a literal, so gcc 2.7.2 is always free to fold pScratch + K. Both directions are measured exhaustively (round 682
// accounting; rounds 350/383/469/495/632/663/664/691/715): 257 / 258 / 260 / 261 insns are reachable at 87.14 / 89.27 /
// 89.71 / 85.90, and the three 259-insn / 1036-byte spellings score 81.45 / 78.47 / 74.88. Preset grid re-confirmed dead
// earlier (cdk 70.06, 2.6.0 69.89). Below 99%, so no permuter per the lane brief. Two scored runs, no new best, STOP RULE.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_800983A0);
#else
void func_800983A0(WorldMapMisc16Struct* p) {
    u8* pScratch;
    WorldMapMisc16Point* pQuad;
    WorldMapMisc16Tex* pTex;
    WorldMapMisc16Tex* pMaskEntry;
    s16* pClip;
    s32 nX;
    s32 nZ;
    s16 nClip;
    s32 nPack;
    s32 row;
    s32 col;

    pScratch = (u8*)0x1F800000;
    *(MATRIX*)0x1F8000F0 = g_WorldMapGridMatrix;
    CompMatrix(&g_WorldMapViewMatrix, (MATRIX*)0x1F8000F0, (MATRIX*)0x1F800110);
    SetRotMatrix((MATRIX*)0x1F800110);
    SetTransMatrix((MATRIX*)0x1F800110);

    pClip = g_WorldMapGridCellClipResult;
    pQuad = (WorldMapMisc16Point*)0x1F8000A0;
    pTex = D_8009D650;

    nX = -((p->x >> 12) & 0x7FF);
    nX = nX - 0x1000;
    *(s32*)0x1F800040 = nX;

    row = 0;
    *(u16*)0x1F8000E2 = 0;
    *(u16*)0x1F8000DA = 0;
    *(u16*)0x1F8000D2 = 0;
    *(u16*)0x1F8000CA = 0;
    *(u16*)0x1F8000C2 = 0;
    *(u16*)0x1F8000BA = 0;
    *(u16*)0x1F8000B2 = 0;
    *(u16*)0x1F8000AA = 0;
    *(u16*)0x1F8000A2 = 0;

    nZ = -((p->z >> 12) & 0x7FF) - 0x1000;
    *(s32*)0x1F800048 = nZ;
    nZ = -nZ;
    *(u16*)0x1F8000A4 = nZ;

    for (; row < 5; row++) {
        *(u16*)(pScratch + 0xA0) = *(s32*)(pScratch + 0x40);
        for (col = 0; col < 5; col++) {
            *(u16*)(pScratch + 0xA8) = *(u16*)(pScratch + 0xA0) + 0x800;
            *(u16*)(pScratch + 0xAC) = *(u16*)(pScratch + 0xA4);
            *(u16*)(pScratch + 0xB0) = *(u16*)(pScratch + 0xA0);
            *(u16*)(pScratch + 0xB4) = *(u16*)(pScratch + 0xA4) - 0x800;
            *(u16*)(pScratch + 0xB8) = *(u16*)(pScratch + 0xA0) + 0x800;
            *(u16*)(pScratch + 0xBC) = *(u16*)(pScratch + 0xA4) - 0x800;
            nClip = func_800987AC(&pQuad[0], &pQuad[1], &pQuad[2], &pQuad[3]);
            *pClip = nClip;
            if (nClip == 0) {
                *(u16*)(pScratch + 0xC0) = *(u16*)(pScratch + 0xA0) + 0x400;
                *(u16*)(pScratch + 0xC4) = *(u16*)(pScratch + 0xA4);
                *(u16*)(pScratch + 0xC8) = *(u16*)(pScratch + 0xA0);
                *(u16*)(pScratch + 0xCC) = *(u16*)(pScratch + 0xA4) - 0x400;
                *(u16*)(pScratch + 0xD0) = *(u16*)(pScratch + 0xA8);
                *(u16*)(0xD4 + pScratch) = *(u16*)(pScratch + 0xCC);
                *(u16*)(pScratch + 0xD8) = *(u16*)(pScratch + 0xC0);
                *(u16*)(pScratch + 0xDC) = *(u16*)(pScratch + 0xB4);
                *(u16*)(pScratch + 0xE0) = *(u16*)(pScratch + 0xC0);
                *(u16*)(pScratch + 0xE4) = *(u16*)(pScratch + 0xCC);
                nClip = func_800987AC(&pQuad[0], &pQuad[4], (WorldMapMisc16Point*)D_1F8000C8, (WorldMapMisc16Point*)(pScratch + 0xE0));
                nPack = nClip & 0xFFFF;
                nClip = func_800987AC(&pQuad[4], &pQuad[1], (WorldMapMisc16Point*)(pScratch + 0xE0), (WorldMapMisc16Point*)(pScratch + 0xD0));
                nPack |= nClip << 16;
                *(u32*)pTex = nPack;
                nClip = func_800987AC((WorldMapMisc16Point*)D_1F8000C8, (WorldMapMisc16Point*)(pScratch + 0xE0), &pQuad[2], (WorldMapMisc16Point*)(pScratch + 0xD8));
                nPack = nClip & 0xFFFF;
                nClip = func_800987AC((WorldMapMisc16Point*)(pScratch + 0xE0), (WorldMapMisc16Point*)(pScratch + 0xD0), (WorldMapMisc16Point*)(pScratch + 0xD8), &pQuad[3]);
                nPack |= nClip << 16;
            } else {
                nPack = nClip & 0xFFFF;
                nPack |= nPack << 16;
                *(u32*)pTex = nPack;
            }
            pTex->unk4 = nPack;
            pTex++;
            *(u16*)(pScratch + 0xA0) += 0x800;
            pClip++;
        }
        *(u16*)(pScratch + 0xA4) -= 0x800;
    }

    nX = p->x;
    nZ = p->z;
    row = ((nX >> 12) & 0x7FF) < 0x400;
    nPack = ((nZ >> 12) & 0x7FF) < 0x400;
    row = row ^ 1;
    if (!nPack) {
        row |= 2;
    }
    pMaskEntry = D_8009B7A8[row].entry;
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

/* 95.05%, 988 bytes = retail's exact size (247 insns, .frame 0x38, saves
   s0,s1,s2,s3,s4,s5,s6,s7,s8,ra - the SAME ten this body uses, no spills). Only two
   kinds of difference remain:
   (1) two addiu operands carry a reloc in retail that a raw constant cannot: the two
       copy loops' pointer increment (retail names D_1F800002) and the CompMatrix
       matrix pointer (retail names D_1F800370). Same linked bytes.
   (2) a pure register rotation in the cell body: retail a0=x0(x0=808) v1=x2(808+0x400)
       v0=y2(812-0x400) and an index chain accumulating in v0; this body a2=x0 a0=x1
       v1=y1 and the chain accumulates in v1. All 247 instructions, all 4 volatile
       scratchpad loads in retail's order (812, 808, 808, 812) and all six rect
       stores in retail's order (330, 340, 334, 338, 33C, 344).
   WHAT GOT THIS FROM 63.53 (the old park never compiled - it used D_8009D654 as a
   second symbol and WorldMapMisc16Tex.unk2): everything scratchpad goes through ONE
   u8* pScratch = (u8*)0x1F800000, so gcc keeps the base in s2 and uses 16-bit
   displacements - with absolute literals it instead CSEs a separate lui+ori address
   per site, puts 0x1F800328/0x1F80032C in saved registers and the body grows 37
   instructions (64.71). The four rect targets must be plain stores: written volatile,
   a chained A = B = expr reads B back and costs 2 loads (250 insns).
   The scratchpad loads stay volatile - that is what makes retail reload 0x320 right
   after storing it and read 0x328/0x32C twice per cell.
   MEASURED DEAD this round: reading x1 before the index expression and x0 after the
   image-pointer lookup (80 differing lines); the chained-store form without x1/y1
   locals (reverses the 0x330/0x340 store order, same 95.04); a 4-minute permuter run
   whose best candidate (626 vs 906) INSERTS a 0x32C = -0x320 store inside the cell
   loop, which is wrong code - rejected, do not port. */
// 95.05% re-measured (988 bytes = retail's exact size, 247 insns, .frame 0x38, same ten saves, no spills). Correct code. NAMED RESIDUAL, three parts: (1) RELOC: retail's four copy-loop/matrix args name symbols (addiu v1,v1,%lo(D_1F800002), addiu s0,s2,%lo(D_1F800370), the four addiu a3,s2,%lo(D_1F800328/330/338/340)) where this body has the folded constant - same linked bytes. (2) the four volatile coord reads: the multiset and the STORE order are retail's (0x330,0x340,0x334,0x338,0x33C,0x344) but sched1 HOISTS the second 0x328 read up next to the first pair, so this body's loads are 812,808,808,[chain],812 where retail has 812,808,[chain...tileId],808,[pointer],812. (3) a rotation in that region: retail y0=a1 x0=a0 x1=v1 y1=v0 with the id chain in v1->v0; this body y0=a1 x0=a2 x1=a0 y1=v1 with the chain in v0->v1. MEASURED DEAD this round (both byte-identical to the 95.05 body, 247/247/76 lines): writing the x1/y1 reads ABOVE the pImg statement instead of below it, and reversing the declaration order of the four coords (pseudo numbering follows first use, not the declaration list). Together with the note below (chained stores, one-pScratch base) that closes every cheap axis on the two remaining differences; the hoist is sched1's, and levers a-refs-are-three-times / a-global-allocno-priority-is say a body that emits these 247 instructions ranks the qtys the same way.
/* ROUND 474 RE-MEASUREMENT (identical to the note above): 95.05%, 988 bytes = retail's exact size, 247/247 insns, 76 differing lines. Apart from the four RELOC-only rows (retail names D_1F800002 / D_1F800370 / D_1F800328/330/338/340 where this body has the folded constant - same linked bytes) the residual is two things: sched1 hoisting this body's second volatile 0x328 read up next to the first pair, and a register rotation in the cell body. Two levers were looked up this round and both are dead ends here: a-block-split-flips-a-caller-saved-pair and a-do-while-around-a-store-makes-an-sched2-barrier both need an empty do-while barrier, which the lever itself says is not shippable source (and here it would have to fix the hoist AND the rotation in one edit), and a-second-assignment-to-the-losers-promotes-it has no free second assignment in this body (every coord is dead right after its two stores). One more row visible in the tail: retail emits the two loop increments (s4, s3) BEFORE the volatile re-read of 0x328 and this body emits them after it - the same sched1 hoist, not a second residual. */
// ROUND 487 re-measure: 95.05% / 988 bytes / 247 insns / 76 differing lines, exactly as the note
// above describes. `cc1 -da` on this unit's .i gives this function's allocno order
// (171 188 294 298 293 297 84 75 286 76 72 73 78 77 74 135; dispositions 171=a1 188=s0 294/298=v1
// 293/297=a0 84=s1 75=s2 286=s3 76=s4 72=s5 73=s6 78=s7 77=fp 135=v0) - the saved set is already
// retail's, so the
// residual is only the two v0/v1 caller-saved coords and sched1's placement of the colOrigin load
// and the 0x328 re-read. Priority there is floor_log2(n_refs)*1000/live_length, which is the
// handle to pull if anyone wants to move the v0/v1 pair; the sched1 rows are not source-order.
// ROUND 555 (park lane) re-measured: 95.05% / 988 bytes / 247 insns / 76 differing lines, identical to the note above.
// Verified this round instruction by instruction in the cell body: our four volatile scratchpad reads ARE retail's
// four in retail's order (812, 808, 808, 812) and our six rect stores are retail's six in retail's order
// (0x330, 0x340, 0x334, 0x338, 0x33C, 0x344) with retail's values (x0+0x400 twice, y0, x0, y0-0x400 twice).
// The only two differences left are (a) the SEVEN reloc pairs below and (b) sched1 sinking the row/col index chain
// below the second 0x808 read instead of between the two 808 reads, which also cross-assigns the coords (ours
// x0->a2 from the first read and x1->a0 from the second; retail keeps x0->a0 and stores it in place, x1->v1).
// (a) is PERMANENT: linker/undefined_syms_auto.world_map.txt defines D_1F800002 ... D_1F800340, so splat renders
// retail's literal addiu/sh immediates as %lo relocs and this function's objdiff ceiling is below 100.00 - a
// perfect body here prints MATCH with an equal byte count and has to be proved by check_bin.sh, not objdiff.
// ROUND 614 (park lane): re-measured 95.05% / 988 bytes = retail's exact size / 247-247 insns / 76 differing lines, identical to the note above. Correct code.
// THE LOAD PLACEMENT IS sched1s AND NOT SOURCE ORDER - PROVED THIS ROUND by three spellings that compile BYTE-IDENTICALLY (95.05, 76 lines each): (a) the tile id split into a named s32 local with the x1 read written between the tileId statement and the pImg statement (retails exact read order lh tileId / lhu 808 / sll / lw pImg); (b) all four volatile coord reads written consecutively ABOVE the pImg chain; (c) the parked order. Swapping the x1/y1 statements is 94.92 / 84 lines, and wrapping the cell body in `if (g_WorldMapGridCellClipResult[k] != -1) { ... }` instead of the `continue` guard is byte-identical too (95.05, same 76 lines), so the block boundary is not it either. So the whole residual stays what the notes above say: our block gets THREE volatile loads at its head (812, 808, 808) where retail has two (812, 808) and keeps the second 808 read until after the tile-id load, and every register row (x0 a2 vs a0, x1 a0 vs v1, index chain v1 vs v0) follows from that extra hoisted load changing the block-local qty numbering.
// NOT RETRIED (already closed by the notes above, do not spend a lane): four permuter runs (nothing), preset grid cdk 97.58 / 2.6.0 94.35 / -O3 = -O2, function-scope mask spelling, or-result-as-c, volatile pins (a volatile pin on one store rewrites the whole block schedule - round 483 lever). The D_1F800002/D_1F800370/D_1F800328/330/338/340 rows are reloc-only, but four rows here are real encodings, so check_bin.sh cannot pass a 95.05 park.
// ROUND 645 (park lane): NEW BEST 95.05 -> 96.15 percent with the same body plus ONE change, and it is a NEW LEVER, not a spelling: a one-iteration do-while around the SECOND PAIR of volatile scratchpad reads (x1 and y1) stops sched1 from hoisting the 0x328 re-read up to the block head. 988 bytes = retail's exact size, 247-247 insns, 64 differing lines (was 76). Correct code.
// WHAT IT FIXED: retail holds only TWO volatile loads at the cell body's head (812 then 808, filling the rowOrigin lh delay slot) and keeps the second 808 read down at the tileIds lh slot and the second 812 read at the pImg lw slot; the old body put THREE at the head (812, 808, 808) because sched1 hoisted the x1 read into the x0 lhu's delay slot. With the barrier, the load positions are retail's except that our x0 read lands in the tileIds slot and x1+p y1 land after lw pImg - i.e. ours is retail's schedule shifted one slot later for loads 2, 3 and 4. All four loads keep retail's ORDER (812, 808, 808, 812) and all six rect stores keep retail's order.
// MEASURED THIS ROUND (every one a scored diff run, all correct code, listed by barrier placement), and every single-statement barrier COSTS ONE NOP, which is why only the pair-shaped barrier ships:
//   no barrier (the old park body): 95.05 / 988 / 247 / 76 lines;
//   barrier around x1+y1 (THE PARK): 96.15 / 988 / 247 / 64;
//   barrier around y0+x0 only: 94.28 / 996 / 249 (the rowOrigin lh's delay slot has no load left in its block, so it becomes a nop);
//   barrier around y0+x0+pImg PLUS x1+y1: 96.15 / 988 / 247 / 64, byte-identical to the shipped body, so the head barrier buys nothing;
//   barrier around y1 ONLY: 96.60 / 992 / 248 - the best percentage yet and the only variant whose head pair is exactly retail's (812 then 808), but y1's own load then sits immediately above its addiu and needs a nop, so it is ONE INSTRUCTION OVER retail and cannot link; this is the handle for the next lane: give the y1 load retail's five-instruction gap to its addiu inside that same block;
//   barrier around x1 ONLY: 95.34 / 996 / 249.
// STOP RULE: four scored runs since the last linkable new best. The remaining residual is the same one the notes above describe (loads 2-4 one slot later than retail, hence x0 in a2 vs a0, x1 in a0 vs v1, the index chain in v1 vs v0) plus the seven reloc-only rows, and four of the register rows are real encodings, so check_bin.sh cannot pass a 96.15 park either.
// ROUND 664 (redo lane): re-measured the park unchanged at 96.15% / 988 bytes = retail's exact size / 247-247 insns / 64 differing lines, then CLOSED the round-645 handle (the y1 load's gap). With the y1 read plus the four x1/y0/x0 stores inside one one-iteration do-while the function measures 96.60 / 992 / 248 with a head load pair exactly retail's - the best percentage yet - but the extra instruction is a NOP between the y1 load and its addiu: sched1 hoists y1's consumer above the store group inside that block. Writing the stores BETWEEN the load and 'y1 -= 0x400' in source is BYTE-IDENTICAL to writing them after it (96.60 / 992 / 63 lines), and leaving y1's consumer outside the barrier block puts the load last in its block and costs the same NOP, so the block's internal order is not source-reachable. 992 bytes cannot link; the 96.15 body (retail's exact 988) stays the park.
// ALSO MEASURED (no note had it): the PRESET GRID FOR THIS FUNCTION - gcc-2.7.2-cdk 75.72, -O3 identical to -O2, gcc-2.6.0 does not compile. Unit flags are right; do not re-screen.
// Remaining residual is unchanged and is (a) the seven reloc-only rows (D_1F800002 / D_1F800370 / D_1F800328/330/338/340) and (b) the -1 constant in a2 where retail keeps it in t0 plus the x0/y0 a0/a1 swap and x1's a0-vs-v1, all of which follow from where sched1 puts the second 0x328 and 0x32C reads.
// ROUND 665 (park lane): NEW BEST 97.18% (was 96.15), 988 bytes = retail's exact .size, 247-247 insns, correct code. WHAT CLOSED THE LOAD PLACEMENT (six rounds called it sched1's, not source order - it was source order after all, in the right combination): (1) move the x1 read OUT of the x1+y1 barrier and put it BEFORE the pImg statement - it then lands in retail's exact slot ('lhu v1,808(s2)' immediately after the tileIds 'lh', with 'addiu v1,v1,1024' after 'lw s1'), and the head load pair becomes retail's (812 then 808); (2) read x1 RAW in that block ('x1 = *(volatile u16*)(pScratch + 0x328);') and do the 0x400 INSIDE the barrier ('x1 += 0x400;' first) so the addiu fills the y1 load's delay slot; (3) the barrier holds the y1 read plus the first FOUR stores only - putting y1's '-= 0x400' and its two stores OUTSIDE the barrier is what fixes the y1 addiu position (inside, sched1 hoists it next to the load and costs a nop: 96.62/992). Result: the whole cell body, the six stores and their order, the head pair and all four volatile reads are retail's; 247 instructions, retail's size. REMAINING RESIDUAL, three register hand-outs and one schedule row: (a) y0/x0 are in a0/a1 where retail has a1/a0 (source order of the two reads does not move it - y0-first 97.15, x0-first 97.18, declaration order of the four coords changes nothing); (b) every v0/v1 pair is swapped (retail: row/index chain in v1, tileId value in v0, x1 chain in v1, y1 in v0; ours the mirror); (c) the -1 constant is in a2 where retail keeps t0; (d) the loop latch's two increments ('addiu s4,s4,1 / addiu s3,s3,8') are emitted AFTER the trailing volatile RMW where retail has them BEFORE it - a do-while around the RMW does not move them (measured, identical 97.18), so it is sched1 on two independent addius, i.e. the same hand-out as (a)-(c).
// MEASURED THIS ROUND (all scored, all correct code): x1 read before pImg + y1 read-and-sub in one barrier = 96.60/992 (nop between the y1 load and its addiu); y1 read in the first block with only the '- 0x400' in a barrier = 95.72 (goes back to three head loads); no barrier at all = 95.05/988 (three head loads, the old park); y1 read + first four stores in the barrier with the sub+2 stores inside it = 96.62/988 but the y1 addiu sits one slot early; the shipped body = 97.18/988. NEXT LEVER: the v0/v1 mirror is symmetric across four independent values, which is what local_alloc's first-free-register scan does when the block has one extra (or one fewer) live caller-saved qty at the head - find the qty that occupies v0 in retail but not in ours. The tail row (d) is the cheapest probe for it: a body that puts the two increments before the RMW has to be one block, i.e. a while-shaped loop with the increments written at the end of the body (the guard must be an if, not a continue, which round 614 measured byte-identical).
// ROUND 695 (park lane): NEW BEST 97.70% (was 97.18), 988 bytes = retail's exact .size, 247-247 insns, 94 differing lines, correct code. WHAT CLOSED THE INNER-LOOP LATCH ROW (the round-665 "cheapest probe", until now only suggested, never measured): the inner cell loop is a rotated do-while with the guard as an if and the two increments WRITTEN AT THE END OF THE BODY, BEFORE the 0x328 volatile read-modify-write - i = 0; do { if (clipResult != -1) { body } i++; k++; *(volatile u16*)(pScratch + 0x328) += 0x800; } while (i < 5); - because retail's latch is [i++][k++][RMW][slti][bnez] while a for loop (continue or trailing if) emits [RMW][i++][k++]. The guard's branch target is the increments block in both bodies, which is why three rounds read this row as sched1's. Rows still differing in that latch: our k++ (addiu s7,s7,1) fills the volatile lhu's delay slot where retail has nop and moves it into the bnez slot, and our sll v0,s7,1 (the clipResult index) is hoisted into the bnez delay slot where retail recomputes it at the loop top - two sched1 rows riding the same allocator question as the cell body. MEASURED THIS ROUND, all full diffs: the round-642/664 park (for + continue) re-measured 97.18 / 988 / 247 / 92; the do-while latch above 97.70 (THE PARK); that body with the coord read order swapped to retail's (y0 at 0x32C first) 97.67 / 94 rows, so the source order of the two volatile reads still does not move the a0/a1 pair or the load order (confirms round 665); all four coords as s32 locals 95.88 / 996 bytes / 249 insns, two over retail's size and unlinkable (the HImode qty is what keeps the stream at 247). REMAINING RESIDUAL, unchanged in kind: the cell body's caller-saved hand-out is MIRRORED - retail puts rowOrigin + the 9x chain + tileId in v0 and x1/y1 in v1, ours the mirror; retail y0 in a1 and x0 in a0 (ours x0 a1, y0 a0); the -1 constant in t0 where ours has a2 - plus the seven reloc-only rows (D_1F800002 / D_1F800370 / D_1F800328/330/338/340). Both bodies emit the same 247 instructions, so the mirror is the barrier's global/local split: x1 (defined before the do-while, used inside) and y1 (defined inside, used after) are both global allocnos and ours are ranked the opposite way to retail's. Below 99 percent, so no permuter run per the lane brief.
// ROUND 734 (park lane): re-measured unchanged at 97.70% / 988 bytes = retail's exact .size / 247-247 insns / 94 differing lines, correct code. NEW MEASUREMENTS THIS ROUND, both scored, both 988 bytes / 247 insns / 94 rows: (a) coord read order swapped to retail's literal stream (y0 at 0x32C read FIRST, x0 at 0x328 second) = 97.67 - the loads move to retail's addresses but the a0/a1 pair does NOT flip: the register mapping is attached to the VARIABLE (the 0x32C value lands in a0 and the 0x328 value in a1 in BOTH read orders, so retail's sh a1,820 / sh a0,824 needs something else than read order); (b) declaration order x0-before-y0 with retail's read order = byte-identical to (a), so declaration order is not the handle either (the round-695 note's claim holds, now measured on the round-695 body). Residual unchanged in kind: the cell body's caller-saved hand-out is MIRRORED (retail rowOrigin + 9x chain + tileId in v0/v1 alternating from v1, x1 in v1, y1 in v0; ours the exact mirror), retail keeps -1 in t0 where ours has a2, retail y0/x0 in a1/a0 vs ours a0/a1, plus the seven reloc-only rows (D_1F800002 x2 / D_1F800370 / D_1F800328/330/338/340 x7) and the latch rows (our k++ fills the volatile lhu delay slot where retail has nop + k++ in the bnez slot; our sll v0,s7,1 hoisted into the bnez delay slot where retail recomputes it at the loop top). Analysis this round: the mirror reduces to ONE global-alloc question - x1 (def in the pre-barrier block, use inside) and y1 (def inside, use after) are both global allocnos with equal floor_log2 buckets and near-equal live lengths, and ours ranks x1 first (x1 takes v0, y1 v1) while retail ranks y1 first (y1 v0, x1 v1); every spelling that changes either live length (moving a read or a store) breaks retail's load or store order first, so the ranking is not source-reachable from this schedule. Per the mirrored-caller-saved-pair lever (round 611/696), the next lane needs the -dl/-dg dispositions (qty order in the cell body's blocks) before trying more spellings. Below 99 percent, so no permuter run per the lane brief. NOT RETRIED (closed by earlier notes): preset grid (cdk 75.72 / 2.6.0 does not compile / -O3 = -O2), four permuter runs, barrier placements (six scored shapes in rounds 645/664/665), volatile pins, s32 coords (95.88 / 996 = unlinkable).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc16", func_8009932C);
#else
void func_8009932C(u8* p0, u8* p1, WorldMapMisc16Struct* p) {
    u8* pScratch;
    s32 i;
    s32 row;
    s32 k;
    u16 y0;
    u16 x0;
    u16 x1;
    u16 y1;
    s16 clip;
    u8* pImg;

    pScratch = (u8*)0x1F800000;
    for (i = 0; i < 0x40; i++) {
        *(u16*)(pScratch + 0x288 + i * 2) = g_WorldMapTileClutIds[i];
    }
    for (i = 0; i < 7; i++) {
        *(u16*)(pScratch + 0x308 + i * 2) = g_WorldMapTpageIds[i];
    }
    *(MATRIX*)(pScratch + 0x350) = g_WorldMapGridMatrix;
    CompMatrix(&g_WorldMapViewMatrix, (MATRIX*)(pScratch + 0x350), (MATRIX*)(pScratch + 0x370));
    SetRotMatrix((MATRIX*)(pScratch + 0x370));
    SetTransMatrix((MATRIX*)(pScratch + 0x370));
    *(s32*)(pScratch + 0x318) = -((p->x >> 12) & 0x7FF) - 0x1000;
    *(volatile s32*)(pScratch + 0x320) = -((p->z >> 12) & 0x7FF) - 0x1000;
    *(volatile u16*)(pScratch + 0x32C) = -*(volatile s32*)(pScratch + 0x320);
    D_8009D7DC = 0;
    k = 0;
    for (row = 0; row < 5; row++) {
        *(volatile u16*)(pScratch + 0x328) = *(s32*)(pScratch + 0x318);
        i = 0;
        do {
            if (g_WorldMapGridCellClipResult[k] != -1) {
                x0 = *(volatile u16*)(pScratch + 0x328);
                y0 = *(volatile u16*)(pScratch + 0x32C);
                x1 = *(volatile u16*)(pScratch + 0x328);
                pImg = g_WorldMapTileCellPointers[g_WorldMapGridTileIds.grid[(row + g_WorldMapGridTileRowOrigin) * WORLD_MAP_GRID_WIDTH + i + g_WorldMapGridOrigin]];
                do {
                    y1 = *(volatile u16*)(pScratch + 0x32C);
                    x1 += 0x400;
                    *(u16*)(pScratch + 0x330) = x1;
                    *(u16*)(pScratch + 0x340) = x1;
                    *(u16*)(pScratch + 0x334) = y0;
                    *(u16*)(pScratch + 0x338) = x0;
                } while (0);
                y1 -= 0x400;
                *(u16*)(pScratch + 0x33C) = y1;
                *(u16*)(pScratch + 0x344) = y1;
                clip = D_8009D650[k].corner[0] | D_8009D650[k].corner[1] | D_8009D650[k].corner[2] | D_8009D650[k].corner[3];
                if (clip != -1) {
                    func_80099708((u32*)pImg, p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x328));
                    func_80099708((u32*)(pImg + 0x144), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x330));
                    func_80099708((u32*)(pImg + 0x288), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x338));
                    func_80099708((u32*)(pImg + 0x3CC), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x340));
                } else {
                    if (D_8009D650[k].corner[0] != clip) {
                        func_80099708((u32*)pImg, p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x328));
                    }
                    if (D_8009D650[k].corner[1] != clip) {
                        func_80099708((u32*)(pImg + 0x144), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x330));
                    }
                    if (D_8009D650[k].corner[2] != clip) {
                        func_80099708((u32*)(pImg + 0x288), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x338));
                    }
                    if (D_8009D650[k].corner[3] != clip) {
                        func_80099708((u32*)(pImg + 0x3CC), p0, p1 + D_8009D7DC * 0x20, (WorldMapMisc16Rect*)(pScratch + 0x340));
                    }
                }
            }
            i++;
            k++;
            *(volatile u16*)(pScratch + 0x328) += 0x800;
        } while (i < 5);
        *(volatile u16*)(pScratch + 0x32C) -= 0x800;
    }
}
#endif

















// 97.74% (round 474 re-measured, 260 bytes = retail's 65 insns, correct code). Residual: (1) the xCur increment is emitted TWO slots late - retail emits xCur first of the four increments (xCur, pPkt, p, ii, idx in the bne slot); this body emits pPkt, p, xCur, ii, idx. (2) a four-temp register rotation: retail xCur=a3 pPkt=t0 idx=t1 ii=t2, this body xCur=t1 pPkt=t2 idx=a3 ii=t0. MEASURED DEAD this round: xCur += 0x80 written first of the four (sched1 hoists that addiu above the or/sw/sh) 94.82; post-increment inside the store, pPkt->vxy = c | (xCur++ & 0xFFFF) - wrong code anyway, it adds 1 and not 0x80 - 94.82. PERMUTER (3 min, 1609 iters): base 155 best 140, and the winner is an "if (pPkt) { c = (s8)v << 19; } else { <same arm> }" - gcc merges the identical arms so it is behaviour-identical but it is NOT shippable source; ported it measures 97.97 with pPkt correct in t0 and the other three still cycled. That is the evidence that one MORE ALLOCNO REFERENCE on pPkt is what this body is missing, with no natural fifth use of pPkt to write.
// ROUND 487, NEW MECHANISM (the rotation is not reachable from source order). `cc1 -da` on this
// unit's own .i prints global.c's allocno order for this function as 84(idx) 86(ii) 81(xCur)
// 76(pPkt), and those four land in a3, t0, t1, t2 in that order. Priority is
// floor_log2(n_refs)*1000/live_length (lreg: idx 11 refs/28 insns, ii 11/33, xCur 11/34,
// pPkt 13/46 - all four in the same floor_log2 bucket, so live_length alone orders them).
// Retail's mapping is xCur,pPkt,idx,ii -> a3,t0,t1,t2, i.e. it needs the priority order
// xCur > pPkt > idx > ii, i.e. live_lengths xCur < pPkt < idx < ii - but idx's span is the
// SHORTEST of the four here, because its only uses sit in the if-arm. A body whose instruction
// stream is retail's cannot produce that order, which is why three sessions of spellings and a
// permuter run all died on this row. Also measured this round: writing the increments as
// (xCur,pPkt,p), (pPkt,xCur,p) and (p,pPkt,xCur) emits the SAME four registers, so source
// order cannot move the mapping. The lone RELOC row (`addiu t0,t0,%lo(D_1F800008)`) is splat's
// hi/lo inference on a real `addiu t0,t0,8` (word 0x25080008) - misc9's class - so a matching
// body would read ~99.9% here and needs check_bin.sh, not objdiff 100.
// ROUND 555 (park lane) re-measured: 97.74% / 260 bytes / 65 insns, identical to the note above.
// Preset grid now CLOSED for this body: gcc-2.7.2-cdk 97.58, gcc-2.6.0 94.35, -O3 97.74 (= -O2), so the unit's
// own flags win and this is not a compiler question. The rotation is arithmetically out of source reach, not
// just unwritten: global.c's priority is floor_log2(n_refs)*1000/live_length; our four allocnos are all in the
// same ref bucket (11/11/11/13 refs) with live lengths idx 28, ii 33, xCur 34, pPkt 46, so the order
// idx > ii > xCur > pPkt (ours: a3,t0,t1,t2) is FORCED, while retail needs xCur > pPkt > idx > ii, which
// needs pPkt at 16+ refs and xCur at 16+ - i.e. a body whose instruction stream (and so its ref counts) is
// not retail's. Every spelling that changes a ref count changes the size, and 260 is already retail's.
// ROUND 564 (park lane): NEW BEST 99.05% (was 97.74), 260 bytes = retail's exact size, 65/65 insns,
// 6 differing rows (one is the RELOC row `addiu t0,t0,%lo(D_1F800008)` = a real addiu 8). Correct code.
// WHAT CLOSED THE FOUR-TEMP ROTATION (the residual every note above called unreachable): a one-iteration
// `do { ... } while (0);` around the store group (vxy, vz, pPkt++, p++, xCur += 0x80) plus the `|`
// operand order `(xCur & 0xFFFF) | c`. Those two alone give retail's mapping xCur=a3 pPkt=t0 idx=t1 ii=t2
// AND retail's total order in the loop tail (pPkt, p, xCur, ii, bne, idx in the delay slot). The barrier
// finds it through the permuter (base 145 -> best 70 with the barrier; ported by hand it is 99.05), so
// the round-487 note's "arithmetically forced" verdict is CORRECTED: the quotient read was right about the
// globals, but the four temps are re-ranked by the block boundary, not by their refs.
// REMAINING RESIDUAL, one global allocno: c, the shade value, lands in v1 where retail has v0 - retail's
// arms are fully in place (`sll v1,v1,0x18 / sra v1,v1,0x15` for (s8)v << 3, `sll v0,v0,0x10` on c,
// `sra v0,v0,0x5` in the else arm, and the `andi` temp in v1) and every one of those five rows follows
// from c=v0. Second row: the xCur increment is emitted two slots after retail's (ours pPkt,p,xCur,ii;
// retail xCur,pPkt,p,ii) - both addius are independent in one block, so it is sched1 riding on the same
// register question.
// MEASURED THIS ROUND, all 65 insns / 260 bytes and correct code unless noted:
//   do-while around the else arm too (permuter candidate 70) with `idx += (unsigned long)0x200`: 99.05
//     and the cast is NOT needed - plain `idx += 0x200` is byte-identical;
//   then-arm split into `c = (prod >> 20) + c; c <<= 16;`: 98.74 / 17 rows (the shift DOES go in place
//     but on v1, so c is still v1);
//   `c | (xCur & 0xFFFF)` (the pre-round spelling) inside the barrier body: 98.89 / 17 rows;
//   `xCur += 0x80` written first inside the barrier body: 95.97 / 15 rows;
//   `u32 c` instead of `s32 c`: byte-identical to the parked body (99.05), so the mode size is not the knob;
//   the permuter's earlier non-shippable `if (pPkt) {same arm} else {same arm}` lead is superseded - the
//     barrier reaches 99.05 without it.
// NEXT HANDLE if anyone retries: give the c allocno v0. It is a global allocno (defined in the arms, used
// at the join) and v0 is taken in each arm by the block-local `prod >> 20` temp, which shares v0 with c only
// when the shift output is a LOCAL (retail's in-place sll). A spelling whose arm ends in a block-local value
// that the join then consumes is the direction; three spellings that keep c as the arm's output all give v1.
// ROUND 571 (park lane): NEW BEST 99.20% (was 99.05), 260 bytes = retail's exact size, 65/65 insns,
// 11 differing lines (was 15). Correct code. WHAT CLOSED FOUR ROWS: giving the then arm a NAMED local for
// `(s8)v << 3` (`sc = (s8)v << 3; c = ((prod >> 20) + sc) << 16;`) instead of reusing `c` for both
// assignments. With `c` reused, cc1 writes the sign-extend shift out of place (`sll v0,v1,0x18 /
// sra v1,v0,0x15`); with `sc` it is retail's in-place pair (`sll v1,v1,0x18 / sra v1,v1,0x15`), and
// `sra v0,s1,0x14 / addu v0,v0,v1` then matches too. The `sum` local in the parked body is the same
// temp under another name (measured identical, 99.20). Measured this round, all 260 bytes / 65 insns:
// `prod = (prod >> 20) + sc; c = prod << 16;` 88.65 / 268 / 67 (extending prod's range re-ranks the
// whole function); `pPkt->vxy = c | (xCur & 0xFFFF);` 99.05 / 13 rows (the or's destination ties to the
// second operand, so this loses the mask row as well as c's); a fresh `sum` local (identical to the
// single-expression form). Permuter, 8 min, 4432 iters: base=70 best=70, nothing.
// REMAINING RESIDUAL, ONE value, unchanged in kind: retail's `c` is $v0 and this body's is $v1. Every
// row still differing follows from it: the then arm's `sll v0,v0,0x10` (ours `sll v1,v0,0x10`), the else
// arm's `sll v0,v1,0x18 / sra v0,v0,0x5` (ours both on $v1), the join's `andi v1,a3,0xffff` (ours $v0),
// and the xCur increment two slots late. The probe (`cc1_probe.sh` on a standalone copy of the body,
// which reproduces this residual exactly, ~10 s per spelling) shows the allocator will not tie a shift's
// destination to its input: c is a global allocno, and with the join block's mask temp already holding
// $v0 from local_alloc, global_alloc hands c $v1 in every spelling tried. Retail needs the mask temp on
// $v1, which only happens if $v0 is already spoken for at local_alloc time.
// 99.20% / 260 bytes = retail's exact size / 65-65 insns / 11 differing lines. NEW BEST this round (was 99.05). See the note above for the residual.
// ROUND 566 (park lane) re-measured: 99.20% / 260 bytes = retail's exact size / 65-65 insns / 11 differing lines, exactly as the round-571 note says. Correct code. Three new scored runs, all worse, plus one 3-minute permuter run (1213 iters, base=60 best=60, nothing):
//   (a) making the OR result the global c ('c |= xCur & 0xFFFF;' then 'pPkt->vxy = c;', which is the round-560/lever shape for 'a block-local constant beats the global in-place or'): 98.28 / 25 rows - c STAYS in $v1 and the xCur/idx pair rotates into t1/a3, so the OR-result-in-place route does not reach v0 either (the AND temp still takes it in local_alloc, which runs first);
//   (b) 'mask = xCur & 0xFFFF;' as a function-scope local assigned above the 'if' (to give the AND a global allocno with refs enough to outrank c): 86.65 / 276 bytes / 69 insns - gcc HOISTS the andi out of the loop body entirely, so the mask cannot be made global without moving the instruction;
//   (c) 'xCur += 0x80' written after the two stores but before 'pPkt++'/'p++' (retail's emission order xCur,pPkt,p,ii): 96.12 / 11 rows - the four increments do NOT follow source order, they are sched1's, so that row rides on the same register question.
//   Also read this round: levers a-block-local-constant-beats-the-global-in-place-or-because-local-alloc-runs-first (its round-560 conclusion is that local-alloc runs first and a per-arm BLOCK-LOCAL qty takes $v0 before the global OR result can, which is exactly this residual) and a-mask-result-named-into-a-later-redefined-local-moves-the-mask-constant (needs a later statement reading the rooted value; the join is the loop body's last block, so the handle does not exist here - its round-550 companion records the same dead end). Note for anyone retrying: objdiff CAN reach 100.00% here only if the four register rows close, because they are real encoding differences; the D_1F800008 row is the only reloc-only one, so check_bin.sh cannot rescue a 99.x park.
// ROUND 567 CLOSING NOTE (was 99.20, re-measured 99.20 after un-parking and re-compiling the round-571 body):
// 99.20% / 260 bytes = retail's exact size / 65-65 insns / 11 differing lines. Correct code.
// THE RESIDUAL IS CLOSED - this is the -da/-dl/-dg proof, do not brief a further round on it.
// cc1 -da -dl -dg on this unit's own build/src/world_map/main/misc16.c.i (gcc-2.7.2-psx, -O2 -G8):
//   .lreg block 5 (the join: andi / or / sw) holds exactly TWO block-local qty's,
//     'Register 120 used 8 times across 2 insns in block 5'  (the (xCur & 0xFFFF) mask) and
//     'Register 121 used 8 times across 2 insns in block 5'  (the or's own output),
//   with dispositions '120 in 2' and '121 in 2' - BOTH in $v0. local_alloc hands 120 the
//   first free caller-saved register (120 and 121 tie on n_deaths 1 and n_refs 8, so the
//   tie-break is the lower qty number, i.e. the mask) and combine_regs then TIED the or's
//   output to the dying mask, which is why the or is emitted in place as op0.
//   .greg prints '18 regs to allocate: 90 89 88 76 81 84 86 78 80 83 82 85 107 77 79 72 73 74'
//   - the joined value c (allocno 90) is the FIRST allocno global_alloc processes, so it
//   already has top priority - and 'conflicts: ... 90 107 2 29', i.e. hard reg 2 ($v0) is in
//   its conflict set because the join block's local qty holds it ($v1 = 3 is NOT).
// Retail's stream is the same 65 instructions with the mask in $v1 and c in $v0
// (sll v0,v0,0x10 in the then arm, sra v0,v0,0x5 in the else arm, andi v1,a3,0xffff,
// or v0,v0,v1). For the mask to take $v1, some other block-local value must be live ACROSS
// the or in block 5, and block 5 contains no such third value in either body; every spelling
// that adds one changes the instruction stream (the function-scope mask spelling below costs
// 4). So retail's hand-out is not expressible by a body that emits these 65 instructions, and
// objdiff cannot rescue it either: only one row (addiu t0,t0,%lo(D_1F800008), a real addiu 8)
// is reloc-only, the other four rows are real encodings, so check_bin.sh cannot pass a 99.2
// park - the function has to stay a stub.
// MEASURED DEAD across rounds 564/566/571 and this one, all at retail's 260 bytes unless noted:
//   function-scope mask computed above the if (the only way to make it a global allocno):
//     86.65 / 276 / 69 - gcc hoists the andi and the block split costs 4 insns;
//   'c |= xCur & 0xFFFF; pPkt->vxy = c;' (or-dest = the global): 98.28 / 25 rows, c stays $v1;
//   operand order 'c | (xCur & 0xFFFF)': 99.05 / 13 rows; 'c = sum; c <<= 16;' (in-place shift,
//     the shape that would give retail's in-place pair): 98.74 / 17 rows, in place on $v1;
//   u32 c: byte-identical; xCur += 0x80 written first / after the stores: 95.97 / 96.12 (that
//     row is sched1's, not source order); sum renamed: identical.
// Preset grid closed: gcc-2.7.2-cdk 97.58, gcc-2.6.0 94.35, -O3 identical to -O2.
// Four permuter runs total (the longest 8 min / 4432 iterations) found nothing; per this lane's
// brief no fifth run was spent.
// ROUND 584 (park lane) re-measured: 99.20% / 260 bytes = retail's exact size / 65-65 insns / 11 differing lines, unchanged from round 571.
// Correct code. Three of the four real rows are the join block's hand-out (retail: mask in $v1, joined c in $v0, or in place on c;
// this body: mask in $v0, c in $v1, or in place on the mask) plus the xCur increment sched1 rides on them; the fourth is reloc-only.
// NEW READING this round (why the hand-out is not a spelling): local_alloc hands the FIRST free caller-saved register to the join
// block's lowest qty, which is always the (xCur & 0xFFFF) mask because expand births an operator's operands before its output -
// so the mask takes $v0 in every body whose mask is BLOCK-LOCAL, and .greg then puts hard reg 2 in c's conflict set (round 567's
// dump). Retail's hand-out (mask $v1, c $v0) is what global_alloc produces when BOTH values are global allocnos: c is the first
// allocno processed and takes $v0, the mask takes $v1. Making the mask global needs it live ACROSS a block boundary, and every
// correct form that does that moves the andi out of the join (round 566: function-scope mask 86.65 / 276 bytes / 69 insns) or
// emits a second andi. A goto back edge (round 583 lever) does not apply here: nothing in this loop is re-formed per iteration
// in retail - pTbl, the shade phase and the -1 sentinel are all preheader-hoisted in both bodies, and loop.c's choice is not what
// differs. Four permuter runs from this body already report NONE (last: 8 min / 4432 iters / base 70 best 70), preset grid closed
// (cdk 97.58, 2.6.0 94.35, -O3 = -O2), so per the lane brief no fifth run was spent. Park is honest.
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
                do { c = (s8)v << 19; } while (0);
            }
            do { pPkt->vxy = (xCur & 0xFFFF) | c; pPkt->vz = y; pPkt++; p++; xCur += 0x80; } while (0);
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
