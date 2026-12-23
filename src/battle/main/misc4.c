#include "common.h"
#include "battle/actor.h"
#include "battle/command_queue.h"
#include "battle/state.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "battle/script.h"
#include "system/kernel.h"

// BattleCommandArg.opcode values, named after the handlers that run them.
#define BATTLE_ARG_OP_END 0x00
#define BATTLE_ARG_OP_BEGIN_ACTION_AND_PATCH_QUEUE_MASK 0x01
#define BATTLE_ARG_OP_QUEUE_COMMAND_FD 0x02
#define BATTLE_ARG_OP_QUEUE_COMMAND_FC 0x03
#define BATTLE_ARG_OP_QUEUE_COMMAND_FROM_RECORD_BYTE 0x04
#define BATTLE_ARG_OP_SET_PENDING_ACTOR_MASK 0x05
#define BATTLE_ARG_OP_QUEUE_COMMAND_F9 0x06
#define BATTLE_ARG_OP_QUEUE_COMMAND_FB 0x07
#define BATTLE_ARG_OP_APPLY_COMMAND_BYTE_VAR 0x08
#define BATTLE_ARG_OP_ADD_COMMAND_BYTE_VAR 0x09
#define BATTLE_ARG_OP_APPLY_COMMAND_WORD_VAR 0x0A
#define BATTLE_ARG_OP_ADD_COMMAND_WORD_VAR 0x0B
#define BATTLE_ARG_OP_QUEUE_COMMAND_FA 0x0C
#define BATTLE_ARG_OP_QUEUE_COMMAND_F4 0x0D
#define BATTLE_ARG_OP_QUEUE_COMMAND_F7 0x0E
#define BATTLE_ARG_OP_QUEUE_COMMAND_F6 0x0F
#define BATTLE_ARG_OP_QUEUE_COMMAND_F8 0x10

extern u8 g_BattleActionOperands[];

extern void BattleQueueCommandF8(u8 actorSlot);
extern void BattleDispatchCommandRecords(u8 actorSlot);
extern void BattleQueueCommand1BAndFE(u8 actorSlot);

extern u8 g_BattleCommandSlotMasks[];
extern void BattleBeginActionAndPatchQueueMask(u8 actorSlot, u8 argIndex, u8 targetSlot);
extern void BattleQueueCommandFB(u8 actorSlot, u8 argIndex, u8 targetSlot);

void BattleQueueCommandF8(u8 actorSlot) {
    if (g_BattleTextSlotCount != 0) {
        g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = actorSlot;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xF8;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].param = g_BattleTextSlotCount - 1;
        g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    }
}
void BattleQueueArgMessage(u8 argIndex, u8 actorSlot) {
    if (g_BattleCommandArgs[argIndex].messageStringId != 0) {
        BattleQueueCommandFA(argIndex, actorSlot);
        BattleQueueCommandF7(0x1E, actorSlot);
        BattleQueueCommandF8(actorSlot);
    }
}
// The loop relies on both the test and the store being typed: gcc then hoists the queue pointer load
// out of it, where a store through a cast u16 pointer reloads it every iteration.
void BattleBeginActionAndPatchQueueMask(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    s32 n;

    BattleQueueArgMessage(argIndex, actorSlot);
    g_BattleCommandQueue->actionRowPlus1 = g_BattleCommandArgs[argIndex].index + 1;
    BattleBeginActorAction(actorSlot, g_BattleCommandArgs[argIndex].slotMask, g_BattleCommandArgs[argIndex].actionParam);
    BattleResolveQueuedCommand(g_BattleCommandQueue->count);
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = g_BattleCommandArgs[argIndex].actionParam;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].slotMask = g_BattleWorkBlock.activeSlotMask;
    BattleCommitQueuedCommand(actorSlot, argIndex);
    if (g_BattleCommandArgs[argIndex].slotMask != g_BattleWorkBlock.activeSlotMask) {
        for (n = 0; n < g_BattleCommandQueue->count; n++) {
            if (g_BattleStateWork.commands[n].command == 0xFD) {
                g_BattleStateWork.commands[n].slotMask = g_BattleWorkBlock.activeSlotMask;
                break;
            }
        }
    }
}

void BattleQueueCommandFD(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFD;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].param = 0;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].slotMask = g_BattleCommandArgs[argIndex].slotMask;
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
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFC;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattleQueueCommandFromRecordByte(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = g_BattleCommandArgs[argIndex].value;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}

void BattleSetPendingActorMask(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattlePendingSlotMask = g_BattleCommandArgs[argIndex].slotMask;
}

void BattleQueueCommandF9(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xF9;
    BattleCommitQueuedCommand(actorSlot, argIndex);
    g_BattleTurnState.countdownStates[actorSlot] = 0xFF;
    g_BattleSlotScriptFlags[actorSlot - MAX_PARTY_MEMBERS].removed = 1;
    g_BattleWorkBlock.slots[actorSlot].activeEffectFlags1 &= 0x8000;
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
    memmove(&g_BattleWorkBlock.slots[actorSlot], &g_BattleWorkBlock.slots[slot], sizeof(BattleTableEntry));
    g_BattleStateWork.commands[g_BattleCommandQueue->count].param = slot;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFB;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = actorSlot;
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
    BattleQueueArgMessage(argIndex, actorSlot);
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xF4;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattleQueueCommandF6(u8 actorSlot, u8 argIndex, u8 targetSlot) {
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xF6;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].slotMask = g_BattleCommandArgs[argIndex].slotMask;
    BattleCommitQueuedCommand(actorSlot, argIndex);
}
void BattlePrintLanguageErrorLoop(u8 actorSlot, u8 argIndex) {
    s32 i;
    s32 j;
    s32 k;

    for (i = 0; i < BATTLE_COMMAND_RECORD_COUNT; i++) {
        g_BattleStateWork.commands[i].command = BATTLE_COMMAND_NONE;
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
        case BATTLE_ARG_OP_END:
            again = 0;
            break;
        case BATTLE_ARG_OP_BEGIN_ACTION_AND_PATCH_QUEUE_MASK:
            BattleBeginActionAndPatchQueueMask(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_FD:
            BattleQueueCommandFD(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_FC:
            BattleQueueCommandFC(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_FROM_RECORD_BYTE:
            BattleQueueCommandFromRecordByte(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_SET_PENDING_ACTOR_MASK:
            BattleSetPendingActorMask(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_F9:
            BattleQueueCommandF9(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_FB:
            BattleQueueCommandFB(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_APPLY_COMMAND_BYTE_VAR:
            BattleApplyCommandByteVar(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_ADD_COMMAND_BYTE_VAR:
            BattleAddCommandByteVar(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_APPLY_COMMAND_WORD_VAR:
            BattleApplyCommandWordVar(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_ADD_COMMAND_WORD_VAR:
            BattleAddCommandWordVar(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_FA:
            BattleQueueCommandFA(i, actorSlot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_F4:
            BattleQueueCommandF4(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_F7:
            BattleQueueCommandF7(g_BattleCommandArgs[i].value, actorSlot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_F6:
            BattleQueueCommandF6(actorSlot, i, slot);
            break;
        case BATTLE_ARG_OP_QUEUE_COMMAND_F8:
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
        g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = actorSlot;
        g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0x1B;
        g_BattleCommandQueue->count = g_BattleCommandQueue->count + 1;
    }
    g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = actorSlot;
    g_BattleStateWork.commands[g_BattleCommandQueue->count].command = 0xFE;
    g_BattleSoundEnabled = 0;
}
void BattleRunActorCommands(u8 actorSlot) {
    g_BattleCommandQueue->count = 0;
    BattleClearSlotTotals();
    BattleClearQueuedCommandAmounts();
    g_BattleStateWork.commands[g_BattleCommandQueue->count].actorSlot = actorSlot;
    BattleUpdateFrame();
    BattleStartActorAction(1, actorSlot, 0, BattleFindLowestCountdownOtherSlot(actorSlot));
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
            g_BattleSlotRegs[slot].byteRegs[9 + i] = g_BattleActionOperands[i];
        }
        if (g_BattleDeadSlotMask & BattleSlotBitMask(g_BattleCommandQueue->slots[actorSlot].targetSlot)) {
            g_BattleSlotRegs[slot].byteRegs[0xE] = 1;
        } else {
            g_BattleSlotRegs[slot].byteRegs[0xE] = 0;
        }
    }
}
void BattleScriptCursorSkipWord(u8** pCursor) {
    *pCursor += 4;
}
void BattleScriptSkipFailedBlock(u8** pCursor) {
    while (**pCursor >= 0x80) {
        BattleScriptCursorSkipWord(pCursor);
    }
    while ((u32)((**pCursor - 0x80) & 0xFF) >= 0x70) {
        BattleScriptCursorSkipWord(pCursor);
    }
}
void BattleScriptRunActorTurn(u8 actorSlot, s32 effectFlag) {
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
        g_BattleStateWork.commands[i].command = BATTLE_COMMAND_NONE;
    }
    while (*pCursor != 0xFD) {
        if (*pCursor == 0xFF) {
            break;
        }
        if (*pCursor >= 0x80) {
            if ((BattleScriptEvalCondition(&pCursor, slot) & 0xFF) != 0) {
                continue;
            }
            BattleScriptSkipFailedBlock(&pCursor);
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
    if ((g_BattleWorkBlock.slots[slot + MAX_PARTY_MEMBERS].activeEffectFlags1 & 0x8000) != 0) {
        if ((g_BattleWorkBlock.slots[slot + MAX_PARTY_MEMBERS].blockFlags & 0x800) == 0) {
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
                    BattleScriptSkipFailedBlock(&pCursor);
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
// g_BattleWorkBlock.slots[slot].activeEffectFlags1 / g_BattleWorkBlock.slots[slot].blockFlags drops the loop's 0x170-byte induction
// variable and rearranges the saved registers (88.08%, 496 bytes, retail 500).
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
        flags = *(u16*)((u8*)&g_BattleWorkBlock.slots[0].activeEffectFlags1 + entryOffset);
        p = g_BattleCommandArgs;
        if ((flags & 0x8000) != 0) {
            if ((*(u16*)((u8*)&g_BattleWorkBlock.slots[0].blockFlags + entryOffset) & 0x800) == 0) {
                continue;
            }
        }
        for (j = 0; j < BATTLE_COMMAND_RECORD_COUNT; j++) {
            g_BattleStateWork.commands[j].command = endOp;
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
                BattleScriptSkipFailedBlock(&pCursor);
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
