#include "common.h"
#include "psyq/libgpu.h"
#include "psyq/libgte.h"
#include "system/memory.h"
#include "psyq/memory.h"

// g_SoundControlFlags bit: an SPU transfer command is in flight (owned by
// include/system/sound.h, which this unit does not include)
#define SOUND_CTL_FLAG_TRANSFER_BUSY (1 << 4)

// the SPU's maximum volume, which SoundPlayAudioManager takes as its volume
#define SPU_VOL_MAX 0x7F

// frames SoundSetAudioManagerVolumeWithFade takes to reach silence
#define WORLD_MAP_SOUND_FADE_OUT_FRAMES 240

// the slot actor's fixed facing angle, as the cosine/sine pair its rotation
// matrix (WorldMapUpdateSlotActor) is built from, in 1.12 fixed point
#define WORLD_MAP_SLOT_FACING_COS 0xDA6
#define WORLD_MAP_SLOT_FACING_SIN 0x85A

// how far from the player along its facing direction the slot actor is spawned:
// WorldMapInitGroup1Actor sets x and z to the player position minus each facing component
// times this
#define WORLD_MAP_SLOT_SPAWN_OFFSET 13952

// the slot's group turns by this much every frame, in 1.12 fixed point
// (a sixteenth of a turn, re-wrapped with WORLD_MAP_ANGLE_MASK in
// WorldMapUpdateSlotActor)
#define WORLD_MAP_SLOT_ANGLE_STEP 256

// an angle is a 4096-step turn counter; sums of angles are wrapped back into it.
// Owned by include/main/game.h (identical value); this unit does not include it.
#define WORLD_MAP_ANGLE_MASK 0xFFF

// the pitch (the first word of the camera rotation) a scrolling camera actor stops
// raising its view rotation at (WorldMapScrollCameraActor, in every arm that ramps it)
#define WORLD_MAP_CAMERA_ROT_MAX 0x80

// a slot's type is its actor index minus the group actors ahead of it in the
// slot table (WorldMapInitSlotActor, and the group the slot drives)
#define WORLD_MAP_SLOT_ACTOR_INDEX_BASE 4

// frames a slot holds its scale after it is reset to full before state 1 starts
// shrinking it (WorldMapInitSlotActor and the slot's command-2 handler)
#define WORLD_MAP_SLOT_SCALE_HOLD_FRAMES 60

// how much that shrinking takes off the scale every frame once the hold expires
// (WorldMapUpdateSlotActor)
#define WORLD_MAP_SLOT_SCALE_SHRINK_STEP 0x80

// a fading slot's two group scale factors grow by this much every frame, up to
// WORLD_MAP_SLOT_SCALE_MAX (WorldMapUpdateGroup9And10Actor and its sibling WorldMapUpdateFadeGroups)
#define WORLD_MAP_SLOT_SCALE_STEP 0x180
#define WORLD_MAP_SLOT_SCALE_MAX 0x7FFF

// the color a fading slot draws its prims with walks down by this much each frame
// until it reaches 0 and the slot deactivates (WorldMapUpdateGroup9And10Actor)
#define WORLD_MAP_SLOT_FADE_COLOR_STEP 3

// the fade the mode initialisers play before the map is drawn: this many frames of
// WorldMapDrawFadeFrames, lifting the shade by WORLD_MAP_INIT_FADE_COLOR_STEP each frame
#define WORLD_MAP_INIT_FADE_FRAMES 64
#define WORLD_MAP_INIT_FADE_COLOR_STEP 4

// the map display buffer copied into VRAM when a mode initialises, and the
// VRAM position it is copied to
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the VRAM page and palette row WorldMapBuildPolyFT4Templates points the prims
// it builds at
#define WORLD_MAP_TILE_TPAGE_X 0x300
#define WORLD_MAP_TILE_TPAGE_Y 0x100
#define WORLD_MAP_TILE_CLUT_Y 0x1FF

// the shade those templates are drawn with: a dim blue
#define WORLD_MAP_TILE_SHADE_RED 0x3C
#define WORLD_MAP_TILE_SHADE_GREEN 0x3C
#define WORLD_MAP_TILE_SHADE_BLUE 0xC0

// the sprite groups the group actors of a fading slot draw and deactivate
// (WorldMapInitSpriteGroupSprites takes a group index, as in misc3.c's
// WORLD_MAP_SPRITE_GROUP names)
#define WORLD_MAP_SPRITE_GROUP24 24
#define WORLD_MAP_SPRITE_GROUP25 25
#define WORLD_MAP_SPRITE_GROUP29 29
#define WORLD_MAP_SPRITE_GROUP35 35
#define WORLD_MAP_SPRITE_GROUP36 36

// the archive directory this overlay's files are read through
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// ArchiveDataSync reports the reads still queued (libarchive.c); both mode initialisers spin
// while at least this many are pending (same define as misc3.c)
#define WORLD_MAP_ARCHIVE_PENDING_BUSY 3

// the ambient rate the fade and the mode initialisers draw the map with, from libgpu's abr
// table: abr 2 halves the front colour. It reaches the tpage twice, as the fade's own abr and
// as the value left in g_WorldMapTpageAbr (same define as misc4.c).
#define WORLD_MAP_TPAGE_ABR_HALF_FRONT 2

// the other two ambient rates of that table: 1 draws the front whole, which
// WorldMapUpdateSlotStateMachine leaves in g_WorldMapTpageAbr for its fade transitions, and
// 3 subtracts it, which the group templates WorldMapInitGroup1Actor and WorldMapInitSlotActor
// are built with (misc3.c names the first two of the three)
#define WORLD_MAP_TPAGE_ABR_FULL 1
#define WORLD_MAP_TPAGE_ABR_SUBTRACTIVE 3

// the level g_WorldMapFadeLevel sits at, the level each slot handler starts its mode at
// (same define as misc4.c)
#define WORLD_MAP_FADE_LEVEL_BASE 0x78

// the states a slot handler hands back as its slot's next state: WorldMapUpdateSlots
// (misc15.c) stores the return value and calls the update handler every frame while it is 1,
// while 3 does nothing further, which is what a handler that is done returns (same defines as
// misc4.c)
#define WORLD_MAP_SLOT_STATE_UPDATE 1
#define WORLD_MAP_SLOT_STATE_IDLE 3

// the prim buffer's header; the halfword at +0x4 is the number of prims that
// follow it in the group's pPrims block
typedef struct {
    /* 0x0 */ undefined32 unk00;
    /* 0x4 */ u16 count;
} WorldMapPrimHeader; // Size: 0x8

// the scratchpad's work-vector area: a world position is written here and the
// sprite draw call reads it back
typedef struct {
    /* 0x00 */ u8 unk00[0xA0];
    /* 0xA0 */ SVECTOR position;
} WorldMapScratchpad; // Size: 0xA8

// the two GTE scale vectors the group actors of a fading slot are scaled by, in
// the scratchpad. The address is a literal on purpose: naming a symbol here makes
// gcc materialise %hi/%lo through a saved register where the original stores
// through a bare lui $at.
typedef struct {
    /* 0x00 */ VECTOR first;
    /* 0x10 */ VECTOR second;
} WorldMapScaleVectors; // Size: 0x20

#define WORLD_MAP_SCALE_VECTORS ((WorldMapScaleVectors *)0x1F800000)

typedef struct {
    /* 0x00 */ undefined32 unk00;
    /* 0x04 */ s16 command;
    /* 0x06 */ u16 unk06;
    /* 0x08 */ undefined32 unk08[6]; // 0x08..0x1F
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 stateTimer;
    /* 0x24 */ undefined32 unk24;
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ undefined32 unk34;
    /* 0x38 */ s32 dirX;
    /* 0x3C */ s32 dirY;
    /* 0x40 */ s32 dirZ;
    /* 0x44 */ undefined32 unk44;
    /* 0x48 */ undefined32 unk48;
    /* 0x4C */ undefined32 unk4C;
    /* 0x50 */ int stateIndex; // into the per-state tables; other map modes reuse these four words
    /* 0x54 */ u16 *pStateIds;
    /* 0x58 */ u16 *pStateFrames;
    /* 0x5C */ s32 scale;
    /* 0x60 */ s32 unk60[7]; // 0x60..0x7B
    /* 0x7C */ s32 unk7C;
} WorldMapActor; // Size: 0x80

typedef struct {
    /* 0x00 */ s16 hidden; // nonzero: the group draw pass skips this group
    /* 0x02 */ s16 unk02;
    /* 0x04 */ undefined16 unk04[2]; // 0x04..0x07
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ s32 z;
    /* 0x14 */ undefined32 unk14;
    /* 0x18 */ SVECTOR rot;
    /* 0x20 */ MATRIX mat;
    /* 0x40 */ WorldMapPrimHeader *pPrimHeader;
    /* 0x44 */ undefined32 unk44;
    /* 0x48 */ void *pPrims[2]; // prim lists, [0] source and [1] destination; g_WorldMapPrimPacketIndex picks one
    /* 0x50 */ undefined32 unk50;
} WorldMapGroup; // Size: 0x54

typedef struct {
    /* 0x000 */ WorldMapGroup groups[17]; // 0x000..0x593
} WorldMapRoot;

typedef struct {
    /* 0x0 */ u16 *pStateIds;
    /* 0x4 */ u16 *pStateFrames;
} WorldMapPath; // Size: 0x8

extern WorldMapActor *g_WorldMapSlots;
extern WorldMapRoot *g_WorldMapGroups;
extern VECTOR g_WorldMapPlayerPosition;
// the camera's x/y/z triples
extern VECTOR g_WorldMapCameraTarget;
extern SVECTOR g_WorldMapCameraRot;
extern VECTOR g_WorldMapScroll __asm__("g_WorldMapScrollX");
extern VECTOR g_WorldMapScrollTarget __asm__("g_WorldMapScrollTargetX");
extern u16 g_WorldMapScriptStateIds[];
extern u16 g_WorldMapScriptStateFrames[];
extern u16 g_WorldMapSlotScales[];
extern u16 g_WorldMapGroupInitialScale[];
extern WorldMapPath g_WorldMapActorScripts[];
extern u8 D_8009A660[];
extern u32 g_WorldMapFadeLevel;
extern u32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapAreaIndex;

extern void WorldMapSetupPrimTemplates(void *, void *, int);
extern void WorldMapSetSpriteSetParent(int, int);
extern void WorldMapInitSpriteGroupSprites(int, void *, void *);
extern void WorldMapWrapPosition(VECTOR *);
extern int func_80093A5C(int, int);
extern void SoundSetAudioManagerVolumeWithFade(void *, int, int);
extern void SoundStopAllElements(void);
extern void SoundRemoveSedsEntry(void *);
extern void WorldMapFreeSpriteSets(void);
extern void WorldMapFreeSpritePrimBuffers(void);
extern void WorldMapFreeTileVertexBuffers(void);
extern void WorldMapFreeSemiTransPrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeGridImages(void);
extern void WorldMapFreeSlotPool(void);
// the sound-effect bank header, read for the sed id this overlay's effects are
// played from. The field is the one SoundFile declares at 0x14; this unit does
// not include include/system/sound.h (its g_SoundControlFlags is wider than the
// one this overlay reads), so the two words it needs are declared here.
typedef struct {
    /* 0x00 */ u8 unk0[0x14];
    /* 0x14 */ u16 sedId;
} SoundSedsBank; // Size: unknown, only +0x14 is read

extern SoundSedsBank *g_MenuSedsFile;
extern u8 *g_WorldMapWorkBuffer1;
extern u8 *g_WorldMapWorkBuffer2;
extern u8 *g_WorldMapTilePrimBuffer;
extern u8 *g_WorldMapTilePrimBufferCopy;
extern u8 *g_WorldMapDecompressedMapData;
extern s16 g_WorldMapViewRotationY[];
extern u16 g_NextMapId;
extern u16 g_NextMapRotationY;
extern u16 g_NextMapFlags;
extern u32 g_WorldMapExitFlag;
extern u16 g_WorldMapAreaExitModes[];
// the three effects an area plays together as one sound, i.e. the low half of
// the id SoundPlaySoundEffectOnFreePair takes, one triple per map area
typedef struct {
    /* 0x0 */ u16 unk0;
    /* 0x2 */ u16 unk2;
    /* 0x4 */ u16 unk4;
} WorldMapAreaSfxIds; // Size: 0x6

extern WorldMapAreaSfxIds g_WorldMapAreaSfxIds[];
extern void WorldMapInitGfxEnv(void);
extern void WorldMapDeactivateSpriteGroup(s32);
extern void WorldMapDrawFadeFrames(int, int, int, int);
extern int ArchiveDataSync(void);
extern void WorldMapDecompressMapData(void);
extern void WorldMapAllocSlotPool(void);
extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapLoopActive;
extern s32 g_WorldMapAreaMode;
extern s32 g_WorldMapMode4EntryTriggered;
extern void WorldMapWrapTileVertexPositions(void);
extern void (*g_WorldMapWrapPositionsCallback)(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern int ArchiveCdDataSync(int);
extern void SoundFreeLoadedWdsAndAudioManager(void);
extern s16 g_WorldMapSpawnPositions[];
extern s16 D_8009A5B6[];
extern s16 D_8009A5B8[];
extern s16 g_WorldMapAreaSpawnPositions[];
extern s16 D_8009A678[];
extern s32 g_WorldMapPrimPacketIndex;
extern void WorldMapSetPrimColors(u8 *, s32, s32, s32, s32);
extern void WorldMapBuildPolyFT4Templates(WorldMapGroup *, u8 *, int, int);
extern void WorldMapInitSpriteSets(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void WorldMapQueueFileLoads(void);
extern void func_800736DC(void);
extern void WorldMapAllocTileVertexBuffers(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapSetupMapPrims(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void *g_GameCurLoadedWDS;
extern void *SoundLoadWdsFile(void *, void *);
extern void *g_WorldMapWdsFileBuffer;
extern void WorldMapSetGridPosition(s32 *);
extern void WorldMapUpdateLoadQueue(void);
extern int Vsync(int);
extern int WorldMapGetQueuedLoadCount(void);
extern u16 g_SoundControlFlags;
extern void SoundAddSedsEntry(void *);
extern int ArchiveDecodeAlignedSize(u32);
extern s32 g_WorldMapSoundBankFileIndex;
extern u8 g_SoundBankLoadBuffer[];
extern void *g_WorldMapSoundBankBuffer;
extern void *SoundCreateAudioManagerOnHeap(void *);
extern s32 *g_SoundAudioManager;
extern void SoundPlayAudioManager(s32 *, int, int);
extern void WorldMapAddSlot(void *, void *);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocSemiTransPrimBuffers(void);
extern void WorldMapInitRandomTimers(void);
extern void WorldMapModeInitFadeRect(void);
extern void func_800925A0(void);
extern int WorldMapSetActorScriptTables(int);
extern int WorldMapUpdateSlotStateMachine(int);
extern int WorldMapInitScrollCameraAtPlayerPosition(int);
extern int WorldMapScrollCameraActor(int);
extern int WorldMapInitGroup1Actor(int);
extern int func_8007EE34(int);
extern int WorldMapInitSlotActor(int);
extern int WorldMapUpdateSlotActor(int);
extern int func_8007FC8C(int);
extern int WorldMapUpdateGroup9And10Actor(int);
extern void WorldMapEnterNop(void);
extern void WorldMapUpdateFrameWithParticles(void);
extern void WorldMapLoadSedsBank(void);
extern void WorldMapRelocateMapEntryOffsets(void);
extern void WorldMapAllocSpritePrimBuffers(void);
extern void WorldMapInitNop(void);
extern void WorldMapUpdateFrame(void);
extern void WorldMapInitSlotAtScrollPosition(void);
extern void WorldMapInitSpriteGroupsAtSlotPosition(void);
extern void func_80080A28(void);
extern void WorldMapUpdateFadeGroups(void);
extern int WorldMapUpdateSlotActorScriptState(int);
extern void WorldMapStartSlot(s32, s32);
extern void SoundPlaySoundEffectOnFreePair(s32);
extern int WorldMapInitCameraTargetsAtPlayerPosition(int);
extern int WorldMapUpdateCameraSlot(int);
extern int WorldMapInitActorScript(int);
extern u16 g_WorldMapViewRotationZ;
extern u16 g_WorldMapPathFrame;
extern u16 D_8009BD42[];
extern u16 D_8009BD4A;
extern s32 g_WorldMapCameraHeight;
extern int rand(void);
extern void WorldMapBuildPathFrame(void *, void *, s32, void *);

int WorldMapInitGroup12Actor(int index) {
    WorldMapGroup *pGroup;
    SVECTOR *pRot;
    MATRIX *pMatrix;
    WorldMapActor *pActor;

    WorldMapSetSpriteSetParent(0xC, 0xF);
    pGroup = &g_WorldMapGroups->groups[12];
    pRot = &pGroup->rot;
    pMatrix = &pGroup->mat;
    pGroup->hidden = 0;
    pRot->vx = pRot->vy = pRot->vz = 0;
    RotMatrixYXZ(pRot, pMatrix);
    pActor = &g_WorldMapSlots[index];
    pActor->dirZ = -0x4000;
    pActor->x = 0xE80000;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->y = 0;
    pActor->z = 0x280000;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateGroup12Actor(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    WorldMapRoot *pRoot = g_WorldMapGroups;

    if (pActor->command == 1) {
        WorldMapScratchpad *pScratch = PSX_SCRATCH;

        pActor->command = 0;
        pRoot->groups[12].hidden = 1;
        pRoot->groups[15].hidden = 1;
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP24);
        pScratch->position.vx = pActor->x >> 12;
        pScratch->position.vy = pActor->y >> 12;
        pScratch->position.vz = pActor->z >> 12;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP29, &pScratch->position, 0);
        return WORLD_MAP_SLOT_STATE_IDLE;
    }
    {
    WorldMapScratchpad *pScratch = PSX_SCRATCH;

    pActor->z += pActor->dirZ;
    WorldMapWrapPosition((VECTOR *)&pActor->x);
    pActor->y = func_80093A5C(pActor->x, pActor->z) - 0x4000;
    pRoot->groups[12].x = pActor->x >> 12;
    pRoot->groups[12].y = pActor->y >> 12;
    pRoot->groups[12].z = pActor->z >> 12;
    pScratch->position.vx = pActor->x >> 12;
    pScratch->position.vy = pActor->y >> 12;
    pScratch->position.vz = pActor->z >> 12;
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP24, &pScratch->position, 0);
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapInitGroup13Actor(int index) {
    WorldMapGroup *pGroup;
    SVECTOR *pRot;
    MATRIX *pMatrix;
    WorldMapActor *pActor;

    WorldMapSetSpriteSetParent(0xD, 0xE);
    pGroup = &g_WorldMapGroups->groups[13];
    pRot = &pGroup->rot;
    pMatrix = &pGroup->mat;
    pGroup->hidden = 0;
    pRot->vx = pRot->vy = pRot->vz = 0;
    RotMatrixYXZ(pRot, pMatrix);
    pActor = &g_WorldMapSlots[index];
    pActor->dirZ = -0x4000;
    pActor->x = 0xF80000;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->y = 0;
    pActor->z = 0x380000;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateGroup13Actor(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    WorldMapGroup *pGroup = &g_WorldMapGroups->groups[13];
    WorldMapScratchpad *pScratch = PSX_SCRATCH;

    pActor->z += pActor->dirZ;
    WorldMapWrapPosition((VECTOR *)&pActor->x);
    pActor->y = func_80093A5C(pActor->x, pActor->z) - 0x4000;
    pGroup->x = pActor->x >> 12;
    pGroup->y = pActor->y >> 12;
    pGroup->z = pActor->z >> 12;
    pScratch->position.vx = pActor->x >> 12;
    pScratch->position.vy = pActor->y >> 12;
    pScratch->position.vz = pActor->z >> 12;
    WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP25, &pScratch->position, 0);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapInitGroup16Actor(int index) {
    WorldMapGroup *pGroup;
    SVECTOR *pRot;
    MATRIX *pMatrix;
    WorldMapActor *pActor;

    pGroup = &g_WorldMapGroups->groups[16];
    pRot = &pGroup->rot;
    pMatrix = &pGroup->mat;
    pGroup->hidden = 1;
    pRot->vx = pRot->vy = pRot->vz = 0;
    RotMatrixYXZ(pRot, pMatrix);
    pActor = &g_WorldMapSlots[index];
    pActor->x = 0xD00000;
    pActor->z = 0x400000;
    pActor->y = 0xFFD80000;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->dirZ = -0x6000;
    return WORLD_MAP_SLOT_STATE_IDLE;
}

int WorldMapUpdateGroup16Actor(int index) {
    WorldMapGroup *pGroup = &g_WorldMapGroups->groups[16];
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    s32 nPos;

    switch (pActor->command) {
    case 1:
        pActor->command = 0;
        pGroup->hidden = 0;
        pActor->x = g_WorldMapCameraTarget.vx;
        pActor->z = g_WorldMapCameraTarget.vz + 0x400000;
        break;
    case 2:
        pActor->command = 0;
        pActor->state = 2;
        break;
    }
    pActor->z += pActor->dirZ;
    WorldMapWrapPosition((VECTOR *)&pActor->x);
    pGroup->x = pActor->x >> 12;
    pGroup->y = pActor->y >> 12;
    pGroup->z = pActor->z >> 12;
    if (pActor->state == 2) {
        nPos = pActor->x;
        g_WorldMapScrollTarget.vx = nPos;
        nPos = pActor->y;
        g_WorldMapScrollTarget.vy = nPos;
        nPos = pActor->z;
        g_WorldMapScrollTarget.vz = nPos;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
void WorldMapInitializeModeWithSlotActors(void) {
    RECT rect;
    s32 nIndex;
    s32 nOffset;
    u32 *pPos;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP,
                           WORLD_MAP_TPAGE_ABR_HALF_FRONT);
    while (ArchiveDataSync() >= WORLD_MAP_ARCHIVE_PENDING_BUSY) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
    g_WorldMapDrawMode = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapWrapPositionsCallback = WorldMapWrapTileVertexPositions;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    SoundFreeLoadedWdsAndAudioManager();
    /* declared as an array (see the extern above) for the same reason as in
       WorldMapInitializeModeWithActors: the pointer stays in $s0 across the
       body, where a scalar's &g_WorldMapPlayerPosition is folded into every use. */
    pPos = (u32 *)&g_WorldMapPlayerPosition;
    nIndex = g_WorldMapAreaIndex;
    nOffset = g_WorldMapSpawnPositions[nIndex * 4] << 12;
    *pPos = nOffset;
    nOffset = D_8009A5B6[nIndex * 4] << 12;
    g_WorldMapPlayerPosition.vy = nOffset;
    /* split only here: with an inline << 12 the scheduler steals the slot */
    nOffset = D_8009A5B8[nIndex * 4];
    nOffset <<= 12;
    g_WorldMapPlayerPosition.vz = nOffset;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    WorldMapQueueFileLoads();
    func_800736DC();
    WorldMapAllocTileVertexBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupMapPrims();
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
    memcpy(g_SoundBankLoadBuffer, g_WorldMapSoundBankBuffer, ArchiveDecodeAlignedSize(g_WorldMapSoundBankFileIndex));
    g_SoundAudioManager = SoundCreateAudioManagerOnHeap(g_SoundBankLoadBuffer);
    SoundPlayAudioManager(g_SoundAudioManager, SPU_VOL_MAX, 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, func_800925A0);
    WorldMapAddSlot(WorldMapSetActorScriptTables, WorldMapUpdateSlotStateMachine);
    WorldMapAddSlot(WorldMapInitScrollCameraAtPlayerPosition, WorldMapScrollCameraActor);
    WorldMapAddSlot(WorldMapInitGroup1Actor, func_8007EE34);
    WorldMapAddSlot(WorldMapInitSlotActor, WorldMapUpdateSlotActor);
    WorldMapAddSlot(WorldMapInitSlotActor, WorldMapUpdateSlotActor);
    WorldMapAddSlot(WorldMapInitSlotActor, WorldMapUpdateSlotActor);
    WorldMapAddSlot(WorldMapInitSlotActor, WorldMapUpdateSlotActor);
    WorldMapAddSlot(WorldMapInitSlotActor, WorldMapUpdateSlotActor);
    WorldMapAddSlot(func_8007FC8C, WorldMapUpdateGroup9And10Actor);
    WorldMapAddSlot(WorldMapEnterNop, WorldMapUpdateFrameWithParticles);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocSemiTransPrimBuffers();
    WorldMapInitRandomTimers();
}

void WorldMapExitToMap1A1(void) {
    s32 nIndex;
    u16 unkWord;
    u16 unkValue;

    SoundSetAudioManagerVolumeWithFade(g_SoundAudioManager, 0, WORLD_MAP_SOUND_FADE_OUT_FRAMES);
    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeTileVertexBuffers();
    WorldMapFreeSemiTransPrimBuffers();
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
    WorldMapFreeSlotPool();
    nIndex = g_WorldMapAreaIndex;
    g_NextMapId = 0x1A1;
    unkValue = g_WorldMapAreaExitModes[nIndex];
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = (u16)g_WorldMapViewRotationY[0];
    g_NextMapFlags = unkValue;
}

int WorldMapSetActorScriptTables(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    RECT rect;

    pActor->pStateIds = g_WorldMapActorScripts[g_WorldMapAreaIndex].pStateIds;
    /* the original object relocates the second word of the pair against its own
       symbol D_8009A660 (= g_WorldMapActorScripts + 4) */
    pActor->pStateFrames = *(u16 **)&D_8009A660[g_WorldMapAreaIndex * sizeof(WorldMapPath)];
    pActor->stateIndex = 0;
    pActor->state = *(u16 *)pActor->pStateIds;
    pActor->stateTimer = ((u16 *)pActor->pStateFrames)[pActor->stateIndex];
    pActor->stateIndex++;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateSlotStateMachine(int index) {
    // retail's frame is 0x28 with only ra/s0 saved: it reserves 0x10 of stack that no
    // instruction touches, which only an unused local reproduces.
    u8 unusedFrame[0x10];
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    switch (pActor->state) {
    case 1:
        pActor->stateTimer = pActor->stateTimer - 1;
        if ((s16)pActor->stateTimer < 0) {
            pActor->state = pActor->pStateIds[pActor->stateIndex];
            pActor->stateTimer = pActor->pStateFrames[pActor->stateIndex];
            pActor->stateIndex = pActor->stateIndex + 1;
        }
        break;
    case 2:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x1C);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x1D);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x1E);
        WorldMapStartSlot(2, 2);
        WorldMapStartSlot(3, 2);
        WorldMapStartSlot(4, 3);
        WorldMapStartSlot(5, 3);
        WorldMapStartSlot(6, 3);
        WorldMapStartSlot(7, 3);
        WorldMapStartSlot(8, 3);
        pActor->state = 1;
        break;
    case 3:
        WorldMapClearGroupEntryFlag(0x22);
        WorldMapClearGroupEntryFlag(0x23);
        WorldMapClearGroupEntryFlag(0x24);
        WorldMapStartSlot(2, 3);
        WorldMapStartSlot(3, 3);
        WorldMapStartSlot(4, 3);
        WorldMapStartSlot(5, 3);
        WorldMapStartSlot(6, 3);
        WorldMapStartSlot(7, 3);
        WorldMapStartSlot(8, 3);
        pActor->state = 1;
        break;
    case 4:
        WorldMapStartSlot(2, 4);
        WorldMapStartSlot(3, 4);
        WorldMapStartSlot(4, 3);
        WorldMapStartSlot(5, 3);
        WorldMapStartSlot(6, 3);
        WorldMapStartSlot(7, 3);
        WorldMapStartSlot(8, 3);
        pActor->state = 1;
        break;
    case 5:
        WorldMapStartSlot(2, 5);
        pActor->state = 1;
        break;
    case 6:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
        g_WorldMapDrawMode = 0x40;
        pActor->state = 1;
        break;
    case 7:
        WorldMapStartSlot(3, 5);
        WorldMapStartSlot(4, 4);
        WorldMapStartSlot(5, 4);
        WorldMapStartSlot(6, 4);
        WorldMapStartSlot(7, 4);
        WorldMapStartSlot(8, 4);
        WorldMapStartSlot(0, 0xC);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
        g_WorldMapDrawMode = 0x40;
        pActor->state = 1;
        break;
    case 8:
        WorldMapStartSlot(2, 6);
        pActor->state = 1;
        break;
    case 9:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
        g_WorldMapDrawMode = 0x80;
        pActor->state = 1;
        break;
    case 10:
        WorldMapStartSlot(0, 0xC);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_FULL;
        g_WorldMapDrawMode = 0x80;
        WorldMapStartSlot(9, 1);
        WorldMapStartSlot(2, 7);
        pActor->state = 1;
        break;
    case 16:
        WorldMapStartSlot(2, 4);
        WorldMapStartSlot(3, 0x10);
        WorldMapStartSlot(4, 3);
        WorldMapStartSlot(5, 3);
        WorldMapStartSlot(6, 3);
        WorldMapStartSlot(7, 3);
        WorldMapStartSlot(8, 3);
        pActor->state = 1;
        break;
    case 17:
        WorldMapStartSlot(2, 0x10);
        pActor->state = 1;
        break;
    case 18:
        WorldMapStartSlot(2, 0x11);
        pActor->state = 1;
        break;
    case 24:
        WorldMapStartSlot(2, 4);
        WorldMapStartSlot(3, 0x18);
        WorldMapStartSlot(4, 3);
        WorldMapStartSlot(5, 3);
        WorldMapStartSlot(6, 3);
        WorldMapStartSlot(7, 3);
        WorldMapStartSlot(8, 3);
        pActor->state = 1;
        break;
    case 25:
        WorldMapStartSlot(2, 0x18);
        pActor->state = 1;
        break;
    case 61:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | g_WorldMapAreaSfxIds[g_WorldMapAreaIndex].unk0);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | g_WorldMapAreaSfxIds[g_WorldMapAreaIndex].unk2);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | g_WorldMapAreaSfxIds[g_WorldMapAreaIndex].unk4);
        pActor->state = 1;
        break;
    case 62:
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x19);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x1A);
        SoundPlaySoundEffectOnFreePair((g_MenuSedsFile->sedId << 16) | 0x1B);
        pActor->state = 1;
        break;
    case 63:
        WorldMapStartSlot(0, 0xD);
        g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
        g_WorldMapDrawMode = 4;
        pActor->state = 1;
        break;
    case 64:
        g_WorldMapLoopActive = 0;
        g_WorldMapAreaMode = 0;
        pActor->state = 0;
        break;
    case 0:
    default:
        break;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapInitScrollCameraAtPlayerPosition(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    g_WorldMapRotationMatrixValid = 0;
    pActor->unk7C = 0x1000;
    g_WorldMapFadeLevel = WORLD_MAP_FADE_LEVEL_BASE;
    g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pActor->command = 1;
    pActor->pStateFrames = (void *)0x40;
    pActor->state = 0;
    pActor->stateIndex = 0;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapScrollCameraActor(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    s16 nState;
    s32 nRandom;

    nState = *(u16 *)&pActor->command - 1;
    switch (nState) {
    case 0:
        g_WorldMapCameraHeight = 0x500000;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = 0x150;
        g_WorldMapViewRotationY[0] = 0xF50;
        g_WorldMapViewRotationZ = 0;
        break;
    case 1:
        g_WorldMapCameraHeight = 0x4D0000;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = 0xC60;
        g_WorldMapViewRotationY[0] = 0x380;
        g_WorldMapViewRotationZ = 0;
        break;
    case 2:
        g_WorldMapCameraHeight = 0x400000;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = 0x30;
        g_WorldMapViewRotationY[0] = 0x160;
        g_WorldMapViewRotationZ = 0;
        break;
    case 3:
        g_WorldMapCameraHeight = 0x400000;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = 0x30;
        g_WorldMapViewRotationY[0] = 0x960;
        g_WorldMapViewRotationZ = 0;
        break;
    case 4:
        pActor->state = 1;
        pActor->command = 0;
        pActor->scale = -0x8000;
        break;
    case 5:
        pActor->state = 3;
        pActor->unk7C = 0x1000;
        g_WorldMapCameraHeight = 0x200000;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = -0x58;
        g_WorldMapViewRotationY[0] = 0xE58;
        g_WorldMapViewRotationZ = 0;
        break;
    case 6:
        pActor->state = 5;
        pActor->command = 0;
        pActor->unk7C = 0x40000;
        break;
    case 15:
        pActor->state = 0x10;
        pActor->command = 0;
        pActor->scale = -0x8000;
        break;
    case 16:
        pActor->state = 0x10;
        pActor->unk7C = 0x1000;
        g_WorldMapCameraHeight = 0x400000;
        pActor->command = 0;
        g_WorldMapCameraRot.vx = 0xE0;
        g_WorldMapViewRotationY[0] = 0x798;
        g_WorldMapViewRotationZ = 0;
        break;
    case 23:
        pActor->state = 0x18;
        pActor->command = 0;
        pActor->scale = -0x8000;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapWrapPosition((VECTOR *)&pActor->x);
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight, &g_WorldMapCameraRot);
    }
    switch (pActor->state) {
    case 0:
        break;
    case 1:
        g_WorldMapCameraTarget.vx += 0xFFFBD300;
        g_WorldMapCameraTarget.vz += 0x6D300;
        if (g_WorldMapCameraTarget.vx <= 0x1F9DFFF && g_WorldMapCameraTarget.vz > 0x5998000) {
            g_WorldMapCameraTarget.vx = 0x1F9E000;
            g_WorldMapCameraTarget.vz = 0x5998000;
            pActor->state = 2;
            pActor->unk7C = 0x10000;
        } else {
            g_WorldMapScroll.vx += 0xFFFBD300;
            g_WorldMapScroll.vz += 0x6D300;
        }
        WorldMapWrapPosition((VECTOR *)&pActor->x);
        g_WorldMapViewRotationY[0] -= 8;
        g_WorldMapCameraRot.vx += pActor->scale >> 12;
        pActor->scale += 0x300;
        g_WorldMapCameraHeight += 0x8000;
        if (g_WorldMapCameraRot.vx > WORLD_MAP_CAMERA_ROT_MAX) {
            g_WorldMapCameraRot.vx = WORLD_MAP_CAMERA_ROT_MAX;
        }
        break;
    case 2:
        pActor->unk7C -= 0x80;
        if (pActor->unk7C < 0x1000) {
            pActor->unk7C = 0x1000;
        }
        break;
    case 3:
        g_WorldMapCameraTarget.vx += 0xFFFB3C00;
        g_WorldMapCameraTarget.vy += 0xFF80;
        g_WorldMapCameraTarget.vz += 0xFFF9AA80;
        if (g_WorldMapCameraTarget.vx <= 0x1497FFF && g_WorldMapCameraTarget.vz <= 0x4AF1FFF) {
            g_WorldMapCameraTarget.vx = 0x1498000;
            g_WorldMapCameraTarget.vz = 0x4AF2000;
            pActor->state = 4;
            pActor->scale = 0x20000;
        } else {
            g_WorldMapScroll.vx += 0xFFFB3C00;
            g_WorldMapScroll.vz += 0xFFF9AA80;
        }
        WorldMapWrapPosition((VECTOR *)&pActor->x);
        g_WorldMapCameraHeight += 0x20000;
        g_WorldMapViewRotationY[0] += 0x20;
        g_WorldMapCameraRot.vx -= 4;
        break;
    case 4:
        g_WorldMapViewRotationY[0] += pActor->scale >> 12;
        pActor->scale -= 0x800;
        if (pActor->scale < 0) {
            pActor->scale = 0;
            pActor->state = 0;
        }
        break;
    case 5:
        pActor->unk7C -= 0x2000;
        if (pActor->unk7C < 0x1000) {
            pActor->unk7C = 0x1000;
            pActor->state = 0;
        }
        break;
    case 16:
        g_WorldMapCameraTarget.vx += 0xFFFBD300;
        g_WorldMapCameraTarget.vz += 0x6D300;
        if (g_WorldMapCameraTarget.vx <= 0x1F9DFFF && g_WorldMapCameraTarget.vz > 0x5998000) {
            g_WorldMapCameraTarget.vx = 0x1F9E000;
            g_WorldMapCameraTarget.vz = 0x5998000;
            pActor->state = 0x11;
            pActor->unk7C = 0x8000;
        } else {
            g_WorldMapScroll.vx += 0xFFFBD300;
            g_WorldMapScroll.vz += 0x6D300;
        }
        WorldMapWrapPosition((VECTOR *)&pActor->x);
        g_WorldMapViewRotationY[0] -= 8;
        g_WorldMapCameraRot.vx += pActor->scale >> 12;
        pActor->scale += 0x300;
        g_WorldMapCameraHeight += 0x8000;
        if (g_WorldMapCameraRot.vx > WORLD_MAP_CAMERA_ROT_MAX) {
            g_WorldMapCameraRot.vx = WORLD_MAP_CAMERA_ROT_MAX;
        }
        break;
    case 17:
        pActor->unk7C -= 0x200;
        if (pActor->unk7C < 0x1000) {
            pActor->unk7C = 0x1000;
        }
        break;
    case 24:
        g_WorldMapCameraTarget.vx += 0xFFFBD300;
        g_WorldMapCameraTarget.vz += 0x6D300;
        if (g_WorldMapCameraTarget.vx <= 0x2151FFF && g_WorldMapCameraTarget.vz > 0x5AA3000) {
            g_WorldMapCameraTarget.vx = 0x2152000;
            g_WorldMapCameraTarget.vz = 0x5AA3000;
            pActor->state = 0x19;
            pActor->unk60[0] = 0x10000;
        } else {
            g_WorldMapScroll.vx += 0xFFFBD300;
            g_WorldMapScroll.vz += 0x6D300;
        }
        WorldMapWrapPosition((VECTOR *)&pActor->x);
        g_WorldMapViewRotationY[0] -= 8;
        g_WorldMapCameraRot.vx += pActor->scale >> 12;
        pActor->scale += 0x300;
        g_WorldMapCameraHeight += 0x8000;
        if (g_WorldMapCameraRot.vx > WORLD_MAP_CAMERA_ROT_MAX) {
            g_WorldMapCameraRot.vx = WORLD_MAP_CAMERA_ROT_MAX;
        }
        break;
    case 25:
        g_WorldMapViewRotationY[0] -= pActor->unk60[0] >> 12;
        pActor->unk60[0] -= 0x200;
        if (pActor->unk60[0] < 0) {
            pActor->unk60[0] = 0;
        }
        break;
    }
    nRandom = rand() % (pActor->unk7C >> 12) - (pActor->unk7C >> 13);
    *(u16 *)(pScratch + 0xA2) = nRandom;
    D_8009BD42[0] += nRandom;
    D_8009BD4A += *(u16 *)(0xA2 + pScratch);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}





void WorldMapBuildPolyFT4Templates(WorldMapGroup *pGroup, u8 *pPrim, int count, int abr) {
    POLY_FT4 *pPoly;
    int i;

    for (i = 0, pPoly = (POLY_FT4 *)pPrim; i < count; i++, pPoly++) {
        setPolyFT4(pPoly);
        pPoly->tpage = GetTPage(0, abr, WORLD_MAP_TILE_TPAGE_X, WORLD_MAP_TILE_TPAGE_Y);
        pPoly->clut = GetClut(0, WORLD_MAP_TILE_CLUT_Y);
        setSemiTrans(pPoly, 1);
        setRGB0(pPoly, WORLD_MAP_TILE_SHADE_RED, WORLD_MAP_TILE_SHADE_GREEN, WORLD_MAP_TILE_SHADE_BLUE);
    }
    memcpy((u8 *)pGroup->pPrims[1], pGroup->pPrims[0], count * sizeof(POLY_FT4));
}

int WorldMapInitGroup1Actor(int index) {
    WorldMapActor *pActor;
    WorldMapRoot *pRoot;
    WorldMapGroup *pGroup;
    SVECTOR *pRot;
    MATRIX *pMatrix;
    int nIndex;

    WorldMapSetSpriteSetParent(1, 2);
    WorldMapSetSpriteSetParent(1, 3);
    pRoot = g_WorldMapGroups;
    pActor = &g_WorldMapSlots[index];
    WorldMapBuildPolyFT4Templates(&pRoot->groups[1], (u8 *)pRoot->groups[1].pPrims[0], pRoot->groups[1].pPrimHeader->count,
                                 WORLD_MAP_TPAGE_ABR_SUBTRACTIVE);
    WorldMapBuildPolyFT4Templates(&pRoot->groups[2], (u8 *)pRoot->groups[2].pPrims[0], pRoot->groups[2].pPrimHeader->count,
                                 WORLD_MAP_TPAGE_ABR_SUBTRACTIVE);
    WorldMapBuildPolyFT4Templates(&pRoot->groups[3], (u8 *)pRoot->groups[3].pPrims[0], pRoot->groups[3].pPrimHeader->count,
                                 WORLD_MAP_TPAGE_ABR_FULL);
    pGroup = &g_WorldMapGroups->groups[1];
    pRot = &pGroup->rot;
    pMatrix = &pGroup->mat;
    pGroup->hidden = 0;
    pRot->vx = pRot->vy = pRot->vz = 0;
    RotMatrixYXZ(pRot, pMatrix);
    nIndex = g_WorldMapAreaIndex;
    pActor->dirX = -WORLD_MAP_SLOT_FACING_SIN;
    pActor->state = 0;
    pActor->dirY = 0;
    pActor->dirZ = WORLD_MAP_SLOT_FACING_COS;
    pActor->stateIndex = g_WorldMapAreaSpawnPositions[nIndex * 4] << 12;
    pActor->pStateIds = (void *)(D_8009A678[nIndex * 4] << 12);
    pActor->x = g_WorldMapPlayerPosition.vx - pActor->dirX * WORLD_MAP_SLOT_SPAWN_OFFSET;
    pActor->y = g_WorldMapPlayerPosition.vy;
    pActor->z = g_WorldMapPlayerPosition.vz - pActor->dirZ * WORLD_MAP_SLOT_SPAWN_OFFSET;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

// 99.47% objdiff (2676 bytes vs retail 2680, 669 vs 670 insns), round 461.
// Retail func_8007EE34 is 0xa78 = 2680 bytes / 670 instructions. Structure is complete
// (all three jump tables, both call families, every constant); the three jtbl_ vs
// .rodata table operands are expected in this unit and link identically.
// What moved the number this round (98.42 -> 99.47, 2684 -> 2676 bytes):
//  - the g_WorldMapPlayerPosition read in case 3/23 is a plain `*(u32 *)` again: a
//    volatile lvalue makes cc1 form the address with `la` (lui + addiu + lw = 3 insns)
//    where retail has the 2-insn `lw $a0,%lo(sym)($a0)` macro shape.
//  - an empty `do { } while (0);` after the command/state stores in case 3 and 23 is the
//    block boundary that keeps that load inside the merged tail instead of letting
//    sched2 hoist it into both case blocks (retail's exact 2680 bytes at that point).
//  - case 16's `pPos` declaration moved inside the `if`, and case 2's pPos inlined as
//    `((SVECTOR *)(pScratch + 0xA0))` (permuter find), removed the state-16 load-delay
//    nop: 2680 -> 2676.
// Residual = ONE missing instruction plus moves/swaps. Retail loads dirX (0x38) in EACH
// of the case 3 / case 23 blocks, ahead of the state constant, so cross-jump's common
// suffix starts at `sh zero,0x4` and the position load is shared; our compile leaves the
// dirX load in the merged tail after the two stores, i.e. our common suffix starts one
// block earlier. Everything else is 1-for-1: state 0 loads z (0x30) before pStateIds
// (0x54) in retail; `addiu s0,s4,0xA0` is materialised after the second test in retail's
// states 2/16 (ours steals it into the first bnez delay slot); the third switch's case
// 2/3 arm stores pVec1->vy (0x14) last, in the OuterProduct12 jal delay slot.
// Measured non-fixes this round: `s32 nDirX = pActor->dirX;` hoisted above the stores,
// with the do-while (2720) and without it (2696 - the whole chain is then in both case
// blocks); the position load left non-volatile with no do-while (2692: sched2 hoists
// BOTH loads into each case block); the volatile position load (2684). Two permuter runs
// from this body: base 280 -> 220 (the case-2 inline-cast find) then PERMUTER_NONE.
// Preset ruled out earlier: 2.7.2-cdk gives 83.56 on this body.

// objdiff 99.36% (2680 bytes / 670 insns = retail's exact size), round 474.
// Structure is complete: all three jump tables, both call families, every constant.
// What closed the last 4 bytes this round (2676 -> 2680):
//  - a dirX local assigned at the TOP of the case 3 and case 23 arms (nDirX = pActor->dirX)
//    is the extra load retail keeps in EACH arm (lw v1,0x38(s3) before the two stores);
//    reading pActor->dirX inline in the x expression lets cross-jump sink one load into
//    the merged tail and the function loses that instruction. The do-while stays: without
//    it sched2 hoists BOTH loads into both arms (2688/2692).
//  - the case 0 test spelled pActor->z > (s32)pActor->pStateIds (not pStateIds < z) gives
//    retail's load order: lw v1,0x30(s3) before lw v0,0x54(s3).
//  - the third switch's case 2/3 arm stores pVec1 vz, vx, vy in that order (retail: sw
//    zero,0x18, sw zero,0x10, then the jal delay slot sw 0x14).
// Residual = ONE displaced pair. Retail loads the case 3/23 tail's g_WorldMapPlayerPosition
// (lui a0 + lw a0,0) directly after the two sh stores and BEFORE the dirX*13952 chain; our
// compile schedules the same pair six instructions later. Registers already match (pos in
// a0, dirX in v1). Measured this round, all 2680 bytes: a separate position-load local in
// the tail puts the load first but then swaps the two temporaries (pos v1, dirX a0, plus a
// second dirX load) = 99.10; that local plus a second do-while = 99.10; volatile position
// load = 2684/99.65; do-while above the stores = 2684/98.90; no do-while at all =
// 2688/99.06; indexing the array as a byte (lbu, wrong width) lands the load first and
// scores 99.87 with that one instruction as the only difference, so the displacement is
// sched2's SI-mode vs QI-mode priority, not source order. Permuter (3 min, -j 2):
// PERMUTER_NONE base 120 best 120. Preset ruled out earlier: 2.7.2-cdk gives 83.56.
// ROUND 547 AUDIT: re-measured 99.36% / 2680 bytes (retail's exact size), 670 = retail's insn count; residual unchanged (the displaced g_WorldMapPlayerPosition load pair in the shared case 3/23 tail). NEW THIS ROUND - the displacement is NOT sched2 and NOT statement order: compiling this unit's own .i with the unit cc1 plus -fno-schedule-insns2, and separately -fno-schedule-insns, leaves the load in the SAME late slot (after the six dirX*13952 insns), so the late position is the RTL emission order of the subtraction: for A - B*C gcc emits the multiply's insn sequence before the leaf load. Retail keeps a separate source statement for the position read, which is why a 's32 nPosX' local read after the two stores fixes the ORDER (the load lands in retail's slot, the rest of the tail identical) - but it costs a two-way register rotation: pos takes v1 and dirX a0 where retail has pos a0 and dirX v1, each arm reloading dirX (v2 form). Measured this round, all 2680 bytes: pos local after the stores 99.10 (207 differing lines, the rotation only); pos local declared before nDirX 99.10 (byte-identical to it); s32 load cast 99.10 (identical); pos local plus inline pActor->dirX twice in the x expression 98.38 / 2676 (loses the per-arm dirX load); pos local read BEFORE the two stores 98.26 / 2688. So the two residuals are mutually exclusive as in the lever a-loads-source-position-switches-the-whole-allocation-family: order (99.10, rotation) vs registers (99.36, displaced load). No -da/-dl/-dg dump is available in tools/gcc-2.7.2-psx/cc1 (all dump flags produce no file and empty stderr), so the rotation cannot be checked with the floor_log2(refs)*refs/live arithmetic on this toolchain.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc6", func_8007EE34);
#else
int func_8007EE34(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    WorldMapGroup *pGroup = &g_WorldMapGroups->groups[1];
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    s16 nCommand;
    s32 nResult;
    s32 nIndex;
    s32 nDirX;

    nResult = 1;
    if (pActor->command != 0) {
        pActor->dirX = -WORLD_MAP_SLOT_FACING_SIN;
        pActor->dirY = 0;
        pActor->dirZ = WORLD_MAP_SLOT_FACING_COS;
        nIndex = g_WorldMapAreaIndex;
        pActor->stateIndex = g_WorldMapAreaSpawnPositions[nIndex * 4] << 12;
        pActor->pStateIds = (u16 *)(D_8009A678[nIndex * 4] << 12);
    }
    nCommand = *(u16 *)&pActor->command - 1;
    switch (nCommand) {
    case 0:
        *(volatile s16 *)&pActor->command = 0;
        *(volatile s16 *)&pActor->state = 0;
        *(volatile s32 *)&pActor->x = g_WorldMapPlayerPosition.vx - pActor->dirX * WORLD_MAP_SLOT_SPAWN_OFFSET;
        *(volatile s32 *)&pActor->y = g_WorldMapPlayerPosition.vy;
        pActor->z = g_WorldMapPlayerPosition.vz - pActor->dirZ * WORLD_MAP_SLOT_SPAWN_OFFSET;
        break;
    case 1:
        *(volatile s16 *)&pActor->command = 0;
        *(volatile s16 *)&pActor->state = 0;
        *(volatile s32 *)&pActor->x = g_WorldMapPlayerPosition.vx - pActor->dirX * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + pActor->dirX * 0x2D00;
        pActor->z = g_WorldMapPlayerPosition.vz - pActor->dirZ * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + pActor->dirZ * 0x2D00;
        break;
    case 2:
        *(volatile s16 *)&pActor->command = 0;
        *(volatile s16 *)&pActor->state = 0;
        *(volatile s32 *)&pActor->x = g_WorldMapPlayerPosition.vx - pActor->dirX * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + pActor->dirX * 0x1E00;
        pActor->z = g_WorldMapPlayerPosition.vz - pActor->dirZ * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + pActor->dirZ * 0x1E00;
        break;
    case 3:
        nDirX = pActor->dirX;
        pActor->command = 0;
        pActor->state = 1;
        do { } while (0);
        pActor->x = g_WorldMapPlayerPosition.vx - nDirX * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + nDirX * 0x3300;
        pActor->z = g_WorldMapPlayerPosition.vz - pActor->dirZ * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + pActor->dirZ * 0x3300;
        break;
    case 4:
        pActor->state = 2;
        *(volatile s32 *)&pActor->dirX = -0x988;
        *(volatile s32 *)&pActor->dirY = 0x227;
        pActor->command = 0;
        *(volatile s32 *)&pActor->dirZ = -0xCAB;
        *(volatile s32 *)&pActor->x = 0x1F9E000;
        pActor->z = 0x5998000;
        break;
    case 15:
        pActor->command = 0;
        pActor->state = 0x10;
        *(volatile s32 *)&pActor->x = pActor->dirX * 0x3300 + 0x56F2000;
        pActor->z = pActor->dirZ * 0x3300 + 0x7F2C000;
        break;
    case 23:
        nDirX = pActor->dirX;
        pActor->command = 0;
        pActor->state = 0x18;
        do { } while (0);
        pActor->x = g_WorldMapPlayerPosition.vx - nDirX * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + nDirX * 0x3300;
        pActor->z = g_WorldMapPlayerPosition.vz - pActor->dirZ * WORLD_MAP_SLOT_SPAWN_OFFSET
                    + pActor->dirZ * 0x3300;
        break;
    }
    pActor->x += pActor->dirX * 128;
    pActor->y += pActor->dirY * 128;
    pActor->z += pActor->dirZ * 128;

    switch (pActor->state) {
    case 0:
        if (pActor->x < pActor->stateIndex && pActor->z > (s32)pActor->pStateIds) {
            pActor->x = pActor->stateIndex;
            pActor->z = (s32)pActor->pStateIds;
            WorldMapStartSlot(4, 2);
            WorldMapStartSlot(5, 2);
            WorldMapStartSlot(6, 2);
            WorldMapStartSlot(7, 2);
            WorldMapStartSlot(8, 2);
        }
        break;
    case 1: {
        SVECTOR *pPos = (SVECTOR *)(pScratch + 0xA0);

        if (pActor->x <= 0x1F9DFFF && pActor->z > 0x5998000) {
            pActor->x = 0x1F9E000;
            pActor->z = 0x5998000;
            pActor->state = 0x40;
            pPos->vx = pActor->x >> 12;
            pPos->vy = pActor->y >> 12;
            pPos->vz = pActor->z >> 12;
            WorldMapInitSpriteGroupSprites(0x20, (SVECTOR *)((u32)pScratch | 0xA0), NULL);
        }
        break;
    }
    case 2: {
        if (pActor->y > -0x80000) {
            ((SVECTOR *)(pScratch + 0xA0))->vx = 0x1498;
            ((SVECTOR *)(pScratch + 0xA0))->vz = 0x4AF2;
            ((SVECTOR *)(pScratch + 0xA0))->vy = WorldMapGetTilePlaneHeight(0x1498000, 0x4AF2000) >> 12;
            WorldMapInitSpriteGroupSprites(0x25, (SVECTOR *)(pScratch + 0xA0), NULL);
            WorldMapInitSpriteGroupSprites(0x26, (SVECTOR *)(pScratch + 0xA0), NULL);
            WorldMapInitSpriteGroupSprites(0x27, (SVECTOR *)(pScratch + 0xA0), NULL);
            pActor->state = 3;
        }
        break;
    }
    case 3:
        if (pActor->y > 0x100000) {
            pActor->x -= pActor->dirX * 128;
            pActor->y -= pActor->dirY * 128;
            pActor->z -= pActor->dirZ * 128;
            pGroup[2].hidden = 1;
            pGroup[1].hidden = 1;
            pGroup->hidden = 1;
            pActor->state = 0x41;
        }
        break;
    case 16: {
        if (pActor->x <= 0x1F9DFFF && pActor->z > 0x5998000) {
            SVECTOR *pPos = (SVECTOR *)(pScratch + 0xA0);

            pActor->state = 0x11;
            pPos->vx = 0x1F9E;
            pPos->vz = 0x5998;
            pPos->vy = pActor->y >> 12;
            WorldMapInitSpriteGroupSprites(0x20, pPos, NULL);
            WorldMapInitSpriteGroupSprites(0x21, pPos, NULL);
        }
        break;
    }
    case 17:
        if (pActor->x <= 0x199CFFF && pActor->z > 0x6367000) {
            pActor->x = 0x199D000;
            pActor->z = 0x6367000;
            pGroup[2].hidden = 1;
            pGroup[1].hidden = 1;
            pGroup->hidden = 1;
            WorldMapStartSlot(4, 5);
            WorldMapStartSlot(5, 5);
            WorldMapStartSlot(6, 5);
            WorldMapStartSlot(7, 5);
            WorldMapStartSlot(8, 5);
            nResult = 3;
        }
        break;
    case 24:
        if (pActor->x <= 0x1EB4FFF && pActor->z > 0x5EE6000) {
            pGroup[2].hidden = 1;
            pGroup[1].hidden = 1;
            pGroup->hidden = 1;
            WorldMapStartSlot(4, 2);
            WorldMapStartSlot(5, 2);
            WorldMapStartSlot(6, 2);
            WorldMapStartSlot(7, 2);
            WorldMapStartSlot(8, 2);
            pActor->state = 0x41;
        }
        break;
    case 64:
        pActor->x = 0x1F9E000;
        pActor->z = 0x5998000;
        break;
    case 65:
        nResult = 3;
        break;
    }
    WorldMapWrapPosition((VECTOR *)&pActor->x);
    pGroup->x = pActor->x >> 12;
    pGroup->y = pActor->y >> 12;
    pGroup->z = pActor->z >> 12;

    switch (pActor->state) {
    case 0:
    case 1:
    case 16:
    case 25: {
        MATRIX *pRotMat = (MATRIX *)(pScratch + 0xF0);
        MATRIX *pTmp = (MATRIX *)(pScratch + 0x110);
        VECTOR *pScale = (VECTOR *)pScratch;
        SVECTOR *pPos = (SVECTOR *)(pScratch + 0xA0);
        SVECTOR *pAngle = (SVECTOR *)(pScratch + 0xA8);

        pRotMat->m[0][0] = WORLD_MAP_SLOT_FACING_COS;
        pRotMat->m[0][1] = 0;
        pRotMat->m[0][2] = WORLD_MAP_SLOT_FACING_SIN;
        pRotMat->m[1][0] = 0;
        pRotMat->m[1][1] = -0x1000;
        pRotMat->m[1][2] = 0;
        pRotMat->m[2][0] = -WORLD_MAP_SLOT_FACING_SIN;
        pRotMat->m[2][1] = 0;
        pRotMat->m[2][2] = WORLD_MAP_SLOT_FACING_COS;
        pGroup->rot.vz = (pGroup->rot.vz + WORLD_MAP_SLOT_ANGLE_STEP) & WORLD_MAP_ANGLE_MASK;
        RotMatrixYXZ(&pGroup->rot, pTmp);
        MulMatrix0((MATRIX *)((u32)pScratch | 0xF0), pTmp, &pGroup->mat);
        pScale->vx = pScale->vy = 0x800;
        pScale->vz = 0x1800;
        ScaleMatrix(&pGroup->mat, pScale);
        pPos->vx = pActor->x >> 12;
        pPos->vy = pActor->y >> 12;
        pPos->vz = pActor->z >> 12;
        pAngle->vx = pAngle->vz = 0;
        pAngle->vy = ratan2(WORLD_MAP_SLOT_FACING_SIN, WORLD_MAP_SLOT_FACING_COS) & WORLD_MAP_ANGLE_MASK;
        WorldMapInitSpriteGroupSprites(0x22, (SVECTOR *)((u32)pScratch | 0xA0), (SVECTOR *)((u32)pScratch | 0xA8));
        break;
    }
    case 4:
    case 17:
    case 65:
        WorldMapDeactivateSpriteGroup(0x22);
        return nResult;
    case 2:
    case 3: {
        VECTOR *pVec0 = (VECTOR *)pScratch;
        VECTOR *pVec1 = (VECTOR *)(pScratch + 0x10);
        VECTOR *pVec2 = (VECTOR *)(pScratch + 0x20);
        MATRIX *pMat = (MATRIX *)(pScratch + 0x150);
        MATRIX *pRotMat = (MATRIX *)(pScratch + 0xF0);
        MATRIX *pTmp = (MATRIX *)(pScratch + 0x110);
        VECTOR *pScale = (VECTOR *)pScratch;
        SVECTOR *pPos = (SVECTOR *)(pScratch + 0xA0);
        SVECTOR *pAngle = (SVECTOR *)(pScratch + 0xA8);

        pVec0->vx = 0x988;
        pVec0->vy = -0x227;
        pVec0->vz = -0xCAB;
        pVec1->vz = 0;
        pVec1->vx = 0;
        pVec1->vy = 0x1000;
        OuterProduct12(pVec1, pVec0, pVec2);
        VectorNormal(pVec2, pVec2);
        OuterProduct12(pVec0, pVec2, pVec1);
        VectorNormal(pVec1, pVec1);
        pMat->m[0][0] = pVec2->vx;
        pMat->m[0][1] = pVec2->vy;
        pMat->m[0][2] = pVec2->vz;
        pMat->m[1][0] = pVec1->vx;
        pMat->m[1][1] = pVec1->vy;
        pMat->m[1][2] = pVec1->vz;
        pMat->m[2][0] = pVec0->vx;
        pMat->m[2][1] = pVec0->vy;
        pMat->m[2][2] = pVec0->vz;
        WorldMapExtractRotationFromMatrix(pMat, pAngle);
        TransposeMatrix(pMat, pRotMat);
        pGroup->rot.vz = (pGroup->rot.vz + WORLD_MAP_SLOT_ANGLE_STEP) & WORLD_MAP_ANGLE_MASK;
        RotMatrixYXZ(&pGroup->rot, pTmp);
        MulMatrix0(pRotMat, pTmp, &pGroup->mat);
        pScale->vx = pScale->vy = 0x800;
        pScale->vz = 0x1800;
        ScaleMatrix(&pGroup->mat, pScale);
        pPos->vx = pActor->x >> 12;
        pPos->vy = pActor->y >> 12;
        pPos->vz = pActor->z >> 12;
        WorldMapInitSpriteGroupSprites(0x22, (SVECTOR *)((u32)pScratch | 0xA0), pAngle);
        break;
    }
    }
    return nResult;
}
#endif





int WorldMapInitSlotActor(int index) {
    int nType = index - WORLD_MAP_SLOT_ACTOR_INDEX_BASE;
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    WorldMapGroup *pGroup = &g_WorldMapGroups->groups[nType + WORLD_MAP_SLOT_ACTOR_INDEX_BASE];
    u16 unkValue;
    int nAbr;

    if (nType == 4) {
        nAbr = WORLD_MAP_TPAGE_ABR_FULL;
    } else {
        nAbr = WORLD_MAP_TPAGE_ABR_SUBTRACTIVE;
    }
    WorldMapBuildPolyFT4Templates(pGroup, pGroup->pPrims[0], pGroup->pPrimHeader->count, nAbr);
    pActor->dirX = -WORLD_MAP_SLOT_FACING_SIN;
    pActor->dirZ = WORLD_MAP_SLOT_FACING_COS;
    pActor->state = 0;
    pActor->dirY = 0;
    unkValue = g_WorldMapSlotScales[nType];
    pActor->stateTimer = WORLD_MAP_SLOT_SCALE_HOLD_FRAMES;
    pActor->scale = unkValue;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateSlotActor(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    WorldMapActor *pRefActor = &g_WorldMapSlots[3];
    WorldMapGroup *pGroup = &g_WorldMapGroups->groups[index];
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    s16 nState;
    s32 nScale;
    SVECTOR vec; // unused: retail reserves 8 bytes of locals, gcc drops the slot without it

    // the object reads the state word unsigned here; the field stays s16 for
    // the group actors' switches on the same offset
    nState = *(u16 *)&pActor->command - 1;
    switch (nState) {
    case 0:
        pActor->command = 0;
        break;
    case 1:
        pActor->command = 0;
        pActor->state = 1;
        break;
    case 2:
        pActor->stateTimer = WORLD_MAP_SLOT_SCALE_HOLD_FRAMES;
        pActor->dirX = -WORLD_MAP_SLOT_FACING_SIN;
        pActor->dirZ = WORLD_MAP_SLOT_FACING_COS;
        pActor->state = (pActor->command = 0);
        pActor->dirY = 0;
        pActor->scale = g_WorldMapGroupInitialScale[index];
        pGroup->hidden = 0;
        pGroup->rot.vx = pGroup->rot.vy = pGroup->rot.vz = 0;
        RotMatrixYXZ(&pGroup->rot, &pGroup->mat);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP35);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP36);
        break;
    case 3:
        pActor->stateTimer = 4;
        pActor->state = 1;
        pActor->command = 0;
        pActor->scale = g_WorldMapGroupInitialScale[index];
        pGroup->hidden = 0;
        pGroup->rot.vx = pGroup->rot.vy = pGroup->rot.vz = 0;
        RotMatrixYXZ(&pGroup->rot, &pGroup->mat);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP35);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP36);
        break;
    case 4:
        pActor->state = 1;
        pActor->command = 0;
        pActor->stateTimer = 30;
        break;
    }
    switch (pActor->state) {
    case 0:
    {
        SVECTOR *pPos = (SVECTOR *)(pScratch + 0xA0);
        SVECTOR *pAngle = (SVECTOR *)(pScratch + 0xA8);

        pActor->x = pRefActor->x;
        pActor->y = pRefActor->y;
        pActor->z = pRefActor->z;
        pPos->vx = (pActor->x + 0x42D000) >> 12;
        pPos->vy = pActor->y >> 12;
        pPos->vz = (pActor->z - 0x6D3000) >> 12;
        pAngle->vx = (pAngle->vz = 0);
        pAngle->vy = ratan2(WORLD_MAP_SLOT_FACING_SIN, WORLD_MAP_SLOT_FACING_COS) & WORLD_MAP_ANGLE_MASK;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP35, pPos, pAngle);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP36, pPos, pAngle);
        break;
    }
    case 1:
        if ((s16)--pActor->stateTimer < 0) {
            pActor->stateTimer = 0;
            pActor->scale -= WORLD_MAP_SLOT_SCALE_SHRINK_STEP;
        }
        break;
    }
    {
        MATRIX *pTmp = (MATRIX *)(pScratch + 0x110);
        VECTOR *pScale = (VECTOR *)pScratch;

        ((MATRIX *)(pScratch + 0xF0))->m[0][0] = WORLD_MAP_SLOT_FACING_COS;
        ((MATRIX *)(pScratch + 0xF0))->m[0][1] = 0;
        ((MATRIX *)(pScratch + 0xF0))->m[0][2] = WORLD_MAP_SLOT_FACING_SIN;
        ((MATRIX *)(pScratch + 0xF0))->m[1][0] = 0;
        ((MATRIX *)(pScratch + 0xF0))->m[1][1] = -0x1000;
        ((MATRIX *)(pScratch + 0xF0))->m[1][2] = 0;
        ((MATRIX *)(pScratch + 0xF0))->m[2][0] = -WORLD_MAP_SLOT_FACING_SIN;
        ((MATRIX *)(pScratch + 0xF0))->m[2][1] = 0;
        ((MATRIX *)(pScratch + 0xF0))->m[2][2] = WORLD_MAP_SLOT_FACING_COS;
        pGroup->rot.vz = (pGroup->rot.vz + WORLD_MAP_SLOT_ANGLE_STEP) & WORLD_MAP_ANGLE_MASK;
        RotMatrixYXZ(&pGroup->rot, pTmp);
        MulMatrix0((MATRIX *)(pScratch + 0xF0), pTmp, &pGroup->mat);
        pGroup->x = pActor->x >> 12;
        pGroup->y = (pActor->y >> 6) >> 6;
        pGroup->z = pActor->z >> 12;
        nScale = pActor->scale;
        pScale->vz = 0x2000;
        pScale->vy = nScale;
        pScale->vx = nScale;
        ScaleMatrix(&pGroup->mat, pScale);
    }
    if (pActor->scale < 0) {
        pActor->scale = 0;
        pGroup->hidden = 1;
        return WORLD_MAP_SLOT_STATE_IDLE;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}
// 98.90%, 164 bytes = retail. Residual: retail loads the return value (li v0,3) right after the two
// lui/ori pairs, so x/y/pStateIds/pStateFrames go through v1 and z through a0; ours loads 0x80
// first and the 3 later, in v0. Statement order swept (159 of 5040 orders, best kept here; natural
// struct order is worse), permuter 4 min NONE. The sibling misc7 func_80080A28 (same store group,
// return 3) matched by store order alone.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc6", func_8007FC8C);
#else
int func_8007FC8C(int index) {
    WorldMapRoot *pRoot = g_WorldMapGroups;
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    WorldMapSetupPrimTemplates(&pRoot->groups[9], pRoot->groups[9].pPrims[0], pRoot->groups[9].pPrimHeader->count);
    WorldMapSetupPrimTemplates(&pRoot->groups[10], pRoot->groups[10].pPrims[0], pRoot->groups[10].pPrimHeader->count);
    pActor->pStateFrames = (void *)0x80;
    pActor->state = 0;
    pActor->x = 0x1498000;
    pActor->stateIndex = 0;
    pActor->z = 0x4AF2000;
    pActor->y = 0xFFF80000;
    pActor->pStateIds = (void *)-0x800;
    return 3;
}
#endif















int WorldMapUpdateGroup9And10Actor(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];
    WorldMapRoot *pRoot = g_WorldMapGroups;
    WorldMapGroup *pGroup = &pRoot->groups[9];
    WorldMapGroup *pNextGroup;
    s32 nPos;
    s32 nSpread;

    if (pActor->command == 1) {
        pActor->command = 0;
    }
    nPos = pActor->x >> 12;
    pGroup[1].x = nPos;
    pGroup->x = nPos;
    nPos = pActor->y >> 12;
    pGroup[1].y = nPos;
    pGroup->y = nPos;
    nPos = pActor->z >> 12;
    pGroup[1].z = nPos;
    pGroup->z = nPos;
    pGroup[1].mat = g_WorldMapIdentityMatrix;
    pGroup->mat = pGroup[1].mat;
    WORLD_MAP_SCALE_VECTORS->first.vx = WORLD_MAP_SCALE_VECTORS->first.vz = pActor->stateIndex;
    nSpread = (s32)pActor->pStateIds;
    WORLD_MAP_SCALE_VECTORS->first.vy = WORLD_MAP_SCALE_VECTORS->second.vy = 0x1000;
    WORLD_MAP_SCALE_VECTORS->second.vx = WORLD_MAP_SCALE_VECTORS->second.vz = nSpread;
    ScaleMatrix(&pGroup->mat, &WORLD_MAP_SCALE_VECTORS->first);
    ScaleMatrix(&pGroup[1].mat, &WORLD_MAP_SCALE_VECTORS->second);
    pNextGroup = pGroup + 1;
    pActor->stateIndex += WORLD_MAP_SLOT_SCALE_STEP;
    if (pActor->stateIndex > WORLD_MAP_SLOT_SCALE_MAX) {
        pActor->stateIndex = WORLD_MAP_SLOT_SCALE_MAX;
    }
    pActor->pStateIds = (void *)((s32)pActor->pStateIds + WORLD_MAP_SLOT_SCALE_STEP);
    if ((s32)pActor->pStateIds > WORLD_MAP_SLOT_SCALE_MAX) {
        pActor->pStateIds = (void *)WORLD_MAP_SLOT_SCALE_MAX;
    }
    WorldMapSetPrimColors(pGroup->pPrims[g_WorldMapPrimPacketIndex], pGroup->pPrimHeader->count,
                          (s32)pActor->pStateFrames, (s32)pActor->pStateFrames, (s32)pActor->pStateFrames);
    pGroup = pNextGroup;
    WorldMapSetPrimColors(pGroup->pPrims[g_WorldMapPrimPacketIndex], pGroup->pPrimHeader->count,
                          (s32)pActor->pStateFrames, (s32)pActor->pStateFrames, (s32)pActor->pStateFrames);
    pActor->pStateFrames = (void *)((s32)pActor->pStateFrames - WORLD_MAP_SLOT_FADE_COLOR_STEP);
    if ((s32)pActor->pStateFrames < 0) {
        pActor->pStateFrames = NULL;
        return WORLD_MAP_SLOT_STATE_IDLE;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

void WorldMapInitializeModeWithActors(void) {
    RECT rect;
    u32 *pPos;

    WorldMapInitGfxEnv();
    rect.x = 0;
    rect.y = 0;
    rect.w = WORLD_MAP_SCREEN_WIDTH;
    rect.h = WORLD_MAP_SCREEN_HEIGHT;
    MoveImage(&rect, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
    DrawSync(0);
    WorldMapDrawFadeFrames(WORLD_MAP_INIT_FADE_FRAMES, 0, WORLD_MAP_INIT_FADE_COLOR_STEP,
                           WORLD_MAP_TPAGE_ABR_HALF_FRONT);
    while (ArchiveDataSync() >= WORLD_MAP_ARCHIVE_PENDING_BUSY) {
    }
    WorldMapDecompressMapData();
    WorldMapAllocSlotPool();
    g_WorldMapModeMatrix = g_WorldMapIdentityMatrix;
    g_WorldMapTpageAbr = WORLD_MAP_TPAGE_ABR_HALF_FRONT;
    g_WorldMapDrawMode = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapWrapPositionsCallback = WorldMapWrapTileVertexPositions;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    WorldMapLoadSedsBank();
    /* declared as an array (see the extern above): the pointer then stays in
       $s0 across the body, where a scalar's &g_WorldMapPlayerPosition is folded into every
       use. Value reads are *(u32*)g_WorldMapPlayerPosition. */
    pPos = (u32 *)&g_WorldMapPlayerPosition;
    *pPos = 0x4100000;
    g_WorldMapPlayerPosition.vy = 0xFFF80000;
    g_WorldMapPlayerPosition.vz = 0x13C0000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    func_800736DC();
    WorldMapRelocateMapEntryOffsets();
    WorldMapAllocTileVertexBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupMapPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_MenuSedsFile);
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pPos);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot(WorldMapModeInitFadeRect, func_800925A0);
    WorldMapAddSlot(WorldMapInitActorScript, WorldMapUpdateSlotActorScriptState);
    WorldMapAddSlot(WorldMapInitCameraTargetsAtPlayerPosition, WorldMapUpdateCameraSlot);
    WorldMapAddSlot(WorldMapInitSlotAtScrollPosition, WorldMapInitSpriteGroupsAtSlotPosition);
    WorldMapAddSlot(func_80080A28, WorldMapUpdateFadeGroups);
    WorldMapAddSlot(WorldMapInitNop, WorldMapUpdateFrame);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocSemiTransPrimBuffers();
    WorldMapAllocSpritePrimBuffers();
    WorldMapInitRandomTimers();
}
void WorldMapExitToMap84(void) {
    u16 unkValue;

    SoundStopAllElements();
    SoundRemoveSedsEntry(g_MenuSedsFile);
    HeapFree(g_MenuSedsFile);
    WorldMapFreeSpriteSets();
    WorldMapFreeSpritePrimBuffers();
    WorldMapFreeTileVertexBuffers();
    WorldMapFreeSemiTransPrimBuffers();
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
    WorldMapFreeSlotPool();
    unkValue = (u16)g_WorldMapViewRotationY[0];
    g_NextMapId = 0x84;
    g_NextMapFlags = 2;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = unkValue;
}

int WorldMapInitActorScript(int index) {
    WorldMapActor *pActor = &g_WorldMapSlots[index];

    pActor->stateIndex = 0;
    pActor->state = g_WorldMapScriptStateIds[0];
    pActor->stateTimer = g_WorldMapScriptStateFrames[pActor->stateIndex];
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

