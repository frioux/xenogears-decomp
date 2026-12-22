#include "common.h"
#include "system/memory.h"
#include "system/animation.h"

// TU is compiled on GCC 2.7.2 or 2.6.0

// .sdata
s32 g_WorkListNextTaskId; // Counter the entries' task IDs (unk10) are taken from
int g_NumTimerWorkListEntries;
int g_NumWorkListEntries;
SpriteData* g_SpriteAnimFrameListHead; // Head of the list of sprites with a changed animation frame

// .bss
WorkListEntry* g_WorkListActiveEntry; // Entry the update loops are currently processing
WorkListEntry* g_TimerWorkList;
WorkListEntry* g_WorkListUpdateCursor; // Entry the update loops will process next
WorkListEntry* g_WorkList;

// Declared in another TU, so these are not small data
extern u8 g_FlagTimerWorkListAdds; // Read by TimerWorkListAddTask
extern int g_WorkListCurTimer;
extern s32 g_NumFlaggedTimerWorkListEntries; // Number of entries with the unk14_3 flag set
extern short g_BattleWaitFrameCountdown; // Set to 0 when g_WorkListCurTimer above reaches 0

void WorkListAddTask(WorkListEntry* pData, WorkListEntry* pEntry);
void WorkListRemoveTask(WorkListEntry* pTask);
void WorkListDeleteTask(WorkListEntry* pTask);
void TimerWorkListAddTask(WorkListEntry* pData, WorkListEntry* pEntry);
void TimerWorkListRemoveTask(WorkListEntry* pTask);
void TimerWorkListDeleteTask(WorkListEntry* pTask);

void WorkListsFreeAllEntries(void) {
    WorkListEntry* pEntry;

    pEntry = g_TimerWorkList;
    while (pEntry != NULL) {
        pEntry->onFreeCallback(pEntry);
        pEntry = g_TimerWorkList;
    }

    pEntry = g_WorkList;
    while (pEntry != NULL) {
        pEntry->onFreeCallback(pEntry);
        pEntry = g_WorkList;
    }
}

void WorkListsReset(void) {
    g_TimerWorkList = NULL;
    g_WorkList = NULL;
    g_NumTimerWorkListEntries = 0;
    g_NumWorkListEntries = 0;
    g_WorkListCurTimer = 0;
}

void TimerWorkListUpdate(void) {
    WorkListCallback_t pFnCallback;
    WorkListEntry* pEntry;

    // Count down timer
    if (g_WorkListCurTimer != 0) {
        g_WorkListCurTimer--;
        if (g_WorkListCurTimer == 0) {
            g_BattleWaitFrameCountdown = 0;
        }

    // Timer has reached zero, run every timer entry
    } else {
        g_WorkListUpdateCursor = g_TimerWorkList;
        while (g_WorkListUpdateCursor != NULL) {
            pEntry = g_WorkListUpdateCursor;
            g_WorkListActiveEntry = pEntry;
            g_WorkListUpdateCursor = pEntry->pNext;
            pFnCallback = pEntry->onTriggerCallback;
            if (pFnCallback) {
                pFnCallback(pEntry);
            }
        }
    }
}

void WorkListUpdate(void) {
    WorkListCallback_t pFnCallback;
    WorkListEntry* pEntry;

    g_WorkListUpdateCursor = g_WorkList;
    while (g_WorkListUpdateCursor != NULL) {
        pEntry = g_WorkListUpdateCursor;
        g_WorkListActiveEntry = pEntry;
        g_WorkListUpdateCursor = pEntry->pNext;
        pFnCallback = pEntry->onTriggerCallback;
        if (pFnCallback) {
            pFnCallback(pEntry);
        }
    }
}

void WorkListAddTask(WorkListEntry* pData, WorkListEntry* pEntry) {
    pEntry->unk0 = pData;
    pEntry->pNext = g_WorkList;
    g_WorkList = pEntry;
    pEntry->unk14 = pData->unk10;
    pEntry->unk14_1 = 0;
    pEntry->unk14_2 = 0;
    pEntry->unk14_3 = 0;
    pEntry->unk10 = g_WorkListNextTaskId++;
    pEntry->onTriggerCallback = NULL;
    pEntry->onFreeCallback = WorkListRemoveTask;
    g_NumWorkListEntries++;
}









WorkListEntry* WorkListAllocateTask(void* pData, int dataSize) {
    WorkListEntry* pEntry;

    pEntry = HeapAlloc(dataSize + sizeof(WorkListEntry), g_TaskHeapAllocFlags);
    WorkListAddTask(pData, pEntry);
    pEntry->onFreeCallback = WorkListDeleteTask;
    return pEntry;
}


void WorkListRemoveTask(WorkListEntry* pTargetEntry) {
    WorkListEntry* pPrevEntry;
    WorkListEntry* pCurEntry;

    pPrevEntry = NULL;
    for (pCurEntry = g_WorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (pCurEntry == pTargetEntry) {
            if (pPrevEntry != NULL) {
                pPrevEntry->pNext = pCurEntry->pNext;
            } else {
                g_WorkList = pCurEntry->pNext;
            }

            if (g_WorkListUpdateCursor == pTargetEntry) {
                g_WorkListUpdateCursor = pTargetEntry->pNext;
            }

            break;
        }

        pPrevEntry = pCurEntry;
    }

    // Target entry was not found
    if (pCurEntry == NULL) {
        g_NumWorkListEntries++;
    }

    g_NumWorkListEntries--;
}

void WorkListDeleteTask(WorkListEntry* pTask) {
    WorkListRemoveTask(pTask);
    HeapFree(pTask);
}

// Best: 89.55% under the unit's XenoWorkList preset (gcc-2.7.2-cdk + maspsx --dont-expand-li), 232 bytes / 58 insns against retail's 240 / 60. Structure is right: one merged unk14-word RMW (value from pData->unk10 plus three one-at-a-time clears of bits 29/30/31), unk10 word gets the counter and keeps its top bits, the four mask constants sit at the top in retail's registers, both flag arms are present, head insert and count increments are exact. Two residuals, both named walls in tools/rounds/levers.md under the lever a-bitfield-merge-needs-adjacency: (1) retail loads the counter early (lw a3,gp right after the masks) and its unk14/unk10 words land in v0/v1, while this body loads the counter late into v0 and the flag lbu is hoisted above the unk14 store; (2) retail's taken arm stores through t3 and its else arm through v1, a copy made in the beqz delay slot, so cross-jumping leaves retail's two arm-tail stores separate - gcc here merges them into one shared store after the j and fills the beqz slot with the pNext store, and that merge is exactly the 2 missing instructions. Round 485 measured: this park 89.55; the same body with if (g_FlagTimerWorkListAdds) and no != 0 89.55 (identical emission); -O3 89.55. Earlier rounds: old park shape 55.23, unk10=id between group and clears 58.70, group after unk0 with inline post-increment 84.20, id local first 80.62, group after callbacks 60.73, unk10 statement next to the if 84.20 (tie); presets 2.6.0 79.7 and 2.7.2-cdk 83.72 under the default maspsx flags; a 4-minute permuter run found one better body (956 -> 806) that wrote the set through an UNINITIALISED pointer and was rejected as wrong code. Round 498 re-measured: un-parked baseline 89.55; a local pointer for the else arm 89.55 (gcc coalesces the two pseudos away, so the copy cannot be bought that way); the else arm as a whole-word AND (*(u32*)((u8*)pEntry + 0x14) &= 0x7FFFFFFF) 89.55 with identical emission, so the arm-tail merge is not the expander path either; deriving the bitfield from the flag test (if (flag) count++; unk14_3 = flag != 0) drops to 74.20 / 55 insns / 220 bytes (gcc emits sltu+sll and shares one store); 2.6.0 under the unit's maspsx flags 79.88. The one thing retail has that this body cannot: the else arm's store base is a separate pseudo (the move sits in the beqz slot), and gcc 2.7.2 only splits that live range when the two arm tails differ. The two arm-tail registers are not reachable from an honest spelling - park, do not re-spell.
// Round 587 re-measured live: 89.55%, 232 bytes / 58 insns against retail's 240 / 60 (unchanged from rounds 485/498). NEW: this unit compiles with -fschedule-insns ENABLED (build/src/slus_006.64/system/work_list.c.s header reads '-fschedule-insns -fschedule-insns2'; a MIPS cc1 -O2 default, not a preset flag), so the whole residual is sched1's, not statement order: sched1 hoists the g_FlagTimerWorkListAdds lbu above the unk14 store group, which is why it takes a0 (retail's stays after the store and reuses the dying v0), and it moves addiu a3,a3,1 up four slots - no source spelling reaches either. The remaining delta is the arm-tail merge (retail's else arm stores through a v1 copy of t3 made in the beqz slot; gcc merges the two arm stores into one and puts the pNext store in the slot), which is the 2 missing instructions. Same conclusion as round 498 by a different route: park.
// Round 632 re-measured live under the unit preset: 89.55% / 232 bytes / 58 insns against retail's 240 / 60 (unchanged from rounds 485/498/587, note above in sync). The preset axis is now measured on the whole unit rather than one function: try_flags.sh --all --gcc gcc-2.7.2-psx puts this body at 84.20 (worse) while lifting the sibling to 89.34, and costs SpriteAnimFrameListSetFrame 1.7 points (98.27), so no single compiler carries both parks and the unit stays on XenoWorkList/CDK. The 2 missing instructions are still the arm tail: retail copies pEntry into v1 in the beqz slot and stores the else arm through it (lw v0,20(v1) / sw v0,20(v1)) while cross-jumping merges ours into one store, and per the a-bitfield-merge-needs-adjacency lever that second base pseudo only appears for a pointer gcc cannot prove equal to pEntry, i.e. uninitialised code we will not ship. Adjacent but not the size gap: sched1 sinks retail's pNext store above the beqz where ours rides the branch delay slot - a schedule, not a spelling. Park.
// Round 646 re-measured live under the unit preset: 89.55% / 232 bytes / 58 insns against retail's 240 / 60, unchanged. Tried the sched-barrier lever (do{ }while(0) as a region split) at both ends of the flag test: before the if 79.25% / 236 bytes / 59 insns (it does stop sched1 hoisting the flag lbu above the unk14 store - retail's placement - but then the beqz delay slot takes lui v1,0x8000 and the tail reshuffles), and between the unk14 group and the unk10 statement 57.63% / 232 bytes (rotates every register). So the barrier is a real knob here but no placement of it buys the 2 missing instructions, which remain the arm-tail cross-jump merge (retail's else arm stores through a v1 copy of t3 made in the beqz slot). Rounds 398/485/498/587/632 stand: park.
// Round 667 re-measured live under the unit preset: 89.55% / 232 bytes / 58 insns against retail's 240 / 60, unchanged, and four isolated statement-order probes all tie or lose (so the sibling's round-667 win does not transfer): onFree/onTrigger swapped in source 89.55 (byte-identical); an old-head local `pOldHead = g_TimerWorkList; pEntry->pNext = pOldHead;` 89.55 (cse'd away); the unk10 statement moved after the two callback stores 89.55 (byte-identical); the natural `pNext/g_TimerWorkList` at the top of the body, the sibling's winning shape, 68.68 because it loads the head before the masks. The 2 missing instructions are still retail's second arm-tail base pseudo plus the pNext store that ours puts in the beqz delay slot instead, and the flag lbu hoist follows from them. Park.
// Round 687 re-measured live under the unit preset: 89.55% / 232 bytes / 58 insns against retail's 240 / 60, unchanged since rounds 485/498/587/632/646/667, so the lever a-bitfield-merge-needs-adjacency is the final word on it. Two probes new this round: inverting the test (if (flag == 0) { unk14_3 = 0 } else { count++; unk14_3 = 1 }) drops to 66.62% / 228 bytes / 57 insns, and reading the flag into a u8 local before the test is byte-identical at 89.55 (sched1 still hoists the lbu into a0). The 2 missing instructions are provably the cross-jump: retail's used arm stores through t3 and its clear arm through a v1 copy of t3 made in the beqz delay slot, so the two 'sw v0, 20(base)' arm tails are NOT identical and both survive; ours shares one base, the tails are identical, and jump.c merges them into a single store reached from both arms. Only a pointer gcc cannot prove equal to pEntry breaks that merge, i.e. uninitialised code (the permuter's only find in round 398, rejected as wrong code). Park; do not re-spell.
// Round 715 re-measured live under the unit preset: 89.55% / 232 bytes / 58 insns against retail's 240 / 60, unchanged since rounds 485/498/587/632/646/667/687; the a-bitfield-merge-needs-adjacency lever (read in full this round) is the final word. Two probes new this round. (1) The clear arm as a NON-compound whole-word write (pEntry->unk14 = pEntry->unk14 & 0x7FFFFFFF) is NOT byte-identical to the round-498 compound-through-a-u32-cast form: 81.88% / 252 bytes / 63 insns, because gcc loads the flags word for the value and again for the store, so among whole-word spellings only the compound one folds and it ties the bitfield form at 89.55 / 232 / 58. (2) The clear arm can also be spelled through the head that was just stored (g_TimerWorkList->unk14_3 = 0, same object, honest but not what a programmer writes): BYTE-IDENTICAL to pEntry->unk14_3 = 0 at 232 / 58 / 89.55, i.e. gcc forwards the stored head straight back, so not even a different base NAME in the source produces retail's second pseudo. Residual unchanged and pinned by the same diff three rounds running: ours puts the then arm's 'or' in the j delay slot and reaches ONE shared 'sw v0,20(pEntry)' from both arms (232 bytes), retail has the 'or' before the j, its 'sw' in the delay slot, and the clear arm doing lw v0,20(v1) / sw v0,20(v1) through a v1 copy of t3 made in the beqz slot (240 bytes) - the 2 missing instructions are that second base pseudo plus the store the merge removes, and jump.c keeps both stores only when the two arm tails differ in base or in value register (retail's differ in base only). Park, do not re-spell.
// Round 735 re-measured live under the unit preset: 89.55% / 232 bytes / 58 insns against retail's 240 / 60, unchanged since rounds 485/498/587/632/646/667/687/715. Two probes new this round, both closing routes the earlier notes left open on the cross-jump merge. (1) The clear arm as a VOLATILE whole-word store (*(volatile u32*)((u8*)pEntry + 0x14) &= 0x7FFFFFFF) emits BYTE-IDENTICALLY to the bitfield form at 89.55 / 232 / 58, so a volatile-qualified reference does NOT inhibit gcc 2.7.2's cross-jump merge - the merge is not a side-effect-purity question, no qualifier breaks it. (2) The set arm as a non-compound whole-word OR (pEntry->unk14 |= 0x80000000u, the mirror of round 715's clear-arm probe) is much worse: 69.80% / 252 bytes / 63 insns, because '|=' reloads the word and rotates the whole function's base register to t1. The 2 missing instructions remain retail's second arm-tail base pseudo (addu v1,t3 made in the beqz slot) plus the arm-tail store that jump.c's merge deletes; park, do not re-spell.
// Round 772 re-measured live under the unit preset (un-parked, full first diff read): 89.55% / 232 bytes / 58 insns against retail's 240 / 60, unchanged since rounds 485/498/587/632/646/667/687/715/735. One probe new this round, on the arm-INTERNAL order rather than the test shape: writing the then arm as pEntry->unk14_3 = 1; then g_NumFlaggedTimerWorkListEntries++; (retail's order is count first) measures 81.78% / 236 bytes / 59 insns and STILL merges the two arm-tail stores into one sw v0,20(t3) reached from both arms (it only moves the then arm's store inside the arm and leaves a nop in the j slot), so the cross-jump is not sensitive to arm-internal statement order either. The a-bitfield-merge-needs-adjacency lever's conclusion stands unchanged: the 2 missing instructions are retail's second arm-tail base pseudo (addu v1,t3 made in the beqz delay slot) plus the arm-tail store jump.c deletes when both arms share base and value register, and no honest spelling splits that pseudo. Park, do not re-spell.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/slus_006.64/nonmatchings/system/work_list", TimerWorkListAddTask);
#else
void TimerWorkListAddTask(WorkListEntry* pData, WorkListEntry* pEntry) {
    pEntry->unk0 = pData;
    pEntry->unk14 = pData->unk10;
    pEntry->unk14_1 = 0;
    pEntry->unk14_2 = 0;
    pEntry->unk14_3 = 0;
    pEntry->unk10 = g_WorkListNextTaskId++;
    pEntry->onTriggerCallback = NULL;
    pEntry->onFreeCallback = TimerWorkListRemoveTask;
    pEntry->pNext = g_TimerWorkList;
    g_TimerWorkList = pEntry;
    if (g_FlagTimerWorkListAdds != 0) {
        g_NumFlaggedTimerWorkListEntries++;
        pEntry->unk14_3 = 1;
    } else {
        pEntry->unk14_3 = 0;
    }
    g_NumTimerWorkListEntries++;
}
#endif
















WorkListEntry* TimerWorkListAllocateTask(void* pData, int dataSize) {
    WorkListEntry* pEntry;

    pEntry = HeapAlloc(dataSize + sizeof(WorkListEntry), g_TaskHeapAllocFlags);
    TimerWorkListAddTask(pData, pEntry);
    pEntry->onFreeCallback = TimerWorkListDeleteTask;
    pEntry->unk4 = NULL;
    return pEntry;
}

void WorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback) {
    pTask->onTriggerCallback = callback;
}

void TimerWorkListSetTaskCallback(WorkListEntry* pTask, WorkListCallback_t callback) {
    pTask->onTriggerCallback = callback;
}

void WorkListTaskSetOnFreeCallback(WorkListEntry* pTask, WorkListCallback_t callback) {
    pTask->onFreeCallback = callback;
}

WorkListCallback_t WorkListTaskGetTaskCallback(WorkListEntry* pTask) {
    return pTask->onTriggerCallback;
}

WorkListCallback_t WorkListTaskGetOnFreeCallback(WorkListEntry* pTask) {
    return pTask->onFreeCallback;
}

void TimerWorkListRemoveTask(WorkListEntry* pTargetEntry) {
    WorkListEntry* pPrevEntry;
    WorkListEntry* pCurEntry;

    pPrevEntry = NULL;
    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (pCurEntry == pTargetEntry) {
            if (pPrevEntry != NULL) {
                pPrevEntry->pNext = pCurEntry->pNext;
            } else {
                g_TimerWorkList = pCurEntry->pNext;
            }

            if (g_WorkListUpdateCursor == pTargetEntry) {
                g_WorkListUpdateCursor = pTargetEntry->pNext;
            }

            break;
        }

        pPrevEntry = pCurEntry;
    }

    if (pTargetEntry->unk14_3) {
        g_NumFlaggedTimerWorkListEntries--;
    }

    g_NumTimerWorkListEntries--;
}

void TimerWorkListDeleteTask(WorkListEntry* pTask) {
    TimerWorkListRemoveTask(pTask);
    HeapFree(pTask);
}

// Unlink target entry from lists if certain flags are met
void WorkListsRemoveEntriesForData(WorkListEntry* pTargetEntry) {
    WorkListCallback_t pFnOnDeleteCallback;
    WorkListEntry* pCurEntry;
    WorkListEntry* pPrevEntry;

    pPrevEntry = NULL;
    for (pCurEntry = g_WorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (
            pCurEntry->unk0 == pTargetEntry &&
            (pCurEntry->unk14_2 & 1) == 0 &&
            pCurEntry->unk14 == pTargetEntry->unk10
        ) {
            if (pPrevEntry) {
                pPrevEntry->pNext = pCurEntry->pNext;
            } else {
                g_WorkList = pCurEntry->pNext;
            }
            if (g_WorkListUpdateCursor == pCurEntry) {
                g_WorkListUpdateCursor = pCurEntry->pNext;
            }

            pFnOnDeleteCallback = pCurEntry->onFreeCallback;
            if (pFnOnDeleteCallback) {
                pFnOnDeleteCallback(pCurEntry);
            }
        } else {
            pPrevEntry = pCurEntry;
        }
    }

    pPrevEntry = NULL;
    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (
            pCurEntry->unk0 == pTargetEntry &&
            (pCurEntry->unk14_2 & 1) == 0 &&
            (pCurEntry->unk14 & 0x1FFFFFFF) == pTargetEntry->unk10
        ) {
            if (pPrevEntry) {
                pPrevEntry->pNext = pCurEntry->pNext;
            } else {
                g_TimerWorkList = pCurEntry->pNext;
            }
            if (g_WorkListUpdateCursor == pCurEntry) {
                g_WorkListUpdateCursor = pCurEntry->pNext;
            }

            pFnOnDeleteCallback = pCurEntry->onFreeCallback;
            if (pFnOnDeleteCallback) {
                pFnOnDeleteCallback(pCurEntry);
            }
        } else {
            pPrevEntry = pCurEntry;
        }
    }
}

// Clear pCurEntry->unk4->field_0x70 of the target entry if its unk14_1 flag is set
void TimerWorkListClearDataField70(WorkListEntry* pTargetEntry) {
    WorkListEntry* pCurEntry;

    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (pCurEntry->unk0 == pTargetEntry) {
            if (pCurEntry->unk14 == pTargetEntry->unk10 && (pCurEntry->unk14_1 & 1)) {
                ((SpriteData*)pCurEntry->unk4)->field_0x70 = NULL;
            }
        }
    }
}

// Find a timer entry started for pTargetEntry whose callback matches
WorkListEntry* TimerWorkListFindEntryForDataAndCallback(WorkListEntry* pTargetEntry, WorkListCallback_t pCallback) {
    WorkListEntry* pCurEntry;

    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (
            pCurEntry->unk0 == pTargetEntry &&
            pCurEntry->unk14 == pTargetEntry->unk10 &&
            pCurEntry->onTriggerCallback == pCallback
        ) {
            return pCurEntry;
        }
    }
    return NULL;
}

// Find the timer entry started for pTargetEntry
WorkListEntry* TimerWorkListFindEntryForData(WorkListEntry* pTargetEntry) {
    WorkListEntry* pCurEntry;

    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (pCurEntry->unk0 == pTargetEntry && pCurEntry->unk14 == pTargetEntry->unk10) {
            return pCurEntry;
        }
    }
    return NULL;
}

// Find the timer entry running pCallback
WorkListEntry* TimerWorkListFindEntryByCallback(WorkListCallback_t pCallback) {
    WorkListEntry* pCurEntry;

    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (pCurEntry->onTriggerCallback == pCallback) {
            return pCurEntry;
        }
    }
    return NULL;
}

void WorkListsDeleteTasks(WorkListEntry* pTasks) {
    WorkListRemoveTask(pTasks + 1);
    TimerWorkListRemoveTask(pTasks);
    HeapFree(pTasks);
}

WorkListEntry* WorkListsAddTasks(u_int allocSize, void* pData, WorkListCallback_t pTimerCallback,
                                 WorkListCallback_t pWorkCallback, WorkListCallback_t pOnFreeCallback) {
    WorkListEntry* pEntry;
    WorkListEntry* pWorkEntry;

    pEntry = HeapAlloc(allocSize, g_TaskHeapAllocFlags);
    TimerWorkListAddTask(pData, pEntry);
    pWorkEntry = pEntry + 1;
    WorkListAddTask(pEntry, pWorkEntry);
    TimerWorkListSetTaskCallback(pEntry, pTimerCallback);
    WorkListSetTaskCallback(pWorkEntry, pWorkCallback);
    if (pOnFreeCallback != NULL) {
        WorkListTaskSetOnFreeCallback(pEntry, pOnFreeCallback);
    } else {
        WorkListTaskSetOnFreeCallback(pEntry, WorkListsDeleteTasks);
    }
    pEntry->unk4 = pEntry;
    pEntry[1].unk4 = pEntry; // pEntry[1] and not pWorkEntry, to keep pEntry in a register
    return pEntry;
}

// This may be the start of a new TU
void SpriteAnimFrameListReset(void) {
    g_SpriteAnimFrameListHead = NULL;
}

void SpriteAnimFrameListClear(void) {
    g_SpriteAnimFrameListHead = NULL;
}

void SpriteClearDirTransforms(SpriteData* pSpriteData);
void SpriteApplyFrameDirTransforms(SpriteData* pSpriteData, s32 index, void* pVramData);
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern SpriteAnimPackage g_SpriteAnimPackageDirs5;

void SpriteAnimFrameListSetFrame(SpriteData* pSpriteData, u16 animFrame) {
    SpriteData* pOldHead;
    SpriteData* pCurSpriteData;

    if ((pSpriteData->field_0x3C_0 & 3) != 1) {
        pSpriteData->curSpriteFrame = 0;
        return;
    }
    if ((pSpriteData->field_0x40 >> 20) & 1) {
        pSpriteData->field_0x40 &= ~0x100000;
        if (pSpriteData->pBase->pDirTransforms != NULL) {
            SpriteClearDirTransforms(pSpriteData);
        }
    }
    if ((pSpriteData->field_0x40 >> 17) & 1) {
        pCurSpriteData = g_SpriteAnimFrameListHead;
        if (pCurSpriteData != NULL) {
          do {
            if (pCurSpriteData == pSpriteData) {
                if (
                    pSpriteData->pVramData != &g_SpriteAnimPackageDirs6 &&
                    pSpriteData->pVramData != &g_SpriteAnimPackageDirs5 &&
                    ((pSpriteData->field_0x40 >> 19) & 1) == 0
                ) {
                    SpriteApplyFrameDirTransforms(pSpriteData, *(u16*)&pSpriteData->curSpriteFrame, pSpriteData->pVramData);
                }
                pSpriteData->curSpriteFrame = animFrame;
                return;
            }
            if (animFrame) {
                pCurSpriteData = pCurSpriteData->pBase->pNextSpriteData;
            } else {
                pCurSpriteData = pCurSpriteData->pBase->pNextSpriteData;
            }
          } while (pCurSpriteData != NULL);
        }
    }
    pOldHead = g_SpriteAnimFrameListHead;
    pSpriteData->curSpriteFrame = animFrame;
    g_SpriteAnimFrameListHead = pSpriteData;
    pSpriteData->field_0x40 |= 0x20000;
    pSpriteData->pBase->pNextSpriteData = pOldHead;
}



// Unlink SpriteData entry from list
void SpriteAnimFrameListRemove(SpriteData* pSpriteData) {
    SpriteData* pCurSpriteData;
    SpriteData* pPrevSpriteData;

    pPrevSpriteData = NULL;
    for (pCurSpriteData = g_SpriteAnimFrameListHead; pCurSpriteData != NULL;
         pCurSpriteData = pCurSpriteData->pBase->pNextSpriteData) {
        if (pCurSpriteData == pSpriteData) {
            if (pPrevSpriteData != NULL) {
                pPrevSpriteData->pBase->pNextSpriteData = pCurSpriteData->pBase->pNextSpriteData;
            } else {
                g_SpriteAnimFrameListHead = pCurSpriteData->pBase->pNextSpriteData;
            }
        } else {
            pPrevSpriteData = pCurSpriteData;
        }
    }
}

void func_8001DAE8(SpriteData* pSpriteData, u16 animFrame, void* pVramData);

void SpriteAnimFrameListFlush(void) {
    SpriteData* pSpriteData;
    u16 animFrame;

    pSpriteData = g_SpriteAnimFrameListHead;
    while (pSpriteData != NULL) {
        // Read as unsigned: curSpriteFrame is s16 in the struct but -1 is a valid frame
        animFrame = (u16)pSpriteData->curSpriteFrame;
        if (animFrame == 0) {
            pSpriteData->field_0x40 &= ~0xFC;
        } else {
            func_8001DAE8(pSpriteData, animFrame, pSpriteData->pVramData);
        }

        pSpriteData = pSpriteData->pBase->pNextSpriteData;
    }

    g_SpriteAnimFrameListHead = NULL;
}

