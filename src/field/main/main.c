#include "common.h"
#include "field/actor.h"
#include "field/main.h"
#include "psyq/libgpu.h"
#include "psyq/libetc.h"
#include "system/archive.h"
#include "system/memory.h"
#include "system/controller.h"
#include "field/effects.h"
#include "field/particles.h"
#include "field/script_vm.h"
#include "main/game.h"
#include "psyq/libsn.h"

extern int g_FrameDeltaTime;

extern void ArchiveCdDataSync(int mode);
extern s32 g_FieldWdsBankReloadPending;
extern s32 g_PlayerActorIndex;
extern s16 g_Unknown_800B2344;


extern s32 g_GameSceneMapNum;
extern int ArchiveLoadStagedFileIfChanged(int fileIndex, s32 arg1);
void FieldInitializeControllersAndMouse(void);
void func_80077884(void);
void func_80077AB4(void);

void FieldInitializeControllers(void) {
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldInitializeControllersAndMouse();
}

void FieldRenderSync(void) {
    DrawSync(0);
    Vsync(0);
}

extern s32 g_GameUITextureFileStaged;
extern void* g_GameUITextureFileBuffer;
extern s16 D_800C2690;
extern s16 D_800C2692;
extern s16 D_800C38FC;
extern s16 D_800C38FE;
extern RECT D_800B004C;
extern u_long D_800AFC08[];

extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void ResolveArchiveEntryPointers(u32* header);
extern void FieldLoadTIMWithClut(u_long* pTimData, short x, short y, short clutX, short clutY,
                                 short clutWidth, short clutHeight);

// Six values per texture: x, y, clutX, clutY, clutWidth, clutHeight
extern s16 D_800ADC44[];
// The array view keeps the rect's address in a register, as the calls want it
extern RECT D_800B004CView[] __asm__("D_800B004C");

// Uploads the eight UI textures and their CLUTs, then keeps a copy of CLUT row 0xFB
void FieldLoadUITextures(void) {
    u_long** pHeader;
    int i;

    if (g_GameUITextureFileStaged == 0) {
        g_GameUITextureFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(0xA7), 1);
        HeapPinBlock(g_GameUITextureFileBuffer);
        ArchiveReadFileToBuffer(0xA7, g_GameUITextureFileBuffer, 0, 0x80);
        ArchiveCdDataSync(0);
    }
    HeapUnpinBlock(g_GameUITextureFileBuffer);
    g_GameUITextureFileStaged = 0;
    D_800C2692 = 0;
    D_800C2690 = 0;
    D_800C38FE = 0;
    D_800C38FC = 0;
    ResolveArchiveEntryPointers(g_GameUITextureFileBuffer);
    pHeader = (u_long**)g_GameUITextureFileBuffer;
    for (i = 0; i < 8; i++) {
        FieldLoadTIMWithClut(*++pHeader, D_800ADC44[i * 6], D_800ADC44[i * 6 + 1], D_800ADC44[i * 6 + 2],
                             D_800ADC44[i * 6 + 3], D_800ADC44[i * 6 + 4], D_800ADC44[i * 6 + 5]);
        DrawSync(0);
    }
    D_800B004CView->x = 0;
    D_800B004C.y = 0xFB;
    D_800B004C.w = 0x10;
    D_800B004C.h = 1;
    StoreImage(D_800B004CView, D_800AFC08);
    DrawSync(0);
    HeapFree(g_GameUITextureFileBuffer);
}















void FieldWaitForSceneMapFileLoad(void) {
    ArchiveCdDataSync(0);
    while (ArchiveLoadStagedFileIfChanged((g_GameSceneMapNum & 0xFFF) * 2, 0) != 0) {
    }
}

void FieldUpdateDeltaTime(void) {
    g_FrameDeltaTime = Vsync(1);
}

void FieldSetMatrix(s16* pOut, int x0, int x1, int x2, int x3, int x4, int x5, int x6, int x7, int x8) {
    pOut[0] = x0;
    pOut[1] = x1;
    pOut[2] = x2;
    pOut[3] = x3;
    pOut[4] = x4;
    pOut[5] = x5;
    pOut[6] = x6;
    pOut[7] = x7;
    pOut[8] = x8;
}

extern s32 g_FieldActorModelSlotDataBuffers[];
extern s32 g_FieldActorModelSlotSpriteBuffers[];
// The model slot table at g_FieldActorModelSlotArchiveBase: each slot's archive
// entry, followed by the slot count (g_FieldActorModelSlotCount)
typedef struct {
    /* 0x000 */ s16 entries[0x44];
    /* 0x088 */ s32 count;
} FieldModelSlotList;

extern FieldModelSlotList g_FieldModelSlotList __asm__("g_FieldActorModelSlotArchiveBase");

extern StreamDataQueueEntry D_800B2394[];
extern void* g_FieldArchiveQueueBuffer;
extern s32 g_FieldStreamDataSize;
extern s32 g_FieldSuppressStateChange;
extern void FieldWaitForArchiveSync(void);
extern void FieldMoveStoredImageToHeap(int nHeapType);
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, int arg1, int arg2);

// Starts the stream that reloads every model slot and the gear overlay
void func_80077884(void) {
    int i;
    int nStreamSize;
    void* pBuffer;

    if (g_FieldModelSlotList.count == 0) {
        return;
    }

    FieldWaitForArchiveSync();
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldMoveStoredImageToHeap(0);

    nStreamSize = g_FieldStreamDataSize;
    if (g_FieldSuppressStateChange == 0) {
        g_FieldArchiveQueueBuffer = HeapAlloc((nStreamSize & 0xFFFFFF) + 0xFFE23FF8, 1);
    } else {
        g_FieldArchiveQueueBuffer = HeapAlloc(ArchiveDecodeAlignedSize(0x6B9), 1);
    }
    FieldMoveStoredImageToHeap(1);

    for (i = 0; i < g_FieldModelSlotList.count; i++) {
        D_800B2394[i * 2 + 1].archiveIndex = g_FieldModelSlotList.entries[i] + 0x6BB;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldModelSlotList.entries[i] + 0x6BB), 1);
        g_FieldActorModelSlotSpriteBuffers[i] = (s32)pBuffer;
        D_800B2394[i * 2 + 1].pData = pBuffer;
    }

    for (i = 0; i < g_FieldModelSlotList.count; i++) {
        D_800B2394[i * 2].archiveIndex = g_FieldModelSlotList.entries[i] + 0x6BA;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldModelSlotList.entries[i] + 0x6BA), 0);
        g_FieldActorModelSlotDataBuffers[i] = (s32)pBuffer;
        D_800B2394[i * 2].pData = pBuffer;
    }

    D_800B2394[i * 2].archiveIndex = 0x6B9;
    D_800B2394[i * 2].pData = g_FieldArchiveQueueBuffer;
    D_800B2394[i * 2 + 1].archiveIndex = 0;
    D_800B2394[i * 2 + 1].pData = NULL;

    FieldWaitForArchiveSync();
    ArchiveStartStreamQueue(D_800B2394, 0, 0);
}










extern s32* D_801E8644;
extern void* g_FieldActorModelPointers[];
extern u8 g_FieldBackgroundR;
extern u8 g_FieldBackgroundG;
extern u8 g_FieldBackgroundB;
extern s16 g_FieldGearObjectCapacity;

extern void FieldRenderSyncAndFlush(void);
extern void func_801E738C(s16 arg0);
extern void func_801E742C(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s32 arg5, s32 arg6,
                          s32 arg7, SVECTOR* pVector);

// The per-slot model working area at 0x800B21EC: an SVECTOR per slot, the
// animation ids the loader stores beside them, the motion steps handed to the
// gear renderer through D_801E8644, and the slot count word that ends it
// (g_FieldActorModelSlotCount).
typedef struct {
    /* 0x00 */ SVECTOR vectors[4];
    /* 0x20 */ s32 animationIds[4];
    /* 0x30 */ u8 unk30[0x20];
    /* 0x50 */ s32 motionSteps[10];
    /* 0x78 */ s32 slotCount;
} FieldActorModelSlots; // Size: 0x7C

extern FieldActorModelSlots g_FieldModelSlotScratch;
extern u8 g_FieldActorModelSpriteRow[];

// Loads each model slot's gear model from the buffers the stream filled
void func_80077AB4(void) {
    s32 i;
    SVECTOR* pVector;

    if (g_FieldModelSlotScratch.slotCount != 0) {
        FieldWaitForArchiveSync();
        FieldRenderSyncAndFlush();
        func_801E738C(g_FieldGearObjectCapacity);
        D_801E8644 = g_FieldModelSlotScratch.motionSteps;
        SetBackColor(g_FieldBackgroundR, g_FieldBackgroundG, g_FieldBackgroundB);
        for (i = 0; i < g_FieldModelSlotScratch.slotCount; i++) {
            pVector = &g_FieldModelSlotScratch.vectors[i];
            pVector->vx = 0;
            pVector->vy = 0;
            pVector->vz = 0;
            func_801E742C(i, 0, g_FieldActorModelSlotDataBuffers[i], g_FieldActorModelSlotSpriteBuffers[i],
                          (s16)(0x240 - (i + g_FieldActorModelSpriteRow[i]) * 0x40), 0x100, 0,
                          (s16)(i + 0xFC), pVector);
            HeapFree((void*)g_FieldActorModelSlotSpriteBuffers[i]);
            g_FieldModelSlotScratch.animationIds[i] = *(s16*)((u8*)g_FieldActorModelPointers[i] + 0x1C);
        }
        HeapChangeCurrentUser(8, NULL);
    }
}









void FieldLoadAndCreateObjectModels(void) {
    func_80077884();
    func_80077AB4();
}

extern void* g_PartyDataBuffers[];

void FieldPartyAllocateSkinDataBuffers(void) {
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    g_PartyDataBuffers[0] = HeapAlloc(0x14000, 0);
    g_PartyDataBuffers[1] = HeapAlloc(0x14000, 0);
    g_PartyDataBuffers[2] = HeapAlloc(0x14000, 0);
    HeapPinBlock(g_PartyDataBuffers[0]);
    HeapPinBlock(g_PartyDataBuffers[1]);
    HeapPinBlock(g_PartyDataBuffers[2]);
}

void FieldPartyFreeSkinDataBuffers(void) {
    HeapUnpinBlock(g_PartyDataBuffers[0]);
    HeapUnpinBlock(g_PartyDataBuffers[1]);
    HeapUnpinBlock(g_PartyDataBuffers[2]);
    HeapFree(g_PartyDataBuffers[0]);
    HeapFree(g_PartyDataBuffers[1]);
    HeapFree(g_PartyDataBuffers[2]);
}

extern s32 D_800ADB9C;

// .rodata
// Sized to the 0xC bytes splat assigns this unit's rodata subsegment. The last byte
// (0x6B) sits past the string's terminator but is present in the original binary.
const char D_8006FB80[0xC] = { 'C', 'l', 'e', 'a', 'r', ' ', 'O', 'T', 'A', 'G', 0, 0x6B };

void FieldUpdateFrame(void) {
    D_800ADB9C = Vsync(1);
    FieldClearAndSwapOTag();
    FieldPollControllers();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_80281B00(D_8006FB80);
    }
    FieldScriptUpdateMemoryEachFrame();
}

// FieldMain-related predicate used by callers in misc6; returns -1 while the
// player actor's script flags have 0x800 set and the field is idle.
// 96.33%, 120 bytes = retail. Retail keeps the zero result in v0 across both guards (delay slot of
// the first bne) and loads them through a0 and v1; every spelling with a result local here hands it
// a0 or zeroes v0 on both paths. A dead assignment of the condition to a second local reaches
// 96.67% but is a probe.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/field/nonmatchings/main/main", func_80077E10);
#else
s32 func_80077E10(void) {
    s32 result;

    if (g_FieldWdsBankReloadPending != 1 || g_Unknown_800B2344 != 0) {
        result = 0;
    } else {
        result = -((g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & 0x800) != 0);
    }
    return result;
}
#endif






// ROUND 660 re-measured 96.67% / 120 bytes / 30 insns (park intact, retail's exact size and count).
// Three shapes measured, none a new best, all 120 bytes / 30 insns:
// - if/else with the default in the THEN arm ('if (a != 1 || b != 0) result = 0; else result = -(compute);'):
//   96.33, 16 differing lines. Its COMPUTE TAIL IS EXACT (negu v0,v0, no copy) because the else arm writes
//   result straight into v0 - the first body to get the tail right - but each exit path carries its own
//   'move v0,zero' (retail has one) and the guards take v1/v0.
// - single-exit 'result = 0; if (a == 1 && b == 0) result = -(compute); return result;': 96.00, 20 lines.
//   Reproduces retail's two delay slots, but result is handed $a0 (negu a0,v0 / move v0,a0).
// - two separate 'if (...) return 0;' guards then the direct return: 96.33, 16 lines (guards v1/v0, two
//   zero copies).
// Diagnosis for the next lane: retail's entry block is load a0 / const v1 / zero v0 HELD across both guards
// (its 'move v0,zero' is the first bne's delay slot and the second bnez slot is a nop), so the zero's pseudo
// is allocated BEFORE the const and the load. Every cross-block result spelling hands it $a0; every direct
// 'return 0' spelling duplicates the zero into both branch paths. The if/else body above already fixes the
// tail, so the entire residual is that three-pseudo hand-out.






// FieldMain's field-state globals; none of them have a home header yet.
extern s32 g_DebugTable;
extern s32 g_FieldWdsFileEntry;
extern s32 g_SoundWdsEntryFile3;
extern s32 g_GameWdsEntrySlot3;
extern s32 D_80062524;
extern s32 g_GamePartySkinsInitialized;
extern s32 g_GamePartyMemberSkins[3];
extern s32 g_FieldStagedFileSyncHold;
extern s32 g_FieldMapChangeRequestGate;
extern s32 g_FieldMapChangeGate;
extern s32 g_FieldGameStateChangeRequest;
extern s32 g_GameWdsBankHeaderReadPending;
extern s32 g_GameWdsStreamInProgress;
extern s32 g_FieldScratchpadOffset;
extern s32 g_FieldScriptDataStreamActive;
extern s32 g_FieldScreenImageStored;
extern s32 g_FieldStreamReadyFlag;
extern s32 D_800ADC04;
extern u16 g_NextMapId;
extern u16 g_NextMapFlags;
extern u16 g_NextMapRotationY;
extern u16 g_GamePendingWdsBankIndex;
extern s32 g_GameSceneMapNum;
extern s8 g_GameDiscChangeRequest;
extern s32 g_GameRequestedWdsBankIndex;
extern s32 g_GamePartyUsesGearSkins;
extern s32 g_FieldInitialWdsBankIndex;
extern u8 g_SoundEffectBankIndex;
extern u8 g_FieldWdsSoundEffectBankIndex;
extern s32 g_GameLoadedWdsBankIndex;
extern s32 g_GameReusePendingAudioManager;
extern s32 g_GameWdsBankLoadState;
extern s16 g_FieldPendingWdsBankIndex;
extern s32 g_FieldMapNumChanged;
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldSpecialAnimLoadPending;
extern s32 g_FieldDisableCompassRender;
extern s32 g_FieldP2RenderToggle;
extern s32 g_FieldDisableGearRender;
extern u16 g_FieldButtonsPressedOnce;
extern u16 g_FieldP1ButtonsPressed;
extern u16 g_FieldP2ButtonsPressedOnce;
extern u8 g_FieldPauseDisabled;
extern s32 g_FieldRequestCode;
extern u8 g_FieldRandomEncounterFlag;
extern u16 g_FieldScriptShopIndex;
extern s8 g_ShopIndex;
extern s32 g_GameStagedFileTag;
extern HeapBlock* g_GameStagedFileBuffer;
extern s32 g_GameStagedFileSyncCount;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldScreenSetupDone;
extern s32 g_SoundAudioManager;
extern s32 g_GamePartyQueuedSkinKind;
extern u8 g_FieldPlayerWalkmeshMaterial;
extern u8 g_FieldSceneLoaded;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_GameAudioManagerVolumeRestorePending;

extern void FieldUpdateDeltaTime(void);
extern void FieldRenderSyncAndFlush(void);
extern void FieldLoadSedsFile(s32 flags);
extern void FieldInitializeDefaultParticleBanks(s32 actorIndex);
extern void FieldLoadSceneAndRun(void);
extern void FieldRunScriptFadeEffect(void);
extern void FieldUnloadSceneAndFade(void);
extern void FieldFreeSedsFile(void);
extern void FieldScriptSyncMemoryWithGameState(void);
extern void FieldTextBoxFreeAll(void);
extern void FieldParticlesFreeAll(void);
extern void FieldResetActorSoundSlots(void);
extern void FieldUpdatePlayerWalkmeshMaterial(void);
extern void FieldRestoreScreenImage(void);
extern void FieldScriptUpdateMemoryEachFrame(void);
extern void FieldTickSkipCounter(void);
extern void FieldRunStreamedSequence(void);
extern void FieldAdvanceGameState(s32 state);
extern void FieldFree(void);
extern s32 FieldScriptMemoryWriteU16(s32 index, u16 value);
extern void FieldStartWdsBankLoad(s16 bankIndex, s32 arg1);
extern s32 func_80078BC8(void);
extern void func_802811EC(void);
extern void func_8007554C(void);
extern void func_800A3F4C(void);
extern void func_800799D4(void);
extern void func_800ABA98(void);
extern void func_800ACE90(void);
extern void ControllerResetState(void);
extern void GameCheckAndHandleSoftReset(void);
extern void SoundMuteAllSpuChannels(void);
extern void SoundEnableAllSpuChannels(void);
extern void GraphicsDrawPauseLetters(s16 x, s16 y);
extern void SoundSetAudioManagerVolumeWithFade(s32 audioManager, s32 volume, s32 frames);
// Called with two arguments in one place and with none in another, so the
// original compiled against a declaration with no prototype.
extern void SoundFreeLoadedWdsAndAudioManager();
extern s32 ArchiveDataSync(void);
extern s32 ControllerGetType(s32 port);
extern void FieldPollControllers(void);

void FieldMain(void) {
    // Never touched: retail's frame spends 8 bytes below the saves (0x10-0x17) on
    // a local that the optimiser emptied out, and only an addressable local buys them.
    u_long scratch[2];
    s32 voiceBankLoaded;
    s32 walkmeshUpdateStarted;
    s32 advanceState;

    if (g_DebugTable != -1) {
        g_FieldSystemMode = SYSTEM_MODE_PC_HDD;
    } else {
        g_FieldSystemMode = SYSTEM_MODE_CD_ROM;
    }
    FieldRenderSyncAndFlush();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        DrawSyncCallback(FieldUpdateDeltaTime);
    }
    g_FieldWdsFileEntry = g_SoundWdsEntryFile3;
    D_80062524 = g_GameWdsEntrySlot3;
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD && g_FieldSuppressStateChange == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        ArchiveReadFileToBuffer(0xAD, (void*)0x80280000, 0, 0x80);
        ArchiveCdDataSync(0);
        FieldRenderSyncAndFlush();
    }
    if (g_GamePartySkinsInitialized == 0) {
        g_GamePartyMemberSkins[2] = CHARACTER_ID_NONE;
        g_GamePartyMemberSkins[1] = CHARACTER_ID_NONE;
        g_GamePartyMemberSkins[0] = CHARACTER_ID_NONE;
    }
    FieldLoadSedsFile(0);
    walkmeshUpdateStarted = 0;
    FieldPartyAllocateSkinDataBuffers();
    g_FieldStagedFileSyncHold = -1;
    g_FieldEntryStateGate = -1;
    g_FieldMapChangeRequestGate = -1;
    g_FieldMapChangeGate = -1;
    g_FieldGameStateChangeRequest = -1;
    g_GameWdsBankHeaderReadPending = 0;
    g_GameWdsStreamInProgress = 0;
    g_FieldScratchpadOffset = 0;
    g_FieldScriptDataStreamActive = 0;
    g_FieldScreenImageStored = 0;
    g_FieldStreamReadyFlag = 0;
    D_800ADC04 = 2;
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        func_802811EC();
    }
    FieldInitializeControllers();
    g_pGameState = &g_GameState;
    g_GameSceneMapNum = g_NextMapId;
    g_GameState.fieldScriptMemory[1] = g_NextMapFlags;
    g_GameState.fieldScriptMemory[4] = g_NextMapRotationY >> 9;
    if (g_FieldScreenSetupDone == 0) {
        g_GameDiscChangeRequest = 0;
        g_GameRequestedWdsBankIndex = 0xFF;
    } else {
        g_GameRequestedWdsBankIndex = g_GamePendingWdsBankIndex;
    }
    if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
        g_pGameState->fieldScriptMemory[0x28] = 1;
        FieldScriptMemoryWriteU16(0x50, 1);
    }
    FieldLoadUITextures();
    g_GamePartyUsesGearSkins = 0;
    GamePartySyncSkinData();
    GamePartySyncStreamedData();
    g_FieldStreamDataSize = HeapAlloc(4, 1);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        pollhost();
        FieldInitializeDefaultParticleBanks(g_PlayerActorIndex);
        g_FieldDefaultParticleBanks[0].unk0 = 1;
        g_FieldDefaultParticleBanks[0].max = 0x10;
    }
    voiceBankLoaded = 0;
    FieldLoadSceneAndRun();
    g_FieldSceneLoaded = 1;
    for (;;) {
        if (ControllerGetType(0) == 0) {
            advanceState = g_SpuChannelMask;
            SoundMuteAllSpuChannels();
            GraphicsDrawPauseLetters(0x88, (((g_FieldCurRenderContextIndex + 1) & 1) << 8) | 0x64);
            do {
                DrawSync(0);
                Vsync(2);
                FieldPollControllers();
                GameCheckAndHandleSoftReset();
            } while (ControllerGetType(0) == 0);
            SoundEnableAllSpuChannels();
            g_SpuChannelMask = advanceState;
        }
        if ((g_FieldButtonsPressedOnce & 0x800) && !(g_FieldP1ButtonsPressed & 0x40) &&
            g_FieldPauseDisabled == 0) {
            advanceState = g_SpuChannelMask;
            SoundMuteAllSpuChannels();
            GraphicsDrawPauseLetters(0x88, (((g_FieldCurRenderContextIndex + 1) & 1) << 8) | 0x64);
            do {
                DrawSync(0);
                Vsync(2);
                FieldPollControllers();
                GameCheckAndHandleSoftReset();
            } while (!(g_FieldButtonsPressedOnce & 0x800));
            SoundEnableAllSpuChannels();
            g_SpuChannelMask = advanceState;
        }
        if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
            FieldScriptMemoryWriteU16(0x50, 1);
        }
        GameCheckAndHandleSoftReset();
        FieldUpdateFrame();
        func_8007554C();
        FieldRunScriptFadeEffect();
        if (g_FieldCurRenderContextIndex == 1 && g_FieldMapChangeGate == 0 && func_80078BC8() == 0 &&
            func_80077E10() == 0) {
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            if (!voiceBankLoaded) {
                voiceBankLoaded = 1;
                g_FieldInitialWdsBankIndex = g_GameRequestedWdsBankIndex;
            }
            FieldTextBoxFreeAll();
            if (g_FieldWdsBankReloadPending == 1) {
                g_SoundEffectBankIndex = g_FieldWdsSoundEffectBankIndex;
                g_FieldInitialWdsBankIndex = g_GameRequestedWdsBankIndex;
                if (g_GameLoadedWdsBankIndex != g_FieldPendingWdsBankIndex) {
                    if (g_GameLoadedWdsBankIndex != -1) {
                        g_GameReusePendingAudioManager = 1;
                    }
                    SoundFreeLoadedWdsAndAudioManager(g_FieldPendingWdsBankIndex, g_GameLoadedWdsBankIndex);
                    g_GameWdsBankLoadState = -1;
                    g_GameRequestedWdsBankIndex = g_FieldPendingWdsBankIndex;
                    FieldStartWdsBankLoad(g_FieldPendingWdsBankIndex, 1);
                }
                g_FieldWdsBankReloadPending = 0;
                g_GameAudioManagerVolumeRestorePending = 1;
            } else {
                if (g_FieldMapNumChanged == 0) {
                    g_GamePartySkinsInitialized += 1;
                    func_800A3F4C();
                }
                advanceState = 0;
                if (g_GameAudioManagerVolumeRestorePending == 1) {
                    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0x7F, 0);
                }
                g_GameAudioManagerVolumeRestorePending = 0;
                break;
            }
        }
        if (g_FieldMapTransitionGate == 0 && g_GameWdsBankLoadState == 0 &&
            g_FieldPartyModelLoadState == 0xFF && g_FieldSpecialAnimLoadPending == 0 &&
            ArchiveLoadStagedFileIfChanged((g_GameSceneMapNum & 0xFFF) * 2, 0) == 0 &&
            ArchiveDataSync() == 0 && g_FieldEffects.fades[0].duration == 0) {
            g_FieldSceneLoaded = 0;
            FieldScriptSyncMemoryWithGameState();
            ArchiveCdDataSync(0);
            FieldUnloadSceneAndFade();
            ControllerResetState();
            g_FieldSceneLoaded = 1;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldEntryStateGate == 0 && func_80078BC8() == 0) {
            ArchiveCdDataSync(0);
            advanceState = 1;
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            break;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldStagedFileSyncHold == 0 && func_80078BC8() == 0) {
            ArchiveCdDataSync(0);
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            g_GameStagedFileSyncCount += 1;
            advanceState = 2;
            func_800A3F4C();
            break;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldGameStateChangeRequest == 0 &&
            func_80078BC8() == 0) {
            ArchiveCdDataSync(0);
            if (g_GameStagedFileTag != -1) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            advanceState = 3;
            SoundFreeLoadedWdsAndAudioManager();
            break;
        }
        if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
            if (g_FieldP2ButtonsPressedOnce & 0x40) {
                g_FieldDisableCompassRender = (g_FieldDisableCompassRender + 1) & 1;
            }
            if (g_FieldP2ButtonsPressedOnce & 0x10) {
                g_FieldP2RenderToggle = (g_FieldP2RenderToggle + 1) & 1;
            }
            if (g_FieldP2ButtonsPressedOnce & 0x80) {
                g_FieldDisableGearRender = (g_FieldDisableGearRender + 1) & 1;
            }
            if ((g_FieldP1ButtonsPressed & 0x40) && (g_FieldButtonsPressedOnce & 0x100) &&
                g_FieldMapTransitionGate == -1 && g_GameWdsBankLoadState == 0 &&
                g_FieldScreenImageStored == 0) {
                g_GameSceneMapNum = 0;
                g_FieldMapTransitionGate = 0;
                FieldScriptMemoryWriteU16(2, 0);
            }
        }
        if (g_FieldGameStateChangeRequest == -1 && g_FieldMapChangeGate == -1 &&
            g_FieldEntryStateGate == -1 && func_80078BC8() == 0 && g_FieldMapTransitionGate == -1) {
            if (!(g_FieldP1ButtonsPressed & 3)) {
                walkmeshUpdateStarted = 0;
            }
            if ((g_FieldP1ButtonsPressed & 1) && g_FieldPlayerInputEnabled == 1 && (g_FieldP1ButtonsPressed & 2) &&
                walkmeshUpdateStarted == 0) {
                walkmeshUpdateStarted = 1;
                FieldUpdatePlayerWalkmeshMaterial();
                if (g_FieldRequestCode == 0xFF &&
                    !(g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & 0x1800) &&
                    g_FieldPlayerWalkmeshMaterial == 0) {
                    func_800ACE90();
                }
            }
            if ((g_FieldButtonsPressedOnce & 0x100) && g_FieldMapTransitionGate == -1 && g_FieldPlayerInputEnabled == 1) {
                func_800ABA98();
            }
            if (g_FieldStreamSceneActive != 0 && g_FieldCurRenderContextIndex == 1) {
                FieldRunStreamedSequence();
                g_FieldStreamSceneActive = 0;
            }
            if (g_FieldRequestCode != 0xFF && g_FieldCurRenderContextIndex == 0 &&
                !(g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & 0x1800)) {
                FieldTextBoxFreeAll();
                func_800799D4();
                g_FieldRequestCode = 0xFF;
            }
            if ((g_FieldButtonsPressedOnce & 0x10) && g_FieldRandomEncounterFlag == 0 &&
                g_FieldRequestCode == 0xFF && g_FieldPlayerInputEnabled == 1) {
                g_FieldRequestCode = 0x80;
                g_ShopIndex = g_FieldScriptShopIndex;
            }
        }
        FieldTickSkipCounter();
    }
    FieldUpdatePlayerWalkmeshMaterial();
    FieldRestoreScreenImage();
    FieldScriptUpdateMemoryEachFrame();
    FieldParticlesFreeAll();
    FieldResetActorSoundSlots();
    FieldTextBoxFreeAll();
    DrawSync(0);
    Vsync(0);
    FieldFree();
    FieldPartyFreeSkinDataBuffers();
    FieldFreeSedsFile();
    g_GamePartyQueuedSkinKind = 0;
    HeapFree((void*)g_FieldStreamDataSize);
    FieldAdvanceGameState(advanceState);
}
