#include "common.h"
#include "battle/actor.h"
#include "battle/state.h"
#include "battle/battle_work.h"
#include "battle/menu.h"
#include "battle/model.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "battle/tasks.h"
#include "battle_event/event.h"
#include "system/animation.h"
#include "system/memory.h"
#include "system/sprite.h"

void BattleEventActorAnimDone(SpriteData *pSprite) {
    g_BattlePrimPool->actorBusy[SPRITE_SLOT(pSprite)] = 0;
    SpriteSetCallback(pSprite, 0);
}

void BattleEventPlayActorAnimation(s32 slot, s32 animId) {
    SpriteData *pSprite;

    g_BattleCommandRowIndex = 1;
    pSprite = g_BattleStateWork.slotSprites[slot];
    if (animId < 0 && g_BattleSedsLoaded == 0 && g_BattleActorArchiveBuffer != NULL) {
        BattleWaitArchiveSync();
        pSprite->pSedsFile = BattleLoadActorArchiveChunks();
        SpriteSetSpecialAnimFile(pSprite, g_BattleActorArchiveBuffer);
    }
    SpritePlayAnimation(pSprite, animId);
    SpriteSetCallback(pSprite, BattleEventActorAnimDone);
    if (animId == 1) {
        ((BattleActorSprite *)pSprite)->animId = animId;
    } else {
        ((BattleActorSprite *)pSprite)->animId = -1;
    }
}

void BattleEventReplayActorAnimation(s32 slot) {
    SpriteData *pSprite;

    pSprite = g_BattleStateWork.slotSprites[slot];
    SpritePlayAnimation(pSprite, (s8)pSprite->flags_0xAC.bytes[3]);
}

void BattleEventStopActor(s32 slot) {
    SpriteData *pSprite;

    pSprite = g_BattleStateWork.slotSprites[slot];
    pSprite->animScriptWaitTimer = 0;
    pSprite->curSpriteFrame = 0;
    pSprite->quadCount = 0;
}

void BattleEventClearActorScriptWait(s32 slot) {
    g_BattleStateWork.slotSprites[slot]->animScriptWaitTimer = 0;
}

void BattleEventActorArrived(SpriteData *pSprite) {
    s32 animId;

    animId = ((BattleActorSprite *)pSprite)->animId;
    if (animId < 0) {
        animId = 1;
    }
    SpritePlayAnimation(pSprite, animId);
}

void BattleEventRunActorToPoint(s16 slot, s16 x, s16 y, s16 z) {
    SpriteData *pSprite;

    pSprite = g_BattleStateWork.slotSprites[slot];
    pSprite->targetX = x;
    pSprite->targetY = y;
    pSprite->targetZ = z;
    SpriteSetDirection(pSprite, BattleAngleToTarget((BattleActorSprite *)pSprite));
    SpriteSetFacing(pSprite, BattleAngleToTarget((BattleActorSprite *)pSprite));
    SpritePlayAnimation(pSprite, 2);
    BattleCreateActorDistanceTask(pSprite, 8, BattleEventActorArrived);
    SpriteSetCallback(pSprite, BattleEventActorAnimDone);
}

void BattleEventMoveActorToPoint(s16 slot, s16 x, s16 y, s16 z) {
    SpriteData *pSprite;

    pSprite = g_BattleStateWork.slotSprites[slot];
    pSprite->targetX = x;
    pSprite->targetY = y;
    pSprite->targetZ = z;
    SpritePlayAnimation(pSprite, 3);
    SpriteSetCallback(pSprite, BattleEventActorAnimDone);
}

void BattleEventLoadActorStageFile(s32 slot, s32 stageIndex) {
    SpriteData *pSprite;

    pSprite = g_BattleStateWork.slotSprites[slot];
    if ((u16)pSprite->curSpriteFrame == 0) {
        SPRITE_BITS(pSprite)->animId = 0;
    } else {
        SPRITE_BITS(pSprite)->animId = 0x11;
    }
    BattleActorLoadStageFileDuringAnim(stageIndex, pSprite);
}

void BattleEventRunActorStageAnimation(s32 slot, u8 targetSlot) {
    u16 mask;
    SpriteData *pSprite;

    pSprite = g_BattleStateWork.slotSprites[slot];
    mask = 0xFFFF;
    g_BattleActorSlotMask = mask;
    g_BattleActorListCount = BattleCollectMaskedSlotActors(mask, (void **)g_BattleActorList, (s32)pSprite);
    if (g_BattleActorListCount == 0) {
        g_BattleActorList[0] = (BattleActorSprite *)pSprite;
    }
    pSprite->pTargetEntitySprite = g_BattleActorList[0];
    while (g_NumFlaggedTimerWorkListEntries != BattleIsNumberSpriteTaskActive()) {
        BattleRunFrame();
    }
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 1;
    if (BattleStartStageActorAnimation() != 0) {
        SpriteSetCallback(pSprite, BattlePostStateStep);
    } else {
        if ((u16)pSprite->curSpriteFrame != 0) {
            SpritePlayAnimation(pSprite, 0x12);
        }
        BattleFocusCameraOnSlots(g_BattleActorSlotMask);
    }
    while (g_NumFlaggedTimerWorkListEntries != BattleIsNumberSpriteTaskActive()) {
        BattleRunFrame();
    }
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 0;
}

void BattleEventAimActorAt(s32 slot, u16 targetSlot) {
    SpriteData *pSprite;
    SpriteData *pTarget;
    BattleActorSprite **pList;

    pSprite = g_BattleStateWork.slotSprites[slot];
    pList = g_BattleActorList;
    pTarget = g_BattleStateWork.slotSprites[targetSlot];
    pList[0] = (BattleActorSprite *)pTarget;
    pList[1] = NULL;
    pSprite->pTargetEntitySprite = pTarget;
    SpriteSetFacing(pSprite, BattleAngleToSprite((BattleActorSprite *)pSprite, (BattleActorSprite *)pTarget));
    SpriteSetDirection(pSprite, BattleAngleToSprite((BattleActorSprite *)pSprite, (BattleActorSprite *)pTarget));
    if (slot < MAX_PARTY_MEMBERS) {
        BattleLoadActorArchiveFile((BattleActorSprite *)pSprite);
    }
}

void BattleEventPlayPropAnimation(AnimTask *pProp, s32 animId) {
    SpritePlayAnimation(&pProp->spriteData, animId);
}

AnimTask *BattleEventSpawnProp(SpriteAnimPackageFileHeader *pAnimFile, SVEC *pPosition) {
    AnimTask *pTask;
    SpriteData *pSprite;
    s32 numCounted;

    numCounted = g_NumFlaggedTimerWorkListEntries;
    pTask = (AnimTask *)WorkListsAddTasks(sizeof(AnimTask), NULL, (WorkListCallback_t)BattleActorTickAnimScript,
                                          (WorkListCallback_t)BattleActorDrawProjected, BattleFreeActorAnimTask);
    g_NumFlaggedTimerWorkListEntries = numCounted;
    pTask->task1.isCounted = 0;
    pSprite = &pTask->spriteData;
    pSprite->pAnimTask = pTask;
    pTask->task1.pData = pSprite;
    pTask->task2.pData = pSprite;
    SpriteDataInit(pSprite);
    SpriteInitBaseWithInternalStorage(pSprite);
    pSprite->pDefaultAnimFile = pAnimFile;
    pSprite->animType = 4;
    pSprite->type = 0;
    SpriteSetAnimFile(pSprite, pAnimFile);
    pSprite->position.x = pPosition->x << 16;
    pSprite->position.y = pPosition->y << 16;
    pSprite->position.z = pPosition->z << 16;
    SPRITE_BITS(pSprite)->nextAnimId = 0;
    pSprite->direction = 0;
    SpriteSetScale(pSprite, 0x2000);
    pSprite->motionScale = 0x2000;
    pSprite->animScriptWaitTimer = 0;
    BattleSetPendingCameraMode(BATTLE_CAMERA_MODE_OFF);
    BattleSetCameraMode(BATTLE_CAMERA_MODE_OFF);
    g_BattleCameraScriptSuppressed = 1;
    return pTask;
}

void BattleEventFreeProp(AnimTask *pProp) {
    WorkListsRemoveEntriesForData((WorkListEntry *)pProp);
    WorkListRemoveTask(&pProp->task2);
    TimerWorkListRemoveTask((WorkListEntry *)pProp);
    HeapFree(pProp);
    BattleSetPendingCameraMode(BATTLE_CAMERA_MODE_FRAME_SLOTS);
    BattleSetCameraMode(BATTLE_CAMERA_MODE_FRAME_SLOTS);
    g_BattleCameraScriptSuppressed = 0;
}

void BattleEventHoldCamera(void) {
    BattleSetPendingCameraMode(BATTLE_CAMERA_MODE_OFF);
    BattleSetCameraMode(BATTLE_CAMERA_MODE_OFF);
    g_BattleCameraScriptSuppressed = 1;
}
