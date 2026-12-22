#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "psyq/memory.h"
#include "psyq/rand.h"
#include "system/model.h"
#include "system/sound.h"
#include "world_map/world_map.h"

// The scanline amplitude table is 0xC0 halfword entries, filled by WorldMapUpdateScanlineAmplitudes; the slot's
// fade level walks between these two bounds.
#define WORLD_MAP_SCANLINE_COUNT 0xC0
#define WORLD_MAP_SCANLINE_AMPLITUDE_MAX 0x40
#define WORLD_MAP_SCANLINE_AMPLITUDE_MIN 2

// The shade the fade quads are built with and reset to when a fade ends, and the shade
// their RGB channels ramp up to (the fast fade steps by 4, so it stops one step short).
#define WORLD_MAP_SHADE_NEUTRAL 0x80
#define WORLD_MAP_SHADE_MAX 0xFF
#define WORLD_MAP_SHADE_MAX_STEP4 0xFC

// Bit 1 of a primitive code byte: the primitive is drawn semi-transparent
// (same define as misc9.c)
#define WORLD_MAP_PRIM_CODE_SEMI_TRANS 0x2

// the short vector the sprite-group init calls take their position from (12-bit fixed,
// scaled down by the callers), in the scratchpad
#define WORLD_MAP_TILE_POS ((SVECTOR *)0x1F8000A0)

// the three sprite groups kept on the current slot's position
#define WORLD_MAP_SPRITE_GROUP40 40
#define WORLD_MAP_SPRITE_GROUP41 41
#define WORLD_MAP_SPRITE_GROUP42 42

// the map display buffer copied into VRAM when a mode initialises, and the VRAM
// position it is copied to
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the archive directory this overlay's files are read through
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// g_SoundControlFlags bit: an SPU transfer command is in flight (owned by
// include/system/sound.h, which declares the flags but not their bits)
#define SOUND_CTL_FLAG_TRANSFER_BUSY (1 << 4)

// the SPU's maximum volume, which SoundPlayAudioManager takes as its volume
#define SPU_VOL_MAX 0x7F

// frames SoundSetAudioManagerVolumeWithFade takes to reach silence
// (same define as misc6.c)
#define WORLD_MAP_SOUND_FADE_OUT_FRAMES 240

typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} Vec3; // Size: 0xC

typedef struct {
    /* 0x0 */ s32 w0;
    /* 0x4 */ s32 w1;
    /* 0x8 */ s32 w2;
    /* 0xC */ s32 w3;
} Quad; // Size: 0x10

typedef struct {
    /* 0x00 */ u8 pad0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ s16 targetSlot;
    /* 0x08 */ u8 pad8[0x18];
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ s16 hidden;
    /* 0x26 */ u8 pad26[0x2];
    /* 0x28 */ Vec3 pos;
    /* 0x34 */ u8 pad34[0x4];
    /* 0x38 */ s32 rotX;
    /* 0x3C */ s32 rotY;
    /* 0x40 */ s32 rotZ;
    /* 0x44 */ u8 pad44[0xC];
    /* 0x50 */ WorldMapSlotWork work;
    /* 0x78 */ u8 pad78[0x4];
    /* 0x7C */ s32 shakeAmount; // 12-bit fixed: rand() takes its range from it
} WorldMapSlot; // Size: 0x80

typedef struct WorldMapEntry {
    /* 0x00 */ u8 pad0[0x8];
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ s32 z;
    /* 0x14 */ u8 pad14[0xC];
    /* 0x20 */ MATRIX matrix;
    /* 0x40 */ ModelPart *pModel;
    /* 0x44 */ u32 pad44;
    /* 0x48 */ void *pPackets[2]; // prim lists, [0] source and [1] destination; g_WorldMapPrimPacketIndex picks one
    /* 0x50 */ struct WorldMapEntry *pParent;
} WorldMapEntry; // Size: 0x54

// One world map fade quad: a textured quad per fade-table entry, jittered by
// WorldMapDrawScanlineNoise so the wipe does not move in one block. The tpage word sits after the
// second vertex's texcoords, where the original object reads it.
typedef struct {
    /* 0x00 */ u8 tag[3];
    /* 0x03 */ u8 len;
    /* 0x04 */ u8 r;
    /* 0x05 */ u8 g;
    /* 0x06 */ u8 b;
    /* 0x07 */ u8 code;
    /* 0x08 */ s16 x0;
    /* 0x0A */ s16 y0;
    /* 0x0C */ u8 u0;
    /* 0x0D */ u8 v0;
    /* 0x0E */ u16 pad0E;
    /* 0x10 */ s16 x1;
    /* 0x12 */ s16 y1;
    /* 0x14 */ u8 u1;
    /* 0x15 */ u8 v1;
    /* 0x16 */ u16 tpage;
    /* 0x18 */ s16 x2;
    /* 0x1A */ s16 y2;
    /* 0x1C */ u8 u2;
    /* 0x1D */ u8 v2;
    /* 0x1E */ u16 pad1E;
    /* 0x20 */ s16 x3;
    /* 0x22 */ s16 y3;
    /* 0x24 */ u8 u3;
    /* 0x25 */ u8 v3;
    /* 0x26 */ u16 pad26;
} WorldMapScanlineQuad; // Size: 0x28

// The world map frame render context g_WorldMapRenderContext points at: partial view of the
// two ordering table heads it fills each frame.
typedef struct {
    /* 0x00 */ u8 pad0[0x70];
    /* 0x70 */ u_long *pOt[2];
} WorldMapRenderContext; // partial view

extern WorldMapSlot *g_WorldMapSlots;
extern WorldMapEntry *g_WorldMapGroups;
extern WorldMapRenderContext *g_WorldMapRenderContext;
extern DR_MOVE g_WorldMapDrawMovePrims[];
extern void WorldMapInitPolyFt4Prims(WorldMapEntry *pEntry, POLY_FT4 *pPrim, s32 count, s32 abr);
extern u8 g_WorldMapScriptModeScript[];
extern void WorldMapStartSlot(s32 arg0, s32 arg1);
extern void SoundPlaySoundEffectOnFreePair(s32 arg0);
extern void SoundSetAudioManagerVolumeWithFade(s32 *pManager, s32 arg1, s32 arg2);
extern s32 *g_SoundAudioManager;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern MATRIX g_WorldMapIdentityMatrix;
extern s32 g_WorldMapScreenCenterY;
extern s32 g_WorldMapCameraHeight;
extern s32 g_WorldMapRotationMatrixValid;
extern s16 D_1F8000A0[];
extern void WorldMapInitSpriteGroupSprites(s32, s16 *, s32);
extern u16 g_WorldMapFadeModeStateIds[];
extern u16 g_WorldMapFadeModeStateFrames[];
extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapScreenCenterY;
extern int WorldMapSetupPrimTemplates(WorldMapEntry *pEntry, POLY_FT4 *pPrim, s32 count);
extern s32 g_WorldMapCameraHeight;
extern SoundFile *g_MenuSedsFile;
extern s16 g_NextMapId;
extern s16 g_NextMapRotationY;
extern s16 g_NextMapFlags;
extern s32 g_WorldMapExitFlag;
extern s32 g_WorldMapWorkBuffer1;
extern s32 g_WorldMapWorkBuffer2;
extern s32 g_WorldMapTilePrimBuffer;
extern s32 g_WorldMapTilePrimBufferCopy;
extern s32 g_WorldMapDecompressedMapData;
extern void HeapFree(void *pMem);
extern void SoundStopAllElements(void);
extern void WorldMapFreeSpritePrimBuffers(void);
extern s32 g_WorldMapPrimPacketIndex;
extern u8 *g_WorldMapScanlineQuads[];
extern u8 *g_WorldMapScanlineQuadsSecond;
extern u16 *g_WorldMapScanlineAmplitudes;
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void SoundRemoveSedsEntry(void *p);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeSlotPool(void);
extern void WorldMapFreeTileCells(void);
// mode initialisation
typedef s32 (*WorldMapSlotFunc)(s32 index);

extern void WorldMapInitGfxEnv(void);
extern void WorldMapDrawFadeFrames(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 ArchiveDataSync(void);
extern void WorldMapDecompressMapData(void);
extern void WorldMapAllocSlotPool(void);
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapMode4EntryTriggered;
extern s32 g_WorldMapMoveCloudsCallback;
extern void WorldMapComputeClipPlaneVectors(void);
extern void ArchiveCdDataSync(s32 arg0);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern void WorldMapInitSpriteSets(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapQueueFileLoads(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void *g_GameCurLoadedWDS;
extern void *SoundLoadWdsFile(void *pWdsFile, s32 arg1);
extern void *g_WorldMapWdsFileBuffer;
extern void ArchiveSetIndex(s32 directoryIndex, s32 entryIndex);
extern void WorldMapSetGridPosition(VECTOR *pPos);
extern void WorldMapUpdateLoadQueue(void);
extern s32 Vsync(s32 mode);
extern s32 WorldMapGetQueuedLoadCount(void);
extern void SoundAddSedsEntry(void *pSedsFile);
extern s32 ArchiveDecodeAlignedSize(u32 entryIndex);
extern s32 g_WorldMapSoundBankFileIndex;
extern void *g_WorldMapSoundBankBuffer;
extern u8 g_SoundBankLoadBuffer[];
extern void *SoundCreateAudioManagerOnHeap(void *pBankBuffer);
extern void WorldMapAddSlot(WorldMapSlotFunc pInit, WorldMapSlotFunc pUpdate);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern s32 WorldMapModeInitFadeRect(s32 index);
extern s32 WorldMapUpdateScreenFade(s32 index);
extern s32 WorldMapStartFadeModeSequence(s32 index);
extern s32 WorldMapUpdateFadeModeSequence(s32 index);
extern s32 WorldMapInitCameraTargetSlotAtPlayerPosition(s32 index);
extern s32 WorldMapUpdateFadeModeCamera(s32 index);
extern s32 WorldMapInitGroupSlotAtPlayerPosition(s32 index);
extern s32 WorldMapUpdateSlotColorFade(s32 index);
extern s32 WorldMapInitScaledGroupSlot(s32 index);
extern s32 WorldMapUpdateSlotColorFadeFast(s32 index);
extern s32 WorldMapInitScanlineNoise(s32 index);
extern s32 WorldMapDrawScanlineNoise(s32 index);
extern s32 WorldMapInitScanlineAmplitude(s32 index);
extern s32 WorldMapUpdateScanlineAmplitudes(s32 index);
extern s32 WorldMapEnterNop(s32 index);
extern s32 WorldMapUpdateFrameWithoutGridSprites(s32 index);
extern s32 WorldMapSetSlotScriptTable(s32 index);
extern s32 WorldMapRunSlotScript(s32 index);
extern s32 WorldMapInitScriptCamera(s32 index);
extern s32 WorldMapUpdateScriptCamera(s32 index);
// the camera easing helpers (misc3.c) and the wrap check they feed their deltas to
extern s32 WorldMapApproachValue(s32 value, s32 target, s32 step);
extern void WorldMapApproachViewRotation(WorldMapSlot *pSlot, s32 *pScratch);
extern void WorldMapApproachHeight(WorldMapSlot *pSlot, s32 *pScratch);
extern void WorldMapApproachScrollTarget(WorldMapSlot *pSlot, s32 *pScratch);
extern void WorldMapWrapPosition(s32 *pPos);
extern s32 WorldMapSetupSpriteSetPrims(s32 index);
extern s32 WorldMapUpdateSpriteSetPrims(s32 index);
extern s32 WorldMapInitGridReload(s32 index);
extern s32 WorldMapUpdateGridReload(s32 index);
extern s32 WorldMapInitNop(s32 index);
extern s32 WorldMapUpdateFrame(s32 index);

s32 WorldMapInitSlotAtScrollPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->pos.x = g_WorldMapPlayerPosition.vx;
    pSlot->pos.y = g_WorldMapPlayerPosition.vy;
    pSlot->pos.z = g_WorldMapPlayerPosition.vz;
    return 1;
}
s32 WorldMapStartSpriteGroupsAtSlotPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    if (pSlot->command != 1) {
        return 1;
    }
    pSlot->command = 0;
    WORLD_MAP_TILE_POS->vx = pSlot->pos.x >> 12;
    WORLD_MAP_TILE_POS->vy = pSlot->pos.y >> 12;
    WORLD_MAP_TILE_POS->vz = pSlot->pos.z >> 12;
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP40, (s16 *)WORLD_MAP_TILE_POS, 0);
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP41, (s16 *)WORLD_MAP_TILE_POS, 0);
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP42, (s16 *)WORLD_MAP_TILE_POS, 0);
    return 1;
}



void WorldMapSetPrimColors(POLY_FT4 *pPrim, s32 count, s32 a, s32 b, s32 c) {
    s32 i;

    for (i = 0; i < count; i++, pPrim++) {
        pPrim->r0 = a;
        pPrim->g0 = b;
        pPrim->b0 = c;
    }
}

s32 WorldMapInitFadeGroups(s32 index) {
    WorldMapEntry *pGroup = g_WorldMapGroups;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->pos.x = g_WorldMapPlayerPosition.vx;
    pSlot->pos.y = 0xFFF80000;
    pSlot->pos.z = g_WorldMapPlayerPosition.vz;
    pSlot->work.burst.scale = 0;
    pSlot->work.burst.spread = -0x800;
    pSlot->work.burst.shade = 0x80;
    WorldMapSetupPrimTemplates(pGroup, pGroup->pPackets[0], pGroup->pModel->polyCount);
    pGroup = pGroup + 1;
    WorldMapSetupPrimTemplates(pGroup, pGroup->pPackets[0], pGroup->pModel->polyCount);
    return 3;
}








// The two GTE scale vectors the fade groups are scaled by, in the scratchpad. The
// address is a literal on purpose: naming a symbol here makes gcc materialise %hi/%lo
// through a saved register where the original stores through a bare lui $at.
typedef struct {
    /* 0x00 */ VECTOR first;
    /* 0x10 */ VECTOR second;
} WorldMapScaleVectors; // Size: 0x20

#define WORLD_MAP_SCALE_VECTORS ((WorldMapScaleVectors *)0x1F800000)

s32 WorldMapUpdateFadeGroups(s32 index) {
    WorldMapEntry *pGroup = g_WorldMapGroups;
    WorldMapEntry *pNextGroup;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 spread;
    s32 pos;

    if (pSlot->command == 1) {
        pSlot->command = 0;
    }
    pos = pSlot->pos.x >> 12;
    pGroup[1].x = pos;
    pGroup->x = pos;
    pos = pSlot->pos.y >> 12;
    pGroup[1].y = pos;
    pGroup->y = pos;
    pos = pSlot->pos.z >> 12;
    pGroup[1].z = pos;
    pGroup->z = pos;
    pGroup[1].matrix = g_WorldMapIdentityMatrix;
    pGroup->matrix = pGroup[1].matrix;
    WORLD_MAP_SCALE_VECTORS->first.vx = WORLD_MAP_SCALE_VECTORS->first.vz = pSlot->work.burst.scale;
    spread = pSlot->work.burst.spread;
    WORLD_MAP_SCALE_VECTORS->first.vy = WORLD_MAP_SCALE_VECTORS->second.vy = 0x1000;
    WORLD_MAP_SCALE_VECTORS->second.vx = WORLD_MAP_SCALE_VECTORS->second.vz = spread;
    ScaleMatrix(&pGroup->matrix, &WORLD_MAP_SCALE_VECTORS->first);
    ScaleMatrix(&pGroup[1].matrix, &WORLD_MAP_SCALE_VECTORS->second);
    pNextGroup = pGroup + 1;
    pSlot->work.burst.scale += 0x180;
    if (pSlot->work.burst.scale > 0x7FFF) {
        pSlot->work.burst.scale = 0x7FFF;
    }
    pSlot->work.burst.spread += 0x180;
    if (pSlot->work.burst.spread > 0x7FFF) {
        pSlot->work.burst.spread = 0x7FFF;
    }
    WorldMapSetPrimColors(pGroup->pPackets[g_WorldMapPrimPacketIndex], pGroup->pModel->polyCount,
                          pSlot->work.burst.shade, pSlot->work.burst.shade, pSlot->work.burst.shade);
    pGroup = pNextGroup;
    WorldMapSetPrimColors(pGroup->pPackets[g_WorldMapPrimPacketIndex], pGroup->pModel->polyCount,
                          pSlot->work.burst.shade, pSlot->work.burst.shade, pSlot->work.burst.shade);
    pSlot->work.burst.shade -= 4;
    if (pSlot->work.burst.shade < 0) {
        pSlot->work.burst.shade = 0;
        return 3;
    }
    return 1;
}
// The world map mode whose slots fade the screen in through the fade table
// (WorldMapUpdateScanlineAmplitudes, WorldMapUpdateSlotColorFade), initialised the same way as
// the other modes: load the map, its textures and its sound bank, then register each
// slot's init/update pair. Proposed name: WorldMapInitializeFadeMode.
void WorldMapInitializeFadeMode(void) {
    RECT rect;
    VECTOR *pPos;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(0x40, 0, 4, 2);
    while (ArchiveDataSync() >= 3) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = 2;
    g_WorldMapFadeStep = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapMoveCloudsCallback = (s32)WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    SoundFreeLoadedWdsAndAudioManager();
    pPos = &g_WorldMapPlayerPosition;
    pPos->vx = 0x4000000;
    g_WorldMapPlayerPosition.vy = 0xFFF40000;
    g_WorldMapPlayerPosition.vz = 0x4000000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapQueueFileLoads();
    WorldMapInitBackdropPrims();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    g_GameCurLoadedWDS = SoundLoadWdsFile(g_WorldMapWdsFileBuffer, 0);
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pPos);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    while (g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
    }
    HeapFree(g_WorldMapWdsFileBuffer);
    SoundAddSedsEntry(g_MenuSedsFile);
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer,
           ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, WorldMapUpdateScreenFade);
    WorldMapAddSlot(WorldMapStartFadeModeSequence, WorldMapUpdateFadeModeSequence);
    WorldMapAddSlot(WorldMapInitCameraTargetSlotAtPlayerPosition, WorldMapUpdateFadeModeCamera);
    WorldMapAddSlot(WorldMapInitGroupSlotAtPlayerPosition, WorldMapUpdateSlotColorFade);
    WorldMapAddSlot(WorldMapInitScaledGroupSlot, WorldMapUpdateSlotColorFadeFast);
    WorldMapAddSlot(WorldMapInitScanlineNoise, WorldMapDrawScanlineNoise);
    WorldMapAddSlot(WorldMapInitScanlineAmplitude, WorldMapUpdateScanlineAmplitudes);
    WorldMapAddSlot(WorldMapEnterNop, WorldMapUpdateFrameWithoutGridSprites);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapInitEncounterTimers();
}

void WorldMapExitToMap1FA(void) {
    u16 v;

    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeCloudBuffers();
    WorldMapFreeCloudPrimBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeTileCells();
    HeapFree(g_WorldMapWorkBuffer1);
    HeapFree(g_WorldMapWorkBuffer2);
    HeapFree(g_WorldMapTilePrimBuffer);
    HeapFree(g_WorldMapTilePrimBufferCopy);
    HeapFree(g_WorldMapDecompressedMapData);
    WorldMapFreeSlotPool();
    v = (u16)g_WorldMapCameraRot->vy;
    g_NextMapId = 0x1FA;
    g_NextMapFlags = 0;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
}
s32 WorldMapStartFadeModeSequence(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    pSlot->work.sequence.index = 0;
    pSlot->state = g_WorldMapFadeModeStateIds[pSlot->work.sequence.index];
    pSlot->stateTimer = g_WorldMapFadeModeStateFrames[pSlot->work.sequence.index];
    pSlot->work.sequence.index = pSlot->work.sequence.index + 1;
    return 1;
}
s32 WorldMapUpdateFadeModeSequence(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    switch (pSlot->state) {
    case 1:
        pSlot->stateTimer = pSlot->stateTimer - 1;
        if ((s16)pSlot->stateTimer < 0) {
            pSlot->state = g_WorldMapFadeModeStateIds[pSlot->work.sequence.index];
            pSlot->stateTimer = g_WorldMapFadeModeStateFrames[pSlot->work.sequence.index];
            pSlot->work.sequence.index = pSlot->work.sequence.index + 1;
        }
        break;
    case 2:
        WorldMapStartSlot(6, 1);
        pSlot->state = 1;
        break;
    case 3:
        WorldMapStartSlot(6, 0);
        pSlot->state = 1;
        break;
    case 4:
        WorldMapStartSlot(6, 2);
        pSlot->state = 1;
        break;
    case 5:
        WorldMapStartSlot(6, 3);
        pSlot->state = 1;
        break;
    case 6:
        WorldMapStartSlot(6, 4);
        pSlot->state = 1;
        break;
    case 7:
        WorldMapStartSlot(6, 5);
        pSlot->state = 1;
        break;
    case 8:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x2E);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x2F);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x30);
        pSlot->state = 1;
        break;
    case 0x10:
        WorldMapStartSlot(3, 1);
        WorldMapStartSlot(4, 1);
        pSlot->state = 1;
        break;
    case 0x11:
        WorldMapStartSlot(3, 2);
        pSlot->state = 1;
        break;
    case 0x3F:
        SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0,
                                           WORLD_MAP_SOUND_FADE_OUT_FRAMES);
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = 2;
        g_WorldMapFadeStep = 4;
        pSlot->state = 1;
        break;
    case 0x40:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
        pSlot->state = 0;
        break;
    case 0:
    default:
        break;
    }
    return 1;
}
s32 WorldMapInitCameraTargetSlotAtPlayerPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    g_WorldMapRotationMatrixValid = 0;
    pSlot->shakeAmount = 0x1000;
    g_WorldMapScreenCenterY = 0x78;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pSlot->command = 1;
    pSlot->state = 0;
    return 1;
}



s32 WorldMapUpdateFadeModeCamera(s32 index) {
    u8 *pScratch = (u8 *)0x1F800000;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 diff;
    s32 shake;

    switch (pSlot->command) {
    case 1:
        pSlot->state = 1;
        pSlot->command = 0;
        g_WorldMapCameraRot->vx = -0x80;
        g_WorldMapCameraRot->vy = -0x200;
        g_WorldMapCameraRot->vz = 0;
        pSlot->work.cameraEase.height = 0x980000;
        pSlot->work.cameraEase.targetPitch = pSlot->work.cameraEase.pitch = g_WorldMapCameraRot->vx << 12;
        g_WorldMapCameraHeight = 0x980000;
        pSlot->work.cameraEase.targetYaw = pSlot->work.cameraEase.yaw = g_WorldMapCameraRot->vy << 12;
        break;
    case 2:
        break;
    case 3:
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      g_WorldMapCameraRot);
    }
    if (pSlot->state == 1) {
        pSlot->work.cameraEase.height -= 0x10000;
        if (pSlot->work.cameraEase.height < 0x630000) {
            pSlot->work.cameraEase.height = 0x630000;
        }
        diff = pSlot->work.cameraEase.height - g_WorldMapCameraHeight;
        if (diff != 0) {
            g_WorldMapCameraHeight += diff >> 5;
        }
        pSlot->work.cameraEase.targetPitch += 0x1000;
        if (pSlot->work.cameraEase.targetPitch > 0x10000) {
            pSlot->work.cameraEase.targetPitch = 0x10000;
        }
        diff = pSlot->work.cameraEase.targetPitch - pSlot->work.cameraEase.pitch;
        if (diff != 0) {
            pSlot->work.cameraEase.pitch += diff >> 4;
            g_WorldMapCameraRot->vx = pSlot->work.cameraEase.pitch >> 12;
        }
        pSlot->work.cameraEase.targetYaw += 0x10000;
        if (pSlot->work.cameraEase.targetYaw > 0x4B0000) {
            pSlot->work.cameraEase.targetYaw = 0x4B0000;
        }
        diff = pSlot->work.cameraEase.targetYaw - pSlot->work.cameraEase.yaw;
        if (diff != 0) {
            pSlot->work.cameraEase.yaw += diff >> 5;
            g_WorldMapCameraRot->vy = pSlot->work.cameraEase.yaw >> 12;
        }
    }
    shake = rand() % (pSlot->shakeAmount >> 12) - (pSlot->shakeAmount >> 13);
    *(u16 *)(pScratch + 0xA2) = shake;
    g_WorldMapPathFrame.eye.vy = g_WorldMapPathFrame.eye.vy + shake;
    g_WorldMapPathFrame.at.vy = g_WorldMapPathFrame.at.vy + *(u16 *)(pScratch + 0xA2);
    return 1;
}


void WorldMapInitPolyFt4Prims(WorldMapEntry *pEntry, POLY_FT4 *pPrim, s32 count, s32 abr) {
    s32 i;

    for (i = 0; i < count; i++, pPrim++) {
        setPolyFT4(pPrim);
        pPrim->tpage = GetTPage(0, abr, 0x180, 0);
        setSemiTrans(pPrim, 1);
    }
    memcpy(pEntry->pPackets[1], pEntry->pPackets[0], count * sizeof(POLY_FT4));
}

s32 WorldMapInitGroupSlotAtPlayerPosition(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    WorldMapEntry *pEntry = &g_WorldMapGroups[2];

    pSlot->state = 0;
    pSlot->pos.x = g_WorldMapPlayerPosition.vx;
    pSlot->pos.y = g_WorldMapPlayerPosition.vy - 0x100000;
    pSlot->pos.z = g_WorldMapPlayerPosition.vz;
    pSlot->work.color.red = 0;
    pSlot->work.color.green = 0;
    pSlot->work.color.blue = 0;
    WorldMapInitPolyFt4Prims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, 1);
    pEntry->x = pSlot->pos.x >> 12;
    pEntry->y = pSlot->pos.y >> 12;
    pEntry->z = pSlot->pos.z >> 12;
    return 1;
}
s32 WorldMapUpdateSlotColorFade(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    WorldMapEntry *pEntry = &g_WorldMapGroups[2];
    POLY_FT4 *pPrim;
    s32 i;

    switch (pSlot->command) {
    case 1:
        pSlot->command = 0;
        pSlot->state = 1;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 0;
        pPrim = pEntry->pPackets[g_WorldMapPrimPacketIndex];
        for (i = 0; i < pEntry->pModel->polyCount; i++, pPrim++) {
            pPrim->code &= ~WORLD_MAP_PRIM_CODE_SEMI_TRANS;
            pPrim->r0 = WORLD_MAP_SHADE_NEUTRAL;
            pPrim->g0 = WORLD_MAP_SHADE_NEUTRAL;
            pPrim->b0 = WORLD_MAP_SHADE_NEUTRAL;
        }
        break;
    }
    if (pSlot->state != 0) {
        if (pSlot->state == 1) {
            pSlot->work.color.red += 1;
            pSlot->work.color.green += 1;
            pSlot->work.color.blue += 1;
            if (pSlot->work.color.red >= WORLD_MAP_SHADE_MAX) {
                pSlot->work.color.blue = WORLD_MAP_SHADE_MAX;
                pSlot->work.color.green = WORLD_MAP_SHADE_MAX;
                pSlot->work.color.red = WORLD_MAP_SHADE_MAX;
                pSlot->state = 0;
            }
        }
    }
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->work.color.red, pSlot->work.color.green, pSlot->work.color.blue);
    return 1;
}
s32 WorldMapInitScaledGroupSlot(s32 index) {
    u8 *pEntry = (u8 *)g_WorldMapGroups;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 0;
    pSlot->pos.x = g_WorldMapPlayerPosition.vx;
    pSlot->pos.y = g_WorldMapPlayerPosition.vy;
    pSlot->pos.z = g_WorldMapPlayerPosition.vz;
    pSlot->work.color.red = 0;
    pSlot->work.color.green = 0;
    pSlot->work.color.blue = 0;
    *(MATRIX *)(pEntry + 0x20) = g_WorldMapIdentityMatrix;
    *(s32 *)0x1F800008 = 0x1000;
    *(s32 *)0x1F800000 = 0x1000;
    *(s32 *)0x1F800004 = 0x7000;
    ScaleMatrix((MATRIX *)(pEntry + 0x20), (VECTOR *)0x1F800000);
    *(MATRIX *)(pEntry + 0x74) = *(MATRIX *)(pEntry + 0x20);
    WorldMapInitPolyFt4Prims((WorldMapEntry *)pEntry, *(u8 **)(pEntry + 0x48),
                  *(u16 *)(*(u8 **)(pEntry + 0x40) + 4), 3);
    pEntry += 0x54;
    WorldMapInitPolyFt4Prims((WorldMapEntry *)pEntry, *(u8 **)(pEntry + 0x48),
                  *(u16 *)(*(u8 **)(pEntry + 0x40) + 4), 3);
    return 1;
}s32 WorldMapUpdateSlotColorFadeFast(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    WorldMapEntry *pEntry = &g_WorldMapGroups[0];

    if (pSlot->command == 1) {
        pSlot->command = 0;
        pSlot->state = 1;
    }
    if (pSlot->state != 0) {
        if (pSlot->state == 1) {
            pSlot->work.color.red += 4;
            pSlot->work.color.green += 2;
            pSlot->work.color.blue += 1;
            if (pSlot->work.color.red >= WORLD_MAP_SHADE_MAX_STEP4) {
                pSlot->work.color.red = WORLD_MAP_SHADE_MAX_STEP4;
                pSlot->state = 0;
            }
        }
    }
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->work.color.red, pSlot->work.color.green, pSlot->work.color.blue);
    pEntry++;
    WorldMapSetPrimColors(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                  pEntry->pModel->polyCount,
                  pSlot->work.color.red, pSlot->work.color.green, pSlot->work.color.blue);
    return 1;
}
s32 WorldMapInitScanlineNoise(s32 index) {
    u8 **ppQuadBuffers = g_WorldMapScanlineQuads;
    Quad *pSrc;
    Quad *pDst;
    Quad *pEnd;
    u16 *pFill;
    u16 value;
    u8 level;
    u8 code;
    u8 shade;
    WorldMapScanlineQuad *pQuad;
    s32 i;

    ppQuadBuffers[0] = HeapAlloc(WORLD_MAP_SCANLINE_COUNT * sizeof(WorldMapScanlineQuad), 0);
    g_WorldMapScanlineQuadsSecond = HeapAlloc(WORLD_MAP_SCANLINE_COUNT * sizeof(WorldMapScanlineQuad), 0);
    g_WorldMapScanlineAmplitudes = HeapAlloc(WORLD_MAP_SCANLINE_COUNT * sizeof(u16), 0);
    i = 0;
    level = 9;
    code = 0x2C;
    pQuad = (WorldMapScanlineQuad *)ppQuadBuffers[0];
    shade = WORLD_MAP_SHADE_NEUTRAL;
    for (; i < WORLD_MAP_SCANLINE_COUNT; i++) {
        pQuad->code = code;
        pQuad->len = level;
        pQuad->r = shade;
        pQuad->g = shade;
        pQuad->b = shade;
        pQuad->code |= 1;
        pQuad->tpage = GetTPage(2, 0, 0x280, 0x100);
        pQuad++;
    }
    pSrc = (Quad *)g_WorldMapScanlineQuads[0];
    pDst = (Quad *)g_WorldMapScanlineQuadsSecond;
    pEnd = pSrc + 0x1E0;
    do {
        *pDst++ = *pSrc++;
    } while (pSrc != pEnd);
    pFill = g_WorldMapScanlineAmplitudes;
    // u16 local, not a literal: retail materialises the 1 once before the loop
    value = 1;
    for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
        *pFill++ = value;
    }
    return 1;
}
s32 WorldMapDrawScanlineNoise(s32 index) {
    WorldMapScanlineQuad *pQuad = (WorldMapScanlineQuad *)g_WorldMapScanlineQuads[g_WorldMapPrimPacketIndex];
    u16 *pFade = g_WorldMapScanlineAmplitudes;
    DR_MOVE *pMove;
    s32 delta;
    s32 i;
    RECT rect;

    for (i = 0; i < WORLD_MAP_SCANLINE_COUNT; i++) {
        delta = rand() % *pFade - *pFade / 2;
        pFade++;
        pQuad->y0 = i;
        pQuad->y1 = i;
        pQuad->v0 = i;
        pQuad->v1 = i;
        pQuad->u0 = 0;
        pQuad->u1 = 0xC0;
        pQuad->u2 = 0;
        pQuad->u3 = 0xC0;
        pQuad->x0 = delta + 0x40;
        pQuad->x1 = delta + 0x100;
        pQuad->x2 = delta + 0x40;
        pQuad->x3 = delta + 0x100;
        pQuad->y2 = i + 1;
        pQuad->y3 = i + 1;
        pQuad->v2 = i + 1;
        pQuad->v3 = i + 1;
        addPrim(g_WorldMapRenderContext->pOt[0], pQuad);
        pQuad++;
    }
    rect.x = 0x40;
    rect.w = 0xC0;
    rect.h = 0xD8;
    rect.y = g_WorldMapPrimPacketIndex * 0xD8;
    SetDrawMove(&g_WorldMapDrawMovePrims[g_WorldMapPrimPacketIndex], &rect, 0x280, 0x100);
    pMove = &g_WorldMapDrawMovePrims[g_WorldMapPrimPacketIndex];
    addPrim(g_WorldMapRenderContext->pOt[0], pMove);
    return 1;
}
s32 WorldMapInitScanlineAmplitude(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->state = 0;
    pSlot->work.scanline.amplitude = 1;
    return 1;
}

s32 WorldMapUpdateScanlineAmplitudes(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    s32 i;
    u16 *pFill;
    s32 start;
    s16 level;
    s16 request;

    request = pSlot->command - 1;
    switch (request) {
    case 0:
        pSlot->command = 0;
        pSlot->state = 1;
        break;
    case 1:
        pSlot->command = 0;
        pSlot->state = 2;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 3;
        break;
    case 3:
        pSlot->command = 0;
        pSlot->state = 4;
        break;
    case 4:
        pSlot->command = 0;
        pSlot->state = 5;
        break;
    }
    switch (pSlot->state) {
    case 0:
        break;
    case 1:
        pFill = g_WorldMapScanlineAmplitudes;
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->work.scanline.amplitude;
        }
        start = rand() & 0x3F;
        pFill = g_WorldMapScanlineAmplitudes + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        start = (rand() & 0x3F) + 0x40;
        pFill = g_WorldMapScanlineAmplitudes + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        start = (rand() & 0x1F) + 0x80;
        pFill = g_WorldMapScanlineAmplitudes + start;
        i = start;
        while (i < start + (rand() & 0x1F) + 1) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            i++;
            pFill++;
        }
        break;
    case 2:
        pFill = g_WorldMapScanlineAmplitudes;
        pSlot->work.scanline.amplitude += 1;
        if (pSlot->work.scanline.amplitude > WORLD_MAP_SCANLINE_AMPLITUDE_MAX) {
            pSlot->work.scanline.amplitude = WORLD_MAP_SCANLINE_AMPLITUDE_MAX;
        }
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->work.scanline.amplitude;
        }
        break;
    case 3:
        pFill = g_WorldMapScanlineAmplitudes;
        pSlot->work.scanline.amplitude -= 1;
        if (pSlot->work.scanline.amplitude < WORLD_MAP_SCANLINE_AMPLITUDE_MIN) {
            pSlot->work.scanline.amplitude = WORLD_MAP_SCANLINE_AMPLITUDE_MIN;
        }
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = pSlot->work.scanline.amplitude;
        }
        break;
    case 4:
        pFill = g_WorldMapScanlineAmplitudes;
        for (i = 0; i < WORLD_MAP_SCANLINE_COUNT; i++) {
            if ((rand() & 3) == 0) {
                *pFill = (rand() & 0x3F) + 1;
            }
            pFill++;
        }
        break;
    case 5:
        pFill = g_WorldMapScanlineAmplitudes;
        // s16 local, not a literal: retail materialises the 2 once before the loop
        level = WORLD_MAP_SCANLINE_AMPLITUDE_MIN;
        for (i = WORLD_MAP_SCANLINE_COUNT - 1; i >= 0; i--) {
            *pFill++ = level;
        }
        break;
    }
    return 1;
}
// The second fade mode: the same initialisation as WorldMapInitializeFadeMode above, but the slot
// table is driven by a script and five sprite sets of its own.
void WorldMapInitializeScriptMode(void) {
    RECT rect;
    VECTOR *pPos;
    WorldMapSlotFunc pSpriteSetInit;
    WorldMapSlotFunc pSpriteSetUpdate;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(0x40, 0, 4, 2);
    while (ArchiveDataSync() >= 3) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = 2;
    g_WorldMapFadeStep = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapMoveCloudsCallback = (s32)WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    SoundFreeLoadedWdsAndAudioManager();
    pPos = &g_WorldMapPlayerPosition;
    pPos->vx = 0x70A9000;
    g_WorldMapPlayerPosition.vy = 0xFFEB8000;
    g_WorldMapPlayerPosition.vz = 0x42AA000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapQueueFileLoads();
    WorldMapInitBackdropPrims();
    WorldMapRelocateMapEntryOffsets();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    g_GameCurLoadedWDS = SoundLoadWdsFile(g_WorldMapWdsFileBuffer, 0);
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pPos);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    while (g_SoundControlFlags & SOUND_CTL_FLAG_TRANSFER_BUSY) {
    }
    HeapFree(g_WorldMapWdsFileBuffer);
    SoundAddSedsEntry(g_MenuSedsFile);
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer,
           ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, WorldMapUpdateScreenFade);
    WorldMapAddSlot(WorldMapSetSlotScriptTable, WorldMapRunSlotScript);
    WorldMapAddSlot(WorldMapInitScriptCamera, WorldMapUpdateScriptCamera);
    pSpriteSetInit = WorldMapSetupSpriteSetPrims;
    pSpriteSetUpdate = WorldMapUpdateSpriteSetPrims;
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(pSpriteSetInit, pSpriteSetUpdate);
    WorldMapAddSlot(WorldMapInitGridReload, WorldMapUpdateGridReload);
    WorldMapAddSlot(WorldMapInitNop, WorldMapUpdateFrame);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    WorldMapInitEncounterTimers();
}

s32 WorldMapExitToMap269(void) {
    u16 v;

    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeSpritePrimBuffers();
    WorldMapFreeCloudBuffers();
    WorldMapFreeCloudPrimBuffers();
    WorldMapFreeTileAnimEntries();
    WorldMapFreeFrameAnimEntries();
    WorldMapFreeSpriteGroupTable();
    WorldMapFreePrimTemplateBuffers();
    WorldMapFreeTileCells();
    HeapFree(g_WorldMapWorkBuffer1);
    HeapFree(g_WorldMapWorkBuffer2);
    HeapFree(g_WorldMapTilePrimBuffer);
    HeapFree(g_WorldMapTilePrimBufferCopy);
    HeapFree(g_WorldMapDecompressedMapData);
    WorldMapFreeSlotPool();
    v = (u16)g_WorldMapCameraRot->vy;
    g_NextMapId = 0x269;
    g_NextMapFlags = 2;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
    return 1;
}

// The live body directly below this block matches 100% (index-then-symbol
// order): the pointer local is what misallocates here.
// Parked alternative: 51.67%. Instruction multiset is identical; the original computes the
// slot pointer (sll/addu) before forming the address of g_WorldMapScriptModeScript, gcc forms
// the address first. 46.11% for the slot-pointer-first order; declaring pData
// before pSlot puts the symbol address first and reaches 51.67%. Also tried:
// two separate statements, a s32 value temp, `g_WorldMapSlots + index`, and an
// explicit offset local.
/*
s32 WorldMapSetSlotScriptTable(s32 index) {
    u8 *pData = g_WorldMapScriptModeScript;
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    pSlot->work.script.pc = (s32)pData;
    return 1;
}
*/
s32 WorldMapSetSlotScriptTable(s32 index) {
    g_WorldMapSlots[index].work.script.pc = (u32)g_WorldMapScriptModeScript;
    return 1;
}

s32 WorldMapInitScriptCamera(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];

    g_WorldMapScreenCenterY = 0x78;
    pSlot->shakeAmount = 0x1000;
    pSlot->pos.x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    pSlot->pos.y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    pSlot->pos.z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pSlot->state = 0;
    pSlot->command = 0;
    pSlot->work.scriptCamera.cameraHeight = 0x500000;
    g_WorldMapCameraRot->vx = -0x220;
    g_WorldMapCameraRot->vy = 0;
    g_WorldMapCameraRot->vz = 0;
    pSlot->rotX = pSlot->work.scriptCamera.targetRotX = -0x220000;
    pSlot->rotY = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot->vy << 12;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraHeight = 0x500000;
    pSlot->rotZ = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot->vz << 12;
    return 1;
}

s32 WorldMapUpdateScriptCamera(s32 index) {
    WorldMapSlot *pSlot = &g_WorldMapSlots[index];
    u8 *pScratch = (u8 *)0x1F800000;
    s16 request;
    s32 shake;

    request = pSlot->command - 1;
    switch (request) {
    case 0:
        pSlot->command = 0;
        pSlot->state = 1;
        pSlot->work.scriptCamera.targetRotX = pSlot->rotX;
        pSlot->work.scriptCamera.targetRotY = pSlot->rotY;
        pSlot->work.scriptCamera.targetRotZ = pSlot->rotZ;
        break;
    case 1:
        pSlot->command = 0;
        pSlot->state = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x3E0000;
        g_WorldMapCameraRot->vx = -0x20;
        g_WorldMapCameraRot->vy = 0xD70;
        g_WorldMapCameraRot->vz = 0;
        pSlot->rotX = pSlot->work.scriptCamera.targetRotX = 0xFFFE0000;
        pSlot->rotY = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot->vy << 12;
        g_WorldMapCameraHeight = 0x3E0000;
        pSlot->rotZ = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot->vz << 12;
        break;
    case 2:
        pSlot->command = 0;
        pSlot->state = 2;
        break;
    case 3:
        pSlot->command = 0;
        pSlot->state = 3;
        g_WorldMapScrollTarget.vx = 0x07499000;
        g_WorldMapScrollTarget.vy = 0xFFE74000;
        g_WorldMapScrollTarget.vz = 0x0408A000;
        break;
    case 4:
        pSlot->command = 0;
        pSlot->state = 4;
        break;
    case 5:
        pSlot->state = 5;
        pSlot->shakeAmount = 0x1000;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x320000;
        g_WorldMapCameraRot->vx = 0x40;
        g_WorldMapCameraRot->vy = 0xD40;
        g_WorldMapCameraRot->vz = 0;
        pSlot->rotX = pSlot->work.scriptCamera.targetRotX = 0x40000;
        pSlot->rotY = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot->vy << 12;
        g_WorldMapCameraHeight = 0x320000;
        pSlot->rotZ = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot->vz << 12;
        pSlot->pos.x = g_WorldMapScrollTarget.vx = 0x01379000;
        pSlot->pos.y = g_WorldMapScrollTarget.vy = 0xFFEE0000;
        pSlot->pos.z = g_WorldMapScrollTarget.vz = 0x04B2A000;
        break;
    case 6:
        pSlot->command = 0;
        pSlot->state = 6;
        break;
    case 7:
        pSlot->state = 7;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x100000;
        g_WorldMapCameraRot->vx = -0x90;
        g_WorldMapCameraRot->vy = -0x510;
        g_WorldMapCameraRot->vz = 0;
        pSlot->rotX = pSlot->work.scriptCamera.targetRotX = 0xFFF70000;
        pSlot->rotY = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot->vy << 12;
        g_WorldMapCameraHeight = 0x100000;
        pSlot->rotZ = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot->vz << 12;
        pSlot->pos.x = g_WorldMapScrollTarget.vx = 0x07529000;
        pSlot->pos.y = g_WorldMapScrollTarget.vy = 0xFFE74000;
        pSlot->pos.z = g_WorldMapScrollTarget.vz = 0x02A3A000;
        break;
    case 8:
        pSlot->command = 0;
        pSlot->state = 8;
        break;
    case 9:
        pSlot->state = 9;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x320000;
        g_WorldMapCameraRot->vx = -0x160;
        g_WorldMapCameraRot->vy = 0xDE0;
        g_WorldMapCameraRot->vz = 0;
        pSlot->rotX = pSlot->work.scriptCamera.targetRotX = 0xFFEA0000;
        pSlot->rotY = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot->vy << 12;
        g_WorldMapCameraHeight = 0x320000;
        pSlot->rotZ = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot->vz << 12;
        pSlot->pos.x = g_WorldMapScrollTarget.vx = 0x02659000;
        pSlot->pos.y = g_WorldMapScrollTarget.vy = 0xFFEF0000;
        pSlot->pos.z = g_WorldMapScrollTarget.vz = 0x06D8A000;
        break;
    case 10:
        pSlot->state = 10;
        pSlot->command = 0;
        pSlot->work.scriptCamera.cameraHeight = 0x290000;
        g_WorldMapCameraRot->vx = -0x1A0;
        g_WorldMapCameraRot->vy = 0x160;
        g_WorldMapCameraRot->vz = 0;
        pSlot->rotX = pSlot->work.scriptCamera.targetRotX = 0xFFE60000;
        pSlot->rotY = pSlot->work.scriptCamera.targetRotY = g_WorldMapCameraRot->vy << 12;
        g_WorldMapCameraHeight = 0x290000;
        pSlot->rotZ = pSlot->work.scriptCamera.targetRotZ = g_WorldMapCameraRot->vz << 12;
        pSlot->pos.x = g_WorldMapScrollTarget.vx = 0x04BA9000;
        pSlot->pos.y = g_WorldMapScrollTarget.vy = 0xFFD78000;
        pSlot->pos.z = g_WorldMapScrollTarget.vz = 0x01DDA000;
        break;
    case 11:
        pSlot->command = 0;
        pSlot->state = 11;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      (u16 *)g_WorldMapCameraRot);
    }
    switch (pSlot->state) {
    case 1:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFFE0000, 0x5D17);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x580000, 0x10000);
        break;
    case 2:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFE10000, 0xFFFF0000);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x01290000, 0x10000);
        pSlot->work.scriptCamera.cameraHeight = WorldMapApproachValue(pSlot->work.scriptCamera.cameraHeight, 0x490000, 0x10000);
        break;
    case 3:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFFF0000, 0x10000);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x01290000, 0x10000);
        pSlot->work.scriptCamera.cameraHeight = WorldMapApproachValue(pSlot->work.scriptCamera.cameraHeight, 0x2B0000, 0xFFFF0000);
        break;
    case 4:
        pSlot->shakeAmount = pSlot->shakeAmount + 0x200;
        if (pSlot->shakeAmount > 0x8000) {
            pSlot->shakeAmount = 0x8000;
            pSlot->state = 0;
        }
        break;
    case 6:
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0xF40000, 0x4000);
        break;
    case 8:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0x50000, 0x2000);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x10000, 0x8000);
        break;
    case 11:
        pSlot->work.scriptCamera.targetRotX = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotX, 0xFFF80000, 0x2400);
        pSlot->work.scriptCamera.targetRotY = WorldMapApproachValue(pSlot->work.scriptCamera.targetRotY, 0x2C0000, 0x2C00);
        pSlot->work.scriptCamera.cameraHeight = WorldMapApproachValue(pSlot->work.scriptCamera.cameraHeight, 0x100000, -0x3200);
        g_WorldMapScrollTarget.vx = WorldMapApproachValue(g_WorldMapScrollTarget.vx, 0x04CD9000, 0x2600);
        g_WorldMapScrollTarget.vy = WorldMapApproachValue(g_WorldMapScrollTarget.vy, 0xFFEA4000, 0x2580);
        g_WorldMapScrollTarget.vz = WorldMapApproachValue(g_WorldMapScrollTarget.vz, 0x01C8A000, -0x2A00);
        WorldMapWrapPosition((s32 *)&g_WorldMapScrollTarget);
        break;
    case 0:
    default:
        break;
    }
    WorldMapApproachViewRotation(pSlot, (s32 *)pScratch);
    WorldMapApproachHeight(pSlot, (s32 *)pScratch);
    WorldMapApproachScrollTarget(pSlot, (s32 *)pScratch);
    shake = rand() % (pSlot->shakeAmount >> 12) - (pSlot->shakeAmount >> 13);
    *(s16 *)(pScratch + 0xA2) = shake;
    g_WorldMapPathFrame.eye.vy = g_WorldMapPathFrame.eye.vy + shake;
    g_WorldMapPathFrame.at.vy = g_WorldMapPathFrame.at.vy + *(u16 *)(pScratch + 0xA2);
    return 1;
}
























