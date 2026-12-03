#include "common.h"

typedef struct {
    /* 0x00 */ undefined32 unk00;
    /* 0x04 */ s16 command;
    /* 0x06 */ u16 unk06;
    /* 0x08 */ undefined32 unk08[6]; // 0x08..0x1F
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ undefined32 unk24;
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ undefined32 unk34;
    /* 0x38 */ s32 dirX;
    /* 0x3C */ s32 dirY;
    /* 0x40 */ s32 dirZ;
    /* 0x44 */ undefined32 unk44;
    /* 0x48 */ undefined32 unk48;
    /* 0x4C */ undefined32 unk4C;
    /* 0x50 */ int stateIndex; // into the per-state tables; other map modes reuse these four words
    /* 0x54 */ u16 *pStateIds;
    /* 0x58 */ u16 *pStateFrames;
    /* 0x5C */ s32 scale;
    /* 0x60 */ s32 unk60[7]; // 0x60..0x7B
    /* 0x7C */ s32 unk7C;
} WorldMapActor; // Size: 0x80

typedef struct {
    /* 0x00 */ u8 unk0[0x14];
    /* 0x14 */ u16 sedId;
} SoundSedsBank; // Size: unknown, only +0x14 is read

extern WorldMapActor *g_WorldMapSlots;
extern u16 g_WorldMapScriptStateIds[];
extern u16 g_WorldMapScriptStateFrames[];
extern SoundSedsBank *g_MenuSedsFile;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern void WorldMapStartSlot(s32, s32);
extern void SoundPlaySoundEffectOnFreePair(s32);
extern u32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapPlayerPosition;
extern u32 g_WorldMapPlayerPositionY;
extern u32 g_WorldMapPlayerPositionZ;
extern u32 g_WorldMapFadeLevel;
extern s32 g_WorldMapCameraTargetY;
extern s32 g_WorldMapCameraTargetZ;
extern u32 g_WorldMapScrollTargetX;
extern u32 g_WorldMapScrollTargetY;
extern u32 g_WorldMapScrollTargetZ;
extern s16 g_WorldMapCameraRot[];
extern s16 g_WorldMapViewRotationY;
extern u16 g_WorldMapViewRotationZ;
extern s32 g_WorldMapCameraHeight;
extern s32 g_WorldMapCameraTarget[];
extern u16 g_WorldMapPathFrame;
extern u16 D_8009BD42[];
extern u16 D_8009BD4A;
extern int rand(void);
extern void WorldMapBuildPathFrame(void *, void *, s32, void *);

/* This unit exists to hold this function's 65-word jump table: the table must sit
   at overlay 0x6F0, and misc6's .rodata starts at 0x29C, so there it would land at
   object offset 0x454 (4 mod 8), which cc1's hardcoded `.align 3` cannot emit.
   misc6_b's .rodata starts at 0x6F0 (8-aligned), so the table is at offset 0. The
   explicit `case 0:` is what keeps the table's slot 0: without it gcc folds the
   index to `state - 1` and emits 64 entries. */
int WorldMapUpdateSlotActorScriptState(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    switch (pActor->state) {
    case 1:
        pActor->stateTimer = pActor->stateTimer - 1;
        if ((s16)pActor->stateTimer < 0) {
            pActor->state = g_WorldMapScriptStateIds[pActor->stateIndex];
            pActor->stateTimer = g_WorldMapScriptStateFrames[pActor->stateIndex];
            pActor->stateIndex = pActor->stateIndex + 1;
        }
        break;
    case 2:
        WorldMapStartSlot(3, 1);
        pActor->state = 1;
        break;
    case 3:
        WorldMapStartSlot(2, 2);
        pActor->state = 1;
        break;
    case 4:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 1;
        g_WorldMapDrawMode = 0x80;
        pActor->state = 1;
        break;
    case 5:
        WorldMapStartSlot(0, 0xC);
        WorldMapStartSlot(4, 1);
        g_WorldMapTpageAbr = 1;
        g_WorldMapDrawMode = 0x80;
        pActor->state = 1;
        break;
    case 6:
        WorldMapStartSlot(2, 3);
        pActor->state = 1;
        break;
    case 7:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 2;
        g_WorldMapDrawMode = 4;
        pActor->state = 1;
        break;
    case 8:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x16);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x17);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x18);
        pActor->state = 1;
        break;
    case 0x40:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
        pActor->state = 0;
        break;
    case 0:
    default:
        break;
    }
    return 1;
}
int WorldMapInitCameraTargetsAtPlayerPosition(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    u32 posX;
    u32 posY;
    u32 posZ;

    g_WorldMapRotationMatrixValid = 0;
    *(volatile u32 *)&pActor->unk7C = 0x1000;
    posX = *(volatile u32 *)&g_WorldMapPlayerPosition;
    posY = *(volatile u32 *)&g_WorldMapPlayerPositionY;
    posZ = *(volatile u32 *)&g_WorldMapPlayerPositionZ;
    do {
    } while (0);
    /* an empty do-while between the position loads and the store group is the
       block boundary that keeps the loads below the unk7C store and lets the
       command's constant hoist to the head of the group - same idiom as the
       matched WorldMapSnapCameraToPlayer in misc5_b */
    g_WorldMapFadeLevel = 0x78;
    g_WorldMapCameraTarget[0] = posX;
    *(volatile u32 *)&g_WorldMapScrollTargetX = posX;
    *(volatile s32 *)&g_WorldMapCameraTargetY = posY;
    *(volatile u32 *)&g_WorldMapScrollTargetY = posY;
    *(volatile s32 *)&g_WorldMapCameraTargetZ = posZ;
    *(volatile u32 *)&g_WorldMapScrollTargetZ = posZ;
    *(volatile s16 *)&pActor->command = 1;
    pActor->state = 0;
    return 1;
}
/* The rand tail needs its own short-lived local (`nRand`, not the shared
   `nValue`): reusing the function-wide nValue gave a 3-register rotation
   that sat at 99.69% through three rounds and two permuter runs, while a
   fresh local makes the tail allocnos come out in retail's order ($a1
   value, $a3 D_8009BD42 base, $a2 scratch reload). */
int WorldMapUpdateCameraSlot(int index) {
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    s16 *pAngle;
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    s32 nValue;
    s32 nDelta;
    s32 nAngle;
    s32 nRand;

    switch (pActor->command) {
    case 1:
        if (g_WorldMapViewRotationY) {
            pAngle = g_WorldMapCameraRot;
            pActor->state = 1;
        } else {
            pAngle = g_WorldMapCameraRot;
            pActor->state = 1;
        }
        do {
            pActor->command = 0;
            *(volatile s16 *)pAngle = 0x10;
        } while (0);
        do {
            *(volatile s16 *)&g_WorldMapViewRotationY = 0x8E0;
            *(volatile u16 *)&g_WorldMapViewRotationZ = 0;
            pActor->stateIndex = 0x800000;
        } while (0);
        nAngle = pAngle[0] << 12;
        *(volatile void **)&pActor->pStateFrames = (void *)nAngle;
        *(volatile void **)&pActor->pStateIds = (void *)nAngle;
        g_WorldMapCameraHeight = 0x800000;
        nAngle = g_WorldMapViewRotationY << 12;
        pActor->unk60[0] = nAngle;
        pActor->scale = nAngle;
        break;
    case 2:
        pActor->state = 2;
        pActor->command = 0;
        pActor->unk7C = 0x8000;
        break;
    case 3:
        pActor->state = 3;
        pActor->command = 0;
        pActor->unk7C = 0x80000;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, g_WorldMapCameraTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot[0]);
    }
    switch (pActor->state) {
    case 1:
        nDelta = (pActor->stateIndex = pActor->stateIndex - 0x10000);
        if (nDelta <= 0x2FFFFF) {
            pActor->stateIndex = 0x300000;
        }
        nDelta = pActor->stateIndex - g_WorldMapCameraHeight;
        if (nDelta != 0) {
            g_WorldMapCameraHeight += nDelta >> 5;
        }
        nDelta = (s32)pActor->pStateIds - 0x4000;
        *(volatile void **)&pActor->pStateIds = (void *)nDelta;
        if (nDelta < -0x100000) {
            pActor->pStateIds = (void *)-0x100000;
        }
        nDelta = (s32)pActor->pStateIds - (s32)pActor->pStateFrames;
        if (nDelta != 0) {
            nValue = (s32)(pActor->pStateFrames = (void *)((s32)pActor->pStateFrames + (nDelta >> 4)));
            g_WorldMapCameraRot[0] = nValue >> 12;
        }
        nDelta = (pActor->scale = pActor->scale - 0x10000);
        if (nDelta <= 0x2DFFFF) {
            pActor->scale = 0x2E0000;
        }
        nDelta = pActor->scale - pActor->unk60[0];
        if (nDelta != 0) {
            nValue = (pActor->unk60[0] = pActor->unk60[0] + (nDelta >> 5));
            g_WorldMapViewRotationY = nValue >> 12;
        }
        break;
    case 0:
        break;
    case 2:
        break;
    case 3:
        pActor->unk7C -= 0x4000;
        if (pActor->unk7C < 0x1000) {
            pActor->unk7C = 0x1000;
            pActor->state = 0;
        }
        break;
    }
    nRand = rand() % (pActor->unk7C >> 12);
    nRand -= pActor->unk7C >> 13;
    *(s16 *)(0xA2 + pScratch) = (s16)nRand;
    D_8009BD42[0] += nRand;
    D_8009BD4A += *(u16 *)(0xA2 + pScratch);
    return 1;
}
