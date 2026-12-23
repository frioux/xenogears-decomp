#ifndef _XENO_BATTLE_RESULTS_H
#define _XENO_BATTLE_RESULTS_H

#include "psyq/libgpu.h"
#include "battle/actor.h"

// What the battle and the overlay that ends it (battle_end) share: battle_end builds the
// experience page and the battle's frame update counts it up.

// One double-buffered sprite package list: how many packages it holds and the buffer half
// they were last built in.
typedef struct {
    /* 0x0 */ u8 count;
    /* 0x1 */ u8 primStart;
} BattlePrimList; // Size: 0x2

// The experience page's block for one party slot. The sprite prims are double-buffered pairs:
// package n of a list is elements n * 2 and n * 2 + 1.
typedef struct {
    /* 0x0000 */ POLY_FT4 namePrims[4 * 2];
    /* 0x0140 */ POLY_FT4 labelPrims[20 * 2];
    /* 0x0780 */ POLY_FT4 levelPrims[3 * 2];
    /* 0x0870 */ POLY_FT4 etherLevelPrims[3 * 2];
    /* 0x0960 */ POLY_FT4 hpPrims[3 * 2];
    /* 0x0A50 */ POLY_FT4 maxHpPrims[3 * 2];
    /* 0x0B40 */ POLY_FT4 mpPrims[2 * 2];
    /* 0x0BE0 */ POLY_FT4 maxMpPrims[2 * 2];
    /* 0x0C80 */ POLY_FT4 experiencePrims[8 * 2];
    /* 0x0F00 */ POLY_FT4 etherExperiencePrims[8 * 2];
    /* 0x1180 */ POLY_FT4 earnedExperiencePrims[7 * 2];
    /* 0x13B0 */ POLY_FT4 earnedEtherExperiencePrims[7 * 2];
    /* 0x15E0 */ BattlePrimList name;
    /* 0x15E2 */ BattlePrimList label;
    /* 0x15E4 */ BattlePrimList level;
    /* 0x15E6 */ BattlePrimList etherLevel;
    /* 0x15E8 */ BattlePrimList hp;
    /* 0x15EA */ BattlePrimList maxHp;
    /* 0x15EC */ BattlePrimList mp;
    /* 0x15EE */ BattlePrimList maxMp;
    /* 0x15F0 */ BattlePrimList experience;
    /* 0x15F2 */ BattlePrimList etherExperience;
    /* 0x15F4 */ BattlePrimList earnedExperience;
    /* 0x15F6 */ BattlePrimList earnedEtherExperience;
    /* 0x15F8 */ u8 showEtherExperience; // slot 0's: the ether level and ether experience rows are drawn too
    /* 0x15F9 */ u8 countersRunning; // slot 0's: the count-up runs until every slot is done
    /* 0x15FA */ u8 experienceCounted; // the slot's experience count is done
    /* 0x15FB */ u8 etherExperienceCounted;
} BattleResultsSlot; // Size: 0x15FC

// One per party slot
extern BattleResultsSlot *g_BattleResultsSlots[];

// The skill masks each party character had as the battle began: battle_end shows what is new.
typedef struct {
    /* 0x0 */ u16 commandMask;
    /* 0x2 */ u16 characterEtherMask;
} BattleLearnedSkills; // Size: 0x4

extern BattleLearnedSkills g_BattlePartyLearnedSkills[MAX_PARTY_MEMBERS];

#endif
