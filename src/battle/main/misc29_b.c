#include "common.h"
#include "field/actor.h"
#include "system/memory.h"
#include "psyq/libgpu.h"
#include "battle/sprite.h"
#include "battle/state.h"
#include "system/archive.h"
#include "psyq/libsn.h"

// The battle's display region; the second of the two frame buffers starts one height down.
#define BATTLE_DISP_WIDTH 320
#define BATTLE_DISP_HEIGHT 224

// The per-battle actor table is 11 slots; the first three are not part of the
// group BattleInitFrameRenderState counts.
#define BATTLE_FIRST_ACTOR_SLOT 3

// The fade this function starts is 40 frames long, and it then waits that many.
#define BATTLE_FADE_FRAME_COUNT 40


extern int ArchiveDataSync(void);
extern u8 D_800D2FDC;
extern u16 g_BattleStageFileIndex; // stage file index the next stage load uses; BattleLoadStageActor clears it
extern u8 g_BattleStageLoadQueued;  // set once the stage's archive reads are queued; BattleRequestStageLoad clears it
extern SpriteData *g_BattleActingSprite;
extern s32 g_NumFlaggedTimerWorkListEntries;
extern void *g_BattleActorArchiveBuffer;
extern void BattleRunFrame(void);
extern void SpritePlayAnimation(void *, s32);
extern void SpriteSetCallback(void *, void *);
extern void ArchiveStopTransfer(s32);

/* The work-list entry a task block starts with: how WorkListEntry of
   include/system/animation.h lays out, repeated here, that header holding tentative
   definitions of main-exe globals an overlay unit cannot include. */
typedef struct {
    /* 0x00 */ void *pData; // the block the entry is added for (WorkListsAddTasks passes it)
    /* 0x04 */ void *unk4;
    /* 0x08 */ void *onTriggerCallback;
    /* 0x0C */ void *onFreeCallback;
    /* 0x10 */ u32 taskId; // taken from work_list.c's counter on every add
    /* 0x14 */ u32 unk14;
    /* 0x18 */ void *pNext;
} BattleTimerEntry; // Size: 0x1C

/* The work buffer carved out at battle init: the timer and work list entries the
   task lists hang the block on (misc28's BattleCreateShatterTask removes both again),
   then the frame counter and effect records of misc28's BattleEffectTable. */
typedef struct {
    /* 0x00000 */ BattleTimerEntry timerEntry; // the entry TimerWorkListRemoveTask takes
    /* 0x0001C */ BattleTimerEntry workEntry;  // the entry WorkListRemoveTask takes
    /* 0x00038 */ s32 frameCount;              // zeroed by BattleInitScreenShatter, raised once per update pass
    /* 0x0003C */ u8 effectRecords[0x10F40];   // misc28's BattleEffect records, 0x7C bytes each
} BattleWorkBuffer; // Size: 0x10F7C

void BattleClearFlagD2FDC(void) {
    D_800D2FDC = 0;
}
void BattleLoadStageActorArchive(s32 stage);
s32 BattleStartStageActorAnimation(void);

// The three actor spawn positions the stage loader blits into the framebuffer; the
// same table the slot allocator hands out.
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} BattleActorSlotPos; // Size: 0x4

/* The actor stage archive as this unit reads it: the word at +4 is an offset from the
   buffer start to the file's chunk header, whose first u16 carries the stage variant
   in bits 12-13. */
typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ u32 chunkOffset;
} BattleActorArchiveFile;

extern BattleActorSlotPos g_BattleActorSlotTexturePos[3];
extern u16 g_BattleActorSlotUsedMask;
extern u8 g_BattleActorSlotMode;
extern u8 g_BattleActorArchiveLoading;
extern BattleActorArchiveFile *g_BattleStageActorArchive;
extern int *g_BattleStageStreamFile;
extern void BattleFreeModelPartySprites(s32 arg0);
extern int ArchiveReadFileToBuffer(s32 fileIndex, void *pBuffer, u32 arg2, u32 arg3);
extern int ArchiveDecodeAlignedSize(s32 fileIndex);
extern void BattleUnloadActorArchive(void);
extern int *ArchiveAllocStreamFile(int numEntries, int allocMode);
extern int func_80029EB0(int index, u32* pStreamFile, int channel, int unused, u16 arg4, u16 arg5, u16 arg6, u16 arg7, u16 arg8, u16 arg9);

void BattleLoadStageActorArchive(s32 stage) {
    RECT rect;
    BattleActorSlotPos *pSpawnPos;
    BattleActorArchiveFile *pFile;
    SpriteData *pSprite;
    void *pBuffer;
    s32 mode;
    s32 fileIndex;
    s32 streamIndex;

    if (stage == 0xE3) {
        pSpawnPos = g_BattleActorSlotTexturePos;
        rect.x = pSpawnPos[0].x;
        rect.y = pSpawnPos[0].y;
        rect.w = 0x40;
        rect.h = 0x100;
        MoveImage(&rect, 0x280, 0x100);
        rect.x = pSpawnPos[1].x;
        rect.y = pSpawnPos[1].y;
        rect.w = 0x40;
        rect.h = 0x100;
        MoveImage(&rect, 0x240, 0x100);
        rect.x = pSpawnPos[2].x;
        rect.y = pSpawnPos[2].y;
        rect.w = 0x40;
        rect.h = 0x100;
        MoveImage(&rect, 0x200, 0x100);
        DrawSync(0);
    }
    BattleUnloadActorArchive();
    ArchiveSetIndex(0xC, 2);
    g_BattleActorArchiveLoading = 1;
    D_800D2FDC = 1;
    fileIndex = stage * 2 + 0x22;
    streamIndex = stage * 2 + 0x23;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(fileIndex), 0);
    g_BattleStageActorArchive = pBuffer;
    ArchiveReadFileToBuffer(fileIndex, pBuffer, 0, 0x80);
    BattleWaitArchiveSync();
    pFile = g_BattleStageActorArchive;
    mode = (*(u16 *)(pFile->chunkOffset + (s32)pFile) >> 12) & 3;
    if (mode != 0) {
        pSprite = g_BattleActingSprite;
        g_BattleActorSlotMode = mode;
        BattleFocusCameraOnSlots(0);
        if (mode == 1) {
            BattleFreeModelPartySprites(-1);
            g_BattleActorSlotUsedMask = 0;
        } else {
            g_BattleActorSlotUsedMask &= ~(1 << SPRITE_SLOT(pSprite));
            BattleFreeModelPartySprites(SPRITE_SLOT(pSprite));
        }
    }
    g_BattleStageStreamFile = ArchiveAllocStreamFile(8, 0);
    if (ArchiveDecodeAlignedSize(streamIndex) >= 0x11) {
        func_80029EB0(streamIndex, g_BattleStageStreamFile, 0, 0, 0, 0, 0, 0, 0, 0);
    }
    BattleWaitArchiveSync();
    DrawSync(0);
    g_BattleActorArchiveBuffer = g_BattleStageActorArchive;
    HeapFree(g_BattleStageStreamFile);
}

extern u8 g_BattleAnimScriptHalted;
extern s16 g_BattleActorAnimationIndex;
extern u8 g_BattleAudioFadeStarted;
extern s32 *g_BattleAudioManager;
extern void SoundSetAudioManagerVolumeWithFade(s32 *pManager, s32 arg1, s32 arg2);
extern SpriteAnimPackage g_SpriteAnimPackageDirs6;
extern u32 BattleLoadArchiveChunks(void *pBuffer);
extern s32 SpriteAnimPackageTestFlag8000(void *pFrames);
extern void SpriteSetupAnimPackage(SpriteAnimPackage *pAnimPackage, void *pAnimPackageFile, SVEC2 tex, SVEC2 clut,
                                   u32 field_0x3C_1);
extern void SpriteSetSpecialAnimFile(void *pSprite, void *pAnimFile);
extern SpriteData *func_80023B84(SpriteData *pSprite, u8 *pAnimation, SpriteAnimPackage *pPackage);
extern void BattleReloadStageFile(void);
extern void TimerWorkListAddTask(void *pData, BattleTimerEntry *pEntry);
extern void TimerWorkListRemoveTask(BattleTimerEntry *pEntry);
extern u8 g_BattleSedsLoaded;

// Swaps the stage's actor animation in: rebuilds the shared animation package from the
// archive BattleLoadStageActorArchive just loaded, then either starts the animation the current
// actor's package selects (variant 0) or attaches the special animation file (1), and
// hands the same frame environment to the outgoing sprite.
s32 BattleStartStageActorAnimation(void) {
    SVEC2 tex;
    SVEC2 clut;
    BattleTimerEntry timerEntry;
    SpriteAnimPackage packageCopy;
    SpriteAnimPackage *pPackage;
    SpriteData *pSprite;
    SpriteData *pOldSprite;
    u16 *pAnims;
    u32 pSedsFile;
    s32 offset;
    s32 result;

    pPackage = &g_SpriteAnimPackageDirs6;
    pOldSprite = g_BattleActingSprite;
    TimerWorkListAddTask(NULL, &timerEntry);
    timerEntry.onTriggerCallback = NULL;
    BattleWaitArchiveSync();
    tex.x = 0x380;
    tex.y = 0x100;
    clut.x = 0;
    clut.y = 0x1F4;
    g_BattleAnimScriptHalted = 0;
    SpriteSetupAnimPackage(pPackage, g_BattleStageActorArchive, tex, clut, 0);
    BattleReloadStageFile();
    result = 0;
    if (SpriteAnimPackageTestFlag8000(pPackage->pFrames) != 0) {
        packageCopy = *(SpriteAnimPackage *)g_BattleActingSprite->pVramData;
        pAnims = pPackage->pAnimations;
        offset = pAnims[g_BattleActorAnimationIndex + 1];
        pSprite = func_80023B84(g_BattleActingSprite, (u8 *)(offset + (s32)pAnims), pPackage);
    } else {
        result = 1;
        pSprite = g_BattleActingSprite;
        SpriteSetSpecialAnimFile(pSprite, g_BattleStageActorArchive);
        SpritePlayAnimation(pSprite, -1);
    }
    pSedsFile = BattleLoadArchiveChunks(g_BattleStageActorArchive);
    pSprite->field_0x50 = pSedsFile;
    pOldSprite->field_0x50 = pSedsFile;
    g_BattleSedsLoaded = 1;
    g_BattleAudioFadeStarted = 1;
    SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0x60, 0x78);
    TimerWorkListRemoveTask(&timerEntry);
    return result;
}
void BattleSetActingSprite(void *pSprite) {
    g_BattleActingSprite = pSprite;
}
void BattleRequestStageLoad(s16 stage) {
    g_BattleStageFileIndex = stage;
    g_BattleStageLoadQueued = 0;
}

void BattleLoadStageActor(s32 stage) {
    BattleLoadStageActorArchive(stage);
    BattleStartStageActorAnimation();
    g_BattleStageLoadQueued = 1;
}
/* The streamed stage data behind g_BattleStageData: the two origins BattleInitStageDisplay
   publishes as the anim group and slot vector state. */
typedef struct {
    /* 0x000 */ u8 unk0[0x47C];
    /* 0x47C */ SVEC cameraTarget;
    /* 0x482 */ SVEC cameraEye;
} BattleStageData; // Size: 0x488

extern void BattleRunScreenShatterTransition(void);
extern void SoundLoadAndPlaySedsBank(void);
extern void func_801E8588(void);
extern void func_801E91E8(void);
extern void func_801E9594(void);
extern void func_801E893C(void);
extern void BattleInitActorSystem(void);
extern u8 func_801E7210(void *pData, void *pFileBuffer, void *pStreamBuffer, void *pTileSource,
                        void *pTileSourceTail, void *pColorSources);
extern void BattleSetClearColorPointers(void *pColorSources, void *pDestination);
extern u8 g_BattleStageIndex;
extern s32 g_SystemStreamedFileData;
extern void *D_80059520;
extern void *g_SystemStreamedFileBuffer;
extern u8 D_800CCB94[];
extern u8 g_BattleDrawEnvColor[];

void BattleLoadStage(s32 stage) {
    u8 *pBase;
    u8 colorFlag;

    g_BattleStageIndex = stage;
    BattleInitDispEnvAndDrawEnv();
    SoundLoadAndPlaySedsBank();
    switch (stage) {
    case 0:
        BattleRunScreenShatterTransition();
        break;
    case 1:
        ArchiveCdDataSync(0);
        func_801E8588();
        break;
    case 2:
        ArchiveCdDataSync(0);
        func_801E91E8();
        break;
    case 3:
        ArchiveCdDataSync(0);
        func_801E9594();
        break;
    case 4:
        ArchiveCdDataSync(0);
        func_801E893C();
        break;
    case 5:
        BattleRunScreenShatterTransition();
        break;
    default:
        BattleRunScreenShatterTransition();
        break;
    }
    ArchiveCdDataSync(0);
    BattleInitActorSystem();
    colorFlag = func_801E7210(&g_SystemStreamedFileData, D_80059520, g_SystemStreamedFileBuffer, D_800CCB94,
                              D_800CCB94 + 0x20, g_BattleDrawEnvColor);
    g_BattleStateWork.buffers[0].drawEnv.isbg = colorFlag;
    BattleSetClearColorPointers(g_BattleDrawEnvColor, &g_BattleStateWork.buffers[1].drawEnv.r0);
}


/* The stage origins BattleInitStageDisplay publishes: g_BattleCameraEye is the origin
   pair 8 bytes behind g_BattleCameraLookAt, so both globals are two of these. */
typedef struct {
    /* 0x0 */ SVEC vec;
    /* 0x6 */ u16 unk6;
} BattleStageOrigin; // Size: 0x8

extern BattleStageData *g_BattleStageData;
extern BattleStageOrigin g_BattleCameraWantedEye[2];
extern BattleStageOrigin g_BattleCameraEye[2];
extern SVEC g_BattleCameraLookAt;
extern s32 g_GameWdsEntrySlot3;
extern void func_801E62E0(s32 arg0);
extern void BattleInitFrameRenderState(void);
extern void BattleInitStateWorkBuffers(void);

void BattleInitStageDisplay(s32 stage) {
    BattleInitFrameRenderState();
    BattleInitStateWorkBuffers();
    func_801E62E0(stage);
    SoundFreeWdsEntry((void *)g_GameWdsEntrySlot3);

    SpriteSetSVec(&g_BattleCameraWantedEye[0].vec, g_BattleStageData->cameraEye.x, g_BattleStageData->cameraEye.y,
                  g_BattleStageData->cameraEye.z);
    SpriteSetSVec(&g_BattleCameraEye[0].vec, g_BattleStageData->cameraEye.x, g_BattleStageData->cameraEye.y,
                  g_BattleStageData->cameraEye.z);
    SpriteSetSVec(&g_BattleCameraWantedEye[1].vec, g_BattleStageData->cameraTarget.x, g_BattleStageData->cameraTarget.y,
                  g_BattleStageData->cameraTarget.z);
    SpriteSetSVec(&g_BattleCameraLookAt, g_BattleStageData->cameraTarget.x, g_BattleStageData->cameraTarget.y,
                  g_BattleStageData->cameraTarget.z);
    SetDispMask(1);
}

/* One of the battle's two frame environments: the DRAWENV a frame draws with,
   that frame's DISPENV 0x5C bytes later, then the frame's ordering table (the 0x1000
   tags BattleInitFrameRenderState clears with ClearOTagR at DRAWENV + 0x70). */

// The pBase assignment must stay after the SetGeomOffset call: that is what puts
// the three prologue saves in retail's order.
void BattleInitDispEnvAndDrawEnv(void) {
    u8 *pBase;
    BattleStateWork *pEnv;

    SetGeomOffset(0xA0, 0xA4);
    pBase = (u8 *)&g_BattleStateWork.buffers[0].dispEnv;
    SetDefDispEnv((DISPENV *)pBase, 0, BATTLE_DISP_HEIGHT, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);
    SetDefDispEnv((DISPENV *)(pBase + 0x4070), 0, 0, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);
    SetDefDrawEnv((DRAWENV *)(pBase - 0x5C), 0, 0, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);
    SetDefDrawEnv((DRAWENV *)(pBase + 0x4014), 0, BATTLE_DISP_HEIGHT, BATTLE_DISP_WIDTH, BATTLE_DISP_HEIGHT);

    pEnv = (BattleStateWork *)(pBase - 0xBCC);
    pEnv->buffers[1].dispEnv.screen.y = 10;
    pEnv->buffers[0].dispEnv.screen.y = 10;
    pEnv->buffers[1].dispEnv.screen.w = 256;
    pEnv->buffers[0].dispEnv.screen.w = 256;
    pEnv->buffers[1].dispEnv.screen.x = 0;
    pEnv->buffers[0].dispEnv.screen.x = 0;
    pEnv->buffers[1].dispEnv.screen.h = 216;
    pEnv->buffers[0].dispEnv.screen.h = 216;
}
void BattleWaitArchiveSync(void) {
    while (ArchiveDataSync() != 0) {
        BattleRunFrame();
    }
}

/* Archive entry table at g_BattleSoundEffectArchiveEntries: the archive file index to load at +0 (it is what
   ArchiveDecodeAlignedSize and ArchiveStartStreamQueue take) and the base sound id at +2. */
typedef struct {
    /* 0x0 */ u16 fileIndex;
    /* 0x2 */ s16 soundId;
} BattleArchiveEntry; // Size: 0x4

/* Archive read request filled in on the stack and handed to ArchiveStartStreamQueue: the archive
   file index to load and the buffer it is decoded into, twice, then the third entry
   zeroed because ArchiveStartStreamQueue walks 8-byte entries until one's fileIndex is 0. */
typedef struct {
    /* 0x0  */ u16 fileIndex1;
    /* 0x2  */ u16 pad2;
    /* 0x4  */ void *pBuffer1;
    /* 0x8  */ u16 fileIndex2;
    /* 0xA  */ u16 padA;
    /* 0xC  */ void *pBuffer2;
    /* 0x10 */ u16 fileIndex3; // zero: ends the entry list ArchiveStartStreamQueue walks
    /* 0x12 */ u16 pad12;
    /* 0x14 */ s32 buffer3;
    /* 0x18 */ u16 unk18;
    /* 0x1A */ u16 pad1A;
    /* 0x1C */ s32 unk1C;
} BattleArchiveRequest; // Size: 0x20

extern BattleArchiveEntry g_BattleSoundEffectArchiveEntries[];
extern void BattleFreeWdsEntry(void);
extern void ArchiveStartStreamQueue(void *pRequest, s32 arg1, s32 arg2);
extern void SoundAddSedsEntry(void *pEntry);
extern void *SoundLoadWdsFile(void *pBuffer, s32 arg1);
extern void SoundFreeWdsEntry(void *pWds);
extern void SoundRemoveSedsEntry(void *pBuffer);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);
extern s32 SoundGetActiveElementMask(s32 arg0);
extern s16 SoundGetPendingSpuCommandType(s32 arg0);

void BattleLoadSoundEffectFilesAndPlay(s32 entryIndex, s32 variant) {
    BattleArchiveRequest request;
    BattleArchiveEntry *pEntry;
    BattleArchiveEntry *pTable;
    void *pBuffer1;
    void *pBuffer2;
    void *pWds;
    s32 fileIndex;
    s32 id;

    BattleFreeWdsEntry();
    BattleWaitArchiveSync();
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_SOUND, 1);

    // the table needs its own pointer local; spelling every site as g_BattleSoundEffectArchiveEntries[i] moves a register.
    pTable = g_BattleSoundEffectArchiveEntries;
    pEntry = &pTable[entryIndex];
    request.fileIndex1 = pEntry->fileIndex;
    pBuffer1 = HeapAlloc(ArchiveDecodeAlignedSize(request.fileIndex1), 0);
    request.pBuffer1 = pBuffer1;
    if (entryIndex == 8) {
        request.fileIndex2 = pTable[8].fileIndex + 1;
    } else {
        fileIndex = pEntry->fileIndex + 1;
        request.fileIndex2 = fileIndex + variant;
    }
    pBuffer2 = HeapAlloc(ArchiveDecodeAlignedSize(request.fileIndex2), 0);
    request.pBuffer2 = pBuffer2;
    request.buffer3 = 0;
    request.fileIndex3 = 0;
    ArchiveStartStreamQueue(&request, 0, 0);

    BattleWaitArchiveSync();
    SoundAddSedsEntry(pBuffer1);
    pWds = SoundLoadWdsFile(pBuffer2, 0);
    while (SoundGetPendingSpuCommandType(0) != 0) {
        BattleRunFrame();
    }
    id = g_BattleSoundEffectArchiveEntries[entryIndex].soundId + variant + (*(u16 *)((u8 *)pBuffer1 + 0x14) << 16);
    SoundPlaySoundEffectOnFreePair(id);
    while (SoundGetActiveElementMask(id) != 0) {
        BattleRunFrame();
    }
    SoundRemoveSedsEntry(pBuffer1);
    SoundFreeWdsEntry(pWds);
    HeapFree(pBuffer2);
    HeapFree(pBuffer1);
}

extern void BattleReleaseActorSlot(s32 index);
extern void GfxFreeWorkBuffers(void);
extern void WorkListsFreeAllEntries(void);
extern void BattleFreeAllActors(void);
extern void BattleFreeSceneResources(void);
extern void *g_BattleSoundBankMain;
extern void *g_BattleSceneResources;
extern u8 g_IsBattle;
extern void BattleStartScreenFade(s32 frames, s32 abr, u8 r, u8 g, u8 b);
extern void BattleFreeActor(s32 arg0);
extern void *BattleFindAnimationTask(SpriteData *pSprite, s32 arg1, s32 mode);
extern void *D_800D39C8;

void BattleRunExitSequence(s32 mode) {
    SpriteData *pFadeSprite;
    SpriteData *pSprite;
    void *pBuffer;
    s32 i;
    s32 j;

    switch (mode) {
    case 1:
        break;
    case 0:
        BattleFocusCameraOnSlots(-1);
        for (j = 0; j != 3; j++) {
            pSprite = g_BattleStateWork.slotSprites[j];
            if (pSprite != NULL && (s8)pSprite->flags_0xAC.bytes[3] != 0x15) {
                BattleFindAnimationTask(pSprite, 0, 2);
                SpritePlayAnimation(pSprite, 0x18);
            }
        }
        break;
    case 2:
        BattleFocusCameraOnSlots(0);
        BattleStartScreenFade(BATTLE_FADE_FRAME_COUNT, 2, 0xFF, 0xFF, 0xFF);
        for (i = 0; i != 3; i++) {
            pFadeSprite = g_BattleStateWork.slotSprites[i];
            if (pFadeSprite != NULL && (s8)pFadeSprite->flags_0xAC.bytes[3] != 0x15) {
                SpritePlayAnimation(pFadeSprite, 5);
            }
        }
        for (i = BATTLE_FADE_FRAME_COUNT; i > 0; i--) {
            BattleRunFrame();
        }
        break;
    }
    for (i = BATTLE_FIRST_ACTOR_SLOT; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        BattleFreeActor(i);
        BattleReleaseActorSlot(i);
    }
    BattleFreeWdsEntry();
    BattleWaitArchiveSync();
    ArchiveSetIndex(0x2C, 0);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(5), 1);
    ArchiveReadFileToBuffer(5, pBuffer, 0, 0x80);
    BattleWaitArchiveSync();
    g_GameWdsEntrySlot3 = SoundLoadWdsFile(pBuffer, 0);
    while (SoundGetPendingSpuCommandType(0) != 0) {
        BattleRunFrame();
    }
    HeapFree(pBuffer);
    HeapFree(D_800D39C8);
    g_BattleStateWork.unk8DA8 = 0;
}


void BattleFreeBattleResources(void) {
    s32 i;

    if (g_BattleStateWork.bufferIndex == 0) {
        BattleRunFrame();
    }
    DrawSync(0);
    for (i = 0; i != 0xB; i++) {
        BattleReleaseActorSlot(i);
    }
    GfxFreeWorkBuffers();
    WorkListsFreeAllEntries();
    SoundRemoveSedsEntry(g_BattleSoundBankMain);
    HeapFree(g_BattleSoundBankMain);
    g_IsBattle = 0;
    DrawSync(0);
    BattleFreeAllActors();
    BattleFreeSceneResources();
    HeapFree(g_BattleSceneResources);
}

/* Battle state pointed to by g_BattleState; the fields its state machine and this unit
   read (the whole layout is misc33's BattleMisc33State). */
typedef struct {
    /* 0x00 */ u8 unk0[0x4];
    /* 0x04 */ SpriteData *pSprite;
    /* 0x08 */ void (*pUpdate)(); // the state machine's body; the frame loop calls through it
    /* 0x0C */ u8 unkC[0x10];
    /* 0x1C */ s32 stateStep; // the step BattlePostStateStep copies into pendingStep
    /* 0x20 */ s32 initialActorIndex; // the actor index the init hands to BattleSetCurrentActorSprite
    /* 0x24 */ s32 actorIndex;
    /* 0x28 */ u32 partKey; // the actor's slot key: SPRITE_SLOT of the sprite
    /* 0x2C */ s32 pathIndex; // cursor into the target-position path at g_BattleStateWork + 0xA3C
    /* 0x30 */ s32 unk30;
    /* 0x34 */ s32 timer; // what is left of the current step's wait
    /* 0x38 */ u8 unk38[0x8];
    /* 0x40 */ void *savedActorSlot; // an index, not a pointer: BattleTearDownState passes it to BattleLoadActorSlotAnimation
} BattleUnitState; // Size: 0x44

extern BattleUnitState *g_BattleState;
extern void BattleActorUpdateGroundHeightAndTriangle(SpriteData *pSprite);

extern u8 g_IsBattle;
extern u8 g_FlagTimerWorkListAdds;
extern s32 g_GfxWorkListCapacity;
extern s32 g_ModelRenderTestFlags;
extern void BattleResetStateGlobals(void);
extern void BattleResetNumberSpriteTaskGlobals(void);
extern void WorkListsReset(void);
extern void BattleResetCameraState(void);
extern void GfxAllocateWorkBuffers(s32 workBufferSize, s32 allocFlag);
extern void BattleClearHighlightedSlotMask(void);
extern void BattleEmptyHook(void);

void BattleInitStateWorkBuffers(void) {
    g_IsBattle = 1;
    g_NumFlaggedTimerWorkListEntries = 0;
    g_FlagTimerWorkListAdds = 0;
    g_GfxWorkListCapacity = 0x2000;
    BattleResetStateGlobals();
    BattleResetNumberSpriteTaskGlobals();
    WorkListsReset();
    BattleResetCameraState();
    GfxAllocateWorkBuffers(0x5000, 0);
    BattleClearHighlightedSlotMask();
    BattleClearFlagD2FDC();
    BattleEmptyHook();
    g_ModelRenderTestFlags = 0;
}

extern s32 g_BattleNonPartyGearCount;
extern s32 g_AnimScriptExtraTicks;
extern s32 g_GfxOTDepthShift;

void BattleInitFrameRenderState(void) {
    BattleStateWork *pWork;
    BattleFrameBuffer *pFrame;
    BattleFrameBuffer *pOldOT;
    s32 extraTicks;
    s32 i = BATTLE_FIRST_ACTOR_SLOT;

    g_BattleNonPartyGearCount = 0;
    for (; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        if (g_BattleStateWork.slots[i].actorId < 0x11 && g_BattleStateWork.slots[i].isGear != 0) {
            g_BattleNonPartyGearCount++;
        }
    }
    g_AnimScriptExtraTicks = g_BattleNonPartyGearCount / 2 - 1;
    if (g_AnimScriptExtraTicks < 0) {
        g_AnimScriptExtraTicks = 0;
    }
    pWork = &g_BattleStateWork;
    extraTicks = g_AnimScriptExtraTicks;
    g_AnimScriptExtraTicks = 0;
    pFrame = &pWork->buffers[0];
    pOldOT = pWork->pBuffer;
    g_GfxOTDepthShift = 2;
    pWork->waitFrames = extraTicks;
    if (pOldOT == pFrame) {
        pFrame = &pWork->buffers[1];
    }
    pWork->pBuffer = pFrame;
    pWork->pOt = pFrame->ot;
    ClearOTagR(pWork->pOt, BATTLE_OT_TAG_COUNT);
    pWork->bufferIndex = 1;
    pWork->buffers[1].drawEnv.isbg = pWork->buffers[0].drawEnv.isbg;
    pWork->buffers[1].drawEnv.r0 = pWork->buffers[0].drawEnv.r0;
    pWork->buffers[1].drawEnv.g0 = pWork->buffers[0].drawEnv.g0;
    pWork->buffers[1].drawEnv.b0 = pWork->buffers[0].drawEnv.b0;
    pWork->pBuffer = &pWork->buffers[1];
    pWork->unk8DA8 = 0;
}

void BattleEmptyHook(void) {
}

extern u8 g_BattleSoundArchiveLoaded;
extern u8 g_BattleActorArchiveReady; // the stage actor archive's stream file is loaded
extern void *g_BattleWdsEntry;
extern u32 g_BattleActorArchivePartKey;
extern u16 g_BattleActorSlotDoneMask; // one bit per actor slot, cleared for the slot the init claims
extern s32 g_BattleCommandRowIndex;
extern void BattleLoadSoundWdsFile(void);
extern void BattleSetStateStep(s32 arg0);
extern void BattlePostStateStep(void);
extern void BattleSetActorTargetFromPathPosition(SpriteData *pSprite);
extern void BattleLoadActorArchiveFile(SpriteData *pSprite);
extern void BattleCollectRowActorsAndLinkTarget(SpriteData *pSprite);
extern BattleUnitState *BattleCreateState(void);
extern SpriteData *BattleSetCurrentActorSprite(s32 actorIndex);

void BattleStartActorAction(s32 startIdle, s32 slot, s32 slotMask, s32 returnSlot) {
    BattleUnitState *pState;
    SpriteData *pSprite;
    void *pBuffer;
    s32 step;

    BattleSetPendingCameraMode(0);
    if (g_BattleState != NULL) {
        while (1) {
            pollhost();
        }
    }
    BattleRunFrame();
    BattleRunFrame();
    g_BattleAnimScriptHalted = 0;
    g_BattleActorSlotDoneMask &= ~(1 << slot);
    pState = BattleCreateState();
    g_BattleState = pState;
    pState->savedActorSlot = returnSlot;
    pState->initialActorIndex = slot;
    BattleCollectRowActorsAndLinkTarget(BattleSetCurrentActorSprite(slot));
    g_BattleActorAnimationIndex = 0;
    pSprite = g_BattleState->pSprite;
    if (g_BattleStateWork.slots[slot].isGear == 0) {
        BattleFreeWdsEntry();
        g_BattleSoundArchiveLoaded = 0;
        BattleSetCameraPitch(0xC0);
        if (SpriteAnimPackageTestFlag8000(((SpriteAnimPackage *)pSprite->pVramData)->pFrames) == 0) {
            g_BattleActorArchiveReady = 0;
            if (g_BattleActorArchiveBuffer != NULL) {
                if (SPRITE_SLOT(pSprite) == g_BattleActorArchivePartKey) {
                    goto done;
                }
            }
            BattleLoadActorArchiveFile(pSprite);
        } else {
            if (g_BattleActorArchiveReady == 0) {
                BattleWaitArchiveSync();
                ArchiveSetIndex(0x2C, 0);
                pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(7), 0);
                ArchiveReadFileToBuffer(7, pBuffer, 0, 0x80);
                BattleWaitArchiveSync();
                BattleFreeWdsEntry();
                g_BattleWdsEntry = SoundLoadWdsFile(pBuffer, 0);
                while (SoundGetPendingSpuCommandType(0) != 0) {
                    BattleRunFrame();
                }
                HeapFree(pBuffer);
            }
            g_BattleActorArchiveReady = 1;
        }
    } else {
        BattleFreeActorArchiveAndSoundSeds();
        BattleLoadSoundWdsFile();
        BattleSetStateStep(8);
        BattleQueueActorCommandOnTempStack(slot, slotMask, 0x1A);
        BattleSetCameraPitch(0xC0);
    }
done:
    if (startIdle == 0) {
        if (g_BattleStateWork.slots[slot].isGear != 0) {
            BattleQueueActorCommandOnTempStack(slot, g_BattleStateWork.commands[g_BattleCommandRowIndex].slotMask, 2);
        } else {
            SpriteSetCallback(pSprite, BattlePostStateStep);
            BattleSetActorTargetFromPathPosition(pSprite);
        }
    } else {
        step = 4;
        if (g_BattleStateWork.slots[slot].isGear != 0) {
            step = 9;
        }
        BattleSetStateStep(step);
    }
}
void BattleFreeActorArchiveAndSoundSeds(void) {
    BattleWaitArchiveSync();
    BattleLoadPendingImage();
    while (g_NumFlaggedTimerWorkListEntries != BattleIsNumberSpriteTaskActive()) {
        BattleRunFrame();
    }
    BattleFreeSoundSeds();
    if (g_BattleActorArchiveBuffer != NULL) {
        HeapFree(g_BattleActorArchiveBuffer);
        g_BattleActorArchiveBuffer = NULL;
    }
}

void BattleUnloadActorArchive(void) {
    ArchiveStopTransfer(0);
    BattleFreeActorArchiveAndSoundSeds();
}

extern void BattleDestroyState(void);
extern void BattleQueueActorCommandOnTempStack(s32 slot, s32 mask, s32 command);

void BattleCancelActorAction(void) {
    BattleStateWork *pWork;
    SpriteData *pSprite;
    s32 index;

    if (g_BattleState == NULL) {
        return;
    }
    BattleSetCurrentActorSprite(g_BattleState->initialActorIndex);
    pWork = &g_BattleStateWork;
    pSprite = g_BattleState->pSprite;
    index = SPRITE_SLOT(pSprite);
    if (pWork->slots[index].isGear != 0) {
        BattleQueueActorCommandOnTempStack(index, 0, 0x1F);
    } else {
        pSprite->position.x = pWork->slots[g_BattleState->actorIndex].x << 16;
        pSprite->position.z = pWork->slots[g_BattleState->actorIndex].z << 16;
        BattleActorUpdateGroundHeightAndTriangle(pSprite);
        pSprite->position.y = pSprite->groundY << 16;
        SpritePlayAnimation(pSprite, (s8)pSprite->flags_0xB0.bytes[0]);
        SpriteSetCallback(pSprite, NULL);
    }
    BattleDestroyState();
}


extern u8 g_BattleCameraIgnoresGearHeight;
extern void BattleFinishCommandAndFreeMenuAssets(void);
extern s32 BattlePlayNewDeathAnimations(void);
extern void BattleWaitForActorAnimations(void);
extern void BattleSetPendingCameraMode(s32 value);
extern void BattleFreeNumberSpriteTaskIfActive(void);
extern void BattleReloadGearActorSlots(void);
extern void BattleSetCameraPitch(s16 value);
extern void BattleLoadActorSlotAnimation(s32 index);

void BattleTearDownState(void) {
    SpriteData *pSprite;
    SpriteData *pOwnedSprite;
    s32 slot;
    s32 i;

    // retail loads the sprite before testing the pointer, which is what keeps
    // g_BattleState's address in $s1 across the calls below.
    pSprite = g_BattleState->pSprite;
    if (g_BattleState == NULL) {
        return;
    }
    g_BattleAnimScriptHalted = 0;
    g_BattleActorAnimationIndex = 0;
    g_BattleActorArchiveReady = 0;
    BattleFinishCommandAndFreeMenuAssets();
    DrawSync(0);
    slot = g_BattleState->savedActorSlot;
    SpriteSetCallback(pSprite, NULL);
    BattlePlayNewDeathAnimations();
    while (g_NumFlaggedTimerWorkListEntries != BattleIsNumberSpriteTaskActive()) {
        BattleRunFrame();
    }
    BattleWaitForActorAnimations();
    BattleUnloadActorArchive();
    BattleSetPendingCameraMode(1);
    BattleFreeNumberSpriteTaskIfActive();
    BattleLoadPendingImage();
    BattleReloadGearActorSlots();
    g_BattleCameraIgnoresGearHeight = 0;
    BattleSetCameraPitch(0xC0);
    BattleDestroyState();
    BattleLoadActorSlotAnimation(slot);
    if (g_BattleAudioFadeStarted != 0) {
        SoundSetAudioManagerVolumeWithFade(g_BattleAudioManager, 0x7F, 0x50);
    }
    g_BattleAudioFadeStarted = 0;
    for (i = 0; i != BATTLE_ACTOR_SLOT_COUNT; i++) {
        pOwnedSprite = g_BattleStateWork.slotSprites[i];
        if (pOwnedSprite != NULL) {
            pOwnedSprite->flags_0xAC.flags &= ~0x40;
        }
    }
}

void BattleSpritePlayStoredAnimation(SpriteData *pSprite) {
    SpritePlayAnimation(pSprite, (s8)pSprite->flags_0xB0.bytes[0]);
    SpriteSetCallback(pSprite, NULL);
}
