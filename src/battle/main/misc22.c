#include "common.h"
#include "battle/actor.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/graphics.h"
#include "system/temp_stack.h"

#define BATTLE_TWEEN_STEP_MAX 7
#define BATTLE_PART_NO_JOINT 0xFFFF
// From this mode on the region is rendered through its rows (BattleScaleImageRegion and
// BattleBlendImageRegion); the modes below it keep the pixel buffer as the image.
#define BATTLE_IMAGE_MODE_ROW_BASED 4
// Top of the interpolation level the BattleOffsetBy* helpers walk and BattleScale/BlendImageRegion
// scale by: func_80026F44 clamps the level it is handed here.
#define BATTLE_INTERPOLATE_FRAME_MAX 32

typedef struct {
    /* 0x0 */ struct _BattleMisc22Spr *pSprites;
    /* 0x4 */ s16 capacity;
    /* 0x6 */ s16 curIndex;
} BattleMisc22Unk; // Size: 0x8

typedef struct {
    /* 0x0 */ s16 vx;
    /* 0x2 */ s16 vy;
    /* 0x4 */ s16 vz;
    /* 0x6 */ s16 pad6;
} BattleMisc22SVec; // Size: 0x8

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 w;
    /* 0x6 */ s16 h;
} BattleMisc22Rect; // Size: 0x8

struct _BattleMisc22Spr {
    // NOTE: These first four blocks are sometimes used as SVECTORs, but they
    // can't be defined as such since the padding field is actually used.
    /* 0x00 */ u_short x0;
    /* 0x02 */ u_short y0;
    /* 0x04 */ u_short z0;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ u_short x1;
    /* 0x0A */ u_short y1;
    /* 0x0C */ u_short z1;
    /* 0x0E */ s16 is3D; // 0 = the triples are screen coordinates, otherwise they are projected
    /* 0x10 */ u_short x2;
    /* 0x12 */ u_short y2;
    /* 0x14 */ u_short z2;
    /* 0x16 */ s16 age; // advances by the render step; -1 = slot free
    /* 0x18 */ u_short x3;
    /* 0x1A */ u_short y3;
    /* 0x1C */ u_short z3;
    /* 0x1E */ s16 lifetime; // the slot retires once age reaches it
    /* 0x20 */ u_short red;
    /* 0x22 */ u_short green;
    /* 0x24 */ u_short blue;
    /* 0x26 */ s16 redDelta;
    /* 0x28 */ s16 greenDelta;
    /* 0x2A */ s16 blueDelta;
    /* 0x2C */ POLY_FT4 polys[2];
}; // Size: 0x7C

typedef struct _BattleMisc22Spr BattleMisc22Spr;

typedef struct {
    /* 0x0 */ s16 pixels[3];
} BattleMisc22ImageRow; // Size: 0x6

// The texture animation record the script commands of func_800AE2A4 fill in through
// func_800A3640: the region's pixel buffers, the fade mode and the angle that walks the
// blend value. Every entry allocated keeps its own copies, all pixelCount pixels wide.
typedef struct {
    /* 0x0 */ void *pSource; // the record this one was set up from; when set, the upload is left to it
    /* 0x4 */ u16 *pPixels; // the region's own pixels, uploaded back to VRAM when the record is freed
    /* 0x8 */ u16 *pStartPixels; // the colours a fade or blend starts from
    /* 0xC */ u16 *pResultPixels; // where a fade or blend writes; modes 0 and 1 upload this
    /* 0x10 */ u8 mode; // below 4 the region at pPixels is uploaded back to VRAM when freed
    /* 0x11 */ u8 unk11;
    /* 0x12 */ s16 pixelCount; // rect28.w * rect28.h: the count the pixel helpers loop over
    /* 0x14 */ u16 angle; // advanced by angleStep per step, first argument of pInterpolate
    /* 0x16 */ u16 angleStep;
    /* 0x18 */ u16 prevFrame; // the value pInterpolate last returned; the same value again skips the work
    /* 0x1A */ u16 isLoaded; // nonzero while pPixels/pStartPixels/pResultPixels are held
    /* 0x1C */ BattleMisc22ImageRow *pRows; // region rows, indexed by rect28.y + row
    /* 0x20 */ s16 divisor; // second argument of pInterpolate
    /* 0x22 */ s16 offset; // third argument of pInterpolate
    /* 0x24 */ s32 (*pInterpolate)(u16 angle, s16 divisor, s16 offset); // one of the BattleOffsetBy* helpers
    /* 0x28 */ BattleMisc22Rect rect28;
} BattleMisc22Image; // Size: 0x30

typedef struct {
    /* 0x0 */ s16 vertexIndex0; // the triangle's three vertices, indexes into g_BattleTriangleVertices
    /* 0x2 */ s16 vertexIndex1;
    /* 0x4 */ s16 vertexIndex2;
    /* 0x6 */ u8 pad6[6];
    /* 0xC */ u8 unkC;
    /* 0xD */ u8 padD;
} BattleMisc22Entry; // Size: 0xE

typedef struct {
    /* 0x00 */ s16 spriteIndex; // negative = idle record; indexes the sprite the start/end are transformed by
    /* 0x02 */ u8 project3D; // nonzero = the endpoints are projected to 3D, 0 = they are screen coordinates
    /* 0x03 */ u8 semiTrans; // second argument of BattleAllocSpriteSlot
    /* 0x04 */ void *pPool; // the battle sprite pool the caller passes
    /* 0x08 */ s32 pSlot; // the slot BattleAllocSpriteSlot handed out; 0 until the first step
    /* 0x0C */ s16 startVx; // the endpoints the interpolation walks between
    /* 0x0E */ s16 startVy;
    /* 0x10 */ s16 startVz;
    /* 0x12 */ s16 pad12;
    /* 0x14 */ s16 endVx;
    /* 0x16 */ s16 endVy;
    /* 0x18 */ s16 endVz;
    /* 0x1A */ u8 pad1A[0x42];
    /* 0x5C */ s16 slot; // which of the eight step slots this record is on
    /* 0x5E */ s16 step;
    /* 0x60 */ s16 count; // steps the interpolation runs, capped at 7
    /* 0x62 */ u16 divisor; // count the start-to-end distance is divided into per step
    /* 0x64 */ s16 startX; // start of the interpolation, 8-bit coordinate << 6
    /* 0x66 */ s16 startY;
    /* 0x68 */ s16 startZ;
    /* 0x6A */ s16 deltaX; // per-step change from start towards the end position
    /* 0x6C */ s16 deltaY;
    /* 0x6E */ s16 deltaZ;
} BattleMisc22Cmd; // Size: 0x70

extern BattleMisc22SVec *g_BattleTriangleVertices; // vertex table the battle scene sets up
extern s32 g_GfxOTDepthShift;
extern BattleMisc22Entry *g_BattleTriangles; // triangle table
extern s32 g_BattleTriangleCount;
extern s32 BattleTestPointInTriangle(void *, void *, void *, s32);
extern void BattleProjectPointOntoTriangle(void *, void *, void *, s32, s32);
extern s16 g_BattleCircleCount;
extern u16 *g_BattleCircles;
extern s32 g_BattleSceneSpriteList;
extern void ModelRenderPacket(void *pPart, void *pPacket, u_long *pOt, s32 flags);
extern void *g_BattleStageData;
extern void *g_BattlePartPrimBuffers[2];
extern void *g_BattleSpriteRenderData;
extern LineScroll g_BattleLineScrolls[];
extern s32 BattleGetActorRadius(void *pArg);
extern void func_800A9FF0(s32 arg0);
extern void HeapFreeIfNotNull(void *p);
extern void GfxLineScrollFree(LineScroll *pLineScroll);
extern void BattlePushActorOutOfCircle(void *pArg, s16 x, s16 y, s32 z);
extern void HeapFree(void *pMem);

// The battle image list's texture animation records.
typedef struct {
    /* 0x000 */ u8 unk0[0x10E];
    /* 0x10E */ u8 numImages;
    /* 0x10F */ u8 unk10F[0x9];
    /* 0x118 */ BattleMisc22Image *pImages;
} BattleMisc22ImageList;
extern BattleMisc22ImageList *g_BattleImageList;
extern s32 g_BattleActorStepIncrement;
extern void *D_800C3E48; // the stage mesh func_800A48EC draws
extern void func_800A6AE8(void);
extern void func_800A48EC();
extern void func_800A4DB8();
extern s32 GfxProjectQuadBanks(void *pBlock, SVECTOR *pFrom, SVECTOR *pTo, MATRIX *pMatrix,
                               u_long *pOt, s32 band);

s32 BattleAllocSpriteSlot(BattleMisc22Unk *pArg, s16 arg1) {
    BattleMisc22Spr *pSpr;
    s16 i;

    i = pArg->curIndex;
    if (i < pArg->capacity) {
        pSpr = &pArg->pSprites[i];
        if (pSpr->age == -1) {
            pArg->curIndex = i + 1;
            while (pArg->curIndex < pArg->capacity) {
                BattleMisc22Spr *pNext = &pArg->pSprites[pArg->curIndex];

                if (pNext->age == -1) {
                    break;
                }
                pArg->curIndex++;
            }
            SetSemiTrans(&pSpr->polys[0], arg1);
            SetSemiTrans(&pSpr->polys[1], arg1);
            return (s32)pSpr;
        }
    }
    return (s32)&pArg->pSprites[pArg->capacity];
}

s32 BattleEndSpriteSlotList(BattleMisc22Unk *pArg, BattleMisc22Spr *pEnd) {
    s32 count = ((mem_addr)pEnd - (mem_addr)pArg->pSprites) / sizeof(BattleMisc22Spr);

    if (pArg->curIndex >= count) {
        pArg->curIndex = count;
    }
    pEnd->age = -1;
    return count;
}

void BattleRenderSpriteSlots(BattleMisc22Unk *pBuffer, MATRIX *pMatrix, s32 step, u_long *pOt, s32 packet) {
    BattleMisc22Spr *pSpr;
    long otz;
    s32 i;

    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);

    pSpr = pBuffer->pSprites;
    for (i = 0; i < pBuffer->capacity; i++, pSpr++) {
        if (pSpr->age == -1) {
            continue;
        }
        if (pSpr->age >= pSpr->lifetime) {
            BattleEndSpriteSlotList(pBuffer, pSpr);
            continue;
        }

        pSpr->polys[packet].r0 = pSpr->red >> 6;
        pSpr->polys[packet].g0 = pSpr->green >> 6;
        pSpr->polys[packet].b0 = pSpr->blue >> 6;

        if (pSpr->is3D == 0) {
            setXY4(&pSpr->polys[packet], pSpr->x0, pSpr->y0, pSpr->x1, pSpr->y1, pSpr->x2, pSpr->y2,
                   pSpr->x3, pSpr->y3);
            addPrim(pOt, &pSpr->polys[packet]);
        } else {
            gte_ldv3((SVECTOR *)&pSpr->x0, (SVECTOR *)&pSpr->x1, (SVECTOR *)&pSpr->x2);
            gte_rtpt();
            gte_stsxy3((long *)&pSpr->polys[packet].x0, (long *)&pSpr->polys[packet].x1,
                       (long *)&pSpr->polys[packet].x2);
            gte_stszotz(&otz);
            otz >>= g_GfxOTDepthShift;

            gte_ldv0((SVECTOR *)&pSpr->x3);
            gte_rtps();
            gte_stsxy((long *)&pSpr->polys[packet].x3);

            addPrim(&pOt[otz], &pSpr->polys[packet]);
        }

        pSpr->age += step;
        pSpr->red -= pSpr->redDelta * step;
        pSpr->green -= pSpr->greenDelta * step;
        pSpr->blue -= pSpr->blueDelta * step;
    }
}
s32 BattleSetupPositionTween(BattleMisc22Cmd *pCmd, void *pData, s16 arg2, u8 arg3, s16 count,
                  u16 divisor, u8 a, u8 b, u8 c, u8 d, u8 e, u8 f,
                  u16 w0, u16 w1, u16 w2, u16 w3, u16 w4, u16 w5, u16 b3) {
    if (pCmd != 0) {
        pCmd->semiTrans = b3;
        pCmd->step = -1;
        pCmd->spriteIndex = arg2;
        pCmd->project3D = arg3;
        pCmd->pPool = pData;
        pCmd->startVx = w0;
        pCmd->startVy = w1;
        pCmd->startVz = w2;
        pCmd->endVx = w3;
        pCmd->endVy = w4;
        pCmd->endVz = w5;
        pCmd->slot = 0;
        if (count < BATTLE_TWEEN_STEP_MAX) {
            pCmd->count = count;
        } else {
            pCmd->count = BATTLE_TWEEN_STEP_MAX;
        }
        // the step is derived from the value the 16-bit field holds, so the store must be re-read
        *(volatile s16 *)&pCmd->startX = a * 64;
        pCmd->deltaX = (pCmd->startX - d * 64) / (s16)divisor;
        *(volatile s16 *)&pCmd->startY = b * 64;
        pCmd->deltaY = (pCmd->startY - e * 64) / (s16)divisor;
        *(volatile s16 *)&pCmd->startZ = c * 64;
        pCmd->deltaZ = (pCmd->startZ - f * 64) / (s16)divisor;
        pCmd->divisor = divisor;
        pCmd->pSlot = 0;
        return 0;
    }
}
void BattleStoreMinusOneS16(s16 *pArg) {
    *pArg = -1;
}
s16 BattleOffsetBySin(s16 angle, s16 divisor, s16 base) {
    return base + (rsin(angle) + 0x1000) / divisor;
}
s16 BattleOffsetByAngleClamped(s16 angle, s16 divisor, s16 base) {
    s16 value = base + angle / divisor;

    if (value > BATTLE_INTERPOLATE_FRAME_MAX) {
        return -1;
    }
    return value;
}
/* byte-exact under maspsx --expand-div; the Default preset does not pass it, so
   the div-by-zero trap sequence is missing from our object (99.41% otherwise).
s16 BattleOffsetByAngleClamped(s16 angle, s16 divisor, s16 base) {
    s16 result = base + angle / divisor;

    if (result >= 0x21) {
        return -1;
    }
    return result;
}
*/
s16 BattleOffsetByNegatedAngle(s16 angle, s16 divisor, s16 base) {
    return base - angle / divisor;
}
s16 BattleCountdownOffsetByAngle(s16 angle, s16 divisor, s16 base) {
    s16 value = BATTLE_INTERPOLATE_FRAME_MAX - angle / divisor;

    if (value < base) {
        value = base;
    }
    return value;
}
extern void *HeapAlloc(u_int allocSize, u_int allocFlags);
extern void HeapChangeCurrentUser(u_int userTag, char **pContentTypes);

// best 90.22% (2116 bytes / 529 insns; retail 2136 = 0x858 / 534). Body inherited from the lib_gear/main/main func_801E0A00 sibling park and structurally retail-exact: same call set/order, same 10 callee-saved registers (mask 0xc0ff0000 both sides), case-1 fill blocks as 'row * w + col' with a mult and case-2 blocks with a running pixel accumulator incremented in the outer back-edge slot, one mult-by-0x55555556 per row for the '% 3' colour pick. ROUND 618 FIND (89.33 -> 90.22, 525 -> 529 insns): the narrow mode copy must be DECLARED FIRST AND INITIALISED FROM THE PARAMETER ('u16 modeSel = mode;' first declaration, 'pArg->mode = modeSel;', the later 'modeSel = mode;' DELETED) or it stays in s4 and its stack home disappears; written that way it gets retail's 'sh s4,0x20(sp)' home re-read at both uses. ROUND 665 FIND (new, measured 89.65% / 2176 bytes / 544 insns): the missing WIDE homes and the clamp shape ARE reachable - retail's clamps are 'lw home / nop / sll 16 / bnez / ori sX,0x100' (a 16-BIT-TRUNCATING test of the 32-bit parameter) and writing them as 'if ((s16)width == 0)' / 'if ((s16)height == 0)' reproduces that shape exactly (5 insns each here, retail 6) AND creates retail's width/height word homes; 'if ((u16)width == 0)' does not, because the zero-extending form is CSE'd into the narrow copy and measures byte-identical to 'w == 0' (round 633), while the sign-extending form is a distinct RTL node. The cost is the rest of the match: that same cast makes cc1 2.6.0 WIDEN the narrow copies, so they load as 'lw home' + 'move s3,t6' instead of retail's single 'lhu s3,home' (10 extra insns). The identical 'word home + lhu register copy' pattern recurs on 'mask = effects' (retail 'lhu s5,0x28(sp)', ours 'lw home' + 'move s5'), so effects/width/height are ONE rule: this cc1 widens a u16 pseudo whose initialiser is a 32-bit parameter that itself survives in a home, retail kept HImode. Nothing tried flips it (see list). Preset screens on the 90.22 body: unit 2.6.0 -O2 89.33/90.22, gcc-2.7.2 85.62, 2.7.2-cdk 82.53, 2.6.0 -G0 identical to unit, -O1 64.52, -O3 compile-fails - the unit preset is right. Also measured dead: 'u16'/'s16'-cast zero tests byte-identical to 'w == 0'; the WIDE word test 'if (width == 0) w = 0x100;' 89.82 / 2168 / 542 (homes yes, same widening). STOP RULE reached. No .rodata/data in this stub; convertible.
// ROUND 686 REMEASURE: the stored 90.22% is the live body exactly (2116 bytes / 529 insns
// against retail 2136 = 0x858 / 534); 385 differing rows, all register names and frame
// offsets cascading from one cause below.
// ROUND 686 CAUSE OF BOTH THE 24-BYTE FRAME GAP AND THE 5 MISSING INSNS: retail has THREE
// extra word spill slots this body has none of - width 0x78, height 0x80 (it re-reads
// width at 0x78 for the clamp: 'lw 0x78(sp) / nop / sll 16 / bnez') and pRows 0x30 (reloaded
// at 0x30 inside BOTH copy loops). The EIGHT u16 arg homes retail has at 0x38..0x70, stride
// 0x8 (assign_stack_temp slots) are reproduced here at 0x28..0x60, so the spill machinery is
// the same; the difference is that this body reads width/height/pRows IN PLACE from the
// incoming arg area ('lhu s3,292(sp)' = entry+0x34, frame 240 = 0xF0 against retail 264 =
// 0x108) instead of promoting them to registers and spilling them. So retail ran at higher
// register pressure: the remaining handle is pressure, not the clamp spelling (round 665
// already bought the clamp shape with the s16 cast and paid 15 insns of widened copies).
// ROUND 686 OBSERVATION, not chased (the prologue shortfall blocks a match anyway): retail's
// case-0/1 arm keeps the case-2 fill colour in $a0 with the fill counter in $a3 ('or
// a0,v1,v0'); this body keeps colour in $s1 and the counter in $a0, and the same 'colour'
// local also serves the case-4/5 arm where retail does use $s1.
// ROUND 715 RE-MEASURE: un-parked and re-scored UNCHANGED at 90.22% / 2116 bytes / 529 insns
// against retail 2136 / 534, frame 0xF0 against 0x108, so the number above is live. Read the
// retail prologue instruction by instruction: the whole 5-instruction / 24-byte gap IS the
// three word homes (width 0x78, height 0x80, pRows 0x30 = 2 'lw'+'sw' pairs each, 6 insns, one
// of ours spent elsewhere), and each exists only because cc1 2.6.0 promoted that incoming parm
// to a SImode pseudo and then spilt it. levers.md's e-a-narrow-copy-of-a-wide-parameter entry
// names this function and the same split: the wide read that promotes them costs the 15-32
// widened narrow copies (2168 / 542 measured again), so the spill and the 'lhu home' identity
// are not reachable together from source. Nothing new measured; parked by the STOP RULE.
// ROUND 736 RE-MEASURE: un-parked and re-scored UNCHANGED at 90.22% / 2116 bytes / 529 insns
// against retail 2136 = 0x858 / 534, frame 0xF0 against 0x108. The stored note is live.
// ROUND 736 NEW READING OF RETAIL'S PROLOGUE (instruction by instruction, the whole 0x108
// frame): retail makes FOUR word copies of stack parameters into its OWN frame before the first
// jal - sw width 0x78 / sw height 0x80 / sw pRows 0x30 / sw pInterpolate 0x88, each preceded by an
// lw of the caller's slot (0x13C, 0x140, 0x118, 0x150), plus the register-param spills
// (sw a3 0x28 = effects, sw a1 0x18 = pSource, sh s4 0x20 = mode) and the eight narrow u16 arg
// homes at 0x38..0x70, and it re-reads pRows from 0x30 TWICE
// inside the two copy loops (0x3B70, 0x3D1C) and width/height wide for the clamps (0x378C,
// 0x37A4). This cc1 keeps those four SImode stack params as MEM references to the CALLER's slot
// (ours: lhu s3,0x124(sp) in place, frame 0x18 smaller = exactly the three missing word slots),
// so the gap IS assign_parms promoting four SImode MEM params to pseudos, i.e. pressure, as the
// levers.md entries already concluded (round 544's cc1_probe found no source spelling promotes
// them; round 665's (s16)width clamp buys the homes and pays 15 widened narrow copies).
// Nothing new measured this round; no untried spelling has a mechanism left, so parked again.
// ROUND 772 REMEASURE: un-parked and re-scored UNCHANGED at 90.22% / 2116 bytes / 529 insns against
// retail 2136 = 0x858 / 534, frame 0xF0 against 0x108, so the stored note is live. Checked levers.md for the
// residual: a-frame-gap-made-of-word-slots-is-retail-promoting-and-spilling-a-32-bit-parameter names this
// function and already closes this reading (retail's 0x78 width / 0x80 height / 0x30 pRows word homes are
// SImode stack parms assign_parms promoted and then spilled under pressure, and this body reads them in
// place from the caller's arg area), and e-a-truncating-wide-test-reaches-the-home-but-widens-the-narrow-copy
// records the one spelling that buys them (89.82 wide test / 89.65 with the (s16) cast, both below 90.22) and
// its price (every narrow copy widens to lw home + move, where retail has one lhu home). Body is honest C -
// every 'colour' arm and both pixel accumulators are initialised on their path - so no UB is holding the
// number up. Parked by the STOP RULE, no untried spelling left with a mechanism.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc22", func_800A3640);
#else
BattleMisc22Image *func_800A3640(BattleMisc22Image *pArg, void *pSource, s32 mode, s32 effects,
                                 BattleMisc22ImageRow *pRows, u16 areaX0, u16 areaY0, u16 red0,
                                 u16 areaX1, u16 areaY1, u16 red1, u16 rectX, u16 rectY,
                                 s32 width, s32 height, s16 angleStep, s16 divisor, s16 offset,
                                 s32 (*pInterpolate)(u16 angle, s16 divisor, s16 offset)) {
    RECT rect;
    u16 modeSel = mode;
    u16 w = width;
    u16 h = height;
    u16 mask;
    u16 colour;
    int half;
    int row;
    int col;
    int pixel;
    int pixelB;
    int i;

    if (pArg->isLoaded != 0) {
        return NULL;
    }

    HeapChangeCurrentUser(4, 0);

    pArg->isLoaded = 1;
    pArg->unk11 = 0;
    pArg->mode = modeSel;
    pArg->pSource = pSource;
    pArg->angle = 0;
    pArg->prevFrame = 0xFFFF;
    pArg->angleStep = angleStep;
    pArg->divisor = divisor;
    pArg->offset = offset;
    pArg->pInterpolate = pInterpolate;
    pArg->pRows = pRows;

    mask = effects;
    if ((mode & 1) == 0) {
        mask &= 0xFD0F;
    }
    if (mode & 4) {
        mask &= 0xFEFF;
    }
    if (w == 0) {
        w = 0x100;
    }
    if (h == 0) {
        h = 0x100;
    }

    switch (modeSel) {
    case 0:
    case 1:
        half = ((s16)w + 1) / 2;
        w = half * 2;
        pArg->rect28.x = rectX;
        pArg->rect28.y = rectY;
        pArg->rect28.w = w;
        pArg->rect28.h = h;
        pArg->pixelCount = w * h;
        if (mask & 0x100) {
            pArg->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
        }
        if (mask & 0x200) {
            pArg->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
        }
        if (mask & 0x400) {
            pArg->pPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
        }
        switch (mask & 0xF) {
        case 1:
            rect.x = areaX0;
            rect.y = areaY0;
            rect.w = w;
            rect.h = h;
            StoreImage(&rect, (u_long *)pArg->pPixels);
            DrawSync(0);
            break;
        case 2:
            colour = (((red0 & 0x3F) << 10) + ((areaY0 & 0x1F) << 5)) | (areaX0 & 0x1F);
            for (i = 0; i < (s16)w * (s16)h; i++) {
                pArg->pPixels[i] = colour;
            }
            break;
        }
        switch ((mask >> 4) & 0xF) {
        case 1:
            rect.x = areaX1;
            rect.y = areaY1;
            rect.w = w;
            rect.h = h;
            StoreImage(&rect, (u_long *)pArg->pStartPixels);
            DrawSync(0);
            break;
        case 2:
            colour = (((red1 & 0x3F) << 10) + ((areaY1 & 0x1F) << 5)) | (areaX1 & 0x1F);
            for (i = 0; i < (s16)w * (s16)h; i++) {
                pArg->pStartPixels[i] = colour;
            }
            break;
        }
        break;
    case 4:
    case 5:
        pArg->rect28.x = rectX;
        pArg->rect28.y = rectY;
        pArg->rect28.w = w;
        pArg->rect28.h = h;
        pArg->pixelCount = w * h;
        if (mask & 0x100) {
            pArg->pResultPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
        }
        if (mask & 0x200) {
            pArg->pStartPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
        }
        if (mask & 0x400) {
            pArg->pPixels = HeapAlloc((s16)w * (s16)h * 2, 0);
        }
        switch (mask & 0xF) {
        case 1:
            for (row = 0; row < (s16)h; row++) {
                for (col = 0; col < (s16)w; col++) {
                    pArg->pPixels[row * (s16)w + col] =
                        pRows[(s16)areaY0 + row].pixels[(s16)areaX0 + col];
                }
            }
            break;
        case 2:
            pixel = 0;
            for (row = 0; row < (s16)h; row++) {
                for (col = 0; col < (s16)w; col++) {
                    switch (((s16)rectY + row) % 3) {
                    case 0:
                        colour = areaX0;
                        break;
                    case 1:
                        colour = areaY0;
                        break;
                    case 2:
                        colour = red0;
                        break;
                    }
                    pArg->pPixels[pixel + col] = colour;
                }
                pixel += (s16)w;
            }
            break;
        }
        switch ((mask >> 4) & 0xF) {
        case 1:
            for (row = 0; row < (s16)h; row++) {
                for (col = 0; col < (s16)w; col++) {
                    pArg->pStartPixels[row * (s16)w + col] =
                        pRows[(s16)areaY1 + row].pixels[(s16)areaX1 + col];
                }
            }
            break;
        case 2:
            pixelB = 0;
            for (row = 0; row < (s16)h; row++) {
                for (col = 0; col < (s16)w; col++) {
                    switch (((s16)rectY + row) % 3) {
                    case 0:
                        colour = areaX1;
                        break;
                    case 1:
                        colour = areaY1;
                        break;
                    case 2:
                        colour = red1;
                        break;
                    }
                    pArg->pStartPixels[pixelB + col] = colour;
                }
                pixelB += (s16)w;
            }
            break;
        }
        break;
    }
    return pArg;
}
#endif








extern void func_80026F44(s32 count, s32 level, u16 *pDst, u16 *pSrc);
extern u32 func_80026FE8(s32 count, s32 level, u16 *pDst, u16 *pSrc, u16 *pSrc2);

// best 92.69% (1028 bytes = retail's exact size, 257 insns, 62 differing rows).
// ROUND 666 PERMUTER (base 1337 -> 1317, one 3-minute run from this body) found ONE
// edit worth 4 rows and it is kept in the body: loop B's source index written
// `+ 3 * (srcRect.y + y) - -(srcRect.x + x)` instead of `+ (srcRect.x + x)`. It is
// the same value; it must flip an `addu` operand order. Any edit that makes
// loop B's chain match must be proved against the ORIGINAL .s operand order before
// porting, per the permuter rule.
// ROUND 666 FOUND THE SIZE: the parked body is the WRAPPING form
// (`if (frame != pArg->prevFrame) { <all work plus the two pSource exits> }
// return (s16)level;`) with ONE return at the tail. Two identical
// `return (s16)level;` statements - one closing the if-body, one after it - make
// gcc emit a SECOND exit block, and that is what cost the 4 bytes and 259/1040:
// deleting the inner one is 1040/260 -> 1028/257 and 91.64 -> 92.61. The wrapping
// form is also the only shape with retail's branch POLARITY (`beq s1,v0` to an
// exit block; the early-return form emits `bne <body> / li v0,0x1 / j / move
// v0,s1`, 91.62 / 1036 / 259).
// The equal path is now free of both the `j` and the `move v0,s1`: with the tail
// return spelled `(s16)level` gcc does NOT fold it onto the compared `frame` (that
// fold, lever i-equal-field-return-cannot, only happens when the equal path has a
// return of its own), it branches into the shared `sll v0,s2,16 / sra v0,v0,16`
// block instead - retail branches straight to the epilogue (v0 already holds
// prevFrame). That is a branch TARGET difference, 0x3e0 vs 0x3e8, and costs no
// instructions; the leftover rows around it are reorg placement (`li v0,0x1` in
// the beq's delay slot where retail has a `nop` and the `li` one row later).
// WHAT IS STILL OPEN (66 rows, three clusters, all allocator/reorg, none size):
// 1. entry `sll v0,v0,0x10` vs retail `sll v0,s2,0x10` - copy propagation of the
//    just-returned callback result; this one DOES differ in encoding, so it has to
//    go for a byte match (the old note called it harmless, it is not).
// 2. the equal-path branch target above.
// 3. the two copy loops: retail hands the invariants out as t1=pSource,
//    t2=pArg->pResultPixels, t3=pSource->pPixels and materialises `sll a2,a3,1`
//    (the dst row offset) in the loop head; this body gets a1 for pResultPixels
//    and t2 for pPixels, which drags `mflo a2`->a0, the two address chains and
//    loop B's expression order with it. u32 vs s32 dstAddr/srcAddr: measured, no
//    change (91.64 / 1040 / 260 at the time).
// Measured dead on the u16-level body (earlier rounds):
// - `return pArg->prevFrame;` at the equal path (261 / 1044, worse): cse does not
//   merge the two loads across the branch, so it prints a second `lhu v0,24(s0)`.
// - ROUND 657: dropping the `prevFrame` local entirely and writing the check as
//   `if (frame == pArg->prevFrame) return pArg->prevFrame;` is BYTE-IDENTICAL to
//   the local form (91.62 / 1036 / 259, same 129 differing lines) - cse's
//   record_jump_equiv folds the returned field onto the compared `frame`, so the
//   equal arm is `j <epilogue> / move v0,s1` and the raw `lhu v0,24(s0)` is not
//   what gets handed back. The parked body keeps this shorter spelling.
// - the wrapping form with a `return pArg->prevFrame;` block after the if
//   (`if (frame != prevFrame) { <all work> return (s16)level; } return
//   prevFrame;`) is 1040 / 260 / 91.64: that block sits after the truncating exit
//   and needs a `j` over it, which is exactly the 4 bytes / 2 insns the single
//   shared tail above recovers. Same for spelling the tail `return (s16)level;`
//   twice (byte-identical to the prevFrame form).
// - the EARLY-return form (`if (frame == pArg->prevFrame) return pArg->prevFrame;`
//   then the body) is 1036 / 259 / 91.62 and keeps the record_jump_equiv fold.
// - s32 level is 90.65 -> ROUND 647: `u16 level` instead of `s32 level` is worth
//   +1% on every shape, because with an s32 level every use of it truncates and
//   cse collapses it onto the HImode view, which costs a `move v1,s2` for the
//   0x18 store; with u16 level the store is retail's bare `sh s2,0x18(s0)`.
// Facts that still hold (measured in earlier rounds): the callback returns
// something wider than s16, so `level` (wide) and `frame` (s16) are two
// variables; loop B's source address needs the embedded assignment
// `*(pSrcRow = pRows + 3 * (srcY + y) + (srcX + x))`; case 1 needs the
// pixelCount in its own s16 local; pDstBase/pSrcBase must be locals assigned
// before the mode test; the u32-cast loop spelling carries retail's index-first
// `addu` operand order where the realistic typed loops emit the base first
// (89.29 at the same size). Presets for the residual: gcc 2.7.2-cdk 86.68,
// plain 2.7.2 cannot compile this unit's C. The lib_gear twin func_801E1258 is
// the same function (parked 93.34% there with the s16-return spelling, whose
// 93.34 body is 90.28 here).
// ROUND 688 (lane): re-measured 92.69% / 1028 bytes / 257 insns = retail's exact
// size, 62 differing rows. Three clusters, all allocator:
// 1. entry `sll v0,s2,0x10` where ours reads v0 (copy propagation of the
//    just-returned callback value);
// 2. the equal-path branch TARGET 0x3e8 vs 0x3e0 (no instruction difference);
// 3. the two copy loops' register map.
// MEASURED THIS ROUND:
// (a) `frame` declared before `level` plus an explicit `(s16)level` cast is
//     BYTE-IDENTICAL to the base body (92.69 / 62 rows), so cluster 1 is not a
//     declaration-or-cast question.
// (b) loop B written realistically as `pArg->pRows[srcRect.y + y].pixels[srcRect.x + x]`
//     is BYTE-IDENTICAL to the old `*(pSrcRow = pRows + 3*(srcY+y) - -(srcX+x))`
//     chain; kept, and the now-unused pSrcRow local removed.
// (c) loop A written the same realistic way (`pDstBase[..] = pSrcBase[..]`) is
//     1016 bytes / 254 insns, three instructions SHORT: gcc folds x*2 and the row
//     scales of the two chains, so the per-index u32 chain (this body) is what emits
//     retail's 24-instruction loop. Do not retry the subscript form for loop A.
// (d) cc1 -O2 -G8 -da -dl -dg on this body reads the tie: pArg `71 in 16` (s0),
//     frame `100 in 17` (s1), level `75 in 18` (s2), pSource `73 in 9` (t1) - the
//     callee-saved set already IS retail's - and only the three loop registers
//     differ: pPixels `81 in 10` (t2) and pResultPixels `82 in 5` (a1) against
//     retail's t3 / t2, with x*2 in v0 against retail's a1. refs/live: 82 =
//     2*4/35 = 0.229 ranks ABOVE 81 = 2*7/78 = 0.179, so pResultPixels takes a
//     caller-saved register and the chain pseudos absorb whatever is left (t3 is
//     never used). Closing it needs either rank to move, and retail's own stream
//     (one load in the then-block preheader, x*2 materialised once) pins both, so
//     the park is allocator-closed rather than a missing spelling.
// Still true from round 666: the wrapping form with ONE tail `return (s16)level;`
// is what makes the size (a second return costs 4 bytes / 2 insns), `u16 level`
// (not s32) is worth +1%, and loop B's source address keeps its own chain so the
// load stays in the inner loop.
// LANE b22: re-un-parked and re-measured at exactly round 688's numbers (92.69% /
// 1028 bytes / 257 insns = retail's size, 62 differing rows). Four more bodies, all
// BYTE-IDENTICAL to the park (so none of them is a lead):
// - `do { <inner body> } while (0);` around loop A's five statements;
// - an empty `do { } while (0);` between loop A's address chain and its store;
// - `frame = (level = pArg->pInterpolate(...));` as one statement, which is the
//   other plausible spelling of the two-variable truncation (the residual
//   `sll v0,v0,0x10` against retail's `sll v0,s2,0x10` is copy propagation of the
//   just-returned call value and is not reachable through the assignment form);
// - gcc 2.7.2-cdk re-screened: 83.59 (was 86.68 on an older body), so the residual
//   is not a preset question either.
// The barrier lever (do-while re-ranks a caller-saved block) is neutral here: loop
// A's rect fields and both base pointers are single-block locals already, so the
// block boundary has nothing to re-rank. Parking as allocator-closed.
// ROUND 744: the two-variable split is NOT needed - a SINGLE `s16 frame` assigned
// the callback's s32 return (`frame = pArg->pInterpolate(...)`, `pArg->prevFrame =
// frame;`, every return `return frame;`) is BYTE-IDENTICAL to the u16-level body
// (92.69 / 1028 / 257 / 62 rows), including retail's `sh s2,0x18(s0)` store, so the
// wide value has no source reality either; the parked body below is that simpler
// form. Cluster 1 is consequently not a variable-identity question at all: the
// `sll` reads the just-returned `$v0` under every spelling (single s16 frame,
// two-variable, cast, assignment-expression).
// Also measured this round on loop A (neither is a lead): pointer-chain spelling
// (`pDst = pDstBase + (dstRect.y + y) * pSource->rect28.w + dstRect.x + x;` with a
// `*pDst = *pSrc;` store) is 92.58 / 1028 / 62 rows, same size, worse; and naming
// the two row products first (`dstRow = (dstRect.y + y) * pSource->rect28.w * 2;`
// before the base chains, address = `dstRow + dstAddr`) is BYTE-IDENTICAL to the
// park - the row mults are tree temporaries, so their statement position is free.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc22", func_800A3E98);
#else
s32 func_800A3E98(BattleMisc22Image *pArg, s32 arg1) {
    BattleMisc22Image *pSource;
    BattleMisc22Rect srcRect;
    BattleMisc22Rect dstRect;
    s16 frame;
    s16 pixelCount;
    s32 y;
    s32 x;
    u32 dstAddr;
    u32 srcAddr;
    u16 *pDstBase;
    u16 *pSrcBase;

    if (pArg->isLoaded == 0) {
        return -1;
    }

    pArg->angle += pArg->angleStep * (arg1 + 1);
    frame = pArg->pInterpolate(pArg->angle, pArg->divisor, pArg->offset);
    if (frame < 0) {
        BattleFreeImageEntry(pArg);
        return frame;
    }

    if (frame != pArg->prevFrame) {
        pArg->prevFrame = frame;

        switch (pArg->mode) {
        case 0:
            func_80026F44(pArg->pixelCount, frame, pArg->pResultPixels, pArg->pPixels);
            if (pArg->pSource == 0) {
                LoadImage(&pArg->rect28, pArg->pResultPixels);
            }
            break;
        case 1:
            pixelCount = pArg->pixelCount;
            func_80026FE8(pixelCount, frame, pArg->pResultPixels, pArg->pStartPixels, pArg->pPixels);
            if (pArg->pSource == 0) {
                LoadImage(&pArg->rect28, pArg->pResultPixels);
            }
            break;
        case 4:
            BattleScaleImageRegion(pArg, frame);
            break;
        case 5:
            BattleBlendImageRegion(pArg, frame);
            break;
        }

        pSource = pArg->pSource;
        if (pSource == 0) {
            return frame;
        }
        if (pSource->isLoaded == 0) {
            return frame;
        }

        // Clip the copy to the overlap of the two regions
        if (pSource->rect28.x < pArg->rect28.x) {
            dstRect.x = pArg->rect28.x - pSource->rect28.x;
            srcRect.x = 0;
            dstRect.w = pSource->rect28.x + pSource->rect28.w - pArg->rect28.x;
        } else {
            dstRect.x = 0;
            srcRect.x = pSource->rect28.x - pArg->rect28.x;
            dstRect.w = pArg->rect28.x + pArg->rect28.w - pSource->rect28.x;
        }
        if (pSource->rect28.y < pArg->rect28.y) {
            dstRect.y = pArg->rect28.y - pSource->rect28.y;
            srcRect.y = 0;
            dstRect.h = pSource->rect28.y + pSource->rect28.h - pArg->rect28.y;
        } else {
            dstRect.y = 0;
            srcRect.y = pSource->rect28.y - pArg->rect28.y;
            dstRect.h = pArg->rect28.y + pArg->rect28.h - pSource->rect28.y;
        }

        if (dstRect.w > 0 && dstRect.h > 0) {
            pSource->unk11 = 1;
            pDstBase = pSource->pPixels;
            if (pSource->mode < 4) {
                pSrcBase = pArg->pResultPixels;
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        dstAddr = dstRect.x * 2 + (u32)pDstBase;
                        srcAddr = srcRect.x * 2 + (u32)pSrcBase;
                        dstAddr = x * 2 + dstAddr;
                        srcAddr = x * 2 + srcAddr;
                        *(u16 *)((dstRect.y + y) * pSource->rect28.w * 2 + dstAddr) =
                            *(u16 *)((srcRect.y + y) * pArg->rect28.w * 2 + srcAddr);
                    }
                }
            } else {
                for (y = 0; y < dstRect.h; y++) {
                    for (x = 0; x < dstRect.w; x++) {
                        dstAddr = dstRect.x;
                        dstAddr = dstAddr * 2 + (u32)pDstBase;
                        dstAddr = x * 2 + dstAddr;
                        *(u16 *)((dstRect.y + y) * pSource->rect28.w * 2 + dstAddr) =
                            pArg->pRows[srcRect.y + y].pixels[srcRect.x + x];
                    }
                }
            }
        }
    }
    return frame;
}
#endif










void BattleFreeImageEntry(BattleMisc22Image *pArg) {
    if (pArg->isLoaded != 0) {
        if (pArg->pPixels != 0) {
            if (pArg->mode < BATTLE_IMAGE_MODE_ROW_BASED) {
                LoadImage(&pArg->rect28, pArg->pPixels);
            }
            HeapFree(pArg->pPixels);
            pArg->pPixels = 0;
        }
        if (pArg->pStartPixels != 0) {
            HeapFree(pArg->pStartPixels);
            pArg->pStartPixels = 0;
        }
        if (pArg->pResultPixels != 0) {
            HeapFree(pArg->pResultPixels);
            pArg->pResultPixels = 0;
        }
        pArg->isLoaded = 0;
    }
}
void BattleScaleImageRegion(BattleMisc22Image *pArg, s16 scale) {
    s32 i;
    s32 j;
    u16 *pSrc = pArg->pPixels;

    for (i = 0; i < pArg->rect28.h; i++) {
        for (j = 0; j < pArg->rect28.w; j++) {
            s16 *pRow = pArg->pRows[pArg->rect28.y + i].pixels;

            pRow[pArg->rect28.x + j] = *pSrc * scale / BATTLE_INTERPOLATE_FRAME_MAX;
            pSrc++;
        }
    }
}
void BattleBlendImageRegion(BattleMisc22Image *pArg, s16 scale) {
    s32 i;
    s32 j;
    u16 *pSrc1 = pArg->pPixels;
    u16 *pSrc2 = pArg->pStartPixels;

    for (i = 0; i < pArg->rect28.h; i++) {
        for (j = 0; j < pArg->rect28.w; j++) {
            s16 *pRow = pArg->pRows[pArg->rect28.y + i].pixels;

            pRow[pArg->rect28.x + j] = *pSrc2 + (*pSrc1 - *pSrc2) * scale / BATTLE_INTERPOLATE_FRAME_MAX;
            pSrc1++;
            pSrc2++;
        }
    }
}
// One entry per part the battle scene lays out: the position the part ends up at
// (x/y/z, written by this function) and, for the parts that are driven by an
// actor's joint, the actor to follow plus the source position to transform.
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u16 z;
    /* 0x06 */ s16 inUse; // zero = the part is not laid out from a joint this frame
    /* 0x08 */ SVECTOR sourcePos;
    /* 0x10 */ s16 actorIndex;
    /* 0x12 */ s16 jointIndex;
} BattleMisc22PartSlot; // Size: 0x14

extern BattleMisc22PartSlot g_BattlePartSlots[];
extern u8 D_800D3330[];

void BattleTransformPartPositions(BattleActor **pArg) {
    u16 *pZ;
    u16 *pY;
    u16 *pX;
    void *pMatrix;
    s32 k;

    pMatrix = PSX_SCRATCH;
    pZ = &g_BattlePartSlots[0].z;
    pY = pZ - 1;
    pX = pZ - 2;
    k = 0;
    do {
        if (g_BattlePartSlots[k].inUse != 0) {
            s16 index = g_BattlePartSlots[k].actorIndex;
            BattleActor *pActor;

            if (index >= 0 && (pActor = pArg[index]) != 0) {
                BattleSprite *pSprites = pActor->pSprites;
                BattleSprite *pJoint = &pSprites[g_BattlePartSlots[k].jointIndex + 1];
                s32 vec[4];

                CompMatrix(&pSprites->localTransform, &pJoint->globalTransform, pMatrix);
                SetRotMatrix(pMatrix);
                SetTransMatrix(pMatrix);
                gte_ldv0(&g_BattlePartSlots[k].sourcePos);
                gte_mvmva(1, 0, 0, 0, 0);
                gte_stlvnl(vec);
                *pX = *(u16 *)&vec[0];
                *pY = *(u16 *)&vec[1];
                *pZ = *(u16 *)&vec[2];
            } else {
                *pX = g_BattlePartSlots[k].sourcePos.vx;
                *pY = g_BattlePartSlots[k].sourcePos.vy;
                *pZ = g_BattlePartSlots[k].sourcePos.vz;
            }
        }
        pZ += 10;
        pY += 10;
        pX += 10;
        k++;
    } while ((s32)pZ < (s32)D_800D3330);
}
// Draws the battle scene: advances the texture animations, rebuilds the colour
// tint on the scratchpad stack, then draws the stage parts and ground layers.
void func_800A4654(MATRIX *pMatrix, MATRIX *pLight, s32 arg2, u_long *pOt, s32 packetIndex,
                   SVECTOR *pFrom, SVECTOR *pTo, s32 otIndex) {
    BattleMisc22ImageList *pList;
    BattleMisc22Image *pImage;
    s32 i;

    if (pLight != NULL) {
        SetLightMatrix(pLight);
    }
    pList = g_BattleImageList;
    pImage = pList->pImages;
    for (i = 0; i < g_BattleImageList->numImages; i++, pImage++) {
        func_800A3E98(pImage, g_BattleActorStepIncrement);
    }
    SetTempStack(SCRATCH_STACK_TOP);
    func_800A6AE8();
    ResetTempStack();
    for (i = 0; i < 2; i++) {
        GfxLineScrollUpdate(&g_BattleLineScrolls[i]);
    }
    if (g_BattleSceneSpriteList != 0) {
        func_800A48EC(D_800C3E48, g_BattleSceneSpriteList, pMatrix,
                      pLight, arg2, pOt, packetIndex, otIndex);
    }
    for (i = 0; i < 2; i++) {
        GfxProjectQuadBanks(g_BattlePartPrimBuffers[i], pFrom, pTo, pMatrix, pOt + otIndex - 1,
                            packetIndex);
    }
    func_800A4DB8(g_BattleSpriteRenderData, pFrom, pTo, pMatrix, pOt + otIndex - 1, packetIndex);
}
void BattleFreeSceneResources(void) {
    s32 i;

    func_800A9FF0(31); // the g_BattleActors slot it frees
    g_BattleSceneSpriteList = 0;
    i = 0;
    if (g_BattleStageData != 0) {
        HeapFree(g_BattleStageData);
    }
    g_BattleStageData = 0;
    for (; i < 2;) {
        if (g_BattlePartPrimBuffers[i] != 0) {
            HeapFreeIfNotNull(g_BattlePartPrimBuffers[i]);
        }
        g_BattlePartPrimBuffers[i++] = 0;
    }
    i = 0;
    if (g_BattleSpriteRenderData != 0) {
        HeapFree(g_BattleSpriteRenderData);
    }
    g_BattleSpriteRenderData = 0;
    for (; i < 2; i++) {
        GfxLineScrollFree(&g_BattleLineScrolls[i]);
    }
}
typedef struct {
    /* 0x00 */ u8 unk00[0x7];
    /* 0x07 */ u8 isVisible; // nonzero = the part is drawn
    /* 0x08 */ u16 jointIndex; // indexes the mesh's pParts; 0xFFFF = no part
    /* 0x0A */ u16 count;
    /* 0x0C */ MATRIX localTransform;
    /* 0x2C */ MATRIX globalTransform;
    /* 0x4C */ u8 unk4C[0x6];
    /* 0x52 */ u16 state; // selects how the part is drawn and which packet path it takes
    /* 0x54 */ s16 rot[3];
    /* 0x5A */ u16 pad5A;
    /* 0x5C */ s32 pos[3];
    /* 0x68 */ void *packets[5]; // one render packet per packetIndex
} BattleMisc22Sprite; // Size: 0x7C

typedef struct {
    /* 0x0 */ void **pParts;
    /* 0x4 */ u32 count;
} BattleMisc22Mesh; // Size: 0x8

void func_800A48EC(BattleMisc22Mesh *pMesh, BattleMisc22Sprite *pSkeleton, MATRIX *pMatrix,
                   s32 arg3, s32 arg4, u_long *pOt, s32 packetIndex, s32 otIndex) {
    MATRIX *pMat = (MATRIX *)((u8 *)PSX_SCRATCH + 0x40);
    s32 oldShift;
    u_int numChildren;
    u_int i;
    s32 flags;
    u_int stateMinusOne;

    oldShift = g_GfxOTDepthShift;
    numChildren = pSkeleton->count - 1;
    pSkeleton++;
    for (i = 0; i < numChildren; i++, pSkeleton++) {
        if (pSkeleton->jointIndex != BATTLE_PART_NO_JOINT && pSkeleton->isVisible != 0) {
            CompMatrix(pMatrix, &pSkeleton->globalTransform, pMat);
            // state - 1 modulo 2^16, so states 0 and 1 both land below 2
            stateMinusOne = pSkeleton->state + 0xFFFF;
            if ((u16)stateMinusOne < 2) {
                pMat->m[0][0] = 0x1000;
                pMat->m[0][2] = 0;
                pMat->m[1][0] = 0;
                pMat->m[1][2] = 0;
                pMat->m[2][0] = 0;
                pMat->m[2][2] = 0x1000;
                if ((s16)pSkeleton->state == 1) {
                    pMat->m[0][1] = pMatrix->m[0][1];
                    pMat->m[1][1] = pMatrix->m[1][1];
                    pMat->m[2][1] = pMatrix->m[2][1];
                } else {
                    pMat->m[0][1] = 0;
                    pMat->m[1][1] = 0x1000;
                    pMat->m[2][1] = 0;
                }
            }
            SetRotMatrix(pMat);
            SetTransMatrix(pMat);
            switch ((s16)pSkeleton->state) {
            case 4:
                flags = 2;
                break;
            case 5:
                flags = 3;
                break;
            case 6:
                flags = 4;
                break;
            case 7:
                flags = 5;
                break;
            default:
                flags = 0;
                break;
            }
            if ((s16)pSkeleton->state == 0) {
                void *pPart = pMesh->pParts[pSkeleton->jointIndex];

                g_GfxOTDepthShift = 0x10;
                ModelRenderPacket(pPart, pSkeleton->packets[packetIndex], pOt + otIndex - 1,
                                  flags);
            } else {
                g_GfxOTDepthShift = oldShift;
                ModelRenderPacket(pMesh->pParts[pSkeleton->jointIndex],
                                  pSkeleton->packets[packetIndex], pOt, flags);
            }
        }
    }
    g_GfxOTDepthShift = oldShift;
}
s32 BattlePushTargetOutOfCircles(u16 *pPos, s16 *pTarget) {
    s32 result = 0;
    u16 *pSrc = g_BattleCircles;
    s32 i;

    for (i = 0; i < g_BattleCircleCount; i++) {
        s32 dx = *pSrc++ - pPos[0];
        s32 dz = *pSrc++ - pPos[2];
        s16 limit = *pSrc++;
        s32 d0 = pTarget[0] - (s16)dx;
        s32 d1 = pTarget[2] - (s16)dz;
        s32 dist = SquareRoot0(d0 * d0 + d1 * d1) + 1;

        if (dist < limit) {
            pTarget[0] = dx + d0 * limit / dist;
            pTarget[2] = dz + d1 * limit / dist;
            result = 1;
            break;
        }
    }
    return result;
}
void BattleSteerActorTowardCircles(void *pArg) {
    s16 a;
    s16 b;
    s16 c;
    u16 *pSrc = g_BattleCircles;
    s32 i;

    for (i = 0; i < g_BattleCircleCount; i++) {
        a = *pSrc++;
        b = *pSrc++;
        c = *pSrc++;
        BattlePushActorOutOfCircle(pArg, a, b, BattleGetActorRadius(pArg) + c);
    }
}
typedef struct {
    /* 0x0 */ u_short x;
    /* 0x2 */ u_short y;
} BattleMisc22ScreenPos; // Size: 0x4

// A 12-byte primitive this function only ever chains into the ordering table; the
// caller fills its two code words in.
typedef struct {
    /* 0x0 */ u_long tag;
    /* 0x4 */ u_long code[2];
} BattleMisc22OtPrim; // Size: 0xC

// What func_800A4DB8 raises over a part: the scrolling texture grid it projects the
// vertices of, and the primitives that frame it. The quads come in pairs per bank and
// the flat/gradient ones carry their y coordinates from the projected corners, so the
// caller only has to fill in the x's.
typedef struct {
    /* 0x000 */ u16 scrollX; // advanced by scrollStepX every frame; the texture grid slides with it
    /* 0x002 */ u16 scrollY;
    /* 0x004 */ u16 scrollStepX;
    /* 0x006 */ u16 scrollStepY;
    /* 0x008 */ u16 texPeriod; // the texture is one tile of texPeriod square texels, tiled
    /* 0x00A */ s16 heightOffset; // subtracted from the eye's y before the grid is placed
    /* 0x00C */ s16 farScale; // 8-bit scale of the corner that faces away
    /* 0x00E */ s16 nearScale; // 8-bit scale of the corner that faces the camera
    /* 0x010 */ s16 geomScreen;
    /* 0x012 */ s16 pitchScale;
    /* 0x014 */ s16 unk14;
    /* 0x016 */ s16 topY;
    /* 0x018 */ s16 faceScale; // 12-bit scale of the normal offset that gives the corners
    /* 0x01A */ u8 pad1A[0xA];
    /* 0x024 */ BattleMisc22OtPrim otPrims[4];
    /* 0x054 */ SVECTOR verts[9][9]; // the grid; one row and one column more than the quad count
    /* 0x2DC */ POLY_FT4 quads[2][64];
    /* 0x16DC */ POLY_F4 flatQuads[4];
    /* 0x173C */ POLY_G4 gradQuads[4];
} BattleMisc22RenderData; // Size: 0x17CC

// best 90.76% (2492 bytes, 617 insns; retail 0x9C4 = 2500 bytes, 619 insns).
// THE FRAME IS RETAIL'S EXACTLY NOW (0xE8, vars 0xB0, saves at 0xC0..0xE4): the old
// note called it unreachable, and it took two edits, both in the body below:
//   1. a DEAD `u_long unusedFrame[2]` as the first declaration (lever
//      j-an-unused-local-array-is): retail's 0x10..0x17 is referenced nowhere and an
//      array local gets its slot at expand time. That alone grew the frame 0xE0 -> 0xE8.
//   2. the DECLARATIONS IN RETAIL'S SLOT ORDER - rotGrid, rotFlat, rot, vec, cornerSxy,
//      faceSxy, dir, corner, normal, nclip - because 2.6.0 hands stack slots out in
//      declaration order here (first declared = lowest). With the old order
//      (vec, dir, normal, corner, ...) the +8 went in but the objects stayed permuted
//      and the diff was not a uniform shift (522 -> 398 differing lines).
// WHAT IS LEFT is one callee-saved pair whose hand-out is NOT quota-monotone, plus its
// knock-on: retail keeps pArg in s3 and the addPrim 0xFF000000 mask in s2 (retail's
// sites: 47 refs through s3, 18 through s2), this body mirrors them (pArg s2, mask s3),
// and because a2 is spent on the mask the gradQuads[index] block loads cornerSxy.x one
// time more than retail (three vs two) - that is the 2 missing instructions. The
// quotient reading (floor_log2(refs)*refs/live: pArg 0.379, mask 0.116) says pArg must
// take the LOWER register, which is this body's map and not retail's, and both bodies
// emit the same references, so the pair is decided by something the quotient does not
// see and no spelling tried so far moves it.
// Measured and dead: three separate `rotFlat.t[0] = 0;` statements in place of the
// chained assignment is worth 4 differing lines (398 -> 394) and 0.00 points - kept, it
// is the shipped form; a `do { } while (0);` barrier (lever: do-while around a GTE run
// clears a rotation) around the nearScale projection is byte-identical here, 394 lines;
// permute.sh cannot parse the body at all (the gte_ inline asm macros are a syntax error
// for its C parser), gcc-2.7.2 scores 89.50 on it, and the
// earlier rounds' 8-byte screen-pos record and (x + 0xFF) >> 8 spellings are still worse.
// ROUND 632 read the -da/-dl/-dg dumps for this body for the first time (recipe: cpp flags
// from build.ninja, then tools/gcc-2.6.0-psx/cc1 with the unit's cc_flags plus -O2 -G8
// -da -dl -dg on build/src/battle/main/misc22.c.i, dumping into a directory INSIDE the repo
// because colima does not share /tmp): pArg is pseudo 71, "used 45 times across 531 insns",
// disposition "71 in 18" ($s2); the two addPrim mask constants land "101 in 17" ($s1) and
// "105 in 19"/"81 in 19" ($s3). Three facts follow, and they correct the note above rather
// than extend it: (1) the hand-out is NOT monotone in floor_log2(refs)*refs/live here - 101
// reads 7 refs / 148 insns = 0.142 and takes $s1 while pArg reads 0.42 and takes $s2 - so
// the quotient paragraph above cannot be quoted as the cause, the order comes from the
// conflict clusters (the constant is split into per-region allocnos: 101 7/148, 105 5/278,
// 81 4/27, 499 8/44) and not from the two-term key; (2) pArg is still 3.3x above every mask
// allocno, and retail's map (0x00FFFFFF $s1, 0xFF000000 $s2, pArg $s3) needs pArg BELOW a
// 0.05-0.14 allocno, which no body emitting these 619 instructions does; (3) so the knob is
// not a spelling but the cluster structure, i.e. how many regions cse splits the constant
// into - and that is fixed by the addPrim sites, which are retail's own. Parked here: the
// register pair is the whole remaining diff and this lane found no handle on it.
// body below measured 90.76% / 2492 bytes; see the note above.
// best 90.76% (2492 bytes, 617 insns; retail 0x9C4 = 2500 bytes, 619 insns).
// THE FRAME IS RETAIL EXACTLY (0xE8, vars 0xB0): earned by a DEAD `u_long unusedFrame[2]` as the first declaration (retail 0x10..0x17 is referenced nowhere) plus the DECLARATIONS IN RETAIL SLOT ORDER (rotGrid, rotFlat, rot, vec, cornerSxy, faceSxy, dir, corner, normal, nclip) because 2.6.0 hands stack slots out in declaration order here.
// WHAT IS LEFT IS ONE CALLEE-SAVED PAIR. Retail keeps pArg in s3 and the addPrim 0xFF000000 mask in s2 (47 refs through s3, 18 through s2); this body mirrors them (pArg s2, mask s3). The EMISSION ORDER is retail in both (lui 0x00FFFFFF, ori, sll-addu-sll index*12, lui 0xFF000000, both ands) and the first 200 instructions otherwise match instruction for instruction, so the residual is the hand-out, not the schedule. The knock-on: a2 is spent on the mask, so the gradQuads[index] block loads cornerSxy.y one time more than retail - that is the 2 missing instructions.
// The quotient arithmetic off the -da -dl -dg dumps (round 632) closes it: pArg is pseudo 71 "used 45 times across 531 insns" with disposition "71 in 18" (s2), while the mask allocnos read 0.05-0.14 (101 7 refs/148 insns, 105 5/278, 81 4/27). A mask cannot outrank a 0.40 pointer, and retail map needs pArg BELOW one of them, so no body emitting these 619 instructions ranks them retail way; the order comes from the conflict-cluster split of the constant, which the addPrim sites themselves pin. gcc 2.x compares allocno priority through an int cast, so every allocno under 1.0 ties and the order falls out of qsort on equal keys - that is the "not quota-monotone" this pair shows.
// PRESET SCREENED (round 664, this lane) and right: 2.6.0 -O2 -G8 = 90.76, 2.6.0 -G0 = 90.76, 2.6.0 -O3 = 90.76, gcc-2.7.2-cdk-psx = 90.44 (also 90.44 with -G0), gcc-2.7.2 = 89.50. No preset moves the pair.
// Measured dead earlier: three separate rotFlat.t[0] = 0 statements instead of the chain (4 fewer differing lines, 0.00 points - kept, it is the shipped form); a "do while (0)" barrier around the nearScale projection is byte-identical; permute.sh cannot parse this body at all (the gte_ inline asm macros are a syntax error for its C parser); the earlier rounds 8-byte screen-pos record and (x + 0xFF) >> 8 spellings are worse.
// ROUND 684 re-un-parked this body and re-scored it UNCHANGED: 90.76% / 2492 bytes / 617 insns, 394 differing lines against retail's 619, so the number above is live, not stale. The residual is still only the pArg/mask pair (and the 2-instruction knock-on), and re-reading the two streams confirms the allocno ORDER, not priority: the mask allocnos' priorities truncate to 0 exactly like pArg's 0.42, so the hand-out falls out of the allocno array and no spelling of the addPrim sites can move it. Parked again unmodified.
// Parked: the pair is the whole remaining diff and three lanes found no source handle on it.
// ROUND 716 (this lane) re-scored the body unchanged: 90.76% / 2492 bytes / 617 insns, 394 differing lines, so the note above is live. THEN MEASURED THE BARRIER LEVERS (rounds 637/660/666: a do/while(0) only moves the map when the wrapped group has a BRANCH, so the earlier straight-line GTE run was the wrong test) and they do not move the pArg/mask pair either: a do/while(0) inside the nclip if-arm is 90.85% / 380 lines (not bad code, but it leaves pArg in s2, so it is a different 14-line wobble and was not kept); inside the gradQuads[index] arm (cornerSxy.x < 0x1E0U) byte-identical to the park; around the faceSxy.y >= 0 group 87.83% / 2480 / 614; around the flatQuads[index+2] arm 89.44% / 458 lines; and computing vBase before uBase 89.38% / 2488 / 616. So the barrier axis is spent on this body too: the pair is the cluster split of the 0xFF000000 constant and four lanes have found no source handle on it.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle/nonmatchings/main/misc22", func_800A4DB8);
#else
void func_800A4DB8(BattleMisc22RenderData *pArg, SVECTOR *pFrom, SVECTOR *pTo, MATRIX *pMatrix,
                   u_long *pOt, s32 index) {
    u_long unusedFrame[2];
    MATRIX rotGrid;
    MATRIX rotFlat;
    SVECTOR rot;
    VECTOR vec;
    BattleMisc22ScreenPos cornerSxy;
    BattleMisc22ScreenPos faceSxy;
    VECTOR dir;
    SVECTOR corner;
    SVECTOR normal;
    s32 nclip;
    SVECTOR *pVert;
    POLY_FT4 *pQuad;
    s32 angle;
    s32 zoom;
    s32 row;
    s32 col;
    s32 halfPeriod;
    s32 uBase;
    s32 vBase;
    s32 uStart;
    s32 uEnd;
    s32 vStart;
    s32 vEnd;

    if (pArg == 0) {
        return;
    }

    addPrim(pOt, &pArg->otPrims[index + 2]);

    dir.vx = pTo->vx - pFrom->vx;
    dir.vy = 0;
    dir.vz = pTo->vz - pFrom->vz;
    VectorNormalS(&dir, &normal);

    corner.vx = pTo->vx + normal.vx * pArg->faceScale / 0x1000;
    corner.vy = pArg->topY;
    corner.vz = pTo->vz + normal.vz * pArg->faceScale / 0x1000;
    SetRotMatrix(pMatrix);
    SetTransMatrix(pMatrix);
    gte_ldv0(&corner);
    gte_rtps();
    gte_stsxy(&cornerSxy);
    cornerSxy.x = cornerSxy.y;
    if ((s16)cornerSxy.y >= 0xF1) {
        cornerSxy.y = 0xF0;
    }

    corner.vx = pTo->vx + (normal.vx * pArg->faceScale / 0x1000) * pArg->nearScale / 256;
    corner.vy = pArg->topY * pArg->nearScale / 256;
    corner.vz = pTo->vz + (normal.vz * pArg->faceScale / 0x1000) * pArg->nearScale / 256;
    gte_ldv0(&corner);
    gte_rtps();
    gte_stsxy(&faceSxy);
    if ((s16)faceSxy.y >= 0) {
        if ((s16)cornerSxy.y < 0xF0) {
            pArg->gradQuads[index + 2].y0 = cornerSxy.y;
            pArg->gradQuads[index + 2].y1 = cornerSxy.y;
            pArg->gradQuads[index + 2].y2 = faceSxy.y;
            pArg->gradQuads[index + 2].y3 = faceSxy.y;
            addPrim(pOt, &pArg->gradQuads[index + 2]);
        }
    }
    if ((s16)faceSxy.y < 0) {
        faceSxy.y = 0;
    }
    if ((s16)faceSxy.y < 0xF0) {
        pArg->flatQuads[index + 2].y0 = faceSxy.y;
        pArg->flatQuads[index + 2].y1 = faceSxy.y;
        addPrim(pOt, &pArg->flatQuads[index + 2]);
    }

    corner.vx = pTo->vx + (normal.vx * pArg->faceScale / 0x1000) * pArg->farScale / 256;
    corner.vy = pArg->topY * pArg->farScale / 256;
    corner.vz = pTo->vz + (normal.vz * pArg->faceScale / 0x1000) * pArg->farScale / 256;
    gte_ldv0(&corner);
    gte_rtps();
    gte_stsxy(&faceSxy);
    faceSxy.y = (s16)cornerSxy.y * 2 - faceSxy.y - 8;
    if (cornerSxy.x < 0x1E0U && (s16)faceSxy.y < 0xF0) {
        pArg->gradQuads[index].y0 = cornerSxy.x;
        pArg->gradQuads[index].y1 = cornerSxy.x;
        pArg->gradQuads[index].y2 = faceSxy.y;
        pArg->gradQuads[index].y3 = faceSxy.y;
        addPrim(pOt, &pArg->gradQuads[index]);
    }

    vec.vx = pTo->vx - pFrom->vx;
    vec.vy = 0;
    vec.vz = pTo->vz - pFrom->vz;
    angle = ratan2(pTo->vy - pFrom->vy, SquareRoot0(vec.vx * vec.vx + vec.vz * vec.vz));
    // the grid is seen edge on as the part turns away, so the projection shortens with the pitch
    zoom = (angle - 0x100) * pArg->pitchScale / 0x200;
    zoom = zoom * (0x400 - (angle < 0 ? -angle : angle)) / 0x400;
    SetGeomScreen(pArg->geomScreen);
    rot.vx = 0;
    rot.vy = -ratan2(vec.vx, vec.vz);
    rot.vz = 0;
    RotMatrix(&rot, &rotFlat);
    rotFlat.t[0] = 0;
    rotFlat.t[1] = 0;
    rotFlat.t[2] = 0;
    rot.vx = zoom;
    rot.vy = -rot.vy;
    RotMatrixYXZ(&rot, &rotGrid);
    VectorNormalS(&vec, &rot);
    rotGrid.t[0] = vec.vx = pFrom->vx + rot.vx * 2;
    rotGrid.t[1] = vec.vy = pFrom->vy / 4 - pArg->heightOffset;
    rotGrid.t[2] = vec.vz = pFrom->vz + rot.vz * 2;
    CompMatrix(&rotGrid, &rotFlat, &rotGrid);
    CompMatrix(pMatrix, &rotGrid, &rotGrid);
    SetRotMatrix(&rotGrid);
    SetTransMatrix(&rotGrid);

    pArg->scrollX += pArg->scrollStepX;
    pArg->scrollY += pArg->scrollStepY;
    uBase = ((s16)pArg->scrollX / 16 + vec.vx / 12) & (pArg->texPeriod - 1);
    vBase = ((s16)pArg->scrollY / 16 + vec.vz / 12) & (pArg->texPeriod - 1);
    halfPeriod = (s16)pArg->texPeriod / 2;

    pQuad = &pArg->quads[index][0];
    pVert = &pArg->verts[0][0];
    for (row = 0; row < 8; row++) {
        vStart = (row & 1) * halfPeriod + vBase;
        vEnd = vStart + halfPeriod - 1;
        for (col = 0; col < 8; col++) {
            gte_ldv3(pVert, pVert + 1, pVert + 9);
            gte_rtpt();
            gte_nclip();
            gte_stopz(&nclip);
            if (nclip >= 0) {
                gte_stsxy3(&pQuad->x0, &pQuad->x1, &pQuad->x2);
                gte_ldv0(pVert + 10);
                gte_rtps();
                gte_stsxy(&pQuad->x3);
                uStart = (col & 1) * halfPeriod + uBase;
                uEnd = uStart + halfPeriod - 1;
                pQuad->v0 = pQuad->v1 = vStart;
                pQuad->v2 = pQuad->v3 = vEnd;
                pQuad->u0 = pQuad->u2 = uStart;
                pQuad->u1 = pQuad->u3 = uEnd;
                addPrim(pOt, pQuad);
            }
            pQuad++;
            pVert++;
        }
        pVert++;
    }

    SetGeomScreen(0x200);
    if ((s16)cornerSxy.y >= 0) {
        pArg->flatQuads[index].y2 = cornerSxy.y;
        pArg->flatQuads[index].y3 = cornerSxy.y;
        addPrim(pOt, &pArg->flatQuads[index]);
    }
    addPrim(pOt, &pArg->otPrims[index]);
}
#endif








s32 BattleGetTriangleVertexTable(void) {
    return (s32)g_BattleTriangleVertices;
}

s32 BattleGetTriangleEntryTable(void) {
    return (s32)g_BattleTriangles;
}

s32 BattleFindTriangleContainingPoint(s32 arg0) {
    BattleMisc22Entry *pEntry;
    s32 i;

    if (g_BattleTriangleVertices != 0 && g_BattleTriangles != 0) {
        for (i = 0; i < g_BattleTriangleCount; i++) {
            pEntry = &g_BattleTriangles[i];
            if (BattleTestPointInTriangle(&g_BattleTriangleVertices[pEntry->vertexIndex0],
                                          &g_BattleTriangleVertices[pEntry->vertexIndex1],
                                          &g_BattleTriangleVertices[pEntry->vertexIndex2], arg0) == -1) {
                return i;
            }
        }
    }
    return -1;
}

s32 BattleProjectPointOntoIndexedTriangle(s32 arg0, s32 index, s32 arg2) {
    BattleMisc22Entry *pEntry;

    if (g_BattleTriangleVertices == 0 || g_BattleTriangles == 0 || index < 0) {
        return -1;
    }
    pEntry = &g_BattleTriangles[index];
    BattleProjectPointOntoTriangle(&g_BattleTriangleVertices[pEntry->vertexIndex0],
                                   &g_BattleTriangleVertices[pEntry->vertexIndex1],
                                   &g_BattleTriangleVertices[pEntry->vertexIndex2], arg0, arg2);
    return g_BattleTriangles[index].unkC;
}
