#include "common.h"
#include "psyq/rand.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"
#include "system/sound.h"

// `case 0:` is explicit because the jump table has a slot for it (65 entries).
int WorldMapUpdateSlotActorScriptState(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    switch (pActor->state) {
    case 1:
        pActor->stateTimer = pActor->stateTimer - 1;
        if (pActor->stateTimer < 0) {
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
        WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_OUT);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
        g_WorldMapFadeStep = 0x80;
        pActor->state = 1;
        break;
    case 5:
        WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_IN);
        WorldMapStartSlot(4, 1);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
        g_WorldMapFadeStep = 0x80;
        pActor->state = 1;
        break;
    case 6:
        WorldMapStartSlot(2, 3);
        pActor->state = 1;
        break;
    case 7:
        WorldMapStartSlot(0, WORLD_MAP_FADE_COMMAND_OUT);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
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
        g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
        pActor->state = 0;
        break;
    case 0:
    default:
        break;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
int WorldMapInitCameraTargetsAtPlayerPosition(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];

    g_WorldMapRotationMatrixValid = 0;
    pActor->last.shakeAmount = 0x1000;
    g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pActor->command = 1;
    pActor->state = 0;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
int WorldMapUpdateCameraSlot(int index) {
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 nValue;
    s32 nDelta;
    s32 nRand;

    switch (pActor->command) {
    case 1:
        pActor->state = 1;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = 0x10;
        g_WorldMapCameraRot.vy = 0x8E0;
        g_WorldMapCameraRot.vz = 0;
        pActor->work.cameraEase.height = 0x800000;
        pActor->work.cameraEase.targetPitch = pActor->work.cameraEase.pitch = (g_WorldMapCameraRot.vx << 12);
        g_WorldMapCameraHeight = 0x800000;
        pActor->work.cameraEase.targetYaw = pActor->work.cameraEase.yaw = g_WorldMapCameraRot.vy << 12;
        break;
    case 2:
        pActor->state = 2;
        pActor->command = 0;
        pActor->last.shakeAmount = 0x8000;
        break;
    case 3:
        pActor->state = 3;
        pActor->command = 0;
        pActor->last.shakeAmount = 0x80000;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot);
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
            g_WorldMapCameraRot.vx = nValue >> 12;
        }
        nDelta = (pActor->work.cameraEase.targetYaw = pActor->work.cameraEase.targetYaw - 0x10000);
        if (nDelta <= 0x2DFFFF) {
            pActor->work.cameraEase.targetYaw = 0x2E0000;
        }
        nDelta = pActor->work.cameraEase.targetYaw - pActor->work.cameraEase.yaw;
        if (nDelta != 0) {
            nValue = (pActor->work.cameraEase.yaw = pActor->work.cameraEase.yaw + (nDelta >> 5));
            g_WorldMapCameraRot.vy = nValue >> 12;
        }
        break;
    case 0:
        break;
    case 2:
        break;
    case 3:
        pActor->last.shakeAmount -= 0x4000;
        if (pActor->last.shakeAmount < 0x1000) {
            pActor->last.shakeAmount = 0x1000;
            pActor->state = 0;
        }
        break;
    }
    nRand = rand() % (pActor->last.shakeAmount >> 12);
    nRand -= pActor->last.shakeAmount >> 13;
    *(s16 *)(0xA2 + pScratch) = (s16)nRand;
    g_WorldMapPathFrame.eye.vy += nRand;
    g_WorldMapPathFrame.at.vy += *(u16 *)(0xA2 + pScratch);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
