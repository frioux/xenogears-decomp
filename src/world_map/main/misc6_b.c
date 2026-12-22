#include "common.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

typedef struct {
    /* 0x00 */ undefined32 pad00;
    /* 0x04 */ s16 command;
    /* 0x06 */ u16 pad06;
    /* 0x08 */ undefined32 pad08[6]; // 0x08..0x1F
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ undefined32 pad24;
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ undefined32 pad34;
    /* 0x38 */ s32 dirX;
    /* 0x3C */ s32 dirY;
    /* 0x40 */ s32 dirZ;
    /* 0x44 */ undefined32 pad44;
    /* 0x48 */ undefined32 pad48;
    /* 0x4C */ undefined32 pad4C;
    /* 0x50 */ WorldMapSlotWork work;
    /* 0x78 */ u8 pad78[0x4];
    /* 0x7C */ s32 shakeAmount;
} WorldMapActor; // Size: 0x80

typedef struct {
    /* 0x00 */ u8 pad0[0x14];
    /* 0x14 */ u16 sedId;
} SoundSedsBank; // Size: unknown, only +0x14 is read

extern WorldMapActor *g_WorldMapSlots;
extern u16 g_WorldMapScriptStateIds[];
extern u16 g_WorldMapScriptStateFrames[];
extern SoundSedsBank *g_MenuSedsFile;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern void WorldMapStartSlot(s32, s32);
extern void SoundPlaySoundEffectOnFreePair(s32);
extern u32 g_WorldMapRotationMatrixValid;
extern u32 g_WorldMapScreenCenterY;
extern s32 g_WorldMapCameraHeight;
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
            pActor->state = g_WorldMapScriptStateIds[pActor->work.sequence.index];
            pActor->stateTimer = g_WorldMapScriptStateFrames[pActor->work.sequence.index];
            pActor->work.sequence.index = pActor->work.sequence.index + 1;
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
        g_WorldMapFadeStep = 0x80;
        pActor->state = 1;
        break;
    case 5:
        WorldMapStartSlot(0, 0xC);
        WorldMapStartSlot(4, 1);
        g_WorldMapTpageAbr = 1;
        g_WorldMapFadeStep = 0x80;
        pActor->state = 1;
        break;
    case 6:
        WorldMapStartSlot(2, 3);
        pActor->state = 1;
        break;
    case 7:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 2;
        g_WorldMapFadeStep = 4;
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

    g_WorldMapRotationMatrixValid = 0;
    pActor->shakeAmount = 0x1000;
    g_WorldMapScreenCenterY = 0x78;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pActor->command = 1;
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
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    s32 nValue;
    s32 nDelta;
    s32 nRand;

    switch (pActor->command) {
    case 1:
        pActor->state = 1;
        pActor->command = 0;
        g_WorldMapCameraRot->vx = 0x10;
        g_WorldMapCameraRot->vy = 0x8E0;
        g_WorldMapCameraRot->vz = 0;
        pActor->work.cameraEase.height = 0x800000;
        pActor->work.cameraEase.targetPitch = pActor->work.cameraEase.pitch = (g_WorldMapCameraRot->vx << 12);
        g_WorldMapCameraHeight = 0x800000;
        pActor->work.cameraEase.targetYaw = pActor->work.cameraEase.yaw = g_WorldMapCameraRot->vy << 12;
        break;
    case 2:
        pActor->state = 2;
        pActor->command = 0;
        pActor->shakeAmount = 0x8000;
        break;
    case 3:
        pActor->state = 3;
        pActor->command = 0;
        pActor->shakeAmount = 0x80000;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, g_WorldMapCameraRot);
    }
    switch (pActor->state) {
    case 1:
        nDelta = (pActor->work.cameraEase.height = pActor->work.cameraEase.height - 0x10000);
        if (nDelta <= 0x2FFFFF) {
            pActor->work.cameraEase.height = 0x300000;
        }
        nDelta = pActor->work.cameraEase.height - g_WorldMapCameraHeight;
        if (nDelta != 0) {
            g_WorldMapCameraHeight += nDelta >> 5;
        }
        nDelta = pActor->work.cameraEase.targetPitch - 0x4000;
        pActor->work.cameraEase.targetPitch = nDelta;
        if (nDelta < -0x100000) {
            pActor->work.cameraEase.targetPitch = -0x100000;
        }
        nDelta = pActor->work.cameraEase.targetPitch - pActor->work.cameraEase.pitch;
        if (nDelta != 0) {
            nValue = (s32)(pActor->work.cameraEase.pitch = (pActor->work.cameraEase.pitch + (nDelta >> 4)));
            g_WorldMapCameraRot->vx = nValue >> 12;
        }
        nDelta = (pActor->work.cameraEase.targetYaw = pActor->work.cameraEase.targetYaw - 0x10000);
        if (nDelta <= 0x2DFFFF) {
            pActor->work.cameraEase.targetYaw = 0x2E0000;
        }
        nDelta = pActor->work.cameraEase.targetYaw - pActor->work.cameraEase.yaw;
        if (nDelta != 0) {
            nValue = (pActor->work.cameraEase.yaw = pActor->work.cameraEase.yaw + (nDelta >> 5));
            g_WorldMapCameraRot->vy = nValue >> 12;
        }
        break;
    case 0:
        break;
    case 2:
        break;
    case 3:
        pActor->shakeAmount -= 0x4000;
        if (pActor->shakeAmount < 0x1000) {
            pActor->shakeAmount = 0x1000;
            pActor->state = 0;
        }
        break;
    }
    nRand = rand() % (pActor->shakeAmount >> 12);
    nRand -= pActor->shakeAmount >> 13;
    *(s16 *)(0xA2 + pScratch) = (s16)nRand;
    g_WorldMapPathFrame.eye.vy += nRand;
    g_WorldMapPathFrame.at.vy += *(u16 *)(0xA2 + pScratch);
    return 1;
}
