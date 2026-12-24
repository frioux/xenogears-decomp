#ifndef BATTLE_EFFECT_SPRITE_H
#define BATTLE_EFFECT_SPRITE_H

#include "common.h"

// The bounds a sprite's extent starts from, inside out: top and left at this, the others at its negative.
#define BATTLE_EFFECT_BOUNDS_EMPTY 0x400

// The rectangle a sprite frame's quads cover, in the frame's coordinates.
typedef struct {
    s16 top;
    s16 left;
    s16 bottom;
    s16 right;
} BattleEffectBounds;

#endif
