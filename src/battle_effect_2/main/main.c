#include "common.h"

#include "system/animation.h"
#include "system/sprite.h"

// A sprite drawn in rows four lines high, each moved along x by a wave.
typedef struct {
    /* 0x00 */ WorkListEntry timerEntry;
    /* 0x1C */ WorkListEntry workEntry;
    /* 0x38 */ SpriteData *pSprite;
    /* 0x3C */ s32 amplitude;
    /* 0x40 */ s32 amplitudeStep;  // per row, 24.8
    /* 0x44 */ s32 rowAngle;       // the angle between rows, 24.8
    /* 0x48 */ s32 rowAngleStep;   // added to it per row
    /* 0x4C */ s32 angle;          // the first row's
    /* 0x50 */ s32 angleSpeed;     // added to it per frame
} BattleEffectWave; // Size: 0x54

void func_801FC020(WorkListEntry *pTask);

void BattleEffectUpdateWave(WorkListEntry *pTask) {
    BattleEffectWave *pWave = pTask->pData;

    pWave->angle += pWave->angleSpeed;
}

INCLUDE_ASM("asm/battle_effect_2/nonmatchings/main/main", func_801FC020);

void BattleEffectCreateWave(SpriteData *pSprite, s32 angle, s32 amplitude, s32 amplitudeStep, s32 rowAngle, s32 rowAngleStep,
                   s32 angleSpeed) {
    BattleEffectWave *pWave;

    pWave = (BattleEffectWave *)WorkListsAddTasks(sizeof(BattleEffectWave), pSprite->pAnimTask,
                                                  (WorkListCallback_t)BattleEffectUpdateWave,
                                                  (WorkListCallback_t)func_801FC020, NULL);
    pWave->pSprite = pSprite;
    pWave->amplitude = amplitude;
    pWave->amplitudeStep = amplitudeStep;
    pWave->rowAngle = rowAngle;
    pWave->rowAngleStep = rowAngleStep;
    pWave->angle = angle;
    pWave->angleSpeed = angleSpeed;
}
