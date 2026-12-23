#ifndef BATTLE_EFFECT_SPRITE_H
#define BATTLE_EFFECT_SPRITE_H

#include "common.h"

// The rectangle a sprite frame's quads cover, in the frame's coordinates.
typedef struct {
    s16 top;
    s16 left;
    s16 bottom;
    s16 right;
} BattleEffectBounds;

#endif
