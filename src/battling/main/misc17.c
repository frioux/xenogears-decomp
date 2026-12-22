#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/inline_c.h"
#include "battling/vblank.h"

#define BATTLE_SPU_ADDR_BASE 0x60000
#define BATTLE_SOUND_ID_NONE 0xFF
// The battle sound slots g_BattleSoundSlots holds, one element pair apiece.
#define BATTLE_SOUND_SLOT_COUNT 4
// What a slot's frame timer saturates at: BattleIncrementSoundSlotTimers stops it here.
#define BATTLE_SOUND_SLOT_TIMER_MAX 0xFFFF
// A slot's volume falls linearly from full at distance 0 to silence at this GTE
// depth, and a floor keeps it audible once the depth has gone past it.
#define BATTLE_SOUND_DEPTH_MAX 0x3000
#define BATTLE_SOUND_VOLUME_MIN 40
// An element's volume and pan are 7-bit levels: SoundSetElementVolumeByIndex and
// SoundSetElementPanByIndex shift them left 8, and pan is centred mid-range.
#define SPU_VOL_MAX 0x7F
#define SPU_PAN_MAX 0x7F
#define SPU_PAN_CENTER 0x40
// Half turn of the 12-bit angle space the actor's facing offset starts at.
#define BATTLE_ANGLE_HALF_TURN 0x800 // same define as battle/misc3.c and battle/misc4.c; battle actor.h is not includable here
// Denominator of a 0..255 gauge fraction (src/battling/main/misc2.c's BATTLE_GAUGE_FRACTION_SCALE).
#define BATTLE_GAUGE_FRACTION_SCALE 255 // same define as battle/misc2.c; battle actor.h is not includable here
// The framebuffer the effect image and the projected sound sprites are measured against.
#define BATTLE_SCREEN_WIDTH 320
// Where the effect image sits in VRAM: LoadImage uploads the rect there and the
// prim's tpage names the same page.
#define BATTLE_EFFECT_IMAGE_VRAM_X 0x140
#define BATTLE_EFFECT_IMAGE_VRAM_Y 0x100
// The battle effect image quad spans the whole screen (0x140 x 0xDA) and its
// texture points run up to (0x6F, 0x2A).
#define BATTLE_EFFECT_QUAD_WIDTH 0x140
#define BATTLE_EFFECT_QUAD_HEIGHT 0xDA
#define BATTLE_EFFECT_TEX_U_MAX 0x6F
#define BATTLE_EFFECT_TEX_V_MAX 0x2A
// The shade the effect is drawn at when it is not tinted: the quad is then drawn
// as a raw texture (bit 0 of the primitive code) instead of a coloured one.
#define BATTLE_EFFECT_SHADE_NEUTRAL 0x80

// pWork->delay counts down one per frame before the AI state handler runs again, so
// a handler's pause is this many frames: the message handlers wait a second, the
// random facing ones half of it, and their rolls add BATTLE_ACTION_DELAY_MIN on top.
#define BATTLE_ACTION_DELAY_LONG 60
#define BATTLE_ACTION_DELAY_SHORT 30
#define BATTLE_ACTION_DELAY_MIN 10

// gcc 2.7.2 does not merge adjacent byte/halfword stores, so the effect prim
// fields are written as the word stores its object has (the helpers
// src/battling/main/misc10.c uses for its own prims).
#define BattleSetXY0Fast(p, _x0, _y0) *(s32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define BattleSetXY1Fast(p, _x1, _y1) *(s32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define BattleSetXY2Fast(p, _x2, _y2) *(s32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define BattleSetXY3Fast(p, _x3, _y3) *(s32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define BattleSetWHFast(p, _w, _h) *(s32*)&(p)->w = (_w) | ((_h) << 0x10)
#define BattleSetUV0Fast(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define BattleSetUV1Fast(p, _u1, _v1) *(u16*)&(p)->u1 = (_u1) | ((_v1) << 0x8)
#define BattleSetUV2Fast(p, _u2, _v2) *(u16*)&(p)->u2 = (_u2) | ((_v2) << 0x8)
#define BattleSetUV3Fast(p, _u3, _v3) *(u16*)&(p)->u3 = (_u3) | ((_v3) << 0x8)
#define BattleSetRGBCFast(p, _r0, _g0, _b0, _code) \
    *(s32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

// Counted up by the vblank callback.
extern s32 g_BattleEffectGrid;
extern s32 g_BattleEffectGridNext;
extern u_long* g_BattleEffectImage;
extern s32 g_BattleActorDistance2D;
extern u8 g_BattleAiAppliedBehaviorLevel;
extern u8 g_BattleDrawBufferIndex;
extern POLY_FT4 g_BattleEffectPolys[2];
extern TILE g_BattleEffectTiles[2];
extern DR_MODE g_BattleEffectDrawModes[2];
extern u8 g_BattleAiBehaviorLevel;
extern u8 g_BattlePlayer2ComControlled;

// The four-word sound data block a slot owns (a position, per
// BattleUpdateSoundSlotPositions) and that BattleAcquireSoundSlot copies in.
typedef struct {
    /* 0x0 */ u32 w[4];
} BattleSoundPosition; // Size: 0x10

typedef struct {
    /* 0x00 */ u8 positionMode;
    /* 0x01 */ u8 active;
    /* 0x02 */ u8 elementIndex;
    /* 0x03 */ u8 key;
    /* 0x04 */ u16 timer;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ u32 soundEffect;
    /* 0x0C */ u32 elementMask;
    /* 0x10 */ BattleSoundPosition position;
    /* 0x20 */ u32* pPosition;
} BattleSoundSlot; // Size: 0x24

struct BattleActor;

// The flags word at +0x2C of a BattleWork (see src/battling/main/misc18.c).
typedef union {
    /* 0x0 */ u32 flags;
    /* 0x0 */ struct {
        /* 0x0 */ u32 random : 8;
        /* 0x0 */ u32 unk2C_8 : 1;
        /* 0x0 */ u32 actionChance0Roll : 1;
        /* 0x0 */ u32 actionChance1Roll : 1;
        /* 0x0 */ u32 actionChance2Roll : 1;
        /* 0x0 */ u32 attackRoll : 1;
        /* 0x0 */ u32 setFlag2 : 1;
        /* 0x0 */ u32 pad2C : 18;
    } bits;
    /* 0x0 */ struct {
        /* 0x0 */ u16 pad2C;
        /* 0x2 */ u8 effectReactCount;
        /* 0x3 */ u8 pad2F;
    } bytes;
} BattleWorkFlags; // Size: 0x4

// The per-slot action state the battle main loop runs on. +0x04 counts down to
// the next state change and is stored as a byte elsewhere, so it is read
// through a u16 here and compared signed. The names are the ones the same
// struct carries in src/battling/main/misc18.c, which writes it.
typedef struct {
    /* 0x00 */ struct BattleActor* pOwner;
    /* 0x04 */ u16 delay;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ u8 state;
    /* 0x09 */ u8 ticks;
    /* 0x0A */ s16 targetAngle;
    /* 0x0C */ s16 maxDistance;
    /* 0x0E */ u8 setFlag8000;
    /* 0x0F */ u8 difficulty;
    /* 0x10 */ s32 actionChance0;
    /* 0x14 */ s32 actionChance1;
    /* 0x18 */ s32 actionChance2;
    /* 0x1C */ s32 actionChance3;
    /* 0x20 */ s32 phase;
    /* 0x24 */ s32 breakThreshold;
    /* 0x28 */ s32 actionDistance;
    /* 0x2C */ BattleWorkFlags flags;
    /* 0x30 */ u16 savedHitsTaken;
    /* 0x32 */ u16 pad32;
} BattleWork; // Size: 0x34

// A battle participant as this unit drives it. Same layout as the BattleActor
// in src/battling/main/misc18.c; the fields this unit does not read stay
// opaque.
typedef struct BattleActor {
    /* 0x000 */ u8 unk0[0x48];
    /* 0x048 */ s32 distance;
    /* 0x04C */ u8 unk4C[0xC];
    /* 0x058 */ s32 angle;
    /* 0x05C */ u8 unk5C[0x3C];
    /* 0x098 */ s32 stepForward;
    /* 0x09C */ s32 stepBack;
    /* 0x0A0 */ u8 unkA0[0x14];
    /* 0x0B4 */ s16 gaugeValue;
    /* 0x0B6 */ s16 gaugePoints;
    /* 0x0B8 */ u8 unkB8[0x4];
    /* 0x0BC */ s16 gaugeMax;
    /* 0x0BE */ s16 breakThresholdOffset;
    /* 0x0C0 */ u8 unkC0[0xC];
    /* 0x0CC */ u16 sideBaseAngle;
    /* 0x0CE */ s16 facingOffset;
    /* 0x0D0 */ u32 flags;
    /* 0x0D4 */ u8 unkD4[0x835];
    /* 0x909 */ u8 typeId;
    /* 0x90A */ u8 unk90A[0xCF2];
    /* 0x15FC */ BattleWork* pWork;
    /* 0x1600 */ u8 unk1600[0x64];
    /* 0x1664 */ u8* pSoundTable;
    /* 0x1668 */ u16 hitsTaken;
} BattleActor; // Size: 0x166A

extern BattleSoundSlot g_BattleSoundSlots[];

extern u16 g_BattleSoundSlot0Timer;
extern u16 g_BattleSoundSlot1Timer;
extern u16 g_BattleSoundSlot2Timer;
extern u16 g_BattleSoundSlot3Timer;

extern u8 g_BattleSoundElementIndexTable[];
extern u8 g_BattleSoundTableType1D[];
extern u8 g_BattleSoundTableType24[];
extern u8 g_BattleSoundTableType1B[];
extern u8 g_BattleSoundTableDefault[];
extern u8 g_BattleSoundTableType9[];

extern void BattleQueueMessage(BattleActor*, s32);
extern void BattleActorTryBackstep(BattleActor*, BattleWork*);
extern void BattleAcquireSoundSlot(u8*, u32, u8*, u32);
extern s32 BattleStepAngleToward(s32, s16, s16);
extern void SoundStopAllElements(void);
extern u32 SoundGetActiveElementMask(u32);
extern void SoundStopElementsByIndex(u8);
extern void BattleQueueRandomMessages(BattleActor*, BattleWork*, s32);
extern void BattleDispatchWorkState(BattleActor*);
extern void SoundPlaySoundEffectOnPairWithLevels(s32, s32, s32, s32);
extern void BattleEffectCopyBuffers(void);
extern void SoundSetElementPanByIndex(s32, s32);
extern void SoundSetElementVolumeByIndex(s32, s32);
extern VECTOR g_BattleViewOrigin;

// One step of the fire effect: seed the next grid's bottom two rows at random, then set every
// cell above to the average of itself and the four diagonal cells one and two rows down, less 3.
void BattleEffectStepFire(void) {
    s16* pSrc;
    s16* pDst;
    s16* pUp;
    s16* pMidR;
    s16* pMidL;
    s16* pDownR;
    s16* pDownL;
    s16* pOut;
    s16* pRow;
    s32 value;
    s32 avg;
    s32 i;
    s32 x;
    s32 y;

    if (g_BattleEffectImage == 0) {
        return;
    }
    pDst = (s16*)g_BattleEffectGridNext;
    pRow = pDst + 0x2F * 0x70;
    value = 0;
    for (i = 0; i < 0x70; i++) {
        switch (rand() & 3) {
        case 0:
            value = 0x180;
            break;
        case 1:
            value = 0;
            break;
        }
        pRow[0] = (pRow[0x70] = value);
        pRow++;
    }
    pSrc = (s16*)g_BattleEffectGrid;
    pUp = pSrc - 0x70;
    pMidR = pSrc + 1;
    pMidL = pSrc - 1;
    pDownR = pSrc + 0x71;
    pDownL = pSrc + 0x6F;
    for (y = 0x2F; y >= 2; y--) {
        i = y * 0x70 + 1;
        pOut = &pDst[(y - 1) * 0x70];
        for (x = 1; x < 0x70; x++) {
            avg = (pUp[i] + pMidR[i] + pMidL[i] + pDownR[i] + pDownL[i]) / 5;
            i++;
            if (avg >= 4) {
                avg -= 3;
            }
            pOut[x] = avg;
        }
    }
    BattleEffectCopyBuffers();
}












void BattleDrawEffectTile(u8* pOt, s32 shade, s32 subtract) {
    TILE* pTile;

    pTile = &g_BattleEffectTiles[g_BattleDrawBufferIndex];
    BattleSetRGBCFast(pTile, shade, shade, shade, 0x60);
    setlen(pTile, 3);
    BattleSetXY0Fast(pTile, 0, 0);
    BattleSetWHFast(pTile, BATTLE_EFFECT_QUAD_WIDTH, BATTLE_EFFECT_QUAD_HEIGHT);
    setSemiTrans(pTile, 1);
    AddPrim(pOt, pTile);
    if (subtract != 0) {
        SetDrawMode(&g_BattleEffectDrawModes[g_BattleDrawBufferIndex], 0, 1, GetTPage(0, 2, 0, 0), NULL);
    } else {
        SetDrawMode(&g_BattleEffectDrawModes[g_BattleDrawBufferIndex], 0, 1, GetTPage(0, 1, 0, 0), NULL);
    }
    AddPrim(pOt, &g_BattleEffectDrawModes[g_BattleDrawBufferIndex]);
}
void BattleDrawEffectImage(u8* pOt, s32 shadeLevel, s32 drawTile) {
    POLY_FT4* pPrim;
    TILE* pTile;
    RECT rect;
    s32 shade;

    shade = shadeLevel * 2 / 3;
    pPrim = &g_BattleEffectPolys[g_BattleDrawBufferIndex];
    setlen(pPrim, 9);
    BattleSetRGBCFast(pPrim, shade, shade, shade, 0x2C);
    setShadeTex(pPrim, shade == BATTLE_EFFECT_SHADE_NEUTRAL);
    BattleSetXY0Fast(pPrim, 0, 0);
    BattleSetXY1Fast(pPrim, BATTLE_EFFECT_QUAD_WIDTH, 0);
    BattleSetXY2Fast(pPrim, 0, BATTLE_EFFECT_QUAD_HEIGHT);
    BattleSetXY3Fast(pPrim, BATTLE_EFFECT_QUAD_WIDTH, BATTLE_EFFECT_QUAD_HEIGHT);
    BattleSetUV0Fast(pPrim, 0, 0);
    BattleSetUV1Fast(pPrim, BATTLE_EFFECT_TEX_U_MAX, 0);
    BattleSetUV2Fast(pPrim, 0, BATTLE_EFFECT_TEX_V_MAX);
    BattleSetUV3Fast(pPrim, BATTLE_EFFECT_TEX_U_MAX, BATTLE_EFFECT_TEX_V_MAX);
    setSemiTrans(pPrim, 1);
    pPrim->tpage = GetTPage(1, 1, BATTLE_EFFECT_IMAGE_VRAM_X, BATTLE_EFFECT_IMAGE_VRAM_Y);
    pPrim->clut = GetClut(0, 0x1FD);
    AddPrim(pOt, pPrim);
    setRECT(&rect, BATTLE_EFFECT_IMAGE_VRAM_X, BATTLE_EFFECT_IMAGE_VRAM_Y, 0x38, 0x2B);
    LoadImage(&rect, g_BattleEffectImage);
    if (drawTile != 0) {
        pTile = &g_BattleEffectTiles[g_BattleDrawBufferIndex];
        if (shadeLevel > BATTLE_EFFECT_SHADE_NEUTRAL) {
            shade = shadeLevel * 2;
            setlen(pTile, 3);
            BattleSetRGBCFast(pTile, shade, shade, shade, 0x60);
            setSemiTrans(pTile, 1);
            BattleSetXY0Fast(pTile, 0, 0);
            BattleSetWHFast(pTile, BATTLE_EFFECT_QUAD_WIDTH, BATTLE_EFFECT_QUAD_HEIGHT);
            AddPrim(pOt, pTile);
        }
    }
    SetDrawMode(&g_BattleEffectDrawModes[g_BattleDrawBufferIndex], 0, 1, GetTPage(0, 2, 0, 0), NULL);
    AddPrim(pOt, &g_BattleEffectDrawModes[g_BattleDrawBufferIndex]);
}
void BattleInitSoundSlots(void) {
    BattleSoundSlot* pSlot;
    s32 timer;
    u32 i;

    timer = 0x300;
    SoundStopAllElements();
    pSlot = g_BattleSoundSlots;
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        pSlot[i].elementMask = timer;
        timer <<= 2;
        pSlot[i].active = 0;
        pSlot[i].timer = 0;
        pSlot[i].elementIndex = i * 2;
    }
}
void BattleIncrementSoundSlotTimers(void) {
    if (g_BattleSoundSlots[0].timer != BATTLE_SOUND_SLOT_TIMER_MAX) {
        g_BattleSoundSlots[0].timer++;
    }
    if (g_BattleSoundSlot1Timer != BATTLE_SOUND_SLOT_TIMER_MAX) {
        g_BattleSoundSlot1Timer++;
    }
    if (g_BattleSoundSlot2Timer != BATTLE_SOUND_SLOT_TIMER_MAX) {
        g_BattleSoundSlot2Timer++;
    }
    if (g_BattleSoundSlot3Timer != BATTLE_SOUND_SLOT_TIMER_MAX) {
        g_BattleSoundSlot3Timer++;
    }
}
u8* BattleSetActorSoundTable(BattleActor* pActor) {
    u8* pTable;

    switch (pActor->typeId) {
    case 9:
        pTable = g_BattleSoundTableType9;
        break;
    case 0x1D:
        pTable = g_BattleSoundTableType1D;
        break;
    case 0x1B:
        pTable = g_BattleSoundTableType1B;
        break;
    case 0x24:
        pTable = g_BattleSoundTableType24;
        break;
    default:
        pTable = g_BattleSoundTableDefault;
        break;
    }
    pActor->pSoundTable = pTable;
    return pTable;
}
void BattleAcquireSoundSlot(u8* soundEffect, u32 positionMode, u8* pPosition, u32 key) {
    BattleSoundSlot* pSlot;
    BattleSoundSlot* pPick;
    s32 oldestTimer;
    s32 i;

    oldestTimer = 0;
    pPick = &g_BattleSoundSlots[BATTLE_SOUND_SLOT_COUNT - 1];
    pSlot = &g_BattleSoundSlots[0];
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        pSlot = &g_BattleSoundSlots[i];
        if (pSlot->active == 0) {
            pPick = pSlot;
            break;
        }
        if (positionMode == 0 && pSlot->positionMode == 0) {
            pPick = pSlot;
            break;
        }
        if (oldestTimer < pSlot->timer) {
            oldestTimer = pSlot->timer;
            pPick = pSlot;
        }
    }
    BattleIncrementSoundSlotTimers();
    pSlot = pPick;
    pSlot->positionMode = positionMode;
    pSlot->soundEffect = (u32)soundEffect;
    pSlot->active = 1;
    pSlot->key = key;
    pSlot->pPosition = (u32*)pPosition;
    if (pPosition != 0) {
        pSlot->position = *(BattleSoundPosition*)pPosition;
    }
    pSlot->timer = 0;
    if (positionMode == 0) {
        SoundPlaySoundEffectOnPairWithLevels(pSlot->soundEffect, pSlot->elementIndex, SPU_VOL_MAX, SPU_PAN_CENTER);
    }
}
void BattleUpdateSoundSlotPositions(void) {
    SVECTOR pos;
    s16 sxy[2];
    BattleSoundSlot* pSlot;
    s32 depth;
    s32 x;
    s32 volume;
    s32 pan;
    s32 i;

    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        pSlot = &g_BattleSoundSlots[i];
        if (pSlot->active == 0) {
            continue;
        }
        if (pSlot->positionMode == 0) {
            continue;
        }
        if (pSlot->positionMode == 1) {
            pos.vx = pSlot->position.w[0];
            pos.vy = pSlot->position.w[1];
            pos.vz = pSlot->position.w[2];
        } else {
            pos.vx = pSlot->pPosition[0];
            pos.vy = pSlot->pPosition[1];
            pos.vz = pSlot->pPosition[2];
        }
        pos.vx -= g_BattleViewOrigin.vx;
        pos.vy -= g_BattleViewOrigin.vy;
        pos.vz -= g_BattleViewOrigin.vz;
        gte_ldv0(&pos);
        gte_rtps();
        gte_stsxy(sxy);
        gte_stsz(&depth);
        x = sxy[0];
        if (x < 0) {
            x = 0;
        }
        if (x > BATTLE_SCREEN_WIDTH) {
            x = BATTLE_SCREEN_WIDTH;
        }
        volume = (BATTLE_SOUND_DEPTH_MAX - depth) * SPU_VOL_MAX / BATTLE_SOUND_DEPTH_MAX;
        if (volume < BATTLE_SOUND_VOLUME_MIN) {
            volume = BATTLE_SOUND_VOLUME_MIN;
        }
        if (volume > SPU_VOL_MAX) {
            volume = SPU_VOL_MAX;
        }
        pan = x * SPU_PAN_MAX / BATTLE_SCREEN_WIDTH;
        if (pSlot->timer != 0) {
            SoundSetElementPanByIndex(pSlot->elementIndex, pan);
            SoundSetElementVolumeByIndex(pSlot->elementIndex, volume);
        } else {
            SoundPlaySoundEffectOnPairWithLevels(pSlot->soundEffect, pSlot->elementIndex,
                                                 (s16)volume, (s16)pan);
        }
    }
    BattleIncrementSoundSlotTimers();
}
void BattleReleaseFinishedSoundSlots(void) {
    BattleSoundSlot* pSlot;
    s32 i;

    pSlot = g_BattleSoundSlots;
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        if ((SoundGetActiveElementMask(pSlot[i].soundEffect) & pSlot[i].elementMask) == 0) {
            pSlot[i].active = 0;
        }
    }
    BattleIncrementSoundSlotTimers();
}
void BattlePlaySoundEffectById(u8* soundEffect) {
    if (soundEffect != NULL) {
        BattleAcquireSoundSlot(soundEffect + BATTLE_SPU_ADDR_BASE, 0, NULL, g_SpuChannelMask);
    }
}
void BattlePlaySoundEffectByIdx(BattleActor* pActor, s32 soundEffect, u8* pPosition, s32 positionMode) {
    if (soundEffect != 0) {
        BattleAcquireSoundSlot((u8*)(soundEffect + BATTLE_SPU_ADDR_BASE), positionMode, pPosition,
                      (soundEffect & 0x7F) | ((pActor->flags >> 20) & 0x80));
    }
}
void BattlePlayActorSoundPair(BattleActor* pActor, s32 sound, u8* pPosition, s32 positionMode) {
    s32 soundId;

    if (sound == 0) {
        sound = rand() % 6 + 1;
    }
    soundId = pActor->pSoundTable[sound];
    if (soundId == BATTLE_SOUND_ID_NONE) {
        return;
    }
    sound = g_BattleSoundElementIndexTable[soundId * 2];
    if (sound != 0) {
        BattleAcquireSoundSlot((u8*)(sound | BATTLE_SPU_ADDR_BASE), positionMode, pPosition,
                               (sound & 0x7F) | ((pActor->flags >> 20) & 0x80));
    }
    sound = g_BattleSoundElementIndexTable[soundId * 2 + 1];
    if (sound != 0) {
        BattleAcquireSoundSlot((u8*)(sound | BATTLE_SPU_ADDR_BASE), positionMode, pPosition,
                               (sound & 0x7F) | ((pActor->flags >> 20) & 0x80));
    }
}
void BattleStopSoundSlotsByFlags(u8 key) {
    BattleSoundSlot* pSlot;
    s32 i;

    pSlot = g_BattleSoundSlots;
    for (i = 0; i < BATTLE_SOUND_SLOT_COUNT; i++) {
        if (pSlot[i].active != 0 && pSlot[i].key == key) {
            SoundStopElementsByIndex(pSlot[i].elementIndex);
            pSlot[i].active = 0;
        }
    }
}

#define SOUND_ELEMENT_PAIRS ((u8 (*)[2])g_BattleSoundElementIndexTable)

// Stops the two sound elements of the actor's sound idx. The table holds two element ids per
// sound. The int return type, with no value returned, is what keeps v0 live at the exit.
s32 BattleActorStopSound(BattleActor* pActor, s32 sound) {
    u8 soundId;

    soundId = pActor->pSoundTable[sound];
    if (soundId == BATTLE_SOUND_ID_NONE) {
        return;
    }
    if (SOUND_ELEMENT_PAIRS[soundId][0] != 0) {
        BattleStopSoundSlotsByFlags(((pActor->flags >> 20) & 0x80) | (SOUND_ELEMENT_PAIRS[soundId][0] & 0x7F));
    }
    if (SOUND_ELEMENT_PAIRS[soundId][1] != 0) {
        BattleStopSoundSlotsByFlags(((pActor->flags >> 20) & 0x80) | (SOUND_ELEMENT_PAIRS[soundId][1] & 0x7F));
    }
}














void BattleUpdateActorApproach(BattleActor* pActor, s16 targetAngle, s16 maxDistance) {
    s32 pad[4];
    s32 step;
    s32 backStep;
    s32 canAdvance;
    s32 i;

    step = pActor->stepForward;
    backStep = pActor->stepBack;
    if (pActor->flags & 0x100) {
        backStep = backStep * 2 / 3;
        canAdvance = 0;
    } else {
        canAdvance = 1;
    }
    for (i = 0; i < 2; i++) {
        if (maxDistance != 0 && canAdvance != 0) {
            pActor->distance += step;
            if (pActor->distance > maxDistance) {
                pActor->distance = maxDistance;
            }
        } else {
            pActor->distance -= backStep;
            if (pActor->distance < 0) {
                pActor->distance = 0;
            }
        }
    }
    pActor->angle = BattleStepAngleToward(pActor->angle, targetAngle, 0x40);
    pActor->facingOffset = 0;
}
void BattleCheckStateAndSetDelay60(BattleActor* pActor, BattleWork* pWork) {
    BattleActorTryBackstep(pActor, pWork);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleQueueRandomMessagesAndDelay(BattleActor* pActor, BattleWork* pWork, s32 longDelay) {
    BattleQueueRandomMessages(pActor, pWork, longDelay);
    pWork->delay = longDelay ? BATTLE_ACTION_DELAY_SHORT : BATTLE_ACTION_DELAY_MIN;
}
void BattleQueueMessage3AndDelay60(BattleActor* pActor, BattleWork* pWork) {
    BattleQueueMessage(pActor, 3);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleToggleActionFlag2000(BattleActor* pActor, BattleWork* pWork) {
    u32 flags;

    flags = pWork->flags.flags;
    pWork->flags.flags = (flags & ~0x2000) | ((((flags >> 13) & 1) ^ 1) << 13);
    if (pWork->flags.flags & 0x2000) {
        pActor->flags |= 2;
        pWork->delay = BATTLE_ACTION_DELAY_LONG;
    } else {
        pActor->flags &= ~2;
        pActor->flags &= ~0x38;
        pWork->delay = BATTLE_ACTION_DELAY_SHORT;
    }
}
void BattleQueueMessages4Then3Delay60(BattleActor* pActor, BattleWork* pWork) {
    BattleQueueMessage(pActor, 4);
    BattleQueueMessage(pActor, 3);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleQueueMessage4AndDelay60(BattleActor* pActor, BattleWork* pWork) {
    BattleQueueMessage(pActor, 4);
    pWork->delay = BATTLE_ACTION_DELAY_LONG;
}
void BattleSetRandomFacingAround800(BattleActor* pActor, BattleWork* pWork) {
    u16 delay;

    if (g_BattleActorDistance2D >= 0x801) {
        pWork->delay = 1;
        pWork->maxDistance = 0;
        return;
    }
    pWork->delay -= 1;
    if ((s16)pWork->delay != -1) {
        return;
    }
    pWork->targetAngle = rand() % 0x600 + 0x500;
    delay = rand() % 50 + BATTLE_ACTION_DELAY_MIN;
    pWork->maxDistance = 0xFF;
    pWork->delay = delay;
}
void BattleSetRandomFacingAround0(BattleActor* pActor, BattleWork* pWork) {
    u16 delay;

    if (g_BattleActorDistance2D < 0x100) {
        pWork->delay = 1;
        pWork->maxDistance = 0;
        return;
    }
    pWork->delay -= 1;
    if ((s16)pWork->delay != -1) {
        return;
    }
    pWork->targetAngle = rand() % 0x600 - 0x300;
    delay = rand() % 120 + BATTLE_ACTION_DELAY_MIN;
    pWork->maxDistance = 0xFF;
    pWork->delay = delay;
}
void BattleDispatchWorkStateAtDifficulty(BattleActor* pActor, BattleWork* pWork, u8 difficulty) {
    pWork->difficulty = difficulty;
    BattleDispatchWorkState(pActor);
}
void BattleRunActorStateHandler(BattleActor* pActor) {
    BattleWork* pWork;
    BattleWork** ppWork;

    // The extra indirection is load-bearing: gcc sinks a plain `pActor->pWork`
    // load below the flag store, retail loads it right after the prologue.
    ppWork = &pActor->pWork;
    pWork = *ppWork;
    g_BattlePlayer2ComControlled = 1;
    if (g_BattleAiAppliedBehaviorLevel != g_BattleAiBehaviorLevel) {
        pWork->delay = 0;
        pWork->maxDistance = 0;
        pActor->flags &= ~2;
        pActor->distance = 0;
        pActor->flags &= ~0x38;
        pWork->flags.flags &= ~0x2000;
        g_BattleAiAppliedBehaviorLevel = g_BattleAiBehaviorLevel;
        pActor->facingOffset = pActor->sideBaseAngle + BATTLE_ANGLE_HALF_TURN;
    }
    if (pWork->flags.flags & 0x2000) {
        pActor->flags |= 2;
    }
    switch (g_BattleAiBehaviorLevel) {
    case 2:
    case 8:
    case 9:
    case 11:
    case 12:
    case 13:
        break;
    default:
        pWork->delay -= 1;
        if ((s16)pWork->delay != -1) {
            return;
        }
        break;
    }
    switch (g_BattleAiBehaviorLevel) {
    case 3:
        BattleQueueRandomMessagesAndDelay(pActor, pWork, 0);
        break;
    case 4:
        BattleQueueRandomMessagesAndDelay(pActor, pWork, 1);
        break;
    case 5:
        BattleQueueMessage3AndDelay60(pActor, pWork);
        break;
    case 6:
        BattleQueueMessages4Then3Delay60(pActor, pWork);
        break;
    case 7:
        BattleQueueMessage4AndDelay60(pActor, pWork);
        break;
    case 9:
        BattleSetRandomFacingAround800(pActor, pWork);
        break;
    case 8:
        BattleSetRandomFacingAround0(pActor, pWork);
        break;
    case 10:
        BattleCheckStateAndSetDelay60(pActor, pWork);
        break;
    case 11:
        BattleDispatchWorkStateAtDifficulty(pActor, pWork, 0);
        return;
    case 12:
        BattleDispatchWorkStateAtDifficulty(pActor, pWork, 1);
        return;
    case 13:
        BattleDispatchWorkStateAtDifficulty(pActor, pWork, 2);
        return;
    case 2:
        g_BattlePlayer2ComControlled = 0;
        return;
    case 1:
        BattleToggleActionFlag2000(pActor, pWork);
        break;
    case 0:
    default:
        pWork->delay = 1;
        break;
    }
    BattleUpdateActorApproach(pActor, pWork->targetAngle, pWork->maxDistance);
}
s32 BattleIsGaugeAboveFraction(BattleActor* pActor, s32 fraction) {
    return (pActor->gaugeMax * fraction) / BATTLE_GAUGE_FRACTION_SCALE < pActor->gaugeValue;
}
