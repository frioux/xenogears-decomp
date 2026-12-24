#ifndef _XENO_BATTLE_END_LEVEL_UP_H
#define _XENO_BATTLE_END_LEVEL_UP_H

#include "common.h"
#include "battle/actor.h"
#include "main/game.h"

// What a battle gives out: experience, level-ups, what the party learns and what the enemies drop
// (battle_end/main/misc4).

#define LEVEL_UP_CHARACTER_COUNT 11

// The entries of one character's lists, and the value that ends the two byte lists or says that
// nothing was learned.
#define LEVEL_UP_COMMAND_COUNT 13
#define LEVEL_UP_COMMAND_COUNT_BEFORE_HYPER 7 // the commands that can be learned until then
#define LEVEL_UP_ETHER_COUNT 12
#define LEVEL_UP_GEAR_COMMAND_COUNT 9
#define LEVEL_UP_GEAR_ETHER_COUNT 13
#define LEVEL_UP_LIST_END 0xFF
// The highest level and ether level. The growth code also handles a second band of levels, from
// LEVEL_UP_SECOND_BAND_LEVEL to LEVEL_UP_SECOND_BAND_END.
#define LEVEL_UP_LEVEL_MAX 99
#define LEVEL_UP_SECOND_BAND_LEVEL 100
#define LEVEL_UP_SECOND_BAND_END 200
// What the grown stats are clamped to.
#define LEVEL_UP_STAT_MAX 200
#define LEVEL_UP_MAX_HP_MAX 999
#define LEVEL_UP_MAX_MP_MAX 99

// One character's growth and learning requirements. The pairs indexed [0] and [1] are used
// below level 100 and from it on.
typedef struct {
    /* 0x000 */ u16 commandUses[LEVEL_UP_COMMAND_COUNT][BATTLE_ROW_USE_COUNT_ROWS]; // per learnable command: the uses of each attack row it takes
    /* 0x0B6 */ u8 unkB6[2];
    /* 0x0B8 */ u16 maxHp[2];   // what each stat grows towards
    /* 0x0BC */ u8 attack[2];
    /* 0x0BE */ u8 defense[2];
    /* 0x0C0 */ u8 hit[2];
    /* 0x0C2 */ u8 evade[2];
    /* 0x0C4 */ u8 ether[2];
    /* 0x0C6 */ u8 etherDefense[2];
    /* 0x0C8 */ u8 maxMp[2];
    /* 0x0CA */ u8 unkCA[2];
    /* 0x0CC */ u8 actionPointLevels[3]; // the levels GameSkillRow.gaugeMax goes to 4, 5 and 6 at
    /* 0x0CF */ u8 unkCF;
    /* 0x0D0 */ u8 gearCommandSources[LEVEL_UP_GEAR_COMMAND_COUNT]; // the command (one-based) that unlocks gear command 3 + i; 0xFF ends
    /* 0x0D9 */ u8 unkD9[7];
    /* 0x0E0 */ u8 gearEtherSources[LEVEL_UP_GEAR_ETHER_COUNT]; // the ether (one-based) that unlocks gear ether i; 0 ends
    /* 0x0ED */ u8 unkED[3];
    /* 0x0F0 */ u8 etherLevels[LEVEL_UP_ETHER_COUNT]; // the level each ether is learned at; 0xFF ends
    /* 0x0FC */ u8 unkFC[4];
    /* 0x100 */ u8 commandLevels[LEVEL_UP_COMMAND_COUNT]; // the level each command can be learned from
    /* 0x10D */ u8 unk10D[3];
} CharacterGrowth; // Size: 0x110

typedef struct LevelUpTable {
    /* 0x000 */ CharacterGrowth characters[LEVEL_UP_CHARACTER_COUNT];
    /* 0xBB0 */ s32 experienceForLevel[1]; // [level - 1]
} LevelUpTable;

// The equipped-accessory bits of GameCharacter.accessoryEffectFlags5 read after a battle.
#define ACCESSORY5_EXPERIENCE_BOOST 0x2000
#define ACCESSORY5_ETHER_EXPERIENCE_BOOST 0x1000
#define ACCESSORY5_RARE_DROP 0x800

extern GameState *g_LevelUpGameState;
extern BattleWorkBlock *g_LevelUpWork;
extern LevelUpTable *g_LevelUpTable;
extern GameCharacter *g_LevelUpCharacter; // the party record or slot entry being worked on
extern u32 g_LevelUpExperienceGain;
extern u32 g_LevelUpEtherExperienceGain;
extern u8 g_LevelUpPreviousLevels[MAX_PARTY_MEMBERS][2]; // level and ether level

extern void BattleEndApplyPartyResults(void);
extern void BattleEndStorePartyVitals(void);
extern void BattleEndAwardExperience(void);
extern void BattleEndSplitExperience(u32 experience, s16 slot, s16 isReserve);
extern void BattleEndApplyExperience(void);
extern void BattleEndRaiseLevelStats(void);
extern void BattleEndRaiseEtherLevelStats(void);
extern u8 BattleEndGrowStat(u8 value, u8 target, u8 maxLevel, u8 level);
extern u16 BattleEndGrowMaxHp(u16 maxHp, u8 level);
extern u8 BattleEndGrowMaxMp(u8 maxMp, u8 level);
extern void BattleEndLearnSkills(void);
extern u8 BattleEndLearnCommand(u8 characterId);
extern u8 BattleEndLearnEther(u8 characterId);
extern void BattleEndUnlockGearCommands(u8 characterId);
extern void BattleEndUnlockCharacter8GearCommands(void);
extern void BattleEndUnlockGearEthers(u8 characterId);
extern void BattleEndUpdateCharacter7Gear(void);
extern void BattleEndRaiseActionPoints(void);
extern void BattleEndUnlockLevelGearCommands(void);
extern void BattleEndRollItemDrops(void);

// BattleWorkBlock.characterIds of an empty party slot once the battle has ended.
#define BATTLE_END_CHARACTER_NONE 0xFF

#endif
