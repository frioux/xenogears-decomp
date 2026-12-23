#include "common.h"
#include "psyq/libgpu.h"
#include "battle/actor.h"
#include "battle/menu.h"
#include "battle/scene.h"
#include "system/memory.h"
#include "battle_event/event.h"

extern u8 g_BattleEncounterEventFile[]; // byte 3 of the main exe's g_BattleEncounterRecord
extern void* bzero(void*, s32);
extern s32 SoundGetPendingSpuCommandType(s32);
extern s32 BattleDrawSpritePackage(s32 id, POLY_FT4* pPrims, s16 x, s16 y);

void BattleEventInit(void) {
    StreamDataQueueEntry queue[3];
    BattleEventPack* pEventFile;
    BattleEventData* pData;
    s32 i;
    s32 j;

    BattleUpdateFrame();
    BattleSetArchive20Entry0();
    pEventFile = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(2), 1);
    queue[0].archiveIndex = 2;
    queue[0].pData = pEventFile;
    g_BattleEventSpriteArchive = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(3), 0);
    queue[1].archiveIndex = 3;
    queue[1].pData = g_BattleEventSpriteArchive;
    queue[2].archiveIndex = 0;
    queue[2].pData = NULL;
    ArchiveStartStreamQueue(queue, 0, 0x80);
    BattleWaitForArchiveSync();
    ResolveArchiveEntryPointers(pEventFile);
    ResolveArchiveEntryPointers(g_BattleEventSpriteArchive);
    pData = LZSSHeapDecompress((g_BattleEncounterEventFile[0] + pEventFile->events)->pData, 0);
    g_BattleEventStrings = LZSSHeapDecompress((g_BattleEncounterEventFile[0] + pEventFile->events)->pStrings, 0);
    HeapFree(pEventFile);
    g_BattlePrimPool = BattleAllocHeapBlock(sizeof(BattlePrimPool), 0);
    bzero(g_BattlePrimPool, sizeof(BattlePrimPool));
    g_BattleRenderString = BattleAllocHeapBlock(0x98, 0);
    bzero(g_BattleRenderString, 0x78);
    g_BattleEventData = pData;
    g_BattlePrimPool->pCode = (u8*)(pData->actorCount * sizeof(BattleEventActorScripts) + (u32)pData + BATTLE_EVENT_ACTORS_OFFSET);
    for (i = 0; i < BATTLE_PRIM_POOL_SLOT_COUNT; i++) {
        g_BattlePrimPool->runOrder[i] = 0xFF;
    }
    for (i = 0; i < g_BattleEventData->actorCount; i++) {
        for (j = 0; j < BATTLE_EVENT_LEVEL_COUNT; j++) {
            g_BattlePrimPool->slots[i].scriptOffsets[j] = 0xFFFF;
            g_BattlePrimPool->slots[i].priorities[j] = BATTLE_EVENT_LEVEL_FREE;
            g_BattlePrimPool->slots[i].scripts[j] = BATTLE_EVENT_SCRIPT_NONE;
        }
        g_BattlePrimPool->runOrder[i] = i;
        g_BattlePrimPool->slots[i].scriptOffsets[0] = g_BattleEventData->actors[i].scriptOffsets[0];
        g_BattlePrimPool->slots[i].priorities[0] = 0;
        g_BattlePrimPool->slots[i].orderMode = 0xFF;
        g_BattlePrimPool->slots[i].scripts[0] = 0;
        g_BattlePrimPool->slots[i].level = 0;
        g_BattlePrimPool->slots[i].waitScript = BATTLE_EVENT_SCRIPT_NONE;
        g_BattlePrimPool->slots[i].speaker = 0xFF;
    }
    g_BattlePrimPool->unk7F5 = 4;
    for (i = 0; i < BATTLE_EVENT_TEXT_FIELD_COUNT; i++) {
        g_BattlePrimPool->textWindow[i] = g_BattleEventTextDefaults[i];
    }
    for (i = 0; i < 2; i++) {
        SetPolyFT4(&g_BattlePrimPool->prims[i]);
        setRGB0(&g_BattlePrimPool->prims[i], 0x80, 0x80, 0x80);
        SetSemiTrans(&g_BattlePrimPool->prims[i], 0);
        SetShadeTex(&g_BattlePrimPool->prims[i], 1);
        g_BattlePrimPool->prims[i].clut = GetClut(0, 0x1D0);
        g_BattlePrimPool->prims[i].tpage = GetTPage(1, 0, 0x3C0, 0x100);
    }
    g_BattleDisplayState->slotTimersActive = 1;
    g_BattleDisplayState->battleMenuOpen = 0;
    for (i = 0; i < BATTLE_PRIM_POOL_SLOT_COUNT; i++) {
        g_BattlePrimPool->actorBusy[i] = 0;
        g_BattleEventMoveStarted[i] = 0;
    }
    g_BattlePrimPool->musicLoaded = 0;
    BattleSetArchive20Entry0();
    g_BattlePrimPool->pSoundFile = BattleAllocHeapBlock(ArchiveDecodeAlignedSize(4), 0);
    ArchiveReadFileToBuffer(4, g_BattlePrimPool->pSoundFile, 0, 0x80);
    BattleWaitForArchiveSync();
    SoundAddSedsEntry(g_BattlePrimPool->pSoundFile);
    SoundGetPendingSpuCommandType(0x10);
    g_BattlePrimPool->soundLoaded = 1;
    g_BattleSoundBankSecondary = g_BattlePrimPool->pSoundFile;
    BattleLoadSoundWdsFile();
}

s32 BattleEventShutdown(void) {
    s32 stoppedMusic;

    HeapFree(g_BattlePrimPool);
    HeapFree(g_BattleRenderString);
    stoppedMusic = 0;
    HeapFree(g_BattleEventData);
    HeapFree(g_BattleEventStrings);
    HeapFree(g_BattleEventSpriteArchive);
    if (g_BattlePrimPool->musicLoaded) {
        stoppedMusic = 1;
        SoundStopAudioManager((AudioManager*)g_BattleAudioManager);
        BattleUpdateFrame();
        SoundDestroyAudioManager((AudioManager*)g_BattleAudioManager);
        BattleUpdateFrame();
    }
    if (g_BattlePrimPool->soundLoaded) {
        SoundStopElementsForSoundFile(g_BattlePrimPool->pSoundFile);
        SoundRemoveSedsEntry(g_BattlePrimPool->pSoundFile);
        BattleUpdateFrame();
        HeapFree(g_BattlePrimPool->pSoundFile);
        g_BattlePrimPool->soundLoaded = 0;
    }
    return stoppedMusic;
}

u16 BattleEventSelectLevel(BattlePrimPoolSlot* pActor) {
    s32 level;
    s32 i;
    u32 lowest;

    for (i = 0, lowest = BATTLE_EVENT_LEVEL_FREE; i < BATTLE_EVENT_LEVEL_COUNT; i++) {
        if (pActor->priorities[i] < lowest) {
            level = i;
        }
    }
    pActor->level = level;
    pActor->script = pActor->scripts[level];
    return pActor->scriptOffsets[level];
}

u16 BattleEventFindFreeLevel(BattlePrimPoolSlot* pActor) {
    s32 i;

    for (i = 1; i < BATTLE_EVENT_LEVEL_COUNT; i++) {
        if (pActor->priorities[i] == BATTLE_EVENT_LEVEL_FREE) {
            break;
        }
    }
    return i;
}

// 83.74%: 60 of retail's 61 instructions. In the highBitLiteral branch retail truncates the halved
// address again (srl 31; addu; sll 15; sra 16; sll 1) where this gives sra 1; sll 1, and retail's
// frame is 16 bytes against 8. Ruled out: s16/u16/s32 value, s16/s32 index locals, value /= 2,
// casts, static inline getters, decomp-permuter (6 min, no improvement).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/battle_event/nonmatchings/main/misc1", BattleEventReadArgs);
#else
void BattleEventReadArgs(u8* pCommand, u8 count, u8 literalMask, u8 highBitLiteral) {
    s32 i;
    s16 value;

    for (i = 0; i < count; i++) {
        if (highBitLiteral) {
            value = BATTLE_EVENT_WORD(&pCommand[1 + i * 2]);
            if (value < 0) {
                g_BattlePrimPool->args[i] = value & 0x7FFF;
            } else {
                g_BattlePrimPool->args[i] = g_BattlePrimPool->workWords[(s16)(value / 2)];
            }
        } else if ((literalMask << i) & 0x80) {
            g_BattlePrimPool->args[i] = BATTLE_EVENT_WORD(&pCommand[1 + i * 2]);
        } else {
            g_BattlePrimPool->args[i] = BATTLE_EVENT_VAR(&pCommand[1 + i * 2]);
        }
    }
}
#endif

u8 BattleEventCompare(s16 lhs, s16 rhs, u8 comparison) {
    u8 result = 0;

    switch (comparison & BATTLE_EVENT_COMPARE_MASK) {
    case BATTLE_EVENT_COMPARE_EQUAL:
        if (lhs == rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_NOT_EQUAL:
        if (lhs != rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_GREATER:
        if (lhs > rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_LESS:
        if (lhs < rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_GREATER_EQUAL:
        if (lhs >= rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_LESS_EQUAL:
        if (lhs <= rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_AND:
        if (lhs & rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_DIFFERENT:
        if (lhs != rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_OR:
        if (lhs | rhs) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_HAS_SLOT:
        if (BattleMaskHasSlotBit(lhs, rhs)) {
            result = 1;
        }
        break;
    case BATTLE_EVENT_COMPARE_LACKS_SLOT:
        if (!BattleMaskHasSlotBit(lhs, rhs)) {
            result = 1;
        }
        break;
    }
    return result;
}

u8 BattleEventActorSlot(u8 actorId) {
    u8 slot = 0;
    s32 i;
    u8 id = actorId;

    if (id < 0x10) {
        for (i = 0; i < 3; i++) {
            if (g_BattleWorkBlock.characterIds[i] != 0xFF && g_BattleWorkBlock.characterIds[i] == id) {
                slot = i;
                break;
            }
        }
    } else {
        slot = id - 0xD;
    }
    return slot;
}

void BattleEventDrawTextCursor(s16 x, s16 y) {
    s32 x1;
    s32 y1;

    if (--g_BattleEventTextCursorFrame < 0) {
        g_BattleEventTextCursorFrame = 4;
    }
    g_BattleDisplayState->cursorPackageCount =
        BattleDrawSpritePackage(g_BattleEventTextCursorFrame + 0xE0, g_BattleGraphicsWork->cursorPrims, x, y);
    x1 = g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].x1;
    y1 = g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].y1;
    g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].x1 = g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].x2;
    g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].y1 = g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].y2;
    g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].x2 = x1;
    g_BattleGraphicsWork->cursorPrims[g_BattleStateWork.bufferIndex].y2 = y1;
    g_BattleDisplayState->cursorPrimStart = g_BattleStateWork.bufferIndex;
    g_BattleDisplayState->cursorPending = 1;
}

s32 BattleEventOpReturn(s32 actor) {
    g_BattlePrimPool->slots[actor].scripts[g_BattlePrimPool->slots[actor].level] = BATTLE_EVENT_SCRIPT_NONE;
    g_BattlePrimPool->slots[actor].priorities[g_BattlePrimPool->slots[actor].level] = BATTLE_EVENT_LEVEL_FREE;
    g_BattlePrimPool->slots[actor].scriptOffsets[g_BattlePrimPool->slots[actor].level] = 0xFFFF;
    g_BattlePrimPool->slots[actor].scripts[0] = 1;
    g_BattlePrimPool->slots[actor].level = 0;
    g_BattlePrimPool->slots[actor].priorities[0] = 7;
    g_BattlePrimPool->slots[actor].scriptOffsets[0] = g_BattleEventData->actors[actor].scriptOffsets[1];
    g_BattlePrimPool->slots[actor].waitScript = BATTLE_EVENT_SCRIPT_NONE;
    return 0;
}

s32 BattleEventOpJump(s32 actor, u8* pCommand) {
    g_BattlePrimPool->slots[actor].scriptOffsets[g_BattlePrimPool->slots[actor].level] = BATTLE_EVENT_WORD(&pCommand[1]);
    return 0;
}

s32 BattleEventOpJumpUnless(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    if (!BattleEventCompare(g_BattlePrimPool->args[0], g_BattlePrimPool->args[1], pCommand[5])) {
        g_BattlePrimPool->slots[actor].scriptOffsets[g_BattlePrimPool->slots[actor].level] = BATTLE_EVENT_WORD(&pCommand[6]);
        return 0;
    }
    return 8;
}

s32 BattleEventOpRequest(s32 actor, u8* pCommand) {
    s32 result = 0;
    u8 level;

    level = BattleEventFindFreeLevel(&g_BattlePrimPool->slots[pCommand[1]]);
    if (level != BATTLE_EVENT_LEVEL_COUNT) {
        g_BattlePrimPool->slots[actor].waitScript = pCommand[2] & 0x1F;
        g_BattlePrimPool->slots[pCommand[1]].priorities[level] = pCommand[2] >> 5;
        g_BattlePrimPool->slots[pCommand[1]].scriptOffsets[level] = (&g_BattleEventData->actors[pCommand[1]])->scriptOffsets[g_BattlePrimPool->slots[actor].waitScript];
        g_BattlePrimPool->slots[pCommand[1]].scripts[level] = g_BattlePrimPool->slots[actor].waitScript;
        result = 3;
    }
    return result;
}

s32 BattleEventOpRequestWaitStart(s32 actor, u8* pCommand) {
    s32 result = 0;

    if (g_BattlePrimPool->slots[actor].waitScript != (pCommand[2] & 0x1F)) {
        BattleEventOpRequest(actor, pCommand);
    } else if (g_BattlePrimPool->slots[actor].waitScript == g_BattlePrimPool->slots[pCommand[1]].script) {
        g_BattlePrimPool->slots[actor].waitScript = BATTLE_EVENT_SCRIPT_NONE;
        result = 3;
    }
    return result;
}

s32 BattleEventOpRequestWaitEnd(s32 actor, u8* pCommand) {
    s32 result = 0;
    s32 i;
    u8 done = 1;

    if (g_BattlePrimPool->slots[actor].waitScript != (pCommand[2] & 0x1F)) {
        BattleEventOpRequest(actor, pCommand);
    } else {
        for (i = 0; i < BATTLE_EVENT_LEVEL_COUNT; i++) {
            if (g_BattlePrimPool->slots[pCommand[1]].scripts[i] == g_BattlePrimPool->slots[actor].waitScript) {
                done = 0;
                break;
            }
        }
        if (done && g_BattlePrimPool->slots[actor].waitScript != g_BattlePrimPool->slots[pCommand[1]].script) {
            result = 3;
            g_BattlePrimPool->slots[actor].waitScript = BATTLE_EVENT_SCRIPT_NONE;
        }
    }
    return result;
}

s32 BattleEventOpSet(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) = g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpSetTrue(s32 actor, u8* pCommand) {
    BATTLE_EVENT_VAR(&pCommand[1]) = 1;
    return 3;
}

s32 BattleEventOpClear(s32 actor, u8* pCommand) {
    BATTLE_EVENT_VAR(&pCommand[1]) = 0;
    return 3;
}

s32 BattleEventOpAdd(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) += g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpSub(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) -= g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpBitSet(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) |= g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpBitClear(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) &= ~g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpIncrement(s32 actor, u8* pCommand) {
    BATTLE_EVENT_VAR(&pCommand[1])++;
    return 3;
}

s32 BattleEventOpDecrement(s32 actor, u8* pCommand) {
    BATTLE_EVENT_VAR(&pCommand[1])--;
    return 3;
}

s32 BattleEventOpAnd(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) &= g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpOr(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) |= g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpXor(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) ^= g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpShiftLeft(s32 actor, u8* pCommand) {
    s32 var = (((pCommand[2] << 8) | pCommand[1]) >> 1);

    BattleEventReadArgs(pCommand, 2, 0, 0);
    g_BattlePrimPool->workWords[var] <<= g_BattlePrimPool->args[1];
    return 5;
}

s32 BattleEventOpShiftRight(s32 actor, u8* pCommand) {
    s32 var = (((pCommand[2] << 8) | pCommand[1]) >> 1);

    BattleEventReadArgs(pCommand, 2, 0, 0);
    g_BattlePrimPool->workWords[var] >>= g_BattlePrimPool->args[1];
    return 5;
}

s32 BattleEventOpRandom(s32 actor, u8* pCommand) {
    BATTLE_EVENT_VAR(&pCommand[1]) = BattleRandomRange(0, 0x7FFF);
    return 3;
}

s32 BattleEventOpRandomBelow(s32 actor, u8* pCommand) {
    BATTLE_EVENT_VAR(&pCommand[3]) = BattleRandomRange(0, pCommand[1] | (pCommand[2] << 8));
    return 5;
}

s32 BattleEventOpMul(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) = g_BattlePrimPool->args[0] * g_BattlePrimPool->args[1];
    return 6;
}

s32 BattleEventOpDiv(s32 actor, u8* pCommand) {
    BattleEventReadArgs(pCommand, 2, pCommand[5], 0);
    BATTLE_EVENT_VAR(&pCommand[1]) = (s32)g_BattlePrimPool->args[0] / (s32)g_BattlePrimPool->args[1];
    return 6;
}
