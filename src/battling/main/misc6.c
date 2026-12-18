#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "system/memory.h"

// Packet word stores, as include/system/font.h's setXY0Fast / setUV0Fast family.
#define Misc6SetXY0(p, _x0, _y0) *(u32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define Misc6SetXY1(p, _x1, _y1) *(u32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define Misc6SetXY2(p, _x2, _y2) *(u32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define Misc6SetXY3(p, _x3, _y3) *(u32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define Misc6SetUV0(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define Misc6SetUV1(p, _u1, _v1) *(u16*)&(p)->u1 = (_u1) | ((_v1) << 0x8)
#define Misc6SetUV2(p, _u2, _v2) *(u16*)&(p)->u2 = (_u2) | ((_v2) << 0x8)
#define Misc6SetUV3(p, _u3, _v3) *(u16*)&(p)->u3 = (_u3) | ((_v3) << 0x8)
#define Misc6SetRGBC(p, _r0, _g0, _b0, _code) \
    *(u32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

// GPU primitive code of the 4-vertex textured flat quad this file emits.
#define BATTLE_FT4_CODE 0x2C

// GPU primitive code of the flat-shaded line quad g_BattleLineQuads holds.
#define BATTLE_LINE_F2_CODE 0x40

// Line quads g_BattleLineQuads holds: the queue BattleQueueLineQuad fills and stops at.
#define BATTLE_LINE_QUAD_MAX 100

// Entries of the 0xC-byte sprite-slot table and of the 0xA-byte sprite-entry table
// (same define as battling/main/misc5.c).
#define BATTLE_SPRITE_SLOT_MAX 540
#define BATTLE_SPRITE_ENTRY_MAX 255

// Rows and columns of the square sprite-rect table BattleInitSpriteRectTable fills.
#define BATTLE_SPRITE_RECT_GRID 7

// POLY_FT4 slots of each g_BattleTextPrimBuffers buffer.
#define BATTLE_TEXT_PRIM_MAX 100

// Pen advance of one text line, and a colour channel's full intensity.
#define BATTLE_TEXT_LINE_HEIGHT 20
#define BATTLE_TEXT_COLOR_MAX 255

// .sdata/.bss of the overlay (supplied by splat's asm segments)
extern u8 g_BattleDrawBufferIndex;
extern u8 g_BattleSpriteTimer;
extern u8 g_BattleTextRed;
extern u8 g_BattleTextGreen;
extern u8 g_BattleTextBlue;
extern u8 g_BattleTextSpriteEntry0;
extern u8 g_BattleTextSpriteEntry1;
extern s32 g_BattleTextEntryCursor;
extern s32 g_BattleTextScale;
extern s32 g_SpuChannelMask;
extern s16 g_BattleTextCursorX;
extern s16 g_BattleTextCursorY;
extern u8 D_8009791B;
extern u8 D_80099037;
extern u8 D_800954E0[];
extern s32 g_BattleDrawFlags;

u32 BattleDrawTextGlyph(s32 c);
u8* BattleGetFontGlyph(s32 c);
s32 BattleGetTextWidth(u8* pText);
extern s32 g_BattleTextPrimCount;

void BattlePlaySoundEffectById(s32 arg);
void BattleAppendExtraQueueEntry(void);

extern POLY_FT4* g_BattleTextPrimBuffers[];
extern u16 g_BattleTextTpage;
extern u16 g_BattleTextClut;

// Battle setup state; 0x3C and 0x64 point at the two TIM archives loaded here.
typedef struct {
    /* 0x00 */ u8 unk0[0x3C];
    /* 0x3C */ u_long* unk3C;
    /* 0x40 */ u8 unk40[0x24];
    /* 0x64 */ u_long* unk64;
} BattleTimState;

// 0x1C-byte draw record: a DR_TPAGE followed by the SPRT BattleDrawTimedSpritePrims queues.
typedef struct {
    /* 0x00 */ DR_TPAGE tpage;
    /* 0x08 */ SPRT sprt;
} BattleDrawRecord; // Size: 0x1C

extern BattleDrawRecord g_BattleTextSpriteRecords[];

// 0x20-byte entry of the D_80092874 table; func_8007EEE8 reads only the s16 at 0x4.
typedef struct {
    /* 0x00 */ u8 unk0[4];
    /* 0x04 */ s16 requiredProgress; // entry is queued once g_GameState.fieldScriptMemory[0] reaches it
    /* 0x06 */ u8 unk6[0x1A];
} BattleFilterEntry; // Size: 0x20

// 0xC-byte record whose address func_8007EEE8 queues into g_BattleEntries.
typedef struct {
    /* 0x00 */ u8 unk0[0xC];
} BattleQueueRecord; // Size: 0xC

extern BattleFilterEntry* D_80092874;
extern BattleQueueRecord g_BattleQueueRecords[];
extern s32** g_BattleEntries;
extern s32 g_BattleEntryCount;

// 0xC-byte entry of the slot table BattleInitSpriteBuffers (main/misc5) allocates
// at g_BattleSpriteSlots; this file only clears the head of an entry.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ s16 y; // clamped with a signed compare by the particle drawer
    /* 0x4 */ u16 z;
    /* 0x6 */ s16 life; // 0 marks an unused entry; counts down every frame
    /* 0x8 */ s8 vx; // per-frame step added to x
    /* 0x9 */ s8 vz; // per-frame step added to z
    /* 0xA */ u16 vy; // added to y every frame and itself gains 2: gravity
} BattleSpriteSlot; // Size: 0xC

// 0xA-byte entry of the table BattleInitSpriteEntryBuffers (main/misc5) allocates at g_BattleSpriteEntries.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ s8 life; // 0 marks a free entry
    /* 0x7 */ s8 vy; // added to y every frame: gravity
    /* 0x8 */ u16 groundY; // the y the entry falls back to
} BattleSpriteEntry; // Size: 0xA

extern BattleSpriteSlot* g_BattleSpriteSlots;
extern BattleSpriteEntry* g_BattleSpriteEntries;

// The first 0x10 bytes are a flat-shaded LINE_F2: the tag word (its low 24 bits
// are the OT link, so only the length byte is a field of its own), the r/g/b word
// and the two projected XY words.
typedef struct {
    /* 0x00 */ u16 unk0;
    /* 0x02 */ u8 unk2;
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r;
    /* 0x05 */ u8 g;
    /* 0x06 */ u8 b;
    /* 0x07 */ u8 code;
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ SVECTOR v0;
    /* 0x18 */ SVECTOR v1;
} BattleQuad; // Size: 0x20

// An 8-byte, byte-aligned chunk: assigning one copies 8 bytes with lwl/lwr.
typedef struct {
    u8 unk[8];
} Bytes8;

extern BattleQuad g_BattleLineQuads[BATTLE_LINE_QUAD_MAX];
extern s32 g_BattleLineQuadQueueCount;
extern s32 g_BattleLineQuadDrawCount;

// 0x14-byte sprite record of the 7x7 table BattleInitSpriteRectTable allocates at g_BattleSpriteRects.
// The head is the pair of RECTs BattleLoadSelectionTextures (main/misc7) LoadImages
// out of the sprite archive: the CLUT rect, then the image rect.
typedef struct {
    /* 0x00 */ s16 clutX;
    /* 0x02 */ s16 clutY;
    /* 0x04 */ u16 clutW;
    /* 0x06 */ u16 clutH;
    /* 0x08 */ s16 texX;
    /* 0x0A */ s16 texY;
    /* 0x0C */ u16 texW;
    /* 0x0E */ u16 texH;
    /* 0x10 */ u16 unk10;
    /* 0x12 */ u16 unk12;
} BattleSprite; // Size: 0x14

extern BattleSprite* g_BattleSpriteRects;
extern void* g_BattleRootOrderingTable;

// Vertex staged in the GTE scratch block. The components are subtracted as
// unsigned halves, which is how the original loads them (lhu).
typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad;
} BattleStageVertex; // Size: 0x8

// GTE scratch block at 0x1F800000: the three g_BattleViewOrigin words every
// drawer subtracts, the pair BattleDrawLineQuads stages for its RTPT, and the SZ
// read-back slot func_8007E020 reads at 0xB0.
typedef struct {
    /* 0x00 */ s32 viewX;
    /* 0x04 */ s32 viewY;
    /* 0x08 */ s32 viewZ;
    /* 0x0C */ s32 unk0C;
    /* 0x10 */ BattleStageVertex vec;
    /* 0x18 */ BattleStageVertex v0;
    /* 0x20 */ BattleStageVertex v1;
    /* 0x28 */ u8 unk28[0x88];
    /* 0xB0 */ s32 otz;
} BattleGteScratch; // Size: 0xB4

// 0x10-byte 2D primitive the particle renderer links three at a time; only the
// tag word and the projected XY at 0x8 are written here.
typedef struct {
    u32 tag; // 0x0
    u32 unk4; // 0x4
    u32 xy; // 0x8
    u32 unkC; // 0xC
} BattleParticleQuad; // Size: 0x10

extern BattleParticleQuad* g_BattleSpritePrimBuffers[];


// Projects the live particles three at a time with RTPT and links one screen
// prim per particle into the OT by its projected Z.
INCLUDE_ASM("asm/battling/nonmatchings/main/misc6", func_8007E020);
// Best 99.78% (556 bytes = retail's exact size, 138 insns, 6 differing
// instructions). Re-measured round 403 by un-parking; the number stands.
// The ONLY residual is the OR that fills each prim's OT tag word, three times:
//     retail: lw a0,0(v0) ; and v1,a2,t2 ; sw v1,0(v0) ; or a0,a0,t7 ; sw a0,0(v1)
//     ours:   lw a0,0(v0) ; and v1,a2,t2 ; sw v1,0(v0) ; or v0,a0,t7 ; sw v0,0(v1)
// Every other instruction is retail's, including the 8-byte frame (s0 only) and
// the whole t-register map: t1 = 0x1F800000, t2 = mask, t3 = 0x1F8000B0,
// t4 = vec, t5 = i, t6 = pOt, t7 = 0x3000000, t8 = viewZ, t9 = viewY,
// s0 = viewX, and a1/a2/a3 = pParticle+6 / pQuad / pParticle. All 9 t regs are
// live through the loop, so this is a global_alloc tie: the OR's result pseudo
// and the loaded link pseudo are simultaneously live at the `or`, so gcc gives
// the result a fresh $v0 instead of the dying link's $a0.
// MEASURED THIS ROUND (all from this exact body):
//  - shared `link |= 0x3000000; *pTag = link;` in all three groups = 93.51%,
//    568 bytes: the OR DOES land in place in $a0 as retail has it, but the
//    whole prologue rotates by one t register (code -> t8, pLink's address
//    -> a1 instead of v0) and viewX/viewY both spill to s1+s0 (+12 bytes).
//    A dead `masked = link;`/`link ^ 0` copy does not prevent it.
//  - per-group variables (pLink0..2, pTag0..2, link0..2; plain OR and the
//    in-place OR compile identically) = 98.63%, 556 bytes: group 2 becomes
//    EXACT (lw a0 / and v1 / sw v1 / or a0,a0,t7 / sw a0,0(v1)) and groups 1
//    and 3 have the pair swapped (link $v1, masked $a0). Explicit per-group
//    `masked0..2` variables holding `&pQuad[n] & 0xFFFFFF`, used for both the
//    pLink store and the tag pointer, change nothing (still 98.63 / 556).
//  - shared pLink/pTag with only `link` split per group = 97.95%, 560 bytes,
//    139 insns.
//  - the dead store `masked = (u32)&pQuad[1] & 0xFFFFFF` in group 2 IS
//    LOAD-BEARING: delete it and its declaration and the body measures 93.19%,
//    568 bytes (a callee-saved s1 appears). It is not dead code to be cleaned.
//  - preset screen: gcc-2.7.2-cdk 94.48, gcc-2.6.0 99.50, Default 99.78.
//  - round 406: -dg/-da on this body lists the loop's 17 allocnos in the order
//    `77 78 79 158 74 76 84 73 125 75 115 85 72 127 83 82 81` and hands out
//    77 (the OR result) -> $v0, 78 (masked) -> $v1, 79 (the loaded link) -> $a0.
//    Retail has NO pseudo for the OR result, i.e. its C updated the loaded word
//    in place (the 93.51 / 98.63 family above), and a `=d` 3-operand `ior` can
//    never tie to its input, so 77 always takes a fresh caller-saved register.
//  - round 406 2.6.0 unit screen: this function is 99.50 under 2.6.0 but the
//    unit cannot switch preset - BattleQueueLineQuad 91.82, BattleDrawLineQuads
//    97.64, BattleGetTextWidth 88.28, BattleDrawTextLeft 95.69, BattleDrawTextRight
//    96.62, BattleDrawTextRightOffset 96.21, BattleByteRegTestReg 96.79,
//    BattleLoadTextTimImages 98.82, BattleGetFontGlyph 99.76. 2.6.0's residual on
//    THIS body is gp-relative global loads and swapped addu operands, not the OR.
//  - permuter, third run from this body: 1352 iterations, base 30 best 30,
//    PERMUTER_NONE (earlier runs: 4335 and 1990 iterations, both base 30
//    best 30). Do not spend another run on it.
// WHAT MADE IT 99.78%: the pOtz pointer local must be ASSIGNED INSIDE THE LOOP
// (just before gte_ldv2), not in the prologue: loop-invariant hoisting then
// emits the two constant pairs in body use order (&vec 0x1F800010 into t4, then
// the 0x1F8000B0 slot into t3), which is what fixes the whole t map. Prologue
// assignment is 96.29%; the 0x1F8000B0 literal inline at each gte_stsz is
// 95.55%. Also measured dead in earlier rounds: named `tag`/`code`/`masked`
// written three times, pVec/pScratch->vec pointer locals, indexed
// `&pOt[sz >> 4]`, base-first `pOt + sz`, a `masked` shared by more than one
// group (94.48 / 92.43, 568 bytes - the pseudo then lives across groups and
// costs a callee-saved save).
// round 546: the in-place OR IS reachable by source, but not in-situ.
// cc1_probe of the insertion alone (Default flags): one group = in-place
// (`lw $5 / or $5,$5,$2 / sw $5,0($3)`); three groups sharing one `link` =
// NO tie (`or $2,$7,$4`, the group-3 result even reuses the dying constant's
// $4); three groups with per-group variables = in-place in all three AND
// retail's exact map ($2 pLink / $4 link / $3 masked). So the tie is decided
// by what else is live: in the loop all nine t registers plus a2/a3 are held,
// and the per-group body re-measured here at 98.63 (556 bytes, 24 differing
// lines) with group 2's a0/v1 the retail way and groups 1 and 3 swapped -
// i.e. a symmetric {link, masked} = {a0, v1} allocator choice, not a shape.
// Also re-measured dead: `0x03000000 | link` (identical 99.78 / 556) and the
// shared `link |= 0x03000000; *pTag = link;` (93.51 / 568, one live variable).
// NEXT LEAD: none left in the allocator-nudge family. If this is picked up
// again, start from the -dg/-dl dumps of the two bodies (build/src/<unit>.c.i
// .greg/.lreg) and compare the OR-result allocno's refs and live length rather
// than trying more spellings; and check the per-group (98.63) split again, where
// one of the three groups already produces retail's in-place OR.
// The one-table view is exact: this walks the same 0xC g_BattleSpriteSlots
// table BattleClearSpriteTables clears (x/y/z = s16, life, vx/vz/vy), and y is
// signed because the clamp compares it with lh/slti. The OT stores use the pTag
// pointer form that the matched neighbour BattleDrawLineQuads uses.
/*
void func_8007E020(u32* pOt) {
    BattleGteScratch* pScratch;
    BattleParticleQuad* pQuad;
    s32* pOtz;
    BattleSpriteSlot* pParticle;
    u32* pLink;
    u32* pTag;
    u32 link;
    u32 masked;
    s32 dx;
    s32 dy;
    s32 dz;
    s32 stage;
    s32 i;

    pScratch = (BattleGteScratch*)0x1F800000;
    dx = pScratch->viewX;
    dy = pScratch->viewY;
    dz = pScratch->viewZ;
    pParticle = g_BattleSpriteSlots;
    pQuad = (BattleParticleQuad*)g_BattleSpritePrimBuffers[g_BattleDrawBufferIndex];
    stage = 0;
    for (i = 0; i < 0x218; i++, pParticle++) {
        if (pParticle->life == 0) {
            continue;
        }
        pParticle->x += pParticle->vx;
        pParticle->z += pParticle->vz;
        pScratch->vec.vx = pParticle->x - dx;
        pScratch->vec.vy = pParticle->y - dy;
        pScratch->vec.vz = pParticle->z - dz;
        if (stage == 0) {
            gte_ldv0(&pScratch->vec);
            stage = 1;
        } else if (stage == 1) {
            gte_ldv1(&pScratch->vec);
            stage = 2;
        } else {
            pOtz = (s32*)0x1F8000B0;
            gte_ldv2(&pScratch->vec);
            gte_rtpt();
            stage = 0;
            gte_stsxy3(&pQuad[0].xy, &pQuad[1].xy, &pQuad[2].xy);
            gte_stsz1(pOtz);
            pLink = (u32*)(((pScratch->otz >> 4) << 2) + (u32)pOt);
            link = *pLink;
            pTag = (u32*)((u32)&pQuad[0] & 0xFFFFFF);
            *pLink = (u32)pTag;
            *pTag = link | 0x03000000;
            gte_stsz2(pOtz);
            pLink = (u32*)(((pScratch->otz >> 4) << 2) + (u32)pOt);
            link = *pLink;
            pTag = (u32*)(masked = (u32)&pQuad[1] & 0xFFFFFF);
            *pLink = (u32)pTag;
            *pTag = link | 0x03000000;
            gte_stsz(pOtz);
            pLink = (u32*)(((pScratch->otz >> 4) << 2) + (u32)pOt);
            link = *pLink;
            pTag = (u32*)((u32)&pQuad[2] & 0xFFFFFF);
            *pLink = (u32)pTag;
            *pTag = link | 0x03000000;
            pQuad += 3;
        }
        pParticle->y += pParticle->vy;
        pParticle->vy += 2;
        if (pParticle->y > 0x10) {
            pParticle->y = 0x10;
        }
        pParticle->life--;
    }
}
*/

void BattleClearSpriteTables(void) {
    s32 i;

    for (i = 0; i < BATTLE_SPRITE_SLOT_MAX; i++) {
        g_BattleSpriteSlots[i].life = 0;
        g_BattleSpriteSlots[i].z = 0;
        g_BattleSpriteSlots[i].y = 0;
        g_BattleSpriteSlots[i].x = 0;
    }
    D_8009791B = 0;
    D_80099037 = 0;
    for (i = 0; i < BATTLE_SPRITE_ENTRY_MAX; i++) {
        g_BattleSpriteEntries[i].life = 0;
        g_BattleSpriteEntries[i].z = 0;
        g_BattleSpriteEntries[i].y = 0;
        g_BattleSpriteEntries[i].x = 0;
    }
}

void BattleResetLineQuadQueue(void) {
    BattleQuad* pQuad = g_BattleLineQuads;
    s32 i;

    for (i = 0; i < BATTLE_LINE_QUAD_MAX; i++) {
        pQuad[i].len = 3;
        pQuad[i].code = BATTLE_LINE_F2_CODE;
    }
    g_BattleLineQuadQueueCount = 0;
    g_BattleLineQuadDrawCount = 0;
}

void BattleQueueLineQuad(s32* pPos, s32* pPos2, u8* pColor) {
    BattleQuad* pQuad;

    if (g_BattleLineQuadQueueCount < BATTLE_LINE_QUAD_MAX) {
        pQuad = &g_BattleLineQuads[g_BattleLineQuadQueueCount];
        pQuad->v0.vx = pPos[0];
        pQuad->v0.vy = pPos[1];
        pQuad->v0.vz = pPos[2];
        pQuad->v1.vx = pPos2[0];
        pQuad->v1.vy = pPos2[1];
        pQuad->v1.vz = pPos2[2];
        pQuad->r = pColor[0];
        pQuad->g = pColor[1];
        pQuad->b = pColor[2];
        g_BattleLineQuadQueueCount++;
    }
}

void BattleDrawLineQuads(u32* pOt) {
    BattleGteScratch* pScratch;
    BattleQuad* pQuad;
    u32* pLink;
    u32* pTag;
    u32 link;
    u32 dx;
    u32 dy;
    u32 dz;
    s32 sz;
    s32 i;

    pScratch = (BattleGteScratch*)0x1F800000;
    pQuad = g_BattleLineQuads;
    dx = pScratch->viewX;
    dy = pScratch->viewY;
    dz = pScratch->viewZ;
    i = 0;
    while (i < g_BattleLineQuadDrawCount) {
        *(Bytes8*)&pScratch->v0 = *(Bytes8*)&pQuad->v0;
        *(Bytes8*)&pScratch->v1 = *(Bytes8*)&pQuad->v1;
        pScratch->v0.vx -= dx;
        pScratch->v0.vy -= dy;
        pScratch->v0.vz -= dz;
        pScratch->v1.vx -= dx;
        pScratch->v1.vy -= dy;
        pScratch->v1.vz -= dz;
        gte_ldv01(&pScratch->v0, &pScratch->v1);
        gte_rtpt();
        gte_stsxy01(&pQuad->x, &pQuad->y);
        gte_stsz2(&sz);
        pLink = (u32*)(((sz >> 4) << 2) + (u32)pOt);
        link = *pLink;
        pTag = (u32*)((u32)pQuad & 0xFFFFFF);
        *pLink = (u32)pTag;
        *pTag = link | 0x03000000;
        i++;
        pQuad++;
    }
}

void BattleSetSpriteTimer(s32 mode) {
    if (g_BattleSpriteTimer == 0 && mode == 0xA) {
        BattlePlaySoundEffectById(0x24);
    }
    g_BattleSpriteTimer = mode;
}

void BattleDrawTimedSpritePrims(void* pOt) {
    if (g_BattleSpriteTimer != 0) {
        if (g_BattleDrawFlags & 2) {
            AddPrim(pOt, &D_800954E0[g_BattleDrawBufferIndex * 0x1C]);
            AddPrim(pOt, &D_800954E0[g_BattleDrawBufferIndex * 0x1C - 8]);
        }
        g_BattleSpriteTimer--;
    }
}

s32 BattleGetTextPrimCount(void) {
    return g_BattleTextPrimCount;
}

void BattleLoadTextTimImages(BattleTimState* pState) {
    TIM_IMAGE tim;
    RECT pad; // unused: reproduces the original's 8-byte frame slot
    BattleDrawRecord* pRec;
    s16* pClut;
    s32 w;
    s32 i;

    g_BattleTextPrimBuffers[0] = HeapAlloc(0xFA0, 0);
    g_BattleTextPrimBuffers[1] = HeapAlloc(0xFA0, 0);
    for (i = 0; i < BATTLE_TEXT_PRIM_MAX; i++) {
        setlen(&g_BattleTextPrimBuffers[0][i], 0);
        setlen(&g_BattleTextPrimBuffers[1][i], 0);
    }
    OpenTIM(pState->unk3C);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[2] = -0x6F9D;
    pClut[0] = 0;
    pClut[3] = -1;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    g_BattleTextClut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleTextTpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    g_BattleTextPrimCount = 0;
    OpenTIM(pState->unk64);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[0] = 0;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pRec = g_BattleTextSpriteRecords;
    setlen(&pRec->sprt, 4);
    pRec->sprt.code = 0x65;
    SetDrawTPage(&pRec->tpage, 0, 0, GetTPage(0, 1, tim.prect->x, tim.prect->y));
    pRec->sprt.clut = GetClut(tim.crect->x, tim.crect->y);
    pRec->sprt.x0 = 0x40;
    pRec->sprt.y0 = 0xBE;
    pRec->sprt.w = 0xC4;
    pRec->sprt.h = 0xD;
    w = tim.prect->x;
    pRec->sprt.u0 = w << 2;
    pRec->sprt.v0 = tim.prect->y;
    g_BattleTextSpriteRecords[1] = *pRec;
}


void BattleSetTextCursor(s16 a, s16 b) {
    g_BattleTextCursorX = a;
    g_BattleTextCursorY = b;
}

// 4-byte entry of the g_BattleFontGlyphs font table: the glyph's texel origin and the
// cell size the glyph quad is stretched over.
typedef struct {
    /* 0x0 */ u8 u;
    /* 0x1 */ u8 v;
    /* 0x2 */ u8 w;
    /* 0x3 */ u8 h;
} BattleFontGlyph; // Size: 0x4

extern BattleFontGlyph g_BattleFontGlyphs[];

// Maps a character of the fixed-font charset onto its glyph record: digits to
// 0-9, letters to 10-35, and the handful of punctuation marks the battle text
// uses onto the symbol glyphs at the end of the table. NULL for anything else.
u8* BattleGetFontGlyph(s32 c) {
    if (c >= '0' && c <= '9') {
        c = c - '0';
    } else if (c >= 'A' && c <= 'Z') {
        c = c - 'A' + 10;
    } else {
        switch (c) {
        case '!':
            c = 0x24;
            break;
        case ':':
            c = 0x25;
            break;
        case '-':
            c = 0x26;
            break;
        case '/':
            c = 0x27;
            break;
        case '#':
            c = 0x28;
            break;
        case ' ':
            c = 0x29;
            break;
        case '\'':
            c = 0x2A;
            break;
        default:
            return NULL;
        }
    }
    return (u8*)&g_BattleFontGlyphs[c];
}

void BattleSetTextScale(s32 value) {
    g_BattleTextScale = value;
}

// No path returns a value, but the original's return type is not void: with a
// void return gcc leaves v0 dead at the epilogue and steals the 0x28 compare's
// `li` into the `beqz a3` delay slot, making the body one instruction short.
u32 BattleDrawTextGlyph(s32 c) {
    s32 count = g_BattleTextPrimCount;
    POLY_FT4* pPkt;
    u8* pGlyph;
    s16 x;
    s16 y;
    s32 dx;

    if (count >= 101) {
        return;
    }
    pPkt = g_BattleTextPrimBuffers[g_BattleDrawBufferIndex];
    pPkt += count;
    pGlyph = BattleGetFontGlyph(c);
    if (pGlyph == NULL) {
        return;
    }
    if (c != '(') {
        c = pGlyph[2] | 3;
        y = g_BattleTextCursorY;
        x = g_BattleTextCursorX;
        Misc6SetXY0(pPkt, x, y);
        dx = (c * g_BattleTextScale) >> 8;
        Misc6SetXY1(pPkt, x + dx, y);
        Misc6SetXY2(pPkt, x, y + pGlyph[3]);
        Misc6SetXY3(pPkt, x + dx, y + pGlyph[3]);
        Misc6SetUV0(pPkt, pGlyph[0], pGlyph[1]);
        Misc6SetUV1(pPkt, pGlyph[0] + c, pGlyph[1]);
        Misc6SetUV2(pPkt, pGlyph[0], pGlyph[1] + (pGlyph[3] + 1));
        Misc6SetUV3(pPkt, pGlyph[0] + c, pGlyph[1] + (pGlyph[3] + 1));
        pPkt->tpage = g_BattleTextTpage;
        pPkt->clut = g_BattleTextClut;
        setlen(pPkt, 9);
        Misc6SetRGBC(pPkt, g_BattleTextRed, g_BattleTextGreen, g_BattleTextBlue, BATTLE_FT4_CODE);
        g_BattleTextPrimCount++;
    }
    g_BattleTextCursorX = (u16)g_BattleTextCursorX + 2 + ((pGlyph[2] * g_BattleTextScale) >> 8);
}





s32 BattleGetTextWidth(u8* pText) {
    s32 width = 0;

    while (*pText != 0) {
        u8* pGlyph = BattleGetFontGlyph(*pText);

        pText++;
        width += 2 + ((pGlyph[2] * g_BattleTextScale) >> 8);
    }
    return width;
}

void BattleDrawTextLeft(u8* pText) {
    s32 y = g_BattleTextCursorX;

    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = y;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleByteRegTestReg(u8* pText) {
    s32 y = g_BattleTextCursorX;

    g_BattleTextCursorX -= BattleGetTextWidth(pText) / 2;
    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = y;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleDrawTextRight(u8* pText) {
    s32 y = g_BattleTextCursorX;

    g_BattleTextCursorX -= BattleGetTextWidth(pText);
    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = y;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleDrawTextRightOffset(u8* pText, s32 dy) {
    s32 tmp[2]; // unused: reproduces the original's 8-byte frame slot
    s32 y = g_BattleTextCursorX;

    g_BattleTextCursorX = y - dy;
    while (*pText != 0) {
        BattleDrawTextGlyph(*pText);
        pText++;
    }
    g_BattleTextCursorX = y;
    g_BattleTextCursorY += BATTLE_TEXT_LINE_HEIGHT;
}

void BattleSetTextColor(s32 arg) {
    s32 white = BATTLE_TEXT_COLOR_MAX;

    if (arg != 0) {
        g_BattleTextGreen = BATTLE_TEXT_COLOR_MAX;
        g_BattleTextBlue = 0;
        g_BattleTextRed = g_SpuChannelMask * 20;
    } else {
        g_BattleTextRed = white;
        g_BattleTextGreen = white;
        g_BattleTextBlue = white;
    }
}


// best 87.66% / 124 bytes / 31 insns needs a VOLATILE (or __asm__-alias) read of g_SpuChannelMask, and 124 is not
// retail's 128, so it cannot link; THIS clean body is 76.72% / 100 bytes / 25 insns (re-measured this round).
//    Retail reads g_SpuChannelMask TWICE (lui/lw v1 then lui/lw a0, adjacent), derives red from the first and green
//    from the second, redoes the whole sll/addu/sll x20 chain for each, and BOTH loads sit above the `sb blue`.
//    gcc 2.7.2 CSEs the load AND the multiply when the two statements name one object, so this body needs two
//    source-level names for the one address: `volatile` gives 87.66% but pins the second load at its own statement
//    (a volatile load may not move), and the round-471 `extern s32 g_SpuChannelMaskAlt __asm__("g_SpuChannelMask")`
//    alias gives the same 124 / 31 - so neither closes the 4-byte gap. config/symbol_addrs.slus_006.64.txt has
//    only g_SpuChannelMask there and a duplicate entry stops splat. The two-volatile-casts lever (misc8) does not
//    apply: it pins a RELOAD BELOW a store, and retail here has both loads ABOVE the store.
//    Everything else is retail and order-insensitive: store order blue/red/green, the 0xFF local giving li+subu
//    where a literal 0xFF gives `nor` (72.66%), the else arm's single ori in the beqz delay slot.
// best 96.88% / 124 bytes / 31 insns (retail 128 / 32, so it cannot link). WHAT GOT THE HEAD EXACT, measured this round:
//    the two reads of g_SpuChannelMask need MIXED access, not two volatiles: `channelMask = *(volatile s32*)&g_SpuChannelMask;`
//    as the first statement (that is retail's first load, pinned there) and a PLAIN `g_SpuChannelMask` read for green, which
//    gcc then hoists above the `sb blue` so the two loads come out adjacent in retail's v1-then-a0 order. plain/plain is
//    76.72% (one load, one mul chain: both CSEd); volatile/volatile pins the second load at its own statement (87.66%,
//    measured before with an __asm__ alias too - the alias makes the same symbol_ref, so it cannot defeat the CSE either);
//    a QI local in the ELSE arm separates the arms' constants and gives retail's 128 bytes / 32 insns but 93.59%, because
//    reorg then hoists the IF arm's materialisation into the delay slot and leaves the else arm's in its block (the mirror
//    of retail). Store order blue/red/green and the arm order are insensitive. THE MISSING INSTRUCTION is a THIRD 0xFF materialisation: retail has li v0 in the branch delay slot for the ELSE arm, a separate li v0 for sb blue inside the if arm, and li v1 as the subtraction base; ours shares one constant across the arms so the delay-slot li also serves the if arm's store. The two arms each owned a 0xFF object in the original, which no single-source-constant body reproduces: gcc merges a literal 0xFF with a white local for a QI store.
// best 96.88% / 124 bytes / 31 insns, four spellings re-measured this round (retail is 128 / 32, so it cannot link).
//    NAMED RESIDUAL: ONE MISSING `li v0,0xff`, and it is a count of SOURCE OBJECTS, not a spelling. Retail has
//    THREE 0xFF materialisations - the else arm's in the beqz delay slot (v0), blue's own inside the if arm right
//    before `sb v0,blue` (v0), and the subtraction base (v1, at the subu) - while ours has TWO: the entry local
//    `white`'s ori (stolen into the delay slot by reorg) serves BOTH the else arm and the blue store, and white is
//    then reloaded into v1 as the subu base. Nothing clobbers v0 between the branch and the blue store, so retail's
//    blue li cannot be a reload of the delay-slot value: the original had a second 0xFF object in the if arm, and
//    gcc folds a literal 0xFF into the white local's live register for a QI store (cse), which is why it merges.
//    Measured this round on the same body, everything else kept exact:
//       blue literal 0xFF and both subtractions literal: 75.47% / 124 / 31 - cc1 narrows `0xFF - x` for a u8 store
//         to `nor v0,zero,v0` and sinks the plain mask load below the volatile one;
//       blue literal 0xFF, subtractions `white - ...`: 87.66% / 124 / 31 - the blue li does land at retail's
//         position but takes v1, and the subu base's copy then REUSES that v1 (still that one li short); the plain
//         mask read is also hoisted above the volatile one, so the two loads are no longer adjacent;
//       `u8 white = 0xFF;` at entry with blue = white: 83.59% / 120 / 30;
//       blue literal 0xFF plus an SI intermediate for each colour (`color = 0xFF - channelMask * 20;` then
//         `g_BattleTextRed = color;`, the SI step defeating the `nor` fold): 87.19% / 124 / 31 - and this is the
//         closest shape measured: retail's `li v0,0xff` at the blue store DOES appear, and the only remaining
//         insertion is the subu base, which then reuses the else arm's constant (the allocator hands it $a1,
//         which nothing clobbers) instead of retail's separate `li v1,0xff` (retail's else constant sits in $v0
//         and the if path's blue store plus sll chain destroy it, forcing the reload). So the last 4 bytes are
//         the register the ELSE arm's 0xFF gets: $v0 (with a paid reload) in retail, $a1 (reused) here.
//    Earlier rounds, insensitive (do not re-spend): store order blue/red/green, arm order, declaration order,
//    `volatile` or an `__asm__` alias on the second mask read (pins the load below the store), plain/plain (76.72,
//    one load, one mul chain), and a QI local in the ELSE arm (retail's 128 / 32 but 93.59, because reorg then
//    steals the IF arm's li into the delay slot - the mirror of retail). The mixed spelling (volatile first read
//    pinned at its statement, plain second read free to hoist above the blue store) is the only shape that makes
//    the two mask loads adjacent in retail's v1-then-a0 order, so it stays.
// round 641: re-measured 96.88% / 124 bytes / 31 insns (retail 128 / 32); the note is current, five bodies
//    scored, no new best. NEW THIS ROUND, and it changes the shape family: retail's missing li is the BLUE STORE's
//    own constant, and an empty `do { } while (0);` between the blue store and the red statement (the block-boundary
//    lever) DOES buy it - the if arm's literal then materialises in v0, retail's register, 87.19% with the blue li
//    present (the 0xFF literal alone, no barrier, leaves the two blocks' constants merged into the delay-slot li).
//    What wins the li and loses the rest: with the barrier the else arm's 0xFF pseudo is dead in the if arm, so
//    global_alloc parks it in $a1 and BOTH subu's reuse it (`subu v0,a1,v0`, no base reload), and the second mask
//    load no longer hoists above the blue store - 31 insns again. Splitting the subtraction into an SI intermediate
//    (`color = 0xFF - x;`) on top of the barrier gives the identical 87.19 / 124 / 31.
//    So the 3-li layout needs the else pseudo's register to be v0 (which the chain then destroys, forcing the base
//    reload) AND the blue literal to reload into v0 as well - reachable only when BOTH the 96.88 body's live-across
//    pseudo and the barrier's separated constants hold at once, which no single-source spelling measured here does.
//    NAMED RESIDUAL (unchanged): ONE missing li v0,0xff before the blue store; everything else, including the
//    8-byte frame, both mask loads in v1/a0, the chain in v0 and the base in v1, is retail's.
// round 662: re-measured 96.88% / 124 bytes / 31 insns on this body; three more spellings, no new best.
//    NEW FACT: cse merges the two arms' 0xFF across the if/else, so a three-li body needs the arms' constants to differ
//    in MODE.  A QI (u8) local in the else arm DOES buy retail's 128 / 32 but lands the MIRROR of retail - the if arm's
//    white li is hoisted into the beqz delay slot and the else arm keeps its own li in its block (93.59%).
//    (a) u8 blue in the if arm + u8 white in the else + a separate s32 intermediate per colour (that is what keeps
//        BOTH mask loads; one shared color local lets gcc CSE the second load away): 96.88 / 124 / 31 - the two QI
//        constants merge, blue's li still missing.
//    (b) blue literal 0xFF + s32 intermediates + u8 white in the else: 87.66 / 124 / 31 - blue's li appears but in
//        $a0, the second mask load is CSEd away, both subu's reuse the else's constant.
//    So retail's three lis need the if arm's blue constant to sit AFTER the two loads (or reorg hoists it out) AND to
//    differ in mode from the else's - but 255 has only QI/HI/SI and the subu forces SI, so with plain constants one
//    pair always merges.  Unexplored: a reorg COPY (an insn left in both the delay slot and its block).
// round 671: re-measured 96.88 / 124 / 31 (retail 128 / 32). NOT A PRESET QUESTION, screened on this exact body:
//    gcc-2.7.2-cdk 96.88, -O3 96.88, gcc-2.6.0 96.88 - all three identical to Default, so the missing li is not a
//    compiler-version or scheduling artefact.
//    NEW: giving blue its own 255 object costs the LOAD ADJACENCY that the 96.88 body buys.  `u8 blue = 0xFF;` in the
//    if arm (white stays SI at entry) -> 87.66 / 124 / 31: blue's li DOES appear (retail's position, but $v1), and in
//    the same compile the plain second read of g_SpuChannelMask stops hoisting above `sb blue` - it sinks below the
//    first sll/addu/sll chain into the green statement.  So the two adjacent loads at the top exist ONLY in the body
//    where `white` is the single 255 object, which is precisely the body whose blue use cse serves from it.  The two
//    facts are one fact: retail needed blue's 255 to be a different object AND the loads adjacent, and cc1 will not
//    give both.  (Same measurement for the 87.66 family already in the note above: the load hoist is the first thing
//    lost.)  No new best; residual unchanged: ONE missing `li v0,0xff` before `sb v0,g_BattleTextBlue`.
// round 693: re-measured 96.88 / 124 / 31, then 5 spellings and one 4-minute permuter run (base 101 -> best 10).
//    NEW AND DECISIVE - THE MISSING li IS NOT REACHABLE WITHOUT WRONG CODE.  The permuter's winning edit splits the
//    single 255 into two source pseudos (`offWhite = white;` at the arm top, else stores = offWhite), which puts the
//    third li at retail's position: 99.69% / 128 bytes / 32 insns with only the DELAY SLOT left (ours `li v1`, retail
//    `li v0`).  Re-assigning which pseudo the else stores use gives 98.12 / 128 / 32 with the delay slot a `nop` and
//    only TWO lis.  Both of those objects are MISPATCHES: the else block reads `$v0` while nothing on the taken path
//    defines it (objdump: `beqz a0,+0x60` / `nop` / ... / `sb v0,red`) - cc1's cse treats the constant as available
//    across the branch, which is only sound in retail's stream because retail's li SITS IN THE DELAY SLOT and defines
//    it for both paths.  So the 3-li arrangement appears in our cc1 exactly when the else path is broken; the honest
//    bodies are all 2-li and 124 bytes.  Do not port a permuter candidate here without disassembling the else block.
//    Also measured this round, reverted: literals in the else arm (its own QI 0xFF object) = 93.59 / 128 / 32, the
//    mirrored li placement the round-662 note predicts; arms INVERTED (`if (arg == 0)` with the literal arm as the
//    then block) = 14.53 / 128 / 32, branch polarity and both blocks swap; `(u8)white` for the blue store = 96.88 /
//    124 / 31, cse folds the cast back to the SI constant.
void func_8007EE68(s32 arg) {
    s32 white = BATTLE_TEXT_COLOR_MAX;

    if (arg != 0) {
        s32 channelMask;
        u_short blue;

        channelMask = *(volatile s32*)&g_SpuChannelMask;
        blue = BATTLE_TEXT_COLOR_MAX;
        g_BattleTextBlue = blue;
        g_BattleTextRed = white - channelMask * 20;
        g_BattleTextGreen = white - *(volatile s32*)&g_SpuChannelMask * 20;
    } else {
        g_BattleTextRed = white;
        g_BattleTextGreen = white;
        g_BattleTextBlue = white;
    }
}














// best 90.10% (204 bytes = retail's exact size), re-measured this round after 4 spellings.
//    THE RESIDUAL IS ONE EMISSION-ORDER FACT, and the register hand-out follows it:
//    our cc1 ALWAYS emits `la $5,g_BattleQueueRecords` before `lw $4,D_80092874`, and the
//    pseudo created first takes a1 (=$5), the second a0 (=$4). Retail emits the
//    FILTER load first (lui a1 / lw a1) and the record address second (lui a0 /
//    addiu a0), i.e. the exact mirror, and its `move a3,v0` for pQueue sits right
//    after the jal instead of after the two address computations - the same
//    hoisting of the constant. Insensitive to everything source-shaped (all 90.10,
//    204 bytes, 51 insns, identical stream): filter-init first vs record-init first,
//    the record init moved below the two global stores, `g_BattleEntries = pQueue =
//    HeapAlloc(0xC4, 1)` as one chained statement, and declaration order. NOT free:
//    `i = 0;` above the HeapAlloc call makes i live across the call and it takes a
//    callee-saved register (77.63%, 212 bytes), so i must be initialised after it.
//    Everything else is retail: the 0x31 bound, `slt` on the lhu limit against the
//    s16 entry field, the count store, the 0xC/0x20 increments with the record's
//    addiu in the bnez delay slot, and the trailing guarded call.
// re-measured 90.10% (204 bytes = retail's exact size, 51 insns) after un-parking; the lever 'an symbol address is always hoisted above the load in the preheader' (round 480) names this exact function and is still the cause, so no new spelling was spent on the la/lw order.
// re-measured 90.45% / 204 bytes = retail's exact size / 51 insns (round 506: two new spellings, both dead ends).
//    NAMED RESIDUAL: the hoisted record base `la` is inserted ABOVE the source-position filter load, so the entry
//    block comes out `la a1,g_BattleQueueRecords / lw a0,D_80092874 / move a3,v0` where retail has `move a3,v0 / lui a1+lw a1 /
//    lui a0+addiu a0` - three rows, one cause (lever an-symbol-address-is-always-hoisted-above-the-load-in-the-preheader,
//    round 480, this function).
//    New this round: (1) the record address taken as `&g_BattleQueueRecords[i]` off a typed `extern BattleQueueRecord g_BattleQueueRecords[]`
//    (LSR walks it by 0xC so retail's `addiu a0,a0,12` stays in the bnez slot) and (2) BOTH tables indexed, no pointer
//    locals at all (`D_80092874[i].requiredProgress`, `&g_BattleQueueRecords[i]`) - one and the same 51-insn stream, the la still
//    hoisted first; the 90.10 -> 90.45 is the reloc rows only. gcc-2.6.0 gives the identical 90.45, cdk 77.49, -G0
//    does not compile. The indexed body is kept because it is the realistic form (two typed tables, no casts).
// re-measured 90.45% (204 bytes, 51 insns) this round; four runs, no new best. The explicit pointer-walk body
//    (`pFilter = D_80092874; pRecord = g_BattleQueueRecords;` before the loop, `pFilter++`/`pRecord++` in the body) does move the
//    la OFF the front of the entry block but rotates the hand-out instead - record la first, then `move i,zero`, the
//    filter `lw`, then `move a3,v0`, with a0/a1/a2 = filter/i/record: 89.71%. The comma-init form
//    (`for (i = 0, pFilter = D_80092874, pRecord = g_BattleQueueRecords; i < 0x31; i++, pFilter++, pRecord++)`, the round-453
//    preheader lever) gives back the indexed body's stream exactly at 89.86%. So the source order of the initialisers
//    does not decide the la/lw pair (round 480's finding), and the parked indexed body stays the best at 90.45%.
// best 90.45% / 204 bytes = retail's EXACT size / 51 insns (re-measured this round from the indexed body).
//    NAMED RESIDUAL: ONE cause behind all 18 differing rows - the loop's two cursors have their $a0/$a1 ROLES
//    SWAPPED. Retail keeps the FILTER cursor in $a1 (`lh v0,4(a1)`, walked by `addiu a1,a1,32`) and the record
//    base in $a0 (`sw a0,0(v0)`, walked by `addiu a0,a0,12`); ours is the exact mirror (`lh v0,4(a0)`,
//    `addiu a0,a0,32`, `sw a1,0(v0)`, `addiu a1,a1,12`), and the entry block follows the same swap: ours emits
//    `lui/addiu a1` (the `la` of the record base) before `lui/lw a0` (the filter pointer load) and puts
//    `move a3,v0` after both address computations where retail has it right after the jal.
//    This is lever an-symbol-address-is-always-hoisted-above-the-load-in-the-preheader (round 480, this exact
//    function): cc1 ALWAYS emits the `la` of a symbol address first and hands the first-created pseudo $a1, so
//    retail's reverse pair cannot be typed from C. Measured dead on this body in earlier rounds (all 90.10-90.45
//    at 204 / 51 with the identical stream): which initialiser is written first, either declaration order, the
//    address initialiser moved below the two global stores, `g_BattleEntries = pQueue = HeapAlloc(...)` as one
//    chained statement, and the explicit pointer-walk body (89.71 - the `la` does leave the front of the block,
//    but the hand-out rotates the other way: record la, then `move i,zero`, then the filter `lw`). A comma-init
//    `for` preheader (round 453 lever) gives 89.86. gcc-2.6.0 is the identical 90.45, cdk 77.49, -G0 does not
//    compile. The indexed body is kept because it is the realistic form (two typed tables, no casts).
//    Free knob worth keeping: `i = 0;` above the HeapAlloc call makes the counter live across the call and costs
//    a callee-saved register (77.63 / 212 / 52), so the counter is initialised after the call.
// round 654 (redo lane): un-parked, re-measured 90.45% / 204 bytes = retail's size / 51 insns, 18 rows, and four
//    more bodies scored with no new best. The order is NOT source-controlled at all, which the earlier rounds could
//    only infer: with both pointer inits written INSIDE the loop body (`pFilter = D_80092874; pRecord = g_BattleQueueRecords;`
//    as the body's first two statements, the round-418/436 "move the invariants into the loop, in source order"
//    trick) the stream is IDENTICAL to the parked body - `move a2,zero / la a1,g_BattleQueueRecords / lw a0,D_80092874 /
//    move a3,v0` - so loop.c emits the symbol `la` first regardless of where the statement sits, and the 90.45.
//    Also measured: filter as a source pointer local with the record indexed, 85.55% / 208 bytes / 52 insns (the
//    `la` still first, the filter load then takes $v1, one register short); record as a pointer local with the
//    filter indexed, 90.45% / 204 / 51 (identical stream); the `do { } while (i < 0x31)` pointer-walk on both
//    cursors with the filter init written first, 90.10% / 204 / 51 (order unchanged, the latch walks lose their
//    retail pairing: filter/i/record against ours record/i/filter). Nothing left on this axis: park stays closed.
// round 674 (redo lane): re-measured 90.45% / 204 bytes / 51 insns (retail's exact size and count) on the indexed
//    body; four more bodies scored, no new best. The entry-block ORDER is not source-controlled at all, and not
//    because of loop.c:
//    (a) the two global stores written BELOW both pointer inits (`pFilter = D_80092874; pRecord = g_BattleQueueRecords;`
//        then `g_BattleEntries = pQueue; g_BattleEntryCount = 0;`) -> byte-identical stream, 90.10 / 204 / 51;
//    (b) the same as a GOTO loop (`loop:` label, `pFilter++ / i++ / pRecord++`, `if (i < 0x31) goto loop;`, so
//        there is no NOTE_INSN_LOOP_BEG and loop.c never runs) -> the same 18 rows, 90.10 / 204 / 51, i.e. the
//        `la`-before-`lw` order and the a0/a1 cursor roles come from cc1's block emission itself, not from
//        loop.c, so the round-480 lever's mechanism is upstream of every loop pass;
//    (c) no `pQueue` local at all (`g_BattleEntries = HeapAlloc(0xC4, 1);` and `g_BattleEntries[...]` in the
//        body) -> identical stream again, 90.10.
//    Every spelling emits `move i,zero / la a1,g_BattleQueueRecords / lw a0,D_80092874 / move a3,v0`, where retail has
//    `move i,zero / move a3,v0 / lui+lw a1,D_80092874 / lui+addiu a0,g_BattleQueueRecords`: same 51 insns, permuted, and
//    the permutation ignores statement order, the loop form and the presence of the pQueue pseudo.
//    try_flags --opt '-O2 -fno-schedule-insns2' COMPILE-FAILS under 2.7.2, so sched2 could not be isolated as
//    the reordering pass; that is the one experiment left on this function (cc1_probe a two-statement preheader
//    snippet in both source orders first - if the snippet preserves order, the reorder is function-specific).
// round 694 (redo lane): re-measured 90.45% / 204 bytes = retail's exact size / 51 insns; no new best, and the
//    last open experiment above is now CLOSED: cc1_probe.sh on a two-statement preheader snippet with the global load
//    written FIRST still prints `move $6,$0 / la $5,g_Records / lw $4,g_Filter / lw $8,g_Limit` (same la-first pair,
//    same $a1/$a0 hand-out as this function), so the order is cc1's block emission, not a function-specific shape.
//    try_flags on this body: -O3 90.45, -O1 51.25, so no -O level reaches it either. Lever
//    an-symbol-address-is-always-hoisted-above-the-load-in-the-preheader carries the measurement.
// round 715 (redo lane): re-measured 90.45% / 204 bytes = retail's size / 51 insns, 20 differing rows - unchanged.
//    ONE spelling the six earlier rounds never measured is now closed: the fully typed POINTER WALK with the RECORD
//    initialiser written FIRST (`pRecord = g_BattleQueueRecords; pFilter = D_80092874;` above the loop, then
//    `pRecord++; pFilter++;` at the tail) is byte-for-byte the same 90.45 / 204 / 51, with the `la a1` still ahead of
//    `lw a0` and the a0/a1 roles still mirrored - only the two LSR latch walks follow the roles into the other slot
//    (`addiu a1,a1,12` in the body, `addiu a0,a0,32` in the bnez slot). So the `la`-before-`lw` pair is dead from
//    both initialiser orders in both the indexed and the walked form; the park stays closed at 90.45.
// round 736 (park lane): re-measured 90.45% / 204 bytes = retail's exact size / 51 insns, 20 differing rows, no new best.
//    One spelling not in the earlier notes is now closed too: the inverted guard with an explicit continue
//    ('if (arg != 0 && limit < D_80092874[i].requiredProgress) continue;' + an unguarded store) is the same
//    90.45 / 204 / 51 stream, so the || and the early-continue forms are one shape to cc1.
//    Everything on the entry-block/cursor axis is measured dead: the retail loop keeps the FILTER cursor in $a1
//    and the record base in $a0 while cc1 hands the address of g_BattleQueueRecords $a1 and the hoisted D_80092874
//    load $a0; both pointer walks exist in retail, so they come from loop.c's strength reduction and the
//    preheader emission order is not source-controlled (see rounds 480/654/674/694/715).
/*
void func_8007EEE8(s32 arg) {
    s32 i;
    s32 limit;
    s32** pQueue;

    limit = g_GameState.fieldScriptMemory[0];
    pQueue = HeapAlloc(0xC4, 1);
    i = 0;
    g_BattleEntries = pQueue;
    g_BattleEntryCount = 0;
    for (; i < 0x31; i++) {
        if (arg == 0 || D_80092874[i].requiredProgress <= limit) {
            pQueue[g_BattleEntryCount++] = (s32*)&g_BattleQueueRecords[i];
        }
    }
    if (arg != 0) {
        BattleAppendExtraQueueEntry();
    }
}*/
INCLUDE_ASM("asm/battling/nonmatchings/main/misc6", func_8007EEE8);
















void BattleInitSpriteRectTable(void) {
    s32 tmp[12]; // unused: reproduces the original's 0x48 frame
    BattleSprite* pSprite;
    s32 count;
    s32 row;
    s32 col;
    s16 y;
    s16 x;

    g_BattleSpriteRects = HeapAlloc(0x3D4, 0);
    pSprite = g_BattleSpriteRects;
    count = 0x1FF;
    for (row = 0; row < BATTLE_SPRITE_RECT_GRID; row++) {
        y = 0x1A0 + row * 0x20;
        for (col = 0; col < BATTLE_SPRITE_RECT_GRID; col++) {
            x = col * 0x40;
            pSprite->clutX = 0x200;
            pSprite->clutY = count--;
            pSprite->clutW = 0x80;
            pSprite->clutH = 1;
            pSprite->texX = y;
            pSprite->texY = x;
            pSprite->texW = 0x1E;
            pSprite->texH = 0x40;
            pSprite++;
        }
    }
}

// best 96.42% / 504 bytes / 126 insns - ONE INSTRUCTION SHORT of retail's 508/127, so it cannot link.
//    THE HEAD IS NOW EXACT (prologue, `lw t0,48(sp)`, the idx wrap, g_BattleEntries) after two changes:
//    (1) form the sprite base BEFORE the queue entry - `pSprite = g_BattleSpriteRects;` then
//    `pSprite = &pSprite[*g_BattleEntries[idx]];` - which kills the old extra nop: 90.98 -> 93.65% and the body
//    to retail's exact 508 bytes / 127 insns. (2) `x = x + 0xD3;` (not `x += 0xD3;`) plus reusing the dead
//    `color` local for y1's partial sum (`color = y0 + 0x38; y1 = color + grow;`, a permuter find) gives
//    retail's y1 pair `addiu v0,v0,56 / addu v0,v0,a2`: 96.42%, one instruction short.
//    THE THREE RESIDUALS, named: retail `lw a0,0(v0)` with the rects base in v1, ours `lw v1,0(v0)` with the base
//    in s1 (value and base columns swapped - allocator tie; inline indexing, the count local, base-first and
//    value-first all measured); retail `addiu t0,t0,-0x40 / sra t0,t0,4` where cc1 folds `(color - 0x40) >> 4`
//    back to `sra a0,t0,4` on shade (this IS the missing instruction); and our x1 folds 0x34 into grow's addiu
//    (`addiu v1,a2,52 / addu v1,a1,v1`) where retail keeps `addiu v1,a0,52 / sll a2,t0,1 / addu v1,v1,a2`.
//    Permuter, three runs this family (base 666 -> 455 -> 445); its best 445 body is this one with
//    `half = 0x34; x1 = x0 + half + grow;` = 96.50% (a folding-constant local, still 504 bytes).
//    Round 504: computing the color word's operand INSIDE the arm (`color = shade + 0x40;` as the else
//    arm's first statement, `grow = shade + 0x40` deleted from before the if) DOES bring the missing
//    `addiu t0,t0,-0x40` back and gives retail's exact 508 bytes / 127 insns, but it also moves the
//    shade load out of the prologue (`lw t0,48(sp)` becomes `lw a1,48(sp)` after the saves), i.e. the
//    whole hand-out rotates: 88.33%. So the -0x40 IS reachable only together with that rotation; the
//    96.42% body keeps the prologue exact. Neither links.
//    Dead ends measured this round, do not repeat: `x1 = x0 + 0x34; x1 += grow;` 83.94% / 512 / 128 (the
//    allocator collapses and shade moves to a1), `color = x0 + 0x34; x1 = color + grow;` 78.43% / 512 / 128,
//    and the parameter-reassignment shape (`shade += 0x40` inside the arm) 504 bytes / 126.
//    Round 581: splitting the folding subtraction into two statements (`color = color - 0x40;
//    half = color >> 4;`) is byte-identical to the one-expression form (96.42 / 504 / 126), so the
//    fold is cse's value table following the copy through the entry block, not a statement shape.
//    Round 622: re-measured 96.42 / 504 / 126 (retail 508 / 127), and re-ran the round-504 arm-local
//    color together with retail's x0 association (`x0 = x - (half - 4);`, which does give retail's
//    `addiu a0,t0,-4 / subu a0,a3,a0` pair): the -0x40 comes back at retail's exact 508 / 127 but the
//    hand-out rotates as round 504 says - shade moves to a1 with its load at prologue slot 4 instead of
//    slot 2 (retail reuses the shade pseudo in place, `addiu t0,t0,0x40`, because the fold does not
//    happen there and shade dies at the add), 68 differing lines, 88.28%. One cause: the same body
//    cannot both keep `lw t0,48(sp)` in the prologue and lose the cse fold of (color - 0x40).
//    Round 643: re-measured 96.42 / 504 / 126 (retail 508 / 127) and pinned down WHY the fold is
//    block-scoped, which reduces the whole gap to one regalloc decision:
//     - the add `color = shade + 0x40` in the ENTRY block (this body) makes cc1 substitute shade
//       into `(color - 0x40)` and emit `sra t0,4` on shade, and the add itself takes a fresh
//       register (ours `addiu a2,t0,64`, retail `addiu t0,t0,64`) because shade stays live for the
//       folded half.
//     - the same add written INSIDE the else arm as a fresh local (`color = shade + 0x40;` as the
//       arm's first statement) is NOT folded: retail's `addiu t0,t0,-0x40` then `sra t0,t0,4`
//       appears and the body is retail's exact 508 bytes / 127 insns - but the shade pseudo then
//       takes $a1 with its `lw a1,48(sp)` AFTER the saves instead of $t0 in prologue slot 2, and the
//       sprite-rects base goes to s1 instead of v1: 88.33% / 508 / 127, 68 differing lines, every
//       one of them cascading from that single register choice.
//    New dead ends measured this round, on the 96.42 body (all 504 / 126): `(s32)((u32)color - 0x40) >> 4`
//    identical 96.42; `half = (color - 0x40) / 16;` 85.50 / 516 / 129; half computed BEFORE the
//    color word 90.12; and on the 508 body: half before the color word 82.39, and x0 written
//    `x - (half - 4)` 88.28, so `x + 4 - half` is the better of those two equal-size spellings.
//    Round 664: measured the single-expression sprite base under the entry-block add -
//    `count = *g_BattleEntries[idx]; pSprite = &g_BattleSpriteRects[count];` - and it DOES give
//    retail's exact 508 bytes / 127 insns, at 93.74%: the count/scale/base hand-out rotates
//    (count to v1 with a `nop` and `sll/addu` on it BEFORE the base load; retail loads the base in
//    count's load slot and scales after). Pairing it with the arm-local `color = shade + 0x40`
//    is 85.65 / 512 / 128: the shade load goes back to a1 and the tail re-associates (y1 comes out
//    `addiu t0,a0,56`), so that pairing is worse than either half. The base form does not unstick
//    the -0x40 either: under it the arm-local add still folds half to `sra a1,a1,4` on shade.
//    Nothing this round beat 96.42, and 96.42 is what is parked below.
//    LEAD for the next round (same mechanism, new handle): the 508 body needs shade to keep $t0 and
//    its stack load hoisted into prologue slot 2 WHILE the arm still computes the add. Only an
//    entry-block use of shade hoists that load, and every entry-block use tried so far is either the
//    add itself (which folds half) or dead (removed). What to look for is a shape that starts
//    shade's live range in the entry block with no instruction of its own. Do not re-run the
//    permuter: three runs on this family (base 666 -> 455 -> 445) found nothing structural.
//    Round 684: re-measured the round-504 "arm-local color" body here (the add as the else arm's first
//    statement, "grow = shade + 0x40" and "color = grow" deleted from the entry block): 88.33% / 508
//    bytes / 127 insns - retail's exact SIZE, but it does NOT bring back the missing
//    "addiu t0,t0,-0x40": cc1 emits "sra a1,a1,4" on shade there too, because cse records the arm's
//    "t0 = shade + 0x40" and folds the subtract inside the single insn that does it, so the -0x40 is
//    unreachable from either placement of the add. That makes the round-504/622 note's claim that the
//    arm-local body carries the missing instruction stale: no spelling tried in five rounds (entry-block
//    add, arm-local add, split statements, unsigned cast) produces it, so this park stays at 96.42.
// ROUND 704: THE -0x40 IS REACHABLE AND THE ROUND-684 NOTE ABOVE IS WRONG ABOUT IT. The spelling is the
//    parameter ITSELF: write the add IN PLACE as the else arm's first statement
//    (`shade = shade + 0x40;` ... `half = (shade - 0x40) >> 4;`), not through a fresh local. A
//    cc1_probe on this unit shows why: with a fresh destination (`grow = shade + 0x40`) cse knows
//    reg = shade+0x40 and folds the subtract back to shade (that is the 96.42 body), while with the
//    SAME pseudo on both sides the value-table entry is self-referential, cse keeps the set, and the
//    arm emits retail's `addiu t0,t0,-0x40` / `sra t0,t0,4` (probe: `if (shade == 0x40) {..} else {
//    shade = shade + 0x40; .. half = (shade - 0x40) >> 4; }` gives `bne $5,$2` with `addu $5,$5,64`
//    in the delay slot and `addu $2,$5,-64` / `sra $2,$2,4` in the arm).
//    MEASURED on this function: retail's exact 508 bytes / 127 insns at 87.56%, so the residual is now
//    ONE hand-out: shade takes $a1 (its `lw a1,0x30(sp)` after the saves) where retail has $t0 with the
//    load in prologue slot 2, and everything downstream follows (half $a0 vs $t0, x0 $a1 vs $a0, y0 $v0
//    in both). Also measured on that body, do not repeat: the single-expression sprite base
//    (`pSprite = &g_BattleSpriteRects[count];`) is 84.88 / 512 / 128 and hoisting shade into a source
//    local at the top (`light = shade;`) is 85.28 / 512 / 128 - both cost an extra copy. Next attempt
//    should go at why the entry-block allocno picks the free $a1 over the equally free $t0 (the load
//    can only reach prologue slot 2 if its register is free before the `move s0,a1`), e.g. by giving
//    something else in the entry block a claim on $a1.
// ROUND 724: both known skeletons re-measured unchanged - this park 96.42 / 504 / 126, the round-704
//    in-place body 87.56 / 508 / 127. New facts on the SPRITE-BASE half of the residual (it differs in
//    BOTH bodies, so fixing shade alone would not close the function): retail has `lw a0,0(v0)` (count
//    in $a0, the register idx dies in) then `lui v1/lw v1` (base in a TEMP) then the whole *20 scale,
//    then `addu s1,v1,v0`. The `lui v1` base temp appears ONLY from the single-expression form
//    `pSprite = &g_BattleSpriteRects[count];` (the two-step `pSprite = g_BattleSpriteRects; pSprite =
//    &pSprite[count];` coalesces base into s1: `addu s1,s1,v0`), but that form also gives count $v1,
//    so cc1 needs a `nop` for the reuse and sched1 splits the scale AROUND the base load:
//    `lw v1,0(v0) / nop / sll v0,v1,0x2 / addu v0,v0,v1 / lui v1 / lw v1 / sll v0,v0,0x2` = 512 / 128,
//    84.88 in the 508-shade context (do not re-run). Removing the `count` local entirely
//    (`pSprite = &g_BattleSpriteRects[*g_BattleEntries[idx]];`) is byte-identical to the count-local
//    form, so the pseudo is not the handle: two pseudos die in the same slot and local-alloc hands
//    both $v1. Next attempt must move BOTH registers (count->$a0, shade->$t0 in prologue slot 2).
// ROUND 744 PARK 87.83% / 508 bytes / 127 insns = retail's EXACT size, 46 differing lines, ONE residual (a register).
//    This supersedes the 96.42% / 504 / 126 body quoted in the pile above. That body reads a HIGHER fuzzy but is one
//    instruction SHORT of retail's 127, so it can never link, and it carries two residuals; this one is
//    instruction-complete and carries one. Both numbers were re-measured this round.
//    WHAT CHANGED, and it closes the count / sprite-base half that every earlier round called a residual: retail's
//    `lw a0,0(v0)` (the record's sprite index), the rects base in the `lui v1` / `lw v1` temp and `addu s1,v1,v0` now
//    all come out. The spelling is to REUSE THE PARAMETER for the sprite index - `idx = *g_BattleEntries[idx];`
//    `pSprite = &g_BattleSpriteRects[idx];` - not a fresh `count` local. local-alloc keeps the redefinition in the
//    register the old value died in ($a0 held idx), which is the levers.md rule "a caller-saved temp in $a0 is a
//    redefinition of the variable already there" applied to a LOADED count. A fresh `count` (either
//    `count = *g_BattleEntries[idx]` or the single-expression base) put the count in $v1 and the base in $s1 instead:
//    58 -> 46 differing lines at retail's exact 508 / 127.
//    THE ONE REMAINING RESIDUAL IS shade. Retail loads it into $t0 in prologue slot 2 and keeps $t0 through the body;
//    ours loads it into $a1 after the `move s0,a1` (the register that move frees) and every downstream hand-out rotates
//    with it: half $a0 against retail $t0, x0 $a1 against $a0, y0 $v0 in both, the y0<<16 temp $a2 against $a1, grow
//    $a0 against $a2. Same statements in the same order, same instruction count - global_alloc's hand-out, not a shape.
//    ALSO MEASURED THIS ROUND, both dead: the local declaration order (byte-identical, as levers.md already predicts)
//    and dropping the now-unused `count` local (no change, 87.83 on both runs).
//    THE ONLY HANDLE LEFT: shade's live range has to start before the `move s0,a1` for $a1 to be unavailable when the
//    register is handed out, and only an entry-block use of shade does that - but every entry-block use tried (the
//    entry-block `grow = shade + 0x40`, the 504-byte body) loses retail's `addiu t0,t0,-0x40`. Presets were settled in
//    earlier rounds on Default (2.6.0 87.92, 2.7.2-cdk 80.99, -G0 a tie, all on the old body).
//    FACTS still true: the if arm is `shade == 0x40` and the else arm grows shade in place; `half = (shade - 0x40) >> 4`
//    has to be written against the SAME pseudo (the self-referential value-table entry is what keeps the `-0x40`); the
//    HUD tail (uv words, GetClut, GetTPage, AddPrim) is exact; the frame is 0x20 with s0/s1/ra.
/*
void func_8007F05C(s32 idx, POLY_FT4* pPkt, s32 flag, s32 x, s32 shade) {
    BattleSprite* pSprite;
    s32 half;
    s32 grow;
    s32 color;
    s32 n;
    s32 u;
    s32 x0;
    s32 y0;
    s32 x1;
    s32 y1;

    if (flag != 0) {
        x = x + 0xD3;
    } else {
        x = x + 0x33;
    }
    n = g_BattleEntryCount;
    if (idx > n - 1) {
        idx -= n;
    }
    if (idx < 0) {
        idx += n;
    }
    idx = *g_BattleEntries[idx];
    pSprite = &g_BattleSpriteRects[idx];
    if (shade == 0x40) {
        setlen(pPkt, 9);
        pPkt->code = 0x2D;
        *(u_long*)&pPkt->x0 = x | (0x30 << 16);
        *(u_long*)&pPkt->x1 = (x + 0x3C) | (0x30 << 16);
        *(u_long*)&pPkt->x2 = x | (0x70 << 16);
        *(u_long*)&pPkt->x3 = (x + 0x3C) | (0x70 << 16);
    } else {
        shade = shade + 0x40;
        setlen(pPkt, 9);
        *(u_long*)&pPkt->r0 = shade | (shade << 8) | (shade << 16) | 0x2C000000;
        half = (shade - 0x40) >> 4;
        x0 = x + 4 - half;
        y0 = 0x34 - half;
        grow = half * 2;
        x1 = x0 + 0x34 + grow;
        color = y0 + 0x38;
        y1 = color + grow;
        *(u_long*)&pPkt->x0 = x0 | (y0 << 16);
        *(u_long*)&pPkt->x1 = x1 | (y0 << 16);
        *(u_long*)&pPkt->x2 = x0 | (y1 << 16);
        *(u_long*)&pPkt->x3 = x1 | (y1 << 16);
    }
    u = pSprite->texX * 2;
    *(u_short*)&pPkt->u0 = u | (pSprite->texY << 8);
    *(u_short*)&pPkt->u1 = u + 0x3B | (pSprite->texY << 8);
    *(u_short*)&pPkt->u2 = u | ((pSprite->texY + 0x3F) << 8);
    *(u_short*)&pPkt->u3 = u + 0x3B | ((pSprite->texY + 0x3F) << 8);
    pPkt->clut = GetClut(pSprite->clutX, pSprite->clutY);
    pPkt->tpage = GetTPage(1, 0, pSprite->texX & 0xFF80, pSprite->texY);
    AddPrim(g_BattleRootOrderingTable, pPkt);
}*/
INCLUDE_ASM("asm/battling/nonmatchings/main/misc6", func_8007F05C);







// 4-s16 set of cursor-arrow part offsets, indexed by the sign of the cursor's
// step: entry 0 for a leftward step, entry 1 for a rightward one.
typedef struct {
    /* 0x0 */ s16 indexDelta0;
    /* 0x2 */ s16 indexDelta1;
    /* 0x4 */ s16 indexDelta2;
    /* 0x6 */ s16 xOffset;
} BattleCursorOffset; // Size: 0x8

extern BattleCursorOffset g_BattleCursorArrowOffsets[];
extern POLY_FT4 D_80099DA8[];
extern u8 D_8006FE88[];
extern s32 g_BattleCursorIndex0;
extern s32 g_BattleCursorIndex1;
extern s32 g_BattleSlotConfirmFlags;
extern s32 g_BattlePrevCursorIndex0;
extern s32 g_BattleCursor0Step;
extern s32 g_BattleCursor0Offset;
extern s32 g_BattlePrevCursorIndex1;
extern s32 g_BattleCursor1Step;
extern s32 g_BattleCursor1Offset;
extern s32 g_BattleSlot0TextColor;
extern s32 g_BattleSlot1TextColor;
// Second declaration of the two step globals so that the read-back of the value
// a cursor block just stored is not forwarded away. Same symbol, so the reloc
// and the link are unchanged.
extern s32 g_BattleCursor0StepReadback[] __asm__("g_BattleCursor0Step");
extern s32 g_BattleCursor1StepReadback[] __asm__("g_BattleCursor1Step");

void func_8007F05C(s32 idx, POLY_FT4* pPkt, s32 flag, s32 x, s32 shade);
s32 BattleTestSlotBit(s32 slot);

/*
ROUND 682 PARK 87.52% / 1496 bytes / 374 insns (retail 1500 / 375) - ONE INSTRUCTION SHORT, so this is a
   starting point, not a candidate. It replaces round 545's 86.78% / 1500 / 375 body (still described in the
   note below) because it fixes the first divergence in the stream.
   WHAT CHANGED: the magnitude of the cursor index delta gets its OWN local (`mag`), separate from the `step`
   that takes the -0x24/0x24. With one local for both, cc1 merged them, negated in place and duplicated the
   `slti` into the `bgez` delay slot; with two locals the abs block is retail's exactly (bgez / move v0 delay /
   negu / slti / bnez) and the stream stops differing at 0x68. It also loses the instruction the old body spent
   on that duplicate, hence 374.
   THE READ-BACK IS NOW ANSWERED, and it is not the whole story: retail's `sw Step / lw Step / sw Step /
   sw Offset` is a genuine read-back that cse forwards in plain C. Marking the four step/offset externs
   `volatile` reproduces the `lw` (88.60% / 1512 / 378); making the source read the global back into `step` and
   store it again reproduces all four instructions (89.17% / 1528 / 382). Both overshoot by 3 and 7, and a
   whole-declaration volatile is not shippable here (main/misc7.c declares the same symbols plain), so neither
   is parked. Read them as the probe that the residual is a read-back plus an allocator cascade.
   So "our 374 + 4 = retail" is wrong: retail spends its 375 differently. Whatever spelling closes the pair
   must give back the duplicate s2 magic (0x38E38E39 materialised twice, retail once, -2) and the two
   `sra v1,v1,0x1f` displacements in the shade region at the same time.
   ALSO MEASURED, do not re-run: the decay blocks' delta-in-$a1 against retail's $v1 is a global_alloc choice
   (statement order, `step = delta; if (step < 0) step = -step;` and the ternary all measure identical);
   dividing the shade expressions by the `range` local instead of the literal 0x24 is 82.30 / 1428 / 357,
   because cc1 stops folding the magic.
   FACTS: the offset table is indexed at the use, g_BattleCursorArrowOffsets[sign].indexDeltaN; the second call of each cursor
   block passes (abs(step) << 6) / 0x24, NOT the 0x24 - abs form of the first; g_BattleCursorArrowOffsets is two 8-byte s16
   quads {1,-1,2,36} / {-1,-2,1,-36} indexed by `g_BattleCursorNStep >= 0`; the function takes no parameters.
*/
// ROUND 691 PARK 88.98% / 1512 bytes / 378 insns (retail 1500 / 375) - the read-back is FOUND, the body is 3 over.
//    WHAT CHANGED: the two-cursor decay blocks' `sw Step / lw Step / sw Offset` read-back (round 536/633/682 called
//    it unreachable) IS reachable, with the repo's own round-444/519/640 lever: a second declaration of the SAME
//    symbol as an ARRAY with an `__asm__` label, so the load is a `(mem (symbol_ref))` cse cannot forward and the
//    reloc still names g_BattleCursor0Step (the link is unchanged). `extern s32 g_BattleCursor0StepReadback[]
//    __asm__("g_BattleCursor0Step");` + `g_BattleCursor0Offset = g_BattleCursor0StepReadback[0];` gives retail's
//    `lui v0,%hi / lw v0,%lo(v0)` after the `$at`-expanded store: 87.49/1496/374 -> 88.98/1512/378, and the stream
//    now contains BOTH of retail's missing loads. A cc1 probe confirms why a plain spelling cannot: at -O2 cc1
//    forwards a load of a just-stored symbol (it is the DECL that differs, not the address), so only a second
//    declaration produces the load.
//    THE BARRIER ALSO GIVES RETAIL'S ORDER (measured, 88.15/1520/380): `g_BattleCursor0Step = step;
//    do { } while (0); step = g_BattleCursor0StepReadback[0]; g_BattleCursor0Step = step;
//    g_BattleCursor0Offset = step;` emits retail's EXACT `sw Step / lw Step / sw Step / sw Offset` in that order -
//    without the barrier the load is hoisted above the first store. That body is instruction-complete against
//    retail's decay blocks and is +5 instructions, so the next round should start from IT and hunt the +5, not from
//    this one. Case order and the four globals are exact there; only registers differ (see RESIDUAL).
//    RESIDUAL on this 378 body, accounted exactly (+3): (1) +4 - each cursor's offset global is still read TWICE
//    (once for the abs, once as arg3). Retail loads it ONCE and passes that register to the call. Measured: giving
//    it a source local (`offset = g_BattleCursor0Offset; step = offset; if (step < 0) step = -step;` ... arg3 =
//    `offset`) drops the second load and reproduces retail's `bgez a3 / addu v1,a3,zero / negu v1,v1` shape, and
//    lands 1508/377 at 85.78 with the read-back in place - a LOWER fuzzy despite one less instruction (the usual
//    non-monotone), so it was not parked. (2) +2 - the 0x38E38E39 magic is materialised once per cursor block
//    (`li s2,%hi` + `ori s2` twice) where retail materialises it once and keeps it in s2 across all the calls.
//    (3) +1 - `range` (0x24) likewise: retail's single `ori s3,zero,0x24`, ours `li s3,0x24` per block. Both
//    constants are rematerialised rather than kept live between blocks even though s2 and s3 are saved, and
//    dividing by the `range` local instead of the literal is 82.30 (measured, round 633) - the pair is the wall.
//    ALSO MEASURED THIS ROUND, do not re-run: presets are settled (try_flags.sh: Default 87.49, gcc-2.6.0 85.57,
//    gcc-2.7.2-cdk 80.41 on the pre-alias body, so Default is right); the decay block's delta-in-$a1 vs retail's
//    $v1 and the `blez`-vs-`bgtz` polarity survive every spelling (round 633 again); a pointer local for the step
//    global was not tried and is not needed now that the alias works.
//    FACTS (still true): the offset table is indexed at the use, g_BattleCursorArrowOffsets[sign].indexDeltaN; the second call of
//    each cursor block passes (abs(step) << 6) / 0x24, NOT the 0x24 - abs form of the first; g_BattleCursorArrowOffsets is two
//    8-byte s16 quads {1,-1,2,36} / {-1,-2,1,-36} indexed by `g_BattleCursorNStep >= 0`; the function takes no
//    parameters; the six decay blocks, the 3rd/4th calls and the HUD tail are exact.
// ROUND 700 PARK 88.18% / 1520 bytes / 380 insns (retail 1500 / 375). Supersedes the round-691 note below:
//    that 88.98/1512/378 body had the read-back load HOISTED above the first store, i.e. it was missing the
//    two instructions retail has there. This body is the instruction-complete one.
//    FRAME SOLVED (+1 instruction, the whole prologue/epilogue): retail's 0x50 frame carries 0x20 of stack
//    locals that nothing reads. `s32 tmp[8];` on its own reproduces it (measured 89.01% / 1512 / 378 with the
//    hoisted read-back, 243 differing rows against 267 without it). It is in the park body; someone should
//    still look for the real 0x20-byte local, it is not in the disassembly's stack accesses.
//    READ-BACK: the round-691 `do { } while (0);` barrier DOES give retail's exact `sw Step / lw Step /
//    sw Step / sw Offset` order once the loaded value is stored to Step again before Offset.
//    OFFSET IS LOADED ONCE: `offset = g_BattleCursor0Offset; step = offset; if (step < 0) step = -step;
//    shade = ((range - step) << 6) / 0x24;` with arg4 = `offset` gives retail's single `lw a3` plus
//    `addu v1,a3,zero`, and the shade's `subu v1,s3,v1` count is right.
//    RESIDUAL (+5, unlocated): aligning both 526-row streams by opcode shows every remaining differing row is
//    a 1-for-1 replace - register hand-out or a reorg position - except ONE: retail keeps 0x38E38E39 in s2
//    for the whole function (3 insns: a `lui` duplicated into the beqz delay slot, a `lui` after the store,
//    then `ori`) where this body materialises it twice (4 insns). Everything else is (a) `delta` in $a1 where
//    retail has $v1, which is also what flips the polarity `blez a1` vs retail's `bgtz v1` (same instruction
//    count; round 633 measured three statement shapes identical), and (b) retail's `srl s0,s0,0x1f` (the
//    `sign = step >= 0` of the shade block) and `addiu s1,s1,40` (pPkt++) sitting in the confirm-flag `bnez`
//    delay slot where this body places them earlier - also same count. Next attempt should go at the s2 magic
//    and the delta register, not the statement order.
// ROUND 720 REDO (un-parked, 4 scored runs, live): the round-710 body measures 89.04% / 1508 bytes /
//    377 insns against retail 1500 / 375, and the whole residual is +2 INSTRUCTIONS, now accounted:
//    retail materialises the 0x38E38E39 division magic ONCE for the entire function (a `lui s2` in the
//    `beqz g_BattleCursor1Offset` delay slot + `lui s2` + `ori s2` = 3 insns, and all four `mult v1,s2`
//    reuse s2 across the calls) and `range` once (`ori s3,zero,0x24`); this body materialises each once
//    PER CURSOR BLOCK (`li s2,%hi`+`ori` twice = 4, `li s3,0x24` twice = 2, one of each pair being the
//    reorg delay-slot duplicate). 6 against 4 = exactly +2, so no other part of the stream is over
//    count: the decay read-backs, the eight calls and the HUD tail are instruction-exact.
//    Sharing the magic between the two blocks is closed on the source side: the second cursor block
//    begins a new cse extended basic block (.L8007F588 has two predecessors, the fall-through and the
//    `bnez flags&2`), so the four divisions can never come out as one pseudo. Measured this round and
//    reverted: `range = 0x24;` moved from the head of the shade region to retail's site (after the
//    offset load) is byte-identical - sched1 hoists it back into the same delay slot - 88.48% fuzzy on
//    the same 377 insns; gcc-2.6.0 screens at 87.92. Do not re-brief this function without a new idea
//    for sharing a constant across extended basic blocks.
// ROUND 710 PARK 89.04% / 1508 bytes / 377 insns (retail 1500 / 375) - the best; supersedes the
//    round-700 88.18/1520/380 body, which had the same structure plus two found instructions.
//    WHAT CHANGED (+1.9): each INNER shade block re-read its own step global for arg4
//    (`g_BattleCursor0Step + g_BattleCursorArrowOffsets[sign].xOffset`) while the abs above it negated the loaded
//    value in place, so cc1 emitted a SECOND `lui`/`lw g_BattleCursorNStep` there.  Retail loads it
//    once and reuses that register in `addu a3,a3,t0`.  Mirroring the offset pattern that already
//    worked (`step = g_BattleCursor0Step; mag = step; if (mag < 0) mag = -mag; shade = (mag << 6) /
//    0x24;` and pass `step` as part of arg4) gives retail's `bgez t0 / move a3,t0 / negu t0,t0` and
//    removes both re-loads: 88.18/1520/380 -> 88.98/1508/377.
//    ALSO MEASURED THIS ROUND: writing arg4 as `g_BattleCursorArrowOffsets[sign].xOffset + step` (table operand
//    first) instead of `step + ...` gives retail's `addu a3,a3,t0` order - 89.04 and four fewer
//    differing rows.  Moving `range = 0x24;` to between the offset load and the abs (retail's order)
//    is a tie at 89.04, so it stays at the head of the shade region.
//    RESIDUAL, exactly +2, both constant rematerialisation; every other row is a 1-for-1 replace:
//    1. +1 the 0x38E38E39 magic.  Ours materialises it once per cursor block (`lui`+`ori` twice = 4
//       insns); retail once, with reorg duplicating the `lui` into the confirm-flag `beqz` delay slot
//       (3 insns).  So in retail ONE const pseudo fed all four divisions; ours does not merge across
//       the boundary between the two cursor blocks even though s2 stays free and both bodies save
//       exactly s0-s3.
//    2. +1 `range`.  Ours has `li s3,0x24` TWICE inside the FIRST shade block (one of them in the
//       last decay block's `beqz` delay slot) where retail has a single `ori s3,zero,0x24`; our
//       second block reuses s3 correctly, so this is a reorg duplicate, not a live-range failure.
//    Remaining rows, all same-count: the decay blocks' delta sits in $a1/$t0 where retail has $v1
//    (the `blez` against retail's `bgtz` polarity follows from that register; round 633 measured
//    three statement shapes identical) and one `sra v1,v1,0x1f` displaced by a row.
//    FACTS (unchanged, do not re-derive): the offset table is indexed at the use; the first call of a
//    cursor block passes ((range - abs(offset)) << 6) / 0x24 and the inner call (abs(step) << 6) /
//    0x24; g_BattleCursorArrowOffsets is two 8-byte s16 quads {1,-1,2,36} / {-1,-2,1,-36} indexed by
//    `g_BattleCursorNStep >= 0`; the function takes no parameters; the six decay blocks, the 3rd/4th
//    calls and the HUD tail are exact; the unused `s32 tmp[8]` is what reproduces retail's 0x20 of
//    stack locals and the 0x50 frame; dividing by the `range` local instead of the literal is 82.30
//    (round 633); presets are settled on Default (round 691).
// ROUND 729 REDO (un-parked, 5 scored runs): re-measured 89.04% / 1508 bytes / 377 insns (retail
//    1500 / 375) - the round-710 body is still the best, and its account of the +2 is now confirmed at
//    cc1 level (build/src/battling/main/misc6.c.s): the two extra insns are exactly (a) the 0x38E30000 /
//    0x8E39 pair emitted TWICE, once per cursor block, and (b) `li $19,0x24` emitted twice - the real
//    range load at the decay join plus a reorg delay-slot copy of it into the 4th decay block's `beq`.
//    Retail's join block begins with `lui s2`, so reorg copied the MAGIC into that delay slot and its
//    `ori s3,$0,0x24` sits after the offset load; ours begins with the range load.  A fix has to make
//    the range load follow the magic's expansion (or stop reorg copying it); no statement shape does.
//    Measured and reverted this round (all against the 89.04 baseline): decay abs as if/else and as
//    `mag = delta; if (delta < 0) mag = -delta;` -> byte-identical stream (the fold does not make ABS_EXPR
//    in 2.7.2, so the branch keeps testing the copy); `shade = (range - step) << 6; shade /= 0x24;`
//    -> 87.05 / 1508 / 377, 280 differing rows (worse); a `do { } while (0);` barrier between the 4th
//    decay block and `range = 0x24;` -> byte-identical object.  Presets re-screened: gcc-2.6.0 87.92,
//    gcc-2.7.2-cdk 80.99, -G0 89.04 (tie with Default) - Default stands.
// ROUND 729 PARK 89.81% / 1504 bytes / 376 insns (retail 1500 / 375) - best; supersedes 89.04.
//    WHAT CHANGED (-1 insn, 266 -> 239 differing rows): `mag = __builtin_abs(delta);` instead of
//    `mag = delta; if (mag < 0) mag = -mag;` in BOTH decay blocks.  The if-form leaves the abs a
//    two-def pseudo, so gcc branches on the COPY (`move v0,v1 / bgez v0, nop / negu v0,v0`, 4 insns);
//    the builtin defines it once and mips.md's abssi2 pattern gives retail's in-place-on-first-operand
//    `bgez v1 / move v0,v1 / negu v0,v0` (3 insns).  See levers.md, an-if-shape-abs-... .
//    RESIDUAL NOW EXACTLY +1: the 0x38E30000/0x8E39 magic is still materialised twice (once per cursor
//    block) where retail materialises it once for all four divisions.  Everything else is a 1-for-1
//    replace: the decay block's step constant is in t0 and gcc inverts the test (`blez v1 / li t0,0x24`
//    then `li t0,-36`) where retail has `bgtz v1 / li v0,-36` then `li v0,0x24`, plus reorg placements
//    of `srl s0,s0,0x1f` / `addiu s1,s1,40` / `sra v1` in the confirm-flag delay slots.
//    NEXT: try the step assignment as a conditional expression (`step = delta > 0 ? -0x24 : 0x24;`) for
//    retail's branch polarity and the v0 hand-out; then the per-EBB magic, which no statement shape or
//    block barrier has moved (see the round-720 note below).
// ROUND 730 PARK 95.20% / 1508 bytes / 377 insns (retail 1500 / 375), 196 differing rows - BEST
//    PERCENTAGE; supersedes the round-729 89.81 / 1504 / 376 body (whose only advantage is being one
//    instruction shorter, and which is not a match either).
//    TWO MOVES, both measured against the 89.81 body:
//    1. `sign = g_BattleCursorNStep >= 0;` MOVED AFTER the shade division in BOTH shade blocks (it is
//       not used until the arrow block's `g_BattleCursorArrowOffsets[sign]`).  The join block then loads
//       the OFFSET global before the STEP global - retail's order (`lui a3,%hi(Offset)` first, `lui
//       v0,%hi(Step)` after the mult, then `nor s0,zero,v0`), where the 89.81 body had sched1 hoist the
//       Step load to the top of the block: 89.81 -> 93.84%, 239 -> 200 rows, but +1 insn (1504 ->
//       1508), because with the Step load no longer first nothing is left for reorg to steal into the
//       last decay block's `beqz` delay slot (that slot is a `nop`; retail fills it with `lui s2`).
//    2. the decay arms written as `if (delta <= 0) { step = 0x24; } else { step = -0x24; }` (identical
//       semantics, and `delta` there is the already-negated value).  This is what gives retail's
//       `bgtz v1,<+0x84>` with fall-through `li v0,-36` and taken `li v0,0x24`; the `if (delta > 0)`
//       form emits `blez` with the arms the other way round: 93.84 -> 95.20%, 200 -> 196 rows.
//    RESIDUAL: (a) in all six decay blocks the `step` pseudo is `$t0` where retail has `$v0`; this is
//    the whole of the +1 above, since retail's `lui %hi(0x38E38E39)` then fills the delay slot;
//    (b) the magic is still materialised once per cursor block where retail materialises it once for
//    all four `mult`s (round 720: .L8007F588 starts an ebb, so the sharing is unreachable from source).
//    MEASURED DEAD THIS ROUND (against the body above): `step = delta > 0 ? -0x24 : 0x24;`
//    byte-identical to the if/else; `range = 0x24;` hoisted to the top of the function 89.78 / 263
//    rows, and moved to retail's site after the offset load 94.30 / 1512 / 378; `s32 step` declared
//    first among the locals byte-identical; the decay written as `g = step > 0 ? step - 2 : step + 2;`
//    92.80 / 1476 / 369 (two instructions SHORT - the ternary folds the two `addiu`s into one arm).
//    NEXT: the `$t0`/`$v0` hand-out is the remaining gap, and it is a local-alloc choice made
//    separately in each of the six decay blocks (declaration order and the arm swap both leave it).
/*
void func_8007F258(void) {
    POLY_FT4* pPkt;
    s32 tmp[8]; // unused: reproduces the original's 0x20 of stack locals
    s32 delta;
    s32 mag;
    s32 step;
    s32 range;
    s32 shade;
    s32 sign;
    s32 offset;

    pPkt = &D_80099DA8[g_BattleDrawBufferIndex * 10];

    delta = g_BattlePrevCursorIndex0 - g_BattleCursorIndex0;
    if (delta != 0) {
        mag = __builtin_abs(delta);
        if (mag >= 4) {
            delta = -delta;
        }
        if (delta <= 0) {
            step = 0x24;
        } else {
            step = -0x24;
        }
        g_BattleCursor0Step = step;
        do { } while (0);
        step = g_BattleCursor0StepReadback[0];
        g_BattleCursor0Step = step;
        g_BattleCursor0Offset = step;
    }
    delta = g_BattlePrevCursorIndex1 - g_BattleCursorIndex1;
    if (delta != 0) {
        mag = __builtin_abs(delta);
        if (mag >= 4) {
            delta = -delta;
        }
        if (delta <= 0) {
            step = 0x24;
        } else {
            step = -0x24;
        }
        g_BattleCursor1Step = step;
        do { } while (0);
        step = g_BattleCursor1StepReadback[0];
        g_BattleCursor1Step = step;
        g_BattleCursor1Offset = step;
    }

    step = g_BattleCursor0Step;
    if (step != 0) {
        if (step > 0) {
            step -= 2;
        } else {
            step += 2;
        }
        g_BattleCursor0Step = step;
    }
    step = g_BattleCursor0Offset;
    if (step != 0) {
        if (step > 0) {
            step -= 4;
        } else {
            step += 4;
        }
        g_BattleCursor0Offset = step;
    }
    step = g_BattleCursor1Step;
    if (step != 0) {
        if (step > 0) {
            step -= 2;
        } else {
            step += 2;
        }
        g_BattleCursor1Step = step;
    }
    step = g_BattleCursor1Offset;
    if (step != 0) {
        if (step > 0) {
            step -= 4;
        } else {
            step += 4;
        }
        g_BattleCursor1Offset = step;
    }

    range = 0x24;
    offset = g_BattleCursor0Offset;
    step = offset;
    if (step < 0) {
        step = -step;
    }
    shade = ((range - step) << 6) / 0x24;
    sign = g_BattleCursor0Step >= 0;
    g_BattlePrevCursorIndex0 = g_BattleCursorIndex0;
    g_BattlePrevCursorIndex1 = g_BattleCursorIndex1;
    func_8007F05C(g_BattleCursorIndex0, pPkt++, 0, offset, shade);
    if ((g_BattleSlotConfirmFlags & 1) == 0) {
        step = g_BattleCursor0Step;
        mag = step;
        if (mag < 0) {
            mag = -mag;
        }
        shade = (mag << 6) / 0x24;
        func_8007F05C(g_BattleCursorIndex0 + g_BattleCursorArrowOffsets[sign].indexDelta0, pPkt++, 0, g_BattleCursorArrowOffsets[sign].xOffset + step, shade);
        func_8007F05C(g_BattleCursorIndex0 + g_BattleCursorArrowOffsets[sign].indexDelta1, pPkt++, 0, -0x24, 0);
        func_8007F05C(g_BattleCursorIndex0 + g_BattleCursorArrowOffsets[sign].indexDelta2, pPkt++, 0, 0x24, 0);
    }

    offset = g_BattleCursor1Offset;
    step = offset;
    if (step < 0) {
        step = -step;
    }
    shade = ((range - step) << 6) / 0x24;
    sign = g_BattleCursor1Step >= 0;
    func_8007F05C(g_BattleCursorIndex1, pPkt++, 1, offset, shade);
    if ((g_BattleSlotConfirmFlags & 2) == 0) {
        step = g_BattleCursor1Step;
        mag = step;
        if (mag < 0) {
            mag = -mag;
        }
        shade = (mag << 6) / 0x24;
        func_8007F05C(g_BattleCursorIndex1 + g_BattleCursorArrowOffsets[sign].indexDelta0, pPkt++, 1, g_BattleCursorArrowOffsets[sign].xOffset + step, shade);
        func_8007F05C(g_BattleCursorIndex1 + g_BattleCursorArrowOffsets[sign].indexDelta1, pPkt++, 1, -0x24, 0);
        func_8007F05C(g_BattleCursorIndex1 + g_BattleCursorArrowOffsets[sign].indexDelta2, pPkt, 1, 0x24, 0);
    }

    BattleSetTextCursor(0xA0, 0x78);
    BattleByteRegTestReg(D_8006FE88);
    BattleSetTextCursor(0x50, 0x78);
    if (BattleTestSlotBit(g_BattleEntries[g_BattleCursorIndex0][0]) != 0) {
        func_8007EE68(g_BattleSlot0TextColor);
    } else {
        BattleSetTextColor(g_BattleSlot0TextColor);
    }
    BattleByteRegTestReg((u8*)g_BattleEntries[g_BattleCursorIndex0][2]);
    BattleSetTextCursor(0xF0, 0x78);
    if (BattleTestSlotBit(g_BattleEntries[g_BattleCursorIndex1][0]) != 0) {
        func_8007EE68(g_BattleSlot1TextColor);
    } else {
        BattleSetTextColor(g_BattleSlot1TextColor);
    }
    BattleByteRegTestReg((u8*)g_BattleEntries[g_BattleCursorIndex1][2]);
    BattleSetTextColor(0);
}*/
INCLUDE_ASM("asm/battling/nonmatchings/main/misc6", func_8007F258);












// PARKED 86.78% / 1500 bytes / 375 insns - EXACTLY retail's size (round 545, Default).
//   Round 545 progress: the old 86.07/1496 body re-read each cursor's offset global twice (once
//   for the abs, once as arg3) and rematerialised BOTH constants, so its frame was 0x48 with three
//   saved regs.  Giving the shade range a source local (`s32 range = 0x24;` before the first shade
//   block, used in the two `range - step` subtractions, divisor still the literal) buys retail's
//   `ori s3,zero,0x24`, the s3 save/restore and therefore retail's 0x50 frame and 1500 bytes with
//   375 insns, and the whole prologue now matches.  Placing that assignment at the top of the
//   function instead of at the first use is 86.75 and puts `li s3,0x24` in the prologue (retail
//   sets it at the use).
//   Still open, in order of size:
//   1. THE ALIAS TRAP (+4 per cursor block = +8): each decay block ends
//      `sw Step / lw Step / sw Step / sw Offset`; ours is `sw / sw` because cse forwards the store
//      to the load.  Measured unreachable by spelling in round 536 (a second name at the address
//      does give the four instructions but is not shippable C).  Retail's load re-forms the address
//      into v0 (`lui v0,%hi` / `lw 0(v0)`) while its stores go through $at, so in RTL the store was
//      `(mem (symbol_ref))` and the load went through a pseudo holding the address - i.e. the read
//      was written through a pointer.  Not tried: `s32 *pStep = &g_BattleCursor0Step;` live across
//      the store (a pointer local makes the two MEMs unequal, which is the only shape that stops
//      the forward), but +8 would put the body 7 over, so it cannot be the whole answer.
//   2. THE DECAY BLOCK delta/abs SHAPE (+2, both blocks): retail is
//      `subu v1,a1,v1 / bgez v1,L / move v0,v1 / negu v0,v0 / L: slti v0,v0,4 / bnez` and
//      `bgtz v1,L(delay li v0,-0x24) / li v0,0x24`; ours gets delta in a1 (`subu a1,a1,v1` then
//      `move v1,a1`), negates that copy in place so reorg duplicates the `slti` into the bgez delay
//      slot, and gets the inverted polarity `blez a1,L(delay li v1,0x24) / li v1,-36`.  Round 536
//      measured `step = delta; if (step < 0) step = -step;`, the if/else and the ternary all
//      identical at the old body; the different allocation above may make them differ now.
//   3. the s2 magic (0x38E38E39) is materialised once by retail (3 insns: two `lui` from reorg plus
//      one `ori`) and twice by us; it follows the same register pressure as (1).
//   Round 633: un-parked and re-measured 86.78% / 1500 / 375 (the note is current). Four scored runs,
//   no new best - the only spelling knobs left in (2) are ties: `step = delta; if (step < 0) step = -step;`
//   and `if (delta < 0) step = -step;` both give the identical 254-line stream, so the decay block's
//   delta-in-$a1 / step-in-$v1 hand-out is a global_alloc choice, not a statement shape. New this round:
//   dividing the two shade expressions by the `range` local instead of the literal 0x24 (the realistic
//   form) is 82.30% / 1428 bytes / 357 insns - cc1 stops folding the 0x38E38E39 magic and emits a
//   different, SHORTER expansion, so the literal divisor stays. Next lead is unchanged: the alias
//   read-back of (1) is the only residual with a known +8, and it needs a pointer live across the store.
//   Proved earlier and still true: the second call of each cursor block passes shade =
//   (abs(step) << 6) / 0x24 (NOT the 0x24 - abs form of the first call); the offset table must be
//   indexed at the use (g_BattleCursorArrowOffsets[sign].indexDeltaN); g_BattleCursorArrowOffsets is two 8-byte s16 quads
//   {1,-1,2,36} / {-1,-2,1,-36} indexed by `g_BattleCursorNStep >= 0`; the function takes no
//   parameters; the six decay blocks, the 3rd/4th calls and the HUD tail are exact.





void BattleClearTextSpriteEntries(void) {
    g_BattleTextSpriteEntry1 = 0;
    g_BattleTextSpriteEntry0 = 0;
    g_BattleTextEntryCursor = 0;
}
