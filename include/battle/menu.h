#ifndef _XENO_BATTLE_MENU_H
#define _XENO_BATTLE_MENU_H

#include "common.h"
#include "psyq/libgpu.h"

// The battle menus, slot panels, command input and message text (misc1-3, misc11-17).
// Declarations two or more units agree on; a unit whose own declaration differs keeps it.

// The two bytes of the menu's event history: `last` is the event the menu had last
// frame (the shared header's g_BattleLastMenuEvent), `previous` the event before it.
typedef struct {
    /* 0x0 */ u8 previous;
    /* 0x1 */ u8 last;
} BattleMenuEventHistory; // Size: 0x2

extern void BattleSetOverlayArg(u8 overlayArg);
extern s32 BattleUpdateFrame(void);
extern void BattleTickSlotCountdowns(void);
extern void BattleRenderSlotHpAndMaxHpDigits(s32 slot, u8 shadeMode);
extern void BattleRenderSlotGearHpDigits(s32 slot, u8 shadeMode);
extern s32 BattleBuildSlotHpDigits(s32 slot, u8 inGear);
extern void BattleRenderSlotGaugeDigits(s32 slot);

extern void BattleDrawFrameByScreenMode(void);
extern void BattleInitPanelMove(s32 slot);
extern void BattleStepPanelMove(s32 slot);
extern void BattleLoadImageAndSync(RECT *pRect, u_long *pData);
extern s32 BattleDrawSpritePackageHalfScale(s32 id, POLY_FT4 *pPrims, s16 x, s16 y);

extern void BattleSetPrimGrey80BlendModeFromGlobal(POLY_FT4 *p);
extern void BattleSetPrimGrey40BlendSub(POLY_FT4 *p);
extern void BattleSetPolyFT4RectH13(POLY_FT4 *p, u16 x, u16 y, u8 u, u8 v, u8 w);
extern void BattleSetPolyFT4Rect(POLY_FT4 *p, s16 x, s16 y, u8 u, u8 v, s16 w, s16 h);
extern void BattleLoadActionRowGraphics(void);
extern void BattleInitSlotPrims(u8 index);
extern void BattleAllocPacketPrimitives(void);
extern void BattleFreePacketPrimitives(void);
extern void BattleInitPulseTrianglePrims(void);
extern void BattleHidePulseTriangles(void);
extern void BattleInitTileTextures(void);
extern void BattleInitTextSlotGraphics(void);
extern void BattleResetSlotCountdowns(u8 *pOutFlags);
extern void BattleCommitQueuedCommand(u8 actorSlotId, u8 argIndex);
extern void BattleQueueCommandFA(u8 argIndex, u8 actorSlotId);
extern void BattleQueueCommandF7(u8 param, u8 actorSlotId);

extern void BattleLoadSlotStringTable(u8 slot);
extern void BattleRunSlotTurnMenu(u8 slot);
extern s32 BattleFindLowestCountdownOtherSlot(u8 slot);
extern void BattleQueueCommandFE(u8 slot);
extern void BattleFinishCommandAndFreeMenuAssets(void);
extern void BattleSetActorFlag34(u8 index);
extern void BattleRunAutoSlotCommand(u8 slot);

extern void BattleAdvanceSlotMenuStateAttack(u8 slot);
extern void BattleAdvanceSlotMenuStateItem(u8 slot);
extern void BattleAdvanceSlotMenuStateGuard(u8 slot);
extern void BattleAdvanceSlotMenuStateAbility(u8 slot);
extern void BattleInitTargetSlotFlags(s32 slot);
extern void BattleAppendCommandRecord(u8 slot);
extern void BattleAdvanceSlotMenuStateCombo(u8 slot);
extern void BattleAdvanceSlotMenuStateSecondItem(u8 slot);
extern void BattleAdvanceSlotMenuStateEscape(u8 slot);
extern void BattleCallInGear(u8 slot);

extern void BattleAdvanceSlotMenuStateCallGear(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearAttack(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearItem(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateCharge(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearAbility(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearBooster(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearSecondItem(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearEscape(u8 actorSlot);
extern void BattleAdvanceSlotMenuStateGearCommand(u8 actorSlot);
extern u32 BattleHandleGearAttackInput(u8 actorSlot);
extern u8 BattlePairTargetable(u8 actorSlot, u8 targetSlot);
extern u8 BattleBuildTargetCandidateListByArea(u8 actorSlot);
// The directions a slot menu moves in: BattleFindTargetSlotInDirection's mode, one pulse-triangle
// indicator byte per direction in BattleRunTargetSlotSelection. The slot menu passes DOWN for a
// BATTLE_MENU_EVENT_CURSOR_DOWN move, and so on for the other three.
#define BATTLE_TARGET_DIRECTION_COUNT 4
#define BATTLE_TARGET_DIRECTION_RIGHT 0
#define BATTLE_TARGET_DIRECTION_DOWN 1
#define BATTLE_TARGET_DIRECTION_LEFT 2
#define BATTLE_TARGET_DIRECTION_UP 3
extern u8 BattleFindTargetSlotInDirection(u8 fromSlot, u8 direction);
extern void BattleEnsureTargetSlotInCandidateList(u8 actorSlot);
extern u8 BattleRunTargetSlotSelection(u16 targetFlags, u8 actorSlot, u8 otherSlotsOnly);
extern u32 BattleActorPosXGreaterThan(u8 slotA, u8 slotB);
extern void BattleClearSlotTotals(void);
extern void BattleClearQueuedCommandAmounts(void);
extern void BattleRecordCommandAmounts(u8 commandRow);

extern void BattleRestoreSlotHpAndClearEffects(u8 slot);
extern void BattleApplyPeriodicLosses(u8 slot);
extern void BattleResolveQueuedCommand(u8 commandRow);
extern void BattleBeginActorAction(u8 actorSlot, u16 slotMask, u16 param);
extern void BattleDrawGaugeCount(void);
extern void BattleClearCommandKey(void);
extern s32 BattleCheckCommandKeyStatusBit(u8 menuEvent, u8 slot);
extern void BattleDrawAttackChoices(u8 menuEvent, u8 slot);
extern u8 BattleCheckActorCommandAvailable(u8 commandIndex, u8 slot);
extern u8 BattleDrawGearAttackChoices(u8 commandIndex, u8 slot);
extern s32 BattleBuildPathToSlotArea(u8 from, u8 to);
extern void BattleResetCommandRecords(s32 actorSlot, s32 targetSlot);
extern void BattleBeginSlotApproach(u8 actorSlot);
extern s32 BattleAdvanceCommandStep(u8 actorSlot, u8 buttonIndex);
extern void BattleMoveSlotToTargetArea(u8 slot, u8 target);
extern void BattleMoveGearSlotToTargetArea(u8 slot, u8 target);
extern void BattleLeaveSlotArea(u8 slot);
extern void BattleClaimPartyGearArea(u8 slot);
extern u8 BattleIsEnemyGearInSlotArea(u8 slot);
extern void BattleDrawSlotSpriteColumns(void);
extern void BattleSetupLinearMove(s32 startX, s32 startY, s32 targetX, s32 targetY);

extern void BattleBuildGearFuelDigits(u8 slot);
extern u16 BattleRandomRange(u16 low, u16 high);
extern u16 BattleStatusBitMask(u8 idx);
extern u16 BattleSlotBitMask(u8 idx);
extern u16 BattleSlotBitMaskInverted(u8 idx);
extern u16 BattleMaskHasStatusBit(u16 mask, u8 idx);
extern u16 BattleMaskHasSlotBit(u16 mask, u8 idx);
extern void BattleUpdateFrameByScreenMode(u8 skipMenuPoll);
extern void BattlePlaySoundWithBaseId(u8 soundId);

extern void BattlePlaySoundIfEnabled(u8 soundId);
extern void BattleParseNumberToDigits(u32 value);
extern void BattleSetArchive20Entry0(void);
extern void BattleSetArchive20Entry3(void);
extern void *BattleAllocHeapBlock(s32 size, s32 flags);
extern void *BattleAllocTextBuffer(s32 width);
extern void BattleWaitForArchiveSync(void);
extern void BattleQueueOneActorCommand(u8 actorSlot);
extern u8 BattleRunAbilityMenu(u8 actorSlot);
extern void BattleActivateSelectedCommand(u8 actorSlot);
extern u8 BattleRunItemMenu(u8 actorSlot);
extern u8 BattleRunQueuedSlotCommands(u8 actorSlot);
extern void BattleClearPrimFlagsThreeSlots(u8 keepHidden);
extern void BattleSetPrimFlagsThreeSlots(u8 actorSlot);

extern u8 BattleRunSlotCommandMenu(u8 slot);
extern s32 BattleBuildMenuPagePrims(u8 slot, u8 page, u8 colorShift);
extern void BattleInitSlotGraphics(s32 slotIndex, s32 x, s32 y, s32 width, u16 height, u8 expand,
                                   u8 updateFrame);
extern void BattleFreeSlotBuffers(u8 slot);
extern void BattleBuildMenuColumnFrame(s32 columnX, s32 topCapY, s32 bottomCapY, s32 bodyY, u8 rowCount);
extern void BattleBuildCommandGridText(u8 slot, u8 page, u8 loadGraphics);
extern void BattleDrawColumnSpriteCells(s32 scrollY);
extern void BattleDrawMenuCell(u8 column, u8 row, u8 page);
extern void BattleDrawItemListText(s32 scrollY);
extern void BattleStepAnimatedCursorPrim(s32 x, s32 y, s32 *pFrame, u8 *pTimer);
extern void BattleDrawMpPanel(u8 slot);

extern void BattleBuildAbilityMenu(u8 actorSlot);
extern void BattleBuildSpriteColumn8(s32 scrollY);
extern void BattleDrawAbilityDetailIfLearned(u8 slot, u8 column, u8 line);
extern void BattleDrawAbilityListText(s32 scrollY);
extern void BattleDrawSlotCommandList(u8 slot, u8 *commandIds, u16 *costs);
extern void BattleDrawSlotCommandDetail(u8 slot, u8 command);
extern void BattleOpenAmmoWindow(u8 slot);
extern void BattleCloseAmmoWindow(u8 slot, u8 releaseEffect);
extern u8 BattleRunCurrentActionRow(void);
extern void BattleEndItemsOnlyIfNoOtherActive(void);

extern u8 g_BattleRestorePilotStats;
extern u8 g_BattleLerpDone;
extern s32 g_BattleLerpFracX;
extern s32 g_BattleLerpFracY;
// Rows for a gaugeMax of BATTLE_GAUGE_MIN and up, indexed by the gauge reading left.
extern u8 g_BattleGaugeCountdownTable[][8];
#define BATTLE_GAUGE_MIN 3
extern u16 g_BattleCommandBitMasks[];
extern u16 g_BattleSlotScreenOrigins[];
extern u8 g_BattleOutOfAmmoFlag;
extern s32 g_BattleLerpStartX;
extern s32 g_BattleLerpStartY;
extern s32 g_BattleLerpTargetX;
extern s32 g_BattleLerpTargetY;
extern s32 g_BattleLerpStepX;
extern s32 g_BattleLerpStepY;
extern u8 g_BattleLerpDirX;
extern u8 g_BattleLerpDirY;
extern s32 g_BattleLerpStepsPerFrame;
extern u16 g_BattleSavedDisabledCommands[];
extern u8 g_BattleValueDigitSpriteIds[];
extern u8 g_BattleNumberDigits[9]; // the glyph ids BattleParseNumberToDigits fills, most significant first
extern u8 g_BattleValueDigits[]; // its last three
extern u8 *g_BattleTargetAttackLevel;
extern u16 g_BattleTargetSlotMask;
extern u8 g_BattleCommandGridAltIds[];
extern u8 g_BattleCellItemIds[]; // the item of each command menu cell, beside BattleWorkBlock.commandCellUses
extern u8 *g_BattleTextStringBank;
extern u8 g_BattleComboPickedCells[]; // the cell each command slot of the four-slot menu's entry was picked at
extern u8 *g_BattleEntry3StringTable;
extern u8 g_BattleAttackerMovedToArea;
extern u8 g_BattleLastMenuEvent;
extern u8 g_BattleTargetSlot;
extern u8 g_BattleSlotNameStringIds[];
// g_BattleDisplayMode, which BattleDrawFrameByScreenMode switches on: the results screen, the
// battle with its whole HUD, or the event's view without the party's panels.
#define BATTLE_DISPLAY_MODE_RESULTS 0
#define BATTLE_DISPLAY_MODE_HUD 1
#define BATTLE_DISPLAY_MODE_EVENT 2
extern u8 g_BattleDisplayMode;
extern u8 g_BattleTextSlotCount;
extern u16 g_BattleDeadSlotMask;
extern u8 g_BattlePulseSlot;
extern u8 g_BattleQueuedCommandsRunning;
extern u8 g_BattleTaskListBusy;
extern u8 g_BattleFrameDrawSuppressed;
extern u8 g_BattleSceneRunning;
extern u8 g_BattleSlotGearIds[];
extern u8 g_BattleSlotStates[];
extern u8 g_BattleSlotTotalKinds[];
extern u16 g_BattleSlotTotals[];
extern u_long *g_BattleTextWorkspace;
extern u8 g_BattleForcedTurnSlot;
extern u8 g_BattleActionRowIconSprites[];
extern u8 g_BattleActionRowIconAltPalettes[]; // four bytes a row
extern u8 g_BattleActionRowIconUs[];
extern u8 g_BattleActionRowIconVs[];
extern u8 g_BattleMenuEvent;
extern u8 g_BattleSlotPageIndex;
extern s32 g_BattleCursorScrollY;
extern u8 g_BattleSlotInGear[]; // g_BattleSlotMenuStatus[0].inGear, for code that steps a byte offset
extern u8 g_BattleSoundEnabled;
extern void *g_BattleSlotStringTable;
extern u8 g_BattleCursorScrollState;
extern u16 g_BattleLivingSlotMask;
extern u16 g_BattlePendingSlotMask;

extern void BattleAddPrimListToOT(POLY_FT4 *pPrim, s32 count, s32 primStart);
extern s32 BattleHandleAttackInput(u8 slot);
extern void BattleInitSpritePrimPair(POLY_FT4 *p, u8 useAltPalette, u8 page);

extern void BattleSetPrimGrey80BlendSub(POLY_FT4 *p);

extern void BattleSetPrimGrey80BlendAdd(POLY_FT4 *p);
extern BattleMenuEventHistory g_BattleMenuEventHistory;
// The digit glyphs, 0 through 9: a row of six-pixel digits uploaded beside the action rows.
#define BATTLE_DIGIT_IMAGE_COUNT 10
extern u_long *g_BattleDigitImageBuffers[];

// Menu sound ids for BattlePlaySoundIfEnabled and BattlePlaySoundWithBaseId.
// g_BattleCursorScrollState: the list is scrolling a row to follow the cursor. The wraps move
// the cursor to the other column as well.
// The menu cursor's animation: sprite packages FIRST + frame, counting down from FRAME_MAX.
#define BATTLE_CURSOR_SPRITE_FIRST 0xE0
#define BATTLE_CURSOR_FRAME_MAX 4
#define BATTLE_CURSOR_SCROLL_NONE 0
#define BATTLE_CURSOR_SCROLL_NEXT_WRAP 1
#define BATTLE_CURSOR_SCROLL_PREV_WRAP 2
#define BATTLE_CURSOR_SCROLL_DOWN 3
#define BATTLE_CURSOR_SCROLL_UP 4

#define BATTLE_SOUND_MENU_MOVE 0x4C
#define BATTLE_SOUND_MENU_DECIDE 0x4D
#define BATTLE_SOUND_MENU_CANCEL 0x4E
#define BATTLE_SOUND_MENU_DENIED 0x4F

extern void BattleAddTurnMarkerPrims(void);
extern void BattleBeginItemAction(s32 actorSlot, u16 slotMask, u16 param);
extern void BattleBuildComboMenu(u8 slot, u8 *comboIds, u8 *comboCosts);
extern void BattleDrawComboGauge(u8 slot, u8 remaining);
extern void BattleDrawGearPanelWanderingCursor(void);
extern void BattleExpandSlotRects(void);
extern void BattleFreeEntry3StringTable(void);
extern void BattleFreeSlotStringTable(void);
extern void BattleUpdateSlotPanels(void);

extern void BattleReleaseSpriteColumnWork(u8 slot);

extern void BattleSetupGearCommandPanel(u8 slot);

#endif
