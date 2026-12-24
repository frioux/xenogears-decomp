#include "common.h"
#include "main/main.h"
#include "psyq/memory.h"
#include "psyq/libetc.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/archive.h"
#include "system/controller.h"
#include "system/memory.h"
#include "world_map/world_map.h"
#include "system/sound.h"
#include "system/animation.h"
#include "system/string.h"
#include "field/script_vm.h"

// the minimap: its top left corner on screen, the map units one pixel covers, the arrows
// and markers drawn on it per frame, and the markers that follow a saved position instead
// of the position table
#define WORLD_MAP_MINIMAP_X 208
#define WORLD_MAP_MINIMAP_Y 120
#define WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_X 315
#define WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_Z 341
#define WORLD_MAP_MINIMAP_ARROW_COUNT 4
#define WORLD_MAP_MINIMAP_MARKER_COUNT 32
#define WORLD_MAP_MINIMAP_MARKER_SCRIPT_POS 24
#define WORLD_MAP_MINIMAP_MARKER_DRIFT_MODEL 25
#define WORLD_MAP_MINIMAP_MARKER_WAYPOINT_MODEL 26

// the archive indices of the party members' sprite files: by character id on foot, by
// gear id in a gear
#define WORLD_MAP_PARTY_ANIM_FILE_BASE 2
#define WORLD_MAP_GEAR_ANIM_FILE_BASE 19

// the GTE projection distance the map is drawn and fogged through
#define WORLD_MAP_PROJECTION_DISTANCE 256

// the four quads the frame projects out of g_WorldMapQuadVertices, and one POLY_FT4 per quad
#define WORLD_MAP_QUAD_COUNT 4

// the shadows WorldMapAllocShadowBuffers holds, one SVECTOR and one POLY_FT4 each

// the two per-frame map work buffers
#define WORLD_MAP_WORK_BUFFER_SIZE 4096

// one swap buffer's ordering table holds this many entries; drawing starts at the last one
#define WORLD_MAP_OT_SIZE 0x400

// archive entries loaded before the map data itself exists
#define WORLD_MAP_COMPRESSED_MAP_ARCHIVE_INDEX 0x25
#define WORLD_MAP_MENU_RESOURCES_ARCHIVE_INDEX 0x26

// the CLUT column of the tile prims' palettes and of the slot prims' palettes
#define WORLD_MAP_SKY_CLUT_VRAM_X 0x110
#define WORLD_MAP_SHADOW_CLUT_VRAM_X 0x120

// WorldMapUpdateLoadQueue's "a load is still in flight, nothing to use yet" result
#define WORLD_MAP_LOAD_QUEUE_PENDING 3

// The frozen screen the fade draws over: the 320x240 picture copied into VRAM as three
// columns (the last one half as wide) and the tpage row they sit at.
#define WORLD_MAP_SCREEN_TPAGE_X 0x2C0
#define WORLD_MAP_SCREEN_TPAGE_Y 0x100
#define WORLD_MAP_SCREEN_COLUMN_COUNT 3
#define WORLD_MAP_SCREEN_COLUMN_WIDTH 0x80
#define WORLD_MAP_SCREEN_COLUMN_WIDTH_LAST 0x40

// the fade quad covers the whole frame buffer, not the 216-line draw area the envs set up
#define WORLD_MAP_BUFFER_HEIGHT 0xF0

extern s32 g_WorldMapTexturePackFileIndex;
extern s32 g_WorldMapCompressedMapFileIndex;
extern s32 g_WorldMapSedsBankFileIndex;
// The archive reads queued for a scene, ended by an entry whose archiveIndex is 0.
extern StreamDataQueueEntry g_WorldMapStreamQueue[];

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ u16 id;
    /* 0x4 */ s16 z;
    /* 0x6 */ u16 pad6;
} WorldMapPoint; // Size: 0x8

extern WorldMapPoint* g_WorldMapPoints;

extern u_char g_WorldMapCdSyncResult;

typedef struct {
    /* 0x0 */ void (*pQueueLoads)(void);
    /* 0x4 */ void (*pInit)(void);
    /* 0x8 */ void (*pFree)(void);
} WorldMapSceneHandlers; // Size: 0xC

extern WorldMapSceneHandlers g_WorldMapSceneHandlers[];
// g_WorldMapInitModeIndex on entering the overlay: a new visit, or a return to the one
// that left for a battle or a menu.
#define WORLD_MAP_INIT_FRESH 0
#define WORLD_MAP_INIT_RESUME 1
extern s32 g_WorldMapInitModeIndex;
extern s32 g_WorldMapMapIndex;
extern s32 g_WorldMapBattleMusicFileIndex;
extern void* g_WorldMapBattleMusicFileBuffer;

extern void WorldMapAllocWorkBuffers(void);
extern void WorldMapSelectMode(void);
extern void WorldMapSetLevelFileIndices(s32 flags, s32 scriptValue);
extern void WorldMapMainLoop(void);
extern void WorldMapSetPositionFromState(void);

// The overlay's entry point: sets up the hardware and the level the game state asks for,
// runs the area handlers and the frame loop, then hands over to the next game state.
void WorldMapMain(void) {
    RECT rect;
    s32 i;
    void* pBank;
    WorldMapRect* pRect;

    WorldMapFlushDrawAndCache();
    DrawSync(0);
    VSync(0);
    VSyncCallback(ControllerUpdate);
    InitGeom();
    g_GfxSpritesUseBaseMatrix = 1;
    if (g_GameState.nextMapFlags == 0) {
        // a debug start: nothing asked for a map
        g_GameState.mapNum = WORLD_MAP_FIRST_MAP_NUM;
        g_GameState.worldMapAreaIndex = 0xFFF;
        g_GameState.entryAngle = 0xC00;
        g_GameState.nextMapFlags = 1;
        g_GameState.worldMapState = WORLD_MAP_STATE_VEHICLE | 3;
        g_GameState.scriptPosX = 0x6680;
        *(u16*)&g_GameState.scriptPosY = 0xFF00;
        g_GameState.scriptPosZ = 0x2A00;
        g_GameState.worldMapMenuActive = 1;
        g_GameState.scriptAngle = 0;
        g_GameState.worldMapPosX = 0x7580;
        g_GameState.worldMapPosZ = 0x2C00;
        g_GameState.worldMapPlayerRotation = 0;
        g_GameState.partyMembers[0] = CHARACTER_ID_FEI;
        g_GameState.partyMembers[1] = CHARACTER_ID_EMERADA2;
        g_GameState.partyMembers[2] = CHARACTER_ID_LICO;
        g_GameState.gearRide[0] = 0;
        g_GameState.gearRide[1] = 0;
        g_GameState.gearRide[2] = 0;
        g_GameState.characters[CHARACTER_ID_FEI].gearId = 0xF;
        g_GameState.characters[CHARACTER_ID_ELLY].gearId = 2;
        g_GameState.characters[CHARACTER_ID_SHITAN].gearId = 3;
        g_GameState.characters[CHARACTER_ID_BALTHO].gearId = 4;
        g_GameState.characters[CHARACTER_ID_BILLY].gearId = 5;
        g_GameState.characters[CHARACTER_ID_LICO].gearId = 6;
        g_GameState.characters[CHARACTER_ID_EMERADA].gearId = 9;
        g_GameState.characters[CHARACTER_ID_CHUCHU].gearId = 7;
        g_GameState.characters[CHARACTER_ID_MARIA].gearId = 8;
        g_GameState.characters[CHARACTER_ID_SHITAN2].gearId = 3;
        g_GameState.characters[CHARACTER_ID_EMERADA2].gearId = 9;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_MAP(0)] = WORLD_MAP_FIRST_MAP_NUM;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(0)] = 0x7500;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(0)] = 0x2E58;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_MAP(1)] = WORLD_MAP_FIRST_MAP_NUM;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(1)] = 0x7580;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(1)] = 0x2E58;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_MAP(2)] = WORLD_MAP_FIRST_MAP_NUM;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_X(2)] = 0x7600;
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_PARTY_Z(2)] = 0x2E58;
        g_GameState.waypointModelIndex = 1;
        g_GameState.waypointModelX = g_WorldMapWaypointTileX[g_GameState.waypointModelZ];
        *(s32*)&g_GameState.fieldScriptMemory[WORLD_MAP_VAR_MINIMAP_MARKERS] = 0x07FFFFFF;
        g_GameState.waypointModelZ = g_WorldMapWaypointTileZ[g_GameState.waypointModelZ];
    }
    HeapChangeCurrentUser(HEAP_USER_KAZM, NULL);
    ArchiveSetIndex(ARCHIVE_DIR_WORLD_MAP, 0);
    WorldMapInitLoadQueues();
    WorldMapAllocWorkBuffers();
    WorldMapSelectMode();
    if (g_GameState.nextMapFlags & WORLD_MAP_ENTRY_RESUME) {
        g_WorldMapInitModeIndex = WORLD_MAP_INIT_RESUME;
    } else {
        g_WorldMapInitModeIndex = WORLD_MAP_INIT_FRESH;
    }
    g_WorldMapExitFlag = 0;
    g_WorldMapMapIndex = (g_GameState.mapNum & WORLD_MAP_MAP_NUM_MASK) - WORLD_MAP_FIRST_MAP_NUM;
    g_WorldMapAreaIndex = g_GameState.worldMapAreaIndex;
    g_WorldMapPlayerRotation = g_GameState.entryAngle;
    g_WorldMapSceneId = g_GameState.nextMapFlags & WORLD_MAP_ENTRY_SCENE_MASK;
    g_GameState.nextMapFlags = g_WorldMapSceneId;
    WorldMapSetLevelFileIndices(g_WorldMapSceneId, g_GameState.fieldScriptMemory[SCRIPT_VAR_SCENARIO_FLAG]);

    if (g_WorldMapSceneHandlers[g_WorldMapSceneId].pQueueLoads != NULL) {
        g_WorldMapSceneHandlers[g_WorldMapSceneId].pQueueLoads();
    }
    while (g_WorldMapAreaMode >= 2) {
        g_WorldMapSceneHandlers[g_WorldMapSceneId].pInit();
        WorldMapUpdateSlots();
        DrawSync(0);
        VSync(0);
        ControllerResetState();
        g_WorldMapInitModeIndex = g_WorldMapAreaMode;
        WorldMapMainLoop();
        g_WorldMapSceneHandlers[g_WorldMapSceneId].pFree();
    }

    switch (g_WorldMapAreaMode) {
    case WORLD_MAP_AREA_MODE_EXIT_TO_FIELD:
        LoadGameStateOverlay(GAME_STATE_FIELD);
        ChangeGameState(GAME_STATE_FIELD);
        if (g_WorldMapExitFlag == 0) {
            if (g_WorldMapAreaRect->mode == 3) {
                WorldMapFindAreaOfModeAtPosition(&g_WorldMapScrollTarget, 3, g_GameState.fieldScriptMemory[SCRIPT_VAR_SCENARIO_FLAG]);
            }
            pRect = g_WorldMapAreaRect;
            g_GameState.mapNum = pRect->mapNum;
            g_GameState.entryAngle = g_WorldMapCameraRot.vy;
            g_GameState.nextMapFlags = pRect->mapFlags;
        }
        g_GameState.fieldScriptMemory[WORLD_MAP_VAR_MAP_NUM] = g_WorldMapMapIndex + WORLD_MAP_FIRST_MAP_NUM;
        break;
    case WORLD_MAP_AREA_MODE_BATTLE:
        LoadGameStateOverlay(GAME_STATE_BATTLE);
        ChangeGameState(GAME_STATE_BATTLE);
        g_GameEncounterLoadPending = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            g_GameState.savedGearRide[i] = g_GameState.gearRide[i];
        }
        SoundStopAllAudioManagers();
        pBank = g_WorldMapBattleMusicFileBuffer;
        memcpy(g_SoundBankLoadBuffer, pBank, ArchiveDecodeAlignedSize(g_WorldMapBattleMusicFileIndex));
        g_SoundPendingAudioManager = g_SoundAudioManager;
        g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
        SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
        break;
    default:
        ChangeGameState(GAME_STATE_KERNEL_MENU);
        setRECT(&rect, 0, 0, 0x13F, 0x1AF);
        ClearImage(&rect, 0, 0, 0x40);
        DrawSync(0);
        break;
    }
    g_GfxSpritesUseBaseMatrix = 0;
    WorldMapFlushDrawAndCache();
    MainLoop(0);
}

// The world map's frame loop: each pass reads the pads, drains the streaming load queue,
// flips the swap buffer and draws a frame, until something sets g_WorldMapLoopActive to 0.
void WorldMapMainLoop(void) {
    WorldMapGfxEnv* pEnv;
    RECT rect;
    s32 i;

    g_WorldMapRenderContext = &g_WorldMapGfxEnvs[1];
    g_WorldMapPrimPacketIndex = 1;
    g_WorldMapLoopActive = 1;
    do {
        // the pads are rebuilt from the controller states pushed since the last frame
        g_WorldMapPad2PressRepeat = 0;
        g_WorldMapPad2NewlyPressed = 0;
        g_WorldMapPad2Held = 0;
        g_WorldMapPad1PressRepeat = 0;
        g_WorldMapPad1NewlyPressed = 0;
        g_WorldMapPad1Held = 0;
        while (ControllerPopState() != 0) {
            g_WorldMapPad1Held |= g_C1ButtonState;
            g_WorldMapPad2Held |= g_C2ButtonState;
            g_WorldMapPad1NewlyPressed |= g_C1ButtonStateNewlyPressed;
            g_WorldMapPad2NewlyPressed |= g_C2ButtonStateNewlyPressed;
            g_WorldMapPad1PressRepeat |= g_C1ButtonStatePressRepeat;
            g_WorldMapPad2PressRepeat |= g_C2ButtonStatePressRepeat;
        }
        // hold the frame until a load lands
        while (WorldMapUpdateLoadQueue() == WORLD_MAP_LOAD_QUEUE_PENDING) {
            VSync(0);
        }
        CdSync(1, &g_WorldMapCdSyncResult);
        pEnv = g_WorldMapGfxEnvs;
        if (g_WorldMapRenderContext == pEnv) {
            pEnv++;
        }
        g_WorldMapRenderContext = pEnv;
        g_WorldMapPrimPacketIndex = (g_WorldMapPrimPacketIndex == 0);
        ClearOTagR(pEnv->pOt, WORLD_MAP_OT_SIZE);
        GfxSetRenderContext(g_WorldMapPrimPacketIndex);
        SpriteAnimFrameListFlush();
        WorldMapUpdateSlots();
        DrawSync(0);
        VSync(2);
        GameCheckAndHandleSoftReset();
        PutDispEnv(&g_WorldMapRenderContext->dispEnv);
        PutDrawEnv(&g_WorldMapRenderContext->drawEnv);
        if (g_FieldGearToggleBlocked == 0 && g_WorldMapL2R2PressEdge != 0 && g_WorldMapFadeActive == 0
            && g_WorldMapMode4EntryTriggered == 0 && g_WorldMapAreaId == WORLD_MAP_AREA_NONE
            && g_WorldMapMode4AreaId == g_WorldMapAreaId && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredEncounterTimerCount == 0) {
            // L2+R2 toggles the party between riding their gears and walking, unless the
            // tile under the player has half index 4
            g_WorldMapL2R2PressEdge = 0;
            if (WorldMapGetTileHalfIndex(&g_WorldMapScrollTarget) != 4) {
                for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
                    g_GameState.savedGearRide[i] = g_GameState.gearRide[i];
                }
                if (g_GameState.gearRide[0] != 0) {
                    g_GameState.gearRide[2] = 0;
                    g_GameState.gearRide[1] = 0;
                    g_GameState.gearRide[0] = 0;
                } else {
                    // a party slot rides its gear when that character has one equipped
                    if (g_GameState.characters[g_GameState.partyMembers[0]].gearId != CHARACTER_ID_NONE) {
                        g_GameState.gearRide[0] = 1;
                    }
                    if (g_GameState.characters[g_GameState.partyMembers[1]].gearId != CHARACTER_ID_NONE) {
                        g_GameState.gearRide[1] = 1;
                    }
                    if (g_GameState.characters[g_GameState.partyMembers[2]].gearId != CHARACTER_ID_NONE) {
                        g_GameState.gearRide[2] = 1;
                    }
                }
                WorldMapSyncGearRideActors();
            }
        } else {
            g_WorldMapL2R2PressEdge = 0;
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered == 0 && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredEncounterTimerCount == 0 && (g_WorldMapPad1NewlyPressed & CTRL_BTN_START) != 0) {
            WorldMapPause();
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered == 0 && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredEncounterTimerCount == 0 && ControllerGetType(0) == 0) {
            WorldMapWaitForControllerConnected();
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered == 0
            && g_WorldMapAreaId == WORLD_MAP_AREA_NONE
            && g_WorldMapMode4AreaId == g_WorldMapAreaId && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredEncounterTimerCount != 0
            && WorldMapRollEncounter(&g_WorldMapScrollTarget, g_GameState.fieldScriptMemory[SCRIPT_VAR_SCENARIO_FLAG]) == 1) {
            // a random encounter: leave the map loop for the battle, saving who rides a gear
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_BATTLE;
            g_SoundEffectBankIndex = 0;
            g_GameState.savedGearRide[0] = g_GameState.gearRide[0];
            g_GameState.savedGearRide[1] = g_GameState.gearRide[1];
            g_GameState.savedGearRide[2] = g_GameState.gearRide[2];
        }
        g_WorldMapExpiredEncounterTimerCount = 0;
        if ((g_WorldMapPad1NewlyPressed & CTRL_BTN_SELECT) != 0) {
            g_GameState.hideMinimap ^= 1;
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered != 0 && g_WorldMapLoopActive != 0) {
            if (g_WorldMapMode > 0) {
                if (g_WorldMapMode < WORLD_MAP_MODE_FIRST_VEHICLE) {
                    WorldMapEnterMenuMode();
                    g_MenuOverlayIndex = 0;
                    g_MenuDebugEnabled = 0;
                    g_ShopIndex = 1;
                    WorldMapFlushDrawAndCache();
                    MenuMain();
                    WorldMapFlushDrawAndCache();
                    WorldMapExitMenuMode();
                } else if (g_WorldMapMode < WORLD_MAP_MODE_COUNT) {
                    g_WorldMapLoopActive = 0;
                    g_WorldMapAreaMode = WORLD_MAP_AREA_MODE_EXIT_TO_FIELD;
                    g_WorldMapAreaRect = g_WorldMapMode4AreaRect;
                    g_GameState.worldMapState |= WORLD_MAP_STATE_AT_SCRIPT_POS;
                }
            }
        } else {
            g_WorldMapMode4EntryTriggered = 0;
        }
        GfxFlushImageList();
        WorldMapUpdateTileAnimEntries();
        WorldMapUpdateFrameAnimEntries();
        SetGeomOffset(WORLD_MAP_SCREEN_WIDTH / 2, g_WorldMapScreenCenterY);
        DrawOTag(g_WorldMapRenderContext->pOt + (WORLD_MAP_OT_SIZE - 1));
    } while (g_WorldMapLoopActive != 0);
    ResetGraph(1);
    if (g_WorldMapPrimPacketIndex == 0) {
        // clear the frame buffer's second page before the map hands the screen back
        rect.x = 0;
        rect.y = WORLD_MAP_SCREEN_HEIGHT;
        rect.w = WORLD_MAP_SCREEN_WIDTH;
        rect.h = WORLD_MAP_SCREEN_HEIGHT;
        MoveImage(&rect, 0, 0);
    }
    WorldMapWaitForQueuedLoads();
    DrawSync(0);
    VSync(0);
    PutDispEnv(&g_WorldMapGfxEnvs[1].dispEnv);
}

s32 WorldMapModeInitNop(s32 index) {
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

extern void WorldMapDrawMinimap(void);

s32 WorldMapUpdateRoamingFrame(s32 index) {
    VECTOR *pState;
    s32 pad[2];

    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildViewMatrixFromRotation(&g_WorldMapPathFrame);
    } else {
        WorldMapBuildViewMatrix(&g_WorldMapPathFrame);
    }
    WorldMapEmitSpriteTrailEntries();
    WorldMapDrawTrailEntries();
    WorldMapDrawSlotSprites();
    WorldMapDrawGridSprites();
    WorldMapDrawShadows();
    WorldMapDrawSpriteSets();
    WorldMapUpdateGridOrigin(&g_WorldMapScroll);
    if (g_WorldMapGridWrapFlags != 0) {
        WorldMapBuildTileIdGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForLoadSlotFree();
        WorldMapUpdateGridCells();
    }
    pState = &g_WorldMapCameraTarget;
    WorldMapClipGridCells(pState);
    WorldMapDrawTerrain(g_WorldMapRenderContext->pOt, g_WorldMapRenderContext->pTilePrims, pState);
    g_WorldMapWaveAngle = g_WorldMapWaveAngle + WORLD_MAP_GRID_ANGLE_STEP;
    WorldMapDrawSky();
    WorldMapDrawBackdrop();
    WorldMapDrawClouds();
    if (g_GameState.hideMinimap == 0) {
        WorldMapDrawMinimap();
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
typedef struct {
    s16 fileIndex;
    s16 tileColumns;
    s16 tileRows;
    s16 areaMode;
} WorldMapLevelEntry; // Size: 0x8

extern u16 g_WorldMapLevelThresholds[];
extern u16 g_WorldMapLevelCutoffs;
extern WorldMapLevelEntry g_WorldMapLevelTable;
extern WorldMapLevelEntry g_WorldMapAreaTable;
extern s32 g_WorldMapWdsFileIndex;
extern s32 g_WorldMapBattleMusicFileIndex;

void WorldMapSetLevelFileIndices(s32 entryIndex, s32 scriptValue) {
    WorldMapLevelEntry* pEntry;
    u16* pTable;
    s32 nLevel;

    if (entryIndex < 8) {
        nLevel = 1;
        pTable = g_WorldMapLevelThresholds;
        if (scriptValue >= g_WorldMapLevelCutoffs) {
            pTable++;
            do {
                pTable++;
                nLevel++;
            } while (scriptValue >= *pTable);
        }
        pEntry = (WorldMapLevelEntry*)(nLevel * 8 + (s32)&g_WorldMapLevelTable);
        g_WorldMapLevelIndex = nLevel - 1;
    } else {
        pEntry = (WorldMapLevelEntry*)(entryIndex * 8 + (s32)&g_WorldMapAreaTable);
    }
    g_WorldMapCompressedMapFileIndex = pEntry->fileIndex + 1;
    g_WorldMapTexturePackFileIndex = pEntry->fileIndex + 2;
    g_WorldMapReloadFileIndex = pEntry->fileIndex + 3;
    g_WorldMapWdsFileIndex = pEntry->fileIndex + 4;
    g_WorldMapSoundBankFileIndex = pEntry->fileIndex + 5;
    g_WorldMapSedsBankFileIndex = pEntry->fileIndex + 6;
    g_WorldMapMode7SoundBankFileIndex = pEntry->fileIndex + 7;
    g_WorldMapBattleMusicFileIndex = pEntry->fileIndex + 8;
    g_WorldMapTileCellFileIndex = pEntry->fileIndex + 9;
    g_WorldMapTileCellColumnFileIndex = pEntry->fileIndex + 10;
    g_WorldMapTileColumns = pEntry->tileColumns;
    g_WorldMapTileRows = pEntry->tileRows;
    g_WorldMapAreaMode = pEntry->areaMode;
}
void WorldMapQueuePartyActorAnimLoads(void) {
    u8 partyId;
    s32 characterId;
    u8 gearId;
    s32 nGearId;
    s32 i;
    s32 j;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        partyId = g_GameState.partyMembers[i];
        characterId = partyId;
        if (characterId != CHARACTER_ID_NONE) {
            g_WorldMapPartyActorAnimFiles[i] = HeapAlloc(ArchiveDecodeAlignedSize(characterId + WORLD_MAP_PARTY_ANIM_FILE_BASE), 0);
            gearId = g_GameState.characters[characterId].gearId;
            // loop 2's slot index: it only lands in $a0 if its live range starts down here
            j = gearId;
            nGearId = gearId;
            if (gearId != GEAR_ID_NONE) {
                g_WorldMapActorAnimFiles[i] = HeapAlloc(ArchiveDecodeAlignedSize(nGearId + WORLD_MAP_GEAR_ANIM_FILE_BASE), 0);
            } else {
                g_WorldMapActorAnimFiles[i] = 0;
            }
        } else {
            g_WorldMapActorAnimFiles[i] = 0;
            g_WorldMapPartyActorAnimFiles[i] = 0;
        }
    }
    i = 0;
    g_WorldMapQueuedCharacterCount = 0;
    for (j = 0; j < MAX_PARTY_MEMBERS; j++) {
        characterId = g_GameState.partyMembers[j];
        if (characterId != CHARACTER_ID_NONE) {
            g_WorldMapStreamQueue[i].archiveIndex = characterId + WORLD_MAP_PARTY_ANIM_FILE_BASE;
            g_WorldMapStreamQueue[i].pData = g_WorldMapPartyActorAnimFiles[j];
            g_WorldMapQueuedCharacterCount++;
            i++;
            nGearId = g_GameState.characters[characterId].gearId;
            if (nGearId != GEAR_ID_NONE) {
                g_WorldMapStreamQueue[i].archiveIndex = nGearId + WORLD_MAP_GEAR_ANIM_FILE_BASE;
                g_WorldMapStreamQueue[i].pData = g_WorldMapActorAnimFiles[j];
                i++;
            }
        }
    }
    g_WorldMapStreamQueue[i].archiveIndex = 0;
    g_WorldMapStreamQueue[i].pData = 0;
    ArchiveStartStreamQueue(g_WorldMapStreamQueue, 0, 0);
}

void WorldMapQueueThreeFileLoads(void) {
    g_WorldMapTexturePackData = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapTexturePackFileIndex), 1);
    g_WorldMapLoadedFileData = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapReloadFileIndex), 1);
    g_WorldMapDecompressedMapData = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapCompressedMapFileIndex), 1);
    g_WorldMapStreamQueue[0].archiveIndex = g_WorldMapCompressedMapFileIndex;
    g_WorldMapStreamQueue[1].archiveIndex = g_WorldMapTexturePackFileIndex;
    g_WorldMapStreamQueue[2].archiveIndex = g_WorldMapReloadFileIndex;
    g_WorldMapStreamQueue[3].archiveIndex = 0;
    g_WorldMapStreamQueue[0].pData = g_WorldMapDecompressedMapData;
    g_WorldMapStreamQueue[1].pData = g_WorldMapTexturePackData;
    g_WorldMapStreamQueue[2].pData = g_WorldMapLoadedFileData;
    g_WorldMapStreamQueue[3].pData = 0;
    ArchiveStartStreamQueue(g_WorldMapStreamQueue, 0, 0);
}

void WorldMapQueueTwoFileLoads(void) {
    s32 i;

    g_MenuResourcesFile = HeapAlloc(ArchiveDecodeAlignedSize(WORLD_MAP_MENU_RESOURCES_ARCHIVE_INDEX), 1);
    g_WorldMapCompressedMapData = HeapAlloc(ArchiveDecodeAlignedSize(WORLD_MAP_COMPRESSED_MAP_ARCHIVE_INDEX), 1);
    i = 0;
    g_WorldMapStreamQueue[i].archiveIndex = WORLD_MAP_COMPRESSED_MAP_ARCHIVE_INDEX;
    g_WorldMapStreamQueue[i].pData = g_WorldMapCompressedMapData;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = WORLD_MAP_MENU_RESOURCES_ARCHIVE_INDEX;
    g_WorldMapStreamQueue[i].pData = g_MenuResourcesFile;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = 0;
    g_WorldMapStreamQueue[i].pData = 0;
    ArchiveStartStreamQueue(g_WorldMapStreamQueue, 0, 0);
}

extern s32 g_WorldMapWdsFileIndex;
extern s32 g_WorldMapBattleMusicFileIndex;
extern void* g_WorldMapBattleMusicFileBuffer;

void WorldMapQueueFileLoads(void) {
    s32 i;

    g_WorldMapAudioManagerLoaded++;
    i = 0;
    g_WorldMapStreamQueue[i].archiveIndex = g_WorldMapWdsFileIndex;
    g_WorldMapWdsFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapWdsFileIndex), 1);
    g_WorldMapStreamQueue[i].pData = g_WorldMapWdsFileBuffer;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = g_WorldMapSoundBankFileIndex;
    g_WorldMapSoundBankBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex), 0);
    g_WorldMapStreamQueue[i].pData = g_WorldMapSoundBankBuffer;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = g_WorldMapSedsBankFileIndex;
    g_MenuSedsFile = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapSedsBankFileIndex), 0);
    g_WorldMapStreamQueue[i].pData = g_MenuSedsFile;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = g_WorldMapMode7SoundBankFileIndex;
    g_WorldMapMode7SoundBankBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapMode7SoundBankFileIndex), 0);
    g_WorldMapStreamQueue[i].pData = g_WorldMapMode7SoundBankBuffer;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = g_WorldMapBattleMusicFileIndex;
    g_WorldMapBattleMusicFileBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapBattleMusicFileIndex), 0);
    g_WorldMapStreamQueue[i].pData = g_WorldMapBattleMusicFileBuffer;
    i++;
    g_WorldMapStreamQueue[i].archiveIndex = 0;
    g_WorldMapStreamQueue[i].pData = 0;
    ArchiveStartStreamQueue(g_WorldMapStreamQueue, 0, 0);
}

void WorldMapLoadSedsBank(void) {
    s32 nSize;

    nSize = ArchiveDecodeAlignedSize(g_WorldMapSedsBankFileIndex);
    g_MenuSedsFile = HeapAlloc(nSize, 0);
    ArchiveReadFileToBuffer(g_WorldMapSedsBankFileIndex, g_MenuSedsFile, 0, 0);
}

extern s32 g_WorldMapInitModeIndex;

// The slot handlers every map installs, and the extra list a level adds (indexed by
// g_WorldMapLevelIndex). Each table is terminated by a NULL enter handler.
typedef struct {
    /* 0x0 */ WorldMapSlotHandler pEnterHandler;
    /* 0x4 */ WorldMapSlotHandler pUpdateHandler;
} WorldMapSlotInitEntry; // Size: 0x8

s32 WorldMapInitPartyActorSlotTrail(s32 index);
int WorldMapUpdateLeaderActorSlot(int index);
int WorldMapModeInitActorSlot(int index);
int WorldMapUpdateActorSlot(int index);
int WorldMapModeInitActorSlot2(int index);
s32 WorldMapInitPartyActor0(int index);
int WorldMapUpdateLeaderGearActorSlot(int index);
int WorldMapInitPartyActor1(int index);
int WorldMapUpdateGearActorSlot(int index);
int WorldMapInitPartyActor2(int index);
s32 WorldMapInitVehicle(s32 idx);
s32 WorldMapUpdateVehicle(s32 idx);
s32 WorldMapModeInitActorRotation(s32 idx);
s32 WorldMapUpdateSlotRotationRamp(s32 idx);
s32 WorldMapModeInitFollowCamera(s32 idx);
s32 WorldMapUpdateFollowCamera(s32 idx);
s32 WorldMapModeInitCameraPath(s32 idx);
s32 WorldMapModeUpdateCameraPath(s32 idx);
s32 WorldMapInitScreenCenterY(s32 idx);
s32 WorldMapUpdateScreenCenterY(s32 idx);
s32 WorldMapUpdateAreaNameString(s32 index);
s32 WorldMapUpdateMode4AreaNameString(s32 index);
s32 WorldMapInitWaypointSlot(s32 index);
s32 WorldMapUpdateWaypointSlot(s32 index);
s32 WorldMapInitDriftModelSlot(s32 index);
s32 WorldMapUpdateDriftModelSlot(s32 index);
s32 WorldMapInitSceneLayerYawStep(s32 index);
s32 WorldMapUpdateSceneLayerYawMatrices(s32 index);
s32 WorldMapInitSceneLayerRollStep(s32 index);
s32 WorldMapUpdateSceneLayerRollMatrices(s32 index);
s32 WorldMapPlaceSlotInSpriteSetLayer(s32 slotIndex);
s32 WorldMapCopyActorPosToSpriteSetLayer(s32 slotIndex);
s32 WorldMapSetActorPosFromSpriteSet(s32 slotIndex);
s32 WorldMapQueueZoneEntryHeight392(s32 slotIndex);
s32 WorldMapIdleSlotEnter(s32 index);
s32 WorldMapIdleSlotUpdate(s32 index);
s32 WorldMapSetActorPosFromSpriteSetWithHeightOffset(s32 slotIndex);
s32 WorldMapQueueZoneEntryHeight60(s32 slotIndex);
s32 WorldMapSetActorPosFromSpriteSet75(s32 slotIndex);
s32 WorldMapQueueZoneEntryHeight1A6(s32 slotIndex);
void WorldMapQueuePartyActorAnimLoads(void);
void WorldMapInitializeRoamingMode(void);
void WorldMapFreeAreaResources(void);
void WorldMapQueueThreeFileLoads(void);
void WorldMapInitializeModeWithLookAround(void);
s32 WorldMapExitToMap11(void);
void WorldMapInitializeModeWithCameraFlight(void);
void WorldMapExitToMap10E(void);
void WorldMapInitializeModeWithTerrainActors(void);
void WorldMapExitToMap110(void);
void WorldMapInitializeModeWithGroupActors(void);
void WorldMapExitToMap111(void);
void WorldMapInitializeModeWithActors(void);
void WorldMapExitToMap84(void);
void WorldMapInitializeModeWithScaledGroups(void);
void WorldMapExitToMap11A(void);
void WorldMapInitializeModeWithSlotActors(void);
void WorldMapExitToMap1A1(void);
void WorldMapInitializeFadeMode(void);
void WorldMapExitToMap1FA(void);
void WorldMapInitializeScriptMode(void);
s32 WorldMapExitToMap269(void);
void WorldMapInitializeScene(void);
s32 WorldMapShutdownScene(void);

WorldMapSlotInitEntry g_WorldMapSlotInitEntries[16] = {
    { WorldMapModeInitFadeRect, WorldMapUpdateScreenFade },
    { WorldMapInitPartyActorSlotTrail, (WorldMapSlotHandler)WorldMapUpdateLeaderActorSlot },
    { (WorldMapSlotHandler)WorldMapModeInitActorSlot, (WorldMapSlotHandler)WorldMapUpdateActorSlot },
    { (WorldMapSlotHandler)WorldMapModeInitActorSlot2, (WorldMapSlotHandler)WorldMapUpdateActorSlot },
    { (WorldMapSlotHandler)WorldMapInitPartyActor0, (WorldMapSlotHandler)WorldMapUpdateLeaderGearActorSlot },
    { (WorldMapSlotHandler)WorldMapInitPartyActor1, (WorldMapSlotHandler)WorldMapUpdateGearActorSlot },
    { (WorldMapSlotHandler)WorldMapInitPartyActor2, (WorldMapSlotHandler)WorldMapUpdateGearActorSlot },
    { WorldMapInitVehicle, WorldMapUpdateVehicle },
    { WorldMapModeInitActorRotation, WorldMapUpdateSlotRotationRamp },
    { WorldMapModeInitFollowCamera, WorldMapUpdateFollowCamera },
    { WorldMapModeInitCameraPath, WorldMapModeUpdateCameraPath },
    { WorldMapInitScreenCenterY, WorldMapUpdateScreenCenterY },
    { WorldMapInitAreaNameString, WorldMapUpdateAreaNameString },
    { WorldMapInitMode4AreaNameString, WorldMapUpdateMode4AreaNameString },
    { WorldMapModeInitNop, WorldMapUpdateRoamingFrame },
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel0SlotInitEntries[2] = {
    { WorldMapInitSlotAngleStep8, WorldMapUpdateSlotRotationMatrices },
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel1SlotInitEntries[1] = {
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel3SlotInitEntries[3] = {
    { WorldMapInitWaypointSlot, WorldMapUpdateWaypointSlot },
    { WorldMapInitDriftModelSlot, WorldMapUpdateDriftModelSlot },
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel4SlotInitEntries[7] = {
    { WorldMapInitWaypointSlot, WorldMapUpdateWaypointSlot },
    { WorldMapInitDriftModelSlot, WorldMapUpdateDriftModelSlot },
    { WorldMapInitSceneLayerYawStep, WorldMapUpdateSceneLayerYawMatrices },
    { WorldMapInitSceneLayerRollStep, WorldMapUpdateSceneLayerRollMatrices },
    { WorldMapPlaceSlotInSpriteSetLayer, WorldMapCopyActorPosToSpriteSetLayer },
    { WorldMapSetActorPosFromSpriteSet, WorldMapQueueZoneEntryHeight392 },
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel5SlotInitEntries[7] = {
    { WorldMapInitWaypointSlot, WorldMapUpdateWaypointSlot },
    { WorldMapInitDriftModelSlot, WorldMapUpdateDriftModelSlot },
    { WorldMapInitSceneLayerYawStep, WorldMapUpdateSceneLayerYawMatrices },
    { WorldMapInitSceneLayerRollStep, WorldMapUpdateSceneLayerRollMatrices },
    { WorldMapIdleSlotEnter, WorldMapIdleSlotUpdate },
    { WorldMapSetActorPosFromSpriteSet, WorldMapQueueZoneEntryHeight392 },
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel6SlotInitEntries[8] = {
    { WorldMapInitWaypointSlot, WorldMapUpdateWaypointSlot },
    { WorldMapInitDriftModelSlot, WorldMapUpdateDriftModelSlot },
    { WorldMapInitSceneLayerYawStep, WorldMapUpdateSceneLayerYawMatrices },
    { WorldMapInitSceneLayerRollStep, WorldMapUpdateSceneLayerRollMatrices },
    { WorldMapIdleSlotEnter, WorldMapIdleSlotUpdate },
    { WorldMapSetActorPosFromSpriteSet, WorldMapQueueZoneEntryHeight392 },
    { WorldMapSetActorPosFromSpriteSetWithHeightOffset, WorldMapQueueZoneEntryHeight60 },
    { NULL, NULL },
};

WorldMapSlotInitEntry g_WorldMapLevel8SlotInitEntries[9] = {
    { WorldMapIdleSlotEnter, WorldMapIdleSlotUpdate },
    { WorldMapIdleSlotEnter, WorldMapIdleSlotUpdate },
    { WorldMapInitSceneLayerYawStep, WorldMapUpdateSceneLayerYawMatrices },
    { WorldMapInitSceneLayerRollStep, WorldMapUpdateSceneLayerRollMatrices },
    { WorldMapIdleSlotEnter, WorldMapIdleSlotUpdate },
    { WorldMapSetActorPosFromSpriteSet, WorldMapQueueZoneEntryHeight392 },
    { WorldMapSetActorPosFromSpriteSetWithHeightOffset, WorldMapQueueZoneEntryHeight60 },
    { WorldMapSetActorPosFromSpriteSet75, WorldMapQueueZoneEntryHeight1A6 },
    { NULL, NULL },
};

WorldMapSlotInitEntry* g_WorldMapLevelSlotInitEntries[9] = {
    g_WorldMapLevel0SlotInitEntries,
    g_WorldMapLevel1SlotInitEntries,
    g_WorldMapLevel1SlotInitEntries,
    g_WorldMapLevel3SlotInitEntries,
    g_WorldMapLevel4SlotInitEntries,
    g_WorldMapLevel5SlotInitEntries,
    g_WorldMapLevel6SlotInitEntries,
    g_WorldMapLevel6SlotInitEntries,
    g_WorldMapLevel8SlotInitEntries,
};

// indexed by g_WorldMapSceneId
WorldMapSceneHandlers g_WorldMapSceneHandlers[19] = {
    /*  0 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  1 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  2 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  3 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  4 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  5 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  6 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  7 */ { WorldMapQueuePartyActorAnimLoads, WorldMapInitializeRoamingMode, WorldMapFreeAreaResources },
    /*  8 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithLookAround, (void (*)(void))WorldMapExitToMap11 },
    /*  9 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithCameraFlight, WorldMapExitToMap10E },
    /* 10 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithTerrainActors, WorldMapExitToMap110 },
    /* 11 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithLookAround, (void (*)(void))WorldMapExitToMap11 },
    /* 12 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithGroupActors, WorldMapExitToMap111 },
    /* 13 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithActors, WorldMapExitToMap84 },
    /* 14 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithScaledGroups, WorldMapExitToMap11A },
    /* 15 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeModeWithSlotActors, WorldMapExitToMap1A1 },
    /* 16 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeFadeMode, WorldMapExitToMap1FA },
    /* 17 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeScriptMode, (void (*)(void))WorldMapExitToMap269 },
    /* 18 */ { WorldMapQueueThreeFileLoads, WorldMapInitializeScene, (void (*)(void))WorldMapShutdownScene },
};

extern void WorldMapSetPlayerPositionFromPoint(s32 areaIndex);
extern void WorldMapInitMinimapPrims(void);
extern void WorldMapAllocShadowBuffers(void);

// Sets the area up (textures, map data, sprites, sound) and adds its slot handlers: the
// area's own set on entering, or new enter handlers when coming back from another mode.
// Owns jtbl_8006FAF4.
void WorldMapInitializeRoamingMode(void) {
    RECT rect;
    void* pBankBuffer;
    u8* pLoadBuffer;
    WorldMapSlotInitEntry* pEntry;
    WorldMapSlotInitEntry* pLevelEntries;
    s32 nSlot;
    s32 nFileIndex;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP, WORLD_MAP_TPAGE_ABR_HALF_FRONT);
    ArchiveCdDataSync(0);
    WorldMapQueueThreeFileLoads();
    while (ArchiveDataSync() >= WORLD_MAP_ARCHIVE_PENDING_BUSY) {
    }
    WorldMapDecompressMapTables();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapL2R2Pressed = 0;
    g_WorldMapL2R2PressedLast = 0;
    g_WorldMapL2R2PressEdge = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_AnimScriptExtraTicks = 1;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
    g_WorldMapFadeStep = 4;
    g_WorldMapFadeActive = 1;
    g_WorldMapMoveCloudsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    if (g_WorldMapInitModeIndex == WORLD_MAP_INIT_FRESH) {
        SoundFreeLoadedWdsAndAudioManager();
    } else {
        SoundStopAllAudioManagers();
        SoundDestroyAudioManager(g_SoundAudioManager);
        g_SoundAudioManager = g_SoundPendingAudioManager;
        g_SoundPendingAudioManager = NULL;
    }
    if (g_GameState.worldMapMenuActive != 0) {
        WorldMapSetPositionFromState();
    } else if (g_WorldMapInitModeIndex == WORLD_MAP_INIT_FRESH) {
        WorldMapSetPlayerPositionFromPoint(g_WorldMapAreaIndex);
    } else {
        WorldMapLoadState();
        WorldMapSyncGearRideActors();
    }
    ArchiveCdDataSync(0);
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapInitSpriteSets();
    WorldMapQueueFileLoads();
    WorldMapInitBackdropPrims();
    WorldMapInitMinimapPrims();
    WorldMapRelocateMapEntryOffsets();
    GfxAllocateWorkBuffers(0x1400, 0);
    WorldMapAllocShadowBuffers();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    if (g_WorldMapInitModeIndex == WORLD_MAP_INIT_FRESH) {
        g_GameCurLoadedWDS = SoundLoadWdsFile(g_WorldMapWdsFileBuffer, 0);
    }
    ArchiveSetIndex(ARCHIVE_DIR_WORLD_MAP, 0);
    if (g_WorldMapInitModeIndex == WORLD_MAP_INIT_FRESH) {
        WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
        do {
            WorldMapUpdateLoadQueue();
            VSync(0);
        } while (WorldMapGetQueuedLoadCount() >= 2);
    } else {
        WorldMapRefreshGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForQueuedLoads();
    }
    if (g_WorldMapInitModeIndex == WORLD_MAP_INIT_FRESH) {
        pLoadBuffer = g_SoundBankLoadBuffer;
        while (g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
        }
        HeapFree(g_WorldMapWdsFileBuffer);
        SoundAddSedsEntry(g_MenuSedsFile);
        if (g_WorldMapMode == 7) {
            nFileIndex = g_WorldMapMode7SoundBankFileIndex;
            pBankBuffer = g_WorldMapMode7SoundBankBuffer;
        } else {
            nFileIndex = g_WorldMapSoundBankFileIndex;
            pBankBuffer = g_WorldMapSoundBankBuffer;
        }
        memcpy(pLoadBuffer, pBankBuffer, ArchiveDecodeAlignedSize(nFileIndex));
        g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
        SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    } else {
        HeapFree(g_WorldMapWdsFileBuffer);
        SoundAddSedsEntry(g_MenuSedsFile);
        if (g_WorldMapMode == 7) {
            nFileIndex = g_WorldMapMode7SoundBankFileIndex;
            pBankBuffer = g_WorldMapMode7SoundBankBuffer;
        } else {
            nFileIndex = g_WorldMapSoundBankFileIndex;
            pBankBuffer = g_WorldMapSoundBankBuffer;
        }
        memcpy(g_SoundBankLoadBuffer, pBankBuffer, ArchiveDecodeAlignedSize(nFileIndex));
        SoundReloadAudioManagerSamples(g_SoundAudioManager, SPU_VOL_MAX, WORLD_MAP_SOUND_FADE_IN_FRAMES);
    }
    switch (g_WorldMapInitModeIndex) {
    case WORLD_MAP_INIT_FRESH:
        for (nSlot = 0; g_WorldMapSlotInitEntries[nSlot].pEnterHandler != NULL; nSlot++) {
            WorldMapAddSlot(g_WorldMapSlotInitEntries[nSlot].pEnterHandler, g_WorldMapSlotInitEntries[nSlot].pUpdateHandler);
        }
        pLevelEntries = g_WorldMapLevelSlotInitEntries[g_WorldMapLevelIndex];
        if (pLevelEntries->pEnterHandler != NULL) {
            pEntry = pLevelEntries;
            do {
                WorldMapAddSlot(pEntry->pEnterHandler, pEntry->pUpdateHandler);
                pEntry++;
            } while (pEntry->pEnterHandler != NULL);
        }
        break;
    case WORLD_MAP_INIT_RESUME:
        WorldMapSetSlotEnterHandler(WorldMapModeInitFadeRect, 0);
        WorldMapSetSlotEnterHandler(WorldMapInitPartyActorSlotSprite, WORLD_MAP_SLOT_PARTY_FIRST);
        WorldMapSetSlotEnterHandler(WorldMapModeInitCharacterSprite1, WORLD_MAP_SLOT_PARTY_FIRST + 1);
        WorldMapSetSlotEnterHandler(WorldMapModeInitCharacterSprite2, WORLD_MAP_SLOT_PARTY_FIRST + 2);
        WorldMapSetSlotEnterHandler(WorldMapModeInitPartyActor0, WORLD_MAP_SLOT_GEAR_FIRST);
        WorldMapSetSlotEnterHandler(WorldMapModeInitPartyActor1, WORLD_MAP_SLOT_GEAR_FIRST + 1);
        WorldMapSetSlotEnterHandler(WorldMapModeInitPartyActor2, WORLD_MAP_SLOT_GEAR_FIRST + 2);
        WorldMapSetSlotEnterHandler(WorldMapModeInitVehicle, WORLD_MAP_SLOT_VEHICLE);
        WorldMapSetSlotEnterHandler(WorldMapModeInitSpriteSets2And3, 8);
        WorldMapSetSlotEnterHandler(WorldMapInitAreaNameString, 0xC);
        WorldMapSetSlotEnterHandler(WorldMapInitMode4AreaNameString, 0xD);
        WorldMapSetSlotEnterHandler(WorldMapModeInitNop, 0xE);
        switch (g_WorldMapLevelIndex - 3) {
        case 0:
            WorldMapSetSlotEnterHandler(WorldMapSetWaypointModelParents, 0xF);
            WorldMapSetSlotEnterHandler((WorldMapSlotHandler)WorldMapSetDriftModelParents, 0x10);
            break;
        case 1:
            WorldMapSetSlotEnterHandler(WorldMapSetWaypointModelParents, 0xF);
            WorldMapSetSlotEnterHandler((WorldMapSlotHandler)WorldMapSetDriftModelParents, 0x10);
            WorldMapSetSlotEnterHandler(WorldMapSetSceneLayerTPages, 0x11);
            WorldMapSetSlotEnterHandler(WorldMapHideSpriteSetGroups, 0x13);
            break;
        case 2:
        case 3:
        case 4:
            WorldMapSetSlotEnterHandler(WorldMapSetWaypointModelParents, 0xF);
            WorldMapSetSlotEnterHandler((WorldMapSlotHandler)WorldMapSetDriftModelParents, 0x10);
            // fallthrough
        case 5:
            WorldMapSetSlotEnterHandler(WorldMapSetSceneLayerTPages, 0x11);
            break;
        }
        break;
    }
    g_FieldGearToggleBlocked = 0;
    if (g_WorldMapLevelIndex == 0) {
        WorldMapInitSpriteGroupSprites(0xE, 0, 0);
        g_FieldGearToggleBlocked = 1;
    }
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    if (g_WorldMapInitModeIndex == WORLD_MAP_INIT_FRESH) {
        WorldMapInitEncounterTimers();
    }
    SystemTransferPaletteToVRAM(WORLD_MAP_SYSTEM_PALETTE_X, WORLD_MAP_SYSTEM_PALETTE_Y);
}

void WorldMapFreeAreaResources(void) {
    s32 i;

    if (g_WorldMapAreaMode == WORLD_MAP_AREA_MODE_EXIT_TO_FIELD) {
        SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, WORLD_MAP_SOUND_FADE_OUT_FRAMES);
    }
    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    for (i = 0; i < WORLD_MAP_SLOT_COUNT; i++) {
        if (g_WorldMapSlots[i].pSprite != NULL) {
            SpriteDestroy(g_WorldMapSlots[i].pSprite);
            g_WorldMapSlots[i].pSprite = NULL;
        }
    }
    if (g_WorldMapAreaMode == WORLD_MAP_AREA_MODE_BATTLE) {
        WorldMapSaveState();
        g_GameState.nextMapFlags |= WORLD_MAP_ENTRY_RESUME;
    }
    WorldMapFreeAreaNameString();
    WorldMapFreeMode4AreaNameString();
    WorldMapFreeSpriteSets();
    WorldMapFreeSpritePrimBuffers();
    GfxFreeWorkBuffers();
    WorldMapFreeCloudBuffers();
    WorldMapFreeCloudPrimBuffers();
    WorldMapFreeShadowBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeTileCells();
    HeapFree(g_WorldMapGfxEnvs[0].pOt);
    HeapFree(g_WorldMapGfxEnvs[1].pOt);
    HeapFree(g_WorldMapGfxEnvs[0].pTilePrims);
    HeapFree(g_WorldMapGfxEnvs[1].pTilePrims);
    HeapFree(g_WorldMapDecompressedMapData);
    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        if (g_WorldMapPartyActorAnimFiles[i] != NULL) {
            HeapFree(g_WorldMapPartyActorAnimFiles[i]);
        }
        if (g_WorldMapActorAnimFiles[i] != NULL) {
            HeapFree(g_WorldMapActorAnimFiles[i]);
        }
    }
    WorldMapFreeSlotPool();
    WorldMapFreeLoadQueues();
}

void WorldMapInitGfxEnv(void) {
    WorldMapGfxEnv* pEnv;
    s32 nNear;

    ResetGraph(1);
    g_WorldMapProjectionDistance = WORLD_MAP_PROJECTION_DISTANCE;
    SetGeomScreen(WORLD_MAP_PROJECTION_DISTANCE);
    pEnv = g_WorldMapGfxEnvs;
    SetDefDrawEnv(&pEnv[0].drawEnv, 0, 0, WORLD_MAP_SCREEN_WIDTH, WORLD_MAP_SCREEN_HEIGHT);
    SetDefDrawEnv(&pEnv[1].drawEnv, 0, WORLD_MAP_SCREEN_HEIGHT, WORLD_MAP_SCREEN_WIDTH, WORLD_MAP_SCREEN_HEIGHT);
    SetDefDispEnv(&pEnv[0].dispEnv, 0, WORLD_MAP_SCREEN_HEIGHT, WORLD_MAP_SCREEN_WIDTH, WORLD_MAP_SCREEN_HEIGHT);
    SetDefDispEnv(&pEnv[1].dispEnv, 0, 0, WORLD_MAP_SCREEN_WIDTH, WORLD_MAP_SCREEN_HEIGHT);
    g_WorldMapGfxEnvs[1].drawEnv.isbg = 1;
    g_WorldMapGfxEnvs[0].drawEnv.isbg = 1;
    g_WorldMapGfxEnvs[1].drawEnv.dtd = 1;
    g_WorldMapGfxEnvs[0].drawEnv.dtd = 1;
    if (g_WorldMapAreaMode == 2) {
        g_WorldMapGfxEnvs[0].drawEnv.r0 = 0;
        g_WorldMapGfxEnvs[0].drawEnv.g0 = 0;
        g_WorldMapGfxEnvs[0].drawEnv.b0 = 0;
        g_WorldMapGfxEnvs[1].drawEnv.r0 = 0;
        g_WorldMapGfxEnvs[1].drawEnv.g0 = 0;
        g_WorldMapGfxEnvs[1].drawEnv.b0 = 0;
    } else {
        g_WorldMapGfxEnvs[0].drawEnv.r0 = 0;
        g_WorldMapGfxEnvs[0].drawEnv.g0 = 0;
        g_WorldMapGfxEnvs[0].drawEnv.b0 = 0x70;
        g_WorldMapGfxEnvs[1].drawEnv.r0 = 0;
        g_WorldMapGfxEnvs[1].drawEnv.g0 = 0;
        g_WorldMapGfxEnvs[1].drawEnv.b0 = 0x70;
    }
    g_WorldMapGfxEnvs[1].dispEnv.screen.y = 10;
    g_WorldMapGfxEnvs[0].dispEnv.screen.y = 10;
    g_WorldMapGfxEnvs[1].dispEnv.screen.w = 256;
    g_WorldMapGfxEnvs[0].dispEnv.screen.w = 256;
    g_WorldMapGfxEnvs[1].dispEnv.screen.x = 0;
    g_WorldMapGfxEnvs[0].dispEnv.screen.x = 0;
    g_WorldMapGfxEnvs[1].dispEnv.screen.h = WORLD_MAP_SCREEN_HEIGHT;
    g_WorldMapGfxEnvs[0].dispEnv.screen.h = WORLD_MAP_SCREEN_HEIGHT;
    SetNearColor(0x80, 0x80, 0x80);
    SetBackColor(0x80, 0x80, 0x80);
    SetFarColor(g_WorldMapColorFactors[0], g_WorldMapColorFactors[1], g_WorldMapColorFactors[2]);
    nNear = 0x800;
    if (g_WorldMapAreaMode == 2) {
        nNear = 0xB00;
    }
    SetFogNearFar(nNear, 0xE80, g_WorldMapProjectionDistance);
}

void WorldMapDrawFadeFrames(s32 count, s32 color, s32 colorStep, s32 abr) {
    POLY_FT4* pFt4s;
    POLY_FT4* pFt4;
    POLY_G4* pG4s;
    POLY_G4* pG4;
    DR_TPAGE* pTpage;
    DISPENV* pDispEnv;
    WorldMapGfxEnv* pEnv;
    s32 nPrim;
    s32 i;

    pFt4s = (POLY_FT4*)HeapAlloc(WORLD_MAP_SCREEN_COLUMN_COUNT * sizeof(POLY_FT4), 1);
    pG4s = (POLY_G4*)HeapAlloc(2 * sizeof(POLY_G4), 1);
    pTpage = (DR_TPAGE*)HeapAlloc(sizeof(DR_TPAGE), 1);
    for (i = 0; i < WORLD_MAP_SCREEN_COLUMN_COUNT; i++) {
        pFt4 = &pFt4s[i];
        setPolyFT4(pFt4);
        setRGB0(pFt4, WORLD_MAP_SHADE_NEUTRAL, WORLD_MAP_SHADE_NEUTRAL, WORLD_MAP_SHADE_NEUTRAL);
        setShadeTex(pFt4, 1);
    }
    setXYWH(&pFt4s[0], 0, 0, WORLD_MAP_SCREEN_COLUMN_WIDTH, WORLD_MAP_BUFFER_HEIGHT - 1);
    setXYWH(&pFt4s[1], WORLD_MAP_SCREEN_COLUMN_WIDTH, 0, WORLD_MAP_SCREEN_COLUMN_WIDTH,
            WORLD_MAP_BUFFER_HEIGHT - 1);
    setXYWH(&pFt4s[2], WORLD_MAP_SCREEN_COLUMN_WIDTH * 2, 0, WORLD_MAP_SCREEN_COLUMN_WIDTH_LAST,
            WORLD_MAP_BUFFER_HEIGHT - 1);
    setUV4(&pFt4s[0], 0, 0, WORLD_MAP_SCREEN_COLUMN_WIDTH, 0, 0, WORLD_MAP_BUFFER_HEIGHT - 1,
           WORLD_MAP_SCREEN_COLUMN_WIDTH, WORLD_MAP_BUFFER_HEIGHT - 1);
    setUV4(&pFt4s[1], 0, 0, WORLD_MAP_SCREEN_COLUMN_WIDTH, 0, 0, WORLD_MAP_BUFFER_HEIGHT - 1,
           WORLD_MAP_SCREEN_COLUMN_WIDTH, WORLD_MAP_BUFFER_HEIGHT - 1);
    setUV4(&pFt4s[2], 0, 0, WORLD_MAP_SCREEN_COLUMN_WIDTH_LAST, 0, 0, WORLD_MAP_BUFFER_HEIGHT - 1,
           WORLD_MAP_SCREEN_COLUMN_WIDTH_LAST, WORLD_MAP_BUFFER_HEIGHT - 1);
    pFt4s[0].tpage = GetTPage(2, 0, WORLD_MAP_SCREEN_TPAGE_X, WORLD_MAP_SCREEN_TPAGE_Y);
    pFt4s[1].tpage = GetTPage(2, 0, WORLD_MAP_SCREEN_TPAGE_X + WORLD_MAP_SCREEN_COLUMN_WIDTH,
                             WORLD_MAP_SCREEN_TPAGE_Y);
    pFt4s[2].tpage = GetTPage(2, 0, WORLD_MAP_SCREEN_TPAGE_X + WORLD_MAP_SCREEN_COLUMN_WIDTH * 2,
                             WORLD_MAP_SCREEN_TPAGE_Y);
    SetDrawTPage(pTpage, 0, 1, GetTPage(0, abr, 0, 0));
    setPolyG4(&pG4s[0]);
    setXYWH(&pG4s[0], 0, 0, WORLD_MAP_SCREEN_WIDTH, WORLD_MAP_BUFFER_HEIGHT);
    setRGB0(&pG4s[0], 0, 0, 0);
    setRGB1(&pG4s[0], 0, 0, 0);
    setRGB2(&pG4s[0], 0, 0, 0);
    setRGB3(&pG4s[0], 0, 0, 0);
    SetSemiTrans(&pG4s[0], 1);
    setShadeTex(&pG4s[0], 1);
    pG4s[1] = pG4s[0];
    DrawSync(0);
    VSync(0);
    pDispEnv = &g_WorldMapGfxEnvs[1].dispEnv;
    PutDispEnv(pDispEnv);
    PutDrawEnv((DRAWENV*)((u8*)pDispEnv - 0x5C));
    pEnv = g_WorldMapGfxEnvs;
    nPrim = 0;
    // one scratch variable carries the column counter and then the ramp: a second local for the
    // ramp gets its own register and loses the `move` retail spends copying the parameter
    i = color;
    count--;
    for (; count != -1; count--) {
        pEnv = (pEnv == g_WorldMapGfxEnvs) ? pEnv + 1 : g_WorldMapGfxEnvs;
        ClearOTagR(pEnv->pOt, WORLD_MAP_OT_SIZE);
        addPrim(&pEnv->pOt[1], &pFt4s[0]);
        addPrim(&pEnv->pOt[1], &pFt4s[1]);
        addPrim(&pEnv->pOt[1], &pFt4s[2]);
        nPrim ^= 1;
        // the sum has to stay integer arithmetic: `&pG4s[nPrim]` flips the addu operands
        pG4 = (POLY_G4*)(nPrim * sizeof(POLY_G4) + (s32)pG4s);
        setRGB0(pG4, i, i, i);
        setRGB1(pG4, i, i, i);
        setRGB2(pG4, i, i, i);
        setRGB3(pG4, i, i, i);
        addPrim(&pEnv->pOt[0], pG4);
        addPrim(&pEnv->pOt[0], pTpage);
        DrawSync(0);
        VSync(0);
        PutDispEnv(&pEnv->dispEnv);
        PutDrawEnv(&pEnv->drawEnv);
        i += colorStep;
        DrawOTag(&pEnv->pOt[WORLD_MAP_OT_SIZE - 1]);
    }
    DrawSync(0);
    VSync(0);
    PutDispEnv(&g_WorldMapGfxEnvs[1].dispEnv);
    HeapFree(pFt4s);
    HeapFree(pG4s);
    HeapFree(pTpage);
}

// Picks the world map mode: the vehicle the state word names, or on foot / in gears.
void WorldMapSelectMode(void) {
    if (g_GameState.worldMapState & WORLD_MAP_STATE_VEHICLE) {
        switch (g_GameState.worldMapState & WORLD_MAP_STATE_VEHICLE_MASK) {
        case 0:
            break;
        case 1:
            g_WorldMapMode = 4;
            break;
        case 2:
            g_WorldMapMode = 5;
            break;
        case 3:
            g_WorldMapMode = 7;
            break;
        case 4:
            g_WorldMapMode = 7;
            break;
        }
    } else if (g_GameState.gearRide[0] | g_GameState.gearRide[1] | g_GameState.gearRide[2]) {
        g_WorldMapMode = WORLD_MAP_MODE_GEARS;
    } else {
        g_WorldMapMode = WORLD_MAP_MODE_ON_FOOT;
    }
}

void WorldMapSetPositionFromState(void) {
    s32 nMode;
    s32 nPos;

    nMode = g_WorldMapMode;
    g_GameState.worldMapMenuActive = 0;
    switch (nMode) {
    case WORLD_MAP_MODE_ON_FOOT:
    case WORLD_MAP_MODE_GEARS:
        nPos = g_GameState.worldMapPosX << 12;
        g_WorldMapPlayerPosition.vx = nPos;
        g_WorldMapPlayerRotation = g_GameState.worldMapPlayerRotation;
        nPos = g_GameState.worldMapPosZ << 12;
        g_WorldMapPlayerPosition.vz = nPos;
        break;
    case 4:
    case 5:
    case 7:
        WorldMapGetGameStatePosition(&g_WorldMapPlayerPosition);
        g_WorldMapPlayerRotation = g_GameState.scriptAngle;
        break;
    }
}

void WorldMapSetPlayerPositionFromPoint(s32 pointId) {
    WorldMapPoint* p;
    s32 nPos;

    if (g_GameState.worldMapState & WORLD_MAP_STATE_AT_SCRIPT_POS) {
        g_GameState.worldMapState &= ~WORLD_MAP_STATE_AT_SCRIPT_POS;
        WorldMapGetGameStatePosition(&g_WorldMapPlayerPosition);
        g_WorldMapPlayerRotation = g_GameState.scriptAngle;
    } else {
        p = g_WorldMapPoints;
        while (*(s16*)&p->id != -1) {
            if ((s16)p->id == pointId) {
                nPos = p->x << 12;
                g_WorldMapPlayerPosition.vy = 0;
                g_WorldMapPlayerPosition.vx = nPos;
                nPos = p->z << 12;
                g_WorldMapPlayerPosition.vz = nPos;
                return;
            }
            p++;
        }
        g_WorldMapPlayerPosition.vx = 0;
        g_WorldMapPlayerPosition.vy = 0;
        g_WorldMapPlayerPosition.vz = 0;
    }
}

// Head of the point table block: the offsets of the point array and of the four rect offsets
// that follow, relative to the block itself. The block's own sub-blocks are reached by adding
// those offsets to its first byte, so the head is also viewable as that byte array.
typedef union {
    struct {
        /* 0x0 */ s32 pointOffset;
        /* 0x4 */ s32 rectOffset;
    } offsets;
    /* 0x0 */ u8 block[1];
} WorldMapPointTableBlock; // Size: 0x8

void WorldMapDecompressMapTables(void) {
    u8* pBase;
    u8* pMapBase;
    WorldMapMapDataHeader* pHeader;
    WorldMapPointTableBlock* pTable;
    s32* pRect;
    s32 i;

    // One variable holds the compressed block and then the point table inside the decompressed
    // one: retail's codegen keeps both in the same callee-saved register.
    pTable = (WorldMapPointTableBlock*)g_WorldMapDecompressedMapData;
    g_WorldMapDecompressedMapData = LZSSHeapDecompress(pTable, 0);
    HeapFree(pTable);
    pBase = (u8*)g_WorldMapDecompressedMapData;
    pHeader = (WorldMapMapDataHeader*)pBase;
    pTable = (WorldMapPointTableBlock*)(pBase + pHeader->pointTableOffset);
    g_WorldMapModelData = (ModelFileHeader*)(pBase + pHeader->modelOffset);
    g_WorldMapModelRelocs = (s32*)(pBase + pHeader->modelRelocOffset);
    g_WorldMapSpriteSetTable = (WorldMapSpriteSetTable*)(pBase + pHeader->spriteSetOffset);
    // second live copy of the block base, as retail's codegen has
    pMapBase = pBase;
    g_WorldMapPrimBlocks = (WorldMapPrimBlock*)(pMapBase + pHeader->primBlocksOffset);
    g_WorldMapSpriteGroups = (WorldMapSpriteGroup*)(pMapBase + pHeader->spriteGroupOffset);
    g_WorldMapStringTable = pMapBase + pHeader->stringTableOffset;
    g_WorldMapTileAnimSet = (WorldMapAnimSet*)(pMapBase + pHeader->tileAnimOffset);
    g_WorldMapFrameAnimSet = (WorldMapAnimSet*)(pMapBase + pHeader->frameAnimOffset);
    for (i = 0; i < WORLD_MAP_TILE_GROUP_COUNT; i++) {
        g_WorldMapTileGroupData[i] = pMapBase + pHeader->tileGroupOffsets[i];
    }
    // The sub-block offsets are relative to the point table itself, not to the block.
    g_WorldMapPoints = (WorldMapPoint*)(pTable->block + pTable->offsets.pointOffset);
    pRect = (s32*)(pTable->block + pTable->offsets.rectOffset);
    g_WorldMapRects = (WorldMapRect**)pRect;
    // the rects are relocated in place; retail reads through the local and reloads the global
    // once after the first store, so only that store goes through pRect
    pRect[0] = (s32)(pTable->block + pRect[0]);
    g_WorldMapRects[1] = (WorldMapRect*)(pTable->block + pRect[1]);
    g_WorldMapRects[2] = (WorldMapRect*)(pTable->block + pRect[2]);
    g_WorldMapRects[3] = (WorldMapRect*)(pTable->block + pRect[3]);
}

void WorldMapAllocWorkBuffers(void) {
    g_WorldMapGfxEnvs[0].pOt = HeapAlloc(WORLD_MAP_WORK_BUFFER_SIZE, 0);
    g_WorldMapGfxEnvs[1].pOt = HeapAlloc(WORLD_MAP_WORK_BUFFER_SIZE, 0);
}

// A POLY_G4 whose four vertex colours are written as whole words, 0x00BBGGRR; the
// primitive code is the top byte of the first.
typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u32 color0;
    /* 0x08 */ u32 xy0;
    /* 0x0C */ u32 color1;
    /* 0x10 */ u32 xy1;
    /* 0x14 */ u32 color2;
    /* 0x18 */ u32 xy2;
    /* 0x1C */ u32 color3;
    /* 0x20 */ u32 xy3;
} WorldMapBackdropPrim; // Size: 0x24

// The four backdrop quads, one packet per draw buffer (g_WorldMapPrimPacketIndex picks it).
extern WorldMapBackdropPrim g_WorldMapBackdropPrims[WORLD_MAP_QUAD_COUNT][2];

// Colours the backdrop quads: a sky gradient over the first two, ground haze below it.
void WorldMapInitBackdropPrims(void) {
    g_WorldMapBackdropPrims[0][0].color0 = g_WorldMapBackdropPrims[0][0].color1 =
        g_WorldMapBackdropPrims[0][1].color0 = g_WorldMapBackdropPrims[0][1].color1 = 0xFF7A70;
    g_WorldMapBackdropPrims[0][0].color2 = g_WorldMapBackdropPrims[0][0].color3 =
        g_WorldMapBackdropPrims[0][1].color2 = g_WorldMapBackdropPrims[0][1].color3 = 0xFFF5E0;
    setPolyG4(&g_WorldMapBackdropPrims[0][0]);
    setPolyG4(&g_WorldMapBackdropPrims[0][1]);

    g_WorldMapBackdropPrims[1][0].color0 = g_WorldMapBackdropPrims[1][0].color1 =
        g_WorldMapBackdropPrims[1][1].color0 = g_WorldMapBackdropPrims[1][1].color1 = 0xC03745;
    g_WorldMapBackdropPrims[1][0].color2 = g_WorldMapBackdropPrims[1][0].color3 =
        g_WorldMapBackdropPrims[1][1].color2 = g_WorldMapBackdropPrims[1][1].color3 = 0xFF7A70;
    setPolyG4(&g_WorldMapBackdropPrims[1][0]);
    setPolyG4(&g_WorldMapBackdropPrims[1][1]);

    g_WorldMapBackdropPrims[2][0].color0 = g_WorldMapBackdropPrims[2][0].color1 =
        g_WorldMapBackdropPrims[2][0].color2 = g_WorldMapBackdropPrims[2][0].color3 =
        g_WorldMapBackdropPrims[2][1].color0 = g_WorldMapBackdropPrims[2][1].color1 =
        g_WorldMapBackdropPrims[2][1].color2 = g_WorldMapBackdropPrims[2][1].color3 = 0xC03745;
    setPolyG4(&g_WorldMapBackdropPrims[2][0]);
    setPolyG4(&g_WorldMapBackdropPrims[2][1]);

    g_WorldMapBackdropPrims[3][0].color0 = g_WorldMapBackdropPrims[3][0].color1 =
        g_WorldMapBackdropPrims[3][0].color2 = g_WorldMapBackdropPrims[3][0].color3 =
        g_WorldMapBackdropPrims[3][1].color0 = g_WorldMapBackdropPrims[3][1].color1 =
        g_WorldMapBackdropPrims[3][1].color2 = g_WorldMapBackdropPrims[3][1].color3 = 0xC03745;
    setPolyG4(&g_WorldMapBackdropPrims[3][0]);
    setPolyG4(&g_WorldMapBackdropPrims[3][1]);
}

extern SVECTOR g_WorldMapQuadVertices[24];

// Scratchpad area the frame projection works in: GTE's input rotation at 0x00 and, at 0x48 and
// 0x58, the word and flag RotTransPers4 writes for the fourth vertex. The two matrix work areas
// at 0x08/0x28 are addressed by their own literals in retail, so they stay an unnamed span.
typedef struct {
    /* 0x00 */ SVECTOR viewRotation;
    /* 0x08 */ u8 pad8[0x40];
    /* 0x48 */ long interpolated;
    /* 0x4C */ long flag;
    /* 0x50 */ u8 pad50[8];
    /* 0x58 */ long tileOtz;
    /* 0x5C */ long tileOtzFlag;
} WorldMapProjectionScratch; // Size: 0x60, a view of the 0x1F800000 scratchpad

void WorldMapDrawBackdrop(void) {
    WorldMapProjectionScratch* pScratch;
    SVECTOR* pVec;
    WorldMapBackdropPrim* pPrim;
    s32 i;
    s32 nOtz;

    pScratch = (WorldMapProjectionScratch*)PSX_SCRATCH;
    *(u16*)0x1F800004 = 0;
    pScratch->viewRotation.vx = 0;
    *(u16*)0x1F800002 = g_WorldMapCameraRot.vy;
    RotMatrixYXZ(&pScratch->viewRotation, (MATRIX*)0x1F800028);
    *(s32*)0x1F800044 = 0;
    *(s32*)0x1F800040 = 0;
    *(s32*)0x1F80003C = 0;
    CompMatrix(&g_WorldMapViewMatrix, (MATRIX*)0x1F800028, (MATRIX*)0x1F800008);
    SetRotMatrix((MATRIX*)0x1F800008);
    SetTransMatrix((MATRIX*)0x1F800008);
    pVec = g_WorldMapQuadVertices;
    for (i = 0; i < WORLD_MAP_QUAD_COUNT; i++, pVec += 4) {
        pPrim = &g_WorldMapBackdropPrims[i][g_WorldMapPrimPacketIndex];
        nOtz = RotTransPers4(pVec, pVec + 1, pVec + 2, pVec + 3,
                             (long*)&pPrim->xy0, (long*)&pPrim->xy1,
                             (long*)&pPrim->xy2, (long*)&pPrim->xy3,
                             &pScratch->interpolated, &pScratch->flag);
        if (pScratch->flag >= 0) {
            addPrim((P_TAG*)((u32*)g_WorldMapRenderContext->pOt + (nOtz >> g_GfxOTDepthShift)), (P_TAG*)pPrim);
        }
    }
}

// Two quads, one packet per draw buffer.
extern POLY_FT4 g_WorldMapSkyPrims[2][2];
extern DR_MODE g_WorldMapSkyDrawModes[];

void WorldMapSetupSkyPrims(void) {
    POLY_FT4* pPrim;
    RECT tw;
    u16 tpage;
    u16 clut;
    s32 i;

    tpage = GetTPage(0, WORLD_MAP_TPAGE_ABR_FULL, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
    clut = GetClut(WORLD_MAP_SKY_CLUT_VRAM_X, WORLD_MAP_CLUT_VRAM_Y);
    pPrim = &g_WorldMapSkyPrims[0][0];
    for (i = 0; i < WORLD_MAP_QUAD_COUNT; i++, pPrim++) {
        setPolyFT4(pPrim);
        pPrim->r0 = 0x30;
        pPrim->g0 = 0x30;
        pPrim->b0 = 0x30;
        pPrim->u0 = 0;
        pPrim->v0 = 0;
        pPrim->u1 = 0xFF;
        pPrim->v1 = 0;
        pPrim->u2 = 0;
        pPrim->v2 = 0x3F;
        pPrim->u3 = 0xFF;
        pPrim->v3 = 0x3F;
        pPrim->tpage = tpage;
        pPrim->clut = clut;
        SetSemiTrans(pPrim, 1);
    }
    tw.x = 0;
    tw.y = 0;
    tw.w = 0x80;
    tw.h = 0;
    SetTexWindow(&g_WorldMapSkyDrawModes[0], &tw);
    tw.x = 0;
    tw.y = 0;
    tw.w = 0;
    tw.h = 0;
    SetTexWindow(&g_WorldMapSkyDrawModes[1], &tw);
}

// Draws the two scrolling sky quads behind the map.
void WorldMapDrawSky(void) {
    WorldMapProjectionScratch* pScratch;
    SVECTOR* pVec;
    POLY_FT4* pPrim;
    P_TAG* pOt;
    s32 i;
    s32 nOtz;
    s32 uv;
    s32 uvFlip;

    // u in the low byte, v in the high one: the texture slides sideways with the camera's yaw
    uv = (*(u16*)&g_WorldMapCameraRot.vy >> 2) & 0x7F;
    uvFlip = uv | 0x80;
    *(u16*)&g_WorldMapSkyPrims[0][g_WorldMapPrimPacketIndex].u0 =
        *(u16*)&g_WorldMapSkyPrims[1][g_WorldMapPrimPacketIndex].u0 = uv;
    *(u16*)&g_WorldMapSkyPrims[0][g_WorldMapPrimPacketIndex].u1 =
        *(u16*)&g_WorldMapSkyPrims[1][g_WorldMapPrimPacketIndex].u1 = uvFlip;
    *(u16*)&g_WorldMapSkyPrims[0][g_WorldMapPrimPacketIndex].u2 =
        *(u16*)&g_WorldMapSkyPrims[1][g_WorldMapPrimPacketIndex].u2 = uv + 0x3F00;
    *(u16*)&g_WorldMapSkyPrims[0][g_WorldMapPrimPacketIndex].u3 =
        *(u16*)&g_WorldMapSkyPrims[1][g_WorldMapPrimPacketIndex].u3 = uvFlip + 0x3F00;
    pScratch = (WorldMapProjectionScratch*)PSX_SCRATCH;
    *(u16*)0x1F800004 = 0;
    pScratch->viewRotation.vx = 0;
    *(u16*)0x1F800002 = *(u16*)&g_WorldMapCameraRot.vy;
    RotMatrixYXZ(&pScratch->viewRotation, (MATRIX*)0x1F800038);
    *(s32*)0x1F800054 = 0;
    *(s32*)0x1F800050 = 0;
    *(s32*)0x1F80004C = 0;
    CompMatrix(&g_WorldMapViewMatrix, (MATRIX*)0x1F800038, (MATRIX*)0x1F800018);
    SetRotMatrix((MATRIX*)0x1F800018);
    SetTransMatrix((MATRIX*)0x1F800018);
    pVec = &g_WorldMapQuadVertices[16];
    for (i = 0; i < 2; i++, pVec += 4) {
        pPrim = &g_WorldMapSkyPrims[i][g_WorldMapPrimPacketIndex];
        nOtz = RotTransPers4(pVec, pVec + 1, pVec + 2, pVec + 3,
                             (long*)&pPrim->x0, (long*)&pPrim->x1,
                             (long*)&pPrim->x2, (long*)&pPrim->x3,
                             &pScratch->tileOtz, &pScratch->tileOtzFlag);
    }
    if (pScratch->tileOtzFlag >= 0) {
        pOt = (P_TAG*)((u32*)g_WorldMapRenderContext->pOt + (nOtz >> g_GfxOTDepthShift));
        addPrim(pOt, (P_TAG*)&g_WorldMapSkyDrawModes[1]);
        addPrim(pOt, (P_TAG*)&g_WorldMapSkyPrims[0][g_WorldMapPrimPacketIndex]);
        addPrim(pOt, (P_TAG*)&g_WorldMapSkyPrims[1][g_WorldMapPrimPacketIndex]);
        addPrim(pOt, (P_TAG*)&g_WorldMapSkyDrawModes[0]);
    }
}

// The minimap's two textured quads; the second is a copy of the first.
extern POLY_FT4 g_WorldMapMinimapQuads[2];
extern DR_TPAGE g_WorldMapMinimapDrawTpage;
extern TILE g_WorldMapMinimapMarkerTiles[WORLD_MAP_MINIMAP_MARKER_COUNT * 2];

// Four per frame.
extern POLY_G3 g_WorldMapMinimapArrowPrims[WORLD_MAP_MINIMAP_ARROW_COUNT * 2];

void WorldMapInitMinimapPrims(void) {
    POLY_FT4* pPrim;
    POLY_G3* pPoly;
    TILE* pTile;
    s32 i;

    pPrim = g_WorldMapMinimapQuads;
    setPolyFT4(pPrim);
    pPrim->x0 = WORLD_MAP_MINIMAP_X;
    pPrim->y0 = WORLD_MAP_MINIMAP_Y;
    pPrim->x1 = 311;
    pPrim->y1 = WORLD_MAP_MINIMAP_Y;
    pPrim->x2 = WORLD_MAP_MINIMAP_X;
    pPrim->y2 = 215;
    pPrim->x3 = 311;
    pPrim->y3 = 215;
    pPrim->u0 = 0;
    pPrim->v0 = 0x80;
    pPrim->u1 = 0x7F;
    pPrim->v1 = 0x80;
    pPrim->u2 = 0;
    pPrim->v2 = 0xFF;
    pPrim->u3 = 0x7F;
    pPrim->v3 = 0xFF;
    pPrim->r0 = WORLD_MAP_SHADE_NEUTRAL;
    pPrim->g0 = WORLD_MAP_SHADE_NEUTRAL;
    pPrim->b0 = WORLD_MAP_SHADE_NEUTRAL;
    pPrim->tpage = GetTPage(0, 0, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
    pPrim->clut = GetClut(0x100, WORLD_MAP_CLUT_VRAM_Y);
    SetSemiTrans(pPrim, 1);
    pPrim[1] = pPrim[0];
    SetDrawTPage(&g_WorldMapMinimapDrawTpage, 1, 0, GetTPage(0, WORLD_MAP_TPAGE_ABR_FULL, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y));
    pPoly = g_WorldMapMinimapArrowPrims;
    for (i = 0; i < WORLD_MAP_MINIMAP_ARROW_COUNT * 2; i++, pPoly++) {
        setPolyG3(pPoly);
        pPoly->r0 = 0xFF;
        pPoly->g0 = 0x40;
        pPoly->b0 = 0x40;
        pPoly->r1 = 0;
        pPoly->g1 = 0;
        pPoly->b1 = 0;
        pPoly->r2 = 0;
        pPoly->g2 = 0;
        pPoly->b2 = 0;
        SetSemiTrans(pPoly, 1);
    }
    pTile = g_WorldMapMinimapMarkerTiles;
    for (i = 0; i < WORLD_MAP_MINIMAP_MARKER_COUNT * 2; i++, pTile++) {
        setTile(pTile);
        pTile->r0 = 0x80;
        pTile->g0 = 0x80;
        pTile->b0 = 0x10;
        pTile->w = 2;
        pTile->h = 2;
    }
}

// The world map's scratchpad block. RotMatrix writes the rotation vector at 0xB8 and the
// three translation words of the GTE matrix the map is projected through sit at 0x104; the
// 3x3 part of that matrix (0xF0) is addressed separately because it is a raw GTE block.
typedef struct {
    /* 0x000 */ u8 pad0[0xB8];
    /* 0x0B8 */ SVECTOR rotation;
    /* 0x0C0 */ u8 padC0[0x44];
    /* 0x104 */ s32 matrixTransX;
    /* 0x108 */ s32 matrixTransY;
    /* 0x10C */ s32 matrixTransZ;
} WorldMapScratch; // Size: 0x110

extern SVECTOR g_WorldMapMinimapArrowVertices[];
extern u16 g_WorldMapMinimapMarkerPositions[WORLD_MAP_MINIMAP_MARKER_COUNT * 2]; // an x and a y each

// Draws the minimap's arrows and markers: each set bit of the visibility word places one
// marker.
void WorldMapDrawMinimap(void) {
    WorldMapScratch* pScratch;
    POLY_G3* pTri;
    TILE* pTile;
    SVECTOR* pVertex;
    s32* pTarget;
    u32* pTileFlags;
    MATRIX* pGteMatrix;
    u32 nTileFlags;
    s32 nTransY;
    s32 i;

    pScratch = (WorldMapScratch*)0x1F800000;
    pVertex = g_WorldMapMinimapArrowVertices;
    pTri = &g_WorldMapMinimapArrowPrims[g_WorldMapPrimPacketIndex * WORLD_MAP_MINIMAP_ARROW_COUNT];
    // the scroll the camera follows is one x/y/z triple, so both ends come off one base
    for (i = 0, pGteMatrix = (MATRIX*)0x1F8000F0, pTarget = &g_WorldMapScrollTarget; i < WORLD_MAP_MINIMAP_ARROW_COUNT; i++, pVertex += 3, pTri++) {
        pScratch->rotation.vy = 0;
        pScratch->rotation.vx = 0;
        pScratch->rotation.vz = g_WorldMapCameraRot.vy;
        RotMatrix(&pScratch->rotation, pGteMatrix);
        pScratch->matrixTransX = (pTarget[0] >> 12) / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_X + (WORLD_MAP_MINIMAP_X - WORLD_MAP_SCREEN_WIDTH / 2);
        pScratch->matrixTransZ = g_WorldMapProjectionDistance;
        nTransY = (pTarget[2] >> 12) / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_Z + WORLD_MAP_MINIMAP_Y;
        pScratch->matrixTransY = nTransY - g_WorldMapScreenCenterY;
        gte_SetRotMatrixRows_gpr(pGteMatrix);
        gte_SetTransMatrix_gpr(pGteMatrix);
        gte_ldv3(pVertex, pVertex + 1, pVertex + 2);
        gte_rtpt();
        gte_stsxy3(&pTri->x0, &pTri->x1, &pTri->x2);
        addPrim(g_WorldMapRenderContext->pOt, pTri);
    }

    // one bit per marker
    pTileFlags = (u32*)&g_GameState.fieldScriptMemory[WORLD_MAP_VAR_MINIMAP_MARKERS];
    addPrim(g_WorldMapRenderContext->pOt, &g_WorldMapMinimapDrawTpage);
    nTileFlags = *pTileFlags;
    pTile = &g_WorldMapMinimapMarkerTiles[g_WorldMapPrimPacketIndex * WORLD_MAP_MINIMAP_MARKER_COUNT];
    for (i = 0; i < WORLD_MAP_MINIMAP_MARKER_COUNT; i++, pTile++) {
        if (nTileFlags & 1) {
            switch (i) {
            // three markers are pinned to a world position instead of the position table:
            // the script position, the position a script set, and the player's saved position.
            case WORLD_MAP_MINIMAP_MARKER_SCRIPT_POS:
                pTile->x0 = *(u16*)&g_GameState.scriptPosX / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_X + (WORLD_MAP_MINIMAP_X - 1);
                pTile->y0 = *(u16*)&g_GameState.scriptPosZ / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_Z + (WORLD_MAP_MINIMAP_Y - 1);
                break;
            case WORLD_MAP_MINIMAP_MARKER_DRIFT_MODEL:
                pTile->x0 = g_GameState.driftModelX / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_X + (WORLD_MAP_MINIMAP_X - 1);
                pTile->y0 = g_GameState.driftModelZ / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_Z + (WORLD_MAP_MINIMAP_Y - 1);
                break;
            case WORLD_MAP_MINIMAP_MARKER_WAYPOINT_MODEL:
                pTile->x0 = g_GameState.waypointModelX / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_X + (WORLD_MAP_MINIMAP_X - 1);
                pTile->y0 = g_GameState.waypointModelZ / WORLD_MAP_MINIMAP_UNITS_PER_PIXEL_Z + (WORLD_MAP_MINIMAP_Y - 1);
                break;
            default:
                pTile->x0 = g_WorldMapMinimapMarkerPositions[i * 2] + WORLD_MAP_MINIMAP_X;
                pTile->y0 = g_WorldMapMinimapMarkerPositions[i * 2 + 1] + WORLD_MAP_MINIMAP_Y;
                break;
            }
            addPrim(g_WorldMapRenderContext->pOt, pTile);
        }
        nTileFlags >>= 1;
    }
    addPrim(g_WorldMapRenderContext->pOt, &g_WorldMapMinimapQuads[g_WorldMapPrimPacketIndex]);
}

void WorldMapAllocShadowBuffers(void) {
    SVECTOR* pSlot;
    POLY_FT4* pPrim;
    WorldMapBlock16* pSrc;
    WorldMapBlock16* pDst;
    WorldMapBlock16* pEnd;
    s32 i;

    g_WorldMapShadows = HeapAlloc(WORLD_MAP_SHADOW_COUNT * sizeof(SVECTOR), 0);
    g_WorldMapShadowPrims[0] = HeapAlloc(WORLD_MAP_SHADOW_COUNT * sizeof(POLY_FT4), 0);
    g_WorldMapShadowPrims[1] = HeapAlloc(WORLD_MAP_SHADOW_COUNT * sizeof(POLY_FT4), 0);
    pSlot = g_WorldMapShadows;
    for (i = WORLD_MAP_SHADOW_COUNT - 1; i != -1; i--) {
        pSlot->vz = 0;
        pSlot->vy = 0;
        pSlot->vx = 0;
        pSlot++;
    }
    pPrim = (POLY_FT4*)g_WorldMapShadowPrims[0];
    for (i = WORLD_MAP_SHADOW_COUNT - 1; i != -1; i--) {
        setPolyFT4(pPrim);
        pPrim->r0 = 0x40;
        pPrim->g0 = 0x40;
        pPrim->b0 = 0x48;
        pPrim->u0 = 0x80;
        pPrim->v0 = 0xF0;
        pPrim->u1 = 0x8F;
        pPrim->v1 = 0xF0;
        pPrim->u2 = 0x80;
        pPrim->v2 = 0xFF;
        pPrim->u3 = 0x8F;
        pPrim->v3 = 0xFF;
        pPrim->clut = GetClut(WORLD_MAP_SHADOW_CLUT_VRAM_X, WORLD_MAP_CLUT_VRAM_Y);
        pPrim->tpage = GetTPage(0, 0, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
        SetSemiTrans(pPrim, 1);
        pPrim++;
    }
    pSrc = (WorldMapBlock16*)g_WorldMapShadowPrims[0];
    pDst = (WorldMapBlock16*)g_WorldMapShadowPrims[1];
    // the copy is the whole slot prim buffer, counted in WorldMapBlock16 units
    pEnd = pSrc + WORLD_MAP_SHADOW_COUNT * sizeof(POLY_FT4) / sizeof(WorldMapBlock16);
    do {
        *pDst++ = *pSrc++;
    } while (pSrc != pEnd);
    g_WorldMapShadowCount = 0;
}
