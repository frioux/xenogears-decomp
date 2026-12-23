#ifndef _XENO_BATTLE_START_SETUP_H
#define _XENO_BATTLE_START_SETUP_H

#include "common.h"

// What the set-up of battle_start reads that no other overlay's header declares.

// The enemies of an encounter: the slots from MAX_PARTY_MEMBERS up.
#define BATTLE_ENCOUNTER_ENEMY_COUNT 8

// The record of the encounter being fought (g_BattleEncounterRecord), copied in by BattleRunScene.
typedef struct {
    /* 0x00 */ u8 formation; // picks the encounter's pair of archive files
    /* 0x01 */ u8 flags;     // BATTLE_ENCOUNTER_*
    /* 0x02 */ u8 unk2[2];
    /* 0x04 */ u8 partyAreas[4];
    /* 0x08 */ u8 enemyIds[BATTLE_ENCOUNTER_ENEMY_COUNT];   // low 7 bits the actor id, bit 7 in a gear
    /* 0x10 */ u8 enemyFlags[BATTLE_ENCOUNTER_ENEMY_COUNT]; // bit 7 the slot's flags, bit 0 its unk5
    /* 0x18 */ u8 enemyAreas[BATTLE_ENCOUNTER_ENEMY_COUNT]; // low 7 bits the area, bit 7 the side faced
} BattleEncounterRecord; // Size: 0x20

#define BATTLE_ENCOUNTER_ALLY_SPRITES 0x10  // g_BattleAllySpriteOverride
#define BATTLE_ENCOUNTER_EVENT_OVERLAY 0x20 // g_BattleOverlayEnabled
#define BATTLE_ENCOUNTER_NO_GEAR_CALL 0x40  // command 7 of the menu is disabled
#define BATTLE_ENCOUNTER_NO_COMMAND_8 0x80  // and command 8

extern BattleEncounterRecord g_BattleEncounterRecord;

#endif
