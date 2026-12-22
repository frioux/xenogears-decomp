#include "common.h"
#include "battle/actor.h"
#include "battle/state.h"

// The command byte of a queue record that holds no command: the clear loops below fill the
// whole record table with it (the same name battle/main/misc13 uses for the byte).
#define BATTLE_COMMAND_NONE 0xFF
// The command argument records BattleDispatchCommandRecords walks: the 0x100-byte
// g_BattleCommandArgs buffer holds exactly this many 8-byte BattleCommandArg entries.
#define BATTLE_COMMAND_ARG_COUNT 32
// The non-party actor slots: slot numbers MAX_PARTY_MEMBERS through BATTLE_ACTOR_SLOT_COUNT - 1,
// which are the ones the slot register file is indexed from 0 for.
#define BATTLE_OTHER_SLOT_COUNT (BATTLE_ACTOR_SLOT_COUNT - MAX_PARTY_MEMBERS)
// The rows of the 0x48-byte command record table, all of which the clear loops below reset.
#define BATTLE_COMMAND_RECORD_COUNT 32

// One 8-byte battle command argument record, indexed by actor. Entry 0 sits at
// g_BattleCommandArgs, the same address this unit clears as a 0x100-byte scratch buffer.
typedef struct {
    /* 0x0 */ u8 opcode;
    /* 0x1 */ u8 index; // the action slot to begin, or the variable a variable opcode works on
    /* 0x2 */ u8 actionParam;
    /* 0x3 */ u8 messageStringId; // 0 = no message
    /* 0x4 */ u8 value; // byte operand, or the low byte of a word operand
    /* 0x5 */ u8 valueHigh;
    /* 0x6 */ u16 slotMask;
} BattleCommandArg; // Size: 0x8

// The head of the block g_BattleCommandQueue points at: one descriptor per battle actor
// slot, indexed by the actor slot the command is being built for.
typedef struct {
    /* 0x00 */ u8 unk00[0x3C];
    /* 0x3C */ u8 targetSlot; // the slot this descriptor's queued command targets
    /* 0x3D */ u8 unk3D[0x3];
} BattleCommandSlot; // Size: 0x40

// The command queue header g_BattleCommandQueue points at. Only the tail this unit fills
// is named.
typedef struct {
    /* 0x000 */ BattleCommandSlot slots[BATTLE_ACTOR_SLOT_COUNT];
    /* 0x2C0 */ u8 unk2C0[0x13];
    /* 0x2D3 */ u8 actorIndex; // the slot whose command is being built, as in misc11's view of this block
    /* 0x2D4 */ u8 unk2D4[6];
    /* 0x2DA */ u8 count; // queued commands
    /* 0x2DB */ u8 commandFinished; // 0 while a queued command runs: cleared before BattleRunActorCommands, which spins on it
    /* 0x2DC */ u8 actionSlotIndexPlus1; // BattleBeginActorAction takes one less as g_BattleActionSlotIndex
} BattleCommandQueue; // Size: 0x2DD

extern u8 D_800D2CA4[];
extern BattleCommandArg g_BattleCommandArgs[];
extern u16 g_BattlePendingSlotMask;
extern BattleSlotRegs g_BattleSlotRegs[];
extern s32 BattleExecScriptOpcode(u8** arg0, u8 arg1, u8 arg2);
extern s32 BattleScriptEvalCondition(u8** arg0, u8 arg1);

// One 4-byte group of the per-slot script flags at g_BattleSlotScriptFlags, a group per
// non-party slot at a (slot - MAX_PARTY_MEMBERS) * 4 stride. Battle code also names three of
// the four bytes by absolute address: +0x0 is g_BattleSlotScriptFlags, +0x1 D_800C3D19,
// +0x2 g_BattleSlotScriptTargetedFlags and +0x3 g_BattleSlotScriptRemovedFlags.
typedef struct {
    /* 0x0 */ u8 hasScanScript; // the script at BattleSlotRegs.pScanCursor is to be run
    /* 0x1 */ u8 hasRunScript;  // and the one at pRunCursor
    /* 0x2 */ u8 targeted;      // the current action's slot mask includes the slot
    /* 0x3 */ u8 removed;       // set by BattleQueueCommandF9: the slot no longer counts as active
} BattleSlotScriptFlags; // Size: 0x4

extern u16 g_BattleSlotFlag8000Mask;
extern u16 BattleSlotBitMask(u8 idx);
extern u8 g_BattleActorCountdownState[];
extern BattleSlotScriptFlags g_BattleSlotScriptFlags[];
extern BattleTableEntry g_BattleSlotEntries[];
// g_BattleSlotMenuStatus[0].inGear, for code that steps a byte offset
extern u8 g_BattleSlotFlags[];
extern u16 g_BattleActionSlotMask[];
extern void BattleBeginActorAction(u8 arg0, u16 arg1, u16 arg2);
extern void BattleResolveQueuedCommand(u8 arg0);
extern u8 g_BattleSoundEnabled;
extern s32* g_DebuggerState;
extern s32 BattleBuildPathToSlotArea(u8 from, u8 to);
extern void BattleMoveSlotToTargetArea(u8 arg0, u8 arg1);
extern void BattleMoveGearSlotToTargetArea(u8 arg0, u8 arg1);
extern void BattleFocusCameraOnSlots(s32 slotMask);
extern u8 g_BattleTextSlotCount;
extern BattleCommandQueue *g_BattleCommandQueue;
extern u8 g_BattleCommandSlotIds[];
extern void BattleCommitQueuedCommand(u8 actorSlot, u8 argIndex);
extern void BattleQueueCommandFA(u8 arg0, u8 arg1);
extern void BattleQueueCommandF7(u8 arg0, u8 arg1);
extern void BattleQueueCommandF8(u8 arg0);
extern s32 BattleSlotWordVarGetSet(u8 arg0, u8 arg1, u16 arg2, u8 arg3);
extern s32 BattleUpdateFrame(void);
extern void BattleDispatchCommandRecords(u8 arg0);
extern void BattleQueueCommand1BAndFE(u8 arg0);
extern void BattleClearSlotTotals(void);
extern void BattleClearQueuedCommandAmounts(void);
extern s32 BattleFindLowestCountdownOtherSlot(u8 arg0);
extern void BattleInitActorSlotAnimation(s32 arg0, s32 slot, s32 arg2, s32 arg3);
extern s32 BattleSlotByteVarGetSet(u8 arg0, u8 arg1, u8 arg2, u8 arg3);
extern BattleTableEntry g_BattleSlotBlockFlags[];
extern void BattleSetOverlayArg(u8 arg0);

extern u8 g_BattleCommandSlotMasks[];
extern u8 g_BattleCommandCodes[];
extern u8 g_BattleSlotNameStringIds[];
extern BattleTableEntry g_BattleWorkBlock[];
extern u16 BattleMaskHasSlotBit(u16 arg0, u8 arg1);
extern void BattleBeginActionAndPatchQueueMask(u8 arg0, u8 arg1, u8 arg2);
extern void BattleQueueCommandFB(u8 arg0, u8 arg1, u8 arg2);

void BattleQueueCommandF8(u8 actorSlot) {
    if (g_BattleTextSlotCount != 0) {
        g_BattleCommandRecords[g_BattleCommandQueue->count].actorSlot = actorSlot;
        g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xF8;
        g_BattleCommandRecords[g_BattleCommandQueue->count].param = g_BattleTextSlotCount - 1;
        g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    }
}
void BattleQueueCommandF8IfFlagged(u8 argIndex, u8 actorSlot) {
    if (g_BattleCommandArgs[argIndex].messageStringId != 0) {
        BattleQueueCommandFA(argIndex, actorSlot);
        BattleQueueCommandF7(0x1E, actorSlot);
        BattleQueueCommandF8(actorSlot);
    }
}
// 99.42%, 412 bytes and 103 instructions: retail's byte count and instruction count exactly. The whole
// body is retail's; the remaining diff is reloc spelling only (this C names g_BattleCommandArgs + 1 and
// g_BattleCommandRecords + 0x31 where the original object names D_800D2E5D and g_BattleCommandSlotIds, the
// same addresses), so objdiff cannot read 100.00 for it - judge it with check_bin.sh.
// What the loop needs, measured: ONE strength-reduced byte offset (a0) shared by both tables, and a TYPED
// store, which is what lets gcc hoist the loop-invariant g_BattleCommandQueue load into the latch (the
// move a2,v1 copy retail has). A raw *(u16 *)((u8 *)g_BattleCommandRecords + i) store blocks that hoist
// and reloads the pointer every iteration (93.20 / 416), and g_BattleCommandSlotIds[n * 0x48] pairing with
// a record-index walk makes gcc hoist the table BASE into s0 instead (95.38 / 412, frame 0x28 -> 0x30).
// A pQueue local collapses the copy away (98.16 / 408, one instruction short, cannot link).
void BattleBeginActionAndPatchQueueMask(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    s32 n;

    BattleQueueCommandF8IfFlagged(argIndex, actorSlot);
    g_BattleCommandQueue->actionSlotIndexPlus1 = g_BattleCommandArgs[argIndex].index + 1;
    BattleBeginActorAction(actorSlot, g_BattleCommandArgs[argIndex].slotMask, g_BattleCommandArgs[argIndex].actionParam);
    BattleResolveQueuedCommand(g_BattleCommandQueue->count);
    g_BattleCommandSlotIds[g_BattleCommandQueue->count * 72] = g_BattleCommandArgs[argIndex].actionParam;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleActionSlotMask[0];
    BattleCommitQueuedCommand(actorSlot, argIndex);
    if (g_BattleCommandArgs[argIndex].slotMask != g_BattleActionSlotMask[0]) {
        for (n = 0; n < g_BattleCommandQueue->count; n++) {
            if (g_BattleCommandRecords[n].command == 0xFD) {
                g_BattleCommandRecords[n].slotMask = g_BattleActionSlotMask[0];
                break;
            }
        }
    }
}


void BattleQueueCommandFD(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xFD;
    g_BattleCommandRecords[g_BattleCommandQueue->count].param = 0;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleCommandArgs[argIndex].slotMask;
    BattleBuildPathToSlotArea(actorSlot, targetSlot);
    if (g_BattleCommandArgs[argIndex].value != 1) {
        if (g_BattleSlotMenuStatus[actorSlot].inGear == 0) {
            BattleMoveSlotToTargetArea(actorSlot, targetSlot);
        } else {
            BattleMoveGearSlotToTargetArea(actorSlot, targetSlot);
        }
    }
    BattleFocusCameraOnSlots(BattleSlotBitMask(actorSlot) | g_BattleCommandArgs[argIndex].slotMask);
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattleQueueCommandFC(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xFC;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattleQueueCommandFromRecordByte(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = g_BattleCommandArgs[argIndex].value;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}

void BattleSetPendingActorMask(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattlePendingSlotMask = g_BattleCommandArgs[argIndex].slotMask;
}

void BattleQueueCommandF9(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xF9;
    BattleCommitQueuedCommand(actorSlot, argIndex);
    g_BattleActorCountdownState[actorSlot] = 0xFF;
    g_BattleSlotScriptFlags[actorSlot - MAX_PARTY_MEMBERS].removed = 1;
    g_BattleSlotEntries[actorSlot].flags &= 0x8000;
}

void BattleQueueCommandFB(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    u8 slot;
    u8 bit;
    s32 i;
    s32 dstOffset;
    s32 srcOffset;

    for (i = 0; i < BATTLE_ACTOR_SLOT_COUNT; i++) {
        bit = i;
        if (BattleMaskHasSlotBit(g_BattleCommandArgs[argIndex].slotMask, bit) != 0) {
            slot = bit;
            break;
        }
    }
    dstOffset = (actorSlot - MAX_PARTY_MEMBERS) * sizeof(BattleSlotRegs);
    srcOffset = (slot - MAX_PARTY_MEMBERS) * sizeof(BattleSlotRegs);
    g_BattleSlotNameStringIds[actorSlot] = g_BattleSlotNameStringIds[slot];
    *(u32 *)((u8 *)g_BattleSlotRegs + dstOffset) = *(u32 *)((u8 *)g_BattleSlotRegs + srcOffset);
    *(u32 *)((u8 *)g_BattleSlotRegs + dstOffset + 0x4) = *(u32 *)((u8 *)g_BattleSlotRegs + srcOffset + 0x4);
    *(u32 *)((u8 *)g_BattleSlotRegs + dstOffset + 0x8) = *(u32 *)((u8 *)g_BattleSlotRegs + srcOffset + 0x8);
    *(u32 *)((u8 *)g_BattleSlotRegs + dstOffset + 0xC) = *(u32 *)((u8 *)g_BattleSlotRegs + srcOffset + 0xC);
    g_BattleSlotScriptFlags[actorSlot - MAX_PARTY_MEMBERS].hasScanScript = g_BattleSlotScriptFlags[slot - MAX_PARTY_MEMBERS].hasScanScript;
    g_BattleSlotScriptFlags[actorSlot - MAX_PARTY_MEMBERS].hasRunScript = g_BattleSlotScriptFlags[slot - MAX_PARTY_MEMBERS].hasRunScript;
    memmove(&g_BattleWorkBlock[actorSlot], &g_BattleWorkBlock[slot], sizeof(BattleTableEntry));
    g_BattleCommandRecords[g_BattleCommandQueue->count].param = slot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xFB;
    g_BattleCommandRecords[g_BattleCommandQueue->count].actorSlot = actorSlot;
    g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
}
void BattleApplyCommandByteVar(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    BattleSlotByteVarGetSet(actorSlot, g_BattleCommandArgs[argIndex].index, g_BattleCommandArgs[argIndex].value, 0);
}

void BattleAddCommandByteVar(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    s32 value;

    value = BattleSlotByteVarGetSet(actorSlot, g_BattleCommandArgs[argIndex].index, 0, 1);
    BattleSlotByteVarGetSet(actorSlot, g_BattleCommandArgs[argIndex].index, g_BattleCommandArgs[argIndex].value + value, 0);
}
void BattleApplyCommandWordVar(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    BattleSlotWordVarGetSet(actorSlot, g_BattleCommandArgs[argIndex].index, g_BattleCommandArgs[argIndex].value | (g_BattleCommandArgs[argIndex].valueHigh << 8), 0);
}
void BattleAddCommandWordVar(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    s32 value;

    value = BattleSlotWordVarGetSet(actorSlot, g_BattleCommandArgs[argIndex].index, 0, 1);
    BattleSlotWordVarGetSet(actorSlot, g_BattleCommandArgs[argIndex].index,
                  (u16)(g_BattleCommandArgs[argIndex].value + (value + (g_BattleCommandArgs[argIndex].valueHigh << 8))), 0);
}
void BattleQueueCommandF4(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    BattleQueueCommandF8IfFlagged(argIndex, actorSlot);
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xF4;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattleQueueCommandF6(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xF6;
    g_BattleCommandRecords[g_BattleCommandQueue->count].slotMask = g_BattleCommandArgs[argIndex].slotMask;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattlePrintLanguageErrorLoop(u8 actorSlot, u8 argIndex) {
    s32 i;
    s32 j;
    s32 k;

    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = BATTLE_COMMAND_NONE;
    }
    j = 0;
    i = 0;
    if (*g_DebuggerState != -1) {
        for (;;) {
            for (k = 0; k < i; k++) {
                FontPrintf(" ");
            }
            FontPrintf("\n\n\n\n\n\nLanguage Error\n");
            j++;
            FontPrintf("\t\t\tActor%X\t\tNo%x\n\n", actorSlot, argIndex);
            BattleUpdateFrame();
            if (j < 3) {
                continue;
            }
            i++;
            if (i >= 0x15) {
                i = 0;
            }
            j = 0;
        }
    }
}
void BattleDispatchCommandRecords(u8 actorSlot) {
    u8 again;
    u8 bit;
    u8 slot;
    s32 i;
    s32 j;

    i = 0;
    again = 1;
    do {
        j = 0;
        slot = 0;
        for (; j < BATTLE_ACTOR_SLOT_COUNT; j++) {
            bit = j;
            if (BattleMaskHasSlotBit(g_BattleCommandArgs[i].slotMask, bit) != 0) {
                slot = bit;
                break;
            }
        }
        BattleClearQueuedCommandAmounts();
        switch (g_BattleCommandArgs[i].opcode) {
        case 0x0:
            again = 0;
            break;
        case 0x1:
            BattleBeginActionAndPatchQueueMask(actorSlot, i, slot);
            break;
        case 0x2:
            BattleQueueCommandFD(actorSlot, i, slot);
            break;
        case 0x3:
            BattleQueueCommandFC(actorSlot, i, slot);
            break;
        case 0x4:
            BattleQueueCommandFromRecordByte(actorSlot, i, slot);
            break;
        case 0x5:
            BattleSetPendingActorMask(actorSlot, i, slot);
            break;
        case 0x6:
            BattleQueueCommandF9(actorSlot, i, slot);
            break;
        case 0x7:
            BattleQueueCommandFB(actorSlot, i, slot);
            break;
        case 0x8:
            BattleApplyCommandByteVar(actorSlot, i, slot);
            break;
        case 0x9:
            BattleAddCommandByteVar(actorSlot, i, slot);
            break;
        case 0xA:
            BattleApplyCommandWordVar(actorSlot, i, slot);
            break;
        case 0xB:
            BattleAddCommandWordVar(actorSlot, i, slot);
            break;
        case 0xC:
            BattleQueueCommandFA(i, actorSlot);
            break;
        case 0xD:
            BattleQueueCommandF4(actorSlot, i, slot);
            break;
        case 0xE:
            BattleQueueCommandF7(g_BattleCommandArgs[i].value, actorSlot);
            break;
        case 0xF:
            BattleQueueCommandF6(actorSlot, i, slot);
            break;
        case 0x10:
            BattleQueueCommandF8(actorSlot);
            break;
        default:
            BattlePrintLanguageErrorLoop(actorSlot, i);
            break;
        }
        i++;
    } while (i < BATTLE_COMMAND_ARG_COUNT || again);
}
void BattleQueueCommand1BAndFE(u8 actorSlot) {
    if (g_BattleSlotMenuStatus[actorSlot].inGear != 0) {
        g_BattleCommandRecords[g_BattleCommandQueue->count].actorSlot = actorSlot;
        g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0x1B;
        g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    }
    g_BattleCommandRecords[g_BattleCommandQueue->count].actorSlot = actorSlot;
    g_BattleCommandRecords[g_BattleCommandQueue->count].command = 0xFE;
    g_BattleSoundEnabled = 0;
}
void BattleRunActorCommands(u8 actorSlot) {
    g_BattleCommandQueue->count = 0;
    BattleClearSlotTotals();
    BattleClearQueuedCommandAmounts();
    g_BattleCommandRecords[g_BattleCommandQueue->count].actorSlot = actorSlot;
    BattleUpdateFrame();
    BattleInitActorSlotAnimation(1, actorSlot, 0, BattleFindLowestCountdownOtherSlot(actorSlot));
    BattleDispatchCommandRecords(actorSlot);
    BattleQueueCommand1BAndFE(actorSlot);
    while (g_BattleCommandQueue->commandFinished == 0) {
        BattleUpdateFrame();
    }
}
void BattleSetSlotRegistersFromActor(u8 actorSlot, u8 targetSlot) {
    u8 slot;
    s32 i;

    if (targetSlot >= 3) {
        slot = targetSlot - 3;
        g_BattleSlotRegs[slot].wordRegs[7] = BattleSlotBitMask(actorSlot);
        for (i = 0; i < 5; i++) {
            g_BattleSlotRegs[slot].byteRegs[9 + i] = D_800D2CA4[i];
        }
        if (g_BattleSlotFlag8000Mask & BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot)) {
            g_BattleSlotRegs[slot].byteRegs[0xE] = 1;
        } else {
            g_BattleSlotRegs[slot].byteRegs[0xE] = 0;
        }
    }
}
void BattleScriptCursorSkipWord(u8** pCursor) {
    *pCursor += 4;
}
void BattleScriptSkipUnknownOpcodeWords(u8** pCursor) {
    while (**pCursor >= 0x80) {
        BattleScriptCursorSkipWord(pCursor);
    }
    while ((u32)((**pCursor - 0x80) & 0xFF) >= 0x70) {
        BattleScriptCursorSkipWord(pCursor);
    }
}
void BattleScriptRunActorTurn(u8 actorSlot) {
    u8* pCursor;
    u8 value;
    u8 slot;
    s32 i;
    u8* p;
    u8* pEnd;

    value = 0;
    slot = actorSlot - MAX_PARTY_MEMBERS;
    pCursor = g_BattleSlotRegs[slot].pScriptCursor;
    p = (u8 *)g_BattleCommandArgs;
    pEnd = p + BATTLE_COMMAND_ARG_COUNT * sizeof(BattleCommandArg);
    do {
        *p++ = 0;
    } while (p < pEnd);
    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleCommandRecords[i].command = BATTLE_COMMAND_NONE;
    }
    while (*pCursor != 0xFD) {
        if (*pCursor == 0xFF) {
            break;
        }
        if (*pCursor >= 0x80) {
            if ((BattleScriptEvalCondition(&pCursor, slot) & 0xFF) != 0) {
                continue;
            }
            BattleScriptSkipUnknownOpcodeWords(&pCursor);
        } else {
            value = BattleExecScriptOpcode(&pCursor, slot, value);
        }
    }
}
s32 BattleScriptRunReaction(u8 actorSlot) {
    u8 slot;
    s32 result;
    u8 value;
    u8* pCursor;
    u8* p;
    u8* pEnd;

    result = 0;
    value = 0;
    slot = actorSlot - MAX_PARTY_MEMBERS;
    if ((g_BattleSlotEntries[slot + MAX_PARTY_MEMBERS].flags & 0x8000) != 0) {
        if ((g_BattleSlotBlockFlags[slot + MAX_PARTY_MEMBERS].flags & 0x800) == 0) {
            goto done;
        }
    }
    g_BattleCommandArgs[0].opcode = 0;
    if (g_BattleSlotScriptFlags[slot].hasScanScript != 0) {
        pCursor = g_BattleSlotRegs[slot].pScanCursor;
        p = g_BattleCommandArgs;
        pEnd = p + BATTLE_COMMAND_ARG_COUNT * sizeof(BattleCommandArg);
        do {
            *p++ = 0;
        } while (p < pEnd);
        while (*pCursor != 0xFD) {
            if (*pCursor == 0xFF) {
                break;
            }
            if (*pCursor >= 0x80) {
                if ((BattleScriptEvalCondition(&pCursor, slot) & 0xFF) == 0) {
                    BattleScriptSkipUnknownOpcodeWords(&pCursor);
                }
            } else {
                if (*pCursor == 0x62) {
                    result = 1;
                }
                value = BattleExecScriptOpcode(&pCursor, slot, value);
            }
        }
    }
    if (g_BattleCommandArgs[0].opcode != 0) {
        BattleDispatchCommandRecords(slot + MAX_PARTY_MEMBERS);
    }
done:
    return result;
}
// Walks the command script of every non-party slot that has one, running each opcode through
// BattleExecScriptOpcode. The cursor and the two script-flag bytes come from typed tables; the two
// 0x170-byte flag words below keep a byte offset, because reading them as
// g_BattleSlotEntries[slot].flags / g_BattleSlotBlockFlags[slot].flags drops the loop's 0x170-byte induction
// variable and rearranges the saved registers (88.08%, 496 bytes, retail 500). Measured against the
// typed body, only the folded relocations differ: %hi(g_BattleSlotRegs) + 12 for D_800D340C and
// %hi(g_BattleSlotScriptFlags) + 1/+2 for D_800C3D19/g_BattleSlotScriptTargetedFlags (99.76%, same 500 bytes, same link).
// The g_BattleCommandSlotIds fill below is the command byte of every 0x48-byte record, walked as a byte offset
// into the record table because the typed spelling loses the walk's induction variable.
void BattleScriptRunTargetedSlotScripts(void) {
    s32 i;
    s32 entryOffset;
    s32 j;
    s32 slot;
    u32 value;
    u8 saved;
    u8* pCursor;
    u8* p;
    u8* pEnd;
    u16 flags;
    u32 stopOp;
    u32 endOp;

    saved = g_BattleCommandQueue->actorIndex;
    value = 0;
    i = 0;
    stopOp = 0xFD;
    endOp = 0xFF;
    for (slot = MAX_PARTY_MEMBERS, entryOffset = MAX_PARTY_MEMBERS * sizeof(BattleTableEntry);
         i < BATTLE_OTHER_SLOT_COUNT;
         slot++, entryOffset += sizeof(BattleTableEntry), i++) {
        if (g_BattleSlotScriptFlags[i].targeted == 0) {
            continue;
        }
        if (g_BattleSlotScriptFlags[i].hasRunScript == 0) {
            continue;
        }
        g_BattleCommandQueue->actorIndex = slot;
        pCursor = g_BattleSlotRegs[i].pRunCursor;
        flags = *(u16*)((u8*)g_BattleSlotEntries + entryOffset);
        p = g_BattleCommandArgs;
        if ((flags & 0x8000) != 0) {
            if ((*(u16*)((u8*)g_BattleSlotBlockFlags + entryOffset) & 0x800) == 0) {
                continue;
            }
        }
        for (j = 0; j < BATTLE_COMMAND_RECORD_COUNT; j++) {
            g_BattleCommandRecords[j].command = endOp;
        }
        pEnd = p + BATTLE_COMMAND_ARG_COUNT * sizeof(BattleCommandArg);
        do {
            *p++ = 0;
        } while (p < pEnd);
        while (*pCursor != stopOp) {
            if (*pCursor == endOp) {
                break;
            }
            if (*pCursor >= 0x80) {
                if ((BattleScriptEvalCondition(&pCursor, i) & 0xFF) != 0) {
                    continue;
                }
                BattleScriptSkipUnknownOpcodeWords(&pCursor);
            } else {
                value = BattleExecScriptOpcode(&pCursor, i, value);
            }
        }
        g_BattleCommandQueue->commandFinished = 0;
        BattleRunActorCommands(slot);
        BattleSetOverlayArg(0);
    }
    g_BattleCommandQueue->actorIndex = saved;
}
