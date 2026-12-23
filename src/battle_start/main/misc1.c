#include "common.h"
#include "psyq/libgte.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "main/game.h"
#include "system/string.h"
#include "battle/state.h"
#include "battle/scene.h"
#include "battle/menu.h"
#include "battle/battle_work.h"
#include "battle/command_queue.h"

// The turn marker polys are white; the shade is stepped up and down while it shows.
#define BATTLE_DIGIT_COUNT 10
#define BATTLE_DIGIT_TEXT_WIDTH 4

// BattleSlotState.flags: the slot fights in its gear.
#define BATTLE_SLOT_STATE_GEAR 0x80
// g_BattleStateWork.slots[].actorId of a slot nobody is in.
#define BATTLE_ACTOR_ID_NONE 0x7F
// The actor id whose gear shows no second list of gauge digits.
#define BATTLE_ACTOR_ID_NO_FUEL_DIGITS 7
// BattleTableEntry.blockFlags: the slot takes the first turn.
#define BATTLE_FIRST_STRIKE_FLAG 0x200
// The command menu's cells.
#define BATTLE_COMMAND_CELL_COUNT 0x30
// Item ids past this are not put on the command menu.
#define BATTLE_COMMAND_ITEM_ID_MAX 0x30
#define BATTLE_ITEM_QUANTITY_MAX 99
// The weapon ids that are ammunition for the alternate command grid.
#define BATTLE_AMMO_WEAPON_ID_FIRST 0x32
#define BATTLE_AMMO_WEAPON_ID_COUNT 0x17

extern u8 g_ComboMenuSlotCharacterIds[];
extern u8 g_BattleExitPlaysMovie;
extern u8 g_BattleTurnLoopDisabled;
extern u8 g_BattleDiscChangePending;
extern u8 g_BattleForcedTurnSlot;
extern u8 D_800D2D44;
extern u8 g_BattleAllySpriteOverride;
extern u8 g_BattleCommandGridAltUses[];
extern u8 D_800D2FE4[];

void func_801E4160(void);
void func_801E4870(void);
void func_801E4AC0(void);
void func_801E4CD0(void);
void func_801E4E7C(void);
void func_801E5014(void);
void func_801E5384(void);
void func_801E5924(void);
void func_801E5EE8(void);
void func_801E5D2C(void);
void func_801E5E78(void);
void func_801E6290(void);
void func_801E62B8(void);

// Clears the flags a battle leaves behind and takes each slot's character and
// gear state from the work block and the save data.
void func_801E4048(void) {
    s32 i;

    g_BattleExitPlaysMovie = 0;
    g_BattleForceOverlayExitCall = 0;
    g_BattleSkipExitAnimation = 0;
    g_BattleTurnLoopDisabled = 0;
    g_BattleDiscChangePending = 0;
    D_800D2D44 = 0;
    g_BattleFrameDrawSuppressed = 0;
    g_BattleClock = 0;
    g_FieldDiscChangeFade = 0;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_ComboMenuSlotCharacterIds[i] = g_BattleStateWork.work.characterIds[i];
        g_BattleStateWork.slots[i].actorId = g_BattleStateWork.work.characterIds[i];
    }
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleStateWork.slots[i].flags = 0;
        if (g_BattleAllySpriteOverride == 0) {
            g_BattleStateWork.slots[i].isGear = g_GameState.gearRide[i];
        } else {
            g_BattleStateWork.slots[i].isGear = 1;
        }
        g_BattleStateWork.slots[i].unk5 = 0;
    }
    g_BattleExitState = 0;
    g_BattleForcedTurnSlot = 0;
}

INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E4160);

INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E4870);

// Builds the party's battle stats and marks which slots start in their gears.
void func_801E4AC0(void) {
    s32 i;

    BattleInitPartyStats();
    if (g_BattleAllySpriteOverride != 0) {
        BattleResetActorStats();
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            g_BattleGraphicsWork->digitPanels[i].status = 1;
            if (g_BattleStateWork.slots[i].isGear != 0) {
                g_BattleSlotMenuStatus[i].inGear = 1;
                g_BattleStateWork.work.slots[i].state.flags |= BATTLE_SLOT_STATE_GEAR;
                if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NO_FUEL_DIGITS) {
                    g_BattleGraphicsWork->digitPanels[i].status = 2;
                }
            } else {
                g_BattleSlotMenuStatus[i].inGear = 0;
                g_BattleStateWork.work.slots[i].state.flags &= ~BATTLE_SLOT_STATE_GEAR;
            }
        } else {
            g_BattleSlotMenuStatus[i].inGear = 0;
            g_BattleStateWork.work.slots[i].state.flags &= ~BATTLE_SLOT_STATE_GEAR;
            g_BattleGraphicsWork->digitPanels[i].status = 0;
        }
    }
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleStateWork.slots[i].isGear != 0) {
                g_BattleSlotMenuStatus[i].inGear = 1;
            } else {
                g_BattleSlotMenuStatus[i].inGear = 0;
            }
        } else {
            g_BattleSlotMenuStatus[i].inGear = 0;
        }
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleSlotMenuStatus[i].level = g_BattleStateWork.work.slots[i].level;
        g_BattleSlotMenuStatus[i].etherLevel = g_BattleStateWork.work.slots[i].etherLevel;
    }
}

// Fills the command menu's item cells from the inventory, and the alternate grid
// with the ammunition.
void func_801E4CD0(void) {
    s32 i;
    u8 count;

    for (i = 0; i < BATTLE_COMMAND_CELL_COUNT; i++) {
        g_BattleStateWork.work.commandGridIds[i] = 0;
        g_BattleStateWork.work.commandCellUses[i] = 0;
        D_800D2FE4[i] = 0;
    }
    for (i = 0; i < MENU_ACCESSORY_ID_COUNT; i++) {
        if (g_GameState.itemQuantities[i] > BATTLE_ITEM_QUANTITY_MAX) {
            g_GameState.itemQuantities[i] = BATTLE_ITEM_QUANTITY_MAX;
        }
        if (g_GameState.itemQuantities[i] == 0) {
            g_GameState.itemIDs[i] = 0;
        }
    }
    count = 0;
    for (i = 0; i < MENU_ACCESSORY_ID_COUNT; i++) {
        if (count >= BATTLE_COMMAND_CELL_COUNT) {
            break;
        }
        if (g_GameState.itemIDs[i] != 0 && g_GameState.itemIDs[i] <= BATTLE_COMMAND_ITEM_ID_MAX) {
            g_BattleStateWork.work.commandGridIds[count] = g_GameState.itemIDs[i];
            g_BattleStateWork.work.commandCellUses[count] = g_GameState.itemQuantities[i];
            D_800D2FE4[count] = g_GameState.itemIDs[i];
            count++;
        }
    }
    g_BattleCommandQueue->unk2D7[2] = 0x2F;
    for (i = 0, count = 0; i < MAX_INVENTORY_WEAPONS; i++) {
        if (g_GameState.weaponIDs[i] >= BATTLE_AMMO_WEAPON_ID_FIRST &&
            g_GameState.weaponIDs[i] < BATTLE_AMMO_WEAPON_ID_FIRST + BATTLE_AMMO_WEAPON_ID_COUNT) {
            g_BattleCommandGridAltIds[count] = g_GameState.weaponIDs[i];
            g_BattleCommandGridAltUses[count] = g_GameState.weaponQuantities[i];
            count++;
        }
    }
    while (count < BATTLE_COMMAND_CELL_COUNT) {
        g_BattleCommandGridAltIds[count] = 0;
        g_BattleCommandGridAltUses[count] = 0;
        count++;
    }
}

// Picks the order ready slots are taken in and shifts every countdown so that
// the first slot is about to act.
void func_801E4E7C(void) {
    u8 taken[BATTLE_ACTOR_SLOT_COUNT];
    s32 i;
    u8 slot;
    s32 min;

    g_BattleStateWork.work.rowIndex = 0;
    BattleResetSlotCountdowns(taken);
    i = 0;
    do {
        slot = GameRandomByteRange(0, BATTLE_ACTOR_SLOT_COUNT - 1);
        if (taken[slot] == 0) {
            taken[slot] = 1;
            g_BattleTurnState.scanOrder[i] = slot;
            i++;
        }
    } while (i < BATTLE_ACTOR_SLOT_COUNT);
    g_BattleTurnState.scanCursor = 0;
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleTurnState.slotEnabled[i] != 0 &&
            (g_BattleStateWork.work.slots[i].blockFlags & BATTLE_FIRST_STRIKE_FLAG)) {
            g_BattleTurnState.countdownStarts[i] = g_BattleTurnState.countdowns[i] = 1;
        }
    }
    min = 0xFFFF;
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleTurnState.slotEnabled[i] != 0 && g_BattleTurnState.countdowns[i] < min) {
            min = g_BattleTurnState.countdowns[i];
        }
    }
    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleTurnState.slotEnabled[i] != 0) {
            g_BattleTurnState.countdowns[i] -= (s16)(min - 1);
        }
    }
}

INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E5014);

INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E5384);

// The overlay's entry point from battle: runs one step of the battle's set-up.
void func_801E5840(u8 step) {
    switch (step) {
    case 0:
        func_801E5384();
        break;
    case 1:
        func_801E4048();
        func_801E4160();
        func_801E4870();
        func_801E4AC0();
        break;
    case 2:
        func_801E4CD0();
        func_801E4E7C();
        func_801E5014();
        g_BattlePulseTrianglePrims = BattleAllocHeapBlock(sizeof(BattlePulseWork), 0);
        bzero(g_BattlePulseTrianglePrims, sizeof(BattlePulseWork));
        break;
    case 3:
        func_801E6290();
        func_801E62B8();
        break;
    }
}

INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E5924);

void func_801E5D2C(void) {
    RECT texWindow;
    s32 i;

    texWindow.y = 0;
    texWindow.x = 0;
    texWindow.h = 0x100;
    texWindow.w = 0x100;
    for (i = 0; i < 2; i++) {
        SetPolyF4(&g_BattleGraphicsWork->turnMarkerPolys[i]);
        (i + g_BattleGraphicsWork->turnMarkerPolys)->r0 = 0xFF;
        (i + g_BattleGraphicsWork->turnMarkerPolys)->g0 = 0xFF;
        (i + g_BattleGraphicsWork->turnMarkerPolys)->b0 = 0xFF;
        SetSemiTrans(&g_BattleGraphicsWork->turnMarkerPolys[i], 1);
        SetDrawMode(&g_BattleGraphicsWork->turnMarkerModes[i], 0, 0,
                    GetTPage(0, 2, g_BattleGraphicsWork->tiles[0].texPageX, g_BattleGraphicsWork->tiles[0].texPageY),
                    &texWindow);
    }
    g_BattleGraphicsWork->turnMarkerVisible = 0;
    g_BattleGraphicsWork->turnMarkerShade = 0xFF;
    g_BattleGraphicsWork->turnMarkerDir = 0;
}

// Renders the strings of the ten digits into text buffers.
void func_801E5E78(void) {
    RECT unused; // retail's frame has 8 bytes nothing reads
    s32 i;

    for (i = 0; i < BATTLE_DIGIT_COUNT; i++) {
        g_BattleDigitImageBuffers[i] = BattleAllocTextBuffer(BATTLE_DIGIT_TEXT_WIDTH);
        SystemRenderStringEntry(GetStringEntryFromBank12(i), g_BattleDigitImageBuffers[i], 2, 0);
    }
}

INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E5EE8);

void func_801E6290(void) {
    func_801E5924();
    func_801E5EE8();
}

void func_801E62B8(void) {
    func_801E5D2C();
    func_801E5E78();
}
