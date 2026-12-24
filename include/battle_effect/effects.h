#ifndef _XENO_BATTLE_EFFECT_EFFECTS_H
#define _XENO_BATTLE_EFFECT_EFFECTS_H

#include "common.h"
#include "psyq/libgte.h"
#include "system/animation.h"

// The effect overlays' entry points, which the battle overlay calls.

extern void BattleEffectCreateWave(SpriteData *pSprite, s32 angle, s32 amplitude, s32 amplitudeStep, s32 rowAngle, s32 rowAngleStep, s32 angleSpeed);

extern void BattleEffectCreateShatter(void *pData, u8 *pPrims, MATRIX *pTransform, s32 gravity, s32 speed, s32 speedRange, s32 spinRange, s32 frames);

extern void BattleEffectCreateSpriteRow(SpriteData *pSprite);

extern void BattleEffectCreateSpriteScroll(SpriteData *pSprite);

#endif
