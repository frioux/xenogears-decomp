#include "common.h"
#include "system/memory.h"
#include "system/animation.h"

// .sdata
s32 g_WorkListNextTaskId; // Counter the entries' task IDs (taskId) are taken from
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
extern s32 g_NumFlaggedTimerWorkListEntries; // Number of entries with isCounted set
extern short g_BattleWaitFrameCountdown; // Set to 0 when g_WorkListCurTimer above reaches 0

void WorkListAddTask(WorkListEntry* pData, WorkListEntry* pEntry);
void WorkListRemoveTask(WorkListEntry* pTask);
void WorkListDeleteTask(WorkListEntry* pTask);
void TimerWorkListAddTask(WorkListEntry* pData, void* pEntry);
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
    pEntry->pOwner = pData;
    pEntry->pNext = g_WorkList;
    g_WorkList = pEntry;
    pEntry->ownerTaskId = pData->taskId;
    pEntry->clearsParentSprite = 0;
    pEntry->keptOnOwnerRemoval = 0;
    pEntry->isCounted = 0;
    pEntry->taskId = g_WorkListNextTaskId++;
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

void TimerWorkListAddTask(WorkListEntry* pData, void* pEntry) {
    WorkListEntry* pTask = pEntry;

    pTask->pOwner = pData;
    pTask->ownerTaskId = pData->taskId;
    pTask->clearsParentSprite = 0;
    pTask->keptOnOwnerRemoval = 0;
    pTask->isCounted = 0;
    pTask->onTriggerCallback = NULL;
    pTask->onFreeCallback = TimerWorkListRemoveTask;
    pTask->pNext = g_TimerWorkList;
    g_TimerWorkList = pTask;
    pTask->taskId = g_WorkListNextTaskId++;
    if (g_FlagTimerWorkListAdds != 0) {
        g_NumFlaggedTimerWorkListEntries++;
        pTask->isCounted = 1;
    } else {
        pTask->isCounted = 0;
    }
    g_NumTimerWorkListEntries++;
}
















WorkListEntry* TimerWorkListAllocateTask(void* pData, int dataSize) {
    WorkListEntry* pEntry;

    pEntry = HeapAlloc(dataSize + sizeof(WorkListEntry), g_TaskHeapAllocFlags);
    TimerWorkListAddTask(pData, pEntry);
    pEntry->onFreeCallback = TimerWorkListDeleteTask;
    pEntry->pData = NULL;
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

    if (pTargetEntry->isCounted) {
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
            pCurEntry->pOwner == pTargetEntry &&
            (pCurEntry->keptOnOwnerRemoval & 1) == 0 &&
            pCurEntry->ownerTaskId == pTargetEntry->taskId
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
            pCurEntry->pOwner == pTargetEntry &&
            (pCurEntry->keptOnOwnerRemoval & 1) == 0 &&
            (pCurEntry->ownerTaskId & 0x1FFFFFFF) == pTargetEntry->taskId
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

// Clear pLinkedSprite of the sprite each marked (clearsParentSprite) child entry holds
void TimerWorkListClearParentSprites(WorkListEntry* pTargetEntry) {
    WorkListEntry* pCurEntry;

    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (pCurEntry->pOwner == pTargetEntry) {
            if (pCurEntry->ownerTaskId == pTargetEntry->taskId && (pCurEntry->clearsParentSprite & 1)) {
                ((SpriteData*)pCurEntry->pData)->pLinkedSprite = NULL;
            }
        }
    }
}

// Find a timer entry started for pTargetEntry whose callback matches
WorkListEntry* TimerWorkListFindEntryForDataAndCallback(WorkListEntry* pTargetEntry, WorkListCallback_t pCallback) {
    WorkListEntry* pCurEntry;

    for (pCurEntry = g_TimerWorkList; pCurEntry != NULL; pCurEntry = pCurEntry->pNext) {
        if (
            pCurEntry->pOwner == pTargetEntry &&
            pCurEntry->ownerTaskId == pTargetEntry->taskId &&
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
        if (pCurEntry->pOwner == pTargetEntry && pCurEntry->ownerTaskId == pTargetEntry->taskId) {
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
    pEntry->pData = pEntry;
    pEntry[1].pData = pEntry; // pEntry[1] and not pWorkEntry, to keep pEntry in a register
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
        while (pCurSpriteData != NULL) {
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
            pCurSpriteData = pCurSpriteData->pBase->pNextSpriteData;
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

void SpriteBuildFrame(SpriteData* pSpriteData, u16 animFrame, void* pVramData);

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
            SpriteBuildFrame(pSpriteData, animFrame, pSpriteData->pVramData);
        }

        pSpriteData = pSpriteData->pBase->pNextSpriteData;
    }

    g_SpriteAnimFrameListHead = NULL;
}

