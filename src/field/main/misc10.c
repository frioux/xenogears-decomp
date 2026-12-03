#include "common.h"
#include "main/game.h"
#include "field/actor.h"
#include "field/script_vm.h"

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

void FieldScriptJumpIfInventoryHasItem(void) {
    if (FieldInventoryFindSlotById(FieldScriptVMGetArgument(1)) != -1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 5;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(3);
    }
}

void FieldScriptAddInventoryItem(void) {
    func_8009635C(FieldScriptVMGetArgument(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 3;
}


// PARKED 92.16% - round 616 re-measured: Default 92.16 (176 bytes / 44 insns = retail's), gcc-2.6.0 92.39, gcc-2.7.2-cdk does not compile. Keep THIS body: retail's registers exactly (nItemId $s1, nIndex $s0, pIds $s2, -1 $s3, pQuantities $s4), one source store. Rounds 437-570 already measured: per-arm stores 96.70 (3 sb vs retail's 2, structurally wrong - see levers h-a-join-store... and d-a-shared-tail-store...), subscript form 90.41, pointer-before-ids-store 95.91 (fixes arm 2's address order but mirrors s2/s4 and puts the quantity address in $a0), goto-label tail byte-identical (round 570), return-in-both-arms canonicalised, decl order inert. Residual is purely reorg: retail ends arm 1 'beqz exit / nop / j JOIN / addiu v0,a0,1' with the ONE sb at JOIN (two predecessors), ours steals addiu into the beqz slot and copies the sb into the j slot aimed at the epilogue, plus arm 2 computes the ids address before the quantity address (retail the reverse).
/*
void func_8009635C(u_int nItemId) {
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
}*/
INCLUDE_ASM("asm/field/nonmatchings/main/misc10", func_8009635C);

// PARKED 92.16%, 176 bytes / 44 insns (retail is 176 / 44 too), retail's registers EXACTLY: nItemId $s1, nIndex $s0, pIds $s2, the -1 $s3, pQuantities $s4. This is the HONEST source shape (ONE store below the if/else, which is what retail's single `sb v0,0(v1)` reached by arm 1's `j` and arm 2's fall-through says the original was - levers d-a-shared-tail-store-needs-both-threads-identical and h-a-join-store-of-arms-that-store-different-values-is-one-source-store). Do NOT prefer the per-arm spelling that measures 96.70: it emits three `sb` against retail's two.
// Residual, 8 differing lines, two constructs: (a) arm 1's tail - retail ends `beqz exit / nop / j JOIN / addiu v0,a0,1` with the store AT the label JOIN; ours puts the value in the beqz slot and a COPY of the store in the j slot, so arm 2's tail `sb` is duplicated and the j aims past it at the epilogue. (b) arm 2's two address computations come out in the other order: retail hoists the QUANTITY address into the beq delay slot (`addu v1,s4,s0`) and computes the ids address after, ours the reverse.
// Measured this round, all at 176 bytes / 44 insns: this body 92.16; the same shape with `pQuantity = &pQuantities[nIndex];` BEFORE the ids store 95.91 but the allocator mirrors pIds/pQuantities (s2=quantities, s4=ids) and the quantity address lands in $a0 - that mirror is what buys the extra 3.75, not a structural difference; the goto-label spelling (nQuantity = *pQuantity + 1; goto store; ... store: *pQuantity = nQuantity;) is byte-identical to the 95.91 body, so the goto lead recorded in round 463 is CLOSED (reorg still copies the store into the j's delay slot); declaring pIds before pQuantities does not change the allocation.
// Already measured in rounds 437/450/463 and not worth repeating: per-arm stores 96.70 (3 `sb`), both arms storing a shared nQuantity 86.70, pointer before/after the ids store byte-identical, presets gcc-2.6.0 96.93 / 2.7.2-cdk 96.70 / -O3 does not compile.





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
            pItems[nIndex] = 0xFF;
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

void FieldScriptJumpIfCharacterBit1D30(void) {
    if ((g_pGameState->characterFlags >> SCRIPT_READ_U8_REL(1)) & 1) {
        g_FieldScriptVMCurActor->scriptInstructionPointer += 4;
    } else {
        g_FieldScriptVMCurActor->scriptInstructionPointer = FieldScriptVMGetInstructionArgument(2);
    }
}

void FieldScriptSetCharacterBit1D30(void) {
    g_pGameState->characterFlags |= 1 << SCRIPT_READ_U8_REL(1);
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}

void FieldScriptClearCharacterBit1D30(void) {
    g_pGameState->characterFlags &= ~(1 << SCRIPT_READ_U8_REL(1));
    g_FieldScriptVMCurActor->scriptInstructionPointer += 2;
}
