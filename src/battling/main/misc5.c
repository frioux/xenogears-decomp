#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/memory.h"

// Entries in the 0xA-byte sprite-entry table and in each 0xC-byte primitive template buffer.
#define BATTLE_SPRITE_ENTRY_MAX 255

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
    /* 0x3 */ u8 a;
} Color4; // Size: 0x4

// Same layout as a POLY_FT4 (include/psyq/libgpu.h): tag, colour/code, then four
// vertices of x/y plus u/v, with the clut/tpage pair at the first two vertices.
typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u8 r;
    /* 0x05 */ u8 g;
    /* 0x06 */ u8 b;
    /* 0x07 */ u8 code;
    /* 0x08 */ s16 x0;
    /* 0x0A */ s16 y0;
    /* 0x0C */ u8 u0;
    /* 0x0D */ u8 v0;
    /* 0x0E */ u16 clut;
    /* 0x10 */ s16 x1;
    /* 0x12 */ s16 y1;
    /* 0x14 */ u8 u1;
    /* 0x15 */ u8 v1;
    /* 0x16 */ u16 tpage;
    /* 0x18 */ s16 x2;
    /* 0x1A */ s16 y2;
    /* 0x1C */ u8 u2;
    /* 0x1D */ u8 v2;
    /* 0x1E */ u16 pad1E;
    /* 0x20 */ s16 x3;
    /* 0x22 */ s16 y3;
    /* 0x24 */ u8 u3;
    /* 0x25 */ u8 v3;
    /* 0x26 */ u16 pad26;
} BattleSlotPacket; // Size: 0x28

// One entry of the effect action table g_BattleEffectActions: the two per-frame texture
// offset tables, the texel size of the quad and the CLUT/tpage it draws with.
typedef struct {
    /* 0x0 */ u8 *pFrameU;
    /* 0x4 */ u8 *pFrameV;
    /* 0x8 */ u8 uSize;
    /* 0x9 */ u8 vSize;
    /* 0x0A */ u8 frameCount;
    /* 0x0B */ u8 sizeIndex; // 0..2: which of three pre-rotated corner sizes the quad uses
    /* 0x0C */ s16 clut;
    /* 0x0E */ u16 tpage;
    /* 0x10 */ s16 yAccel; // added to the type-0 slot's vy every frame, then to its y
    /* 0x12 */ u16 unk12;
} BattleAction; // Size: 0x14

typedef struct {
    /* 0x0 */ u16 vx;
    /* 0x2 */ u16 vy;
    /* 0x4 */ u16 vz;
    /* 0x6 */ u16 pad6;
} SVector; // Size: 0x8

typedef struct {
    /* 0x00 */ BattleSlotPacket packets[2];
    /* 0x50 */ u8 active;
    /* 0x51 */ s8 frame;
    /* 0x52 */ u8 frameCount;
    /* 0x53 */ u8 type;
    /* 0x54 */ u16 x;
    /* 0x56 */ u16 y;
    /* 0x58 */ u16 z;
    // 0x5A..0x78 is reused per `type`, which is why most of it stays unk: type 0
    // keeps its BattleAction at 0x60, type 1 a partner pointer at 0x6C with the
    // creation tick at 0x70 and the projected screen points at 0x60..0x6A (the
    // four corners at 0x60..0x66, the far end at 0x68/0x6A), type 2 the second end
    // of its beam at 0x64/0x66/0x68 and the key at 0x70. Only fields that mean one
    // thing to every writer are named.
    /* 0x5A */ u16 unk5A;
    /* 0x5C */ u16 unk5C;
    /* 0x5E */ u16 unk5E;
    /* 0x60 */ u32 unk60;
    /* 0x64 */ u16 unk64;
    /* 0x66 */ u16 vy;
    /* 0x68 */ u16 unk68;
    /* 0x6A */ u16 unk6A;
    /* 0x6C */ u32 unk6C;
    /* 0x70 */ u16 unk70;
    /* 0x72 */ s16 drawFlags; // g_BattleFrameCounter at creation, to spot a duplicate in the same pass
    /* 0x74 */ s32 halfWidth; // perpendicular offset of the quad's two sides, g_BattleEffectHalfWidths[effect]
    /* 0x78 */ u32 key; // BattleEffectPackKey of the pair, so the second vertex finds the first
} BattleSlot; // Size: 0x7C

// 0xC-byte primitive template BattleInitSpriteEntryBuffers allocates at g_BattleSpritePrimTemplates, one array per draw buffer:
// a 0x68 tile prim, whose tag word is the OT link plus the prim's length.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 colorCode; // r0,g0,b0,code: retail stores the literal as one word
    /* 0x8 */ s16 x; // projected screen position, written when the prim is queued
    /* 0xA */ s16 y;
} BattlePrimTemplate; // Size: 0xC

// 0xA-byte entry table BattleInitSpriteEntryBuffers allocates at g_BattleSpriteEntries: where
// BattleSpawnSpriteEntries put an entry on the grid and how long it lives.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
    /* 0x4 */ u16 z;
    /* 0x6 */ s8 life; // 0 marks a free entry; set to the entry's frame countdown
    /* 0x7 */ s8 vy; // added to y every frame and itself gains 2: gravity
    /* 0x8 */ s16 groundY; // the y the entry falls back to: it dies once y >= groundY
} BattleSpriteEntry; // Size: 0xA

extern BattleSlot g_BattleEffectSlots[];
extern BattleAction g_BattleEffectActions[];
extern Color4 g_BattleEffectColor;
extern u8 g_BattleEffectColorG;
extern u8 g_BattleEffectColorB;
extern u32 g_BattleEffectSpawnTick;
extern u32 g_BattleLineQuadQueueCount;
extern u32 g_BattleLineQuadDrawCount;
extern u16 g_BattleEffectClutPalette[];
extern u16 g_BattleEffectClutPaletteEntry1;
extern u16 g_BattleEffectClutPaletteEntry2;
extern u16 g_BattleEffectClutPaletteEntry3;
extern u16 g_BattleEffectTpage;
extern u16 g_BattleEffectClutId;
extern s16 g_BattleEffectHalfWidths[];
extern u16 g_BattleEffectFrameCluts[];

// CLUT x (0x80092698) and y (0x8009269C). BattleEffectUploadClut reads each of them as a
// short, this unit's other callers only want the low byte.
extern u8 g_BattleEffectClutX[];
extern u8 g_BattleEffectClutY[];
extern s32 g_BattleFrameCounter;
extern VECTOR g_BattleViewOrigin;

// 0xC-byte entry table BattleInitSpriteBuffers allocates at g_BattleParticleSlots:
// one particle's position, its per-frame movement and its remaining frames.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 life; // 0 marks a free entry; counts down every frame
    /* 0x8 */ s8 vx; // per-frame step added to x
    /* 0x9 */ s8 vz; // per-frame step added to z
    /* 0xA */ s16 vy; // added to y every frame and itself gains 2: gravity
} BattleSpriteSlot; // Size: 0xC

// 0x10-byte primitive template BattleInitSpriteBuffers allocates at g_BattleSpritePrimBuffers/g_BattleSpritePrimBufferCopy:
// a 0x60 tile prim, whose tag word is the OT link plus the prim's length.
typedef struct {
    /* 0x0 */ u8 unk0[3];
    /* 0x3 */ u8 len;
    /* 0x4 */ u32 colorCode; // r0,g0,b0,code: retail stores the literal as one word
    /* 0x8 */ s16 x; // projected screen position, written when the prim is queued
    /* 0xA */ s16 y;
    /* 0xC */ u16 w;
    /* 0xE */ u16 h;
} BattlePrimTemplate16; // Size: 0x10

extern u8 *g_BattleSpriteEntries;
extern BattlePrimTemplate *g_BattleSpritePrimTemplates[];
extern u8 *g_BattleParticleSlots;
extern u8 *g_BattleSpritePrimBuffers;
extern u8 *g_BattleSpritePrimBufferCopy;
extern u8 *g_BattleGridCells;
extern u8 g_BattleDrawBufferIndex;

// The TIM archive BattleMain decompresses: the effect sprite sheet's 12 frame
// TIMs, then the per-effect texture TIMs the loader below reads.
typedef struct {
    /* 0x00 */ u32 unk0;
    /* 0x04 */ u32 frameTims[12];
    /* 0x34 */ u32 action1Tim;
    /* 0x38 */ u32 unk38;
    /* 0x3C */ u32 unk3C;
    /* 0x40 */ u32 action2Tim;
    /* 0x44 */ u32 lineTim;
    /* 0x48 */ u32 unk48[8];
    /* 0x68 */ u32 action4Tim;
} BattleEffectTimArchive;

// The palette banks the sprite sheet's TIMs carry, shifted by the third TIM's
// rectangle y (the per-effect brightness offset).
extern u8 g_BattleEffectFrameU1[];
extern u8 g_BattleEffectFrameV1[];
extern u8 g_BattleEffectFrameU2[];
extern u8 g_BattleEffectFrameV2[];
extern u8 g_BattleEffectFrameV4[];
extern u8 g_BattleEffectFrameU[];
extern u8 g_BattleEffectFrameV[];
extern u16 g_BattleEffectSheetCluts[];
extern u16 D_80092678;
extern u16 D_8009267C;
extern u16 D_80092680;
extern u16 D_80092684;
extern u16 g_BattleEffectLineTextureU;
extern u16 g_BattleEffectLineTextureV;
extern u16 g_BattleEffectLineTextureClut;
extern void BattleInitSpriteBuffers(void);
extern void BattleResetLineQuadQueue(void);

extern int rand(void);

extern void BattleDrawLineQuads(s32);
extern void BattleEffectJitterSVector(SVector *pVec);
extern s32 BattleVectorLength(s32 *pVec);
extern s32 BattleVectorLength2D(s32 *pVec);
extern void BattleQueueLineQuad(s32 *pPos, s32 *pPos2, u8 *pColor);
extern void BattleEffectQueueLineQuads(VECTOR *pA, VECTOR *pB, s32 type);
extern void func_800732AC(void *, void *, s32);
extern void BattleDrawParticleSlots(s32);

void BattleEffectUploadClut(u8 *pColor0, u8 *pColor1) {
    s32 r;
    s32 b;
    s32 g;

    r = pColor0[0] - 0x80;
    g = pColor0[1] - 0x80;
    b = pColor0[2] - 0x80;
    if (r < 0) {
        r = 0;
    }
    if (g < 0) {
        g = 0;
    }
    if (b < 0) {
        b = 0;
    }
    g_BattleEffectClutPalette[0] = ((r >> 2) & 0x1F) + ((g << 3) & 0x3E0) + ((b << 8) & 0x7C00) | -0x8000;

    r = pColor1[0] - 0x80;
    g = pColor1[1] - 0x80;
    b = pColor1[2] - 0x80;
    if (r < 0) {
        r = 0;
    }
    if (g < 0) {
        g = 0;
    }
    if (b < 0) {
        b = 0;
    }
    g_BattleEffectClutPaletteEntry1 = ((r >> 2) & 0x1F) + ((g << 3) & 0x3E0) + ((b << 8) & 0x7C00) | -0x8000;

    g_BattleEffectClutPaletteEntry2 = 0;
    g_BattleEffectClutPaletteEntry3 = 0x1111;
    g_BattleEffectClutId = LoadClut2((u_long *)g_BattleEffectClutPalette, *(s16 *)g_BattleEffectClutX, *(s16 *)g_BattleEffectClutY);
}
// The slot walk must be a pointer walk: the indexed form (&g_BattleEffectSlots[i])
// loses the biased base register gcc forms over the packet's byte fields and the
// body comes out two instructions short. stpBit is s16 because retail materialises
// the mask with li/or rather than ori, which only a signed 16-bit value produces.
void BattleEffectInitTextures(BattleEffectTimArchive *pArchive) {
    TIM_IMAGE tim;
    RECT rect; // unused: retail's frame has 8 bytes of slack under the TIM image
    BattleAction *pAction;
    BattleSlot *pSlot;
    BattleSlotPacket *pPacket;
    u16 *pPal;
    u16 u;
    u16 v;
    s16 stpBit;
    u8 shift;
    s32 i;

    // The sheet's palette is still the unshifted one until the first TIM fills it.
    shift = g_BattleEffectFrameV1[0] == 0;
    for (i = 0; i < 12; i++) {
        OpenTIM(pArchive->frameTims[i]);
        ReadTIM(&tim);
        g_BattleEffectFrameU[i] = *(u8 *)&tim.prect->x << 2;
        g_BattleEffectFrameV[i] = *(u16 *)&tim.prect->y;
        g_BattleEffectSheetCluts[i] = GetClut(tim.crect->x, tim.crect->y);
        LoadImage(tim.crect, tim.caddr);
        LoadImage(tim.prect, tim.paddr);
    }

    pAction = &g_BattleEffectActions[0];
    pAction->pFrameU = g_BattleEffectFrameU;
    pAction->pFrameV = g_BattleEffectFrameV;
    pAction->uSize = 0x26;
    pAction->vSize = 0x26;
    pAction->clut = 0;
    pAction->tpage = GetTPage(0, 1, 0x3C0, 0x100);
    pAction->frameCount = 0xC;
    pAction->yAccel = 0;
    pAction->sizeIndex = 0;

    OpenTIM(pArchive->action1Tim);
    ReadTIM(&tim);
    pPal = (u16 *)tim.caddr;
    *pPal = 0;
    stpBit = 0x8000;
    for (i = 1; i < 0x10; i++) {
        pPal[i] |= stpBit;
    }
    if (shift) {
        for (i = 0; i < 0x10; i++) {
            g_BattleEffectFrameV1[i] += *(u8 *)&tim.prect->y;
        }
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pAction = &g_BattleEffectActions[1];
    pAction->pFrameU = g_BattleEffectFrameU1;
    pAction->pFrameV = g_BattleEffectFrameV1;
    pAction->uSize = 0x1F;
    pAction->vSize = 0x1F;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0x10;
    pAction->yAccel = -2;
    pAction->sizeIndex = 0;

    OpenTIM(pArchive->action2Tim);
    ReadTIM(&tim);
    pPal = (u16 *)tim.caddr;
    *pPal = 0;
    stpBit = 0x8000;
    for (i = 1; i < 0x10; i++) {
        pPal[i] |= stpBit;
    }
    if (shift) {
        for (i = 0; i < 0xC; i++) {
            g_BattleEffectFrameV2[i] += *(u8 *)&tim.prect->y;
        }
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pAction = &g_BattleEffectActions[2];
    pAction->pFrameU = g_BattleEffectFrameU2;
    pAction->pFrameV = g_BattleEffectFrameV2;
    pAction->uSize = 0xF;
    pAction->vSize = 0xF;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0xC;
    pAction->yAccel = 0;
    pAction->sizeIndex = 1;

    // The light-beam action is the second one drawn on transparent texels.
    g_BattleEffectActions[3] = g_BattleEffectActions[1];
    g_BattleEffectActions[3].tpage = (g_BattleEffectActions[3].tpage & 0xFF9F) | 0x40;

    OpenTIM(pArchive->action4Tim);
    ReadTIM(&tim);
    if (shift) {
        for (i = 0; i < 0x10; i++) {
            g_BattleEffectFrameV4[i] += *(u8 *)&tim.prect->y;
        }
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    pAction = &g_BattleEffectActions[4];
    pAction->pFrameU = g_BattleEffectFrameU2;
    pAction->pFrameV = g_BattleEffectFrameV4;
    pAction->uSize = 0xF;
    pAction->vSize = 0xF;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0x10;
    pAction->yAccel = 0;
    pAction->sizeIndex = 2;

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        pPacket = &pSlot->packets[0];
        ((u8 *)&pPacket->tag)[3] = 9;
        *(u32 *)&pPacket->r = 0x2C808080;
        pPacket->code |= 2;
        pSlot->packets[1] = *pPacket;
        pSlot->active = 0;
        pSlot->frame = 0;
    }

    OpenTIM(pArchive->unk38);
    ReadTIM(&tim);
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    u = ((u16 *)tim.prect)[0];
    v = ((u16 *)tim.prect)[1];
    D_80092678 = u;
    D_8009267C = v;
    D_80092680 = GetClut(tim.crect->x, tim.crect->y);
    D_80092684 = GetTPage(0, 2, tim.prect->x, tim.prect->y);

    OpenTIM(pArchive->lineTim);
    ReadTIM(&tim);
    pPal = (u16 *)tim.caddr;
    *pPal = 0;
    stpBit = 0x8000;
    for (i = 1; i < 0x10; i++) {
        pPal[i] |= stpBit;
    }
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    g_BattleEffectLineTextureU = ((u16 *)tim.prect)[0] << 2 & 0xFF;
    g_BattleEffectLineTextureV = *(u8 *)&tim.prect->y;
    g_BattleEffectLineTextureClut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleEffectTpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    g_BattleEffectSpawnTick = 0x8000;
    *(u16 *)g_BattleEffectClutX = tim.crect->x;
    *(u16 *)g_BattleEffectClutY = tim.crect->y + 1;

    BattleInitSpriteEntryBuffers();
    BattleInitSpriteBuffers();
    BattleResetLineQuadQueue();
}




void BattleEffectUpdateSlots(void) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    s32 i;
    u32 tick;
    u32 queuedCount;

    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active != 0) {
            if (pSlot->frame == pSlot->frameCount) {
                pSlot->active = 0;
            } else {
                pSlot->frame++;
                if (pSlot->type == 0) {
                    pSlot->vy += pSlot->unk64;
                    pSlot->y += pSlot->vy;
                }
            }
        }
    }
    tick = g_BattleEffectSpawnTick;
    queuedCount = g_BattleLineQuadQueueCount;
    g_BattleLineQuadQueueCount = 0;
    g_BattleEffectSpawnTick = tick + 1;
    g_BattleLineQuadDrawCount = queuedCount;
}

void BattleEffectClearSlots(void) {
    u8 *pSlotBytes = (u8 *)g_BattleEffectSlots;
    s32 i = 0x3B;

    do {
        pSlotBytes[0x50] = 0;
        i--;
        pSlotBytes += 0x7C;
    } while (i >= 0);
}

// Draws every type 0 effect slot as a screen-aligned textured quad of one of three sizes.
void BattleEffectDrawSpriteSlots(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    SVECTOR *pVec;
    BattleSlot *pSlot;
    BattleAction *pAction;
    BattleSlotPacket *pPacket;
    u32 *pLink;
    u32 link;
    u32 value;
    s32 i;

    // The six quad corners are rotated once, for three sprite widths.
    *(s16 *)0x1F800014 = 0;
    gte_SetRotMatrixRows_gpr(pRotMatrix);

    ((SVECTOR *)(pScratch + 0x10))->vy = -0x60; ((SVECTOR *)(pScratch + 0x10))->vx = -0x60; pVec = (SVECTOR *)0x1F800010; gte_ldv0(pVec);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800030);

    ((SVECTOR *)0x1F800010)->vy = 0x60;
    pVec->vx = 0x60;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800040);

    ((SVECTOR *)0x1F800010)->vy = -0x48;
    pVec->vx = -0x48;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800050);

    ((SVECTOR *)0x1F800010)->vy = 0x48;
    pVec->vx = 0x48;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800060);

    ((SVECTOR *)0x1F800010)->vy = -0x20;
    pVec->vx = -0x20;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800070);

    ((SVECTOR *)0x1F800010)->vy = 0x20;
    pVec->vx = 0x20;
    gte_ldv0((SVECTOR *)0x1F800010);
    gte_mvmva(1, 0, 0, 3, 0);
    gte_stlvnl((void *)0x1F800080);

    gte_SetRotTransMatrix_gpr(pMatrix);

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            continue;
        }
        if (pSlot->type != 0) {
            continue;
        }
        pAction = (BattleAction *)pSlot->unk60;
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];

        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
        *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);

        // Widen the projected point by the pre-rotated corner of this size.
        switch (pAction->sizeIndex) {
        case 0:
            *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x30);
            *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x34);
            *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x38);
            *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x40);
            *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x44);
            *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x48);
            break;
        case 1:
            *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x50);
            *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x54);
            *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x58);
            *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x60);
            *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x64);
            *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x68);
            break;
        case 2:
            *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x70);
            *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x74);
            *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x78);
            *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x80);
            *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x84);
            *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x88);
            break;
        }

        gte_ldv01((SVECTOR *)(pScratch + 0x10), (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy01(&pPacket->x0, &pPacket->x3);
        gte_stsz2(pScratch + 0xB0);

        // The quad is the screen-aligned box of the two projected corners.
        pPacket->x1 = pPacket->x3;
        pPacket->y1 = pPacket->y0;
        pPacket->x2 = pPacket->x0;
        pPacket->y2 = pPacket->y3;

        pPacket->u0 = pAction->pFrameU[pSlot->frame - 1];
        pPacket->v0 = pAction->pFrameV[pSlot->frame - 1];
        pPacket->u1 = pPacket->u0 + pAction->uSize;
        pPacket->v1 = pPacket->v0;
        pPacket->u2 = pPacket->u0;
        pPacket->v2 = pPacket->v0 + pAction->vSize;
        pPacket->u3 = pPacket->u0 + pAction->uSize;
        pPacket->v3 = pPacket->v0 + pAction->vSize;
        if (pAction->clut == 0) {
            pPacket->clut = g_BattleEffectFrameCluts[pSlot->frame];
        }

        if (*(s32 *)(pScratch + 0xB0) >= 0x41) {
            *(s32 *)(pScratch + 0xB0) -= 0x40;
        }
        pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (s32)pOt);
        link = *pLink;
        value = (u32)pPacket & 0xFFFFFF;
        *pLink = value;
        *(u32 *)value = link | 0x09000000;
    }
}

void BattleEffectSetColor(Color4 *pColor) {
    g_BattleEffectColor = *pColor;
}

void BattleEffectAddSlot(SVector *pVec, s32 action) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    BattleAction *pAction;
    BattleSlotPacket *pPacket;
    s32 i;

    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == 0x3C) {
        return;
    }
    pSlot->active = 1;
    pAction = &g_BattleEffectActions[action];
    pSlot->type = 0;
    pSlot->frame = 0;
    pSlot->unk60 = (u32)pAction;
    pSlot->frameCount = pAction->frameCount;
    pSlot->unk64 = pAction->yAccel;
    pSlot->vy = 0;
    pSlot->x = pVec->vx;
    pSlot->y = pVec->vy;
    pSlot->z = pVec->vz;
    pPacket = &pSlot->packets[0];
    pPacket->tpage = pAction->tpage;
    if (action == 2) {
        pPacket->code &= 0xFE;
        pPacket->r = g_BattleEffectColor.r;
        pPacket->g = g_BattleEffectColorG;
        pPacket->b = g_BattleEffectColorB;
    } else {
        pPacket->code |= 1;
    }
    pPacket->clut = pAction->clut;
    pSlot->packets[1] = *pPacket;
}

// Draws the line quad (type 1) slots: a strip from the previous slot's far corners to this
// slot, or a stand-alone cross-section when there is no partner. `value` is the on-screen
// length, then the grey level, then the masked packet address: one variable, because
// separate ones change the register set. The rotation and translation loads are two
// macros inside the loop so that pMatrix stays in a register across SquareRoot0.
void BattleEffectDrawLineSlots(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    BattleSlot *pSlot;
    BattleSlot *pPartner;
    BattleSlotPacket *pPacket;
    s16 *pCorner;
    u32 *pLink;
    u32 link;
    s32 value;
    s32 i;
    s32 dx;
    s32 dy;
    s32 offsetX;
    s32 offsetY;
    s32 partnerSideOfLine;
    s32 cornerSideOfLine;
    SVECTOR *pV0;

    *(s16 *)0x1F800018 = 0;
    *(s16 *)0x1F80001C = 0;
    gte_SetRotMatrix_gpr(pMatrix);

    pSlot = g_BattleEffectSlots;
    for (i = 0, pV0 = (SVECTOR *)0x1F800010; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0 || pSlot->type != 1) {
            continue;
        }
        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];
        *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);
        gte_ldv0(pV0);
        gte_rtps();
        gte_stsxy(&pPacket->x0);

        pSlot->unk68 = pPacket->x0;
        pSlot->unk6A = pPacket->y0;
        pPartner = (BattleSlot *)pSlot->unk6C;
        if (pPartner != 0) {
            dx = (s16)pSlot->unk68 - (s16)pPartner->unk68;
            dy = (s16)pSlot->unk6A - (s16)pPartner->unk6A;
            pCorner = (s16 *)&pPartner->unk60;
            value = SquareRoot0(dx * dx + dy * dy);
            offsetX = dx * pSlot->halfWidth / value;
            offsetY = dy * pSlot->halfWidth / value;

            ((SVECTOR *)(pScratch + 0x10))->vz = 0;
            ((SVECTOR *)(pScratch + 0x10))->vy = -offsetX;
            ((SVECTOR *)(pScratch + 0x10))->vx = offsetY;
            gte_SetRotMatrixRows_gpr(pRotMatrix);
            gte_ldv0(pV0);
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x50);

            ((SVECTOR *)(pScratch + 0x10))->vy = offsetX;
            ((SVECTOR *)(pScratch + 0x10))->vx = -offsetY;
            gte_ldv0(pV0);
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x60);

            ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
            ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
            ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
            *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);
        } else {
            gte_SetRotMatrixRows_gpr(pRotMatrix);
            ((SVECTOR *)(pScratch + 0x18))->vy = -pSlot->halfWidth;
            gte_ldv0((SVECTOR *)(pScratch + 0x18));
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x50);

            ((SVECTOR *)(pScratch + 0x18))->vy = pSlot->halfWidth;
            gte_ldv0((SVECTOR *)(pScratch + 0x18));
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x60);
        }

        *(u16 *)(pScratch + 0x10) += *(s32 *)(pScratch + 0x50);
        *(u16 *)(pScratch + 0x12) += *(s32 *)(pScratch + 0x54);
        *(u16 *)(pScratch + 0x14) += *(s32 *)(pScratch + 0x58);
        *(u16 *)(pScratch + 0x20) += *(s32 *)(pScratch + 0x60);
        *(u16 *)(pScratch + 0x22) += *(s32 *)(pScratch + 0x64);
        *(u16 *)(pScratch + 0x24) += *(s32 *)(pScratch + 0x68);

        gte_SetRotMatrixRows_gpr(pMatrix);
        gte_SetTransMatrix_gpr(pMatrix);
        gte_ldv01(pV0, (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy01(&pPacket->x0, &pPacket->x1);
        gte_stsz2(pScratch + 0xB0);

        ((s16 *)&pSlot->unk60)[0] = pPacket->x0;
        ((s16 *)&pSlot->unk60)[1] = pPacket->y0;
        pSlot->unk64 = pPacket->x1;
        pSlot->vy = pPacket->y1;
        if (pSlot->unk6C == 0) {
            continue;
        }

        // Which side of the line through both ends this end's first corner is on decides
        // the winding of the partner's two corners.
        partnerSideOfLine = ((pCorner[5] - (s16)pSlot->unk6A) * ((s16 *)&pSlot->unk60)[0]) +
            (((s16)pSlot->unk68 - pCorner[4]) * ((s16 *)&pSlot->unk60)[1]) +
            pCorner[4] * (s16)pSlot->unk6A - (s16)pSlot->unk68 * pCorner[5];
        cornerSideOfLine = ((pCorner[5] - (s16)pSlot->unk6A) * pCorner[0]) +
            (((s16)pSlot->unk68 - pCorner[4]) * pCorner[1]) +
            pCorner[4] * (s16)pSlot->unk6A - (s16)pSlot->unk68 * pCorner[5];
        if (partnerSideOfLine * cornerSideOfLine > 0) {
            pPacket->x2 = pCorner[0];
            pPacket->y2 = pCorner[1];
            pPacket->x3 = pCorner[2];
            pPacket->y3 = pCorner[3];
        } else {
            pPacket->x3 = pCorner[0];
            pPacket->y3 = pCorner[1];
            pPacket->x2 = pCorner[2];
            pPacket->y2 = pCorner[3];
        }

        value = 0x40 - pSlot->frame * 8;
        pPacket->r = value;
        pPacket->g = value;
        pPacket->b = value;

        pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (s32)pOt);
        link = *pLink;
        value = (u32)pPacket & 0xFFFFFF;
        *pLink = value;
        *(u32 *)value = link | 0x09000000;
    }
}

// The type-1 (line quad) slot's creation: retail materialises the 1 for `active` through a
// local of its own (a plain `pSlot->active = 1;` re-ranks the whole tail's caller-saved
// set and costs 3.2 points) and reads g_BattleFrameCounter straight into the store.
void BattleEffectAddLineSlot(s32 side, VECTOR *pVec, u32 key, s32 widthIndex) {
    BattleSlot *pSlot;
    BattleSlot *pEntry;
    BattleSlotPacket *pPacket;
    u16 clutId;
    s32 u;
    s32 v;
    s32 i;

    pEntry = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0) {
            if (pEntry->key == key) {
                if (pEntry->drawFlags == g_BattleFrameCounter) {
                    return;
                }
            }
        }
    }

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == 0x3C) {
        return;
    }

    u = g_BattleEffectClutX[0] * 4 + 8;
    pPacket = &pSlot->packets[0];
    u = u + side * 4;
    pPacket->u3 = u;
    pPacket->u2 = u;
    pPacket->u1 = u;
    pPacket->u0 = u;
    v = g_BattleEffectClutY[0];
    pPacket->v3 = v;
    pPacket->v2 = v;
    pPacket->v1 = v;
    pPacket->v0 = v;
    pPacket->tpage = g_BattleEffectTpage;
    clutId = g_BattleEffectClutId;
    pPacket->code &= 0xFE;
    pPacket->clut = clutId;
    pSlot->packets[1] = *pPacket;

    pSlot->frameCount = 7;
    pSlot->type = 1;
    v = 1;
    pSlot->active = v;
    pSlot->frame = 0;
    pSlot->x = pVec->vx;
    pSlot->y = pVec->vy;
    pSlot->z = pVec->vz;
    pSlot->drawFlags = g_BattleFrameCounter;
    pSlot->key = key;
    pSlot->unk6C = 0;
    pSlot->unk70 = g_BattleEffectSpawnTick;
    pSlot->halfWidth = g_BattleEffectHalfWidths[widthIndex];

    pEntry = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0 && pEntry->key == key && pEntry != pSlot && pEntry->type == 1 && pEntry->unk70 == (u16)(g_BattleEffectSpawnTick - 1)) {
            pSlot->unk6C = (u32)pEntry;
        }
    }
}

// Draws the beam (type 2) slots: a quad from this slot's two ends to the partner slot's,
// fading with age. `value` is one variable for the grey level and the masked packet
// address: two would leave the grey level in $v0 and shift the whole register set. The
// scratch halves are written as SVECTOR members so the draw-buffer index load can be
// scheduled above the stores.
void BattleEffectDrawBeamSlots(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    BattleSlot *pSlot;
    BattleSlotPacket *pPacket;
    u32 *pLink;
    u32 link;
    u32 value;
    s32 i;
    SVECTOR *pV0;
    SVECTOR *pV1;

    gte_SetRotMatrix_gpr(pMatrix);
    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0 || pSlot->type != 2 || pSlot->unk60 == 0) {
            continue;
        }
        pV0 = (SVECTOR *)0x1F800010;
        pV1 = (SVECTOR *)0x1F800018;
        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->x - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->z - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x18))->vx = pSlot->unk64 - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x18))->vy = pSlot->vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x18))->vz = pSlot->unk68 - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x20))->vx = ((BattleSlot *)pSlot->unk60)->x - *(s32 *)(pScratch + 0x00);
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];
        ((SVECTOR *)(pScratch + 0x20))->vy = ((BattleSlot *)pSlot->unk60)->y - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x20))->vz = ((BattleSlot *)pSlot->unk60)->z - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x28))->vx = ((BattleSlot *)pSlot->unk60)->unk64 - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x28))->vy = ((BattleSlot *)pSlot->unk60)->vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x28))->vz = ((BattleSlot *)pSlot->unk60)->unk68 - *(s32 *)(pScratch + 0x08);

        gte_ldv3(pV0, pV1, (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy3(&pPacket->x0, &pPacket->x1, &pPacket->x2);
        gte_stsz(pScratch + 0xB0);
        gte_ldv0((SVECTOR *)(pScratch + 0x28));
        gte_rtps();
        gte_stsxy(&pPacket->x3);

        value = 0x40 - pSlot->frame * 8;
        pPacket->r = value;
        pPacket->g = value;
        pPacket->b = value;

        pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (s32)pOt);
        link = *pLink;
        value = (u32)pPacket & 0xFFFFFF;
        *pLink = value;
        *(u32 *)value = link | 0x09000000;
    }
}

s32 BattleEffectPackKey(s32 side, s32 partIndex, s32 vertexIndex, s32 tag) {
    return (tag & 0x7F) | ((side << 7) & 0x80) | (partIndex << 24) | ((vertexIndex << 8) & 0xFFFF00);
}

// The beam (type 2) view of a slot's 0x6C..0x73: draw flags at 0x6C and the pair's key at 0x70.
typedef struct {
    /* 0x00 */ u8 pad0[0x6C];
    /* 0x6C */ s16 drawFlags;
    /* 0x6E */ u16 pad6E;
    /* 0x70 */ u32 key;
} BattleBeamSlot;

// Adds a beam end: nothing if this key already has a slot from this pass, else a new type 2
// slot that links to the previous tick's slot of the same key. The key is written through
// the struct view: written as a cast store, the scheduler hoists it above the v stores.
void BattleEffectAddBeamSlot(s32 side, VECTOR *pStart, VECTOR *pEnd, u32 key) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    BattleSlot *pEntry = g_BattleEffectSlots;
    BattleSlotPacket *pPacket;
    u16 prevTick;
    s32 u;
    s32 endZ;
    s32 tick;
    s32 v;
    s32 i;

    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0) {
            if (((BattleBeamSlot *)pEntry)->key == key) {
                if (((BattleBeamSlot *)pEntry)->drawFlags == g_BattleFrameCounter) {
                    return;
                }
            }
        }
    }

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == 0x3C) {
        return;
    }

    pSlot->frameCount = 7;
    pSlot->type = 2;
    pSlot->active = 1;
    pSlot->frame = 0;
    pSlot->x = pStart->vx;
    pSlot->y = pStart->vy;
    pSlot->z = pStart->vz;
    ((BattleBeamSlot *)pSlot)->drawFlags = g_BattleFrameCounter;
    pSlot->unk64 = pEnd->vx;
    pPacket = &pSlot->packets[0];
    u = g_BattleEffectClutX[0] * 4 + 8;
    pSlot->vy = pEnd->vy;
    endZ = pEnd->vz;
    tick = g_BattleEffectSpawnTick;
    u += side * 4;

    pPacket->u3 = u;
    pPacket->u2 = u;
    pPacket->u1 = u;
    pPacket->u0 = u;
    v = g_BattleEffectClutY[0];
    pPacket->v3 = v;
    pPacket->v2 = v;
    pPacket->v1 = v;
    pPacket->v0 = v;

    ((BattleBeamSlot *)pSlot)->key = key;
    pSlot->unk60 = 0;
    pSlot->unk6A = tick;
    pSlot->unk68 = endZ;
    pPacket->tpage = g_BattleEffectTpage;
    pPacket->clut = g_BattleEffectClutId;
    pPacket->code &= 0xFE;
    pSlot->packets[1] = *pPacket;

    prevTick = g_BattleEffectSpawnTick - 1;
    pEntry = g_BattleEffectSlots;
    for (i = 0; i < 0x3C; i++, pEntry++) {
        if (pEntry->active != 0 && ((BattleBeamSlot *)pEntry)->key == key && pEntry != pSlot && pEntry->type == 2 && pEntry->unk6A == prevTick) {
            pSlot->unk60 = (u32)pEntry;
        }
    }
}

void BattleDrawSpriteEntries(u32 *pOt);

void BattleEffectQueueMatrixPrims(MATRIX *pMat, s32 pOt) {
    MATRIX transposed;

    *(VECTOR *)PSX_SCRATCH = g_BattleViewOrigin;
    TransposeMatrix(pMat, &transposed);
    BattleEffectDrawSpriteSlots(pMat, &transposed, pOt);
    BattleEffectDrawLineSlots(pMat, &transposed, pOt);
    BattleEffectDrawBeamSlots(pMat, NULL, pOt);
    gte_SetRotMatrix_gpr(pMat);
    BattleDrawSpriteEntries(pOt);
    BattleDrawParticleSlots(pOt);
    BattleDrawLineQuads(pOt);
}

void BattleEffectQueuePrims(s32 pOt) {
    *(VECTOR *)PSX_SCRATCH = g_BattleViewOrigin;
    BattleDrawLineQuads(pOt);
}

/*
Best attempt: objdiff 76.82%. Retail computes (vx - 0x18) INSIDE the modulo's
divide sequence (mult; lhu vx; addiu -0x18; mfhi; ...; addu), i.e. the load and
the subtract are emitted before mfhi; every shape tried puts the addiu after the
whole `rand() % 0x30` expansion. Tried: `vx - 0x18 + rand() % 0x30` (73.11%),
`vx + rand() % 0x30 - 0x18` (76.82%), `(s16)(vx - 0x18) + rand() % 0x30` (76.82%,
the cast is folded away), a `u16 v = pVec->vx` temp (65.42%), and two statements
per field (74.65%, the load then hoists above the call). Same under gcc-2.6.0 and
gcc-2.7.2-cdk. Not run through the permuter yet.
void BattleEffectJitterSVector(SVector *pVec) {
    pVec->vx = (s16)(pVec->vx - 0x18) + rand() % 0x30;
    pVec->vy = (s16)(pVec->vy - 0x18) + rand() % 0x30;
    pVec->vz = (s16)(pVec->vz - 0x18) + rand() % 0x30;
}
*/

void BattleEffectJitterSVector(SVector *pVec) {
    u8 offset = 0x18;

    pVec->vx = (pVec->vx - offset) + rand() % 0x30;
    pVec->vy = (pVec->vy - offset) + rand() % 0x30;
    pVec->vz = (pVec->vz - offset) + rand() % 0x30;
}

// s32, not void: retail keeps a nop in the switch guard's delay slot, which gcc
// 2.7.2 only emits for a non-void return type.
s32 BattleEffectAddSlotFromVector(VECTOR *pVec, s32 action) {
    SVector vec;

    vec.vx = pVec->vx;
    vec.vy = pVec->vy;
    vec.vz = pVec->vz;
    switch (action) {
    case 8:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 0:
        BattleEffectAddSlot(&vec, 0);
        break;
    case 9:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 1:
        BattleEffectAddSlot(&vec, 1);
        break;
    case 10:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 2:
        BattleEffectAddSlot(&vec, 2);
        break;
    case 11:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 3:
        BattleEffectAddSlot(&vec, 3);
        break;
    case 12:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case 4:
        BattleEffectAddSlot(&vec, 4);
        break;
    }
}

s32 BattleEffectIsTwoVertexType(s32 effectType) {
    if (effectType < 0x10) {
        return 0;
    }
    return effectType < 0x20;
}

void BattleEffectJitterVector(VECTOR *pSrc, VECTOR *pDst) {
    pDst->vx = pSrc->vx + rand() % 64 - 32;
    pDst->vy = pSrc->vy + rand() % 64 - 32;
    pDst->vz = pSrc->vz + rand() % 64 - 32;
}

void BattleEffectQueueLineQuads(VECTOR *pA, VECTOR *pB, s32 type) {
    VECTOR pos;
    VECTOR step;
    VECTOR prev;
    VECTOR jittered;
    u8 color[3];
    s32 i;
    s32 j;
    s32 u;

    step = *pB;
    step.vx -= pA->vx;
    step.vy -= pA->vy;
    step.vz -= pA->vz;
    BattleVectorLength((s32 *)&step);
    step.vx /= 7;
    step.vy /= 7;
    step.vz /= 7;
    for (i = 0; i < 3; i++) {
        pos = *pA;
        prev = *pA;
        for (j = 0; j < 7; j++) {
            pos.vx += step.vx;
            pos.vy += step.vy;
            pos.vz += step.vz;
            BattleEffectJitterVector(&pos, &jittered);
            switch (type) {
            case 0:
                color[0] = rand() & 0x3F;
                color[1] = rand() % 191 + 0x40;
                color[2] = 0xFF;
                break;
            case 1:
                u = rand() % 256 + 0x40;
                if (u < 0x100) {
                    color[1] = u;
                } else {
                    color[1] = 0xFF;
                }
                color[0] = color[1] = color[1];
                color[2] = u / 3;
                break;
            case 2:
                if (j & 1) {
                    color[2] = 0xFF;
                    color[1] = 0xFF;
                    color[0] = 0xFF;
                } else {
                    color[0] = 0xFF;
                    color[2] = 0;
                    color[1] = 0;
                }
                break;
            }
            if (j != 6) {
                BattleQueueLineQuad((s32 *)&prev, (s32 *)&jittered, color);
            } else {
                BattleQueueLineQuad((s32 *)&prev, (s32 *)pB, color);
            }
            prev = jittered;
        }
    }
}
void BattleEffectQueueLineByType(s32 pA, s32 pB, s32 type) {
    switch (type) {
    case 0x11:
        BattleEffectQueueLineQuads(pA, pB, 0);
        break;
    case 0x12:
        BattleEffectQueueLineQuads(pA, pB, 1);
        break;
    case 0x13:
        BattleEffectQueueLineQuads(pA, pB, 2);
        break;
    }
}

void BattleInitSpriteEntryBuffers(void) {
    BattleSpriteEntry *pEntry;
    s32 i;

    g_BattleSpriteEntries = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattleSpriteEntry), 0);
    g_BattleSpritePrimTemplates[0] = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattlePrimTemplate), 0);
    g_BattleSpritePrimTemplates[1] = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattlePrimTemplate), 0);
    pEntry = (BattleSpriteEntry *)g_BattleSpriteEntries;
    for (i = 0; i < BATTLE_SPRITE_ENTRY_MAX; i++) {
        g_BattleSpritePrimTemplates[0][i].len = 2;
        g_BattleSpritePrimTemplates[0][i].colorCode = 0x6880B0F0;
        g_BattleSpritePrimTemplates[1][i].len = 2;
        g_BattleSpritePrimTemplates[1][i].colorCode = 0x6880B0F0;
        pEntry->z = 0;
        pEntry->y = 0;
        pEntry->x = 0;
        pEntry->life = 0;
        pEntry->z = 0;
        pEntry->x = 0;
        pEntry++;
    }
}



void BattleSpawnSpriteEntries(VECTOR *pSrc, s32 count) {
    BattleSpriteEntry *pEntry = (BattleSpriteEntry *)g_BattleSpriteEntries;
    u16 vx;
    u16 vz;
    s32 xShifted;
    s32 zShifted;
    s32 row;
    s32 col;
    u16 groundY;
    s32 index;
    s32 i;

    for (i = 0; i < 0xFB; i++, pEntry++) {
        if (count == 0) {
            break;
        }
        if (pEntry->life == 0) {
            vx = pSrc->vx - 32 + rand() % 64;
            pEntry->x = vx;
            xShifted = vx << 16;
            vz = pSrc->vz - 32 + rand() % 64;
            pEntry->z = vz;
            zShifted = vz << 16;
            col = xShifted >> 24;
            row = (zShifted >> 24) << 7;
            index = row + col;
            groundY = *(u16 *)(g_BattleGridCells + index * 4);
            pEntry->groundY = groundY;
            pEntry->y = groundY;
            pEntry->vy = -(rand() % 10 + 10);
            pEntry->life = 0x14;
            count--;
        }
    }
}

void BattleDrawSpriteEntries(u32 *pOt) {
    BattlePrimTemplate *pTemplate;
    BattleSpriteEntry *pEntry;
    u8 *pScratch = (u8 *)0x1F800000;
    u32 *pLink;
    s32 camX;
    s32 camY;
    s32 camZ;
    u32 link;
    u32 value;
    s32 buffer;
    s32 i;
    s32 loadedCount;

    camX = *(s32 *)(pScratch + 0x00);
    camY = *(s32 *)(pScratch + 0x04);
    camZ = *(s32 *)(pScratch + 0x08);
    buffer = g_BattleDrawBufferIndex;
    pEntry = (BattleSpriteEntry *)(g_BattleSpriteEntries + buffer * sizeof(BattleSpriteEntry));
    pTemplate = (BattlePrimTemplate *)g_BattleSpritePrimTemplates[buffer];
    loadedCount = 0;
    for (i = buffer; i < 0xFC; i += 2, pEntry += 2) {
        if (pEntry->life == 0) {
            continue;
        }
        *(s16 *)(pScratch + 0x10) = pEntry->x - camX;
        *(s16 *)(pScratch + 0x12) = pEntry->y - camY;
        *(s16 *)(pScratch + 0x14) = pEntry->z - camZ;
        if (loadedCount == 0) {
            gte_ldv0((SVECTOR *)(pScratch + 0x10));
            loadedCount = 1;
        } else if (loadedCount == 1) {
            gte_ldv1((SVECTOR *)(pScratch + 0x10));
            loadedCount = 2;
        } else {
            gte_ldv2((SVECTOR *)(pScratch + 0x10));
            gte_rtpt();
            loadedCount = 0;
            gte_stsxy3(&pTemplate[0].x, &pTemplate[1].x, &pTemplate[2].x);
            gte_stsz1(pScratch + 0xB0);
            pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt);
            link = *pLink;
            value = (u32)&pTemplate[0];
            value &= 0xFFFFFF;
            *pLink = value;
            link |= 0x02000000;
            *(u32 *)value = link;
            gte_stsz2(pScratch + 0xB0);
            pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt);
            link = *pLink;
            value = (u32)&pTemplate[1];
            value &= 0xFFFFFF;
            *pLink = value;
            link |= 0x02000000;
            *(u32 *)value = link;
            gte_stsz(pScratch + 0xB0);
            pLink = (u32 *)((*(s32 *)(pScratch + 0xB0) >> 4) * 4 + (u32)pOt);
            link = *pLink;
            value = (u32)&pTemplate[2];
            value &= 0xFFFFFF;
            *pLink = value;
            link |= 0x02000000;
            *(u32 *)value = link;
            pTemplate += 3;
        }
        pEntry->y += pEntry->vy;
        value = pEntry->y;
        if ((s16)value >= pEntry->groundY) {
            pEntry->life = 0;
        }
        pEntry->vy += 2;
    }
}








void BattleInitSpriteBuffers(void) {
    u8 *pTemplateBuf;
    BattleSpriteSlot *pSlot;
    BattlePrimTemplate16 *pTemplate;
    s32 i;

    g_BattleParticleSlots = HeapAlloc(0x1950, 0);
    pTemplateBuf = HeapAlloc(0x21C0, 0);
    g_BattleSpritePrimBuffers = pTemplateBuf;
    g_BattleSpritePrimBufferCopy = HeapAlloc(0x21C0, 0);
    pSlot = (BattleSpriteSlot *)g_BattleParticleSlots;
    pTemplate = (BattlePrimTemplate16 *)pTemplateBuf;
    for (i = 0; i < 0x21C; i++, pSlot++, pTemplate++) {
        pTemplate->len = 3;
        pTemplate->colorCode = 0x60FFD0A0;
        pTemplate->w = rand() % 3 + 2;
        pTemplate->h = rand() % 3 + 2;
        pSlot->z = 0;
        pSlot->y = 0;
        pSlot->x = 0;
        pSlot->life = 0;
        pSlot->vz = 0;
        pSlot->vy = 0;
        pSlot->vx = 0;
    }
    func_800732AC(g_BattleSpritePrimBufferCopy, g_BattleSpritePrimBuffers, 0x21C0);
}


// Spawns debris at pA unless both ends have vy below 0x81: at most one particle per 6 units of
// distance to pB, thrown along the line across pA -> pB and up by the height difference.
void BattleSpawnParticleSlots(VECTOR *pA, VECTOR *pB) {
    VECTOR vec;
    BattleSpriteSlot *pSlot;
    s32 nx;
    s32 nz;
    u32 life;
    s32 heightDiff;
    s32 spread;
    s32 spawnCount;
    s32 speed;
    s32 baseSpeed;
    s32 i;

    if (pA->vy < 0x81 && pB->vy < 0x81) {
        return;
    }

    pSlot = (BattleSpriteSlot *)g_BattleParticleSlots;
    vec.vz = pB->vx - pA->vx;
    vec.vx = pA->vz - pB->vz;
    vec.vy = pA->vy - pB->vy;

    spawnCount = BattleVectorLength((s32 *)&vec) / 6;
    if (spawnCount <= 0) {
        spawnCount = 1;
    }
    vec.vy = 0x1000;
    spread = BattleVectorLength2D((s32 *)&vec);
    if (spread < 0x10) {
        spread = 0;
    }
    if (vec.vz != 0 || vec.vx != 0) {
        VectorNormal(&vec, &vec);
        nx = vec.vx;
        nz = vec.vz;
    }

    heightDiff = __builtin_abs(pA->vy - pB->vy);
    life = heightDiff / 3 + 1;
    if (life >= 0x79) {
        life = 0x78;
    }

    for (i = 0; i < 0x218; i++, pSlot++) {
        if (spawnCount == 0) {
            break;
        }
        if (pSlot->life == 0) {
            if (spread != 0) {
                speed = rand() % 0x1000;
                baseSpeed = spread / 7;
                if (rand() & 1) {
                    pSlot->vx = (nx * speed >> 14) + baseSpeed;
                    pSlot->vz = (nz * speed >> 14) + baseSpeed;
                } else {
                    pSlot->vx = -(nx * speed >> 14) - baseSpeed;
                    pSlot->vz = -(nz * speed >> 14) - baseSpeed;
                }
            } else {
                pSlot->vx = (rand() & 0xF) - 8;
                pSlot->vz = (rand() & 0xF) - 8;
            }
            if (heightDiff >= 9) {
                pSlot->vy = -(rand() % (heightDiff / 2)) + 1;
                pSlot->life = life;
            } else {
                pSlot->vy = -4;
                pSlot->life = 0x14;
            }
            pSlot->x = (s16)(pA->vx - 0x10) + rand() % 32 + pSlot->vx * 2;
            pSlot->z = (s16)(pA->vz - 0x10) + rand() % 32 + pSlot->vz * 2;
            pSlot->y = -0x10;
            spawnCount--;
        }
    }
}


