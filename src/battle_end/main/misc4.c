#include "common.h"
#include "psyq/rand.h"
#include "battle_end/level_up.h"

void BattleEndApplyPartyResults(void) {
    u8 i;
    u8 fallen;

    fallen = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.slots[i].activeEffectFlags1 & 0x8000) {
            fallen++;
        }
    }

    if (fallen != MAX_PARTY_MEMBERS) {
        g_LevelUpTable = g_LevelUpWork->levelUpTable;
        BattleEndAwardExperience();
        BattleEndLearnSkills();
        BattleEndRaiseActionPoints();
        BattleEndUnlockLevelGearCommands();
        BattleEndStorePartyVitals();
        BattleEndRollItemDrops();

        if (g_GameState.characters[CHARACTER_ID_BALTHO].gearId == 0x12) {
            g_GameState.skillRows[CHARACTER_ID_BALTHO].statusFlags = 0x4000;
            if (g_GameState.gears[12].accessoryHealTenths != 0) {
                g_GameState.skillRows[CHARACTER_ID_BALTHO].statusFlags = 0xC000;
            }
        }
    }
}

void BattleEndStorePartyVitals(void) {
    u8 i;
    u8 j;
    BattleTableEntry *entry;
    GameCharacter *character;
    GameGear *gear;
    GameGear *slotGear;
    u8 unused[8]; // retail's frame holds eight bytes nothing touches

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.characterIds[i] != BATTLE_END_CHARACTER_NONE) {
            entry = &g_LevelUpWork->slots[i];
            character = &g_LevelUpGameState->characters[entry->characterId];
            gear = &g_LevelUpGameState->gears[entry->gearId];
            slotGear = (GameGear *)&entry->state;

            if (entry->characterId == CHARACTER_ID_CHUCHU && (g_BattleWorkBlock.slots[i].state.flags & BATTLE_SLOT_GEAR_STATUS_FLAG)) {
                entry->hp = (entry->state.hp + 1) / BATTLE_ACTOR_HP_SCALE;
                if (entry->hp == 0) {
                    entry->hp = 1;
                }
            }

            character->hp = entry->hp;
            character->mp = entry->mp;
            if (character->hp > character->maxHp) {
                character->hp = character->maxHp;
            }
            if (character->mp > character->maxMp) {
                character->mp = character->maxMp;
            }
            for (j = 0; j < BATTLE_ROW_USE_COUNT_ROWS; j++) {
                character->rowUseCounts[j] = entry->rowUseCounts[j];
            }
            character->exactKillCount = entry->exactKillCount;
            if (entry->activeEffectFlags1 & 0xC000) {
                character->hp = 1;
            }

            switch (entry->gearId) {
                case 0:
                case 1:
                case 2:
                case 3:
                case 4:
                case 5:
                case 6:
                case 8:
                case 9:
                case 10:
                case 11:
                case 12:
                case 13:
                case 14:
                case 15:
                case 16:
                    gear->hp = slotGear->hp;
                    gear->fuel = slotGear->fuel;
                    if (gear->hp > gear->maxHp) {
                        gear->hp = gear->maxHp;
                    }
                    if (gear->fuel > gear->maxFuel) {
                        gear->fuel = gear->maxFuel;
                    }
                    if (slotGear->activeEffectFlags1 & 0x8000) {
                        gear->hp = gear->maxHp / 10;
                    }
                    break;
            }
        }
    }
}

// BattleEndAwardExperience's partySlots entry of a character who fell or is not in the party.
#define BATTLE_END_PARTY_SLOT_FALLEN 0xFF
#define BATTLE_END_PARTY_SLOT_RESERVE 100

void BattleEndAwardExperience(void) {
    s16 partySlots[LEVEL_UP_CHARACTER_COUNT]; // by character id
    u16 i;
    u16 absent;
    u32 experience;

    for (i = 0; i < LEVEL_UP_CHARACTER_COUNT; i++) {
        partySlots[i] = BATTLE_END_PARTY_SLOT_RESERVE;
    }

    absent = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.characterIds[i] == BATTLE_END_CHARACTER_NONE) {
            absent++;
        } else {
            g_LevelUpCharacter = (GameCharacter *)&g_LevelUpWork->slots[i];
            if (g_LevelUpCharacter->activeEffectFlags1 & 0xC000) {
                absent++;
                partySlots[g_LevelUpCharacter->characterId] = BATTLE_END_PARTY_SLOT_FALLEN;
            } else {
                partySlots[g_LevelUpCharacter->characterId] = i;
            }
            g_LevelUpPreviousLevels[i][0] = g_LevelUpCharacter->level;
            g_LevelUpPreviousLevels[i][1] = g_LevelUpCharacter->etherLevel;
        }
    }

    experience = g_LevelUpWork->experience;
    if (g_LevelUpWork->experiencePenalty != 0) {
        experience -= (experience >> 2) * g_LevelUpWork->experiencePenalty;
    }

    for (i = 0; i < LEVEL_UP_CHARACTER_COUNT; i++) {
        if (partySlots[i] != BATTLE_END_PARTY_SLOT_FALLEN) {
            g_LevelUpCharacter = &g_LevelUpGameState->characters[i];
            if (partySlots[i] < MAX_PARTY_MEMBERS) {
                BattleEndSplitExperience(experience / (MAX_PARTY_MEMBERS - absent), partySlots[i], 0);
            } else {
                BattleEndSplitExperience(experience / 3, 0xFF, 1);
            }
            BattleEndApplyExperience();
        }
    }

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleWorkBlock.characterIds[i] != BATTLE_END_CHARACTER_NONE) {
            g_LevelUpCharacter = &g_LevelUpGameState->characters[g_BattleWorkBlock.characterIds[i]];
            g_LevelUpWork->levelsGained[i].level = g_LevelUpCharacter->level - g_LevelUpPreviousLevels[i][0];
            g_LevelUpWork->levelsGained[i].etherLevel =
                g_LevelUpCharacter->etherLevel - g_LevelUpPreviousLevels[i][1];
            if (g_LevelUpCharacter->characterId == CHARACTER_ID_BILLY) {
                g_LevelUpWork->levelUpStats[i].attack =
                    g_LevelUpCharacter->weaponData[0].attack + g_LevelUpCharacter->weaponData[3].attack;
            } else {
                g_LevelUpWork->levelUpStats[i].attack =
                    g_LevelUpCharacter->attack + g_LevelUpCharacter->weaponData[0].attack;
            }
            g_LevelUpWork->levelUpStats[i].hit = g_LevelUpCharacter->hitPercentage;
            g_LevelUpWork->levelUpStats[i].defense =
                g_LevelUpCharacter->defense + g_LevelUpCharacter->defenseFromAccessories;
            g_LevelUpWork->levelUpStats[i].evade = g_LevelUpCharacter->evadePercentage;
            g_LevelUpWork->levelUpStats[i].ether = g_LevelUpCharacter->ether;
            g_LevelUpWork->levelUpStats[i].etherDefense = g_LevelUpCharacter->etherDefense;
            g_LevelUpWork->levelUpStats[i].agility = g_LevelUpCharacter->agility;
        }
    }
}

// Sets the two experience gains: a reserve member's are three quarters of the share; a party
// slot's is split by its experience shares.
void BattleEndSplitExperience(u32 experience, s16 slot, s16 isReserve) {
    s16 share;
    s16 etherShare;

    if (isReserve == 1) {
        experience = experience * 3 / 4;
        g_LevelUpExperienceGain = experience;
        g_LevelUpEtherExperienceGain = experience;
        return;
    }

    share = g_LevelUpWork->slots[slot].state.experienceShare;
    etherShare = g_LevelUpWork->slots[slot].state.etherExperienceShare;
    if (share < 2) {
        share = 1;
    }
    if (etherShare < 2) {
        etherShare = 1;
    }
    g_LevelUpExperienceGain = experience * share / (share + etherShare);
    g_LevelUpEtherExperienceGain = experience * etherShare / (share + etherShare);
    if (g_LevelUpGameState->progressFlags & GAME_PROGRESS_UNSPLIT_EXPERIENCE) {
        g_LevelUpExperienceGain = experience;
        g_LevelUpEtherExperienceGain = experience;
    }
    if (g_LevelUpExperienceGain == 0) {
        g_LevelUpExperienceGain = 1;
    }
    if (g_LevelUpEtherExperienceGain == 0) {
        g_LevelUpEtherExperienceGain = 1;
    }
    if (g_LevelUpCharacter->accessoryEffectFlags5 & ACCESSORY5_EXPERIENCE_BOOST) {
        g_LevelUpExperienceGain += g_LevelUpExperienceGain >> 1;
        g_LevelUpEtherExperienceGain += g_LevelUpEtherExperienceGain >> 1;
    }
    if (g_LevelUpCharacter->accessoryEffectFlags5 & ACCESSORY5_ETHER_EXPERIENCE_BOOST) {
        g_LevelUpEtherExperienceGain += g_LevelUpEtherExperienceGain >> 1;
    }
    g_LevelUpWork->earnedExperience[slot][0] = g_LevelUpExperienceGain;
    g_LevelUpWork->earnedExperience[slot][1] = g_LevelUpEtherExperienceGain;
}

void BattleEndApplyExperience(void) {
    s32 remaining;

    g_LevelUpCharacter->experience += g_LevelUpExperienceGain;
    g_LevelUpCharacter->etherExperience += g_LevelUpEtherExperienceGain;
    if (g_LevelUpCharacter->level == LEVEL_UP_LEVEL_MAX && (g_LevelUpGameState->progressFlags & GAME_PROGRESS_UNSPLIT_EXPERIENCE)) {
        g_LevelUpExperienceGain = 0;
    }
    if (g_LevelUpCharacter->etherLevel == LEVEL_UP_LEVEL_MAX && (g_LevelUpGameState->progressFlags & GAME_PROGRESS_UNSPLIT_EXPERIENCE)) {
        g_LevelUpEtherExperienceGain = 0;
    }
    if (g_LevelUpCharacter->level == LEVEL_UP_LEVEL_MAX) {
        g_LevelUpExperienceGain = 0;
    }
    if (g_LevelUpCharacter->etherLevel == LEVEL_UP_LEVEL_MAX) {
        g_LevelUpEtherExperienceGain = 0;
    }

    remaining = g_LevelUpCharacter->experienceToNextLevel - g_LevelUpExperienceGain;
    if (remaining > 0) {
        g_LevelUpCharacter->experienceToNextLevel = remaining;
    } else {
        do {
            if (++g_LevelUpCharacter->level > LEVEL_UP_LEVEL_MAX && (g_LevelUpGameState->progressFlags & GAME_PROGRESS_UNSPLIT_EXPERIENCE)) {
                g_LevelUpCharacter->level--;
            }
            g_LevelUpCharacter->experienceToNextLevel =
                g_LevelUpTable->experienceForLevel[g_LevelUpCharacter->level - 1];
            BattleEndRaiseLevelStats();
            remaining += g_LevelUpCharacter->experienceToNextLevel;
        } while (remaining <= 0);
    }
    g_LevelUpCharacter->experienceToNextLevel = remaining;

    remaining = g_LevelUpCharacter->etherExperienceToNextLevel - g_LevelUpEtherExperienceGain;
    if (remaining > 0) {
        g_LevelUpCharacter->etherExperienceToNextLevel = remaining;
    } else {
        do {
            if (++g_LevelUpCharacter->etherLevel > LEVEL_UP_LEVEL_MAX && (g_LevelUpGameState->progressFlags & GAME_PROGRESS_UNSPLIT_EXPERIENCE)) {
                g_LevelUpCharacter->etherLevel--;
            }
            g_LevelUpCharacter->etherExperienceToNextLevel =
                g_LevelUpTable->experienceForLevel[g_LevelUpCharacter->etherLevel - 1];
            BattleEndRaiseEtherLevelStats();
            remaining += g_LevelUpCharacter->etherExperienceToNextLevel;
        } while (remaining <= 0);
    }
    g_LevelUpCharacter->etherExperienceToNextLevel = remaining;
}

void BattleEndRaiseLevelStats(void) {
    u8 high;
    u8 maxLevel;
    u8 level;

    high = 0;
    maxLevel = LEVEL_UP_SECOND_BAND_LEVEL;
    if (g_LevelUpCharacter->level >= LEVEL_UP_SECOND_BAND_LEVEL) {
        high = 1;
        maxLevel = LEVEL_UP_SECOND_BAND_END;
    }
    level = g_LevelUpCharacter->level;

    g_LevelUpCharacter->maxHp = BattleEndGrowMaxHp(g_LevelUpCharacter->maxHp, g_LevelUpCharacter->level);
    g_LevelUpCharacter->attack = BattleEndGrowStat(
        g_LevelUpCharacter->attack, g_LevelUpTable->characters[g_LevelUpCharacter->characterId].attack[high],
        maxLevel, level);
    g_LevelUpCharacter->defense = BattleEndGrowStat(
        g_LevelUpCharacter->defense, g_LevelUpTable->characters[g_LevelUpCharacter->characterId].defense[high],
        maxLevel, level);
    g_LevelUpCharacter->hitPercentage = BattleEndGrowStat(
        g_LevelUpCharacter->hitPercentage, g_LevelUpTable->characters[g_LevelUpCharacter->characterId].hit[high],
        maxLevel, level);
    g_LevelUpCharacter->evadePercentage = BattleEndGrowStat(
        g_LevelUpCharacter->evadePercentage,
        g_LevelUpTable->characters[g_LevelUpCharacter->characterId].evade[high], maxLevel, level);
}

void BattleEndRaiseEtherLevelStats(void) {
    u8 high;
    u8 maxLevel;
    u8 level;

    high = 0;
    maxLevel = LEVEL_UP_SECOND_BAND_LEVEL;
    if (g_LevelUpCharacter->etherLevel >= LEVEL_UP_SECOND_BAND_LEVEL) {
        high = 1;
        maxLevel = LEVEL_UP_SECOND_BAND_END;
    }
    level = g_LevelUpCharacter->etherLevel;

    g_LevelUpCharacter->maxMp = BattleEndGrowMaxMp(g_LevelUpCharacter->maxMp, g_LevelUpCharacter->etherLevel);
    g_LevelUpCharacter->ether = BattleEndGrowStat(
        g_LevelUpCharacter->ether, g_LevelUpTable->characters[g_LevelUpCharacter->characterId].ether[high],
        maxLevel, level);
    g_LevelUpCharacter->etherDefense = BattleEndGrowStat(
        g_LevelUpCharacter->etherDefense,
        g_LevelUpTable->characters[g_LevelUpCharacter->characterId].etherDefense[high], maxLevel, level);
}

// Whether a level raises a stat by one more point: the points per remaining level, as a percent
// chance rolled with a spread of +/-50.
static inline u8 BattleEndRollPoint(u8 value, u8 target, u8 maxLevel, u8 level) {
    s16 chance;

    chance = (target - value) * 100 / (maxLevel - level) + (rand() % BATTLE_PERCENT_ROLL_RANGE - 50);
    return chance >= 50;
}

u8 BattleEndGrowStat(u8 value, u8 target, u8 maxLevel, u8 level) {
    u8 result;

    result = value;
    result += BattleEndRollPoint(result, target, maxLevel, level);
    if (result > LEVEL_UP_STAT_MAX) {
        result = LEVEL_UP_STAT_MAX;
    }
    return result;
}

u16 BattleEndGrowMaxHp(u16 maxHp, u8 level) {
    s16 gain; // the points gained, then the new maximum

    if (level < LEVEL_UP_SECOND_BAND_LEVEL) {
        gain = (rand() % BATTLE_PERCENT_ROLL_RANGE) * (g_LevelUpTable->characters[g_LevelUpCharacter->characterId].maxHp[0] + LEVEL_UP_LEVEL_MAX - level - maxHp) / ((LEVEL_UP_SECOND_BAND_LEVEL - level) * 100) + 2;
        if (gain < 0) {
            gain = maxHp;
        } else {
            gain += maxHp;
        }
    } else {
        gain = (rand() % BATTLE_PERCENT_ROLL_RANGE) * ((g_LevelUpTable->characters[g_LevelUpCharacter->characterId].maxHp[1] - maxHp) / ((LEVEL_UP_SECOND_BAND_END + 1 - level) * 100)) * 2 + 2;
        if (gain < 0) {
            gain = maxHp;
        } else {
            gain += maxHp;
        }
    }
    if (gain > LEVEL_UP_MAX_HP_MAX) {
        gain = LEVEL_UP_MAX_HP_MAX;
    }
    return gain;
}

u8 BattleEndGrowMaxMp(u8 maxMp, u8 level) {
    u8 target;
    u8 maxLevel;

    if (level < LEVEL_UP_SECOND_BAND_LEVEL) {
        target = g_LevelUpTable->characters[g_LevelUpCharacter->characterId].maxMp[0];
        maxLevel = LEVEL_UP_LEVEL_MAX;
    } else {
        maxLevel = LEVEL_UP_SECOND_BAND_END;
        target = g_LevelUpTable->characters[g_LevelUpCharacter->characterId].maxMp[1];
    }
    maxMp += BattleEndRollPoint(maxMp, target, maxLevel, level);
    if (maxMp > LEVEL_UP_MAX_MP_MAX) {
        maxMp = LEVEL_UP_MAX_MP_MAX;
    }
    return maxMp;
}

void BattleEndLearnSkills(void) {
    u8 i;
    u8 learned;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_LevelUpCharacter = (GameCharacter *)&g_LevelUpWork->slots[i];
        if (g_LevelUpCharacter->activeEffectFlags1 & 0x8000) {
            continue;
        }

        switch (g_LevelUpCharacter->characterId) {
            case CHARACTER_ID_CHUCHU:
            case CHARACTER_ID_MARIA:
                break;
            default:
                learned = BattleEndLearnCommand(g_LevelUpCharacter->characterId);
                if (learned != 0) {
                    g_LevelUpWork->learnedCommands[i] = learned;
                }
                break;
        }
        if (g_LevelUpCharacter->characterId != CHARACTER_ID_EMERADA2) {
            learned = BattleEndLearnEther(g_LevelUpCharacter->characterId);
            if (learned != 0) {
                g_LevelUpWork->learnedEthers[i] = learned;
            }
        }
        switch (g_LevelUpCharacter->characterId) {
            case CHARACTER_ID_CHUCHU:
            case CHARACTER_ID_MARIA:
            case CHARACTER_ID_EMERADA2:
                break;
            default:
                BattleEndUnlockGearCommands(g_LevelUpCharacter->characterId);
                break;
        }
        switch (g_LevelUpCharacter->characterId) {
            case CHARACTER_ID_MARIA:
            case CHARACTER_ID_SHITAN2:
            case CHARACTER_ID_EMERADA2:
                break;
            default:
                BattleEndUnlockGearEthers(g_LevelUpCharacter->characterId);
                break;
        }
        if (g_LevelUpCharacter->characterId == CHARACTER_ID_MARIA) {
            BattleEndUnlockCharacter8GearCommands();
        }
        if (g_LevelUpCharacter->characterId == CHARACTER_ID_CHUCHU) {
            BattleEndUpdateCharacter7Gear();
        }
    }
}

u8 BattleEndLearnCommand(u8 characterId) {
    u8 i;
    u8 j;
    u8 count;
    u8 learned;
    u16 topBit; // the first command's bit in the learned masks

    count = LEVEL_UP_COMMAND_COUNT_BEFORE_HYPER;
    if (g_GameState.progressFlags & GAME_PROGRESS_HYPER_MODE) {
        count = LEVEL_UP_COMMAND_COUNT;
    }

    learned = LEVEL_UP_LIST_END;
    topBit = 0x8000;
    for (i = 0; i < count; i++) {
        if (!(g_GameState.skillRows[characterId].commandMask & (topBit >> i))) {
            if (g_LevelUpTable->characters[characterId].commandLevels[i] >
                g_GameState.characters[characterId].level) {
                break;
            }
            for (j = 0; j < BATTLE_ROW_USE_COUNT_ROWS; j++) {
                if (g_LevelUpTable->characters[characterId].commandUses[i][j] >
                    g_LevelUpCharacter->rowUseCounts[j]) {
                    break;
                }
            }
            if (j == BATTLE_ROW_USE_COUNT_ROWS) {
                learned = i;
                break;
            }
        }
    }

    if (learned == LEVEL_UP_LIST_END) {
        return 0;
    }
    g_GameState.skillRows[characterId].commandMask |= 0x8000 >> learned;
    return learned;
}

u8 BattleEndLearnEther(u8 characterId) {
    u8 i;
    u16 bit;

    bit = 0x8000;
    for (i = 0; i < LEVEL_UP_ETHER_COUNT; i++) {
        if (g_LevelUpTable->characters[characterId].etherLevels[i] == LEVEL_UP_LIST_END) {
            return 0;
        }
        if (g_GameState.characters[characterId].level >= g_LevelUpTable->characters[characterId].etherLevels[i] &&
            !(g_LevelUpGameState->skillRows[characterId].characterEtherMask & bit)) {
            g_LevelUpGameState->skillRows[characterId].characterEtherMask |= bit;
            return i + 1;
        }
        bit >>= 1;
    }
    return 0;
}

void BattleEndUnlockGearCommands(u8 characterId) {
    u8 i;
    u8 command;

    for (i = 0; i < LEVEL_UP_GEAR_COMMAND_COUNT; i++) {
        command = g_LevelUpTable->characters[characterId].gearCommandSources[i];
        if (command == LEVEL_UP_LIST_END) {
            break;
        }
        if (g_LevelUpGameState->skillRows[characterId].commandMask & (0x8000 >> (command - 1))) {
            g_LevelUpGameState->skillRows[characterId].gearCommandMask |= 0x8000 >> (i + 3);
        }
    }
}

void BattleEndUnlockCharacter8GearCommands(void) {
    u8 i;
    u8 level;
    u16 bit;

    for (i = 0; i < LEVEL_UP_GEAR_COMMAND_COUNT; i++) {
        level = g_LevelUpTable->characters[CHARACTER_ID_MARIA].gearCommandSources[i];
        if (level == LEVEL_UP_LIST_END) {
            break;
        }
        if (g_GameState.characters[CHARACTER_ID_MARIA].level >= level) {
            bit = 0x1000 >> i;
            if (!(g_LevelUpGameState->skillRows[CHARACTER_ID_MARIA].gearCommandMask & bit)) {
                g_LevelUpGameState->skillRows[CHARACTER_ID_MARIA].gearCommandMask |= bit;
            }
        }
    }
}

void BattleEndUnlockGearEthers(u8 characterId) {
    u8 i;
    u8 ether;

    for (i = 0; i < LEVEL_UP_GEAR_ETHER_COUNT; i++) {
        ether = g_LevelUpTable->characters[characterId].gearEtherSources[i];
        if (ether == 0) {
            break;
        }
        if (g_LevelUpGameState->skillRows[characterId].characterEtherMask & (0x8000 >> (ether - 1))) {
            g_LevelUpGameState->skillRows[characterId].gearEtherMask |= 0x8000 >> i;
        }
    }
}

void BattleEndUpdateCharacter7Gear(void) {
    GameState *gameState;

    gameState = g_LevelUpGameState;
    gameState->gears[7].maxHp = g_LevelUpCharacter->maxHp * 200;
    gameState->gears[7].engineOutput = g_LevelUpCharacter->attack / 5 + 1;
    gameState->gears[7].baseDefense = g_LevelUpCharacter->maxHp * 10;
    gameState->gears[7].baseEtherDefense = g_LevelUpCharacter->maxHp * 10;
}

void BattleEndRaiseActionPoints(void) {
    u8 i;
    GameCharacter *character;
    GameSkillRow *row;

    for (i = 0; i < LEVEL_UP_CHARACTER_COUNT; i++) {
        character = &g_LevelUpGameState->characters[i];
        row = &g_LevelUpGameState->skillRows[i];
        if (row->gaugeMax == BATTLE_GAUGE_MAX) {
            continue;
        }
        switch (row->gaugeMax) {
            case 3:
                if (character->level >= g_LevelUpTable->characters[i].actionPointLevels[0]) {
                    row->gaugeMax = 4;
                }
                break;
            case 4:
                if (character->level >= g_LevelUpTable->characters[i].actionPointLevels[1]) {
                    row->gaugeMax = 5;
                }
                break;
            case 5:
                if (character->level >= g_LevelUpTable->characters[i].actionPointLevels[2]) {
                    row->gaugeMax = 6;
                }
                break;
            case 6:
                if (character->level >= 50 && (g_GameState.progressFlags & GAME_PROGRESS_HYPER_MODE)) {
                    row->gaugeMax = BATTLE_GAUGE_MAX;
                }
                break;
        }
    }
}

void BattleEndUnlockLevelGearCommands(void) {
    u8 i;
    u8 characterId;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        characterId = g_BattleWorkBlock.slots[i].characterId;
        if (g_GameState.characters[characterId].level >= 50) {
            g_GameState.skillRows[characterId].gearCommandMask |= 8;
        }
        if (g_GameState.characters[characterId].level >= 60) {
            g_GameState.skillRows[characterId].gearCommandMask |= 4;
        }
        if (g_GameState.characters[characterId].level >= 70) {
            g_GameState.skillRows[characterId].gearCommandMask |= 2;
        }
    }
}

void BattleEndRollItemDrops(void) {
    u8 i;
    u8 rare;
    s32 firstEnemyBit; // the bit of the first enemy slot in defeatedEnemyMask
    BattleTableEntry *entry;

    rare = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_LevelUpCharacter = (GameCharacter *)&g_LevelUpWork->slots[i];
        if (g_LevelUpCharacter->accessoryEffectFlags5 & ACCESSORY5_RARE_DROP) {
            rare = 1;
        }
    }

    firstEnemyBit = 1;
    for (i = 0; i < BATTLE_OTHER_SLOT_COUNT; i++) {
        g_LevelUpWork->droppedItemIds[i] = 0;
        if (g_LevelUpWork->defeatedEnemyMask & (firstEnemyBit << i)) {
            entry = &g_LevelUpWork->slots[MAX_PARTY_MEMBERS + i];
            g_LevelUpCharacter = (GameCharacter *)entry;
            if (rand() % BATTLE_PERCENT_ROLL_RANGE < entry->state.drops.chances[0] || rare == 1) {
                g_LevelUpWork->droppedItemKinds[i] = entry->state.drops.kinds[0];
                g_LevelUpWork->droppedItemIds[i] = entry->state.drops.itemIds[0];
            } else if (rand() % BATTLE_PERCENT_ROLL_RANGE < entry->state.drops.chances[1]) {
                g_LevelUpWork->droppedItemKinds[i] = entry->state.drops.kinds[1];
                g_LevelUpWork->droppedItemIds[i] = entry->state.drops.itemIds[1];
            }
        }
    }
}
