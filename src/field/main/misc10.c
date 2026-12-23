#include "common.h"
#include "main/game.h"
#include "field/actor.h"
#include "field/script_vm.h"
#include "field/main.h"

// Written into an inventory id table when the slot is emptied, so the slot no
// longer names an item
#define FIELD_INVENTORY_ID_NONE 0xFF

void FieldScriptWriteInventoryItemQuantity(void) {
    int nItemId;
    int nIndex;
    u_char* pQuantities;

    nItemId = FieldScriptVMGetArgument(1);
    nIndex = FieldInventoryFindSlotById(nItemId);
    pQuantities = (u_char*)FieldInventoryGetQuantitiesArray(nItemId);
    FieldInventoryGetIdsArray(nItemId);
    if (nIndex != -1) {
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, pQuantities[nIndex]);
    } else {
        FieldScriptMemoryWriteU16(FieldScriptVMGetInstructionArgument(3) & 0xFFFF, 0);
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
}

void FieldScriptJumpUnlessInventoryHasItem(void) {
    if (FieldInventoryFindSlotById(FieldScriptVMGetArgument(1)) != -1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(3);
    }
}

void FieldScriptAddInventoryItem(void) {
    FieldInventoryAddItem(FieldScriptVMGetArgument(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Add one of an item to the inventory: bump its stack, or take a new slot
// holding a single one.
int FieldInventoryAddItem(u_int nItemId) {
    u_int nIndex;
    u_char* pQuantities;
    u_char* pIds;
    u_char* pQuantity;
    u_char nQuantity;

    nIndex = FieldInventoryFindSlotById(nItemId);
    pQuantities = (u_char*)FieldInventoryGetQuantitiesArray(nItemId);
    pIds = (u_char*)FieldInventoryGetIdsArray(nItemId);
    if (nIndex != -1) {
        pQuantity = &pQuantities[nIndex];
        if (*pQuantity >= MAX_ITEM_QUANTITY) {
            goto done;
        }
        nQuantity = *pQuantity + 1;
    } else {
        nIndex = FieldInventoryFindEmptySlotById(nItemId);
        if (nIndex == -1) {
            goto done;
        }
        pIds[nIndex] = nItemId;
        pQuantity = &pQuantities[nIndex];
        nQuantity = 1;
    }
    *pQuantity = nQuantity;
done:
    ;
}

void FieldScriptRemoveInventoryItem(void) {
    int nItemId;
    int nIndex;
    u_char* pItems;
    u_char* pQuantities;

    nItemId = FieldScriptVMGetArgument(1);
    nIndex = FieldInventoryFindSlotById(nItemId);
    if (nIndex != -1) {
        pItems = (u_char*)FieldInventoryGetIdsArray(nItemId);
        pQuantities = (u_char*)FieldInventoryGetQuantitiesArray(nItemId);
        if (--pQuantities[nIndex] == 0) {
            pItems[nIndex] = FIELD_INVENTORY_ID_NONE;
        }
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}

// Check if certain member is in current party
void FieldScriptCheckPartyMember(void) {
    int i;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (SCRIPT_READ_U8_REL(1) == g_GamePartyMembers[i]) {
            g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
            return;
        }        
    }
    g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
}

void FieldScriptJumpUnlessCharacterFlag(void) {
    if ((g_pGameState->characterFlags >> SCRIPT_READ_U8_REL(1)) & 1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
    }
}

void FieldScriptSetCharacterFlag(void) {
    g_pGameState->characterFlags |= 1 << SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptClearCharacterFlag(void) {
    g_pGameState->characterFlags &= ~(1 << SCRIPT_READ_U8_REL(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}
