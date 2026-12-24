#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/memory.h"
#include "battling/model.h"
#include "battling/particle.h"
#include "battling/effect.h"
#include "battling/hud.h"
#include "battling/actor.h"
#include "psyq/rand.h"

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
    /* 0x12 */ u16 pad12;
} BattleAction; // Size: 0x14

// An effect slot. The type says which of the three states below it keeps.
#define BATTLE_EFFECT_POOL_SIZE 60    // the slots of g_BattleEffectSlots
#define BATTLE_EFFECT_SLOT_SPRITE 0 // an animated sprite at one point
#define BATTLE_EFFECT_SLOT_LINE 1   // a point of a trail, joined to the previous tick's point
#define BATTLE_EFFECT_SLOT_BEAM 2   // an edge of a trail, joined to the previous tick's edge
// The colouring of BattleEffectQueueLineQuads' jagged lines.
#define BATTLE_BOLT_COLOR_BLUE 0
#define BATTLE_BOLT_COLOR_YELLOW 1
#define BATTLE_BOLT_COLOR_RED_WHITE 2
// How far into the speck and debris tables the loops go, short of the tables' sizes.
#define BATTLE_SPRITE_ENTRY_SPAWN_LIMIT 251
#define BATTLE_SPRITE_ENTRY_DRAW_LIMIT 252

struct BattleSlot;

typedef struct {
    /* 0x0 */ BattleAction *pAction;
    /* 0x4 */ u16 yAccel;
    /* 0x6 */ u16 vy;
} BattleSpriteState; // Size: 0x8

typedef struct {
    // The two projected corners of this end of the quad, then the projected point itself.
    /* 0x00 */ s16 x0;
    /* 0x02 */ s16 y0;
    /* 0x04 */ s16 x1;
    /* 0x06 */ s16 y1;
    /* 0x08 */ s16 screenX;
    /* 0x0A */ s16 screenY;
    /* 0x0C */ struct BattleSlot *pPartner; // the previous tick's slot of the same key
    /* 0x10 */ u16 spawnTick;
    /* 0x12 */ s16 spawnFrame; // g_BattleFrameCounter at creation, to spot a duplicate in the same pass
    /* 0x14 */ s32 halfWidth; // perpendicular offset of the quad's two sides, g_BattleEffectHalfWidths[effect]
    /* 0x18 */ u32 key; // BattleEffectPackKey of the vertex the trail follows
} BattleLineState; // Size: 0x1C

typedef struct {
    /* 0x00 */ struct BattleSlot *pPartner;
    /* 0x04 */ u16 endX; // the edge runs from the slot's position to here
    /* 0x06 */ u16 endY;
    /* 0x08 */ u16 endZ;
    /* 0x0A */ u16 spawnTick;
    /* 0x0C */ s16 spawnFrame;
    /* 0x10 */ u32 key;
} BattleBeamState; // Size: 0x14

typedef struct BattleSlot {
    /* 0x00 */ POLY_FT4 packets[2];
    /* 0x50 */ u8 active;
    /* 0x51 */ s8 frame;
    /* 0x52 */ u8 frameCount;
    /* 0x53 */ u8 type;
    /* 0x54 */ SVECTOR position;
    /* 0x5C */ u8 unk5C[0x4];
    /* 0x60 */ union {
        BattleSpriteState sprite;
        BattleLineState line;
        BattleBeamState beam;
    } state;
} BattleSlot; // Size: 0x7C

extern BattleSlot g_BattleEffectSlots[];
extern BattleAction g_BattleEffectActions[];
extern CVECTOR g_BattleEffectColor;
extern u32 g_BattleEffectSpawnTick;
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

extern TILE_1 *g_BattleSpritePrimTemplates[];
extern u8 g_BattleDrawBufferIndex;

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
extern u16 g_BattleEffectSubtractTextureU;
extern u16 g_BattleEffectSubtractTextureV;
extern u16 g_BattleEffectSubtractTextureClut;
extern u16 g_BattleEffectSubtractTextureTpage;
extern u16 g_BattleEffectLineTextureU;
extern u16 g_BattleEffectLineTextureV;
extern u16 g_BattleEffectLineTextureClut;
extern void BattleInitSpriteBuffers(void);
extern void BattleResetLineQuadQueue(void);

extern void BattleEffectJitterSVector(SVECTOR *pVec);
extern void BattleEffectQueueLineQuads(VECTOR *pA, VECTOR *pB, s32 type);
extern void BattleCopyWords(void *, void *, s32);

void BattleEffectUploadClut(CVECTOR *pColor0, CVECTOR *pColor1) {
    s32 r;
    s32 b;
    s32 g;

    r = pColor0->r - 0x80;
    g = pColor0->g - 0x80;
    b = pColor0->b - 0x80;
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

    r = pColor1->r - 0x80;
    g = pColor1->g - 0x80;
    b = pColor1->b - 0x80;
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
void BattleEffectInitTextures(BattleTextureArchive *pArchive) {
    TIM_IMAGE tim;
    RECT rect; // unused: retail's frame has 8 bytes of slack under the TIM image
    BattleAction *pAction;
    BattleSlot *pSlot;
    POLY_FT4 *pPacket;
    u16 *pPal;
    u16 u;
    u16 v;
    s16 stpBit;
    u8 shift;
    s32 i;

    // The sheet's palette is still the unshifted one until the first TIM fills it.
    shift = g_BattleEffectFrameV1[0] == 0;
    for (i = 0; i < 12; i++) {
        OpenTIM(pArchive->pEffectFrameTims[i]);
        ReadTIM(&tim);
        g_BattleEffectFrameU[i] = *(u8 *)&tim.prect->x << 2;
        g_BattleEffectFrameV[i] = *(u16 *)&tim.prect->y;
        g_BattleEffectSheetCluts[i] = GetClut(tim.crect->x, tim.crect->y);
        LoadImage(tim.crect, tim.caddr);
        LoadImage(tim.prect, tim.paddr);
    }

    pAction = &g_BattleEffectActions[BATTLE_EFFECT_SHEET_HIT];
    pAction->pFrameU = g_BattleEffectFrameU;
    pAction->pFrameV = g_BattleEffectFrameV;
    pAction->uSize = 0x26;
    pAction->vSize = 0x26;
    pAction->clut = 0;
    pAction->tpage = GetTPage(0, 1, 0x3C0, 0x100);
    pAction->frameCount = 0xC;
    pAction->yAccel = 0;
    pAction->sizeIndex = 0;

    OpenTIM(pArchive->pEffectAction1Tim);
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
    pAction = &g_BattleEffectActions[BATTLE_EFFECT_SHEET_RISING];
    pAction->pFrameU = g_BattleEffectFrameU1;
    pAction->pFrameV = g_BattleEffectFrameV1;
    pAction->uSize = 0x1F;
    pAction->vSize = 0x1F;
    pAction->clut = GetClut(tim.crect->x, tim.crect->y);
    pAction->tpage = GetTPage(0, 1, tim.prect->x, tim.prect->y);
    pAction->frameCount = 0x10;
    pAction->yAccel = -2;
    pAction->sizeIndex = 0;

    OpenTIM(pArchive->pEffectAction2Tim);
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
    pAction = &g_BattleEffectActions[BATTLE_EFFECT_SHEET_TINTED];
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
    g_BattleEffectActions[BATTLE_EFFECT_SHEET_RISING_SUBTRACT] = g_BattleEffectActions[BATTLE_EFFECT_SHEET_RISING];
    g_BattleEffectActions[BATTLE_EFFECT_SHEET_RISING_SUBTRACT].tpage = (g_BattleEffectActions[BATTLE_EFFECT_SHEET_RISING_SUBTRACT].tpage & 0xFF9F) | 0x40;

    OpenTIM(pArchive->pEffectAction4Tim);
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
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        pPacket = &pSlot->packets[0];
        setlen(pPacket, 9);
        *(u32 *)&pPacket->r0 = 0x2C808080;
        pPacket->code |= 2;
        pSlot->packets[1] = *pPacket;
        pSlot->active = 0;
        pSlot->frame = 0;
    }

    OpenTIM(pArchive->pShadowTim);
    ReadTIM(&tim);
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    u = ((u16 *)tim.prect)[0];
    v = ((u16 *)tim.prect)[1];
    g_BattleEffectSubtractTextureU = u;
    g_BattleEffectSubtractTextureV = v;
    g_BattleEffectSubtractTextureClut = GetClut(tim.crect->x, tim.crect->y);
    g_BattleEffectSubtractTextureTpage = GetTPage(0, 2, tim.prect->x, tim.prect->y);

    OpenTIM(pArchive->pEffectLineTim);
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

    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active != 0) {
            if (pSlot->frame == pSlot->frameCount) {
                pSlot->active = 0;
            } else {
                pSlot->frame++;
                if (pSlot->type == BATTLE_EFFECT_SLOT_SPRITE) {
                    pSlot->state.sprite.vy += pSlot->state.sprite.yAccel;
                    pSlot->position.vy += pSlot->state.sprite.vy;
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
    BattleSlot *pSlot = g_BattleEffectSlots;
    s32 i;

    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        pSlot->active = 0;
    }
}

// Draws every type 0 effect slot as a screen-aligned textured quad of one of three sizes.
void BattleEffectDrawSpriteSlots(MATRIX *pMatrix, MATRIX *pRotMatrix, u32 *pOt) {
    u8 *pScratch = (u8 *)0x1F800000;
    SVECTOR *pVec;
    BattleSlot *pSlot;
    BattleAction *pAction;
    POLY_FT4 *pPacket;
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
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active == 0) {
            continue;
        }
        if (pSlot->type != BATTLE_EFFECT_SLOT_SPRITE) {
            continue;
        }
        pAction = pSlot->state.sprite.pAction;
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];

        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->position.vx - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->position.vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->position.vz - *(s32 *)(pScratch + 0x08);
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

void BattleEffectSetColor(CVECTOR *pColor) {
    g_BattleEffectColor = *pColor;
}

void BattleEffectAddSlot(SVECTOR *pVec, s32 action) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    BattleAction *pAction;
    POLY_FT4 *pPacket;
    s32 i;

    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == BATTLE_EFFECT_POOL_SIZE) {
        return;
    }
    pSlot->active = 1;
    pAction = &g_BattleEffectActions[action];
    pSlot->type = BATTLE_EFFECT_SLOT_SPRITE;
    pSlot->frame = 0;
    pSlot->state.sprite.pAction = pAction;
    pSlot->frameCount = pAction->frameCount;
    pSlot->state.sprite.yAccel = pAction->yAccel;
    pSlot->state.sprite.vy = 0;
    pSlot->position.vx = pVec->vx;
    pSlot->position.vy = pVec->vy;
    pSlot->position.vz = pVec->vz;
    pPacket = &pSlot->packets[0];
    pPacket->tpage = pAction->tpage;
    if (action == BATTLE_EFFECT_SHEET_TINTED) {
        pPacket->code &= 0xFE;
        pPacket->r0 = g_BattleEffectColor.r;
        pPacket->g0 = g_BattleEffectColor.g;
        pPacket->b0 = g_BattleEffectColor.b;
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
    POLY_FT4 *pPacket;
    BattleLineState *pCorner;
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
    for (i = 0, pV0 = (SVECTOR *)0x1F800010; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active == 0 || pSlot->type != BATTLE_EFFECT_SLOT_LINE) {
            continue;
        }
        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->position.vx - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->position.vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->position.vz - *(s32 *)(pScratch + 0x08);
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];
        *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);
        gte_ldv0(pV0);
        gte_rtps();
        gte_stsxy(&pPacket->x0);

        pSlot->state.line.screenX = pPacket->x0;
        pSlot->state.line.screenY = pPacket->y0;
        pPartner = pSlot->state.line.pPartner;
        if (pPartner != NULL) {
            dx = pSlot->state.line.screenX - pPartner->state.line.screenX;
            dy = pSlot->state.line.screenY - pPartner->state.line.screenY;
            pCorner = &pPartner->state.line;
            value = SquareRoot0(dx * dx + dy * dy);
            offsetX = dx * pSlot->state.line.halfWidth / value;
            offsetY = dy * pSlot->state.line.halfWidth / value;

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

            ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->position.vx - *(s32 *)(pScratch + 0x00);
            ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->position.vy - *(s32 *)(pScratch + 0x04);
            ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->position.vz - *(s32 *)(pScratch + 0x08);
            *(SVECTOR *)(pScratch + 0x20) = *(SVECTOR *)(pScratch + 0x10);
        } else {
            gte_SetRotMatrixRows_gpr(pRotMatrix);
            ((SVECTOR *)(pScratch + 0x18))->vy = -pSlot->state.line.halfWidth;
            gte_ldv0((SVECTOR *)(pScratch + 0x18));
            gte_mvmva(1, 0, 0, 3, 0);
            gte_stlvnl(pScratch + 0x50);

            ((SVECTOR *)(pScratch + 0x18))->vy = pSlot->state.line.halfWidth;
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

        pSlot->state.line.x0 = pPacket->x0;
        pSlot->state.line.y0 = pPacket->y0;
        pSlot->state.line.x1 = pPacket->x1;
        pSlot->state.line.y1 = pPacket->y1;
        if (pSlot->state.line.pPartner == NULL) {
            continue;
        }

        // Which side of the line through both ends this end's first corner is on decides
        // the winding of the partner's two corners.
        partnerSideOfLine = ((pCorner->screenY - pSlot->state.line.screenY) * pSlot->state.line.x0) +
            ((pSlot->state.line.screenX - pCorner->screenX) * pSlot->state.line.y0) +
            pCorner->screenX * pSlot->state.line.screenY - pSlot->state.line.screenX * pCorner->screenY;
        cornerSideOfLine = ((pCorner->screenY - pSlot->state.line.screenY) * pCorner->x0) +
            ((pSlot->state.line.screenX - pCorner->screenX) * pCorner->y0) +
            pCorner->screenX * pSlot->state.line.screenY - pSlot->state.line.screenX * pCorner->screenY;
        if (partnerSideOfLine * cornerSideOfLine > 0) {
            pPacket->x2 = pCorner->x0;
            pPacket->y2 = pCorner->y0;
            pPacket->x3 = pCorner->x1;
            pPacket->y3 = pCorner->y1;
        } else {
            pPacket->x3 = pCorner->x0;
            pPacket->y3 = pCorner->y0;
            pPacket->x2 = pCorner->x1;
            pPacket->y2 = pCorner->y1;
        }

        value = 0x40 - pSlot->frame * 8;
        pPacket->r0 = value;
        pPacket->g0 = value;
        pPacket->b0 = value;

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
    POLY_FT4 *pPacket;
    u16 clutId;
    s32 u;
    s32 v;
    s32 i;

    pEntry = g_BattleEffectSlots;
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pEntry++) {
        if (pEntry->active != 0) {
            if (pEntry->state.line.key == key) {
                if (pEntry->state.line.spawnFrame == g_BattleFrameCounter) {
                    return;
                }
            }
        }
    }

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == BATTLE_EFFECT_POOL_SIZE) {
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
    pSlot->type = BATTLE_EFFECT_SLOT_LINE;
    v = 1;
    pSlot->active = v;
    pSlot->frame = 0;
    pSlot->position.vx = pVec->vx;
    pSlot->position.vy = pVec->vy;
    pSlot->position.vz = pVec->vz;
    pSlot->state.line.spawnFrame = g_BattleFrameCounter;
    pSlot->state.line.key = key;
    pSlot->state.line.pPartner = NULL;
    pSlot->state.line.spawnTick = g_BattleEffectSpawnTick;
    pSlot->state.line.halfWidth = g_BattleEffectHalfWidths[widthIndex];

    pEntry = g_BattleEffectSlots;
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pEntry++) {
        if (pEntry->active != 0 && pEntry->state.line.key == key && pEntry != pSlot && pEntry->type == BATTLE_EFFECT_SLOT_LINE && pEntry->state.line.spawnTick == (u16)(g_BattleEffectSpawnTick - 1)) {
            pSlot->state.line.pPartner = pEntry;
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
    POLY_FT4 *pPacket;
    u32 *pLink;
    u32 link;
    u32 value;
    s32 i;
    SVECTOR *pV0;
    SVECTOR *pV1;

    gte_SetRotMatrix_gpr(pMatrix);
    pSlot = g_BattleEffectSlots;
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active == 0 || pSlot->type != BATTLE_EFFECT_SLOT_BEAM || pSlot->state.beam.pPartner == NULL) {
            continue;
        }
        pV0 = (SVECTOR *)0x1F800010;
        pV1 = (SVECTOR *)0x1F800018;
        ((SVECTOR *)(pScratch + 0x10))->vx = pSlot->position.vx - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x10))->vy = pSlot->position.vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x10))->vz = pSlot->position.vz - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x18))->vx = pSlot->state.beam.endX - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x18))->vy = pSlot->state.beam.endY - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x18))->vz = pSlot->state.beam.endZ - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x20))->vx = pSlot->state.beam.pPartner->position.vx - *(s32 *)(pScratch + 0x00);
        pPacket = &pSlot->packets[g_BattleDrawBufferIndex];
        ((SVECTOR *)(pScratch + 0x20))->vy = pSlot->state.beam.pPartner->position.vy - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x20))->vz = pSlot->state.beam.pPartner->position.vz - *(s32 *)(pScratch + 0x08);
        ((SVECTOR *)(pScratch + 0x28))->vx = pSlot->state.beam.pPartner->state.beam.endX - *(s32 *)(pScratch + 0x00);
        ((SVECTOR *)(pScratch + 0x28))->vy = pSlot->state.beam.pPartner->state.beam.endY - *(s32 *)(pScratch + 0x04);
        ((SVECTOR *)(pScratch + 0x28))->vz = pSlot->state.beam.pPartner->state.beam.endZ - *(s32 *)(pScratch + 0x08);

        gte_ldv3(pV0, pV1, (SVECTOR *)(pScratch + 0x20));
        gte_rtpt();
        gte_stsxy3(&pPacket->x0, &pPacket->x1, &pPacket->x2);
        gte_stsz(pScratch + 0xB0);
        gte_ldv0((SVECTOR *)(pScratch + 0x28));
        gte_rtps();
        gte_stsxy(&pPacket->x3);

        value = 0x40 - pSlot->frame * 8;
        pPacket->r0 = value;
        pPacket->g0 = value;
        pPacket->b0 = value;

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

// Adds a beam end: nothing if this key already has a slot from this pass, else a new type 2
// slot that links to the previous tick's slot of the same key.
void BattleEffectAddBeamSlot(s32 side, VECTOR *pStart, VECTOR *pEnd, u32 key) {
    BattleSlot *pSlot = g_BattleEffectSlots;
    BattleSlot *pEntry = g_BattleEffectSlots;
    POLY_FT4 *pPacket;
    u16 prevTick;
    s32 u;
    s32 endZ;
    s32 tick;
    s32 v;
    s32 i;

    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pEntry++) {
        if (pEntry->active != 0) {
            if (pEntry->state.beam.key == key) {
                if (pEntry->state.beam.spawnFrame == g_BattleFrameCounter) {
                    return;
                }
            }
        }
    }

    pSlot = g_BattleEffectSlots;
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pSlot++) {
        if (pSlot->active == 0) {
            break;
        }
    }
    if (i == BATTLE_EFFECT_POOL_SIZE) {
        return;
    }

    pSlot->frameCount = 7;
    pSlot->type = BATTLE_EFFECT_SLOT_BEAM;
    pSlot->active = 1;
    pSlot->frame = 0;
    pSlot->position.vx = pStart->vx;
    pSlot->position.vy = pStart->vy;
    pSlot->position.vz = pStart->vz;
    pSlot->state.beam.spawnFrame = g_BattleFrameCounter;
    pSlot->state.beam.endX = pEnd->vx;
    pPacket = &pSlot->packets[0];
    u = g_BattleEffectClutX[0] * 4 + 8;
    pSlot->state.beam.endY = pEnd->vy;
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

    pSlot->state.beam.key = key;
    pSlot->state.beam.pPartner = NULL;
    pSlot->state.beam.spawnTick = tick;
    pSlot->state.beam.endZ = endZ;
    pPacket->tpage = g_BattleEffectTpage;
    pPacket->clut = g_BattleEffectClutId;
    pPacket->code &= 0xFE;
    pSlot->packets[1] = *pPacket;

    prevTick = g_BattleEffectSpawnTick - 1;
    pEntry = g_BattleEffectSlots;
    for (i = 0; i < BATTLE_EFFECT_POOL_SIZE; i++, pEntry++) {
        if (pEntry->active != 0 && pEntry->state.beam.key == key && pEntry != pSlot && pEntry->type == BATTLE_EFFECT_SLOT_BEAM && pEntry->state.beam.spawnTick == prevTick) {
            pSlot->state.beam.pPartner = pEntry;
        }
    }
}

void BattleDrawSpriteEntries(u32 *pOt);

void BattleEffectQueueMatrixPrims(MATRIX *pMat, s32 pOt) {
    MATRIX transposed;

    *(VECTOR *)PSX_SCRATCH = g_BattleViewOrigin;
    TransposeMatrix(pMat, &transposed);
    BattleEffectDrawSpriteSlots(pMat, &transposed, (u32 *)pOt);
    BattleEffectDrawLineSlots(pMat, &transposed, (u32 *)pOt);
    BattleEffectDrawBeamSlots(pMat, NULL, (u32 *)pOt);
    gte_SetRotMatrix_gpr(pMat);
    BattleDrawSpriteEntries((u32 *)pOt);
    BattleDrawParticleSlots((u32 *)pOt);
    BattleDrawLineQuads((u32 *)pOt);
}

void BattleEffectQueuePrims(s32 pOt) {
    *(VECTOR *)PSX_SCRATCH = g_BattleViewOrigin;
    BattleDrawLineQuads((u32 *)pOt);
}

void BattleEffectJitterSVector(SVECTOR *pVec) {
    u8 offset = 0x18;

    pVec->vx = (pVec->vx - offset) + rand() % 0x30;
    pVec->vy = (pVec->vy - offset) + rand() % 0x30;
    pVec->vz = (pVec->vz - offset) + rand() % 0x30;
}

// s32, not void: retail keeps a nop in the switch guard's delay slot, which gcc
// 2.7.2 only emits for a non-void return type.
s32 BattleEffectAddSlotFromVector(VECTOR *pVec, s32 action) {
    SVECTOR vec;

    vec.vx = pVec->vx;
    vec.vy = pVec->vy;
    vec.vz = pVec->vz;
    switch (action) {
    case BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_HIT:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case BATTLE_EFFECT_SHEET_HIT:
        BattleEffectAddSlot(&vec, BATTLE_EFFECT_SHEET_HIT);
        break;
    case BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case BATTLE_EFFECT_SHEET_RISING:
        BattleEffectAddSlot(&vec, BATTLE_EFFECT_SHEET_RISING);
        break;
    case BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_TINTED:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case BATTLE_EFFECT_SHEET_TINTED:
        BattleEffectAddSlot(&vec, BATTLE_EFFECT_SHEET_TINTED);
        break;
    case BATTLE_EFFECT_SHEET_JITTERED + BATTLE_EFFECT_SHEET_RISING_SUBTRACT:
        BattleEffectJitterSVector(&vec);
        /* fallthrough */
    case BATTLE_EFFECT_SHEET_RISING_SUBTRACT:
        BattleEffectAddSlot(&vec, BATTLE_EFFECT_SHEET_RISING_SUBTRACT);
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
    if (effectType < BATTLE_SCRIPT_EFFECT_BEAM) {
        return 0;
    }
    return effectType < BATTLE_SCRIPT_EFFECT_LINE_BASE;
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
            case BATTLE_BOLT_COLOR_BLUE:
                color[0] = rand() & 0x3F;
                color[1] = rand() % 191 + 0x40;
                color[2] = 0xFF;
                break;
            case BATTLE_BOLT_COLOR_YELLOW:
                u = rand() % 256 + 0x40;
                if (u < 0x100) {
                    color[1] = u;
                } else {
                    color[1] = 0xFF;
                }
                color[0] = color[1] = color[1];
                color[2] = u / 3;
                break;
            case BATTLE_BOLT_COLOR_RED_WHITE:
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
    case BATTLE_SCRIPT_EFFECT_BOLT_BLUE:
        BattleEffectQueueLineQuads((VECTOR *)pA, (VECTOR *)pB, BATTLE_BOLT_COLOR_BLUE);
        break;
    case BATTLE_SCRIPT_EFFECT_BOLT_YELLOW:
        BattleEffectQueueLineQuads((VECTOR *)pA, (VECTOR *)pB, BATTLE_BOLT_COLOR_YELLOW);
        break;
    case BATTLE_SCRIPT_EFFECT_BOLT_RED_WHITE:
        BattleEffectQueueLineQuads((VECTOR *)pA, (VECTOR *)pB, BATTLE_BOLT_COLOR_RED_WHITE);
        break;
    }
}

void BattleInitSpriteEntryBuffers(void) {
    BattleSpriteEntry *pEntry;
    s32 i;

    g_BattleSpriteEntries = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(BattleSpriteEntry), 0);
    g_BattleSpritePrimTemplates[0] = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(TILE_1), 0);
    g_BattleSpritePrimTemplates[1] = HeapAlloc(BATTLE_SPRITE_ENTRY_MAX * sizeof(TILE_1), 0);
    pEntry = g_BattleSpriteEntries;
    for (i = 0; i < BATTLE_SPRITE_ENTRY_MAX; i++) {
        setlen(&g_BattleSpritePrimTemplates[0][i], 2);
        *(u32 *)&g_BattleSpritePrimTemplates[0][i].r0 = 0x6880B0F0;
        setlen(&g_BattleSpritePrimTemplates[1][i], 2);
        *(u32 *)&g_BattleSpritePrimTemplates[1][i].r0 = 0x6880B0F0;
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
    BattleSpriteEntry *pEntry = g_BattleSpriteEntries;
    u16 vx;
    u16 vz;
    s32 xShifted;
    s32 zShifted;
    s32 row;
    s32 col;
    u16 groundY;
    s32 index;
    s32 i;

    for (i = 0; i < BATTLE_SPRITE_ENTRY_SPAWN_LIMIT; i++, pEntry++) {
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
            groundY = g_BattleGridCells[index].rawHeight;
            pEntry->groundY = groundY;
            pEntry->y = groundY;
            pEntry->vy = -(rand() % 10 + 10);
            pEntry->life = 0x14;
            count--;
        }
    }
}

void BattleDrawSpriteEntries(u32 *pOt) {
    TILE_1 *pTemplate;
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
    pEntry = &g_BattleSpriteEntries[buffer];
    pTemplate = g_BattleSpritePrimTemplates[buffer];
    loadedCount = 0;
    for (i = buffer; i < BATTLE_SPRITE_ENTRY_DRAW_LIMIT; i += 2, pEntry += 2) {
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
            gte_stsxy3(&pTemplate[0].x0, &pTemplate[1].x0, &pTemplate[2].x0);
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
    TILE *pTemplateBuf;
    BattleParticle *pSlot;
    TILE *pTemplate;
    s32 i;

    g_BattleParticleSlots = HeapAlloc(BATTLE_SPRITE_SLOT_MAX * sizeof(BattleParticle), 0);
    pTemplateBuf = HeapAlloc(BATTLE_SPRITE_SLOT_MAX * sizeof(TILE), 0);
    g_BattleSpritePrimBuffers[0] = pTemplateBuf;
    g_BattleSpritePrimBuffers[1] = HeapAlloc(BATTLE_SPRITE_SLOT_MAX * sizeof(TILE), 0);
    pSlot = g_BattleParticleSlots;
    pTemplate = pTemplateBuf;
    for (i = 0; i < BATTLE_SPRITE_SLOT_MAX; i++, pSlot++, pTemplate++) {
        setlen(pTemplate, 3);
        *(u32 *)&pTemplate->r0 = 0x60FFD0A0;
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
    BattleCopyWords(g_BattleSpritePrimBuffers[1], g_BattleSpritePrimBuffers[0], BATTLE_SPRITE_SLOT_MAX * sizeof(TILE));
}


// Spawns debris at pA unless both ends have vy below 0x81: at most one particle per 6 units of
// distance to pB, thrown along the line across pA -> pB and up by the height difference.
void BattleSpawnParticleSlots(VECTOR *pA, VECTOR *pB) {
    VECTOR vec;
    BattleParticle *pSlot;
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

    pSlot = g_BattleParticleSlots;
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

    for (i = 0; i < BATTLE_PARTICLE_SPAWN_LIMIT; i++, pSlot++) {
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


