#include "common.h"
#include "libgear/main.h"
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
#include "field/world.h"
#include "field/state.h"
#include "field/stream.h"
#include "field/text_box.h"
#include "system/sound.h"
#include "system/kernel.h"
#include "field/graphics.h"
#include "system/debug.h"
#include "system/memory_map.h"
#include "system/graphics.h"

extern int g_FrameDeltaTime;

// The UI texture file: its textures, the values g_FieldUITextureRects holds for each,
// and the archive entry of the debug overlay
#define FIELD_UI_TEXTURE_COUNT 8
#define FIELD_UI_TEXTURE_RECT_VALUES 6
#define FIELD_DEBUG_OVERLAY_FILE 0xAD
// VRAM row of the compass CLUT, a 16 colour one
#define FIELD_COMPASS_CLUT_Y 0xFB
#define FIELD_COMPASS_CLUT_COLORS 16
// Where the pause letters are drawn, in the buffer on screen
#define FIELD_PAUSE_LETTERS_X 136
#define FIELD_PAUSE_LETTERS_Y 100

void FieldInitializeControllers(void) {
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldInitializeControllersAndMouse();
}

void FieldRenderSync(void) {
    DrawSync(0);
    VSync(0);
}

// Only ever zeroed (with the three below)
extern s16 D_800C2690;
extern s16 D_800C2692;
extern s16 D_800C38FC;
extern s16 D_800C38FE;

// Six values per texture: x, y, clutX, clutY, clutWidth, clutHeight
extern s16 g_FieldUITextureRects[];

// Uploads the eight UI textures and their CLUTs, then keeps a copy of CLUT row 0xFB
void FieldLoadUITextures(void) {
    u_long** pHeader;
    int i;

    if (g_GameUITextureFileStaged == 0) {
        g_GameUITextureFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_UI_TEXTURE_FILE), 1);
        HeapPinBlock(g_GameUITextureFileBuffer);
        ArchiveReadFileToBuffer(FIELD_UI_TEXTURE_FILE, g_GameUITextureFileBuffer, 0, CdlModeSpeed);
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
    for (i = 0; i < FIELD_UI_TEXTURE_COUNT; i++) {
        FieldLoadTIMWithClut(*++pHeader, g_FieldUITextureRects[i * FIELD_UI_TEXTURE_RECT_VALUES], g_FieldUITextureRects[i * FIELD_UI_TEXTURE_RECT_VALUES + 1], g_FieldUITextureRects[i * FIELD_UI_TEXTURE_RECT_VALUES + 2],
                             g_FieldUITextureRects[i * FIELD_UI_TEXTURE_RECT_VALUES + 3], g_FieldUITextureRects[i * FIELD_UI_TEXTURE_RECT_VALUES + 4], g_FieldUITextureRects[i * FIELD_UI_TEXTURE_RECT_VALUES + 5]);
        DrawSync(0);
    }
    g_FieldCompassClutRect[0].x = 0;
    g_FieldCompassClutRect[0].y = FIELD_COMPASS_CLUT_Y;
    g_FieldCompassClutRect[0].w = FIELD_COMPASS_CLUT_COLORS;
    g_FieldCompassClutRect[0].h = 1;
    StoreImage(g_FieldCompassClutRect, (u_long*)g_FieldCompassClut);
    DrawSync(0);
    HeapFree(g_GameUITextureFileBuffer);
}

void FieldWaitForSceneMapFileLoad(void) {
    ArchiveCdDataSync(0);
    while (ArchiveLoadStagedFileIfChanged((g_GameSceneMapNum & FIELD_MAP_NUM_MASK) * FIELD_ARCHIVE_ENTRIES_PER_MAP, 0) != 0) {
    }
}

void FieldUpdateDeltaTime(void) {
    g_FrameDeltaTime = VSync(1);
}

void FieldSetMatrix(MATRIX* pOut, int x0, int x1, int x2, int x3, int x4, int x5, int x6, int x7, int x8) {
    pOut->m[0][0] = x0;
    pOut->m[0][1] = x1;
    pOut->m[0][2] = x2;
    pOut->m[1][0] = x3;
    pOut->m[1][1] = x4;
    pOut->m[1][2] = x5;
    pOut->m[2][0] = x6;
    pOut->m[2][1] = x7;
    pOut->m[2][2] = x8;
}

// Starts the stream that reloads every model slot and the gear overlay
void FieldStartObjectModelStream(void) {
    int i;
    int nStreamSize;
    void* pBuffer;

    if (g_FieldActorModelSlotCount == 0) {
        return;
    }

    FieldWaitForArchiveSync();
    ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
    FieldMoveStoredImageToHeap(0);

    nStreamSize = g_pFieldHeapTopMarker;
    if (g_FieldSuppressStateChange == 0) {
        g_FieldGearOverlayBuffer = HeapAlloc((nStreamSize & 0xFFFFFF) - (LIB_GEAR_LOAD_ADDR & 0xFFFFFF) - 8, 1);
    } else {
        g_FieldGearOverlayBuffer = HeapAlloc(ArchiveDecodeAlignedSize(FIELD_GEAR_OVERLAY_FILE), 1);
    }
    FieldMoveStoredImageToHeap(1);

    for (i = 0; i < g_FieldActorModelSlotCount; i++) {
        g_FieldModelStreamQueue[i * 2 + 1].archiveIndex = g_FieldActorModelSlotArchiveBase[i] + FIELD_ARCHIVE_MODEL_ENTRY + 1;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldActorModelSlotArchiveBase[i] + FIELD_ARCHIVE_MODEL_ENTRY + 1), 1);
        g_FieldActorModelSlotSpriteBuffers[i] = pBuffer;
        g_FieldModelStreamQueue[i * 2 + 1].pData = pBuffer;
    }

    for (i = 0; i < g_FieldActorModelSlotCount; i++) {
        g_FieldModelStreamQueue[i * 2].archiveIndex = g_FieldActorModelSlotArchiveBase[i] + FIELD_ARCHIVE_MODEL_ENTRY;
        pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_FieldActorModelSlotArchiveBase[i] + FIELD_ARCHIVE_MODEL_ENTRY), 0);
        g_FieldActorModelSlotDataBuffers[i] = pBuffer;
        g_FieldModelStreamQueue[i * 2].pData = pBuffer;
    }

    g_FieldModelStreamQueue[i * 2].archiveIndex = FIELD_GEAR_OVERLAY_FILE;
    g_FieldModelStreamQueue[i * 2].pData = g_FieldGearOverlayBuffer;
    g_FieldModelStreamQueue[i * 2 + 1].archiveIndex = 0;
    g_FieldModelStreamQueue[i * 2 + 1].pData = NULL;

    FieldWaitForArchiveSync();
    ArchiveStartStreamQueue(g_FieldModelStreamQueue, 0, 0);
}

// Loads each model slot's gear model from the buffers the stream filled
void FieldCreateStreamedObjectModels(void) {
    s32 i;
    SVECTOR* pVector;

    if (g_FieldActorModelSlotCount != 0) {
        FieldWaitForArchiveSync();
        FieldRenderSyncAndFlush();
        LibGearInitialize(g_FieldGearObjectCapacity);
        g_LibGearColorMatrix = (s16*)&g_FieldLightColorMatrix;
        SetBackColor(g_FieldBackgroundR, g_FieldBackgroundG, g_FieldBackgroundB);
        for (i = 0; i < g_FieldActorModelSlotCount; i++) {
            pVector = &g_FieldState.modelSlotVectors[i];
            pVector->vx = 0;
            pVector->vy = 0;
            pVector->vz = 0;
            LibGearCreateModel(i, 0, g_FieldActorModelSlotDataBuffers[i], g_FieldActorModelSlotSpriteBuffers[i],
                          FIELD_MODEL_TEXTURE_X - (i + g_FieldActorModelSpriteRow[i]) * FIELD_MODEL_TEXTURE_WIDTH, FIELD_MODEL_TEXTURE_Y, 0,
                          i + FIELD_MODEL_CLUT_Y, pVector);
            HeapFree(g_FieldActorModelSlotSpriteBuffers[i]);
            g_FieldState.modelSlotScales[i] = g_LibGearModels[i]->scale;
        }
        HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    }
}

void FieldLoadAndCreateObjectModels(void) {
    FieldStartObjectModelStream();
    FieldCreateStreamedObjectModels();
}

void FieldPartyAllocateSkinDataBuffers(void) {
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    g_PartyDataBuffers[0] = HeapAlloc(FIELD_PARTY_DATA_BUFFER_SIZE, 0);
    g_PartyDataBuffers[1] = HeapAlloc(FIELD_PARTY_DATA_BUFFER_SIZE, 0);
    g_PartyDataBuffers[2] = HeapAlloc(FIELD_PARTY_DATA_BUFFER_SIZE, 0);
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

// The last string of its original object: the byte after the terminator is linker garbage,
// not the zero cc1 would pad a literal with, so it has to be spelled out.
const char g_StrFieldClearOtagTag[0xC] = { 'C', 'l', 'e', 'a', 'r', ' ', 'O', 'T', 'A', 'G', 0, 0x6B };

void FieldUpdateFrame(void) {
    g_FieldProfileStartTime = VSync(1);
    FieldClearAndSwapOTag();
    FieldPollControllers();
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        FieldDebugRecordTime(g_StrFieldClearOtagTag);
    }
    FieldScriptUpdateMemoryEachFrame();
}

// Returns -1 while a WDS bank reload is pending with no screen strip conversion requested and the
// player actor's script flags have 0x800 set.
s32 FieldIsWdsReloadBlocked(void) {
    if (g_FieldWdsBankReloadPending == 1 && g_FieldJumpButtonActionMode == 0) {
        if (g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & FIELD_SCRIPT_FLAG_JUMPING) {
            return -1;
        }
    }
    return 0;
}


extern void FieldDebugResetCursor(void);

void FieldMain(void) {
    // Never touched: retail's frame spends 8 bytes below the saves (0x10-0x17) on
    // a local that the optimiser emptied out, and only an addressable local buys them.
    u_long scratch[2];
    s32 initialWdsBankSaved;
    s32 gearToggleHandled;
    s32 exitState;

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
    g_FieldSavedWdsEntrySlot3 = g_GameWdsEntrySlot3;
    HeapChangeCurrentUser(HEAP_USER_YOSI, NULL);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD && g_FieldSuppressStateChange == 0) {
        ArchiveSetIndex(ARCHIVE_DIR_FIELD, 0);
        ArchiveReadFileToBuffer(FIELD_DEBUG_OVERLAY_FILE, (void*)DEBUG_OVERLAY_LOAD_ADDR, 0, CdlModeSpeed);
        ArchiveCdDataSync(0);
        FieldRenderSyncAndFlush();
    }
    if (g_GamePartySkinsInitialized == 0) {
        g_GamePartyMemberSkins[2] = CHARACTER_ID_NONE;
        g_GamePartyMemberSkins[1] = CHARACTER_ID_NONE;
        g_GamePartyMemberSkins[0] = CHARACTER_ID_NONE;
    }
    FieldLoadSedsFile(0);
    gearToggleHandled = 0;
    FieldPartyAllocateSkinDataBuffers();
    g_FieldBattlingGate = FIELD_GATE_CLOSED;
    g_FieldWorldMapGate = FIELD_GATE_CLOSED;
    g_FieldScriptBattleGate = FIELD_GATE_CLOSED;
    g_FieldBattleGate = FIELD_GATE_CLOSED;
    g_FieldGameStateChangeRequest = FIELD_GATE_CLOSED;
    g_GameWdsBankHeaderReadPending = 0;
    g_GameWdsStreamInProgress = 0;
    g_FieldScratchpadOffset = 0;
    g_FieldMapImageStreamActive = 0;
    g_FieldScreenImageStored = 0;
    g_FieldStreamReadyFlag = 0;
    g_FieldFadeUpdateMode = FIELD_FADE_UPDATE_ENABLED;
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        FieldDebugResetCursor();
    }
    FieldInitializeControllers();
    g_pGameState = &g_GameState;
    g_GameSceneMapNum = g_GameState.mapNum;
    g_GameState.fieldScriptMemory[SCRIPT_VAR_NEXT_MAP_FLAGS >> 1] = g_GameState.nextMapFlags;
    g_GameState.fieldScriptMemory[SCRIPT_VAR_CAMERA_DIRECTION >> 1] = g_GameState.entryAngle >> 9;
    if (g_FieldScreenSetupDone == 0) {
        g_GameDiscChangeRequest = GAME_DISC_CHANGE_NONE;
        g_GameRequestedWdsBankIndex = FIELD_WDS_BANK_NONE;
    } else {
        g_GameRequestedWdsBankIndex = g_GameState.wdsBankIndex;
    }
    if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
        g_pGameState->fieldScriptMemory[SCRIPT_VAR_CD_ROM_MODE >> 1] = 1;
        FieldScriptMemoryWriteU16(SCRIPT_VAR_CD_ROM_MODE, 1);
    }
    FieldLoadUITextures();
    g_GamePartyUsesGearSkins = 0;
    GamePartySyncSkinData();
    GamePartySyncStreamedData();
    g_pFieldHeapTopMarker = (s32)HeapAlloc(4, 1);
    if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
        pollhost();
        FieldInitializeDefaultParticleBanks(g_PlayerActorIndex);
        g_FieldDefaultParticleBanks[0].unk0 = 1;
        g_FieldDefaultParticleBanks[0].max = 16;
    }
    initialWdsBankSaved = 0;
    FieldEnterScene();
    g_FieldSceneLoaded = 1;
    for (;;) {
        if (ControllerGetType(0) == CONTROLLER_TYPE_NONE) {
            exitState = g_PlayTimeVBlanks;
            SoundMuteAllSpuChannels();
            ((void (*)(s16, s16))GraphicsDrawPauseLetters)(FIELD_PAUSE_LETTERS_X,
                                     (((g_FieldCurRenderContextIndex + 1) & 1) << 8) | FIELD_PAUSE_LETTERS_Y);
            do {
                DrawSync(0);
                VSync(2);
                FieldPollControllers();
                GameCheckAndHandleSoftReset();
            } while (ControllerGetType(0) == CONTROLLER_TYPE_NONE);
            SoundEnableAllSpuChannels();
            g_PlayTimeVBlanks = exitState;
        }
        if ((g_FieldP1ButtonsPressRepeat & CTRL_BTN_START) && !(g_FieldP1ButtonsHeld & CTRL_BTN_CROSS) &&
            g_FieldPauseDisabled == 0) {
            exitState = g_PlayTimeVBlanks;
            SoundMuteAllSpuChannels();
            ((void (*)(s16, s16))GraphicsDrawPauseLetters)(FIELD_PAUSE_LETTERS_X,
                                     (((g_FieldCurRenderContextIndex + 1) & 1) << 8) | FIELD_PAUSE_LETTERS_Y);
            do {
                DrawSync(0);
                VSync(2);
                FieldPollControllers();
                GameCheckAndHandleSoftReset();
            } while (!(g_FieldP1ButtonsPressRepeat & CTRL_BTN_START));
            SoundEnableAllSpuChannels();
            g_PlayTimeVBlanks = exitState;
        }
        if (g_FieldSystemMode == SYSTEM_MODE_CD_ROM) {
            FieldScriptMemoryWriteU16(SCRIPT_VAR_CD_ROM_MODE, 1);
        }
        GameCheckAndHandleSoftReset();
        FieldUpdateFrame();
        FieldRenderWorldFrame();
        FieldRunScriptFadeEffect();
        if (g_FieldCurRenderContextIndex == 1 && g_FieldBattleGate == FIELD_GATE_OPEN && FieldCheckLoadsPending() == 0 &&
            FieldIsWdsReloadBlocked() == 0) {
            if (g_GameStagedFileTag != FIELD_STAGED_FILE_TAG_NONE) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            if (!initialWdsBankSaved) {
                initialWdsBankSaved = 1;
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
                    SoundFreeLoadedWdsAndAudioManager();
                    g_GameWdsBankLoadState = FIELD_WDS_LOAD_PENDING;
                    g_GameRequestedWdsBankIndex = g_FieldPendingWdsBankIndex;
                    FieldStartWdsBankLoad(g_FieldPendingWdsBankIndex, 1);
                }
                g_FieldWdsBankReloadPending = 0;
                g_GameAudioManagerVolumeRestorePending = 1;
            } else {
                if (g_FieldMapNumChanged == 0) {
                    g_GamePartySkinsInitialized += 1;
                    FieldSaveStateToSaveBlock();
                }
                exitState = FIELD_EXIT_BATTLE;
                if (g_GameAudioManagerVolumeRestorePending == 1) {
                    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, FIELD_SOUND_VOLUME_MAX, 0);
                }
                g_GameAudioManagerVolumeRestorePending = 0;
                break;
            }
        }
        if (g_FieldMapTransitionGate == FIELD_GATE_OPEN && g_GameWdsBankLoadState == FIELD_WDS_LOAD_IDLE &&
            g_FieldPartyModelLoadState == FIELD_PARTY_MODEL_LOAD_IDLE && g_FieldSpecialAnimLoadPending == 0 &&
            ArchiveLoadStagedFileIfChanged((g_GameSceneMapNum & FIELD_MAP_NUM_MASK) * FIELD_ARCHIVE_ENTRIES_PER_MAP, 0) == 0 &&
            ArchiveDataSync() == 0 && g_FieldEffects.fades[0].duration == 0) {
            g_FieldSceneLoaded = 0;
            FieldScriptSyncMemoryWithGameState();
            ArchiveCdDataSync(0);
            FieldRunMapTransition();
            ControllerResetState();
            g_FieldSceneLoaded = 1;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldWorldMapGate == FIELD_GATE_OPEN && FieldCheckLoadsPending() == 0) {
            ArchiveCdDataSync(0);
            exitState = FIELD_EXIT_WORLD_MAP;
            if (g_GameStagedFileTag != FIELD_STAGED_FILE_TAG_NONE) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            break;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldBattlingGate == FIELD_GATE_OPEN && FieldCheckLoadsPending() == 0) {
            ArchiveCdDataSync(0);
            if (g_GameStagedFileTag != FIELD_STAGED_FILE_TAG_NONE) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            g_GameStagedFileSyncCount += 1;
            exitState = FIELD_EXIT_BATTLING;
            FieldSaveStateToSaveBlock();
            break;
        }
        if (g_FieldCurRenderContextIndex == 1 && g_FieldGameStateChangeRequest == FIELD_GATE_OPEN &&
            FieldCheckLoadsPending() == 0) {
            ArchiveCdDataSync(0);
            if (g_GameStagedFileTag != FIELD_STAGED_FILE_TAG_NONE) {
                HeapUnpinBlock(g_GameStagedFileBuffer);
                HeapFree(g_GameStagedFileBuffer);
            }
            exitState = FIELD_EXIT_NEXT_GAME_STATE;
            SoundFreeLoadedWdsAndAudioManager();
            break;
        }
        if (g_FieldSystemMode == SYSTEM_MODE_PC_HDD) {
            if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_CROSS) {
                g_FieldDisableCompassRender = (g_FieldDisableCompassRender + 1) & 1;
            }
            if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_TRIANGLE) {
                g_FieldP2RenderToggle = (g_FieldP2RenderToggle + 1) & 1;
            }
            if (g_FieldP2ButtonsPressRepeat & CTRL_BTN_SQUARE) {
                g_FieldDisableGearRender = (g_FieldDisableGearRender + 1) & 1;
            }
            if ((g_FieldP1ButtonsHeld & CTRL_BTN_CROSS) && (g_FieldP1ButtonsPressRepeat & CTRL_BTN_SELECT) &&
                g_FieldMapTransitionGate == FIELD_GATE_CLOSED && g_GameWdsBankLoadState == FIELD_WDS_LOAD_IDLE &&
                g_FieldScreenImageStored == 0) {
                g_GameSceneMapNum = 0;
                g_FieldMapTransitionGate = FIELD_GATE_OPEN;
                FieldScriptMemoryWriteU16(SCRIPT_VAR_NEXT_MAP_FLAGS, 0);
            }
        }
        if (g_FieldGameStateChangeRequest == FIELD_GATE_CLOSED && g_FieldBattleGate == FIELD_GATE_CLOSED &&
            g_FieldWorldMapGate == FIELD_GATE_CLOSED && FieldCheckLoadsPending() == 0 && g_FieldMapTransitionGate == FIELD_GATE_CLOSED) {
            if (!(g_FieldP1ButtonsHeld & (CTRL_BTN_L2 | CTRL_BTN_R2))) {
                gearToggleHandled = 0;
            }
            if ((g_FieldP1ButtonsHeld & CTRL_BTN_L2) && g_FieldPlayerInputEnabled == 1 && (g_FieldP1ButtonsHeld & CTRL_BTN_R2) &&
                gearToggleHandled == 0) {
                gearToggleHandled = 1;
                FieldUpdateGearToggleBlocked();
                if (g_FieldRequestCode == FIELD_REQUEST_CODE_NONE &&
                    !(g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & (FIELD_SCRIPT_FLAG_JUMPING | 0x1000)) &&
                    g_FieldGearToggleBlocked == 0) {
                    FieldPartyToggleGears();
                }
            }
            if ((g_FieldP1ButtonsPressRepeat & CTRL_BTN_SELECT) && g_FieldMapTransitionGate == FIELD_GATE_CLOSED && g_FieldPlayerInputEnabled == 1) {
                FieldShowAreaMap();
            }
            if (g_FieldStreamSceneActive != 0 && g_FieldCurRenderContextIndex == 1) {
                FieldRunStreamedSequence();
                g_FieldStreamSceneActive = 0;
            }
            if (g_FieldRequestCode != FIELD_REQUEST_CODE_NONE && g_FieldCurRenderContextIndex == 0 &&
                !(g_FieldActors[g_PlayerActorIndex].pActorData->scriptFlags.flags & (FIELD_SCRIPT_FLAG_JUMPING | 0x1000))) {
                FieldTextBoxFreeAll();
                FieldRunMenu();
                g_FieldRequestCode = FIELD_REQUEST_CODE_NONE;
            }
            if ((g_FieldP1ButtonsPressRepeat & CTRL_BTN_TRIANGLE) && g_FieldMenuDisabled == 0 &&
                g_FieldRequestCode == FIELD_REQUEST_CODE_NONE && g_FieldPlayerInputEnabled == 1) {
                g_FieldRequestCode = FIELD_REQUEST_MAIN_MENU;
                g_ShopIndex = g_FieldScriptMainMenuMode;
            }
        }
        FieldTickSkipCounter();
    }
    FieldUpdateGearToggleBlocked();
    FieldRestoreScreenImage();
    FieldScriptUpdateMemoryEachFrame();
    FieldParticlesFreeAll();
    FieldResetActorSoundSlots();
    FieldTextBoxFreeAll();
    DrawSync(0);
    VSync(0);
    FieldFree();
    FieldPartyFreeSkinDataBuffers();
    FieldFreeSedsFile();
    g_GamePartyQueuedSkinKind = 0;
    HeapFree((void*)g_pFieldHeapTopMarker);
    FieldAdvanceGameState(exitState);
}
