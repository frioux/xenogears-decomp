#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/model.h"
#include "main/game.h"
#include "system/memory.h"
#include "world_map/world_map.h"

extern WorldMapGroup *g_WorldMapGroups;
extern WorldMapSlot *g_WorldMapSlots;

// the map display buffer copied into VRAM when the scene initialises, and the
// VRAM position it is copied to
#define WORLD_MAP_SCREEN_WIDTH 320
#define WORLD_MAP_SCREEN_HEIGHT 216
#define WORLD_MAP_SCREEN_VRAM_X 0x2C0
#define WORLD_MAP_SCREEN_VRAM_Y 0x100

// the archive directory this overlay's files are read through
#define WORLD_MAP_ARCHIVE_DIRECTORY_INDEX 0x24

// one row of the sprite set parameter tables: x, y, z then the 11 actor slots
// WorldMapUpdateSpriteSetPrims copies into the slot
#define WORLD_MAP_SPRITE_SET_PARAM_COUNT 14

// the sprite set slot's tint channels lerp by a step and bounce inside these
// limits
#define WORLD_MAP_TINT_RED_MIN 0x40
#define WORLD_MAP_TINT_GREEN_MIN 0x80
#define WORLD_MAP_TINT_CHANNEL_MAX 0xFF

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
    /* 0x3 */ u8 a;
} FadeParams; // Size: 0x4, alignment 1

// An actor's sprite keeps its world position as 16.16 fixed point: the wrap
// loop writes whole words, the GTE pass reads the integer half of each.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapSpritePos; // Size: 0xC, 16.16 fixed point

typedef struct {
    /* 0x0 */ s16 xFrac;
    /* 0x2 */ s16 x;
    /* 0x4 */ s16 yFrac;
    /* 0x6 */ s16 y;
    /* 0x8 */ s16 zFrac;
    /* 0xA */ s16 z;
} WorldMapSpritePosWhole; // Size: 0xC

typedef struct {
    /* 0x00 */ VECTOR scale;
    /* 0x10 */ u8 pad10[0x90];
    /* 0xA0 */ SVECTOR rot;
    /* 0xA8 */ u8 padA8[0x48];
    /* 0xF0 */ MATRIX mat;
} WorldMapModel; // Size: 0x110

typedef struct {
    /* 0x00 */ u8 pad0[0x20];
    /* 0x20 */ MATRIX mat;
} WorldMapModelOut; // Size: 0x40

// Partial view of the GTE work area in the scratchpad at 0x1F800000.
typedef struct {
    /* 0x00 */ VECTOR vert0; // first RotTrans output
    /* 0x10 */ VECTOR scale; // ScaleMatrix output, later the second RotTrans output
    /* 0x20 */ VECTOR vert2; // third RotTrans output
    /* 0x30 */ u8 pad30[0xC0];
    /* 0xF0 */ MATRIX mat;
} WorldMapScratch; // Size: 0x110

// The part of the scratchpad GTE work area a visibility pass uses: the three
// MVMVA outputs, the three packed clip words NormalClip consumes, and the
// sprite set's x/z distance.
typedef struct {
    /* 0x00 */ VECTOR vert0; // first MVMVA output
    /* 0x10 */ VECTOR vert1; // second
    /* 0x20 */ VECTOR vert2; // third
    /* 0x30 */ s32 clip[3]; // (z << 16) | x per vertex; [2] is the view position
    /* 0x3C */ s32 pad3C;
    /* 0x40 */ VECTOR delta; // vx and vz only
} WorldMapClipWork; // Size: 0x4C

// One sprite set definition inside the block g_WorldMapSpriteSetTable points at.
typedef struct {
    /* 0x0 */ u16 partIndex; // index into ModelFileHeader::modelParts
    /* 0x2 */ u16 flags;
    /* 0x4 */ s16 x;
    /* 0x6 */ s16 y;
    /* 0x8 */ s16 z;
    /* 0xA */ u16 rot[3];
} WorldMapSpriteSetDef; // Size: 0x10

typedef struct {
    /* 0x0 */ u16 count;
    /* 0x2 */ WorldMapSpriteSetDef defs[0];
} WorldMapSpriteSetTable; // Size: 0x2

extern ModelFileHeader *g_WorldMapModelData;
extern WorldMapSpriteSetTable *g_WorldMapSpriteSetTable;
extern s32 *g_WorldMapModelRelocs;
extern s32 g_GfxOTDepthShift;
extern void ModelPartFreeLightData(void *pModelPart);
extern int Vsync(int mode);
extern void WorldMapUpdateLoadQueue(void);
extern void WorldMapSetGridPosition(void *p);
extern s32 WorldMapGetQueuedLoadCount(void);
extern s32 WorldMapFindTrianglesAtPosition(WorldMapPos *pPos, s32 setIndex);
extern void WorldMapBuildSpritePrims(WorldMapGroup *pEntry, POLY_FT3 *pPrim, s32 count, s32 abr);
extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapScreenCenterY;
extern void *g_MenuSedsFile;
extern s32 g_WorldMapDecompressedMapData;
extern s16 g_NextMapId;
extern s16 g_NextMapRotationY;
extern s16 g_NextMapFlags;
extern s32 g_WorldMapExitFlag;
extern void SoundStopAllElements(void);
extern void SoundRemoveSedsEntry(void *p);
extern void ModelLoadTextureBlock(void *pBlock);
extern void (*g_WorldMapMoveCloudsCallback)(void);
extern void WorldMapDrawFadeFrames(int, int, int, int);
extern int ArchiveDataSync(void);
extern int ArchiveCdDataSync(int);
extern void SoundAddSedsEntry(void *);
extern int ArchiveSetIndex(int, int);
extern void WorldMapAddSlot(void *, void *);
extern void WorldMapModeInitFadeRect(void);
extern void WorldMapUpdateScreenFade(void);
extern void WorldMapRunSlotScript(void);
extern void WorldMapEnterNop(void);
extern void WorldMapUpdateFrameWithoutGridSprites(void);
extern s32 WorldMapInterpolatePlaneHeight(WorldMapPos *p0, WorldMapPos *p1, WorldMapPos *p2);
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void WorldMapApproachViewRotation(WorldMapSlot *pActor, void *pScratch);
extern void WorldMapApproachHeight(WorldMapSlot *pActor, void *pScratch);
extern void WorldMapApproachScrollTarget(WorldMapSlot *pActor, void *pScratch);
extern void WorldMapDeactivateSpriteGroup(s32 arg0);
extern s32 WorldMapApproachValue(s32 arg0, s32 arg1, s32 arg2);
extern void WorldMapInitSpriteGroupSprites(s32 arg0, SVECTOR *pPos, s16 *pRot);
extern void WorldMapWrapDelta(void *pDelta);
extern void WorldMapWrapDeltaScaled(WorldMapPos *pDelta);
extern void ModelRenderPacket(ModelPart *pPart, void *pPacket, u_long *pOt, s32 mode);
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern void func_800223B0(void *p, s32 angle);
extern void SpriteDrawFrame(void *p, u32 *pTbl);
extern void GfxSetBaseMatrix(MATRIX *p);
extern void AnimScriptTick(void *p);

s32 WorldMapInitSceneScriptCamera(s32 slotIndex) {
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];

    pActor->shakeAmount = 0x1000;
    pActor->x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pActor->state = 0;
    pActor->command = 0;
    pActor->work.scriptCamera.cameraHeight = 0x960000;
    g_WorldMapCameraRot.vx = -0x20;
    g_WorldMapCameraRot.vy = 0x400;
    g_WorldMapCameraRot.vz = 0;
    pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
    pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
    g_WorldMapScreenCenterY = 0x78;
    pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraHeight = 0x960000;
    return 1;
}

s32 WorldMapUpdateSceneScriptCamera(s32 slotIndex) {
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];
    s32 shake;

    switch (pActor->command) {
    case 1:
        pActor->state = 1;
        pActor->command = 0;
        pActor->work.scriptCamera.cameraHeight = 0x960000;
        g_WorldMapCameraRot.vx = -0x20;
        g_WorldMapCameraRot.vy = 0x400;
        g_WorldMapCameraRot.vz = 0;
        g_WorldMapCameraHeight = 0x960000;
        pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
        pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        break;
    case 2:
        pActor->state = 2;
        pActor->command = 0;
        pActor->work.scriptCamera.cameraHeight = 0x180000;
        g_WorldMapCameraRot.vx = 0x40;
        g_WorldMapCameraRot.vy = 0x1A0;
        g_WorldMapCameraRot.vz = 0;
        g_WorldMapCameraHeight = 0x180000;
        pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
        pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0xA0000;
        break;
    case 3:
        pActor->state = 3;
        pActor->command = 0;
        pActor->work.scriptCamera.cameraHeight = 0x120000;
        g_WorldMapCameraRot.vx = -0x2A0;
        g_WorldMapCameraRot.vy = 0x6A0;
        g_WorldMapCameraRot.vz = 0;
        g_WorldMapCameraHeight = 0x120000;
        pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
        pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pActor->x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = 0x1700000;
        g_WorldMapScroll.vx += 0x1700000 - g_WorldMapPlayerPosition.vx;
        break;
    case 4:
        pActor->state = 4;
        pActor->command = 0;
        pActor->work.scriptCamera.cameraHeight = 0x180000;
        g_WorldMapCameraRot.vx = -0x10;
        g_WorldMapCameraRot.vy = 0xA50;
        g_WorldMapCameraRot.vz = 0;
        g_WorldMapCameraHeight = 0x180000;
        pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
        pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pActor->x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = 0x1800000;
        pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = 0x1900000;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0x80000;
        g_WorldMapScroll.vx += 0x100;
        g_WorldMapScroll.vz -= 0x100;
        break;
    case 5:
        pActor->state = 5;
        pActor->command = 0;
        pActor->work.scriptCamera.cameraHeight = 0x260000;
        g_WorldMapCameraRot.vx = -0x100;
        g_WorldMapCameraRot.vy = 0x670;
        g_WorldMapCameraRot.vz = 0;
        g_WorldMapCameraHeight = 0x260000;
        pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
        pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0x110000;
        pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = 0x1A80000;
        g_WorldMapScroll.vz += 0x180;
        break;
    case 6:
        pActor->state = 6;
        pActor->command = 0;
        pActor->work.scriptCamera.cameraHeight = 0x620000;
        g_WorldMapCameraRot.vx = -0x80;
        g_WorldMapCameraRot.vy = 0xA70;
        g_WorldMapCameraRot.vz = 0;
        g_WorldMapCameraHeight = 0x620000;
        pActor->dirX = pActor->work.scriptCamera.targetRotX = g_WorldMapCameraRot.vx << 12;
        pActor->dirY = pActor->work.scriptCamera.targetRotY = g_WorldMapCameraRot.vy << 12;
        pActor->dirZ = pActor->work.scriptCamera.targetRotZ = g_WorldMapCameraRot.vz << 12;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0x120000;
        pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = 0x1980000;
        g_WorldMapScroll.vz -= 0x100;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      (u16 *)&g_WorldMapCameraRot);
    }
    switch (pActor->state) {
    case 0:
    case 2:
    case 3:
    case 4:
    case 6:
        break;
    case 1:
        pActor->work.scriptCamera.targetRotX = WorldMapApproachValue(pActor->work.scriptCamera.targetRotX, -0x400000, -0x8000);
        pActor->work.scriptCamera.targetRotY = WorldMapApproachValue(pActor->work.scriptCamera.targetRotY, 0, -0x8000);
        pActor->work.scriptCamera.cameraHeight = WorldMapApproachValue(pActor->work.scriptCamera.cameraHeight, 0x380000, 0xFFFF3000);
        break;
    case 5:
        pActor->work.scriptCamera.targetRotX = WorldMapApproachValue(pActor->work.scriptCamera.targetRotX, 0x200000, 0x2000);
        break;
    }
    WorldMapApproachViewRotation(pActor, pScratch);
    WorldMapApproachHeight(pActor, pScratch);
    WorldMapApproachScrollTarget(pActor, pScratch);
    shake = rand() % (pActor->shakeAmount >> 12);
    shake -= pActor->shakeAmount >> 13;
    *(s16 *)(pScratch + 0xA2) = shake;
    g_WorldMapPathFrame.eye.vy += shake;
    g_WorldMapPathFrame.at.vy += *(u16 *)(pScratch + 0xA2);
    return 1;
}

s32 WorldMapInitSlotSpriteGroups(s32 slotIndex) {
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];
    s32 x;
    s32 y;
    s32 z;

    pActor->x = 0x1800000;
    pActor->y = 0x80000;
    pActor->z = 0x1A00000;
    pActor->state = 0;
    g_WorldMapGroups[8].hidden = 1;
    g_WorldMapGroups[7].hidden = 1;
    x = pActor->x >> 12;
    g_WorldMapGroups[8].pos.x = x;
    g_WorldMapGroups[7].pos.x = x;
    y = pActor->y >> 12;
    g_WorldMapGroups[8].pos.y = y;
    g_WorldMapGroups[7].pos.y = y;
    z = pActor->z >> 12;
    g_WorldMapGroups[8].pos.z = z;
    g_WorldMapGroups[7].pos.z = z;
    return 1;
}

// 0x1 in a sprite set's flags: WorldMapFindSpriteSet skips every set that does not
// have it
#define WORLD_MAP_SPRITE_SET_FLAG_FINDABLE 0x1

// the actor slot pool g_WorldMapSlots points at: one WorldMapSlot, and one
// projected depth, per slot
#define WORLD_MAP_ACTOR_SLOT_COUNT 64

// a sprite whose projected depth reaches this is not drawn
#define WORLD_MAP_SPRITE_SZ_MAX 0xB00

// the same depth test for a whole sprite set: one this far out is not drawn
#define WORLD_MAP_SPRITE_SET_SZ_MAX 0xD80

// CLUT ids WorldMapLoadTextureClut builds, one GetClut per row it fills
#define WORLD_MAP_CLUT_ID_COUNT 16

// the CLUT row WorldMapLoadTextureClut reads out of VRAM and uploads back: the row
// it sits at, how many entries wide it is, and how many bytes one copy of the row
// takes (the buffer it is read into, and the stride WorldMapBuildFadedCluts writes its
// WORLD_MAP_CLUT_ID_COUNT faded copies at)
#define WORLD_MAP_TEXTURE_CLUT_VRAM_Y 0x1F0
#define WORLD_MAP_TEXTURE_CLUT_ROW_WIDTH 0x100
#define WORLD_MAP_TEXTURE_CLUT_BLOCK_SIZE 0x200

// the rows of that block LoadImage uploads back once every copy has been faded
#define WORLD_MAP_TEXTURE_CLUT_UPLOAD_ROW_COUNT 15

// the scale all three axes of a sprite set's mesh get before ScaleMatrix (a half,
// in the 1.12 form it reads)
#define WORLD_MAP_SPRITE_SET_SCALE 0x800

// an angle is a 4096-step turn counter
#define WORLD_MAP_ANGLE_FULL_TURN 0x1000

// the quarter turn WorldMapDrawSlotSprites takes off the sprite's facing angle. Owned by
// misc13.c (identical value); this unit does not include it.
#define WORLD_MAP_ANGLE_QUARTER_TURN 0x400

// sums of angles are wrapped back into the turn counter. Owned by
// include/main/game.h (identical value); this unit does not include it.
#define WORLD_MAP_ANGLE_MASK 0xFFF

// just past half a turn: the bound an angle difference is tested below to tell the
// half where the actor turns forward from the half where it turns back
#define WORLD_MAP_ANGLE_HALF_TURN_BOUND 0x801

// how far an actor slot's facing turns each frame toward its target
#define WORLD_MAP_ACTOR_TURN_STEP 0x100

// the same "one turn step of facing is left" test as the forward half's
// `>= WORLD_MAP_ACTOR_TURN_STEP`, for a difference that wrapped past the half turn
// and is therefore negative: below this the slot turns back a step
#define WORLD_MAP_ANGLE_BACKWARD_TURN_BOUND (-0xFF)

// -1 in either step global means no sprite set / triangle is being resolved. Owned by
// misc14.c (identical value); this unit does not include it.
#define WORLD_MAP_STEP_NONE (-1)

// The sprite groups this unit's actor states start and deactivate: every
// WorldMapDeactivateSpriteGroup / WorldMapInitSpriteGroupSprites argument and every
// g_WorldMapGroups index below is one set's id
#define WORLD_MAP_SPRITE_GROUP3 3
#define WORLD_MAP_SPRITE_GROUP4 4
#define WORLD_MAP_SPRITE_GROUP5 5
#define WORLD_MAP_SPRITE_GROUP6 6
#define WORLD_MAP_SPRITE_GROUP7 7
#define WORLD_MAP_SPRITE_GROUP8 8
#define WORLD_MAP_SPRITE_GROUP9 9
#define WORLD_MAP_SPRITE_GROUP10 10
#define WORLD_MAP_SPRITE_GROUP11 11
#define WORLD_MAP_SPRITE_GROUP12 12
#define WORLD_MAP_SPRITE_GROUP13 13
#define WORLD_MAP_SPRITE_GROUP14 14

// the y WorldMapUpdateSlotSpriteGroups moves the slot toward in each of its state arms,
// and the step it takes off it each frame
#define WORLD_MAP_ACTOR_TARGET_Y 0xFFE80000
#define WORLD_MAP_ACTOR_STEP_Y (-0x400)

// WorldMapGetTriangleClipCode's clip code is a bit per triangle edge whose NormalClip
// test put the triangle past it, so its switch arms are the two-edge codes (3, 5, 6).
// misc14.c owns those same two-edge codes as WORLD_MAP_CLIP_EDGE01/EDGE02/EDGE12 and
// reads the single-edge codes 1/2/4; this unit does not include it.
#define WORLD_MAP_CLIP_PAST_EDGE01 0x1
#define WORLD_MAP_CLIP_PAST_EDGE12 0x2
#define WORLD_MAP_CLIP_PAST_EDGE02 0x4

// Partial view of the GTE work area in the scratchpad at 0x1F800000.

// The scratchpad slots the sprite-set pass of WorldMapDrawSpriteSets works in.
typedef struct {
    /* 0x000 */ WorldMapPos delta; // sprite set's x/z distance from the camera
    /* 0x00C */ s32 pad0C;
    /* 0x010 */ VECTOR scale;
    /* 0x020 */ s32 flag; // RTPS clip flag
    /* 0x024 */ s32 pad24;
    /* 0x028 */ s32 sz; // RTPS projected depth
    /* 0x02C */ u8 pad2C[0x74];
    /* 0x0A0 */ SVECTOR rot;
    /* 0x0A8 */ u8 padA8[0x48];
    /* 0x0F0 */ MATRIX mat;
    /* 0x110 */ MATRIX view;
} WorldMapCameraWork; // Size: 0x130

// The part of the scratchpad GTE work area the sprite pass projects through: the
// SVECTOR handed to RTPS, the wrapped x/z delta the sprite keeps, and one depth
// per actor slot.
typedef struct {
    /* 0x00 */ SVECTOR vec;
    /* 0x08 */ WorldMapPos delta; // x and z only
    /* 0x14 */ s32 pad14;
    /* 0x18 */ s32 depth[WORLD_MAP_ACTOR_SLOT_COUNT];
} WorldMapSpriteProjection; // Size: 0x118

// The scratchpad region the triangle pass works in: the scale vector the matrix
// is scaled by and the three MVMVA outputs, then three VECTORs the packed clip
// words and the edge normals share.
typedef struct {
    /* 0x00 */ VECTOR vert0; // scale input, later the first MVMVA output
    /* 0x10 */ VECTOR vert1; // second MVMVA output
    /* 0x20 */ VECTOR vert2; // third MVMVA output
    /* 0x30 */ VECTOR clipWords; // the three packed clip words, later an edge normal
    /* 0x40 */ VECTOR dist; // the set's x/z distance from the view, later an edge normal
    /* 0x50 */ VECTOR normal; // the third edge normal
    /* 0x60 */ u8 pad60[0x90];
    /* 0xF0 */ MATRIX mat;
} WorldMapTriangleWork; // Size: 0x110

s32 WorldMapUpdateSlotSpriteGroups(s32 slotIndex) {
    WorldMapSlot *pActor = &g_WorldMapSlots[slotIndex];
    WorldMapGroup *pEntry = &g_WorldMapGroups[WORLD_MAP_SPRITE_GROUP7];
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    s32 x;
    s32 y;
    s32 z;

    switch (pActor->command) {
    case 1:
        pActor->command = 0;
        pActor->state = 1;
        g_WorldMapGroups[WORLD_MAP_SPRITE_GROUP8].hidden = 0;
        g_WorldMapGroups[WORLD_MAP_SPRITE_GROUP7].hidden = 0;
        break;
    case 2:
        pActor->command = 0;
        pActor->state = 2;
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP3);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP5);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP6);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP7);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP10);
        break;
    case 3:
        pActor->command = 0;
        pActor->state = 3;
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP7);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP8);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP9);
        break;
    case 4:
        pActor->command = 0;
        pActor->state = 4;
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP5);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP6);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP7);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP10);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP11);
        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP12);
        break;
    }
    switch (pActor->state) {
    case 0:
        break;
    case 1:
        pActor->y = WorldMapApproachValue(pActor->y, WORLD_MAP_ACTOR_TARGET_Y, WORLD_MAP_ACTOR_STEP_Y);
        *(s16 *)(pScratch + 0xA0) = pActor->x >> 12;
        *(s16 *)(pScratch + 0xA4) = pActor->z >> 12;
        *(s16 *)(pScratch + 0xA2) = pActor->y >> 12;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP3, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP5, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP6, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP7, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP10, (SVECTOR *)(pScratch + 0xA0), 0);
        break;
    case 2:
        pActor->y = WorldMapApproachValue(pActor->y, WORLD_MAP_ACTOR_TARGET_Y, WORLD_MAP_ACTOR_STEP_Y);
        *(s16 *)(pScratch + 0xA0) = pActor->x >> 12;
        *(s16 *)(pScratch + 0xA4) = pActor->z >> 12;
        *(s16 *)(pScratch + 0xA2) = pActor->y >> 12;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP7, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP8, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP9, (SVECTOR *)(pScratch + 0xA0), 0);
        break;
    case 3:
        pActor->y = WorldMapApproachValue(pActor->y, WORLD_MAP_ACTOR_TARGET_Y, WORLD_MAP_ACTOR_STEP_Y);
        *(s16 *)(pScratch + 0xA0) = pActor->x >> 12;
        *(s16 *)(pScratch + 0xA4) = pActor->z >> 12;
        *(s16 *)(pScratch + 0xA2) = pActor->y >> 12;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP5, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP6, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP7, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP10, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP11, (SVECTOR *)(pScratch + 0xA0), 0);
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP12, (SVECTOR *)(pScratch + 0xA0), 0);
        break;
    case 4:
        pActor->y = WorldMapApproachValue(pActor->y, WORLD_MAP_ACTOR_TARGET_Y, WORLD_MAP_ACTOR_STEP_Y);
        *(s16 *)(pScratch + 0xA0) = pActor->x >> 12;
        *(s16 *)(pScratch + 0xA4) = pActor->z >> 12;
        *(s16 *)(pScratch + 0xA2) = pActor->y >> 12;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP13, (SVECTOR *)(pScratch + 0xA0), 0);
        *(s16 *)(pScratch + 0xA2) = 0;
        WorldMapInitSpriteGroupSprites(WORLD_MAP_SPRITE_GROUP14, (SVECTOR *)(pScratch + 0xA0), 0);
        break;
    }
    x = pActor->x >> 12;
    pEntry[1].pos.x = x;
    pEntry[0].pos.x = x;
    y = pActor->y >> 12;
    pEntry[1].pos.y = y;
    pEntry[0].pos.y = y;
    z = pActor->z >> 12;
    pEntry[1].pos.z = z;
    pEntry[0].pos.z = z;
    return 1;
}

void WorldMapLoadTextureClut(void) {
    RECT rect;
    FadeParams factors = { 0xE0, 0xF5, 0xFF };
    u8 *pData;
    u8 *pDst;
    u16 *pClut;
    s32 i;

    pData = LZSSHeapDecompress(g_WorldMapLoadedFileData, 1);
    ModelLoadTextureBlock(pData);
    DrawSync(0);
    HeapFree(pData);
    HeapFree(g_WorldMapLoadedFileData);
    pData = HeapAlloc(WORLD_MAP_TEXTURE_CLUT_BLOCK_SIZE, 1);
    pDst = HeapAlloc(WORLD_MAP_CLUT_ID_COUNT * WORLD_MAP_TEXTURE_CLUT_BLOCK_SIZE, 1);
    rect.x = 0;
    rect.y = WORLD_MAP_TEXTURE_CLUT_VRAM_Y;
    rect.w = WORLD_MAP_TEXTURE_CLUT_ROW_WIDTH;
    rect.h = 1;
    StoreImage(&rect, (u_long *)pData);
    DrawSync(0);
    WorldMapBuildFadedCluts(pData, pDst, WORLD_MAP_CLUT_ID_COUNT, (u8 *)&factors);
    rect.x = 0;
    rect.y = WORLD_MAP_TEXTURE_CLUT_VRAM_Y;
    rect.w = WORLD_MAP_TEXTURE_CLUT_ROW_WIDTH;
    rect.h = WORLD_MAP_TEXTURE_CLUT_UPLOAD_ROW_COUNT;
    LoadImage(&rect, (u_long *)pDst);
    DrawSync(0);
    i = 0;
    pClut = g_WorldMapTextureClutIds;
    for (; i < WORLD_MAP_CLUT_ID_COUNT; i++, pClut++) {
        *pClut = GetClut(rect.x, rect.y);
        rect.y++;
    }
    HeapFree(pDst);
    HeapFree(pData);
}

void WorldMapInitSpriteSets(void) {
    WorldMapSpriteSetTable *pSetTable;
    WorldMapSpriteSetDef *pDef;
    WorldMapMesh *pMesh;
    ModelPart *pPart;
    s32 *pRelocs;
    s32 *pCur;
    s16 count;
    s32 i;

    count = ModelResolvePointers(g_WorldMapModelData);
    g_WorldMapModelPointerCount = count;
    pRelocs = g_WorldMapModelRelocs;
    pCur = pRelocs + 1;
    g_WorldMapModelRelocs = pCur;
    for (i = 0; i < count; i++) {
        *pCur++ = (s32)pRelocs + *pCur;
    }
    count = g_WorldMapSpriteSetTable->count;
    g_WorldMapSpriteSetCount = count;
    g_WorldMapGroups = HeapAlloc(count * sizeof(WorldMapGroup), 0);
    pSetTable = g_WorldMapSpriteSetTable;
    SetColorMatrix(&g_WorldMapColorMatrix);
    SetLightMatrix(&g_WorldMapLightMatrix);
    pDef = pSetTable->defs;
    for (i = 0; i < g_WorldMapSpriteSetCount; i++, pDef++) {
        g_WorldMapGroups[i].hidden = 0;
        g_WorldMapGroups[i].partIndex = pDef->partIndex;
        g_WorldMapGroups[i].flags = pDef->flags;
        g_WorldMapGroups[i].pos.x = pDef->x;
        g_WorldMapGroups[i].pos.y = pDef->y;
        g_WorldMapGroups[i].pos.z = -pDef->z;
        g_WorldMapGroups[i].rot.vx = pDef->rot[0];
        g_WorldMapGroups[i].rot.vy = pDef->rot[1];
        g_WorldMapGroups[i].rot.vz = pDef->rot[2];
        RotMatrixYXZ(&g_WorldMapGroups[i].rot, &g_WorldMapGroups[i].mat);
        pPart = &((ModelFileHeader *)g_WorldMapModelData)->modelParts[g_WorldMapGroups[i].partIndex];
        g_WorldMapGroups[i].pModel = pPart;
        ModelAllocatePackets(pPart, &g_WorldMapGroups[i].pPackets[0], &g_WorldMapGroups[i].pPackets[1]);
        ModelInitializePacket(g_WorldMapGroups[i].pModel, g_WorldMapGroups[i].pPackets[0], 1);
        memcpy(g_WorldMapGroups[i].pPackets[1], g_WorldMapGroups[i].pPackets[0],
               g_WorldMapGroups[i].pModel->unk20[1].modelPacketSize);
        pMesh = ((WorldMapMesh **)g_WorldMapModelRelocs)[g_WorldMapGroups[i].partIndex];
        g_WorldMapGroups[i].pMesh = pMesh;
        pMesh->pVerts = (SVECTOR *)((u8 *)pMesh + (s32)pMesh->pVerts);
        g_WorldMapGroups[i].pParent = 0;
    }
    g_GfxOTDepthShift = 2;
    g_WorldMapStepTriangleIndex = WORLD_MAP_STEP_NONE;
    g_WorldMapStepSpriteSet = WORLD_MAP_STEP_NONE;
    g_WorldMapGroups[WORLD_MAP_SPRITE_GROUP4].hidden = 1;
}

void WorldMapFreeSpriteSets(void) {
    s32 i;

    for (i = 0; i < g_WorldMapSpriteSetCount; i++) {
        HeapFree(g_WorldMapGroups[i].pPackets[0]);
        ModelPartFreeLightData(g_WorldMapGroups[i].pModel);
    }
    HeapFree(g_WorldMapGroups);
}

void WorldMapSetSpriteSetParent(s32 parentIndex, s32 childIndex) {
    g_WorldMapGroups[childIndex].pParent = &g_WorldMapGroups[parentIndex];
}

void WorldMapDrawSpriteSets(void) {
    WorldMapCameraWork *pWork = (WorldMapCameraWork *)0x1F800000;
    WorldMapGroup *pChain;
    s32 camX;
    s32 camZ;
    s32 scale;
    s32 i;

    scale = WORLD_MAP_SPRITE_SET_SCALE;
    // the original writes the scale vector and the zeroed rotation vector as
    // absolute scratchpad slots, not through the work block
    *(s32 *)0x1F800018 = scale;
    *(s32 *)0x1F800014 = scale;
    *(s32 *)0x1F800010 = scale;
    g_ModelRenderTestFlags = 3;
    g_BattleFramePolyCount = 0;
    g_BattleEmittedPacketCount = 0;
    *(s16 *)0x1F8000A4 = 0;
    *(s16 *)0x1F8000A2 = 0;
    *(s16 *)0x1F8000A0 = 0;
    camX = g_WorldMapCameraTarget.vx >> 12;
    camZ = g_WorldMapCameraTarget.vz >> 12;
    for (i = 0; i < g_WorldMapSpriteSetCount; i++) {
        if (g_WorldMapGroups[i].hidden != 0) {
            continue;
        }
        pWork->mat = g_WorldMapGroups[i].mat;
        pWork->mat.t[0] = g_WorldMapGroups[i].pos.x;
        pWork->mat.t[1] = g_WorldMapGroups[i].pos.y;
        pWork->mat.t[2] = -g_WorldMapGroups[i].pos.z;
        pChain = &g_WorldMapGroups[i];
        while (pChain->pParent != 0) {
            pChain = pChain->pParent;
            pChain->mat.t[0] = pChain->pos.x;
            pChain->mat.t[1] = pChain->pos.y;
            pChain->mat.t[2] = -pChain->pos.z;
            gte_SetRotMatrixRows_gpr(&pChain->mat);
            gte_ldclmv(&pWork->mat.m[0][0]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&pWork->mat.m[0][0]);
            gte_ldclmv(&pWork->mat.m[0][1]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&pWork->mat.m[0][1]);
            gte_ldclmv(&pWork->mat.m[0][2]);
            gte_mvmva(1, 0, 3, 3, 0);
            gte_stclmv(&pWork->mat.m[0][2]);
            gte_SetTransMatrix_gpr(&pChain->mat);
            gte_ldlv0(&pWork->mat.t[0]);
            gte_mvmva(1, 0, 0, 0, 0);
            gte_stlvnl(&pWork->mat.t[0]);
        }
        pWork->delta.x = pWork->mat.t[0] - camX;
        pWork->delta.z = -pWork->mat.t[2] - camZ;
        WorldMapWrapDeltaScaled(&pWork->delta);
        pWork->mat.t[0] = pWork->delta.x;
        pWork->mat.t[2] = -pWork->delta.z;
        ScaleMatrix(&pWork->mat, &pWork->scale);
        CompMatrix(&g_WorldMapViewMatrix, &pWork->mat, &pWork->view);
        SetRotMatrix(&pWork->view);
        SetTransMatrix(&pWork->view);
        gte_ldv0(&pWork->rot);
        gte_rtps();
        gte_stflg(&pWork->flag);
        if (pWork->flag < 0) {
            continue;
        }
        gte_stsz(&pWork->sz);
        if (pWork->sz >= WORLD_MAP_SPRITE_SET_SZ_MAX) {
            continue;
        }
        ModelRenderPacket(g_WorldMapGroups[i].pModel, g_WorldMapGroups[i].pPackets[g_WorldMapPrimPacketIndex],
                          g_WorldMapRenderContext->pOt, g_WorldMapModelRenderModes[(s16)g_WorldMapGroups[i].flags]);
    }
}

// Round 164: un-parked and repaired - the park did not compile (pScale and pB had
// no declarations; both are the scale VECTOR at 0x1F800010, pB was pScale's
// second name). It builds now and still measures 76.46%, 1060 bytes.
// Best: 76.46% (1060 bytes vs 1036). Structure and every call/offset in the
// head, the sprite-set copy and the tail (WrapDeltaScaled, ScaleMatrix,
// CompMatrix, SetRot/TransMatrix, RTPS, FLAG, SZ3, ModelRenderPacket) already
// agree; what is left is (a) gcc hoisting each scratchpad pointer into its own
// saved register (s0=0xF0, s7=0xA0, s8=0x10, s6=0x110) where retail keeps ONE
// base ($s1 = 0x1F800000) and derives 0xF0/0xF2/0xF4 from it, and (b) the GTE
// halves of the chain loop: retail splits the rotation-matrix load around the
// three column transforms and interleaves the translation ctc2s through
// $12-$14 (gte_SetRotMatrix_gpr order), and its first matrix load reaches the
// node through $t4-$t6, so gte_SetRotMatrix + gte_SetTransVector cannot
// reproduce it as two macro calls.

// Not attempted: 259 instructions, no C written, no percentage. splat already
// labels the stub "Handwritten function" and the body is one GTE pipeline, so
// this is the class AGENTS.md calls unmatchable blind; it needs the whole body
// written before the first diff tells you anything.
// Decode, for whoever picks it up (addresses are the scratchpad, all reached
// through $s1 = 0x1F800028, i.e. write them as byte offsets off one base):
//   head: 0x1F800018/0x14/0x10 = 0x800 (scale, vz/vy/vx order), g_ModelRenderTestFlags = 3,
//         g_BattleFramePolyCount = 0, g_BattleEmittedPacketCount = 0, SVECTOR at 0x1F8000A0 = {0,0,0}.
//   per sprite set i (s4 = i, s2 = i*0x54): skip if g_WorldMapGroups[i].hidden != 0;
//         copy g_WorldMapGroups[i].mat (0x20..0x3C) to 0x1F8000F0..0x10C, then
//         overwrite 0x1F800104/108/10C = unk8/unkC/-unk10;
//   chain: while (p->unk50) { p = p->unk50; p->unk34/38/3C = unk8/unkC/-unk10;
//         gte matrix load of p->unk20 into $0-$4, three MVMVA 1,0,3,3,0 rotations
//         of the 3 shorts at 0x1F8000F0/F2/F4 (lh->mtc2 $9-$11, mfc2 $12-$14 stored
//         back as shorts at stride 6), gte load of p->0x34..0x3C into $5-$7, then
//         mtc2 $0 + lwc2 $1 8(...) and MVMVA 1,0,0,0,0 with swc2 $25/$26/$27 into
//         0x1F800104..10C; }  -- the tail call is WorldMapWrapDeltaScaled.
//   then: 0x1F800000 = 0x1F800104 - (g_WorldMapCameraTarget >> 12),
//         0x1F800008 = -0x1F80010C - (g_WorldMapCameraTargetZ >> 12);
//         ScaleMatrix(0x1F8000F0, 0x1F800010); CompMatrix(&g_WorldMapViewMatrix,
//         0x1F8000F0, 0x1F800110); SetRotMatrix/SetTransMatrix(0x1F800110);
//         RTPS on 0x1F8000A0, flag to 0x1F800020 (bltz skips), SZ3 to 0x1F800028
//         (>= 0xD80 skips), then
//         ModelRenderPacket(g_WorldMapGroups[i].pModel,
//             *(u32 *)((u8 *)g_WorldMapGroups + g_WorldMapPrimPacketIndex * 4 + 0x48),
//             *(u32 *)(g_WorldMapRenderContext + 0x70), g_WorldMapModelRenderModes[g_WorldMapGroups[i].flags]).
// The GTE encodings are the DMPSX 4.3 spellings (interleaved ctc2 of $12-$14 for
// the matrix load, nop;nop;.word for MVMVA), which inline_c.h still carries, so
// this is a body to write, not a wall -- but it is a two-hour job, not a stub.
s32 WorldMapFindSpriteSet(void *pArg, s16 *pOut) {
    WorldMapGroup *pEntry = g_WorldMapGroups;
    s16 result;
    s16 i;

    for (i = 0; i < g_WorldMapSpriteSetCount; i++) {
        if ((pEntry->flags & WORLD_MAP_SPRITE_SET_FLAG_FINDABLE) && (result = WorldMapFindTrianglesAtPosition(pArg, i)) != 0) {
            *pOut = i;
            return result;
        }
        pEntry++;
    }
    return 0;
}

s32 WorldMapFindTrianglesAtPosition(WorldMapPos *pPos, s32 setIndex) {
    WorldMapGroup *pEntry = &g_WorldMapGroups[setIndex];
    MATRIX *pMat;
    WorldMapMesh *pMesh;
    WorldMapTriangle *pTri;
    SVECTOR *pVerts;
    s32 count;
    s32 dx;
    s32 dz;
    s32 i;
    WorldMapClipWork *pWork = (WorldMapClipWork *)0x1F800000;
    s32 n;
    long flag;

    dx = (pPos->x >> 12) - pEntry->pos.x;
    pWork->delta.vx = dx;
    dz = pEntry->pos.z - (pPos->z >> 12);
    pWork->delta.vz = dz;
    if ((__builtin_abs(dx) >= 0x800) | (__builtin_abs(dz) >= 0x800)) {
        return 0;
    }
    n = 0;
    pMat = (MATRIX *)0x1F8000F0;
    *pMat = pEntry->mat;
    pMat->t[2] = 0;
    pMat->t[0] = 0;
    *(s32 *)0x1F800008 = 0x800;
    *(s32 *)0x1F800004 = 0x800;
    pMat->t[1] = pEntry->pos.y;
    *(s32 *)0x1F800000 = 0x800;
    ScaleMatrix(pMat, (VECTOR *)0x1F800000);
    SetRotMatrix(pMat);
    SetTransMatrix(pMat);
    pMesh = pEntry->pMesh;
    count = pMesh->triCount;
    pVerts = pMesh->pVerts;
    pWork->clip[2] = (pWork->delta.vz << 16) | ((u16 *)&pWork->delta)[0];
    pTri = pMesh->tris;
    for (i = 0; i < count; i++, pTri++) {
        gte_ldv0(&pVerts[pTri->vert[0]]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&pWork->vert0);
        gte_stflg(&flag);
        gte_ldv0(&pVerts[pTri->vert[1]]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&pWork->vert1);
        gte_stflg(&flag);
        gte_ldv0(&pVerts[pTri->vert[2]]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&pWork->vert2);
        gte_stflg(&flag);
        pWork->clip[0] = (pWork->vert0.vz << 16) | ((u16 *)&pWork->vert0)[0];
        pWork->clip[1] = (pWork->vert1.vz << 16) | (pWork->vert1.vx & 0xFFFF);
        if (NormalClip(pWork->clip[0], pWork->clip[1], pWork->clip[2]) > 0) {
            continue;
        }
        pWork->clip[0] = (pWork->vert1.vz << 16) | (pWork->vert1.vx & 0xFFFF);
        pWork->clip[1] = (pWork->vert2.vz << 16) | (pWork->vert2.vx & 0xFFFF);
        if (NormalClip(pWork->clip[0], pWork->clip[1], pWork->clip[2]) > 0) {
            continue;
        }
        pWork->clip[0] = (pWork->vert2.vz << 16) | (pWork->vert2.vx & 0xFFFF);
        pWork->clip[1] = (pWork->vert0.vz << 16) | ((u16 *)&pWork->vert0)[0];
        if (NormalClip(pWork->clip[0], pWork->clip[1], pWork->clip[2]) > 0) {
            continue;
        }
        g_WorldMapCandidateTriangles[n] = i;
        g_WorldMapCandidateTriangles[n + 1] = pTri->kind;
        n = n + 2;
    }
    return n;
}

void WorldMapProjectTriangleNormal(WorldMapPos *pPos, WorldMapPos *pOut, WorldMapPos *pNormal, u16 setIndex,
                   u16 triIndex) {
    WorldMapGroup *pEntry;
    WorldMapMesh *pMesh;
    WorldMapTriangle *pTri;
    SVECTOR *pVerts;
    MATRIX *pMat;
    VECTOR *pA = (VECTOR *)0x1F800000;
    VECTOR *pB;
    WorldMapScratch *pWork = (WorldMapScratch *)0x1F800000;
    long flag;

    pEntry = &g_WorldMapGroups[setIndex];
    pOut->x = (pPos->x >> 12) - pEntry->pos.x;
    pOut->z = pEntry->pos.z - (pPos->z >> 12);
    pMat = (MATRIX *)0x1F8000F0;
    *pMat = pEntry->mat;
    pMat->t[2] = 0;
    pMat->t[0] = 0;
    pMat->t[1] = pEntry->pos.y;
    pWork->scale.vz = WORLD_MAP_SPRITE_SET_SCALE;
    pWork->scale.vy = WORLD_MAP_SPRITE_SET_SCALE;
    pWork->scale.vx = WORLD_MAP_SPRITE_SET_SCALE;
    pB = (VECTOR *)0x1F800010;
    ScaleMatrix(pMat, pB);
    SetRotMatrix(pMat);
    SetTransMatrix(pMat);

    pMesh = pEntry->pMesh;
    pTri = pMesh->tris;
    pTri += triIndex;
    pVerts = pMesh->pVerts;
    RotTrans(&pVerts[pTri->vert[0]], pA, &flag);
    RotTrans(&pVerts[pTri->vert[1]], pB, &flag);
    RotTrans(&pVerts[pTri->vert[2]], &pWork->vert2, &flag);
    pB->vx -= pA->vx;
    pB->vy -= pA->vy;
    pB->vz -= pA->vz;
    pWork->vert2.vx -= pA->vx;
    pWork->vert2.vy -= pA->vy;
    pWork->vert2.vz -= pA->vz;
    OuterProduct0(&pWork->vert2, pB, &pWork->vert2);
    pWork->vert2.vx >>= 2;
    pWork->vert2.vy >>= 2;
    pWork->vert2.vz >>= 2;
    VectorNormal(&pWork->vert2, (VECTOR *)pNormal);
    WorldMapInterpolatePlaneHeight(pOut, (WorldMapPos *)pA, pNormal);
}

s32 WorldMapCheckTriangleEdgeSide(WorldMapPos *pPos, s32 yOffset, u16 setIndex, u16 triIndex) {
    WorldMapGroup *pEntry;
    WorldMapMesh *pMesh;
    WorldMapTriangle *pTri;
    SVECTOR *pVerts;
    MATRIX *pMat;
    VECTOR *pA = (VECTOR *)0x1F800000;
    VECTOR *pB;
    MATRIX *pLine = (MATRIX *)0x1F800110;
    VECTOR *pNormal = (VECTOR *)0x1F800030;
    VECTOR *pDst = (VECTOR *)0x1F800040;
    WorldMapScratch *pWork = (WorldMapScratch *)0x1F800000;
    long flag;
    s32 x;
    s32 y;
    s32 z;
    s32 entryZ;

    pEntry = &g_WorldMapGroups[setIndex];
    pMat = (MATRIX *)0x1F8000F0;
    *pMat = pEntry->mat;
    pMat->t[2] = 0;
    pMat->t[0] = 0;
    pMat->t[1] = pEntry->pos.y;
    pWork->scale.vz = WORLD_MAP_SPRITE_SET_SCALE;
    pWork->scale.vy = WORLD_MAP_SPRITE_SET_SCALE;
    pWork->scale.vx = WORLD_MAP_SPRITE_SET_SCALE;
    pB = (VECTOR *)0x1F800010;
    ScaleMatrix(pMat, pB);
    SetRotMatrix(pMat);
    SetTransMatrix(pMat);
    pMesh = pEntry->pMesh;
    pTri = pMesh->tris;
    pTri += triIndex;
    pVerts = pMesh->pVerts;
    RotTrans(&pVerts[pTri->vert[0]], pA, &flag);
    RotTrans(&pVerts[pTri->vert[1]], pB, &flag);
    RotTrans(&pVerts[pTri->vert[2]], &pWork->vert2, &flag);
    pB->vx -= pA->vx;
    pB->vy -= pA->vy;
    pB->vz -= pA->vz;
    pWork->vert2.vx -= pA->vx;
    pWork->vert2.vy -= pA->vy;
    pWork->vert2.vz -= pA->vz;
    OuterProduct0(&pWork->vert2, pB, &pWork->vert2);
    pWork->vert2.vx >>= 2;
    pWork->vert2.vy >>= 2;
    pWork->vert2.vz >>= 2;
    VectorNormal(&pWork->vert2, pNormal);
    x = (pPos->x >> 12) - pEntry->pos.x - pA->vx;
    pLine->m[0][0] = x;
    pLine->m[1][0] = x;
    y = (pPos->y >> 12) - pA->vy;
    pLine->m[0][1] = y;
    entryZ = pEntry->pos.z;
    z = entryZ - (pPos->z >> 12);
    pLine->m[1][1] = y - yOffset;
    z -= pWork->vert0.vz;
    pLine->m[0][2] = z;
    pLine->m[1][2] = z;
    ApplyMatrixLV(pLine, pNormal, pDst);
    return (pDst->vx ^ pDst->vy) >> 31;
}

s32 WorldMapGetTriangleClipCode(WorldMapPos *pPos, WorldMapPos *pRef, s32 setIndex, s32 triIndex) {
    WorldMapGroup *pEntry = &g_WorldMapGroups[setIndex];
    WorldMapTriangleWork *pWork = (WorldMapTriangleWork *)0x1F800000;
    WorldMapMesh *pMesh;
    WorldMapTriangle *pTri;
    SVECTOR *pVerts;
    u32 clip;

    pWork->dist.vx = (pRef->x >> 12) - pEntry->pos.x;
    pWork->dist.vz = pEntry->pos.z - (pRef->z >> 12);
    pWork->mat = pEntry->mat;
    pWork->mat.t[2] = 0;
    pWork->mat.t[0] = 0;
    pWork->mat.t[1] = pEntry->pos.y;
    pWork->vert0.vz = WORLD_MAP_SPRITE_SET_SCALE;
    pWork->vert0.vy = WORLD_MAP_SPRITE_SET_SCALE;
    pWork->vert0.vx = WORLD_MAP_SPRITE_SET_SCALE;
    ScaleMatrix(&pWork->mat, &pWork->vert0);
    SetRotMatrix(&pWork->mat);
    SetTransMatrix(&pWork->mat);
    pMesh = pEntry->pMesh;
    pTri = pMesh->tris;
    pTri += triIndex;
    pVerts = pMesh->pVerts;
    // the GTE flag reads land in the clip word retail then reuses
    gte_ldv0(&pVerts[pTri->vert[0]]);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pWork->vert0);
    gte_stflg(&clip);
    gte_ldv0(&pVerts[pTri->vert[1]]);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pWork->vert1);
    gte_stflg(&clip);
    gte_ldv0(&pVerts[pTri->vert[2]]);
    gte_mvmva(1, 0, 0, 0, 0);
    gte_stlvnl(&pWork->vert2);
    gte_stflg(&clip);
    clip = 0;
    pWork->clipWords.vx = (pWork->vert0.vz << 16) | ((u16 *)&pWork->vert0)[0];
    pWork->clipWords.vy = (pWork->vert1.vz << 16) | ((u16 *)&pWork->vert1)[0];
    pWork->clipWords.vz = (pWork->dist.vz << 16) | ((u16 *)&pWork->dist)[0];
    if (NormalClip(pWork->clipWords.vx, pWork->clipWords.vy, pWork->clipWords.vz) > 0) {
        clip |= WORLD_MAP_CLIP_PAST_EDGE01;
    }
    pWork->clipWords.vx = (pWork->vert1.vz << 16) | ((u16 *)&pWork->vert1)[0];
    pWork->clipWords.vy = (pWork->vert2.vz << 16) | ((u16 *)&pWork->vert2)[0];
    if (NormalClip(pWork->clipWords.vx, pWork->clipWords.vy, pWork->clipWords.vz) > 0) {
        clip |= WORLD_MAP_CLIP_PAST_EDGE12;
    }
    pWork->clipWords.vx = (pWork->vert2.vz << 16) | ((u16 *)&pWork->vert2)[0];
    pWork->clipWords.vy = (pWork->vert0.vz << 16) | ((u16 *)&pWork->vert0)[0];
    if (NormalClip(pWork->clipWords.vx, pWork->clipWords.vy, pWork->clipWords.vz) > 0) {
        clip |= WORLD_MAP_CLIP_PAST_EDGE02;
    }
    switch (clip) {
    case WORLD_MAP_CLIP_PAST_EDGE01 | WORLD_MAP_CLIP_PAST_EDGE12:
        pWork->clipWords.vx = ((pEntry->pos.z - (pPos->z >> 12)) << 16) | (((pPos->x >> 12) - pEntry->pos.x) & 0xFFFF);
        pWork->clipWords.vy = (pWork->vert1.vz << 16) | ((u16 *)&pWork->vert1)[0];
        if (NormalClip(pWork->clipWords.vx, pWork->clipWords.vy, pWork->clipWords.vz) != 0) {
            clip = WORLD_MAP_CLIP_PAST_EDGE01;
        }
        break;
    case WORLD_MAP_CLIP_PAST_EDGE01 | WORLD_MAP_CLIP_PAST_EDGE02:
        pWork->clipWords.vx = ((pEntry->pos.z - (pPos->z >> 12)) << 16) | (((pPos->x >> 12) - pEntry->pos.x) & 0xFFFF);
        pWork->clipWords.vy = (pWork->vert0.vz << 16) | ((u16 *)&pWork->vert0)[0];
        if (NormalClip(pWork->clipWords.vx, pWork->clipWords.vy, pWork->clipWords.vz) != 0) {
            clip = WORLD_MAP_CLIP_PAST_EDGE02;
        }
        break;
    case WORLD_MAP_CLIP_PAST_EDGE12 | WORLD_MAP_CLIP_PAST_EDGE02:
        pWork->clipWords.vx = ((pEntry->pos.z - (pPos->z >> 12)) << 16) | (((pPos->x >> 12) - pEntry->pos.x) & 0xFFFF);
        pWork->clipWords.vy = (pWork->vert2.vz << 16) | ((u16 *)&pWork->vert2)[0];
        if (NormalClip(pWork->clipWords.vx, pWork->clipWords.vy, pWork->clipWords.vz) != 0) {
            clip = WORLD_MAP_CLIP_PAST_EDGE12;
        }
        break;
    }
    pWork->clipWords.vx = pWork->vert1.vx - pWork->vert0.vx;
    pWork->clipWords.vy = 0;
    pWork->clipWords.vz = pWork->vert1.vz - pWork->vert0.vz;
    VectorNormal(&pWork->clipWords, &pWork->clipWords);
    pWork->dist.vx = pWork->vert2.vx - pWork->vert1.vx;
    pWork->dist.vy = 0;
    pWork->dist.vz = pWork->vert2.vz - pWork->vert1.vz;
    VectorNormal(&pWork->dist, &pWork->dist);
    pWork->normal.vx = pWork->vert0.vx - pWork->vert2.vx;
    pWork->normal.vy = 0;
    pWork->normal.vz = pWork->vert0.vz - pWork->vert2.vz;
    VectorNormal(&pWork->normal, &pWork->normal);
    return clip;
}

// Projects every visible actor slot through the camera, then draws the sprites
// the projection kept on screen and slews each one's turn step toward its facing.
//
// The slew stores the new step in all four arms: cc1 cross-jumps the four
// identical stores into the one `sw` retail has after the join, and that block
// boundary is what keeps the store ahead of the call's argument loads (a single
// store below the join is scheduled after them).
//
// Retail names the scratchpad addresses (D_1F800008 / D_1F800004) where the typed
// spelling folds to 8 / 4: both symbols are absolute, the linked bytes are equal,
// so judge this function with `tools/scripts/check_bin.sh world_map`.
void WorldMapDrawSlotSprites(void) {
    WorldMapSlot *pActor;
    WorldMapSpriteProjection *pProj;
    MATRIX *pMat;
    WorldMapPos *pCam;
    s32 i;
    s32 d;
    s32 v;

    pProj = (WorldMapSpriteProjection *)0x1F800000;
    i = 0;
    pCam = (WorldMapPos *)&g_WorldMapCameraTarget;
    pActor = g_WorldMapSlots;
    for (; i < WORLD_MAP_ACTOR_SLOT_COUNT; i++, pActor++) {
        if ((pActor->hidden == 0) & (pActor->pSprite != 0)) {
            pProj->delta.x = pActor->x - pCam->x;
            pProj->delta.z = pActor->z - pCam->z;
            WorldMapWrapDelta(&pProj->delta);
            ((WorldMapSpritePos *)pActor->pSprite)->x = pProj->delta.x << 4;
            ((WorldMapSpritePos *)pActor->pSprite)->z = -pProj->delta.z << 4;
            ((WorldMapSpritePos *)pActor->pSprite)->y = pActor->y << 4;
        }
    }
    pMat = &g_WorldMapViewMatrix;
    SetRotMatrix(pMat);
    SetTransMatrix(pMat);
    pActor = g_WorldMapSlots;
    for (i = 0; i < WORLD_MAP_ACTOR_SLOT_COUNT; i++, pActor++) {
        if ((pActor->hidden == 0) & (pActor->pSprite != 0)) {
            v = ((WorldMapSpritePosWhole *)pActor->pSprite)->x;
            pProj->vec.vx = v;
            v = ((WorldMapSpritePosWhole *)pActor->pSprite)->y;
            pProj->vec.vy = v;
            v = ((WorldMapSpritePosWhole *)pActor->pSprite)->z;
            pProj->vec.vz = v;
            gte_ldv0(&pProj->vec);
            gte_rtps();
            gte_stsz(&pProj->depth[i]);
        }
    }
    GfxSetBaseMatrix(&g_WorldMapViewMatrix);
    i = 0;
    pActor = g_WorldMapSlots;
    for (; i < WORLD_MAP_ACTOR_SLOT_COUNT; i++, pActor++) {
        if ((pActor->hidden == 0) & (pActor->pSprite != 0) & (pProj->depth[i] < WORLD_MAP_SPRITE_SZ_MAX)) {
            SpriteDrawFrame(pActor->pSprite, g_WorldMapRenderContext->pOt + (pProj->depth[i] >> 4));
            d = pActor->angle - pActor->work.script.facing;
            if (d < 0) {
                d += WORLD_MAP_ANGLE_FULL_TURN;
            }
            if (d < WORLD_MAP_ANGLE_HALF_TURN_BOUND) {
                if (d >= WORLD_MAP_ACTOR_TURN_STEP) {
                    d = pActor->work.script.facing + WORLD_MAP_ACTOR_TURN_STEP;
                    pActor->work.script.facing = d;
                } else {
                    d = pActor->angle;
                    pActor->work.script.facing = d;
                }
            } else {
                d -= WORLD_MAP_ANGLE_FULL_TURN;
                if (d < WORLD_MAP_ANGLE_BACKWARD_TURN_BOUND) {
                    d = pActor->work.script.facing - WORLD_MAP_ACTOR_TURN_STEP;
                    pActor->work.script.facing = d;
                } else {
                    d = pActor->angle;
                    pActor->work.script.facing = d;
                }
            }
            func_800223B0(pActor->pSprite, (d - *(u16 *)&g_WorldMapCameraRot.vy - WORLD_MAP_ANGLE_QUARTER_TURN) & WORLD_MAP_ANGLE_MASK);
            AnimScriptTick(pActor->pSprite);
        }
    }
}

// Entries of the prim-block table g_WorldMapPrimBlocks points at
#define WORLD_MAP_PRIM_BLOCK_COUNT 256

// Tile vertices in g_WorldMapCloudPositions, one path entry each
#define WORLD_MAP_CLOUD_COUNT 80

// Bit 1 of a primitive code byte: the primitive is drawn semi-transparent
#define WORLD_MAP_PRIM_CODE_SEMI_TRANS 0x2

// The 5x5 window of grid tiles this frame's tile pass fills, and the row stride of the
// level's tile-id table
#define WORLD_MAP_GRID_WINDOW 5
#define WORLD_MAP_GRID_WIDTH 9

// Halfword offset from the scratchpad base at 0x1F800000 to its clut id table
#define WORLD_MAP_SPAD_CLUT_ID_OFFSET 0x34

extern u16 g_WorldMapWaypointModelIds[];
extern u_char* g_WorldMapPrimBlocks;
extern u_char* g_WorldMapCloudPositions;
extern u16 g_WorldMapClutIds[];

// Interleaved {parent id, child id} pairs of the sprite-set parent table; the
// pairs are offsets from the level's group base and a parent of -1 ends the list
extern s16 g_WorldMapSpriteSetParentPairs[];
extern u16 g_WorldMapDriftModelIds[];
extern u16 g_WorldMapYawLayerIds[];
extern u16 g_WorldMapYawSecondLayerIds[];
extern u16 g_WorldMapRollLayerIds[];
extern u16 g_WorldMapRollSecondLayerIds[];
extern s16 g_WorldMapSpritePrimWriteIndex;
extern u_char* g_WorldMapCloudSteps;
extern s16 g_WorldMapGridTileIds[];
void WorldMapSetSpriteSetParent(s32 arg0, s32 arg1);
s32 WorldMapSetSceneLayerTPages(s32 arg0);
void WorldMapEmitGridSprites(u8* pSrc, s32 count, u32 arg2, u8* pPrim);

typedef struct {
    /* 0x0 */ s32 offset;
    /* 0x4 */ s32 count;
} WorldMapTableEntry; // Size: 0x8

// 0x10-byte cloud offset entry in the g_WorldMapCloudOffsetsX / g_WorldMapCloudOffsetsZ tables
typedef struct {
    /* 0x0 */ s32 offset;
    /* 0x4 */ s32 pad4;
    /* 0x8 */ s32 pad8;
    /* 0xC */ s32 padC;
} WorldMapCloudOffset; // Size: 0x10

// 0x10-byte cloud position built in g_WorldMapCloudPositions
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
    /* 0xC */ s32 padC;
} WorldMapCloudPosition; // Size: 0x10

// 0x8-byte entry of g_WorldMapCloudSteps and g_WorldMapWaypointHeadings
typedef struct {
    /* 0x0 */ s16 x;
    /* 0x2 */ s16 uvSet;
    /* 0x4 */ s16 z;
    /* 0x6 */ s16 pad6;
} WorldMapPathEntry; // Size: 0x8

extern WorldMapCloudOffset g_WorldMapCloudOffsetsX[];
extern WorldMapCloudOffset g_WorldMapCloudOffsetsZ[];
extern int rand(void);

// 0x20 headings of the waypoint-following model, a ring its followers read behind it.
extern WorldMapPathEntry g_WorldMapWaypointHeadings[];
extern s32 WorldMapGetTilePlaneHeight(s32 x, s32 z);
s32 WorldMapSetWaypointModelParents(s32 index);
extern s32 WorldMapGetTileDistance(WorldMapPos* p0, WorldMapPos* p1);
void WorldMapSetLayerTPages(WorldMapGroup* pLayer, u8* pSrc, s32 count, s32 abr);

void WorldMapRelocateMapEntryOffsets(void) {
    WorldMapTableEntry* pEntry;
    s32 base;
    s32 i;

    base = (s32)g_WorldMapPrimBlocks;
    pEntry = (WorldMapTableEntry*)g_WorldMapPrimBlocks;
    for (i = 0; i < WORLD_MAP_PRIM_BLOCK_COUNT; i++, pEntry++) {
        if (pEntry->offset != 0) {
            pEntry->offset += base;
        }
    }
    for (i = 0; i < WORLD_MAP_CLUT_ID_COUNT; i++) {
        g_WorldMapClutIds[i] = GetClut(0xF0, i + 0x1F0);
    }
}

// Best: 92.27% (324 bytes = retail's exact size). The ONLY delta is how
// &g_WorldMapSpritePrims is materialised: retail computes it into s0 (lui/addiu), so
// the store of HeapAlloc #1 fills the second call's delay slot (sw v0,0(s0)) and the
// later reload is `lw v1,0(s0)`; we get the assembler's `lui $at / sw v0,sym` macro
// plus a fresh `lui v1 / lw` - the same four instructions, but `li a1,1` takes the
// delay slot instead, which shifts the whole tail. Measured non-solutions, all
// 92.27: `u_char** pp = &g_WorldMapSpritePrims` (declaration initialiser AND
// assigned form), `mem_addr pp = (mem_addr)&g_...` with *(u_char**)pp, and the
// plain symbol below. The 0x200-iteration POLY_FT4 loop and the trailing 0x5000
// copy are byte-exact (the copy must be typed: memcpy of `u_char*` globals emits
// lwl/lwr and scores 60%). WorldMapAllocCloudPrimBuffers shows the identical idiom with
// g_WorldMapCloudPrims. Screen: cdk 92.21, 2.6.0 92.27, best 92.27 here - not
// a compiler miss.
void WorldMapAllocSpritePrimBuffers(void) {
    POLY_FT4* pPrim;
    s32 i;

    g_WorldMapSpritePrims[0] = HeapAlloc(0x5000, 1);
    g_WorldMapSpritePrims[1] = HeapAlloc(0x5000, 1);
    pPrim = g_WorldMapSpritePrims[0];
    for (i = 0; i < 0x200; i++, pPrim++) {
        setPolyFT4(pPrim);
        setRGB0(pPrim, 0x80, 0x80, 0x80);
        pPrim->u0 = 0;
        pPrim->v0 = 0x40;
        pPrim->u1 = 0x1F;
        pPrim->v1 = 0x40;
        pPrim->u2 = 0;
        pPrim->v2 = 0x6F;
        pPrim->u3 = 0x1F;
        pPrim->v3 = 0x6F;
        setClut(pPrim, 0xF0, 0x1FF);
        setTPage(pPrim, 0, 0, 0x380, 0x100);
    }
    memcpy(g_WorldMapSpritePrims[1], g_WorldMapSpritePrims[0], 0x5000);
}

void WorldMapFreeSpritePrimBuffers(void) {
    HeapFree(g_WorldMapSpritePrims[1]);
    HeapFree(g_WorldMapSpritePrims[0]);
}

// objdiff reads 99.97% / 644 bytes (retail's exact size, 161 insns) and the whole residual is
// splat's hi/lo inference on the clut copy's loop-back `addiu $v1,$v1,2`: it paired that
// addiu with the `lui $v1,0x1F80` above it and printed `%lo(D_1F800002)`, so the expected
// object holds imm 0 plus an R_MIPS_LO16 to the absolute scratchpad symbol and ours holds the
// literal 2 with no relocation. The linked word is 0x24030002 either way (tools/scripts/check_bin.sh
// world_map: OK). What the body needed, after every round up to 442 blamed a compiler split:
// the loop-invariant g_WorldMapRenderContext[0x1C] read hoisted into its own local (that is
// what kept g_WorldMapGridCellClipResult's address out of a sixth callee-saved register and brought the frame
// back to 0x28), `pDst[0x34 + i]` off the scratchpad base instead of `pDst = 0x1F800068`
// (retail stores at 0x68 off 0x1F800000), the origin pair read as an s16 pointer based at
// g_WorldMapGridTileRowOrigin (displacements 0 and -4, i.e. the column is the s16 below the
// row), `pEntry = pTable - (-id)` for retail's in-place `addu v0,v0,s3`, and `row = 0;` before
// the two pointer statements so the preheader emits `move s1,zero` first.
void WorldMapDrawGridSprites(void) {
    WorldMapTableEntry* pEntry;
    WorldMapTableEntry* pTable;
    s16* pRowOrigin;
    u32 otHead;
    u16* pSrc;
    u16* pDst;
    s32 row;
    s32 id;
    s32 i;

    ((SVECTOR*)0x1F800000)->vx = -0x18;
    ((SVECTOR*)0x1F800000)->vy = -0x48;
    ((SVECTOR*)0x1F800000)->vz = 0;
    ((SVECTOR*)0x1F800008)->vx = 0x18;
    ((SVECTOR*)0x1F800008)->vy = -0x48;
    ((SVECTOR*)0x1F800008)->vz = 0;
    ((SVECTOR*)0x1F800010)->vx = -0x18;
    ((SVECTOR*)0x1F800010)->vy = 0;
    ((SVECTOR*)0x1F800010)->vz = 0;
    ((SVECTOR*)0x1F800018)->vx = 0x18;
    ((SVECTOR*)0x1F800018)->vy = 0;
    ((SVECTOR*)0x1F800018)->vz = 0;
    *(MATRIX*)0x1F800028 = g_WorldMapViewMatrix;
    *(MATRIX*)0x1F800048 = g_WorldMapIdentityMatrix;
    RotMatrixZ(-g_WorldMapCameraRot.vz, (MATRIX*)0x1F800048);
    pSrc = g_WorldMapClutIds;
    pDst = (u16*)0x1F800000;
    for (i = 0; i < WORLD_MAP_CLUT_ID_COUNT; i++) {
        pDst[WORLD_MAP_SPAD_CLUT_ID_OFFSET + i] = *pSrc++;
    }
    g_WorldMapSpritePrimWriteIndex = 0;
    row = 0;
    pRowOrigin = &g_WorldMapGridOrigin.vz;
    pTable = (WorldMapTableEntry*)g_WorldMapPrimBlocks;
    for (; row < WORLD_MAP_GRID_WINDOW; row++) {
        for (i = 0; i < WORLD_MAP_GRID_WINDOW; i++) {
            if (g_WorldMapGridCellClipResult[row * WORLD_MAP_GRID_WINDOW + i] == -1) {
                continue;
            }
            // the origin pair is addressed from the row; the column is the s16 below it
            id = g_WorldMapGridTileIds[(row + pRowOrigin[0]) * WORLD_MAP_GRID_WIDTH + i + pRowOrigin[-2]];
            pEntry = (WorldMapTableEntry*)(id * sizeof(WorldMapTableEntry) + (s32)pTable);
            if (pEntry->count != 0) {
                otHead = (u32)g_WorldMapRenderContext->pOt;
                WorldMapEmitGridSprites((u8*)pEntry->offset, pEntry->count, otHead,
                              &g_WorldMapSpritePrims[g_WorldMapPrimPacketIndex][g_WorldMapSpritePrimWriteIndex]);
            }
        }
    }
}

// The vertices are bumped in the inner for's increment list, and loop 2's random
// distance is spelled with `x` instead of a scratch of its own: both are what put
// s3 = pVertex, s2 = x and s2 = loop 2's distance (the tidy spellings hand s2 to
// pVertex and land 93.98 / 392 / 98), so do not "fix" these two lines.
void WorldMapAllocCloudBuffers(void) {
    WorldMapPathEntry* pPath;
    s32 xoff;
    s32 yoff;
    s32 x;
    s32 y;
    s32 i;
    WorldMapCloudPosition* pVertex;

    g_WorldMapCloudPositions = HeapAlloc(0x500, 0);
    g_WorldMapCloudSteps = HeapAlloc(0x280, 0);
    pVertex = (WorldMapCloudPosition*)g_WorldMapCloudPositions;
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 4; x++) {
            xoff = x << 11;
            yoff = y << 11;
            for (i = 0; i < 5; i++, pVertex++) {
                pVertex->x = (g_WorldMapCloudOffsetsX[i].offset + xoff) << 12;
                pVertex->z = (g_WorldMapCloudOffsetsZ[i].offset + yoff) << 12;
                pVertex->y = ((-(rand() >> 10) << 3) - 0x200) << 12;
            }
        }
    }
    pPath = (WorldMapPathEntry*)g_WorldMapCloudSteps;
    for (i = 0; i < WORLD_MAP_CLOUD_COUNT; i++) {
        x = (rand() & 3) + 1;
        pPath->x = x * 3547;
        pPath->z = -(x << 11);
        pPath->uvSet = rand() & 1;
        pPath++;
    }
}

void WorldMapFreeCloudBuffers(void) {
    HeapFree(g_WorldMapCloudSteps);
    HeapFree(g_WorldMapCloudPositions);
}

// The array form of the extern is deliberate: it is what makes gcc materialise the
// global's ADDRESS into a callee-saved register (retail: lui/addiu into s0, store of
// HeapAlloc #1 in the second call's delay slot, reload through s0) instead of the
// assembler's lui $at / sw %lo(sym) macro. Same lever as WorldMapAllocSpritePrimBuffers above.
void WorldMapAllocCloudPrimBuffers(void) {
    POLY_FT4* pPrim;
    s32 i;
    s32 primCode;
    s32 primShade;
    s32 primLen;

    g_WorldMapCloudPrims[0] = HeapAlloc(0x2D00, 1);
    g_WorldMapCloudPrims[1] = HeapAlloc(0x2D00, 1);
    pPrim = g_WorldMapCloudPrims[0];
    // The three packet values are load-bearing locals: gcc hoists a value that is
    // assigned in the loop into a callee-saved register, which is how retail gets
    // 0x26/9/0x2C into s3/s5/s4 and a 0x30 frame; literals leave one of them as an
    // in-loop li (frame 0x28, 53%).
    primShade = 0x26;
    for (i = 0; i < 0x120; i++, pPrim++) {
        primLen = 9;
        primCode = 0x2C;
        setlen(pPrim, primLen);
        setcode(pPrim, primCode);
        setRGB0(pPrim, primShade, primShade, primShade);
        pPrim->tpage = GetTPage(0, 1, 0x3C0, 0x100);
        pPrim->clut = GetClut(0x130, 0x1FE);
        SetSemiTrans(pPrim, 1);
    }
    memcpy(g_WorldMapCloudPrims[1], g_WorldMapCloudPrims[0], 0x2D00);
}

void WorldMapFreeCloudPrimBuffers(void) {
    HeapFree(g_WorldMapCloudPrims[1]);
    HeapFree(g_WorldMapCloudPrims[0]);
}

void WorldMapMoveClouds(void) {
    WorldMapCloudPosition* pDst = (WorldMapCloudPosition*)g_WorldMapCloudPositions;
    WorldMapPathEntry* pSrc = (WorldMapPathEntry*)g_WorldMapCloudSteps;
    s32 i;

    for (i = 0; i < WORLD_MAP_CLOUD_COUNT; i++) {
        s32 x = pDst[i].x + pSrc[i].x;
        s32 y = pDst[i].z + pSrc[i].z;

        if (x > 0x1FFFFFF) {
            x -= 0x2000000;
        }
        if (x < 0) {
            x += 0x2000000;
        }
        if (y > 0x1FFFFFF) {
            y -= 0x2000000;
        }
        if (y < 0) {
            y += 0x2000000;
        }
        pDst[i].x = x;
        pDst[i].z = y;
    }
}

// Scratchpad work area of the ground renderer
typedef struct {
    /* 0x000 */ SVECTOR coarseQuads[12];  // three quads drawn near the camera
    /* 0x060 */ SVECTOR midQuads[48];  // twelve quads drawn at middle distance
    /* 0x1E0 */ u16 uv[8];
    /* 0x1F0 */ SVECTOR quad[4];
    /* 0x210 */ VECTOR camera;
    /* 0x220 */ VECTOR cameraTile;
    /* 0x230 */ u32 edge0;
    /* 0x234 */ u32 edge1;
    /* 0x238 */ u32 pad238[2];
    /* 0x240 */ VECTOR origin;
    /* 0x250 */ MATRIX tile;
    /* 0x270 */ MATRIX view;
    /* 0x290 */ MATRIX yaw;
    /* 0x2B0 */ MATRIX product;
    /* 0x2D0 */ s32 step;
    /* 0x2D4 */ s32 flag;
    /* 0x2D8 */ s32 otz;
    /* 0x2DC */ s32 sz[4];
    /* 0x2EC */ SVECTOR* pVert;
    /* 0x2F0 */ s32 primCount;
    /* 0x2F4 */ s32 quadCount;
} WorldMapGroundScratch;

extern SVECTOR g_WorldMapCloudMidVertices[];
extern SVECTOR g_WorldMapCloudCoarseVertices[];
extern u16 g_WorldMapCloudUvs[];

// Any corner inside the screen rectangle
#define WORLD_MAP_QUAD_ON_SCREEN()                                                             \
    (((xy0 & 0xFFFF) < 320 || (xy1 & 0xFFFF) < 320 || (xy2 & 0xFFFF) < 320 ||                  \
      (xy3 & 0xFFFF) < 320) &&                                                                 \
     ((xy0 >> 16) < 216 || (xy1 >> 16) < 216 || (xy2 >> 16) < 216 || (xy3 >> 16) < 216))

// Ordering table depth of the quad: the farthest of its four corners
#define WORLD_MAP_QUAD_DEPTH()                                                                 \
    if (s->sz[0] > s->sz[1]) {                                                                 \
        s->otz = s->sz[0];                                                                     \
    } else {                                                                                   \
        s->otz = s->sz[1];                                                                     \
    }                                                                                          \
    if (s->sz[2] > s->otz) {                                                                   \
        s->otz = s->sz[2];                                                                     \
    } else if (s->sz[3] > s->otz) {                                                            \
        s->otz = s->sz[3];                                                                     \
    }

// PARKED 98.44%, 3960 bytes = retail; register allocation only. From the global-alloc dump: here
// xy0-xy3 have 48 refs over 164-187 insns (priority 12800-14600), above j (6970) and pPrim (4670),
// so they take t1-t3 and t6. Retail gives them t6-t9 in declaration order, below pPrim but above
// the &s->flag pointer (3650): that fits 48 refs over the whole ~520-insn tile loop, i.e. the four
// values are live around the loop, not set afresh in each block. An in/out asm operand makes them
// live from entry, across the calls, and is far worse. k also has to outrank the reduced prim
// pointers (15200 here, about 21100 needed) to get a2. With xy pinned to t6-t9 (diagnostic only) k
// and the near block's y0 shift order are all that is left; k and l stay one variable each (split
// per block is worse). Writing the tile address as i * sizeof(T) + (s32)buf fixes one addu order.
// Ruled out: xy locals scoped to the block, nine spellings of the near block, cx/cz updated in
// place, xy as two 8-byte pairs or an array of four (they go to the stack), as unions or as long.
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc9", WorldMapDrawClouds);
#else
void WorldMapDrawClouds(void) {
    WorldMapGroundScratch* s;
    WorldMapCloudPosition* pTile;
    POLY_FT4* pPrim;
    u32 xy0;
    u32 xy1;
    u32 xy2;
    u32 xy3;
    s32 i;
    s32 j;
    s32 k;
    s32 l;
    s32 x1;
    s32 z1;
    u16 uv;

    g_WorldMapMoveCloudsCallback();
    s = (WorldMapGroundScratch*)0x1F800000;
    for (i = 0; i < 48; i++) {
        s->midQuads[i] = g_WorldMapCloudMidVertices[i];
    }
    for (i = 0; i < 12; i++) {
        s->coarseQuads[i] = g_WorldMapCloudCoarseVertices[i];
    }
    for (i = 0; i < 8; i++) {
        s->uv[i] = g_WorldMapCloudUvs[i];
    }
    s->camera.vx = g_WorldMapCameraTarget.vx & 0x1FFFFFF;
    s->camera.vz = g_WorldMapCameraTarget.vz & 0x1FFFFFF;
    s->cameraTile.vx = (g_WorldMapCameraTarget.vx >> 12) & 0x7FF;
    s->cameraTile.vz = (g_WorldMapCameraTarget.vz >> 12) & 0x7FF;
    s->tile = g_WorldMapIdentityMatrix;
    s->view = s->tile;
    s->yaw = s->tile;
    RotMatrixX((g_WorldMapCameraRot.vx + 0x400) / 8, &s->tile);
    RotMatrixY(-g_WorldMapCameraRot.vy, &s->view);
    RotMatrixY(g_WorldMapCameraRot.vy, &s->yaw);
    MulMatrix0(&s->tile, &s->view, &s->product);
    MulMatrix0(&s->yaw, &s->product, &s->tile);
    s->edge0 = (rsin(g_WorldMapCameraRot.vy - 0x169) << 16) |
               (rcos(g_WorldMapCameraRot.vy - 0x169) & 0xFFFF);
    s->edge1 = (rsin(g_WorldMapCameraRot.vy + 0x169) << 16) |
               (rcos(g_WorldMapCameraRot.vy + 0x169) & 0xFFFF);
    s->origin.vx = g_WorldMapPathFrame.eye.vx * 2 + (-rcos(g_WorldMapCameraRot.vy) >> 1);
    s->origin.vz = g_WorldMapPathFrame.eye.vz * 2 + (-rsin(g_WorldMapCameraRot.vy) >> 1);

    pPrim = g_WorldMapCloudPrims[g_WorldMapPrimPacketIndex];
    s->quadCount = 0;
    s->primCount = 0;
    for (i = 0; i < WORLD_MAP_CLOUD_COUNT; i++) {
        if (s->primCount >= 0xF1) {
            break;
        }
        pTile = (WorldMapCloudPosition*)g_WorldMapCloudPositions + i;
        k = (pTile->x - s->camera.vx) >> 12;
        l = (pTile->z - s->camera.vz) >> 12;
        if (k < -0x1000) {
            k += 0x2000;
        } else if (k >= 0x1000) {
            k -= 0x2000;
        }
        if (l < -0x1000) {
            l += 0x2000;
        } else if (l >= 0x1000) {
            l -= 0x2000;
        }
        l = -l;

        j = ((l - s->origin.vz) << 16) | ((k - s->origin.vx) & 0xFFFF);
        gte_ldsxy3(j, s->edge1, 0);
        gte_nclip();
        gte_stopz(&s->flag);
        if (s->flag > 0) {
            continue;
        }
        j = ((l - s->origin.vz) << 16) | ((k - s->origin.vx) & 0xFFFF);
        gte_ldsxy3(0, s->edge0, j);
        gte_nclip();
        gte_stopz(&s->flag);
        if (s->flag > 0) {
            continue;
        }

        s->tile.t[0] = k;
        s->tile.t[1] = ((WorldMapCloudPosition*)g_WorldMapCloudPositions)[i].y >> 12;
        s->tile.t[2] = l;
        gte_SetRotMatrixRows_gpr(&g_WorldMapViewMatrix);
        gte_ldclmv(&s->tile);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv(&s->view);
        gte_ldclmv((char*)&s->tile + 2);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv((char*)&s->view + 2);
        gte_ldclmv((char*)&s->tile + 4);
        gte_mvmva(1, 0, 3, 3, 0);
        gte_stclmv((char*)&s->view + 4);
        gte_SetTransMatrix_gpr(&g_WorldMapViewMatrix);
        gte_ldlv0(&s->tile.t[0]);
        gte_mvmva(1, 0, 0, 0, 0);
        gte_stlvnl(&s->view.t[0]);
        gte_SetRotMatrixRows_gpr(&s->view);
        gte_SetTransMatrix_gpr(&s->view);

        s->quad[0].vx = s->quad[0].vy = s->quad[0].vz = 0;
        gte_ldv0(&s->quad[0]);
        gte_rtps();
        s->step = ((WorldMapPathEntry*)g_WorldMapCloudSteps)[i].uvSet * 4;
        gte_stflg(&s->flag);
        if (s->flag & 0x7F85E000) {
            continue;
        }
        gte_stsz(&s->sz[0]);

        if (s->sz[0] >= 0x581) {
            s->pVert = s->coarseQuads;
            for (j = 0; j < 3; j++) {
                gte_ldv3c(s->pVert);
                gte_rtpt();
                uv = s->uv[s->step++];
                gte_stflg(&s->flag);
                if (!(s->flag & 0x80000000)) {
                    gte_stsxy3_val(xy0, xy1, xy2);
                    gte_ldv0(s->pVert + 3);
                    gte_rtps();
                    gte_stflg(&s->flag);
                    if (!(s->flag & 0x80000000)) {
                        gte_stsxy2_val(xy3);
                        if (WORLD_MAP_QUAD_ON_SCREEN()) {
                            gte_stsz4c(&s->sz[0]);
                            WORLD_MAP_QUAD_DEPTH();
                            if (s->otz >= 0xD01) {
                                break;
                            }
                            gte_addPrimFT4(g_WorldMapRenderContext->pOt + (s->otz >> 4), pPrim);
                            *(u32*)&pPrim->x0 = xy0;
                            *(u32*)&pPrim->x1 = xy1;
                            *(u32*)&pPrim->x2 = xy2;
                            *(u32*)&pPrim->x3 = xy3;
                            *(u16*)&pPrim->u0 = uv;
                            *(u16*)&pPrim->u1 = uv | 0x3F;
                            *(u16*)&pPrim->u2 = uv | 0x3F00;
                            *(u16*)&pPrim->u3 = uv | 0x3F3F;
                            pPrim++;
                            s->primCount++;
                            if (s->otz >= 0xB01) {
                                break;
                            }
                        }
                    }
                }
                s->pVert += 4;
                s->quadCount++;
            }
        } else if (s->sz[0] >= 0x401) {
            s->pVert = s->midQuads;
            for (j = 0; j < 3; j++) {
                for (k = 0; k < 4; k++) {
                    gte_ldv3c(s->pVert);
                    gte_rtpt();
                    uv = s->uv[j + s->step] + ((k & 2) << 12) + ((k & 1) << 5);
                    gte_stflg(&s->flag);
                    if (!(s->flag & 0x80000000)) {
                        gte_stsxy3_val(xy0, xy1, xy2);
                        gte_ldv0(s->pVert + 3);
                        gte_rtps();
                        gte_stflg(&s->flag);
                        if (!(s->flag & 0x80000000)) {
                            gte_stsxy2_val(xy3);
                            if (WORLD_MAP_QUAD_ON_SCREEN()) {
                                gte_stsz4c(&s->sz[0]);
                                WORLD_MAP_QUAD_DEPTH();
                                gte_addPrimFT4(g_WorldMapRenderContext->pOt + (s->otz >> 4), pPrim);
                                *(u32*)&pPrim->x0 = xy0;
                                *(u32*)&pPrim->x1 = xy1;
                                *(u32*)&pPrim->x2 = xy2;
                                *(u32*)&pPrim->x3 = xy3;
                                *(u16*)&pPrim->u0 = uv;
                                *(u16*)&pPrim->u1 = uv | 0x1F;
                                *(u16*)&pPrim->u2 = uv | 0x1F00;
                                *(u16*)&pPrim->u3 = uv | 0x1F1F;
                                pPrim++;
                                s->primCount++;
                            }
                        }
                    }
                    s->pVert += 4;
                    s->quadCount++;
                }
            }
        } else {
            for (j = 0; j < 3; j++) {
                s16 x0 = s->coarseQuads[0].vx;
                s16 z0 = s->coarseQuads[0].vz;
                s16 y0 = s->coarseQuads[0].vy;

                s->quad[0].vx = s->quad[2].vx = x0;
                s->quad[0].vz = s->quad[1].vz = z0;
                k = x0 + 0x180;
                l = z0 - 0x180;
                s->quad[1].vx = s->quad[3].vx = k;
                s->quad[2].vz = s->quad[3].vz = l;
                s->quad[0].vy = s->quad[1].vy = s->quad[2].vy = s->quad[3].vy = y0 - j * 8;
                gte_ldv0(&s->quad[0]);
                gte_rtps();
                gte_stflg(&s->flag);
                if (s->flag & 0x7F85E000) {
                    continue;
                }
                gte_ldv3c(&s->quad[1]);
                gte_rtpt();
                gte_stflg(&s->flag);
                if (s->flag & 0x7F85E000) {
                    continue;
                }
                for (k = 0; k < 4; k++) {
                    for (l = 0; l < 4; l++) {
                        s16 cx = s->coarseQuads[0].vx + l * 0x60;
                        s16 cz = s->coarseQuads[0].vz - k * 0x60;

                        x1 = cx + 0x60;
                        z1 = cz - 0x60;
                        s->quad[0].vx = s->quad[2].vx = cx;
                        s->quad[0].vz = s->quad[1].vz = cz;
                        s->quad[1].vx = s->quad[3].vx = x1;
                        s->quad[2].vz = s->quad[3].vz = z1;
                        gte_ldv3c(&s->quad[0]);
                        gte_rtpt();
                        uv = s->uv[j + s->step] + ((k << 12) + (l << 4));
                        gte_stflg(&s->flag);
                        if (!(s->flag & 0x7F85E000)) {
                            gte_stsxy3_val(xy0, xy1, xy2);
                            gte_ldv0(&s->quad[3]);
                            gte_rtps();
                            gte_stflg(&s->flag);
                            if (!(s->flag & 0x7F85E000)) {
                                gte_stsxy2_val(xy3);
                                if (WORLD_MAP_QUAD_ON_SCREEN()) {
                                    gte_stsz4c(&s->sz[0]);
                                    WORLD_MAP_QUAD_DEPTH();
                                    gte_addPrimFT4(g_WorldMapRenderContext->pOt + (s->otz >> 4), pPrim);
                                    *(u32*)&pPrim->x0 = xy0;
                                    *(u32*)&pPrim->x1 = xy1;
                                    *(u32*)&pPrim->x2 = xy2;
                                    *(u32*)&pPrim->x3 = xy3;
                                    *(u16*)&pPrim->u0 = uv;
                                    *(u16*)&pPrim->u1 = uv | 0xF;
                                    *(u16*)&pPrim->u2 = uv | 0xF00;
                                    *(u16*)&pPrim->u3 = uv | 0xF0F;
                                    pPrim++;
                                    s->primCount++;
                                }
                            }
                        }
                        s->quadCount++;
                    }
                }
            }
        }
    }
}
#endif

s32 WorldMapInitSlotAngleStep8(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];

    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.step0 = 8;
    return 1;
}

s32 WorldMapUpdateSlotRotationMatrices(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];
    SVECTOR* pVec0 = (SVECTOR*)0x1F8000A0;
    SVECTOR* pVec1 = (SVECTOR*)0x1F8000A8;
    WorldMapGroup* pLayers;
    u16 angle;

    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pLayers = g_WorldMapGroups;
    pVec1->vx = 0;
    pVec0->vx = 0;
    pVec0->vy = pLayers[12].rot.vy;
    pVec1->vy = pLayers[14].rot.vy;
    angle = pSlot->work.spin.angle0;
    pVec1->vz = angle;
    pVec0->vz = angle;
    RotMatrix(pVec0, &pLayers[12].mat);
    RotMatrix(pVec1, &pLayers[14].mat);
    return 1;
}

s32 WorldMapInitSceneLayerRollStep(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];

    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.step0 = 8;
    return 1;
}

s32 WorldMapUpdateSceneLayerRollMatrices(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];
    WorldMapGroup* pLayers = g_WorldMapGroups;
    s32 entryIndex = g_WorldMapLevelIndex * 2;
    s32 index1 = g_WorldMapRollLayerIds[entryIndex];
    s32 index2 = g_WorldMapRollSecondLayerIds[entryIndex];
    SVECTOR* pVec0 = (SVECTOR*)0x1F8000A0;
    SVECTOR* pVec1 = (SVECTOR*)0x1F8000A8;
    WorldMapGroup* pLayer1;
    WorldMapGroup* pLayer2;
    u16 angle;
    long tmp[2]; // unused: reproduces retail's 0x20-byte stack frame

    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pLayer1 = &pLayers[index1];
    pVec1->vx = 0;
    pVec0->vx = 0;
    pVec0->vy = pLayer1->rot.vy;
    pLayer2 = &pLayers[index2];
    pVec1->vy = pLayer2->rot.vy;
    angle = pSlot->work.spin.angle0;
    pVec1->vz = angle;
    pVec0->vz = angle;
    RotMatrix(pVec0, &pLayer1->mat);
    RotMatrix(pVec1, &pLayer2->mat);
    return 1;
}

void WorldMapSetLayerTPages(WorldMapGroup* pLayer, u8* pSrc, s32 count, s32 abr) {
    long tmp[2]; // unused: reproduces retail's 0x30-byte stack frame
    POLY_FT4* pPrim;
    s32 rows = count;
    s32 tpageAbr = abr;
    s32 i = 0;

    if (rows > 0) {
        pPrim = (POLY_FT4*)pSrc;
        do {
            pPrim->tpage = GetTPage(0, tpageAbr, 0x1A0, 0xA0);
            pPrim->code |= WORLD_MAP_PRIM_CODE_SEMI_TRANS;
            pPrim++;
        } while (++i < rows);
    }
    memcpy(pLayer->pPackets[1], pLayer->pPackets[0], rows * sizeof(POLY_FT4));
}

s32 WorldMapInitSceneLayerYawStep(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];

    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.step0 = 0x10;
    WorldMapSetSceneLayerTPages(index);
    return 1;
}

s32 WorldMapSetSceneLayerTPages(s32 index) {
    WorldMapGroup* pLayers = g_WorldMapGroups;
    WorldMapGroup* pLayer1;
    WorldMapGroup* pLayer2;
    s32 entryIndex;
    long tmp[2]; // unused: reproduces retail's 0x10-byte stack slot

    entryIndex = g_WorldMapLevelIndex * 2;
    pLayer1 = &pLayers[g_WorldMapYawLayerIds[entryIndex]];
    pLayer2 = &pLayers[g_WorldMapYawSecondLayerIds[entryIndex]];
    WorldMapSetLayerTPages(pLayer1, pLayer1->pPackets[0], ((u16*)pLayer1->pModel)[2], 3);
    WorldMapSetLayerTPages(pLayer2, pLayer2->pPackets[0], ((u16*)pLayer2->pModel)[2], 3);
    return 1;
}

s32 WorldMapUpdateSceneLayerYawMatrices(s32 index) {
    WorldMapSlot* pSlot = &g_WorldMapSlots[index];
    WorldMapGroup* pLayers = g_WorldMapGroups;
    s32 entryIndex = g_WorldMapLevelIndex * 2;
    s32 index1 = g_WorldMapYawLayerIds[entryIndex];
    s32 index2 = g_WorldMapYawSecondLayerIds[entryIndex];
    SVECTOR* pVec0 = (SVECTOR*)0x1F8000A0;
    SVECTOR* pVec1 = (SVECTOR*)0x1F8000A8;
    WorldMapGroup* pLayer1 = &pLayers[index1];
    WorldMapGroup* pLayer2;
    u16 angle;
    long tmp[2]; // unused: reproduces retail's 0x20-byte stack frame

    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pVec1->vz = 0;
    pVec0->vz = 0;
    pVec1->vx = 0;
    pVec0->vx = 0;
    angle = pSlot->work.spin.angle0;
    pVec1->vy = angle;
    pVec0->vy = angle;
    pLayer2 = &pLayers[index2];
    RotMatrix(pVec0, &pLayer1->mat);
    RotMatrix(pVec1, &pLayer2->mat);
    return 1;
}

void WorldMapBuildBasisMatrix(VECTOR* pVec, VECTOR* pWork, MATRIX* pMat) {
    pWork->vz = 0;
    pWork->vx = 0;
    pWork->vy = 0x1000;
    OuterProduct12(pWork, pVec, pWork);
    VectorNormal(pWork, pWork);
    pMat->m[0][0] = pWork->vx;
    pMat->m[0][1] = pWork->vy;
    pMat->m[0][2] = pWork->vz;
    OuterProduct12(pVec, pWork, pWork);
    VectorNormal(pWork, pWork);
    pMat->m[1][0] = pWork->vx;
    pMat->m[1][1] = pWork->vy;
    pMat->m[1][2] = pWork->vz;
    pMat->m[2][0] = pVec->vx;
    pMat->m[2][1] = pVec->vy;
    pMat->m[2][2] = pVec->vz;
    TransposeMatrix(pMat, pMat);
}

s32 WorldMapInitWaypointSlot(s32 index) {
    WorldMapSlot* pSlot;
    WorldMapGroup* pLayer;
    WorldMapPos* pPos;
    s32 tileIndex;
    s32 dist;
    s32 i;

    tileIndex = g_WorldMapWaypointModelIds[g_WorldMapLevelIndex];
    WorldMapSetWaypointModelParents(index);
    pSlot = &g_WorldMapSlots[index];
    pPos = (WorldMapPos*)0x1F800000;
    pSlot->moveSpeed = 0x4000;
    pLayer = &g_WorldMapGroups[tileIndex];
    pSlot->state = 0;
    if (g_GameState.fieldScriptMemory[0] < 0xCD) {
        pSlot->x = 0xD80000;
        pSlot->z = 0x7280000;
        pLayer->mat = g_WorldMapIdentityMatrix;
        pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
    } else {
        if (g_GameState.playerSlotInitCount == 0) {
            g_GameState.playerSlotInitCount++;
            pSlot->work.waypoint.index = 0;
            pSlot->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] << 12;
            pSlot->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] << 12;
            pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        } else {
            pSlot->work.waypoint.index = g_GameState.playerTileIndex;
            pSlot->x = g_GameState.playerMapPosX << 12;
            pSlot->z = g_GameState.playerMapPosZ << 12;
            pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        }
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] << 12;
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] << 12;
        dist = abs(WorldMapGetTileDistance(&pSlot->x, pPos));
        if (dist < 8) {
            pSlot->work.waypoint.index = (pSlot->work.waypoint.index + 1) & 7;
        }
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] - (pSlot->x >> 12);
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] - (pSlot->z >> 12);
        pPos->y = 0;
        WorldMapWrapDeltaScaled(pPos);
        VectorNormal((VECTOR*)pPos, (VECTOR*)pPos);
        for (i = 0; i < 32; i++) {
            g_WorldMapWaypointHeadings[i].x = pPos->x;
            g_WorldMapWaypointHeadings[i].z = pPos->z;
        }
        pSlot->work.waypoint.headingReadIndex = 1;
        pSlot->work.waypoint.headingWriteIndex = 0;
        pSlot->dirX = g_WorldMapWaypointHeadings[1].x;
        pSlot->dirZ = g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingReadIndex].z;
        pSlot->dirY = 0;
    }
    return 1;
}

s32 WorldMapSetWaypointModelParents(s32 index) {
    s32 value = g_WorldMapWaypointModelIds[g_WorldMapLevelIndex];

    WorldMapSetSpriteSetParent(value, value - 4);
    WorldMapSetSpriteSetParent(value, value - 3);
    WorldMapSetSpriteSetParent(value, value - 2);
    WorldMapSetSpriteSetParent(value, value - 1);
    return 1;
}

void WorldMapWrapPosition(WorldMapPos* p);
void WorldMapExtractRotationFromMatrix(MATRIX* pMtx, SVECTOR* pRot);

// 99.92% and byte-identical (check_bin OK): the two differing rows are splat's
// symbol names for the scratchpad addends (expected/ holds `addiu s0,s4,%lo(D_1F800150)`
// where this body folds the same 0x150 into the immediate), and naming the symbols in C
// costs a `lui`+`addiu` each. Two spellings here are load-bearing: the pPos assignment
// comes first (that alone took the body from 96.81 to 99.75 by letting retail's `lui s4`
// and the g_WorldMapSlots load sit in the prologue, and it is what leaves v0 live for the
// branch-delay `addu s2`), and the sprite-group call passes its scratchpad address as
// `(u32)pPos | 0xA0` because retail encodes `ori a1,s4,0xA0` there.
s32 WorldMapUpdateWaypointSlot(s32 index) {
    WorldMapSlot* pSlot;
    WorldMapGroup* pLayer;
    WorldMapPos* pPos;
    WorldMapPos* pSlotPos;
    SVECTOR* pRot;
    s32 tileIndex;
    s32 tileDist;
    s32 dist;

    pPos = (WorldMapPos*)0x1F800000;
    tileIndex = g_WorldMapWaypointModelIds[g_WorldMapLevelIndex];
    pSlot = &g_WorldMapSlots[index];
    pLayer = &g_WorldMapGroups[tileIndex];
    if (g_GameState.fieldScriptMemory[0] < 0xCD) {
        pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        pLayer->pos.x = pSlot->x >> 12;
        pLayer->pos.y = pSlot->y >> 12;
        pLayer->pos.z = pSlot->z >> 12;
    } else {
        pSlotPos = (WorldMapPos*)&pSlot->x;
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] << 12;
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] << 12;
        tileDist = WorldMapGetTileDistance(pSlotPos, pPos);
        if (tileDist < 0) {
            tileDist = -tileDist;
        }
        if (tileDist < 8) {
            pSlot->work.waypoint.index = (pSlot->work.waypoint.index + 1) & 7;
        }
        pPos->x = g_WorldMapWaypointTileX[pSlot->work.waypoint.index] - (pSlot->x >> 12);
        pPos->z = g_WorldMapWaypointTileZ[pSlot->work.waypoint.index] - (pSlot->z >> 12);
        pPos->y = 0;
        WorldMapWrapDeltaScaled(pPos);
        VectorNormal((VECTOR*)pPos, (VECTOR*)pPos);
        pSlot->dirX = ((pPos->x + pSlot->dirX * 63) << 6) >> 12;
        pSlot->dirZ = ((pPos->z + pSlot->dirZ * 63) << 6) >> 12;
        VectorNormal((VECTOR*)&pSlot->dirX, (VECTOR*)&pSlot->dirX);
        g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingWriteIndex].x = pSlot->dirX;
        g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingWriteIndex].z = pSlot->dirZ;
        pSlot->work.waypoint.headingWriteIndex = (pSlot->work.waypoint.headingWriteIndex + 1) & 0x1F;
        pPos->x = pSlot->dirX;
        pPos->y = pSlot->dirY;
        pPos->z = -pSlot->dirZ;
        WorldMapBuildBasisMatrix((VECTOR*)pPos, (VECTOR*)0x1F800010, (MATRIX*)0x1F8000F0);
        pLayer->mat = *(MATRIX*)0x1F8000F0;
        pSlot->x += g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingReadIndex].x * ((s16)pSlot->moveSpeed >> 12);
        pSlot->z += g_WorldMapWaypointHeadings[pSlot->work.waypoint.headingReadIndex].z * ((s16)pSlot->moveSpeed >> 12);
        pSlot->work.waypoint.headingReadIndex = (pSlot->work.waypoint.headingReadIndex + 1) & 0x1F;
        WorldMapWrapPosition(pSlotPos);
        pSlot->y = WorldMapGetTilePlaneHeight(pSlot->x, pSlot->z);
        pLayer->pos.x = pSlot->x >> 12;
        pLayer->pos.y = pSlot->y >> 12;
        pLayer->pos.z = pSlot->z >> 12;
        pPos->x = *(u16*)&g_GameState.scriptPosX - (pSlot->x >> 12);
        pPos->z = *(u16*)&g_GameState.scriptPosZ - (pSlot->z >> 12);
        pPos->y = g_GameState.scriptPosY;
        WorldMapWrapDeltaScaled(pPos);
        dist = SquareRoot0(pPos->x * pPos->x + pPos->z * pPos->z);
        if (dist < 0x100 && pPos->y >= -0xBF) {
            pSlot->moveSpeed = 0;
        } else if (dist < 0x300 && pPos->y >= -0xBF) {
            pSlot->moveSpeed -= 0x100;
            if ((s16)pSlot->moveSpeed < 0) {
                pSlot->moveSpeed = 0;
            }
        } else {
            pSlot->moveSpeed += 0x200;
            if ((s16)pSlot->moveSpeed > 0x4000) {
                pSlot->moveSpeed = 0x4000;
            }
        }
        if ((s16)pSlot->moveSpeed >= 0x1001) {
            pRot = (SVECTOR*)((u8*)pPos + 0xA0);
            pRot->vx = pLayer->pos.x;
            pRot->vy = pLayer->pos.y;
            pRot->vz = pLayer->pos.z;
            TransposeMatrix(&pLayer->mat, (MATRIX*)((u8*)pPos + 0x150));
            WorldMapExtractRotationFromMatrix((MATRIX*)((u8*)pPos + 0x150), (SVECTOR*)((u8*)pPos + 0xA8));
            // the scratchpad's low half is zero, so `|` is the offset retail encodes with ori
            WorldMapInitSpriteGroupSprites(0x13, (SVECTOR*)((u32)pPos | 0xA0), (SVECTOR*)((u8*)pPos + 0xA8));
        } else {
            WorldMapDeactivateSpriteGroup(0x13);
        }
    }
    g_GameState.playerMapPosX = pSlot->x >> 12;
    g_GameState.playerMapPosZ = pSlot->z >> 12;
    g_GameState.playerTileIndex = pSlot->work.waypoint.index;
    pPos->x = pSlot->x;
    pPos->y = pSlot->y + 0x30000;
    pPos->z = pSlot->z;
    WorldMapQueueZoneEntry(index, (s32*)pPos, 0x80, 0xB0);
    return 1;
}

s32 WorldMapInitDriftModelSlot(s32 index) {
    WorldMapSlot* pSlot;

    WorldMapSetDriftModelParents();
    pSlot = &g_WorldMapSlots[index];
    pSlot->work.spin.step0 = 4;
    pSlot->state = 0;
    pSlot->work.spin.angle0 = 0;
    pSlot->work.spin.angle1 = 0;
    pSlot->work.spin.step1 = 0xC;
    if (g_GameState.playerPlaced == 0) {
        g_GameState.playerPlaced++;
        pSlot->x = 0;
        pSlot->y = 0xFFD80000;
        pSlot->z = 0x4800000;
    } else {
        s32 mapX = *(s16*)&g_GameState.mapPosX;
        u32 fracX = g_GameState.mapPosXFraction;

        pSlot->y = 0xFFD80000;
        pSlot->x = mapX * 0x1000 + fracX;
        pSlot->z = *(s16*)&g_GameState.mapPosZ * 0x1000 + g_GameState.mapPosZFraction;
    }
    pSlot->dirZ = 0xB50;
    pSlot->dirX = 0xB50;
    pSlot->dirY = 0;
    pSlot->moveSpeed = 1;
    g_GameState.mapPosXFraction = pSlot->x;
    g_GameState.mapPosX = pSlot->x >> 12;
    g_GameState.mapPosZFraction = pSlot->z;
    g_GameState.mapPosZ = pSlot->z >> 12;
    return 1;
}

s32 WorldMapSetDriftModelParents(void) {
    s32 base = g_WorldMapDriftModelIds[g_WorldMapLevelIndex];
    s32 i = 0;

    while (g_WorldMapSpriteSetParentPairs[i * 2] != -1) {
        WorldMapSetSpriteSetParent(base + g_WorldMapSpriteSetParentPairs[i * 2], base + g_WorldMapSpriteSetParentPairs[i * 2 + 1]);
        i++;
    }
    return 1;
}

// Four-word position quad copied whole out of the scratchpad
s32 WorldMapUpdateDriftModelSlot(s32 index) {
    WorldMapSlot* pSlot;
    WorldMapGroup* pEntries;
    WorldMapGroup* pParent;
    WorldMapGroup* pEntry;
    WorldMapPos* pPos;
    WorldMapPos* pSlotPos;
    SVECTOR* pRot;
    s32 tileIndex;
    s32 dist;

    pSlot = &g_WorldMapSlots[index];
    tileIndex = g_WorldMapDriftModelIds[g_WorldMapLevelIndex];
    pSlot->work.spin.angle0 = (pSlot->work.spin.angle0 + pSlot->work.spin.step0) & WORLD_MAP_ANGLE_MASK;
    pSlot->work.spin.angle1 = (pSlot->work.spin.angle1 + pSlot->work.spin.step1) & WORLD_MAP_ANGLE_MASK;
    // the two Y-rotation source vectors, in scratchpad
    pRot = (SVECTOR*)0x1F8000A0;
    pRot[0].vz = 0;
    pRot[0].vx = 0;
    pRot[0].vy = pSlot->work.spin.angle0;
    pRot[1].vz = 0;
    pRot[1].vx = 0;
    pRot[1].vy = pSlot->work.spin.angle1;
    RotMatrixYXZ(pRot, (MATRIX*)0x1F8000F0);
    RotMatrixYXZ(pRot + 1, (MATRIX*)0x1F800110);
    // the global is re-read per copy run: one pointer local makes gcc CSE the load
    // and hand the base to a register retail does not use
    pEntries = (WorldMapGroup*)(tileIndex * sizeof(WorldMapGroup) + (u32)g_WorldMapGroups);
    pEntries[5].mat = *(MATRIX*)0x1F8000F0;
    pParent = (WorldMapGroup*)(tileIndex * sizeof(WorldMapGroup) + (u32)g_WorldMapGroups);
    pParent[3].mat = *(MATRIX*)0x1F800110;
    pParent[2].mat = pParent[3].mat;
    pParent[1].mat = pParent[2].mat;
    pParent[0].mat = pParent[1].mat;
    pPos = (WorldMapPos*)0x1F800000;
    pPos->x = *(u16*)&g_GameState.scriptPosX - (pSlot->x >> 12);
    pPos->z = *(u16*)&g_GameState.scriptPosZ - (pSlot->z >> 12);
    pPos->y = g_GameState.scriptPosY;
    WorldMapWrapDeltaScaled(pPos);
    dist = SquareRoot0(pPos->x * pPos->x + pPos->z * pPos->z);
    if (dist < 0x300 && pPos->y < -0x240) {
        pSlot->moveSpeed = 0;
    } else {
        pSlot->moveSpeed = 1;
    }
    pSlotPos = (WorldMapPos*)&pSlot->x;
    pSlot->x += pSlot->dirX * (s16)pSlot->moveSpeed;
    pSlot->z += pSlot->dirZ * (s16)pSlot->moveSpeed;
    WorldMapWrapPosition(pSlotPos);
    pPos->x = pSlot->x >> 12;
    pPos->y = pSlot->y >> 12;
    pPos->z = pSlot->z >> 12;
    pEntry = (WorldMapGroup*)(tileIndex * sizeof(WorldMapGroup) + (u32)g_WorldMapGroups);
    pEntry[12].pos = *(WorldMapVec*)pPos;
    WorldMapQueueZoneEntry(index, (s32*)pSlotPos, 0x180, 0xC0);
    g_GameState.mapPosXFraction = pSlot->x;
    g_GameState.mapPosX = pSlot->x >> 12;
    g_GameState.mapPosZFraction = pSlot->z;
    g_GameState.mapPosZ = pSlot->z >> 12;
    return 1;
}

extern u16 g_WorldMapLevelSpriteSetIdsHeightOffset[];
extern u16 g_WorldMapLevelSpriteSetIds[];
extern s16 g_WorldMapSpriteSetIds[];
extern void* SpriteAllocFromAnimFile(void* pArg0, s16 arg1, s16 arg2, s16 arg3, s16 arg4, s16 arg5);
extern void SpritePlayAnimation(void* pSprite, s32 arg1);
extern void SpriteSetScale(void* pSprite, s16 scale);
extern void WorldMapUpdateTrailEntries(void);

#define WORLD_MAP_PRIM_TEMPLATE_COUNT 0x100
#define WORLD_MAP_PRIM_TEMPLATE_POOL_SIZE (WORLD_MAP_PRIM_TEMPLATE_COUNT * sizeof(POLY_FT4))
#define WORLD_MAP_PRIM_TAG_LEN 9 // a POLY_FT4's packet length in words past its tag

// A POLY_FT4's primitive code byte.
#define WORLD_MAP_PRIM_CODE_POLY_FT4 0x2C

// The tpage word of the sheet the trail prims are textured from, as GetTPage(1, 0, 0x340,
// 0x100) packs it; the sprite's two ABR bits are added as flags << 5.
#define WORLD_MAP_TRAIL_TPAGE 0x9D

// The VRAM page and clut the prim templates sample: an 8-bit page at (0x340, 0x100),
// the same sheet WORLD_MAP_TRAIL_TPAGE packs and WorldMapSetupPrimTemplates in misc4.c
// points its prims at.
#define WORLD_MAP_PRIM_TPAGE_X 0x340
#define WORLD_MAP_PRIM_TPAGE_Y 0x100
#define WORLD_MAP_PRIM_CLUT_X 0x100
#define WORLD_MAP_PRIM_CLUT_Y 0x1FF
#define WORLD_MAP_SPRITE_COUNT 512
#define WORLD_MAP_SPRITES_PER_GROUP 8
#define WORLD_MAP_TRAIL_ENTRY_COUNT 256

// g_WorldMapSpriteSetIds is a list of sprite set ids closed by this value, so the first
// id is tested against it before the walk.
#define WORLD_MAP_SPRITE_SET_ID_END (-1)

// g_WorldMapGroups is indexed by sprite set id; this is the scene layer the party
// actor's own slot drives - its position is copied there and it is hidden with the actor.
#define WORLD_MAP_PLAYER_SCENE_LAYER 0x45

// How far above the scene layer's position the "with height offset" placement puts the
// slot: 64 world units, in 12.12 fixed point.
#define WORLD_MAP_ACTOR_POS_HEIGHT_OFFSET 0x40000

// The slot machine states these enter and update handlers hand back, each as the slot's next
// state: WorldMapUpdateSlots (misc15.c) switches on them, and the level slot tables pair an
// enter handler with an update handler. State 0 runs the enter handler once, which is the state
// these handlers leave on the slot while they run; state 1 runs the slot's update handler every
// frame; state 2 counts stateTimer down and falls back to state 1 (misc15.c's
// WorldMapSetSlotWaitFrames is what arms it); state 3 does nothing further, which is what the
// no-op pair WorldMapIdleSlotEnter/Update returns.
#define WORLD_MAP_SLOT_STATE_ENTER 0
#define WORLD_MAP_SLOT_STATE_UPDATE 1
#define WORLD_MAP_SLOT_STATE_WAIT 2
#define WORLD_MAP_SLOT_STATE_IDLE 3

// Bits of WorldMapSprite.flags, tested by WorldMapEmitSpriteTrailEntries.
#define WORLD_MAP_SPRITE_FLAG_ACTIVE 0x80 // the slot is in use; cleared once the life timer runs out
#define WORLD_MAP_SPRITE_FLAG_LIFE_TIMER 0x10 // the lifeTimer pair counts down and clears ACTIVE at zero
#define WORLD_MAP_SPRITE_FLAG_TRAIL_START_FLAT 0x20 // trailStartSpread gets no vertical component
#define WORLD_MAP_SPRITE_FLAG_TRAIL_END_FLAT 0x40 // trailEndSpread gets no vertical component
#define WORLD_MAP_SPRITE_FLAG_TRAIL_START_SPREAD_UNRANDOMIZED 0x4 // trailStartSpread is used as-is, not rand() % it
#define WORLD_MAP_SPRITE_FLAG_TRAIL_END_SPREAD_UNRANDOMIZED 0x8 // the same for trailEndSpread

// The two flag bits the trail prim's ABR field is filled from.
#define WORLD_MAP_SPRITE_ABR_MASK 0x3

// Where the party actor's sprite sheet sits in VRAM: SpriteAllocFromAnimFile's first four
// arguments are the sheet's clut (x, y) and its texture (x, y) - the field unit's own callers
// pass texX/texY in the last two slots. The fifth argument, 0x40, is left literal: nothing in
// this unit shows what it is.
#define WORLD_MAP_PLAYER_SPRITE_CLUT_X 0x100
#define WORLD_MAP_PLAYER_SPRITE_CLUT_Y 0x1E0
#define WORLD_MAP_PLAYER_SPRITE_TEX_X 0x140
#define WORLD_MAP_PLAYER_SPRITE_TEX_Y 0x100

// The scale the party actor's sprite is drawn at, 12.12 fixed point: 1.5. A sprite straight
// out of SpriteAllocFromAnimFile is at 0x1000.
#define WORLD_MAP_PLAYER_SPRITE_SCALE 0x1800

// World units the party actor advances per frame; WorldMapMoveActorTowardTarget (misc11.c)
// halves it for the step.
#define WORLD_MAP_PLAYER_MOVE_SPEED 8

typedef struct {
    /* 0x0 */ s32 w[4];
} Block16; // Size: 0x10

typedef struct {
    /* 0x00 */ WorldMapVec vec;
    /* 0x10 */ u16 angle;
    /* 0x12 */ u16 pad12;
} WorldMapTrail; // Size: 0x14

typedef union {
    /* 0x0 */ s32 flags;
    /* 0x0 */ struct {
        /* 0x0 */ u16 count;
        /* 0x2 */ s16 active;
    } status;
} WorldMapTrailFlags; // Size: 0x4

typedef struct {
    /* 0x00 */ s16 spriteIndex;
    /* 0x02 */ s16 angle;
    /* 0x04 */ WorldMapTrailFlags trailFlags;
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ s32 z;
    /* 0x14 */ undefined32 pad14;
    /* 0x18 */ s32 velX;
    /* 0x1C */ s32 velY;
    /* 0x20 */ s32 velZ;
    /* 0x24 */ undefined32 pad24;
    /* 0x28 */ s32 accelX;
    /* 0x2C */ s32 accelY;
    /* 0x30 */ s32 accelZ;
    /* 0x34 */ undefined32 pad34;
    /* 0x38 */ u16 scaleX;
    /* 0x3A */ u16 scaleY;
    /* 0x3C */ u16 scaleStepX;
    /* 0x3E */ u16 scaleStepY;
    /* 0x40 */ s32 color;
    /* 0x44 */ s32 colorStep; // one signed 8-bit step per colour plane
    /* 0x48 */ u16 tpage; // ABR field taken from the sprite's flags, copied into the prim's tpage
    /* 0x4A */ undefined16 pad4A;
} WorldMapTrailEntry; // Size: 0x4C

typedef struct {
    /* 0x00 */ u32 lifeTimerInit; // what lifeTimer is armed with when the slot is claimed
    /* 0x04 */ u32 lifeTimer;
    /* 0x08 */ s16 maxCount;
    /* 0x0A */ s16 count;
    /* 0x0C */ s16 trailCount;
    /* 0x0E */ s16 trailActive;
    /* 0x10 */ u16 interval;
    /* 0x12 */ s16 timer;
    /* 0x14 */ s16 x;
    /* 0x16 */ s16 y;
    /* 0x18 */ s16 z;
    /* 0x1A */ undefined16 pad1A;
    /* 0x1C */ u16 rotX;
    /* 0x1E */ u16 rotY;
    /* 0x20 */ u16 rotZ;
    /* 0x22 */ undefined16 pad22;
    /* 0x24 */ SVECTOR trailStart; // local point a trail is emitted from; rotated by rot, added to x/y/z
    /* 0x2C */ SVECTOR trailEnd; // local point a trail heads for; (trailEnd - trailStart) is its direction
    /* 0x34 */ s32 speed;
    /* 0x38 */ s16 accelX;
    /* 0x3A */ s16 accelY;
    /* 0x3C */ s16 accelZ;
    /* 0x3E */ undefined16 pad3E;
    /* 0x40 */ u16 trailStartSpread; // random spread of trailStart; WORLD_MAP_SPRITE_FLAG_TRAIL_START_SPREAD_UNRANDOMIZED uses it unrandomized
    /* 0x42 */ u16 trailEndSpread; // random spread of trailEnd; WORLD_MAP_SPRITE_FLAG_TRAIL_END_SPREAD_UNRANDOMIZED uses it unrandomized
    /* 0x44 */ u32 scale;
    /* 0x48 */ u32 scaleStep;
    /* 0x4C */ u8 color[0x3];
    /* 0x4F */ u8 flags;
    /* 0x50 */ u32 colorStep;
} WorldMapSprite; // Size: 0x54

// g_WorldMapSpriteGroups holds WORLD_MAP_SPRITES_PER_GROUP sprites per group
// (0x2A0 = 8 * 0x54).
typedef struct {
    /* 0x000 */ WorldMapSprite sprites[WORLD_MAP_SPRITES_PER_GROUP];
} WorldMapSpriteGroup; // Size: 0x2A0

extern WorldMapSpriteGroup* g_WorldMapSpriteGroups;
extern WorldMapTrailEntry* g_WorldMapTrailEntries;
extern WorldMapTrail g_WorldMapTrail[];
extern u16 g_WorldMapPlayerAngle;
extern s16 g_WorldMapTrailCursor;

// 100.00% (336 bytes, 84 insns). Two constraints are load-bearing:
//  (1) the tail's layer pointer must be a STEP OF THE GROUP POINTER ITSELF - `pGroup += 0x45;`
//      then `pGroup->pos.x = ...` - and not a second pointer local. With a second local
//      (pLayer = &pGroup[0x45]; pLayer->pos.x) cc1 folds 0x16A4 into the store displacements
//      (0x16AC/0x16B0/0x16B4), leaves a nop where retail has 'addiu a1,a1,0x16A4', and the
//      group base loses the allocator contest to the actor (a1/a2 mirrored) - 95.56. The
//      self-reassignment keeps cse's equivalence for that register circular, so the add
//      survives. The same edit matched WorldMapCopyActorPosToSpriteSetLayer.
//  (2) the first id loop must read its GUARD through the array and its WALK through a second,
//      separately initialised pointer, as WorldMapHideSpriteSetGroups spells it. With the
//      compact form (pIds = g_WorldMapSpriteSetIds; if (*pIds != END) ... *pIds++ ...) cse
//      coalesces the base and the walk into ONE pseudo, so the base takes s0 and retail's
//      duplicated 'sll v0,s2,0x7' on the loop backedge and the guard's 'move s0,a0' both
//      disappear (89.25).
// The 97.62% residual was the order of the walk loop's two preheader insns: retail hoists
// 'li s1,-1' (the sentinel) BEFORE 'move s0,a0' (the walk pointer). loop.c appends a hoisted
// invariant after the plain assignments of an existing preheader, so the sentinel has to be
// an explicit statement ahead of the pointer init - as a BLOCK-SCOPED local (`s32 endId` at
// the top of the guard block) so it is not live at the guard test either and retail's separate
// 'li v0,-1' for the guard survives (a function-scope `endId` reuses one register for both,
// 83 insns, 93.45).
s32 WorldMapPlaceSlotInSpriteSetLayer(s32 slotIndex) {
    WorldMapGroup* pGroup;
    WorldMapSlot* pActor;
    s16* pIds;
    s16* pWalk;
    s32 id;
    s32 result;

    if (g_WorldMapSpriteSetIds[0] != WORLD_MAP_SPRITE_SET_ID_END) {
        s32 endId = WORLD_MAP_SPRITE_SET_ID_END;

        pWalk = g_WorldMapSpriteSetIds;
        do {
            WorldMapSetSpriteSetParent(WORLD_MAP_PLAYER_SCENE_LAYER, *pWalk++);
        } while (*pWalk != endId);
    }
    pGroup = g_WorldMapGroups;
    pActor = &g_WorldMapSlots[slotIndex];
    pActor->state = WORLD_MAP_SLOT_STATE_ENTER;
    if (g_GameState.fieldScriptMemory[0] == 0x99) {
        pActor->x = 0x2000000;
        pActor->z = 0x4120000;
        pActor->y = 0;
        result = WORLD_MAP_SLOT_STATE_UPDATE;
    } else {
        pGroup[WORLD_MAP_PLAYER_SCENE_LAYER].hidden = 1;
        if (g_WorldMapSpriteSetIds[0] != WORLD_MAP_SPRITE_SET_ID_END) {
            pIds = g_WorldMapSpriteSetIds;
            do {
                id = *pIds++;
                pGroup[id].hidden = 1;
            } while (*pIds != WORLD_MAP_SPRITE_SET_ID_END);
        }
        result = WORLD_MAP_SLOT_STATE_IDLE;
    }
    pGroup += WORLD_MAP_PLAYER_SCENE_LAYER;
    pGroup->pos.x = pActor->x >> 12;
    pGroup->pos.y = pActor->y >> 12;
    pGroup->pos.z = pActor->z >> 12;
    return result;
}

s32 WorldMapHideSpriteSetGroups(void) {
    s16* pIds;
    s32 id;

    g_WorldMapGroups[WORLD_MAP_PLAYER_SCENE_LAYER].hidden = 1;
    // The guard and the loop test read the array separately, so the body loads
    // the id again; one `while ((id = *pIds) != -1)` merges them (lhu + sra, 16-byte frame).
    if (g_WorldMapSpriteSetIds[0] != WORLD_MAP_SPRITE_SET_ID_END) {
        pIds = g_WorldMapSpriteSetIds;
        do {
            id = *pIds++;
            g_WorldMapGroups[id].hidden = 1;
        } while (*pIds != WORLD_MAP_SPRITE_SET_ID_END);
    }
    return WORLD_MAP_SLOT_STATE_IDLE;
}

// 100.00%. The layer pointer MUST be a step of the group pointer itself (pGroup += 0x45),
// not a second local: with `pLayer = &pGroup[0x45];` cc1 folds 0x16A4 into the store
// displacements (0x16AC/0x16B0/0x16B4) and the schedule loses retail's
// 'addiu a1,a1,0x16A4'. The self-reassignment makes cse's equivalence for that register
// circular, so the add survives. The same constraint is parked under WorldMapPlaceSlotInSpriteSetLayer.
s32 WorldMapCopyActorPosToSpriteSetLayer(s32 slotIndex) {
    WorldMapSlot* pActor;
    WorldMapGroup* pGroup;

    pGroup = g_WorldMapGroups;
    pActor = &g_WorldMapSlots[slotIndex];
    if (g_GameState.fieldScriptMemory[0] == 0x99) {
        pGroup += WORLD_MAP_PLAYER_SCENE_LAYER;
        pGroup->pos.x = pActor->x >> 12;
        pGroup->pos.y = pActor->y >> 12;
        pGroup->pos.z = pActor->z >> 12;
    }
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapSetActorPosFromSpriteSetWithHeightOffset(s32 slotIndex) {
    WorldMapSlot* pPlayer;
    WorldMapGroup* pLayer;

    pPlayer = g_WorldMapSlots + slotIndex;
    pLayer = &g_WorldMapGroups[g_WorldMapLevelSpriteSetIdsHeightOffset[g_WorldMapLevelIndex]];
    pPlayer->x = pLayer->pos.x << 12;
    pPlayer->y = (pLayer->pos.y << 12) + WORLD_MAP_ACTOR_POS_HEIGHT_OFFSET;
    pPlayer->z = pLayer->pos.z << 12;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapQueueZoneEntryHeight60(s32 slotIndex) {
    WorldMapQueueZoneEntry(slotIndex, &g_WorldMapSlots[slotIndex].x, 0x68, 0x60);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapSetActorPosFromSpriteSet75(s32 slotIndex) {
    WorldMapSlot* pPlayer;
    WorldMapGroup* pLayer;

    pPlayer = g_WorldMapSlots + slotIndex;
    pLayer = &g_WorldMapGroups[75];
    pPlayer->x = pLayer->pos.x << 12;
    pPlayer->y = pLayer->pos.y << 12;
    pPlayer->z = pLayer->pos.z << 12;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapQueueZoneEntryHeight1A6(s32 slotIndex) {
    WorldMapQueueZoneEntry(slotIndex, &g_WorldMapSlots[slotIndex].x, 0x10C, 0x1A6);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapSetActorPosFromSpriteSet(s32 slotIndex) {
    WorldMapSlot* pPlayer;
    WorldMapGroup* pLayer;

    pLayer = &g_WorldMapGroups[g_WorldMapLevelSpriteSetIds[g_WorldMapLevelIndex]];
    pPlayer = g_WorldMapSlots + slotIndex;
    pPlayer->x = pLayer->pos.x << 12;
    pPlayer->y = pLayer->pos.y << 12;
    pPlayer->z = pLayer->pos.z << 12;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapQueueZoneEntryHeight392(s32 slotIndex) {
    WorldMapQueueZoneEntry(slotIndex, &g_WorldMapSlots[slotIndex].x, 0xC9, 0x392);
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

s32 WorldMapIdleSlotEnter(void) {
    return WORLD_MAP_SLOT_STATE_IDLE;
}

s32 WorldMapIdleSlotUpdate(void) {
    return WORLD_MAP_SLOT_STATE_IDLE;
}

void WorldMapInitSpriteGroupTables(void) {
    WorldMapSprite* pSprite;
    WorldMapTrailEntry* pTrail;
    s32 i;

    pSprite = g_WorldMapSpriteGroups->sprites;
    for (i = WORLD_MAP_SPRITE_COUNT - 1; i != -1; i--) {
        pSprite->lifeTimer = 0;
        pSprite->count = 0;
        pSprite->timer = 0;
        pSprite->z = 0;
        pSprite->y = 0;
        pSprite->x = 0;
        pSprite->rotZ = 0;
        pSprite->rotY = 0;
        pSprite->rotX = 0;
        pSprite++;
    }
    g_WorldMapTrailEntries = HeapAlloc(WORLD_MAP_TRAIL_ENTRY_COUNT * sizeof(WorldMapTrailEntry), 0);
    pTrail = g_WorldMapTrailEntries;
    for (i = WORLD_MAP_TRAIL_ENTRY_COUNT - 1; i != -1; i--) {
        pTrail->trailFlags.status.active = 0;
        pTrail->trailFlags.status.count = 0;
        pTrail++;
    }
}

void WorldMapFreeSpriteGroupTable(void) {
    HeapFree(g_WorldMapTrailEntries);
}

void WorldMapInitPrimTemplateBuffers(void) {
    POLY_FT4* pPrim;
    Block16* pSrc;
    Block16* pDst;
    Block16* pEnd;
    s32 i;

    g_WorldMapPrimTemplateBuffer[0] = HeapAlloc(WORLD_MAP_PRIM_TEMPLATE_POOL_SIZE, 1);
    g_WorldMapPrimTemplateBuffer[1] = HeapAlloc(WORLD_MAP_PRIM_TEMPLATE_POOL_SIZE, 1);
    pPrim = g_WorldMapPrimTemplateBuffer[0];
    for (i = WORLD_MAP_PRIM_TEMPLATE_COUNT - 1; i != -1; i--) {
        // the GPU takes the packet's word count from the tag's high byte; a POLY_FT4 is 9 words past its tag
        ((u8*)&pPrim->tag)[3] = WORLD_MAP_PRIM_TAG_LEN;
        pPrim->code = WORLD_MAP_PRIM_CODE_POLY_FT4;
        pPrim->tpage = GetTPage(1, 1, WORLD_MAP_PRIM_TPAGE_X, WORLD_MAP_PRIM_TPAGE_Y);
        pPrim->clut = GetClut(WORLD_MAP_PRIM_CLUT_X, WORLD_MAP_PRIM_CLUT_Y);
        pPrim->code |= WORLD_MAP_PRIM_CODE_SEMI_TRANS;
        pPrim++;
    }
    pSrc = g_WorldMapPrimTemplateBuffer[0];
    pDst = g_WorldMapPrimTemplateBuffer[1];
    pEnd = pSrc + WORLD_MAP_PRIM_TEMPLATE_POOL_SIZE / sizeof(Block16);
    do {
        *pDst = *pSrc;
        pSrc++;
        pDst++;
    } while (pSrc != pEnd);
}

void WorldMapFreePrimTemplateBuffers(void) {
    HeapFree(g_WorldMapPrimTemplateBuffer[0]);
    HeapFree(g_WorldMapPrimTemplateBuffer[1]);
}

void WorldMapInitSpriteGroupSprites(s32 groupIndex, SVECTOR* pPos, s16* pRot) {
    WorldMapSprite* pSprite;
    s32 i;
    s32 found;

    found = 0;
    pSprite = g_WorldMapSpriteGroups[groupIndex].sprites;
    // The original retests the group's first sprite 8 times: nothing advances pSprite here.
    for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
        if (pSprite->flags & WORLD_MAP_SPRITE_FLAG_ACTIVE) {
            found++;
            break;
        }
    }
    pSprite = g_WorldMapSpriteGroups[groupIndex].sprites;
    // Both null tests are evaluated and and-ed (retail's sltiu/sltiu/and); `&&` branches instead.
    if ((pPos == 0) & (pRot == 0)) {
        for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
            if (found == 0) {
                u16 interval;
                u32 lifeTimer;

                pSprite->flags |= WORLD_MAP_SPRITE_FLAG_ACTIVE;
                interval = pSprite->interval;
                lifeTimer = pSprite->lifeTimerInit;
                pSprite->count = 0;
                pSprite->timer = interval;
                pSprite->lifeTimer = lifeTimer;
            }
            // x/y and rotX/rotY are zeroed as one word each; two halfword stores do not reproduce it.
            *(s32*)&pSprite->rotX = 0;
            *(s32*)&pSprite->x = 0;
            pSprite->rotZ = 0;
            pSprite->z = 0;
            pSprite++;
        }
    } else if ((pPos != 0) & (pRot == 0)) {
        for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
            if (found == 0) {
                u16 interval;
                u32 lifeTimer;

                pSprite->flags |= WORLD_MAP_SPRITE_FLAG_ACTIVE;
                interval = pSprite->interval;
                lifeTimer = pSprite->lifeTimerInit;
                pSprite->count = 0;
                pSprite->timer = interval;
                pSprite->lifeTimer = lifeTimer;
            }
            *(SVECTOR*)&pSprite->x = *pPos;
            *(s32*)&pSprite->rotX = 0;
            pSprite->rotZ = 0;
            pSprite++;
        }
    } else if ((pPos == 0) & (pRot != 0)) {
        for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
            if (found == 0) {
                u16 interval;
                u32 lifeTimer;

                pSprite->flags |= WORLD_MAP_SPRITE_FLAG_ACTIVE;
                interval = pSprite->interval;
                lifeTimer = pSprite->lifeTimerInit;
                pSprite->count = 0;
                pSprite->timer = interval;
                pSprite->lifeTimer = lifeTimer;
            }
            *(s32*)&pSprite->x = 0;
            pSprite->z = 0;
            pSprite->rotX = -pRot[0];
            pSprite->rotY = -pRot[1];
            pSprite->rotZ = -pRot[2];
            pSprite++;
        }
    } else {
        for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
            if (found == 0) {
                u16 interval;
                u32 lifeTimer;

                pSprite->flags |= WORLD_MAP_SPRITE_FLAG_ACTIVE;
                interval = pSprite->interval;
                lifeTimer = pSprite->lifeTimerInit;
                pSprite->count = 0;
                pSprite->timer = interval;
                pSprite->lifeTimer = lifeTimer;
            }
            *(SVECTOR*)&pSprite->x = *pPos;
            pSprite->rotX = -pRot[0];
            pSprite->rotY = -pRot[1];
            pSprite->rotZ = -pRot[2];
            pSprite++;
        }
    }
}

void WorldMapInitSpriteGroupSpritesTrail(s32 groupIndex, SVECTOR* pTrailEnd, SVECTOR* pRot) {
    WorldMapSprite* pSprite;
    s32 i;
    s32 found;

    found = 0;
    pSprite = g_WorldMapSpriteGroups[groupIndex].sprites;
    for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
        if (pSprite->flags & WORLD_MAP_SPRITE_FLAG_ACTIVE) {
            found++;
            break;
        }
    }
    pSprite = g_WorldMapSpriteGroups[groupIndex].sprites;
    for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
        if (found == 0) {
            u16 interval;
            u32 lifeTimer;

            pSprite->flags |= WORLD_MAP_SPRITE_FLAG_ACTIVE;
            interval = pSprite->interval;
            lifeTimer = pSprite->lifeTimerInit;
            pSprite->count = 0;
            pSprite->timer = interval;
            pSprite->lifeTimer = lifeTimer;
        }
        *(s32*)&pSprite->trailEnd = *(s32*)pTrailEnd;
        *(s32*)&pSprite->x = 0;
        *(s32*)&pSprite->rotX = *(s32*)pRot;
        pSprite->trailEnd.vz = pTrailEnd->vz;
        pSprite->z = 0;
        pSprite->rotZ = pRot->vz;
        pSprite++;
    }
}

void WorldMapDeactivateSpriteGroup(s32 groupIndex) {
    WorldMapSprite* pSprite;
    s32 i;

    pSprite = g_WorldMapSpriteGroups[groupIndex].sprites;
    for (i = WORLD_MAP_SPRITES_PER_GROUP - 1; i != -1; i--) {
        pSprite->flags &= ~WORLD_MAP_SPRITE_FLAG_ACTIVE;
        pSprite++;
    }
}

void WorldMapExpireGroupTrailEntries(s32 groupIndex) {
    WorldMapTrailEntry* pEntry;
    s32 i;
    s32 j;

    pEntry = g_WorldMapTrailEntries;
    for (i = WORLD_MAP_TRAIL_ENTRY_COUNT - 1; i != -1; i--) {
        for (j = 0; j < WORLD_MAP_SPRITES_PER_GROUP; j++) {
            if (pEntry->spriteIndex == groupIndex * WORLD_MAP_SPRITES_PER_GROUP + j && pEntry->trailFlags.status.active != 0) {
                pEntry->trailFlags.status.count = 0;
                break;
            }
        }
        pEntry++;
    }
}

// color holds the active half of the flags word, then the colour; flags holds the live half, then
// the colour step.
void WorldMapUpdateTrailEntries(void) {
    SVECTOR unusedVec; // unused: retail's frame has the 8 bytes
    WorldMapTrailEntry* pEntry;
    WorldMapSprite* pSprite;
    s32 i;
    s32 flags;
    s32 x;
    s32 y;
    s32 z;
    s32 velX;
    s32 velY;
    s32 velZ;
    s32 color;
    s32 r;
    s32 g;
    s32 b;

    pEntry = g_WorldMapTrailEntries;
    for (i = WORLD_MAP_TRAIL_ENTRY_COUNT - 1; i != -1; i--) {
        flags = pEntry->trailFlags.flags;
        color = pEntry->trailFlags.flags >> 16;
        flags = (s16)flags;
        if (color != 0) {
            if (flags > 0) {
                x = pEntry->x;
                y = pEntry->y;
                z = pEntry->z;
                velX = pEntry->velX;
                velY = pEntry->velY;
                velZ = pEntry->velZ;
                color = pEntry->color;
                flags = pEntry->colorStep;
                pEntry->trailFlags.status.count--;
                x += velX;
                z += velZ;
                velX += pEntry->accelX;
                velZ += pEntry->accelZ;
                y += velY;
                velY += pEntry->accelY;
                r = (color & 0xFF) + (s8)pEntry->colorStep;
                g = ((color >> 8) & 0xFF) + (s8)(flags >> 8);
                b = ((color >> 16) & 0xFF) + (s8)(flags >> 16);
                pEntry->scaleX += pEntry->scaleStepX;
                pEntry->scaleY += pEntry->scaleStepY;
                if (r < 0) {
                    r = 0;
                }
                if (r >= 0x100) {
                    r = 0xFF;
                }
                if (g < 0) {
                    g = 0;
                }
                if (g >= 0x100) {
                    g = 0xFF;
                }
                if (b < 0) {
                    b = 0;
                }
                if (b >= 0x100) {
                    b = 0xFF;
                }
                pEntry->color = (color & 0xFF000000) | (b << 16) | (g << 8) | r;
                pEntry->x = x;
                pEntry->y = y;
                pEntry->z = z;
                pEntry->velX = velX;
                pEntry->velY = velY;
                pEntry->velZ = velZ;
            } else {
pSprite = (WorldMapSprite*)(pEntry->spriteIndex * sizeof(WorldMapSprite) + (s32)g_WorldMapSpriteGroups);
pSprite->count--;
pEntry->spriteIndex = 0;
pEntry->trailFlags.flags = 0;
            }
        }
        pEntry++;
    }
}

// 99.05% (456 bytes / 114 insns = retail's exact size and count), up from 94.32 / 452 / 113.
// ROUND 732 CLOSED THE MISSING `sra`: retail materialises the sign extension of the flags word's
// low half in the SAME block as the high-half test, so combine never sees the shift and the
// compare adjacent and the fold to `blez` on the shifted value cannot fire. The spelling is the
// idiom this unit's own WorldMapEmitSpriteTrailEntries uses - ONE variable for the packed pair,
// the word first, then the high half, then the reassignment to the narrow half:
//   flags = pEntry->trailFlags.flags;  count = flags >> 16;  flags = (s16)flags;
//   if (count != 0) { if (flags > 0) {
// That body alone is 456 / 114 (95.64). Measured dead on it: `s32 c = (s16)flags` above the test
// makes cse re-read the halfword (`lh v1,0(a2)`, 448 bytes, 92.49); `s16 c = flags` is
// byte-identical to the inline cast (94.29); the union fields `trailFlags.status.active` and
// `.count` are two `lh` loads (448 bytes, 84.51), so the word load is what retail's stream shows.
// Two permuter reuse-for-scratch edits took the rest, each 2 points at retail's 456: `flags =
// pEntry->colorStep` in the arm (`flags` is dead after the two tests) and staging
// `count = pEntry->accelZ` between the x and z sums (`count` is dead after the test).
// RESIDUAL (register naming only - same 114 instructions, same bytes): the high-half temp is v1
// against retail's t2, the arm's `color` load lands last where retail loads it seventh (right
// after velZ), and the else arm's v0/v1 are swapped. Three 3-minute permuter runs stop here
// (base 525 -> 320 -> 120 -> 120, PERMUTER_NONE), so this is an allocator naming tie, not a
// missing construct. Moving the `count--` above the colorStep load reads 99.07 but grows the
// frame to 0x18 (spill), so it cannot link.
// HISTORY (superseded numbers): 82.36 and 94.29 both came from statement order; compound
// `pEntry->x += pEntry->velX` reaches retail's exact 456 / 114 at 69.44; the unused `SVECTOR
// unusedVec` reproduces retail's 8-byte frame slot (the cc1_probe `.frame` line shows `vars= 8`
// for the counter local, and the 16-byte argument home area is separate), and the preset was
// screened at the 94% body (2.6.0 58.47, 2.7.2-cdk 79.69, -G0 / -O3 79.72).
// WorldMapEmitSpriteTrailEntries ENDS WITH A CALL to this function, so converting it is a
// caller-shortening hazard: prove any future match with check_bin.sh world_map.











/* 99.89% (1328 bytes / 332 insns = retail, all instructions identical). The only
   residual is the scratchpad address form: retail's expected object spells the four
   `addiu reg,s3,%lo(D_1F8000xx)` (0xF0, 0x20, 0x10) with a relocation because splat
   named them, this body folds the same offsets into the immediate (+240/+32/+16) over
   s3 = 0x1F800000, which links to the same bytes. Declaring the symbols instead is
   wrong: misc14/misc7 measured that a named D_1F8000xx makes gcc form a fresh
   lui+addiu. Verified with check_bin.sh world_map.
   Three constructs are load-bearing and were found by measurement:
   (1) `low = pSprite->lifeTimer; high = low >> 16; low = (s16)low;` - ONE variable for
   the packed pair, which is why retail loads it straight into s5 and keeps the sprite
   base in s6.
   (2) the flags clear is reached by `goto clearSpriteFlags` to a label AFTER the scan
   loop (its block is placed just before the store, so retail's scan exit has to `j`
   over it and reorg duplicates the store's `sll` into that jump's delay slot). Writing
   `pSprite->flags ^= 0x80; goto storeLifeTimer;` in the arm instead is 4 bytes short
   (331 insns) at 97.08%.
   (3) store pEntry->scaleStep BEFORE pEntry->tpage (permuter find from an earlier
   round): it puts the strength-reduction base at retail's 0x48.
   The uninitialised low/high read on the not-flags-0x10 path is RETAIL OWN: the
   lifeTimer load sits inside the flags-0x10 block and the pack store at the loop tail
   is shared, so those registers really are stale; zeroing them costs two instructions.
*/
void WorldMapEmitSpriteTrailEntries(void) {
    WorldMapSprite* pSprite;
    WorldMapTrailEntry* pEntry;
    u8* pScratch;
    s32 i;
    s32 flags;
    s32 low;
    s32 high;
    s32 spread;

    pScratch = (u8*)PSX_SCRATCH;
    pSprite = g_WorldMapSpriteGroups->sprites;
    for (i = 0; i < WORLD_MAP_SPRITE_COUNT; i++, pSprite++) {
        flags = pSprite->flags;
        if (!(flags & WORLD_MAP_SPRITE_FLAG_ACTIVE)) {
            continue;
        }
        // low/high live across iterations: the original only reloads them under WORLD_MAP_SPRITE_FLAG_LIFE_TIMER
        // and stores them back at the tail of every active sprite.
        if (flags & WORLD_MAP_SPRITE_FLAG_LIFE_TIMER) {
            low = pSprite->lifeTimer;
            high = low >> 16;
            low = (s16)low;
            if (low != 0) {
                low--;
                goto storeLifeTimer;
            }
            if (high != 0) {
                high--;
            } else {
                goto clearSpriteFlags;
            }
        }
        if (pSprite->timer != 0) {
            pSprite->timer = pSprite->timer - 1;
            goto storeLifeTimer;
        }
        pSprite->timer = pSprite->interval;
        if ((pSprite->trailActive != 0) & (pSprite->maxCount > 0) & (pSprite->count < pSprite->maxCount)) {
        pEntry = g_WorldMapTrailEntries;
        for (spread = WORLD_MAP_TRAIL_ENTRY_COUNT - 1; spread != -1; spread--) {
            if (pEntry->trailFlags.status.active == 0) {
                pEntry->spriteIndex = i;
                pEntry->trailFlags.flags = *(u32*)&pSprite->trailCount;
                RotMatrixYXZ((SVECTOR*)&pSprite->rotX, (MATRIX*)(pScratch + 0xF0));
                ApplyMatrix((MATRIX*)(pScratch + 0xF0), (SVECTOR*)&pSprite->trailStart, (VECTOR*)(pScratch + 0x20));
                if (!(flags & WORLD_MAP_SPRITE_FLAG_TRAIL_START_FLAT)) {
                    *(s32*)(pScratch + 0x014) = (rand() & 0xFFF) - 0x800;
                } else {
                    *(s32*)(pScratch + 0x014) = 0;
                }
                *(s32*)(pScratch + 0x010) = (rand() & 0xFFF) - 0x800;
                *(s32*)(pScratch + 0x018) = (rand() & 0xFFF) - 0x800;
                VectorNormal((VECTOR*)(pScratch + 0x10), (VECTOR*)(pScratch + 0x00));
                if (flags & WORLD_MAP_SPRITE_FLAG_TRAIL_START_SPREAD_UNRANDOMIZED) {
                    spread = pSprite->trailStartSpread;
                } else {
                    spread = rand() % pSprite->trailStartSpread;
                }
                pEntry->x = (*(s32*)(pScratch + 0x020) << 12) + *(s32*)(pScratch + 0x000) * spread + (pSprite->x << 12);
                pEntry->y = (*(s32*)(pScratch + 0x024) << 12) + *(s32*)(pScratch + 0x004) * spread + (pSprite->y << 12);
                pEntry->z = (*(s32*)(pScratch + 0x028) << 12) + *(s32*)(pScratch + 0x008) * spread + (pSprite->z << 12);
                ApplyMatrix((MATRIX*)(pScratch + 0xF0), (SVECTOR*)&pSprite->trailEnd, (VECTOR*)(pScratch + 0x20));
                if (!(flags & WORLD_MAP_SPRITE_FLAG_TRAIL_END_FLAT)) {
                    *(s32*)(pScratch + 0x014) = (rand() & 0xFFF) - 0x800;
                } else {
                    *(s32*)(pScratch + 0x014) = 0;
                }
                *(s32*)(pScratch + 0x010) = (rand() & 0xFFF) - 0x800;
                *(s32*)(pScratch + 0x018) = (rand() & 0xFFF) - 0x800;
                VectorNormal((VECTOR*)(pScratch + 0x10), (VECTOR*)(pScratch + 0x00));
                if (flags & WORLD_MAP_SPRITE_FLAG_TRAIL_END_SPREAD_UNRANDOMIZED) {
                    spread = pSprite->trailEndSpread;
                } else {
                    spread = rand() % pSprite->trailEndSpread;
                }
                *(s32*)(pScratch + 0x000) = (*(s32*)(pScratch + 0x020) << 12) + *(s32*)(pScratch + 0x000) * spread + (pSprite->x << 12);
                *(s32*)(pScratch + 0x004) = (*(s32*)(pScratch + 0x024) << 12) + *(s32*)(pScratch + 0x004) * spread + (pSprite->y << 12);
                *(s32*)(pScratch + 0x008) = (*(s32*)(pScratch + 0x028) << 12) + *(s32*)(pScratch + 0x008) * spread + (pSprite->z << 12);
                *(s32*)(pScratch + 0x000) = (*(s32*)(pScratch + 0x000) - pEntry->x) >> 12;
                *(s32*)(pScratch + 0x004) = (*(s32*)(pScratch + 0x004) - pEntry->y) >> 12;
                *(s32*)(pScratch + 0x008) = (*(s32*)(pScratch + 0x008) - pEntry->z) >> 12;
                VectorNormal((VECTOR*)(pScratch + 0x00), (VECTOR*)(pScratch + 0x10));
                pEntry->velX = (*(s32*)(pScratch + 0x010) * pSprite->speed) >> 12;
                pEntry->velY = (*(s32*)(pScratch + 0x014) * pSprite->speed) >> 12;
                pEntry->velZ = (*(s32*)(pScratch + 0x018) * pSprite->speed) >> 12;
                pEntry->angle = ratan2(*(s32*)(pScratch + 0x014), *(s32*)(pScratch + 0x010));
                flags &= WORLD_MAP_SPRITE_ABR_MASK;
                pEntry->accelX = pSprite->accelX;
                pEntry->accelY = pSprite->accelY;
                pEntry->accelZ = pSprite->accelZ;
                pEntry->color = *(u32*)&pSprite->color[0];
                pEntry->colorStep = pSprite->colorStep;
                *(u32*)&pEntry->scaleX = pSprite->scale;
                *(u32*)&pEntry->scaleStepX = pSprite->scaleStep;
                pEntry->tpage = (flags << 5) | WORLD_MAP_TRAIL_TPAGE;
                pSprite->count++;
                break;
            }
            pEntry++;
        }
        }
        goto storeLifeTimer;
    clearSpriteFlags:
        pSprite->flags ^= WORLD_MAP_SPRITE_FLAG_ACTIVE;
    storeLifeTimer:
        pSprite->lifeTimer = (high << 16) | low;
    }
    WorldMapUpdateTrailEntries();
}

// 0x1F800000 scratchpad view this routine projects through. The three matrices and the
// delta are addressed by their own literals in retail, so the byte offsets are the contract.
typedef struct {
    /* 0x00 */ SVECTOR quad[4]; // the sprite's four vertices, loaded by RTPT and RTPS
    /* 0x20 */ SVECTOR delta;   // wrapped world-space delta fed to the view rotation
    /* 0x28 */ MATRIX view;     // copy of g_WorldMapViewMatrix
    /* 0x48 */ MATRIX sprite;   // identity or RotMatrixZ, scaled, then given the translation
    /* 0x68 */ MATRIX identity; // copy of g_WorldMapIdentityMatrix
    /* 0x88 */ s32 wrap[4];     // delta WorldMapWrapDeltaScaled wraps (x, unused, z)
    /* 0x98 */ s32 scale[3];    // the sprite matrix's x, y and depth scale
    /* 0xA4 */ u8 padA4[8];
    /* 0xAC */ s32 flag;        // GTE FLAG read back after each projection
    /* 0xB0 */ s32 otz;         // SZ3 of the fourth vertex: the ordering table index
} WorldMapTrailScratch; // Size: 0xB4

// Per trail sprite: the texture coordinates (u in the low byte) and position of its four corners.
extern u16 g_WorldMapTrailEntryUvs[];
extern SVECTOR g_WorldMapTrailEntryQuads[][4];

#define WORLD_MAP_TRAIL_SCREEN_W 320
#define WORLD_MAP_TRAIL_SCREEN_H 216
#define WORLD_MAP_TRAIL_SZ_MAX 0xC00

// Draws the trail sprites: each entry's quad is scaled, rotated and moved into view, then textured.
void WorldMapDrawTrailEntries(void) {
    WorldMapTrailScratch* pScratch;
    WorldMapTrailEntry* pEntry;
    POLY_FT4* pPrim;
    s32 camX;
    s32 camZ;
    s32 i;

    pScratch = (WorldMapTrailScratch*)PSX_SCRATCH;
    *(MATRIX*)0x1F800028 = g_WorldMapViewMatrix;
    *(MATRIX*)0x1F800068 = g_WorldMapIdentityMatrix;
    i = 0;
    camX = g_WorldMapCameraTarget.vx >> 12;
    camZ = g_WorldMapCameraTarget.vz >> 12;
    pPrim = (POLY_FT4*)g_WorldMapPrimTemplateBuffer[g_WorldMapPrimPacketIndex];
    for (pEntry = g_WorldMapTrailEntries; i < WORLD_MAP_TRAIL_ENTRY_COUNT; i++, pEntry++) {
        if (pEntry->trailFlags.status.active == 0) {
            continue;
        }
        pScratch->scale[0] = pEntry->scaleX;
        pScratch->scale[1] = pEntry->scaleY;
        pScratch->scale[2] = 0x1000;
        pScratch->sprite = pScratch->identity;
        if (((u32)pEntry->colorStep >> 24) & 1) {
            RotMatrixZ(pEntry->angle, &pScratch->sprite);
        }
        ScaleMatrix(&pScratch->sprite, (VECTOR*)&pScratch->scale[0]);
        pScratch->quad[0] = g_WorldMapTrailEntryQuads[pEntry->trailFlags.status.active][0];
        pScratch->quad[1] = g_WorldMapTrailEntryQuads[pEntry->trailFlags.status.active][1];
        pScratch->quad[2] = g_WorldMapTrailEntryQuads[pEntry->trailFlags.status.active][2];
        pScratch->quad[3] = g_WorldMapTrailEntryQuads[pEntry->trailFlags.status.active][3];
        pScratch->wrap[0] = (pEntry->x >> 12) - camX;
        pScratch->wrap[2] = (pEntry->z >> 12) - camZ;
        WorldMapWrapDeltaScaled(pScratch->wrap);
        setVector(&pScratch->delta, pScratch->wrap[0], pEntry->y >> 12, -pScratch->wrap[2]);
        gte_SetRotMatrixRows_gpr(&pScratch->view);
        gte_ldv0(&pScratch->delta);
        gte_mvmva(1, 0, 0, 3, 0);
        gte_stlvnl(pScratch->wrap);
        pScratch->sprite.t[0] = pScratch->wrap[0] + pScratch->view.t[0];
        pScratch->sprite.t[1] = pScratch->wrap[1] + pScratch->view.t[1];
        pScratch->sprite.t[2] = pScratch->wrap[2] + pScratch->view.t[2];
        gte_SetRotTransMatrix_gpr(&pScratch->sprite);
        gte_ldv3(&pScratch->quad[0], &pScratch->quad[1], &pScratch->quad[2]);
        gte_rtpt();
        gte_stflg(&pScratch->flag);
        if (pScratch->flag & 0x80000000) {
            continue;
        }
        gte_stsxy3(&pPrim->x0, &pPrim->x1, &pPrim->x2);
        gte_ldv0(&pScratch->quad[3]);
        gte_rtps();
        gte_stflg(&pScratch->flag);
        if (pScratch->flag & 0x80000000) {
            continue;
        }
        gte_stsxy2(&pPrim->x3);
        if (pPrim->x0 < WORLD_MAP_TRAIL_SCREEN_W || pPrim->x1 < WORLD_MAP_TRAIL_SCREEN_W ||
            pPrim->x2 < WORLD_MAP_TRAIL_SCREEN_W || pPrim->x3 < WORLD_MAP_TRAIL_SCREEN_W) {
            if (pPrim->y0 < WORLD_MAP_TRAIL_SCREEN_H || pPrim->y1 < WORLD_MAP_TRAIL_SCREEN_H ||
                pPrim->y2 < WORLD_MAP_TRAIL_SCREEN_H || pPrim->y3 < WORLD_MAP_TRAIL_SCREEN_H) {
                gte_stsz(&pScratch->otz);
                if (pScratch->otz < WORLD_MAP_TRAIL_SZ_MAX) {
                    pPrim->r0 = ((u8*)&pEntry->color)[0];
                    pPrim->g0 = ((u8*)&pEntry->color)[1];
                    pPrim->b0 = ((u8*)&pEntry->color)[2];
                    pPrim->tpage = pEntry->tpage;
                    *(u16*)&pPrim->u0 = g_WorldMapTrailEntryUvs[pEntry->trailFlags.status.active * 4 + 0];
                    *(u16*)&pPrim->u1 = g_WorldMapTrailEntryUvs[pEntry->trailFlags.status.active * 4 + 1];
                    *(u16*)&pPrim->u2 = g_WorldMapTrailEntryUvs[pEntry->trailFlags.status.active * 4 + 2];
                    *(u16*)&pPrim->u3 = g_WorldMapTrailEntryUvs[pEntry->trailFlags.status.active * 4 + 3];
                    addPrim(&g_WorldMapRenderContext->pOt[pScratch->otz >> 4], (P_TAG*)pPrim);
                    pPrim++;
                }
            }
        }
    }
}

// 100.00% (612 bytes, retail 612). The head's register contest (retail's `sll a2` /
// base `v1` against the scalar spelling's `sll v0` / base `v0`) is decided by reading the
// anim file as an ARRAY ELEMENT - see g_WorldMapPartyActorAnimFileSets' comment above.
s32 WorldMapInitPartyActorSlotTrail(s32 index) {
    WorldMapSlot* pActor;
    WorldMapTrail* pTrail;
    s32 i;

    pActor = &g_WorldMapSlots[index];
    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[0], WORLD_MAP_PLAYER_SPRITE_CLUT_X,
                                              WORLD_MAP_PLAYER_SPRITE_CLUT_Y, WORLD_MAP_PLAYER_SPRITE_TEX_X,
                                              WORLD_MAP_PLAYER_SPRITE_TEX_Y, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
    pActor->pSprite->flags &= ~0x4;
    pActor->hidden = 0;
    pActor->x = g_GameState.fieldScriptMemory[0] << 12;
    pActor->z = g_GameState.fieldScriptMemory[1] << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    pActor->dirX = pActor->dirY = pActor->dirZ = 0;
    pActor->angle = g_WorldMapPlayerRotation;
    pActor->moveSpeed = WORLD_MAP_PLAYER_MOVE_SPEED;
    pActor->work.party.drawAngle = pActor->angle;
    switch (g_WorldMapMode) {
    case 1:
    case 2:
    case 3:
        if (g_GameState.gearRide[0] == 0) {
            pActor->x = g_WorldMapPlayerPosition.vx;
            pActor->z = g_WorldMapPlayerPosition.vz;
            pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
            pActor->angle = g_WorldMapPlayerRotation;
            g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
            g_WorldMapPlayerAngle = pActor->angle;
        } else {
            pActor->state = WORLD_MAP_SLOT_STATE_UPDATE;
            pActor->hidden = 1;
        }
        break;
    case 4:
    case 5:
    case 6:
        pActor->state = WORLD_MAP_SLOT_STATE_IDLE;
        pActor->hidden = 1;
        if (g_GameState.partyMembers[0] != CHARACTER_ID_NONE) {
            g_GameState.gearRide[0] = 1;
        }
        break;
    case 7:
        pActor->state = WORLD_MAP_SLOT_STATE_WAIT;
        pActor->hidden = 1;
        if (g_GameState.partyMembers[0] != CHARACTER_ID_NONE) {
            g_GameState.gearRide[0] = 1;
        }
        break;
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
        break;
    }
    g_WorldMapTrailCursor = 0;
    for (i = 0, pTrail = g_WorldMapTrail; i < WORLD_MAP_TRAIL_COUNT; i++, pTrail++) {
        pTrail->vec = *(WorldMapVec*)&pActor->x;
        pTrail->angle = pActor->angle;
    }
    g_GameState.worldMapPosX = pActor->x >> 12;
    g_GameState.worldMapPosZ = pActor->z >> 12;
    g_GameState.worldMapPlayerRotation = pActor->angle;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

// 100.00%. The only residual the 76.69% park had was the head's allocation: retail hoists
// `sll v1,a0,0x7` to insn 3 and sinks the sixth stack argument's store past `sw ra` (the
// h-stack-arg-store-sink-is-a-war-tie family). Reading the anim file as an array ELEMENT
// (g_WorldMapPartyActorAnimFiles[0]) instead of a scalar is what flips it, as in
// misc11.c's g_WorldMapCharacterAnimFileSets - no source order reaches it.
s32 WorldMapInitPartyActorSlotSprite(s32 slotIndex) {
    WorldMapSlot* pActor = &g_WorldMapSlots[slotIndex];

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[0], WORLD_MAP_PLAYER_SPRITE_CLUT_X,
                                              WORLD_MAP_PLAYER_SPRITE_CLUT_Y, WORLD_MAP_PLAYER_SPRITE_TEX_X,
                                              WORLD_MAP_PLAYER_SPRITE_TEX_Y, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
    pActor->pSprite->flags &= ~0x4;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

// 100.00% (372 bytes, retail 372). Two spellings are load-bearing: the anim file read as
// an ARRAY ELEMENT (retail's `sll a2` and base `v1`; the scalar spelling tops out at
// 92.63% however the slot address is written - see g_WorldMapPartyActorAnimFileSets), and
// `nAngle` read into a local BEFORE the field-store group, which is what puts the
// +0x1824 load after the WorldMapGetTilePlaneHeight call (inline, it is 91.24%).
s32 WorldMapInitPartyActorSlotFromSavedState(s32 slotIndex) {
    WorldMapSlot* pActor;
    WorldMapTrail* pTrail;
    s32 i;

    pActor = &g_WorldMapSlots[slotIndex];
    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[0], WORLD_MAP_PLAYER_SPRITE_CLUT_X,
                                              WORLD_MAP_PLAYER_SPRITE_CLUT_Y, WORLD_MAP_PLAYER_SPRITE_TEX_X,
                                              WORLD_MAP_PLAYER_SPRITE_TEX_Y, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
    pActor->pSprite->flags &= ~0x4;
    pActor->x = g_GameState.worldMapPosX << 12;
    pActor->z = g_GameState.worldMapPosZ << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    {
        u16 nAngle = g_GameState.worldMapPlayerRotation;

        pActor->hidden = 1;
        pActor->moveSpeed = WORLD_MAP_PLAYER_MOVE_SPEED;
        pActor->dirZ = 0;
        pActor->dirY = 0;
        pActor->dirX = 0;
        pActor->state = WORLD_MAP_SLOT_STATE_WAIT;
        g_WorldMapTrailCursor = 0;
        pActor->angle = nAngle;
    }
    for (i = 0, pTrail = g_WorldMapTrail; i < WORLD_MAP_TRAIL_COUNT; i++, pTrail++) {
        pTrail->vec = *(WorldMapVec*)&pActor->x;
        pTrail->angle = pActor->angle;
    }
    g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
    g_WorldMapPlayerAngle = pActor->angle;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

// An axis counts as arrived once the distance left to its target is under this many map units;
// WorldMapMoveActorTowardTarget steps x and z by moveSpeed / 2 until then.
#define WORLD_MAP_ACTOR_ARRIVE_DISTANCE 5

// Sprite group indices, the argument WorldMapUpdateSpriteGroupFromActor and
// WorldMapDeactivateSpriteGroup take: the group a slot draws into is this base plus its index,
// and the constant the mode handlers pass is the group a party actor's trail sprites live in.
#define WORLD_MAP_SLOT_SPRITE_GROUP_BASE 0x2E
#define WORLD_MAP_SPRITE_GROUP47 0x2F
#define WORLD_MAP_ACTOR_SPRITE_SCALE 0x2000

// Trail entries a party actor's position lags behind by: WorldMapUpdateActorSlot reads
// g_WorldMapTrail[cursor - trailDelay], and character 2 trails twice as far behind as 1.
#define WORLD_MAP_CHARACTER1_TRAIL_DELAY 15
#define WORLD_MAP_CHARACTER2_TRAIL_DELAY 30

// The scratchpad the slot handlers build their positions in.
#define WORLD_MAP_SCRATCH_ADDRESS 0x1F800000

// The levels WorldMapFindZoneAtPosition writes to g_WorldMapZoneProximity: INSIDE when the
// position is within a zone's radius, NEAR when it is only within the extra 0x10 beyond it (0
// is no zone). g_WorldMapZoneTrailFlags is walked one band of LEVEL_COUNT levels per zone, which
// is the offset the zone 7 branch adds to reach its own band.
#define WORLD_MAP_ZONE_PROXIMITY_NEAR 1
#define WORLD_MAP_ZONE_PROXIMITY_INSIDE 2
#define WORLD_MAP_ZONE_PROXIMITY_LEVEL_COUNT 3

typedef struct {
    /* 0x000 */ undefined32 pad000[40]; // 0x000..0x09F
    /* 0x0A0 */ s16 x;
    /* 0x0A2 */ s16 y;
    /* 0x0A4 */ s16 z;
    /* 0x0A6 */ undefined16 pad0A6;
    /* 0x0A8 */ s16 rotX;
    /* 0x0AA */ s16 rotY;
    /* 0x0AC */ s16 rotZ;
    /* 0x0AE */ undefined16 pad0AE;
} WorldMapScreenPos; // Size: 0xB0

typedef struct {
    /* 0x00 */ s16 id;
    /* 0x02 */ undefined16 pad02;
    /* 0x04 */ s32 x;
    /* 0x08 */ s32 y;
    /* 0x0C */ s32 z;
    /* 0x10 */ s32 height;
    /* 0x14 */ s16 radius;
    /* 0x16 */ undefined16 pad16;
} WorldMapZoneEntry; // Size: 0x18

extern WorldMapZoneEntry g_WorldMapZoneEntries[];
extern s32 WorldMapInitPartyActorSlot(WorldMapSlot *, s32);
extern void WorldMapGetGameStatePosition(void *);
extern s16 WorldMapGetTileHalfIndex(void *);
extern s32 rcos(s32);
extern s32 rsin(s32);
extern void WorldMapBuildDirectionFromPositions(WorldMapPos *, WorldMapPos *, s32 *, s16 *);
extern s32 WorldMapStartSlot(s32, s32);
extern s32 WorldMapUpdateSlotTurnAndAreaEntry(WorldMapSlot *);
extern s32 WorldMapUpdateSlotTurnAndZoneEntry(WorldMapSlot *);
extern s16 WorldMapGetTileKindValue(s16, s16);
extern s32 WorldMapResolveStep(s32 *, s32 *, s32 *, s32, s32);
extern s32 WorldMapSelectAreaAtPosition(WorldMapPos *, s32);
extern void WorldMapFindZoneAtPosition(WorldMapPos *, s32, s32, u8 *, u8 *);
extern void WorldMapUpdateSpriteGroupFromActor(s32, WorldMapSlot *, WorldMapScreenPos *);
extern int WorldMapMoveActorTowardTarget(WorldMapSlot *);

/* WorldMapUpdateLeaderActorSlot, WorldMapModeInitActorSlot, WorldMapModeInitActorSlot2, WorldMapInitPartyActorSlot and WorldMapUpdateLeaderGearActorSlot
   each jr through a jtbl_ table of this unit; WorldMapUpdateActorSlot did too
   and is now C. The unit owns its .rodata (config/world_map.yaml), and cc1 emits a
   function's table where the function is in the file, so converting a stub keeps
   every table in place - only that function's own instructions and its table
   words change (proved with check_bin.sh for WorldMapUpdateActorSlot, whose table is
   8-aligned in the range). Check the parity first: WorldMapInitPartyActorSlot's table is at
   range+0x294, i.e. 4 mod 8, and converting it pads 4 bytes and shifts the whole
   overlay (measured round 451, see its park note). The unit's two last tables
   (WorldMapUpdateGearActorSlot's) sit at range+0x3BC, i.e. 4 mod 8, so they cannot be
   cc1 tables from this range: that function and the tail after it are
   src/world_map/main/misc11_b.c, whose .rodata range starts at 0xDE4. */
// MATCH: byte-identical (check_bin.sh world_map OK), objdiff 99.97% - the only differing
// row left is the second jump table's operand (retail names jtbl_80070620, this object
// says .rodata+0x108: same address, and 0x108 is where retail's second table sits).
// Two residuals closed here on top of the round-484/497 body (99.48%):
//   (a) the shared s16 scratch is the SAME variable as the case-18/42 loop counter: using
//       the existing "s16 i" for the WorldMapResolveStep result / zone index (no "zone" local at
//       all) puts retail's $a2 at every site, 99.54%. A separate s16 local gets $v1 - the
//       allocno's refs/live-length over the whole function decide its hand-out position.
//   (b) case 40 spells the stores targetX, targetZ, hidden, then SpritePlayAnimation, which
//       is what makes cc1 hoist the pSprite load (lw a0,0x4c(s0)) above the targetX store
//       as retail has it; hidden before targetZ moves it 4 slots late (99.54%).
// Also required, and still standing: "s32 result = 1;" declared FIRST (retail materialises
// it at instruction 4 and pScratch's 0x1F800000 in the beq delay slot); pScratch + 0x24
// written inline at each use (no pOut local) for retail's ori a0,s2,0x90 / lw v0,0x90(s2);
// the chained angle = drawAngle assignment in case 40; pActor[1].targetSlot / pActor[2].targetSlot in cases 8/9/16/17; the
// trailing "case 0x40: break;" that gives the state table retail's 65 entries; the
// WorldMapVec write-back for WorldMapResolveStep's output.
int WorldMapUpdateLeaderActorSlot(int index) {
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;
    s32 *pScratch = (s32 *)WORLD_MAP_SCRATCH_ADDRESS;
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    WorldMapTrail *pTrail;
    s16 i;

    switch (pActor->command) {
    case 3:
        pActor->command = 0;
        pActor->state = 1;
        break;
    case 2:
        pActor->command = 0;
        pActor->state = 0x28;
        break;
    case 6:
        pActor->command = 0;
        pActor->work.party.trailDelay++;
        if (g_WorldMapQueuedCharacterCount == pActor->work.party.trailDelay) {
            pActor->state = 0;
            g_WorldMapMode = 1;
            g_WorldMapZoneEntryCount = 0;
        }
        break;
    }
    switch (pActor->state) {
    case 0:
    case 1:
        if (((u8 *)&g_GameState.unk22B0)[1] == 0) {
            switch (WorldMapUpdateSlotTurnAndAreaEntry(pActor)) {
            case 1:
                pActor->state = 0x40;
                g_WorldMapLoopActive = 0;
                g_WorldMapAreaMode = 0;
                break;
            case 3:
                if (g_WorldMapZoneId == 7) {
                    pActor->state = 8;
                } else {
                    g_WorldMapZoneId = 4;
                    pActor->state = 0x10;
                }
                break;
            case 2:
            case 4:
            case 5:
                break;
            default:
                if ((pActor->dirX == 0) & (pActor->dirY == 0) & (pActor->dirZ == 0)) {
                    if (pActor->pSprite->animId != 0) {
                        SpritePlayAnimation(pActor->pSprite, 0);
                        WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP47);
                    }
                } else {
                    if (pActor->pSprite->animId != 1) {
                        SpritePlayAnimation(pActor->pSprite, 1);
                    }
                    WorldMapUpdateSpriteGroupFromActor(WORLD_MAP_SPRITE_GROUP47, pActor, (WorldMapScreenPos *)pScratch);
                }
                i = WorldMapResolveStep(&pActor->x, &pActor->dirX, pScratch + 0x24, pActor->moveSpeed << 12,
                                     g_WorldMapMode);
                if (i == 0) {
                    *(WorldMapVec *)&pActor->dirX = *(WorldMapVec *)(pScratch + 0x24);
                    i = WorldMapResolveStep(&pActor->x, &pActor->dirX, pScratch + 0x24,
                                         pActor->moveSpeed << 12, g_WorldMapMode);
                    if (i == 0) {
                        pActor->dirZ = 0;
                        pActor->dirX = 0;
                    }
                }
                if (i == 1) {
                    WorldMapFindZoneAtPosition((WorldMapPos *)(pScratch + 0x24), 0x10, 0x20,
                                               &g_WorldMapZoneProximity, &g_WorldMapZoneId);
                    if (g_WorldMapZoneId == 7) {
                        i = g_WorldMapZoneProximity + WORLD_MAP_ZONE_PROXIMITY_LEVEL_COUNT;
                    } else {
                        i = g_WorldMapZoneProximity;
                    }
                    if (g_WorldMapZoneTrailFlags[i] != 0) {
                        *(WorldMapVec *)&pActor->x = *(WorldMapVec *)(pScratch + 0x24);
                        if ((pActor->dirX | pActor->dirZ) != 0) {
                            i = (g_WorldMapTrailCursor + 1) & (WORLD_MAP_TRAIL_COUNT - 1);
                            pTrail = &g_WorldMapTrail[i];
                            g_WorldMapTrailCursor = i;
                            pTrail->vec = *(WorldMapVec *)&pActor->x;
                            pTrail->angle = pActor->angle;
                            WorldMapUpdateEncounterTimers();
                        }
                    }
                } else {
                    WorldMapFindZoneAtPosition((WorldMapPos *)&pActor->x, 0x10, 0x20, &g_WorldMapZoneProximity,
                                               &g_WorldMapZoneId);
                }
                WorldMapSelectAreaAtPosition(&pActor->x, 0);
                pActor->dirZ = 0;
                pActor->dirY = 0;
                pActor->dirX = 0;
                g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
                g_WorldMapPlayerAngle = pActor->angle;
                break;
            }
            g_WorldMapZoneEntryCount = 0;
            pActor->hidden = 0;
        } else {
            pActor->hidden = 1;
            pActor->x = g_WorldMapSlots[4].x;
            pActor->y = g_WorldMapSlots[4].y;
            pActor->z = g_WorldMapSlots[4].z;
            pActor->angle = g_WorldMapSlots[4].angle;
            WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP47);
        }
        break;
    case 2:
    case 3:
        pActor->x = g_WorldMapSlots[7].x;
        pActor->y = g_WorldMapSlots[7].y;
        pActor->z = g_WorldMapSlots[7].z;
        pActor->angle = g_WorldMapSlots[7].angle;
        break;
    case 8:
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            if (((u8 *)&g_GameState.unk22B0)[2] == 0) {
                WorldMapStartSlot(2, 1);
                pActor[1].targetSlot = g_WorldMapZoneId;
                WorldMapStartSlot(5, 8);
            } else {
                WorldMapStartSlot(5, 1);
                g_WorldMapSlots[5].targetSlot = g_WorldMapZoneId;
            }
        }
        pActor->state++;
        break;
    case 9:
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            if (((u8 *)&g_GameState.unk22B0)[3] == 0) {
                WorldMapStartSlot(3, 1);
                pActor[2].targetSlot = g_WorldMapZoneId;
                WorldMapStartSlot(6, 8);
            } else {
                WorldMapStartSlot(6, 1);
                g_WorldMapSlots[6].targetSlot = g_WorldMapZoneId;
            }
        }
        pActor->state++;
        break;
    case 10:
        if (g_GameState.partyMembers[0] != CHARACTER_ID_NONE) {
            if (WorldMapStartSlot(4, 8) != 0) {
                pActor->state = 0xD;
            }
        } else {
            pActor->state = 0xD;
        }
        break;
    case 13:
        WorldMapBuildDirectionFromPositions(&pActor->x, &g_WorldMapSlots[g_WorldMapZoneId].x, &pActor->dirX,
                                           &pActor->angle);
        pActor->work.party.targetX = g_WorldMapSlots[g_WorldMapZoneId].x >> 12;
        pActor->work.party.targetZ = g_WorldMapSlots[g_WorldMapZoneId].z >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        // falls through
    case 14:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
        g_WorldMapPlayerAngle = pActor->angle;
        WorldMapUpdateSpriteGroupFromActor(index + WORLD_MAP_SLOT_SPRITE_GROUP_BASE, pActor, (WorldMapScreenPos *)pScratch);
        break;
    case 15:
        if (WorldMapStartSlot(g_WorldMapZoneId, 4) != 0) {
            pActor->hidden = 1;
            pActor->state = 2;
            WorldMapDeactivateSpriteGroup(WORLD_MAP_SPRITE_GROUP47);
        }
        break;
    case 16:
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            if (WorldMapStartSlot(2, 1) != 0) {
                pActor[1].targetSlot = 5;
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 17:
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            if (WorldMapStartSlot(3, 1) != 0) {
                pActor[2].targetSlot = 6;
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 18:
        pTrail = g_WorldMapTrail;
        g_WorldMapTrailCursor = 0;
        pScratch[0xC] = g_GameState.fieldScriptMemory[0x16] << 12;
        pScratch[0xE] = g_GameState.fieldScriptMemory[0x17] << 12;
        pScratch[0xD] = WorldMapGetTilePlaneHeight(pScratch[0xC], pScratch[0xE]);
        *(u16 *)&pScratch[0x28] = *(u16 *)&g_GameState.partyActorAngles[0];
        for (i = WORLD_MAP_TRAIL_COUNT - 1; i != -1; i--) {
            pTrail->vec = *(WorldMapVec *)&pScratch[0xC];
            pTrail->angle = *(u16 *)&pScratch[0x28];
            pTrail++;
        }
        pActor->state = 0xD;
        break;
    case 40:
        pActor->x = g_GameState.fieldScriptMemory[0x16] << 12;
        pActor->z = g_GameState.fieldScriptMemory[0x17] << 12;
        pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
        pActor->angle = pActor->work.party.drawAngle = ((WorldMapPartyAngles *)g_GameState.partyActorAngles)->angle[0];
        pScratch[0] = pActor->x + rcos((s16)pActor->angle) * 0x30;
        pScratch[2] = pActor->z + (-rsin(pActor->angle)) * 0x30;
        WorldMapBuildDirectionFromPositions(&pActor->x, (WorldMapPos *)pScratch, &pActor->dirX, &pActor->angle);
        pActor->work.party.targetX = pScratch[0] >> 12;
        pActor->work.party.targetZ = pScratch[2] >> 12;
        pActor->hidden = 0;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        break;
    case 41:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            SpritePlayAnimation(pActor->pSprite, 0);
            pActor->dirZ = 0;
            pActor->dirY = 0;
            pActor->dirX = 0;
            pActor->state++;
        }
        g_WorldMapScrollTarget = *(VECTOR *)&pActor->x;
        g_WorldMapPlayerAngle = pActor->angle;
        break;
    case 42:
        pTrail = g_WorldMapTrail;
        ((u8 *)&g_GameState.unk22B0)[1] = 0;
        pActor->work.party.trailDelay = 1;
        g_WorldMapTrailCursor = 0;
        *(WorldMapVec *)pScratch = *(WorldMapVec *)&pActor->x;
        *(u16 *)&pScratch[0x28] = pActor->angle;
        for (i = WORLD_MAP_TRAIL_COUNT - 1; i != -1; i--) {
            pTrail->vec = *(WorldMapVec *)pScratch;
            pTrail->angle = *(u16 *)&pScratch[0x28];
            pTrail++;
        }
        pActor->state++;
        // falls through
    case 43:
        switch (g_WorldMapQueuedCharacterCount) {
        case 1:
            pActor->state = 1;
            break;
        case 2:
            if (((u8 *)&g_GameState.unk22B0)[2] == 0) {
                pActor->state++;
            }
            break;
        case 3:
            if ((((u8 *)&g_GameState.unk22B0)[2] | ((u8 *)&g_GameState.unk22B0)[3]) == 0) {
                pActor->state++;
            }
            break;
        }
        break;
    case 44:
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            if (WorldMapStartSlot(2, 5) != 0) {
                pActor->state++;
            }
        } else {
            pActor->state++;
        }
        break;
    case 45:
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            if (WorldMapStartSlot(3, 5) != 0) {
                pActor->state = 0x40;
            }
        } else {
            pActor->state = 0x40;
        }
        break;
    case 0x40:
        break;
    }
    g_GameState.worldMapPosX = pActor->x >> 12;
    g_GameState.worldMapPosZ = pActor->z >> 12;
    g_GameState.worldMapPlayerRotation = pActor->angle;
    if (pActor->hidden == 0) {
        WorldMapAddShadow(0, &pActor->x);
    }
    return result;
}

int WorldMapModeInitActorSlot(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 mode;
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;

    if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
        pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[1], 0x110, 0x1E0, 0x150, 0x100, 0x40);
        SpritePlayAnimation(pActor->pSprite, 0);
        SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
        pActor->pSprite->flags &= ~4;
        pActor->hidden = 0;
    } else {
        pActor->hidden = 1;
        result = WORLD_MAP_SLOT_STATE_IDLE;
    }
    pActor->x = g_GameState.worldMapPosX << 12;
    pActor->z = g_GameState.worldMapPosZ << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    pActor->dirZ = 0;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->angle = g_GameState.worldMapPlayerRotation;
    mode = g_WorldMapMode;
    pActor->moveSpeed = WORLD_MAP_PLAYER_MOVE_SPEED;
    pActor->work.party.trailDelay = WORLD_MAP_CHARACTER1_TRAIL_DELAY;
    pActor->work.party.drawAngle = pActor->angle;
    switch (mode) {
    case 1:
    case 2:
    case 3:
        if (g_GameState.gearRide[1] == 0) {
            pActor->x = g_WorldMapPlayerPosition.vx;
            pActor->z = g_WorldMapPlayerPosition.vz;
            pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
            pActor->angle = g_WorldMapPlayerRotation;
        } else {
            pActor->state = 1;
            pActor->hidden = 1;
        }
        break;
    case 4:
    case 5:
    case 6:
        pActor->state = 3;
        pActor->hidden = 1;
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            g_GameState.gearRide[1] = 1;
        }
        break;
    case 7:
        pActor->state = 2;
        pActor->hidden = 1;
        if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
            g_GameState.gearRide[1] = 1;
        }
        break;
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
        break;
    }
    return result;
}

int WorldMapModeInitCharacterSprite1(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;

    if (g_GameState.partyMembers[1] != CHARACTER_ID_NONE) {
        pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[1], 0x110, 0x1E0, 0x150, 0x100, 0x40);
        SpritePlayAnimation(pActor->pSprite, 0);
        SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
        pActor->pSprite->flags &= ~4;
    } else {
        result = WORLD_MAP_SLOT_STATE_IDLE;
    }
    return result;
}

int WorldMapInitCharacterSlotSprite(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    u16 angle;

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[1], 0x110, 0x1E0, 0x150, 0x100, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
    pActor->pSprite->flags &= ~4;
    pActor->x = g_GameState.worldMapPosX << 12;
    pActor->z = g_GameState.worldMapPosZ << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    angle = g_GameState.worldMapPlayerRotation;
    pActor->hidden = 1;
    pActor->moveSpeed = WORLD_MAP_PLAYER_MOVE_SPEED;
    pActor->state = 2;
    pActor->dirZ = 0;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->work.party.trailDelay = WORLD_MAP_CHARACTER1_TRAIL_DELAY;
    pActor->angle = angle;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapUpdateActorSlot(int index) {
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;
    WorldMapPos *pScratch = (WorldMapPos *)WORLD_MAP_SCRATCH_ADDRESS;
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    WorldMapSlot *pTarget;
    WorldMapTrail *pTrail;
    u16 angle;

    switch (pActor->command) {
    case 1:
        pTarget = &g_WorldMapSlots[pActor->targetSlot];
        pActor->command = 0;
        pActor->state = 8;
        break;
    case 2:
        pActor->command = 0;
        pActor->state = 0x28;
        break;
    case 3:
        pActor->command = 0;
        pActor->state = 1;
        break;
    case 5:
        pActor->command = 0;
        pActor->state = 0x30;
        break;
    }
    switch (pActor->state) {
    case 0:
    case 1:
        if (((u8 *)&g_GameState.unk22B0)[index] == 0) {
            pTrail = &g_WorldMapTrail[(g_WorldMapTrailCursor - pActor->work.party.trailDelay) & (WORLD_MAP_TRAIL_COUNT - 1)];
            if ((pActor->x == pTrail->vec.x) & (pActor->y == pTrail->vec.y) &
                (pActor->z == pTrail->vec.z)) {
                if (pActor->pSprite->animId != 0) {
                    SpritePlayAnimation(pActor->pSprite, 0);
                    WorldMapDeactivateSpriteGroup(index + WORLD_MAP_SLOT_SPRITE_GROUP_BASE);
                }
            } else {
                if (pActor->pSprite->animId != 1) {
                    SpritePlayAnimation(pActor->pSprite, 1);
                }
                WorldMapUpdateSpriteGroupFromActor(index + WORLD_MAP_SLOT_SPRITE_GROUP_BASE, pActor, (WorldMapScreenPos *)pScratch);
            }
            pActor->x = pTrail->vec.x;
            pActor->y = pTrail->vec.y;
            pActor->z = pTrail->vec.z;
            pActor->angle = pTrail->angle;
            pActor->hidden = 0;
        } else {
            pTarget = &g_WorldMapSlots[index + 3];
            pActor->x = pTarget->x;
            pActor->y = pTarget->y;
            pActor->z = pTarget->z;
            pActor->angle = pTarget->angle;
            pActor->hidden = 1;
            WorldMapDeactivateSpriteGroup(index + WORLD_MAP_SLOT_SPRITE_GROUP_BASE);
        }
        break;
    case 2:
        pActor->x = g_WorldMapSlots[7].x;
        pActor->y = g_WorldMapSlots[7].y;
        pActor->z = g_WorldMapSlots[7].z;
        pActor->angle = g_WorldMapSlots[7].angle;
        break;
    case 8:
        WorldMapBuildDirectionFromPositions(&pActor->x, &pTarget->x, &pActor->dirX, &pActor->angle);
        pActor->work.party.targetX = pTarget->x >> 12;
        pActor->work.party.targetZ = pTarget->z >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        /* falls through */
    case 9:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        WorldMapUpdateSpriteGroupFromActor(index + WORLD_MAP_SLOT_SPRITE_GROUP_BASE, pActor, (WorldMapScreenPos *)pScratch);
        break;
    case 10:
        if (WorldMapStartSlot(pActor->targetSlot, 4)) {
            pActor->hidden = 1;
            pActor->state = 2;
            WorldMapDeactivateSpriteGroup(index + WORLD_MAP_SLOT_SPRITE_GROUP_BASE);
        }
        break;
    case 40:
        pActor->x = g_GameState.fieldScriptMemory[0x13 + index * 3] << 12;
        pActor->z = g_GameState.fieldScriptMemory[0x14 + index * 3] << 12;
        pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
        angle = (&g_GameState.worldMapPlayerRotation)[index];
        pActor->work.party.drawAngle = angle;
        pActor->angle = angle;
        pScratch->x = pActor->x + rcos((s16)angle) * 0x30;
        pScratch->z = pActor->z + (-rsin(pActor->angle)) * 0x30;
        WorldMapBuildDirectionFromPositions(&pActor->x, pScratch, &pActor->dirX, &pActor->angle);
        pActor->work.party.targetX = pScratch->x >> 12;
        pActor->work.party.targetZ = pScratch->z >> 12;
        pActor->hidden = 0;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        /* falls through */
    case 41:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        break;
    case 42:
        ((u8 *)&g_GameState.unk22B0)[index] = 0;
        pActor->state = 0x40;
        break;
    case 48:
        WorldMapBuildDirectionFromPositions(&pActor->x, &g_WorldMapSlots[1].x, &pActor->dirX,
                                           &pActor->angle);
        pActor->work.party.targetX = g_WorldMapSlots[1].x >> 12;
        pActor->work.party.targetZ = g_WorldMapSlots[1].z >> 12;
        SpritePlayAnimation(pActor->pSprite, 1);
        pActor->state++;
        /* falls through */
    case 49:
        if (WorldMapMoveActorTowardTarget(pActor) == 3) {
            pActor->state++;
        }
        break;
    case 50:
        if (WorldMapStartSlot(1, 6)) {
            pActor->state = 0;
        }
        break;
    case 64:
        /* reached from case 42; nothing to do, it falls through to the tail */
        break;
    }
    if (pActor->hidden == 0) {
        WorldMapAddShadow(0, &pActor->x);
    }
    return result;
}

int WorldMapModeInitActorSlot2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;
    s32 mode;

    if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
        pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[2], 0x120, 0x1E0, 0x160, 0x100, 0x40);
        SpritePlayAnimation(pActor->pSprite, 0);
        SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
        pActor->pSprite->flags &= ~4;
        pActor->hidden = 0;
    } else {
        pActor->hidden = 1;
        result = WORLD_MAP_SLOT_STATE_IDLE;
    }
    pActor->x = g_GameState.worldMapPosX << 12;
    pActor->z = g_GameState.worldMapPosZ << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    pActor->dirZ = 0;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->angle = g_GameState.worldMapPlayerRotation;
    mode = g_WorldMapMode;
    pActor->moveSpeed = WORLD_MAP_PLAYER_MOVE_SPEED;
    pActor->work.party.trailDelay = WORLD_MAP_CHARACTER2_TRAIL_DELAY;
    pActor->work.party.drawAngle = pActor->angle;
    switch (mode) {
    case 1:
    case 2:
    case 3:
        if (g_GameState.gearRide[2] == 0) {
            pActor->x = g_WorldMapPlayerPosition.vx;
            pActor->z = g_WorldMapPlayerPosition.vz;
            pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
            pActor->angle = g_WorldMapPlayerRotation;
        } else {
            pActor->state = 1;
            pActor->hidden = 1;
        }
        break;
    case 4:
    case 5:
    case 6:
        pActor->state = 3;
        pActor->hidden = 1;
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            g_GameState.gearRide[2] = 1;
        }
        break;
    case 7:
        pActor->state = 2;
        pActor->hidden = 1;
        if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
            g_GameState.gearRide[2] = 1;
        }
        break;
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
        break;
    }
    return result;
}

int WorldMapModeInitCharacterSprite2(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    s32 result = WORLD_MAP_SLOT_STATE_UPDATE;

    if (g_GameState.partyMembers[2] != CHARACTER_ID_NONE) {
        pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[2], 0x120, 0x1E0, 0x160, 0x100, 0x40);
        SpritePlayAnimation(pActor->pSprite, 0);
        SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
        pActor->pSprite->flags &= ~4;
    } else {
        result = WORLD_MAP_SLOT_STATE_IDLE;
    }
    return result;
}

// 93.37% (248 bytes, retail 248). Round 186: re-parked with the current field names
// (pSprite, x, y, z, state, moveSpeed, trailDelay, angle) - it now builds, and
// re-measured live it is still 93.37, so the number is real (the old park text used
// unk4C/unk28/... and did not compile). Byte-identical apart from the same three
// prologue insns as WorldMapInitCharacterSlotSprite: retail shifts the index into v1 between the 0x120
// and 0x1E0 argument setup and keeps 0x40 in v0 until the sw in front of the jal; gcc
// stores 0x40 right after li 0x40 and shifts into v0 afterwards. The tail is
// byte-identical; -O2 sched2 post-reload makes this a whole-function context effect.
// Round 402 measured the same wall from the other side: the residual is a WAR dependency - gcc
// puts the index shift in v0 and that pins sw v0,0x14(sp) before it, where retail's shift is in
// v1 and its store sits last. Re-measured live with a top-declared u16 angle (not the nested
// block below): 93.37%, 62 insns, retail's 248 bytes. Park it.
int WorldMapInitCharacter2SlotSprite(int index) {
    WorldMapSlot *pActor = &g_WorldMapSlots[index];
    u16 angle;

    pActor->pSprite = SpriteAllocFromAnimFile(g_WorldMapPartyActorAnimFiles[2], 0x120, 0x1E0, 0x160, 0x100, 0x40);
    SpritePlayAnimation(pActor->pSprite, 0);
    SpriteSetScale(pActor->pSprite, WORLD_MAP_PLAYER_SPRITE_SCALE);
    pActor->pSprite->flags &= ~4;
    pActor->x = g_GameState.worldMapPosX << 12;
    pActor->z = g_GameState.worldMapPosZ << 12;
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    angle = g_GameState.worldMapPlayerRotation;
    pActor->hidden = 1;
    pActor->moveSpeed = WORLD_MAP_PLAYER_MOVE_SPEED;
    pActor->state = 2;
    pActor->dirZ = 0;
    pActor->dirY = 0;
    pActor->dirX = 0;
    pActor->work.party.trailDelay = WORLD_MAP_CHARACTER2_TRAIL_DELAY;
    pActor->angle = angle;
    return WORLD_MAP_SLOT_STATE_UPDATE;
}

int WorldMapMoveActorTowardTarget(WorldMapSlot *pActor) {
    s32 dx;
    s32 dz;
    s32 result = 0;

    dx = pActor->work.party.targetX - (pActor->x >> 12);
    if ((dx < 0 ? -dx : dx) >= WORLD_MAP_ACTOR_ARRIVE_DISTANCE) {
        pActor->x += pActor->dirX * (pActor->moveSpeed / 2);
    } else {
        result = 1;
    }
    dz = pActor->work.party.targetZ - (pActor->z >> 12);
    if ((dz < 0 ? -dz : dz) >= WORLD_MAP_ACTOR_ARRIVE_DISTANCE) {
        pActor->z += pActor->dirZ * (pActor->moveSpeed / 2);
    } else {
        result |= 2;
    }
    WorldMapWrapPosition(&pActor->x);
    pActor->y = WorldMapGetTilePlaneHeight(pActor->x, pActor->z);
    return result;
}

void WorldMapQueueZoneEntry(s32 slotIndex, s32 *pPosition, s16 radius, s16 height) {
    WorldMapZoneEntry *pEntry = &g_WorldMapZoneEntries[g_WorldMapZoneEntryCount];

    pEntry->id = slotIndex;
    pEntry->x = pPosition[0];
    pEntry->y = pPosition[1];
    pEntry->z = pPosition[2];
    pEntry->height = height;
    pEntry->radius = radius;
    g_WorldMapZoneEntryCount = (g_WorldMapZoneEntryCount + 1) & (WORLD_MAP_ZONE_ENTRY_COUNT - 1);
}

void WorldMapFindZoneAtPosition(WorldMapPos *pPos, s32 radius, s32 height, u8 *pProximity, u8 *pZoneId) {
    WorldMapZoneEntry *pEntry = g_WorldMapZoneEntries;
    s32 i;
    WorldMapPos diff;
    WorldMapPos unused;
    s32 pos;
    s32 base;
    s32 dist;

    *pProximity = 0;
    *pZoneId = 0;
    if (g_WorldMapZoneEntryCount > 0) {
        for (i = 0; i < g_WorldMapZoneEntryCount; i++, pEntry++) {
            pos = pPos->y;
            if (pos < pEntry->y) {
                base = pos - (height << 12);
                pos = pEntry->y;
            } else {
                base = pEntry->y - (pEntry->height << 12);
            }
            if (((pos - base) >> 12) < height + pEntry->height) {
                diff.x = (pEntry->x - pPos->x) >> 12;
                diff.z = (pEntry->z - pPos->z) >> 12;
                WorldMapWrapDeltaScaled(&diff);
                dist = SquareRoot0(diff.x * diff.x + diff.z * diff.z);
                if (dist < pEntry->radius + radius) {
                    *pProximity = WORLD_MAP_ZONE_PROXIMITY_INSIDE;
                    *pZoneId = pEntry->id;
                    break;
                } else if (dist < pEntry->radius + radius + 0x10) {
                    *pProximity = WORLD_MAP_ZONE_PROXIMITY_NEAR;
                    *pZoneId = pEntry->id;
                    break;
                }
            }
        }
    }
}

void WorldMapUpdateSpriteGroupFromActor(s32 groupIndex, WorldMapSlot *pActor, WorldMapScreenPos *pPos) {
    if (WorldMapGetTileHalfIndex(&pActor->x) == 3) {
        pPos->x = pActor->x >> 12;
        pPos->y = pActor->y >> 12;
        pPos->z = pActor->z >> 12;
        pPos->rotZ = 0;
        pPos->rotX = 0;
        pPos->rotY = pActor->work.party.drawAngle;
        WorldMapInitSpriteGroupSprites(groupIndex, &pPos->x, &pPos->rotX);
    } else {
        WorldMapDeactivateSpriteGroup(groupIndex);
    }
}

void WorldMapInitActorSpriteBySlot(WorldMapSlot *pActor, int index) {
    WorldMapActorSprite *pSprite;

    pSprite = SpriteAllocFromAnimFile(g_WorldMapActorAnimFiles[index], g_WorldMapGearSpriteClutX[index], g_WorldMapGearSpriteClutY[index], g_WorldMapGearSpriteTexX[index],
                            g_WorldMapGearSpriteTexY[index], 0x40);
    pActor->pSprite = pSprite;
    if (g_GameState.gearRide[index] == 1) {
        SpritePlayAnimation(pSprite, 0);
    } else {
        SpritePlayAnimation(pSprite, 3);
    }
    SpriteSetScale(pActor->pSprite, WORLD_MAP_ACTOR_SPRITE_SCALE);
    pActor->pSprite->flags &= ~4;
}
