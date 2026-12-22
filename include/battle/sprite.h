#ifndef _XENO_BATTLE_SPRITE_H
#define _XENO_BATTLE_SPRITE_H

#include "common.h"

// A battle sprite's actor slot is one 4-bit field that straddles the flag words at 0xA8 and
// 0xAC of SpriteData (include/field/actor.h). gcc reads it as
// `(0xA8 >> 30) | ((0xAC & 3) << 2)`, which no expression over the two words gives.
// This belongs in SpriteData itself.
typedef struct {
    /* 0x00 */ u32 unk0[0x2A];
    /* 0xA8 */ u32 unkA8_0 : 28;
    /* 0xAB */ u32 animScriptState : 2; // 0 no script or it ended, 1 held at its end, 2 running
    /* 0xAB */ u32 slot : 4 __attribute__((packed));
    /* 0xAC */ u32 unkAC_2 : 30;
} SpriteSlotView; // Size: 0xB0

#define SPRITE_SLOT(pSprite) (((SpriteSlotView *)(pSprite))->slot)

// Defined in src/slus_006.64/system/animation_scripts.c.
extern s32 SpriteColorAddClamp(s32 color, s32 value);

#endif
