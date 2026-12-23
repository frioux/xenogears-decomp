#ifndef _XENO_BATTLE_END_RESULTS_H
#define _XENO_BATTLE_END_RESULTS_H

#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/menu.h"

// The screens shown after a battle: experience, then the stats a level-up raises, then the spoils.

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
    /* 0x15F8 */ u8 showEtherExperience; // the ether level and ether experience rows are drawn too
    /* 0x15F9 */ u8 countersRunning;
    /* 0x15FA */ u8 experienceCounted;
    /* 0x15FB */ u8 etherExperienceCounted;
} BattleResultsSlot; // Size: 0x15FC (lower bound)

// The rows of the stat page, one per BattleStatSnapshot stat.
#define BATTLE_END_STAT_ROW_COUNT 7

// Appends one sprite package to a list of double-buffered prims.
#define DRAW_PACKAGE(pBlock, prims, list, sprite, x, y) \
    (pBlock)->list.count += BattleDrawSpritePackage(sprite, &(pBlock)->prims[(pBlock)->list.count * 2], x, y)

// The stat and spoils pages' block.
typedef struct {
    /* 0x0000 */ POLY_FT4 namePrims[4 * 2];
    /* 0x0140 */ POLY_FT4 labelPrims[67 * 2];
    /* 0x1630 */ POLY_FT4 maxHpPrims[3 * 2];
    /* 0x1720 */ POLY_FT4 maxMpPrims[2 * 2];
    /* 0x17C0 */ POLY_FT4 maxHpGainPrims[4 * 2];
    /* 0x1900 */ POLY_FT4 maxMpGainPrims[3 * 2];
    /* 0x19F0 */ POLY_FT4 statPrims[7][3 * 2];
    /* 0x2080 */ POLY_FT4 statGainPrims[7][4 * 2];
    /* 0x2940 */ POLY_G4 statBars[7][2];
    /* 0x2B38 */ POLY_G4 statGainBars[7][2];
    /* 0x2D30 */ POLY_FT4 unk2D30[7 * 2];
    /* 0x2F60 */ POLY_FT4 unk2F60[6 * 2];
    /* 0x3140 */ POLY_FT4 unk3140[9 * 2];
    /* 0x3410 */ POLY_FT4 unk3410[2][2];
    /* 0x34B0 */ POLY_FT4 unk34B0[2][2];
    /* 0x3550 */ POLY_FT4 spoilNamePrims[8][2];
    /* 0x37D0 */ POLY_FT4 spoilCountPrims[8][2];
    /* 0x3A50 */ BattlePrimList name;
    /* 0x3A52 */ BattlePrimList label;
    /* 0x3A54 */ BattlePrimList maxHp;
    /* 0x3A56 */ BattlePrimList maxHpGain;
    /* 0x3A58 */ BattlePrimList maxMp;
    /* 0x3A5A */ BattlePrimList maxMpGain;
    /* 0x3A5C */ u8 statCounts[7];
    /* 0x3A63 */ u8 statPrimStarts[7];
    /* 0x3A6A */ u8 statGainCounts[7];
    /* 0x3A71 */ u8 statGainPrimStarts[7];
    /* 0x3A78 */ u8 statBarBuffers[7];
    /* 0x3A7F */ u8 unk3A7F;
    /* 0x3A80 */ u8 unk3A80; // prim start of unk2D30
    /* 0x3A81 */ BattlePrimList unk3A81; // of unk2F60
    /* 0x3A83 */ BattlePrimList unk3A83; // of unk3140
    /* 0x3A85 */ u8 spoilCount;
    /* 0x3A86 */ u8 spoilBuffer;
    /* 0x3A87 */ u8 unk3A87; // buffer of unk3410
    /* 0x3A88 */ u8 unk3A88[2]; // buffers of unk34B0
} BattleStatPanel;

// g_BattleSlotMenuStatus, spelled from the symbol of its second byte: every field this
// overlay reads is past it, and that is the symbol it links against.
#define BATTLE_END_SLOT_STATUS ((BattleSlotMenuStatus *)(g_BattleSlotInGear - 1))

// One slot each; battle/main/misc14 declares a partial view of the same blocks.
extern BattleResultsSlot *g_BattleEffectTimerSlots[];
extern BattleStatPanel *g_BattleStatPanel;

// The experience page's labels: sprite, then where each goes relative to its party row.
extern u8 g_BattleResultsLabelSprites[];
extern s16 g_BattleResultsLabelXs[];
extern s16 g_BattleResultsLabelYs[];
// The stat page's labels, three bytes each: the sprite (0xFF for none), whether it is tinted,
// and which of the two label colours it gets.
#define BATTLE_STAT_LABEL_SIZE 3
extern u8 g_BattleStatLabels[];
extern s16 g_BattleStatLabelXs[];
extern s16 g_BattleStatLabelYs[];

// The glyph ids BattleParseNumberToDigits fills, most significant first: battle's
// g_BattleNumberDigits. Spelled from the symbol of its last three, the only one this
// overlay links against.
#define BATTLE_END_NUMBER_DIGITS (g_BattleValueDigits - 6)

// The stat bar being built (BattleEndSetStatBarValues).
extern s32 g_BattleStatBarFrom;
extern s32 g_BattleStatBarTo;
extern s32 g_BattleStatBarGain;
extern s32 g_BattleStatBarWidth;
extern s32 g_BattleStatBarGainWidth;
extern u8 g_BattleStatBarGainColor; // BattleEndInitStatBarPolys mode
extern u8 g_BattleStatBarSignSprite;
extern u8 g_BattleEndFanfarePlayed;

extern s32 BattleDrawSpritePackage(s32 id, POLY_FT4 *pPrims, s16 x, s16 y);

extern void BattleEndDrawExperiencePrims(void);
extern void BattleEndDrawStatPrims(void);
extern void BattleEndDrawSpoilPrims(void);
extern void BattleEndDrawResultPrims(void);
extern void BattleEndBuildNameSprites(void);
extern void BattleEndBuildExperienceLabels(void);
extern void BattleEndBuildPointDigits(void);
extern void BattleEndBuildLevelDigits(u8 showNewLevels);
extern void BattleEndBuildExperienceDigits(void);
extern void BattleEndBuildEarnedExperienceDigits(void);
extern void BattleEndInitStatBarPolys(POLY_G4* pPolys, u8 mode);
extern void BattleEndTintSprites(POLY_FT4* pPolys, u8 mode, u8 count, u8 startIndex);
extern void BattleEndSetStatBarValues(u8 from, u8 to, s32 max);
extern s32 BattleEndGetMaxStat(u8 slot);
extern void BattleEndBuildStatLabels(u8 slot);
extern void BattleEndBuildMaxHpDigits(u8 slot);
extern void BattleEndBuildMaxMpDigits(u8 slot);
extern void BattleEndBuildMaxHpGainDigits(u8 slot);
extern void BattleEndBuildMaxMpGainDigits(u8 slot);
extern void BattleEndBuildPointGainSprites(u8 slot);
extern void BattleEndBuildStatRows(u8 slot);
extern void BattleEndPlaySound(u8 soundId);
extern void BattleEndPlayFanfare(void);

#endif
