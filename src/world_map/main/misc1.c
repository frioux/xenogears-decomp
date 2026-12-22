#include "common.h"
#include "main/game.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/archive.h"
#include "system/controller.h"
#include "system/memory.h"

#define WORLD_MAP_TILE_GROUP_COUNT 16

// the grid's rotation advances by this much every frame
#define WORLD_MAP_GRID_ANGLE_STEP 64

// the GTE projection distance the map is drawn and fogged through
#define WORLD_MAP_PROJECTION_DISTANCE 256

// the two buffers every map draw/disp env covers: one screen each, one frame apart
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216

// the four quads the frame projects out of g_WorldMapQuadVertices, and one POLY_FT4 per quad
#define WORLD_MAP_QUAD_COUNT 4

// the slot pool WorldMapAllocPrimBuffers holds, one WorldMapSlot and one POLY_FT4 each
#define WORLD_MAP_SLOT_COUNT 16

// the two per-frame map work buffers
#define WORLD_MAP_WORK_BUFFER_SIZE 4096

// one swap buffer's ordering table holds this many entries; drawing starts at the last one
#define WORLD_MAP_OT_SIZE 0x400

// archive entries loaded before the map data itself exists
#define WORLD_MAP_SOUND_ARCHIVE_INDEX 0x24
#define WORLD_MAP_COMPRESSED_MAP_ARCHIVE_INDEX 0x25
#define WORLD_MAP_MENU_RESOURCES_ARCHIVE_INDEX 0x26

// where the tile and slot textures live in VRAM: one texture page, and the CLUT row its palettes sit in
#define WORLD_MAP_TEXTURE_VRAM_X 0x380
#define WORLD_MAP_TEXTURE_VRAM_Y 0x100
#define WORLD_MAP_CLUT_VRAM_Y 0x1FE

// the CLUT column of the tile prims' palettes and of the slot prims' palettes
#define WORLD_MAP_TILE_CLUT_VRAM_X 0x110
#define WORLD_MAP_SLOT_CLUT_VRAM_X 0x120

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

// g_WorldMapAreaId while no map area is loaded

extern int ArchiveDecodeAlignedSize(unsigned int entryIndex);
extern void ArchiveReadFileToBuffer(s32 index, void* pBuffer, u32 arg2, u32 flags);
extern void ArchiveStartStreamQueue(StreamDataQueueEntry* pQueue, int arg1, int arg2);
extern void WorldMapGetGameStatePosition(void* pVector);

// The stream request table at g_WorldMapStreamQueue: g_WorldMapStreamQueue and the D_ symbols
// that follow are its entries, one object each, NOT g_WorldMapStreamQueue[n]. Round 359 measured the
// indexed spelling on both WorldMapQueue*FileLoads bodies and it changes the instruction stream:
// one `StreamDataQueueEntry[]` object makes gcc materialise the base into $s0 in the prologue
// (WorldMapQueueFileLoads 344 bytes vs retail's 340, frame 0x20 vs 0x18, and `move a0,s0` at the
// ArchiveStartStreamQueue call), and the entry-0 store then folds into the `la` gcc emits for the
// queue argument (WorldMapQueueTwoFileLoads 160 bytes vs retail's 164). Retail reaches every entry
// field through its own %hi/%lo absolute symbol, which is what the per-entry objects reproduce.
// g_WorldMapPlayerPosition/B0/B4 are the 12.4 fixed point position written by
// WorldMapGetGameStatePosition.
extern void* g_MenuResourcesFile;
extern void* g_MenuSedsFile;
extern void* g_WorldMapWorkBuffer1;
extern void* g_WorldMapWorkBuffer2;
extern s32 g_WorldMapMode;
extern void* g_WorldMapLoadedFileData;
extern void* g_WorldMapDecompressedMapData;
extern s32 g_WorldMapReloadFileIndex;
extern s32 g_WorldMapTexturePackFileIndex;
extern s32 g_WorldMapPlayerRotation;
extern void* g_WorldMapTexturePackData;
extern s32 g_WorldMapPlayerPosition;
extern s32 g_WorldMapPlayerPositionY;
extern s32 g_WorldMapPlayerPositionZ;
extern s32 g_WorldMapCompressedMapFileIndex;
extern s32 g_WorldMapSedsBankFileIndex;
extern StreamDataQueueEntry g_WorldMapStreamQueue;
// The queue seen as the array it is: WorldMapQueueThreeFileLoads reaches entry 0 through the base (retail
// stores it with a register, `sh v1,0(a0)`), and only the array type stops cse folding the
// base back into a bare %hi/%lo symbol store. The asm label keeps the reloc name the
// neighbours and the original object use for the same address.
extern StreamDataQueueEntry g_WorldMapStreamQueueEntries[] __asm__("g_WorldMapStreamQueue");
extern void* g_WorldMapStreamQueueEntryData;
extern StreamDataQueueEntry D_8009D400;
extern StreamDataQueueEntry D_8009D408;
extern StreamDataQueueEntry D_8009D410;
extern StreamDataQueueEntry D_8009D418;
extern StreamDataQueueEntry D_8009D420;
extern void* g_WorldMapCompressedMapData;
extern void* g_WorldMapPartyActorAnimFile0[3];
extern void* g_WorldMapActorAnimFiles[3];
extern s32 g_WorldMapQueuedCharacterCount;

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ u16 id;
    /* 0x4 */ s16 z;
    /* 0x6 */ u16 pad6;
} WorldMapPoint; // Size: 0x8

extern WorldMapPoint* g_WorldMapPoints;

// One of the two swap buffers at g_WorldMapGfxEnvs: the draw and disp env a frame is
// staged through, and the two ordering table heads it fills.
typedef struct {
    /* 0x00 */ DRAWENV drawEnv; // Size: 0x5C
    /* 0x5C */ DISPENV dispEnv; // Size: 0x14
    /* 0x70 */ u_long* pOt[2];
} WorldMapGfxEnv; // Size: 0x78

// The fog colour SetFarColor takes; func_800931D8 multiplies the texture colours by
// the same three factors.
typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
} WorldMapColorFactors; // Size: 0x3

extern s32 g_WorldMapPrimPacketIndex;
extern s32 g_WorldMapLoopActive;
extern WorldMapGfxEnv* g_WorldMapRenderContext;
extern WorldMapGfxEnv g_WorldMapGfxEnvs[2];
extern s32 g_WorldMapScrollTargetX;
extern u8 g_FieldPlayerWalkmeshMaterial;
extern u8 g_MenuDebugEnabled;
extern u16 g_WorldMapPad1Held;
extern u16 g_WorldMapPad1Pressed;
extern u16 g_WorldMapPad1Released;
extern u16 g_WorldMapPad2Pressed;
extern u16 g_WorldMapPad2Released;
extern u16 g_WorldMapPad2Held;
extern u_char g_WorldMapCdSyncResult;
extern u8 g_WorldMapMode4AreaRect[];
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapFadeActive;
extern s32 g_WorldMapMode4EntryTriggered;
extern s32 g_WorldMapExpiredTimerCount;
extern s32 g_WorldMapMode;
extern s32 g_WorldMapFadeLevel;
extern s16 g_WorldMapAreaId;
extern s16 g_WorldMapMode4AreaId;
extern s32 g_WorldMapAreaMode;
// The area record g_WorldMapAreaRect points at: the layout src/world_map/main/misc14 walks.
typedef struct {
    /* 0x0 */ s16 left;
    /* 0x2 */ s16 top;
    /* 0x4 */ s16 width;
    /* 0x6 */ s16 height;
    /* 0x8 */ s16 kind;
    /* 0xA */ s16 unkA;
    /* 0xC */ u16 value;
    /* 0xE */ s16 mode;
} WorldMapRect; // Size: 0x10

extern WorldMapRect* g_WorldMapAreaRect;
extern u8 g_SoundEffectBankIndex;
extern u8 g_MenuOverlayIndex;
extern u8 g_ShopIndex;

extern int ControllerPopState(void);
extern int ControllerGetType(int controllerIndex);
extern s16 WorldMapGetTileHalfIndex(void* p);
extern s32 WorldMapPickWeightedTile(void* p, s32 arg1);
extern s32 WorldMapUpdateLoadQueue(void);
extern void WorldMapWaitForQueuedLoads(void);
extern void WorldMapUpdateSlots(void);
extern void WorldMapEnterMenuMode(void);
extern void WorldMapExitMenuMode(void);
extern void WorldMapFlushDrawAndCache(void);
extern void WorldMapWaitForButtonRelease(void);
extern void WorldMapWaitForControllerConnected(void);
extern void WorldMapUpdateTileAnimEntries(void);
extern void WorldMapUpdateFrameAnimEntries(void);
extern void MenuMain(void);
extern void GfxSetRenderContext(int context);
extern void GfxFlushImageList(void);
extern void SpriteAnimFrameListFlush(void);
extern void GameCheckAndHandleSoftReset(void);

typedef struct {
    /* 0x0 */ void (*pQueueLoads)(void);
    /* 0x4 */ void (*pInit)(void);
    /* 0x8 */ void (*pFree)(void);
} WorldMapAreaHandlers; // Size: 0xC

extern WorldMapAreaHandlers D_8009A058[];
extern s32 g_WorldMapInitModeIndex;
extern s32 g_WorldMapExitFlag;
extern s32 D_8009BD0C;
extern s32 D_8009C5A8;
extern s32 g_WorldMapAreaIndex;
extern u16 g_WorldMapViewRotationY;
extern u16 g_WorldMapWaypointTileX[8];
extern u16 g_WorldMapWaypointTileZ[8];
extern u16 g_NextMapId;
extern u16 g_NextMapRotationY[2];
extern u16 g_NextMapFlags[];
extern u8 g_GfxSpritesUseBaseMatrix;
extern u8 g_GameSelectedSkinLoadPending;
extern u8 g_SoundBankLoadBuffer[];
extern void* g_SoundPendingAudioManager;
extern void* g_SoundAudioManager;
extern s32 g_WorldMapExtraFileIndex;
extern void* g_WorldMapExtraFileBuffer;

extern void ControllerUpdate(void);
extern void ControllerResetState(void);
extern void WorldMapInitLoadQueues(void);
extern void WorldMapAllocWorkBuffers(void);
extern void func_80073300(void);
extern void WorldMapSetLevelFileIndices(s32 flags, s32 scriptValue);
extern s32 WorldMapFindAreaOfModeAtPosition(void* pPosition, s32 index, s32 mode);
extern void LoadGameStateOverlay(s32 state);
extern void ChangeGameState(s32 state);
extern void* SoundCreateAudioManagerOnHeap(void* pFile);
extern void SoundPlayAudioManager(void* pManager, s32 volume, s32 arg2);
extern void SoundStopAllAudioManagers(void);

// The overlay's entry point: sets up the hardware and the level the game state asks for,
// runs the area handlers and the frame loop, then hands over to the next game state.
void func_80070CFC(void) {
    RECT rect;
    s32 i;
    void* pBank;
    WorldMapRect* pRect;

    WorldMapFlushDrawAndCache();
    DrawSync(0);
    Vsync(0);
    VSyncCallback(ControllerUpdate);
    InitGeom();
    g_GfxSpritesUseBaseMatrix = 1;
    if (g_GameState.nextMapFlags == 0) {
        // a debug start: nothing asked for a map
        g_GameState.unk231E = 0xFFF;
        g_GameState.entryAngle = 0xC00;
        g_GameState.mapNum = 0x400;
        g_GameState.nextMapFlags = 1;
        g_GameState.worldMapState = 0x4003;
        g_GameState.scriptPosX = 0x6680;
        *(u16*)&g_GameState.scriptPosY = 0xFF00;
        g_GameState.scriptPosZ = 0x2A00;
        g_GameState.worldMapPosZ = 0x2C00;
        g_GameState.partyMembers[1] = 0xA;
        g_GameState.characters[0].gearId = 0xF;
        g_GameState.characters[1].gearId = 2;
        g_GameState.characters[3].gearId = 4;
        g_GameState.partyMembers[2] = 5;
        g_GameState.characters[4].gearId = 5;
        g_GameState.characters[5].gearId = 6;
        g_GameState.characters[7].gearId = 7;
        g_GameState.characters[8].gearId = 8;
        g_GameState.characters[2].gearId = 3;
        g_GameState.characters[9].gearId = 3;
        g_GameState.worldMapMenuActive = 1;
        g_GameState.scriptAngle = 0;
        g_GameState.worldMapPosX = 0x7580;
        g_GameState.worldMapPlayerRotation = 0;
        g_GameState.partyMembers[0] = 0;
        g_GameState.gearRide[0] = 0;
        g_GameState.gearRide[1] = 0;
        g_GameState.gearRide[2] = 0;
        g_GameState.characters[6].gearId = 9;
        g_GameState.characters[10].gearId = 9;
        g_GameState.fieldScriptMemory[0x15] = 0x400;
        g_GameState.fieldScriptMemory[0x16] = 0x7500;
        g_GameState.fieldScriptMemory[0x17] = 0x2E58;
        g_GameState.fieldScriptMemory[0x18] = 0x400;
        g_GameState.fieldScriptMemory[0x19] = 0x7580;
        g_GameState.fieldScriptMemory[0x1A] = 0x2E58;
        g_GameState.fieldScriptMemory[0x1B] = 0x400;
        g_GameState.fieldScriptMemory[0x1C] = 0x7600;
        g_GameState.fieldScriptMemory[0x1D] = 0x2E58;
        g_GameState.playerTileIndex = 1;
        g_GameState.playerMapPosX = g_WorldMapWaypointTileX[g_GameState.playerMapPosZ];
        *(s32*)&g_GameState.fieldScriptMemory[0xFE] = 0x07FFFFFF;
        g_GameState.playerMapPosZ = g_WorldMapWaypointTileZ[g_GameState.playerMapPosZ];
    }
    HeapChangeCurrentUser(3, NULL);
    ArchiveSetIndex(0x24, 0);
    WorldMapInitLoadQueues();
    WorldMapAllocWorkBuffers();
    func_80073300();
    if (g_GameState.nextMapFlags & 0x8000) {
        g_WorldMapInitModeIndex = 1;
    } else {
        g_WorldMapInitModeIndex = 0;
    }
    g_WorldMapExitFlag = 0;
    D_8009BD0C = (g_GameState.mapNum & 0x3FFF) - 0x400;
    g_WorldMapAreaIndex = g_GameState.unk231E;
    g_WorldMapPlayerRotation = g_GameState.entryAngle;
    D_8009C5A8 = g_GameState.nextMapFlags & 0x7FFF;
    g_GameState.nextMapFlags = D_8009C5A8;
    WorldMapSetLevelFileIndices(D_8009C5A8, g_GameState.fieldScriptMemory[0]);

    if (D_8009A058[D_8009C5A8].pQueueLoads != NULL) {
        D_8009A058[D_8009C5A8].pQueueLoads();
    }
    while (g_WorldMapAreaMode >= 2) {
        D_8009A058[D_8009C5A8].pInit();
        WorldMapUpdateSlots();
        DrawSync(0);
        Vsync(0);
        ControllerResetState();
        g_WorldMapInitModeIndex = g_WorldMapAreaMode;
        WorldMapMainLoop();
        D_8009A058[D_8009C5A8].pFree();
    }

    switch (g_WorldMapAreaMode) {
    case 0:
        LoadGameStateOverlay(1);
        ChangeGameState(1);
        if (g_WorldMapExitFlag == 0) {
            if (g_WorldMapAreaRect->mode == 3) {
                WorldMapFindAreaOfModeAtPosition(&g_WorldMapScrollTargetX, 3, g_GameState.fieldScriptMemory[0]);
            }
            pRect = g_WorldMapAreaRect;
            g_GameState.entryAngle = g_WorldMapViewRotationY;
            g_GameState.mapNum = pRect->kind;
            g_GameState.nextMapFlags = pRect->unkA;
        }
        g_GameState.fieldScriptMemory[2] = D_8009BD0C + 0x400;
        break;
    case 1:
        LoadGameStateOverlay(2);
        ChangeGameState(2);
        g_GameSelectedSkinLoadPending = 0;
        for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
            g_GameState.savedGearRide[i] = g_GameState.gearRide[i];
        }
        SoundStopAllAudioManagers();
        pBank = g_WorldMapExtraFileBuffer;
        memcpy(g_SoundBankLoadBuffer, pBank, ArchiveDecodeAlignedSize(g_WorldMapExtraFileIndex));
        g_SoundPendingAudioManager = g_SoundAudioManager;
        g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
        SoundPlayAudioManager(g_SoundAudioManager, 0x7F, 0);
        break;
    default:
        ChangeGameState(0);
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
        g_WorldMapPad2Pressed = 0;
        g_WorldMapPad2Released = 0;
        g_WorldMapPad2Held = 0;
        g_WorldMapPad1Pressed = 0;
        g_WorldMapPad1Released = 0;
        g_WorldMapPad1Held = 0;
        while (ControllerPopState() != 0) {
            g_WorldMapPad1Held |= g_C1ButtonState;
            g_WorldMapPad2Held |= g_C2ButtonState;
            g_WorldMapPad1Released |= g_C1ButtonStateReleased;
            g_WorldMapPad2Released |= g_C2ButtonStateReleased;
            g_WorldMapPad1Pressed |= g_C1ButtonStatePressedOnce;
            g_WorldMapPad2Pressed |= g_C2ButtonStatePressedOnce;
        }
        // hold the frame until a load lands
        while (WorldMapUpdateLoadQueue() == WORLD_MAP_LOAD_QUEUE_PENDING) {
            Vsync(0);
        }
        CdSync(1, &g_WorldMapCdSyncResult);
        pEnv = g_WorldMapGfxEnvs;
        if (g_WorldMapRenderContext == pEnv) {
            pEnv++;
        }
        g_WorldMapRenderContext = pEnv;
        g_WorldMapPrimPacketIndex = (g_WorldMapPrimPacketIndex == 0);
        ClearOTagR(pEnv->pOt[0], WORLD_MAP_OT_SIZE);
        GfxSetRenderContext(g_WorldMapPrimPacketIndex);
        SpriteAnimFrameListFlush();
        WorldMapUpdateSlots();
        DrawSync(0);
        Vsync(2);
        GameCheckAndHandleSoftReset();
        PutDispEnv(&g_WorldMapRenderContext->dispEnv);
        PutDrawEnv(&g_WorldMapRenderContext->drawEnv);
        if (g_FieldPlayerWalkmeshMaterial == 0 && g_WorldMapL2R2PressEdge != 0 && g_WorldMapFadeActive == 0
            && g_WorldMapMode4EntryTriggered == 0 && g_WorldMapAreaId == WORLD_MAP_AREA_NONE
            && g_WorldMapMode4AreaId == g_WorldMapAreaId && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredTimerCount == 0) {
            // L2+R2 leaves mode 4's map for the free-roaming map, but only from inside a
            // map whose player tile is a road end (half index 4 is the other kind)
            g_WorldMapL2R2PressEdge = 0;
            if (WorldMapGetTileHalfIndex(&g_WorldMapScrollTargetX) != 4) {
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
            && g_WorldMapExpiredTimerCount == 0 && (g_WorldMapPad1Released & CTRL_BTN_START) != 0) {
            WorldMapWaitForButtonRelease();
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered == 0 && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredTimerCount == 0 && ControllerGetType(0) == 0) {
            WorldMapWaitForControllerConnected();
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered == 0
            && g_WorldMapAreaId == WORLD_MAP_AREA_NONE
            && g_WorldMapMode4AreaId == g_WorldMapAreaId && g_WorldMapLoopActive != 0
            && g_WorldMapExpiredTimerCount != 0
            && WorldMapPickWeightedTile(&g_WorldMapScrollTargetX, g_GameState.fieldScriptMemory[0]) == 1) {
            // a mode 4 map's script ended: hand its party state and gear ride back to the
            // free-roaming map
            g_WorldMapLoopActive = 0;
            g_WorldMapAreaMode = 1;
            g_SoundEffectBankIndex = 0;
            g_GameState.savedGearRide[0] = g_GameState.gearRide[0];
            g_GameState.savedGearRide[1] = g_GameState.gearRide[1];
            g_GameState.savedGearRide[2] = g_GameState.gearRide[2];
        }
        g_WorldMapExpiredTimerCount = 0;
        if ((g_WorldMapPad1Released & CTRL_BTN_SELECT) != 0) {
            g_GameState.hideTileLayer ^= 1;
        }
        if (g_WorldMapFadeActive == 0 && g_WorldMapMode4EntryTriggered != 0 && g_WorldMapLoopActive != 0) {
            if (g_WorldMapMode > 0) {
                if (g_WorldMapMode < 4) {
                    WorldMapEnterMenuMode();
                    g_MenuOverlayIndex = 0;
                    g_MenuDebugEnabled = 0;
                    g_ShopIndex = 1;
                    WorldMapFlushDrawAndCache();
                    MenuMain();
                    WorldMapFlushDrawAndCache();
                    WorldMapExitMenuMode();
                } else if (g_WorldMapMode < 8) {
                    g_WorldMapLoopActive = 0;
                    g_WorldMapAreaMode = 0;
                    g_WorldMapAreaRect = (WorldMapRect*)g_WorldMapMode4AreaRect;
                    g_GameState.worldMapState |= 0x2000;
                }
            }
        } else {
            g_WorldMapMode4EntryTriggered = 0;
        }
        GfxFlushImageList();
        WorldMapUpdateTileAnimEntries();
        WorldMapUpdateFrameAnimEntries();
        SetGeomOffset(WORLD_MAP_SCREEN_WIDTH / 2, g_WorldMapFadeLevel);
        DrawOTag(g_WorldMapRenderContext->pOt[0] + (WORLD_MAP_OT_SIZE - 1));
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
    Vsync(0);
    PutDispEnv(&g_WorldMapGfxEnvs[1].dispEnv);
}

int WorldMapModeInitNop(void) {
    return 1;
}

extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapPathFrame;
extern s16 g_WorldMapSlotUpdateFlags;
extern s32 g_WorldMapScrollX;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapGridAngle;

extern void WorldMapBuildRotationMatrix(s32* p);
extern void func_80097244(s32* p);
extern void WorldMapEmitSpriteTrailEntries(void);
extern void func_80089C78(void);
extern void WorldMapDrawSlotSprites(void);
extern void WorldMapDrawGridTiles(void);
extern void func_800747DC(void);
extern void WorldMapDrawSpriteSets(void);
extern void WorldMapUpdateSlotGridOrigin(s32* p);
extern void WorldMapBuildTileIdGrid(s32* p);
extern void WorldMapWaitForLoadSlotFree(void);
extern void func_80098CC0(void);
extern void func_800983A0(s32* p);
extern void func_8009932C(u_long* pOt0, u_long* pOt1, s32* pState);
extern void func_80073B04(void);
extern void func_800737EC(void);
extern void func_80086798(void);
extern void func_800740B8(void);

s32 WorldMapUpdateFrameWithSlotProjection(void) {
    s32* pState;
    s32 pad[2];

    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildRotationMatrix(&g_WorldMapPathFrame);
    } else {
        func_80097244(&g_WorldMapPathFrame);
    }
    WorldMapEmitSpriteTrailEntries();
    func_80089C78();
    WorldMapDrawSlotSprites();
    WorldMapDrawGridTiles();
    func_800747DC();
    WorldMapDrawSpriteSets();
    WorldMapUpdateSlotGridOrigin(&g_WorldMapScrollX);
    if (g_WorldMapSlotUpdateFlags != 0) {
        WorldMapBuildTileIdGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForLoadSlotFree();
        func_80098CC0();
    }
    pState = &g_WorldMapCameraTarget;
    func_800983A0(pState);
    func_8009932C(g_WorldMapRenderContext->pOt[0], g_WorldMapRenderContext->pOt[1], pState);
    g_WorldMapGridAngle = g_WorldMapGridAngle + WORLD_MAP_GRID_ANGLE_STEP;
    func_80073B04();
    func_800737EC();
    func_80086798();
    if (g_GameState.hideTileLayer == 0) {
        func_800740B8();
    }
    return 1;
}
typedef struct {
    s16 fileIndex;
    s16 tileColumns;
    s16 tileRows;
    s16 areaMode;
} WorldMapTableEntry; // Size: 0x8

extern u16 g_WorldMapLevelThresholds[];
extern u16 g_WorldMapLevelCutoffs;
extern WorldMapTableEntry g_WorldMapLevelTable;
extern WorldMapTableEntry g_WorldMapAreaTable;
extern s32 g_WorldMapLevelIndex;
extern s32 g_WorldMapWdsFileIndex;
extern s32 g_WorldMapSoundBankFileIndex;
extern s32 g_WorldMapMode7SoundBankFileIndex;
extern s32 g_WorldMapGridImageFileIndex;
extern s32 g_WorldMapExtraFileIndex;
extern s32 g_WorldMapTileRows;
extern s32 g_WorldMapTileColumns;
extern s32 g_WorldMapGridColumnImageFileIndex;
extern s32 g_WorldMapAreaMode;

void WorldMapSetLevelFileIndices(s32 arg0, s32 arg1) {
    WorldMapTableEntry* pEntry;
    u16* pTable;
    s32 nLevel;

    if (arg0 < 8) {
        nLevel = 1;
        pTable = g_WorldMapLevelThresholds;
        if (arg1 >= g_WorldMapLevelCutoffs) {
            pTable++;
            do {
                pTable++;
                nLevel++;
            } while (arg1 >= *pTable);
        }
        pEntry = (WorldMapTableEntry*)(nLevel * 8 + (s32)&g_WorldMapLevelTable);
        g_WorldMapLevelIndex = nLevel - 1;
    } else {
        pEntry = (WorldMapTableEntry*)(arg0 * 8 + (s32)&g_WorldMapAreaTable);
    }
    g_WorldMapCompressedMapFileIndex = pEntry->fileIndex + 1;
    g_WorldMapTexturePackFileIndex = pEntry->fileIndex + 2;
    g_WorldMapReloadFileIndex = pEntry->fileIndex + 3;
    g_WorldMapWdsFileIndex = pEntry->fileIndex + 4;
    g_WorldMapSoundBankFileIndex = pEntry->fileIndex + 5;
    g_WorldMapSedsBankFileIndex = pEntry->fileIndex + 6;
    g_WorldMapMode7SoundBankFileIndex = pEntry->fileIndex + 7;
    g_WorldMapExtraFileIndex = pEntry->fileIndex + 8;
    g_WorldMapGridImageFileIndex = pEntry->fileIndex + 9;
    g_WorldMapGridColumnImageFileIndex = pEntry->fileIndex + 0xA;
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
    StreamDataQueueEntry* pQueue;

    for (i = 0; i < MAX_PARTY_MEMBERS; i++) {
        partyId = g_GameState.partyMembers[i];
        characterId = partyId;
        if (characterId != CHARACTER_ID_NONE) {
            g_WorldMapPartyActorAnimFile0[i] = HeapAlloc(ArchiveDecodeAlignedSize(characterId + 2), 0);
            gearId = g_GameState.characters[characterId].gearId;
            // loop 2's slot index: it only lands in $a0 if its live range starts down here
            j = gearId;
            nGearId = gearId;
            if (gearId != GEAR_ID_NONE) {
                g_WorldMapActorAnimFiles[i] = HeapAlloc(ArchiveDecodeAlignedSize(nGearId + 0x13), 0);
            } else {
                g_WorldMapActorAnimFiles[i] = 0;
            }
        } else {
            g_WorldMapActorAnimFiles[i] = 0;
            g_WorldMapPartyActorAnimFile0[i] = 0;
        }
    }
    i = 0;
    g_WorldMapQueuedCharacterCount = 0;
    for (j = 0; j < MAX_PARTY_MEMBERS; j++) {
        characterId = g_GameState.partyMembers[j];
        if (characterId != CHARACTER_ID_NONE) {
            g_WorldMapStreamQueueEntries[i].archiveIndex = characterId + 2;
            g_WorldMapStreamQueueEntries[i].pData = g_WorldMapPartyActorAnimFile0[j];
            g_WorldMapQueuedCharacterCount++;
            i++;
            nGearId = g_GameState.characters[characterId].gearId;
            if (nGearId != GEAR_ID_NONE) {
                g_WorldMapStreamQueueEntries[i].archiveIndex = nGearId + 0x13;
                g_WorldMapStreamQueueEntries[i].pData = g_WorldMapActorAnimFiles[j];
                i++;
            }
        }
    }
    g_WorldMapStreamQueueEntries[i].archiveIndex = 0;
    pQueue = &g_WorldMapStreamQueue;
    g_WorldMapStreamQueueEntries[i].pData = 0;
    ArchiveStartStreamQueue(pQueue, 0, 0);
}


void WorldMapQueueThreeFileLoads(void) {
    void* pBuffer;
    StreamDataQueueEntry* pQueue;

    g_WorldMapTexturePackData = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapTexturePackFileIndex), 1);
    g_WorldMapLoadedFileData = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapReloadFileIndex), 1);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapCompressedMapFileIndex), 1);
    pQueue = g_WorldMapStreamQueueEntries;
    g_WorldMapDecompressedMapData = pBuffer;
    D_8009D410.archiveIndex = 0;
    g_WorldMapStreamQueueEntryData = pBuffer;
    D_8009D410.pData = 0;
    pQueue->archiveIndex = g_WorldMapCompressedMapFileIndex;
    D_8009D400.archiveIndex = g_WorldMapTexturePackFileIndex;
    D_8009D408.archiveIndex = g_WorldMapReloadFileIndex;
    D_8009D400.pData = g_WorldMapTexturePackData;
    D_8009D408.pData = g_WorldMapLoadedFileData;
    ArchiveStartStreamQueue(pQueue, 0, 0);
}

void WorldMapQueueTwoFileLoads(void) {
    void* pBuffer;

    g_MenuResourcesFile = HeapAlloc(ArchiveDecodeAlignedSize(WORLD_MAP_MENU_RESOURCES_ARCHIVE_INDEX), 1);
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(WORLD_MAP_COMPRESSED_MAP_ARCHIVE_INDEX), 1);
    g_WorldMapStreamQueue.archiveIndex = WORLD_MAP_COMPRESSED_MAP_ARCHIVE_INDEX;
    g_WorldMapCompressedMapData = pBuffer;
    g_WorldMapStreamQueueEntryData = pBuffer;
    D_8009D400.archiveIndex = WORLD_MAP_MENU_RESOURCES_ARCHIVE_INDEX;
    D_8009D408.archiveIndex = 0;
    D_8009D408.pData = 0;
    D_8009D400.pData = g_MenuResourcesFile;
    ArchiveStartStreamQueue(&g_WorldMapStreamQueue, 0, 0);
}

extern s32 g_WorldMapAudioManagerLoaded;
extern s32 g_WorldMapWdsFileIndex;
extern s32 g_WorldMapSoundBankFileIndex;
extern s32 g_WorldMapMode7SoundBankFileIndex;
extern s32 g_WorldMapExtraFileIndex;
extern void* g_WorldMapWdsFileBuffer;
extern void* g_WorldMapSoundBankBuffer;
extern void* g_WorldMapMode7SoundBankBuffer;
extern void* g_WorldMapExtraFileBuffer;

void WorldMapQueueFileLoads(void) {
    void* pBuffer;

    g_WorldMapAudioManagerLoaded++;
    g_WorldMapStreamQueue.archiveIndex = g_WorldMapWdsFileIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapWdsFileIndex), 1);
    g_WorldMapWdsFileBuffer = pBuffer;
    g_WorldMapStreamQueueEntryData = pBuffer;
    D_8009D400.archiveIndex = g_WorldMapSoundBankFileIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex), 0);
    g_WorldMapSoundBankBuffer = pBuffer;
    D_8009D400.pData = pBuffer;
    D_8009D408.archiveIndex = g_WorldMapSedsBankFileIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapSedsBankFileIndex), 0);
    g_MenuSedsFile = pBuffer;
    D_8009D408.pData = pBuffer;
    D_8009D410.archiveIndex = g_WorldMapMode7SoundBankFileIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapMode7SoundBankFileIndex), 0);
    g_WorldMapMode7SoundBankBuffer = pBuffer;
    D_8009D410.pData = pBuffer;
    D_8009D418.archiveIndex = g_WorldMapExtraFileIndex;
    pBuffer = HeapAlloc(ArchiveDecodeAlignedSize(g_WorldMapExtraFileIndex), 0);
    g_WorldMapExtraFileBuffer = pBuffer;
    D_8009D418.pData = pBuffer;
    D_8009D420.archiveIndex = 0;
    D_8009D420.pData = 0;
    ArchiveStartStreamQueue(&g_WorldMapStreamQueue, 0, 0);
}

void WorldMapLoadSedsBank(void) {
    s32 nSize;

    nSize = ArchiveDecodeAlignedSize(g_WorldMapSedsBankFileIndex);
    g_MenuSedsFile = HeapAlloc(nSize, 0);
    ArchiveReadFileToBuffer(g_WorldMapSedsBankFileIndex, g_MenuSedsFile, 0, 0);
}

extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapMode4EntryTriggered;
extern s32 g_WorldMapL2R2Pressed;
extern s32 g_WorldMapL2R2PressedLast;
extern s32 g_WorldMapL2R2PressEdge;
extern s32 g_WorldMapWrapPositionsCallback;
extern s32 g_WorldMapFadeActive;
extern s32 g_WorldMapInitModeIndex;
extern s32 g_WorldMapAreaIndex;
extern int g_AnimScriptExtraTicks;
extern s16 g_SoundControlFlags;
extern u8 g_SoundBankLoadBuffer[];
extern void* g_SoundAudioManager;
extern void* g_SoundPendingAudioManager;
extern void* g_GameCurLoadedWDS;

// The slot handlers every map installs, and the extra list a level adds (indexed by
// g_WorldMapLevelIndex). Each table is terminated by a NULL enter handler.
typedef s32 (*WorldMapSlotHandler)();

typedef struct {
    /* 0x0 */ WorldMapSlotHandler pEnterHandler;
    /* 0x4 */ WorldMapSlotHandler pUpdateHandler;
} WorldMapSlotInitEntry; // Size: 0x8

extern WorldMapSlotInitEntry g_WorldMapSlotInitEntries[];
extern WorldMapSlotInitEntry* g_WorldMapLevelSlotInitEntries[];

extern void WorldMapQueueThreeFileLoads(void);
extern s32 ArchiveDataSync(void);
extern void ArchiveCdDataSync(s32);
extern s32 Vsync(s32);
extern void SystemTransferPaletteToVRAM(s32, s32);
extern void WorldMapDecompressMapTables(void);
extern void WorldMapAllocSlotPool(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern void SoundStopAllAudioManagers(void);
extern void SoundDestroyAudioManager(void* pManager);
extern void WorldMapSetPlayerPositionFromPoint(s32 areaIndex);
extern void WorldMapLoadState(void);
extern void WorldMapSyncGearRideActors(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void func_800736DC(void);
extern void WorldMapInitSemiTransPrims(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void GfxAllocateWorkBuffers(s32 size, s32 flags);
extern void WorldMapAllocPrimBuffers(void);
extern void WorldMapAllocTileVertexBuffers(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapSetupMapPrims(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void* SoundLoadWdsFile(void* pBuffer, s32 arg1);
extern void WorldMapSetGridPosition(void* pPosition);
extern s32 WorldMapUpdateLoadQueue(void);
extern s32 WorldMapGetQueuedLoadCount(void);
extern void WorldMapRefreshGrid(void* pTarget);
extern void WorldMapWaitForQueuedLoads(void);
extern void SoundAddSedsEntry(void* pFile);
extern void* SoundCreateAudioManagerOnHeap(void* pFile);
extern void SoundPlayAudioManager(void* pManager, s32 volume, s32 arg2);
extern void SoundReloadAudioManagerSamples(void* pManager, s32 volume, s32 arg2);
extern void WorldMapInitSpriteGroupSprites(s32 arg0, s32 arg1, s32 arg2);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocSemiTransPrimBuffers(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern void WorldMapInitRandomTimers(void);
extern void WorldMapWrapTileVertexPositions(void);
extern void WorldMapSetSlotEnterHandler(WorldMapSlotHandler pHandler, s32 index);
extern void WorldMapAddSlot(WorldMapSlotHandler pEnterHandler, WorldMapSlotHandler pUpdateHandler);

extern s32 WorldMapModeInitFadeRect();
extern s32 WorldMapInitPartyActorSlotSprite();
extern s32 WorldMapModeInitCharacterSprite1();
extern s32 WorldMapModeInitCharacterSprite2();
extern s32 WorldMapModeInitPartyActor0();
extern s32 WorldMapModeInitPartyActor1();
extern s32 WorldMapModeInitPartyActor2();
extern s32 WorldMapModeInitGroupRotations();
extern s32 WorldMapModeInitSpriteSets2And3();
extern s32 WorldMapInitAreaNameString();
extern s32 func_80092DF8();
extern s32 WorldMapSetSceneSpriteSetParents();
extern s32 WorldMapSetLevelSpriteSetParents();
extern s32 WorldMapSetSceneLayerTPages();
extern s32 WorldMapHideSpriteSetGroups();

/* best: 99.81% (1892 bytes = retail exact size), 42 differing lines. Retail's store group is
   li v1,1 / li v0,2 / sw g_WorldMapTpageAbr / li v0,4 / sw g_WorldMapDrawMode / lui+addiu the
   callback address / five zero stores / sw v1 g_AnimScriptExtraTicks / sw v1
   g_WorldMapFadeActive / sw v0 callback. This body emits the AnimScriptExtraTicks store right
   after the callback address, before the zeros. Measured (every body below is 1892 bytes, so
   this is an ordering tie in one 3-instruction cluster, not a size problem):
   - parked body, re-measured: 99.81.
   - both `= 1` stores cast to `*(volatile s32 *)&`: NO effect, byte-identical output - gcc
     2.7.2's pre-reload scheduler does not treat a volatile store as a barrier against plain
     stores, so volatile is not the escape here.
   - callback assignment moved before the zeros: 99.32 - the callback store then follows its la.
   - the two `= 1` stores wrapped in `do { } while (0)`: THE DO-WHILE IS THE BARRIER, the pair
     stays after the five zero stores exactly as retail has them (99.46). What is then left is
     the `li`, which lands after the DrawMode store in v0 where retail has it at the head in v1,
     and the callback address takes v1 instead of retail's v0.
   - that body plus `void* pCallback` (assigned before the zeros, stored last): the lui/addiu is
     then early like retail's, still 99.46 with the same li/register residual.
   - an `s32 nActive = 1` local used by both stores: 99.46, identical body; where it is
     established (before or after the matrix copy) changes nothing, sched places the li.
   - permute.sh 3 min, 1242 iterations, from the do-while body: PERMUTER_NONE base=250.
   So every instruction but that cluster is identical here, and the cluster is one sched1
   decision: which of the constant `li` and the address `la` it hoists first, and therefore
   which of them gets v0.
   Earlier rounds: retail's own source order (zeros, then both `= 1`, then the callback) 98.88 -
   cc1 hoists both `= 1` stores above the zeros; do-while 0 with the two `= 1` last: check_bin
   MISMATCH. Two permuter runs (8 min 2989 iters, 3 min 1116 iters) stop at 80 and 70 by
   chaining two zero stores into one assignment, which reverses them - rejected as wrong code.
   Kept from an earlier permuter run: `pLoadBuffer = g_SoundBankLoadBuffer;` at the head of the
   0-branch, used as memcpy dst (memcpy otherwise keeps &g_SoundBankLoadBuffer in a saved
   register where retail rematerialises the address into a0).
   Reloc-only differences on the same diff: g_WorldMapSlotInitEntries[nSlot].pUpdateHandler
   prints as an addend-4 access on the table base where retail names D_80099E90 (identical
   linked bytes), and the switch table operand prints .rodata where retail names jtbl_8006FAF4.
   This function owns jtbl_8006FAF4 (6 words), so an un-park must land check_bin.sh world_map. */
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc1", func_80072238);
#else
void func_80072238(void) {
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
    MoveImage(&rect, 0x2C0, 0x100);
    DrawSync(0);
    WorldMapDrawFadeFrames(0x40, 0, 4, 2);
    ArchiveCdDataSync(0);
    WorldMapQueueThreeFileLoads();
    while (ArchiveDataSync() >= 3) {
    }
    WorldMapDecompressMapTables();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_AnimScriptExtraTicks = 1;
    g_WorldMapTpageAbr = 2;
    g_WorldMapDrawMode = 4;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapL2R2Pressed = 0;
    g_WorldMapL2R2PressedLast = 0;
    g_WorldMapL2R2PressEdge = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapFadeActive = 1;
    g_WorldMapWrapPositionsCallback = (s32)WorldMapWrapTileVertexPositions;
    WorldMapComputeClipPlaneVectors();
    if (g_WorldMapInitModeIndex == 0) {
        SoundFreeLoadedWdsAndAudioManager();
    } else {
        SoundStopAllAudioManagers();
        SoundDestroyAudioManager(g_SoundAudioManager);
        g_SoundAudioManager = g_SoundPendingAudioManager;
        g_SoundPendingAudioManager = NULL;
    }
    if (g_GameState.worldMapMenuActive != 0) {
        WorldMapSetPositionFromState();
    } else if (g_WorldMapInitModeIndex == 0) {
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
    func_800736DC();
    WorldMapInitSemiTransPrims();
    WorldMapRelocateMapEntryOffsets();
    GfxAllocateWorkBuffers(0x1400, 0);
    WorldMapAllocPrimBuffers();
    WorldMapAllocTileVertexBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupMapPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    if (g_WorldMapInitModeIndex == 0) {
        g_GameCurLoadedWDS = SoundLoadWdsFile(g_WorldMapWdsFileBuffer, 0);
    }
    ArchiveSetIndex(WORLD_MAP_SOUND_ARCHIVE_INDEX, 0);
    if (g_WorldMapInitModeIndex == 0) {
        WorldMapSetGridPosition(&g_WorldMapPlayerPosition);
        do {
            WorldMapUpdateLoadQueue();
            Vsync(0);
        } while (WorldMapGetQueuedLoadCount() >= 2);
    } else {
        WorldMapRefreshGrid(&g_WorldMapCameraTarget);
        WorldMapWaitForQueuedLoads();
    }
    if (g_WorldMapInitModeIndex == 0) {
        pLoadBuffer = g_SoundBankLoadBuffer;
        while (g_SoundControlFlags & 0x10) {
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
        SoundPlayAudioManager(g_SoundAudioManager, 0x7F, 0);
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
        SoundReloadAudioManagerSamples(g_SoundAudioManager, 0x7F, 0xF0);
    }
    switch (g_WorldMapInitModeIndex) {
    case 0:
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
    case 1:
        WorldMapSetSlotEnterHandler(WorldMapModeInitFadeRect, 0);
        WorldMapSetSlotEnterHandler(WorldMapInitPartyActorSlotSprite, 1);
        WorldMapSetSlotEnterHandler(WorldMapModeInitCharacterSprite1, 2);
        WorldMapSetSlotEnterHandler(WorldMapModeInitCharacterSprite2, 3);
        WorldMapSetSlotEnterHandler(WorldMapModeInitPartyActor0, 4);
        WorldMapSetSlotEnterHandler(WorldMapModeInitPartyActor1, 5);
        WorldMapSetSlotEnterHandler(WorldMapModeInitPartyActor2, 6);
        WorldMapSetSlotEnterHandler(WorldMapModeInitGroupRotations, 7);
        WorldMapSetSlotEnterHandler(WorldMapModeInitSpriteSets2And3, 8);
        WorldMapSetSlotEnterHandler(WorldMapInitAreaNameString, 0xC);
        WorldMapSetSlotEnterHandler(func_80092DF8, 0xD);
        WorldMapSetSlotEnterHandler(WorldMapModeInitNop, 0xE);
        switch (g_WorldMapLevelIndex - 3) {
        case 0:
            WorldMapSetSlotEnterHandler(WorldMapSetSceneSpriteSetParents, 0xF);
            WorldMapSetSlotEnterHandler(WorldMapSetLevelSpriteSetParents, 0x10);
            break;
        case 1:
            WorldMapSetSlotEnterHandler(WorldMapSetSceneSpriteSetParents, 0xF);
            WorldMapSetSlotEnterHandler(WorldMapSetLevelSpriteSetParents, 0x10);
            WorldMapSetSlotEnterHandler(WorldMapSetSceneLayerTPages, 0x11);
            WorldMapSetSlotEnterHandler(WorldMapHideSpriteSetGroups, 0x13);
            break;
        case 2:
        case 3:
        case 4:
            WorldMapSetSlotEnterHandler(WorldMapSetSceneSpriteSetParents, 0xF);
            WorldMapSetSlotEnterHandler(WorldMapSetLevelSpriteSetParents, 0x10);
            // fallthrough
        case 5:
            WorldMapSetSlotEnterHandler(WorldMapSetSceneLayerTPages, 0x11);
            break;
        }
        break;
    }
    g_FieldPlayerWalkmeshMaterial = 0;
    if (g_WorldMapLevelIndex == 0) {
        WorldMapInitSpriteGroupSprites(0xE, 0, 0);
        g_FieldPlayerWalkmeshMaterial = 1;
    }
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocSemiTransPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    if (g_WorldMapInitModeIndex == 0) {
        WorldMapInitRandomTimers();
    }
    SystemTransferPaletteToVRAM(0x130, 0x1E0);
}
#endif

extern u16 g_NextMapFlags[];
extern void* g_WorldMapTilePrimBuffer;
extern void* g_WorldMapTilePrimBufferCopy;
extern s32 g_WorldMapAreaMode;
extern void* g_WorldMapPartyActorAnimFile0[3];
extern void* g_WorldMapActorAnimFiles[3];

extern void SoundSetAudioManagerVolumeWithFade(void* p, s32 arg1, s32 arg2);
extern void SoundStopAllElements(void);
extern void SoundRemoveSedsEntry(void* p);
extern void SpriteDestroy(void* p);
extern void WorldMapSaveState(void);
extern void WorldMapFreeAreaNameString(void);
extern void WorldMapFreeMode4AreaNameString(void);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeSpritePrimBuffers(void);
extern void GfxFreeWorkBuffers(void);
extern void WorldMapFreeTileVertexBuffers(void);
extern void WorldMapFreeSemiTransPrimBuffers(void);
extern void WorldMapFreePrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeGridImages(void);
extern void WorldMapFreeSlotPool(void);
extern void WorldMapFreeLoadQueues(void);

// The 0x80-byte slot table at g_WorldMapSlots; misc10.c declares it in full as
// WorldMapActor. This unit only reaches the sprite pointer.
typedef struct {
    /* 0x00 */ u8 unk0[0x4C];
    /* 0x4C */ void* pSprite;
    /* 0x50 */ u8 unk50[0x30];
} WorldMapSlotActor; // Size: 0x80

extern WorldMapSlotActor* g_WorldMapSlots;
void WorldMapFreeAreaResources(void) {
    s32 i;

    if (g_WorldMapAreaMode == 0) {
        SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, 0xF0);
    }
    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    for (i = 0; i < 0x40; i++) {
        if (g_WorldMapSlots[i].pSprite != NULL) {
            SpriteDestroy(g_WorldMapSlots[i].pSprite);
            g_WorldMapSlots[i].pSprite = NULL;
        }
    }
    if (g_WorldMapAreaMode == 1) {
        WorldMapSaveState();
        g_NextMapFlags[0] |= 0x8000;
    }
    WorldMapFreeAreaNameString();
    WorldMapFreeMode4AreaNameString();
    WorldMapFreeSpriteSets();
    WorldMapFreeSpritePrimBuffers();
    GfxFreeWorkBuffers();
    WorldMapFreeTileVertexBuffers();
    WorldMapFreeSemiTransPrimBuffers();
    WorldMapFreePrimBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeGridImages();
    HeapFree(g_WorldMapWorkBuffer1);
    HeapFree(g_WorldMapWorkBuffer2);
    HeapFree(g_WorldMapTilePrimBuffer);
    HeapFree(g_WorldMapTilePrimBufferCopy);
    HeapFree(g_WorldMapDecompressedMapData);
    for (i = 0; i < 3; i++) {
        if (g_WorldMapPartyActorAnimFile0[i] != NULL) {
            HeapFree(g_WorldMapPartyActorAnimFile0[i]);
        }
        if (g_WorldMapActorAnimFiles[i] != NULL) {
            HeapFree(g_WorldMapActorAnimFiles[i]);
        }
    }
    WorldMapFreeSlotPool();
    WorldMapFreeLoadQueues();
}

extern WorldMapColorFactors g_WorldMapColorFactors;
extern s32 g_WorldMapProjectionDistance;
extern s32 g_WorldMapAreaMode;

extern void SetNearColor(long rfc, long gfc, long bfc);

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
    SetFarColor(g_WorldMapColorFactors.r, g_WorldMapColorFactors.g, g_WorldMapColorFactors.b);
    nNear = 0x800;
    if (g_WorldMapAreaMode == 2) {
        nNear = 0xB00;
    }
    SetFogNearFar(nNear, 0xE80, g_WorldMapProjectionDistance);
}

extern void SetSemiTrans(void* p, s32 abe);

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
        setRGB0(pFt4, 0x80, 0x80, 0x80);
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
    Vsync(0);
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
        ClearOTagR(pEnv->pOt[0], WORLD_MAP_OT_SIZE);
        addPrim(&pEnv->pOt[0][1], &pFt4s[0]);
        addPrim(&pEnv->pOt[0][1], &pFt4s[1]);
        addPrim(&pEnv->pOt[0][1], &pFt4s[2]);
        nPrim ^= 1;
        // the sum has to stay integer arithmetic: `&pG4s[nPrim]` flips the addu operands
        pG4 = (POLY_G4*)(nPrim * sizeof(POLY_G4) + (s32)pG4s);
        setRGB0(pG4, i, i, i);
        setRGB1(pG4, i, i, i);
        setRGB2(pG4, i, i, i);
        setRGB3(pG4, i, i, i);
        addPrim(&pEnv->pOt[0][0], pG4);
        addPrim(&pEnv->pOt[0][0], pTpage);
        DrawSync(0);
        Vsync(0);
        PutDispEnv(&pEnv->dispEnv);
        PutDrawEnv(&pEnv->drawEnv);
        i += colorStep;
        DrawOTag(&pEnv->pOt[0][WORLD_MAP_OT_SIZE - 1]);
    }
    DrawSync(0);
    Vsync(0);
    PutDispEnv(&g_WorldMapGfxEnvs[1].dispEnv);
    HeapFree(pFt4s);
    HeapFree(pG4s);
    HeapFree(pTpage);
}


// best: 93.68%, 144 bytes vs retail's 152. Round 435: the merge is in jump optimisation, not
//    in the C - the compiled .s labels the shared block '$L83: $L84:' while the jump table keeps
//    both words, so retail's two DISTINCT 3-insn arms (j .L80073388 + addiu v0,7, twice) need two
//    different pseudos that regalloc later coalesced to v0; assigning one constant 7 to one local
//    in both arms is one CONST_INT and one reg, so every spelling merges. Measured this round:
//    if/else-if chain (hoping gcc's convert_to_switch builds the table): 66.53, no table emitted and
//    the two 7 bodies still merged to one conditional target; try_flags --gcc gcc-2.6.0-psx: 93.68,
//    same merge, so not a compiler-version question. Already measured in earlier rounds: separate
//    arms, 'case 3: case 4:', temp copy, double assignment, reordered labels, default between them.
//    Second residual, same cause: the value pseudo is a1 here, v0 in retail. The table itself is not
//    the blocker - this stub's table is the middle object of the unit's own rodata range at +0x18
//    (5 words + the 4-byte align pad), and a 5-word C table lands there exactly (range 0x4..0x50).
// best 93.68% (144 bytes = 2 insns short of retail 152). Round 484: root cause confirmed as gcc's cross-jumping (jump.c) merging case 3 and case 4 - both are byte-identical 2-insn arms ('j .L80073388' + 'li v0,7') at DIFFERENT addresses, which only a compiler that does not cross-jump emits; every source-identical spelling of two equal body cases fuses to one 'li a1,7;j' block (the .s labels it '$L83: $L84:'). New measurements this round: -O3 93.68 (same merge), gcc-2.7.2-cdk compile-failed. Second residual is downstream of the merge: the value pseudo lands in a1 where retail uses v0. Needs -fno-cross-jumping (a per-function flag, not allowed) or a unit preset whose jump.c does not cross-jump; do not retry source shapes.
// Round 583: re-measured on the live body - 93.68%, 144 bytes / 36 insns vs retail's 152 / 38, and the compiled .s prints the shared block as '$L114: $L115:' with the value in $5 (a1) in all three arms AND in the store ('sw a1') where retail has four separate 2-insn arms with the value in $2 (v0). The 2 missing instructions are exactly the second 7-arm, and the register residual is downstream: retail's 5th reference to the value is the arm ours merged away, so a1-vs-v0 is not a separate wall.
//    NEW, and it closes the compiler route: 'strings tools/gcc-2.7.2-psx/cc1 | grep -i jumping' lists only cse-follow-jumps and thread-jumps, i.e. gcc 2.7.2 does not register -fcross-jumping either (round 550 established the same for 2.6.0 and for -fno-thread-jumps), so no preset, cc1 flag or compiler under tools/ can produce retail's duplicate arm. Do not reopen this stub without a compiler from outside this tree.
//    Also: this stub owns the unit's jtbl_8006FB0C dlabel, so convertible.py counts it data-owning - converting it is a whole-unit rodata job, not a stub conversion.
// Round 583 measured another shape: case 4 spelled 'goto setMode7;' with the label at the head of case 3's arm (the lever a-duplicated-tail-cross-jumped-by-gcc-allocates-its-registers-differently, which shares a duplicated block through a label) - still 144 bytes / 36 insns / 93.68%, gcc threads the goto back into the same block, so the label does not survive either.
// Round 629: re-measured the live body at 93.68% / 144 bytes / 36 insns (unchanged). NEW measurement:
//    an empty `do { } while (0);` after case 4's assignment - the block-boundary barrier that pins stores
//    in levers h-an-empty-do-while / c-a-switch-shared-tail-sits-at-a-label - does NOT break this merge
//    (still 144 / 36 with the labels printed as '$L114: $L115:'), so the identical-block merge is not
//    reachable through a note. Also corrected: convertible.py reports this stub OK (5 convertible of 5),
//    so the earlier claim that its dlabel blocks conversion is stale. Where the table goes is not a
//    blocker either: cc1 emits a switch's table INLINE at the tablejump ('.rdata', '.align 3', the .words,
//    then '.text'), i.e. in function-address order exactly like the asm includes, so a C table here lands
//    at the unit rodata range's +0x18 (jtbl_8006FAF4 owns +0, the C WorldMapSetPositionFromState table
//    +0x30) and 5 words + the 4-byte align pad tile [0x4,0x50) exactly.
// Round 663: re-measured live at 93.68% / 144 bytes / 36 insns; nothing new, confirming the notes above.
//    New datapoint: -O1 = 81.18 (still merges the arms), so the -O level is not the route either. Do not reopen.
// Round 684: re-measured live at 93.68% / 144 bytes / 36 insns, and CORRECTED this note's claim that the a1-vs-v0
//    residual is downstream of the merge - it is not, they are two independent walls. Two diagnostics (both reverted):
//    (1) case 4 given a DIFFERENT constant (8, wrong code, never shipped) splits the two arms and measures 152 bytes /
//    38 insns = retail's exact size at 98.79%, and the value is STILL $a1 in all four arms, in both else-branch
//    assignments and in the store, so an unmerged body has the register residual too;
//    (2) 's32 func_80073300(void)' + 'return nMode;' (no caller uses a value, ghidra says void) measures 88.42% /
//    152 bytes: gcc emits 'move v0,a1' after the store and the quantity stays in $a1, so FUNCTION_VALUE/$2 is not
//    the lever either - this cc1's local_alloc never hands $v0 to this quantity in any spelling measured.
//    Both halves are therefore compiler properties (jump.c's unconditional tail merge; the register handed out by
//    local_alloc), not source shapes. Nothing left to try from source on this stub in this tree.
// Round 712: re-measured live at 93.68% / 144 bytes / 36 insns (unchanged) and closed one more route: dropping
//    'case 0:' so the table's entry 0 is the default block measures 61.92% / 164 bytes / 41 insns - the table gets
//    BIGGER, so the arm list above is retail's as written. Also note why the round-570 rtx-difference lever (give one
//    copy of a duplicated tail a pointer local) cannot reach this stub: a constant arm's entire body IS the
//    CONST_INT, so only a different VALUE makes the two arms rtx-different, and that is wrong code.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc1", func_80073300);
#else
void func_80073300(void) {
    s32 nMode;

    if (g_GameState.worldMapState & 0x4000) {
        switch (g_GameState.worldMapState & 0x1FFF) {
        case 0:
            return;
        case 1:
            nMode = 4;
            break;
        case 2:
            nMode = 5;
            break;
        case 3:
            nMode = 7;
            break;
        case 4:
            nMode = 7;
            break;
        default:
            return;
        }
    } else {
        nMode = 2;
        if (!(g_GameState.gearRide[0] | g_GameState.gearRide[1] | g_GameState.gearRide[2])) {
            nMode = 1;
        }
    }
    g_WorldMapMode = nMode;
}
#endif








void WorldMapSetPositionFromState(void) {
    s32 nMode;
    s32 nPos;

    nMode = g_WorldMapMode;
    g_GameState.worldMapMenuActive = 0;
    switch (nMode) {
    case 1:
    case 2:
        nPos = g_GameState.worldMapPosX << 12;
        g_WorldMapPlayerPosition = nPos;
        g_WorldMapPlayerRotation = g_GameState.worldMapPlayerRotation;
        nPos = g_GameState.worldMapPosZ << 12;
        g_WorldMapPlayerPositionZ = nPos;
        break;
    case 4:
    case 5:
    case 7:
        WorldMapGetGameStatePosition(&g_WorldMapPlayerPosition);
        g_WorldMapPlayerRotation = g_GameState.scriptAngle;
        break;
    }
}

void WorldMapSetPlayerPositionFromPoint(s32 arg0) {
    WorldMapPoint* p;
    s32 nPos;

    if (g_GameState.worldMapState & 0x2000) {
        g_GameState.worldMapState &= ~0x2000;
        WorldMapGetGameStatePosition(&g_WorldMapPlayerPosition);
        g_WorldMapPlayerRotation = g_GameState.scriptAngle;
    } else {
        p = g_WorldMapPoints;
        while (*(s16*)&p->id != -1) {
            if ((s16)p->id == arg0) {
                g_WorldMapPlayerPositionY = 0;
                nPos = p->x << 12;
                g_WorldMapPlayerPosition = nPos;
                // the byte cast keeps gcc from hoisting this load above the two position
                // stores; retail reads z after them (`lh v0,4(a2)` then a load-delay nop).
                nPos = *(s16*)((u8*)p + offsetof(WorldMapPoint, z)) << 12;
                g_WorldMapPlayerPositionZ = nPos;
                return;
            }
            p++;
        }
        g_WorldMapPlayerPosition = 0;
        g_WorldMapPlayerPositionY = 0;
        g_WorldMapPlayerPositionZ = 0;
    }
}

// Header of the decompressed map data block: one offset per sub-block, relative to the start
// of the block. The offsets are named after the D_ global the sub-block is stored into.
typedef struct {
    /* 0x00 */ s32 unk0;
    /* 0x04 */ s32 pointTableOffset;
    /* 0x08 */ s32 modelOffset;
    /* 0x0C */ s32 modelRelocOffset;
    /* 0x10 */ s32 spriteSetOffset;
    /* 0x14 */ s32 primBlocksOffset;
    /* 0x18 */ s32 spriteGroupOffset;
    /* 0x1C */ s32 stringTableOffset;
    /* 0x20 */ s32 tileAnimOffset;
    /* 0x24 */ s32 frameAnimOffset;
    /* 0x28 */ s32 unk28;
    /* 0x2C */ s32 tileGroupOffsets[WORLD_MAP_TILE_GROUP_COUNT];
} WorldMapMapDataHeader; // Size: 0x6C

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

extern void* LZSSHeapDecompress(void* pCompressedData, int flags);
extern s32 g_WorldMapModelData;
extern s32 g_WorldMapModelRelocs;
extern s32 g_WorldMapSpriteSetTable;
extern s32 g_WorldMapPrimBlocks;
extern s32 g_WorldMapSpriteGroups;
extern s32 g_WorldMapStringTable;
extern s32 g_WorldMapTileAnimSet;
extern s32 g_WorldMapFrameAnimSet;
extern s32* g_WorldMapRects;
extern s32 g_WorldMapTileGroupData[];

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
    g_WorldMapModelData = (s32)(pBase + pHeader->modelOffset);
    g_WorldMapModelRelocs = (s32)(pBase + pHeader->modelRelocOffset);
    g_WorldMapSpriteSetTable = (s32)(pBase + pHeader->spriteSetOffset);
    // second live copy of the block base, as retail's codegen has
    pMapBase = pBase;
    g_WorldMapPrimBlocks = (s32)(pMapBase + pHeader->primBlocksOffset);
    g_WorldMapSpriteGroups = (s32)(pMapBase + pHeader->spriteGroupOffset);
    g_WorldMapStringTable = (s32)(pMapBase + pHeader->stringTableOffset);
    g_WorldMapTileAnimSet = (s32)(pMapBase + pHeader->tileAnimOffset);
    g_WorldMapFrameAnimSet = (s32)(pMapBase + pHeader->frameAnimOffset);
    for (i = 0; i < WORLD_MAP_TILE_GROUP_COUNT; i++) {
        g_WorldMapTileGroupData[i] = (s32)(pMapBase + pHeader->tileGroupOffsets[i]);
    }
    // The sub-block offsets are relative to the point table itself, not to the block.
    g_WorldMapPoints = (WorldMapPoint*)(pTable->block + pTable->offsets.pointOffset);
    pRect = (s32*)(pTable->block + pTable->offsets.rectOffset);
    g_WorldMapRects = pRect;
    // the rects are relocated in place; retail reads through the local and reloads the global
    // once after the first store, so only that store goes through pRect
    pRect[0] = (s32)(pTable->block + pRect[0]);
    g_WorldMapRects[1] = (s32)(pTable->block + pRect[1]);
    g_WorldMapRects[2] = (s32)(pTable->block + pRect[2]);
    g_WorldMapRects[3] = (s32)(pTable->block + pRect[3]);
}

void WorldMapAllocWorkBuffers(void) {
    g_WorldMapWorkBuffer1 = HeapAlloc(WORLD_MAP_WORK_BUFFER_SIZE, 0);
    g_WorldMapWorkBuffer2 = HeapAlloc(WORLD_MAP_WORK_BUFFER_SIZE, 0);
}


extern u32 D_8009D1A0;
extern u32 D_8009D1A8;
extern u32 D_8009D1B0;
extern u32 D_8009D1BC;
extern u32 D_8009D1C4;
extern u32 D_8009D1CC;
extern u32 D_8009D1D4;
extern u8 D_8009D197;
extern u8 D_8009D19B;
extern u8 D_8009D198;
extern u8 g_WorldMapQuadPrims[];

// best: 26.13% under this unit\x27s preset (gcc 2.7.2), 424 bytes against retail\x27s 272, 106
// insns against retail\x27s 68 - re-measured round 399, unchanged.
// The blocker is NOT the allocator: 2.7.2 folds the `u8* p = &D_8009D198` base into absolute
// `D_8009D198+NN` symbol addresses (so the 40-odd `NN($v0)` offset stores become one `lui $at`
// plus a store each and the extra symbol D_8009D297 appears), where retail keeps the base in $v0.
// Retail: a0=0xFF7A70, a1=0xFFF5E0, v1=0xC03745, v0=base, a2=8, a1 reused for 0x38; v0 is formed
// BEFORE the first store; the ten stores at v0-1 .. v0+0x3C go through their own absolute symbols
// (D_8009D197, D_8009D19B, D_8009D1A0, A8, B0, BC, C4, CC, D4) and everything from 0(v0) up uses
// the base register.
// Decoded layout: 0x24-stride sub-blocks at 0x00..0xFC, each with a word at +0,+8,+0x10,+0x18 and
// bytes at +0x23 and +0x27; colours 0xFF7A70, 0xFFF5E0, 0xC03745; bytes 8 and 0x38. The body
// below is in retail store order.
// PRESET_CDK world_map/main/misc1 func_800736DC 90.34 26.13 - cdk reproduces the shape (la $v0
// plus offsets) and only mis-rotates the second colour into $v0 and forms the la at its first use;
// it rotates the whole unit, though: under cdk the already-matched neighbours break
// (WorldMapInitGfxEnv 65.09, WorldMapFreeAreaResources 95.10, WorldMapDecompressMapTables 97.53,
// func_800737EC 82.37), so the unit cannot switch. Same class as misc1 func_80073B04: the folding
// of a known-constant base is what gcc 2.7.2 does and 2.6.0/cdk do not.
// best 26.13% under the unit preset (424 bytes, 106 insns against retail 272/68); cdk 2.7.2 -O2 -G8 = 90.34%, the highest any installed compiler reaches.
// ROUND 412: retail needs BOTH addressing forms at once - nine stores go out as absolute
// symbol+0 ($at form: D_8009D197, D_8009D19B, D_8009D1A0, A8, B0, BC, C4, CC, D4) and the other
// forty go through a base register formed once (la $v0,D_8009D198, then 0/0x23/0x27/0x47..0x114).
// The base is a CONSTANT address, so no source spelling decides this; the compiler does.
// Measured, this body: 2.7.2 folds every constant base into symbol+const, so all forty $at
// stores double in size (106 insns); 2.6.0 folds the same way (26.13 at -O2 and -O3, 15.44 at
// -O1); cdk keeps the base (correct!) and even emits the nine direct globals absolutely, but
// its cc1 schedules: it hoists li a1,0x38 above everything and emits the F5E0 group (D1D4,
// D1CC, D1B0, D1A8) BEFORE the 7A70 group, where retail is in pure source order, and it also
// folds the 0(v0) store to an absolute D_8009D198 - that residue plus the colour rotation
// (F5E0 in v0 not a1) is the 9.66% left. So retail is 2.7.2-shaped order with a base register:
// no installed compiler has both, and the unit cannot switch anyway (cdk puts WorldMapInitGfxEnv
// at 65.09, WorldMapFreeAreaResources 95.10, WorldMapDecompressMapTables 97.53, func_800737EC
// 82.37). Layout decoded: 8 entries of 0x24 at 0x8009D194, colours at +4/+0xC/+0x14/+0x1C and
// bytes 8/0x38 at +3 and +7 - note +7 overlaps the +4 word, and retail stores the word first.
// ROUND 426: the last untried spelling for defeating the fold - an INTEGER base local
// ('u32 nBase = (u32)&D_8009D198;' then '*(u32*)(nBase + 0x74)') - folds exactly like the
// pointer form: 26.13%, 106 insns, and the forty stores still go out absolute. ccp sees
// through the int cast, so no source spelling keeps a base register under 2.7.2.
// ROUND 551 (redo lane): re-measured this body at 26.13% (424 vs retail 272 bytes, 106 vs 68
// insns), unchanged. Decode refinement worth keeping: the region IS g_WorldMapQuadPrims
// (0x8009D194), eight 0x24-byte sub-entries from 0x194. Each sub-entry holds u32 colours at
// +4/+0xC/+0x14/+0x1C plus the packet LENGTH byte at +3 (value 8) and the prim CODE at +7
// (0x38 = POLY_GT4) - so the +7 byte overlaps the +4 colour word's top byte, which is why
// retail stores the word first (see the store order below). The ten $at stores are entry 0/1
// fields; the forty base-register stores are entries 0..7. Both forms in one body is still the
// blocker: no installed compiler (2.7.2, 2.6.0, 2.7.2-cdk - measured in rounds 399/412/426)
// folds a constant base for the forty and keeps it absolute for the ten.
// ROUND 596 (redo lane): re-measured this body at 26.13% (unchanged); unit -O3 also 26.13, and
// 2.7.2-cdk cannot even compile the UNIT (cc1 exit 33: declarations after statements elsewhere in
// misc1.c), so the 90.34% cdk reading is a cc1-probe number, not a buildable preset.
// best 26.13% under the unit preset (424 vs retail 272 bytes, 106 vs 68 insns; cdk probe 90.34%): see note above.
// ROUND 636 (redo lane): re-measured 26.13%; swapping the two colour groups in source is WORSE
// (26.10%) because 2.7.2 emits the 0xFFF5E0 group before the 0xFF7A70 group whatever the source
// order is (constant-table order in cse), while retail emits pure source order - so the store
// ORDER residual is compiler-determined too, not just the base fold. Body kept in retail order.
// ROUND 660 (redo lane): re-measured 26.13% unchanged, and closed the last base-fold spelling:
// `u8 *p = g_WorldMapQuadPrims + 4;` (an INCOMPLETE ARRAY extern - the decay form that
// materialises the address in rounds 500/519/644) folds exactly like `&D_8009D198`: every store
// goes out `lui $at,%hi(g+NN)` + `sw %lo(at)`, 106 insns. Plain 2.7.2 `--gp -G0` also measures
// 26.13, so -G0 does not split this address into a base register either. Closed for source work.
// best 26.13% (424 vs 272 bytes, 106 vs 68 insns).
// ROUND 678 (redo lane): re-measured 26.13% (424 vs retail's 272 bytes, 106 vs 68 insns), checked
// against m2c (same all-symbolic shape, folds the same way) and re-parked unchanged. Decode check
// no earlier round made: the region is eight PSY-Q POLY_G4s at 0x8009D194 (0x24 bytes each: tag,
// code 0x38 at +7, len 8 at +3, colours at +4/+0xC/+0x14/+0x1C), i.e. FOUR quads of two
// double-buffered packets, func_800737EC selecting the second with g_WorldMapPrimPacketIndex *
// 0x24 - so the round-412 note's "+0x10/+0x18" is a slip and +0x14/+0x1C is right. Per-quad
// colours: quad 0 = 7A70,7A70,F5E0,F5E0; quad 1 = C03745,C03745,7A70,7A70; quads 2,3 = C03745
// x4. Retail's store order is provably not source order: the two quads with one colour come out
// r3,r2,r1,r0 while the mixed quads come out r1,r0,r3,r2, i.e. cc1 groups stores by the constant
// it holds - exactly what this 2.7.2 build does (it emits the F5E0 group before the 7A70 group
// whatever the source order). maspsx has no base-register pass either (tools/maspsx/maspsx.py
// only expands li/%hi), so the 39 base+offset stores need a cc1 that keeps a constant base in a
// register: cdk, 90.34% here and fatal to four matched neighbours. That is a unit split, not a
// source spelling - closed for source work after nine rounds.
// ROUND 699 (redo lane): un-parked and re-measured this body from scratch: 26.13%, 424 vs retail's
// 272 bytes, 106 vs 68 insns - identical to rounds 399/412/426/551/596/636/660/678.
// New measurements this round (cc1_probe on an isolated snippet, so the unit's other functions
// cannot interfere):
// - 2.7.2-cdk -O2 -G8 scores 90.34 and gets FOUR of retail's five constant registers right already
//   (0xFF7A70 to a0, 0xC03745 to v1, 8 to a2, 0x38 to a1, base in v0). Its single residual: the
//   0xFFF5E0 pseudo is allocated v0, the same register as the base, so cdk has to hoist the F5E0
//   store group above the la (retail: F5E0 in a1 with the groups in source order, 7A70 first). That
//   is one allocator choice, not a source fact, and no spelling decides which value competes for v0.
// - a volatile u8 pointer is byte-identical to the plain pointer form (424/106, 26.13): cse's address
//   fold is not blocked by volatility, so that is not the escape either.
// - SCHEDULING, measured on the same snippet (the four cells retail is judged on are: constants
//   hoisted to the top / stores in source order / nine absolute plus thirty-nine base-register /
//   constant registers a0,a1,v1,a2,0x38-in-a1):
//     retail          hoisted  source-order  mixed            a0 a1 v1 a2 a1
//     2.7.2 sched     hoisted  F5E0 group first  all absolute  -     (the unit preset, 26.13)
//     2.7.2 nosched   first use  source-order  all absolute    -
//     cdk sched       hoisted  F5E0 group first  mixed (1 store folded)  4 of 5 match (90.34)
//     cdk nosched     first use  source-order  mixed (the +4 store folded)  F5E0 in v1
//   So -fno-schedule-insns on cdk gives retail's store order AND retail's address mix, and leaves
//   only the constant-load placement, the 0xFFF5E0 register and that one offset-0 store - i.e. no
//   installed compiler is retail's, and the closest one (cdk, with or without scheduling) is a
//   preset the unit cannot take. Do not re-derive this matrix; it is 4 probes of this body.
// - decode confirmed against PSY-Q macro order: each 0x24 entry is a POLY_G4 in GP0 wire order - tag
//   with len 8 at +3, then per vertex a colour word at +4/+0xC/+0x14/+0x1C and an xy word at
//   +8/+0x10/+0x18/+0x20 (the existing WorldMapQuadPrim fields unk4/unkC/unk14/unk1C and xy0..xy3);
//   the code byte 0x38 lands at +7, the top byte of the +4 colour word, which is why retail stores
//   that word first and then fixes +7 with a separate sb.
// Verdict unchanged: retail needs a cc1 that both keeps a constant base in a register (2.7.2 and
// 2.6.0 fold it away, re-measured this round) and leaves the store groups in source order. cdk is the
// former only, and switching the unit to it puts WorldMapInitGfxEnv at 65.09 and three more matched
// neighbours below 100, so this is a unit-split decision for the orchestrator, not a source spelling.
// ROUND 720 (redo lane): re-measured this body after a real unpark - it compiled, and the number is
// not stale: 26.13%, 424 vs retail's 272 bytes, 106 vs 68 insns, as in rounds 399/412/426/551/596/
// 636/660/678/699. twin_for: no twin. m2c_draft: byte-identical all-symbolic shape to the round-678
// check (it types the forty stores D_8009D198.unkNN and folds the same way). Only 2.6.0, 2.7.2 and
// 2.7.2-cdk are installed (no 2.8.1), so round 699's four-cell compiler matrix is the complete
// search space. One symptom to add to that matrix: retail's LAST store (sb $a1,0xFF($v0)) sits in
// the jr delay slot and the fold loses that too - the compile ends nop.
// Verdict closed on every axis: retail needs a cc1 that keeps a constant base in a register (cdk
// only) AND leaves the store groups in source order (2.7.2 only). cdk -fno-schedule-insns gets
// both (round 699), so the remaining route is a unit split for the orchestrator, not a source
// spelling: cdk puts WorldMapInitGfxEnv at 65.09, WorldMapFreeAreaResources 95.10,
// WorldMapDecompressMapTables 97.53, func_800737EC 82.37, and cannot compile misc1.c as it stands
// (mixed declarations elsewhere in the file, cc1 exit 33).
// ROUND 740 (redo lane): un-parked and re-measured this body from scratch - 26.13%, 424 bytes
// against retail's 272, 106 insns against 68, as in rounds 399/412/426/551/596/636/660/678/699/720.
// Three measurements this round, all negative, all recorded so nobody re-runs them:
// (1) BLOCK BOUNDARY (the round-599 'def in another block keeps the la' handle): an empty
// do-while-0 between 'p = &D_8009D198;' and the first store is BYTE-IDENTICAL - 26.13 / 424 / 106.
// gcc deletes the barrier in this straight-line body, and retail has no branch that could put the
// definition in a real earlier block, so the 599 route needs a function with control flow, not this one.
// (2) STRUCT-TYPED BASE, cc1_probe on four spellings: 'extern QuadPrimTable g;' with '&g.unk0[4]'
// (nonzero addend, the round-442 survival shape), '&g_QuadTable[0].unk4', and a WorldMapQuadPrim*
// element pointer (both p->unk4 and raw (u8*)p + NN stores). All four fold EVERY displacement to
// 'sym+const' (sw $2,g_WorldMapQuadPrims+4 / +39 / +76 / +280): with several constant displacements
// of one base in one block, the addend does not block the fold, so this is round 552's ceiling and
// not round 442's survival.
// (3) gcc-2.8.1-psx (decompals/old-gcc 0.17, sha256 f6f6e883...e1be0, unzipped to
// tools/gcc-2.8.1-psx, then removed again) is now measured instead of assumed: 90.34% on this body
// - the SAME number and shape as cdk 2.7.2 (base kept, 0xFFF5E0 competing for $v0). The unit
// screened under it is not a 2.8.1 unit by a wide margin (WorldMapModeInitNop 100.00;
// WorldMapUpdateFrameWithSlotProjection 97.15, WorldMapDecompressMapTables 95.77,
// WorldMapFreeAreaResources 92.02, func_800737EC 85.56, WorldMapInitGfxEnv 63.84, the rest 61-97),
// so 2.8.1 is closed for this overlay and the 90.34 class is what every non-2.7.2 cc1 in reach gives.
// DECODE (verified against PSY-Q POLY_G4 this round): the region is g_WorldMapQuadPrims
// (0x8009D194) = FOUR WorldMapQuadPrims of 0x48, each holding two 0x24 POLY_G4 packets
// (g_WorldMapPrimPacketIndex picks one - func_800737EC). Per packet the stores are the four vertex
// colour words at +4/+0xC/+0x14/+0x1C (0x00FF7A70, 0x00FFF5E0, 0x00C03745 against vertex RGB),
// the packet length byte 8 at +3 (top byte of the tag word) and the POLY_G4 code 0x38 at +7 (top
// byte of the +4 colour word, which is why retail stores that word before fixing +7 with an sb).
// The body below is in retail store order and is ROUGH by necessity: the region has no C struct for
// the tag/colour words, so it is u8* plus u32 casts.
// ROUND 769 (redo lane): un-parked, re-measured from scratch: 26.13%, 424 bytes against retail
// 272, 106 insns against 68 - as in rounds 399/412/426/551/596/636/660/678/699/720/740. Residual is
// one named construct: 2.7.2 substitutes the SYMBOL_REF held by `p` into every store address, so all
// 40 p[i] stores become `lui $at,%hi(D_8009D198+NN)` + store; retail keeps $v0 = &D_8009D198 and
// writes 39 of them as NN($v0).
// Two new negative measurements this round, both on an 8-store cc1 snippet, so they are the fold and
// not the body: (1) gcc 2.7.2 cc1 has NO -fno-cse ("Invalid option"), so the register-holding-a-
// symbol_ref propagation cannot be switched off from source or flags; -fforce-addr is byte-identical
// (still every store absolute). (2) same snippet under 2.7.2-cdk does keep the base (`la $2` then
// `sb $4,35($2)`), re-confirming that the split-unit route is a compiler question: cdk 90.34 on this
// body, fatal to four matched neighbours, and misc1.c does not compile under it (cc1 exit 33).
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc1", func_800736DC);
#else
void func_800736DC(void) {
    u8* p;

    p = &D_8009D198;
    D_8009D1C4 = 0xFF7A70;
    D_8009D1BC = 0xFF7A70;
    D_8009D1A0 = 0xFF7A70;
    *(u32*)p = 0xFF7A70;
    D_8009D1D4 = 0xFFF5E0;
    D_8009D1CC = 0xFFF5E0;
    D_8009D1B0 = 0xFFF5E0;
    D_8009D1A8 = 0xFFF5E0;
    D_8009D197 = 8;
    D_8009D19B = 0x38;
    p[0x23] = 8;
    p[0x27] = 0x38;
    *(u32*)(p + 0x74) = 0xC03745;
    *(u32*)(p + 0x6C) = 0xC03745;
    *(u32*)(p + 0x50) = 0xC03745;
    *(u32*)(p + 0x48) = 0xC03745;
    *(u32*)(p + 0x84) = 0xFF7A70;
    *(u32*)(p + 0x7C) = 0xFF7A70;
    *(u32*)(p + 0x60) = 0xFF7A70;
    *(u32*)(p + 0x58) = 0xFF7A70;
    p[0x47] = 8;
    p[0x4B] = 0x38;
    p[0x6B] = 8;
    p[0x6F] = 0x38;
    *(u32*)(p + 0xCC) = 0xC03745;
    *(u32*)(p + 0xC4) = 0xC03745;
    *(u32*)(p + 0xBC) = 0xC03745;
    *(u32*)(p + 0xB4) = 0xC03745;
    *(u32*)(p + 0xA8) = 0xC03745;
    *(u32*)(p + 0xA0) = 0xC03745;
    *(u32*)(p + 0x98) = 0xC03745;
    *(u32*)(p + 0x90) = 0xC03745;
    p[0x8F] = 8;
    p[0x93] = 0x38;
    p[0xB3] = 8;
    p[0xB7] = 0x38;
    *(u32*)(p + 0x114) = 0xC03745;
    *(u32*)(p + 0x10C) = 0xC03745;
    *(u32*)(p + 0x104) = 0xC03745;
    *(u32*)(p + 0xFC) = 0xC03745;
    *(u32*)(p + 0xF0) = 0xC03745;
    *(u32*)(p + 0xE8) = 0xC03745;
    *(u32*)(p + 0xE0) = 0xC03745;
    *(u32*)(p + 0xD8) = 0xC03745;
    p[0xD7] = 8;
    p[0xDB] = 0x38;
    p[0xFB] = 8;
    p[0xFF] = 0x38;
}
#endif
















extern u16 g_WorldMapViewRotationY;
extern MATRIX g_WorldMapViewMatrix;
extern SVECTOR g_WorldMapQuadVertices[16];

// The four quad primitives the world map projects each frame, 0x48 bytes each
// at g_WorldMapQuadPrims; g_WorldMapPrimPacketIndex picks the half of the buffer this frame draws from.
typedef struct {
    /* 0x00 */ u32 tag; // OT link word, rewritten by addPrim
    /* 0x04 */ u32 unk4;
    /* 0x08 */ u32 xy0; // RotTransPers4 output, one packed (x,y) per vertex
    /* 0x0C */ u32 unkC;
    /* 0x10 */ u32 xy1;
    /* 0x14 */ u32 unk14;
    /* 0x18 */ u32 xy2;
    /* 0x1C */ u32 unk1C;
    /* 0x20 */ u32 xy3;
    /* 0x24 */ u8 unk24[0x24];
} WorldMapQuadPrim; // Size: 0x48

extern u8 g_WorldMapQuadPrims[];
extern s32 g_WorldMapPrimPacketIndex;
extern s32 g_GfxOTDepthShift;

// Scratchpad area the frame projection works in: GTE's input rotation at 0x00 and, at 0x48 and
// 0x58, the word and flag RotTransPers4 writes for the fourth vertex. The two matrix work areas
// at 0x08/0x28 are addressed by their own literals in retail, so they stay an unnamed span.
typedef struct {
    /* 0x00 */ SVECTOR viewRotation;
    /* 0x08 */ u8 unk8[0x40];
    /* 0x48 */ long interpolated;
    /* 0x4C */ long flag;
    /* 0x50 */ u8 unk50[8];
    /* 0x58 */ long tileOtz;
    /* 0x5C */ long tileOtzFlag;
} WorldMapProjectionScratch; // Size: 0x60, a view of the 0x1F800000 scratchpad

extern long RotTransPers4(SVECTOR* v0, SVECTOR* v1, SVECTOR* v2, SVECTOR* v3, long* p0, long* p1,
                          long* p2, long* p3, long* xy0, long* xy1);
extern MATRIX* RotMatrixYXZ(SVECTOR* r, MATRIX* m);
extern MATRIX* CompMatrix(MATRIX* m0, MATRIX* m1, MATRIX* m2);
extern void SetRotMatrix(MATRIX* m);
extern void SetTransMatrix(MATRIX* m);

void func_800737EC(void) {
    WorldMapProjectionScratch* pScratch;
    SVECTOR* pVec;
    WorldMapQuadPrim* pBase;
    WorldMapQuadPrim* pPrim;
    s32 i;
    s32 nOtz;

    pScratch = (WorldMapProjectionScratch*)PSX_SCRATCH;
    *(u16*)0x1F800004 = 0;
    pScratch->viewRotation.vx = 0;
    *(u16*)0x1F800002 = g_WorldMapViewRotationY;
    RotMatrixYXZ(&pScratch->viewRotation, (MATRIX*)0x1F800028);
    *(s32*)0x1F800044 = 0;
    *(s32*)0x1F800040 = 0;
    *(s32*)0x1F80003C = 0;
    CompMatrix(&g_WorldMapViewMatrix, (MATRIX*)0x1F800028, (MATRIX*)0x1F800008);
    SetRotMatrix((MATRIX*)0x1F800008);
    SetTransMatrix((MATRIX*)0x1F800008);
    pVec = g_WorldMapQuadVertices;
    for (i = 0; i < WORLD_MAP_QUAD_COUNT; i++, pVec += 4) {
        pBase = (WorldMapQuadPrim*)(g_WorldMapQuadPrims + g_WorldMapPrimPacketIndex * 0x24);
        // the sum has to stay integer arithmetic: `&pBase[i]` flips the addu operands
        pPrim = (WorldMapQuadPrim*)(i * sizeof(WorldMapQuadPrim) + (s32)pBase);
        nOtz = RotTransPers4(pVec, pVec + 1, pVec + 2, pVec + 3,
                             (long*)&pPrim->xy0, (long*)&pPrim->xy1,
                             (long*)&pPrim->xy2, (long*)&pPrim->xy3,
                             &pScratch->interpolated, &pScratch->flag);
        if (pScratch->flag >= 0) {
            addPrim((P_TAG*)((u32*)g_WorldMapRenderContext->pOt[0] + (nOtz >> g_GfxOTDepthShift)), (P_TAG*)pPrim);
        }
    }
}

extern POLY_FT4 g_WorldMapTilePrims[];
extern DR_MODE g_WorldMapTileDrawModes[];

void WorldMapSetupMapPrims(void) {
    POLY_FT4* pPrim;
    RECT tw;
    u16 tpage;
    u16 clut;
    s32 i;

    tpage = GetTPage(0, 1, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
    clut = GetClut(WORLD_MAP_TILE_CLUT_VRAM_X, WORLD_MAP_CLUT_VRAM_Y);
    pPrim = g_WorldMapTilePrims;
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
    SetTexWindow(&g_WorldMapTileDrawModes[0], &tw);
    tw.x = 0;
    tw.y = 0;
    tw.w = 0;
    tw.h = 0;
    SetTexWindow(&g_WorldMapTileDrawModes[1], &tw);
}
// The two tile prims this frame draws are POLY_FT4s out of g_WorldMapTilePrims, and their
// corner u/v words scroll with the map's rotation: retail writes each u/v byte pair as one u16
// word, 20 words per prim (one pair every 4 words), the second prim of the frame's pair two
// prims further along. D_8009C750 is g_WorldMapTilePrims[0].u0, the first of those words.
extern u16 D_8009C750[];

// 79.63% (744 bytes against retail's 812, 41 differing instructions). Everything that is not
// the u/v block matches, including the RotMatrixYXZ/CompMatrix/SetRotMatrix/SetTransMatrix
// prologue, the 2-iteration RotTransPers4 loop and the four addPrim calls, so the residual is
// the uv block plus the 8-byte frame and prologue order it drags in.
//
// The block is at retail's exact address set: retail keeps ONE register (t0 = &D_8009C750) and
// emits, per store, `addiu v1,t0,<const>; addu v1,v0,v1; sh` with v0 = g_WorldMapPrimPacketIndex
// * 0x28 computed separately and RELOADED per pair (four `lw g_WorldMapPrimPacketIndex`), and it
// never folds a constant into the `sh` displacement. Measured dead spellings, all of which give
// gcc a folded `sh a3,80(v0)` (8 of them, 716-744 bytes) or a `lui $at` MASPSX macro per store:
//   - D_8009C750[idx * 0x14 + off]              (the body below: 3 addiu/addu, 1 folded)
//   - D_8009C750[idx + 2].uvN / [idx].uvN on a 0x28-byte uv struct (symbol displacements)
//   - pUv = D_8009C750; pUv[idx*0x14 + off]      (probeF: folds everything into one address)
//   - *(u16 *)(idx * 0x28 + (0x50 + (s32)pUv))   (probeG: folds to `sh 80(v0)`)
//   - the same with a volatile store lvalue       (probeH: still folds)
//   - pointer locals for the base and for base+0x50, and the same in both source orders
// A cc1 probe with the +0 store FIRST does give retail's `la $4,D_8009C750` plus three
// addiu/addu stores, so the fold is only defeated for the stores whose constant does not match
// the `la` constant; retail has none folded, which no spelling reached here. Next lever to try:
// make the u/v words' base a value cc1 cannot constant-fold (a pointer loaded from a global).
// ROUND 399: re-measured this body at 79.63% (744 bytes vs retail's 812; 186 vs 203 insns - it
// lacks retail's four index reloads and two `move` copies). The missing 17 instructions are, in
// order: retail RELOADS g_WorldMapPrimPacketIndex and recomputes idx*0x28 for every store pair
// (4 x lui/lw + sll/addu/sll) plus two `move` copies (a2 = uv, a2 = uvFlip); cc1 instead hoists
// the load above the whole block and CSEs the scaling, because it folds each store's constant
// into a symbol of its own (D_8009C750 + 0x50 = D_8009C7A0) and two distinct symbols are proved
// disjoint from g_WorldMapPrimPacketIndex. A spelling with ONE base symbol plus non-folded
// offsets is what would force the reloads; none reached it. Reading the index through
// *(volatile s32*)&g_WorldMapPrimPacketIndex does force the four reloads but overshoots to
// 221 insns / 72.51% (it blocks the loop and addPrim CSE too). Preset is not the answer: cdk
// 53.20, -O3 79.63, -G0 79.63, all measured on this body.
// best 79.63%, 744 bytes against retail 812, 186 insns against 203, frame 72 against retail 64
// (ROUND 412 re-measured: unchanged). The tail matches - the RotMatrixYXZ/CompMatrix/SetRot
// Matrix/SetTransMatrix prologue, the 2-iteration RotTransPers4 loop and the four addPrim calls
// (DR_MODE[1], TilePrims[idx], TilePrims[idx+2], DR_MODE[0]) are instruction-identical.
// The whole residual is the eight uv stores (D_8009C750 is g_WorldMapTilePrims[0].u0, so the
// offsets 0/8/0x10/0x18 are prim idx u0v0/u1v1/u2v2/u3v3 and 0x50/0x58/0x60/0x68 the same four
// of prim idx+2). Retail, per pair: reload g_WorldMapPrimPacketIndex (lui+lw), sll/addu/sll to
// idx*0x28, then addiu t0,CONST and addu addr,scaled,that - so EVERY store is sh val,0(reg), no
// displacement anywhere - and it reloads the index FOUR times for eight stores, i.e. one read per
// pair. This compile reloads it once (cse keeps it: nothing provably clobbers it) and folds the
// +0x50 base into a second symbol, D_8009C7A0, formed with its own la at the top (hence
// addiu v0,a2,-80 later); that fold plus one load instead of four is the 17 instructions.
// Dead spellings measured earlier: index-first vs base-first, pointer locals for the base and for
// base+0x50, a 0x28-byte uv struct, volatile on the index (forces the four reloads but overshoots
// to 221 insns / 72.51 - it blocks the loop and addPrim cse too). Preset: cdk 53.20, -O3 79.63,
// -G0 79.63. UNTRIED LEAD for the next lane: retail one-load-per-pair plus its two `move` copies
// fits a CHAINED assignment, uv = .. written as *(u16 *)(pOff + idx * 0x28) = value, where one
// statement holds both addresses and cse folds the single index read into both.
// ROUND 426: the +0-store-FIRST variant (each pair written low-address first) gets retail's
// ADDRESSING shape - la of the BARE symbol plus one `addiu reg,base,CONST; addu reg,scaled,reg`
// per store, where the retail-order body gives la of D_8009C750+80 and addu reg,base,-80 - but it
// scores the same 79.63% (186 insns, 744 bytes): the first store in the pair then goes out as
// `lui at; addu at,at,scaled; sh`, and the index is still loaded ONCE. So load-hoisting is not a
// consequence of the fold shape; the four reloads need cc1 to believe the stores may alias
// g_WorldMapPrimPacketIndex, which no source spelling reaches in 2.7.2. Preset screen this round:
// 2.6.0 -O2 = 73.71 (cdk 53.20, -O3 79.63, -G0 79.63 as before).
// ROUND 551 (redo lane): the chained-assignment lead recorded above is real but not sufficient -
// 80.23% (736 vs retail 812 bytes, 184 vs 203 insns), up from 79.63. Writing each pair as one
// statement (pUv[i*0x14] = pUv[i*0x14 + 0x28] = uv, four of them) gives retail's ADDRESSING
// exactly: addiu tXX,t0,CONST then addu addr,scaled,tXX per store with no displacement, retail's
// store order and grouping, and the four oris. The residual is now only WHO OWNS THE INDEX LOAD:
// retail reloads g_WorldMapPrimPacketIndex once per pair (4 loads, each after the previous pair's
// stores) and 2.7.2 loads it once and hoists that load above the scratchpad sh zero,4(at) as
// well; i.e. 2.7.2's cse proves the u16 stores into D_8009C750 cannot alias the s32 index global
// and retail's compiler does not. Reading it as *(volatile s32*)&g_WorldMapPrimPacketIndex per
// statement does force the four reloads but overshoots (219 insns / 69.65% re-measured on the
// chained body: it also blocks the loop and addPrim cse). Remaining 8-byte frame overshoot and
// s-register rotation (s0/s3 vs s2/s3) ride on the same load.
// ROUND 596 (redo lane): the BLOCK-BOUNDARY lever (an empty `do { } while (0);` between each of
// the four chained uv statements) does not reach it: 74.09%, 740 bytes, 185 insns - one extra
// instruction and no second `lw g_WorldMapPrimPacketIndex`, so the barrier moves statements but
// cannot break the cse that keeps the single index load. Body below is still the 80.23% one.
// best 80.23% (736 vs 812 bytes, 184 vs 203 insns): see note above.
// ROUND 628 (redo lane, was 80.23, re-measured live at 80.23 first): body below is 80.34% -
// 808 bytes / 202 insns against retail's 812 / 203. THE INDEX LOAD IS SOLVED and the uv block now
// has retail's shape: four `lw g_WorldMapPrimPacketIndex`, four sll/addu/sll recomputes, and per
// store `addiu t0,CONST; addu addr,scaled,that; sh` with no displacement. The mechanism: the
// per-statement volatile read above overshoots (8 loads) only because the CHAINED statement names
// the index twice, so read it once per pair into a temp - `nIdx = *(volatile s32*)&
// g_WorldMapPrimPacketIndex;` followed by the chained store gives exactly one load and one scaled
// recompute per pair. The same trick applies to the second `lhu g_WorldMapViewRotationY` (retail
// re-reads it after the uv stores; 2.7.2 cse's it otherwise).
// REMAINING, all in the prologue: (1) retail copies the uv value per pair (`move a2,a3` then two
// `sh a2,`, `move a2,t1` then two `sh a2,`) where this body stores t0/t1 directly - 2 insns, and
// with them the whole register rotation (retail uv in a3, uvFlip in t1; ours t0/t1/t2);
// (2) the volatile re-read re-forms the rotationY address (`lui v0,%hi`) where retail keeps it in
// t2 across the block - 1 insn. That is the 1-insn/4-byte gap.
// ALSO MEASURED this round, do not re-derive: (a) the same body WITHOUT the volatile rotationY read
// = 80.63%, 199 insns / 796 bytes (one index load per pair but the rotY read cse'd, and one
// instruction SHORT); (b) the eight stores as eight separate statements (same volatile temp per
// pair) = 83.49%, 204 insns / 816 bytes - a HIGHER fuzzy score but structurally farther: it folds
// the +0x50 base into a second symbol (D_8009C7A0), emits one `lui $at; addu $at,$at,v0` store and
// grows the frame to 72, so objdiff's percentage is not monotone here.
// An array alias of the rotation angle, so cc1 holds its address in a register: a read of the
// scalar `g_WorldMapViewRotationY` is rematerialised as lui/addiu at each use.
extern volatile u16 g_WorldMapViewRotationYWords[] __asm__("g_WorldMapViewRotationY");

// ROUND 644 (redo lane, was 80.23): best 87.81% - 812 bytes / 203 insns = retail's EXACT size and instruction count, 124 differing lines that are one
// caller-saved register PERMUTATION plus three shape rows. Body: the four uv store pairs as chained assignments with the
// index read once per pair through *(volatile s32*)&g_WorldMapPrimPacketIndex (that is what gives retail's four reloads),
// uv |= 0x3F00 / uvFlip |= 0x3F00 between pairs 3 and 4 (that is what gives retail's per-pair `move` copy for pair 1 and
// the in-place chain), and the rotation angle read through an ARRAY ALIAS
// (`extern volatile u16 g_WorldMapViewRotationYWords[] __asm__("g_WorldMapViewRotationY")`) instead of the scalar, which
// is what made cc1 hold its address in a register across the whole uv block (retail: `la t2` at the top, `lhu a3,0(t2)`
// ... `lhu v0,0(t2)`) - that single change moved the body 84.09 -> 87.81 and closed the 8-byte/1-insn gap.
// RESIDUAL, all one hand-out: retail {t2 rotYaddr, t0 base, a3 uv, t1 uvFlip, a2 copy}; this body {t0, a3, a2, t3, t2}
// over the same six call-clobbered registers, our index in t1 where retail uses v1/v0, plus (a) pair 2's `move a2,t1`
// copy missing (ours stores the uvFlip register twice), (b) uvFlip|0x3F00 folds to `ori X,a2,0x3f80` off uv where retail
// does the two-step `ori t1,t1,0x3f00` - the fold keeps uv live past pair 3 and that is what stops uv's own `|= 0x3F00`
// from being the in-place `ori a3,a3,0x3f00` retail has, and (c) `move s1,zero` sits in the prologue where retail has it
// in the RotMatrixYXZ delay slot (ours a `nop` there).
// MEASURED THIS ROUND, do not re-derive: 2.6.0 = 78.17, 2.7.2 -O3 = 84.09, cdk = compile-fail (all on this body);
// 4-value (no |=) pair 3/4 = 80.34 / 808 bytes; separate i = 0; nOffset = 0; before the loop = byte-identical; naming the
// pair value in a shared `u16 u` temp (to force the second `move`) = byte-identical; moving `*(u16*)0x1F800004 = 0;`
// above the uv block = byte-identical. The PERMUTER CANNOT BE USED: permute.sh rejects the base with 'conversion to
// non-scalar type requested' (the array alias decl), so the remaining knob is hand spelling only.
// Also: our `addiu v0,s2,88` against retail's `addiu v0,s2,%lo(D_1F800058)` is the same bytes after linking
// (lever a-constant-derived-address-folds-into-a-live-high-half), not a residual.
// ROUND 645 (re-measured live: still 87.81%, 812 bytes / 203 insns = retail's exact size and count; 124 differing lines, ALL of them in the uv block, prologue and the two 0x1F8000 store positions - the loop, the CompMatrix/RotMatrixYXZ/SetRotMatrix/SetTransMatrix block and the four inlined addPrim chains are already exact).
// ROOT CAUSE I DERIVED THIS ROUND (new, the previous note only named the symptoms):
// (1) uv is the six-register problem. Retail kills uv in place at pair 3 (ori a3,a3,0x3f00) so its original value is dead and the pair-4 value CANNOT be folded - and because uv dies it needs only 3 live payload registers {a3 uv, t1 uvFlip, a2 chained-copy}, leaving t3 spare. This body's uvFlip |= 0x3F00 is folded to ori t3,a2,0x3f80 off uv, which keeps uv (a2) live past pair 3, so the block needs 6 live registers (a3 base, t0 rotYaddr, t1 idx, a2 uv, t2 copy, t3 uvFlip) and gcc pins v0 for the pair-1 base+0x50 constant (addiu v0,a3,80 hoisted into the prologue) - retail computes that addiu inline, which is what frees v1 to hold the index load (lw v1) where this body has to use t1.
// (2) So the residual is ONE problem, not five: break the uvFlip fold and the whole rotation should fall in (retail order: base t0, rotYaddr t2, uv a3, uvFlip t1, chained copy a2, index in v0/v1).
// (3) Not tried yet (next lane): a spelling that makes uvFlip's value opaque to cse/combine while keeping ori t1,t1,0x3f00 - e.g. keeping the pre-OR value in a local that the pair-4 statement reads through a different lvalue.
// DO NOT RE-DERIVE (measured earlier): 2.6.0 = 78.17, 2.7.2 -O3 = 84.09, cdk compile-fail; 4-value (no |=) pairs = 80.34 / 808 bytes; separate i = 0; nOffset = 0; = byte-identical; a shared u16 temp for the pair value = byte-identical; moving the 0x1F800004 store above the uv block = byte-identical. The permuter cannot parse this body ('conversion to non-scalar type requested', from the array-alias decl), so this park is hand-spelling only.
// The array alias of the rotation angle is load-bearing: a read of the scalar g_WorldMapViewRotationY is rematerialised as lui/addiu at each use, the alias makes cc1 hold its address in a register (that change was 84.09 -> 87.81).
// addiu v0,s2,88 against retail's addiu v0,s2,%lo(D_1F800058) is the same bytes after linking (lever a-constant-derived-address-folds-into-a-live-high-half), not a residual.
// Round 663: re-measured live - 87.81%, 812 bytes / 203 insns on BOTH sides (frame, loop, GTE block and the
//    four addPrim chains exact); every differing line is in the uv block or the prologue. No new lever tried: the
//    untried item (3) above needs a spelling that hides uvFlip's value from combine while still emitting
//    'ori t1,t1,0x3f00', and combine tracks it through the defining insn for every spelling tried so far.
// ROUND 672 (redo lane, re-measured live at 87.81% first, 812 bytes / 203 insns = retail's exact size and count; same body, unchanged).
// NEW MEASUREMENTS this round, do not re-derive: (a) the two OR updates written INLINE in the store statements
// ('D[i+8] = D[i+0x30] = (uv |= 0x3F00);') are BYTE-IDENTICAL to the separate statements - object cmp is equal, so the
// source position of an '|=' is not the knob (the embedded-assignment lever does not reach it here).
// (b) 'uvFlip += 0x3F00;' (+= instead of |=) DOES defeat the fold: the pair-4 instruction becomes 'ori <uvFlip reg>,...'
// sourced off the uvFlip register, i.e. retail's shape, BUT it costs one extra 'move' (a second copy of uv|0x80 kept live
// for the pair-2 stores) so the body is 204 insns / 816 bytes and scores 87.29%; uv is still not killed in place at
// pair 3 ('ori t3,a2,0x3f00' off the pre-OR register). So breaking the fold alone is NOT sufficient - the +1 insn it
// costs cancels the rotation it buys. Untried: a spelling that both kills uv in place at pair 3 and sources pair 4 from
// uvFlip without a copy; every combination measured so far trades one for the other.
// Still the best 87.81% body below (uv/uvFlip |='s, one '(volatile s32*)&g_WorldMapPrimPacketIndex' read per pair, the
// rotation angle read through the volatile array alias).
// ROUND 692 (redo lane, re-measured live at 87.81% first: 812 bytes / 203 insns, 124 differing lines, unchanged).
// Three new spellings, none a new best: (a) the pair-3 value through a separate local ('uvLo = uv | 0x3F00;')
// so that uv DIES at that insn and combine's value record for uv is useless - 85.39% / 812 / 203: cc1 instead
// hoists the ori to the top of the uv block and still folds pair 4, so liveness is not the knob either;
// (b) 's32 nIdx;' declared before uv/uvFlip = BYTE-IDENTICAL to the body below (declaration order of the index
// is not a knob); (c) 'nOffset = 0;' as a statement after SetTransMatrix instead of in the for-init =
// 87.66% / 812 / 203 / 132 differing lines (worse - the move stays in the prologue and one more row shifts).
// The two fixpoints, stated once: retail kills uv in place at pair 3 ('ori a3,a3,0x3f00'), after which
// uvFlip's recorded value ((a3|0x80)) can no longer be substituted, so pair 4 keeps its two-step
// 'ori t1,t1,0x3f00'; every spelling measured here keeps uv live (combine folds pair 4 to 'ori X,a2,0x3f80'),
// which is why pair 3 cannot be in place. Same story in the prologue: our compile hoists the pair-1 constant
// ('addiu v0,a3,80') into the prologue, retail emits 'addiu v1,t0,80' inline and computes pair 2's +0x58 from
// the BARE base ('addiu t0,88') - that pinned v0 is what pushes the index load out of v1 into t1 and rotates
// the whole six-register hand. So it is one fixpoint, not four defects.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc1", func_80073B04);
#else
void func_80073B04(void) {
    WorldMapProjectionScratch* pScratch;
    SVECTOR* pVec;
    POLY_FT4* pBase;
    POLY_FT4* pPrim;
    P_TAG* pOt;
    s32 i;
    s32 nOtz;
    s32 nOffset;
    u16 uv;
    u16 uvFlip;
    s32 nIdx;

    uv = (g_WorldMapViewRotationYWords[0] >> 2) & 0x7F;
    uvFlip = uv | 0x80;
    nIdx = *(volatile s32*)&g_WorldMapPrimPacketIndex;
    D_8009C750[nIdx * 0x14] = D_8009C750[nIdx * 0x14 + 0x28] = uv;
    nIdx = *(volatile s32*)&g_WorldMapPrimPacketIndex;
    D_8009C750[nIdx * 0x14 + 4] = D_8009C750[nIdx * 0x14 + 0x2C] = uvFlip;
    uv |= 0x3F00;
    nIdx = *(volatile s32*)&g_WorldMapPrimPacketIndex;
    D_8009C750[nIdx * 0x14 + 8] = D_8009C750[nIdx * 0x14 + 0x30] = uv;
    uvFlip |= 0x3F00;
    nIdx = *(volatile s32*)&g_WorldMapPrimPacketIndex;
    D_8009C750[nIdx * 0x14 + 0xC] = D_8009C750[nIdx * 0x14 + 0x34] = uvFlip;
    pScratch = (WorldMapProjectionScratch*)PSX_SCRATCH;
    *(u16*)0x1F800004 = 0;
    pScratch->viewRotation.vx = 0;
    *(u16*)0x1F800002 = g_WorldMapViewRotationYWords[0];
    RotMatrixYXZ(&pScratch->viewRotation, (MATRIX*)0x1F800038);
    *(s32*)0x1F800054 = 0;
    *(s32*)0x1F800050 = 0;
    *(s32*)0x1F80004C = 0;
    CompMatrix(&g_WorldMapViewMatrix, (MATRIX*)0x1F800038, (MATRIX*)0x1F800018);
    SetRotMatrix((MATRIX*)0x1F800018);
    SetTransMatrix((MATRIX*)0x1F800018);
    pVec = &g_WorldMapQuadVertices[16];
    for (i = 0, nOffset = 0; i < 2; i++, pVec += 4, nOffset += 0x50) {
        pBase = (POLY_FT4*)(g_WorldMapPrimPacketIndex * sizeof(POLY_FT4) + (s32)g_WorldMapTilePrims);
        pPrim = (POLY_FT4*)(nOffset + (s32)pBase);
        nOtz = RotTransPers4(pVec, pVec + 1, pVec + 2, pVec + 3,
                             (long*)&pPrim->x0, (long*)&pPrim->x1,
                             (long*)&pPrim->x2, (long*)&pPrim->x3,
                             &pScratch->tileOtz, &pScratch->tileOtzFlag);
    }
    if (pScratch->tileOtzFlag >= 0) {
        pOt = (P_TAG*)((u32*)g_WorldMapRenderContext->pOt[0] + (nOtz >> g_GfxOTDepthShift));
        addPrim(pOt, (P_TAG*)&g_WorldMapTileDrawModes[1]);
        addPrim(pOt, (P_TAG*)&g_WorldMapTilePrims[g_WorldMapPrimPacketIndex]);
        addPrim(pOt, (P_TAG*)&g_WorldMapTilePrims[g_WorldMapPrimPacketIndex + 2]);
        addPrim(pOt, (P_TAG*)&g_WorldMapTileDrawModes[0]);
    }
}
#endif














// The world map's two full-screen textured quads; the second is a copy of the first.
extern POLY_FT4 g_WorldMapOverlayQuads[2];
extern DR_TPAGE g_WorldMapOverlayDrawTpage;
extern TILE g_WorldMapOverlayTiles[0x40];

// A projected map triangle, in GPU packet order: colour, screen pair, colour, pair, colour,
// pair. 0x1C bytes each, four per buffer half.
typedef struct {
    /* 0x00 */ u32 tag;
    /* 0x04 */ u8 r0;
    /* 0x05 */ u8 g0;
    /* 0x06 */ u8 b0;
    /* 0x07 */ u8 code;
    /* 0x08 */ s16 x0;
    /* 0x0A */ s16 y0;
    /* 0x0C */ u8 r1;
    /* 0x0D */ u8 g1;
    /* 0x0E */ u8 b1;
    /* 0x0F */ u8 pad1;
    /* 0x10 */ s16 x1;
    /* 0x12 */ s16 y1;
    /* 0x14 */ u8 r2;
    /* 0x15 */ u8 g2;
    /* 0x16 */ u8 b2;
    /* 0x17 */ u8 pad2;
    /* 0x18 */ s16 x2;
    /* 0x1A */ s16 y2;
} WorldMapTriPrim; // Size: 0x1C

extern WorldMapTriPrim g_WorldMapOverlayTriPrims[8];

/* best: 97.23% (648 bytes, 162 insns = retail exactly). The store order and every per-field
   symbol are right; the residual is WHERE the constant loads land, not a register tie.
   Retail: `li t0,0xD0` right after `li v0,0x2C` and `li v1,0x137` after `li v0,0x78`, i.e. the
   two-repeat constants are loaded ~8 instructions before their first store, so three
   registers are live at once (v0=0x78/0xD7/0x80, t0=0xD0 then 0x7F, v1=0x137 then 0xFF).
   Ours loads each constant at its first store and reuses $v0 for 0x78/0xD7/0xD0/0x137, then
   v0=0x80, t0=0x7F, v1=0xFF - the same multiset in different registers. That is sched2
   load placement (see levers c-two-loads-hoist-the / round 407: -fno-schedule-insns2 keeps a
   constant at the block top, -fno-schedule-insns at the load), not statement order: six
   source orders were measured in an earlier round, retail store order (below) is the best,
   and the callee-save saves already sit mid-block exactly as retail has them, so the unit
   flags are right. Not worth a permuter round (scheduler, per the lever).
   The one cosmetic diff is the TILE loop base: retail forms %hi(D_8009C8A6) (the array seen
   through tile->h) and stores at -0xB..0, ours forms g_WorldMapOverlayTiles+0xE; links identically.
*/
void WorldMapInitSemiTransPrims(void) {
    POLY_FT4* pPrim;
    POLY_G3* pPoly;
    TILE* pTile;
    s32 i;

    pPrim = g_WorldMapOverlayQuads;
    setPolyFT4(pPrim);
    pPrim->x0 = 208;
    pPrim->y0 = 120;
    pPrim->x1 = 311;
    pPrim->y1 = 120;
    pPrim->x2 = 208;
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
    pPrim->r0 = 0x80;
    pPrim->g0 = 0x80;
    pPrim->b0 = 0x80;
    pPrim->tpage = GetTPage(0, 0, 0x380, 0x100);
    pPrim->clut = GetClut(0x100, 0x1FE);
    SetSemiTrans(pPrim, 1);
    pPrim[1] = pPrim[0];
    SetDrawTPage(&g_WorldMapOverlayDrawTpage, 1, 0, GetTPage(0, 1, 0x380, 0x100));
    pPoly = (POLY_G3*)g_WorldMapOverlayTriPrims;
    for (i = 0; i < 8; i++, pPoly++) {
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
    pTile = g_WorldMapOverlayTiles;
    for (i = 0; i < 64; i++, pTile++) {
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
    /* 0x000 */ u8 unk0[0xB8];
    /* 0x0B8 */ SVECTOR rotation;
    /* 0x0C0 */ u8 unkC0[0x44];
    /* 0x104 */ s32 matrixTransX;
    /* 0x108 */ s32 matrixTransY;
    /* 0x10C */ s32 matrixTransZ;
} WorldMapScratch; // Size: 0x110


// The map-space position of one tile of the current grid.
typedef struct {
    /* 0x0 */ u16 x;
    /* 0x2 */ u16 y;
} WorldMapTilePos; // Size: 0x4

extern SVECTOR D_8009A340[];
extern WorldMapTilePos D_8009B6F4[0x20];
extern s32 g_WorldMapFadeLevel;

// ROUND 761: 91.48% / 1248 bytes (retail's exact size) / 311 insns against retail's 310, from
// 90.31 / 1236 / 308. Two changes, both new measurements:
// (a) TWO 2-APART TILE-POSITION POINTERS ARE REACHABLE from C, and they are the missing 2 insns:
//     `u16* pPosX = &D_8009B6F4[0].x; u16* pPosY = &D_8009B6F4[0].y;` with `pPosX += 2; pPosY += 2;`
//     in the loop tail emits retail's `addiu t3,t3,4 / addiu t4,t4,4` (the `+= 2` is 2 u16 = 4
//     bytes, so it reads as one element of the {x,y} table). 90.31 -> 91.16, 308 -> 310 insns.
// (b) THE TILE-POSITION/FLAGS BLOCK COMES *AFTER* THE TILE-TABLE addPrim IN RETAIL: moving
//     `addPrim(ot, &g_WorldMapOverlayDrawTpage)` above the nTileFlags load and the pTile base takes
//     the byte count to retail's exact 1248 and the percentage to 91.48 (311 insns - the extra one
//     is the tpage address, below). Dropping the DR_TPAGE* local for the symbol in the macro is
//     byte-identical, so the local is gone.
// RESIDUAL now: the tpage ADDRESS costs us 4 insns where retail spends 2. Retail keeps `a1 =
// &g_WorldMapOverlayDrawTpage` in a register and uses it for the tag load, the tag store AND the
// `(u32)p & 0xFFFFFF` term (`and a1,a1,a3`); we emit `lui %hi; lw`, then the bare symbol store
// macro (`lui $at; sw`) and a fresh `lui/addiu` for the value - 6 insns. Re-measured dead this
// round: the DR_TPAGE* local (byte-identical), so gcc 2.7.2 folds a constant-address store to the
// symbol macro whatever the spelling. The 4 insns are paid back by 3 mask-constant copies that
// retail keeps and we do not, hence only one insn net.
// PRESET SCREEN this round: gcc-2.7.2-cdk-psx COMPILE-FAILS on this body, gcc-2.6.0-psx scores
// 90.5 (below 91.48), so the unit's XenoWorldMap flags are right.
// Everything below is the older map of the same body; items 1 and 5 are now answered.
// ROUND 757: 90.31% (1236 bytes against retail's 1248, 308 vs 310 insns) - up from 82.80, and the
// body is now SEMANTICALLY correct where every earlier park read the wrong fields.
// SEMANTIC FIX: the three pinned tiles read three (x,z) pairs in g_GameState, and the old park had
// two of them one field off (it read playerMapPosX+4 = playerTileIndex and mapPosX+2 =
// mapPosZFraction). Retail: case 0x18 = scriptPosX @0x182C / scriptPosZ @0x1830, case 0x19 =
// mapPosX @0x184E / mapPosZ @0x1852, case 0x1A = playerMapPosX @0x1844 / playerMapPosZ @0x1846 -
// which is also why retail forms three separate bases off g_GameState+0x1B2C (+0x182C, +0x184E,
// +0x1844) and does UNSIGNED division by 315/341 (lhu -> multu 0xA01A01A1 / 0x80601807).
// LEVER (new, the 82.80 -> 90.31 step): the old body kept the y value in a shared `u16 y` and stored
// it after the switch; every arm then ended in the same /341 suffix and cross_jump merged the three
// divisions into ONE copy (12 insns, 1176 bytes). Writing BOTH stores INSIDE each arm (retail's own
// shape: x-div, sh x, y-div, sh y) leaves no shared suffix to merge and retail's three /341 copies
// come out; 1236 bytes, 308 insns. Case order 0x19 / slti 0x1A / 0x18 tree and the 0xCF/0x77 vs
// 0xD0/0x78 offsets are retail's.
// RESIDUAL (2 insns / 12 bytes), all codegen placement, measured this round:
// 1. retail keeps TWO tile-position pointers, t3 = D_8009B6F4 and t4 = t3+2, each +4 per iteration
//    (two addiu in the loop tail); ours uses one WorldMapTilePos* and `->y` as displacement 2. That
//    is retail's extra insn; no natural C spelling of a {x,y} struct gives two 2-apart bases.
// 2. addPrim(ot, &g_WorldMapOverlayDrawTpage): retail keeps the ADDRESS in a1 and uses it for both
//    the tag store and the OT link (`and a1,a1,a3`); ours folds the store to `lui $at; sw` and
//    re-forms the address with a second lui/addiu. Both spellings (symbol and DR_TPAGE* local) were
//    measured in round 374 and fold identically.
// 3. Prologue save order is sched2 (retail s3,s2,s1,s5,s7,s4,s6,ra,s0 - neither ascending nor
//    descending), and the loop-1 tail order (addiu s2,s2,24 / addiu s1,s1,1 around the jal) is the
//    scheduler too; this unit runs with insn scheduling on.
// 4. The doubled constants land in different registers (retail 0xA01A01A1 s0 / 0x80601807 t7 /
//    0xFFFFFF t5+a3 / 0xFF000000 s2+t0; ours t7 / t6 / t4+a2 / s0+a3) - allocator, and with 9
//    callee-saved registers live this is where the last percent will be.
// 5. `addiu a0,s3,184` vs retail's `addiu a0,s3,%lo(D_1F8000B8)`: retail reached &rotation through
//    the scratchpad-base symbol; links identically, ours is the cheaper form.
// BEST 91.91% / 1248 bytes (retail's exact size) / 311 insns against retail's 310.
// ROUND 762 - two gains over the round-761 91.48 body, both are ORDER OF ASSIGNMENT only,
// no new construct; the five-item list above is what is left.
// (a) 91.48 -> 91.77: assign the +0x1B2C visibility word FIRST, as a pointer
//     (pTileFlags = (u32*)&g_GameState.fieldScriptMemory[0xFE]), so gcc anchors the
//     g_GameState base at +0x1B2C and forms the three positions as retail's NEGATIVE addiu
//     (addiu s5,a3,-768 / s4,-734 / s3,-744). With the three positive bases written first gcc
//     anchored at +0x182C and the +0x1B2C word paid its own lui/addiu; 176 -> 130 differing lines.
// (b) 91.77 -> 91.91: pTile++ belongs in the for-UPDATE, and the tail is
//     nTileFlags >>= 1; pPosY += 2; pPosX += 2;  (pPosY BEFORE pPosX - retail's tail is
//     addiu t4,t4,4 then addiu t3,t3,4 and t4 is the y pointer). The whole loop-2 tail is now
//     instruction-identical to retail: srl, addiu t4, addiu t3, addiu s1, addiu t1, slti, bnez,
//     addiu t2 (pTile) in the delay slot.
// RESIDUAL is now only the caller-saved permutation plus item 1. Retail's loop 2 uses
// t2 tile / t1 tile+0xA / t3+t4 positions / t6 ctx / a2 flags / a1 tpage address / a3+t5 the two
// 0xFFFFFF copies / s2+t0 the two 0xFF000000; mine has the same instructions in the same order
// with t2+t1 tile, t3+t6 positions, t5 ctx, a3 flags, a2+t4 0xFFFFFF. A pure permutation, driven
// by the order gcc's local_alloc meets the pseudos in the preheader, which the C does not set.
// 1. addPrim(ot, &g_WorldMapOverlayDrawTpage) costs 6 address insns against retail's 2: retail
//    keeps a1 = &symbol in a register and uses it for the tag load, the tag store AND the
//    & 0xFFFFFF term (and a1,a1,a3); gcc folds the store to the bare symbol macro (lui $at; sw)
//    and re-forms the address for the mask. Measured dead in round 374 (the DR_TPAGE* local is
//    byte-identical) and again in round 761.
// 2. addiu a0,s3,184 beats retail's addiu a0,s3,%lo(D_1F8000B8); retail reached the scratchpad
//    rotation through a symbol, ours is the cheaper form, and both link to the same bytes.
// PRESET_G0 REJECTED for this unit (screen run this round, gcc-2.7.2 -O2 -G0): func_800740B8
// 91.91 -> 93.47, but WorldMapQueueFileLoads 87.93, WorldMapQueueTwoFileLoads 96.83,
// WorldMapInitGfxEnv 97.98, WorldMapInitSemiTransPrims 98.52, WorldMapQueueThreeFileLoads 99.52,
// WorldMapSetPositionFromState 99.77, WorldMapQueuePartyActorAnimLoads 99.85, func_800737EC
// 99.91, WorldMapDrawFadeFrames 99.94, WorldMapMainLoop 99.96. The XenoWorldMap flags are right.
// gcc-2.7.2-cdk-psx still COMPILE-FAILS on this body (cc1 exit 33), and gcc-2.6.0-psx scored
// 90.5 in round 761, so neither is the preset.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc1", func_800740B8);
#else
void func_800740B8(void) {
    WorldMapScratch* pScratch;
    WorldMapTriPrim* pTri;
    TILE* pTile;
    SVECTOR* pVertex;
    s32* pTarget;
    u16* pScriptPos;
    u16* pMapPos;
    u16* pPlayerPos;
    u16* pPosX;
    u16* pPosY;
    u32* pTileFlags;
    MATRIX* pGteMatrix;
    u32 nTileFlags;
    s32 nTransY;
    s32 i;

    pScratch = (WorldMapScratch*)0x1F800000;
    pGteMatrix = (MATRIX*)0x1F8000F0;
    // the scroll the camera follows is one x/y/z triple, so both ends come off one base
    pTarget = &g_WorldMapScrollTargetX;
    pTri = &g_WorldMapOverlayTriPrims[g_WorldMapPrimPacketIndex * 4];
    pVertex = D_8009A340;
    for (i = 0; i < 4; i++) {
        pScratch->rotation.vy = 0;
        pScratch->rotation.vx = 0;
        pScratch->rotation.vz = g_WorldMapViewRotationY;
        RotMatrix(&pScratch->rotation, pGteMatrix);
        pScratch->matrixTransX = (pTarget[0] >> 12) / 315 + 0x30;
        pScratch->matrixTransZ = g_WorldMapProjectionDistance;
        nTransY = (pTarget[2] >> 12) / 341 + 0x78;
        pScratch->matrixTransY = nTransY - g_WorldMapFadeLevel;
        gte_SetRotTransMatrix_gpr(pGteMatrix);
        gte_ldv3(pVertex, pVertex + 1, pVertex + 2);
        gte_rtpt();
        gte_stsxy3(&pTri->x0, &pTri->x1, &pTri->x2);
        pVertex += 3;
        addPrim(g_WorldMapRenderContext->pOt[0], pTri);
        pTri++;
    }

    // one bit per tile of this frame's grid; the state base below is formed off this word
    pTileFlags = (u32*)&g_GameState.fieldScriptMemory[0xFE];
    // three tiles of the grid are pinned to a world position instead of the tile table:
    // the script position, the position a script set, and the player's saved position.
    pScriptPos = (u16*)&g_GameState.scriptPosX;
    pMapPos = (u16*)&g_GameState.mapPosX;
    pPlayerPos = (u16*)&g_GameState.playerMapPosX;
    pPosX = &D_8009B6F4[0].x;
    pPosY = &D_8009B6F4[0].y;
    addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapOverlayDrawTpage);
    nTileFlags = *pTileFlags;
    pTile = &g_WorldMapOverlayTiles[g_WorldMapPrimPacketIndex * 0x20];
    for (i = 0; i < 0x20; i++, pTile++) {
        if (nTileFlags & 1) {
            switch (i) {
            case 0x18:
                pTile->x0 = pScriptPos[0] / 315 + 0xCF;
                pTile->y0 = pScriptPos[2] / 341 + 0x77;
                break;
            case 0x19:
                pTile->x0 = pMapPos[0] / 315 + 0xCF;
                pTile->y0 = pMapPos[2] / 341 + 0x77;
                break;
            case 0x1A:
                pTile->x0 = pPlayerPos[0] / 315 + 0xCF;
                pTile->y0 = pPlayerPos[1] / 341 + 0x77;
                break;
            default:
                pTile->x0 = *pPosX + 0xD0;
                pTile->y0 = *pPosY + 0x78;
                break;
            }
            addPrim(g_WorldMapRenderContext->pOt[0], pTile);
        }
        nTileFlags >>= 1;
        pPosY += 2;
        pPosX += 2;
    }
    addPrim(g_WorldMapRenderContext->pOt[0], &g_WorldMapOverlayQuads[g_WorldMapPrimPacketIndex]);
}
#endif





/* DECODE NOTE (round 374). Its 82.80% / 1176-byte best is superseded: the round-757 note above
   reads retail's real g_GameState fields and scores 90.31% / 1236 bytes. Every fact below is
   confirmed against the .s.

   What the function is: per frame it builds the map's GTE matrix in the scratchpad (rotY
   from g_WorldMapViewRotationY -> RotMatrix at 0x1F8000F0, then the three translation
   words at 0x1F800104/108/10C), projects 4 triangles of 3 vertices each with RTPT out of
   D_8009A340 into the 8 Gouraud packets at g_WorldMapOverlayTriPrims (0x1C bytes, GPU packet order:
   tag, colour, x0y0, colour, x1y1, colour, x2y2), and then writes the visible tiles'
   screen positions into TILE g_WorldMapOverlayTiles[0x20 per buffer half], one bit of the 32-bit
   visibility word at g_GameState+0x1B2C per tile, adding the DR_TPAGE g_WorldMapOverlayDrawTpage first and
   the POLY_FT4 pair g_WorldMapOverlayQuads[packetIndex] last.
   The divisors are 315 for x and 341 for y (0xD00D00D1 / 0x300C0301 signed, 0xA01A01A1 /
   0x80601807 unsigned); offsets 0xCF/0x77 for the three script-set tiles and 0xD0/0x78 for
   the table tiles, which is where the -1 comes from.

   Remaining differences, in order of size:
   1. The three switch arms jump into ONE shared copy of the y division (12 insns saved);
      retail has the whole /341 sequence duplicated per arm. Tried: x0 stored inside the
      arms with a shared y (this version), both stores inside the arms, four separate
      if/else arms, and each arm with its own u16 local - gcc's cross_jump merges the
      identical tails every time. The case-body ORDER is already retail's (0x18, 0x19,
      0x1A with the 0x19 test first), and the case values are 0x18/0x19/0x1A.
   2. addPrim(ot, &g_WorldMapOverlayDrawTpage) and addPrim(ot, pTile) use a base register in retail but
      gcc folds the symbol into `lui $at; sw` for the first store (both with the symbol
      spelled directly and through a DR_TPAGE* local).
   3. Frame is 0x30 where retail has 0x38 (one fewer callee-saved register: retail keeps
      both 0x1F8000F0 in $s5 and the 0x1F800000 base in $s3; mine rematerialises the
      0x1F8000F0 constant into $t8 after the RotMatrix call).
   4. Register-allocation ties: retail's 0xFFFFFF/0xFF000000 pairs are duplicated (t5/a3
      and s2/t0) and my scratchpad base and tile pointers land in different registers.
   The tail-end of loop 2 advances nTileFlags (>>= 1), pTile (0x10) and the packed
   position table pointer (4) while retail keeps TWO position pointers 2 bytes apart;
   that one is cosmetic now that pPos is a pointer local.
*/


extern void* g_WorldMapSlotPositions;
extern void* g_WorldMapSlotPrims;
extern void* g_WorldMapSlotPrimsCopy;
extern s32 g_WorldMapSlotPositionIndex;

typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 y;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 pad6;
} WorldMapSlot; // Size: 0x8

typedef struct {
    /* 0x0 */ u32 w0;
    /* 0x4 */ u32 w1;
    /* 0x8 */ u32 w2;
    /* 0xC */ u32 w3;
} WorldMapChunk; // Size: 0x10

void WorldMapAllocPrimBuffers(void) {
    WorldMapSlot* pSlot;
    POLY_FT4* pPrim;
    WorldMapChunk* pSrc;
    WorldMapChunk* pDst;
    WorldMapChunk* pEnd;
    s32 i;

    g_WorldMapSlotPositions = HeapAlloc(WORLD_MAP_SLOT_COUNT * sizeof(WorldMapSlot), 0);
    g_WorldMapSlotPrims = HeapAlloc(WORLD_MAP_SLOT_COUNT * sizeof(POLY_FT4), 0);
    g_WorldMapSlotPrimsCopy = HeapAlloc(WORLD_MAP_SLOT_COUNT * sizeof(POLY_FT4), 0);
    pSlot = (WorldMapSlot*)g_WorldMapSlotPositions;
    for (i = WORLD_MAP_SLOT_COUNT - 1; i != -1; i--) {
        pSlot->z = 0;
        pSlot->y = 0;
        pSlot->x = 0;
        pSlot++;
    }
    pPrim = (POLY_FT4*)g_WorldMapSlotPrims;
    for (i = WORLD_MAP_SLOT_COUNT - 1; i != -1; i--) {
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
        pPrim->clut = GetClut(WORLD_MAP_SLOT_CLUT_VRAM_X, WORLD_MAP_CLUT_VRAM_Y);
        pPrim->tpage = GetTPage(0, 0, WORLD_MAP_TEXTURE_VRAM_X, WORLD_MAP_TEXTURE_VRAM_Y);
        SetSemiTrans(pPrim, 1);
        pPrim++;
    }
    pSrc = (WorldMapChunk*)g_WorldMapSlotPrims;
    pDst = (WorldMapChunk*)g_WorldMapSlotPrimsCopy;
    // the copy is the whole slot prim buffer, counted in WorldMapChunks
    pEnd = pSrc + WORLD_MAP_SLOT_COUNT * sizeof(POLY_FT4) / sizeof(WorldMapChunk);
    do {
        *pDst++ = *pSrc++;
    } while (pSrc != pEnd);
    g_WorldMapSlotPositionIndex = 0;
}
