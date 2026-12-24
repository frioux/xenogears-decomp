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

// BattleOptionBytes.difficultyLevel and BattleWork.difficulty, indexing g_BattleDifficultyNames.
#define BATTLE_DIFFICULTY_EASY 0
#define BATTLE_DIFFICULTY_NORMAL 1
#define BATTLE_DIFFICULTY_HARD 2

// BattleOptionBytes.aiBehaviorLevel, indexing g_BattleAiBehaviorNames.
#define BATTLE_AI_BEHAVIOR_BYSTANDER 0
#define BATTLE_AI_BEHAVIOR_ON_GUARD 1
#define BATTLE_AI_BEHAVIOR_CONTROLLER2 2
#define BATTLE_AI_BEHAVIOR_UP_AND_AT_EM 3
#define BATTLE_AI_BEHAVIOR_SLOWPOKE 4
#define BATTLE_AI_BEHAVIOR_MAGIC_FIRER 5
#define BATTLE_AI_BEHAVIOR_MAGIC_JUMPER 6
#define BATTLE_AI_BEHAVIOR_KANGAROO 7
#define BATTLE_AI_BEHAVIOR_GIVE_CHASE 8
#define BATTLE_AI_BEHAVIOR_RUN_AWAY 9
#define BATTLE_AI_BEHAVIOR_BACK_DASH 10
#define BATTLE_AI_BEHAVIOR_EASY_BATTLE 11
#define BATTLE_AI_BEHAVIOR_NORMAL_BATTLE 12
#define BATTLE_AI_BEHAVIOR_HARD_BATTLE 13

// The highest values the option rows step to.
#define BATTLE_MOTION_SPEED_LEVEL_MAX 7
#define BATTLE_FRAME_RATE_LEVEL_MAX 4
#define BATTLE_MATCH_COUNT_MAX 3
#define BATTLE_MATCH_COUNT_DEFAULT 2
// The text sprite entry of AI behaviour 0; the others follow.
#define BATTLE_AI_BEHAVIOR_SPRITE_ENTRY_BASE 21

// g_BattleMotionSpeedScale and BattleOptionBytes.motionSpeedScale, 8.8.
#define BATTLE_MOTION_SPEED_SCALE_NORMAL 0x100

// The bits of g_GameState.battleSlotBits, one per entry of the battle select screen: BattleInitOptionsScreen
// uploads as many entry images, and BattleEnableExtraEntryIfAllSlotBitsSet tests every bit.
#define BATTLE_SLOT_BIT_COUNT 49

#endif
