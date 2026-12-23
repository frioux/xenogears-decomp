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
#include "battle/script.h"
#include "system/archive.h"
#include "system/memory.h"
#include "battle_start/setup.h"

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
// The character whose gear draws the alternate set of menu glyphs.
#define BATTLE_GEAR_GLYPHS_ALT_CHARACTER 7
// The two characters the override puts beside the party leader.
#define BATTLE_OVERRIDE_ALLY_CHARACTER 10
// The gear those allies are given.
#define BATTLE_OVERRIDE_ALLY_GEAR 0x11
// GameState.gearId of a character without a gear.
#define BATTLE_GEAR_ID_NONE 0xFF
// VRAM row of the battle sprites' palette.
#define BATTLE_PALETTE_Y 0x1F0
// The first sprite id the party's textures are loaded as.
#define BATTLE_PARTY_SPRITE_FIRST 0x61
// The command menu's cells.
#define BATTLE_COMMAND_CELL_COUNT 0x30
// Item ids past this are not put on the command menu.
#define BATTLE_COMMAND_ITEM_ID_MAX 0x30
#define BATTLE_ITEM_QUANTITY_MAX 99
// Members of g_BattleSlotMenuStatus[0], stepped by byte offset like g_BattleSlotInGear:
// nothing in this overlay refers to the array's own address, so only these link.
extern u8 g_BattleSlotGaugeMax[][BATTLE_SLOT_FLAGS_STRIDE];
extern u8 g_BattleSlotLevel[][BATTLE_SLOT_FLAGS_STRIDE];
extern u8 g_BattleSlotEtherLevel[][BATTLE_SLOT_FLAGS_STRIDE];
// The encounter's enemy file: a script offset per actor id, then the offset of
// its strings, then a slot record per actor id.
#define BATTLE_ENEMY_FILE_TEXT 0x30
#define BATTLE_ENEMY_FILE_RECORDS 0x32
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
extern u8 g_BattleOverlayEnabled;
extern u8* g_BattleCharacterMenuGlyphs[];
extern u8* g_BattleGearMenuGlyphs;
extern u8* g_BattleGearMenuGlyphsAlt;
extern u8* g_BattleGearMenuExtraGlyphs;
extern u8* g_BattleEnemyFile;
extern StreamDataQueueEntry g_BattleEncounterStreamQueue[];
extern s32 g_BattleStageDisplayId;
extern void* g_SoundStreamBuffer;
extern u8* g_BattleActionMessageBank;
extern u8* g_BattleItemDescStringTable;

// An enemy slot's byte of the encounter record, indexed by the slot number.
#define BATTLE_ENCOUNTER_SLOT(member, slot) (g_BattleEncounterRecord.member - MAX_PARTY_MEMBERS)[slot]

// The set-up data of g_SoundStreamBuffer, once its offsets are pointers.
typedef struct {
    /* 0x00 */ u32 count;
    /* 0x04 */ u8* sprites; // the battle's sprite archive
    /* 0x08 */ u8* images;
    /* 0x0C */ u8* items;
    /* 0x10 */ u8* otherRows;
    /* 0x14 */ u8* actorRows[11]; // per character
    /* 0x40 */ u8* itemDescriptions;
    /* 0x44 */ u8* gearRows[19]; // per gear
    /* 0x90 */ u8* partyTextures;
    /* 0x94 */ u8* ammo;
    /* 0x98 */ u8* actionMessages;
} BattleSetupArchive;

extern void BattleInitPartyStats(void);
extern void BattleResetActorStats(void);
extern void BattleLoadPartyMemberTextures(u8* pTimData, u8 firstSpriteId);
extern s32 BattleDrawSpritePackage(s32 id, POLY_FT4* pPrims, s16 x, s16 y);
extern int ModelLoadImageList(u32* pData, s16 mode, s16 x, s16 y, s16 clutMode, s16 clutX, s16 clutY);

void func_801E4160(void);
void BattleStartLoadEnemies(void);
void BattleStartInitPartySlots(void);
void BattleStartFillCommandGrids(void);
void BattleStartInitTurnOrder(void);
void BattleStartInitSlotMenus(void);
void BattleStartLoadParty(void);
void BattleStartInitGaugePrims(void);
void func_801E5EE8(void);
void BattleStartInitTurnMarker(void);
void BattleStartRenderDigitStrings(void);
void BattleStartInitStatusPrims(void);
void BattleStartInitMarkerAndDigits(void);

// Clears the flags a battle leaves behind and takes each slot's character and
// gear state from the work block and the save data.
void BattleStartResetSlots(void) {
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

// Places every slot of the encounter: who is in it, the area and spot it stands
// on, and where that is in the stage's layout.
// Parked at 84.02% (1812 bytes, ours 453 insns vs retail 452). Retail keeps the encounter record's
// byte reads and the turn-state stores indexed by the slot counter; ours strength-reduces them into
// pointers in the enemy loop. Ruled out: index offsets and a byte pointer into the record, separate
// symbols per array, an unsigned counter, a slot pointer, inverting the empty-entry test, an id
// local.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E4160);
#else
void func_801E4160(void) {
    s32 i;

    g_BattleSlotPageIndex = 0;
    g_BattleSlotLayout = g_SystemStreamedFileData;
    g_BattleStateWork.pStreamedData = g_SystemStreamedFileData;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if ((g_BattleStateWork.slots[i].actorId & 0x7F) != BATTLE_ACTOR_ID_NONE) {
            g_BattleTurnState.slotEnabled[i] = 1;
            g_BattleSlotPageIndex++;
        } else {
            g_BattleTurnState.slotEnabled[i] = 0;
        }
        if (g_BattleStateWork.slots[i].isGear == 0) {
            g_BattleStateWork.slots[i].area = g_BattleEncounterRecord.partyAreas[i] & 0x7F;
        } else {
            g_BattleStateWork.slots[i].area = i;
        }
    }
    g_BattleSlotPageIndex--;
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if ((BATTLE_ENCOUNTER_SLOT(enemyIds, i) & 0x7F) != BATTLE_ACTOR_ID_NONE) {
            g_BattleStateWork.slots[i].actorId = BATTLE_ENCOUNTER_SLOT(enemyIds, i) & 0x7F;
            g_BattleStateWork.slots[i].flags = BATTLE_ENCOUNTER_SLOT(enemyFlags, i) & 0x80;
            g_BattleStateWork.slots[i].isGear = BATTLE_ENCOUNTER_SLOT(enemyIds, i) & 0x80;
            g_BattleStateWork.slots[i].unk5 = BATTLE_ENCOUNTER_SLOT(enemyFlags, i) & 1;
            g_BattleTurnState.slotEnabled[i] = 1;
            g_BattleStateWork.slots[i].area = BATTLE_ENCOUNTER_SLOT(enemyAreas, i) & 0x7F;
        } else {
            g_BattleStateWork.work.slots[i].maxHp = 0;
            g_BattleStateWork.work.slots[i].hp = 0;
            g_BattleStateWork.slots[i].actorId = BATTLE_ACTOR_ID_NONE;
            g_BattleStateWork.slots[i].flags = 0;
            g_BattleStateWork.slots[i].isGear = 0;
            g_BattleTurnState.slotEnabled[i] = 0;
        }
        g_BattleSlotNameStringIds[i] = g_BattleStateWork.slots[i].actorId + 1;
    }
    for (i = 0; i < 32; i++) {
        g_BattleAreaOccupancy[i].users = 0;
        g_BattleAreaOccupancy[i].spots = 0;
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleStateWork.slots[i].isGear == 0) {
                g_BattleStateWork.slots[i].spot = g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area].users;
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area].spots |= BattleSlotBitMask(g_BattleStateWork.slots[i].spot);
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area].users++;
            } else {
                g_BattleStateWork.slots[i].spot = 0;
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 16].spots = 1;
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 16].users = 1;
            }
        }
    }
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleStateWork.slots[i].isGear == 0) {
                g_BattleStateWork.slots[i].spot = g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 8].users;
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 8].spots |=
                    BattleSlotBitMask(g_BattleStateWork.slots[i].spot);
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 8].users++;
            } else {
                g_BattleStateWork.slots[i].spot = 0;
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 24].spots = 1;
                g_BattleAreaOccupancy[g_BattleStateWork.slots[i].area + 24].users = 1;
            }
        }
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleStateWork.slots[i].isGear == 0) {
                g_BattleStateWork.slots[i].x =
                    g_BattleSlotLayout->spots[g_BattleStateWork.slots[i].area].party[g_BattleStateWork.slots[i].spot].x;
                g_BattleStateWork.slots[i].z =
                    g_BattleSlotLayout->spots[g_BattleStateWork.slots[i].area].party[g_BattleStateWork.slots[i].spot].z;
            } else {
                g_BattleStateWork.slots[i].x = g_BattleSlotLayout->home[g_BattleStateWork.slots[i].area].x;
                g_BattleStateWork.slots[i].z = g_BattleSlotLayout->home[g_BattleStateWork.slots[i].area].z;
            }
        }
    }
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleStateWork.slots[i].isGear == 0) {
                g_BattleStateWork.slots[i].x =
                    g_BattleSlotLayout->spots[g_BattleStateWork.slots[i].area].enemy[g_BattleStateWork.slots[i].spot].x;
                g_BattleStateWork.slots[i].z =
                    g_BattleSlotLayout->spots[g_BattleStateWork.slots[i].area].enemy[g_BattleStateWork.slots[i].spot].z;
            } else {
                g_BattleStateWork.slots[i].x = g_BattleSlotLayout->home[g_BattleStateWork.slots[i].area].enemyX;
                g_BattleStateWork.slots[i].z = g_BattleSlotLayout->home[g_BattleStateWork.slots[i].area].enemyZ;
            }
            // Indexed by the slot, unlike the reads above: this takes the byte three
            // past the slot's own.
            g_BattleStateWork.slots[i].sideFlag = g_BattleEncounterRecord.enemyAreas[i] & 0x80;
        }
    }
}
#endif

// Copies each enemy's record and scripts out of the encounter's enemy file.
void BattleStartLoadEnemies(void) {
    u8* pScripts;
    u8* pRecords;
    s32 i;
    s32 j;

    g_BattleStateWork.deadSlotMask = 0;
    g_BattlePendingSlotMask = 0;
    g_BattleTextStringBank = *(u16*)(g_BattleEnemyFile + BATTLE_ENEMY_FILE_TEXT) + g_BattleEnemyFile;
    pRecords = g_BattleEnemyFile + BATTLE_ENEMY_FILE_RECORDS;
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].removed = 0;
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            memmove(&g_BattleStateWork.work.slots[i],
                    &((BattleTableEntry*)pRecords)[g_BattleStateWork.slots[i].actorId], sizeof(BattleTableEntry));
            pScripts = g_BattleEnemyFile + ((u16*)g_BattleEnemyFile)[g_BattleStateWork.slots[i].actorId];
            g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].pScriptCursor = pScripts + ((u16*)pScripts)[0];
            g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].pUnk4Cursor = pScripts + ((u16*)pScripts)[1];
            if (((u16*)pScripts)[2] != 0xFFFF) {
                g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].pScanCursor = pScripts + ((u16*)pScripts)[2];
                g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].hasScanScript = 1;
            } else {
                g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].hasScanScript = 0;
            }
            if (((u16*)pScripts)[3] != 0xFFFF) {
                g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].pRunCursor = pScripts + ((u16*)pScripts)[3];
                g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].hasRunScript = 1;
            } else {
                g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].hasRunScript = 0;
            }
            for (j = 0; j < 4; j++) {
                g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].dwordRegs[j] = 0;
            }
            for (j = 0; j < 8; j++) {
                g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].wordRegs[j] = 0;
            }
            for (j = 0; j < 16; j++) {
                g_BattleSlotRegs[i - MAX_PARTY_MEMBERS].byteRegs[j] = 0;
            }
        } else {
            bzero(&g_BattleStateWork.work.slots[i], sizeof(BattleTableEntry));
            g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].hasScanScript = 0;
            g_BattleSlotScriptFlags[i - MAX_PARTY_MEMBERS].hasRunScript = 0;
        }
    }
}

// Builds the party's battle stats and marks which slots start in their gears.
void BattleStartInitPartySlots(void) {
    s32 i;

    BattleInitPartyStats();
    if (g_BattleAllySpriteOverride != 0) {
        BattleResetActorStats();
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            g_BattleGraphicsWork->digitPanels[i].status = 1;
            if (g_BattleStateWork.slots[i].isGear != 0) {
                g_BattleSlotInGear[i * BATTLE_SLOT_FLAGS_STRIDE] = 1;
                g_BattleStateWork.work.slots[i].state.flags |= BATTLE_SLOT_STATE_GEAR;
                if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NO_FUEL_DIGITS) {
                    g_BattleGraphicsWork->digitPanels[i].status = 2;
                }
            } else {
                g_BattleSlotInGear[i * BATTLE_SLOT_FLAGS_STRIDE] = 0;
                g_BattleStateWork.work.slots[i].state.flags &= ~BATTLE_SLOT_STATE_GEAR;
            }
        } else {
            g_BattleSlotInGear[i * BATTLE_SLOT_FLAGS_STRIDE] = 0;
            g_BattleStateWork.work.slots[i].state.flags &= ~BATTLE_SLOT_STATE_GEAR;
            g_BattleGraphicsWork->digitPanels[i].status = 0;
        }
    }
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            if (g_BattleStateWork.slots[i].isGear != 0) {
                g_BattleSlotInGear[i * BATTLE_SLOT_FLAGS_STRIDE] = 1;
            } else {
                g_BattleSlotInGear[i * BATTLE_SLOT_FLAGS_STRIDE] = 0;
            }
        } else {
            g_BattleSlotInGear[i * BATTLE_SLOT_FLAGS_STRIDE] = 0;
        }
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleSlotLevel[i][0] = g_BattleStateWork.work.slots[i].level;
        g_BattleSlotEtherLevel[i][0] = g_BattleStateWork.work.slots[i].etherLevel;
    }
}

// Fills the command menu's item cells from the inventory, and the alternate grid
// with the ammunition.
void BattleStartFillCommandGrids(void) {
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
void BattleStartInitTurnOrder(void) {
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

// Sets up each party slot's command menu, and every slot's first target and facing.
void BattleStartInitSlotMenus(void) {
    s32 i;
    u8 j;
    s32 k;

    if (g_BattleEncounterRecord.flags & BATTLE_ENCOUNTER_EVENT_OVERLAY) {
        g_BattleOverlayEnabled = 1;
    }
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        g_BattleSlotGaugeMax[i][0] = g_GameState.skillRows[g_BattleStateWork.work.characterIds[i]].unk17;
        for (k = 0; k < 8; k++) {
            g_BattleCommandQueue->slots[i].glyphs[k] =
                g_BattleCharacterMenuGlyphs[g_BattleStateWork.work.slots[i].characterId][k];
        }
        for (k = 0; k < 4; k++) {
            if (g_BattleStateWork.work.characterIds[i] != BATTLE_GEAR_GLYPHS_ALT_CHARACTER) {
                g_BattleCommandQueue->slots[i].glyphs[8 + k] = g_BattleGearMenuGlyphs[k];
            } else {
                g_BattleCommandQueue->slots[i].glyphs[8 + k] = g_BattleGearMenuGlyphsAlt[k];
            }
            g_BattleCommandQueue->slots[i].glyphs[0xC + k] = g_BattleGearMenuExtraGlyphs[k];
        }
        g_BattleCommandQueue->slots[i].targetSlot = BattleBuildTargetCandidateListByArea(i);
        g_BattleStateWork.slots[i].sideFlag = BattleActorPosXGreaterThan(i, g_BattleCommandQueue->slots[i].targetSlot);
        for (j = 0; j < 16; j++) {
            g_BattleCommandQueue->slots[i].commandDisabled[j] =
                g_BattleStateWork.work.slots[i].disabledCommands & g_BattleCommandBitMasks[j];
        }
        if (g_BattleStateWork.work.slots[i].gearId == BATTLE_GEAR_ID_NONE ||
            (g_BattleEncounterRecord.flags & BATTLE_ENCOUNTER_NO_GEAR_CALL)) {
            g_BattleCommandQueue->slots[i].commandDisabled[7] = g_BattleCommandBitMasks[7];
            g_BattleStateWork.work.slots[i].disabledCommands |= g_BattleCommandBitMasks[7];
        }
        if (g_BattleEncounterRecord.flags & BATTLE_ENCOUNTER_NO_COMMAND_8) {
            g_BattleCommandQueue->slots[i].commandDisabled[8] = g_BattleCommandBitMasks[8];
            g_BattleStateWork.work.slots[i].disabledCommands |= g_BattleCommandBitMasks[8];
        }
    }
    for (i = MAX_PARTY_MEMBERS; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        g_BattleCommandQueue->slots[i].targetSlot = BattleBuildTargetCandidateListByArea(i);
        g_BattleStateWork.slots[i].sideFlag = BattleActorPosXGreaterThan(i, g_BattleCommandQueue->slots[i].targetSlot);
    }
}

// Loads the battle's party, their gears, action rows, items and graphics, and
// starts streaming the encounter's files.
void BattleStartLoadParty(void) {
    BattleSetupArchive* pArchive;
    u8* pData;
    u16 members;
    s32 i;
    s32 count;
    u8 gearId;
    StreamDataQueueEntry* pQueue;

    if (g_BattleEncounterRecord.flags & BATTLE_ENCOUNTER_ALLY_SPRITES) {
        g_BattleAllySpriteOverride = 1;
    } else {
        g_BattleAllySpriteOverride = 0;
    }
    members = g_GameState.characterFlags & g_GameState.FrMask & MENU_CHARACTER_FLAG_MASK;
    if (g_BattleAllySpriteOverride == 0) {
        count = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            if (BattleMaskHasSlotBit(members, g_GameState.partyMembers[i]) != 0) {
                g_BattleStateWork.work.characterIds[count] = g_GameState.partyMembers[i] & 0x7F;
                count++;
            }
        }
        for (; count < MAX_PARTY_MEMBERS; count++) {
            g_BattleStateWork.work.characterIds[count] = BATTLE_ACTOR_ID_NONE;
        }
    } else {
        g_BattleStateWork.work.characterIds[0] = g_GameState.partyMembers[0] & 0x7F;
        g_BattleStateWork.work.characterIds[1] = BATTLE_OVERRIDE_ALLY_CHARACTER;
        g_BattleStateWork.work.characterIds[2] = BATTLE_OVERRIDE_ALLY_CHARACTER;
    }
    ResolveArchiveEntryPointers(g_SoundStreamBuffer);
    pArchive = g_SoundStreamBuffer;
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.work.characterIds[i] != BATTLE_ACTOR_ID_NONE) {
            memmove(&g_BattleStateWork.work.slots[i],
                    &g_GameState.characters[g_BattleStateWork.work.characterIds[i]], sizeof(GameCharacter));
            if (g_BattleAllySpriteOverride != 0 && (i == 1 || i == 2)) {
                g_BattleStateWork.work.slots[i].gearId = BATTLE_OVERRIDE_ALLY_GEAR;
            }
            gearId = g_BattleStateWork.work.slots[i].gearId;
            if (gearId == BATTLE_GEAR_ID_NONE) {
                gearId = 0;
            }
            memmove(&g_BattleStateWork.work.slots[i].state, &g_GameState.gears[gearId], sizeof(GameGear));
            pData = LZSSHeapDecompress(pArchive->actorRows[g_BattleStateWork.work.characterIds[i]], 1);
            memmove(g_BattleStateWork.work.actorRows[i], pData, sizeof(g_BattleStateWork.work.actorRows[i]));
            HeapFree(pData);
            pData = LZSSHeapDecompress(pArchive->gearRows[gearId], 1);
            memmove(g_BattleStateWork.work.gearRows[i], pData, sizeof(g_BattleStateWork.work.gearRows[i]));
            HeapFree(pData);
        }
    }
    pData = LZSSHeapDecompress(pArchive->otherRows, 1);
    memmove(g_BattleStateWork.work.otherRows, pData, sizeof(g_BattleStateWork.work.otherRows));
    HeapFree(pData);
    pData = LZSSHeapDecompress(pArchive->items, 1);
    memmove(g_BattleStateWork.work.items, pData, sizeof(g_BattleStateWork.work.items));
    HeapFree(pData);
    pData = LZSSHeapDecompress(pArchive->images, 1);
    ModelLoadImageList((u32*)pData, 0, 0, 0, 0, 0, 0);
    HeapFree(pData);
    g_BattleSpriteArchive = LZSSHeapDecompress(pArchive->sprites, 0);
    SystemTransferPaletteToVRAM(0, BATTLE_PALETTE_Y);
    g_BattleItemDescStringTable = LZSSHeapDecompress(pArchive->itemDescriptions, 0);
    pData = LZSSHeapDecompress(pArchive->partyTextures, 1);
    BattleLoadPartyMemberTextures(pData, BATTLE_PARTY_SPRITE_FIRST);
    HeapFree(pData);
    pData = LZSSHeapDecompress(pArchive->ammo, 1);
    memmove(g_BattleStateWork.work.ammo, pData + sizeof(g_BattleStateWork.work.ammo), 0x300);
    HeapFree(pData);
    g_BattleActionMessageBank = LZSSHeapDecompress(pArchive->actionMessages, 0);
    HeapFree(g_SoundStreamBuffer);
    ArchiveSetIndex(0xC, 1);
    pQueue = g_BattleEncounterStreamQueue;
    pQueue[0].pData = g_BattleEnemyFile = BattleAllocHeapBlock(
        ArchiveDecodeAlignedSize(g_BattleEncounterRecord.formation * 2 + 2), 0);
    pQueue[0].archiveIndex = g_BattleEncounterRecord.formation * 2 + 2;
    pQueue[1].pData = (void*)(g_BattleStageDisplayId = (s32)BattleAllocHeapBlock(
        ArchiveDecodeAlignedSize(g_BattleEncounterRecord.formation * 2 + 3), 1));
    pQueue[2].archiveIndex = 0;
    pQueue[2].pData = NULL;
    pQueue[1].archiveIndex = g_BattleEncounterRecord.formation * 2 + 3;
    ArchiveStartStreamQueue(pQueue, 0, 0x80);
}

// The overlay's entry point from battle: runs one step of the battle's set-up.
void BattleStartRunSetupStep(u8 step) {
    switch (step) {
    case 0:
        BattleStartLoadParty();
        break;
    case 1:
        BattleStartResetSlots();
        func_801E4160();
        BattleStartLoadEnemies();
        BattleStartInitPartySlots();
        break;
    case 2:
        BattleStartFillCommandGrids();
        BattleStartInitTurnOrder();
        BattleStartInitSlotMenus();
        g_BattlePulseTrianglePrims = BattleAllocHeapBlock(sizeof(BattlePulseWork), 0);
        bzero(g_BattlePulseTrianglePrims, sizeof(BattlePulseWork));
        break;
    case 3:
        BattleStartInitStatusPrims();
        BattleStartInitMarkerAndDigits();
        break;
    }
}

// Builds the prims of the slots' gauges.
void BattleStartInitGaugePrims(void) {
    s32 tp;
    s32 i;

    g_BattleDisplayState->statRedrawPending[0] = 1;
    g_BattleDisplayState->statRedrawPending[1] = 1;
    g_BattleDisplayState->statRedrawPending[2] = 1;
    ResourceHelperGetTexCoords(g_BattleSpriteArchive, 0x5C, &g_BattleGraphicsWork->tiles[0].direntCount,
                               &g_BattleGraphicsWork->tiles[0].tp, &g_BattleGraphicsWork->tiles[0].clutX,
                               &g_BattleGraphicsWork->tiles[0].clutY, &g_BattleGraphicsWork->tiles[0].texPageX,
                               &g_BattleGraphicsWork->tiles[0].texPageY);
    g_BattleGraphicsWork->gaugeCluts[1] =
        GetClut(g_BattleGraphicsWork->tiles[0].clutX, g_BattleGraphicsWork->tiles[0].clutY);
    g_BattleGraphicsWork->gaugeCluts[0] =
        GetClut(g_BattleGraphicsWork->tiles[0].clutX, g_BattleGraphicsWork->tiles[0].clutY - 1);
    g_BattleGraphicsWork->gaugeCluts[3] =
        GetClut(g_BattleGraphicsWork->tiles[0].clutX, g_BattleGraphicsWork->tiles[0].clutY - 2);
    g_BattleGraphicsWork->gaugeCluts[2] =
        GetClut(g_BattleGraphicsWork->tiles[0].clutX, g_BattleGraphicsWork->tiles[0].clutY - 3);
    for (i = 0; i < 8; i++) {
        SetPolyGT4(&g_BattleGraphicsWork->gaugeBars[i]);
        SetShadeTex(&g_BattleGraphicsWork->gaugeBars[i], 0);
        setRGB0(&g_BattleGraphicsWork->gaugeBars[i], 0x80, 0x80, 0x80);
        setRGB1(&g_BattleGraphicsWork->gaugeBars[i], 0x80, 0x80, 0x80);
        setRGB2(&g_BattleGraphicsWork->gaugeBars[i], 0, 0, 0);
        setRGB3(&g_BattleGraphicsWork->gaugeBars[i], 0, 0, 0);
        g_BattleGraphicsWork->gaugeBars[i].tpage =
            GetTPage(g_BattleGraphicsWork->tiles[0].tp, 0, g_BattleGraphicsWork->tiles[0].texPageX,
                     g_BattleGraphicsWork->tiles[0].texPageY);
        // Eight are set up although gauges holds six: the last two overlap slotListPrims.
        SetPolyG4(&g_BattleGraphicsWork->gauges[i]);
        setRGB2(&g_BattleGraphicsWork->gauges[i], 0x4F, 0x4F, 0x4F);
        setRGB3(&g_BattleGraphicsWork->gauges[i], 0x4F, 0x4F, 0x4F);
    }
    for (i = 0; i < 12; i++) {
        SetLineF2(&g_BattleGraphicsWork->gaugeMarks[i]);
        setRGB0(&g_BattleGraphicsWork->gaugeMarks[i], 0xFF, 0xFF, 0xFF);
    }
}

void BattleStartInitTurnMarker(void) {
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
void BattleStartRenderDigitStrings(void) {
    RECT unused; // retail's frame has 8 bytes nothing reads
    s32 i;

    for (i = 0; i < BATTLE_DIGIT_COUNT; i++) {
        g_BattleDigitImageBuffers[i] = BattleAllocTextBuffer(BATTLE_DIGIT_TEXT_WIDTH);
        SystemRenderStringEntry(GetStringEntryFromBank12(i), g_BattleDigitImageBuffers[i], 2, 0);
    }
}

// Draws each party slot's panel labels and gear gauge digits at its place on screen.
// Parked at 98.01% (936 bytes, 234 insns both). The only residual is where the doubled slot-panel
// count is formed around the first half-scale draw: retail shifts in that call's delay slot. Ruled
// out: doubling before the call, a prim pointer local, assignment inside the subscript, shifting in
// place.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_start/nonmatchings/main/misc1", func_801E5EE8);
#else
void func_801E5EE8(void) {
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_BattleStateWork.slots[i].actorId != BATTLE_ACTOR_ID_NONE) {
            g_BattleDisplayState->slotPanelPackageCounts[i] += BattleDrawSpritePackageHalfScale(
                0x52, &g_BattleGraphicsWork->slotPanelPrims[i][g_BattleDisplayState->slotPanelPackageCounts[i] * 2],
                i * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x44), 0x24);
            j = g_BattleDisplayState->slotPanelPackageCounts[i] * 2;
            g_BattleDisplayState->slotPanelPackageCounts[i] += BattleDrawSpritePackageHalfScale(
                0x53, &g_BattleGraphicsWork->slotPanelPrims[i][j],
                i * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x44), 0x24);
            for (; j < g_BattleDisplayState->slotPanelPackageCounts[i] * 2; j += 2) {
                BattleSetPrimGrey40BlendSub(&g_BattleGraphicsWork->slotPanelPrims[i][j + g_BattleStateWork.bufferIndex]);
            }
            BattleDrawSpritePackage(i + 0x61, g_BattleGraphicsWork->slotListPrims[i],
                                    i * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x1C), 0x14);
            g_BattleGraphicsWork->digitPanels[i].packageCount[0] = BattleDrawSpritePackage(
                0x90, g_BattleGraphicsWork->digitPanels[i].lists[0],
                i * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x38), 0x27);
            g_BattleGraphicsWork->digitPanels[i].packageCount[1] = BattleDrawSpritePackage(
                0x91, g_BattleGraphicsWork->digitPanels[i].lists[1],
                i * 0x60 + (g_BattleSlotScreenOrigins[g_BattleSlotPageIndex * 3 + i] + 0x3C), 0x27);
            g_BattleGraphicsWork->digitPanels[i].primStart = g_BattleStateWork.bufferIndex;
        }
    }
    g_BattleDisplayState->slotPanelPrimStart = g_BattleStateWork.bufferIndex;
    g_BattleDisplayState->slotListPrimStart = g_BattleStateWork.bufferIndex;
}
#endif

void BattleStartInitStatusPrims(void) {
    BattleStartInitGaugePrims();
    func_801E5EE8();
}

void BattleStartInitMarkerAndDigits(void) {
    BattleStartInitTurnMarker();
    BattleStartRenderDigitStrings();
}
