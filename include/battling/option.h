#ifndef _XENO_BATTLING_OPTION_H
#define _XENO_BATTLING_OPTION_H

#include "common.h"

// The battle options, as the option pages set them and BattlePackOptionWord saves them.
typedef struct {
    /* 0x0 */ u8 difficultyLevel;
    /* 0x1 */ u8 unk1;
    /* 0x2 */ u8 frameRateLevel;
    /* 0x3 */ u8 player1Vibration;
    /* 0x4 */ u8 player2Vibration;
    /* 0x5 */ u8 player1ComControlled;
    /* 0x6 */ u8 player2ComControlled;
    /* 0x7 */ u8 matchCount;
    /* 0x8 */ u8 unk8;
    /* 0x9 */ u8 motionSpeedLevel;
    /* 0xA */ u8 aiBehaviorLevel;
    /* 0xB */ u8 unkB;
    /* 0xC */ u16 motionSpeedScale;
} BattleOptionBytes; // Size: 0xE

extern BattleOptionBytes g_BattleOptionBytes;

// The bits of g_GameState.battleSlotBits, one per entry of the battle select screen: BattleInitOptionsScreen
// uploads as many entry images, and BattleEnableExtraEntryIfAllSlotBitsSet tests every bit.
#define BATTLE_SLOT_BIT_COUNT 49

#endif
