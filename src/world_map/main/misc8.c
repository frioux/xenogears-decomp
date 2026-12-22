#include "common.h"
#include "psyq/libetc.h"
#include "psyq/libgpu.h"
#include "psyq/memory.h"
#include "psyq/libgte.h"
#include "psyq/inline_c.h"
#include "system/model.h"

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
extern s32 g_WorldMapPlayerPosition[]; // x then the two words below it; the y/z names are separate symbols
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
extern s32 g_WorldMapPlayerPositionY;
extern s32 g_WorldMapPlayerPositionZ;
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetY;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_WorldMapScrollTargetX;
extern s32 g_WorldMapScrollTargetY;
extern s32 g_WorldMapScrollTargetZ;
extern s16 g_WorldMapCameraRot;
extern u16 g_WorldMapViewRotationY;
extern s16 g_WorldMapViewRotationZ;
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
extern s16 g_WorldMapPathFrame;
extern s32 g_WorldMapScrollX;
extern s32 g_WorldMapScrollZ;
extern u16 D_8009BD42;
extern u16 D_8009BD42Words[] __asm__("D_8009BD42");
extern u16 D_8009BD4A;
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
extern s32 g_WorldMapCameraTarget;
extern s32 g_WorldMapCameraTargetZ;
extern s32 g_ModelRenderTestFlags;
extern s32 g_BattleFramePolyCount;
extern s32 g_BattleEmittedPacketCount;
extern void func_800223B0(void *p, s32 angle);
extern void SpriteDrawFrame(void *p, u32 *pTbl);
extern void GfxSetBaseMatrix(MATRIX *p);
extern void AnimScriptTick(void *p);

void WorldMapBuildActorModelMatrix(WorldMapActor *pActor, WorldMapModelOut *pOut, WorldMapModel *pModel) {
    if (pActor->state == 0) {
        return;
    }
    if (pActor->state != 1) {
        return;
    }
    {
        pModel->rot.vz = 0;
        pModel->rot.vx = 0;
        pModel->rot.vy = pActor->rotY;
        pModel->scale.vx = pActor->scale & 0x7FFF;
        pModel->scale.vy = 0x1000;
        pModel->scale.vz = rcos(pActor->scaleAngle) * 6;
        RotMatrix(&pModel->rot, &pModel->mat);
        ScaleMatrix(&pModel->mat, &pModel->scale);
        pOut->mat = pModel->mat;
        pActor->red += pActor->redStep;
        pActor->green += pActor->greenStep;
        if (pActor->red >= 0x100) {
            pActor->red = WORLD_MAP_TINT_CHANNEL_MAX;
            pActor->redStep = -pActor->redStep;
        } else if (pActor->red < WORLD_MAP_TINT_RED_MIN) {
            pActor->red = WORLD_MAP_TINT_RED_MIN;
            pActor->redStep = -pActor->redStep;
        }
        if (pActor->green >= 0x100) {
            pActor->green = WORLD_MAP_TINT_CHANNEL_MAX;
            pActor->greenStep = -pActor->greenStep;
        } else if (pActor->green < WORLD_MAP_TINT_GREEN_MIN) {
            pActor->green = WORLD_MAP_TINT_GREEN_MIN;
            pActor->greenStep = -pActor->greenStep;
        }
        pActor->scaleAngle = (pActor->scaleAngle + 8) & 0xFFF;
        pActor->scale += pActor->scaleStep;
    }
}

void WorldMapBuildSpritePrims(WorldMapEntry *pEntry, POLY_FT3 *pPrim, s32 count, s32 abr) {
    s32 i;

    for (i = count - 1; i != -1; i--, pPrim++) {
        setPolyFT3(pPrim);
        pPrim->tpage = GetTPage(0, abr, WORLD_MAP_SCREEN_VRAM_X, WORLD_MAP_SCREEN_VRAM_Y);
        setRGB0(pPrim, 0, 0, 0);
        setSemiTrans(pPrim, 1);
    }
    memcpy(pEntry->pPackets[1], pEntry->pPackets[0], count * sizeof(POLY_FT3));
}

void WorldMapSetSpritePrimColor(POLY_FT3 *pPrim, s32 count, s32 r, s32 g, s32 b) {
    s32 i;

    for (i = count - 1; i != -1; i--) {
        setRGB0(pPrim, r, g, b);
        pPrim++;
    }
}

s32 WorldMapSetupSpriteSetPrims(s32 arg0) {
    WorldMapEntry *pEntry = &g_WorldMapGroups[arg0 + 78];

    WorldMapBuildSpritePrims(pEntry, pEntry->pPackets[0], pEntry->pModel->polyCount, 3);
    return 1;
}
s32 WorldMapUpdateSpriteSetPrims(s32 arg0) {
    s32 row = arg0 - 3;
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];
    WorldMapEntry *pEntry = &g_WorldMapGroups[row + 81];
    s32 *pSlots;
    s32 i;

    switch (pActor->command) {
    case 0:
        break;
    case 1:
        pSlots = &pActor->red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->x = D_8009AABC[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->y = D_8009AABC[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->z = D_8009AABC[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pSlots++ = D_8009AABC[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    case 2:
        pSlots = &pActor->red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->x = D_8009AB48[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->y = D_8009AB48[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->z = D_8009AB48[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pSlots++ = D_8009AB48[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    case 3:
        pActor->command = 0;
        pActor->state = 0;
        break;
    case 4:
        pSlots = &pActor->red;
        pActor->state = 1;
        pActor->command = 0;
        pEntry->x = D_8009ABD4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT];
        pEntry->y = D_8009ABD4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 1];
        pEntry->z = D_8009ABD4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + 2];
        for (i = 3; i < WORLD_MAP_SPRITE_SET_PARAM_COUNT; i++) {
            *pSlots++ = D_8009ABD4[row * WORLD_MAP_SPRITE_SET_PARAM_COUNT + i];
        }
        break;
    }
    WorldMapBuildActorModelMatrix(pActor, pEntry, (WorldMapModel *)PSX_SCRATCH);
    WorldMapSetSpritePrimColor(pEntry->pPackets[g_WorldMapPrimPacketIndex],
                               pEntry->pModel->polyCount,
                               pActor->red, pActor->green, pActor->blue);
    return 1;
}

s32 WorldMapReturnSuccess(void) {
    return 1;
}

s32 WorldMapWaitForQueueDrain(s32 arg0) {
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];

    if (pActor->command == 1) {
        pActor->command = 0;
        DrawSync(0);
        Vsync(0);
        WorldMapFreeGridImages();
        WorldMapSetGridPosition(g_WorldMapPlayerPosition);
        do {
            WorldMapUpdateLoadQueue();
            Vsync(0);
        } while (WorldMapGetQueuedLoadCount() > 0);
    }
    return 1;
}
void WorldMapInitializeScene(void) {
    RECT rect;
    s32 *pVec;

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
    g_WorldMapDrawMode = 0x10;
    g_WorldMapMode4EntryTriggered = 0;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapWrapPositionsCallback = WorldMapWrapTileVertexPositions;
    WorldMapComputeClipPlaneVectors();
    ArchiveCdDataSync(0);
    WorldMapLoadSedsBank();
    pVec = g_WorldMapPlayerPosition;
    *pVec = 0x1800000;
    g_WorldMapPlayerPositionY = 0xFFF00000;
    g_WorldMapPlayerPositionZ = 0x1A00000;
    WorldMapInitSpriteSets();
    WorldMapLoadTextureClut();
    WorldMapLoadClutAndTpageIds();
    func_800736DC();
    WorldMapAllocTileVertexBuffers();
    WorldMapInitTileAnimEntries();
    WorldMapInitFrameAnimEntries();
    WorldMapSetupMapPrims();
    WorldMapInitSpriteGroupTables();
    ArchiveCdDataSync(0);
    SoundAddSedsEntry(g_MenuSedsFile);
    ArchiveSetIndex(WORLD_MAP_ARCHIVE_DIRECTORY_INDEX, 0);
    WorldMapSetGridPosition(pVec);
    do {
        WorldMapUpdateLoadQueue();
        Vsync(0);
    } while (WorldMapGetQueuedLoadCount() > 0);
    WorldMapAddSlot((void *)WorldMapModeInitFadeRect, (void *)func_800925A0);
    WorldMapAddSlot((void *)WorldMapSetActorParams, (void *)WorldMapRunSlotScript);
    WorldMapAddSlot((void *)func_8008390C, (void *)func_80083A00);
    WorldMapAddSlot((void *)WorldMapSetActorPosition, (void *)WorldMapUpdateSlotSpriteGroups);
    WorldMapAddSlot((void *)WorldMapEnterNop, (void *)WorldMapUpdateFrameWithParticles);
    WorldMapInitTilePrimBuffers();
    WorldMapInitPrimTemplateBuffers();
    WorldMapAllocSemiTransPrimBuffers();
    WorldMapInitRandomTimers();
}
s32 WorldMapShutdownScene(void) {
    u16 v;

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
    v = g_WorldMapViewRotationY;
    g_NextMapId = 0x269;
    g_NextMapFlags = 4;
    g_WorldMapExitFlag = 1;
    g_NextMapRotationY = v;
    return 1;
}

s32 WorldMapSetActorParams(s32 arg0) {
    g_WorldMapSlots[arg0].red = (u32)D_8009AC60;
    return 1;
}

// ROUND 743 re-measured the body live (96.48%, 244 bytes / 61 insns = retail's exact,
// same 8 rows) and closed two more spelling axes, both BYTE-IDENTICAL (do not repeat):
// - the 0x960000's assignment moved off the Z-position line to just above the
//   do-block (so the constant is born after all three position stores, its live
//   range 55..126 -> ~70..126): identical object, 96.48 - local_alloc's hand-out
//   for qty 77 does not depend on where in the entry block it is born.
// - the 0x5C store spelled as the TYPED field pActor->redStep instead of
//   *(s32 *)(p + 0x5C): identical object, 96.48. (The typed spelling was reported
//   as load-bearing at 77.97 only when ALL FOUR shifted stores were retyped; a
//   single typed store is free, so the park keeps the raw spelling the note
//   measured.)
// Nothing else was left open: residual 1 needs an occupant of $a0 overlapping qty
// 77's range that retail's own instruction stream does not contain, and round 723
// priced that axis at 90.15 (rows wrong). The tie stands at 96.48.
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_8008390C
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc8", func_8008390C);
#else
s32 func_8008390C(s32 arg0) {
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];
    s32 cameraHeight;
    s32 v;
    u32 angleZ;
    u8 *p = (u8 *)pActor;

    *(s32 *)(p + 0x7C) = 0x1000;
    v = g_WorldMapPlayerPosition[0];
    g_WorldMapCameraTarget = v;
    g_WorldMapScrollTargetX = v;
    pActor->x = v;
    v = g_WorldMapPlayerPositionY;
    g_WorldMapCameraTargetY = v;
    g_WorldMapScrollTargetY = v;
    pActor->y = v;
    v = g_WorldMapPlayerPositionZ;
    cameraHeight = 0x960000;
    g_WorldMapCameraTargetZ = v;
    g_WorldMapScrollTargetZ = v;
    pActor->z = v;
    v = -0x20;
    do {
        pActor->state = 0;
        pActor->command = 0;
        *(s32 *)(p + 0x5C) = cameraHeight;
    } while (0);
    g_WorldMapCameraRot = v;
    *(volatile u16 *)&g_WorldMapViewRotationY = 0x400;
    *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
    *(s32 *)(p + 0x50) = -0x20000;
    *(s32 *)(p + 0x38) = -0x20000;
    v = (s16)g_WorldMapViewRotationY;
    g_WorldMapRotationMatrixValid = 0;
    g_WorldMapCameraHeight = cameraHeight;
    *(s32 *)(p + 0x54) = v << 12;
    angleZ = g_WorldMapViewRotationZ;
    *(s32 *)(p + 0x3C) = v << 12;
    v = angleZ;
    g_WorldMapFadeLevel = 0x78;
    *(s32 *)(p + 0x58) = v << 12;
    *(s32 *)(p + 0x40) = v << 12;
    return 1;
}
#endif






// Best: 96.48%, 61 insns, 244 bytes = retail's exact size; 8 differing lines.
// Residual 1: the 0x960000 both stores share sits in $a0 here and in $a1 in
// retail. Residual 2: retail emits sw v0,84 then sw v0,60 then lui a0 for the
// angleZ load; here the lui/lh land between the two stores.
// What gained the 0.33 over the old 96.15 body: the two view-angle reads now
// name their OWN symbols (g_WorldMapViewRotationY, g_WorldMapViewRotationZ)
// instead of ((s16 *)&g_WorldMapCameraRot)[1] and [2], and the store-to-load
// fold that used to eat retail's lui/lh/sll is defeated by making the two
// stores VOLATILE (the read stays a plain load, so the tail keeps its lh).
// That removes the 8 base+addend relocation diff lines the old body carried.
// Keep: the do-while(0) wrapper (plain statements 89.90) and the raw u8 *p
// offset stores (typed pActor fields measure 77.97 - the cast spelling is
// load-bearing, the same lever misc7's func_800827EC records).
// The $a0/$a1 tie is LOCAL alloc, not global: -dg reports ONE basic block and
// "1 regs to allocate: 78", with dispositions in pseudo order 75 in 4, 76 in 3,
// 77 in 4, 79 in 4, 80 in 3, 81 in 2, 84 in 2, 86 in 2, 90 in 2, 94 in 2,
// 95 in 4. Pseudo 77 is the 0x960000 (4 uses across 28 insns), 78 the position
// temp, 80 the actor pointer; local-alloc hands out the first register free
// along REG_ALLOC_ORDER once $v1 and $v0 are live, so it lands in $a0.
// Retail's $a1 needs a THIRD conflicting register at that def, and retail's own
// stream has none ($a0's two uses are the index, dead at insn 5, and the angleZ
// load, which starts after the constant's last use), so no spelling of this
// body reaches it - the same wall misc7's func_800827EC is parked on.
// Measured, do not repeat:
// - moving the 0x960000 assignment to the top of the function: identical code
//   (96.48, same 8 lines) - loop.c hoists that def to just before LOOP_BEG.
// - angleZ load after BOTH shifts instead of between them: 93.03; the whole
//   body rotates and the position temp moves from $v0 to $a1.
// - that plus the g_WorldMapCameraHeight store moved after the angleZ load:
//   86.97, the constant then lands in $v1.
// - u32/int for the constant, dropping the do-block (89.90), typed struct
//   fields for the four shifted stores (77.97).
// Round 458 re-measured the same 96.48 and closed the remaining axes:
// - retail's residual 2 IS the natural source order (both Y stores, then the
//   angleZ load); written that way the tail comes out exactly retail's but the
//   WHOLE body reallocates into the $a1 family (positions $v0 -> $a1, angleY
//   $v0 -> $a1, so sw v0,124/... all move) and the sll loses $a0: 93.03, 61
//   insns, 244 bytes. Keeping the u32 angleZ local and the extra `v = angleZ`
//   copy does not change it (identical code), and dropping the do-while(0)
//   with it measures 76.05. So the load's source position is a whole-body
//   allocation switch here; residual 1 and residual 2 cannot be had together.
// - forcing the constant and the angleZ chain to CONFLICT (angleZ loaded before
//   the g_WorldMapCameraHeight store, so their ranges overlap) does NOT move
//   the constant off $a0: 89.43, still 61 insns / 244 bytes, and cc1 puts the
//   lh back after the store anyway. The $a1 assignment is therefore not a
//   contest this source can enter - it is fixed for this instruction stream.
// - preset screen on THIS function (not func_80083A00, which the note below
//   covers): gcc-2.7.2-cdk 96.48 (identical allocation) but the unit's matched
//   neighbours break under it (WorldMapBuildActorModelMatrix 99.43,
//   WorldMapBuildSpritePrims 97.46, WorldMapInitializeScene 85.56), -O3 96.48,
//   -G0 86.46, gcc-2.6.0 does not compile. The unit preset is right.
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_8008390C
// Round 574 re-measured this body live: 96.48%, 244 bytes / 61 insns = retail's
// exact, same 8 lines. Three shapes measured, all worse: the three position
// temps split into px/py/pz (77.90 / 62 lines - the shared `v` is load-bearing);
// retail's own store order (store 0x54 and 0x3C adjacent, angleZ read after
// both) 93.03 / 58 lines; and that order plus a do { } while (0) barrier around
// the angleZ read (lever h-an-empty-do-while-is-a-load-hoist-barrier) is
// byte-identical to the unbarriered 93.03. So the 96.48 tie is confirmed closed
// from the source side: residual 1 needs a lower-qty pseudo overlapping the
// 0x960000's range (retail's angleZ qty must precede it), and every source
// order that does that reallocates the whole body (residual 2's family).
// Round 612 re-measured the body live (96.48, 244 bytes / 61 insns) and tried
// four more shapes, all worse - do not repeat:
// - both Y stores merged into one chained assignment
//   (*(s32 *)(p + 0x54) = *(s32 *)(p + 0x3C) = v << 12;) so the angleZ read
//   sits after both: 93.00, 60 differing lines. Store order comes out 60 before
//   84 and the whole body moves to the $a1 family - the same family the two-
//   statement retail order hits (93.03), so the chaining itself is not the fix.
// - volatile angleZ read with retail's order: 90.89, 62 insns / 248 bytes. The
//   volatile load DOES get retail's 84/60/lui/lh order, but the cast read comes
//   out lhu + sll 16 / sra 4 instead of lh + sll 12 and the body reallocates
//   (actor pointer $a1, constant $v1).
// - the constant written as two 0x960000 literals instead of a cameraHeight
//   local: 93.18. -ffunction-cse still merges them into ONE pseudo, but it is
//   born at the FIRST USE (after `sh zero,32(v1)`) instead of at the source
//   assignment, so the lui moves a row and the score drops.
// - u32 angleZ read through a volatile s16 cast in the good body's position:
//   same 62-insn lhu/sll16/sra4 family as above, 90.89.
// The tie is unchanged: $a0 for the constant, one row for the angleZ load.
// Round 643 re-measured the body live (96.48, 244 bytes / 61 insns, same 8
// lines) and looked at WHY the overlap lever cannot be entered, which the note
// above never spelled out: the overlap spelling (angleZ read moved above the
// g_WorldMapCameraHeight store) re-measures 89.43 / 244 / 61 with the 22-line
// diff, and in that compile the Z `lh` still comes out AFTER the store - the
// load is sunk across it before register allocation (the two symbols do not
// alias), so the ranges are disjoint again at local-alloc time and both pseudos
// take $a0. Retail's $a1 needs the load to stay above the store until AFTER
// regalloc, which retail's own sched2 then undoes; no source order puts it
// there. Treat the overlap axis above as unreachable, not as mistried.
// Round 663 re-measured the body live (96.48, 244 bytes / 61 insns = retail's
// exact, same 8 lines) and measured one shape the lists above do not hold: the
// two Z-angle stores written as inline `g_WorldMapViewRotationZ << 12` with no
// angleZ local, in retail's natural order (both Y stores, then the read).
// 93.44, 61 insns / 244 bytes, 48 differing lines - the same $a1 family as
// every other natural-order spelling, so the read's SOURCE POSITION is still
// the whole-body allocation switch recorded above, not a local fix.
// Round 696 re-measured the body live (96.48, 244 bytes / 61 insns = retail's
// exact, same 8 lines) and replaced the round-458 tie argument with this body's
// own -dl table (one basic block, insns 4..159), which is what closes it:
//   75 index*0x80 temp   2 refs / 2 insns      -> $a0
//   76 g_WorldMapSlots   2 refs / 6            -> $v1
//   77 the 0x960000      4 refs / 28 (55..126) -> $a0   <- retail has $a1
//   78 position temp    16 refs / 22, dies in 5 -> $v0 (the ONLY allocno
//      global_alloc saw: ";; 1 regs to allocate: 78", preferences 2)
//   79 angleZ            2 refs / 5 (135..)    -> $a0 (retail's register too)
//   80 pActor           17 refs / 39, pointer  -> $v1
//   95 angleZ<<12        3 refs / 3 (149..)    -> $a0 (retail's sll a0)
// So $a1 is neither a mirrored pair nor a conflict: local_alloc gives 77 the
// first register along its order because nothing is live in $a0 across its whole
// 55..126 range, and the only two pseudos retail could have parked there
// (angleZ 79 and its shift 95) already hold retail's $a0. Reproducing $a1 needs
// an occupant retail's own stream does not contain.
// Two shapes measured this round, both rejected:
// - an explicit byte-offset local (s32 offset = arg0 * sizeof(WorldMapActor);
//   pActor = (WorldMapActor *)((u8 *)g_WorldMapSlots + offset);) so the index
//   temp 75 is its own variable: byte-identical, 96.48.
// - the angleZ read moved EARLY, straight below the volatile
//   g_WorldMapViewRotationZ store, so angleZ's range would overlap the
//   constant's and force the pair apart: 86.62, 61 insns / 244 bytes, 12 lines.
//   The read does not sink back (a volatile store is a barrier, which is also
//   why retail's lh can only sit after the g_WorldMapViewRotationZ store at
//   all) and the constant stays in $a0, so the two residuals are independent.
// Round 723 re-measured the body live (96.48, 244 bytes / 61 insns = retail's
// exact, same 8 lines) and landed the FIRST source shape that reaches retail's
// $a1 for the 0x960000 at all, which also proves what the $a0/$a1 axis costs:
// the store that ends the constant's range must sit AFTER the angleZ `lh`, and
// that is exactly residual 2 - the two residuals are one knob, measured:
// - g_WorldMapCameraHeight = cameraHeight; moved BELOW angleZ = ViewRotationZ
//   (so the constant's last use follows the lh, letting local_alloc hand 79 the
//   $a0 they now share): 90.15, 61 insns / 244, 10 lines - and the constant IS
//   in $a1, `lui a1,0x96` / `sw a1,92(v1)` / `sw a1,g_WorldMapCameraHeight`
//   exactly retail's. The 10 lines are purely ROWS: the sched2 stream reads
//   sll / sw84 / lh / sw-CameraHeight / sw60 where retail has sw-CameraHeight /
//   sll / sw84 / sw60 / lh. The store cannot be hoisted back above the two
//   `sw v0,NN(v1)` stores (a 4-byte store through the untyped `u8 *p` is not
//   provably disjoint from a symbol store), so retail's rows and retail's $a1
//   are mutually exclusive from source: retail's own RTL must have had the
//   store after the lh and its sched2 moved it up, which this body cannot.
// - the same with the read moved above the store but BOTH shifted stores after
//   it (so nothing overlaps the constant's range): 89.43, 61 / 244, 22 lines -
//   the constant is back in $a0, `lh a0` / `sll a0` correct and the whole tail
//   (RotationMatrixValid store, sll, sw84, sw60, li v0,120) one block late.
// - both shifted stores before the read and the CameraHeight store after it
//   (the complement of the above, no overlap with the lh but the p stores in
//   between): 86.97, 54 lines - pActor rotates to $a1, the constant to $v1 and
//   the closing `li v0,1` lands in the jr slot. Do not repeat.
// So the round-696 reading is now confirmed from source in both directions and
// with the price named: overlap -> $a1 + 3 rows wrong (90.15), no overlap ->
// $a0 with retail's rows (96.48). The 96.48 body is the better half of the tie.







// ROUND 659: best 83.75 percent, 1508 bytes / 377 insns = RETAIL'S EXACT SIZE, 197 differing lines (78.62 / 1492 / 373 at unpark; 77.89 exact-size before that).
// WHAT CLOSED 78.62 -> 83.63 (one scored run each, keep both):
// 1. in arms 0-3 the Z-angle local read now sits BEFORE the g_WorldMapCameraHeight store, with an empty do { } while (0) BETWEEN the two:
//        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
//        do { } while (0);
//        g_WorldMapCameraHeight = 0x120000;
//        pActor->blue = angleZ << 12;
//        pActor->dirZ = angleZ << 12;
//    that barrier is the whole 5.01: without it 78.62, with the store first 78.38.
// 2. arms 4/5 take the same through-a-local read instead of the inline g_WorldMapViewRotationZ << 12.
// WHAT CLOSED 83.63 -> 83.75 and the last 4 bytes: case 2's scroll update written as TWO statements,
//        g_WorldMapScrollX += 0x1700000;
//        g_WorldMapScrollX -= g_WorldMapPlayerPosition[0];
//    rather than one chained expression (the chain reassociates to ScrollX - (playerX - 0x1700000)).
// Arms 0 and 1 are now instruction-exact apart from residual (a).
// NAMED RESIDUALS:
// (a) retail's per-arm li v0,<cameraRot> sits between the state store and the command store; here it is emitted one slot later, after the redStep store, in all six arms. A s16 rot local assigned after the state store is hoisted to the TOP of the arm in $a1 (83.63); moving the store statement itself above command/redStep puts the li in retail's slot but the lui/sh store group then follows it instead of sinking below the two stores (77.17). dbr_schedule, not source.
// (b) arms 2 (g_WorldMapScrollX), 3 (g_WorldMapScrollX/ScrollZ) and 4/5 (g_WorldMapScrollZ) rematerialise the address per use (lui at + sw) where retail holds it in $a1/$a0/$v1 across the load and the store; a pointer local is byte-identical (re-measured for ScrollZ this round).
// (c) the tail's D_8009BD42 address in $a3, same rematerialisation residue.
// MEASURED AND REJECTED THIS ROUND, do not repeat: removing the barrier after redStep (74.48 / 261 lines); moving it to between command and redStep (77.66); the s16 rot local (83.63, see (a)); 's32 *pScrollZ' formed before the Z stores in arms 4/5 (identical object); a barrier between the two scroll updates of arm 3 (83.59 / 384 insns).
// JUDGE WITH check_bin.sh: both switch tables live in this unit's rodata range (main/misc8), so diff_func can never print MATCH here, and jtbl_800704A8 carries a trailing 0 pad word after its 7 real entries (sltiu v1,7) - a JTBL_LAYOUT risk if this is ever converted.
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00
// BEST BODY BELOW: 83.75 percent, 1508 bytes / 377 insns = retail's exact 0x5E4 / 377, 197 differing lines.
// ROUND 679 re-measured it live after unpark: 83.75, 1508, 377 - the number is the object's, not stale.
// TWO INDEPENDENT REASONS NOT TO SPEND ANOTHER LANE HERE:
// 1. LAYOUT. This function's tables are the 2nd and 3rd in main/misc8's 0x4C-byte rodata range:
//      retail      +0x00 [5 words, WorldMapUpdateSpriteSetPrims] +0x14 [6] +0x2C [7] +0x48 [1 zero word]
//      this unit   +0x00 [5 words, same function]                 +0x18 [6] +0x30 [7], zero at +0x14
//    (retail's words read out of disc/world_map.bin at 0x98C..0x9D8; the C offsets off objdiff's .rodata
//    relocations). cc1 2.7.2 emits '.align 3' before EVERY jump table - probed with cc1_probe.sh on a
//    three-switch snippet, three '.align 3' - so the 0x14-byte head table forces a 4-byte pad in front of mine.
//    Both layouts are 0x4C bytes because retail's 4 pad bytes are the zero word at the END of the range. MEASURED
//    END TO END: with this body live, matching mode builds build/out/world_map.bin at 180422 bytes = disc's
//    180422 (the overlay does NOT shift), the first differing byte is 0x9A0, and the window reads
//    [5 words][0][6][7] where retail has [5][6][7][0] - every differing byte is inside this function's .text
//    (579) or the 0x4C-byte rodata window (23), nothing else moved. So the size, the byte count and objdiff all
//    agree while the bytes differ; only check_bin.sh sees it, and it is not a register-allocation puzzle.
//    Unblocking needs a unit split at 0x98C..0x9A0 (so misc8's C rodata starts
//    8-aligned at 0x9A0 and the two tables chain 0x9A0 -> 0x9B8 with no pad) plus '- [0x9D4, rodata]' for
//    retail's zero word; levers.md i-rodata-head-carve-moves has the round 679 addendum. Not worth it for a
//    body at 83.75.
// 2. THE C. The residual is dbr_schedule, not source order (round 455: -fno-schedule-insns2 reproduces
//    retail's arms exactly but drops delay-slot filling, 62.11 overall), and arms 2-5 additionally
//    rematerialise the scroll globals' addresses where retail keeps them in $a1/$a0/$v1.
// So: JTBL_LAYOUT on top of a schedule wall. Leave the best body right here and do not reopen it.
// ROUND 699 (redo lane) re-measured the body live at 83.75 percent / 1508 bytes / 377 insns,
// 197 differing lines - the note above is current, not stale. Two cheap axes were still open
// and are now closed:
// - residual (b) is NOT a C spelling. A pointer local for the arm-3 scroll update formed at
//   retail's own position (right after the Z load, before the cameraHeight store) is folded
//   straight back to the bare symbol by cse: build/src/world_map/main/misc8.c.s then reads
//   'lw $2,g_WorldMapScrollX' / 'sw $2,g_WorldMapScrollX', byte-identical object, 83.75 /
//   197 lines. Retail's 'lui a1,%hi / addiu a1,%lo / lw v0,0(a1) / sw v0,0(a1)' is its
//   assembler keeping the symbol's address in a register across the read-modify-write, which
//   this unit's maspsx never does; the same applies to the tail's D_8009BD42 in $a3. So (b)
//   and (c) cannot be reached from source with this toolchain - do not re-brief them.
// - preset re-screen on THIS body (try_flags.sh, one run each): gcc-2.7.2-cdk -G8 82.52,
//   gcc-2.7.2-cdk -G0 73.81, gcc-2.7.2 -G0 75.27. The unit's XenoWorldMapDiv preset (83.75)
//   is the right one; unlike the usual ATFREE family this is not a -G0 stub.
// The m2c draft of this stub differs from the parked body only by the constructs rounds
// 601-659 measured as the barrier set and the volatile-Z/local-Z reads; that plain shape is
// the round-556 body's 69.12, so the parked body stays. residual (a) and JTBL_LAYOUT stand.
// ROUND 720 (redo lane) re-measured this body live: 83.75 percent, 1508 bytes / 377 insns = retail's exact, 197 differing lines; every note above still stands. Three new measurements, one scored run each, do not repeat:
// - a s32 rot local assigned BETWEEN the state store and the command store (retail's own li v0,-32 slot, not the round-601 'assigned before the barrier' position): the li is hoisted to the TOP of the arm in $a1, before li v0,1, and the store still lands after redStep: 83.63, 209 lines. The li's slot is sched2's whatever position the assignment takes.
// - a u16 *pShake = &D_8009BD42 assigned between the modulo and the 'shake -= unk7C >> 13' statement (the one tail axis the notes left open): folded straight back to the two-address form, byte-identical object, 83.75 / 197.
// - JTBL_LAYOUT re-verified from the OBJECT, not from the note: build/src/world_map/main/misc8.c.o .rodata is 0x4C bytes with this function's tables at +0x00 (5 words), +0x18 (6 words), +0x30 (7 words) and a 4-byte zero pad at +0x14; retail (disc 0x98C..0x9D8) has +0x00, +0x14, +0x2C and its zero word at +0x48. The unit's C rodata range starts at file offset 0x98C (config/world_map.yaml main/misc8), which is 4 mod 8, so cc1's SECTION-RELATIVE .align 3 before each table can never place the second one at 4 mod 8. Byte-exact therefore needs that range split at 0x98C..0x9A0 (this function's tables then start 8-aligned at 0x9A0 and chain without padding) - not reachable from this unit's C.
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00
// ROUND 740 (redo lane): re-measured live, 83.75 percent, 1508 bytes / 377 insns = retail's exact, 197 differing lines. Every note below stands; the two blocks are LAYOUT and sched2, neither reachable from this unit's C. ONE new measurement, do not repeat: residual (b) spelled as a pointer local in case 2 (pScroll = &g_WorldMapScrollX; *pScroll += 0x1700000; *pScroll -= g_WorldMapPlayerPosition[0]) folds back to the direct form in cc1 - build/src/world_map/main/misc8.c.s reads lw $2,g_WorldMapScrollX / sw $2,g_WorldMapScrollX with no lui/addiu base register, byte-identical object, 83.75 / 197. So retail's base-register form (a1/a0/v1/a3) really is unreachable: cse always rewrites (mem (reg)) to (mem (symbol_ref)) when the pointer is a function-scope address. Residual (a) is sched2 too: retail's per-arm li v0,<cameraRot> sits in the slot right after the state store (v0's last use) while this compile places it after the redStep store; a rot local makes it float to the top of the arm in $a1 (83.63), so the slot is the scheduler's, not the source's. UNBLOCK RECIPE (config, not C, and not mine to make): split config/world_map.yaml main/misc8's rodata range at 0x98C..0x9A0 so this function's first table starts 8-aligned and chains at +0x14/+0x2C, and add '- [0x9D4, rodata]' for retail's trailing zero word; without that, even an instruction-exact body shifts 23 rodata bytes and check_bin fails.
// array views of the two scroll words: the decayed address keeps retail's
// lw/sw pair on one base register instead of re-forming it per access
extern s32 g_WorldMapScrollXWords[] __asm__("g_WorldMapScrollX");
extern s32 g_WorldMapScrollZWords[] __asm__("g_WorldMapScrollZ");
// ROUND 753: best 86.60 percent, 1516 bytes / 379 insns against retail's 1508 / 377, 171 differing lines (previous best was 83.75 / 1508 = retail's exact size, at round 740's commit). 
// THE NEW FINDING: retail's per-arm scroll read-modify-write goes through a BASE REGISTER - case 2 lui a1 %hi + lw v0,0(a1) / sw v0,0(a1), cases 4/5 lui v1 - and an ARRAY-DECAY ALIAS of the same storage supplies it: the two g_WorldMapScroll*Words externs above, then pScrollX = g_WorldMapScrollXWords. A pointer local to the scalar (&g) still folds (rounds 699/740); the array decay does not (levers.md round 474, same overlay, and round 610).
// Measured, one scored run each:
// - alias in cases 2, 4, 5 with case 2's update as ONE expression (this park body): 86.60 / 1516 / 379.
// - alias in cases 4,5 only: 86.29 / 1528. Alias in case 2 only: 84.51 / 1496, i.e. 3 insns SHORT. Alias in all four: 85.45 / 1524. No alias: 83.75 / 1508.
// - case 2 as one expression (*pScrollX = *pScrollX + 0x1700000 - g_WorldMapPlayerPosition[0]) is what removes the double store, but cc1 reassociates it to ScrollX - (playerX - 0x1700000) (subu + subu) where retail has addu + subu.
// - case 3 keeps the plain scalars: its ScrollZ is folded in retail (bare lui/lw plus lui/sw), and aliasing its ScrollX costs 8 bytes and 1.15 points.
// WHY +2 INSNS: the store through a base register stops sched2 hoisting the next symbol load into the following slot, so two arms end with a nop (case 3's ViewRotationY slot, case 5's ScrollZ load slot). Per-arm bookkeeping, not a source axis.
// STILL THE BLOCKER, re-verified this round from the object: JTBL_LAYOUT. build/src/world_map/main/misc8.c.o .rodata is 0x4C bytes with the tables at +0x00 / +0x18 / +0x30 and the pad at +0x14, retail has +0x00 / +0x14 / +0x2C and its zero word at +0x48, so no body of this function can link without splitting config/world_map.yaml's main/misc8 rodata range at 0x98C..0x9A0 and adding a '- [0x9D4, rodata]' entry for retail's trailing zero word.
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00
// ROUND 761: best 87.40 percent, 1512 bytes / 378 insns against retail's 1508 / 377, 170 differing
// lines. That is +0.80 and one instruction better than round 753's 86.60 / 1516 / 379.
// THE ONE NEW FINDING: case 5's ScrollZ update read through a temp -
//   scrollZ = *pScrollZ; g_WorldMapCameraHeight = 0x620000; *pScrollZ = scrollZ - 0x100;
// - puts the lw ABOVE the cameraHeight store, so sched2 fills the load's delay slot with that store
// (retail: lw v0,0(v1) / lui at + sw a0,cameraHeight / addiu / sw falling through .L80083E68) and the
// arm's nop goes away. It is NOT the realistic spelling (a programmer writes *pScrollZ -= 0x100);
// park it as a lead, not as shippable C. The same temp in case 4 changes nothing (that arm already
// hoists its own load and shares the join).
// Measured and rejected this round, one scored run each, do not repeat:
// - case 5's RMW written BEFORE the cameraHeight store (plain source reorder): 85.67 / 1524 / 381.
// - case 3's cameraHeight store moved above the third barrier: 86.44 / 1516 / 379. It does fill the
//   lh-Y nop, but pays 4 bytes elsewhere; retail reuses $v1 = 0x180000 from the redStep store there
//   (same constant as cameraHeight), and the store's SLOT is still sched2's, not the source's.
// LAYOUT BLOCKER RE-VERIFIED FROM THE OBJECT THIS ROUND (it is config, not C, and no body of this
// function can link without it): build/src/world_map/main/misc8.c.o .rodata is 0x4C bytes =
// 5 words at +0x00 (WorldMapUpdateSpriteSetPrims' jtbl_8007047C) / 4-byte .align-3 pad at +0x14 /
// 6 words at +0x18 / 7 words at +0x30. Retail's disc 0x98C..0x9D8 = 5 words at +0x00 / 6 words at
// +0x14 / 7 words + a trailing zero word at +0x2C. Same total size, tables one word earlier, because
// cc1 aligns every jump table to 8 and the earlier function's 5-word table ends at 4 mod 8.
// THE UNBLOCK NEEDS THE .c SPLIT, not a yaml edit alone: both tables come from ONE object, and a
// .rodata range places one object's section, so misc8.c cannot own two ranges. CONCRETE RECIPE:
// 1) move func_8008390C + func_80083A00 (file offsets 0x13E1C..0x14578) into a new src/world_map/main/misc8_c.c;
// 2) config/world_map.yaml: [0x13474, c, main/misc8] -> [0x13E1C, c, main/misc8_c], and
//    [0x98C, .rodata, main/misc8] -> [0x98C, 0x9A0), [0x9A0, .rodata, main/misc8_c],
//    [0x9D4, rodata] (retail's trailing zero word, the misc10 recipe), [0x9D8, .rodata, main/misc8_b] stays;
// 3) gears.toml: add world_map/main/misc8_c. to XenoWorldMapDiv; 4) make check must be byte-identical
// BEFORE any C changes. misc8_c's tables then land at +0x00/+0x18 = 0x9A0/0x9B8 = retail's, and the
// 8-aligned start of its range is what makes them chain without the pad.
// STILL NAMED (unchanged from round 753): every arm's cameraRot li sits one slot late (retail has it
// right after the state store, in $v0's last-use slot, and a rot local floats it to the arm top in
// $a1 instead), case 3's lh-Y slot, cases 4/5's ScrollZ base register ($v1 in retail, $a1 here), and
// the tail's D_8009BD42 accumulator ($a3 in retail, two-address here).
// ROUND 767 (redo lane): best 88.24 percent, 1508 bytes / 377 insns = retail's exact 0x5E4 / 377, 163 differing lines. That is +0.84 over round 761 AND the size gate is cleared (that body was 1512 / 378, one instruction long, so it could never link even before the rodata question).
// THE ONE NEW FINDING: case 2's read-modify-write written as TWO statements,
//   scroll = *pScrollX + 0x1700000;  then  *pScrollX = scroll - g_WorldMapPlayerPosition[0];
// gives retail's addu then subu. The one-expression form (round 753) is reassociated by cc1 to
// ScrollX - (playerX - 0x1700000), subu then subu, and that reassociation is what kept round 761's
// body one instruction long. Nothing else in the arms was touched.
// Measured and rejected this round on THIS body, one scored run each, do not repeat:
// - case 3's ScrollX through the decayed alias (pScrollX = g_WorldMapScrollXWords; *pScrollX += 0x100;):
//   86.97 / 1516 / 379 - retail's base register for case 3 costs 8 bytes and 1.27 points.
// - the six empty do-while barriers after pActor->redStep removed: 85.41 / 1508 / 377. The barrier is
//   load-bearing; it is what keeps the per-arm rot li out of the arm top.
// WHAT IS LEFT (all register and schedule, unchanged from round 761): the per-arm li v0,cameraRot one
// slot late (sched2); case 2's ScrollX/playerX in a0/v0 where retail has v0/a0; case 3's ScrollX and
// cases 4/5's ScrollZ two-address where retail keeps a base register; the tail's D_8009BD42 in a3.
// LAYOUT IS STILL THE LINK BLOCKER, and it is config, not C: build/src/world_map/main/misc8.c.o .rodata
// is 0x4C bytes with the tables at +0x00/+0x18/+0x30 and a pad at +0x14, while retail has
// +0x00/+0x14/+0x2C and its zero word at +0x48. Even an instruction-exact body needs
// config/world_map.yaml's main/misc8 rodata range split at 0x98C..0x9A0 plus a '- [0x9D4, rodata]' entry,
// which in turn needs the misc8_c.c split recorded above. Not reachable from this unit's C.
// The best body below is parked as a LEAD: case 5's 'scroll = *pScrollZ;' before the cameraHeight store
// is what fills that arm's nop, and it is not how a programmer writes '*pScrollZ -= 0x100'.
// ROUND 772 (redo lane): best 95.72 percent, 1508 bytes / 377 insns = retail's exact, 121 differing
// lines (88.24 / 163 at unpark; both re-measured live this round). Three changes, in measured order:
// 1. The arm's empty do { } while (0) barrier moved from BETWEEN redStep and cameraRot to just AFTER the
//    cameraRot store, in all six arms: 88.24 -> 91.40. That barrier was what pinned retail's per-arm
//    'li v0,<cameraRot>' two slots late (residual (a) of round 659): with it after the store the li comes
//    out in retail's slot, right after sh v0,32(s0), in all six arms.
// 2. A THIRD barrier in arms 4 and 5 (cases 4/5), between pActor->dirZ and the g_WorldMapCameraTargetY
//    group: 91.40 -> 94.63. Without it sched2 sinks the Z 'sll / sw 88 / sw 64' pair below the three
//    0xFFEF0000 stores; with it the pair keeps its own block, retail's order.
// 3. The tail accumulator through an ARRAY-DECAY alias (D_8009BD42Words, the lever the two scroll words
//    above already use): D_8009BD42Words[0] += shake: 94.63 -> 95.72. It gives retail's lui a3 / addiu a3
//    base register for the lhu and the sh; a scalar, and a &D_8009BD42 pointer local, both fold back to
//    the two-address form (rounds 699/720). D_8009BD4A stays a scalar - it is already exact.
// MEASURED AND REJECTED on this body, one scored run each, do not repeat:
// - arm 3's (case 2) g_WorldMapCameraHeight store moved above the barrier that follows the Z read, to
//   fill the lh-Y nop: 94.60, 1508 / 377, same shape - the store still does not take the slot.
// - case 3's ScrollX through the decayed alias (pScrollX = g_WorldMapScrollXWords; *pScrollX += 0x100;):
//   94.76, 1516 / 379.
// - the cases 4/5 ScrollZ pointer assigned at the arm head, and just after the redStep store, so its live
//   range would start before the redStep constant's: both 94.28, 1516 / 379 - sched2 hoists the lui/addiu
//   pair to the arm head and the pointer still lands in a1, not retail's v1.
// - case 2's scroll update as THREE statements (scroll = *pScrollX + 0x1700000; scroll -= player[0];
//   *pScrollX = scroll;): it does give retail's addu/subu with the store in the j slot, 96.52 percent and
//   118 differing lines, but 1512 bytes / 378 insns - ONE INSTRUCTION LONG, so it can never link. The
//   parked figure is the exact-size body; re-measure that form once the v0/v1 pair there is untangled.
// STILL NAMED (register and schedule only): the per-arm redStep constant sits in v1 in arms 5/6 (retail
// a0) because the ScrollZ pointer took a1 (retail v1); case 2's ScrollX/playerX pair is swapped (a0/v0
// against retail's v0/a0); case 3's ScrollX is two-address where retail keeps it in a0; arm 3's
// cameraHeight store still leaves the lh-Y slot a nop.
// LAYOUT BLOCKER STANDS, and it is config, not C: the unit's rodata range starts at file offset 0x98C
// (4 mod 8), so cc1's .align 3 before every table can never put this function's two tables at retail's
// 0x9A0 / 0x9B8. The misc8_c.c split recipe in the rounds 761/767 notes is still the unblock, and
// diff_func can never print MATCH here.
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00
#ifndef NON_MATCHING
INCLUDE_ASM("asm/world_map/nonmatchings/main/misc8", func_80083A00);
#else
s32 func_80083A00(s32 arg0) {
    u8 *pScratch = (u8 *)PSX_SCRATCH;
    WorldMapActor *pActor = &g_WorldMapSlots[arg0];
    s16 request;
    s32 angleZ;
    s32 shake;
    s32 *pScrollX;
    s32 *pScrollZ;
    s32 scroll;

    request = pActor->command - 1;
    switch (request) {
    case 0:
        pActor->state = 1;
        pActor->command = 0;
        pActor->redStep = 0x960000;
        g_WorldMapCameraRot = -0x20;
        do { } while (0);
        *(volatile s16 *)&g_WorldMapViewRotationY = 0x400;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pActor->red = -0x20000;
        pActor->dirX = -0x20000;
        do { } while (0);
        pActor->green = ((s16)g_WorldMapViewRotationY) << 12;
        pActor->dirY = ((s16)g_WorldMapViewRotationY) << 12;
        do { } while (0);
        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
        do { } while (0);
        g_WorldMapCameraHeight = 0x960000;
        pActor->blue = angleZ << 12;
        pActor->dirZ = angleZ << 12;
        break;
    case 1:
        pActor->state = 2;
        pActor->command = 0;
        pActor->redStep = 0x180000;
        g_WorldMapCameraRot = 0x40;
        do { } while (0);
        *(volatile s16 *)&g_WorldMapViewRotationY = 0x1A0;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pActor->red = 0x40000;
        pActor->dirX = 0x40000;
        do { } while (0);
        pActor->green = ((s16)g_WorldMapViewRotationY) << 12;
        pActor->dirY = ((s16)g_WorldMapViewRotationY) << 12;
        do { } while (0);
        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
        do { } while (0);
        g_WorldMapCameraHeight = 0x180000;
        pActor->blue = angleZ << 12;
        pActor->dirZ = angleZ << 12;
        g_WorldMapCameraTargetY = -0xA0000;
        g_WorldMapScrollTargetY = -0xA0000;
        pActor->y = -0xA0000;
        do { } while (0);
        break;
    case 2:
        pActor->state = 3;
        pActor->command = 0;
        pActor->redStep = 0x120000;
        g_WorldMapCameraRot = -0x2A0;
        do { } while (0);
        *(volatile s16 *)&g_WorldMapViewRotationY = 0x6A0;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pActor->red = -0x2A0000;
        pActor->dirX = -0x2A0000;
        do { } while (0);
        pActor->green = ((s16)g_WorldMapViewRotationY) << 12;
        pActor->dirY = ((s16)g_WorldMapViewRotationY) << 12;
        do { } while (0);
        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
        do { } while (0);
        pScrollX = g_WorldMapScrollXWords;
        g_WorldMapCameraHeight = 0x120000;
        pActor->blue = angleZ << 12;
        pActor->dirZ = angleZ << 12;
        g_WorldMapCameraTarget = 0x1700000;
        g_WorldMapScrollTargetX = 0x1700000;
        pActor->x = 0x1700000;
        scroll = *pScrollX + 0x1700000;
        *pScrollX = scroll - g_WorldMapPlayerPosition[0];
        break;
    case 3:
        pActor->state = 4;
        pActor->command = 0;
        pActor->redStep = 0x180000;
        g_WorldMapCameraRot = -0x10;
        do { } while (0);
        *(volatile s16 *)&g_WorldMapViewRotationY = 0xA50;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pActor->red = -0x10000;
        pActor->dirX = -0x10000;
        do { } while (0);
        pActor->green = ((s16)g_WorldMapViewRotationY) << 12;
        pActor->dirY = ((s16)g_WorldMapViewRotationY) << 12;
        do { } while (0);
        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
        do { } while (0);
        g_WorldMapCameraHeight = 0x180000;
        pActor->blue = angleZ << 12;
        pActor->dirZ = angleZ << 12;
        g_WorldMapCameraTarget = 0x1800000;
        g_WorldMapScrollTargetX = 0x1800000;
        pActor->x = 0x1800000;
        g_WorldMapCameraTargetZ = 0x1900000;
        g_WorldMapScrollTargetZ = 0x1900000;
        pActor->z = 0x1900000;
        g_WorldMapCameraTargetY = -0x80000;
        g_WorldMapScrollTargetY = -0x80000;
        pActor->y = -0x80000;
        do { } while (0);
        g_WorldMapScrollX += 0x100;
        g_WorldMapScrollZ -= 0x100;
        break;
    case 4:
        pActor->state = 5;
        pActor->command = 0;
        pActor->redStep = 0x260000;
        g_WorldMapCameraRot = -0x100;
        do { } while (0);
        *(volatile s16 *)&g_WorldMapViewRotationY = 0x670;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pActor->red = -0x100000;
        pActor->dirX = -0x100000;
        do { } while (0);
        pActor->green = ((s16)g_WorldMapViewRotationY) << 12;
        pActor->dirY = ((s16)g_WorldMapViewRotationY) << 12;
        do { } while (0);
        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
        pScrollZ = g_WorldMapScrollZWords;
        pActor->blue = angleZ << 12;
        pActor->dirZ = angleZ << 12;
        do { } while (0);
        g_WorldMapCameraTargetY = -0x110000;
        g_WorldMapScrollTargetY = -0x110000;
        pActor->y = -0x110000;
        do { } while (0);
        g_WorldMapCameraTargetZ = 0x1A80000;
        g_WorldMapScrollTargetZ = 0x1A80000;
        pActor->z = 0x1A80000;
        g_WorldMapCameraHeight = 0x260000;
        *pScrollZ += 0x180;
        break;
    case 5:
        pActor->state = 6;
        pActor->command = 0;
        pActor->redStep = 0x620000;
        g_WorldMapCameraRot = -0x80;
        do { } while (0);
        *(volatile s16 *)&g_WorldMapViewRotationY = 0xA70;
        *(volatile s16 *)&g_WorldMapViewRotationZ = 0;
        pActor->red = -0x80000;
        pActor->dirX = -0x80000;
        do { } while (0);
        pActor->green = ((s16)g_WorldMapViewRotationY) << 12;
        pActor->dirY = ((s16)g_WorldMapViewRotationY) << 12;
        do { } while (0);
        angleZ = *(s16 *)&g_WorldMapViewRotationZ;
        pScrollZ = g_WorldMapScrollZWords;
        pActor->blue = angleZ << 12;
        pActor->dirZ = angleZ << 12;
        do { } while (0);
        g_WorldMapCameraTargetY = -0x120000;
        g_WorldMapScrollTargetY = -0x120000;
        pActor->y = -0x120000;
        do { } while (0);
        g_WorldMapCameraTargetZ = 0x1980000;
        g_WorldMapScrollTargetZ = 0x1980000;
        pActor->z = 0x1980000;
        scroll = *pScrollZ;
        g_WorldMapCameraHeight = 0x620000;
        *pScrollZ = scroll - 0x100;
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
    D_8009BD42Words[0] += shake;
    D_8009BD4A += *(u16 *)(pScratch + 0xA2);
    return 1;
}
#endif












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
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00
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
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00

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
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00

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
// compile this body. Both switch tables live in this unit's rodata range
// (0x98C..0x9D8, main/misc8), so diff_func can never print MATCH here; judge any
// future attempt with tools/scripts/check_bin.sh world_map.
//
// Re-measured (round 442), four more spellings, no new best - do not repeat:
// - the body above re-measured: 67.51, 1380 bytes, 345 insns (retail 395).
// - both view angles read through ((s16 *)&g_WorldMapCameraRot)[1]/[2] (the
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
// measure: tools/scripts/diff_func.sh world_map/main/misc8 func_80083A00
// 
// Round 455 re-measure: 67.51 percent, 1380 bytes, 345 insns (retail 1504 bytes / 376 insns).
// THE RESIDUAL IS sched2, NOT THE SOURCE ORDER. tools/scripts/cc1_probe.sh on a snippet holding
// this unit's declarations plus the first switch reproduces retail's arm EXACTLY (source order,
// both quads, arms unmerged) when -O2 is combined with -fno-schedule-insns2, so the arm reorder and
// the arm-0/arm-1 shared tail come from dbr_schedule. The whole function under that flag scores
// only 62.11 because delay-slot filling goes with it, so the flag alone is not a fix: the preset
// would have to keep delay filling and drop the hoisting. Not applied here.
// PRESET_NOSCHED world_map/main/misc8 func_80083A00 62.11 67.51
// - making the Z store volatile puts retail's lh Z / sll 12 / sw 58 / sw 40 quadruple back and
//   recovers 18 insns (1380 -> 1464 bytes) but measures 66.74; the fold to sw zero the plain store
//   allows is what the 67.51 body has, so the two are a trade, not a gain.
// - reading back through a local (angleY = ((s16)*(volatile s16 *)&g_WorldMapViewRotationY) << 12)
//   makes combine emit lhu plus sll 16 plus sra 4, never retail's lh plus sll 12; only the direct
//   double read ((s16)g_WorldMapViewRotationY) << 12 in both stores gives lh, sll 12, sw, sw.
// - the do { } while (0) after the dirY store in arms 0-3 is worth 0.99: 66.52 without, 67.51 with.
// Both switch tables live in this unit's rodata range, so judge any attempt with check_bin.sh.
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
// word 6 of the table as the only table difference (the trailing 0x00000000 pad word
// jtbl_800704A8 carries is still a JTBL_LAYOUT risk if this function is ever converted).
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
