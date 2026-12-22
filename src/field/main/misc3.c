#include "common.h"
#include "system/memory.h"
#include "field/main.h"
#include "field/world.h"
#include "field/state.h"
#include "field/actor.h"
#include "field/camera.h"
#include "field/effects.h"
#include "field/stream.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/model.h"

extern void ArchiveCdDataSync(int mode);



extern void func_80030A30(int index, FieldLight* pLight);
extern void func_80030B14(MATRIX* pMatrix);


// Aims the camera and loads the map's three lights and ambient colour from pData.
// The camera vectors g_CameraEye, g_CameraAt and g_CameraUp sit just below the scene.
void func_8006FDEC(s16* pData) {
    long flag;

    FieldMatrixLookAt(
        &g_Scene.viewMatrix,
        &g_CameraEye,
        &g_CameraAt,
        &g_CameraUp
    );
    RotMatrix(&g_Scene.worldRotation, &g_Scene.worldToScreenMatrix);
    MulMatrix2(&g_Scene.viewMatrix, &g_Scene.worldToScreenMatrix);

    g_FieldWorld.lights[0].vx = *pData++;
    g_FieldWorld.lights[0].vy = *pData++;
    g_FieldWorld.lights[0].vz = *pData++;
    pData++;
    g_FieldWorld.lights[0].r = (u16)*pData++ << 3;
    g_FieldWorld.lights[0].g = (u16)*pData++ << 3;
    g_FieldWorld.lights[0].b = (u16)*pData++ << 3;
    pData++;
    func_80030A30(0, &g_FieldWorld.lights[0]);

    g_FieldWorld.lights[1].vx = *pData++;
    g_FieldWorld.lights[1].vy = *pData++;
    g_FieldWorld.lights[1].vz = *pData++;
    pData++;
    g_FieldWorld.lights[1].r = (u16)*pData++ << 3;
    g_FieldWorld.lights[1].g = (u16)*pData++ << 3;
    g_FieldWorld.lights[1].b = (u16)*pData++ << 3;
    pData++;
    func_80030A30(1, &g_FieldWorld.lights[1]);

    g_FieldWorld.lights[2].vx = *pData++;
    g_FieldWorld.lights[2].vy = *pData++;
    g_FieldWorld.lights[2].vz = *pData++;
    pData++;
    g_FieldWorld.lights[2].r = (u16)*pData++ << 3;
    g_FieldWorld.lights[2].g = (u16)*pData++ << 3;
    g_FieldWorld.lights[2].b = (u16)*pData++ << 3;
    pData++;
    g_FieldWorld.lights[1] = g_FieldWorld.lights[0];
    g_FieldWorld.lights[2] = g_FieldWorld.lights[0];
    func_80030A30(2, &g_FieldWorld.lights[2]);

    g_FieldWorld.ambientR = (u16)pData[0] << 4;
    g_FieldWorld.ambientG = (u16)pData[1] << 4;
    g_FieldWorld.ambientB = (u16)pData[2] << 4;

    SetRotMatrix(&g_Scene.viewMatrix);
    SetTransMatrix(&g_Scene.viewMatrix);
    RotTrans(&g_Scene.worldTranslation, &g_Scene.worldToScreenMatrix.t, &flag);
    func_80030B14(&g_Scene.worldToScreenMatrix);
    SetRotMatrix(&g_Scene.worldToScreenMatrix);
    SetTransMatrix(&g_Scene.worldToScreenMatrix);
}














void FieldLZSSDecompress(void* _unused, void* pCompressed, void* pDecompressed) {
    LZSSDecompress(pCompressed, pDecompressed);
}


// FieldFree's render-context loop computes `i + 1` before the flush pair and
// copies it into `i` after it: written as `i++` gcc coalesces the increment into
// one `addiu` and reorg steals it into GfxFlushImageList's jal delay slot, where
// the original has a `nop`.
// g_FieldActorModelSlotCount is an unbounded-array extern on purpose (the address
// is materialised once for the read and the store), and the actor loop indexes as
// `i * sizeof(FieldActor) + base` because that is the spelling whose addu is
// index-first, as the original's is.
extern void* g_FieldArchiveQueueBuffer;
extern void* g_FieldDialogs;
extern s16 g_FieldScreenEffectEnabled;
extern void* g_FieldScreenEffectData;



extern void WorkListsFreeAllEntries(void);
extern void GfxFlushImageList(void);
extern void GfxSetRenderContext(int context);
extern void GfxFreeWorkBuffers(void);
extern void FieldFreeActorData(int actorIndex);
extern void ModelRestorePartVertices(void* pBackup);
extern void ModelPartFreeLightData(void* pModelPart);
extern void FieldDistortionFree(void);
extern void GfxLineScrollFree(void* pLineScroll);
extern void FontFree(void);
extern void LibGearShutdown(void);
extern void FieldRenderSyncAndFlush(void);
extern void FieldFreeSpritePrimitives(void);
extern void HeapFreeIfNotNull(void* pData);

typedef struct {
    s16 numLineScrolls;
    s16 unk2;
    void* pLineScrolls[32]; // 0x4
    u8* pDatas[32];         // 0x84
    s16 lengths[32];        // 0x104
} LineScrollTable; // Size: 0x144

extern LineScrollTable g_FieldLineScrolls;

void FieldFree(void) {
    FieldActor* pActor;
    FieldActorModelData* pModelData;
    u_short status;
    int i;
    int next;

    ResetGraph(1);
    WorkListsFreeAllEntries();

    i = 0;
    do {
        next = i + 1;
        GfxFlushImageList();
        DrawSync(0);
        i = next;
        GfxSetRenderContext((g_FieldCurRenderContextIndex + i) & 1);
        GfxFlushImageList();
        DrawSync(0);
        GfxFreeWorkBuffers();
    } while (i < FIELD_RENDER_CONTEXT_COUNT);

    for (i = 0; i < g_FieldNumActors; i++) {
        FieldFreeActorData(i);
        pActor = (FieldActor*)(i * sizeof(FieldActor) + (int)g_FieldActors);
        status = pActor->status;
        if (!(status & 0x40)) {
            pModelData = pActor->pModelData;
            if (status & 0x2000) {
                ModelRestorePartVertices(pModelData->pScripts);
            }
            ModelPartFreeLightData(pModelData->pBounds);
            HeapFree(pModelData->pPrimitiveBuffers[0]);
            HeapFree(g_FieldActors[i].pModelData);
        }
    }

    FieldDistortionFree();
    HeapFree(g_FieldActors);
    HeapFree(g_pFieldTriggerZones);
    HeapFree(g_FieldDialogs);
    HeapFree(g_FieldCurScriptFile);
    HeapFree(g_FieldWalkmesh.pFile);
    HeapFree(g_FieldModelFile);
    HeapFree(g_FieldSpriteData);

    if (g_FieldScreenEffectEnabled != 0) {
        HeapFreeIfNotNull(g_FieldScreenEffectData);
    }

    for (i = 0; i < g_FieldLineScrolls.numLineScrolls; i++) {
        GfxLineScrollFree(g_FieldLineScrolls.pLineScrolls[i]);
        HeapFree(g_FieldLineScrolls.pDatas[i]);
        HeapFree(g_FieldLineScrolls.pLineScrolls[i]);
    }

    FontFree();
    g_FieldLineScrolls.numLineScrolls = 0;
    if (g_FieldActorModelSlotCount != 0) {
        LibGearShutdown();
        HeapFree(g_FieldArchiveQueueBuffer);
        FieldRenderSyncAndFlush();
    }
    g_FieldActorModelSlotCount = 0;
    HeapFreeBlocksWithFlag(3);
    FieldFreeSpritePrimitives();
}

void FieldLoadTIMWithClut(u_long *pTimData, short x, short y, short clutX, short clutY, short clutWidth, short clutHeight) {
    TIM_IMAGE* pTIM;
    TIM_IMAGE tim;   

    OpenTIM(pTimData);
    pTIM = ReadTIM(&tim);

    if (pTIM) {
        if (tim.caddr) {
            if (clutY != -1) {
                tim.crect->x = clutX;
                tim.crect->y = clutY;
            }

            if (clutWidth)
                tim.crect->w = clutWidth;
            
            if (clutHeight)
                tim.crect->h = clutHeight;

            LoadImage(tim.crect, tim.caddr);
        }

        if (tim.paddr) {
            tim.prect->x = x;
        }
        tim.prect->y = y;
        LoadImage(tim.prect, tim.paddr);
    }
}

extern s32 g_FieldScriptDataStreamActive; // Field script data stream allocated?
extern int* g_FieldScriptDataStream; // Field script data stream
extern s32 g_GameSceneMapNum;

extern int* ArchiveAllocStreamFile(int numEntries, int allocMode);
extern void func_80029EB0(int, int*, int, int, short, short, short, short, short, short);

extern void FieldOrVramStripPixels(void);

void FieldStartScriptDataStream(void) {
    int* pStreamFile;

    if (!g_FieldScriptDataStreamActive) {
        g_FieldScriptDataStreamActive = 1;
        pStreamFile = ArchiveAllocStreamFile(4, 1);
        g_FieldScriptDataStream = pStreamFile;
        func_80029EB0(((g_GameSceneMapNum & 0xFFF) * 2) + 0xB9, pStreamFile, 0, 0, 0, 0, 0, 0, 0, 0);
    }
}

void FieldFreeScriptDataStream(void) {
    if (g_FieldScriptDataStreamActive == 1) {
        ArchiveCdDataSync(0);
        DrawSync(0);
        HeapFree(g_FieldScriptDataStream);
        g_FieldScriptDataStreamActive = 0;
    }

    FieldOrVramStripPixels();
}

void FieldConvertSVectorToVector(VECTOR* pDest, SVECTOR* pSrc) {
    pDest->vx = pSrc->vx << 16;
    pDest->vy = pSrc->vy << 16;
    pDest->vz = pSrc->vz << 16;
}

void FieldMatrixSetIdentity(MATRIX* dest) {
    SVECTOR rotation;

    rotation.vx = 0;
    rotation.vy = 0;
    rotation.vz = 0;
    RotMatrix(&rotation, dest);
    dest->t[2] = 0;
    dest->t[1] = 0;
    dest->t[0] = 0;
}

// Puts the whole field system back into its power-on state: every field global
// gets its default, the clip rectangle and the pad are reset, and the camera
// matrices are rebuilt. FieldLoad calls it once while it builds a scene.
extern u_short g_FieldButtonPollMask;
extern s16 g_FieldP1ButtonsPressed;
extern s16 g_FieldP2ButtonsPressed;
extern s16 g_FieldP1ButtonsReleased;
extern s16 g_FieldP2ButtonsReleased;
extern s16 g_FieldButtonsPressedOnce;
extern s16 g_FieldP2ButtonsPressedOnce;
extern s32 g_FieldScreenScrollY;
extern s32 g_FieldScreenScrollX;
extern s32 g_FieldMode;
extern s32 g_FieldSpecialAnimLoadPending;
extern s32 g_FieldDistortionBuffersAllocated;
extern s32 g_FieldWalkOverrideActive;
extern s32 g_FieldWalkOverrideY;
extern s32 g_FieldStreamSceneActive;
extern s32 g_FieldArchiveStreamActive;
extern s32 g_FieldPlayerInputEnabled;
extern s32 g_FieldTransitionBusyFlag;
extern s32 g_FieldCameraAtYLatched;
extern s32 g_FieldNextGameState;
extern s32 g_FieldMapNumChanged;
extern s32 g_FieldScreenEffectSuppressed;
extern s32 g_FieldScriptSuppressScreenEffect;
extern s32 g_FieldActive;
extern u8 g_FieldScriptMemoryUpdateLocked;
extern s32 g_GameAudioManagerVolumeRestorePending;
extern s32 g_FieldWdsBankReloadPending;
extern s32 D_800B14A4;
extern s16 g_FieldScriptShopIndex;
extern s32 g_FieldScriptFadeMode;
extern s32 g_FieldScriptFadeDuration;
extern s32 g_FieldFadeDuration;
extern s32 g_FieldFadeMode;
extern s32 g_FieldSkipCounter;
extern s32 g_FieldParticleCurActor;
extern s16 g_FieldTalkIdleFrames;
extern s16 D_800B2342;
extern u8 g_FieldSceneLoaded;
extern u8 g_FieldDisableActorRender;
extern s32 g_FieldScreenRestorePending;
extern s16 g_FieldScreenStripSpritesEnabled;
extern s32 g_FieldScriptCounter;
extern s32 g_FieldStreamReadyFlag;
extern s32 g_FieldScriptRoutineRunning;
extern s32 g_FieldRequestCode;
extern u_short g_FieldScriptMemoryWords[] __asm__("g_FieldScriptMemory");
extern s32 g_FieldPartyModelLoadState;
extern s32 g_FieldStreamPlayerInitialized;
extern s32 g_FieldMapTransitionGate;
extern s32 g_FieldActorUpdateComplete;
extern s32 g_GamePartySkinsInitialized;
extern s32 g_FieldPartyActorSlots[];
extern s32 g_FieldPartyActorIndices[];
extern s32 g_GfxOTDepthShift;
extern MATRIX g_FieldPreviousViewMatrix;
extern MATRIX g_FieldModelScreenMatrix;
extern void func_8028125C(void);
extern void func_8007254C(void);
extern void FieldClearActorSoundSlots(void);
extern void FieldInitializeParticles(void);
extern void FieldSetClipDimensions(short x, short y, short w, short h);
extern void ControllerResetState(void);
extern s16 g_FieldFadeIsWhite;

// The paired rotation op writes two 0x6-byte vectors, vx/vz/vy order (see
// FieldScriptSetRotationVectorPair in misc.c).
extern void FieldResetPortraitSlots(void);
extern void FieldInitScreenStripSprites(void);
// Order-sensitive: cc1 emits a constant's `li` where the assignment that produces it sits, so
// each fill value below is named in a local before its loop and `i` is counted outside the
// `for`. Written inline, gcc re-materialises the constant next to the store instead.
void FieldResetState(void) {
    u_long unknownLocals[4]; // retail reserves these 16 bytes below `rotation`; nothing reads them
    SVECTOR rotation;
    int i;

    if (g_FieldSystemMode == 0) {
        func_8028125C();
    }

    FieldSetClipDimensions(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    ControllerResetState();

    g_FieldButtonPollMask = 0xFFFF;
    g_FieldP1ButtonsPressed = 0;
    g_FieldP2ButtonsPressed = 0;
    g_FieldP1ButtonsReleased = 0;
    g_FieldP2ButtonsReleased = 0;
    g_FieldButtonsPressedOnce = 0;
    g_FieldP2ButtonsPressedOnce = 0;
    g_FieldScriptSoundEffectBank = 5;
    g_FieldCurrentModelAnimationId = 3;
    g_FieldGearObjectCapacity = 0x40;
    g_FieldPlayerWalkmeshMaterialOverride = 0xFF;
    g_FieldStream.id = 0xFF;
    g_FieldScreenScrollY = 0;
    g_FieldScreenScrollX = 0;
    g_FieldScreenShakeOffsetX = 0;
    g_FieldScreenShakeOffsetY = 0;
    g_FieldScreenShakeOffsetZ = 0;
    g_FieldActorModelSlotCount = 0;
    g_FieldSoundSlotId = 0;
    g_FieldCompassDisabled = 0;
    g_FieldRandomEncounterFlag = 0;
    g_FieldEffects.distortion.v6 = 0;
    g_FieldEffects.distortion.v5 = 0;
    g_FieldEffects.distortion.v4 = 0;
    g_FieldEffects.distortion.v3 = 0;
    g_FieldEffects.distortion.v2 = 0;
    g_FieldEffects.distortion.v1 = 0;
    g_FieldEffects.distortion.unk3C = 0;
    g_FieldEffects.distortion.unk38 = 0;
    g_FieldSceneReloadFlags = 0;
    g_FieldPartyMoveStepRan = 0;
    g_FieldState.screenShakeStepZ = 0;
    g_FieldState.screenShakeStepY = 0;
    g_FieldState.screenShakeStepX = 0;
    g_FieldEffects.distortion.isActive = 0;
    g_FieldCameraAtFollowTargetY = 0;
    g_FieldPartySlotMask = 0;
    g_FieldClearColorB = 0;
    g_FieldClearColorG = 0;
    g_FieldClearColorR = 0;
    g_FieldPartyMoveInProgress = 0;
    g_FieldPlayerWalkForced = 0;
    g_FieldScreenShakeMode = 0;
    g_FieldMode = 0;
    g_FieldRenderContextUseOT2 = 0;
    g_FieldSpecialAnimLoadPending = 0;
    g_FieldDistortionBuffersAllocated = 0;
    g_FieldWalkOverrideActive = 0;
    g_FieldWalkOverrideY = 0;
    g_FieldStreamSceneActive = 0;
    g_FieldArchiveStreamActive = 0;
    g_FieldPlayerInputEnabled = 0;
    g_FieldTransitionBusyFlag = 0;
    g_FieldCameraAtYLatched = 0;
    g_FieldNextGameState = 0;
    g_FieldMapNumChanged = 0;
    g_FieldScreenEffectSuppressed = 0;
    g_FieldScriptSuppressScreenEffect = 0;
    g_FieldActive = 0;
    g_FieldScriptMemoryUpdateLocked = 0;
    g_GameAudioManagerVolumeRestorePending = 0;
    g_FieldWdsBankReloadPending = 0;
    g_FieldSoundProximitySource = 0;
    g_FieldSoundElementMask = 0;
    D_800B14A4 = 0;
    g_FieldScriptShopIndex = 0;
    g_FieldScriptFadeMode = 0;
    g_FieldScriptFadeDuration = 0;
    g_FieldFadeDuration = 0x20;
    g_FieldFadeMode = 2;
    g_FieldSoundMaxDistance = 0x3FF;
    g_FieldSkipCounter = 4;
    g_FieldParticleCurActor = 0;
    g_FieldTalkIdleFrames = 0;
    g_FieldPlayerActorIndex16 = 0;
    g_Unknown_800B2344 = 0;
    D_800B2342 = 0;
    g_FieldWalkAbortCount = 0;
    g_FieldPlayerActorPartySlot = 0;
    g_FieldWdsSoundEffectBankIndex = 0;
    g_FieldSceneLoaded = 0;
    g_FieldDisableActorRender = 0;
    g_FieldFogDisabled = 0;
    g_FieldAlternatePadAngles = 0;
    g_FieldScreenRestorePending = 0;
    g_FieldSavedPlayerScriptFlags = 0;
    g_FieldScreenStripSpritesEnabled = 0;
    g_FieldPauseDisabled = 0;
    g_FieldScriptCounter = 0;
    g_FieldStreamReadyFlag = 0;
    g_FieldScriptRoutineRunning = 0;
    g_FieldRequestCode = 0xFF;

    rotation.vx = 0;
    rotation.vy = 0;
    rotation.vz = 0;
    RotMatrix(&rotation, &g_FieldModelScreenMatrix);

    for (i = 0; i < FIELD_MOTION_SLOT_COUNT; i++) {
        g_FieldMotionSlotActorIds[i] = -1;
    }

    g_CamInterpolationRate = 0x1000;
    g_FieldFadeIsWhite = 1;
    g_FieldScriptRenderContextIndex = 0x720;

    g_FieldRotationVectorPair[0].z = 0x100;
    g_FieldRotationVectorPair[0].y = 0x100;
    g_FieldRotationVectorPair[0].x = 0x100;
    g_FieldRotationVectorPair[1].z = 0x200;
    g_FieldRotationVectorPair[1].y = 0x200;
    g_FieldRotationVectorPair[1].x = 0x200;
    g_FieldActorUpdateAngle = 0x80;
    g_FieldPartyModelLoadState = 0xFF;
    g_FieldPolarVectorScale = 0x1000;
    g_FieldRotationVector.vx = 0;
    g_FieldRotationVector.vy = 0;
    g_FieldRotationVector.vz = 0;
    g_FieldStreamPlayerInitialized = -1;

    for (i = 0; i < 16; i++) {
        g_FieldSkinWdsBankIndices[i] = 0x1D;
    }

    g_FieldPendingWdsBankIndex = 0x1D;
    g_FieldMapTransitionGate = -1;
    g_FieldCameraSnapFrames = 2;
    g_FieldControl.controllerBtnMask = 0xFFFF;
    g_FieldFogNearB = 0x80;
    g_FieldFogNearG = 0x80;
    g_FieldFogNearR = 0x80;
    g_FieldFogFarB = 0xFF;
    g_FieldFogFarG = 0xFF;
    g_FieldFogFarR = 0xFF;
    g_FieldFogNearDistance = 0x15E0;
    g_FieldFogFarDistance = 0x300C;
    g_FieldCurRenderContextIndex = 0;
    g_FieldActorUpdateComplete = 0;
    g_FieldLineScrolls.numLineScrolls = 0;
    g_PlayerActorIndex = 0;
    g_FieldControl.angle = 0;
    g_FieldTextBoxInUseMask = 0;
    g_FieldControl.isRandomEncountersEnabled = 0;
    g_FieldActorAllocCount = 0;
    g_FieldFrameDelay = 0;
    g_FieldFogEnabled = 0;
    g_FieldTextScaleDivisor = 8;

    if (g_GamePartySkinsInitialized == 0) {
        for (i = 0; i < 3; i++) {
            g_FieldPartyActorSlots[i] = 0xFF;
            g_FieldPartyActorIndices[i] = 0xFF;
        }
    }

    for (i = 0; i < FIELD_SKIN_SLOT_COUNT; i++) {
        g_FieldState.skinSlots[i] = 0xFFFF;
    }

    g_FieldState.skinSlotCount = 0;
    g_FieldRandomSkinSlotPeriod = 0;
    g_GfxOTDepthShift = 2;

    for (i = 0; i < 0x200; i++) {
        g_FieldScriptMemoryWords[i] = g_pGameState->fieldScriptMemory[i];
        g_FieldScriptMemoryWords[i + 0x200] = 0;
    }

    SetGeomScreen(0x200);

    FieldMatrixSetIdentity(&g_Scene.viewMatrix);
    FieldMatrixSetIdentity(&g_FieldPreviousViewMatrix);
    FieldMatrixSetIdentity(&g_Scene.worldToScreenMatrix);
    FieldMatrixSetIdentity(&g_Scene.worldRotationMatrix);

    g_Scene.worldRotation.vx = 0;
    g_Scene.worldRotation.vy = 0;
    g_Scene.worldRotation.vz = 0;
    g_Scene.worldTranslation.vx = 0;
    g_Scene.worldTranslation.vy = 0;
    g_Scene.worldTranslation.vz = 0;
    g_WorldScale = 0x3000;
    RotMatrix(&g_Scene.worldRotation, &g_Scene.worldToScreenMatrix);
    g_FieldCurRenderContext = g_FieldRenderContexts;

    func_8007254C();
    FieldResetPortraitSlots();
    FieldClearActorSoundSlots();
    FieldInitializeParticles();
    FieldInitScreenStripSprites();
}




extern s16 g_FieldPortraitSlots[3][3];
extern s16 D_800B06A6[3][3];
extern s32 g_FieldPortraitSlotCursor;

void FieldResetPortraitSlots(void) {
    int i;

    for (i = 0; i < 3; i++) {
        g_FieldPortraitSlots[i][0] = 0xFF;
        D_800B06A6[i][0] = 0xFF;
    }

    g_FieldPortraitSlotCursor = 0;
}

// --- FieldLoad: reads the staged field scene file into the field globals -----

extern void* g_GameStagedFileBuffer;
extern s32 g_GameStagedFileTag;
extern s32 g_GameStagedFileIndex;
extern s32 g_FieldSystemMode;
extern s32 g_FieldEntryRoutineFinished;
extern s32 g_FieldRenderContextUseOT2;
extern s32 g_FieldActiveActorCount;
extern s16 g_FieldScreenEffectEnabled;
extern void* g_FieldScreenEffectData;
extern void* g_FieldDialogs;
extern u8 g_GameSkinRecords[];

extern void FieldResetState(void);
extern void func_8007A5C4(void);
extern void func_8006FDEC(s16* pData);
extern void FieldAllocActorData(int actorIndex);
extern void FieldSnapPartyToPlayer(void);
extern void func_800A28D4(void);
extern void func_802812A4(void);
extern void FieldLoadTIM(u_long* pTimData);
extern void FieldInitTableQuad(Quad* pPart, int x, int y, int tex);
extern void FieldSetMatrix(s16* pOut, int x0, int x1, int x2, int x3, int x4, int x5, int x6, int x7, int x8);
extern void GfxLoadClutsAccelerated(u8* pData, int x, u16 y);
extern void GfxAllocateWorkBuffers(int workBufferSize, unsigned int allocFlag);
extern void WorkListsReset(void);
extern void FieldTextBoxInitialize(void);
extern void FieldFadeInitialize(void);
extern void FieldLoadAndCreateObjectModels(void);
extern void FieldLoadActorAnimationFiles(void);
extern void FieldUpdateActorRenderModes(void);
extern int FieldAnyActorHasFlag8000(void);
extern void SpriteSetDirection(SpriteData* pSpriteData, s16 direction);
extern void func_800223B0(SpriteData* pSpriteData, s32 animId);
extern void ModelResolvePointers(ModelFileHeader* pModelFile);
extern void ModelAllocatePackets(ModelPart* pModelPart, void** pPacket1, void** pPacket2);
extern void ModelInitializePacket(ModelPart* pPart, void* pPacket, s32 packetIndex);
extern int ModelFileTrimHeapBlock(ModelFileHeader* pModelFile);
extern void* func_800303C8(ModelPart* pModelPart, s32 arg1);

typedef struct {
    /* 0x0 */ s32 vx;
    /* 0x4 */ s32 vy;
    /* 0x8 */ s32 vz;
    /* 0xC */ s32 pad;
} FieldVector3; // Size: 0x10

// The default spawn orientation the loader copies onto the stack for the actors it creates
const FieldVector3 D_8006FAF4 = {0, -100, 2000, 0};

// The 0x100-byte block the loader copies into the sprite placement table
typedef struct {
    /* 0x00 */ u8 unk0[0x100];
} FieldSceneFileHeader; // Size: 0x100

// Per-sprite-id placement table, stride 8 (the table misc2.c walks too)
typedef struct {
    /* 0x0 */ u16 texX;
    /* 0x2 */ u16 texY;
    /* 0x4 */ u16 clut;
    /* 0x6 */ s16 clutLoaded;
} FieldSpritePlacement; // Size: 0x8

extern FieldSpritePlacement g_FieldSpritePlacements[];

// Quad table the field renders its table-mode primitives from: the 4x4 grid
// FieldLoad fills by index, then 5 fixed quads at ids 4..8
typedef struct {
    /* 0x0 */ u8 unk0[0x70];
} FieldTableQuad; // Size: 0x70

extern FieldTableQuad D_800B06BC[];
extern FieldTableQuad D_800B0DBC[];

// The header pointers the renderer reads (field/main/misc4.c uses the same names)
extern s32 D_800AFD10;

// The screen effect setup record at 0x800B0080 and the parameter record at
// 0x800B00A0 that follows it (FieldScriptSetParams80 / FieldScriptSetParamsA0
// fill the same memory a field at a time).
typedef struct {
    /* 0x00 */ s16 unk0;
    /* 0x02 */ s16 unk2;
    /* 0x04 */ s16 unk4;
    /* 0x06 */ s16 unk6;
    /* 0x08 */ s16 unk8;
    /* 0x0A */ s16 unkA;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s32 unk10;
    /* 0x14 */ s32 unk14;
    /* 0x18 */ s32 unk18;
    /* 0x1C */ s32 pad1C;
} FieldScreenEffectConfig; // Size: 0x20


// The argument record at 0x800B00A0 (misc.c's FieldScriptSetParamsA0 fills it a
// field at a time; 0x9C..0x9F is the hole between the two records)
typedef struct {
    /* 0x00 */ u8 unk0;
    /* 0x01 */ u8 unk1;
    /* 0x02 */ u8 unk2;
    /* 0x03 */ u8 unk3;
    /* 0x04 */ u8 unk4;
    /* 0x05 */ u8 unk5;
    /* 0x06 */ u8 unk6;
    /* 0x07 */ u8 unk7;
    /* 0x08 */ u8 unk8;
    /* 0x09 */ u8 unk9;
    /* 0x0A */ u8 unkA;
    /* 0x0B */ u8 unkB;
    /* 0x0C */ s16 unkC;
    /* 0x0E */ s16 unkE;
    /* 0x10 */ s16 unk10;
} FieldScreenEffectParams; // Size: 0x12

// Both records are one object: retail reaches the parameters from &config.unk4.
typedef struct {
    /* 0x00 */ FieldScreenEffectConfig config;
    /* 0x20 */ FieldScreenEffectParams params;
} FieldScreenEffect;

extern FieldScreenEffect g_FieldScreenEffect __asm__("g_FieldScreenEffectConfig");

extern MATRIX D_800AFC30;


#define STAGED_FILE ((ActorFile*)((u8*)g_GameStagedFileBuffer + 0x10C))
// The file's compressed sections, in the order of the two word tables that describe them:
// each section's decompressed size (from 0x10C), then each section's file offset (from 0x130).
enum FieldSceneSection {
    SCENE_SECTION_TIM_PACKAGE,
    SCENE_SECTION_WALKMESH,
    SCENE_SECTION_MODELS,
    SCENE_SECTION_SPRITES,
    SCENE_SECTION_CLUTS,
    SCENE_SECTION_SCRIPTS,
    SCENE_SECTION_SKIN_RECORDS,
    SCENE_SECTION_DIALOGS,
    SCENE_SECTION_TRIGGERS,
};

// Read as plain words at a byte offset
#define STAGED_WORD(offset) (*(s32*)((u8*)g_GameStagedFileBuffer + (offset)))
#define STAGED_SIZE(section) STAGED_WORD(0x10C + (section) * 4)
#define STAGED_OFFSET(section) STAGED_WORD(0x130 + (section) * 4)
#define STAGED_DATA(section) ((void*)(STAGED_OFFSET(section) + (s32)g_GameStagedFileBuffer))

void FieldLoad(void) {
    FieldActorModelData* pModel;
    u16* pSpawn;
    s32* pOffsets;
    s32* pFile;
    void* pClutData;
    s32 size;
    u8* pModelFile;
    ScriptsFile* pScripts;
    ScriptRoutineTable* pRoutines;
    s32* pFill;
    s32 count;
    s32 i;
    s32 j;
    FieldVector3 defaultVector;

    defaultVector = D_8006FAF4;
    FieldResetState();

    *(FieldSceneFileHeader*)g_FieldSpritePlacements = *(FieldSceneFileHeader*)g_GameStagedFileBuffer;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            FieldInitTableQuad((Quad*)&D_800B06BC[i * 4 + j], j, i, 0);
        }
    }
    FieldInitTableQuad((Quad*)&D_800B0DBC[0], 4, 4, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[1], 5, 5, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[2], 6, 6, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[3], 7, 7, 1);
    FieldInitTableQuad((Quad*)&D_800B0DBC[4], 8, 8, 1);
    func_8007A5C4();

    size = STAGED_SIZE(SCENE_SECTION_TIM_PACKAGE) + 0x10;
    pFile = HeapAlloc(size, 1);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_TIM_PACKAGE), pFile);
    pOffsets = pFile;
    count = *pOffsets;
    for (i = 0; i < count; i++) {
        pOffsets++;
        FieldLoadTIM((u_long*)(*pOffsets + (s32)pFile));
    }

    size = STAGED_SIZE(SCENE_SECTION_CLUTS) + 0x10;
    pClutData = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_CLUTS), pClutData);
    pOffsets = pClutData;
    count = *pOffsets;
    for (i = 0; i < count; i++) {
        u_short texX = g_FieldSpritePlacements[i].texX;
        s16 clutLoaded = g_FieldSpritePlacements[i].clutLoaded;
        u_short texY = g_FieldSpritePlacements[i].texY;

        pOffsets++;
        if (clutLoaded == 0) {
            GfxLoadClutsAccelerated((void*)(*pOffsets + (s32)pClutData), texX, texY);
        }
    }
    DrawSync(0);
    HeapFree(pFile);
    HeapFree(pClutData);

    size = STAGED_SIZE(SCENE_SECTION_MODELS) + 0x10;
    g_FieldModelFile = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_MODELS), g_FieldModelFile);
    // An offset table: the count, then one file offset per model
    pFile = g_FieldModelFile;
    for (i = 0; i < *(s32*)g_FieldModelFile; i++) {
        pFile++;
        pModelFile = (u8*)(*pFile + (s32)g_FieldModelFile);
        ModelResolvePointers((ModelFileHeader*)pModelFile);
    }

    FieldLZSSDecompress((void*)(STAGED_SIZE(SCENE_SECTION_SKIN_RECORDS) + 0x10),
                        STAGED_DATA(SCENE_SECTION_SKIN_RECORDS), g_GameSkinRecords);

    size = STAGED_SIZE(SCENE_SECTION_SCRIPTS) + 0x10;
    g_FieldCurScriptFile = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_SCRIPTS), g_FieldCurScriptFile);
    pScripts = g_FieldCurScriptFile;
    g_FieldActiveActorCount = pScripts->numScripts;
    pRoutines = pScripts->routines;
    // The bytecode follows the routine tables
    g_FieldScriptVMCurScriptData = &pRoutines[g_FieldActiveActorCount];

    size = STAGED_SIZE(SCENE_SECTION_TRIGGERS) + 0x10;
    g_pFieldTriggerZones = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_TRIGGERS), g_pFieldTriggerZones);

    size = STAGED_SIZE(SCENE_SECTION_DIALOGS) + 0x10;
    g_FieldDialogs = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_DIALOGS), g_FieldDialogs);

    size = STAGED_SIZE(SCENE_SECTION_WALKMESH) + 0x10;
    g_FieldWalkmesh.pFile = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_WALKMESH), g_FieldWalkmesh.pFile);

    pFile = g_FieldWalkmesh.pFile;
    g_FieldWalkmeshTriCount = *(s32*)g_FieldWalkmesh.pFile;
    pFile++;
    for (i = 0; i < 4; i++) {
        g_FieldWalkmesh.numTriangles[i] = (u32)*pFile++ / 14;
    }
    g_FieldWalkmesh.pMaterialFlags = (u32*)(*pFile++ + (s32)g_FieldWalkmesh.pFile);
    for (i = 0; i < g_FieldWalkmesh.triCount; i++) {
        g_FieldWalkmesh.pTriangles[i] = (FieldWalkmeshTriangle*)(*pFile++ + (s32)g_FieldWalkmesh.pFile);
        g_FieldWalkmesh.pVertices[i] = (SVECTOR*)(*pFile++ + (s32)g_FieldWalkmesh.pFile);
    }
    D_800AFD10 = (u32*)g_FieldWalkmesh.pTriangles[0] - g_FieldWalkmesh.pMaterialFlags;

    size = STAGED_SIZE(SCENE_SECTION_SPRITES) + 0x10;
    g_FieldSpriteData = HeapAlloc(size, 0);
    FieldLZSSDecompress((void*)size, STAGED_DATA(SCENE_SECTION_SPRITES), g_FieldSpriteData);

    g_Scene.scrollLimits[0] = 1;
    g_Scene.scrollLimits[1] = 1;
    g_Scene.scrollLimits[2] = 1;
    g_Scene.scrollLimits[3] = 1;
    func_8006FDEC((s16*)&STAGED_FILE->lightData);

    count = STAGED_FILE->numEntitites;
    pSpawn = STAGED_FILE->actorData;
    g_FieldNumActors = count;
    pFill = HeapAlloc(count * sizeof(FieldActor), 0);
    g_FieldActors = (FieldActor*)pFill;
    size = count * (s32)(sizeof(FieldActor) / sizeof(s32));
    for (i = 0; i < size; i++) {
        *pFill++ = 0;
    }

    for (i = 0; i < g_FieldNumActors; i++) {
        g_FieldActors[i].status = *pSpawn++;
        g_FieldActors[i].rotation.x = pSpawn[0];
        g_FieldActors[i].rotation.y = pSpawn[1];
        g_FieldActors[i].rotation.z = pSpawn[2];
        pSpawn += 3;
        g_FieldActors[i].childMatrix.t[0] = g_FieldActors[i].transformMatrix.t[0] = pSpawn[0];
        g_FieldActors[i].childMatrix.t[1] = g_FieldActors[i].transformMatrix.t[1] = pSpawn[1];
        g_FieldActors[i].childMatrix.t[2] = g_FieldActors[i].transformMatrix.t[2] = pSpawn[2];
        pSpawn += 3;
        if ((g_FieldActors[i].status & 0x40) == 0) {
            pModel = HeapAlloc(sizeof(FieldActorModelData), 0);
            g_FieldActors[i].pModelData = pModel;
            pOffsets = (s32*)(*pSpawn * 4 + (s32)g_FieldModelFile);
            pModelFile = (u8*)(pOffsets[1] + (s32)g_FieldModelFile);
            pModel->pBounds = (FieldActorModelBounds*)(pModelFile + 0x10);
            ModelAllocatePackets((ModelPart*)pModel->pBounds, (void**)&pModel->pPrimitiveBuffers[0],
                                 (void**)&pModel->pPrimitiveBuffers[1]);
            ModelInitializePacket((ModelPart*)pModel->pBounds, pModel->pPrimitiveBuffers[0],
                                  (g_FieldActors[i].status & 0xC) >> 2);
            memcpy(pModel->pPrimitiveBuffers[1], pModel->pPrimitiveBuffers[0],
                   ((ModelPart*)pModel->pBounds)->unk20[1].modelPacketSize);
            if (g_FieldActors[i].status & 0x2000) {
                HeapChangeCurrentUser(3, 0);
                pModel->pScripts = func_800303C8((ModelPart*)pModel->pBounds, 0);
                HeapChangeCurrentUser(8, 0);
            }
            ModelFileTrimHeapBlock((ModelFileHeader*)pModel->pBounds);
            FieldAllocActorData(i);
        } else {
            g_FieldActors[i].status |= ACTOR_STATUS_INVISIBLE;
            g_FieldActors[i].rotation.x = 0;
            g_FieldActors[i].rotation.y = 0;
            g_FieldActors[i].rotation.z = 0;
            FieldAllocActorData(i);
        }
        pSpawn++;
    }

    if (g_FieldSystemMode == 0) {
        func_802812A4();
    }
    FieldTextBoxInitialize();
    FieldFadeInitialize();
    HeapUnpinBlock(g_GameStagedFileBuffer);
    HeapFree(g_GameStagedFileBuffer);
    HeapChangeCurrentUser(5, 0);
    GfxAllocateWorkBuffers(0x3C00, 0);
    WorkListsReset();
    HeapChangeCurrentUser(8, 0);
    FieldSetMatrix(g_FieldMotionSlotSteps, 0x800, 0, 0, 0x800, 0, 0, 0x800, 0, 0);
    FieldSetMatrix((s16*)g_FieldState.unkA8, 0x1F8, -0xFC1, -0x1F8, 0, 0, 0, 0, 0, 0);

    g_FieldBackgroundR = g_FieldBackgroundG = g_FieldBackgroundB = 0x1E;
    g_FieldScreenEffect.config.unk4 = 0x140;
    g_FieldScreenEffect.config.unk10 = g_FieldScreenEffect.params.unk0 =
        g_FieldScreenEffect.params.unk1 = g_FieldScreenEffect.params.unk2 =
        g_FieldScreenEffect.params.unk4 = g_FieldScreenEffect.params.unk5 =
        g_FieldScreenEffect.params.unk6 = g_FieldScreenEffect.params.unk8 =
        g_FieldScreenEffect.params.unk9 = g_FieldScreenEffect.config.unkE = 0;
    g_FieldScreenEffect.config.unk18 = 0x1000;
    g_FieldScreenEffect.config.unk0 = g_FieldScreenEffect.config.unk2 =
        g_FieldScreenEffect.config.unk6 = g_FieldScreenEffect.config.unk8 =
        g_FieldScreenEffect.config.unkA = g_FieldScreenEffect.config.unkC =
        g_FieldScreenEffect.params.unkC = g_FieldScreenEffect.params.unkE =
        g_FieldScreenEffect.params.unk10 = 0;
    g_FieldScreenEffectEnabled = 0;
    g_FieldScreenEffect.config.unk14 = 0;
    g_FieldScreenEffect.params.unkA = 0x20;
    g_FieldEntryRoutineFinished = 0;

    func_800A28D4();
    g_FieldEntryRoutineFinished = 1;
    RotMatrix(&g_FieldRotationVector, &D_800AFC30);
    D_800AFC30.t[0] = D_800AFC30.t[1] = D_800AFC30.t[2] = 0;
    if (g_FieldScreenEffectEnabled != 0) {
        g_FieldScreenEffectData = func_8002709C(
            g_FieldScreenEffect.config.unk0, g_FieldScreenEffect.config.unk2,
            g_FieldScreenEffect.config.unk4, g_FieldScreenEffect.config.unk6,
            g_FieldScreenEffect.config.unk8, g_FieldScreenEffect.config.unkA,
            g_FieldScreenEffect.config.unkC, g_FieldScreenEffect.config.unkE,
            (VECTOR*)&g_FieldScreenEffect.config.unk10, &g_FieldScreenEffect.params,
            g_FieldScreenEffect.params.unkC, g_FieldScreenEffect.params.unkE,
            g_FieldScreenEffect.params.unk10);
    }
    HeapChangeCurrentUser(8, 0);

    g_CameraAt2.vx = g_FieldActors[g_FieldPlayerActorIndex16].transformMatrix.t[0] << 16;
    g_CameraAt2.vy = g_FieldActors[g_FieldPlayerActorIndex16].transformMatrix.t[1] << 16;
    g_CameraAt2.vz = g_FieldActors[g_FieldPlayerActorIndex16].transformMatrix.t[2] << 16;
    for (i = 0; i < g_FieldNumActors; i++) {
        RotMatrix(&g_FieldActors[i].rotation, &g_FieldActors[i].transformMatrix);
        g_FieldActors[i].childMatrix = g_FieldActors[i].transformMatrix;
    }

    FieldLoadAndCreateObjectModels();
    FieldLoadActorAnimationFiles();
    g_GameStagedFileTag = -1;
    g_GameStagedFileIndex = -1;
    FieldUpdateActorRenderModes();
    FieldSnapPartyToPlayer();
    if (g_FieldScreenEffectEnabled != 0) {
        g_FieldRenderContextUseOT2 = 1;
    } else {
        g_FieldRenderContextUseOT2 = FieldAnyActorHasFlag8000();
    }

    for (i = 0; i < g_FieldActiveActorCount; i++) {
        if (g_FieldActors[i].status & 0x40) {
            if ((g_FieldActors[i].pActorData->flags & 0x1000000) == 0) {
                func_800223B0(g_FieldActors[i].pSpriteData,
                              (s16)(g_CamInterpolation.curAngleY + g_FieldActors[i].pActorData->rotation.vz));
            } else {
                SpriteSetDirection(g_FieldActors[i].pSpriteData, g_FieldActors[i].pActorData->rotation.vz);
            }
        }
    }
}




