#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/model.h"
#include "world_map/world_map.h"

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
    /* 0x00 */ u32 unk0;
    /* 0x04 */ s16 command;
    /* 0x06 */ u8 unk6[0x1A];
    /* 0x20 */ s16 state;
    /* 0x22 */ u16 pad22;
    /* 0x24 */ s16 hidden;
    /* 0x26 */ u16 pad26;
    /* 0x28 */ s32 x;
    /* 0x2C */ s32 y;
    /* 0x30 */ s32 z;
    /* 0x34 */ s32 unk34;
    /* 0x38 */ s32 dirX;
    /* 0x3C */ s32 dirY;
    /* 0x40 */ s32 dirZ;
    /* 0x44 */ s32 unk44;
    /* 0x48 */ s16 angle;
    /* 0x4A */ u16 pad4A;
    /* 0x4C */ void *pSprite;
    /* 0x50 */ s32 red; // sprite-set slots' tint red; script slots keep their command cursor here
    /* 0x54 */ s32 green;
    /* 0x58 */ s32 blue;
    /* 0x5C */ s32 redStep; // sprite-set slots' red tint step; script slots keep the current facing angle here
    /* 0x60 */ s32 greenStep;
    /* 0x64 */ s32 unk64;
    /* 0x68 */ s32 rotY;
    /* 0x6C */ s32 scaleAngle;
    /* 0x70 */ s32 scale;
    /* 0x74 */ s32 scaleStep;
    /* 0x78 */ u32 unk78;
    /* 0x7C */ s32 unk7C;
} WorldMapActor; // Size: 0x80

typedef struct {
    /* 0x0 */ u8 r;
    /* 0x1 */ u8 g;
    /* 0x2 */ u8 b;
    /* 0x3 */ u8 a;
} FadeParams; // Size: 0x4, alignment 1

// 12.4 fixed point world map position; a normal (x, y, z) shares this layout.
typedef struct {
    /* 0x0 */ s32 x;
    /* 0x4 */ s32 y;
    /* 0x8 */ s32 z;
} WorldMapPos; // Size: 0xC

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

// One triangle of a sprite set's mesh: three indices into WorldMapMesh::pVerts.
typedef struct {
    /* 0x0 */ s16 vert[3];
    /* 0x6 */ u8 unk6[6];
    /* 0xC */ u16 kind;
} WorldMapTriangle; // Size: 0xE

typedef struct {
    /* 0x0 */ s32 unk0;
    /* 0x4 */ SVECTOR *pVerts;
    /* 0x8 */ WorldMapTriangle tris[1];
} WorldMapMesh; // Size: 0x16

typedef struct WorldMapEntry {
    /* 0x00 */ s16 hidden;
    /* 0x02 */ s16 partIndex;
    /* 0x04 */ u16 flags;
    /* 0x06 */ u16 pad6;
    /* 0x08 */ s32 x;
    /* 0x0C */ s32 y;
    /* 0x10 */ s32 z;
    /* 0x14 */ u8 unk14[4];
    /* 0x18 */ SVECTOR rot;
    /* 0x20 */ MATRIX mat;
    /* 0x40 */ ModelPart *pModel;
    /* 0x44 */ WorldMapMesh *pMesh;
    /* 0x48 */ void *pPackets[2]; // prim lists, [0] source and [1] destination; g_WorldMapPrimPacketIndex picks one
    /* 0x50 */ struct WorldMapEntry *pParent;
} WorldMapEntry; // Size: 0x54

extern WorldMapActor *g_WorldMapSlots; // actors, 0x80 apart
extern WorldMapEntry *g_WorldMapGroups; // sprite sets, 0x54 apart
extern s16 g_WorldMapSpriteSetCount; // g_WorldMapGroups entry count
extern s32 g_WorldMapPrimPacketIndex;
extern s16 D_8009AABC[];
extern s16 D_8009AB48[];
extern s16 D_8009ABD4[];
typedef struct {
    /* 0x00 */ VECTOR scale;
    /* 0x10 */ u8 unk10[0x90];
    /* 0xA0 */ SVECTOR rot;
    /* 0xA8 */ u8 unkA8[0x48];
    /* 0xF0 */ MATRIX mat;
} WorldMapModel; // Size: 0x110

typedef struct {
    /* 0x00 */ u8 unk0[0x20];
    /* 0x20 */ MATRIX mat;
} WorldMapModelOut; // Size: 0x40

// Partial view of the GTE work area in the scratchpad at 0x1F800000.
extern s16 D_8009D718[];

typedef struct {
    /* 0x00 */ VECTOR vert0; // first RotTrans output
    /* 0x10 */ VECTOR scale; // ScaleMatrix output, later the second RotTrans output
    /* 0x20 */ VECTOR vert2; // third RotTrans output
    /* 0x30 */ u8 unk30[0xC0];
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
    /* 0x3C */ s32 unk3C;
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

extern u8 D_8009AC60[];
extern ModelFileHeader *g_WorldMapModelData;
extern WorldMapSpriteSetTable *g_WorldMapSpriteSetTable;
extern s32 *g_WorldMapModelRelocs;
extern s16 g_WorldMapModelPointerCount;
extern MATRIX D_8009A140;
extern MATRIX g_WorldMapLightMatrix;
extern s32 g_GfxOTDepthShift;
extern s32 g_WorldMapStepTriangleIndex;
extern s32 g_WorldMapStepSpriteSet;

extern void ModelPartFreeLightData(void *pModelPart);
extern int Vsync(int mode);
extern void WorldMapFreeGridImages(void);
extern void WorldMapUpdateLoadQueue(void);
extern void WorldMapSetGridPosition(void *p);
extern s32 WorldMapGetQueuedLoadCount(void);
extern s32 func_80084DB8(WorldMapPos *pPos, s32 setIndex);
extern void WorldMapBuildSpritePrims(WorldMapEntry *pEntry, POLY_FT3 *pPrim, s32 count, s32 abr);
extern s32 g_WorldMapRotationMatrixValid;
extern s32 g_WorldMapCameraHeight;
extern s32 g_WorldMapFadeLevel;
extern void HeapFree(void *pMem);
extern void *HeapAlloc(u_int allocSize, u_int allocFlags);
extern void *g_MenuSedsFile;
extern s32 g_WorldMapWorkBuffer1;
extern s32 g_WorldMapWorkBuffer2;
extern s32 g_WorldMapTilePrimBuffer;
extern s32 g_WorldMapTilePrimBufferCopy;
extern s32 g_WorldMapDecompressedMapData;
extern s16 g_NextMapId;
extern s16 g_NextMapRotationY;
extern s16 g_NextMapFlags;
extern s32 g_WorldMapExitFlag;
extern void SoundStopAllElements(void);
extern void SoundRemoveSedsEntry(void *p);
extern void WorldMapFreeTileVertexBuffers(void);
extern void WorldMapFreeSemiTransPrimBuffers(void);
extern void WorldMapFreeTileAnimEntries(void);
extern void WorldMapFreeFrameAnimEntries(void);
extern void WorldMapFreeSpriteGroupTable(void);
extern void WorldMapFreePrimTemplateBuffers(void);
extern void WorldMapFreeSlotPool(void);
extern void WorldMapFreeSpriteSets(void);
extern void ModelLoadTextureBlock(void *pBlock);
extern void func_800931D8(u8 *pSrc, u8 *pDst, s32 count, u8 *pFactors);
extern void *g_WorldMapLoadedFileData;
extern u16 g_WorldMapTextureClutIds[];
extern FadeParams g_WorldMapClutFadeFactors;

extern MATRIX g_WorldMapIdentityMatrix;
extern MATRIX g_WorldMapModeMatrix;
extern s32 g_WorldMapTpageAbr;
extern s32 g_WorldMapDrawMode;
extern s32 g_WorldMapMode4EntryTriggered;
extern void (*g_WorldMapWrapPositionsCallback)(void);
extern void WorldMapWrapTileVertexPositions(void);
extern void WorldMapInitGfxEnv(void);
extern void WorldMapDrawFadeFrames(int, int, int, int);
extern int ArchiveDataSync(void);
extern void WorldMapDecompressMapData(void);
extern void WorldMapAllocSlotPool(void);
extern void WorldMapComputeClipPlaneVectors(void);
extern int ArchiveCdDataSync(int);
extern void WorldMapLoadSedsBank(void);
extern void WorldMapLoadTextureClut(void);
extern void WorldMapInitSpriteSets(void);
extern void WorldMapLoadClutAndTpageIds(void);
extern void func_800736DC(void);
extern void WorldMapAllocTileVertexBuffers(void);
extern void WorldMapInitTileAnimEntries(void);
extern void WorldMapInitFrameAnimEntries(void);
extern void WorldMapSetupMapPrims(void);
extern void WorldMapInitSpriteGroupTables(void);
extern void SoundAddSedsEntry(void *);
extern int ArchiveSetIndex(int, int);
extern void WorldMapAddSlot(void *, void *);
extern void WorldMapInitTilePrimBuffers(void);
extern void WorldMapInitPrimTemplateBuffers(void);
extern void WorldMapAllocSemiTransPrimBuffers(void);
extern void WorldMapInitRandomTimers(void);
extern void WorldMapModeInitFadeRect(void);
extern void func_800925A0(void);
extern void WorldMapRunSlotScript(void);
extern void WorldMapEnterNop(void);
extern void WorldMapUpdateFrameWithParticles(void);
extern s32 WorldMapSetActorParams(s32);
extern s32 func_8008390C(s32);
extern s32 WorldMapInterpolatePlaneHeight(WorldMapPos *p0, WorldMapPos *p1, WorldMapPos *p2);
extern s32 func_80083A00(s32);
extern void WorldMapBuildPathFrame(s16 *pOut, s32 *pSrc, s32 nHeight, u16 *pAngles);
extern void WorldMapApproachViewRotation(WorldMapActor *pActor, void *pScratch);
extern void WorldMapApproachHeight(WorldMapActor *pActor, void *pScratch);
extern void WorldMapApproachScrollTarget(WorldMapActor *pActor, void *pScratch);
extern void WorldMapDeactivateSpriteGroup(s32 arg0);
extern s32 WorldMapApproachValue(s32 arg0, s32 arg1, s32 arg2);
extern void WorldMapInitSpriteGroupSprites(s32 arg0, SVECTOR *pPos, s16 *pRot);
extern s32 WorldMapSetActorPosition(s32);
extern s32 WorldMapUpdateSlotSpriteGroups(s32);
extern u8 *g_WorldMapRenderContext;
extern MATRIX g_WorldMapViewMatrix;
extern void WorldMapWrapDelta(void *pDelta);
extern void WorldMapWrapDeltaScaled(WorldMapPos *pDelta);
extern void ModelRenderPacket(ModelPart *pPart, void *pPacket, u_long *pOt, s32 mode);
extern s16 D_8009AD2C[];
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern void func_800223B0(void *p, s32 angle);
extern void SpriteDrawFrame(void *p, u32 *pTbl);
extern void GfxSetBaseMatrix(MATRIX *p);
extern void AnimScriptTick(void *p);

s32 func_8008390C(s32 arg0) {
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];

    pActor->unk7C = 0x1000;
    pActor->x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = g_WorldMapPlayerPosition.vx;
    pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = g_WorldMapPlayerPosition.vy;
    pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = g_WorldMapPlayerPosition.vz;
    pActor->state = 0;
    pActor->command = 0;
    pActor->redStep = 0x960000;
    g_WorldMapCameraRot->vx = -0x20;
    g_WorldMapCameraRot->vy = 0x400;
    g_WorldMapCameraRot->vz = 0;
    pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
    pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
    g_WorldMapFadeLevel = 0x78;
    pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraHeight = 0x960000;
    return 1;
}

s32 func_80083A00(s32 arg0) {
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];
    s32 shake;

    switch (pActor->command) {
    case 1:
        pActor->state = 1;
        pActor->command = 0;
        pActor->redStep = 0x960000;
        g_WorldMapCameraRot->vx = -0x20;
        g_WorldMapCameraRot->vy = 0x400;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapCameraHeight = 0x960000;
        pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
        pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
        pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
        break;
    case 2:
        pActor->state = 2;
        pActor->command = 0;
        pActor->redStep = 0x180000;
        g_WorldMapCameraRot->vx = 0x40;
        g_WorldMapCameraRot->vy = 0x1A0;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapCameraHeight = 0x180000;
        pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
        pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
        pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0xA0000;
        break;
    case 3:
        pActor->state = 3;
        pActor->command = 0;
        pActor->redStep = 0x120000;
        g_WorldMapCameraRot->vx = -0x2A0;
        g_WorldMapCameraRot->vy = 0x6A0;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapCameraHeight = 0x120000;
        pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
        pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
        pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
        pActor->x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = 0x1700000;
        g_WorldMapScroll.vx += 0x1700000 - g_WorldMapPlayerPosition.vx;
        break;
    case 4:
        pActor->state = 4;
        pActor->command = 0;
        pActor->redStep = 0x180000;
        g_WorldMapCameraRot->vx = -0x10;
        g_WorldMapCameraRot->vy = 0xA50;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapCameraHeight = 0x180000;
        pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
        pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
        pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
        pActor->x = g_WorldMapScrollTarget.vx = g_WorldMapCameraTarget.vx = 0x1800000;
        pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = 0x1900000;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0x80000;
        g_WorldMapScroll.vx += 0x100;
        g_WorldMapScroll.vz -= 0x100;
        break;
    case 5:
        pActor->state = 5;
        pActor->command = 0;
        pActor->redStep = 0x260000;
        g_WorldMapCameraRot->vx = -0x100;
        g_WorldMapCameraRot->vy = 0x670;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapCameraHeight = 0x260000;
        pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
        pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
        pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0x110000;
        pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = 0x1A80000;
        g_WorldMapScroll.vz += 0x180;
        break;
    case 6:
        pActor->state = 6;
        pActor->command = 0;
        pActor->redStep = 0x620000;
        g_WorldMapCameraRot->vx = -0x80;
        g_WorldMapCameraRot->vy = 0xA70;
        g_WorldMapCameraRot->vz = 0;
        g_WorldMapCameraHeight = 0x620000;
        pActor->dirX = pActor->red = g_WorldMapCameraRot->vx << 12;
        pActor->dirY = pActor->green = g_WorldMapCameraRot->vy << 12;
        pActor->dirZ = pActor->blue = g_WorldMapCameraRot->vz << 12;
        pActor->y = g_WorldMapScrollTarget.vy = g_WorldMapCameraTarget.vy = -0x120000;
        pActor->z = g_WorldMapScrollTarget.vz = g_WorldMapCameraTarget.vz = 0x1980000;
        g_WorldMapScroll.vz -= 0x100;
        break;
    }
    if (g_WorldMapRotationMatrixValid == 0) {
        WorldMapBuildPathFrame(&g_WorldMapPathFrame, &g_WorldMapCameraTarget, g_WorldMapCameraHeight,
                      (u16 *)g_WorldMapCameraRot);
    }
    switch (pActor->state) {
    case 0:
    case 2:
    case 3:
    case 4:
    case 6:
        break;
    case 1:
        pActor->red = WorldMapApproachValue(pActor->red, -0x400000, -0x8000);
        pActor->green = WorldMapApproachValue(pActor->green, 0, -0x8000);
        pActor->redStep = WorldMapApproachValue(pActor->redStep, 0x380000, 0xFFFF3000);
        break;
    case 5:
        pActor->red = WorldMapApproachValue(pActor->red, 0x200000, 0x2000);
        break;
    }
    WorldMapApproachViewRotation(pActor, pScratch);
    WorldMapApproachHeight(pActor, pScratch);
    WorldMapApproachScrollTarget(pActor, pScratch);
    shake = rand() % (pActor->unk7C >> 12);
    shake -= pActor->unk7C >> 13;
    *(s16 *)(pScratch + 0xA2) = shake;
    g_WorldMapPathFrame.eye.vy += shake;
    g_WorldMapPathFrame.at.vy += *(u16 *)(pScratch + 0xA2);
    return 1;
}












// ROUND 637: best score 78.38 percent, 245 differing lines, but 1492 bytes / 373
// insns against retail's 0x5E4 = 1508 bytes / 377, so it is 4 insns SHORT and can
// not link - this park is a SCORE best, not a size best. The previous exact-size
// body (77.89 percent, 1508 bytes / 377, 273 differing lines) is the state before
// this run (it is parked in this file's previous commit) and is the base to use
// for a size-first attack. What changed and why, in the order it was measured:
// - the Z-angle read became a LOCAL read before the two Z stores:
//       g_WorldMapCameraHeight = C;
//       angleZ = *(s16 *)&g_WorldMapViewRotationZ;   // keeps retail's lh
//       pActor->blue = angleZ << 12;
//       pActor->dirZ = angleZ << 12;
//   That is what puts retail's per-arm  lui at / sw v1 (cameraHeight) in the
//   Z-load's delay slot and fills the arm-ending j slot with the dirZ store.
//   The read MUST be a signed lvalue read: as a u16 local cc1 emits lhu + sll 16 +
//   sra 4 (76.43, 1520 bytes / 380) and (s16)g_WorldMapViewRotationZ into an s16
//   local gives the same lhu family; only the s16 pointer read gives lh + sll 12.
//   With the store statement BEFORE the read (as parked) it scores 78.38 / 1492 /
//   373; with it AFTER the read it scored 77.81 / 1504 / 376 and 270 lines - the
//   store then lands two slots late and leaves the lh slot a nop.
// - the four arms 0-3 are the ones that carry this shape; arms 4/5 keep retail's
//   end-of-arm cameraHeight store and are unchanged.
// Closed this round, one scored run each, do not repeat:
// - every do { } while (0) barrier in this body is load-bearing: removing the one
//   after redStep gives 75.77 / 281 lines, after dirX 69.59 / 365, after dirY
//   66.05 / 358 (that one also costs 4 insns of size).
// - a pointer local for the D_8009BD42 accumulator in the tail: as
//   u16 *pShake = &D_8009BD42 at the top it DOES give retail's lui/addiu into one
//   register and reads/writes through it (78.03) but the register is callee-saved
//   $s2 (the address is live across the three calls), so the body pays a save pair
//   and is 1512 bytes / 378 insns. Assigning pShake just before the use is folded
//   straight back to the two-address form cc1 already emits (77.89, identical
//   object). Retail's $a3 needs the address materialised after the last call but
//   kept live across the load and store - unsolved.
// STILL NAMED RESIDUAL, unchanged: retail's per-arm redStep constant lives in $v1
// (arms 0/1 in this body match it, arms 2-5 get $a0/$a1), the cameraRot li is
// hoisted two slots in retail and one slot later here, and arms 4/5 differ in how
// the g_WorldMapScrollZ update is spelled (retail: address in $v1, lw v0,0(v1),
// shared store at .L80083E68 for both arms; here: load into $v1 and a $at store).
// measure: tools/scripts/diff_func.sh world_map/main/misc8_c func_80083A00
// ROUND 612 (best yet: RETAIL'S EXACT SIZE, 0x5E4 = 1508 bytes / 377 insns; objdiff 77.89 percent, 273 differing lines).
// The 77.89 is the NON-MONOTONE score, not the state: the previous best score
// (80.36 / 1428 bytes / 357 insns) is 20 instructions SHORT and can never link, so
// this body is the one to continue from. Two edits reach it from that folded body:
//   1. every arm stores the view Z through a VOLATILE lvalue
//      (*(volatile s16 *)&g_WorldMapViewRotationZ = 0;  plain read after it), which
//      restores retail's per-arm  lui/lh Z / sll 12 / sw 88 / sw 64 quadruple
//      (the plain store folds to sw zero and costs 18 insns)   [1504 / 376]
//   2. the g_WorldMapCameraHeight store moves from before blue to AFTER dirZ in
//      arms 0-3 (arms 4/5 already had it late)                 [1508 / 377 = retail]
// Edit 2 needs edit 1: with the folded Z there is no lh, so there is no load-delay
// slot for the cameraHeight store and the same move measures 74.36 / 271 lines.
// Edit 1+2 is exactly retail's source order; retail fills the Z load's delay
// slot with the cameraHeight store (lh / lui at / sw v1 / sll / sw / sw), this
// compiler emits lh / nop / sll / sw / sw / sw instead - ONE nop per arm, and it is
// the whole remaining family: pure dbr_schedule. Measured on the new body and
// rejected this round, do not repeat:
// - the cameraHeight store left in the old position (before blue) with volatile Z:
//   77.95 / 1504 / 376 (see the older notes below for that whole axis).
// The older notes below keep their measured numbers but describe the PREVIOUS
// folded-Z body, not this one (the barriers they name are still load-bearing).
// measure: tools/scripts/diff_func.sh world_map/main/misc8_c func_80083A00

// ---- older notes, measured on the previous folded-Z body ----
// ROUND 601 (best: 80.36 percent, 1428 bytes / 357 insns against retail's 0x5E4
// = 1508 bytes / 377; 217 differing lines, down from 353). The 11.24 points all came
// from LEVER (1), BLOCK BOUNDARIES, in this order - each line is one scored run:
//   69.12 plain (the old park)  -> 70.35 an empty do { } while (0) between the
//   redStep store and the cameraRot store of every arm (+1.23: the sh zero,4(s0) /
//   sw C,92(s0) pair stops sinking to slots 10-11 and lands at slots 3-4, retail's)
//   -> 77.40 a second one after the dirX store of every arm (+7.05: the red/dirX int
//   store pair stops sinking below the ViewRotZ store, so the arm keeps retail's
//   order from state through dirZ) -> 80.18 the dirY barrier added to arms 4 and 5
//   as well (all six arms uniform) -> 80.36 one after each pActor->y store.
// The body below carries the two barriers in every arm; they are load-bearing, not
// leftovers - removing either costs the points above.
// STILL ONE INSTRUCTION AND 4 BYTES FROM RETAIL - do not start a scheduling attack
// from the body below, start from this variant of it:
//   volatile-Z plus the barrier set above measures 77.95 percent, 1504 bytes / 376
//   insns (retail 1508 / 377) and 232 differing lines. Its instruction MULTISET is
//   retail's; every remaining line is ORDER (the lh ViewRotZ lands after the
//   cameraHeight store instead of one slot before it, and arm 2 lets the Z load use
//   $v1 instead of $v0). objdiff scores it 2.4 LOWER than the folded body below even
//   though the folded body is 108 bytes / 20 insns short, which is the documented
//   non-monotonicity, not a better match.
// MEASURED THIS ROUND AND REJECTED (one scored run each, do not repeat):
// - cameraRot moved before command (to pull the cameraRot li into retail's slot 3):
//   71.29 / 274 lines - the sh/sw pair then sinks again.
// - cameraHeight moved to the end of the arm, after dirZ (arms 4/5's literal order):
//   74.36 / 271 lines; with volatile-Z: 74.40 / 331 lines.
// - volatile-Z on top of the barrier body: 77.95 / 232 lines (see above).
// - a s16 rot local, assigned in each arm before the barrier and stored after it, to
//   hoist the cameraRot li: 80.22 / 229 lines - no gain, the li still lands one slot
//   late. The one-slot cameraRot li displacement survives every spelling tried.
// - gcc-2.7.2 -O1: 69.44 on the plain body (the barrier body was not re-screened).
// measure: tools/scripts/diff_func.sh world_map/main/misc8_c func_80083A00

// Best: 67.51 percent, 1380 bytes and 345 instructions against retail's 0x5E4
// (1508 bytes, 395). An arrangement of this same body differing only in where the
// ViewZ refill sits measured 69.79 (347 instructions); objdiff's score is not
// monotone across that edit, so treat both as one wall.
//
// THE RESIDUAL, NAMED: retail's six case blocks keep SOURCE order and are never
// merged; cc1 2.7.2 instead (a) cross-jumps the six identical rotation quadruples
// when the cases are written as plain blocks, and (b) hoists the
// lh g_WorldMapViewRotationY refill above the red/dirX int stores (type-based
// alias sets: short load vs int store through pActor do not conflict) and sinks
// command/redStep below the volatile view-angle stores when an empty do-while
// separates the quadruple from the case head. No spelling tried reaches both
// retail's order and retail's block count.
//
// MEASURED SPELLINGS (each is a scored diff run):
// - plain case blocks: tail merge, 60.45, 351 insns, 1404 bytes.
// - one do-while(0) after the dirY store (misc7's anti-cross-jump lever): best.
// - do-while removed and the per-case tails made non-identical by moving the
//   CameraHeight store into the ViewZ refill: 58.78, 360 insns.
// - volatile stores for command and redStep plus an nStep local shared with
//   g_WorldMapCameraHeight: 67.08, 366 insns.
// - the same with only command pinned: 66.74.
//
// KEEP THESE - each was proven by the diff, do not re-derive:
// - the view rotation refill must be a VOLATILE STORE with a plain read
//   (*(volatile s16 *)&g_WorldMapViewRotationY = K, then ... << 12); only that
//   stops cc1 folding K << 12 into an immediate. A volatile READ is worse still.
// - the read must be spelled ((s16)g_WorldMapViewRotationY) << 12: this unit's
//   extern is u16 because the matched WorldMapShutdownScene needs lhu, while
//   retail's refill here is lh.
// - the head is exact: switch ((s16)(pActor->command - 1)) reproduces retail's
//   lhu/addiu/sll/sra/sltiu 6 (the lhu comes from the u16 extern narrowed by the
//   cast, so do not change the struct field or the extern).
// - the second switch is on state with case 1 (three WorldMapApproachValue
//   calls) and case 5 (one), NOT case 6: word 5 of jtbl_800704A8 is .L80083F18
//   and the other six words are the loop exit .L80083F2C.
// - the tail (rand modulo unk7C >> 12 minus unk7C >> 13 into the 0x1A8000A2
//   scratch halfword, then D_8009BD42 and D_8009BD4A) is misc6_b's tail, which
//   sits at 99.69 there; here it differs only by the same a1/a2/a3 rotation.
// - g_WorldMapViewRotationZ = 0 then blue = g_WorldMapViewRotationZ << 12 folds
//   to sw zero in cc1. That fold is legal (the value is zero) and it is what the
//   best-measured body has; making that store volatile pays 2 insns and loses
//   more (66.74).
// - case 2's scroll update is spelled
//   g_WorldMapScrollX = g_WorldMapScrollX + 0x1700000 - g_WorldMapPlayerPosition[0]
//   (retail adds then subtracts). It still came out as
//   ScrollX - (playerX - 0x1700000), and retail keeps the address of
//   g_WorldMapScrollX in a register for both the lw and the sw while this body
//   rematerialises it - the same rematerialisation residue as misc7's
//   func_800827EC. Untried: a local s32 *pScrollX.
//
// Two stored levers say how to read that: h-one-retail-store-at-a-join-is-a-
// cross-jumped-per-arm-store and h-volatile-store-pins-the-arg-pair. Merging a
// repeated store into one at a join is cc1's NORMAL behaviour here, so the six
// unmerged copies in retail mean its arms each differ somewhere in the tail - and
// every attempt to make them differ cost more than the merge it prevented. Also
// from those levers: a volatile cast on a store whose address a pointer iv would
// otherwise fold costs the body bytes, which is why pinning command/redStep here
// lost more than it bought.
//
// Preset screened and not the answer: gcc-2.7.2-cdk 67.03, gcc-2.6.0 does not
// compile this body. diff_func prints jtbl_X against .rodata operands for the two
// switch tables, so judge any future attempt with tools/scripts/check_bin.sh
// world_map.
//
// Re-measured (round 442), four more spellings, no new best - do not repeat:
// - the body above re-measured: 67.51, 1380 bytes, 345 insns (retail 395).
// - both view angles read through ((s16 *)g_WorldMapCameraRot)[1]/[2] (the
//   store-to-load-fold escape that got func_8008390C to 96.15): 60.43, 1624
//   bytes, 406 insns. It does defeat both folds, but cc1 then emits a second
//   lh+sll for the second use of each angle, so it is 2 insns WORSE per arm.
// - the same plus an angleY/angleZ local shared by the two stores: 64.64, 1420
//   bytes, 355 insns. Single lh+sll per angle as retail has, but the relocated
//   operand (CameraRot+2/+4 instead of the named angle) scores as a mismatch.
// - direct-symbol reads in a shared local (no cast): 67.31, 1392 bytes, 348.
// The residual is what the compiler does with the arm body, not the fold. The
// emitted arm is NOT in source order (the sh command / sw redStep pair lands
// after the lh in every spelling, at positions 2-3 in retail), and the 0x960000
// the arm stores twice is the pseudo that moves with it: retail keeps it in $v1,
// cc1 2.7.2 picks $a0 - the SAME tie func_8008390C above documents for its $a1.
// Because the pair is pushed late, arms 0/1 and 5/6 end in an identical
// blue/dirZ store pair and are cross-jumped into one shared tail block, which
// retail never does. Whether that reordering is sched2 or reorg was not probed.
// measure: tools/scripts/diff_func.sh world_map/main/misc8_c func_80083A00
// 
// Round 455 re-measure: 67.51 percent, 1380 bytes, 345 insns (retail 1504 bytes / 376 insns).
// THE RESIDUAL IS sched2, NOT THE SOURCE ORDER. tools/scripts/cc1_probe.sh on a snippet holding
// this unit's declarations plus the first switch reproduces retail's arm EXACTLY (source order,
// both quads, arms unmerged) when -O2 is combined with -fno-schedule-insns2, so the arm reorder and
// the arm-0/arm-1 shared tail come from dbr_schedule. The whole function under that flag scores
// only 62.11 because delay-slot filling goes with it, so the flag alone is not a fix: the preset
// would have to keep delay filling and drop the hoisting. Not applied here.
// PRESET_NOSCHED world_map/main/misc8_c func_80083A00 62.11 67.51
// - making the Z store volatile puts retail's lh Z / sll 12 / sw 58 / sw 40 quadruple back and
//   recovers 18 insns (1380 -> 1464 bytes) but measures 66.74; the fold to sw zero the plain store
//   allows is what the 67.51 body has, so the two are a trade, not a gain.
// - reading back through a local (angleY = ((s16)*(volatile s16 *)&g_WorldMapViewRotationY) << 12)
//   makes combine emit lhu plus sll 16 plus sra 4, never retail's lh plus sll 12; only the direct
//   double read ((s16)g_WorldMapViewRotationY) << 12 in both stores gives lh, sll 12, sw, sw.
// - the do { } while (0) after the dirY store in arms 0-3 is worth 0.99: 66.52 without, 67.51 with.
// Judge any attempt with check_bin.sh.
// Re-measured and improved (round 556): best is now 69.12 percent, 1396 bytes, 349 insns
// (retail 0x5E4 = 1508 bytes / 377). The whole 1.61 came from the SECOND switch, which
// was previously written with only its two real cases: retail's table has SEVEN entries
// indexed directly by state (sltiu v1,7 and no addiu -1), so the source switch spans
// state 0..6 and the five idle states carry an empty case group. With only case 1 and
// case 5 the body compiles to a li/beq/li/beq chain and loses the table entirely
// (67.51, 1380 bytes). Fixed as:
//     switch (pActor->state) {
//     case 0: case 2: case 3: case 4: case 6: break;
//     case 1: ... case 5: ...
// which now emits retail's sltiu 7 / sll / lui at,jtbl / lw / jr exactly, and leaves
// word 6 of the table as the only table difference.
// Closed this round, one scored run each - do not repeat:
// - a local "s32 *pScrollX" for case 2's scroll update (the axis the old note left
//   untried): IDENTICAL object, 69.12 / 353 diff lines. cc1 rematerialises the address.
// - swapping the command = 0 and redStep = C statements in all six arms (the
//   a-store-order-chooses-the-li-hoist lever): 68.81 - only the pair's INTERNAL order
//   follows the source, its position is still sunk to slots 10-11 by sched2, so that
//   lever does not reach a group that sinks as a whole.
// - try_flags.sh --opt -O3: 69.12, byte-identical.
// - the volatile-Z spelling, re-measured on top of the table fix: symmetric with the Y
//   store (*(volatile s16 *)&g_WorldMapViewRotationZ = 0;) it puts retail's lh Z /
//   sll 12 / sw 88 / sw 64 quadruple back in every arm -> 1480 bytes / 370 insns /
//   364 diff lines / 68.02 percent. That body's instruction MULTISET is retail's and it
//   is only 7 insns short of 377 (the parked body below is 28 short), but objdiff scores
//   it 1.10 LOWER, so the higher score is parked here. Whoever defeats the sched2
//   residual should start from the volatile-Z spelling, not from this body.
// The named residual is unchanged and is pure dbr_schedule: the sh zero,4(s0) /
// sw C,92(s0) pair (command, redStep) is sunk from source slots 2-3 to 10-11 in every
// arm, and the per-arm g_WorldMapCameraHeight store is hoisted above the Z load.




s32 WorldMapSetActorPosition(s32 arg0) {
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];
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
    g_WorldMapGroups[8].x = x;
    g_WorldMapGroups[7].x = x;
    y = pActor->y >> 12;
    g_WorldMapGroups[8].y = y;
    g_WorldMapGroups[7].y = y;
    z = pActor->z >> 12;
    g_WorldMapGroups[8].z = z;
    g_WorldMapGroups[7].z = z;
    return 1;
}
