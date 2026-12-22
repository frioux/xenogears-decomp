#ifndef _XENO_BATTLING_OPTION_H
#define _XENO_BATTLING_OPTION_H

#include "common.h"

// The battle option bytes as one block; most of them also have a symbol of their own.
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

extern BattleOptionBytes g_BattleOptionBytes __asm__("g_BattleDifficultyLevel");

#endif
