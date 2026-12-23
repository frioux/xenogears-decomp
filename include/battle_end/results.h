#ifndef _XENO_BATTLE_END_RESULTS_H
#define _XENO_BATTLE_END_RESULTS_H

#include "common.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/battle_work.h"
#include "battle_end/level_up.h"

// The results screen after a battle (battle_end/main/misc3): the experience and gold it gives,
// the level-ups and new skills, and what the enemies dropped.

#define RESULTS_GOLD_MAX 9999999

// The work block of the screen (g_BattleResultsWork). Every prim is a pair, one for each frame
// buffer; each group has the count of pairs built and the buffer it was last built for.
typedef struct {
    /* 0x0000 */ POLY_FT4 portraitPrims[1][2]; // the sprite package of the character who learned something
    /* 0x0050 */ u8 unk50[0x2D30 - 0x50];
    /* 0x2D30 */ POLY_FT4 headingPrims[7][2];
    /* 0x2F60 */ POLY_FT4 goldGainedPrims[6][2];
    /* 0x3140 */ POLY_FT4 goldTotalPrims[9][2];
    /* 0x3410 */ POLY_FT4 spoilsTitlePrims[2];
    /* 0x3460 */ POLY_FT4 goldTitlePrims[2];
    /* 0x34B0 */ POLY_FT4 learnedIconPrims[2];
    /* 0x3500 */ POLY_FT4 learnedNamePrims[2];
    /* 0x3550 */ POLY_FT4 dropNamePrims[8][2];
    /* 0x37D0 */ POLY_FT4 dropCountPrims[8][2];
    /* 0x3A50 */ u8 portraitCount;
    /* 0x3A51 */ u8 portraitBuffer;
    /* 0x3A52 */ u8 unk3A52[0x3A7F - 0x3A52];
    /* 0x3A7F */ u8 headingCount;
    /* 0x3A80 */ u8 headingBuffer;
    /* 0x3A81 */ u8 goldGainedCount;
    /* 0x3A82 */ u8 goldGainedBuffer;
    /* 0x3A83 */ u8 goldTotalCount;
    /* 0x3A84 */ u8 goldTotalBuffer;
    /* 0x3A85 */ u8 dropCount;
    /* 0x3A86 */ u8 dropBuffer;
    /* 0x3A87 */ u8 titleBuffer;
    /* 0x3A88 */ u8 learnedIconBuffer;
    /* 0x3A89 */ u8 learnedNameBuffer;
    /* 0x3A8A */ u8 unk3A8A[2];
} BattleResultsWork; // Size: 0x3A8C

// One party slot's block of the experience count-up (g_BattleEffectTimerSlots), as
// battle/main/misc14 steps it.
typedef struct {
    /* 0x0000 */ u8 unk0[0x15F8];
    /* 0x15F8 */ u8 hasSecondCounter; // set while the slot has two counters to step, not one
    /* 0x15F9 */ u8 countersRunning;  // cleared once both of the slot's counters are done
    /* 0x15FA */ u8 firstCounterDone;
    /* 0x15FB */ u8 secondCounterDone;
} BattleEffectTimerSlot; // Size: 0x15FC

extern BattleResultsWork *g_BattleResultsWork;
extern BattleEffectTimerSlot *g_BattleEffectTimerSlots[];
extern u8 g_BattleResultHeadingSpriteIds[];
extern s16 g_BattleResultHeadingXs[];
extern s16 g_BattleResultHeadingYs[];
extern u8 g_BattleCellItemIds[]; // the item of each command menu cell, beside BattleWorkBlock.commandCellUses

extern u8 g_BattleNumberDigits[];
extern u8 g_BattleTurnLoopDisabled;
extern u8 g_BattleOverlayEnabled;
extern void *g_BattleOverlayHeapBlock1;
extern void *g_BattleOverlayHeapBlock2;
extern u8 g_BattleExitPlaysMovie;
extern u8 g_BattleAllySpriteOverride;
// Views of battle data this overlay's code reaches. It links against the addresses it refers to
// (battle's own symbols the overlay never names whole, so splat does not list them for it).
extern u8 g_BattleEncounterFlags;          // g_BattleEncounterRecord[1]
extern u8 g_BattleSlotRemovedFlags[8][4];  // g_BattleSlotScriptFlags[i].removed

// A battle slot in g_BattleStateWork.slots, from its actorId on.
typedef struct {
    /* 0x00 */ u8 actorId; // 0x7F for none
    /* 0x01 */ u8 flags;
    /* 0x02 */ u8 unk2[0x1A];
} BattleSlotActor; // Size: 0x1C

extern BattleSlotActor g_BattleSlotActors[];

// A row of the action-row sprite table (g_BattleActionRowIconSprites and its Us and Vs).
typedef struct {
    /* 0x0 */ u8 width;
    /* 0x1 */ u8 unk1;
    /* 0x2 */ u8 u;
    /* 0x3 */ u8 v;
} BattleResultIcon; // Size: 0x4

extern BattleResultIcon g_BattleSpoilsTitleIcon;
extern BattleResultIcon g_BattleGoldTitleIcon;
extern BattleResultIcon g_BattleLearnedIcon;
extern s32 g_BattleBufferIndex[]; // g_BattleStateWork.bufferIndex
extern u8 *g_BattleItemDescStringTable;
extern u8 *g_BattleActionMessageBank;

extern s32 BattleDrawSpritePackage(s32 id, POLY_FT4 *pPrims, s16 x, s16 y);
extern void BattleLoadPartyMemberTextures(u8 *pTimData, u8 firstSpriteId);
extern void BattleFreeBattleResources(void);
extern void GamePartyReloadSkinsFromFieldArchive(void);

// What battle/main/misc1's battle reset copied of each party character's learned masks, to tell
// what is new.
typedef struct {
    /* 0x0 */ u16 commandMask;
    /* 0x2 */ u16 characterEtherMask;
} BattleSlotLimits; // Size: 0x4

extern BattleSlotLimits g_BattlePartyConditionMasks[MAX_PARTY_MEMBERS];

// battle_end/main/misc1 and misc2
extern void func_801DE5C4(void);
extern void func_801DE69C(void);
extern void func_801DEA18(void);
extern void func_801DEDC0(u8 arg);
extern void func_801DF270(void);
extern void func_801DF4C0(void);
extern void func_801DFAA8(u8 slot);
extern void func_801E03B8(u8 slot);
extern void func_801E03FC(u8 slot);
extern void func_801E09C0(u8 soundId);
extern void func_801E09F4(void);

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
extern void func_801E252C(void);

#endif
