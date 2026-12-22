#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/gtemac.h"
#include "psyq/inline_c.h"
#include "battling/actor.h"
#include "battling/option.h"
#include "battling/vblank.h"

extern u8 g_BattleSlotBits[];
extern u8 *g_BattleSpanTableMax;
extern u8 *g_BattleSpanTableMin;
extern u8 g_BattleDrawBufferIndex;
extern VECTOR g_BattleViewOrigin;
extern VECTOR g_BattleViewOriginZ;
extern s32 BattleGetFloorHeightAtPosition(VECTOR *pPos, s32 fixHeights);
extern void BattleCopyPlaneNormal(SVECTOR *pNormal);
extern void func_800316C0(void *pOt, void *pPrim);

// Entries in the per-scanline span tables: BattleClearSpanTables clears this many
// and BattleAccumulateSpanColumns stops at this column.
#define BATTLE_SPAN_TABLE_COUNT 128

// The cross's three axes as the packed colour word of a LINE_F2: code 0x40 in
// the top byte, then the pure red, green and blue components.
#define BATTLE_CROSS_LINE_RED 0x400000FF
#define BATTLE_CROSS_LINE_GREEN 0x4000FF00
#define BATTLE_CROSS_LINE_BLUE 0x40FF0000

typedef struct {
    /* 0x00 */ LINE_F2 prim[2];
    /* 0x20 */ SVECTOR pos[2];
    /* 0x30 */ s16 count;
    /* 0x32 */ u8 pad32[0x2];
} BattlingSlot; // Size: 0x34

extern BattlingSlot g_BattleLineSlots[];

// The count word of a line slot, addressed through its own symbol: splat puts
// g_BattleLineSlot0Count 0x30 bytes past g_BattleLineSlots, i.e. at slot 0's count, and the
// original object reaches it with that symbol rather than off the slot base.
typedef struct {
    /* 0x00 */ s16 count;
    /* 0x02 */ u8 pad2[0x32];
} BattlingLineSlotCount; // Size: 0x34

extern BattlingLineSlotCount g_BattleLineSlot0Count[];

extern void *BattleAllocLineSlot();
extern void BattleInitGaugeEnv(void *);

// The gauge primitives of one draw buffer: the shared tpage/background prims first,
// then the bar templates (barPrim), their two per-side copies, the gauge segments
// and finally the four quads the side meters use.
typedef struct {
    /* 0x000 */ DR_TPAGE tpage[2];
    /* 0x010 */ POLY_G3 background[4];
    /* 0x080 */ POLY_F4 barPrim[6];
    /* 0x110 */ DR_TPAGE barTpage;
    /* 0x118 */ POLY_F4 barFront[6];
    /* 0x1A8 */ POLY_F4 barBack[6];
    /* 0x238 */ POLY_F3 gauge[6];
    /* 0x2B0 */ POLY_F4 meter[4];
} BattlingGaugeEnv; // Size: 0x310

extern BattlingGaugeEnv g_BattleDrawEnvPair[2];

extern s32 g_BattleTargetCrossCount;
extern u32 g_NearColor;
extern u8 g_BattleSpanLowerBound[];
extern u8 g_BattleSpanUpperBound[];
/* The battle span render params block BattleRenderShadedSpans copies to
   0x1F800120 (misc2_grid.c's BattleGridParams): four 8-byte shade entries, then
   the tpage/clut pair of each of the four span textures. */
typedef struct {
    /* 0x0 */ u16 tpage;
    /* 0x2 */ u16 clut;
} BattlingSpanTexPage; // Size: 0x4

typedef struct {
    /* 0x00 */ u8 shades[0x20];
    /* 0x20 */ BattlingSpanTexPage tex[4];
} BattlingSpanParams; // Size: 0x30

extern BattlingSpanParams g_BattleSpanRenderParams;
extern u8 *g_BattleSpanPrimPools[];
extern u8 *g_BattleSpanBuffer;
extern long MathGetLargestVectorComponent(long, long, long);
extern void func_800732AC(void *, void *, s32);
extern void func_80072D18(s32, s32, s32);

typedef struct {
    /* 0x00 */ s16 vx;
    /* 0x02 */ s16 vy;
    /* 0x04 */ s16 vz;
    /* 0x06 */ u8 pad6[0x62];
} BattlingCrossCenter; // Size: 0x68

extern BattlingCrossCenter g_BattleTargetCross0Pos[];

typedef union {
    /* 0x0 */ u32 word;
    /* 0x0 */ u8 bytes[4];
} BattlingPacketWord;

// One world point of the pair the shadow under an actor is built from: the
// first three words are read, the fourth is the Psy-Q VECTOR's unused one.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 w;
} BattlingVec4; // Size: 0x10

typedef struct {
    /* 0x00 */ u8 pad0[0x3];
    /* 0x03 */ u8 tagLength;
    /* 0x04 */ BattlingPacketWord color;
    /* 0x08 */ u8 pad8[0x4];
    /* 0x0C */ u16 uv0;
    /* 0x0E */ u16 clut;
    /* 0x10 */ u8 pad10[0x4];
    /* 0x14 */ u16 uv1;
    /* 0x16 */ u16 tpage;
    /* 0x18 */ u8 pad18[0x4];
    /* 0x1C */ u16 uv2;
    /* 0x1E */ u8 pad1E[0x2];
    /* 0x20 */ u16 x3;
    /* 0x22 */ u16 y3;
    /* 0x24 */ u16 uv3;
    /* 0x26 */ u8 pad26[0x2];
} BattlingPacket; // Size: 0x28

typedef struct {
    /* 0x0000 */ u8 pad0[0xD0];
    /* 0x00D0 */ u32 flags;
    /* 0x00D4 */ u8 padD4[0x858];
    // The two world points the actor's ground shadow is derived from.
    /* 0x092C */ BattlingVec4 baseVertexPos;
    /* 0x093C */ BattlingVec4 centerPosition;
    /* 0x094C */ u8 pad94C[0xCB8];
    /* 0x1604 */ BattlingPacket packet[2];
} BattlingPacketOwner; // Size: 0x1654

extern u16 g_BattleQuadTexPage;
extern u16 g_BattleQuadClut;
extern u8 g_BattleQuadTexU;
extern u8 g_BattleQuadTexV;

extern u8 *g_BattleRootOrderingTable;

// The bar primitives the gauge draws into, and the two texture rows the gauge
// quads sample from.
extern POLY_FT4 g_BattleHudQuads[16];
extern POLY_FT4 g_BattleGaugeBarPacket1[];
extern DR_TPAGE g_BattleHudTpagePrims[4];
extern u8 g_BattleBarTexV;
extern u8 g_BattleGaugeFill0;
extern u8 g_BattleGaugeFill1;

// The gauge state of one battle side: where the bar sits (10.6 fixed point), how
// far it is filled and how faded it is.
typedef struct {
    /* 0x000 */ u8 unk000[0xB6];
    /* 0x0B6 */ u16 gaugePoints;
    /* 0x0B8 */ u8 unk0B8[0x9];
    /* 0x0C1 */ u8 prevGaugeWidth;
    /* 0x0C2 */ u8 flashTimer;
    /* 0x0C3 */ u8 unk0C3[0x2F];
    /* 0x0F2 */ s16 downCount;
} BattlingGaugeState; // Size: 0xF4

extern s32 BattleSetGaugeBarPrimColor(BattlingGaugeState *pState, POLY_F4 *pPrim);
extern void BattleQueueGaugeBarPrims(u8 *pOt, void *pBase, s32 value, s32 flag);

void BattleQueueGaugePrims(BattlingGaugeState *pState0, BattlingGaugeState *pState1) {
    BattlingGaugeEnv *pEnv;
    POLY_FT4 *pBarQuad;
    s32 i;
    s32 fade;
    s32 bright;
    s32 half;
    u8 barBright;

    pEnv = &g_BattleDrawEnvPair[g_BattleDrawBufferIndex];

    i = pState0->downCount;
    if (i > 0) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->gauge[0]);
    }
    if (i > 1) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->gauge[1]);
    }
    if (i > 2) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->gauge[2]);
    }

    i = pState1->downCount;
    if (i > 0) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->gauge[3]);
    }
    if (i > 1) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->gauge[4]);
    }
    if (i > 2) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->gauge[5]);
    }

    if (BattleSetGaugeBarPrimColor(pState0, &pEnv->meter[2]) != 0) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->meter[2]);
    }
    if (BattleSetGaugeBarPrimColor(pState1, &pEnv->meter[3]) != 0) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->meter[3]);
    }

    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 2]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 4]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 6]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudTpagePrims[g_BattleDrawBufferIndex]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 8]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 10]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudTpagePrims[g_BattleDrawBufferIndex + 2]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 14]);
    AddPrim(g_BattleRootOrderingTable, &g_BattleHudQuads[g_BattleDrawBufferIndex + 12]);
    AddPrim(g_BattleRootOrderingTable, &pEnv->meter[0]);
    AddPrim(g_BattleRootOrderingTable, &pEnv->meter[1]);
    AddPrim(g_BattleRootOrderingTable, &pEnv->background[0]);
    AddPrim(g_BattleRootOrderingTable, &pEnv->background[2]);

    BattleQueueGaugeBarPrims(g_BattleRootOrderingTable, &pEnv->barPrim[0], g_BattleGaugeFill0, 0);
    BattleQueueGaugeBarPrims(g_BattleRootOrderingTable, &pEnv->barPrim[3], g_BattleGaugeFill1, 1);

    i = ((s16)pState0->gaugePoints) >> 6;
    pBarQuad = &g_BattleHudQuads[g_BattleDrawBufferIndex + 12];
    pBarQuad->r0 = (i >= 0x39) ? (g_SpuChannelMask << 3) : 0xFF;
    pBarQuad->y0 = pBarQuad->y1 = 0x60 - i;
    pBarQuad->v0 = pBarQuad->v1 = g_BattleBarTexV - (i - 0x40);

    i = ((s16)pState1->gaugePoints) >> 6;
    pBarQuad = g_BattleGaugeBarPacket1 + g_BattleDrawBufferIndex;
    pBarQuad->r0 = (i >= 0x39) ? (g_SpuChannelMask << 3) : 0xFF;
    pBarQuad->y0 = pBarQuad->y1 = 0x60 - i;
    pBarQuad->v0 = pBarQuad->v1 = g_BattleBarTexV - (i - 0x40);

    if (pState0->flashTimer != 0) {
        fade = 0x100 - pState0->flashTimer;
        for (i = 0; i < 3; i++) {
            u8 fadeByte = pState0->flashTimer;
            bright = (fade * 3) >> 3;
            barBright = bright;
            half = fade >> 1;
            pEnv->barBack[i].g0 = barBright;
            pEnv->barBack[i].b0 = half;
            pEnv->barBack[i].r0 = bright + ((fadeByte * 0xFF) >> 8);
        }
        BattleQueueGaugeBarPrims(g_BattleRootOrderingTable, &pEnv->barBack[0], pState0->prevGaugeWidth, 0);
    }

    if (pState1->flashTimer != 0) {
        fade = 0x100 - pState1->flashTimer;
        for (i = 3; i < 6; i++) {
            u8 fadeByte = pState1->flashTimer;
            bright = (fade * 3) >> 3;
            barBright = bright;
            half = fade >> 1;
            pEnv->barBack[i].g0 = barBright;
            pEnv->barBack[i].b0 = half;
            pEnv->barBack[i].r0 = bright + ((fadeByte * 0xFF) >> 8);
        }
        BattleQueueGaugeBarPrims(g_BattleRootOrderingTable, &pEnv->barBack[3], pState1->prevGaugeWidth, 1);
    }

    for (i = 0; i < 6; i++) {
        AddPrim(g_BattleRootOrderingTable, &pEnv->barFront[i]);
    }
    AddPrim(g_BattleRootOrderingTable, &pEnv->tpage[0]);
}
void BattleInitDrawEnvPair(void) {
    BattleInitGaugeEnv(g_BattleDrawEnvPair);
    g_BattleDrawEnvPair[1] = g_BattleDrawEnvPair[0];
}

void BattleClearSpanTables(void) {
    s32 i;

    for (i = 0; i < BATTLE_SPAN_TABLE_COUNT; i++) {
        g_BattleSpanTableMax[i] = 0;
        g_BattleSpanTableMin[i] = 0xFF;
    }
}

// Interpolates a per-column value in 8.8 fixed point from (startIndex, startValue)
// to (endIndex, endValue) and folds it into the per-column span bounds, keeping each
// column of g_BattleSpanTableMin at or above g_BattleSpanLowerBound and each column of
// g_BattleSpanTableMax at or below g_BattleSpanUpperBound + 1.
void BattleAccumulateSpanColumns(s32 startValue, s32 startIndex, s32 endValue, s32 endIndex) {
    s32 cur;
    s32 step;
    s32 tmpValue;
    s32 tmpIndex;
    s32 value;
    s32 i;
    // HImode, not s32: the clamp temp has to lose the allocator contest for $v1.
    s16 limit;
    u8 *p;

    if (startIndex == endIndex) {
        return;
    }
    if (endIndex < startIndex) {
        tmpValue = endValue;
        endValue = startValue;
        startValue = tmpValue;
        tmpIndex = endIndex;
        endIndex = startIndex;
        startIndex = tmpIndex;
    }
    cur = startValue << 8;
    step = ((endValue - startValue) << 8) / (endIndex - startIndex);
    for (i = startIndex; i < endIndex; cur += step, i++) {
        if (i < 0) {
            continue;
        }
        if (i >= BATTLE_SPAN_TABLE_COUNT) {
            return;
        }
        value = cur >> 8;
        p = g_BattleSpanTableMin + i;
        if (value < *p) {
            limit = g_BattleSpanLowerBound[i];
            if (value < limit) {
                value = limit;
            }
            *p = value;
        }
        p = g_BattleSpanTableMax + i;
        if (*p < value) {
            limit = g_BattleSpanUpperBound[i] + 1;
            if (limit < value) {
                value = limit;
            }
            *p = value;
        }
    }
}

void BattleRenderShadedSpans(s32 pOt, s32 x, s32 z) {
    g_NearColor = (g_NearColor & 0xFFFFFF) | 0x24000000;
    gte_ldrgb(&g_NearColor);
    func_800732AC((void *)0x1F800120, &g_BattleSpanRenderParams, 0x30);
    func_80072D18(pOt, x, z);
}

void BattleInitSpanBuffers(void) {
    s32 i;
    u8 *p;

    g_BattleSpanTableMax = (u8 *)0x1F800000;
    g_BattleSpanTableMin = (u8 *)0x1F800080;
    g_BattleSpanPrimPools[0] = HeapAlloc(0xE100, 0);
    g_BattleSpanBuffer = HeapAlloc(0xE100, 0);
    p = g_BattleSpanPrimPools[0] + 7;
    for (i = 0; i < 0x708; i++) {
        p[-4] = 7;
        p[0] = 0x24;
        p += 0x20;
    }
    func_800732AC(g_BattleSpanBuffer, g_BattleSpanPrimPools[0], 0xE100);
}
/* The battle texture archive after LZSSHeapDecompress and
   ResolveArchiveEntryPointers: a pointer count, then one resolved pointer per
   resource, each naming a TIM. Only the slots this unit loads are named. */
typedef struct {
    /* 0x00 */ s32 pointerCount;
    /* 0x04 */ u_long *unk04[0xD];
    /* 0x38 */ u_long *pQuadTim;
    /* 0x3C */ u_long *unk3C[3];
    /* 0x48 */ u_long *pSpanTim[4];
    /* 0x58 */ u_long *pHudTim[6];
    /* 0x70 */ u_long *pTim[9];
} BattlingTextureArchive; // Size: 0x94

void BattlingLoadTextureArchive(BattlingTextureArchive *pArchive) {
    TIM_IMAGE tim;
    u16 *pClut;
    u16 *pTpage;
    u16 *pPixels;
    SVECTOR pad; // retail's frame has eight bytes the C never touches
    s32 stpBits;
    s32 i;

    pClut = &g_BattleSpanRenderParams.tex[0].clut;
    pTpage = &g_BattleSpanRenderParams.tex[0].tpage;
    for (i = 0; i < 4; i++) {
        OpenTIM(pArchive->pSpanTim[i]);
        ReadTIM(&tim);
        pClut[i * 2] = GetClut(tim.crect->x, tim.crect->y);
        pTpage[i * 2] = GetTPage(1, 1, tim.prect->x, tim.prect->y);
        LoadImage(tim.crect, tim.caddr);
        LoadImage(tim.prect, tim.paddr);
    }

    OpenTIM(pArchive->pQuadTim);
    ReadTIM(&tim);
    g_BattleQuadClut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleQuadTexPage = GetTPage(0, 2, tim.prect->x, tim.prect->y);
    g_BattleQuadTexU = tim.prect->x * 4;
    g_BattleQuadTexV = tim.prect->y;

    pPixels = (u16 *)tim.caddr;
    pPixels[0] = 0;
    stpBits = -0x8000;
    for (i = 1; i < 0x10; i++) {
        pPixels[i] |= stpBits;
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);

    for (i = 0x1C; i < 0x25; i++) {
        OpenTIM(pArchive->pTim[i - 0x1C]);
        ReadTIM(&tim);
        LoadImage(tim.crect, tim.caddr);
        LoadImage(tim.prect, tim.paddr);
    }
}

void BattleInitSemiTransQuadPacket(BattlingPacketOwner *pOwner) {
    BattlingPacket *p = pOwner->packet;

    p->color.word = 0x2C101010;
    p->tagLength = 9;
    p->color.bytes[3] |= 2;
    p->clut = g_BattleQuadClut;
    p->tpage = g_BattleQuadTexPage;
    p->uv0 = g_BattleQuadTexU | (g_BattleQuadTexV << 8);
    p->uv1 = (g_BattleQuadTexU + 0x3F) | (g_BattleQuadTexV << 8);
    p->uv2 = g_BattleQuadTexU | ((g_BattleQuadTexV + 0x3F) << 8);
    p->uv3 = (g_BattleQuadTexU + 0x3F) | ((g_BattleQuadTexV + 0x3F) << 8);
    pOwner->packet[1] = pOwner->packet[0];
}

// The ground shadow under one actor: a square on the plane under the pair of
// world points the actor stands on, squashed flat by a rotation matrix whose Y
// row is that plane's normal and added to the ordering table at its depth.
void BattleDrawActorShadow(BattlingPacketOwner *pOwner, u_long *pOt, MATRIX *pMatrix) {
    SVECTOR quad[4];
    VECTOR center;
    VECTOR unusedCenter; // retail's frame has a slot here that nothing stores into
    SVECTOR normal;
    MATRIX shadowMatrix;
    BattlingPacket *pPacket;
    s32 otIndex;
    s32 depth0;
    s32 depth1;
    s32 depth2;
    s32 depth3;
    s32 size;
    s32 shadowDepth;

    if ((pOwner->flags & BATTLE_ACTOR_FLAGS_GRID_CELL_MASK) == 0x20000000) {
        return;
    }
    size = (pOwner->centerPosition.y + pOwner->baseVertexPos.y) / 32 + 144;
    if (size <= 0) {
        return;
    }
    center.vx = (pOwner->centerPosition.x + pOwner->baseVertexPos.x) / 2;
    center.vz = (pOwner->centerPosition.z + pOwner->baseVertexPos.z) / 2;
    center.vy = 0;
    // The four corners are assigned a value at a time: gcc emits a chained
    // assignment in reverse, which is the order retail's twelve stores come out in.
    quad[0].vx = quad[1].vx = quad[0].vz = quad[2].vz = -size;
    quad[3].vx = quad[2].vx = quad[1].vz = quad[3].vz = size;
    quad[0].vy = quad[1].vy = quad[2].vy = quad[3].vy = 0;

    shadowMatrix.t[0] = center.vx - g_BattleViewOrigin.vx;
    pPacket = &pOwner->packet[g_BattleDrawBufferIndex];
    shadowMatrix.t[1] = BattleGetFloorHeightAtPosition(&center, 0);
    shadowMatrix.t[2] = center.vz - g_BattleViewOriginZ.vx;
    BattleCopyPlaneNormal(&normal);
    shadowMatrix.m[0][0] = 0x1000;
    shadowMatrix.m[0][1] = 0;
    shadowMatrix.m[0][2] = 0;
    shadowMatrix.m[1][0] = normal.vx;
    shadowMatrix.m[1][1] = normal.vy;
    shadowMatrix.m[1][2] = normal.vz;
    shadowMatrix.m[2][0] = 0;
    shadowMatrix.m[2][1] = 0;
    shadowMatrix.m[2][2] = 0x1000;
    CompMatrix(pMatrix, &shadowMatrix, &shadowMatrix);

    gte_SetRotTransMatrix_gpr(&shadowMatrix);
    gte_ldv3c(&quad[0]);
    gte_rtpt();
    gte_nclip();
    // The area test's result and the ordering table bucket share one local, which
    // is why retail stores both to the same stack slot.
    gte_stopz(&otIndex);
    if (otIndex < 0) {
        return;
    }
    gte_stsz3(&depth0, &depth1, &depth2);
    gte_stsxy3_g3(pPacket);
    gte_ldv0(&quad[3]);
    gte_rtps();
    gte_stsz(&depth3);
    gte_stsxy(&pPacket->x3);

    shadowDepth = depth0;
    if (depth1 < shadowDepth) {
        shadowDepth = depth1;
    }
    if (depth2 < shadowDepth) {
        shadowDepth = depth2;
    }
    if (depth3 < shadowDepth) {
        shadowDepth = depth3;
    }
    otIndex = shadowDepth >> 4;
    AddPrim(pOt + otIndex, pPacket);
}

void BattleAddTargetCross(s32 *pPos) {
    s32 count = g_BattleTargetCrossCount;

    if (count < 0x1F) {
        BattlingCrossCenter *pBase = g_BattleTargetCross0Pos;
        BattlingCrossCenter *p = pBase + count;
        p->vx = pPos[0];
        p->vy = pPos[1];
        p->vz = pPos[2];
        g_BattleTargetCrossCount = count + 1;
    }
}
// One flat line of a battle target's cross, colour and code written as the
// single packed word the tag length and colour live in.
typedef struct {
    /* 0x0 */ u8 pad0[0x3];
    /* 0x3 */ u8 tagLength;
    /* 0x4 */ BattlingPacketWord color;
    /* 0x8 */ s16 x0;
    /* 0xA */ s16 y0;
    /* 0xC */ s16 x1;
    /* 0xE */ s16 y1;
} BattlingCrossLine; // Size: 0x10

// A battle target's cross in one draw buffer: the X, Y and Z axis segments.
typedef struct {
    /* 0x00 */ BattlingCrossLine line[3];
} BattlingCrossPrims; // Size: 0x30

// The cross, one set of prims per draw buffer, then the centre it sits on.
typedef struct {
    /* 0x00 */ BattlingCrossPrims prims[2];
    /* 0x60 */ SVECTOR pos;
} BattlingCrossEntry; // Size: 0x68

extern BattlingCrossEntry g_BattleTargetCrosses[];

void BattleDrawTargetCrosses(u8 *pOt) {
    SVECTOR vtx[6];
    BattlingCrossEntry *pEntry;
    s32 i;
    s32 j;

    for (i = 0; i < g_BattleTargetCrossCount; i++) {
        pEntry = &g_BattleTargetCrosses[i];

        vtx[0].vx = pEntry->pos.vx - 0x20;
        vtx[0].vy = pEntry->pos.vy;
        vtx[0].vz = pEntry->pos.vz;
        vtx[1].vx = pEntry->pos.vx + 0x20;
        vtx[1].vy = pEntry->pos.vy;
        vtx[1].vz = pEntry->pos.vz;
        vtx[2].vx = pEntry->pos.vx;
        vtx[2].vy = pEntry->pos.vy - 0x20;
        vtx[2].vz = pEntry->pos.vz;
        vtx[3].vx = pEntry->pos.vx;
        vtx[3].vy = pEntry->pos.vy + 0x20;
        vtx[3].vz = pEntry->pos.vz;
        vtx[4].vx = pEntry->pos.vx;
        vtx[4].vy = pEntry->pos.vy;
        vtx[4].vz = pEntry->pos.vz - 0x20;
        vtx[5].vx = pEntry->pos.vx;
        vtx[5].vy = pEntry->pos.vy;
        vtx[5].vz = pEntry->pos.vz + 0x20;

        for (j = 0; j < 6; j++) {
            vtx[j].vx -= g_BattleViewOrigin.vx;
            vtx[j].vy -= g_BattleViewOrigin.vy;
            vtx[j].vz -= g_BattleViewOrigin.vz;
        }

        gte_ldv3(&vtx[0], &vtx[1], &vtx[2]);
        gte_rtpt();
        gte_stsxy3(&(g_BattleDrawBufferIndex + pEntry->prims)->line[0].x0,
                   &(g_BattleDrawBufferIndex + pEntry->prims)->line[0].x1,
                   &(g_BattleDrawBufferIndex + pEntry->prims)->line[1].x0);
        gte_ldv3(&vtx[3], &vtx[4], &vtx[5]);
        gte_rtpt();
        gte_stsxy3(&(g_BattleDrawBufferIndex + pEntry->prims)->line[1].x1,
                   &(g_BattleDrawBufferIndex + pEntry->prims)->line[2].x0,
                   &(g_BattleDrawBufferIndex + pEntry->prims)->line[2].x1);

        (g_BattleDrawBufferIndex + pEntry->prims)->line[0].tagLength = 3;
        *(u32 *)&(g_BattleDrawBufferIndex + pEntry->prims)->line[0].color.word = BATTLE_CROSS_LINE_RED;
        (g_BattleDrawBufferIndex + pEntry->prims)->line[1].tagLength = 3;
        *(u32 *)&(g_BattleDrawBufferIndex + pEntry->prims)->line[1].color.word = BATTLE_CROSS_LINE_GREEN;
        (g_BattleDrawBufferIndex + pEntry->prims)->line[2].tagLength = 3;
        *(u32 *)&(g_BattleDrawBufferIndex + pEntry->prims)->line[2].color.word = BATTLE_CROSS_LINE_BLUE;

        func_800316C0(pOt, &(g_BattleDrawBufferIndex + pEntry->prims)->line[0]);
        func_800316C0(pOt, &(g_BattleDrawBufferIndex + pEntry->prims)->line[1]);
        func_800316C0(pOt, &(g_BattleDrawBufferIndex + pEntry->prims)->line[2]);
    }
    g_BattleTargetCrossCount = 0;
}

void *BattleAllocLineSlot(s32 *pStart, s32 *pEnd, s32 colorMask) {
    s32 i;

    for (i = 0; i < 0x64; i++) {
        BattlingSlot *pSlot = &g_BattleLineSlots[i];

        if (pSlot->count == 0) {
            pSlot->count = 1;
            pSlot->pos[0].vx = pStart[0];
            pSlot->pos[0].vy = pStart[1];
            pSlot->pos[0].vz = pStart[2];
            pSlot->pos[1].vx = pEnd[0];
            pSlot->pos[1].vy = pEnd[1];
            pSlot->pos[1].vz = pEnd[2];
            pSlot->prim[0].r0 = (colorMask & 2) * 0x7F;
            pSlot->prim[0].g0 = (colorMask & 4) * 0x3F;
            pSlot->prim[0].b0 = (colorMask & 1) * 0xFF;
            pSlot->prim[1].r0 = (colorMask & 2) * 0x7F;
            pSlot->prim[1].g0 = (colorMask & 4) * 0x3F;
            pSlot->prim[1].b0 = (colorMask & 1) * 0xFF;
            return pSlot;
        }
    }
    return NULL;
}
void BattleCreateLineSlot(s32 pStart, s32 *pEnd, s32 colorMask, s16 lifetime) {
    BattlingSlot *pSlot = BattleAllocLineSlot(pStart, pEnd, colorMask);

    if (pSlot != NULL) {
        pSlot->count = lifetime;
    }
}

void BattleClearLineSlots(void) {
    s32 offset;

    // A byte-offset walk: the original tests the offset itself, not an index.
    for (offset = 0x141C; offset >= 0; offset -= 0x34) {
        *(s16 *)((u8 *)g_BattleLineSlot0Count + offset) = 0;
    }
}

void BattleDrawLineSlots(void *pOt) {
    SVECTOR pos[2];
    s32 i;

    for (i = 0; i < 0x64; i++) {
        if (g_BattleLineSlot0Count[i].count != 0) {
            BattlingSlot *pSlot = &g_BattleLineSlots[i];

            pSlot->count--;
            pos[0] = pSlot->pos[0];
            pos[1] = pSlot->pos[1];
            pos[0].vx -= g_BattleViewOrigin.vx;
            pos[0].vy -= g_BattleViewOrigin.vy;
            pos[0].vz -= g_BattleViewOrigin.vz;
            pos[1].vx -= g_BattleViewOrigin.vx;
            pos[1].vy -= g_BattleViewOrigin.vy;
            pos[1].vz -= g_BattleViewOrigin.vz;
            gte_ldv01(&pos[0], &pos[1]);
            gte_rtpt();
            gte_stsxy01(&pSlot->prim[g_BattleDrawBufferIndex].x0, &pSlot->prim[g_BattleDrawBufferIndex].x1);
            setLineF2(&pSlot->prim[g_BattleDrawBufferIndex]);
            func_800316C0(pOt, &pSlot->prim[g_BattleDrawBufferIndex]);
        }
    }
}

void BattleNormalizeVector(VECTOR *pIn, VECTOR *pOut) {
    VECTOR normal;
    s32 divisor;
    s32 largestComponent;

    normal = *pIn;
    largestComponent = MathGetLargestVectorComponent(normal.vx, normal.vy, normal.vz);
    if (largestComponent < 0) {
        largestComponent = -largestComponent;
    }
    divisor = SquareRoot0(largestComponent);
    normal.vx = normal.vx / divisor;
    normal.vy = normal.vy / divisor;
    normal.vz = normal.vz / divisor;
    VectorNormal(&normal, pOut);
}

void BattleNormalizeVectorToShort(VECTOR *pIn, SVECTOR *pOut) {
    VECTOR normal;
    s32 divisor;
    s32 largestComponent;

    normal = *pIn;
    largestComponent = MathGetLargestVectorComponent(normal.vx, normal.vy, normal.vz);
    if (largestComponent < 0) {
        largestComponent = -largestComponent;
    }
    divisor = SquareRoot0(largestComponent);
    normal.vx = normal.vx / divisor;
    normal.vy = normal.vy / divisor;
    normal.vz = normal.vz / divisor;
    VectorNormalS(&normal, pOut);
}

void BattleNormalizeShortToShort(SVECTOR *pIn, SVECTOR *pOut) {
    VECTOR normal;
    s32 divisor;
    s32 largestComponent;

    normal.vx = pIn->vx;
    normal.vy = pIn->vy;
    normal.vz = pIn->vz;
    largestComponent = MathGetLargestVectorComponent(normal.vx, normal.vy, normal.vz);
    if (largestComponent < 0) {
        largestComponent = -largestComponent;
    }
    divisor = SquareRoot0(largestComponent);
    normal.vx = normal.vx / divisor;
    normal.vy = normal.vy / divisor;
    normal.vz = normal.vz / divisor;
    VectorNormalS(&normal, pOut);
}

s32 BattleVectorLength(s32 *pVector) {
    long squared[3];

    gte_ldlvl(pVector);
    gte_nop();
    gte_nop();
    gte_sqr0_b();
    gte_stlvnl(squared);
    return SquareRoot0(squared[0] + squared[1] + squared[2]);
}

s32 BattleVectorLength2D(s32 *pVector) {
    long squared[3];

    gte_ldlvl(pVector);
    gte_nop();
    gte_nop();
    gte_sqr0_b();
    gte_stlvnl(squared);
    return SquareRoot0(squared[0] + squared[2]);
}

s32 BattleVectorDistance(s32 *pFrom, s32 *pTo) {
    long delta[3];

    delta[0] = pTo[0] - pFrom[0];
    delta[1] = pTo[1] - pFrom[1];
    delta[2] = pTo[2] - pFrom[2];
    gte_ldlvl(delta);
    gte_nop();
    gte_nop();
    gte_sqr0_b();
    gte_stlvnl(delta);
    return SquareRoot0(delta[0] + delta[1] + delta[2]);
}

s32 BattleVectorDistance2D(s32 *pFrom, s32 *pTo) {
    long delta[3];

    delta[0] = pTo[0] - pFrom[0];
    delta[2] = pTo[2] - pFrom[2];
    gte_ldlvl(delta);
    gte_nop();
    gte_nop();
    gte_sqr0_b();
    gte_stlvnl(delta);
    return SquareRoot0(delta[0] + delta[2]);
}

void BattleSetSlotBit(s32 slot) {
    s32 bit = 1;

    bit <<= slot & 7;
    g_BattleSlotBits[slot >> 3] |= bit;
}

s32 BattleTestSlotBit(s32 slot) {
    s32 bit = 1;

    bit <<= slot & 7;
    return g_BattleSlotBits[slot >> 3] & bit;
}

void BattleClearSlotBit(s32 slot) {
    s32 mask = 1;

    mask <<= slot & 7;
    g_BattleSlotBits[slot >> 3] &= ~mask;
}

// The options that are saved with the game.

// Slot bits g_BattleSlotBits holds: BattleEnableExtraEntryIfAllSlotBitsSet tests every one.
#define BATTLE_SLOT_BIT_COUNT 49
// Bit of g_BattleOptionFlags that enables the extra entry BattleAppendExtraQueueEntry queues.
#define BATTLE_OPTION_EXTRA_ENTRY 0x10000

// g_BattleOptionFlags split the way BattleApplyOptionWord decodes it: a 4-bit mode
// word (which it compares against 1), the two vibration bits, the match count and
// the difficulty level.
typedef struct {
    /* 0x0:0  */ u32 mode : 4;
    /* 0x0:4  */ u32 player1Vibration : 1;
    /* 0x0:5  */ u32 player2Vibration : 1;
    /* 0x0:6  */ u32 matchCount : 7;
    /* 0x0:13 */ u32 difficultyLevel : 3;
    /* 0x0:16 */ u32 unk16 : 16;
} BattleOptionBits; // Size: 0x4

extern u32 g_BattleOptionFlags;
extern u8 g_BattleTransitionFlag;
extern u8 g_BattleExtraEntries[];
extern u8 g_BattleExtraEntryQueued;
extern s32 g_BattleEntryCount;
extern u8** g_BattleEntries;

void BattleEnableExtraEntry(void) {
    u32 value;
    u32* pFlags;

    pFlags = &g_BattleOptionFlags;
    value = *pFlags;
    *pFlags = value | BATTLE_OPTION_EXTRA_ENTRY;
}

void BattleAppendExtraQueueEntry(void) {
    if ((g_BattleOptionFlags & BATTLE_OPTION_EXTRA_ENTRY) == 0) {
        return;
    }
    if (g_BattleExtraEntryQueued != 0) {
        return;
    }
    g_BattleExtraEntryQueued = 1;
    g_BattleEntries[g_BattleEntryCount++] = g_BattleExtraEntries;
}

s32 BattleEnableExtraEntryIfAllSlotBitsSet(void) {
    s32 slot;
    u32 value;
    u32* pFlags;

    for (slot = 0; slot < BATTLE_SLOT_BIT_COUNT; slot++) {
        if (slot != 0x16) {
            if (BattleTestSlotBit(slot) == 0) {
                return 0;
            }
        }
    }
    pFlags = &g_BattleOptionFlags;
    value = *pFlags;
    *pFlags = value | BATTLE_OPTION_EXTRA_ENTRY;
    BattleAppendExtraQueueEntry();
    return 0;
}

// Packs the current settings back into g_BattleOptionFlags (the reverse of BattleApplyOptionWord).
void BattlePackOptionWord(void) {
    BattleOptionBits* pFlags;

    if (g_BattleTransitionFlag == 0) {
        return;
    }
    pFlags = (BattleOptionBits*)&g_BattleOptionFlags;
    pFlags->mode = 1;
    pFlags->player1Vibration = g_BattleOptionBytes.player1Vibration;
    pFlags->player2Vibration = g_BattleOptionBytes.player2Vibration;
    pFlags->matchCount = g_BattleOptionBytes.matchCount;
    pFlags->difficultyLevel = g_BattleOptionBytes.difficultyLevel;
}

void BattleApplyOptionWord(void) {
    u32 flags;
    u32* pFlags;
    s32 i;
    u8* pSlotBits;

    if (g_BattleTransitionFlag == 0) {
        return;
    }
    pFlags = &g_BattleOptionFlags;
    flags = *pFlags;
    g_BattleExtraEntryQueued = 0;
    if ((flags & 0xF) == 1) {
        g_BattleOptionBytes.player1Vibration = (flags >> 4) & 1;
        g_BattleOptionBytes.player2Vibration = (flags >> 5) & 1;
        g_BattleOptionBytes.matchCount = (flags >> 6) & 0x7F;
        g_BattleOptionBytes.difficultyLevel = (flags >> 13) & 7;
        if (flags & BATTLE_OPTION_EXTRA_ENTRY) {
            i = 7;
            // g_BattleSlotBits is the eight-byte slot-bit array that starts just
            // below the option word, so its last byte is pFlags - 1.
            pSlotBits = (u8*)pFlags - 1;
            for (; i >= 0; i--) {
                *pSlotBits-- = 0;
            }
        }
    } else {
        g_BattleOptionBytes.player1Vibration = 0;
        g_BattleOptionBytes.player2Vibration = 0;
        g_BattleOptionBytes.matchCount = 2;
        g_BattleOptionBytes.difficultyLevel = 0;
        BattlePackOptionWord();
    }
}

void BattleMarkSlotAndQueueIfAllMarked(s32 slot) {
    BattleSetSlotBit(slot);
    BattleEnableExtraEntryIfAllSlotBitsSet();
}
