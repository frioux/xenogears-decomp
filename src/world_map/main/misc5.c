#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "world_map/world_map.h"

// Tile coordinates the sprite-group calls below read out of the scratchpad: the
// three halfwords at 0x1F8000A0 are one short vector, handed over by address.
#define WORLD_MAP_TILE_POS ((SVECTOR *)0x1F8000A0)

// sprite group this slot drives, and how long its activation lasts
#define WORLD_MAP_SPRITE_GROUP9 9
#define WORLD_MAP_SPRITE_GROUP9_TIMER 60

// the sprite groups WorldMapUpdateActorState's transitions start, and the one the group 0
// actor draws
#define WORLD_MAP_SPRITE_GROUP15 15
#define WORLD_MAP_SPRITE_GROUP16 16
#define WORLD_MAP_SPRITE_GROUP17 17
#define WORLD_MAP_SPRITE_GROUP18 18

// the map display buffer copied into VRAM when a mode initialises, and the VRAM
// position it is copied to
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the fade the mode initialiser plays before the map is drawn: this many frames of
// WorldMapDrawFadeFrames, lifting the shade by WORLD_MAP_INIT_FADE_COLOR_STEP each frame
// (same defines as misc3.c, misc4.c and misc6.c)
#define WORLD_MAP_INIT_FADE_FRAMES 64
#define WORLD_MAP_INIT_FADE_COLOR_STEP 4

// the ambient rate the fade and the mode initialiser draw the map with, from libgpu's abr
// table: abr 2 halves the front colour (same define as misc3.c, misc4.c and misc6.c)
#define WORLD_MAP_TPAGE_ABR_HALF_FRONT 2

// the screen centre row this unit's slot handler starts its mode with (same define as misc4.c
// and misc6.c)
#define WORLD_MAP_SCREEN_CENTER_Y 0x78

// the archive directory this overlay's files are read through
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// the two scene layers each group actor pair scales (4/5 and 6/7)
#define WORLD_MAP_GROUP_LAYER_COUNT 2

// the 12-bit fixed-point scale both layer updaters clamp to
#define WORLD_MAP_SCALE_MAX 0x7F00

// the path speed the group 0 actor's per-frame advance is clamped to: it decelerates to the
// minimum and accelerates back to the maximum, which is also the speed it starts at
#define WORLD_MAP_GROUP0_PATH_SPEED_MIN 0x80
#define WORLD_MAP_GROUP0_PATH_SPEED_MAX 0x100

// The state every handler in this unit hands back as its slot's next state: 1 runs the
// update handler every frame, 3 does nothing further, which is what the finished handlers
// return (same defines as misc4.c, misc6.c, misc10.c and misc11.c).
#define WORLD_MAP_SLOT_STATE_UPDATE 1
#define WORLD_MAP_SLOT_STATE_IDLE 3

typedef struct {
    /* 0x00 */ u8 pad0[0x4];
    /* 0x04 */ s16 command;
    /* 0x06 */ u8 endMarker[0x1A];
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ u8 pad24[0x4];
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 w; // fourth word of the x/y/z vector, copied whole with it
    /* 0x38 */ u32 dirX;
    /* 0x3C */ u32 dirY;
    /* 0x40 */ u32 dirZ; // added to z every update
    /* 0x44 */ u8 pad44[0xC];
    /* 0x50 */ WorldMapSlotWork work;
    /* 0x78 */ u8 pad78[0x4];
    /* 0x7C */ s32 pad7C;
} WorldMapPlayer; // Size: 0x80

// sound-effect bank header: +0x14 is the sed id sound commands are played from,
// the same field SoundFile declares at the same offset
typedef struct {
    /* 0x00 */ u8 pad0[0x14];
    /* 0x14 */ u16 sedId;
} SoundSedsBank; // Size: unknown, only +0x14 is read

// One control point of the track table at g_WorldMapGroup0PathPoints (stride 8): three halfword
// coordinates that WorldMapInterpolateQuadraticVector reads, plus the -1
// terminator that ends a track.
typedef struct {
    /* 0x00 */ s16 vx;
    /* 0x02 */ s16 vy;
    /* 0x04 */ s16 vz;
    /* 0x06 */ s16 endMarker;
} WorldMapTrackPoint; // Size: 0x8

typedef struct {
    /* 0x00 */ s32 x;
    /* 0x04 */ s32 y;
    /* 0x08 */ s32 z;
    /* 0x0C */ s32 w;
} WorldMapPos; // Size: 0x10

// 0x54-byte scene-layer entry. g_WorldMapGroups is an array of them: the group 4..11
// layers sit at indexes 4..11 (file offsets 0x150..0x39C), layer 0 at offset 0.
typedef struct WorldMapSceneLayer {
    /* 0x00 */ s16 hidden; // nonzero: the sprite-set draw pass skips the entry
    /* 0x02 */ u8 pad2[0x6];
    /* 0x08 */ WorldMapPos pos;
    /* 0x18 */ SVECTOR rot;
    /* 0x20 */ MATRIX mat;
    /* 0x40 */ u8 *pPrimHeader; // header whose +0x4 is the prim count
    /* 0x44 */ u8 pad44[0x4];
    /* 0x48 */ u8 *pPrims; // prim list drawn for the layer
    /* 0x4C */ u8 *pPrimsCopy; // the layer's copy of pPrims
    /* 0x50 */ struct WorldMapSceneLayer *pParent; // layer WorldMapSetSpriteSetParent hangs this set off
} WorldMapSceneLayer; // Size: 0x54

// the prim template header a layer's pPrimHeader points at: +0x4 is how many
// prims WorldMapSetupPrimTemplates copies out of the layer's pPrims
typedef struct {
    /* 0x00 */ u8 pad0[0x4];
    /* 0x04 */ u16 primCount;
} WorldMapPrimHeader; // Size: unknown, only +0x4 is read

extern WorldMapPlayer *g_WorldMapSlots;
extern WorldMapSceneLayer *g_WorldMapGroups;
extern u16 g_WorldMapSlotStateIds[];
extern u16 g_WorldMapSlotStateFrames[];
extern WorldMapTrackPoint g_WorldMapGroup0PathPoints[];
extern u16 g_WorldMapGroupModeStateIds[];
extern u16 g_WorldMapGroupModeStateFrames[];
// The three g_WorldMapCameraTarget words at 0x8009BE28 are one x/y/z triple. A field
// address of a struct-typed symbol survives gcc's `*&x` fold where the address of the
// plain global does not, and case 4 of WorldMapUpdateShakingCamera keeps that address in a register.
// the two offsets accumulated by the random jitter below: [0] the path frame
// WorldMapBuildViewMatrix builds the view matrix from, [1] the one WorldMapBuildPathFrame fills
extern WorldMapTrackPoint g_WorldMapCameraPathPoints[];
extern void WorldMapWrapDelta(void *pVec);
extern MATRIX g_WorldMapViewMatrix;
extern void WorldMapBuildPathFrame(void *, void *, s32, void *);
extern void WorldMapBuildViewMatrix(s32 *pPos);
extern int rand(void);
extern s32 g_WorldMapScreenCenterY;
extern s32 g_WorldMapCameraHeight;
extern s32 g_WorldMapRotationMatrixValid;
extern SoundSedsBank *g_MenuSedsFile;
extern s32 g_WorldMapWorkBuffer1;
extern s32 g_WorldMapWorkBuffer2;
extern s32 g_WorldMapTilePrimBuffer;
extern s32 g_WorldMapTilePrimBufferCopy;
extern s32 g_WorldMapDecompressedMapData;
extern s16 g_NextMapId;
extern s16 g_NextMapRotationY;
extern s16 g_NextMapFlags;
extern s32 g_WorldMapExitFlag;
extern void WorldMapSetSpriteSetParent(int, int);
extern void HeapFree(void *pMem);
extern void SoundStopAllElements(void);
extern void SoundRemoveSedsEntry(void *p);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeTileCells(void);
extern void WorldMapFreeSlotPool(void);
extern void WorldMapWrapPosition(void *p);
extern s32 WorldMapGetWaveHeight(s32, s32);
extern void WorldMapDeactivateSpriteGroup(s32);
extern void WorldMapInitSpriteGroupSprites(s32, void *, s32);
extern void WorldMapStartSlot(s32, s32);
extern void WorldMapInterpolateQuadraticVector(s32, s16 *, s16 *, s16 *, s32 *);
extern void WorldMapExtractRotationFromMatrix(MATRIX *, SVECTOR *);
extern void SoundPlaySoundEffectOnFreePair(s32);
extern void SoundSendCommandConstant(s32);
extern s16 g_WorldMapSpriteGroup9Rotation[];
extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern s32 g_WorldMapMode4EntryTriggered;
extern void (*g_WorldMapMoveCloudsCallback)(void);
extern void WorldMapInitGfxEnv(void);
extern void WorldMapDrawFadeFrames(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
extern s32 ArchiveDataSync(void);
extern void WorldMapDecompressMapData(void);
extern void WorldMapAllocSlotPool(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern s32 ArchiveCdDataSync(s32 arg0);
extern void WorldMapLoadSedsBank(void);
extern void WorldMapInitSpriteSets(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void SoundAddSedsEntry(void *pSeds);
extern s32 ArchiveSetIndex(s32 arg0, s32 arg1);
extern void WorldMapSetGridPosition(void *pPos);
extern s32 WorldMapGetQueuedLoadCount(void);
extern void WorldMapUpdateLoadQueue(void);
extern s32 Vsync(s32 arg0);
extern void WorldMapAddSlot(void *p0, void *p1);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapModeInitFadeRect(void);
extern void WorldMapUpdateScreenFade(void);
extern int WorldMapStartGroupModeSequence(int idx);
extern int WorldMapSnapCameraToPlayer(int idx);
extern int WorldMapInitGroup4Actor(int idx);
extern int WorldMapUpdateGroup4Actor(int idx);
extern int WorldMapInitGroup5Actor(int idx);
extern int WorldMapUpdateGroup5Actor(int idx);
extern int WorldMapInitGroup9Actor(int idx);
extern int WorldMapUpdateGroup9Actor(int idx);
extern int WorldMapInitGroup10Actor(int idx);
extern int WorldMapUpdateGroup10Actor(int idx);
extern void WorldMapInitGroup12Actor(void);
extern void WorldMapUpdateGroup12Actor(void);
extern void WorldMapInitGroup13Actor(void);
extern void WorldMapUpdateGroup13Actor(void);
extern void WorldMapInitGroup16Actor(void);
extern void WorldMapUpdateGroup16Actor(void);
extern void WorldMapEnterNop(void);
extern void WorldMapUpdateFrameWithoutGridSprites(void);
extern int WorldMapSetupPrimTemplates(void *pBlock, s32 arg, s32 arg2);

s32 WorldMapUpdateActorState(s32 idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;

    switch (pPlayer->state) {
    case 0:
        break;
    case 1:
        if ((s16)--pPlayer->stateTimer < 0) {
            pPlayer->state = g_WorldMapSlotStateIds[pPlayer->work.sequence.index];
            pPlayer->stateTimer = g_WorldMapSlotStateFrames[pPlayer->work.sequence.index];
            pPlayer->work.sequence.index++;
        }
        break;
    case 2:
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP17, NULL, 0);
        pPlayer->state = 1;
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 1);
        break;
    case 3:
        WorldMapStartSlot(2, 2);
        pPlayer->state = 1;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP15, NULL, 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP16, NULL, 0);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 4);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 5);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 6);
        break;
    case 4:
        WorldMapStartSlot(2, 3);
        WorldMapStartSlot(3, 1);
        pPlayer->state = 1;
        break;
    case 5:
        WorldMapStartSlot(2, 6);
        WorldMapStartSlot(4, 1);
        WorldMapStartSlot(5, 1);
        pPlayer->state = 1;
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 7);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 8);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 9);
        break;
    case 6:
        WorldMapStartSlot(2, 4);
        pPlayer->state = 1;
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0xA);
        SoundSendCommandConstant((g_MenuSedsFile->sedId << 16) | 0xB);
        SoundSendCommandConstant((g_MenuSedsFile->sedId << 16) | 0xC);
        break;
    case 7:
        WorldMapStartSlot(2, 5);
        pPlayer->state = 1;
        break;
    case 8:
        WorldMapStartSlot(2, 1);
        pPlayer->state = 1;
        break;
    case 9:
        WorldMapStartSlot(6, 1);
        WorldMapStartSlot(2, 7);
        pPlayer->state = 1;
        break;
    case 10:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapFadeStep = 4;
        pPlayer->state = 1;
        break;
    case 11:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
        pPlayer->state = 1;
        break;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapInitShakingCamera(int idx) {
    WorldMapPlayer *pPlayer;

    g_WorldMapScreenCenterY = WORLD_MAP_SCREEN_CENTER_Y;
    g_WorldMapCameraHeight = 0x1C0000;
    g_WorldMapCameraRot->vx = 0x40;
    g_WorldMapCameraRot->vy = 0x480;
    g_WorldMapCameraRot->vz = 0;
    pPlayer = g_WorldMapSlots + idx;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pPlayer->work.shake.amplitude = 0x1000;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
int WorldMapUpdateShakingCamera(s32 idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    u16 *pScratchPos = (u16 *)PSX_SCRATCH;
    s16 *pViewRotationY;
    s32 nOffsetZ;

    switch ((s16)(pPlayer->command - 1)) {
    case 0:
        pPlayer->command = 0;
        pPlayer->state = 1;
        break;
    case 1:
        pPlayer->command = 0;
        pPlayer->state = 2;
        pPlayer->work.shake.amplitude = 0x40000;
        break;
    case 2:
        g_WorldMapCameraHeight = 0x640000;
        pPlayer->command = 0;
        pPlayer->state = 0;
        g_WorldMapCameraRot->vx = -0x1E0;
        g_WorldMapCameraRot->vy = 0x480;
        g_WorldMapCameraRot->vz = 0;
        break;
    case 3:
        pPlayer->command = 0;
        pPlayer->state = 0;
        g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
        g_WorldMapCameraHeight = 0x1E0000;
        g_WorldMapCameraRot->vx = 0x40;
        g_WorldMapCameraRot->vy = 0x418;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapRotationMatrixValid = 0;
        break;
    case 4:
        pPlayer->command = 0;
        pPlayer->state = 3;
        break;
    case 5:
        pPlayer->command = 0;
        pPlayer->state = 4;
        pPlayer->work.shake.baseX = g_WorldMapPlayerPosition.vx + 0xC7C00;
        g_WorldMapRotationMatrixValid = 1;
        pPlayer->work.shake.baseZ = g_WorldMapPlayerPosition.vz + 0x3EC400;
        break;
    case 6:
        pPlayer->command = 0;
        pPlayer->state = 5;
        break;
    }
    switch (pPlayer->state) {
    case 0:
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      g_WorldMapCameraRot);
        break;
    case 1:
        pPlayer->work.shake.amplitude += 0x200;
        if (pPlayer->work.shake.amplitude > 0x8000) {
            pPlayer->work.shake.amplitude = 0x8000;
            pPlayer->state = 0;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      g_WorldMapCameraRot);
        break;
    case 2:
        pPlayer->work.shake.amplitude -= 0x200;
        if (pPlayer->work.shake.amplitude < 0x8000) {
            pPlayer->work.shake.amplitude = 0x8000;
            pPlayer->state = 0;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      g_WorldMapCameraRot);
        break;
    case 3:
        pPlayer->work.shake.amplitude -= 0x100;
        if (pPlayer->work.shake.amplitude < 0x1000) {
            pPlayer->work.shake.amplitude = 0x1000;
            pPlayer->state = 0;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      g_WorldMapCameraRot);
        break;
    case 4:
        g_WorldMapCameraTarget.vz += 0x3A000;
        if (g_WorldMapCameraTarget.vz > 0x77FFFFF) {
            pPlayer->state = 0;
        }
        g_WorldMapPathFrame.eye.vx = (pPlayer->work.shake.baseX - g_WorldMapCameraTarget.vx) >> 12;
        nOffsetZ = pPlayer->work.shake.baseZ;
        g_WorldMapPathFrame.at.vz = 0;
        g_WorldMapPathFrame.at.vx = 0;
        g_WorldMapPathFrame.at.vy = g_WorldMapCameraTarget.vy >> 12;
        g_WorldMapPathFrame.eye.vy = (g_WorldMapCameraTarget.vy >> 12) - 0x40;
        g_WorldMapPathFrame.eye.vz = (g_WorldMapCameraTarget.vz - nOffsetZ) >> 12;
        WorldMapBuildViewMatrix((s32 *)&g_WorldMapPathFrame);
        WorldMapExtractRotationFromMatrix(&g_WorldMapViewMatrix, (SVECTOR *)g_WorldMapCameraRot);
        break;
    case 5:
        pViewRotationY = &g_WorldMapCameraRot->vy;
        *pViewRotationY += 4;
        if (*pViewRotationY > 0x600) {
            pPlayer->state = 0;
        }
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      g_WorldMapCameraRot);
        break;
    }
    pScratchPos[0x50] = rand() % (pPlayer->work.shake.amplitude >> 12) - (pPlayer->work.shake.amplitude >> 13);
    pScratchPos[0x51] = rand() % (pPlayer->work.shake.amplitude >> 12) - (pPlayer->work.shake.amplitude >> 13);
    g_WorldMapPathFrame.eye.vx += pScratchPos[0x50];
    g_WorldMapPathFrame.at.vx += pScratchPos[0x50];
    g_WorldMapPathFrame.eye.vy += pScratchPos[0x51];
    g_WorldMapPathFrame.at.vy += pScratchPos[0x51];
    return 1;
}






int WorldMapSetupGroup4And5ScaledPrims(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pBlock = &g_WorldMapGroups[4];
    WorldMapSceneLayer *pLayer = &g_WorldMapGroups[4];
    u32 *pScratch = (u32 *)PSX_SCRATCH;
    s32 scale;
    s32 i;

    for (i = 0; i < WORLD_MAP_GROUP_LAYER_COUNT; i++) {
        WorldMapSetupPrimTemplates(pBlock, (s32)pLayer->pPrims,
                                   ((WorldMapPrimHeader *)pLayer->pPrimHeader)->primCount);
        pLayer++;
        pBlock++;
    }
    pPlayer->work.groupScale.secondScale = 0;
    pPlayer->work.groupScale.scale = 0;
    *(MATRIX *)&pScratch[0x3C] = g_WorldMapIdentityMatrix;
    scale = pPlayer->work.groupScale.scale;
    pScratch[1] = 0x1000;
    pScratch[2] = scale;
    pScratch[0] = scale;
    ScaleMatrix((MATRIX *)&pScratch[0x3C], (VECTOR *)pScratch);
    pBlock->mat = *(MATRIX *)&pScratch[0x3C];
    pBlock[1].mat = *(MATRIX *)&pScratch[0x3C];
    pBlock[1].hidden = 1;
    pBlock->hidden = 1;
    return WORLD_MAP_SLOT_STATE_IDLE;
}

int WorldMapUpdateGroup4And5Scale(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pLayer = g_WorldMapGroups;
    u32 *pScratch = (u32 *)PSX_SCRATCH;
    // second layer's scale; retail keeps this field's address in a register,
    // which is what makes the player pointer land in $a2
    s32 *pScale2 = &pPlayer->work.groupScale.secondScale;
    s32 px;
    s32 x;
    s32 z;
    s32 w;

    if (pPlayer->command != 0) {
        pPlayer->command = 0;
        pLayer[5].hidden = 0;
        pLayer[4].hidden = 0;
    }
    px = g_WorldMapPlayerPosition.vx >> 12;
    pLayer[5].pos.y = -0x40;
    pLayer[4].pos.y = -0x40;
    pLayer[5].pos.x = px;
    pLayer[4].pos.x = px;
    z = g_WorldMapPlayerPosition.vz >> 12;
    pLayer[5].pos.z = z;
    pLayer[4].pos.z = z;
    pPlayer->work.groupScale.scale += 0x180;
    if (pPlayer->work.groupScale.scale > 0x800) {
        *pScale2 += 0x180;
    }
    if (pPlayer->work.groupScale.scale > WORLD_MAP_SCALE_MAX) {
        pPlayer->work.groupScale.scale = WORLD_MAP_SCALE_MAX;
    }
    if (*pScale2 > WORLD_MAP_SCALE_MAX) {
        *pScale2 = WORLD_MAP_SCALE_MAX;
    }
    *(MATRIX *)&pScratch[0x3C] = g_WorldMapIdentityMatrix;
    *(MATRIX *)&pScratch[0x44] = *(MATRIX *)&pScratch[0x3C];
    w = pPlayer->work.groupScale.scale;
    pScratch[2] = w;
    pScratch[0] = w;
    x = *pScale2;
    pScratch[5] = 0x1000;
    pScratch[1] = 0x1000;
    pScratch[6] = x;
    pScratch[4] = x;
    ScaleMatrix((MATRIX *)&pScratch[0x3C], (VECTOR *)pScratch);
    ScaleMatrix((MATRIX *)&pScratch[0x44], (VECTOR *)&pScratch[4]);
    pLayer[4].mat = *(MATRIX *)&pScratch[0x3C];
    pLayer[5].mat = *(MATRIX *)&pScratch[0x44];
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
int WorldMapSetupGroup6And7ScaledPrims(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pBlock = &g_WorldMapGroups[6];
    WorldMapSceneLayer *pLayer = &g_WorldMapGroups[6];
    u32 *pScratch = (u32 *)PSX_SCRATCH;
    s32 scale;
    s32 i;

    for (i = 0; i < WORLD_MAP_GROUP_LAYER_COUNT; i++) {
        WorldMapSetupPrimTemplates(pBlock, (s32)pLayer->pPrims,
                                   ((WorldMapPrimHeader *)pLayer->pPrimHeader)->primCount);
        pLayer++;
        pBlock++;
    }
    pPlayer->work.groupScale.secondScale = 0;
    pPlayer->work.groupScale.scale = 0;
    *(MATRIX *)&pScratch[0x3C] = g_WorldMapIdentityMatrix;
    scale = pPlayer->work.groupScale.scale;
    pScratch[1] = 0x1000;
    pScratch[2] = scale;
    pScratch[0] = scale;
    ScaleMatrix((MATRIX *)&pScratch[0x3C], (VECTOR *)pScratch);
    pBlock->mat = *(MATRIX *)&pScratch[0x3C];
    pBlock[1].mat = *(MATRIX *)&pScratch[0x3C];
    pBlock[1].hidden = 1;
    pBlock->hidden = 1;
    return WORLD_MAP_SLOT_STATE_IDLE;
}

int WorldMapUpdateGroup6And7Scale(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pLayer = g_WorldMapGroups;
    u32 *pScratch = (u32 *)PSX_SCRATCH;
    // second layer's scale; retail keeps this field's address in a register,
    // which is what makes the player pointer land in $a2
    s32 *pScale2 = &pPlayer->work.groupScale.secondScale;
    s32 px;
    s32 x;
    s32 z;
    s32 w;

    if (pPlayer->command != 0) {
        pPlayer->command = 0;
        pLayer[7].hidden = 0;
        pLayer[6].hidden = 0;
    }
    px = g_WorldMapPlayerPosition.vx >> 12;
    pLayer[7].pos.y = -0x40;
    pLayer[6].pos.y = -0x40;
    pLayer[7].pos.x = px;
    pLayer[6].pos.x = px;
    z = g_WorldMapPlayerPosition.vz >> 12;
    pLayer[7].pos.z = z;
    pLayer[6].pos.z = z;
    pPlayer->work.groupScale.scale += 0x180;
    if (pPlayer->work.groupScale.scale > 0x800) {
        *pScale2 += 0x180;
    }
    if (pPlayer->work.groupScale.scale > WORLD_MAP_SCALE_MAX) {
        pPlayer->work.groupScale.scale = WORLD_MAP_SCALE_MAX;
    }
    if (*pScale2 > WORLD_MAP_SCALE_MAX) {
        *pScale2 = WORLD_MAP_SCALE_MAX;
    }
    *(MATRIX *)&pScratch[0x3C] = g_WorldMapIdentityMatrix;
    *(MATRIX *)&pScratch[0x44] = *(MATRIX *)&pScratch[0x3C];
    w = pPlayer->work.groupScale.scale;
    pScratch[2] = w;
    pScratch[0] = w;
    x = *pScale2;
    pScratch[5] = 0x1000;
    pScratch[1] = 0x1000;
    pScratch[6] = x;
    pScratch[4] = x;
    ScaleMatrix((MATRIX *)&pScratch[0x3C], (VECTOR *)pScratch);
    ScaleMatrix((MATRIX *)&pScratch[0x44], (VECTOR *)&pScratch[4]);
    pLayer[6].mat = *(MATRIX *)&pScratch[0x3C];
    pLayer[7].mat = *(MATRIX *)&pScratch[0x44];
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapInitSpriteGroup9Timed(void) {
    return WORLD_MAP_SLOT_STATE_IDLE;
}

int WorldMapActivateSpriteGroup9Timed(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    s16 timer;
    int nResult = WORLD_MAP_SLOT_STATE_UPDATE;

    if (pPlayer->command == 1) {
        pPlayer->command = 0;
        pPlayer->stateTimer = WORLD_MAP_SPRITE_GROUP9_TIMER;
        pPlayer->x = g_WorldMapPlayerPosition.vx;
        pPlayer->y = g_WorldMapPlayerPosition.vy;
        pPlayer->z = g_WorldMapPlayerPosition.vz;
    }
    timer = pPlayer->stateTimer;
    timer--;
    pPlayer->stateTimer = timer;
    if (timer > 0) {
        pPlayer->x += -0x95D0;
        pPlayer->z += 0x2F130;
        WORLD_MAP_TILE_POS->vx = pPlayer->x >> 12;
        WORLD_MAP_TILE_POS->vy = pPlayer->y >> 12;
        WORLD_MAP_TILE_POS->vz = pPlayer->z >> 12;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP9, WORLD_MAP_TILE_POS,
                      (s32)g_WorldMapSpriteGroup9Rotation);
    } else {
        pPlayer->stateTimer = WORLD_MAP_SPRITE_GROUP9_TIMER;
        *(VECTOR *)&pPlayer->x = g_WorldMapPlayerPosition;
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP9);
        nResult = WORLD_MAP_SLOT_STATE_IDLE;
    }
    return nResult;
}

int WorldMapInitGroup0Actor(int idx) {
    WorldMapSceneLayer *pLayer;
    WorldMapPlayer *pPlayer;

    WorldMapSetSpriteSetParent(0, 1);
    WorldMapSetSpriteSetParent(0, 2);
    WorldMapSetSpriteSetParent(0, 3);
    pLayer = g_WorldMapGroups;
    pPlayer = g_WorldMapSlots + idx;
    pPlayer->work.pathActor.position = 0;
    pPlayer->work.pathActor.roll = 0x100;
    pPlayer->work.pathActor.speed = WORLD_MAP_GROUP0_PATH_SPEED_MAX;
    pLayer->rot.vx = 0;
    pLayer->rot.vy = 0;
    pLayer->rot.vz = 0;
    RotMatrixYXZ(&pLayer->rot, &pLayer->mat);
    return WORLD_MAP_SLOT_STATE_IDLE;
}

s32 WorldMapUpdateGroup0Actor(s32 idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots + idx;
    WorldMapSceneLayer *pLayer;
    WorldMapTrackPoint *pPoint;
    u32 *pScratch = (u32 *)0x1F800000;
    VECTOR *pVec0;
    VECTOR *pVec1;
    VECTOR *pVec2;
    VECTOR *pVec3;
    SVECTOR *pRot;
    SVECTOR *pOutRot;
    MATRIX *pMat;
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;

    switch (pPlayer->work.pathActor.position >> 12) {
    case 0:
    case 1:
        pPlayer->work.pathActor.position += pPlayer->work.pathActor.speed;
        pPlayer->work.pathActor.roll += 4;
        break;
    case 2:
    case 3:
    case 4:
        pPlayer->work.pathActor.position += pPlayer->work.pathActor.speed;
        pPlayer->work.pathActor.speed -= 8;
        if (pPlayer->work.pathActor.speed < WORLD_MAP_GROUP0_PATH_SPEED_MIN) {
            pPlayer->work.pathActor.speed = WORLD_MAP_GROUP0_PATH_SPEED_MIN;
        }
        pPlayer->work.pathActor.roll += 4;
        break;
    case 5:
    case 6:
    case 7:
        pPlayer->work.pathActor.position += pPlayer->work.pathActor.speed;
        pPlayer->work.pathActor.speed += 8;
        if (pPlayer->work.pathActor.speed > WORLD_MAP_GROUP0_PATH_SPEED_MAX) {
            pPlayer->work.pathActor.speed = WORLD_MAP_GROUP0_PATH_SPEED_MAX;
        }
        pPlayer->work.pathActor.roll -= 0x10;
        break;
    case 8:
        result = WORLD_MAP_SLOT_STATE_IDLE;
        break;
    }
    pPoint = &g_WorldMapGroup0PathPoints[pPlayer->work.pathActor.position >> 12];
    if (pPoint[2].endMarker != -1) {
        WorldMapInterpolateQuadraticVector(pPlayer->work.pathActor.position & 0xFFF, (s16 *)pPoint,
                                           (s16 *)&pPoint[1], (s16 *)&pPoint[2],
                                           (s32 *)pScratch);
    }
    pVec1 = (VECTOR *)&pScratch[4];
    pPoint = &g_WorldMapGroup0PathPoints[(pPlayer->work.pathActor.position + 0x80) >> 12];
    WorldMapInterpolateQuadraticVector((pPlayer->work.pathActor.position + 0x80) & 0xFFF, (s16 *)pPoint,
                                       (s16 *)&pPoint[1], (s16 *)&pPoint[2], (s32 *)pVec1);
    pLayer = g_WorldMapGroups;
    pLayer->pos.x = (s16)(((s32 *)pScratch)[0] >> 16);
    pLayer->pos.y = ((s32 *)pScratch)[1] >> 16;
    pLayer->pos.z = ((s32 *)pScratch)[2] >> 16;
    pVec0 = (VECTOR *)pScratch;
    pVec1->vx = (pVec1->vx - pVec0->vx) >> 12;
    pVec1->vy = (pVec1->vy - pVec0->vy) >> 12;
    pVec1->vz = -((pVec1->vz - pVec0->vz) >> 12);
    VectorNormal(pVec1, pVec0);
    pRot = (SVECTOR *)&pScratch[0x28];
    pRot->vx = 0;
    pRot->vy = ratan2(pVec0->vx, pVec0->vz) & 0xFFF;
    pRot->vz = pPlayer->work.pathActor.roll;
    pMat = (MATRIX *)&pScratch[0x3C];
    RotMatrixYXZ(pRot, pMat);
    pRot->vx = 0;
    pRot->vy = -0x1000;
    pRot->vz = 0;
    ApplyMatrix(pMat, pRot, pVec1);
    pVec3 = (VECTOR *)&pScratch[0xC];
    OuterProduct12(pVec0, pVec1, pVec3);
    pVec2 = (VECTOR *)&pScratch[8];
    VectorNormal(pVec3, pVec2);
    OuterProduct12(pVec0, pVec2, pVec3);
    VectorNormal(pVec3, pVec1);
    pMat->m[0][0] = pVec2->vx;
    pMat->m[0][1] = pVec2->vy;
    pMat->m[0][2] = pVec2->vz;
    pMat->m[1][0] = pVec1->vx;
    pMat->m[1][1] = pVec1->vy;
    pMat->m[1][2] = pVec1->vz;
    pMat->m[2][0] = pVec0->vx;
    pMat->m[2][1] = pVec0->vy;
    pMat->m[2][2] = pVec0->vz;
    TransposeMatrix(pMat, &pLayer->mat);
    pOutRot = (SVECTOR *)&pScratch[0x2A];
    WorldMapExtractRotationFromMatrix(pMat, pOutRot);
    if (pLayer->pos.y >= -0x7F) {
        pRot->vx = pLayer->pos.x;
        pRot->vy = pLayer->pos.y;
        pRot->vz = pLayer->pos.z;
        pOutRot->vz = -*(u16 *)&pOutRot->vz;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP18, pRot, (s32)pOutRot);
    }
    return result;
}
void WorldMapInitializeModeWithGroupActors(void) {
    RECT rect;
    s32 *pPos = &g_WorldMapPlayerPosition;
    s32 *pScratch; // shared: one register for the position store and the group-13 handler

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP,
                           WORLD_MAP_TPAGE_ABR_HALF_FRONT);
    while (ArchiveDataSync() >= 3) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
    g_WorldMapFadeStep = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapMoveCloudsCallback = WorldMapMoveClouds;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    WorldMapLoadSedsBank();
    pScratch = pPos;
    *pScratch = 0xD00000;
    g_WorldMapPlayerPosition.vy = 0xFFF60000;
    g_WorldMapPlayerPosition.vz = 0x400000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapInitBackdropPrims();
    WorldMapAllocCloudBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupSkyPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_MenuSedsFile);
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pPos);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot((void *)WorldMapModeInitFadeRect, (void *)WorldMapUpdateScreenFade);
    WorldMapAddSlot((void *)WorldMapStartGroupModeSequence, (void *)WorldMapUpdateGroupModeSequence);
    WorldMapAddSlot((void *)WorldMapSnapCameraToPlayer, (void *)WorldMapUpdatePathCamera);
    WorldMapAddSlot((void *)WorldMapInitGroup4Actor, (void *)WorldMapUpdateGroup4Actor);
    WorldMapAddSlot((void *)WorldMapInitGroup5Actor, (void *)WorldMapUpdateGroup5Actor);
    WorldMapAddSlot((void *)WorldMapInitGroup9Actor, (void *)WorldMapUpdateGroup9Actor);
    WorldMapAddSlot((void *)WorldMapInitGroup10Actor, (void *)WorldMapUpdateGroup10Actor);
    WorldMapAddSlot((void *)WorldMapInitGroup12Actor, (void *)WorldMapUpdateGroup12Actor);
    pScratch = (void *)WorldMapUpdateGroup13Actor;
    WorldMapAddSlot((void *)WorldMapInitGroup13Actor, pScratch);
    WorldMapAddSlot((void *)WorldMapInitGroup16Actor, (void *)WorldMapUpdateGroup16Actor);
    WorldMapAddSlot((void *)WorldMapEnterNop, (void *)WorldMapUpdateFrameWithoutGridSprites);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocCloudPrimBuffers();
    WorldMapInitEncounterTimers();
}

void WorldMapExitToMap111(void) {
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
    v = g_WorldMapCameraRot->vy;
    g_NextMapId = 0x111;
    g_NextMapFlags = 2;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
}

int WorldMapStartGroupModeSequence(int idx) {
    WorldMapPlayer *pPlayer = g_WorldMapSlots;
    s32 *pCount;

    pPlayer += idx;
    pCount = &pPlayer->work.sequence.index;
    *pCount = 0;
    pPlayer->state = g_WorldMapGroupModeStateIds[0];
    pPlayer->stateTimer = g_WorldMapGroupModeStateFrames[*pCount];
    *pCount = *pCount + 1;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

