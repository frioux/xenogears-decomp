#ifndef _XENO_BATTLE_COMMAND_QUEUE_H
#define _XENO_BATTLE_COMMAND_QUEUE_H

#include "common.h"
#include "battle/actor.h"

// One actor slot's part of the command queue: what its menu draws and the slot it targets.
typedef struct {
    // Sprite ids the tile pages pick from by index (BattleBuildMenuPagePrims), 0xFF for nothing. From
    // 0x10 they are rows of four digits, the first three gear row costs (BattleSetupGearCommandPanel).
    /* 0x00 */ u8 glyphs[0x1C];
    // One word per command: the slot's disabledCommands masked to that command's bit
    // (g_BattleCommandBitMasks), so nonzero means the slot may not use it.
    /* 0x1C */ u16 commandDisabled[16];
    /* 0x3C */ u8 targetSlot; // the slot this one targets, 0xFF for none
    /* 0x3D */ u8 unk3D[0x3];
} BattleCommandSlot; // Size: 0x40

// The command queue g_BattleCommandQueue points at (BattleRunScene allocates it): the actor
// slots, then the state of the slot whose menu or command is running.
typedef struct {
    /* 0x000 */ BattleCommandSlot slots[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x2C0 */ u8 drawnGlyphs[4]; // the glyphs[] bytes the last tile page resolved, by the command's low two bits
    /* 0x2C4 */ u8 queuedActionIds[0x7]; // 0xFF for no entry; BattleRunQueuedSlotCommands passes each to BattleBeginActorAction
    /* 0x2CB */ u8 unk2CB;
    /* 0x2CC */ u8 commandKey[7]; // matched against the 13 7-byte rows BattleCheckCommandKeyStatusBit walks
    /* 0x2D3 */ u8 actorIndex; // the slot the queued command is being built for
    /* 0x2D4 */ u8 gaugeValue; // the reading the menu spends, the second index of the g_BattleGaugeCountdownTable[max * 8 + value] pair
    /* 0x2D5 */ u8 gaugeMax; // its value at menu entry, the first index of that pair and the row BattleUpdateGaugeMarks draws
    /* 0x2D6 */ u8 commandKeyLength; // commandKey bytes filled, 0 for no command
    /* 0x2D7 */ u8 unk2D7[0x3];
    /* 0x2DA */ u8 count; // queued commands, the row BattleClearQueuedCommandAmounts indexes
    /* 0x2DB */ u8 commandFinished; // 0 while a queued command runs, 1 once it has; BattleShowActionMessage and BattleRunActorCommands spin on it
    /* 0x2DC */ u8 actionRowPlus1; // one-based action row of the command being run: BattleBeginActorAction takes one less
                                    // as the rowIndex it runs, and it indexes the action work's rowCosts less one
    /* 0x2DD */ u8 menuState; // the state each menu event handler switches to
    /* 0x2DE */ u8 eventHandled; // handlers set it to release the update wait loop
    /* 0x2DF */ u8 gaugeCost; // gauge points the confirmed command spends; also the button index BattleAdvanceCommandStep picks the next action row by
    /* 0x2E0 */ u8 colorShift; // subtracted from each colour byte of the slot's prims after << 4
    /* 0x2E1 */ u8 commandQueued; // set when a handler queued its command, so its next call returns at once
    /* 0x2E2 */ u8 lastMenuState; // the menuState the current frame was built for; the dispatcher rebuilds when it differs
    /* 0x2E3 */ u8 gaugeSpent; // set when a confirmed command spent gauge; BattleRunSlotTurnMenu then adds what is left to the slot's storedGauge
    /* 0x2E4 */ u8 endRequested; // non-zero queues the end-of-input command
    /* 0x2E5 */ u8 chainFinished; // the command step is done; queues the end-of-input command
    /* 0x2E6 */ u8 commandId; // the picked command: indexes the work block's items and is BattleBeginItemAction's third argument
    /* 0x2E7 */ u8 attackCount;   // gear attack inputs accepted so far
    /* 0x2E8 */ u8 targetSlot; // the slot being selected, the menu's copy of slots[].targetSlot
    /* 0x2E9 */ u8 commandAppended; // set once BattleAppendCommandRecord has run; both append paths return at once
    /* 0x2EA */ u8 menuRunning; // 1 while a slot menu run is in progress; cleared together with eventHandled. BattleRunSlotTurn counts the battle clock up while it is set
    /* 0x2EB */ u8 statRedrawFlags[BATTLE_ACTOR_SLOT_COUNT]; // the slot's hp, mp or gauge changed; copied into BattleWork.statRedrawPending
    /* 0x2F6 */ u8 repeatPending; // the last event was this one, so take it as a repeat
    /* 0x2F7 */ u8 unk2F7;
} BattleCommandQueue; // Size: 0x2F8

extern BattleCommandQueue *g_BattleCommandQueue;

// BattleCommandQueue.menuState: the menu page BattleRunSlotTurnMenu dispatches on, named after its handler.
// The REDRAW states clear lastMenuState and run their input state.
#define BATTLE_MENU_STATE_ATTACK 1
#define BATTLE_MENU_STATE_ITEM 2
#define BATTLE_MENU_STATE_GUARD 3
#define BATTLE_MENU_STATE_ABILITY 4
#define BATTLE_MENU_STATE_ATTACK_INPUT 5
#define BATTLE_MENU_STATE_COMBO 7
#define BATTLE_MENU_STATE_SECOND_ITEM 8
#define BATTLE_MENU_STATE_ESCAPE 9
#define BATTLE_MENU_STATE_CALL_GEAR 10
#define BATTLE_MENU_STATE_GEAR_ATTACK 0x10
#define BATTLE_MENU_STATE_GEAR_ITEM 0x11
#define BATTLE_MENU_STATE_CHARGE 0x12
#define BATTLE_MENU_STATE_GEAR_ABILITY 0x13
#define BATTLE_MENU_STATE_GEAR_BOOSTER 0x15
#define BATTLE_MENU_STATE_GEAR_SECOND_ITEM 0x16
#define BATTLE_MENU_STATE_GEAR_ESCAPE 0x17
#define BATTLE_MENU_STATE_GEAR_COMMAND 0x18
#define BATTLE_MENU_STATE_GEAR_ATTACK_INPUT 0x19
#define BATTLE_MENU_STATE_ATTACK_INPUT_REDRAW 100
#define BATTLE_MENU_STATE_GEAR_ATTACK_INPUT_REDRAW 101
#define BATTLE_MENU_STATE_NONE 0xFF

// Menu command indices: BattleCommandSlot.commandDisabled and g_BattleCommandBitMasks.
// The action BattleRollAutoCommand picks for BattleRunAutoSlotCommand.
#define BATTLE_AUTO_ACTION_ATTACK 1
#define BATTLE_AUTO_ACTION_ABILITY 2
#define BATTLE_AUTO_ACTION_CALL_GEAR 4

// The command's bit in disabledCommands and the other one-bit-per-command words: command 0 is the
// top bit (g_BattleCommandBitMasks holds the same values).
#define BATTLE_COMMAND_BIT(command) (0x8000 >> (command))
#define BATTLE_COMMAND_INDEX_SQUARE_ATTACK 0
#define BATTLE_COMMAND_INDEX_TRIANGLE_ATTACK 1
#define BATTLE_COMMAND_INDEX_CIRCLE_ATTACK 2
#define BATTLE_COMMAND_INDEX_GEAR_COMMAND 4
#define BATTLE_COMMAND_INDEX_COMBO 5
#define BATTLE_COMMAND_INDEX_GEAR_ABILITY 6
#define BATTLE_COMMAND_INDEX_CALL_GEAR 7
#define BATTLE_COMMAND_INDEX_ESCAPE 8
#define BATTLE_COMMAND_INDEX_ATTACK 9
#define BATTLE_COMMAND_INDEX_ABILITY 10
#define BATTLE_COMMAND_INDEX_ITEM 11
#define BATTLE_COMMAND_INDEX_GEAR_ITEM 12
#define BATTLE_COMMAND_INDEX_GEAR_BOOSTER 13

#endif
