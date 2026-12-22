#include "common.h"
#include "battle/battle_work.h"
#include "battle/state.h"
#include "battle/menu_row.h"

// The sound played when the battle menu refuses an input (battle/main/misc11 and
// misc16 call it with the same id; kept here because this unit does not include actor.h).
#define BATTLE_SOUND_MENU_DENIED 0x4F

// The battle actor slots: the slot[] and charRedrawFlags[] arrays of
// BattleActorSlots and every loop that walks the per-slot amount, state and total tables or
// g_BattleSlotEntries. Same value as include/battle/actor.h's
// BATTLE_ACTOR_SLOT_COUNT; duplicated here because this unit does not include that
// header.
// owned by include/battle/actor.h; this unit carries its own externs and cannot include it
#define BATTLE_ACTOR_SLOT_STRIDE 0x1C

// Byte stride of one BattleSlotMenuStatus record.
// Owned by include/battle/actor.h; duplicated here because this unit does not include it.
#define BATTLE_SLOT_FLAGS_STRIDE 8

#define BATTLE_ACTOR_SLOT_COUNT 11

// One entry per battle slot, the twelfth included: the length of the candidate list
// g_BattleTargetCandidates and of the buffers BattleBuildTargetCandidateListByArea
// fills. Same value as include/battle/actor.h's BATTLE_SLOT_COUNT.
#define BATTLE_SLOT_COUNT 12

// The two slot groups the target search walks: the party's slots 0-2 and the other
// actors' slots 3-10, entered from whichever group the acting slot is not in. Same
// values as include/battle/actor.h's slot groups (BATTLE_PARTY_SLOT_MASK is those
// 3 bits).
#define BATTLE_PARTY_SLOT_COUNT 3
#define BATTLE_PARTY_SLOT_MASK 0x7
// The other group's slots, BATTLE_PARTY_SLOT_COUNT through BATTLE_ACTOR_SLOT_COUNT - 1:
// the count each target search walks once the party group is done.
#define BATTLE_OTHER_SLOT_COUNT (BATTLE_ACTOR_SLOT_COUNT - BATTLE_PARTY_SLOT_COUNT)
// Every slot's bit: the eligibility mask BattleSelectTargetCandidates uses when the target may
// come from both groups, where the other two cases narrow it to one group.
#define BATTLE_SLOT_MASK_ALL 0xFFFF

// The slot id that means "no slot": an empty candidate list entry, a slot that
// targets nothing.
#define BATTLE_SLOT_NONE 0xFF
// The kind BattleClearSlotTotals and BattleClearQueuedCommandAmounts store for a slot
// with no amount; BattleRecordCommandAmounts's switch never matches it.
#define BATTLE_SLOT_TOTAL_KIND_NONE 0xFF
// Slot flags bits that make a slot untargetable: BattlePairTargetable and
// BattleActorTargetableWithOverride call it targetable only while they are clear.
#define BATTLE_SLOT_FLAGS_UNTARGETABLE 0xC001

// The target-selection flags word BattleSelectTargetCandidates is given: where the
// target may come from, and how many slots it may hold.
#define BATTLE_TARGET_FLAGS_OTHER_SLOTS 0x1000 // the other actors' slots only
#define BATTLE_TARGET_FLAGS_BOTH_GROUPS 0x2000 // no group narrowing
#define BATTLE_TARGET_FLAGS_GIVEN_SLOT 0x4000 // the given slot and nothing else
#define BATTLE_TARGET_FLAGS_DEAD_ONLY 0x8000 // one slot out of the eligible ones
// The directions a slot menu moves in: BattleFindTargetSlotInDirection's mode, one pulse-triangle
// indicator byte per direction in BattleRunTargetSlotSelection. The slot menu passes DOWN for a
// BATTLE_MENU_EVENT_CURSOR_DOWN move, and so on for the other three.
#define BATTLE_TARGET_DIRECTION_COUNT 4
#define BATTLE_TARGET_DIRECTION_RIGHT 0
#define BATTLE_TARGET_DIRECTION_DOWN 1
#define BATTLE_TARGET_DIRECTION_LEFT 2
#define BATTLE_TARGET_DIRECTION_UP 3
// Where BattleFindTargetSlotInDirection starts its search: no candidate has been accepted yet, so
// the first one to pass the direction test wins it.
#define BATTLE_TARGET_DISTANCE_NONE 0xFFFFFF
// No event at all: the value g_BattleMenuEvent never holds. BattleRunTargetSlotSelection
// starts its "the event changed" check from it so the first frame draws the indicators.
#define BATTLE_MENU_EVENT_NONE 0xFE

extern u8 g_BattleSlotTotalKinds[];
extern u16 g_BattleSlotTotals[];
// One 0x1C-byte row of the per-slot position table at g_BattleSlotPositions: the slot's x and
// y, which the target-selection code compares and feeds to ratan2 as (y, x).
typedef struct {
    /* 0x00 */ u16 x;
    /* 0x02 */ u16 y;
    /* 0x04 */ u8 unk4[0x18];
} BattlePositionRow; // Size: 0x1C

extern BattlePositionRow g_BattleSlotPositions[];
extern u16 g_BattleTargetSlotMask;
extern u8 g_BattleTargetSlot;
extern u16 BattleMaskHasSlotBit(u16, u8);
extern u16 BattleSlotBitMask(u8);
extern u8 BattlePairTargetable(u8, u8);
extern u8 *g_BattleCommandQueue;
extern u8 g_BattleTargetCandidates[];
extern long ratan2(long y, long x);
extern u8 g_BattleTargetCandidateCount;
extern u8 BattleBuildTargetCandidateListByArea(u8);

// One queued command row (BattleQueuedCommand in battle/state.h): per slot, the amount
// and kind BattleRecordCommandAmounts copies into it, and the slot's running total with its kind.
typedef struct {
    /* 0x00 */ u16 amounts[BATTLE_SLOT_COUNT];
    /* 0x18 */ u8 kinds[BATTLE_SLOT_COUNT];
    /* 0x24 */ u16 totals[BATTLE_SLOT_COUNT];
    /* 0x3C */ u8 totalKinds[BATTLE_SLOT_COUNT];
} BattleCommandTotals; // Size: 0x48

extern BattleCommandTotals g_BattleCommandRows[];

// One 0x170-byte battle slot entry as the slot menu reads it: the effect flags word the
// targetable test reads, the gear fuel BattleAdvanceSlotMenuStateCharge refills, and the
// state block at +0xA4 with its own copy of that flags word.
typedef struct {
    /* 0x000 */ u16 activeEffectFlags1;
    /* 0x002 */ u8 pad2[0x6];
    /* 0x008 */ u16 activeEffectFlags3; // the entry's word at +0x84: this view starts 0x7C into it (actor.h BattleTableEntry)
    /* 0x00A */ u8 padA[0x56];
    /* 0x060 */ u16 fuel; // the gear's: steps by g_BattleGearChargeAmount up to maxFuel
    /* 0x062 */ u16 maxFuel;
    /* 0x064 */ u8 pad64[0x40];
    /* 0x0A4 */ u16 stateActiveEffectFlags1; // the +0xA4 state block's copy of activeEffectFlags1
    /* 0x0A6 */ u8 padA6[0x2];
    /* 0x0A8 */ u16 stateActiveEffectFlags2; // the +0xA4 state block's activeEffectFlags2 (entry +0x124): its 0x8000 bit moves with activeEffectFlags3's
    /* 0x0AA */ u8 padAA[0xC6];
} BattleSlotMenuEntry; // Size: 0x170

extern u8 g_BattleSlotEnabledFlags[];
extern u8 g_BattleSlotRecordFlags[][BATTLE_ACTOR_SLOT_STRIDE];
// g_BattleSlotMenuStatus[0].inGear, for code that steps a byte offset
extern u8 g_BattleSlotFlags[];
extern u8 *g_BattleSlotParamTable;
extern BattleSlotMenuEntry g_BattleSlotEntries[];
// The same slot table seen from +0xA4, so its `activeEffectFlags1` is the entry's stateActiveEffectFlags1.
extern BattleSlotMenuEntry g_BattleSlotGearEffectFlags[];
extern BattleSlotStatEntry g_BattleSlotEntriesBase[];


extern u8 g_BattleMenuEvent;
extern void BattlePlaySoundIfEnabled(u8);
extern u8 BattleRunTwoSlotCommandMenu(u8);
extern void BattleActivateSelectedCommand(u8);
extern u8 g_BattleLastMenuEvent;
extern void BattleCallInGear(u8);
void BattleAdvanceSlotMenuState(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleCallInGear(slot);
        ((BattleActorSlots *)g_BattleCommandQueue)->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[5] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 7;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 1;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[11] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 8;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[8] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 9;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 3;
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[10] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 4;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
extern void BattleBeginSlotApproach(u8);
extern void BattleEnsureTargetSlotInCandidateList(u8);
extern void BattleInitPulseTrianglePrims(void);
extern u8 g_BattleSoundEnabled;
void BattleAdvanceSlotMenuStateGearAttack(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].targetSlot == BATTLE_SLOT_NONE) {
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            break;
        }
        BattleBeginSlotApproach(slot);
        BattleEnsureTargetSlotInCandidateList(slot);
        ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x19;
        BattleInitPulseTrianglePrims();
        g_BattleSoundEnabled = 0;
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x11;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[13] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x15;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateCommandGrid(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleRunTwoSlotCommandMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x11;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x16;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
extern void BattleSetSlotGuard(u8);
extern u16 g_BattleGearChargeAmount;
void BattleAdvanceSlotMenuStateCharge(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleSetSlotGuard(slot);
        g_BattleSlotEntries[slot].fuel = g_BattleSlotEntries[slot].fuel + g_BattleGearChargeAmount;
        if (g_BattleSlotEntries[slot].fuel > g_BattleSlotEntries[slot].maxFuel) {
            g_BattleSlotEntries[slot].fuel = g_BattleSlotEntries[slot].maxFuel;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->charRedrawFlags[slot] = 1;
        ((BattleActorSlots *)g_BattleCommandQueue)->menuRunning = 0;
        ((BattleActorSlots *)g_BattleCommandQueue)->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x11;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[8] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x17;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
extern void BattleLoadSlotStringTable(u8);
extern u8 BattleRunFourSlotCommandMenu(u8);
extern void BattleQueueOneActorCommand(u8);
void BattleAdvanceSlotMenuStateAE(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleLoadSlotStringTable(slot);
        if (BattleRunFourSlotCommandMenu(slot) != 0) {
            BattleQueueOneActorCommand(slot);
        } else {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x11;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}

void BattleAdvanceSlotMenuStateSlotFlags(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if ((g_BattleSlotEntries[slot].stateActiveEffectFlags2 & 0x8000) != 0) {
            g_BattleSlotEntries[slot].stateActiveEffectFlags2 &= 0x7FFF;
            g_BattleSlotEntries[slot].activeEffectFlags3 &= 0x7FFF;
        } else {
            g_BattleSlotEntries[slot].stateActiveEffectFlags1 &= 0xFFDF;
            g_BattleSlotEntries[slot].activeEffectFlags1 &= 0xEFFF;
            g_BattleSlotEntries[slot].stateActiveEffectFlags2 |= 0x8000;
            g_BattleSlotEntries[slot].activeEffectFlags3 |= 0x8000;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x16;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[8] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x17;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
void BattleAdvanceSlotMenuStateSubMode(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleRunTwoSlotCommandMenu(slot) != 0) {
            BattleActivateSelectedCommand(slot);
        } else {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x16;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[13] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x15;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[8] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x17;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x11;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
extern u8 g_BattleExitState;
extern s32 BattleTryEscape(); // called without a prototype
void BattleAdvanceSlotMenuStateGearEscape(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        if (BattleTryEscape(((BattleActorSlots *)g_BattleCommandQueue)->actorIndex) != 0) {
            g_BattleExitState = 0x40;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->eventHandled = 1;
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[13] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x15;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x16;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[4] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_UP) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
        break;
    }
}
extern void BattleLoadEntry3StringTable(); // called without a prototype
extern u8 BattleRunSlotCommandMenu(u8);
void BattleAdvanceSlotMenuStateText(u8 actorSlot) {
    u8 slot;

    slot = actorSlot;
    switch (g_BattleMenuEvent) {
    case BATTLE_MENU_EVENT_CIRCLE:
    case BATTLE_MENU_EVENT_SQUARE:
    case BATTLE_MENU_EVENT_TRIANGLE:
        BattleLoadEntry3StringTable(slot);
        if (BattleRunSlotCommandMenu(slot) != 0) {
            BattleQueueOneActorCommand(slot);
        } else {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x18;
        }
        break;
    case BATTLE_MENU_EVENT_CURSOR_RIGHT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[13] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x15;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_RIGHT) {
            if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[9] != 0) {
                BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_DOWN:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[12] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x16;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_LEFT:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[8] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x17;
            break;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->repeatPending != 0 && g_BattleLastMenuEvent == BATTLE_MENU_EVENT_CURSOR_LEFT) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x12;
            ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 0;
            break;
        }
        ((BattleActorSlots *)g_BattleCommandQueue)->repeatPending = 1;
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    case BATTLE_MENU_EVENT_CURSOR_UP:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[slot].commandDisabled[6] == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x13;
            break;
        }
        BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
        break;
    }
}
extern BattleWork *g_BattleDisplayState;
extern u8 g_BattleTaskListBusy;
extern u16 g_BattleDeadSlotMask;
extern u8 g_BattleGearAttackLevel;
// The per-command cost/limit table read by the confirm handler: one u16 row per
// character, three rows of the table before the scalar at g_BattleGearAttackLevel.
extern u16 g_BattleCommandCost[];
extern void BattleInitTargetSlotFlags(s32 arg0);
extern void BattleQueueCommandFE(u8);
extern void BattleCancelActorAction(void);
extern void BattleHidePulseTriangles(void);
extern void BattleCloseAmmoWindow(u8, u8);
extern void BattlePlaySoundWithBaseId(u8);
extern u8 BattleDrawGearAttackChoices(u8, u8);
extern u8 BattleCheckActorCommandAvailable(u8, u8);
extern void BattleAppendCommandRecord(u8);
extern s32 BattleAdvanceCommandStep(u8 arg0, u8 arg1);
extern void BattleBuildGearFuelDigits(u8);
typedef struct { u16 cost[0x15]; u8 charIndex; } BattleCostView;
extern BattleCostView costView __asm__("g_BattleCommandCost");
u32 BattleHandleGearAttackInput(u8 actorSlot) {
    u8 ok;
    u8 first;
    s32 button;
    s32 row;
    u16 fuel;

    ok = button = 0;
    fuel = g_BattleSlotEntries[actorSlot].fuel;
    g_BattleSoundEnabled = 0;
    if (((BattleActorSlots *)g_BattleCommandQueue)->commandQueued != 0) {
        return;
    }
    BattleInitTargetSlotFlags(actorSlot);
    switch (g_BattleMenuEvent) {
    case 5:
        first = 1;
        if (((BattleActorSlots *)g_BattleCommandQueue)->attackCount != 0 && g_BattleGearAttackLevel != 4) {
            BattleQueueCommandFE(actorSlot);
            ((BattleActorSlots *)g_BattleCommandQueue)->commandQueued = 1;
            first = 0;
        }
        if (first != 0) {
            g_BattleDisplayState->spriteWorkListsPending = 0;
            BattleCancelActorAction();
            g_BattleSoundEnabled = 1;
            ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x10;
            BattleHidePulseTriangles();
            if (g_BattleGearAttackLevel != 4) {
                BattleCloseAmmoWindow(actorSlot, 1);
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->attackCount = 0;
                ((BattleActorSlots *)g_BattleCommandQueue)->commandKeyLength = 0;
            }
        }
        break;
    case 4:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].commandDisabled[2] != 0) {
            g_BattleMenuEvent = 5;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case 7:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].commandDisabled[1] != 0) {
            g_BattleMenuEvent = 5;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    case 6:
        if (((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].commandDisabled[0] != 0) {
            g_BattleMenuEvent = 5;
            BattlePlaySoundWithBaseId(BATTLE_SOUND_MENU_DENIED);
        }
        break;
    }
    if (((BattleActorSlots *)g_BattleCommandQueue)->commandAppended == 0) {
        switch (g_BattleMenuEvent) {
        case 0:
            ((BattleActorSlots *)g_BattleCommandQueue)->targetSlot = BattleFindTargetSlotInDirection(((BattleActorSlots *)g_BattleCommandQueue)->targetSlot, 0);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        case 1:
            ((BattleActorSlots *)g_BattleCommandQueue)->targetSlot = BattleFindTargetSlotInDirection(((BattleActorSlots *)g_BattleCommandQueue)->targetSlot, 1);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        case 2:
            ((BattleActorSlots *)g_BattleCommandQueue)->targetSlot = BattleFindTargetSlotInDirection(((BattleActorSlots *)g_BattleCommandQueue)->targetSlot, 2);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        case 3:
            ((BattleActorSlots *)g_BattleCommandQueue)->targetSlot = BattleFindTargetSlotInDirection(((BattleActorSlots *)g_BattleCommandQueue)->targetSlot, 3);
            BattlePlaySoundWithBaseId(0x4C);
            break;
        }
    }
    g_BattleDisplayState->slotMarks[actorSlot] = 1;
    if (((BattleActorSlots *)g_BattleCommandQueue)->attackCount != 0) {
        if (g_BattleGearAttackLevel != 4
            && (g_BattleGearAttackLevel == 0 || g_BattleGearAttackLevel - 1 < ((BattleActorSlots *)g_BattleCommandQueue)->commandKey[0])) {
            BattleQueueCommandFE(actorSlot);
            ((BattleActorSlots *)g_BattleCommandQueue)->commandQueued = 1;
            return;
        }
        if (BattleMaskHasSlotBit(g_BattleDeadSlotMask,
                                 ((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].targetSlot) != 0) {
            BattleQueueCommandFE(actorSlot);
            ((BattleActorSlots *)g_BattleCommandQueue)->commandQueued = 1;
            return;
        }
    }
    switch (g_BattleMenuEvent) {
    default:
        if (g_BattleGearAttackLevel == 4 && ((BattleActorSlots *)g_BattleCommandQueue)->attackCount == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->attackCount = ((BattleActorSlots *)g_BattleCommandQueue)->attackCount + 1;
            BattleDrawGearAttackChoices(0xFF, actorSlot);
        }
        break;
    case 4:
        button++;
    case 7:
        button++;
    case 6:
        button++;
        if (g_BattleGearAttackLevel == 4 && ((BattleActorSlots *)g_BattleCommandQueue)->attackCount == 0) {
            ((BattleActorSlots *)g_BattleCommandQueue)->attackCount = ((BattleActorSlots *)g_BattleCommandQueue)->attackCount + 1;
            BattleDrawGearAttackChoices(0xFF, actorSlot);
            break;
        }
        if (BattleCheckActorCommandAvailable(button - 1, actorSlot) == 0) {
            break;
        }
        // The costs are rows of three: a first command's, one row per command already chosen, and
        // character 4's own row.
        if (((BattleActorSlots *)g_BattleCommandQueue)->commandKeyLength == 0) {
            if (fuel - costView.cost[button] >= 0) {
                ok = 1;
            }
        } else if (costView.charIndex == 4) {
            row = button + 12;
            if (fuel - costView.cost[row] >= 0) {
                ok = 1;
            }
        } else {
            row = ((BattleActorSlots *)g_BattleCommandQueue)->commandKey[0] * 3;
            if (fuel - costView.cost[row + button + 3] >= 0) {
                ok = 1;
            }
        }
        if (ok != 0) {
            BattlePlaySoundWithBaseId(0x4D);
            g_BattleTaskListBusy = 1;
            BattleAppendCommandRecord(actorSlot);
            if (((BattleActorSlots *)g_BattleCommandQueue)->commandKeyLength != 0) {
                ((BattleActorSlots *)g_BattleCommandQueue)->endRequested = ((BattleActorSlots *)g_BattleCommandQueue)->endRequested + 1;
            }
            if (g_BattleDisplayState->primListsPending != 0) {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x65;
                ((BattleActorSlots *)g_BattleCommandQueue)->lastMenuState = BATTLE_SLOT_NONE;
                ((BattleActorSlots *)g_BattleCommandQueue)->colorShift = 1;
            } else {
                ((BattleActorSlots *)g_BattleCommandQueue)->menuState = 0x19;
                ((BattleActorSlots *)g_BattleCommandQueue)->lastMenuState = 0x19;
            }
            ((BattleActorSlots *)g_BattleCommandQueue)->endRequested =
                BattleDrawGearAttackChoices(button - 1, actorSlot) == 0;
            BattleAdvanceCommandStep(actorSlot, button);
            g_BattleSlotEntries[actorSlot].fuel =
                g_BattleSlotEntries[actorSlot].fuel - g_BattleCommandCost[((BattleActorSlots *)g_BattleCommandQueue)->commandCostIndex];
            BattleBuildGearFuelDigits(actorSlot);
            ((BattleActorSlots *)g_BattleCommandQueue)->attackCount = ((BattleActorSlots *)g_BattleCommandQueue)->attackCount + 1;
        } else {
            g_BattleSoundEnabled = 1;
            BattlePlaySoundIfEnabled(BATTLE_SOUND_MENU_DENIED);
            g_BattleSoundEnabled = 0;
        }
        if (((BattleActorSlots *)g_BattleCommandQueue)->endRequested != 0) {
            BattleQueueCommandFE(actorSlot);
            ((BattleActorSlots *)g_BattleCommandQueue)->commandQueued = 1;
        }
        break;
    case 5:
        break;
    }
}


u8 BattlePairTargetable(u8 actorSlot, u8 targetSlot) {
    u8 targetable;

    targetable = 0;
    if (g_BattleSlotEnabledFlags[targetSlot] != 0) {
        if (g_BattleSlotRecordFlags[targetSlot][0] == 0) {
            if (g_BattleSlotMenuStatus[targetSlot].inGear == 0) {
                if (*(g_BattleSlotParamTable + (g_BattleSlotRecords[actorSlot].area * 0x40 +
                                               g_BattleSlotRecords[targetSlot].area * 8) + 0x140) == 0) {
                    targetable = (g_BattleSlotEntries[targetSlot].activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0;
                }
            } else if ((g_BattleSlotGearEffectFlags[targetSlot].activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0) {
                targetable = 1;
            }
        }
    }
    return targetable;
}
u8 BattleActorTargetableWithOverride(u8 targetSlot, u8 ignoreFlags) {
    u8 targetable;

    targetable = 0;
    if (g_BattleSlotEnabledFlags[targetSlot] != 0) {
        if (g_BattleSlotRecordFlags[targetSlot][0] == 0) {
            if (g_BattleSlotMenuStatus[targetSlot].inGear == 0) {
                if (ignoreFlags == 0) {
                    targetable = (g_BattleSlotEntries[targetSlot].activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0;
                } else {
                    targetable = 1;
                }
            } else {
                if (ignoreFlags == 0) {
                    if ((g_BattleSlotGearEffectFlags[targetSlot].activeEffectFlags1 & BATTLE_SLOT_FLAGS_UNTARGETABLE) == 0) {
                        targetable = 1;
                    }
                } else {
                    targetable = 1;
                }
            }
        }
    }
    return targetable;
}
u8 BattleBuildTargetCandidateListByArea(u8 actorSlot) {
    s32 i;
    s32 n;
    s32 count;
    u8 tmp;
    u8 list[BATTLE_SLOT_COUNT];
    u8 sameArea[BATTLE_SLOT_COUNT];
    u8 *p;

    g_BattleTargetCandidateCount = 0;
    for (i = 0; i < BATTLE_SLOT_COUNT; i++) {
        list[i] = BATTLE_SLOT_NONE;
        g_BattleTargetCandidates[i] = BATTLE_SLOT_NONE;
        sameArea[i] = 0;
    }
    if (actorSlot < BATTLE_PARTY_SLOT_COUNT) {
        i = BATTLE_PARTY_SLOT_COUNT;
        count = 0;
        p = list;
        for (; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
            if (BattlePairTargetable(actorSlot, i) != 0) {
                *p = i;
                p++;
                count++;
                g_BattleTargetCandidateCount++;
            }
        }
    } else {
        i = 0;
        count = 0;
        p = list;
        for (; i < BATTLE_PARTY_SLOT_COUNT; i++) {
            if (BattlePairTargetable(actorSlot, i) != 0) {
                *p = i;
                p++;
                count++;
                g_BattleTargetCandidateCount++;
            }
        }
    }
    n = 0;
    for (i = 0; i < count; i++) {
        if (g_BattleSlotRecords[actorSlot].area == g_BattleSlotRecords[list[i]].area) {
            g_BattleTargetCandidates[n] = list[i];
            list[i] = BATTLE_SLOT_NONE;
            sameArea[n] = 1;
            n++;
        }
    }
    for (i = 0; i < count; i++) {
        if (list[i] != BATTLE_SLOT_NONE) {
            g_BattleTargetCandidates[n] = list[i];
            n++;
        }
    }
    if (sameArea[0] != 0) {
        for (i = 1; i < count; i++) {
            if (sameArea[i] != 0
                && g_BattleSlotEntriesBase[g_BattleTargetCandidates[0]].hp > g_BattleSlotEntriesBase[g_BattleTargetCandidates[i]].hp) {
                tmp = g_BattleTargetCandidates[0];
                g_BattleTargetCandidates[0] = g_BattleTargetCandidates[i];
                g_BattleTargetCandidates[i] = tmp;
            }
        }
    } else {
        for (i = 1; i < count; i++) {
            if (g_BattleSlotEntriesBase[g_BattleTargetCandidates[0]].hp > g_BattleSlotEntriesBase[g_BattleTargetCandidates[i]].hp) {
                tmp = g_BattleTargetCandidates[0];
                g_BattleTargetCandidates[0] = g_BattleTargetCandidates[i];
                g_BattleTargetCandidates[i] = tmp;
            }
        }
    }
    return g_BattleTargetCandidates[0];
}

u8 BattleBuildTargetCandidateListByGroup(u8 group, u8 ignoreFlags, u8 partyFirst) {
    s32 i;
    s32 j;
    s32 n;
    s32 count1;
    u8 start1;
    s32 count2 = 0;
    u8 start2;
    u8 *p;
    u8 fill;

    fill = BATTLE_SLOT_NONE;
    i = BATTLE_SLOT_COUNT - 1;
    p = g_BattleTargetCandidates + 0xB;
    for (; i >= 0; i--) {
        *p-- = fill;
    }
    switch (group) {
    case 0:
        start1 = BATTLE_PARTY_SLOT_COUNT;
        count1 = BATTLE_OTHER_SLOT_COUNT;
        break;
    case 1:
        start1 = 0;
        count1 = BATTLE_PARTY_SLOT_COUNT;
        break;
    case 2:
        if (partyFirst == 0) {
            start1 = BATTLE_PARTY_SLOT_COUNT;
            count1 = BATTLE_OTHER_SLOT_COUNT;
            start2 = 0;
            count2 = BATTLE_PARTY_SLOT_COUNT;
        } else {
            start1 = 0;
            count1 = BATTLE_PARTY_SLOT_COUNT;
            start2 = BATTLE_PARTY_SLOT_COUNT;
            count2 = BATTLE_OTHER_SLOT_COUNT;
        }
        break;
    }
    n = 0;
    g_BattleTargetCandidateCount = 0;
    g_BattleTargetSlotMask = 0;
    for (i = start1; --count1 >= 0; i++) {
        j = i;
        if (BattleActorTargetableWithOverride(j, ignoreFlags) != 0) {
            g_BattleTargetCandidates[n] = j;
            g_BattleTargetSlotMask |= BattleSlotBitMask(j);
            n++;
            g_BattleTargetCandidateCount++;
        }
    }
    for (i = start2; --count2 >= 0; i++) {
        j = i;
        if (BattleActorTargetableWithOverride(j, ignoreFlags) != 0) {
            g_BattleTargetCandidates[n] = j;
            g_BattleTargetSlotMask |= BattleSlotBitMask(j);
            n++;
            g_BattleTargetCandidateCount++;
        }
    }
    return g_BattleTargetCandidates[0];
}
u8 BattleBuildTargetCandidateList(u8 actorSlot) {
    s32 i;
    s32 j;
    s32 n;
    s32 remaining;
    u8 *p;
    u8 fill;

    remaining = BATTLE_OTHER_SLOT_COUNT;
    fill = BATTLE_SLOT_NONE;
    i = BATTLE_SLOT_COUNT - 1;
    p = g_BattleTargetCandidates + 0xB;
    for (; i >= 0; i--) {
        *p-- = fill;
    }
    n = 0;
    g_BattleTargetCandidateCount = 0;
    g_BattleTargetSlotMask = 0;
    for (i = BATTLE_PARTY_SLOT_COUNT; --remaining >= 0; i++) {
        j = i;
        if (BattlePairTargetable(actorSlot, j) != 0) {
            g_BattleTargetCandidates[n] = j;
            g_BattleTargetSlotMask |= BattleSlotBitMask(j);
            n++;
            g_BattleTargetCandidateCount++;
        }
    }
    return g_BattleTargetCandidates[0];
}

// The exit test's giv compare prints `%hi/%lo(g_BattleTargetCandidates) + 11` where
// splat's asm names the same address (0x800C3E9B) D_800C3E9B, so the linked bytes are
// identical and only objdiff's relocation spelling differs.
u8 BattleFindTargetSlotInDirection(u8 fromSlot, u8 direction) {
    u8 nearest;
    u16 targetCoord;
    u16 fromCoord;
    s32 i;
    s32 angle;
    s32 inDirection;
    s32 dx;
    s32 dy;
    s32 distance;
    s32 bestDistance;

    bestDistance = BATTLE_TARGET_DISTANCE_NONE;
    nearest = fromSlot;
    i = 0;
    do {
        if (g_BattleTargetCandidates[i] != BATTLE_SLOT_NONE && g_BattleTargetCandidates[i] != fromSlot) {
            inDirection = 0;
            angle = ratan2(g_BattleSlotPositions[g_BattleTargetCandidates[i]].y - g_BattleSlotPositions[fromSlot].y,
                           g_BattleSlotPositions[g_BattleTargetCandidates[i]].x - g_BattleSlotPositions[fromSlot].x);
            switch (direction) {
            case BATTLE_TARGET_DIRECTION_RIGHT:
                if ((u16)(angle + 0x200) < 0x400) {
                    inDirection = 1;
                }
                break;
            case BATTLE_TARGET_DIRECTION_DOWN:
                if ((u16)(angle + 0x600) < 0x400) {
                    inDirection = 1;
                }
                break;
            case BATTLE_TARGET_DIRECTION_LEFT:
                if ((u16)(angle + 0x800) < 0x200) {
                    inDirection = 1;
                }
                if ((u16)(angle - 0x600) < 0x201) {
                    inDirection = 1;
                }
                break;
            case BATTLE_TARGET_DIRECTION_UP:
                if ((u16)(angle - 0x200) < 0x400) {
                    inDirection = 1;
                }
                break;
            }
            if (inDirection != 0) {
                targetCoord = g_BattleSlotPositions[g_BattleTargetCandidates[i]].y;
                fromCoord = g_BattleSlotPositions[fromSlot].y;
                dy = targetCoord - fromCoord;
                distance = dy < 0 ? (fromCoord - targetCoord) * (fromCoord - targetCoord) : dy * dy;
                targetCoord = g_BattleSlotPositions[g_BattleTargetCandidates[i]].x;
                fromCoord = g_BattleSlotPositions[fromSlot].x;
                dx = targetCoord - fromCoord;
                distance += dx < 0 ? (fromCoord - targetCoord) * (fromCoord - targetCoord) : dx * dx;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    nearest = g_BattleTargetCandidates[i];
                }
            }
        }
    } while (++i < BATTLE_ACTOR_SLOT_COUNT);
    return nearest;
}






void BattleEnsureTargetSlotInCandidateList(u8 actorSlot) {
    s32 rowOffset;
    s32 found;
    s32 i;

    rowOffset = actorSlot * sizeof(BattleSlotMenuRow);
    g_BattleCommandQueue[0x2E8] = (g_BattleCommandQueue + rowOffset)[0x3C];
    found = 0;
    BattleBuildTargetCandidateListByArea(actorSlot);
    for (i = 0; i < g_BattleTargetCandidateCount; i++) {
        if (g_BattleTargetCandidates[i] == (g_BattleCommandQueue + rowOffset)[0x3C]) {
            found++;
            break;
        }
    }
    if (found == 0) {
        g_BattleCommandQueue[0x2E8] = g_BattleTargetCandidates[0];
    }
}
extern void BattleFocusCameraOnSlots(s32 slotMask);
extern void BattleApplySlotMaskToEffects(u16);
extern s32 BattleUpdateFrame(void);
extern u8 BattleFindTargetSlotInDirection(u8, u8);
s32 BattleSelectTargetSlotLoop(u8 actorSlot) {
    u8 targetSlot;
    u8 markedSlot;
    u8 state;

    targetSlot = ((BattleActorSlots *)g_BattleCommandQueue)->targetSlot;
    state = 2;
    g_BattleMenuEvent = BATTLE_MENU_EVENT_IDLE;
    while (1) {
        while (g_BattleMenuEvent == BATTLE_MENU_EVENT_IDLE) {
            markedSlot = targetSlot;
            BattleFocusCameraOnSlots(BattleSlotBitMask(actorSlot) | BattleSlotBitMask(markedSlot));
            BattleApplySlotMaskToEffects(BattleSlotBitMask(markedSlot));
            BattleUpdateFrame();
        }
        switch (g_BattleMenuEvent) {
        case BATTLE_MENU_EVENT_CIRCLE:
        case BATTLE_MENU_EVENT_SQUARE:
        case BATTLE_MENU_EVENT_TRIANGLE:
            state = 1;
            ((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].targetSlot = targetSlot;
            break;
        case BATTLE_MENU_EVENT_CROSS:
            BattleFocusCameraOnSlots(BattleSlotBitMask(actorSlot) |
                          BattleSlotBitMask(((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].targetSlot));
            state = 0;
            BattleApplySlotMaskToEffects(BattleSlotBitMask(((BattleActorSlots *)g_BattleCommandQueue)->slot[actorSlot].targetSlot));
            break;
        case BATTLE_MENU_EVENT_CURSOR_RIGHT:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_RIGHT);
            break;
        case BATTLE_MENU_EVENT_CURSOR_DOWN:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_DOWN);
            break;
        case BATTLE_MENU_EVENT_CURSOR_LEFT:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_LEFT);
            break;
        case BATTLE_MENU_EVENT_CURSOR_UP:
            targetSlot = BattleFindTargetSlotInDirection(targetSlot, BATTLE_TARGET_DIRECTION_UP);
            break;
        }
        g_BattleMenuEvent = BATTLE_MENU_EVENT_IDLE;
        if (state != 2) {
            break;
        }
    }
    return state;
}

u16 BattleGetSameAreaSlotMask(void) {
    s32 i;
    u16 mask;

    mask = 0;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, i) != 0) {
            if (g_BattleSlotRecords[g_BattleTargetSlot].area == g_BattleSlotRecords[i].area) {
                mask |= BattleSlotBitMask(i);
            }
        }
    }
    return mask;
}
extern u16 BattleSlotBitMaskInverted(u8);
// flags IS the flags word (it is reassigned per flagsMode below): keeping it a
// parameter, rather than copying it into a local, is what makes gcc home it
// into $s6 before slot's copy in the entry block.
u16 BattleSelectTargetCandidates(u16 flags, u16 givenFlags, u8 slot, u8 flagsMode, u8 otherSlotsOnly) {
    s32 i;
    s32 n;
    s32 ignoreFlags;
    s32 entryOffset;
    s32 flagsOffset;
    u16 mask;
    u8 group;
    u8 partyFirst;
    u8 *p;
    u8 fill;

    ignoreFlags = 0;
    switch (flagsMode) {
    case 0:
        flags = givenFlags;
        break;
    case 1:
        flags = BATTLE_TARGET_FLAGS_OTHER_SLOTS | BATTLE_TARGET_FLAGS_BOTH_GROUPS;
        break;
    case 2:
        flags = 0x2001;
        break;
    }
    if ((flags & BATTLE_TARGET_FLAGS_DEAD_ONLY) != 0) {
        ignoreFlags = 1;
    }
    if ((flags & BATTLE_TARGET_FLAGS_OTHER_SLOTS) != 0) {
        partyFirst = 0;
        group = 0;
        mask = ~BATTLE_PARTY_SLOT_MASK;
    } else {
        partyFirst = 1;
        group = 1;
        mask = BATTLE_PARTY_SLOT_MASK;
    }
    if ((flags & BATTLE_TARGET_FLAGS_BOTH_GROUPS) != 0) {
        group = 2;
        mask = BATTLE_SLOT_MASK_ALL;
    }
    if (otherSlotsOnly != 0) {
        g_BattleTargetSlot = BattleBuildTargetCandidateList(slot);
    } else {
        g_BattleTargetSlot = BattleBuildTargetCandidateListByGroup(group, ignoreFlags, partyFirst);
    }
    g_BattleTargetSlotMask &= mask;
    if ((flags & BATTLE_TARGET_FLAGS_DEAD_ONLY) != 0) {
        n = 0;
        g_BattleTargetSlot = BATTLE_SLOT_NONE;
        for (i = 0, entryOffset = 0, flagsOffset = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++, flagsOffset += BATTLE_SLOT_FLAGS_STRIDE) {
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, i) != 0) {
                if (g_BattleSlotFlags[flagsOffset] == 0) {
                    if ((*(u16 *)((u8 *)g_BattleSlotEntries + entryOffset) & 0x8000) != 0) {
                        g_BattleTargetSlot = i;
                        g_BattleTargetCandidates[n] = i;
                        n++;
                    } else {
                        g_BattleTargetSlotMask &= BattleSlotBitMaskInverted(i);
                    }
                } else {
                    if ((*(u16 *)((u8 *)g_BattleSlotGearEffectFlags + entryOffset) & 0x8000) != 0) {
                        g_BattleTargetSlot = i;
                        g_BattleTargetCandidates[n] = i;
                        n++;
                    } else {
                        g_BattleTargetSlotMask &= BattleSlotBitMaskInverted(i);
                    }
                }
            }
            entryOffset += sizeof(BattleSlotMenuEntry);
        }
        while (n < BATTLE_ACTOR_SLOT_COUNT) {
            g_BattleTargetCandidates[n] = BATTLE_SLOT_NONE;
            n++;
        }
    } else if ((flags & BATTLE_TARGET_FLAGS_GIVEN_SLOT) != 0) {
        g_BattleTargetSlot = slot;
        g_BattleTargetSlotMask = BattleSlotBitMask(slot);
        fill = BATTLE_SLOT_NONE;
        n = BATTLE_ACTOR_SLOT_COUNT - 1;
        p = g_BattleTargetCandidates + 0xA;
        for (; n >= 0; n--) {
            *p-- = fill;
        }
    }
    return flags & 0xFFFF;
}
extern u8 BattleFindTargetSlotInDirection(u8, u8);
extern u8 *g_BattlePulseTrianglePrims;
u8 BattleRunTargetSlotSelection(u16 targetFlags, u8 actorSlot, u8 otherSlotsOnly) {
    s32 i;
    u16 mask;
    u8 state;
    u8 lastEvent;
    u8 nextSlot;

    lastEvent = BATTLE_MENU_EVENT_NONE;
    BattleSelectTargetCandidates(targetFlags, targetFlags, actorSlot, 0, otherSlotsOnly);
    mask = g_BattleTargetSlotMask;
    state = g_BattleTargetSlot == BATTLE_SLOT_NONE;
    while (state == 0) {
        BattleUpdateFrame();
        switch (targetFlags & 0xF) {
        case 0:
            BattleApplySlotMaskToEffects(BattleSlotBitMask(g_BattleTargetSlot));
            BattleFocusCameraOnSlots(BattleSlotBitMask(g_BattleTargetSlot));
            break;
        case 1:
            BattleApplySlotMaskToEffects(g_BattleTargetSlotMask);
            BattleFocusCameraOnSlots(g_BattleTargetSlotMask);
            break;
        case 2:
            mask = BattleGetSameAreaSlotMask();
            BattleApplySlotMaskToEffects(mask);
            BattleFocusCameraOnSlots(mask);
            break;
        }
        switch (g_BattleMenuEvent) {
        case BATTLE_MENU_EVENT_CROSS:
            state = 1;
            break;
        case BATTLE_MENU_EVENT_CIRCLE:
            g_BattleTargetSlotMask = mask;
            state = 2;
            break;
        case BATTLE_MENU_EVENT_CURSOR_RIGHT:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_RIGHT);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_CURSOR_DOWN:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_DOWN);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_CURSOR_LEFT:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_LEFT);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_CURSOR_UP:
            nextSlot = BattleFindTargetSlotInDirection(g_BattleTargetSlot, BATTLE_TARGET_DIRECTION_UP);
            if (BattleMaskHasSlotBit(g_BattleTargetSlotMask, nextSlot) != 0) {
                g_BattleTargetSlot = nextSlot;
            }
            break;
        case BATTLE_MENU_EVENT_SQUARE:
        case BATTLE_MENU_EVENT_TRIANGLE:
            break;
        }
        if (g_BattleMenuEvent != lastEvent) {
            lastEvent = g_BattleMenuEvent;
            for (i = 0; i < BATTLE_TARGET_DIRECTION_COUNT; i++) {
                if (BattleFindTargetSlotInDirection(g_BattleTargetSlot, i) != g_BattleTargetSlot) {
                    *(g_BattlePulseTrianglePrims + i + 0xE6) = 1;
                } else {
                    *(g_BattlePulseTrianglePrims + i + 0xE6) = 0;
                }
            }
        }
    }
    return state - 1;
}
u32 BattleActorPosXGreaterThan(u8 slotA, u8 slotB) {
    return g_BattleSlotPositions[slotA].x > g_BattleSlotPositions[slotB].x;
}
void BattleClearSlotTotals(void) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleSlotTotalKinds[i] = BATTLE_SLOT_TOTAL_KIND_NONE;
        g_BattleSlotTotals[i] = 0;
    }
}
void BattleClearQueuedCommandAmounts(void) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleCommandRows[g_BattleCommandQueue[0x2DA]].amounts[i] = 0;
        g_BattleCommandRows[g_BattleCommandQueue[0x2DA]].kinds[i] = BATTLE_SLOT_TOTAL_KIND_NONE;
        g_BattleCommandRows[g_BattleCommandQueue[0x2DA]].totals[i] = 0;
        g_BattleCommandRows[g_BattleCommandQueue[0x2DA]].totalKinds[i] = BATTLE_SLOT_TOTAL_KIND_NONE;
    }
}
extern u16 g_BattleSlotAmounts[][2];
extern u8 g_BattleSlotStates[];
extern u8 g_BattleSlotTotalKinds[];
extern u16 g_BattleSlotTotals[];
void BattleRecordCommandAmounts(u8 commandRow) {
    s32 i;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleCommandRows[commandRow].amounts[i] = g_BattleSlotAmounts[i][0];
        g_BattleCommandRows[commandRow].kinds[i] = g_BattleSlotStates[i];
        switch (g_BattleSlotStates[i]) {
        case 0:
        case 5:
            if (g_BattleSlotTotalKinds[i] == 0 || g_BattleSlotTotalKinds[i] == 5) {
                g_BattleSlotTotals[i] = g_BattleSlotTotals[i] + g_BattleSlotAmounts[i][0];
            } else if (g_BattleSlotTotalKinds[i] == 2) {
                if ((s16)g_BattleSlotAmounts[i][0] - (s16)g_BattleSlotTotals[i] >= 0) {
                    g_BattleSlotTotals[i] = (s16)g_BattleSlotAmounts[i][0] - (s16)g_BattleSlotTotals[i];
                    g_BattleSlotTotalKinds[i] = 0;
                } else {
                    g_BattleSlotTotals[i] = (s16)g_BattleSlotTotals[i] - (s16)g_BattleSlotAmounts[i][0];
                }
            } else {
                g_BattleSlotTotals[i] = g_BattleSlotAmounts[i][0];
                g_BattleSlotTotalKinds[i] = g_BattleSlotStates[i];
            }
            break;
        case 2:
            if (g_BattleSlotTotalKinds[i] == 2) {
                g_BattleSlotTotals[i] = g_BattleSlotTotals[i] + g_BattleSlotAmounts[i][0];
            } else if (g_BattleSlotTotalKinds[i] == 0 || g_BattleSlotTotalKinds[i] == 5) {
                if ((s16)g_BattleSlotAmounts[i][0] - (s16)g_BattleSlotTotals[i] < 0) {
                    g_BattleSlotTotals[i] = (s16)g_BattleSlotTotals[i] - (s16)g_BattleSlotAmounts[i][0];
                } else {
                    g_BattleSlotTotals[i] = (s16)g_BattleSlotAmounts[i][0] - (s16)g_BattleSlotTotals[i];
                    g_BattleSlotTotalKinds[i] = 2;
                }
            } else {
                g_BattleSlotTotals[i] = g_BattleSlotAmounts[i][0];
                g_BattleSlotTotalKinds[i] = g_BattleSlotStates[i];
            }
            break;
        }
        g_BattleCommandRows[commandRow].totals[i] = g_BattleSlotTotals[i];
        g_BattleCommandRows[commandRow].totalKinds[i] = g_BattleSlotTotalKinds[i];
    }
}
