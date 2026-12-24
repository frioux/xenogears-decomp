#ifndef _XENO_BATTLE_END_RESULTS_H
#define _XENO_BATTLE_END_RESULTS_H

#include "common.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle/menu.h"
#include "battle/results.h"
#include "battle_end/level_up.h"

// The screens shown after a battle: the experience page, then a window per character for the stats
// a level-up raised and one per skill learned, then the gold and the items.

#define RESULTS_GOLD_MAX 9999999

// The rows of the stat page, one per BattleStatSnapshot stat.
#define BATTLE_END_STAT_ROW_COUNT 7
// The experience page: one band of this height per party slot, each with these many label sprites.
#define BATTLE_END_PARTY_ROW_HEIGHT 32
#define BATTLE_END_ROW_LABEL_COUNT 18
#define BATTLE_END_HEADING_COUNT 7
#define BATTLE_END_DROP_COUNT 8

// The icons these screens take from the action rows' icon tables (g_BattleActionRowIconSprites).
#define BATTLE_END_ICON_SPOILS 10
#define BATTLE_END_ICON_GOLD 11
#define BATTLE_END_ICON_LEARNED 14

// The first of the party portraits' sprite ids, one per party slot.
#define BATTLE_END_SPRITE_PORTRAIT_FIRST 0xFC
// The sound of each step of the experience count and of the spoils window opening.
#define BATTLE_END_SOUND_TALLY 0x5B

// Appends one sprite package to a list of double-buffered prims.
// A stat bar at 100%: 64 pixels, in hundredths.
#define BATTLE_END_STAT_BAR_WIDTH_X100 6400
// BattleEndInitStatBarPolys modes for the part of a bar a level gained or lost, and the
// sign sprites that go with them.
#define BATTLE_END_BAR_COLOR_GAIN 2
#define BATTLE_END_BAR_COLOR_LOSS 3
#define BATTLE_END_SPRITE_GAIN_SIGN 0xE3
#define BATTLE_END_SPRITE_LOSS_SIGN 0xE5

#define DRAW_PACKAGE(pBlock, prims, list, sprite, x, y) \
    (pBlock)->list.count += BattleDrawSpritePackage(sprite, &(pBlock)->prims[(pBlock)->list.count * 2], x, y)

// The block of the level-up, skill and spoils windows. Every prim is a pair, one for each frame
// buffer.
typedef struct {
    /* 0x0000 */ POLY_FT4 namePrims[4 * 2]; // the character the level-up or skill window is about
    /* 0x0140 */ POLY_FT4 labelPrims[67 * 2];
    /* 0x1630 */ POLY_FT4 maxHpPrims[3 * 2];
    /* 0x1720 */ POLY_FT4 maxMpPrims[2 * 2];
    /* 0x17C0 */ POLY_FT4 maxHpGainPrims[4 * 2];
    /* 0x1900 */ POLY_FT4 maxMpGainPrims[3 * 2];
    /* 0x19F0 */ POLY_FT4 statPrims[BATTLE_END_STAT_ROW_COUNT][3 * 2];
    /* 0x2080 */ POLY_FT4 statGainPrims[BATTLE_END_STAT_ROW_COUNT][4 * 2];
    /* 0x2940 */ POLY_G4 statBars[BATTLE_END_STAT_ROW_COUNT][2];
    /* 0x2B38 */ POLY_G4 statGainBars[BATTLE_END_STAT_ROW_COUNT][2];
    /* 0x2D30 */ POLY_FT4 headingPrims[BATTLE_END_HEADING_COUNT][2];
    /* 0x2F60 */ POLY_FT4 goldGainedPrims[6][2];
    /* 0x3140 */ POLY_FT4 goldTotalPrims[9][2];
    /* 0x3410 */ POLY_FT4 titlePrims[2][2]; // the spoils window's, then the gold window's
    /* 0x34B0 */ POLY_FT4 learnedPrims[2][2]; // the icon, then the skill's name
    /* 0x3550 */ POLY_FT4 dropNamePrims[BATTLE_END_DROP_COUNT][2];
    /* 0x37D0 */ POLY_FT4 dropCountPrims[BATTLE_END_DROP_COUNT][2];
    /* 0x3A50 */ BattlePrimList name;
    /* 0x3A52 */ BattlePrimList label;
    /* 0x3A54 */ BattlePrimList maxHp;
    /* 0x3A56 */ BattlePrimList maxHpGain;
    /* 0x3A58 */ BattlePrimList maxMp;
    /* 0x3A5A */ BattlePrimList maxMpGain;
    /* 0x3A5C */ u8 statCounts[BATTLE_END_STAT_ROW_COUNT];
    /* 0x3A63 */ u8 statPrimStarts[BATTLE_END_STAT_ROW_COUNT];
    /* 0x3A6A */ u8 statGainCounts[BATTLE_END_STAT_ROW_COUNT];
    /* 0x3A71 */ u8 statGainPrimStarts[BATTLE_END_STAT_ROW_COUNT];
    /* 0x3A78 */ u8 statBarBuffers[BATTLE_END_STAT_ROW_COUNT];
    /* 0x3A7F */ BattlePrimList heading;
    /* 0x3A81 */ BattlePrimList goldGained;
    /* 0x3A83 */ BattlePrimList goldTotal;
    /* 0x3A85 */ BattlePrimList drop; // of dropNamePrims and dropCountPrims
    /* 0x3A87 */ u8 titleBuffer;
    /* 0x3A88 */ u8 learnedBuffers[2];
    /* 0x3A8A */ u8 unk3A8A[2];
} BattleResultsWork; // Size: 0x3A8C

extern BattleResultsWork *g_BattleResultsWork;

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

// The stat bar being built (BattleEndSetStatBarValues).
extern s32 g_BattleStatBarFrom;
extern s32 g_BattleStatBarTo;
extern s32 g_BattleStatBarGain;
extern s32 g_BattleStatBarWidth;
extern s32 g_BattleStatBarGainWidth;
extern u8 g_BattleStatBarGainColor; // BattleEndInitStatBarPolys mode
extern u8 g_BattleStatBarSignSprite;
extern u8 g_BattleEndFanfarePlayed;

extern u8 g_BattleResultHeadingSpriteIds[];
extern s16 g_BattleResultHeadingXs[];
extern s16 g_BattleResultHeadingYs[];


extern u8 g_BattleTurnLoopDisabled;
extern u8 g_BattleOverlayEnabled;
extern void *g_BattleOverlayHeapBlock1;
extern void *g_BattleOverlayHeapBlock2;
extern u8 g_BattleExitPlaysMovie;
extern u8 g_BattleAllySpriteOverride;

extern u8 *g_BattleItemDescStringTable;
extern u8 *g_BattleActionMessageBank;

extern s32 BattleDrawSpritePackage(s32 id, POLY_FT4 *pPrims, s16 x, s16 y);
extern void BattleLoadPartyMemberTextures(u8 *pTimData, u8 firstSpriteId);
extern void BattleFreeBattleResources(void);
extern void GamePartyReloadSkinsFromFieldArchive(void);

// main/misc1 and misc2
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

// main/misc3
extern void BattleEndWaitForConfirm(void);
extern void BattleEndShowLearnedSkills(u8 slot);
extern void BattleEndDrawHeadings(void);
extern void BattleEndDrawGoldDigits(u32 gold);
extern void BattleEndDrawWindowTitles(void);
extern void BattleEndAddToInventory(u8 id, u8 count, u8 *ids, u8 *quantities, u8 size);
extern void BattleEndAddDropsToInventory(u8 *ids, u8 *counts, u8 *kinds);
extern void BattleEndGatherDrops(u8 *ids, u8 *counts, u8 *kinds);
extern void BattleEndDrawDropList(void);
extern void BattleEndOpenResultsScreen(void);
extern void BattleEndCountExperience(void);
extern void BattleEndShowLevelUps(void);
extern void BattleEndShowSpoils(u32 gold);
extern void BattleEndShowResults(u32 gold);
extern void BattleEndLoadAssets(void);
extern void BattleEndCollectSpoils(void);
extern void BattleEndStoreItemStocks(void);
extern void BattleEndMain(void);

#endif
