#include "common.h"
#include "psyq/libgpu.h"
#include "system/memory.h"
#include "system/archive.h"
#include "battling/actor.h"
#include "battling/option.h"
#include "battling/vblank.h"

// The pixel depth of the TIM a battle quad samples: GetTPage's tp argument, which
// also says how many texels one halfword of the image holds.
#define BATTLE_TEX_DEPTH_4BIT 0
#define BATTLE_TEX_DEPTH_8BIT 1
#define BATTLE_TEX_DEPTH_16BIT 2

// g_BattleControlFlags bit 0: set while the player, not the COM, drives both sides.
#define BATTLE_CONTROL_FLAG_USER 0x1

// The size HeapAlloc gives the 128x128 battle grid the archive decompresses into,
// and the ordering table BattleCreateOrderingTablePair splits in two.
#define BATTLE_GRID_CELLS_SIZE 0x10010
#define BATTLE_ORDERING_TABLE_SIZE 0x1000

// Frames of no button input before the battle hands both sides to the COM, and the
// number of frames C1 may be held on the default text list to skip that wait.
#define BATTLE_IDLE_TIMEOUT 0x4650
#define BATTLE_IDLE_HOLD_COUNT 0x78

// The archive directory an actor's entry is loaded from below, the value
// src/battling/main/misc12.c's BattleInitGraphics selects too;
// include/system/archive.h's ARCHIVE_DIR_* list stops at 0x2C.

// Quarter and three-quarter turn of the 12-bit angle rcos/rsin work in, the space
// src/battling/main/misc2.c names (BATTLE_ANGLE_QUARTER_TURN,
// BATTLE_ANGLE_HALF_TURN).
#define BATTLE_ANGLE_QUARTER_TURN 0x400
#define BATTLE_ANGLE_THREE_QUARTER_TURN 0xC00

// The fill lengths, in bar pixels, at which the gauge bar's first segment
// (barPrim[0]) and its tapered second segment (barPrim[1] at pBase+0x18) are full.
#define BATTLE_GAUGE_BAR_SEGMENT1_END 56
#define BATTLE_GAUGE_BAR_SEGMENT2_END 72

// How far, in bar pixels, the far x of a filled segment sits behind the fill
// value: the first segment's by 4 (the second segment's far x starts from the
// same offset), the third segment's (barPrim[2] at pBase+0x30) by 8.
#define BATTLE_GAUGE_BAR_SEGMENT1_TAPER 4
#define BATTLE_GAUGE_BAR_SEGMENT3_TAPER 8

// The two colour words BattleSetGaugeBarPrimColor stamps into the side meter
// quad: POLY_F4's primitive code 0x28 in the top byte, then the RGB (white, or
// red with only its first channel set).
#define BATTLE_GAUGE_METER_COLOR_WHITE 0x2800FFFF
#define BATTLE_GAUGE_METER_COLOR_RED 0x280000FF

// .sdata/.bss of the overlay (supplied by splat's asm segments)
extern u8 g_BattleDrawBufferIndex;
extern s16 g_BattleEffectFrameTimer;
extern s32 g_BattleScreenMode;
extern s32 g_BattleMode;
extern u8 g_BattleTransitionFlag;
extern u8* g_BattleSlotEntryBuffers[];
extern s32 g_BattleSedsEntryId;
extern s32 g_BattleAudioManagerEnabled;
extern s32 g_BattlingAudioManager;
extern u8 g_BattleRotatedPartModel[];
extern u8 g_BattleControlFlags;
extern s32 g_BattleMotionSpeedScale;
extern u8* g_BattleRootOrderingTable;
extern u8* g_BattleEffectImageActive;


extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern s32 ArchiveCdDataSync(s32 mode);
extern void BattleEffectStepFire(void);
extern void BattleDrawFighterSelection(void* pOt, s32 arg);
extern void BattleDrawTextPrims(void* pOt);
extern void BattleDrawEffectImage(void* pOt, s32 arg1, s32 arg2);
extern void BattleYieldTask(void);
extern void SoundSetAudioManagerTempoScaleWithFade(s32 arg0, s32 arg1, s32 arg2);
extern void BattleEffectFreeResources(void);
extern void BattleClearScreen(s32 arg);
extern void BattleSetScreenMode(s32 arg);
extern void SoundRemoveSedsEntry(s32 arg);
extern void SoundStopAudioManager(s32 arg);
extern void SoundDestroyAudioManager(s32 arg);
extern void BattlePackOptionWord(void);
extern void ChangeGameState(s32 state);
extern void Vsync(s32 mode);
extern void MainLoop(s32 arg);
extern void* BattleCreateObject(void);
extern void* BattleCreateModelPart(void);
extern void BattleSetNodeModelPart(void* pA, void* pB);
extern void BattleAttachModelPart(void* pA, void* pB);
extern void BattleAppendListEntry(void* pList, void* pNode);
extern void* BattleLoadArchiveEntry(s32 arg);
extern void BattleAttachActorPrims(void* pData);
extern s32 BattleCheckActorBelowBreakThreshold(s32 arg0, s32 arg1);
void BattleAddSharedPrim(void);





typedef struct {
    /* 0x0 */ u16 entryIndex;
    /* 0x2 */ u16 pad2;
    /* 0x4 */ s32 buffer;
} Misc10Resource; // Size: 0x8

typedef struct {
    /* 0x00 */ u8 unk00[0x310];
} Misc10Prim; // Size: 0x310

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
} Misc10Point; // Size: 0x4

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 w;
    /* 0x6 */ u16 h;
} Misc10TexRect; // Size: 0x8

typedef struct {
    /* 0x00 */ u8 mode[0x04];
    /* 0x04 */ Misc10Point* crect;
    /* 0x08 */ u8 caddr[0x04];
    /* 0x0C */ Misc10TexRect* prect;
} Misc10TimRects; // Size: 0x10

// The archive header ResolveArchiveEntryPointers relocates before BattleInitViewOriginRing
// and the rest read it: the message strings and the action-row table are the only
// two pointers this unit takes out of it.
typedef struct {
    /* 0x0 */ u32 pointerCount; // ResolveArchiveEntryPointers fixes up this many relative pointers, the two below them
    /* 0x4 */ u8* pMessageStrings;
    /* 0x8 */ BattleActionRow* pActionRows;
} Misc10ArchiveHeader; // Size: 0xC

// The battle texture archive BattleMain decompresses just before it calls the
// TIM loaders; src/battling/main/misc11.c declares the whole 0x94-byte record as
// BattlingTextureArchive and names the entries it loads, and this function takes
// two of the ones it leaves unnamed.
typedef struct {
    /* 0x00 */ s32 pointerCount;
    /* 0x04 */ u_long* unk04[0xD];
    /* 0x38 */ u_long* pQuadTim;
    /* 0x3C */ u_long* unk3C[3];
    /* 0x48 */ u_long* pSpanTim[4];
    /* 0x58 */ u_long* pHudTim[6];
} Misc10TextureArchive; // Size: 0x70, the head of misc11's 0x94-byte archive

extern Misc10Resource g_BattleLoadResources[];
extern Misc10Prim g_BattleSharedPrimBuffer[];

extern s16 g_BattleDebugFlags;
extern s32* g_BattleGridCells;
extern u8* g_BattleMessageStringTable;
extern s32 g_BattleMultiplyNodeMatrices;
extern u16 g_BattleFrameWaitCount;
extern u8 g_BattleIsEventBattle;
extern u8 g_BattleStageLightIndex;
extern u8 g_BattleRubberBandEnabled;

extern s32 g_BattleStateAdvanceRequested;
extern s32 g_BattleSavedScreenMode;
extern s32 g_BattleFrameCounter;
extern s32 g_BattleResultSide;
extern u8 g_BattleMessageWindow[];
extern u16 g_C1ButtonState;
extern u16 g_C2ButtonState;
extern u16 g_C1ButtonStateNewlyPressed;
extern u16 g_C1ButtonStatePressRepeat;
extern s32 g_SoundAudioManager;
extern u8 g_BattleRequestedMode;
extern u8 g_BattlingRequestedStartEntry0;
extern u8 g_BattlingRequestedStartEntry1;
extern u8 g_BattleRequestedMatchCount;
extern u8 g_BattleRequestedDifficultyLevel;
extern s32 g_BattleStartEntry0;
extern s32 g_BattleStartEntry1;
extern void* g_BattleSlotEntryBuffer1;
extern s32 g_BattleFloorOutlineArc;

extern BattleOrderingTablePair* BattleCreateOrderingTablePair(s32 count);
extern BattleLightGroup* BattleCreateLightGroup(BattleOrderingTablePair* pParent);
extern void ModelPartResolvePointers(void* pModelPart);
extern void ArchiveStartStreamQueue(void* pQueue, s32 arg1, s32 arg2);
extern void BattleSetScreenResolution(s32 width, s32 height);
extern void BattleClearLineSlots(void);
extern void ModelSetEnvMapUvTransform(s16 a0, s16 a1, s32 a2, s32 a3);
extern void ControllerSetFrameCallback(void (*pCallback)(void));
extern void FontLoadClut(short xDest, u_short yDest);
extern void SystemTransferPaletteToVRAM(short xDest, short yDest);
extern void BattleInitTextLists(void);
extern void BattleInitOptionDefaults(void);
extern void BattleEffectClearResourcePointers(void);
extern void BattleFreeScreenBuffer(s32 arg);
extern void SoundAddSedsEntry(s32 entryId);
extern s32* SoundCreateAudioManagerOnHeap(void* pData);
extern void SoundPlayAudioManager(s32* pManager, s32 volume, s32 frames);
extern void LZSSDecompress(void* pSrc, void* pDst);
extern void* LZSSHeapDecompress(void* pCompressed, s32 flags);
extern void BattleInitDrawResources(void);
extern void ResolveArchiveEntryPointers(void* pHeader);
extern void BattleBuildFighterList(s32 arg);
extern void BattleInitViewOriginRing(u8* pArchive);
extern void BattleEffectInitTextures(void* pArchive);
extern void BattleLoadTextTimImages(void* pArchive);
extern void BattlingLoadTextureArchive(void* pArchive);
extern void BattleInitHudQuads(Misc10TextureArchive* pArchive);
extern void BattleLoadTextureTimAndPrims(u8* pArchive);
extern void BattleInitSpriteRectTable(void);
extern void BattleInitMessageWindow(void);
extern void BattleFreeNodeTree(void* pNode);
extern void BattleInitTextWindow(void);
extern void BattleEffectInitResources(void);
extern void BattleResetState(void);
extern void SystemStringReset(void* pString);
extern void BattleFreeSpriteArchive(void);
extern void BattleLoadSelectionTextures(s32 entry0, s32 entry1);
extern void BattleInitTutorialMessage(void);
extern s32 BattleIsDefaultTextList(void);
extern void BattleReloadSlotEntries(void);
extern void BattleUpdateTextWindow(void);
extern void ControllerMergeStates(void);
extern void BattleYieldTask(void);
extern void SystemStringUpdateAndDraw(void* pString, void* pOt, s32 arg);
extern void BattleUpdateFight(BattleActor* pActor1, BattleActor* pActor0);
extern void BattleOrbitCameraAroundCombatants(BattleActor* pActor1, BattleActor* pActor0);
extern void BattleUpdateReplay(BattleActor* pActor1, BattleActor* pActor0);
extern void BattleUpdateResultScreen(BattleActor* pActor1, BattleActor* pActor0);
extern void BattleRenderCameraFrame(BattleLightGroup* pScene);
extern void BattleRenderLightGroupFrame(BattleLightGroup* pScene);
extern void BattleUpdateWinnerStatsScreen(BattleLightGroup* pScene);
extern void BattleClearLightGroupOrderingTable(BattleLightGroup* pScene);
extern void BattleUpdateTutorialScreen(void);
extern void BattleUpdateSpinCamera(s32 arg);
extern void SetGeomScreen(long distance);
extern void FontSetColor(s32 red, s32 green, s32 blue);
extern void FontSetPositionsByOffsetClamped(s32 offsetX, s32 offsetY);
extern void BattleSetScreenTileBlack(void);
extern void BattleSetScreenTileGrey(void);
extern void BattleClearAndQueueActorPrims(BattleLightGroup* pScene);
extern char BattleResetForNextRound(void);
extern void BattleEffectUploadClut(CVECTOR* pColor0, CVECTOR* pColor1);
extern void BattleInitActor(BattleActor* pActor, BattleModelBlock* pData, s32 side);

extern void BattleSetTpageAndClut(s16 x, s16 y, s16 clutX, s16 clutY);
extern void BattleClearTpageAndClut(void);
extern void* BattleRelocateBlockPointers(void* pData);
extern BattleModelNode* BattleCreateModelTree(BattleModelBlock* pBlock);
extern u8* BattleSetActorSoundTable(BattleActor* pActor);

s32 BattleQueueActorPrims(BattleLightGroup* pGroup) {
    BattleOrderingTablePair* pWork = pGroup->pOrderingTables;

    BattleDrawEffectImage(&pWork->pOt[g_BattleDrawBufferIndex][2], 0xC0, 0);
    BattleDrawTextPrims(&pWork->pOt[g_BattleDrawBufferIndex][1]);
    BattleAttachActorPrims(pWork);
    BattleAddSharedPrim();
    return 0;
}

void BattleDrawEffectFrame(void) {
    if (g_BattleEffectFrameTimer != 0) {
        BattleEffectStepFire();
        BattleDrawFighterSelection(g_BattleRootOrderingTable, 0);
        BattleDrawTextPrims(g_BattleRootOrderingTable);
        BattleDrawEffectImage(g_BattleRootOrderingTable, 0xC0, 1);
        BattleYieldTask();
    }
}

void BattleUpdateEffectTimer(void) {
    s16 timer;

    timer = g_BattleEffectFrameTimer;
    if (timer != 0) {
        timer = timer - 4;
        g_BattleEffectFrameTimer = timer;
        if (timer <= 0) {
            g_BattleEffectFrameTimer = 0;
            g_BattleEffectImageActive = 0;
            SoundSetAudioManagerTempoScaleWithFade(g_BattlingAudioManager, 0x100, 0);
            g_BattleMotionSpeedScale = 0x100;
            BattleEffectFreeResources();
        } else {
            BattleDrawEffectImage(g_BattleRootOrderingTable, timer, 1);
        }
    } else {
        g_BattleEffectImageActive = 0;
    }
}

void BattleActorCreateRotatedPart(BattleActor* pActor) {
    BattleModelNode* pParent;
    BattleModelNode* pNode;
    BattleModelPart* pModelPart;

    pParent = pActor->pModelNode->payload.pModel->pNodes[12];
    pNode = BattleCreateObject();
    pModelPart = BattleCreateModelPart();
    BattleSetNodeModelPart(pNode, pModelPart);
    BattleAttachModelPart(pModelPart, g_BattleRotatedPartModel);
    BattleAppendListEntry(pParent, pNode);
    pNode->rotation.vy = BATTLE_ANGLE_THREE_QUARTER_TURN;
    pNode->rotation.vx = 0;
    pNode->rotation.vz = BATTLE_ANGLE_QUARTER_TURN;
}

void BattleInitActor(BattleActor* pActor, BattleModelBlock* pData, s32 side) {
    RECT rect;
    BattleActorScript* pScript;
    BattleActionSlot* pActions;
    BattleModelNode* pObject;
    void* pBuf; // the model tree, then the mirrored image
    u8* pSrc;
    u8* pRead;
    s32 col;
    s32 i;
    u8* pDst;

    ((ActorFlagBits*)&pActor->flags)->side = side;
    if (side != 0) {
        BattleSetTpageAndClut(0x380, 0, 0, 0x1FE);
        pActor->pTarget = &g_BattleActor1;
    } else {
        BattleSetTpageAndClut(0x3C0, 0, 0, 0x1FF);
        pActor->pTarget = &g_BattleActor0;
    }
    BattleRelocateBlockPointers(pData);
    pBuf = BattleCreateModelTree(pData);
    pObject = BattleCreateObject();
    pActor->pObject = pObject;
    BattleAppendListEntry(pObject, pBuf);
    pActor->pModelNode = pBuf;
    pActor->pActionRow = &g_BattleFighterActionRows[pActor->typeId];
    pActor->typeFlags = 0;
    switch (pActor->typeId) {
    case 36:
    case 37:
        pActor->typeFlags |= 1;
    case 38:
        pActor->typeFlags |= 2;
        break;
    case 3:
    case 14:
    case 27:
    case 34:
    case 35:
    case 39:
    case 41:
    case 42:
        pActor->typeFlags |= 4;
        break;
    case 13:
        BattleClearTpageAndClut();
        BattleActorCreateRotatedPart(pActor);
        break;
    }
    BattleSetActorSoundTable(pActor);
    pScript = pData->pScript;
    pActor->pScript = pScript;
    pActor->pPartTimings = pData->pPartTimings;
    pActions = pData->pActions;
    pActor->pModelScriptOffsets = (s16*)&pScript[1];
    pActor->pActions = pActions;
    pActor->pHiddenPartIndices = (u8*)(pScript->hiddenPartIndicesOffset + (s32)pScript);
    pActor->hiddenPartCount = pScript->hiddenPartCount;
    pActor->effectColor.r = pScript->effectColorR;
    pActor->effectColor.g = pScript->effectColorG;
    pActor->effectColor.b = pScript->effectColorB;
    pActor->flaggedActionCount = 0;
    pActor->unflaggedActionCount = 0;
    for (i = 0; i < BATTLE_ACTION_SLOT_COUNT; i++) {
        if (pActor->pActionRow->actionPercents[i] != 0) {
            if (pActor->pActions[i].flags != 0) {
                pActor->flaggedActionCount++;
            } else {
                pActor->unflaggedActionCount++;
            }
        }
    }
    rect.x = 0;
    rect.y = side + 0x1F6;
    rect.w = 0x100;
    rect.h = 1;
    LoadImage(&rect, (u_long*)pData->pImage);
    rect.x = side * 0x10 + 0x380;
    rect.y = 0x100;
    rect.w = 0xB;
    rect.h = 0x16;
    if (side != 0) {
        LoadImage(&rect, (u_long*)(pData->pImage + 0x200));
    } else {
        pSrc = pData->pImage + 0x200;
        pBuf = HeapAlloc(0x1E4, 0);
        pDst = pBuf;
        for (i = 0; i < 0x16; i++) {
            for (col = 0; col < 0x16; col++) {
                *pDst++ = pSrc[0x15 - col];
            }
            pSrc += 0x16;
        }
        LoadImage(&rect, (u_long*)pBuf);
        HeapDelayedFree(pBuf, 1);
    }
    rect.x = 0x3A0;
    rect.y = side * 8 + 0x100;
    rect.w = 0x10;
    rect.h = 8;
    LoadImage(&rect, (u_long*)(pData->pImage + 0x3E4));
}






void BattleUpdateEffectImage(void) {
    if (g_BattleEffectImageActive != NULL && (g_PlayTimeVBlanks & 0x1)) {
        BattleEffectStepFire();
    }
}

void BattleSetBothSidesCom(void) {
    g_BattleControlFlags &= ~BATTLE_CONTROL_FLAG_USER;
    BattleClearScreen(0);
    BattleSetScreenMode(5);
    g_BattleOptionBytes.player2ComControlled = 1;
    g_BattleOptionBytes.player1ComControlled = 1;
    g_BattleMode = 6;
}

void BattleSetBothSidesUser(void) {
    u8 flags = g_BattleControlFlags;

    g_BattleOptionBytes.player2ComControlled = 0;
    g_BattleOptionBytes.player1ComControlled = 0;
    g_BattleControlFlags = flags | BATTLE_CONTROL_FLAG_USER;
}

void BattleLoadSlotEntry(s32 slot, s32 entryId) {
    if (slot != 0) {
        g_BattleActor0.typeId = entryId;
    } else {
        g_BattleActor1.typeId = entryId;
    }
    if (g_BattleSlotEntryBuffers[slot] != NULL) {
        HeapFree(g_BattleSlotEntryBuffers[slot]);
        g_BattleSlotEntryBuffers[slot] = NULL;
    }
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ENTRIES, 1);
    g_BattleSlotEntryBuffers[slot] = BattleLoadArchiveEntry(entryId + 2);
    ArchiveSetIndex(ARCHIVE_DIR_BATTLE_ENTRIES, 0);
}

void BattleFreeSlotEntry(s32 slot) {
    ArchiveCdDataSync(0);
    if (g_BattleSlotEntryBuffers[slot] != NULL) {
        HeapFree(g_BattleSlotEntryBuffers[slot]);
        g_BattleSlotEntryBuffers[slot] = NULL;
    }
}

void BattleAllocResourceBuffer(Misc10Resource* pResource, u_int allocFlags) {
    pResource->buffer = (s32)HeapAlloc(ArchiveDecodeAlignedSize(pResource->entryIndex), allocFlags);
}

void BattleReturnToMainLoop(void) {
    SoundRemoveSedsEntry(g_BattleSedsEntryId);
    if (g_BattleAudioManagerEnabled != 0) {
        SoundStopAudioManager(g_BattlingAudioManager);
        SoundDestroyAudioManager(g_BattlingAudioManager);
    }
    BattlePackOptionWord();
    ChangeGameState(1);
    DrawSync(0);
    Vsync(2);
    g_BattleTransitionFlag = 1;
    MainLoop(0);
}

s32 BattleCheckModeOver(void) {
    s32 result = 0;

    if (g_BattleScreenMode == 5 || g_BattleScreenMode == 7) {
        result = 1;
    } else if (g_BattleScreenMode == 1 && g_BattleMode == 4 && g_BattleTransitionFlag == 0) {
        result = 1;
    }
    return result;
}



s32 BattleMain(void) {
    BattleLightGroup* pScene;
    Misc10ArchiveHeader* pArchive;
    Misc10Resource* pRes;
    u8* pBuf;
    u8* pAudioBlock;
    s32 state;
    s32 idleTimer;
    s32 holdFrames;
    u8 count;

    g_BattleDebugFlags = 0;
    g_BattleControlFlags |= BATTLE_CONTROL_FLAG_USER;
    g_BattleGridCells = HeapAlloc(BATTLE_GRID_CELLS_SIZE, 0);
    pScene = BattleCreateLightGroup(BattleCreateOrderingTablePair(BATTLE_ORDERING_TABLE_SIZE));
    ModelPartResolvePointers(g_BattleRotatedPartModel);
    pRes = g_BattleLoadResources;
    BattleAllocResourceBuffer(&pRes[0], 0);
    BattleAllocResourceBuffer(&pRes[1], 0);
    BattleAllocResourceBuffer(&pRes[2], 1);
    BattleAllocResourceBuffer(&pRes[3], 1);
    BattleAllocResourceBuffer(&pRes[4], 1);
    ArchiveStartStreamQueue(pRes, 0, 0);
    g_BattleSedsEntryId = g_BattleLoadResources[1].buffer;
    pAudioBlock = (u8*)g_BattleLoadResources[0].buffer;
    BattleSetScreenResolution(0x140, 0xDA);
    BattleClearLineSlots();
    ModelSetEnvMapUvTransform(1, 1, 0x40, 0x40);
    g_BattleEffectImageActive = NULL;
    ControllerSetFrameCallback(BattleUpdateEffectImage);
    FontLoadClut(0x7FFF, 0x8000);
    SystemTransferPaletteToVRAM(0x140, 0xFF);
    BattleInitTextLists();
    BattleInitOptionDefaults();
    BattleEffectClearResourcePointers();
    g_BattleSlotEntryBuffer1 = NULL;
    g_BattleSlotEntryBuffers[0] = NULL;
    g_BattleActor0.pObject = NULL;
    g_BattleActor1.pObject = NULL;
    BattleFreeScreenBuffer(1);
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_BattleSedsEntryId);
    if (g_BattleAudioManagerEnabled == 0) {
        goto sharedAudioManager;
    }
    g_BattlingAudioManager = SoundCreateAudioManagerOnHeap(pAudioBlock);
    SoundPlayAudioManager(g_BattlingAudioManager, 0x7F, 0);
    goto audioManagerReady;

screenRelease:
    g_C1ButtonStateNewlyPressed = 0;
    g_C1ButtonStatePressRepeat = 0;
    BattleSetBothSidesUser();
    g_BattleFrameWaitCount = 0;
    BattleSetScreenTileBlack();
    BattleYieldTask();
    goto reinit;

sharedAudioManager:
    g_BattlingAudioManager = g_SoundAudioManager;

audioManagerReady:
    LZSSDecompress((void*)g_BattleLoadResources[3].buffer, g_BattleGridCells);
    HeapFree((void*)g_BattleLoadResources[3].buffer);
    BattleInitDrawResources();
    pArchive = LZSSHeapDecompress((void*)g_BattleLoadResources[2].buffer, 0);
    HeapFree((void*)g_BattleLoadResources[2].buffer);
    ResolveArchiveEntryPointers(pArchive);
    g_BattleMessageStringTable = pArchive->pMessageStrings;
    g_BattleFighterActionRows = pArchive->pActionRows;
    BattleBuildFighterList(g_BattleTransitionFlag == 1);
    pArchive = LZSSHeapDecompress((void*)g_BattleLoadResources[4].buffer, 1);
    HeapFree((void*)g_BattleLoadResources[4].buffer);
    ResolveArchiveEntryPointers(pArchive);
    BattleInitViewOriginRing((u8*)pArchive);
    BattleEffectInitTextures(pArchive);
    BattleLoadTextTimImages(pArchive);
    BattlingLoadTextureArchive(pArchive);
    BattleInitHudQuads((Misc10TextureArchive*)pArchive);
    BattleLoadTextureTimAndPrims((u8*)pArchive);
    HeapFree(pArchive);
    BattleInitSpriteRectTable();
    BattleInitMessageWindow();
    BattleYieldTask();
    g_BattleMultiplyNodeMatrices = 0;

reinit:
    HeapFreeAllDelayedBlocks();
    idleTimer = BATTLE_IDLE_TIMEOUT;
    BattleFreeNodeTree(g_BattleActor1.pObject);
    BattleFreeNodeTree(g_BattleActor0.pObject);
    HeapFreeAllDelayedBlocks();
    BattleInitTextWindow();
    g_BattleEffectFrameTimer = 0xFF;
    g_BattleEffectImageActive = NULL;
    BattleEffectInitResources();
    BattleResetState();
    SystemStringReset(g_BattleMessageWindow);
    g_BattleScreenMode = -1;
    g_BattleIsEventBattle = 0;
    g_BattleStageLightIndex = 0;
    if (g_BattleTransitionFlag == 1) {
        g_BattleFrameWaitCount = 0;
        state = 0;
        goto runLoop;
    }
    state = 2;
    if (g_BattleTransitionFlag == state) {
        g_BattleIsEventBattle = 1;
        g_BattleRubberBandEnabled = 0;
    }
    g_BattleOptionBytes.difficultyLevel = g_BattleRequestedDifficultyLevel;
    g_BattleOptionBytes.matchCount = g_BattleRequestedMatchCount;
    g_BattleTransitionFlag = 0;
    BattleFreeSpriteArchive();
    g_BattleStartEntry0 = g_BattlingRequestedStartEntry0;
    g_BattleStartEntry1 = g_BattlingRequestedStartEntry1;
    g_BattleOptionBytes.player1ComControlled = 0;
    switch (g_BattleRequestedMode) {
    case 0:
        g_BattleOptionBytes.player2ComControlled = 1;
        BattleSetScreenMode(1);
        g_BattleMode = 1;
        BattleLoadSelectionTextures(g_BattleStartEntry0, g_BattleStartEntry1);
        if (g_BattleStartEntry1 == 5) {
            g_BattleStageLightIndex = 1;
        }
        break;
    case 1:
        g_BattleOptionBytes.player2ComControlled = 1;
        BattleSetScreenMode(1);
        g_BattleMode = 4;
        break;
    case 2:
        g_BattleOptionBytes.player2ComControlled = 0;
        BattleSetScreenMode(7);
        g_BattleMode = 5;
        BattleInitTutorialMessage();
        break;
    }
    BattleLoadSlotEntry(0, g_BattleStartEntry0);
    state = 1;
    BattleLoadSlotEntry(1, g_BattleStartEntry1);
    g_BattleStateAdvanceRequested = 0;
    g_BattleFrameWaitCount = 2;

runLoop:
    if (BattleCheckModeOver()) {
        ArchiveCdDataSync(0);
        state = 10;
    }
    while (state != 10) {
        if ((g_C1ButtonState & ~1) != 0 || (g_C2ButtonState & ~1) != 0) {
            idleTimer = BATTLE_IDLE_TIMEOUT;
        }
        if ((g_C1ButtonState & 1) != 0 && BattleIsDefaultTextList() != 0) {
            holdFrames++;
            if (holdFrames == BATTLE_IDLE_HOLD_COUNT) {
                idleTimer = 0;
            }
        } else {
            holdFrames = 0;
        }
        if (idleTimer != 0) {
            idleTimer--;
        } else if (g_BattleEffectFrameTimer != 0) {
            BattleReloadSlotEntries();
            g_BattleEffectFrameTimer = 0;
            ArchiveCdDataSync(0);
            BattleSetBothSidesCom();
            goto done;
        }
        BattleClearLightGroupOrderingTable(pScene);
        switch (state) {
        case 0:
            BattleUpdateTextWindow();
            if (g_BattleStateAdvanceRequested != 0) {
                g_BattleFrameWaitCount = 2;
                state = 1;
            }
            if ((g_BattleFrameCounter & 1) != 0) {
                BattleEffectStepFire();
            }
            break;
        case 1:
            ControllerMergeStates();
            if (BattleCheckModeOver() == 0) {
                BattleEffectStepFire();
                BattleDrawFighterSelection(g_BattleRootOrderingTable, 0);
            }
            if (ArchiveCdDataSync(1) == 0) {
                state = 10;
            }
            break;
        }
        BattleQueueActorPrims(pScene);
        BattleYieldTask();
    }

done:
    g_BattleFrameWaitCount = 0;
    if (BattleCheckModeOver()) {
        g_BattleEffectFrameTimer = 0;
        g_BattleEffectImageActive = NULL;
        BattleEffectFreeResources();
        BattleFreeSpriteArchive();
    }
    pBuf = LZSSHeapDecompress(g_BattleSlotEntryBuffers[0], 0);
    HeapFree(g_BattleSlotEntryBuffers[0]);
    g_BattleSlotEntryBuffers[0] = pBuf;
    BattleDrawEffectFrame();
    pBuf = LZSSHeapDecompress(g_BattleSlotEntryBuffer1, 0);
    HeapFree(g_BattleSlotEntryBuffer1);
    g_BattleSlotEntryBuffer1 = pBuf;
    BattleDrawEffectFrame();
    BattleInitActor(&g_BattleActor1, (BattleModelBlock*)g_BattleSlotEntryBuffers[0], 0);
    BattleDrawEffectFrame();
    BattleInitActor(&g_BattleActor0, (BattleModelBlock*)g_BattleSlotEntryBuffer1, 1);
    BattleDrawEffectFrame();
    BattleEffectUploadClut(&g_BattleActor1.effectColor, &g_BattleActor0.effectColor);
    BattleSetScreenTileGrey();
    if (g_BattleEffectFrameTimer != 0) {
        g_BattleEffectImageActive = (u8*)1;
        SoundSetAudioManagerTempoScaleWithFade(g_BattlingAudioManager, 0x158, 0);
        g_BattleMotionSpeedScale = 0x200;
    }
    g_BattleResultSide = 2;

newRound:
    BattleResetForNextRound();
    g_BattleActor1.position.vx = 0x3E80;
    g_BattleActor1.position.vy = 0;
    g_BattleActor1.position.vz = 0x3F80;
    g_BattleActor0.position.vx = 0x4080;
    g_BattleActor0.position.vy = 0;
    g_BattleActor0.position.vz = 0x3F80;
    for (;;) {
        FontSetColor(0, 0xFF, 0);
        g_BattleFrameWaitCount = 2;
        g_BattleFloorOutlineArc = 0;
        g_BattleSavedScreenMode = g_BattleScreenMode;
        BattleUpdateEffectTimer();
        SystemStringUpdateAndDraw(g_BattleMessageWindow, g_BattleRootOrderingTable, g_BattleDrawBufferIndex);
        switch (g_BattleSavedScreenMode) {
        case 1:
            BattleUpdateFight(&g_BattleActor1, &g_BattleActor0);
            SetGeomScreen(0xC0);
            if (g_BattleScreenMode == 1) {
                BattleOrbitCameraAroundCombatants(&g_BattleActor1, &g_BattleActor0);
            }
            BattleRenderCameraFrame(pScene);
            break;
        case 6:
            BattleUpdateWinnerStatsScreen(pScene);
            break;
        case 7:
            BattleUpdateTutorialScreen();
            SetGeomScreen(0xC0);
            BattleRenderCameraFrame(pScene);
            if (g_BattleScreenMode == 3) {
                g_BattleFrameWaitCount = 0;
                BattleYieldTask();
                goto case3;
            }
            break;
        case 4:
            SetGeomScreen(0x800);
            BattleUpdateReplay(&g_BattleActor1, &g_BattleActor0);
            if (g_BattleScreenMode != 8) {
                BattleUpdateSpinCamera(1);
                g_BattleFloorOutlineArc = 1;
            }
            BattleRenderCameraFrame(pScene);
            break;
        case 8:
            SetGeomScreen(0x200);
            BattleUpdateResultScreen(&g_BattleActor1, &g_BattleActor0);
            BattleRenderCameraFrame(pScene);
            break;
        case 0:
            BattleUpdateTextWindow();
            BattleClearAndQueueActorPrims(pScene);
            g_BattleFrameWaitCount = 0;
            break;
        case 5:
            ControllerMergeStates();
            if (g_C1ButtonStateNewlyPressed != 0) {
                goto screenRelease;
            }
            BattleUpdateFight(&g_BattleActor1, &g_BattleActor0);
            SetGeomScreen(0xC0);
            BattleOrbitCameraAroundCombatants(&g_BattleActor1, &g_BattleActor0);
            BattleRenderLightGroupFrame(pScene);
            break;
        case3:
        case 3:
            if (g_BattleTransitionFlag == 0) {
                BattleReturnToMainLoop();
            }
            BattleSetScreenTileBlack();
            goto reinit;
        case 2:
            count = g_BattleOptionBytes.matchCount;
            if (count == 0) {
                goto romMatchOver;
            }
            if (g_BattleActor1.downCount == count) {
                count = g_BattleOptionBytes.player1ComControlled;
            } else if (g_BattleActor0.downCount == count) {
                count = g_BattleOptionBytes.player2ComControlled;
            } else {
                goto romMatchOver;
            }
            if (count != 0) {
                goto case3;
            }
            BattleSetScreenMode(6);
            break;
        romMatchOver:
            BattleSetScreenMode(1);
            goto newRound;
        }
        FontSetPositionsByOffsetClamped(0x9E, 0);
        FontSetColor(0xFF, 0xFF, 0);
        BattleYieldTask();
    }

}







void BattleCopyVertexOffsetAdd(u16* pSrc, u16* pDst) {
    pDst[0] = pSrc[0] + 0x18;
    pDst[1] = pSrc[1] + 0x6;
    pDst[0] += 0x4F;
}

void BattleCopyVertexOffsetFlip(u16* pSrc, u16* pDst) {
    pDst[0] = 0x8B - pSrc[0];
    pDst[1] = 0x20 - pSrc[1];
    pDst[0] += 0x4F;
}

void BattleSetVertexXForFlipped(s32 isFlipped, s16* pDst, s32 value) {
    if (isFlipped != 0) {
        *pDst = 0xDA - value;
    } else {
        *pDst = 0x67 + value;
    }
}

void BattleSetVertexYForFlipped(s32 isFlipped, s16* pDst, s32 value) {
    if (isFlipped != 0) {
        *pDst = 0x20 - value;
    } else {
        *pDst = 0x6 + value;
    }
}

// Packet word store, as include/system/font.h's setXY0Fast / setUV0Fast family.
#define Misc10SetXY0(p, _x0, _y0) *(s32*)&(p)->x0 = (_x0) | ((_y0) << 0x10)
#define Misc10SetXY1(p, _x1, _y1) *(s32*)&(p)->x1 = (_x1) | ((_y1) << 0x10)
#define Misc10SetXY2(p, _x2, _y2) *(s32*)&(p)->x2 = (_x2) | ((_y2) << 0x10)
#define Misc10SetXY3(p, _x3, _y3) *(s32*)&(p)->x3 = (_x3) | ((_y3) << 0x10)
#define Misc10SetUV0(p, _u0, _v0) *(u16*)&(p)->u0 = (_u0) | ((_v0) << 0x8)
#define Misc10SetRGBC(p, _r0, _g0, _b0, _code) \
    *(s32*)&(p)->r0 = (_r0) | ((_g0) << 0x8) | ((_b0) << 0x10) | ((_code) << 0x18)

// The two 0x310-byte gauge draw environments that src/battling/main/misc11.c's
// BattleInitDrawEnvPair fills through BattleInitGaugeEnv and then swaps between. Every
// entry is a GPU packet template: the DMA word count in tag byte 3, the colour and
// primitive code word, then the vertex pairs the offset table g_BattleGaugeVertexOffsets fills in.
typedef struct {
    /* 0x00 */ u8 pad00[0x3];
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r0, g0, b0, code;
    /* 0x08 */ u16 x0, y0;
    /* 0x0C */ u16 x1, y1;
    /* 0x10 */ u16 x2, y2;
    /* 0x14 */ u16 x3, y3;
} Misc10Quad; // Size: 0x18

// A gauge segment: the same packet with three vertex pairs.
typedef struct {
    /* 0x00 */ u8 pad00[0x3];
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r0, g0, b0, code;
    /* 0x08 */ u16 x0, y0;
    /* 0x0C */ u16 x1, y1;
    /* 0x10 */ u16 x2, y2;
} Misc10Triangle; // Size: 0x14

// A background quad followed by the dummy word setLineF4 stamps: the init code
// gives each one len 6 and code 0x4C (a four-point line), then MargePrim joins
// them in pairs.
typedef struct {
    /* 0x00 */ Misc10Quad quad;
    /* 0x18 */ u32 pad;
} Misc10BackgroundQuad; // Size: 0x1C

typedef struct {
    /* 0x000 */ DR_TPAGE tpage[2];
    /* 0x010 */ Misc10BackgroundQuad background[4];
    /* 0x080 */ Misc10Quad barPrim[6];
    /* 0x110 */ DR_TPAGE barTpage;
    /* 0x118 */ Misc10Quad barFront[6];
    /* 0x1A8 */ Misc10Quad barBack[6];
    /* 0x238 */ Misc10Triangle gauge[3];
    /* 0x274 */ Misc10Triangle gaugeMirror[3];
    /* 0x2B0 */ Misc10Quad meter[4];
} Misc10GaugeEnv; // Size: 0x310

// The vertex offsets the packets above are filled from: eight halfword pairs.
extern u16 g_BattleGaugeVertexOffsets[];

void BattleInitGaugeEnv(Misc10GaugeEnv* pEnv) {
    s32 i;

    SetDrawTPage(&pEnv->tpage[0], 0, 1, (u16)GetTPage(0, 2, 0, 0));
    SetDrawTPage(&pEnv->tpage[1], 0, 0, (u16)GetTPage(0, 1, 0, 0));

    pEnv->background[0].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[0].quad, 0, 0, 0, 0x4C);
    pEnv->background[0].pad = 0x55555555;
    pEnv->background[1].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[1].quad, 0, 0, 0, 0x4C);
    pEnv->background[1].pad = 0x55555555;
    pEnv->background[2].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[2].quad, 0, 0, 0, 0x4C);
    pEnv->background[2].pad = 0x55555555;
    pEnv->background[3].quad.len = 6;
    Misc10SetRGBC(&pEnv->background[3].quad, 0, 0, 0, 0x4C);
    pEnv->background[3].pad = 0x55555555;

    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0], &pEnv->background[0].quad.x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[2], &pEnv->background[0].quad.x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[4], &pEnv->background[0].quad.x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->background[0].quad.x3);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->background[1].quad.x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[8], &pEnv->background[1].quad.x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xA], &pEnv->background[1].quad.x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0], &pEnv->background[1].quad.x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0], &pEnv->background[2].quad.x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[2], &pEnv->background[2].quad.x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[4], &pEnv->background[2].quad.x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->background[2].quad.x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->background[3].quad.x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[8], &pEnv->background[3].quad.x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xA], &pEnv->background[3].quad.x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0], &pEnv->background[3].quad.x3);

    MargePrim(&pEnv->background[0], &pEnv->background[1]);
    MargePrim(&pEnv->background[2], &pEnv->background[3]);

    pEnv->background[0].quad.x0 = 0x1D;
    pEnv->background[2].quad.x0 = 0x121;

    pEnv->barPrim[0].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[0], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[1].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[1], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[2].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[2], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[3].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[3], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[4].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[4], 0xFF, 0, 0, 0x28);
    pEnv->barPrim[5].len = 5;
    Misc10SetRGBC(&pEnv->barPrim[5], 0xFF, 0, 0, 0x28);

    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0], &pEnv->barPrim[0].x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[0].x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xA], &pEnv->barPrim[0].x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[0].x3);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[1].x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[1].x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[1].x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[1].x3);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[2].x0);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[2], &pEnv->barPrim[2].x1);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[2].x2);
    BattleCopyVertexOffsetAdd(&g_BattleGaugeVertexOffsets[4], &pEnv->barPrim[2].x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0], &pEnv->barPrim[3].x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[3].x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xA], &pEnv->barPrim[3].x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[3].x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xE], &pEnv->barPrim[4].x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[4].x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[8], &pEnv->barPrim[4].x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[4].x3);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[0xC], &pEnv->barPrim[5].x0);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[2], &pEnv->barPrim[5].x1);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[6], &pEnv->barPrim[5].x2);
    BattleCopyVertexOffsetFlip(&g_BattleGaugeVertexOffsets[4], &pEnv->barPrim[5].x3);

    SetDrawTPage(&pEnv->barTpage, 0, 1, (u16)GetTPage(0, 1, 0, 0));
    BattleCopyWords(&pEnv->barFront[0], &pEnv->barPrim[0], 0x90);
    BattleCopyWords(&pEnv->barBack[0], &pEnv->barPrim[0], 0x90);

    for (i = 0; i < 6; i++) {
        pEnv->barFront[i].len = 5;
        Misc10SetRGBC(&pEnv->barFront[i], 0x60, 0x60, 0x80, 0x28);
    }
    for (i = 0; i < 6; i++) {
        pEnv->barBack[i].len = 5;
        Misc10SetRGBC(&pEnv->barBack[i], 0xFF, 0, 0, 0x28);
    }

    Misc10SetXY0(&pEnv->gauge[0], 0x14, 0x20);
    Misc10SetXY1(&pEnv->gauge[0], 0x1C, 0x20);
    Misc10SetXY2(&pEnv->gauge[0], 0x1C, 0x28);
    Misc10SetXY0(&pEnv->gauge[1], 0x13, 0x20);
    Misc10SetXY1(&pEnv->gauge[1], 0x13, 0x29);
    Misc10SetXY2(&pEnv->gauge[1], 0x1B, 0x29);
    Misc10SetXY0(&pEnv->gauge[2], 0x13, 0x32);
    Misc10SetXY1(&pEnv->gauge[2], 0x13, 0x2A);
    Misc10SetXY2(&pEnv->gauge[2], 0x1B, 0x2A);

    // Six iterations: retail's own loop writes three mirrored segments past the
    // end of the array, into the empty meter slots below it.
    for (i = 0; i < 6; i++) {
        pEnv->gaugeMirror[i].y0 = pEnv->gauge[i].y0;
        pEnv->gauge[i].len = 4;
        Misc10SetRGBC(&pEnv->gauge[i], 0, 0xFF, 0, 0x20);
        pEnv->gaugeMirror[i].len = 4;
        Misc10SetRGBC(&pEnv->gaugeMirror[i], 0, 0xFF, 0, 0x20);
        pEnv->gaugeMirror[i].y1 = pEnv->gauge[i].y1;
        pEnv->gaugeMirror[i].y2 = pEnv->gauge[i].y2;
        pEnv->gaugeMirror[i].x0 = 0x140 - pEnv->gauge[i].x0;
        pEnv->gaugeMirror[i].x1 = 0x140 - pEnv->gauge[i].x1;
        pEnv->gaugeMirror[i].x2 = 0x140 - pEnv->gauge[i].x2;
    }

    Misc10SetRGBC(&pEnv->meter[0], 0, 0, 0, 0x28);
    Misc10SetRGBC(&pEnv->meter[1], 0, 0, 0, 0x28);
    pEnv->meter[0].len = 5;
    pEnv->meter[1].len = 5;
    pEnv->meter[2].len = 5;
    pEnv->meter[0].x1 = 0x63;
    pEnv->meter[0].x3 = 0x5E;
    pEnv->meter[0].y0 = pEnv->meter[0].y1 = 9;
    pEnv->meter[0].y2 = pEnv->meter[0].y3 = 0x14;
    pEnv->meter[0].x0 = pEnv->meter[0].x2 = 0x1E;
    pEnv->meter[1].x0 = pEnv->meter[1].x2 = 0x122;
    pEnv->meter[1].x1 = 0xE3;
    pEnv->meter[1].x3 = 0xDE;
    pEnv->meter[1].y0 = pEnv->meter[1].y1 = 0x13;
    pEnv->meter[1].y2 = pEnv->meter[1].y3 = 0x1E;
    pEnv->gaugeMirror[1].y0--;
    pEnv->gaugeMirror[1].x2--;
    Misc10SetRGBC(&pEnv->meter[2], 0xFF, 0, 0, 0x28);
    Misc10SetXY0(&pEnv->meter[2], 6, 0x32);
    Misc10SetXY1(&pEnv->meter[2], 0xA, 0x36);
    Misc10SetXY2(&pEnv->meter[2], 6, 0x4C);
    Misc10SetXY3(&pEnv->meter[2], 0xA, 0x48);
    pEnv->meter[3].len = 5;
    Misc10SetRGBC(&pEnv->meter[3], 0xFF, 0, 0, 0x28);
    Misc10SetXY0(&pEnv->meter[3], 0x13A, 0x32);
    Misc10SetXY1(&pEnv->meter[3], 0x136, 0x36);
    Misc10SetXY2(&pEnv->meter[3], 0x13A, 0x4C);
    Misc10SetXY3(&pEnv->meter[3], 0x136, 0x48);
}











void BattleBuildTexturedQuad(Misc10TimRects* pTim, s32 x, s32 y, POLY_FT4* pPoly, s32 texDepth) {
    s32 texelsPerWord;
    s32 right;

    switch (texDepth) {
    case BATTLE_TEX_DEPTH_4BIT:
        texelsPerWord = 4;
        break;
    case BATTLE_TEX_DEPTH_8BIT:
        texelsPerWord = 2;
        break;
    case BATTLE_TEX_DEPTH_16BIT:
        texelsPerWord = 1;
        break;
    }

    setlen(pPoly, 9);
    pPoly->code = 0x2D;
    pPoly->clut = GetClut(pTim->crect->x, pTim->crect->y);
    pPoly->tpage = GetTPage(texDepth, 0, pTim->prect->x, pTim->prect->y);
    pPoly->x0 = pPoly->x2 = x;
    right = x + pTim->prect->w * texelsPerWord;
    if (texelsPerWord == 2) {
        pPoly->x3 = right + 1;
    } else {
        pPoly->x3 = right;
    }
    pPoly->y0 = pPoly->y1 = y;
    pPoly->x1 = pPoly->x3 = pPoly->x3;
    pPoly->y2 = pPoly->y3 = y + pTim->prect->h;
    pPoly->u0 = pPoly->u2 = pTim->prect->x * texelsPerWord;
    pPoly->u1 = pPoly->u3 = (pTim->prect->x + pTim->prect->w) * texelsPerWord;
    pPoly->v0 = pPoly->v1 = pTim->prect->y;
    pPoly->v2 = pPoly->v3 = pTim->prect->y + pTim->prect->h;
    pPoly[1] = pPoly[0];
}


void BattleBuildFlippedTexturedQuad(Misc10TimRects* pTim, s32 x, s32 y, POLY_FT4* pPoly, s32 texDepth) {
    s32 texelsPerWord;

    switch (texDepth) {
    case BATTLE_TEX_DEPTH_4BIT:
        texelsPerWord = 4;
        break;
    case BATTLE_TEX_DEPTH_8BIT:
        texelsPerWord = 2;
        break;
    case BATTLE_TEX_DEPTH_16BIT:
        texelsPerWord = 1;
        break;
    }

    setlen(pPoly, 9);
    pPoly->code = 0x2D;
    pPoly->clut = GetClut(pTim->crect->x, pTim->crect->y);
    pPoly->tpage = GetTPage(texDepth, 0, pTim->prect->x, pTim->prect->y);
    pPoly->x0 = pPoly->x2 = x + pTim->prect->w * texelsPerWord;
    pPoly->x1 = pPoly->x3 = x;
    pPoly->u0 = pPoly->u2 = pTim->prect->x * texelsPerWord - 1;
    pPoly->u1 = pPoly->u3 = (pTim->prect->x + pTim->prect->w) * texelsPerWord - 1;
    pPoly->y0 = pPoly->y1 = y;
    pPoly->y2 = pPoly->y3 = y + pTim->prect->h;
    pPoly->v0 = pPoly->v1 = pTim->prect->y;
    pPoly->v2 = pPoly->v3 = pTim->prect->y + pTim->prect->h;
    pPoly[1] = pPoly[0];
}

extern POLY_FT4 g_BattleHudQuads[16];
extern DR_TPAGE g_BattleHudTpagePrims[4];
extern u8 g_BattleHudClut[];
extern u8 g_BattleBarTexV;
extern u8 g_BattleMirroredBarTexV;

void BattleInitHudQuads(Misc10TextureArchive* pArchive) {
    TIM_IMAGE tim;
    RECT rect;
    s16* pClut;
    POLY_FT4* pPoly;

    OpenTIM(pArchive->pHudTim[0]);
    ReadTIM(&tim);
    pClut = (s16*)tim.caddr;
    pClut[0] = 0;
    pClut[1] = -0x8000;
    LoadImage(tim.crect, tim.caddr);
    LoadImage(tim.prect, tim.paddr);
    BattleBuildTexturedQuad((Misc10TimRects*)&tim, 6, 7, &g_BattleHudQuads[0], 0);
    BattleBuildFlippedTexturedQuad((Misc10TimRects*)&tim, 0x13A - tim.prect->w * 4, 7, &g_BattleHudQuads[2], 0);
    SetDrawTPage(&g_BattleHudTpagePrims[0], 0, 1, GetTPage(1, 0, 0x380, 0x100));
    g_BattleHudTpagePrims[1] = g_BattleHudTpagePrims[0];
    SetDrawTPage(&g_BattleHudTpagePrims[2], 0, 1, GetTPage(0, 0, 0x380, 0x100));
    g_BattleHudTpagePrims[3] = g_BattleHudTpagePrims[2];


    // The 0x65 packets are Psy-Q SPRTs in POLY_FT4-sized slots, hence the word at xy1 (w, h).
    pPoly = &g_BattleHudQuads[4];
    setlen(pPoly, 4);
    pPoly->code = 0x65;
    Misc10SetXY0(pPoly, 7, 9);
    Misc10SetUV0(pPoly, 0, 0);
    Misc10SetXY1(pPoly, 0x16, 0x16);
    pPoly->clut = GetClut(0, 0x1F6);
    g_BattleHudQuads[6] = g_BattleHudQuads[5] = *pPoly;
    pPoly = &g_BattleHudQuads[6];
    pPoly->x0 = 0x123;
    pPoly->u0 = 0x20;
    pPoly->clut = GetClut(0, 0x1F7);
    g_BattleHudQuads[7] = *pPoly;

    OpenTIM(pArchive->pHudTim[1]);
    ReadTIM(&tim);
    LoadImage(tim.prect, tim.paddr);
    BattleBuildTexturedQuad((Misc10TimRects*)&tim, 6, 0x20, &g_BattleHudQuads[12], 0);
    BattleBuildFlippedTexturedQuad((Misc10TimRects*)&tim, 0x13A - tim.prect->w * 4, 0x20, &g_BattleHudQuads[14], 0);
    pPoly = &g_BattleHudQuads[8];
    setlen(&g_BattleHudQuads[12], 9);
    Misc10SetRGBC(&g_BattleHudQuads[12], 0x80, 0, 0, 0x2C);
    setlen(&g_BattleHudQuads[13], 9);
    Misc10SetRGBC(&g_BattleHudQuads[13], 0x80, 0, 0, 0x2C);
    setlen(&g_BattleHudQuads[14], 9);
    Misc10SetRGBC(&g_BattleHudQuads[14], 0x80, 0, 0, 0x2C);
    setlen(&g_BattleHudQuads[15], 9);
    Misc10SetRGBC(&g_BattleHudQuads[15], 0x80, 0, 0, 0x2C);
    setlen(pPoly, 4);
    pPoly->code = 0x65;
    Misc10SetXY1(pPoly, 0x40, 8);
    Misc10SetUV0(pPoly, 0x80, 0);
    g_BattleBarTexV = g_BattleHudQuads[12].v0;
    g_BattleMirroredBarTexV = g_BattleHudQuads[14].v0;
    g_BattleHudQuads[12].clut = g_BattleHudQuads[13].clut = g_BattleHudQuads[0].clut;
    g_BattleHudQuads[14].clut = g_BattleHudQuads[15].clut = g_BattleHudQuads[0].clut;
    pPoly->clut = GetClut(0x3A0, 0x110);
    Misc10SetXY0(pPoly, 0x1E, 0xB);
    g_BattleHudQuads[10] = *pPoly;
    pPoly = &g_BattleHudQuads[10];
    Misc10SetUV0(pPoly, 0x80, 8);
    Misc10SetXY0(pPoly, 0xE3, 0x15);
    g_BattleHudQuads[9] = g_BattleHudQuads[8];
    g_BattleHudQuads[11] = g_BattleHudQuads[10];

    setRECT(&rect, 0x3A0, 0x110, 0x10, 1);
    LoadImage(&rect, (u_long*)g_BattleHudClut);
}














void BattleAddSharedPrim(void) {
    AddPrim(g_BattleRootOrderingTable, &g_BattleSharedPrimBuffer[g_BattleDrawBufferIndex]);
}

void BattleQueueGaugeBarPrims(u8* pOt, POLY_F4* pBase, s32 value, s32 isFlipped) {
    s16* pTaper;
    s32 edge;

    if (value >= BATTLE_GAUGE_BAR_SEGMENT1_END) {
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x1, BATTLE_GAUGE_BAR_SEGMENT1_END);
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x3, BATTLE_GAUGE_BAR_SEGMENT1_END - BATTLE_GAUGE_BAR_SEGMENT1_TAPER);
        AddPrim(pOt, pBase);
    } else {
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x1, value);
        BattleSetVertexXForFlipped(isFlipped, &pBase[0].x3, value - BATTLE_GAUGE_BAR_SEGMENT1_TAPER);
        AddPrim(pOt, pBase);
        return;
    }
    if (value >= BATTLE_GAUGE_BAR_SEGMENT2_END) {
        BattleSetVertexXForFlipped(isFlipped, &pBase[1].x1, BATTLE_GAUGE_BAR_SEGMENT2_END);
        BattleSetVertexXForFlipped(isFlipped, &pBase[1].x3, 0x40);
        BattleSetVertexYForFlipped(isFlipped, &pBase[1].y3, 0x10);
        AddPrim(pOt, &pBase[1]);
    } else {
        BattleSetVertexXForFlipped(isFlipped, &pBase[1].x1, value);
        pTaper = &pBase[1].x3;
        edge = value - BATTLE_GAUGE_BAR_SEGMENT1_TAPER;
        BattleSetVertexXForFlipped(isFlipped, pTaper, edge - (value - BATTLE_GAUGE_BAR_SEGMENT1_END) / 4);
        BattleSetVertexYForFlipped(isFlipped, &pBase[1].y3, (value - BATTLE_GAUGE_BAR_SEGMENT1_END) / 2 + 8);
        AddPrim(pOt, &pBase[1]);
        return;
    }
    BattleSetVertexXForFlipped(isFlipped, &pBase[2].x1, value);
    BattleSetVertexXForFlipped(isFlipped, &pBase[2].x3, value - BATTLE_GAUGE_BAR_SEGMENT3_TAPER);
    AddPrim(pOt, &pBase[2]);
}

s32 BattleSetGaugeBarPrimColor(s32 actor, POLY_F4* pPrim) {
    u32 color;

    if (BattleCheckActorBelowBreakThreshold(actor, 0) != 0) {
        return 0;
    }
    if (BattleCheckActorBelowBreakThreshold(actor, 1) != 0) {
        color = BATTLE_GAUGE_METER_COLOR_WHITE;
        setlen(pPrim, 5);
    } else {
        color = BATTLE_GAUGE_METER_COLOR_RED;
        setlen(pPrim, 5);
    }
    *(u32*)&pPrim->r0 = color;
    return 1;
}
